#include "board_led.h"

#include "esp_check.h"
#include "led_strip.h"

#define BOARD_LED_GPIO       48
#define BOARD_LED_RMT_RES_HZ (10 * 1000 * 1000)

/* 默认点亮使用低亮度绿色，避免 WS2812 满功率刺眼 */
#define BOARD_LED_DEFAULT_R  0
#define BOARD_LED_DEFAULT_G  16
#define BOARD_LED_DEFAULT_B  0

static const char *TAG = "board_led";
static led_strip_handle_t s_led_strip = NULL;
static bool s_led_on = false;

esp_err_t board_led_init(void)
{
    led_strip_config_t strip_config = {
        .strip_gpio_num = BOARD_LED_GPIO,
        .max_leds = 1,
        .led_model = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
        .flags = {
            .invert_out = false,
        },
    };

    led_strip_rmt_config_t rmt_config = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = BOARD_LED_RMT_RES_HZ,
        .mem_block_symbols = 64,
        .flags = {
            .with_dma = false,
        },
    };

    ESP_RETURN_ON_ERROR(led_strip_new_rmt_device(&strip_config, &rmt_config, &s_led_strip),
                        TAG, "create led_strip rmt device failed");
    s_led_on = false;
    return led_strip_clear(s_led_strip);
}

esp_err_t board_led_set_rgb(uint8_t red, uint8_t green, uint8_t blue)
{
    ESP_RETURN_ON_FALSE(s_led_strip != NULL, ESP_ERR_INVALID_STATE, TAG, "led not initialized");
    ESP_RETURN_ON_ERROR(led_strip_set_pixel(s_led_strip, 0, red, green, blue),
                        TAG, "set pixel failed");
    ESP_RETURN_ON_ERROR(led_strip_refresh(s_led_strip), TAG, "refresh failed");
    s_led_on = (red != 0 || green != 0 || blue != 0);
    return ESP_OK;
}

esp_err_t board_led_set(bool on)
{
    if (on) {
        return board_led_set_rgb(BOARD_LED_DEFAULT_R, BOARD_LED_DEFAULT_G, BOARD_LED_DEFAULT_B);
    }
    ESP_RETURN_ON_FALSE(s_led_strip != NULL, ESP_ERR_INVALID_STATE, TAG, "led not initialized");
    ESP_RETURN_ON_ERROR(led_strip_clear(s_led_strip), TAG, "clear failed");
    s_led_on = false;
    return ESP_OK;
}

esp_err_t board_led_toggle(void)
{
    return board_led_set(!s_led_on);
}
