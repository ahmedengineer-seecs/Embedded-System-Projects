/*
 * 4-20 mA telemetry station
 *
 *  - ADS1115 on I2C SDA GPIO 9 / SCL GPIO 10; current-to-voltage outputs on A0 and A1
 *  - DS18B20 temperature probe on GPIO 1 (1-Wire, 4.7k pull-up)
 *  - Quectel M95 GSM: RX 16, TX 17, PWRKEY 15 - uploads JSON over GPRS
 *  - Wi-Fi hotspot "4-20mA-Setup" with a captive settings page (sensors, station, API, APN)
 *  - RGB status LED: red GPIO 40, green 41, blue 42 (colours in led.c)
 *  - Hold BOOT (GPIO 0) for 5 s to restore factory settings
 */
#include "app_config.h"
#include "driver/gpio.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "led.h"
#include "nvs_flash.h"
#include "portal.h"
#include "sensor.h"
#include "telemetry.h"
#include "temp.h"

#define RESET_BUTTON_GPIO 0      /* BOOT button, active low */
#define RESET_HOLD_MS     5000

static const char *TAG = "main";

static void reset_button_task(void *arg)
{
    const gpio_config_t io = {
        .pin_bit_mask = 1ULL << RESET_BUTTON_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&io);

    int held_ms = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(100));
        held_ms = gpio_get_level(RESET_BUTTON_GPIO) == 0 ? held_ms + 100 : 0;
        if (held_ms >= RESET_HOLD_MS) {
            ESP_LOGW(TAG, "BOOT held for 5 s - restoring factory settings");
            app_config_erase();
            esp_restart();
        }
    }
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    app_config_init();
    static app_config_t cfg;
    app_config_get(&cfg);

    sensor_start();
    temp_start();
    portal_start();
    telemetry_start();
    led_start();
    xTaskCreate(reset_button_task, "reset_btn", 2048, NULL, 2, NULL);

    ESP_LOGI(TAG, "Station \"%s\" (%s) running: \"%s\" on ADS1115 %s, \"%s\" on ADS1115 %s",
             cfg.device_name, cfg.tank_object_id, cfg.sensor[0].name, sensor_input_name(0),
             cfg.sensor[1].name, sensor_input_name(1));
}
