#include "led.h"

#include <stdbool.h>

#include "board_pins.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "led_strip.h"

static const char *TAG = "led";

#define TICK_MS       20
#define FADE_MS       300       /* time constant of colour changes */
#define BREATHE_MS    4000
#define RAINBOW_MS    2400      /* one hue turn */
#define BLINK_MS      1600

static led_strip_handle_t s_strip;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static led_mode_t s_mode = LED_OFF;
static uint32_t s_rgb;
static uint8_t s_level;
static bool s_task_on;

static void write_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    if (s_strip) {
        led_strip_set_pixel(s_strip, 0, r, g, b);
        led_strip_refresh(s_strip);
    }
}

/* hue 0-1535 -> full-saturation RGB */
static uint32_t hue_rgb(uint32_t h)
{
    const uint32_t x = h % 256;
    switch ((h / 256) % 6) {
    case 0:  return 0xFF0000 | (x << 8);
    case 1:  return ((255 - x) << 16) | 0x00FF00;
    case 2:  return 0x00FF00 | x;
    case 3:  return ((255 - x) << 8) | 0x0000FF;
    case 4:  return (x << 16) | 0x0000FF;
    default: return 0xFF0000 | (255 - x);
    }
}

/* triangle wave 0..255 with the given period, eased (squared) so it lingers near dark */
static uint32_t wave(uint32_t t_ms, uint32_t period)
{
    uint32_t p = (t_ms % period) * 512 / period;
    p = p < 256 ? p : 511 - p;
    return p * p / 255;
}

static void led_task(void *arg)
{
    (void)arg;
    float cur[3] = {0, 0, 0};
    const float k = (float)TICK_MS / (FADE_MS + TICK_MS);
    uint8_t last[3] = {1, 1, 1};
    for (;;) {
        portENTER_CRITICAL(&s_lock);
        const led_mode_t mode = s_mode;
        uint32_t rgb = s_rgb;
        uint32_t level = s_level;
        portEXIT_CRITICAL(&s_lock);

        const uint32_t t = (uint32_t)(esp_timer_get_time() / 1000);
        float kk = k;
        switch (mode) {
        case LED_OFF:
            level = 0;
            break;
        case LED_BREATHE:
            level = level * (16 + wave(t, BREATHE_MS)) / (255 + 16);
            kk = 1.0f;
            break;
        case LED_RAINBOW:
            rgb = hue_rgb(t % RAINBOW_MS * 1536 / RAINBOW_MS);
            kk = 1.0f;
            break;
        case LED_BLINK:
            level = (t % BLINK_MS) < BLINK_MS / 2 ? level : 0;
            break;
        case LED_SOLID:
        default:
            break;
        }
        const float target[3] = {
            (float)(((rgb >> 16) & 0xFF) * level) / 255.0f,
            (float)(((rgb >> 8) & 0xFF) * level) / 255.0f,
            (float)((rgb & 0xFF) * level) / 255.0f,
        };
        uint8_t out[3];
        for (int i = 0; i < 3; i++) {
            cur[i] += (target[i] - cur[i]) * kk;
            out[i] = (uint8_t)(cur[i] + 0.5f);
        }
        if (out[0] != last[0] || out[1] != last[1] || out[2] != last[2]) {
            write_rgb(out[0], out[1], out[2]);
            last[0] = out[0];
            last[1] = out[1];
            last[2] = out[2];
        }
        vTaskDelay(pdMS_TO_TICKS(TICK_MS));
    }
}

esp_err_t led_init(void)
{
    const led_strip_config_t strip_cfg = {
        .strip_gpio_num = PIN_RGB_LED,
        .max_leds = 1,
        .led_model = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
    };
    const led_strip_rmt_config_t rmt_cfg = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10 * 1000 * 1000,
    };
    ESP_RETURN_ON_ERROR(led_strip_new_rmt_device(&strip_cfg, &rmt_cfg, &s_strip), TAG, "rmt led");
    return led_strip_clear(s_strip);
}

void led_set(led_mode_t mode, uint32_t rgb, uint8_t level)
{
    portENTER_CRITICAL(&s_lock);
    s_mode = mode;
    s_rgb = rgb;
    s_level = level;
    const bool start = !s_task_on;
    s_task_on = true;
    portEXIT_CRITICAL(&s_lock);
    if (start) {
        xTaskCreate(led_task, "led", 2560, NULL, 2, NULL);
    }
}

void led_set_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    write_rgb(r, g, b);
}
