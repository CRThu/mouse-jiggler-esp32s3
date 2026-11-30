# STM32F103C8T6 至 ESP32-S3 USB HID 防休眠鼠标移植重构计划

> **文档定位**：本计划用于交接给下游开发 Agent。下游 Agent 无法访问原 STM32 工程，因此本文档已完整提取原工程的 USB 协议配置、业务逻辑、精确时序与边界条件。

---

## 1. 移植目标与技术栈对齐要求

### 1.1 核心目标
将原运行于 STM32F103C8T6 的 **USB HID 防休眠鼠标（Mouse Jiggler）** 固件完整移植到 **ESP32-S3** 平台，保持对上位机（Windows / macOS / Linux）的 USB 设备身份伪装、随机微幅晃动算法与 LED 状态指示逻辑完全等价。

### 1.2 开发框架前置确认（重要）
在初始化 ESP32-S3 工程前，需先与用户确认目标框架（二者二选一，不可混用）：
- **方案 A：ESP-IDF + `espressif/esp_tinyusb`**（推荐用于生产/工程化，原生 FreeRTOS 任务调度与硬件 RNG `esp_random()`）。
- **方案 B：Arduino-ESP32 + `USBHIDMouse`**（适合快速原型验证）。

---

## 2. 原工程核心参数与协议契约（SSOT）

下游 Agent 必须在 ESP32-S3 的 USB 描述符与初始化配置中严格对齐以下参数：

### 2.1 USB 设备身份与传输参数
| 参数项 | 原工程取值 | 说明 |
| :--- | :--- | :--- |
| **USB 速度** | Full Speed (12 Mbps) | ESP32-S3 内置 USB OTG 外设原生支持 FS |
| **设备类别** | HID (Human Interface Device) - Boot Mouse | 接口类 `0x03`，子类 `0x01` (Boot)，协议 `0x02` (Mouse) |
| **VID (`idVendor`)** | `0x0483` (十进制 `1155`) | 原工程配置值 |
| **PID (`idProduct`)** | `0x572B` (十进制 `22315`) | 原工程配置值 |
| **厂商字符串 (`iManufacturer`)** | `"Microsoft"` | 用于设备识别伪装 |
| **产品字符串 (`iProduct`)** | `"Microsoft Human interface"` | 原工程副本配置值 |
| **端点配置** | `IN` 端点 `0x81`，中断传输，最大包长 `4` 字节 | 轮询间隔 `bInterval = 10 ms` (`0x0A`) |

### 2.2 HID 报告格式（4 字节标准鼠标报告）
每次通过 USB HID 发送的报告固定为 **4 字节**：
```c
// report[0]: 按键位掩码 (bit0=左键, bit1=右键, bit2=中键, bit3..7=0 填充)
// report[1]: X 轴相对位移 (int8_t, 范围 -127 ~ +127)
// report[2]: Y 轴相对位移 (int8_t, 范围 -127 ~ +127)
// report[3]: 滚轮相对位移 (int8_t, 范围 -127 ~ +127)
uint8_t hid_report[4] = {0, 0, 0, 0};
```

> **提示**：ESP32-S3（TinyUSB）自带的标准鼠标描述符 `TUD_HID_REPORT_DESC_MOUSE()` 默认即为上述 4 字节 `[buttons, x, y, wheel]` 格式（无 Report ID 时为 4 字节；若使用带 Report ID 的通用复合描述符，需注意 `tud_hid_mouse_report()` 首参数传递对应的 `report_id`）。

<details>
<summary>原工程 74 字节 HID_MOUSE_ReportDesc 原始字节（仅供参考比对）</summary>

```c
static uint8_t HID_MOUSE_ReportDesc[74] = {
  0x05, 0x01, // USAGE_PAGE (Generic Desktop)
  0x09, 0x02, // USAGE (Mouse)
  0xA1, 0x01, // COLLECTION (Application)
  0x09, 0x01, //   USAGE (Pointer)
  0xA1, 0x00, //   COLLECTION (Physical)
  0x05, 0x09, //     USAGE_PAGE (Button)
  0x19, 0x01, //     USAGE_MINIMUM (Button 1)
  0x29, 0x03, //     USAGE_MAXIMUM (Button 3)
  0x15, 0x00, //     LOGICAL_MINIMUM (0)
  0x25, 0x01, //     LOGICAL_MAXIMUM (1)
  0x95, 0x03, //     REPORT_COUNT (3)
  0x75, 0x01, //     REPORT_SIZE (1)
  0x81, 0x02, //     INPUT (Data,Var,Abs)
  0x95, 0x01, //     REPORT_COUNT (1)
  0x75, 0x05, //     REPORT_SIZE (5)
  0x81, 0x01, //     INPUT (Cnst,Var,Abs)
  0x05, 0x01, //     USAGE_PAGE (Generic Desktop)
  0x09, 0x30, //     USAGE (X)
  0x09, 0x31, //     USAGE (Y)
  0x09, 0x38, //     USAGE (Wheel)
  0x15, 0x81, //     LOGICAL_MINIMUM (-127)
  0x25, 0x7F, //     LOGICAL_MAXIMUM (127)
  0x75, 0x08, //     REPORT_SIZE (8)
  0x95, 0x03, //     REPORT_COUNT (3)
  0x81, 0x06, //     INPUT (Data,Var,Rel)
  0xC0,       //   END_COLLECTION
  0x09, 0x3c, //   USAGE (Motion Wakeup)
  0x05, 0xff, //   USAGE_PAGE (Vendor Defined)
  0x09, 0x01, //   USAGE (Vendor Usage 1)
  0x15, 0x00, //   LOGICAL_MINIMUM (0)
  0x25, 0x01, //   LOGICAL_MAXIMUM (1)
  0x75, 0x01, //   REPORT_SIZE (1)
  0x95, 0x01, //   REPORT_COUNT (1) -> 原 STM32 中此处为 0x02, 0xb1, 0x22 等厂商特征保留位
  0x02, 0xb1,
  0x22, 0x75,
  0x06, 0x95,
  0x01, 0xb1,
  0x01, 0xc0  // END_COLLECTION
};
```

</details>

---

## 3. 原工程业务逻辑与精确时序

以下逻辑提取自 `stm32f103c8tx_hid - 副本/Src/main.c`（实际使用的稳定版本）：

### 3.1 启动初始化阶段
1. 初始化 GPIO（LED 引脚配置为推挽输出，默认低电平 `RESET`）与 USB HID 设备栈。
2. 初始化随机数生成器（原代码为 `srand(12345)`；**移植优化建议**：ESP32-S3 上改用 `esp_random()` 作为真随机源，避免每次上电轨迹完全固定）。
3. **上电 LED 自检闪烁**：
   - 循环翻转 LED **6 次**（即亮灭 3 个完整周期），每次翻转后延时 `200 ms`。
   - 结束后强制将 LED 置为 `RESET`（熄灭/低电平，注：具体亮灭电平取决于开发板 LED 为高有效还是低有效，移植时需结合目标板原理图确认）。

### 3.2 主循环状态机（防休眠核心算法）
```text
[进入主循环]
   │
   ▼
1. 随机选定本轮斜向移动方向（每次仅选 4 个斜角之一，不会出现 0 位移）：
   xpos = (rand() % 2) * 2 - 1;   // 等概率取 +1 或 -1
   ypos = (rand() % 2) * 2 - 1;   // 等概率取 +1 或 -1
   │
   ▼
2. 确定本轮连续移动步数：
   steps = (rand() % 20) + 10;    // 范围: 10 ~ 29 步
   │
   ▼
3. 步进循环 (for i = 0; i < steps; i++):
   ├─ a) 生成单步相对位移（按键与滚轮保持为 0）：
   │     dx = (int8_t)(xpos * (rand() % 11 + 1)); // ±1 ~ ±11 像素
   │     dy = (int8_t)(ypos * (rand() % 11 + 1)); // ±1 ~ ±11 像素
   ├─ b) 发送 HID 鼠标报告（仅在 USB 已挂载就绪时发送）
   ├─ c) 翻转一次 LED（指示发送动作）
   └─ d) 步间延时: 60 + (rand() % 10) ms          // 范围: 60 ~ 69 ms
   │
   ▼
4. 本轮结束处理与长休眠：
   ├─ a) 将 LED 复位为熄灭态 (RESET)
   └─ b) 休眠等待: (40 + (rand() % 80)) * 1000 ms // 范围: 40 ~ 119 秒
   │
   └─▶ 回到步骤 1
```

---

## 4. ESP32-S3 硬件与平台移植要点

1. **USB 硬件接口**：
   - ESP32-S3 原生 USB OTG 固定使用 **GPIO19 (`USB_D-`)** 和 **GPIO20 (`USB_D+`)**。
   - **严禁**将 USB 线插在带串口桥（CH340 / CP2102）的 UART 接口上调试 HID 功能；若板子是单 Type-C 口，需确认其直连 S3 原生 USB。
2. **USB 挂载就绪检测**：
   - STM32 原代码未检查 USB 挂载状态直接调用 `USBD_HID_SendReport()`；在 ESP32-S3 TinyUSB 中，发送前必须判断 `tud_mounted()` 与 `tud_hid_ready()`，未挂载或端点忙时跳过发送，避免底层断言或阻塞。
3. **板载 LED 差异**：
   - 原 STM32 板载为 `PC13` 普通 GPIO 单色 LED。
   - ESP32-S3 常见开发板多使用 **WS2812 RGB 灯珠**（如 GPIO48 / GPIO38）或普通 GPIO LED。移植前需与用户确认目标板 LED 引脚及驱动方式（普通 GPIO 或 RMT/LED_STRIP），并抽象出统一的 `led_set()` / `led_toggle()` 接口。
4. **延时与看门狗**：
   - 在长休眠（40~119 秒）期间，ESP32-S3 必须使用 FreeRTOS 阻塞延时 `vTaskDelay(pdMS_TO_TICKS(...))`（或 Arduino `delay()`），严禁死等空转触发 Task Watchdog (TWDT) 复位。

---

## 5. 分步执行计划

1. **环境与需求对齐**：向用户确认 ESP32-S3 开发框架（ESP-IDF 或 Arduino-ESP32）及目标板 LED 引脚类型。
2. **工程脚手架初始化**：创建新工程并配置 USB OTG（启用 TinyUSB HID Mouse，配置 VID `0x0483`、PID `0x572B`、厂商/产品字符串）。
3. **硬件抽象层实现**：封装 `led_init()` / `led_set()` / `led_toggle()` 与 `jiggler_rand_range(min, max)`（基于 `esp_random()`）。
4. **防休眠状态机实现**：按第 3 节逻辑实现上电闪烁、斜向微幅步进发送、40~119 秒随机休眠，加入 `tud_mounted()` 状态保护。
5. **编译与在环实测验证**：
   - 烧录后连接电脑原生 USB 口，检查设备管理器/系统信息中是否识别为 `Microsoft Human interface`（VID `0483`, PID `572B`）。
   - 观察上电 3 次 LED 闪烁是否正常。
   - 观察光标是否每隔 40~119 秒触发一次连续 10~29 步的微幅斜向移动，确认系统不进入屏保/休眠。
