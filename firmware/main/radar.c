#include "radar.h"

#include <string.h>

#include "board_pins.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/*
 * HLK-LD2410C report frame (basic mode, type 0x02; engineering mode 0x01 has
 * the same first fields followed by per-gate energies):
 *
 *   F4 F3 F2 F1 | len(2, LE) | type | AA | state | move_cm(2) | move_e |
 *   still_cm(2) | still_e | detect_cm(2) | [eng. data] | 55 | 00 | F8 F7 F6 F5
 */

static const char *TAG = "radar";

#define RADAR_UART          UART_NUM_1
#define RADAR_BAUD          256000
#define RX_BUF_SIZE         1024
#define MAX_PAYLOAD         64
#define FRESH_US            (1000 * 1000)

static const uint8_t HDR[4] = {0xF4, 0xF3, 0xF2, 0xF1};
static const uint8_t FTR[4] = {0xF8, 0xF7, 0xF6, 0xF5};

typedef enum { P_HEADER, P_LEN, P_PAYLOAD, P_FOOTER } parse_state_t;

typedef struct {
    parse_state_t st;
    uint16_t idx;
    uint16_t len;
    uint8_t payload[MAX_PAYLOAD];
} parser_t;

static parser_t s_p;
static radar_data_t s_data;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;

static uint16_t le16(const uint8_t *b) { return (uint16_t)(b[0] | (b[1] << 8)); }

static void on_frame(const uint8_t *pl, uint16_t len)
{
    /* type, AA, state, move(2), move_e, still(2), still_e, detect(2) = 11 bytes min, plus 55 00 */
    if (len < 13 || (pl[0] != 0x01 && pl[0] != 0x02) || pl[1] != 0xAA || pl[len - 2] != 0x55) {
        portENTER_CRITICAL(&s_lock);
        s_data.bad_frames++;
        portEXIT_CRITICAL(&s_lock);
        return;
    }
    radar_data_t d = {
        .target = (radar_target_t)(pl[2] & 0x03),
        .move_cm = le16(&pl[3]),
        .move_energy = pl[5],
        .still_cm = le16(&pl[6]),
        .still_energy = pl[8],
        .detect_cm = le16(&pl[9]),
    };

    portENTER_CRITICAL(&s_lock);
    const radar_target_t prev = s_data.target;
    d.frames = s_data.frames + 1;
    d.bad_frames = s_data.bad_frames;
    d.last_frame_us = esp_timer_get_time();
    s_data = d;
    portEXIT_CRITICAL(&s_lock);

    if (d.frames == 1) {
        ESP_LOGI(TAG, "first valid frame (type 0x%02X, len %u)", pl[0], len);
    }
    if (prev != d.target) {
        static const char *const names[] = {"none", "moving", "still", "moving+still"};
        ESP_LOGI(TAG, "target=%s move=%ucm/%u still=%ucm/%u detect=%ucm", names[d.target], d.move_cm,
                 d.move_energy, d.still_cm, d.still_energy, d.detect_cm);
    }
}

static void parse_byte(uint8_t b)
{
    parser_t *p = &s_p;
    switch (p->st) {
    case P_HEADER:
        if (b == HDR[p->idx]) {
            if (++p->idx == sizeof(HDR)) {
                p->st = P_LEN;
                p->idx = 0;
                p->len = 0;
            }
        } else {
            p->idx = (b == HDR[0]) ? 1 : 0;
        }
        break;
    case P_LEN:
        p->len |= (uint16_t)b << (8 * p->idx);
        if (++p->idx == 2) {
            if (p->len == 0 || p->len > MAX_PAYLOAD) {
                portENTER_CRITICAL(&s_lock);
                s_data.bad_frames++;
                portEXIT_CRITICAL(&s_lock);
                p->st = P_HEADER;
            } else {
                p->st = P_PAYLOAD;
            }
            p->idx = 0;
        }
        break;
    case P_PAYLOAD:
        p->payload[p->idx++] = b;
        if (p->idx == p->len) {
            p->st = P_FOOTER;
            p->idx = 0;
        }
        break;
    case P_FOOTER:
        if (b != FTR[p->idx]) {
            portENTER_CRITICAL(&s_lock);
            s_data.bad_frames++;
            portEXIT_CRITICAL(&s_lock);
            p->st = P_HEADER;
            p->idx = (b == HDR[0]) ? 1 : 0;
        } else if (++p->idx == sizeof(FTR)) {
            on_frame(p->payload, p->len);
            p->st = P_HEADER;
            p->idx = 0;
        }
        break;
    }
}

static void radar_task(void *arg)
{
    (void)arg;
    uint8_t buf[128];
    int64_t last_stat_us = 0;
    uint32_t raw_bytes = 0;

    while (true) {
        const int n = uart_read_bytes(RADAR_UART, buf, sizeof(buf), pdMS_TO_TICKS(100));
        for (int i = 0; i < n; i++) {
            parse_byte(buf[i]);
        }
        if (n > 0) {
            raw_bytes += n;
        }

        /* periodic health line while bringing the sensor up */
        const int64_t now = esp_timer_get_time();
        if (now - last_stat_us > 10 * 1000 * 1000) {
            radar_data_t d;
            radar_get(&d);
            ESP_LOGI(TAG, "stats: bytes=%lu frames=%lu bad=%lu out_pin=%d", (unsigned long)raw_bytes,
                     (unsigned long)d.frames, (unsigned long)d.bad_frames, radar_out_pin());
            last_stat_us = now;
        }
    }
}

esp_err_t radar_init(void)
{
    const gpio_config_t out_cfg = {
        .pin_bit_mask = 1ULL << PIN_RADAR_OUT,
        .mode = GPIO_MODE_INPUT,
        .pull_down_en = GPIO_PULLDOWN_ENABLE, /* reads "absent" when the radar is unplugged */
    };
    ESP_RETURN_ON_ERROR(gpio_config(&out_cfg), TAG, "OUT pin");

    const uart_config_t cfg = {
        .baud_rate = RADAR_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_RETURN_ON_ERROR(uart_driver_install(RADAR_UART, RX_BUF_SIZE, 0, 0, NULL, 0), TAG, "uart install");
    ESP_RETURN_ON_ERROR(uart_param_config(RADAR_UART, &cfg), TAG, "uart config");
    ESP_RETURN_ON_ERROR(uart_set_pin(RADAR_UART, PIN_RADAR_TX, PIN_RADAR_RX, UART_PIN_NO_CHANGE,
                                     UART_PIN_NO_CHANGE),
                        TAG, "uart pins");

    BaseType_t ok = xTaskCreate(radar_task, "radar", 3072, NULL, 5, NULL);
    ESP_RETURN_ON_FALSE(ok == pdPASS, ESP_ERR_NO_MEM, TAG, "task");
    ESP_LOGI(TAG, "UART1 %d baud, RX=GPIO%d TX=GPIO%d OUT=GPIO%d", RADAR_BAUD, PIN_RADAR_RX, PIN_RADAR_TX,
             PIN_RADAR_OUT);
    return ESP_OK;
}

void radar_get(radar_data_t *out)
{
    portENTER_CRITICAL(&s_lock);
    *out = s_data;
    portEXIT_CRITICAL(&s_lock);
}

bool radar_out_pin(void)
{
    return gpio_get_level(PIN_RADAR_OUT) != 0;
}

bool radar_presence(radar_data_t *data, bool *uart_ok)
{
    radar_data_t d;
    radar_get(&d);
    const bool fresh = d.last_frame_us != 0 && (esp_timer_get_time() - d.last_frame_us) < FRESH_US;
    if (data) {
        *data = d;
    }
    if (uart_ok) {
        *uart_ok = fresh;
    }
    return fresh ? (d.target != RADAR_TARGET_NONE) : radar_out_pin();
}
