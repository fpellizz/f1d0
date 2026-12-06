#pragma once

#include <stdbool.h>
#include "lvgl.h"

/** Build the (hidden) rainbow on `parent`, above the face. Call with the LVGL lock held. */
void rainbow_create(lv_obj_t *parent);

/** Show (restarting the sweep animation) or hide the rainbow. Call with the LVGL lock held. */
void rainbow_set_visible(bool visible);
