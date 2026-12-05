#include "led.h"

#include <stdbool.h>

#include "app_config.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "m95.h"
#include "sensor.h"
#include "telemetry.h"

#define LED_R_GPIO      40
#define LED_G_GPIO      41
#define LED_B_GPIO      42
#define LED_ACTIVE_LOW  0      /* 0 = common-cathode LED (pin HIGH lights it), 1 = common-anode */
#define TICK_MS         100

enum { R = 1, G = 2, B = 4 };   /* colour bits; mixes give yellow (R|G), cyan (G|B), purple (R|B), white */

typedef enum { SOLID, SLOW_BLINK, FAST_BLINK } pattern_t;

/* Highest priority first: the first state that applies is shown. */
typedef enum {
    LED_STARTING,        /* white: first sensor readings not taken yet */
    LED_SENDING,         /* blue, fast blink: upload to the server in progress */
    LED_SENSOR_PROBLEM,  /* purple, slow blink: a sensor is in fault, under or over range */
    LED_NO_NETWORK,      /* yellow, slow blink: modem has no GSM/GPRS connection */
    LED_UPLOAD_FAILED,   /* red: the last upload failed (server unreachable or refused) */
    LED_UPLOADS_OFF,     /* cyan: no API URL set */
    LED_ALL_OK,          /* green: online, sensors fine, last upload OK (or none due yet) */
} led_state_t;

static const struct {
    uint8_t   color;
    pattern_t pattern;
} LOOK[] = {
    [LED_STARTING]       = { R | G | B, SOLID },
    [LED_SENDING]        = { B,         FAST_BLINK },
    [LED_SENSOR_PROBLEM] = { R | B,     SLOW_BLINK },
    [LED_NO_NETWORK]     = { R | G,     SLOW_BLINK },
    [LED_UPLOAD_FAILED]  = { R,         SOLID },
    [LED_UPLOADS_OFF]    = { G | B,     SOLID },
    [LED_ALL_OK]         = { G,         SOLID },
};

static void set_color(uint8_t color)
{
    gpio_set_level(LED_R_GPIO, !!(color & R) ^ LED_ACTIVE_LOW);
    gpio_set_level(LED_G_GPIO, !!(color & G) ^ LED_ACTIVE_LOW);
    gpio_set_level(LED_B_GPIO, !!(color & B) ^ LED_ACTIVE_LOW);
}

static led_state_t current_state(void)
{
    static app_config_t cfg;
    sensor_reading_t    r;
    m95_info_t          m;
    telemetry_status_t  t;

    app_config_get(&cfg);
    m95_get_info(&m);
    telemetry_get_status(&t);

    bool sensors_ok = true;
    for (int i = 0; i < SENSOR_COUNT; i++) {
        sensor_get(i, &r);
        if (!r.valid) {
            return LED_STARTING;
        }
        sensors_ok &= r.status == SENSOR_OK;
    }

    if (t.sending) return LED_SENDING;
    if (!sensors_ok) return LED_SENSOR_PROBLEM;
    if (!m.online) return LED_NO_NETWORK;
    if (!cfg.api_url[0]) return LED_UPLOADS_OFF;
    if (t.last_attempt_ms && !t.last_ok) return LED_UPLOAD_FAILED;
    return LED_ALL_OK;
}

static void led_task(void *arg)
{
    const gpio_config_t io = {
        .pin_bit_mask = 1ULL << LED_R_GPIO | 1ULL << LED_G_GPIO | 1ULL << LED_B_GPIO,
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&io);

    for (uint32_t tick = 0;; tick++) {
        led_state_t s = current_state();
        bool on;
        switch (LOOK[s].pattern) {
        case SLOW_BLINK: on = tick % 10 < 5; break;   /* 0.5 s on, 0.5 s off */
        case FAST_BLINK: on = tick % 2 == 0;  break;  /* 0.1 s on, 0.1 s off */
        default:         on = true;           break;
        }
        set_color(on ? LOOK[s].color : 0);
        vTaskDelay(pdMS_TO_TICKS(TICK_MS));
    }
}

void led_start(void)
{
    xTaskCreate(led_task, "led", 2560, NULL, 2, NULL);
}
