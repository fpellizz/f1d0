#pragma once

/*
 * Waveshare ESP32-C6-LCD-1.47 pin map.
 * Source: waveshareteam/ESP32-C6-LCD-1.47 ESP-IDF demo (read 2026-12-04).
 */

/* Shared SPI bus: LCD + microSD */
#define PIN_SPI_SCLK        7
#define PIN_SPI_MOSI        6
#define PIN_SPI_MISO        5   /* SD only; strapping pin (MTDI) */

/* LCD ST7789T, 172x320 native portrait */
#define PIN_LCD_CS          14
#define PIN_LCD_DC          15  /* strapping pin */
#define PIN_LCD_RST         21
#define PIN_LCD_BL          22  /* backlight, LEDC PWM, active high */

/* microSD */
#define PIN_SD_CS           4   /* strapping pin (MTMS) */

/* On-board WS2812 RGB LED */
#define PIN_RGB_LED         8   /* strapping pin */

/*
 * Reserved: 9 (BOOT), 12/13 (USB D-/D+).
 * Candidates for radar UART/OUT and I2S audio: 0, 1, 2, 3, 10, 11, 18, 19, 20, 23
 * (TODO: confermare which ones are broken out on the headers).
 */
