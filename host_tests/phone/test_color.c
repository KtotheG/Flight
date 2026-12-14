/* D16 colour helper host test. */
#include "flight_color.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    assert(flight_color_hsv_to_rgb(0, 0, 100) == 0xffffff);
    assert(flight_color_hsv_to_rgb(0, 0, 0) == 0x000000);
    assert(flight_color_hsv_to_rgb(0, 100, 100) == 0xff0000);
    assert(flight_color_hsv_to_rgb(120, 100, 100) == 0x00ff00);
    assert(flight_color_hsv_to_rgb(240, 100, 100) == 0x0000ff);
    assert(flight_color_hsv_to_rgb(60, 100, 100) == 0xffff00);
    assert(flight_color_hsv_to_rgb(720, 200, 200) == 0xff0000); /* clamped */
    /* Round trip every hue at full saturation/value within one step. */
    for (unsigned h = 0; h < 360; ++h) {
        unsigned hh, s, v;
        flight_color_rgb_to_hsv(flight_color_hsv_to_rgb(h, 100, 100), &hh, &s, &v);
        int d = (int)hh - (int)h;
        if (d > 180) d -= 360;
        if (d < -180) d += 360;
        assert(d >= -1 && d <= 1 && s == 100 && v == 100);
    }
    unsigned h, s, v;
    flight_color_rgb_to_hsv(0xffc45b, &h, &s, &v); /* Amber preset */
    uint32_t back = flight_color_hsv_to_rgb(h, s, v);
    for (int shift = 0; shift <= 16; shift += 8) {
        int d = (int)(back >> shift & 255) - (int)(0xffc45b >> shift & 255);
        assert(d >= -4 && d <= 4);
    }
    uint32_t rgb = 0;
    assert(flight_color_parse_hex("336699", &rgb) && rgb == 0x336699);
    assert(flight_color_parse_hex("#AbCdEf", &rgb) && rgb == 0xabcdef);
    assert(flight_color_parse_hex("%23000000", &rgb) && rgb == 0);
    assert(!flight_color_parse_hex("33669", &rgb) && !flight_color_parse_hex("3366990", &rgb));
    assert(!flight_color_parse_hex("%2433669", &rgb) && !flight_color_parse_hex("gg0000", &rgb));
    assert(!flight_color_parse_hex(NULL, &rgb) && !flight_color_parse_hex("123456", NULL));
    puts("color: PASS");
    return 0;
}
