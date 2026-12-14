#pragma once

#include "lvgl.h"

/*
 * Full-screen panels over the face: the pet's stats card and the QR codes that
 * help to join F1d0's setup Wi-Fi and open its web page. All calls need the LVGL lock.
 */

typedef enum {
    PANEL_NONE = 0,
    PANEL_STATS,            /* name, age, character, needs, counters */
    PANEL_QR_WIFI,          /* join the setup access point */
    PANEL_QR_WEB,           /* open the web page */
    PANEL_OTA,              /* firmware update: progress, then "press the button" */
    PANEL_QR_APP,           /* pair the companion app (f1d0://p?... with a one-time secret) */
    PANEL_PAIR_CODE,        /* BLE Numeric Comparison: 6 digits, the button confirms */
} panel_t;

void panel_create(lv_obj_t *parent);    /* created hidden, above everything else */

/** Show a panel (PANEL_NONE hides). Contents are refreshed on show. */
void panel_show(panel_t panel);

/** Refresh the stats card or the update screen (call about once a second while shown). */
void panel_refresh(void);

/** Accent colour of the titles (the pet colour), 0xRRGGBB; LVGL lock needed. */
void panel_set_color(uint32_t rgb);
