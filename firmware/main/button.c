#include "button.h"

#include "board_pins.h"
#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

static const char *TAG = "button";

#define DEBOUNCE_US (30 * 1000)

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static volatile button_event_t s_event;
static volatile int64_t s_down_us;      /* 0 = not pressed */
static volatile int64_t s_short_us;     /* release time of the last short press of a series */
static volatile uint8_t s_clicks;       /* short presses in the current series (0 = none) */
static volatile uint8_t s_holds;        /* hold events already reported for the current press */

static void IRAM_ATTR on_edge(void *arg)
{
    (void)arg;
    const int64_t now = esp_timer_get_time();
    if (gpio_get_level(PIN_BOOT_BTN) == 0) {
        if (s_down_us == 0) {
            s_down_us = now;
        }
    } else if (s_down_us != 0) {
        const int64_t held = now - s_down_us;
        s_down_us = 0;
        portENTER_CRITICAL_ISR(&s_lock);
        if (s_holds) {
            s_holds = 0;            /* a hold was already reported: the release is silent */
        } else if (held >= BUTTON_LONG_MS * 1000LL) {
            s_event = BUTTON_LONG;
            s_short_us = 0;
            s_clicks = 0;
        } else if (held >= DEBOUNCE_US) {
            if (s_clicks != 0 && now - s_short_us <= BUTTON_DOUBLE_MS * 1000LL) {
                s_clicks++;
            } else {
                s_clicks = 1;
            }
            if (s_clicks >= 3) {
                s_event = BUTTON_TRIPLE;    /* nothing longer exists: report it at once */
                s_clicks = 0;
                s_short_us = 0;
            } else {
                s_short_us = now;   /* reported as SHORT/DOUBLE unless another press follows */
            }
        }
        portEXIT_CRITICAL_ISR(&s_lock);
    }
}

esp_err_t button_init(void)
{
    /* GPIO9 is a strapping pin: only sampled at reset, free to use as input afterwards */
    const gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << PIN_BOOT_BTN,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .intr_type = GPIO_INTR_ANYEDGE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&cfg), TAG, "config");
    const esp_err_t err = gpio_install_isr_service(0);
    ESP_RETURN_ON_FALSE(err == ESP_OK || err == ESP_ERR_INVALID_STATE, err, TAG, "isr service");
    return gpio_isr_handler_add(PIN_BOOT_BTN, on_edge, NULL);
}

button_event_t button_take_event(void)
{
    const int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&s_lock);
    button_event_t e = s_event;
    s_event = BUTTON_NONE;
    if (e == BUTTON_NONE && s_clicks != 0 && now - s_short_us > BUTTON_DOUBLE_MS * 1000LL) {
        e = s_clicks == 1 ? BUTTON_SHORT : BUTTON_DOUBLE;
        s_clicks = 0;
        s_short_us = 0;
    }
    if (e == BUTTON_NONE && s_down_us != 0) {
        const int64_t held = now - s_down_us;
        if (held >= BUTTON_QR_MS * 1000LL && s_holds < 2) {
            e = BUTTON_HOLD_QR;
            s_holds = 2;
        } else if (held >= BUTTON_STATS_MS * 1000LL && s_holds < 1) {
            e = BUTTON_HOLD_STATS;
            s_holds = 1;
        }
    }
    portEXIT_CRITICAL(&s_lock);
    return e;
}
