#include "settings.h"

#include <string.h>

#include "bootloader_random.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "wifi_vault.h"

static const char *TAG = "settings";
static const char *NS = "f1d0";

/* Central European time; change from the web page */
#define DEFAULT_TZ "CET-1CEST,M3.5.0,M10.5.0/3"

static settings_t s_cfg;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static volatile uint8_t s_lang;

bool lang_is_en(void)
{
    return s_lang == 1;
}

static void load_str(nvs_handle_t h, const char *key, char *dst, size_t size)
{
    size_t len = size;
    if (nvs_get_str(h, key, dst, &len) != ESP_OK) {
        dst[0] = '\0';
    }
}

static float load_float(nvs_handle_t h, const char *key)
{
    uint32_t raw = 0;
    float f = 0;
    nvs_get_u32(h, key, &raw);
    memcpy(&f, &raw, sizeof(f));
    return f;
}

static esp_err_t save_float(nvs_handle_t h, const char *key, float f)
{
    uint32_t raw;
    memcpy(&raw, &f, sizeof(raw));
    return nvs_set_u32(h, key, raw);
}

esp_err_t settings_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS layout changed, erasing");
        ESP_RETURN_ON_ERROR(nvs_flash_erase(), TAG, "erase");
        err = nvs_flash_init();
    }
    ESP_RETURN_ON_ERROR(err, TAG, "nvs init");
    if (vault_init() != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi vault unavailable: saved passwords cannot be read");
    }

    settings_t c = {
        .brightness = 80,
        .night_from = 23,
        .night_to = 7,
        .info_auto = true,
        .led_on = true,
        .led_night = true,
        .color = 0xB15CFF,
    };
    strcpy(c.tz, DEFAULT_TZ);
    strcpy(c.name, "F1d0");
    strcpy(c.animal, "cat");
    bool migrate = false;

    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) == ESP_OK) {
        uint8_t u8;
        load_str(h, "ssid", c.ssid, sizeof(c.ssid));
        /* older firmware kept the password in clear: move it to the vault (below) */
        load_str(h, "pass", c.pass, sizeof(c.pass));
        migrate = c.pass[0] != '\0';
        char tz[sizeof(c.tz)];
        load_str(h, "tz", tz, sizeof(tz));
        if (tz[0]) {
            strcpy(c.tz, tz);
        }
        load_str(h, "place", c.place, sizeof(c.place));
        char name[sizeof(c.name)];
        load_str(h, "name", name, sizeof(name));
        if (name[0]) {
            strcpy(c.name, name);
        }
        char animal[sizeof(c.animal)];
        load_str(h, "animal", animal, sizeof(animal));
        if (animal[0]) {
            strcpy(c.animal, animal);
        }
        if (nvs_get_u8(h, "sex", &u8) == ESP_OK && u8 <= 2) {
            c.sex = u8;
        }
        if (nvs_get_u8(h, "lang", &u8) == ESP_OK && u8 <= 1) {
            c.lang = u8;
        }
        uint32_t u32;
        if (nvs_get_u32(h, "color", &u32) == ESP_OK && u32 <= 0xFFFFFF) {
            c.color = u32;
        }
        if (nvs_get_u8(h, "has_loc", &u8) == ESP_OK) {
            c.has_location = u8 != 0;
        }
        c.lat = load_float(h, "lat");
        c.lon = load_float(h, "lon");
        if (nvs_get_u8(h, "bright", &u8) == ESP_OK && u8 >= 5 && u8 <= 100) {
            c.brightness = u8;
        }
        if (nvs_get_u8(h, "night_f", &u8) == ESP_OK && u8 < 24) {
            c.night_from = u8;
        }
        if (nvs_get_u8(h, "night_t", &u8) == ESP_OK && u8 < 24) {
            c.night_to = u8;
        }
        if (nvs_get_u8(h, "info_auto", &u8) == ESP_OK) {
            c.info_auto = u8 != 0;
        }
        if (nvs_get_u8(h, "led_on", &u8) == ESP_OK) {
            c.led_on = u8 != 0;
        }
        if (nvs_get_u8(h, "led_night", &u8) == ESP_OK) {
            c.led_night = u8 != 0;
        }
        load_str(h, "ntf_tok", c.notify_token, sizeof(c.notify_token));
        size_t mac_len = sizeof(c.phone_mac);
        if (nvs_get_u8(h, "has_phone", &u8) == ESP_OK && u8 &&
            nvs_get_u32(h, "ph_ip", &c.phone_ip) == ESP_OK &&
            nvs_get_blob(h, "ph_mac", c.phone_mac, &mac_len) == ESP_OK && mac_len == sizeof(c.phone_mac)) {
            c.has_phone = true;
        }
        nvs_close(h);
    }

    if (migrate) {
        /* the radio is still off: enable the hardware entropy source for the GCM nonce */
        bootloader_random_enable();
        const bool moved = !c.ssid[0] || vault_put(c.ssid, c.pass) == ESP_OK;
        bootloader_random_disable();
        if (moved && nvs_open(NS, NVS_READWRITE, &h) == ESP_OK) {
            nvs_erase_key(h, "pass");
            nvs_commit(h);
            nvs_close(h);
            ESP_LOGI(TAG, "clear-text Wi-Fi password removed (moved to the vault)");
        }
    } else if (c.ssid[0] && !vault_get(c.ssid, c.pass, sizeof(c.pass))) {
        c.pass[0] = '\0';
        ESP_LOGW(TAG, "no saved password for the configured network");
    }

    portENTER_CRITICAL(&s_lock);
    s_cfg = c;
    s_lang = c.lang;
    portEXIT_CRITICAL(&s_lock);
    ESP_LOGI(TAG, "wifi=%s location=%s tz=%s", c.ssid[0] ? "configured" : "not set",
             c.has_location ? "set" : "not set", c.tz);
    return ESP_OK;
}

void settings_get(settings_t *out)
{
    portENTER_CRITICAL(&s_lock);
    *out = s_cfg;
    portEXIT_CRITICAL(&s_lock);
}

esp_err_t settings_set(const settings_t *in)
{
    settings_t old;
    settings_get(&old);
    if (in->ssid[0] && (strcmp(in->ssid, old.ssid) != 0 || strcmp(in->pass, old.pass) != 0)) {
        ESP_RETURN_ON_ERROR(vault_put(in->ssid, in->pass), TAG, "vault");
    }
    nvs_handle_t h;
    ESP_RETURN_ON_ERROR(nvs_open(NS, NVS_READWRITE, &h), TAG, "open");
    esp_err_t err = ESP_OK;
    err |= nvs_set_str(h, "ssid", in->ssid);
    err |= nvs_set_str(h, "tz", in->tz);
    err |= nvs_set_str(h, "place", in->place);
    err |= nvs_set_str(h, "name", in->name);
    err |= nvs_set_str(h, "animal", in->animal);
    err |= nvs_set_u8(h, "lang", in->lang);
    err |= nvs_set_u8(h, "sex", in->sex);
    err |= nvs_set_str(h, "ntf_tok", in->notify_token);
    err |= nvs_set_u32(h, "color", in->color);
    err |= nvs_set_u8(h, "has_loc", in->has_location);
    err |= save_float(h, "lat", in->lat);
    err |= save_float(h, "lon", in->lon);
    err |= nvs_set_u8(h, "bright", in->brightness);
    err |= nvs_set_u8(h, "night_f", in->night_from);
    err |= nvs_set_u8(h, "night_t", in->night_to);
    err |= nvs_set_u8(h, "info_auto", in->info_auto);
    err |= nvs_set_u8(h, "led_on", in->led_on);
    err |= nvs_set_u8(h, "led_night", in->led_night);
    err |= nvs_set_u8(h, "has_phone", in->has_phone);
    err |= nvs_set_u32(h, "ph_ip", in->phone_ip);
    err |= nvs_set_blob(h, "ph_mac", in->phone_mac, sizeof(in->phone_mac));
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    ESP_RETURN_ON_ERROR(err == ESP_OK ? ESP_OK : ESP_FAIL, TAG, "write");

    portENTER_CRITICAL(&s_lock);
    s_cfg = *in;
    s_lang = in->lang;
    portEXIT_CRITICAL(&s_lock);
    ESP_LOGI(TAG, "saved");
    return ESP_OK;
}
