#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/**
 * @brief 初始化 ESP32-S3 SuperMini 板载 WS2812 RGB LED (GPIO48)
 */
esp_err_t board_led_init(void);

/**
 * @brief 设置板载 WS2812 RGB 颜色并刷新
 */
esp_err_t board_led_set_rgb(uint8_t red, uint8_t green, uint8_t blue);

/**
 * @brief 按当前预设颜色开关 LED（用于兼容单色闪烁状态机）
 */
esp_err_t board_led_set(bool on);

/**
 * @brief 翻转板载 LED 亮灭状态
 */
esp_err_t board_led_toggle(void);
