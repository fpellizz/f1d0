#pragma once

#include "lvgl.h"

typedef enum {
    FACE_MOOD_IDLE = 0,
    FACE_MOOD_HAPPY,
    FACE_MOOD_SURPRISED,
    FACE_MOOD_SLEEPY,
    FACE_MOOD_ANGRY,
    FACE_MOOD_SAD,
    FACE_MOOD_WINK,
    FACE_MOOD_SUSPICIOUS,
    FACE_MOOD_LOVE,
    FACE_MOOD_COUNT,
} face_mood_t;

/** Build the face on `parent`. Call with the LVGL lock held. */
void face_create(lv_obj_t *parent);

/** Animate to a new mood. Call with the LVGL lock held. */
void face_set_mood(face_mood_t mood);

const char *face_mood_name(face_mood_t mood);

/** Main colour of a mood as 0xRRGGBB (e.g. to tint the RGB LED). */
uint32_t face_mood_color(face_mood_t mood);

/** Show or hide the face (e.g. while the info screen is up). Call with the LVGL lock held. */
void face_set_visible(bool visible);
