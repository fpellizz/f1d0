#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

/** Wi-Fi health check: once a minute, while connected, ping the router. If it stops answering
 *  for NETWATCH_FAILS checks in a row the station rejoins; if a rejoin does not help either,
 *  netwatch_wants_restart() asks the behaviour loop to save and restart.
 *  Armed only after the router answered once: a router that drops pings never triggers it. */
esp_err_t netwatch_start(void);

/** The connection is stuck even after a rejoin: save state and esp_restart() */
bool netwatch_wants_restart(void);

/** Rejoins forced since boot (shown in /api/version) */
uint32_t netwatch_rejoins(void);
