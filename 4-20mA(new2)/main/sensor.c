#include "sensor.h"

#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define I2C_MASTER_NUM      I2C_NUM_0
#define I2C_MASTER_SDA_IO   6
#define I2C_MASTER_SCL_IO   5
#define I2C_MASTER_FREQ_HZ  100000
#define ADS1115_ADDR        0x48
#define ADS1115_REG_CONVERT 0x00
#define ADS1115_REG_CONFIG  0x01

#define SAMPLES_PER_READ 16
#define READ_PERIOD_MS   250
#define LOG_PERIOD_MS    5000   /* how often the reading is printed to the console */
#define EMA_ALPHA        0.25f  /* smoothing: lower = smoother, slower */
#define ADS1115_SATURATED 32700

static const char *TAG = "sensor";
static i2c_master_bus_handle_t s_i2c_bus;
static i2c_master_dev_handle_t s_ads1115;
static const int SENSOR_ADC_CHANNEL[SENSOR_COUNT] = { 1, 0 };

typedef struct {
    float filtered_mv;   /* < 0 until the first sample */
} channel_state_t;

static sensor_reading_t s_reading[SENSOR_COUNT];
static portMUX_TYPE     s_mux = portMUX_INITIALIZER_UNLOCKED;

static esp_err_t ads1115_init(void)
{
    const i2c_master_bus_config_t bus_config = {
        .i2c_port = I2C_MASTER_NUM,
        .sda_io_num = I2C_MASTER_SDA_IO,
        .scl_io_num = I2C_MASTER_SCL_IO,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    esp_err_t err = i2c_new_master_bus(&bus_config, &s_i2c_bus);
    if (err != ESP_OK) {
        return err;
    }

    const i2c_device_config_t device_config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = ADS1115_ADDR,
        .scl_speed_hz = I2C_MASTER_FREQ_HZ,
    };
    return i2c_master_bus_add_device(s_i2c_bus, &device_config, &s_ads1115);
}

static esp_err_t ads1115_read_channel(int channel, int16_t *value)
{
    const uint8_t config[] = {
        ADS1115_REG_CONFIG,
        (uint8_t)(0xC3 | (channel << 4)),  /* single-shot, AINx to GND, +/-4.096 V */
        0xE3,                              /* 860 SPS, comparator disabled */
    };
    esp_err_t err = i2c_master_transmit(s_ads1115, config, sizeof(config), 100);
    if (err != ESP_OK) {
        return err;
    }

    uint8_t reg = ADS1115_REG_CONFIG;
    uint8_t status[2];
    bool ready = false;
    for (int attempt = 0; attempt < 10; attempt++) {
        esp_rom_delay_us(200);
        err = i2c_master_transmit_receive(s_ads1115, &reg, 1, status, sizeof(status), 100);
        if (err != ESP_OK) {
            return err;
        }
        if (status[0] & 0x80) {
            ready = true;
            break;
        }
    }
    if (!ready) {
        return ESP_ERR_TIMEOUT;
    }

    reg = ADS1115_REG_CONVERT;
    uint8_t result[2];
    err = i2c_master_transmit_receive(s_ads1115, &reg, 1, result, sizeof(result), 100);
    if (err != ESP_OK) {
        return err;
    }
    *value = (int16_t)(((uint16_t)result[0] << 8) | result[1]);
    return ESP_OK;
}

/* Straight line between the two calibration points around `volts`. Outside the table
 * the line through the first and last point is extended, so one odd end point
 * cannot make out-of-range readings run away. */
static float volts_to_ma(float volts, const cal_table_t *t)
{
    int lo = 0, hi = t->count - 1;
    if (volts > t->pt[lo].v && volts < t->pt[hi].v) {
        hi = 1;
        while (volts > t->pt[hi].v) {
            hi++;
        }
        lo = hi - 1;
    }
    return t->pt[lo].ma + (t->pt[hi].ma - t->pt[lo].ma) * (volts - t->pt[lo].v) / (t->pt[hi].v - t->pt[lo].v);
}

/* Straight line between the two sensor calibration points around `ma`. Outside the
 * table the end value applies, so the reading never leaves the calibrated range. */
static float ma_to_value(float ma, const scale_table_t *t)
{
    int last = t->count - 1;
    if (ma <= t->pt[0].ma) {
        return t->pt[0].value;
    }
    if (ma >= t->pt[last].ma) {
        return t->pt[last].value;
    }
    int hi = 1;
    while (ma > t->pt[hi].ma) {
        hi++;
    }
    int lo = hi - 1;
    return t->pt[lo].value + (t->pt[hi].value - t->pt[lo].value) * (ma - t->pt[lo].ma) / (t->pt[hi].ma - t->pt[lo].ma);
}

static void convert(float volts, bool saturated, const sensor_config_t *cfg, sensor_reading_t *r)
{
    float ma = volts_to_ma(volts, &cfg->cal);
    if (ma < 0.0f) {
        ma = 0.0f;
    }

    r->voltage_v  = volts;
    r->current_ma = ma;
    r->value      = ma_to_value(ma, &cfg->scale);

    if (saturated || ma > 20.5f) {
        r->status = SENSOR_OVER_RANGE;
    } else if (ma < 3.6f) {
        r->status = SENSOR_FAULT;
    } else if (ma < 3.9f) {
        r->status = SENSOR_UNDER_RANGE;
    } else {
        r->status = SENSOR_OK;
    }
    r->valid = true;
}

static void log_calibration(int idx, const sensor_config_t *s)
{
    for (int i = 0; i < s->scale.count; i++) {
        ESP_LOGI(TAG, "Sensor %d calibration %d: %.2f mA = %g %s", idx + 1, i + 1, s->scale.pt[i].ma,
                 s->scale.pt[i].value, s->unit);
    }
    for (int i = 0; i < s->cal.count; i++) {
        ESP_LOGI(TAG, "Sensor %d converter calibration %d: %.2f mA = %.3f V", idx + 1, i + 1, s->cal.pt[i].ma,
                 s->cal.pt[i].v);
    }
}

static void sensor_task(void *arg)
{
    static channel_state_t ch[SENSOR_COUNT];
    ESP_ERROR_CHECK(ads1115_init());
    ESP_LOGI(TAG, "ADS1115 initialized at 0x%02X (SDA GPIO %d, SCL GPIO %d)",
             ADS1115_ADDR, I2C_MASTER_SDA_IO, I2C_MASTER_SCL_IO);

    for (int i = 0; i < SENSOR_COUNT; i++) {
        ch[i].filtered_mv = -1.0f;
    }

    static app_config_t cfg;
    int log_tick = 0;

    app_config_get(&cfg);
    for (int i = 0; i < SENSOR_COUNT; i++) {
        log_calibration(i, &cfg.sensor[i]);
    }

    for (;;) {
        app_config_get(&cfg);
        bool log_now = ++log_tick >= LOG_PERIOD_MS / READ_PERIOD_MS;
        if (log_now) {
            log_tick = 0;
        }

        for (int i = 0; i < SENSOR_COUNT; i++) {
            channel_state_t *c = &ch[i];
            int32_t sum = 0;
            int     n = 0;
            esp_err_t last_err = ESP_OK;
            for (int k = 0; k < SAMPLES_PER_READ; k++) {
                int16_t raw;
                last_err = ads1115_read_channel(SENSOR_ADC_CHANNEL[i], &raw);
                if (last_err == ESP_OK) {
                    if (raw < 0) {
                        raw = 0;
                    }
                    sum += raw;
                    n++;
                }
            }
            if (n == 0) {
                ESP_LOGW(TAG, "ADS1115 A%d read failed: %s", SENSOR_ADC_CHANNEL[i], esp_err_to_name(last_err));
                continue;
            }

            int raw = (sum + n / 2) / n;
            float mv = raw < 0 ? 0.0f : raw * 0.125f;  /* PGA +/-4.096 V: 125 uV per count */
            c->filtered_mv = c->filtered_mv < 0 ? mv : c->filtered_mv + EMA_ALPHA * (mv - c->filtered_mv);

            const sensor_config_t *sc = &cfg.sensor[i];
            sensor_reading_t r;
            convert(c->filtered_mv / 1000.0f, raw >= ADS1115_SATURATED, sc, &r);

            taskENTER_CRITICAL(&s_mux);
            s_reading[i] = r;
            taskEXIT_CRITICAL(&s_mux);

            if (log_now) {
                ESP_LOGI(TAG, "%d %s: %.*f %s | %.2f mA | %.3f V on ADS1115 A%d (raw %d) | %s", i + 1, sc->name,
                         sc->decimals, r.value, sc->unit, r.current_ma, r.voltage_v, SENSOR_ADC_CHANNEL[i], raw,
                         sensor_status_str(r.status));
            }
        }

        vTaskDelay(pdMS_TO_TICKS(READ_PERIOD_MS));
    }
}

void sensor_start(void)
{
    xTaskCreate(sensor_task, "sensor", 4096, NULL, 5, NULL);
}

void sensor_get(int idx, sensor_reading_t *out)
{
    taskENTER_CRITICAL(&s_mux);
    *out = s_reading[idx];
    taskEXIT_CRITICAL(&s_mux);
}

const char *sensor_input_name(int idx)
{
    static const char *const names[SENSOR_COUNT] = { "A1", "A0" };
    return names[idx];
}

const char *sensor_status_str(sensor_status_t s)
{
    switch (s) {
    case SENSOR_OK:          return "ok";
    case SENSOR_UNDER_RANGE: return "under_range";
    case SENSOR_OVER_RANGE:  return "over_range";
    case SENSOR_FAULT:       return "fault";
    }
    return "unknown";
}
