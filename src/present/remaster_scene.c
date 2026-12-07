/* remaster_scene.c - from a model request to camera-space primitives (see remaster_scene.h). */
#include "remaster_scene.h"

#include "scene_mesh.h"
#include "tls.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CACHE_SIZE 1024
#define CACHED_VERTICES 16

F117_TLS unsigned remaster_scene_dropped[3];   /* primitives left out: a vertex the game did not make (dots), (edges), a chain that is not one */

typedef struct {
    uint64_t bank;                  /* the bank's signature */
    uint16_t model, depth;
    scene_mesh *mesh;               /* NULL: a slot never used, or a model that would not decode (failed != 0) */
    int failed;
    int offsets_valid;
    int16_t offset_matrix[9];
    uint32_t offsets[CACHED_VERTICES][3];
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

void remaster_frame_clear(remaster_frame *f) { f->n = 0; }

void remaster_frame_free(remaster_frame *f)
{
    free(f->prim);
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
    unsigned put = h;
    if (s->index[h]) { const cache_entry *o = &s->cache[s->index[h] - 1]; if (o->mesh || o->failed) put = h ^ 1; }     /* the second probe when the first holds a live entry */
    s->index[put] = (uint16_t)(slot + 1);
    return e->failed ? NULL : e;
}

typedef struct {
    const scene_mesh *mesh;
    const scene_geometry *geometry;
    remaster_frame *f;
    uint16_t model;
    uint8_t darken;
    int added;
    int ok;
    uint32_t serial;
} emit_ctx;

static int grow(remaster_frame *f)
{
    if (f->n < f->cap) return 1;
    const size_t cap = f->cap ? f->cap * 2 : 256;
    remaster_prim *p = (remaster_prim *)realloc(f->prim, cap * sizeof *p);
    if (!p) return 0;
    f->prim = p;
    f->cap = cap;
    return 1;
}

static void put_vertex(remaster_prim *p, const scene_geometry *g, unsigned id)
{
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

static void init_primitive(remaster_prim *p, const emit_ctx *x, const scene_material *c)
{
    p->source = (uint8_t)remaster_prim_source;
    p->terrain = 0;
    p->projectile = 0;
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
            if (getenv("F117_REMASTER_DEBUG") && remaster_scene_dropped[2] < 6) {
                fprintf(stderr, "[nochain] model %u kind %d count %u taken %u edges:", (unsigned)x->model, c->kind, c->count, taken);
                for (unsigned k = 0; k < c->count; k++) fprintf(stderr, " %u-%u", (unsigned)x->mesh->edge[c->item[k]].a, (unsigned)x->mesh->edge[c->item[k]].b);
                fprintf(stderr, "\n");
            }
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
 * (1, the default) always takes the finest version; Original (0) chooses by distance as the game does. F117_LOD_FINEST=0/1 overrides (diagnostic). */
static int g_full_detail = -1;      /* -1: not set yet (the default, Full, unless F117_LOD_FINEST says otherwise) */
void remaster_scene_set_full_detail(int on)
{
    const char *e = getenv("F117_LOD_FINEST");
    g_full_detail = e ? (e[0] && e[0] != '0') : (on != 0);
}
static int full_detail(void)
{
    if (g_full_detail < 0) remaster_scene_set_full_detail(1);     /* first use: the default, with the environment override applied */
    return g_full_detail;
}
int remaster_scene_add(remaster_scene *s, const uint8_t *mem, size_t mem_size, uint16_t ds, uint16_t bank_segment,
                       uint16_t model, const int16_t position[3], remaster_frame *f)
{
    const size_t ds_at = (size_t)ds << 4, bank_at = (size_t)bank_segment << 4;
    if (ds_at + SCENE_SEGMENT > mem_size || bank_at + SCENE_SEGMENT > mem_size) return -1;
    return remaster_scene_add_at(s, mem + ds_at, mem + bank_at, model, position, f);
}

uint32_t remaster_scene_next_serial(remaster_scene *s) { s->serial = (s->serial + 1) & 0xFFFFF; return s->serial; }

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
    static int on = -1, check = -1;
    if (on < 0) { const char *e = getenv("F117_REMASTER_PART_POSE"); on = !(e && atoi(e) == 0); check = getenv("F117_PART_POSE_CHECK") != NULL; }
    if ((!on && !check) || p->nparts < 2) return;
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
    if (on) for (unsigned k = (unsigned)set; k < p->nparts; k++) build_part(mesh, p, k);
}

int remaster_scene_add_at(remaster_scene *s, const uint8_t *dsp, const uint8_t *bank, uint16_t model, const int16_t position[3], remaster_frame *f)
{
    {   /* F117_HIDE_MODELS=a,b,... (diagnostic, R55): those models (by index) emit nothing, to show by difference which pixels a model draws */
        static int init; static unsigned char hide[128];
        if (!init) { init = 1; for (const char *q = getenv("F117_HIDE_MODELS"); q && *q; ) { const int v = atoi(q); if (v >= 0 && v < 128) hide[v] = 1; q = strchr(q, ','); if (q) q++; } }
        if (model < 128 && hide[model]) return 0;
    }
    int16_t camera[9];
    for (int k = 0; k < 9; k++) camera[k] = (int16_t)(dsp[0x7B28 + 2 * k] | dsp[0x7B28 + 2 * k + 1] << 8);
    uint32_t depth32 = scene_model_depth(position, camera);
    if (g_lod_shift) { depth32 <<= g_lod_shift > 16 ? 16 : g_lod_shift; if (depth32 > 32767) depth32 = 32767; g_lod_shift = 0; }
    if (full_detail()) depth32 = 0;    /* Model detail: Full (the setting's default) draws every model at its finest version, whatever its distance (R29) */
    const uint16_t depth = (uint16_t)depth32;
    cache_entry *entry = lookup(s, bank, bank_signature_cached(s, bank), model, depth);
    if (!entry) return -1;
    {   /* F117_LOD_LOG=1 (diagnostic, R72 A8): the depth and detail level Remastered uses for a model, beside the game's own |[7CDC]| in this memory */
        static int ll = -1; if (ll < 0) ll = getenv("F117_LOD_LOG") != NULL;
        if (ll) {
            const int16_t gz = (int16_t)(dsp[0x7CDC] | dsp[0x7CDD] << 8);
            uint16_t glod = 0; (void)scene_mesh_lod(bank, model, (uint16_t)(gz < 0 ? -gz : gz), &glod);
            fprintf(stderr, "[lod] model %u pos %d %d %d depth %u lod %04X | game |7CDC| %d lod %04X\n", (unsigned)model, position[0], position[1], position[2],
                    (unsigned)depth, (unsigned)entry->mesh->lod, gz < 0 ? -gz : gz, (unsigned)glod);
        }
    }
    const scene_mesh *mesh = entry->mesh;
    s->serial = (s->serial + 1) & 0xFFFFF;
    if (!scene_pose_read(&s->pose, mesh, dsp, SCENE_SEGMENT)) return -1;
    complete_parts(mesh, &s->pose, dsp);
    {   /* F117_POSE_LOG_MODEL=N (diagnostic, R55): each part's 32-bit translation and first matrix row as read for model N */
        static int want = -2; if (want == -2) { const char *e = getenv("F117_POSE_LOG_MODEL"); want = e ? atoi(e) : -1; }
        if ((want >= 0 && (int)model == want) || (want == 999 && s->pose.nparts > 1)) {   /* 999: every model of more than one part */
            fprintf(stderr, "[pose] model %u src %d parts %u set %d pos %d %d %d", (unsigned)model, remaster_prim_source, s->pose.nparts,
                    (int16_t)(dsp[0x7D58] | dsp[0x7D59] << 8), position[0], position[1], position[2]);
            for (unsigned k = 0; k < s->pose.nparts; k++) {
                fprintf(stderr, " | p%u", k);
                if (k) fprintf(stderr, " angle %u axis %u value %d", mesh->part[k].angle, mesh->part[k].axis, s->pose.setting[mesh->part[k].angle & 127]);
                fprintf(stderr, " t %d %d %d e %d %d %d l %d %d %d m", (int)s->pose.part[k].translation[0], (int)s->pose.part[k].translation[1], (int)s->pose.part[k].translation[2],
                        s->pose.part[k].eye[0], s->pose.part[k].eye[1], s->pose.part[k].eye[2], s->pose.part[k].light[0], s->pose.part[k].light[1], s->pose.part[k].light[2]);
                for (int j = 0; j < 9; j++) fprintf(stderr, " %d", s->pose.part[k].matrix[j]);
            }
            fprintf(stderr, "\n");
        }
    }
    const uint32_t (*offsets)[3] = NULL;
    if (s->pose.nparts == 1 && !(mesh->raw_vertices & 0x8000) && mesh->nvertices <= CACHED_VERTICES) {
        const int16_t *matrix = s->pose.part[0].matrix;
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
    emit_ctx ctx = { mesh, &s->geometry, f, model, dsp[0x48C4], 0, 1, s->serial };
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
        const uint8_t ground = polygons > 0 && all_level == polygons;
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
