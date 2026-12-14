#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>
#include "esp_err.h"
#include "face.h"
#include "weather.h"

/*
 * F1d0's inner life: three needs (0-100) that drift over time and with what happens,
 * a personality drawn at birth that scales the drifts, lifetime memories and milestones,
 * an age stage, and a diary. Everything is saved to NVS: it survives reboots and
 * power-offs. The behaviour loop feeds it inputs and events; it suggests moods, scenes
 * and naps.
 */

typedef enum {
    MIND_EV_PET = 0,        /* short press / web "accarezza" */
    MIND_EV_PLAY,           /* double press / web "gioca" */
    MIND_EV_ARRIVAL,        /* phone came back; arg = seconds away, -1 unknown */
    MIND_EV_LEFT,           /* phone went away */
    MIND_EV_WOKE,           /* woke up (morning, nap over) */
    MIND_EV_NIGHT,          /* went to sleep for the night */
    MIND_EV_NAP,            /* tired: daytime nap */
    MIND_EV_ALONE,          /* nobody around: dozed off */
    MIND_EV_WEATHER,        /* weather changed (novelty); arg = weather_kind_t */
    MIND_EV_FLY,            /* chased a fly (scene) */
    MIND_EV_FART,           /* the fart scene played */
    MIND_EV_COUNT,
} mind_event_t;

typedef enum {
    MIND_TRAIT_LIVELY = 0,  /* vivacita': faster boredom, more scenes */
    MIND_TRAIT_SOCIAL,      /* affettuosita': misses you sooner, enjoys cuddles more */
    MIND_TRAIT_SLEEPY,      /* sonno: tires sooner, naps earlier */
    MIND_TRAIT_CURIOUS,     /* curiosita': more flies and glances, novelty counts more */
    MIND_TRAIT_COUNT,
} mind_trait_t;

typedef enum {
    MIND_STAGE_PUP = 0,     /* cucciolo: first days */
    MIND_STAGE_YOUNG,       /* giovane */
    MIND_STAGE_ADULT,       /* adulto */
} mind_stage_t;

typedef struct {
    float energy;           /* 0 exhausted .. 100 rested */
    float affection;        /* 0 lonely .. 100 cuddled */
    float fun;              /* 0 bored .. 100 entertained */
    uint32_t age_days;      /* since birth (first boot with a synced clock) */
    mind_stage_t stage;
    bool napping;
    uint8_t trait[MIND_TRAIT_COUNT];   /* 0..100 */
} mind_state_t;

typedef struct {
    time_t born;            /* 0 = not yet known */
    uint32_t pets, plays, flies, arrivals, farts;
    uint32_t longest_away_s;
} mind_memories_t;

typedef struct {
    time_t t;               /* 0 if the clock was not synced yet */
    char text[48];
} mind_diary_entry_t;

#define MIND_DIARY_LEN 24

/** Load the saved state (draw a personality on first run). Needs settings_init() (NVS). */
esp_err_t mind_init(void);

/** Advance the needs; call from the behaviour loop (any rate). */
void mind_tick(bool asleep, bool company, bool clock_synced);

/** Something happened. See mind_event_t for `arg`. */
void mind_event(mind_event_t ev, int32_t arg);

/** Save needs, memories and diary now (before a planned restart). Behaviour task only. */
void mind_save_now(void);

/** Mood for an idle fidget, from the needs, the personality and the weather. */
face_mood_t mind_pick_mood(const weather_t *w);

/** Scene for an idle moment, or FACE_SCENE_NONE to show a mood instead. */
face_scene_t mind_pick_scene(void);

/** Daytime nap wanted (very tired) / nap can end (rested). */
bool mind_wants_nap(void);
bool mind_nap_over(void);
void mind_set_napping(bool napping);

/** Being away this long deserves a big welcome (hearts), depending on the personality. */
bool mind_big_welcome(int32_t away_s);

/** A milestone was reached since the last call: celebrate it (once). */
bool mind_take_celebration(void);

void mind_get(mind_state_t *out);
void mind_get_memories(mind_memories_t *out);

/** Italian adjectives for the personality, e.g. "vivace, affettuoso". */
void mind_personality_text(char *out, size_t size);
/** Same as above, in Italian or English (display; the web page and diary stay Italian). */
void mind_personality_text_lang(char *out, size_t size, bool en);
const char *mind_stage_name_en(mind_stage_t stage);
const char *mind_stage_name(mind_stage_t stage);

/** Add a free-text line to the diary (Italian, ASCII, max 47 chars). Any task. */
void mind_diary_note(const char *text);
/** Changes whenever a diary line is added (lets a client know when to re-read the diary). */
uint16_t mind_diary_seq(void);
/** Copy the diary, newest first; returns the number of entries. */
int mind_diary(mind_diary_entry_t *out, int max);

/** A friend came near (first meeting or after away_s seconds, -1 unknown): needs and diary. */
void mind_friend(const char *name, bool first, int32_t away_s);

/** Played with a friend (joined its game, it joined ours, or passed the ball): needs and diary. */
void mind_played_with(const char *name, bool ball);
