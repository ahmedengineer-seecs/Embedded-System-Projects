#pragma once

/* Starts the task that shows the station state on the RGB LED (R GPIO 40, G 41, B 42).
 * Call after sensor_start() and telemetry_start(). */
void led_start(void);
