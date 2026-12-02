#include "input_manager.h"
#include "bsp_pins.h"
#include "esp_timer.h"

namespace {
    constexpr uint32_t LOCKOUT_MS = 200; // 200 ms lockout debounce
    inline uint32_t millis() { return (uint32_t)(esp_timer_get_time() / 1000); }
}

InputManager::InputManager() {
    mux_ = portMUX_INITIALIZER_UNLOCKED;

    buttons_[0] = {BSP_BTN_H,    'H', true, 0};
    buttons_[1] = {BSP_BTN_X,    'X', true, 0};
    buttons_[2] = {BSP_BTN_Y,    'Y', true, 0};
    buttons_[3] = {BSP_BTN_Z,    'Z', true, 0};
    buttons_[4] = {BSP_BTN_M,    'M', true, 0};
    buttons_[5] = {BSP_BTN_R,    'R', true, 0};
    buttons_[6] = {BSP_BTN_C,    'C', true, 0};
    buttons_[7] = {BSP_BTN_CNOT, 'N', true, 0};
    buttons_[8] = {BSP_BTN_TARG, 'T', true, 0};

    thetaEnc_ = {BSP_ENC1_A, BSP_ENC1_B, 0, 0, 0, 0};
    phiEnc_   = {BSP_ENC2_A, BSP_ENC2_B, 0, 0, 0, 0};
}

void IRAM_ATTR InputManager::isrHandler(void *arg) {
    EncoderState *enc = static_cast<EncoderState *>(arg);
    uint8_t next = (gpio_get_level(enc->pinA) << 1) | gpio_get_level(enc->pinB);
    uint8_t transition = (enc->previous << 2) | next;

    if ((enc->previous ^ next) == 3) {
        enc->quarters = 0;
    } else {
        int delta = 0;
        switch (transition) {
            case 2: case 4: case 11: case 13: delta =  1; break;
            case 1: case 7: case 8:  case 14: delta = -1; break;
            default: break;
        }
        enc->quarters += delta;
        if (next == enc->rest) {
            if (enc->quarters == 4)  enc->pending += 1;
            else if (enc->quarters == -4) enc->pending -= 1;
            enc->quarters = 0;
        }
    }
    enc->previous = next;
}

void InputManager::init() {
    for (int i = 0; i < 9; ++i) {
        gpio_config_t io = {};
        io.pin_bit_mask = 1ULL << buttons_[i].pin;
        io.mode = GPIO_MODE_INPUT;
        io.pull_up_en = GPIO_PULLUP_ENABLE;
        gpio_config(&io);
        buttons_[i].stable = gpio_get_level(buttons_[i].pin);
        buttons_[i].lastTriggerTime = 0;
    }

    gpio_install_isr_service(0);
    EncoderState *encoders[2] = {&thetaEnc_, &phiEnc_};

    for (int i = 0; i < 2; ++i) {
        gpio_config_t io = {};
        io.pin_bit_mask = (1ULL << encoders[i]->pinA) | (1ULL << encoders[i]->pinB);
        io.mode = GPIO_MODE_INPUT;
        io.pull_up_en = GPIO_PULLUP_ENABLE;
        io.intr_type = GPIO_INTR_ANYEDGE;
        gpio_config(&io);

        encoders[i]->previous = (gpio_get_level(encoders[i]->pinA) << 1) | gpio_get_level(encoders[i]->pinB);
        encoders[i]->rest = encoders[i]->previous;
        encoders[i]->quarters = 0;
        encoders[i]->pending = 0;

        gpio_isr_handler_add(encoders[i]->pinA, isrHandler, encoders[i]);
        gpio_isr_handler_add(encoders[i]->pinB, isrHandler, encoders[i]);
    }
}

char InputManager::pollButtons() {
    uint32_t now = millis();
    for (int i = 0; i < 9; ++i) {
        bool reading = gpio_get_level(buttons_[i].pin);
        if (!reading) {
            if (buttons_[i].stable && (now - buttons_[i].lastTriggerTime >= LOCKOUT_MS)) {
                buttons_[i].stable = false;
                buttons_[i].lastTriggerTime = now;
                return buttons_[i].cmd;
            }
        } else {
            buttons_[i].stable = true;
        }
    }
    return 0;
}

void InputManager::pollEncoders(int32_t &outThetaClicks, int32_t &outPhiClicks) {
    portENTER_CRITICAL(&mux_);
    outThetaClicks = thetaEnc_.pending;
    outPhiClicks   = phiEnc_.pending;
    thetaEnc_.pending = 0;
    phiEnc_.pending   = 0;
    portEXIT_CRITICAL(&mux_);
}