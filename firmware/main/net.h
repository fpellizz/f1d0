#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "esp_wifi_types.h"

typedef enum {
    NET_CONNECTING = 0,     /* station configured, not (yet) connected */
    NET_CONNECTED,          /* station has an IP */
    NET_SETUP,              /* no credentials: setup access point only */
} net_state_t;

typedef struct {
    net_state_t state;
    bool ap_on;             /* setup AP active (no credentials, or station failing) */
    char ip[16];            /* station IP, "" if none */
    char host[33];          /* network name: <host>.local (mDNS) and DHCP hostname */
    char ap_ssid[16];       /* setup AP name and its per-boot random password */
    char ap_pass[12];
    int8_t rssi;
    bool time_synced;       /* SNTP has set the clock at least once */
    uint8_t last_reason;    /* last station disconnect reason (wifi_err_reason_t), 0 = none */
} net_status_t;

typedef struct {
    char ssid[33];
    int8_t rssi;
    uint8_t channel;
    bool open;
} net_ap_t;

/** Blocking scan (~2-3 s) of 2.4 GHz networks, strongest first, one entry per SSID. -1 on error. */
int net_scan(net_ap_t *out, int max);

/** Start Wi-Fi (station and/or setup AP), SNTP and mDNS "<pet name>.local". Needs settings_init(). */
/* Wi-Fi power save while connected. Modem sleep (the IDF default) lost the link on some routers:
 * the board kept its IP but nothing came through any more. The boards run on USB: keep the
 * radio awake (to revisit for battery power). */
#define NET_WIFI_PS WIFI_PS_NONE

esp_err_t net_start(void (*on_connected)(void));

void net_get(net_status_t *out);

/** Short Italian description of a station disconnect reason. */
const char *net_reason_text(uint8_t reason);
/** English version of net_reason_text() (display only). */
const char *net_reason_text_en(uint8_t reason);

/** Re-apply the timezone from the settings. */
void net_apply_tz(void);

/** Network name from the pet name ("Luna Blu" -> "luna-blu"): mDNS at once, DHCP at the next lease. */
void net_set_hostname(const char *pet_name);
