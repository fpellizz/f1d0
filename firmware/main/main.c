/*
 * F1d0 - desktop buddy firmware for Waveshare ESP32-C6-LCD-1.47.
 * Display + animated face + RGB LED. Mood follows the HLK-LD2410C presence radar
 * when fitted, otherwise the on-board BOOT button.
 */

#include "button.h"
#include "display.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_lvgl_port.h"
#include "face.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "led.h"
#include "radar.h"

static const char *TAG = "f1d0";

#define TEST_CARD_MS    4000
#define MOOD_DEMO_MS    5000
#define LED_DIM_SHIFT   4       /* LED = mood colour / 16 */

#define F1D0_MOOD_DEMO  0       /* 1 = cycle all moods instead of the behaviour loop */
#define F1D0_HAS_RADAR  0       /* 1 = HLK-LD2410C wired (see docs/schema-radar.png) */

/* Behaviour */
#define LOOP_MS         100
#if F1D0_HAS_RADAR
#define AWAY_MS         20000   /* no presence for this long -> sleepy + dim */
#else
#define AWAY_MS         300000  /* no button press for this long -> sleepy + dim */
#endif
#define SURPRISE_MS     1200    /* on wake-up: surprised ... */
#define GREET_MS        3500    /* ... then happy until this time */
#define PET_MS          3000    /* button press while awake -> love */
#define CLOSE_CM        45      /* radar: closer than this -> love */
#define FIDGET_MIN_MS   15000   /* idle: random short mood every 15..40 s */
#define FIDGET_MAX_MS   40000
#define FIDGET_LEN_MS   2500
#define BRIGHT_AWAKE    80
#define BRIGHT_ASLEEP   8

static face_mood_t s_current = FACE_MOOD_COUNT;   /* nothing applied yet */

static void apply_mood(face_mood_t mood)
{
    if (mood == s_current) {
        return;
    }
    s_current = mood;
    const uint32_t c = face_mood_color(mood);
    led_set_rgb(((c >> 16) & 0xFF) >> LED_DIM_SHIFT, ((c >> 8) & 0xFF) >> LED_DIM_SHIFT,
                (c & 0xFF) >> LED_DIM_SHIFT);
    if (lvgl_port_lock(0)) {
        face_set_mood(mood);
        lvgl_port_unlock();
    }
    ESP_LOGI(TAG, "mood=%s free_heap=%u min_free=%u", face_mood_name(mood),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_DEFAULT),
             (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_DEFAULT));
}

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static uint32_t rand_range(uint32_t lo, uint32_t hi)
{
    return lo + esp_random() % (hi - lo + 1);
}

/*
 * Mood selection, highest priority first:
 *   away > AWAY_MS              sleepy, backlight dimmed
 *   wake-up (presence/button)   surprised, then happy (greeting)
 *   button press while awake    love for PET_MS ("petting")
 *   radar: very close           love
 *   idle fidget                 short random mood now and then
 *   otherwise                   idle
 */
static void behaviour_loop(void)
{
    static const face_mood_t fidgets[] = {FACE_MOOD_HAPPY, FACE_MOOD_WINK, FACE_MOOD_SUSPICIOUS,
                                          FACE_MOOD_SURPRISED};
    bool asleep = false;
    uint32_t last_seen = now_ms();
    uint32_t greet_start = 0;
    bool greeting = false;
    uint32_t pet_until = 0;
    uint32_t next_fidget = last_seen + rand_range(FIDGET_MIN_MS, FIDGET_MAX_MS);
    uint32_t fidget_until = 0;
    face_mood_t fidget = FACE_MOOD_IDLE;
#if F1D0_HAS_RADAR
    bool last_uart_ok = false;
#endif

    apply_mood(FACE_MOOD_IDLE);

    while (true) {
        const uint32_t now = now_ms();
        const bool pressed = button_take_press();
        bool present = pressed;
        bool close = false;

#if F1D0_HAS_RADAR
        radar_data_t d;
        bool uart_ok = false;
        present |= radar_presence(&d, &uart_ok);
        close = uart_ok && d.target != RADAR_TARGET_NONE && d.detect_cm > 0 && d.detect_cm <= CLOSE_CM;
        if (uart_ok != last_uart_ok) {
            ESP_LOGI(TAG, "presence source: %s", uart_ok ? "UART reports" : "OUT pin");
            last_uart_ok = uart_ok;
        }
#endif

        if (pressed) {
            ESP_LOGI(TAG, "button press%s", asleep ? " (wake-up)" : "");
        }
        if (present) {
            last_seen = now;
            if (asleep) {
                asleep = false;
                greeting = true;
                greet_start = now;
                next_fidget = now + rand_range(FIDGET_MIN_MS, FIDGET_MAX_MS);
                display_set_brightness(BRIGHT_AWAKE);
            } else if (pressed && !greeting) {
                pet_until = now + PET_MS;
            }
        } else if (!asleep && now - last_seen > AWAY_MS) {
            asleep = true;
            greeting = false;
            pet_until = 0;
            fidget_until = 0;
            display_set_brightness(BRIGHT_ASLEEP);
        }

        face_mood_t mood;
        if (asleep) {
            mood = FACE_MOOD_SLEEPY;
        } else if (greeting && now - greet_start < SURPRISE_MS) {
            mood = FACE_MOOD_SURPRISED;
        } else if (greeting && now - greet_start < GREET_MS) {
            mood = FACE_MOOD_HAPPY;
        } else if ((int32_t)(pet_until - now) > 0 || close) {
            greeting = false;
            mood = FACE_MOOD_LOVE;
        } else {
            greeting = false;
            if ((int32_t)(now - next_fidget) >= 0) {
                fidget = fidgets[esp_random() % (sizeof(fidgets) / sizeof(fidgets[0]))];
                fidget_until = now + FIDGET_LEN_MS;
                next_fidget = now + rand_range(FIDGET_MIN_MS, FIDGET_MAX_MS);
            }
            mood = (int32_t)(fidget_until - now) > 0 ? fidget : FACE_MOOD_IDLE;
        }
        apply_mood(mood);

        vTaskDelay(pdMS_TO_TICKS(LOOP_MS));
    }
}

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
    ESP_ERROR_CHECK(button_init());
#if F1D0_HAS_RADAR
    ESP_ERROR_CHECK(radar_init());
#endif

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

#if F1D0_MOOD_DEMO
    /* Demo: cycle all moods, radar ignored */
    face_mood_t mood = FACE_MOOD_IDLE;
    while (true) {
        apply_mood(mood);
        vTaskDelay(pdMS_TO_TICKS(MOOD_DEMO_MS));
        mood = (mood + 1) % FACE_MOOD_COUNT;
    }
#else
    behaviour_loop();
#endif
}
