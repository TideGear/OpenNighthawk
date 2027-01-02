/* test_hw_vertex.c - hw_vertex.h: the line outline read from a table is the one the general hull gives, index for index, and the packed vertex loses nothing. */
#include "hw_vertex.h"
#include <math.h>
#include <stdio.h>

static uint64_t seed = 0x2545F4914F6CDD1Dull;
static double rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (double)(seed >> 11) / 9007199254740992.0; }
/* as unpack_vtx in hw.hlsl */
static float channel(uint32_t u) { float f; u = u ? u + (96u << 23) : 0; memcpy(&f, &u, 4); return f; }

int main(void)
{
    unsigned bad = 0, hexagons = 0;
    for (int n = 0; n < 4000000; n++) {
        static const double reach[] = { 4e-3, 0.1, 3, 400, 8000, 900000, 5e7 };
        const double r = reach[n % 7], h = 0.5 + (n % 3 ? rnd() * 4 : 0);
        double ax = (rnd() - 0.5) * 8000, ay = (rnd() - 0.5) * 5000, bx = ax + (rnd() - 0.5) * r, by = ay + (rnd() - 0.5) * r;
        if (n % 11 == 0) by = ay;
        if (n % 13 == 0) bx = ax;
        int A[16], B[16];
        const int na = hw_square_hull(ax, ay, bx, by, h, A), nb = hw_square_hull_general(ax, ay, bx, by, h, B);
        if (na == 6) hexagons++;
        int same = na == nb;
        for (int k = 0; same && k < na; k++) same = A[k] == B[k];
        if (!same && bad++ < 5) fprintf(stderr, "hull: (%.17g, %.17g) to (%.17g, %.17g), half width %g: %d corners, general %d\n", ax, ay, bx, by, h, na, nb);
    }
    for (int n = 0; n < 4000000; n++) {
        float in[3]; hw_vtx v = { 0 };
        for (int k = 0; k < 3; k++) in[k] = n < 256 ? (float)((double)n / 255.0) : (float)(n % 5 ? rnd() : rnd() * 0x1p-20 + 0x1p-30);
        const uint32_t idx = n % 257 == 256 ? 0xFFFFu : (uint32_t)(n % 257);
        hw_pack_band(&v, 0.25f, in, idx);
        const float out[3] = { channel(v.c & 0xFFFFFFFu), channel(v.c >> 28 | (v.own & 0xFFFFFFu) << 4), channel(v.own >> 24 | (v.tag & 0xFFFFFu) << 8) };
        if ((memcmp(in, out, sizeof in) || v.d != -0.25f || !hw_is_band(&v) || (v.tag >> 20 & 0x1FFu) != (idx == 0xFFFFu ? 256u : idx)) && bad++ < 10)
            fprintf(stderr, "band: %.9g %.9g %.9g index %u became %.9g %.9g %.9g index %u\n", in[0], in[1], in[2], idx, out[0], out[1], out[2], v.tag >> 20 & 0x1FFu);
    }
    /* a steep line's corner past the far plane, and its slopes, are not a band */
    for (int n = 0; n < 1000; n++) {
        const float slope = (float)-ldexp(1.0 + rnd(), n % 64);
        const hw_vtx line = { 0.1f, 0.2f, -5e-7f, hw_pack_colour(0x181818, 0xE0), hw_own_index(8u | 0xFFFFF000u, 0xE0), 0 };
        const hw_vtx info = { 0.1f, 0.2f, -5e-7f, hw_float_bits(slope), 8u | 0xFFFFF000u | HW_OWN_SLOPE, hw_float_bits(slope) };
        if ((hw_is_band(&line) || hw_is_band(&info)) && bad++ < 10) fprintf(stderr, "a line with slope %g is taken for a band\n", slope);
    }
    /* R189: a line corner's place across and along comes back as line_away in hw.hlsl reads it, is never 0 (none) and never a band's */
    for (int n = 0; n < 1000000; n++) {
        const double across = (rnd() - 0.5) * 2000.0, along = (rnd() - 0.5) * 15.9;
        const hw_vtx line = { 0.1f, 0.2f, n % 2 ? -5e-7f : 0.5f, 0, 8u, hw_line_away(across, along) };
        const double x = ((double)(line.tag >> 16) - 16384.0) / 16.0, y = ((double)(line.tag & 0xFFFFu) - 32768.0) / 4096.0;
        if ((!line.tag || hw_is_band(&line) || fabs(x - across) > 1.0 / 16.0 || fabs(y - along) > 1.0 / 4096.0) && bad++ < 10)
            fprintf(stderr, "a line's corner at %g across, %g along became %g, %g\n", across, along, x, y);
    }
    {
        static const double far_off[] = { -1e9, -5000.0, 5000.0, 1e9 };
        for (int k = 0; k < 4; k++) {
            const hw_vtx line = { 0.1f, 0.2f, -1.0f, 0, 8u, hw_line_away(far_off[k], far_off[k]) };
            if ((!line.tag || hw_is_band(&line)) && bad++ < 10) fprintf(stderr, "a line's corner %g off is taken for a band, or for none\n", far_off[k]);
        }
    }
    printf("hw_vertex: 4000000 outlines (%u hexagons) and 4000000 band colours, %u wrong\n", hexagons, bad);
    return bad != 0 || !hexagons;
}
