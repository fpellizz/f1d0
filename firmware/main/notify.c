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
    face_note_app_t app_kind;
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

/* known apps: any of the keys found in the app field (package or label, case-insensitive);
 * first match wins, so the longer / more specific keys come first */
static const struct {
    const char *key;
    face_note_app_t kind;
    bool at_end;            /* the key must end the string */
} s_app_keys[] = {
    {"whatsapp", FACE_NOTE_WHATSAPP, false},
    {"telegram", FACE_NOTE_TELEGRAM, false},   /* also org.telegram.messenger: before "messenger" */
    {"challegram", FACE_NOTE_TELEGRAM, false},
    {"instagram", FACE_NOTE_INSTAGRAM, false},
    {"facebook.orca", FACE_NOTE_MESSENGER, false},
    {"messenger", FACE_NOTE_MESSENGER, false},
    {"facebook", FACE_NOTE_FACEBOOK, false},
    {"katana", FACE_NOTE_FACEBOOK, false},
    {"signal", FACE_NOTE_SIGNAL, false},
    {"securesms", FACE_NOTE_SIGNAL, false},
    {"gmail", FACE_NOTE_GMAIL, false},
    {"android.gm", FACE_NOTE_GMAIL, true},  /* com.google.android.gm, not ...gms */
    {"outlook", FACE_NOTE_OUTLOOK, false},
    {"messaging", FACE_NOTE_SMS, false},
    {"messages", FACE_NOTE_SMS, false},
    {"messaggi", FACE_NOTE_SMS, false},
    {"sms", FACE_NOTE_SMS, false},
};
static const char *const s_app_names[FACE_NOTE_COUNT] = {
    [FACE_NOTE_GMAIL] = "Gmail",         [FACE_NOTE_OUTLOOK] = "Outlook",     [FACE_NOTE_SMS] = "Messages",
    [FACE_NOTE_WHATSAPP] = "WhatsApp",   [FACE_NOTE_TELEGRAM] = "Telegram",   [FACE_NOTE_INSTAGRAM] = "Instagram",
    [FACE_NOTE_MESSENGER] = "Messenger", [FACE_NOTE_FACEBOOK] = "Facebook",   [FACE_NOTE_SIGNAL] = "Signal",
};

face_note_app_t notify_app_kind(const char *app, const char **name)
{
    char low[48];
    size_t n = 0;
    for (; app && app[n] && n + 1 < sizeof(low); n++) {
        const char c = app[n];
        low[n] = c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
    }
    low[n] = '\0';
    face_note_app_t kind = FACE_NOTE_GENERIC;
    for (size_t i = 0; n && i < sizeof(s_app_keys) / sizeof(s_app_keys[0]); i++) {
        const char *p = strstr(low, s_app_keys[i].key);
        if (p && (!s_app_keys[i].at_end || p[strlen(s_app_keys[i].key)] == '\0')) {
            kind = s_app_keys[i].kind;
            break;
        }
    }
    if (name) {
        *name = s_app_names[kind];
    }
    return kind;
}

bool notify_post(notify_type_t type, const char *from, const char *app)
{
    if (type < NOTIFY_MAIL || type > NOTIFY_CALL_END) {
        return false;
    }
    char f[NOTIFY_FROM_LEN], a[NOTIFY_APP_LEN];
    const char *known;
    const face_note_app_t kind = notify_app_kind(app, &known);
    clean(f, sizeof(f), from);
    clean(a, sizeof(a), known ? known : app);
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
        sl->app_kind = kind;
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
        out->app_kind = sl->app_kind;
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
            out->app_kind = sl->app_kind;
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
