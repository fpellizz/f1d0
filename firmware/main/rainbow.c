#include "rainbow.h"

#include "display.h"

/*
 * Rainbow shown after petting: concentric half arcs centred below the bottom edge,
 * swept open from left to right. Plain lv_arc objects: no layers, no extra buffers.
 */

#define BANDS        6
#define BAND_W       13                     /* px per colour band */
#define OUTER_R      150                    /* outer radius of the red band */
#define CENTER_Y     (DISPLAY_V_RES + 8)    /* arc centre, just below the screen */
#define SWEEP_MS     700
#define BAND_DELAY   90                     /* stagger between bands */

static const uint32_t s_colors[BANDS] = {0xFF3B30, 0xFF9500, 0xFFD60A, 0x34C759, 0x0A84FF, 0xAF52DE};

static lv_obj_t *s_root;
static lv_obj_t *s_band[BANDS];

static void sweep_cb(void *obj, int32_t v)
{
    lv_arc_set_angles(obj, 180, 180 + v);
}

void rainbow_create(lv_obj_t *parent)
{
    s_root = lv_obj_create(parent);
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(s_root, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

    for (int i = 0; i < BANDS; i++) {
        const int32_t r = OUTER_R - i * BAND_W;
        lv_obj_t *a = lv_arc_create(s_root);
        lv_obj_remove_style(a, NULL, LV_PART_KNOB);
        lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(a, 2 * r, 2 * r);
        lv_obj_set_pos(a, DISPLAY_H_RES / 2 - r, CENTER_Y - r);
        lv_arc_set_bg_angles(a, 180, 360);
        lv_arc_set_angles(a, 180, 180);
        lv_obj_set_style_arc_opa(a, LV_OPA_TRANSP, LV_PART_MAIN);
        lv_obj_set_style_arc_width(a, BAND_W + 1, LV_PART_INDICATOR);   /* +1: no seams */
        lv_obj_set_style_arc_rounded(a, false, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(a, lv_color_hex(s_colors[i]), LV_PART_INDICATOR);
        s_band[i] = a;
    }
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
}

void rainbow_set_visible(bool visible)
{
    if (!s_root) {
        return;
    }
    if (!visible) {
        for (int i = 0; i < BANDS; i++) {
            lv_anim_delete(s_band[i], sweep_cb);
        }
        lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    for (int i = 0; i < BANDS; i++) {
        lv_arc_set_angles(s_band[i], 180, 180);
        lv_anim_t an;
        lv_anim_init(&an);
        lv_anim_set_var(&an, s_band[i]);
        lv_anim_set_exec_cb(&an, sweep_cb);
        lv_anim_set_values(&an, 0, 180);
        lv_anim_set_duration(&an, SWEEP_MS);
        lv_anim_set_delay(&an, i * BAND_DELAY);
        lv_anim_set_path_cb(&an, lv_anim_path_ease_out);
        lv_anim_start(&an);
    }
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
}
