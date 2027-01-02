/* remaster_scene.c - from a model request to camera-space primitives (see remaster_scene.h). */
#include "remaster_scene.h"

#include "scene_mesh.h"
#include "tls.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN64
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#define CACHE_SIZE 1024
#define CACHED_VERTICES 16
#define PLATES_MAX 128              /* the player's jet has the most: 66 */

F117_TLS unsigned remaster_scene_dropped[3];   /* primitives left out: a vertex the game did not make (dots), (edges), a chain that is not one */

typedef struct {
    uint64_t bank;                  /* the bank's signature */
    uint16_t model, depth;
    scene_mesh *mesh;               /* NULL: a slot never used, or a model that would not decode (failed != 0) */
    int failed;
    int offsets_valid;
    int16_t offset_matrix[9];
    uint32_t offsets[CACHED_VERTICES][3];
    unsigned nplates; uint16_t plate[PLATES_MAX];   /* the polygon commands that draw one side of a flat part (find_plates), in rising order */
} cache_entry;

struct remaster_scene {
    cache_entry cache[CACHE_SIZE];
    uint16_t index[4096];           /* hash of (bank, model, level) -> cache slot + 1: a lookup is two probes, not a scan of the cache */
    unsigned next;                  /* the next slot to take when none matches */
    const uint8_t *sig_page; uint8_t sig_samples[40]; uint64_t sig;   /* the last bank page's signature, reused while its samples are unchanged */
    scene_pose pose;
    scene_geometry geometry;
    uint32_t serial;                /* the requests added, numbering each object of a frame (remaster_prim.owner) */
};

/* A busy scene's buffer reaches 35 MB. realloc grew it by moving it: 4 to 7 ms on the thread that happened to need it, in the middle of a flight, for each of the
 * copies' frames and each helper's (whichever first drew an unusually heavy share, so at a different place every run; measured 15 December 2026). Here each buffer
 * owns a stretch of address space (64 MB, about 490,000 primitives) and growing commits the next pages of it: nothing moves, and no memory is used
 * before it is written. A buffer that outgrows its stretch moves to one twice the size. */
#ifdef _WIN64
typedef struct { size_t reserved, committed; } prim_block;         /* at the start of the stretch; the primitives begin 64 bytes in */
enum { PRIM_HEAD = 64 };
remaster_prim *remaster_prim_realloc(remaster_prim *p, size_t count)
{
    const size_t step = 65536;
    if (count > (SIZE_MAX / 4) / sizeof(remaster_prim)) return NULL;
    const size_t need = (PRIM_HEAD + count * sizeof(remaster_prim) + step - 1) / step * step;
    prim_block *b = p ? (prim_block *)((uint8_t *)p - PRIM_HEAD) : NULL;
    if (b && need <= b->committed) return p;
    if (b && need <= b->reserved) {
        if (!VirtualAlloc((uint8_t *)b + b->committed, need - b->committed, MEM_COMMIT, PAGE_READWRITE)) return NULL;
        b->committed = need;
        return p;
    }
    size_t reserve = (size_t)64 << 20;
    while (reserve < need) reserve *= 2;
    prim_block *nb = (prim_block *)VirtualAlloc(NULL, reserve, MEM_RESERVE, PAGE_READWRITE);
    if (!nb) return NULL;
    if (!VirtualAlloc(nb, need, MEM_COMMIT, PAGE_READWRITE)) { VirtualFree(nb, 0, MEM_RELEASE); return NULL; }
    nb->reserved = reserve; nb->committed = need;
    if (b) { memcpy((uint8_t *)nb + PRIM_HEAD, p, b->committed - PRIM_HEAD); VirtualFree(b, 0, MEM_RELEASE); }
    return (remaster_prim *)((uint8_t *)nb + PRIM_HEAD);
}
void remaster_prim_free(remaster_prim *p) { if (p) VirtualFree((uint8_t *)p - PRIM_HEAD, 0, MEM_RELEASE); }
#else
remaster_prim *remaster_prim_realloc(remaster_prim *p, size_t count) { return (remaster_prim *)realloc(p, count * sizeof *p); }
void remaster_prim_free(remaster_prim *p) { free(p); }
#endif

void remaster_frame_clear(remaster_frame *f) { f->n = 0; f->nrun = 0; f->nplaced = 0; }
int remaster_frame_run_room(remaster_frame *f)
{
    if (f->nrun < f->run_cap) return 1;
    const int cap = f->run_cap ? f->run_cap * 2 : 64;
    remaster_run *q = (remaster_run *)realloc(f->run, (size_t)cap * sizeof *q);
    if (!q) return 0;
    f->run = q; f->run_cap = cap;
    return 1;
}

typedef struct { remaster_frame *f; int run, parts; } settle_job;
static void settle_part(void *arg, int part)
{
    const settle_job *j = (const settle_job *)arg; remaster_frame *f = j->f;
    const size_t n = f->run[j->run].nplaced, from = n * (size_t)part / (size_t)j->parts, to = n * (size_t)(part + 1) / (size_t)j->parts, len = f->run[j->run].to - f->run[j->run].from;
    const remaster_placed *o = f->placed + f->run[j->run].placed;
    for (size_t q = from; q < to; q++) {
        const size_t end = q + 1 < n ? o[q + 1].from : len;
        for (size_t i = o[q].from; i < end; i++) remaster_placed_prim(f, &o[q], i - o[q].from, &f->prim[f->run[j->run].from + i]);
    }
}
void remaster_frame_settle(remaster_frame *f, void (*run)(void (*fn)(void *, int), void *, int), int parts)
{
    for (int r = 0; r < f->nrun; r++) {
        if (!f->run[r].lazy) continue;
        settle_job j = { f, r, run && parts > 1 && f->run[r].to - f->run[r].from >= 8192 ? parts : 1 };
        if (j.parts > 1) run(settle_part, &j, j.parts); else settle_part(&j, 0);
        f->run[r].lazy = 0;
    }
}

void remaster_frame_free(remaster_frame *f)
{
    remaster_prim_free(f->prim);
    if (f->store) { for (int k = 0; k < REMASTER_STORES; k++) remaster_frame_free(&f->store[k]); free(f->store); }
    free(f->placed); free(f->run);
    memset(f, 0, sizeof *f);
}

remaster_scene *remaster_scene_new(void)
{
    return (remaster_scene *)calloc(1, sizeof(remaster_scene));
}

void remaster_scene_free(remaster_scene *s)
{
    if (!s) return;
    for (unsigned i = 0; i < CACHE_SIZE; i++) scene_mesh_free(s->cache[i].mesh);
    free(s);
}

/* a signature of the 64 KB bank page: the first kilobyte whole, then a word every 64 bytes */
static uint64_t bank_signature(const uint8_t *page)
{
    uint64_t h = UINT64_C(14695981039346656037);
    for (unsigned k = 0; k < 1024; k++) h = (h ^ page[k]) * UINT64_C(1099511628211);
    for (unsigned k = 1024; k < SCENE_SEGMENT; k += 64) h = (h ^ page[k] ^ ((uint64_t)page[k + 1] << 8)) * UINT64_C(1099511628211);
    return h;
}

/* The bank's signature, kept while forty sampled bytes (the first sixteen and one every 2.7 KB) and the page are unchanged: hashing two thousand bytes for every
 * model asked for was most of what a cached lookup cost. A new bank (a change of theatre) changes those bytes. */
static uint64_t bank_signature_cached(remaster_scene *s, const uint8_t *page)
{
    uint8_t samples[40];
    for (unsigned k = 0; k < 16; k++) samples[k] = page[k];
    for (unsigned k = 0; k < 24; k++) samples[16 + k] = page[16 + k * 2731u];
    if (s->sig_page == page && !memcmp(samples, s->sig_samples, sizeof samples)) return s->sig;
    s->sig_page = page; memcpy(s->sig_samples, samples, sizeof samples);
    s->sig = bank_signature(page);
    return s->sig;
}

static unsigned chain_ids(const scene_mesh *m, const uint8_t *items, unsigned count, uint8_t *ids)
{
    if (!count) return 0;
    unsigned n = 0, used = 1u, taken = 1, cur;
    const scene_edge *e0 = &m->edge[items[0]];
    ids[n++] = e0->a; ids[n++] = e0->b; cur = e0->b;
    for (int progress = 1; progress && taken < count;) {
        progress = 0;
        for (unsigned k = 1; k < count; k++) {
            if (used >> k & 1u) continue;
            const scene_edge *e = &m->edge[items[k]];
            if (e->a == cur) { if (n < REMASTER_PRIM_VERTICES) ids[n++] = e->b; cur = e->b; }
            else if (e->b == cur) { if (n < REMASTER_PRIM_VERTICES) ids[n++] = e->a; cur = e->a; }
            else continue;
            used |= 1u << k; taken++; progress = 1;
        }
    }
    if (taken < count) return 0;
    if (n > 2 && ids[n - 1] == ids[0]) n--;
    return n;
}
/* R132: the flat parts of a model. A fin, a wing or a gear door is one flat sheet, given as polygons on two planes that are the same plane facing opposite ways, so
 * that it shows from both sides. Seen edge on it has no thickness (the original's fill still draws it one pixel thick). A polygon is such a part when another one on
 * the opposite plane covers some of the same place; the two sides need not be cut into the same polygons (a jet's wings from above and below). */
typedef struct { uint16_t offset, face; uint8_t n, id[REMASTER_PRIM_VERTICES]; } plate_poly;
static int plate_inside(const scene_mesh *m, const plate_poly *p, const double at[3], int u, int v)      /* at lies within p, both seen along the axis that is neither u nor v */
{
    int left = 0, right = 0;
    for (unsigned k = 0; k < p->n; k++) {
        const int16_t *a = m->vertex[p->id[k]].xyz, *b = m->vertex[p->id[(k + 1) % p->n]].xyz;
        const double side = ((double)b[u] - a[u]) * (at[v] - a[v]) - ((double)b[v] - a[v]) * (at[u] - a[u]);
        if (side > 0.0) left = 1; else if (side < 0.0) right = 1; else return 0;
    }
    return left != right;
}
static int plate_overlap(const scene_mesh *m, const plate_poly *p, const plate_poly *q, int u, int v)      /* the middle of one of p's triangles lies within q */
{
    for (unsigned k = 1; k + 1 < p->n; k++) {
        double at[3];
        for (int i = 0; i < 3; i++) at[i] = ((double)m->vertex[p->id[0]].xyz[i] + m->vertex[p->id[k]].xyz[i] + m->vertex[p->id[k + 1]].xyz[i]) / 3.0;
        if (plate_inside(m, q, at, u, v)) return 1;
    }
    return 0;
}
static unsigned find_plates(const scene_mesh *m, uint16_t *plate)
{
    static F117_TLS plate_poly poly[256];
    static F117_TLS uint8_t sheet[256];
    unsigned n = 0, found = 0;
    for (unsigned f = 0; f < m->nfaces && f < m->nplanes; f++) {
        unsigned at = m->face[f];
        for (int steps = 0; steps < 256 && at + 1 < SCENE_SEGMENT && n < 256; steps++) {
            const unsigned start = at;
            const uint8_t op = m->bank[at++];
            if (op == 255) break;
            if (op & 128) { at++; continue; }
            const unsigned count = op & 31u;
            if (!count || at + count + 1 >= SCENE_SEGMENT) break;
            if (!(op & 96) && m->bank[at + count] != 0xFF) {       /* a polygon with a colour */
                plate_poly *p = &poly[n];
                int whole = 1;
                for (unsigned k = 0; k < count; k++) whole &= m->bank[at + k] < m->nedges;
                p->offset = (uint16_t)start; p->face = (uint16_t)f;
                p->n = (uint8_t)(whole ? chain_ids(m, &m->bank[at], count, p->id) : 0);
                for (unsigned k = 0; k < p->n; k++) whole &= p->id[k] < m->nvertices && !m->vertex[p->id[k]].shared && m->vertex[p->id[k]].part == m->vertex[p->id[0]].part;
                if (whole && p->n >= 3) sheet[n++] = 0;
            }
            at += count + 1;
        }
    }
    for (unsigned i = 0; i < n; i++) {
        const int16_t *a = m->plane[poly[i].face].normal, *o = m->vertex[poly[i].id[0]].xyz;
        const double al = sqrt((double)a[0] * a[0] + (double)a[1] * a[1] + (double)a[2] * a[2]);
        const int w = abs(a[0]) >= abs(a[1]) && abs(a[0]) >= abs(a[2]) ? 0 : abs(a[1]) >= abs(a[2]) ? 1 : 2, u = (w + 1) % 3, v = (w + 2) % 3;
        for (unsigned j = i + 1; j < n && al > 0.0; j++) {
            const int16_t *b = m->plane[poly[j].face].normal;
            const double bl = sqrt((double)b[0] * b[0] + (double)b[1] * b[1] + (double)b[2] * b[2]);
            if ((double)a[0] * b[0] + (double)a[1] * b[1] + (double)a[2] * b[2] > -0.999 * al * bl || m->vertex[poly[j].id[0]].part != m->vertex[poly[i].id[0]].part) continue;
            int level = 1;
            for (unsigned k = 0; k < poly[j].n && level; k++) {
                const int16_t *c = m->vertex[poly[j].id[k]].xyz;
                level = fabs(((double)c[0] - o[0]) * a[0] + ((double)c[1] - o[1]) * a[1] + ((double)c[2] - o[2]) * a[2]) <= 0.75 * al;
            }
            if (level && (plate_overlap(m, &poly[i], &poly[j], u, v) || plate_overlap(m, &poly[j], &poly[i], u, v))) sheet[i] = sheet[j] = 1;
        }
    }
    for (unsigned i = 0; i < n && found < PLATES_MAX; i++) {
        if (!sheet[i]) continue;
        unsigned at = found++;                                     /* the faces' commands need not lie in order */
        while (at > 0 && plate[at - 1] > poly[i].offset) { plate[at] = plate[at - 1]; at--; }
        plate[at] = poly[i].offset;
    }
    return found;
}

/* The mesh for a model at a camera depth. The cache is keyed on the detail level the depth selects, not on the depth: every object at its own depth used to
 * decode its model again (a copy of the 64 KB bank and a hash of it each time). */
static cache_entry *lookup(remaster_scene *s, const uint8_t *bank_page, uint64_t sig, uint16_t model, uint16_t depth)
{
    uint16_t lod;
    if (!scene_mesh_lod(bank_page, model, depth, &lod)) return NULL;
    const unsigned h = (unsigned)((sig ^ (sig >> 29) ^ ((uint64_t)model * 0x9E3779B1u) ^ ((uint64_t)lod * 0x85EBCA6Bu)) & 4095u);
    for (unsigned probe = 0; probe < 2; probe++) {
        const unsigned slot = s->index[h ^ probe];
        if (!slot) continue;
        cache_entry *e = &s->cache[slot - 1];
        if ((e->mesh || e->failed) && e->bank == sig && e->model == model && e->depth == lod) return e->failed ? NULL : e;
    }
    cache_entry *e = &s->cache[s->next % CACHE_SIZE];
    const unsigned slot = s->next++ % CACHE_SIZE;
    scene_mesh_free(e->mesh);
    scene_error err = SCENE_OK;
    e->mesh = scene_mesh_decode(bank_page, SCENE_SEGMENT, model, depth, &err);
    e->bank = sig; e->model = model; e->depth = lod;
    e->failed = e->mesh == NULL;
    e->offsets_valid = 0;
    e->nplates = e->mesh ? find_plates(e->mesh, e->plate) : 0;
    unsigned put = h;
    if (s->index[h]) { const cache_entry *o = &s->cache[s->index[h] - 1]; if (o->mesh || o->failed) put = h ^ 1; }     /* the second probe when the first holds a live entry */
    s->index[put] = (uint16_t)(slot + 1);
    return e->failed ? NULL : e;
}

typedef struct morph_tab morph_tab;
typedef struct {
    const scene_mesh *mesh;
    const scene_geometry *geometry;
    remaster_frame *f;
    uint16_t model;
    uint8_t darken;
    int added;
    int ok;
    uint32_t serial;
    const morph_tab *morph;         /* the gear's and bay doors' in-between shapes, or NULL */
    const int16_t *matrix;          /* the base part's matrix (for a panel's closed pose) */
    const uint16_t *plate; unsigned nplates;       /* the flat parts' commands (cache_entry) */
    double frac[2];                 /* how far into the shown stage: [0] the gear (setting 6), [1] the bay doors (setting 8); -1 none */
} emit_ctx;

static int grow(remaster_frame *f)
{
    if (f->n < f->cap) return 1;
    const size_t cap = f->cap ? f->cap * 2 : 256;
    remaster_prim *p = remaster_prim_realloc(f->prim, cap);
    if (!p) return 0;
    f->prim = p;
    f->cap = cap;
    return 1;
}
int remaster_frame_room(remaster_frame *f, size_t more)
{
    while (f->cap < f->n + more) {
        const size_t n = f->n;
        f->n = f->cap;                           /* grow() enlarges a full buffer */
        const int ok = grow(f);
        f->n = n;
        if (!ok) return 0;
    }
    return 1;
}

static void prim_capped(void)                /* a vertex left out by REMASTER_PRIM_VERTICES: the census says none can be; say so once if one ever is */
{
    static volatile long said;
    if (!said) { said = 1; fprintf(stderr, "[remaster] a face has more than %d vertices; the rest were left out (REMASTER_PRIM_VERTICES, remaster_scene.h)\n", REMASTER_PRIM_VERTICES); }
}

static F117_TLS unsigned g_emit_ids[REMASTER_PRIM_VERTICES];   /* the vertex each of the primitive being built came from */
static void put_vertex(remaster_prim *p, const scene_geometry *g, unsigned id)
{
    if (p->n >= REMASTER_PRIM_VERTICES) { prim_capped(); return; }
    g_emit_ids[p->n] = id;
    p->v[p->n].x = g->camera[id][0];
    p->v[p->n].y = g->camera[id][1];
    p->v[p->n].z = g->camera[id][2];
    p->n++;
}

/* When a face's edges do not run end to end as one chain, the original still fills it: its edge spans (130D:004A) take each
 * edge alone and fill by row. Take the edge set's vertices and order them round the face by angle about their centre in the
 * face's plane (a convex face, as the models' faces are). Returns the count, written to ids (cap entries). */
static unsigned order_by_angle(const scene_mesh *mesh, const scene_geometry *g, const scene_material *c, unsigned *ids, unsigned cap)
{
    unsigned m = 0;
    for (unsigned k = 0; k < c->count; k++)
        for (int side = 0; side < 2; side++) {
            const unsigned v = side ? mesh->edge[c->item[k]].b : mesh->edge[c->item[k]].a;
            int seen = 0;
            for (unsigned j = 0; j < m; j++) if (ids[j] == v) seen = 1;
            if (!seen && m < cap) ids[m++] = v;
        }
    if (m < 3) return m;
    double cx = 0, cy = 0, cz = 0;
    for (unsigned j = 0; j < m; j++) { cx += g->camera[ids[j]][0]; cy += g->camera[ids[j]][1]; cz += g->camera[ids[j]][2]; }
    cx /= m; cy /= m; cz /= m;
    const double ux = g->camera[ids[0]][0] - cx, uy = g->camera[ids[0]][1] - cy, uz = g->camera[ids[0]][2] - cz;
    double nx = 0, ny = 0, nz = 0;
    for (unsigned j = 1; j < m && nx == 0 && ny == 0 && nz == 0; j++) {
        const double vx = g->camera[ids[j]][0] - cx, vy = g->camera[ids[j]][1] - cy, vz = g->camera[ids[j]][2] - cz;
        nx = uy * vz - uz * vy; ny = uz * vx - ux * vz; nz = ux * vy - uy * vx;
    }
    if ((ux == 0 && uy == 0 && uz == 0) || (nx == 0 && ny == 0 && nz == 0)) return m;
    const double wx = ny * uz - nz * uy, wy = nz * ux - nx * uz, wz = nx * uy - ny * ux;   /* in the plane, perpendicular to u */
    double ang[32];
    for (unsigned j = 0; j < m; j++) {
        const double vx = g->camera[ids[j]][0] - cx, vy = g->camera[ids[j]][1] - cy, vz = g->camera[ids[j]][2] - cz;
        ang[j] = atan2(vx * wx + vy * wy + vz * wz, vx * ux + vy * uy + vz * uz);
    }
    for (unsigned i = 1; i < m; i++) {
        const double ka = ang[i]; const unsigned kv = ids[i]; unsigned j = i;
        while (j > 0 && ang[j - 1] > ka) { ang[j] = ang[j - 1]; ids[j] = ids[j - 1]; j--; }
        ang[j] = ka; ids[j] = kv;
    }
    return m;
}

F117_TLS int remaster_prim_source;     /* per thread: the copy thread places objects while the live frame adds its own */

/* (Owner, 17 Dec: the gear and the bay doors should move smoothly.) The player's jet (STFLT.3DX) shows its gear and bay doors in stages the game
 * steps a frame at a time: the gear [C09E] 0 to 3 (setting 6 = [C09E] - 1, VGAME DD31; faces guarded 1 half down, 2 down), the bay [9908] 0 to 2
 * (setting 8, DE10; 1 half open, 2 open). The copy hands the stage as a continuous number (remaster_scene_set_morph); a stage in between is drawn as
 * the next stage's polygons with each vertex part of the way from where it was. The gear is drawn whole and squashed toward the body's underside (the
 * model's y = 0, the hinges): a vertex at depth y sits at depth y * s, s running from the stage before's depth over this stage's (0 for the first
 * stage) to 1, so the legs shorten joined (matching polygons piece by piece pulled the strut and the leg apart). The bay doors: from the matching polygon of the stage before (the same number of
 * vertices, the nearest by centre, aligned vertex to vertex by the least total distance), or, for the first stage and for a panel with no match (a
 * gear door), from the body's underside straight above it (the model's y = 0, where the hinges are). F117_GEAR_SMOOTH=0: the game's stages. */
enum { MORPH_MAX = 64 };
struct morph_tab {
    const scene_mesh *mesh;
    int n;
    double gear_ratio;              /* the half-down gear's depth below the hinges over the full-down gear's */
    struct { uint16_t offset; uint8_t setting, expected, count, matched; uint8_t to[REMASTER_PRIM_VERTICES], from[REMASTER_PRIM_VERTICES]; } e[MORPH_MAX];
};
static double morph_d2(const scene_mesh *m, unsigned a, unsigned b)
{
    double d = 0.0;
    for (int k = 0; k < 3; k++) { const double t = (double)m->vertex[a].xyz[k] - m->vertex[b].xyz[k]; d += t * t; }
    return d;
}
static void morph_centre(const scene_mesh *m, const uint8_t *ids, unsigned n, double c[3])
{
    c[0] = c[1] = c[2] = 0.0;
    for (unsigned i = 0; i < n; i++) for (int k = 0; k < 3; k++) c[k] += m->vertex[ids[i]].xyz[k] / (double)n;
}
static const morph_tab *morph_table(const scene_mesh *m)
{
    static F117_TLS morph_tab tab[8]; static F117_TLS unsigned next;
    for (unsigned i = 0; i < 8; i++) if (tab[i].mesh == m) return tab[i].n ? &tab[i] : NULL;
    morph_tab *t = &tab[next++ % 8];
    memset(t, 0, sizeof *t);
    t->mesh = m;
    if (m->nparts > 1) return NULL;
    /* every polygon command guarded by setting 6 or 8, in face order (the materials' own encoding: a guard, then the command it guards) */
    for (unsigned f = 0; f < m->nfaces && t->n < MORPH_MAX; f++) {
        unsigned at = m->face[f], guard_s = 255; int guard_e = 0;
        for (int steps = 0; steps < 256 && at + 1 < SCENE_SEGMENT; steps++) {
            const unsigned start = at;
            const uint8_t op = m->bank[at++];
            if (op == 255) break;
            if (op & 128) { guard_s = op & 127u; guard_e = (int8_t)m->bank[at++]; continue; }
            const unsigned count = op & 31u;
            if (!count || at + count + 1 >= SCENE_SEGMENT) break;
            const int polygon = !(op & 32) && !(op & 64);
            const uint8_t *items = &m->bank[polygon ? at : at + 1];
            if (polygon && (guard_s == 6 || guard_s == 8) && (guard_e == 1 || guard_e == 2) && t->n < MORPH_MAX) {
                uint8_t ids[REMASTER_PRIM_VERTICES];
                const unsigned n = chain_ids(m, items, count, ids);
                if (n >= 3) {
                    t->e[t->n].offset = (uint16_t)start; t->e[t->n].setting = (uint8_t)guard_s; t->e[t->n].expected = (uint8_t)guard_e;
                    t->e[t->n].count = (uint8_t)n; memcpy(t->e[t->n].to, ids, n); t->n++;
                }
            }
            at += count + 1;
            guard_s = 255;
        }
    }
    {   double deep[3] = { 0.0, 0.0, 0.0 };
        for (int i = 0; i < t->n; i++) if (t->e[i].setting == 6)
            for (unsigned k = 0; k < t->e[i].count; k++) { const double y = fabs((double)m->vertex[t->e[i].to[k]].xyz[1]); if (y > deep[t->e[i].expected]) deep[t->e[i].expected] = y; }
        t->gear_ratio = deep[2] > 0.0 && deep[1] <= deep[2] ? deep[1] / deep[2] : 0.0;
    }
    /* a stage-2 polygon's match in stage 1: same setting, same vertex count, nearest centre, each stage-1 polygon used once */
    uint8_t taken[MORPH_MAX] = { 0 };
    for (int i = 0; i < t->n; i++) {
        if (t->e[i].expected != 2) continue;
        double ci[3]; morph_centre(m, t->e[i].to, t->e[i].count, ci);
        int best = -1; double bd = 1e300;
        for (int j = 0; j < t->n; j++) {
            if (taken[j] || t->e[j].expected != 1 || t->e[j].setting != t->e[i].setting || t->e[j].count != t->e[i].count) continue;
            double cj[3]; morph_centre(m, t->e[j].to, t->e[j].count, cj);
            const double d = (ci[0] - cj[0]) * (ci[0] - cj[0]) + (ci[1] - cj[1]) * (ci[1] - cj[1]) + (ci[2] - cj[2]) * (ci[2] - cj[2]);
            if (d < bd) { bd = d; best = j; }
        }
        if (best < 0) continue;
        taken[best] = 1;
        const unsigned n = t->e[i].count;
        double bestsum = 1e300; int bs = 0, bdir = 1;
        for (int dir = -1; dir <= 1; dir += 2)
            for (unsigned sft = 0; sft < n; sft++) {
                double sum = 0.0;
                for (unsigned k = 0; k < n; k++) sum += sqrt(morph_d2(m, t->e[i].to[k], t->e[best].to[(sft + n + (unsigned)dir * k) % n]));
                if (sum < bestsum) { bestsum = sum; bs = (int)sft; bdir = dir; }
            }
        for (unsigned k = 0; k < n; k++) t->e[i].from[k] = t->e[best].to[((unsigned)bs + n + (unsigned)bdir * k) % n];
        t->e[i].matched = 1;
    }
    return t->n ? t : NULL;
}
/* the built polygon p (from command c) part of the way from its stage before */
static void morph_apply(const emit_ctx *x, const scene_material *c, remaster_prim *p)
{
    const morph_tab *t = x->morph;
    for (int i = 0; i < t->n; i++) {
        if (t->e[i].offset != c->offset) continue;
        const double f = x->frac[t->e[i].setting == 6 ? 0 : 1];
        if (f < 0.0 || f >= 1.0 || p->n != t->e[i].count) return;
        if (t->e[i].setting == 6) {                           /* the gear: every vertex slid toward the underside, so the legs stay joined */
            const double r = t->e[i].expected == 2 ? t->gear_ratio : 0.0, keep = 1.0 - (r + (1.0 - r) * f);
            for (unsigned k = 0; k < (unsigned)p->n; k++) {
                const double y = x->mesh->vertex[g_emit_ids[k]].xyz[1];
                p->v[k].x = (int32_t)llround(p->v[k].x - keep * y * x->matrix[3]);
                p->v[k].y = (int32_t)llround(p->v[k].y - keep * y * x->matrix[4]);
                p->v[k].z = (int32_t)llround(p->v[k].z - keep * y * x->matrix[5]);
            }
            return;
        }
        for (unsigned k = 0; k < (unsigned)p->n; k++) {
            const unsigned id = g_emit_ids[k];
            int32_t from[3];
            unsigned src = 0; int found = 0;
            if (t->e[i].matched) for (unsigned q = 0; q < t->e[i].count; q++) if (t->e[i].to[q] == id) { src = t->e[i].from[q]; found = 1; break; }
            if (found && x->geometry->present[src]) for (int a = 0; a < 3; a++) from[a] = x->geometry->camera[src][a];
            else {                                            /* straight above it on the underside: less its y through the matrix */
                const int32_t y = x->mesh->vertex[id].xyz[1];
                for (int a = 0; a < 3; a++) from[a] = (int32_t)((uint32_t)x->geometry->camera[id][a] - (uint32_t)(y * x->matrix[3 + a]));
            }
            const int32_t to[3] = { p->v[k].x, p->v[k].y, p->v[k].z };
            p->v[k].x = (int32_t)llround(from[0] + f * ((double)to[0] - from[0]));
            p->v[k].y = (int32_t)llround(from[1] + f * ((double)to[1] - from[1]));
            p->v[k].z = (int32_t)llround(from[2] + f * ((double)to[2] - from[2]));
        }
        return;
    }
}
static F117_TLS double g_morph_value[2] = { -1.0, -1.0 };
void remaster_scene_set_morph(double gear, double bay) { g_morph_value[0] = gear; g_morph_value[1] = bay; }

static void init_primitive(remaster_prim *p, const emit_ctx *x, const scene_material *c)
{
    p->source = (uint8_t)remaster_prim_source;
    p->terrain = 0;
    p->projectile = 0;
    p->alpha = 0;                                  /* a model's stipple is the original's half (R113 opacities come only from overlays) */
    if ((c->colour_word >> 8) == 0xFC) {           /* F117_STIPPLE_LOG=1 (diagnostic): each model and face drawing a stipple fill, once */
        static int slog = -1; static uint8_t seen[65536 / 8];
        if (slog < 0) slog = getenv("F117_STIPPLE_LOG") != NULL;
        const unsigned key = ((unsigned)x->model * 64u + (c->face & 63u)) & 0xFFFFu;
        if (slog && !(seen[key >> 3] & (1u << (key & 7)))) {
            seen[key >> 3] |= (uint8_t)(1u << (key & 7));
            fprintf(stderr, "[stipple] model %u face %u colour word %04X index %u\n", (unsigned)x->model, (unsigned)c->face, (unsigned)c->colour_word, (unsigned)c->colour_index);
        }
    }
    p->kind = c->kind;
    p->n = 0;
    p->colour_index = c->colour_index;
    p->colour_word = c->colour_word;
    p->shade = c->shade;
    p->darken = x->darken;
    p->face = c->face;
    p->model = x->model;
    p->mesh_item = (uint32_t)c->offset << 8 | 255u;
    p->owner = x->serial << 12 | (c->face & 0xFFFu);
    p->flat = 0;
    p->inv_depth_scale = 0.0; p->shrink = 0;
    p->thin = 0;
    p->plate = 0;
    if (c->kind == SCENE_POLYGON) for (unsigned i = 0; i < x->nplates && x->plate[i] <= c->offset; i++) if (x->plate[i] == c->offset) p->plate = 1;
}

static int emit(void *user, const scene_material *c)
{
    emit_ctx *x = (emit_ctx *)user;
    if (c->kind == SCENE_LINES) {                             /* the items are edges, each its own segment (not one chain) */
        for (unsigned k = 0; k < c->count; k++) {
            const scene_edge *e = &x->mesh->edge[c->item[k]];
            if (!x->geometry->present[e->a] || !x->geometry->present[e->b]) { remaster_scene_dropped[1]++; continue; }
            if (!grow(x->f)) { x->ok = 0; return 0; }
            remaster_prim *q = &x->f->prim[x->f->n];
            init_primitive(q, x, c);
            q->mesh_item = (uint32_t)c->offset << 8 | c->item[k];
            put_vertex(q, x->geometry, e->a);
            put_vertex(q, x->geometry, e->b);
            x->f->n++;
            x->added++;
        }
        return 1;
    }
    if (!grow(x->f)) { x->ok = 0; return 0; }
    remaster_prim *p = &x->f->prim[x->f->n];
    init_primitive(p, x, c);
    if (c->kind == SCENE_DOTS) {                              /* the items are vertices */
        for (unsigned k = 0; k < c->count && p->n < REMASTER_PRIM_VERTICES; k++) {
            if (!x->geometry->present[c->item[k]]) { remaster_scene_dropped[0]++; return 1; }  /* a vertex the game did not make: skip the dot set */
            put_vertex(p, x->geometry, c->item[k]);
        }
    } else {                                                  /* the items are edges: a chain of vertices */
        /* the edges as listed need not run end to end: chain them by the vertex they share */
        unsigned used = 0, cur = 0, taken = 0;
        for (unsigned k = 0; k < c->count; k++) {
            const scene_edge *e = &x->mesh->edge[c->item[k]];
            if (!x->geometry->present[e->a] || !x->geometry->present[e->b]) { remaster_scene_dropped[1]++; return 1; }
        }
        {
            const scene_edge *e = &x->mesh->edge[c->item[0]];
            put_vertex(p, x->geometry, e->a); put_vertex(p, x->geometry, e->b);
            cur = e->b; used = 1u; taken = 1;
        }
        for (int progress = 1; progress && taken < c->count;) {
            progress = 0;
            for (unsigned k = 1; k < c->count; k++) {
                if (used >> k & 1u) continue;
                const scene_edge *e = &x->mesh->edge[c->item[k]];
                if (e->a == cur) { if (p->n < REMASTER_PRIM_VERTICES) put_vertex(p, x->geometry, e->b); cur = e->b; }
                else if (e->b == cur) { if (p->n < REMASTER_PRIM_VERTICES) put_vertex(p, x->geometry, e->a); cur = e->a; }
                else continue;
                used |= 1u << k; taken++; progress = 1;
            }
        }
        if (taken < c->count) {
            remaster_scene_dropped[2]++;
            if (c->kind == SCENE_POLYGON) {                   /* not one chain: fill it from its edge set all the same */
                unsigned ids[32];
                const unsigned m = order_by_angle(x->mesh, x->geometry, c, ids, 32);
                if (m < 3) return 1;
                p->n = 0;
                for (unsigned k = 0; k < m && p->n < REMASTER_PRIM_VERTICES; k++) put_vertex(p, x->geometry, ids[k]);
                x->f->n++;
                x->added++;
                return 1;
            }
        }   /* not one chain */
        if (c->kind == SCENE_POLYGON && p->n > 2 && x->geometry->camera[cur][0] == p->v[0].x &&
            x->geometry->camera[cur][1] == p->v[0].y && x->geometry->camera[cur][2] == p->v[0].z)
            p->n--;                                           /* a closed chain repeats its first vertex */
    }
    if (c->kind == SCENE_POLYGON && p->n < 3) return 1;       /* a face needs three vertices: two are no polygon */
    if (x->morph && c->kind == SCENE_POLYGON) morph_apply(x, c, p);
    x->f->n++;
    x->added++;
    return 1;
}

const scene_geometry *remaster_scene_geometry(const remaster_scene *s) { return &s->geometry; }
int remaster_scene_has_shared(const remaster_scene *s)
{
    for (unsigned i = 0; i < SCENE_VERTICES; i++) if (s->pose.shared_present[i]) return 1;
    return 0;
}
unsigned remaster_scene_parts(const remaster_scene *s) { return s->pose.nparts; }
void remaster_scene_origin(const remaster_scene *s, int32_t out[3]) { for (int j = 0; j < 3; j++) out[j] = s->pose.part[0].translation[j]; }

static F117_TLS unsigned g_lod_shift;
void remaster_scene_lod_shift(unsigned bits) { g_lod_shift = bits; }
/* Model detail (the Remastered setting, R29 in docs/owner-issues.md). Each model has versions chosen by distance from limits in the game's own data;
 * a building's lights belong only to the finer ones, so at long draw distances the lights appeared only as each building crossed its limit. Full
 * (1, the default) always takes the finest version; Original (0) chooses by distance as the game does. */
static int g_full_detail = -1;      /* -1: not set yet (the default, Full) */
void remaster_scene_set_full_detail(int on)
{
    g_full_detail = on != 0;
}
static int full_detail(void)
{
    if (g_full_detail < 0) remaster_scene_set_full_detail(1);     /* first use: the default */
    return g_full_detail;
}
int remaster_scene_add(remaster_scene *s, const uint8_t *mem, size_t mem_size, uint16_t ds, uint16_t bank_segment,
                       uint16_t model, const int16_t position[3], int16_t eye_height, remaster_frame *f)
{
    const size_t ds_at = (size_t)ds << 4, bank_at = (size_t)bank_segment << 4;
    if (ds_at + SCENE_SEGMENT > mem_size || bank_at + SCENE_SEGMENT > mem_size) return -1;
    return remaster_scene_add_at(s, mem + ds_at, mem + bank_at, model, position, eye_height, f);
}

uint32_t remaster_scene_next_serial(remaster_scene *s) { s->serial = (s->serial + 1) & 0xFFFFF; return s->serial; }
uint32_t remaster_scene_take_serials(remaster_scene *s, uint32_t n) { const uint32_t was = s->serial; s->serial = (s->serial + n) & 0xFFFFF; return was; }

/* R55: a part pose the game did not compute. The game sets up the parts of the detail level it chose by distance (120A:0317 with that level's count,
 * [7D58]); Model detail Full draws a finer level, which can have more parts (a radar's turning panel above the far version's single dot), and their
 * pose words then hold whatever an earlier object left. Part k is built as 120A:0317 and 120A:03E8 build it: its rotation from its angle setting
 * (1452:03AB: the angle in the first, second or third place by the axis byte, 65536 to the turn) composed with the base part's camera matrix
 * (1452:0288), its translation the base's plus the pivot through the base matrix less the pivot through its own (120A:043C), and its eye and light
 * the base-local ones (the eye less the pivot) through its own rotation (1452:021B, the high words summed and doubled). Checked against the game's
 * own poses of models 49 and 73 (F117_PART_POSE_CHECK=1). */
static int16_t clamp16(double v) { const long r = lround(v); return (int16_t)(r > 32767 ? 32767 : r < -32768 ? -32768 : r); }
static void part_frame(const int16_t m[9], const int16_t v[3], int16_t out[3])
{
    for (int c = 0; c < 3; c++) {
        uint16_t sum = 0;
        for (int r = 0; r < 3; r++) sum = (uint16_t)(sum + (uint16_t)(((int32_t)v[r] * m[3 * c + r]) >> 16));   /* the transposed matrix: element (r, c) is m[3c + r] */
        out[c] = (int16_t)(uint16_t)(sum << 1);
    }
}
static void build_part(const scene_mesh *mesh, scene_pose *p, unsigned k)
{
    const scene_part_pose *b = &p->part[0];
    scene_part_pose *q = &p->part[k];
    const double a = p->setting[mesh->part[k].angle & 127] * (6.283185307179586 / 65536.0);
    double an[3] = { 0, 0, 0 };
    an[mesh->part[k].axis < 1 ? 0 : mesh->part[k].axis == 1 ? 1 : 2] = a;
    const double s0 = sin(an[0]), c0 = cos(an[0]), s1 = sin(an[1]), c1 = cos(an[1]), s2 = sin(an[2]), c2 = cos(an[2]);
    const double R[9] = { c2 * c0 - s2 * s1 * s0, s2 * c0 + c2 * s1 * s0, -c1 * s0, -s2 * c1, c2 * c1, s1, c2 * s0 + s2 * s1 * c0, s2 * s0 - c2 * s1 * c0, c1 * c0 };
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) q->matrix[3 * i + j] = clamp16(R[3 * i] * b->matrix[j] + R[3 * i + 1] * b->matrix[3 + j] + R[3 * i + 2] * b->matrix[6 + j]);
    const int16_t *off = mesh->part[k].offset;
    for (int c = 0; c < 3; c++) {
        uint32_t t = (uint32_t)b->translation[c];
        for (int r = 0; r < 3; r++) t += (uint32_t)((int32_t)off[r] * b->matrix[3 * r + c]) - (uint32_t)((int32_t)off[r] * q->matrix[3 * r + c]);
        q->translation[c] = (int32_t)t;
    }
    /* the eye and light go through the part's own rotation only: 120A:0317 stores the transpose of the rotation (1452:03A1 on 03AB's output), not of
     * the composed matrix, in the pair's second half (1.15 fixed point) */
    int16_t Rq[9], eye[3];
    for (int i = 0; i < 9; i++) Rq[i] = clamp16(R[i] * 32768.0);
    for (int r = 0; r < 3; r++) eye[r] = (int16_t)(uint16_t)((uint16_t)b->eye[r] - (uint16_t)off[r]);
    part_frame(Rq, eye, q->eye);
    part_frame(Rq, b->light, q->light);
}
static void complete_parts(const scene_mesh *mesh, scene_pose *p, const uint8_t *dsp)
{
    static int check = -1;                     /* F117_PART_POSE_CHECK=1 (checker): our parts against the ones the game built */
    if (check < 0) check = getenv("F117_PART_POSE_CHECK") != NULL;
    if (p->nparts < 2) return;
    int set = (int16_t)(dsp[0x7D58] | dsp[0x7D59] << 8);
    if (set < 1) set = 1;
    if (check && set >= (int)p->nparts) {      /* the game built every part: compare ours with it */
        static int worst[4]; static unsigned n;
        for (unsigned k = 1; k < p->nparts; k++) {
            scene_part_pose mine = p->part[k];
            scene_pose tmp = *p; build_part(mesh, &tmp, k); mine = tmp.part[k];
            int d[4] = { 0, 0, 0, 0 };
            for (int j = 0; j < 9; j++) { const int e = abs(mine.matrix[j] - p->part[k].matrix[j]); if (e > d[0]) d[0] = e; }
            for (int j = 0; j < 3; j++) {
                const int64_t e = llabs((int64_t)mine.translation[j] - p->part[k].translation[j]); if (e > d[1]) d[1] = (int)(e > 2000000000 ? 2000000000 : e);
                const int f = abs(mine.eye[j] - p->part[k].eye[j]); if (f > d[2]) d[2] = f;
                const int g = abs(mine.light[j] - p->part[k].light[j]); if (g > d[3]) d[3] = g;
            }
            for (int i = 0; i < 4; i++) if (d[i] > worst[i]) worst[i] = d[i];
            if (++n % 5000 == 1) fprintf(stderr, "[part-pose-check] %u parts compared; worst difference: matrix %d, translation %d, eye %d, light %d\n", n, worst[0], worst[1], worst[2], worst[3]);
        }
    }
    for (unsigned k = (unsigned)set; k < p->nparts; k++) build_part(mesh, p, k);
}

/* R125: the ground is made of level pieces of very different sizes. The game multiplies an unturned piece's own turn (1 is stored as 32767/32768) by the view and drops
 * the rest, so a corner lands up to 1/32768 of its distance from the piece's middle off: 4 of the finest units for the sea's 131,072, next to nothing for a small plate.
 * Beside a plate that shares its edge that is a thin line of the ground below. An unturned level piece has the view's own directions, so it takes those, unrounded.
 * F117_LEVEL_EXACT=0 turns it off. */
static const int16_t *level_piece_matrix(const scene_mesh *mesh, const int16_t *matrix, const int16_t *camera)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("F117_LEVEL_EXACT"); on = !(e && atoi(e) == 0); }
    if (!on || mesh->nvertices < 3) return matrix;
    for (unsigned k = 1; k < mesh->nvertices; k++)
        if (mesh->vertex[k].xyz[1] != mesh->vertex[0].xyz[1]) return matrix;
    for (int k = 0; k < 9; k++)
        if (abs(matrix[k] - camera[k]) > 1) return matrix;     /* turned, or a view from another moment */
    return camera;
}

static uint32_t view_depth(const uint8_t *bank, uint16_t model, const int16_t position[3], const int16_t camera[9], unsigned shift)
{
    uint32_t depth32 = scene_model_depth(position, camera);
    if (shift) { depth32 <<= shift > 16 ? 16 : shift; if (depth32 > 32767) depth32 = 32767; }
    if (full_detail()) depth32 = scene_mesh_finest(bank, model, (uint16_t)(depth32 > 32767 ? 32767 : depth32));    /* Model detail: Full (the setting's default) draws every model at its finest version with something in it, whatever its distance (R29, R179) */
    return depth32;
}
int remaster_scene_view_lod(const uint8_t *bank, uint16_t model, const int16_t position[3], const int16_t camera[9], unsigned shift, uint16_t *depth, uint16_t *lod)
{
    *depth = (uint16_t)view_depth(bank, model, position, camera, shift);
    return scene_mesh_lod(bank, model, *depth, lod);
}
int remaster_scene_view_planes(remaster_scene *s, const uint8_t *bank, uint16_t model, uint16_t depth, int tparts, int32_t (*plane)[4], int cap)
{
    const cache_entry *entry = lookup(s, bank, bank_signature_cached(s, bank), model, depth);
    if (!entry) return -1;
    const scene_mesh *mesh = entry->mesh;
    if (mesh->nparts > 1 || (mesh->nparts == 1 && tparts != 1) || (mesh->raw_vertices & 0x8000) || mesh->nplanes > (unsigned)cap) return -1;
    for (unsigned k = 0; k < mesh->nvertices; k++) if (mesh->vertex[k].shared || mesh->vertex[k].part) return -1;
    if ((g_morph_value[0] >= 0.0 || g_morph_value[1] >= 0.0) && morph_table(mesh) != NULL) return -1;
    for (unsigned k = 0; k < mesh->nplanes; k++) {
        if (mesh->plane[k].part) return -1;
        for (int j = 0; j < 3; j++) plane[k][j] = mesh->plane[k].normal[j];
        plane[k][3] = mesh->plane[k].d;
    }
    return (int)mesh->nplanes;
}

int remaster_scene_add_at(remaster_scene *s, const uint8_t *dsp, const uint8_t *bank, uint16_t model, const int16_t position[3], int16_t eye_height, remaster_frame *f)
{
    int16_t camera[9];
    for (int k = 0; k < 9; k++) camera[k] = (int16_t)(dsp[0x7B28 + 2 * k] | dsp[0x7B28 + 2 * k + 1] << 8);
    const uint32_t depth32 = view_depth(bank, model, position, camera, g_lod_shift);
    g_lod_shift = 0;
    const uint16_t depth = (uint16_t)depth32;
    cache_entry *entry = lookup(s, bank, bank_signature_cached(s, bank), model, depth);
    if (!entry) return -1;
    const scene_mesh *mesh = entry->mesh;
    s->serial = (s->serial + 1) & 0xFFFFF;
    if (!scene_pose_read(&s->pose, mesh, dsp, SCENE_SEGMENT)) return -1;
    complete_parts(mesh, &s->pose, dsp);
    const uint32_t (*offsets)[3] = NULL;
    if (s->pose.nparts == 1 && !(mesh->raw_vertices & 0x8000) && mesh->nvertices <= CACHED_VERTICES) {
        const int16_t *matrix = level_piece_matrix(mesh, s->pose.part[0].matrix, camera);
        if (!entry->offsets_valid || memcmp(entry->offset_matrix, matrix, sizeof entry->offset_matrix)) {
            for (unsigned k = 0; k < mesh->nvertices; k++)
                for (int axis = 0; axis < 3; axis++)
                    entry->offsets[k][axis] = scene_vertex_offset(&mesh->vertex[k], matrix, axis);
            memcpy(entry->offset_matrix, matrix, sizeof entry->offset_matrix);
            entry->offsets_valid = 1;
        }
        offsets = entry->offsets;
    }
    if (!scene_mesh_eval_offsets(mesh, &s->pose, &s->geometry, offsets)) return -1;
    const size_t frame_start = f->n;
    emit_ctx ctx = { mesh, &s->geometry, f, model, dsp[0x48C4], 0, 1, s->serial, NULL, NULL, entry->plate, entry->nplates, { -1.0, -1.0 } };
    {   static int on = -1; if (on < 0) { const char *e = getenv("F117_GEAR_SMOOTH"); on = !(e && atoi(e) == 0); }
        if (on && (g_morph_value[0] >= 0.0 || g_morph_value[1] >= 0.0) && (ctx.morph = morph_table(mesh)) != NULL) {
            /* the stage the in-between value falls in is shown; a whole value is the game's own stage */
            static const int setting[2] = { 6, 8 };
            for (int w = 0; w < 2; w++) {
                const double v = g_morph_value[w];
                if (v <= 0.0 || v >= 2.0 || v == floor(v)) continue;
                const int stage = v < 1.0 ? 1 : 2;
                s->pose.setting[setting[w]] = (int16_t)stage;
                ctx.frac[w] = v - (stage - 1);
            }
            ctx.matrix = s->pose.part[0].matrix;
            if (ctx.frac[0] < 0.0 && ctx.frac[1] < 0.0) ctx.morph = NULL;
        }
    }
    if (!scene_mesh_materials(mesh, &s->pose, &s->geometry, emit, &ctx)) {
        f->n = frame_start;
        return -1;
    }
    {   /* a ground object (the runway, an apron): every polygon of it lies level. The world's up axis in camera space is that
         * axis's three matrix words (axis 1: measured, the runway and the jets' wings come out level with it). */
        static int axis = -1;
        if (axis < 0) { const char *e = getenv("F117_FLAT_AXIS"); axis = e ? atoi(e) : 1; }
        /* Level: within about 14.6 degrees (R48). Measured on the Persian Gulf route and the runway flight: every ground object's least level
         * polygon has a cosine of at least 0.9727 (13.4 degrees: runways, aprons, roads, sea, desert tiles), the hill models 10 and 11 at most 0.9627
         * (15.7 degrees); the old 0.9 (25.8 degrees) took the hills for ground, so far scenery and its lights showed through a near ridge
         * (a ground object never hides what stands on it). F117_FLAT_COS=0.9 the old way. */
        static double level_cos = -1.0; static int flat_log = -1, flat_unscale = -1;
        if (level_cos < 0.0) { const char *e = getenv("F117_FLAT_COS"); level_cos = e ? atof(e) : 0.9677; const char *l = getenv("F117_FLAT_LOG"); flat_log = l ? atoi(l) : 0; const char *u = getenv("F117_FLAT_UNSCALE"); flat_unscale = !(u && atoi(u) == 0); }
        int all_level = 0, polygons = 0;
        double min_cos = 1.0;
        const double c0 = sqrt((double)camera[0] * camera[0] + (double)camera[3] * camera[3] + (double)camera[6] * camera[6]);
        const double c1 = sqrt((double)camera[1] * camera[1] + (double)camera[4] * camera[4] + (double)camera[7] * camera[7]);
        const double inv_sx = (flat_unscale && c0 > 0.0 && c1 > 0.0) ? (c1 / c0) : 1.0;
        const double ux = (double)camera[3 * axis] * inv_sx, uy = (double)camera[3 * axis + 1], uz = (double)camera[3 * axis + 2];
        const double ul = sqrt(ux * ux + uy * uy + uz * uz);
        for (size_t i = frame_start; i < f->n; i++) {
            remaster_prim *p = &f->prim[i];
            if (p->kind != SCENE_POLYGON || p->n < 3 || ul <= 0.0) continue;
            const double ax = ((double)p->v[1].x - p->v[0].x) * inv_sx, ay = (double)p->v[1].y - p->v[0].y, az = (double)p->v[1].z - p->v[0].z;
            const double bx = ((double)p->v[2].x - p->v[0].x) * inv_sx, by = (double)p->v[2].y - p->v[0].y, bz = (double)p->v[2].z - p->v[0].z;
            const double nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
            const double nl = sqrt(nx * nx + ny * ny + nz * nz);
            polygons++;
            const double c = nl > 0.0 ? fabs(nx * ux + ny * uy + nz * uz) / (nl * ul) : 0.0;
            if (c < min_cos) min_cos = c;
            if (nl > 0.0 && c > level_cos) all_level++;
        }
        /* R122: level plates can be airborne. Use the same origin as the placement
         * (walker DS:49B0 or the far pick's oz), before camera and ring corrections. */
        const uint8_t ground = polygons > 0 && all_level == polygons && position[1] == -eye_height;
        if (flat_log && polygons > 0 && min_cos > 0.85) {   /* F117_FLAT_LOG=1: each near-level object's least level polygon (diagnostic, R48) */
            static F117_TLS unsigned logged;
            if (logged++ < 200000u) fprintf(stderr, "[flat] model %u polygons %d min_cos %.5f ground %d shrink %u\n", (unsigned)model, polygons, min_cos, (int)ground, (unsigned)(f->n > frame_start ? f->prim[frame_start].shrink : 0));
        }
        for (size_t i = frame_start; i < f->n; i++) {
            f->prim[i].flat = ground;
            if (ground) f->prim[i].owner |= 0x800u;
        }
    }
    return ctx.added;
}
