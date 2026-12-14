#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/* Persistent user settings (NVS namespace "f1d0"). */
typedef struct {
    char ssid[33];
    char pass[65];          /* in RAM only: on flash it lives encrypted in the Wi-Fi vault */
    char tz[48];            /* POSIX TZ string, e.g. "CET-1CEST,M3.5.0,M10.5.0/3" */
    char place[32];         /* label only, shown on the info screen */
    char name[24];          /* the pet's name (ASCII: the display fonts have no accents) */
    char animal[12];        /* the pet's animal on the web page: "cat", "dog", ... */
    uint8_t sex;            /* 0 = not set (Italian texts then use the masculine), 1 = male, 2 = female */
    uint8_t lang;           /* display language: 0 = Italian, 1 = English (ASCII only: no accents in the fonts) */
    uint32_t color;         /* the pet's colour (eyes, mouth, LED, page accent), 0xRRGGBB */
    bool has_location;
    float lat;
    float lon;
    uint8_t brightness;     /* awake backlight, 5-100 % */
    uint8_t night_from;     /* night (sleep) window, hours 0-23; equal = disabled */
    uint8_t night_to;
    bool info_auto;         /* show the clock/weather screen periodically when idle */
    bool led_on;            /* on-board RGB LED mirrors the face */
    bool led_night;         /* while asleep: breathe (true) or off */
    bool has_phone;         /* phone registered for Wi-Fi presence */
    uint32_t phone_ip;      /* its last IP, network byte order */
    uint8_t phone_mac[6];
    char notify_token[17];  /* optional shared secret for POST /api/notify (empty = header check only) */
} settings_t;

/** Init NVS (erasing it if the layout changed) and load settings (defaults if absent). */
esp_err_t settings_init(void);

/** Snapshot of the current settings. */
void settings_get(settings_t *out);

/** Replace and persist the settings. */
esp_err_t settings_set(const settings_t *in);

/** Display language of the current settings (cheap, no lock): true = English. */
bool lang_is_en(void);

/** Pick the Italian or English text for the display according to the setting. */
static inline const char *tr(const char *it, const char *en)
{
    return lang_is_en() ? en : it;
}
