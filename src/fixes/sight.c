/* sight.c - lines of sight over the game's own map (sight.h).
 *
 * The map is four rings of square cells: 256, 64, 16 and 4 a side, each four
 * times as large as the one before. A cell names a tile, a tile is a list of
 * objects (7 bytes: x, y, z, type), and a type names a model. A mountain is an
 * object of the three coarser rings that stands on the ground, that the game
 * calls solid (class flag 80h) and not a building (20h), and whose model is a
 * closed body: a point is inside when it lies behind every one of its planes
 * (120A:0561). That is every type with the game's own mark for a mountain (10h)
 * and North Cape's 14 cliffs; clouds hang in the air. Nearly all are pyramids. */
#include "sight.h"

#include "../present/tls.h"
#include <stdlib.h>
#include <string.h>

enum {
    FINEST = 2, RINGS = 4, TILES = 32, TYPES = 128, PLANES_MAX = 10,
    TILE_COUNT = 0x061E, TILE_LIST = 0xE330,     /* a word each, 32 a ring, from ring 1 at +40h */
    TYPE_CLASS = 0x0960, TYPE_MODEL = 0x0510, LIBRARY = 0xB78A,
    MAP4 = 0xB03C, MAP3 = 0x9F98, MAP2 = 0x9D40,  /* 8 x 8 with a border of 2, 16 x 16, and 4 x 4 for each tile of MAP3 */
    SOLID = 0x80, BUILDING = 0x20,
    CELL = 4096                                  /* a cell's side in its own ring's units */
};
typedef struct { int32_t a, b, c, d; } plane;                      /* a x + b up + c south + d < 0 is inside */
typedef struct { int n; int32_t reach, top; plane p[PLANES_MAX]; } shape;
typedef struct { int32_t x, y, reach, top; int16_t type; int32_t unit; } mountain;   /* its foot is at height 0 */

static F117_TLS struct {
    uint64_t key;
    int built, n, room;
    mountain *list;
    shape shapes[TYPES];
} world;

static uint8_t rd8(const machine_t *m, uint16_t seg, uint32_t off)
{
    return m->mem[(((uint32_t)seg << 4) + (uint16_t)off) & 0xFFFFF];
}
static uint16_t rd16(const machine_t *m, uint16_t seg, uint32_t off)
{
    return (uint16_t)(rd8(m, seg, off) | rd8(m, seg, off + 1) << 8);
}
static int32_t rds(const machine_t *m, uint16_t seg, uint32_t off) { return (int16_t)rd16(m, seg, off); }

/* A type's body from its finest model; n stays 0 for anything that is not a closed body. */
static void read_shape(const machine_t *m, uint16_t ds, int type, shape *s)
{
    memset(s, 0, sizeof *s);
    if ((rd8(m, ds, TYPE_CLASS + type) & (SOLID | BUILDING)) != SOLID) return;
    const uint16_t word = rd16(m, ds, TYPE_MODEL + 2 * type);
    const uint16_t seg = rd16(m, ds, LIBRARY + 2 * ((word >> 8) & 0x7F));
    const int model = word & 0x7F;
    if (!seg || model >= rd16(m, seg, 0)) return;
    uint32_t at = rd16(m, seg, rd16(m, seg, 2 + 2 * model) + 2u) + 2u;       /* the first entry is the finest; its range word */
    const int parts = rds(m, seg, at), more = parts > 1 ? parts - 1 : 0;
    if (more > 15) return;
    at += 2 + 8 * more;                                                       /* each further part's angles and place */
    const int vertices = rds(m, seg, at), planes = abs(rds(m, seg, at + 2)), marked = rds(m, seg, at + 2) < 0;
    at += 4;
    if (planes < 4 || planes > PLANES_MAX || vertices < 4 || vertices > 256) return;
    for (int k = 0, guard = 0; k < planes; ) {
        const uint16_t w = rd16(m, seg, at);
        if (++guard > 64) return;
        if (w >> 8 == 0x80) { at += 2; continue; }                            /* the next planes belong to another part */
        if (w == 0x8100) { at += 4; continue; }
        s->p[k].a = (int16_t)w;
        s->p[k].b = rds(m, seg, at + 2);
        s->p[k].c = rds(m, seg, at + 4);
        s->p[k].d = (int32_t)(rd16(m, seg, at + 6) | (uint32_t)rd16(m, seg, at + 8) << 16);
        at += 10; k++;
    }
    for (int k = 0; k < planes; k++) at += 1u + rd8(m, seg, at);              /* what each plane shows */
    if (marked) at += 1u + 2 * planes;
    int64_t sum_x = 0, sum_z = 0;
    int32_t far_x = 0, far_z = 0, top = 0;
    for (int k = 0, guard = 0; k < vertices; ) {
        const uint16_t w = rd16(m, seg, at);
        if (++guard > 300) return;
        if (w >= 0x8000 && w < 0x8010) { at += 2; continue; }
        const int32_t x = (int16_t)w, up = rds(m, seg, at + 2), z = rds(m, seg, at + 4);
        sum_x += x; sum_z += z;
        if (abs(x) > far_x) far_x = abs(x);
        if (abs(z) > far_z) far_z = abs(z);
        if (up > top) top = up;
        at += 6; k++;
    }
    if (top < 32) return;
    /* closed: some point above its middle is inside, 2, 10 or 30 percent of the way up (all times 100 * vertices) */
    static const int percent[3] = { 2, 10, 30 };
    for (int i = 0; i < 3 && !s->n; i++) {
        int in = 1;
        for (int k = 0; k < planes && in; k++)
            in = 100 * (s->p[k].a * sum_x + s->p[k].c * sum_z) + (int64_t)s->p[k].b * top * percent[i] * vertices
               + (int64_t)s->p[k].d * 100 * vertices < 0;
        if (in) s->n = planes;
    }
    s->reach = far_x + far_z;                                                 /* never less than the true distance */
    s->top = top;
}

/* What the list was made from: the map, the tiles and the place of the models. */
static uint64_t world_key(const machine_t *m, uint16_t ds)
{
    uint64_t h = 14695981039346656037ull;
#define MIX(v) h = (h ^ (v)) * 1099511628211ull
    for (int i = 0; i < 256; i += 2) MIX(rd16(m, ds, MAP3 + i));
    for (int i = 0; i < 64; i += 2) MIX(rd16(m, ds, MAP4 + i));
    for (int i = 0; i < 2 * TILES * RINGS; i += 2) MIX(rd16(m, ds, TILE_COUNT + 2 * TILES + i) | (uint32_t)rd16(m, ds, TILE_LIST + 2 * TILES + i) << 16);
    for (int i = 0; i < 16; i += 2) MIX(rd16(m, ds, LIBRARY + i));
    MIX(ds);
#undef MIX
    return h;
}

static void world_build(const machine_t *m, uint16_t ds, uint64_t key)
{
    uint8_t map[2][64 * 64];
    world.n = 0; world.key = key; world.built = 1;
    for (int t = 0; t < TYPES; t++) read_shape(m, ds, t, &world.shapes[t]);
    uint8_t *above = map[0], *here = map[1];
    for (int ring = RINGS; ring >= FINEST; ring--) {
        const int side = 4 << 2 * (RINGS - ring), unit = 1 << 2 * (ring - 1);
        for (int y = 0; y < side; y++)
            for (int x = 0; x < side; x++)
                here[y * side + x] = ring == 4 ? rd8(m, ds, MAP4 + (x + 2) + 8 * (y + 2))
                    : ring == 3 ? rd8(m, ds, MAP3 + x + 16 * y)
                    : rd8(m, ds, MAP2 + 16 * above[(y >> 2) * (side >> 2) + (x >> 2)] + 4 * (y & 3) + (x & 3));
        for (int t = 0; t < TILES; t++) {
            const int count = rd16(m, ds, TILE_COUNT + 2 * (TILES * ring + t));
            const uint16_t list = rd16(m, ds, TILE_LIST + 2 * (TILES * ring + t));
            if (count > 512) continue;
            for (int i = 0; i < count; i++) {
                const int type = rd8(m, ds, list + 7u * i + 6) & 0x7F;
                const shape *s = &world.shapes[type];
                if (!s->n || rd16(m, ds, list + 7u * i + 4)) continue;
                const int32_t ox = rds(m, ds, list + 7u * i), oy = rds(m, ds, list + 7u * i + 2);
                for (int cell = 0; cell < side * side; cell++) {
                    if (here[cell] != t) continue;
                    if (world.n == world.room) {
                        const int room = world.room ? 2 * world.room : 2048;
                        mountain *more = realloc(world.list, (size_t)room * sizeof *more);
                        if (!more) return;
                        world.list = more; world.room = room;
                    }
                    mountain *w = &world.list[world.n++];
                    w->unit = unit; w->type = (int16_t)type;
                    w->x = ((cell % side) * CELL + CELL / 2 + ox) * unit;
                    w->y = ((cell / side) * CELL + CELL / 2 + oy) * unit;
                    w->reach = s->reach * unit;
                    w->top = s->top * unit;
                }
            }
        }
        uint8_t *swap = above; above = here; here = swap;
    }
}

static void world_ready(const machine_t *m, uint16_t ds)
{
    const uint64_t key = world_key(m, ds);
    if (!world.built || world.key != key) world_build(m, ds, key);
}

int sight_mountains(const machine_t *m, uint16_t ds) { world_ready(m, ds); return world.n; }

/* The part of the line inside the body, as fractions of its length: 1 if the line goes in at one place and out at another,
 * both between its ends. Whole numbers up to the one division, which every compiler rounds the same way. */
static int passes_through(const mountain *w, const shape *s, const sight_point *a, int64_t dx, int64_t dy, int64_t dz)
{
    double in = 0, out = 1;
    for (int k = 0; k < s->n; k++) {
        const plane *p = &s->p[k];
        const int64_t at = p->a * (int64_t)(a->x - w->x) - p->c * (int64_t)(a->y - w->y) + p->b * (int64_t)a->z + (int64_t)p->d * w->unit;
        const int64_t go = p->a * dx - p->c * dy + p->b * dz;
        if (!go) { if (at >= 0) return 0; continue; }
        const double t = -(double)at / (double)go;
        if (go > 0) { if (t < out) out = t; } else if (t > in) in = t;
        if (in >= out) return 0;
    }
    return in > 0 && out < 1;
}

int sight_blocked(const machine_t *m, uint16_t ds, const sight_point *a, const sight_point *b)
{
    world_ready(m, ds);
    const int32_t x0 = a->x < b->x ? a->x : b->x, x1 = a->x < b->x ? b->x : a->x;
    const int32_t y0 = a->y < b->y ? a->y : b->y, y1 = a->y < b->y ? b->y : a->y, low = a->z < b->z ? a->z : b->z;
    const int64_t dx = (int64_t)b->x - a->x, dy = (int64_t)b->y - a->y, dz = (int64_t)b->z - a->z;
    const int64_t length = llabs(dx) + llabs(dy);                             /* never less than the true length */
    for (int i = 0; i < world.n; i++) {
        const mountain *w = &world.list[i];
        if (w->top <= low || w->x + w->reach < x0 || w->x - w->reach > x1 || w->y + w->reach < y0 || w->y - w->reach > y1) continue;
        const int64_t side = dx * (w->y - a->y) - dy * (w->x - a->x);          /* the distance to the line, times its length */
        if (llabs(side) > length * w->reach) continue;
        if (passes_through(w, &world.shapes[w->type], a, dx, dy, dz)) return 1;
    }
    return 0;
}
