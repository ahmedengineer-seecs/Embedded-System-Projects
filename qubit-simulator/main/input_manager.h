#pragma once
#include <stdint.h>
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"

class InputManager {
public:
    InputManager();
    void init();
    char pollButtons();
    void pollEncoders(int32_t &outThetaClicks, int32_t &outPhiClicks);

private:
    struct ButtonState {
        gpio_num_t pin;
        char cmd;
        bool stable;
        uint32_t lastTriggerTime;
    };

    struct EncoderState {
        gpio_num_t pinA;
        gpio_num_t pinB;
        volatile uint8_t previous;
        volatile int quarters;
        volatile int32_t pending;
        uint8_t rest;
    };

    ButtonState buttons_[9];
    EncoderState thetaEnc_;
    EncoderState phiEnc_;
    portMUX_TYPE mux_;

    static void IRAM_ATTR isrHandler(void *arg);
};