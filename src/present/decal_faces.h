/* Exact face geometry for decal visibility. Words are shared with strokes_x.hlsl:
 * four header words, 262144 face-list heads, then 26 words per triangle.
 * Scratch belongs to one compositor/CPU part, is reused across frames, and is
 * never shared while being written. Allocation failure disables the new rule. */
#ifndef F117_DECAL_FACES_H
#define F117_DECAL_FACES_H
#include "exact.h"
#include <stdlib.h>
#include <string.h>
#define DF_HEADS 262144u
#define DF_STRIDE 26u
#define DF_START (4u + DF_HEADS)
/* R182: with many faces of one owner (a patch of land in the distance has hundreds) df_index adds a second way in, by owner and rows, for lookups on the
 * target's own rows; entries are pairs (face, next entry) in the chain's own order, so a lookup gives the same answer. Not used by the GPU compositor. */
#define DF_ROWS 8                     /* rows of one index step */
typedef struct { uint32_t *words; size_t count, cap; int failed; uint32_t *row_heads; int32_t *row_entries; size_t row_cap; int indexed_rows; } decal_face_cache;
static inline int decal_faces_enabled(void) {
    const char *e = getenv("F117_DECAL_FACE");
    const char *x = getenv("F117_RASTER_EXACT");
    return !(e && e[0] == '0') && !(x && x[0] == '0');   /* on by default; F117_DECAL_FACE=0 or the float path turns it off */
}
static inline int df_reserve(decal_face_cache *c, size_t count) {
    if (c->failed) return 0;
    if (c->words && count <= c->cap) return 1;
    size_t cap = c->cap ? c->cap : 1024;
    while (cap < count) cap *= 2;
    if (cap > (SIZE_MAX / 4 - DF_START) / DF_STRIDE) { c->failed = 1; return 0; }
    void *p = realloc(c->words, (DF_START + cap * DF_STRIDE) * 4);
    if (!p) { c->failed = 1; return 0; }
    c->words = (uint32_t *)p; c->cap = cap; return 1;
}
static inline void df_reset(decal_face_cache *c) {
    c->failed = 0; c->count = 0; c->indexed_rows = 0;
    if (!df_reserve(c, 1)) return;
    c->words[0] = 0x52433843u; c->words[1] = 0;
    c->words[2] = DF_HEADS; c->words[3] = DF_STRIDE;
    memset(c->words + 4, 255, DF_HEADS * 4);
}
static inline int64_t df_i64(const uint32_t *p) { int64_t v; memcpy(&v, p, 8); return v; }
static inline uint64_t df_u64(const uint32_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }
static inline void df_free(decal_face_cache *c) { free(c->words); free(c->row_heads); free(c->row_entries); memset(c, 0, sizeof *c); }
/* check: look for the same face already listed (rows drawn in tiles meet a face more than once); without it a repeated face is kept twice, which changes no answer */
static inline void df_add_ex(decal_face_cache *c, uint32_t owner, const ex_tri *tri, const ex_planes *plane, int check) {
    if (c->failed || !c->words) return;
    uint32_t w[DF_STRIDE] = {0}; w[0] = owner;
    memcpy(w + 2, tri->q, 48); memcpy(w + 14, &tri->area, 8);
    memcpy(w + 16, &plane->ox, 8); memcpy(w + 18, &plane->oy, 8);
    memcpy(w + 20, &plane->base[0], 8); memcpy(w + 22, &plane->px[0], 8); memcpy(w + 24, &plane->py[0], 8);
    const uint32_t h = (owner * 2654435761u) & (DF_HEADS - 1);
    /* Tiled CPU row stages can encounter the same face more than once. */
    for (int32_t j = check ? (int32_t)c->words[4 + h] : -1; j >= 0;) {
        const uint32_t *r = c->words + DF_START + (size_t)j * DF_STRIDE;
        if (r[0] == owner && !memcmp(r + 2, w + 2, (DF_STRIDE - 2) * 4)) return;
        j = (int32_t)r[1];
    }
    if (c->count >= INT32_MAX || !df_reserve(c, c->count + 1)) { c->failed = 1; return; }
    w[1] = c->words[4 + h];
    memcpy(c->words + DF_START + c->count * DF_STRIDE, w, sizeof w);
    c->words[4 + h] = (uint32_t)c->count++; c->words[1] = (uint32_t)c->count;
}
static inline void df_add(decal_face_cache *c, uint32_t owner, const ex_tri *tri, const ex_planes *plane) { df_add_ex(c, owner, tri, plane, 1); }
static inline uint32_t df_row_hash(uint32_t owner, int step) { return ((owner + (uint32_t)step * 0x9E3779B1u) * 2654435761u) >> 14; }   /* DF_HEADS values */
/* After the last df_add: the index for rows 0 to rows - 1. Without memory for it the lookups walk the whole chain as before. */
static inline void df_index(decal_face_cache *c, int rows) {
    c->indexed_rows = 0;
    if (c->failed || !c->words || rows < 1) return;
    if (!c->row_heads && !(c->row_heads = (uint32_t *)malloc(DF_HEADS * 4))) return;
    memset(c->row_heads, 255, DF_HEADS * 4);
    size_t n = 0;
    for (size_t i = 0; i < c->count; i++) {
        const uint32_t *r = c->words + DF_START + i * DF_STRIDE;
        int64_t q[6]; memcpy(q, r + 2, sizeof q);
        int64_t lo = q[1], hi = q[1];
        for (int k = 3; k < 6; k += 2) { if (q[k] < lo) lo = q[k]; if (q[k] > hi) hi = q[k]; }
        lo = lo < 0 ? 0 : lo / 256 - 1; hi = hi < 0 ? -1 : hi / 256 + 1;          /* whole rows, one of room on each side */
        if (hi == -1) hi = 0;                                                     /* ends just above the target: its room reaches row 0 */
        if (lo < 0) lo = 0;
        if (hi > rows - 1) hi = rows - 1;
        for (int step = (int)(lo / DF_ROWS); lo <= hi && step <= (int)(hi / DF_ROWS); step++) {
            if (n >= c->row_cap) {
                const size_t cap = c->row_cap ? c->row_cap * 2 : 65536;
                void *p = cap < INT32_MAX ? realloc(c->row_entries, cap * 8) : NULL;
                if (!p) return;
                c->row_entries = (int32_t *)p; c->row_cap = cap;
            }
            const uint32_t h = df_row_hash(r[0], step);
            c->row_entries[2 * n] = (int32_t)i; c->row_entries[2 * n + 1] = (int32_t)c->row_heads[h];
            c->row_heads[h] = (uint32_t)n++;
        }
    }
    c->indexed_rows = rows;
}
/* The faces to look at for a point in row y, newest first: the next face number, or -1. *at starts at -2. */
static inline int32_t df_next(const decal_face_cache *c, uint32_t owner, int y, int32_t *at, int32_t last) {
    if (y < 0 || y >= c->indexed_rows) return last == -2 ? (int32_t)c->words[4 + ((owner * 2654435761u) & (DF_HEADS - 1))] : (int32_t)c->words[DF_START + (size_t)last * DF_STRIDE + 1];
    *at = *at == -2 ? (int32_t)c->row_heads[df_row_hash(owner, y / DF_ROWS)] : c->row_entries[2 * (size_t)*at + 1];
    return *at < 0 ? -1 : c->row_entries[2 * (size_t)*at];
}
static inline int df_known(const decal_face_cache *c, uint32_t owner) {
    for (int32_t j = (int32_t)c->words[4 + ((owner * 2654435761u) & (DF_HEADS - 1))]; j >= 0; j = (int32_t)c->words[DF_START + (size_t)j * DF_STRIDE + 1])
        if (c->words[DF_START + (size_t)j * DF_STRIDE] == owner) return 1;
    return 0;
}
static inline int df_contains(const decal_face_cache *c, uint32_t owner, double x, double y) {
    int found = 0; const double px = x * 256.0, py = y * 256.0;
    const int row = y >= 0 && y < c->indexed_rows ? (int)y : -1;
    int32_t at = -2;
    for (int32_t j = -2; (j = df_next(c, owner, row, &at, j)) >= 0;) {
        const uint32_t *r = c->words + DF_START + (size_t)j * DF_STRIDE;
        if (r[0] != owner) continue; found = 1;
        int64_t q[6]; memcpy(q, r + 2, sizeof q);
        const double e0 = (double)(q[2]-q[0])*(py-q[1])-(double)(q[3]-q[1])*(px-q[0]);
        const double e1 = (double)(q[4]-q[2])*(py-q[3])-(double)(q[5]-q[3])*(px-q[2]);
        const double e2 = (double)(q[0]-q[4])*(py-q[5])-(double)(q[1]-q[5])*(px-q[4]);
        if (df_i64(r + 14) > 0 ? (e0 >= 0 && e1 >= 0 && e2 >= 0) : (e0 <= 0 && e1 <= 0 && e2 <= 0)) return 1;
    }
    return !found && !(row >= 0 && df_known(c, owner));
}
static inline void df_gradient(const decal_face_cache *c, uint32_t owner, int x, int y, float depth, double *gx, double *gy) {
    double best = 1e100; *gx = *gy = 0;
    const int row = y;
    int32_t at = -2;
    for (int32_t j = -2; (j = df_next(c, owner, row, &at, j)) >= 0;) {
        const uint32_t *r = c->words + DF_START + (size_t)j * DF_STRIDE;
        if (r[0] != owner) continue;
        ex_tri tri; memcpy(tri.q, r + 2, 48); tri.area = df_i64(r + 14);
        if (!ex_covers(&tri, x, y)) continue;
        const uint64_t zq = df_u64(r+20) + df_u64(r+22)*(uint64_t)((int64_t)x-df_i64(r+16)) + df_u64(r+24)*(uint64_t)((int64_t)y-df_i64(r+18));
        const float z = (float)((double)(int64_t)zq * EX_INV_2_52);
        const double error = fabs((double)z - depth); if (error >= best) continue; best = error;
        *gx = (double)df_i64(r+22)*EX_INV_2_52; *gy = (double)df_i64(r+24)*EX_INV_2_52;
    }
}
#endif


