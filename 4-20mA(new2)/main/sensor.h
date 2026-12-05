#pragma once

#include <stdbool.h>

#include "app_config.h"

typedef enum {
    SENSOR_OK,
    SENSOR_UNDER_RANGE,   /* 3.6 - 3.9 mA */
    SENSOR_OVER_RANGE,    /* > 20.5 mA or ADC saturated */
    SENSOR_FAULT,         /* < 3.6 mA: broken loop / failed sensor */
} sensor_status_t;

typedef struct {
    bool            valid;       /* false until the first sample is taken */
    float           voltage_v;   /* filtered converter output */
    float           current_ma;  /* loop current derived from calibration */
    float           value;       /* engineering value, clamped to the range */
    sensor_status_t status;
} sensor_reading_t;

/* Starts the background task that samples the SENSOR_COUNT 4-20 mA inputs through the ADS1115. */
void sensor_start(void);

/* Latest filtered reading of sensor `idx` (0-based, thread-safe copy). */
void sensor_get(int idx, sensor_reading_t *out);

/* ADS1115 input used by sensor `idx` (for example, "A0"). */
const char *sensor_input_name(int idx);

const char *sensor_status_str(sensor_status_t s);
