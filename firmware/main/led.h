#pragma once

#include <stdint.h>
#include "esp_err.h"

/** Init the on-board WS2812 RGB LED (off after init). */
esp_err_t led_init(void);

/** Set LED colour; values 0-255 (keep them low, the LED is bright). */
void led_set_rgb(uint8_t r, uint8_t g, uint8_t b);
