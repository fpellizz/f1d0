#include "ble_app.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "app.h"
#include "ble_presence.h"
#include "button.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "face.h"
#include "freertos/FreeRTOS.h"
#include "friends.h"
#include "host/ble_hs.h"
#include "lwip/ip4_addr.h"
#include "mind.h"
#include "net.h"
#include "notify.h"
#include "nvs.h"
#include "ota.h"
#include "phone_wifi.h"
#include "psa/crypto.h"
#include "settings.h"

/*
 * Threading: the GATT callbacks, the status timer and every ble_app_on_*() run on the NimBLE
 * host task. The app records and the QR secret are shared with the web server (token check,
 * list, removal) and the LVGL / behaviour task (QR payload) under s_lock.
 */

static const char *TAG = "ble_app";

#define PROTO_VER       "1.0"
#define FMT_VER         1           /* first byte of STATUS / NOTIFY / AUTH */
#define PROOF_MS        60000       /* bonded during a QR window: proof due within this */
#define MAX_TRIES       3           /* wrong proofs before the secret is destroyed */
#define DEDUP_N         8           /* NOTIFY seq remembered per connection */
#define NVS_NS          "f1d0"
#define NVS_KEY         "apps"

/* ATT application errors */
#define ERR_UNSUPPORTED 0x80
#define ERR_PARAMS      0x81
#define ERR_BUSY        0x82
#define ERR_NOT_APP     0x83

enum { CHR_INFO, CHR_STATUS, CHR_CMD, CHR_NOTIFY, CHR_AUTH };

typedef struct {
    uint8_t addr_type;              /* identity address of the phone, NimBLE order (LSB first) */
    uint8_t addr[6];
    uint8_t token[16];
    char label[16];
    uint32_t created;
} rec_t;

/* shared, under s_lock */
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static rec_t s_recs[BLE_APP_MAX];
static int s_nrec;
static uint8_t s_secret[16];
static bool s_secret_on;
static uint8_t s_tries;

/* host task */
static uint16_t s_conn = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_h_status;
static bool s_sub;
static uint8_t s_last[20];
static bool s_last_valid;
static uint16_t s_status_seq;
static uint8_t s_nonce[16];
static bool s_nonce_on;
static uint16_t s_seen[DEDUP_N];
static int s_seen_n, s_seen_next;
static ble_addr_t s_proof_addr;
static int64_t s_proof_deadline_us;     /* 0 = none */

/* f1d0XXXX-6a1b-4c3e-9d2f-5e8b7c6a4d30 */
#define F1D0_UUID(lo) BLE_UUID128_INIT(0x30, 0x4d, 0x6a, 0x7c, 0x8b, 0x5e, 0x2f, 0x9d, 0x3e, 0x4c, 0x1b, 0x6a, lo, 0x00, 0xd0, 0xf1)
static const ble_uuid128_t SVC = F1D0_UUID(0x10);
static const ble_uuid128_t U_INFO = F1D0_UUID(0x11);
static const ble_uuid128_t U_STATUS = F1D0_UUID(0x12);
static const ble_uuid128_t U_CMD = F1D0_UUID(0x13);
static const ble_uuid128_t U_NOTIFY = F1D0_UUID(0x14);
static const ble_uuid128_t U_AUTH = F1D0_UUID(0x15);

/* protocol id -> enum (index = id); never reorder, append only */
static const face_mood_t MOOD_IDS[] = {
    FACE_MOOD_IDLE, FACE_MOOD_HAPPY, FACE_MOOD_SURPRISED, FACE_MOOD_SLEEPY, FACE_MOOD_ANGRY,
    FACE_MOOD_SAD,  FACE_MOOD_WINK,  FACE_MOOD_SUSPICIOUS, FACE_MOOD_LOVE,
};
static const face_scene_t SCENE_IDS[] = {
    FACE_SCENE_NONE,     FACE_SCENE_YAWN,   FACE_SCENE_STRETCH, FACE_SCENE_LOOK_AROUND, FACE_SCENE_FLY,
    FACE_SCENE_DOZE,     FACE_SCENE_DIZZY,  FACE_SCENE_SNEEZE,  FACE_SCENE_ROLL,        FACE_SCENE_READ,
    FACE_SCENE_FART,     FACE_SCENE_CONFETTI, FACE_SCENE_HICCUP, FACE_SCENE_SHIVER,     FACE_SCENE_DRINK,
    FACE_SCENE_CUCKOO,   FACE_SCENE_BUBBLE, FACE_SCENE_PEEK,    FACE_SCENE_NOTIFY_MAIL, FACE_SCENE_NOTIFY_MESSAGE,
    FACE_SCENE_NOTIFY_CALL, FACE_SCENE_BALL,
};
#define N_MOODS         (sizeof(MOOD_IDS) / sizeof(MOOD_IDS[0]))
#define N_SCENES        (sizeof(SCENE_IDS) / sizeof(SCENE_IDS[0]))
#define LAST_PLAYABLE   17          /* peek: notifications and the ball are not commands */

static uint8_t mood_id(face_mood_t m)
{
    for (size_t i = 0; i < N_MOODS; i++) {
        if (MOOD_IDS[i] == m) {
            return (uint8_t)i;
        }
    }
    return 0;
}

static uint8_t scene_id(face_scene_t s)
{
    for (size_t i = 0; i < N_SCENES; i++) {
        if (SCENE_IDS[i] == s) {
            return (uint8_t)i;
        }
    }
    return 0;
}

/* ---- records ---- */

static void save_records(void)
{
    rec_t copy[BLE_APP_MAX];
    portENTER_CRITICAL(&s_lock);
    const int n = s_nrec;
    memcpy(copy, s_recs, sizeof(copy));
    portEXIT_CRITICAL(&s_lock);
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGE(TAG, "nvs open failed");
        return;
    }
    esp_err_t err = n ? nvs_set_blob(h, NVS_KEY, copy, n * sizeof(rec_t)) : nvs_erase_key(h, NVS_KEY);
    if (err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    memset(copy, 0, sizeof(copy));
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "save failed: %s", esp_err_to_name(err));
    }
}

void ble_app_init(void)
{
    nvs_handle_t h;
    rec_t recs[BLE_APP_MAX];
    size_t len = sizeof(recs);
    int n = 0;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_blob(h, NVS_KEY, recs, &len) == ESP_OK && len % sizeof(rec_t) == 0) {
            n = (int)(len / sizeof(rec_t));
        }
        nvs_close(h);
    }
    portENTER_CRITICAL(&s_lock);
    memcpy(s_recs, recs, n * sizeof(rec_t));
    s_nrec = n;
    portEXIT_CRITICAL(&s_lock);
    memset(recs, 0, sizeof(recs));
    ESP_LOGI(TAG, "app records: %d", n);
}

/* under s_lock */
static int rec_find_locked(uint8_t type, const uint8_t val[6])
{
    for (int i = 0; i < s_nrec; i++) {
        /* *_ID types (2/3) are controller-resolved identities: compare on bit 0 */
        if ((s_recs[i].addr_type & 1) == (type & 1) && memcmp(s_recs[i].addr, val, 6) == 0) {
            return i;
        }
    }
    return -1;
}

bool ble_app_known(uint8_t type, const uint8_t val[6])
{
    portENTER_CRITICAL(&s_lock);
    const bool k = rec_find_locked(type, val) >= 0;
    portEXIT_CRITICAL(&s_lock);
    return k;
}

int ble_app_count(void)
{
    portENTER_CRITICAL(&s_lock);
    const int n = s_nrec;
    portEXIT_CRITICAL(&s_lock);
    return n;
}

int ble_app_list(ble_app_info_t *out, int max)
{
    portENTER_CRITICAL(&s_lock);
    int n = 0;
    for (; n < s_nrec && n < max; n++) {
        memcpy(out[n].label, s_recs[n].label, sizeof(out[n].label));
        out[n].created = s_recs[n].created;
    }
    portEXIT_CRITICAL(&s_lock);
    return n;
}

esp_err_t ble_app_remove(int index)
{
    uint8_t type, addr[6];
    portENTER_CRITICAL(&s_lock);
    if (index < 0 || index >= s_nrec) {
        portEXIT_CRITICAL(&s_lock);
        return ESP_ERR_NOT_FOUND;
    }
    type = s_recs[index].addr_type;
    memcpy(addr, s_recs[index].addr, 6);
    memmove(&s_recs[index], &s_recs[index + 1], (s_nrec - index - 1) * sizeof(rec_t));
    s_nrec--;
    memset(&s_recs[s_nrec], 0, sizeof(rec_t));
    portEXIT_CRITICAL(&s_lock);
    save_records();
    ESP_LOGI(TAG, "app %d removed", index);
    return ble_presence_forget_peer(type, addr);
}

void ble_app_forget(uint8_t type, const uint8_t val[6])
{
    portENTER_CRITICAL(&s_lock);
    const int i = rec_find_locked(type, val);
    if (i >= 0) {
        memmove(&s_recs[i], &s_recs[i + 1], (s_nrec - i - 1) * sizeof(rec_t));
        s_nrec--;
        memset(&s_recs[s_nrec], 0, sizeof(rec_t));
    }
    portEXIT_CRITICAL(&s_lock);
    if (i >= 0) {
        save_records();
        ESP_LOGI(TAG, "app record dropped with its bond");
    }
}

void ble_app_clear(void)
{
    portENTER_CRITICAL(&s_lock);
    memset(s_recs, 0, sizeof(s_recs));
    s_nrec = 0;
    portEXIT_CRITICAL(&s_lock);
    save_records();
}

static int hexval(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

bool ble_app_token_ok(const char *hex)
{
    uint8_t tok[16];
    if (strlen(hex) != 32) {
        return false;
    }
    for (int i = 0; i < 16; i++) {
        const int a = hexval(hex[2 * i]), b = hexval(hex[2 * i + 1]);
        if (a < 0 || b < 0) {
            return false;
        }
        tok[i] = (uint8_t)(a << 4 | b);
    }
    bool ok = false;
    portENTER_CRITICAL(&s_lock);
    for (int r = 0; r < s_nrec; r++) {
        uint8_t diff = 0;
        for (int i = 0; i < 16; i++) {
            diff |= tok[i] ^ s_recs[r].token[i];
        }
        ok |= diff == 0;
    }
    portEXIT_CRITICAL(&s_lock);
    return ok;
}

/* ---- pairing secret ---- */

esp_err_t ble_app_pair_open(void)
{
    if (!ble_presence_ready()) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t k[16];
    esp_fill_random(k, sizeof(k));
    portENTER_CRITICAL(&s_lock);
    memcpy(s_secret, k, sizeof(k));
    s_secret_on = true;
    s_tries = 0;
    portEXIT_CRITICAL(&s_lock);
    memset(k, 0, sizeof(k));
    ESP_LOGI(TAG, "pairing QR: new secret, window %d s", BLE_APP_WINDOW_S);
    return ble_presence_start_pairing(BLE_APP_WINDOW_S);
}

bool ble_app_secret_active(void)
{
    portENTER_CRITICAL(&s_lock);
    const bool on = s_secret_on;
    portEXIT_CRITICAL(&s_lock);
    return on;
}

static void secret_clear(void)
{
    portENTER_CRITICAL(&s_lock);
    memset(s_secret, 0, sizeof(s_secret));
    s_secret_on = false;
    s_tries = 0;
    portEXIT_CRITICAL(&s_lock);
}

void ble_app_window_closed(void)
{
    secret_clear();
    s_nonce_on = false;
}

static void b64url(const uint8_t *in, size_t len, char *out)
{
    static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    uint32_t acc = 0;
    int bits = 0;
    for (size_t i = 0; i < len; i++) {
        acc = acc << 8 | in[i];
        bits += 8;
        while (bits >= 6) {
            bits -= 6;
            *out++ = A[(acc >> bits) & 0x3F];
        }
    }
    if (bits) {
        *out++ = A[(acc << (6 - bits)) & 0x3F];
    }
    *out = '\0';
}

bool ble_app_qr(char *out, size_t size)
{
    uint8_t k[16], a[6];
    portENTER_CRITICAL(&s_lock);
    const bool on = s_secret_on;
    memcpy(k, s_secret, sizeof(k));
    portEXIT_CRITICAL(&s_lock);
    if (!on || !ble_presence_own_addr(a)) {
        memset(k, 0, sizeof(k));
        return false;
    }
    char ks[24];
    b64url(k, sizeof(k), ks);
    memset(k, 0, sizeof(k));
    net_status_t net;
    net_get(&net);
    /* address MSB first, as Android prints it (without the colons) */
    snprintf(out, size, "f1d0://p?v=1&i=%08lx&a=%02x%02x%02x%02x%02x%02x&h=%s&k=%s",
             (unsigned long)friends_own_id(), a[5], a[4], a[3], a[2], a[1], a[0], net.host, ks);
    memset(ks, 0, sizeof(ks));
    return true;
}

/* mac = HMAC-SHA256(k, "f1d0-pair" | nonce | pet id as 8 lowercase hex chars)[0..15] */
static bool proof_ok(const uint8_t mac[16])
{
    uint8_t k[16];
    portENTER_CRITICAL(&s_lock);
    memcpy(k, s_secret, sizeof(k));
    portEXIT_CRITICAL(&s_lock);
    uint8_t msg[9 + 16 + 8], out[32];
    memcpy(msg, "f1d0-pair", 9);
    memcpy(msg + 9, s_nonce, 16);
    char id[9];
    snprintf(id, sizeof(id), "%08lx", (unsigned long)friends_own_id());
    memcpy(msg + 25, id, 8);

    psa_key_attributes_t at = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&at, PSA_KEY_TYPE_HMAC);
    psa_set_key_bits(&at, 128);
    psa_set_key_usage_flags(&at, PSA_KEY_USAGE_SIGN_MESSAGE);
    psa_set_key_algorithm(&at, PSA_ALG_HMAC(PSA_ALG_SHA_256));
    psa_key_id_t key;
    size_t olen = 0;
    psa_status_t st = psa_import_key(&at, k, sizeof(k), &key);
    memset(k, 0, sizeof(k));
    if (st == PSA_SUCCESS) {
        st = psa_mac_compute(key, PSA_ALG_HMAC(PSA_ALG_SHA_256), msg, sizeof(msg), out, sizeof(out), &olen);
        psa_destroy_key(key);
    }
    if (st != PSA_SUCCESS || olen != 32) {
        ESP_LOGE(TAG, "HMAC failed: %d", (int)st);
        return false;
    }
    uint8_t diff = 0;
    for (int i = 0; i < 16; i++) {
        diff |= out[i] ^ mac[i];
    }
    memset(out, 0, sizeof(out));
    return diff == 0;
}

/* ---- payloads ---- */

static int append(struct os_mbuf *om, const void *data, size_t len)
{
    return os_mbuf_append(om, data, len) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

static void json_esc(char *out, size_t size, const char *in)
{
    size_t n = 0;
    out[n++] = '"';
    for (; *in && n + 3 < size; in++) {
        if (*in == '"' || *in == '\\') {
            out[n++] = '\\';
        }
        if ((unsigned char)*in >= 0x20) {
            out[n++] = *in;
        }
    }
    out[n++] = '"';
    out[n] = '\0';
}

static int info_read(struct os_mbuf *om)
{
    static settings_t cfg;      /* host task only: keeps the 4 KB host stack free */
    static net_status_t net;
    static char json[288];
    char name[52];
    settings_get(&cfg);
    memset(cfg.pass, 0, sizeof(cfg.pass));
    net_get(&net);
    json_esc(name, sizeof(name), cfg.name);
    const int len = snprintf(json, sizeof(json),
                             "{\"p\":\"" PROTO_VER "\",\"fw\":\"%s\",\"id\":\"%08lx\",\"name\":%s,\"animal\":\"%s\","
                             "\"color\":\"%06lx\",\"sex\":\"%s\",\"host\":\"%s\",\"ip\":\"%s\",\"net\":%d,\"apps\":%d}",
                             esp_app_get_description()->version, (unsigned long)friends_own_id(), name, cfg.animal,
                             (unsigned long)cfg.color, cfg.sex == 1 ? "m" : cfg.sex == 2 ? "f" : "", net.host, net.ip,
                             net.state, ble_app_count());
    return append(om, json, len < (int)sizeof(json) ? len : (int)sizeof(json) - 1);
}

static uint8_t clamp100(float v)
{
    return v < 0 ? 0 : v > 100 ? 100 : (uint8_t)(v + 0.5f);
}

static void status_build(uint8_t b[20])
{
    static net_status_t net;
    static friend_info_t fr[FRIENDS_MAX + NEARBY_MAX];
    app_status_t a;
    mind_state_t m;
    ble_presence_t bp;
    phone_wifi_t wp;
    app_get_status(&a);
    mind_get(&m);
    net_get(&net);
    ble_presence_get(&bp);
    phone_wifi_get(&wp);
    const int nf = friends_list(fr, FRIENDS_MAX + NEARBY_MAX);
    uint8_t near = 0;
    for (int i = 0; i < nf; i++) {
        near += fr[i].is_friend && fr[i].near;
    }
    memset(b, 0, 20);
    b[0] = FMT_VER;
    b[1] = mood_id(a.mood);
    b[2] = a.manual ? (a.manual_timed ? 1 : 2) : 0;
    b[3] = scene_id(face_scene_current());
    b[4] = clamp100(m.energy);
    b[5] = clamp100(m.affection);
    b[6] = clamp100(m.fun);
    b[7] = (a.night ? 0x01 : 0) | (m.napping ? 0x02 : 0) | (bp.near || wp.near ? 0x04 : 0) |
           (notify_call_active() ? 0x08 : 0) | (net.ap_on ? 0x10 : 0) | (ota_busy() || ota_waiting_confirm() ? 0x20 : 0) |
           (net.state == NET_CONNECTED ? 0x40 : 0) | (a.panel ? 0x80 : 0);
    b[8] = (uint8_t)m.stage;
    b[9] = near;
    b[10] = (uint8_t)(net.state == NET_CONNECTED ? net.rssi : 0);
    ip4_addr_t ip = {0};
    if (net.ip[0] && ip4addr_aton(net.ip, &ip)) {
        memcpy(&b[12], &ip.addr, 4);            /* already in network order */
    }
    const uint16_t ds = mind_diary_seq();
    b[16] = (uint8_t)ds;
    b[17] = (uint8_t)(ds >> 8);
    b[18] = (uint8_t)s_status_seq;
    b[19] = (uint8_t)(s_status_seq >> 8);
}

static void status_check(bool force)
{
    if (s_conn == BLE_HS_CONN_HANDLE_NONE || !s_sub) {
        return;
    }
    uint8_t b[20];
    status_build(b);
    /* the Wi-Fi RSSI wobbles all the time: it alone triggers a notification only past 5 dB */
    const int drssi = (int8_t)b[10] - (int8_t)s_last[10];
    const bool rssi_moved = drssi >= 5 || drssi <= -5;
    if (!force && s_last_valid && memcmp(b, s_last, 10) == 0 && memcmp(b + 11, s_last + 11, 7) == 0 && !rssi_moved) {
        return;
    }
    s_status_seq++;
    b[18] = (uint8_t)s_status_seq;
    b[19] = (uint8_t)(s_status_seq >> 8);
    struct os_mbuf *om = ble_hs_mbuf_from_flat(b, sizeof(b));
    if (om && ble_gatts_notify_custom(s_conn, s_h_status, om) == 0) {
        memcpy(s_last, b, sizeof(s_last));
        s_last_valid = true;
    }
}



static int cmd_write(const uint8_t *b, uint16_t len)
{
    if (len < 1) {
        return ERR_PARAMS;
    }
    if (ota_busy() || ota_waiting_confirm()) {
        return ERR_BUSY;
    }
    switch (b[0]) {
    case 0x01:      /* MOOD: id (0xFF = auto), mode (1 timed, 2 until auto), seconds u16 */
        if (len >= 2 && b[1] == 0xFF) {
            app_set_manual_mood(FACE_MOOD_COUNT, 0);
            return 0;
        }
        if (len < 5 || b[1] >= N_MOODS || (b[2] != 1 && b[2] != 2)) {
            return ERR_PARAMS;
        }
        {
            const uint32_t secs = b[3] | b[4] << 8;
            if (b[2] == 1 && (secs == 0 || secs > 3600)) {
                return ERR_PARAMS;
            }
            app_set_manual_mood(MOOD_IDS[b[1]], b[2] == 1 ? secs * 1000 : 0);
        }
        return 0;
    case 0x02: {    /* POKE: 1 pet, 2 play, 3 surprise, 4 stats card, 5 QR codes */
        static const button_event_t POKES[] = {BUTTON_NONE, BUTTON_SHORT, BUTTON_DOUBLE, BUTTON_TRIPLE,
                                               BUTTON_HOLD_STATS, BUTTON_HOLD_QR};
        if (len < 2 || b[1] == 0 || b[1] >= sizeof(POKES) / sizeof(POKES[0])) {
            return ERR_PARAMS;
        }
        app_poke(POKES[b[1]]);
        return 0;
    }
    case 0x03:      /* SCENE */
        if (len < 2 || b[1] == 0 || b[1] > LAST_PLAYABLE) {
            return ERR_PARAMS;
        }
        app_play_scene(SCENE_IDS[b[1]]);
        return 0;
    case 0x04:      /* INFO screen for N seconds */
        if (len < 2 || b[1] == 0 || b[1] > 60) {
            return ERR_PARAMS;
        }
        app_show_info(b[1] * 1000u);
        return 0;
    case 0x05:      /* FIND */
        app_find();
        return 0;
    default:
        return ERR_UNSUPPORTED;
    }
}

static int notify_write(const uint8_t *b, uint16_t len)
{
    /* ver, type, seq u16, from_len, from, app_len, app */
    if (len < 1 || b[0] != FMT_VER) {
        return ERR_UNSUPPORTED;
    }
    if (len < 6 || b[1] < NOTIFY_MAIL || b[1] > NOTIFY_CALL_END) {
        return ERR_PARAMS;
    }
    const uint16_t seq = b[2] | b[3] << 8;
    const uint8_t flen = b[4];
    if (flen > NOTIFY_FROM_LEN - 1 || 5 + flen + 1 > len) {
        return ERR_PARAMS;
    }
    const uint8_t alen = b[5 + flen];
    if (alen > NOTIFY_APP_LEN - 1 || 6 + flen + alen > len) {
        return ERR_PARAMS;
    }
    for (int i = 0; i < s_seen_n; i++) {
        if (s_seen[i] == seq) {
            return 0;                   /* duplicate after a retry / reconnection */
        }
    }
    s_seen[s_seen_next] = seq;
    s_seen_next = (s_seen_next + 1) % DEDUP_N;
    if (s_seen_n < DEDUP_N) {
        s_seen_n++;
    }
    char from[NOTIFY_FROM_LEN], app[NOTIFY_APP_LEN];
    memcpy(from, b + 5, flen);
    from[flen] = '\0';
    memcpy(app, b + 6 + flen, alen);
    app[alen] = '\0';
    notify_post((notify_type_t)b[1], from, app);
    return 0;
}

static void params_slow(uint16_t conn)
{
    /* a connected app needs no speed: 0.5-1 s interval, 6 s supervision timeout */
    const struct ble_gap_upd_params p = {
        .itvl_min = 400,
        .itvl_max = 800,
        .latency = 0,
        .supervision_timeout = 600,
    };
    const int rc = ble_gap_update_params(conn, &p);
    if (rc != 0) {
        ESP_LOGW(TAG, "connection parameters: %d", rc);
    }
}

static int auth_write(uint16_t conn, const struct ble_gap_conn_desc *d, const uint8_t *b, uint16_t len)
{
    /* ver, mac[16], optional label_len + label */
    if (len < 1 || b[0] != FMT_VER) {
        return ERR_UNSUPPORTED;
    }
    if (len < 17) {
        return ERR_PARAMS;
    }
    if (ble_app_known(d->peer_id_addr.type, d->peer_id_addr.val)) {
        return 0;                       /* already an app */
    }
    if (!ble_app_secret_active() || !s_nonce_on || !d->sec_state.bonded) {
        return ERR_NOT_APP;
    }
    if (!proof_ok(b + 1)) {
        portENTER_CRITICAL(&s_lock);
        const uint8_t tries = ++s_tries;
        portEXIT_CRITICAL(&s_lock);
        ESP_LOGW(TAG, "wrong pairing proof (%u of %d)", tries, MAX_TRIES);
        if (tries >= MAX_TRIES) {
            ble_presence_window_close("too many wrong proofs");     /* destroys the secret */
            ble_presence_drop_peer(d->peer_id_addr.type, d->peer_id_addr.val);
        }
        return ERR_NOT_APP;
    }
    rec_t r = {.addr_type = d->peer_id_addr.type, .created = 0};
    memcpy(r.addr, d->peer_id_addr.val, 6);
    esp_fill_random(r.token, sizeof(r.token));
    if (len > 18) {
        const uint8_t l = b[17];
        size_t n = 0;
        for (uint8_t i = 0; i < l && 18 + i < len && n + 1 < sizeof(r.label); i++) {
            const char c = (char)b[18 + i];
            if (c >= 0x20 && c < 0x7F) {
                r.label[n++] = c;
            }
        }
    }
    const time_t now = time(NULL);
    r.created = now > 1700000000 ? (uint32_t)now : 0;
    char line[48];
    snprintf(line, sizeof(line), "Collegata l'app%s%s", r.label[0] ? ": " : "", r.label);
    portENTER_CRITICAL(&s_lock);
    if (s_nrec == BLE_APP_MAX) {
        memmove(&s_recs[0], &s_recs[1], (BLE_APP_MAX - 1) * sizeof(rec_t));     /* full: drop the oldest */
        s_nrec--;
    }
    s_recs[s_nrec++] = r;
    portEXIT_CRITICAL(&s_lock);
    memset(&r, 0, sizeof(r));
    save_records();
    s_nonce_on = false;
    s_proof_deadline_us = 0;
    ESP_LOGI(TAG, "app paired");
    ble_presence_window_close("app paired");
    params_slow(conn);
    /* a little celebration: hearts and a rainbow, and a line in the diary */
    app_poke(BUTTON_SHORT);
    mind_diary_note(line);
    return 0;
}

static int auth_read(const struct ble_gap_conn_desc *d, struct os_mbuf *om)
{
    uint8_t out[18] = {FMT_VER, 0};
    int idx;
    portENTER_CRITICAL(&s_lock);
    idx = d->sec_state.authenticated ? rec_find_locked(d->peer_id_addr.type, d->peer_id_addr.val) : -1;
    if (idx >= 0) {
        memcpy(out + 2, s_recs[idx].token, 16);
    }
    portEXIT_CRITICAL(&s_lock);
    if (idx >= 0) {
        out[1] = 2;                     /* paired: the HTTP token */
        const int rc = append(om, out, 18);
        memset(out, 0, sizeof(out));
        return rc;
    }
    if (ble_app_secret_active() && d->sec_state.bonded && d->sec_state.authenticated) {
        if (!s_nonce_on) {
            esp_fill_random(s_nonce, sizeof(s_nonce));
            s_nonce_on = true;
        }
        out[1] = 1;                     /* proof needed: nonce */
        memcpy(out + 2, s_nonce, 16);
        return append(om, out, 18);
    }
    return append(om, out, 2);          /* 0: show the QR code again */
}

static int app_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)attr;
    const int which = (int)(intptr_t)arg;
    struct ble_gap_conn_desc d;
    if (ble_gap_conn_find(conn, &d) != 0) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    const bool write = ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR;
    if (which == CHR_INFO) {
        return info_read(ctxt->om);
    }
    if (which == CHR_STATUS) {
        uint8_t b[20];
        status_build(b);
        return append(ctxt->om, b, sizeof(b));
    }
    if (which == CHR_AUTH && !write) {
        return auth_read(&d, ctxt->om);
    }
    uint8_t buf[48];
    const uint16_t len = OS_MBUF_PKTLEN(ctxt->om);
    if (len > sizeof(buf)) {
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    uint16_t got = 0;
    if (ble_hs_mbuf_to_flat(ctxt->om, buf, sizeof(buf), &got) != 0) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    if (which == CHR_AUTH) {
        return auth_write(conn, &d, buf, got);
    }
    if (!d.sec_state.authenticated || !ble_app_known(d.peer_id_addr.type, d.peer_id_addr.val)) {
        return ERR_NOT_APP;
    }
    return which == CHR_CMD ? cmd_write(buf, got) : notify_write(buf, got);
}

#define RD (BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC | BLE_GATT_CHR_F_READ_AUTHEN)
#define WR (BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC | BLE_GATT_CHR_F_WRITE_AUTHEN)

static const struct ble_gatt_svc_def s_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &SVC.u,
        .characteristics = (struct ble_gatt_chr_def[]) {
            {.uuid = &U_INFO.u, .access_cb = app_access, .arg = (void *)CHR_INFO, .flags = RD},
            {.uuid = &U_STATUS.u, .access_cb = app_access, .arg = (void *)CHR_STATUS, .flags = RD | BLE_GATT_CHR_F_NOTIFY,
             .val_handle = &s_h_status},
            {.uuid = &U_CMD.u, .access_cb = app_access, .arg = (void *)CHR_CMD, .flags = WR},
            {.uuid = &U_NOTIFY.u, .access_cb = app_access, .arg = (void *)CHR_NOTIFY, .flags = WR},
            {.uuid = &U_AUTH.u, .access_cb = app_access, .arg = (void *)CHR_AUTH, .flags = RD | WR},
            {0},
        },
    },
    {0},
};

/* ---- host task hooks ---- */

void ble_app_tick(void)
{
    status_check(false);                    /* = notifications coalesced to 1 s */
    if (s_proof_deadline_us && esp_timer_get_time() > s_proof_deadline_us) {
        s_proof_deadline_us = 0;
        if (!ble_app_known(s_proof_addr.type, s_proof_addr.val)) {
            ESP_LOGW(TAG, "bonded but no pairing proof: bond dropped");
            ble_presence_drop_peer(s_proof_addr.type, s_proof_addr.val);
        }
    }
}

int ble_app_register(void)
{
    int rc = ble_gatts_count_cfg(s_svcs);
    if (rc == 0) {
        rc = ble_gatts_add_svcs(s_svcs);
    }
    return rc;
}

void ble_app_on_connect(uint16_t conn)
{
    s_conn = conn;
    s_sub = false;
    s_last_valid = false;
    s_nonce_on = false;
    s_seen_n = s_seen_next = 0;
}

void ble_app_on_disconnect(uint16_t conn)
{
    if (conn != s_conn) {
        return;
    }
    s_conn = BLE_HS_CONN_HANDLE_NONE;
    s_sub = false;
    s_nonce_on = false;
}

void ble_app_on_encrypted(uint16_t conn)
{
    struct ble_gap_conn_desc d;
    if (ble_gap_conn_find(conn, &d) != 0) {
        return;
    }
    const bool app = ble_app_known(d.peer_id_addr.type, d.peer_id_addr.val);
    if (app && d.sec_state.authenticated) {
        params_slow(conn);
    } else if (!app && d.sec_state.bonded && ble_app_secret_active()) {
        s_proof_addr = d.peer_id_addr;
        s_proof_deadline_us = esp_timer_get_time() + PROOF_MS * 1000LL;
    }
}

void ble_app_on_subscribe(uint16_t conn, uint16_t attr, bool notify)
{
    if (attr != s_h_status || conn != s_conn) {
        return;
    }
    s_sub = notify;
    if (notify) {
        status_check(true);
    }
}
