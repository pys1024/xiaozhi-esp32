#ifndef SMART_HOME_DEMO_CONTROLLER_H
#define SMART_HOME_DEMO_CONTROLLER_H

#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>

#include <driver/gpio.h>
#include <driver/i2c_master.h>
#include <driver/ledc.h>
#include <driver/uart.h>
#include <esp_err.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "mcp_server.h"

class Dht11Sensor {
private:
    uart_port_t uart_num_;
    gpio_num_t tx_gpio_num_;
    gpio_num_t rx_gpio_num_;
    bool cache_valid_ = false;
    float last_temperature_c_ = 0.0f;
    float last_humidity_percent_ = 0.0f;
    int64_t last_read_time_us_ = 0;

    static constexpr int64_t kMinimumReadIntervalUs = 2000000;
    static constexpr int kRxBufferSize = 256;

    bool ReadReply(std::string& reply, uint32_t timeout_ms) {
        uint8_t buffer[kRxBufferSize] = {0};
        int len = uart_read_bytes(uart_num_, buffer, sizeof(buffer) - 1, pdMS_TO_TICKS(timeout_ms));
        if (len <= 0) {
            return false;
        }
        buffer[len] = 0;
        reply.assign(reinterpret_cast<const char*>(buffer), len);
        return true;
    }

    bool ParseReply(const std::string& reply, float& temperature_c, float& humidity_percent) {
        float humidity = 0.0f;
        float temperature = 0.0f;

        if (std::sscanf(reply.c_str(), "R:%fRH %fC", &humidity, &temperature) == 2 ||
            std::sscanf(reply.c_str(), "R:%fRH%fC", &humidity, &temperature) == 2) {
            humidity_percent = humidity;
            temperature_c = temperature;
            return true;
        }

        auto marker = reply.find("R:");
        if (marker == std::string::npos) {
            return false;
        }

        std::string payload = reply.substr(marker);
        if (std::sscanf(payload.c_str(), "R:%fRH %fC", &humidity, &temperature) == 2 ||
            std::sscanf(payload.c_str(), "R:%fRH%fC", &humidity, &temperature) == 2) {
            humidity_percent = humidity;
            temperature_c = temperature;
            return true;
        }
        return false;
    }

    bool ReadOnce(float& temperature_c, float& humidity_percent) {
        static const char* kReadCommand = "Read\r\n";
        std::string reply;

        uart_flush_input(uart_num_);
        uart_write_bytes(uart_num_, kReadCommand, 6);
        if (!ReadReply(reply, 300)) {
            return false;
        }

        return ParseReply(reply, temperature_c, humidity_percent);
    }

public:
    Dht11Sensor(uart_port_t uart_num, gpio_num_t tx_gpio_num, gpio_num_t rx_gpio_num)
        : uart_num_(uart_num), tx_gpio_num_(tx_gpio_num), rx_gpio_num_(rx_gpio_num) {
        uart_config_t uart_config = {
            .baud_rate = 9600,
            .data_bits = UART_DATA_8_BITS,
            .parity = UART_PARITY_DISABLE,
            .stop_bits = UART_STOP_BITS_1,
            .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
            .source_clk = UART_SCLK_DEFAULT,
        };

        ESP_ERROR_CHECK(uart_driver_install(uart_num_, kRxBufferSize, 0, 0, nullptr, 0));
        ESP_ERROR_CHECK(uart_param_config(uart_num_, &uart_config));
        ESP_ERROR_CHECK(uart_set_pin(uart_num_, tx_gpio_num_, rx_gpio_num_, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));

        static const char* kManualModeCommand = "Hand\r\n";
        uart_flush_input(uart_num_);
        uart_write_bytes(uart_num_, kManualModeCommand, 6);
        vTaskDelay(pdMS_TO_TICKS(50));
        uart_flush_input(uart_num_);
    }

    bool Read(float& temperature_c, float& humidity_percent) {
        const int64_t now = esp_timer_get_time();
        if (cache_valid_ && (now - last_read_time_us_) < kMinimumReadIntervalUs) {
            temperature_c = last_temperature_c_;
            humidity_percent = last_humidity_percent_;
            return true;
        }

        for (int attempt = 0; attempt < 3; ++attempt) {
            if (ReadOnce(temperature_c, humidity_percent)) {
                cache_valid_ = true;
                last_temperature_c_ = temperature_c;
                last_humidity_percent_ = humidity_percent;
                last_read_time_us_ = esp_timer_get_time();
                return true;
            }
            vTaskDelay(pdMS_TO_TICKS(20));
        }

        if (cache_valid_) {
            temperature_c = last_temperature_c_;
            humidity_percent = last_humidity_percent_;
            return true;
        }
        return false;
    }
};

class Bmp180Sensor {
private:
    i2c_master_bus_handle_t i2c_bus_;
    uint8_t address_;
    i2c_master_dev_handle_t device_ = nullptr;
    bool calibration_loaded_ = false;

    int16_t ac1_ = 0;
    int16_t ac2_ = 0;
    int16_t ac3_ = 0;
    uint16_t ac4_ = 0;
    uint16_t ac5_ = 0;
    uint16_t ac6_ = 0;
    int16_t b1_ = 0;
    int16_t b2_ = 0;
    int16_t mb_ = 0;
    int16_t mc_ = 0;
    int16_t md_ = 0;

    static constexpr uint8_t kChipIdRegister = 0xD0;
    static constexpr uint8_t kExpectedChipId = 0x55;
    static constexpr uint8_t kControlRegister = 0xF4;
    static constexpr uint8_t kDataRegister = 0xF6;
    static constexpr uint8_t kTemperatureCommand = 0x2E;
    static constexpr int kOversampling = 1;

    static int16_t ReadSigned16(const uint8_t* data) {
        return static_cast<int16_t>((static_cast<uint16_t>(data[0]) << 8) | data[1]);
    }

    static uint16_t ReadUnsigned16(const uint8_t* data) {
        return static_cast<uint16_t>((static_cast<uint16_t>(data[0]) << 8) | data[1]);
    }

    bool EnsureDevice() {
        if (device_ != nullptr) {
            return true;
        }
        if (i2c_bus_ == nullptr) {
            return false;
        }

        i2c_device_config_t config = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = address_,
            .scl_speed_hz = 100 * 1000,
            .scl_wait_us = 0,
            .flags = {
                .disable_ack_check = 0,
            },
        };
        esp_err_t err = i2c_master_bus_add_device(i2c_bus_, &config, &device_);
        if (err != ESP_OK) {
            ESP_LOGW("Bmp180Sensor", "Add I2C device failed: %s", esp_err_to_name(err));
            device_ = nullptr;
            return false;
        }
        return true;
    }

    bool ReadBytes(uint8_t reg, uint8_t* data, size_t len) {
        if (!EnsureDevice()) {
            return false;
        }
        esp_err_t err = i2c_master_transmit_receive(device_, &reg, 1, data, len, 100);
        if (err != ESP_OK) {
            ESP_LOGW("Bmp180Sensor", "Read register 0x%02x failed: %s", reg, esp_err_to_name(err));
            return false;
        }
        return true;
    }

    bool WriteByte(uint8_t reg, uint8_t value) {
        if (!EnsureDevice()) {
            return false;
        }
        uint8_t data[2] = {reg, value};
        esp_err_t err = i2c_master_transmit(device_, data, sizeof(data), 100);
        if (err != ESP_OK) {
            ESP_LOGW("Bmp180Sensor", "Write register 0x%02x failed: %s", reg, esp_err_to_name(err));
            return false;
        }
        return true;
    }

    bool LoadCalibration() {
        if (calibration_loaded_) {
            return true;
        }

        uint8_t chip_id = 0;
        if (!ReadBytes(kChipIdRegister, &chip_id, 1) || chip_id != kExpectedChipId) {
            ESP_LOGW("Bmp180Sensor", "BMP180 not detected, chip id=0x%02x", chip_id);
            return false;
        }

        uint8_t buffer[22] = {0};
        if (!ReadBytes(0xAA, buffer, sizeof(buffer))) {
            return false;
        }

        ac1_ = ReadSigned16(&buffer[0]);
        ac2_ = ReadSigned16(&buffer[2]);
        ac3_ = ReadSigned16(&buffer[4]);
        ac4_ = ReadUnsigned16(&buffer[6]);
        ac5_ = ReadUnsigned16(&buffer[8]);
        ac6_ = ReadUnsigned16(&buffer[10]);
        b1_ = ReadSigned16(&buffer[12]);
        b2_ = ReadSigned16(&buffer[14]);
        mb_ = ReadSigned16(&buffer[16]);
        mc_ = ReadSigned16(&buffer[18]);
        md_ = ReadSigned16(&buffer[20]);

        calibration_loaded_ = (ac4_ != 0 && ac5_ != 0 && ac6_ != 0 && (mc_ != 0 || md_ != 0));
        return calibration_loaded_;
    }

public:
    explicit Bmp180Sensor(i2c_master_bus_handle_t i2c_bus, uint8_t address = 0x77)
        : i2c_bus_(i2c_bus), address_(address) {}

    bool Read(float& temperature_c, int& pressure_pa) {
        if (!LoadCalibration()) {
            return false;
        }

        if (!WriteByte(kControlRegister, kTemperatureCommand)) {
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(5));

        uint8_t temp_data[2] = {0};
        if (!ReadBytes(kDataRegister, temp_data, sizeof(temp_data))) {
            return false;
        }
        int32_t ut = (static_cast<int32_t>(temp_data[0]) << 8) | temp_data[1];

        if (!WriteByte(kControlRegister, static_cast<uint8_t>(0x34 + (kOversampling << 6)))) {
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(8));

        uint8_t pressure_data[3] = {0};
        if (!ReadBytes(kDataRegister, pressure_data, sizeof(pressure_data))) {
            return false;
        }
        int32_t up = ((static_cast<int32_t>(pressure_data[0]) << 16) |
            (static_cast<int32_t>(pressure_data[1]) << 8) |
            pressure_data[2]) >> (8 - kOversampling);

        int32_t x1 = ((ut - static_cast<int32_t>(ac6_)) * static_cast<int32_t>(ac5_)) >> 15;
        int32_t denominator = x1 + static_cast<int32_t>(md_);
        if (denominator == 0) {
            return false;
        }
        int32_t x2 = (static_cast<int32_t>(mc_) << 11) / denominator;
        int32_t b5 = x1 + x2;
        temperature_c = static_cast<float>((b5 + 8) >> 4) / 10.0f;

        int32_t b6 = b5 - 4000;
        x1 = (static_cast<int32_t>(b2_) * ((b6 * b6) >> 12)) >> 11;
        x2 = (static_cast<int32_t>(ac2_) * b6) >> 11;
        int32_t x3 = x1 + x2;
        int32_t b3 = ((((static_cast<int32_t>(ac1_) * 4) + x3) << kOversampling) + 2) >> 2;

        x1 = (static_cast<int32_t>(ac3_) * b6) >> 13;
        x2 = (static_cast<int32_t>(b1_) * ((b6 * b6) >> 12)) >> 16;
        x3 = ((x1 + x2) + 2) >> 2;
        uint32_t b4 = (static_cast<uint32_t>(ac4_) * static_cast<uint32_t>(x3 + 32768)) >> 15;
        if (b4 == 0) {
            return false;
        }

        int64_t b7 = static_cast<int64_t>(up - b3) * (50000 >> kOversampling);
        int32_t pressure = 0;
        if (b7 < 0x80000000LL) {
            pressure = static_cast<int32_t>((b7 << 1) / b4);
        } else {
            pressure = static_cast<int32_t>((b7 / b4) << 1);
        }

        x1 = (pressure >> 8) * (pressure >> 8);
        x1 = (x1 * 3038) >> 16;
        x2 = (-7357 * pressure) >> 16;
        pressure_pa = pressure + ((x1 + x2 + 3791) >> 4);
        return true;
    }
};

class CurtainServoController {
private:
    gpio_num_t gpio_num_;
    int closed_angle_;
    int open_angle_;
    int current_angle_;

    static int ClampAngle(int angle) {
        if (angle < 0) {
            return 0;
        }
        if (angle > 180) {
            return 180;
        }
        return angle;
    }

    void ApplyAngle(int angle) {
        const int clamped_angle = ClampAngle(angle);
        const uint32_t pulse_width_us = 500 + (2000U * static_cast<uint32_t>(clamped_angle)) / 180U;
        const uint32_t duty = (pulse_width_us * 8191U) / 20000U;
        ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, duty);
        ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
        current_angle_ = clamped_angle;
    }

public:
    CurtainServoController(gpio_num_t gpio_num, int closed_angle, int open_angle)
        : gpio_num_(gpio_num), closed_angle_(ClampAngle(closed_angle)), open_angle_(ClampAngle(open_angle)), current_angle_(ClampAngle(closed_angle)) {
        ledc_timer_config_t timer_config = {
            .speed_mode = LEDC_LOW_SPEED_MODE,
            .duty_resolution = LEDC_TIMER_13_BIT,
            .timer_num = LEDC_TIMER_1,
            .freq_hz = 50,
            .clk_cfg = LEDC_AUTO_CLK,
            .deconfigure = false,
        };
        ESP_ERROR_CHECK(ledc_timer_config(&timer_config));

        ledc_channel_config_t channel_config = {
            .gpio_num = gpio_num_,
            .speed_mode = LEDC_LOW_SPEED_MODE,
            .channel = LEDC_CHANNEL_1,
            .intr_type = LEDC_INTR_DISABLE,
            .timer_sel = LEDC_TIMER_1,
            .duty = 0,
            .hpoint = 0,
        };
        ESP_ERROR_CHECK(ledc_channel_config(&channel_config));
        ApplyAngle(current_angle_);
    }

    void MoveToAngle(int target_angle) {
        const int clamped_target = ClampAngle(target_angle);
        const int step = (clamped_target >= current_angle_) ? 2 : -2;

        while (current_angle_ != clamped_target) {
            int next_angle = current_angle_ + step;
            if ((step > 0 && next_angle > clamped_target) || (step < 0 && next_angle < clamped_target)) {
                next_angle = clamped_target;
            }
            ApplyAngle(next_angle);
            vTaskDelay(pdMS_TO_TICKS(15));
        }
    }

    void Open() {
        MoveToAngle(open_angle_);
    }

    void Close() {
        MoveToAngle(closed_angle_);
    }

    void SetPositionPercent(int position_percent) {
        if (position_percent < 0) {
            position_percent = 0;
        }
        if (position_percent > 100) {
            position_percent = 100;
        }
        int target_angle = closed_angle_ + ((open_angle_ - closed_angle_) * position_percent) / 100;
        MoveToAngle(target_angle);
    }

    int GetAngle() const {
        return current_angle_;
    }

    int GetPositionPercent() const {
        if (open_angle_ == closed_angle_) {
            return 0;
        }
        int position = ((current_angle_ - closed_angle_) * 100) / (open_angle_ - closed_angle_);
        if (position < 0) {
            return 0;
        }
        if (position > 100) {
            return 100;
        }
        return position;
    }
};

class SmartHomeDemoController {
private:
    Dht11Sensor dht11_sensor_;
    Bmp180Sensor bmp180_sensor_;
    CurtainServoController curtain_servo_;

    static cJSON* BuildTemperatureHumidityJson(float temperature_c, float humidity_percent) {
        cJSON* json = cJSON_CreateObject();
        cJSON_AddNumberToObject(json, "temperature_celsius", temperature_c);
        cJSON_AddNumberToObject(json, "humidity_percent", humidity_percent);
        return json;
    }

    static cJSON* BuildPressureJson(float temperature_c, int pressure_pa) {
        cJSON* json = cJSON_CreateObject();
        cJSON_AddNumberToObject(json, "sensor_temperature_celsius", temperature_c);
        cJSON_AddNumberToObject(json, "pressure_pa", pressure_pa);
        cJSON_AddNumberToObject(json, "pressure_hpa", static_cast<double>(pressure_pa) / 100.0);
        return json;
    }

    static cJSON* BuildEnvironmentJson(float temperature_c, float humidity_percent, int pressure_pa, float pressure_temperature_c) {
        cJSON* json = cJSON_CreateObject();
        cJSON_AddNumberToObject(json, "temperature_celsius", temperature_c);
        cJSON_AddNumberToObject(json, "humidity_percent", humidity_percent);
        cJSON_AddNumberToObject(json, "pressure_pa", pressure_pa);
        cJSON_AddNumberToObject(json, "pressure_hpa", static_cast<double>(pressure_pa) / 100.0);
        cJSON_AddNumberToObject(json, "pressure_sensor_temperature_celsius", pressure_temperature_c);
        return json;
    }

    cJSON* BuildCurtainJson() const {
        cJSON* json = cJSON_CreateObject();
        const int position = curtain_servo_.GetPositionPercent();
        cJSON_AddNumberToObject(json, "position_percent", position);
        cJSON_AddNumberToObject(json, "angle", curtain_servo_.GetAngle());
        cJSON_AddStringToObject(json, "state", position <= 0 ? "closed" : (position >= 100 ? "open" : "partially_open"));
        return json;
    }

    cJSON* BuildEnvironmentStateJson() {
        float temperature_c = 0.0f;
        float humidity_percent = 0.0f;
        float pressure_temperature_c = 0.0f;
        int pressure_pa = 0;

        if (!ReadTemperatureHumidity(temperature_c, humidity_percent)) {
            throw std::runtime_error("Failed to read DHT11 temperature and humidity");
        }
        if (!ReadPressure(pressure_temperature_c, pressure_pa)) {
            throw std::runtime_error("Failed to read BMP180 pressure");
        }

        return BuildEnvironmentJson(temperature_c, humidity_percent, pressure_pa, pressure_temperature_c);
    }

public:
    SmartHomeDemoController(uart_port_t dht11_uart_num, gpio_num_t dht11_uart_tx_gpio, gpio_num_t dht11_uart_rx_gpio,
        i2c_master_bus_handle_t sensor_i2c_bus, uint8_t bmp180_address,
        gpio_num_t curtain_servo_gpio, int curtain_closed_angle, int curtain_open_angle)
        : dht11_sensor_(dht11_uart_num, dht11_uart_tx_gpio, dht11_uart_rx_gpio),
          bmp180_sensor_(sensor_i2c_bus, bmp180_address),
          curtain_servo_(curtain_servo_gpio, curtain_closed_angle, curtain_open_angle) {
        auto& mcp_server = McpServer::GetInstance();

        mcp_server.AddTool(
            "self.sensor.get_temperature_humidity",
            "读取 DHT11 当前温度和湿度。当用户问‘当前温湿度是多少’、‘现在温度多少度’、‘现在湿度多少’时调用。",
            PropertyList(),
            [this](const PropertyList&) -> ReturnValue {
                float temperature_c = 0.0f;
                float humidity_percent = 0.0f;
                if (!ReadTemperatureHumidity(temperature_c, humidity_percent)) {
                    throw std::runtime_error("Failed to read DHT11 temperature and humidity");
                }
                return BuildTemperatureHumidityJson(temperature_c, humidity_percent);
            });

        mcp_server.AddTool(
            "self.sensor.get_pressure",
            "读取 BMP180 当前大气压。当用户问‘当前气压是多少’、‘现在大气压多少’时调用。",
            PropertyList(),
            [this](const PropertyList&) -> ReturnValue {
                float temperature_c = 0.0f;
                int pressure_pa = 0;
                if (!ReadPressure(temperature_c, pressure_pa)) {
                    throw std::runtime_error("Failed to read BMP180 pressure");
                }
                return BuildPressureJson(temperature_c, pressure_pa);
            });

        mcp_server.AddTool(
            "self.sensor.get_environment",
            "读取当前环境数据，包括温度、湿度和大气压。当用户询问当前环境情况时调用。",
            PropertyList(),
            [this](const PropertyList&) -> ReturnValue {
                return BuildEnvironmentStateJson();
            });

        mcp_server.AddTool(
            "self.curtain.get_state",
            "获取当前窗帘开合状态和舵机角度。",
            PropertyList(),
            [this](const PropertyList&) -> ReturnValue {
                return GetCurtainStateJson();
            });

        mcp_server.AddTool(
            "self.curtain.open",
            "打开窗帘，把窗帘转到打开位置。当用户说‘打开窗帘’、‘把窗帘拉开’时调用。",
            PropertyList(),
            [this](const PropertyList&) -> ReturnValue {
                return OpenCurtain();
            });

        mcp_server.AddTool(
            "self.curtain.close",
            "关闭窗帘，把窗帘转到关闭位置。当用户说‘关闭窗帘’、‘把窗帘关上’时调用。",
            PropertyList(),
            [this](const PropertyList&) -> ReturnValue {
                return CloseCurtain();
            });

        mcp_server.AddTool(
            "self.curtain.set_position",
            "设置窗帘开合百分比，0 表示全关，100 表示全开。比如用户说‘把窗帘打开到一半’时可设置为 50。",
            PropertyList({Property("position", kPropertyTypeInteger, 0, 100)}),
            [this](const PropertyList& properties) -> ReturnValue {
                return SetCurtainPosition(properties["position"].value<int>());
            });
    }

    bool ReadTemperatureHumidity(float& temperature_c, float& humidity_percent) {
        return dht11_sensor_.Read(temperature_c, humidity_percent);
    }

    bool ReadPressure(float& temperature_c, int& pressure_pa) {
        return bmp180_sensor_.Read(temperature_c, pressure_pa);
    }

    cJSON* GetEnvironmentJson() {
        return BuildEnvironmentStateJson();
    }

    cJSON* GetCurtainStateJson() {
        return BuildCurtainJson();
    }

    cJSON* OpenCurtain() {
        curtain_servo_.Open();
        return BuildCurtainJson();
    }

    cJSON* CloseCurtain() {
        curtain_servo_.Close();
        return BuildCurtainJson();
    }

    cJSON* SetCurtainPosition(int position_percent) {
        curtain_servo_.SetPositionPercent(position_percent);
        return BuildCurtainJson();
    }
};

#endif // SMART_HOME_DEMO_CONTROLLER_H
