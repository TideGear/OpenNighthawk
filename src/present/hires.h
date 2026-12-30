/* hires.h - Stage 2 (docs/presentation.md): the model polygons refilled on a
 * picture N times finer from their true geometry, tools/hires_subpixel.py in
 * C and held to it by tests/test_hires.c.
 *
 * It runs beside the Stage 1 replay (drawlist.h) with a scale set: each
 * record goes to hires_record first, then to drawlist_record. A filled
 * polygon's edges are tied through their 'G' records to the camera-space
 * vertices ('V'); each vertex is placed where the projection's divide put it,
 * before the numerator/depth shifts and division discard precision; a fine pixel takes the fill when its
 * centre lies inside the verified polygon, with half a fine pixel of
 * inclusive coverage, clipped to its viewport. Orthographic rounding names
 * cell centres. N = 1 retains the original footprint exactly; near-plane
 * polygons are drawn the same way once the footprint test passes. Exact camera
 * snapshots supply the origin even when every edge is viewport-clipped and
 * avoid reused V storage. Missing snapshots, unrelated behind vertices or
 * a footprint more than 3 pixels from the geometry keep the scaled copy
 * (except a near-clipped polygon within hires.c's clip tolerance, and a span
 * polygon the original's clipper overflowed on), as do text, sprites,
 * and blits. HUD lines and ticks are drawn on the fine grid by drawlist.c,
 * retaining the original glyph and artwork pixels. The state is plain data:
 * a copy (memcpy) carries on. */
#ifndef F117R_HIRES_H
#define F117R_HIRES_H

#include "drawlist.h"
#include "band_state.h"
#include "sky_smooth.h"

#include <stdint.h>

#define HIRES_MAP 8192                /* vertex records and edge slots remembered */
#define HIRES_EDGES 512               /* edges a polygon may have */

typedef struct { int ok; int32_t x, y, z, px, py, range; } hires_vertex;
typedef struct {
    int valid, behind, ortho;
    int32_t origin[2];
    hires_vertex a, b;
} hires_snapshot;

typedef struct {
    int32_t slot, x0, y0, x1, y1, st;
    int have_g;                       /* its slot was prepared ('G') */
    hires_vertex a, b;                /* the two vertices the 'G' record named */
    hires_snapshot snap;             /* exact records at edge preparation, when logged */
    int have_crossing;
    int32_t crossing[2];
} hires_edge;

/* the counters hires_subpixel.py prints, by name (hires_stat_name) */
enum {
    HS_POLYGONS, HS_LEFT_NEAREST, HS_REFILLED, HS_FOOT_PIXELS, HS_FOOT_FINE,
    HS_GROW0, HS_GROW05, HS_GROW1, HS_GROW15, HS_GROW2, HS_GROW3,
    HS_NEAR_CLIPPED, HS_FEW_EDGES, HS_NO_VERTICES, HS_BEHIND, HS_NO_DIVISOR, HS_BEYOND, HS_STYLE,
    HS_SPAN_POLYGONS, HS_SPAN_REFILLED, HS_SPAN_BEYOND, HS_SPAN_THIN,
    HS_NEAR_TOLERATED, HS_SPAN_OVERFLOW, HS_SPAN_LINE, HS_SPAN_DEGENERATE,
    HS_OUTLINES, HS_OUTLINES_REFINED,
    HS_COUNT
};
const char *hires_stat_name(int k);

typedef struct {
    int n;
    struct { uint16_t key; uint8_t used; hires_vertex v; } vert[HIRES_MAP];
    struct { uint16_t key; uint8_t used; hires_vertex a, b; hires_snapshot snap; } slot[HIRES_MAP];
    hires_edge pending[HIRES_EDGES];
    int npending;
    struct {
        int active, done, have_rows, nclip, top, nrows;
        int32_t vp[4];
        hires_edge edges[HIRES_EDGES];
        int nedges, njoin;
        int32_t rows[2 * 256];
    } poly;
    struct { int have, n, colour, state, art; double x[32], y[32], dx[32], dy[32]; } span_poly;   /* a 'U' waiting for its span fill;
                                                                       state: its corners are the band state's fine ones */
    sky_bands sky;                    /* the main view's stripes as last painted, for their smooth colours (sky_smooth.h) */
    band_cover band;                  /* the sky and ground band pass being followed (band_state.h), at N > 1 */
    int seen_fill;
    int fill_colour;
    int suppressed;                   /* the page index paused while a refilled polygon's rows arrive, or -1 */
    int32_t origin[2];
    uint64_t stats[HS_COUNT];
} hires;

void hires_init(hires *h, int n);

/* Validate an unclipped L against its exact G snapshot and retain projection fractions. */
int hires_outline_points(const int32_t *g, int ng, const int32_t *l, int nl, double xy[4]);

/* One observer record, before drawlist_record gets it. */
void hires_record(hires *h, drawlist *d, char kind, const int32_t *v, int n);

/* The study's guard on a picture to be shown: a coarse pixel whose eight
 * neighbours hold its value (a flat pixel, which no edge crosses) gets that
 * value on all its fine pixels where the rule left any other (the horizon
 * residue). Adds the flat pixels, those that agreed, and returns those it
 * restored. */
int hires_guard(const uint8_t *coarse, uint8_t *fine, int n, uint64_t *flat, uint64_t *agree);
/* Authoritative fine geometry and HUD strokes can cross cells that look
 * flat at coarse resolution. Exclude drawlist_page.strokes from the guard. */
int hires_guard_masked(const uint8_t *coarse, uint8_t *fine, int n, const uint8_t *strokes,
                       uint64_t *flat, uint64_t *agree);
/* The same, also marking each restored cell DT_GUARD in the diagnostic origin plane `tag`
 * (same layout as fine; diagtag.h) when it is not NULL. */
int hires_guard_masked_tag_rows(const uint8_t *coarse, uint8_t *fine, int n, const uint8_t *strokes,
                                uint64_t *flat, uint64_t *agree, uint8_t *tag, int ylo, int yhi);   /* coarse rows [ylo, yhi) only */
int hires_guard_masked_tag(const uint8_t *coarse, uint8_t *fine, int n, const uint8_t *strokes,
                           uint64_t *flat, uint64_t *agree, uint8_t *tag);

#endif
