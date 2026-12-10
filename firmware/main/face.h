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

/** Pet colour (0xRRGGBB) for every expression but the heart eyes; LVGL lock needed. */
void face_set_color(uint32_t rgb);

typedef enum {
    FACE_SCENE_NONE = 0,
    FACE_SCENE_YAWN,        /* squint, big "O" mouth, eyes close and reopen */
    FACE_SCENE_STRETCH,     /* eyes squeezed shut, stretch up, pop open */
    FACE_SCENE_LOOK_AROUND, /* left, right, up, back */
    FACE_SCENE_FLY,         /* a fly wanders on screen, the eyes follow it */
    FACE_SCENE_DOZE,        /* eyelids sink, it jerks awake and looks around, twice */
    FACE_SCENE_DIZZY,       /* eyes roll in circles after playing, then a blink */
    FACE_SCENE_SNEEZE,      /* head back, squint, "ah..." then a sneeze with a droplet */
    FACE_SCENE_ROLL,        /* rolls off to the right and comes back from the left */
    FACE_SCENE_READ,        /* a book slides in, the eyes read line by line, a page turns */
    FACE_SCENE_FART,        /* strains, then a rainbow cloud and a "prrr" */
    FACE_SCENE_CONFETTI,    /* happy bouncing under falling confetti (milestones) */
    FACE_SCENE_HICCUP,      /* three hiccups, each a jolt and a "hic!" */
    FACE_SCENE_SHIVER,      /* cold: icy eyes trembling, chattering teeth, "brrr" */
    FACE_SCENE_DRINK,       /* sips from a glass with a straw, "slurp", then a "burp!" */
    FACE_SCENE_COUNT,
} face_scene_t;

/** Play a short scripted scene over the current (idle) face; any face_set_mood() aborts it.
 *  Call with the LVGL lock held. */
void face_play_scene(face_scene_t scene);

/** A scene is running (thread-safe read). */
bool face_scene_active(void);

uint32_t face_scene_duration_ms(face_scene_t scene);
const char *face_scene_name(face_scene_t scene);

/** "Z" bubbles rising while asleep. Call with the LVGL lock held. */
void face_set_zzz(bool on);

/** Show or hide the face (e.g. while the info screen is up). Call with the LVGL lock held. */
void face_set_visible(bool visible);
