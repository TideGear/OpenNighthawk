/* sky_smooth.c - see sky_smooth.h. */
#include "sky_smooth.h"

#include <math.h>
#if defined(_M_X64) || defined(__SSE2__)
#include <emmintrin.h>
#define SKY_SSE2
#endif
#include <string.h>

static uint32_t mean(uint32_t a, uint32_t b)
{
    return 0xFF000000u | (((a >> 16 & 255) + (b >> 16 & 255)) / 2) << 16 | (((a >> 8 & 255) + (b >> 8 & 255)) / 2) << 8 | ((a & 255) + (b & 255)) / 2;
}
static uint64_t between(uint32_t a, uint32_t b, double t)
{
    uint64_t v = 0;
    for (int k = 0; k < 3; k++) {
        const double c = (a >> 8 * k & 255) + t * ((double)(b >> 8 * k & 255) - (double)(a >> 8 * k & 255));
        v |= (uint64_t)(c * 256 + 0.5) << 16 * k;
    }
    return v;
}

enum { PER_PIXEL = 32 };                                        /* table places to one of the game's pixels, at most */

int sky_smooth_make(sky_smooth *s, const sky_bands *b, const uint32_t pal[256], double scale, double rows)
{
    s->on = 0;
    if (!b || !b->valid || b->fine.n != BAND_QUADS || scale < 1 || rows < 1) return 0;
    /* across the stripes: square to the first edge that can be drawn */
    double nx = 0, ny = 0;
    for (int q = 0; q < BAND_QUADS && nx == 0 && ny == 0; q++) {
        const band_fquad *f = &b->fine.q[q];
        const double ex = f->x[1] - f->x[0], ey = f->y[1] - f->y[0], len = sqrt(ex * ex + ey * ey);
        if (f->valid && len > 1) { nx = -ey / len; ny = ex / len; }
    }
    if (nx == 0 && ny == 0) return 0;
    double lo = 1e9, hi = -1e9;
    for (int k = 0; k < 4; k++) {
        const double d = nx * (k & 1 ? b->xmax + 1 : -1) + ny * (k & 2 ? b->ymax + 1 : -1);
        if (d < lo) lo = d;
        if (d > hi) hi = d;
    }
    double per = PER_PIXEL;
    if ((hi - lo) * per + 2 > SKY_SMOOTH_ROOM) per = (SKY_SMOOTH_ROOM - 2) / (hi - lo);
    s->count = (int)((hi - lo) * per) + 2;
    for (int k = 0; k < SKY_KINDS; k++) memset(s->colour[k], 0, (size_t)s->count * sizeof s->colour[k][0]);
    for (int k = 0; k < 2; k++) { memset(s->low[k], 0xFF, (size_t)s->count); memset(s->high[k], 0, (size_t)s->count); }
    const int reach = (int)ceil(1.5 * per);
    for (int q = 0; q < BAND_QUADS; q++) {
        const band_fquad *f = &b->fine.q[q];
        if (!f->valid) continue;
        const double d0 = nx * f->x[0] + ny * f->y[0], d1 = nx * f->x[3] + ny * f->y[3];    /* the edge nearer the horizon, the farther */
        if (d0 == d1) continue;
        const int k = q % 16, land = f->colour >= 0x70 && f->colour <= 0x7F, first = q < 16 ? SKY_SKY : SKY_LAND, last = land ? SKY_SHALLOW : first;
        uint32_t c[SKY_KINDS][2];
        for (int n = first; n <= last; n++) {
            const int move = n == SKY_DEEP ? 0x80 : n == SKY_SHALLOW ? -0x10 : 0;       /* from the land's colour to the water's */
            const uint32_t own = pal[(f->colour + move) & 255];
            c[n][0] = k > 0 ? mean(pal[(b->fine.q[q - 1].colour + move) & 255], own) : own;
            c[n][1] = k < 15 ? mean(own, pal[(b->fine.q[q + 1].colour + move) & 255]) : own;
        }
        double from = ((d0 < d1 ? d0 : d1) - lo) * per, to = ((d0 < d1 ? d1 : d0) - lo) * per;
        if (to < -reach || from >= s->count + reach) continue;
        from = from < -reach ? -reach : floor(from);
        to = to > s->count + reach ? s->count + reach : floor(to);
        uint8_t *low = s->low[q / 16], *high = s->high[q / 16];
        const uint8_t number = (uint8_t)(f->colour & 15);
        for (int i = (int)from - reach; i <= (int)to + reach; i++) {        /* a place holds the colour at its middle */
            if (i < 0 || i >= s->count) continue;
            if (number < low[i]) low[i] = number;
            if (number > high[i]) high[i] = number;
            if ((i < (int)from || i > (int)to) && s->colour[first][i]) continue;       /* past its edges only where no other stripe is */
            double t = (lo + (i + 0.5) / per - d0) / (d1 - d0);
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            for (int n = first; n <= last; n++) s->colour[n][i] = between(c[n][0], c[n][1], t);
        }
    }
    /* A pixel's middle in the stripes' units, where a whole number is the middle of one of the game's pixels. */
    s->dx = (int32_t)floor(nx / scale * per * 65536 + 0.5);
    s->dy = (int32_t)floor(ny / rows * per * 65536 + 0.5);
    s->from = (int32_t)(((nx * (0.5 / scale - 0.5 - b->ox) + ny * (0.5 / rows - 0.5 - b->oy)) - lo) * per * 65536);
    s->x0 = (int)(b->ox * scale); s->y0 = (int)(b->oy * rows);
    s->x1 = (int)((b->ox + b->xmax + 1) * scale); s->y1 = (int)((b->oy + b->ymax + 1) * rows);
    s->on = 1;
    return 1;
}

/* The shaded triangles' 4 x 4 ordered noise (remaster_raster.c), so the rounding to 8 bits makes no steps: in 1/256 levels. */
static const uint8_t BAYER[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
static uint64_t noise(int x, int y) { return (uint64_t)(BAYER[(y & 3) * 4 + (x & 3)] * 16 + 8) * 0x000100010001u; }

/* n pixels from column x on, whose places start at `at`: all of them are in the table */
static void shaded(const uint64_t *table, int32_t at, int32_t dx, int x, int y, uint32_t *dst, int n)
{
    int k = 0;
#ifdef SKY_SSE2
    const __m128i n01 = _mm_set_epi64x((long long)noise(x + 1, y), (long long)noise(x, y)), n23 = _mm_set_epi64x((long long)noise(x + 3, y), (long long)noise(x + 2, y));
    const __m128i opaque = _mm_set1_epi32((int)0xFF000000u);
    for (; k + 4 <= n; k += 4, at += 4 * dx) {
        const __m128i a = _mm_unpacklo_epi64(_mm_loadl_epi64((const __m128i *)&table[at >> 16]), _mm_loadl_epi64((const __m128i *)&table[(at + dx) >> 16]));
        const __m128i b = _mm_unpacklo_epi64(_mm_loadl_epi64((const __m128i *)&table[(at + 2 * dx) >> 16]), _mm_loadl_epi64((const __m128i *)&table[(at + 3 * dx) >> 16]));
        const __m128i v = _mm_packus_epi16(_mm_srli_epi16(_mm_add_epi16(a, n01), 8), _mm_srli_epi16(_mm_add_epi16(b, n23), 8));
        _mm_storeu_si128((__m128i *)&dst[k], _mm_or_si128(v, opaque));
    }
#endif
    for (; k < n; k++, at += dx) {
        const uint64_t v = table[at >> 16] + noise(x + k, y);
        dst[k] = 0xFF000000u | (uint32_t)(v >> 24 & 0xFF0000) | (uint32_t)(v >> 16 & 0xFF00) | (uint32_t)(v >> 8 & 0xFF);
    }
}

/* how many pixels from x on have x's colour number, and its tag */
static int alike(const uint8_t *src, const uint8_t *tag, int x, int end)
{
    int k = x + 1;
#ifdef SKY_SSE2
    const __m128i c = _mm_set1_epi8((char)src[x]), t = _mm_set1_epi8((char)(tag ? tag[x] : 0));
    for (; k + 16 <= end; k += 16) {
        __m128i same = _mm_cmpeq_epi8(_mm_loadu_si128((const __m128i *)&src[k]), c);
        if (tag) same = _mm_and_si128(same, _mm_cmpeq_epi8(_mm_loadu_si128((const __m128i *)&tag[k]), t));
        if (_mm_movemask_epi8(same) != 0xFFFF) break;
    }
#endif
    while (k < end && src[k] == src[x] && (!tag || tag[k] == tag[x])) k++;
    return k - x;
}

void sky_smooth_row(const sky_smooth *s, int y, const uint8_t *src, const uint8_t *tag, const uint32_t pal[256], uint32_t *dst, int w)
{
    static const int8_t KIND[16] = { -1, -1, -1, -1, -1, -1, SKY_SHALLOW, SKY_LAND, SKY_SKY, -1, -1, -1, -1, -1, -1, SKY_DEEP };
    const int x0 = !s->on || y < s->y0 || y >= s->y1 ? w : s->x0 < w ? s->x0 : w, x1 = s->on && s->x1 < w ? s->x1 : w;
    for (int x = 0; x < x0; x++) dst[x] = pal[src[x]];
    for (int x = x0; x < x1;) {
        const int kind = KIND[src[x] >> 4], number = src[x] & 15, end = x + alike(src, tag, x, x1);
        int from = x, to = kind < 0 || (tag && kind < SKY_DEEP && tag[x] != DT_BAND_STATE) ? x : end;
        /* The places run one way along the row and the stripes one way over the places, so what is not to be shaded lies at the ends. */
        const uint8_t *low = s->low[kind != SKY_SKY], *high = s->high[kind != SKY_SKY];
        const uint64_t *table = s->colour[kind < 0 ? 0 : kind];
        const int32_t row = s->from + s->dy * y;
        const int by_number = !tag || kind >= SKY_DEEP;
#define SHADE(at) ((at) >= 0 && (at) >> 16 < s->count && table[(at) >> 16] && (!by_number || (number >= low[(at) >> 16] && number <= high[(at) >> 16])))
        while (from < to && !SHADE(row + s->dx * from)) from++;
        while (to > from && !SHADE(row + s->dx * (to - 1))) to--;
#undef SHADE
        const uint32_t plain = pal[src[x]];
        for (; x < from; x++) dst[x] = plain;
        if (to > x) { shaded(table, row + s->dx * x, s->dx, x, y, dst + x, to - x); x = to; }
        for (; x < end; x++) dst[x] = plain;
    }
    for (int x = x1 > x0 ? x1 : x0; x < w; x++) dst[x] = pal[src[x]];
}
