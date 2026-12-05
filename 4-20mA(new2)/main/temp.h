#pragma once

#include <stdbool.h>

/* Starts the background task that reads a DS18B20 probe on GPIO 1 (1-Wire, 4.7k pull-up to 3.3 V). */
void temp_start(void);

/* Latest temperature in °C. Returns false while the probe is missing or not answering. */
bool temp_get(float *celsius);
