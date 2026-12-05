#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/* LD2410 target state (byte after 0xAA in a report frame) */
typedef enum {
    RADAR_TARGET_NONE = 0,
    RADAR_TARGET_MOVING = 1,
    RADAR_TARGET_STILL = 2,
    RADAR_TARGET_BOTH = 3,
} radar_target_t;

typedef struct {
    radar_target_t target;
    uint16_t move_cm;       /* distance of the moving target */
    uint8_t move_energy;    /* 0-100 */
    uint16_t still_cm;      /* distance of the stationary target */
    uint8_t still_energy;   /* 0-100 */
    uint16_t detect_cm;     /* overall detection distance */
    uint32_t frames;        /* valid frames received since boot */
    uint32_t bad_frames;    /* frames dropped by the parser */
    int64_t last_frame_us;  /* esp_timer time of the last valid frame, 0 = never */
} radar_data_t;

/** Start UART1 + OUT pin + parser task for the HLK-LD2410C. */
esp_err_t radar_init(void);

/** Copy of the latest decoded report. */
void radar_get(radar_data_t *out);

/** Level of the OUT pin (true = presence). */
bool radar_out_pin(void);

/**
 * Presence from UART reports when they are fresh (< 1 s old),
 * otherwise from the OUT pin. `uart_ok` (optional) tells which source was used.
 */
bool radar_presence(radar_data_t *data, bool *uart_ok);
