/* test_palette_fade.c - the dusk fade (R113): which palette changes fade, how fast, and that every other colour is
 * the usual expansion. */
#include "palette_fade.h"
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while(0)

static unsigned red(uint32_t c) { return c >> 16 & 255; }
static uint8_t ex(uint8_t v) { return (uint8_t)(v << 2 | v >> 4); }

int main(void)
{
    static uint8_t a[768], b[768];
    palette_fade_enable(1);
    for (int i = 0; i < 768; i++) a[i] = (uint8_t)(i % 60);
    a[0x70 * 3] = 20;
    palette_fade_update(a, 1, 1000);
    CHECK(palette_fade_colour(a, 0x70) == (0xFF000000u | (uint32_t)ex(20) << 16 | (uint32_t)ex(a[0x70 * 3 + 1]) << 8 | ex(a[0x70 * 3 + 2])));

    /* a time-of-day step: band 60h-9Fh, each changed byte by one unit; entry 0Dh blinks in the same pass */
    memcpy(b, a, 768);
    for (int k = 0x60; k <= 0x7F; k++) b[k * 3] = (uint8_t)(a[k * 3] + 1);
    b[0x0D * 3] = 63;
    palette_fade_update(b, 1, 1000);
    CHECK(red(palette_fade_colour(b, 0x70)) == ex(20));              /* starts at the old colour */
    CHECK(red(palette_fade_colour(a, 0x70)) == ex(20));              /* a picture still holding the old palette: its own colour */
    CHECK(red(palette_fade_colour(b, 0x0D)) == ex(63));              /* the blinking entry is shown as drawn */
    palette_fade_update(b, 1, 1032);                                  /* half the band's 64 s */
    CHECK(red(palette_fade_colour(b, 0x70)) == (unsigned)((ex(20) + ex(21) + 1) / 2));
    palette_fade_update(b, 1, 1063);
    CHECK(red(palette_fade_colour(b, 0x70)) >= ex(21) - 1u && red(palette_fade_colour(b, 0x70)) <= ex(21));
    palette_fade_update(b, 1, 1064);                                  /* over: the game's colour */
    CHECK(red(palette_fade_colour(b, 0x70)) == ex(21));

    /* band 10h-4Fh steps every 128 s */
    memcpy(a, b, 768);
    a[0x20 * 3] = (uint8_t)(b[0x20 * 3] + 1);
    palette_fade_update(a, 1, 2000);
    palette_fade_update(a, 1, 2064);
    CHECK(red(palette_fade_colour(a, 0x20)) == (unsigned)((ex(b[0x20 * 3]) + ex(a[0x20 * 3]) + 1) / 2));

    /* two bands at once, or a jump of two units: shown as drawn */
    memcpy(b, a, 768);
    b[0x70 * 3]++; b[0xA5 * 3]++;
    palette_fade_update(b, 1, 3000);
    CHECK(red(palette_fade_colour(b, 0x70)) == ex(b[0x70 * 3]));
    CHECK(red(palette_fade_colour(b, 0x20)) == ex(b[0x20 * 3]));      /* its fade (from 2000, 128 s) is over */
    memcpy(a, b, 768);
    a[0xB0 * 3] = (uint8_t)(b[0xB0 * 3] + 2);
    palette_fade_update(a, 1, 3001);
    CHECK(red(palette_fade_colour(a, 0xB0)) == ex(a[0xB0 * 3]));

    /* out of flight, or turned off: nothing fades */
    memcpy(b, a, 768);
    b[0xB0 * 3]++;
    palette_fade_update(b, 1, 4000);
    palette_fade_update(b, 0, 4001);
    CHECK(red(palette_fade_colour(b, 0xB0)) == ex(b[0xB0 * 3]));
    palette_fade_enable(0);
    palette_fade_update(a, 1, 5000);
    palette_fade_update(b, 1, 5000);
    CHECK(red(palette_fade_colour(b, 0xB0)) == ex(b[0xB0 * 3]));

    uint8_t out[768];
    palette_fade_expand8(b, out);
    for (int i = 0; i < 768; i++) CHECK(out[i] == ex(b[i]));
    puts("palette fade ok");
    return 0;
}
