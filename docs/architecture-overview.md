# XiaoZhi ESP32 项目架构总览

本文档用于帮助开发者快速理解 `xiaozhi-esp32` 仓库的整体结构、核心模块、运行机制与扩展点。

适合的阅读对象：

- 第一次进入仓库，想快速建立全局认知
- 需要移植到新板卡，想先看清板级抽象
- 需要接入自建服务端，想理解 WebSocket / MQTT+UDP / MCP 的分工
- 需要调试语音链路、UI、OTA、资源系统等核心模块

## 1. 项目定位

这是一个基于 ESP-IDF 的多板卡语音 AI 终端固件项目，核心能力包括：

- 语音唤醒与语音对话
- WebSocket 或 MQTT+UDP 两种云端通信协议
- 设备侧 MCP 能力暴露
- OTA 固件升级
- 资源包在线更新（字体、表情、背景、唤醒词模型等）
- 支持 Wi-Fi、ML307 4G、双网络切换等联网方式
- 支持大量 ESP32 系列开发板，包括 C3、S3、P4 等平台

项目说明和功能列表可先参考 [README.md](../README.md)。

## 2. 顶层目录结构

仓库顶层可以按“源码、文档、分区、依赖、构建产物”五类理解：

```text
xiaozhi-esp32/
├─ CMakeLists.txt                 # 顶层 CMake 入口，定义项目与版本
├─ README.md                      # 英文说明
├─ README_zh.md                   # 中文说明
├─ README_ja.md                   # 日文说明
├─ sdkconfig*                     # 构建配置与各平台默认配置
├─ main/                          # 核心固件源码
├─ docs/                          # 协议、扩展、板卡开发文档
├─ partitions/                    # 分区表定义（v2 为主）
├─ managed_components/            # 由 IDF Component Manager 拉取的第三方组件
├─ scripts/                       # 发布与辅助脚本
└─ build/                         # 本地构建输出目录
```

### 2.1 重点目录说明

#### `main/`

核心应用代码都在这里，包含：

- 应用主循环与状态机
- 音频采集、处理、编解码与播放
- 板级抽象与具体板卡实现
- 显示、LED、MCP、OTA、资产系统
- WebSocket / MQTT+UDP 通信协议实现

#### `docs/`

这是理解协议和扩展方式的关键补充目录，建议优先阅读：

- [custom-board.md](./custom-board.md): 新板卡适配方式
- [mcp-protocol.md](./mcp-protocol.md): MCP 交互流程
- [mcp-usage.md](./mcp-usage.md): MCP 实际使用说明
- [forklift-control-bread-compact-wifi-cam.md](./forklift-control-bread-compact-wifi-cam.md): WiFi CAM 板型铲车控制扩展示例
- [websocket.md](./websocket.md): WebSocket 协议说明
- [mqtt-udp.md](./mqtt-udp.md): MQTT+UDP 混合协议说明

#### `partitions/`

v2 分区表是当前主线，说明见 [partitions/v2/README.md](../partitions/v2/README.md)。

v2 的核心变化是新增 `assets` 分区，使字体、主题、音效、背景、emoji、唤醒词模型等内容可以通过网络更新，而不必重新刷写整包固件。

#### `managed_components/`

这里是项目依赖的第三方组件缓存目录，组件清单定义在 [main/idf_component.yml](../main/idf_component.yml)。

从架构角度看，重点不是逐个阅读这些目录，而是知道项目依赖了哪些能力：

- ESP-SR、音频编解码、音频效果处理
- 各类 LCD / Touch / Camera / LVGL 组件
- ML307、Wi-Fi 配网、按钮、旋钮、LED strip 等外设组件

#### `build/`

属于构建输出目录，包含：

- bootloader、分区、编译缓存
- 资源打包结果，如 `.ogg.S`、`.html.S`、证书等
- `compile_commands.json`、`build.ninja` 等工具链产物

理解架构时通常可以忽略该目录。

## 3. `main/` 目录模块地图

`main/` 可以拆成以下几个一级子系统：

```text
main/
├─ main.cc                        # app_main 入口
├─ application.*                  # 应用协调中心
├─ device_state*                  # 状态定义与状态机
├─ ota.*                          # OTA 检查、激活与升级
├─ settings.*                     # NVS 持久化封装
├─ system_info.*                  # 系统信息收集
├─ assets.*                       # 动态资源系统
├─ mcp_server.*                   # 设备侧 MCP 服务器
├─ audio/                         # 音频采集、处理、编解码、唤醒词
├─ protocols/                     # WebSocket / MQTT+UDP 抽象与实现
├─ display/                       # OLED/LCD/LVGL 显示系统
├─ led/                           # LED 抽象与实现
└─ boards/                        # 共享板级能力与具体板卡实现
```

### 3.1 核心源文件

- [main/main.cc](../main/main.cc): ESP-IDF 入口 `app_main`
- [main/application.h](../main/application.h), [main/application.cc](../main/application.cc): 整个系统的事件协调中心
- [main/device_state.h](../main/device_state.h), [main/device_state_machine.cc](../main/device_state_machine.cc): 设备状态定义与合法状态迁移
- [main/protocols/protocol.h](../main/protocols/protocol.h): 通信协议抽象接口
- [main/audio/audio_service.h](../main/audio/audio_service.h): 音频服务总控
- [main/mcp_server.cc](../main/mcp_server.cc): MCP 工具注册与消息解析

## 4. 启动流程

系统启动链路比较短，但 Application 会在初始化中把各个模块串起来。

### 4.1 启动入口

启动入口在 [main/main.cc](../main/main.cc#L14):

1. 初始化 NVS
2. 处理 NVS 异常时擦除并重建
3. 获取 `Application` 单例
4. 调用 `Initialize()`
5. 调用 `Run()` 进入主事件循环

### 4.2 Application 初始化职责

[main/application.cc](../main/application.cc#L61) 的 `Initialize()` 负责：

- 设置设备初始状态
- 通过 `Board::GetInstance()` 取到板级对象
- 初始化显示 UI，并显示设备基础信息
- 初始化音频服务并启动音频任务
- 注册音频回调：发送队列、唤醒词、VAD
- 注册状态变化监听
- 注册 MCP 公共工具和用户工具
- 向板级对象注入统一的网络事件回调
- 异步启动网络
- 启动时钟定时器，用于状态栏刷新与周期性调试输出

### 4.3 主事件循环

主循环在 [main/application.cc](../main/application.cc#L165)。

它基于 FreeRTOS `EventGroup` 驱动，核心事件包括：

- 网络连接 / 断开
- 激活完成
- 设备状态变化
- 开始 / 停止监听
- 切换聊天状态
- 唤醒词检测
- VAD 变化
- 音频发送
- 时钟 Tick
- 主线程调度任务

这意味着项目不是“每个模块各自乱跑”，而是由 Application 把状态变化与跨模块调用统一收口。

## 5. 设备状态机

设备状态定义在 [main/device_state.h](../main/device_state.h)：

- `starting`
- `wifi_configuring`
- `idle`
- `connecting`
- `listening`
- `speaking`
- `upgrading`
- `activating`
- `audio_testing`
- `fatal_error`

状态迁移规则由 [main/device_state_machine.cc](../main/device_state_machine.cc#L34) 中的 `IsValidTransition()` 严格约束，避免出现非法状态跳转。真正执行迁移在 [main/device_state_machine.cc](../main/device_state_machine.cc#L108)。

状态变化后，Application 会在 [main/application.cc](../main/application.cc#L855) 统一更新：

- 显示状态栏与表情
- LED 表现
- 是否启用语音处理
- 是否启用唤醒词检测
- 是否播放提示音

这套设计让“UI、LED、音频处理模式”跟随状态自动切换，而不是散落在各处手动判断。

## 6. 五个核心对象关系图

下面这张图聚焦五个最重要的对象：`Application`、`Board`、`Protocol`、`AudioService`、`McpServer`。

```mermaid
flowchart TD
    App["Application\n事件中心 / 状态协调"]
    Board["Board\n板级抽象 / 硬件能力"]
    Audio["AudioService\n采集 / 唤醒 / 编解码 / 播放"]
    Protocol["Protocol\nWebSocket 或 MQTT+UDP"]
    MCP["McpServer\n设备工具 / JSON-RPC"]
    Cloud["云端服务\nSTT / LLM / TTS / MCP Client"]

    App -->|获取 Display / LED / AudioCodec / Network| Board
    App -->|初始化、启停、模式切换| Audio
    App -->|开关音频通道、发送控制消息| Protocol
    App -->|注册工具、转发 mcp 消息| MCP

    Board -->|提供 AudioCodec / 显示 / 网络| Audio
    Board -->|提供状态查询与硬件控制入口| MCP

    Protocol -->|上行音频 / listen / abort / mcp| Cloud
    Cloud -->|下行音频 / stt / tts / llm / mcp| Protocol

    Protocol -->|音频包回调| App
    Protocol -->|JSON 消息回调| App

    App -->|收到 type=mcp 时 ParseMessage| MCP
    MCP -->|执行工具、查询状态、控制硬件| Board
    MCP -->|需要主动回包时经由 SendMcpMessage| App
```

### 6.1 如何理解这五个对象

#### Application

它是总调度器，不直接“拥有所有实现细节”，但负责把各模块组织起来。

它做的关键事情包括：

- 初始化模块
- 响应网络事件
- 在 `idle / connecting / listening / speaking` 间切换
- 决定什么时候打开或关闭音频通道
- 决定何时启用唤醒词、VAD、语音处理
- 将 `Protocol` 收到的不同类型 JSON 消息分发给 UI、MCP、系统命令处理等

#### Board

它是所有硬件差异的统一入口。不同板卡只需要实现同一组接口，就可以接入 Application 与其他通用模块。

#### Protocol

它抽象“如何与云端对话”。Application 不需要关心底层到底走 WebSocket 还是 MQTT+UDP，只需要调用统一接口：

- `OpenAudioChannel()`
- `SendAudio()`
- `SendStartListening()`
- `SendStopListening()`
- `SendAbortSpeaking()`
- `SendMcpMessage()`

#### AudioService

它是音频流水线的总控，不关心云端连接细节。它只负责把原始音频采集、唤醒词、VAD、AEC、Opus 编码、Opus 解码、音频播放组织起来。

#### McpServer

它是设备能力暴露层，负责：

- 工具注册
- 将本地硬件能力组织成 MCP 工具
- 解析来自云端的 JSON-RPC 调用
- 将工具返回值组织成标准响应

## 7. Board 抽象与板级适配

### 7.1 Board 是统一的硬件入口

板级抽象定义在 [main/boards/common/board.h](../main/boards/common/board.h#L62)。

`Board` 对上暴露统一接口：

- `GetAudioCodec()`
- `GetDisplay()`
- `GetLed()`
- `GetBacklight()`
- `GetNetwork()`
- `StartNetwork()`
- `SetNetworkEventCallback()`
- `GetBoardJson()`
- `GetDeviceStatusJson()`
- `SetPowerSaveLevel()`

这样 Application、McpServer、OTA、SystemInfo 并不依赖某块具体板卡，而只依赖 `Board` 抽象。

### 7.2 注册方式

具体板卡通过 [main/boards/common/board.h](../main/boards/common/board.h#L87) 中的 `DECLARE_BOARD(...)` 宏注册。`Board::GetInstance()` 会调用 `create_board()` 创建真实板卡实例。

这是一种“编译期选择 + 运行时统一接口”的结构。

### 7.3 共享板级能力

`main/boards/common/` 中包含各类通用板级能力：

- `wifi_board.*`: Wi-Fi 连接、热点配网、BLUFI、声学配网
- `ml307_board.*`: ML307 蜂窝模组联网
- `dual_network_board.*`: Wi-Fi / ML307 双网络切换
- `button.*`, `knob.*`: 用户输入
- `backlight.*`: 背光控制
- `adc_battery_monitor.*`, `axp2101.*`, `sy6970.*`: 电池与电源管理
- `camera.*`, `esp32_camera.*`, `esp_video.*`: 摄像头能力
- `power_save_timer.*`, `sleep_timer.*`: 省电相关

### 7.4 Wi-Fi、4G、双网络三类联网基座

#### Wi-Fi 基座

[main/boards/common/wifi_board.cc](../main/boards/common/wifi_board.cc#L52) 负责：

- 初始化 Wi-Fi manager
- 读取历史 SSID
- 自动连接或进入配网模式
- 统一转发扫描、连接、断开、进入配网模式等事件

进入配网模式的逻辑在 [main/boards/common/wifi_board.cc](../main/boards/common/wifi_board.cc#L159)。

#### 4G 基座

[main/boards/common/ml307_board.cc](../main/boards/common/ml307_board.cc#L134) 负责：

- 自动探测 ML307 模组
- 等待网络注册
- 查询运营商、CSQ、IMEI、ICCID 等信息
- 将蜂窝网络状态映射到统一的 `NetworkEvent`

#### 双网络板卡

[main/boards/common/dual_network_board.cc](../main/boards/common/dual_network_board.cc#L45) 支持 Wi-Fi 与 ML307 之间切换，并把选择结果持久化到 `Settings("network")`。

### 7.5 具体板卡示例：`bread-compact-wifi-lcd`

当前编辑器打开的板卡目录是：

- [main/boards/bread-compact-wifi-lcd/config.h](../main/boards/bread-compact-wifi-lcd/config.h)
- [main/boards/bread-compact-wifi-lcd/compact_wifi_board_lcd.cc](../main/boards/bread-compact-wifi-lcd/compact_wifi_board_lcd.cc#L62)

它可以作为理解板级适配的典型样板：

- 继承 `WifiBoard`
- `config.h` 中定义 I2S 引脚、LCD 引脚、LED、按键等硬件映射
- 构造函数中初始化 SPI、LCD、按键、MCP 扩展工具
- 重写 `GetLed()`、`GetAudioCodec()`、`GetDisplay()`、`GetBacklight()`

这个目录基本展示了“共享 Wi-Fi 能力 + 板卡自己的外设初始化”的标准写法。

## 8. 协议层：`Protocol` / WebSocket / MQTT+UDP

### 8.1 协议抽象

协议统一抽象在 [main/protocols/protocol.h](../main/protocols/protocol.h) 和 [main/protocols/protocol.cc](../main/protocols/protocol.cc)。

统一能力包括：

- 打开 / 关闭音频通道
- 发送音频流
- 发送 `listen start / stop`
- 发送 `abort`
- 发送 `mcp`
- 注册回调：音频包、JSON 消息、连接成功、连接关闭、网络错误

因此 Application 不需要感知底层协议类型。

### 8.2 WebSocket 协议

实现文件：

- [main/protocols/websocket_protocol.h](../main/protocols/websocket_protocol.h)
- [main/protocols/websocket_protocol.cc](../main/protocols/websocket_protocol.cc#L83)

关键特点：

- 打开通道时读取 `Settings("websocket")`
- 建立连接后发送 `hello`
- 等待服务端 `hello` 响应
- 文本帧传 JSON，二进制帧传 Opus 音频
- 支持版本 1/2/3 的二进制封装格式

配套文档见 [websocket.md](./websocket.md)。

### 8.3 MQTT+UDP 协议

实现文件：

- [main/protocols/mqtt_protocol.h](../main/protocols/mqtt_protocol.h)
- [main/protocols/mqtt_protocol.cc](../main/protocols/mqtt_protocol.cc#L215)

关键特点：

- MQTT 用于控制消息与 JSON 数据
- UDP 用于实时音频传输
- 使用 AES-CTR 加密音频数据
- `hello` 响应中携带 UDP 地址、端口、key、nonce
- 支持自动重连和 `goodbye` 关闭逻辑

配套文档见 [mqtt-udp.md](./mqtt-udp.md)。

### 8.4 协议如何被 Application 选中

在 [main/application.cc](../main/application.cc#L473)，Application 会读取 OTA 下发后的配置：

- 如果有 MQTT 配置，则创建 `MqttProtocol`
- 如果有 WebSocket 配置，则创建 `WebsocketProtocol`
- 如果都没有，则默认回退到 MQTT

也就是说：协议并不是写死在固件里的，而是“由激活接口返回配置决定”。

## 9. 音频系统：`AudioService`

音频系统的设计说明在 [main/audio/README.md](../main/audio/README.md)，建议单独精读。

### 9.1 音频系统职责

`AudioService` 负责：

- 从麦克风采集 PCM 数据
- 做唤醒词检测
- 做 VAD / AEC / 降噪等处理
- 将 PCM 编码为 Opus 并放入发送队列
- 接收 Opus 包并解码后播放
- 播放本地提示音

### 9.2 内部任务模型

音频子系统不是单线程，而是三条任务协作：

- `AudioInputTask`: 采集音频，喂给唤醒词或语音处理模块
- `AudioOutputTask`: 从播放队列取 PCM 数据输出到扬声器
- `OpusCodecTask`: 编码上行音频与解码下行音频

### 9.3 音频相关子目录

#### `audio/codecs/`

不同音频编解码芯片或无 codec 方案的硬件适配：

- `es8311`
- `es8374`
- `es8388`
- `es8389`
- `box_audio_codec`
- `dummy_audio_codec`
- `no_audio_codec`

#### `audio/processors/`

语音前处理模块：

- `afe_audio_processor`: 基于 AFE 的处理链
- `audio_debugger`: 调试用途
- `no_audio_processor`: 空实现

#### `audio/wake_words/`

唤醒词实现：

- `afe_wake_word`
- `esp_wake_word`
- `custom_wake_word`

### 9.4 音频与 Application 的关系

Application 不直接处理 PCM，它只做更高层的控制：

- 初始化音频服务
- 根据状态启用或禁用语音处理
- 从发送队列取 Opus 包交给 Protocol 发往服务端
- 将服务端下发的音频包交给 AudioService 解码播放

## 10. 显示与 LED 系统

### 10.1 Display 抽象

显示基类在 [main/display/display.h](../main/display/display.h)。对上统一暴露：

- `SetStatus()`
- `ShowNotification()`
- `SetEmotion()`
- `SetChatMessage()`
- `ClearChatMessages()`
- `SetTheme()`
- `UpdateStatusBar()`

实现分支主要包括：

- `oled_display.*`
- `lcd_display.*`
- `lvgl_display/*`

其中 LVGL 分支还包含：

- 主题管理
- 字体加载
- 图片、JPEG、GIF
- Emoji 集合

### 10.2 LED 抽象

LED 抽象在 [main/led/led.h](../main/led/led.h)，只要求实现 `OnStateChanged()`。

常见实现包括：

- `single_led`
- `gpio_led`
- `circular_strip`

Application 在状态变化时会调用板卡 LED 对象的 `OnStateChanged()`，从而让 LED 与设备状态同步。

## 11. MCP 设备能力层

MCP 相关源码在：

- [main/mcp_server.h](../main/mcp_server.h)
- [main/mcp_server.cc](../main/mcp_server.cc#L33)
- [docs/mcp-protocol.md](./mcp-protocol.md)

### 11.1 MCP 的定位

MCP 在这个项目里不是底层传输协议，而是运行在 WebSocket 或 MQTT 之上的“设备能力协议”。

云端可以通过 MCP：

- 获取设备状态
- 调整音量
- 调整亮度
- 切换主题
- 调用摄像头
- 重启设备
- 触发固件升级
- 设置资源下载地址

### 11.2 工具分层

MCP 工具大体分两类：

- 公共工具：通过 [main/mcp_server.cc](../main/mcp_server.cc#L33) 的 `AddCommonTools()` 注册，对模型可见
- 用户工具：通过 [main/mcp_server.cc](../main/mcp_server.cc#L128) 的 `AddUserOnlyTools()` 注册，只对用户可见

板卡也可以在自己的初始化函数里增加定制工具。

### 11.3 MCP 消息链路

Application 在初始化协议时，会把收到的 JSON 消息按 `type` 分发。若 `type == "mcp"`，则会把 payload 交给 McpServer 解析。

反过来，如果板卡工具或系统逻辑需要主动向云端返回 MCP 消息，会通过 `Application::SendMcpMessage()` 回到当前协议对象。

## 12. OTA、激活与设置存储

### 12.1 OTA 的职责

OTA 逻辑在：

- [main/ota.h](../main/ota.h)
- [main/ota.cc](../main/ota.cc#L77)
- [main/ota.cc](../main/ota.cc#L267)

它不只是“下载新固件”，还承担：

- 版本检查
- 激活码 / challenge 处理
- 保存 MQTT / WebSocket 参数
- 获取服务端时间
- 固件强制升级判断

### 12.2 ActivationTask 做了什么

Application 在网络就绪后会启动激活任务，大致顺序如下：

1. 创建 `Ota` 对象
2. 检查资产版本
3. 检查固件版本、激活信息、协议配置
4. 初始化协议对象
5. 发出激活完成事件，设备进入 `idle`

### 12.3 Settings 的作用

配置持久化封装在 [main/settings.h](../main/settings.h)。底层使用 NVS，典型命名空间包括：

- `board`: UUID 等板级信息
- `mqtt`: MQTT 服务器参数
- `websocket`: WebSocket 服务器参数
- `assets`: 资源下载地址
- `network`: 当前网络类型
- `wifi`: OTA 地址或 Wi-Fi 相关配置

## 13. 资产系统：v2 的关键能力

资产系统源码在：

- [main/assets.h](../main/assets.h)
- [main/assets.cc](../main/assets.cc#L53)
- [main/assets.cc](../main/assets.cc#L214)

分区说明见 [partitions/v2/README.md](../partitions/v2/README.md)。

### 13.1 为什么 v2 很重要

v2 把很多“原来只能固化在固件里的内容”改成了可在线更新内容，例如：

- 文字字体
- 图标字体
- 背景图
- emoji 集合
- 提示音
- 语言资源
- 唤醒词模型

### 13.2 运行机制

资产系统会：

- 寻找 `assets` 分区
- 校验分区数据
- 对 LVGL 设备通过 mmap 方式映射资源
- 读取 `index.json`
- 根据索引把字体、emoji、皮肤、背景等应用到显示主题
- 为语音系统加载 `srmodels`

这使得“固件逻辑”和“UI/模型资源”分离开来。

## 14. 构建系统如何选择板卡

板型与资源打包逻辑主要在 [main/CMakeLists.txt](../main/CMakeLists.txt#L2)、[main/CMakeLists.txt](../main/CMakeLists.txt#L88)、[main/CMakeLists.txt](../main/CMakeLists.txt#L893)。

构建层做了几件事：

- 汇总公共源文件
- 追加 `boards/common/*` 公共板级实现
- 根据 `CONFIG_BOARD_TYPE_*` 选择具体板卡目录与资源配置
- 决定字体、图标字体、默认 emoji、表情分辨率等
- 调用 `idf_component_register(...)` 完成组件注册
- 根据资源分区与配置打包 speaker assets

因此，这个项目的多板卡支持并不是靠大量 `#ifdef` 散落全仓库，而是通过：

- Kconfig / sdkconfig 选择板型
- CMake 注入对应板卡源码与资源参数
- `DECLARE_BOARD(...)` 在运行时暴露统一接口

## 15. 一次典型语音对话的时序

下面的时序图可以帮助理解“按键或唤醒词触发后，系统内部如何协作”。

```mermaid
sequenceDiagram
    participant User as 用户/按键/唤醒词
    participant App as Application
    participant Board as Board
    participant Audio as AudioService
    participant Proto as Protocol
    participant Cloud as 云端服务
    participant MCP as McpServer

    User->>App: 触发聊天 / 唤醒词
    App->>Proto: OpenAudioChannel()
    Proto->>Cloud: hello
    Cloud-->>Proto: hello + session_id + audio_params
    Proto-->>App: 音频通道已打开

    App->>Audio: EnableVoiceProcessing(true)
    App->>Proto: SendStartListening(mode)

    Audio-->>App: 上行音频包可发送
    App->>Proto: SendAudio(packet)
    Proto->>Cloud: Opus 音频流

    Cloud-->>Proto: STT / LLM / TTS / MCP
    Proto-->>App: JSON 或音频回调

    alt 返回 TTS 音频
        App->>Audio: PushPacketToDecodeQueue(packet)
        Audio-->>Board: 扬声器播放
    end

    alt 返回 MCP 工具调用
        App->>MCP: ParseMessage(payload)
        MCP->>Board: 查询状态 / 控制设备
        MCP->>App: SendMcpMessage(result)
        App->>Proto: SendMcpMessage(payload)
    end

    App->>Proto: CloseAudioChannel() 或 SendStopListening()
    App->>Audio: EnableVoiceProcessing(false)
    App->>Board: 更新显示、LED、状态栏
```

## 16. 建议的阅读路径

如果你准备继续深入源码，推荐按下面顺序阅读：

1. [README.md](../README.md)
2. [partitions/v2/README.md](../partitions/v2/README.md)
3. [main/main.cc](../main/main.cc)
4. [main/application.cc](../main/application.cc)
5. [main/device_state_machine.cc](../main/device_state_machine.cc)
6. [main/audio/README.md](../main/audio/README.md)
7. [main/protocols/websocket_protocol.cc](../main/protocols/websocket_protocol.cc)
8. [main/protocols/mqtt_protocol.cc](../main/protocols/mqtt_protocol.cc)
9. [main/mcp_server.cc](../main/mcp_server.cc)
10. [main/boards/common/board.h](../main/boards/common/board.h)
11. [main/boards/common/wifi_board.cc](../main/boards/common/wifi_board.cc)
12. [main/boards/bread-compact-wifi-lcd/config.h](../main/boards/bread-compact-wifi-lcd/config.h)
13. [main/boards/bread-compact-wifi-lcd/compact_wifi_board_lcd.cc](../main/boards/bread-compact-wifi-lcd/compact_wifi_board_lcd.cc)

## 17. 总结

从架构上看，这个项目最值得记住的是四点：

1. `Application` 是事件中心，不直接替代各模块，而是负责组织与调度。
2. `Board` 把硬件差异封装起来，让大量板卡可以共用同一套应用层逻辑。
3. `Protocol` 把底层通信方式抽象成统一接口，使 WebSocket 与 MQTT+UDP 可以共存。
4. `Assets + OTA + MCP` 三者让固件不仅能“联网说话”，还能“在线升级、动态换资源、远程暴露设备能力”。

如果把它当成一个系统来理解，可以记成一句话：

> `Application` 驱动状态机，借助 `Board` 访问硬件，借助 `AudioService` 处理声音，借助 `Protocol` 与云端对话，再通过 `McpServer` 把设备能力暴露给模型和用户。
