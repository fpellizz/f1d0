#pragma once

/*
 * "Is my phone near?" over BLE (NimBLE).
 *
 * The phone is bonded once (Just Works, during a time-limited pairing window);
 * afterwards a low-duty passive scan recognises its advertisements by resolving
 * its Resolvable Private Addresses with the IRK received at bonding time.
 */

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

typedef struct {
    bool near;              /* bonded phone seen within BLE_PRESENCE_TIMEOUT_MS */
    int8_t rssi;            /* last (smoothed) RSSI of the bonded phone, 0 if never */
    int64_t last_seen_us;   /* esp_timer time, 0 = never */
    uint8_t bonded;         /* number of bonded peers */
    bool pairing;           /* pairing window open */
} ble_presence_t;

#define BLE_PRESENCE_TIMEOUT_MS 600000  /* idle Android phones advertise only every few minutes */

esp_err_t ble_presence_init(void);              /* NVS is already initialised by the caller */
esp_err_t ble_presence_start_pairing(uint32_t seconds);
esp_err_t ble_presence_forget_all(void);         /* delete all bonds */
void ble_presence_get(ble_presence_t *out);      /* thread-safe snapshot */
void ble_presence_pause(bool pause);             /* stop scanning while the radio is needed elsewhere */

/** Refresh the friends beacon (new announcement / name); burst = faster for a few seconds. */
void ble_presence_beacon_update(bool burst);
