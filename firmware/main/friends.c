#include "friends.h"

#include <string.h>
#include <time.h>

#include "ble_presence.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "nvs.h"
#include "settings.h"

static const char *TAG = "friends";

/*
 * Beacon (legacy advertising, non-connectable, max 31 bytes):
 *   manufacturer data: company 0xFFFF (testing), "F1", version, pet id (LE), seq, scene
 *   complete local name: the pet name, up to 15 characters
 * A receiver reacts when the seq of a near friend changes and the scene is set; the
 * scene is cleared a few seconds later, so a late listener does not copy old news.
 */
#define BEACON_VER          1
#define NEAR_RSSI           (-80)       /* dBm: about the same room */
#define FAR_RSSI            (-88)       /* hysteresis: once near, far only below this */
#define LEAVE_MS            180000      /* friend not heard for this long: gone */
#define NEARBY_KEEP_MS      600000      /* strangers listed for 10 min after the last beacon */
#define ANNOUNCE_MS         5000        /* scene kept in the beacon this long */
#define RSSI_EMA_SHIFT      2
#define EVQ_LEN             4
#define NVS_NS              "f1d0"

typedef struct {
    uint32_t id;
    char name[FRIEND_NAME_LEN];
    int64_t met;                /* epoch s of the first meeting, 0 = not met yet */
} saved_t;

typedef struct {
    uint32_t id;
    char name[FRIEND_NAME_LEN];
    int16_t rssi_q4;            /* x16 */
    int64_t last_us;            /* 0 = free slot */
    uint8_t seq;
    bool seq_known;
} nearby_t;

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static uint32_t s_own_id;
static uint8_t s_seq;
static face_scene_t s_scene;            /* announced scene, NONE = nothing */
static int64_t s_scene_until_us;
static saved_t s_friends[FRIENDS_MAX];
static int s_nfriends;
static bool s_near[FRIENDS_MAX];        /* runtime, main loop */
static int64_t s_left_us[FRIENDS_MAX];  /* 0 = never seen leaving */
static bool s_any_near;
static bool s_save;
static nearby_t s_nearby[NEARBY_MAX];
static friend_ev_t s_evq[EVQ_LEN];
static int s_evq_head, s_evq_n;

/* with s_lock held */
static int friend_index(uint32_t id)
{
    for (int i = 0; i < s_nfriends; i++) {
        if (s_friends[i].id == id) {
            return i;
        }
    }
    return -1;
}

static nearby_t *nearby_find(uint32_t id)
{
    for (int i = 0; i < NEARBY_MAX; i++) {
        if (s_nearby[i].last_us && s_nearby[i].id == id) {
            return &s_nearby[i];
        }
    }
    return NULL;
}

static void push_event(const friend_ev_t *ev)
{
    if (s_evq_n == EVQ_LEN) {               /* full: drop the oldest */
        s_evq_head = (s_evq_head + 1) % EVQ_LEN;
        s_evq_n--;
    }
    s_evq[(s_evq_head + s_evq_n) % EVQ_LEN] = *ev;
    s_evq_n++;
}

static void save(void)
{
    saved_t copy[FRIENDS_MAX];
    int n;
    portENTER_CRITICAL(&s_lock);
    n = s_nfriends;
    memcpy(copy, s_friends, sizeof(copy));
    s_save = false;
    portEXIT_CRITICAL(&s_lock);
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    esp_err_t err = n ? nvs_set_blob(h, "friends", copy, n * sizeof(saved_t)) : nvs_erase_key(h, "friends");
    if (err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND) {
        nvs_commit(h);
    }
    nvs_close(h);
}

void friends_init(void)
{
    nvs_handle_t h;
    uint32_t id = 0;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        if (nvs_get_u32(h, "pet_id", &id) != ESP_OK || id == 0) {
            do {
                id = esp_random();
            } while (id == 0);
            nvs_set_u32(h, "pet_id", id);   /* drawn once, like the personality */
            nvs_commit(h);
        }
        size_t len = sizeof(s_friends);
        if (nvs_get_blob(h, "friends", s_friends, &len) == ESP_OK && len % sizeof(saved_t) == 0) {
            s_nfriends = (int)(len / sizeof(saved_t));
        }
        nvs_close(h);
    }
    if (!id) {
        id = esp_random() | 1;              /* no NVS: still unique enough for this boot */
    }
    s_own_id = id;
    s_seq = (uint8_t)esp_random();
    ESP_LOGI(TAG, "pet id %08lx, %d friend(s)", (unsigned long)id, s_nfriends);
}

uint32_t friends_own_id(void)
{
    return s_own_id;
}

uint8_t friends_beacon(uint8_t *out, uint8_t size)
{
    settings_t cfg;
    settings_get(&cfg);
    portENTER_CRITICAL(&s_lock);
    const uint32_t id = s_own_id;
    const uint8_t seq = s_seq;
    const uint8_t scene = (uint8_t)s_scene;
    portEXIT_CRITICAL(&s_lock);
    uint8_t n = 0;
    if (size < 13) {
        return 0;
    }
    const uint8_t mfg[] = {12, 0xFF, 0xFF, 0xFF, 'F', '1', BEACON_VER,
                           (uint8_t)id, (uint8_t)(id >> 8), (uint8_t)(id >> 16), (uint8_t)(id >> 24), seq, scene};
    memcpy(out, mfg, sizeof(mfg));
    n = sizeof(mfg);
    size_t len = strlen(cfg.name);
    if (len > FRIEND_NAME_LEN - 1) {
        len = FRIEND_NAME_LEN - 1;
    }
    if (len && n + 2 + len <= size) {
        out[n++] = (uint8_t)(len + 1);
        out[n++] = 0x09;                    /* complete local name */
        memcpy(out + n, cfg.name, len);
        n += len;
    }
    return n;
}

void friends_on_adv(const uint8_t *data, uint8_t len, int8_t rssi)
{
    const uint8_t *mfg = NULL, *name = NULL;
    uint8_t name_len = 0;
    for (uint8_t i = 0; i + 1 < len;) {
        const uint8_t l = data[i];
        if (l == 0 || i + 1 + l > len) {
            break;
        }
        const uint8_t type = data[i + 1];
        if (type == 0xFF && l == 12 && data[i + 2] == 0xFF && data[i + 3] == 0xFF && data[i + 4] == 'F' &&
            data[i + 5] == '1' && data[i + 6] == BEACON_VER) {
            mfg = data + i + 7;             /* id[4], seq, scene */
        } else if (type == 0x09 || type == 0x08) {
            name = data + i + 2;
            name_len = l - 1;
        }
        i += 1 + l;
    }
    if (!mfg || rssi == 127) {
        return;
    }
    const uint32_t id = mfg[0] | mfg[1] << 8 | mfg[2] << 16 | (uint32_t)mfg[3] << 24;
    const uint8_t seq = mfg[4];
    const face_scene_t scene = (face_scene_t)mfg[5];
    if (id == s_own_id || id == 0) {
        return;
    }
    const int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&s_lock);
    nearby_t *e = nearby_find(id);
    if (!e) {                               /* new: a free slot, or the one heard least lately */
        e = &s_nearby[0];
        for (int i = 0; i < NEARBY_MAX; i++) {
            if (!s_nearby[i].last_us) {
                e = &s_nearby[i];
                break;
            }
            if (s_nearby[i].last_us < e->last_us) {
                e = &s_nearby[i];
            }
        }
        memset(e, 0, sizeof(*e));
        e->id = id;
        e->rssi_q4 = (int16_t)(rssi * 16);
    } else {
        e->rssi_q4 += (int16_t)((rssi * 16 - e->rssi_q4) >> RSSI_EMA_SHIFT);
    }
    if (name && name_len) {
        const uint8_t l = name_len < FRIEND_NAME_LEN - 1 ? name_len : FRIEND_NAME_LEN - 1;
        memcpy(e->name, name, l);
        e->name[l] = '\0';
    }
    /* news from a friend in the room: copy it (only seq changes seen live count) */
    const int fi = friend_index(id);
    if (e->seq_known && seq != e->seq && scene > FACE_SCENE_NONE && scene < FACE_SCENE_COUNT && fi >= 0 &&
        e->rssi_q4 / 16 >= NEAR_RSSI && now - e->last_us < LEAVE_MS * 1000LL) {
        friend_ev_t ev = {.kind = FRIEND_EV_SCENE, .scene = scene};
        strlcpy(ev.name, s_friends[fi].name, sizeof(ev.name));
        push_event(&ev);
    }
    e->seq = seq;
    e->seq_known = true;
    e->last_us = now;
    portEXIT_CRITICAL(&s_lock);
}

void friends_tick(void)
{
    static int64_t last;
    const int64_t now = esp_timer_get_time();
    if (now - last < 1000000) {
        return;
    }
    last = now;
    bool beacon = false;
    portENTER_CRITICAL(&s_lock);
    if (s_scene != FACE_SCENE_NONE && now > s_scene_until_us) {
        s_scene = FACE_SCENE_NONE;          /* old news */
        beacon = true;
    }
    bool any = false;
    for (int i = 0; i < s_nfriends; i++) {
        saved_t *f = &s_friends[i];
        const nearby_t *e = nearby_find(f->id);
        const bool heard = e && now - e->last_us < LEAVE_MS * 1000LL;
        const int rssi = e ? e->rssi_q4 / 16 : -127;
        const bool near = heard && rssi >= (s_near[i] ? FAR_RSSI : NEAR_RSSI);
        if (e && e->name[0] && strcmp(e->name, f->name) != 0) {
            strlcpy(f->name, e->name, sizeof(f->name));     /* renamed */
            s_save = true;
        }
        if (near && !s_near[i]) {
            friend_ev_t ev = {.kind = FRIEND_EV_ARRIVED, .first = f->met == 0,
                              .away_s = s_left_us[i] ? (int32_t)((now - s_left_us[i]) / 1000000) : -1};
            strlcpy(ev.name, f->name, sizeof(ev.name));
            push_event(&ev);
            if (!f->met) {
                const time_t t = time(NULL);
                f->met = t > 1700000000 ? t : 1;
                s_save = true;
            }
        } else if (!near && s_near[i]) {
            s_left_us[i] = now;
        }
        s_near[i] = near;
        any |= near;
    }
    s_any_near = any;
    const bool save_now = s_save;
    portEXIT_CRITICAL(&s_lock);
    if (save_now) {
        save();
    }
    if (beacon) {
        ble_presence_beacon_update(false);
    }
}

bool friends_take_event(friend_ev_t *out)
{
    bool got = false;
    portENTER_CRITICAL(&s_lock);
    if (s_evq_n) {
        *out = s_evq[s_evq_head];
        s_evq_head = (s_evq_head + 1) % EVQ_LEN;
        s_evq_n--;
        got = true;
    }
    portEXIT_CRITICAL(&s_lock);
    return got;
}

bool friends_any_near(void)
{
    return s_any_near;
}

void friends_announce(face_scene_t scene)
{
    switch (scene) {
    case FACE_SCENE_YAWN:
    case FACE_SCENE_STRETCH:
    case FACE_SCENE_SNEEZE:
    case FACE_SCENE_FART:
    case FACE_SCENE_CONFETTI:
    case FACE_SCENE_HICCUP:
    case FACE_SCENE_DRINK:
        break;
    default:
        return;                             /* not contagious */
    }
    portENTER_CRITICAL(&s_lock);
    s_seq++;
    s_scene = scene;
    s_scene_until_us = esp_timer_get_time() + ANNOUNCE_MS * 1000LL;
    portEXIT_CRITICAL(&s_lock);
    ble_presence_beacon_update(true);       /* faster beacons for a few seconds */
}

int friends_list(friend_info_t *out, int max)
{
    const int64_t now = esp_timer_get_time();
    int n = 0;
    portENTER_CRITICAL(&s_lock);
    for (int i = 0; i < s_nfriends && n < max; i++) {
        const nearby_t *e = nearby_find(s_friends[i].id);
        friend_info_t *o = &out[n++];
        o->id = s_friends[i].id;
        strlcpy(o->name, s_friends[i].name, sizeof(o->name));
        o->rssi = e ? (int8_t)(e->rssi_q4 / 16) : 0;
        o->seen_s = e ? (int32_t)((now - e->last_us) / 1000000) : -1;
        o->is_friend = true;
        o->near = s_near[i];
    }
    for (int i = 0; i < NEARBY_MAX && n < max; i++) {
        const nearby_t *e = &s_nearby[i];
        if (!e->last_us || friend_index(e->id) >= 0 || now - e->last_us > NEARBY_KEEP_MS * 1000LL) {
            continue;
        }
        friend_info_t *o = &out[n++];
        o->id = e->id;
        strlcpy(o->name, e->name[0] ? e->name : "F1d0", sizeof(o->name));
        o->rssi = (int8_t)(e->rssi_q4 / 16);
        o->seen_s = (int32_t)((now - e->last_us) / 1000000);
        o->is_friend = false;
        o->near = false;
    }
    portEXIT_CRITICAL(&s_lock);
    return n;
}

esp_err_t friends_add(uint32_t id)
{
    esp_err_t err = ESP_OK;
    portENTER_CRITICAL(&s_lock);
    const nearby_t *e = nearby_find(id);
    if (friend_index(id) >= 0) {
        err = ESP_OK;                       /* already a friend */
    } else if (!e) {
        err = ESP_ERR_NOT_FOUND;            /* only an F1d0 heard around can be introduced */
    } else if (s_nfriends >= FRIENDS_MAX) {
        err = ESP_ERR_NO_MEM;
    } else {
        saved_t *f = &s_friends[s_nfriends];
        memset(f, 0, sizeof(*f));
        f->id = id;
        strlcpy(f->name, e->name[0] ? e->name : "F1d0", sizeof(f->name));
        s_near[s_nfriends] = false;
        s_left_us[s_nfriends] = 0;
        s_nfriends++;
        s_save = true;
    }
    portEXIT_CRITICAL(&s_lock);
    if (err == ESP_OK) {
        save();
        ESP_LOGI(TAG, "friend added: %08lx", (unsigned long)id);
    }
    return err;
}

esp_err_t friends_remove(uint32_t id)
{
    portENTER_CRITICAL(&s_lock);
    const int i = friend_index(id);
    if (i >= 0) {
        for (int k = i; k + 1 < s_nfriends; k++) {
            s_friends[k] = s_friends[k + 1];
            s_near[k] = s_near[k + 1];
            s_left_us[k] = s_left_us[k + 1];
        }
        s_nfriends--;
        s_near[s_nfriends] = false;
        s_left_us[s_nfriends] = 0;
    }
    portEXIT_CRITICAL(&s_lock);
    if (i < 0) {
        return ESP_ERR_NOT_FOUND;
    }
    save();
    ESP_LOGI(TAG, "friend removed: %08lx", (unsigned long)id);
    return ESP_OK;
}
