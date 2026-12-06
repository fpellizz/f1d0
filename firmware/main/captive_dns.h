#pragma once

#include "esp_err.h"

/** Answer every DNS A query with 192.168.4.1 (setup AP captive portal). */
esp_err_t captive_dns_start(void);
