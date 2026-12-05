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

/* On-board BOOT button, active low; used as user input after boot */
#define PIN_BOOT_BTN        9   /* strapping pin */

/*
 * Headers (silkscreen, checked from photo 2026-12-04):
 *   top:    5 4 3 2 1 0 3V3 GND 5V
 *   bottom: 9 18 19 20 23 12 13 RXD TXD
 * Reserved: 9 (BOOT), 12/13 (USB D-/D+), RXD/TXD (UART0 console, GPIO17/16).
 * Spare: 3.
 */

/* HLK-LD2410C 24 GHz radar: VCC to 5V, logic 3.3 V, UART 256000 8N1 */
#define PIN_RADAR_RX        2   /* ESP RX  <- radar TX */
#define PIN_RADAR_TX        1   /* ESP TX  -> radar RX */
#define PIN_RADAR_OUT       0   /* presence output, high = target */

/* I2S audio (amp + mic, full duplex on the single I2S controller) - not wired yet */
#define PIN_I2S_BCLK        18
#define PIN_I2S_WS          19
#define PIN_I2S_DOUT        20  /* to amplifier */
#define PIN_I2S_DIN         23  /* from microphone */
