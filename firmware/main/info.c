#include "info.h"

#include <stdio.h>
#include <time.h>

#include "net.h"
#include "settings.h"
#include "weather.h"

static lv_obj_t *s_root;
static lv_obj_t *s_time;
static lv_obj_t *s_date;
static lv_obj_t *s_weather;
static lv_obj_t *s_net;

static const char *const DAYS[2][7] = {{"dom", "lun", "mar", "mer", "gio", "ven", "sab"},
                                        {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"}};
static const char *const MONTHS[2][12] = {{"gen", "feb", "mar", "apr", "mag", "giu",
                                           "lug", "ago", "set", "ott", "nov", "dic"},
                                          {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                           "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"}};

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_width(l, LV_PCT(100));
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(l, "");
    return l;
}

void info_create(lv_obj_t *parent)
{
    s_root = lv_obj_create(parent);
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(s_root, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);

    s_time = label(s_root, &lv_font_montserrat_48, 0xFFFFFF);
    lv_obj_align(s_time, LV_ALIGN_TOP_MID, 0, 8);
    s_date = label(s_root, &lv_font_montserrat_20, 0x9E9E9E);
    lv_obj_align(s_date, LV_ALIGN_TOP_MID, 0, 64);
    s_weather = label(s_root, &lv_font_montserrat_20, 0xFFFFFF);
    lv_obj_align(s_weather, LV_ALIGN_TOP_MID, 0, 96);
    s_net = label(s_root, &lv_font_montserrat_14, 0x757575);
    lv_obj_align(s_net, LV_ALIGN_BOTTOM_MID, 0, -6);
    lv_label_set_long_mode(s_net, LV_LABEL_LONG_WRAP);
}

void info_set_visible(bool visible)
{
    if (!s_root) {
        return;
    }
    if (visible) {
        info_update();
        lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_root);
    } else {
        lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    }
}

void info_update(void)
{
    if (!s_root) {
        return;
    }
    net_status_t net;
    weather_t w;
    settings_t cfg;
    net_get(&net);
    weather_get(&w);
    settings_get(&cfg);

    if (net.time_synced) {
        const time_t now = time(NULL);
        struct tm t;
        localtime_r(&now, &t);
        lv_label_set_text_fmt(s_time, "%02d:%02d", t.tm_hour, t.tm_min);
        lv_label_set_text_fmt(s_date, "%s %d %s", DAYS[cfg.lang][t.tm_wday], t.tm_mday,
                              MONTHS[cfg.lang][t.tm_mon]);
    } else {
        lv_label_set_text(s_time, "--:--");
        lv_label_set_text(s_date, tr("ora non sincronizzata", "time not synced"));
    }

    if (w.valid) {
        /* libc snprintf: LVGL's builtin printf has no float support */
        char line[80];
        snprintf(line, sizeof(line), "%.0f\xC2\xB0" "C  %s%s%s", (double)w.temp_c, weather_kind_display(w.kind),
                 cfg.place[0] ? "  -  " : "", cfg.place);
        lv_label_set_text(s_weather, line);
        lv_obj_set_style_text_color(s_weather, lv_color_hex(weather_kind_color(w.kind)), 0);
    } else {
        lv_label_set_text(s_weather, cfg.has_location ? tr("meteo in arrivo...", "weather coming...")
                                                      : tr("luogo non impostato", "location not set"));
        lv_obj_set_style_text_color(s_weather, lv_color_hex(0x9E9E9E), 0);
    }

    if (net.ap_on) {
        if (net.last_reason) {
            lv_label_set_text_fmt(s_net, "%s: %s\nWi-Fi %s  pw %s", cfg.ssid,
                                  cfg.lang ? net_reason_text_en(net.last_reason) : net_reason_text(net.last_reason),
                                  net.ap_ssid, net.ap_pass);
        } else {
            lv_label_set_text_fmt(s_net, "Wi-Fi %s  pw %s\nhttp://192.168.4.1", net.ap_ssid, net.ap_pass);
        }
        lv_obj_set_style_text_color(s_net, lv_color_hex(0xFFB74D), 0);
    } else if (net.state == NET_CONNECTED) {
        lv_label_set_text_fmt(s_net, "%s.local  -  %s", net.host, net.ip);
        lv_obj_set_style_text_color(s_net, lv_color_hex(0x757575), 0);
    } else {
        lv_label_set_text_fmt(s_net, tr("Wi-Fi: connessione a %s...", "Wi-Fi: connecting to %s..."), cfg.ssid);
        lv_obj_set_style_text_color(s_net, lv_color_hex(0x757575), 0);
    }
}
