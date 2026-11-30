#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_random.h"
#include "tinyusb.h"
#include "tinyusb_default_config.h"
#include "class/hid/hid_device.h"
#include "board_led.h"

/* USB 设备身份契约（对齐原 STM32F103 工程 SSOT） */
#define USB_HID_VID          0x0483
#define USB_HID_PID          0x572B
#define USB_HID_EP_IN_ADDR   0x81
/* TinyUSB hid_mouse_report_t 为 5 字节(含 pan)，端点包长须 >= 5，取标准 8 字节 */
#define USB_HID_EP_MAX_SIZE  8
#define USB_HID_POLL_MS      8

/* 防休眠算法时序与步进参数（125Hz / 8ms 标准鼠标回报率） */
#define JIGGLER_REPORT_INTERVAL_MS  8
#define JIGGLER_CIRCLE_STEPS        200
#define JIGGLER_CIRCLE_RADIUS       70.0f
#define JIGGLER_CIRCLE_BLINK_STRIDE 20
#define JIGGLER_STEPS_MIN           45
#define JIGGLER_STEPS_MAX           80
#define JIGGLER_SPEED_MIN           3
#define JIGGLER_SPEED_MAX           6
#define JIGGLER_SLIDE_BLINK_STRIDE  8
#define JIGGLER_BOUND_RADIUS        220
#define JIGGLER_SLEEP_MIN_SEC       40
#define JIGGLER_SLEEP_MAX_SEC       119
#define JIGGLER_BREATH_TICK_MS      50
#define JIGGLER_BREATH_MIN_G        1
#define JIGGLER_BREATH_MAX_G        12

static const char *TAG = "hid_jiggler";

/* 无 Report ID 的标准 Boot Mouse 报告描述符，报文固定 4 字节 [buttons, x, y, wheel] */
static const uint8_t s_hid_report_descriptor[] = {
    TUD_HID_REPORT_DESC_MOUSE()
};

static const tusb_desc_device_t s_device_descriptor = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = 0x00,
    .bDeviceSubClass = 0x00,
    .bDeviceProtocol = 0x00,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = USB_HID_VID,
    .idProduct = USB_HID_PID,
    .bcdDevice = 0x0200,
    .iManufacturer = 0x01,
    .iProduct = 0x02,
    .iSerialNumber = 0x03,
    .bNumConfigurations = 0x01,
};

static const char *s_string_descriptor[] = {
    (char[]){0x09, 0x04},         // 0: English (0x0409)
    "Microsoft",                  // 1: iManufacturer
    "Microsoft Human interface",  // 2: iProduct
    "000000000001",               // 3: iSerialNumber
    "Microsoft Human interface",  // 4: HID Interface
};

#define TUSB_DESC_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_HID_DESC_LEN)

static const uint8_t s_hid_configuration_descriptor[] = {
    TUD_CONFIG_DESCRIPTOR(1, 1, 0, TUSB_DESC_TOTAL_LEN, TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),
    TUD_HID_DESCRIPTOR(0, 4, HID_ITF_PROTOCOL_MOUSE, sizeof(s_hid_report_descriptor),
                       USB_HID_EP_IN_ADDR, USB_HID_EP_MAX_SIZE, USB_HID_POLL_MS),
};

uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance)
{
    (void)instance;
    return s_hid_report_descriptor;
}

uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id,
                               hid_report_type_t report_type, uint8_t *buffer, uint16_t reqlen)
{
    (void)instance;
    (void)report_id;
    (void)report_type;
    (void)buffer;
    (void)reqlen;
    return 0;
}

void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id,
                           hid_report_type_t report_type, uint8_t const *buffer, uint16_t bufsize)
{
    (void)instance;
    (void)report_id;
    (void)report_type;
    (void)buffer;
    (void)bufsize;
}

/**
 * @brief 基于硬件 TRNG 生成 [min, max] 闭区间均匀随机整数
 */
static uint32_t jiggler_rand_range(uint32_t min, uint32_t max)
{
    uint32_t span = max - min + 1U;
    return min + (esp_random() % span);
}

/**
 * @brief 上电/复位后画一个平滑小圆（约 2.1 秒）并同步闪烁 LED，直观提示系统与 HID 就绪
 */
static void jiggler_boot_circle_demo(void)
{
    const float two_pi = 6.2831853f;
    int32_t prev_x = (int32_t)JIGGLER_CIRCLE_RADIUS;
    int32_t prev_y = 0;
    bool circle_led_on = false;

    for (int i = 1; i <= JIGGLER_CIRCLE_STEPS; i++) {
        float angle = two_pi * (float)i / (float)JIGGLER_CIRCLE_STEPS;
        int32_t cur_x = (int32_t)lroundf(JIGGLER_CIRCLE_RADIUS * cosf(angle));
        int32_t cur_y = (int32_t)lroundf(JIGGLER_CIRCLE_RADIUS * sinf(angle));
        int8_t dx = (int8_t)(cur_x - prev_x);
        int8_t dy = (int8_t)(cur_y - prev_y);
        prev_x = cur_x;
        prev_y = cur_y;

        if (tud_mounted() && tud_hid_ready()) {
            tud_hid_mouse_report(0, 0x00, dx, dy, 0, 0);
        }
        if (((i - 1) % JIGGLER_CIRCLE_BLINK_STRIDE) == 0) {
            circle_led_on = !circle_led_on;
            if (circle_led_on) {
                ESP_ERROR_CHECK(board_led_set_rgb(0, 10, 18));
            } else {
                ESP_ERROR_CHECK(board_led_set(false));
            }
        }
        vTaskDelay(pdMS_TO_TICKS(JIGGLER_REPORT_INTERVAL_MS));
    }
    ESP_ERROR_CHECK(board_led_set(false));
}

/**
 * @brief 休眠待机期间执行绿色微光呼吸灯，同时阻塞等待指定毫秒数
 */
static void jiggler_sleep_with_breathing(uint32_t sleep_ms)
{
    uint32_t elapsed = 0;
    int32_t level = JIGGLER_BREATH_MIN_G;
    int32_t dir = 1;

    while (elapsed < sleep_ms) {
        ESP_ERROR_CHECK(board_led_set_rgb(0, (uint8_t)level, 0));
        uint32_t step = (sleep_ms - elapsed < JIGGLER_BREATH_TICK_MS)
                            ? (sleep_ms - elapsed)
                            : JIGGLER_BREATH_TICK_MS;
        vTaskDelay(pdMS_TO_TICKS(step));
        elapsed += step;

        level += dir;
        if (level >= JIGGLER_BREATH_MAX_G) {
            level = JIGGLER_BREATH_MAX_G;
            dir = -1;
        } else if (level <= JIGGLER_BREATH_MIN_G) {
            level = JIGGLER_BREATH_MIN_G;
            dir = 1;
        }
    }
}

/**
 * @brief 为本轮滑动选定 360° 任意角度的单位方向向量，并在越界时朝安全区内折返
 */
static void jiggler_pick_direction_360(int32_t offset_x, int32_t offset_y, float *vx, float *vy)
{
    float angle = (float)jiggler_rand_range(0, 359) * (6.2831853f / 360.0f);
    float dx = cosf(angle);
    float dy = sinf(angle);

    if ((offset_x > JIGGLER_BOUND_RADIUS && dx > 0.0f) ||
        (offset_x < -JIGGLER_BOUND_RADIUS && dx < 0.0f)) {
        dx = -dx;
    }
    if ((offset_y > JIGGLER_BOUND_RADIUS && dy > 0.0f) ||
        (offset_y < -JIGGLER_BOUND_RADIUS && dy < 0.0f)) {
        dy = -dy;
    }

    *vx = dx;
    *vy = dy;
}

void app_main(void)
{
    ESP_ERROR_CHECK(board_led_init());

    tinyusb_config_t tusb_cfg = TINYUSB_DEFAULT_CONFIG();
    tusb_cfg.descriptor.device = &s_device_descriptor;
    tusb_cfg.descriptor.full_speed_config = s_hid_configuration_descriptor;
    tusb_cfg.descriptor.string = s_string_descriptor;
    tusb_cfg.descriptor.string_count = sizeof(s_string_descriptor) / sizeof(s_string_descriptor[0]);

    ESP_ERROR_CHECK(tinyusb_driver_install(&tusb_cfg));
    ESP_LOGI(TAG, "Pure USB HID Mouse initialized (VID=0x%04X, PID=0x%04X)",
             USB_HID_VID, USB_HID_PID);

    /* 等待主机完成 USB 枚举挂载，确保上电画圆与首轮移动不被跳过 */
    while (!tud_mounted()) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    vTaskDelay(pdMS_TO_TICKS(300));

    jiggler_boot_circle_demo();
    vTaskDelay(pdMS_TO_TICKS(500));

    int32_t offset_x = 0;
    int32_t offset_y = 0;

    while (1) {
        float vx = 0.0f;
        float vy = 0.0f;
        jiggler_pick_direction_360(offset_x, offset_y, &vx, &vy);
        uint32_t steps = jiggler_rand_range(JIGGLER_STEPS_MIN, JIGGLER_STEPS_MAX);

        float peak_speed = (float)jiggler_rand_range(JIGGLER_SPEED_MIN, JIGGLER_SPEED_MAX);

        /* 浮点累积亚像素位移 + 正弦加减速曲线，使 125Hz 任意角度滑动丝滑自然 */
        float acc_x = 0.0f;
        float acc_y = 0.0f;

        for (uint32_t i = 0; i < steps; i++) {
            float phase = 3.1415926f * ((float)i + 0.5f) / (float)steps;
            float speed = peak_speed * sinf(phase);
            acc_x += vx * speed;
            acc_y += vy * speed;
            int8_t dx = (int8_t)lroundf(acc_x);
            int8_t dy = (int8_t)lroundf(acc_y);
            acc_x -= (float)dx;
            acc_y -= (float)dy;

            offset_x += dx;
            offset_y += dy;

            /* 仅在 USB 已挂载且端点就绪时发送报告，防止未连接主机时阻塞 */
            if (tud_mounted() && tud_hid_ready()) {
                tud_hid_mouse_report(0, 0x00, dx, dy, 0, 0);
            }

            if ((i % JIGGLER_SLIDE_BLINK_STRIDE) == 0) {
                ESP_ERROR_CHECK(board_led_toggle());
            }
            vTaskDelay(pdMS_TO_TICKS(JIGGLER_REPORT_INTERVAL_MS));
        }

        /* 休眠待机期执行绿色微光呼吸灯 */
        uint32_t sleep_ms = jiggler_rand_range(JIGGLER_SLEEP_MIN_SEC, JIGGLER_SLEEP_MAX_SEC) * 1000U;
        jiggler_sleep_with_breathing(sleep_ms);
    }
}
