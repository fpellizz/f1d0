#include "mind.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "nvs.h"

static const char *TAG = "mind";

/* Drift per hour ("tranquillo" temperament: slow needs) */
#define ENERGY_AWAKE_H      (-6.0f)     /* a full day awake empties it */
#define ENERGY_SLEEP_H      (18.0f)     /* a night refills it */
#define AFFECTION_ALONE_H   (-4.0f)
#define AFFECTION_COMPANY_H (3.0f)
#define AFFECTION_OFF_H     (-2.0f)     /* while powered off */
#define FUN_AWAKE_H         (-8.0f)     /* nothing happening */

/* Event effects */
#define PET_AFFECTION       12.0f
#define PET_FUN             3.0f
#define PLAY_FUN            20.0f
#define PLAY_AFFECTION      6.0f
#define PLAY_ENERGY         (-4.0f)
#define ARRIVAL_AFFECTION   8.0f
#define ARRIVAL_FUN         10.0f
#define WEATHER_FUN         8.0f
#define FLY_FUN             6.0f

#define NAP_BELOW           20.0f       /* daytime nap when energy drops below this */
#define NAP_UNTIL           70.0f
#define LOW_NEED            25.0f       /* diary note when a need drops below this */

#define SAVE_EVERY_US       (10 * 60 * 1000000LL)
#define SAVE_DIRTY_US       (60 * 1000000LL)
#define CATCHUP_MAX_H       (30 * 24.0f)

#define BLOB_KEY            "pet"
#define BLOB_VERSION        1

typedef struct {
    uint16_t version;
    float energy, affection, fun;
    int64_t birth;          /* epoch s, 0 = unknown */
    int64_t saved_at;       /* epoch s, 0 = unknown */
} blob_t;

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static mind_state_t s_st = {.energy = 80, .affection = 60, .fun = 60};
static int64_t s_birth, s_saved_at;
static bool s_caught_up;
static bool s_dirty;
static int64_t s_last_tick_us, s_last_save_us;
static bool s_low_fun, s_low_aff;

static mind_diary_entry_t s_diary[MIND_DIARY_LEN];
static int s_diary_head, s_diary_n;

static float clampf(float v)
{
    return v < 0 ? 0 : v > 100 ? 100 : v;
}

static void diary_add(const char *text)
{
    const time_t now = time(NULL);
    portENTER_CRITICAL(&s_lock);
    mind_diary_entry_t *e = &s_diary[s_diary_head];
    e->t = now > 1700000000 ? now : 0;     /* before SNTP the clock starts at 1970 */
    strlcpy(e->text, text, sizeof(e->text));
    s_diary_head = (s_diary_head + 1) % MIND_DIARY_LEN;
    if (s_diary_n < MIND_DIARY_LEN) {
        s_diary_n++;
    }
    portEXIT_CRITICAL(&s_lock);
    ESP_LOGI(TAG, "diary: %s", text);
}

static void save(void)
{
    blob_t b = {.version = BLOB_VERSION};
    const int64_t now = time(NULL);
    portENTER_CRITICAL(&s_lock);
    b.energy = s_st.energy;
    b.affection = s_st.affection;
    b.fun = s_st.fun;
    b.birth = s_birth;
    if (s_caught_up) {
        s_saved_at = now;
    }
    b.saved_at = s_saved_at;
    s_dirty = false;
    portEXIT_CRITICAL(&s_lock);

    s_last_save_us = esp_timer_get_time();     /* also on failure: no retry storm */
    nvs_handle_t h;
    if (nvs_open("f1d0", NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    if (nvs_set_blob(h, BLOB_KEY, &b, sizeof(b)) == ESP_OK) {
        nvs_commit(h);
    }
    nvs_close(h);
    s_last_save_us = esp_timer_get_time();
}

esp_err_t mind_init(void)
{
    nvs_handle_t h;
    blob_t b;
    size_t len = sizeof(b);
    if (nvs_open("f1d0", NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_blob(h, BLOB_KEY, &b, &len) == ESP_OK && len == sizeof(b) && b.version == BLOB_VERSION) {
            s_st.energy = clampf(b.energy);
            s_st.affection = clampf(b.affection);
            s_st.fun = clampf(b.fun);
            s_birth = b.birth;
            s_saved_at = b.saved_at;
        }
        nvs_close(h);
    }
    s_last_tick_us = s_last_save_us = esp_timer_get_time();
    ESP_LOGI(TAG, "energy %.0f affection %.0f fun %.0f", s_st.energy, s_st.affection, s_st.fun);
    return ESP_OK;
}

/* First synced clock of this boot: account for the time spent powered off, set the birthday */
static void catch_up(void)
{
    const int64_t now = time(NULL);
    const int64_t up_s = esp_timer_get_time() / 1000000;
    float off_h = 0;
    portENTER_CRITICAL(&s_lock);
    if (s_birth == 0) {
        s_birth = now;
    }
    if (s_saved_at > 0 && now > s_saved_at) {
        off_h = (float)(now - s_saved_at - up_s) / 3600.0f;
        if (off_h > CATCHUP_MAX_H) {
            off_h = CATCHUP_MAX_H;
        }
        if (off_h > 0) {
            s_st.energy = clampf(s_st.energy + ENERGY_SLEEP_H * off_h);
            s_st.affection = clampf(s_st.affection + AFFECTION_OFF_H * off_h);
        }
    }
    s_caught_up = true;
    s_dirty = true;
    portEXIT_CRITICAL(&s_lock);
    if (off_h > 0.1f) {
        ESP_LOGI(TAG, "was off for %.1f h", off_h);
    }
}

void mind_tick(bool asleep, bool company, bool clock_synced)
{
    if (clock_synced && !s_caught_up) {
        catch_up();
    }
    const int64_t now_us = esp_timer_get_time();
    const float h = (float)(now_us - s_last_tick_us) / 3.6e9f;
    s_last_tick_us = now_us;

    portENTER_CRITICAL(&s_lock);
    s_st.energy = clampf(s_st.energy + (asleep ? ENERGY_SLEEP_H : ENERGY_AWAKE_H) * h);
    s_st.affection = clampf(s_st.affection + (company ? AFFECTION_COMPANY_H : AFFECTION_ALONE_H) * h);
    if (!asleep) {
        s_st.fun = clampf(s_st.fun + FUN_AWAKE_H * h);
    }
    const bool low_fun = s_st.fun < LOW_NEED, low_aff = s_st.affection < LOW_NEED;
    const bool note_fun = low_fun && !s_low_fun, note_aff = low_aff && !s_low_aff;
    /* hysteresis: a new note only after the need recovered well above the threshold */
    if (low_fun || s_st.fun > LOW_NEED + 15) {
        s_low_fun = low_fun;
    }
    if (low_aff || s_st.affection > LOW_NEED + 15) {
        s_low_aff = low_aff;
    }
    const bool save_now = (s_dirty && now_us - s_last_save_us > SAVE_DIRTY_US) ||
                          now_us - s_last_save_us > SAVE_EVERY_US;
    portEXIT_CRITICAL(&s_lock);

    if (note_fun && !asleep) {
        diary_add("Mi annoio...");
    }
    if (note_aff) {
        diary_add("Mi sento un po' solo");
    }
    if (save_now) {
        save();
    }
}

static void fmt_away(char *out, size_t size, int32_t s)
{
    if (s < 0) {
        strlcpy(out, "Sei arrivato!", size);
    } else if (s < 3600) {
        snprintf(out, size, "Sei tornato! (via da %ld min)", (long)(s / 60));
    } else if (s < 2 * 86400) {
        snprintf(out, size, "Sei tornato! (via da %ld h)", (long)(s / 3600));
    } else {
        snprintf(out, size, "Finalmente! Via da %ld giorni", (long)(s / 86400));
    }
}

void mind_event(mind_event_t ev, int32_t arg)
{
    char text[48];
    text[0] = '\0';
    portENTER_CRITICAL(&s_lock);
    switch (ev) {
    case MIND_EV_PET:
        s_st.affection = clampf(s_st.affection + PET_AFFECTION);
        s_st.fun = clampf(s_st.fun + PET_FUN);
        break;
    case MIND_EV_PLAY:
        s_st.fun = clampf(s_st.fun + PLAY_FUN);
        s_st.affection = clampf(s_st.affection + PLAY_AFFECTION);
        s_st.energy = clampf(s_st.energy + PLAY_ENERGY);
        break;
    case MIND_EV_ARRIVAL:
        s_st.affection = clampf(s_st.affection + ARRIVAL_AFFECTION);
        s_st.fun = clampf(s_st.fun + ARRIVAL_FUN);
        break;
    case MIND_EV_WEATHER:
        s_st.fun = clampf(s_st.fun + WEATHER_FUN);
        break;
    case MIND_EV_FLY:
        s_st.fun = clampf(s_st.fun + FLY_FUN);
        break;
    default:
        break;
    }
    s_dirty = true;
    portEXIT_CRITICAL(&s_lock);

    switch (ev) {
    case MIND_EV_PET:     strlcpy(text, "Mi hai accarezzato", sizeof(text)); break;
    case MIND_EV_PLAY:    strlcpy(text, "Abbiamo giocato!", sizeof(text)); break;
    case MIND_EV_ARRIVAL: fmt_away(text, sizeof(text), arg); break;
    case MIND_EV_LEFT:    strlcpy(text, "Te ne sei andato", sizeof(text)); break;
    case MIND_EV_WOKE:    strlcpy(text, "Mi sono svegliato", sizeof(text)); break;
    case MIND_EV_NIGHT:   strlcpy(text, "Buonanotte", sizeof(text)); break;
    case MIND_EV_NAP:     strlcpy(text, "Ero stanco: pisolino", sizeof(text)); break;
    case MIND_EV_ALONE:   strlcpy(text, "Non c'era nessuno: mi sono appisolato", sizeof(text)); break;
    case MIND_EV_FLY:     strlcpy(text, "Ho inseguito un moscerino", sizeof(text)); break;
    case MIND_EV_WEATHER:
        snprintf(text, sizeof(text), "Il tempo e' cambiato: %s", weather_kind_label((weather_kind_t)arg));
        break;
    default: break;
    }
    if (text[0]) {
        diary_add(text);
    }
}

face_mood_t mind_pick_mood(const weather_t *w)
{
    mind_state_t st;
    mind_get(&st);

    face_mood_t pool[32];
    int n = 0;
#define ADD(m, k) for (int i_ = 0; i_ < (k) && n < 32; i_++) pool[n++] = (m)
    ADD(FACE_MOOD_HAPPY, 1);
    ADD(FACE_MOOD_WINK, 1);
    ADD(FACE_MOOD_SUSPICIOUS, 1);
    ADD(FACE_MOOD_SURPRISED, 1);

    if (st.energy < 30) {
        ADD(FACE_MOOD_SLEEPY, st.energy < 15 ? 6 : 3);      /* yawns */
    }
    if (st.affection < 30) {
        ADD(FACE_MOOD_SAD, 3);
    } else if (st.affection > 80) {
        ADD(FACE_MOOD_LOVE, 1);
        ADD(FACE_MOOD_HAPPY, 2);
    }
    if (st.fun < 30) {
        ADD(FACE_MOOD_ANGRY, 1);                            /* sulks for attention */
        ADD(FACE_MOOD_SUSPICIOUS, 2);
        ADD(FACE_MOOD_WINK, 1);
    } else if (st.fun > 80) {
        ADD(FACE_MOOD_HAPPY, 2);
        ADD(FACE_MOOD_SURPRISED, 1);
    }
    if (w && w->valid) {
        switch (w->kind) {
        case WEATHER_CLEAR: ADD(FACE_MOOD_HAPPY, 2); break;
        case WEATHER_RAIN:
        case WEATHER_STORM: ADD(FACE_MOOD_SAD, 2); break;
        case WEATHER_SNOW:  ADD(FACE_MOOD_SURPRISED, 1); ADD(FACE_MOOD_LOVE, 1); break;
        case WEATHER_FOG:   ADD(FACE_MOOD_SLEEPY, 1); break;
        default: break;
        }
    }
#undef ADD
    return pool[esp_random() % n];
}

face_scene_t mind_pick_scene(void)
{
    mind_state_t st;
    mind_get(&st);
    /* weights; the rest of the time a mood is shown */
    const int yawn = st.energy < 35 ? 5 : st.energy < 55 ? 1 : 0;
    const int stretch = st.energy > 60 ? 1 : 0;
    const int look = 2;
    const int fly = st.fun < 50 ? 3 : 1;
    const int none = 9;
    int r = (int)(esp_random() % (uint32_t)(yawn + stretch + look + fly + none));
    if ((r -= yawn) < 0) {
        return FACE_SCENE_YAWN;
    }
    if ((r -= stretch) < 0) {
        return FACE_SCENE_STRETCH;
    }
    if ((r -= look) < 0) {
        return FACE_SCENE_LOOK_AROUND;
    }
    if ((r -= fly) < 0) {
        return FACE_SCENE_FLY;
    }
    return FACE_SCENE_NONE;
}

bool mind_wants_nap(void)
{
    portENTER_CRITICAL(&s_lock);
    const bool r = !s_st.napping && s_st.energy < NAP_BELOW;
    portEXIT_CRITICAL(&s_lock);
    return r;
}

bool mind_nap_over(void)
{
    portENTER_CRITICAL(&s_lock);
    const bool r = s_st.energy >= NAP_UNTIL;
    portEXIT_CRITICAL(&s_lock);
    return r;
}

void mind_set_napping(bool napping)
{
    portENTER_CRITICAL(&s_lock);
    s_st.napping = napping;
    portEXIT_CRITICAL(&s_lock);
}

void mind_get(mind_state_t *out)
{
    portENTER_CRITICAL(&s_lock);
    *out = s_st;
    const int64_t birth = s_birth;
    portEXIT_CRITICAL(&s_lock);
    const time_t now = time(NULL);
    out->age_days = birth > 0 && now > birth ? (uint32_t)((now - birth) / 86400) : 0;
}

int mind_diary(mind_diary_entry_t *out, int max)
{
    portENTER_CRITICAL(&s_lock);
    const int n = s_diary_n < max ? s_diary_n : max;
    for (int i = 0; i < n; i++) {
        out[i] = s_diary[(s_diary_head - 1 - i + MIND_DIARY_LEN) % MIND_DIARY_LEN];
    }
    portEXIT_CRITICAL(&s_lock);
    return n;
}
