#include <stdio.h>
#include <ctype.h>
#include <fcntl.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#include "quantum_engine.h"
#include "display_gc9a01.h"
#include "input_manager.h"

static const char *TAG = "MAIN_APP";

namespace {
    QuantumEngine  qEngine;
    DisplayManager displays;
    InputManager   inputs;

    int activeTargetQubit = 0; // 0 = Q0, 1 = Q1
    constexpr float PROB_STEP_RAD  = 5.0f * (3.14159265f / 180.0f);
    constexpr float PHASE_STEP_RAD = 15.0f * (3.14159265f / 180.0f);

    void updateScreenPipeline() {
        for (uint8_t i = 0; i < 4; ++i) {
            float p = qEngine.getProbability(i);
            float phi = qEngine.getPhase(i);
            displays.renderBasisDisplay(i, p, phi);
        }
        ESP_LOGI(TAG, "Active: Q%d | P(00)=%.1f%% P(01)=%.1f%% P(10)=%.1f%% P(11)=%.1f%%",
                 activeTargetQubit,
                 qEngine.getProbability(0) * 100.0f,
                 qEngine.getProbability(1) * 100.0f,
                 qEngine.getProbability(2) * 100.0f,
                 qEngine.getProbability(3) * 100.0f);
    }

    void handleCommand(char cmd) {
        switch (cmd) {
            case 'C':
                displays.cyclePalette();
                ESP_LOGI(TAG, "Palette switched: %s", displays.getPaletteName());
                break;
            case 'T':
                activeTargetQubit = 1 - activeTargetQubit;
                ESP_LOGI(TAG, "Target toggled: Q%d", activeTargetQubit);
                return; // No screen refresh needed for target toggle
            case 'N':
                qEngine.applyCNOT();
                ESP_LOGI(TAG, "Applied CNOT Gate");
                break;
            case 'R':
                qEngine.resetToGround();
                activeTargetQubit = 0;
                ESP_LOGI(TAG, "System Reset (|00>)");
                break;
            case 'M': {
                int collapsedIdx = qEngine.measureCollapse();
                ESP_LOGI(TAG, "State Collapsed -> Basis [%d]", collapsedIdx);
                break;
            }
            case 'H':
            case 'X':
            case 'Y':
            case 'Z':
                qEngine.applySingleQubitGate(cmd, activeTargetQubit);
                ESP_LOGI(TAG, "Applied %c Gate on Q%d", cmd, activeTargetQubit);
                break;
            default:
                return;
        }
        updateScreenPipeline();
    }
}

extern "C" void app_main(void) {
    ESP_LOGI(TAG, "Booting 2-Qubit Physical Simulator...");
    vTaskDelay(pdMS_TO_TICKS(200));

    // Initialize Subsystems
    inputs.init();
    if (displays.initSPI() != ESP_OK) {
        ESP_LOGE(TAG, "SPI Display Init Failed!");
        return;
    }

    // Configure non-blocking UART stdin for PC terminal testing
    int flags = fcntl(fileno(stdin), F_GETFL, 0);
    fcntl(fileno(stdin), F_SETFL, flags | O_NONBLOCK);

    ESP_LOGI(TAG, "System Online. Initializing Basis Screens...");
    updateScreenPipeline();

    // Main Control Loop
    while (true) {
        // 1. Process Hardware Push Buttons
        char btnCmd = inputs.pollButtons();
        if (btnCmd != 0) {
            handleCommand(btnCmd);
        }

        // 2. Process Quadrature Encoders
        int32_t thetaClicks = 0, phiClicks = 0;
        inputs.pollEncoders(thetaClicks, phiClicks);
        if (thetaClicks != 0 || phiClicks != 0) {
            qEngine.rotateContinuous(activeTargetQubit,
                                     thetaClicks * PROB_STEP_RAD,
                                     phiClicks * PHASE_STEP_RAD);
            updateScreenPipeline();
        }

        // 3. Process Serial Terminal Keystrokes
        int ch = getchar();
        while (ch != EOF) {
            char c = (char)ch;
            if (c != '\n' && c != '\r' && c != ' ' && c != '\t') {
                handleCommand((char)toupper((unsigned char)c));
            }
            ch = getchar();
        }

        vTaskDelay(pdMS_TO_TICKS(10)); // Cooperative 100 Hz scheduling
    }
}