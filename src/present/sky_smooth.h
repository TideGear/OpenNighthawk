/* sky_smooth.h - the smooth sky, ground and sea of the Enhanced presentation (R145, 29 Dec 2026).
 *
 * The game paints the sky and the ground as sixteen flat stripes each, and water by moving the ground's colours 70h-7Fh to
 * F0h-FFh (deep) or 60h-6Fh (shallow). Remastered shades them: the edge between two stripes takes the mean of their colours and
 * the colour runs evenly across each stripe (remaster_live.c, draw_scene_ex). The same colours here, for a picture that is still
 * colour numbers: all the stripes' edges are parallel, so a table over the distance from the horizon holds every colour. A pixel
 * takes its colour from it when the stripes themselves left it (their origin tag, diagtag.h) or, for water and for a picture
 * without tags (the Macintosh release's, src/mac), when it has the very number the stripe at that place has. */
#ifndef F117_SKY_SMOOTH_H
#define F117_SKY_SMOOTH_H

#include "band_state.h"

/* The stripes of the main view as a picture has them (hires.c). ox, oy: where the view starts in the 320 x 200 picture. */
typedef struct { int valid, ox, oy, xmax, ymax; band_fine_list fine; } sky_bands;

enum { SKY_SMOOTH_ROOM = 16384, SKY_SKY = 0, SKY_LAND, SKY_DEEP, SKY_SHALLOW, SKY_KINDS };
typedef struct {
    int on, x0, y0, x1, y1;                 /* the view, in the picture's pixels: x0 <= x < x1 */
    int32_t dx, dy, from;                   /* the place in the tables, in 1/65536: from + x * dx + y * dy */
    int count;
    uint64_t colour[SKY_KINDS][SKY_SMOOTH_ROOM];      /* red, green, blue in 1/256 levels, 16 bits each; 0: no stripe here */
    uint8_t low[2][SKY_SMOOTH_ROOM], high[2][SKY_SMOOTH_ROOM];      /* the sky's and the ground's colour numbers here and a pixel and a half around, less 80h and 70h */
} sky_smooth;

/* The tables for a picture of `scale` pixels and `rows` rows to one of the stripes' units, with its 256 plain colours. 0 when there
 * is nothing to smooth. */
int sky_smooth_make(sky_smooth *s, const sky_bands *b, const uint32_t pal[256], double scale, double rows);

/* One row: w colour numbers, their origin tags (or NULL) and the 256 plain colours in, w pixels out. */
void sky_smooth_row(const sky_smooth *s, int y, const uint8_t *src, const uint8_t *tag, const uint32_t pal[256], uint32_t *dst, int w);

#endif
