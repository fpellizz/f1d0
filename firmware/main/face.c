#include "face.h"

#include <math.h>
#include <stdbool.h>

#include "display.h"

#define DISPLAY_CX       (DISPLAY_H_RES / 2)
#define DISPLAY_CY       (DISPLAY_V_RES / 2)

/*
 * Buddy face: two rounded-rectangle eyes, two black "eyelids" (thick slanted
 * lv_line strokes that cut the eyes for angry/sad/suspicious looks) and a mouth.
 * Lids are lines, not rotated objects: LVGL transforms need a full ARGB layer
 * buffer (~30 KB per lid) and starved the LVGL heap, hanging the LVGL task.
 *
 * Every animated quantity is a plain variable (size, gaze, blink, lids...).
 * lv_anim drives the variables and apply_layout() turns them into object
 * sizes/positions in one place, so blink, gaze and mood morphs never fight
 * over the same object property. Moving objects (instead of translating a
 * parent) lets LVGL invalidate both old and new areas: no stale stripes.
 *
 * All animation runs in the LVGL task; only face_create() and
 * face_set_mood() need the LVGL lock.
 */

#define EYE_SPACING      70     /* px from centre to each eye */
#define BLINK_MIN_H      6
#define BLINK_MS         90
#define MORPH_MS         260
#define LOOK_MS          420
#define TICK_MS          100
#define LID_LEN          110    /* lid stroke length, wider than the eyes */
#define LID_THICK        40     /* lid stroke width */
#define HEART_W          60     /* heart-eye canvas size */
#define HEART_H          54
#define HEART_SS         3      /* supersampling per axis for anti-aliasing */
#define BEAT_PX          5      /* heartbeat bounce */
#define BEAT_MS          320

typedef enum {
    MOUTH_NONE = 0,
    MOUTH_SMILE,
    MOUTH_FROWN,
    MOUTH_O,
} mouth_t;

typedef struct {
    int32_t w;
    int32_t h[2];           /* left, right eye height */
    int32_t radius;
    int32_t y;              /* vertical offset of the eyes */
    uint32_t color;
    mouth_t mouth;
    int32_t lid_angle;      /* degrees, left lid; right lid is mirrored. >0: inner side down */
    int32_t lid_drop[2];    /* px of eye covered from the top, per eye */
    bool blink;             /* blinking allowed */
    bool look;              /* random glances allowed */
    bool hearts;            /* replace eyes with heart sprites */
} mood_style_t;

#define FACE_PURPLE 0xB15CFF   /* main expression colour; only the heart eyes differ */

static const mood_style_t s_styles[FACE_MOOD_COUNT] = {
    [FACE_MOOD_IDLE] = {
        .w = 56, .h = {80, 80}, .radius = 18, .y = -6, .color = FACE_PURPLE,
        .blink = true, .look = true,
    },
    [FACE_MOOD_HAPPY] = {
        .w = 64, .h = {26, 26}, .radius = 13, .y = -22, .color = FACE_PURPLE,
        .mouth = MOUTH_SMILE, .blink = true, .look = true,
    },
    [FACE_MOOD_SURPRISED] = {
        .w = 72, .h = {72, 72}, .radius = LV_RADIUS_CIRCLE, .y = -14, .color = FACE_PURPLE,
        .mouth = MOUTH_O,
    },
    [FACE_MOOD_SLEEPY] = {
        .w = 60, .h = {8, 8}, .radius = 4, .y = 12, .color = FACE_PURPLE,
    },
    [FACE_MOOD_ANGRY] = {
        .w = 60, .h = {64, 64}, .radius = 14, .y = -2, .color = FACE_PURPLE,
        .lid_angle = 22, .lid_drop = {28, 28}, .blink = true,
    },
    [FACE_MOOD_SAD] = {
        .w = 54, .h = {62, 62}, .radius = 18, .y = -4, .color = FACE_PURPLE,
        .mouth = MOUTH_FROWN, .lid_angle = -20, .lid_drop = {24, 24}, .blink = true,
    },
    [FACE_MOOD_WINK] = {
        .w = 58, .h = {72, 8}, .radius = 18, .y = -10, .color = FACE_PURPLE,
        .mouth = MOUTH_SMILE,
    },
    [FACE_MOOD_SUSPICIOUS] = {
        .w = 62, .h = {64, 64}, .radius = 14, .y = -4, .color = FACE_PURPLE,
        .lid_drop = {38, 16}, .blink = true, .look = true,
    },
    [FACE_MOOD_LOVE] = {
        .w = 44, .h = {44, 44}, .radius = LV_RADIUS_CIRCLE, .y = -12, .color = 0xFF4F9A,
        .mouth = MOUTH_SMILE, .look = true, .hearts = true,
    },
};

static const char *const s_names[FACE_MOOD_COUNT] = {
    "idle", "happy", "surprised", "sleepy", "angry", "sad", "wink", "suspicious", "love",
};

/* ---- objects ---- */
static lv_obj_t *s_face;
static lv_obj_t *s_eye[2];
static lv_obj_t *s_lid[2];
static lv_obj_t *s_mouth;
static lv_obj_t *s_heart[2];
static lv_obj_t *s_fly;
static lv_obj_t *s_zzz[3];

/* Heart sprite, rendered once at boot, shared by both canvases (RGB565) */
static uint16_t s_heart_buf[HEART_W * HEART_H];

/* ---- animated state ---- */
static int32_t s_eye_w;
static int32_t s_eye_h[2];
static int32_t s_base_y;
static int32_t s_gaze_x;
static int32_t s_gaze_y;
static int32_t s_blink;         /* 0 = open, 1000 = closed */
static int32_t s_lid_angle;     /* degrees */
static int32_t s_lid_drop[2];
static int32_t s_mouth_y;
static int32_t s_beat;          /* heartbeat bounce, px */

static lv_point_precise_t s_lid_pts[2][2];   /* must outlive the lv_line objects */

static face_mood_t s_mood = FACE_MOOD_IDLE;
static uint32_t s_next_blink_ms;
static uint32_t s_next_look_ms;

/* ---- layout ---- */

static void apply_layout(void)
{
    for (int i = 0; i < 2; i++) {
        const int32_t dir = (i == 0) ? -1 : 1;
        const int32_t x = dir * EYE_SPACING + s_gaze_x;
        const int32_t y = s_base_y + s_gaze_y;

        int32_t h = s_eye_h[i] - (s_eye_h[i] * s_blink) / 1000;
        if (h < BLINK_MIN_H) {
            h = BLINK_MIN_H;
        }
        lv_obj_set_size(s_eye[i], s_eye_w, h);
        lv_obj_align(s_eye[i], LV_ALIGN_CENTER, x, y);

        /*
         * Lid: a thick stroke whose lower edge passes `drop` px below the open eye
         * top at the eye centre. Slope sign: inner side down for angle > 0.
         * Coordinates are in s_face space (origin top-left, full screen).
         */
        const int32_t cx = DISPLAY_CX + x;
        const int32_t edge = DISPLAY_CY + y - s_eye_h[i] / 2 - 2 + s_lid_drop[i];
        const float slope = -dir * lv_trigo_sin(s_lid_angle) / (float)lv_trigo_cos(s_lid_angle);
        const float cy = edge - LID_THICK / 2.0f / ((float)lv_trigo_cos(s_lid_angle) / LV_TRIGO_SIN_MAX);
        const float half = LID_LEN / 2.0f;

        lv_obj_invalidate(s_lid[i]);   /* old area: line geometry change may not cover it */
        s_lid_pts[i][0] = (lv_point_precise_t){cx - half, cy - slope * half};
        s_lid_pts[i][1] = (lv_point_precise_t){cx + half, cy + slope * half};
        lv_line_set_points(s_lid[i], s_lid_pts[i], 2);

        lv_obj_align(s_heart[i], LV_ALIGN_CENTER, x, y - s_beat);
    }
    lv_obj_align(s_mouth, LV_ALIGN_CENTER, s_gaze_x, s_mouth_y + s_gaze_y);

}

/* var points to one of the state variables above */
static void exec_var(void *var, int32_t v)
{
    *(int32_t *)var = v;
    apply_layout();
}

static void animate(int32_t *var, int32_t to, uint32_t ms, uint32_t playback_ms)
{
    lv_anim_delete(var, exec_var);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, var);
    lv_anim_set_exec_cb(&a, exec_var);
    lv_anim_set_values(&a, *var, to);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
    if (playback_ms) {
        lv_anim_set_playback_duration(&a, playback_ms);
    }
    lv_anim_start(&a);
}

static void set_mouth(const mood_style_t *st)
{
    if (st->mouth == MOUTH_NONE) {
        lv_obj_add_flag(s_mouth, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_set_style_arc_color(s_mouth, lv_color_hex(st->color), LV_PART_INDICATOR);
    switch (st->mouth) {
    case MOUTH_SMILE:   /* lower arc: 0 deg = 3 o'clock, clockwise */
        lv_obj_set_size(s_mouth, 56, 56);
        lv_arc_set_angles(s_mouth, 20, 160);
        s_mouth_y = 18;
        break;
    case MOUTH_FROWN:   /* upper arc of a circle placed lower */
        lv_obj_set_size(s_mouth, 56, 56);
        lv_arc_set_angles(s_mouth, 200, 340);
        s_mouth_y = 62;
        break;
    case MOUTH_O:
    default:
        lv_obj_set_size(s_mouth, 24, 24);
        lv_arc_set_angles(s_mouth, 0, 360);
        s_mouth_y = 52;
        break;
    }
    lv_obj_remove_flag(s_mouth, LV_OBJ_FLAG_HIDDEN);
}

/* ---- heart eyes ---- */

/* Rasterise the implicit heart (x^2 + y^2 - 1)^3 - x^2 y^3 <= 0 with supersampling. */
static void render_heart(lv_obj_t *canvas, uint32_t rgb)
{
    const lv_color_t fg = lv_color_hex(rgb);
    const lv_color_t bg = lv_color_black();
    const int samples = HEART_SS * HEART_SS;

    for (int py = 0; py < HEART_H; py++) {
        for (int px = 0; px < HEART_W; px++) {
            int hits = 0;
            for (int sy = 0; sy < HEART_SS; sy++) {
                for (int sx = 0; sx < HEART_SS; sx++) {
                    /* heart spans x in [-1.14, 1.14], y in [-1, 1.25]; y axis points up */
                    const float fx = ((px + (sx + 0.5f) / HEART_SS) / HEART_W - 0.5f) * 2.5f;
                    const float fy = -((py + (sy + 0.5f) / HEART_SS) / HEART_H - 0.5f) * 2.5f + 0.125f;
                    const float a = fx * fx + fy * fy - 1.0f;
                    if (a * a * a - fx * fx * fy * fy * fy <= 0.0f) {
                        hits++;
                    }
                }
            }
            const lv_opa_t mix = (lv_opa_t)((hits * 255) / samples);
            lv_canvas_set_px(canvas, px, py, lv_color_mix(fg, bg, mix), LV_OPA_COVER);
        }
    }
}

static void beat_cb(void *var, int32_t v)
{
    exec_var(var, v);
}

static void set_hearts(bool on)
{
    for (int i = 0; i < 2; i++) {
        if (on) {
            lv_obj_add_flag(s_eye[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_remove_flag(s_heart[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_remove_flag(s_eye[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_heart[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
    lv_anim_delete(&s_beat, beat_cb);
    s_beat = 0;
    if (on) {
        /* double-thump heartbeat: up, down, short pause, repeat */
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, &s_beat);
        lv_anim_set_exec_cb(&a, beat_cb);
        lv_anim_set_values(&a, 0, BEAT_PX);
        lv_anim_set_duration(&a, BEAT_MS / 2);
        lv_anim_set_playback_duration(&a, BEAT_MS / 2);
        lv_anim_set_repeat_delay(&a, 500);
        lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
        lv_anim_start(&a);
    }
}

/* ---- behaviours ---- */

static void blink(void)
{
    animate(&s_blink, 1000, BLINK_MS, BLINK_MS);
}

static void glance(void)
{
    animate(&s_gaze_x, lv_rand(0, 48) - 24, LOOK_MS, 0);
    animate(&s_gaze_y, lv_rand(0, 24) - 12, LOOK_MS, 0);
}

static volatile face_scene_t s_scene;

static void tick_cb(lv_timer_t *t)
{
    (void)t;
    if (s_scene != FACE_SCENE_NONE) {
        return;
    }
    const uint32_t now = lv_tick_get();
    const mood_style_t *st = &s_styles[s_mood];

    if (st->blink && (int32_t)(now - s_next_blink_ms) >= 0) {
        blink();
        /* occasional double blink */
        s_next_blink_ms = now + (lv_rand(0, 9) == 0 ? 2 * BLINK_MS + 120 : lv_rand(2000, 6000));
    }
    if (st->look && (int32_t)(now - s_next_look_ms) >= 0) {
        glance();
        s_next_look_ms = now + lv_rand(1500, 4500);
    }
}


/* ---- scenes ----
 * A scene is a function of the elapsed time that writes the animated state directly,
 * run by an LVGL timer. Running lv_anims on the same variables are deleted first;
 * at the end the current mood style is morphed back in.
 */

#define SCENE_TICK_MS 30

static lv_timer_t *s_scene_timer;
static uint32_t s_scene_t0;
static int32_t s_mouth_size;            /* "O" mouth diameter during a yawn */

static const uint32_t s_scene_ms[FACE_SCENE_COUNT] = {
    [FACE_SCENE_YAWN] = 2600,
    [FACE_SCENE_STRETCH] = 2300,
    [FACE_SCENE_LOOK_AROUND] = 3200,
    [FACE_SCENE_FLY] = 7000,
    [FACE_SCENE_DOZE] = 4600,
    [FACE_SCENE_DIZZY] = 2800,
    [FACE_SCENE_SNEEZE] = 2600,
};
static const char *const s_scene_names[FACE_SCENE_COUNT] = {
    "none", "yawn", "stretch", "look_around", "fly", "doze", "dizzy", "sneeze",
};

/* value of a segment [t0,t1] going a -> b, eased; outside: clamped */
static int32_t seg(uint32_t t, uint32_t t0, uint32_t t1, int32_t a, int32_t b)
{
    if (t <= t0) {
        return a;
    }
    if (t >= t1) {
        return b;
    }
    const int32_t p = (int32_t)((t - t0) * 1024 / (t1 - t0));
    const int32_t e = lv_anim_path_ease_in_out(&(lv_anim_t){.start_value = 0, .end_value = 1024,
                                                            .act_time = p, .duration = 1024});
    return a + (b - a) * e / 1024;
}

static int32_t clamp32(int32_t v, int32_t lo, int32_t hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static void stop_state_anims(void)
{
    int32_t *vars[] = {&s_eye_w, &s_eye_h[0], &s_eye_h[1], &s_base_y, &s_gaze_x, &s_gaze_y,
                       &s_blink, &s_lid_drop[0], &s_lid_drop[1], &s_lid_angle};
    for (size_t i = 0; i < sizeof(vars) / sizeof(vars[0]); i++) {
        lv_anim_delete(vars[i], exec_var);
    }
}

/* round "O" mouth of the given diameter (hidden when tiny), as in the yawn */
static void o_mouth(int32_t size, uint32_t color)
{
    if (size > 2) {
        lv_obj_set_size(s_mouth, size, size * 5 / 4);
        lv_arc_set_angles(s_mouth, 0, 360);
        lv_obj_set_style_arc_color(s_mouth, lv_color_hex(color), LV_PART_INDICATOR);
        s_mouth_y = 40 + size / 4;
        lv_obj_remove_flag(s_mouth, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_mouth, LV_OBJ_FLAG_HIDDEN);
    }
}

/* the small round object: a fly (grey) or a droplet (light blue) */
static void small_dot(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color)
{
    lv_obj_set_style_bg_color(s_fly, lv_color_hex(color), 0);
    lv_obj_set_size(s_fly, w, h);
    lv_obj_align(s_fly, LV_ALIGN_CENTER, x, y);
    lv_obj_remove_flag(s_fly, LV_OBJ_FLAG_HIDDEN);
}

static void scene_frame(uint32_t t)
{
    const mood_style_t *st = &s_styles[s_mood];
    const int32_t w0 = st->w, h0 = st->h[0], y0 = st->y;

    switch (s_scene) {
    case FACE_SCENE_YAWN: {
        int32_t h = t < 1500 ? seg(t, 0, 600, h0, h0 * 45 / 100) : seg(t, 1500, 1900, h0 * 45 / 100, 10);
        if (t >= 2100) {
            h = seg(t, 2100, 2500, 10, h0);
        }
        s_eye_h[0] = s_eye_h[1] = h;
        s_base_y = seg(t, 0, 600, y0, y0 - 8);
        if (t >= 2100) {
            s_base_y = seg(t, 2100, 2500, y0 - 8, y0);
        }
        s_mouth_size = t < 1700 ? seg(t, 200, 900, 8, 44) : seg(t, 1700, 2200, 44, 0);
        o_mouth(s_mouth_size, st->color);
        break;
    }
    case FACE_SCENE_STRETCH: {
        int32_t h = seg(t, 0, 350, h0, 12);
        if (t >= 1600) {
            h = t < 1950 ? seg(t, 1600, 1950, 12, h0 * 115 / 100) : seg(t, 1950, 2250, h0 * 115 / 100, h0);
        }
        s_eye_h[0] = s_eye_h[1] = h;
        int32_t w = seg(t, 0, 350, w0, w0 * 13 / 10);
        if (t >= 400) {
            w = t < 1200 ? seg(t, 400, 1200, w0 * 13 / 10, w0 * 8 / 10) : seg(t, 1200, 1600, w0 * 8 / 10, w0);
        }
        s_eye_w = w;
        int32_t y = seg(t, 0, 350, y0, y0 + 10);
        if (t >= 400) {
            y = t < 1200 ? seg(t, 400, 1200, y0 + 10, y0 - 28) : seg(t, 1200, 1600, y0 - 28, y0);
        }
        s_base_y = y;
        break;
    }
    case FACE_SCENE_LOOK_AROUND: {
        int32_t x = 0, y = 0;
        if (t < 1000) {
            x = seg(t, 0, 400, 0, -40);
        } else if (t < 2200) {
            x = seg(t, 1000, 1500, -40, 40);
        } else {
            x = seg(t, 2200, 2600, 40, 0);
            y = t < 2800 ? seg(t, 2200, 2600, 0, -16) : seg(t, 2800, 3150, -16, 0);
        }
        s_gaze_x = x;
        s_gaze_y = y;
        /* curious blink in the middle */
        s_blink = (t > 1700 && t < 1880) ? seg(t, 1700, 1790, 0, 1000) - seg(t, 1790, 1880, 0, 1000) : 0;
        break;
    }
    case FACE_SCENE_FLY: {
        const float ft = t / 1000.0f;
        float fx = 105.0f * sinf(ft * 2.7f) * cosf(ft * 1.1f);
        float fy = -38.0f + 26.0f * sinf(ft * 3.9f);
        if (t < 900) {                          /* flies in from the right */
            fx += (900 - t) * 0.25f;
        } else if (t > 6000) {                  /* and leaves to the top left */
            fx -= (t - 6000) * 0.3f;
            fy -= (t - 6000) * 0.12f;
        }
        const int32_t wing = (t / 60) % 2 ? 9 : 6;   /* buzzing */
        small_dot((int32_t)fx, (int32_t)fy, wing, 6, 0xD8D8D8);
        s_gaze_x = clamp32((int32_t)(fx * 0.28f), -32, 32);
        s_gaze_y = clamp32((int32_t)((fy - s_base_y) * 0.3f), -18, 14);
        break;
    }
    case FACE_SCENE_DOZE: {
        /* two rounds of: eyelids sink slowly and the head droops, then a jerk awake */
        const uint32_t r = t < 2300 ? t : t - 2300;    /* time inside the round */
        const int32_t low = t < 2300 ? 14 : 10;         /* the second time it goes deeper */
        int32_t h, y;
        if (r < 1400) {
            h = seg(r, 0, 1400, h0, low);
            y = seg(r, 0, 1400, y0, y0 + 10);
        } else if (r < 1550) {                          /* jerk: eyes wide, head up */
            h = seg(r, 1400, 1550, low, h0 * 115 / 100);
            y = seg(r, 1400, 1550, y0 + 10, y0 - 6);
        } else {
            h = seg(r, 1700, 2200, h0 * 115 / 100, h0);
            y = seg(r, 1700, 2200, y0 - 6, y0);
        }
        s_eye_h[0] = s_eye_h[1] = h;
        s_base_y = y;
        /* after each jerk: a quick "did anyone see that?" glance */
        s_gaze_x = r < 1550 ? 0 : r < 1800 ? seg(r, 1550, 1700, 0, -22) : seg(r, 1800, 2050, -22, 22);
        if (r >= 2050) {
            s_gaze_x = seg(r, 2050, 2250, 22, 0);
        }
        break;
    }
    case FACE_SCENE_DIZZY: {
        /* eyes roll in circles, the two eyes squash out of phase, a wobbly "o" mouth */
        const float ft = t / 1000.0f;
        const float fade = t < 2000 ? 1.0f : t < 2400 ? (2400 - t) / 400.0f : 0.0f;
        s_gaze_x = (int32_t)(16.0f * fade * cosf(ft * 9.0f));
        s_gaze_y = (int32_t)(11.0f * fade * sinf(ft * 9.0f));
        const float sq = 0.16f * fade * sinf(ft * 7.0f);
        s_eye_h[0] = (int32_t)(h0 * (0.86f + sq));
        s_eye_h[1] = (int32_t)(h0 * (0.86f - sq));
        if (t >= 2400) {
            s_eye_h[0] = s_eye_h[1] = seg(t, 2400, 2700, h0 * 86 / 100, h0);
        }
        o_mouth(t < 2300 ? 14 + (int32_t)(4.0f * sinf(ft * 11.0f)) : 0, st->color);
        /* "phew": a blink at the end */
        s_blink = (t > 2450 && t < 2650) ? seg(t, 2450, 2550, 0, 1000) - seg(t, 2550, 2650, 0, 1000) : 0;
        break;
    }
    case FACE_SCENE_SNEEZE: {
        /* "ah... ah...": head back, eyes narrowing, mouth opening; then "CHOO": a jerk forward */
        int32_t h, y, m;
        if (t < 900) {
            h = seg(t, 0, 900, h0, h0 * 45 / 100);
            y = seg(t, 0, 900, y0, y0 - 16);
            m = seg(t, 100, 900, 4, 18) + ((t / 120) % 2 ? 2 : 0);   /* trembling */
        } else if (t < 1050) {
            h = seg(t, 900, 1050, h0 * 45 / 100, 8);
            y = seg(t, 900, 1050, y0 - 16, y0 + 16);
            m = 30;
        } else {
            h = seg(t, 1500, 1900, 8, h0);
            y = seg(t, 1300, 1900, y0 + 16, y0);
            m = seg(t, 1050, 1300, 30, 0);
        }
        s_eye_h[0] = s_eye_h[1] = h;
        s_base_y = y;
        o_mouth(m, st->color);
        if (t >= 1000 && t < 1800) {                  /* a droplet flies off to the lower right */
            const float dt = (t - 1000) / 1000.0f;
            small_dot((int32_t)(18.0f + 160.0f * dt), (int32_t)(s_base_y + 44 - 50.0f * dt + 150.0f * dt * dt), 7, 9,
                      0x8FD3FF);
        } else {
            lv_obj_add_flag(s_fly, LV_OBJ_FLAG_HIDDEN);
        }
        /* a relieved blink */
        s_blink = (t > 2150 && t < 2350) ? seg(t, 2150, 2250, 0, 1000) - seg(t, 2250, 2350, 0, 1000) : 0;
        break;
    }
    default:
        break;
    }
    apply_layout();
}

static void scene_stop(void)
{
    if (s_scene == FACE_SCENE_NONE) {
        return;
    }
    s_scene = FACE_SCENE_NONE;
    if (s_scene_timer) {
        lv_timer_pause(s_scene_timer);
    }
    lv_obj_add_flag(s_fly, LV_OBJ_FLAG_HIDDEN);
    s_blink = 0;
}

static void restore_mood(void);

static void scene_cb(lv_timer_t *timer)
{
    (void)timer;
    if (s_scene == FACE_SCENE_NONE) {
        return;
    }
    const uint32_t t = lv_tick_elaps(s_scene_t0);
    if (t >= s_scene_ms[s_scene]) {
        scene_stop();
        restore_mood();
        return;
    }
    scene_frame(t);
}

/* ---- public API ---- */

void face_create(lv_obj_t *parent)
{
    lv_obj_set_style_bg_color(parent, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);

    s_face = lv_obj_create(parent);
    lv_obj_remove_style_all(s_face);
    lv_obj_set_size(s_face, LV_PCT(100), LV_PCT(100));
    lv_obj_center(s_face);
    lv_obj_remove_flag(s_face, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

    const mood_style_t *st = &s_styles[s_mood];

    for (int i = 0; i < 2; i++) {
        s_eye[i] = lv_obj_create(s_face);
        lv_obj_remove_style_all(s_eye[i]);
        lv_obj_set_style_bg_opa(s_eye[i], LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(s_eye[i], lv_color_hex(st->color), 0);
        lv_obj_set_style_radius(s_eye[i], st->radius, 0);
    }
    /* Lids are created after the eyes so they draw on top of them */
    for (int i = 0; i < 2; i++) {
        s_lid[i] = lv_line_create(s_face);
        lv_obj_set_pos(s_lid[i], 0, 0);
        lv_obj_set_style_line_width(s_lid[i], LID_THICK, 0);
        lv_obj_set_style_line_color(s_lid[i], lv_color_black(), 0);
        lv_obj_set_style_line_rounded(s_lid[i], false, 0);
    }

    s_mouth = lv_arc_create(s_face);
    lv_arc_set_bg_angles(s_mouth, 0, 360);
    lv_obj_remove_style(s_mouth, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(s_mouth, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_opa(s_mouth, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_mouth, 6, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(s_mouth, true, LV_PART_INDICATOR);

    for (int i = 0; i < 2; i++) {
        s_heart[i] = lv_canvas_create(s_face);
        lv_canvas_set_buffer(s_heart[i], s_heart_buf, HEART_W, HEART_H, LV_COLOR_FORMAT_RGB565);
        lv_obj_add_flag(s_heart[i], LV_OBJ_FLAG_HIDDEN);
    }
    render_heart(s_heart[0], s_styles[FACE_MOOD_LOVE].color);   /* buffer is shared */

    s_fly = lv_obj_create(s_face);
    lv_obj_remove_style_all(s_fly);
    lv_obj_set_style_bg_opa(s_fly, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_fly, lv_color_hex(0xD8D8D8), 0);
    lv_obj_set_style_radius(s_fly, LV_RADIUS_CIRCLE, 0);
    lv_obj_add_flag(s_fly, LV_OBJ_FLAG_HIDDEN);

    for (int i = 0; i < 3; i++) {
        s_zzz[i] = lv_label_create(s_face);
        lv_label_set_text(s_zzz[i], i == 2 ? "Z" : "z");
        lv_obj_set_style_text_font(s_zzz[i], i == 2 ? &lv_font_montserrat_28 : &lv_font_montserrat_20, 0);
        lv_obj_set_style_text_color(s_zzz[i], lv_color_hex(FACE_PURPLE), 0);
        lv_obj_add_flag(s_zzz[i], LV_OBJ_FLAG_HIDDEN);
    }
    s_scene_timer = lv_timer_create(scene_cb, SCENE_TICK_MS, NULL);
    lv_timer_pause(s_scene_timer);

    s_eye_w = st->w;
    s_eye_h[0] = st->h[0];
    s_eye_h[1] = st->h[1];
    s_base_y = st->y;
    s_lid_angle = st->lid_angle;
    s_lid_drop[0] = st->lid_drop[0];
    s_lid_drop[1] = st->lid_drop[1];
    set_mouth(st);
    apply_layout();

    const uint32_t now = lv_tick_get();
    s_next_blink_ms = now + 1500;
    s_next_look_ms = now + 2500;
    lv_timer_create(tick_cb, TICK_MS, NULL);
}

void face_set_mood(face_mood_t mood)
{
    if (mood >= FACE_MOOD_COUNT || !s_face) {
        return;
    }
    scene_stop();
    const mood_style_t *to = &s_styles[mood];
    const bool hearts_changed = to->hearts != s_styles[s_mood].hearts;
    s_mood = mood;

    for (int i = 0; i < 2; i++) {
        lv_obj_set_style_bg_color(s_eye[i], lv_color_hex(to->color), 0);
        lv_obj_set_style_radius(s_eye[i], to->radius, 0);
        animate(&s_eye_h[i], to->h[i], MORPH_MS, 0);
        animate(&s_lid_drop[i], to->lid_drop[i], MORPH_MS, 0);
    }
    animate(&s_eye_w, to->w, MORPH_MS, 0);
    animate(&s_base_y, to->y, MORPH_MS, 0);
    animate(&s_lid_angle, to->lid_angle, MORPH_MS, 0);
    set_mouth(to);
    if (hearts_changed) {
        set_hearts(to->hearts);
    }

    if (!to->look) {
        /* settle the gaze back to centre */
        animate(&s_gaze_x, 0, LOOK_MS, 0);
        animate(&s_gaze_y, 0, LOOK_MS, 0);
    }
    apply_layout();
}

const char *face_mood_name(face_mood_t mood)
{
    return mood < FACE_MOOD_COUNT ? s_names[mood] : "?";
}

uint32_t face_mood_color(face_mood_t mood)
{
    return mood < FACE_MOOD_COUNT ? s_styles[mood].color : 0;
}

void face_set_visible(bool visible)
{
    if (!s_face) {
        return;
    }
    if (visible) {
        lv_obj_remove_flag(s_face, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_face, LV_OBJ_FLAG_HIDDEN);
    }
}

static void restore_mood(void)
{
    face_set_mood(s_mood);      /* morphs every animated quantity back to the mood style */
}

void face_play_scene(face_scene_t scene)
{
    if (!s_face || scene <= FACE_SCENE_NONE || scene >= FACE_SCENE_COUNT) {
        return;
    }
    scene_stop();
    stop_state_anims();
    s_scene = scene;
    s_scene_t0 = lv_tick_get();
    lv_timer_resume(s_scene_timer);
    scene_frame(0);
}

bool face_scene_active(void)
{
    return s_scene != FACE_SCENE_NONE;
}

uint32_t face_scene_duration_ms(face_scene_t scene)
{
    return scene > FACE_SCENE_NONE && scene < FACE_SCENE_COUNT ? s_scene_ms[scene] : 0;
}

const char *face_scene_name(face_scene_t scene)
{
    return scene < FACE_SCENE_COUNT ? s_scene_names[scene] : "?";
}

/* ---- sleep "Z"s: each rises up-right from above the right eye and fades, staggered ---- */

#define ZZZ_MS 3600

static void zzz_cb(void *obj, int32_t v)
{
    /* v: 0..1000 progress */
    lv_obj_align((lv_obj_t *)obj, LV_ALIGN_CENTER, EYE_SPACING + 30 + v * 40 / 1000, s_base_y - 30 - v * 50 / 1000);
    const int32_t opa = v < 200 ? v * 255 / 200 : (1000 - v) * 255 / 800;
    lv_obj_set_style_text_opa((lv_obj_t *)obj, (lv_opa_t)opa, 0);
}

void face_set_zzz(bool on)
{
    if (!s_face) {
        return;
    }
    for (int i = 0; i < 3; i++) {
        lv_anim_delete(s_zzz[i], zzz_cb);
        if (!on) {
            lv_obj_add_flag(s_zzz[i], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_set_style_text_opa(s_zzz[i], LV_OPA_TRANSP, 0);
        lv_obj_remove_flag(s_zzz[i], LV_OBJ_FLAG_HIDDEN);
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, s_zzz[i]);
        lv_anim_set_exec_cb(&a, zzz_cb);
        lv_anim_set_values(&a, 0, 1000);
        lv_anim_set_duration(&a, ZZZ_MS);
        lv_anim_set_delay(&a, i * ZZZ_MS / 3);
        lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
        lv_anim_set_path_cb(&a, lv_anim_path_linear);
        lv_anim_start(&a);
    }
}

