/* remaster_scene.h - from a model request to camera-space primitives (docs/remastered-design.md, stage R3).
 *
 * For one model request the game has prepared a pose in its data segment. Given the guest's memory, the data segment
 * and the request (model, bank segment, position words: observe_pose.h), this picks the detail level the game picks
 * (scene_model_depth, from the position and the camera matrix at DS:7B28), decodes the model's whole geometry from its
 * bank (kept in a cache), reads the pose where it lies (scene_pose_read), evaluates every vertex in camera space with the
 * game's own integer arithmetic (scene_mesh_eval), and runs the model's material commands (scene_mesh_materials) to
 * get the polygons, lines and dots with their colour word and shade. A polygon is a chain of edges; its vertices
 * come out in order. Nothing here changes the guest.
 *
 * The bank is recognised by a signature of its content (a sample of the 64 KB page), so a change of theatre starts a new
 * cache without the caller saying so. */
#ifndef F117R_REMASTER_SCENE_H
#define F117R_REMASTER_SCENE_H

#include "remaster_raster.h"
#include "scene_mesh.h"
#include "tls.h"
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* A list of fixed length is full and what follows goes a slower way (R192: a list of 32 runs was, and a picture took twice as long): said once for each place. */
#define REMASTER_LIMIT(what) do { static int said_; if (!said_) { said_ = 1; fprintf(stderr, "[limit] %s\n", (what)); } } while (0)

/* R101 step 4: 8 vertices a primitive (was 16; 240 bytes a primitive, now 136). Every face the game's models can make fits: tools/model_census.c over
 * every shipped bank (*.3DX, every model and detail level, 11 Dec) finds polygon commands of at most 6 edges and 6 distinct vertices, so a chain has at
 * most 7 (one per edge and the first) and an unchained face at most 6; lines are 2 a primitive, the far lights 4, and the banks hold no dot commands.
 * remaster_scene.c keeps the cap and says so once if a vertex is ever left out (remaster_prim_capped). */
#define REMASTER_PRIM_VERTICES 8

typedef struct {
    int kind;                               /* SCENE_POLYGON, SCENE_LINES or SCENE_DOTS (scene_mesh.h) */
    int n;                                  /* vertices in v */
    remaster_v3 v[REMASTER_PRIM_VERTICES];  /* camera space, the game's units */
    double inv_depth_scale;                 /* native inverse depth to common world units (0: 1) */
    uint32_t mesh_item;                     /* material command offset and edge id; stable across camera motion (Stage 2 pairing) */
    uint32_t owner;                         /* the object (one request of the frame) and face it belongs to: request << 12 | face */
    uint16_t colour_word;                   /* the model's palette entry for the colour index */
    uint16_t face;
    uint16_t model;
    uint8_t colour_index;
    uint8_t shade;                          /* the face's shade (the plane's, or the model's base) */
    uint8_t darken;                         /* the object's byte at DS:48C4 (model_fill_begin darkens shaded colours by it) */
    uint8_t flat;                           /* part of a ground object (every polygon of it level: the runway, an apron); also bit 11 of owner */
    uint8_t shrink;                         /* bits (2 per ring) by which a placed object is drawn coarser than its own ring; 0: the game's own drawing (R35) */
    uint8_t source;                         /* 0 the game's own drawing, 1 the native walk, 2 placed through the game, 3 placed through the game and deferred (rerun.c) */
    uint8_t terrain;                        /* placed by the terrain walk, so its world geometry is stationary */
    uint8_t projectile;                     /* the game's projectile slot plus one, or zero */
    uint8_t alpha;                          /* a stipple fill's opacity in 255ths (R113 true blend); 0: the original's half, exactly as before */
    uint16_t thin;                          /* a line's width in REMASTER_THICK_ONEths of a game pixel, for a line that is not at its true depth in the scene (a gun tracer, R174); 0: a whole one */
    uint16_t reach;                         /* a line or light: drawn whole up to this distance from the eye in map units (15.6 m), smaller beyond it; 0: the scenery's rule, by its ring (R185) */
    uint8_t plate;                          /* a flat part drawn from both sides (a fin, a wing, a wheel, a gear door): the model has the same place filled facing the other way, so seen edge on it has no thickness at all (R132) */
} remaster_prim;

#define REMASTER_THICK_ONE 1024             /* remaster_prim.thin of a whole game pixel; it has 15 bits */

extern F117_TLS int remaster_prim_source;            /* set by the far-scenery placement while it places an object (diagnostic, F117_PRIM_HIST) */

/* R181: an object of the far scenery in a frame: its primitives are those from first on in the frame's store[part], every vertex moved, with the object's own serial number.
 * from: the place in the run of its first one. */
typedef struct { uint32_t from, first, serial, move[3]; uint8_t part; } remaster_placed;
enum { REMASTER_STORES = 16 };
typedef struct { size_t from, to, placed, nplaced; double bound; int lazy; } remaster_run;
typedef struct remaster_frame {
    remaster_prim *prim;
    size_t n, cap;
    /* Runs of prim the far scenery's batch made. lazy: the primitives are not written out yet (remaster_frame_at makes one from its object, remaster_frame_settle writes them
     * all): in Central Europe they are 119 MB a picture, made from some thousands of different ones. bound: the largest remaster_near_bound in the run. Whoever writes
     * prim anew without remaster_frame_clear sets nrun to 0. */
    remaster_run *run; int nrun, run_cap;        /* in the order of their places. Every object the batch leaves to the game between two others ends a run: 32 places were not enough over Central Europe's villages, and the rest were then written out one by one (R192) */
    remaster_placed *placed; size_t nplaced, placed_cap;
    struct remaster_frame *store;                /* REMASTER_STORES of them, one a helper */
} remaster_frame;
/* Where the last primitive was found: the next one is mostly in the same object. */
typedef struct { const remaster_frame *f; int run; size_t k; remaster_prim made; } remaster_cursor;
static inline remaster_cursor *remaster_cursor_at(remaster_cursor *c, const remaster_frame *f) { c->f = f; c->run = 0; c->k = 0; return c; }
static inline void remaster_placed_prim(const remaster_frame *f, const remaster_placed *o, size_t k, remaster_prim *out)     /* primitive k of the object */
{
    *out = f->store[o->part].prim[o->first + k];
    for (int v = 0; v < out->n; v++) {
        out->v[v].x = (int32_t)((uint32_t)out->v[v].x + o->move[0]);
        out->v[v].y = (int32_t)((uint32_t)out->v[v].y + o->move[1]);
        out->v[v].z = (int32_t)((uint32_t)out->v[v].z + o->move[2]);
    }
    out->owner = o->serial << 12 | (out->owner & 0xFFFu);
    out->source = 1;
}
static inline const remaster_prim *remaster_frame_find(remaster_cursor *c, size_t i)
{
    const remaster_frame *f = c->f;
    int first = 0, last = f->nrun;                            /* the last run that starts at or before it */
    while (last - first > 1) { const int mid = (first + last) / 2; if (f->run[mid].from <= i) first = mid; else last = mid; }
    for (int r = first; r < last; r++) {
        if (i < f->run[r].from || i >= f->run[r].to || !f->run[r].lazy) break;
        const remaster_placed *o = f->placed + f->run[r].placed; const size_t at = i - f->run[r].from;
        size_t lo = 0, hi = f->run[r].nplaced;              /* the last object that starts at or before it */
        while (hi - lo > 1) { const size_t mid = (lo + hi) / 2; if (o[mid].from <= at) lo = mid; else hi = mid; }
        c->run = r; c->k = lo;
        remaster_placed_prim(f, &o[lo], at - o[lo].from, &c->made);
        return &c->made;
    }
    return &f->prim[i];
}
/* Primitive i, good until the cursor's next use. */
static inline const remaster_prim *remaster_frame_at(remaster_cursor *c, size_t i)
{
    const remaster_frame *f = c->f;
    if (!f->nrun) return &f->prim[i];
    if (c->run < f->nrun && f->run[c->run].lazy && i >= f->run[c->run].from && i < f->run[c->run].to) {
        const size_t at = i - f->run[c->run].from; const remaster_placed *o = f->placed + f->run[c->run].placed; const size_t n = f->run[c->run].nplaced;
        if (c->k + 1 < n && at >= o[c->k + 1].from) c->k++;
        if (at >= o[c->k].from && (c->k + 1 >= n || at < o[c->k + 1].from)) { remaster_placed_prim(f, &o[c->k], at - o[c->k].from, &c->made); return &c->made; }
    }
    return remaster_frame_find(c, i);
}
void remaster_frame_settle(remaster_frame *f, void (*run)(void (*fn)(void *, int), void *, int), int parts);      /* writes the lazy runs out */
static inline double remaster_near_bound(const remaster_prim *p)
{
    const int32_t nz = p->flat ? (int32_t)remaster_ground_near_z(p->inv_depth_scale) : 0x10000;
    return nz > 0 ? (p->inv_depth_scale > 0.0 ? p->inv_depth_scale : 1.0) / nz : 0.0;
}

extern F117_TLS unsigned remaster_scene_dropped[3];   /* counters, for diagnostics */

/* The primitive buffer of a remaster_frame or a remaster_frame_copy: made, grown and freed by these two only. Growing keeps the buffer where it is and copies
 * nothing (remaster_scene.c). count is in primitives; NULL: no memory, the old buffer stays. */
remaster_prim *remaster_prim_realloc(remaster_prim *p, size_t count);
void remaster_prim_free(remaster_prim *p);
void remaster_frame_clear(remaster_frame *f);
int remaster_frame_run_room(remaster_frame *f);           /* room for one more run; 0: no memory */
int remaster_frame_room(remaster_frame *f, size_t more);   /* room for this many more primitives; 0: no memory */
void remaster_frame_free(remaster_frame *f);

typedef struct remaster_scene remaster_scene;
remaster_scene *remaster_scene_new(void);
void remaster_scene_free(remaster_scene *s);

/* The vertices of the last model remaster_scene_add evaluated (camera space, the game's units, with which ids exist). */
const scene_geometry *remaster_scene_geometry(const remaster_scene *s);
/* The camera-space origin of the last model remaster_scene_add evaluated (its first part's translation). */
void remaster_scene_origin(const remaster_scene *s, int32_t out[3]);
/* Whether the last model remaster_scene_add evaluated has shared vertices: those are projected by the game per object (DS:4EE6), so the pose cannot be rebuilt without it. */
int remaster_scene_has_shared(const remaster_scene *s);
unsigned remaster_scene_parts(const remaster_scene *s);   /* the decoded model's parts, the base included */

/* Add one request's primitives to f. mem is the guest's memory (mem_size bytes: a megabyte); ds and bank_segment are
 * segments in it. Returns the number added, or -1 when the request cannot be read (a data segment or bank outside the
 * memory, an undecodable model, a pose the decoder refuses). */
/* The detail level of the model is chosen by its depth shifted left by this many bits (2 per ring): a model drawn at a coarser scale than its own ring is at
 * a depth that many bits smaller in that scale's units, and the game would pick its level of detail by the depth in its own ring's units. Set before the call,
 * for that call only (it returns to 0). */
void remaster_scene_lod_shift(unsigned bits);
/* The player's gear (setting 6, [C09E] - 1) and bay doors (setting 8, [9908]) as continuous stages for the render copy's in-between picture; -1: the game's own. */
void remaster_scene_set_morph(double gear, double bay);
/* For a caller that draws the same model many times under one camera (remaster_live.c, the far scenery's batch): what decides which faces remaster_scene_add_at draws.
 * view_lod: the depth and the version of the model it would take there (0: none). view_planes: that version's face planes, the facing of plane k being
 * the sign of d + nx * ex + ny * ey + nz * ez (32 bits, the eye in the model's own frame); returns their number, or -1 when a second drawing is not simply the first one moved
 * (turning parts, shared vertices, a model between two gear stages). tparts: the parts the caller set up. */
int remaster_scene_view_lod(const uint8_t *bank, uint16_t model, const int16_t position[3], const int16_t camera[9], unsigned shift, uint16_t *depth, uint16_t *lod);
int remaster_scene_view_planes(remaster_scene *s, const uint8_t *bank, uint16_t model, uint16_t depth, int tparts, int32_t (*plane)[4], int cap);
void remaster_scene_set_full_detail(int on);     /* Model detail: 1 Full (default, every model at its finest version), 0 Original (by distance) */
int remaster_scene_add(remaster_scene *s, const uint8_t *mem, size_t mem_size, uint16_t ds, uint16_t bank_segment,
                       uint16_t model, const int16_t position[3], int16_t eye_height, remaster_frame *f);
/* The same with the pose segment and the bank page given as pointers (a helper thread's private copy of the pose segment: SCENE_SEGMENT bytes), and the object number taken from the scene. */
int remaster_scene_add_at(remaster_scene *s, const uint8_t *dsp, const uint8_t *bank, uint16_t model, const int16_t position[3], int16_t eye_height, remaster_frame *f);
/* The next object number of this scene (what an add takes), for objects built on another scene and merged in order. */
uint32_t remaster_scene_next_serial(remaster_scene *s);
uint32_t remaster_scene_take_serials(remaster_scene *s, uint32_t n);   /* the next n numbers at once: the value before the first, so that number i (from 0) is (it + 1 + i) & 0xFFFFF */

#endif
