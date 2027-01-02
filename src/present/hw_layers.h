/* hw_layers.h - the hardware path's batches put together by layers (R192).
 *
 * A picture is a list of batches, each of one kind (ground, object, flat polygon, a logic fill ...) and drawn with its kind's pipelines. Over Central Europe the villages
 * give 8,600 of them, ground and houses in turn, and every change of kind costs the processor and the card. Two batches that share no pixel may be drawn in either order. So each
 * batch gets the lowest layer above every earlier batch of another kind that its box touches, and the batches of one layer and kind become one: what any pixel sees is
 * drawn in the order it was. A kind in `alone` (the ground, drawn in three passes) also goes above earlier batches of its own kind; the others keep their order within one.
 * The boxes are compared by squares of HW_LAYER_TILE pixels. */
#ifndef F117R_HW_LAYERS_H
#define F117R_HW_LAYERS_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#endif

typedef struct { size_t first, count; int kind; float box[4]; } hw_seg_t;      /* box: left, bottom, right, top, in the card's coordinates (-1 to 1, up is positive) */
enum { HW_LAYER_TILE = 16, HW_LAYER_KINDS = 32 };

static inline void hw_box_none(float b[4]) { b[0] = b[1] = 3.0e38f; b[2] = b[3] = -3.0e38f; }
static inline void hw_box_all(float b[4]) { b[0] = b[1] = -2.0f; b[2] = b[3] = 2.0f; }
static inline void hw_box_join(float b[4], float x0, float y0, float x1, float y1)
{
    if (!(x0 >= b[0])) b[0] = x0;           /* (what is not a number ends up in the box too, and hw_layer_span takes it for the whole side) */
    if (!(y0 >= b[1])) b[1] = y0;
    if (!(x1 <= b[2])) b[2] = x1;
    if (!(y1 <= b[3])) b[3] = y1;
}
/* whether a batch with this box may take in one more polygon: the two together are not much larger than a unit, or than the larger of them */
static inline int hw_box_near(const float b[4], float x0, float y0, float x1, float y1, float unit_x, float unit_y)
{
    const float bw = b[2] - b[0], bh = b[3] - b[1], pw = x1 - x0, ph = y1 - y0;
    const float w = (x1 > b[2] ? x1 : b[2]) - (x0 < b[0] ? x0 : b[0]), h = (y1 > b[3] ? y1 : b[3]) - (y0 < b[1] ? y0 : b[1]);
    return (w <= unit_x || w <= 1.25f * (bw > pw ? bw : pw)) && (h <= unit_y || h <= 1.25f * (bh > ph ? bh : ph));
}
static inline size_t hw_layer_tiles(int w, int h) { return (size_t)((w + HW_LAYER_TILE - 1) / HW_LAYER_TILE) * (size_t)((h + HW_LAYER_TILE - 1) / HW_LAYER_TILE); }
static inline void hw_layer_span(double lo, double hi, int px, int *t0, int *t1)       /* a pixel more on each side: the card moves corners to its own grid */
{
    lo -= 1.0; hi += 1.0;
    *t0 = lo > 0.0 ? lo < px ? (int)lo / HW_LAYER_TILE : (px - 1) / HW_LAYER_TILE : 0;
    *t1 = hi < px ? hi > 0.0 ? (int)hi / HW_LAYER_TILE : 0 : (px - 1) / HW_LAYER_TILE;
}
/* Each batch's layer, 0 upward; returns how many layers there are, 0 when they are too many to count. barrier, alone: bits by kind. tile: 2 * hw_layer_tiles words. */
static int hw_layers(const hw_seg_t *s, int n, int w, int h, uint32_t barrier, uint32_t alone, int16_t *tile, uint32_t *layer)
{
    const int across = (w + HW_LAYER_TILE - 1) / HW_LAYER_TILE;
    const size_t tiles = hw_layer_tiles(w, h);
    int16_t *const tops = tile, *const kinds = tile + tiles;      /* of each square: one past its highest layer, and that layer's kind */
    int base = 0, top = 0;                                        /* the lowest layer allowed, and one past the highest used */
    memset(tile, 0, 2 * tiles * sizeof *tile);
    for (int i = 0; i < n; i++) {
        const int kind = s[i].kind;
        if (top >= 32000) return 0;
        if (barrier >> kind & 1) { layer[i] = (uint32_t)top; base = ++top; continue; }
        int x0, x1, y0, y1;
        hw_layer_span((s[i].box[0] + 1.0) * 0.5 * w, (s[i].box[2] + 1.0) * 0.5 * w, w, &x0, &x1);
        hw_layer_span((1.0 - s[i].box[3]) * 0.5 * h, (1.0 - s[i].box[1]) * 0.5 * h, h, &y0, &y1);
        const int own = alone >> kind & 1 ? -1 : kind, wide = x1 - x0 + 1;
        int at = base;
#if defined(__SSE2__) || defined(_M_X64)
        const __m128i vown = _mm_set1_epi16((short)own), vkind = _mm_set1_epi16((short)kind);
        __m128i vat = _mm_set1_epi16((short)base);
#endif
        for (int y = y0; y <= y1; y++) {
            const int16_t *t = tops + (size_t)y * across + x0, *k = kinds + (size_t)y * across + x0;
            int x = 0;
#if defined(__SSE2__) || defined(_M_X64)
            for (; x + 8 <= wide; x += 8)
                vat = _mm_max_epi16(vat, _mm_add_epi16(_mm_loadu_si128((const __m128i *)(t + x)), _mm_cmpeq_epi16(_mm_loadu_si128((const __m128i *)(k + x)), vown)));
#endif
            for (; x < wide; x++) { const int need = t[x] - (k[x] == own); if (need > at) at = need; }
        }
#if defined(__SSE2__) || defined(_M_X64)
        { int16_t q[8]; _mm_storeu_si128((__m128i *)q, vat); for (int j = 0; j < 8; j++) if (q[j] > at) at = q[j]; }
        const __m128i vtop = _mm_set1_epi16((short)(at + 1));
#endif
        for (int y = y0; y <= y1; y++) {
            int16_t *t = tops + (size_t)y * across + x0, *k = kinds + (size_t)y * across + x0;
            int x = 0;
#if defined(__SSE2__) || defined(_M_X64)
            for (; x + 8 <= wide; x += 8) { _mm_storeu_si128((__m128i *)(t + x), vtop); _mm_storeu_si128((__m128i *)(k + x), vkind); }
#endif
            for (; x < wide; x++) { t[x] = (int16_t)(at + 1); k[x] = (int16_t)kind; }
        }
        layer[i] = (uint32_t)at;
        if (at + 1 > top) top = at + 1;
    }
    return top;
}
/* The batches joined: d gets them in drawing order (room for n), to[i] the first vertex of batch i in the new order of vertices. count: layers * HW_LAYER_KINDS words. Returns how many. */
static int hw_layers_join(const hw_seg_t *s, int n, int layers, const uint32_t *layer, size_t *count, hw_seg_t *d, size_t *to)
{
    const size_t keys = (size_t)layers * HW_LAYER_KINDS;
    memset(count, 0, keys * sizeof *count);
    for (int i = 0; i < n; i++) count[(size_t)layer[i] * HW_LAYER_KINDS + (size_t)s[i].kind] += s[i].count ? s[i].count : (size_t)1 << 48;     /* (a barrier has no vertices: marked, so that it is there) */
    size_t at = 0; int m = 0;
    for (size_t k = 0; k < keys; k++) {
        if (!count[k]) continue;
        const size_t c = count[k] & (((size_t)1 << 48) - 1);
        d[m] = (hw_seg_t){ at, c, (int)(k % HW_LAYER_KINDS), { 0, 0, 0, 0 } };
        if (!c) d[m].first = 0;
        m++;
        count[k] = at; at += c;
    }
    for (int i = 0; i < n; i++) { size_t *q = &count[(size_t)layer[i] * HW_LAYER_KINDS + (size_t)s[i].kind]; to[i] = *q; *q += s[i].count; }
    return m;
}
#endif
