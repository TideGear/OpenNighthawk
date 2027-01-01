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
    uint8_t plate;                          /* a flat part drawn from both sides (a fin, a wing, a wheel, a gear door): the model has the same place filled facing the other way, so seen edge on it has no thickness at all (R132) */
} remaster_prim;

/* R106. FE6F cuts water into the land ramp. Extending that cut beyond
 * VGAME's own ring splits the coast near an airstrip. Leave this mask
 * to the game's placements, with the usual R24 ring correction. */
static inline int remaster_extended_water_cut(const remaster_prim *p)
{
    return p->source && p->kind == SCENE_POLYGON && p->colour_word == 0xFE6F;
}

#define REMASTER_THICK_ONE 1024             /* remaster_prim.thin of a whole game pixel; it has 15 bits */

extern F117_TLS int remaster_prim_source;            /* set by the far-scenery placement while it places an object (diagnostic, F117_PRIM_HIST) */

typedef struct {
    remaster_prim *prim;
    size_t n, cap;
} remaster_frame;

extern F117_TLS unsigned remaster_scene_dropped[3];   /* counters, for diagnostics */

/* The primitive buffer of a remaster_frame or a remaster_frame_copy: made, grown and freed by these two only. Growing keeps the buffer where it is and copies
 * nothing (remaster_scene.c). count is in primitives; NULL: no memory, the old buffer stays. */
remaster_prim *remaster_prim_realloc(remaster_prim *p, size_t count);
void remaster_prim_free(remaster_prim *p);
void remaster_frame_clear(remaster_frame *f);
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
void remaster_scene_set_full_detail(int on);     /* Model detail: 1 Full (default, every model at its finest version), 0 Original (by distance) */
int remaster_scene_add(remaster_scene *s, const uint8_t *mem, size_t mem_size, uint16_t ds, uint16_t bank_segment,
                       uint16_t model, const int16_t position[3], int16_t eye_height, remaster_frame *f);
/* The same with the pose segment and the bank page given as pointers (a helper thread's private copy of the pose segment: SCENE_SEGMENT bytes), and the object number taken from the scene. */
int remaster_scene_add_at(remaster_scene *s, const uint8_t *dsp, const uint8_t *bank, uint16_t model, const int16_t position[3], int16_t eye_height, remaster_frame *f);
/* The next object number of this scene (what an add takes), for objects built on another scene and merged in order. */
uint32_t remaster_scene_next_serial(remaster_scene *s);

#endif
