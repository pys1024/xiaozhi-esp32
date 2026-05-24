#ifndef FORKLIFT_CONTROLLER_H_
#define FORKLIFT_CONTROLLER_H_

#include <driver/gpio.h>
#include <esp_timer.h>

#include <mutex>

struct cJSON;

class ForkliftController {
public:
    ForkliftController();
    ~ForkliftController();

    cJSON* GetStatusJson() const;

private:
    void InitializeMotors();
    void InitializeServo();
    void RegisterMcpTools();

    void SetTracks(int left_speed, int right_speed, int duration_ms = 0);
    void StopTracks();
    void SetShovel(int speed, int duration_ms = 0);
    void StopShovel();
    void StopAll();

    struct TrackMotor;

    void SetTrackMotorSpeed(TrackMotor& motor, int speed);
    void StartOneShotTimer(esp_timer_handle_t timer, int duration_ms);
    void StopTimer(esp_timer_handle_t timer);

    static void OnDriveStopTimer(void* arg);
    static void OnShovelStopTimer(void* arg);

    mutable std::mutex mutex_;
    TrackMotor* left_motor_ = nullptr;
    TrackMotor* right_motor_ = nullptr;
    gpio_num_t shovel_servo_gpio_ = GPIO_NUM_NC;
    int left_speed_ = 0;
    int right_speed_ = 0;
    int shovel_speed_ = 0;
    esp_timer_handle_t drive_stop_timer_ = nullptr;
    esp_timer_handle_t shovel_stop_timer_ = nullptr;
};

#endif // FORKLIFT_CONTROLLER_H_
