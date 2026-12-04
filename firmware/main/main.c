/*
 * F1d0 - desktop buddy firmware for Waveshare ESP32-C6-LCD-1.47.
 * Step 1+2: display bring-up, orientation/colour test card, animated face, RGB LED.
 */

#include "display.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "face.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "led.h"

static const char *TAG = "f1d0";

#define TEST_CARD_MS    4000
#define MOOD_DEMO_MS    5000
#define LED_DIM_SHIFT   4       /* LED = mood colour / 16 */

/*
 * Test card: lets a human check orientation and colour order at a glance.
 * Expected: "F1d0" top-left, bars red | green | blue from left to right.
 */
static void show_test_card(lv_obj_t *scr)
{
    lv_obj_set_style_bg_color(scr, lv_color_black(), 0);

    static const uint32_t colors[] = {0xFF0000, 0x00FF00, 0x0000FF};
    static const char *const names[] = {"R", "G", "B"};
    const int32_t bar_w = DISPLAY_H_RES / 3;

    for (int i = 0; i < 3; i++) {
        lv_obj_t *bar = lv_obj_create(scr);
        lv_obj_remove_style_all(bar);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(bar, lv_color_hex(colors[i]), 0);
        lv_obj_set_size(bar, bar_w, 70);
        lv_obj_align(bar, LV_ALIGN_BOTTOM_LEFT, i * bar_w, 0);

        lv_obj_t *lbl = lv_label_create(bar);
        lv_label_set_text(lbl, names[i]);
        lv_obj_set_style_text_color(lbl, lv_color_white(), 0);
        lv_obj_center(lbl);
    }

    lv_obj_t *title = lv_label_create(scr);
    lv_label_set_text(title, "F1d0");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(title, lv_color_white(), 0);
    lv_obj_align(title, LV_ALIGN_TOP_LEFT, 8, 6);

    lv_obj_t *corner = lv_label_create(scr);
    lv_label_set_text(corner, "top-right");
    lv_obj_set_style_text_color(corner, lv_color_hex(0xAAAAAA), 0);
    lv_obj_align(corner, LV_ALIGN_TOP_RIGHT, -6, 8);
}

void app_main(void)
{
    ESP_ERROR_CHECK(led_init());
    led_set_rgb(0, 0, 8);

    lv_display_t *disp = NULL;
    ESP_ERROR_CHECK(display_init(&disp));

    if (lvgl_port_lock(0)) {
        show_test_card(lv_display_get_screen_active(disp));
        lvgl_port_unlock();
    }
    /* Let LVGL push the first full frame before lighting up uninitialised GRAM */
    vTaskDelay(pdMS_TO_TICKS(100));
    display_set_brightness(80);
    vTaskDelay(pdMS_TO_TICKS(TEST_CARD_MS));

    if (lvgl_port_lock(0)) {
        lv_obj_t *scr = lv_display_get_screen_active(disp);
        lv_obj_clean(scr);
        face_create(scr);
        lvgl_port_unlock();
    }

    /* Demo: cycle moods until the radar drives them (step 3). */
    face_mood_t mood = FACE_MOOD_IDLE;
    while (true) {
        const uint32_t c = face_mood_color(mood);
        led_set_rgb(((c >> 16) & 0xFF) >> LED_DIM_SHIFT, ((c >> 8) & 0xFF) >> LED_DIM_SHIFT,
                    (c & 0xFF) >> LED_DIM_SHIFT);
        ESP_LOGI(TAG, "mood=%s free_heap=%u min_free=%u", face_mood_name(mood),
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_DEFAULT),
                 (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_DEFAULT));
        vTaskDelay(pdMS_TO_TICKS(MOOD_DEMO_MS));

        mood = (mood + 1) % FACE_MOOD_COUNT;
        if (lvgl_port_lock(0)) {
            face_set_mood(mood);
            lvgl_port_unlock();
        }
    }
}
