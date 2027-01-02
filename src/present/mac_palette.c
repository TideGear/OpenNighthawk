/* mac_palette.c - the Macintosh version's flight colours (R144): see mac_palette.h. */
#include "mac_palette.h"

#include <stdlib.h>
#include <string.h>

static int g_on = -1;
void mac_palette_enable(int on) { g_on = on ? 1 : 0; }
int mac_palette_enabled(void)
{
    if (g_on < 0) { const char *e = getenv("F117_MAC_PALETTE"); g_on = !(e && atoi(e) == 0); }
    return g_on;
}

/* The lights keep the brightness the game gave them (R190, owner 2 Jan 2027: "a dark night shouldn't really dim lights"). Entries 92h-97h are the
 * only ones of 60h-FFh that the two dark tables leave bright: two reds, two whites, the yellow of lit windows and doorways (96h, grey by day) and
 * green. In all 989 models no surface and no line has 92h-95h or 97h: they are the 13,985 lamps. The Macintosh halves the whole block. */
static int g_lights = -1;
void mac_palette_bright_lights(int on) { g_lights = on ? 1 : 0; }
static int lights_bright(void)
{
    if (g_lights < 0) { const char *e = getenv("F117_MAC_LIGHTS"); g_lights = !(e && atoi(e) == 0); }
    return g_lights;
}

enum { T_DAY = 0x164A, T_DUSK = 0x194A, T_NIGHT = 0x1C4A };        /* the DOS base tables */

static unsigned word(const uint8_t *ds, unsigned at) { return (unsigned)(ds[at] | ds[at + 1] << 8); }

void mac_palette_read(const uint8_t *ds, mac_palette_state *st)
{
    const int night = word(ds, 0x368A) != 0, by_hand = word(ds, 0x43DC) != 0;
    /* 1039:0000 (CODE 2:05E88): by the clock a day starts on the night table and a night on the dusk one; by hand (Alt-N)
     * the day and the night table are shown as they are. */
    const unsigned start = by_hand ? (night ? T_NIGHT : T_DAY) : night ? T_DUSK : T_NIGHT;
    const unsigned target = by_hand ? start : night ? T_NIGHT : T_DAY;
    st->start = ds + start;
    st->target = ds + target;
    st->work = ds + 0x104A;
    st->start_dark = start != T_DAY;
    st->target_dark = target != T_DAY;
    st->theatre_rows = ds[0x0D47] != 2;
    st->stepping = !by_hand;
    st->cockpit = word(ds, 0x368C) != 0;
    st->steps_at_start = 2 * (int)(word(ds, 0x98A0) >> 8 & 15);
    st->clock = word(ds, 0x9912);
}

int mac_palette_band(unsigned k)
{
    if (k >= 0x60 && k < 0x98) return MAC_BAND_60;
    if (k >= 0x98 && k < 0xA0) return MAC_BAND_COCKPIT;
    if (k >= 0xA0 && k < 0xD0) return MAC_BAND_A0;
    if (k >= 0xD0 && k <= 0xFF) return MAC_BAND_D0;
    return MAC_BAND_NONE;
}

void mac_palette_table(const mac_palette_state *st, const uint8_t *table, int dark, unsigned k, uint8_t out[3])
{
    /* CODE 2:05898 and 0593C: entries 50h + 00h..47h and 50h + A0h..AFh. The theatre rows are halved in their own tables
     * (05A58, 05AF0, 05BF0, 05C88) before CODE 2:05D8C copies them to rows 70h and A0h. */
    const int half = dark && !(k >= 0x92 && k <= 0x97 && lights_bright()) && (k < 0x98 || k >= 0xF0 || (st->theatre_rows && k >= 0xA0 && k < 0xB0));
    for (int c = 0; c < 3; c++) out[c] = (uint8_t)(half ? table[k * 3 + c] * 50 / 100 : table[k * 3 + c]);
}

/* v0 after `steps` steps of one toward v1 */
static uint8_t toward(uint8_t v0, uint8_t v1, int steps)
{
    const int d = v1 - v0;
    if (d >= 0) return (uint8_t)(steps < d ? v0 + steps : v1);
    return (uint8_t)(steps < -d ? v0 - steps : v1);
}

void mac_palette_dos_at(const mac_palette_state *st, unsigned k, int steps, uint8_t out[3])
{
    for (int c = 0; c < 3; c++) out[c] = toward(st->start[k * 3 + c], st->target[k * 3 + c], steps);
}

void mac_palette_at(const mac_palette_state *st, unsigned k, int steps, uint8_t out[3])
{
    uint8_t a[3], b[3];
    mac_palette_table(st, st->start, st->start_dark, k, a);
    if (mac_palette_band(k) == MAC_BAND_COCKPIT) { memcpy(out, a, 3); return; }   /* CODE 2:05FC2: put back from the start table, never stepped */
    mac_palette_table(st, st->target, st->target_dark, k, b);
    for (int c = 0; c < 3; c++) out[c] = toward(a[c], b[c], steps);
}

static const struct { uint8_t first, count, phase; } BANDS[3] = { { 0x60, 0x38, 0x10 }, { 0xA0, 0x30, 0x20 }, { 0xD0, 0x30, 0x30 } };

static int on_path(const mac_palette_state *st, int band, int steps)
{
    for (unsigned k = BANDS[band].first, e = k + BANDS[band].count; k < e; k++) {
        uint8_t v[3];
        mac_palette_dos_at(st, k, steps, v);
        if (memcmp(v, &st->work[k * 3], 3)) return 0;
    }
    return 1;
}

int mac_palette_steps(const mac_palette_state *st, int band)
{
    if (band == MAC_BAND_COCKPIT) band = MAC_BAND_60;                 /* stepped with 60h-97h in the DOS working palette */
    if (band < 0 || band > MAC_BAND_D0) return -1;
    if (!st->stepping) return on_path(st, band, 0) ? 0 : -1;
    /* By the clock: the steps before the start, and one each time its low six bits passed the band's phase. Once the DOS palette
     * has come to rest only the clock can tell. */
    const int by_clock = st->steps_at_start + (int)((st->clock + 64u - BANDS[band].phase) / 64u);
    if (on_path(st, band, by_clock)) return by_clock;
    /* Otherwise (in the moment between the clock and the step it causes, for one) from the palette itself: the entry that has
     * moved furthest. */
    int far = 0;
    for (unsigned k = BANDS[band].first, e = k + BANDS[band].count; k < e; k++)
        for (int c = 0; c < 3; c++) {
            const int d = abs(st->work[k * 3 + c] - st->start[k * 3 + c]);
            if (d > far) far = d;
        }
    return on_path(st, band, far) ? far : -1;
}
