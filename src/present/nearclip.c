#include "nearclip.h"
#include <math.h>
#include <string.h>

/* The map camera's "1.0" in 1.15 fixed point, across and up (measured on the map's corners, and what its products give): across 7FFFh times 7FFFh, doubled, its high word; up -7FFFh
 * times 7FFFh, where the cut goes the other way. */
static const double ORTHO_ONE[2] = { 32766.0, 32768.0 };
#define ORTHO_SLACK 0.08              /* of a unit: what a model's corner, up to 1,024 units out, loses to a second such product (1/16), with room */

int present_ortho_project(const int32_t camera[3], int shift,
                          int32_t coarse[2], double fine[2])
{
    if (shift < 1 || shift > 31) return 0;
    for (int k = 0; k < 2; k++) {
        const int hi = (int16_t)((uint32_t)camera[k] >> 16);
        /* The low-shift arm scales only the high word and wraps at 16 bits.
         * Keep those integer vertices rather than inventing low-word detail. */
        if (shift < 16) {
            coarse[k] = (int16_t)((uint16_t)hi << (16 - shift));
            fine[k] = coarse[k];
            continue;
        }
        const int bits = shift - 16, den = 1 << bits;
        int q = hi >= 0 ? hi / den : -((-hi + den - 1) / den);
        if (bits && ((uint16_t)hi & (1u << (bits - 1)))) q++;
        coarse[k] = q;
        fine[k] = camera[k] / (double)(1u << shift);
    }
    return 1;
}

/* D220, in Remastered only. Each corner of the moving map is a whole number of the map's units from the next: 13F1 draws every object without a turn, and its model's corners are
 * whole. The map's centre is a whole number of 1/64 km, a quarter of the largest pieces' unit. Two things blur that in the original. Its "1.0" is 7FFFh, so a corner comes out about
 * two units in 32,768 short. And at the two closest zooms (shift 0Eh and
 * 0Fh, 120A:08B8) it cuts the corner to a whole number first and only then enlarges it, by 4 or by 2, so it falls up to four pixels short, and the ground shows between the 128 km
 * pieces. Here the quarter is taken back and placed by the zoom alone, and neighbours meet. What is further from one than the short "1.0" explains is a turned part
 * (a ship's dish): it keeps its place, as does a corner that left the original's 16 bits. */
int present_ortho_exact(const int32_t camera[3], int shift, double fine[2])
{
    int32_t coarse[2];
    if (!present_ortho_project(camera, shift, coarse, fine)) return 0;
    for (int k = 0; k < 2; k++) {
        const double pixel = (double)(1u << shift), units = camera[k] / ORTHO_ONE[k], whole = floor(units * 4.0 + 0.5) / 4.0;
        if (shift < 16 && fabs(camera[k] / pixel) >= 32768.0) continue;
        fine[k] = fabs(units - whole) <= ORTHO_SLACK ? whole * 32768.0 / pixel : camera[k] / pixel;
    }
    return 1;
}

/* Wrap the guest's ADD/ADC plus one, then arithmetic-shift the 32-bit sum. */
static int32_t midpoint(int32_t a, int32_t b)
{
    const uint32_t sum = (uint32_t)a + (uint32_t)b + 1u;
    const int64_t signed_sum = sum & 0x80000000u ? (int64_t)sum - 0x100000000LL : sum;
    return (int32_t)(signed_sum >= 0 ? signed_sum / 2 : -((-signed_sum + 1) / 2));
}

int present_near_crossing(const int32_t front[3], const int32_t behind[3],
                          int32_t coarse[2], double fine[2])
{
    int32_t f[3], b[3];
    memcpy(f, front, sizeof f); memcpy(b, behind, sizeof b);
    for (int turn = 1; turn <= 64; turn++) {
        int32_t mid[3];
        for (int k = 0; k < 3; k++) mid[k] = midpoint(f[k], b[k]);
        const uint32_t hi = (uint32_t)mid[2] >> 16;
        if (hi <= 1) {
            for (int k = 0; k < 2; k++) {
                /* SAR by eight rounds toward negative infinity. */
                const int64_t v = mid[k];
                const int32_t shifted = (int32_t)(v >= 0 ? v / 256 : -((-v + 255) / 256));
                coarse[k] = shifted * 2;
                fine[k] = v / 128.0;
            }
            return turn;
        }
        /* The original tests DEC DX's sign, including the 8000h boundary. */
        memcpy(((hi - 1u) & 0x8000u) ? b : f, mid, sizeof mid);
    }
    return 0;
}
