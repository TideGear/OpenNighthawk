/* R36: carry a quantised RGB position between band endpoints into another
 * palette ramp. Integer arithmetic shared with the compute shader. */
#ifndef F117_BAND_PALETTE_H
#define F117_BAND_PALETTE_H
#ifdef F117_BAND_HLSL
#define BP_UINT uint
#define BP_FN
#else
#include <stdbool.h>
#include <stdint.h>
#define BP_UINT uint32_t
#define BP_FN static inline
#endif
BP_FN BP_UINT band_palette_mean(BP_UINT a, BP_UINT b)
{
    return 0xFF000000u | (((((a >> 16) & 255u) + ((b >> 16) & 255u)) / 2u) << 16)
        | (((((a >> 8) & 255u) + ((b >> 8) & 255u)) / 2u) << 8)
        | (((a & 255u) + (b & 255u)) / 2u);
}
BP_FN BP_UINT band_palette_map(BP_UINT colour, BP_UINT lo, BP_UINT hi,
                              BP_UINT mapped_lo, BP_UINT mapped_hi)
{
    int numerator = 0, denominator = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        int a = (int)((lo >> shift) & 255u);
        int delta = (int)((hi >> shift) & 255u) - a;
        numerator += ((int)((colour >> shift) & 255u) - a) * delta;
        denominator += delta * delta;
    }
    if (denominator == 0) return mapped_lo;
    if (numerator < 0) numerator = 0;
    if (numerator > denominator) numerator = denominator;
    BP_UINT result = 0xFF000000u;
    for (int shift = 0; shift <= 16; shift += 8) {
        int a = (int)((mapped_lo >> shift) & 255u);
        int b = (int)((mapped_hi >> shift) & 255u);
        int channel = (a * (denominator - numerator) + b * numerator + denominator / 2) / denominator;
        result |= (BP_UINT)channel << shift;
    }
    return result;
}
/* Water is painted by moving the colours of the ground's stripes, 70h-7Fh, to another set of sixteen: F0h-FFh (OR 80h, deep), 60h-6Fh
 * (AND EFh, shallow), E0h-EFh (both). A pixel whose number moves between these sets keeps its place between two stripes (R36 for the
 * deep water, R148 for the others and for one fill over another). */
BP_FN bool band_palette_moves(BP_UINT from, BP_UINT to)
{
    return (from & to & 0x60u) == 0x60u && ((from ^ to) & 0x0Fu) == 0u;
}
/* A pixel's number after a logic fill that sets bits. The sea (80h) leaves shallow water as it is (D226): the game would make the greys of towns of it, E0h-EFh, and did so
 * wherever shallows reach into the next square and that square's sea is painted after them. */
BP_FN BP_UINT band_palette_or(BP_UINT from, BP_UINT value)
{
    return value == 0x80u && (from & 0xF0u) == 0x60u ? from : ((from | value) & 255u);
}
/* The colour after the move: prev, own and next are the old set's colours around number `index`, to_prev, to_own and to_next the new one's. */
BP_FN BP_UINT band_palette_move(BP_UINT colour, BP_UINT index,
    BP_UINT prev, BP_UINT own, BP_UINT next,
    BP_UINT to_prev, BP_UINT to_own, BP_UINT to_next)
{
    BP_UINT n = index & 15u;
    BP_UINT lo = n == 0u ? own : band_palette_mean(prev, own);
    BP_UINT hi = n == 15u ? own : band_palette_mean(own, next);
    BP_UINT to_lo = n == 0u ? to_own : band_palette_mean(to_prev, to_own);
    BP_UINT to_hi = n == 15u ? to_own : band_palette_mean(to_own, to_next);
    return band_palette_map(colour, lo, hi, to_lo, to_hi);
}
#undef BP_UINT
#undef BP_FN
#endif
