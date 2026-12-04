#pragma once

#include <stdint.h>
#include "esp_err.h"
#include "lvgl.h"

/* Logical resolution: landscape */
#define DISPLAY_H_RES   320
#define DISPLAY_V_RES   172

/**
 * Bring up SPI bus, ST7789T panel, backlight and the LVGL port task.
 * The backlight stays off until display_set_brightness() is called.
 */
esp_err_t display_init(lv_display_t **out_disp);

/** Backlight level, 0-100 %. */
void display_set_brightness(uint8_t percent);
