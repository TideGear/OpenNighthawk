/* mac_palette.h - the Macintosh version's flight colours (R144, 29 Dec 2026).
 *
 * The Macintosh release holds the same three time-of-day tables as the DOS game, byte for byte (entries 50h-FFh of
 * DS:164A, 194A and 1C4A are its tables at A5-141CA, A5-13DAA and A5-1398A), but its set-up routine (2.3.2, CODE 2:0580C)
 * halves most of the two dark ones before they are used: value * 50 / 100 on the six-bit value, for entries 50h-97h and
 * F0h-FFh, and for the sixteen theatre colours that replace 70h-7Fh and A0h-AFh outside theatre kind 2. The day table is
 * left alone. The flight then starts on a dark table and steps one unit at a time toward its target exactly as the DOS
 * game does (CODE 2:0602C, CODE 13:07468 and 06D74; VGAME E530, 4E5F and 4973), so its nights and the start and end of
 * its days are darker and the middle of the day is the same.
 *
 * Nothing of the Macintosh program is needed: the tables are the player's own DOS ones, read from the game's memory. Only
 * the colours put on the screen change; the game's palette stays as it is, and every comparison of palette entries keeps
 * using it.
 *
 * Entries that keep the DOS colours: 00h-4Fh (the DOS cockpit's own art, which the Macintosh replaces with its own) and
 * 50h-5Fh (the explosions' colours: the Macintosh takes them from its own explosion picture, at full brightness day and
 * night, as the DOS tables have them).
 *
 * One thing we do differently on purpose (R190, 2 Jan 2027): the Macintosh halves the lamps and lit windows (92h-97h) with
 * everything else. Here they keep the DOS game's brightness, as a darker night does not dim a lamp. */
#ifndef F117_MAC_PALETTE_H
#define F117_MAC_PALETTE_H

#include <stdint.h>

/* On by default; F117_MAC_PALETTE=0 or mac_palette_enable(0) turns it off. */
void mac_palette_enable(int on);
int mac_palette_enabled(void);

/* Lamps and lit windows (92h-97h) keep the DOS game's brightness at night; on by default. F117_MAC_LIGHTS=0 or mac_palette_bright_lights(0): halved
 * with everything else, as on the Macintosh. */
void mac_palette_bright_lights(int on);

/* The flight program's palette variables, read from its data segment. */
typedef struct {
    const uint8_t *start, *target;      /* the DOS tables the working palette left and steps toward (768 six-bit bytes) */
    const uint8_t *work;                /* the DOS working palette, DS:104A */
    int start_dark, target_dark;        /* the table is one of the two dark ones */
    int theatre_rows;                   /* the theatre's own colours are in rows 70h and A0h ([0D47] is not 2) */
    int stepping;                       /* the palette follows the clock ([43DC] is 0) */
    int cockpit;                        /* [368C] is not 0 */
    int steps_at_start;                 /* the steps taken before the mission's clock starts: 2 * ([98A0] >> 8) */
    unsigned clock;                     /* DS:9912 */
} mac_palette_state;

/* Reads the state from the flight program's data segment (64 KB at ds). */
void mac_palette_read(const uint8_t *ds, mac_palette_state *st);

/* Entries 60h-97h and A0h-FFh follow the clock in three bands; 98h-9Fh are the cockpit's, or the start table's outside. */
enum { MAC_BAND_NONE = -1, MAC_BAND_60, MAC_BAND_A0, MAC_BAND_D0, MAC_BAND_COCKPIT };
int mac_palette_band(unsigned entry);

/* The six-bit colour of an entry in one of the Macintosh's tables. */
void mac_palette_table(const mac_palette_state *st, const uint8_t *table, int dark, unsigned entry, uint8_t out[3]);

/* How many steps a band has taken since its start table; -1 when the DOS working palette is on no path of the two tables
 * (the program is loading another palette): the band is then shown as the game has it. */
int mac_palette_steps(const mac_palette_state *st, int band);

/* The DOS and the Macintosh colour of an entry after `steps` steps, both six-bit. */
void mac_palette_dos_at(const mac_palette_state *st, unsigned entry, int steps, uint8_t out[3]);
void mac_palette_at(const mac_palette_state *st, unsigned entry, int steps, uint8_t out[3]);

/* A six-bit value as the Macintosh sends it: shifted left twice and repeated in the low byte (CODE 2:05830), so the
 * brightest is 252 of 255. */
static inline uint8_t mac_palette_expand(uint8_t v) { return (uint8_t)(v << 2); }

#endif
