// Host-side stub so quantum_engine.cpp compiles off-target.
#pragma once
#include <stdint.h>
uint32_t esp_random(void);
