/* drawlist.c - see drawlist.h. Each rule cites the original routine it
 * replays; tools/drawlist_frame.py and tools/drawlist_spans.py say more. */
#include "drawlist.h"
#include "diagtag.h"
#include "hud_overlay.h"

#include "tls.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s16(int32_t v) { return (int16_t)(uint16_t)v; }

/* Diagnostic origin planes (diagtag.h). g_diag is set once, before any page is seeded; the
 * two tags are per thread, since a worker draws in-between pictures beside the replay. */
static int g_diag;
static F117_TLS uint8_t cur_tag, cur_stroke;
void drawlist_diag_enable(int on) { g_diag = on; }
void drawlist_diag_stroke_tag(uint8_t tag) { cur_stroke = tag; }

/* Python's floor division and remainder, as the line rule uses them */
static int32_t fdiv(int32_t a, int32_t b) { int32_t q = a / b; return (a % b && (a < 0) != (b < 0)) ? q - 1 : q; }
static int32_t fmod_(int32_t a, int32_t b) { int32_t r = a % b; return (r && (r < 0) != (b < 0)) ? r + b : r; }

void drawlist_init(drawlist *d)
{
    memset(d, 0, sizeof *d);
    d->colour = d->fill_colour = -1;
}

void drawlist_set_scale(drawlist *d, int n)
{
    d->n = n;
}

void drawlist_set_line_width(drawlist *d, int width)
{
    d->line_width = width >= 0 && width <= 20 ? width : 0;
}

static void overlay_free(drawlist_overlay *o)
{
    free(o->b); free(o->hi); free(o->strokes); free(o->tag);
    memset(o, 0, sizeof *o);
}

void drawlist_free(drawlist *d)
{
    for (int k = 0; k < DRAWLIST_PAGES; k++) { free(d->page[k].hi);free(d->page[k].tag); }
    for (int k = 0; k < DRAWLIST_OVERLAYS; k++) overlay_free(&d->overlay[k]);
    const int n = d->n, line_width = d->line_width;
    hud_font fonts[HUD_FONTS];
    memcpy(fonts, d->hud.font, sizeof fonts);
    drawlist_init(d);
    memcpy(d->hud.font, fonts, sizeof fonts);
    d->n = n;
    d->line_width = line_width;
}

void drawlist_reset(drawlist *d)
{
    const int logged = d->prefer_logged;
    drawlist_free(d);
    d->prefer_logged = logged;
}

/* A reset for a skipped or inexact frame: the pages go, the kept fine rectangles stay. A rectangle only comes back when the coarse
 * bytes of the blit match what was kept, so a stale one is refused, but dropping it left the MFD map coarse until the game next
 * redrew it (a skipped frame under load is enough). */
void drawlist_reset_keep_overlays(drawlist *d)
{
    drawlist_overlay keep[DRAWLIST_OVERLAYS];
    const int n = d->noverlay, next = d->overlay_next;
    memcpy(keep, d->overlay, sizeof keep);
    memset(d->overlay, 0, sizeof d->overlay);          /* so the reset frees none of them */
    drawlist_reset(d);
    memcpy(d->overlay, keep, sizeof keep);
    d->noverlay = n; d->overlay_next = next;
}

/* drawlist_copy_deferred: what the copy on this thread still owes. Half of the 21 MB copied for every picture at scale 9 was painted over unread (the sky, and the view
 * on the display page), and at each of the game's steps it came from memory, not cache (15 December 2026). */
static F117_TLS struct {
    const drawlist *d;                                /* the copy, NULL when nothing is owed */
    const uint8_t *hi[DRAWLIST_PAGES], *tag[DRAWLIST_PAGES];
    int on[DRAWLIST_PAGES], rows[DRAWLIST_PAGES];
    int32_t *cov[DRAWLIST_PAGES];                     /* per fine row, the one stretch [a, b) already right: fetched or painted */
} g_defer;
static F117_TLS int g_defer_next;                     /* the copy being made is a deferred one */
static void copy_ex(drawlist *dst, const drawlist *src, const int *y0, const int *y1);
void drawlist_copy(drawlist *dst, const drawlist *src) { copy_ex(dst, src, NULL, NULL); }
void drawlist_copy_deferred(drawlist *dst, const drawlist *src) { g_defer_next = 1; copy_ex(dst, src, NULL, NULL); g_defer_next = 0; }

/* With y0/y1, the fine planes are copied only for those coarse rows of each page (dst holds src's pages at the same scale: drawlist_copy_rows checks) */
static void copy_ex(drawlist *dst, const drawlist *src, const int *y0, const int *y1)
{
    drawlist_defer_end(dst);
    if (g_defer.d == src) for (int k = 0; k < src->npages; k++) drawlist_get(src, src->page[k].seg);   /* (not done today) */
    uint8_t *keep[DRAWLIST_PAGES],*tags[DRAWLIST_PAGES];
    int old_n[DRAWLIST_PAGES];
    for (int k = 0; k < DRAWLIST_PAGES; k++) {keep[k] = dst->page[k].hi;tags[k]=dst->page[k].tag;old_n[k]=dst->page[k].n;}
    drawlist_overlay old[DRAWLIST_OVERLAYS];
    memcpy(old, dst->overlay, sizeof old);
    memcpy(dst, src, sizeof *dst);
    for (int k = 0; k < DRAWLIST_OVERLAYS; k++) {
        const drawlist_overlay *s = &src->overlay[k];
        drawlist_overlay *o = &dst->overlay[k];
        o->b = old[k].b; o->hi = old[k].hi; o->strokes = old[k].strokes; o->tag = old[k].tag;
        if (!s->b) { overlay_free(o); continue; }
        const size_t cells = (size_t)s->w * s->h, fine = cells * (size_t)s->n * s->n;
        if (!o->b || old[k].w != s->w || old[k].h != s->h || old[k].n != s->n) {
            free(o->b); free(o->hi); free(o->strokes); free(o->tag);
            o->b = (uint8_t *)malloc(cells); o->strokes = (uint8_t *)malloc(cells); o->hi = (uint8_t *)malloc(fine);
            o->tag = NULL;
            if (!o->b || !o->strokes || !o->hi) { overlay_free(o); continue; }
        }
        if (s->tag) { if (!o->tag) o->tag = (uint8_t *)malloc(fine); if (o->tag) memcpy(o->tag, s->tag, fine); }
        else { free(o->tag); o->tag = NULL; }
        memcpy(o->b, s->b, cells); memcpy(o->strokes, s->strokes, cells); memcpy(o->hi, s->hi, fine);
    }
    if (g_defer_next) { g_defer.d = dst; memset(g_defer.on, 0, sizeof g_defer.on); }
    for (int k = 0; k < DRAWLIST_PAGES; k++) {
        const drawlist_page *s = &src->page[k];
        drawlist_page *p = &dst->page[k];
        if (!s->hi) { free(keep[k]);free(tags[k]);p->hi = NULL;p->tag=NULL;continue; }
        const size_t bytes = (size_t)320 * s->n * 200 * s->n;
        if (y0) {
            p->hi = keep[k]; p->tag = tags[k];
            const int a = y0[k] < 0 ? 0 : y0[k], b = y1[k] > 200 ? 200 : y1[k];
            if (b > a) {
                const size_t W = (size_t)320 * s->n, off = (size_t)a * s->n * W, len = (size_t)(b - a) * s->n * W;
                memcpy(p->hi + off, s->hi + off, len);
                if (s->tag) memcpy(p->tag + off, s->tag + off, len);
            }
            continue;
        }
        p->hi = (keep[k] && old_n[k] == s->n) ? keep[k] : (uint8_t *)realloc(keep[k], bytes);
        if (s->tag) p->tag = (tags[k] && old_n[k] == s->n) ? tags[k] : (uint8_t *)realloc(tags[k], bytes);
        else { free(tags[k]); p->tag = NULL; }
        if (g_defer_next && p->hi && !s->tag == !p->tag) {
            const int rows = 200 * s->n;
            if (g_defer.rows[k] < rows) {
                int32_t *c = (int32_t *)realloc(g_defer.cov[k], (size_t)rows * 2 * sizeof *c);
                if (c) { g_defer.cov[k] = c; g_defer.rows[k] = rows; }
            }
            if (g_defer.rows[k] >= rows) {
                memset(g_defer.cov[k], 0, (size_t)rows * 2 * sizeof *g_defer.cov[k]);
                g_defer.hi[k] = s->hi; g_defer.tag[k] = s->tag; g_defer.on[k] = 1;
                continue;
            }
        }
        memcpy(p->hi, s->hi, bytes);
        if (p->tag) memcpy(p->tag, s->tag, bytes);
    }
}

int drawlist_copy_rows(drawlist *dst, const drawlist *src, const int *y0, const int *y1)
{
    if (dst->npages != src->npages) return 0;
    for (int k = 0; k < DRAWLIST_PAGES; k++) {
        const drawlist_page *s = &src->page[k], *p = &dst->page[k];
        if (!s->hi != !p->hi || !s->tag != !p->tag || (s->hi && (s->n != p->n || s->seg != p->seg))) return 0;
    }
    copy_ex(dst, src, y0, y1);
    return 1;
}

static void fetch_rows(int k, drawlist_page *p, int y0, int y1)       /* coarse rows [y0, y1) */
{
    const int W = 320 * p->n, n = p->n;
    int32_t *c = g_defer.cov[k];
    for (int y = y0 * n; y < y1 * n;) {
        if (c[2 * y] >= c[2 * y + 1]) {                /* untouched rows: one stretch */
            int e = y;
            for (; e < y1 * n && c[2 * e] >= c[2 * e + 1]; e++) { c[2 * e] = 0; c[2 * e + 1] = W; }
            memcpy(p->hi + (size_t)y * W, g_defer.hi[k] + (size_t)y * W, (size_t)(e - y) * W);
            if (p->tag) memcpy(p->tag + (size_t)y * W, g_defer.tag[k] + (size_t)y * W, (size_t)(e - y) * W);
            y = e;
            continue;
        }
        const size_t at = (size_t)y * W, a = (size_t)c[2 * y], b = (size_t)c[2 * y + 1];
        if (a) { memcpy(p->hi + at, g_defer.hi[k] + at, a); if (p->tag) memcpy(p->tag + at, g_defer.tag[k] + at, a); }
        if (b < (size_t)W) { memcpy(p->hi + at + b, g_defer.hi[k] + at + b, W - b); if (p->tag) memcpy(p->tag + at + b, g_defer.tag[k] + at + b, W - b); }
        c[2 * y] = 0; c[2 * y + 1] = W;
        y++;
    }
}

static int deferred(const drawlist *d, const drawlist_page *p)        /* the page's slot while rows of it may be unfetched, else -1 */
{
    if (g_defer.d != d || !p) return -1;
    const int k = (int)(p - d->page);
    return g_defer.on[k] ? k : -1;
}
static void fetch_page(const drawlist *d, drawlist_page *p)
{
    const int k = deferred(d, p);
    if (k >= 0) { fetch_rows(k, p, 0, 200); g_defer.on[k] = 0; }
}
/* the rows a rectangle reads or writes; one that leaves the screen may wrap, so it takes the whole page */
static void fetch_rect(const drawlist *d, drawlist_page *p, int32_t x, int32_t y, int32_t w, int32_t h)
{
    const int k = deferred(d, p);
    if (k < 0) return;
    if (x < 0 || y < 0 || w < 0 || h < 0 || w > 320 || h > 200 || x > 320 - w || y > 200 - h) { fetch_page(d, p); return; }
    fetch_rows(k, p, y, y + h);
}

void drawlist_covered(drawlist *d, const drawlist_page *page, int fy, int l, int r)
{
    const int k = deferred(d, page);
    if (k < 0) return;
    drawlist_page *p = &d->page[k];
    int32_t *c = g_defer.cov[k] + 2 * fy;
    r++;
    if (c[0] >= c[1]) { c[0] = l; c[1] = r; return; }
    const size_t at = (size_t)fy * 320 * p->n;
    /* apart from what is covered: the gap is fetched, so that one stretch still says it all */
    if (l > c[1]) { const size_t q = at + c[1], m = (size_t)(l - c[1]); memcpy(p->hi + q, g_defer.hi[k] + q, m); if (p->tag) memcpy(p->tag + q, g_defer.tag[k] + q, m); }
    if (r < c[0]) { const size_t q = at + r, m = (size_t)(c[0] - r); memcpy(p->hi + q, g_defer.hi[k] + q, m); if (p->tag) memcpy(p->tag + q, g_defer.tag[k] + q, m); }
    if (l < c[0]) c[0] = l;
    if (r > c[1]) c[1] = r;
}

void drawlist_defer_end(drawlist *d) { if (g_defer.d == d) g_defer.d = NULL; }

static drawlist_page *page_unfetched(drawlist *d, uint16_t seg)
{
    for (int k = 0; k < d->npages; k++)
        if (d->page[k].seg == seg) return &d->page[k];
    return NULL;
}
drawlist_page *drawlist_page_unfetched(drawlist *d, uint16_t seg) { return page_unfetched(d, seg); }

static drawlist_page *page_of(drawlist *d, uint16_t seg)
{
    drawlist_page *p = page_unfetched(d, seg);
    if (g_defer.d == d) fetch_page(d, p);
    return p;
}

const drawlist_page *drawlist_get(const drawlist *d, uint16_t seg)
{
    return page_of((drawlist *)d, seg);
}

drawlist_page *drawlist_page_of(drawlist *d, uint16_t seg)
{
    return page_of(d, seg);
}

/* A byte of the first 320x200 also written to the fine picture, as an N x N
 * block (HiPage._mirror). */
static void mirror(drawlist_page *p, uint32_t a, uint8_t v)
{
    if (!p->hi || p->suppress || a >= 64000) return;
    p->strokes[a >> 3] &= (uint8_t)~(1u << (a & 7));
    p->hud_strokes[a >> 3] &= (uint8_t)~(1u << (a & 7));
    const int n = p->n;
    const size_t W = (size_t)320 * n;
    uint8_t *q = p->hi + (size_t)(a / 320) * n * W + (size_t)(a % 320) * n;
    for (int j = 0; j < n; j++, q += W) memset(q, v, (size_t)n);
    if (p->tag) {
        uint8_t *t = p->tag + (size_t)(a / 320) * n * W + (size_t)(a % 320) * n;
        for (int j = 0; j < n; j++, t += W) memset(t, cur_tag, (size_t)n);
    }
}

static void wr(drawlist_page *p, uint32_t a, uint8_t v)
{
    p->b[a] = v;
    mirror(p, a, v);
}

/* Bits [a, a + len) of a page's stroke flags cleared. */
static void clear_bits(uint8_t *f, uint32_t a, uint32_t len)
{
    for (; len && (a & 7); a++, len--) f[a >> 3] &= (uint8_t)~(1u << (a & 7));
    if (len >= 8) { memset(f + (a >> 3), 0, len >> 3); a += len & ~7u; len &= 7; }
    for (; len; a++, len--) f[a >> 3] &= (uint8_t)~(1u << (a & 7));
}

/* Bits [sa, sa + len) of one page's stroke flags to [da, da + len) of another's (never the same page: whole bytes are read ahead). */
static void copy_bits(uint8_t *d, uint32_t da, const uint8_t *s, uint32_t sa, uint32_t len)
{
#define BIT1 (d[da >> 3] = (uint8_t)((d[da >> 3] & ~(1u << (da & 7))) | (((s[sa >> 3] >> (sa & 7)) & 1u) << (da & 7))))
    for (; len && (da & 7); sa++, da++, len--) BIT1;
    const unsigned sh = sa & 7;
    for (; len >= 8; sa += 8, da += 8, len -= 8)
        d[da >> 3] = (uint8_t)(sh ? (s[sa >> 3] >> sh) | (s[(sa >> 3) + 1] << (8 - sh)) : s[sa >> 3]);
    for (; len; sa++, da++, len--) BIT1;
#undef BIT1
}

/* wr() of len bytes from a on (a + len at most 65,536), a row of the screen at a time: the same coarse bytes, stroke flags, fine pixels and tags as byte by byte.
 * v NULL: one colour. (15 December 2026: at scale 9 a sky of 40,000 cells was 720,000 nine-byte memsets, 1.6 ms of every picture.) */
static void wr_run(drawlist_page *p, uint32_t a, const uint8_t *v, int colour, uint32_t len)
{
    if (v) memmove(p->b + a, v, len); else memset(p->b + a, colour, len);
    if (!p->hi || p->suppress) return;
    const int n = p->n;
    const size_t W = (size_t)320 * n;
    while (len && a < 64000) {
        const uint32_t x = a % 320, k = len < 320 - x ? len : 320 - x;
        clear_bits(p->strokes, a, k);
        clear_bits(p->hud_strokes, a, k);
        const size_t at = (size_t)(a / 320) * n * W + (size_t)x * n, bytes = (size_t)k * n;
        uint8_t *q = p->hi + at;
        if (v) {
            for (uint32_t i = 0; i < k; i++) memset(q + (size_t)i * n, v[i], (size_t)n);
            for (int j = 1; j < n; j++) memcpy(q + j * W, q, bytes);
            v += k;
        } else for (int j = 0; j < n; j++) memset(q + j * W, colour, bytes);
        if (p->tag) for (int j = 0; j < n; j++) memset(p->tag + at + j * W, cur_tag, bytes);
        a += k; len -= k;
    }
}

/* A copy from another held page: the fine rows come across with the coarse
 * ones (HiPage.copy_hi_rect). */
static void copy_hi_rect(drawlist_page *p, const drawlist_page *src, int32_t sx, int32_t sy, int32_t dx, int32_t dy,
                         int32_t w, int32_t h)
{
    if (!p->hi || !src->hi || p->n != src->n) return;
    const int n = p->n;
    const size_t W = (size_t)320 * n;
    for (int32_t y = 0; y < h; y++) {
        if (sy + y < 0 || sy + y >= 200 || dy + y < 0 || dy + y >= 200) continue;
        const int32_t x0 = sx > 0 ? sx : 0, x1 = sx + w < 320 ? sx + w : 320;
        if (x1 <= x0 || dx + x0 - sx < 0 || dx + x1 - sx > 320) continue;
        for (int j = 0; j < n; j++) {
            const size_t s_at = ((size_t)(sy + y) * n + j) * W + (size_t)x0 * n;
            const size_t d_at = ((size_t)(dy + y) * n + j) * W + (size_t)(dx + x0 - sx) * n;
            memmove(p->hi + d_at, src->hi + s_at, (size_t)(x1 - x0) * n);
            if (p->tag && src->tag) memmove(p->tag + d_at, src->tag + s_at, (size_t)(x1 - x0) * n);
        }
        if (src != p) {
            const uint32_t sa = (uint32_t)((sy + y) * 320 + x0), da = (uint32_t)((dy + y) * 320 + dx + x0 - sx);
            copy_bits(p->strokes, da, src->strokes, sa, (uint32_t)(x1 - x0));
            copy_bits(p->hud_strokes, da, src->hud_strokes, sa, (uint32_t)(x1 - x0));
        } else
        for (int32_t x = x0; x < x1; x++) {
            const unsigned sa = (unsigned)((sy + y) * 320 + x), da = (unsigned)((dy + y) * 320 + dx + x - sx);
            const int stroke = (src->strokes[sa >> 3] >> (sa & 7)) & 1;
            const int hud = (src->hud_strokes[sa >> 3] >> (sa & 7)) & 1;
            p->strokes[da >> 3] = (uint8_t)((p->strokes[da >> 3] & ~(1u << (da & 7))) | (stroke << (da & 7)));
            p->hud_strokes[da >> 3] = (uint8_t)((p->hud_strokes[da >> 3] & ~(1u << (da & 7))) | (hud << (da & 7)));
        }
    }
}

/* A blit to a page the replay does not hold: keep the fine rows of the held page it came from. */
static void overlay_store(drawlist *d, uint16_t seg, int32_t dx, int32_t dy, int32_t w, int32_t h,
                          const drawlist_page *src, int32_t sx, int32_t sy)
{
    if (!src->hi || src->n <= 1 || w <= 0 || w > 320 || h <= 0 || h > 200 ||
        sx < 0 || sy < 0 || sx > 320 - w || sy > 200 - h ||
        dx < 0 || dy < 0 || dx > 320 - w || dy > 200 - h) return;
    int k;
    for (k = 0; k < d->noverlay; k++) {
        const drawlist_overlay *o = &d->overlay[k];
        if (o->seg == seg && o->x == dx && o->y == dy && o->w == w && o->h == h) break;
    }
    if (k == d->noverlay) {
        if (d->noverlay < DRAWLIST_OVERLAYS) d->noverlay++;
        else {                                         /* full: the smallest rectangle goes, so small sprites that move about (4 x 7 at
                                                        * changing places) cannot push out the 77 x 60 map, which then came back coarse */
            k = 0;
            for (int j = 1; j < DRAWLIST_OVERLAYS; j++)
                if (d->overlay[j].w * d->overlay[j].h < d->overlay[k].w * d->overlay[k].h) k = j;
        }
    }
    drawlist_overlay *o = &d->overlay[k];
    const int n = src->n;
    const size_t cells = (size_t)w * h, fine = cells * (size_t)n * n;
    if (!o->b || o->w != w || o->h != h || o->n != n) {
        overlay_free(o);
        o->b = (uint8_t *)malloc(cells); o->strokes = (uint8_t *)malloc(cells); o->hi = (uint8_t *)malloc(fine);
        if (!o->b || !o->strokes || !o->hi) { overlay_free(o); return; }
    }
    o->seg = seg; o->x = dx; o->y = dy; o->w = w; o->h = h; o->n = n;
    if (src->tag) { if (!o->tag) o->tag = (uint8_t *)malloc(fine); }
    else { free(o->tag); o->tag = NULL; }
    const size_t W = (size_t)320 * n;
    for (int32_t y = 0; y < h; y++) {
        for (int32_t x = 0; x < w; x++) {
            const unsigned a = (unsigned)((sy + y) * 320 + sx + x);
            o->b[(size_t)y * w + x] = src->b[a];
            o->strokes[(size_t)y * w + x] = (uint8_t)(((src->strokes[a >> 3] >> (a & 7)) & 1) |
                (((src->hud_strokes[a >> 3] >> (a & 7)) & 1) << 1));
        }
        for (int j = 0; j < n; j++) {
            memcpy(o->hi + ((size_t)y * n + j) * (size_t)w * n, src->hi + ((size_t)(sy + y) * n + j) * W + (size_t)sx * n,
                   (size_t)w * n);
            if (o->tag) memcpy(o->tag + ((size_t)y * n + j) * (size_t)w * n, src->tag + ((size_t)(sy + y) * n + j) * W + (size_t)sx * n,
                               (size_t)w * n);
        }
    }

}

/* The blit back: the log carries the source as coarse bytes. Where those are exactly the bytes kept
 * for that rectangle, its fine rows come with them. */
static void overlay_apply(const drawlist *d, uint16_t seg, int32_t sx, int32_t sy, int32_t w, int32_t h,
                          const uint8_t *logged, drawlist_page *p, int32_t dx, int32_t dy)
{
    if (!p->hi || p->n <= 1 || w <= 0 || w > 320 || h <= 0 || h > 200 ||
        dx < 0 || dy < 0 || dx > 320 - w || dy > 200 - h) return;
    for (int k = 0; k < d->noverlay; k++) {
        const drawlist_overlay *o = &d->overlay[k];
        if (!o->b || o->seg != seg || o->x != sx || o->y != sy || o->w != w || o->h != h || o->n != p->n) continue;
        if (memcmp(o->b, logged, (size_t)w * h)) return;      /* the coarse bytes changed since: the picture shows them as they are */
        const int n = p->n;
        const size_t W = (size_t)320 * n;
        for (int32_t y = 0; y < h; y++) {
            for (int j = 0; j < n; j++) {
                memcpy(p->hi + ((size_t)(dy + y) * n + j) * W + (size_t)dx * n, o->hi + ((size_t)y * n + j) * (size_t)w * n,
                       (size_t)w * n);
                if (p->tag) {
                    if (o->tag) memcpy(p->tag + ((size_t)(dy + y) * n + j) * W + (size_t)dx * n, o->tag + ((size_t)y * n + j) * (size_t)w * n,
                                       (size_t)w * n);
                    else memset(p->tag + ((size_t)(dy + y) * n + j) * W + (size_t)dx * n, DT_BLIT_UNHELD, (size_t)w * n);
                }
            }
            for (int32_t x = 0; x < w; x++) {
                const unsigned da = (unsigned)((dy + y) * 320 + dx + x);
                p->strokes[da >> 3] = (uint8_t)((p->strokes[da >> 3] & ~(1u << (da & 7))) | ((o->strokes[(size_t)y * w + x] & 1) << (da & 7)));
                p->hud_strokes[da >> 3] = (uint8_t)((p->hud_strokes[da >> 3] & ~(1u << (da & 7))) | ((o->strokes[(size_t)y * w + x] >> 1) << (da & 7)));
            }
        }
        return;
    }
}

void drawlist_seed(drawlist *d, char kind, uint16_t seg, uint16_t origin, const uint8_t *bytes, unsigned size)
{
    drawlist_page *p = page_of(d, seg);
    if (!p) {
        if (d->npages == DRAWLIST_PAGES) return;
        p = &d->page[d->npages++];
        p->seg = seg;
    }
    if (size > sizeof p->b) size = sizeof p->b;
    p->size = size;
    memcpy(p->b, bytes, size);
    p->suppress = 0;
    memset(p->strokes, 0, sizeof p->strokes);
    memset(p->hud_strokes, 0, sizeof p->hud_strokes);
    if (d->n > 0) {                                   /* the fine picture starts as the scaled copy */
        const int n = d->n;
        const size_t W = (size_t)320 * n;
        if (!p->hi || p->n != n) { free(p->hi); p->hi = (uint8_t *)malloc(W * 200 * n); }
        if (g_diag) {
            if (!p->tag || p->n != n) { free(p->tag); p->tag = (uint8_t *)malloc(W * 200 * n); }
            if (p->tag) memset(p->tag, DT_SEED, W * 200 * n);
        }
        p->n = n;
        for (int y = 0; y < 200; y++) {
            uint8_t *row = p->hi + (size_t)y * n * W;
            for (int x = 0; x < 320; x++)
                memset(row + (size_t)x * n, (unsigned)(y * 320 + x) < size ? bytes[y * 320 + x] : 0, (size_t)n);
            for (int j = 1; j < n; j++) memcpy(row + j * W, row, W);
        }
    }
    if (kind == 'Z') drawlist_phase(d, seg, origin);
}

void drawlist_phase(drawlist *d, uint16_t seg, uint16_t origin)
{
    d->have_seg = 1;
    d->seg = seg;
    d->origin = origin;
    memset(d->copied, 0, sizeof d->copied);
    d->ncopied = 0;
}

static void put(drawlist_page *p, uint32_t a, int v)
{
    a &= 0xFFFF;
    if (a < p->size) wr(p, a, (uint8_t)v);
}

static void mark_copied(drawlist *d, uint16_t seg, uint32_t a)
{
    if (seg != d->seg) return;
    a &= 0xFFFF;
    if (!(d->copied[a >> 3] & (1u << (a & 7)))) { d->copied[a >> 3] |= (uint8_t)(1u << (a & 7)); d->ncopied++; }
}

/* VGAME 1377:0B09 selects a solid/logic fill, a checkerboard stipple, or
 * two alternating colours. Pattern parity uses the clipped column and the
 * span's logical row, independent of the page origin and word alignment. */
static void paint(int colour, int y, int x, uint8_t *row, int n)
{
    const uint8_t lo = (uint8_t)colour, hi = (uint8_t)(colour >> 8);
    if (hi == 0xFF) { for (int i = 0; i < n; i++) row[i] = lo; return; }
    if (hi == 0xFE) { for (int i = 0; i < n; i++) row[i] &= lo; return; }
    if (hi == 0xFD) { for (int i = 0; i < n; i++) row[i] |= lo; return; }
    if (hi == 0xFB) return;
    for (int i = 0; i < n; i++) {
        const int odd = (x + i + y) & 1;
        if (hi == 0xFC) { if (odd) row[i] = lo; }
        else row[i] = odd ? hi : lo;
    }
}

/* An outline polygon's edge (VGAME 1377:046F): the major axis is x unless
 * |dy| > |dx| (unsigned); the endpoints in order along it (signed), the minor
 * step's sign from the other coordinate, the count the major length + 1, the
 * error from -(count >> 1), adding the minor length a pixel and on reaching
 * zero taking a minor step and subtracting the major length. */
static void outline_edge(drawlist_page *p, int x0, int y0, int x1, int y1, int32_t row0, int col)
{
    const int32_t ady = abs(s16(y1 - y0)) & 0xFFFF, adx = abs(s16(x1 - x0)) & 0xFFFF;
    if (ady <= adx) {
        if (x1 < x0) { int t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; }
        const int step = y1 < y0 ? -1 : 1;
        const int32_t n = (x1 - x0 + 1) & 0xFFFF;
        int32_t err = -(n >> 1), x = x0, y = y0;
        for (int32_t k = 0; k < n; k++) {
            put(p, (uint32_t)(row0 + 320 * y + x), col);
            x++;
            err += ady;
            if (err >= 0) { y += step; err -= adx; }
        }
    } else {
        if (y1 < y0) { int t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; }
        const int step = x1 < x0 ? -1 : 1;
        const int32_t n = (y1 - y0 + 1) & 0xFFFF;
        int32_t err = -(n >> 1), x = x0, y = y0;
        for (int32_t k = 0; k < n; k++) {
            put(p, (uint32_t)(row0 + 320 * y + x), col);
            y++;
            err += adx;
            if (err >= 0) { x += step; err -= ady; }
        }
    }
}

/* Graphics entry 31, the library's line: an unsigned sort on x, the
 * single-pixel case decided by "were the two x's equal", a half-step error
 * term, and the major-axis step through a linear 320-byte-row address. Pixels
 * off the 320x200 screen are not drawn. */
static void lib_line(drawlist_page *p, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t org, int col)
{
    int32_t ax = x0, bx = y0, cx = x1, dx = y1;
    const int xeq = (ax & 0xFFFF) == (cx & 0xFFFF);
    if ((ax & 0xFFFF) > (cx & 0xFFFF)) { int32_t t = ax; ax = cx; cx = t; t = bx; bx = dx; dx = t; }
    int32_t si = 1, bp = 320;
    if (xeq && bx == dx) {                            /* one pixel, (ax, bx) itself */
        if (ax >= 0 && ax < 320 && bx >= 0 && bx < 200) put(p, (uint32_t)(320 * bx + org + ax), col);
        return;
    }
    cx = s16(cx - ax); dx = s16(dx - bx);
    if (dx < 0) { bp = -bp; dx = -dx; }
    if ((cx & 0xFFFF) < (dx & 0xFFFF)) { int32_t t = si; si = bp; bp = t; t = dx; dx = cx; cx = t; }
    const int32_t major = cx, minor = dx;
    int32_t di = bx * 320 + ax;
    int32_t err = s16(-(((major + 1) & 0xFFFF) >> 1));
    si -= 1;
    int32_t n = major;
    for (;;) {
        const int32_t x = fmod_(di, 320), y = fdiv(di, 320);
        if (x >= 0 && x < 320 && y >= 0 && y < 200) put(p, (uint32_t)(320 * y + org + x), col);
        di += 1;
        n -= 1;
        if (n < 0) break;
        di += si;
        err = s16(err + minor);
        if (err < 0) continue;
        err = s16(err - major);
        di += bp;
    }
}

/* One pen for captured lines, projected outlines and the state-driven HUD.
 * The width is perpendicular to the segment; square caps join shared ends.
 * Clip before converting coordinates to integers, including off-screen geometry. */
static F117_TLS drawlist_stroke_sink *g_sink;
void drawlist_set_stroke_sink(drawlist_stroke_sink *sink) { g_sink = sink; }

int drawlist_sink_rect(const drawlist_page *p, int x, int y, int w, int h, int colour, int cl, int ct, int cr, int cb)
{
    if (!g_sink || (g_sink->page != p && g_sink->page2 != p)) return 0;
    int x0 = x > cl ? x : cl, y0 = y > ct ? y : ct, x1 = x + w < cr ? x + w : cr, y1 = y + h < cb ? y + h : cb;
    if (x1 <= x0 || y1 <= y0) return 1;
    if (g_sink->n == g_sink->cap) {
        const int nc = g_sink->cap ? 2 * g_sink->cap : 256;
        drawlist_gpu_stroke *ns = (drawlist_gpu_stroke *)realloc(g_sink->s, (size_t)nc * sizeof *ns);
        if (!ns) return 0;
        g_sink->s = ns; g_sink->cap = nc;
    }
    /* a horizontal square-pen stroke covers exactly [ax - half, bx + half) x [ay - half, ay + half) by pixel centres */
    const float half = (float)(y1 - y0) / 2;
    drawlist_gpu_stroke *s = &g_sink->s[g_sink->n++];
    s->ax = (float)x0 + half; s->bx = (float)x1 - half; s->ay = s->by = (float)y0 + half; s->half = half;
    s->cl = x0; s->ct = y0; s->cr = x1; s->cb = y1; s->col = (uint32_t)colour & 255u;
    s->x0 = x0; s->y0 = y0; s->bw = x1 - x0; s->bh = y1 - y0; s->pad0 = s->pad1 = 0;
    return 1;
}

void drawlist_stroke(drawlist_page *p, double ax, double ay, double bx, double by,
                     double width, int col, int cl, int ct, int cr, int cb)
{
    if (!p->hi || width <= 0 || !isfinite(ax) || !isfinite(ay) || !isfinite(bx) || !isfinite(by)) return;
    const int n = p->n, W = 320 * n, H = 200 * n;
    if (cl < 0) cl = 0; if (ct < 0) ct = 0;
    if (cr > W) cr = W; if (cb > H) cb = H;
    if (cl >= cr || ct >= cb) return;
    if (ax > bx || (ax == bx && ay > by)) {
        double t = ax; ax = bx; bx = t; t = ay; ay = by; by = t;
    }
    const double dx = bx - ax, dy = by - ay, len = hypot(dx, dy), half = width / 2;
    const double ux = len > 1e-9 ? dx / len : 1, uy = len > 1e-9 ? dy / len : 0;
    const double ey = fabs(uy) * (len + width) / 2 + fabs(ux) * half;
    const double my = (ay + by) / 2;
    double top = floor(my - ey), bottom = ceil(my + ey);
    /* Owner-approved R37: sweep an upright square along the segment.
     * At each scanline intersect the segment with the square's vertical
     * extent, then expand that interval horizontally by half the width. */
    const char *square_env = getenv("F117_SQUARE_PEN");
    const int square_pen = !square_env || atoi(square_env) != 0;
    if (square_pen) {
        top = floor(fmin(ay, by) - half);
        bottom = ceil(fmax(ay, by) + half);
    }
    if (top < ct) top = ct; if (bottom > cb) bottom = cb;
    if (top >= bottom) return;
    if (g_sink && (g_sink->page == p || g_sink->page2 == p) && square_pen) {
        if (g_sink->page2 == p) g_sink->n2++;     /* GPU step A: recorded, drawn by the GPU */
        if (g_sink->n == g_sink->cap) {
            const int nc = g_sink->cap ? 2 * g_sink->cap : 256;
            drawlist_gpu_stroke *ns = (drawlist_gpu_stroke *)realloc(g_sink->s, (size_t)nc * sizeof *ns);
            if (!ns) { g_sink->dropped++; return; }
            g_sink->s = ns; g_sink->cap = nc;
        }
        const double l = fmax((double)cl, floor(ax - half)), rr = fmin((double)cr, ceil(bx + half) + 1);
        drawlist_gpu_stroke *s = &g_sink->s[g_sink->n++];
        s->ax = (float)ax; s->ay = (float)ay; s->bx = (float)bx; s->by = (float)by; s->half = (float)half;
        s->cl = cl; s->ct = ct; s->cr = cr; s->cb = cb; s->col = (uint32_t)col & 255u;
        s->x0 = (int32_t)l; s->y0 = (int32_t)top; s->bw = rr > l ? (int32_t)(rr - l) : 0; s->bh = (int32_t)(bottom - top); s->pad0 = s->pad1 = 0;
        return;
    }
    for (int y = (int)top; y < (int)bottom; y++) {
        const double yc = y + 0.5;
        double lo = cl, hi = cr;
        if (square_pen) {
            double ta = 0.0, tb = 1.0;
            if (fabs(dy) < 1e-12) {
                if (yc < ay - half || yc >= ay + half) continue;
            } else {
                ta = (yc - half - ay) / dy;
                tb = (yc + half - ay) / dy;
                if (ta > tb) { double tmp = ta; ta = tb; tb = tmp; }
                if (ta < 0.0) ta = 0.0;
                if (tb > 1.0) tb = 1.0;
                if (ta > tb) continue;
            }
            lo = fmax(lo, ax + dx * ta - half);
            hi = fmin(hi, ax + dx * tb + half);
        }
        for (int k = 0; !square_pen && k < 2; k++) {
            const double slope = k ? -uy : ux;
            const double base = k ? (yc - ay) * ux + ax * uy : (yc - ay) * uy - ax * ux;
            const double low = -half, high = k ? half : len + half;
            if (fabs(slope) < 1e-12) { if (base < low || base >= high) hi = lo; continue; }
            double a = (low - base) / slope, b = (high - base) / slope;
            if (a > b) { double t = a; a = b; b = t; }
            if (a > lo) lo = a; if (b < hi) hi = b;
        }
        if (lo >= hi) continue;
        int left = (int)ceil(lo - 0.5), right = (int)ceil(hi - 0.5);
        for (int x = left; x < right; x++) {
            p->hi[(size_t)y * W + x] = (uint8_t)col;
            if (p->tag) p->tag[(size_t)y * W + x] = cur_stroke;
            const unsigned a = (unsigned)((y / n) * 320 + x / n);
            p->strokes[a >> 3] |= (uint8_t)(1u << (a & 7));
            p->hud_strokes[a >> 3] |= (uint8_t)(1u << (a & 7));
        }
    }
}

void drawlist_fine_stroke(drawlist_page *p, int ax, int ay, int bx, int by, int width, int col)
{
    drawlist_stroke(p, ax + 0.5, ay + 0.5, bx + 0.5, by + 0.5, width, col, 0, 0, 320*p->n, 200*p->n);
}

static void fine_line(drawlist_page *p, int x0, int y0, int x1, int y1, int width, int col)
{
    /* The stroke runs between the centres of its end cells, so an axis-aligned line of the
     * default width covers exactly the original's cells; perpendicular width with square end caps
     * means strokes that share an end meet without a notch. */
    const int n = p->n, centre = n / 2;
    if (width <= n) {
        /* The original line is confined to its endpoint cells. Rotating a
         * square cap can otherwise reach into the next cell, outside a
         * clipped map window, where the next map restore never erases it.
         * An explicitly wider pen still keeps its requested extra coverage. */
        const int left = (x0 < x1 ? x0 : x1) * n;
        const int right = ((x0 > x1 ? x0 : x1) + 1) * n;
        const int top = (y0 < y1 ? y0 : y1) * n;
        const int bottom = ((y0 > y1 ? y0 : y1) + 1) * n;
        drawlist_stroke(p, x0 * n + centre + 0.5, y0 * n + centre + 0.5,
                        x1 * n + centre + 0.5, y1 * n + centre + 0.5,
                        width, col, left, top, right, bottom);
    } else {
        drawlist_fine_stroke(p, x0 * n + centre, y0 * n + centre, x1 * n + centre, y1 * n + centre, width, col);
    }
}

/* Keep the exact coarse rule, replacing only its fine-grid mirror. Unusual
 * wrapped/off-screen addresses retain the original scaled rule. */
/* Remastered's copy draws the precise weapon box (rerun_set_collector): only then may the game's own be left out of the fine picture. */
static int g_box_overlay;
void drawlist_box_overlay(int on) { g_box_overlay = on; }
static void hud_line(drawlist_page *p, int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                     int32_t origin, int col, int width)
{
    const int ox = origin % 320, oy = origin / 320;
    const int fine = p->hi && p->n > 1 && !p->suppress && origin >= 0 && origin < 64000 &&
        x0 + ox >= 0 && x0 + ox < 320 && x1 + ox >= 0 && x1 + ox < 320 &&
        y0 + oy >= 0 && y0 + oy < 200 && y1 + oy >= 0 && y1 + oy < 200;
    /* F117_WIDE_BOX_PRECISE=1: the game's weapon-in-flight box (B171 through 881F: four HUD lines in pen 11h for an enemy weapon, 0Ah for the player's, half-width 6 and
     * half-height 5, 3 and 3 on the small HUD; measured at the hit 27 Nov) stays in the coarse page, which the presentation checks against the game's own screen, but gets
     * no fine stroke: the render copy draws the precise box in its place (rerun.c). In pen 0Ah, the green HUD's pen too, only the exact box lengths are taken. */
    static int precise = -1; if (precise < 0) { const char *e = getenv("F117_WIDE_BOX_PRECISE"); precise = !(e && atoi(e) == 0); }
    const int bdx = abs(x1 - x0), bdy = abs(y1 - y0);
    const int box = precise && g_box_overlay && ((col == 0x11 && ((bdy == 0 && bdx <= 12) || (bdx == 0 && bdy <= 10))) ||
                                (col == 0x0A && ((bdy == 0 && (bdx == 12 || bdx == 6)) || (bdx == 0 && (bdy == 10 || bdy == 6)))));
    const int suppressed = p->suppress;
    if (fine || box) p->suppress = 1;
    lib_line(p, x0, y0, x1, y1, origin, col);
    p->suppress = suppressed;
    if (fine && !box) fine_line(p, x0 + ox, y0 + oy, x1 + ox, y1 + oy, width ? width : p->n, col);
}

/* An outline edge (VGAME's own line routine) is the same kind of stroke as a HUD line: the exact
 * coarse rule runs as before and only its fine mirror is replaced, by the fine stroke. Edges that
 * leave the screen keep the scaled copy. */
static void outline_line(drawlist_page *p, int x0, int y0, int x1, int y1, int32_t row0, int col, int width)
{
    const int ox = row0 % 320, oy = row0 / 320;
    const int fine = p->hi && p->n > 1 && !p->suppress && row0 >= 0 && row0 < 64000 &&
        x0 + ox >= 0 && x0 + ox < 320 && x1 + ox >= 0 && x1 + ox < 320 &&
        y0 + oy >= 0 && y0 + oy < 200 && y1 + oy >= 0 && y1 + oy < 200;
    const int suppressed = p->suppress;
    if (fine) p->suppress = 1;
    outline_edge(p, x0, y0, x1, y1, row0, col);
    p->suppress = suppressed;
    if (fine) fine_line(p, x0 + ox, y0 + oy, x1 + ox, y1 + oy, width ? width : p->n, col);
}

/* Boolean span operations and recolouring work on the fine pixels already
 * present, rather than replacing a refined stroke with its coarse block. */
static void fine_colour(drawlist_page *p, uint32_t a, int mode, int colour, int from)
{
    if (!p->hi || p->n <= 1 || p->suppress || a >= 64000) return;
    const int n = p->n;
    const size_t w = (size_t)320 * n;
    uint8_t *row = p->hi + (size_t)(a / 320) * n * w + (size_t)(a % 320) * n;
    for (int y = 0; y < n; y++, row += w)
        for (int x = 0; x < n; x++) {
            const uint8_t b = row[x];
            if (mode == 1) row[x] = (uint8_t)(b | colour);
            else if (mode == 2) row[x] = (uint8_t)(b & colour);
            else if (mode == 3) row[x] = (uint8_t)(((b & 0x0E) >> 1) | 0x98);
            else if (b == (uint8_t)from) row[x] = (uint8_t)colour;
            if (mode >= 1 && mode <= 3 && p->tag) p->tag[(size_t)(row - p->hi) + x] = DT_SPAN_SHADE;
        }
}

/* Graphics entries 1-6, the library's text (driver 0x3E8 sets up, 0x31D cuts
 * the string at the width clip for entry 3, 0x2B9 skips what lies left of the
 * clip for 2, 0x37F clips the rows for entry 1, 0x61A paints). Returns whether
 * the painter ran (it leaves the library colour at the foreground). */
typedef struct {
    int first, last, shift, fixed, height, spacing, extra;
    const int32_t *widths, *glyphs;
    int nglyphs;
} font_t;

static int font_width(const font_t *f, int fixed_w, int c)
{
    return fixed_w ? fixed_w : (f->widths[c - f->first] + f->spacing) & 0xFF;
}

static int glyph(const font_t *f, int32_t at)
{
    return at >= 0 && at < f->nglyphs ? f->glyphs[at] & 0xFF : 0;
}

static int text(drawlist_page *p, int entry, const int32_t *blk, const int32_t *chars, int nchars, const font_t *f)
{
    const int mode = blk[1] & 0xFF, bg = blk[3] & 0xFF;
    int fg = blk[2] & 0xFF;
    int32_t x = blk[4], y = blk[5];
    if (nchars <= 0 || nchars > 256) return 0;
    int s[260];
    for (int i = 0; i < nchars; i++) s[i] = chars[i];
    s[nchars] = s[nchars + 1] = 0;
    int si = 0;                                       /* where the string starts (the left clip moves it) */
    int rows = f->height + ((blk[1] & 1) ? f->extra : 0);
    const int fixed_w = f->fixed ? (f->fixed + f->spacing) & 0xFF : 0;
    const int sh = (f->shift - 1) & 0xFF;
    const int32_t stride = (int32_t)(f->last - f->first + 1) << sh;
    int32_t base = 0;
    int cut = 0, skip = 0;                            /* [1808] the last character's overshoot, [1807] a left skip */
#define VALID(c) (!((c) & 0x80) && (c) <= f->last && (c) >= f->first)
    if (entry == 3 || entry == 6) {
        int32_t limit = blk[10] & 0xFFFF, dx = x & 0xFFFF;
        if (dx >= limit) return 0;
        limit += 1;
        for (int i = 0; s[i]; i++) {
            const int c = s[i];
            if (!VALID(c)) continue;
            dx += font_width(f, fixed_w, c);
            if (dx < limit) continue;
            cut = (dx - limit) & 0xFF;
            s[i + 1] = 0;
            break;
        }
    }
    if (entry == 2 || entry == 6) {
        const int32_t left = blk[9] & 0xFFFF, right = blk[10] & 0xFFFF;
        if (s16(right - left) < 0) return 0;
        if ((x & 0xFFFF) < left) {
            int32_t cx = x & 0xFFFF;
            x = left;
            for (int i = 0;; i++) {
                const int c = s[i];
                if (!c) return 0;                     /* the string ends inside the clipped part */
                if (!VALID(c)) continue;
                cx = (cx + font_width(f, fixed_w, c)) & 0xFFFF;
                if (s16(cx) <= s16(left)) continue;
                skip = (font_width(f, fixed_w, c) - (cx - left)) & 0xFF;
                si = i;                               /* earlier colour codes are lost */
                break;
            }
        }
    }
    if (entry == 1 || entry == 6) {
        const int top = blk[7] & 0xFF, bottom = blk[8] & 0xFF;
        const int dl = y & 0xFF, dh = (rows - 1 + dl) & 0xFF;
        if (dl > bottom || dh < top) return 0;
        if (dl < top) {
            rows = (dh - top + 1) & 0xFF;
            y = (y & 0xFF00) | top;
            base += (int32_t)(top - dl) * stride;
        }
        if (dh > bottom) rows = (bottom - dl + 1) & 0xFF;
    }
    for (int i = si; s[i]; i++) {
        const int c = s[i], nxt = s[i + 1];
        if (c & 0x80) { fg = c & 0x7F; continue; }
        if (c > f->last || c < f->first) continue;
        int w = font_width(f, fixed_w, c);
        if (!nxt) w = (w - cut) & 0xFF;
        w = (w - skip) & 0xFF;
        const int32_t g = base + ((int32_t)(c - f->first) << sh);
        int draw = w;
        if (mode != 1 && nxt && draw) draw = (draw - f->spacing) & 0xFF;
        if (draw)
            for (int r = 0; r < rows; r++) {
                const int32_t at = g + r * stride;
                uint32_t bits = skip >= 16 ? 0 : (((uint32_t)glyph(f, at) << 8 | (uint32_t)glyph(f, at + 1)) << skip) & 0xFFFF;
                for (int k = 0; k < draw; k++) {
                    const int on = (bits & 0x8000) != 0;
                    bits = (bits << 1) & 0xFFFF;
                    if (on) put(p, (uint32_t)(320 * (y + r) + x + k), fg);
                    else if (mode == 1) put(p, (uint32_t)(320 * (y + r) + x + k), bg);
                }
            }
        skip = 0;
        x += w;
    }
#undef VALID
    return 1;
}

/* Graphics entry 22 (driver 0x0B70-0x0E2D): the scaled, flippable RLE
 * sprite. v is the 'W' record: the entry, the page segment, the block's eleven
 * words, x, y, width, height, the source segment and offset, its width and
 * height, the length of its rows and their bytes. Clip (0x0BC0) to the
 * block's y range (+0Eh, +10h) and x range (+12h, +14h), step the source rows
 * and columns by the Bresenham-style error terms the driver keeps in
 * cs:[085E] and cs:[0860], colour 0 transparent, a negative width or height
 * flipping that axis. */
static int rle_byte(const int32_t *data, int32_t nbytes, int32_t at)
{
    return at >= 0 && at < nbytes ? data[at] & 0xFF : 0;
}

static void scaled_sprite(drawlist_page *p, const int32_t *v, int n)
{
    if (n < 22) return;
    const int32_t *blk = v + 2;
    const int32_t x = s16(v[13]), y = s16(v[14]), wd = s16(v[15]), hd = s16(v[16]);
    const int32_t sseg = v[17], sw = v[19], sh = v[20];
    int32_t nbytes = v[21];
    if (nbytes > n - 22) nbytes = n - 22;
    const int32_t *data = v + 22;
    if (!sseg || !sw || !sh || nbytes <= 0) return;
    const int32_t ymin = s16(blk[7]), ymax = s16(blk[8]), xmin = s16(blk[9]), xmax = s16(blk[10]);
    const int32_t w = abs(wd), h = abs(hd);
    const int flip_x = wd < 0, flip_y = hd < 0;
    int32_t top = 0, bottom = 0, left = 0, right = 0;
    int32_t di = y, dx = x, bx;
    if (di < 0) { top = -di; if (top >= h) return; }
    bx = ymax - ymin;
    if (bx < 0 || di > bx) return;
    if (di + h - 1 - bx > 0) bottom = di + h - 1 - bx;
    if (dx < 0) { left = -dx; if (left >= w) return; }
    bx = xmax - xmin;
    if (bx < 0 || dx > bx) return;
    if (dx + w - 1 - bx > 0) right = dx + w - 1 - bx;
    const int32_t cols = w - left - right, rows = h - top - bottom;
    if (cols <= 0 || rows <= 0) return;
    dx += xmin;
    di += ymin + top;
    int32_t vstep = 320, cx = top;
    if (flip_y) { vstep = -320; cx = bottom; di += rows - 1; }
    /* where each source row starts */
    static F117_TLS int32_t row_at[65536 + 1];
    int32_t nrow_at = 1, pos = 0;
    row_at[0] = 0;
    for (int32_t k = 0; k < sh; k++) {
        row_at[nrow_at] = pos + (rle_byte(data, nbytes, pos) | rle_byte(data, nbytes, pos + 1) << 8) + 4;
        pos = row_at[nrow_at++];
        if (pos >= nbytes) break;
    }
    /* the source row the first visible destination row starts on */
    int32_t r = 0, ax = -h;
    for (;;) {
        if (--cx < 0) break;
        ax += sh;
        if (ax < 0) continue;
        do { r++; ax -= h; } while (ax >= 0);
    }
    int32_t verr = ax;
    dx += left;
    cx = left;
    int32_t step = 1;
    if (flip_x) { cx = right; step = -1; dx += cols - 1; }
    int32_t scol = 0;
    ax = -w;
    for (;;) {
        if (--cx < 0) break;
        ax += sw;
        if (ax < 0) continue;
        do { scol++; ax -= w; } while (ax >= 0);
    }
    const int32_t herr = ax;
    int32_t base = 320 * di + dx;
    for (int32_t row = 0; row < rows; row++) {
        if (r < sh && r < nrow_at) {
            const int32_t a = row_at[r];
            if (a + 4 <= nbytes) {
                const int32_t alen = rle_byte(data, nbytes, a) | rle_byte(data, nbytes, a + 1) << 8;
                const int32_t lead = rle_byte(data, nbytes, a + 2) | rle_byte(data, nbytes, a + 3) << 8;
                int32_t have = nbytes - (a + 4);      /* the row's bytes the record holds */
                if (have > alen) have = alen;
                if (alen && alen + lead > scol) {
                    int32_t s = scol, bp = herr, at = base;
                    int col = 0, load = 1;
                    for (int32_t c = 0; c < cols; c++) {
                        /* one destination pixel per column, as 0x0DD3-0x0DF6 */
                        if (load) {
                            col = s >= lead && s - lead < have ? data[a + 4 + s - lead] & 0xFF : 0;
                            s++;
                            load = 0;
                        }
                        if (col) put(p, (uint32_t)at, col);
                        at += step;
                        bp += sw;
                        if (bp < 0) continue;     /* the same source pixel again */
                        bp -= w;
                        while (bp >= 0) { s++; bp -= w; }
                        load = 1;
                    }
                }
            }
        }
        /* next destination row */
        base += vstep;
        ax = verr + sh;
        if (ax >= 0) do { r++; ax -= h; } while (ax >= 0);
        verr = ax;
    }
}

/* Graphics entry 11 (driver 071A): the tick scale. From row BX - 1 (+20
 * when DL >= 1, +1 more when CL is set) upward two rows at a time while not
 * below the low limit: a tick at x, leftward when SI is 0, 3 pixels every
 * tenth (2 with CL), 2 every fifth, else 1, skipped above the high limit. */
static void ticks(drawlist_page *p, const int32_t *v, int width)
{
    const int32_t si0 = v[0], bx = v[1], dl = v[2], cl = v[3], col = v[4], x = v[5], lo = v[6], hi = v[7];
    const int32_t step = si0 == 0 ? -1 : 1;
    int32_t row = (bx - 1 + (dl >= 1 ? 0x14 : 0) + (cl ? 1 : 0)) & 0xFFFF;
    int ch = 10;
    while (row >= lo) {
        if (row <= hi) {
            const int n = ch == 5 ? 2 : ch == 10 ? (cl ? 2 : 3) : 1;
            const int fine = p->hi && p->n > 1 && !p->suppress && row >= 0 && row < 200 &&
                x >= 0 && x < 320 && x + step * (n - 1) >= 0 && x + step * (n - 1) < 320;
            const int suppressed = p->suppress;
            if (fine) p->suppress = 1;
            for (int k = 0; k < n; k++) put(p, (uint32_t)(320 * row + x + step * k), col);
            p->suppress = suppressed;
            if (fine) fine_line(p, x, row, x + step * (n - 1), row, width ? width : p->n, col);
        }
        row = (row - 2) & 0xFFFF;
        if (row > 0xFFF0) break;
        ch = ch == 10 ? 1 : ch + 1;
    }
}

/* Driver 0E41 (entries 71, 19): the sprite's block clipped to x in
 * [+14h, +16h] and y in [+10h, +12h], signed, the far end compared against
 * the original near end. 0 when nothing is left. */
static int sprite_clip(const int32_t *blk, int32_t *dx, int32_t *dy, int32_t *w, int32_t *h, int32_t *left, int32_t *top)
{
    int32_t b[12];
    for (int k = 0; k < 12; k++) b[k] = s16(blk[k]);
    *dx = b[4]; *dy = b[5]; *w = b[6]; *h = b[7];
    *left = *top = 0;
    for (int axis = 0; axis < 2; axis++) {
        int32_t pos = axis == 0 ? *dx : *dy, size = axis == 0 ? *w : *h;
        const int32_t lo = axis == 0 ? b[10] : b[8], hi = axis == 0 ? b[11] : b[9];
        const int32_t ax = pos, end = pos + size - 1;
        if (ax < lo) {
            if (end < lo) return 0;
            const int32_t cut = lo - ax;
            pos += cut;
            size -= cut;
            if (axis == 0) *left = cut; else *top = cut;
        }
        if (end > hi) {
            if (ax > hi) return 0;
            size -= end - hi;
        }
        if (axis == 0) { *dx = pos; *w = size; } else { *dy = pos; *h = size; }
    }
    return 1;
}

void drawlist_record(drawlist *d, char kind, const int32_t *v, int n)
{
    if (d->have_seg && hud_overlay_hook(d, kind, v, n)) return;
    drawlist_record_plain(d, kind, v, n);
}

void drawlist_record_plain(drawlist *d, char kind, const int32_t *v, int n)
{
    if (!d->have_seg) return;
    cur_tag = cur_stroke = DT_OTHER;                  /* the diagnostic's origin tags (diagtag.h) */
    switch (kind) {
    case 'b': cur_tag = d->diag_b; break;
    case 'Q': cur_tag = d->diag_q; break;
    case 'L': cur_tag = DT_OUTLINE_COARSE; cur_stroke = DT_OUTLINE_FINE; break;
    case 'N': cur_tag = DT_HUD_COARSE; cur_stroke = DT_HUD_FINE; break;
    case 'H': cur_tag = DT_TICKS_COARSE; cur_stroke = DT_TICKS_FINE; break;
    case 'T': cur_tag = DT_TEXT; break;
    case 'S': cur_tag = DT_SPRITE; break;
    case 'W': cur_tag = DT_SPRITE_RLE; break;
    case 'C': cur_tag = DT_BLIT_COARSE; break;
    case 'D': cur_tag = DT_PAGECOPY; break;
    case 'x': cur_tag = DT_X_DELTA; break;
    default: break;
    }
    drawlist_page *p;
    switch (kind) {
    case 'X':                                         /* the library's origin: 24 resets it, 26 sets it */
        if (n >= 2 && (v[0] == 24 || v[0] == 26)) d->origin = (uint16_t)(v[0] == 24 ? 0 : v[1]);
        break;
    case 'K':
        if (n >= 1) d->colour = v[0] & 0xFF;
        break;
    case 'R':                                         /* the colour the fill really uses, after its fade */
        if (n >= 3 && 3 + 2 * v[2] < n) d->fill_colour = v[3 + 2 * v[2]] & 0xFFFF;
        break;
    case 'b': {                                       /* a fill row, painted from the replay's own bytes */
        if (n < 5 || d->fill_colour < 0 || !(p = page_of(d, (uint16_t)v[3]))) break;
        const int32_t len = v[2], at = v[4];
        uint8_t row[65536];
        for (int32_t i = 0; i < len; i++) row[i] = p->b[(at + i) & 0xFFFF];
        paint(d->fill_colour, v[0], v[1], row, len);
        if (len > 0 && at >= 0 && at <= 0xFFFF && len <= 0x10000 - at) wr_run(p, (uint32_t)at, row, 0, (uint32_t)len);
        else for (int32_t i = 0; i < len; i++) wr(p, (uint32_t)(at + i) & 0xFFFF, row[i]);
        break;
    }
    case 'a':                                        /* post-fill evidence; every style has a rule */
        break;
    case 'L':                                         /* an outline edge, by VGAME's own line routine */
        if (n < 10) break;
        if (v[9] != 0x046F || v[8] - v[7] != 320) { d->outline_no_rule++; break; }
        if ((p = page_of(d, (uint16_t)v[6]))) outline_line(p, v[1], v[2], v[3], v[4], v[7], v[5] & 0xFF, d->line_width);
        break;
    case 'N': {
        if (n < 4 || d->colour < 0) break;
        const uint16_t seg = n >= 7 ? (uint16_t)v[5] : d->seg;
        const int32_t org = n >= 7 ? v[6] : d->origin;
        if ((p = page_of(d, seg))) {
            /* R61: exact coarse replay, then the original unclipped shape at
             * its fractional projected point on the HUD's own timeline. */
            const int suppress = p->suppress;
            const int marker = p->n > 1 && n >= 17 && v[7];
            if (marker) p->suppress = 1;
            hud_line(p, v[0], v[1], v[2], v[3], org, d->colour, d->line_width);
            p->suppress = suppress;
            if (marker && !suppress && (v[16] & 2)) {
                const int compact = v[16] & 1, scale = p->n;
                const double dx = v[8] / 65536.0 - v[10], dy = v[9] / 65536.0 - v[11];
                double more[4] = { 0, 0, 0, 0 };              /* a mark that grows, between two steps (R170) */
                if (n >= 24) for (int k = 0; k < 4; k++) more[k] = v[20 + k] / 65536.0;
                drawlist_stroke(p, (v[12] + more[0] + dx) * scale, (v[13] + more[1] + dy) * scale,
                                (v[14] + more[2] + dx) * scale, (v[15] + more[3] + dy) * scale,
                                d->line_width ? d->line_width : scale, d->colour,
                                (compact ? 99 : 48) * scale, (compact ? 30 : 15) * scale,
                                (compact ? 221 : 272) * scale, 91 * scale);
            }
        }
        break;
    }
    case 'Q': {                                       /* entries 37 and 40: span rows by mode */
        if (n < 4) break;
        const int32_t ya = v[0], mode = v[2], nrows = v[3];
        uint16_t seg = d->seg;
        int32_t org = d->origin;
        if (n >= 6 + 2 * nrows) { seg = (uint16_t)v[4 + 2 * nrows]; org = v[5 + 2 * nrows]; }
        p = page_unfetched(d, seg);                    /* with the page's fine mirror off (the band's geometry is painted) nothing fine is touched */
        if (p && !p->suppress) fetch_page(d, p);
        if (!p || d->colour < 0) break;
        const int colour = d->colour;
        for (int32_t r = 0; r < nrows && 5 + 2 * r < n; r++) {
            const int32_t l = v[4 + 2 * r], rt = v[5 + 2 * r], y = ya + r;
            if (rt < l || (rt == l && (rt == 0 || rt == 0x13F)) || y < 0 || y >= 200) continue;
            const uint32_t at = (uint32_t)(320 * y + org + l) & 0xFFFF, len = (uint32_t)(rt - l) + 1;
            if (!mode && len <= 0x10000 && at < p->size && len <= p->size - at) { wr_run(p, at, NULL, (uint8_t)colour, len); continue; }
            for (int32_t x = l; x <= rt; x++) {
                const uint32_t a = (uint32_t)(320 * y + org + x) & 0xFFFF;
                if (a >= p->size) continue;
                const uint8_t b = p->b[a];
                const uint8_t value = (uint8_t)(mode == 0 ? colour : mode == 1 ? (b | colour) : mode == 2 ? (b & colour)
                                                                    : (((b & 0x0E) >> 1) | 0x98));
                if (mode && p->hi && p->n > 1) { fine_colour(p, a, mode <= 2 ? mode : 3, colour, 0); p->b[a] = value; }
                else wr(p, a, value);
            }
        }
        break;
    }
    case 'C': {                                       /* entry 42, the blit */
        if (n < 10) break;
        const int32_t sx = v[1], sy = v[2], dx = v[4], dy = v[5], w = v[6], h = v[7];
        drawlist_page *from = page_unfetched(d, (uint16_t)v[8]);
        const drawlist_page *src = from;
        if (!src) cur_tag = DT_BLIT_UNHELD;
        p = page_unfetched(d, (uint16_t)v[9]);
        if (from && from == p) fetch_page(d, p);       /* (an overlapping one copies the whole page aside) */
        fetch_rect(d, from, sx, sy, w, h);
        fetch_rect(d, p, dx, dy, w, h);
        if (!p) {      /* a page not held: keep the fine rows for the blit back */
            if (src) overlay_store(d, (uint16_t)v[9], dx, dy, w, h, src, sx, sy);
            break;
        }
        static F117_TLS uint8_t buf[65536 * 2];
        if (w <= 0 || h <= 0 || (int64_t)w * h > (int64_t)sizeof buf) break;
        if (!src && n - 10 != w * h) { d->blits_no_source++; break; }
        if (src) {                                    /* from a replayed page: the replay itself */
            for (int32_t y = 0; y < h; y++)
                for (int32_t x = 0; x < w; x++) {
                    const uint32_t a = (uint32_t)((320 * (sy + y) + sx) & 0xFFFF) + (uint32_t)x;
                    buf[y * w + x] = a < src->size ? src->b[a] : 0;
                }
        } else
            for (int32_t k = 0; k < w * h; k++) buf[k] = (uint8_t)v[10 + k];
        /* An overlapping self-blit needs the fine source before coarse
         * writes mirror over it, just as buf already holds the coarse source. */
        static F117_TLS drawlist_page saved;
        uint8_t *saved_hi = NULL, *saved_tag = NULL;
        if (src == p && p->hi && sx < dx + w && dx < sx + w && sy < dy + h && dy < sy + h) {
            saved = *src;
            const size_t bytes = (size_t)320 * p->n * 200 * p->n;
            saved_hi = (uint8_t *)malloc(bytes);
            if (src->tag) saved_tag = (uint8_t *)malloc(bytes);
            if (saved_hi) {
                memcpy(saved_hi, src->hi, bytes); saved.hi = saved_hi;
                if (saved_tag) memcpy(saved_tag, src->tag, bytes);
                saved.tag = saved_tag;
                src = &saved;
            }
        }
        /* From a replayed page, inside the screen, with fine pages (and tags) on both sides: copy_hi_rect below overwrites every fine byte, tag byte and
         * stroke bit the per-pixel mirror would write, so only the coarse byte is stored here (19 Nov: 1.2 ms a picture). */
        const int covered = src && p->hi && src->hi && p->n == src->n && (!p->tag || src->tag) &&
                            sx >= 0 && sx + w <= 320 && dx >= 0 && dx + w <= 320 && sy >= 0 && sy + h <= 200 && dy >= 0 && dy + h <= 200;
        if (covered) {
            for (int32_t y = 0; y < h; y++)
                for (int32_t x = 0; x < w; x++) {
                    const uint32_t a = (uint32_t)(320 * (dy + y) + dx + x);
                    if (a < p->size) p->b[a] = buf[y * w + x];
                }
        } else
        for (int32_t y = 0; y < h; y++) {
            const uint32_t at = (uint32_t)(320 * (dy + y) + dx) & 0xFFFF;
            if (at < p->size && (uint32_t)w <= p->size - at) { wr_run(p, at, buf + y * w, 0, (uint32_t)w); continue; }
            for (int32_t x = 0; x < w; x++) put(p, (uint32_t)(320 * (dy + y) + dx + x), buf[y * w + x]);
        }
        if (src) copy_hi_rect(p, src, sx, sy, dx, dy, w, h);
        else if (n - 10 == w * h) overlay_apply(d, (uint16_t)v[8], sx, sy, w, h, buf, p, dx, dy);
        free(saved_hi);
        free(saved_tag);
        break;
    }
    case 'W':                                       /* entry 22, the scaled RLE sprite */
        if (n >= 2 && (p = page_of(d, (uint16_t)v[1]))) scaled_sprite(p, v, n);
        break;
    case 'T': {
        if (n < 14) break;
        const int32_t nchars = v[13];
        if (nchars < 0 || 14 + nchars > n) break;
        const int32_t *rest = v + 14 + nchars;
        const int nrest = n - 14 - nchars;
        if (nrest < 1 || !rest[0]) { d->text_no_font++; break; }
        if (nrest < 8) break;
        font_t f;
        f.first = rest[1]; f.last = rest[2]; f.shift = rest[3]; f.fixed = rest[4];
        f.height = rest[5]; f.spacing = rest[6]; f.extra = rest[7];
        const int count = f.last - f.first + 1;
        if (count < 0 || 9 + count > nrest) break;
        f.widths = rest + 8;
        f.glyphs = rest + 9 + count;
        f.nglyphs = rest[8 + count];
        if (f.nglyphs > nrest - 9 - count) f.nglyphs = nrest - 9 - count;
        p = page_of(d, (uint16_t)v[1]);
        static F117_TLS drawlist_page none;                    /* a page not held: the painter still runs */
        none.size = 0;
        if (text(p ? p : &none, v[0], v + 2, v + 14, nchars, &f)) d->colour = v[2 + 2] & 0xFF;
        break;
    }
    case 'D': {                                       /* whole-page copies: 44 present, 48 copy, 79 dissolve */
        if (n < 4) break;
        const int32_t count = v[1];
        if (!(p = page_unfetched(d, (uint16_t)v[3])) || !count) break;
        drawlist_page *from = page_unfetched(d, (uint16_t)v[2]);
        const drawlist_page *src = from;
        const int logged = n >= 5 + count;
        {   /* whole rows from another page, fine layers alike ("covered" below): the target's are overwritten unread, the source's are read */
            const int k = deferred(d, p), rows = count / 320;
            if (k >= 0 && from && from != p && !(logged && d->prefer_logged) && count > 0 && count % 320 == 0 && rows <= 200 && (uint32_t)count <= p->size &&
                (uint32_t)count <= from->size && from->hi && from->n == p->n && (!p->tag || from->tag)) {
                fetch_rect(d, from, 0, 0, 320, rows);
                for (int y = 0; y < rows * p->n; y++) { g_defer.cov[k][2 * y] = 0; g_defer.cov[k][2 * y + 1] = 320 * p->n; }
            } else { fetch_page(d, p); fetch_page(d, from); }
        }
        uint32_t len = (uint32_t)count;
        if (len > p->size) len = p->size;
        int same = 0;                                 /* the source is the held page's own bytes */
        if (logged && (d->prefer_logged || !src)) {
            same = src != NULL;
            for (uint32_t a = 0; a < len && same; a++) same = a < src->size && src->b[a] == (uint8_t)v[5 + a];
            if (!(same && src == p))
                for (uint32_t a = 0; a < len; a++) wr(p, a, (uint8_t)v[5 + a]);
        } else if (src) {
            if (len > src->size) len = src->size;
            if (src != p) memmove(p->b, src->b, len);
            /* The fine mirror of each byte is overwritten by copy_hi_rect below when that call covers the same bytes with the same
             * layers (fine page and tag on both sides, whole rows, no clipping of the count): then the per-byte mirror is skipped (19 Nov: 1.7 ms a picture). */
            const int covered = p->hi && src->hi && p->n == src->n && (!p->tag || src->tag) && len == (uint32_t)count &&
                                count % 320 == 0 && count / 320 <= 200;
            if (src != p && !covered) for (uint32_t a = 0; a < len; a++) mirror(p, a, p->b[a]);
            same = 1;
        } else d->copies_no_source++;
        if (same) copy_hi_rect(p, src, 0, 0, 0, 0, 320, count / 320);
        break;
    }
    case 'H':
        if (n >= 8 && (p = page_of(d, n > 8 ? (uint16_t)v[8] : d->seg))) ticks(p, v, d->line_width);
        break;
    case 'S': {                                       /* entries 73, 18 (71, 19 clip first): colour 0 transparent */
        if (n < 14) break;
        const int32_t *blk = v + 2, *src = v + 14;
        const int32_t w0 = s16(blk[6]), h0 = s16(blk[7]);
        if (n - 14 != (w0 > 0 ? w0 : 0) * (h0 > 0 ? h0 : 0)) { d->sprites_no_source++; break; }
        int32_t dx, dy, w, h, left, top;
        if (v[0] == 71 || v[0] == 19) {
            if (!sprite_clip(blk, &dx, &dy, &w, &h, &left, &top)) break;
        } else { dx = s16(blk[4]); dy = s16(blk[5]); w = w0; h = h0; left = top = 0; }
        if (!(p = page_of(d, (uint16_t)v[1]))) break;
        for (int32_t y = 0; y < h; y++)
            for (int32_t x = 0; x < w; x++) {
                const int32_t at = (top + y) * w0 + left + x;
                const int b = at >= 0 && at < n - 14 ? src[at] & 0xFF : 0;
                if (b) put(p, (uint32_t)(320 * (dy + y) + dx + x), b);
            }
        break;
    }
    case 'M': {                                       /* entry 41: a colour replaced in a rectangle */
        if (n < 9 || !(p = page_of(d, (uint16_t)v[0]))) break;
        const int32_t rows = (v[4] - v[2] + 1) & 0xFFFF, cols = (v[3] - v[1] + 1) & 0xFFFF;
        if (v[8] - v[7] != 320 || !rows || rows > 256) { d->recolour_no_rule++; break; }
        for (int32_t r = 0; r < rows; r++) {
            const uint32_t di = (uint32_t)(v[7] + 320 * r + v[1]);
            for (int32_t k = 0; k < (cols ? cols : 65536); k++) {
                const uint32_t a = (di + (uint32_t)k) & 0xFFFF;
                if (a >= p->size) continue;
                if (p->hi && p->n > 1) {
                    fine_colour(p, a, 4, v[6], v[5]);
                    if (p->b[a] == (uint8_t)v[5]) p->b[a] = (uint8_t)v[6];
                } else if (p->b[a] == (uint8_t)v[5]) wr(p, a, (uint8_t)v[6]);
            }
        }
        break;
    }
    case 'x': {                                       /* the byte changes of an entry no rule decodes */
        if (n < 3) break;
        const int32_t entry = v[0], count = v[2];
        const uint16_t seg = (uint16_t)v[1];
        if ((entry >= 1 && entry <= 6) || entry == 11 || entry == 22 || entry == 41 || entry == 73 || entry == 18 || entry == 71 ||
            entry == 19 || ((entry == 46 || entry == 42) && seg != 0xA000) || !(p = page_of(d, seg)))
            break;
        for (int32_t j = 0; j < count && 4 + 3 * j < n; j++) {
            const uint32_t a = (uint32_t)v[3 + 3 * j];
            if (a < p->size) {
                /* A display blit/present has C/D records that already carried the fine rows across;
                 * its byte changes repeat the same bytes and must not flatten them again. */
                if (!((entry == 42 || entry == 44 || entry == 46) && p->b[a] == (uint8_t)v[4 + 3 * j])) wr(p, a, (uint8_t)v[4 + 3 * j]);
                mark_copied(d, seg, a);
            }
        }
        break;
    }
    default:
        break;
    }
}
