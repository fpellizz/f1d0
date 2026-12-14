#include "face.h"

#include <math.h>
#include <stdbool.h>
#include <stdio.h>

#include "display.h"
#include "esp_random.h"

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
#define ICY              0x9FB4FF   /* shiver: eye colour */
#define RAINBOW_IN       120    /* fart cloud: radii of the rainbow seen through it */
#define RAINBOW_BAND     15
#define RAINBOW_OUT      (RAINBOW_IN + 6 * RAINBOW_BAND)
#define RAINBOW_DY       158    /* its centre, below the cloud origin */
enum { BOOK_COVER, BOOK_PAGES, BOOK_SPINE, BOOK_TITLE, BOOK_TITLE2, BOOK_TURN, BOOK_PARTS };
/* drink scene: a glass at the bottom right, a bendy straw up to the mouth */
enum { GLASS_STRAW, GLASS_SIP, GLASS_SHINE, GLASS_CUP, GLASS_LINES };
#define GLASS_X          120    /* centre, from the screen centre */
#define GLASS_TOP        22
#define GLASS_BOT        82
#define GLASS_HALF       22     /* half width, wall axis */
#define DRINK_MX         10     /* mouth position while drinking (gaze_x, mouth y) */
#define DRINK_MY         46
#define DRINK_COLOR      0xFF9F1C
#define PEEK_DIR         (-1)   /* peek scene: side of the BOOT button on screen (-1 left, +1 right); TODO: check on the board */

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

#define FACE_PURPLE 0xB15CFF   /* default pet colour, marks the styles that use it; only the heart eyes differ */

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

static uint32_t s_pet_color = FACE_PURPLE;   /* chosen on the web page */

/* the colour of a style: the pet colour, unless the style has its own (heart eyes) */
static uint32_t col(const mood_style_t *st)
{
    return st->color == FACE_PURPLE ? s_pet_color : st->color;
}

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
static lv_obj_t *s_book[BOOK_PARTS];  /* thick lines: the book is seen from the back, tilted */
static lv_obj_t *s_puff[18];    /* cloud: 6 white circles (rim), 6 black (inside), 6 rainbow-filled */
static lv_grad_dsc_t s_puff_grad[6];
static lv_obj_t *s_word;        /* "prrr", "hic!", "brrr", "slurp", "burp!" */
static lv_obj_t *s_glass[GLASS_LINES];
static lv_obj_t *s_drink;       /* the drink inside the glass */
static lv_obj_t *s_bubble;      /* bubble scene: thin-bordered circle, with a small shine as its child */
static lv_obj_t *s_bshine;
static lv_point_precise_t s_glass_pts[GLASS_LINES][4];
/* notification scenes (mail / message / call): a small pool of hidden objects shared by all three */
#define NOTE_LINES 8
#define NOTE_DOTS  6
static lv_obj_t *s_nline[NOTE_LINES];
static lv_point_precise_t s_nline_pts[NOTE_LINES][5];
static lv_obj_t *s_ndot[NOTE_DOTS];
static lv_obj_t *s_nlbl;                /* caption: sender / "x3" */
static char s_ntext[32];
#define CONFETTI_N 18
static lv_obj_t *s_confetti[CONFETTI_N];
static struct {
    int16_t x, delay, sway, len;   /* start x (px), start time (ms), sway amplitude (px), length (px) */
    float speed, sway_f, flip_f, phase;
} s_conf[CONFETTI_N];               /* drawn at random each time the scene starts */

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
static int32_t s_roll_x;        /* rolling scene: horizontal offset of the whole face, px */
static int32_t s_roll_deg10;    /* rolling scene: rotation of the eyes around the centre, 0.1 deg */
static int32_t s_roll_pct = 100;/* rolling scene: eye spacing, % */

static lv_point_precise_t s_lid_pts[2][2];   /* must outlive the lv_line objects */
static lv_point_precise_t s_book_pts[BOOK_PARTS][2];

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
        if (s_roll_deg10 || s_roll_x || s_roll_pct != 100) {
            /* rolling: the eye positions turn around the face centre (objects are never
             * rotated: an axis-aligned box of the turned eye is drawn instead) */
            const float a = s_roll_deg10 * 3.14159265f / 1800.0f;
            const float c = cosf(a), sn = sinf(a);
            const float px = x * s_roll_pct / 100.0f, py = (float)y;
            const float ac = fabsf(c), as = fabsf(sn);
            lv_obj_set_size(s_eye[i], (int32_t)(ac * s_eye_w + as * h), (int32_t)(as * s_eye_w + ac * h));
            lv_obj_align(s_eye[i], LV_ALIGN_CENTER, (int32_t)(px * c - py * sn) + s_roll_x, (int32_t)(px * sn + py * c));
        } else {
            lv_obj_set_size(s_eye[i], s_eye_w, h);
            lv_obj_align(s_eye[i], LV_ALIGN_CENTER, x, y);
        }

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
    lv_obj_set_style_arc_color(s_mouth, lv_color_hex(col(st)), LV_PART_INDICATOR);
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
    [FACE_SCENE_ROLL] = 4800,
    [FACE_SCENE_READ] = 7600,
    [FACE_SCENE_FART] = 4400,
    [FACE_SCENE_CONFETTI] = 4800,
    [FACE_SCENE_HICCUP] = 4300,
    [FACE_SCENE_SHIVER] = 3400,
    [FACE_SCENE_DRINK] = 7700,
    [FACE_SCENE_CUCKOO] = 3300,
    [FACE_SCENE_BUBBLE] = 5000,
    [FACE_SCENE_PEEK] = 3500,
    [FACE_SCENE_NOTIFY_MAIL] = 4000,
    [FACE_SCENE_NOTIFY_MESSAGE] = 4200,
    [FACE_SCENE_NOTIFY_CALL] = 20000,
    [FACE_SCENE_BALL] = 4300,
};
static const char *const s_scene_names[FACE_SCENE_COUNT] = {
    "none", "yawn", "stretch", "look_around", "fly", "doze", "dizzy", "sneeze", "roll", "read", "fart", "confetti", "hiccup", "shiver", "drink", "cuckoo", "bubble", "peek",
    "notify_mail", "notify_message", "notify_call", "ball",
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

/* one part of the book: a thick line between two points in screen coordinates */
static void book_bar(int part, float x0, float y0, float x1, float y1)
{
    lv_obj_invalidate(s_book[part]);
    s_book_pts[part][0] = (lv_point_precise_t){x0, y0};
    s_book_pts[part][1] = (lv_point_precise_t){x1, y1};
    lv_line_set_points(s_book[part], s_book_pts[part], 2);
    lv_obj_remove_flag(s_book[part], LV_OBJ_FLAG_HIDDEN);
}

/* the small round object: a fly (grey) or a droplet (light blue) */
static void small_dot(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color)
{
    lv_obj_set_style_bg_color(s_fly, lv_color_hex(color), 0);
    lv_obj_set_size(s_fly, w, h);
    lv_obj_align(s_fly, LV_ALIGN_CENTER, x, y);
    lv_obj_remove_flag(s_fly, LV_OBJ_FLAG_HIDDEN);
}

/* one line of the glass, n points in screen coordinates */
static void glass_line(int part, const lv_point_precise_t *pts, int n)
{
    lv_obj_invalidate(s_glass[part]);
    for (int i = 0; i < n; i++) {
        s_glass_pts[part][i] = pts[i];
    }
    lv_line_set_points(s_glass[part], s_glass_pts[part], n);
    lv_obj_remove_flag(s_glass[part], LV_OBJ_FLAG_HIDDEN);
}

/* the part of the straw polyline p[0..2] between distances a and b from its bottom end */
static void straw_piece(const lv_point_precise_t *p, float a, float b)
{
    const float l1 = hypotf(p[1].x - p[0].x, p[1].y - p[0].y);
    const float l2 = hypotf(p[2].x - p[1].x, p[2].y - p[1].y);
    if (b - a < 2.0f) {
        lv_obj_add_flag(s_glass[GLASS_SIP], LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_point_precise_t out[3];
    int n = 0;
    const float d[2] = {a, b};
    for (int k = 0; k < 2; k++) {
        if (k == 1 && a < l1 && b > l1) {
            out[n++] = p[1];                            /* the bend is inside the piece */
        }
        const float f = d[k] <= l1 ? d[k] / l1 : (d[k] - l1) / l2;
        const lv_point_precise_t *s0 = d[k] <= l1 ? &p[0] : &p[1], *s1 = d[k] <= l1 ? &p[1] : &p[2];
        out[n++] = (lv_point_precise_t){s0->x + (s1->x - s0->x) * f, s0->y + (s1->y - s0->y) * f};
    }
    glass_line(GLASS_SIP, out, n);
}

/* ---- notification scenes: helpers ---- */

#define NOTE_GMAIL_RED    0xEA4335
#define NOTE_GMAIL_BLUE   0x4285F4
#define NOTE_GMAIL_GREEN  0x34A853
#define NOTE_GMAIL_YELLOW 0xFBBC04
#define NOTE_CALL_GREEN   0x34C759

static void note_style(int i, int w, uint32_t color)
{
    lv_obj_set_style_line_width(s_nline[i], w, 0);
    lv_obj_set_style_line_color(s_nline[i], lv_color_hex(color), 0);
}

/* line `i` through the relative points, around the screen position (ox, oy) */
static void note_line(int i, const lv_point_precise_t *rel, int n, int32_t ox, int32_t oy)
{
    lv_obj_invalidate(s_nline[i]);
    for (int k = 0; k < n; k++) {
        s_nline_pts[i][k] = (lv_point_precise_t){rel[k].x + ox, rel[k].y + oy};
    }
    lv_line_set_points(s_nline[i], s_nline_pts[i], n);
    lv_obj_remove_flag(s_nline[i], LV_OBJ_FLAG_HIDDEN);
}

static void note_hide_all(void)
{
    for (int i = 0; i < 2; i++) {
        lv_obj_set_style_bg_grad_dir(s_eye[i], LV_GRAD_DIR_NONE, 0);    /* the Instagram square */
    }
    for (int i = 0; i < NOTE_LINES; i++) {
        lv_obj_add_flag(s_nline[i], LV_OBJ_FLAG_HIDDEN);
    }
    for (int i = 0; i < NOTE_DOTS; i++) {
        lv_obj_add_flag(s_ndot[i], LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_add_flag(s_nlbl, LV_OBJ_FLAG_HIDDEN);
}

/* a half-sine pulse of height `amp` between start and start+len (0 outside) */
static int32_t pulse_at(uint32_t t, uint32_t start, uint32_t len, int32_t amp)
{
    if (t < start || t >= start + len) {
        return 0;
    }
    return (int32_t)(amp * sinf(3.14159265f * (float)(t - start) / (float)len));
}

/* the eyes as boxes of colour `c` morphed by m (0..1000) from the mood colour, with a new corner radius */
static void note_eyes(const mood_style_t *st, uint32_t c, int32_t m, int32_t radius)
{
    const lv_color_t mixed = lv_color_mix(lv_color_hex(c), lv_color_hex(col(st)), (uint8_t)(m * 255 / 1000));
    for (int i = 0; i < 2; i++) {
        lv_obj_set_style_bg_color(s_eye[i], mixed, 0);
        lv_obj_set_style_radius(s_eye[i], st->radius + (radius - st->radius) * m / 1000, 0);
    }
}

/* the caption, faded in and out over the scene */
static void note_caption(uint32_t t, uint32_t from, uint32_t to)
{
    if (!s_ntext[0] || t < from || t >= to) {
        lv_obj_add_flag(s_nlbl, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    const int32_t in = seg(t, from, from + 250, 0, 255), out = seg(t, to - 250, to, 255, 0);
    lv_obj_set_style_text_opa(s_nlbl, (lv_opa_t)(in < out ? in : out), 0);
    lv_obj_remove_flag(s_nlbl, LV_OBJ_FLAG_HIDDEN);
}

/* App icons the eyes turn into (face_set_notify_app). Evocative, not the logos: a generic motif
 * (envelope, bubble, handset, plane, lens...) in the app's colours, built from the pooled lines
 * (4 per eye) and dots (3 per eye). Eye size / radius / colour per icon. */
typedef struct {
    uint32_t eye;           /* eye colour once morphed */
    uint8_t w, h, r;        /* eye size and corner radius */
} note_icon_t;

static const note_icon_t s_note_icons[FACE_NOTE_COUNT] = {
    [FACE_NOTE_GENERIC] = {0xFFFFFF, 64, 46, 16},     /* chat bubble (the generic mail uses GMAIL) */
    [FACE_NOTE_GMAIL] = {0xFFFFFF, 76, 54, 6},      /* paper wider than the coloured strokes */
    [FACE_NOTE_OUTLOOK] = {0x0F78D4, 76, 54, 6},
    [FACE_NOTE_SMS] = {0xFFFFFF, 64, 46, 16},       /* white bubble, blue typing dots */
    [FACE_NOTE_WHATSAPP] = {0x25D366, 50, 50, 25},
    [FACE_NOTE_TELEGRAM] = {0x2AABEE, 50, 50, 25},
    [FACE_NOTE_INSTAGRAM] = {0xD62976, 56, 56, 16},  /* purple to orange gradient, see the scene */
    [FACE_NOTE_MESSENGER] = {0x3D7BFF, 54, 46, 23},
    [FACE_NOTE_FACEBOOK] = {0x1877F2, 48, 48, 12},
    [FACE_NOTE_SIGNAL] = {0x3A76F0, 50, 50, 25},
};
static face_note_app_t s_napp;      /* requested by face_set_notify_app() for the next scene */
static face_note_app_t s_nicon;     /* drawn in the running scene (GENERIC resolved per scene) */

uint32_t face_note_app_color(face_note_app_t app)
{
    return app > FACE_NOTE_GENERIC && app < FACE_NOTE_COUNT && app != FACE_NOTE_GMAIL ? s_note_icons[app].eye : 0;
}

/* style of dot `k` of both eyes: size, fill (or a ring when border > 0) */
static void note_dot_style(int k, int32_t size, uint32_t color, int32_t border)
{
    for (int i = 0; i < 2; i++) {
        lv_obj_t *d = s_ndot[i * 3 + k];
        lv_obj_set_size(d, size, size);
        lv_obj_set_style_bg_color(d, lv_color_hex(color), 0);
        lv_obj_set_style_bg_opa(d, border ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(d, lv_color_hex(color), 0);
        lv_obj_set_style_border_width(d, border, 0);
    }
}

/* show dot `k` of eye `i` at (dx, dy) from the eye centre */
static void note_dot(int i, int k, int32_t dx, int32_t dy)
{
    lv_obj_t *d = s_ndot[i * 3 + k];
    lv_obj_align(d, LV_ALIGN_CENTER, (i ? 1 : -1) * EYE_SPACING + dx, s_base_y + dy);
    lv_obj_remove_flag(d, LV_OBJ_FLAG_HIDDEN);
}

/* a pointed bubble tail: lines l..l+2 fan out from three base points (inside the bubble) to one
 * tip, so the tail narrows to a point */
static void note_tail(int l, const lv_point_precise_t base[3], lv_point_precise_t tip, int32_t ox, int32_t oy)
{
    for (int k = 0; k < 3; k++) {
        const lv_point_precise_t seg2[2] = {base[k], tip};
        note_line(l + k, seg2, 2, ox, oy);
    }
}

/* the icon on eye `i` (0 left, 1 right) at time t of a mail / message scene */
static void note_icon(int i, uint32_t t)
{
    const int32_t dir = i ? 1 : -1;
    const int32_t ox = DISPLAY_CX + dir * EYE_SPACING, oy = DISPLAY_CY + s_base_y;
    const int l = i * 4;
    switch (s_nicon) {
    case FACE_NOTE_GMAIL:
    case FACE_NOTE_OUTLOOK: {
        static const lv_point_precise_t bar_l[2] = {{-29, -19}, {-29, 18}}, bar_r[2] = {{29, -19}, {29, 18}};
        static const lv_point_precise_t bar_b[2] = {{-24, 19}, {24, 19}};
        static const lv_point_precise_t flap[3] = {{-29, -19}, {0, 3}, {29, -19}};
        note_line(l, bar_l, 2, ox, oy);
        note_line(l + 1, bar_r, 2, ox, oy);
        note_line(l + 2, bar_b, 2, ox, oy);
        note_line(l + 3, flap, 3, ox, oy);
        if (s_nicon == FACE_NOTE_OUTLOOK && t >= 500) {
            note_dot(i, 0, 0, 10);
        }
        break;
    }
    case FACE_NOTE_GENERIC:
    case FACE_NOTE_SMS: {
        /* chat bubble with a pointed tail (a fan of three strokes meeting at the tip, mirrored
         * on the two sides); three dots "type" in each */
        const lv_point_precise_t tail_a[2] = {{6 * dir, 18}, {25 * dir, 36}};
        const lv_point_precise_t tail_b[2] = {{13 * dir, 18}, {25 * dir, 36}};
        const lv_point_precise_t tail_c[2] = {{19 * dir, 18}, {25 * dir, 36}};
        note_line(l, tail_a, 2, ox, oy);
        note_line(l + 1, tail_b, 2, ox, oy);
        note_line(l + 2, tail_c, 2, ox, oy);
        for (int k = 0; k < 3 && t >= 500; k++) {
            const float ph = sinf(6.2831853f * ((float)(t % 1100) / 1100.0f - 0.16f * k));
            const int32_t dy = t >= 600 && ph > 0 ? (int32_t)(-6.0f * ph) : 0;
            note_dot(i, k, (k - 1) * 16, 1 + dy);
        }
        break;
    }
    case FACE_NOTE_WHATSAPP: {
        static const lv_point_precise_t base[3] = {{-6, 18}, {-12, 14}, {-17, 9}};
        static const lv_point_precise_t body[4] = {{-9, -11}, {-9, -2}, {-2, 6}, {9, 10}};
        note_tail(l, base, (lv_point_precise_t){-26, 27}, ox, oy);
        note_line(l + 3, body, 4, ox, oy);
        note_dot(i, 0, -8, -12);            /* the handset's ear and mouth pieces */
        note_dot(i, 1, 10, 8);
        break;
    }
    case FACE_NOTE_TELEGRAM: {
        static const lv_point_precise_t wing[5] = {{-16, 1}, {14, -12}, {8, 13}, {-2, 5}, {-16, 1}};
        static const lv_point_precise_t fold[3] = {{14, -12}, {-2, 5}, {-3, 12}};
        note_line(l, wing, 5, ox, oy);
        note_line(l + 1, fold, 3, ox, oy);
        break;
    }
    case FACE_NOTE_INSTAGRAM: {
        /* on the purple-to-orange square: a white camera outline (chamfered square in two
         * halves), a lens ring and a flash dot */
        static const lv_point_precise_t half_a[5] = {{-10, -17}, {10, -17}, {17, -10}, {17, 10}, {10, 17}};
        static const lv_point_precise_t half_b[5] = {{10, 17}, {-10, 17}, {-17, 10}, {-17, -10}, {-10, -17}};
        note_line(l, half_a, 5, ox, oy);
        note_line(l + 1, half_b, 5, ox, oy);
        note_dot(i, 0, 0, 0);
        note_dot(i, 1, 10, -10);
        break;
    }
    case FACE_NOTE_MESSENGER: {
        static const lv_point_precise_t base[3] = {{-8, 16}, {-14, 12}, {-19, 8}};
        static const lv_point_precise_t zig[4] = {{-14, 6}, {-4, -5}, {3, 3}, {14, -8}};
        note_tail(l, base, (lv_point_precise_t){-23, 28}, ox, oy);
        note_line(l + 3, zig, 4, ox, oy);
        break;
    }
    case FACE_NOTE_FACEBOOK: {
        static const lv_point_precise_t stem[4] = {{10, -14}, {5, -15}, {1, -11}, {1, 20}};
        static const lv_point_precise_t bar[2] = {{-7, -1}, {9, -1}};
        note_line(l, stem, 4, ox, oy);
        note_line(l + 1, bar, 2, ox, oy);
        break;
    }
    case FACE_NOTE_SIGNAL: {
        static const lv_point_precise_t base[3] = {{-4, 10}, {-8, 7}, {-11, 3}};
        note_tail(l, base, (lv_point_precise_t){-16, 17}, ox, oy);
        if (t >= 400) {
            note_dot(i, 0, 0, -1);
        }
        break;
    }
    default:
        break;
    }
}

static void note_start(face_scene_t scene);
/* ball game leg (face_ball_setup) */
#define BALL_D           16     /* diameter */
#define BALL_FLOOR       64     /* centre height of the ball on the "floor", from the screen centre */
#define BALL_BOUNCE_MS   640
static int8_t s_ball_from, s_ball_to;
static uint32_t s_ball_color = 0xFFA030;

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
        o_mouth(s_mouth_size, col(st));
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
        o_mouth(t < 2300 ? 14 + (int32_t)(4.0f * sinf(ft * 11.0f)) : 0, col(st));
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
        o_mouth(m, col(st));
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
    case FACE_SCENE_ROLL: {
        /* rolling without slipping: angle = distance / radius; one full turn over the
         * whole trip (2 x ROLL_EDGE), so it ends upright */
#define ROLL_EDGE 280
        const float radius = 2 * ROLL_EDGE / (2 * 3.14159265f);
        int32_t x;
        float travelled;
        if (t < 500) {                                  /* wind-up: leans back */
            x = seg(t, 0, 500, 0, -24);
            travelled = (float)x;
        } else if (t < 1900) {                          /* off to the right */
            x = seg(t, 500, 1900, -24, ROLL_EDGE);
            travelled = (float)x;
        } else {                                        /* back in from the left, small overshoot */
            x = t < 3300 ? seg(t, 1900, 3300, -ROLL_EDGE, 16) : seg(t, 3300, 3700, 16, 0);
            travelled = (float)(x + 2 * ROLL_EDGE);
        }
        s_roll_x = x;
        s_gaze_x = s_gaze_y = 0;
        int32_t deg10 = (int32_t)(travelled / radius * 1800.0f / 3.14159265f);
        if (t >= 3700) {                                /* wobbles to a stop */
            const float k = (4600 - (float)t) / 900.0f;
            deg10 = 3600 + (int32_t)(140.0f * (k > 0 ? k : 0) * sinf((t - 3700) / 1000.0f * 14.0f));
        }
        s_roll_deg10 = deg10 % 3600;
        s_roll_pct = t < 3700 ? seg(t, 0, 400, 100, 66) : seg(t, 3700, 4300, 66, 100);
        s_eye_h[0] = s_eye_h[1] = t < 3700 ? seg(t, 0, 400, h0, h0 * 75 / 100) : seg(t, 3700, 4300, h0 * 75 / 100, h0);
        s_base_y = seg(t, 0, 400, y0, 0);
        if (t >= 3700) {
            s_base_y = seg(t, 3700, 4300, 0, y0);
        }
        lv_obj_add_flag(s_mouth, LV_OBJ_FLAG_HIDDEN);   /* the arc cannot turn */
        for (int i = 0; i < 2; i++) {
            lv_obj_add_flag(s_lid[i], LV_OBJ_FLAG_HIDDEN);
        }
        s_blink = (t > 4350 && t < 4550) ? seg(t, 4350, 4450, 0, 1000) - seg(t, 4450, 4550, 0, 1000) : 0;
        break;
    }
    case FACE_SCENE_READ: {
        /* The book is held open towards the pet, so we see it from the back: both covers,
         * the spine in the middle, the top edge of the pages, a little tilted. Every part
         * is a thick lv_line (a tilted rectangle without any layer). */
        const int32_t by = t < 600 ? seg(t, 0, 600, 150, 58) : seg(t, 6800, 7400, 58, 150);
        const float tilt = -0.17f + 0.03f * sinf(t / 1000.0f * 1.6f);      /* ~ -10 deg, gently rocking */
        const float ux = cosf(tilt), uy = sinf(tilt);                       /* along the book */
        const float nx = uy, ny = -ux;                                      /* up, out of the top edge */
        const float cx = DISPLAY_CX, cy = DISPLAY_CY + by;
        book_bar(BOOK_COVER, cx - 90 * ux, cy - 90 * uy, cx + 90 * ux, cy + 90 * uy);
        book_bar(BOOK_PAGES, cx + 33 * nx - 84 * ux, cy + 33 * ny - 84 * uy, cx + 33 * nx + 84 * ux, cy + 33 * ny + 84 * uy);
        book_bar(BOOK_SPINE, cx - 31 * nx, cy - 31 * ny, cx + 33 * nx, cy + 33 * ny);
        /* front cover (on our right, as the book faces the pet): title and a stripe */
        const float tx = cx + 46 * ux, ty = cy + 46 * uy;
        book_bar(BOOK_TITLE, tx + 9 * nx - 24 * ux, ty + 9 * ny - 24 * uy, tx + 9 * nx + 24 * ux, ty + 9 * ny + 24 * uy);
        book_bar(BOOK_TITLE2, tx - 9 * nx - 15 * ux, ty - 9 * ny - 15 * uy, tx - 9 * nx + 15 * ux, ty - 9 * ny + 15 * uy);
        /* page turn: from the pet's right (our left) to its left (our right), the page swings
         * around the spine and shows above the top edge while it is up */
        if (t >= 4200 && t < 4800) {
            const float a = 3.14159265f * seg(t, 4200, 4800, 0, 1000) / 1000.0f;
            const float hx = cx + 33 * nx, hy = cy + 33 * ny;
            const float along = -80.0f * cosf(a), up = 46.0f * sinf(a);
            book_bar(BOOK_TURN, hx, hy, hx + along * ux + up * nx, hy + along * uy + up * ny);
        } else {
            lv_obj_add_flag(s_book[BOOK_TURN], LV_OBJ_FLAG_HIDDEN);
        }
        lv_obj_add_flag(s_mouth, LV_OBJ_FLAG_HIDDEN);
        s_base_y = t < 6800 ? seg(t, 0, 600, y0, -24) : seg(t, 6800, 7400, -24, y0);
        int32_t h = t < 6800 ? seg(t, 0, 600, h0, h0 * 68 / 100) : seg(t, 6800, 7400, h0 * 68 / 100, h0);
        /* the reading: lines of 650 ms, a quick return to the start of the next line;
         * left page from 800 ms, right page from 2500 ms, new left page after the turn */
        int32_t gx = 0, gy = 0;
        /* seen from the front, the pet reads from our right to our left */
        if (t >= 800 && t < 6600 && !(t >= 4100 && t < 4900)) {
            const uint32_t start = t < 2500 ? 800 : t < 4100 ? 2500 : 4900;
            const int32_t x0 = (t >= 2500 && t < 4100) ? -8 : 30;
            const uint32_t lt = (t - start) % 750, line = (t - start) / 750;
            gx = lt < 650 ? seg(lt, 0, 650, x0, x0 - 22) : seg(lt, 650, 750, x0 - 22, x0);
            gy = 8 + (int32_t)(line % 3) * 4;
        } else if (t >= 4100 && t < 4900) {
            gx = seg(t, 4150, 4800, -22, 22);           /* follows the page */
            gy = 6;
        }
        if (t >= 5600 && t < 6300) {                    /* "ooh!": a gripping bit */
            h = t < 5800 ? seg(t, 5600, 5750, h, h0 * 105 / 100) : seg(t, 6000, 6300, h0 * 105 / 100, h);
        }
        s_eye_h[0] = s_eye_h[1] = h;
        s_gaze_x = gx;
        s_gaze_y = gy;
        s_blink = (t > 3200 && t < 3400) ? seg(t, 3200, 3300, 0, 1000) - seg(t, 3300, 3400, 0, 1000) : 0;
        break;
    }
    case FACE_SCENE_FART: {
        /* strain: eyes squeezed, wider, a little shaking */
        int32_t h, w, y;
        if (t < 1200) {
            h = seg(t, 0, 300, h0, 12);
            w = seg(t, 0, 300, w0, w0 * 12 / 10);
            y = seg(t, 0, 300, y0, y0 + 8);
            s_gaze_x = (t / 45) % 2 ? 3 : -3;
            s_gaze_y = 0;
        } else {                                        /* release: eyes pop open, then relieved */
            h = t < 1400 ? seg(t, 1200, 1400, 12, h0 * 105 / 100) : t < 2600 ? h0 * 105 / 100
              : t < 3800 ? seg(t, 2600, 2900, h0 * 105 / 100, h0 * 55 / 100) : seg(t, 3800, 4200, h0 * 55 / 100, h0);
            w = seg(t, 1200, 1400, w0 * 12 / 10, w0);
            y = seg(t, 1200, 1400, y0 + 8, y0 - 6);
            if (t >= 3800) {
                y = seg(t, 3800, 4200, y0 - 6, y0);
            }
            /* looks down at the cloud, then away, all innocent */
            s_gaze_x = t < 1900 ? seg(t, 1400, 1700, 0, -26) : t < 3600 ? seg(t, 1900, 2200, -26, 30)
                     : seg(t, 3600, 3900, 30, 0);
            s_gaze_y = t < 1900 ? seg(t, 1400, 1700, 0, 12) : t < 3600 ? seg(t, 1900, 2200, 12, -12)
                     : seg(t, 3600, 3900, -12, 0);
        }
        s_eye_h[0] = s_eye_h[1] = h;
        s_eye_w = w;
        s_base_y = y;
        o_mouth(t >= 1250 && t < 1900 ? 14 : 0, col(st));
        /* the cloud puffs out from the bottom left corner and drifts up: white circles a bit
         * larger (the rim of the whole cloud), black ones to clear the inside, then the same
         * circles filled with a big rainbow, as if seen through a cloud-shaped window */
        static const int8_t px[6] = {0, 30, -26, 14, -10, 42};
        static const int8_t py[6] = {0, -10, -6, -28, 16, 12};
        static const uint8_t pr[6] = {56, 48, 46, 42, 40, 34};
        const bool cloud = t >= 1200 && t < 3900;
        const int32_t fade = cloud ? (t < 2800 ? 235 : seg(t, 2800, 3900, 235, 0)) : 0;
        const int32_t drift = cloud ? seg(t, 1200, 3900, 0, -40) : 0;
        const int32_t ox = -112 + drift / 3, oy = 52 + drift;
        for (int i = 0; i < 6; i++) {
            const int32_t d = cloud ? seg(t, 1200 + i * 70, 1700 + i * 70, 4, pr[i]) : 0;
            for (int l = 0; l < 3; l++) {
                lv_obj_t *o = s_puff[l * 6 + i];
                if (d < 5 || fade < 8) {
                    lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
                    continue;
                }
                const int32_t size = l == 0 ? d + 6 : d;
                if (l == 2 && lv_obj_get_width(o) != size) {
                    /* gradient coordinates are relative to the circle's top-left corner */
                    const int32_t gx = 8 - px[i] + size / 2, gy = RAINBOW_DY - py[i] + size / 2;
                    lv_grad_radial_init(&s_puff_grad[i], gx, gy, gx, gy - RAINBOW_OUT, LV_GRAD_EXTEND_PAD);
                    lv_obj_set_style_bg_grad(o, &s_puff_grad[i], 0);
                }
                lv_obj_set_size(o, size, size);
                lv_obj_set_style_bg_opa(o, l == 1 ? LV_OPA_COVER : (lv_opa_t)fade, 0);
                lv_obj_align(o, LV_ALIGN_CENTER, ox + px[i], oy + py[i]);
                lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
            }
        }
        /* "prrr", half transparent, trembling, then rising and fading */
        if (t >= 1250 && t < 3500) {
            const int32_t shake = t < 1800 ? ((t / 40) % 2 ? 2 : -2) : 0;
            lv_obj_set_style_text_opa(s_word, (lv_opa_t)(t < 2700 ? 140 : seg(t, 2700, 3500, 140, 0)), 0);
            lv_obj_align(s_word, LV_ALIGN_CENTER, -44 + shake, 30 - (int32_t)(t - 1250) / 50);
            lv_obj_remove_flag(s_word, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_word, LV_OBJ_FLAG_HIDDEN);
        }
        s_blink = (t > 4000 && t < 4200) ? seg(t, 4000, 4100, 0, 1000) - seg(t, 4100, 4200, 0, 1000) : 0;
        break;
    }
    case FACE_SCENE_CONFETTI: {
        /* happy squint, bouncing, a big smile */
        const bool party = t >= 250 && t < 4200;
        s_eye_h[0] = s_eye_h[1] = t < 4200 ? seg(t, 0, 250, h0, h0 * 35 / 100) : seg(t, 4200, 4600, h0 * 35 / 100, h0);
        s_eye_w = t < 4200 ? seg(t, 0, 250, w0, w0 * 11 / 10) : seg(t, 4200, 4600, w0 * 11 / 10, w0);
        const int32_t hop = party ? (int32_t)(10.0f * fabsf(sinf(t / 1000.0f * 6.0f))) : 0;
        s_base_y = (t < 4200 ? seg(t, 0, 250, y0, y0 - 12) : seg(t, 4200, 4600, y0 - 12, y0)) - hop;
        s_gaze_x = s_gaze_y = 0;
        if (t < 4300) {
            lv_obj_set_size(s_mouth, 56, 56);
            lv_arc_set_angles(s_mouth, 20, 160);
            lv_obj_set_style_arc_color(s_mouth, lv_color_hex(col(st)), LV_PART_INDICATOR);
            s_mouth_y = 18 - hop;
            lv_obj_remove_flag(s_mouth, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_mouth, LV_OBJ_FLAG_HIDDEN);
        }
        /* confetti: fall from the top swaying, flutter by changing width; every piece
         * has its own random start, speed, sway and flip */
        for (int i = 0; i < CONFETTI_N; i++) {
            const float ft = (float)((int32_t)t - s_conf[i].delay);
            const float y = -96.0f + ft * s_conf[i].speed;
            if (ft < 0 || y > 96.0f) {
                lv_obj_add_flag(s_confetti[i], LV_OBJ_FLAG_HIDDEN);
                continue;
            }
            const float x = s_conf[i].x + s_conf[i].sway * sinf(ft / 1000.0f * s_conf[i].sway_f + s_conf[i].phase);
            const int32_t w = 2 + (int32_t)(6.0f * fabsf(sinf(ft / 1000.0f * s_conf[i].flip_f + s_conf[i].phase)));
            lv_obj_set_size(s_confetti[i], w, s_conf[i].len);
            lv_obj_align(s_confetti[i], LV_ALIGN_CENTER, (int32_t)x, (int32_t)y);
            lv_obj_remove_flag(s_confetti[i], LV_OBJ_FLAG_HIDDEN);
        }
        break;
    }
    case FACE_SCENE_HICCUP: {
        /* three hiccups: a sudden jolt up, eyes wide, a little "o", and a "hic!" */
        static const uint32_t at[3] = {500, 1800, 3100};
        int32_t pulse = 0, word_t = -1;                     /* pulse 0..1000 */
        for (int k = 0; k < 3; k++) {
            const int32_t dt = (int32_t)t - (int32_t)at[k];
            if (dt >= 0 && dt < 500) {
                pulse = dt < 80 ? dt * 1000 / 80 : 1000 - (dt - 80) * 1000 / 420;
            }
            if (dt >= 0 && dt < 800) {
                word_t = dt;
            }
        }
        s_base_y = y0 - 14 * pulse / 1000;
        s_eye_h[0] = s_eye_h[1] = h0 + h0 * 15 / 100 * pulse / 1000;
        s_gaze_x = 0;
        s_gaze_y = 0;
        /* fed up after the first one: heavier eyelids */
        s_lid_drop[0] = s_lid_drop[1] = t < 3800 ? seg(t, 1000, 1300, 0, 14) : seg(t, 3800, 4100, 14, 0);
        o_mouth(pulse > 150 ? 8 + 8 * pulse / 1000 : 0, col(st));
        if (word_t >= 0) {
            lv_obj_set_style_text_opa(s_word, (lv_opa_t)(word_t < 400 ? 200 : 200 - (word_t - 400) / 2), 0);
            lv_obj_align(s_word, LV_ALIGN_CENTER, 104, -40 - word_t / 25);
            lv_obj_remove_flag(s_word, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_word, LV_OBJ_FLAG_HIDDEN);
        }
        s_blink = (t > 4050 && t < 4250) ? seg(t, 4050, 4150, 0, 1000) - seg(t, 4150, 4250, 0, 1000) : 0;
        break;
    }
    case FACE_SCENE_SHIVER: {
        /* cold: icy eyes, hunched, worried lids, trembling and chattering teeth */
        const bool cold = t < 2900;
        for (int i = 0; i < 2; i++) {
            lv_obj_set_style_bg_color(s_eye[i], lv_color_hex(cold ? ICY : col(st)), 0);
        }
        const int32_t amp = t < 2400 ? 3 : t < 2900 ? 2 : 0;
        s_gaze_x = (t / 35) % 2 ? amp : -amp;
        s_gaze_y = 0;
        s_eye_h[0] = s_eye_h[1] = cold ? seg(t, 0, 250, h0, h0 * 70 / 100) : seg(t, 2900, 3300, h0 * 70 / 100, h0);
        s_eye_w = cold ? seg(t, 0, 250, w0, w0 * 9 / 10) : seg(t, 2900, 3300, w0 * 9 / 10, w0);
        s_base_y = cold ? seg(t, 0, 250, y0, y0 + 8) : seg(t, 2900, 3300, y0 + 8, y0);
        s_lid_angle = cold ? seg(t, 0, 300, 0, -14) : seg(t, 2900, 3300, -14, 0);
        s_lid_drop[0] = s_lid_drop[1] = cold ? seg(t, 0, 300, 0, 14) : seg(t, 2900, 3300, 14, 0);
        o_mouth(t >= 200 && t < 2800 ? ((t / 70) % 2 ? 8 : 13) : 0, cold ? ICY : col(st));
        if (t >= 300 && t < 2900) {
            lv_obj_set_style_text_opa(s_word, (lv_opa_t)(t < 2300 ? 150 : seg(t, 2300, 2900, 150, 0)), 0);
            lv_obj_align(s_word, LV_ALIGN_CENTER, 100 + ((t / 35) % 2 ? 2 : -2), -44);
            lv_obj_remove_flag(s_word, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_word, LV_OBJ_FLAG_HIDDEN);
        }
        break;
    }
    case FACE_SCENE_DRINK: {
        /* the glass comes up from the bottom, four sips through a bendy straw (the drink
         * climbs the straw, the level drops), a last "slurp" on the empty glass, the glass
         * goes away... and a "burp!" */
        const int32_t dy = t < 700 ? seg(t, 0, 700, 130, 0) : seg(t, 4800, 5300, 0, 130);
        const bool glass = t < 5300;
        const bool drinking = t >= 700 && t < 4900;
        int32_t h = h0, y = y0;
        if (t < 4900) {
            /* "ooh, a drink!", then the drinking pose: eyes on the straw, half closed */
            h = t < 700 ? seg(t, 0, 400, h0, h0 * 110 / 100) : seg(t, 700, 1000, h0 * 110 / 100, h0 * 55 / 100);
            y = seg(t, 400, 1000, y0, -24);
            s_gaze_x = seg(t, 200, 800, 0, DRINK_MX);
            s_gaze_y = seg(t, 200, 800, 0, 4);
        } else {
            h = seg(t, 4900, 5300, h0 * 55 / 100, h0);
            y = seg(t, 4900, 5300, -24, y0);
            s_gaze_x = seg(t, 4900, 5300, DRINK_MX, 0);
            s_gaze_y = seg(t, 4900, 5300, 4, 0);
        }
        /* sips: 4 x 800 ms from 1000 ms; inside one: drink climbs (0-250), gulp (250-550),
         * straw empties (550-650) */
        float level = 1.0f;
        int32_t sip_t = -1;
        if (t >= 1000 && t < 4200) {
            const uint32_t k = (t - 1000) / 800;
            sip_t = (int32_t)((t - 1000) % 800);
            const float gulp = sip_t < 250 ? 0.0f : sip_t < 550 ? (sip_t - 250) / 300.0f : 1.0f;
            level = 1.0f - (k + gulp) / 4.0f;
            if (sip_t >= 520 && sip_t < 680) {          /* swallow: a little bob and squeeze */
                y += 3;
                h = h * 85 / 100;
            }
        } else if (t >= 4200) {
            level = 0.0f;
        }
        if (t >= 4200 && t < 4800) {                    /* "slurp": cheeks in, eyes shut */
            h = seg(t, 4200, 4300, h0 * 55 / 100, 10);
            s_gaze_x = DRINK_MX + ((t / 40) % 2 ? 2 : -2);
        }
        s_eye_h[0] = s_eye_h[1] = h;
        s_base_y = y;
        if (glass) {
            const float gx = DISPLAY_CX + GLASS_X, top = DISPLAY_CY + GLASS_TOP + dy, bot = DISPLAY_CY + GLASS_BOT + dy;
            const int32_t full = GLASS_BOT - GLASS_TOP - 10;
            const int32_t lh = (int32_t)(full * level);
            if (lh >= 2) {
                lv_obj_set_pos(s_drink, (int32_t)gx - GLASS_HALF + 2, (int32_t)bot - 2 - lh);
                lv_obj_set_size(s_drink, 2 * GLASS_HALF - 4, lh);
                lv_obj_remove_flag(s_drink, LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_add_flag(s_drink, LV_OBJ_FLAG_HIDDEN);
            }
            const lv_point_precise_t straw[3] = {
                {gx + 6, bot - 6}, {gx + 6, top - 12},
                {DISPLAY_CX + DRINK_MX + 4, DISPLAY_CY + DRINK_MY + 2 + dy},
            };
            glass_line(GLASS_STRAW, straw, 3);
            const float len = hypotf(straw[1].x - straw[0].x, straw[1].y - straw[0].y)
                            + hypotf(straw[2].x - straw[1].x, straw[2].y - straw[1].y);
            /* the drink in the straw: climbs to the mouth, then drains from the bottom */
            if (sip_t >= 0 && sip_t < 650 && lh >= 2) {
                const float up = sip_t < 250 ? len * sip_t / 250.0f : len;
                const float from = sip_t < 550 ? 0 : len * (sip_t - 550) / 100.0f;
                straw_piece(straw, from, up);
            } else if (t >= 4200 && t < 4800 && (t / 90) % 3 == 0) {
                straw_piece(straw, len * 0.55f, len);   /* slurp: only bits come up */
            } else {
                lv_obj_add_flag(s_glass[GLASS_SIP], LV_OBJ_FLAG_HIDDEN);
            }
            const lv_point_precise_t shine[2] = {{gx - 14, top + 8}, {gx - 14, bot - 10}};
            glass_line(GLASS_SHINE, shine, 2);
            const lv_point_precise_t cup[4] = {
                {gx - GLASS_HALF, top}, {gx - GLASS_HALF, bot}, {gx + GLASS_HALF, bot}, {gx + GLASS_HALF, top},
            };
            glass_line(GLASS_CUP, cup, 4);
        } else {
            lv_obj_add_flag(s_drink, LV_OBJ_FLAG_HIDDEN);
            for (int i = 0; i < GLASS_LINES; i++) {
                lv_obj_add_flag(s_glass[i], LV_OBJ_FLAG_HIDDEN);
            }
        }
        if (drinking) {
            o_mouth(10, col(st));
            s_mouth_y = DRINK_MY;                       /* the straw ends here */
        } else if (t >= 5800 && t < 6500) {
            /* BURP: head jerks up, eyes wide, big "O" */
            const int32_t b = t < 5900 ? seg(t, 5800, 5900, 0, 1000) : seg(t, 6100, 6500, 1000, 0);
            s_base_y = y0 - 12 * b / 1000;
            s_eye_h[0] = s_eye_h[1] = h0 + h0 * 15 / 100 * b / 1000;
            o_mouth(6 + 22 * b / 1000, col(st));
        } else if (t >= 6500 && t < 7300) {
            /* very satisfied: happy squint and a smile */
            s_eye_h[0] = s_eye_h[1] = t < 7000 ? seg(t, 6500, 6650, h0, h0 * 35 / 100) : seg(t, 7000, 7300, h0 * 35 / 100, h0);
            lv_obj_set_size(s_mouth, 56, 56);
            lv_arc_set_angles(s_mouth, 20, 160);
            lv_obj_set_style_arc_color(s_mouth, lv_color_hex(col(st)), LV_PART_INDICATOR);
            s_mouth_y = 18;
            lv_obj_remove_flag(s_mouth, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_mouth, LV_OBJ_FLAG_HIDDEN);
        }
        /* words: "slurp" by the glass, then "burp!" rising from the mouth */
        static const char *const slurp = "slurp", *const burp = "burp!";
        if (t >= 4200 && t < 5000) {
            if (lv_label_get_text(s_word) != slurp) {
                lv_label_set_text_static(s_word, slurp);
            }
            lv_obj_set_style_text_opa(s_word, (lv_opa_t)(t < 4700 ? 170 : seg(t, 4700, 5000, 170, 0)), 0);
            lv_obj_align(s_word, LV_ALIGN_CENTER, 92 + ((t / 60) % 2 ? 1 : -1), -62);
            lv_obj_remove_flag(s_word, LV_OBJ_FLAG_HIDDEN);
        } else if (t >= 5820 && t < 6900) {
            if (lv_label_get_text(s_word) != burp) {
                lv_label_set_text_static(s_word, burp);
            }
            const int32_t wt = (int32_t)t - 5820;
            lv_obj_set_style_text_opa(s_word, (lv_opa_t)(wt < 600 ? 230 : 230 - (wt - 600) * 230 / 480), 0);
            lv_obj_align(s_word, LV_ALIGN_CENTER, 70 + wt / 40, 34 - wt / 14);
            lv_obj_remove_flag(s_word, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_word, LV_OBJ_FLAG_HIDDEN);
        }
        s_blink = (t > 7350 && t < 7550) ? seg(t, 7350, 7450, 0, 1000) - seg(t, 7450, 7550, 0, 1000) : 0;
        break;
    }
    case FACE_SCENE_CUCKOO: {
        /* peek-a-boo: the eyes duck below the screen edge, rise a little to tease, duck again,
         * then pop up wide with "cucu'!" and a big smile */
        const int32_t hid = y0 + 110;
        int32_t y;
        if (t < 350) {
            y = seg(t, 0, 350, y0, hid);
        } else if (t < 800) {
            y = hid;
        } else if (t < 1000) {
            y = seg(t, 800, 1000, hid, y0 + 62);
        } else if (t < 1300) {
            y = y0 + 62;
        } else if (t < 1450) {
            y = seg(t, 1300, 1450, y0 + 62, hid);
        } else if (t < 1900) {
            y = hid;
        } else if (t < 2100) {
            y = seg(t, 1900, 2100, hid, y0 - 14);
        } else {
            y = seg(t, 2100, 2350, y0 - 14, y0);
        }
        s_base_y = y;
        s_gaze_x = s_gaze_y = 0;
        s_eye_h[0] = s_eye_h[1] = t < 1900 ? h0 : t < 2100 ? seg(t, 1900, 2100, h0, h0 * 125 / 100)
                                                           : seg(t, 2100, 2500, h0 * 125 / 100, h0);
        s_eye_w = t < 1900 ? w0 : t < 2100 ? seg(t, 1900, 2100, w0, w0 * 11 / 10) : seg(t, 2100, 2500, w0 * 11 / 10, w0);
        if (t >= 1950 && t < 3000) {
            lv_obj_set_size(s_mouth, 56, 56);
            lv_arc_set_angles(s_mouth, 20, 160);
            lv_obj_set_style_arc_color(s_mouth, lv_color_hex(col(st)), LV_PART_INDICATOR);
            s_mouth_y = 18 + y - y0;
            lv_obj_remove_flag(s_mouth, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_style_text_opa(s_word, (lv_opa_t)(t < 2700 ? 230 : seg(t, 2700, 3000, 230, 0)), 0);
            lv_obj_align(s_word, LV_ALIGN_CENTER, 98 + ((t / 70) % 2 ? 1 : -1), -48 - (int32_t)(t - 1950) / 60);
            lv_obj_remove_flag(s_word, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_mouth, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_word, LV_OBJ_FLAG_HIDDEN);
        }
        s_blink = (t > 3000 && t < 3200) ? seg(t, 3000, 3100, 0, 1000) - seg(t, 3100, 3200, 0, 1000) : 0;
        break;
    }
    case FACE_SCENE_BUBBLE: {
        /* small "o" mouth, a bubble grows in front of it, detaches, floats up wobbling (the eyes
         * follow it), pops into six dots (the idle confetti pieces), surprised blink */
        int32_t d = 0, bx = 0, by = 0;
        if (t >= 500 && t < 3900) {
            if (t < 1900) {
                d = seg(t, 500, 1900, 6, 56);
                by = 48 - d / 2;
            } else {
                d = 56;
                by = seg(t, 2100, 3900, 20, -52);
                bx = seg(t, 2100, 3900, 0, 18) + (int32_t)(14.0f * sinf((t - 1900) / 240.0f));
            }
            lv_obj_set_size(s_bubble, d, d);
            lv_obj_align(s_bubble, LV_ALIGN_CENTER, bx, by);
            lv_obj_set_size(s_bshine, d / 6 + 2, d / 6 + 2);
            lv_obj_align(s_bshine, LV_ALIGN_TOP_LEFT, d / 5, d / 5);
            lv_obj_remove_flag(s_bubble, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_bubble, LV_OBJ_FLAG_HIDDEN);
        }
        if (t >= 3900 && t < 4350) {                  /* pop: dots fly outwards and shrink */
            const int32_t pt = (int32_t)t - 3900;
            const int32_t pcx = 18, pcy = -52;
            for (int i = 0; i < 6; i++) {
                const float a = i * 3.14159265f / 3.0f + 0.4f;
                const float r = 28.0f + pt * 0.07f;
                const int32_t sz = 6 - pt / 100;
                lv_obj_set_size(s_confetti[i], sz, sz);
                lv_obj_align(s_confetti[i], LV_ALIGN_CENTER, pcx + (int32_t)(r * cosf(a)), pcy + (int32_t)(r * sinf(a)));
                lv_obj_remove_flag(s_confetti[i], LV_OBJ_FLAG_HIDDEN);
            }
        } else {
            for (int i = 0; i < 6; i++) {
                lv_obj_add_flag(s_confetti[i], LV_OBJ_FLAG_HIDDEN);
            }
        }
        /* eyes: look at the mouth, then follow the bubble, then surprised */
        int32_t gx = 0, gy = t < 500 ? seg(t, 0, 400, 0, 6) : 8;
        if (t >= 1900 && t < 3900) {
            gx = clamp32(bx / 2, -22, 22);
            gy = clamp32(by / 3, -24, 10);
        } else if (t >= 3900) {
            gx = seg(t, 3900, 4200, 18 / 2, 0);
            gy = seg(t, 3900, 4200, -17, 0);
        }
        s_gaze_x = gx;
        s_gaze_y = gy;
        s_eye_w = w0;
        s_eye_h[0] = s_eye_h[1] = t < 3900 ? h0 : t < 4200 ? seg(t, 3900, 4000, h0, h0 * 125 / 100)
                                                          : seg(t, 4200, 4600, h0 * 125 / 100, h0);
        s_base_y = y0;
        int32_t m = 0;
        if (t < 500) {
            m = seg(t, 100, 500, 0, 10);
        } else if (t < 1900) {
            m = 10 + (int32_t)(2.0f * sinf(t / 90.0f));
        } else if (t < 2150) {
            m = seg(t, 1900, 2150, 10, 0);
        } else if (t >= 3900 && t < 4400) {
            m = 14;
        }
        o_mouth(m, col(st));
        s_blink = (t > 4650 && t < 4850) ? seg(t, 4650, 4750, 0, 1000) - seg(t, 4750, 4850, 0, 1000) : 0;
        break;
    }
    case FACE_SCENE_PEEK: {
        /* a glance down towards the BOOT button, a stare with a "?", then back to the user with
         * hopeful (slightly sad) eyes */
        int32_t gx, gy;
        if (t < 300) {
            gx = gy = 0;
        } else if (t < 600) {
            gx = seg(t, 300, 600, 0, PEEK_DIR * 30);
            gy = seg(t, 300, 600, 0, 14);
        } else if (t < 2000) {
            gx = PEEK_DIR * 30 + (t > 1000 ? ((t / 220) % 2 ? 1 : -1) : 0);
            gy = 14;
        } else {
            gx = seg(t, 2000, 2300, PEEK_DIR * 30, 0);
            gy = t < 2300 ? seg(t, 2000, 2300, 14, -3) : -3;
        }
        s_gaze_x = gx;
        s_gaze_y = t < 3100 ? gy : seg(t, 3100, 3400, -3, 0);
        const int32_t hh = t < 2000 ? seg(t, 300, 600, h0, h0 * 85 / 100)
                         : t < 3100 ? seg(t, 2000, 2300, h0 * 85 / 100, h0 * 108 / 100)
                                    : seg(t, 3100, 3400, h0 * 108 / 100, h0);
        s_eye_h[0] = s_eye_h[1] = hh;
        s_eye_w = w0;
        s_base_y = y0;
        const bool hope = t >= 2300 && t < 3100;
        s_lid_angle = t < 2000 ? 0 : t < 2300 ? seg(t, 2000, 2300, 0, -12) : t < 3100 ? -12 : seg(t, 3100, 3400, -12, 0);
        s_lid_drop[0] = s_lid_drop[1] = hope ? 10 : t < 2300 && t >= 2000 ? seg(t, 2000, 2300, 0, 10)
                                              : t >= 3100 ? seg(t, 3100, 3400, 10, 0) : 0;
        if (t >= 900 && t < 2000) {
            lv_obj_set_style_text_opa(s_word, (lv_opa_t)(t < 1700 ? 200 : seg(t, 1700, 2000, 200, 0)), 0);
            lv_obj_align(s_word, LV_ALIGN_CENTER, PEEK_DIR * 100, 20 - (int32_t)(t - 900) / 40);
            lv_obj_remove_flag(s_word, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_word, LV_OBJ_FLAG_HIDDEN);
        }
        s_blink = (t > 3150 && t < 3350) ? seg(t, 3150, 3250, 0, 1000) - seg(t, 3250, 3350, 0, 1000) : 0;
        break;
    }
    case FACE_SCENE_NOTIFY_MAIL:
    case FACE_SCENE_NOTIFY_MESSAGE: {
        /* the eyes morph into two icons (envelope, chat bubble or the app's icon, see
         * note_icon()), hop (mail: twice more, message: once more), then turn back into eyes */
        const bool mail = s_scene == FACE_SCENE_NOTIFY_MAIL;
        const uint32_t end = mail ? 3600 : 3800;
        const note_icon_t *ic = &s_note_icons[s_nicon];
        const int32_t m = t < 300 ? seg(t, 0, 300, 0, 1000) : t < end ? 1000 : seg(t, end, end + 400, 1000, 0);
        s_eye_w = w0 + (ic->w - w0) * m / 1000;
        s_eye_h[0] = s_eye_h[1] = h0 + (ic->h - h0) * m / 1000;
        s_gaze_x = s_gaze_y = 0;
        s_base_y = y0 - (mail ? pulse_at(t, 450, 450, 14) + pulse_at(t, 1500, 400, 9) + pulse_at(t, 2600, 400, 9)
                              : pulse_at(t, 450, 450, 12) + pulse_at(t, 2700, 400, 8));
        /* an unknown app: a bubble in the pet's own colour */
        note_eyes(st, s_nicon == FACE_NOTE_GENERIC ? s_pet_color : ic->eye, m, ic->r);
        const bool grad = s_nicon == FACE_NOTE_INSTAGRAM && t >= 300 && t < end;
        for (int i = 0; i < 2; i++) {
            lv_obj_set_style_bg_grad_color(s_eye[i], lv_color_hex(0xFEB14B), 0);   /* bottom: orange */
            lv_obj_set_style_bg_color(s_eye[i], grad ? lv_color_hex(0x8A3AB9) : lv_obj_get_style_bg_color(s_eye[i], 0), 0);
            lv_obj_set_style_bg_grad_dir(s_eye[i], grad ? LV_GRAD_DIR_VER : LV_GRAD_DIR_NONE, 0);
        }
        if (t >= 300 && t < end) {
            note_icon(0, t);
            note_icon(1, t);
        } else {
            note_hide_all();
        }
        note_caption(t, 500, end);
        break;
    }
    case FACE_SCENE_NOTIFY_CALL: {
        /* the phone rings: wide eyes jitter, a green handset shakes with ring waves; vibrates
         * for 1.1 s, rests 0.7 s, until the scene is stopped (call answered) or 20 s pass */
        const int32_t m = t < 250 ? seg(t, 0, 250, 0, 1000) : t < 19600 ? 1000 : seg(t, 19600, 20000, 1000, 0);
        const bool buzz = t >= 250 && t < 19600 && (t % 1800) < 1100;
        s_eye_w = w0 + (60 - w0) * m / 1000;
        s_eye_h[0] = s_eye_h[1] = h0 + (64 - h0) * m / 1000;
        s_gaze_x = buzz ? ((t / 35) % 2 ? 4 : -4) : 0;
        s_gaze_y = buzz ? ((t / 50) % 2 ? 1 : -1) : 0;
        s_base_y = y0 - 4 * m / 1000;
        note_eyes(st, 0xFFFFFF, 0, 16);     /* keeps the mood colour and its corner radius */
        for (int i = 0; i < 2; i++) {
            lv_obj_set_style_radius(s_eye[i], 16 * m / 1000 + st->radius * (1000 - m) / 1000, 0);
        }
        if (t >= 250 && t < 19600) {
            static const lv_point_precise_t body[4] = {{-12, -16}, {-12, -2}, {-2, 9}, {12, 15}};
            static const lv_point_precise_t ear[2] = {{-14, -17}, {-3, -17}}, mouth[2] = {{12, 16}, {14, 6}};
            static const lv_point_precise_t wave_l[3] = {{-27, -11}, {-33, 0}, {-27, 11}};
            static const lv_point_precise_t wave_r[3] = {{27, -11}, {33, 0}, {27, 11}};
            const int32_t sx = buzz ? ((t / 30) % 2 ? 4 : -4) : 0;
            const int32_t sy = buzz ? -2 : 0;
            const int32_t ox = DISPLAY_CX + sx, oy = DISPLAY_CY + s_base_y + sy + 4;
            note_line(0, body, 4, ox, oy);
            note_line(1, ear, 2, ox, oy);
            note_line(2, mouth, 2, ox, oy);
            if (buzz) {
                note_line(3, wave_l, 3, ox, oy);
                note_line(4, wave_r, 3, ox, oy);
            } else {
                lv_obj_add_flag(s_nline[3], LV_OBJ_FLAG_HIDDEN);
                lv_obj_add_flag(s_nline[4], LV_OBJ_FLAG_HIDDEN);
            }
        } else {
            note_hide_all();
        }
        note_caption(t, 300, 19600);
        break;
    }
    case FACE_SCENE_BALL: {
        /* the ball comes in (dropped from above, or from the friend's side), bounces about,
         * then rolls off towards the friend or, caught, bounces to a stop; the eyes follow it */
        const int32_t from = s_ball_from, to = s_ball_to;
        const float start_x = from ? from * 180.0f : -24.0f;
        const float in_x = from ? from * 55.0f : -24.0f;
        const float mid_x = to ? -to * 45.0f : 0.0f;          /* a wind-up away from the exit */
        float bx, by;
        if (t < 1000) {
            bx = (float)seg(t, 0, 1000, (int32_t)start_x, (int32_t)in_x);
        } else if (t < 2900) {
            const float p = (t - 1000) / 1900.0f;
            bx = in_x + (mid_x - in_x) * p + 32.0f * sinf(p * 6.2832f);
        } else if (to) {
            const float p = (t - 2900) / (float)(FACE_BALL_EXIT_MS - 2900);
            bx = mid_x + (to * 190.0f - mid_x) * p * (0.4f + 0.6f * p);   /* speeding up */
        } else {
            bx = mid_x;
        }
        /* bounces: a parabola per bounce; it comes in from a side mid-air, from above falling */
        float height = 62.0f;
        uint32_t tb = from ? t + BALL_BOUNCE_MS / 2 : t;
        if (!to && t > 2500) {
            height = t >= 3600 ? 0.0f : 62.0f * (3600 - t) / 1100.0f;    /* caught: it settles */
        }
        float f = 0.5f;                                      /* bounce phase, 0/1 = on the floor */
        if (!from && t < 450) {
            const float q = t / 450.0f;
            by = -110.0f + (BALL_FLOOR + 110.0f) * q * q;     /* falling in from the top */
        } else {
            if (!from) {
                tb = t - 450;
            }
            f = (tb % BALL_BOUNCE_MS) / (float)BALL_BOUNCE_MS;
            by = BALL_FLOOR - height * 4.0f * f * (1.0f - f);
        }
        const bool squash = height > 8.0f && (f < 0.06f || f > 0.94f);
        if (bx > -175.0f && bx < 175.0f) {
            small_dot((int32_t)bx, (int32_t)by + (squash ? 2 : 0), squash ? BALL_D + 4 : BALL_D,
                      squash ? BALL_D - 4 : BALL_D, s_ball_color);
        } else {
            lv_obj_add_flag(s_fly, LV_OBJ_FLAG_HIDDEN);       /* off screen: "in flight" */
        }
        s_gaze_x = clamp32((int32_t)(bx * 0.22f), -34, 34);
        s_gaze_y = clamp32((int32_t)((by - s_base_y) * 0.25f), -16, 16);
        if (!to && t >= 3700) {                              /* caught: a pleased blink */
            s_blink = t < 3950 ? seg(t, 3700, 3820, 0, 1000) - seg(t, 3820, 3950, 0, 1000) : 0;
        }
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
    const face_scene_t prev = s_scene;
    s_scene = FACE_SCENE_NONE;
    if (s_scene_timer) {
        lv_timer_pause(s_scene_timer);
    }
    lv_obj_add_flag(s_fly, LV_OBJ_FLAG_HIDDEN);
    for (int i = 0; i < BOOK_PARTS; i++) {
        lv_obj_add_flag(s_book[i], LV_OBJ_FLAG_HIDDEN);
    }
    for (int i = 0; i < 18; i++) {
        lv_obj_add_flag(s_puff[i], LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_add_flag(s_word, LV_OBJ_FLAG_HIDDEN);
    for (int i = 0; i < CONFETTI_N; i++) {
        lv_obj_add_flag(s_confetti[i], LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_add_flag(s_drink, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_bubble, LV_OBJ_FLAG_HIDDEN);
    for (int i = 0; i < GLASS_LINES; i++) {
        lv_obj_add_flag(s_glass[i], LV_OBJ_FLAG_HIDDEN);
    }
    note_hide_all();
    if (face_scene_is_notification(prev)) {
        /* the notification scenes recolour the eyes: back to the mood style */
        for (int i = 0; i < 2; i++) {
            lv_obj_set_style_bg_color(s_eye[i], lv_color_hex(col(&s_styles[s_mood])), 0);
            lv_obj_set_style_radius(s_eye[i], s_styles[s_mood].radius, 0);
        }
    }
    for (int i = 0; i < 2; i++) {
        lv_obj_remove_flag(s_lid[i], LV_OBJ_FLAG_HIDDEN);
    }
    s_roll_x = 0;
    s_roll_deg10 = 0;
    s_roll_pct = 100;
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
        lv_obj_set_style_bg_color(s_eye[i], lv_color_hex(col(st)), 0);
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
        lv_obj_set_style_text_color(s_zzz[i], lv_color_hex(s_pet_color), 0);
        lv_obj_add_flag(s_zzz[i], LV_OBJ_FLAG_HIDDEN);
    }
    /* book parts: width and colour of each thick line */
    static const struct { uint8_t w; uint32_t color; bool round; } book[BOOK_PARTS] = {
        [BOOK_COVER] = {62, 0x2F6FDE, false}, [BOOK_PAGES] = {6, 0xF2E8D5, false},
        [BOOK_SPINE] = {9, 0x1D4AA0, false},  [BOOK_TITLE] = {10, 0xF5C542, true},
        [BOOK_TITLE2] = {4, 0xF5C542, true},  [BOOK_TURN] = {6, 0xF2E8D5, true},
    };
    for (int i = 0; i < BOOK_PARTS; i++) {
        s_book[i] = lv_line_create(s_face);
        lv_obj_set_pos(s_book[i], 0, 0);
        lv_obj_set_style_line_width(s_book[i], book[i].w, 0);
        lv_obj_set_style_line_color(s_book[i], lv_color_hex(book[i].color), 0);
        lv_obj_set_style_line_rounded(s_book[i], book[i].round, 0);
        lv_obj_add_flag(s_book[i], LV_OBJ_FLAG_HIDDEN);
    }
    for (int i = 0; i < 18; i++) {
        s_puff[i] = lv_obj_create(s_face);
        lv_obj_remove_style_all(s_puff[i]);
        lv_obj_set_style_radius(s_puff[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(s_puff[i], i < 6 ? lv_color_white() : lv_color_black(), 0);
        if (i >= 12) {
            /* a big rainbow seen through the cloud: every circle has the same radial
             * gradient with hard stops, centred at the same point below the cloud */
            static const uint32_t band[6] = {0xAF52DE, 0x0A84FF, 0x34C759, 0xFFCC00, 0xFF9500, 0xFF3B30};
            lv_color_t colors[12];
            uint8_t fracs[12];
            for (int k = 0; k < 6; k++) {
                colors[2 * k] = colors[2 * k + 1] = lv_color_hex(band[k]);
                fracs[2 * k] = (uint8_t)((RAINBOW_IN + k * RAINBOW_BAND) * 255 / RAINBOW_OUT);
                fracs[2 * k + 1] = (uint8_t)((RAINBOW_IN + (k + 1) * RAINBOW_BAND) * 255 / RAINBOW_OUT);
            }
            lv_gradient_init_stops(&s_puff_grad[i - 12], colors, NULL, fracs, 12);
        }
        lv_obj_add_flag(s_puff[i], LV_OBJ_FLAG_HIDDEN);
    }
    for (int i = 0; i < CONFETTI_N; i++) {
        static const uint32_t col[7] = {0xFF3B30, 0xFF9500, 0xFFCC00, 0x34C759, 0x0A84FF, 0xAF52DE, 0xFFFFFF};
        s_confetti[i] = lv_obj_create(s_face);
        lv_obj_remove_style_all(s_confetti[i]);
        lv_obj_set_style_bg_opa(s_confetti[i], LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(s_confetti[i], lv_color_hex(col[i % 7]), 0);   /* positions are random */
        lv_obj_set_style_radius(s_confetti[i], 1, 0);
        lv_obj_add_flag(s_confetti[i], LV_OBJ_FLAG_HIDDEN);
    }
    /* glass: the drink (a plain box) under the lines; straw, drink in the straw, shine, glass */
    s_drink = lv_obj_create(s_face);
    lv_obj_remove_style_all(s_drink);
    lv_obj_set_style_bg_opa(s_drink, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_drink, lv_color_hex(DRINK_COLOR), 0);
    lv_obj_set_style_radius(s_drink, 3, 0);
    lv_obj_add_flag(s_drink, LV_OBJ_FLAG_HIDDEN);
    static const struct { uint8_t w; uint32_t color; lv_opa_t opa; } glass[GLASS_LINES] = {
        [GLASS_STRAW] = {7, 0xF4F4F4, LV_OPA_COVER}, [GLASS_SIP] = {3, DRINK_COLOR, LV_OPA_COVER},
        [GLASS_SHINE] = {3, 0xFFFFFF, 110},          [GLASS_CUP] = {4, 0xBFE3FF, 220},
    };
    for (int i = 0; i < GLASS_LINES; i++) {
        s_glass[i] = lv_line_create(s_face);
        lv_obj_set_pos(s_glass[i], 0, 0);
        lv_obj_set_style_line_width(s_glass[i], glass[i].w, 0);
        lv_obj_set_style_line_color(s_glass[i], lv_color_hex(glass[i].color), 0);
        lv_obj_set_style_line_opa(s_glass[i], glass[i].opa, 0);
        lv_obj_set_style_line_rounded(s_glass[i], true, 0);
        lv_obj_add_flag(s_glass[i], LV_OBJ_FLAG_HIDDEN);
    }
    /* bubble: transparent circle with a thin border and a small shine (2 objects) */
    s_bubble = lv_obj_create(s_face);
    lv_obj_remove_style_all(s_bubble);
    lv_obj_set_style_bg_opa(s_bubble, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_bubble, 2, 0);
    lv_obj_set_style_border_color(s_bubble, lv_color_hex(0xCFEFFF), 0);
    lv_obj_set_style_border_opa(s_bubble, 230, 0);
    lv_obj_set_style_radius(s_bubble, LV_RADIUS_CIRCLE, 0);
    lv_obj_add_flag(s_bubble, LV_OBJ_FLAG_HIDDEN);
    s_bshine = lv_obj_create(s_bubble);
    lv_obj_remove_style_all(s_bshine);
    lv_obj_set_style_bg_opa(s_bshine, 190, 0);
    lv_obj_set_style_bg_color(s_bshine, lv_color_white(), 0);
    lv_obj_set_style_radius(s_bshine, LV_RADIUS_CIRCLE, 0);
    /* notification scenes: hidden pool (8 lines, 6 dots, 1 caption), restyled when a scene starts */
    for (int i = 0; i < NOTE_LINES; i++) {
        s_nline[i] = lv_line_create(s_face);
        lv_obj_set_pos(s_nline[i], 0, 0);
        lv_obj_set_style_line_rounded(s_nline[i], true, 0);
        lv_obj_add_flag(s_nline[i], LV_OBJ_FLAG_HIDDEN);
    }
    for (int i = 0; i < NOTE_DOTS; i++) {
        s_ndot[i] = lv_obj_create(s_face);
        lv_obj_remove_style_all(s_ndot[i]);
        lv_obj_set_size(s_ndot[i], 8, 8);
        lv_obj_set_style_bg_opa(s_ndot[i], LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(s_ndot[i], lv_color_hex(NOTE_GMAIL_BLUE), 0);
        lv_obj_set_style_radius(s_ndot[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_add_flag(s_ndot[i], LV_OBJ_FLAG_HIDDEN);
    }
    s_nlbl = lv_label_create(s_face);
    lv_label_set_text_static(s_nlbl, s_ntext);
    lv_label_set_long_mode(s_nlbl, LV_LABEL_LONG_DOT);
    lv_obj_set_width(s_nlbl, 170);
    lv_obj_set_style_text_align(s_nlbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_nlbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_nlbl, lv_color_white(), 0);
    lv_obj_align(s_nlbl, LV_ALIGN_CENTER, 0, 70);
    lv_obj_add_flag(s_nlbl, LV_OBJ_FLAG_HIDDEN);
    s_word = lv_label_create(s_face);
    lv_label_set_text(s_word, "prrr");
    lv_obj_set_style_text_font(s_word, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(s_word, lv_color_white(), 0);
    lv_obj_add_flag(s_word, LV_OBJ_FLAG_HIDDEN);

    lv_rand_set_seed(esp_random());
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
        lv_obj_set_style_bg_color(s_eye[i], lv_color_hex(col(to)), 0);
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
    return mood < FACE_MOOD_COUNT ? col(&s_styles[mood]) : 0;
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

void face_set_color(uint32_t rgb)
{
    if (!s_face || rgb == s_pet_color) {
        return;
    }
    s_pet_color = rgb;
    for (int i = 0; i < 3; i++) {
        lv_obj_set_style_text_color(s_zzz[i], lv_color_hex(rgb), 0);
    }
    if (s_scene == FACE_SCENE_NONE) {
        face_set_mood(s_mood);      /* repaints eyes and mouth; a scene repaints them when it ends */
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
    if (scene == FACE_SCENE_CONFETTI) {
        for (int i = 0; i < CONFETTI_N; i++) {
            s_conf[i].x = (int16_t)lv_rand(0, 320) - 160;
            s_conf[i].delay = (int16_t)lv_rand(0, 2600);
            s_conf[i].sway = (int16_t)lv_rand(4, 16);
            s_conf[i].len = (int16_t)lv_rand(5, 9);
            s_conf[i].speed = lv_rand(55, 115) / 1000.0f;           /* px/ms */
            s_conf[i].sway_f = lv_rand(15, 45) / 10.0f;
            s_conf[i].flip_f = lv_rand(50, 120) / 10.0f;
            s_conf[i].phase = lv_rand(0, 628) / 100.0f;
        }
    }
    if (face_scene_is_notification(scene)) {
        note_start(scene);
    }
    /* the floating word of the scenes that have one */
    lv_label_set_text_static(s_word, scene == FACE_SCENE_HICCUP ? "hic!" : scene == FACE_SCENE_SHIVER ? "brrr"
                                   : scene == FACE_SCENE_CUCKOO ? "cucu'!" : scene == FACE_SCENE_PEEK ? "?" : "prrr");
    lv_obj_set_style_text_color(s_word, lv_color_hex(scene == FACE_SCENE_SHIVER ? ICY : 0xFFFFFF), 0);
    lv_timer_resume(s_scene_timer);
    scene_frame(0);
}

void face_set_notify_text(const char *text)
{
    snprintf(s_ntext, sizeof(s_ntext), "%s", text ? text : "");
}

void face_set_notify_app(face_note_app_t app)
{
    s_napp = app < FACE_NOTE_COUNT ? app : FACE_NOTE_GENERIC;
}

/* restyle the pooled objects for a notification scene */
static void note_start(face_scene_t scene)
{
    lv_label_set_text_static(s_nlbl, s_ntext);     /* refresh after the text changed */
    note_dot_style(0, 8, NOTE_GMAIL_BLUE, 0);       /* the typing dots, unless an icon restyles them */
    note_dot_style(1, 8, NOTE_GMAIL_BLUE, 0);
    note_dot_style(2, 8, NOTE_GMAIL_BLUE, 0);
    const face_note_app_t app = s_napp;
    s_napp = FACE_NOTE_GENERIC;                     /* one-shot, like a scene started from elsewhere */
    s_nicon = app;
    if (s_nicon == FACE_NOTE_GENERIC && scene == FACE_SCENE_NOTIFY_MAIL) {
        s_nicon = FACE_NOTE_GMAIL;
    }
    if (scene == FACE_SCENE_NOTIFY_CALL) {
        /* the ringing handset, in the app's colour for a chat app's call */
        const uint32_t c = face_note_app_color(app);
        const uint32_t hc = c && app != FACE_NOTE_OUTLOOK ? c : NOTE_CALL_GREEN;
        note_style(0, 9, hc);
        note_style(1, 15, hc);
        note_style(2, 15, hc);
        note_style(3, 4, 0xFFFFFF);
        note_style(4, 4, 0xFFFFFF);
        return;
    }
    const uint32_t eye = s_nicon == FACE_NOTE_GENERIC ? s_pet_color : s_note_icons[s_nicon].eye;
    for (int i = 0; i < 2; i++) {
        const int l = i * 4;
        switch (s_nicon) {
        case FACE_NOTE_GMAIL:
            note_style(l, 6, NOTE_GMAIL_BLUE);
            note_style(l + 1, 6, NOTE_GMAIL_GREEN);
            note_style(l + 2, 4, NOTE_GMAIL_YELLOW);
            note_style(l + 3, 5, NOTE_GMAIL_RED);
            break;
        case FACE_NOTE_OUTLOOK:
            note_style(l, 5, 0x7FC4F5);
            note_style(l + 1, 5, 0x7FC4F5);
            note_style(l + 2, 4, 0x7FC4F5);
            note_style(l + 3, 5, 0xFFFFFF);
            break;
        case FACE_NOTE_GENERIC:
        case FACE_NOTE_SMS:
            note_style(l, 7, eye);
            note_style(l + 1, 7, eye);
            note_style(l + 2, 4, eye);
            break;
        case FACE_NOTE_WHATSAPP:
            note_style(l, 7, eye);
            note_style(l + 1, 7, eye);
            note_style(l + 2, 4, eye);
            note_style(l + 3, 6, 0xFFFFFF);
            break;
        case FACE_NOTE_TELEGRAM:
            note_style(l, 4, 0xFFFFFF);
            note_style(l + 1, 4, 0xFFFFFF);
            break;
        case FACE_NOTE_INSTAGRAM:
            note_style(l, 4, 0xFFFFFF);
            note_style(l + 1, 4, 0xFFFFFF);
            break;
        case FACE_NOTE_MESSENGER:
            note_style(l, 7, eye);
            note_style(l + 1, 7, eye);
            note_style(l + 2, 4, eye);
            note_style(l + 3, 5, 0xFFFFFF);
            break;
        case FACE_NOTE_FACEBOOK:
            note_style(l, 6, 0xFFFFFF);
            note_style(l + 1, 5, 0xFFFFFF);
            break;
        case FACE_NOTE_SIGNAL:
            note_style(l, 5, 0xFFFFFF);
            note_style(l + 1, 5, 0xFFFFFF);
            note_style(l + 2, 3, 0xFFFFFF);
            break;
        default:
            break;
        }
    }
    switch (s_nicon) {
    case FACE_NOTE_GENERIC:
        note_dot_style(0, 8, 0xFFFFFF, 0);          /* white dots on the pet-coloured bubble */
        note_dot_style(1, 8, 0xFFFFFF, 0);
        note_dot_style(2, 8, 0xFFFFFF, 0);
        break;
    case FACE_NOTE_OUTLOOK:
        note_dot_style(0, 14, 0xFFFFFF, 3);
        break;
    case FACE_NOTE_INSTAGRAM:
        note_dot_style(0, 16, 0xFFFFFF, 4);
        note_dot_style(1, 5, 0xFFFFFF, 0);
        break;
    case FACE_NOTE_SIGNAL:
        note_dot_style(0, 30, 0xFFFFFF, 0);
        break;
    case FACE_NOTE_WHATSAPP:
        note_dot_style(0, 10, 0xFFFFFF, 0);         /* handset ear and mouth */
        note_dot_style(1, 10, 0xFFFFFF, 0);
        break;
    default:
        break;
    }
}

void face_ball_setup(int from, int to)
{
    s_ball_from = (int8_t)(from < 0 ? -1 : from > 0 ? 1 : 0);
    s_ball_to = (int8_t)(to < 0 ? -1 : to > 0 ? 1 : 0);
    /* a colour that stands out from the pet: light blue for warm pets, orange otherwise */
    const uint32_t r = s_pet_color >> 16 & 0xFF, b = s_pet_color & 0xFF;
    s_ball_color = r > b ? 0x4FC3FF : 0xFFA030;
}

face_scene_t face_scene_current(void)
{
    return s_scene;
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

