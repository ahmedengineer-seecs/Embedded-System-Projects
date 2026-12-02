#include "display_gc9a01.h"
#include "bsp_pins.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <math.h>
#include <string.h>

namespace {
    constexpr float PI_F = 3.14159265359f;

    constexpr uint16_t make_rgb565_be(uint8_t r, uint8_t g, uint8_t b) {
        uint16_t native = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
        return (uint16_t)((native >> 8) | (native << 8));
    }

    #define C_RGB(hex) make_rgb565_be(((hex)>>16)&0xFF, ((hex)>>8)&0xFF, (hex)&0xFF)

    const ColorPalette PALETTES[] = {
        {"Woodland", C_RGB(0xFCF6E8), C_RGB(0xE2D6BE), C_RGB(0x927B5B), C_RGB(0x5D9ED0), C_RGB(0x443726)},
        {"Garden",   C_RGB(0xF7F3E8), C_RGB(0xDEDCCB), C_RGB(0x7C846B), C_RGB(0x82A878), C_RGB(0x303D2F)},
        {"Night",    C_RGB(0x172638), C_RGB(0x2B3D50), C_RGB(0x8998A5), C_RGB(0x80B9D8), C_RGB(0xFCF6E8)}
    };
    constexpr uint8_t PALETTE_COUNT = sizeof(PALETTES) / sizeof(PALETTES[0]);

    const gpio_num_t CS_PINS[4] = {
        BSP_LCD_CS_00, BSP_LCD_CS_01, BSP_LCD_CS_10, BSP_LCD_CS_11
    };

    const char* BASIS_LABELS[4] = {"|00>", "|01>", "|10>", "|11>"};
}

DisplayManager::DisplayManager() : spiDev_(nullptr), currentPaletteIdx_(0) {}

void DisplayManager::writeCommand(gpio_num_t cs, uint8_t cmd) {
    gpio_set_level(BSP_SPI_DC, 0);
    gpio_set_level(cs, 0);
    spi_transaction_t t = {};
    t.length = 8;
    t.tx_buffer = &cmd;
    spi_device_polling_transmit(spiDev_, &t);
    gpio_set_level(cs, 1);
}

void DisplayManager::writeData(gpio_num_t cs, const uint8_t *data, size_t len) {
    if (!len) return;
    gpio_set_level(BSP_SPI_DC, 1);
    gpio_set_level(cs, 0);
    spi_transaction_t t = {};
    t.length = len * 8;
    t.tx_buffer = data;
    spi_device_polling_transmit(spiDev_, &t);
    gpio_set_level(cs, 1);
}

void DisplayManager::initController(gpio_num_t cs) {
    auto b = [this, cs](uint8_t byte) { writeData(cs, &byte, 1); };

    writeCommand(cs, 0xEF);
    writeCommand(cs, 0xEB); b(0x14);
    writeCommand(cs, 0xFE);
    writeCommand(cs, 0xEF);
    writeCommand(cs, 0xEB); b(0x14);
    writeCommand(cs, 0x84); b(0x40);
    writeCommand(cs, 0x85); b(0xFF);
    writeCommand(cs, 0x86); b(0xFF);
    writeCommand(cs, 0x87); b(0xFF);
    writeCommand(cs, 0x88); b(0x0A);
    writeCommand(cs, 0x89); b(0x21);
    writeCommand(cs, 0x8A); b(0x00);
    writeCommand(cs, 0x8B); b(0x80);
    writeCommand(cs, 0x8C); b(0x01);
    writeCommand(cs, 0x8D); b(0x01);
    writeCommand(cs, 0x8E); b(0xFF);
    writeCommand(cs, 0x8F); b(0xFF);
    writeCommand(cs, 0xB6); b(0x00); b(0x00);
    writeCommand(cs, 0x36); b(0x88); // MY=1 (Vertical Flip), MX=0, BGR=1 -> Upright text & bottom badge
    writeCommand(cs, 0x3A); b(0x05); // 16-bit RGB565
    writeCommand(cs, 0x90); b(0x08); b(0x08); b(0x08); b(0x08);
    writeCommand(cs, 0xBD); b(0x06);
    writeCommand(cs, 0xBC); b(0x00);
    writeCommand(cs, 0xFF); b(0x60); b(0x01); b(0x04);
    writeCommand(cs, 0xC3); b(0x13);
    writeCommand(cs, 0xC4); b(0x13);
    writeCommand(cs, 0xC9); b(0x22);
    writeCommand(cs, 0xBE); b(0x11);
    writeCommand(cs, 0xE1); b(0x10); b(0x0E);
    writeCommand(cs, 0xDF); b(0x21); b(0x0C); b(0x02);
    writeCommand(cs, 0xF0); b(0x45); b(0x09); b(0x08); b(0x08); b(0x26); b(0x2A);
    writeCommand(cs, 0xF1); b(0x43); b(0x70); b(0x72); b(0x36); b(0x37); b(0x6F);
    writeCommand(cs, 0xF2); b(0x45); b(0x09); b(0x08); b(0x08); b(0x26); b(0x2A);
    writeCommand(cs, 0xF3); b(0x43); b(0x70); b(0x72); b(0x36); b(0x37); b(0x6F);
    writeCommand(cs, 0xED); b(0x1B); b(0x0B);
    writeCommand(cs, 0xAE); b(0x77);
    writeCommand(cs, 0xCD); b(0x63);
    writeCommand(cs, 0x70); b(0x07); b(0x07); b(0x04); b(0x0E); b(0x0F); b(0x09); b(0x07); b(0x08); b(0x03);
    writeCommand(cs, 0xE8); b(0x34);
    writeCommand(cs, 0x62); b(0x18); b(0x0D); b(0x71); b(0xED); b(0x70); b(0x70); b(0x18); b(0x0F); b(0x71); b(0xEF); b(0x70); b(0x70);
    writeCommand(cs, 0x63); b(0x18); b(0x11); b(0x71); b(0xF1); b(0x70); b(0x70); b(0x18); b(0x13); b(0x71); b(0xF3); b(0x70); b(0x70);
    writeCommand(cs, 0x64); b(0x28); b(0x29); b(0xF1); b(0x01); b(0xF1); b(0x00); b(0x07);
    writeCommand(cs, 0x66); b(0x3C); b(0x00); b(0xCD); b(0x67); b(0x45); b(0x45); b(0x10); b(0x00); b(0x00); b(0x00);
    writeCommand(cs, 0x67); b(0x00); b(0x3C); b(0x00); b(0x00); b(0x00); b(0x01); b(0x54); b(0x10); b(0x32); b(0x98);
    writeCommand(cs, 0x74); b(0x10); b(0x85); b(0x80); b(0x00); b(0x00); b(0x4E); b(0x00);
    writeCommand(cs, 0x98); b(0x3E); b(0x07);
    writeCommand(cs, 0x35);
    writeCommand(cs, 0x21); // Display Inversion ON
    writeCommand(cs, 0x11); // Sleep Out
    vTaskDelay(pdMS_TO_TICKS(120));
    writeCommand(cs, 0x29); // Display ON
    vTaskDelay(pdMS_TO_TICKS(20));
}

esp_err_t DisplayManager::initSPI() {
    gpio_config_t io_conf = {};
    io_conf.pin_bit_mask = (1ULL << BSP_SPI_DC) | (1ULL << BSP_LCD_RST) |
                           (1ULL << BSP_LCD_CS_00) | (1ULL << BSP_LCD_CS_01) |
                           (1ULL << BSP_LCD_CS_10) | (1ULL << BSP_LCD_CS_11);
    io_conf.mode = GPIO_MODE_OUTPUT;
    gpio_config(&io_conf);

    for (int i = 0; i < 4; ++i) {
        gpio_set_level(CS_PINS[i], 1);
    }

    // Synchronous Hardware Reset across all 4 LCDs
    gpio_set_level(BSP_LCD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(BSP_LCD_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(25));
    gpio_set_level(BSP_LCD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(150));

    spi_bus_config_t bus = {};
    bus.mosi_io_num = BSP_SPI_MOSI;
    bus.miso_io_num = -1;
    bus.sclk_io_num = BSP_SPI_SCK;
    bus.quadwp_io_num = -1;
    bus.quadhd_io_num = -1;
    bus.max_transfer_sz = SCREEN_SIZE * SCREEN_SIZE * 2;
    esp_err_t ret = spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);
    if (ret != ESP_OK) return ret;

    spi_device_interface_config_t dev = {};
    dev.clock_speed_hz = 10000000; // 10 MHz
    dev.mode = 0;
    dev.spics_io_num = -1; // Controlled manually per screen
    dev.queue_size = 1;
    ret = spi_bus_add_device(SPI2_HOST, &dev, &spiDev_);
    if (ret != ESP_OK) return ret;

    for (int i = 0; i < 4; ++i) {
        initController(CS_PINS[i]);
    }
    return ESP_OK;
}

void DisplayManager::cyclePalette() {
    currentPaletteIdx_ = (currentPaletteIdx_ + 1) % PALETTE_COUNT;
}

const char* DisplayManager::getPaletteName() const {
    return PALETTES[currentPaletteIdx_].name;
}

void DisplayManager::putPixel(int x, int y, uint16_t c) {
    if ((unsigned)x < SCREEN_SIZE && (unsigned)y < SCREEN_SIZE) {
        fb_[y * SCREEN_SIZE + x] = c;
    }
}

void DisplayManager::drawHorizontalSpan(int y, int x0, int x1, uint16_t c) {
    if ((unsigned)y >= SCREEN_SIZE) return;
    if (x0 < 0) x0 = 0;
    if (x1 > SCREEN_SIZE - 1) x1 = SCREEN_SIZE - 1;
    uint16_t *dst = fb_ + y * SCREEN_SIZE;
    for (int x = x0; x <= x1; ++x) dst[x] = c;
}

void DisplayManager::fillCanvas(uint16_t c) {
    for (int i = 0; i < SCREEN_SIZE * SCREEN_SIZE; ++i) fb_[i] = c;
}

void DisplayManager::fillCircle(int cx, int cy, int r, uint16_t c) {
    for (int dy = -r; dy <= r; ++dy) {
        int dx = (int)sqrtf((float)(r * r - dy * dy));
        drawHorizontalSpan(cy + dy, cx - dx, cx + dx, c);
    }
}

void DisplayManager::drawCircle(int cx, int cy, int r, uint16_t c) {
    int x = r, y = 0, err = 1 - r;
    while (x >= y) {
        putPixel(cx + x, cy + y, c); putPixel(cx - x, cy + y, c);
        putPixel(cx + x, cy - y, c); putPixel(cx - x, cy - y, c);
        putPixel(cx + y, cy + x, c); putPixel(cx - y, cy + x, c);
        putPixel(cx + y, cy - x, c); putPixel(cx - y, cy - x, c);
        y++;
        if (err < 0) err += 2 * y + 1;
        else { x--; err += 2 * (y - x) + 1; }
    }
}

void DisplayManager::fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c) {
    auto edgeFn = [](int ax, int ay, int bx, int by, int px, int py) {
        return (bx - ax) * (py - ay) - (by - ay) * (px - ax);
    };
    int minX = fmaxf(0, fminf(x0, fminf(x1, x2)));
    int maxX = fminf(SCREEN_SIZE - 1, fmaxf(x0, fmaxf(x1, x2)));
    int minY = fmaxf(0, fminf(y0, fminf(y1, y2)));
    int maxY = fminf(SCREEN_SIZE - 1, fmaxf(y0, fmaxf(y1, y2)));

    for (int y = minY; y <= maxY; ++y) {
        for (int x = minX; x <= maxX; ++x) {
            int w0 = edgeFn(x1, y1, x2, y2, x, y);
            int w1 = edgeFn(x2, y2, x0, y0, x, y);
            int w2 = edgeFn(x0, y0, x1, y1, x, y);
            if ((w0 >= 0 && w1 >= 0 && w2 >= 0) || (w0 <= 0 && w1 <= 0 && w2 <= 0)) {
                fb_[y * SCREEN_SIZE + x] = c;
            }
        }
    }
}

void DisplayManager::fillRoundRect(int x0, int y0, int w, int h, int r, uint16_t c) {
    auto inRect = [x0, y0, w, h, r](int x, int y) {
        if (x < x0 || x >= x0 + w || y < y0 || y >= y0 + h) return false;
        int cx = x < x0 + r ? x0 + r : (x >= x0 + w - r ? x0 + w - r - 1 : x);
        int cy = y < y0 + r ? y0 + r : (y >= y0 + h - r ? y0 + h - r - 1 : y);
        int dx = x - cx, dy = y - cy;
        return dx * dx + dy * dy <= r * r;
    };
    for (int y = y0; y < y0 + h; ++y)
        for (int x = x0; x < x0 + w; ++x)
            if (inRect(x, y)) putPixel(x, y, c);
}

void DisplayManager::drawRoundRect(int x0, int y0, int w, int h, int r, uint16_t c) {
    auto inRect = [](int x, int y, int rx0, int ry0, int rw, int rh, int rr) {
        if (x < rx0 || x >= rx0 + rw || y < ry0 || y >= ry0 + rh) return false;
        int cx = x < rx0 + rr ? rx0 + rr : (x >= rx0 + rw - rr ? rx0 + rw - rr - 1 : x);
        int cy = y < ry0 + rr ? ry0 + rr : (y >= ry0 + rh - rr ? ry0 + rh - rr - 1 : y);
        int dx = x - cx, dy = y - cy;
        return dx * dx + dy * dy <= rr * rr;
    };
    for (int y = y0; y < y0 + h; ++y) {
        for (int x = x0; x < x0 + w; ++x) {
            if (inRect(x, y, x0, y0, w, h, r) &&
                !inRect(x, y, x0 + 1, y0 + 1, w - 2, h - 2, r > 0 ? r - 1 : 0)) {
                putPixel(x, y, c);
            }
        }
    }
}

void DisplayManager::drawText(int x, int y, const char *s, uint16_t color) {
    auto glyph = [](char ch) -> const uint8_t* {
        static const uint8_t bar[5]   = {0x00, 0x00, 0x7F, 0x00, 0x00};
        static const uint8_t zero[5]  = {0x3E, 0x51, 0x49, 0x45, 0x3E};
        static const uint8_t one[5]   = {0x00, 0x42, 0x7F, 0x40, 0x00};
        static const uint8_t gt[5]    = {0x00, 0x41, 0x22, 0x14, 0x08};
        static const uint8_t space[5] = {0x00, 0x00, 0x00, 0x00, 0x00};
        switch (ch) {
            case '|': return bar;
            case '0': return zero;
            case '1': return one;
            case '>': return gt;
            default:  return space;
        }
    };

    for (; *s; ++s, x += 12) {
        const uint8_t *g = glyph(*s);
        for (int col = 0; col < 5; ++col) {
            for (int row = 0; row < 7; ++row) {
                if (g[col] & (1 << row)) {
                    for (int dx = 0; dx < 2; ++dx) {
                        for (int dy = 0; dy < 2; ++dy) {
                            putPixel(x + col * 2 + dx, y + row * 2 + dy, color);
                        }
                    }
                }
            }
        }
    }
}

void DisplayManager::drawNeedle(int cx, int cy, float angle, int length) {
    const ColorPalette &pal = PALETTES[currentPaletteIdx_];
    const int halfWidth = 3;
    float dx = cosf(angle), dy = sinf(angle);
    float px = -dy, py = dx;

    int ax = cx + (int)lroundf(px * halfWidth), ay = cy + (int)lroundf(py * halfWidth);
    int bx = cx - (int)lroundf(px * halfWidth), by = cy - (int)lroundf(py * halfWidth);
    int ex = cx + (int)lroundf(dx * length),    ey = cy + (int)lroundf(dy * length);
    int cx2 = ex + (int)lroundf(px * halfWidth), cy2 = ey + (int)lroundf(py * halfWidth);
    int dx2 = ex - (int)lroundf(px * halfWidth), dy2 = ey - (int)lroundf(py * halfWidth);

    fillTriangle(ax, ay, bx, by, cx2, cy2, pal.hand);
    fillTriangle(bx, by, cx2, cy2, dx2, dy2, pal.hand);
    fillCircle(cx, cy, 4, pal.hand);
    fillCircle(ex, ey, halfWidth, pal.hand);
}

void DisplayManager::pushBuffer(gpio_num_t cs) {
    writeCommand(cs, 0x2A);
    uint8_t cols[] = {0x00, 0x00, 0x00, 0xEF};
    writeData(cs, cols, 4);

    writeCommand(cs, 0x2B);
    uint8_t rows[] = {0x00, 0x00, 0x00, 0xEF};
    writeData(cs, rows, 4);

    writeCommand(cs, 0x2C);
    for (int y = 0; y < SCREEN_SIZE; ++y) {
        writeData(cs, (const uint8_t *)(fb_ + y * SCREEN_SIZE), SCREEN_SIZE * 2);
    }
}

void DisplayManager::renderBasisDisplay(uint8_t screenIdx, float prob, float phase) {
    if (screenIdx >= 4) return;
    const ColorPalette &pal = PALETTES[currentPaletteIdx_];
    const int cx = 120, cy = 120, outerR = 106;

    fillCanvas(pal.background);
    fillCircle(cx, cy, outerR, pal.empty);
    drawCircle(cx, cy, 110, pal.outline);

    int radius = (int)lroundf(outerR * sqrtf(fminf(1.0f, fmaxf(0.0f, prob))));
    if (radius > 0) {
        fillCircle(cx, cy, radius, pal.fill);
        float needleAngle = phase - PI_F / 2.0f;
        int length = radius > 9 ? radius - 5 : radius;
        if (prob > 1e-6f) {
            drawNeedle(cx, cy, needleAngle, length);
        }
    }

    // Centered Badge Label at Bottom: 4 chars * 12px = 48px width -> (240 - 48)/2 = 96
    fillRoundRect(86, 195, 68, 28, 6, pal.background);
    drawRoundRect(86, 195, 68, 28, 6, pal.outline);
    drawText(96, 201, BASIS_LABELS[screenIdx], currentPaletteIdx_ == 2 ? pal.outline : pal.hand);

    pushBuffer(CS_PINS[screenIdx]);
}