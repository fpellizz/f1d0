#include "panel.h"

#include <stdio.h>
#include <string.h>

#include "ble_app.h"
#include "ble_presence.h"
#include "mind.h"
#include "net.h"
#include "ota.h"
#include "settings.h"

#define QR_SIZE     150
#define TEXT_X      176             /* text column right of the QR code */
#define TEXT_W      (320 - TEXT_X - 6)

static const uint32_t NEED_COLOR[3] = {0xFFD54F, 0xFF6FA8, 0x4FC3F7};
static const char *const NEED_NAME[2][3] = {{"Energia", "Affetto", "Divertim."}, {"Energy", "Affection", "Fun"}};

static lv_obj_t *s_root;
static panel_t s_shown = PANEL_NONE;

/* stats card */
static lv_obj_t *s_stats;
static lv_obj_t *s_name, *s_sub, *s_char, *s_counts;
static lv_obj_t *s_bar[3], *s_val[3], *s_need[3];

/* QR page */
static lv_obj_t *s_qrpage;
static lv_obj_t *s_qr;
static lv_obj_t *s_qr_title, *s_qr_body, *s_qr_step;

/* firmware update */
static lv_obj_t *s_otapage, *s_ota_title, *s_ota_body, *s_ota_bar;

/* pairing code */
static lv_obj_t *s_codepage, *s_code_title, *s_code_digits, *s_code_body;

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, "");
    return l;
}

static lv_obj_t *page(lv_obj_t *parent)
{
    lv_obj_t *p = lv_obj_create(parent);
    lv_obj_remove_style_all(p);
    lv_obj_set_size(p, LV_PCT(100), LV_PCT(100));
    lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);
    return p;
}

void panel_create(lv_obj_t *parent)
{
    s_root = lv_obj_create(parent);
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(s_root, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);

    /* ---- stats card ---- */
    s_stats = page(s_root);
    s_name = label(s_stats, &lv_font_montserrat_28, 0xB15CFF);
    lv_obj_set_pos(s_name, 10, 4);
    s_sub = label(s_stats, &lv_font_montserrat_14, 0x9E9E9E);
    lv_obj_set_pos(s_sub, 12, 38);
    s_char = label(s_stats, &lv_font_montserrat_14, 0xE0E0E0);
    lv_obj_set_pos(s_char, 12, 56);
    for (int i = 0; i < 3; i++) {
        const int32_t y = 80 + i * 22;
        lv_obj_t *n = label(s_stats, &lv_font_montserrat_14, 0x9E9E9E);
        s_need[i] = n;
        lv_obj_set_pos(n, 12, y);
        s_bar[i] = lv_bar_create(s_stats);
        lv_obj_set_size(s_bar[i], 170, 10);
        lv_obj_set_pos(s_bar[i], 96, y + 4);
        lv_bar_set_range(s_bar[i], 0, 100);
        lv_obj_set_style_bg_color(s_bar[i], lv_color_hex(0x2A2D35), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(s_bar[i], LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_bg_color(s_bar[i], lv_color_hex(NEED_COLOR[i]), LV_PART_INDICATOR);
        lv_obj_set_style_radius(s_bar[i], 5, LV_PART_MAIN);
        lv_obj_set_style_radius(s_bar[i], 5, LV_PART_INDICATOR);
        s_val[i] = label(s_stats, &lv_font_montserrat_14, 0xE0E0E0);
        lv_obj_set_pos(s_val[i], 276, y);
    }
    s_counts = label(s_stats, &lv_font_montserrat_14, 0x9E9E9E);
    lv_obj_set_pos(s_counts, 12, 148);

    /* ---- QR page ---- */
    s_qrpage = page(s_root);
    s_qr = lv_qrcode_create(s_qrpage);
    lv_qrcode_set_size(s_qr, QR_SIZE);
    lv_qrcode_set_dark_color(s_qr, lv_color_black());
    lv_qrcode_set_light_color(s_qr, lv_color_white());
    /* white quiet zone around the code: phones need it to lock on */
    lv_obj_set_style_border_color(s_qr, lv_color_white(), 0);
    lv_obj_set_style_border_width(s_qr, 5, 0);
    lv_obj_set_pos(s_qr, 6, (172 - QR_SIZE - 10) / 2);

    s_qr_step = label(s_qrpage, &lv_font_montserrat_14, 0x9E9E9E);
    lv_obj_set_pos(s_qr_step, TEXT_X, 6);
    s_qr_title = label(s_qrpage, &lv_font_montserrat_20, 0xB15CFF);
    lv_obj_set_pos(s_qr_title, TEXT_X, 24);
    lv_obj_set_width(s_qr_title, TEXT_W);
    lv_label_set_long_mode(s_qr_title, LV_LABEL_LONG_WRAP);
    s_qr_body = label(s_qrpage, &lv_font_montserrat_14, 0xE0E0E0);
    lv_obj_set_pos(s_qr_body, TEXT_X, 74);
    lv_obj_set_width(s_qr_body, TEXT_W);
    lv_label_set_long_mode(s_qr_body, LV_LABEL_LONG_WRAP);

    /* ---- firmware update ---- */
    s_otapage = page(s_root);
    s_ota_title = label(s_otapage, &lv_font_montserrat_28, 0xB15CFF);
    lv_obj_set_pos(s_ota_title, 12, 10);
    lv_obj_set_width(s_ota_title, 296);
    lv_label_set_long_mode(s_ota_title, LV_LABEL_LONG_DOT);
    s_ota_body = label(s_otapage, &lv_font_montserrat_20, 0xE0E0E0);
    lv_obj_set_pos(s_ota_body, 12, 56);
    lv_obj_set_width(s_ota_body, 296);
    lv_label_set_long_mode(s_ota_body, LV_LABEL_LONG_WRAP);
    s_ota_bar = lv_bar_create(s_otapage);
    lv_obj_set_size(s_ota_bar, 296, 14);
    lv_obj_set_pos(s_ota_bar, 12, 140);
    lv_bar_set_range(s_ota_bar, 0, 100);
    lv_obj_set_style_bg_color(s_ota_bar, lv_color_hex(0x2A2D35), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_ota_bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_ota_bar, lv_color_hex(0xB15CFF), LV_PART_INDICATOR);
    lv_obj_set_style_radius(s_ota_bar, 7, LV_PART_MAIN);
    lv_obj_set_style_radius(s_ota_bar, 7, LV_PART_INDICATOR);

    /* ---- pairing code ---- */
    s_codepage = page(s_root);
    s_code_title = label(s_codepage, &lv_font_montserrat_20, 0xB15CFF);
    lv_obj_set_pos(s_code_title, 12, 8);
    s_code_digits = label(s_codepage, &lv_font_montserrat_48, 0xFFFFFF);
    lv_obj_set_width(s_code_digits, 320);
    lv_obj_set_style_text_align(s_code_digits, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(s_code_digits, 0, 42);
    s_code_body = label(s_codepage, &lv_font_montserrat_14, 0xE0E0E0);
    lv_obj_set_pos(s_code_body, 12, 108);
    lv_obj_set_width(s_code_body, 296);
    lv_label_set_long_mode(s_code_body, LV_LABEL_LONG_WRAP);
}

static void show_code(void)
{
    ble_presence_t b;
    ble_presence_get(&b);
    char text[16];
    const unsigned long c = b.code >= 0 ? (unsigned long)b.code % 1000000 : 0;
    snprintf(text, sizeof(text), "%03lu %03lu", c / 1000, c % 1000);
    lv_label_set_text(s_code_title, tr("Abbinamento Bluetooth", "Bluetooth pairing"));
    lv_label_set_text(s_code_digits, text);
    lv_label_set_text(s_code_body, tr("Il telefono mostra lo stesso numero? Premi il tasto per confermare.",
                                      "Does the phone show the same number? Press the button to confirm."));
}

/* texts are ASCII only: the fonts have no accents */
static void refresh_ota(void)
{
    ota_status_t st;
    ota_get(&st);
    char text[96];
    const bool bar = st.state == OTA_RECEIVING || st.state == OTA_DOWNLOADING;
    if (st.state == OTA_CONFIRM) {
        snprintf(text, sizeof(text), "%s %s?", tr("Installo", "Install"), st.version);
        lv_label_set_text(s_ota_title, text);
        snprintf(text, sizeof(text), tr("Tieni premuto il tasto 1 s per aggiornare, premilo e basta per annullare. (%lu s)",
                           "Hold the button for 1 s to update, just press it to cancel. (%lu s)"),
                 (unsigned long)((st.confirm_left_ms + 999) / 1000));
    } else if (st.state == OTA_INSTALLING) {
        lv_label_set_text(s_ota_title, tr("Aggiornamento", "Update"));
        snprintf(text, sizeof(text), tr("Installo %s e mi riavvio...", "Installing %s and restarting..."), st.version);
    } else {
        lv_label_set_text(s_ota_title, tr("Aggiornamento", "Update"));
        const char *what = st.state == OTA_DOWNLOADING ? tr("Scarico da GitHub", "Downloading from GitHub")
                                                       : tr("Ricevo il firmware", "Receiving firmware");
        if (st.progress >= 0) {
            snprintf(text, sizeof(text), tr("%s... %d%%\nNon spegnermi.", "%s... %d%%\nDo not switch me off."), what, st.progress);
        } else {
            snprintf(text, sizeof(text), tr("%s...\nNon spegnermi.", "%s...\nDo not switch me off."), what);
        }
    }
    lv_label_set_text(s_ota_body, text);
    if (bar) {
        lv_obj_remove_flag(s_ota_bar, LV_OBJ_FLAG_HIDDEN);
        lv_bar_set_value(s_ota_bar, st.progress > 0 ? st.progress : 0, LV_ANIM_OFF);
    } else {
        lv_obj_add_flag(s_ota_bar, LV_OBJ_FLAG_HIDDEN);
    }
}

void panel_refresh(void)
{
    if (s_shown == PANEL_OTA) {
        refresh_ota();
        return;
    }
    if (s_shown != PANEL_STATS) {
        return;
    }
    settings_t cfg;
    settings_get(&cfg);
    mind_state_t st;
    mind_get(&st);
    mind_memories_t mem;
    mind_get_memories(&mem);
    char text[96];

    const char *stage = cfg.lang ? mind_stage_name_en(st.stage) : mind_stage_name(st.stage);
    for (int i = 0; i < 3; i++) {
        lv_label_set_text(s_need[i], NEED_NAME[cfg.lang][i]);
    }
    lv_label_set_text(s_name, cfg.name[0] ? cfg.name : "F1d0");
    if (mem.born) {
        snprintf(text, sizeof(text), "%s, %lu %s", stage, (unsigned long)st.age_days,
                 st.age_days == 1 ? tr("giorno", "day") : tr("giorni", "days"));
    } else {
        snprintf(text, sizeof(text), tr("%s, appena nato", "%s, just born"), stage);
    }
    lv_label_set_text(s_sub, text);
    char ch[64];
    mind_personality_text_lang(ch, sizeof(ch), cfg.lang);
    snprintf(text, sizeof(text), "%s: %s", tr("Carattere", "Character"), ch);
    lv_label_set_text(s_char, text);
    const float need[3] = {st.energy, st.affection, st.fun};
    for (int i = 0; i < 3; i++) {
        lv_bar_set_value(s_bar[i], (int32_t)(need[i] + 0.5f), LV_ANIM_OFF);
        snprintf(text, sizeof(text), "%d", (int)(need[i] + 0.5f));
        lv_label_set_text(s_val[i], text);
    }
    snprintf(text, sizeof(text), tr("Carezze %lu   Giochi %lu   Puzzette %lu", "Pets %lu   Games %lu   Farts %lu"), (unsigned long)mem.pets,
             (unsigned long)mem.plays, (unsigned long)mem.farts);
    lv_label_set_text(s_counts, text);
}

/* Wi-Fi QR payload: special characters in SSID/password must be escaped with a backslash */
static void wifi_escape(char *out, size_t size, const char *in)
{
    size_t n = 0;
    for (; *in && n + 2 < size; in++) {
        if (strchr("\\;,:\"", *in)) {
            out[n++] = '\\';
        }
        out[n++] = *in;
    }
    out[n] = '\0';
}

static void show_qr(panel_t panel)
{
    net_status_t net;
    net_get(&net);
    settings_t cfg;
    settings_get(&cfg);
    const char *name = cfg.name[0] ? cfg.name : "F1d0";
    char data[128], text[160];

    const int steps = net.ap_on ? 3 : 2;
    if (panel == PANEL_QR_APP) {
        if (!ble_app_qr(data, sizeof(data))) {
            data[0] = '\0';
        }
        snprintf(text, sizeof(text), tr("%d di %d", "%d of %d"), steps, steps);
        lv_label_set_text(s_qr_step, text);
        snprintf(text, sizeof(text), tr("App di %s", "%s app"), name);
        lv_label_set_text(s_qr_title, text);
        lv_label_set_text(s_qr_body, tr("Inquadra con l'app F1d0, poi conferma il codice col tasto.",
                                        "Scan with the F1d0 app, then confirm the code with the button."));
        lv_qrcode_update(s_qr, data, strlen(data));
        memset(data, 0, sizeof(data));
        return;
    }
    if (panel == PANEL_QR_WIFI) {
        char ssid[40], pass[32];
        wifi_escape(ssid, sizeof(ssid), net.ap_ssid);
        wifi_escape(pass, sizeof(pass), net.ap_pass);
        snprintf(data, sizeof(data), "WIFI:T:WPA;S:%s;P:%s;;", ssid, pass);
        snprintf(text, sizeof(text), tr("1 di %d", "1 of %d"), steps);
        lv_label_set_text(s_qr_step, text);
        lv_label_set_text(s_qr_title, tr("Wi-Fi di F1d0", "F1d0 Wi-Fi"));
        snprintf(text, sizeof(text), tr("Inquadra con la fotocamera per collegarti.\nRete: %s\nPassword: %s",
                                           "Scan with the camera to connect.\nNetwork: %s\nPassword: %s"),
                 net.ap_ssid, net.ap_pass);
    } else {
        const bool setup = net.ap_on && net.state != NET_CONNECTED;
        const char *host = setup || !net.ip[0] ? "192.168.4.1" : net.ip;
        snprintf(data, sizeof(data), "http://%s/", host);
        snprintf(text, sizeof(text), tr("%d di %d", "%d of %d"), net.ap_on ? 2 : 1, steps);
        lv_label_set_text(s_qr_step, text);
        snprintf(text, sizeof(text), tr("Pagina di %s", "%s page"), name);
        lv_label_set_text(s_qr_title, text);
        if (setup) {
            /* the setup AP has no internet: Android keeps mobile data as default route */
            snprintf(text, sizeof(text), tr("Collegato al Wi-Fi di F1d0? Inquadra.\n%s\nNon carica? Spegni i dati mobili.",
                                           "On the F1d0 Wi-Fi? Scan.\n%s\nNot loading? Turn off mobile data."),
                     host);
        } else {
            snprintf(text, sizeof(text), tr("Inquadra per aprire la pagina (stessa rete Wi-Fi).\n%s",
                                           "Scan to open the page (same Wi-Fi network).\n%s"), host);
        }
    }
    lv_label_set_text(s_qr_body, text);
    lv_qrcode_update(s_qr, data, strlen(data));
}

void panel_show(panel_t panel)
{
    if (!s_root) {
        return;
    }
    s_shown = panel;
    if (panel == PANEL_NONE) {
        lv_obj_add_flag(s_root, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_add_flag(s_stats, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_qrpage, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_otapage, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_codepage, LV_OBJ_FLAG_HIDDEN);
    if (panel == PANEL_STATS) {
        lv_obj_remove_flag(s_stats, LV_OBJ_FLAG_HIDDEN);
        panel_refresh();
    } else if (panel == PANEL_OTA) {
        lv_obj_remove_flag(s_otapage, LV_OBJ_FLAG_HIDDEN);
        refresh_ota();
    } else if (panel == PANEL_PAIR_CODE) {
        lv_obj_remove_flag(s_codepage, LV_OBJ_FLAG_HIDDEN);
        show_code();
    } else {
        lv_obj_remove_flag(s_qrpage, LV_OBJ_FLAG_HIDDEN);
        show_qr(panel);
    }
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_root);
}

void panel_set_color(uint32_t rgb)
{
    if (!s_root) {
        return;
    }
    const lv_color_t c = lv_color_hex(rgb);
    lv_obj_set_style_text_color(s_name, c, 0);
    lv_obj_set_style_text_color(s_qr_title, c, 0);
    lv_obj_set_style_text_color(s_ota_title, c, 0);
    lv_obj_set_style_text_color(s_code_title, c, 0);
    lv_obj_set_style_bg_color(s_ota_bar, c, LV_PART_INDICATOR);
}
