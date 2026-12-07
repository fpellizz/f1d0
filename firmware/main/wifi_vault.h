#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

/*
 * Saved Wi-Fi networks, passwords encrypted at rest (AES-256-GCM, SSID as associated data).
 *
 * The AES key is derived from a random secret stored in NVS (namespace "f1d0v") together
 * with the chip's eFuse unique ID (not in the flash) and its MAC (not secret: it is on the
 * air). A flash dump alone is therefore not enough to read the passwords; whoever holds the
 * board can read its eFuses and derive the key. This is protection at rest against a casual
 * dump, not a secure element. Real protection needs NVS encryption (HMAC scheme or flash
 * encryption), which burns eFuses irreversibly.
 * Boards updated from v0.4.0 or older kept the password in clear under NVS key "pass": it is
 * erased after the migration, but the old NVS entry stays readable in the flash until its page
 * is recycled.
 *
 * Entries are kept most recently used first; the oldest is dropped when the list is full.
 */

#define VAULT_MAX       6
#define VAULT_PASS_MAX  64

/** Load the key (create it on first run) and the list. Needs nvs_flash_init(). */
esp_err_t vault_init(void);

/** Save or replace the password of a network and make it the most recent. */
esp_err_t vault_put(const char *ssid, const char *pass);

/** Decrypt the password of a saved network. False if not saved (or not decryptable). */
bool vault_get(const char *ssid, char *pass, size_t size);

/** Mark a network as just used (moves it first). No-op if not saved. */
void vault_touch(const char *ssid);

esp_err_t vault_forget(const char *ssid);

/** Number of saved networks. */
int vault_count(void);

/** SSIDs of the saved networks, most recent first; returns how many. */
int vault_list(char ssids[][33], int max);
