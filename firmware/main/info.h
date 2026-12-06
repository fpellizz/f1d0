#pragma once

#include <stdbool.h>
#include "lvgl.h"

/* Info screen: clock, date, weather, network/setup hints. All calls need the LVGL lock. */

void info_create(lv_obj_t *parent);     /* created hidden */
void info_set_visible(bool visible);
void info_update(void);                 /* refresh texts from net/weather/settings */
