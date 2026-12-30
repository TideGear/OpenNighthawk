/* palette_fade.h - the dusk fade (R113, 19-20 Dec 2026).
 *
 * In flight the game moves its time-of-day palette one unit at a time (VGAME 4E5F, vgame_frame_palette_cycle): when
 * the mission clock DS:9912 (seconds) has its low six bits at 00h, 10h, 20h or 30h, one band of its working palette at
 * DS:104A steps one unit toward the target (DS:164A, or DS:1C4A when [368A] is set) and is sent to the screen: band
 * 10h-4Fh at seconds 64 modulo 128 (bit 6 set), 60h-9Fh at 16, A0h-CFh at 32 and D0h-FFh at 48 modulo 64; with the
 * cockpit shown ([368C]) 98h-9Fh are stepped but not sent; nothing steps while [43DC] is set. Each step changes about a
 * quarter of the picture at once.
 *
 * The step is predictable, so the fade leads: between two steps of a band each colour moves from the one the screen
 * has to the one the game's next step will give it, arriving as the game gets there. Nothing jumps, and every colour
 * shown lies between two the game shows. Anything else (flashes, the blinking entry 0Dh, mission start, menus, an
 * entry the screen does not show as the working palette has it) is shown as drawn.
 *
 * The Macintosh version's darker nights (R144, mac_palette.h) are worked out here too, for the entries it changes: they
 * lead to its next step in the same way, and Original shows them stepping.
 *
 * The game's palette and every index match stay six-bit; only the colours put on the screen read the faded ones, and
 * only for a palette whose entry still holds the value the fade was worked out from. */
#ifndef F117_PALETTE_FADE_H
#define F117_PALETTE_FADE_H

#include <stdint.h>

/* On by default; F117_DUSK_FADE=0 turns it off. */
void palette_fade_enable(int on);
int palette_fade_enabled(void);

/* What the main thread reads from the game once a loop pass. */
typedef struct {
    const uint8_t *dac6;        /* the newest palette on the screen (768 six-bit bytes) */
    const uint8_t *work;        /* the game's working palette, DS:104A */
    const uint8_t *target;      /* the table it steps toward: DS:164A, or DS:1C4A when [368A] is set */
    unsigned seconds;           /* DS:9912 */
    int in_flight;              /* VGAME running, a graphics picture */
    int cycling;                /* [43DC] is 0 */
    int cockpit;                /* [368C] is not 0 */
    int fade;                   /* Enhanced or Remastered: the colours lead to the next step; Original keeps the steps */
    const uint8_t *mac_ds;      /* the program's data segment, for the Macintosh's colours (mac_palette.h); NULL: the DOS ones */
} palette_fade_in;
void palette_fade_update(const palette_fade_in *in);

/* Entry `index` of a six-bit palette as 0xFFRRGGBB: the faded colour while that entry fades from the value it holds
 * here, else the usual expansion (v << 2 | v >> 4). Any thread. */
uint32_t palette_fade_colour(const uint8_t *dac6, unsigned index);

/* A composite reads one fade from start to end: remaster_live_set_palette pins the current one (1) and lets it go (0);
 * remaster_live_set_palette_thread does the same for the calling thread only. */
void palette_fade_pin(int on);
void palette_fade_pin_thread(int on);

/* All 256 entries as eight-bit bytes (R, G, B), for the GPU's palette buffer. */
void palette_fade_expand8(const uint8_t *dac6, uint8_t *out8);

#endif
