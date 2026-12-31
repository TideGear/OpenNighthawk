/* test_band_palette.c - Remastered's rule for the colours of water (R148, band_palette.h), with made-up colours. */
#include "band_palette.h"

#include <stdint.h>
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)

static uint32_t pal[256];

int main(void)
{
    for (unsigned k = 0; k < 256; k++) { const unsigned n = k & 15; pal[k] = 0xFF000000u | (k >> 4) << 20 | (n * 12 + 20) << 8 | (200 - n * 9); }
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
    puts("band palette: 256 moves between the ground's and the waters' colours");
    return 0;
}
