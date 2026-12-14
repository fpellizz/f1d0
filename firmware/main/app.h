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
    bool manual_timed;      /* the forced mood has an expiry (false = until "auto") */
    bool night;             /* inside the night window */
    bool panel;             /* a full-screen panel (stats, QR, update, pairing code) is shown */
} app_status_t;

/** Force a mood for `ms` milliseconds (0 = until auto). FACE_MOOD_COUNT = back to auto. */
void app_set_manual_mood(face_mood_t mood, uint32_t ms);

/** Show the info screen for `ms` milliseconds. */
void app_show_info(uint32_t ms);

void app_get_status(app_status_t *out);

/** Act as if the button was used (BUTTON_SHORT = pet, BUTTON_DOUBLE = play), e.g. from the web page. */
void app_poke(int button_event);

/** "Where are you?": a surprised face and a blinking LED for a few seconds (companion app). */
void app_find(void);

/** Show the companion-app pairing QR code now (opens the BLE pairing window). */
void app_show_pair_qr(void);

/** Play a face scene now (if awake and idle), e.g. from the web page. */
void app_play_scene(face_scene_t scene);
