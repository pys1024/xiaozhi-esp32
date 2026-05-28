#include "forklift_controller.h"

#include "config.h"
#include "mcp_server.h"

#include <driver/ledc.h>
#include <esp_log.h>

#include <stdexcept>
#include <string>
#include <utility>

namespace {

constexpr ledc_mode_t kLedcMode = LEDC_LOW_SPEED_MODE;
constexpr ledc_timer_t kMotorTimer = LEDC_TIMER_1;
constexpr ledc_timer_t kServoTimer = LEDC_TIMER_2;
constexpr ledc_timer_bit_t kMotorDutyResolution = LEDC_TIMER_10_BIT;
constexpr ledc_timer_bit_t kServoDutyResolution = LEDC_TIMER_14_BIT;
constexpr uint32_t kMotorDutyMax = (1U << 10) - 1;
constexpr uint32_t kServoDutyMax = (1U << 14) - 1;
constexpr int kMotorPwmFrequencyHz = 20000;
constexpr int kServoPwmFrequencyHz = 50;
constexpr int kServoPeriodUs = 20000;
constexpr int kServoNeutralUs = 1500;
constexpr int kServoMaxDeltaUs = 500;
constexpr int kMaxDurationMs = 30000;

const char* const TAG = "ForkliftCtrl";

const char* TrackDirectionName(int speed) {
    if (speed > 0) {
        return "forward";
    }
    if (speed < 0) {
        return "reverse";
    }
    return "stop";
}

const char* ShovelDirectionName(int speed) {
    if (speed > 0) {
        return "up";
    }
    if (speed < 0) {
        return "down";
    }
    return "stop";
}

uint32_t PercentToMotorDuty(int speed) {
    return (kMotorDutyMax * static_cast<uint32_t>(speed)) / 100;
}

uint32_t ServoSpeedToDuty(int speed) {
    if (speed == 0) {
        return (kServoDutyMax * static_cast<uint32_t>(kServoNeutralUs)) / kServoPeriodUs;
    }

    int signed_speed = speed;
    if (FORKLIFT_SHOVEL_SERVO_INVERT_DIRECTION) {
        signed_speed = -signed_speed;
    }

    int pulse_us = kServoNeutralUs + (kServoMaxDeltaUs * signed_speed) / 100;
    if (pulse_us < (kServoNeutralUs - kServoMaxDeltaUs)) {
        pulse_us = kServoNeutralUs - kServoMaxDeltaUs;
    }
    if (pulse_us > (kServoNeutralUs + kServoMaxDeltaUs)) {
        pulse_us = kServoNeutralUs + kServoMaxDeltaUs;
    }
    return (kServoDutyMax * static_cast<uint32_t>(pulse_us)) / kServoPeriodUs;
}

int ClampSignedPercent(int speed) {
    if (speed < -100) {
        return -100;
    }
    if (speed > 100) {
        return 100;
    }
    return speed;
}

int TrackMinPwmPercent() {
    constexpr int raw_threshold = FORKLIFT_TRACK_MIN_PWM_PERCENT;
    if (raw_threshold < 0) {
        return 0;
    }
    if (raw_threshold > 100) {
        return 100;
    }
    return raw_threshold;
}

int NormalizeTrackSpeed(int speed) {
    speed = ClampSignedPercent(speed);
    if (speed == 0) {
        return 0;
    }

    const int min_threshold = TrackMinPwmPercent();
    if (speed > 0 && speed < min_threshold) {
        return min_threshold;
    }
    if (speed < 0 && -speed < min_threshold) {
        return -min_threshold;
    }
    return speed;
}

int ShovelMinSpeedPercent() {
    constexpr int raw_threshold = FORKLIFT_SHOVEL_MIN_SPEED_PERCENT;
    if (raw_threshold < 0) {
        return 0;
    }
    if (raw_threshold > 100) {
        return 100;
    }
    return raw_threshold;
}

int NormalizeShovelSpeed(int speed) {
    speed = ClampSignedPercent(speed);
    if (speed == 0) {
        return 0;
    }

    const int min_threshold = ShovelMinSpeedPercent();
    if (speed > 0 && speed < min_threshold) {
        return min_threshold;
    }
    if (speed < 0 && -speed < min_threshold) {
        return -min_threshold;
    }
    return speed;
}

int ClampDurationMs(int duration_ms);

int ShovelNudgeSpeedPercent() {
    constexpr int raw_speed = FORKLIFT_SHOVEL_NUDGE_SPEED_PERCENT;
    return NormalizeShovelSpeed(raw_speed);
}

int ShovelNudgeDurationMs() {
    constexpr int raw_duration = FORKLIFT_SHOVEL_NUDGE_DURATION_MS;
    return ClampDurationMs(raw_duration);
}

int ClampDurationMs(int duration_ms) {
    if (duration_ms < 0) {
        return 0;
    }
    if (duration_ms > kMaxDurationMs) {
        return kMaxDurationMs;
    }
    return duration_ms;
}

std::pair<int, int> DriveDirectionToTracks(const std::string& direction, int speed) {
    if (direction == "forward") {
        return {speed, speed};
    }
    if (direction == "backward") {
        return {-speed, -speed};
    }
    if (direction == "turn_left") {
        return {-speed, speed};
    }
    if (direction == "turn_right") {
        return {speed, -speed};
    }
    if (direction == "stop") {
        return {0, 0};
    }
    throw std::runtime_error("direction must be one of: forward, backward, turn_left, turn_right, stop");
}

int ShovelDirectionToSpeed(const std::string& direction, int speed) {
    if (direction == "up") {
        return speed;
    }
    if (direction == "down") {
        return -speed;
    }
    if (direction == "stop") {
        return 0;
    }
    throw std::runtime_error("direction must be one of: up, down, stop");
}

} // namespace

struct ForkliftController::TrackMotor {
    gpio_num_t forward_gpio;
    gpio_num_t reverse_gpio;
    ledc_channel_t forward_channel;
    ledc_channel_t reverse_channel;
};

ForkliftController::ForkliftController() {
    left_motor_ = new TrackMotor{
        FORKLIFT_LEFT_TRACK_FORWARD_GPIO,
        FORKLIFT_LEFT_TRACK_REVERSE_GPIO,
        LEDC_CHANNEL_1,
        LEDC_CHANNEL_2,
    };
    right_motor_ = new TrackMotor{
        FORKLIFT_RIGHT_TRACK_FORWARD_GPIO,
        FORKLIFT_RIGHT_TRACK_REVERSE_GPIO,
        LEDC_CHANNEL_3,
        LEDC_CHANNEL_4,
    };
    shovel_servo_gpio_ = FORKLIFT_SHOVEL_SERVO_GPIO;

    InitializeMotors();
    InitializeServo();

    const esp_timer_create_args_t drive_timer_args = {
        .callback = &ForkliftController::OnDriveStopTimer,
        .arg = this,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "forklift_drive",
        .skip_unhandled_events = true,
    };
    ESP_ERROR_CHECK(esp_timer_create(&drive_timer_args, &drive_stop_timer_));

    const esp_timer_create_args_t shovel_timer_args = {
        .callback = &ForkliftController::OnShovelStopTimer,
        .arg = this,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "forklift_shovel",
        .skip_unhandled_events = true,
    };
    ESP_ERROR_CHECK(esp_timer_create(&shovel_timer_args, &shovel_stop_timer_));

    RegisterMcpTools();
}

ForkliftController::~ForkliftController() {
    StopAll();

    if (drive_stop_timer_ != nullptr) {
        esp_timer_stop(drive_stop_timer_);
        esp_timer_delete(drive_stop_timer_);
    }
    if (shovel_stop_timer_ != nullptr) {
        esp_timer_stop(shovel_stop_timer_);
        esp_timer_delete(shovel_stop_timer_);
    }

    delete left_motor_;
    delete right_motor_;
}

void ForkliftController::InitializeMotors() {
    const ledc_timer_config_t motor_timer = {
        .speed_mode = kLedcMode,
        .duty_resolution = kMotorDutyResolution,
        .timer_num = kMotorTimer,
        .freq_hz = kMotorPwmFrequencyHz,
        .clk_cfg = LEDC_AUTO_CLK,
        .deconfigure = false,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&motor_timer));

    const TrackMotor motors[] = {*left_motor_, *right_motor_};
    for (const auto& motor : motors) {
        const ledc_channel_config_t forward_channel = {
            .gpio_num = motor.forward_gpio,
            .speed_mode = kLedcMode,
            .channel = motor.forward_channel,
            .intr_type = LEDC_INTR_DISABLE,
            .timer_sel = kMotorTimer,
            .duty = 0,
            .hpoint = 0,
            .flags = {
                .output_invert = 0,
            },
        };
        ESP_ERROR_CHECK(ledc_channel_config(&forward_channel));

        const ledc_channel_config_t reverse_channel = {
            .gpio_num = motor.reverse_gpio,
            .speed_mode = kLedcMode,
            .channel = motor.reverse_channel,
            .intr_type = LEDC_INTR_DISABLE,
            .timer_sel = kMotorTimer,
            .duty = 0,
            .hpoint = 0,
            .flags = {
                .output_invert = 0,
            },
        };
        ESP_ERROR_CHECK(ledc_channel_config(&reverse_channel));
    }
}

void ForkliftController::InitializeServo() {
    const ledc_timer_config_t servo_timer = {
        .speed_mode = kLedcMode,
        .duty_resolution = kServoDutyResolution,
        .timer_num = kServoTimer,
        .freq_hz = kServoPwmFrequencyHz,
        .clk_cfg = LEDC_AUTO_CLK,
        .deconfigure = false,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&servo_timer));

    const ledc_channel_config_t servo_channel = {
        .gpio_num = shovel_servo_gpio_,
        .speed_mode = kLedcMode,
        .channel = LEDC_CHANNEL_5,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = kServoTimer,
        .duty = ServoSpeedToDuty(0),
        .hpoint = 0,
        .flags = {
            .output_invert = 0,
        },
    };
    ESP_ERROR_CHECK(ledc_channel_config(&servo_channel));
}

void ForkliftController::RegisterMcpTools() {
    auto& mcp_server = McpServer::GetInstance();

    mcp_server.AddTool("self.forklift.get_status",
        "获取当前铲车履带和铲斗状态。",
        PropertyList(),
        [this](const PropertyList&) -> ReturnValue {
            return GetStatusJson();
        });

    mcp_server.AddTool("self.forklift.drive",
        "控制铲车运动方向。direction 可选 forward、backward、turn_left、turn_right、stop。默认使用短时动作，避免持续运动。为防止履带电机低占空比不转动，所有非零速度都会自动提升到板级最小 PWM 阈值。",
        PropertyList({
            Property("direction", kPropertyTypeString),
            Property("speed", kPropertyTypeInteger, 60, 0, 100),
            Property("duration_ms", kPropertyTypeInteger, 800, 0, kMaxDurationMs),
        }),
        [this](const PropertyList& properties) -> ReturnValue {
            auto direction = properties["direction"].value<std::string>();
            int speed = properties["speed"].value<int>();
            int duration_ms = properties["duration_ms"].value<int>();
            auto [left_speed, right_speed] = DriveDirectionToTracks(direction, speed);
            SetTracks(left_speed, right_speed, direction == "stop" ? 0 : duration_ms);
            return GetStatusJson();
        });

    mcp_server.AddTool("self.forklift.set_tracks",
        "直接控制左右履带。left_speed 和 right_speed 范围是 -100 到 100，正数前进，负数后退，0 停止。为防止电机低占空比不转动，所有非零速度都会自动提升到板级最小 PWM 阈值。",
        PropertyList({
            Property("left_speed", kPropertyTypeInteger, -100, 100),
            Property("right_speed", kPropertyTypeInteger, -100, 100),
            Property("duration_ms", kPropertyTypeInteger, 0, 0, kMaxDurationMs),
        }),
        [this](const PropertyList& properties) -> ReturnValue {
            SetTracks(
                properties["left_speed"].value<int>(),
                properties["right_speed"].value<int>(),
                properties["duration_ms"].value<int>());
            return GetStatusJson();
        });

    mcp_server.AddTool("self.forklift.set_shovel",
        "控制前铲。direction 可选 up、down、stop。当前使用 360 度连续舵机，没有位置反馈，默认只转动一小段时间后自动停止。为防止舵机低速时不动作，所有非零速度都会自动提升到板级最小转速阈值。",
        PropertyList({
            Property("direction", kPropertyTypeString),
            Property("speed", kPropertyTypeInteger, 60, 0, 100),
            Property("duration_ms", kPropertyTypeInteger, 300, 0, kMaxDurationMs),
        }),
        [this](const PropertyList& properties) -> ReturnValue {
            auto direction = properties["direction"].value<std::string>();
            int speed = properties["speed"].value<int>();
            int duration_ms = properties["duration_ms"].value<int>();
            int shovel_speed = ShovelDirectionToSpeed(direction, speed);
            SetShovel(shovel_speed, direction == "stop" ? 0 : duration_ms);
            return GetStatusJson();
        });

    mcp_server.AddTool("self.forklift.nudge_shovel",
        "让前铲小幅点动一次。适用于用户说抬一点点、降一点点、稍微抬高一点、稍微放低一点。direction 可选 up 或 down。速度和持续时间使用板级预置参数。",
        PropertyList({
            Property("direction", kPropertyTypeString)
        }),
        [this](const PropertyList& properties) -> ReturnValue {
            auto direction = properties["direction"].value<std::string>();
            int shovel_speed = ShovelDirectionToSpeed(direction, ShovelNudgeSpeedPercent());
            SetShovel(shovel_speed, ShovelNudgeDurationMs());
            return GetStatusJson();
        });

    mcp_server.AddTool("self.forklift.stop_all",
        "立即停止左右履带和铲斗舵机。",
        PropertyList(),
        [this](const PropertyList&) -> ReturnValue {
            StopAll();
            return GetStatusJson();
        });
}

void ForkliftController::SetTrackMotorSpeed(TrackMotor& motor, int speed) {
    speed = ClampSignedPercent(speed);
    const uint32_t duty = PercentToMotorDuty(speed >= 0 ? speed : -speed);

    if (speed > 0) {
        ledc_set_duty(kLedcMode, motor.reverse_channel, 0);
        ledc_update_duty(kLedcMode, motor.reverse_channel);
        ledc_set_duty(kLedcMode, motor.forward_channel, duty);
        ledc_update_duty(kLedcMode, motor.forward_channel);
    } else if (speed < 0) {
        ledc_set_duty(kLedcMode, motor.forward_channel, 0);
        ledc_update_duty(kLedcMode, motor.forward_channel);
        ledc_set_duty(kLedcMode, motor.reverse_channel, duty);
        ledc_update_duty(kLedcMode, motor.reverse_channel);
    } else {
        ledc_set_duty(kLedcMode, motor.forward_channel, 0);
        ledc_update_duty(kLedcMode, motor.forward_channel);
        ledc_set_duty(kLedcMode, motor.reverse_channel, 0);
        ledc_update_duty(kLedcMode, motor.reverse_channel);
    }
}

void ForkliftController::SetTracks(int left_speed, int right_speed, int duration_ms) {
    std::lock_guard<std::mutex> lock(mutex_);

    StopTimer(drive_stop_timer_);
    left_speed_ = NormalizeTrackSpeed(left_speed);
    right_speed_ = NormalizeTrackSpeed(right_speed);
    SetTrackMotorSpeed(*left_motor_, left_speed_);
    SetTrackMotorSpeed(*right_motor_, right_speed_);

    const int clamped_duration = ClampDurationMs(duration_ms);
    if ((left_speed_ != 0 || right_speed_ != 0) && clamped_duration > 0) {
        StartOneShotTimer(drive_stop_timer_, clamped_duration);
    }

    ESP_LOGI(TAG, "Tracks L=%d R=%d duration=%dms", left_speed_, right_speed_, clamped_duration);
}

void ForkliftController::StopTracks() {
    std::lock_guard<std::mutex> lock(mutex_);

    StopTimer(drive_stop_timer_);
    left_speed_ = 0;
    right_speed_ = 0;
    SetTrackMotorSpeed(*left_motor_, 0);
    SetTrackMotorSpeed(*right_motor_, 0);
}

void ForkliftController::SetShovel(int speed, int duration_ms) {
    std::lock_guard<std::mutex> lock(mutex_);

    StopTimer(shovel_stop_timer_);
    shovel_speed_ = NormalizeShovelSpeed(speed);
    ledc_set_duty(kLedcMode, LEDC_CHANNEL_5, ServoSpeedToDuty(shovel_speed_));
    ledc_update_duty(kLedcMode, LEDC_CHANNEL_5);

    const int clamped_duration = ClampDurationMs(duration_ms);
    if (shovel_speed_ != 0 && clamped_duration > 0) {
        StartOneShotTimer(shovel_stop_timer_, clamped_duration);
    }

    ESP_LOGI(TAG, "Shovel speed=%d duration=%dms", shovel_speed_, clamped_duration);
}

void ForkliftController::StopShovel() {
    std::lock_guard<std::mutex> lock(mutex_);

    StopTimer(shovel_stop_timer_);
    shovel_speed_ = 0;
    ledc_set_duty(kLedcMode, LEDC_CHANNEL_5, ServoSpeedToDuty(0));
    ledc_update_duty(kLedcMode, LEDC_CHANNEL_5);
}

void ForkliftController::StopAll() {
    StopTracks();
    StopShovel();
}

void ForkliftController::StartOneShotTimer(esp_timer_handle_t timer, int duration_ms) {
    StopTimer(timer);
    ESP_ERROR_CHECK(esp_timer_start_once(timer, static_cast<uint64_t>(duration_ms) * 1000ULL));
}

void ForkliftController::StopTimer(esp_timer_handle_t timer) {
    if (timer == nullptr) {
        return;
    }
    esp_err_t err = esp_timer_stop(timer);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_ERROR_CHECK(err);
    }
}

void ForkliftController::OnDriveStopTimer(void* arg) {
    static_cast<ForkliftController*>(arg)->StopTracks();
}

void ForkliftController::OnShovelStopTimer(void* arg) {
    static_cast<ForkliftController*>(arg)->StopShovel();
}

cJSON* ForkliftController::GetStatusJson() const {
    std::lock_guard<std::mutex> lock(mutex_);

    auto root = cJSON_CreateObject();

    auto tracks = cJSON_CreateObject();
    auto left = cJSON_CreateObject();
    cJSON_AddNumberToObject(left, "speed", left_speed_);
    cJSON_AddStringToObject(left, "direction", TrackDirectionName(left_speed_));
    cJSON_AddItemToObject(tracks, "left", left);

    auto right = cJSON_CreateObject();
    cJSON_AddNumberToObject(right, "speed", right_speed_);
    cJSON_AddStringToObject(right, "direction", TrackDirectionName(right_speed_));
    cJSON_AddItemToObject(tracks, "right", right);
    cJSON_AddItemToObject(root, "tracks", tracks);

    auto shovel = cJSON_CreateObject();
    cJSON_AddNumberToObject(shovel, "speed", shovel_speed_);
    cJSON_AddStringToObject(shovel, "direction", ShovelDirectionName(shovel_speed_));
    cJSON_AddItemToObject(root, "shovel", shovel);

    auto pins = cJSON_CreateObject();
    cJSON_AddNumberToObject(pins, "left_forward_pwm", left_motor_->forward_gpio);
    cJSON_AddNumberToObject(pins, "left_reverse_pwm", left_motor_->reverse_gpio);
    cJSON_AddNumberToObject(pins, "right_forward_pwm", right_motor_->forward_gpio);
    cJSON_AddNumberToObject(pins, "right_reverse_pwm", right_motor_->reverse_gpio);
    cJSON_AddNumberToObject(pins, "shovel_servo_pwm", shovel_servo_gpio_);
    cJSON_AddItemToObject(root, "pins", pins);

    return root;
}
