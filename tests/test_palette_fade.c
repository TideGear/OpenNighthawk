/* test_palette_fade.c - the dusk fade (R113): each band's colours lead to the game's next step, arriving as it steps;
 * everything else is the usual expansion. */
#include "palette_fade.h"
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while(0)

static unsigned red(uint32_t c) { return c >> 16 & 255; }
static uint8_t ex(uint8_t v) { return (uint8_t)(v << 2 | v >> 4); }
static uint8_t dac[768], work[768], target[768];

static void update(unsigned seconds, int cycling, int cockpit)
{
    palette_fade_in in = { dac, work, target, seconds, 1, cycling, cockpit, 1, NULL };
    palette_fade_update(&in);
}

int main(void)
{
    palette_fade_enable(1);
    for (int i = 0; i < 768; i++) dac[i] = work[i] = target[i] = (uint8_t)(i % 50 + 5);
    target[0x70 * 3] = 0;               /* band 60h-9Fh: entry 70h steps down toward 0 */
    target[0x20 * 3] = 63;              /* band 10h-4Fh: entry 20h steps up */
    target[0x98 * 3] = 0;               /* a cockpit-cut entry */
    const uint8_t r70 = work[0x70 * 3], r20 = work[0x20 * 3];

    /* band 1 steps at seconds 16 modulo 64: just after one (second 81) the colour is the screen's own */
    update(81, 1, 1);
    CHECK(red(palette_fade_colour(dac, 0x70)) == ex(r70));
    update(112, 1, 1);                  /* half way to the step at 144 */
    CHECK(red(palette_fade_colour(dac, 0x70)) == (unsigned)((ex(r70) + ex((uint8_t)(r70 - 1)) + 1) / 2));
    update(144, 1, 1);                  /* the step's second, before the game has stepped: the next colour */
    CHECK(red(palette_fade_colour(dac, 0x70)) == ex((uint8_t)(r70 - 1)));
    work[0x70 * 3]--;                   /* the game steps in that second, the screen not yet sent it: still the arrived colour */
    update(144, 1, 1);
    CHECK(red(palette_fade_colour(dac, 0x70)) == ex((uint8_t)(r70 - 1)));
    dac[0x70 * 3]--;                    /* and then sent */
    update(144, 1, 1);
    CHECK(red(palette_fade_colour(dac, 0x70)) == ex((uint8_t)(r70 - 1)));     /* the same colour: nothing jumps */
    {   /* a picture drawn from the render copy, still holding the value before the step: the arrived colour too */
        uint8_t behind[768]; memcpy(behind, dac, 768); behind[0x70 * 3] = r70;
        CHECK(red(palette_fade_colour(behind, 0x70)) == ex((uint8_t)(r70 - 1)));
        update(145, 1, 1);
        CHECK(red(palette_fade_colour(behind, 0x70)) == ex((uint8_t)(r70 - 1)));
        update(147, 1, 1);              /* seconds later the old value is just another palette's */
        CHECK(red(palette_fade_colour(behind, 0x70)) == ex(r70));
    }
    update(145, 1, 1);
    CHECK(red(palette_fade_colour(dac, 0x70)) <= ex((uint8_t)(r70 - 1)) && red(palette_fade_colour(dac, 0x70)) >= ex((uint8_t)(r70 - 2)));

    /* band 0 steps at 64 modulo 128 */
    update(128, 1, 1);
    CHECK(red(palette_fade_colour(dac, 0x20)) == (unsigned)((ex(r20) + ex((uint8_t)(r20 + 1)) + 1) / 2));

    /* the cockpit cuts 98h-9Fh: no lead there while it is shown */
    CHECK(red(palette_fade_colour(dac, 0x98)) == ex(dac[0x98 * 3]));
    update(170, 1, 0);
    CHECK(red(palette_fade_colour(dac, 0x98)) != ex(dac[0x98 * 3]));

    /* a palette holding another value (a flash, an older picture) gets its own colour */
    uint8_t other[768]; memcpy(other, dac, 768); other[0x70 * 3] = 30;
    CHECK(red(palette_fade_colour(other, 0x70)) == ex(30));
    /* the screen not showing the working palette there: as drawn */
    dac[0xA5 * 3] = (uint8_t)(work[0xA5 * 3] + 3); target[0xA5 * 3] = 0;
    update(171, 1, 0);
    CHECK(red(palette_fade_colour(dac, 0xA5)) == ex(dac[0xA5 * 3]));
    /* entries outside the bands (0Dh) never fade */
    target[0x0D * 3] = 0;
    update(172, 1, 0);
    CHECK(red(palette_fade_colour(dac, 0x0D)) == ex(dac[0x0D * 3]));

    /* not cycling ([43DC]), out of flight, or turned off: nothing fades */
    update(173, 0, 0);
    CHECK(red(palette_fade_colour(dac, 0x70)) == ex(dac[0x70 * 3]));
    palette_fade_in out = { dac, work, target, 174, 0, 1, 0, 1, NULL };
    palette_fade_update(&out);
    CHECK(red(palette_fade_colour(dac, 0x70)) == ex(dac[0x70 * 3]));
    palette_fade_enable(0);
    update(175, 1, 0);
    uint8_t out8[768];
    palette_fade_expand8(dac, out8);
    for (int i = 0; i < 768; i++) CHECK(out8[i] == ex(dac[i]));
    puts("palette fade ok");
    return 0;
}
