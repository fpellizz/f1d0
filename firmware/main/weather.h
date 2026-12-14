#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

typedef enum {
    WEATHER_UNKNOWN = 0,
    WEATHER_CLEAR,
    WEATHER_CLOUDY,
    WEATHER_FOG,
    WEATHER_RAIN,
    WEATHER_SNOW,
    WEATHER_STORM,
} weather_kind_t;

typedef struct {
    bool valid;
    float temp_c;
    int code;               /* raw WMO code */
    weather_kind_t kind;
    bool is_day;
    int64_t updated_us;     /* esp_timer time of last successful fetch */
} weather_t;

/** Start the background task. Location may be set later; no fetch until it is. */
esp_err_t weather_start(void);
/** Set/replace the location and trigger a fetch soon. */
void weather_set_location(float lat, float lon);
/** Thread-safe snapshot. */
void weather_get(weather_t *out);
/** Short Italian label for the display, e.g. "sereno", "nuvoloso", "?". */
const char *weather_kind_label(weather_kind_t kind);

/** Display label in the language chosen in the settings (the diary and the web page keep the Italian one). */
const char *weather_kind_display(weather_kind_t kind);
/** Display colour of a weather kind, 0xRRGGBB (info screen text, LED). */
uint32_t weather_kind_color(weather_kind_t kind);
/** Mark the network as up and fetch now. Call it only after Wi-Fi got an IP:
 *  no fetch happens before the first call (lwIP may not be initialised yet). */
void weather_refresh(void);

/** True while a weather request is open (the OTA download waits for it). */
bool weather_busy(void);
