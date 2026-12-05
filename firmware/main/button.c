#include "button.h"

#include "board_pins.h"
#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_timer.h"

static const char *TAG = "button";

#define DEBOUNCE_US (250 * 1000)

static volatile bool s_pressed;
static volatile int64_t s_last_edge_us;

static void IRAM_ATTR on_edge(void *arg)
{
    (void)arg;
    const int64_t now = esp_timer_get_time();
    if (now - s_last_edge_us > DEBOUNCE_US) {
        s_pressed = true;
    }
    s_last_edge_us = now;
}

esp_err_t button_init(void)
{
    /* GPIO9 is a strapping pin: only sampled at reset, free to use as input afterwards */
    const gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << PIN_BOOT_BTN,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .intr_type = GPIO_INTR_NEGEDGE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&cfg), TAG, "config");
    const esp_err_t err = gpio_install_isr_service(0);
    ESP_RETURN_ON_FALSE(err == ESP_OK || err == ESP_ERR_INVALID_STATE, err, TAG, "isr service");
    return gpio_isr_handler_add(PIN_BOOT_BTN, on_edge, NULL);
}

bool button_take_press(void)
{
    if (!s_pressed) {
        return false;
    }
    s_pressed = false;
    return true;
}

bool button_is_down(void)
{
    return gpio_get_level(PIN_BOOT_BTN) == 0;
}
