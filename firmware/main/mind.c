#include "mind.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "nvs.h"

static const char *TAG = "mind";

/* Drift per hour, before personality/age scaling ("tranquillo" temperament) */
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

#define NAP_BELOW           20.0f       /* daytime nap when energy drops below this (x sleepy trait) */
#define NAP_UNTIL           70.0f
#define LOW_NEED            25.0f       /* diary note when a need drops below this */
#define WELCOME_H           8.0f        /* away this long -> big welcome (x social trait) */

#define PUP_DAYS            3
#define YOUNG_DAYS          21

#define SAVE_EVERY_US       (10 * 60 * 1000000LL)
#define SAVE_DIRTY_US       (60 * 1000000LL)
#define CATCHUP_MAX_H       (30 * 24.0f)
#define CLOCK_VALID         1700000000  /* before SNTP the clock starts at 1970 */

#define BLOB_KEY            "pet"
#define DIARY_KEY           "diary"
#define FARTS_KEY           "farts"

typedef struct {            /* v1 (v0.2.0 - v0.3.0) */
    uint16_t version;
    float energy, affection, fun;
    int64_t birth;
    int64_t saved_at;
} blob_v1_t;

typedef struct {
    uint16_t version;
    uint8_t trait[MIND_TRAIT_COUNT];
    float energy, affection, fun;
    int64_t birth;          /* epoch s, 0 = unknown */
    int64_t saved_at;       /* epoch s, 0 = unknown */
    uint32_t pets, plays, flies, arrivals, longest_away_s;
    uint32_t milestones;    /* bit per entry of s_milestones */
} blob_t;

#define BLOB_VERSION 2

typedef struct {
    uint8_t head, n;
    struct {
        int64_t t;
        char text[48];
    } e[MIND_DIARY_LEN];
} diary_blob_t;

typedef enum { MS_PETS, MS_PLAYS, MS_FLIES, MS_DAYS } ms_kind_t;
static const struct {
    ms_kind_t kind;
    uint32_t at;
    const char *text;
} s_milestones[] = {
    {MS_PETS, 10, "Traguardo: 10 carezze!"},
    {MS_PETS, 100, "Traguardo: 100 carezze!"},
    {MS_PETS, 500, "Traguardo: 500 carezze!"},
    {MS_PETS, 1000, "Traguardo: 1000 carezze!"},
    {MS_PLAYS, 10, "Traguardo: 10 partite insieme!"},
    {MS_PLAYS, 100, "Traguardo: 100 partite insieme!"},
    {MS_FLIES, 10, "Traguardo: 10 moscerini inseguiti"},
    {MS_FLIES, 100, "Traguardo: 100 moscerini inseguiti"},
    {MS_DAYS, 1, "Oggi compio 1 giorno!"},
    {MS_DAYS, PUP_DAYS, "Sono cresciuto: non sono piu' un cucciolo"},
    {MS_DAYS, 7, "Una settimana insieme!"},
    {MS_DAYS, YOUNG_DAYS, "Sono diventato adulto!"},
    {MS_DAYS, 30, "Un mese insieme!"},
    {MS_DAYS, 100, "100 giorni insieme!"},
    {MS_DAYS, 365, "Buon compleanno: un anno insieme!"},
};
#define MS_COUNT (sizeof(s_milestones) / sizeof(s_milestones[0]))

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static mind_state_t s_st = {.energy = 80, .affection = 60, .fun = 60};
static mind_memories_t s_mem;
static uint32_t s_milestones_done;
static int64_t s_saved_at;
static bool s_caught_up;
static bool s_dirty, s_diary_dirty;
static bool s_celebrate;
static int64_t s_last_tick_us, s_last_save_us;
static bool s_low_fun, s_low_aff;

static mind_diary_entry_t s_diary[MIND_DIARY_LEN];
static int s_diary_head, s_diary_n;
static volatile uint16_t s_diary_seq;

static float clampf(float v)
{
    return v < 0 ? 0 : v > 100 ? 100 : v;
}

/* personality scaling: trait 0..100 -> 0.7 .. 1.3 */
static float tm(mind_trait_t t)
{
    return 0.7f + 0.006f * s_st.trait[t];
}

static mind_stage_t stage_for(uint32_t days)
{
    return days < PUP_DAYS ? MIND_STAGE_PUP : days < YOUNG_DAYS ? MIND_STAGE_YOUNG : MIND_STAGE_ADULT;
}

static uint32_t age_days(time_t now)
{
    return s_mem.born > 0 && now > s_mem.born ? (uint32_t)((now - s_mem.born) / 86400) : 0;
}

static void diary_add(const char *text)
{
    const time_t now = time(NULL);
    portENTER_CRITICAL(&s_lock);
    mind_diary_entry_t *e = &s_diary[s_diary_head];
    e->t = now > CLOCK_VALID ? now : 0;
    strlcpy(e->text, text, sizeof(e->text));
    s_diary_head = (s_diary_head + 1) % MIND_DIARY_LEN;
    if (s_diary_n < MIND_DIARY_LEN) {
        s_diary_n++;
    }
    s_diary_dirty = true;
    s_diary_seq++;
    portEXIT_CRITICAL(&s_lock);
    ESP_LOGI(TAG, "diary: %s", text);
}

void mind_diary_note(const char *text)
{
    diary_add(text);
}

uint16_t mind_diary_seq(void)
{
    return s_diary_seq;
}

/* ---- persistence ---- */

static void save(void)
{
    s_last_save_us = esp_timer_get_time();     /* also on failure: no retry storm */
    const int64_t now = time(NULL);
    blob_t b = {.version = BLOB_VERSION};
    static diary_blob_t d;                      /* only the behaviour task saves */
    portENTER_CRITICAL(&s_lock);
    memcpy(b.trait, s_st.trait, sizeof(b.trait));
    b.energy = s_st.energy;
    b.affection = s_st.affection;
    b.fun = s_st.fun;
    b.birth = s_mem.born;
    if (s_caught_up) {
        s_saved_at = now;
    }
    b.saved_at = s_saved_at;
    b.pets = s_mem.pets;
    b.plays = s_mem.plays;
    b.flies = s_mem.flies;
    b.arrivals = s_mem.arrivals;
    b.longest_away_s = s_mem.longest_away_s;
    b.milestones = s_milestones_done;
    const uint32_t farts = s_mem.farts;        /* own key: the pet blob format stays v2 */
    const bool save_diary = s_diary_dirty;
    if (save_diary) {
        d.head = (uint8_t)s_diary_head;
        d.n = (uint8_t)s_diary_n;
        for (int i = 0; i < MIND_DIARY_LEN; i++) {
            d.e[i].t = s_diary[i].t;
            memcpy(d.e[i].text, s_diary[i].text, sizeof(d.e[i].text));
        }
    }
    s_dirty = false;
    s_diary_dirty = false;
    portEXIT_CRITICAL(&s_lock);

    nvs_handle_t h;
    if (nvs_open("f1d0", NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    esp_err_t err = nvs_set_blob(h, BLOB_KEY, &b, sizeof(b));
    if (err == ESP_OK) {
        err = nvs_set_u32(h, FARTS_KEY, farts);
    }
    if (save_diary && err == ESP_OK) {
        err = nvs_set_blob(h, DIARY_KEY, &d, sizeof(d));
    }
    if (err == ESP_OK) {
        nvs_commit(h);
    }
    nvs_close(h);
}

void mind_save_now(void)
{
    save();
}

static void draw_personality(void)
{
    for (int i = 0; i < MIND_TRAIT_COUNT; i++) {
        s_st.trait[i] = (uint8_t)(esp_random() % 101);
    }
}

esp_err_t mind_init(void)
{
    nvs_handle_t h;
    bool loaded = false;
    if (nvs_open("f1d0", NVS_READONLY, &h) == ESP_OK) {
        blob_t b;
        size_t len = sizeof(b);
        if (nvs_get_blob(h, BLOB_KEY, &b, &len) == ESP_OK) {
            if (len == sizeof(blob_t) && b.version == BLOB_VERSION) {
                memcpy(s_st.trait, b.trait, sizeof(b.trait));
                s_st.energy = clampf(b.energy);
                s_st.affection = clampf(b.affection);
                s_st.fun = clampf(b.fun);
                s_mem.born = (time_t)b.birth;
                s_saved_at = b.saved_at;
                s_mem.pets = b.pets;
                s_mem.plays = b.plays;
                s_mem.flies = b.flies;
                s_mem.arrivals = b.arrivals;
                s_mem.longest_away_s = b.longest_away_s;
                s_milestones_done = b.milestones;
                nvs_get_u32(h, FARTS_KEY, &s_mem.farts);   /* absent before v0.13.0: stays 0 */
                loaded = true;
            } else if (len == sizeof(blob_v1_t) && ((blob_v1_t *)&b)->version == 1) {
                const blob_v1_t *v1 = (const blob_v1_t *)&b;
                s_st.energy = clampf(v1->energy);
                s_st.affection = clampf(v1->affection);
                s_st.fun = clampf(v1->fun);
                s_mem.born = (time_t)v1->birth;
                s_saved_at = v1->saved_at;
                draw_personality();
                s_dirty = true;
                loaded = true;
                ESP_LOGI(TAG, "state upgraded from v1, personality drawn");
            }
        }
        static diary_blob_t d;
        len = sizeof(d);
        if (nvs_get_blob(h, DIARY_KEY, &d, &len) == ESP_OK && len == sizeof(d) &&
            d.head < MIND_DIARY_LEN && d.n <= MIND_DIARY_LEN) {
            for (int i = 0; i < MIND_DIARY_LEN; i++) {
                s_diary[i].t = (time_t)d.e[i].t;
                memcpy(s_diary[i].text, d.e[i].text, sizeof(s_diary[i].text));
                s_diary[i].text[sizeof(s_diary[i].text) - 1] = '\0';
            }
            s_diary_head = d.head;
            s_diary_n = d.n;
        }
        nvs_close(h);
    }
    if (!loaded) {
        draw_personality();
        s_dirty = true;
    }
    s_last_tick_us = s_last_save_us = esp_timer_get_time();
    char p[64];
    mind_personality_text(p, sizeof(p));
    ESP_LOGI(TAG, "energy %.0f affection %.0f fun %.0f, personality: %s (%u/%u/%u/%u)", s_st.energy,
             s_st.affection, s_st.fun, p, s_st.trait[0], s_st.trait[1], s_st.trait[2], s_st.trait[3]);
    return ESP_OK;
}

/* First synced clock of this boot: account for the time spent powered off, set the birthday */
static void catch_up(void)
{
    const int64_t now = time(NULL);
    const int64_t up_s = esp_timer_get_time() / 1000000;
    float off_h = 0;
    portENTER_CRITICAL(&s_lock);
    if (s_mem.born == 0) {
        s_mem.born = (time_t)now;
    }
    if (s_saved_at > 0 && now > s_saved_at) {
        off_h = (float)(now - s_saved_at - up_s) / 3600.0f;
        if (off_h > CATCHUP_MAX_H) {
            off_h = CATCHUP_MAX_H;
        }
        if (off_h > 0) {
            s_st.energy = clampf(s_st.energy + ENERGY_SLEEP_H * off_h);
            s_st.affection = clampf(s_st.affection + AFFECTION_OFF_H * tm(MIND_TRAIT_SOCIAL) * off_h);
        }
    }
    s_caught_up = true;
    s_dirty = true;
    portEXIT_CRITICAL(&s_lock);
    if (off_h > 0.1f) {
        ESP_LOGI(TAG, "was off for %.1f h", off_h);
    }
}

/* ---- milestones ---- */

static void check_milestones(void)
{
    const uint32_t days = age_days(time(NULL));
    for (size_t i = 0; i < MS_COUNT; i++) {
        portENTER_CRITICAL(&s_lock);
        const bool done = s_milestones_done & (1u << i);
        uint32_t v = 0;
        switch (s_milestones[i].kind) {
        case MS_PETS:  v = s_mem.pets; break;
        case MS_PLAYS: v = s_mem.plays; break;
        case MS_FLIES: v = s_mem.flies; break;
        case MS_DAYS:  v = s_mem.born ? days : 0; break;
        }
        const bool reached = !done && v >= s_milestones[i].at;
        if (reached) {
            s_milestones_done |= 1u << i;
            s_celebrate = true;
            s_dirty = true;
        }
        portEXIT_CRITICAL(&s_lock);
        if (reached) {
            diary_add(s_milestones[i].text);
        }
    }
}

/* ---- ticking ---- */

void mind_tick(bool asleep, bool company, bool clock_synced)
{
    if (clock_synced && !s_caught_up) {
        catch_up();
    }
    const int64_t now_us = esp_timer_get_time();
    const float h = (float)(now_us - s_last_tick_us) / 3.6e9f;
    s_last_tick_us = now_us;
    const time_t now = time(NULL);
    const mind_stage_t stage = stage_for(age_days(now));
    const float age_tired = stage == MIND_STAGE_PUP ? 1.25f : stage == MIND_STAGE_ADULT ? 0.9f : 1.0f;

    portENTER_CRITICAL(&s_lock);
    s_st.stage = stage;
    const float drain = ENERGY_AWAKE_H * tm(MIND_TRAIT_SLEEPY) * age_tired;
    s_st.energy = clampf(s_st.energy + (asleep ? ENERGY_SLEEP_H : drain) * h);
    s_st.affection = clampf(s_st.affection +
                            (company ? AFFECTION_COMPANY_H : AFFECTION_ALONE_H * tm(MIND_TRAIT_SOCIAL)) * h);
    if (!asleep) {
        s_st.fun = clampf(s_st.fun + FUN_AWAKE_H * tm(MIND_TRAIT_LIVELY) * h);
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
    const bool save_now = ((s_dirty || s_diary_dirty) && now_us - s_last_save_us > SAVE_DIRTY_US) ||
                          now_us - s_last_save_us > SAVE_EVERY_US;
    portEXIT_CRITICAL(&s_lock);

    if (note_fun && !asleep) {
        diary_add("Mi annoio...");
    }
    if (note_aff) {
        diary_add("Mi sento un po' solo");
    }
    static int64_t last_ms_check;
    if (now_us - last_ms_check > 60 * 1000000LL) {     /* age milestones: once a minute is plenty */
        last_ms_check = now_us;
        check_milestones();
    }
    if (save_now) {
        save();
    }
}

/* ---- events ---- */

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
        s_st.affection = clampf(s_st.affection + PET_AFFECTION * tm(MIND_TRAIT_SOCIAL));
        s_st.fun = clampf(s_st.fun + PET_FUN);
        s_mem.pets++;
        break;
    case MIND_EV_PLAY:
        s_st.fun = clampf(s_st.fun + PLAY_FUN);
        s_st.affection = clampf(s_st.affection + PLAY_AFFECTION);
        s_st.energy = clampf(s_st.energy + PLAY_ENERGY);
        s_mem.plays++;
        break;
    case MIND_EV_ARRIVAL:
        s_st.affection = clampf(s_st.affection + ARRIVAL_AFFECTION * tm(MIND_TRAIT_SOCIAL));
        s_st.fun = clampf(s_st.fun + ARRIVAL_FUN);
        s_mem.arrivals++;
        if (arg > 0 && (uint32_t)arg > s_mem.longest_away_s) {
            s_mem.longest_away_s = (uint32_t)arg;
        }
        break;
    case MIND_EV_WEATHER:
        s_st.fun = clampf(s_st.fun + WEATHER_FUN * tm(MIND_TRAIT_CURIOUS));
        break;
    case MIND_EV_FLY:
        s_st.fun = clampf(s_st.fun + FLY_FUN * tm(MIND_TRAIT_CURIOUS));
        s_mem.flies++;
        break;
    case MIND_EV_FART:
        s_mem.farts++;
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
    case MIND_EV_FART:    strlcpy(text, "Ho fatto una puzzetta", sizeof(text)); break;
    case MIND_EV_WEATHER:
        snprintf(text, sizeof(text), "Il tempo e' cambiato: %s", weather_kind_label((weather_kind_t)arg));
        break;
    default: break;
    }
    if (text[0]) {
        diary_add(text);
    }
    if (ev == MIND_EV_PET || ev == MIND_EV_PLAY || ev == MIND_EV_FLY) {
        check_milestones();
    }
}

/* a friend (another F1d0) came near: company and fun; the diary keeps first meetings
 * and reunions after a long time */
void mind_friend(const char *name, bool first, int32_t away_s)
{
    portENTER_CRITICAL(&s_lock);
    s_st.affection = clampf(s_st.affection + (first ? 15.0f : 6.0f) * tm(MIND_TRAIT_SOCIAL));
    s_st.fun = clampf(s_st.fun + (first ? 15.0f : 8.0f));
    s_dirty = true;
    portEXIT_CRITICAL(&s_lock);
    char text[48];
    if (first) {
        snprintf(text, sizeof(text), "Ho conosciuto %s", name);
    } else if (away_s < 0 || away_s >= 3 * 3600) {
        snprintf(text, sizeof(text), "Ho rivisto %s", name);
    } else {
        return;
    }
    diary_add(text);
}

/* played with a friend: fun and company, a little tiring; one diary line per game */
void mind_played_with(const char *name, bool ball)
{
    portENTER_CRITICAL(&s_lock);
    s_st.fun = clampf(s_st.fun + (ball ? 20.0f : 15.0f));
    s_st.affection = clampf(s_st.affection + 6.0f * tm(MIND_TRAIT_SOCIAL));
    s_st.energy = clampf(s_st.energy - 3.0f);
    s_dirty = true;
    portEXIT_CRITICAL(&s_lock);
    char text[48];
    snprintf(text, sizeof(text), ball ? "Ho giocato a palla con %s" : "Ho giocato con %s", name);
    diary_add(text);
}

/* ---- choices ---- */

face_mood_t mind_pick_mood(const weather_t *w)
{
    mind_state_t st;
    mind_get(&st);

    face_mood_t pool[40];
    int n = 0;
#define ADD(m, k) for (int i_ = 0; i_ < (k) && n < 40; i_++) pool[n++] = (m)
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
        ADD(FACE_MOOD_LOVE, st.trait[MIND_TRAIT_SOCIAL] > 60 ? 2 : 1);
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
    if (st.trait[MIND_TRAIT_LIVELY] > 65) {
        ADD(FACE_MOOD_WINK, 1);
        ADD(FACE_MOOD_SURPRISED, 1);
    }
    if (st.trait[MIND_TRAIT_CURIOUS] > 65) {
        ADD(FACE_MOOD_SUSPICIOUS, 1);                       /* squints at things */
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
    /* weights x10; the rest of the time a mood is shown */
    const float lively = 0.7f + 0.006f * st.trait[MIND_TRAIT_LIVELY];
    const float curious = 0.7f + 0.006f * st.trait[MIND_TRAIT_CURIOUS];
    const int yawn = st.energy < 35 ? 50 : st.energy < 55 ? 10 : 0;
    const int stretch = st.energy > 60 ? (int)(10 * lively) : 0;
    const int look = (int)(20 * curious);
    const int fly = (int)((st.fun < 50 ? 30 : 10) * curious);
    const int doze = st.energy < 30 ? 40 : 0;          /* tired: nods off on its feet */
    const int sneeze = 3;                               /* every now and then */
    const int roll = st.energy > 55 ? (int)(8 * lively) : 0;     /* full of beans */
    const int read = st.energy >= 30 ? (int)(10 * curious) : 0;
    const int fart = 2;                                 /* rare, on purpose */
    const int hiccup = 3;
    const int drink = 4;
    const int bubble = st.fun > 60 ? 14 : 6;            /* playful when entertained */
    const int peek = st.affection < 35 ? 16 : st.affection < 60 ? 6 : 2;   /* wants to be pressed */
    const int none = (int)(90 / lively);
    int r = (int)(esp_random() % (uint32_t)(yawn + stretch + look + fly + doze + sneeze + roll + read + fart + hiccup + drink + bubble + peek + none));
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
    if ((r -= doze) < 0) {
        return FACE_SCENE_DOZE;
    }
    if ((r -= sneeze) < 0) {
        return FACE_SCENE_SNEEZE;
    }
    if ((r -= roll) < 0) {
        return FACE_SCENE_ROLL;
    }
    if ((r -= read) < 0) {
        return FACE_SCENE_READ;
    }
    if ((r -= fart) < 0) {
        return FACE_SCENE_FART;
    }
    if ((r -= hiccup) < 0) {
        return FACE_SCENE_HICCUP;
    }
    if ((r -= drink) < 0) {
        return FACE_SCENE_DRINK;
    }
    if ((r -= bubble) < 0) {
        return FACE_SCENE_BUBBLE;
    }
    if ((r -= peek) < 0) {
        return FACE_SCENE_PEEK;
    }
    return FACE_SCENE_NONE;
}

bool mind_wants_nap(void)
{
    portENTER_CRITICAL(&s_lock);
    const bool r = !s_st.napping && s_st.energy < NAP_BELOW * tm(MIND_TRAIT_SLEEPY);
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

bool mind_big_welcome(int32_t away_s)
{
    if (away_s < 0) {
        return false;
    }
    /* social 100 -> ~3.4 h, social 0 -> ~12.6 h */
    const float threshold_h = WELCOME_H * (2.0f - tm(MIND_TRAIT_SOCIAL)) * (2.0f - tm(MIND_TRAIT_SOCIAL));
    return away_s >= (int32_t)(threshold_h * 3600.0f);
}

bool mind_take_celebration(void)
{
    portENTER_CRITICAL(&s_lock);
    const bool r = s_celebrate;
    s_celebrate = false;
    portEXIT_CRITICAL(&s_lock);
    return r;
}

/* ---- read-outs ---- */

void mind_get(mind_state_t *out)
{
    const time_t now = time(NULL);
    portENTER_CRITICAL(&s_lock);
    *out = s_st;
    out->age_days = age_days(now);
    portEXIT_CRITICAL(&s_lock);
}

void mind_get_memories(mind_memories_t *out)
{
    portENTER_CRITICAL(&s_lock);
    *out = s_mem;
    portEXIT_CRITICAL(&s_lock);
}

void mind_personality_text_lang(char *out, size_t size, bool en)
{
    static const char *const hi_it[MIND_TRAIT_COUNT] = {"vivace", "affettuoso", "dormiglione", "curioso"};
    static const char *const lo_it[MIND_TRAIT_COUNT] = {"pacato", "indipendente", "instancabile", "tranquillo"};
    static const char *const hi_en[MIND_TRAIT_COUNT] = {"lively", "affectionate", "sleepy", "curious"};
    static const char *const lo_en[MIND_TRAIT_COUNT] = {"calm", "independent", "tireless", "easygoing"};
    const char *const *hi = en ? hi_en : hi_it;
    const char *const *lo = en ? lo_en : lo_it;
    out[0] = '\0';
    for (int i = 0; i < MIND_TRAIT_COUNT; i++) {
        const char *w = s_st.trait[i] > 62 ? hi[i] : s_st.trait[i] < 38 ? lo[i] : NULL;
        if (w) {
            if (out[0]) {
                strlcat(out, ", ", size);
            }
            strlcat(out, w, size);
        }
    }
    if (!out[0]) {
        strlcpy(out, en ? "balanced" : "equilibrato", size);
    }
}

void mind_personality_text(char *out, size_t size)
{
    mind_personality_text_lang(out, size, false);
}

const char *mind_stage_name_en(mind_stage_t stage)
{
    switch (stage) {
    case MIND_STAGE_PUP:   return "puppy";
    case MIND_STAGE_YOUNG: return "young";
    default:               return "adult";
    }
}

const char *mind_stage_name(mind_stage_t stage)
{
    switch (stage) {
    case MIND_STAGE_PUP:   return "cucciolo";
    case MIND_STAGE_YOUNG: return "giovane";
    default:               return "adulto";
    }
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
