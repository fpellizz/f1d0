#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

/*
 * Firmware update over the air, from the web page.
 *
 * Two sources: a .bin uploaded by the page (POST /api/ota) or a GitHub release, downloaded by
 * F1d0 itself over HTTPS. Both the app-only image (f1d0.bin) and the full release image
 * (bootloader + partition table + app, flashed at 0x0) are accepted: from the full image only
 * the app at OTA_FULL_APP_OFFSET is written. The image goes into the OTA slot that is not
 * running and is installed only after a long press (0.7-5 s) of the BOOT button within
 * OTA_CONFIRM_MS (the web page has no password: this is the physical-presence check); a short
 * press cancels. While an image waits, and for OTA_COOLDOWN_MS after a cancel, no new session
 * starts, so a pending image cannot be swapped and re-uploads cannot nag the owner.
 * Rollback: a new image boots "pending verify" and is marked valid once it runs fine
 * (ota_mark_valid); a reset before that brings the previous one back.
 */

#define OTA_CONFIRM_MS      30000
#define OTA_COOLDOWN_MS     60000       /* no new session after a cancelled confirm */
#define OTA_ERROR_MS        60000       /* an error is shown this long, then back to idle */
#define OTA_FULL_APP_OFFSET 0x20000     /* first app slot in partitions.csv */

typedef enum {
    OTA_IDLE = 0,
    OTA_RECEIVING,      /* upload from the page */
    OTA_DOWNLOADING,    /* download from GitHub */
    OTA_CONFIRM,        /* image ready: waiting for the button */
    OTA_INSTALLING,     /* confirmed: switching slot and restarting */
    OTA_ERROR,
} ota_state_t;

typedef struct {
    ota_state_t state;
    int progress;               /* 0..100 while receiving/downloading (-1 if the size is unknown) */
    char version[32];           /* version of the new image (once its header is read) */
    char msg[64];               /* last error, Italian (translated by the page) */
    uint32_t confirm_left_ms;   /* while OTA_CONFIRM */
} ota_status_t;

void ota_get(ota_status_t *out);

/* ---- streaming (one session at a time) ---- */

/** Start a session (source = OTA_RECEIVING or OTA_DOWNLOADING); total = size in bytes, 0 if unknown. */
esp_err_t ota_begin(ota_state_t source, size_t total);
/** Feed the next bytes of the image. On error the session is aborted. */
esp_err_t ota_write(const void *data, size_t len);
/** Validate the image and wait for the button. */
esp_err_t ota_end(void);
/** Abort the session, with an error message for the page. */
void ota_abort(const char *msg);

/** Download a release from GitHub in the background (tag like "v1.2.3"). */
esp_err_t ota_github(const char *tag);

/* ---- called by the main loop ---- */

/** True while an image waits for the button. */
bool ota_waiting_confirm(void);
/** True while an image is being received or downloaded. */
bool ota_busy(void);
/** Long press: install and restart. */
void ota_confirm(void);
/** Short press: drop the pending image. */
void ota_cancel(void);
/** Call periodically: drops a pending image after OTA_CONFIRM_MS. */
void ota_tick(void);
/** The running image works: cancel the rollback (call once the app is up). */
void ota_mark_valid(void);
