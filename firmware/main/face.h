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
    FACE_SCENE_CUCKOO,      /* peek-a-boo: eyes duck out of view, tease, pop up with "cucu'!" */
    FACE_SCENE_BUBBLE,      /* blows a soap bubble, watches it float up wobbling, it pops */
    FACE_SCENE_PEEK,        /* glances at the BOOT button, "?", then looks back hopefully */
    /* phone notifications: queued by notify.c, never random, never copied by friends */
    FACE_SCENE_NOTIFY_MAIL,     /* the eyes become two envelopes (white, red flap, coloured edges) */
    FACE_SCENE_NOTIFY_MESSAGE,  /* the eyes become two chat bubbles with "typing" dots */
    FACE_SCENE_NOTIFY_CALL,     /* eyes jitter, a handset shakes, ring waves; lasts until stopped (20 s max) */
    FACE_SCENE_BALL,        /* one leg of a ball game with a friend: see face_ball_setup() */
    FACE_SCENE_COUNT,
} face_scene_t;

/** True for the notification scenes: they are not part of the surprise / idle / friend pools. */
static inline bool face_scene_is_notification(face_scene_t s)
{
    return s >= FACE_SCENE_NOTIFY_MAIL && s <= FACE_SCENE_NOTIFY_CALL;
}

/** Small caption (ASCII, e.g. sender and "x3") drawn at the bottom during the next notification
 *  scene; empty or NULL = none. Call before face_play_scene(), LVGL lock held. */
void face_set_notify_text(const char *text);

/** App a notification comes from: picks the icon the eyes turn into (evocative shapes in the
 *  app's colours, not the logos). GENERIC = the plain envelope / chat bubble of the scene. */
typedef enum {
    FACE_NOTE_GENERIC = 0,
    FACE_NOTE_GMAIL,        /* white envelope, red / blue / green / yellow edges */
    FACE_NOTE_OUTLOOK,      /* blue envelope with a white ring */
    FACE_NOTE_SMS,          /* blue chat bubble, white typing dots */
    FACE_NOTE_WHATSAPP,     /* round green bubble with a white handset */
    FACE_NOTE_TELEGRAM,     /* light-blue disc with a white paper plane */
    FACE_NOTE_INSTAGRAM,    /* purple / pink / orange rounded square with a lens and a flash */
    FACE_NOTE_MESSENGER,    /* blue round bubble with a white zigzag */
    FACE_NOTE_FACEBOOK,     /* blue rounded square with a white "f" stroke */
    FACE_NOTE_SIGNAL,       /* blue disc with a white round bubble */
    FACE_NOTE_COUNT,
} face_note_app_t;

/** Icon of the next notification scene (mail / message: the icon replaces the envelope or the
 *  bubble; call: the handset takes the app colour). Call before face_play_scene(), LVGL lock held. */
void face_set_notify_app(face_note_app_t app);

/** Main colour of the app's icon (0xRRGGBB), 0 for GENERIC / unknown. */
uint32_t face_note_app_color(face_note_app_t app);

/** Play a short scripted scene over the current (idle) face; any face_set_mood() aborts it.
 *  Call with the LVGL lock held. */
void face_play_scene(face_scene_t scene);

/** Next FACE_SCENE_BALL leg: the ball comes in from `from` (-1 left, +1 right, 0 = dropped
 *  from above) and leaves towards `to` (-1 left, +1 right, 0 = caught: it bounces to a stop).
 *  It is off screen FACE_BALL_EXIT_MS after the start. Call with the LVGL lock held. */
void face_ball_setup(int from, int to);
#define FACE_BALL_EXIT_MS 3700

/** Scene running now, FACE_SCENE_NONE if none (thread-safe read). */
face_scene_t face_scene_current(void);

/** A scene is running (thread-safe read). */
bool face_scene_active(void);

uint32_t face_scene_duration_ms(face_scene_t scene);
const char *face_scene_name(face_scene_t scene);

/** "Z" bubbles rising while asleep. Call with the LVGL lock held. */
void face_set_zzz(bool on);

/** Show or hide the face (e.g. while the info screen is up). Call with the LVGL lock held. */
void face_set_visible(bool visible);
