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
 *
 * While a message is being sent (a few seconds), the name is replaced by a second
 * manufacturer data record (15 bytes, the main record stays as it is):
 *   len 14, 0xFF, company 0xFFFF, "F1", 'M', kind, session, target id (LE, 0 = all), pass, total
 * Its length differs from the main record (14 vs 12), so v1 firmware, which only takes a
 * 12-byte record with version 1, skips it: an old board keeps seeing the presence and the
 * scenes, it only misses the name for a moment (it keeps the last one heard).
 * A receiver takes a message once: same (kind, session, pass, total) = same message.
 */
#define BEACON_VER          1
#define MSG_AD_LEN          14          /* AD length byte of the message record */
#define MSG_TAG             'M'
#define MSG_MS              8000        /* message kept in the beacon this long (5 s lost a pass once) */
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
    uint32_t msg_key;           /* last message heard (kind, session, pass, total), 0 = none */
} nearby_t;

typedef struct {
    uint8_t kind, session, pass, total;
    uint32_t to;
} msg_t;

/* NVS "fr_side": where each friend sits; kept apart from the "friends" blob so that
 * older firmware still reads that one */
typedef struct {
    uint32_t id;
    uint8_t side;
    uint8_t pad[3];
} side_rec_t;

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static uint32_t s_own_id;
static uint8_t s_seq;
static face_scene_t s_scene;            /* announced scene, NONE = nothing */
static int64_t s_scene_until_us;
static msg_t s_msg;                     /* kind NONE = nothing */
static int64_t s_msg_until_us;
static saved_t s_friends[FRIENDS_MAX];
static uint8_t s_side[FRIENDS_MAX];     /* friend_side_t */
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
    side_rec_t sides[FRIENDS_MAX] = {0};
    int n;
    portENTER_CRITICAL(&s_lock);
    n = s_nfriends;
    memcpy(copy, s_friends, sizeof(copy));
    for (int i = 0; i < n; i++) {
        sides[i].id = s_friends[i].id;
        sides[i].side = s_side[i];
    }
    s_save = false;
    portEXIT_CRITICAL(&s_lock);
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    esp_err_t err = n ? nvs_set_blob(h, "friends", copy, n * sizeof(saved_t)) : nvs_erase_key(h, "friends");
    esp_err_t err2 = n ? nvs_set_blob(h, "fr_side", sides, n * sizeof(side_rec_t)) : nvs_erase_key(h, "fr_side");
    if (err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND || err2 == ESP_OK || err2 == ESP_ERR_NVS_NOT_FOUND) {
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
        side_rec_t sides[FRIENDS_MAX];
        len = sizeof(sides);
        if (nvs_get_blob(h, "fr_side", sides, &len) == ESP_OK) {    /* absent before v0.18: all unknown */
            for (size_t k = 0; k < len / sizeof(side_rec_t); k++) {
                const int i = friend_index(sides[k].id);
                if (i >= 0 && sides[k].side <= FRIEND_SIDE_RIGHT) {
                    s_side[i] = sides[k].side;
                }
            }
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
    const msg_t msg = s_msg;
    portEXIT_CRITICAL(&s_lock);
    uint8_t n = 0;
    if (size < 13) {
        return 0;
    }
    const uint8_t mfg[] = {12, 0xFF, 0xFF, 0xFF, 'F', '1', BEACON_VER,
                           (uint8_t)id, (uint8_t)(id >> 8), (uint8_t)(id >> 16), (uint8_t)(id >> 24), seq, scene};
    memcpy(out, mfg, sizeof(mfg));
    n = sizeof(mfg);
    if (msg.kind != FRIEND_MSG_NONE && n + 1 + MSG_AD_LEN <= size) {
        /* a message: it takes the place of the name (both do not fit) */
        const uint8_t rec[] = {MSG_AD_LEN, 0xFF, 0xFF, 0xFF, 'F', '1', MSG_TAG, msg.kind, msg.session,
                               (uint8_t)msg.to, (uint8_t)(msg.to >> 8), (uint8_t)(msg.to >> 16),
                               (uint8_t)(msg.to >> 24), msg.pass, msg.total};
        memcpy(out + n, rec, sizeof(rec));
        return n + sizeof(rec);
    }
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
    const uint8_t *mfg = NULL, *name = NULL, *msg = NULL;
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
        } else if (type == 0xFF && l == MSG_AD_LEN && data[i + 2] == 0xFF && data[i + 3] == 0xFF &&
                   data[i + 4] == 'F' && data[i + 5] == '1' && data[i + 6] == MSG_TAG) {
            msg = data + i + 7;             /* kind, session, to[4], pass, total */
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
    /* a message from a near friend, to everyone or to this pet: taken once */
    const uint32_t key = msg && msg[0] != FRIEND_MSG_NONE
                             ? (uint32_t)msg[0] << 24 | (uint32_t)msg[1] << 16 | (uint32_t)msg[6] << 8 | msg[7]
                             : 0;
    if (key && key != e->msg_key && fi >= 0 && (s_near[fi] || e->rssi_q4 / 16 >= NEAR_RSSI)) {
        const uint32_t to = msg[2] | msg[3] << 8 | msg[4] << 16 | (uint32_t)msg[5] << 24;
        if (to == 0 || to == s_own_id) {
            friend_ev_t ev = {.kind = FRIEND_EV_MSG, .msg = (friend_msg_t)msg[0], .from = id, .session = msg[1],
                              .pass = msg[6], .total = msg[7], .side = (friend_side_t)s_side[fi]};
            strlcpy(ev.name, s_friends[fi].name, sizeof(ev.name));
            push_event(&ev);
        }
    }
    e->msg_key = key;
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
    if (s_msg.kind != FRIEND_MSG_NONE && now > s_msg_until_us) {
        s_msg.kind = FRIEND_MSG_NONE;       /* the name comes back */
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

void friends_send(friend_msg_t msg, uint32_t to, uint8_t session, uint8_t pass, uint8_t total)
{
    portENTER_CRITICAL(&s_lock);
    s_msg = (msg_t){.kind = (uint8_t)msg, .session = session, .pass = pass, .total = total, .to = to};
    s_msg_until_us = esp_timer_get_time() + MSG_MS * 1000LL;
    portEXIT_CRITICAL(&s_lock);
    ESP_LOGI(TAG, "send msg %d to %08lx: session %02x pass %u/%u", msg, (unsigned long)to, session, pass, total);
    ble_presence_beacon_update(true);
}

bool friends_near(uint32_t id, char *name, friend_side_t *side)
{
    bool near = false;
    portENTER_CRITICAL(&s_lock);
    const int i = friend_index(id);
    if (i >= 0 && s_near[i]) {
        near = true;
        if (name) {
            strlcpy(name, s_friends[i].name, FRIEND_NAME_LEN);
        }
        if (side) {
            *side = (friend_side_t)s_side[i];
        }
    }
    portEXIT_CRITICAL(&s_lock);
    return near;
}

uint32_t friends_pick_near(void)
{
    const uint32_t r = esp_random();
    uint32_t id = 0;
    portENTER_CRITICAL(&s_lock);
    int n = 0;
    for (int i = 0; i < s_nfriends; i++) {
        n += s_near[i];
    }
    if (n) {
        int k = (int)(r % (uint32_t)n);
        for (int i = 0; i < s_nfriends; i++) {
            if (s_near[i] && k-- == 0) {
                id = s_friends[i].id;
                break;
            }
        }
    }
    portEXIT_CRITICAL(&s_lock);
    return id;
}

esp_err_t friends_set_side(uint32_t id, friend_side_t side)
{
    if (side > FRIEND_SIDE_RIGHT) {
        return ESP_ERR_INVALID_ARG;
    }
    portENTER_CRITICAL(&s_lock);
    const int i = friend_index(id);
    if (i >= 0) {
        s_side[i] = (uint8_t)side;
    }
    portEXIT_CRITICAL(&s_lock);
    if (i < 0) {
        return ESP_ERR_NOT_FOUND;
    }
    save();
    ESP_LOGI(TAG, "friend %08lx sits on the %s", (unsigned long)id, side == FRIEND_SIDE_LEFT ? "left" : "right");
    return ESP_OK;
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
        o->side = (friend_side_t)s_side[i];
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
        o->side = FRIEND_SIDE_UNKNOWN;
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
        s_side[s_nfriends] = FRIEND_SIDE_UNKNOWN;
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
            s_side[k] = s_side[k + 1];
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
