#pragma once
#include <stdint.h>
#include "driver/gpio.h"
#include "driver/spi_master.h"

struct ColorPalette {
    const char *name;
    uint16_t background;
    uint16_t empty;
    uint16_t outline;
    uint16_t fill;
    uint16_t hand;
};

class DisplayManager {
public:
    static constexpr int SCREEN_SIZE = 240;

    DisplayManager();
    esp_err_t initSPI();
    void cyclePalette();
    const char* getPaletteName() const;

    void renderBasisDisplay(uint8_t screenIdx, float prob, float phase);

private:
    spi_device_handle_t spiDev_;
    uint16_t fb_[SCREEN_SIZE * SCREEN_SIZE];
    uint8_t currentPaletteIdx_;

    void initController(gpio_num_t cs);
    void writeCommand(gpio_num_t cs, uint8_t cmd);
    void writeData(gpio_num_t cs, const uint8_t *data, size_t len);

    // Framebuffer Primitives
    void putPixel(int x, int y, uint16_t c);
    void drawHorizontalSpan(int y, int x0, int x1, uint16_t c);
    void fillCanvas(uint16_t c);
    void fillCircle(int cx, int cy, int r, uint16_t c);
    void drawCircle(int cx, int cy, int r, uint16_t c);
    void fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c);
    void fillRoundRect(int x0, int y0, int w, int h, int r, uint16_t c);
    void drawRoundRect(int x0, int y0, int w, int h, int r, uint16_t c);
    void drawText(int x, int y, const char *s, uint16_t color);
    void drawNeedle(int cx, int cy, float angle, int length);
    void pushBuffer(gpio_num_t cs);
};