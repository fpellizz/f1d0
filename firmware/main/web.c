#include "web.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app.h"
#include "ble_app.h"
#include "ble_presence.h"
#include "esp_app_desc.h"
#include "esp_check.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_mac.h"
#include "esp_ota_ops.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "net.h"
#include "ball.h"
#include "friends.h"
#include "netwatch.h"
#include "phone_wifi.h"
#include "mind.h"
#include "notify.h"
#include "button.h"
#include "settings.h"
#include "weather.h"
#include "ota.h"
#include "wifi_vault.h"

static const char *TAG = "web";

extern const char index_html_start[] asm("_binary_index_html_start");
extern const char index_html_end[] asm("_binary_index_html_end");

/* All handlers run in the single httpd task: static buffers are safe */
static char s_body[640];
static char s_json[2048];

/* ---- helpers ---- */

static void url_decode(char *s)
{
    char *o = s;
    for (; *s; s++) {
        if (*s == '+') {
            *o++ = ' ';
        } else if (*s == '%' && isxdigit((unsigned char)s[1]) && isxdigit((unsigned char)s[2])) {
            const char hex[3] = {s[1], s[2], 0};
            *o++ = (char)strtol(hex, NULL, 16);
            s += 2;
        } else {
            *o++ = *s;
        }
    }
    *o = '\0';
}

/** Form field from s_body, URL-decoded. False if absent. */
static bool field(const char *key, char *out, size_t size)
{
    if (httpd_query_key_value(s_body, key, out, size) != ESP_OK) {
        return false;
    }
    url_decode(out);
    return true;
}

/** JSON string literal (with quotes) into out. */
static void json_str(char *out, size_t size, const char *in)
{
    size_t n = 0;
    if (size < 3) {
        return;
    }
    out[n++] = '"';
    for (; *in && n + 7 < size; in++) {
        const unsigned char c = (unsigned char)*in;
        if (c == '"' || c == '\\') {
            out[n++] = '\\';
            out[n++] = (char)c;
        } else if (c < 0x20) {
            n += snprintf(out + n, size - n, "\\u%04x", c);
        } else {
            out[n++] = (char)c;
        }
    }
    out[n++] = '"';
    out[n] = '\0';
}

/**
 * Mutating requests must carry "X-F1d0: 1": a cross-site form or fetch cannot add a custom
 * header without a CORS preflight, which this server never grants (basic CSRF guard).
 */
static esp_err_t read_post(httpd_req_t *req)
{
    char hdr[4];
    if (httpd_req_get_hdr_value_str(req, "X-F1d0", hdr, sizeof(hdr)) != ESP_OK || strcmp(hdr, "1") != 0) {
        httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "missing X-F1d0 header");
        return ESP_FAIL;
    }
    if (req->content_len >= sizeof(s_body)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "body too long");
        return ESP_FAIL;
    }
    int got = 0;
    while (got < (int)req->content_len) {
        const int r = httpd_req_recv(req, s_body + got, req->content_len - got);
        if (r <= 0) {
            if (r == HTTPD_SOCK_ERR_TIMEOUT) {
                continue;
            }
            return ESP_FAIL;
        }
        got += r;
    }
    s_body[got] = '\0';
    return ESP_OK;
}

static esp_err_t send_ok(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

static void restart_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(1500));
    esp_restart();
}

/* While the weather TLS session is open (~40 KB for a few seconds) requests wait:
 * a page reload fires several at once and together they could drain the heap. */
#define WEATHER_WAIT_MS 6000

/* The companion app sends its token (received over BLE) as "X-F1d0-App: <32 hex>" on every
 * request. A valid token marks the request as the app's (it also satisfies the notification
 * token); a wrong one is refused, never silently ignored. Without the header the request is the
 * web page's, as before: the token identifies the app, it does not lock the page out. */
static bool s_app_req;      /* current request carries a valid app token (httpd task only) */

static esp_err_t gated(httpd_req_t *req)
{
    char tok[40];
    s_app_req = false;
    if (httpd_req_get_hdr_value_str(req, "X-F1d0-App", tok, sizeof(tok)) == ESP_OK) {
        s_app_req = ble_app_token_ok(tok);
        memset(tok, 0, sizeof(tok));
        if (!s_app_req) {
            return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "bad app token");
        }
    }
    for (int t = 0; t < WEATHER_WAIT_MS && weather_busy(); t += 50) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    return ((esp_err_t (*)(httpd_req_t *))req->user_ctx)(req);
}

/* ---- handlers ---- */

static esp_err_t index_get(httpd_req_t *req)
{
    ESP_LOGI(TAG, "GET /");
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, index_html_start, index_html_end - index_html_start - 1);
}

/* "Add to home screen": the page is plain http, so this is a shortcut, not an installable PWA */
static const char MANIFEST[] =
    "{\"name\":\"F1d0\",\"short_name\":\"F1d0\",\"start_url\":\"/#home\",\"display\":\"standalone\","
    "\"background_color\":\"#0d0e12\",\"theme_color\":\"#B15CFF\","
    "\"icons\":[{\"src\":\"/icon.svg\",\"sizes\":\"any\",\"type\":\"image/svg+xml\",\"purpose\":\"any\"}]}";

static const char ICON[] =
    "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 96 96'>"
    "<rect width='96' height='96' rx='22' fill='#0d0e12'/>"
    "<rect x='20' y='30' width='20' height='28' rx='10' fill='#B15CFF'/>"
    "<rect x='56' y='30' width='20' height='28' rx='10' fill='#B15CFF'/>"
    "<path d='M36 70 q12 9 24 0' stroke='#B15CFF' stroke-width='5' fill='none' stroke-linecap='round'/>"
    "</svg>";

/* ---- firmware update ---- */

static const char *const OTA_STATES[] = {"idle", "receiving", "downloading", "confirm", "installing", "error"};

static esp_err_t ota_get_h(httpd_req_t *req)
{
    ota_status_t st;
    ota_get(&st);
    char ver[48], msg[80];
    json_str(ver, sizeof(ver), st.version);
    json_str(msg, sizeof(msg), st.msg);
    char out[384];
    snprintf(out, sizeof(out),
             "{\"state\":\"%s\",\"progress\":%d,\"version\":%s,\"msg\":%s,\"confirm_s\":%lu,\"current\":\"%s\",\"running\":\"%s\"}",
             OTA_STATES[st.state], st.progress, ver, msg, (unsigned long)((st.confirm_left_ms + 999) / 1000),
             esp_app_get_description()->version, esp_ota_get_running_partition()->label);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, out);
}

/* Raw upload of the image (application/octet-stream), streamed into the OTA slot */
static esp_err_t ota_upload(httpd_req_t *req)
{
    if (req->content_len == 0 || req->content_len > 8 * 1024 * 1024) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "file non valido");
    }
    const esp_err_t berr = ota_begin(OTA_RECEIVING, req->content_len);
    if (berr != ESP_OK) {
        /* the body is not read: close the connection instead of draining megabytes */
        httpd_resp_set_hdr(req, "Connection", "close");
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                                   berr == ESP_ERR_TIMEOUT ? "aggiornamento annullato da poco, riprova tra un minuto"
                                                           : "aggiornamento già in corso");
    }
    char *buf = malloc(2048);
    if (!buf) {
        ota_abort("memoria insufficiente");
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "memoria insufficiente");
    }
    size_t left = req->content_len;
    int timeouts = 0;
    esp_err_t err = ESP_OK;
    while (left > 0 && err == ESP_OK) {
        const int r = httpd_req_recv(req, buf, left < 2048 ? left : 2048);
        if (r == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 4) {
            continue;
        }
        if (r <= 0) {
            ota_abort("caricamento interrotto");
            err = ESP_FAIL;
            break;
        }
        timeouts = 0;
        left -= r;
        err = ota_write(buf, r);
    }
    free(buf);
    if (err == ESP_OK) {
        err = ota_end();
    }
    if (err != ESP_OK) {
        ota_status_t st;
        ota_get(&st);
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, st.msg[0] ? st.msg : "aggiornamento non riuscito");
    }
    return ota_get_h(req);
}

static esp_err_t ota_post(httpd_req_t *req)
{
    char hdr[48] = "";
    httpd_req_get_hdr_value_str(req, "Content-Type", hdr, sizeof(hdr));
    if (strncmp(hdr, "application/octet-stream", 24) == 0) {
        char x[4];
        if (httpd_req_get_hdr_value_str(req, "X-F1d0", x, sizeof(x)) != ESP_OK || strcmp(x, "1") != 0) {
            return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "missing X-F1d0 header");
        }
        return ota_upload(req);
    }
    if (read_post(req) != ESP_OK) {
        return ESP_OK;
    }
    char tag[20];
    if (!field("tag", tag, sizeof(tag))) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "tag mancante");
    }
    const esp_err_t err = ota_github(tag);
    if (err == ESP_ERR_INVALID_ARG) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "versione non valida");
    }
    if (err != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                                   err == ESP_ERR_TIMEOUT ? "aggiornamento annullato da poco, riprova tra un minuto"
                                                          : "aggiornamento già in corso");
    }
    return ota_get_h(req);
}

static esp_err_t manifest_get(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/manifest+json");
    return httpd_resp_send(req, MANIFEST, sizeof(MANIFEST) - 1);
}

static esp_err_t icon_get(httpd_req_t *req)
{
    httpd_resp_set_type(req, "image/svg+xml");
    httpd_resp_set_hdr(req, "Cache-Control", "max-age=86400");
    return httpd_resp_send(req, ICON, sizeof(ICON) - 1);
}

static const char *reset_text(esp_reset_reason_t r)
{
    switch (r) {
    case ESP_RST_POWERON: return "accensione";
    case ESP_RST_SW: return "riavvio software";
    case ESP_RST_PANIC: return "crash (panic)";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return "watchdog";
    case ESP_RST_BROWNOUT: return "calo di tensione";
    case ESP_RST_DEEPSLEEP: return "risveglio da deep sleep";
    case ESP_RST_USB: return "reset USB";
    case ESP_RST_JTAG: return "reset JTAG";
    case ESP_RST_EXT: return "reset esterno";
    default: return "sconosciuto";
    }
}

static esp_err_t version_get(httpd_req_t *req)
{
    const esp_app_desc_t *app = esp_app_get_description();
    esp_chip_info_t chip;
    esp_chip_info(&chip);
    uint32_t flash = 0;
    esp_flash_get_size(NULL, &flash);
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    net_status_t net;
    net_get(&net);
    settings_t cfg;
    settings_get(&cfg);
    char ssid[72];
    json_str(ssid, sizeof(ssid), net.state == NET_CONNECTED ? cfg.ssid : "");

    snprintf(s_json, sizeof(s_json),
             "{\"version\":\"%s\",\"project\":\"%s\",\"idf\":\"%s\",\"built\":\"%s %s\","
             "\"chip\":\"%s\",\"rev\":\"v%d.%d\",\"flash_mb\":%lu,\"img\":\"" CONFIG_ESPTOOLPY_FLASHSIZE "\","
             "\"mac\":\"%02x:%02x:%02x:%02x:%02x:%02x\",\"reset\":\"%s\","
             "\"heap\":%u,\"heap_min\":%u,\"uptime_s\":%lld,\"rssi\":%d,\"ip\":\"%s\",\"ssid\":%s,\"rejoins\":%lu}",
             app->version, app->project_name, app->idf_ver, app->date, app->time,
             CONFIG_IDF_TARGET, chip.revision / 100, chip.revision % 100, (unsigned long)(flash >> 20),
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5], reset_text(esp_reset_reason()),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_DEFAULT),
             (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_DEFAULT), esp_timer_get_time() / 1000000,
             net.state == NET_CONNECTED ? net.rssi : 0, net.ip, ssid, (unsigned long)netwatch_rejoins());
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, s_json);
}

/* Saved networks: names only, the passwords never leave the vault */
static esp_err_t networks_get(httpd_req_t *req)
{
    char saved[VAULT_MAX][33];
    const int n = vault_list(saved, VAULT_MAX);
    settings_t cfg;
    settings_get(&cfg);
    memset(cfg.pass, 0, sizeof(cfg.pass));
    size_t len = snprintf(s_json, sizeof(s_json), "{\"saved\":[");
    for (int i = 0; i < n; i++) {
        char ssid[72];
        json_str(ssid, sizeof(ssid), saved[i]);
        len += snprintf(s_json + len, sizeof(s_json) - len, "%s{\"ssid\":%s,\"active\":%s}", i ? "," : "", ssid,
                        strcmp(saved[i], cfg.ssid) == 0 ? "true" : "false");
    }
    snprintf(s_json + len, sizeof(s_json) - len, "],\"max\":%d}", VAULT_MAX);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, s_json);
}

static esp_err_t networks_post(httpd_req_t *req)
{
    ESP_RETURN_ON_FALSE(read_post(req) == ESP_OK, ESP_OK, TAG, "bad networks request");
    char ssid[40];
    if (!field("forget", ssid, sizeof(ssid)) || !ssid[0]) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "forget?");
    }
    settings_t cfg;
    settings_get(&cfg);
    const bool active = strcmp(ssid, cfg.ssid) == 0;
    memset(cfg.pass, 0, sizeof(cfg.pass));
    if (active) {
        /* without its password the next boot could not join it */
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "rete in uso: collegati prima a un'altra");
    }
    if (vault_forget(ssid) != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "rete non salvata");
    }
    return send_ok(req);
}

/* Friends: other F1d0 boards around (BLE beacons); friends first */
static esp_err_t friends_get(httpd_req_t *req)
{
    friend_info_t list[FRIENDS_MAX + NEARBY_MAX];
    const int n = friends_list(list, FRIENDS_MAX + NEARBY_MAX);
    size_t len = snprintf(s_json, sizeof(s_json), "{\"id\":\"%08lx\",\"max\":%d,\"list\":[",
                          (unsigned long)friends_own_id(), FRIENDS_MAX);
    for (int i = 0; i < n && len < sizeof(s_json); i++) {
        char name[40];
        json_str(name, sizeof(name), list[i].name);
        len += snprintf(s_json + len, sizeof(s_json) - len,
                        "%s{\"id\":\"%08lx\",\"name\":%s,\"friend\":%s,\"near\":%s,\"rssi\":%d,\"seen_s\":%ld,\"side\":\"%s\"}",
                        i ? "," : "", (unsigned long)list[i].id, name, list[i].is_friend ? "true" : "false",
                        list[i].near ? "true" : "false", list[i].rssi, (long)list[i].seen_s,
                        list[i].side == FRIEND_SIDE_LEFT ? "l" : list[i].side == FRIEND_SIDE_RIGHT ? "r" : "");
    }
    if (len < sizeof(s_json)) {
        snprintf(s_json + len, sizeof(s_json) - len, "]}");
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, s_json);
}

/* add=<id> introduces an F1d0 heard around, remove=<id> forgets a friend, side=<id>:l|r tells
 * where a friend sits (left/right of the screen), ball=<id> throws it the ball (ids in hex) */
static esp_err_t friends_post(httpd_req_t *req)
{
    ESP_RETURN_ON_FALSE(read_post(req) == ESP_OK, ESP_OK, TAG, "bad friends request");
    char v[12];
    char *end;
    if (field("ball", v, sizeof(v))) {
        const uint32_t id = (uint32_t)strtoul(v, &end, 16);
        if (!v[0] || *end || !id) {
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "id?");
        }
        app_status_t app;
        app_get_status(&app);
        if (app.asleep) {
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "dorme");
        }
        if (ball_request(id) != ESP_OK) {
            return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "amico non qui vicino");
        }
        return send_ok(req);
    }
    if (field("side", v, sizeof(v))) {
        const uint32_t id = (uint32_t)strtoul(v, &end, 16);
        if (!id || end[0] != ':' || (end[1] != 'l' && end[1] != 'r') || end[2]) {
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "side?");
        }
        if (friends_set_side(id, end[1] == 'l' ? FRIEND_SIDE_LEFT : FRIEND_SIDE_RIGHT) != ESP_OK) {
            return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "non e' un amico");
        }
        return send_ok(req);
    }
    const bool add = field("add", v, sizeof(v));
    if (!add && !field("remove", v, sizeof(v))) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "add o remove?");
    }
    const uint32_t id = (uint32_t)strtoul(v, &end, 16);
    if (!v[0] || *end || !id) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "id?");
    }
    const esp_err_t err = add ? friends_add(id) : friends_remove(id);
    if (err == ESP_ERR_NOT_FOUND) {
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, add ? "F1d0 non piu' nei paraggi" : "non e' un amico");
    }
    if (err == ESP_ERR_NO_MEM) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "troppi amici");
    }
    return send_ok(req);
}

static esp_err_t status_get(httpd_req_t *req)
{
    settings_t cfg;
    net_status_t net;
    weather_t w;
    ble_presence_t ble;
    app_status_t app;
    settings_get(&cfg);
    net_get(&net);
    weather_get(&w);
    ble_presence_get(&ble);
    phone_wifi_t wp;
    phone_wifi_get(&wp);
    mind_state_t pet;
    mind_get(&pet);
    mind_memories_t mem;
    mind_get_memories(&mem);
    char traits[64];
    mind_personality_text(traits, sizeof(traits));
    app_get_status(&app);

    char ssid[72], place[72], tz[104], name[56], time_s[24] = "";
    json_str(name, sizeof(name), cfg.name);
    json_str(ssid, sizeof(ssid), cfg.ssid);
    json_str(place, sizeof(place), cfg.place);
    json_str(tz, sizeof(tz), cfg.tz);
    if (net.time_synced) {
        const time_t now = time(NULL);
        struct tm t;
        localtime_r(&now, &t);
        strftime(time_s, sizeof(time_s), "%Y-%m-%d %H:%M:%S", &t);
    }
    const int64_t now_us = esp_timer_get_time();

    snprintf(s_json, sizeof(s_json),
             "{\"mood\":\"%s\",\"asleep\":%s,\"manual\":%s,\"time\":\"%s\","
             "\"net\":{\"state\":%d,\"ip\":\"%s\",\"host\":\"%s\",\"rssi\":%d,\"ap\":%s,\"reason\":%u,\"why\":\"%s\"},"
             "\"weather\":{\"valid\":%s,\"temp\":%.1f,\"code\":%d,\"label\":\"%s\",\"age_s\":%lld},"
             "\"ble\":{\"near\":%s,\"rssi\":%d,\"bonded\":%u,\"pairing\":%s,\"seen_s\":%lld},"
             "\"wphone\":{\"set\":%s,\"near\":%s,\"ip\":\"%s\"},"
             "\"pet\":{\"energy\":%.0f,\"affection\":%.0f,\"fun\":%.0f,\"age_d\":%lu,\"napping\":%s,"
             "\"stage\":\"%s\",\"character\":\"%s\",\"traits\":[%u,%u,%u,%u],"
             "\"born\":%lld,\"pets\":%lu,\"plays\":%lu,\"flies\":%lu,\"farts\":%lu,\"arrivals\":%lu,\"longest_away_s\":%lu},"
             "\"app\":{\"n\":%d,\"qr\":%s},"
             "\"cfg\":{\"name\":%s,\"animal\":\"%s\",\"sex\":\"%s\",\"lang\":\"%s\",\"color\":\"%06lx\",\"ssid\":%s,\"tz\":%s,\"place\":%s,\"has_loc\":%s,\"lat\":%.4f,\"lon\":%.4f,"
             "\"bright\":%u,\"night_from\":%u,\"night_to\":%u,\"info_auto\":%s,\"led_on\":%s,\"led_night\":%s},"
             "\"heap\":%u,\"uptime_s\":%lld}",
             face_mood_name(app.mood), app.asleep ? "true" : "false", app.manual ? "true" : "false", time_s,
             net.state, net.ip, net.host, net.rssi, net.ap_on ? "true" : "false", net.last_reason,
             net_reason_text(net.last_reason), w.valid ? "true" : "false", w.temp_c,
             w.code, weather_kind_label(w.kind), w.valid ? (now_us - w.updated_us) / 1000000 : -1LL,
             ble.near ? "true" : "false", ble.rssi, ble.bonded, ble.pairing ? "true" : "false",
             ble.last_seen_us ? (now_us - ble.last_seen_us) / 1000000 : -1LL, wp.set ? "true" : "false",
             wp.near ? "true" : "false", wp.ip, pet.energy, pet.affection, pet.fun, (unsigned long)pet.age_days,
             pet.napping ? "true" : "false", mind_stage_name(pet.stage), traits, pet.trait[0], pet.trait[1],
             pet.trait[2], pet.trait[3], (long long)mem.born, (unsigned long)mem.pets, (unsigned long)mem.plays,
             (unsigned long)mem.flies, (unsigned long)mem.farts, (unsigned long)mem.arrivals, (unsigned long)mem.longest_away_s, ble_app_count(),
             ble_app_secret_active() ? "true" : "false", name, cfg.animal, cfg.sex == 1 ? "m" : cfg.sex == 2 ? "f" : "", cfg.lang ? "en" : "it", (unsigned long)cfg.color, ssid, tz, place,
             cfg.has_location ? "true" : "false", cfg.lat, cfg.lon, cfg.brightness, cfg.night_from,
             cfg.night_to, cfg.info_auto ? "true" : "false",
             cfg.led_on ? "true" : "false", cfg.led_night ? "true" : "false", (unsigned)heap_caps_get_free_size(MALLOC_CAP_DEFAULT), now_us / 1000000);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, s_json);
}

static esp_err_t scan_get(httpd_req_t *req)
{
    net_ap_t aps[15];
    const int n = net_scan(aps, sizeof(aps) / sizeof(aps[0]));
    if (n < 0) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "scan failed");
    }
    size_t len = 0;
    len += snprintf(s_json + len, sizeof(s_json) - len, "[");
    for (int i = 0; i < n && len < sizeof(s_json) - 96; i++) {
        char ssid[72];
        json_str(ssid, sizeof(ssid), aps[i].ssid);
        len += snprintf(s_json + len, sizeof(s_json) - len, "%s{\"ssid\":%s,\"rssi\":%d,\"ch\":%u,\"open\":%s}",
                        i ? "," : "", ssid, aps[i].rssi, aps[i].channel, aps[i].open ? "true" : "false");
    }
    snprintf(s_json + len, sizeof(s_json) - len, "]");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, s_json);
}

static esp_err_t mood_post(httpd_req_t *req)
{
    ESP_RETURN_ON_FALSE(read_post(req) == ESP_OK, ESP_OK, TAG, "bad mood request");
    char name[16], ms_s[12] = "0";
    if (!field("mood", name, sizeof(name))) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "mood?");
    }
    field("ms", ms_s, sizeof(ms_s));
    face_mood_t mood = FACE_MOOD_COUNT;   /* "auto" */
    for (int m = 0; m < FACE_MOOD_COUNT; m++) {
        if (strcmp(name, face_mood_name(m)) == 0) {
            mood = m;
        }
    }
    if (mood == FACE_MOOD_COUNT && strcmp(name, "auto") != 0) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "unknown mood");
    }
    app_set_manual_mood(mood, (uint32_t)strtoul(ms_s, NULL, 10));
    return send_ok(req);
}

static esp_err_t info_post(httpd_req_t *req)
{
    ESP_RETURN_ON_FALSE(read_post(req) == ESP_OK, ESP_OK, TAG, "bad info request");
    app_show_info(8000);
    return send_ok(req);
}

static esp_err_t config_post(httpd_req_t *req)
{
    ESP_RETURN_ON_FALSE(read_post(req) == ESP_OK, ESP_OK, TAG, "bad config request");
    settings_t c;
    settings_get(&c);
    const settings_t old = c;
    char v[72];

    if (field("ssid", v, sizeof(v))) {
        strlcpy(c.ssid, v, sizeof(c.ssid));
    }
    /* empty password field = the saved one for that network (vault), unless "nopass" is set (open network) */
    char nopass[4] = "";
    field("nopass", nopass, sizeof(nopass));
    if (strcmp(nopass, "1") == 0) {
        c.pass[0] = '\0';
    } else if (field("pass", v, sizeof(v)) && v[0]) {
        strlcpy(c.pass, v, sizeof(c.pass));
    } else if (strcmp(c.ssid, old.ssid) != 0 && !vault_get(c.ssid, c.pass, sizeof(c.pass))) {
        memset(s_body, 0, sizeof(s_body));
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "password richiesta");
    }
    memset(v, 0, sizeof(v));
    if (field("animal", v, sizeof(v))) {
        static const char *const ANIMALS[] = {"cat",   "dog", "chick", "koala", "monkey",  "bunny",
                                              "panda", "hamster", "fox", "bear", "penguin", "piglet"};
        bool ok = false;
        for (size_t i = 0; i < sizeof(ANIMALS) / sizeof(ANIMALS[0]); i++) {
            ok |= strcmp(v, ANIMALS[i]) == 0;
        }
        if (!ok) {
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "animal?");
        }
        strlcpy(c.animal, v, sizeof(c.animal));
    }
    if (field("sex", v, sizeof(v))) {
        /* m | f; empty = not set (the Italian texts then use the masculine) */
        if (v[0] && strcmp(v, "m") != 0 && strcmp(v, "f") != 0) {
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "sex?");
        }
        c.sex = v[0] == 'm' ? 1 : v[0] == 'f' ? 2 : 0;
    }
    if (field("lang", v, sizeof(v))) {
        /* display language (the page keeps its own copy in localStorage) */
        if (strcmp(v, "it") != 0 && strcmp(v, "en") != 0) {
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "lang?");
        }
        c.lang = v[0] == 'e';
    }
    if (field("color", v, sizeof(v))) {
        /* "rrggbb"; too dark colours are brightened: the face must stand out on black */
        char *end;
        const unsigned long rgb = strtoul(v, &end, 16);
        if (strlen(v) != 6 || *end || rgb > 0xFFFFFF) {
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "color?");
        }
        uint32_t r = rgb >> 16, g = (rgb >> 8) & 0xFF, b = rgb & 0xFF;
        const uint32_t max = r > g ? (r > b ? r : b) : (g > b ? g : b);
        if (max < 0x90) {
            r = max ? r * 0x90 / max : 0x90;
            g = max ? g * 0x90 / max : 0x90;
            b = max ? b * 0x90 / max : 0x90;
        }
        c.color = r << 16 | g << 8 | b;
    }
    if (field("tz", v, sizeof(v)) && v[0]) {
        strlcpy(c.tz, v, sizeof(c.tz));
    }
    if (field("place", v, sizeof(v))) {
        strlcpy(c.place, v, sizeof(c.place));
    }
    if (field("name", v, sizeof(v))) {
        /* printable ASCII only: the display fonts have no accented letters */
        size_t n = 0;
        for (const char *p = v; *p && n + 1 < sizeof(c.name); p++) {
            if (*p >= 0x20 && *p < 0x7F) {
                c.name[n++] = *p;
            }
        }
        c.name[n] = '\0';
        if (!n) {
            strcpy(c.name, "F1d0");
        }
    }
    char lat[24], lon[24];
    if (field("lat", lat, sizeof(lat)) && field("lon", lon, sizeof(lon))) {
        if (lat[0] && lon[0]) {
            const float la = strtof(lat, NULL), lo = strtof(lon, NULL);
            if (la < -90 || la > 90 || lo < -180 || lo > 180) {
                return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad coordinates");
            }
            c.lat = la;
            c.lon = lo;
            c.has_location = true;
        } else {
            c.has_location = false;
        }
    }
    if (field("bright", v, sizeof(v))) {
        const long b = strtol(v, NULL, 10);
        c.brightness = b < 5 ? 5 : b > 100 ? 100 : (uint8_t)b;
    }
    if (field("night_from", v, sizeof(v))) {
        c.night_from = (uint8_t)(strtoul(v, NULL, 10) % 24);
    }
    if (field("night_to", v, sizeof(v))) {
        c.night_to = (uint8_t)(strtoul(v, NULL, 10) % 24);
    }
    if (field("info_auto", v, sizeof(v))) {
        c.info_auto = v[0] == '1';
    }
    if (field("led_on", v, sizeof(v))) {
        c.led_on = v[0] == '1';
    }
    if (field("led_night", v, sizeof(v))) {
        c.led_night = v[0] == '1';
    }
    if (settings_set(&c) != ESP_OK) {
        memset(c.pass, 0, sizeof(c.pass));
        memset(s_body, 0, sizeof(s_body));
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   "salvataggio non riuscito (archivio password non disponibile?)");
    }

    if (strcmp(c.tz, old.tz) != 0) {
        net_apply_tz();
    }
    if (c.has_location && (!old.has_location || c.lat != old.lat || c.lon != old.lon)) {
        weather_set_location(c.lat, c.lon);
    }
    if (strcmp(c.name, old.name) != 0) {
        net_set_hostname(c.name);           /* <name>.local follows the pet name */
        ble_presence_beacon_update(false);  /* friends see the new name */
    }
    const bool restart = strcmp(c.ssid, old.ssid) != 0 || strcmp(c.pass, old.pass) != 0;
    memset(c.pass, 0, sizeof(c.pass));
    memset(s_body, 0, sizeof(s_body));      /* the form held the password in clear */
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, restart ? "{\"ok\":true,\"restart\":true}" : "{\"ok\":true}");
    if (restart) {
        ESP_LOGI(TAG, "Wi-Fi settings changed, restarting");
        xTaskCreate(restart_task, "restart", 2048, NULL, 5, NULL);
    }
    return ESP_OK;
}

static esp_err_t ble_post(httpd_req_t *req)
{
    ESP_RETURN_ON_FALSE(read_post(req) == ESP_OK, ESP_OK, TAG, "bad ble request");
    char action[12];
    if (!field("action", action, sizeof(action))) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "action?");
    }
    esp_err_t err;
    if (strcmp(action, "pair") == 0) {
        err = ble_presence_start_pairing(120);
    } else if (strcmp(action, "forget") == 0) {
        err = ble_presence_forget_all();
    } else {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "unknown action");
    }
    if (err != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, esp_err_to_name(err));
    }
    return send_ok(req);
}

/* action=this: the device making the request becomes "my phone" (Wi-Fi presence); action=forget */
static esp_err_t phone_post(httpd_req_t *req)
{
    ESP_RETURN_ON_FALSE(read_post(req) == ESP_OK, ESP_OK, TAG, "bad phone request");
    char action[12];
    if (!field("action", action, sizeof(action))) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "action?");
    }
    if (strcmp(action, "forget") == 0) {
        phone_wifi_forget();
        return send_ok(req);
    }
    if (strcmp(action, "this") != 0) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "unknown action");
    }
    struct sockaddr_storage peer;
    socklen_t len = sizeof(peer);
    if (getpeername(httpd_req_to_sockfd(req), (struct sockaddr *)&peer, &len) != 0) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "peer?");
    }
    uint32_t ip = 0;
    if (peer.ss_family == AF_INET) {
        ip = ((struct sockaddr_in *)&peer)->sin_addr.s_addr;
    } else if (peer.ss_family == AF_INET6) {
        memcpy(&ip, &((struct sockaddr_in6 *)&peer)->sin6_addr.s6_addr[12], 4);   /* IPv4-mapped */
    }
    const esp_err_t err = ip ? phone_wifi_register(ip) : ESP_ERR_NOT_SUPPORTED;
    if (err == ESP_ERR_NOT_FOUND || err == ESP_ERR_NOT_SUPPORTED) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "apri la pagina dal telefono, sulla rete di casa");
    }
    if (err != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, esp_err_to_name(err));
    }
    return send_ok(req);
}

/* Diary, newest first: [{"t":epoch or 0,"e":"text"}] */
static esp_err_t diary_get(httpd_req_t *req)
{
    static mind_diary_entry_t d[MIND_DIARY_LEN];     /* httpd runs handlers one at a time */
    const int n = mind_diary(d, MIND_DIARY_LEN);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_sendstr_chunk(req, "[");
    for (int i = 0; i < n; i++) {
        char text[2 * sizeof(d[i].text) + 2];
        json_str(text, sizeof(text), d[i].text);
        char item[sizeof(text) + 40];
        snprintf(item, sizeof(item), "%s{\"t\":%lld,\"e\":%s}", i ? "," : "", (long long)d[i].t, text);
        httpd_resp_sendstr_chunk(req, item);
    }
    httpd_resp_sendstr_chunk(req, "]");
    return httpd_resp_sendstr_chunk(req, NULL);
}

/* action=pet|play|stats|qr: same as a short / double press / 5 s / 10 s hold; yawn|stretch|look|fly|doze|dizzy|sneeze|roll|read|fart|confetti|hiccup|shiver|drink|cuckoo|bubble|peek: scene */
static esp_err_t act_post(httpd_req_t *req)
{
    ESP_RETURN_ON_FALSE(read_post(req) == ESP_OK, ESP_OK, TAG, "bad act request");
    char action[12];
    if (!field("action", action, sizeof(action))) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "action?");
    }
    if (strcmp(action, "pet") == 0) {
        app_poke(BUTTON_SHORT);
    } else if (strcmp(action, "play") == 0) {
        app_poke(BUTTON_DOUBLE);
    } else if (strcmp(action, "random") == 0) {
        app_poke(BUTTON_TRIPLE);        /* same as a triple press: a surprise scene */
    } else if (strcmp(action, "stats") == 0) {
        app_poke(BUTTON_HOLD_STATS);
    } else if (strcmp(action, "qr") == 0) {
        app_poke(BUTTON_HOLD_QR);
    } else if (strcmp(action, "yawn") == 0) {
        app_play_scene(FACE_SCENE_YAWN);
    } else if (strcmp(action, "stretch") == 0) {
        app_play_scene(FACE_SCENE_STRETCH);
    } else if (strcmp(action, "look") == 0) {
        app_play_scene(FACE_SCENE_LOOK_AROUND);
    } else if (strcmp(action, "fly") == 0) {
        app_play_scene(FACE_SCENE_FLY);
    } else if (strcmp(action, "doze") == 0) {
        app_play_scene(FACE_SCENE_DOZE);
    } else if (strcmp(action, "dizzy") == 0) {
        app_play_scene(FACE_SCENE_DIZZY);
    } else if (strcmp(action, "sneeze") == 0) {
        app_play_scene(FACE_SCENE_SNEEZE);
    } else if (strcmp(action, "roll") == 0) {
        app_play_scene(FACE_SCENE_ROLL);
    } else if (strcmp(action, "read") == 0) {
        app_play_scene(FACE_SCENE_READ);
    } else if (strcmp(action, "fart") == 0) {
        app_play_scene(FACE_SCENE_FART);
    } else if (strcmp(action, "confetti") == 0) {
        app_play_scene(FACE_SCENE_CONFETTI);
    } else if (strcmp(action, "hiccup") == 0) {
        app_play_scene(FACE_SCENE_HICCUP);
    } else if (strcmp(action, "shiver") == 0) {
        app_play_scene(FACE_SCENE_SHIVER);
    } else if (strcmp(action, "drink") == 0) {
        app_play_scene(FACE_SCENE_DRINK);
    } else if (strcmp(action, "cuckoo") == 0) {
        app_play_scene(FACE_SCENE_CUCKOO);
    } else if (strcmp(action, "bubble") == 0) {
        app_play_scene(FACE_SCENE_BUBBLE);
    } else if (strcmp(action, "peek") == 0) {
        app_play_scene(FACE_SCENE_PEEK);
    } else {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "unknown action");
    }
    return send_ok(req);
}

/*
 * Phone notifications. POST /api/notify (form body, header "X-F1d0: 1"):
 *   type=mail|message|call|call_end   from=<sender> app=<app name or package>   [token=<shared token>]
 *   (a known app, e.g. WhatsApp / com.whatsapp, turns the eyes into its icon: notify_app_kind())
 *   type=token_new | token_clear      generate / remove the shared token
 * When a token is set every call must carry it. It keeps casual or accidental callers out; it is
 * plain HTTP on the LAN like the rest of the page, so it is not protection against an attacker
 * who can sniff the network. GET /api/notify returns the token (for the page) and the counters.
 */
static bool token_ok(const settings_t *cfg)
{
    if (!cfg->notify_token[0] || s_app_req) {     /* a paired app's token is good too */
        return true;
    }
    char tok[24];
    return field("token", tok, sizeof(tok)) && strcmp(tok, cfg->notify_token) == 0;
}

static esp_err_t notify_get_h(httpd_req_t *req)
{
    settings_t cfg;
    settings_get(&cfg);
    uint32_t mails, msgs, calls;
    notify_counts(&mails, &msgs, &calls);
    snprintf(s_json, sizeof(s_json), "{\"token\":\"%s\",\"mail\":%lu,\"message\":%lu,\"call\":%lu,\"ringing\":%s}",
             cfg.notify_token, (unsigned long)mails, (unsigned long)msgs, (unsigned long)calls,
             notify_call_active() ? "true" : "false");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, s_json);
}

static esp_err_t notify_post_h(httpd_req_t *req)
{
    ESP_RETURN_ON_FALSE(read_post(req) == ESP_OK, ESP_OK, TAG, "bad notify request");
    settings_t cfg;
    settings_get(&cfg);
    if (!token_ok(&cfg)) {
        return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "bad token");
    }
    char type[12], from[64] = "", app[48] = "";     /* app: a package name or a label */
    if (!field("type", type, sizeof(type))) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "type?");
    }
    if (strcmp(type, "token_new") == 0 || strcmp(type, "token_clear") == 0) {
        if (type[6] == 'n') {
            notify_new_token(cfg.notify_token, sizeof(cfg.notify_token));
        } else {
            cfg.notify_token[0] = '\0';
        }
        if (settings_set(&cfg) != ESP_OK) {
            return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "save failed");
        }
        return send_ok(req);
    }
    field("from", from, sizeof(from));
    field("app", app, sizeof(app));
    notify_type_t ty = NOTIFY_NONE;
    if (strcmp(type, "mail") == 0) {
        ty = NOTIFY_MAIL;
    } else if (strcmp(type, "message") == 0) {
        ty = NOTIFY_MESSAGE;
    } else if (strcmp(type, "call") == 0) {
        ty = NOTIFY_CALL;
    } else if (strcmp(type, "call_end") == 0) {
        ty = NOTIFY_CALL_END;
    }
    if (!notify_post(ty, from, app)) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "unknown type");
    }
    return send_ok(req);
}

/* Companion apps: GET lists them (label, date; never the token), POST action=pair shows the
 * pairing QR code on the display (the secret never leaves the screen), action=remove&i=<n>
 * forgets an app and its Bluetooth bond. */
static esp_err_t app_get_h(httpd_req_t *req)
{
    ble_app_info_t list[BLE_APP_MAX];
    const int n = ble_app_list(list, BLE_APP_MAX);
    size_t len = snprintf(s_json, sizeof(s_json), "{\"ble\":%s,\"qr\":%s,\"max\":%d,\"apps\":[",
                          ble_presence_ready() ? "true" : "false", ble_app_secret_active() ? "true" : "false",
                          BLE_APP_MAX);
    for (int i = 0; i < n; i++) {
        char label[40];
        json_str(label, sizeof(label), list[i].label);
        len += snprintf(s_json + len, sizeof(s_json) - len, "%s{\"i\":%d,\"label\":%s,\"created\":%lu}", i ? "," : "",
                        i, label, (unsigned long)list[i].created);
    }
    snprintf(s_json + len, sizeof(s_json) - len, "]}");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, s_json);
}

static esp_err_t app_post_h(httpd_req_t *req)
{
    ESP_RETURN_ON_FALSE(read_post(req) == ESP_OK, ESP_OK, TAG, "bad app request");
    char action[12], v[8];
    if (!field("action", action, sizeof(action))) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "action?");
    }
    if (strcmp(action, "pair") == 0) {
        if (!ble_presence_ready()) {
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Bluetooth non attivo");
        }
        app_show_pair_qr();
        return send_ok(req);
    }
    if (strcmp(action, "remove") == 0) {
        char *end = v;
        long i = field("i", v, sizeof(v)) ? strtol(v, &end, 10) : -1;
        if (end == v || *end) {
            i = -1;
        }
        if (i < 0 || ble_app_remove((int)i) == ESP_ERR_NOT_FOUND) {
            return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "app non trovata");
        }
        return send_ok(req);
    }
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "unknown action");
}

/* Any unknown URL (captive-portal probes such as /generate_204, /hotspot-detect.html) -> setup page */
static esp_err_t not_found(httpd_req_t *req, httpd_err_code_t err)
{
    (void)err;
    ESP_LOGI(TAG, "redirect %s", req->uri);
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    return httpd_resp_send(req, NULL, 0);
}

esp_err_t web_start(void)
{
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size = 6144;
    cfg.max_uri_handlers = 24;
    cfg.max_open_sockets = 4;
    cfg.lru_purge_enable = true;

    httpd_handle_t srv = NULL;
    ESP_RETURN_ON_ERROR(httpd_start(&srv, &cfg), TAG, "start");

    static const httpd_uri_t uris[] = {
        {.uri = "/", .method = HTTP_GET, .handler = index_get},
        {.uri = "/api/status", .method = HTTP_GET, .handler = status_get},
        {.uri = "/api/scan", .method = HTTP_GET, .handler = scan_get},
        {.uri = "/api/mood", .method = HTTP_POST, .handler = mood_post},
        {.uri = "/api/info", .method = HTTP_POST, .handler = info_post},
        {.uri = "/api/config", .method = HTTP_POST, .handler = config_post},
        {.uri = "/api/ble", .method = HTTP_POST, .handler = ble_post},
        {.uri = "/api/phone", .method = HTTP_POST, .handler = phone_post},
        {.uri = "/api/diary", .method = HTTP_GET, .handler = diary_get},
        {.uri = "/api/act", .method = HTTP_POST, .handler = act_post},
        {.uri = "/api/version", .method = HTTP_GET, .handler = version_get},
        {.uri = "/api/networks", .method = HTTP_GET, .handler = networks_get},
        {.uri = "/api/networks", .method = HTTP_POST, .handler = networks_post},
        {.uri = "/api/friends", .method = HTTP_GET, .handler = friends_get},
        {.uri = "/api/friends", .method = HTTP_POST, .handler = friends_post},
        {.uri = "/api/notify", .method = HTTP_GET, .handler = notify_get_h},
        {.uri = "/api/notify", .method = HTTP_POST, .handler = notify_post_h},
        {.uri = "/api/ota", .method = HTTP_GET, .handler = ota_get_h},
        {.uri = "/api/ota", .method = HTTP_POST, .handler = ota_post},
        {.uri = "/api/app", .method = HTTP_GET, .handler = app_get_h},
        {.uri = "/api/app", .method = HTTP_POST, .handler = app_post_h},
        {.uri = "/manifest.json", .method = HTTP_GET, .handler = manifest_get},
        {.uri = "/icon.svg", .method = HTTP_GET, .handler = icon_get},
    };
    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
        httpd_uri_t u = uris[i];
        u.user_ctx = (void *)u.handler;     /* every request goes through gated() */
        u.handler = gated;
        ESP_RETURN_ON_ERROR(httpd_register_uri_handler(srv, &u), TAG, "uri %s", u.uri);
    }
    httpd_register_err_handler(srv, HTTPD_404_NOT_FOUND, not_found);
    ESP_LOGI(TAG, "listening on :80");
    return ESP_OK;
}
