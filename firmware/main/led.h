#pragma once

#include <stdint.h>
#include "esp_err.h"

typedef enum {
    LED_OFF = 0,
    LED_SOLID,      /* colour at level */
    LED_BREATHE,    /* colour fading in and out slowly (sleep) */
    LED_RAINBOW,    /* hue cycle */
    LED_BLINK,      /* slow on/off (setup AP waiting) */
} led_mode_t;

/** Init the on-board WS2812 RGB LED and its animation task (off after init). */
esp_err_t led_init(void);

/** Set the LED state; `rgb` is 0xRRGGBB at full scale, `level` 0-255 scales it.
 *  Changes fade smoothly. Thread-safe, cheap: call it every loop. */
void led_set(led_mode_t mode, uint32_t rgb, uint8_t level);

/** Raw colour, bypassing the animation (boot only, before led_set is used). */
void led_set_rgb(uint8_t r, uint8_t g, uint8_t b);
