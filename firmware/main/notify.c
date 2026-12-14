#include "notify.h"

#include <stdio.h>
#include <string.h>

#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;

typedef struct {
    bool pending;
    uint16_t count;
    uint32_t first_ms;              /* first post of the burst */
    char from[NOTIFY_FROM_LEN];     /* the latest sender */
    char app[NOTIFY_APP_LEN];
} slot_t;

static slot_t s_slot[NOTIFY_CALL + 1];          /* indexed by type: MAIL, MESSAGE, CALL */
static uint32_t s_last_play_ms[NOTIFY_CALL + 1];
static bool s_played_once[NOTIFY_CALL + 1];
static bool s_call_end;
static bool s_call_ringing;
static uint32_t s_call_until_ms;
static uint32_t s_total[NOTIFY_CALL + 1];

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

/* ASCII only (the display fonts have no accents): other bytes become '?', runs of them one '?' */
static void clean(char *dst, size_t size, const char *src)
{
    size_t n = 0;
    bool last_q = false;
    for (; src && *src && n + 1 < size; src++) {
        const unsigned char c = (unsigned char)*src;
        if (c >= 0x80) {
            if (!last_q) {
                dst[n++] = '?';
            }
            last_q = true;
            continue;
        }
        last_q = false;
        dst[n++] = c < 0x20 ? ' ' : (char)c;
    }
    while (n && dst[n - 1] == ' ') {
        n--;
    }
    dst[n] = '\0';
}

bool notify_post(notify_type_t type, const char *from, const char *app)
{
    if (type < NOTIFY_MAIL || type > NOTIFY_CALL_END) {
        return false;
    }
    char f[NOTIFY_FROM_LEN], a[NOTIFY_APP_LEN];
    clean(f, sizeof(f), from);
    clean(a, sizeof(a), app);
    const uint32_t now = now_ms();
    portENTER_CRITICAL(&s_lock);
    if (type == NOTIFY_CALL_END) {
        s_call_end = true;
        s_call_ringing = false;
        s_slot[NOTIFY_CALL].pending = false;
    } else {
        slot_t *sl = &s_slot[type];
        if (!sl->pending) {
            sl->pending = true;
            sl->count = 0;
            sl->first_ms = now;
        }
        if (sl->count < 999) {
            sl->count++;
        }
        strcpy(sl->from, f);
        strcpy(sl->app, a);
        s_total[type]++;
        if (type == NOTIFY_CALL) {
            s_call_ringing = true;
            s_call_until_ms = now + NOTIFY_CALL_MS;
            s_call_end = false;
        }
    }
    portEXIT_CRITICAL(&s_lock);
    return true;
}

bool notify_take(notify_event_t *out, bool busy)
{
    const uint32_t now = now_ms();
    bool got = false;
    portENTER_CRITICAL(&s_lock);
    if (s_call_end) {
        s_call_end = false;
        memset(out, 0, sizeof(*out));
        out->type = NOTIFY_CALL_END;
        got = true;
    } else if (s_slot[NOTIFY_CALL].pending) {
        slot_t *sl = &s_slot[NOTIFY_CALL];
        out->type = NOTIFY_CALL;
        out->count = 1;                 /* repeated rings are the same call */
        strcpy(out->from, sl->from);
        strcpy(out->app, sl->app);
        sl->pending = false;
        got = true;
    } else if (!busy) {
        for (int ty = NOTIFY_MAIL; ty <= NOTIFY_MESSAGE && !got; ty++) {
            slot_t *sl = &s_slot[ty];
            if (!sl->pending || now - sl->first_ms < NOTIFY_COALESCE_MS) {
                continue;
            }
            if (s_played_once[ty] && now - s_last_play_ms[ty] < NOTIFY_GAP_MS) {
                continue;
            }
            out->type = (notify_type_t)ty;
            out->count = sl->count;
            strcpy(out->from, sl->from);
            strcpy(out->app, sl->app);
            sl->pending = false;
            s_last_play_ms[ty] = now;
            s_played_once[ty] = true;
            got = true;
        }
    }
    portEXIT_CRITICAL(&s_lock);
    return got;
}

bool notify_call_active(void)
{
    portENTER_CRITICAL(&s_lock);
    const bool on = s_call_ringing && (int32_t)(s_call_until_ms - now_ms()) > 0;
    portEXIT_CRITICAL(&s_lock);
    return on;
}

void notify_caption(const notify_event_t *ev, char *out, size_t size)
{
    const char *who = ev->from[0] ? ev->from : ev->app;
    if (ev->count > 1 && who[0]) {
        snprintf(out, size, "%s x%u", who, ev->count);
    } else if (ev->count > 1) {
        snprintf(out, size, "x%u", ev->count);
    } else {
        snprintf(out, size, "%s", who);
    }
}

void notify_counts(uint32_t *mails, uint32_t *messages, uint32_t *calls)
{
    portENTER_CRITICAL(&s_lock);
    *mails = s_total[NOTIFY_MAIL];
    *messages = s_total[NOTIFY_MESSAGE];
    *calls = s_total[NOTIFY_CALL];
    portEXIT_CRITICAL(&s_lock);
}

face_scene_t notify_scene(notify_type_t type)
{
    switch (type) {
    case NOTIFY_MAIL:
        return FACE_SCENE_NOTIFY_MAIL;
    case NOTIFY_MESSAGE:
        return FACE_SCENE_NOTIFY_MESSAGE;
    case NOTIFY_CALL:
        return FACE_SCENE_NOTIFY_CALL;
    default:
        return FACE_SCENE_NONE;
    }
}

void notify_new_token(char *out, size_t size)
{
    snprintf(out, size, "%08lx%04lx", (unsigned long)esp_random(), (unsigned long)(esp_random() & 0xFFFF));
}
