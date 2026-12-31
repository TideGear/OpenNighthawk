/* map_marks.h - the moving marks on the cockpit map (R70).
 *
 * Each game step redraws them on a work copy of the map window: the clean map from page 2, then the contacts (0000:8625),
 * the warning arc and the waypoint legs (0000:87C1), then the player's arrow. The next step starts by copying the window to
 * the display. An arc or a leg is also drawn straight onto the display, over the previous step's map.
 *
 * The feed records the copied map marks and the live warning segments separately. In the fine picture their original
 * lines draw nothing. Each pass is interpolated with the same pass from the next step. The coarse replay is unchanged. */
#ifndef F117R_MAP_MARKS_H
#define F117R_MAP_MARKS_H

#include "machine.h"

#include <stdint.h>

#define MAP_MARK_LINE_MAGIC 0x4D41524B      /* v[7] of an 'N' record (8 values) that draws a map mark */
enum { MAP_DOT, MAP_LEG, MAP_ARC, MAP_ARC_BLEND };
/* One mark: what it is, which one (the caller and its index), the colour, and its points in 1/256 of a map unit: a dot's
 * place in x0, y0, its cells a side in x1, and y1 set for a ground site, which keeps the original's cells. Legs use
 * map units. Warning segments use the library's clipped screen cells, with the map centre and radius retained for
 * matching. A blended segment keeps both native lines. CX/CY then hold the other line's endpoints (x in the low
 * 9 bits, y above it), and R is its weight in 1/65536. */
enum { MM_KIND, MM_KEY, MM_COLOUR, MM_X0, MM_Y0, MM_X1, MM_Y1, MM_CX, MM_CY, MM_R, MM_N };
/* The display's segment, the map's origin and zoom, the player's marker (colour 0 when there is none; place and
 * heading in 1/256 of a unit), the number of marks, how far all of it stands from its place in 1/65536 of a screen cell
 * (R170: a copy that shows the map on its way to a new centre; else 0), the marks. */
enum { MW_SEG, MW_OX, MW_OY, MW_ZOOM, MW_COLOUR, MW_X, MW_Y, MW_HDG, MW_COUNT, MW_PX, MW_PY, MW_HEAD };
enum { MAP_MARKS_RECORD = 'w', MAP_ARCS_RECORD = 'u' };
enum { MAP_LEFT = 74, MAP_TOP = 110, MAP_RIGHT = 151, MAP_BOTTOM = 170 };
#define MAP_MARKS_MAX 96
#define MAP_MARKS_WORDS (MW_HEAD + MAP_MARKS_MAX * MM_N)

typedef struct {
    int32_t w[MAP_MARKS_WORDS];
    int32_t arcs[MAP_MARKS_WORDS];          /* warning segments drawn directly onto the display */
    int     work, pen;                      /* the work copy's segment (0: no clean map yet), the library's pen */
} map_marks;

/* Every record in order. For an 'N' that draws a mark: 1, and out[8] is the record to keep instead. For the copy that
 * shows the map: 2, and the map record (g->w, MW_HEAD + MM_N * count values) follows it. Else 0. */
int map_marks_prim(map_marks *g, const machine_t *m, char kind, const int32_t *v, int n, int32_t out[8]);

/* The same for a copy of the machine (rerun.c), whose marks are the steps' own: 1 and out[8] for a mark's line, 2 for the
 * copy that shows the map (an empty map record follows it, filled in when the picture is drawn), else 0. */
int map_marks_copy_prim(const machine_t *m, char kind, const int32_t *v, int n, int32_t out[8]);

/* s moved by w towards o (two map records; s_newer: s is the later step). Returns the number of values written. */
int map_marks_blend(const int32_t *s, int ns, const int32_t *o, int no, double w, int s_newer, int32_t *out);

/* A map position in screen cells (fractional), with the original's 16-bit wrap. */
void map_marks_screen(const int32_t *w, double x, double y, double *sx, double *sy);

#endif
