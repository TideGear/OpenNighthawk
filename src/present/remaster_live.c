/* remaster_live.c - Remastered's view of a running game through the machine's execution hooks (see remaster_live.h). */
#include "remaster_live.h"
#include "palette_fade.h"
#include "rerun.h"

#include "remaster_raster.h"
#include "decal_faces.h"
#include "remaster_scene.h"
#include "remaster_eval.h"
#include "scene_mesh.h"
#include "band_state.h"
#include "diagtag.h"
#include "cockpit_ext.h"
#include "remaster_project.h"
#include "tls.h"
#include "hostsync.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "gpu_trace.h"
#include "gpu_compose.h"

/* A deep copy of a frame's primitives (the piece-2 blend check, below). */
typedef struct {
    rerun_projectile_key key[RERUN_PROJECTILE_COUNT];
    unsigned clipped;
} projectile_scene;

struct remaster_frame_copy {
    remaster_prim *prim;
    size_t n, cap;
    int origin[3];
    /* Part B Stage 2 (F117_STAGE2): what a step's scene needs besides its primitives, so two of them can be blended into a picture */
    int32_t band[BAND_REC_FINE];
    int have_band, window[4], complete;
    long hud_at;
    int16_t cam[12]; int have_cam;          /* reprojection (F117_STAGE2_REPROJECT): the view matrix at DS:7B28 (9 words) and heading, pitch, roll (2DEE..2DF2) the copy drew with */
    uint32_t eye[2]; int height, forward;
    projectile_scene projectiles;
};

/* How many coarser levels beyond its own ring an object's dark dots are still drawn: 0 the original's reach, 3 the whole map (the Terrain dots setting). -1: not set yet. */
static volatile int g_dot_levels = -1;
void remaster_live_set_dot_levels(int levels) { g_dot_levels = levels < 0 ? 0 : levels > 3 ? 3 : levels; }

/* A native-path option that is on unless the variable is set to 0 (validated off against on at Near, Far and Maximum on three recorded flights: docs/scenery-distance.md). */
static int env_default_on(const char *name)
{
    const char *e = getenv(name);
    return !(e && e[0] == '0');
}

/* F117_GPU_DUMP=FILE[,FROM] (diagnostic, with F117_REMASTER_THREADS=1): the first composite from clock FROM, as every raster call and the CPU result
 * (gpu_trace.h), for the GPU compositor's harness. */
static FILE *g_trace_file; static F117_TLS gpu_trace_rec *g_trace_recs; static F117_TLS size_t g_trace_n, g_trace_cap;
static F117_TLS int g_record_only, g_record_failed;      /* the GPU compositor: record the raster calls and skip the CPU drawing */
typedef struct {
    double max_inv_z, scale;
    int near_z;
} record_depth;
static F117_TLS record_depth g_depth;
static F117_TLS int g_track_depth;

static remaster_gpu_fn g_gpu_fn;
static remaster_gpu_begin_fn g_gpu_begin_fn;
static remaster_gpu_finish_fn g_gpu_finish_fn;
void remaster_live_set_gpu(remaster_gpu_fn run, remaster_gpu_begin_fn begin, remaster_gpu_finish_fn finish)
{ g_gpu_fn = run; g_gpu_begin_fn = begin; g_gpu_finish_fn = finish; }
static int g_own_w, g_own_h;
void remaster_live_set_own_size(int w, int h) { g_own_w = w; g_own_h = h; }
static uint32_t stretch_mix(uint32_t p, uint32_t q, uint32_t t)        /* t of 256 */
{
    const uint32_t rb = ((p & 0xFF00FFu) * (256u - t) + (q & 0xFF00FFu) * t + 0x800080u) >> 8 & 0xFF00FFu;
    const uint32_t g = ((p >> 8 & 0xFFu) * (256u - t) + (q >> 8 & 0xFFu) * t + 0x80u) >> 8;
    return 0xFF000000u | rb | g << 8;
}
static int stretch_at(int at, int from, int to, uint32_t *t)           /* the first of the two source pixels and the weight of the second */
{
    double s = (at + 0.5) * from / to - 0.5;
    if (s < 0) s = 0;
    if (s > from - 1) s = from - 1;
    *t = (uint32_t)((s - (int)s) * 256.0 + 0.5);
    return (int)s;
}
void remaster_stretch(uint32_t *px, int w, int h, int rw, int rh)
{
    if (w < 1 || h < 1 || rw < w || rh < h || (rw == w && rh == h)) return;
    uint32_t *src = (uint32_t *)malloc((size_t)w * h * 4);
    if (!src) return;
    memcpy(src, px, (size_t)w * h * 4);
    for (int y = 0; y < rh; y++) {
        uint32_t ty; const int r0 = stretch_at(y, h, rh, &ty);
        const uint32_t *a = src + (size_t)r0 * w, *b = r0 + 1 < h ? a + w : a;
        uint32_t *o = px + (size_t)y * rw;
        for (int x = 0; x < rw; x++) {
            uint32_t tx; const int c0 = stretch_at(x, w, rw, &tx), c1 = c0 + 1 < w ? c0 + 1 : c0;
            o[x] = stretch_mix(stretch_mix(a[c0], a[c1], tx), stretch_mix(b[c0], b[c1], tx), ty);
        }
    }
    free(src);
}
static char g_trace_path[1024]; static int g_trace_extra;      /* the replace section is still to be appended */
static int gpu_trace_hook(int kind, const remaster_target *t, const remaster_v3 *v, int n, const uint32_t *colors, uint32_t color, double width, int op, unsigned value)
{
    if (g_trace_n == g_trace_cap) {
        g_trace_cap = g_trace_cap ? g_trace_cap * 2 : 4096;
        g_trace_recs = (gpu_trace_rec *)realloc(g_trace_recs, g_trace_cap * sizeof *g_trace_recs);
        if (!g_trace_recs) { g_trace_cap = g_trace_n = 0; g_record_failed = 1; return g_record_only; }
    }
    gpu_trace_rec *r = &g_trace_recs[g_trace_n++];
    memset(r, 0, sizeof *r);
    r->kind = kind; r->n = n; r->op = op; r->color = color; r->value = value; r->width = width;
    for (int i = 0; i < n && i < 16; i++) { r->v[i] = v[i]; if (colors) r->colors[i] = colors[i]; }
    r->cx = t->cx; r->cy = t->cy; r->sx = t->sx; r->sy = t->sy; r->inv_depth_scale = t->inv_depth_scale; r->line_bias = t->line_bias;
    r->up = (uint16_t)t->up_code;
    r->near_z = t->near_z; r->line_decal = t->line_decal; r->line_order = t->line_order; r->paint_owner = t->paint_owner; r->paint_index = t->paint_index;
    if (g_track_depth && g_record_only && t->near_z > 0 &&
        (kind == REMASTER_T_POLYGON || kind == REMASTER_T_LINE) &&
        (t->near_z != g_depth.near_z || t->inv_depth_scale != g_depth.scale)) {
        g_depth.near_z = t->near_z;
        g_depth.scale = t->inv_depth_scale;
        const double inv_z = (g_depth.scale > 0 ? g_depth.scale : 1.0) / g_depth.near_z;
        if (inv_z > g_depth.max_inv_z) g_depth.max_inv_z = inv_z;
    }
    return g_record_only;
}

/* The capacity a primitive array grows to for n: half as much again, so a scene that grows a little every step (late in a long flight) is not
 * moved every step. Only spare room changes; the contents and counts are the same. F117_EXACT_GROW=1: exactly n (the first version). */
static size_t s2_grow_cap(size_t n)
{
    static int exact = -1;
    if (exact < 0) { const char *e = getenv("F117_EXACT_GROW"); exact = e && atoi(e) != 0; }
    return exact ? n : n + n / 2;
}

/* Milliseconds from an arbitrary start, for F117_REMASTER_TIMING. */
static double now_ms(void) { return hostsync_ms(); }

/* the watched entries, as {segment relative to the load segment, offset}: k = 0 the model request, 1 model_faces (VGAME
 * 120A:0C76, the faces of a model that is visible: run after the pose is fully prepared, so the part matrices, planes and
 * vertices are where remaster_scene_add reads them), 2 the per-frame draw routine, 3 the HUD pass, 4 object placement */
static const struct { uint16_t seg, ip; } WATCH[5] = {
    { 0x120A, 0x00CF },
    { 0x120A, 0x0C76 },
    { 0x0000, 0x1450 },
    { 0x1058, 0x000A },                 /* the HUD pass's far entry: the models asked for after it are drawn over the HUD */
    { 0x0000, 0xE2B6 },                 /* placement: capture native units before deferral */
};

#define UNITS_MAX 16384                       /* placements remembered for a frame: the far scenery places thousands */
#define TEMPLATE_AT 0x7B28
#define TEMPLATE_LEN 0x278

typedef struct {
    uint32_t eye[3];
    double eye_frac[3];
    uint8_t matrix[18];
    int32_t value[3];
    int valid;
} ring_correction;

typedef struct { gpu_far_vtx *vtx; uint32_t nvtx, vcap; gpu_far_inst *inst; uint32_t ninst, icap; } remaster_far_buf;

struct remaster_live {
    remaster_scene *scene;
    remaster_frame frame;
    int pending, steps_skipped;               /* steps_skipped: this hill's corner and edge steps were left out (remaster_live_model_step) */
    uint16_t model, bank;
    int16_t position[3];
    double pending_inv_depth;
    double pending_camera_offset[3];
    int pending_shrink;                       /* the bits (2 per ring) by which the object is drawn at a coarser scale than its own ring: its vertices shrink by that much about its origin */
    int pending_found;                        /* the pending request's placement was remembered (else its distance is only the default) */
    int pending_hidden;                       /* D227: a river's stand-in, not to be drawn */
    int pending_terrain;                      /* the pending request was placed by the terrain walker: its pose may become a template */
    unsigned pending_projectile;
    int pending_air, pending_air_id, pending_air_unit;   /* R102: the aircraft's depth, held dot and unit when this is an aircraft's model (rerun_air_hold_take), else 0 */
    unsigned air_frame, air_model_frame[64];   /* R102: frames counted at each reset; the frame each unit last showed its model (the latch) */
    projectile_scene frame_projectiles, staged_projectiles, done_projectiles;
    remaster_far_buf far_buf, staged_far, done_far;
    struct { uint16_t bank, model; int16_t position[3]; uint8_t projectile; double inv_depth, camera_offset[3]; int shrink, terrain, hidden; int air_depth, air_id, air_unit; } units[UNITS_MAX];   /* air_...: an aircraft the loop placed (BB0D): its depth, held dot and unit (R102) */
    /* Templates for natively drawn static terrain objects: the game's pose state (DS:7B28 .. 7DA0) as it stood for one terrain object of a model
     * this frame; a later object of the same model patches only what depends on its place (remaster_live_native). */
    struct { uint16_t bank, model; int parts; uint8_t bytes[TEMPLATE_LEN]; } tmpl[96];
    unsigned ntmpl, native_drawn, native_missed;
    /* Templates for terrain objects of several parts (R101): kept by the game's detail level (the record its range table picked by depth), whose part stream
     * gives the part count and each further part's pivot. The part matrices and lights depend only on the camera and the light, so they are the template's;
     * a part's translation is the base's plus a constant (120A:043C) and its eye the base eye less the pivot through the part's own rotation (1452:021B). */
    struct { uint16_t bank, model, lod; int parts; int16_t off[SCENE_PARTS][3]; uint16_t angle_at[SCENE_PARTS], angle[SCENE_PARTS]; uint8_t bytes[TEMPLATE_LEN]; } mtmpl[64];
    unsigned nmtmpl, mtmpl_next;
    remaster_frame chk_frame;                 /* F117_NATIVE_CHECK: a native object's primitives are built here, never in the frame */
    struct { uint16_t bank, model; int16_t pos[3]; int shrink; double inv_depth; remaster_prim *prim; size_t n; uint8_t pose[TEMPLATE_LEN]; } *chk;
    unsigned nchk, chk_cap, chk_ok, chk_bad, chk_expired, chk_empty, chk_alloc_failed;
    uint8_t chk_pose_now[TEMPLATE_LEN];
    int chk_return_pending, chk_predicted_range;
    unsigned chk_range_agree, chk_false_reject, chk_false_accept, chk_prediction_unknown;
    unsigned chk_before_match, chk_before_requests, chk_before_added, chk_before_deferred;
    unsigned chk_returns, chk_no_request, chk_no_faces, chk_no_pair, chk_deferred, chk_no_return;
    unsigned chk_range_rejected, chk_range_accepted, chk_range_unknown;
    unsigned nunits;
    int frame_complete, done_complete;
    int replay_copy;
    size_t src_native_prims, src_native_objs;   /* this frame: primitives and objects placed natively (F117_SRC_SPLIT) */
    int gpu_begun;                      /* remaster_live_gpu_begin ran for the picture being made and its compose has not finished it */
    ring_correction native_correction[4];
    unsigned frames;
    int w, h;
    unsigned requests, added, refused, overwritten, ortho_skipped, skipped;
    /* F117_REMASTER_VALIDATE: per model, how many vertices' projections match the game's own (the 8-byte records at
     * DS:D6B4 + 8 * id, signed pixel offsets from the origin) and how many do not */
    struct { uint16_t model; unsigned seen, match, differ, behind_mine, behind_game, off1, off8, farther; } check[256];
    unsigned nchecks;
    int32_t band_rec[BAND_REC_FINE];  /* the sky and ground band pass's starting state (band_state.h), for the frame in progress */
    int have_band, camera_mfd, map_pass;      /* camera_mfd, map_pass: the pass being drawn is the right display's camera or the moving map, not the view */
    double mfd_axis; int16_t mfd_at[3];   /* R153: the right display's target stands on its camera's axis: how far away exactly (0: none), and its place as the game rounds it */
    int16_t cam_rec[12]; int have_cam;   /* the frame in progress: its view matrix and attitude (first model request) */
    remaster_frame done;                /* the last completed frame, with its band state, origin and window, for compositing */
    int32_t done_band[BAND_REC_FINE];
    int done_have_band, have_done, done_origin[3], done_window[4];
    int16_t done_cam[12]; int done_have_cam;
    /* Deferred mode (remaster_live_set_deferred): a copy stages its finished frame here instead of replacing `done`, which a worker may be reading; the main
     * thread makes it the done frame with remaster_live_commit at a point where the worker is idle. */
    remaster_frame staged;
    int32_t staged_band[BAND_REC_FINE];
    int staged_have_band, have_staged, staged_origin[3], staged_window[4], staged_complete;
    int16_t staged_cam[12]; int staged_have_cam;
    uint32_t eye[2], done_eye[2], staged_eye[2];
    int height, done_height, staged_height, forward, done_forward, staged_forward;
    long staged_hud_at; int staged_hud_set;   /* HUD split of the frame to be committed */
    int staged_proj_indexed;
    size_t staged_proj_min;
    uint32_t staged_max_serial;
    uint32_t staged_proj_owner[RERUN_PROJECTILE_COUNT];
    int deferred, copy_open;
    long hud_at, done_hud_at;           /* the frame's primitives before the HUD pass (-1: no HUD pass yet) */
    int origin[3], window[4];       /* the game's screen origin [8602],[8604] and clip window [85FA],[85FC],[85FE],[8600]; origin[2]: the row of the
                                     * Macintosh's horizon when the frame is seen through its camera (scene_camera), else 0 */
};

/* The Macintosh graphics (R144): the scene goes under the Macintosh's cockpit and head-up display, so it is seen through its camera.
 * That one's picture is 640 x 480, a point at x, y, z in column 319 + 512 x / z and row 108 + 512 y / z (240 in a view without the
 * cockpit's window), with y in square pixels: ours is y * 3 / 4 for the 320 x 200 picture, so its world stands 10/9 as tall. */
static volatile int g_mac_camera;
void remaster_live_set_mac_camera(int on) { g_mac_camera = on != 0; }
int remaster_live_done_mac(const remaster_live *r) { return r && r->have_done && r->done_origin[2]; }
typedef struct { double cx, cy, sx, sy; } scene_camera;
static scene_camera camera_of(const int origin[3], double ux, double uy, double xoff)
{
    scene_camera c = { origin[0] * ux + xoff, origin[1] * uy, 256.0 * ux, 256.0 * uy };      /* the game's origin, in its 320 x 200 pixels */
    if (origin[2]) { c.cx = 319.5 / 2 * ux + xoff; c.cy = (origin[2] + 0.5) * 200 / 480 * uy; c.sy *= 10.0 / 9; }
    return c;
}
/* What the Macintosh's effects are painted with: its own colours 50h to 5Fh, and its tracers' pens, 4Bh and 3Ch. Nothing in the world has
 * these numbers: a model's materials are 00h to 0Fh, 13h, and 60h up with their shades, and the game's own effects are not drawn then. The
 * last is the flickering colour of fires and exhausts, number 0Dh of the models: the Macintosh's 0Fh. */
static uint32_t g_mac_colour[19];
void remaster_live_set_mac_colours(const uint32_t c[19]) { memcpy(g_mac_colour, c, sizeof g_mac_colour); }
/* The picture under a scene that is shown whole (the Macintosh's cockpit comes over it later): w x h pixels, every one the scene's. */
static struct { uint8_t *src, *tag; int w, h; } g_whole;
static int whole_picture(int w, int h)
{
    if (g_whole.w != w || g_whole.h != h) {
        const size_t n = (size_t)w * h;
        free(g_whole.src); free(g_whole.tag);
        g_whole.src = (uint8_t *)calloc(n, 1); g_whole.tag = (uint8_t *)malloc(n);
        g_whole.w = w; g_whole.h = h;
        if (g_whole.tag) memset(g_whole.tag, DT_MODEL_SOLID, n);
        if (!g_whole.src || !g_whole.tag) g_whole.w = 0;
    }
    return g_whole.w != 0;
}
int remaster_live_whole_is(const uint8_t *src) { return g_whole.w && src == g_whole.src; }

remaster_live *remaster_live_new(int w, int h)
{
    remaster_live *r = (remaster_live *)calloc(1, sizeof *r);
    if (!r) return NULL;
    r->scene = remaster_scene_new();
    r->hud_at = r->done_hud_at = -1;
    r->w = w; r->h = h;
    if (!r->scene) { remaster_live_free(r); return NULL; }
    return r;
}

static void expire_native_checks(remaster_live *r)
{
    while (r->nchk) {
        const unsigned i = --r->nchk;
        r->chk_empty += r->chk[i].n == 0;
        r->chk_expired++;
        free(r->chk[i].prim);
    }
}

void remaster_live_free(remaster_live *r)
{
    if (!r) return;
    expire_native_checks(r);
    if (r->chk_ok || r->chk_bad || r->chk_expired || r->chk_alloc_failed)
        fprintf(stderr, "[native-check] final: %u match, %u differ, %u expired, %u empty unmatched, %u allocation failures\n",
                r->chk_ok, r->chk_bad, r->chk_expired, r->chk_empty, r->chk_alloc_failed);
    free(r->chk);
    remaster_frame_free(&r->chk_frame);
    remaster_scene_free(r->scene);
    remaster_frame_free(&r->frame);
    remaster_frame_free(&r->done);
    free(r->far_buf.vtx); free(r->far_buf.inst);
    free(r->staged_far.vtx); free(r->staged_far.inst);
    free(r->done_far.vtx); free(r->done_far.inst);
    free(r);
}

void remaster_live_copy_begin(remaster_live *r)
{
    r->replay_copy = 1;
    expire_native_checks(r);
    remaster_frame_clear(&r->frame);
    r->far_buf.nvtx = 0; r->far_buf.ninst = 0;
    memset(&r->frame_projectiles, 0, sizeof r->frame_projectiles);
    r->pending = 0;
    r->nunits = 0;
    r->have_band = 0; r->camera_mfd = r->map_pass = 0; r->have_cam = 0; r->mfd_axis = 0.0;
    if (r->deferred) {              /* the done frame stays as the worker has it; the copy's result is staged and committed later */
        r->have_staged = 0; remaster_frame_clear(&r->staged); r->copy_open = 1;
        r->staged_hud_set = 0;
        r->frame_complete = 0;
    } else {
        r->have_done = 0;
        r->frame_complete = r->done_complete = 0;
        remaster_frame_clear(&r->done);
        r->done_hud_at = -1;
    }
    r->hud_at = -1;
}

static void stage_frame(remaster_live *r)
{
    remaster_frame tmp = r->staged; r->staged = r->frame; r->frame = tmp;
    { remaster_far_buf tf = r->staged_far; r->staged_far = r->far_buf; r->far_buf = tf; }
    memcpy(r->staged_band, r->band_rec, sizeof r->staged_band);
    r->staged_have_band = r->have_band; r->have_staged = r->staged.n > 0;
    memcpy(r->staged_cam, r->cam_rec, sizeof r->staged_cam); r->staged_have_cam = r->have_cam;
    memcpy(r->staged_eye, r->eye, sizeof r->eye); r->staged_height = r->height; r->staged_forward = r->forward;
    r->staged_complete = r->frame_complete;
    r->staged_projectiles = r->frame_projectiles;
    memcpy(r->staged_origin, r->origin, sizeof r->origin); memcpy(r->staged_window, r->window, sizeof r->window);
    r->staged_hud_at = r->hud_at; r->staged_hud_set = 1;
}

int remaster_live_end_hold(remaster_live *r)
{
    if (!r || !r->deferred || !r->copy_open) return 0;
    if (r->camera_mfd || r->map_pass) return r->have_staged;      /* the view's own pass is over and was staged when this one began */
    if (!r->frame.n || r->hud_at < 0 || !r->have_band) return 0;
    stage_frame(r);
    return r->have_staged;
}

int remaster_live_end_cut(remaster_live *r)
{
    if (!r || !r->deferred || !r->copy_open) return 0;
    if (r->camera_mfd || r->map_pass) return r->have_staged;
    if (!r->frame.n || !r->have_band) return 0;
    stage_frame(r);
    return r->have_staged;
}

void remaster_live_set_deferred(remaster_live *r, int on) { if (r) r->deferred = on != 0; }

/* Deferred mode: make the copy's finished frame the one a composite uses, exactly as the end of a copy did without deferral (a copy that completed
 * no frame leaves the done frame empty). Call it only while no composite is reading the done frame. */
void remaster_live_commit(remaster_live *r)
{
    if (!r || !r->deferred || !r->copy_open) return;
    r->copy_open = 0;
    if (r->have_staged) {
        remaster_frame tmp = r->done; r->done = r->staged; r->staged = tmp;
        { remaster_far_buf tf = r->done_far; r->done_far = r->staged_far; r->staged_far = tf; }
        memcpy(r->done_band, r->staged_band, sizeof r->done_band);
        r->done_have_band = r->staged_have_band; r->have_done = r->done.n > 0;
        memcpy(r->done_cam, r->staged_cam, sizeof r->done_cam); r->done_have_cam = r->staged_have_cam;
        memcpy(r->done_eye, r->staged_eye, sizeof r->done_eye); r->done_height = r->staged_height; r->done_forward = r->staged_forward;
        r->done_complete = r->staged_complete;
        r->done_projectiles = r->staged_projectiles;
        memcpy(r->done_origin, r->staged_origin, sizeof r->origin); memcpy(r->done_window, r->staged_window, sizeof r->window);
        if (r->staged_hud_set) { r->done_hud_at = r->staged_hud_at; r->staged_hud_set = 0; }
        r->have_staged = 0;
    } else {
        remaster_frame_clear(&r->done); r->have_done = 0; r->done_complete = 0;
    }
}

unsigned remaster_live_arm(remaster_live *r, machine_t *m, uint16_t load_seg)
{
    (void)r;
    const unsigned base = m->exec_hook_n;
    for (unsigned k = 0; k < 5 && m->exec_hook_n < EXEC_HOOKS_LIVE_MAX; k++) {
        m->exec_hook[m->exec_hook_n].cs = (uint16_t)(load_seg + WATCH[k].seg);
        m->exec_hook[m->exec_hook_n].ip = WATCH[k].ip;
        m->exec_hook_n++;
    }
    return base;
}

static uint16_t peek16(const machine_t *m, uint16_t seg, uint16_t off)
{
    const uint32_t at = ((uint32_t)seg << 4) + off;
    return (uint16_t)(m->mem[at & 0xFFFFF] | m->mem[(at + 1) & 0xFFFFF] << 8);
}

static uint32_t dac_colour(const machine_t *m, unsigned index);
static void poke16(machine_t *m, uint16_t seg, uint16_t off, uint16_t v);

/* A colour word as the original's fill reads it (model_fill, VGAME 1377:0B09 with model_fill_begin 1377:01E0; the code is
 * documented in src/matched/matched.c). The high byte is the style: FF one colour (the low byte; a low byte of A0h or
 * more is darkened by the object's [48C4], never below its band base, low byte & F0); below FB a colour pair dithered
 * across columns and swapped on odd rows (here the two palette entries blended); FE AND, FD OR and FC stipple (here
 * drawn as the low byte's colour); FB clears without drawing (returns 0: nothing to paint). */
static int word_colour(const machine_t *m, unsigned word, unsigned darken, uint32_t *out)
{
    const unsigned ah = word >> 8 & 255, al = word & 255;
    if (ah == 0xFB) return 0;
    if (ah == 0xFF) {
        unsigned pixel = al;
        if (al >= 0xA0) {
            const unsigned base = al & 0xF0;
            pixel = al >= darken + base ? al - darken : base;      /* al - darken, not below the band base */
        }
        *out = dac_colour(m, pixel);
        return 1;
    }
    if (ah > 0xFB) { *out = dac_colour(m, al); return 1; }
    const uint32_t a = dac_colour(m, ah), b = dac_colour(m, al);
    *out = 0xFF000000u | ((((a >> 16 & 255) + (b >> 16 & 255)) / 2) << 16) | ((((a >> 8 & 255) + (b >> 8 & 255)) / 2) << 8) |
           (((a & 255) + (b & 255)) / 2);
    return 1;
}

/* The fill style of a colour word and the palette index it stands for: 0 solid (index in *idx), 1 AND, 2 OR, 3 stipple (value
 * in *idx), -1 nothing drawn (FBh). Shaded colours are darkened as word_colour says. */
/* R35: lines and dots of objects drawn beyond the original's reach shrink with distance. The original draws a terrain model only while its depth is
 * under 8191 units of its own ring (z >> 14 in the drawn level's units, then >> shrink); beyond that the width is one game pixel x reach / depth,
 * never under one screen pixel. Anything within reach keeps the full width. R185 added moving objects and one
 * limit for all rings (moving_reach, scenery_reach; docs/line-and-dot-sizes.md lists every line and dot with its size). The setting Far light size
 * (remaster_live_set_far_light_size). */
static int g_far_light_size = -1;
void remaster_live_set_far_light_size(int perspective)
{
    g_far_light_size = perspective != 0;
}
static int far_light_size(void)
{
    if (g_far_light_size < 0) remaster_live_set_far_light_size(1);     /* first use: the default */
    return g_far_light_size;
}
int remaster_live_far_light_size(void) { return far_light_size(); }
static double far_width(const remaster_prim *p, int k0, int k1, double width)
{
    return remaster_far_width(p, k0, k1, width, far_light_size());
}

/* the game's palette entry as 0xAARRGGBB; the DAC holds six bits a channel */
static const uint8_t *g_palette_override;                /* the composite on the present worker reads the frame's own palette, never the live machine's (which runs meanwhile); a plain variable, not thread-local: the composite's row helpers read it too */
void remaster_live_set_palette(const uint8_t *dac) { g_palette_override = dac; palette_fade_pin(dac != NULL); }   /* and the dusk fade, for the whole composite */
static F117_TLS const uint8_t *g_palette_thread;         /* the pipeline's setup thread reads its own picture's palette while the compose thread reads the previous one's */
void remaster_live_set_palette_thread(const uint8_t *dac) { g_palette_thread = dac; palette_fade_pin_thread(dac != NULL); }
/* The thread that runs a copy (the main thread) never uses the override: it belongs to the composite on the worker, which may be running at the same time
 * (the copy overlaps the previous picture's composite), and a copy's colours come from its own machine's palette, as when nothing overlapped. */
static F117_TLS int g_override_ignored;
void remaster_live_ignore_palette_override(int on) { g_override_ignored = on; }
static uint32_t dac_colour(const machine_t *m, unsigned index)
{
    const uint8_t *ov = g_override_ignored ? NULL : g_palette_thread ? g_palette_thread : g_palette_override;
    if (g_mac_camera && g_mac_colour[0] && ((index >= 0x50 && index < 0x60) || index == 0x4B || index == 0x3C || index == 0x0D))
        return g_mac_colour[index >= 0x50 ? index - 0x50 : index == 0x4B ? 16 : index == 0x3C ? 17 : 18];
    return palette_fade_colour(ov ? ov : m->dac, index);    /* the dusk fade's colour while the entry fades, else v << 2 | v >> 4 */
}


static uint32_t mean_colour(uint32_t a, uint32_t b)
{
    return 0xFF000000u | ((((a >> 16 & 255) + (b >> 16 & 255)) / 2) << 16) | ((((a >> 8 & 255) + (b >> 8 & 255)) / 2) << 8) |
           (((a & 255) + (b & 255)) / 2);
}

/* R182, a picture shared among workers: the rows each primitive can touch, so a row tile passes over the others, and the pass that only lists the faces
 * (faces_of_part: the worker, -1 when drawing). NULL: everything is looked at and drawn, as with one worker. */
typedef struct { int lo, hi; } prim_rows;
enum { ROWS_BLOCK = 32 };      /* so many primitives in a row also have one common range (blocks, fr->n / ROWS_BLOCK + 1 of them), so most are passed over together */
typedef struct { const prim_rows *blocks, *rows; int faces_of_part, parts; } scene_cull;
static inline int rows_miss(prim_rows r, int lo, int hi) { return r.hi < lo || r.lo >= hi; }

/* Draw the sky and ground bands, then the primitives of a frame, into t (w and h set). ux and uy are the target's pixels
 * per pixel of the game's 320 x 200 picture across and down: h/240 and h/200 for a picture at the 4:3 shape, N and N for the
 * picture N times finer that --present rerun keeps (320N x 200N, stretched to 4:3 later). */
static void draw_scene_ex(const machine_t *m, remaster_target *t, const remaster_frame *fr, const int32_t band_rec[],
                          int have_band, const int origin[3], const int window[4], double ux, double uy, double xoff, int wide, int stage,
                          double *timing, int *late_palette_safe, const scene_cull *cull);

/* xoff is the target pixel at which the game's own 320-pixel-wide picture starts, and wide asks for the world to fill the
 * target: the bands run off every side and nothing is cut at the game's clip window. stage 0 draws everything; when workers share
 * the rows, stages 1, 2 and 3 are run one after another, each on every worker (the lights' depth test reads the rows above and
 * below, so a stage must be finished everywhere before the next starts): 1 the clear, the bands and the polygons, 2 the whole-line
 * pass, 3 the ordinary line pass and the mask outside the game's window. */
static void draw_scene_ex(const machine_t *m, remaster_target *t, const remaster_frame *fr, const int32_t band_rec[],
                          int have_band, const int origin[3], const int window[4], double ux, double uy, double xoff, int wide, int stage,
                          double *timing, int *late_palette_safe, const scene_cull *cull)
{
    const int list_faces = cull && cull->faces_of_part >= 0;
    const prim_rows *rows = cull && !list_faces && !late_palette_safe ? cull->rows : NULL;
    const prim_rows *blocks = rows ? cull->blocks : NULL;
    const int tile_lo = remaster_row_lo(t), tile_hi = remaster_row_hi(t);
    const int do1 = stage == 0 || stage == 1, do2 = stage == 0 || stage == 2, do3 = stage == 0 || stage == 3;
    const double tq0 = timing ? now_ms() : 0.0;
    const int game[3] = { origin[0], origin[1], 0 };
    const scene_camera eye = camera_of(origin, ux, uy, xoff), flat = camera_of(game, ux, uy, xoff);     /* flat: the bands are kept in the game's own pixels */
    t->cx = eye.cx; t->cy = eye.cy; t->sx = eye.sx; t->sy = eye.sy;
    t->near_z = 0x10000;
    uint32_t palette[256];
    for (unsigned i = 0; i < 256; i++) palette[i] = dac_colour(m, i);
    t->palette = palette;
    t->paint_index = REMASTER_NO_INDEX;
    if (do1) remaster_clear(t, 0xFF000000u);
    const double tq1 = timing ? now_ms() : 0.0;
    if (timing) timing[0] += tq1 - tq0;
    if (do1 && have_band && (!list_faces || remaster_face_part(t->paint_owner, cull->parts) == cull->faces_of_part)) {     /* the sky and ground bands, as far as anything: the game's own state model */
        band_state st;
        band_exact_list ex;
        band_fine_list fine;
        const int loaded = band_state_load(band_rec, BAND_REC_FINE, &st);
        const int rx = loaded ? band_exact(&st, &ex) : -1, rf = loaded && !rx ? band_fine(&st, &ex, &fine) : -1;
        if (loaded && !rx && !rf) {
            if (late_palette_safe)
                for (int q = 0; q < fine.n; q++)
                    if (fine.q[q].colour == 0x0D) *late_palette_safe = 0;
            const double far_z = 10000000.0;
            for (int q = 0; q < fine.n; q++) {
                if (!fine.q[q].valid) continue;
                remaster_v3 v[4];
                double ex[4], ey[4];
                for (int k = 0; k < 4; k++) { ex[k] = fine.q[q].x[k]; ey[k] = fine.q[q].y[k]; }
                if (wide) {                     /* the world has no edge at the clip window: a band is the strip between its two lines */
                    const double K = (double)(t->w + t->h);
                    double ux0 = ex[1] - ex[0], uy0 = ey[1] - ey[0], ux1 = ex[2] - ex[3], uy1 = ey[2] - ey[3];
                    const double l0 = sqrt(ux0 * ux0 + uy0 * uy0), l1 = sqrt(ux1 * ux1 + uy1 * uy1);
                    if (l0 > 1e-6 && l1 > 1e-6) {
                        ux0 /= l0; uy0 /= l0; ux1 /= l1; uy1 /= l1;
                        /* each line continued along its own direction, so a banked horizon stays a straight, banked horizon */
                        ex[0] -= ux0 * K; ey[0] -= uy0 * K; ex[1] += ux0 * K; ey[1] += uy0 * K;
                        ex[3] -= ux1 * K; ey[3] -= uy1 * K; ex[2] += ux1 * K; ey[2] += uy1 * K;
                        if (q % 16 == 15) {     /* the outermost band (the top of the sky, the bottom of the ground) goes on outward along its sides */
                            const double sxl = ex[3] - ex[0], syl = ey[3] - ey[0], ll = sqrt(sxl * sxl + syl * syl);
                            const double sxr = ex[2] - ex[1], syr = ey[2] - ey[1], lr = sqrt(sxr * sxr + syr * syr);
                            if (ll > 1e-6) { ex[3] += sxl / ll * K; ey[3] += syl / ll * K; }
                            if (lr > 1e-6) { ex[2] += sxr / lr * K; ey[2] += syr / lr * K; }
                        }
                    }
                }
                for (int k = 0; k < 4; k++) {   /* a screen point as a camera-space point at a very large depth */
                    v[k].x = (int32_t)((ex[k] * ux + xoff - flat.cx) * far_z / flat.sx);
                    v[k].y = (int32_t)((ey[k] * uy - flat.cy) * far_z / flat.sy);
                    v[k].z = (int32_t)far_z;
                }
                /* A smooth gradient instead of 16 flat bands: the edge between two bands takes the mean of their palette
                 * colours, the outer ends keep their own, and the colour runs linearly across each band. Corners 0 and 1
                 * are the edge nearer the horizon, 3 and 2 the farther one (band_state.h). Sky is bands 0 to 15, ground
                 * 16 to 31. */
                const int k = q % 16;
                const uint32_t own = dac_colour(m, fine.q[q].colour);
                const uint32_t before = k > 0 ? mean_colour(dac_colour(m, fine.q[q - 1].colour), own) : own;
                const uint32_t after = k < 15 && q + 1 < fine.n ? mean_colour(own, dac_colour(m, fine.q[q + 1].colour)) : own;
                const uint32_t cols[4] = { before, before, after, after };
                t->paint_index = fine.q[q].colour;      /* the flat band's palette index stands under the smooth colour */
                remaster_polygon_shaded(t, v, cols, 4);
            }
            const int recorded = remaster_trace_hook && remaster_trace_hook(REMASTER_T_ZRESET, t, NULL, 0, NULL, 0, 0.0, 0, 0);   /* recorded for the GPU: nothing was drawn, nothing to zero */
            if (!recorded && !list_faces)
                for (long i = (long)remaster_row_lo(t) * t->w; i < (long)remaster_row_hi(t) * t->w; i++) t->inv_z[i] = 0.0f;   /* the bands are behind everything */
        }
    }
    if (!list_faces && tile_lo == 0) {   /* F117_REMASTER_PROBE=X,Y (game pixels): every primitive of one frame (the 700th drawn) whose screen box holds that point, and
         * how many primitives the frame has, to see why Remastered draws nothing where the original drew something */
        static int calls;
        const char *probe = getenv("F117_REMASTER_PROBE");
        double px = 0, py = 0, bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;
        const char *pbox = getenv("F117_REMASTER_PROBE_BOX");     /* X0,Y0,X1,Y1: every primitive whose box overlaps this rectangle, not one point */
        const int use_box = pbox && sscanf(pbox, "%lf,%lf,%lf,%lf", &bx0, &by0, &bx1, &by1) == 4;
        if (use_box && !probe) probe = "0,0";
        static int probed;
        const char *from = getenv("F117_REMASTER_PROBE_FROM");        /* the first frame with anything in it at or after this clock, in place of the 700th */
        const int probe_now = from ? !probed && do1 && fr->n && m->cpu.icount >= strtoull(from, NULL, 10) : ++calls == 700;
        if (probe_now) probed = 1;
        if (do1 && probe && sscanf(probe, "%lf,%lf", &px, &py) == 2 && probe_now) {
            fprintf(stderr, "[probe] frame of %zu primitives, point %.1f,%.1f, clock %llu\n", fr->n, px, py, (unsigned long long)m->cpu.icount);
            for (size_t i = 0; i < fr->n; i++) {
                const remaster_prim *p = &fr->prim[i];
                double x0b = 1e9, x1b = -1e9, y0b = 1e9, y1b = -1e9;
                int front = 0;
                for (int k = 0; k < p->n; k++) {
                    if (p->v[k].z <= 0) continue;
                    const double sx = origin[0] + 256.0 * p->v[k].x / p->v[k].z, sy = origin[1] + 256.0 * p->v[k].y / p->v[k].z;
                    if (sx < x0b) x0b = sx; if (sx > x1b) x1b = sx; if (sy < y0b) y0b = sy; if (sy > y1b) y1b = sy;
                    front++;
                }
                if (front < p->n) { x0b = -1e9; x1b = 1e9; }      /* partly behind the eye: its box is unknown, show it */
                if (use_box ? (!front || x1b < bx0 || x0b > bx1 || y1b < by0 || y0b > by1)
                            : (!front || px < x0b - 1.5 || px > x1b + 1.5 || py < y0b - 1.5 || py > y1b + 1.5)) continue;
                uint32_t colour = 0;
                word_colour(m, p->colour_word, p->darken, &colour);
                fprintf(stderr, "[probe] prim %zu model %u kind %d n %d word %04X colour %06X behind %d box x %.1f..%.1f y %.1f..%.1f z %d inv %.6f true %.0f owner %08X flat %u\n",
                        i, (unsigned)p->model, (int)p->kind, p->n, (unsigned)p->colour_word, (unsigned)(colour & 0xFFFFFF), p->n - front, x0b, x1b, y0b, y1b, front ? (int)p->v[0].z : 0, p->inv_depth_scale, front ? (double)p->v[0].z / (p->inv_depth_scale > 0.0 ? p->inv_depth_scale : 1.0) : 0.0, p->owner, (unsigned)p->flat);
                if (p->kind == SCENE_LINES || p->kind == SCENE_DOTS)
                    for (int k = 0; k < p->n; ++k)
                        fprintf(stderr, "[probe]   vertex %d: %d,%d,%d\n", k, p->v[k].x, p->v[k].y, p->v[k].z);
            }
        }
    }
    const double tq2 = timing ? now_ms() : 0.0;
    if (timing) timing[1] += tq2 - tq1;
    for (size_t i = 0; do1 && i < fr->n; i++) {
        if (rows) {
            if (i % ROWS_BLOCK == 0 && rows_miss(blocks[i / ROWS_BLOCK], tile_lo, tile_hi)) { i += ROWS_BLOCK - 1; continue; }
            if (rows_miss(rows[i], tile_lo, tile_hi)) continue;
        }
        const remaster_prim *p = &fr->prim[i];
        if (list_faces && (p->kind != SCENE_POLYGON || remaster_face_part(p->owner, cull->parts) != cull->faces_of_part)) continue;
        t->inv_depth_scale = p->inv_depth_scale;
        /* Ground can pass directly under the camera. Clipping it at the
         * model near plane exposes the background below it in tall margins. */
        t->near_z = p->flat ? remaster_ground_near_z(p->inv_depth_scale) : 0x10000;
        uint32_t colour;
        if (!word_colour(m, p->colour_word, p->darken, &colour)) continue;
        unsigned idx = 0;
        const int style = word_style(p->colour_word, p->darken, &idx);
        /* Indexed fills and strokes can defer their colour. Gradients, mixed colours and
         * stipple blend colours before resolve, so those scenes must use the late setup. */
        if (late_palette_safe) {
            const unsigned high = p->colour_word >> 8 & 255, low = p->colour_word & 255;
            if ((high < 0xFB && (high == 0x0D || low == 0x0D)) ||
                (style == 3 && p->kind == SCENE_POLYGON && p->n >= 3)) *late_palette_safe = 0;
        }
        const double line_w = ux > 1.0 ? ux : 1.0;                    /* one of the original's pixels, at least one of ours */
        if (list_faces && style >= 1) continue;
        if (p->kind == SCENE_POLYGON && p->n >= 3 && style >= 1) {     /* AND, OR, stipple: combine with what is under it */
            remaster_polygon_logic(t, p->v, p->n, style == 1 ? REMASTER_AND : style == 2 ? REMASTER_OR : REMASTER_STIPPLE, idx | (unsigned)p->alpha << 8);
            continue;
        }
        if (t->line_strong && (p->kind == SCENE_LINES || p->kind == SCENE_DOTS)) continue;      /* drawn after the polygons, below */
        t->paint_index = (uint16_t)idx;
        t->paint_owner = p->owner;                     /* the object and face the lines and dots on it belong to */
        {   static int show = -1;                       /* F117_FLAT_SHOW=1 (diagnostic): the level polygons in magenta */
            if (show < 0) show = getenv("F117_FLAT_SHOW") != NULL;
            if (show && p->flat) colour = 0xFFFF00FFu;
        }
        if (p->kind == SCENE_POLYGON && p->n >= 3) remaster_polygon(t, p->v, p->n, colour);
        else if (p->kind == SCENE_LINES)
            for (int k = 0; k + 1 < p->n; k++) remaster_line(t, p->v[k], p->v[k + 1], far_width(p, k, k + 1, line_w), colour);
        else if (p->kind == SCENE_DOTS)
            for (int k = 0; k < p->n; k++) remaster_line(t, p->v[k], p->v[k], far_width(p, k, k, line_w * 1.5), colour);
    }
    const double tq3 = timing ? now_ms() : 0.0;
    if (timing) timing[2] += tq3 - tq2;
    if (t->line_strong) {                       /* the lines, after the polygons: whole (huge bias) into line_strong, then as the depth allows */
        const size_t px = (size_t)(remaster_row_hi(t) - remaster_row_lo(t)) * t->w, off = (size_t)remaster_row_lo(t) * t->w;   /* this call's rows */
        static int decal = -1;
        if (decal < 0) { const char *e = getenv("F117_LINES"); decal = !(e && !strcmp(e, "old")); }
        /* Both decal passes use the same polygon depth and stroke order.
         * Only the legacy slope rules can produce a different whole line. */
        int any_bright = 0;
        for (size_t i = 0; !decal && i < fr->n && !any_bright; i++) {
            const remaster_prim *p = &fr->prim[i];
            uint32_t c;
            if ((p->kind == SCENE_LINES || p->kind == SCENE_DOTS) && word_colour(m, p->colour_word, p->darken, &c))
                any_bright = (int)(c >> 16 & 255) + (int)(c >> 8 & 255) + (int)(c & 255) > 200;
        }
        if (any_bright && do2) {                         /* the whole-line copy starts as the polygons alone */
            memcpy(t->line_strong + off, t->color + off, px * 4);
            memcpy(t->line_tmp_z + off, t->inv_z + off, px * 4);
        }
        t->line_order = 1;
        for (int pass = any_bright ? 0 : 1; pass < 2; pass++) {
            if (pass == 0 ? !do2 : !do3) continue;
            if (t->stroke_z && !g_record_only) memset(t->stroke_z + off, 0, px * sizeof *t->stroke_z);
            uint32_t *c0 = t->color; float *z0 = t->inv_z;
            if (pass == 0) { t->color = t->line_strong; t->inv_z = t->line_tmp_z; t->line_ref_z = z0; }
            else { t->line_bias = 0.0; t->line_slope = 0.0; t->line_ref_z = NULL; t->line_decal = 0; }   /* the ordinary pass has no slope allowance */
            for (size_t i = 0; i < fr->n; i++) {
                if (rows) {
                    if (i % ROWS_BLOCK == 0 && rows_miss(blocks[i / ROWS_BLOCK], tile_lo, tile_hi)) { i += ROWS_BLOCK - 1; continue; }
                    if (rows_miss(rows[i], tile_lo, tile_hi)) continue;
                }
                const remaster_prim *p = &fr->prim[i];
                uint32_t colour;
                if (p->kind != SCENE_LINES && p->kind != SCENE_DOTS) continue;
                if (!word_colour(m, p->colour_word, p->darken, &colour)) continue;
                const int dark = (int)(colour >> 16 & 255) + (int)(colour >> 8 & 255) + (int)(colour & 255) <= 200;   /* dark: never taken whole, but drawn whole over an earlier bright line (a flag over its pole) as the original's order has it */
                unsigned idx = 0;
                word_style(p->colour_word, p->darken, &idx);
                const double line_w = ux > 1.0 ? ux : 1.0;
                t->paint_index = (uint16_t)idx;
                t->inv_depth_scale = p->inv_depth_scale;
                t->near_z = p->flat ? remaster_ground_near_z(p->inv_depth_scale) : 0x10000;
                /* Lines and dots are decals on the face they belong to (remaster_raster.h, line_decal): over their own face, over the
                 * faces of their own object unless clearly nearer, and behind anything else that is nearer, in both passes.
                 * F117_LINES=old (diagnostic) restores the earlier rules: whole lines with a 50x bias, lights by the ground's slope. */
                t->paint_owner = p->owner;
                if (decal) { t->line_decal = 1; t->line_bias = 1.0; t->line_slope = 0.0; }
                else if (pass == 0) {
                    int point = p->kind == SCENE_DOTS;               /* a light is a line from a point to itself */
                    if (p->kind == SCENE_LINES) {
                        point = 1;
                        for (int k = 1; k < p->n && point; k++) point = p->v[k].x == p->v[0].x && p->v[k].y == p->v[0].y && p->v[k].z == p->v[0].z;
                    }
                    if (!point || dark) { t->line_bias = 50.0; t->line_slope = 0.0; }
                    else { t->line_bias = 1.01; t->line_slope = 1.0 + (ux > 1.0 ? ux : 1.0); }
                }
                if (p->kind == SCENE_LINES) for (int k = 0; k + 1 < p->n; k++) remaster_line(t, p->v[k], p->v[k + 1], far_width(p, k, k + 1, line_w), colour);
                else for (int k = 0; k < p->n; k++) remaster_line(t, p->v[k], p->v[k], far_width(p, k, k, line_w * 1.5), colour);
            }
            t->color = c0; t->inv_z = z0;
        }
        t->line_bias = 0.0; t->line_slope = 0.0; t->line_ref_z = NULL; t->line_order = 0; t->line_decal = 0;
        if (!any_bright && do3 && !g_record_only) memcpy(t->line_strong + off, t->color + off, px * 4);   /* no whole lines: equal to the final picture, so nothing is taken from it */
    }
    if (timing) timing[3] += now_ms() - tq3;
    if (!wide && do3) {                         /* nothing outside the game's clip window */
        const int x0 = (int)(window[0] * ux), x1 = (int)((window[2] + 1) * ux);
        const int y0 = (int)(window[1] * uy), y1 = (int)((window[3] + 1) * uy);
        if (remaster_trace_hook) { const remaster_v3 box[2] = { { x0, y0, 0 }, { x1, y1, 0 } }; remaster_trace_hook(REMASTER_T_WINDOW, t, box, 2, NULL, 0, 0.0, 0, 0); }
        for (int y = remaster_row_lo(t); y < remaster_row_hi(t); y++)
            for (int x = 0; x < t->w; x++)
                if (x < x0 || x >= x1 || y < y0 || y >= y1) t->color[(long)y * t->w + x] = 0xFF000000u;
    }
}


/* Pixels the game's own fine picture (--present rerun) has for the 3D view (model polygons, the sky and ground strips, and their fallbacks):
 * the ones Remastered replaces. Strokes, text, sprites and blits (the HUD, the panels, the cockpit art) stay. */
static int is_scene_tag(uint8_t tag) { return (tag >= DT_MODEL_SOLID && tag <= DT_SPAN_SHADE) || tag == DT_BAND_STATE; }
/* The tags of span-rasteriser fills: the sky and ground strips, drawn from the band state (DT_BAND_STATE, band_state.h) or
 * refined/coarse (and the map regions, which lie outside the 3D window). */
static int is_span_tag(uint8_t tag) { return tag == DT_SPANPOLY_FINE || tag == DT_BAND_STATE || (tag >= DT_SPAN_NOT_POLY && tag <= DT_SPAN_SHADE); }

/* The nearest of the 256 palette entries (six-bit channels) to an 0xAARRGGBB colour, with a small cache. */
/* The cache is keyed by the palette's contents (a hash of its 768 bytes, made when a worker starts its share), not its address: the same
 * buffer holds a different palette every few pictures, and a stale answer would depend on what was asked before. The entries are compared as they
 * are shown (palette_fade.h: the dusk fade, the Macintosh's nights), since the colour asked for is one that is shown. */
static F117_TLS const uint8_t *g_np_dac;
static F117_TLS uint8_t g_np_rgb[768];
static F117_TLS uint64_t g_np_key;
static void nearest_reset(void) { g_np_dac = NULL; }
static uint8_t nearest_index(const uint8_t *dac, uint32_t c)
{
    static F117_TLS struct { uint32_t colour; uint8_t index; uint8_t valid; uint64_t palette; } cache[4096];
    if (g_np_dac != dac) {
        uint64_t h = 1469598103934665603ull;
        palette_fade_expand8(dac, g_np_rgb);
        for (int i = 0; i < 768; i++) h = (h ^ g_np_rgb[i]) * 1099511628211ull;
        g_np_key = h | 1;
        g_np_dac = dac;
    }
    const unsigned slot = (c * 2654435761u) >> 20 & 4095;
    if (cache[slot].valid && cache[slot].colour == c && cache[slot].palette == g_np_key) return cache[slot].index;
    const int cr = (int)(c >> 16 & 255), cg = (int)(c >> 8 & 255), cb = (int)(c & 255);
    unsigned best = 0;
    long bestd = -1;
    for (unsigned i = 0; i < 256; i++) {
        const int r = g_np_rgb[i * 3], g = g_np_rgb[i * 3 + 1], b = g_np_rgb[i * 3 + 2];
        const long d = (long)(r - cr) * (r - cr) + (long)(g - cg) * (g - cg) + (long)(b - cb) * (b - cb);
        if (bestd < 0 || d < bestd) { bestd = d; best = i; }
    }
    cache[slot].colour = c; cache[slot].index = (uint8_t)best; cache[slot].valid = 1; cache[slot].palette = g_np_key;
    return (uint8_t)best;
}

/* The picture's rows are shared among workers when the host offers them (remaster_live_set_parallel). */
static void (*g_par)(void (*fn)(void *, int), void *arg, int parts);
static int g_par_parts = 1;
void remaster_live_set_parallel(void (*run)(void (*fn)(void *, int), void *arg, int parts), int parts)
{
    g_par = run;
    g_par_parts = !run || parts < 1 ? 1 : parts > REMASTER_PARTS ? REMASTER_PARTS : parts;
}

typedef struct {
    const machine_t *m;
    remaster_target base;
    const remaster_frame *fr;
    const int32_t *band;
    int have_band, wide, parts, stage;
    const int *origin, *window;
    double n, xoff;
    double ny;                  /* the target's pixels per game pixel down, when not n (the display's own size: remaster_live_set_own_size); 0: n */
    /* A worker owns its counters; only the caller combines them after all
     * stage barriers. Never update shared floating-point accumulators here. */
    double (*timing)[4];
    decal_face_cache *faces;
    int *late_palette_safe;
    prim_rows *rows;            /* R182, several workers: the blocks' ranges, then fr->n ranges, filled by scene_prepare_part */
    atom_int next_tile;         /* the next row tile nobody has taken */
} scene_job;

enum { SCENE_ROW_TILE = 16 };   /* rows a worker takes at a time: small, so a busy horizon is shared by all of them */

/* The rows of the target a primitive can touch, generous rather than exact (two rows of room, a stroke's whole width). */
static prim_rows rows_of(const remaster_prim *p, double cy, double sy, double ux, double ky)
{
    const double near_z = p->flat ? (double)(int32_t)remaster_ground_near_z(p->inv_depth_scale) : 65536.0;
    double lo = 1e300, hi = -1e300, room = 2.0;
    for (int k = 0; k < p->n; k++) {
        const int q = k + 1 < p->n ? k + 1 : 0;
        const double y0 = p->v[k].y, z0 = p->v[k].z, y1 = p->v[q].y, z1 = p->v[q].z;
        if (z0 >= near_z) { const double y = cy + sy * y0 / z0; lo = fmin(lo, y); hi = fmax(hi, y); }
        if ((z0 >= near_z) != (z1 >= near_z)) {     /* the edge meets the near plane */
            const double y = cy + sy * (y0 + (near_z - z0) / (z1 - z0) * (y1 - y0)) / near_z; lo = fmin(lo, y); hi = fmax(hi, y);
        }
    }
    if (p->kind != SCENE_POLYGON) {
        const double line_w = ux > 1.0 ? ux : 1.0;
        double width = 0.0;
        for (int k = 0; k < p->n; k++) width = fmax(width, far_width(p, k, p->kind == SCENE_LINES && k + 1 < p->n ? k + 1 : k, line_w * 1.5));
        room += width * (ky > 1.0 ? ky : 1.0);
    }
    lo = floor(lo - room); hi = ceil(hi + room);    /* nothing in front of the eye: 1e300 to -1e300, which touches no row */
    return (prim_rows){ lo < -1e9 ? -1000000000 : lo > 1e9 ? 1000000000 : (int)lo, hi < -1e9 ? -1000000000 : hi > 1e9 ? 1000000000 : (int)hi };
}

/* Before the first stage: a worker's share of the row ranges, and the faces of its share of the owners. */
static void scene_prepare_part(void *arg, int part)
{
    const scene_job *j = (const scene_job *)arg;
    const double uy = j->ny > 0 ? j->ny : j->n;
    const scene_camera eye = camera_of(j->origin, j->n, uy, j->xoff);
    const size_t n = j->fr->n, nb = n / ROWS_BLOCK + 1, from = nb * (size_t)part / (size_t)j->parts, to = nb * (size_t)(part + 1) / (size_t)j->parts;
    prim_rows *rows = j->rows + nb;
    for (size_t b = from; b < to; b++) {
        prim_rows all = { 1000000000, -1000000000 };
        for (size_t i = b * ROWS_BLOCK; i < n && i < (b + 1) * ROWS_BLOCK; i++) {
            rows[i] = rows_of(&j->fr->prim[i], eye.cy, eye.sy, j->n, j->base.pen_ky);
            if (rows[i].lo < all.lo) all.lo = rows[i].lo;
            if (rows[i].hi > all.hi) all.hi = rows[i].hi;
        }
        j->rows[b] = all;
    }
    remaster_target t = j->base;
    const scene_cull cull = { NULL, NULL, part, j->parts };
    remaster_faces_shared(j->faces, j->parts, part, REMASTER_FACES_LIST);
    draw_scene_ex(j->m, &t, j->fr, j->band, j->have_band, j->origin, j->window, j->n, uy, j->xoff, j->wide, 1, NULL, NULL, &cull);
    remaster_faces_shared(NULL, 0, 0, REMASTER_FACES_OWN);
    remaster_faces_use(NULL);
}

static void scene_rows_part(void *arg, int part)
{
    scene_job *j = (scene_job *)arg;
    const double uy = j->ny > 0 ? j->ny : j->n;
    double *timing = j->timing ? j->timing[part] : NULL;
    remaster_target t = j->base;
    if (j->parts > 1) {
        /* Rows are taken a few at a time by whichever worker is free, so the narrow, busy horizon is spread over all of them. A stage still
         * finishes all rows before any worker starts the next stage. */
        const scene_cull cull = { j->rows, j->rows + j->fr->n / ROWS_BLOCK + 1, -1, j->parts };
        remaster_faces_shared(j->faces, j->parts, part, REMASTER_FACES_READY);
        for (int row; (row = (int)(atom_next(&j->next_tile) - 1) * SCENE_ROW_TILE) < t.h; ) {
            t = j->base;        /* every tile starts from the base state, as the untiled call does: a draw leaves paint_owner and the line state set,
                                 * and the sky and ground bands, which set no owner, would otherwise be recorded under the previous tile's last owner */
            t.y_lo = row;
            t.y_hi = row + SCENE_ROW_TILE < t.h ? row + SCENE_ROW_TILE : t.h;
            draw_scene_ex(j->m, &t, j->fr, j->band, j->have_band, j->origin, j->window, j->n, uy, j->xoff, j->wide, j->stage, timing, j->late_palette_safe, &cull);
        }
        remaster_faces_shared(NULL, 0, 0, REMASTER_FACES_OWN);
        return;
    }
    void *previous_faces = remaster_faces_use(j->faces ? &j->faces[part] : NULL);
    draw_scene_ex(j->m, &t, j->fr, j->band, j->have_band, j->origin, j->window, j->n, uy, j->xoff, j->wide, j->stage, timing, j->late_palette_safe, NULL);
    remaster_faces_use(previous_faces);
}

static void run_parts(void (*fn)(void *, int), void *arg, int parts)
{
    if (parts > 1 && g_par) g_par(fn, arg, parts);
    else fn(arg, 0);
}

typedef struct {
    const uint8_t *src, *tag, *dac;
    uint8_t *dst, *mask;
    uint32_t *rgb, *wide_out;
    const remaster_target *t;
    int w, h, tw, xoff, wide, x0, x1, y0, y1, parts, complete;
    long replaced[REMASTER_PARTS], kept[REMASTER_PARTS][64];
} replace_job;

/* A whole line (the strong pass draws every line at any depth) is taken only where it is not clearly behind a nearer surface: a line that
 * belongs to a surface (a door line on its wall, a marking on the ground) lies at about the surface's depth, but the horizon line is far
 * behind a jet or a hangar and must not show through its thin parts (a tail, a wing). The weak pass left the surface's depth in inv_z where it
 * rejected the line; the strong pass left the line's own depth in line_tmp_z. 1/z: the line is behind when its value is under 0.9 of the
 * surface's. */
static int line_behind_surface(const remaster_target *t, long ti)
{
    if (!t->line_tmp_z) return 0;
    const float surface = t->inv_z[ti], line = t->line_tmp_z[ti];
    return surface > 0.0f && line > 0.0f && line < surface * 0.9f;
}

/* One worker's rows of the replace loop (and of the wide picture): every pixel depends only on its own row and on read-only buffers. */
static void replace_part(void *arg, int part)
{
    replace_job *j = (replace_job *)arg;
    nearest_reset();
    const uint8_t *src = j->src, *tag = j->tag, *dac = j->dac;
    uint8_t *dst = j->dst, *mask = j->mask;
    uint32_t *rgb = j->rgb, *wide_out = j->wide_out;
    const remaster_target t = *j->t;
    const int w = j->w, h = j->h, tw = j->tw, xoff = j->xoff, wide = j->wide, x0 = j->x0, x1 = j->x1, y0 = j->y0, y1 = j->y1;
    const int rlo = h * part / j->parts, rhi = h * (part + 1) / j->parts;
    int ry0 = y0 < 0 ? 0 : y0, ry1 = y1 < h ? y1 : h;
    if (ry0 < rlo) ry0 = rlo;
    if (ry1 > rhi) ry1 = rhi;
    long kept_hist[64] = { 0 };
    long replaced = 0;
    for (int y = ry0; y < ry1; y++)
        for (int x = x0 < 0 ? 0 : x0; x < x1 && x < w; x++) {
            const long i = (long)y * w + x, ti = (long)y * tw + x + xoff;     /* i: the game's picture; ti: the same pixel on the canvas */
            /* A complete reconstructed scene owns its background as well as
             * its surfaces. Retaining a native polygon where a corrected
             * shoreline moved away would paste the old shore back over the
             * new ground and make the centre disagree with the margins.
             * Incomplete captures retain the older conservative fallback. */
            /* Remastered owns model outlines even where its depth test removed the line.
             * Requiring geometry here resurrects the original's stale door strips on
             * the ground just outside the hangar's new silhouette. */
            const int outline = tag[i] == DT_OUTLINE_FINE || tag[i] == DT_OUTLINE_COARSE;
            /* Strokes keep polygon depth read-only. Their own coverage must
             * still replace original model pixels where a light or pole
             * extends beyond the new polygon silhouette. Otherwise an old
             * polygon row cuts a stripe through the correctly drawn light. */
            if ((is_scene_tag(tag[i]) || outline) &&
                (j->complete || outline || t.inv_z[ti] > 0.0f || (t.stroke_z && t.stroke_z[ti] > 0.0f) || is_span_tag(tag[i]))) {
                uint32_t col = t.color[ti];
                /* Only bright lines (the doors' yellow, the lights, the runway markings): the dark dots and lines the original draws
                 * behind a door must stay behind it. */
                const uint32_t ls = t.line_strong[ti];
                const int bright = (int)(ls >> 16 & 255) + (int)(ls >> 8 & 255) + (int)(ls & 255) > 200;
                if (bright && ls != col && !line_behind_surface(&t, ti)) {   /* a line pixel the depth test shortened: whole where the original drew a line next to it */
                    int near_line = 0;
                    /* The original's lines and lights can lag one logic step behind the polygons (stale projection records): up to
                     * about four of its pixels, twelve of ours, from where Remastered draws them. */
                    for (int dy = -12; dy <= 12 && !near_line; dy++)
                        for (int dx = -12; dx <= 12; dx++) {
                            const int yy = y + dy, xx = x + dx;
                            if (yy < 0 || yy >= h || xx < 0 || xx >= w) continue;
                            const long ni = (long)yy * w + xx;
                            const uint8_t tg = tag[ni];
                            if (tg != DT_OUTLINE_FINE && tg != DT_OUTLINE_COARSE) continue;
                            /* the original's line pixel must be this line's colour (the doors' yellow beside the doors' yellow, a
                             * light beside its light), or a line the original hides would show */
                            const unsigned oc = src[ni];
                            const uint32_t os = palette_fade_colour(dac, oc) & 0xFCFCFCu;       /* as it is shown, like the line's */
                            const int dr = (int)(os >> 16) - (int)(ls >> 16 & 255), dg = (int)(os >> 8 & 255) - (int)(ls >> 8 & 255),
                                      db = (int)(os & 255) - (int)(ls & 255);
                            if (abs(dr) + abs(dg) + abs(db) < 96) { near_line = 1; break; }
                        }
                    if (near_line) col = ls;
                }
                dst[i] = nearest_index(dac, col);       /* the palette index, for anything that wants one */
                if (rgb && mask) { rgb[i] = col; mask[i] = 1; }   /* and the true colour, which is what is shown */
                replaced++;
            } else kept_hist[tag[i] & 63]++;
        }
    if (wide) {                                 /* the wide picture: the margins from the canvas, the middle from the composite */
        for (int y = rlo; y < rhi; y++) {
            uint32_t *row = wide_out + (long)y * tw;
            const uint32_t *col = t.color + (long)y * tw, *ls = t.line_strong + (long)y * tw;
            for (int x = 0; x < tw; x++) {
                /* The margins have no original picture to say where a line is visible, so a bright line (the doors' yellow, the lights)
                 * is taken whole there, as beside an original line in the middle; the rest is the depth-tested render. */
                const uint32_t c = ls[x];
                const int bright = (int)(c >> 16 & 255) + (int)(c >> 8 & 255) + (int)(c & 255) > 200;
                row[x] = bright && c != col[x] && !line_behind_surface(&t, (long)y * tw + x) ? c : col[x];
            }
            for (int x = 0; x < w; x++) {       /* the game's own picture, centred: Remastered's pixel where it replaced one, the original's elsewhere */
                const long i = (long)y * w + x;
                if (mask[i]) { row[xoff + x] = rgb[i]; continue; }
                const unsigned c = src[i];
                row[xoff + x] = palette_fade_colour(dac, c);
            }
        }
    }
    j->replaced[part] = replaced;
    memcpy(j->kept[part], kept_hist, sizeof kept_hist);
}

/* The wide picture at the display's own size (rw x rh, the scene drawn at that size into t) without the GPU: as replace_hw_tex.hlsl's own_size_px. Each pixel of the
 * picture is the game's own picture stretched linearly over the scene, as the display stretched the whole picture; where one of the four game pixels it is made from is the
 * scene's (the replace step's test, read at this pixel of the scene) the scene's own pixel takes that share. The scene's colour is the replace step's: a bright whole line where
 * the original drew a line of its colour nearby (in the middle) or anywhere (the margins). */
typedef struct {
    const uint8_t *src, *tag, *dac;
    uint32_t *out;
    const remaster_target *t;
    int w, h, tw, xoff, rw, rh, x0, x1, y0, y1, parts, complete, extended;      /* extended: the picture covers the canvas, and its tags do not say where the original drew a line */
} own_job;

static uint32_t own_scene_colour(const own_job *j, long ti, int gx, int gy)
{
    const remaster_target *t = j->t;
    const uint32_t col = t->color[ti], ls = t->line_strong[ti];
    const int bright = (int)(ls >> 16 & 255) + (int)(ls >> 8 & 255) + (int)(ls & 255) > 200;
    if (!bright || ls == col || line_behind_surface(t, ti)) return col;
    if (j->extended || gx < 0 || gx >= j->w) return ls;      /* the margins: no original picture to ask */
    for (int dy = -12; dy <= 12; dy++)
        for (int dx = -12; dx <= 12; dx++) {
            const int yy = gy + dy, xx = gx + dx;
            if (yy < 0 || yy >= j->h || xx < 0 || xx >= j->w) continue;
            const long ni = (long)yy * j->w + xx;
            if (j->tag[ni] != DT_OUTLINE_FINE && j->tag[ni] != DT_OUTLINE_COARSE) continue;
            const unsigned oc = j->src[ni];
            const uint32_t os = palette_fade_colour(j->dac, oc) & 0xFCFCFCu;      /* as it is shown, like the line's */
            const int dr = (int)(os >> 16) - (int)(ls >> 16 & 255), dg = (int)(os >> 8 & 255) - (int)(ls >> 8 & 255),
                      db = (int)(os & 255) - (int)(ls & 255);
            if (abs(dr) + abs(dg) + abs(db) < 96) return ls;
        }
    return col;
}

static void own_part(void *arg, int part)
{
    const own_job *j = (const own_job *)arg;
    const remaster_target *t = j->t;
    const int rlo = j->rh * part / j->parts, rhi = j->rh * (part + 1) / j->parts;
    for (int y = rlo; y < rhi; y++) {
        double sy = ((double)y + 0.5) * j->h / j->rh - 0.5;
        if (sy < 0) sy = 0;
        if (sy > j->h - 1) sy = j->h - 1;
        const int py0 = (int)sy, py1 = py0 + 1 < j->h ? py0 + 1 : py0;
        const double fy = sy - py0;
        uint32_t *row = j->out + (long)y * j->rw;
        for (int x = 0; x < j->rw; x++) {
            double sx = ((double)x + 0.5) * j->tw / j->rw - 0.5;
            if (sx < 0) sx = 0;
            if (sx > j->tw - 1) sx = j->tw - 1;
            const int px0 = (int)sx, px1 = px0 + 1 < j->tw ? px0 + 1 : px0;
            const double fx = sx - px0;
            const long ti = (long)y * j->rw + x;
            double c[3] = { 0, 0, 0 }, ws = 0;
            for (int k = 0; k < 4; k++) {
                const double wt = ((k & 1) ? fx : 1.0 - fx) * ((k & 2) ? fy : 1.0 - fy);
                if (wt <= 0.0) continue;
                const int cx = (k & 1) ? px1 : px0, cy = (k & 2) ? py1 : py0, gx = cx - j->xoff;
                int scene = 1;
                if (gx >= 0 && gx < j->w) {
                    const long i = (long)cy * j->w + gx;
                    const uint8_t tg = j->tag[i];
                    const int outline = tg == DT_OUTLINE_FINE || tg == DT_OUTLINE_COARSE;
                    scene = gx >= j->x0 && gx < j->x1 && cy >= j->y0 && cy < j->y1 && (is_scene_tag(tg) || outline) &&
                            (j->complete || outline || t->inv_z[ti] > 0.0f || (t->stroke_z && t->stroke_z[ti] > 0.0f) || is_span_tag(tg));
                    if (!scene) {
                        const unsigned oc = j->src[i];
                        const uint32_t oc32 = palette_fade_colour(j->dac, oc);
                        c[0] += wt * (oc32 >> 16 & 255); c[1] += wt * (oc32 >> 8 & 255); c[2] += wt * (oc32 & 255);
                    }
                }
                if (scene) ws += wt;
            }
            if (ws > 0.0) {
                const int gx = (int)(sx + 0.5) - j->xoff, gy = (int)(sy + 0.5);
                const uint32_t sc = own_scene_colour(j, ti, gx, gy);
                c[0] += ws * (sc >> 16 & 255); c[1] += ws * (sc >> 8 & 255); c[2] += ws * (sc & 255);
            }
            row[x] = 0xFF000000u | (uint32_t)(c[0] + 0.5) << 16 | (uint32_t)(c[1] + 0.5) << 8 | (uint32_t)(c[2] + 0.5);
        }
    }
}

/* Whether the scene owns its background as well as its surfaces (a complete reconstruction: the sky and ground bands can be rebuilt from the recorded state). */
static int scene_is_complete(const remaster_live *r)
{
    int complete = r->done_complete && r->done_have_band;
    if (complete) {
        band_state background;
        band_exact_list exact;
        band_fine_list fine;
        complete = band_state_load(r->done_band, BAND_REC_FINE, &background) &&
            !band_exact(&background, &exact) && !band_fine(&background, &exact, &fine) && fine.n > 0;
    }
    return complete;
}

/* The GPU compositor's inputs from the scene alone (not the game's picture, tags or palette): the scene's raster calls are recorded by running its drawing with the per-thread
 * hook set to skip the CPU's fill, and the window and flags are filled in. The drawing never touches the target's buffers while recording, so a stand-in target serves. 0 when
 * recording failed. palette receives the 256 colours the AND, OR and stipple fills read (the current palette). */
/* Part B (16 November 2026): the scene's raster calls are recorded in two parts on two threads. Stage 1 of draw_scene_ex (the clear, the bands and the polygons) is
 * recorded on the calling thread, stages 2 and 3 (the whole-line pass, then the ordinary line pass and the mask) on a helper thread, and the helper's records are appended to
 * the caller's: the order of a serial draw (stage 0 runs 1, 2, 3 in that order). The stages already run one after another on separate calls in the CPU compositor with the
 * target state reset for each (scene_rows_part), so neither reads state the other leaves. The recorder's state (the hook, the record buffer, the flags) is thread-local.
 * F117_RECORD_CHECK=1 records both ways every picture and compares the records byte for byte. One caller at a time (the helper's
 * job is shared). F117_RECORD_SPANS=1 passes the two consecutive spans directly to the compositor. */
static struct {
    void *th, *go, *done;
    const scene_job *sj;
    const uint8_t *palette;
    gpu_trace_rec *recs;
    size_t n, cap;
    int failed, borrow_buffer, track_depth;
    double max_inv_z;
} g_rec;
static F117_TLS gpu_trace_rec *g_line_recs;
static F117_TLS size_t g_line_cap;

#define REC_CHUNKS 16
typedef struct {
    gpu_trace_rec *poly, *line;
    size_t npoly, poly_cap, nline, line_cap;
    double max_inv_z, scale;
    int near_z, failed, late_palette_safe;
} rec_chunk;
static F117_TLS rec_chunk g_par_chunks[REC_CHUNKS];
static F117_TLS gpu_trace_span g_par_spans[1 + 2 * REC_CHUNKS];

static struct {
    void *go, *done;
    int nworkers;
    atom_int next;
    const remaster_frame *fr;
    const uint32_t *palette;
    rec_chunk *chunks;
    double cx, cy, sx, sy, line_w;
    int up;                 /* remaster_up_code */
    int track_depth, late_palette;
} g_rec_par;

static inline gpu_trace_rec *rec_chunk_push(gpu_trace_rec **arr, size_t *n, size_t *cap, int *failed)
{
    if (*n == *cap) {
        const size_t ncap = *cap ? *cap * 2 : 1024;
        gpu_trace_rec *q = (gpu_trace_rec *)realloc(*arr, ncap * sizeof *q);
        if (!q) { *failed = 1; return NULL; }
        *arr = q; *cap = ncap;
    }
    return &(*arr)[(*n)++];
}

static void rec_par_job(int k)
{
    const remaster_frame *fr = g_rec_par.fr;
    const uint32_t *palette = g_rec_par.palette;
    rec_chunk *ck = &g_rec_par.chunks[k];
    const size_t from = (size_t)((uint64_t)fr->n * (unsigned)k / REC_CHUNKS);
    const size_t to = (size_t)((uint64_t)fr->n * (unsigned)(k + 1) / REC_CHUNKS);
    const double cx = g_rec_par.cx, cy = g_rec_par.cy, sx = g_rec_par.sx, sy = g_rec_par.sy, line_w = g_rec_par.line_w;
    const int track_depth = g_rec_par.track_depth, late_palette = g_rec_par.late_palette;
    ck->npoly = 0; ck->nline = 0; ck->max_inv_z = 0.0; ck->scale = 0.0; ck->near_z = 0;
    ck->failed = 0; ck->late_palette_safe = 1;
    const size_t nchunk = to - from;
    if (nchunk > ck->poly_cap) {
        gpu_trace_rec *q = (gpu_trace_rec *)realloc(ck->poly, nchunk * sizeof *q);
        if (!q) { ck->failed = 1; return; }
        ck->poly = q; ck->poly_cap = nchunk;
    }
    int has_cw = 0, last_ok = 0, last_style = 0;
    uint16_t last_cw = 0; uint8_t last_dk = 0;
    uint32_t last_col = 0; unsigned last_idx = 0;
    for (size_t i = from; i < to; i++) {
        const remaster_prim *pr = &fr->prim[i];
        const int is_poly = pr->kind == SCENE_POLYGON && pr->n >= 3;
        const int is_line = pr->kind == SCENE_LINES || pr->kind == SCENE_DOTS;
        if (!is_poly && !is_line) continue;
        uint32_t colour;
        unsigned idx = 0;
        int style = 0;
        if (has_cw && pr->colour_word == last_cw && pr->darken == last_dk) {
            if (!last_ok) continue;
            colour = last_col; style = last_style; idx = last_idx;
        } else {
            has_cw = 1; last_cw = pr->colour_word; last_dk = pr->darken;
            last_ok = word_colour_pal(palette, last_cw, last_dk, &last_col);
            if (!last_ok) continue;
            last_style = word_style(last_cw, last_dk, &last_idx);
            colour = last_col; style = last_style; idx = last_idx;
        }
        if (late_palette) {
            const unsigned high = pr->colour_word >> 8 & 255, low = pr->colour_word & 255;
            if ((high < 0xFB && (high == 0x0D || low == 0x0D)) || (style == 3 && is_poly)) ck->late_palette_safe = 0;
        }
        const int32_t near_z = pr->flat ? (int32_t)remaster_ground_near_z(pr->inv_depth_scale) : 0x10000;
        if (is_poly) {
            gpu_trace_rec *r = &ck->poly[ck->npoly++];
            const int n = pr->n < 16 ? pr->n : 16;
            r->n = pr->n;
            for (int m = 0; m < n; m++) r->v[m] = pr->v[m];
            r->cx = cx; r->cy = cy; r->sx = sx; r->sy = sy;
            r->inv_depth_scale = pr->inv_depth_scale;
            r->near_z = near_z;
            r->width = 0.0; r->line_bias = 0.0; r->line_decal = 0; r->line_order = 0; r->up = 0;
            if (style >= 1) {
                r->kind = REMASTER_T_LOGIC;
                r->op = style == 1 ? REMASTER_AND : style == 2 ? REMASTER_OR : REMASTER_STIPPLE;
                r->value = idx | (unsigned)pr->alpha << 8;   /* a stipple's R113 opacity rides in bits 8..15 */
                if (style == 3) {                             /* a stipple's polygon serial in bits 16..31, so the polys shaders blend each pixel once (remaster_raster.c) */
                    static F117_TLS unsigned serial;
                    serial = serial % 65535u + 1u;
                    r->value |= serial << 16;
                }
                r->color = 0; r->paint_owner = 0; r->paint_index = 0;
            } else {
                r->kind = REMASTER_T_POLYGON;
                r->op = 0; r->value = 0;
                r->color = colour;
                r->paint_owner = pr->owner;
                r->paint_index = (uint16_t)idx;
                if (track_depth && near_z > 0 && (near_z != ck->near_z || pr->inv_depth_scale != ck->scale)) {
                    ck->near_z = near_z; ck->scale = pr->inv_depth_scale;
                    const double inv_z = (ck->scale > 0.0 ? ck->scale : 1.0) / ck->near_z;
                    if (inv_z > ck->max_inv_z) ck->max_inv_z = inv_z;
                }
            }
        } else {
            const int is_lines = pr->kind == SCENE_LINES;
            const int count = is_lines ? (pr->n > 1 ? pr->n - 1 : 0) : pr->n;
            for (int m = 0; m < count; m++) {
                gpu_trace_rec *r = rec_chunk_push(&ck->line, &ck->nline, &ck->line_cap, &ck->failed);
                if (!r) return;
                r->kind = REMASTER_T_LINE;
                r->n = 2;
                r->op = 0; r->value = 0; r->up = (uint16_t)g_rec_par.up;
                r->color = colour;
                r->width = is_lines ? far_width(pr, m, m + 1, line_w) : far_width(pr, m, m, line_w * 1.5);
                r->v[0] = pr->v[m];
                r->v[1] = is_lines ? pr->v[m + 1] : pr->v[m];
                r->cx = cx; r->cy = cy; r->sx = sx; r->sy = sy;
                r->inv_depth_scale = pr->inv_depth_scale;
                r->line_bias = 1.0;
                r->near_z = near_z;
                r->line_decal = 1;
                r->line_order = 1;
                r->paint_owner = pr->owner;
                r->paint_index = (uint16_t)idx;
                if (track_depth && near_z > 0 && (near_z != ck->near_z || pr->inv_depth_scale != ck->scale)) {
                    ck->near_z = near_z; ck->scale = pr->inv_depth_scale;
                    const double inv_z = (ck->scale > 0.0 ? ck->scale : 1.0) / ck->near_z;
                    if (inv_z > ck->max_inv_z) ck->max_inv_z = inv_z;
                }
            }
        }
    }
}

static int rec_par_thread_main(void *u)
{
    (void)u;
    for (;;) {
        g_hostsync->sem_wait(g_rec_par.go);
        int j;
        while ((j = (int)atom_next(&g_rec_par.next) - 1) < REC_CHUNKS) rec_par_job(j);
        g_hostsync->sem_post(g_rec_par.done);
    }
}

static int rec_par_ready(void)
{
    if (g_rec_par.nworkers > 0) return 1;
    if (g_rec_par.go) return 0;
    int nw = g_hostsync->cores() / 2 - 1;
    if (nw > REC_CHUNKS - 1) nw = REC_CHUNKS - 1;
    if (nw < 1) nw = 1;
    g_rec_par.go = g_hostsync->sem_new();
    g_rec_par.done = g_hostsync->sem_new();
    if (!g_rec_par.go || !g_rec_par.done) return 0;
    while (g_rec_par.nworkers < nw && g_hostsync->spawn(rec_par_thread_main, NULL, "record-part", 0)) g_rec_par.nworkers++;
    return g_rec_par.nworkers > 0;
}

static int rec_parallel_on(void)
{
    static int rec_par = -1;
    if (rec_par < 0) { const char *e = getenv("F117_RECORD_PARALLEL"); rec_par = !(e && *e == '0'); }
    return rec_par;
}

void remaster_live_warmup(void)
{
    if (!rec_parallel_on() || !g_hostsync) return;
    g_hostsync->lock(g_sync_record);
    rec_par_ready();
    g_hostsync->unlock(g_sync_record);
    for (int k = 0; k < REC_CHUNKS; k++) {
        if (!g_par_chunks[k].poly) {
            gpu_trace_rec *p = (gpu_trace_rec *)malloc(4096 * sizeof *p);
            if (p) { g_par_chunks[k].poly = p; g_par_chunks[k].poly_cap = 4096; }
        }
        if (!g_par_chunks[k].line) {
            gpu_trace_rec *l = (gpu_trace_rec *)malloc(4096 * sizeof *l);
            if (l) { g_par_chunks[k].line = l; g_par_chunks[k].line_cap = 4096; }
        }
    }
}

static void rec_run_lines(void)
{
    gpu_trace_rec *saved_recs = g_trace_recs;
    const size_t saved_cap = g_trace_cap;
    const uint8_t *saved_palette = g_palette_thread;
    if (g_rec.palette) g_palette_thread = g_rec.palette;
    if (g_rec.borrow_buffer) {
        g_trace_recs = g_rec.recs;
        g_trace_cap = g_rec.cap;
    }
    g_trace_n = 0; g_record_failed = 0; g_record_only = 1; remaster_trace_hook = gpu_trace_hook;
    g_track_depth = g_rec.track_depth;
    g_depth = (record_depth){ 0 };
    scene_job b = *g_rec.sj; b.timing = NULL;
    b.stage = 2; run_parts(scene_rows_part, &b, 1);
    b.stage = 3; run_parts(scene_rows_part, &b, 1);
    g_palette_thread = saved_palette;
    remaster_trace_hook = NULL; g_record_only = 0;
    g_rec.recs = g_trace_recs; g_rec.n = g_trace_n; g_rec.cap = g_trace_cap; g_rec.failed = g_record_failed;
    g_rec.max_inv_z = g_depth.max_inv_z;
    if (g_rec.borrow_buffer) {
        g_trace_recs = saved_recs;
        g_trace_cap = saved_cap;
    }
}
static int rec_thread_main(void *u)
{
    (void)u;
    for (;;) {
        g_hostsync->sem_wait(g_rec.go);
        rec_run_lines();
        g_hostsync->sem_post(g_rec.done);
    }
}
static int rec_split_ready(void)
{
    if (g_rec.th) return 1;
    if (g_rec.go) return 0;
    g_rec.go = g_hostsync->sem_new(); g_rec.done = g_hostsync->sem_new();
    if (g_rec.go && g_rec.done) g_rec.th = g_hostsync->spawn(rec_thread_main, NULL, "record-lines", 0);
    return g_rec.th != NULL;
}
static int rec_try(void) { return g_hostsync && g_hostsync->try_lock(g_sync_record); }      /* the helpers, when nobody else has them */
static void rec_leave(void) { g_hostsync->unlock(g_sync_record); }

/* The caller owns both spans until its next recording. Diagnostic serial checks keep the contiguous representation. */
static size_t record_scene(scene_job *sj, const gpu_trace_rec **line_recs)
{
    const char *depth = getenv("F117_RECORD_DEPTH_BOUND");
    g_track_depth = !(depth && *depth == '0');
    g_depth = (record_depth){ 0 };
    *line_recs = NULL;
    static F117_TLS int mode = -1;      /* 1 split, 2 split and checked against serial */
    if (mode < 0) mode = getenv("F117_RECORD_CHECK") ? 2 : 1;
    const int have_helper = rec_try();
    if (have_helper && rec_split_ready()) {
        const char *spans = getenv("F117_RECORD_SPANS");
        g_rec.borrow_buffer = mode == 1 && !(spans && *spans == '0');
        g_rec.sj = sj;
        g_rec.track_depth = g_track_depth;
        g_rec.palette = sj->late_palette_safe ? g_palette_thread : NULL;
        g_rec.recs = g_rec.borrow_buffer ? g_line_recs : NULL;
        g_rec.cap = g_rec.borrow_buffer ? g_line_cap : 0;
        g_rec.n = 0; g_rec.failed = 0;
        g_hostsync->sem_post(g_rec.go);
        g_trace_n = 0; g_record_failed = 0; g_record_only = 1; remaster_trace_hook = gpu_trace_hook;
        static int rsplit = -1; if (rsplit < 0) rsplit = getenv("F117_RECORD_TIME") != NULL;   /* diagnostic: this thread's share of the recording, the wait for the other thread, the merge */
        const double r0 = rsplit ? now_ms() : 0.0;
        scene_job a = *sj; a.stage = 1; run_parts(scene_rows_part, &a, 1);
        remaster_trace_hook = NULL; g_record_only = 0;
        const double r1 = rsplit ? now_ms() : 0.0;
        g_hostsync->sem_wait(g_rec.done);
        if (rsplit) { static double sa, sw; static unsigned k; sa += r1 - r0; sw += now_ms() - r1;
            if (++k % 120 == 0) { fprintf(stderr, "[record-time] this thread %.2f ms, then waited %.2f ms for the other (mean of 120, %zu records)\n", sa / 120, sw / 120, g_trace_n + g_rec.n); sa = sw = 0; } }
        if (g_rec.failed) g_record_failed = 1;
        if (g_rec.max_inv_z > g_depth.max_inv_z) g_depth.max_inv_z = g_rec.max_inv_z;
        if (g_rec.borrow_buffer) {
            g_line_recs = g_rec.recs;
            g_line_cap = g_rec.cap;
            *line_recs = g_rec.n ? g_line_recs : NULL;
            const size_t line_count = g_rec.n;
            rec_leave();
            return line_count;
        }
        if (!g_record_failed && g_rec.n) {
            const size_t need = g_trace_n + g_rec.n;
            if (need > g_trace_cap) {
                size_t cap = g_trace_cap ? g_trace_cap : 4096; while (cap < need) cap *= 2;
                gpu_trace_rec *q = (gpu_trace_rec *)realloc(g_trace_recs, cap * sizeof *q);
                if (!q) g_record_failed = 1; else { g_trace_recs = q; g_trace_cap = cap; }
            }
            if (!g_record_failed) { memcpy(g_trace_recs + g_trace_n, g_rec.recs, g_rec.n * sizeof *g_trace_recs); g_trace_n = need; }
        }
        if (mode == 2) {       /* the serial recording, compared with this one byte for byte */
            static unsigned n, bad;
            const size_t n1 = g_trace_n; gpu_trace_rec *saved = (gpu_trace_rec *)malloc((n1 ? n1 : 1) * sizeof *saved);
            if (saved) {
                memcpy(saved, g_trace_recs, n1 * sizeof *saved);
                g_trace_n = 0; g_record_failed = 0; g_record_only = 1; remaster_trace_hook = gpu_trace_hook;
                run_parts(scene_rows_part, sj, 1);
                remaster_trace_hook = NULL; g_record_only = 0;
                const int same = g_trace_n == n1 && !memcmp(saved, g_trace_recs, n1 * sizeof *saved);
                n++; if (!same) bad++;
                if (!same && bad < 4) fprintf(stderr, "[record-check] the split recording differs from the serial one (picture %u: %zu vs %zu records)\n", n, n1, g_trace_n);
                if (n % 120 == 0) fprintf(stderr, "[record-check] %u pictures checked, %u differ\n", n, bad);
                free(saved);
            }
        }
        rec_leave();
        return 0;
    }
    if (have_helper) rec_leave();
    g_trace_n = 0; g_record_failed = 0; g_record_only = 1; remaster_trace_hook = gpu_trace_hook;
    run_parts(scene_rows_part, sj, 1);
    return 0;
}

static F117_TLS double g_last_record_ms, g_last_record_n;
void remaster_live_last_record(double *ms, double *records) { *ms = g_last_record_ms; *records = g_last_record_n; }
static void line_series(const remaster_live *r, const machine_t *m);   /* F117_LINE_SERIES (diagnostic, R47), below */
/* The largest inverse depth a scene's primitives can have: theirs at the near plane. The far scenery's runs were noted as they were written (commit_part). F117_RECORD_DEPTH_BOUND_CHECK=1
 * reads them all the same and compares. */
static double frame_near_bound(const remaster_frame *f)
{
    double most = 0.0; size_t i = 0;
    for (int k = 0; k <= f->nrun; k++) {
        const size_t to = k < f->nrun ? f->run[k].from : f->n;
        for (; i < to; i++) { const double b = remaster_near_bound(&f->prim[i]); if (b > most) most = b; }
        if (k < f->nrun) { if (f->run[k].bound > most) most = f->run[k].bound; i = f->run[k].to; }
    }
    static int check = -1; if (check < 0) check = getenv("F117_RECORD_DEPTH_BOUND_CHECK") != NULL;
    if (check) {
        static unsigned n, bad; double all = 0.0;
        remaster_cursor c; remaster_cursor_at(&c, f);
        for (size_t q = 0; q < f->n; q++) { const double b = remaster_near_bound(remaster_frame_at(&c, q)); if (b > all) all = b; }
        n++; if (all != most) bad++;
        if (n % 300 == 0 || (all != most && bad < 10)) fprintf(stderr, "[near-bound] %u scenes, %u with a bound other than the whole scene's (%d runs)\n", n, bad, f->nrun);
    }
    return most;
}
static int gpu_prepare(remaster_live *r, const machine_t *m, int n, int w, int h, int tw, int xoff, int complete, int late_palette,
                       gpu_compose_in *gin, uint32_t *palette)
{
    if (late_palette) {
        const char *lines = getenv("F117_LINES");
        if ((lines && !strcmp(lines, "old")) || getenv("F117_FLAT_SHOW")) return 0;
    }
    for (unsigned i = 0; i < 256; i++) palette[i] = dac_colour(m, i);
    static uint8_t stand_in[64];
    remaster_target t;
    memset(&t, 0, sizeof t);
    t.w = tw; t.h = h;
    t.color = (uint32_t *)stand_in; t.inv_z = (float *)stand_in; t.index = (uint16_t *)stand_in; t.owner = (uint32_t *)stand_in;
    t.line_strong = (uint32_t *)stand_in; t.line_tmp_z = (float *)stand_in;
    t.up_code = r->done_have_cam ? remaster_up_code(r->done_cam) : 0;
    t.stroke_z = (float *)stand_in; t.stroke_aux_x = (float *)stand_in; t.stroke_aux_y = (float *)stand_in; t.stroke_owner = (uint32_t *)stand_in;
    t.inv_depth_scale = 1.0;
    scene_job sj = { m, t, &r->done, r->done_band, r->done_have_band, 1, 1, 0, r->done_origin, r->done_window, (double)n, (double)xoff };
    int late_palette_safe = 1;
    sj.late_palette_safe = late_palette ? &late_palette_safe : NULL;
    const int timed = getenv("F117_REMASTER_TIMING") != NULL;
    double tm[4] = { 0 };
    sj.timing = timed ? &tm : NULL;
    const double t_prepare = timed ? now_ms() : 0.0;
    const double t_rec0 = now_ms();
    const gpu_trace_rec *line_recs = NULL;
    size_t line_count = 0, record_count = 0, poly_count = 0;
    uint32_t nspans = 0;
    const char *lines_env = getenv("F117_LINES");
    const char *spans_env = getenv("F117_RECORD_SPANS");
    const char *hw_env = getenv("F117_HW_RASTER");
    const char *raw_hw_off = getenv("F117_RAW_HW_OFF");
    const int use_raw_hw = !(hw_env && *hw_env == '0') && !(raw_hw_off && *raw_hw_off == '1');
    const remaster_frame *raw_frame = NULL;
    uint32_t nraw_prims = 0;
    if (rec_parallel_on() && !(spans_env && *spans_env == '0') && r->done.n >= 1024 &&
        !(lines_env && !strcmp(lines_env, "old")) && !getenv("F117_FLAT_SHOW") &&
        !getenv("F117_REMASTER_PROBE") &&
        !getenv("F117_RECORD_CHECK")) {
        if (use_raw_hw) {
            const char *depth = getenv("F117_RECORD_DEPTH_BOUND");
            g_track_depth = !(depth && *depth == '0');
            g_depth = (record_depth){ 0 };
            g_trace_n = 0; g_record_failed = 0; g_record_only = 1; remaster_trace_hook = gpu_trace_hook;
            remaster_frame empty_fr; memset(&empty_fr, 0, sizeof empty_fr);
            scene_job hdr = sj; hdr.fr = &empty_fr; hdr.stage = 1;
            run_parts(scene_rows_part, &hdr, 1);
            remaster_trace_hook = NULL; g_record_only = 0;
            if (g_track_depth) {
                g_depth.max_inv_z = frame_near_bound(&r->done);
            }
            poly_count = g_trace_n;
            record_count = g_trace_n;
            raw_frame = &r->done;
            nraw_prims = (uint32_t)r->done.n;
            goto rec_done;
        }
        remaster_frame_settle(&r->done, g_par, g_par_parts);
        if (rec_try()) {
        if (rec_par_ready()) {
            const char *depth = getenv("F117_RECORD_DEPTH_BOUND");
            g_track_depth = !(depth && *depth == '0');
            g_depth = (record_depth){ 0 };
            g_trace_n = 0; g_record_failed = 0; g_record_only = 1; remaster_trace_hook = gpu_trace_hook;
            remaster_frame empty_fr; memset(&empty_fr, 0, sizeof empty_fr);
            scene_job hdr = sj; hdr.fr = &empty_fr; hdr.stage = 1;
            run_parts(scene_rows_part, &hdr, 1);
            remaster_trace_hook = NULL; g_record_only = 0;
            g_rec_par.fr = &r->done;
            g_rec_par.palette = palette;
            g_rec_par.chunks = g_par_chunks;
            const scene_camera eye = camera_of(r->done_origin, n, n, xoff);
            g_rec_par.cx = eye.cx; g_rec_par.cy = eye.cy; g_rec_par.sx = eye.sx; g_rec_par.sy = eye.sy;
            g_rec_par.up = r->done_have_cam ? remaster_up_code(r->done_cam) : 0;
            g_rec_par.line_w = (double)n > 1.0 ? (double)n : 1.0;
            g_rec_par.track_depth = g_track_depth;
            g_rec_par.late_palette = late_palette;
            g_rec_par.next = 0;
            for (int wi = 0; wi < g_rec_par.nworkers; wi++) g_hostsync->sem_post(g_rec_par.go);
            int j;
            while ((j = (int)atom_next(&g_rec_par.next) - 1) < REC_CHUNKS) rec_par_job(j);
            for (int wi = 0; wi < g_rec_par.nworkers; wi++) g_hostsync->sem_wait(g_rec_par.done);
            rec_leave();
            uint32_t base = 0;
            if (g_trace_n) { g_par_spans[nspans++] = (gpu_trace_span){ g_trace_recs, (uint32_t)g_trace_n, base }; base += (uint32_t)g_trace_n; }
            for (int k = 0; k < REC_CHUNKS; k++) {
                if (g_par_chunks[k].failed) g_record_failed = 1;
                if (!g_par_chunks[k].late_palette_safe) late_palette_safe = 0;
                if (g_par_chunks[k].max_inv_z > g_depth.max_inv_z) g_depth.max_inv_z = g_par_chunks[k].max_inv_z;
                if (g_par_chunks[k].npoly) {
                    g_par_spans[nspans++] = (gpu_trace_span){ g_par_chunks[k].poly, (uint32_t)g_par_chunks[k].npoly, base };
                    base += (uint32_t)g_par_chunks[k].npoly;
                }
            }
            poly_count = base;
            for (int k = 0; k < REC_CHUNKS; k++) {
                if (g_par_chunks[k].nline) {
                    g_par_spans[nspans++] = (gpu_trace_span){ g_par_chunks[k].line, (uint32_t)g_par_chunks[k].nline, base };
                    base += (uint32_t)g_par_chunks[k].nline;
                }
            }
            record_count = base;
            goto rec_done;
        }
        rec_leave();
        }
    }
    remaster_frame_settle(&r->done, g_par, g_par_parts);
    line_count = record_scene(&sj, &line_recs);
    poly_count = g_trace_n;
    record_count = g_trace_n + line_count;
rec_done:
    g_last_record_ms = now_ms() - t_rec0; g_last_record_n = (double)record_count;
    if (timed) {        /* diagnostic: where the scene recording goes, every 120th picture (stderr): the clear, the bands, the primitives, the lines */
        static double sum[5], recs; static unsigned count;
        for (int k = 0; k < 4; k++) sum[k] += tm[k];
        sum[4] += now_ms() - t_prepare; recs += (double)record_count;
        if (++count % 120 == 0)
            fprintf(stderr, "[gpu-prepare] mean of %u: clear %.2f, bands %.2f, primitives %.2f, lines %.2f, total %.2f ms; %.0f records\n",
                    count, sum[0] / count, sum[1] / count, sum[2] / count, sum[3] / count, sum[4] / count, recs / count);
    }
    if (g_record_failed || !late_palette_safe) return 0;
    static uint8_t flags[256]; static int flags_done;
    if (!flags_done) {
        for (int g = 0; g < 256; g++)
            flags[g] = (uint8_t)((is_scene_tag((uint8_t)g) ? 1 : 0) | ((g == DT_OUTLINE_FINE || g == DT_OUTLINE_COARSE) ? 2 : 0) | (is_span_tag((uint8_t)g) ? 4 : 0));
        flags_done = 1;
    }
    memset(gin, 0, sizeof *gin);
    gin->recs = g_trace_recs; gin->nrec = (uint32_t)record_count; gin->palette = palette;
    gin->line_recs = line_recs; gin->nscene = (uint32_t)poly_count;
    if (nspans) { gin->spans = g_par_spans; gin->nspans = nspans; }
    gin->max_inv_z = g_depth.max_inv_z;
    gin->late_palette = late_palette;
    gin->w = w; gin->h = h; gin->tw = tw; gin->xoff = xoff; gin->rw = g_own_w; gin->rh = g_own_h;
    gin->x0 = (int)(r->done_window[0] * n); gin->x1 = (int)((r->done_window[2] + 1) * n);
    gin->y0 = (int)(r->done_window[1] * n); gin->y1 = (int)((r->done_window[3] + 1) * n);
    gin->complete = complete || r->done_origin[2]; gin->tagflags = flags;
    if (raw_frame && nraw_prims) {
        gin->raw_prims = raw_frame;
        gin->nraw_prims = nraw_prims;
        const scene_camera eye = camera_of(r->done_origin, n, n, xoff);
        gin->raw_cx = eye.cx; gin->raw_cy = eye.cy; gin->raw_sx = eye.sx; gin->raw_sy = eye.sy;
        gin->raw_line_w = (double)n > 1.0 ? (double)n : 1.0;
        gin->raw_up = r->done_have_cam ? remaster_up_code(r->done_cam) : 0;
        gin->raw_far_light_perspective = far_light_size();
    }
    if (r->done_far.ninst > 0 && r->done_far.nvtx > 0) {
        const double max_iz = g_depth.max_inv_z > 0.0 ? g_depth.max_inv_z : 0.01;
        const float ds = (float)(1.0 / max_iz);
        gin->far_vtx = r->done_far.vtx;
        gin->nfar_vtx = r->done_far.nvtx;
        gin->far_inst = r->done_far.inst;
        gin->nfar_inst = r->done_far.ninst;
        const scene_camera eye = camera_of(r->done_origin, n, n, xoff);
        gin->far_proj.cx = (float)eye.cx;
        gin->far_proj.cy = (float)eye.cy;
        gin->far_proj.sx = (float)eye.sx;
        gin->far_proj.sy = (float)eye.sy;
        gin->far_proj.inv_fw2 = (float)(2.0 / (double)tw);
        gin->far_proj.inv_fh2 = (float)(2.0 / (double)h);
        memcpy(gin->far_proj.colors, gin->palette, sizeof gin->far_proj.colors);
        gin->far_proj.ds = ds;
        gin->far_proj.near_z = 1.0f;
        gin->far_proj.m0[0] = 1.0f; gin->far_proj.m1[1] = 1.0f; gin->far_proj.m2[2] = 1.0f;
    }
    return 1;
}

/* Starts the GPU compositor's drawing of the picture about to be made from this scene, before the game's own picture exists (that is made on the CPU meanwhile): the compose that
 * follows finishes it. 0 when there is no GPU compositor, the picture is not wide, or the scene cannot be handled. */
int remaster_live_gpu_begin(remaster_live *r, const machine_t *m, int n, int wide_w)
{
    if (!g_gpu_begin_fn || !g_gpu_finish_fn || !r || !r->have_done || n < 1) return 0;
    r->gpu_begun = 0;
    return r->gpu_begun = remaster_live_gpu_begin_ex(r, m, n, wide_w, 0);
}

int remaster_live_gpu_begin_ex(remaster_live *r, const machine_t *m, int n, int wide_w, int late_palette)
{
    if (!g_gpu_begin_fn || !g_gpu_finish_fn || !r || !r->have_done || n < 1) return 0;
    const int w = 320 * n, h = 200 * n;
    if (wide_w < w) return 0;
    uint32_t palette[256];
    gpu_compose_in gin;
    static int split = -1; if (split < 0) split = getenv("F117_BEGIN_SPLIT") != NULL;   /* diagnostic: where gpu_begin's time goes (stderr, every 120th, mean) */
    const double b0 = split ? now_ms() : 0.0;
    if (!gpu_prepare(r, m, n, w, h, wide_w, (wide_w - w) / 2, scene_is_complete(r), late_palette, &gin, palette)) return 0;
    const double b1 = split ? now_ms() : 0.0;
    line_series(r, m);
    const double b2 = split ? now_ms() : 0.0;
    const int ok = g_gpu_begin_fn(&gin);
    if (split) {
        static double sp, sl, sb, mx; static unsigned k; const double b3 = now_ms();
        sp += b1 - b0; sl += b2 - b1; sb += b3 - b2; if (b3 - b0 > mx) mx = b3 - b0;
        if (++k % 120 == 0) { fprintf(stderr, "[begin-split] clock %llu: prepare %.2f, line series %.2f, compositor begin %.2f ms (mean of 120; max total %.2f; %u records)\n",
            (unsigned long long)m->cpu.icount, sp / 120, sl / 120, sb / 120, mx, gin.nrec); sp = sl = sb = mx = 0; }
    }
    return ok;
}

void remaster_live_set_gpu_begun(remaster_live *r, int begun) { if (r) r->gpu_begun = begun != 0; }

/* F117_LINE_SERIES=FROM,UNTIL (diagnostic, R47: mountain lines that darken on approach): per composed picture in that clock window, the scene's
 * polygons and its lines by shrink (0: drawn at its own ring) and source (the game's own drawing, the native walk, placed through the game) */
static void line_series(const remaster_live *r, const machine_t *m)
{
    static int init; static uint64_t from, until;
    if (!init) { init = 1; const char *e = getenv("F117_LINE_SERIES"); if (e) { char *p; from = strtoull(e, &p, 0); if (*p == ',') until = strtoull(p + 1, NULL, 0); } }
    if (!until || m->cpu.icount < from || m->cpu.icount >= until) return;
    remaster_frame_settle((remaster_frame *)&r->done, NULL, 1);
    unsigned poly = 0, lines = 0, by_shrink[8] = {0}, by_source[4] = {0}, dots = 0;
    double wsum[8] = {0};              /* the far-size width factor (far_width of a 1-pixel line) summed by shrink */
    for (size_t i = 0; i < r->done.n; i++) {
        const remaster_prim *q = &r->done.prim[i];
        if (q->kind == SCENE_POLYGON) { poly++; continue; }
        if (q->kind != SCENE_LINES) { dots++; continue; }
        const int s = q->shrink < 7 ? q->shrink : 7;
        lines++; by_shrink[s]++; by_source[q->source & 3]++;
        if (q->n >= 2) wsum[s] += far_width(q, 0, 1, 100.0) / 100.0;
    }
    fprintf(stderr, "[line-series] clock %llu poly %u dots %u lines %u shrink0..7 %u %u %u %u %u %u %u %u source game %u native %u guest %u deferred %u width sum by shrink %.2f %.2f %.2f %.2f %.2f\n",
            (unsigned long long)m->cpu.icount, poly, dots, lines, by_shrink[0], by_shrink[1], by_shrink[2], by_shrink[3], by_shrink[4], by_shrink[5], by_shrink[6], by_shrink[7],
            by_source[0], by_source[1], by_source[2], by_source[3],
            wsum[0], wsum[1], wsum[2], wsum[3], wsum[4]);
}

int remaster_live_compose(remaster_live *r, const machine_t *m, int n, const uint8_t *src, const uint8_t *tag,
                          const uint8_t *dac, uint8_t *dst, uint32_t *rgb, uint8_t *mask, int wide_w, uint32_t *wide_out)
{
    if (!r || !r->have_done || n < 1 || !src || !tag || !dac || !dst) return 0;
    const int w = 320 * n, h = 200 * n;
    /* A wide picture (wide_w > w) is drawn once, on a canvas wide_w across with the game's own picture xoff pixels in: the composite
     * reads its centre, and the margins and the centre together are the wide picture (wide_out). */
    const int wide = wide_w >= w && mask && rgb && wide_out, tw = wide ? wide_w : w, xoff = (tw - w) / 2;      /* wide_w == w: a wide picture with no margins */
    int complete = scene_is_complete(r) || r->done_origin[2];
    line_series(r, m);
    {   /* F117_PRIM_HIST=FROM (diagnostic): the primitives of the first composite from that clock, counted by model and kind (to diff one walk mode against another) */
        static unsigned done_hist; const char *hs = done_hist >= 6 ? NULL : getenv("F117_PRIM_HIST");
        if (hs && r->done.n > 50 && m->cpu.icount >= strtoull(hs, NULL, 0)) {
            done_hist++;
            remaster_frame_settle(&r->done, NULL, 1);
            static unsigned cnt[1024][3];
            memset(cnt, 0, sizeof cnt);
            for (size_t i = 0; i < r->done.n; i++) cnt[r->done.prim[i].model & 1023][r->done.prim[i].kind % 3]++;
            fprintf(stderr, "[prim-hist] #%u clock %llu, %zu primitives, scene %p (model:polygons/lines/dots):", done_hist, (unsigned long long)m->cpu.icount, r->done.n, (void *)r->scene);
            for (int k = 0; k < 1024; k++) if (cnt[k][0] || cnt[k][1] || cnt[k][2]) fprintf(stderr, " %d:%u/%u/%u", k, cnt[k][0], cnt[k][1], cnt[k][2]);
            fprintf(stderr, "\n");
            {   /* z of the lines and dots relative to the original's reach (8191 << 14 in the object's own ring, >> shrink in the drawn level's units), by shrink (R35) */
                double lo[16], hi[16]; unsigned cnt[16]; for (int k = 0; k < 16; k++) { lo[k] = 1e30; hi[k] = 0; cnt[k] = 0; }
                for (size_t i = 0; i < r->done.n; i++) {
                    const remaster_prim *q = &r->done.prim[i];
                    if (q->kind == SCENE_POLYGON || q->n < 1 || q->shrink > 15) continue;
                    const double reach = (double)((8191ll << 14) >> q->shrink);
                    for (int j = 0; j < q->n; j++) {
                        const double ratio = q->v[j].z / reach;
                        if (ratio < lo[q->shrink]) lo[q->shrink] = ratio;
                        if (ratio > hi[q->shrink]) hi[q->shrink] = ratio;
                        cnt[q->shrink]++;
                    }
                }
                for (int k = 0; k < 16; k++) if (cnt[k]) fprintf(stderr, "[prim-z] #%u shrink %d: %u vertices, z / reach min %.3f max %.3f\n", done_hist, k, cnt[k], lo[k], hi[k]);
            }
            {   /* by source (remaster_prim_source): the game's own drawing, the native walk, placed through the game, placed through the game and deferred; models 37, 39, 40, 44, polygons/lines/dots */
                static const int models[4] = { 37, 39, 40, 44 };
                for (int mi = 0; mi < 4; mi++) {
                    unsigned s[4][3]; memset(s, 0, sizeof s);
                    for (size_t i = 0; i < r->done.n; i++) {
                        const remaster_prim *q = &r->done.prim[i];
                        if ((q->model & 1023) == models[mi]) s[q->source & 3][q->kind % 3]++;
                    }
                    fprintf(stderr, "[prim-src] #%u model %d  game %u/%u/%u  native %u/%u/%u  guest %u/%u/%u  guest-deferred %u/%u/%u\n", done_hist, models[mi],
                            s[0][0], s[0][1], s[0][2], s[1][0], s[1][1], s[1][2], s[2][0], s[2][1], s[2][2], s[3][0], s[3][1], s[3][2]);
                }
            }
        }
    }
    remaster_target t;
    memset(&t, 0, sizeof t);
    t.w = tw; t.h = h;
    const int timed = getenv("F117_REMASTER_TIMING") != NULL;
    double worker_timing[REMASTER_PARTS][4] = { 0 };
    const double tm0 = timed ? now_ms() : 0.0;
    const int parts = g_par ? g_par_parts : 1;
    /* A side view of the cockpit in a window wider than 4:3: its picture extended to the whole canvas (cockpit_ext.h). From here on that is the game's picture, with
     * no margins; only the scene keeps its own origin on the canvas (xoff). Not with the two diagnostics that record or repeat the narrow picture's replace step. */
    cockpit_ext_pic ext;
    static int ext_off = -1;
    if (ext_off < 0) ext_off = getenv("F117_REMASTER_THREADCHECK") != NULL || getenv("F117_GPU_DUMP") != NULL;
    const int whole = wide && r->done_origin[2] && whole_picture(tw, h);
    if (whole) { ext.src = g_whole.src; ext.tag = g_whole.tag; }
    const int extended = whole || (wide && tw > w && !ext_off && cockpit_ext_apply(n, src, tag, tw, &ext));
    const uint8_t *psrc = extended ? ext.src : src, *ptag = extended ? ext.tag : tag;
    const int pw = extended ? tw : w, pxoff = extended ? 0 : xoff;
    uint32_t *gpu_check = NULL;                  /* F117_GPU_COMPOSE_CHECK: the GPU's wide picture, kept to compare with the CPU's */
    if (g_gpu_fn && wide) {                      /* the GPU compositor (gpu_compose.h): the scene's raster calls, recorded and not drawn here */
        static int check = -1;
        if (check < 0) check = getenv("F117_GPU_COMPOSE_CHECK") != NULL;
        uint32_t *target = wide_out;
        if (check) { gpu_check = (uint32_t *)malloc((size_t)tw * h * 4); target = gpu_check; }
        const double gt0 = timed ? now_ms() : 0.0;
        int gpu_ok = 0;
        if (target) {
            if (r->gpu_begun) {                  /* started before the game's picture was made: finish it with that picture */
                r->gpu_begun = 0;
                gpu_ok = g_gpu_finish_fn && g_gpu_finish_fn(psrc, ptag, dac, target);
            }
            if (!gpu_ok) {                       /* not begun (or its finish declined): record, draw and finish in one go */
                uint32_t palette[256];
                gpu_compose_in gin;
                if (gpu_prepare(r, m, n, w, h, tw, xoff, complete, 0, &gin, palette)) {
                    gin.src = psrc; gin.tag = ptag; gin.dac = dac;
                    if (extended) { gin.w = tw; gin.xoff = 0; gin.x0 = 0; gin.x1 = tw; gin.y0 = 0; gin.y1 = h; }
                    gpu_ok = g_gpu_fn(&gin, target);
                }
            }
        }
        if (timed) {
            static double a_run; static unsigned an;
            a_run += now_ms() - gt0; an++;
            if (an % 120 == 0) fprintf(stderr, "[gpu-compose] mean of %u: the compose's GPU part %.2f ms\n", an, a_run / an);
        }
        if (gpu_ok) {
            if (!check) {
                memcpy(dst, src, (size_t)w * h);
                if (mask) memset(mask, 0, (size_t)w * h);
                return 1;
            }
        } else { free(gpu_check); gpu_check = NULL; }
    }
    /* Without the GPU (or when it declines) the scene is drawn at the display's own size too (R107, the owner: true resolution, not a stretch), the
     * game's picture stretched over it (own_part); the checks against the GPU keep the canvas (gpu_check: the host turns the own size off). */
    const int own = wide && !gpu_check && g_own_w >= tw && g_own_h >= h && (g_own_w != tw || g_own_h != h);
    const int dw = own ? g_own_w : tw, dh = own ? g_own_h : h;          /* the pixels the scene is drawn in */
    t.w = dw; t.h = dh;
    if (own) t.pen_ky = ((double)dh / h) / ((double)dw / tw);
    /* The CPU raster buffers (~315 MB at 4K) are only needed when the GPU fast
     * path declines or compares; allocate and wire them lazily here so GPU-only
     * runs never page-fault them. */
    static struct { void *p; size_t cap; } pool[10];
    const size_t need[10] = { (size_t)dw * dh * 4, (size_t)dw * dh * 4, (size_t)dw * dh * 2, (size_t)dw * dh * 4, (size_t)dw * dh * 4, (size_t)dw * dh * 4, (size_t)dw * dh * 4, (size_t)dw * dh * 4, (size_t)dw * dh * 4, (size_t)dw * dh * 4 };
    for (int k = 0; k < 10; k++)
        if (pool[k].cap < need[k]) {
            void *q = realloc(pool[k].p, need[k]);
            if (!q) { free(gpu_check); return 0; }
            pool[k].p = q; pool[k].cap = need[k];
        }
    t.color = (uint32_t *)pool[0].p;
    t.inv_z = (float *)pool[1].p;
    t.index = (uint16_t *)pool[2].p;
    t.stroke_z = NULL; t.stroke_aux_x = t.stroke_aux_y = NULL; t.stroke_owner = NULL; t.line_point = 0;
    t.inv_depth_scale = 1.0;
    t.line_bias = 0.0; t.line_slope = 0.0; t.line_ref_z = NULL;
    t.up_code = r->done_have_cam ? remaster_up_code(r->done_cam) : 0;
    t.line_strong = (uint32_t *)pool[3].p;
    t.line_tmp_z = (float *)pool[4].p;
    t.line_order = 0;
    t.stroke_aux_x = (float *)pool[8].p; t.stroke_aux_y = (float *)pool[9].p;
    t.stroke_z = (float *)pool[6].p; t.stroke_owner = (uint32_t *)pool[7].p;
    t.owner = (uint32_t *)pool[5].p; t.paint_owner = 0; t.line_decal = 0;
    t.y_lo = t.y_hi = 0;
    {
        remaster_frame_settle(&r->done, g_par, g_par_parts);
        scene_job sj = { m, t, &r->done, r->done_band, r->done_have_band, wide, parts, 0, r->done_origin, r->done_window, (double)n, (double)xoff };
        if (own) { sj.n = (double)n * dw / tw; sj.ny = (double)n * dh / h; sj.xoff = (double)xoff * dw / tw; }
        static F117_TLS decal_face_cache part_faces[REMASTER_PARTS];
        sj.faces = part_faces;
        sj.timing = timed ? worker_timing : NULL;
        static struct { prim_rows *p; size_t cap; } part_rows;
        const size_t need_rows = r->done.n + r->done.n / ROWS_BLOCK + 1;
        if (parts > 1 && part_rows.cap < need_rows) {
            prim_rows *q = (prim_rows *)realloc(part_rows.p, (need_rows + need_rows / 4) * sizeof *q);
            if (q) { part_rows.p = q; part_rows.cap = need_rows + need_rows / 4; }
            else sj.parts = 1;                  /* no room for the row ranges: one worker draws the same picture */
        }
        sj.rows = part_rows.p;
        static int trace_done; const char *trace_spec = trace_done ? NULL : getenv("F117_GPU_DUMP");
        int tracing = 0;
        if (trace_spec && !own && parts == 1 && r->done.n > 50) {
            const char *comma = strchr(trace_spec, ',');                 /* FILE,FROM[,MIN]: from that clock, with at least MIN primitives (a render-copy frame with far scenery) */
            const char *comma2 = comma ? strchr(comma + 1, ',') : NULL;
            const size_t min_prims = comma2 ? (size_t)strtoull(comma2 + 1, NULL, 0) : 0;
            if ((!comma || m->cpu.icount >= strtoull(comma + 1, NULL, 0)) && r->done.n >= min_prims) { tracing = 1; g_trace_n = 0; remaster_trace_hook = gpu_trace_hook; }
        }
        if (sj.parts > 1) {
            run_parts(scene_prepare_part, &sj, parts);
            for (sj.stage = 1; sj.stage <= 3; sj.stage++) { atom_set(&sj.next_tile, 0); run_parts(scene_rows_part, &sj, parts); }      /* a barrier between the stages */
        } else run_parts(scene_rows_part, &sj, 1);
        if (tracing) {
            remaster_trace_hook = NULL; trace_done = 1;
            char path[1024]; const char *comma = strchr(trace_spec, ',');
            snprintf(path, sizeof path, "%.*s", comma ? (int)(comma - trace_spec) : (int)strlen(trace_spec), trace_spec);
            FILE *f = fopen(path, "wb");
            if (f) {
                gpu_trace_header hd; memset(&hd, 0, sizeof hd);
                hd.magic = GPU_TRACE_MAGIC; hd.w = tw; hd.h = h; hd.nrec = (uint32_t)g_trace_n;
                for (unsigned i = 0; i < 256; i++) hd.palette[i] = dac_colour(m, i);
                fwrite(&hd, sizeof hd, 1, f);
                fwrite(g_trace_recs, sizeof *g_trace_recs, g_trace_n, f);
                fwrite(t.color, 4, (size_t)tw * h, f); fwrite(t.index, 2, (size_t)tw * h, f); fwrite(t.owner, 4, (size_t)tw * h, f);
                fclose(f);
                snprintf(g_trace_path, sizeof g_trace_path, "%s", path);
                g_trace_extra = wide;               /* the replace section follows once the replace step has run (a wide picture only) */
                fprintf(stderr, "[gpu-dump] %s: %d x %d, %zu raster calls from %zu primitives, clock %llu\n", path, tw, h, g_trace_n, r->done.n, (unsigned long long)m->cpu.icount);
            }
        }
    }
    const double tm1 = timed ? now_ms() : 0.0;
    memcpy(dst, src, (size_t)w * h);
    if (mask) memset(mask, 0, (size_t)w * h);
    const int x0 = extended ? 0 : (int)(r->done_window[0] * n), x1 = extended ? tw : (int)((r->done_window[2] + 1) * n);
    const int y0 = extended ? 0 : (int)(r->done_window[1] * n), y1 = extended ? h : (int)((r->done_window[3] + 1) * n);
    if (own) {                                   /* the picture at the display's own size: the game's picture is not changed (as on the GPU) */
        own_job oj = { psrc, ptag, dac, wide_out, &t, pw, h, tw, pxoff, dw, dh, x0, x1, y0, y1, parts, complete, extended };
        run_parts(own_part, &oj, parts);
        return 1;
    }
    long replaced = 0;
    long kept_hist[64] = { 0 };
    {
        replace_job rj;
        memset(&rj, 0, sizeof rj);
        rj.src = src; rj.tag = tag; rj.dac = dac; rj.dst = dst; rj.mask = mask; rj.rgb = rgb; rj.wide_out = wide_out; rj.t = &t;
        rj.w = w; rj.h = h; rj.tw = tw; rj.xoff = xoff; rj.wide = wide; rj.x0 = x0; rj.x1 = x1; rj.y0 = y0; rj.y1 = y1; rj.parts = parts;
        rj.complete = complete;
        if (extended) {                          /* the narrow outputs stay the game's own picture, as with the GPU: the wide one is what is shown */
            static struct { uint8_t *dst, *mask; uint32_t *rgb; size_t cap; } eb;
            const size_t need_ext = (size_t)tw * h;
            if (eb.cap < need_ext) {
                free(eb.dst); free(eb.mask); free(eb.rgb);
                eb.dst = (uint8_t *)malloc(need_ext); eb.mask = (uint8_t *)malloc(need_ext); eb.rgb = (uint32_t *)malloc(need_ext * 4);
                eb.cap = eb.dst && eb.mask && eb.rgb ? need_ext : 0;
                if (!eb.cap) { free(gpu_check); return 0; }
            }
            memset(eb.mask, 0, need_ext);
            rj.src = psrc; rj.tag = ptag; rj.dst = eb.dst; rj.mask = eb.mask; rj.rgb = eb.rgb; rj.w = tw; rj.xoff = 0;
        }
        run_parts(replace_part, &rj, parts);
        for (int k = 0; k < parts; k++) {
            replaced += rj.replaced[k];
            for (int g = 0; g < 64; g++) kept_hist[g] += rj.kept[k][g];
        }
        if (g_trace_extra && wide) {             /* F117_GPU_DUMP: the replace step's inputs and output, after the raster calls' section (gpu_trace.h) */
            g_trace_extra = 0;
            FILE *tf = fopen(g_trace_path, "ab");
            if (tf) {
                gpu_trace_replace rp; memset(&rp, 0, sizeof rp);
                rp.w = w; rp.h = h; rp.tw = tw; rp.xoff = xoff; rp.x0 = x0; rp.x1 = x1; rp.y0 = y0; rp.y1 = y1; rp.complete = complete;
                for (int g = 0; g < 256; g++)
                    rp.tagflags[g] = (uint8_t)((is_scene_tag((uint8_t)g) ? 1 : 0) | ((g == DT_OUTLINE_FINE || g == DT_OUTLINE_COARSE) ? 2 : 0) | (is_span_tag((uint8_t)g) ? 4 : 0));
                fwrite(&rp, sizeof rp, 1, tf);
                fwrite(src, 1, (size_t)w * h, tf); fwrite(tag, 1, (size_t)w * h, tf); fwrite(dac, 1, 768, tf);
                fwrite(wide_out, 4, (size_t)tw * h, tf);
                fclose(tf);
                fprintf(stderr, "[gpu-dump] replace section appended to %s\n", g_trace_path);
            }
        }
    }
    {   /* F117_REMASTER_KEPT=1: the pixels of the 3D window left as the original drew them, by origin tag, every 120th composite.
         * A tag of the model range (1 to 20) or the outline tags kept in quantity is a primitive Remastered does not draw (or a
         * line drawn twice, as the hangar doors once were); the HUD, text, sprite and blit tags are the original's by design. */
        static int calls;
        if (getenv("F117_REMASTER_KEPT") && ++calls % 120 == 1) {
            fprintf(stderr, "[kept] clock %llu, original pixels kept in the 3D window:", (unsigned long long)m->cpu.icount);
            for (int k = 0; k < 64; k++) if (kept_hist[k]) fprintf(stderr, " tag %d%s: %ld;", k, (k >= DT_MODEL_SOLID && k <= DT_SPAN_SHADE) || k == DT_OUTLINE_FINE || k == DT_OUTLINE_COARSE ? "!" : "", kept_hist[k]);
            fprintf(stderr, "\n");
            if (getenv("F117_REMASTER_KEPT")[0] == '2') {       /* =2: the picture, the kept model pixels in magenta, the rest dimmed */
                char path[64];
                snprintf(path, sizeof path, "kept-%llu.ppm", (unsigned long long)m->cpu.icount);
                FILE *kf = fopen(path, "wb");
                if (kf) {
                    fprintf(kf, "P6\n%d %d\n255\n", w, h);
                    for (long i = 0; i < (long)w * h; i++) {
                        const unsigned c = dst[i];
                        const int in_window = (i % w) >= x0 && (i % w) < x1 && (i / w) >= y0 && (i / w) < y1;
                        const int model = (tag[i] >= DT_MODEL_SOLID && tag[i] <= DT_SPAN_SHADE) || tag[i] == DT_OUTLINE_FINE || tag[i] == DT_OUTLINE_COARSE;
                        const int was_kept = in_window && model && !(rgb && mask && mask[i]);
                        unsigned char px[3];
                        if (was_kept) { px[0] = 255; px[1] = 0; px[2] = 255; }
                        else { px[0] = (unsigned char)((dac[c * 3] << 2) / 2); px[1] = (unsigned char)((dac[c * 3 + 1] << 2) / 2); px[2] = (unsigned char)((dac[c * 3 + 2] << 2) / 2); }
                        fwrite(px, 1, 3, kf);
                    }
                    fclose(kf);
                }
            }
        }
    }
    const char *check_from = getenv("F117_REMASTER_THREADCHECK_FROM");
    if (parts > 1 && getenv("F117_REMASTER_THREADCHECK") &&
        (!check_from || m->cpu.icount >= strtoull(check_from, NULL, 0))) {   /* same picture on one thread, every output pixel compared */
        const size_t npx = (size_t)w * h, nwide = (size_t)tw * h;
        uint8_t *c_dst = (uint8_t *)malloc(npx), *c_mask = (uint8_t *)malloc(npx);
        uint32_t *c_rgb = (uint32_t *)malloc(npx * 4), *c_wide = wide ? (uint32_t *)malloc(nwide * 4) : NULL;
        if (c_dst && c_mask && c_rgb && (c_wide || !wide)) {
            memcpy(c_dst, dst, npx); memcpy(c_mask, mask, npx); memcpy(c_rgb, rgb, npx * 4);
            const size_t nsc = (size_t)tw * h;
            uint32_t *sc_col = (uint32_t *)malloc(nsc * 4), *sc_str = (uint32_t *)malloc(nsc * 4);
            float *sc_z = (float *)malloc(nsc * 4);
            if (sc_col && sc_str && sc_z) { memcpy(sc_col, t.color, nsc * 4); memcpy(sc_str, t.line_strong, nsc * 4); memcpy(sc_z, t.inv_z, nsc * 4); }
            if (wide) memcpy(c_wide, wide_out, nwide * 4);
            t.y_lo = t.y_hi = 0;
            scene_job sj1 = { m, t, &r->done, r->done_band, r->done_have_band, wide, 1, 0, r->done_origin, r->done_window, (double)n, (double)xoff };
            run_parts(scene_rows_part, &sj1, 1);
            memcpy(dst, src, npx);
            memset(mask, 0, npx);
            replace_job rj1;
            memset(&rj1, 0, sizeof rj1);
            rj1.src = src; rj1.tag = tag; rj1.dac = dac; rj1.dst = dst; rj1.mask = mask; rj1.rgb = rgb; rj1.wide_out = wide_out; rj1.t = &t;
            rj1.w = w; rj1.h = h; rj1.tw = tw; rj1.xoff = xoff; rj1.wide = wide; rj1.x0 = x0; rj1.x1 = x1; rj1.y0 = y0; rj1.y1 = y1; rj1.parts = 1;
            rj1.complete = complete;
            run_parts(replace_part, &rj1, 1);
            if (sc_col && sc_str && sc_z && getenv("F117_REMASTER_THREADCHECK")[0] == '2') {
                size_t dc = 0, ds = 0, dz = 0; int fy_c = -1, fy_s = -1, fy_z = -1, ly = -1;
                for (size_t i = 0; i < nsc; i++) {
                    const int y = (int)(i / (size_t)tw);
                    if (sc_col[i] != t.color[i]) { dc++; if (fy_c < 0) fy_c = y; ly = y; }
                    if (sc_str[i] != t.line_strong[i]) { ds++; if (fy_s < 0) fy_s = y; }
                    if (sc_z[i] != t.inv_z[i]) { dz++; if (fy_z < 0) fy_z = y; }
                }
                if (dc || ds || dz) fprintf(stderr, "[threadcheck] scene: colour %zu (from row %d to %d), whole-line layer %zu (from row %d), depth %zu (from row %d)\n", dc, fy_c, ly, ds, fy_s, dz, fy_z);
            }
            free(sc_col); free(sc_str); free(sc_z);
            size_t bad = 0, bad_narrow = 0;
            int first_y = -1, last_y = -1;
            for (size_t i = 0; i < npx; i++) {
                const int diff = dst[i] != c_dst[i] || mask[i] != c_mask[i] || (mask[i] && rgb[i] != c_rgb[i]);
                bad += diff; bad_narrow += diff;
                if (diff) {
                    if (first_y < 0) first_y = (int)(i / (size_t)w);
                    last_y = (int)(i / (size_t)w);
                    static int shown_diffs;
                    if (shown_diffs++ < 4 && getenv("F117_REMASTER_THREADCHECK")[0] == '2')
                        fprintf(stderr, "[threadcheck] pixel %zu,%zu: threaded dst %u mask %u rgb %06X, one thread dst %u mask %u rgb %06X; tag %u inv_z %g line_strong %06X colour %06X\n",
                                i % (size_t)w, i / (size_t)w, c_dst[i], c_mask[i], c_rgb[i] & 0xFFFFFF, dst[i], mask[i], rgb[i] & 0xFFFFFF, tag[i],
                                (double)t.inv_z[(i / (size_t)w) * (size_t)tw + i % (size_t)w + (size_t)xoff], t.line_strong[(i / (size_t)w) * (size_t)tw + i % (size_t)w + (size_t)xoff] & 0xFFFFFF,
                                t.color[(i / (size_t)w) * (size_t)tw + i % (size_t)w + (size_t)xoff] & 0xFFFFFF);
                }
            }
            if (wide) for (size_t i = 0; i < nwide; i++) {
                const int diff = wide_out[i] != c_wide[i];
                bad += diff;
                if (diff) { if (first_y < 0) first_y = (int)(i / (size_t)tw); last_y = (int)(i / (size_t)tw); }
            }
            if (bad && getenv("F117_REMASTER_THREADCHECK")[0] == '2') fprintf(stderr, "[threadcheck] differing rows %d..%d of %d (%zu in the game's picture)\n", first_y, last_y, h, bad_narrow);
            static unsigned checks, mismatches;
            checks++; mismatches += bad != 0;
            if (checks % 60 == 1 || bad || getenv("F117_REMASTER_THREADCHECK")[0] == '3')
                fprintf(stderr, "[threadcheck] %u pictures checked on %d threads against one, %u differ (this one: %zu pixels)\n", checks, parts, mismatches, bad);
        }
        free(c_dst); free(c_mask); free(c_rgb); free(c_wide);
    }
    if (gpu_check) {                             /* F117_GPU_COMPOSE_CHECK: the CPU's wide picture against the GPU's */
        static unsigned checked; static unsigned long long diff_total, big_total;
        size_t bad = 0, big = 0;
        for (size_t i = 0; i < (size_t)tw * h; i++)
            if (gpu_check[i] != wide_out[i]) {
                bad++;
                int mx = 0;
                for (int sh = 0; sh < 24; sh += 8) { int d = (int)(gpu_check[i] >> sh & 255) - (int)(wide_out[i] >> sh & 255); if (d < 0) d = -d; if (d > mx) mx = d; }
                if (mx > 8) big++;
            }
        diff_total += bad; big_total += big;
        if (bad) {                                   /* F117_GPU_CHECK_DUMP=PREFIX: write the first differing pair as PREFIX_gpu.ppm / PREFIX_cpu.ppm (diagnostic) */
            static int dumped; const char *dp = getenv("F117_GPU_CHECK_DUMP");
            if (dp && !dumped) {
                dumped = 1;
                for (int which = 0; which < 2; which++) {
                    char name[512]; snprintf(name, sizeof name, "%s_%s.ppm", dp, which ? "cpu" : "gpu");
                    FILE *f = fopen(name, "wb");
                    if (!f) continue;
                    const uint32_t *px = which ? wide_out : gpu_check;
                    fprintf(f, "P6\n%d %d\n255\n", tw, h);
                    for (size_t i = 0; i < (size_t)tw * h; i++) { const unsigned char rgb3[3] = { (unsigned char)(px[i] >> 16), (unsigned char)(px[i] >> 8), (unsigned char)px[i] }; fwrite(rgb3, 1, 3, f); }
                    fclose(f);
                }
            }
        }
        { static unsigned listed; if (bad && listed < 20) { listed++; size_t first = 0; for (size_t i = 0; i < (size_t)tw * h; i++) if (gpu_check[i] != wide_out[i]) { first = i; break; }
            fprintf(stderr, "[gpu-compose] differs: clock %llu, %zu pixels, first at x %zu y %zu (GPU %08X, CPU %08X)\n", (unsigned long long)m->cpu.icount, bad, first % (size_t)tw, first / (size_t)tw, gpu_check[first], wide_out[first]); } }
        if (++checked % 60 == 1) fprintf(stderr, "[gpu-compose] %u pictures checked: %llu pixels differ in all (%llu by more than 8 levels); this one %zu of %zu\n", checked, diff_total, big_total, bad, (size_t)tw * h);
        free(gpu_check);
    }
    if (timed) {
        static double s_scene, s_loop, s_worker_max[4]; static unsigned s_n;
        s_scene += tm1 - tm0; s_loop += now_ms() - tm1; s_n++;
        for (int phase = 0; phase < 4; ++phase) {
            double longest = 0.0;
            for (int part = 0; part < parts; ++part)
                if (worker_timing[part][phase] > longest) longest = worker_timing[part][phase];
            s_worker_max[phase] += longest;
        }
        if (s_n % 120 == 0)
            fprintf(stderr, "[timing] composite parts (ms, mean of %u): scene %.2f, worker maxima (clear %.2f, bands %.2f, polygons %.2f, lines %.2f), replace loop %.2f\n", s_n,
                    s_scene / s_n, s_worker_max[0] / s_n, s_worker_max[1] / s_n, s_worker_max[2] / s_n, s_worker_max[3] / s_n, s_loop / s_n);
    }
    if (wide && g_own_w && g_own_h) remaster_stretch(wide_out, tw, h, g_own_w, g_own_h);
    return replaced > 0;
}

int remaster_live_composite(remaster_live *r, const machine_t *m, int n, const uint8_t *src, const uint8_t *tag,
                            const uint8_t *dac, uint8_t *dst, uint32_t *rgb, uint8_t *mask)
{
    return remaster_live_compose(r, m, n, src, tag, dac, dst, rgb, mask, 0, NULL);
}

static int validate_on(void)
{
    static int on = -1;
    if (on < 0) on = getenv("F117_REMASTER_VALIDATE") != NULL;
    return on;
}

/* Compare the camera-space vertices the Remastered path computed with what the game itself projected for the same model:
 * the game's record for vertex id (DS:D6B4 + 8 * id) holds the projected x and y as longs (a high word of 8000h in x: behind
 * the eye), the pixel offsets from the screen origin. A model whose vertices disagree is posed or placed wrongly here. */
static void validate_model(remaster_live *r, const machine_t *m)
{
    const scene_geometry *g = remaster_scene_geometry(r->scene);
    const uint16_t ds = m->cpu.seg[S_DS];
    unsigned slot = 0;
    while (slot < r->nchecks && r->check[slot].model != r->model) slot++;
    if (slot == r->nchecks) {
        if (r->nchecks == 256) return;
        r->check[slot].model = r->model;
        r->nchecks++;
    }
    const unsigned differ_before = r->check[slot].differ;
    int first_id = -1, first_mine[2] = { 0, 0 }, first_game[2] = { 0, 0 };
    for (unsigned id = 0; id < SCENE_VERTICES; id++) {
        if (!g->present[id]) continue;
        const uint16_t at = (uint16_t)(0xD6B4 + 8 * id);
        const uint32_t gx = (uint32_t)peek16(m, ds, at) | (uint32_t)peek16(m, ds, (uint16_t)(at + 2)) << 16;
        const uint32_t gy = (uint32_t)peek16(m, ds, (uint16_t)(at + 4)) | (uint32_t)peek16(m, ds, (uint16_t)(at + 6)) << 16;
        const int game_behind = (gx >> 16) == 0x8000;
        int px = 0, py = 0;
        const int mine_x = remaster_pixel_exact(g->camera[id][0], g->camera[id][2], &px);
        const int mine_y = remaster_pixel_exact(g->camera[id][1], g->camera[id][2], &py);
        {   /* the first mismatching vertices of the models with nothing matching so far: the raw numbers */
            static int shown;
            if (shown < 12 && r->check[slot].match == 0 && r->check[slot].seen < 3) {
                shown++;
                int32_t sc[3], eye[3], tr[3];
                for (int j = 0; j < 3; j++) {
                    const uint16_t a = (uint16_t)(0x4EE6 + 16 * id + 4 * j), b = (uint16_t)(0x7CD2 + 4 * j), c2 = (uint16_t)(0x7CDE + 4 * j);
                    sc[j] = (int32_t)((uint32_t)peek16(m, ds, a) | (uint32_t)peek16(m, ds, (uint16_t)(a + 2)) << 16);
                    eye[j] = (int32_t)((uint32_t)peek16(m, ds, b) | (uint32_t)peek16(m, ds, (uint16_t)(b + 2)) << 16);
                    tr[j] = (int32_t)((uint32_t)peek16(m, ds, c2) | (uint32_t)peek16(m, ds, (uint16_t)(c2 + 2)) << 16);
                }
                fprintf(stderr, "[raw] model %u id %u: cache %d %d %d | 7CD2 %d %d %d | 7CDE %d %d %d | mine %d %d %d | game px %d,%d (x %08X)\n",
                        (unsigned)r->model, id, sc[0], sc[1], sc[2], eye[0], eye[1], eye[2], tr[0], tr[1], tr[2],
                        g->camera[id][0], g->camera[id][1], g->camera[id][2], (int16_t)(gx & 0xFFFF), (int16_t)(gy & 0xFFFF), (unsigned)gx);
            }
        }
        r->check[slot].seen++;
        if (!mine_x) { r->check[slot].behind_mine++; if (game_behind) { r->check[slot].match++; continue; } r->check[slot].differ++; continue; }
        if (game_behind) { r->check[slot].behind_game++; r->check[slot].differ++; continue; }
        if (mine_y && (int32_t)gx == px && (int32_t)gy == py) r->check[slot].match++;
        else {
            r->check[slot].differ++;
            if (first_id < 0) { first_id = (int)id; first_mine[0] = px; first_mine[1] = py; first_game[0] = (int)gx; first_game[1] = (int)gy; }
            if (mine_y) {                       /* both in front: how far apart, in pixels of the 320 x 200 picture */
                const long dx = labs((long)(int32_t)gx - (long)px), dy = labs((long)(int32_t)gy - (long)py);
                if (dx <= 1 && dy <= 1) r->check[slot].off1++; else if (dx <= 8 && dy <= 8) r->check[slot].off8++; else r->check[slot].farther++;
            }
        }
    }
    {   /* F117_REMASTER_VALIDATE=2: one line per instance of a model with a mismatch (the first thirty) */
        static int shown_inst;
        const char *level = getenv("F117_REMASTER_VALIDATE");
        if (level && level[0] == '2' && r->check[slot].differ > differ_before && shown_inst < 30) {
            shown_inst++;
            fprintf(stderr, "[inst] model %u at %d %d %d (origin %d %d, bank %u): %u differ; first id %d (camera z %d) mine %d,%d game %d,%d\n",
                    (unsigned)r->model, r->position[0], r->position[1], r->position[2], r->origin[0], r->origin[1], (unsigned)r->bank,
                    r->check[slot].differ - differ_before, first_id, first_id >= 0 ? g->camera[first_id][2] : 0, first_mine[0], first_mine[1], first_game[0], first_game[1]);
        }
    }
}

static void report_validation(const remaster_live *r)
{
    fprintf(stderr, "[validate] model: vertices matching the game's own projection / differing (behind the eye here / there)\n");
    for (unsigned i = 0; i < r->nchecks; i++)
        if (r->check[i].differ)
            fprintf(stderr, "[validate] model %u: %u match, %u differ (%u behind here, %u behind there; both in front: %u within 1 px, %u within 8, %u farther) of %u\n", (unsigned)r->check[i].model, r->check[i].match, r->check[i].differ, r->check[i].behind_mine,
                    r->check[i].behind_game, r->check[i].off1, r->check[i].off8, r->check[i].farther, r->check[i].seen);
    unsigned total = 0, bad = 0;
    for (unsigned i = 0; i < r->nchecks; i++) { total += r->check[i].seen; bad += r->check[i].differ; }
    fprintf(stderr, "[validate] %u models, %u vertices, %u differ\n", r->nchecks, total, bad);
}

static void model_camera_correction(machine_t *m, const double camera_offset[3], int32_t correction[3])
{
    /* Use the prepared view basis, not an object's part rotation. Geometry is already emitted, so facing/material rules and
     * original machine state remain untouched. */
    for (int axis = 0; axis < 3; ++axis) {
        double value = 0.0;
        for (int world = 0; world < 3; ++world)
            value += camera_offset[world] * (int16_t)peek16(m, m->cpu.seg[S_DS], (uint16_t)(0x7B28 + 2 * (3 * world + axis)));
        correction[axis] = (int32_t)llround(value);
    }
}

/* F117_SCENE_MOTION_LOG=FILE (diagnostic, tools/scene_motion.py): where every copy really draws each thing, so what glides, steps and shakes can be told apart: under
 * "copy CLOCK T" (the step's clock, the place between the two steps) a line "p MODEL FACE ITEM NTH X Y Z SCALE" for the first corner of each primitive of the main scene
 * after "v VIEW HEADING PITCH ROLL" and the view matrix's nine words, and "m MODEL X Y HEIGHT T0 T1 T2" for each model of the right display's
 * picture (its place, then its translation in camera space), and "o WHAT ID X Y SIZE" for each overlay (rerun.c place_note). F117_SCENE_MOTION_FROM bounds it; at most 400 copies. F117_SCENE_MOTION_ONLY=o: the overlays alone, of the whole flight. */
static int motion_only(void) { static int v = -1; if (v < 0) { const char *e = getenv("F117_SCENE_MOTION_ONLY"); v = e && *e == 'o'; } return v; }
static FILE *motion_log(void)
{
    static FILE *f; static int on = -1; static unsigned long long from, last_clock; static double last_t = -1.0; static unsigned copies;
    if (on < 0) { const char *e = getenv("F117_SCENE_MOTION_LOG"), *a = getenv("F117_SCENE_MOTION_FROM"); if (a) from = strtoull(a, NULL, 0); f = e && *e ? fopen(e, "w") : NULL; on = f != NULL; }
    if (!on) return NULL;
    unsigned long long clock; double t; rerun_copy_place(&clock, &t);
    if (clock < from || (copies >= 400 && !motion_only())) { if (copies >= 400) fflush(f); return NULL; }
    if (clock != last_clock || t != last_t) { last_clock = clock; last_t = t; copies++; fprintf(f, "copy %llu %.5f\n", clock, t); }
    return f;
}
static void motion_scene(const remaster_frame *fr, const machine_t *m)
{
    FILE *f = motion_only() ? NULL : motion_log();
    if (!f) return;
    const uint16_t ds = m->cpu.seg[S_DS];
    fprintf(f, "v %02X %u %u %u", peek16(m, ds, 0xC0A6) & 0xFFu, peek16(m, ds, 0x2DEE), peek16(m, ds, 0x2DF0), peek16(m, ds, 0x2DF2));
    for (int i = 0; i < 9; i++) fprintf(f, " %d", (int16_t)peek16(m, ds, (uint16_t)(0x49BE + 2 * i)));
    fputc(10, f);
    static F117_TLS uint8_t nth[1024];
    memset(nth, 0, sizeof nth);
    uint32_t object = ~0u;
    for (size_t i = 0; i < fr->n; i++) {
        const remaster_prim *p = &fr->prim[i];
        if (!p->n) continue;
        const uint32_t o = p->owner >> 12; const unsigned md = p->model & 1023u;
        if (o != object) { object = o; if (nth[md] < 255) nth[md]++; }
        if (p->v[0].z > 0x10000) fprintf(f, "p %u %u %u %u %d %d %d %g\n", md, p->face, p->mesh_item, nth[md], p->v[0].x, p->v[0].y, p->v[0].z, p->inv_depth_scale);
    }
}
int remaster_live_places_wanted(void) { return getenv("F117_SCENE_MOTION_LOG") != NULL; }
void remaster_live_place(char what, unsigned id, double x, double y, double size)
{
    FILE *f = motion_log();
    if (f) fprintf(f, "o %c %u %.5f %.5f %.5f\n", what, id, x, y, size);
}
/* R153: the right display's camera picture is the game's own drawing, on the fine grid (hires.c) but from places in whole units: the ground against its camera, and the
 * target, which stands on the camera's axis. Its models get here (120A:0317, the translation [7CD2] just made from the place and the view's basis [7B28]) and take what
 * rounding had dropped, before the game turns the corners. */
void remaster_live_mfd_pose(remaster_live *r, machine_t *m)
{
    if (!r || !r->camera_mfd || !r->replay_copy || !r->pending) return;
    const uint16_t ds = m->cpu.seg[S_DS];
    int32_t t[3], add[3];
    for (int k = 0; k < 3; k++) t[k] = (int32_t)(peek16(m, ds, (uint16_t)(0x7CD2 + 4 * k)) | (uint32_t)peek16(m, ds, (uint16_t)(0x7CD4 + 4 * k)) << 16);
    double unit[3] = { 0, 0, 0 };                                      /* a unit along each of the view's axes */
    for (int k = 0; k < 9; k++) { const double w = (int16_t)peek16(m, ds, (uint16_t)(0x7B28 + 2 * k)); unit[k % 3] += w * w; }
    for (int k = 0; k < 3; k++) unit[k] = sqrt(unit[k]);
    if (!rerun_mfd_exact()) { /* only logged */
    } else if (r->mfd_axis > 0.0 && !memcmp(r->position, r->mfd_at, sizeof r->mfd_at) &&
        fabs((double)t[0]) <= 4.0 * unit[0] && fabs((double)t[1]) <= 4.0 * unit[1] && fabs(fabs((double)t[2]) - r->mfd_axis * unit[2]) <= 8.0 * unit[2]) {
        t[0] = t[1] = 0; t[2] = (int32_t)llround(t[2] < 0 ? -r->mfd_axis * unit[2] : r->mfd_axis * unit[2]);
    } else {
        model_camera_correction(m, r->pending_camera_offset, add);
        for (int k = 0; k < 3; k++) t[k] = (int32_t)((uint32_t)t[k] + (uint32_t)add[k]);
    }
    for (int k = 0; k < 3; k++) { poke16(m, ds, (uint16_t)(0x7CD2 + 4 * k), (uint16_t)t[k]); poke16(m, ds, (uint16_t)(0x7CD4 + 4 * k), (uint16_t)((uint32_t)t[k] >> 16)); }
    FILE *f = motion_only() ? NULL : motion_log();
    if (f) fprintf(f, "m %u %d %d %d %d %d %d\n", (unsigned)r->model, r->position[0], r->position[1], r->position[2], t[0], t[1], t[2]);
}

/* R185 (owner, 1 Jan 2027): how far from the eye a moving object's lines and lights are drawn whole, in map units (15.6 m): 12 is 187 m, where the side view's camera stands. The original
 * draws them one pixel thick at any distance, so at 1.5 km a wing light was as large as the wing tip and the drag chute's cable covered the jet. F117_MOVING_REACH=N tries others; 0: as before. */
static uint16_t moving_reach(void)
{
    static int reach = -1;
    if (reach < 0) { const char *e = getenv("F117_MOVING_REACH"); reach = e ? atoi(e) : 12; if (reach < 0 || reach > 65535) reach = 0; }
    return (uint16_t)reach;
}
/* The cords of a parachute are ropes, not parts of an airframe (owner, 1 Jan 2027: "a little thick"): your drag chute's six and the cable to the jet, and a shot-down pilot's
 * eight. They are whole only as far as 4 map units (62 m), so a third as thick as an aircraft's lines beyond 187 m. F117_CORD_REACH=N tries others; 0: like the aircraft's. */
static uint16_t cord_reach(void)
{
    static int reach = -1;
    if (reach < 0) { const char *e = getenv("F117_CORD_REACH"); reach = e ? atoi(e) : 4; if (reach < 0 || reach > 65535) reach = 0; }
    return moving_reach() ? (uint16_t)reach : 0;
}
static void thin_cords(const machine_t *m, unsigned bank, remaster_frame *f, size_t first)
{
    if (!cord_reach() || bank != peek16(m, m->cpu.seg[S_DS], 0xB78A)) return;      /* placement class 0: the jet's own models, and the pilot's parachute (9E3F) */
    for (size_t i = first; i < f->n; i++) {
        remaster_prim *p = &f->prim[i];
        const unsigned face = p->owner & 0x3FFu;
        if (p->kind == SCENE_LINES && (p->model == 35 || p->model == 11 || (p->model == 33 && (face == 0x4E || face == 0x4F)))) p->reach = cord_reach();
    }
}
/* The same for the scenery (R185; owner, 11 Nov 2026: same depth, same size). A ring's lines and lights are whole as far as the original draws that ring: 256, 1024 and 4096 map units. So a
 * street light of ring 2 stayed a large square at 16 km beside a village's of ring 1, a quarter as wide. Now no light is whole beyond 128 map units (2 km: a lamp of 8 m, smaller than a jet) and no line beyond 1024 (16 km), the
 * reach of the roads' own ring, whether the game draws the object itself or we do beyond its reach (else a runway's lights shrink to a quarter at once at 16 km); a ring that ends sooner keeps its rule (0). F117_SCENERY_REACH=LIGHTS,LINES tries others; 0: as before.
 * R191 (owner, 2 Jan 2027): a line of light shrinks like a lamp, not like a mast: what shines through the cracks of a hangar's doors, the lit edges of guard towers, a tent's open flap, the flame of a
 * refinery, the exhausts of a parked jet. Those are the lines in a lamp's colour (92h-97h; only 96h is used, grey by day and yellow at night) and the few in the flickering red of fire (0Dh): of the 61 colours
 * the models' lines have, no other lights up at night (docs/line-and-dot-sizes.md). F117_GLOW_REACH=N tries another distance for them, 0: as masts. */
static int line_of_light(unsigned colour) { return (colour >= 0x92u && colour <= 0x97u) || colour == 0x0Du; }
static uint16_t scenery_reach(const remaster_prim *p, int shrink, double inv_depth)
{
    static int lights = -1, lines, glow;
    if (lights < 0) {
        const char *e = getenv("F117_SCENERY_REACH"), *g = getenv("F117_GLOW_REACH");
        int a = 128, b = 1024;
        if (e && sscanf(e, "%d,%d", &a, &b) != 2) a = b = 0;
        lines = b > 0 && b < 65536 ? b : 0;
        glow = g ? atoi(g) : a;
        if (glow <= 0 || glow > 65535) glow = lines;
        lights = a > 0 && a < 65536 ? a : 0;
    }
    const int light = p->kind == SCENE_DOTS || (p->n == 2 && !memcmp(&p->v[0], &p->v[1], sizeof p->v[0])), want = light ? lights : line_of_light(p->colour_index) ? glow : lines;
    return want && (double)want < 16384.0 / inv_depth / (double)(1 << (shrink > 0 ? shrink : 0)) ? (uint16_t)want : 0;
}

/* A model's primitives from `first` are in the frame: shrink them about the object's origin when it was drawn at a coarser scale than its own ring
 * (the position is in the coarser units, the model's vertices are not), shift them by the ring-rounding correction, and set the inverse-depth scale. */
static void finish_model(remaster_scene *sc, remaster_frame *f, size_t first, int shrink, double inv_depth, const int32_t correction[3], int terrain)
{
    if (shrink > 0) {
        int32_t origin[3];
        remaster_scene_origin(sc, origin);
        for (size_t i = first; i < f->n; ++i) {
            remaster_prim *p = &f->prim[i];
            for (int vertex = 0; vertex < p->n; ++vertex) {
                int32_t *coordinates[3] = { &p->v[vertex].x, &p->v[vertex].y, &p->v[vertex].z };
                for (int axis = 0; axis < 3; ++axis)
                    *coordinates[axis] = origin[axis] + (int32_t)((*coordinates[axis] - (int64_t)origin[axis] + ((int64_t)1 << (shrink - 1))) >> shrink);
            }
        }
    }
    for (size_t i = first; i < f->n; ++i) {
        remaster_prim *p = &f->prim[i];
        p->inv_depth_scale = inv_depth;
        p->shrink = (uint8_t)(shrink > 0 ? shrink : 0);
        p->terrain = terrain || p->source != 0;
        p->reach = p->kind == SCENE_POLYGON ? 0 : p->terrain ? scenery_reach(p, shrink, inv_depth) : moving_reach();
        for (int vertex = 0; vertex < p->n; ++vertex) {
            int32_t *coordinates[3] = { &p->v[vertex].x, &p->v[vertex].y, &p->v[vertex].z };
            for (int axis = 0; axis < 3; ++axis) {
                const uint32_t bits = (uint32_t)*coordinates[axis] + (uint32_t)correction[axis];
                *coordinates[axis] = bits <= INT32_MAX ? (int32_t)bits : -(int32_t)(UINT32_MAX - bits) - 1;
            }
        }
    }
}

/* R131: a line of a model that a later face of the same model covers. The original paints a model's faces and lines in order, so a face painted after a line hides it
 * where they overlap (the F-117's rear edge behind its near tail fin). The compositors let a line show over its own object's faces within 1% of the distance (3% on the
 * hardware path), which is more than a jet's own depth in the outside views, so the covered part is taken off here, once, for every path: where a later face of the same
 * model lies over the line and is nearer by more than a hundredth of a percent. What stays visible is one line or several; an end cut by a face stops half a game pixel
 * before it, as the pen's square end reaches that far. F117_LINE_COVER=0 turns it off, F117_LINE_COVER_LOG=1 prints what is cut. */
enum { COVER_MAX = 12 };

/* What these rules and R132's below call a game pixel is the thickness of the model's lines: a whole one (256 of them to the picture's depth) as far as moving_reach, then smaller with the model,
 * down to a screen pixel (R185: a fin seen edge on was a game pixel thick at any distance, a square block on a jet 1.5 km away). */
static F117_TLS double g_pixels = 256.0;
static double model_pixels(const remaster_frame *f, size_t first, int height)
{
    double z = 0.0, whole = 0.0;
    const double reach = far_light_size() ? moving_reach() : 0.0;
    for (size_t i = first; i < f->n; i++) { z += f->prim[i].v[0].z; whole += reach * 8192.0 * (f->prim[i].inv_depth_scale > 0.0 ? f->prim[i].inv_depth_scale : 1.0); }
    if (!(whole > 0.0) || z <= whole) return 256.0;
    return fmin(256.0 * z / whole, fmax(256.0, 256.0 * height / 200.0));
}

/* the part of the line a + s * d (game pixels, 1/z) that face p covers: 1 with its ends in out, 0 for none */
static int line_covered_by(const remaster_prim *p, double ax, double ay, double az, double dx, double dy, double dz, double out[2])
{
    double px[REMASTER_PRIM_VERTICES], py[REMASTER_PRIM_VERTICES], pz[REMASTER_PRIM_VERTICES], area = 0.0;
    for (int v = 0; v < p->n; v++) {
        if (p->v[v].z <= 0x10000) return 0;
        px[v] = g_pixels * p->v[v].x / p->v[v].z; py[v] = g_pixels * p->v[v].y / p->v[v].z; pz[v] = 1.0 / p->v[v].z;
    }
    for (int v = 0; v < p->n; v++) { const int w = v + 1 < p->n ? v + 1 : 0; area += px[v] * py[w] - px[w] * py[v]; }
    if (fabs(area) < 0.02) return 0;                                                      /* seen edge on */
    const double sign = area > 0.0 ? 1.0 : -1.0;
    double s0 = 0.0, s1 = 1.0;
    for (int v = 0; v < p->n; v++) {
        const int w = v + 1 < p->n ? v + 1 : 0;
        const double ex = px[w] - px[v], ey = py[w] - py[v], len = sqrt(ex * ex + ey * ey);
        if (len < 1e-9) continue;
        const double inside = sign * (ex * (ay - py[v]) - ey * (ax - px[v])) / len, step = sign * (ex * dy - ey * dx) / len;      /* game pixels, positive inside */
        if (fabs(step) < 1e-9) { if (inside <= 0.01) return 0; continue; }                /* along the face's edge: not covered */
        const double cross = -inside / step;
        if (step > 0.0) { if (cross > s0) s0 = cross; } else if (cross < s1) s1 = cross;
    }
    if (s0 >= s1) return 0;
    int c = 1; double best = 0.0;                                                         /* the face's plane from its widest triangle: 1/z is linear on the screen */
    for (int v = 1; v + 1 < p->n; v++) {
        const double t = fabs((px[v] - px[0]) * (py[v + 1] - py[0]) - (px[v + 1] - px[0]) * (py[v] - py[0]));
        if (t > best) { best = t; c = v; }
    }
    if (best < 0.02) return 0;
    const double x1 = px[c] - px[0], y1 = py[c] - py[0], z1 = pz[c] - pz[0], x2 = px[c + 1] - px[0], y2 = py[c + 1] - py[0], z2 = pz[c + 1] - pz[0];
    const double det = x1 * y2 - x2 * y1, gx = (z1 * y2 - z2 * y1) / det, gy = (x1 * z2 - x2 * z1) / det;
    const double over = pz[0] + gx * (ax - px[0]) + gy * (ay - py[0]) - az * 1.0001, slope = gx * dx + gy * dy - dz * 1.0001;      /* positive: the face is nearer */
    if (over + slope * s0 <= 0.0 && over + slope * s1 <= 0.0) return 0;
    if (over + slope * s0 < 0.0) s0 = -over / slope; else if (over + slope * s1 < 0.0) s1 = -over / slope;
    out[0] = s0; out[1] = s1;
    return s1 > s0;
}

static void cut_covered_lines(remaster_frame *f, size_t first)
{
    static int on = -1, log_on;
    if (on < 0) { const char *e = getenv("F117_LINE_COVER"); on = !(e && atoi(e) == 0); log_on = getenv("F117_LINE_COVER_LOG") != NULL; }
    if (!on) return;
    for (size_t i = first; i < f->n; i++) {
        const remaster_prim line = f->prim[i];
        if (line.kind != SCENE_LINES || line.n != 2 || line.v[0].z <= 0x10000 || line.v[1].z <= 0x10000) continue;
        const double ax = g_pixels * line.v[0].x / line.v[0].z, ay = g_pixels * line.v[0].y / line.v[0].z, az = 1.0 / line.v[0].z;
        const double dx = g_pixels * line.v[1].x / line.v[1].z - ax, dy = g_pixels * line.v[1].y / line.v[1].z - ay, dz = 1.0 / line.v[1].z - az, length = sqrt(dx * dx + dy * dy);
        if (length < 0.01) continue;                                                      /* a light: its own rule (point_behind_own_surface) */
        double cover[COVER_MAX][2]; int nc = 0;                                           /* the covered parts, in order, apart from one another */
        for (size_t k = i + 1; k < f->n && nc < COVER_MAX; k++) {
            const remaster_prim *p = &f->prim[k];
            unsigned idx = 0; double part[2];
            if (p->kind != SCENE_POLYGON || p->n < 3 || p->owner >> 12 != line.owner >> 12) continue;
            if (word_style(p->colour_word, p->darken, &idx) >= 1) continue;               /* a see-through fill covers nothing */
            if (!line_covered_by(p, ax, ay, az, dx, dy, dz, part)) continue;
            int at = 0;
            while (at < nc && cover[at][1] < part[0] - 1e-6) at++;
            int last = at;
            while (last < nc && cover[last][0] <= part[1] + 1e-6) {
                if (cover[last][0] < part[0]) part[0] = cover[last][0];
                if (cover[last][1] > part[1]) part[1] = cover[last][1];
                last++;
            }
            memmove(&cover[at + 1], &cover[last], (size_t)(nc - last) * sizeof cover[0]);
            memcpy(cover[at], part, sizeof part);
            nc += 1 - (last - at);
        }
        if (!nc) continue;
        double keep[COVER_MAX + 1][2]; int nk = 0;
        double pen = 0.5 / length;
        if (line.reach && line.reach < moving_reach()) {                                   /* a cord: the pen is thinner than the aircraft's lines, which g_pixels measures in */
            const double thick = line.reach * 8192.0 * (line.inv_depth_scale > 0.0 ? line.inv_depth_scale : 1.0) / (((double)line.v[0].z + line.v[1].z) * 0.5) * g_pixels / 256.0;
            if (thick < 1.0) pen *= thick;
        }
        double from = 0.0;
        for (int c = 0; c <= nc; c++) {
            const double lo = c ? from + pen : 0.0, hi = c < nc ? cover[c][0] - pen : 1.0;
            if (hi - lo > 1e-6) { keep[nk][0] = lo; keep[nk][1] = hi; nk++; }
            if (c < nc) from = cover[c][1];
        }
        if (log_on)
            fprintf(stderr, "[line-cover] model %u line %03X inv %g length %.1f covered in %d from %.3f to %.3f, %d left\n", (unsigned)line.model, (unsigned)(line.owner & 0xFFFu), line.inv_depth_scale, length, nc, cover[0][0], cover[nc - 1][1], nk);
        if (!remaster_frame_room(f, (size_t)nk)) continue;                                /* no memory for the pieces: leave the line whole */
        memmove(&f->prim[i + (size_t)nk], &f->prim[i + 1], (f->n - i - 1) * sizeof *f->prim);
        f->n = f->n - 1 + (size_t)nk;
        for (int k = 0; k < nk; k++) {
            remaster_prim *q = &f->prim[i + (size_t)k];
            *q = line;
            for (int v = 0; v < 2; v++) {
                const double s = keep[k][v], z = 1.0 / (az + dz * s);
                if (s == (double)v) continue;                                             /* this end is the line's own */
                q->v[v].x = (int32_t)llround((ax + dx * s) * z / g_pixels);
                q->v[v].y = (int32_t)llround((ay + dy * s) * z / g_pixels);
                q->v[v].z = (int32_t)llround(z);
            }
        }
        i += (size_t)nk; i--;                                                             /* past the pieces (back one when none is left) */
    }
}

/* R132: a flat part of an aircraft or a weapon seen edge on. The original fills a face with both its edges included, so a wheel, a tail fin or a wing is at least one
 * of its pixels thick from any side; drawn at its true thickness it shrinks to nothing, and a jet seen from behind lost its wheels and, farther off, its wings. Such
 * a face (remaster_prim.plate) gets a strip along its length, as thick as the original's pixel. The strip thins out as the face turns towards the camera, as it goes
 * from one pixel to two and, for a face shorter than two pixels, down to none at half a pixel, so that nothing appears at once. The strip is as far as the face's farthest
 * corner, so that the rest of the model shows over it, and it is open where one of the model's lights stands: a light is hidden when its middle is behind its own
 * model, and a wing's edge must not hide the light on the wing. Such a light is also brought forward to the
 * wing's nearest corner: edge on, the wing's own depth changes too much within a pixel to say whether the light is behind it. There is no strip where the face
 * only closes something solid (solid_gaps). F117_THIN_FACES=0 turns it off. */
typedef struct { double x[REMASTER_PRIM_VERTICES], y[REMASTER_PRIM_VERTICES], length, ux, uy, low, high; int a; } flat_face;

static int measure_face(const remaster_prim *p, flat_face *m)      /* on the screen, in game pixels: its longest line, from corner a along (ux, uy), and how far it reaches to both sides */
{
    int b = 0;
    m->a = 0; m->length = 0.0; m->low = m->high = 0.0;
    for (int v = 0; v < p->n; v++) {
        if (p->v[v].z <= 0x10000) return 0;
        m->x[v] = g_pixels * p->v[v].x / p->v[v].z; m->y[v] = g_pixels * p->v[v].y / p->v[v].z;
    }
    for (int v = 0; v < p->n; v++) for (int w = v + 1; w < p->n; w++) {
        const double d = (m->x[w] - m->x[v]) * (m->x[w] - m->x[v]) + (m->y[w] - m->y[v]) * (m->y[w] - m->y[v]);
        if (d > m->length) { m->length = d; m->a = v; b = w; }
    }
    if (m->length < 1e-6) return 0;
    m->length = sqrt(m->length);
    m->ux = (m->x[b] - m->x[m->a]) / m->length; m->uy = (m->y[b] - m->y[m->a]) / m->length;
    for (int v = 0; v < p->n; v++) {
        const double across = (m->y[v] - m->y[m->a]) * m->ux - (m->x[v] - m->x[m->a]) * m->uy;
        if (across < m->low) m->low = across;
        if (across > m->high) m->high = across;
    }
    return 1;
}

static double face_turn(const remaster_prim *p)                    /* the cosine between the face's normal and the line to it: 0 edge on, 1 square to the camera */
{
    double n[3] = { 0, 0, 0 }, c[3] = { 0, 0, 0 };
    for (int v = 0; v < p->n; v++) {
        const remaster_v3 *q = &p->v[v], *r = &p->v[v + 1 < p->n ? v + 1 : 0], *o = &p->v[0];
        const double x1 = (double)q->x - o->x, y1 = (double)q->y - o->y, z1 = (double)q->z - o->z, x2 = (double)r->x - o->x, y2 = (double)r->y - o->y, z2 = (double)r->z - o->z;
        n[0] += y1 * z2 - z1 * y2; n[1] += z1 * x2 - x1 * z2; n[2] += x1 * y2 - y1 * x2;
        c[0] += q->x; c[1] += q->y; c[2] += q->z;
    }
    const double d = sqrt((n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) * (c[0] * c[0] + c[1] * c[1] + c[2] * c[2]));
    return d > 0.0 ? fabs(n[0] * c[0] + n[1] * c[1] + n[2] * c[2]) / d : 1.0;
}

static int cmp_double(const void *a, const void *b) { const double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }

typedef struct { double at[32][2]; int n; } strip_gaps;              /* the parts of a strip that are left open, in game pixels along it */

static void add_gap(strip_gaps *g, double lo, double hi)
{
    if (hi > lo && g->n < (int)(sizeof g->at / sizeof g->at[0])) { g->at[g->n][0] = lo; g->at[g->n][1] = hi; g->n++; }
}

/* The face lies in the plane of q, another face of its model; with `inside` set it must also lie within q. The corners are rounded, so q's size decides how near is near. */
static int in_plane_of(const remaster_prim *q, const remaster_prim *face, int inside)
{
    double n[3] = { 0, 0, 0 }, size = 0.0;
    const remaster_v3 *o = &q->v[0];
    for (int v = 1; v + 1 < q->n; v++) {
        const remaster_v3 *a = &q->v[v], *b = &q->v[v + 1];
        const double x1 = (double)a->x - o->x, y1 = (double)a->y - o->y, z1 = (double)a->z - o->z, x2 = (double)b->x - o->x, y2 = (double)b->y - o->y, z2 = (double)b->z - o->z;
        n[0] += y1 * z2 - z1 * y2; n[1] += z1 * x2 - x1 * z2; n[2] += x1 * y2 - y1 * x2;
        size = fmax(size, sqrt(x1 * x1 + y1 * y1 + z1 * z1));
    }
    const double area = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]), slack = size * 0.01;
    if (area <= 0.0) return 0;
    for (int c = 0; c < face->n; c++) {
        const remaster_v3 *p = &face->v[c];
        if (fabs(n[0] * ((double)p->x - o->x) + n[1] * ((double)p->y - o->y) + n[2] * ((double)p->z - o->z)) > slack * area) return 0;
        for (int v = 0; v < q->n && inside; v++) {
            const remaster_v3 *a = &q->v[v], *b = &q->v[v + 1 < q->n ? v + 1 : 0];
            const double ex = (double)b->x - a->x, ey = (double)b->y - a->y, ez = (double)b->z - a->z, px = (double)p->x - a->x, py = (double)p->y - a->y, pz = (double)p->z - a->z;
            if (n[0] * (ey * pz - ez * py) + n[1] * (ez * px - ex * pz) + n[2] * (ex * py - ey * px) < -slack * area * sqrt(ex * ex + ey * ey + ez * ez)) return 0;
        }
    }
    return 1;
}

/* The face is painted over completely: a later one in the same plane reaches past all its corners, as the right wing does over its aileron without D191. The one on top has the strip. */
static int painted_over(const remaster_frame *f, size_t end, size_t self, const remaster_prim *face)
{
    for (size_t k = self + 1; k < end; k++) {
        const remaster_prim *q = &f->prim[k];
        unsigned idx = 0;
        if (q->plate && q->kind == SCENE_POLYGON && q->n >= 3 && q->model == face->model && word_style(q->colour_word, q->darken, &idx) < 1 && in_plane_of(q, face, 1)) return 1;
    }
    return 0;
}

/* Where the face (measured in m, its corners `along` the strip) only closes something solid, as the belly's sheet does under the sides: a face that is no plate, or a
 * plate in the same plane that is wide enough to be seen (the wing beside its narrow rear edge), goes on from the strip, above or below it, and the plate stands out from it towards the camera by less than two game pixels. A strip there would be a dark band round the body. */
static void solid_gaps(const remaster_frame *f, size_t first, size_t end, size_t self, const remaster_prim *face, const flat_face *m, const double *along, strip_gaps *g)
{
    const double mid = (m->low + m->high) * 0.5, reach = (m->high - m->low) * 0.5 + 0.3;
    flat_face other;
    for (int v = 0; v < face->n; v++) {
        const int w = v + 1 < face->n ? v + 1 : 0;
        const double length = along[w] - along[v];
        if (fabs(length) < 1e-3) continue;
        const double z0 = 1.0 / face->v[v].z, z1 = 1.0 / face->v[w].z, half = (along[v] + along[w]) * 0.5;
        int near_side = 1;                                         /* of the face's edges over the same place, the one towards the camera */
        for (int a = 0; a < face->n && near_side; a++) {
            const int b = a + 1 < face->n ? a + 1 : 0;
            if (a == v || (along[a] - half) * (along[b] - half) >= 0.0) continue;
            near_side = 1.0 / face->v[a].z + (1.0 / face->v[b].z - 1.0 / face->v[a].z) * (half - along[a]) / (along[b] - along[a]) <= (z0 + z1) * 0.5;
        }
        if (!near_side) continue;
        for (int side = -1; side <= 1; side += 2) {
            const double across = mid + side * reach, back = 1.0 - 2.0 / g_pixels;
            const double ax = m->x[m->a] + m->ux * along[v] - m->uy * across, ay = m->y[m->a] + m->uy * along[v] + m->ux * across;
            for (size_t k = first; k < end; k++) {
                const remaster_prim *q = &f->prim[k];
                unsigned idx = 0; double part[2];
                if (k == self || q->kind != SCENE_POLYGON || q->n < 3 || word_style(q->colour_word, q->darken, &idx) >= 1) continue;
                if (q->plate && (!measure_face(q, &other) || other.high - other.low < 1.0 || !in_plane_of(q, face, 0))) continue;
                if (!line_covered_by(q, ax, ay, z0 * back, m->ux * length, m->uy * length, (z1 - z0) * back, part)) continue;
                const double p0 = along[v] + part[0] * length, p1 = along[v] + part[1] * length;
                add_gap(g, p0 < p1 ? p0 : p1, p0 < p1 ? p1 : p0);
            }
        }
    }
}

/* how wide the face would be at s if it were seen square on, in game pixels: its reach towards the camera and, for a narrow face that is not edge on (the brace beside a wheel), its width on the screen */
static double width_at(const remaster_prim *face, const flat_face *m, const double *along, double s)
{
    double left = 1e9, right = -1e9, low = 1e9, high = 0.0;                                  /* 1/z of the face's two sides at s */
    for (int v = 0; v < face->n; v++) {
        const int w = v + 1 < face->n ? v + 1 : 0;
        const double z0 = 1.0 / face->v[v].z, z1 = 1.0 / face->v[w].z, a = along[v] < along[w] ? along[v] : along[w], b = along[v] < along[w] ? along[w] : along[v];
        if (s < a - 1e-6 || s > b + 1e-6) continue;
        const double e0 = b - a < 1e-6 ? z0 : z0 + (z1 - z0) * (s - along[v]) / (along[w] - along[v]), e1 = b - a < 1e-6 ? z1 : e0;
        const double c0 = (m->y[v] - m->y[m->a]) * m->ux - (m->x[v] - m->x[m->a]) * m->uy, c1 = (m->y[w] - m->y[m->a]) * m->ux - (m->x[w] - m->x[m->a]) * m->uy;
        const double d0 = b - a < 1e-6 ? c0 : c0 + (c1 - c0) * (s - along[v]) / (along[w] - along[v]), d1 = b - a < 1e-6 ? c1 : d0;
        left = fmin(left, fmin(d0, d1)); right = fmax(right, fmax(d0, d1));
        if (e0 < low) low = e0;
        if (e1 < low) low = e1;
        if (e0 > high) high = e0;
        if (e1 > high) high = e1;
    }
    if (high <= 0.0) return 0.0;
    const double reach = (high - low) / high * g_pixels, across = right - left;
    return sqrt(reach * reach + across * across);
}

static void keep_thin_faces(remaster_frame *f, size_t first)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("F117_THIN_FACES"); on = !(e && atoi(e) == 0); }
    if (!on) return;
    const size_t end = f->n;                                       /* the strips come after the model's own faces */
    for (size_t i = first; i < end; i++) {
        const remaster_prim face = f->prim[i];
        unsigned idx = 0;
        flat_face m;
        if (!face.plate || face.kind != SCENE_POLYGON || face.n < 3 || face.flat || word_style(face.colour_word, face.darken, &idx) != 0) continue;
        if (!measure_face(&face, &m) || m.length <= 0.5 || m.high - m.low >= 2.0) continue;
        const double turn = face_turn(&face), slim = (m.high - m.low) / m.length;
        const double edge_on = (0.35 - turn) / 0.15, narrow = (0.2 - slim) / 0.1, part = edge_on > narrow ? edge_on : narrow;      /* seen edge on, or long and narrow from any side (a wheel's leg) */
        if (part <= 0.0) continue;
        double thick = m.high - m.low < 1.0 ? 1.0 : 2.0 - (m.high - m.low);
        if (m.length < 2.0) thick *= (m.length - 0.5) / 1.5;
        if (part < 1.0) thick *= part;
        if (thick < 0.05 || painted_over(f, end, i, &face)) continue;
        double st = 0.0, sz = 0.0, stt = 0.0, stz = 0.0, along[REMASTER_PRIM_VERTICES];
        for (int v = 0; v < face.n; v++) {
            const double z = 1.0 / face.v[v].z;
            along[v] = (m.x[v] - m.x[m.a]) * m.ux + (m.y[v] - m.y[m.a]) * m.uy;
            st += along[v]; sz += z; stt += along[v] * along[v]; stz += along[v] * z;
        }
        const double det = face.n * stt - st * st;                 /* its depth along the strip: the best line through the corners, moved back to the farthest */
        if (det <= 0.0) continue;
        const double slope = (face.n * stz - st * sz) / det;
        double start = (sz - slope * st) / face.n, back = 0.0;
        for (int v = 0; v < face.n; v++) { const double d = 1.0 / face.v[v].z - (start + slope * along[v]); if (d < back) back = d; }
        start += back;
        const double mid = (m.low + m.high) * 0.5;
        double nearest = face.v[0].z, farthest = face.v[0].z;
        for (int v = 1; v < face.n; v++) { if (face.v[v].z < nearest) nearest = face.v[v].z; if (face.v[v].z > farthest) farthest = face.v[v].z; }
        strip_gaps gaps; gaps.n = 0;
        solid_gaps(f, first, end, i, &face, &m, along, &gaps);
        for (size_t k = first; k < end; k++) {                     /* the lights along the strip */
            remaster_prim *q = &f->prim[k];
            if (q->kind == SCENE_LINES ? q->n != 2 || q->v[0].x != q->v[1].x || q->v[0].y != q->v[1].y || q->v[0].z != q->v[1].z : q->kind != SCENE_DOTS) continue;
            for (int v = 0; v < (q->kind == SCENE_LINES ? 1 : q->n); v++) {
                if (q->v[v].z <= 0x10000) continue;
                const double lx = g_pixels * q->v[v].x / q->v[v].z - m.x[m.a], ly = g_pixels * q->v[v].y / q->v[v].z - m.y[m.a], at = lx * m.ux + ly * m.uy;
                if (fabs(ly * m.ux - lx * m.uy - mid) > thick * 0.5 + 0.35 || at < -0.35 || at > m.length + 0.35) continue;
                int hidden = 0;                                    /* the body really is in front of it: left as it is */
                for (size_t b = first; b < end && !hidden; b++) {
                    const remaster_prim *w = &f->prim[b];
                    double part[2];
                    hidden = w->kind == SCENE_POLYGON && w->n >= 3 && !w->plate && word_style(w->colour_word, w->darken, &idx) < 1 &&
                             line_covered_by(w, lx + m.x[m.a] - 0.25, ly + m.y[m.a], 1.0 / q->v[v].z, 0.5, 0.0, 0.0, part) && part[0] <= 0.5 && part[1] >= 0.5;
                }
                if (hidden) continue;
                add_gap(&gaps, at - 0.35, at + 0.35);
                if (q->v[v].z <= nearest || q->v[v].z > farthest * 1.001) continue;
                const double forward = nearest / q->v[v].z;        /* the same place on the screen */
                for (int e = v; e < (q->kind == SCENE_LINES ? 2 : v + 1); e++) {
                    q->v[e].x = (int32_t)llround(q->v[e].x * forward); q->v[e].y = (int32_t)llround(q->v[e].y * forward); q->v[e].z = (int32_t)llround(nearest);
                }
            }
        }
        qsort(gaps.at, (size_t)gaps.n, sizeof gaps.at[0], cmp_double);      /* by where they begin */
        double stop[REMASTER_PRIM_VERTICES + 2]; int stops = 0;    /* where its width may change: the corners */
        for (int v = 0; v < face.n; v++) if (along[v] > 1e-3 && along[v] < m.length - 1e-3) stop[stops++] = along[v];
        qsort(stop, (size_t)stops, sizeof stop[0], cmp_double);
        double full = 0.0;                                         /* the strip narrows where the face itself does, as at the point of the nose */
        for (int v = 0; v < face.n; v++) { const double w = width_at(&face, &m, along, along[v]); if (w > full) full = w; }
        const double rod = 0.6 * fmin(fmax((0.2 - full / m.length) / 0.1, 0.0), 1.0);      /* but a part that is long and narrow by itself, as a wheel's leg, its brace and its door, keeps more than half its thickness to the end */
        if (full > 3.0) full = 3.0;
        if (full < 1e-6) continue;
        stop[stops++] = m.length;
        double from = 0.0;
        for (int c = 0; c <= gaps.n; c++) {
            const double upto = c < gaps.n ? gaps.at[c][0] : m.length;
            for (int t = 0; t < stops && from < upto; t++) {
                if (stop[t] <= from) continue;
                const double to = stop[t] < upto ? stop[t] : upto, a0 = fmin(width_at(&face, &m, along, from) / full, 1.0), a1 = fmin(width_at(&face, &m, along, to) / full, 1.0), w0 = thick * (a0 + (1.0 - a0) * rod), w1 = thick * (a1 + (1.0 - a1) * rod);
                remaster_prim strip = face;
                strip.n = 4; strip.owner = (face.owner & ~0x7FFu) | 0x400u | (face.owner & 0x3FFu);      /* a face of its own: the real one is so steep that no depth may be read from both */
                int bad = to - from < 1e-3 || (w0 < 0.05 && w1 < 0.05) || !remaster_frame_room(f, 1);
                for (int v = 0; v < 4 && !bad; v++) {
                    const int late = v == 1 || v == 2;
                    const double s = late ? to : from, across = mid + (v < 2 ? -0.5 : 0.5) * (late ? w1 : w0), inv = (start + slope * s) * 0.9999;
                    if (inv <= 0.0 || 1.0 / inv <= 0x10000 || 1.0 / inv >= INT32_MAX) { bad = 1; break; }
                    const double depth = 1.0 / inv, sx = m.x[m.a] + m.ux * s - m.uy * across, sy = m.y[m.a] + m.uy * s + m.ux * across;
                    strip.v[v].x = (int32_t)llround(sx * depth / g_pixels);
                    strip.v[v].y = (int32_t)llround(sy * depth / g_pixels);
                    strip.v[v].z = (int32_t)llround(depth);
                }
                if (!bad) f->prim[f->n++] = strip;
                from = to;
            }
            if (c < gaps.n && gaps.at[c][1] > from) from = gaps.at[c][1];
        }
    }
}

static void poke16(machine_t *m, uint16_t seg, uint16_t off, uint16_t v)
{
    const uint32_t at = ((uint32_t)seg << 4) + off;
    m->mem[at & 0xFFFFF] = (uint8_t)v; m->mem[(at + 1) & 0xFFFFF] = (uint8_t)(v >> 8);
}

static void air_model_or_dot(remaster_live *r, machine_t *m, size_t first, int depth, int id, int unit);
static uint16_t nld16(const uint8_t *ds, unsigned off);
static void nst16(uint8_t *ds, unsigned off, uint16_t v);
/* R47's fade (by the true depth) for every far object, the game-placed ones and those of several parts too (owner, 10 Dec 16:41, after the pictures: a few
 * distant specks a shade darker); F117_FAR_FADE_ALL=0 gives those objects the game's own fade (by the drawn level's depth) as before */
static int far_fade_all(void)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("F117_FAR_FADE_ALL"); on = !(e && atoi(e) == 0); }
    return on;
}

/* F117_NATIVE_MULTI=0 (diagnostic): objects of several parts are always placed by the game */
static int multi_parts_on(void)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("F117_NATIVE_MULTI"); on = !(e && atoi(e) == 0); }
    return on;
}

/* The multi-part template for an object whose camera-space translation is `translation` (the game picks the detail level by |high word of z|), or -1. */
static int multi_find(const remaster_live *r, const machine_t *m, uint16_t bank, uint16_t model, const uint32_t translation[3])
{
    if (!r->nmtmpl) return -1;
    { static int mcheck = -1; if (mcheck < 0) mcheck = getenv("F117_MULTI_CHECK") != NULL; if (mcheck) return -1; }   /* the checker needs the game to place them */
    const uint16_t z = (uint16_t)(translation[2] >> 16), depth = z & 0x8000 ? (uint16_t)(0u - z) : z;
    uint16_t lod;
    if (((uint32_t)bank << 4) + SCENE_SEGMENT > 0x100000 || !scene_mesh_lod(m->mem + ((uint32_t)bank << 4), model, depth, &lod)) return -1;
    for (unsigned i = 0; i < r->nmtmpl; i++)
        if (r->mtmpl[i].bank == bank && r->mtmpl[i].model == model && r->mtmpl[i].lod == lod) return (int)i;
    return -1;
}

/* A part turns (a radar): its rotation is the angle word the part stream's byte picks in the settings table ([7D4E]), so the template holds while those words do. */
static int multi_fresh(const remaster_live *r, int i, const uint8_t *ds)
{
    for (int k = 1; k < r->mtmpl[i].parts; k++)
        if (nld16(ds, r->mtmpl[i].angle_at[k]) != r->mtmpl[i].angle[k]) return 0;
    return 1;
}

/* The further parts of a multi-part template's object, in the segment `ds` (offsets as in DS) where the template is in place and the base part's eye (7C6C) and
 * translation (7CDE) are already this object's: each part's translation the base's plus the template's constant difference (120A:043C adds the pivot through
 * the base matrix and, negated, through the part's to the base translation), its eye the base eye less the pivot through the transpose at the part's pair + 12h
 * (1452:021B: the high words of the three products summed, doubled). The lights are the template's (they do not depend on the place). */
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void multi_patch(uint8_t *ds, const uint8_t *tbytes, int parts, const int16_t (*off)[3])
{
    for (int k = 1; k < parts; k++) {
        for (int a = 0; a < 3; a++) {
            const unsigned at = 0x7CDE + 12 * k + 4 * a, base = 0x7CDE + 4 * a;
            const uint32_t v = le32(tbytes + at - TEMPLATE_AT) - le32(tbytes + base - TEMPLATE_AT) + le32(ds + base);
            ds[at] = (uint8_t)v; ds[at + 1] = (uint8_t)(v >> 8); ds[at + 2] = (uint8_t)(v >> 16); ds[at + 3] = (uint8_t)(v >> 24);
        }
        int16_t e[3];
        for (int a = 0; a < 3; a++) e[a] = (int16_t)(uint16_t)((uint16_t)(ds[0x7C6C + 2 * a] | ds[0x7C6D + 2 * a] << 8) - (uint16_t)off[k][a]);
        const unsigned tr = 0x7B5E + 0x24 * k;
        for (int c = 0; c < 3; c++) {
            uint16_t sum = 0;
            for (int row = 0; row < 3; row++) {
                const int16_t mv = (int16_t)(uint16_t)(ds[tr + 6 * row + 2 * c] | ds[tr + 6 * row + 2 * c + 1] << 8);
                sum = (uint16_t)(sum + (uint16_t)(((int32_t)e[row] * mv) >> 16));
            }
            const uint16_t out = (uint16_t)(sum << 1);
            ds[0x7C6C + 6 * k + 2 * c] = (uint8_t)out; ds[0x7C6D + 6 * k + 2 * c] = (uint8_t)(out >> 8);
        }
    }
}

/* The pose state of the terrain object just placed, kept for its model when it has no parts (the part count [7D58] not above zero) and is a
 * perspective one: every terrain object is placed with zero angles, so a model's pose differs between two of them only by position. */
static void capture_template(remaster_live *r, machine_t *m)
{
    const uint16_t ds = m->cpu.seg[S_DS];
    const int parts = (int16_t)peek16(m, ds, 0x7D58);
    if (parts > 1 && parts <= SCENE_PARTS && !m->mem[(((uint32_t)ds << 4) + 0x7D8E) & 0xFFFFF] && !remaster_scene_has_shared(r->scene) &&
        ((uint32_t)r->bank << 4) + SCENE_SEGMENT <= 0x100000 && multi_parts_on()) {
        /* the detail level the game chose: by the depth of the base part's translation (7CDE, the copy 120A:0317 keeps; 7CD2 holds the part being projected) */
        const uint16_t z = peek16(m, ds, 0x7CE8), depth = z & 0x8000 ? (uint16_t)(0u - z) : z;
        uint16_t lod;
        if (!scene_mesh_lod(m->mem + ((uint32_t)r->bank << 4), r->model, depth, &lod) || (int16_t)peek16(m, r->bank, (uint16_t)(lod + 2)) != parts) return;
        unsigned i = 0;
        while (i < r->nmtmpl && !(r->mtmpl[i].bank == r->bank && r->mtmpl[i].model == r->model && r->mtmpl[i].lod == lod)) i++;
        static int mcheck = -1;
        if (mcheck < 0) mcheck = getenv("F117_MULTI_CHECK") != NULL;
        if (mcheck && i < r->nmtmpl && ((uint32_t)ds << 4) + SCENE_SEGMENT <= 0x100000) {
            /* F117_MULTI_CHECK=1 (checker): the pose this object would have had from the template, against the one the game built */
            static uint8_t tmp[SCENE_SEGMENT];
            static unsigned same, differ, stale; static int shown;
            const uint8_t *live = m->mem + ((uint32_t)ds << 4), *tb = r->mtmpl[i].bytes;
            if (memcmp(live + TEMPLATE_AT, tb, 18) || memcmp(live + 0x7C9C, tb + (0x7C9C - TEMPLATE_AT), 6) || !multi_fresh(r, (int)i, live)) stale++;
            else {
                memcpy(tmp, live, SCENE_SEGMENT);
                memcpy(tmp + TEMPLATE_AT, tb, TEMPLATE_LEN);
                int16_t pos[3];
                for (int a = 0; a < 3; a++) { pos[a] = (int16_t)nld16(live, 0x7CCC + 2 * a); nst16(tmp, 0x7CCC + 2 * a, (uint16_t)pos[a]); }
                uint32_t tr[3] = { 0, 0, 0 };
                for (int k = 0; k < 3; k++) for (int row = 0; row < 3; row++) tr[k] += (uint32_t)((int32_t)pos[row] * (int16_t)nld16(tmp, TEMPLATE_AT + 2 * (3 * row + k)));
                uint16_t eye[3], out[3];
                for (int a = 0; a < 3; a++) eye[a] = (uint16_t)(0 - (uint16_t)pos[a]);
                for (int k = 0; k < 3; k++) {
                    uint16_t sum = 0;
                    for (int row = 0; row < 3; row++) sum = (uint16_t)(sum + (uint16_t)(((int32_t)(int16_t)eye[row] * (int16_t)nld16(tmp, 0x7B5E + 6 * row + 2 * k)) >> 16));
                    out[k] = (uint16_t)(sum << 1);
                }
                for (int a = 0; a < 3; a++) nst16(tmp, 0x7C6C + 2 * a, out[a]);
                for (int k = 0; k < 3; k++) {
                    nst16(tmp, 0x7CD2 + 4 * k, (uint16_t)tr[k]); nst16(tmp, 0x7CD4 + 4 * k, (uint16_t)(tr[k] >> 16));
                    nst16(tmp, 0x7CDE + 4 * k, (uint16_t)tr[k]); nst16(tmp, 0x7CE0 + 4 * k, (uint16_t)(tr[k] >> 16));
                }
                multi_patch(tmp, tb, r->mtmpl[i].parts, r->mtmpl[i].off);
                static const struct { const char *what; unsigned at, stride, len; } f[] = {
                    { "matrix", 0x7B4C, 36, 36 }, { "translation", 0x7CDE, 12, 12 }, { "eye", 0x7C6C, 6, 6 }, { "light", 0x7C9C, 6, 6 } };
                int bad = 0;
                for (unsigned q = 0; q < 4; q++)
                    for (int k = 0; k < parts; k++) {
                        const unsigned at = f[q].at + f[q].stride * (unsigned)k;
                        if (memcmp(tmp + at, live + at, f[q].len)) {
                            bad = 1;
                            if (shown < 40) {
                                shown++;
                                fprintf(stderr, "[multi-check] bank %04X model %u lod %04X parts %d: part %d %s differs:", (unsigned)r->bank, (unsigned)r->model, (unsigned)lod, parts, k, f[q].what);
                                for (unsigned b = 0; b < f[q].len; b += 2) fprintf(stderr, " %04X/%04X", nld16(tmp, at + b), nld16(live, at + b));
                                fprintf(stderr, "\n");
                            }
                        }
                    }
                {   /* everything else the template carries that the scene reads */
                    static const unsigned words[] = { 0x7D4E, 0x7D50, 0x7D58, 0x7D5A, 0x7D5C, 0x7D80, 0x7D8A };
                    for (unsigned q = 0; q < sizeof words / sizeof words[0]; q++)
                        if (nld16(tmp, words[q]) != nld16(live, words[q])) {
                            bad = 1;
                            if (shown < 40) { shown++; fprintf(stderr, "[multi-check] model %u: DS:%04X template %04X game %04X\n", (unsigned)r->model, words[q], nld16(tmp, words[q]), nld16(live, words[q])); }
                        }
                }
                if (bad) differ++; else same++;
            }
            if ((same + differ + stale) % 200 == 0) fprintf(stderr, "[multi-check] %u same, %u differ, %u stale template\n", same, differ, stale);
        }
        if (i == r->nmtmpl) {                                            /* a new one; with the table full, in place of the oldest */
            if (r->nmtmpl == sizeof r->mtmpl / sizeof r->mtmpl[0]) { REMASTER_LIMIT("models of several parts kept"); i = r->mtmpl_next++ % r->nmtmpl; }
            else r->nmtmpl++;
        }
        r->mtmpl[i].bank = r->bank; r->mtmpl[i].model = r->model; r->mtmpl[i].lod = lod; r->mtmpl[i].parts = parts;
        const uint16_t pivots = (uint16_t)(lod + 4 + 2 * (parts - 1));     /* the stream: the part count, two bytes of rotation per further part, then six of pivot */
        for (int k = 1; k < parts; k++)
            for (int a = 0; a < 3; a++) r->mtmpl[i].off[k][a] = (int16_t)peek16(m, r->bank, (uint16_t)(pivots + 6 * (k - 1) + 2 * a));
        const uint16_t settings = peek16(m, ds, 0x7D4E);
        for (int k = 1; k < parts; k++) {
            const uint8_t pick = m->mem[(((uint32_t)r->bank << 4) + (uint16_t)(lod + 4 + 2 * (k - 1))) & 0xFFFFF];
            r->mtmpl[i].angle_at[k] = (uint16_t)(settings + 2 * pick);
            r->mtmpl[i].angle[k] = peek16(m, ds, r->mtmpl[i].angle_at[k]);
        }
        memcpy(r->mtmpl[i].bytes, m->mem + (((uint32_t)ds << 4) + TEMPLATE_AT), TEMPLATE_LEN);
        return;
    }
    if (parts < 0 || parts > 1 || m->mem[(((uint32_t)ds << 4) + 0x7D8E) & 0xFFFFF]) return;     /* none or the base part only; more parts: the game's own pose */
    unsigned i = 0;
    while (i < r->ntmpl && !(r->tmpl[i].bank == r->bank && r->tmpl[i].model == r->model)) i++;
    if (i == r->ntmpl) {
        if (r->ntmpl == sizeof r->tmpl / sizeof r->tmpl[0]) { REMASTER_LIMIT("models kept"); return; }
        r->ntmpl++;
    }
    r->tmpl[i].bank = r->bank; r->tmpl[i].model = r->model;
    r->tmpl[i].parts = remaster_scene_has_shared(r->scene) ? -1 : parts;      /* -1: shared vertices, always the game's own pose */
    memcpy(r->tmpl[i].bytes, m->mem + (((uint32_t)ds << 4) + TEMPLATE_AT), TEMPLATE_LEN);
}

/* F117_NATIVE_CHECK: an object drawn natively (its primitives kept in chk[], not in the frame) is compared with the game's own drawing of the same
 * model at the same position, which arrives from `guest_first` on (a deferred object arrives later, which is why they are paired by what they are). */
static void check_native(remaster_live *r, machine_t *m, size_t guest_first)
{
    unsigned q = r->nchk;
    while (q > 0) {
        --q;
        if (r->chk[q].bank == r->bank && r->chk[q].model == r->model &&
            r->chk[q].shrink == r->pending_shrink && r->chk[q].inv_depth == r->pending_inv_depth &&
            !memcmp(r->chk[q].pos, r->position, sizeof r->position)) break;
        if (q == 0) return;
    }
    const size_t n_guest = r->frame.n - guest_first;
    /* DS:7D8A is the fill colour of the face the game drew last, which the renderer reads as the model's base shade: a stale value that depends on what was
     * drawn just before, not on the object. When it differs the shades are not comparable. */
    const int shade_comparable = r->chk[q].pose[0x7D8A - TEMPLATE_AT] == m->mem[(((uint32_t)m->cpu.seg[S_DS] << 4) + 0x7D8A) & 0xFFFFF];
    int same = n_guest == r->chk[q].n;
    for (size_t i = 0; same && i < n_guest; i++) {
        const remaster_prim *a = &r->chk[q].prim[i], *g = &r->frame.prim[guest_first + i];
        if (a->kind != g->kind || a->n != g->n || a->colour_index != g->colour_index || a->colour_word != g->colour_word || (shade_comparable && a->shade != g->shade) ||
            a->darken != g->darken || a->inv_depth_scale != g->inv_depth_scale) same = 0;
        for (int v = 0; same && v < a->n; v++)
            if (a->v[v].x != g->v[v].x || a->v[v].y != g->v[v].y || a->v[v].z != g->v[v].z) same = 0;
    }
    if (same) r->chk_ok++; else {
        r->chk_bad++;
        if (r->chk_bad <= 8) {
            fprintf(stderr, "[native-check] model %u differs: native %zu prims, game %zu; game side: shrink %d offset %.1f,%.1f,%.1f depth %g terrain %d\n", (unsigned)r->model, r->chk[q].n, n_guest,
                    r->pending_shrink, r->pending_camera_offset[0], r->pending_camera_offset[1], r->pending_camera_offset[2], r->pending_inv_depth, r->pending_terrain);
            {
                const uint8_t *now = m->mem + (((uint32_t)m->cpu.seg[S_DS] << 4) + TEMPLATE_AT);
                int shown = 0;
                for (unsigned o = 0; o < TEMPLATE_LEN && shown < 24; o += 2) {
                    const unsigned a = r->chk[q].pose[o] | r->chk[q].pose[o + 1] << 8, g = now[o] | now[o + 1] << 8;
                    if (a != g) { fprintf(stderr, "[native-check]   DS:%04X native %04X game %04X\n", (unsigned)(TEMPLATE_AT + o), a, g); shown++; }
                }
            }
            for (size_t i = 0; i < r->chk[q].n && i < n_guest && i < 3; i++) {
                const remaster_prim *a = &r->chk[q].prim[i], *g = &r->frame.prim[guest_first + i];
                fprintf(stderr, "[native-check]   prim %zu kind %d/%d n %d/%d colour %u/%u shade %u/%u darken %u/%u depth %g/%g v0 %d,%d,%d / %d,%d,%d\n", i, a->kind, g->kind, a->n, g->n,
                        a->colour_index, g->colour_index, a->shade, g->shade, a->darken, g->darken, a->inv_depth_scale, g->inv_depth_scale,
                        a->v[0].x, a->v[0].y, a->v[0].z, g->v[0].x, g->v[0].y, g->v[0].z);
            }
        }
    }
    if ((r->chk_ok + r->chk_bad) % 5000 == 0) fprintf(stderr, "[native-check] %u same as the game's own, %u differ, %u expired, %u empty unmatched\n", r->chk_ok, r->chk_bad, r->chk_expired, r->chk_empty);
    free(r->chk[q].prim);
    r->chk[q] = r->chk[--r->nchk];
}

/* Mirror 120A:02B2 against the guest's prepared translation and its own
 * detail record, before any Remastered distance adjustment. */
static int model_range(const machine_t *m, uint16_t bank, uint16_t model, const uint32_t translation[3], uint16_t size)
{
    const uint16_t z = (uint16_t)(translation[2] >> 16);
    const uint16_t depth = z & 0x8000 ? (uint16_t)(0u - z) : z;
    if ((uint16_t)((depth + 1u) * 2u) >= size) return 0;
    const uint32_t bank_at = (uint32_t)bank << 4;
    uint16_t lod;
    if (bank_at > 0x100000u - SCENE_SEGMENT ||
        !scene_mesh_lod(m->mem + bank_at, model, depth, &lod)) return -1;
    const uint16_t limit = (uint16_t)(2u * z + peek16(m, bank, lod));
    if (limit & 0x8000) return 0;
    for (unsigned axis = 0; axis < 2; axis++) {
        uint32_t value = translation[axis];
        if (value & 0x80000000u) value = 0u - value;
        if ((value >> 16) > limit) return 0;
    }
    return 1;
}

static int guest_model_range(const machine_t *m, uint16_t bank, uint16_t model)
{
    const uint16_t ds = m->cpu.seg[S_DS];
    if (m->mem[(((uint32_t)ds << 4) + 0x7D8E) & 0xFFFFF]) return -1;
    uint32_t translation[3];
    for (unsigned axis = 0; axis < 3; axis++) {
        const uint16_t at = (uint16_t)(0x7CD2 + 4 * axis);
        translation[axis] = peek16(m, ds, at) | (uint32_t)peek16(m, ds, at + 2) << 16;
    }
    return model_range(m, bank, model, translation, peek16(m, ds, 0x7D5E));
}

void remaster_live_placement_return(remaster_live *r, machine_t *m, int returned)
{
    if (!r->chk_return_pending) return;
    r->chk_return_pending = 0;
    const int paired = r->chk_ok + r->chk_bad != r->chk_before_match;
    const int missing = returned && !paired &&
        peek16(m, m->cpu.seg[S_DS], 0x49F4) <= r->chk_before_deferred &&
        r->requests != r->chk_before_requests && r->added == r->chk_before_added;
    if (returned && (paired || missing)) {
        if (r->chk_predicted_range < 0) r->chk_prediction_unknown++;
        else if (r->chk_predicted_range == paired) r->chk_range_agree++;
        else if (paired) r->chk_false_reject++;
        else r->chk_false_accept++;
    }
    if (!returned) r->chk_no_return++;
    else if (!paired) {
        const unsigned deferred = peek16(m, m->cpu.seg[S_DS], 0x49F4);
        if (deferred > r->chk_before_deferred) r->chk_deferred++;
        else if (r->requests == r->chk_before_requests) r->chk_no_request++;
        else if (r->added == r->chk_before_added) {
            const int range = guest_model_range(m, r->bank, r->model);
            r->chk_no_faces++;
            if (range < 0) r->chk_range_unknown++;
            else if (range == 0) r->chk_range_rejected++;
            else r->chk_range_accepted++;
        }
        else r->chk_no_pair++;
    }
    if (++r->chk_returns % 50000 == 0) {
        fprintf(stderr, "[range-prediction] %u agree, %u false reject, %u false accept, %u unknown\n",
                r->chk_range_agree, r->chk_false_reject, r->chk_false_accept, r->chk_prediction_unknown);
        fprintf(stderr, "[placement-return] %u checked: %u no request, %u request without capture (range %u rejected, %u accepted, %u unknown), %u captured without pair, %u deferred, %u failed return\n",
                r->chk_returns, r->chk_no_request, r->chk_no_faces, r->chk_range_rejected, r->chk_range_accepted, r->chk_range_unknown, r->chk_no_pair, r->chk_deferred, r->chk_no_return);
    }
}

static double g_fe_sum[4][2], g_fe_mx[4], g_fe_vsum[4][2], g_fe_vmx[4];
static unsigned long long g_fe_cnt[4], g_fe_vcnt[4];
static void far_exact_atexit(void)
{
    for (int l = 0; l < 4; l++) if (g_fe_cnt[l]) {
        fprintf(stderr, "[far-exact-final] ring %d: %llu objects, mean |off| %.5f %.5f px, max %.5f",
                l + 1, g_fe_cnt[l], g_fe_sum[l][0] / g_fe_cnt[l], g_fe_sum[l][1] / g_fe_cnt[l], g_fe_mx[l]);
        if (g_fe_vcnt[l]) fprintf(stderr, " | %llu verts, mean %.5f %.5f px, max %.5f",
                g_fe_vcnt[l], g_fe_vsum[l][0] / g_fe_vcnt[l], g_fe_vsum[l][1] / g_fe_vcnt[l], g_fe_vmx[l]);
        fprintf(stderr, "\n");
    }
}

int remaster_live_native(remaster_live *r, machine_t *m, const void *spec)
{
    const rerun_native *n = (const rerun_native *)spec;
    const uint16_t ds = m->cpu.seg[S_DS];
    static int timing = -1; static double t_patch, t_add, t_fin;
    static unsigned t_n, no_template, unsupported, stale;
    if (timing < 0) timing = getenv("F117_NATIVE_TIMING") != NULL;
    const double tm0 = timing ? now_ms() : 0.0;
    unsigned t = 0;
    while (t < r->ntmpl && !(r->tmpl[t].bank == n->bank && r->tmpl[t].model == n->model)) t++;
    if (t < r->ntmpl && r->tmpl[t].parts < 0) { if (timing) unsupported++; return 0; }
    uint32_t translation[3] = { 0, 0, 0 };
    for (int k = 0; k < 3; k++)
        for (int row = 0; row < 3; row++)
            translation[k] += (uint32_t)((int32_t)n->pos[row] *
                (int16_t)peek16(m, ds, (uint16_t)(TEMPLATE_AT + 2 * (3 * row + k))));
    const uint8_t *tb; int tparts; const int16_t (*toff)[3] = NULL;
    if (t < r->ntmpl) { tb = r->tmpl[t].bytes; tparts = r->tmpl[t].parts; }
    else {
        const int mi = multi_find(r, m, n->bank, n->model, translation);
        if (mi < 0) { if (timing) no_template++; r->native_missed++; { static int shown; if (shown++ < 6) rerun_note("[native] no template for bank %04X model %u (%u templates)\n", (unsigned)n->bank, (unsigned)n->model, r->ntmpl); } return 0; }
        if (!multi_fresh(r, mi, m->mem + ((uint32_t)ds << 4))) { if (timing) stale++; r->native_missed++; return 0; }
        tb = r->mtmpl[mi].bytes; tparts = r->mtmpl[mi].parts; toff = r->mtmpl[mi].off;
    }
    uint8_t *dsp = m->mem + (((uint32_t)ds << 4) + TEMPLATE_AT);
    /* the template belongs to this frame's camera and light: the matrix and the light words must still be what they were */
    const int matrix_same = !memcmp(dsp, tb, 18);
    const int light_same = !memcmp(dsp + (0x7C9C - TEMPLATE_AT), tb + (0x7C9C - TEMPLATE_AT), 6);
    static int refresh_matrix = -1;
    if (refresh_matrix < 0) refresh_matrix = env_default_on("F117_NATIVE_REFRESH_PART");
    const int refresh = refresh_matrix && !matrix_same && tparts == 1;
    if ((!matrix_same && !refresh) || !light_same) {
        if (timing) stale++;
        r->native_missed++;
        static int shown2;
        if (shown2++ < 6) rerun_note("[native] template stale for bank %04X model %u: matrix %s, light %s\n", (unsigned)n->bank, (unsigned)n->model, matrix_same ? "same" : "differs", light_same ? "same" : "differs");
        return 0;
    }
    static int check = -1, range_cull = -1;
    if (check < 0) check = getenv("F117_NATIVE_CHECK") != NULL;
    if (range_cull < 0) range_cull = env_default_on("F117_NATIVE_RANGE_CULL");
    const uint8_t *pose = tb;
    if (!check && range_cull && !pose[0x7D8E - TEMPLATE_AT]) {
        const uint16_t size = pose[0x7D5E - TEMPLATE_AT] | (uint16_t)pose[0x7D5F - TEMPLATE_AT] << 8;
        if (model_range(m, n->bank, n->model, translation, size) == 0) return 1;
    }
    uint8_t saved[TEMPLATE_LEN], keep48c4 = m->mem[(((uint32_t)ds << 4) + 0x48C4) & 0xFFFFF];
    memcpy(saved, dsp, TEMPLATE_LEN);
    memcpy(dsp, tb, TEMPLATE_LEN);
    double exact_m[3][3], int_m[3][3];
    int have_exact_m = 0;
    if (refresh) {
        memcpy(dsp, saved, 18);
        /* 120A:0392 calls 1452:0288 with orientation, camera, and output.
         * 7B5E holds the transpose of the unchanged base orientation. */
        for (int row = 0; row < 3; row++)
            for (int col = 0; col < 3; col++) {
                uint32_t sum = 0;
                for (int k = 0; k < 3; k++) {
                    const int16_t orientation = (int16_t)peek16(m, ds, (uint16_t)(0x7B5E + 6 * k + 2 * row));
                    const int16_t camera = (int16_t)peek16(m, ds, (uint16_t)(TEMPLATE_AT + 6 * k + 2 * col));
                    sum += (uint32_t)((int32_t)orientation * camera);
                }
                const uint16_t q = (uint16_t)(sum >> 15);
                poke16(m, ds, (uint16_t)(0x7B4C + 6 * row + 2 * col), q);
                exact_m[row][col] = (double)(int32_t)sum / 32768.0;
                int_m[row][col] = (double)(int16_t)q;
            }
        have_exact_m = 1;
    }
    for (int i = 0; i < 3; i++) poke16(m, ds, (uint16_t)(0x7CCC + 2 * i), (uint16_t)n->pos[i]);
    {   /* the eye: the position negated (120A:0317); with a base part also through the part's matrix at 7B5E (1452:021B, in place:
         * each element the high words of its three products summed and doubled, 16 bits) */
        uint16_t eye[3];
        for (int i = 0; i < 3; i++) eye[i] = (uint16_t)(0 - (uint16_t)n->pos[i]);
        if (tparts >= 1) {
            uint16_t out[3];
            for (int k = 0; k < 3; k++) {
                uint16_t sum = 0;
                for (int row = 0; row < 3; row++)
                    sum = (uint16_t)(sum + (uint16_t)(((int32_t)(int16_t)eye[row] * (int16_t)peek16(m, ds, (uint16_t)(0x7B5E + 6 * row + 2 * k))) >> 16));
                out[k] = (uint16_t)(sum << 1);
            }
            for (int i = 0; i < 3; i++) eye[i] = out[i];
        }
        for (int i = 0; i < 3; i++) poke16(m, ds, (uint16_t)(0x7C6C + 2 * i), eye[i]);
    }
    for (int k = 0; k < 3; k++) {                                                              /* the position through the camera matrix, 32 bits (1452:0330) */
        const uint32_t acc = translation[k];
        poke16(m, ds, (uint16_t)(0x7CD2 + 4 * k), (uint16_t)acc);
        poke16(m, ds, (uint16_t)(0x7CD4 + 4 * k), (uint16_t)(acc >> 16));
        if (tparts >= 1) {                                                                     /* a base part's translation is the copy at 7CDE */
            poke16(m, ds, (uint16_t)(0x7CDE + 4 * k), (uint16_t)acc);
            poke16(m, ds, (uint16_t)(0x7CE0 + 4 * k), (uint16_t)(acc >> 16));
        }
    }
    if (toff) multi_patch(m->mem + ((uint32_t)ds << 4), tb, tparts, toff);
    m->mem[(((uint32_t)ds << 4) + 0x48C4) & 0xFFFFF] = toff && !far_fade_all() ? n->darken_game : n->darken;
    remaster_frame *target = check ? &r->chk_frame : &r->frame;
    if (check) {
        target->n = 0;
        memcpy(r->chk_pose_now, dsp, TEMPLATE_LEN);
        r->chk_predicted_range = guest_model_range(m, n->bank, n->model);
    }
    const size_t first = target->n;
    unsigned dropped[3];
    memcpy(dropped, remaster_scene_dropped, sizeof dropped);
    const double tm1 = timing ? now_ms() : 0.0;
    remaster_scene_lod_shift((unsigned)n->shrink);                         /* the level of detail by the real distance, not the coarser unit's */
    const int added = remaster_scene_add(r->scene, m->mem, 0x100000, ds, n->bank, n->model, n->pos, n->eye_height, target);
    if (added < 0 || memcmp(dropped, remaster_scene_dropped, sizeof dropped)) r->frame_complete = 0;
    const double tm2 = timing ? now_ms() : 0.0;
    {   /* F117_FAR_DOTS_OFF (diagnostic): no point primitives from objects drawn at a coarser level than their own ring */
        static int dots_off = -1;
        if (dots_off < 0) { const char *e = getenv("F117_FAR_DOTS_OFF"); dots_off = e ? atoi(e) : 0; }   /* a mask of kinds to drop: 1 polygons, 2 lines, 4 dots */
        if (dots_off && n->shrink > 0 && added >= 0) {
            size_t w = first;
            for (size_t i = first; i < target->n; i++)
                if (!(dots_off & (1 << target->prim[i].kind))) target->prim[w++] = target->prim[i];
            target->n = w;
        }
        /* Terrain dots: a dark point (a light drawn as a line from a point to itself, or a dot) of an object placed at a coarser level than its own ring
         * is a speck on the ground, thousands of them at Maximum. Their reach is the Terrain dots setting's (default: Near); lit points (lights)
         * keep the Draw distance setting's reach. F117_FAR_DARK_DOTS=1 draws them at the full reach. */
        if (g_dot_levels < 0) { const char *e = getenv("F117_FAR_DARK_DOTS"); g_dot_levels = e ? (e[0] == '1' ? 3 : 0) : 1; }
        if (n->shrink / 2 > g_dot_levels && added >= 0) {
            size_t w = first;
            for (size_t i = first; i < target->n; i++) {
                const remaster_prim *q = &target->prim[i];
                uint32_t c;
                int dark = 0;
                if (q->kind == SCENE_DOTS || (q->kind == SCENE_LINES && q->n == 2 && !memcmp(&q->v[0], &q->v[1], sizeof q->v[0])))
                    dark = word_colour(m, q->colour_word, q->darken, &c) && (c >> 16 & 255) < 80 && (c >> 8 & 255) < 80 && (c & 255) < 80;
                if (!dark) target->prim[w++] = target->prim[i];
            }
            target->n = w;
        }
    }
    if (added >= 0 && target->n > first) {
        ring_correction local = {0};
        ring_correction *cached = n->level >= 1 && n->level <= 4 ? &r->native_correction[n->level - 1] : &local;
        if (!cached->valid || memcmp(cached->eye, n->eye, sizeof cached->eye) || memcmp(cached->eye_frac, n->eye_frac, sizeof cached->eye_frac) ||
            memcmp(cached->matrix, dsp, sizeof cached->matrix)) {
            double offset[3];
            remaster_ring_camera_offset_frac(n->eye, n->eye_frac, (unsigned)n->level, offset);
            model_camera_correction(m, offset, cached->value);
            memcpy(cached->eye, n->eye, sizeof cached->eye);
            memcpy(cached->eye_frac, n->eye_frac, sizeof cached->eye_frac);
            memcpy(cached->matrix, dsp, sizeof cached->matrix);
            cached->valid = 1;
        }
        finish_model(r->scene, target, first, n->shrink, ldexp(1.0, 2 * (4 - n->level)), cached->value, 1);
        {   /* F117_FAR_EXACT_LOG=1|2 (diagnostic, R62): the object's origin as placed (integer position in level units through 7B28, plus the ring correction)
             * against the exact one (world - eye in level units, double, through the same matrix), in screen pixels; 1: running statistics per level, 2: every object */
            static int xl = -1; if (xl < 0) { const char *e = getenv("F117_FAR_EXACT_LOG"); xl = e ? atoi(e) : 0; }
            if (xl && n->level >= 1 && n->level <= 4) {
                const double sc = (double)(1u << (2 * (n->level - 1)));
                const double ez = (double)(n->eye[2] < 2 ? 2 : n->eye[2]);
                const int ring = n->level - n->shrink / 2;                           /* far_inst x, y, z are in the object's own ring's units */
                const double ws = (double)(1u << (2 * (ring >= 1 ? ring - 1 : 0)));
                const double e[3] = { ((double)n->world[0] * ws - (double)n->eye[0]) / sc, ((double)n->world[2] * ws - ez) / sc, -((double)n->world[1] * ws - (double)n->eye[1]) / sc };
                double ex[3], nat[3];
                for (int k = 0; k < 3; k++) {
                    ex[k] = 0.0;
                    for (int row = 0; row < 3; row++) ex[k] += e[row] * (int16_t)peek16(m, ds, (uint16_t)(TEMPLATE_AT + 2 * (3 * row + k)));
                    nat[k] = (double)(int32_t)translation[k] + (double)cached->value[k];
                }
                /* Compare the two projected points, including any error in depth.
                 * Dividing only the lateral difference by the reference depth misses
                 * an object's screen displacement when its depth alone differs. */
                if (ex[2] > 1.0 && nat[2] > 1.0) {
                    const double dz = ex[2];
                    const double px = 256.0 * (nat[0] / nat[2] - ex[0] / ex[2]);
                    const double py = 256.0 * (nat[1] / nat[2] - ex[1] / ex[2]);
                    if (xl == 3 && ring >= 1 && ring <= 4)
                        fprintf(stderr, "[far-anchor] %llu model %u world %.0f %.0f %.0f eye %u %u %.0f screen %.6f %.6f\n",
                                (unsigned long long)m->cpu.icount, (unsigned)n->model,
                                (double)n->world[0] * ws, (double)n->world[1] * ws, (double)n->world[2] * ws,
                                n->eye[0], n->eye[1], ez,
                                r->origin[0] + 256.0 * ex[0] / ex[2], r->origin[1] + 256.0 * ex[1] / ex[2]);
                    static unsigned long long total;
                    static int registered;
                    if (!registered) { registered = 1; atexit(far_exact_atexit); }
                    const int L = ring >= 1 && ring <= 4 ? ring - 1 : 0;   /* statistics by the object's own ring */
                    g_fe_sum[L][0] += fabs(px); g_fe_sum[L][1] += fabs(py); g_fe_cnt[L]++;
                    if (fabs(px) > g_fe_mx[L]) g_fe_mx[L] = fabs(px); if (fabs(py) > g_fe_mx[L]) g_fe_mx[L] = fabs(py);
                    if (xl == 4 && have_exact_m) {
                        /* R62 vertex check: recover each vertex's local offset through int_m^-1
                         * and measure screen error from the >> 15 matrix refresh plus origin error. */
                        double inv[3][3];
                        for (int r0 = 0; r0 < 3; r0++)
                            for (int c0 = 0; c0 < 3; c0++) {
                                const int a1 = (c0 + 1) % 3, b1 = (c0 + 2) % 3;
                                const int c1 = (r0 + 1) % 3, d1 = (r0 + 2) % 3;
                                inv[r0][c0] = int_m[a1][c1] * int_m[b1][d1] - int_m[a1][d1] * int_m[b1][c1];
                            }
                        const double det = int_m[0][0] * inv[0][0] + int_m[0][1] * inv[1][0] + int_m[0][2] * inv[2][0];
                        if (fabs(det) > 1e6) {
                            for (size_t pi = first; pi < target->n; pi++) {
                                const remaster_prim *pr = &target->prim[pi];
                                for (int vi = 0; vi < pr->n; vi++) {
                                    if (pr->v[vi].z <= 1) continue;
                                    const double dv[3] = { (double)pr->v[vi].x - nat[0], (double)pr->v[vi].y - nat[1], (double)pr->v[vi].z - nat[2] };
                                    double loc[3], ve[3];
                                    for (int k = 0; k < 3; k++) loc[k] = (inv[0][k] * dv[0] + inv[1][k] * dv[1] + inv[2][k] * dv[2]) / det;
                                    for (int k = 0; k < 3; k++) ve[k] = ex[k] + exact_m[0][k] * loc[0] + exact_m[1][k] * loc[1] + exact_m[2][k] * loc[2];
                                    if (ve[2] <= 1.0) continue;
                                    const double vpx = fabs(256.0 * ((double)pr->v[vi].x / (double)pr->v[vi].z - ve[0] / ve[2]));
                                    const double vpy = fabs(256.0 * ((double)pr->v[vi].y / (double)pr->v[vi].z - ve[1] / ve[2]));
                                    g_fe_vsum[L][0] += vpx; g_fe_vsum[L][1] += vpy; g_fe_vcnt[L]++;
                                    if (vpx > g_fe_vmx[L]) g_fe_vmx[L] = vpx; if (vpy > g_fe_vmx[L]) g_fe_vmx[L] = vpy;
                                }
                            }
                        }
                    }
                    if (xl == 2) fprintf(stderr, "[far-exact] %llu model %u level %d shrink %d off %.4f %.4f depth %.0f\n", (unsigned long long)m->cpu.icount, (unsigned)n->model, n->level, n->shrink, px, py, dz);
                    if (++total % 20000 == 0)
                        for (int l = 0; l < 4; l++) if (g_fe_cnt[l]) {
                            fprintf(stderr, "[far-exact] ring %d: %llu objects, mean |off| %.4f %.4f px, max %.4f", l + 1, g_fe_cnt[l], g_fe_sum[l][0] / g_fe_cnt[l], g_fe_sum[l][1] / g_fe_cnt[l], g_fe_mx[l]);
                            if (g_fe_vcnt[l]) fprintf(stderr, " | %llu verts, mean %.5f %.5f px, max %.5f", g_fe_vcnt[l], g_fe_vsum[l][0] / g_fe_vcnt[l], g_fe_vsum[l][1] / g_fe_vcnt[l], g_fe_vmx[l]);
                            fprintf(stderr, "\n");
                        }
                } else if (xl == 2) {
                    fprintf(stderr, "[far-exact] %llu model %u unprojectable depth %.0f %.0f\n", (unsigned long long)m->cpu.icount, (unsigned)n->model, nat[2], ex[2]);
                }
            }
        }
    }
    memcpy(dsp, saved, TEMPLATE_LEN);
    if (timing) {
        const double tm3 = now_ms();
        t_patch += tm1 - tm0; t_add += tm2 - tm1; t_fin += tm3 - tm2;
        if (++t_n % 20000 == 0) fprintf(stderr, "[native-timing] per object: patch %.2f us, scene add %.2f us, finish %.2f us (%u objects), fallback: %u no template, %u unsupported, %u stale\n", t_patch * 1000.0 / t_n, t_add * 1000.0 / t_n, t_fin * 1000.0 / t_n, t_n, no_template, unsupported, stale);
    }
    m->mem[(((uint32_t)ds << 4) + 0x48C4) & 0xFFFFF] = keep48c4;
    static unsigned long long nw_from; static int nw_init, nw_on;
    if (!nw_init) { nw_init = 1; const char *e = getenv("F117_FAR_WHY"); nw_on = e != NULL; const char *f = getenv("F117_FAR_WHY_FROM"); nw_from = f ? strtoull(f, NULL, 0) : 0; }
    if (added < 0 && nw_on && m->cpu.icount >= nw_from && rerun_why_model(n->model)) {
        static unsigned shown; if (shown++ < 20) fprintf(stderr, "[why] native placement of model %u refused by the scene reader (added %d)\n", (unsigned)n->model, added);
    }
    if (added < 0) { r->refused++; return 0; }
    r->added++; r->native_drawn++;
    r->src_native_prims += target->n - first; r->src_native_objs++;
    {   /* F117_FAR_WHY (diagnostic): what the native path made of the models the walk comparison misses */
        static int wl = -1; static unsigned left = 120;
        if (wl < 0) wl = getenv("F117_FAR_WHY") != NULL;
        if (wl && left && m->cpu.icount >= nw_from && rerun_why_model(n->model)) {
            left--;
            fprintf(stderr, "[why] clock %llu native placement of model %u bank %u level %d: %zu primitives added (frame now %zu), first labelled model %u kind %d\n", (unsigned long long)m->cpu.icount, (unsigned)n->model, (unsigned)n->bank, n->level, target->n - first, target->n, target->n > first ? (unsigned)target->prim[first].model : 0u, target->n > first ? target->prim[first].kind : -1);
        }
    }
    static int want_sizes = -1;
    if (want_sizes < 0) want_sizes = getenv("F117_NATIVE_SIZES") != NULL;
    if (want_sizes && target->n > first) {   /* diagnostic: the projected radius, in the original's pixels (256 x / z), of the natively drawn objects */
        static unsigned bucket[8], total;
        int32_t origin[3];
        remaster_scene_origin(r->scene, origin);
        double extent = 0.0;
        for (size_t i = first; i < target->n; i++)
            for (int v = 0; v < target->prim[i].n; v++)
                for (int a = 0; a < 3; a++) {
                    const int32_t c = a == 0 ? target->prim[i].v[v].x : a == 1 ? target->prim[i].v[v].y : target->prim[i].v[v].z;
                    const double d = fabs((double)c - (double)origin[a]);
                    if (d > extent) extent = d;
                }
        const double depth = fabs((double)origin[2]);
        const double radius = depth > 0 ? 256.0 * extent / depth : 1e9;
        static const double edge[7] = { 0.1, 0.25, 0.5, 1, 2, 4, 8 };
        int b = 0; while (b < 7 && radius >= edge[b]) b++;
        bucket[b]++;
        if (++total % 20000 == 0)
            fprintf(stderr, "[sizes] radius in original pixels: <0.1 %u, <0.25 %u, <0.5 %u, <1 %u, <2 %u, <4 %u, <8 %u, more %u (of %u)\n", bucket[0], bucket[1], bucket[2], bucket[3], bucket[4], bucket[5], bucket[6], bucket[7], total);
    }
    if (check) {                                                    /* keep the native primitives for the comparison, and let the game place it too */
        r->chk_return_pending = 1;
        r->chk_before_match = r->chk_ok + r->chk_bad;
        r->chk_before_requests = r->requests;
        r->chk_before_added = r->added;
        r->chk_before_deferred = peek16(m, ds, 0x49F4);
        if (r->nchk == r->chk_cap) {
            const unsigned cap = r->chk_cap ? r->chk_cap * 2 : 256;
            void *next = realloc(r->chk, (size_t)cap * sizeof *r->chk);
            if (!next) { r->chk_alloc_failed++; return 0; }
            r->chk = next;
            r->chk_cap = cap;
        }
        const unsigned q = r->nchk++;
        r->chk[q].bank = n->bank; r->chk[q].model = n->model; memcpy(r->chk[q].pos, n->pos, sizeof n->pos);
        r->chk[q].n = target->n;
        r->chk[q].shrink = n->shrink;
        r->chk[q].inv_depth = ldexp(1.0, 2 * (4 - n->level));
        memcpy(r->chk[q].pose, r->chk_pose_now, TEMPLATE_LEN);
        r->chk[q].prim = (remaster_prim *)malloc((target->n ? target->n : 1) * sizeof *target->prim);
        if (r->chk[q].prim) memcpy(r->chk[q].prim, target->prim, target->n * sizeof *target->prim); else { r->nchk--; r->chk_alloc_failed++; }
        return 0;
    }
    return 1;
}

/* F117_CLIP_AUDIT=N (diagnostic, owner 17 Dec: "audit for anything else clipping into other things"): every Nth completed frame, each pair of objects
 * whose polygons cut into each other: an edge of one object's polygon passes through the inside of another object's polygon, its ends clear of that
 * polygon's plane. Ground objects (every polygon level: runways, aprons) are left out, since what stands on them touches them by design. Each pair of
 * models is printed the first few times with the clock, the hits and a point (camera space, the game's units), then counted; F117_CLIP_AUDIT_FROM=CLOCK. */
typedef struct { double p[REMASTER_PRIM_VERTICES][3]; int n; double lo[3], hi[3]; } clip_poly;
static int clip_seg_tri(const double *a, const double *b, const double *p0, const double *p1, const double *p2, double *hit)
{
    const double e1[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] }, e2[3] = { p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2] };
    const double d[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
    const double h[3] = { d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2], d[0] * e2[1] - d[1] * e2[0] };
    const double det = e1[0] * h[0] + e1[1] * h[1] + e1[2] * h[2];
    const double n[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
    const double nl = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]), dl = sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (nl <= 0.0 || dl <= 0.0 || fabs(det) < 1e-3 * nl * dl) return 0;      /* parallel to the face, or nearly: a resting contact, not a cut */
    const double s[3] = { a[0] - p0[0], a[1] - p0[1], a[2] - p0[2] };
    const double u = (s[0] * h[0] + s[1] * h[1] + s[2] * h[2]) / det;
    if (u <= 0.02 || u >= 0.98) return 0;
    const double q[3] = { s[1] * e1[2] - s[2] * e1[1], s[2] * e1[0] - s[0] * e1[2], s[0] * e1[1] - s[1] * e1[0] };
    const double v = (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]) / det;
    if (v <= 0.02 || u + v >= 0.98) return 0;
    const double t = (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]) / det;
    if (t <= 0.02 || t >= 0.98) return 0;                                     /* an end on (or next to) the face: touching, not cutting */
    for (int k = 0; k < 3; k++) hit[k] = a[k] + t * d[k];
    return 1;
}
static int clip_poly_cut(const clip_poly *A, const clip_poly *B, double *hit)
{
    for (int i = 0; i < A->n; i++) {
        const double *a = A->p[i], *b = A->p[(i + 1) % A->n];
        for (int j = 1; j + 1 < B->n; j++)
            if (clip_seg_tri(a, b, B->p[0], B->p[j], B->p[j + 1], hit)) return 1;
    }
    return 0;
}
static void clip_audit(const remaster_frame *f, unsigned long long clock)
{
    static int every = -2; static unsigned long long from; static unsigned frames;
    if (every == -2) { const char *e = getenv("F117_CLIP_AUDIT"); every = e ? atoi(e) : -1; const char *c = getenv("F117_CLIP_AUDIT_FROM"); from = c ? strtoull(c, NULL, 0) : 0; }
    if (every < 1 || clock < from || frames++ % (unsigned)every) return;
    enum { MAXP = 8192, MAXO = 512 };
    static F117_TLS clip_poly *poly; static F117_TLS uint32_t *pobj; static F117_TLS uint16_t *pmodel;
    if (!poly) { poly = malloc(MAXP * sizeof *poly); pobj = malloc(MAXP * sizeof *pobj); pmodel = malloc(MAXP * sizeof *pmodel); if (!poly || !pobj || !pmodel) return; }
    struct { uint32_t id; uint16_t model; int first, count; double lo[3], hi[3]; } obj[MAXO];
    int np = 0, no = 0;
    for (size_t i = 0; i < f->n && np < MAXP; i++) {
        const remaster_prim *p = &f->prim[i];
        if (p->kind != SCENE_POLYGON || p->n < 3 || p->flat || (p->owner >> 12) >= 0xFFFFFu) continue;
        clip_poly *c = &poly[np];
        const double s = p->inv_depth_scale > 0.0 ? 1.0 / p->inv_depth_scale : 1.0;
        c->n = p->n;
        for (int k = 0; k < 3; k++) { c->lo[k] = 1e300; c->hi[k] = -1e300; }
        for (int v = 0; v < p->n; v++) {
            const double xyz[3] = { p->v[v].x * s, p->v[v].y * s, p->v[v].z * s };
            for (int k = 0; k < 3; k++) { c->p[v][k] = xyz[k]; if (xyz[k] < c->lo[k]) c->lo[k] = xyz[k]; if (xyz[k] > c->hi[k]) c->hi[k] = xyz[k]; }
        }
        pobj[np] = p->owner >> 12; pmodel[np] = p->model;
        np++;
    }
    /* polygons of one object are consecutive in the frame */
    for (int i = 0; i < np && no < MAXO; i++) {
        if (no == 0 || obj[no - 1].id != pobj[i]) { obj[no].id = pobj[i]; obj[no].model = pmodel[i]; obj[no].first = i; obj[no].count = 0; for (int k = 0; k < 3; k++) { obj[no].lo[k] = 1e300; obj[no].hi[k] = -1e300; } no++; }
        obj[no - 1].count++;
        for (int k = 0; k < 3; k++) { if (poly[i].lo[k] < obj[no - 1].lo[k]) obj[no - 1].lo[k] = poly[i].lo[k]; if (poly[i].hi[k] > obj[no - 1].hi[k]) obj[no - 1].hi[k] = poly[i].hi[k]; }
    }
    static unsigned shown[1024][4]; static unsigned long long counted;
    for (int a = 0; a < no; a++)
        for (int b = a + 1; b < no; b++) {
            int apart = 0;
            for (int k = 0; k < 3; k++) if (obj[a].hi[k] <= obj[b].lo[k] || obj[b].hi[k] <= obj[a].lo[k]) apart = 1;
            if (apart || obj[a].id == obj[b].id) continue;
            int hits = 0; double hit[3] = { 0, 0, 0 }, h[3];
            for (int i = obj[a].first; i < obj[a].first + obj[a].count; i++)
                for (int j = obj[b].first; j < obj[b].first + obj[b].count; j++) {
                    int apart2 = 0;
                    for (int k = 0; k < 3; k++) if (poly[i].hi[k] < poly[j].lo[k] || poly[j].hi[k] < poly[i].lo[k]) apart2 = 1;
                    if (apart2) continue;
                    if (clip_poly_cut(&poly[i], &poly[j], h) || clip_poly_cut(&poly[j], &poly[i], h)) { if (!hits) memcpy(hit, h, sizeof hit); hits++; }
                }
            if (!hits) continue;
            counted++;
            const unsigned ma = obj[a].model & 1023, mb = obj[b].model & 1023, lo = ma < mb ? ma : mb, hi = ma < mb ? mb : ma;
            unsigned *sh = shown[(lo * 31 + hi) & 1023];
            if (sh[0] != (lo << 16 | hi) + 1) { sh[0] = (lo << 16 | hi) + 1; sh[1] = 0; }
            if (sh[1]++ < 4)
                fprintf(stderr, "[clip] clock %llu models %u (%04X) and %u (%04X): %d polygon pairs cut, at %.0f %.0f %.0f, distance %.0f\n", clock, ma, obj[a].model, mb, obj[b].model, hits,
                        hit[0], hit[1], hit[2], sqrt(hit[0] * hit[0] + hit[1] * hit[1] + hit[2] * hit[2]));
        }
    if (frames % 2000 == 1) fprintf(stderr, "[clip] %u frames audited, %llu cutting pairs\n", (frames + (unsigned)every - 1) / (unsigned)every, counted);
}

/* F117_NATIVE_SKIP_OWN_FACES (on): a hill's own face drawing is left out of a copy, for its geometry is in the frame. */
static int skip_own_faces(void)
{
    static int on = -1;
    if (on < 0) on = env_default_on("F117_NATIVE_SKIP_OWN_FACES");
    return on;
}

/* A model whose pose is prepared is read into the frame, and the game's own drawing of it is left out where nothing needs it. */
static void model_faces(remaster_live *r, machine_t *m)
{
    if (r->pending && m->mem[(((uint32_t)m->cpu.seg[S_DS] << 4) + 0x7D8E) & 0xFFFFF]) {
        r->pending = 0;                                 /* orthographic ([7D8E] not zero): a map tile, not part of the 3D view */
        r->ortho_skipped++;
    } else if (r->pending && r->camera_mfd && r->replay_copy) {
        r->pending = 0;                                 /* the right display's picture is the game's own drawing: nothing reads its scene */
    } else if (r->pending) {
        r->pending = 0;
        {   /* F117_UNIT_LOG=FROM (diagnostic; count its LOST lines): a model of the 3D view drawn without its placement would get the wrong distance (R131) */
            static int on = -1; static unsigned long long from;
            if (on < 0) { const char *e = getenv("F117_UNIT_LOG"); on = e != NULL; from = e ? strtoull(e, NULL, 0) : 0; }
            if (on && m->cpu.icount >= from)
                fprintf(stderr, "[unit] %s copy %d bank %04X model %u at %d %d %d scale %g clock %llu view %02X\n", r->pending_found ? "placed" : "LOST", r->replay_copy, (unsigned)r->bank, (unsigned)r->model,
                        r->position[0], r->position[1], r->position[2], r->pending_inv_depth, (unsigned long long)m->cpu.icount, (unsigned)m->mem[(((uint32_t)m->cpu.seg[S_DS] << 4) + 0xC0A6) & 0xFFFFF]);
        }
        const size_t first = r->frame.n;
        unsigned dropped[3];
        memcpy(dropped, remaster_scene_dropped, sizeof dropped);
        remaster_scene_lod_shift(r->pending_shrink > 0 ? (unsigned)r->pending_shrink : 0);
        /* R47's fade for every far object (owner, 10 Dec; F117_FAR_FADE_ALL=0 turns it off): a far pick the game places itself (the first of its model in a copy, and every
         * object of several parts before R101's templates) is read with the pick's darkening byte by its true depth, as the native placements are, not the
         * one the game's own E2B6 set by the drawn level's depth; DS:48C4 is put back at once, so the copy's own state is unchanged */
        const int fade_all = far_fade_all();
        const int far_darken = fade_all && r->pending_terrain ? rerun_far_darken() : -1;
        uint8_t *d48 = &m->mem[(((uint32_t)m->cpu.seg[S_DS] << 4) + 0x48C4) & 0xFFFFF];
        const uint8_t keep48 = *d48;
        if (far_darken >= 0) *d48 = (uint8_t)far_darken;
        const int n = remaster_scene_add(r->scene, m->mem, 0x100000, m->cpu.seg[S_DS], r->bank, r->model, r->position,
                                         (int16_t)peek16(m, m->cpu.seg[S_DS], 0x49B0), &r->frame);
        *d48 = keep48;
        {   static int plog = -1; if (plog < 0) plog = getenv("F117_PROJ_SWAP_LOG") != NULL;   /* R102 item 2 (diagnostic): faces each projectile model gave, 0 = the game drew nothing */
            if (plog && r->pending_projectile) fprintf(stderr, "[proj-faces] clock %llu slot %u faces %zu\n", (unsigned long long)m->cpu.icount, r->pending_projectile - 1u, r->frame.n - first); }
        if (n < 0 || memcmp(dropped, remaster_scene_dropped, sizeof dropped)) r->frame_complete = 0;
        if (r->frame.n > first) {
            int32_t correction[3];
            model_camera_correction(m, r->pending_camera_offset, correction);
            finish_model(r->scene, &r->frame, first, n >= 0 ? r->pending_shrink : 0, r->pending_inv_depth, correction, r->pending_terrain);
            if (!r->pending_terrain) thin_cords(m, r->bank, &r->frame, first);
            if (!r->pending_terrain) { g_pixels = model_pixels(&r->frame, first, r->h); cut_covered_lines(&r->frame, first); g_pixels = 256.0; }
            if (r->pending_air_id > 0) air_model_or_dot(r, m, first, r->pending_air, r->pending_air_id, r->pending_air_unit);
            if (!r->pending_terrain) { g_pixels = model_pixels(&r->frame, first, r->h); keep_thin_faces(&r->frame, first); g_pixels = 256.0; }
            if (r->pending_projectile) {
                const unsigned slot = r->pending_projectile - 1;
                r->frame_projectiles.key[slot] = rerun_projectile_read(m->mem, m->cpu.seg[S_DS], slot);
                for (size_t i = first; i < r->frame.n; i++) {
                    remaster_prim *p = &r->frame.prim[i];
                    p->projectile = (uint8_t)r->pending_projectile;
                    for (int v = 0; v < p->n; v++)
                        if (p->v[v].z <= 0x10000) r->frame_projectiles.clipped |= 1u << slot;
                }
            }
        }
        if (n >= 0 && r->pending_terrain) capture_template(r, m);
        if (n >= 0 && r->nchk) check_native(r, m, first);
        if (n >= 0 && !r->camera_mfd &&
            (rerun_extra_active() || (skip_own_faces() && r->replay_copy && r->pending_terrain))) {
            /* The copy's terrain geometry is in the frame now, and the
             * renderer draws it from that, so the game's own face drawing is skipped (model_faces ends in a plain near RET). */
            r->skipped++; m->cpu.ip = cpu_pop16(&m->cpu);
        }
        if (r->pending_hidden) r->frame.n = first;           /* D227 (its template above may serve farther ones) */
        if (n < 0) r->refused++; else r->added++;
        if (n >= 0 && validate_on()) validate_model(r, m);
        {   static int want = -2;
            if (want == -2) { const char *e = getenv("F117_MODEL_LOG"); want = e ? atoi(e) : -1; }
            if (want >= 0 && r->model == (unsigned)want) fprintf(stderr, "[faces] model %u added %d\n", (unsigned)r->model, n);
            if (want >= 0 && r->model == (unsigned)want && r->frame.n > first) {      /* the first polygon's camera z against the scale it carries (the depth the compositor compares is inv_depth_scale / z) */
                const remaster_prim *q = &r->frame.prim[first];
                fprintf(stderr, "[faces-z] model %u prims %zu first z %d,%d,%d inv_depth %.6f shrink %d pos %d %d %d inv %.6f\n", (unsigned)r->model, r->frame.n - first, q->v[0].z, q->n > 1 ? q->v[1].z : 0, q->n > 2 ? q->v[2].z : 0, q->inv_depth_scale, (int)q->shrink, r->position[0], r->position[1], r->position[2], r->pending_inv_depth);
            }
        }
    }
}

/* R192. A hill's own face drawing is left out of a copy (model_faces), and the two steps before it work for that drawing alone: 120A:06B5 turns
 * the model's corners into the view (C6B4, D6B4, [7D4A]) and 120A:0A33 cuts its edges (5EEA); only the faces read those. The scene is read from
 * the model and its pose, both ready before them, so it is read at the first step and the steps return at once: a fifth of a copy over Central
 * Europe. F117_MODEL_STEPS=1 runs them as before. */
void remaster_live_model_step(remaster_live *r, machine_t *m)
{
    cpu_t *c = &m->cpu;
    if (c->ip == 0x06B5) {
        static int keep = -1;
        if (keep < 0) { const char *e = getenv("F117_MODEL_STEPS"); keep = e && atoi(e) != 0; }
        r->steps_skipped = 0;
        if (keep || !r->pending || !r->pending_terrain || !r->replay_copy || r->camera_mfd || !skip_own_faces() || validate_on() ||
            peek16(m, c->seg[S_SS], c->r[R_SP]) != 0x0196 || m->mem[(((uint32_t)c->seg[S_DS] << 4) + 0x7D8E) & 0xFFFFF]) return;
        model_faces(r, m);
        r->steps_skipped = c->ip != 0x06B5;                 /* a model that could not be read is drawn by the game, with all its steps */
    } else if (r->steps_skipped) c->ip = cpu_pop16(c);      /* 0A33 */
}

int remaster_live_exec(remaster_live *r, machine_t *m, unsigned k)
{
    if (k == 0 && !rerun_extra_active()) {   /* the view matrix and attitude of this frame, for Stage 2 reprojection */
        const uint16_t cds = m->cpu.seg[S_DS];
        int16_t c[12];
        for (int a = 0; a < 9; a++) c[a] = (int16_t)peek16(m, cds, (uint16_t)(0x7B28 + 2 * a));
        for (int a = 0; a < 3; a++) c[9 + a] = (int16_t)peek16(m, cds, (uint16_t)(0x2DEE + 2 * a));
        if (!r->have_cam) {
            memcpy(r->cam_rec, c, sizeof c); r->have_cam = 1;
            r->forward = peek16(m, cds, 0xC0A6) == 0;
            r->eye[0] = peek16(m, cds, 0xB2B4) | (uint32_t)peek16(m, cds, 0xB2B6) << 16;
            r->eye[1] = peek16(m, cds, 0xB77E) | (uint32_t)peek16(m, cds, 0xB780) << 16;
            r->height = (int16_t)peek16(m, cds, 0xB788);
        }
    }
    static int reach_log = -1;
    if (reach_log < 0) reach_log = getenv("F117_REACH_LOG") != NULL;
    if (reach_log && !rerun_extra_active()) {   /* diagnostic: where each model's body stops being drawn (the game's own walk only) */
        static struct { unsigned key, req, faced, size; double far_faced; } row[512];
        static unsigned nrow, tick; static int pending = -1; static double pending_real;
        const uint16_t ds = m->cpu.seg[S_DS], ss = m->cpu.seg[S_SS], sp = m->cpu.r[R_SP];
        if (k == 0) {
            const unsigned key = peek16(m, ss, (uint16_t)(sp + 4)) & 0x7FFF;
            unsigned i = 0; while (i < nrow && row[i].key != key) i++;
            if (i == nrow && nrow < 512) row[nrow++].key = key;
            pending = i < nrow ? (int)i : -1;
            if (pending >= 0) {
                int16_t pos[3], cam[9];
                for (int a = 0; a < 3; a++) pos[a] = (int16_t)peek16(m, ss, (uint16_t)(sp + 6 + 2 * a));
                for (int a = 0; a < 9; a++) cam[a] = (int16_t)peek16(m, ds, (uint16_t)(0x7B28 + 2 * a));
                const unsigned e = peek16(m, ds, 0xE328), ring = e >= 1 && e <= 4 ? e : 1;
                pending_real = (double)scene_model_depth(pos, cam) * (double)(1u << (2 * (ring - 1)));
                row[pending].req++;
            }
            if (++tick % 15000 == 0) {
                fprintf(stderr, "[reach] model word: requests, with faces, farthest real depth with faces, size word\n");
                for (unsigned q = 0; q < nrow; q++) if (row[q].req > 200)
                    fprintf(stderr, "[reach] %04X: %u req, %u faced, farthest faced %.0f, size %u\n", row[q].key, row[q].req, row[q].faced, row[q].far_faced, row[q].size);
            }
        } else if (k == 1 && pending >= 0) {
            row[pending].faced++;
            if (pending_real > row[pending].far_faced) row[pending].far_faced = pending_real;
            row[pending].size = peek16(m, ds, 0x7D5E);
            pending = -1;
        }
    }
    if (k == 0) {                                           /* the model request: return IP, CS, then the model */
        const uint16_t ss = m->cpu.seg[S_SS], sp = m->cpu.r[R_SP];
        {   const uint16_t caller = peek16(m, ss, sp);        /* the deferred pass D87C draws through DC46 (0DE00h to 0DFFFh); the immediate objects return into E2B6 */
            if (caller >= 0xDE00 && caller < 0xE000) rerun_flush_overlays(m);
        }
        if (r->pending) r->overwritten++;                   /* the previous request never reached a projection */
        r->pending = 1; r->steps_skipped = 0;
        r->requests++;
        r->model = peek16(m, ss, (uint16_t)(sp + 4));
        r->bank = peek16(m, m->cpu.seg[S_DS], 0x8590);
        r->origin[0] = (int16_t)peek16(m, m->cpu.seg[S_DS], 0x8602);
        r->origin[1] = (int16_t)peek16(m, m->cpu.seg[S_DS], 0x8604);
        r->origin[2] = !r->replay_copy || !g_mac_camera ? 0 : peek16(m, m->cpu.seg[S_DS], 0xC0A6) < 0x44 ? 108 : 240;
        r->window[0] = (int16_t)peek16(m, m->cpu.seg[S_DS], 0x85FA);
        r->window[1] = (int16_t)peek16(m, m->cpu.seg[S_DS], 0x85FC);
        r->window[2] = (int16_t)peek16(m, m->cpu.seg[S_DS], 0x85FE);
        r->window[3] = (int16_t)peek16(m, m->cpu.seg[S_DS], 0x8600);
        for (int i = 0; i < 3; i++) r->position[i] = (int16_t)peek16(m, ss, (uint16_t)(sp + 6 + 2 * i));
        r->pending_air = 0; r->pending_air_id = 0; r->pending_air_unit = -1;
        r->pending_inv_depth = 1.0;
        r->pending_shrink = 0;
        r->pending_terrain = 0; r->pending_hidden = 0;
        r->pending_projectile = 0;
        memset(r->pending_camera_offset, 0, sizeof r->pending_camera_offset);
        /* R131: DC46 draws the player's own jet with other model numbers than it was placed with (24 becomes 31 with the gear up; 33, 34 and sometimes 35 with it
         * down), so the placement is looked up by the number in the deferred entry ([bp-4], word +8), not by the drawn one. */
        unsigned placed = r->model;
        const uint16_t back = peek16(m, ss, sp);
        if (back == 0xDE66 || back == 0xDE85 || back == 0xDEA4 || back == 0xDED5 || back == 0xDF03)
            placed = peek16(m, m->cpu.seg[S_DS], (uint16_t)(peek16(m, ss, (uint16_t)(m->cpu.r[R_BP] - 4)) + 8)) & 0x7Fu;
        r->pending_found = 0;
        for (unsigned u = r->nunits; u > 0; --u) {
            if (r->units[u - 1].bank == r->bank && r->units[u - 1].model == placed &&
                !memcmp(r->units[u - 1].position, r->position, sizeof r->position)) {
                r->pending_inv_depth = r->units[u - 1].inv_depth;
                r->pending_shrink = r->units[u - 1].shrink;
                r->pending_terrain = r->units[u - 1].terrain; r->pending_hidden = r->units[u - 1].hidden;
                r->pending_projectile = r->units[u - 1].projectile;
                if (r->units[u - 1].air_id > 0) {           /* R102: an aircraft's model. By its place (R162): by the model's number alone two aircraft of one type side by side took each other's dot */
                    r->pending_air = r->units[u - 1].air_depth; r->pending_air_id = r->units[u - 1].air_id; r->pending_air_unit = r->units[u - 1].air_unit; r->units[u - 1].air_id = 0;
                }
                memcpy(r->pending_camera_offset, r->units[u - 1].camera_offset, sizeof r->pending_camera_offset);
                r->pending_found = 1;
                break;
            }
        }
        {   /* F117_MODEL_LOG=MODEL,FROM (diagnostic): every request for that model, its position, and whether its faces follow (see k == 1) */
            static int want = -2; static unsigned long long from;
            if (want == -2) { const char *e = getenv("F117_MODEL_LOG"); want = e ? atoi(e) : -3; const char *c = e ? strchr(e, ',') : NULL; from = c ? strtoull(c + 1, NULL, 0) : 0; }   /* -3 unset (was -2, read again every call: 2.4% of the copy thread, 11 Dec) */
            if (want >= -1 && (want < 0 || r->model == (unsigned)want) && m->cpu.icount >= from)
                fprintf(stderr, "[req] clock %llu model %u pos %d %d %d\n", (unsigned long long)m->cpu.icount, (unsigned)r->model, r->position[0], r->position[1], r->position[2]);
        }
    } else if (k == 1) {                                    /* the model's faces are about to be drawn: the pose is prepared */
        if (r->steps_skipped) { r->steps_skipped = 0; m->cpu.ip = cpu_pop16(&m->cpu); }   /* its scene was read before the steps left out: the faces are left out with them */
        else model_faces(r, m);
    } else if (k == 4) {
        /* compose_emit_object's positions use the current terrain ring's units. Dynamic
         * models additionally shift world positions by their native model scale (BB0D).
         * Remember this at placement: E328 no longer describes a deferred object when
         * its geometry is eventually drawn. Read only; the guest is unchanged. */
        const uint16_t ss = m->cpu.seg[S_SS], sp = m->cpu.r[R_SP], ds = m->cpu.seg[S_DS];
        const unsigned ring = peek16(m, ds, 0xE328);
        int shift = ring >= 1 && ring <= 4 ? 2 * (4 - (int)ring) : 0;
        if (peek16(m, ss, sp) == 0xBC59)
            shift += (int16_t)peek16(m, ss, (uint16_t)(m->cpu.r[R_BP] + 0x16));
        const uint16_t type = peek16(m, ss, (uint16_t)(sp + 2)) & 0x7FFF;
        {   /* F117_CLASS_LOG=1 (test only): every placement's class byte (E2B6: the table at [0A60 + 2 * (model >> 8)] indexed by the low byte; bit 7 = deferred), counted by table and model, printed every 2000 placements */
            static int cl = -1; static unsigned cnt[8][128][2], n;
            if (cl < 0) cl = getenv("F117_CLASS_LOG") != NULL;
            if (cl) {
                const unsigned hi = (type >> 8) & 7, lo = type & 0x7F;
                const uint16_t tab = peek16(m, ds, (uint16_t)(0x0A60 + 2 * hi));
                const unsigned cls = m->mem[(((uint32_t)ds << 4) + (uint16_t)(tab + lo)) & 0xFFFFF];
                cnt[hi][lo][(cls & 0x80) ? 1 : 0]++;
                if (++n % 2000 == 0) { fprintf(stderr, "[class] after %u placements, immediate (bit 7 clear) / deferred by table.model:", n); for (unsigned i = 0; i < 8; i++) for (unsigned j = 0; j < 128; j++) if (cnt[i][j][0] || cnt[i][j][1]) fprintf(stderr, " %u.%u=%u/%u", i, j, cnt[i][j][0], cnt[i][j][1]); fputc(10, stderr); } } }
        if (r->nunits == UNITS_MAX) REMASTER_LIMIT("placements of a picture");
        if (shift >= -16 && shift <= 16 && r->nunits < UNITS_MAX) {
            const unsigned u = r->nunits++;
            r->units[u].bank = peek16(m, ds, (uint16_t)(0xB78A + 2 * (type >> 8)));
            r->units[u].model = type & 0x7F;
            r->units[u].position[0] = (int16_t)(peek16(m, ss, sp + 10) - peek16(m, ds, 0x49AC));
            r->units[u].position[1] = (int16_t)(peek16(m, ss, sp + 14) - peek16(m, ds, 0x49B0));
            r->units[u].position[2] = (int16_t)(peek16(m, ds, 0x49AE) - peek16(m, ss, sp + 12));
            r->units[u].inv_depth = ldexp(1.0, shift);
            r->units[u].shrink = rerun_scale_shift();
            r->units[u].terrain = peek16(m, ss, sp) == 0x06A6 || peek16(m, ss, sp) == 0x075E;
            memset(r->units[u].camera_offset, 0, sizeof r->units[u].camera_offset);
            const unsigned caller = peek16(m, ss, sp);
            r->units[u].hidden = rerun_river_hidden(m, ds);
            r->units[u].projectile = 0; r->units[u].air_id = 0;
            if (caller == 0xBC59 && peek16(m, ss, (uint16_t)(m->cpu.r[R_BP] + 2)) == 0x9B11) {   /* BB0D from the aircraft loop: the aircraft's own model (9B0E; 9CA5 is its shadow) */
                int id = 0, unit = -1;
                const int depth = rerun_air_hold_take(&id, &unit);
                if (id > 0) { r->units[u].air_depth = depth; r->units[u].air_id = id; r->units[u].air_unit = unit; }
            }
            {   static int alog = -1; if (alog < 0) alog = getenv("F117_AIR_SWAP_LOG") != NULL;
                if (alog && caller == 0xBC59 && peek16(m, ss, (uint16_t)(m->cpu.r[R_BP] + 2)) == 0x9B11) {
                    fprintf(stderr, "[air-swap] clock %llu place model %u, unit %d; bank %04X model %u at %d %d %d shift %d; levels", (unsigned long long)m->cpu.icount, peek16(m, ss, (uint16_t)(m->cpu.r[R_BP] + 4)), r->units[u].air_id > 0 ? r->units[u].air_unit : -1,
                            (unsigned)r->units[u].bank, (unsigned)r->units[u].model, r->units[u].position[0], r->units[u].position[1], r->units[u].position[2], shift);
                    const uint8_t *bk = m->mem + ((uint32_t)r->units[u].bank << 4);
                    if (((uint32_t)r->units[u].bank << 4) + SCENE_SEGMENT <= 0x100000 && r->units[u].model < (unsigned)(bk[0] | bk[1] << 8)) {
                        unsigned at = (unsigned)(bk[2 + 2 * r->units[u].model] | bk[3 + 2 * r->units[u].model] << 8);
                        for (int g = 0; g < 8 && at + 4 <= SCENE_SEGMENT; g++, at += 4) { const unsigned rg = bk[at] | bk[at + 1] << 8; fprintf(stderr, " %u", rg); if (rg >= 0x7FFF) break; }
                    }
                    fputc('\n', stderr);
                } }
            if (caller == 0xBC59) {
                const uint16_t bp = m->cpu.r[R_BP];
                if (peek16(m, ss, (uint16_t)(bp + 2)) == 0x9DE1) {
                    /* BB0D saves the projectile table offset from SI below its locals. */
                    const unsigned offset = peek16(m, ss, (uint16_t)(bp - 0x12));
                    if (offset % 0x1C == 0 && offset / 0x1C < RERUN_PROJECTILE_COUNT)
                        r->units[u].projectile = (uint8_t)(offset / 0x1C + 1);
                    static int plog = -1; if (plog < 0) plog = getenv("F117_PROJ_SWAP_LOG") != NULL;
                    if (plog) fprintf(stderr, "[proj-place] clock %llu slot %u model %u\n", (unsigned long long)m->cpu.icount, offset / 0x1C, peek16(m, ss, (uint16_t)(bp + 4)));
                }
            }
            uint32_t view[3] = { 0, 0, 0 };
            if (caller == 0x06A6 || caller == 0x075E) {
                const uint16_t bp = m->cpu.r[R_BP];
                for (int axis = 0; axis < 3; ++axis) {
                    const uint16_t at = (uint16_t)(bp + 8 + 4 * axis);
                    view[axis] = peek16(m, ss, at) | (uint32_t)peek16(m, ss, (uint16_t)(at + 2)) << 16;
                }
                double frac[3]; if (r->camera_mfd) rerun_mfd_frac(frac); else rerun_eye_frac(frac);
                remaster_ring_camera_offset_frac(view, frac, ring, r->units[u].camera_offset);
            } else if (caller == 0xBCED && r->camera_mfd) {               /* BC5F: a fire or a blast in the right display's picture, in scene units from its camera */
                double frac[3]; rerun_mfd_frac(frac);
                r->units[u].camera_offset[0] = -frac[0]; r->units[u].camera_offset[1] = -frac[2]; r->units[u].camera_offset[2] = frac[1];
                rerun_mfd_puff(m, r->units[u].camera_offset);
            } else if ((caller == 0xC2B6 || caller == 0xC1D6) && r->camera_mfd) {     /* BCEF: the target itself, (distance / 16 + 400) * 4 units along the line of sight, halved per step of its zoom */
                const uint16_t bp = m->cpu.r[R_BP];
                const unsigned zoom = peek16(m, ss, (uint16_t)(bp + 0x14));
                const double reach = rerun_mfd_reach();
                r->mfd_axis = 0.0;
                if (peek16(m, ss, (uint16_t)(bp + 0x12)) < 2 && zoom < 8) {
                    r->mfd_axis = (reach >= 0.0 ? (reach / 16.0 + 400.0) * 4.0 : (double)peek16(m, ss, (uint16_t)(bp - 0x14))) / (1u << zoom);
                    memcpy(r->mfd_at, r->units[u].position, sizeof r->mfd_at);
                }
            } else if (caller == 0xBC59) {
                /* R108: a model BB0D places (aircraft, flare, weapons) is placed against the copy's eye in whole units as well; its units are the ring's
                 * with BB0D's own shift (inv_depth 2^shift: 64 / 2^shift scene units a unit, as a ring's 4^(ring-1) with inv_depth 4^(4-ring)).
                 * F117_EYE_FRAC_BB0D=-1 flips its sense (test), 0 leaves it out. */
                static int bb = 2; if (bb == 2) { const char *e = getenv("F117_EYE_FRAC_BB0D"); bb = e ? atoi(e) : 1; }
                double frac[3], own[3]; rerun_eye_frac(frac);
                rerun_model_frac(m, peek16(m, ss, (uint16_t)(m->cpu.r[R_BP] + 2)), m->cpu.r[R_BP], own);      /* R152: less the model's own part of a unit */
                for (int a = 0; a < 3; a++) frac[a] -= own[a];
                const double k = bb * ldexp(1.0, shift - 6);
                r->units[u].camera_offset[0] = -frac[0] * k;
                r->units[u].camera_offset[1] = -frac[2] * k;
                r->units[u].camera_offset[2] = frac[1] * k;
            }
            /* Read-only diagnostic for terrain-ring camera quantization. */
            static const char *placement_from; static int placement_all = -1;       /* read once: this runs for every placement */
            if (placement_all < 0) { placement_from = getenv("F117_REMASTER_PLACEMENT_LOG_FROM"); placement_all = getenv("F117_REMASTER_PLACEMENT_LOG_ALL") != NULL; }
            static unsigned placements_logged[5];
            if (placement_from && ring <= 4 && placements_logged[ring] < (placement_all ? ~0u : 4u) &&
                (caller == 0x06A6 || caller == 0x075E) &&
                m->cpu.icount >= strtoull(placement_from, NULL, 0)) {
                fprintf(stderr, "[placement] clock %llu ring %u caller %04X model %u view %u,%u,%u native-eye %d,%d,%d position %d,%d,%d shift %d offset %.3f,%.3f,%.3f\n",
                        (unsigned long long)m->cpu.icount, ring, caller, type, view[0], view[1], view[2],
                        (int16_t)peek16(m, ds, 0x49AC), (int16_t)peek16(m, ds, 0x49AE), (int16_t)peek16(m, ds, 0x49B0),
                        r->units[u].position[0], r->units[u].position[1], r->units[u].position[2], shift, r->units[u].camera_offset[0], r->units[u].camera_offset[1], r->units[u].camera_offset[2]);
                ++placements_logged[ring];
            }
        }
    } else if (k == 3) {                                    /* the HUD pass: what follows is drawn over the HUD */
        rerun_air_held_release(m);                          /* R102: the aircraft dots no model took over */
        rerun_flush_overlays(m);                            /* far overlays no deferred model came for */
        rerun_prof_mark(4);
        {   /* F117_DS_DUMP=N,FILE (diagnostic): the data segment as the Nth render copy reaches its HUD pass, to diff one walk mode against another */
            static int want = -2; static const char *path; static unsigned seen;
            if (want == -2) { const char *e = getenv("F117_DS_DUMP"); want = e ? atoi(e) : -1; const char *c = e ? strchr(e, ',') : NULL; path = c ? c + 1 : NULL; }
            if (want >= 0 && path && ++seen == (unsigned)want) {
                FILE *df = fopen(path, "wb");
                if (df) {
                    const uint32_t base = ((uint32_t)m->cpu.seg[S_DS] << 4) & 0xFFFFF;
                    for (uint32_t i = 0; i < 65536; i++) fputc(m->mem[(base + i) & 0xFFFFF], df);
                    fclose(df);
                    fprintf(stderr, "[ds-dump] copy %u: data segment written to %s\n", seen, path);
                }
            }
        }
        if (r->hud_at < 0) r->hud_at = (long)r->frame.n;
    } else if (k == 2) {                                    /* the per-frame draw routine: the last frame is complete */
        rerun_prof_mark(1);
        {   /* the diagnostics below and in this block read the whole frame */
            static int whole = -1;
            if (whole < 0) whole = getenv("F117_CLIP_AUDIT") || getenv("F117_SCENE_MOTION_LOG") || getenv("F117_FRAME_HASH") || getenv("F117_FAR_WHY") || getenv("F117_BLEND_CHECK") || getenv("F117_NATIVE_CHECK");
            if (whole) remaster_frame_settle(&r->frame, NULL, 1);
        }
        clip_audit(&r->frame, m->cpu.icount);
        if (r->replay_copy && !r->camera_mfd && !r->map_pass && r->frame.n > 50) motion_scene(&r->frame, m);
        r->nunits = 0; r->air_frame++;
        {   static int diag = -1;
            if (diag < 0) diag = getenv("F117_HUD_ORDER") != NULL;
            if (diag) fprintf(stderr, "[hud-order] clock %llu: %zu primitives, HUD pass after %ld\n", (unsigned long long)m->cpu.icount, r->frame.n, r->hud_at);
        }
        {   /* F117_SRC_SPLIT=1 (diagnostic, the render copy): how much of the completed frame was placed natively and how much the game drew */
            static int on = -1; static unsigned long long fr_total, fr_native, objs; static unsigned calls;
            if (on < 0) on = getenv("F117_SRC_SPLIT") != NULL;
            if (on && r->replay_copy && r->frame.n > 50) {
                fr_total += r->frame.n; fr_native += r->src_native_prims; objs += r->src_native_objs;
                if (++calls % 120 == 1) fprintf(stderr, "[src-split] %u copy frames: %.1f%% of their primitives placed natively (%.0f objects a frame, %.0f primitives of %.0f)\n", calls, 100.0 * (double)fr_native / (double)fr_total,
                                                (double)objs / calls, (double)fr_native / calls, (double)fr_total / calls);
            }
            r->src_native_prims = 0; r->src_native_objs = 0;
        }
        {   /* F117_FAR_WHY (diagnostic): the frame being completed, and how many primitives of models 0, 3 and 6 it holds */
            static int wl = -1; static unsigned left = 40;
            if (wl < 0) wl = getenv("F117_FAR_WHY") != NULL;
            static unsigned long long why_from; static int why_from_init;
            if (!why_from_init) { why_from_init = 1; const char *e = getenv("F117_FAR_WHY_FROM"); why_from = e ? strtoull(e, NULL, 0) : 0; }
            if (wl && left && r->replay_copy && r->frame.n >= 380 && r->frame.n <= 700 && m->cpu.icount >= why_from) {
                unsigned c036 = 0;
                for (size_t i = 0; i < r->frame.n; i++) { const unsigned md = r->frame.prim[i].model & 1023; if (md == 0 || md == 3 || md == 6) c036++; }
                left--;
                fprintf(stderr, "[why] frame completed at clock %llu: %zu primitives, %u of models 0, 3 and 6\n", (unsigned long long)m->cpu.icount, r->frame.n, c036);
            }
        }
        {   /* F117_BLEND_CHECK: the live instance's completed steps, newest last, to find the ones the game's copy at t = 0 and t = 1 reproduces */
            static int on = -1;
            if (on < 0) on = getenv("F117_BLEND_CHECK") != NULL;
            if (on && !r->replay_copy && r->frame.n > 0) {
                extern remaster_frame_copy *g_live_ring[8]; extern unsigned long long g_live_ring_steps;
                remaster_frame_copy *c = g_live_ring[g_live_ring_steps % 8];
                if (!c) c = g_live_ring[g_live_ring_steps % 8] = remaster_frame_copy_new();
                if (c->cap < r->frame.n) { remaster_prim *q = remaster_prim_realloc(c->prim, r->frame.n); if (q) { c->prim = q; c->cap = r->frame.n; } }
                if (c->cap >= r->frame.n) { memcpy(c->prim, r->frame.prim, r->frame.n * sizeof *c->prim); c->n = r->frame.n; memcpy(c->origin, r->origin, sizeof c->origin); g_live_ring_steps++; }
            }
        }
        if (validate_on() && r->frames == 40) report_validation(r);
        {   /* F117_FRAME_HASH=FROM (diagnostic): one line per completed frame from that clock, a hash of every primitive, to compare two runs (F117_FAR_PAR=0 against the default) */
            static int hs = -1; static unsigned long long from;
            if (hs < 0) { const char *e = getenv("F117_FRAME_HASH"); hs = e != NULL; from = e ? strtoull(e, NULL, 0) : 0; }
            if (hs && r->frame.n > 2000 && m->cpu.icount >= from) {
                uint64_t h = 1469598103934665603ull, hf[6] = { 1, 1, 1, 1, 1, 1 };
                const unsigned char *b = (const unsigned char *)r->frame.prim;
                for (size_t i = 0; i < r->frame.n; i++) {
                    const remaster_prim *q = &r->frame.prim[i];
                    uint32_t w[6] = { (uint32_t)q->kind, (uint32_t)q->n, (q->owner & 0xFFFu) | (i && (q->owner >> 12) != (r->frame.prim[i - 1].owner >> 12) ? 0x1000u : 0u), q->colour_word, (uint32_t)q->shade | (uint32_t)q->darken << 8 | (uint32_t)q->source << 16 | (uint32_t)q->shrink << 24, q->face | (uint32_t)q->model << 16 };
                    for (int k = 0; k < 6; k++) { h = (h ^ w[k]) * 1099511628211ull; hf[k] = (hf[k] ^ w[k]) * 1099511628211ull; }
                    for (int v = 0; v < q->n; v++) { h = (h ^ (uint32_t)q->v[v].x) * 1099511628211ull; h = (h ^ (uint32_t)q->v[v].y) * 1099511628211ull; h = (h ^ (uint32_t)q->v[v].z) * 1099511628211ull; }
                    uint64_t dbits; memcpy(&dbits, &q->inv_depth_scale, 8); h = (h ^ dbits) * 1099511628211ull;
                }
                (void)b;
                fprintf(stderr, "[frame-hash] clock %llu prims %zu hash %016llx complete %d fields %llx %llx %llx %llx %llx %llx\n", (unsigned long long)m->cpu.icount, r->frame.n, (unsigned long long)h, r->frame_complete, (unsigned long long)hf[0], (unsigned long long)hf[1], (unsigned long long)hf[2], (unsigned long long)hf[3], (unsigned long long)hf[4], (unsigned long long)hf[5]);
            }
        }
        if (r->camera_mfd || r->map_pass) {      /* not the view: the view's own frame stays */
        } else if (r->deferred) {               /* the completed frame is staged: the main thread commits it when the worker is idle */
            stage_frame(r);
        } else {                                /* the completed frame becomes the one a composite uses */
            remaster_frame tmp = r->done; r->done = r->frame; r->frame = tmp;
            memcpy(r->done_band, r->band_rec, sizeof r->done_band);
            r->done_have_band = r->have_band; r->have_done = r->done.n > 0;
            memcpy(r->done_cam, r->cam_rec, sizeof r->done_cam); r->done_have_cam = r->have_cam;
            memcpy(r->done_eye, r->eye, sizeof r->eye); r->done_height = r->height; r->done_forward = r->forward;
            r->done_complete = r->frame_complete;
            r->done_projectiles = r->frame_projectiles;
            memcpy(r->done_origin, r->origin, sizeof r->origin); memcpy(r->done_window, r->window, sizeof r->window);
            r->done_hud_at = r->hud_at;
        }
        r->hud_at = -1;
        {                                       /* this frame's band pass starts here: its argument is the view block */
            const uint16_t ds = m->cpu.seg[S_DS], view = peek16(m, m->cpu.seg[S_SS], (uint16_t)(m->cpu.r[R_SP] + 2));
            /* VGAME BCEF draws the camera MFD into [4070] and blits it into the cockpit.
             * Keep its guest drawing in the picture layer and publish only the main scene. */
            r->camera_mfd = view && view == peek16(m, ds, 0x4070); r->mfd_axis = 0.0;
            /* R166: the moving map's redraw (11A8, into the block [4058]) begins with the same routine. Its scene holds nothing (map tiles are left out),
             * and taken for the view's it blew out every light and building for a step at each redraw: TAC to MAP, zoom, the jet leaving the map's window. */
            static int map_apart = -1; if (map_apart < 0) { const char *e = getenv("F117_MAP_PASS"); map_apart = !(e && atoi(e) == 0); }      /* F117_MAP_PASS=0: as before */
            r->map_pass = map_apart && view && view == peek16(m, ds, 0x4058);
            if (!r->camera_mfd && !r->map_pass) rerun_main_view(m);
            int n = 0;
            r->band_rec[n++] = BAND_REC_VERSION;
            r->band_rec[n++] = view;
            r->band_rec[n++] = peek16(m, ds, (uint16_t)(view + 4));
            for (int i = 0; i < BAND_NWORDS; i++)
                r->band_rec[n++] = band_rec_byte[i] ? m->mem[(((uint32_t)ds << 4) + band_rec_off[i]) & 0xFFFFF] : peek16(m, ds, band_rec_off[i]);
            r->have_band = 1;
        }
        r->frames++;
        r->have_cam = 0;
        remaster_frame_clear(&r->frame);
    r->far_buf.nvtx = 0; r->far_buf.ninst = 0;
        memset(&r->frame_projectiles, 0, sizeof r->frame_projectiles);
        r->frame_complete = 1;
        r->pending = 0;
    }
    return 0;
}

/* R102 (rerun_air_swap): an aircraft's model is drawn, and its held far dot (rerun.c) cancelled, once one of its faces covers F117_AIR_SWAP_PX square game
 * pixels (default 0: any face; owner, 11 Dec 00:17, the model already reads at 4K when its biggest face is 0.2: long2 13.898 G); a smaller model's faces are
 * dropped and the dot shows.
 * Once a unit shows its model it stays a model while it is drawn as one (30 pictures of latch), so a roll edge-on does not bring the dot back.
 * A model the game's drawer emits nothing for never comes here, so its dot shows too. Face area, not extent: a model seen edge-on is three game pixels
 * long and almost no pixels filled (long2 13.88 G: 2.9 x 1.0 across, biggest face 0.2). The prims are camera space: x / z * 256 + origin is the game pixel. */
static void air_model_or_dot(remaster_live *r, machine_t *m, size_t first, int depth, int id, int unit)
{
    static double swap_px = -1.0;
    if (swap_px < 0.0) { const char *e = getenv("F117_AIR_SWAP_PX"); swap_px = e ? atof(e) : 0.0; if (swap_px < 0.0) swap_px = 0.0; }
    double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30, big = 0.0;
    for (size_t i = first; i < r->frame.n; i++) {
        const remaster_prim *p = &r->frame.prim[i];
        double px[16], py[16];
        for (int k = 0; k < p->n; k++) {
            if (p->v[k].z <= 0) { rerun_air_hold_cancel(id); return; }   /* a vertex behind the eye: near, a model */
            const double x = (double)p->v[k].x * 256.0 / p->v[k].z + r->origin[0], y = (double)p->v[k].y * 256.0 / p->v[k].z + r->origin[1];
            if (k < 16) { px[k] = x; py[k] = y; }
            if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y;
        }
        if (p->kind == SCENE_POLYGON && p->n >= 3 && p->n <= 16) {                   /* the face's projected area in game pixels (shoelace) */
            double a = 0.0;
            for (int k = 0; k < p->n; k++) { const int j = (k + 1) % p->n; a += px[k] * py[j] - px[j] * py[k]; }
            a = a < 0 ? -a / 2 : a / 2;
            if (a > big) big = a;
        }
    }
    {   static int alog = -1; if (alog < 0) alog = getenv("F117_AIR_SWAP_LOG") != NULL;
        if (alog) fprintf(stderr, "[air-swap] clock %llu id %d unit %d faces depth %d extent %.2f x %.2f biggest face %.3f at %.1f,%.1f prims %zu would cull %d\n", (unsigned long long)m->cpu.icount, id, unit, depth, x1 - x0, y1 - y0, big, (x0 + x1) / 2, (y0 + y1) / 2, r->frame.n - first, rerun_air_hold_would_cull(id, m)); }
    if (x1 >= x0 && rerun_air_hold_would_cull(id, m)) {           /* drawn only through the lift: its centre for the dot's glide, and not shown */
        rerun_air_hold_centre(id, (x0 + x1) / 2, (y0 + y1) / 2);
        r->frame.n = first;
        return;
    }
    const int latched = unit >= 0 && unit < 64 && r->air_model_frame[unit] && r->air_frame - r->air_model_frame[unit] <= 30;
    if (big >= swap_px || latched) {                               /* a face of at least F117_AIR_SWAP_PX square game pixels: the model, without its dot */
        if (unit >= 0 && unit < 64) r->air_model_frame[unit] = r->air_frame;   /* the latch: once a model, it stays one (a roll edge-on does not bring the dot back) */
        rerun_air_hold_cancel(id); return;
    }
    r->frame.n = first;                                            /* smaller: the held far dot shows instead (rerun_air_held_release) */
}

void remaster_live_overlay_dot(remaster_live *r, double x, double y, unsigned colour_word)
{
    remaster_live_overlay_rect(r, x, y, 1.0, 1.0, colour_word, 0, 99);
}

void remaster_live_overlay_rect(remaster_live *r, double x, double y, double w, double h, unsigned colour_word, int clip_rows, int layer)
{
    if (!r) return;
    if (clip_rows) {                            /* the sprite blitter's clip: rows inside the 3D clip window (y0..y1 inclusive) */
        const double lo = r->window[1], hi = (double)r->window[3] + 1.0;
        if (y < lo) { h -= lo - y; y = lo; }
        if (y + h > hi) h = hi - y;
        if (h <= 0.0 || w <= 0.0) return;
    }
    {   /* never under one screen pixel (the far-size rule): a smaller rectangle grows about its centre; the scale is the picture's height over the game's 200 rows */
        const double px = r->h > 200 ? 200.0 / r->h : 1.0;
        if (w < px) { x -= (px - w) / 2; w = px; }
        if (h < px) { y -= (px - h) / 2; h = px; }
    }
    remaster_frame *f = &r->frame;
    if (f->n == f->cap) {
        const size_t cap = f->cap ? f->cap * 2 : 256;
        remaster_prim *q = remaster_prim_realloc(f->prim, cap);
        if (!q) return;
        f->prim = q; f->cap = cap;
    }
    remaster_prim *p = &f->prim[f->n++];
    memset(p, 0, sizeof *p);
    /* The game's far dot is one of its pixels (matched.c: the flat pixel at [4A10],[4A18]), and its pixel x covers x .. x + 1 of the wide picture's
     * scale (draw_scene_ex: cx = origin * ux + xoff), so the dot is that square as a polygon: exactly one game pixel at every scale, where a dot
     * primitive is 1.5 pixels wide and centred on the corner. In front of everything (the near plane is 0x10000), as the flat dot is drawn last;
     * an owner no object has (serial FFFFFh, face FFFh), so no line takes it for its own face. */
    /* layer 0..3: a constant depth in front of everything (the layers, rerun.h: 0 blast on top, 3 far dots at the back), for what the original draws flat and last.
     * layer < 0: the true depth, -layer in the game's B5DC units (-z' of the call that placed it), for what the original depth-sorts (a deferred sprite, a model):
     * the compositor compares inv_depth_scale / z, and the game's own wreck model (BB0D) measured z / inv_depth_scale = 8191 x its B5DC depth at depths 20 to 49
     * (12 Nov 2026, [faces-z]: 4,193,792 / 512 per unit), so the polygon gets z / inv = 8191 x depth, z kept near 2^22 by the scale so int32 coordinates cannot overflow. */
    double z, inv = 0.0;
    if (layer == 99) {                          /* a flat pixel the original paints BEFORE the deferred objects (the far aircraft and projectile dots, 983E; the deferred pass D87C paints nearly all scenery over them at any depth, ground the walk painted earlier it does not): at an infinite depth as an ordinary object, so the rasteriser's own rules hide it behind every object and show it over ground and sky (docs/wide-margin-audit.md, 12 Nov) */
        z = 4194304.0; inv = 1.0 / 20000.0;
    } else if (layer < 0) {
        const double zt = 8191.0 * (double)(-layer);
        const double k = zt > 4194304.0 ? zt / 4194304.0 : 1.0;
        z = zt / k; inv = 1.0 / k;
        if (z < 0x20000) z = 0x20000;
    } else z = 0x20000 + 0x200 * (layer > 3 ? 3 : layer);
    const double cx[4] = { 0, w, w, 0 }, cy[4] = { 0, 0, h, h };
    p->kind = SCENE_POLYGON;
    p->n = 4;
    for (int k = 0; k < 4; k++) {
        p->v[k].x = (int32_t)llround((x + cx[k] - r->origin[0]) * z / 256.0);
        p->v[k].y = (int32_t)llround((y + cy[k] - r->origin[1]) * z / 256.0);
        p->v[k].z = (int32_t)z;
    }
    p->owner = (layer == 99 || layer < 0) ? 0xFFFFF7FEu : 0xFFFFF7FFu;   /* layer 99 (far dots) and true-depth overlays (puffs, wreck dot: deferred, called in 983E like the dots): painted over what is already in the frame, then a later (deferred) object covers them by its own depth */     /* 7FEh: the far dot's mark, drawn over what is there (remaster_raster.c, polys.hlsl); otherwise serial FFFFFh, face 7FFh: no object's, and bit 11 CLEAR: with it set the rasteriser takes the polygon for ground, which never hides another object's lines, so every distant light showed through a margin puff */
    p->colour_word = (uint16_t)colour_word;
    p->colour_index = (uint8_t)(colour_word & 255);
    if (colour_word >> 16 & 255) {              /* R113 true blend: bits 16..23 an opacity, the colour index laid over what is there (a stipple fill at that opacity) */
        p->colour_word = (uint16_t)(0xFC00u | (colour_word & 255));
        p->alpha = (uint8_t)(colour_word >> 16 & 255);
    }
    if (inv > 0.0) p->inv_depth_scale = inv;
}

void remaster_live_far_air_dot(remaster_live *r, double x, double y, double size, int depth, unsigned unit, unsigned colour_word)
{
    const size_t first = r->frame.n;
    remaster_live_overlay_rect(r, x, y, size, size, colour_word, 0, -depth);
    if (r->frame.n > first) {
        remaster_prim *dot = &r->frame.prim[first];
        dot->owner = 0xFFFFF7FDu;    /* an ordinary depth-tested polygon, without the flat dot stencil rule */
        dot->mesh_item = unit + 1;
    }
}

void remaster_live_overlay_line(remaster_live *r, double x0, double y0, double x1, double y1, unsigned colour_word)
{
    if (!r) return;
    remaster_frame *f = &r->frame;
    if (f->n == f->cap) {
        const size_t cap = f->cap ? f->cap * 2 : 256;
        remaster_prim *q = remaster_prim_realloc(f->prim, cap);
        if (!q) return;
        f->prim = q; f->cap = cap;
    }
    remaster_prim *p = &f->prim[f->n++];
    memset(p, 0, sizeof *p);
    /* bit 16 of the colour word (REMASTER_LINE_HUD): a HUD symbol the original draws after the whole 3D picture (the precise weapon box), so at the near plane, in front of
     * every face however close (a missile passing the canopy hid it at layer 1, owner 27 Nov) */
    const double z = (colour_word & 0x10000u) ? 0x10001 : 0x20200, xs[2] = { x0, x1 }, ys[2] = { y0, y1 };      /* layer 1 */      /* in front of everything, as the flat tracer is drawn last; no object's owner */
    p->kind = SCENE_LINES;
    p->n = 2;
    for (int k = 0; k < 2; k++) {
        p->v[k].x = (int32_t)llround((xs[k] - r->origin[0]) * z / 256.0);
        p->v[k].y = (int32_t)llround((ys[k] - r->origin[1]) * z / 256.0);
        p->v[k].z = (int32_t)z;
    }
    p->owner = 0xFFFFF7FFu;     /* serial FFFFFh, face 7FFh: no object's, and bit 11 CLEAR: with it set the rasteriser takes the polygon for ground, which never hides another object's lines, so every distant light showed through a margin puff */
    p->colour_word = (uint16_t)colour_word;
    p->colour_index = (uint8_t)(colour_word & 255);
    p->thin = (uint16_t)(colour_word >> 17);
    /* Close models (missile / near aircraft) carry inv_depth_scale up to 64; set 128 for HUD symbols so they never clip behind a close face. */
    if (colour_word & 0x10000u) p->inv_depth_scale = 128.0;
}

size_t remaster_live_prims(const remaster_live *r) { return r->frame.n; }
size_t remaster_live_done_prims(const remaster_live *r) { return r->have_done ? r->done.n : 0; }

/* F117_COPY_FP (diagnostic): a fingerprint of the done frame's primitives (every field that reaches a picture, not the padding) and of its band, origin and window. */
unsigned long long remaster_live_done_fingerprint(const remaster_live *r)
{
    unsigned long long h = 1469598103934665603ull;
#define FP(x) do { const unsigned char *b_ = (const unsigned char *)&(x); for (size_t k_ = 0; k_ < sizeof(x); k_++) { h ^= b_[k_]; h *= 1099511628211ull; } } while (0)
    if (!r->have_done) return h;
    remaster_frame_settle((remaster_frame *)&r->done, NULL, 1);
    for (size_t i = 0; i < r->done.n; i++) {
        const remaster_prim *p = &r->done.prim[i];
        FP(p->kind); FP(p->n); for (int v = 0; v < p->n && v < REMASTER_PRIM_VERTICES; v++) FP(p->v[v]);
        FP(p->colour_index); FP(p->colour_word); FP(p->shade); FP(p->darken); FP(p->face); FP(p->model); FP(p->owner); FP(p->flat);
    }
    for (int i = 0; i < BAND_REC_BASE; i++) FP(r->done_band[i]);
    FP(r->done_have_band); FP(r->done_complete); FP(r->done_origin[0]); FP(r->done_origin[1]);
    if (r->done_origin[2]) FP(r->done_origin[2]);
    for (int i = 0; i < 4; i++) FP(r->done_window[i]);
#undef FP
    return h;
}
/* F117_COPY_DUMP (diagnostic): the finished frame's primitives, one a line, with the fields the fingerprint takes and the source. */
void remaster_live_done_dump(const remaster_live *r, FILE *f)
{
    if (!r->have_done) return;
    remaster_frame_settle((remaster_frame *)&r->done, NULL, 1);
    for (size_t i = 0; i < r->done.n; i++) {
        const remaster_prim *p = &r->done.prim[i];
        fprintf(f, "kind %d n %d colour %u/%u shade %u darken %u face %u model %u owner %u flat %u source %u:", (int)p->kind, (int)p->n, (unsigned)p->colour_index, (unsigned)p->colour_word,
                (unsigned)p->shade, (unsigned)p->darken, (unsigned)p->face, (unsigned)p->model, (unsigned)p->owner, (unsigned)p->flat, (unsigned)p->source);
        for (int v = 0; v < p->n && v < REMASTER_PRIM_VERTICES; v++) fprintf(f, " %d,%d,%d", p->v[v].x, p->v[v].y, p->v[v].z);
        fprintf(f, "\n");
    }
}
unsigned remaster_live_frames(const remaster_live *r) { return r->frames; }

/* ---- Piece 2: the blend check (F117_BLEND_CHECK=1, docs/gpu-compositor.md) ---- */

remaster_frame_copy *remaster_frame_copy_new(void) { return (remaster_frame_copy *)calloc(1, sizeof(remaster_frame_copy)); }
void remaster_frame_copy_free(remaster_frame_copy *c) { if (c) { remaster_prim_free(c->prim); free(c); } }

int remaster_live_done_clone(const remaster_live *r, remaster_frame_copy *out)
{
    if (!r || !out || !r->have_done) return 0;
    remaster_frame_settle((remaster_frame *)&r->done, NULL, 1);
    if (out->cap < r->done.n) {        /* half as much again (F117_EXACT_GROW=1: exactly the count, the first version): late in a long flight the scene grows nearly every step, and an exact growth moved the whole copy each time */
        const size_t cap = s2_grow_cap(r->done.n);
        remaster_prim *q = remaster_prim_realloc(out->prim, cap);
        if (!q) return 0;
        out->prim = q; out->cap = cap;
    }
    memcpy(out->prim, r->done.prim, r->done.n * sizeof *out->prim);
    out->n = r->done.n;
    memcpy(out->origin, r->done_origin, sizeof out->origin);
    memcpy(out->band, r->done_band, sizeof out->band); out->have_band = r->done_have_band; memcpy(out->window, r->done_window, sizeof out->window);
    out->complete = r->done_complete; out->hud_at = r->done_hud_at;
    memcpy(out->cam, r->done_cam, sizeof out->cam); out->have_cam = r->done_have_cam;
    memcpy(out->eye, r->done_eye, sizeof out->eye); out->height = r->done_height; out->forward = r->done_forward;
    out->projectiles = r->done_projectiles;
    return 1;
}

/* Part B Stage 2: like remaster_live_done_clone, but the done frame's primitive buffer is handed over to `out` and `out`'s old buffer takes its place: no copy. For an instance that
 * nobody else reads (the scene copies'); its next copy rebuilds the frame, and its done frame is empty until then. */
int remaster_live_done_take(remaster_live *r, remaster_frame_copy *out)
{
    if (!r || !out || !r->have_done) return 0;
    remaster_frame_settle((remaster_frame *)&r->done, NULL, 1);
    remaster_prim *tp = out->prim; const size_t tc = out->cap;
    out->prim = r->done.prim; out->cap = r->done.cap; out->n = r->done.n;
    r->done.prim = tp; r->done.cap = tc; remaster_frame_clear(&r->done); r->have_done = 0;
    memcpy(out->origin, r->done_origin, sizeof out->origin);
    memcpy(out->band, r->done_band, sizeof out->band); out->have_band = r->done_have_band; memcpy(out->window, r->done_window, sizeof out->window);
    out->complete = r->done_complete; out->hud_at = r->done_hud_at;
    memcpy(out->cam, r->done_cam, sizeof out->cam); out->have_cam = r->done_have_cam;
    memcpy(out->eye, r->done_eye, sizeof out->eye); out->height = r->done_height; out->forward = r->done_forward;
    out->projectiles = r->done_projectiles;
    return 1;
}

/* ---- Part B Stage 2: a picture's scene from two step scenes (F117_STAGE2; docs/gpu-compositor.md) ----------------------------------------------------------
 * The scene of an in-between picture is the blend of the scenes of the two game steps it lies between, not a render copy at its own t. The blend takes the primitives of the
 * nearer step in their own order (painter order and the HUD split are kept) and moves each one's vertices towards its partner in the other step, paired by (kind, vertex count,
 * model, face, colour word) and, among several of the same key, the unused one whose first vertex is nearest on the screen; a primitive with no partner is drawn as the nearer step
 * has it. The band state is blended by band_blend (the camera height, and the pitch and roll on the shortest arc). Origin, window and the rest come from the nearer step. */
static double blend_pos(const remaster_prim *p, int axis);
typedef struct { uint64_t key; uint32_t i; } stage2_key;
static int g_stage2_mesh_key;
static uint64_t stage2_pkey(const remaster_prim *p)
{
    uint64_t h = 1469598103934665603ull;
#define MIX2(x) do { h ^= (uint64_t)(x); h *= 1099511628211ull; } while (0)
    MIX2(p->kind); MIX2(p->n); MIX2(p->model); MIX2(p->face); MIX2(p->colour_word);
    if (p->owner == 0xFFFFF7FDu) { MIX2(p->owner); MIX2(p->mesh_item); }
    if (g_stage2_mesh_key) MIX2(p->mesh_item);
#undef MIX2
    return h;
}
static int stage2_cmp(const void *x, const void *y)
{
    const stage2_key *a = (const stage2_key *)x, *b = (const stage2_key *)y;
    if (a->key != b->key) return a->key < b->key ? -1 : 1;
    return a->i < b->i ? -1 : a->i > b->i;
}
#define STAGE2_WINDOW 12              /* the k-th primitive of a key in one step is paired with the best unused one among the k-th +- this many of the same key in the other */
#define STAGE2_MAX_MOVE 96.0          /* game pixels: a pair any of whose vertices would move farther than this between two steps is not a pair (it would draw as a sliver across the picture) */

static double stage2_move(const remaster_prim *p, const remaster_prim *q)
{
    double worst = 0.0;
    for (int v = 0; v < p->n && v < q->n; v++) {         /* every vertex, on the screen; vertices behind the near plane are clamped, as blend_pos does */
        const double z1 = p->v[v].z > 65536 ? (double)p->v[v].z : 65536.0, z2 = q->v[v].z > 65536 ? (double)q->v[v].z : 65536.0;
        const double dx = 256.0 * ((double)p->v[v].x / z1 - (double)q->v[v].x / z2), dy = 256.0 * ((double)p->v[v].y / z1 - (double)q->v[v].y / z2);
        const double d = dx * dx + dy * dy;
        if (d > worst) worst = d;
    }
    return worst;
}

struct remaster_stage2_pairs { int *ab, *ba; size_t na, nb, cap_a, cap_b;
    stage2_key *nk, *fk, *tmp; size_t cap_nk, cap_fk, cap_tmp;
    uint64_t gen;
    int ncls, have_delta; double cls[8], delta[8][3]; unsigned cnt[8];   /* reprojection: the camera's travel from step a to step b in each depth scale's units (median over paired primitives) */ };
remaster_stage2_pairs *remaster_stage2_pairs_new(void) { return (remaster_stage2_pairs *)calloc(1, sizeof(remaster_stage2_pairs)); }
void remaster_stage2_pairs_free(remaster_stage2_pairs *p) { if (p) { free(p->ab); free(p->ba); free(p->nk); free(p->fk); free(p->tmp); free(p); } }

/* The pairing on helper threads (17 November 2026). The pairing thread had 41 ms of work at the end of the late flight (keys 3, two qsorts 12, matching 27) and the pictures of a step waited for it.
 * Every part has an order-independent form with the serial result exactly: the keys of each primitive are independent; the sort is by (key, index), a total order, so chunks sorted on
 * their own and merged give the same array; the matching works inside one key group at a time and a group reads and writes only its own entries of ab and ba, so the groups can be
 * split into ranges at group boundaries. F117_STAGE2_PAIR_SERIAL=1 runs the serial reference; F117_STAGE2_PAIR_CHECK=1 runs both every pairing and compares ab and ba byte for byte. */
static void (*g_s2_prun)(void (*)(void *, int), void *, int);
static int g_s2_pparts;
void remaster_live_set_stage2_pair_parallel(void (*run)(void (*)(void *, int), void *, int), int parts) { g_s2_prun = run; g_s2_pparts = parts; }

typedef struct {
    const remaster_frame_copy *a, *b;
    stage2_key *nk, *fk, *tmp;
    int *ab, *ba;
    int parts;                                      /* jobs of one dispatch (at most 8) */
    size_t start[9];                                /* the matching ranges' first entries of nk, on group boundaries */
} pair_job;

static void pair_keys_part(void *vj, int part)
{
    pair_job *j = (pair_job *)vj;
    const size_t na = j->a->n, nb = j->b->n;
    const size_t a0 = na * (size_t)part / (size_t)j->parts, a1 = na * (size_t)(part + 1) / (size_t)j->parts;
    const size_t b0 = nb * (size_t)part / (size_t)j->parts, b1 = nb * (size_t)(part + 1) / (size_t)j->parts;
    for (size_t i = a0; i < a1; i++) { j->nk[i].key = stage2_pkey(&j->a->prim[i]); j->nk[i].i = (uint32_t)i; j->ab[i] = -1; }
    for (size_t i = b0; i < b1; i++) { j->fk[i].key = stage2_pkey(&j->b->prim[i]); j->fk[i].i = (uint32_t)i; j->ba[i] = -1; }
}

/* sort jobs: parts/2 chunks of nk, then parts/2 chunks of fk */
static void pair_sort_part(void *vj, int job)
{
    pair_job *j = (pair_job *)vj;
    const int half = j->parts / 2;
    stage2_key *arr = job < half ? j->nk : j->fk;
    const size_t n = job < half ? j->a->n : j->b->n;
    const int c = job < half ? job : job - half;
    const size_t from = n * (size_t)c / (size_t)half, to = n * (size_t)(c + 1) / (size_t)half;
    qsort(arr + from, to - from, sizeof *arr, stage2_cmp);
}

static void pair_merge2(const stage2_key *s, size_t a0, size_t a1, size_t b0, size_t b1, stage2_key *d)
{
    size_t i = a0, k = b0, o = a0;
    while (i < a1 && k < b1) d[o++] = stage2_cmp(&s[i], &s[k]) <= 0 ? s[i++] : s[k++];
    while (i < a1) d[o++] = s[i++];
    while (k < b1) d[o++] = s[k++];
}

/* the sorted chunks (half of them) merged into one sorted array, through a scratch array of the same size */
static int pair_merge_chunks(stage2_key *arr, size_t n, int chunks)
{
    if (chunks <= 1) return 1;
    stage2_key *tmp = (stage2_key *)malloc((n ? n : 1) * sizeof *tmp);
    if (!tmp) return 0;
    size_t bounds[9];
    for (int c = 0; c <= chunks; c++) bounds[c] = n * (size_t)c / (size_t)chunks;
    stage2_key *src = arr, *dst = tmp;
    int runs = chunks;
    while (runs > 1) {
        int out = 0;
        size_t nb[9];
        for (int c = 0; c < runs; c += 2) {
            if (c + 1 < runs) { pair_merge2(src, bounds[c], bounds[c + 1], bounds[c + 1], bounds[c + 2], dst); nb[out++] = bounds[c]; }
            else { memcpy(dst + bounds[c], src + bounds[c], (bounds[c + 1] - bounds[c]) * sizeof *dst); nb[out++] = bounds[c]; }
        }
        nb[out] = n;
        for (int c = 0; c <= out; c++) bounds[c] = nb[c];
        runs = out;
        stage2_key *t = src; src = dst; dst = t;
    }
    if (src != arr) memcpy(arr, src, n * sizeof *arr);
    free(tmp);
    return 1;
}

/* the matching of the key groups that start in nk[ns0, ns1): the same loop as the serial one, with fi found by a search */
static void pair_match_range(const remaster_frame_copy *a, const remaster_frame_copy *b, const stage2_key *nk, const stage2_key *fk, int *ab, int *ba, size_t ns0, size_t ns1)
{
    if (ns0 >= ns1) return;
    size_t lo = 0, hi = b->n;                       /* the first entry of fk whose key is not below nk[ns0].key */
    while (lo < hi) { const size_t mid = lo + (hi - lo) / 2; if (fk[mid].key < nk[ns0].key) lo = mid + 1; else hi = mid; }
    size_t fi = lo;
    for (size_t ns = ns0; ns < ns1;) {
        size_t ne = ns;
        while (ne < a->n && nk[ne].key == nk[ns].key) ne++;
        while (fi < b->n && fk[fi].key < nk[ns].key) fi++;
        size_t fs = fi, fe = fi;
        while (fe < b->n && fk[fe].key == nk[ns].key) fe++;
        const long fn = (long)(fe - fs);
        for (size_t q = ns; q < ne && fn > 0; q++) {
            const remaster_prim *p = &a->prim[nk[q].i];
            long best = -1; double bd = 1e300;
            const long centre = (long)(q - ns) < fn ? (long)(q - ns) : fn - 1;
            for (long d = -STAGE2_WINDOW; d <= STAGE2_WINDOW; d++) {
                const long j = centre + d;
                if (j < 0 || j >= fn) continue;
                const uint32_t fj = fk[fs + (size_t)j].i;
                const remaster_prim *c = &b->prim[fj];
                if (ba[fj] >= 0 || (c->inv_depth_scale != p->inv_depth_scale && p->owner != 0xFFFFF7FDu)) continue;
                const double mv = stage2_move(p, c);
                if (mv <= STAGE2_MAX_MOVE * STAGE2_MAX_MOVE && mv < bd) { bd = mv; best = (long)fj; }
            }
            if (best >= 0) { ba[best] = (int)nk[q].i; ab[nk[q].i] = (int)best; }
        }
        ns = ne;
    }
}

static void pair_match_part(void *vj, int part)
{
    pair_job *j = (pair_job *)vj;
    pair_match_range(j->a, j->b, j->nk, j->fk, j->ab, j->ba, j->start[part], j->start[part + 1]);
}

static void pair_radix_sort(stage2_key *arr, stage2_key *tmp, size_t n)
{
    if (n <= 1) return;
    if (n <= 64) { qsort(arr, n, sizeof *arr, stage2_cmp); return; }
    uint64_t diff = 0;
    const uint64_t k0 = arr[0].key;
    for (size_t i = 1; i < n; i++) diff |= arr[i].key ^ k0;
    if (!diff) return;
    stage2_key *src = arr, *dst = tmp;
    for (int shift = 0; shift < 64; shift += 8) {
        if (((diff >> shift) & 0xFFu) == 0) continue;
        size_t cnt[256] = { 0 };
        for (size_t i = 0; i < n; i++) cnt[(src[i].key >> shift) & 0xFFu]++;
        size_t off = 0;
        for (int b = 0; b < 256; b++) { const size_t c = cnt[b]; cnt[b] = off; off += c; }
        for (size_t i = 0; i < n; i++) {
            const unsigned d = (unsigned)((src[i].key >> shift) & 0xFFu);
            dst[cnt[d]++] = src[i];
        }
        stage2_key *sw = src; src = dst; dst = sw;
    }
    if (src != arr) memcpy(arr, src, n * sizeof *arr);
}
static void pair_radix_part(void *vj, int part)
{
    pair_job *j = (pair_job *)vj;
    if (part == 0) pair_radix_sort(j->nk, j->tmp, j->a->n);
    else pair_radix_sort(j->fk, j->tmp + j->a->n, j->b->n);
}

/* The pairing of the primitives of step scene a with those of step scene b, made once per interval: ab[i] is the primitive of b that a's i-th moves towards (-1: none), ba[j] the inverse.
 * Same key, the k-th of its key in one step with the best unused among the k-th +- STAGE2_WINDOW of the other, refused when a vertex would move more than STAGE2_MAX_MOVE game pixels. */
static int stage2_pair_run(remaster_stage2_pairs *pr, int *ab, int *ba, const remaster_frame_copy *a, const remaster_frame_copy *b, int parallel, double *t_keys, double *t_sort, double *t_match)
{
    static int radix_on = -1;
    if (radix_on < 0) { const char *e = getenv("F117_STAGE2_PAIR_RADIX"); radix_on = !(e && atoi(e) == 0); }
    stage2_key *nk = NULL, *fk = NULL, *tmp = NULL;
    if (pr) {
        if (pr->cap_nk < a->n) { stage2_key *q = (stage2_key *)realloc(pr->nk, a->n * sizeof *q); if (!q) return 0; pr->nk = q; pr->cap_nk = a->n; }
        if (pr->cap_fk < b->n) { stage2_key *q = (stage2_key *)realloc(pr->fk, b->n * sizeof *q); if (!q) return 0; pr->fk = q; pr->cap_fk = b->n; }
        if (radix_on && pr->cap_tmp < a->n + b->n) { stage2_key *q = (stage2_key *)realloc(pr->tmp, (a->n + b->n) * sizeof *q); if (!q) return 0; pr->tmp = q; pr->cap_tmp = a->n + b->n; }
        nk = pr->nk; fk = pr->fk; tmp = pr->tmp;
    } else {
        fk = (stage2_key *)malloc(b->n * sizeof *fk); nk = (stage2_key *)malloc(a->n * sizeof *nk);
        if (radix_on) tmp = (stage2_key *)malloc((a->n + b->n) * sizeof *tmp);
        if (!fk || !nk || (radix_on && !tmp)) { free(fk); free(nk); free(tmp); return 0; }
    }
    pair_job job; memset(&job, 0, sizeof job);
    job.a = a; job.b = b; job.nk = nk; job.fk = fk; job.tmp = tmp; job.ab = ab; job.ba = ba;
    const int par = parallel && g_s2_prun && g_s2_pparts >= 2 && a->n >= 2048 && b->n >= 2048;
    job.parts = par ? (g_s2_pparts > 8 ? 8 : g_s2_pparts) & ~1 : 1;       /* an even number of jobs (the sort splits them between the two arrays) */
    if (job.parts < 2) job.parts = 1;
    const double t0 = now_ms();
    if (job.parts > 1) g_s2_prun(pair_keys_part, &job, job.parts); else pair_keys_part(&job, 0);
    const double t1 = now_ms();
    if (radix_on) {
        if (job.parts > 1) g_s2_prun(pair_radix_part, &job, 2);
        else { pair_radix_sort(nk, tmp, a->n); pair_radix_sort(fk, tmp + a->n, b->n); }
    } else if (job.parts > 1) {
        g_s2_prun(pair_sort_part, &job, job.parts);
        if (!pair_merge_chunks(nk, a->n, job.parts / 2) || !pair_merge_chunks(fk, b->n, job.parts / 2)) { if (!pr) { free(fk); free(nk); free(tmp); } return 0; }
    } else {
        qsort(fk, b->n, sizeof *fk, stage2_cmp);
        qsort(nk, a->n, sizeof *nk, stage2_cmp);
    }
    const double t2 = now_ms();
    if (job.parts > 1) {
        job.start[0] = 0;
        for (int c = 1; c < job.parts; c++) {
            size_t s = a->n * (size_t)c / (size_t)job.parts;
            if (s < job.start[c - 1]) s = job.start[c - 1];
            while (s > 0 && s < a->n && nk[s].key == nk[s - 1].key) s++;       /* on a group boundary */
            job.start[c] = s;
        }
        job.start[job.parts] = a->n;
        g_s2_prun(pair_match_part, &job, job.parts);
    } else pair_match_range(a, b, nk, fk, ab, ba, 0, a->n);
    const double t3 = now_ms();
    if (!pr) { free(fk); free(nk); free(tmp); }
    *t_keys += t1 - t0; *t_sort += t2 - t1; *t_match += t3 - t2;
    return 1;
}

/* ---- Stage 2 reprojection (F117_STAGE2_REPROJECT=1, R45) ----------------------------------------------------------------------------------------------------
 * The game's view matrix at DS:7B28 (element [3 world + axis], 16384 = 1) is M = R diag(1, ys, 1), R = diag(1, -1, -1) Ry(heading) Rx(pitch) Rz(roll) with the angles at
 * DS:2DEE..2DF2 (65536 a turn) and ys about 0.75 (fitted on 714 matrices of the owner's runway bank, worst element 0.0009), and a camera-space vertex is v = M^T w.
 * The rerun copy at t moves each angle and the position linearly (rerun.c nudge). So a primitive that does not move in the world is drawn at t by taking it back to
 * world directions with its own step's camera, w = R S^-1 v, moving it by the camera's travel (t of the way), and forward with the camera at t, v' = S_t R_t^T w:
 * no partner needed. The travel per depth scale is the median of w_a - w_b over the paired primitives (wrong partners do not move a median). A paired primitive whose
 * own w_a - w_b disagrees with it moves in the world (an aircraft, a weapon): its world places are blended. HUD and flat overlays keep the screen blend. */
typedef struct { double R[3][3], s[3]; } s2_cam;
static int g_s2_reproj = -1;
static void s2_mat_rot(int axis, double a, double o[3][3])
{
    const double c = cos(a), sn = sin(a);
    memset(o, 0, 9 * sizeof(double));
    if (axis == 0) { o[0][0] = 1; o[1][1] = c; o[1][2] = -sn; o[2][1] = sn; o[2][2] = c; }
    else if (axis == 1) { o[0][0] = c; o[0][2] = sn; o[1][1] = 1; o[2][0] = -sn; o[2][2] = c; }
    else { o[0][0] = c; o[0][1] = -sn; o[1][0] = sn; o[1][1] = c; o[2][2] = 1; }
}
static void s2_mat_mul(const double x[3][3], const double y[3][3], double o[3][3])
{
    double r[3][3];
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) r[i][j] = x[i][0] * y[0][j] + x[i][1] * y[1][j] + x[i][2] * y[2][j];
    memcpy(o, r, sizeof r);
}
static double s2_col(const int16_t c[12], int axis)
{
    return sqrt((double)c[axis] * c[axis] + (double)c[3 + axis] * c[3 + axis] + (double)c[6 + axis] * c[6 + axis]) / 16384.0;
}
/* The camera of copy a moved t of the way to copy b's, as the rerun moves the angles (each by its own signed difference). */
static void s2_cam_at(const int16_t a[12], const int16_t b[12], double t, s2_cam *o)
{
    double ang[3];
    for (int k = 0; k < 3; k++) {
        const int16_t d = (int16_t)(uint16_t)((uint16_t)b[9 + k] - (uint16_t)a[9 + k]);
        const double x = d * t;                       /* as rerun.c lerp_i moves the copy's angles: whole units, halves away from zero */
        ang[k] = ((double)(uint16_t)a[9 + k] + (double)(int32_t)(x < 0 ? x - 0.5 : x + 0.5)) * (6.283185307179586 / 65536.0);
    }
    double ry[3][3], rx[3][3], rz[3][3], m[3][3];
    s2_mat_rot(1, ang[0], ry); s2_mat_rot(0, ang[1], rx); s2_mat_rot(2, ang[2], rz);
    s2_mat_mul(ry, rx, m); s2_mat_mul(m, rz, m);
    for (int j = 0; j < 3; j++) { o->R[0][j] = m[0][j]; o->R[1][j] = -m[1][j]; o->R[2][j] = -m[2][j]; }
    const double za = s2_col(a, 2), zb = s2_col(b, 2);
    o->s[0] = 1.0;
    o->s[1] = s2_col(a, 1) + t * (s2_col(b, 1) - s2_col(a, 1));
    /* Normal mode keeps exact unit z-scale; compact mode ([294B] != 0) doubles
     * column 2 in vgame_model_matrix so screen projections halve cleanly. */
    o->s[2] = fabs(za - 1.0) > 0.05 || fabs(zb - 1.0) > 0.05 ? za + t * (zb - za) : 1.0;
}
static void s2_to_world(const s2_cam *c, const remaster_v3 *v, double w[3])
{
    const double u[3] = { v->x / c->s[0], v->y / c->s[1], v->z / c->s[2] };
    for (int i = 0; i < 3; i++) w[i] = c->R[i][0] * u[0] + c->R[i][1] * u[1] + c->R[i][2] * u[2];
}
static inline int32_t s2_clamp32(double x)
{
    if (x >= 2147483000.0) return 2147483000;
    if (x <= -2147483000.0) return -2147483000;
    const int32_t t = (int32_t)x;
    const double f = x - (double)t;
    return f >= 0.5 ? t + 1 : f <= -0.5 ? t - 1 : t;
}
static void s2_to_view(const s2_cam *c, const double w[3], remaster_v3 *v)
{
    v->x = s2_clamp32(c->s[0] * (c->R[0][0] * w[0] + c->R[1][0] * w[1] + c->R[2][0] * w[2]));
    v->y = s2_clamp32(c->s[1] * (c->R[0][1] * w[0] + c->R[1][1] * w[1] + c->R[2][1] * w[2]));
    v->z = s2_clamp32(c->s[2] * (c->R[0][2] * w[0] + c->R[1][2] * w[1] + c->R[2][2] * w[2]));
}
static int s2_reprojectable(const remaster_frame_copy *f, size_t i)
{
    const remaster_prim *p = &f->prim[i];
    if ((f->hud_at >= 0 && (long)i >= f->hud_at) || p->owner >= 0xFFFFF000u || p->n < 1) return 0;
    /* a primitive with a vertex near or behind the near plane keeps the screen blend: the game clipped it at its own step's near plane, and that
     * edge moved with another camera opens a gap at the picture's edge (the ground in the left margin went blue in the owner's bank, 20 Nov) */
    static double near_limit = -1;
    if (near_limit < 0) { const char *e = getenv("F117_STAGE2_REPROJECT_NEAR"); near_limit = e ? atof(e) : 4.0; }
    for (int v = 0; v < p->n; v++) if (p->v[v].z < near_limit * 65536.0) return 0;
    return 1;
}
static int s2_cls_find(const remaster_stage2_pairs *pr, double scale)
{
    for (int k = 0; k < pr->ncls; k++) if (pr->cls[k] == scale) return k;
    return -1;
}
/* The camera's travel in a depth scale's units: measured when that scale had enough paired samples; otherwise the nearest measured scale's travel times the ratio of the
 * scales (a primitive's units are world units times its scale, as the target view's shift is). The travel sampling takes about 4,096 primitives, so a scale with few
 * primitives (a parked jet's 31 faces at scale 128) was dropped and the jet fell back to the screen blend, sliding against the ground when the scene was late (owner,
 * 21 Nov: the parked jets near the tower jitter during takeoff in menus 2 and 3). F117_STAGE2_TRAVEL_SCALE=0: no derived travel (the first version). Returns 0: none. */
static int s2_cls_delta(const remaster_stage2_pairs *pr, double scale, double out[3])
{
    const int c = s2_cls_find(pr, scale);
    if (c >= 0) { for (int x = 0; x < 3; x++) out[x] = pr->delta[c][x]; return 1; }
    static int derive = -1;
    if (derive < 0) { const char *e = getenv("F117_STAGE2_TRAVEL_SCALE"); derive = !(e && atoi(e) == 0); }
    if (!derive) return 0;
    /* the nearest measured scale: 16, 64 and 128 measured agree with the ratio within 0.3% along the travel (runway takeoff, 21 Nov), while scale 1 (the
     * game's own drawing, a mix) does not, so it is used only when nothing else was measured. (Tried 21 Nov: preferring a scale with 32 or more samples over
     * a scale's own few: the parked jet's faces were judged moving in 38 to 43 live pictures a run instead of 0 to 2; a measured scale keeps its own.) */
    int best = -1; double bd = 0;
    for (int k = 0; k < pr->ncls; k++) {
        if (!(pr->cls[k] > 0)) continue;
        const double d = fabs(log(scale / pr->cls[k])) + (pr->cls[k] == 1.0 ? 1e6 : 0.0);
        if (best < 0 || d < bd) { best = k; bd = d; }
    }
    if (best < 0) return 0;
    const double f = scale / pr->cls[best];
    for (int x = 0; x < 3; x++) out[x] = pr->delta[best][x] * f;
    return 1;
}
static int s2_dcmp(const void *x, const void *y) { const double a = *(const double *)x, b = *(const double *)y; return a < b ? -1 : a > b; }
/* The camera's travel a to b per depth scale: the median of w_a - w_b over paired, reprojectable primitives in front of both cameras. */
static void s2_travel(remaster_stage2_pairs *pr, const remaster_frame_copy *a, const remaster_frame_copy *b)
{
    pr->have_delta = 0; pr->ncls = 0;
    if (!a->have_cam || !b->have_cam) return;
    s2_cam ca, cb;
    s2_cam_at(a->cam, a->cam, 0.0, &ca); s2_cam_at(b->cam, b->cam, 0.0, &cb);
    double *d = (double *)malloc(a->n * 3 * sizeof *d);
    unsigned char *k = (unsigned char *)malloc(a->n);
    if (!d || !k) { free(d); free(k); return; }
    size_t n = 0;
    const size_t stride = a->n > 4096 ? a->n / 4096 : 1;     /* a median needs a few thousand samples, not all (the pairing thread has a deadline) */
    for (size_t i = 0; i < a->n; i += stride) {
        const int j = pr->ab[i];
        if (j < 0 || !s2_reprojectable(a, i) || !s2_reprojectable(b, (size_t)j)) continue;
        const remaster_prim *p = &a->prim[i], *q = &b->prim[j];
        if (p->v[0].z <= 65536 || q->v[0].z <= 65536) continue;
        const double sc = p->inv_depth_scale > 0 ? p->inv_depth_scale : 1.0;
        int c = s2_cls_find(pr, sc);
        if (c < 0) { if (pr->ncls >= 8) continue; c = pr->ncls++; pr->cls[c] = sc; }
        double wa[3], wb[3];
        s2_to_world(&ca, &p->v[0], wa); s2_to_world(&cb, &q->v[0], wb);
        for (int x = 0; x < 3; x++) d[3 * n + x] = wa[x] - wb[x];
        k[n++] = (unsigned char)c;
    }
    double *col = (double *)malloc((n ? n : 1) * sizeof *col);
    int good = 0;
    for (int c = 0; c < pr->ncls && col; c++) {
        size_t m = 0;
        for (int x = 0; x < 3; x++) {
            m = 0;
            for (size_t i = 0; i < n; i++) if (k[i] == c) col[m++] = d[3 * i + x];
            if (m < 8) break;
            qsort(col, m, sizeof *col, s2_dcmp);
            pr->delta[c][x] = col[m / 2];
        }
        pr->cnt[c] = (unsigned)m;
        if (m < 8) pr->cls[c] = -1.0; else good++;      /* too few to trust: derived from another scale (s2_cls_delta) */
    }
    {   /* F117_STAGE2_PATH_LOG: the measured travel of each good scale against the best-sampled one's, scaled by the ratio of the scales (1 when the travel is one motion in every scale) */
        static int lg = -1; if (lg < 0) lg = getenv("F117_STAGE2_PATH_LOG") != NULL;
        if (lg && good > 1) {
            int best = -1; for (int c = 0; c < pr->ncls; c++) if (pr->cls[c] > 1.0 && (best < 0 || pr->cnt[c] > pr->cnt[best])) best = c;
            if (best >= 0) fprintf(stderr, "[s2-travel] best scale %g (%u)", pr->cls[best], pr->cnt[best]);
            for (int c = 0; best >= 0 && c < pr->ncls; c++) if (c != best && pr->cls[c] > 0) {
                const double f = pr->cls[c] / pr->cls[best];
                fprintf(stderr, " | scale %g (%u): %.1f %.1f %.1f predicted %.1f %.1f %.1f", pr->cls[c], pr->cnt[c], pr->delta[c][0], pr->delta[c][1], pr->delta[c][2], pr->delta[best][0] * f, pr->delta[best][1] * f, pr->delta[best][2] * f);
            }
            if (best >= 0) fputc(10, stderr);
        }
    }
    pr->have_delta = good > 0;
    free(col); free(d); free(k);
}

int remaster_stage2_pair(remaster_stage2_pairs *pr, const remaster_frame_copy *a, const remaster_frame_copy *b)
{
    /* Experimental: keep repeated lights on their own mesh edges rather than the nearest identical-looking edge. Read before helpers start. */
    static int mesh_key_init;
    if (!mesh_key_init) { const char *e = getenv("F117_STAGE2_MESH_KEY"); g_stage2_mesh_key = e && atoi(e) != 0; mesh_key_init = 1; }
    if (!pr || !a || !b || !a->n || !b->n) return 0;
    if (pr->cap_a < a->n) { int *q = (int *)realloc(pr->ab, a->n * sizeof *q); if (!q) return 0; pr->ab = q; pr->cap_a = a->n; }
    if (pr->cap_b < b->n) { int *q = (int *)realloc(pr->ba, b->n * sizeof *q); if (!q) return 0; pr->ba = q; pr->cap_b = b->n; }
    static uint64_t s2_pair_gen;
    pr->gen = ++s2_pair_gen;
    pr->na = a->n; pr->nb = b->n;
    static int mode = -1;                           /* 0 parallel, 1 serial, 2 parallel and checked against serial */
    if (mode < 0) mode = getenv("F117_STAGE2_PAIR_SERIAL") ? 1 : getenv("F117_STAGE2_PAIR_CHECK") ? 2 : 0;
    double tk = 0, ts = 0, tm = 0;
    if (!stage2_pair_run(pr, pr->ab, pr->ba, a, b, mode != 1, &tk, &ts, &tm)) return 0;
    if (mode == 2) {
        static unsigned n, bad;
        int *ab2 = (int *)malloc(a->n * sizeof *ab2), *ba2 = (int *)malloc(b->n * sizeof *ba2);
        double x = 0, y = 0, z = 0;
        if (ab2 && ba2 && stage2_pair_run(NULL, ab2, ba2, a, b, 0, &x, &y, &z)) {
            const int same = !memcmp(ab2, pr->ab, a->n * sizeof *ab2) && !memcmp(ba2, pr->ba, b->n * sizeof *ba2);
            n++; if (!same) bad++;
            if (!same && bad < 4) fprintf(stderr, "[pair-check] the parallel pairing differs from the serial one (pairing %u, %zu and %zu primitives)\n", n, a->n, b->n);
            if (n % 20 == 0) fprintf(stderr, "[pair-check] %u pairings checked, %u differ\n", n, bad);
        }
        free(ab2); free(ba2);
    }
    {   /* F117_STAGE2_PAIR_TIMING (diagnostic): the parts of a pairing, mean of each 20 */
        static int on = -1; static double sk, ss, sm; static unsigned n;
        if (on < 0) on = getenv("F117_STAGE2_PAIR_TIMING") != NULL;
        if (on) { sk += tk; ss += ts; sm += tm; if (++n % 20 == 0) fprintf(stderr, "[pair-timing] mean of %u: keys %.2f ms, sorts %.2f, matching %.2f (%zu and %zu primitives)\n", n, sk / n, ss / n, sm / n, a->n, b->n); }
    }
    if (g_s2_reproj < 0) { const char *e = getenv("F117_STAGE2_REPROJECT"); g_s2_reproj = e && atoi(e) != 0; }
    if (g_s2_reproj) s2_travel(pr, a, b); else pr->have_delta = 0;
    return 1;
}

typedef struct { const remaster_frame_copy *nr, *fr; const int *match; double wf; remaster_prim *out; int parts;
    int reproj, near_is_a; double off; s2_cam cn, cf, ct; const remaster_stage2_pairs *pr;
    int have_view, view_static; double view_matrix[3][3], view_shift[3];
    const uint8_t *obj_moving;           /* per primitive of the nearer step: its object's still (0) or moving (1) decision, 255 none (s2_rigid_objects); NULL: per face */
    struct { size_t proj_min; uint32_t max_serial; uint32_t proj_owner[RERUN_PROJECTILE_COUNT]; unsigned proj_has; } part_stat[16];
} stage2_blend_job;
static void (*g_s2_run)(void (*)(void *, int), void *, int);
static int g_s2_parts;
void remaster_live_set_stage2_parallel(void (*run)(void (*)(void *, int), void *, int), int parts) { g_s2_run = run; g_s2_parts = parts; }
/* The blend runs on the display loop's thread while the scene copy (native batch, commit) may run on the copy thread: each needs a pool of its own. Same parts as the stage 2 pool. */
static void (*g_blend_run)(void (*)(void *, int), void *, int);
void remaster_live_set_blend_parallel(void (*run)(void (*)(void *, int), void *, int)) { g_blend_run = run; }

/* ---- The far scenery's native placements on helper threads (F117_FAR_PAR). remaster_live_native places one object at a time: it patches the pose into the machine's memory,
 * lets the scene reader build the primitives, and restores the memory. Here the same steps run on private copies: each helper has its own scene (mesh cache), its own copy of
 * the pose segment (taken once per batch; the template patch and its restore touch only that copy) and its own frame, for a contiguous range of the picks. The merge (commit)
 * is in pick order on the calling thread and gives every object the number the serial path would have: the scene's next number. A pick the helper cannot make exactly as
 * native would (no template yet, a stale one, the scene reader refusing) is left to the serial path, which also keeps its counters. */
typedef struct { uint32_t first, n, serial; uint8_t part, took, incomplete, tmpl, darken; uint32_t move[3]; float ox, oy, oz, scale; double bound; } nat_rec;     /* bound: remaster_near_bound of its primitives, taken where they are made (at the commit it was read back from another thread's memory, R192); move: added to every vertex at the commit (the primitives are another object's, far_memo); took: 0 serial, 1 culled, 2 drawn, 3 GPU-instanced */
typedef struct { uint32_t first_vtx[96], nvtx[96];  uint32_t n; } far_tmpl_table;
static F117_TLS far_tmpl_table g_ftmpl;
static int g_far_instances; /* set once before copy workers start */
void remaster_live_far_instances(int enabled) { g_far_instances = enabled; }
/* R181: the same model drawn many times under one camera. A batch draws a model at a place as its vertices turned by the camera (the same for every object of that model) plus the
 * object's own translation, and which of its faces show follows from the sign of each face plane at the eye. So two objects of one model, version, scale and darkening whose
 * planes have the same signs give the same primitives, moved by the difference of their translations, in the 32-bit sums they are made with. Each helper
 * keeps the first of each kind it meets in a batch; the later ones only name it (nat_rec.first, move) and are made while the commit copies them. Central Europe draws 23,000 of one
 * village model a picture, 876,000 primitives in all. F117_FAR_MEMO=0 turns it off; F117_FAR_MEMO_CHECK=1 draws each again and compares. */
enum { MEMO_PLANES = 256, MEMO_MODELS = 512, MEMO_KINDS = 8192 };
typedef struct { uint32_t gen; uint16_t t, lod, depth; int16_t nplanes; int32_t plane[MEMO_PLANES][4]; } memo_model;
typedef struct { uint16_t t, lod; uint8_t shrink, level, darken, ground; uint64_t sign[MEMO_PLANES / 64]; } memo_key;
typedef struct { uint32_t gen, first, n; uint32_t at[3]; memo_key key; uint8_t incomplete; double bound; } memo_kind;
typedef struct { uint32_t gen, kinds; memo_model model[MEMO_MODELS]; memo_kind kind[MEMO_KINDS]; } far_memo;
typedef struct { remaster_scene *scene; remaster_frame *frame; uint8_t *ds; ring_correction corr[4]; far_memo *memo; } nat_worker;
static F117_TLS nat_worker *g_nw_tls;
static int g_nat_parts;                  /* the batch's parts (the copy's pool, up to 16): the picks are merged in pick order, so the count does not change the output */
void remaster_live_set_batch_parts(int parts) { g_nat_parts = parts > 16 ? 16 : parts; }
static F117_TLS nat_rec *g_nrec; static F117_TLS size_t g_nrec_cap;
/* decline reasons (diagnostic): 0 bank range, 1 no template, 2 template parts<0, 3 matrix differs, 4 light differs, 5 refused */
unsigned g_decl[6];
typedef struct { remaster_live *r; const machine_t *m; const rerun_native *spec; const unsigned char *elig; size_t n; int parts; int refresh_matrix, range_cull; size_t ds_at; atom_int next; int append; void (*first)(void *); void *first_arg; nat_worker *nw; nat_rec *nrec; const far_tmpl_table *ftmpl; int memo; unsigned char *took; } nat_job;
#define NAT_CHUNK 16          /* picks a helper takes at a time: the picks are sorted farthest first, so the last ones (the nearest, finest models) cost far more; equal blocks left the last helper working alone */

static uint16_t nld16(const uint8_t *ds, unsigned off) { return (uint16_t)(ds[off] | ds[off + 1] << 8); }
static void nst16(uint8_t *ds, unsigned off, uint16_t v) { ds[off] = (uint8_t)v; ds[off + 1] = (uint8_t)(v >> 8); }

/* Refresh the same fixed-point model transform on both native paths. */
static void refresh_model_matrix(uint8_t *ds)
{
    for (int row = 0; row < 3; row++)
        for (int col = 0; col < 3; col++) {
            uint32_t sum = 0;
            for (int kk = 0; kk < 3; kk++) {
                const int16_t orientation = (int16_t)nld16(ds, (unsigned)(0x7B5E + 6 * kk + 2 * row));
                const int16_t camera = (int16_t)nld16(ds, (unsigned)(TEMPLATE_AT + 6 * kk + 2 * col));
                sum += (uint32_t)((int32_t)orientation * camera);
            }
            nst16(ds, (unsigned)(0x7B4C + 6 * row + 2 * col), (uint16_t)(sum >> 15));
        }
}

static void move_prim(remaster_prim *p, const uint32_t move[3])
{
    for (int v = 0; v < p->n; v++) {
        p->v[v].x = (int32_t)((uint32_t)p->v[v].x + move[0]);
        p->v[v].y = (int32_t)((uint32_t)p->v[v].y + move[1]);
        p->v[v].z = (int32_t)((uint32_t)p->v[v].z + move[2]);
    }
}
static atom_int g_memo_checked, g_memo_bad;
static void memo_check(const nat_worker *w, const nat_rec *rc, uint32_t first, uint32_t n, const uint32_t move[3])      /* F117_FAR_MEMO_CHECK: the object drawn again against the kept one moved */
{
    int bad = n != rc->n;
    for (uint32_t i = 0; i < n && !bad; i++) {
        remaster_prim a = w->frame->prim[first + i], b = w->frame->prim[rc->first + i];
        move_prim(&a, move);
        a.owner &= 0xFFFu; b.owner &= 0xFFFu;
        for (int v = a.n; v < REMASTER_PRIM_VERTICES; v++) a.v[v] = (remaster_v3){ 0, 0, 0 };
        for (int v = b.n; v < REMASTER_PRIM_VERTICES; v++) b.v[v] = (remaster_v3){ 0, 0, 0 };
        bad = a.kind != b.kind || a.n != b.n || memcmp(a.v, b.v, sizeof a.v) || a.inv_depth_scale != b.inv_depth_scale || a.mesh_item != b.mesh_item || a.owner != b.owner || a.colour_word != b.colour_word ||
              a.face != b.face || a.model != b.model || a.colour_index != b.colour_index || a.shade != b.shade || a.darken != b.darken || a.flat != b.flat || a.shrink != b.shrink || a.source != b.source ||
              a.terrain != b.terrain || a.projectile != b.projectile || a.alpha != b.alpha || a.thin != b.thin || a.plate != b.plate;
    }
    const int k = atom_next(&g_memo_checked), q = bad ? atom_next(&g_memo_bad) : 0;
    if (bad && q <= 20) fprintf(stderr, "[far-memo] object differs from the kept one: %u primitives against %u\n", rc->n, n);
    if (k % 1000000 == 0) fprintf(stderr, "[far-memo] %d million objects compared, %d differ\n", k / 1000000, atom_get(&g_memo_bad));
}
static int memo_near(const uint32_t t[3])            /* far from the 32-bit edge, where a sum could turn over */
{
    for (int i = 0; i < 3; i++) if (t[i] + 0x20000000u >= 0x40000000u) return 0;
    return 1;
}
/* The kind of an object: its key and place in the table. NULL when it has none (drawn the ordinary way, and not kept). */
static memo_kind *memo_find(far_memo *mm, remaster_scene *scene, const uint8_t *bank, const rerun_native *n, const uint8_t *dsp, unsigned t, int tparts, const uint16_t eye16[3], uint8_t darken, const uint32_t translation[3], memo_key *key, int *hit)
{
    *hit = 0;
    if (!memo_near(translation)) return NULL;
    int16_t camera[9]; uint16_t depth, lod;
    for (int k = 0; k < 9; k++) camera[k] = (int16_t)nld16(dsp, (unsigned)(2 * k));
    if (!remaster_scene_view_lod(bank, n->model, n->pos, camera, (unsigned)n->shrink, &depth, &lod)) return NULL;
    memo_model *md = NULL;
    for (unsigned h = (t * 31u + lod) % MEMO_MODELS, probe = 0; probe < 8; probe++, h = (h + 1) % MEMO_MODELS) {
        memo_model *q = &mm->model[h];
        if (q->gen != mm->gen) {
            q->gen = mm->gen; q->t = (uint16_t)t; q->lod = lod;
            q->nplanes = (int16_t)remaster_scene_view_planes(scene, bank, n->model, depth, tparts, q->plane, MEMO_PLANES);
            md = q; break;
        }
        if (q->t == t && q->lod == lod) { md = q; break; }
    }
    if (!md) REMASTER_LIMIT("models a helper remembers");
    if (!md || md->nplanes < 0) return NULL;
    memset(key, 0, sizeof *key);
    key->t = (uint16_t)t; key->lod = lod; key->shrink = (uint8_t)n->shrink; key->level = (uint8_t)n->level; key->darken = darken; key->ground = n->pos[1] == -n->eye_height;
    const uint32_t ex = (uint32_t)(int32_t)(int16_t)eye16[0], ey = (uint32_t)(int32_t)(int16_t)eye16[1], ez = (uint32_t)(int32_t)(int16_t)eye16[2];
    for (int k = 0; k < md->nplanes; k++) {
        const int32_t *p = md->plane[k];
        const uint32_t facing = (uint32_t)p[3] + (uint32_t)p[0] * ex + (uint32_t)p[1] * ey + (uint32_t)p[2] * ez;
        key->sign[k >> 6] |= (uint64_t)(facing >> 31) << (k & 63);
    }
    uint64_t h = ((uint64_t)key->t << 48 | (uint64_t)key->lod << 32 | (uint32_t)key->shrink << 24 | (uint32_t)key->level << 16 | (uint32_t)key->darken << 8 | key->ground) * 0x9E3779B97F4A7C15ull;
    for (int k = 0; k < MEMO_PLANES / 64; k++) h = (h ^ h >> 29 ^ key->sign[k]) * 0xBF58476D1CE4E5B9ull;
    h ^= h >> 32;
    for (unsigned at = (unsigned)(h % MEMO_KINDS), probe = 0; probe < 16; probe++, at = (at + 1) % MEMO_KINDS) {
        memo_kind *q = &mm->kind[at];
        if (q->gen != mm->gen) return q;
        if (!memcmp(&q->key, key, sizeof *key)) { *hit = 1; return q; }
    }
    REMASTER_LIMIT("objects a helper remembers");
    return NULL;
}

static void nat_part(void *vj, int part)
{
    nat_job *j = (nat_job *)vj;
    nat_worker *w = &j->nw[part];
    const remaster_live *r = j->r;
    const machine_t *m = j->m;
    if (!j->append) remaster_frame_clear(w->frame);     /* a repeat batch adds to the frames the first one made: the picks it did not repeat still point into them */
    memcpy(w->ds, m->mem + j->ds_at, SCENE_SEGMENT);
    for (int i = 0; i < 4; i++) w->corr[i].valid = 0;
    far_memo *mm = j->memo ? w->memo : NULL;
    if (mm && ++mm->gen == 0) { memset(mm, 0, sizeof *mm); mm->gen = 1; }
    if (part == 0 && j->first) j->first(j->first_arg);      /* the caller's own work first (the far scenery's sort); the helpers take the picks meanwhile */
    uint8_t *dsp = w->ds + TEMPLATE_AT;
    for (size_t c0; (c0 = (size_t)(atom_next(&j->next) - 1) * NAT_CHUNK) < j->n; ) {
    const size_t k1 = c0 + NAT_CHUNK < j->n ? c0 + NAT_CHUNK : j->n;
    for (size_t k = c0; k < k1; k++) {
        nat_rec *rc = &j->nrec[k];
        if (j->append && !j->elig[k]) continue;
        rc->took = 0; rc->part = (uint8_t)part; rc->first = (uint32_t)w->frame->n; rc->n = 0; rc->incomplete = 0; rc->move[0] = rc->move[1] = rc->move[2] = 0;
        if (!j->elig[k]) continue;
        const rerun_native *n = &j->spec[k];
        if (((size_t)n->bank << 4) + SCENE_SEGMENT > 0x100000) { g_decl[0]++; continue; }
        unsigned t = 0;
        while (t < r->ntmpl && !(r->tmpl[t].bank == n->bank && r->tmpl[t].model == n->model)) t++;
        uint32_t translation[3] = { 0, 0, 0 };
        for (int kk = 0; kk < 3; kk++)
            for (int row = 0; row < 3; row++)
                translation[kk] += (uint32_t)((int32_t)n->pos[row] * (int16_t)nld16(w->ds, (unsigned)(TEMPLATE_AT + 2 * (3 * row + kk))));
        const uint8_t *tb; int tparts; const int16_t (*toff)[3] = NULL;
        if (t < r->ntmpl) { tb = r->tmpl[t].bytes; tparts = r->tmpl[t].parts; }
        else {
            const int mi = multi_find(r, m, n->bank, n->model, translation);
            if (mi < 0) { g_decl[1]++; continue; }
            if (!multi_fresh(r, mi, w->ds)) { g_decl[3]++; continue; }
            tb = r->mtmpl[mi].bytes; tparts = r->mtmpl[mi].parts; toff = r->mtmpl[mi].off;
        }
        if (tparts < 0) { g_decl[2]++; continue; }
        const int matrix_same = !memcmp(dsp, tb, 18);
        const int light_same = !memcmp(dsp + (0x7C9C - TEMPLATE_AT), tb + (0x7C9C - TEMPLATE_AT), 6);
        const int refresh = j->refresh_matrix && !matrix_same && tparts == 1;
        if ((!matrix_same && !refresh) || !light_same) { g_decl[3 + (!light_same)]++; continue; }
        const uint8_t *pose = tb;
        if (j->range_cull && !pose[0x7D8E - TEMPLATE_AT]) {
            const uint16_t size = pose[0x7D5E - TEMPLATE_AT] | (uint16_t)pose[0x7D5F - TEMPLATE_AT] << 8;
            if (model_range(m, n->bank, n->model, translation, size) == 0) { rc->took = 1; continue; }
        }
        if (j->ftmpl && t < j->ftmpl->n && j->ftmpl->nvtx[t] > 0 && (int32_t)translation[2] > 256) {
            rc->tmpl = (uint8_t)t; rc->darken = n->darken; rc->took = 3;
        }
        memo_kind *kind = NULL; memo_key key; uint32_t check_first = 0, check_n = 0, check_move[3] = { 0, 0, 0 }; int checking = 0;
        uint16_t eye[3];
        {   /* the place in the object's own axes, from the template's orientation; an object of a kind already drawn needs no more than this and the camera (the segment's matrix, R192) */
            for (int i = 0; i < 3; i++) eye[i] = (uint16_t)(0 - (uint16_t)n->pos[i]);
            if (tparts >= 1) {
                uint16_t out[3];
                for (int kk = 0; kk < 3; kk++) {
                    uint16_t sum = 0;
                    for (int row = 0; row < 3; row++)
                        sum = (uint16_t)(sum + (uint16_t)(((int32_t)(int16_t)eye[row] * (int16_t)nld16(tb, (unsigned)(0x7B5E - TEMPLATE_AT + 6 * row + 2 * kk))) >> 16));
                    out[kk] = (uint16_t)(sum << 1);
                }
                for (int i = 0; i < 3; i++) eye[i] = out[i];
            }
            if (mm && !toff && tparts <= 1) {
                int hit = 0;
                kind = memo_find(mm, w->scene, m->mem + ((size_t)n->bank << 4), n, dsp, t, tparts, eye, n->darken, translation, &key, &hit);
                if (hit) {
                    for (int i = 0; i < 3; i++) check_move[i] = translation[i] - kind->at[i];
                    if (j->memo == 2) { checking = 1; check_first = kind->first; check_n = kind->n; kind = NULL; }
                    else {
                        memcpy(rc->move, check_move, sizeof rc->move);
                        rc->first = kind->first; rc->n = kind->n; rc->bound = kind->bound; rc->incomplete = kind->incomplete; rc->took = 2;
                        continue;
                    }
                }
            }
        }
        uint8_t saved[TEMPLATE_LEN];
        const uint8_t keep48c4 = w->ds[0x48C4];
        memcpy(saved, dsp, TEMPLATE_LEN);
        memcpy(dsp, tb, TEMPLATE_LEN);
        if (refresh) {
            memcpy(dsp, saved, 18);
            refresh_model_matrix(w->ds);
        }
        for (int i = 0; i < 3; i++) nst16(w->ds, (unsigned)(0x7CCC + 2 * i), (uint16_t)n->pos[i]);
        for (int i = 0; i < 3; i++) nst16(w->ds, (unsigned)(0x7C6C + 2 * i), eye[i]);
        for (int kk = 0; kk < 3; kk++) {
            const uint32_t acc = translation[kk];
            nst16(w->ds, (unsigned)(0x7CD2 + 4 * kk), (uint16_t)acc);
            nst16(w->ds, (unsigned)(0x7CD4 + 4 * kk), (uint16_t)(acc >> 16));
            if (tparts >= 1) {
                nst16(w->ds, (unsigned)(0x7CDE + 4 * kk), (uint16_t)acc);
                nst16(w->ds, (unsigned)(0x7CE0 + 4 * kk), (uint16_t)(acc >> 16));
            }
        }
        if (toff) multi_patch(w->ds, tb, tparts, toff);
        w->ds[0x48C4] = toff && !far_fade_all() ? n->darken_game : n->darken;
        const size_t first = w->frame->n;
        unsigned dropped[3];
        memcpy(dropped, remaster_scene_dropped, sizeof dropped);
        remaster_scene_lod_shift((unsigned)n->shrink);
        const int added = remaster_scene_add_at(w->scene, w->ds, m->mem + ((size_t)n->bank << 4), n->model, n->pos, n->eye_height, w->frame);
        if (added < 0) {                                  /* refused: the serial path counts it and lets the game place it */
            rc->took = 0; w->frame->n = first; g_decl[5]++;
            memcpy(dsp, saved, TEMPLATE_LEN); w->ds[0x48C4] = keep48c4;
            continue;
        }
        const int incomplete = memcmp(dropped, remaster_scene_dropped, sizeof dropped) != 0;
        /* The same mesh viewed from another position may expose different
         * planes. Only share an identical ordered list of visible faces. */
        if (rc->took == 3) {
            uint32_t v = j->ftmpl->first_vtx[t], end = v + j->ftmpl->nvtx[t];
            for (size_t i = first; i < w->frame->n; i++) {
                const remaster_prim *q = &w->frame->prim[i];
                if (q->kind != SCENE_POLYGON || (q->colour_word >> 8 & 255) == 0xFB) continue;
                if (q->flat || q->n < 3 || v >= end || r->far_buf.vtx[v].mesh_item != q->mesh_item ||
                    (r->far_buf.vtx[v].idx_bias & 65535u) != (q->colour_word & 65535u)) { rc->took = 2; break; }
                /* Clipping through an object needs the ordered CPU path. */
                for (int k = 0; k < q->n; ++k)
                    if (q->v[k].z < 0x10000) { rc->took = 2; break; }
                v += (uint32_t)(q->n - 2) * 3u;
            }
            if (v != end) rc->took = 2;
        }
        if (rc->took == 3 || n->shrink / 2 > g_dot_levels) {
            size_t wr = first;
            for (size_t i = first; i < w->frame->n; i++) {
                const remaster_prim *q = &w->frame->prim[i];
                uint32_t c;
                if (rc->took == 3 && q->kind == SCENE_POLYGON) continue;
                int dark = 0;
                if (n->shrink / 2 > g_dot_levels && (q->kind == SCENE_DOTS || (q->kind == SCENE_LINES && q->n == 2 && !memcmp(&q->v[0], &q->v[1], sizeof q->v[0]))))
                    dark = word_colour(m, q->colour_word, q->darken, &c) && (c >> 16 & 255) < 80 && (c >> 8 & 255) < 80 && (c & 255) < 80;
                if (!dark) w->frame->prim[wr++] = w->frame->prim[i];
            }
            w->frame->n = wr;
        }
        if (rc->took == 3 || w->frame->n > first) {
            ring_correction local = {0};
            ring_correction *cached = n->level >= 1 && n->level <= 4 ? &w->corr[n->level - 1] : &local;
            if (!cached->valid || memcmp(cached->eye, n->eye, sizeof cached->eye) || memcmp(cached->eye_frac, n->eye_frac, sizeof cached->eye_frac) || memcmp(cached->matrix, dsp, sizeof cached->matrix)) {
                double offset[3];
                remaster_ring_camera_offset_frac(n->eye, n->eye_frac, (unsigned)n->level, offset);
                model_camera_correction((machine_t *)m, offset, cached->value);
                memcpy(cached->eye, n->eye, sizeof cached->eye);
                memcpy(cached->eye_frac, n->eye_frac, sizeof cached->eye_frac);
                memcpy(cached->matrix, dsp, sizeof cached->matrix);
                cached->valid = 1;
            }
            if (rc->took == 3) {
                const double inv_d = ldexp(1.0, 2 * (n->level - 4));
                rc->ox = (float)(((double)(int32_t)translation[0] + (double)cached->value[0]) * inv_d);
                rc->oy = (float)(((double)(int32_t)translation[1] + (double)cached->value[1]) * inv_d);
                rc->oz = (float)(((double)(int32_t)translation[2] + (double)cached->value[2]) * inv_d);
                rc->scale = (float)(inv_d * ldexp(1.0, -(n->shrink > 0 ? n->shrink : 0)));
            }
            if (w->frame->n > first)
                finish_model(w->scene, w->frame, first, n->shrink, ldexp(1.0, 2 * (4 - n->level)), cached->value, 1);
        }
        memcpy(dsp, saved, TEMPLATE_LEN); w->ds[0x48C4] = keep48c4;
        rc->first = (uint32_t)first; rc->n = (uint32_t)(w->frame->n - first); rc->incomplete = (uint8_t)incomplete;
        if (rc->took != 3) rc->took = 2;
        if (rc->n) rc->bound = remaster_near_bound(&w->frame->prim[first]);       /* one depth scale and one answer to "ground" an object */
        if (kind) {
            *kind = (memo_kind){ mm->gen, rc->first, rc->n, { translation[0], translation[1], translation[2] }, key, rc->incomplete, rc->bound };
        }
        if (checking) memo_check(w, rc, check_first, check_n, check_move);
    }
    for (size_t k = c0; k < k1; k++) if (!j->append || j->elig[k]) j->took[k] = j->nrec[k].took != 0;
    }
}

static F117_TLS void (*g_batch_first)(void *); static F117_TLS void *g_batch_first_arg;
void remaster_live_batch_first(void (*fn)(void *), void *arg) { g_batch_first = fn; g_batch_first_arg = arg; }
int remaster_live_native_permute(const uint32_t *perm, size_t n)
{
    static F117_TLS nat_rec *tmp; static F117_TLS size_t cap;
    if (n > g_nrec_cap) return 0;
    if (n > cap) { const size_t nc = n + n / 2; nat_rec *q = (nat_rec *)realloc(tmp, nc * sizeof *q); if (!q) return 0; tmp = q; cap = nc; }
    for (size_t k = 0; k < n; k++) tmp[k] = g_nrec[perm[k]];
    memcpy(g_nrec, tmp, n * sizeof *tmp);
    return 1;
}

/* The light words [7C9C] are the last drawn model's. The game writes them for every object from the fixed direction at [7D84] and the object's own turn (VGAME 120A:04C9), so after a turned one - a
 * missile or an aircraft in view - they match no terrain template, and the batch declined every pick: 41,000 of them were made twice (15 ms a copy for 9). Terrain is placed with zero angles: its
 * words are always the same and every template holds them. Put them back, as the first terrain object placed by the game does. F117_BASE_LIGHT=0 turns this off. */
static void base_light(const remaster_live *r, machine_t *m, uint32_t ds_at)
{
    static int on = -1;
    if (on < 0) on = env_default_on("F117_BASE_LIGHT");
    if (!on || !r->ntmpl) return;
    const uint8_t *light = r->tmpl[0].bytes + (0x7C9C - TEMPLATE_AT);
    for (uint32_t t = 1; t < r->ntmpl; t++) if (memcmp(light, r->tmpl[t].bytes + (0x7C9C - TEMPLATE_AT), 6)) return;
    memcpy(m->mem + ds_at + 0x7C9C, light, 6);
}

static int native_batch_impl(remaster_live *r, machine_t *m, const void *vspec, const unsigned char *elig, size_t n, unsigned char *took, int append)
{
    static int off = -1;
    if (off < 0) off = getenv("F117_NATIVE_CHECK") || getenv("F117_NATIVE_TIMING") || getenv("F117_NATIVE_SIZES") || getenv("F117_FAR_WHY") || getenv("F117_FAR_DOTS_OFF");
    if (off || !g_s2_run || g_s2_parts < 2) return 0;
    const uint16_t ds = m->cpu.seg[S_DS];
    const size_t ds_at = (size_t)ds << 4;
    if (ds_at + SCENE_SEGMENT > 0x100000) return 0;
    if (g_dot_levels < 0) { const char *e = getenv("F117_FAR_DARK_DOTS"); g_dot_levels = e ? (e[0] == '1' ? 3 : 0) : 1; }
    static int refresh_matrix = -1, range_cull = -1, memo_set = -1;
    if (refresh_matrix < 0) refresh_matrix = env_default_on("F117_NATIVE_REFRESH_PART");
    if (range_cull < 0) range_cull = env_default_on("F117_NATIVE_RANGE_CULL");
    if (memo_set < 0) memo_set = !env_default_on("F117_FAR_MEMO") ? 0 : getenv("F117_FAR_MEMO_CHECK") ? 2 : 1;
    int memo_on = memo_set;
    if (n > g_nrec_cap) {
        nat_rec *q = (nat_rec *)realloc(g_nrec, (n + n / 2) * sizeof *q);
        if (!q) return 0;
        g_nrec = q; g_nrec_cap = n + n / 2;
    }
    if (!g_nw_tls && !(g_nw_tls = (nat_worker *)calloc(16, sizeof *g_nw_tls))) return 0;
    const int parts = g_nat_parts > 1 ? g_nat_parts : g_s2_parts > 8 ? 8 : g_s2_parts;
    for (int i = 0; i < parts; i++) {
        if (!g_nw_tls[i].scene) g_nw_tls[i].scene = remaster_scene_new();
        if (!g_nw_tls[i].ds) g_nw_tls[i].ds = (uint8_t *)malloc(SCENE_SEGMENT);
        if (!g_nw_tls[i].scene || !g_nw_tls[i].ds) return 0;
        if (memo_on && !g_nw_tls[i].memo && !(g_nw_tls[i].memo = (far_memo *)calloc(1, sizeof(far_memo)))) memo_on = 0;
    }
    if (!append) {
        remaster_frame_settle(&r->frame, NULL, 1);           /* a second batch in one frame: the first one's objects are written out before its stores are used again */
        if (!r->frame.store && !(r->frame.store = (remaster_frame *)calloc(REMASTER_STORES, sizeof *r->frame.store))) return 0;
        for (int i = 0; i < parts; i++) { g_nw_tls[i].frame = &r->frame.store[i]; remaster_frame_clear(g_nw_tls[i].frame); }
        base_light(r, m, (uint32_t)ds_at);
    }
    if (!append) g_ftmpl.n = 0;
    if (g_far_instances && r->replay_copy && !append && r->ntmpl > 0) {
        nat_worker *w0 = &g_nw_tls[0];
        memcpy(w0->ds, m->mem + ds_at, SCENE_SEGMENT);
        uint8_t *dsp0 = w0->ds + TEMPLATE_AT;
        uint8_t saved0[TEMPLATE_LEN];
        const uint8_t keep48c4 = w0->ds[0x48C4];
        memcpy(saved0, dsp0, TEMPLATE_LEN);
        const uint32_t nt = r->ntmpl < 96u ? r->ntmpl : 96u;
        /* Reserve before any CPU faces are omitted. If this fails the
         * workers can still render the whole batch the ordinary way. */
        if (n <= UINT32_MAX - r->far_buf.ninst && n + r->far_buf.ninst > r->far_buf.icap) {
            uint32_t cap = (uint32_t)n + r->far_buf.ninst;
            if (cap < UINT32_MAX / 2) cap += cap / 2;
            gpu_far_inst *inst = realloc(r->far_buf.inst, (size_t)cap * sizeof *inst);
            if (inst) { r->far_buf.inst = inst; r->far_buf.icap = cap; }
        }
        g_ftmpl.n = n <= r->far_buf.icap - r->far_buf.ninst ? nt : 0;
        for (uint32_t t = 0; t < g_ftmpl.n; t++) {
            g_ftmpl.first_vtx[t] = 0; g_ftmpl.nvtx[t] = 0;
            if (r->tmpl[t].parts != 1) continue;
            if (((size_t)r->tmpl[t].bank << 4) + SCENE_SEGMENT > 0x100000) continue;
            if (memcmp(dsp0 + (0x7C9C - TEMPLATE_AT), r->tmpl[t].bytes + (0x7C9C - TEMPLATE_AT), 6) != 0) continue;
            const int msame = !memcmp(dsp0, r->tmpl[t].bytes, 18);
            if (!msame && !refresh_matrix) continue;
            memcpy(dsp0, r->tmpl[t].bytes, TEMPLATE_LEN);
            if (!msame) {
                memcpy(dsp0, saved0, 18);
                refresh_model_matrix(w0->ds);
                int16_t eye[3];
                for (int i = 0; i < 3; i++) eye[i] = (int16_t)nld16(w0->ds, (unsigned)(TEMPLATE_AT + 2 * (3 * i + 2)));
                for (int i = 0; i < 3; i++) nst16(w0->ds, (unsigned)(0x7C6C + 2 * i), (uint16_t)eye[i]);
            }
            /* scene_mesh reads part zero at 7CDE for single-part meshes.
             * Both translations must be local before the instance adds its origin. */
            memset(w0->ds + 0x7CD2, 0, 24);
            w0->ds[0x48C4] = 0;
            remaster_frame_clear(w0->frame);
            remaster_scene_lod_shift(0);
            const int16_t zpos[3] = { 0, 0, 0 };
            const int added = remaster_scene_add_at(w0->scene, w0->ds, m->mem + ((size_t)r->tmpl[t].bank << 4), r->tmpl[t].model, zpos, 0, w0->frame);
            memcpy(dsp0, saved0, TEMPLATE_LEN); w0->ds[0x48C4] = keep48c4;
            if (added < 0 || w0->frame->n == 0) continue;
            /* Level decals require the ground pass and its separate tie rules. */
            if (w0->frame->prim[0].flat) continue;
            uint32_t add_v = 0; int ok = 1;
            for (size_t i = 0; i < w0->frame->n; i++) {
                if (w0->frame->prim[i].kind != SCENE_POLYGON) continue;
                if (w0->frame->prim[i].n < 3) { ok = 0; break; }
                const unsigned high = w0->frame->prim[i].colour_word >> 8 & 255;
                if (high == 0xFB) continue;
                if (high == 0xFC || high == 0xFD || high == 0xFE) { ok = 0; break; }
                add_v += (uint32_t)(w0->frame->prim[i].n - 2) * 3u;
            }
            if (!ok || add_v == 0) continue;
            if (r->far_buf.nvtx + add_v > r->far_buf.vcap) {
                uint32_t nc = r->far_buf.vcap ? r->far_buf.vcap : 16384u;
                while (nc < r->far_buf.nvtx + add_v) nc *= 2u;
                gpu_far_vtx *nv = (gpu_far_vtx *)realloc(r->far_buf.vtx, (size_t)nc * sizeof *nv);
                if (!nv) continue;
                r->far_buf.vtx = nv; r->far_buf.vcap = nc;
            }
            const uint32_t fv = r->far_buf.nvtx;
            uint32_t face_no = 0;
            for (size_t i = 0; i < w0->frame->n; i++) {
                const remaster_prim *q = &w0->frame->prim[i];
                if (q->kind != SCENE_POLYGON) continue;
                uint32_t c = 0xFF808080u;
                if (!word_colour(m, q->colour_word, 0, &c)) continue;
                const uint32_t ib = (q->colour_word & 0xFFFFu) | (face_no++ << 16);
                for (int tt = 1; tt + 1 < q->n; tt++) {
                    const int idx3[3] = { 0, tt, tt + 1 };
                    for (int u = 0; u < 3; u++) {
                        const remaster_v3 *vp = &q->v[idx3[u]];
                        r->far_buf.vtx[r->far_buf.nvtx++] = (gpu_far_vtx){ (float)vp->x, (float)vp->y, (float)vp->z, q->mesh_item, ib };
                    }
                }
            }
            g_ftmpl.first_vtx[t] = fv;
            g_ftmpl.nvtx[t] = r->far_buf.nvtx - fv;
        }
    }
    nat_job job = { r, m, (const rerun_native *)vspec, elig, n, parts, refresh_matrix, range_cull, ds_at, 0, append, append ? NULL : g_batch_first, g_batch_first_arg, g_nw_tls, g_nrec, !append && g_ftmpl.n ? &g_ftmpl : NULL, 0, took };
    job.memo = job.ftmpl ? 0 : memo_on;       /* an instance keeps its own list */
    if (!append) g_batch_first = NULL;
    g_s2_run(nat_part, &job, parts);
    return 1;
}
int remaster_live_native_batch(remaster_live *r, machine_t *m, const void *vspec, const unsigned char *elig, size_t n, unsigned char *took)
{
    return native_batch_impl(r, m, vspec, elig, n, took, 0);
}
/* The same for the picks flagged in elig only, under the memory and templates as they stand now (the game has placed a pick since the first batch and may have refreshed a template);
 * the picks not flagged keep what the first batch made. Only after a first batch of the same copy. */
int remaster_live_native_rebatch(remaster_live *r, machine_t *m, const void *vspec, const unsigned char *elig, size_t n, unsigned char *took)
{
    return native_batch_impl(r, m, vspec, elig, n, took, 1);
}

static gpu_far_inst make_instance(const nat_rec *rc, uint32_t serial)
{
    const uint32_t tag = rc->darken & 15u;
    return (gpu_far_inst){
        rc->ox, rc->oy, rc->oz, rc->scale, serial << 12, tag,
        g_ftmpl.first_vtx[rc->tmpl], g_ftmpl.nvtx[rc->tmpl]
    };
}

void remaster_live_native_commit(remaster_live *r, machine_t *m, size_t k)
{
    (void)m;
    const nat_rec *rc = &g_nrec[k];
    if (rc->took != 2 && rc->took != 3) return;                             /* out of range: the serial path draws nothing and uses no number */
    const uint32_t serial = remaster_scene_next_serial(r->scene);
    if (rc->took == 3) {
        r->far_buf.inst[r->far_buf.ninst++] = make_instance(rc, serial);
        if (!rc->n) return;
    }
    remaster_frame *f = &r->frame;
    if (f->n + rc->n > f->cap) {
        size_t cap = f->cap ? f->cap : 256;
        while (cap < f->n + rc->n) cap *= 2;
        remaster_prim *p = remaster_prim_realloc(f->prim, cap);
        if (!p) return;
        f->prim = p; f->cap = cap;
    }
    const remaster_prim *src = g_nw_tls[rc->part].frame->prim + rc->first;
    for (uint32_t i = 0; i < rc->n; i++) {
        remaster_prim *d = &f->prim[f->n + i];
        *d = src[i];
        move_prim(d, rc->move);
        d->owner = serial << 12 | (src[i].owner & 0xFFFu);
        d->source = 1;
    }
    f->n += rc->n;
    if (rc->incomplete) r->frame_complete = 0;
    r->added++; r->native_drawn++;
    r->src_native_prims += rc->n; r->src_native_objs++;
}
/* The commit of a long run on the pool (R192): each helper takes a stretch of the picks and counts its objects, primitives and numbers; the sums before each stretch then say where it writes and
 * from which number it counts, so the result is the one thread's. One thread read every pick back from the memory of the helper that made it: 2.6 ms for 56,000. F117_FAR_COMMIT_PAR=0: one thread. */
typedef struct { const nat_rec *rec; remaster_placed *placed; size_t k0, k1; int parts, write; uint32_t serial;
    struct { size_t n, total, drawn; uint32_t used; double bound; int incomplete; char pad[64]; } at[16]; } commit_job;
static void commit_part(void *vj, int part)
{
    commit_job *j = (commit_job *)vj;
    const size_t all = j->k1 - j->k0, from = j->k0 + all * (size_t)part / (size_t)j->parts, to = j->k0 + all * (size_t)(part + 1) / (size_t)j->parts;
    if (!j->write) {
        size_t n = 0, total = 0, drawn = 0; double bound = 0.0; int incomplete = 0;
        for (size_t k = from; k < to; k++) {
            const nat_rec *rc = &j->rec[k];
            if (rc->took != 2) continue;
            drawn++; incomplete |= rc->incomplete;
            if (!rc->n) continue;
            n++; total += rc->n;
            if (rc->bound > bound) bound = rc->bound;
        }
        j->at[part].n = n; j->at[part].total = total; j->at[part].drawn = drawn; j->at[part].bound = bound; j->at[part].incomplete = incomplete;
        return;
    }
    size_t n = j->at[part].n, total = j->at[part].total; uint32_t serial = j->serial + j->at[part].used;
    for (size_t k = from; k < to; k++) {
        const nat_rec *rc = &j->rec[k];
        if (rc->took != 2) continue;
        serial = (serial + 1) & 0xFFFFF;
        if (!rc->n) continue;
        j->placed[n++] = (remaster_placed){ (uint32_t)total, rc->first, serial, { rc->move[0], rc->move[1], rc->move[2] }, rc->part };
        total += rc->n;
    }
}
static int commit_par_on(size_t n)
{
    static int on = -1;
    if (on < 0) on = env_default_on("F117_FAR_COMMIT_PAR");
    return on && g_s2_run && g_nat_parts > 1 && n >= 4096 && !g_ftmpl.n;      /* (GPU instances keep their own list) */
}
/* The commit of a run of picks at once: the serial numbers and the places in the frame are taken in pick order, and each object is noted with them (remaster_placed); its primitives are made
 * where they are read, byte for byte what one commit after another writes. */
void remaster_live_native_commit_range(remaster_live *r, machine_t *m, size_t k0, size_t k1)
{
    if (k1 <= k0) return;
    remaster_frame *f = &r->frame;
    if (!remaster_frame_run_room(f)) { for (size_t k = k0; k < k1; k++) remaster_live_native_commit(r, m, k); return; }
    if (f->nplaced + (k1 - k0) > f->placed_cap) {
        const size_t cap = f->nplaced + (k1 - k0) + (k1 - k0) / 2;
        remaster_placed *q = (remaster_placed *)realloc(f->placed, cap * sizeof *q);
        if (!q) { for (size_t k = k0; k < k1; k++) remaster_live_native_commit(r, m, k); return; }
        f->placed = q; f->placed_cap = cap;
    }
    remaster_placed *const placed = f->placed + f->nplaced;
    double bound = 0.0;
    size_t n = 0, drawn = 0, total = 0; int incomplete = 0;
    uint32_t offsets[96], count = 0;
    if (g_ftmpl.n) memset(offsets, 0, g_ftmpl.n * sizeof *offsets);
    const int par = commit_par_on(k1 - k0);
    if (par) {
        static F117_TLS commit_job j;
        j.rec = g_nrec; j.placed = placed; j.k0 = k0; j.k1 = k1; j.parts = g_nat_parts; j.write = 0;
        g_s2_run(commit_part, &j, j.parts);
        for (int p = 0; p < j.parts; p++) {
            const size_t pn = j.at[p].n, pt = j.at[p].total, pd = j.at[p].drawn;
            if (j.at[p].bound > bound) bound = j.at[p].bound;
            incomplete |= j.at[p].incomplete;
            j.at[p].n = n; j.at[p].total = total; j.at[p].used = (uint32_t)drawn;      /* (every drawn pick uses a number) */
            n += pn; total += pt; drawn += pd;
        }
        j.serial = remaster_scene_take_serials(r->scene, (uint32_t)drawn);
        j.write = 1;
        g_s2_run(commit_part, &j, j.parts);
    }
    for (size_t k = k0; k < k1 && !par; k++) {
        const nat_rec *rc = &g_nrec[k];
        if (rc->took != 2 && rc->took != 3) continue;
        const uint32_t serial = remaster_scene_next_serial(r->scene);
        if (rc->took == 3) {
            offsets[rc->tmpl]++;
            count++;
            g_nrec[k].serial = serial;
            if (!rc->n) continue;
        }
        drawn++; if (rc->incomplete) incomplete = 1;
        if (!rc->n) continue;
        placed[n++] = (remaster_placed){ (uint32_t)total, rc->first, serial, { rc->move[0], rc->move[1], rc->move[2] }, rc->part };
        if (rc->bound > bound) bound = rc->bound;
        total += rc->n;
    }
    /* Batch within this range only. Preserve the ordering between
     * placements separated by a serial placement or a new template. */
    if (count) {
        uint32_t next = r->far_buf.ninst;
        for (uint32_t t = 0; t < g_ftmpl.n; t++) {
            const uint32_t nt = offsets[t];
            offsets[t] = next;
            next += nt;
        }
        for (size_t k = k0; k < k1; k++) {
            const nat_rec *rc = &g_nrec[k];
            if (rc->took == 3)
                r->far_buf.inst[offsets[rc->tmpl]++] = make_instance(rc, rc->serial);
        }
        r->far_buf.ninst = next;
    }
    if (f->n + total > f->cap) {
        size_t c = f->cap ? f->cap : 256;
        while (c < f->n + total) c *= 2;
        remaster_prim *p = remaster_prim_realloc(f->prim, c);
        if (!p) return;
        f->prim = p; f->cap = c;
    }
    if (total) {
        f->run[f->nrun].from = f->n; f->run[f->nrun].to = f->n + total; f->run[f->nrun].placed = f->nplaced; f->run[f->nrun].nplaced = n;
        f->run[f->nrun].bound = bound; f->run[f->nrun].lazy = 1; f->nrun++;
        f->nplaced += n;
        static int lazy = -1;
        if (lazy < 0) lazy = env_default_on("F117_FAR_LAZY");                  /* 0: written out at once */
        if (!lazy) remaster_frame_settle(f, g_s2_run, g_s2_parts > 8 ? 8 : g_s2_parts);
    }
    f->n += total;
    if (incomplete) r->frame_complete = 0;
    r->added += (unsigned)drawn; r->native_drawn += (unsigned)drawn;
    r->src_native_prims += total; r->src_native_objs += drawn;
}

/* Whether one face of the nearer step moved in the world between the two steps beyond the camera's travel dl (its depth scale's): 1 moving, 0 still, -1 no
 * test (no partner of the same shape, or at the near plane). A quarter of a terrain cell (4096 units, 2^20 here) or more off the travel is a partner in the
 * wrong cell (repeated lights), not motion. */
static int s2_face_moving(const stage2_blend_job *j, size_t i, const double dl[3])
{
    const remaster_prim *p = &j->nr->prim[i];
    const remaster_prim *q = j->match[i] >= 0 ? &j->fr->prim[j->match[i]] : NULL;
    if (!(q && q->n == p->n && s2_reprojectable(j->fr, (size_t)j->match[i]) && p->v[0].z > 65536 && q->v[0].z > 65536)) return -1;
    double wn[3], wo[3], r2 = 0, w2 = 0;
    s2_to_world(&j->cn, &p->v[0], wn); s2_to_world(&j->cf, &q->v[0], wo);
    for (int x = 0; x < 3; x++) { const double own = j->near_is_a ? wn[x] - wo[x] : wo[x] - wn[x]; r2 += (own - dl[x]) * (own - dl[x]); w2 += wn[x] * wn[x]; }
    const double tol = 16.0 + 0.004 * sqrt(w2);
    return r2 > tol * tol && r2 < 262144.0 * 262144.0;
}
/* A model is rigid: it is still or moving as a whole. Faces were decided one by one, and in some pairings 8 of a parked jet's ~30 faces were judged moving (its
 * depth scale's travel measured from 8 samples), so in a held stretch they slid up to 34 game pixels off the rest (owner's parked jets, 21 Nov). Before the
 * parallel blend, the faces of each model object (a run of one request, neither terrain nor flat) vote, and the majority of those with a test decides for all
 * of them. Returns the decisions (255: not a model face), or NULL when off. */
static const uint8_t *s2_rigid_objects(const stage2_blend_job *j)
{
    if (!j->reproj || !j->have_view || !j->view_static) return NULL;
    static uint8_t *dec; static size_t cap;
    static const remaster_frame_copy *c_nr, *c_fr;
    static const remaster_stage2_pairs *c_pr;
    static uint64_t c_gen; static int c_near_is_a; static size_t c_n;
    const remaster_frame_copy *nr = j->nr;
    if (dec && c_nr == nr && c_fr == j->fr && c_pr == j->pr && c_gen == j->pr->gen && c_near_is_a == j->near_is_a && c_n == nr->n)
        return dec;
    if (nr->n > cap) { free(dec); cap = nr->n + nr->n / 2; dec = (uint8_t *)malloc(cap); if (!dec) { cap = 0; c_pr = NULL; return NULL; } }
    memset(dec, 255, nr->n);
    c_nr = nr; c_fr = j->fr; c_pr = j->pr; c_gen = j->pr->gen; c_near_is_a = j->near_is_a; c_n = nr->n;
    size_t i = 0;
    while (i < nr->n) {
        const remaster_prim *p = &nr->prim[i];
        const int model = !p->terrain && !p->flat && p->owner < 0xFFFFF000u && (nr->hud_at < 0 || (long)i < nr->hud_at);
        if (!model) { i++; continue; }
        const uint32_t req = p->owner >> 12;
        size_t e = i;
        unsigned still = 0, moved = 0;
        while (e < nr->n && !nr->prim[e].terrain && !nr->prim[e].flat && nr->prim[e].owner < 0xFFFFF000u && (nr->prim[e].owner >> 12) == req && (nr->hud_at < 0 || (long)e < nr->hud_at)) {
            if (s2_reprojectable(nr, e)) {
                double dl[3];
                if (s2_cls_delta(j->pr, nr->prim[e].inv_depth_scale > 0 ? nr->prim[e].inv_depth_scale : 1.0, dl)) {
                    const int v = s2_face_moving(j, e, dl);
                    if (v == 1) moved++; else if (v == 0) still++;
                }
            }
            e++;
        }
        if (still + moved) memset(dec + i, moved > still ? 1 : 0, e - i);
        i = e;
    }
    return dec;
}
static double g_blend_t[4];          /* F117_BLEND_TIMING: the last blend's object vote, parallel part, output growth (realloc) and whole call, ms */
static uint8_t *g_s2_path;          /* F117_STAGE2_PATH_LOG (diagnostic): per primitive of the nearer step, the blend path taken (see s2_path_report) */
#define S2_PATH(code) do { if (g_s2_path) g_s2_path[i] = (uint8_t)(code); } while (0)
static void stage2_blend_part(void *arg, int part)
{
    stage2_blend_job *j = (stage2_blend_job *)arg;
    const int parts = j->parts > 0 ? j->parts : g_s2_parts;
    const size_t n = j->nr->n, from = n * (size_t)part / (size_t)parts, to = n * (size_t)(part + 1) / (size_t)parts;
    double tcls[8], tdl[8][3]; int ntc = 0, tok[8];      /* this part's travel per depth scale, looked up once (s2_cls_delta) */
    static double light_max = -1.0;
    if (light_max < 0.0) { const char *e = getenv("F117_STAGE2_LIGHT_MAX"); light_max = e && *e ? atof(e) : 1.5; }
    size_t p_proj_min = SIZE_MAX;
    uint32_t p_max_serial = 0, p_proj_owner[RERUN_PROJECTILE_COUNT] = { 0 };
    unsigned p_proj_has = 0;
    for (size_t i = from; i < to; i++) {
        const remaster_prim *src = &j->nr->prim[i];
        remaster_prim *dst = &j->out[i];
        *dst = *src;
        const uint32_t serial = src->owner >> 12;
        if (serial != 0xFFFFFu && serial > p_max_serial) p_max_serial = serial;
        if (src->projectile) {
            if (i < p_proj_min) p_proj_min = i;
            p_proj_owner[src->projectile - 1] = serial;
            p_proj_has |= 1u << (src->projectile - 1);
        }
        if (j->have_view && (src->terrain || src->flat) && (j->nr->hud_at < 0 || (long)i < j->nr->hud_at)) {
            const double scale = src->inv_depth_scale > 0 ? src->inv_depth_scale : 1.0;
            const double sh0 = j->view_shift[0] * scale, sh1 = j->view_shift[1] * scale, sh2 = j->view_shift[2] * scale;
            const double *m0 = j->view_matrix[0], *m1 = j->view_matrix[1], *m2 = j->view_matrix[2];
            for (int v = 0; v < src->n; v++) {
                const remaster_v3 old = src->v[v];
                dst->v[v] = (remaster_v3){
                    s2_clamp32(m0[0] * old.x + m0[1] * old.y + m0[2] * old.z + sh0),
                    s2_clamp32(m1[0] * old.x + m1[1] * old.y + m1[2] * old.z + sh1),
                    s2_clamp32(m2[0] * old.x + m2[1] * old.y + m2[2] * old.z + sh2)
                };
            }
            S2_PATH(0);
            continue;
        }
        S2_PATH(j->reproj ? 7 : 8);
        if (j->reproj && s2_reprojectable(j->nr, i)) {          /* reprojection (see s2_cam): static scenery by the camera, moving things by their world places */
            double dlv[3];
            const double psc = src->inv_depth_scale > 0 ? src->inv_depth_scale : 1.0;
            int tk = 0; while (tk < ntc && tcls[tk] != psc) tk++;
            if (tk == ntc) {
                if (ntc < 8) { tcls[ntc] = psc; tok[ntc] = s2_cls_delta(j->pr, psc, tdl[ntc]); ntc++; }
                else tk = -1;
            }
            const int c = (tk >= 0 ? (tok[tk] ? (dlv[0] = tdl[tk][0], dlv[1] = tdl[tk][1], dlv[2] = tdl[tk][2], 1) : 0) : s2_cls_delta(j->pr, psc, dlv)) ? 0 : -1;
            if (c < 0) S2_PATH(6);
            if (c >= 0) {
                const double *dl = dlv;
                const remaster_prim *q = j->match[i] >= 0 ? &j->fr->prim[j->match[i]] : NULL;
                int moving = (j->obj_moving && j->obj_moving[i] != 255) ? j->obj_moving[i] : s2_face_moving(j, i, dl) == 1;
                if (moving && !(q && q->n == src->n && q->v[0].z > 65536 && src->v[0].z > 65536 && s2_reprojectable(j->fr, (size_t)j->match[i]))) moving = 0;   /* the moving path needs this face's own partner */
                if (!moving && j->have_view && j->view_static) {    /* still in the world (a parked jet): the same camera as the terrain, so it cannot slide against the ground */
                    const double scale = src->inv_depth_scale > 0 ? src->inv_depth_scale : 1.0;
                    const double sh0 = j->view_shift[0] * scale, sh1 = j->view_shift[1] * scale, sh2 = j->view_shift[2] * scale;
                    const double *m0 = j->view_matrix[0], *m1 = j->view_matrix[1], *m2 = j->view_matrix[2];
                    for (int v = 0; v < src->n; v++) {
                        const remaster_v3 old = src->v[v];
                        dst->v[v] = (remaster_v3){
                            s2_clamp32(m0[0] * old.x + m0[1] * old.y + m0[2] * old.z + sh0),
                            s2_clamp32(m1[0] * old.x + m1[1] * old.y + m1[2] * old.z + sh1),
                            s2_clamp32(m2[0] * old.x + m2[1] * old.y + m2[2] * old.z + sh2)
                        };
                    }
                    S2_PATH(1);
                    continue;
                }
                S2_PATH(moving ? 2 : 3);
                for (int v = 0; v < src->n; v++) {
                    double w[3];
                    s2_to_world(&j->cn, &src->v[v], w);
                    if (moving) { double wo[3]; s2_to_world(&j->cf, &q->v[v], wo); for (int x = 0; x < 3; x++) w[x] += j->wf * (wo[x] - w[x]); }
                    else for (int x = 0; x < 3; x++) w[x] += j->off * dl[x];
                    s2_to_view(&j->ct, w, &dst->v[v]);
                }
                continue;
            }
        }
        if (j->match[i] >= 0) {
            S2_PATH(g_s2_path && g_s2_path[i] == 6 ? 6 : g_s2_path && g_s2_path[i] == 7 ? 4 : 5);
            const remaster_prim *q = &j->fr->prim[j->match[i]];
            if (src->owner == 0xFFFFF7FDu) {
                /* The rectangle uses a fixed vertex z and stores its physical depth in the scale.
                 * Interpolate the inverse depth alongside the screen-space rectangle. */
                dst->inv_depth_scale += j->wf * (q->inv_depth_scale - dst->inv_depth_scale);
            }
            /* A light (a line or dot) whose first vertex moves more than F117_STAGE2_LIGHT_MAX game pixels (default 1.5) between the two steps stays where the nearer step has it: such a move is
             * a wrong partner or a near object, and blending it made the coast's lights flicker (a third more flipping pixels than the original path); the small, steady moves of far lights are blended. */
            if (!g_stage2_mesh_key && src->kind != SCENE_POLYGON && src->n >= 1 && q->n >= 1 && light_max < 1e6) {
                const double zr = src->v[0].z > 0 ? (double)src->v[0].z : 1.0;
                const double mx = fabs((double)q->v[0].x - src->v[0].x), my = fabs((double)q->v[0].y - src->v[0].y);
                if ((mx > my ? mx : my) * 256.0 > light_max * zr) continue;
            }
            for (int v = 0; v < src->n && v < q->n; v++) {
                dst->v[v].x += (int32_t)floor(j->wf * ((double)q->v[v].x - src->v[v].x) + 0.5);
                dst->v[v].y += (int32_t)floor(j->wf * ((double)q->v[v].y - src->v[v].y) + 0.5);
                dst->v[v].z += (int32_t)floor(j->wf * ((double)q->v[v].z - src->v[v].z) + 0.5);
            }
        }
    }
    if (part >= 0 && part < 16) {
        j->part_stat[part].proj_min = p_proj_min;
        j->part_stat[part].max_serial = p_max_serial;
        j->part_stat[part].proj_has = p_proj_has;
        if (p_proj_has) memcpy(j->part_stat[part].proj_owner, p_proj_owner, sizeof p_proj_owner);
    }
}

/* Reproject the cached terrain from its measured view matrix to the display plan's
 * own camera. The cache can be late while the snapshots of that camera are ready. */
static int s2_terrain_view(stage2_blend_job *j, const rerun_forward_view *view, interp_marker_view *marker_view)
{
    const remaster_frame_copy *src = j->nr;
    if (!view || !src->have_cam || !src->forward) return 0;
    int16_t target[12];
    memcpy(target, src->cam, sizeof target);
    memcpy(target + 9, view->attitude, sizeof view->attitude);
    s2_cam camera, own;
    s2_cam_at(target, target, 0.0, &camera);
    s2_cam_at(src->cam, src->cam, 0.0, &own);
    /* Back through the same fitted camera model as forward, so the model's own error (up to 0.0009 an element) cancels; the copy's
     * true matrix against the model left the lights a quarter pixel off. F117_STAGE2_VIEW_TRUE=1: the true matrix (the first version). */
    static int true_matrix = -1;
    if (true_matrix < 0) { const char *e = getenv("F117_STAGE2_VIEW_TRUE"); true_matrix = e && atoi(e) != 0; }
    double m[3][3], to[3][3], inverse[3][3];
    for (int axis = 0; axis < 3; axis++)
        for (int world = 0; world < 3; world++) {
            m[axis][world] = true_matrix ? src->cam[world * 3 + axis] / 16384.0 : own.R[world][axis] * own.s[axis];
            to[axis][world] = camera.R[world][axis] * camera.s[axis];
        }
    for (int row = 0; row < 3; row++)
        for (int col = 0; col < 3; col++) {
            const int a = (col + 1) % 3, b = (col + 2) % 3;
            const int c = (row + 1) % 3, d = (row + 2) % 3;
            inverse[row][col] = m[a][c] * m[b][d] - m[a][d] * m[b][c];
        }
    const double det = m[0][0] * inverse[0][0] + m[0][1] * inverse[1][0] + m[0][2] * inverse[2][0];
    if (fabs(det) < 0.1) return 0;
    for (int row = 0; row < 3; row++)
        for (int col = 0; col < 3; col++) inverse[row][col] /= det;
    s2_mat_mul(to, inverse, j->view_matrix);
    const double delta[3] = {
        (int32_t)(src->eye[0] - view->eye[0]),
        (src->height < 2 ? 2 : src->height) - (view->height < 2 ? 2 : view->height),
        (int32_t)(view->eye[1] - src->eye[1])
    };
    /* The coarsest ring uses 1/64 world units and the matrix has 14 fractional bits. */
    for (int axis = 0; axis < 3; axis++)
        j->view_shift[axis] = 256.0 * (to[axis][0] * delta[0] + to[axis][1] * delta[1] + to[axis][2] * delta[2]);
    if (marker_view) {
        /* The scene vertices start in the source's true guest matrix, then
         * pass through view_matrix. Its fitted inverse deliberately cancels
         * only the fitted source matrix, so projecting straight through `to`
         * leaves the marker displaced from those vertices. */
        double actual[3][3];
        for (int axis = 0; axis < 3; axis++)
            for (int world = 0; world < 3; world++) actual[axis][world] = src->cam[world * 3 + axis] / 16384.0;
        s2_mat_mul(j->view_matrix, actual, marker_view->matrix);
        for (int axis = 0; axis < 3; axis++) marker_view->shift[axis] = j->view_shift[axis] / 256.0;
        memcpy(marker_view->eye, src->eye, sizeof src->eye);
        marker_view->height = src->height < 2 ? 2 : src->height;
        marker_view->compact = fabs(s2_col(src->cam, 2) - 1.0) > 0.05;
        marker_view->valid = 1;
    }
    return 1;
}

static int s2_view_bands(const remaster_frame_copy *src, const rerun_forward_view *view, int32_t out[BAND_REC_FINE])
{
    band_state band;
    if (!src->have_band || !band_state_load(src->band, BAND_REC_BASE, &band)) return 0;
    const int16_t pitch = (int16_t)(uint16_t)(src->cam[10] - view->attitude[1]);
    const int16_t roll = (int16_t)(uint16_t)(src->cam[11] - view->attitude[2]);
    const double dp = pitch * (6.283185307179586 / 65536.0);
    const double dr = roll * (6.283185307179586 / 65536.0);
    const double values[] = {
        band.height + (double)view->height - src->height,
        band.sp * cos(dp) + band.cp * sin(dp), band.cp * cos(dp) - band.sp * sin(dp),
        band.sr * cos(dr) + band.cr * sin(dr), band.cr * cos(dr) - band.sr * sin(dr)
    };
    memcpy(out, src->band, BAND_REC_BASE * sizeof *out);
    out[BAND_REC_BASE] = BAND_FINE_MAGIC;
    for (int i = 0; i < 5; i++) out[BAND_REC_BASE + 1 + i] = (int32_t)llround(values[i] * 256.0);
    return BAND_REC_FINE;
}

/* Fills a blend job's reprojection fields (off when the switch is off, a copy has no camera, or the pairing found no travel). */
static void s2_job_reproj(stage2_blend_job *j, const remaster_frame_copy *a, const remaster_frame_copy *b, const remaster_stage2_pairs *pr, double t, int nb)
{
    if (g_s2_reproj < 0) { const char *e = getenv("F117_STAGE2_REPROJECT"); g_s2_reproj = e && atoi(e) != 0; }
    j->reproj = g_s2_reproj && pr->have_delta && a->have_cam && b->have_cam;
    if (!j->reproj) return;
    j->pr = pr; j->near_is_a = !nb; j->off = nb ? 1.0 - t : -t;
    s2_cam ca, cb;
    s2_cam_at(a->cam, a->cam, 0.0, &ca); s2_cam_at(b->cam, b->cam, 0.0, &cb); s2_cam_at(a->cam, b->cam, t, &j->ct);
    j->cn = nb ? cb : ca; j->cf = nb ? ca : cb;
}
/* F117_STAGE2_PATH_LOG=1 (diagnostic): per blended picture, each model object that is neither terrain-placed nor flat (the parked jets, other aircraft): its model,
 * request, how many of its primitives took each blend path (0 terrain view, 1 still model on the terrain's camera, 2 moving by its world places, 3 reprojected by the
 * travel, 4 or 5 screen blend with its partner, 7 or 8 unpaired and held) and the mean screen place of its first vertices in game pixels (x' 256 / z' + A0). */
static void s2_path_report(const remaster_frame_copy *nr, const remaster_prim *out, const uint8_t *code, double t, int nb, const rerun_forward_view *view, const stage2_blend_job *j)
{
    static unsigned pic;
    pic++;
    enum { MAXO = 24 };
    struct { uint32_t req; uint16_t model; unsigned c[9]; double sx, sy, zmin, scale, dev, bx0, bx1, by0, by1; unsigned ns, nd; } o[MAXO]; int no = 0;
    for (size_t i = 0; i < nr->n; i++) {
        const remaster_prim *p = &nr->prim[i];
        if (p->terrain || p->flat || p->owner >= 0xFFFFF000u || (nr->hud_at >= 0 && (long)i >= nr->hud_at)) continue;
        const uint32_t req = p->owner >> 12;
        int k = 0; while (k < no && (o[k].req != req || o[k].model != p->model)) k++;
        if (k == no) { if (no == MAXO) continue; memset(&o[no], 0, sizeof o[no]); o[no].req = req; o[no].model = p->model; o[no].zmin = 1e30; o[no].bx0 = o[no].by0 = 1e30; o[no].bx1 = o[no].by1 = -1e30; o[no].scale = p->inv_depth_scale; no++; }
        for (int v = 0; v < p->n; v++) if (p->v[v].z / 65536.0 < o[k].zmin) o[k].zmin = p->v[v].z / 65536.0;
        o[k].c[code[i] < 9 ? code[i] : 8]++;
        if (j->have_view && out[i].n >= 1 && out[i].v[0].z > 65536) {   /* how far the drawn first vertex is from the still-model place (the terrain's camera), game pixels */
            const double sc = p->inv_depth_scale > 0 ? p->inv_depth_scale : 1.0;
            double w[3];
            for (int axis = 0; axis < 3; axis++) { const double *mm = j->view_matrix[axis]; w[axis] = mm[0] * p->v[0].x + mm[1] * p->v[0].y + mm[2] * p->v[0].z + j->view_shift[axis] * sc; }
            if (w[2] > 65536) {
                const double dx = out[i].v[0].x * 256.0 / out[i].v[0].z - w[0] * 256.0 / w[2], dy = out[i].v[0].y * 256.0 / out[i].v[0].z - w[1] * 256.0 / w[2];
                const double d = sqrt(dx * dx + dy * dy);
                if (d > o[k].dev) o[k].dev = d;
                if (d > 1.0) {   /* the screen extent of the faces more than a game pixel off (x' 256 / z' + 160, y' 256 / z'), to tell on-screen from off */
                    o[k].nd++;
                    for (int v = 0; v < out[i].n; v++) if (out[i].v[v].z > 0) {
                        const double qx = out[i].v[v].x * 256.0 / out[i].v[v].z + 160.0, qy = out[i].v[v].y * 256.0 / out[i].v[v].z;
                        if (qx < o[k].bx0) o[k].bx0 = qx; if (qx > o[k].bx1) o[k].bx1 = qx; if (qy < o[k].by0) o[k].by0 = qy; if (qy > o[k].by1) o[k].by1 = qy;
                    }
                }
            }
        }
        if (out[i].n >= 1 && out[i].v[0].z > 65536) { o[k].sx += (double)out[i].v[0].x * 256.0 / out[i].v[0].z + 160.0; o[k].sy += (double)out[i].v[0].y * 256.0 / out[i].v[0].z; o[k].ns++; }
    }
    {   unsigned nd = 0; double sx = 0, inv = 0;      /* the far aircraft dots (owner F7FD) of the nearer scene and the first one's place and depth scale */
        for (size_t i = 0; i < nr->n; i++) if (nr->prim[i].owner == 0xFFFFF7FDu) { if (!nd && out[i].v[0].z > 0) { sx = (double)out[i].v[0].x * 256.0 / out[i].v[0].z + 160.0; inv = out[i].inv_depth_scale; } nd++; }
        fprintf(stderr, "[s2-fardot] pic %u t %.3f dots %u x %.2f inv %g code %d", pic, t, nd, sx, inv, nd ? -1 : -2); fputc(10, stderr);
    }
    fprintf(stderr, "[s2-path] pic %u t %.3f nb %d eye %u %u h %d att %d %d %d view %d %d %d h %d objects %d", pic, t, nb, nr->eye[0], nr->eye[1], nr->height, nr->cam[9], nr->cam[10], nr->cam[11], view ? view->attitude[0] : 0, view ? view->attitude[1] : 0, view ? view->attitude[2] : 0, view ? view->height : 0, no);
    for (int k = 0; k < no; k++) {
        fprintf(stderr, " | m %u r %u", o[k].model, o[k].req);
        for (int c = 0; c < 9; c++) if (o[k].c[c]) fprintf(stderr, " p%d:%u", c, o[k].c[c]);
        if (o[k].ns) fprintf(stderr, " at %.2f %.2f", o[k].sx / o[k].ns, o[k].sy / o[k].ns);
        fprintf(stderr, " zmin %.1f scale %g dev %.2f", o[k].zmin, o[k].scale, o[k].dev);
        if (o[k].nd) fprintf(stderr, " devfaces %u box x %.1f..%.1f y %.1f..%.1f", o[k].nd, o[k].bx0, o[k].bx1, o[k].by0, o[k].by1);
    }
    fputc(10, stderr);
}
static int s2_u64_cmp(const void *x, const void *y) { const uint64_t a = *(const uint64_t *)x, b = *(const uint64_t *)y; return a < b ? -1 : a > b; }
int remaster_live_stage2_blend(remaster_live *r, const remaster_frame_copy *a, const remaster_frame_copy *b, const remaster_stage2_pairs *pr, double t,
                               const rerun_forward_view *view, interp_marker_view *marker_view)
{
    if (marker_view) marker_view->valid = 0;
    if (!r || !r->deferred || !a || !b || !pr || !a->n || !b->n || pr->na != a->n || pr->nb != b->n) return 0;
    /* With a camera for the actual display time, keep the interval's older
     * scene until the boundary. An extrapolated picture already uses that
     * same scene as the newer member of the preceding pair. */
    static int stable_nb = -1;         /* F117_STAGE2_STABLE_NB=0 (experiment): switch scenes at t 0.5 as before even with a target view */
    if (stable_nb < 0) { const char *e = getenv("F117_STAGE2_STABLE_NB"); stable_nb = !e || atoi(e) != 0; }
    const int stable_terrain = stable_nb && view && a->have_cam && a->forward && b->have_cam && b->forward;
    const int nb = t >= (stable_terrain ? 1.0 : 0.5);
    const remaster_frame_copy *nr = nb ? b : a, *fr = nb ? a : b;
    const int *match = nb ? pr->ba : pr->ab;
    const double wf = nb ? 1.0 - t : t;                       /* how far the nearer step's vertices move towards the other step */
    remaster_frame *o = &r->staged;
    const double bt_all = now_ms();
    g_blend_t[2] = 0;
    if (o->cap < nr->n) {               /* half as much again, not exactly the count: an exact growth moved the whole output (about 18 MB at 70,000 primitives, 3.6-4 ms) in a third to a half of the late flight's pictures after 9 G */
        const size_t cap = s2_grow_cap(nr->n);
        remaster_prim *q = remaster_prim_realloc(o->prim, cap);
        if (!q) return 0;
        o->prim = q; o->cap = cap;
        g_blend_t[2] = now_ms() - bt_all;
    }
    int have_view;
    {   /* the blend of each primitive is independent of the others: on the host's helper threads when it gave them */
        stage2_blend_job job = { nr, fr, match, wf, o->prim, 0 };
        s2_job_reproj(&job, a, b, pr, t, nb);
        have_view = job.have_view = s2_terrain_view(&job, view, marker_view);
        {   /* F117_STAGE2_VIEW_STATIC=0: models that stay still in the world keep the scene-pair camera (the first version) */
            static int view_static = -1;
            if (view_static < 0) { const char *e = getenv("F117_STAGE2_VIEW_STATIC"); view_static = !(e && atoi(e) == 0); }
            job.view_static = view_static;
            const double bt0 = now_ms();
            job.obj_moving = s2_rigid_objects(&job);       /* after the camera fields: each model object still or moving as a whole */
            g_blend_t[0] = now_ms() - bt0;
        }
        static int path_log = -1; static size_t path_cap;
        if (path_log < 0) path_log = getenv("F117_STAGE2_PATH_LOG") != NULL;
        if (path_log && nr->n > path_cap) { free(g_s2_path); path_cap = nr->n + nr->n / 2; g_s2_path = (uint8_t *)calloc(path_cap, 1); if (!g_s2_path) path_cap = 0; }
        const double bt1 = now_ms();
        const int used_parts = ((g_blend_run ? g_blend_run : g_s2_run) && g_s2_parts > 1 && nr->n >= 2048) ? g_s2_parts : 1;
        if (used_parts > 1) (g_blend_run ? g_blend_run : g_s2_run)(stage2_blend_part, &job, used_parts);
        else { job.parts = 1; stage2_blend_part(&job, 0); }
        g_blend_t[1] = now_ms() - bt1;
        if (used_parts <= 16) {
            r->staged_proj_min = nr->n;
            r->staged_max_serial = 0;
            memset(r->staged_proj_owner, 0, sizeof r->staged_proj_owner);
            for (int p = 0; p < used_parts; p++) {
                if (job.part_stat[p].max_serial > r->staged_max_serial) r->staged_max_serial = job.part_stat[p].max_serial;
                if (job.part_stat[p].proj_min < r->staged_proj_min) r->staged_proj_min = job.part_stat[p].proj_min;
                if (job.part_stat[p].proj_has) {
                    for (unsigned s = 0; s < RERUN_PROJECTILE_COUNT; s++)
                        if (job.part_stat[p].proj_has & (1u << s)) r->staged_proj_owner[s] = job.part_stat[p].proj_owner[s];
                }
            }
            r->staged_proj_indexed = 1;
        } else {
            r->staged_proj_indexed = 0;
        }
        if (path_log && g_s2_path) s2_path_report(nr, o->prim, g_s2_path, t, nb, view, &job);
    }
    o->n = nr->n;
    {   /* F117_STAGE2_PAIRSTAT=1 (diagnostic): per blended picture, the nearer step's primitives by kind: paired, unpaired with no primitive of the same key in the other step
         * (vertex count, colour, face or mesh item changed), unpaired although that key exists (refused by the window, the move limit or the depth scale) */
        static int stat = -1;
        if (stat < 0) stat = getenv("F117_STAGE2_PAIRSTAT") != NULL;
        if (stat) {
            uint64_t *keys = (uint64_t *)malloc((fr->n ? fr->n : 1) * sizeof *keys);
            if (keys) {
                for (size_t i = 0; i < fr->n; i++) keys[i] = stage2_pkey(&fr->prim[i]);
                qsort(keys, fr->n, sizeof *keys, s2_u64_cmp);
                unsigned c[3][3] = {{0}};
                for (size_t i = 0; i < nr->n; i++) {
                    const int kd = nr->prim[i].kind >= 0 && nr->prim[i].kind < 3 ? nr->prim[i].kind : 0;
                    if (match[i] >= 0) { c[kd][0]++; continue; }
                    const uint64_t k = stage2_pkey(&nr->prim[i]);
                    size_t lo = 0, hi = fr->n;
                    while (lo < hi) { const size_t mid = lo + (hi - lo) / 2; if (keys[mid] < k) lo = mid + 1; else hi = mid; }
                    c[kd][lo < fr->n && keys[lo] == k ? 2 : 1]++;
                }
                fprintf(stderr, "[s2-pairstat] t %.3f near %c n %zu/%zu poly %u/%u/%u lines %u/%u/%u dots %u/%u/%u\n", t, nb ? 'b' : 'a', nr->n, fr->n,
                        c[0][0], c[0][1], c[0][2], c[1][0], c[1][1], c[1][2], c[2][0], c[2][1], c[2][2]);
                free(keys);
            }
        }
    }
    int32_t tmp[BAND_REC_FINE];
    memset(tmp, 0, sizeof tmp);
    int bn = have_view ? s2_view_bands(nr, view, tmp) : 0;
    if (!bn && a->have_band && b->have_band) bn = band_blend(a->band, BAND_REC_BASE, b->band, BAND_REC_BASE, t, tmp, BAND_REC_FINE);
    memset(r->staged_band, 0, sizeof r->staged_band);
    if (bn > 0) memcpy(r->staged_band, tmp, sizeof tmp); else memcpy(r->staged_band, nr->band, sizeof r->staged_band);
    r->staged_have_band = nr->have_band;
    r->staged_have_cam = 0;
    r->staged_forward = 0;
    r->staged_complete = nr->complete;
    r->staged_projectiles = nr->projectiles;
    memcpy(r->staged_origin, nr->origin, sizeof r->staged_origin); memcpy(r->staged_window, nr->window, sizeof r->staged_window);
    r->staged_hud_at = nr->hud_at; r->staged_hud_set = 1;
    r->have_staged = o->n > 0; r->copy_open = 1;
    g_blend_t[3] = now_ms() - bt_all;
    {   /* F117_BLEND_TIMING=MS (diagnostic): a blend call over MS: the primitives, the parts, the object vote, the parallel blend, the output growth (realloc), the whole call */
        static double lim = -2; if (lim < -1) { const char *e = getenv("F117_BLEND_TIMING"); lim = e ? atof(e) : -1; }
        if (lim >= 0 && g_blend_t[3] > lim)
            fprintf(stderr, "[blend-timing] prims %zu parts %d pool %s view %d: vote %.2f ms, blend %.2f ms, grow %.2f ms, call %.2f ms\n", nr->n, g_s2_parts, g_blend_run ? "blend" : g_s2_run ? "copy" : "none", have_view, g_blend_t[0], g_blend_t[1], g_blend_t[2], g_blend_t[3]);
    }
    return 1;
}

unsigned remaster_stage2_projectile_slots(const remaster_frame_copy *a, const remaster_frame_copy *b,
                                          const machine_t *live)
{
    /* Every projectile either step scene drew as a model (it was close: the
     * far ones are dots and blend as dots), and every one inside the
     * post-hit window (VGAME 6F1B keeps it flying for 2*S ticks), is redrawn
     * at the picture's own time for as long as that holds, so it never
     * switches between the blended pair and a reposed copy. */
    const unsigned hit = rerun_hit_projectiles(live);
    unsigned slots = 0;
    for (unsigned slot = 0; slot < RERUN_PROJECTILE_COUNT; slot++) {
        const unsigned bit = 1u << slot;
        if ((hit & bit) || a->projectiles.key[slot].ring || b->projectiles.key[slot].ring) slots |= bit;
    }
    return slots;
}

int remaster_stage2_add_projectiles(remaster_live *r, const remaster_live *pass, unsigned slots)
{
    if (!r || !r->have_staged || !pass || !pass->frame_complete) return 0;
    remaster_frame_settle(&r->staged, NULL, 1); remaster_frame_settle((remaster_frame *)&pass->frame, NULL, 1);
    size_t add = 0;
    unsigned drawn = 0;
    for (size_t i = 0; i < pass->frame.n; i++) {
        const unsigned slot = pass->frame.prim[i].projectile;
        if (slot && (slots & (1u << (slot - 1)))) { drawn |= 1u << (slot - 1); add++; }
    }
    if (add && memcmp(r->staged_origin, pass->origin, sizeof pass->origin)) return 0;
    static int proj_tail = -1;
    if (proj_tail < 0) { const char *e = getenv("F117_STAGE2_PROJ_TAIL"); proj_tail = !(e && atoi(e) == 0); }
    const int use_tail = proj_tail && r->staged_proj_indexed && r->staged_proj_min <= r->staged.n;
    /* R52: when the restricted projectile copy completed cleanly with 0 drawn
     * model primitives (the projectile left range/view at pose_t), strip any
     * stale faces for those slots from the blended scene instead of returning 0
     * and triggering a full synchronous legacy machine copy on the main thread. */
    if (!add) {
        remaster_frame *f = &r->staged;
        const size_t start = use_tail ? r->staged_proj_min : 0;
        if (start >= f->n) return 1;
        size_t write = start;
        long hud = r->staged_hud_at;
        for (size_t i = start; i < f->n; i++) {
            if ((long)i == r->staged_hud_at) hud = (long)write;
            const remaster_prim *p = &f->prim[i];
            if (p->projectile && (slots & (1u << (p->projectile - 1)))) continue;
            f->prim[write++] = *p;
        }
        f->n = write;
        if (r->staged_hud_at >= 0) r->staged_hud_at = hud > (long)write ? (long)write : hud;
        return 1;
    }

    remaster_frame *f = &r->staged;
    uint32_t owner[RERUN_PROJECTILE_COUNT] = {0};
    uint32_t max_serial = 0;
    if (use_tail) {
        max_serial = r->staged_max_serial;
        memcpy(owner, r->staged_proj_owner, sizeof owner);
    } else {
        for (size_t i = 0; i < f->n; i++) {
            const remaster_prim *p = &f->prim[i];
            const uint32_t serial = p->owner >> 12;
            if (serial != 0xFFFFFu && serial > max_serial) max_serial = serial;
            if (p->projectile) owner[p->projectile - 1] = serial;
        }
    }
    for (unsigned slot = 0; slot < RERUN_PROJECTILE_COUNT; slot++) {
        if (!(drawn & (1u << slot)) || owner[slot]) continue;
        if (max_serial == 0xFFFFEu) return 0;   /* the legacy copy can handle a wrapped scene */
        owner[slot] = ++max_serial;
    }
    if (f->n + add > f->cap) {
        const size_t cap = s2_grow_cap(f->n + add);
        remaster_prim *prim = remaster_prim_realloc(f->prim, cap);
        if (!prim) return 0;
        f->prim = prim;
        f->cap = cap;
    }

    const size_t start = use_tail ? r->staged_proj_min : 0;
    size_t write = start, insert = SIZE_MAX, hud = (use_tail && r->staged_hud_at >= 0 && (size_t)r->staged_hud_at < start) ? (size_t)r->staged_hud_at : f->n;
    for (size_t i = start; i < f->n; i++) {
        if ((long)i == r->staged_hud_at) hud = write;
        const remaster_prim *p = &f->prim[i];
        if (p->projectile && (drawn & (1u << (p->projectile - 1)))) {
            if (insert == SIZE_MAX) insert = write;
            continue;
        }
        f->prim[write++] = *p;
    }
    if (hud > write) hud = write;
    if (insert == SIZE_MAX) insert = hud;
    memmove(f->prim + insert + add, f->prim + insert, (write - insert) * sizeof *f->prim);
    size_t at = insert;
    for (size_t i = 0; i < pass->frame.n; i++) {
        remaster_prim p = pass->frame.prim[i];
        if (!p.projectile || !(drawn & (1u << (p.projectile - 1)))) continue;
        p.owner = (owner[p.projectile - 1] << 12) | (p.owner & 0xFFFu);
        f->prim[at++] = p;
    }
    f->n = write + add;
    if (r->staged_hud_at >= 0) r->staged_hud_at = (long)(hud + (insert <= hud ? add : 0));
    return 1;
}

/* The greedy, order-preserving pairing of the diagnostic: primitive i of `x` with the first unused primitive of `y` with the same (model, kind, vertex count, colour word); -1 when none. */
static double blend_pos(const remaster_prim *p, int axis)
{
    const double z = p->v[0].z > 65536 ? (double)p->v[0].z : 65536.0;
    return 256.0 * (axis ? (double)p->v[0].y : (double)p->v[0].x) / z;
}

static void pair_by_key(const remaster_frame_copy *x, const remaster_frame_copy *y, int *match)
{
    /* For each primitive of x, the unused primitive of y with the same (model, kind, vertex count, colour word) whose first vertex is nearest on the screen: the first of several identical
     * ones (the windows of one building) is not necessarily the right one. */
    unsigned char *used = (unsigned char *)calloc(y->n ? y->n : 1, 1);
    for (size_t i = 0; i < x->n; i++) {
        match[i] = -1;
        if (!used) continue;
        double best = 1e300; int bj = -1;
        const double xa = blend_pos(&x->prim[i], 0), ya = blend_pos(&x->prim[i], 1);
        for (size_t j = 0; j < y->n; j++) {
            if (used[j] || y->prim[j].model != x->prim[i].model || y->prim[j].kind != x->prim[i].kind || y->prim[j].n != x->prim[i].n || y->prim[j].colour_word != x->prim[i].colour_word) continue;
            if (y->prim[j].face != x->prim[i].face) continue;        /* the same face of the same model */
            const double dx = blend_pos(&y->prim[j], 0) - xa, dy = blend_pos(&y->prim[j], 1) - ya, d = dx * dx + dy * dy;
            if (d < best) { best = d; bj = (int)j; }
        }
        if (bj >= 0) { used[bj] = 1; match[i] = bj; }
    }
    free(used);
}

void remaster_blend_report(const remaster_frame_copy *a, const remaster_frame_copy *b, const remaster_frame_copy *at, double t)
{
    /* error buckets, in game pixels: below 0.25, 0.5, 1, 2, 4, and 4 or more; for all vertices in front of the camera (all) and those more than 4 near-plane distances out (far) */
    static unsigned calls; static double sum_pair; static unsigned long long hist[2][6]; static unsigned long long tsplit[3][2];   /* vertices and gross errors by t: below 0.15, middle, above 0.85 */ static unsigned long long by_model[1024][3];   /* vertices, 4 or more off, and primitives by model */
    if (!a->n || !b->n || !at->n) return;
    int *ab = (int *)malloc(a->n * sizeof *ab), *aat = (int *)malloc(a->n * sizeof *aat);
    if (!ab || !aat) { free(ab); free(aat); return; }
    pair_by_key(a, b, ab);
    pair_by_key(a, at, aat);
    size_t paired = 0;
    for (size_t i = 0; i < a->n; i++) {
        if (ab[i] < 0 || aat[i] < 0) continue;
        const remaster_prim *pa = &a->prim[i], *pb = &b->prim[ab[i]], *pc = &at->prim[aat[i]];
        paired++;
        for (int v = 0; v < pa->n && v < pb->n && v < pc->n; v++) {
            const double bx = pa->v[v].x + t * ((double)pb->v[v].x - pa->v[v].x), by = pa->v[v].y + t * ((double)pb->v[v].y - pa->v[v].y), bz = pa->v[v].z + t * ((double)pb->v[v].z - pa->v[v].z);
            if (bz < 65536.0 || pc->v[v].z < 65536) continue;
            const double sx = 256.0 * bx / bz, sy = 256.0 * by / bz, cx = 256.0 * pc->v[v].x / pc->v[v].z, cy = 256.0 * pc->v[v].y / pc->v[v].z;
            const double e = sqrt((sx - cx) * (sx - cx) + (sy - cy) * (sy - cy));
            const int k = e < 0.25 ? 0 : e < 0.5 ? 1 : e < 1.0 ? 2 : e < 2.0 ? 3 : e < 4.0 ? 4 : 5;
            hist[0][k]++;
            { const int ti = t < 0.15 ? 0 : t > 0.85 ? 2 : 1; tsplit[ti][0]++; if (k == 5) tsplit[ti][1]++; }
            by_model[pa->model & 1023][0]++; if (k == 5) by_model[pa->model & 1023][1]++;
            if (bz > 4.0 * 65536.0 && pc->v[v].z > 4 * 65536) hist[1][k]++;
        }
    }
    sum_pair += a->n ? (double)paired / (double)a->n : 0.0;
    if (++calls % 30 == 1) {
        for (int g = 0; g < 2; g++) {
            unsigned long long tot = 0; for (int k = 0; k < 6; k++) tot += hist[g][k];
            if (!tot) continue;
            fprintf(stderr, "[blend-check] %u frames, %.1f%% of primitives paired in all three; %s vertices (%llu): error in game pixels < 0.25: %.1f%%, < 0.5: %.1f%%, < 1: %.1f%%, < 2: %.1f%%, < 4: %.1f%%, 4 or more: %.1f%%\n",
                    calls, 100.0 * sum_pair / calls, g ? "far" : "all", tot, 100.0 * (double)hist[g][0] / (double)tot, 100.0 * (double)hist[g][1] / (double)tot, 100.0 * (double)hist[g][2] / (double)tot,
                    100.0 * (double)hist[g][3] / (double)tot, 100.0 * (double)hist[g][4] / (double)tot, 100.0 * (double)hist[g][5] / (double)tot);
        }
    }
    if (calls % 30 == 1)
        fprintf(stderr, "[blend-check] 4 or more game pixels off, by t: below 0.15: %.2f%% of %llu vertices; 0.15 to 0.85: %.2f%% of %llu; above 0.85: %.2f%% of %llu\n",
                tsplit[0][0] ? 100.0 * (double)tsplit[0][1] / (double)tsplit[0][0] : 0.0, tsplit[0][0], tsplit[1][0] ? 100.0 * (double)tsplit[1][1] / (double)tsplit[1][0] : 0.0, tsplit[1][0],
                tsplit[2][0] ? 100.0 * (double)tsplit[2][1] / (double)tsplit[2][0] : 0.0, tsplit[2][0]);
    if (calls % 30 == 1) {                           /* the models with the most vertices off by four pixels or more */
        unsigned top[6] = { 0 }; unsigned long long topn[6] = { 0 };
        for (unsigned m2 = 0; m2 < 1024; m2++)
            for (int q = 0; q < 6; q++)
                if (by_model[m2][1] > topn[q]) { for (int r2 = 5; r2 > q; r2--) { top[r2] = top[r2 - 1]; topn[r2] = topn[r2 - 1]; } top[q] = m2; topn[q] = by_model[m2][1]; break; }
        fprintf(stderr, "[blend-check] models with the most vertices 4 or more game pixels off (of their vertices):");
        for (int q = 0; q < 6; q++) if (topn[q]) fprintf(stderr, " %u: %llu of %llu (%.0f%%);", top[q], topn[q], by_model[top[q]][0], 100.0 * (double)topn[q] / (double)by_model[top[q]][0]);
        fprintf(stderr, "\n");
    }
    free(ab); free(aat);
}

/* F117_BLEND_CHECK with F117_STAGE2_TRUTH=1 (diagnostic, R45): Stage 2's own pairing and blend of the copies at t = 0 and t = 1, judged against the copy at t. For each blended
 * primitive, the distance in game pixels from its first vertex to the nearest primitive of the same key in the copy at t; the same for the nearer step held unblended, for scale.
 * Split by kind (polygons; lines and dots) and by paired or unpaired; a large error with a partner is a wrong partner, a large one without is a snap. */
static double s2t_dist(const remaster_prim *p, const remaster_prim *q)
{
    const double px = blend_pos(p, 0), py = blend_pos(p, 1), qx = blend_pos(q, 0), qy = blend_pos(q, 1);
    return sqrt((px - qx) * (px - qx) + (py - qy) * (py - qy));
}
typedef struct { uint64_t key; uint32_t i; } s2t_key;
static int s2t_dcmp(const void *x, const void *y) { const double a = *(const double *)x, b = *(const double *)y; return a < b ? -1 : a > b; }
static int s2t_cmp(const void *x, const void *y) { const s2t_key *a = (const s2t_key *)x, *b = (const s2t_key *)y; return a->key < b->key ? -1 : a->key > b->key; }
static double s2t_nearest(const remaster_prim *p, const remaster_frame_copy *at, const s2t_key *keys)
{
    const uint64_t k = stage2_pkey(p);
    size_t lo = 0, hi = at->n;
    while (lo < hi) { const size_t mid = lo + (hi - lo) / 2; if (keys[mid].key < k) lo = mid + 1; else hi = mid; }
    double best = 1e9;
    for (size_t j = lo; j < at->n && keys[j].key == k; j++) { const double d = s2t_dist(p, &at->prim[keys[j].i]); if (d < best) best = d; }
    return best;
}
void remaster_stage2_truth_report(const remaster_frame_copy *a, const remaster_frame_copy *b, const remaster_frame_copy *at, double t)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("F117_STAGE2_MESH_KEY"); g_stage2_mesh_key = e && atoi(e) != 0; on = getenv("F117_STAGE2_TRUTH") != NULL; }
    if (!on || !a->n || !b->n || !at->n) return;
    static unsigned calls;
    {   /* the three copies' view matrices and attitudes, for fitting the game's rotation convention */
        static unsigned logged;
        if (logged < 400 && a->have_cam && b->have_cam && at->have_cam) {
            logged++;
            const remaster_frame_copy *c3[3] = { a, b, at };
            fprintf(stderr, "[s2-cam] t %.4f", t);
            for (int q = 0; q < 3; q++) { fprintf(stderr, " |"); for (int w = 0; w < 12; w++) fprintf(stderr, " %d", c3[q]->cam[w]); }
            fprintf(stderr, "%s", "\n");
        }
    }
    /* [blended kind 0 poly / 1 light][0 paired, 1 unpaired][bucket < 0.5, < 1, < 2, < 4, < 16, >= 16]; [kind][bucket] for the nearer step held */
    static unsigned long long h[2][2][6], hold[2][6];
    remaster_stage2_pairs *pr = remaster_stage2_pairs_new();
    s2t_key *keys = (s2t_key *)malloc(at->n * sizeof *keys);
    remaster_prim *out = (remaster_prim *)malloc((a->n > b->n ? a->n : b->n) * sizeof *out);
    if (pr && keys && out && remaster_stage2_pair(pr, a, b)) {
        for (size_t j = 0; j < at->n; j++) { keys[j].key = stage2_pkey(&at->prim[j]); keys[j].i = (uint32_t)j; }
        qsort(keys, at->n, sizeof *keys, s2t_cmp);
        const int nb = t >= 0.5;
        const remaster_frame_copy *nr = nb ? b : a, *fr = nb ? a : b;
        const int *match = nb ? pr->ba : pr->ab;
        stage2_blend_job job = { nr, fr, match, nb ? 1.0 - t : t, out, 1 };
        s2_job_reproj(&job, a, b, pr, t, nb);
        stage2_blend_part(&job, 0);
        static double sv[4096]; size_t ns = 0;
        for (size_t i = 0; i < nr->n; i++) {
            const int kd = nr->prim[i].kind == SCENE_POLYGON ? 0 : 1;
            if (nr->prim[i].v[0].z <= 65536 || out[i].v[0].z <= 65536) continue;      /* behind or at the near plane: no screen position */
            const double e = s2t_nearest(&out[i], at, keys), eh = s2t_nearest(&nr->prim[i], at, keys);
            const int k = e < 0.1 ? 0 : e < 0.25 ? 1 : e < 0.5 ? 2 : e < 1 ? 3 : e < 4 ? 4 : 5, kh = eh < 0.1 ? 0 : eh < 0.25 ? 1 : eh < 0.5 ? 2 : eh < 1 ? 3 : eh < 4 ? 4 : 5;
            h[kd][match[i] < 0][k]++;
            hold[kd][kh]++;
            {   /* by depth scale: count, within 0.5, 4 or more */
                static double cs[16]; static unsigned long long cn[16][3]; static int ncs;
                const double sc = nr->prim[i].inv_depth_scale > 0 ? nr->prim[i].inv_depth_scale : 1.0;
                int ci = 0; while (ci < ncs && cs[ci] != sc) ci++;
                if (ci == ncs && ncs < 16) cs[ncs++] = sc;
                if (ci < 16) { cn[ci][0]++; if (e < 0.5) cn[ci][1]++; if (e >= 4) cn[ci][2]++; }
                if (i + 1 == nr->n && (calls + 1) % 30 == 0)
                    for (int q2 = 0; q2 < ncs; q2++) fprintf(stderr, "[s2-truth-scale] scale %.6g: %llu, <0.5 %.1f%%, >=4 %.1f%%, in travel %d\n", cs[q2], cn[q2][0], 100.0 * cn[q2][1] / cn[q2][0], 100.0 * cn[q2][2] / cn[q2][0], s2_cls_find(pr, cs[q2]) >= 0);
            }
            if (match[i] >= 0 && ns < 4096) {   /* how far along its own a-to-b path the truth is, for primitives that move more than 4 game pixels in the step */
                const remaster_prim *pa = nb ? &fr->prim[match[i]] : &nr->prim[i], *pb = nb ? &nr->prim[i] : &fr->prim[match[i]];
                const double ax = blend_pos(pa, 0), ay = blend_pos(pa, 1), dx = blend_pos(pb, 0) - ax, dy = blend_pos(pb, 1) - ay, L2 = dx * dx + dy * dy;
                if (L2 > 16.0) {
                    double tx = 0, ty = 0, td = 1e9; const uint64_t k3 = stage2_pkey(pa);
                    const double ex = ax + t * dx, ey = ay + t * dy;      /* the truth nearest the linear guess */
                    size_t lo2 = 0, hi2 = at->n;
                    while (lo2 < hi2) { const size_t mid = lo2 + (hi2 - lo2) / 2; if (keys[mid].key < k3) lo2 = mid + 1; else hi2 = mid; }
                    for (size_t j = lo2; j < at->n && keys[j].key == k3; j++) { const remaster_prim *c = &at->prim[keys[j].i]; const double qx = blend_pos(c, 0) - ex, qy = blend_pos(c, 1) - ey; if (qx * qx + qy * qy < td) { td = qx * qx + qy * qy; tx = blend_pos(c, 0); ty = blend_pos(c, 1); } }
                    if (td < 1e8) sv[ns++] = ((tx - ax) * dx + (ty - ay) * dy) / L2;
                }
            }
            {   /* examples of the worst: the nearer step's place, its partner's, the blend, and the nearest in the copy at t */
                static int shown;
                if (e >= 4 && shown < 60 && (calls % 7) == 0) {
                    shown++;
                    const remaster_prim *q = match[i] >= 0 ? &fr->prim[match[i]] : NULL;
                    double bx = 0, by = 0, bd = 1e9; const uint64_t k2 = stage2_pkey(&out[i]);
                    for (size_t j = 0; j < at->n; j++) if (stage2_pkey(&at->prim[j]) == k2) { const double d = s2t_dist(&out[i], &at->prim[j]); if (d < bd) { bd = d; bx = blend_pos(&at->prim[j], 0); by = blend_pos(&at->prim[j], 1); } }
                    double cx = 0, cy = 0, cd = 1e9;            /* the other step's same-key primitive nearest to the truth: the partner it should perhaps have had */
                    for (size_t j = 0; j < fr->n; j++) if (stage2_pkey(&fr->prim[j]) == k2) { const double d = sqrt((blend_pos(&fr->prim[j], 0) - bx) * (blend_pos(&fr->prim[j], 0) - bx) + (blend_pos(&fr->prim[j], 1) - by) * (blend_pos(&fr->prim[j], 1) - by)); if (d < cd) { cd = d; cx = blend_pos(&fr->prim[j], 0); cy = blend_pos(&fr->prim[j], 1); } }
                    fprintf(stderr, "[s2-truth-ex] t %.3f %s kind %d n %d model %d z %.1f: near (%.1f,%.1f) partner %s(%.1f,%.1f) blend (%.1f,%.1f) truth (%.1f,%.1f) err %.1f; other step nearest truth (%.1f,%.1f)\n",
                            t, nb ? "b" : "a", nr->prim[i].kind, nr->prim[i].n, nr->prim[i].model, nr->prim[i].v[0].z / 65536.0, blend_pos(&nr->prim[i], 0), blend_pos(&nr->prim[i], 1),
                            q ? "" : "none ", q ? blend_pos(q, 0) : 0.0, q ? blend_pos(q, 1) : 0.0, blend_pos(&out[i], 0), blend_pos(&out[i], 1), bx, by, e, cx, cy);
                }
            }
        }
        if (pr->have_delta && a->have_cam && b->have_cam) {   /* the model check: step a's paired primitives reprojected to step b (t = 1) against their partners */
            static unsigned long long mk[16][4]; static double mcs[16]; static int mncs; static unsigned mcalls;
            s2_cam ca2, cb2;
            s2_cam_at(a->cam, a->cam, 0.0, &ca2); s2_cam_at(b->cam, b->cam, 0.0, &cb2);
            for (size_t i = 0; i < a->n; i++) {
                const int j2 = pr->ab[i];
                if (j2 < 0 || !s2_reprojectable(a, i) || a->prim[i].v[0].z <= 65536 || b->prim[j2].v[0].z <= 65536) continue;
                const double sc = a->prim[i].inv_depth_scale > 0 ? a->prim[i].inv_depth_scale : 1.0;
                const int c = s2_cls_find(pr, sc);
                if (c < 0) continue;
                double w[3]; remaster_v3 v; remaster_prim pp = a->prim[i];
                s2_to_world(&ca2, &a->prim[i].v[0], w);
                for (int x = 0; x < 3; x++) w[x] -= pr->delta[c][x];
                s2_to_view(&cb2, w, &v); pp.v[0] = v;
                const double e = s2t_dist(&pp, &b->prim[j2]);
                int ci = 0; while (ci < mncs && mcs[ci] != sc) ci++;
                if (ci == mncs && mncs < 16) mcs[mncs++] = sc;
                if (ci < 16) { mk[ci][0]++; if (e < 0.5) mk[ci][1]++; if (e < 2) mk[ci][2]++; if (e >= 16) mk[ci][3]++; }
            }
            if (mcalls == 40 || mcalls == 120) {   /* one frame's pairs, for fitting offline: cams, then scale and the first vertices of a and its partner */
                static int dumped;
                FILE *df = fopen(dumped++ ? "s2_pairs_2.txt" : "s2_pairs_1.txt", "w");
                if (df) {
                    for (int w2 = 0; w2 < 12; w2++) fprintf(df, "%d ", a->cam[w2]);
                    fprintf(df, "%s", "\n");
                    for (int w2 = 0; w2 < 12; w2++) fprintf(df, "%d ", b->cam[w2]);
                    fprintf(df, "%s", "\n");
                    for (size_t i = 0; i < a->n; i++) {
                        const int j2 = pr->ab[i];
                        if (j2 < 0 || !s2_reprojectable(a, i)) continue;
                        const remaster_prim *p3 = &a->prim[i], *q3 = &b->prim[j2];
                        fprintf(df, "%g %d %d %d %d %d %d %d %d\n", p3->inv_depth_scale > 0 ? p3->inv_depth_scale : 1.0, p3->model, p3->v[0].x, p3->v[0].y, p3->v[0].z, q3->v[0].x, q3->v[0].y, q3->v[0].z, p3->kind);
                    }
                    fclose(df);
                }
            }
            if (++mcalls % 30 == 0)
                for (int q2 = 0; q2 < mncs; q2++) fprintf(stderr, "[s2-model] scale %.6g: a reprojected to b against the partner: %llu, <0.5 %.1f%%, <2 %.1f%%, >=16 %.1f%% (wrong partners or moving things)\n",
                                                        mcs[q2], mk[q2][0], 100.0 * mk[q2][1] / mk[q2][0], 100.0 * mk[q2][2] / mk[q2][0], 100.0 * mk[q2][3] / mk[q2][0]);
        }
        if (ns >= 8) {   /* this frame: t, and the quartiles of the truth's place along the a-to-b path (t when the motion is even) */
            qsort(sv, ns, sizeof *sv, s2t_dcmp);
            fprintf(stderr, "[s2-truth-t] t %.3f along p25 %.3f p50 %.3f p75 %.3f (%zu moving)\n", t, sv[ns / 4], sv[ns / 2], sv[3 * ns / 4], ns);
        }
        if (++calls % 30 == 0) {
            static const char *kn[2] = { "poly", "lights" };
            for (int kd = 0; kd < 2; kd++) {
                for (int u = 0; u < 3; u++) {
                    const unsigned long long *x = u < 2 ? h[kd][u] : hold[kd];
                    unsigned long long tot = 0; for (int q = 0; q < 6; q++) tot += x[q];
                    if (!tot) continue;
                    fprintf(stderr, "[s2-truth] %u frames %s %-8s %8llu: <0.1 %.1f%% <0.25 %.1f%% <0.5 %.1f%% <1 %.1f%% <4 %.2f%% >=4 %.2f%%\n", calls, kn[kd], u == 0 ? "paired" : u == 1 ? "unpaired" : "held",
                            tot, 100.0 * x[0] / tot, 100.0 * x[1] / tot, 100.0 * x[2] / tot, 100.0 * x[3] / tot, 100.0 * x[4] / tot, 100.0 * x[5] / tot);
                }
            }
        }
    }
    remaster_stage2_pairs_free(pr); free(keys); free(out);
}

/* The picture-space check: the scene the copy produced at t (r's completed frame) and the scene built by blending the copies at t = 0 and t = 1, each drawn by the same CPU scene renderer into
 * the wide canvas, and compared pixel for pixel. Unpaired primitives of the first step are kept when t is under a half, those of the second added when it is not. */
void remaster_blend_picture_check(remaster_live *r, const machine_t *m, int n, int tw, const remaster_frame_copy *a, const remaster_frame_copy *b, double t)
{
    if (!r || !r->have_done || !a->n || tw < 320 * n) return;
    const int h = 200 * n, xoff = (tw - 320 * n) / 2;
    const size_t px = (size_t)tw * h;
    int *ab = (int *)malloc(a->n * sizeof *ab);
    unsigned char *bused = (unsigned char *)calloc(b->n ? b->n : 1, 1);
    remaster_frame bf; memset(&bf, 0, sizeof bf);
    bf.prim = (remaster_prim *)malloc((a->n + b->n + 1) * sizeof *bf.prim);
    uint32_t *col1 = (uint32_t *)malloc(px * 4), *col2 = (uint32_t *)malloc(px * 4);
    if (!ab || !bused || !bf.prim || !col1 || !col2) { free(ab); free(bused); free(bf.prim); free(col1); free(col2); return; }
    pair_by_key(a, b, ab);
    for (size_t i = 0; i < a->n; i++) {
        remaster_prim p = a->prim[i];
        if (ab[i] >= 0) {
            const remaster_prim *q = &b->prim[ab[i]];
            bused[ab[i]] = 1;
            for (int v = 0; v < p.n && v < q->n; v++) {
                p.v[v].x = (int32_t)((double)p.v[v].x + t * ((double)q->v[v].x - p.v[v].x));
                p.v[v].y = (int32_t)((double)p.v[v].y + t * ((double)q->v[v].y - p.v[v].y));
                p.v[v].z = (int32_t)((double)p.v[v].z + t * ((double)q->v[v].z - p.v[v].z));
            }
            p.inv_depth_scale = a->prim[i].inv_depth_scale + t * (q->inv_depth_scale - a->prim[i].inv_depth_scale);
            bf.prim[bf.n++] = p;
        } else if (t < 0.5) bf.prim[bf.n++] = p;
    }
    if (t >= 0.5) for (size_t j = 0; j < b->n; j++) if (!bused[j]) bf.prim[bf.n++] = b->prim[j];
    bf.cap = bf.n;

    static struct { void *p; size_t cap; } pool[9];
    const size_t need = px * 4;
    for (int k = 0; k < 9; k++) {
        if (pool[k].cap < need) { void *q = realloc(pool[k].p, need); if (!q) goto done; pool[k].p = q; pool[k].cap = need; }
    }
    for (int pass = 0; pass < 2; pass++) {
        remaster_target tg;
        memset(&tg, 0, sizeof tg);
        tg.w = tw; tg.h = h;
        tg.color = (uint32_t *)pool[0].p; tg.inv_z = (float *)pool[1].p; tg.index = (uint16_t *)pool[2].p; tg.owner = (uint32_t *)pool[5].p;
        tg.line_strong = (uint32_t *)pool[3].p; tg.line_tmp_z = (float *)pool[4].p;
        tg.stroke_z = (float *)pool[6].p; tg.stroke_owner = (uint32_t *)pool[7].p; tg.stroke_aux_x = (float *)pool[8].p; tg.stroke_aux_y = (float *)pool[8].p;
        tg.inv_depth_scale = 1.0;
        const remaster_frame *fr = pass ? &bf : &r->done;
        scene_job sj = { m, tg, fr, r->done_band, r->done_have_band, 1, 1, 0, r->done_origin, r->done_window, (double)n, (double)xoff };
        sj.timing = NULL;
        run_parts(scene_rows_part, &sj, 1);
        memcpy(pass ? col2 : col1, tg.color, px * 4);
    }
    {
        static unsigned calls; static unsigned long long total, differ, big; static unsigned long long frames_clean;
        size_t d = 0, bg = 0;
        for (size_t i = 0; i < px; i++)
            if (col1[i] != col2[i]) {
                d++;
                int mx = 0;
                for (int sh = 0; sh < 24; sh += 8) { int dd = (int)(col1[i] >> sh & 255) - (int)(col2[i] >> sh & 255); if (dd < 0) dd = -dd; if (dd > mx) mx = dd; }
                if (mx > 32) bg++;
            }
        total += px; differ += d; big += bg; if (d * 1000 < px) frames_clean++;
        if (++calls % 30 == 1)
            fprintf(stderr, "[blend-picture] %u frames (t %.2f, %zu blended primitives against %zu): the blended scene differs from the copy's in %.3f%% of pixels over all frames (%.3f%% by more than 32 levels); "
                            "this frame %zu of %zu; %.0f%% of frames differ in under 0.1%% of their pixels\n",
                    calls, t, bf.n, r->done.n, 100.0 * (double)differ / (double)total, 100.0 * (double)big / (double)total, d, px, 100.0 * (double)frames_clean / calls);
    }
done:
    free(ab); free(bused); free(bf.prim); free(col1); free(col2);
}

remaster_frame_copy *g_live_ring[8];
unsigned long long g_live_ring_steps;

/* How many of the live steps kept (the newest first, 0 the latest) the copy `c` reproduces exactly (same primitive count, models, colours and vertices); -1 when none. */
int remaster_live_ring_match(const remaster_frame_copy *c, int *which_similar, size_t *similar_prims)
{
    int best_sim = -1; size_t best_n = 0;
    for (unsigned age = 0; age < 8 && age < g_live_ring_steps; age++) {
        const remaster_frame_copy *l = g_live_ring[(g_live_ring_steps - 1 - age) % 8];
        if (!l) continue;
        size_t same = 0;
        for (size_t i = 0; i < c->n; i++) {                              /* the copy's primitive i exists in the live step, vertex for vertex, wherever it sits */
            const remaster_prim *p = &c->prim[i];
            for (size_t j = 0; j < l->n; j++) {
                const remaster_prim *q = &l->prim[j];
                if (q->model != p->model || q->n != p->n || q->colour_word != p->colour_word || q->kind != p->kind) continue;
                if (!memcmp(q->v, p->v, sizeof(remaster_v3) * (size_t)(p->n < 16 ? p->n : 16))) { same++; break; }
            }
        }
        if (l->n == c->n && same == c->n) return (int)age;
        if (same > best_n) { best_n = same; best_sim = (int)age; }
    }
    if (which_similar) *which_similar = best_sim;
    if (similar_prims) *similar_prims = best_n;
    return -1;
}

size_t remaster_frame_copy_prims(const remaster_frame_copy *c) { return c ? c->n : 0; }
