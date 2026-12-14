#include "ota.h"
#include "net.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "weather.h"

static const char *TAG = "ota";

#define OTA_GITHUB_REPO "fpellizz/f1d0"
/* the asset name carries the flash size this firmware was built for ("8MB" / "4MB") */
#define OTA_GITHUB_URL  "https://github.com/" OTA_GITHUB_REPO "/releases/download/%s/f1d0-%s-esp32c6-" CONFIG_ESPTOOLPY_FLASHSIZE ".bin"
/* image header + first segment header, then the app description */
#define DESC_OFFSET     (sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t))
#define HEAD_LEN        (DESC_OFFSET + sizeof(esp_app_desc_t))

typedef enum { PH_HEAD, PH_SKIP, PH_WRITE } phase_t;

/* status, read by the web server and the main loop */
static ota_status_t s_st;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static int64_t s_deadline_us;
static int64_t s_cooldown_us;   /* no new session before this time */
static int64_t s_error_us;      /* when the error state started */

/* session, one writer at a time */
static SemaphoreHandle_t s_mutex;
static const esp_partition_t *s_part;
static esp_ota_handle_t s_handle;
static bool s_open;             /* esp_ota_begin() done */
static phase_t s_phase;
static size_t s_pos;            /* bytes of the stream seen so far */
static size_t s_total;
static size_t s_app_start;      /* offset of the app in the stream: 0 or OTA_FULL_APP_OFFSET */
static uint8_t s_head[HEAD_LEN];
static int64_t s_t0_us, s_flash_us;     /* transfer start, time spent writing the flash */
static size_t s_head_len;

/* Wi-Fi modem sleep cuts the receive rate to a fraction: keep the radio awake while transferring */
static bool s_awake;

static void radio_awake(bool on)
{
    if (on == s_awake) {
        return;
    }
    const esp_err_t err = esp_wifi_set_ps(on ? WIFI_PS_NONE : NET_WIFI_PS);
    s_awake = on && err == ESP_OK;
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "power save %s: %s", on ? "off" : "on", esp_err_to_name(err));
    }
}

static void lock_init(void)
{
    if (!s_mutex) {
        static StaticSemaphore_t buf;
        s_mutex = xSemaphoreCreateMutexStatic(&buf);
    }
}

static void set_state(ota_state_t st, const char *msg)
{
    if (st == OTA_ERROR) {
        s_error_us = esp_timer_get_time();
    }
    if (st != OTA_RECEIVING && st != OTA_DOWNLOADING) {
        radio_awake(false);
    }
    portENTER_CRITICAL(&s_lock);
    s_st.state = st;
    if (msg) {
        strlcpy(s_st.msg, msg, sizeof(s_st.msg));
    }
    portEXIT_CRITICAL(&s_lock);
}

void ota_get(ota_status_t *out)
{
    portENTER_CRITICAL(&s_lock);
    *out = s_st;
    const int64_t left = s_deadline_us - esp_timer_get_time();
    portEXIT_CRITICAL(&s_lock);
    out->confirm_left_ms = out->state == OTA_CONFIRM && left > 0 ? (uint32_t)(left / 1000) : 0;
}

bool ota_waiting_confirm(void)
{
    portENTER_CRITICAL(&s_lock);
    const bool r = s_st.state == OTA_CONFIRM;
    portEXIT_CRITICAL(&s_lock);
    return r;
}

/* New sessions are refused while an image waits for the button (it cannot be swapped under
 * the owner's eyes) and for a while after a cancelled one (no nagging re-uploads). */
static esp_err_t can_start(void)
{
    portENTER_CRITICAL(&s_lock);
    const ota_state_t st = s_st.state;
    portEXIT_CRITICAL(&s_lock);
    if (st == OTA_RECEIVING || st == OTA_DOWNLOADING || st == OTA_INSTALLING || st == OTA_CONFIRM) {
        return ESP_ERR_INVALID_STATE;
    }
    if (esp_timer_get_time() < s_cooldown_us) {
        return ESP_ERR_TIMEOUT;
    }
    return ESP_OK;
}

bool ota_busy(void)
{
    portENTER_CRITICAL(&s_lock);
    const bool r = s_st.state == OTA_RECEIVING || s_st.state == OTA_DOWNLOADING || s_st.state == OTA_INSTALLING;
    portEXIT_CRITICAL(&s_lock);
    return r;
}

/* with the mutex held */
static void fail_locked(const char *msg)
{
    if (s_open) {
        esp_ota_abort(s_handle);
        s_open = false;
    }
    ESP_LOGW(TAG, "aborted: %s", msg);
    set_state(OTA_ERROR, msg);
}

/* new session, no busy check (the GitHub task already owns the OTA_DOWNLOADING state) */
static esp_err_t session_start(ota_state_t source, size_t total)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    s_part = esp_ota_get_next_update_partition(NULL);
    if (!s_part) {
        xSemaphoreGive(s_mutex);
        set_state(OTA_ERROR, "nessuna partizione OTA");
        return ESP_ERR_NOT_FOUND;
    }
    s_open = false;
    s_phase = PH_HEAD;
    s_pos = 0;
    s_total = total;
    s_app_start = 0;
    s_head_len = 0;
    s_t0_us = esp_timer_get_time();
    s_flash_us = 0;
    radio_awake(true);
    portENTER_CRITICAL(&s_lock);
    s_st.state = source;
    s_st.progress = total ? 0 : -1;
    s_st.version[0] = '\0';
    s_st.msg[0] = '\0';
    portEXIT_CRITICAL(&s_lock);
    xSemaphoreGive(s_mutex);
    ESP_LOGI(TAG, "%s started (%u bytes) -> %s", source == OTA_DOWNLOADING ? "download" : "upload",
             (unsigned)total, s_part->label);
    return ESP_OK;
}

esp_err_t ota_begin(ota_state_t source, size_t total)
{
    lock_init();
    const esp_err_t err = can_start();
    return err == ESP_OK ? session_start(source, total) : err;
}

/* The first HEAD_LEN bytes of the app are in s_head: check them and open the slot. */
static esp_err_t check_head_locked(void)
{
    const esp_image_header_t *ih = (const esp_image_header_t *)s_head;
    const esp_app_desc_t *d = (const esp_app_desc_t *)(s_head + DESC_OFFSET);
    if (ih->magic != ESP_IMAGE_HEADER_MAGIC) {
        fail_locked("file non valido");
        return ESP_FAIL;
    }
    if (d->magic_word != ESP_APP_DESC_MAGIC_WORD) {
        if (s_app_start == 0) {
            /* a bootloader: this is the full release image, the app starts further on */
            s_app_start = OTA_FULL_APP_OFFSET;
            s_phase = PH_SKIP;
            s_head_len = 0;
            return ESP_OK;
        }
        fail_locked("file non valido");
        return ESP_FAIL;
    }
    if (ih->chip_id != CONFIG_IDF_FIRMWARE_CHIP_ID) {
        fail_locked("firmware per un altro chip");
        return ESP_FAIL;
    }
    char name[sizeof(d->project_name) + 1] = {0};
    memcpy(name, d->project_name, sizeof(d->project_name));
    if (strcmp(name, esp_app_get_description()->project_name) != 0) {
        fail_locked("non è un firmware di F1d0");
        return ESP_FAIL;
    }
    portENTER_CRITICAL(&s_lock);
    memcpy(s_st.version, d->version, sizeof(s_st.version) - 1);
    s_st.version[sizeof(s_st.version) - 1] = '\0';
    portEXIT_CRITICAL(&s_lock);
    esp_err_t err = esp_ota_begin(s_part, OTA_WITH_SEQUENTIAL_WRITES, &s_handle);
    if (err != ESP_OK) {
        /* the running firmware is still on probation (rollback): it must prove itself first */
        fail_locked(err == ESP_ERR_OTA_ROLLBACK_INVALID_STATE ? "F1d0 si sta ancora avviando, riprova tra poco"
                                                              : "scrittura non riuscita");
        return err;
    }
    s_open = true;
    err = esp_ota_write(s_handle, s_head, s_head_len);
    if (err != ESP_OK) {
        fail_locked("scrittura non riuscita");
        return err;
    }
    ESP_LOGI(TAG, "image %.32s%s", d->version, s_app_start ? " (from the full image)" : "");
    s_phase = PH_WRITE;
    return ESP_OK;
}

esp_err_t ota_write(const void *data, size_t len)
{
    const uint8_t *p = data;
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    esp_err_t err = ESP_OK;
    if (s_st.state != OTA_RECEIVING && s_st.state != OTA_DOWNLOADING) {
        err = ESP_ERR_INVALID_STATE;
    }
    while (err == ESP_OK && len > 0) {
        size_t n;
        if (s_phase == PH_SKIP) {
            n = s_app_start - s_pos < len ? s_app_start - s_pos : len;
            if (s_pos + n == s_app_start) {
                s_phase = PH_HEAD;
            }
        } else if (s_phase == PH_HEAD) {
            n = HEAD_LEN - s_head_len < len ? HEAD_LEN - s_head_len : len;
            memcpy(s_head + s_head_len, p, n);
            s_head_len += n;
            if (s_head_len == HEAD_LEN) {
                err = check_head_locked();
            }
        } else {
            n = len;
            const int64_t t = esp_timer_get_time();
            err = esp_ota_write(s_handle, p, n);
            s_flash_us += esp_timer_get_time() - t;
            if (err != ESP_OK) {
                fail_locked(err == ESP_ERR_OTA_VALIDATE_FAILED ? "file non valido" : "scrittura non riuscita");
            }
        }
        p += n;
        len -= n;
        s_pos += n;
    }
    if (err == ESP_OK && s_total) {
        const int pct = (int)((uint64_t)s_pos * 100 / s_total);
        portENTER_CRITICAL(&s_lock);
        s_st.progress = pct > 100 ? 100 : pct;
        portEXIT_CRITICAL(&s_lock);
    }
    xSemaphoreGive(s_mutex);
    return err;
}

esp_err_t ota_end(void)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (!s_open || s_phase != PH_WRITE) {
        if (s_st.state == OTA_RECEIVING || s_st.state == OTA_DOWNLOADING) {
            fail_locked("file incompleto");
        }
        xSemaphoreGive(s_mutex);
        return ESP_FAIL;
    }
    s_open = false;
    ESP_LOGI(TAG, "%u bytes in %lld ms (flash %lld ms)", (unsigned)s_pos, (esp_timer_get_time() - s_t0_us) / 1000,
             s_flash_us / 1000);
    const esp_err_t err = esp_ota_end(s_handle);   /* checks the image and its SHA-256 */
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "image check failed: %s", esp_err_to_name(err));
        set_state(OTA_ERROR, err == ESP_ERR_OTA_VALIDATE_FAILED ? "file danneggiato o incompleto" : "scrittura non riuscita");
        xSemaphoreGive(s_mutex);
        return err;
    }
    radio_awake(false);
    portENTER_CRITICAL(&s_lock);
    s_st.state = OTA_CONFIRM;
    s_st.progress = 100;
    s_deadline_us = esp_timer_get_time() + OTA_CONFIRM_MS * 1000LL;
    portEXIT_CRITICAL(&s_lock);
    xSemaphoreGive(s_mutex);
    ESP_LOGI(TAG, "image %s ready in %s: press the button to install", s_st.version, s_part->label);
    return ESP_OK;
}

void ota_abort(const char *msg)
{
    lock_init();
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (s_st.state == OTA_RECEIVING || s_st.state == OTA_DOWNLOADING || s_open) {
        fail_locked(msg);
    }
    xSemaphoreGive(s_mutex);
}

static void restart_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(1500));    /* let the page read the new state */
    esp_restart();
}

void ota_confirm(void)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (s_st.state != OTA_CONFIRM) {
        xSemaphoreGive(s_mutex);
        return;
    }
    const esp_err_t err = esp_ota_set_boot_partition(s_part);
    if (err != ESP_OK) {
        set_state(OTA_ERROR, "installazione non riuscita");
        xSemaphoreGive(s_mutex);
        return;
    }
    set_state(OTA_INSTALLING, NULL);
    xSemaphoreGive(s_mutex);
    ESP_LOGI(TAG, "installing %s, restarting", s_st.version);
    xTaskCreate(restart_task, "ota_restart", 2048, NULL, 5, NULL);
}

void ota_cancel(void)
{
    if (ota_waiting_confirm()) {
        /* the slot keeps the image but stays unbootable: nothing to undo */
        ESP_LOGW(TAG, "update cancelled with the button");
        s_cooldown_us = esp_timer_get_time() + OTA_COOLDOWN_MS * 1000LL;
        set_state(OTA_ERROR, "annullato dal tasto");
    }
}

void ota_tick(void)
{
    portENTER_CRITICAL(&s_lock);
    const ota_state_t st = s_st.state;
    portEXIT_CRITICAL(&s_lock);
    const int64_t now = esp_timer_get_time();
    if (st == OTA_CONFIRM && now >= s_deadline_us) {
        ESP_LOGW(TAG, "button not pressed: update cancelled");
        s_cooldown_us = now + OTA_COOLDOWN_MS * 1000LL;
        set_state(OTA_ERROR, "annullato: tasto non premuto");
    } else if (st == OTA_ERROR && now - s_error_us >= OTA_ERROR_MS * 1000LL) {
        set_state(OTA_IDLE, "");
    }
}

void ota_mark_valid(void)
{
    esp_ota_img_states_t st;
    const esp_partition_t *run = esp_ota_get_running_partition();
    if (esp_ota_get_state_partition(run, &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY) {
        esp_ota_mark_app_valid_cancel_rollback();
        ESP_LOGI(TAG, "new firmware in %s works: rollback cancelled", run->label);
    }
}

/* ---- GitHub ---- */

static bool tag_ok(const char *t)
{
    /* vMAJOR.MINOR.PATCH, digits only: the URL is built from it */
    if (t[0] != 'v') {
        return false;
    }
    int dots = 0, digits = 0;
    for (const char *c = t + 1; *c; c++) {
        if (*c == '.') {
            if (!digits || ++dots > 2) {
                return false;
            }
            digits = 0;
        } else if (isdigit((unsigned char)*c) && ++digits <= 4) {
            continue;
        } else {
            return false;
        }
    }
    return dots == 2 && digits > 0 && strlen(t) < 16;
}

typedef enum { FETCH_DONE, FETCH_RETRY, FETCH_FAIL } fetch_t;

/* One HTTP request for the image from byte `from` on (Range), streamed into the OTA slot. */
static fetch_t fetch(const char *url, size_t from, uint8_t *buf, size_t size, bool *started, const char **msg)
{
    esp_http_client_config_t cfg = {
        .url = url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 15000,
        .buffer_size = 2048,        /* GitHub redirects to a long signed URL */
        .buffer_size_tx = 2048,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) {
        *msg = "memoria insufficiente";
        return FETCH_RETRY;
    }
    if (from) {
        char range[32];
        snprintf(range, sizeof(range), "bytes=%u-", (unsigned)from);
        esp_http_client_set_header(c, "Range", range);
    }
    fetch_t res = FETCH_DONE;
    int status = 0;
    int64_t len = 0;
    /* open + follow the redirects by hand (esp_http_client_perform would buffer the body) */
    for (int hop = 0; hop < 5; hop++) {
        if (esp_http_client_open(c, 0) != ESP_OK) {
            status = -1;
            break;
        }
        len = esp_http_client_fetch_headers(c);
        status = esp_http_client_get_status_code(c);
        if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
            esp_http_client_set_redirection(c);
            esp_http_client_close(c);
            continue;
        }
        break;
    }
    if (status != (from ? 206 : 200)) {
        ESP_LOGW(TAG, "GitHub: HTTP %d", status);
        *msg = status == 404 ? "release non trovata" : status < 0 ? "GitHub non raggiungibile" : "download non riuscito";
        res = status == 404 ? FETCH_FAIL : FETCH_RETRY;
    } else if (!*started) {
        if (session_start(OTA_DOWNLOADING, len > 0 ? (size_t)len : 0) != ESP_OK) {
            *msg = "nessuna partizione OTA";
            res = FETCH_FAIL;
        }
        *started = true;
    }
    size_t got = 0, next_log = 0;
    while (res == FETCH_DONE) {
        const int r = esp_http_client_read(c, (char *)buf, size);
        if (r < 0 || (r == 0 && !esp_http_client_is_complete_data_received(c))) {
            ESP_LOGW(TAG, "download interrupted after %u bytes (%d)", (unsigned)(from + got), r);
            *msg = "download interrotto";
            res = FETCH_RETRY;
        } else if (r == 0) {
            break;
        } else if (ota_write(buf, r) != ESP_OK) {
            *msg = NULL;        /* ota_write already reported the error */
            res = FETCH_FAIL;
        } else {
            got += r;
            if (got >= next_log) {
                ESP_LOGI(TAG, "%u KB, free heap %u (min %u, largest block %u)", (unsigned)((from + got) >> 10),
                         (unsigned)esp_get_free_heap_size(), (unsigned)esp_get_minimum_free_heap_size(),
                         (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
                next_log += 512 * 1024;
            }
        }
    }
    esp_http_client_close(c);
    esp_http_client_cleanup(c);
    return res;
}

#define GITHUB_TRIES    6
#define OTA_MIN_BLOCK   24000   /* TLS: 16 KB in + 4 KB out buffers, plus some room */

static void github_task(void *arg)
{
    char *url = arg;
    const size_t size = 2048;
    uint8_t *buf = malloc(size);
    const char *msg = buf ? NULL : "memoria insufficiente";
    bool started = false;
    fetch_t res = buf ? FETCH_RETRY : FETCH_FAIL;
    for (int i = 0; i < GITHUB_TRIES && res == FETCH_RETRY; i++) {
        if (i) {
            ESP_LOGW(TAG, "%s: retrying from byte %u", msg, (unsigned)(started ? s_pos : 0));
            vTaskDelay(pdMS_TO_TICKS(2000));
        }
        /* TLS allocates its 16 KB receive buffer in one piece when it connects: wait (up to
         * 15 s) for the weather request to finish and for a large enough free block */
        for (int w = 0; w < 30 && (weather_busy() || heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < OTA_MIN_BLOCK); w++) {
            vTaskDelay(pdMS_TO_TICKS(500));
        }
        msg = NULL;
        /* resume where the stream stopped: s_pos is only written by this task meanwhile */
        res = fetch(url, started ? s_pos : 0, buf, size, &started, &msg);
    }
    ESP_LOGI(TAG, "download task stack: %u bytes left", (unsigned)uxTaskGetStackHighWaterMark(NULL));
    if (res == FETCH_DONE) {
        ota_end();
    } else if (msg) {
        ota_abort(msg);
        set_state(OTA_ERROR, msg);      /* also when the session never started */
    }
    free(buf);
    free(url);
    vTaskDelete(NULL);
}

esp_err_t ota_github(const char *tag)
{
    lock_init();
    if (!tag_ok(tag)) {
        return ESP_ERR_INVALID_ARG;
    }
    const esp_err_t busy = can_start();
    if (busy != ESP_OK) {
        return busy;
    }
    char *url = malloc(160);
    if (!url) {
        return ESP_ERR_NO_MEM;
    }
    snprintf(url, 160, OTA_GITHUB_URL, tag, tag);
    radio_awake(true);
    portENTER_CRITICAL(&s_lock);
    s_st.state = OTA_DOWNLOADING;
    s_st.progress = -1;
    s_st.version[0] = '\0';
    s_st.msg[0] = '\0';
    portEXIT_CRITICAL(&s_lock);
    if (xTaskCreate(github_task, "ota_github", 8192, url, 4, NULL) != pdPASS) {
        free(url);
        set_state(OTA_ERROR, "memoria insufficiente");
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "downloading %s", tag);
    return ESP_OK;
}
