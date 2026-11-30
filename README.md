# mouse-jiggler-esp32s3

基于 **ESP-IDF** 与 **TinyUSB** 实现的 ESP32-S3 SuperMini 纯 USB HID 防休眠鼠标固件。设备仅枚举为标准 Boot Mouse HID 设备，不暴露 CDC 虚拟串口，并针对板载 WS2812 RGB 状态指示与低功耗运行进行了优化。

## 核心特性

- **纯 USB HID 设备**：关闭 CDC 虚拟串口，仅注册单个 Boot Mouse 接口（`VID: 0x0483`、`PID: 0x572B`、`Microsoft Human interface`）。
- **125 Hz 真鼠标手感**：采用 1000 Hz FreeRTOS 时基与 `8 ms` HID 端点轮询间隔，结合浮点亚像素累积与正弦加减速曲线，实现平滑无锯齿移动。
- **360° 任意角度与防漂移控制**：每轮从 `0°~359°` 随机选定方向平滑滑动（`45~80` 步），并在超出 `±220` 像素安全区时自动朝区内折返，既不漂移至屏幕边缘，也不机械归零。
- **硬件真随机间隔**：基于 ESP32-S3 硬件 TRNG (`esp_random()`) 生成 `40~119` 秒随机休眠间隔与随机轨迹参数。
- **低功耗配置**：CPU 主频锁定在 `80 MHz`（满足 USB OTG 48 MHz 与 APB 80 MHz 时钟约束的最低稳态频率），无射频开销。
- **WS2812 状态指示（GPIO48）**：
  - **开机 / 复位**：等待 USB 枚举就绪后，青色闪烁并控制鼠标画一个平滑小圆（`200` 步 × `8 ms`）。
  - **防休眠工作期**：绿灯随移动步进闪烁。
  - **休眠待机期**：绿色微光平滑呼吸灯。

## 工程结构

```text
.
├── CMakeLists.txt
├── README.md
├── sdkconfig.defaults          # 目标芯片、80MHz、1000Hz Tick、纯 HID 与 VID/PID 配置
└── main/
    ├── CMakeLists.txt
    ├── idf_component.yml       # espressif/led_strip & espressif/esp_tinyusb
    ├── board_led.h / .c        # GPIO48 WS2812 RMT 抽象驱动
    └── main.c                  # TinyUSB HID 描述符与防休眠状态机
```

## 环境与硬件要求

- **硬件**：ESP32-S3 SuperMini（通过原生 USB OTG `GPIO19/GPIO20` 直连电脑，板载 WS2812 位于 `GPIO48`）
- **SDK**：ESP-IDF `v6.0.1`（或 `>= 5.0`）

## 快速烧录（推荐：直接下载 Release 固件）

无需安装 ESP-IDF 编译环境，前往 [Releases](https://github.com/CRThu/mouse-jiggler-esp32s3/releases) 下载 `mouse_jiggler_esp32s3_v0.1.0_merged.bin`，按住 **`BOOT`** 再点按 **`RESET`** 进入下载模式后执行：

```powershell
esptool --chip esp32s3 -p COM18 -b 460800 write-flash 0x0 mouse_jiggler_esp32s3_v0.1.0_merged.bin
```

> 烧录完成后点按一次 **`RESET`** 键即可启动。

## 从源码编译与烧录

1. 激活 ESP-IDF 终端环境后，直接编译并烧录：

```powershell
idf.py build
idf.py -p COM18 flash
```

2. **重烧说明**：由于固件运行时已关闭 USB-Serial/JTAG 串口仅保留纯 HID 鼠标，后续更新固件时请先按住板载 **`BOOT`** 键，再点按 **`RESET`** 键（松开 `BOOT`）进入下载模式，待串口重新出现后执行 `idf.py -p <PORT> flash`，烧录完成后点按 **`RESET`** 即可运行。
