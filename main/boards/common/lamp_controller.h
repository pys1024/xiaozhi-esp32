#ifndef __LAMP_CONTROLLER_H__
#define __LAMP_CONTROLLER_H__

#include <cctype>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <vector>

#include <driver/gpio.h>

#include "mcp_server.h"

class LampController {
private:
    bool power_ = false;
    gpio_num_t gpio_num_;
    int active_level_;
    int inactive_level_;

public:
    LampController(gpio_num_t gpio_num, bool active_high = true)
        : gpio_num_(gpio_num), active_level_(active_high ? 1 : 0), inactive_level_(active_high ? 0 : 1) {
        gpio_config_t config = {
            .pin_bit_mask = (1ULL << gpio_num_),
            .mode = GPIO_MODE_OUTPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        ESP_ERROR_CHECK(gpio_config(&config));
        gpio_set_level(gpio_num_, inactive_level_);

        auto& mcp_server = McpServer::GetInstance();
        mcp_server.AddTool("self.lamp.get_state", "Get the power state of the lamp", PropertyList(), [this](const PropertyList&) -> ReturnValue {
            return std::string(power_ ? "{\"power\": true}" : "{\"power\": false}");
        });

        mcp_server.AddTool("self.lamp.turn_on", "Turn on the lamp", PropertyList(), [this](const PropertyList&) -> ReturnValue {
            power_ = true;
            gpio_set_level(gpio_num_, active_level_);
            return true;
        });

        mcp_server.AddTool("self.lamp.turn_off", "Turn off the lamp", PropertyList(), [this](const PropertyList&) -> ReturnValue {
            power_ = false;
            gpio_set_level(gpio_num_, inactive_level_);
            return true;
        });
    }
};

struct MultiLampConfig {
    const char* room_name;
    const char* display_name;
    gpio_num_t gpio_num;
};

class MultiLampController {
private:
    struct MultiLampState {
        std::string room_name;
        std::string display_name;
        gpio_num_t gpio_num = GPIO_NUM_NC;
        bool power = false;
        bool configured = false;
    };

    std::vector<MultiLampState> lamps_;
    int active_level_;
    int inactive_level_;

    static std::string NormalizeRoomToken(const std::string& room) {
        std::string normalized;
        normalized.reserve(room.size());
        bool last_separator = false;

        for (unsigned char ch : room) {
            if (ch < 128) {
                if (std::isalnum(ch)) {
                    normalized.push_back(static_cast<char>(std::tolower(ch)));
                    last_separator = false;
                } else if ((std::isspace(ch) || ch == '-' || ch == '_') && !normalized.empty() && !last_separator) {
                    normalized.push_back('_');
                    last_separator = true;
                }
            } else {
                normalized.push_back(static_cast<char>(ch));
                last_separator = false;
            }
        }

        while (!normalized.empty() && normalized.back() == '_') {
            normalized.pop_back();
        }
        return normalized;
    }

    static std::string CanonicalizeRoomName(const std::string& room) {
        const auto normalized = NormalizeRoomToken(room);

        if (normalized == "bedroom" || normalized == "master_bedroom" || normalized == "卧室" ||
            normalized == "卧室灯" || normalized == "主卧" || normalized == "主卧灯" ||
            normalized == "次卧" || normalized == "次卧灯") {
            return "bedroom";
        }

        if (normalized == "living_room" || normalized == "livingroom" || normalized == "客厅" ||
            normalized == "客厅灯" || normalized == "大厅" || normalized == "大厅灯") {
            return "living_room";
        }

        if (normalized == "kitchen" || normalized == "厨房" || normalized == "厨房灯") {
            return "kitchen";
        }

        if (normalized == "study" || normalized == "study_room" || normalized == "书房" ||
            normalized == "书房灯") {
            return "study";
        }

        if (normalized == "all" || normalized == "all_lights" || normalized == "全部" ||
            normalized == "全部灯" || normalized == "所有" || normalized == "所有灯" ||
            normalized == "全屋" || normalized == "全屋灯") {
            return "all";
        }

        return normalized;
    }

    MultiLampState* FindLamp(const std::string& room_name) {
        const auto canonical_room = CanonicalizeRoomName(room_name);
        for (auto& lamp : lamps_) {
            if (lamp.room_name == canonical_room) {
                return &lamp;
            }
        }
        return nullptr;
    }

    cJSON* BuildLampJson(const MultiLampState& lamp) const {
        cJSON* lamp_json = cJSON_CreateObject();
        cJSON_AddStringToObject(lamp_json, "room", lamp.room_name.c_str());
        cJSON_AddStringToObject(lamp_json, "name", lamp.display_name.c_str());
        cJSON_AddBoolToObject(lamp_json, "configured", lamp.configured);
        cJSON_AddBoolToObject(lamp_json, "power", lamp.power);
        if (lamp.configured) {
            cJSON_AddNumberToObject(lamp_json, "gpio", static_cast<int>(lamp.gpio_num));
        }
        return lamp_json;
    }

    cJSON* GetStateJson(const std::string& room_name) {
        const auto canonical_room = CanonicalizeRoomName(room_name);
        if (canonical_room == "all") {
            cJSON* json = cJSON_CreateObject();
            cJSON* lights = cJSON_CreateArray();
            bool any_on = false;
            for (const auto& lamp : lamps_) {
                if (lamp.power) {
                    any_on = true;
                }
                cJSON_AddItemToArray(lights, BuildLampJson(lamp));
            }
            cJSON_AddBoolToObject(json, "any_on", any_on);
            cJSON_AddItemToObject(json, "lights", lights);
            return json;
        }

        auto* lamp = FindLamp(canonical_room);
        if (lamp == nullptr) {
            throw std::runtime_error("Unsupported room: " + room_name);
        }
        return BuildLampJson(*lamp);
    }

    void SetLampPower(MultiLampState& lamp, bool on) {
        if (!lamp.configured) {
            throw std::runtime_error("Relay GPIO is not configured for room: " + lamp.room_name);
        }
        lamp.power = on;
        gpio_set_level(lamp.gpio_num, on ? active_level_ : inactive_level_);
    }

    void SetPower(const std::string& room_name, bool on) {
        const auto canonical_room = CanonicalizeRoomName(room_name);
        if (canonical_room == "all") {
            bool configured = false;
            for (auto& lamp : lamps_) {
                if (!lamp.configured) {
                    continue;
                }
                configured = true;
                SetLampPower(lamp, on);
            }
            if (!configured) {
                throw std::runtime_error("No relay GPIO is configured");
            }
            return;
        }

        auto* lamp = FindLamp(canonical_room);
        if (lamp == nullptr) {
            throw std::runtime_error("Unsupported room: " + room_name);
        }
        SetLampPower(*lamp, on);
    }

public:
    MultiLampController(std::initializer_list<MultiLampConfig> configs, bool active_high = true)
        : active_level_(active_high ? 1 : 0), inactive_level_(active_high ? 0 : 1) {
        lamps_.reserve(configs.size());
        for (const auto& config : configs) {
            MultiLampState lamp;
            lamp.room_name = config.room_name;
            lamp.display_name = config.display_name;
            lamp.gpio_num = config.gpio_num;
            lamp.configured = config.gpio_num != GPIO_NUM_NC;
            lamps_.push_back(lamp);
        }

        for (auto& lamp : lamps_) {
            if (!lamp.configured) {
                continue;
            }

            gpio_config_t config = {
                .pin_bit_mask = (1ULL << lamp.gpio_num),
                .mode = GPIO_MODE_OUTPUT,
                .pull_up_en = GPIO_PULLUP_DISABLE,
                .pull_down_en = GPIO_PULLDOWN_DISABLE,
                .intr_type = GPIO_INTR_DISABLE,
            };
            ESP_ERROR_CHECK(gpio_config(&config));
            gpio_set_level(lamp.gpio_num, inactive_level_);
        }

        auto& mcp_server = McpServer::GetInstance();
        mcp_server.AddTool(
            "self.light.get_state",
            "Get the relay light state. `room` can be bedroom(卧室), living_room(客厅), kitchen(厨房), study(书房), or all(全部).",
            PropertyList({Property("room", kPropertyTypeString, std::string("all"))}),
            [this](const PropertyList& properties) -> ReturnValue {
                return GetStateJson(properties["room"].value<std::string>());
            });

        mcp_server.AddTool(
            "self.light.turn_on",
            "Turn on a relay light by room name. Example requests: 打开卧室灯, 打开客厅灯, 打开所有灯. `room` can be bedroom(卧室), living_room(客厅), kitchen(厨房), study(书房), or all(全部).",
            PropertyList({Property("room", kPropertyTypeString, std::string("all"))}),
            [this](const PropertyList& properties) -> ReturnValue {
                SetPower(properties["room"].value<std::string>(), true);
                return true;
            });

        mcp_server.AddTool(
            "self.light.turn_off",
            "Turn off a relay light by room name. Example requests: 关闭卧室灯, 关闭客厅灯, 关闭所有灯. `room` can be bedroom(卧室), living_room(客厅), kitchen(厨房), study(书房), or all(全部).",
            PropertyList({Property("room", kPropertyTypeString, std::string("all"))}),
            [this](const PropertyList& properties) -> ReturnValue {
                SetPower(properties["room"].value<std::string>(), false);
                return true;
            });
    }

    cJSON* GetState(const std::string& room_name = "all") {
        return GetStateJson(room_name);
    }

    void SetRoomPower(const std::string& room_name, bool on) {
        SetPower(room_name, on);
    }
};

#endif // __LAMP_CONTROLLER_H__
