#include "face.h"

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

static void tick_cb(lv_timer_t *t)
{
    (void)t;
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
