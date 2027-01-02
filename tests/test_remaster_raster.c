/* test_remaster_raster.c - the Remastered triangle fill: depth order does not depend on draw order, the near plane clips,
 * a wider frame adds columns without moving what was drawn, and positions are sub-pixel. */
#include "band_palette.h"
#include "remaster_raster.h"
#include "exact.h"
#include "decal_faces.h"
#include "remaster_eval.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define SETENV(k, v) _putenv_s(k, v)
#else
#define SETENV(k, v) setenv(k, v, 1)
#endif

#define CHECK(c) do { if (!(c)) { printf("line %d: %s\n", __LINE__, #c); return 1; } } while (0)

#define RED 0xFFFF0000u
#define GREEN 0xFF00FF00u
#define BLUE 0xFF0000FFu
#define BG 0xFF101010u

static remaster_target make(int w, int h)
{
    remaster_target t = { 0 };
    t.w = w; t.h = h;
    t.color = (uint32_t *)malloc((size_t)w * h * 4);
    t.inv_z = (float *)malloc((size_t)w * h * 4);
    t.cx = w / 2.0; t.cy = h / 2.0;
    t.sx = 256.0; t.sy = 256.0;
    t.near_z = 0x10000;
    remaster_clear(&t, BG);
    return t;
}

/* a square facing the eye at depth z, half-width `half` pixels on screen, centred `dx` pixels right of the view's centre */
static void quad(remaster_v3 q[4], int32_t z, double half, double dx)
{
    const double k = (double)z / 256.0;               /* x per pixel at this depth */
    q[0] = (remaster_v3){ (int32_t)((dx - half) * k), (int32_t)(-half * k), z };
    q[1] = (remaster_v3){ (int32_t)((dx + half) * k), (int32_t)(-half * k), z };
    q[2] = (remaster_v3){ (int32_t)((dx + half) * k), (int32_t)(half * k), z };
    q[3] = (remaster_v3){ (int32_t)((dx - half) * k), (int32_t)(half * k), z };
}

/* R174: a round's streak is a whole game pixel near by, thins with distance and stops at the least width; with Far light size Original every line keeps its width. */
static int round_widths(void)
{
    CHECK(remaster_round_width(16.0, 16.0) == REMASTER_THICK_ONE);
    CHECK(remaster_round_width(32.0, 16.0) == REMASTER_THICK_ONE / 2);     /* twice as far, half as thick */
    CHECK(remaster_round_width(8.0, 16.0) == REMASTER_THICK_ONE * 2);      /* half as far, twice as thick */
    CHECK(remaster_round_width(0.0, 16.0) == REMASTER_THICK_ONE * 8 && remaster_round_width(-5.0, 16.0) == REMASTER_THICK_ONE * 8);
    CHECK(remaster_round_width(1e9, 16.0) == 1);
    CHECK(remaster_round_width(500.0, 0.0) == 0);                          /* turned off */
    unsigned last = REMASTER_THICK_ONE * 8;
    for (int d = 2; d < 600; d++) { const unsigned w = remaster_round_width(d, 16.0); CHECK(w && w <= last && w < 1u << 15); last = w; }
    remaster_prim p;
    memset(&p, 0, sizeof p);
    CHECK(remaster_far_width(&p, 0, 1, 10.8, 1) == 10.8);
    p.thin = REMASTER_THICK_ONE / 2;
    CHECK(fabs(remaster_far_width(&p, 0, 1, 10.8, 1) - 5.4) < 0.01 && remaster_far_width(&p, 0, 1, 1.0, 1) == 1.0 /* never under a screen pixel */ && remaster_far_width(&p, 0, 1, 10.8, 0) == 10.8);
    /* R185: a line with a reach of its own (an aircraft's lights, a parachute's cords) is whole as far as that, in map units, whatever units its model is in; then twice as far is half as wide */
    memset(&p, 0, sizeof p);
    p.reach = 12;
    for (int shift = -6; shift <= 8; shift += 2) {
        const double unit = 8192.0 * ldexp(1.0, shift);            /* of z in a map unit */
        p.inv_depth_scale = ldexp(1.0, shift);
        for (int d = 1; d <= 1024 && d * unit * 1.5 < INT32_MAX; d *= 2) {
            p.v[0].z = (int32_t)(d * unit * 0.5); p.v[1].z = (int32_t)(d * unit * 1.5);       /* d away on the average */
            const double w = remaster_far_width(&p, 0, 1, 10.8, 1), want = d <= 12 ? 10.8 : fmax(10.8 * 12.0 / d, 1.0);
            CHECK(fabs(w - want) < 0.01);
            CHECK(remaster_far_width(&p, 0, 1, 10.8, 0) == 10.8);          /* Far light size Original */
        }
    }
    /* the scenery's own rule is the same in these units: ring 1 drawn four levels coarser is whole to 256 of them */
    memset(&p, 0, sizeof p);
    p.shrink = 6; p.inv_depth_scale = 1.0; p.v[0].z = p.v[1].z = 512 * 8192;
    const double ring = remaster_far_width(&p, 0, 1, 10.8, 1);
    p.reach = 256;
    CHECK(fabs(ring - 5.4) < 0.01 && fabs(ring - remaster_far_width(&p, 0, 1, 10.8, 1)) < 0.01);
    return 0;
}

static uint32_t g_seed = 12345;
static int rnd(int lo, int hi) { g_seed = g_seed * 1664525u + 1013904223u; return lo + (int)((g_seed >> 8) % (unsigned)(hi - lo + 1)); }

/* R182: a row's covered pixels found by division are the ones the pixel test takes. */
static int rows_by_division(void)
{
    long covered = 0;
    for (int n = 0; n < 60000; n++) {
        const int far = n % 4 == 0, r = far ? 300000 : n % 4 == 1 ? 3 : 60;
        double v[6];
        for (int k = 0; k < 6; k++) v[k] = n % 3 == 0 ? rnd(-r, r) + 0.5 * rnd(0, 1) : rnd(-r * 256, r * 256) / 256.0 + rnd(0, 999) / 256000.0;
        if (n % 5 == 0) v[3] = v[1];                         /* a level edge */
        if (n % 7 == 0) v[4] = v[0];                         /* an upright one */
        ex_tri t;
        if (!ex_setup(&t, v[0], v[1], v[2], v[3], v[4], v[5])) continue;
        for (int y = -4; y < 30; y += far ? 7 : 1) {
            int xs = -20, xe = 40;
            const int any = ex_row(&t, y, &xs, &xe);
            for (int x = -20; x <= 40; x++) { const int in = ex_covers(&t, x, y); covered += in; CHECK(in == (any && x >= xs && x <= xe)); }
        }
    }
    CHECK(covered > 100000);
    return 0;
}

typedef struct { remaster_v3 v[4]; uint32_t owner, colour; int line; } shape;
static void draw_shapes(remaster_target *t, const shape *s, int n, int lines, int part, int parts)
{
    for (int i = 0; i < n; i++) {
        if (s[i].line != lines || (part >= 0 && remaster_face_part(s[i].owner, parts) != part)) continue;
        t->paint_owner = s[i].owner; t->line_decal = lines; t->line_order = lines; t->line_bias = lines ? 1.0 : 0.0;
        if (lines) remaster_line(t, s[i].v[0], s[i].v[1], 2.5, s[i].colour);
        else remaster_polygon(t, s[i].v, 3 + (i & 1), s[i].colour);
    }
    t->paint_owner = 0; t->line_decal = t->line_order = 0;
}
/* R182: one list of faces shared by several workers, and a few rows at a time, give the picture one worker with a list of its own gives. */
static int shared_faces(void)
{
    enum { W = 96, H = 72, N = 90, PARTS = 3 };
    long lines_seen = 0;
    for (int round = 0; round < 60; round++) {
        shape s[N];
        for (int i = 0; i < N; i++) {
            const int32_t z = rnd(0x8000, 0x200000);
            for (int k = 0; k < 4; k++) s[i].v[k] = (remaster_v3){ (int32_t)((double)rnd(-70, 70) * z / 256), (int32_t)((double)rnd(-60, 60) * z / 256), z + rnd(-0x4000, 0x4000) };
            s[i].owner = (uint32_t)rnd(1, 6) << 12 | (uint32_t)rnd(0, 3) | (rnd(0, 9) == 0 ? 0x800u : 0);
            s[i].colour = 0xFF000000u | (uint32_t)rnd(1, 0xFFFFFF); s[i].line = i >= N / 2;
        }
        remaster_target t[2];
        decal_face_cache one = { 0 }, set[PARTS] = { { 0 } };
        for (int k = 0; k < 2; k++) {
            t[k] = make(W, H);
            t[k].owner = (uint32_t *)calloc(W * H, 4); t[k].stroke_z = (float *)calloc(W * H, 4); t[k].stroke_owner = (uint32_t *)calloc(W * H, 4);
            t[k].stroke_aux_x = (float *)calloc(W * H, 4); t[k].stroke_aux_y = (float *)calloc(W * H, 4);
        }
        void *previous = remaster_faces_use(&one);
        remaster_clear(&t[0], BG); draw_shapes(&t[0], s, N, 0, -1, 0);
        uint32_t *polygons = (uint32_t *)malloc(W * H * 4); memcpy(polygons, t[0].color, W * H * 4);
        draw_shapes(&t[0], s, N, 1, -1, 0);
        remaster_faces_use(previous);
        for (int p = 0; p < PARTS; p++) { remaster_faces_shared(set, PARTS, p, REMASTER_FACES_LIST); remaster_clear(&t[1], GREEN); draw_shapes(&t[1], s, N, 0, p, PARTS); }
        CHECK(t[1].color[0] == BG);                          /* listing draws nothing, not even the clear */
        remaster_faces_shared(set, PARTS, 0, REMASTER_FACES_READY);
        for (int stage = 0; stage < 2; stage++)
            for (int y = 0; y < H; y += 5) {
                t[1].y_lo = y; t[1].y_hi = y + 5 < H ? y + 5 : H;
                if (!stage) remaster_clear(&t[1], BG);
                draw_shapes(&t[1], s, N, stage, -1, 0);
            }
        remaster_faces_shared(NULL, 0, 0, REMASTER_FACES_OWN); remaster_faces_use(NULL);
        CHECK(one.count > 0 && one.count <= set[0].count + set[1].count + set[2].count);
        CHECK(!memcmp(t[0].color, t[1].color, W * H * 4) && !memcmp(t[0].inv_z, t[1].inv_z, W * H * 4) && !memcmp(t[0].owner, t[1].owner, W * H * 4));
        for (int i = 0; i < W * H; i++) lines_seen += t[0].color[i] != polygons[i];
        for (int k = 0; k < 2; k++) { free(t[k].color); free(t[k].inv_z); free(t[k].owner); free(t[k].stroke_z); free(t[k].stroke_owner); free(t[k].stroke_aux_x); free(t[k].stroke_aux_y); }
        free(polygons); df_free(&one); for (int p = 0; p < PARTS; p++) df_free(&set[p]);
    }
    CHECK(lines_seen > 1000);
    return 0;
}

/* R182: the index by rows finds what the whole chain finds, also for points off the target and owners without a face. */
static int faces_by_row(void)
{
    enum { ROWS = 90, FACES = 260 };
    long inside = 0;
    for (int round = 0; round < 12; round++) {
        decal_face_cache c[2] = { { 0 }, { 0 } };
        for (int k = 0; k < 2; k++) df_reset(&c[k]);
        for (int i = 0; i < FACES; i++) {
            const int r = i % 65 ? 9 : 400, x = rnd(-20, 120), y = rnd(-30, 120);
            ex_tri t; ex_planes p;
            if (!ex_setup(&t, x + rnd(0, 99) / 100.0, y + rnd(0, 99) / 100.0, x + rnd(-r, r), y + rnd(-r, r), x + rnd(-r, r), y + rnd(-r, r))) continue;
            const double v[EX_PLANES][3] = { { rnd(1, 90) * 1e-7, rnd(1, 90) * 1e-7, rnd(1, 90) * 1e-7 } };
            ex_planes_make(&p, &t, v);
            for (int k = 0; k < 2; k++) df_add(&c[k], 0x5000u + (uint32_t)(i & 3), &t, &p);
        }
        df_index(&c[1], ROWS);
        CHECK(c[1].indexed_rows == ROWS && c[0].indexed_rows == 0);
        for (int n = 0; n < 6000; n++) {
            const uint32_t owner = 0x5000u + (uint32_t)rnd(0, 4);
            const double x = rnd(-3000, 13000) / 100.0, y = n % 50 ? rnd(-1000, 10000) / 100.0 : rnd(-10, 100);
            const int in = df_contains(&c[0], owner, x, y);
            CHECK(in == df_contains(&c[1], owner, x, y)); inside += in;
            double g[4]; const float z = rnd(1, 90) * 1e-7f;
            df_gradient(&c[0], owner, (int)x, (int)y, z, &g[0], &g[1]); df_gradient(&c[1], owner, (int)x, (int)y, z, &g[2], &g[3]);
            CHECK(g[0] == g[2] && g[1] == g[3]);
        }
        for (int k = 0; k < 2; k++) df_free(&c[k]);
    }
    CHECK(inside > 20000 && inside < 60000);
    return 0;
}

/* R186: what stands in front of a line or a light hides it. An object 14 pixels to each side of the middle; a stroke through the middle from edge to edge, `behind` times as far
 * away, of the ground (bit 11) or of another object, as a line or as one point. Gives the colour in the middle; beside[0]: the line outside the object. */
static uint32_t stroke_near(double behind, uint32_t owner, int point, uint32_t *beside)
{
    remaster_target t = make(64, 48);
    t.owner = (uint32_t *)calloc(64 * 48, sizeof *t.owner);
    remaster_v3 wall[4]; quad(wall, 0x04000000, 14, 0);
    t.paint_owner = 0x1001; remaster_polygon(&t, wall, 4, RED);
    const int32_t z = (int32_t)(0x04000000 * behind), x = (int32_t)(30.0 * z / 256.0);
    t.paint_owner = owner; t.line_decal = 1; t.line_order = 1; t.line_bias = 1.0;
    remaster_line(&t, (remaster_v3){ point ? 0 : -x, 0, z }, (remaster_v3){ point ? 0 : x, 0, z }, 4.0, GREEN);
    const uint32_t middle = t.color[24 * 64 + 32];
    /* beside the object, half the line's width from its edge (column 18): the line goes on there, without a gap */
    if (beside) *beside = t.color[24 * 64 + 17];
    free(t.color); free(t.inv_z); free(t.owner);
    return middle;
}
static int hidden_lines(void)
{
    const uint32_t ground = 0x2800, other = 0x2001, own = 0x1002;
    uint32_t beside = 0;
    CHECK(stroke_near(1.01, ground, 0, &beside) == RED && beside == GREEN);      /* the runway's far edge behind a jet, 1% farther: it was drawn over the jet */
    CHECK(stroke_near(0.99, ground, 0, NULL) == RED && stroke_near(0.95, ground, 0, NULL) == GREEN);      /* the near edge: what stands on the ground covers it unless it is 3% in front */
    CHECK(stroke_near(1.01, other, 0, &beside) == RED && beside == GREEN);       /* another object's line */
    CHECK(stroke_near(0.999, other, 0, NULL) == GREEN);
    CHECK(stroke_near(1.01, ground, 1, NULL) == RED && stroke_near(0.999, ground, 1, NULL) == GREEN);     /* a runway light behind the jet, and one in front */
    CHECK(stroke_near(1.01, other, 1, NULL) == RED && stroke_near(0.999, other, 1, NULL) == GREEN);
    CHECK(stroke_near(1.005, own, 0, NULL) == GREEN && stroke_near(1.05, own, 0, NULL) == RED);           /* a marking on its own face keeps its allowance */
    return 0;
}
/* R189: a light (point) or line of the wall's own object, `behind` metres behind the wall `far` metres away, its middle at row `row`; the wall covers rows 10 to 37 and columns 18
 * to 45. Gives the colour at column 32 of `look`. inv: the depth scale of the model's detail level, 64 the nearest. sy: pixels a unit across, 3072 at 4K (the wall keeps its size). */
static uint32_t own_light(double far_off, double behind, double row, int look, int point, double inv, double sy, int up)
{
    remaster_target t = make(64, 48);
    t.owner = (uint32_t *)calloc(64 * 48, sizeof *t.owner);
    t.sx = t.sy = sy; t.inv_depth_scale = inv; t.up_code = up;
    const double unit = REMASTER_DEPTH_METRE * inv, z = far_off * unit, z2 = (far_off + behind) * unit, a = 14.0 * z / sy;
    const remaster_v3 wall[4] = { { (int32_t)-a, (int32_t)-a, (int32_t)z }, { (int32_t)a, (int32_t)-a, (int32_t)z }, { (int32_t)a, (int32_t)a, (int32_t)z }, { (int32_t)-a, (int32_t)a, (int32_t)z } };
    t.paint_owner = 0x1001; remaster_polygon(&t, wall, 4, RED);
    const int32_t y = (int32_t)lround((row - 24.0) * z2 / sy), x = point ? 0 : (int32_t)(10.0 * z2 / sy), x0 = (int32_t)lround(0.3 * z2 / sy);
    t.paint_owner = 0x1002; t.line_decal = 1; t.line_order = 1; t.line_bias = 1.0;
    remaster_line(&t, (remaster_v3){ x0 - x, y, (int32_t)z2 }, (remaster_v3){ x0 + x, y, (int32_t)z2 }, 4.0, GREEN);
    const uint32_t c = t.color[look * 64 + 32];
    free(t.color); free(t.inv_z); free(t.owner);
    return c;
}
static int own_surface(void)
{
    for (int point = 0; point < 2; point++) {
        /* on the wall, and a grid step or two behind it from rounding: shows; on the far side of a building 20 m deep: does not, where 1% of the distance (30 m) let it through */
        CHECK(own_light(3000, 0, 24, 24, point, 64, 3072, 0) == GREEN && own_light(3000, 2, 24, 24, point, 64, 3072, 0) == GREEN);
        CHECK(own_light(3000, 4, 24, 24, point, 64, 3072, 0) == RED && own_light(3000, 20, 24, 24, point, 64, 3072, 0) == RED);
        CHECK(own_light(5000, 9, 24, 24, point, 16, 3072, 0) == GREEN && own_light(5000, 20, 24, 24, point, 16, 3072, 0) == RED);      /* the next level's grid is 4 m */
        CHECK(own_light(100, 0.5, 24, 24, point, 64, 3072, 0) == GREEN && own_light(100, 2, 24, 24, point, 64, 3072, 0) == RED);        /* near by never more than 1%, as before */
        /* where a pixel covers 4 m and more the 1% is back, and on the coarsest levels it never left */
        CHECK(own_light(13000, 100, 24, 24, point, 16, 3072, 0) == GREEN && own_light(13000, 200, 24, 24, point, 16, 3072, 0) == RED);
        CHECK(own_light(3000, 20, 24, 24, point, 64, 256, 0) == GREEN && own_light(3000, 20, 24, 24, point, 4, 3072, 0) == GREEN);
    }
    /* a light at the foot of the far wall: its middle just below the near wall's lower edge (row 38) and just above: hidden both times; on the upper edge (row 10) the wall is below it: it shows */
    CHECK(own_light(3000, 20, 37.6, 36, 1, 64, 3072, 0) == RED && own_light(3000, 20, 38.4, 36, 1, 64, 3072, 0) == RED);
    CHECK(own_light(3000, 20, 9.6, 10, 1, 64, 3072, 0) == GREEN && own_light(3000, 0, 38.4, 37, 1, 64, 3072, 0) == GREEN);
    /* flying upside down, up is down */
    const int16_t level[9] = { 16384, 0, 0, 0, -16384, 0, 0, 0, 16384 }, over[9] = { 16384, 0, 0, 0, 16384, 0, 0, 0, 16384 }, side[9] = { 0, 0, 0, 16384, 0, 0, 0, 0, 0 };
    const int u = remaster_up_code(level), d = remaster_up_code(over), s = remaster_up_code(side);
    CHECK(remaster_up_x(u) == 0 && remaster_up_y(u) == -1 && remaster_up_x(d) == 0 && remaster_up_y(d) == 1 && remaster_up_x(s) == 1 && remaster_up_y(s) == 0);
    CHECK(remaster_up_x(0) == 0 && remaster_up_y(0) == -1);
    CHECK(own_light(3000, 20, 38.4, 36, 1, 64, 3072, d) == GREEN && own_light(3000, 20, 9.6, 10, 1, 64, 3072, d) == RED);
    return 0;
}

int main(void)
{
    if (hidden_lines() || own_surface()) return 1;
    if (faces_by_row()) return 1;
    if (round_widths() || rows_by_division() || shared_faces()) return 1;
    /* The same ground directly under a two-unit-high camera must cover
     * the bottom corners at every terrain detail, including wide margins.
     * A fixed native near plane leaves holes at the coarser levels. */
    for (int ring = 1; ring <= 4; ++ring) {
      for (int bank = -1; bank <= 1; ++bank) {
        const int scale = 1 << (2 * (4 - ring)), unit = 256 * scale;
        remaster_target t = make(128, 48);
        t.sx = t.sy = 32;
        t.inv_depth_scale = scale;
        t.near_z = remaster_ground_near_z(scale);
        remaster_v3 floor[4] = {
            {-1024*unit, 2*unit, -1024*unit}, {1024*unit, 2*unit, -1024*unit},
            {1024*unit, 2*unit, 4096*unit}, {-1024*unit, 2*unit, 4096*unit}
        };
        for (int k = 0; k < 4; ++k) {
            const double x = floor[k].x, y = floor[k].y, a = bank * 0.15;
            floor[k].x = (int32_t)llround(x*cos(a)-y*sin(a));
            floor[k].y = (int32_t)llround(x*sin(a)+y*cos(a));
        }
        CHECK(remaster_polygon(&t, floor, 4, GREEN) > 0);
        CHECK(t.color[47*128] == GREEN && t.color[48*128-1] == GREEN);
        CHECK(t.color[64] == BG);
        free(t.color); free(t.inv_z);
      }
    }
    /* 1. the nearer face wins in either order: the original's whole-object sort cannot promise this */
    for (int order = 0; order < 2; order++) {
        remaster_target t = make(64, 48);
        remaster_v3 far_q[4], near_q[4];
        quad(far_q, 0x08000000, 14, 0);
        quad(near_q, 0x02000000, 6, 0);
        if (order == 0) { remaster_polygon(&t, far_q, 4, RED); remaster_polygon(&t, near_q, 4, GREEN); }
        else { remaster_polygon(&t, near_q, 4, GREEN); remaster_polygon(&t, far_q, 4, RED); }
        CHECK(t.color[24 * 64 + 32] == GREEN);                 /* the middle: the near square */
        CHECK(t.color[24 * 64 + 32 + 10] == RED);              /* beyond the near square's edge: the far one */
        CHECK(t.color[2 * 64 + 2] == BG);                      /* outside both */
        free(t.color); free(t.inv_z);
    }
    /* a near face crossing a far one: depth decides each pixel, not whole objects (a far wall's edge over a near wall) */
    {
        remaster_target t = make(64, 48);
        remaster_v3 a[4], b[4];
        quad(a, 0x04000000, 12, -6);                           /* nearer, left */
        quad(b, 0x03000000, 12, 6);                            /* even nearer, right, overlapping a */
        remaster_polygon(&t, b, 4, BLUE);
        remaster_polygon(&t, a, 4, RED);
        CHECK(t.color[24 * 64 + 32 - 8] == RED);               /* only a covers here */
        CHECK(t.color[24 * 64 + 32 + 2] == BLUE);              /* both cover: b is nearer, though drawn first */
        free(t.color); free(t.inv_z);
    }
    /* 2. behind the eye: nothing; across the near plane: clipped, only the part in front is drawn */
    {
        remaster_target t = make(64, 48);
        const remaster_v3 behind[3] = { { 0, 0, -0x1000000 }, { 100, 0, -0x1000000 }, { 0, 100, -0x1000000 } };
        CHECK(remaster_polygon(&t, behind, 3, RED) == 0);
        const remaster_v3 across[3] = { { -0x100000, 0, 0x100000 }, { 0x100000, 0, 0x100000 }, { 0, 0x100000, -0x1000000 } };
        const long n = remaster_polygon(&t, across, 3, RED);
        CHECK(n > 0 && n < 64 * 48);
        free(t.color); free(t.inv_z);
    }
    /* 3. a wider frame adds columns and moves nothing: the same scene at 64 and 80 columns, the view's centre in the
     *    middle of each, agree on the columns the narrow one has (shifted by the 8 added on each side) */
    {
        remaster_target n = make(64, 48), w = make(80, 48);
        remaster_v3 a[4], b[4], c[4];
        quad(a, 0x06000000, 9, -7);
        quad(b, 0x03000000, 5, 4);
        quad(c, 0x0A000000, 30, 20);                           /* runs off the narrow frame, into the added columns */
        remaster_target *both[2] = { &n, &w };
        for (int i = 0; i < 2; i++) {
            remaster_polygon(both[i], c, 4, BLUE);
            remaster_polygon(both[i], a, 4, RED);
            remaster_polygon(both[i], b, 4, GREEN);
        }
        int same = 1, widened = 0;
        for (int y = 0; y < 48; y++) {
            for (int x = 0; x < 64; x++) same &= n.color[y * 64 + x] == w.color[y * 80 + x + 8];
            for (int x = 72; x < 80; x++) widened |= w.color[y * 80 + x] == BLUE;   /* the far square shows in the added columns */
        }
        CHECK(same);
        CHECK(widened);
        free(n.color); free(n.inv_z); free(w.color); free(w.inv_z);
    }
    /* 4. sub-pixel positions: a whole-pixel move shifts the picture by exactly that, a half-pixel move changes the
     *    coverage of the edge pixels (the original's whole-pixel positions cannot show either) */
    {
        const remaster_v3 tri[3] = { { 0, 0, 0x01000000 }, { 0x180000, 0, 0x01000000 }, { 0, 0x180000, 0x01000000 } };
        long count[3] = { 0, 0, 0 };
        uint32_t keep[2][48 * 64];
        const double shift[3] = { 0.0, 1.0, 0.5 };
        for (int s = 0; s < 3; s++) {
            remaster_target t = make(64, 48);
            t.cx += shift[s];
            count[s] = remaster_polygon(&t, tri, 3, RED);
            if (s < 2) memcpy(keep[s], t.color, sizeof keep[s]);
            if (s == 2) {
                int differs_from_both = 0;
                for (int i = 0; i < 64 * 48; i++) differs_from_both |= t.color[i] != keep[0][i] || t.color[i] != keep[1][i];
                CHECK(differs_from_both);
            }
            free(t.color); free(t.inv_z);
        }
        CHECK(count[0] == count[1]);                           /* a whole pixel over: the same pixels, moved */
        int moved = 1;
        for (int y = 0; y < 48; y++)
            for (int x = 1; x < 64; x++) moved &= keep[1][y * 64 + x] == keep[0][y * 64 + x - 1];
        CHECK(moved);
    }
    /* 5. lines: drawn with a width, hidden behind a nearer face, clipped at the near plane, a point is a square */
    {
        remaster_target t = make(64, 48);
        const remaster_v3 a = { -0x1000000, 0, 0x04000000 }, b = { 0x1000000, 0, 0x04000000 };    /* across the middle */
        const long n = remaster_line(&t, a, b, 3.0, RED);
        CHECK(n > 3 * 20);                                       /* a few pixels wide, some tens long */
        CHECK(t.color[24 * 64 + 32] == RED && t.color[10 * 64 + 32] == BG);
        remaster_v3 q[4];
        quad(q, 0x02000000, 8, 0);                               /* a nearer square covers the middle of the line */
        remaster_polygon(&t, q, 4, GREEN);
        CHECK(t.color[24 * 64 + 32] == GREEN && t.color[24 * 64 + 32 + 20] == RED);
        const remaster_v3 behind = { 0, 0, -0x1000000 };
        CHECK(remaster_line(&t, behind, behind, 3.0, BLUE) == 0);
        const remaster_v3 e = { 0x00A00000, -0x00500000, 0x08000000 };      /* the pixel 20 right of centre, 10 up: nothing nearer there */
        CHECK(remaster_line(&t, e, e, 4.0, BLUE) >= 12);         /* a point: a square of about 4 x 4 */
        free(t.color); free(t.inv_z);
    }
    /* 6. combining fills: AND turns the ground's palette index into the water's, OR sets bits, stipple blends, none moves depth */
    {
        uint32_t pal[256];
        for (int i = 0; i < 256; i++) pal[i] = 0xFF000000u | (uint32_t)i << 16 | (uint32_t)(255 - i) << 8;   /* colour from the index */
        remaster_target t = make(64, 48);
        t.index = (uint16_t *)malloc(64 * 48 * 2);
        t.palette = pal;
        remaster_clear(&t, BG);
        remaster_v3 q[4], r2[4];
        quad(q, 0x04000000, 14, 0);
        t.paint_index = 0x7C;                                    /* a ground-band colour */
        remaster_polygon(&t, q, 4, pal[0x7C]);
        const float z0 = t.inv_z[24 * 64 + 32];
        quad(r2, 0x03000000, 6, 0);                              /* a nearer square that ANDs with 6Fh */
        CHECK(remaster_polygon_logic(&t, r2, 4, REMASTER_AND, 0x6F) > 0);
        CHECK(t.index[24 * 64 + 32] == (0x7C & 0x6F) && t.color[24 * 64 + 32] == pal[0x7C & 0x6F]);   /* water: 6Ch */
        CHECK(t.color[24 * 64 + 32 + 10] == pal[0x7C] && t.index[24 * 64 + 32 + 10] == 0x7C);        /* outside the square */
        CHECK(t.inv_z[24 * 64 + 32] == z0);                      /* depth is left alone */
        CHECK(remaster_polygon_logic(&t, r2, 4, REMASTER_OR, 0x80) > 0 && t.index[24 * 64 + 32] == (0x7C & 0x6F) && t.color[24 * 64 + 32] == pal[0x7C & 0x6F]);   /* D226: the sea over it leaves shallow water alone */
        CHECK(band_palette_or(0x7C, 0x80) == 0xFC && band_palette_or(0xFC, 0x80) == 0xFC && band_palette_or(0xEC, 0x80) == 0xEC && band_palette_or(0x6C, 0x80) == 0x6C && band_palette_or(0x6C, 0x10) == 0x7C);
        CHECK(remaster_polygon_logic(&t, r2, 4, REMASTER_OR, 0x01) > 0 && t.index[24 * 64 + 32] == ((0x7C & 0x6F) | 0x01));
        {   const uint32_t o = t.color[24 * 64 + 34], p = pal[0x10], oc = t.color[24 * 64 + 32];  /* opacity 0 (the value's bits 8..15): the original's half */
            CHECK(remaster_polygon_logic(&t, r2, 4, REMASTER_STIPPLE, 0x10) > 0 && t.index[24 * 64 + 32] == REMASTER_NO_INDEX);
            CHECK(t.color[24 * 64 + 32] == (0xFF000000u | (((oc >> 16 & 255) + (p >> 16 & 255)) / 2) << 16 | (((oc >> 8 & 255) + (p >> 8 & 255)) / 2) << 8 | ((oc & 255) + (p & 255)) / 2));   /* once on the diagonal too */
            CHECK(t.color[24 * 64 + 34] == (0xFF000000u | (((o >> 16 & 255) + (p >> 16 & 255)) / 2) << 16 | (((o >> 8 & 255) + (p >> 8 & 255)) / 2) << 8 | ((o & 255) + (p & 255)) / 2));
        }
        {   /* R113: an opacity a/255 mixes (o (255 - a) + p a + 127) / 255 per channel, once even on the fan's diagonal (this pixel); 255 is the colour itself */
            const uint32_t o = t.color[24 * 64 + 32], p = pal[0x40];
            const unsigned a = 64;
            CHECK(remaster_polygon_logic(&t, r2, 4, REMASTER_STIPPLE, 0x40 | a << 8) > 0);
            CHECK(t.color[24 * 64 + 32] == (0xFF000000u | ((o >> 16 & 255) * (255 - a) + (p >> 16 & 255) * a + 127) / 255 << 16 |
                                            ((o >> 8 & 255) * (255 - a) + (p >> 8 & 255) * a + 127) / 255 << 8 | ((o & 255) * (255 - a) + (p & 255) * a + 127) / 255));
            CHECK(remaster_polygon_logic(&t, r2, 4, REMASTER_STIPPLE, 0x40 | 255u << 8) > 0 && t.color[24 * 64 + 32] == p);
            CHECK(t.inv_z[24 * 64 + 32] == z0);                  /* depth still left alone */
        }
        remaster_v3 far_q[4];
        quad(far_q, 0x08000000, 30, 0);                          /* behind the first square: an AND there does nothing */
        const uint32_t before = t.color[24 * 64 + 32 + 20];
        remaster_polygon_logic(&t, far_q, 4, REMASTER_AND, 0x0F);
        CHECK(t.color[24 * 64 + 32 + 20] == before);
        free(t.color); free(t.inv_z); free(t.index);
    }
    {   /* the fill draws exactly the pixels a brute-force test of every pixel of the bounding box would: random triangles,
         * thin diagonal slivers and partly off-screen ones included (the row spans only skip pixels that are certainly outside) */
        unsigned seed = 12345u;
        #define RND() (seed = seed * 1664525u + 1013904223u, (double)(seed >> 8) / 16777216.0)
        long compared = 0, bad = 0;
        for (int trial = 0; trial < 4000; trial++) {
            remaster_target t = make(96, 72);
            const int z = 0x00800000;                            /* a constant depth, so depth plays no part */
            double sx[3], sy[3];
            for (int k = 0; k < 3; k++) { sx[k] = RND() * 160.0 - 32.0; sy[k] = RND() * 120.0 - 24.0; }
            if (trial % 3 == 0) {                                /* a sliver: two vertices close together, the third far off */
                sx[1] = sx[0] + RND() * 2.0; sy[1] = sy[0] + RND() * 2.0;
            }
            remaster_v3 v[3];
            for (int k = 0; k < 3; k++) {
                const double kx = (double)z / 256.0;
                v[k] = (remaster_v3){ (int32_t)((sx[k] - t.cx) * kx), (int32_t)((sy[k] - t.cy) * kx), z };
            }
            remaster_polygon(&t, v, 3, RED);
            /* the reference, from the vertices as the fill sees them (truncated to the integers it was given) */
            double px[3], py[3];
            for (int k = 0; k < 3; k++) { px[k] = t.cx + t.sx * (double)v[k].x / z; py[k] = t.cy + t.sy * (double)v[k].y / z; }
            const double den = (py[1] - py[2]) * (px[0] - px[2]) + (px[2] - px[1]) * (py[0] - py[2]);
            /* exact mode (the default; F117_RASTER_EXACT=0 turns it off): the rule is the snapped-integer one of exact.h, so the reference is too */
            const char *ee = getenv("F117_RASTER_EXACT");
            const int exact = !(ee && *ee == '0');
            ex_tri et;
            const int et_ok = exact && ex_setup(&et, px[0], py[0], px[1], py[1], px[2], py[2]);
            for (int y = 0; y < t.h; y++)
                for (int x = 0; x < t.w; x++) {
                    int inside = 0;
                    if (exact) inside = et_ok && ex_covers(&et, x, y);
                    else if (fabs(den) >= 1e-12) {
                        const double cx = x + 0.5, cy = y + 0.5;
                        const double l1 = ((py[1] - py[2]) * (cx - px[2]) + (px[2] - px[1]) * (cy - py[2])) / den;
                        const double l2 = ((py[2] - py[0]) * (cx - px[2]) + (px[0] - px[2]) * (cy - py[2])) / den;
                        inside = !(l1 < 0 || l2 < 0 || 1.0 - l1 - l2 < 0);
                    }
                    const int drawn = t.color[(long)y * t.w + x] == RED;
                    compared++;
                    bad += inside != drawn;
                }
            free(t.color); free(t.inv_z);
        }
        #undef RND
        printf("fill vs brute force: %ld pixels compared, %ld differ\n", compared, bad);
        CHECK(bad == 0);
    }
    /* 3. the whole-line pass (line_slope): a light behind a flat wall stays hidden, a marking on a ground seen at a grazing angle shows */
    {
        remaster_target t = make(64, 48);
        remaster_v3 wall[4];
        quad(wall, 0x02000000, 14, 0);
        remaster_polygon(&t, wall, 4, RED);
        const remaster_v3 ground[4] = { { -0x300000, 0x40000, 0x300000 }, { 0x300000, 0x40000, 0x300000 }, { 0x300000, 0x40000, 0x4000000 }, { -0x300000, 0x40000, 0x4000000 } };
        remaster_polygon(&t, ground, 4, BLUE);
        const size_t px = (size_t)t.w * t.h;
        float *ref = (float *)malloc(px * 4);
        memcpy(ref, t.inv_z, px * 4);
        {   /* the old whole-line pass (a bias of 50, no slope) draws the same light through the wall: the defect, kept as the proof */
            uint32_t *c0 = (uint32_t *)malloc(px * 4); float *z0 = (float *)malloc(px * 4);
            memcpy(c0, t.color, px * 4); memcpy(z0, t.inv_z, px * 4);
            t.line_bias = 50.0; t.line_slope = 0.0;
            remaster_line(&t, (remaster_v3){ 0, 0, 0x03000000 }, (remaster_v3){ 0, 0, 0x03000000 }, 3.0, GREEN);
            CHECK(t.color[24 * 64 + 32] == GREEN);
            memcpy(t.color, c0, px * 4); memcpy(t.inv_z, z0, px * 4);
            free(c0); free(z0);
        }
        t.line_bias = 1.01; t.line_slope = 2.0; t.line_ref_z = ref;
        /* a light 1.5 times farther than the wall, behind its middle */
        remaster_line(&t, (remaster_v3){ 0, 0, 0x03000000 }, (remaster_v3){ 0, 0, 0x03000000 }, 3.0, GREEN);
        CHECK(t.color[24 * 64 + 32] == RED);
        /* a marking lying in the ground's plane, 1 pixel wide, across it at one depth */
        remaster_line(&t, (remaster_v3){ -0x100000, 0x40000, 0x800000 }, (remaster_v3){ 0x100000, 0x40000, 0x800000 }, 1.0, GREEN);
        int green = 0;
        for (int y = 0; y < t.h; y++) for (int x = 0; x < t.w; x++) green += t.color[y * 64 + x] == GREEN;
        CHECK(green >= 6);
        free(ref); free(t.color); free(t.inv_z);
    }
    /* 4. rows shared among workers: drawing the same scene in row bands (y_lo, y_hi) gives exactly the picture drawn whole */
    {
        remaster_target whole = make(64, 48), banded = make(64, 48);
        remaster_v3 far_q[4], near_q[4];
        quad(far_q, 0x08000000, 20, 3);
        quad(near_q, 0x03000000, 9, -6);
        const remaster_v3 slanted[4] = { { -0x300000, 0x40000, 0x300000 }, { 0x300000, 0x40000, 0x300000 }, { 0x300000, 0x40000, 0x4000000 }, { -0x300000, 0x40000, 0x4000000 } };
        const uint32_t cols[4] = { 0xFF204060u, 0xFF4060A0u, 0xFFA0C0E0u, 0xFF102030u };
        remaster_target *both[2] = { &whole, &banded };
        for (int k = 0; k < 2; k++) {
            const int bands = k == 0 ? 1 : 4;
            for (int b = 0; b < bands; b++) {
                remaster_target *t = both[k];
                t->y_lo = t->h * b / bands; t->y_hi = t->h * (b + 1) / bands;
                if (bands == 1) t->y_lo = t->y_hi = 0;
                remaster_clear(t, 0xFF000000u);
                remaster_polygon(t, far_q, 4, RED);
                remaster_polygon(t, near_q, 4, GREEN);
                remaster_polygon_shaded(t, far_q, cols, 4);
                remaster_polygon(t, slanted, 4, BLUE);
                remaster_line(t, (remaster_v3){ -0x400000, 0x20000, 0x1000000 }, (remaster_v3){ 0x400000, -0x10000, 0x2000000 }, 3.0, 0xFFFFFF00u);
            }
        }
        CHECK(!memcmp(whole.color, banded.color, (size_t)64 * 48 * 4) && !memcmp(whole.inv_z, banded.inv_z, (size_t)64 * 48 * 4));
        free(whole.color); free(whole.inv_z); free(banded.color); free(banded.inv_z);
    }
    /* Native coordinates from two terrain rings (or an aircraft's model scale)
     * cannot be compared directly. Keep their projection, compare world depth. */
    {
        remaster_target t = make(64, 48);
        remaster_v3 far_q[4], near_q[4];
        quad(far_q, 0x02000000, 14, 0);
        quad(near_q, 0x03000000, 8, 0);
        t.inv_depth_scale = 1.0;
        remaster_polygon(&t, far_q, 4, RED);
        t.inv_depth_scale = 2.0;
        remaster_polygon(&t, near_q, 4, GREEN);
        CHECK(t.color[24 * 64 + 32] == GREEN);
        t.inv_depth_scale = 1.0;
        remaster_polygon(&t, far_q, 4, RED);
        CHECK(t.color[24 * 64 + 32] == GREEN);
        /* A line at a smaller native z is still behind the nearer object. */
        t.line_bias = 1.0;
        remaster_line(&t, (remaster_v3){-0x100000, 0, 0x02000000},
                          (remaster_v3){0x100000, 0, 0x02000000}, 3.0, BLUE);
        CHECK(t.color[24 * 64 + 32] == GREEN);
        const uint32_t colors[4] = { RED, RED, RED, RED };
        remaster_polygon_shaded(&t, far_q, colors, 4);
        CHECK(t.color[24 * 64 + 32] == GREEN);
        t.inv_depth_scale = 4.0;
        remaster_line(&t, (remaster_v3){0, 0, 0x02000000},
                          (remaster_v3){0, 0, 0x02000000}, 3.0, BLUE);
        CHECK(t.color[24 * 64 + 32] == BLUE);
        free(t.color); free(t.inv_z);
    }
    /* A material face can contain both front and rear door edges. Sharing its
     * owner is not permission for a rear marking to shine through a hangar. */
    {
        remaster_target t = make(64, 48);
        t.owner = (uint32_t *)calloc(64 * 48, sizeof *t.owner);
        t.paint_owner = 0x1001;
        remaster_v3 wall[4];
        quad(wall, 0x02000000, 14, 0);
        remaster_polygon(&t, wall, 4, RED);
        t.line_decal = 1; t.line_order = 1; t.line_bias = 1.0;
        remaster_line(&t, (remaster_v3){-0x100000, 0, 0x04000000},
                          (remaster_v3){0x100000, 0, 0x04000000}, 3.0, GREEN);
        CHECK(t.color[24 * 64 + 32] == RED);
        remaster_line(&t, (remaster_v3){-0x100000, 0, 0x02000000},
                          (remaster_v3){0x100000, 0, 0x02000000}, 3.0, GREEN);
        CHECK(t.color[24 * 64 + 32] == GREEN);
        /* The rear stroke also stays hidden where its width extends below the
         * wall's raster coverage. A front stroke retains that same footprint. */
        t.line_decal = 0; t.line_order = 0;
        remaster_clear(&t, BG);
        remaster_polygon(&t, wall, 4, RED);
        t.line_decal = 1; t.line_order = 1;
        const int32_t far_y = (int32_t)(13.25 * 0x04000000 / 256.0);
        remaster_line(&t, (remaster_v3){-0x100000, far_y, 0x04000000},
                          (remaster_v3){0x100000, far_y, 0x04000000}, 4.0, GREEN);
        CHECK(t.color[38 * 64 + 32] == BG);
        remaster_line(&t, (remaster_v3){-0x100000, far_y / 2, 0x02000000},
                          (remaster_v3){0x100000, far_y / 2, 0x02000000}, 4.0, GREEN);
        CHECK(t.color[38 * 64 + 32] == GREEN);
        free(t.color); free(t.inv_z); free(t.owner);
    }
    /* Point decorations on a stroke stay visible independent of material order.
     * Depth still hides a light behind another object or a clearly nearer stroke. */
    {
        remaster_target t = make(64, 48);
        t.owner = (uint32_t *)calloc(64 * 48, sizeof *t.owner);
        t.stroke_z = (float *)calloc(64 * 48, sizeof *t.stroke_z);
        t.stroke_aux_x = (float *)calloc(64 * 48, sizeof *t.stroke_aux_x);
        t.stroke_aux_y = (float *)calloc(64 * 48, sizeof *t.stroke_aux_y);
        t.stroke_owner = (uint32_t *)calloc(64 * 48, sizeof *t.stroke_owner);
        const remaster_v3 light = { 0, 0, 0x02000000 };
        const remaster_v3 a = { -0x100000, 0, 0x02000000 }, b = { 0x100000, 0, 0x02000000 };
        const uint32_t cream = 0xFFFFFFAAu;
        /* A steep edge shares the light's vertex. Its finite-width sample can
         * be over 1% nearer than that endpoint; ownership plus the shared
         * endpoint, rather than a larger depth bias, preserves the light. */
        for (int reverse = 0; reverse < 2; ++reverse) {
            remaster_clear(&t, BG);
            memset(t.stroke_z, 0, 64 * 48 * sizeof *t.stroke_z);
            t.line_decal = 1; t.line_order = 1; t.line_bias = 1.0; t.paint_owner = 0x1001;
            if (!reverse) remaster_line(&t, light, light, 4.0, cream);
            remaster_line(&t, light, (remaster_v3){0x20000, 0, 0x01000000}, 2.0, RED);
            if (reverse) remaster_line(&t, light, light, 4.0, cream);
            CHECK(t.color[24 * 64 + 32] == cream);
        }
        for (int reverse = 0; reverse < 2; ++reverse) {
            remaster_clear(&t, BG);
            memset(t.stroke_z, 0, 64 * 48 * sizeof *t.stroke_z);
            t.line_decal = 1; t.line_order = 1; t.line_bias = 1.0; t.paint_owner = 0x1001;
            if (!reverse) remaster_line(&t, light, light, 4.0, cream);
            remaster_line(&t, a, b, 2.0, RED);
            if (reverse) remaster_line(&t, light, light, 4.0, cream);
            CHECK(t.color[24 * 64 + 32] == cream);
        }
        /* A crossing stroke from another object still compares at the
         * light centre, regardless of which object was painted first. */
        for (int reverse = 0; reverse < 2; ++reverse) {
            remaster_clear(&t, BG);
            memset(t.stroke_z, 0, 64 * 48 * sizeof *t.stroke_z);
            t.paint_owner = 0x1001;
            if (!reverse) remaster_line(&t, light, light, 4.0, cream);
            t.paint_owner = 0x2001;
            remaster_line(&t, (remaster_v3){a.x, 0, 0x03000000},
                          (remaster_v3){b.x, 0, 0x03000000}, 2.0, RED);
            t.paint_owner = 0x1001;
            if (reverse) remaster_line(&t, light, light, 4.0, cream);
            CHECK(t.color[24 * 64 + 32] == cream);
        }
        /* A same-object stroke sufficiently in front also wins. */
        memset(t.stroke_z, 0, 64 * 48 * sizeof *t.stroke_z);
        remaster_line(&t, light, light, 4.0, cream);
        remaster_line(&t, (remaster_v3){a.x, 0, 0x01000000}, (remaster_v3){b.x, 0, 0x01000000}, 2.0, GREEN);
        CHECK(t.color[24 * 64 + 32] == GREEN);
        /* Ordinary strokes retain their existing order at equal depth. */
        remaster_line(&t, (remaster_v3){a.x, 0, 0x01000000}, (remaster_v3){b.x, 0, 0x01000000}, 2.0, RED);
        CHECK(t.color[24 * 64 + 32] == RED);
        /* Opaque occluders still hide lights, including another face of the
         * same object. The point priority applies only after polygon culling. */
        for (int self = 0; self < 2; ++self) {
            t.line_decal = 0; t.line_order = 0; t.paint_owner = self ? 0x1001 : 0x2001;
            remaster_v3 wall[4]; quad(wall, 0x01000000, 12, 0);
            remaster_polygon(&t, wall, 4, BLUE);
            t.line_decal = 1; t.line_order = 1; t.paint_owner = 0x1001;
            remaster_line(&t, light, light, 4.0, cream);
            CHECK(t.color[24 * 64 + 32] == BLUE);
        }
        free(t.color); free(t.inv_z); free(t.owner); free(t.stroke_z); free(t.stroke_aux_x); free(t.stroke_aux_y); free(t.stroke_owner);
    }
    /* An attached light remains a whole billboard on a steep roof/fin through
     * sub-pixel camera motion. Per-pixel depth used to carve a moving stripe. */
    {
        remaster_target t = make(64, 48), reference = make(64, 48);
        t.owner = (uint32_t *)calloc(64 * 48, sizeof *t.owner);
        const remaster_v3 roof[4] = { {-0x300000,0x40000,0x300000}, {0x300000,0x40000,0x300000},
                                      {0x300000,0x40000,0x4000000}, {-0x300000,0x40000,0x4000000} };
        const remaster_v3 light = {0,0x40000,0x2000000};
        for (int phase = 0; phase < 16; ++phase) {
            t.cy = 24.0 + phase / 16.0;
            t.line_order = 0; t.line_decal = 0; t.paint_owner = 0x1001;
            remaster_clear(&t, BG);
            remaster_polygon(&t, roof, 4, RED);
            t.line_order = 1; t.line_decal = 1; t.line_bias = 1.0;
            remaster_line(&t, light, light, 4.0, GREEN);
            reference.cy = t.cy;
            remaster_clear(&reference, BG);
            remaster_line(&reference, light, light, 4.0, GREEN);
            for (int i = 0; i < 64 * 48; ++i)
                CHECK((t.color[i] == GREEN) == (reference.color[i] == GREEN));
            /* The same projection, but genuinely behind that roof. */
            remaster_clear(&t, BG);
            t.line_order = 0; t.line_decal = 0;
            remaster_polygon(&t, roof, 4, RED);
            t.line_order = 1; t.line_decal = 1;
            remaster_line(&t, (remaster_v3){0,0x80000,0x4000000}, (remaster_v3){0,0x80000,0x4000000}, 4.0, BLUE);
            for (int i = 0; i < 64 * 48; ++i) CHECK(t.color[i] != BLUE);
        }
        free(t.color); free(t.inv_z); free(t.owner); free(reference.color); free(reference.inv_z);
    }
    /* Finite strokes include their endpoint footprint, just like point
     * decorations. A short cross-stroke covers the shared pole endpoint
     * through sub-pixel motion rather than exposing a grey sliver there. */
    {
        remaster_target t = make(64, 48);
        t.line_order = 1; t.line_bias = 1.0;
        const remaster_v3 join = {0, 0, 0x02000000};
        const remaster_v3 pole = {0, 0x100000, 0x02000000};
        const remaster_v3 flag = {0x20000, 0, 0x02000000};
        for (int phase = 0; phase < 16; ++phase) {
            t.cx = 32.0 + phase / 16.0;
            t.cy = 24.0 + phase / 16.0;
            remaster_clear(&t, BG);
            remaster_line(&t, join, pole, 4.0, GREEN);
            remaster_line(&t, join, flag, 4.0, RED);
            for (int y = 0; y < 48; ++y)
                for (int x = 0; x < 64; ++x)
                    if (fabs(x + 0.5 - t.cx) < 1.9 && fabs(y + 0.5 - t.cy) < 1.9)
                        CHECK(t.color[y * 64 + x] == RED);
        }
        free(t.color); free(t.inv_z);
    }
    /* A ground plane under a low camera must reach the bottom of a tall
     * side margin. The model near plane used to cut it off inside the view. */
    {
        remaster_target t = make(64, 48);
        const remaster_v3 floor[4] = {{-0x100000,0x1000,-0x100000}, {0x100000,0x1000,-0x100000},
                                     {0x100000,0x1000,0x100000}, {-0x100000,0x1000,0x100000}};
        remaster_polygon(&t, floor, 4, BLUE);
        CHECK(t.color[47 * 64 + 32] == BG);
        t.near_z = 0x1000;
        remaster_polygon(&t, floor, 4, BLUE);
        CHECK(t.color[47 * 64 + 32] == BLUE);
        /* Coast tiles use a palette OR fill; it needs the same clipping. */
        uint32_t palette[256] = {0}; palette[128] = BLUE;
        t.palette = palette;
        t.index = (uint16_t *)calloc(64 * 48, sizeof *t.index);
        for (int low = 0; low < 2; ++low) {
            remaster_clear(&t, BG);
            memset(t.index, 0, 64 * 48 * sizeof *t.index);
            t.near_z = low ? 0x1000 : 0x10000;
            remaster_polygon_logic(&t, floor, 4, REMASTER_OR, 128);
            CHECK(t.color[47 * 64 + 32] == (low ? BLUE : BG));
        }
        free(t.index);
        free(t.color); free(t.inv_z);
    }
    puts("remaster raster passes");
    /* R38 face cache: dedupe, coverage lookup, size/allocation failure, and a recording pass that must not change the picture */
    {
        decal_face_cache c = { 0 };
        df_reset(&c);
        CHECK(!c.failed && c.words);
        ex_tri tri = { { 0, 0, 40 * 256, 0, 0, 40 * 256 }, 40LL * 40 * 256 * 256 };
        ex_planes pl = { 0 };
        df_add(&c, 0x1234u, &tri, &pl);
        df_add(&c, 0x1234u, &tri, &pl);                          /* tiled row stages meet the same face again */
        CHECK(c.count == 1);
        CHECK(df_contains(&c, 0x1234u, 5.0, 5.0));              /* inside the face */
        CHECK(!df_contains(&c, 0x1234u, 38.0, 38.0));           /* outside its triangle: the face cannot hide a line there */
        CHECK(df_contains(&c, 0x9999u, 5.0, 5.0));              /* an unknown owner never rejects */
        df_reset(&c);
        CHECK(c.count == 0 && !c.failed);                        /* reuse across frames */
        CHECK(!df_reserve(&c, (size_t)-1 / 8) && c.failed);      /* an impossible size fails cleanly and disables the rule */
        df_add(&c, 0x1234u, &tri, &pl);                          /* a failed cache ignores further faces */
        CHECK(c.count == 0);
        df_reset(&c);
        CHECK(!c.failed && c.count == 0);                        /* the next frame starts afresh */
        free(c.words);
    }
    {
        static uint32_t ref_px[64 * 48];
        decal_face_cache ctx = { 0 }, bad = { 0 };
        for (int pass = 0; pass < 3; pass++) {                   /* 0 off, 1 on with a caller context, 2 on with a failed cache */
            SETENV("F117_DECAL_FACE", pass ? "1" : "0");
            remaster_target t = make(64, 48);
            void *previous = pass ? remaster_faces_use(pass == 1 ? &ctx : &bad) : NULL;
            t.paint_owner = 0x3000;
            remaster_clear(&t, BG);
            if (pass == 2) bad.failed = 1;
            remaster_v3 q[4]; quad(q, 0x04000000, 12, 0);
            remaster_polygon(&t, q, 4, RED);
            if (pass == 0) memcpy(ref_px, t.color, sizeof ref_px);
            else CHECK(memcmp(ref_px, t.color, sizeof ref_px) == 0);
            if (pass == 1) CHECK(ctx.count > 0);                 /* the caller's context received the faces */
            if (pass) remaster_faces_use(previous);
            free(t.color); free(t.inv_z);
        }
        free(ctx.words); free(bad.words);
        SETENV("F117_DECAL_FACE", "1"); SETENV("F117_RASTER_EXACT", "0");
        CHECK(!decal_faces_enabled());                           /* the float path never uses the new rule */
        SETENV("F117_RASTER_EXACT", "1"); CHECK(decal_faces_enabled());
        SETENV("F117_RASTER_EXACT", ""); SETENV("F117_DECAL_FACE", "0");
        CHECK(!decal_faces_enabled());                           /* 0 turns it off */
        SETENV("F117_DECAL_FACE", ""); CHECK(decal_faces_enabled());   /* unset or empty: on by default */
    }
    return 0;
}
