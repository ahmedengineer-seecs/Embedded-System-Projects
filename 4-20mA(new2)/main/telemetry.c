#include "telemetry.h"

#include <stdbool.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "app_config.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "m95.h"
#include "sensor.h"
#include "temp.h"
#include "util.h"

#define FIRST_SEND_DELAY_MS      15000   /* let the sensor filter settle after boot */
#define SIGNAL_REFRESH_MS        30000
#define CONNECT_RETRY_MS         30000
#define FAILS_BEFORE_RECONNECT   2       /* consecutive network failures -> reopen GPRS */
#define FAILS_BEFORE_POWER_CYCLE 5       /* consecutive network failures -> reboot modem */
#define PAYLOAD_MAX              1024
#define UPLOAD_ATTEMPTS          3       /* tries per send for temporary failures */
#define RETRY_DELAY_MS           5000
#define CLOCK_VALID_AFTER        1735689600   /* 2025-01-01: earlier means the clock was never set */

static const char *TAG = "telemetry";

static TaskHandle_t       s_task;
static volatile bool      s_reconnect;
static telemetry_status_t s_status;
static portMUX_TYPE       s_mux = portMUX_INITIALIZER_UNLOCKED;

#define MA_MIN 4.0f
#define MA_MAX 20.0f

static float scale_value_to_ma(float value, const scale_table_t *scale)
{
    if (scale == NULL || scale->count < 2) {
        return 0.0f;
    }

    // Min and max engineering values come from the scale's end points
    float scale_min = scale->pt[0].value;
    float scale_max = scale->pt[scale->count - 1].value;

    // Invalid scale: no span to map
    if (scale_max == scale_min) {
        return MA_MIN;
    }

    // Normalized position within the scale (0.0 to 1.0).
    // Works for reversed scales too (scale_min > scale_max).
    float frac = (value - scale_min) / (scale_max - scale_min);

    if (frac < 0.0f) frac = 0.0f;
    if (frac > 1.0f) frac = 1.0f;

    return MA_MIN + frac * (MA_MAX - MA_MIN);
}

/* Only live values and the tank object ID: Parse, Cloud Code and the dashboard own every other
 * field of the tank object, and the device name stays on the device. Sensor 1 is the tank
 * volume and sensor 2 the tank pressure, each in the unit and with the decimals set for it on
 * the page. temp is left out while the DS18B20 is not answering (the server keeps its last
 * value). A device that can send has power, so electricityStatus is always true. */
size_t telemetry_build_payload(char *buf, size_t cap)
{
    app_config_t     cfg;
    sensor_reading_t volume, pressure;
    float            celsius;
    app_config_get(&cfg);
    sensor_get(0, &volume);
    sensor_get(1, &pressure);

    strbuf_t sb;
    sb_init(&sb, buf, cap);
    sb_printf(&sb, "{");
    if (cfg.tank_object_id[0]) {   /* empty until it is entered on the page */
        sb_printf(&sb, "\"tank_object_ID\":");
        sb_json_str(&sb, cfg.tank_object_id);
        sb_printf(&sb, ",");
    }
            
    float adjusted_current_sensor1 = scale_value_to_ma(volume.value, &cfg.sensor[0].scale);

    float adjusted_current_sensor2 = scale_value_to_ma(pressure.value, &cfg.sensor[1].scale);
    
    sb_printf(&sb, "\"tank_volume\":%.*f,\"tank_pressure\":%.*f", cfg.sensor[0].decimals, adjusted_current_sensor1,
              cfg.sensor[1].decimals, adjusted_current_sensor2);
    // sb_printf(&sb, "\"tank_volume\":%.*f,\"tank_pressure\":%.*f", cfg.sensor[0].decimals, volume.value,
    //           cfg.sensor[1].decimals, pressure.value);  // Changed By Muhammad Talal
    if (temp_get(&celsius)) {
        sb_printf(&sb, ",\"temp\":%.1f", celsius);
    }

    /* The tank schema stores ping_time as a Number: Unix time in milliseconds (UTC), like JS Date.now(). */
    struct timeval tv;
    gettimeofday(&tv, NULL);
    if (tv.tv_sec >= CLOCK_VALID_AFTER) {
        sb_printf(&sb, ",\"ping_time\":%lld", (long long)tv.tv_sec);
        // sb_printf(&sb, ",\"ping_time\":%lld", (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000); // Commented by Muhammad Talal
    }
    sb_printf(&sb, ",\"electricityStatus\":true}");

    if (sb.overflow) {
        ESP_LOGW(TAG, "Payload truncated");
    }
    return sb.len;
}

static void record_result(const char *msg, bool ok)
{
    taskENTER_CRITICAL(&s_mux);
    strlcpy(s_status.last_result, msg, sizeof(s_status.last_result));
    s_status.last_attempt_ms = now_ms();
    s_status.sending = false;
    s_status.last_ok = ok;
    if (ok) {
        s_status.ok_count++;
    } else {
        s_status.fail_count++;
    }
    taskEXIT_CRITICAL(&s_mux);
}

static void set_sending(void)
{
    taskENTER_CRITICAL(&s_mux);
    s_status.sending = true;
    taskEXIT_CRITICAL(&s_mux);
}

static void set_next(int64_t next)
{
    taskENTER_CRITICAL(&s_mux);
    s_status.next_send_ms = next;
    taskEXIT_CRITICAL(&s_mux);
}

static void telemetry_task(void *arg)
{
    static app_config_t cfg;
    static char         payload[PAYLOAD_MAX];
    static char         resp[512];

    m95_init();

    bool    online = false;
    int     fails = 0;
    int64_t next = now_ms() + FIRST_SEND_DELAY_MS;

    for (;;) {
        app_config_get(&cfg);

        if (s_reconnect) {
            s_reconnect = false;
            online = false;
        }

        if (!online) {
            online = m95_connect(cfg.apn, cfg.apn_user, cfg.apn_pass);
            if (!online) {
                if (++fails >= FAILS_BEFORE_POWER_CYCLE) {
                    m95_power_cycle();
                    fails = 0;
                }
                ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(CONNECT_RETRY_MS));
                continue;
            }
        }

        /* A shortened send interval takes effect without waiting out the old one. */
        int64_t interval_ms = (int64_t)cfg.send_interval_s * 1000;
        int64_t now = now_ms();
        if (next > now + interval_ms) {
            next = now + interval_ms;
        }
        set_next(next);

        if (now < next) {
            int64_t wait = next - now;
            if (wait > SIGNAL_REFRESH_MS) {
                wait = SIGNAL_REFRESH_MS;
            }
            if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(wait)) == 0) {
                if (now_ms() < next && !m95_refresh()) {
                    online = false;
                }
                continue;
            }
            if (s_reconnect) {
                continue;
            }
            /* otherwise: "Send now" was requested */
        }

        next = now_ms() + interval_ms;
        set_next(next);
        if (!cfg.api_url[0]) {
            continue;
        }

        char msg[sizeof(s_status.last_result)];
        int  code = -1;
        set_sending();   /* record_result() clears it */

        /* ping_time needs UTC. Every server reply sets the clock from its Date header,
         * so before the first upload a read of the same object provides it. */
        if (time(NULL) < CLOCK_VALID_AFTER) {
            m95_http_request("GET", cfg.api_url, cfg.api_key, NULL, resp, sizeof(resp), msg, sizeof(msg));
            if (resp[0]) {
                ESP_LOGI(TAG, "Tank object on server: %s", resp);
            }
            if (time(NULL) < CLOCK_VALID_AFTER) {
                ESP_LOGW(TAG, "Clock not set (%s), sending without ping_time", msg);
            }
        }

        /* Only PUT to the existing object: a failed update must never create a new tank. */
        for (int attempt = 1; attempt <= UPLOAD_ATTEMPTS; attempt++) {
            telemetry_build_payload(payload, sizeof(payload));
            ESP_LOGI(TAG, "PUT %s %s", cfg.api_url, payload);
            code = m95_http_request("PUT", cfg.api_url, cfg.api_key, payload, resp, sizeof(resp), msg, sizeof(msg));
            ESP_LOGI(TAG, "Upload result (try %d/%d): %s %s", attempt, UPLOAD_ATTEMPTS, msg, resp);

            /* Retry only what can pass next time: no answer, timeout, rate limit, server error. */
            bool temporary = code < 0 || code == 408 || code == 429 || code >= 500;
            if (!temporary || attempt == UPLOAD_ATTEMPTS) {
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(RETRY_DELAY_MS));
        }
        record_result(msg, code >= 200 && code < 300);

        /* On a slow link the upload can outlast the interval; don't fire the next one straight away. */
        if (next <= now_ms()) {
            next = now_ms() + interval_ms;
            set_next(next);
        }

        if (code > 0) {
            fails = 0;   /* the server answered, so the link itself is fine */
        } else if (++fails >= FAILS_BEFORE_POWER_CYCLE) {
            m95_power_cycle();
            fails = 0;
            online = false;
        } else if (fails % FAILS_BEFORE_RECONNECT == 0) {
            online = false;
        }
    }
}

void telemetry_start(void)
{
    xTaskCreate(telemetry_task, "telemetry", 6144, NULL, 4, &s_task);
}

void telemetry_send_now(void)
{
    if (s_task) {
        xTaskNotifyGive(s_task);
    }
}

void telemetry_reconnect(void)
{
    s_reconnect = true;
    telemetry_send_now();
}

void telemetry_get_status(telemetry_status_t *out)
{
    taskENTER_CRITICAL(&s_mux);
    *out = s_status;
    taskEXIT_CRITICAL(&s_mux);
}
