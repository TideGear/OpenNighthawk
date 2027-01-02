/* hw_vertex.h - the hardware compositor's vertex (gpu_compose.c; unpacked by unpack_vtx in gpu/hw.hlsl) and the outline of a line drawn with square ends.
 * 24 bytes (40 before 15 December 2026): at the heaviest pictures 425,000 vertices are built, copied and uploaded for each one. Nothing is rounded:
 *   flat colour:  c = palette index << 24 | RGB, own = the flags (HW_OWN_NO_INDEX: no palette index), tag = the owner or a light's centre
 *   shaded band:  d negated and the top three bits of tag set mark it (the sign alone does not: a steep line's corner can lie past the far plane, with a depth
 *                 below zero, and its tag is 0); c, own and the rest of tag hold the three colour channels (28 bits each: a float's whole fraction, 5 bits of exponent) and the index
 *   line slopes:  HW_OWN_SLOPE in own; c and tag hold the two slopes' bits */
#ifndef F117_HW_VERTEX_H
#define F117_HW_VERTEX_H
#include <stdint.h>
#include <string.h>

typedef struct { float x, y, d; uint32_t c, own, tag; } hw_vtx;
typedef struct { float x0, y0, d, x1, y1; uint32_t c, own, tag; } hw_point;      /* one light, drawn as an instance */
_Static_assert(sizeof(hw_vtx) == 24 && sizeof(hw_point) == 32, "the layouts hw.hlsl reads");
#define HW_OWN_NO_INDEX 0x100u       /* bits 8 to 11 of own are free: 0 to 7 are flags, 12 and up a stroke's object */
#define HW_OWN_SLOPE    0x200u
#define HW_TAG_BAND     0xE0000000u

static inline uint32_t hw_pack_colour(uint32_t rgb, uint32_t idx) { return (rgb & 0xFFFFFFu) | (idx & 255u) << 24; }
static inline uint32_t hw_own_index(uint32_t own, uint32_t idx) { return idx == 0xFFFFu ? own | HW_OWN_NO_INDEX : own; }
static inline uint32_t hw_float_bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
/* a colour channel, 0 to 1: exact from 2^-30 up, below that zero */
static inline uint32_t hw_band_channel(float f)
{
    if (!(f > 0.0f)) return 0;
    const uint32_t u = hw_float_bits(f);
    return u < 97u << 23 ? 0 : u - (96u << 23);
}
static inline void hw_pack_band(hw_vtx *v, float d, const float rgb[3], uint32_t idx)
{
    const uint32_t r = hw_band_channel(rgb[0]), g = hw_band_channel(rgb[1]), b = hw_band_channel(rgb[2]);
    v->d = -d;
    v->c = r | g << 28;
    v->own = g >> 4 | b << 24;
    v->tag = b >> 8 | (idx == 0xFFFFu ? 256u : idx & 255u) << 20 | HW_TAG_BAND;
}

/* R189: where a line's corner is, for the pixel shader to find the line's middle (line_middle in hw.hlsl): how far across, in sixteenths of a pixel drawn from 4000h up in the
 * high half (never 0, never like a band), and how far along, -1 to 1 from one end to the other, in 1/4096 from 8000h up in the low half. Lines carry it in tag; so does the line
 * information (HW_OWN_SLOPE), which then has bit 4 of own set and no slopes: both are even over the line, so the shader reads the slopes off the depth. */
static inline uint32_t hw_line_away(double across, double along)
{
    const double v = across * 16.0 + 16384.5, w = along * 4096.0 + 32768.5;
    return (uint32_t)(v < 1.0 ? 1.0 : v > 32767.0 ? 32767.0 : v) << 16 | (uint32_t)(w < 0.0 ? 0.0 : w > 65535.0 ? 65535.0 : w);
}

static inline int hw_is_band(const hw_vtx *v) { return v->d < 0.0f && v->tag >= HW_TAG_BAND; }      /* a slope this steep (beyond -2^65) cannot be */

/* The outline of two equal upright squares of half width h around a and b, as indices of their corners (4 * end + (right) + 2 * (down)), in the order of
 * Andrew's monotone chain. hw_square_hull_general works for every case. hw_square_hull reads the hexagon from a table when the two centres are
 * apart on both axes by far more than rounding, and gives the same indices (tests/test_hw_vertex.c). Returns their number. */
static inline void hw_square_corner(double ax, double ay, double bx, double by, double h, int k, double *px, double *py)
{
    *px = (k & 4 ? bx : ax) + (k & 1 ? h : -h);
    *py = (k & 4 ? by : ay) + (k & 2 ? h : -h);
}
static inline int hw_square_hull_general(double ax, double ay, double bx, double by, double h, int H[16])
{
    double P[8][2];
    int idx[8], nh = 0;
    for (int k = 0; k < 8; k++) { hw_square_corner(ax, ay, bx, by, h, k, &P[k][0], &P[k][1]); idx[k] = k; }
    for (int q = 1; q < 8; q++) {
        const int v = idx[q]; int w = q - 1;
        while (w >= 0 && (P[idx[w]][0] > P[v][0] || (P[idx[w]][0] == P[v][0] && P[idx[w]][1] > P[v][1]))) { idx[w + 1] = idx[w]; w--; }
        idx[w + 1] = v;
    }
#define HW_TURN(a, b, c) ((P[b][0] - P[a][0]) * (P[c][1] - P[a][1]) - (P[b][1] - P[a][1]) * (P[c][0] - P[a][0]))
    for (int q = 0; q < 8; q++) { while (nh >= 2 && HW_TURN(H[nh - 2], H[nh - 1], idx[q]) <= 0) nh--; H[nh++] = idx[q]; }
    for (int q = 6, lo = nh + 1; q >= 0; q--) { while (nh >= lo && HW_TURN(H[nh - 2], H[nh - 1], idx[q]) <= 0) nh--; H[nh++] = idx[q]; }
#undef HW_TURN
    return nh - 1;                  /* the last point repeats the first */
}
static inline int hw_square_hull(double ax, double ay, double bx, double by, double h, int H[16])
{
    static const uint8_t table[4][6] = { { 0, 1, 5, 7, 6, 2 }, { 4, 0, 1, 3, 7, 6 }, { 0, 4, 5, 7, 3, 2 }, { 4, 5, 1, 3, 2, 6 } };    /* [b left of a] + 2 * [b above a] */
    const double dx = bx - ax, dy = by - ay, lim = 1e6;
    if ((dx > 1e-3 || dx < -1e-3) && (dy > 1e-3 || dy < -1e-3) && ax > -lim && ax < lim && ay > -lim && ay < lim && bx > -lim && bx < lim && by > -lim && by < lim && h >= 0.5 && h < lim) {
        const uint8_t *t = table[(dx < 0) + 2 * (dy < 0)];
        for (int k = 0; k < 6; k++) H[k] = t[k];
        return 6;
    }
    return hw_square_hull_general(ax, ay, bx, by, h, H);
}
#endif
