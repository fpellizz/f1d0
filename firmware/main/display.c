#include "display.h"

#include "board_pins.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"

static const char *TAG = "display";

#define LCD_SPI_HOST        SPI2_HOST
#define LCD_PIXEL_CLOCK_HZ  (40 * 1000 * 1000)
/* Controller RAM is 240 px wide, the 172 px glass is centred: 34 px each side */
#define LCD_GAP_SHORT_SIDE  34
#define LCD_DRAW_LINES      20

/* Landscape orientation. Set LCD_ROTATE_180 to 1 if the image is upside down. */
#define LCD_ROTATE_180      0
#define LCD_SWAP_XY         true
#define LCD_MIRROR_X        (LCD_ROTATE_180 != 0)
#define LCD_MIRROR_Y        (LCD_ROTATE_180 != 0)

#define BL_LEDC_MODE        LEDC_LOW_SPEED_MODE
#define BL_LEDC_TIMER       LEDC_TIMER_0
#define BL_LEDC_CHANNEL     LEDC_CHANNEL_0
#define BL_LEDC_RES         LEDC_TIMER_10_BIT
#define BL_LEDC_MAX_DUTY    ((1 << 10) - 1)

typedef struct {
    uint8_t cmd;
    uint8_t data[14];
    uint8_t len;
} lcd_cmd_t;

/* Panel tuning taken from the Waveshare demo (porch, gate, VCOM, power, gamma). */
static const lcd_cmd_t s_vendor_init[] = {
    {0xB0, {0x00, 0xE8}, 2},                    /* RAM control: little-endian RGB565 */
    {0xB2, {0x0C, 0x0C, 0x00, 0x33, 0x33}, 5},  /* porch */
    {0xB7, {0x75}, 1},                          /* gate control */
    {0xBB, {0x1A}, 1},                          /* VCOM */
    {0xC0, {0x80}, 1},                          /* LCM control */
    {0xC2, {0x01, 0xFF}, 2},                    /* VDV/VRH enable */
    {0xC3, {0x13}, 1},                          /* VRH */
    {0xC4, {0x20}, 1},                          /* VDV */
    {0xC6, {0x0F}, 1},                          /* 60 Hz */
    {0xD0, {0xA4, 0xA1}, 2},                    /* power control 1 */
    {0xE0, {0xD0, 0x0D, 0x14, 0x0D, 0x0D, 0x09, 0x38, 0x44, 0x4E, 0x3A, 0x17, 0x18, 0x2F, 0x30}, 14},
    {0xE1, {0xD0, 0x09, 0x0F, 0x08, 0x07, 0x14, 0x37, 0x44, 0x4D, 0x38, 0x15, 0x16, 0x2C, 0x2E}, 14},
};

static esp_err_t backlight_init(void)
{
    const ledc_timer_config_t timer = {
        .speed_mode = BL_LEDC_MODE,
        .duty_resolution = BL_LEDC_RES,
        .timer_num = BL_LEDC_TIMER,
        .freq_hz = 5000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "backlight timer");

    const ledc_channel_config_t channel = {
        .gpio_num = PIN_LCD_BL,
        .speed_mode = BL_LEDC_MODE,
        .channel = BL_LEDC_CHANNEL,
        .timer_sel = BL_LEDC_TIMER,
        .duty = 0,
        .hpoint = 0,
    };
    return ledc_channel_config(&channel);
}

void display_set_brightness(uint8_t percent)
{
    if (percent > 100) {
        percent = 100;
    }
    const uint32_t duty = (BL_LEDC_MAX_DUTY * percent) / 100;
    ledc_set_duty(BL_LEDC_MODE, BL_LEDC_CHANNEL, duty);
    ledc_update_duty(BL_LEDC_MODE, BL_LEDC_CHANNEL);
}

static void sd_deselect(void)
{
    /* Keep the microSD off the shared bus until a driver claims it. */
    const gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << PIN_SD_CS,
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&cfg);
    gpio_set_level(PIN_SD_CS, 1);
}

esp_err_t display_init(lv_display_t **out_disp)
{
    ESP_RETURN_ON_FALSE(out_disp, ESP_ERR_INVALID_ARG, TAG, "out_disp is NULL");

    ESP_RETURN_ON_ERROR(backlight_init(), TAG, "backlight");
    sd_deselect();

    const spi_bus_config_t bus = {
        .sclk_io_num = PIN_SPI_SCLK,
        .mosi_io_num = PIN_SPI_MOSI,
        .miso_io_num = PIN_SPI_MISO,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = DISPLAY_H_RES * LCD_DRAW_LINES * sizeof(uint16_t),
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(LCD_SPI_HOST, &bus, SPI_DMA_CH_AUTO), TAG, "spi bus");

    esp_lcd_panel_io_handle_t io = NULL;
    const esp_lcd_panel_io_spi_config_t io_cfg = {
        .cs_gpio_num = PIN_LCD_CS,
        .dc_gpio_num = PIN_LCD_DC,
        .spi_mode = 0,
        .pclk_hz = LCD_PIXEL_CLOCK_HZ,
        .trans_queue_depth = 10,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_SPI_HOST, &io_cfg, &io),
                        TAG, "panel io");

    esp_lcd_panel_handle_t panel = NULL;
    const esp_lcd_panel_dev_config_t panel_cfg = {
        .reset_gpio_num = PIN_LCD_RST,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_BGR,
        .bits_per_pixel = 16,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_st7789(io, &panel_cfg, &panel), TAG, "st7789 panel");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(panel), TAG, "panel reset");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(panel), TAG, "panel init");

    for (size_t i = 0; i < sizeof(s_vendor_init) / sizeof(s_vendor_init[0]); i++) {
        ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(io, s_vendor_init[i].cmd, s_vendor_init[i].data,
                                                      s_vendor_init[i].len),
                            TAG, "vendor cmd 0x%02X", s_vendor_init[i].cmd);
    }

    ESP_RETURN_ON_ERROR(esp_lcd_panel_invert_color(panel, true), TAG, "invert");
    /* After swap_xy the short (172 px) side is Y, so the offset goes there */
    ESP_RETURN_ON_ERROR(esp_lcd_panel_set_gap(panel, LCD_SWAP_XY ? 0 : LCD_GAP_SHORT_SIDE,
                                              LCD_SWAP_XY ? LCD_GAP_SHORT_SIDE : 0),
                        TAG, "gap");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(panel, true), TAG, "display on");

    const lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    ESP_RETURN_ON_ERROR(lvgl_port_init(&port_cfg), TAG, "lvgl port");

    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle = io,
        .panel_handle = panel,
        .buffer_size = DISPLAY_H_RES * LCD_DRAW_LINES,
        .double_buffer = true,
        .hres = DISPLAY_H_RES,
        .vres = DISPLAY_V_RES,
        .monochrome = false,
        .color_format = LV_COLOR_FORMAT_RGB565,
        .rotation = {
            .swap_xy = LCD_SWAP_XY,
            .mirror_x = LCD_MIRROR_X,
            .mirror_y = LCD_MIRROR_Y,
        },
        .flags = {
            .buff_dma = true,
            .swap_bytes = false, /* panel set to little-endian via 0xB0 */
        },
    };
    lv_display_t *disp = lvgl_port_add_disp(&disp_cfg);
    ESP_RETURN_ON_FALSE(disp, ESP_FAIL, TAG, "lvgl add display");

    ESP_LOGI(TAG, "ST7789T %dx%d ready (SPI %d MHz)", DISPLAY_H_RES, DISPLAY_V_RES,
             LCD_PIXEL_CLOCK_HZ / 1000000);
    *out_disp = disp;
    return ESP_OK;
}
