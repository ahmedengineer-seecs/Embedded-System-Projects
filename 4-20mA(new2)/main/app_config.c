#include "app_config.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"

#define NVS_NAMESPACE "app"
#define NVS_KEY       "cfg"
#define CFG_VERSION   7
#define STR_(x)       #x
#define STR(x)        STR_(x)
#define DEFAULT_NAME  "Station 01"
#define OLD_DEVICE_ID "ESP32_STATION_01"   /* factory device ID of older firmware, not a tank object ID */

static const char *TAG = "config";

typedef struct {
    uint32_t     version;
    app_config_t cfg;
} stored_config_t;

/* Layout of version 6: the hotspot name and password were still settings. */
typedef struct {
    sensor_config_t sensor[SENSOR_COUNT];
    char            device_id[32];   /* the tank object ID */
    char            device_name[32];
    double          latitude;
    double          longitude;
    char            api_url[160];
    char            api_key[64];
    uint32_t        send_interval_s;
    char            apn[40];
    char            apn_user[32];
    char            apn_pass[32];
    char            ap_ssid[32];
    char            ap_pass[64];
} config_v6_t;

typedef struct {
    uint32_t    version;
    config_v6_t cfg;
} stored_config_v6_t;

/* Layout of version 5: two sensors, no device name. */
typedef struct {
    sensor_config_t sensor[SENSOR_COUNT];
    char            device_id[32];
    double          latitude;
    double          longitude;
    char            api_url[160];
    char            api_key[64];
    uint32_t        send_interval_s;
    char            apn[40];
    char            apn_user[32];
    char            apn_pass[32];
    char            ap_ssid[32];
    char            ap_pass[64];
} config_v5_t;

typedef struct {
    uint32_t    version;
    config_v5_t cfg;
} stored_config_v5_t;

/* Layout of version 4: a single sensor. */
typedef struct {
    char          sensor_type[20];
    char          sensor_name[32];
    char          unit[12];
    scale_table_t scale;
    cal_table_t   cal;
    uint8_t       decimals;
    char          device_id[32];
    double        latitude;
    double        longitude;
    char          api_url[160];
    char          api_key[64];
    uint32_t      send_interval_s;
    char          apn[40];
    char          apn_user[32];
    char          apn_pass[32];
    char          ap_ssid[32];
    char          ap_pass[64];
} config_v4_t;

typedef struct {
    uint32_t    version;
    config_v4_t cfg;
} stored_config_v4_t;

/* Layout of versions 2 and 3, which scaled linearly from range_min (4 mA) to range_max (20 mA). */
typedef struct {
    char        sensor_type[20];
    char        sensor_name[32];
    char        unit[12];
    float       range_min;
    float       range_max;
    cal_table_t cal;
    uint8_t     decimals;
    char        device_id[32];
    double      latitude;
    double      longitude;
    char        api_url[160];
    char        api_key[64];
    uint32_t    send_interval_s;
    char        apn[40];
    char        apn_user[32];
    char        apn_pass[32];
    char        ap_ssid[32];
    char        ap_pass[64];
} config_v3_t;

typedef struct {
    uint32_t    version;
    config_v3_t cfg;
} stored_config_v3_t;

static app_config_t      s_cfg;
static SemaphoreHandle_t s_lock;

/* Straight line from `min` at 4 mA to `max` at 20 mA, as five points. */
static void set_linear_scale(scale_table_t *t, float min, float max)
{
    t->count = SCALE_MIN_POINTS;
    for (int i = 0; i < t->count; i++) {
        t->pt[i].ma    = 4.0f + 16.0f * i / (t->count - 1);
        t->pt[i].value = min + (max - min) * i / (t->count - 1);
    }
}

/* HW-685 bench measurement of the first station (2026-09-24). */
static void set_converter_cal(cal_table_t *t)
{
    static const float cal_ma[] = { 4, 6, 8, 10, 14, 18, 20 };
    static const float cal_v[]  = { 0.07f, 0.96f, 1.21f, 1.53f, 2.12f, 2.84f, 2.90f };
    t->count = sizeof(cal_ma) / sizeof(cal_ma[0]);
    for (int i = 0; i < t->count; i++) {
        t->pt[i].ma = cal_ma[i];
        t->pt[i].v  = cal_v[i];
    }
}

/* Volume sensor on ADS1115 A1. */
static void set_sensor1_defaults(sensor_config_t *s)
{
    strlcpy(s->type, "custom", sizeof(s->type));
    strlcpy(s->name, "Volume", sizeof(s->name));
    strlcpy(s->unit, "Liter", sizeof(s->unit));
    set_linear_scale(&s->scale, 0.0f, 100.0f);   /* tank volume: 0 at 4 mA, 100 at 20 mA */
    set_converter_cal(&s->cal);
    s->decimals = 2;
}

/* Pressure sensor on ADS1115 A0. Its converter was never measured, so the table assumes the pots
 * are set as the README advises (4 mA = 0.4 V, 20 mA = 2.6 V) until it is captured on site. */
static void set_sensor2_defaults(sensor_config_t *s)
{
    strlcpy(s->type, "pressure", sizeof(s->type));
    strlcpy(s->name, "Pressure", sizeof(s->name));
    strlcpy(s->unit, "bar", sizeof(s->unit));
    set_linear_scale(&s->scale, 0.0f, 10.0f);
    s->cal.count = 2;
    s->cal.pt[0].ma = 4.0f;
    s->cal.pt[0].v  = 0.40f;
    s->cal.pt[1].ma = 20.0f;
    s->cal.pt[1].v  = 2.60f;
    s->decimals = 2;
}

static void set_defaults(app_config_t *c)
{
    memset(c, 0, sizeof(*c));

    set_sensor1_defaults(&c->sensor[0]);
    set_sensor2_defaults(&c->sensor[1]);

    strlcpy(c->device_name, DEFAULT_NAME, sizeof(c->device_name));
    c->latitude  = 33.6844;
    c->longitude = 73.0479;

    c->send_interval_s = 60;

    strlcpy(c->apn, "internet", sizeof(c->apn));   /* Telenor Pakistan */
}

/* The station, server and GSM fields have the same names in every stored layout, except that
 * older layouts kept the tank object ID as device_id. Their hotspot name and password are
 * dropped: the hotspot is fixed in portal.c. */
#define COPY_STATION_FIELDS(c, o)                                         \
    do {                                                                  \
        memcpy((c)->tank_object_id, (o)->device_id, sizeof((c)->tank_object_id)); \
        (c)->latitude  = (o)->latitude;                                   \
        (c)->longitude = (o)->longitude;                                  \
        memcpy((c)->api_url, (o)->api_url, sizeof((c)->api_url));        \
        memcpy((c)->api_key, (o)->api_key, sizeof((c)->api_key));        \
        (c)->send_interval_s = (o)->send_interval_s;                      \
        memcpy((c)->apn, (o)->apn, sizeof((c)->apn));                    \
        memcpy((c)->apn_user, (o)->apn_user, sizeof((c)->apn_user));     \
        memcpy((c)->apn_pass, (o)->apn_pass, sizeof((c)->apn_pass));     \
    } while (0)

static void migrate_v6(const config_v6_t *o, app_config_t *c)
{
    memcpy(c->sensor, o->sensor, sizeof(c->sensor));
    memcpy(c->device_name, o->device_name, sizeof(c->device_name));
    COPY_STATION_FIELDS(c, o);
}

/* A version 5 config keeps everything; the device name starts from its default. */
static void migrate_v5(const config_v5_t *o, app_config_t *c)
{
    memcpy(c->sensor, o->sensor, sizeof(c->sensor));
    COPY_STATION_FIELDS(c, o);
}

/* A version 4 config becomes sensor 1; sensor 2 keeps its defaults. */
static void migrate_v4(const config_v4_t *o, app_config_t *c)
{
    sensor_config_t *s = &c->sensor[0];
    memcpy(s->type, o->sensor_type, sizeof(s->type));
    memcpy(s->name, o->sensor_name, sizeof(s->name));
    memcpy(s->unit, o->unit, sizeof(s->unit));
    s->scale    = o->scale;
    s->cal      = o->cal;
    s->decimals = o->decimals;
    COPY_STATION_FIELDS(c, o);
}

/* Keeps every setting of a version 2/3 config as sensor 1; its linear range becomes a five-point table. */
static void migrate_v3(const config_v3_t *o, app_config_t *c)
{
    sensor_config_t *s = &c->sensor[0];
    memcpy(s->type, o->sensor_type, sizeof(s->type));
    memcpy(s->name, o->sensor_name, sizeof(s->name));
    memcpy(s->unit, o->unit, sizeof(s->unit));
    set_linear_scale(&s->scale, o->range_min, o->range_max);
    s->cal      = o->cal;
    s->decimals = o->decimals;
    COPY_STATION_FIELDS(c, o);
}

void app_config_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    set_defaults(&s_cfg);

    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) {
        ESP_LOGI(TAG, "No saved config, using defaults");
        return;
    }
    static union {
        stored_config_t    cur;
        stored_config_v6_t v6;
        stored_config_v5_t v5;
        stored_config_v4_t v4;
        stored_config_v3_t v3;
    } st;
    size_t    len = sizeof(st);
    esp_err_t err = nvs_get_blob(h, NVS_KEY, &st, &len);
    nvs_close(h);

    if (err == ESP_OK && len == sizeof(st.cur) && st.cur.version == CFG_VERSION) {
        s_cfg = st.cur.cfg;
        ESP_LOGI(TAG, "Loaded saved config");
    } else if (err == ESP_OK && len == sizeof(st.v6) && st.v6.version == 6) {
        migrate_v6(&st.v6.cfg, &s_cfg);
        if (app_config_save(&s_cfg) == ESP_OK) {
            ESP_LOGW(TAG, "Settings upgraded: the hotspot name and password are now fixed");
        }
    } else if (err == ESP_OK && len == sizeof(st.v5) && st.v5.version == 5) {
        migrate_v5(&st.v5.cfg, &s_cfg);
        if (app_config_save(&s_cfg) == ESP_OK) {
            ESP_LOGW(TAG, "Settings upgraded: device name set to \"%s\"", s_cfg.device_name);
        }
    } else if (err == ESP_OK && len == sizeof(st.v4) && st.v4.version == 4) {
        migrate_v4(&st.v4.cfg, &s_cfg);
        if (app_config_save(&s_cfg) == ESP_OK) {
            ESP_LOGW(TAG, "Settings upgraded: \"%s\" is now sensor 1, sensor 2 (ADS1115 A0) starts from defaults",
                     s_cfg.sensor[0].name);
        }
    } else if (err == ESP_OK && len == sizeof(st.v3) && (st.v3.version == 2 || st.v3.version == 3)) {
        migrate_v3(&st.v3.cfg, &s_cfg);
        sensor_config_t *s = &s_cfg.sensor[0];
        if (st.v3.version == 2) {
            /* Version 2 had a wrong two-point calibration on the first station. */
            set_linear_scale(&s->scale, 0.0f, 100.0f);
            set_converter_cal(&s->cal);
        }
        if (app_config_save(&s_cfg) == ESP_OK) {
            ESP_LOGW(TAG, "Settings upgraded: range %g..%g %s is now a %d-point sensor 1 calibration table",
                     s->scale.pt[0].value, s->scale.pt[s->scale.count - 1].value, s->unit, s->scale.count);
        }
    } else {
        ESP_LOGW(TAG, "Saved config missing or outdated, using defaults");
    }

    /* Older firmware's factory device ID is not a tank object ID: leave it empty so the page asks for one. */
    if (strcmp(s_cfg.tank_object_id, OLD_DEVICE_ID) == 0) {
        s_cfg.tank_object_id[0] = '\0';
    }
}

void app_config_get(app_config_t *out)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_cfg;
    xSemaphoreGive(s_lock);
}

static int has_quote(const char *s)
{
    return strchr(s, '"') != NULL;
}

/* Both tables are expected sorted by current. Comparisons are written so NaN fails them. */
static const char *validate_scale(const scale_table_t *t)
{
    if (t->count < SCALE_MIN_POINTS || t->count > SCALE_MAX_POINTS) {
        return "Sensor calibration needs " STR(SCALE_MIN_POINTS) " to " STR(SCALE_MAX_POINTS) " points";
    }
    float dir = 0.0f;
    for (int i = 0; i < t->count; i++) {
        float ma = t->pt[i].ma, val = t->pt[i].value;
        if (!(ma >= 0.0f && ma <= 25.0f)) return "Sensor calibration currents must be between 0 and 25 mA";
        if (!(fabsf(val) < 1e9f)) return "Sensor calibration values must be numbers";
        if (i == 0) continue;
        if (!(ma - t->pt[i - 1].ma >= 0.1f)) return "Sensor calibration currents must be at least 0.1 mA apart";
        float d = val - t->pt[i - 1].value;
        if (d == 0.0f || d * dir < 0.0f) {
            return "In the sensor calibration the value must keep rising (or keep falling) as the current rises";
        }
        dir = d;
    }
    return NULL;
}

static const char *validate_cal(const cal_table_t *t)
{
    if (t->count < 2 || t->count > CAL_MAX_POINTS) return "Converter calibration needs 2 to 10 points";
    for (int i = 0; i < t->count; i++) {
        float ma = t->pt[i].ma, v = t->pt[i].v;
        if (!(ma >= 0.0f && ma <= 25.0f)) return "Converter calibration currents must be between 0 and 25 mA";
        if (!(v >= 0.0f && v <= 4.096f)) return "Converter calibration voltages must be between 0 and 4.096 V";
        if (i == 0) continue;
        if (!(ma - t->pt[i - 1].ma >= 0.5f)) return "Converter calibration currents must be at least 0.5 mA apart";
        if (!(v - t->pt[i - 1].v >= 0.01f)) {
            return "In the converter calibration the voltage must rise with the current - recheck the points";
        }
    }
    if (t->pt[t->count - 1].v - t->pt[0].v < 0.1f) return "Converter calibration voltages must span at least 0.1 V";
    return NULL;
}

static const char *validate_sensor(const sensor_config_t *s)
{
    const char *err;

    if (!s->name[0]) return "Sensor name is required";
    if ((err = validate_scale(&s->scale))) return err;
    if ((err = validate_cal(&s->cal))) return err;
    if (s->decimals > 4) return "Decimal places must be 0 to 4";
    return NULL;
}

const char *app_config_validate(const app_config_t *c, char *buf, size_t len)
{
    for (int i = 0; i < SENSOR_COUNT; i++) {
        const char *err = validate_sensor(&c->sensor[i]);
        if (err) {
            snprintf(buf, len, "Sensor %d: %s", i + 1, err);
            return buf;
        }
    }

    if (!c->tank_object_id[0]) return "Tank object ID is required";
    if (!c->device_name[0]) return "Device name is required";
    if (c->latitude < -90 || c->latitude > 90) return "Latitude must be between -90 and 90";
    if (c->longitude < -180 || c->longitude > 180) return "Longitude must be between -180 and 180";

    if (c->api_url[0] && (strncmp(c->api_url, "http://", 7) != 0 || !c->api_url[7])) {
        return "API URL must start with http:// (the M95 cannot do HTTPS here)";
    }
    if (c->send_interval_s < 10 || c->send_interval_s > 86400) return "Send interval must be 10 to 86400 seconds";

    if (!c->apn[0]) return "APN is required";
    if (has_quote(c->apn) || has_quote(c->apn_user) || has_quote(c->apn_pass)) {
        return "APN, username and password cannot contain \"";
    }

    return NULL;
}

esp_err_t app_config_save(const app_config_t *c)
{
    static stored_config_t st;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_cfg = *c;
    st.version = CFG_VERSION;
    st.cfg = *c;

    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_blob(h, NVS_KEY, &st, sizeof(st));
        if (err == ESP_OK) {
            err = nvs_commit(h);
        }
        nvs_close(h);
    }
    xSemaphoreGive(s_lock);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Saving config failed: %s", esp_err_to_name(err));
    }
    return err;
}

void app_config_erase(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) == ESP_OK) {
        nvs_erase_key(h, NVS_KEY);
        nvs_commit(h);
        nvs_close(h);
    }
}
