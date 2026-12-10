#pragma once

#include "esp_err.h"

typedef enum {
    BUTTON_NONE = 0,
    BUTTON_SHORT,           /* released before BUTTON_LONG_MS */
    BUTTON_LONG,            /* released after BUTTON_LONG_MS .. BUTTON_STATS_MS */
    BUTTON_DOUBLE,          /* two short presses within BUTTON_DOUBLE_MS */
    BUTTON_HOLD_STATS,      /* still held after BUTTON_STATS_MS (reported while held) */
    BUTTON_HOLD_QR,         /* still held after BUTTON_QR_MS (reported while held) */
    BUTTON_TRIPLE,          /* three short presses, each within BUTTON_DOUBLE_MS of the previous */
} button_event_t;

#define BUTTON_LONG_MS   700
#define BUTTON_DOUBLE_MS 350   /* single and double presses are reported this much later */
#define BUTTON_STATS_MS  5000
#define BUTTON_QR_MS     10000
/* after a hold event, the release reports nothing */

/** BOOT button (GPIO9, active low) as a user input. */
esp_err_t button_init(void);

/** Latest unread event (reported on release), BUTTON_NONE if none. */
button_event_t button_take_event(void);
