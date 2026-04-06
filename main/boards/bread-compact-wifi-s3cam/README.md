硬件基于基于ESP32S3CAM开发板，代码基于bread-compact-wifi-lcd修改
使用的摄像头是OV2640
注意因为摄像头占用IO较多，所以占用了ESP32S3的USB 19 20两个引脚
连线方式参考config.h文件中对引脚的定义

默认4路灯控继电器GPIO配置为 `14 / 3 / 35 / 36`，对应 `卧室 / 客厅 / 厨房 / 书房`。
如果你的继电器模块是低电平触发，可在 `config.h` 中把 `LIGHT_RELAY_ACTIVE_LEVEL` 改为 `0`。

 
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
