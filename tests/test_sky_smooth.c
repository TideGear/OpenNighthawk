/* test_sky_smooth.c - the smooth sky, ground and water of Enhanced (R145, sky_smooth.h) and Remastered's rule for water (R148,
 * band_palette.h), with made-up stripes and colours. */
#include "sky_smooth.h"
#include "band_palette.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)

enum { SC = 4, W = 320 * SC, HEIGHT = 200 * SC };
static sky_bands b;
static sky_smooth s;
static uint32_t pal[256], out[W];
static uint8_t row[W], tag[W];

static int near_to(uint32_t a, uint32_t c, int by)
{
    for (int k = 0; k <= 16; k += 8) if (abs((int)(a >> k & 255) - (int)(c >> k & 255)) > by) return 0;
    return 1;
}
/* level stripes of eight of the game's rows, the horizon between rows 99 and 100 */
static void level(void)
{
    memset(&b, 0, sizeof b);
    b.valid = 1; b.xmax = 319; b.ymax = 199; b.fine.n = BAND_QUADS;
    for (int q = 0; q < BAND_QUADS; q++) {
        band_fquad *f = &b.fine.q[q];
        const double way = q < 16 ? -8 : 8, y0 = 99.5 + way * (q % 16), y1 = y0 + way;
        f->valid = 1; f->colour = (uint8_t)(q < 16 ? 0x80 + q : 0x70 + q - 16);
        f->x[0] = f->x[3] = -1000; f->x[1] = f->x[2] = 1300;
        f->y[0] = f->y[1] = y0; f->y[2] = f->y[3] = y1;
    }
}
static unsigned stripe(double y) { const int k = (int)((y < 99.5 ? 99.5 - y : y - 99.5) / 8); return (unsigned)(k > 15 ? 15 : k); }

int main(void)
{
    for (unsigned k = 0; k < 256; k++) { const unsigned n = k & 15; pal[k] = 0xFF000000u | (k >> 4) << 20 | (n * 12 + 20) << 8 | (200 - n * 9); }
    CHECK(!sky_smooth_make(&s, NULL, pal, SC, SC));
    level();
    b.valid = 0; CHECK(!sky_smooth_make(&s, &b, pal, SC, SC));
    b.valid = 1; CHECK(sky_smooth_make(&s, &b, pal, SC, SC));
    /* every row: a stripe's pixels run from one mean to the next, evenly; its middle has its own colour; nothing else changes */
    uint32_t last = 0;
    for (int y = 0; y < HEIGHT; y++) {
        const double at = (y + 0.5) / SC - 0.5;
        const unsigned k = stripe(at), own = (at < 99.5 ? 0x80 : 0x70) + k;
        memset(row, (int)own, sizeof row); memset(tag, DT_BAND_STATE, sizeof tag);
        row[5] = 0x20; tag[5] = 1;                                          /* an object */
        tag[6] = 1;                                                         /* an object of a stripe's colour */
        row[7] = (uint8_t)(0xF0 + k); tag[7] = 1;                           /* deep water, shallow water */
        row[8] = (uint8_t)(0x60 + k); tag[8] = 1;
        row[9] = (uint8_t)(0xF0 + ((k + 8) & 15)); tag[9] = 1;              /* an object of a water's colour elsewhere */
        sky_smooth_row(&s, y, row, tag, pal, out, W);
        CHECK(out[5] == pal[0x20] && out[6] == pal[own] && out[9] == pal[row[9]]);
        const double from = (at < 99.5 ? 99.5 - at : at - 99.5) / 8 - k;
        CHECK(near_to(out[20], pal[own], 7) && near_to(out[20], out[24], 0) && near_to(out[20], out[21], 1));
        if (k > 0 && k < 15 && from > 0.45 && from < 0.55) CHECK(near_to(out[20], pal[own], 1));
        if (y && y != HEIGHT / 2) CHECK(near_to(out[20], last, 2));          /* no step anywhere but at the horizon */
        last = out[20];
        if (at > 99.5) {
            CHECK(near_to(out[7], pal[0xF0 + k], 7) && near_to(out[8], pal[0x60 + k], 7));
            CHECK(near_to(out[7] | 0xFF0000, out[23] | 0xFF0000, 0) && near_to(out[8] | 0xFF0000, out[20] | 0xFF0000, 0));      /* the made-up sets differ in red only */
        }
        /* without tags: by number */
        memset(tag, 0, sizeof tag);
        uint32_t with = out[20];
        sky_smooth_row(&s, y, row, NULL, pal, out, W);
        CHECK(out[20] == with && out[5] == pal[0x20] && out[9] == pal[row[9]]);
        row[30] = (uint8_t)((own & 0xF0) | ((k + 8) & 15));
        sky_smooth_row(&s, y, row, NULL, pal, out, W);
        CHECK(out[30] == pal[row[30]]);
    }
    /* a view that is only part of the picture */
    b.xmax = 99; b.ymax = 49;
    CHECK(sky_smooth_make(&s, &b, pal, SC, SC));
    memset(row, 0x86, sizeof row); memset(tag, DT_BAND_STATE, sizeof tag);
    sky_smooth_row(&s, 50 * SC, row, tag, pal, out, W);
    for (int x = 0; x < W; x++) CHECK(out[x] == pal[0x86]);
    sky_smooth_row(&s, 49 * SC, row, tag, pal, out, W);
    for (int x = 100 * SC; x < W; x++) CHECK(out[x] == pal[0x86]);

    /* the fills that make water of ground: every number of the four sets to every other */
    static const unsigned SET[4] = { 0x60, 0x70, 0xE0, 0xF0 };
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) for (unsigned n = 0; n < 16; n++) {
        const unsigned from = SET[i] + n, to = SET[j] + n, down = n != 0, up = n != 15;
        CHECK(band_palette_moves(from, to) && !band_palette_moves(from, SET[j] + ((n + 1) & 15)));
        const uint32_t lo = down ? band_palette_mean(pal[from - 1], pal[from]) : pal[from], hi = up ? band_palette_mean(pal[from], pal[from + 1]) : pal[from];
        const uint32_t tlo = down ? band_palette_mean(pal[to - 1], pal[to]) : pal[to], thi = up ? band_palette_mean(pal[to], pal[to + 1]) : pal[to];
        CHECK(band_palette_move(lo, from, pal[from - down], pal[from], pal[from + up], pal[to - down], pal[to], pal[to + up]) == tlo);
        CHECK(band_palette_move(hi, from, pal[from - down], pal[from], pal[from + up], pal[to - down], pal[to], pal[to + up]) == thi);
    }
    CHECK(!band_palette_moves(0x85, 0x85) && !band_palette_moves(0x25, 0xA5) && !band_palette_moves(0x95, 0x85));
    puts("smooth sky: every row of the sky, the ground and two waters; the view's edges; 256 moves between the sets");
    return 0;
}
