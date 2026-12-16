/* The deferred page copy (drawlist_copy_deferred) and the row writer against the plain way, byte for byte: coarse bytes, fine pixels, tags and stroke flags.
 * Random fills, block copies, whole-page copies and painted rows, at several scales; each list is replayed on a plain copy and on a deferred one. */
#include "drawlist.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned rs = 12345;
static int rnd(int n) { rs = rs * 1664525u + 1013904223u; return (int)((rs >> 8) % (unsigned)n); }
enum { WORK = 0x47BD, SHOW = 0xA000, ART = 0x09C0 };

static int same(const drawlist *a, const drawlist *b, uint16_t seg)
{
    const drawlist_page *p = drawlist_get(a, seg), *q = drawlist_get(b, seg);
    const size_t fine = (size_t)320 * p->n * 200 * p->n;
    return !memcmp(p->b, q->b, sizeof p->b) && !memcmp(p->strokes, q->strokes, sizeof p->strokes) && !memcmp(p->hud_strokes, q->hud_strokes, sizeof p->hud_strokes) &&
           !memcmp(p->hi, q->hi, fine) && !memcmp(p->tag, q->tag, fine);
}

static void paint(drawlist *d, int defer, uint16_t seg, int fy, int l, int r, int v)          /* as a sky band paints */
{
    drawlist_page *p = defer ? drawlist_page_unfetched(d, seg) : drawlist_page_of(d, seg);
    if (defer) drawlist_covered(d, p, fy, l, r);
    memset(p->hi + (size_t)fy * 320 * p->n + l, v, (size_t)(r - l + 1));
    memset(p->tag + (size_t)fy * 320 * p->n + l, v ^ 0x55, (size_t)(r - l + 1));
}

/* What a fill must leave, worked out cell by cell */
static int check_fill(drawlist *d, int scale)
{
    drawlist_page *p = drawlist_page_of(d, WORK);
    int32_t v[64]; int n = 0;
    const int y0 = rnd(190), rows = 1 + rnd(8), colour = rnd(256);
    v[n++] = y0; v[n++] = 0; v[n++] = 0; v[n++] = rows;
    for (int k = 0; k < rows; k++) { const int a = rnd(320), b = rnd(320); v[n++] = a < b ? a : b; v[n++] = a < b ? b : a; }
    v[n++] = WORK; v[n++] = 0;
    const int32_t kc = colour;
    memset(p->strokes, 0xFF, sizeof p->strokes); memset(p->hud_strokes, 0xFF, sizeof p->hud_strokes);
    static uint8_t coarse[65536]; memcpy(coarse, p->b, sizeof coarse);
    const size_t W = (size_t)320 * scale;
    uint8_t *fine = (uint8_t *)malloc(W * 200 * scale); memcpy(fine, p->hi, W * 200 * scale);
    drawlist_record_plain(d, 'K', &kc, 1);
    drawlist_record_plain(d, 'Q', v, n);
    int bad = 0;
    for (int y = 0; y < 200; y++) for (int x = 0; x < 320; x++) {
        const int k = y - y0, in = k >= 0 && k < rows && x >= v[4 + 2 * k] && x <= v[5 + 2 * k] && !(v[4 + 2 * k] == v[5 + 2 * k] && (v[4 + 2 * k] == 0 || v[4 + 2 * k] == 319));
        const unsigned a = (unsigned)(y * 320 + x);
        if (p->b[a] != (in ? colour : coarse[a]) || ((p->strokes[a >> 3] >> (a & 7)) & 1) != !in || ((p->hud_strokes[a >> 3] >> (a & 7)) & 1) != !in) bad++;
        for (int j = 0; j < scale; j++) for (int i = 0; i < scale; i++) {
            const size_t at = ((size_t)y * scale + j) * W + (size_t)x * scale + i;
            if (p->hi[at] != (in ? colour : fine[at])) bad++;
        }
    }
    free(fine);
    return bad;
}

int main(void)
{
    static drawlist start, plain, late;
    static uint8_t bytes[65536];
    int failures = 0, lists = 0;
    drawlist_diag_enable(1);
    static const int scales[] = { 2, 3, 9 };
    for (int s = 0; s < 3; s++) {
        const int N = scales[s];
        drawlist_init(&start); drawlist_init(&plain); drawlist_init(&late);
        drawlist_set_scale(&start, N);
        for (int k = 0; k < 65536; k++) bytes[k] = (uint8_t)rnd(256);
        drawlist_seed(&start, 'Z', WORK, 0, bytes, 65536);
        for (int k = 0; k < 64000; k++) bytes[k] = (uint8_t)rnd(256);
        drawlist_seed(&start, 'Y', SHOW, 0, bytes, 64000);
        for (int k = 0; k < 2; k++) {                     /* fine detail the coarse bytes do not hold */
            drawlist_page *p = drawlist_page_of(&start, k ? SHOW : WORK);
            const size_t fine = (size_t)320 * N * 200 * N;
            for (size_t q = 0; q < fine; q += 7) { p->hi[q] = (uint8_t)rnd(256); p->tag[q] = (uint8_t)rnd(256); }
            for (int q = 0; q < 8000; q++) { p->strokes[q] = (uint8_t)rnd(256); p->hud_strokes[q] = (uint8_t)rnd(256); }
        }
        for (int turn = 0; turn < (N == 9 ? 40 : 200); turn++) {
            const unsigned seed = rs;
            for (int way = 0; way < 2; way++) {
                drawlist *d = way ? &late : &plain;
                rs = seed;
                if (way) drawlist_copy_deferred(d, &start); else drawlist_copy(d, &start);
                const int ops = 1 + rnd(14);
                for (int o = 0; o < ops; o++) {
                    const int what = rnd(10);
                    if (what < 4) {
                        const uint16_t seg = rnd(3) ? WORK : SHOW;
                        for (int q = 0, m = 1 + rnd(400); q < m; q++) { const int a = rnd(320 * N), b = rnd(320 * N); paint(d, way, seg, rnd(200 * N), a < b ? a : b, a < b ? b : a, rnd(256)); }
                    } else if (what < 7) {               /* a block between the pages, or within one */
                        const int w = 1 + rnd(320), h = 1 + rnd(200);
                        int32_t v[10] = { 42, rnd(321 - w), rnd(201 - h), 0, rnd(321 - w), rnd(201 - h), w, h, rnd(4) ? WORK : SHOW, rnd(4) ? SHOW : WORK };
                        drawlist_record_plain(d, 'C', v, 10);
                    } else if (what < 9) {               /* whole rows: the present */
                        int32_t v[5] = { 44, rnd(5) ? 320 * (1 + rnd(200)) : 1 + rnd(64000), rnd(4) ? WORK : SHOW, rnd(4) ? SHOW : WORK, 0 };
                        drawlist_record_plain(d, 'D', v, 5);
                    } else {
                        const int32_t c = rnd(256), x = rnd(300), y = rnd(199);
                        int32_t v[10] = { y, 0, rnd(3), 1, x, x + rnd(20), rnd(2) ? WORK : SHOW, 0 };
                        drawlist_record_plain(d, 'K', &c, 1);
                        drawlist_record_plain(d, 'Q', v, 8);
                    }
                }
            }
            lists++;
            if (!same(&plain, &late, SHOW) || !same(&plain, &late, WORK)) { if (failures++ < 5) printf("scale %d list %d: the deferred copy differs\n", N, turn); }
            drawlist_defer_end(&late);
        }
        for (int k = 0; k < 60; k++) { const int bad = check_fill(&plain, N); if (bad) { failures++; printf("scale %d fill %d: %d cells or pixels wrong\n", N, k, bad); } }
        drawlist_free(&start); drawlist_free(&plain); drawlist_free(&late);
    }
    printf("%d lists, %d failures\n", lists, failures);
    return failures != 0;
}
