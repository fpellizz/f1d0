#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "face.h"

/* Hooks into the behaviour loop (main.c), callable from any task. */

typedef struct {
    face_mood_t mood;       /* mood currently shown */
    bool asleep;
    bool manual;            /* mood forced from the web page */
    bool info_shown;        /* info screen (clock/weather) visible */
} app_status_t;

/** Force a mood for `ms` milliseconds (0 = until auto). FACE_MOOD_COUNT = back to auto. */
void app_set_manual_mood(face_mood_t mood, uint32_t ms);

/** Show the info screen for `ms` milliseconds. */
void app_show_info(uint32_t ms);

void app_get_status(app_status_t *out);

/** Act as if the button was used (BUTTON_SHORT = pet, BUTTON_DOUBLE = play), e.g. from the web page. */
void app_poke(int button_event);

/** Play a face scene now (if awake and idle), e.g. from the web page. */
void app_play_scene(face_scene_t scene);
