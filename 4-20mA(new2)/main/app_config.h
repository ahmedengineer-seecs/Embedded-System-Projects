#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#define CAL_MAX_POINTS   10
#define SCALE_MIN_POINTS 5
#define SCALE_MAX_POINTS 20

/* Converter output measured at known loop currents. Readings between two points are
 * interpolated, so a converter that is not perfectly linear still reads correctly. */
typedef struct {
    uint8_t count;              /* 2..CAL_MAX_POINTS */
    struct {
        float ma;               /* loop current applied (mA) */
        float v;                /* I/V converter output at that current (volts) */
    } pt[CAL_MAX_POINTS];       /* sorted by current; voltage rises with current */
} cal_table_t;

/* Engineering value at known loop currents (e.g. 4 mA = 0 Liter, 8 mA = 30 Liter).
 * Readings between two points are interpolated, so a tank that is not a straight
 * cylinder still reads correctly. Outside the table the end values apply. */
typedef struct {
    uint8_t count;              /* SCALE_MIN_POINTS..SCALE_MAX_POINTS */
    struct {
        float ma;               /* loop current (mA) */
        float value;            /* engineering value at that current, in `unit` */
    } pt[SCALE_MAX_POINTS];     /* sorted by current; values keep rising or keep falling */
} scale_table_t;

/* Sensor 1 (ADS1115 A1) is the tank volume, sensor 2 (ADS1115 A0) the tank pressure. */
#define SENSOR_COUNT 2

/* One 4-20 mA input, each with its own HW-685 converter. */
typedef struct {
    char          type[20];     /* preset key, e.g. "water_level" */
    char          name[32];
    char          unit[12];
    scale_table_t scale;        /* current -> engineering value */
    cal_table_t   cal;          /* converter voltage -> current */
    uint8_t       decimals;
} sensor_config_t;

/* Everything the user can change from the hotspot web page (the hotspot itself is fixed in portal.c).
 * Stored as one blob in NVS; bump CFG_VERSION in app_config.c when the layout changes. */
typedef struct {
    sensor_config_t sensor[SENSOR_COUNT];

    /* Station */
    char     tank_object_id[32]; /* Parse objectId of this tank, sent as tank_object_ID with every upload */
    char     device_name[32];    /* e.g. "FIC Faisalabad": shown on the page and in the log, never uploaded */
    double   latitude;
    double   longitude;

    /* Server */
    char     api_url[160];      /* empty = uploads disabled */
    char     api_key[64];
    uint32_t send_interval_s;

    /* GSM */
    char     apn[40];
    char     apn_user[32];
    char     apn_pass[32];
} app_config_t;

/* Loads config from NVS (or defaults). Call once after nvs_flash_init(). */
void app_config_init(void);

/* Thread-safe copy of the current config. */
void app_config_get(app_config_t *out);

/* Returns NULL if valid, otherwise a user-readable error message (built in `buf` when it
 * names a sensor). */
const char *app_config_validate(const app_config_t *c, char *buf, size_t len);

/* Makes `c` the active config and persists it. Caller validates first. */
esp_err_t app_config_save(const app_config_t *c);

/* Erases the stored config; defaults apply after the next restart. */
void app_config_erase(void);
