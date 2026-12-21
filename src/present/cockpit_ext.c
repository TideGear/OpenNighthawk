/* cockpit_ext.c - see cockpit_ext.h. */
#include "cockpit_ext.h"
#include "cockpit_patch.h"
#include "band_state.h"
#include "diagtag.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_M_X64) || defined(__SSE2__)
#include <emmintrin.h>
#define EXT_SSE2 1
#endif

typedef struct {
    int left, w;                  /* columns before the game's own; all columns */
    uint8_t core[64000];
    uint8_t *art;                 /* w x 200, or NULL: this view keeps the game's framing */
} ext_view;

static ext_view g_view[COCKPIT_VIEWS];
static volatile int g_on = 1;
static uint64_t g_generation;     /* a new one each time the wide picture is laid out again */

static struct {
    uint8_t *src, *tag;
    uint8_t *core;                /* 200 rows of the game's own part, 320n wide */
    size_t cap, core_cap;
    int view, n, tw, y0, y1;      /* what is laid out (n 0: nothing), and the rows that hold more than the art */
    uint64_t key;
    int valid;                    /* the last apply made a picture */
} g_pic;

/* ---- the .PIC decoder (the game's own: matched.c lzw_reset, pic_lzw_step, pic_rle_row) -------------------------------- */
typedef struct {
    const uint8_t *p;
    size_t size, at;
    unsigned buf, rem, width, mask, maxw, next, prev, sp;
    uint8_t first;
    uint16_t prefix[0x800];
    uint8_t suffix[0x800], stack[0x801];
    int bad;
} pic_reader;

static void pic_reset(pic_reader *r)
{
    r->width = 9; r->mask = 0x1FF; r->next = 0x100;
    memset(r->prefix, 0xFF, sizeof r->prefix);
    for (int i = 0; i < 0x100; i++) r->suffix[i] = (uint8_t)i;
}

static unsigned pic_byte(pic_reader *r)
{
    if (r->sp) return r->stack[--r->sp];
    unsigned bits = r->rem ? r->buf >> (16 - r->rem) : 0, have = r->rem;
    while (have < r->width) {
        if (r->at >= r->size) { r->bad = 1; return 0; }
        r->buf = r->p[r->at] | (r->at + 1 < r->size ? (unsigned)r->p[r->at + 1] << 8 : 0);
        r->at += 2;
        bits |= r->buf << have;
        have += 16;
    }
    r->rem = have - r->width;
    unsigned code = bits & r->mask, k = code;
    if (code >= r->next) { code = r->next; r->stack[r->sp++] = r->first; k = r->prev; }      /* the previous string and its first byte */
    while (r->prefix[k] != 0xFFFF) {
        if (r->sp >= sizeof r->stack) { r->bad = 1; return 0; }
        r->stack[r->sp++] = r->suffix[k];
        k = r->prefix[k];
    }
    r->first = r->suffix[k];
    r->suffix[r->next] = r->first;
    r->prefix[r->next] = (uint16_t)r->prev;
    if (++r->next > r->mask) { r->width++; r->mask = r->mask << 1 | 1; }
    if (r->width > r->maxw) pic_reset(r);
    r->prev = code;
    return r->first;
}

int cockpit_ext_decode(const uint8_t *file, size_t size, uint8_t out[64000])
{
    if (!file || size < 4) return 0;
    const int low = (int8_t)file[0];                             /* the longest code; negative: a byte a pixel, else two pixels a byte */
    pic_reader *r = (pic_reader *)calloc(1, sizeof *r);
    if (!r) return 0;
    r->p = file; r->size = size; r->at = 2;
    r->buf = file[0] | (unsigned)file[1] << 8; r->rem = 8;
    r->maxw = (unsigned)(low < 0 ? -low : low);
    if (r->maxw < 9 || r->maxw > 11) { free(r); return 0; }
    pic_reset(r);
    unsigned run = 0, last = 0;
    for (size_t i = 0; i < 64000 && !r->bad;) {
        unsigned b;
        if (run) { run--; b = last; }
        else if ((b = pic_byte(r)) != 0x90) last = b;
        else {
            const unsigned count = pic_byte(r);
            if (!count) last = b;
            else { run = (count - 2) & 0xFF; b = last; }
        }
        if (low < 0) out[i++] = (uint8_t)b;
        else { out[i++] = (uint8_t)(b & 15); out[i++] = (uint8_t)(b >> 4); }
    }
    const int ok = !r->bad;
    free(r);
    return ok;
}

/* ---- the views ------------------------------------------------------------------------------------------------------- */
int cockpit_ext_set(int view, const uint8_t core[64000], int left, int right, const uint8_t *runs, size_t size)
{
    if (view < 0 || view >= COCKPIT_VIEWS || left < 0 || right < 0) return 0;
    const int w = left + 320 + right;
    const size_t want = (size_t)(left + right) * 200;
    uint8_t *art = (uint8_t *)malloc((size_t)w * 200);
    if (!art) return 0;
    for (int y = 0; y < 200; y++) memcpy(art + (size_t)y * w + left, core + y * 320, 320);
    size_t at = 0;
    for (size_t k = 0; k + 1 < size; k += 2)
        for (int c = runs[k]; c > 0 && at < want; c--, at++) {
            const int y = (int)(at / (size_t)(left + right)), x = (int)(at % (size_t)(left + right));
            art[(size_t)y * w + (x < left ? x : x + 320)] = runs[k + 1];
        }
    if (at != want) { free(art); return 0; }
    free(g_view[view].art);
    g_view[view].art = art; g_view[view].left = left; g_view[view].w = w;
    memcpy(g_view[view].core, core, 64000);
    g_pic.n = 0;
    return 1;
}

static uint8_t *read_file(const char *dir, const char *name, size_t *size)
{
    char path[1100];
    FILE *f = NULL;
    for (int lower = 0; lower < 2 && !f; lower++) {
        const int at = snprintf(path, sizeof path, "%s/", dir);
        if (at < 0 || (size_t)at + strlen(name) >= sizeof path) return NULL;
        for (size_t k = 0; k <= strlen(name); k++) path[at + k] = (char)(lower && name[k] >= 'A' && name[k] <= 'Z' ? name[k] + 32 : name[k]);
        f = fopen(path, "rb");
    }
    if (!f) return NULL;
    uint8_t *b = (uint8_t *)malloc(65536);
    *size = b ? fread(b, 1, 65536, f) : 0;
    fclose(f);
    return b;
}

int cockpit_ext_load(const char *data_dir)
{
    int ready = 0;
    static uint8_t core[64000];
    for (int v = 0; v < COCKPIT_VIEWS; v++) {
        size_t size = 0;
        uint8_t *file = read_file(data_dir, COCKPIT_PATCH[v].file, &size);
        const char *why = "is missing";
        if (file) {
            why = "is not the picture the extended cockpit was made for";
            uint64_t h = 1469598103934665603ull;
            if (cockpit_ext_decode(file, size, core)) {
                for (int i = 0; i < 64000; i++) h = (h ^ core[i]) * 1099511628211ull;
                if (h == COCKPIT_PATCH[v].hash &&
                    cockpit_ext_set(v, core, COCKPIT_PATCH[v].left, COCKPIT_PATCH[v].right, COCKPIT_PATCH[v].runs, COCKPIT_PATCH[v].size)) { ready++; why = NULL; }
            }
            free(file);
        }
        if (why) fprintf(stderr, "[extended-cockpit] %s %s: that view keeps the original's framing\n", COCKPIT_PATCH[v].file, why);
    }
    return ready;
}

void cockpit_ext_enable(int on) { g_on = on != 0; }

/* Which side view the picture shows: at least three quarters of the art's opaque cells hold their own index (a message or a menu may cover some). */
static int recognise(int n, const uint8_t *src)
{
    const size_t w = (size_t)320 * n;
    for (int v = 0; v < COCKPIT_VIEWS; v++) {
        if (!g_view[v].art) continue;
        unsigned seen = 0, same = 0;
        for (int i = 3; i < 64000; i += 37) {
            const uint8_t c = g_view[v].core[i];
            if (!c) continue;
            seen++;
            same += src[((size_t)(i / 320) * n + n / 2) * w + (size_t)(i % 320) * n + n / 2] == c;
            if (seen == 64 && same < 16) break;                  /* another picture altogether */
        }
        if (seen > 64 && same * 4 >= seen * 3) return v;
    }
    return -1;
}

static int art_x(const ext_view *v, int view, int n, int tw)     /* where the art's first column lies on the canvas */
{
    return view == COCKPIT_LEFT ? 0 : view == COCKPIT_RIGHT ? tw - v->w * n : (tw - 320 * n) / 2 - v->left * n;
}

static void art_rows(const ext_view *v, int view, int n, int tw, int from, int to)
{
    const int x0 = art_x(v, view, n, tw);
    for (int y = from; y < to; y++) {
        uint8_t *s = g_pic.src + (size_t)y * tw, *t = g_pic.tag + (size_t)y * tw;
        if (y > from && y % n) { memcpy(s, s - tw, (size_t)tw); memcpy(t, t - tw, (size_t)tw); continue; }
        const uint8_t *a = v->art + (size_t)(y / n) * v->w;
        memset(s, 0, (size_t)tw);
        memset(t, DT_SPANPOLY_FINE, (size_t)tw);                 /* see-through: the scene's, whatever is or is not drawn there */
        for (int c = 0; c < v->w; c++) {
            if (!a[c]) continue;
            int lo = x0 + c * n, hi = lo + n;
            if (lo < 0) lo = 0;
            if (hi > tw) hi = tw;
            if (lo < hi) { memset(s + lo, a[c], (size_t)(hi - lo)); memset(t + lo, DT_BLIT_UNHELD, (size_t)(hi - lo)); }
        }
    }
}

static int layout(int view, int n, int tw)
{
    const ext_view *v = &g_view[view];
    const size_t need = (size_t)tw * 200 * n, need_core = (size_t)320 * n * 200;
    if (g_pic.cap < need) {
        free(g_pic.src); free(g_pic.tag);
        g_pic.src = (uint8_t *)malloc(need); g_pic.tag = (uint8_t *)malloc(need);
        g_pic.cap = g_pic.src && g_pic.tag ? need : 0;
    }
    if (g_pic.core_cap < need_core) { free(g_pic.core); g_pic.core = (uint8_t *)malloc(need_core); g_pic.core_cap = g_pic.core ? need_core : 0; }
    g_pic.n = 0;
    if (!g_pic.cap || !g_pic.core_cap) return 0;
    for (int y = 0; y < 200; y++)
        for (int x = 0; x < 320; x++) memset(g_pic.core + ((size_t)y * 320 + x) * n, v->core[y * 320 + x], (size_t)n);
    art_rows(v, view, n, tw, 0, 200 * n);
    g_pic.view = view; g_pic.n = n; g_pic.tw = tw; g_pic.y0 = g_pic.y1 = 0;
    g_pic.key = 1ull << 63 | ++g_generation;
    return 1;
}

/* The instrument the game writes on the art of a side view: the left console's ALTITUDE window (VGAME 0000:8181, only when [C0A6] is 42h:
 * the rectangle C4h, B9h, 1Eh x 5 is restored from the art's page and the digits are written in it). It belongs to the console, so it moves
 * with the art. No other side-view instrument is drawn after the art itself. */
enum { ALT_X = 0xC4, ALT_Y = 0xB9, ALT_W = 0x1E, ALT_H = 5 };

/* Does something else (a menu, a message) lie over the console there: do the art's cells round the window hold other pictures? */
static int altitude_covered(int n, const uint8_t *src, const uint8_t *core)
{
    unsigned other = 0, seen = 0;
    for (int y = ALT_Y - 1; y <= ALT_Y + ALT_H; y++)
        for (int x = ALT_X - 1; x <= ALT_X + ALT_W; x++) {
            if (y >= ALT_Y && y < ALT_Y + ALT_H && x >= ALT_X && x < ALT_X + ALT_W) { x = ALT_X + ALT_W - 1; continue; }
            seen++;
            other += src[((size_t)y * n + n / 2) * 320 * n + (size_t)x * n + n / 2] != core[y * 320 + x];
        }
    return other * 4 > seen;
}

static int scene_tag(uint8_t t) { return (t >= DT_MODEL_SOLID && t <= DT_SPAN_SHADE) || t == DT_BAND_STATE || t == DT_OUTLINE_FINE || t == DT_OUTLINE_COARSE; }

int cockpit_ext_apply(int n, const uint8_t *src, const uint8_t *tag, int tw, cockpit_ext_pic *out)
{
    g_pic.valid = 0;
    if (!g_on || n < 1 || !src || !tag || tw <= 320 * n) return 0;
    const int view = recognise(n, src);
    if (view < 0) return 0;
    if (g_pic.n != n || g_pic.tw != tw || g_pic.view != view) { if (!layout(view, n, tw)) return 0; }
    else if (g_pic.y1 > g_pic.y0) art_rows(&g_view[view], view, n, tw, g_pic.y0, g_pic.y1);
    g_pic.y0 = 200 * n; g_pic.y1 = 0;

    /* What the game drew besides the scene and the art (text, a menu, a blast's picture) keeps its place in the middle of the canvas. A
     * sprite the game draws before the art stays behind the art. */
    static int log_on = -1;
    if (log_on < 0) log_on = getenv("F117_COCKPIT_EXT_LOG") != NULL;
    unsigned kinds[256] = { 0 };
    int box[4] = { 1 << 30, 1 << 30, -1, -1 };                   /* what was drawn on the art itself, in the game's pixels (the log) */
    const int w = 320 * n, xoff = (tw - w) / 2;
    const int altitude = view == COCKPIT_LEFT && !altitude_covered(n, src, g_view[view].core);
    for (int y = 0; y < 200 * n; y++) {
        const uint8_t *s = src + (size_t)y * w, *t = tag + (size_t)y * w, *c = g_pic.core + (size_t)(y / n) * w;
        uint8_t *os = g_pic.src + (size_t)y * tw + xoff, *ot = g_pic.tag + (size_t)y * tw + xoff;
        int x = 0;
        while (x < w) {
#ifdef EXT_SSE2
            if (x + 16 <= w) {                                   /* 16 pixels that are all the scene's or the art's own */
                const __m128i vt = _mm_loadu_si128((const __m128i *)(t + x));
                const __m128i model = _mm_cmpeq_epi8(_mm_min_epu8(_mm_sub_epi8(vt, _mm_set1_epi8(DT_MODEL_SOLID)), _mm_set1_epi8(DT_SPAN_SHADE - DT_MODEL_SOLID)),
                                                     _mm_sub_epi8(vt, _mm_set1_epi8(DT_MODEL_SOLID)));
                const __m128i art = _mm_cmpeq_epi8(_mm_loadu_si128((const __m128i *)(s + x)), _mm_loadu_si128((const __m128i *)(c + x)));
                const __m128i band = _mm_cmpeq_epi8(vt, _mm_set1_epi8((char)DT_BAND_STATE));
                if (_mm_movemask_epi8(_mm_or_si128(_mm_or_si128(model, art), band)) == 0xFFFF) { x += 16; continue; }
            }
#endif
            const int end = x + 16 < w ? x + 16 : w;
            for (; x < end; x++) {
                if (s[x] == c[x] || scene_tag(t[x])) continue;
                if (altitude && y >= ALT_Y * n && y < (ALT_Y + ALT_H) * n && x >= ALT_X * n && x < (ALT_X + ALT_W) * n) continue;
                if (c[x] && t[x] == DT_BLIT_UNHELD) continue;    /* a piece of the front panel (its THRUST digits), redrawn as the view changes back: the panel is not in this view */
                if (!c[x] && (t[x] == DT_SPRITE || t[x] == DT_SPRITE_RLE) && ot[x] == DT_BLIT_UNHELD) continue;
                os[x] = s[x]; ot[x] = t[x];
                kinds[t[x]]++;
                if (c[x]) {
                    if (x / n < box[0]) box[0] = x / n;
                    if (y / n < box[1]) box[1] = y / n;
                    if (x / n > box[2]) box[2] = x / n;
                    if (y / n > box[3]) box[3] = y / n;
                }
                if (y < g_pic.y0) g_pic.y0 = y;
                g_pic.y1 = y + 1;
            }
        }
    }
    if (altitude) {
        const int at = art_x(&g_view[view], view, n, tw) + (g_view[view].left + ALT_X) * n, len = at + ALT_W * n <= tw ? ALT_W * n : tw - at;
        for (int y = ALT_Y * n; len > 0 && y < (ALT_Y + ALT_H) * n; y++) {
            memcpy(g_pic.src + (size_t)y * tw + at, src + (size_t)y * w + ALT_X * n, (size_t)len);
            memcpy(g_pic.tag + (size_t)y * tw + at, tag + (size_t)y * w + ALT_X * n, (size_t)len);
        }
        if (g_pic.y0 > ALT_Y * n) g_pic.y0 = ALT_Y * n;
        if (g_pic.y1 < (ALT_Y + ALT_H) * n) g_pic.y1 = (ALT_Y + ALT_H) * n;
    }
    if (g_pic.y1 <= g_pic.y0) g_pic.y0 = g_pic.y1 = 0;
    if (log_on) {
        static unsigned made, listed;
        unsigned others = 0;
        for (int k = 0; k < 256; k++) others += kinds[k];
        if (made++ % 60 == 0 || (others && listed++ < 200)) {
            fprintf(stderr, "[extended-cockpit] picture %u: %s, canvas %d x %d, art from column %d, kept from the game besides:", made, COCKPIT_PATCH[view].file, tw, 200 * n, art_x(&g_view[view], view, n, tw));
            for (int k = 0; k < 256; k++) if (kinds[k]) fprintf(stderr, " tag %d: %u;", k, kinds[k]);
            if (box[2] >= 0) fprintf(stderr, " on the art: %d,%d to %d,%d;", box[0], box[1], box[2], box[3]);
            fprintf(stderr, " altitude window %s\n", view != COCKPIT_LEFT ? "none" : altitude ? "moved" : "covered");
        }
    }
    g_pic.valid = 1;
    return cockpit_ext_is(g_pic.src, out);
}

int cockpit_ext_is(const uint8_t *src, cockpit_ext_pic *out)
{
    if (!g_pic.valid || !src || src != g_pic.src) return 0;
    *out = (cockpit_ext_pic){ g_pic.src, g_pic.tag, g_pic.tw, 200 * g_pic.n, g_pic.view, g_pic.key, g_pic.y0, g_pic.y1 };
    return 1;
}
