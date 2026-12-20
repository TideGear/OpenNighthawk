/* map_marks.c - see map_marks.h. */
#include "map_marks.h"

#include "hud_state.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static uint16_t rd16(const machine_t *m, uint16_t seg, uint16_t off)
{
    const uint32_t a = ((uint32_t)seg << 4) + off;
    return (uint16_t)(m->mem[a & 0xFFFFF] | m->mem[(a + 1) & 0xFFFFF] << 8);
}

static uint32_t rd32(const machine_t *m, uint16_t seg, uint16_t off)
{
    return rd16(m, seg, off) | (uint32_t)rd16(m, seg, (uint16_t)(off + 2)) << 16;
}

static int map_copy(const int32_t *v, int n, int from, int to)
{
    return n >= 10 && v[0] == from && v[1] == 74 && v[2] == 110 && v[3] == to && v[4] == 74 && v[5] == 110 && v[6] == 77 && v[7] == 60;
}

/* The mark a library line belongs to. The library uses BP as scratch, so its caller's frame is found by the far return
 * into VGAME and the arguments above it: 881D is the point's line (087FD, called from 08880 by the marker 08625), 87FB the
 * projected line (087C1). 0: not a mark; 1: a mark (its line only, when q->MM_KIND is -1). */
static int source(const machine_t *m, int32_t *q)
{
    const uint16_t ss = m->cpu.seg[S_SS], ds = m->cpu.seg[S_DS], sp = m->cpu.r[R_SP];
    for (unsigned off = 0; off < 96; off += 2) {
        const uint16_t at = (uint16_t)(sp + off);
        const uint16_t ret = rd16(m, ss, at);
#define A(k_) rd16(m, ss, (uint16_t)(at + (k_)))
        if (ret == 0x881D && A(12) == 0 && A(14) == 0x13F && A(16) == 0 && A(18) == 0xC7 && A(24) == 0x8899) {
            const uint16_t point = A(36);
            if (point != 0x8686 && point != 0x869F && point != 0x86B2 && point != 0x86BD) return 0;
            const uint16_t f = A(34);                                        /* 08625's frame */
            const uint16_t caller = rd16(m, ss, (uint16_t)(f + 2)), cf = rd16(m, ss, f);
            if (caller == 0x8561 || caller == 0x539D) return 0;              /* part of the map from then on, not redrawn each step */
            const uint16_t x = rd16(m, ss, (uint16_t)(f + 4)), y = rd16(m, ss, (uint16_t)(f + 6));
            q[MM_KIND] = point == 0x8686 ? MAP_DOT : -1;                     /* the first of its points stands for all four */
            if (caller == 0x8746 && q[MM_KIND] >= 0) {
                q[MM_KIND] = MAP_ARC;                                      /* the warning's initial point, or an unjoined point */
                for (int k = 0; k < 3; k++) q[MM_CX + k] = (int32_t)rd16(m, ss, (uint16_t)(cf + 4 + 2 * k)) << 8;
            }
            q[MM_COLOUR] = rd16(m, ss, (uint16_t)(f + 8)) & 0xFF;
            q[MM_X0] = (int32_t)x << 8; q[MM_Y0] = (int32_t)y << 8;
            int index = 0;
            if (caller == 0x6272) {                                          /* an aircraft: its finer position */
                index = rd16(m, ss, (uint16_t)(cf + 0xFFDE));
                const uint16_t slot = (uint16_t)(0xC16A + 0x24 * index);
                const uint32_t ux = rd32(m, ds, (uint16_t)(slot + 8)), uy = rd32(m, ds, (uint16_t)(slot + 12));
                if ((uint16_t)(ux >> 5) == x && (uint16_t)(uy >> 5) == y) { q[MM_X0] = (int32_t)((ux & 0x1FFFFF) << 3); q[MM_Y0] = (int32_t)((uy & 0x1FFFFF) << 3); }
            } else if (caller == 0x707E) index = rd16(m, ss, (uint16_t)(cf + 0xFFE2));
            else if (caller == 0x8746) index = rd16(m, ss, (uint16_t)(cf - 6));
            q[MM_KEY] = (int32_t)caller << 12 | (index & 0xFFF);
            q[MM_X1] = rd16(m, ss, (uint16_t)(f + 0x0A)) ? 2 : 1;            /* cells a side */
            q[MM_Y1] = caller == 0x5214;
            return 1;
        }
        if (ret == 0x87FB && A(20) == 1 && (A(24) == 0x87BD || A(24) == 0x925C)) {
            const uint16_t f = A(22);
            q[MM_KIND] = A(24) == 0x87BD ? MAP_ARC : MAP_LEG;
            q[MM_KEY] = (int32_t)A(24) << 12 | (rd16(m, ss, (uint16_t)(f - (A(24) == 0x87BD ? 6 : 2))) & 0xFFF);
            for (int k = 0; k < 4; k++) q[MM_X0 + k] = (int32_t)A(26 + 2 * k) << 8;
            if (A(24) == 0x87BD) for (int k = 0; k < 3; k++) q[MM_CX + k] = (int32_t)rd16(m, ss, (uint16_t)(f + 4 + 2 * k)) << 8;
            return 1;
        }
#undef A
    }
    return 0;
}

/* The left display shows the tactical radar ([DF06] set, VGAME 81E8, F3), not the moving map: the game then draws no route
 * (0x09216), no plotted marks (0x08625), no warning arc or its marker (0x0518F skips 0x08719) and no player's arrow, though
 * it copies the same window to the display. Nothing is kept or shown for the map then: the last map picture's marks
 * would otherwise come back frozen over the radar (R119). */
static int tactical(const machine_t *m)
{
    return m && rd16(m, m->cpu.seg[S_DS], 0xDF06) != 0;
}

/* one of the game's two copies of the map window: page 2 to the work copy, the work copy to the display */
int map_marks_prim(map_marks *g, const machine_t *m, char kind, const int32_t *v, int n, int32_t out[8])
{
    if (kind == 'K' && n >= 1) g->pen = v[0] & 0xFF;
    if (kind == 'C' && (map_copy(v, n, 2, 1) || map_copy(v, n, 1, 0)) && tactical(m)) {
        g->work = 0; g->w[MW_COUNT] = 0; g->w[MW_COLOUR] = 0; g->arcs[MW_COUNT] = 0;
        return 0;
    }
    if (kind == 'C') {
        if (map_copy(v, n, 2, 1)) { g->work = v[9]; g->w[MW_COUNT] = 0; g->w[MW_COLOUR] = 0; }
        if (map_copy(v, n, 1, 0) && m && g->work == v[8]) {
            const uint16_t ds = m->cpu.seg[S_DS];
            g->arcs[MW_SEG] = g->w[MW_SEG] = v[9];
            g->w[MW_OX] = rd16(m, ds, 0x40B2); g->w[MW_OY] = rd16(m, ds, 0x40B4);
            g->arcs[MW_ZOOM] = g->w[MW_ZOOM] = m->mem[(((uint32_t)ds << 4) + 0x40AE) & 0xFFFFF];
            return 2;
        }
    }
    if (!g->work) return 0;
    if (kind == 'm' && n >= HUD_MAP_N) {
        hud_map a;
        if (!hud_map_load(v, n, &a)) return 0;
        g->w[MW_COLOUR] = 0;
        for (int k = 0; k < 16 && !g->w[MW_COLOUR]; k++) g->w[MW_COLOUR] = a.art[k];
        g->w[MW_X] = (int32_t)floor(a.c_x * 256 + 0.5); g->w[MW_Y] = (int32_t)floor(a.c_y * 256 + 0.5); g->w[MW_HDG] = a.hdg << 8;
        return 0;
    }
    if (kind != 'N' || n != 7 || !m) return 0;
    int32_t q[MM_N] = { 0 };
    if (!source(m, q)) return 0;
    int32_t *marks = v[5] == g->work ? g->w : NULL;
    if (q[MM_KIND] == MAP_ARC) {
        const int ox = v[6] % 320, oy = v[6] / 320;
        for (int k = 0; k < 4; k++)
            q[MM_X0 + k] = v[k] + (k & 1 ? oy : ox);
        if (v[5] == g->arcs[MW_SEG]) marks = g->arcs;
    }
    if (marks && q[MM_KIND] >= 0 && marks[MW_COUNT] < MAP_MARKS_MAX) {
        if (q[MM_KIND] == MAP_LEG || (q[MM_KIND] == MAP_ARC && (q[MM_KEY] >> 12) == 0x87BD)) q[MM_COLOUR] = g->pen;
        memcpy(marks + MW_HEAD + MM_N * marks[MW_COUNT]++, q, sizeof q);
    }
    memcpy(out, v, 7 * sizeof *v);
    out[7] = MAP_MARK_LINE_MAGIC;
    return 1;
}

int map_marks_copy_prim(const machine_t *m, char kind, const int32_t *v, int n, int32_t out[8])
{
    if (kind == 'C') return map_copy(v, n, 1, 0) && !tactical(m) ? 2 : 0;
    int32_t q[MM_N];
    if (kind != 'N' || n != 7 || !m || !source(m, q)) return 0;
    memcpy(out, v, 7 * sizeof *v);
    out[7] = MAP_MARK_LINE_MAGIC;
    return 1;
}

static int32_t mix(int32_t a, int32_t b, double w) { return (int32_t)floor(a + ((double)b - a) * w + 0.5); }

int map_marks_blend(const int32_t *s, int ns, const int32_t *o, int no, double w, int s_newer, int32_t *out)
{
    memcpy(out, s, (size_t)ns * sizeof *s);
    if (w == 0 || ns < MW_HEAD || no < MW_HEAD || s[MW_COUNT] < 0 || s[MW_COUNT] > MAP_MARKS_MAX || ns < MW_HEAD + MM_N * s[MW_COUNT] ||
        o[MW_COUNT] < 0 || o[MW_COUNT] > MAP_MARKS_MAX || no < MW_HEAD + MM_N * o[MW_COUNT]) return ns;
    const int32_t far = 8 << (10 - (s[MW_ZOOM] & 15 ? s[MW_ZOOM] & 15 : 1) + 8);      /* 8 cells: not the same thing any more */
#define NEAR(a_, b_) (abs((a_) - (b_)) <= far)
    if (s[MW_COLOUR] && o[MW_COLOUR] && NEAR(s[MW_X], o[MW_X]) && NEAR(s[MW_Y], o[MW_Y])) {
        out[MW_X] = mix(s[MW_X], o[MW_X], w);
        out[MW_Y] = mix(s[MW_Y], o[MW_Y], w);
        int32_t turn = (o[MW_HDG] - s[MW_HDG]) & 0xFFFFFF;
        if (turn >= 0x800000) turn -= 0x1000000;
        out[MW_HDG] = (int32_t)floor(s[MW_HDG] + turn * w + 0.5);
    }
    for (int k = 0; k < s[MW_COUNT]; k++) {
        const int32_t *a = s + MW_HEAD + MM_N * k, *b = NULL;
        int nth = 0;
        for (int j = 0; j < k; j++) nth += s[MW_HEAD + MM_N * j + MM_KEY] == a[MM_KEY];
        for (int j = 0; j < o[MW_COUNT] && !b; j++)
            if (o[MW_HEAD + MM_N * j + MM_KEY] == a[MM_KEY] && o[MW_HEAD + MM_N * j + MM_KIND] == a[MM_KIND] && !nth--) b = o + MW_HEAD + MM_N * j;
        if (!b) continue;
        int ok = 1;
        if (a[MM_KIND] == MAP_ARC)            /* the same segment in the same warning, with no map zoom jump */
            ok = s[MW_ZOOM] == o[MW_ZOOM] && a[MM_COLOUR] == b[MM_COLOUR] &&
                 NEAR(a[MM_CX], b[MM_CX]) && NEAR(a[MM_CY], b[MM_CY]) &&
                 (s_newer ? a[MM_R] >= b[MM_R] : b[MM_R] >= a[MM_R]);
        else ok = NEAR(a[MM_X0], b[MM_X0]) && NEAR(a[MM_Y0], b[MM_Y0]) && (a[MM_KIND] == MAP_DOT || (NEAR(a[MM_X1], b[MM_X1]) && NEAR(a[MM_Y1], b[MM_Y1])));
        if (!ok) continue;
        int32_t *d = out + MW_HEAD + MM_N * k;
        if (a[MM_KIND] == MAP_ARC) {
            if (w > 0) {
                d[MM_KIND] = MAP_ARC_BLEND;
                d[MM_CX] = b[MM_X0] | (b[MM_Y0] << 9);
                d[MM_CY] = b[MM_X1] | (b[MM_Y1] << 9);
                d[MM_R] = mix(0, 65536, w < 1 ? w : 1);
            }
            continue;
        }
        for (int c = MM_X0; c < MM_N; c++) if (a[MM_KIND] != MAP_DOT || c <= MM_Y0) d[c] = mix(a[c], b[c], w);
    }
#undef NEAR
    return ns;
}

void map_marks_screen(const int32_t *w, double x, double y, double *sx, double *sy)
{
    const double scale = (double)(1 << (10 - (w[MW_ZOOM] > 10 ? 10 : w[MW_ZOOM])));
    double dx = fmod(x - w[MW_OX] + 32768.0, 65536.0), dy = fmod(y - w[MW_OY] + 32768.0, 65536.0);
    if (dx < 0) dx += 65536.0;
    if (dy < 0) dy += 65536.0;
    *sx = (dx - 32768.0) / scale + 0x70;
    *sy = (dy - 32768.0) / scale * 0.75 + 0x8B;
}
