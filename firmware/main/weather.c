#include "weather.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "settings.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ota.h"

static const char *TAG = "weather";

#define OK_PERIOD_MS    (15 * 60 * 1000)
#define RETRY_MS        (60 * 1000)
#define TASK_STACK      6144
#define RESP_MAX        768     /* real response is ~400 bytes */
#define HTTP_TIMEOUT_MS 10000
/* A TLS session takes ~40 KB for a few seconds: start one only with room to spare,
 * otherwise a burst of page requests at the same time can drain the heap. */
#define HEAP_MIN_FREE   60000
#define HEAP_MIN_BLOCK  24000
#define HEAP_WAIT_MS    20000

static TaskHandle_t s_task;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static weather_t s_wx;
static float s_lat, s_lon;
static bool s_have_loc;
static volatile bool s_fetching;   /* an HTTPS request is open: the OTA download waits for it */
static bool s_online;       /* set by weather_refresh(): the TCP/IP stack is up */

static weather_kind_t kind_from_wmo(int code)
{
    switch (code) {
    case 0: case 1:         return WEATHER_CLEAR;
    case 2: case 3:         return WEATHER_CLOUDY;
    case 45: case 48:       return WEATHER_FOG;
    case 51 ... 57:         return WEATHER_RAIN;    /* drizzle */
    case 61 ... 67:         return WEATHER_RAIN;
    case 71 ... 77:         return WEATHER_SNOW;
    case 80 ... 82:         return WEATHER_RAIN;    /* showers */
    case 85: case 86:       return WEATHER_SNOW;
    case 95 ... 99:         return WEATHER_STORM;
    default:                return WEATHER_UNKNOWN;
    }
}

const char *weather_kind_label(weather_kind_t kind)
{
    switch (kind) {
    case WEATHER_CLEAR:  return "sereno";
    case WEATHER_CLOUDY: return "nuvoloso";
    case WEATHER_FOG:    return "nebbia";
    case WEATHER_RAIN:   return "pioggia";
    case WEATHER_SNOW:   return "neve";
    case WEATHER_STORM:  return "temporale";
    default:             return "?";
    }
}

const char *weather_kind_display(weather_kind_t kind)
{
    if (!lang_is_en()) {
        return weather_kind_label(kind);
    }
    switch (kind) {
    case WEATHER_CLEAR:  return "clear";
    case WEATHER_CLOUDY: return "cloudy";
    case WEATHER_FOG:    return "fog";
    case WEATHER_RAIN:   return "rain";
    case WEATHER_SNOW:   return "snow";
    case WEATHER_STORM:  return "storm";
    default:             return "?";
    }
}

uint32_t weather_kind_color(weather_kind_t k)
{
    switch (k) {
    case WEATHER_CLEAR: return 0xFFD54F;
    case WEATHER_CLOUDY: return 0xB0BEC5;
    case WEATHER_FOG: return 0x90A4AE;
    case WEATHER_RAIN: return 0x4FC3F7;
    case WEATHER_SNOW: return 0xFFFFFF;
    case WEATHER_STORM: return 0xBA68C8;
    default: return 0x9E9E9E;
    }
}

static esp_err_t parse(const char *body, weather_t *out)
{
    cJSON *root = cJSON_Parse(body);
    if (!root) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    esp_err_t err = ESP_ERR_INVALID_RESPONSE;
    const cJSON *cur = cJSON_GetObjectItemCaseSensitive(root, "current");
    const cJSON *t = cJSON_GetObjectItemCaseSensitive(cur, "temperature_2m");
    const cJSON *c = cJSON_GetObjectItemCaseSensitive(cur, "weather_code");
    const cJSON *d = cJSON_GetObjectItemCaseSensitive(cur, "is_day");
    if (cJSON_IsNumber(t) && cJSON_IsNumber(c)) {
        out->temp_c = (float)t->valuedouble;
        out->code = c->valueint;
        out->kind = kind_from_wmo(out->code);
        out->is_day = !cJSON_IsNumber(d) || d->valueint != 0;
        out->valid = true;
        err = ESP_OK;
    }
    cJSON_Delete(root);
    return err;
}

static esp_err_t fetch_once(void)
{
    float lat, lon;
    portENTER_CRITICAL(&s_lock);
    lat = s_lat;
    lon = s_lon;
    portEXIT_CRITICAL(&s_lock);

    char url[160];
    snprintf(url, sizeof(url),
             "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&current=temperature_2m,weather_code,is_day&timezone=auto", lat, lon);

    esp_http_client_config_t cfg = {
        .url = url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = HTTP_TIMEOUT_MS,
        .buffer_size = 1024,
        .buffer_size_tx = 512,
    };
    esp_http_client_handle_t cl = esp_http_client_init(&cfg);
    if (!cl) {
        return ESP_ERR_NO_MEM;
    }

    char *buf = malloc(RESP_MAX);
    if (!buf) {
        esp_http_client_cleanup(cl);
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = esp_http_client_open(cl, 0);
    if (err == ESP_OK) {
        esp_http_client_fetch_headers(cl);
        int status = esp_http_client_get_status_code(cl);
        int n = 0, r;
        while (n < RESP_MAX - 1 &&
               (r = esp_http_client_read(cl, buf + n, RESP_MAX - 1 - n)) > 0) {
            n += r;
        }
        buf[n] = '\0';
        if (status != 200) {
            ESP_LOGW(TAG, "HTTP status %d", status);
            err = ESP_FAIL;
        } else if (n <= 0) {
            err = ESP_ERR_INVALID_RESPONSE;
        } else {
            weather_t w = {0};
            err = parse(buf, &w);
            if (err == ESP_OK) {
                w.updated_us = esp_timer_get_time();
                portENTER_CRITICAL(&s_lock);
                s_wx = w;
                portEXIT_CRITICAL(&s_lock);
                ESP_LOGI(TAG, "%.1f C, code %d, %s, %s", w.temp_c, w.code,
                         weather_kind_label(w.kind), w.is_day ? "day" : "night");
            }
        }
    }
    esp_http_client_close(cl);
    esp_http_client_cleanup(cl);
    free(buf);
    return err;
}

static bool heap_room(void)
{
    return heap_caps_get_free_size(MALLOC_CAP_8BIT) >= HEAP_MIN_FREE &&
           heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) >= HEAP_MIN_BLOCK;
}

/* Wait up to HEAP_WAIT_MS for the heap to recover (web requests finish quickly) */
static bool wait_heap_room(void)
{
    for (int t = 0; t < HEAP_WAIT_MS; t += 500) {
        if (heap_room()) {
            return true;
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
    return heap_room();
}

static void weather_task(void *arg)
{
    TickType_t wait = portMAX_DELAY;    /* idle until a location is set */
    for (;;) {
        ulTaskNotifyTake(pdTRUE, wait);
        bool have;
        portENTER_CRITICAL(&s_lock);
        have = s_have_loc && s_online;
        portEXIT_CRITICAL(&s_lock);
        if (!have) {
            wait = portMAX_DELAY;
            continue;
        }
        if (ota_busy()) {
            /* one TLS session at a time: the download needs a 16 KB buffer in one piece */
            wait = pdMS_TO_TICKS(RETRY_MS);
            continue;
        }
        if (!wait_heap_room()) {
            ESP_LOGW(TAG, "low memory (free %u, block %u): retry later",
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT),
                     (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
            wait = pdMS_TO_TICKS(RETRY_MS);
            continue;
        }
        s_fetching = true;
        esp_err_t err = fetch_once();
        s_fetching = false;
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "fetch failed: %s", esp_err_to_name(err));
        }
        wait = pdMS_TO_TICKS(err == ESP_OK ? OK_PERIOD_MS : RETRY_MS);
    }
}

esp_err_t weather_start(void)
{
    if (s_task) {
        return ESP_OK;
    }
    return xTaskCreate(weather_task, "weather", TASK_STACK, NULL, 3, &s_task) == pdPASS
               ? ESP_OK : ESP_ERR_NO_MEM;
}

bool weather_busy(void)
{
    return s_fetching;
}

void weather_refresh(void)
{
    portENTER_CRITICAL(&s_lock);
    s_online = true;
    portEXIT_CRITICAL(&s_lock);
    if (s_task) {
        xTaskNotifyGive(s_task);
    }
}

void weather_set_location(float lat, float lon)
{
    portENTER_CRITICAL(&s_lock);
    s_lat = lat;
    s_lon = lon;
    s_have_loc = true;
    portEXIT_CRITICAL(&s_lock);
    /* Wake the task without marking the network up: it fetches only once online */
    if (s_task) {
        xTaskNotifyGive(s_task);
    }
}

void weather_get(weather_t *out)
{
    portENTER_CRITICAL(&s_lock);
    *out = s_wx;
    portEXIT_CRITICAL(&s_lock);
}
