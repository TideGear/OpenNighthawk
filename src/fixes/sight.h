/* sight.h - does a mountain stand between two points? (docs/terrain-masking.md)
 *
 * Worked out from the map the game holds in its own memory, the same way on
 * every machine and in every picture mode. Reads only; nothing in the game's
 * memory, registers or clock changes. */
#ifndef F117R_SIGHT_H
#define F117R_SIGHT_H

#include "machine.h"

/* x east and y north in 1/2048 km (32 to one of the game's position words), z feet of altitude. */
typedef struct { int32_t x, y, z; } sight_point;

/* 1 if a mountain or hill is in the way. One that holds an end of the line itself is left out: a radar on a slope is not blind. */
int sight_blocked(const machine_t *m, uint16_t ds, const sight_point *a, const sight_point *b);
/* How many mountains the map in memory has (tests, diagnostics). */
int sight_mountains(const machine_t *m, uint16_t ds);

#endif
