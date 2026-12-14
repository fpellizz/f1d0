#pragma once
/*
 * Companion app channel over BLE (docs/app/protocollo-ble.md).
 *
 * GATT service f1d00010-6a1b-4c3e-9d2f-5e8b7c6a4d30, every characteristic encrypted and
 * authenticated (LESC + MITM, i.e. Numeric Comparison confirmed with the BOOT button):
 *   f1d00011 INFO    read           small JSON (protocol, firmware, pet id, name, host, IP...)
 *   f1d00012 STATUS  read, notify   20 bytes, notified on change (at most once a second)
 *   f1d00013 CMD     write          op + args: mood, poke, scene, info screen, find
 *   f1d00014 NOTIFY  write          phone notification -> notify_post()
 *   f1d00015 AUTH    read, write    QR secret proof (nonce + HMAC) -> app token
 * CMD and NOTIFY also need an "app record": a phone that proved it read the pairing QR code.
 *
 * Stable protocol ids (never reused, new ones appended):
 *   moods  0 idle, 1 happy, 2 surprised, 3 sleepy, 4 angry, 5 sad, 6 wink, 7 suspicious, 8 love
 *   scenes 0 none, 1 yawn, 2 stretch, 3 look, 4 fly, 5 doze, 6 dizzy, 7 sneeze, 8 roll, 9 read,
 *          10 fart, 11 confetti, 12 hiccup, 13 shiver, 14 drink, 15 cuckoo, 16 bubble, 17 peek,
 *          18 mail, 19 message, 20 call, 21 ball (18-21 are reported only, not playable)
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#define BLE_APP_MAX         2       /* app records: one per phone */
#define BLE_APP_WINDOW_S    180     /* pairing window opened by the app QR code */

typedef struct {
    char label[16];                 /* phone model sent by the app, ASCII */
    uint32_t created;               /* epoch, 0 if the clock was not set */
} ble_app_info_t;

/** Load the app records from NVS (after settings_init). */
void ble_app_init(void);

/* ---- any task ---- */

/** New one-time secret and pairing window (BLE must be running). */
esp_err_t ble_app_pair_open(void);
/** The pairing QR payload "f1d0://p?..." while the window with a secret is open. */
bool ble_app_qr(char *out, size_t size);
/** A pairing window with a QR secret is open. */
bool ble_app_secret_active(void);
/** Number of app records. */
int ble_app_count(void);
/** Copy the app records, returns their number. */
int ble_app_list(ble_app_info_t *out, int max);
/** Forget an app record (and its BLE bond). */
esp_err_t ble_app_remove(int index);
/** True if `hex` (32 hex chars) is the token of an app. */
bool ble_app_token_ok(const char *hex);

/* ---- NimBLE host task only (called by ble_presence.c) ---- */

/** Count and add the GATT service (before ble_gatts_start / host sync). */
int ble_app_register(void);
/** Drop the record of one peer (its bond is gone or was replaced). */
void ble_app_forget(uint8_t type, const uint8_t val[6]);
/** Drop every record (all bonds were deleted). */
void ble_app_clear(void);
/** The peer (identity address, LSB first, type) has an app record. */
bool ble_app_known(uint8_t type, const uint8_t val[6]);
void ble_app_on_connect(uint16_t conn);
void ble_app_on_disconnect(uint16_t conn);
/** Link encrypted; `bonded` + authenticated with a secret pending arms the 60 s proof deadline. */
void ble_app_on_encrypted(uint16_t conn);
void ble_app_on_subscribe(uint16_t conn, uint16_t attr, bool notify);
/** Every second: STATUS notification on change, proof deadline. */
void ble_app_tick(void);
/** The pairing window closed: the secret is destroyed. */
void ble_app_window_closed(void);
