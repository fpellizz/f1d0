#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include "esp_err.h"
#include "face.h"
#include "weather.h"

/*
 * F1d0's inner life: three needs (0-100) that drift over time and with what happens,
 * saved to NVS so they survive reboots and power-offs. The behaviour loop feeds it
 * inputs and events; it suggests moods and when to nap, and keeps a short diary.
 */

typedef enum {
    MIND_EV_PET = 0,        /* short press / web "accarezza" */
    MIND_EV_PLAY,           /* double press / web "gioca" */
    MIND_EV_ARRIVAL,        /* phone came back */
    MIND_EV_LEFT,           /* phone went away */
    MIND_EV_WOKE,           /* woke up (morning, nap over, button) */
    MIND_EV_NIGHT,          /* went to sleep for the night */
    MIND_EV_NAP,            /* tired: daytime nap */
    MIND_EV_ALONE,          /* nobody around: dozed off */
    MIND_EV_WEATHER,        /* weather changed (novelty) */
    MIND_EV_FLY,            /* chased a fly (scene) */
    MIND_EV_COUNT,
} mind_event_t;

typedef struct {
    float energy;           /* 0 exhausted .. 100 rested */
    float affection;        /* 0 lonely .. 100 cuddled */
    float fun;              /* 0 bored .. 100 entertained */
    uint32_t age_days;      /* since first boot with a synced clock */
    bool napping;
} mind_state_t;

typedef struct {
    time_t t;               /* 0 if the clock was not synced yet */
    char text[48];
} mind_diary_entry_t;

#define MIND_DIARY_LEN 24

/** Load the saved state. Needs settings_init() (NVS). */
esp_err_t mind_init(void);

/** Advance the needs; call from the behaviour loop (any rate). */
void mind_tick(bool asleep, bool company, bool clock_synced);

/** Something happened. `arg` is event specific (MIND_EV_ARRIVAL: seconds away; MIND_EV_WEATHER: kind). */
void mind_event(mind_event_t ev, int32_t arg);

/** Mood for an idle fidget, from the needs (and the weather). */
face_mood_t mind_pick_mood(const weather_t *w);

/** Scene for an idle moment, or FACE_SCENE_NONE to show a mood instead. */
face_scene_t mind_pick_scene(void);

/** Daytime nap wanted (very tired) / nap can end (rested). */
bool mind_wants_nap(void);
bool mind_nap_over(void);
void mind_set_napping(bool napping);

void mind_get(mind_state_t *out);

/** Copy the diary, newest first; returns the number of entries. */
int mind_diary(mind_diary_entry_t *out, int max);
