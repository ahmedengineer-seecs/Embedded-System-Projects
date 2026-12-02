#pragma once
#include "driver/gpio.h"

// =============================================================================
// RIGHT HEADER ONLY: SPI Bus & 4x GC9A01 LCDs
// =============================================================================
constexpr gpio_num_t BSP_SPI_SCK   = GPIO_NUM_40;
constexpr gpio_num_t BSP_SPI_MOSI  = GPIO_NUM_38;
constexpr gpio_num_t BSP_SPI_DC    = GPIO_NUM_41;
constexpr gpio_num_t BSP_LCD_RST   = GPIO_NUM_48;

constexpr gpio_num_t BSP_LCD_CS_00 = GPIO_NUM_1;  // Basis |00> (Top-Left)
constexpr gpio_num_t BSP_LCD_CS_01 = GPIO_NUM_2;  // Basis |01> (Top-Right)
constexpr gpio_num_t BSP_LCD_CS_10 = GPIO_NUM_21; // Basis |10> (Bottom-Left)
constexpr gpio_num_t BSP_LCD_CS_11 = GPIO_NUM_20; // Basis |11> (Bottom-Right)

// =============================================================================
// LEFT HEADER ONLY: All 9 Push Buttons (Active-LOW with Internal Pull-Ups)
// =============================================================================
constexpr gpio_num_t BSP_BTN_H     = GPIO_NUM_4;  // Hadamard
constexpr gpio_num_t BSP_BTN_X     = GPIO_NUM_5;  // Pauli-X
constexpr gpio_num_t BSP_BTN_Y     = GPIO_NUM_6;  // Pauli-Y
constexpr gpio_num_t BSP_BTN_Z     = GPIO_NUM_7;  // Pauli-Z
constexpr gpio_num_t BSP_BTN_M     = GPIO_NUM_15; // Measurement Collapse
constexpr gpio_num_t BSP_BTN_R     = GPIO_NUM_16; // Reset State
constexpr gpio_num_t BSP_BTN_C     = GPIO_NUM_17; // Color Palette Cycle
constexpr gpio_num_t BSP_BTN_CNOT  = GPIO_NUM_18; // Controlled-NOT Gate
constexpr gpio_num_t BSP_BTN_TARG  = GPIO_NUM_8;  // Active Qubit Toggle

// =============================================================================
// LEFT HEADER ONLY: Both Quadrature Rotary Encoders
// =============================================================================
constexpr gpio_num_t BSP_ENC1_A    = GPIO_NUM_9;  // Probability (Theta) CLK
constexpr gpio_num_t BSP_ENC1_B    = GPIO_NUM_10; // Probability (Theta) DT
constexpr gpio_num_t BSP_ENC2_A    = GPIO_NUM_11; // Phase (Phi) CLK
constexpr gpio_num_t BSP_ENC2_B    = GPIO_NUM_12; // Phase (Phi) DT