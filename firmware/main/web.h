#pragma once

#include "esp_err.h"

/** HTTP control page on port 80 (http://f1d0.local or the setup AP 192.168.4.1). */
esp_err_t web_start(void);
