# Bread Compact WiFi Cam Forklift Control

本文档说明 `BOARD_TYPE_BREAD_COMPACT_WIFI_CAM` 的铲车控制扩展。

## 1. 控制对象

当前扩展支持 3 个外设：

- 左履带电机
- 右履带电机
- 前铲 360 度连续舵机

其中：

- 两个履带电机均使用 2 路 GPIO 控制
- 一个 GPIO 输出 PWM，占空比决定速度
- 另一个 GPIO 保持低电平，用于决定方向
- 前铲使用 1 路 GPIO 输出 50Hz PWM 控制连续舵机转速和方向

## 2. GPIO 分配

板级配置位于 `main/boards/bread-compact-wifi-s3cam/config.h`。

当前分配如下：

- 左履带正转 PWM: `GPIO14`
- 左履带反转 PWM: `GPIO43` (`TXD0`)
- 右履带正转 PWM: `GPIO44`
- 右履带反转 PWM: `GPIO46`
- 铲斗舵机 PWM: `GPIO48`

注意事项：

- `GPIO48` 已从板载 RGB LED 改作舵机输出，因此本板状态 LED 已禁用
- `GPIO43` 是 `UART0 TXD0`。当前工程已关闭 `UART0 console` 和 `Boot ROM log`，用于避免该脚被系统日志占用；如果后续重新打开 UART0 日志，这个脚会再次和左履带反转控制冲突
- `GPIO46` 是 strapping pin，外部电机驱动电路在上电和复位阶段必须保持高阻，不能反向强拉电平
- 摄像头、显示、音频、PSRAM 已占用大量 IO，本方案是在当前板型下可行的最小冲突分配

履带最低 PWM 阈值：

- `FORKLIFT_TRACK_MIN_PWM_PERCENT`
- 当前默认值：`35`
- 含义：当 `left_speed/right_speed` 或 `drive.speed` 为非零且绝对值低于该阈值时，系统会自动提升到该最小值，避免电机因占空比过低完全不转

前铲舵机最低转速阈值：

- `FORKLIFT_SHOVEL_MIN_SPEED_PERCENT`
- 当前默认值：`30`
- 含义：当 `set_shovel.speed` 为非零且绝对值低于该阈值时，系统会自动提升到该最小值，避免连续舵机低速时完全不动作

前铲点动预置参数：

- `FORKLIFT_SHOVEL_NUDGE_SPEED_PERCENT`
- 当前默认值：`45`
- 含义：`self.forklift.nudge_shovel` 使用的预置点动速度

- `FORKLIFT_SHOVEL_NUDGE_DURATION_MS`
- 当前默认值：`180`
- 含义：`self.forklift.nudge_shovel` 使用的预置点动时长

## 3. MCP 工具

设备启动后会注册以下 MCP 工具：

- `self.forklift.get_status`
- `self.forklift.drive`
- `self.forklift.set_tracks`
- `self.forklift.set_shovel`
- `self.forklift.nudge_shovel`
- `self.forklift.stop_all`

### 3.1 `self.forklift.get_status`

返回当前左右履带和铲斗状态，以及 GPIO 分配信息。

### 3.2 `self.forklift.drive`

用于常见整车动作。

参数：

- `direction`: `forward|backward|turn_left|turn_right|stop`
- `speed`: `0-100`
- `duration_ms`: `0-30000`

说明：

- 默认建议传较短的 `duration_ms`
- 到时系统会自动停止履带，避免持续运动失控

### 3.3 `self.forklift.set_tracks`

用于直接控制左右履带。

参数：

- `left_speed`: `-100..100`
- `right_speed`: `-100..100`
- `duration_ms`: `0-30000`

说明：

- 正数表示前进
- 负数表示后退
- `0` 表示停止
- 任意非零速度如果低于 `FORKLIFT_TRACK_MIN_PWM_PERCENT`，会被自动抬高到该阈值

### 3.4 `self.forklift.set_shovel`

用于控制前铲连续舵机。

参数：

- `direction`: `up|down|stop`
- `speed`: `0-100`
- `duration_ms`: `0-30000`

说明：

- 当前使用 360 度连续舵机，没有角度反馈
- 实际上控制的是转动方向和转速，不是绝对角度
- 默认应配合较短的 `duration_ms` 使用
- 任意非零速度如果低于 `FORKLIFT_SHOVEL_MIN_SPEED_PERCENT`，会被自动抬高到该阈值

### 3.5 `self.forklift.nudge_shovel`

用于前铲小幅点动，适合“抬一点点”“降一点点”这类语义。

参数：

- `direction`: `up|down`

说明：

- 速度使用 `FORKLIFT_SHOVEL_NUDGE_SPEED_PERCENT`
- 时长使用 `FORKLIFT_SHOVEL_NUDGE_DURATION_MS`
- 到时自动停止，不需要额外传 `speed` 和 `duration_ms`

### 3.6 `self.forklift.stop_all`

立即停止左右履带和前铲舵机。

## 4. 语音侧调用建议

如果语音模型要控制铲车，建议遵循下面的调用习惯：

- 常规前进、后退、转向：优先使用 `self.forklift.drive`
- 精细差速控制：使用 `self.forklift.set_tracks`
- 抬铲、落铲：使用 `self.forklift.set_shovel`
- 抬一点点、落一点点：优先使用 `self.forklift.nudge_shovel`
- 执行动作前，如需确认状态：先调用 `self.forklift.get_status`
- 用户说“停下”“全部停止”：调用 `self.forklift.stop_all`

## 5. 舵机方向校准

如果前铲实际方向和 MCP 工具定义相反，可修改：

- `FORKLIFT_SHOVEL_SERVO_INVERT_DIRECTION`

位置：

- `main/boards/bread-compact-wifi-s3cam/config.h`

将其改为 `true` 后重新编译。
