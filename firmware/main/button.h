#pragma once

#include "esp_err.h"

typedef enum {
    BUTTON_NONE = 0,
    BUTTON_SHORT,           /* released before BUTTON_LONG_MS */
    BUTTON_LONG,            /* held at least BUTTON_LONG_MS */
    BUTTON_DOUBLE,          /* two short presses within BUTTON_DOUBLE_MS */
} button_event_t;

#define BUTTON_LONG_MS   700
#define BUTTON_DOUBLE_MS 350   /* a single short press is reported this much later */

/** BOOT button (GPIO9, active low) as a user input. */
esp_err_t button_init(void);

/** Latest unread event (reported on release), BUTTON_NONE if none. */
button_event_t button_take_event(void);
