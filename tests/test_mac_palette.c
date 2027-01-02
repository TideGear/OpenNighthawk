/* test_mac_palette.c - the Macintosh version's flight colours (R144, mac_palette.h), with made-up tables.
 *
 * With --model DS it is the program's side of tools/mac_palette_check.py instead: DS is a file with the flight program's data segment;
 * each line of stdin ("night by-hand kind n clocks cockpit") sets a flight up as VGAME 4973 does and runs its palette for `clocks` clock
 * values as VGAME 4E5F does; the colours shown for entries 60h-FFh come back as one line of hex, for the script to compare with what
 * the Macintosh's own code gives. */
#include "mac_palette.h"
#include "palette_fade.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)

static uint8_t ds[0x10000];

static void put(unsigned at, unsigned v) { ds[at] = (uint8_t)v; ds[at + 1] = (uint8_t)(v >> 8); }

/* VGAME E530: one step of a stretch of the working palette toward a table */
static void step(unsigned table, unsigned first, unsigned count)
{
    for (unsigned i = first * 3; i < (first + count) * 3; i++) {
        uint8_t *v = &ds[0x104A + i];
        const uint8_t t = ds[table + i];
        *v = (uint8_t)(*v + (t > *v) - (t < *v));
    }
}

/* 1039:0000: the theatre's rows, then the table the clock starts from */
static void build(void)
{
    static const uint16_t rows[6][2] = { { 0x1F4A, 0x179A }, { 0x1FDA, 0x182A }, { 0x1F7A, 0x1A9A }, { 0x200A, 0x1B2A }, { 0x1FAA, 0x1D9A }, { 0x203A, 0x1E2A } };
    if (ds[0x0D47] != 2) for (int i = 0; i < 6; i++) memcpy(ds + rows[i][1], ds + rows[i][0], 48);
    const int night = ds[0x368A], by_hand = ds[0x43DC];
    memcpy(ds + 0x104A, ds + (by_hand ? (night ? 0x1C4A : 0x164A) : night ? 0x194A : 0x1C4A), 768);
}

static void start_flight(int night, int by_hand, int kind, int n, int cockpit)
{
    put(0x368A, (unsigned)night); ds[0x0D47] = (uint8_t)kind; put(0x43DC, (unsigned)by_hand); put(0x368C, (unsigned)cockpit);
    build();
    put(0x98A0, (unsigned)n << 8); put(0x9912, 0);
    for (int i = 0; i < 2 * n && !by_hand; i++) step(night ? 0x1C4A : 0x164A, 0, 256);
}

/* VGAME 4E5F at one clock value */
static void tick(unsigned clock)
{
    put(0x9912, clock);
    if (clock & 15 || ds[0x43DC]) return;
    const unsigned table = ds[0x368A] ? 0x1C4A : 0x164A;
    switch (clock & 0x3F) {
    case 0x10: step(table, 0x60, 0x40); break;
    case 0x20: step(table, 0xA0, 0x30); break;
    case 0x30: step(table, 0xD0, 0x30); break;
    default: if (clock & 0x40) step(table, 0x10, 0x40);
    }
}

static void show(int fade)
{
    palette_fade_in in = { ds + 0x104A, ds + 0x104A, ds + (ds[0x368A] ? 0x1C4A : 0x164A), (unsigned)(ds[0x9912] | ds[0x9913] << 8), 1,
                           !ds[0x43DC], ds[0x368C], fade, ds };
    palette_fade_update(&in);
}
static uint32_t shown(unsigned k) { return palette_fade_colour(ds + 0x104A, k) & 0xFFFFFFu; }
static uint32_t rgb(int r, int g, int b) { return (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b; }
static uint32_t entry(unsigned table, unsigned k, int half, int mac)
{
    int c[3];
    for (int i = 0; i < 3; i++) { const int v = ds[table + k * 3 + i] >> half; c[i] = mac ? v << 2 : v << 2 | v >> 4; }
    return rgb(c[0], c[1], c[2]);
}

static int model(const char *file)
{
    FILE *f = fopen(file, "rb");
    if (!f) return 1;
    static uint8_t first[0x10000];
    const size_t got = fread(first, 1, sizeof first, f);
    fclose(f);
    if (got < 0x2400) return 1;
    char line[128];
    while (fgets(line, sizeof line, stdin)) {
        char *p = line;
        int v[6];
        for (int i = 0; i < 6; i++) v[i] = (int)strtol(p, &p, 10);
        const int clocks = v[4];
        memcpy(ds, first, sizeof ds);
        start_flight(v[0], v[1], v[2], v[3], v[5]);
        for (int t = 1; t <= clocks; t++) tick((unsigned)t);
        show(0);
        for (unsigned k = 0x60; k < 256; k++) printf("%06X", (unsigned)shown(k));
        printf("\n");
    }
    return 0;
}

int main(int argc, char **argv)
{
    palette_fade_enable(1);
    mac_palette_enable(1);
    if (argc == 3 && !strcmp(argv[1], "--model")) { mac_palette_bright_lights(0); return model(argv[2]); }     /* as the Macintosh has them */
    mac_palette_bright_lights(1);

    /* tables: a bright day, dark dusk and night, and the theatre rows */
    for (unsigned i = 0; i < 768; i++) { ds[0x164A + i] = (uint8_t)(30 + i % 30); ds[0x194A + i] = (uint8_t)(10 + i % 13); ds[0x1C4A + i] = (uint8_t)(3 + i % 9); }
    for (unsigned i = 0; i < 288; i++) ds[0x1F4A + i] = (uint8_t)(i < 48 || (i >= 144 && i < 192) ? 40 + i % 9 : 5 + i % 11);

    /* a night: starts on the dusk table and goes to the night one, each half as bright where the Macintosh halves */
    start_flight(1, 0, 0, 0, 1);
    show(0);
    CHECK(shown(0x65) == entry(0x194A, 0x65, 1, 1));            /* sky */
    CHECK(shown(0x75) == entry(0x194A, 0x75, 1, 1));            /* the theatre's row */
    CHECK(shown(0xA5) == entry(0x194A, 0xA5, 1, 1));
    CHECK(shown(0xB5) == entry(0x194A, 0xB5, 0, 1));            /* left as it is */
    CHECK(shown(0xF5) == entry(0x194A, 0xF5, 1, 1));
    CHECK(shown(0x55) == entry(0x194A, 0x55, 0, 0));            /* explosions and the cockpit's art: the game's own */
    CHECK(shown(0x25) == entry(0x194A, 0x25, 0, 0));
    CHECK(shown(0x9A) == entry(0x194A, 0x9A, 0, 0));            /* the cockpit's greens, sent as they are */
    put(0x368C, 0);
    show(0);
    CHECK(shown(0x9A) == entry(0x194A, 0x9A, 0, 1));            /* outside: from the start table */
    put(0x368C, 1);
    for (unsigned t = 1; t < 64 * 40; t++) tick(t);
    show(0);
    for (unsigned k = 0x60; k < 0x98; k++) CHECK(shown(k) == entry(0x1C4A, k, k < 0x92, 1));   /* 92h-97h: lamps and lit windows, as bright as the game has them (R190) */
    mac_palette_bright_lights(0);
    show(0);
    for (unsigned k = 0x60; k < 0x98; k++) CHECK(shown(k) == entry(0x1C4A, k, 1, 1));           /* and halved with the rest, as on the Macintosh */
    mac_palette_bright_lights(1);
    CHECK(shown(0xD5) == entry(0x1C4A, 0xD5, 0, 1));

    /* theatre kind 2 has no rows of its own: A0h-AFh are not halved, 70h-7Fh are */
    start_flight(1, 0, 2, 0, 1);
    show(0);
    CHECK(shown(0xA5) == entry(0x194A, 0xA5, 0, 1) && shown(0x75) == entry(0x194A, 0x75, 1, 1));

    /* a day: starts on half the night table and ends on the day table itself, one unit a step, some steps after the DOS one */
    start_flight(0, 0, 0, 0, 1);
    show(0);
    CHECK(shown(0x65) == entry(0x1C4A, 0x65, 1, 1));
    for (unsigned t = 1; t <= 16 + 64 * 9; t++) tick(t);        /* ten steps of the first band */
    show(0);
    CHECK(shown(0x65) == rgb(((ds[0x1C4A + 0x65 * 3] >> 1) + 10) * 4, ((ds[0x1C4A + 0x65 * 3 + 1] >> 1) + 10) * 4, ((ds[0x1C4A + 0x65 * 3 + 2] >> 1) + 10) * 4));
    {   /* the lead: half way to the next step, half way to its colour; a copy a step behind shows the step's own colour */
        const int now = ((ds[0x1C4A + 0x65 * 3] >> 1) + 10) * 4;
        put(0x9912, 16 + 64 * 9 + 32);
        show(1);
        CHECK((int)(shown(0x65) >> 16) == now + 2);
        uint8_t behind[768];
        memcpy(behind, ds + 0x104A, 768);
        for (int i = 0; i < 3; i++) behind[0x65 * 3 + i]--;
        CHECK((int)(palette_fade_colour(behind, 0x65) >> 16 & 255) == now - 4);
        behind[0x65 * 3] = 63;                                  /* a flash: the game's own colour */
        CHECK((palette_fade_colour(behind, 0x65) >> 16 & 255) == 255);
    }
    for (unsigned t = 1; t < 64 * 70; t++) tick(16 + 64 * 9 + t);
    show(0);
    for (unsigned k = 0x60; k < 0x98; k++) CHECK(shown(k) == entry(0x164A, k, 0, 1));

    /* the Macintosh's half-bright start needs more steps than the DOS one here (26 and 21; with the game's own tables both need
     * the same): after the DOS palette has come to rest the clock alone tells how many were taken */
    memset(ds + 0x164A, 30, 768); memset(ds + 0x1C4A, 9, 768); memset(ds + 0x1F4A, 9, 288); memset(ds + 0x1F4A, 30, 48); memset(ds + 0x1FDA, 30, 48);
    for (int n = 0; n < 9; n += 4) {
        start_flight(0, 0, 0, n, 1);
        for (int s = 2 * n, t = 0; s < 30; s++) {
            const int c = (4 + s < 30 ? 4 + s : 30) * 4;
            for (unsigned k = 0x60; k < 0x98; k += 0x15) { show(0); CHECK(shown(k) == rgb(c, c, c)); }     /* 60h, 75h, 8Ah */
            for (; t < 16 + 64 * (s - 2 * n); t++) tick((unsigned)t + 1);                                     /* the band's next step, and not a moment later */
        }
    }

    /* Alt-N: the day table as it is, or the night table */
    put(0x43DC, 1); put(0x368A, 1); build(); show(0);
    CHECK(shown(0x65) == entry(0x1C4A, 0x65, 1, 1));
    put(0x368A, 0); build(); show(0);
    CHECK(shown(0x65) == entry(0x164A, 0x65, 0, 1));

    /* another palette in place of the working one, and the setting off: the game's own colours */
    ds[0x104A + 0x65 * 3] = 1;
    show(0);
    CHECK(shown(0x66) == entry(0x104A, 0x66, 0, 0));
    build();
    mac_palette_enable(0);
    show(1);
    CHECK(shown(0x65) == entry(0x104A, 0x65, 0, 0));
    puts("mac palette ok");
    return 0;
}
