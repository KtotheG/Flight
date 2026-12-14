#ifndef FLIGHT_COLOR_H
#define FLIGHT_COLOR_H
/* D16 custom accent colour helpers. Header-only, no LVGL or ESP-IDF, so the
 * on-device picker, the phone page and the host tests share one definition. */
#include <stdbool.h>
#include <stdint.h>

#define FLIGHT_COLOR_RGB_MASK 0xffffffu
/* Stored in NVS "ring_rgb" only when a custom colour is active. A preset
 * choice stores 0, so firmware without D16 keeps using "ring_color". */
#define FLIGHT_COLOR_CUSTOM_FLAG 0x1000000u

/* hue 0..359, sat and val 0..100 (clamped). Returns 0xRRGGBB. */
static inline uint32_t flight_color_hsv_to_rgb(unsigned hue, unsigned sat, unsigned val)
{
    hue %= 360;
    if (sat > 100) sat = 100;
    if (val > 100) val = 100;
    const unsigned v = (val * 255 + 50) / 100;
    if (!sat) return (uint32_t)v << 16 | (uint32_t)v << 8 | v;
    const unsigned region = hue / 60, rem = hue % 60;
    const unsigned p = (v * (100 - sat) + 50) / 100;
    const unsigned q = (v * (6000 - sat * rem) + 3000) / 6000;
    const unsigned t = (v * (6000 - sat * (60 - rem)) + 3000) / 6000;
    unsigned r, g, b;
    switch (region) {
    case 0: r = v; g = t; b = p; break;
    case 1: r = q; g = v; b = p; break;
    case 2: r = p; g = v; b = t; break;
    case 3: r = p; g = q; b = v; break;
    case 4: r = t; g = p; b = v; break;
    default: r = v; g = p; b = q; break;
    }
    return (uint32_t)r << 16 | (uint32_t)g << 8 | b;
}

/* Inverse used to place the picker sliders on the active colour. */
static inline void flight_color_rgb_to_hsv(uint32_t rgb, unsigned *hue, unsigned *sat, unsigned *val)
{
    const int r = (int)(rgb >> 16 & 255), g = (int)(rgb >> 8 & 255), b = (int)(rgb & 255);
    const int max = r > g ? (r > b ? r : b) : (g > b ? g : b);
    const int min = r < g ? (r < b ? r : b) : (g < b ? g : b);
    const int delta = max - min;
    int h = 0;
    if (delta) {
        if (max == r) h = 60 * (g - b) / delta;
        else if (max == g) h = 120 + 60 * (b - r) / delta;
        else h = 240 + 60 * (r - g) / delta;
        if (h < 0) h += 360;
    }
    *hue = (unsigned)h;
    *sat = max ? (unsigned)((delta * 100 + max / 2) / max) : 0;
    *val = (unsigned)((max * 100 + 127) / 255);
}

static inline int flight_color_hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Accepts exactly "RRGGBB", "#RRGGBB" or URL-encoded "%23RRGGBB". */
static inline bool flight_color_parse_hex(const char *text, uint32_t *rgb)
{
    if (!text || !rgb) return false;
    if (text[0] == '#') text += 1;
    else if (text[0] == '%' && text[1] == '2' && text[2] == '3') text += 3;
    uint32_t value = 0;
    for (int i = 0; i < 6; ++i) {
        const int d = flight_color_hex_digit(text[i]);
        if (d < 0) return false;
        value = value << 4 | (uint32_t)d;
    }
    if (text[6]) return false;
    *rgb = value;
    return true;
}
#endif
