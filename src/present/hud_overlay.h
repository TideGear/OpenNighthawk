/* hud_overlay.h - the state-driven HUD in the replay (docs/presentation.md, "The state-driven HUD").
 *
 * With a scale N > 1, the observer's 'h' record (the HUD pass's starting state, hud_state.h) makes the
 * replay draw the HUD pass (tapes, heading strip, frame, reticle, G meter, pitch ladder) on the fine grid from
 * the state itself, and the records of the pass that those replace (hud_cover.h) keep their coarse effect but
 * leave the fine picture alone. The panel pass's HUD items (texts, readouts, flight-path marker, bars, cross,
 * cue, outlines, message) are drawn the same way from the observer's 'p' record, and the moving map's arrow
 * from its 'm' record. N = 1 and a log without these records are the original's replay unchanged. */
#ifndef F117R_HUD_OVERLAY_H
#define F117R_HUD_OVERLAY_H

#include "drawlist.h"

/* Called first by drawlist_record: 1 when it handled the record (an 'h', or a record of the pass the fine
 * picture replaces, which it ran with the fine mirror off), 0 to let the replay handle it as usual. */
int hud_overlay_hook(drawlist *d, char kind, const int32_t *v, int n);

/* An exact place for the next record (R155, Remastered's copies only; rerun.c glide_exec), in 256ths of an old pixel: GLIDE_LINE x0 y0 x1 y1 and the window left, right,
 * top, bottom in whole pixels; or how far the next picture ('S'), the next text ('T') or the next four lines (a box) stand from the game's whole-pixel place.
 * Word 9: the line's second end, or the text, belongs to the box just drawn round the game's point (words 10, 11): it takes the place that box was given. */
#define GLIDE_RECORD 'g'
#define GLIDE_WORDS 12
enum { GLIDE_NONE, GLIDE_LINE, GLIDE_PICTURE, GLIDE_TEXT, GLIDE_BOX, GLIDE_SPRITE, GLIDE_MAP };      /* GLIDE_SPRITE: the scaled picture's ('W') left, top, width and height */

/* The origin tags the state-driven HUD gives the diagnostic plane (diagtag.h's own enum is left alone). */
enum { DT_HUD_STATE_LINE = 240, DT_HUD_STATE_TEXT = 241 };
#define HUD_STATS 18

/* A check for tests: with it on, every record the fine picture replaces is run between two copies of the fine
 * page, and a record that changed it is counted ("leaked"). Slow; off by default. */
void hud_overlay_debug(int on);

/* On by default; F117_PRESENT_HUD=old turns it off (the earlier HUD, for comparisons). */
void hud_overlay_enable(int on);
int hud_overlay_enabled(void);
/* Remastered: the moving map's aircraft as a solid triangle turning with the heading, not the 4 x 4 sprite's eight
 * directions. Off by default; F117_MAP_TRIANGLE=0 keeps the sprite. */
void hud_overlay_map_triangle(int on);
/* its length in per cent of the sprite's (100) and the angle at its nose in degrees (40: the sprite's length and area) */
void hud_overlay_map_marker_size(int percent);
void hud_overlay_map_marker_angle(int degrees);
void hud_overlay_map_marker_outline(double game_pixels);   /* R104: the dark outline round it, in game pixels (0 none) */
void hud_overlay_map_marker_outline_colour(uint32_t rgb);  /* R104: its colour, 0xRRGGBB (black by default); the nearest of the game's palette is drawn */
void hud_overlay_note_palette(const uint8_t *dac);          /* the presented frame's 768 six-bit DAC bytes, for that nearest colour (the main thread) */

/* What the HUD did on this replay: HUD passes seen, passes drawn from state, passes left on the original
 * path (no driver tick table, no font yet, no page), records that left the prediction, records replaced and
 * kept, unsupported states. */
void hud_overlay_stats(const drawlist *d, uint64_t out[HUD_STATS]);
const char *hud_overlay_stat_name(int k);

#endif
