/* drawlist.h - the Stage 1 replay (docs/presentation.md): the original's
 * work page and display rebuilt at 320x200 from the draw records the
 * observer gives (src/matched/observe.h), by the original's own rasteriser
 * rules. A port of tools/drawlist_frame.py, held to it and to the page dumps
 * by tests/test_drawlist.c.
 *
 * The replay keeps its own copy of each page it was seeded with (the work
 * page 'Z' and the display 'Y', as the observer dumps them) and draws every
 * record on it in order. A record that names a page it does not hold draws
 * nothing. It never reads the machine: what it needs comes in the records.
 *
 * With a scale N (drawlist_set_scale), each page also keeps its first 320x200
 * bytes N times finer in each direction (tools/hires_frame.py's HiPage):
 * every write is mirrored there as an N x N block, unless the page is
 * suppressed while a polygon refilled on the finer grid (hires.h) paints its
 * coarse rows. HUD lines and ticks are redrawn on the fine grid with
 * scale-proportional or chosen stroke width; colour operations preserve
 * those fine pixels. A blit or page copy between two held pages carries
 * the fine rows across. Blits through unseeded pages retain a bounded cache
 * of fine rectangles, restored only while their logged coarse bytes match. */
#ifndef F117R_DRAWLIST_H
#define F117R_DRAWLIST_H

#include "hud_cover.h"

#include <stdint.h>

#define DRAWLIST_PAGES 4
#define DRAWLIST_OVERLAYS 24      /* fine rectangles kept for pages the replay does not hold */

typedef struct {
    uint16_t seg;
    unsigned size;                /* 65,536 for a work page, 64,000 for the display (as dumped) */
    uint8_t  b[65536];
    uint8_t *hi;                  /* the finer picture, 320N x 200N, or NULL */
    int      n, suppress;
    uint8_t  strokes[64000 / 8];  /* coarse cells with authoritative fine strokes/geometry, for the flat guard */
    uint8_t  hud_strokes[64000 / 8]; /* actual HUD strokes */
    uint8_t *tag;                 /* diagnostic only (diagtag.h): the path that wrote each fine pixel, or NULL */
} drawlist_page;

/* A rectangle blitted to a page the replay does not hold (the cockpit-art page also keeps the
 * map's terrain between frames): its coarse bytes and fine rows, so that the blit that brings it
 * back, whose source the log carries only as coarse bytes, can bring the fine rows too. They are
 * used only while the coarse bytes the log carries still equal the ones kept. */
typedef struct {
    uint16_t seg;
    int32_t x, y, w, h, n;
    uint8_t *tag;                 /* diagnostic origin plane, same size as hi, or NULL */
    uint8_t *b, *hi, *strokes;    /* w*h coarse bytes, (w*n)*(h*n) fine bytes, w*h flags (bit 0 guard protection, bit 1 HUD stroke) */
} drawlist_overlay;

typedef struct {
    drawlist_page page[DRAWLIST_PAGES];
    drawlist_overlay overlay[DRAWLIST_OVERLAYS];
    int noverlay, overlay_next;
    int      npages;
    int      n;                   /* the fine picture's scale, 0 for none */
    int      line_width;          /* fine HUD strokes: 0 uses the scale, else output pixels */
    int      have_seg;            /* seeded with a work page: records before it are skipped */
    uint16_t seg, origin;         /* the work page and the library origin at the phase start */
    int      colour;              /* the library colour (entries 32/33, text), -1 not yet set */
    int      fill_colour;         /* the colour word the model fill uses ([8606]), -1 none */
    int      prefer_logged;       /* a page copy takes its logged source bytes even when the
                                     source page is held (as drawlist_frame.py does) */
    /* offsets of the work page written from the original's bytes this phase */
    uint8_t  copied[65536 / 8];
    unsigned ncopied;
    uint8_t  diag_b, diag_q;      /* diagnostic: the origin tag the coarse rows of the current polygon / span fill take */
    /* what had no rule or no data */
    hud_ov   hud;                 /* the state-driven HUD: the pass being followed, the fonts, the counters (hud_overlay.h) */
    unsigned long long outline_no_rule, blits_no_source, copies_no_source, sprites_no_source, text_no_font,
                       recolour_no_rule;
} drawlist;

void drawlist_init(drawlist *d);

/* Diagnostic origin planes (diagtag.h): off unless enabled before the pages are seeded. With
 * them on, every page keeps a byte per fine pixel naming what wrote it. The tag set by
 * drawlist_diag_stroke_tag is what the next fine stroke takes (hires.c, for a thin strip). */
void drawlist_box_overlay(int on);       /* the render copy draws the precise weapon box in the game's place (Remastered) */
void drawlist_diag_enable(int on);
void drawlist_diag_stroke_tag(uint8_t tag);

/* Keep a picture n times finer (1 or more; 0 none) on the pages seeded from
 * now on; drawlist_free releases them, drawlist_reset forgets the pages but
 * keeps the scale. A drawlist with fine pages is copied by drawlist_copy. */
void drawlist_set_scale(drawlist *d, int n);
void drawlist_set_line_width(drawlist *d, int width);
void drawlist_free(drawlist *d);
void drawlist_reset(drawlist *d);
void drawlist_reset_keep_overlays(drawlist *d);   /* a reset that keeps the kept fine rectangles */
void drawlist_copy(drawlist *dst, const drawlist *src);
/* drawlist_copy that leaves the pages' fine pixels (and tags) behind: each row is fetched from src when something first needs it, without the part painted over by then.
 * Every page looked up (drawlist_get, drawlist_page_of) is whole. src must not change until drawlist_defer_end, which forgets what was never fetched: after it only a page
 * looked up before it may be read. On the calling thread only. */
void drawlist_copy_deferred(drawlist *dst, const drawlist *src);
void drawlist_defer_end(drawlist *d);
drawlist_page *drawlist_page_unfetched(drawlist *d, uint16_t seg);                /* a page as it stands: the caller writes fine pixels only where it says so with: */
void drawlist_covered(drawlist *d, const drawlist_page *p, int fy, int l, int r);  /* fine pixels l..r of row fy are about to be written, colour and tag, unread */
/* drawlist_copy with each page's fine rows (and tags) copied only for coarse rows [y0[k], y1[k]): dst must hold src's pages at the same scale
 * (it was copied from src before), else it copies nothing and returns 0 (step A, drawfeed.c) */
int drawlist_copy_rows(drawlist *dst, const drawlist *src, const int *y0, const int *y1);

/* Give the replay a page as it stands: 'Z' the work page at a phase's start
 * (its segment and the library origin then; it starts a phase), 'Y' the
 * display. size is the bytes given. */
void drawlist_seed(drawlist *d, char kind, uint16_t seg, uint16_t origin, const uint8_t *bytes, unsigned size);

/* A phase begins on the work page seg with the library origin as given,
 * without new bytes ('Z' does this as well as seeding). */
void drawlist_phase(drawlist *d, uint16_t seg, uint16_t origin);

/* One observer record: its kind and values (the log line without the clock). */
void drawlist_record(drawlist *d, char kind, const int32_t *v, int n);
/* The same without the state-driven HUD hook (hud_overlay.c runs the records it replaces through this). */
void drawlist_record_plain(drawlist *d, char kind, const int32_t *v, int n);

/* The replay of a page, or NULL when it holds none at seg. */
const drawlist_page *drawlist_get(const drawlist *d, uint16_t seg);
drawlist_page *drawlist_page_of(drawlist *d, uint16_t seg);

/* A continuous fine-grid stroke with perpendicular width and square caps, clipped to
 * [cl, cr) x [ct, cb). Touched cells survive the flat-pixel guard. */
/* GPU step A (F117_GPU_HUD): while a sink is set on this thread, drawlist_stroke on the sink's page records the stroke (clipped, square pen) instead of
 * drawing it; the GPU draws it over the picture (gpu/hud_strokes.hlsl). Stroke layout matches the shader's. */
typedef struct { float ax, ay, bx, by, half; int32_t cl, ct, cr, cb; uint32_t col; int32_t x0, y0, bw, bh, pad0, pad1; } drawlist_gpu_stroke;
typedef struct { const drawlist_page *page, *page2; drawlist_gpu_stroke *s; int n, cap, dropped, n2; } drawlist_stroke_sink;   /* page2: the work page, when the HUD reaches the display by a page copy; n2 the strokes recorded there */
void drawlist_set_stroke_sink(drawlist_stroke_sink *sink);
/* The fine rectangle [x, x + w) x [y, y + h) in one colour, clipped to [cl, cr) x [ct, cb), recorded for the GPU when a sink on p is set: 1, else 0 (draw it yourself) */
int drawlist_sink_rect(const drawlist_page *p, int x, int y, int w, int h, int colour, int cl, int ct, int cr, int cb);
void drawlist_stroke(drawlist_page *p, double ax, double ay, double bx, double by,
                     double width, int colour, int cl, int ct, int cr, int cb);
/* Integer fine-pixel centres, using the same pen. */
void drawlist_fine_stroke(drawlist_page *p, int ax, int ay, int bx, int by, int width, int colour);

#endif
