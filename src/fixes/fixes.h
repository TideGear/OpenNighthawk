/* fixes.h - switchable fixes for the original game's bugs (docs/bugs.md).
 *
 * Every fix is off unless switched on: the original, bugs included, stays
 * the reference. A code fix is a run-time override (recomp_rt.h) pinned to
 * the exact shipped file it was written against.
 */
#ifndef F117R_FIXES_H
#define F117R_FIXES_H

#include "machine.h"

#include <stdio.h>

/* Room for the fixes and for the list of their ids as text (session logs, the
 * .fixset file, the menu, the INI). fixes.c refuses to compile past FIXES_MAX;
 * an id has at most 7 characters. */
#define FIXES_MAX 160
#define FIXES_TEXT (FIXES_MAX * 10)

/* Register every fix (off). Safe to call more than once. */
void fixes_register(void);
/* Switch a fix by its bug ID ("D5"), or "all"; the number switched. */
int  fixes_enable(const char *id, int on);
void fixes_list(FILE *f);
/* Read-only normal-play default for a listed repair; never switches fixes. */
int fixes_default_enabled(const char *id);
/* Whether one fix is on (host-side fixes such as D107 ask). */
int fixes_is_on(const char *id);
int fixes_round_at(int step_time, int rate);         /* D211: the nearest whole number to step_time / rate */
void fixes_missile_left(const machine_t *m, unsigned slot, uint16_t x, uint16_t y, double left[2]);     /* D218: what a missile's whole place leaves over, in map units */
int fixes_blink(uint16_t pictures, uint16_t rate);   /* D209: is what blinks on? From the picture counter [3D8E] and the pictures a second [368E]. */
/* The fixes now on, space-separated ("" for the original). */
void fixes_enabled(char *out, size_t n);
/* Switch on each fix a recorded session names; 0 if one is unknown. */
int  fixes_enable_list(const char *ids);
/* Host state used by fixes, saved/restored around a speculative draw on a
 * copied machine. The enabled set is unchanged; the copy runs the same fixes. */
size_t fixes_pending_size(void);
void fixes_pending_save(void *dst);
void fixes_pending_restore(const void *src);
void fixes_pending_drawing(void *saved);         /* the saved state is a copy's that only draws */
/* D34's records past the game's table of destroyed objects, oldest first: level, object, cell x, cell y, type. */
const uint8_t (*fixes_scene_records(int *n))[5];
/* D192: which object of a map tile (n records of 7 bytes at DS:list) the entry stands on, or -1. */
int fixes_river_standin(const machine_t *m, uint16_t bank, unsigned model, long x, long y);      /* D227: a level-3 piece (128 units to a km) that only stands in for a river of level 2 */
int fixes_stands_on(const machine_t *m, uint16_t ds, uint16_t list, int n, int entry);
/* machine_hooks.file_data: the data corrections of the fixes that are on. */
void fixes_file_data(void *user, machine_t *m, const char *name, long size, long pos,
                     uint8_t *buf, size_t n);

#endif
