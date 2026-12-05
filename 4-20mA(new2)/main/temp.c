#include "temp.h"

#include <stdint.h>

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define TEMP_GPIO       15   /* DS18B20 data (yellow/white wire), 4.7k to 3.3 V */
#define READ_PERIOD_MS   5000
#define CONVERT_MS       750     /* 12-bit conversion time */
#define FAILS_TO_INVALID 3       /* consecutive bad reads before the value is dropped */

static const char *TAG = "temp";

static float        s_celsius;
static bool         s_valid;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;     /* guards s_celsius / s_valid */
static portMUX_TYPE s_ow_mux = portMUX_INITIALIZER_UNLOCKED;  /* keeps interrupts out of 1-Wire time slots */

/* ---------------- 1-Wire (bit-banged, open drain: level 1 releases the line) ---------------- */

static bool ow_reset(void)
{
    gpio_set_level(TEMP_GPIO, 0);
    esp_rom_delay_us(480);
    portENTER_CRITICAL(&s_ow_mux);
    gpio_set_level(TEMP_GPIO, 1);
    esp_rom_delay_us(70);
    bool present = gpio_get_level(TEMP_GPIO) == 0;
    portEXIT_CRITICAL(&s_ow_mux);
    esp_rom_delay_us(410);
    return present;
}

static void ow_write_byte(uint8_t b)
{
    for (int i = 0; i < 8; i++, b >>= 1) {
        portENTER_CRITICAL(&s_ow_mux);
        gpio_set_level(TEMP_GPIO, 0);
        esp_rom_delay_us(b & 1 ? 6 : 60);
        gpio_set_level(TEMP_GPIO, 1);
        portEXIT_CRITICAL(&s_ow_mux);
        esp_rom_delay_us(b & 1 ? 64 : 10);
    }
}

static uint8_t ow_read_byte(void)
{
    uint8_t b = 0;
    for (int i = 0; i < 8; i++) {
        portENTER_CRITICAL(&s_ow_mux);
        gpio_set_level(TEMP_GPIO, 0);
        esp_rom_delay_us(6);
        gpio_set_level(TEMP_GPIO, 1);
        esp_rom_delay_us(9);
        int bit = gpio_get_level(TEMP_GPIO);
        portEXIT_CRITICAL(&s_ow_mux);
        b |= bit << i;
        esp_rom_delay_us(55);
    }
    return b;
}

/* Dallas/Maxim CRC-8 (x^8 + x^5 + x^4 + 1). */
static uint8_t crc8(const uint8_t *d, int n)
{
    uint8_t crc = 0;
    while (n--) {
        uint8_t b = *d++;
        for (int i = 0; i < 8; i++, b >>= 1) {
            crc = ((crc ^ b) & 1) ? (crc >> 1) ^ 0x8C : crc >> 1;
        }
    }
    return crc;
}

/* ---------------- DS18B20 (single probe on the bus, so Skip ROM) ---------------- */

static const char *read_probe(float *celsius)
{
    if (gpio_get_level(TEMP_GPIO) == 0) {
        return "data line stuck low (short or missing pull-up)";
    }
    if (!ow_reset()) {
        return "no probe found";
    }
    ow_write_byte(0xCC);   /* Skip ROM */
    ow_write_byte(0x44);   /* Convert T */
    vTaskDelay(pdMS_TO_TICKS(CONVERT_MS));

    if (!ow_reset()) {
        return "probe stopped answering";
    }
    ow_write_byte(0xCC);
    ow_write_byte(0xBE);   /* Read Scratchpad */
    uint8_t sp[9];
    for (int i = 0; i < 9; i++) {
        sp[i] = ow_read_byte();
    }
    if (crc8(sp, 8) != sp[8]) {
        return "CRC error (noisy wiring)";
    }
    int16_t raw = (int16_t)(sp[1] << 8 | sp[0]);
    if (raw == 0x0550) {
        return "85.0 C power-on value (conversion did not run)";
    }
    *celsius = raw / 16.0f;
    return NULL;
}

static void temp_task(void *arg)
{
    const gpio_config_t io = {
        .pin_bit_mask = 1ULL << TEMP_GPIO,
        .mode = GPIO_MODE_INPUT_OUTPUT_OD,
        .pull_up_en = GPIO_PULLUP_ENABLE,   /* too weak on its own; the 4.7k resistor is still needed */
    };
    ESP_ERROR_CHECK(gpio_config(&io));
    gpio_set_level(TEMP_GPIO, 1);

    int fails = 0;
    for (;;) {
        float       c;
        const char *err = read_probe(&c);
        if (!err) {
            fails = 0;
            taskENTER_CRITICAL(&s_mux);
            s_celsius = c;
            s_valid = true;
            taskEXIT_CRITICAL(&s_mux);
            ESP_LOGI(TAG, "Temperature: %.1f C", c);
        } else {
            if (++fails >= FAILS_TO_INVALID) {
                taskENTER_CRITICAL(&s_mux);
                s_valid = false;
                taskEXIT_CRITICAL(&s_mux);
            }
            ESP_LOGW(TAG, "DS18B20 on GPIO %d: %s", TEMP_GPIO, err);
        }
        vTaskDelay(pdMS_TO_TICKS(READ_PERIOD_MS - CONVERT_MS));
    }
}

void temp_start(void)
{
    xTaskCreate(temp_task, "temp", 3072, NULL, 5, NULL);
}

bool temp_get(float *celsius)
{
    taskENTER_CRITICAL(&s_mux);
    bool valid = s_valid;
    *celsius = s_celsius;
    taskEXIT_CRITICAL(&s_mux);
    return valid;
}
