/* palette_fade.h - the dusk fade (R113, 19 Dec 2026).
 *
 * In flight the game moves its time-of-day palette one unit at a time: every 16 s of the mission clock
 * (DS:9912, seconds) one band of the live palette at DS:104A steps one unit toward its target (VGAME 4E5F,
 * vgame_frame_palette_cycle; bands 10h-4Fh every 128 s, 60h-9Fh, A0h-CFh and D0h-FFh every 64 s). Each step
 * changes a quarter of the picture at once. The fade shows such a step as a slow change from the old colour to
 * the new over that band's interval, a step behind the game and always between two colours the game shows.
 * Anything else (flashes, the blinking entry 0Dh, mission start, menus) stays as the game draws it.
 *
 * The game's palette and every index match stay six-bit; only the colours put on the screen read the faded
 * ones, and only for a palette whose entry still holds the value the fade moves toward. */
#ifndef F117_PALETTE_FADE_H
#define F117_PALETTE_FADE_H

#include <stdint.h>

/* On by default; F117_DUSK_FADE=0 turns it off. The host turns it off for the Original presentation. */
void palette_fade_enable(int on);
int palette_fade_enabled(void);

/* The main thread, once a loop pass: the newest captured palette (768 six-bit bytes), whether the game is in
 * flight, and the mission clock in seconds. */
void palette_fade_update(const uint8_t *dac6, int in_flight, unsigned seconds);

/* Entry `index` of a six-bit palette as 0xFFRRGGBB: the faded colour while that entry fades toward the value it
 * holds here, else the usual expansion (v << 2 | v >> 4). Any thread. */
uint32_t palette_fade_colour(const uint8_t *dac6, unsigned index);

/* A composite reads one fade from start to end: remaster_live_set_palette pins the current one (1) and lets it go (0);
 * remaster_live_set_palette_thread does the same for the calling thread only. */
void palette_fade_pin(int on);
void palette_fade_pin_thread(int on);

/* All 256 entries as eight-bit bytes (R, G, B), for the GPU's palette buffer. */
void palette_fade_expand8(const uint8_t *dac6, uint8_t *out8);

#endif
