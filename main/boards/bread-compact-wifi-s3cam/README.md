硬件基于基于ESP32S3CAM开发板，代码基于bread-compact-wifi-lcd修改
使用的摄像头是OV2640
注意因为摄像头占用IO较多，所以占用了ESP32S3的USB 19 20两个引脚
连线方式参考config.h文件中对引脚的定义

当前配置已禁用摄像头，并把 4 路继电器GPIO设为 `11 / 12 / 13 / 14`，对应 `卧室 / 客厅 / 厨房 / 书房`。
该配置默认前提是摄像头硬件已经断开，否则不要把继电器接到这些原摄像头信号线上。
如果你的继电器模块是低电平触发，可在 `config.h` 中把 `LIGHT_RELAY_ACTIVE_LEVEL` 改为 `0`。

智能家居 Demo 默认外设接线如下：
- `DHT11` 数据脚 -> `GPIO15`
- `SG90` 信号脚 -> `GPIO16`
- `BMP180` `SDA` -> `GPIO17`，`SCL` -> `GPIO18`
- `BMP180` I2C 地址默认 `0x77`

语音示例：
- “当前温湿度是多少”
- “当前气压是多少”
- “打开窗帘” / “关闭窗帘”
- “把窗帘打开到一半”

网页控制：
- 设备连入局域网后，可在浏览器访问 `http://设备IP:8080/`
- 页面会显示温度、湿度、气压、4 路灯状态和窗帘状态
- 页面支持直接控制灯光开关和窗帘开合百分比

接线注意：
- `SG90` 建议单独 5V 供电，并与 ESP32 共地
- `DHT11` 数据线建议加 10K 上拉到 3.3V
- `BMP180` 建议使用 3.3V 供电

 
# 编译配置命令

**配置编译目标为 ESP32S3：**

```bash
idf.py set-target esp32s3
```

**打开 menuconfig：**

```bash
idf.py menuconfig
```

**选择板子：**

```bash
Xiaozhi Assistant -> Board Type ->面包板新版接线（WiFi）+ LCD + Camera
```

**编译烧入：**

```bash
idf.py build flash
```
