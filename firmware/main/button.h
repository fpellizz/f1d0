#pragma once

#include <stdbool.h>
#include "esp_err.h"

/** BOOT button (GPIO9, active low) as a user input, edge-triggered with debounce. */
esp_err_t button_init(void);

/** True once per press since the last call. */
bool button_take_press(void);

/** True while the button is held down. */
bool button_is_down(void);
