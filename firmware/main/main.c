/*
 * F1d0 - desktop buddy firmware for Waveshare ESP32-C6-LCD-1.47.
 * Display + animated face + RGB LED + Wi-Fi (clock, weather, web page) + BLE phone presence.
 * Optional HLK-LD2410C presence radar (F1D0_HAS_RADAR).
 */

#include <time.h>

#include "app.h"
#include "ball.h"
#include "ble_app.h"
#include "ble_presence.h"
#include "button.h"
#include "display.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_lvgl_port.h"
#include "face.h"
#include "friends.h"
#include "netwatch.h"
#include "notify.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "info.h"
#include "rainbow.h"
#include "phone_wifi.h"
#include "mind.h"
#include "panel.h"
#include "led.h"
#include "net.h"
#include "ota.h"
#include "radar.h"
#include "settings.h"
#include "weather.h"
#include "web.h"

static const char *TAG = "f1d0";

#define TEST_CARD_MS    3000
#define MOOD_DEMO_MS    5000
#define LED_MAX         24      /* LED level at 100 % display brightness (it is very bright) */
#define LED_NIGHT       10      /* peak level of the sleep "breathing" */
#define LED_SETUP_RGB   0x29B6F6

#define F1D0_MOOD_DEMO  0       /* 1 = cycle all moods instead of the behaviour loop */
#define F1D0_HAS_RADAR  0       /* 1 = HLK-LD2410C wired (see docs/schema-radar.png) */

/* Behaviour */
#define LOOP_MS         100
#define AWAY_MS         300000  /* no presence (button / phone / radar) for this long -> asleep */
#define NIGHT_WAKE_MS   60000   /* at night a button press keeps it awake this long */
#define SURPRISE_MS     1200    /* on wake-up: surprised ... */
#define GREET_MS        3500    /* ... then happy until this time */
#define PET_MS          3000    /* short press while awake -> love */
#define RAINBOW_MS      3500    /* ... then a rainbow */
#define PLAY_MS         3000    /* double press -> play */
#define PLAY_STEP_MS    450
#define NAP_BLOCK_MS    (15 * 60 * 1000)  /* after waking up: no new nap for this long */
#define CLOSE_CM        45      /* radar: closer than this -> love */
#define FIDGET_MIN_MS   15000   /* idle: random short mood every 15..40 s */
#define FIDGET_MAX_MS   40000
#define FIDGET_LEN_MS   2500
#define INFO_EVERY_MS   60000   /* idle: glance at the clock/weather screen ... */
#define INFO_LEN_MS     5000    /* ... for this long */
#define INFO_LONG_MS    8000    /* long press / web request */
#define SETUP_EVERY_MS  20000   /* setup AP on: face shown this long between the QR codes */
#define STATS_MS        15000   /* 5 s hold: stats card */
#define QR_MS           25000   /* 10 s hold / setup AP: each QR code */
#define QR_APP_MS       60000   /* the companion-app pairing QR code */
#define FIND_MS         3000    /* app "where are you?": surprised face, blinking LED */
#define CODE_QUIET_MS   1000    /* after confirming a pairing code the button rests this long */
#define FIND_LED_RGB    0xFFFFFF
#define BRIGHT_ASLEEP   8
#define FRIEND_GREET_S  600     /* a friend back after this long (or met for the first time): a greeting */

/* ---- state shared with other tasks (web server) ---- */

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static face_mood_t s_manual = FACE_MOOD_COUNT;    /* COUNT = auto */
static int64_t s_manual_until_us;                 /* 0 = no expiry */
static int64_t s_info_until_us;
static app_status_t s_status = {.mood = FACE_MOOD_COUNT};
static button_event_t s_poke;                     /* web "pet"/"play" */
static face_scene_t s_poke_scene;                 /* web scene request */
static int64_t s_find_until_us;                   /* app "where are you?" */
static bool s_pair_qr_req;                        /* web: show the app pairing QR code */

void app_set_manual_mood(face_mood_t mood, uint32_t ms)
{
    portENTER_CRITICAL(&s_lock);
    s_manual = mood;
    s_manual_until_us = (mood != FACE_MOOD_COUNT && ms) ? esp_timer_get_time() + ms * 1000LL : 0;
    portEXIT_CRITICAL(&s_lock);
    ESP_LOGI(TAG, "manual mood: %s", mood == FACE_MOOD_COUNT ? "auto" : face_mood_name(mood));
}

void app_show_info(uint32_t ms)
{
    portENTER_CRITICAL(&s_lock);
    s_info_until_us = esp_timer_get_time() + ms * 1000LL;
    portEXIT_CRITICAL(&s_lock);
}

void app_poke(int button_event)
{
    portENTER_CRITICAL(&s_lock);
    s_poke = (button_event_t)button_event;
    portEXIT_CRITICAL(&s_lock);
}

void app_play_scene(face_scene_t scene)
{
    portENTER_CRITICAL(&s_lock);
    s_poke_scene = scene;
    portEXIT_CRITICAL(&s_lock);
}

void app_get_status(app_status_t *out)
{
    portENTER_CRITICAL(&s_lock);
    *out = s_status;
    out->manual_timed = s_manual != FACE_MOOD_COUNT && s_manual_until_us != 0;
    portEXIT_CRITICAL(&s_lock);
}

void app_find(void)
{
    app_set_manual_mood(FACE_MOOD_SURPRISED, FIND_MS);
    portENTER_CRITICAL(&s_lock);
    s_find_until_us = esp_timer_get_time() + FIND_MS * 1000LL;
    portEXIT_CRITICAL(&s_lock);
}

void app_show_pair_qr(void)
{
    portENTER_CRITICAL(&s_lock);
    s_pair_qr_req = true;
    portEXIT_CRITICAL(&s_lock);
}

/* ---- outputs ---- */

static void apply_mood(face_mood_t mood)
{
    if (mood == s_status.mood) {
        return;
    }
    portENTER_CRITICAL(&s_lock);
    s_status.mood = mood;
    portEXIT_CRITICAL(&s_lock);
    if (lvgl_port_lock(0)) {
        face_set_mood(mood);
        lvgl_port_unlock();
    }
    ESP_LOGI(TAG, "mood=%s free_heap=%u min_free=%u", face_mood_name(mood),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_DEFAULT),
             (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_DEFAULT));
}

static void apply_info(bool show, bool refresh)
{
    static bool shown;
    if (show == shown && !(show && refresh)) {
        return;
    }
    if (lvgl_port_lock(0)) {
        if (show != shown) {
            face_set_visible(!show);
            info_set_visible(show);
            shown = show;
        } else {
            info_update();
        }
        lvgl_port_unlock();
    }
    portENTER_CRITICAL(&s_lock);
    s_status.info_shown = shown;
    portEXIT_CRITICAL(&s_lock);
}

/* long absence: after the greeting, hearts and then the rainbow (like a petting) */
static void big_welcome(bool *petting, uint32_t *pet_until, uint32_t now)
{
    *petting = true;
    *pet_until = now + GREET_MS + PET_MS;
    ESP_LOGI(TAG, "big welcome");
}

/* how a friend's scene is copied: another scene, or a short mood; pct = chance */
typedef struct {
    face_scene_t from, scene;
    face_mood_t mood;
    uint16_t ms;
    uint8_t pct;
} reaction_t;

static const reaction_t REACTIONS[] = {
    {FACE_SCENE_YAWN, FACE_SCENE_YAWN, FACE_MOOD_COUNT, 0, 70},         /* yawns are contagious */
    {FACE_SCENE_STRETCH, FACE_SCENE_STRETCH, FACE_MOOD_COUNT, 0, 40},
    {FACE_SCENE_SNEEZE, FACE_SCENE_NONE, FACE_MOOD_SURPRISED, 1500, 80},  /* "bless you!" */
    {FACE_SCENE_FART, FACE_SCENE_NONE, FACE_MOOD_SUSPICIOUS, 3000, 90},   /* "what a smell..." */
    {FACE_SCENE_CONFETTI, FACE_SCENE_CONFETTI, FACE_MOOD_COUNT, 0, 100},  /* party for two */
    {FACE_SCENE_HICCUP, FACE_SCENE_NONE, FACE_MOOD_HAPPY, 2000, 60},      /* it laughs */
    {FACE_SCENE_DRINK, FACE_SCENE_DRINK, FACE_MOOD_COUNT, 0, 30},         /* "me too!" */
};

static const reaction_t *reaction_for(face_scene_t scene)
{
    for (size_t i = 0; i < sizeof(REACTIONS) / sizeof(REACTIONS[0]); i++) {
        if (REACTIONS[i].from == scene) {
            return &REACTIONS[i];
        }
    }
    return NULL;
}

static void start_scene(face_scene_t scene, bool announce)
{
    if (lvgl_port_lock(0)) {
        face_play_scene(scene);
        lvgl_port_unlock();
    }
    ESP_LOGI(TAG, "scene=%s%s", face_scene_name(scene), announce ? "" : " (copying a friend)");
    if (announce) {
        friends_announce(scene);            /* reactions are not announced: no endless echo */
    }
    if (scene == FACE_SCENE_FLY) {
        mind_event(MIND_EV_FLY, 0);
    } else if (scene == FACE_SCENE_FART) {
        mind_event(MIND_EV_FART, 0);
    }
}

/* triple press: a surprise, any scene but never the same twice in a row */
static face_scene_t random_scene(void)
{
    static face_scene_t last;
    face_scene_t sc;
    do {
        sc = (face_scene_t)(1 + esp_random() % (FACE_SCENE_COUNT - 1));
    } while (sc == last || sc == FACE_SCENE_BALL || face_scene_is_notification(sc));  /* no ball, no notifications */
    last = sc;
    return sc;
}

static void apply_zzz(bool on)
{
    static bool shown;
    if (on != shown && lvgl_port_lock(0)) {
        face_set_zzz(on);
        shown = on;
        lvgl_port_unlock();
    }
}

static bool s_panel_reshow;     /* show the panel again (a new pairing QR code) */

static void apply_panel(panel_t panel, bool refresh)
{
    static panel_t shown = PANEL_NONE;
    if (s_panel_reshow && panel == shown && lvgl_port_lock(0)) {
        s_panel_reshow = false;
        panel_show(panel);
        lvgl_port_unlock();
    }
    if ((panel != shown || (refresh && (panel == PANEL_STATS || panel == PANEL_OTA))) && lvgl_port_lock(0)) {
        if (panel != shown) {
            static const char *const NAMES[] = {"none", "stats", "qr wifi", "qr web", "ota", "qr app", "pair code"};
            ESP_LOGI(TAG, "panel=%s", NAMES[panel]);
            panel_show(panel);
            shown = panel;
        } else {
            panel_refresh();
        }
        lvgl_port_unlock();
    }
}

static void apply_rainbow(bool show)
{
    static bool shown;
    if (show != shown && lvgl_port_lock(0)) {
        rainbow_set_visible(show);
        shown = show;
        lvgl_port_unlock();
    }
}

static void apply_brightness(uint8_t level)
{
    static int last = -1;
    if (level != last) {
        display_set_brightness(level);
        last = level;
    }
}

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static uint32_t rand_range(uint32_t lo, uint32_t hi)
{
    return lo + esp_random() % (hi - lo + 1);
}

static bool in_night(const settings_t *cfg)
{
    net_status_t net;
    net_get(&net);
    if (!net.time_synced || cfg->night_from == cfg->night_to) {
        return false;
    }
    const time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    const int h = t.tm_hour;
    return cfg->night_from < cfg->night_to ? (h >= cfg->night_from && h < cfg->night_to)
                                           : (h >= cfg->night_from || h < cfg->night_to);
}

/*
 * Mood selection, highest priority first:
 *   manual mood from the web page
 *   asleep (no presence for AWAY_MS, or night)   sleepy, backlight dimmed
 *   wake-up / phone arrives                      surprised, then happy
 *   short press while awake                      love for PET_MS ("petting"), then a rainbow
 *   double press while awake                     play: quick happy/wink/surprised for PLAY_MS
 *   radar: very close                            love
 *   idle fidget                                  short mood picked by mind.c from needs and weather
 * Sleep: nobody around for AWAY_MS, the night window, or a daytime nap when energy runs out
 * (only the button ends a nap early; it ends by itself once rested).
 *   otherwise                                    idle
 * The info screen (clock, weather) replaces the face on long press, on request, and now and then.
 */
/*
 * Notifications (notify.c queue -> mail / message / call scene on the face), decided here:
 *   - by day (or at night while it is awake after a button press) the scene plays at once over
 *     whatever is on: idle scenes, moods, greeting, petting, the info screen and the QR/stats panel
 *     are interrupted; a sleeping / dimmed display is woken (nap included) and stays awake as after
 *     any presence; a manual mood from the web page or a firmware update on screen is not touched
 *   - at night while asleep the screen stays dark: only the LED blinks (3 blinks for mail/message,
 *     until the call ends / 20 s for a call), and only if the LED is enabled in the settings
 *   - a call interrupts a mail/message scene; mail and message wait for the current notification
 *   - any button press during a notification silences it (a call: same as call_end) and is
 *     otherwise ignored
 *   - while it plays the LED pulses with the scene (red mail, blue message, green call; a known
 *     app: its colour)
 */
#define NOTIF_LED_ONLY_MS   1800
#define NOTIF_RGB_MAIL      0xEA4335
#define NOTIF_RGB_MESSAGE   0x4285F4
#define NOTIF_RGB_CALL      0x34C759

static bool s_web_ok;   /* web server up: part of "this firmware works" for the OTA rollback */

static void behaviour_loop(void)
{
    bool asleep = false;
    uint32_t last_seen = now_ms();
    uint32_t last_button = 0;
    uint32_t greet_start = 0;
    bool greeting = false;
    uint32_t pet_until = 0;
    bool petting = false;
    uint32_t rainbow_until = 0;
    uint32_t play_until = 0;
    typedef enum { SLEEP_NONE, SLEEP_ALONE, SLEEP_NIGHT, SLEEP_NAP } sleep_reason_t;
    sleep_reason_t sleep_reason = SLEEP_NONE;
    bool night_noted = false;
    uint32_t phone_left_at = 0;
    bool phone_ever = false;
    uint32_t nap_blocked_until = 0;
    face_scene_t pending_scene = FACE_SCENE_NONE;
    panel_t panel = PANEL_NONE;
    uint32_t panel_until = 0;
    bool celebrate_pending = false;
    uint32_t next_fidget = last_seen + rand_range(FIDGET_MIN_MS, FIDGET_MAX_MS);
    uint32_t fidget_until = 0;
    face_mood_t fidget = FACE_MOOD_IDLE;
    uint32_t next_info = last_seen + 10000;
    uint32_t last_info_refresh = 0;
    bool phone_was_near = false;
    weather_kind_t last_weather = WEATHER_UNKNOWN;
    uint32_t react_at = 0;                  /* a friend's scene to copy, at this time */
    const reaction_t *react = NULL;
    face_scene_t echo_scene = FACE_SCENE_NONE;   /* the scene being copied: not announced */
    uint32_t notif_until = 0;               /* a notification scene runs until this time */
    notify_type_t notif_type = NOTIFY_NONE; /* ... of this kind */
    uint32_t notif_led_until = 0;           /* LED pulses for the notification until this time */
    notify_type_t notif_led_type = NOTIFY_NONE;
    uint32_t notif_led_rgb = 0;             /* the app's colour (0 = by type) */
    notify_event_t notif_ev;
    bool notif_start = false;
    uint8_t play_session = 0;               /* our last play invitation to friends, 0 = none */
#if F1D0_HAS_RADAR
    bool last_uart_ok = false;
#endif

    apply_mood(FACE_MOOD_IDLE);

    while (true) {
        const uint32_t now = now_ms();
        const int64_t now_us = esp_timer_get_time();
        settings_t cfg;
        settings_get(&cfg);
        net_status_t net;
        net_get(&net);
        const bool night = in_night(&cfg);
        static uint32_t shown_color = 0xB15CFF;      /* the face starts with the default colour */
        if (cfg.color != shown_color && lvgl_port_lock(0)) {
            face_set_color(cfg.color);
            panel_set_color(cfg.color);
            lvgl_port_unlock();
            shown_color = cfg.color;
        }

        /* inputs */
        button_event_t btn = button_take_event();
        const bool physical = btn != BUTTON_NONE;   /* the real button, not a poke from the web / app */
        if (btn == BUTTON_NONE) {
            portENTER_CRITICAL(&s_lock);
            btn = s_poke;
            s_poke = BUTTON_NONE;
            portEXIT_CRITICAL(&s_lock);
        }
        static const char *const BTN_NAMES[] = {"none", "short", "long", "double", "hold 5 s", "hold 10 s", "triple"};
        if (btn != BUTTON_NONE) {
            ESP_LOGI(TAG, "button %s%s", BTN_NAMES[btn], asleep ? " (wake-up)" : "");
            last_button = now;
        }
        const bool pressed = btn != BUTTON_NONE;    /* any use of the button counts as presence */

        /* BLE pairing: a Numeric Comparison code waits on the display. Only the real button says
         * "yes" (a poke from the LAN must not approve a stranger); everything else waits. */
        ble_presence_t blep;
        ble_presence_get(&blep);
        static uint32_t code_quiet_until;
        if (blep.code >= 0) {
            if (physical) {
                ble_presence_code_reply(true);
                code_quiet_until = now + CODE_QUIET_MS;
            }
            btn = BUTTON_NONE;
        } else if ((int32_t)(code_quiet_until - now) > 0) {
            btn = BUTTON_NONE;
        }

        /* firmware update waiting on screen: a long press installs it (a deliberate gesture,
         * not the petting press), a short or double press cancels it; nothing else reacts */
        ota_tick();
        if (btn != BUTTON_NONE && ota_waiting_confirm()) {
            if (btn == BUTTON_LONG || btn == BUTTON_HOLD_STATS || btn == BUTTON_HOLD_QR) {
                ota_confirm();
            } else if (btn == BUTTON_SHORT || btn == BUTTON_DOUBLE || btn == BUTTON_TRIPLE) {
                ota_cancel();
            }
            btn = BUTTON_NONE;
        }
        ble_presence_pause(ota_busy());     /* the BLE scan halves the Wi-Fi throughput */
        /* keep this firmware (cancel the rollback) only once it has proved itself: network up
         * (home Wi-Fi or setup AP) and web server running, after 30 s */
        static bool ota_checked;
        if (!ota_checked && s_web_ok && (net.state == NET_CONNECTED || net.ap_on) && now_us > 30 * 1000000LL) {
            ota_mark_valid();
            ota_checked = true;
        }

        /* a button press silences a notification (and is not used for anything else) */
        if (btn != BUTTON_NONE && ((int32_t)(notif_until - now) > 0 || (int32_t)(notif_led_until - now) > 0)) {
            if (notif_type == NOTIFY_CALL || notif_led_type == NOTIFY_CALL) {
                notify_post(NOTIFY_CALL_END, NULL, NULL);
            }
            if ((int32_t)(notif_until - now) > 0 && lvgl_port_lock(0)) {
                face_set_mood(s_status.mood);       /* ends the scene, back to the mood */
                lvgl_port_unlock();
            }
            notif_until = notif_led_until = now;
            btn = BUTTON_NONE;
        }

        /* full-screen panels: 5 s hold = stats, 10 s hold = QR codes; any press closes them */
        static bool qr_cycle;                       /* the 10 s hold cycle: Wi-Fi, page, then the app */
        static bool qr_app_first;                   /* ... at home: the app first, then the page */
        portENTER_CRITICAL(&s_lock);
        const bool pair_qr_req = s_pair_qr_req;
        s_pair_qr_req = false;
        portEXIT_CRITICAL(&s_lock);
        if (btn == BUTTON_HOLD_STATS) {
            panel = PANEL_STATS;
            panel_until = now + STATS_MS;
            btn = BUTTON_NONE;
        } else if (btn == BUTTON_HOLD_QR) {
            qr_app_first = !net.ap_on && ble_presence_ready() && ble_app_pair_open() == ESP_OK;
            if (qr_app_first) {
                panel = PANEL_QR_APP;               /* the app QR first: it is the one people want */
                panel_until = now + QR_APP_MS;
            } else {
                panel = net.ap_on ? PANEL_QR_WIFI : PANEL_QR_WEB;
                panel_until = now + QR_MS;
                qr_cycle = true;
            }
            btn = BUTTON_NONE;
        } else if (btn != BUTTON_NONE && panel != PANEL_NONE) {
            panel = PANEL_NONE;
            btn = BUTTON_NONE;
        }
        if (panel != PANEL_NONE && (int32_t)(now - panel_until) >= 0) {
            if (panel == PANEL_QR_WIFI || (panel == PANEL_QR_APP && qr_app_first)) {
                panel = PANEL_QR_WEB;               /* then the web page */
                panel_until = now + QR_MS;
                qr_app_first = false;
            } else if (panel == PANEL_QR_WEB && qr_cycle && ble_presence_ready() && ble_app_pair_open() == ESP_OK) {
                panel = PANEL_QR_APP;               /* then the companion app (opens the pairing window) */
                panel_until = now + QR_APP_MS;
            } else {
                panel = PANEL_NONE;
            }
        }
        if (pair_qr_req && ble_app_pair_open() == ESP_OK) {
            s_panel_reshow = panel == PANEL_QR_APP;     /* already on screen: new secret, new code */
            panel = PANEL_QR_APP;
            panel_until = now + QR_APP_MS;
        }
        if (panel == PANEL_QR_APP && !ble_app_secret_active()) {
            panel = PANEL_NONE;                     /* paired (or the window closed): the code is spent */
        }
        if (panel != PANEL_QR_APP) {
            qr_app_first = false;
        }
        if (panel != PANEL_QR_WIFI && panel != PANEL_QR_WEB) {
            qr_cycle = false;
        }
        ble_presence_t ble;
        ble_presence_get(&ble);
        phone_wifi_t wp;
        phone_wifi_get(&wp);
        const bool phone_near = ble.near || wp.near;     /* Bluetooth or home Wi-Fi */
        const bool phone_arrived = phone_near && !phone_was_near;
        int32_t arrived_away_s = -1;
        if (phone_near != phone_was_near) {
            ESP_LOGI(TAG, "phone %s (ble %d, wifi %d)", phone_near ? "near" : "gone", ble.near, wp.near);
            phone_was_near = phone_near;
            if (phone_near) {
                arrived_away_s = phone_ever ? (int32_t)((now - phone_left_at) / 1000) : -1;
                mind_event(MIND_EV_ARRIVAL, arrived_away_s);
                phone_ever = true;
            } else {
                phone_left_at = now;
                mind_event(MIND_EV_LEFT, 0);
            }
        }
        bool present = pressed || phone_near;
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
        /* friends (other F1d0 boards introduced on the page) */
        friends_tick();
        friend_ev_t fe;
        while (friends_take_event(&fe)) {
            if (fe.kind == FRIEND_EV_ARRIVED) {
                const bool greet = fe.first || fe.away_s < 0 || fe.away_s >= FRIEND_GREET_S;
                ESP_LOGI(TAG, "friend near: %s%s", fe.name, fe.first ? " (first meeting)" : "");
                if (greet) {
                    mind_friend(fe.name, fe.first, fe.away_s);
                }
                if (greet && !asleep && !greeting && !petting) {
                    greeting = true;                /* surprised, then happy */
                    greet_start = now;
                    if (fe.first) {
                        big_welcome(&petting, &pet_until, now);     /* hearts and a rainbow */
                    }
                }
            } else if (fe.kind == FRIEND_EV_SCENE && !asleep && !react_at) {
                const reaction_t *r = reaction_for(fe.scene);
                if (r && esp_random() % 100 < r->pct) {
                    react = r;
                    react_at = now + rand_range(800, 2000);     /* a natural delay, on top of the BLE one */
                    ESP_LOGI(TAG, "friend %s: %s", fe.name, face_scene_name(fe.scene));
                }
            } else if (fe.kind == FRIEND_EV_MSG && fe.msg == FRIEND_MSG_PLAY) {
                /* a friend started playing: join in (not announced again: no echo) */
                if (!asleep && !s_status.manual && !greeting && !play_until && panel == PANEL_NONE && !ball_active()) {
                    play_until = now + PLAY_MS;
                    pet_until = 0;
                    petting = false;
                    rainbow_until = 0;
                    mind_played_with(fe.name, false);
                    friends_send(FRIEND_MSG_JOIN, fe.from, fe.session, 0, 0);
                    ESP_LOGI(TAG, "play: joining %s (session %02x)", fe.name, fe.session);
                } else {
                    ESP_LOGI(TAG, "play: %s invites, but busy%s", fe.name, asleep ? " (asleep)" : "");
                }
            } else if (fe.kind == FRIEND_EV_MSG && fe.msg == FRIEND_MSG_JOIN) {
                if (play_session && fe.session == play_session) {
                    ESP_LOGI(TAG, "play: %s joined in (session %02x)", fe.name, fe.session);
                    mind_played_with(fe.name, false);
                }
            } else if (fe.kind == FRIEND_EV_MSG && fe.msg == FRIEND_MSG_BALL) {
                ball_on_msg(&fe, now, !asleep);
            }
        }
        const bool company = present || friends_any_near();  /* before the night masking */
        /* at night only the button counts */
        if (night && !pressed) {
            present = false;
        }

        /* sleep / wake */
        if (!night) {
            night_noted = false;
        }
        if (asleep && night && sleep_reason != SLEEP_NIGHT) {
            sleep_reason = SLEEP_NIGHT;             /* a nap or a doze turned into the night */
            mind_set_napping(false);
            if (!night_noted) {
                night_noted = true;
                mind_event(MIND_EV_NIGHT, 0);
            }
        }
        if (present) {
            last_seen = now;
        }
        /* someone around does not end a nap: only the button does (or being rested) */
        const bool wake_by_presence = present && (pressed || sleep_reason != SLEEP_NAP);
        const bool nap_done = asleep && sleep_reason == SLEEP_NAP && mind_nap_over();
        if (asleep && (wake_by_presence || nap_done)) {
            const bool morning = sleep_reason == SLEEP_NIGHT && !night;
            if (sleep_reason == SLEEP_NAP || morning) {
                mind_event(MIND_EV_WOKE, 0);
            }
            asleep = false;
            sleep_reason = SLEEP_NONE;
            mind_set_napping(false);
            last_seen = now;                        /* give it a while before dozing again */
            nap_blocked_until = now + NAP_BLOCK_MS;
            greeting = true;
            greet_start = now;
            next_fidget = now + rand_range(FIDGET_MIN_MS, FIDGET_MAX_MS);
            if (phone_arrived && mind_big_welcome(arrived_away_s)) {
                big_welcome(&petting, &pet_until, now);
            } else if (morning || sleep_reason == SLEEP_NAP) {
                greeting = false;                   /* stretches instead of the surprised greeting */
                pending_scene = FACE_SCENE_STRETCH;
            }
        } else if (!asleep && present && btn == BUTTON_SHORT && !greeting) {
            pet_until = now + PET_MS;
            petting = true;
            rainbow_until = 0;
            play_until = 0;
            mind_event(MIND_EV_PET, 0);
        } else if (!asleep && present && btn == BUTTON_DOUBLE && !greeting) {
            play_until = now + PLAY_MS;
            pet_until = 0;
            petting = false;
            rainbow_until = 0;
            mind_event(MIND_EV_PLAY, 0);
            if (friends_any_near() && !ball_active()) {
                play_session = (uint8_t)(1 + esp_random() % 255);
                friends_send(FRIEND_MSG_PLAY, 0, play_session, 0, 0);     /* "come and play!" */
                ESP_LOGI(TAG, "play: inviting friends (session %02x)", play_session);
            }
        } else if (!asleep && present && btn == BUTTON_TRIPLE && !greeting) {
            pet_until = 0;                          /* the scene starts over the idle face */
            petting = false;
            rainbow_until = 0;
            play_until = 0;
            pending_scene = random_scene();
        } else if (!asleep && present && phone_arrived && !greeting) {
            if (mind_big_welcome(arrived_away_s)) {
                greeting = true;
                greet_start = now - SURPRISE_MS;    /* already awake: just the happy part */
                big_welcome(&petting, &pet_until, now);
            } else if (esp_random() % 3 != 0) {
                pending_scene = FACE_SCENE_CUCKOO;  /* peek-a-boo instead of the plain greeting */
            } else {
                greeting = true;
                greet_start = now - SURPRISE_MS;
            }
        } else if (!asleep) {
            sleep_reason_t why = SLEEP_NONE;
            if (night && now - last_button > NIGHT_WAKE_MS) {
                why = SLEEP_NIGHT;
            } else if (!night && mind_wants_nap() && (int32_t)(now - nap_blocked_until) >= 0 &&
                       (int32_t)(play_until - now) <= 0 && !petting) {
                why = SLEEP_NAP;
            } else if (now - last_seen > AWAY_MS) {
                why = SLEEP_ALONE;
            }
            if (why != SLEEP_NONE && (int32_t)(notif_until - now) <= 0) {
                ESP_LOGI(TAG, "falling asleep (%s)", why == SLEEP_NIGHT ? "night" : why == SLEEP_NAP ? "nap" : "nobody around");
                asleep = true;
                sleep_reason = why;
                greeting = false;
                pet_until = 0;
                petting = false;
                rainbow_until = 0;
                play_until = 0;
                fidget_until = 0;
                mind_set_napping(why == SLEEP_NAP);
                if (why == SLEEP_NIGHT) {
                    if (!night_noted) {
                        night_noted = true;
                        mind_event(MIND_EV_NIGHT, 0);
                    }
                } else {
                    mind_event(why == SLEEP_NAP ? MIND_EV_NAP : MIND_EV_ALONE, 0);
                }
            }
        }
        mind_tick(asleep, company, net.time_synced);
        if (netwatch_wants_restart()) {
            /* the Wi-Fi link stayed dead even after a rejoin: a clean start is the last resort */
            mind_save_now();
            ESP_LOGE(TAG, "restarting: Wi-Fi link stuck");
            vTaskDelay(pdMS_TO_TICKS(300));
            esp_restart();
        }

        /* manual override from the web page */
        portENTER_CRITICAL(&s_lock);
        if (s_manual != FACE_MOOD_COUNT && s_manual_until_us && now_us > s_manual_until_us) {
            s_manual = FACE_MOOD_COUNT;
        }
        const face_mood_t manual = s_manual;
        if (btn == BUTTON_LONG) {
            s_info_until_us = now_us + INFO_LONG_MS * 1000LL;
        }
        const bool info_requested = now_us < s_info_until_us;
        portEXIT_CRITICAL(&s_lock);

        /* weather turned bad/good: react once */
        weather_t w;
        weather_get(&w);
        if (w.valid && w.kind != last_weather) {
            if (last_weather != WEATHER_UNKNOWN) {
                mind_event(MIND_EV_WEATHER, w.kind);
            }
            if (last_weather != WEATHER_UNKNOWN && !asleep) {
                fidget = (w.kind == WEATHER_RAIN || w.kind == WEATHER_STORM) ? FACE_MOOD_SAD
                         : w.kind == WEATHER_CLEAR                           ? FACE_MOOD_HAPPY
                                                                             : FACE_MOOD_SURPRISED;
                fidget_until = now + FIDGET_LEN_MS;
                if (w.kind == WEATHER_RAIN || w.kind == WEATHER_FOG) {
                    pending_scene = FACE_SCENE_SNEEZE;      /* damp air: a sneeze after the sad face */
                } else if (w.kind == WEATHER_SNOW || w.kind == WEATHER_STORM) {
                    pending_scene = FACE_SCENE_SHIVER;      /* snow or a storm: a shiver */
                }
            }
            last_weather = w.kind;
        }

        if (mind_take_celebration()) {
            celebrate_pending = true;
        }
        if (celebrate_pending && !asleep && !greeting && !petting && manual == FACE_MOOD_COUNT &&
            (int32_t)(rainbow_until - now) <= 0) {
            celebrate_pending = false;              /* milestone: a rainbow, then confetti */
            rainbow_until = now + RAINBOW_MS;
            pending_scene = FACE_SCENE_CONFETTI;
        }

        /* copy a friend's scene, if nothing else is going on */
        if (react_at && (int32_t)(now - react_at) >= 0) {
            react_at = 0;
            if (!asleep && manual == FACE_MOOD_COUNT && !greeting && !petting && !play_until && !ball_active() &&
                panel == PANEL_NONE && !info_requested && !face_scene_active() && pending_scene == FACE_SCENE_NONE) {
                if (react->scene != FACE_SCENE_NONE) {
                    pending_scene = echo_scene = react->scene;
                } else {
                    fidget = react->mood;
                    fidget_until = now + react->ms;
                    if ((int32_t)(fidget_until + 2000 - next_fidget) > 0) {
                        next_fidget = fidget_until + 2000;
                    }
                }
            }
        }

        /* notifications: see the rules above behaviour_loop */
        {
            const bool notif_busy = (int32_t)(notif_until - now) > 0;
            if (notify_take(&notif_ev, notif_busy)) {
                const notify_type_t ty = notif_ev.type;
                /* a full-screen panel (stats, QR codes, pairing code) stays: the LED tells about it */
                const bool screen = !(night && asleep) && manual == FACE_MOOD_COUNT && !ota_busy() && !ota_waiting_confirm() &&
                                    panel == PANEL_NONE;
                ESP_LOGI(TAG, "notification: %s x%u%s", ty == NOTIFY_MAIL ? "mail" : ty == NOTIFY_MESSAGE ? "message" :
                         ty == NOTIFY_CALL ? "call" : "call end", notif_ev.count, screen ? "" : " (LED only)");
                if (ty == NOTIFY_CALL_END) {
                    if (notif_busy && notif_type == NOTIFY_CALL && lvgl_port_lock(0)) {
                        face_set_mood(s_status.mood);
                        lvgl_port_unlock();
                        notif_until = now;
                    }
                    if (notif_led_type == NOTIFY_CALL) {
                        notif_led_until = now;
                    }
                } else if (ty == NOTIFY_CALL && notif_busy && notif_type == NOTIFY_CALL) {
                    notif_led_until = now + NOTIFY_CALL_MS;      /* the same call ringing on: nothing to restart */
                } else if (screen) {
                    if (asleep) {
                        asleep = false;             /* wake up, as with any presence (no greeting) */
                        sleep_reason = SLEEP_NONE;
                        mind_set_napping(false);
                        nap_blocked_until = now + NAP_BLOCK_MS;
                    }
                    last_seen = now;
                    greeting = petting = false;
                    pet_until = rainbow_until = play_until = fidget_until = 0;
                    pending_scene = FACE_SCENE_NONE;
                    panel = PANEL_NONE;
                    portENTER_CRITICAL(&s_lock);
                    s_info_until_us = 0;
                    portEXIT_CRITICAL(&s_lock);
                    notif_type = ty;
                    notif_start = true;
                    const uint32_t len = face_scene_duration_ms(notify_scene(ty));
                    notif_until = now + len;
                    notif_led_type = ty;
                    notif_led_rgb = face_note_app_color(notif_ev.app_kind);
                    notif_led_until = now + len;
                    if ((int32_t)(now + len + FIDGET_MIN_MS - next_fidget) > 0) {
                        next_fidget = now + len + FIDGET_MIN_MS;
                    }
                } else {
                    notif_led_type = ty;            /* dark screen: just the LED */
                    notif_led_rgb = face_note_app_color(notif_ev.app_kind);
                    notif_led_until = now + (ty == NOTIFY_CALL ? NOTIFY_CALL_MS : NOTIF_LED_ONLY_MS);
                }
            }
        }
        const bool notif_active = (int32_t)(notif_until - now) > 0;

        /* mood */
        face_mood_t mood;
        if (manual != FACE_MOOD_COUNT) {
            mood = manual;
        } else if (notif_active) {
            mood = FACE_MOOD_IDLE;                  /* the notification scene is on the idle face */
        } else if (asleep) {
            mood = FACE_MOOD_SLEEPY;
        } else if (greeting && now - greet_start < SURPRISE_MS) {
            mood = FACE_MOOD_SURPRISED;
        } else if (greeting && now - greet_start < GREET_MS) {
            mood = FACE_MOOD_HAPPY;
        } else if (play_until && (int32_t)(play_until - now) <= 0 && !asleep) {
            /* play just ended: two times out of three a dizzy spell */
            play_until = 0;
            if (esp_random() % 3) {
                pending_scene = FACE_SCENE_DIZZY;
            }
            mood = FACE_MOOD_IDLE;
        } else if ((int32_t)(play_until - now) > 0) {
            static const face_mood_t play[] = {FACE_MOOD_HAPPY, FACE_MOOD_WINK, FACE_MOOD_SURPRISED, FACE_MOOD_HAPPY};
            mood = play[(now / PLAY_STEP_MS) % 4];
        } else if ((int32_t)(pet_until - now) > 0 || close) {
            greeting = false;
            mood = FACE_MOOD_LOVE;
        } else {
            greeting = false;
            if ((int32_t)(now - next_fidget) >= 0 && !ball_active()) {     /* no fidgets during a ball game */
                face_scene_t sc = mind_pick_scene();
                if (sc == FACE_SCENE_NONE && w.valid && w.temp_c < 5.0f && esp_random() % 4 == 0) {
                    sc = FACE_SCENE_SHIVER;             /* cold outside */
                }
                if (sc == FACE_SCENE_NONE && w.valid && w.temp_c > 27.0f && esp_random() % 4 == 0) {
                    sc = FACE_SCENE_DRINK;              /* hot outside: something cool */
                }
                if (sc != FACE_SCENE_NONE) {
                    pending_scene = sc;
                    fidget_until = 0;
                } else if (ball_maybe_start(now)) {
                    fidget_until = 0;                   /* bored and a friend near: a ball game */
                } else {
                    fidget = mind_pick_mood(&w);
                    fidget_until = now + FIDGET_LEN_MS;
                }
                next_fidget = now + rand_range(FIDGET_MIN_MS, FIDGET_MAX_MS) + face_scene_duration_ms(sc);
            }
            mood = (int32_t)(fidget_until - now) > 0 ? fidget : FACE_MOOD_IDLE;
        }
        apply_mood(mood);

        if (notif_start) {
            notif_start = false;
            char caption[32];
            notify_caption(&notif_ev, caption, sizeof(caption));
            if (lvgl_port_lock(0)) {
                face_set_notify_text(caption);
                face_set_notify_app(notif_ev.app_kind);
                face_play_scene(notify_scene(notif_type));
                lvgl_port_unlock();
            }
        }

        /* scenes: only over the plain idle face */
        portENTER_CRITICAL(&s_lock);
        if (s_poke_scene != FACE_SCENE_NONE) {
            pending_scene = s_poke_scene;
            s_poke_scene = FACE_SCENE_NONE;
        }
        portEXIT_CRITICAL(&s_lock);
        /* ball game with a friend: a leg starts over the plain idle face, like a scene */
        ball_tick(now, !asleep && manual == FACE_MOOD_COUNT && mood == FACE_MOOD_IDLE && !info_requested &&
                           panel == PANEL_NONE && !face_scene_active() && pending_scene == FACE_SCENE_NONE,
                  !asleep && manual == FACE_MOOD_COUNT);
        if (pending_scene != FACE_SCENE_NONE) {
            if (asleep || manual != FACE_MOOD_COUNT) {
                pending_scene = FACE_SCENE_NONE;
                echo_scene = FACE_SCENE_NONE;
            } else if (mood == FACE_MOOD_IDLE && !info_requested && panel == PANEL_NONE && !face_scene_active()) {
                start_scene(pending_scene, pending_scene != echo_scene);
                echo_scene = FACE_SCENE_NONE;
                /* no idle mood change on top of it: any face_set_mood() would cut the scene short
                 * (scenes chosen by mind_pick_scene already push next_fidget; these come from
                 * events or the web page) */
                const uint32_t after = now + face_scene_duration_ms(pending_scene) + FIDGET_MIN_MS;
                if ((int32_t)(after - next_fidget) > 0) {
                    next_fidget = after;
                }
                fidget_until = 0;
                pending_scene = FACE_SCENE_NONE;
            }
        }

        /* info screen */
        bool show_info = info_requested && !notif_active;
        /* the setup AP credentials are always shown: they are needed to reach the page.
         * First boot (no home network saved): the QR codes cycle on their own. Home network
         * saved but out of reach: the info screen shows the AP, the QR codes need the 10 s hold. */
        if (!asleep && manual == FACE_MOOD_COUNT && mood == FACE_MOOD_IDLE && (cfg.info_auto || net.ap_on) &&
            !face_scene_active() && !ball_active() && panel == PANEL_NONE && (int32_t)(now - next_info) >= 0) {
            if (net.ap_on && net.state == NET_SETUP) {
                panel = PANEL_QR_WIFI;
                panel_until = now + QR_MS;
                next_info = now + 2 * QR_MS + SETUP_EVERY_MS;
            } else {
                app_show_info(INFO_LEN_MS);
                next_info = now + INFO_EVERY_MS;
            }
        }
        const bool refresh = now - last_info_refresh >= 1000;
        if (refresh) {
            last_info_refresh = now;
        }
        apply_info(show_info, refresh);

        /* petting over: rainbow */
        if (petting && (int32_t)(now - pet_until) >= 0) {
            petting = false;
            rainbow_until = now + RAINBOW_MS;
        }
        const bool rainbow_on = !asleep && manual == FACE_MOOD_COUNT && (int32_t)(rainbow_until - now) > 0;
        apply_rainbow(rainbow_on);

        /* backlight */
        const panel_t shown_panel = ota_busy() || ota_waiting_confirm() ? PANEL_OTA
                                    : blep.code >= 0                      ? PANEL_PAIR_CODE
                                                                          : panel;
        apply_panel(shown_panel, refresh);
        const bool dim = asleep && manual == FACE_MOOD_COUNT && !show_info && shown_panel == PANEL_NONE;
        apply_brightness(dim ? BRIGHT_ASLEEP : cfg.brightness);
        apply_zzz(dim);

        /* LED under the display: mirrors what the screen shows */
        const uint8_t led_level = (uint8_t)(cfg.brightness * LED_MAX / 100);
        portENTER_CRITICAL(&s_lock);
        const bool finding = now_us < s_find_until_us;
        portEXIT_CRITICAL(&s_lock);
        if (finding) {
            led_set(LED_SOLID, FIND_LED_RGB, (now / 150) % 2 ? LED_MAX : 0);   /* "here I am", even with the LED off */
        } else if (!cfg.led_on) {
            led_set(LED_OFF, 0, 0);
        } else if ((int32_t)(notif_led_until - now) > 0) {
            /* notification: the LED pulses (call: fast); at night dimmer */
            const bool call = notif_led_type == NOTIFY_CALL;
            const bool on = (now / (call ? 250 : 350)) % 2 == 0;
            const uint32_t rgb = notif_led_rgb ? notif_led_rgb : call ? NOTIF_RGB_CALL
                                 : notif_led_type == NOTIFY_MAIL ? NOTIF_RGB_MAIL : NOTIF_RGB_MESSAGE;
            led_set(LED_SOLID, rgb, on ? (night ? LED_NIGHT : led_level) : 0);
        } else if (net.ap_on) {
            led_set(LED_BLINK, LED_SETUP_RGB, LED_MAX);                 /* waiting to be configured */
        } else if (show_info) {
            led_set(LED_SOLID, w.valid ? weather_kind_color(w.kind) : face_mood_color(mood), led_level);
        } else if (rainbow_on) {
            led_set(LED_RAINBOW, 0, led_level);
        } else if (dim) {
            led_set(cfg.led_night ? LED_BREATHE : LED_OFF, face_mood_color(FACE_MOOD_SLEEPY), LED_NIGHT);
        } else {
            led_set(LED_SOLID, face_mood_color(mood), led_level);
        }

        portENTER_CRITICAL(&s_lock);
        s_status.asleep = asleep;
        s_status.manual = manual != FACE_MOOD_COUNT;
        s_status.night = night;
        s_status.panel = shown_panel != PANEL_NONE;
        portEXIT_CRITICAL(&s_lock);

        vTaskDelay(pdMS_TO_TICKS(LOOP_MS));
    }
}

static void on_wifi_connected(void)
{
    weather_refresh();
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
    if (lvgl_port_lock(0)) {
        show_test_card(lv_display_get_screen_active(disp));
        lvgl_port_unlock();
    }
    /* Let LVGL push the first full frame before lighting up uninitialised GRAM */
    vTaskDelay(pdMS_TO_TICKS(100));
    display_set_brightness(80);

    ESP_ERROR_CHECK(settings_init());
    mind_init();
    friends_init();
    ble_app_init();
    ESP_ERROR_CHECK(button_init());
#if F1D0_HAS_RADAR
    ESP_ERROR_CHECK(radar_init());
#endif
    /* Connectivity is best effort: the buddy still works offline */
    settings_t cfg;
    settings_get(&cfg);
    if (weather_start() == ESP_OK && cfg.has_location) {
        weather_set_location(cfg.lat, cfg.lon);
    }
    if (net_start(on_wifi_connected) != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi unavailable");
    } else {
        s_web_ok = web_start() == ESP_OK;
        if (!s_web_ok) {
            ESP_LOGE(TAG, "web server unavailable");
        }
        if (phone_wifi_start() != ESP_OK) {
            ESP_LOGE(TAG, "Wi-Fi phone presence unavailable");
        }
        if (netwatch_start() != ESP_OK) {
            ESP_LOGE(TAG, "Wi-Fi health check unavailable");
        }
    }
    /* BLE is not needed while only the setup AP runs, and it would compete for the radio */
    net_status_t net;
    net_get(&net);
    if (net.state == NET_SETUP) {
        ESP_LOGI(TAG, "setup mode: BLE off");
    } else if (ble_presence_init() != ESP_OK) {
        ESP_LOGE(TAG, "BLE unavailable");
    }
    ESP_LOGI(TAG, "services up, free_heap=%u", (unsigned)heap_caps_get_free_size(MALLOC_CAP_DEFAULT));

    vTaskDelay(pdMS_TO_TICKS(TEST_CARD_MS));

    if (lvgl_port_lock(0)) {
        lv_obj_t *scr = lv_display_get_screen_active(disp);
        lv_obj_clean(scr);
        face_create(scr);
        rainbow_create(scr);    /* above the face, below the info screen */
        info_create(scr);
        panel_create(scr);      /* on top of everything */
        lvgl_port_unlock();
    }

#if F1D0_MOOD_DEMO
    /* Demo: cycle all moods, sensors ignored */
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
