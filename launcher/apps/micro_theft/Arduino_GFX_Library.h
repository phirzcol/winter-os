#pragma once
/*
 * Arduino_GFX_Library.h — Lightweight self-contained RGB565 software renderer
 * + Arduino/ESP32 compatibility shim for Micro Theft ESP32 on the PAPP ABI.
 */
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <math.h>
#include <algorithm>

#include "papp/papp.h"

#ifndef PI
#define PI 3.14159265358979323846f
#endif
#ifndef TWO_PI
#define TWO_PI 6.28318530717958647692f
#endif
#ifndef HALF_PI
#define HALF_PI 1.57079632679489661923f
#endif
#ifndef GFX_NOT_DEFINED
#define GFX_NOT_DEFINED (-1)
#endif
#ifndef PROGMEM
#define PROGMEM
#endif
#ifndef IRAM_ATTR
#define IRAM_ATTR
#endif

using std::min;
using std::max;

template <typename T, typename Lo, typename Hi>
static inline T constrain(T v, Lo lo, Hi hi) {
    return (v < (T)lo) ? (T)lo : ((v > (T)hi) ? (T)hi : v);
}

static inline uint32_t micros(void) {
    return (uint32_t)papp_time_us();
}
static inline uint32_t millis(void) {
    return (uint32_t)(papp_time_us() / 1000LL);
}
static inline void delay(uint32_t ms) {
    if (ms > 0) papp_delay_ms(ms);
}

static uint32_t s_papp_rng = 0xA511E9B3u;
static inline uint32_t esp_random(void) {
    if (s_papp_rng == 0xA511E9B3u) {
        s_papp_rng ^= (uint32_t)papp_time_us() ^ 0x9E3779B9u;
        if (!s_papp_rng) s_papp_rng = 1u;
    }
    uint32_t x = s_papp_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_papp_rng = x;
    return x;
}

struct SerialStub {
    void begin(uint32_t) {}
    void println(const char *s) { papp_log("mtesp32: %s", s ? s : ""); }
    void printf(const char *fmt, ...) {
        char buf[160];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        papp_log("mtesp32: %s", buf);
    }
};
static SerialStub Serial;

/* Crisp 5x7 ASCII font (32..126) for gfx->print() */
static const uint8_t s_agfx_font5x7[95][5] = {
    {0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x5F,0x00,0x00},{0x00,0x07,0x00,0x07,0x00},{0x14,0x7F,0x14,0x7F,0x14},
    {0x24,0x2A,0x7F,0x2A,0x12},{0x23,0x13,0x08,0x64,0x62},{0x36,0x49,0x55,0x22,0x50},{0x00,0x05,0x03,0x00,0x00},
    {0x00,0x1C,0x22,0x41,0x00},{0x00,0x41,0x22,0x1C,0x00},{0x14,0x08,0x3E,0x08,0x14},{0x08,0x08,0x3E,0x08,0x08},
    {0x00,0x50,0x30,0x00,0x00},{0x08,0x08,0x08,0x08,0x08},{0x00,0x60,0x60,0x00,0x00},{0x20,0x10,0x08,0x04,0x02},
    {0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},{0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4B,0x31},
    {0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},{0x3C,0x4A,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36},{0x06,0x49,0x49,0x29,0x1E},{0x00,0x36,0x36,0x00,0x00},{0x00,0x56,0x36,0x00,0x00},
    {0x08,0x14,0x22,0x41,0x00},{0x14,0x14,0x14,0x14,0x14},{0x00,0x41,0x22,0x14,0x08},{0x02,0x01,0x51,0x09,0x06},
    {0x32,0x49,0x79,0x41,0x3E},{0x7E,0x11,0x11,0x11,0x7E},{0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},
    {0x7F,0x41,0x41,0x22,0x1C},{0x7F,0x49,0x49,0x49,0x41},{0x7F,0x09,0x09,0x09,0x01},{0x3E,0x41,0x49,0x49,0x7A},
    {0x7F,0x08,0x08,0x08,0x7F},{0x00,0x41,0x7F,0x41,0x00},{0x20,0x40,0x41,0x3F,0x01},{0x7F,0x08,0x14,0x22,0x41},
    {0x7F,0x40,0x40,0x40,0x40},{0x7F,0x02,0x0C,0x02,0x7F},{0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},
    {0x7F,0x09,0x09,0x09,0x06},{0x3E,0x41,0x51,0x21,0x5E},{0x7F,0x09,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},
    {0x01,0x01,0x7F,0x01,0x01},{0x3F,0x40,0x40,0x40,0x3F},{0x1F,0x20,0x40,0x20,0x1F},{0x3F,0x40,0x38,0x40,0x3F},
    {0x63,0x14,0x08,0x14,0x63},{0x07,0x08,0x70,0x08,0x07},{0x61,0x51,0x49,0x45,0x43},{0x00,0x7F,0x41,0x41,0x00},
    {0x02,0x04,0x08,0x10,0x20},{0x00,0x41,0x41,0x7F,0x00},{0x04,0x02,0x01,0x02,0x04},{0x40,0x40,0x40,0x40,0x40},
    {0x00,0x01,0x02,0x04,0x00},{0x20,0x54,0x54,0x54,0x78},{0x7F,0x48,0x44,0x44,0x38},{0x38,0x44,0x44,0x44,0x20},
    {0x38,0x44,0x44,0x48,0x7F},{0x38,0x54,0x54,0x54,0x18},{0x08,0x7E,0x09,0x01,0x02},{0x0C,0x52,0x52,0x52,0x3E},
    {0x7F,0x08,0x04,0x04,0x78},{0x00,0x44,0x7D,0x40,0x00},{0x20,0x40,0x44,0x3D,0x00},{0x7F,0x10,0x28,0x44,0x00},
    {0x00,0x41,0x7F,0x40,0x00},{0x7C,0x04,0x18,0x04,0x78},{0x7C,0x08,0x04,0x04,0x78},{0x38,0x44,0x44,0x44,0x38},
    {0x7C,0x14,0x14,0x14,0x08},{0x08,0x14,0x14,0x18,0x7C},{0x7C,0x08,0x04,0x04,0x08},{0x48,0x54,0x54,0x54,0x20},
    {0x04,0x3F,0x44,0x40,0x20},{0x3C,0x40,0x40,0x20,0x7C},{0x1C,0x20,0x40,0x20,0x1C},{0x3C,0x40,0x30,0x40,0x3C},
    {0x44,0x28,0x10,0x28,0x44},{0x0C,0x50,0x50,0x50,0x3C},{0x44,0x64,0x54,0x4C,0x44},{0x00,0x08,0x36,0x41,0x00},
    {0x00,0x00,0x7F,0x00,0x00},{0x00,0x41,0x36,0x08,0x00},{0x08,0x04,0x08,0x10,0x08},
};

inline void *operator new(size_t n) { return malloc(n); }
inline void operator delete(void *p) noexcept { free(p); }
inline void operator delete(void *p, size_t) noexcept { free(p); }

class Arduino_GFX {
 public:
    int16_t _width, _height;
    int16_t _cursor_x = 0, _cursor_y = 0;
    uint16_t _textcolor = 0xFFFF;
    uint8_t _textsize = 1;

    Arduino_GFX(int16_t w, int16_t h) : _width(w), _height(h) {}
    virtual ~Arduino_GFX() {}
    virtual bool begin(int32_t speed = GFX_NOT_DEFINED) { (void)speed; return true; }

    virtual void writePixelPreclipped(int16_t x, int16_t y, uint16_t c) = 0;
    virtual void writeFillRectPreclipped(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c) {
        for (int16_t j = 0; j < h; j++)
            for (int16_t i = 0; i < w; i++)
                writePixelPreclipped(x + i, y + j, c);
    }

    inline void drawPixel(int16_t x, int16_t y, uint16_t c) {
        if (x >= 0 && x < _width && y >= 0 && y < _height) writePixelPreclipped(x, y, c);
    }

    inline void writeFillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c) {
        if (w <= 0 || h <= 0) return;
        if (x < 0) { w += x; x = 0; }
        if (y < 0) { h += y; y = 0; }
        if (x + w > _width) w = _width - x;
        if (y + h > _height) h = _height - y;
        if (w <= 0 || h <= 0) return;
        writeFillRectPreclipped(x, y, w, h, c);
    }

    inline void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c) {
        writeFillRect(x, y, w, h, c);
    }
    inline void fillScreen(uint16_t c) { writeFillRectPreclipped(0, 0, _width, _height, c); }

    virtual void writeFastHLine(int16_t x, int16_t y, int16_t w, uint16_t c) { writeFillRect(x, y, w, 1, c); }
    virtual void writeFastVLine(int16_t x, int16_t y, int16_t h, uint16_t c) { writeFillRect(x, y, 1, h, c); }
    inline void drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t c) { writeFastHLine(x, y, w, c); }
    inline void drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t c) { writeFastVLine(x, y, h, c); }

    void drawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c) {
        if (w <= 0 || h <= 0) return;
        writeFastHLine(x, y, w, c);
        writeFastHLine(x, y + h - 1, w, c);
        writeFastVLine(x, y, h, c);
        writeFastVLine(x + w - 1, y, h, c);
    }

    void drawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t c) {
        int16_t dx = (x1 > x0) ? (x1 - x0) : (x0 - x1);
        int16_t dy = (y1 > y0) ? (y1 - y0) : (y0 - y1);
        int16_t sx = (x0 < x1) ? 1 : -1;
        int16_t sy = (y0 < y1) ? 1 : -1;
        int16_t err = dx - dy;
        for (;;) {
            drawPixel(x0, y0, c);
            if (x0 == x1 && y0 == y1) break;
            int16_t e2 = err * 2;
            if (e2 > -dy) { err -= dy; x0 += sx; }
            if (e2 < dx)  { err += dx; y0 += sy; }
        }
    }

    void drawCircle(int16_t x0, int16_t y0, int16_t r, uint16_t c) {
        if (r < 0) return;
        int16_t f = 1 - r, ddF_x = 1, ddF_y = -2 * r, x = 0, y = r;
        drawPixel(x0, y0 + r, c); drawPixel(x0, y0 - r, c);
        drawPixel(x0 + r, y0, c); drawPixel(x0 - r, y0, c);
        while (x < y) {
            if (f >= 0) { y--; ddF_y += 2; f += ddF_y; }
            x++; ddF_x += 2; f += ddF_x;
            drawPixel(x0 + x, y0 + y, c); drawPixel(x0 - x, y0 + y, c);
            drawPixel(x0 + x, y0 - y, c); drawPixel(x0 - x, y0 - y, c);
            drawPixel(x0 + y, y0 + x, c); drawPixel(x0 - y, y0 + x, c);
            drawPixel(x0 + y, y0 - x, c); drawPixel(x0 - y, y0 - x, c);
        }
    }

    void fillCircle(int16_t x0, int16_t y0, int16_t r, uint16_t c) {
        if (r <= 0) { if (r == 0) drawPixel(x0, y0, c); return; }
        writeFastVLine(x0, y0 - r, 2 * r + 1, c);
        int16_t f = 1 - r, ddF_x = 1, ddF_y = -2 * r, x = 0, y = r, px = x, py = y;
        while (x < y) {
            if (f >= 0) { y--; ddF_y += 2; f += ddF_y; }
            x++; ddF_x += 2; f += ddF_x;
            if (x < (y + 1)) {
                writeFastVLine(x0 + x, y0 - y, 2 * y + 1, c);
                writeFastVLine(x0 - x, y0 - y, 2 * y + 1, c);
            }
            if (y != py) {
                writeFastVLine(x0 + py, y0 - px, 2 * px + 1, c);
                writeFastVLine(x0 - py, y0 - px, 2 * px + 1, c);
                py = y;
            }
            px = x;
        }
    }

    void fillEllipse(int16_t x0, int16_t y0, int16_t rx, int16_t ry, uint16_t c) {
        if (rx <= 0 || ry <= 0) return;
        int32_t rx2 = (int32_t)rx * rx, ry2 = (int32_t)ry * ry;
        for (int16_t dy = -ry; dy <= ry; dy++) {
            int32_t num = rx2 * (ry2 - (int32_t)dy * dy);
            int16_t dx = (num > 0) ? (int16_t)sqrtf((float)num / (float)ry2) : 0;
            writeFastHLine(x0 - dx, y0 + dy, 2 * dx + 1, c);
        }
    }

    void drawRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, uint16_t c) {
        if (w <= 0 || h <= 0) return;
        if (r > w / 2) r = w / 2;
        if (r > h / 2) r = h / 2;
        writeFastHLine(x + r, y, w - 2 * r, c);
        writeFastHLine(x + r, y + h - 1, w - 2 * r, c);
        writeFastVLine(x, y + r, h - 2 * r, c);
        writeFastVLine(x + w - 1, y + r, h - 2 * r, c);
        int16_t f = 1 - r, ddF_x = 1, ddF_y = -2 * r, cx = 0, cy = r;
        int16_t xL = x + r, xR = x + w - r - 1, yT = y + r, yB = y + h - r - 1;
        while (cx < cy) {
            if (f >= 0) { cy--; ddF_y += 2; f += ddF_y; }
            cx++; ddF_x += 2; f += ddF_x;
            drawPixel(xL - cx, yT - cy, c); drawPixel(xL - cy, yT - cx, c);
            drawPixel(xR + cx, yT - cy, c); drawPixel(xR + cy, yT - cx, c);
            drawPixel(xR + cx, yB + cy, c); drawPixel(xR + cy, yB + cx, c);
            drawPixel(xL - cx, yB + cy, c); drawPixel(xL - cy, yB + cx, c);
        }
    }

    void fillRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, uint16_t c) {
        if (w <= 0 || h <= 0) return;
        if (r > w / 2) r = w / 2;
        if (r > h / 2) r = h / 2;
        writeFillRect(x + r, y, w - 2 * r, h, c);
        int16_t xL = x + r, xR = x + w - r - 1, yT = y + r, yB = y + h - r - 1;
        int16_t f = 1 - r, ddF_x = 1, ddF_y = -2 * r, cx = 0, cy = r, px = 0, py = r;
        while (cx < cy) {
            if (f >= 0) { cy--; ddF_y += 2; f += ddF_y; }
            cx++; ddF_x += 2; f += ddF_x;
            if (cx < cy + 1) {
                writeFastVLine(xR + cx, yT - cy, (yB - yT) + 2 * cy + 1, c);
                writeFastVLine(xL - cx, yT - cy, (yB - yT) + 2 * cy + 1, c);
            }
            if (cy != py) {
                writeFastVLine(xR + py, yT - px, (yB - yT) + 2 * px + 1, c);
                writeFastVLine(xL - py, yT - px, (yB - yT) + 2 * px + 1, c);
                py = cy;
            }
            px = cx;
        }
    }

    void fillTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint16_t c) {
        int16_t a, b, y, last;
        if (y0 > y1) { std::swap(y0, y1); std::swap(x0, x1); }
        if (y1 > y2) { std::swap(y2, y1); std::swap(x2, x1); }
        if (y0 > y1) { std::swap(y0, y1); std::swap(x0, x1); }
        if (y0 == y2) {
            a = b = x0;
            if (x1 < a) a = x1; else if (x1 > b) b = x1;
            if (x2 < a) a = x2; else if (x2 > b) b = x2;
            writeFastHLine(a, y0, b - a + 1, c);
            return;
        }
        int32_t dx01 = x1 - x0, dy01 = y1 - y0, dx02 = x2 - x0, dy02 = y2 - y0, dx12 = x2 - x1, dy12 = y2 - y1;
        int32_t sa = 0, sb = 0;
        last = (y1 == y2) ? y1 : (y1 - 1);
        for (y = y0; y <= last; y++) {
            a = x0 + (dy01 ? (int16_t)(sa / dy01) : 0);
            b = x0 + (dy02 ? (int16_t)(sb / dy02) : 0);
            sa += dx01; sb += dx02;
            if (a > b) std::swap(a, b);
            writeFastHLine(a, y, b - a + 1, c);
        }
        sa = dx12 * (y - y1);
        sb = dx02 * (y - y0);
        for (; y <= y2; y++) {
            a = x1 + (dy12 ? (int16_t)(sa / dy12) : 0);
            b = x0 + (dy02 ? (int16_t)(sb / dy02) : 0);
            sa += dx12; sb += dx02;
            if (a > b) std::swap(a, b);
            writeFastHLine(a, y, b - a + 1, c);
        }
    }

    void fillArc(int16_t x0, int16_t y0, int16_t r_out, int16_t r_in, float deg0, float deg1, uint16_t c) {
        if (r_out < r_in) std::swap(r_out, r_in);
        int32_t ro2 = (int32_t)r_out * r_out, ri2 = (int32_t)r_in * r_in;
        for (int16_t dy = -r_out; dy <= r_out; dy++) {
            for (int16_t dx = -r_out; dx <= r_out; dx++) {
                int32_t d2 = (int32_t)dx * dx + (int32_t)dy * dy;
                if (d2 > ro2 || d2 < ri2) continue;
                float a = atan2f((float)dy, (float)dx) * (180.0f / PI);
                if (a < 0.0f) a += 360.0f;
                if (a >= deg0 && a <= deg1) drawPixel(x0 + dx, y0 + dy, c);
            }
        }
    }

    void draw16bitRGBBitmap(int16_t x, int16_t y, const uint16_t *bmp, int16_t w, int16_t h) {
        for (int16_t j = 0; j < h; j++)
            for (int16_t i = 0; i < w; i++)
                drawPixel(x + i, y + j, bmp[j * w + i]);
    }

    void draw16bitRGBBitmapWithTranColor(int16_t x, int16_t y, const uint16_t *bmp, uint16_t key, int16_t w, int16_t h) {
        for (int16_t j = 0; j < h; j++) {
            const uint16_t *row = bmp + j * w;
            for (int16_t i = 0; i < w; i++) {
                uint16_t px = row[i];
                if (px != key) drawPixel(x + i, y + j, px);
            }
        }
    }

    void setCursor(int16_t x, int16_t y) { _cursor_x = x; _cursor_y = y; }
    void setTextColor(uint16_t c) { _textcolor = c; }
    void setTextSize(uint8_t s) { _textsize = s < 1 ? 1 : s; }

    void print(const char *s) {
        if (!s) return;
        for (; *s; s++) {
            unsigned char ch = (unsigned char)*s;
            if (ch == '\n') { _cursor_y += 8 * _textsize; continue; }
            if (ch < 32 || ch > 126) ch = '?';
            const uint8_t *gl = s_agfx_font5x7[ch - 32];
            for (int col = 0; col < 5; col++) {
                uint8_t bits = gl[col];
                for (int row = 0; row < 7; row++) {
                    if (bits & (1u << row)) {
                        if (_textsize == 1) drawPixel(_cursor_x + col, _cursor_y + row, _textcolor);
                        else writeFillRect(_cursor_x + col * _textsize, _cursor_y + row * _textsize, _textsize, _textsize, _textcolor);
                    }
                }
            }
            _cursor_x += 6 * _textsize;
        }
    }
    void print(int v) { char b[16]; snprintf(b, sizeof(b), "%d", v); print(b); }
};

class Arduino_Canvas : public Arduino_GFX {
 public:
    uint16_t *_framebuffer = nullptr;
    Arduino_Canvas(int16_t w, int16_t h, uint16_t *buf = nullptr)
        : Arduino_GFX(w, h), _framebuffer(buf) {}
    uint16_t *getFramebuffer() const { return _framebuffer; }

    void writePixelPreclipped(int16_t x, int16_t y, uint16_t c) override {
        _framebuffer[(size_t)y * _width + x] = c;
    }
    void writeFillRectPreclipped(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c) override {
        for (int16_t j = 0; j < h; j++) {
            uint16_t *p = _framebuffer + (size_t)(y + j) * _width + x;
            for (int16_t i = 0; i < w; i++) p[i] = c;
        }
    }
    void writeFastHLine(int16_t x, int16_t y, int16_t w, uint16_t c) override {
        if (y < 0 || y >= _height || w <= 0) return;
        if (x < 0) { w += x; x = 0; }
        if (x + w > _width) w = _width - x;
        if (w <= 0) return;
        uint16_t *p = _framebuffer + (size_t)y * _width + x;
        for (int16_t i = 0; i < w; i++) p[i] = c;
    }
};
