#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/*
 * Phone presence over the home Wi-Fi: every PHONE_WIFI_POLL_MS an ARP request goes to the
 * registered phone; the phone counts as near while the station ARP table holds an entry with
 * its MAC address (lwIP drops entries that stop answering after ~5 min).
 */

#define PHONE_WIFI_POLL_MS 30000

typedef struct {
    bool set;               /* a phone is registered */
    bool near;
    char ip[16];            /* last known IP of the phone, "" if none */
} phone_wifi_t;

/** Start the polling task. Needs settings_init() and net_start(). */
esp_err_t phone_wifi_start(void);

/** Register the device at `ip` (network byte order) as "my phone": its MAC is taken from the
 *  ARP table, so call it while that device is talking to us (e.g. from its HTTP request).
 *  ESP_ERR_NOT_FOUND if the address is not on the home network. */
esp_err_t phone_wifi_register(uint32_t ip);

/** Forget the registered phone. */
esp_err_t phone_wifi_forget(void);

void phone_wifi_get(phone_wifi_t *out);
