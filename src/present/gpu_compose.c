/* gpu_compose.c - the Remastered composite on the GPU (gpu_compose.h, docs/gpu-compositor.md). The setup is the offline tools' (gpu_stage, gpu_polys, gpu_strokes,
 * gpu_replace): the CPU clips and projects the polygons and strokes, splits them into triangles and bins them into 16 x 16 tiles with the weights evaluated in
 * double at each tile's first pixel; the passes are the shaders in src/present/gpu. */
#include "hw_layers.h"
#include "hw_vertex.h"
#include "gpu_compose.h"
#include "gpu_device.h"
#include "palette_fade.h"
#include "drawlist.h"
#include "diagtag.h"
#include "tls.h"
#include "atom.h"

#define STROKE_WORDS 24     /* words of one stroke record (strokes_x.hlsl: the same stride) */
#include "exact.h"
#include "decal_faces.h"
#include "square_pen.h"
#include "remaster_eval.h"
#include <SDL3/SDL.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef F117_GPU_TIMESTAMPS
#include <windows.h>
#include "gpu_timestamps.h"
#endif

#define TILE 16
#define GSETS 2             /* buffer sets and CPU scratch sets: a picture's setup works in one of them */
#define SETUP_CHUNKS 32     /* the classify loop's record ranges (more than threads, for balance) */
#define MAX_POLY 16

typedef struct { double x, y, z; } dv3;
typedef struct { double x, y, iz; } sv;

typedef struct { SDL_GPUBuffer *buf; Uint32 cap; } gbuf;
enum { HK_POLY, HK_LINE, HK_ZRESET, HK_AND, HK_OR, HK_STIP, HK_DOT, HK_GROUND, HK_GROUND_TIE, HK_UNDER, HK_OBJ, HK_GROUND_OBJ, HK_LINE_GROUND, HK_POINT, HK_EDGE_UNDER, HK_EDGE_NEAR, HK_EDGE_LAST, HK_EDGE_LAST_GROUND, HK_N, HK_FAR };   /* HK_OBJ: a polygon of an object (owner not 0, not ground): stencil bit 2 marks it; HK_GROUND_OBJ: ground over such a pixel */

typedef struct {
    float a1, b1, a2, b2, ciz, diz1, diz2;
    uint32_t w7, paint_index, paint_owner, kind;
    double cx, cy, a1d, b1d, a2d, b2d;
    int bbox[4];
    long long dbase, dpx, dpy, dox, doy;   /* exact depth: the inverse-depth plane (exact.h) */
    long long q[6], area;           /* exact coverage: the vertices snapped to 1/256 px (ax, ay, bx, by, cx, cy) and twice the signed area */
} ctri;
typedef struct { ctri *t; size_t n, cap; } clist;

typedef struct { void *p; size_t n, cap; } vec;     /* a growing array of bytes */
#define HW_CHUNKS 48              /* more than threads: the nearest scenery costs several times the farthest */
typedef struct { vec poly, line, info, point, seg; int fail, late_palette_unsafe, pt_x0, pt_y0, pt_x1, pt_y1, has_pt, cut, head_cut; uint32_t from, to, line_from, line_to; float box[4]; /* what the batch being made covers */ } hw_chunk;   /* one slice of the records' vertices, built on a setup thread (hw_begin) */

/* The CPU setup's lists and arrays for one picture: the classified triangles, the per-chunk lists they are merged from, the decal face list and the words packed for the upload. */
typedef struct {
    clist polys, strokes;
    clist cpoly[SETUP_CHUNKS], cstroke[SETUP_CHUNKS];     /* the classify loop's per-chunk lists, merged in order into polys and strokes */
    vec cword[SETUP_CHUNKS];
    decal_face_cache faces;
    vec band_words, poly_words, poly_ents, poly_off, stroke_tri_words, stroke_ents, stroke_off, stroke_words;
    SDL_AtomicInt cdone[SETUP_CHUNKS];                    /* classify chunk k is finished (the face list thread reads the chunks in order as they finish) */
    int faces_early;                                      /* the face list thread was started by the classify, before it ran */
    struct { SDL_Thread *th; SDL_Semaphore *go, *done; int quit, running, chunks; } fth;      /* this set's decal face list thread */
} gscratch;

typedef struct { uint64_t key; int w, y0, y1; const uint8_t *src, *tag; SDL_GPUBuffer *bs, *bt; } grows;   /* step A: a picture upload's rows (gpu_compose_set_rows) */

/* One picture's GPU resources and bookkeeping. The compositor keeps two sets so that the setup of the next picture (a second thread, Part B pipeline) can fill one while the
 * first still holds the GPU's work of the previous picture; which set a call uses is the calling thread's (gpu_compose_use_set), 0 unless it says otherwise. */
typedef struct {
    gbuf bt, pt, pe, po, pal, st, se, so, sw, hid, tf, src, tag, dac;
    gbuf colour, index_, invz, owner, strokez, outpix;
    SDL_GPUTransferBuffer *up, *down;
    Uint32 up_cap, down_cap;
    double setup_ms, gpu_ms, copy_ms, wait_ms;
    SDL_GPUFence *lazy_fence;               /* F117_GPU_LAZY_FENCE: the last compose on this set was submitted and not waited for; waited for before the set is used again */
#ifdef F117_GPU_TIMESTAMPS
    void *profile;
    FILE *profile_log;
    uint64_t profile_frame;
    int profile_pending, profile_failed;   /* 1 recording, 2 submitted and ready to read after its fence */
#endif
    int begun, hw_used, hw_resolved, hw_exported; /* gpu_compose_begin has run and gpu_compose_finish has not; HW path state */
    gpu_compose_in params;                  /* the begun frame's replace parameters (the pointers in it are not kept) */
    Uint32 pbytes, game_bytes;
    size_t npix_game;
    SDL_GPUTransferBuffer *up2;             /* the game's picture, tags and palette, uploaded by the second half */
    grows rows_next, rows_last;   /* step A (gpu_compose_set_rows) */
    uint64_t rows_part, rows_whole;
    int canvas_picture;                     /* the next finish's picture covers the canvas (gpu_compose_set_canvas_picture) */
    const void *hud_s; int hud_n;           /* GPU step A: the strokes for the next finish (gpu_compose_set_strokes) */
    SDL_GPUBuffer *hud_buf; SDL_GPUTransferBuffer *hud_up; Uint32 hud_cap;
    Uint32 up2_cap;
    Uint64 t_begin;
    struct {                                /* the hardware-rasterised path's (F117_HW_RASTER) per-set resources */
        SDL_GPUTexture *pt[4], *tout, *tpal, *dpt, *edge[2], *surf; int w, h, edge_dirty;
        SDL_GPUBuffer *vb, *far_vtx_vb, *far_inst_vb; Uint32 vcap, far_vtx_cap, far_inst_cap;
        SDL_GPUTransferBuffer *up, *far_up; Uint32 upcap, far_up_cap;
        SDL_GPUTransferBuffer *up_other; Uint32 upcap_other;      /* the picture before's, which the card may still be reading (hw_late_wait) */
        vec v, seg, piece, work;            /* piece, work: hw_join_layers */
        vec joined;
        hw_chunk ch[HW_CHUNKS];
    } hw;
    gscratch sc;                            /* this picture's CPU setup lists (Part B, 16 November 2026: per set, so two pictures' setups can run at once) */
} gset;

struct gpu_compose {
    char shader_dir[512];
    struct { int tried, ok, point_instances; SDL_GPUGraphicsPipeline *pipe[HK_N], *rpipe, *far_pipe; SDL_GPUComputePipeline *pexport, *preplace_tex; SDL_GPUSampler *smp; } hw;
    SDL_GPUDevice *dev;
    SDL_GPUComputePipeline *p_bands, *p_polys, *p_strokes, *p_replace, *p_present, *p_hud;
    int own_device;
    SDL_GPUTexture *targets[2];
    int cur_write, last_written;
    int tgt_w, tgt_h;
    SDL_GPUTransferBuffer *tgt_down;
    SDL_GPUFence *warmup_fence;
    int warmup_done, warmup_load;        /* the loading screen's GPU work: passes in the next batch */
    Uint64 warmup_at;                    /* when the last batch was handed over */
    int first_submitted;
    gset set[GSETS];
    Uint32 pix_cap;
    int said;
#ifdef F117_GPU_TIMESTAMPS
    void *(*profile_list)(SDL_GPUCommandBuffer *);
    int profile_lazy;
#endif
};

static F117_TLS int g_set_tls;
void gpu_compose_use_set(int k) { g_set_tls = k % GSETS; }
/* F117_SETUP_SLOW diagnostic: the phases of the last setup this thread ran: classify, bin, pack, buffers, copy (ms), triangles, MB uploaded */
static F117_TLS double g_last_phase[9];
void gpu_compose_last_phases(double out[9]) { for (int k = 0; k < 9; k++) out[k] = g_last_phase[k]; }
#define GS(g) (&(g)->set[g_set_tls])
#define SC(g) (&GS(g)->sc)

static void profile_init(gpu_compose *g)
{
#ifdef F117_GPU_TIMESTAMPS
    const char *path = getenv("F117_GPU_TIMESTAMP_LOG");
    if (!path || !*path) return;
    if (strcmp(SDL_GetGPUDeviceDriver(g->dev), "direct3d12") ||
        getenv("F117_GPU_PASS_TIMES") || getenv("F117_GPU_PRESENT_SPLIT")) {
        fprintf(stderr, "[gpu-timestamp] unsupported backend or split-pass diagnostic\n");
        return;
    }
    HMODULE module = GetModuleHandleW(L"SDL3.dll");
    if (!module) { fprintf(stderr, "[gpu-timestamp] SDL module unavailable\n"); return; }
    void *(*device)(SDL_GPUDevice *) = (void *(*)(SDL_GPUDevice *))GetProcAddress(module, "F117_GPUProfileDevice");
    void *(*queue)(SDL_GPUDevice *) = (void *(*)(SDL_GPUDevice *))GetProcAddress(module, "F117_GPUProfileQueue");
    g->profile_list = (void *(*)(SDL_GPUCommandBuffer *))GetProcAddress(module, "F117_GPUProfileCommandList");
    if (!device || !queue || !g->profile_list) {
        fprintf(stderr, "[gpu-timestamp] optional SDL profiling bridge unavailable\n");
        return;
    }
    const char *lazy = getenv("F117_GPU_TIMESTAMP_LAZY");
    g->profile_lazy = lazy && atoi(lazy) != 0;
    for (int i = 0; i < GSETS; i++) {
        gset *s = &g->set[i];
        char other_path[1024];
        if (i && snprintf(other_path, sizeof other_path, "%s.set%d", path, i) >= (int)sizeof other_path) break;
        s->profile = f117_timestamp_create(device(g->dev), queue(g->dev));
        if (s->profile) s->profile_log = fopen(i ? other_path : path, "w");
        if (!s->profile_log) {
            f117_timestamp_destroy(s->profile); s->profile = NULL;
            fprintf(stderr, "[gpu-timestamp] query resources or output unavailable on set %d\n", i);
            break;
        }
        fputs(getenv("F117_FRAME_TIMING") ? "from,to,gpu_ms,frame,gap_before_ms,start_ms\n" : "from,to,gpu_ms\n", s->profile_log);
    }
#else
    (void)g;
#endif
}

static void profile_mark(gpu_compose *g, SDL_GPUCommandBuffer *cb, const char *label)
{
#ifdef F117_GPU_TIMESTAMPS
    gset *s = GS(g);
    if (s->profile && !f117_timestamp_mark(s->profile, g->profile_list(cb), label))
        { s->profile_failed = 1; fprintf(stderr, "[gpu-timestamp] query marker failed: %s\n", label); }
#else
    (void)g; (void)cb; (void)label;
#endif
}

static void profile_resolve(gpu_compose *g, SDL_GPUCommandBuffer *cb)
{
#ifdef F117_GPU_TIMESTAMPS
    gset *s = GS(g);
    if (s->profile && !f117_timestamp_resolve(s->profile, g->profile_list(cb))) s->profile_failed = 1;
#else
    (void)g; (void)cb;
#endif
}

#ifdef F117_GPU_TIMESTAMPS
static void profile_read(gset *s)
{
    if (!s->profile || s->profile_pending != 2) return;
    if (s->profile_failed || !f117_timestamp_read_after_fence(s->profile, s->profile_log, s->profile_frame)) {
        fprintf(stderr, "[gpu-timestamp] invalid sample; profiling disabled for this set\n");
        f117_timestamp_destroy(s->profile); s->profile = NULL;
    }
    s->profile_pending = 0;
}
#endif

static void say(gpu_compose *g, const char *msg)
{
    if (g->said) return;
    g->said = 1;
    fprintf(stderr, "[gpu-compose] %s\n", msg);
}

static void *vec_reserve(vec *v, size_t bytes)
{
    if (v->cap < bytes) { size_t c = v->cap ? v->cap : 1024; while (c < bytes) c *= 2; void *q = realloc(v->p, c); if (!q) return NULL; v->p = q; v->cap = c; }
    v->n = bytes;
    return v->p;
}

static int gbuf_ensure(SDL_GPUDevice *dev, gbuf *b, SDL_GPUBufferUsageFlags usage, Uint32 bytes)
{
    if (bytes < 256) bytes = 256;
    if (b->buf && b->cap >= bytes) return 1;
    if (b->buf) SDL_ReleaseGPUBuffer(dev, b->buf);
    Uint32 cap = b->cap ? b->cap : 4096;
    while (cap < bytes) cap *= 2;
    SDL_GPUBufferCreateInfo bi = { usage, cap, 0 };
    b->buf = SDL_CreateGPUBuffer(dev, &bi);
    b->cap = b->buf ? cap : 0;
    return b->buf != NULL;
}

static SDL_GPUComputePipeline *load_pipeline(SDL_GPUDevice *dev, const char *dir, const char *name, Uint32 ro, Uint32 rw, Uint32 rw_tex, Uint32 tx, Uint32 ty)
{
    size_t size = 0;
    SDL_GPUShaderFormat format;
    void *code = gpu_program_load(dev, dir, name, &size, &format);
    if (!code) return NULL;
    SDL_GPUComputePipelineCreateInfo ci;
    memset(&ci, 0, sizeof ci);
    ci.code = (const Uint8 *)code; ci.code_size = size; ci.entrypoint = gpu_program_entry(format, "main"); ci.format = format;
    ci.num_readonly_storage_buffers = ro; ci.num_readwrite_storage_buffers = rw; ci.num_readwrite_storage_textures = rw_tex; ci.num_uniform_buffers = 1;
    ci.threadcount_x = tx; ci.threadcount_y = ty; ci.threadcount_z = 1;
    SDL_GPUComputePipeline *p = SDL_CreateGPUComputePipeline(dev, &ci);
    SDL_free(code);
    return p;
}

static int hw_on(void);
static int hw_init(gpu_compose *g);
static int has_exact(const gpu_compose *g) { return g->p_bands && g->p_polys && g->p_strokes; }

static gpu_compose *compose_new(SDL_GPUDevice *device, const char *shader_dir, int own)
{
    {   /* the adapter the compositor runs on (a different GPU rounds a few pixels differently: the CPU-vs-GPU shots compare at exactly 0) */
        const SDL_PropertiesID pr = SDL_GetGPUDeviceProperties(device);
        fprintf(stderr, "[gpu-compose] device: %s, driver: %s %s\n", SDL_GetStringProperty(pr, SDL_PROP_GPU_DEVICE_NAME_STRING, "?"), SDL_GetStringProperty(pr, SDL_PROP_GPU_DEVICE_DRIVER_NAME_STRING, "?"), SDL_GetStringProperty(pr, SDL_PROP_GPU_DEVICE_DRIVER_VERSION_STRING, "?")); }
    gpu_compose *g = (gpu_compose *)calloc(1, sizeof *g);
    if (!g) return NULL;
    g->dev = device;
    g->own_device = own;
    snprintf(g->shader_dir, sizeof g->shader_dir, "%s", shader_dir ? shader_dir : ".");
    g->p_bands = load_pipeline(g->dev, shader_dir, "gpu_bands_x", 1, 4, 0, 64, 1);
    g->p_polys = load_pipeline(g->dev, shader_dir, "gpu_polys_x", 4, 4, 0, 16, 16);
    g->p_strokes = load_pipeline(g->dev, shader_dir, "gpu_strokes_x", 4, 6, 0, 16, 16);
    g->p_replace = load_pipeline(g->dev, shader_dir, "gpu_replace", 4, 4, 0, 16, 16);
    g->p_hud = load_pipeline(g->dev, shader_dir, "gpu_hud_strokes", 3, 1, 0, 16, 16);      /* optional: F117_GPU_HUD falls back without it */
    g->p_present = load_pipeline(g->dev, shader_dir, "gpu_present", 1, 0, 1, 16, 16);
    if (!g->p_replace) { gpu_compose_destroy(g); return NULL; }
    /* The three exact programs work in 64-bit numbers, which not every card has (docs/porting.md). Hardware drawing does without them. */
    const int hw = hw_on() && hw_init(g);
    if (!has_exact(g)) {
        fprintf(stderr, "[gpu-compose] the exact programs are missing or refused by this device%s\n", hw ? ": hardware drawing only" : "");
        if (!hw) { gpu_compose_destroy(g); return NULL; }
    }
    profile_init(g);
    return g;
}

gpu_compose *gpu_compose_create(const char *shader_dir)
{
    if (!SDL_WasInit(SDL_INIT_VIDEO) && !SDL_InitSubSystem(SDL_INIT_VIDEO)) return NULL;
    SDL_GPUDevice *dev = gpu_device_open();
    if (!dev) return NULL;
    gpu_compose *g = gpu_device_stand_in(dev) ? NULL : compose_new(dev, shader_dir, 1);
    if (!g) SDL_DestroyGPUDevice(dev);
    return g;
}

gpu_compose *gpu_compose_create_on(SDL_GPUDevice *device, const char *shader_dir)
{
    return device ? compose_new(device, shader_dir, 0) : NULL;
}

static F117_TLS uint64_t g_timing_frame, g_max_poll_ns, g_poll_ns, g_cleanup_ns, g_readback_ns;
static F117_TLS double g_fence_wait_ms;   /* the last lazy_fence_wait's time on this thread (worker timing, R101) */
void gpu_compose_timing_frame(uint64_t id)
{
    g_timing_frame = id;
    g_max_poll_ns = g_poll_ns = g_cleanup_ns = g_readback_ns = 0;
    g_fence_wait_ms = 0;
}
uint64_t gpu_compose_poll_ns(void) { return g_poll_ns; }
uint64_t gpu_compose_cleanup_ns(void) { return g_cleanup_ns; }
uint64_t gpu_compose_readback_ns(void) { return g_readback_ns; }
uint64_t gpu_compose_max_poll_ns(void) { return g_max_poll_ns; }
double gpu_compose_fence_wait_ms(void) { return g_fence_wait_ms; }
static void lazy_fence_wait_impl(gpu_compose *g);
static void lazy_fence_wait(gpu_compose *g)
{
    const Uint64 t0 = SDL_GetTicksNS();
    g_max_poll_ns = g_poll_ns = g_cleanup_ns = g_readback_ns = 0;
    lazy_fence_wait_impl(g);
    g_fence_wait_ms = (double)(SDL_GetTicksNS() - t0 - g_cleanup_ns - g_readback_ns) / 1e6;
}
static void lazy_fence_wait_impl(gpu_compose *g)
{
    if (!GS(g)->lazy_fence) return;
    const Uint64 poll_start = g_timing_frame ? SDL_GetTicksNS() : 0;
    static int poll_on = -1;
    if (poll_on < 0) { const char *e = getenv("F117_GPU_FENCE_POLL"); poll_on = !(e && atoi(e) == 0); }
    if (poll_on) {
        /* Poll with SDL_QueryGPUFence (lock-free ID3D12Fence::GetCompletedValue)
         * before SDL_WaitForGPUFences so we do not sleep while holding D3D12's
         * submitLock behind vsync and stall present or the other worker slot. */
        const Uint64 t0 = SDL_GetTicksNS();
        while (!SDL_QueryGPUFence(g->dev, GS(g)->lazy_fence)) {
            if (SDL_GetTicksNS() - t0 > 500000000ull) break;
            const Uint64 before = g_timing_frame ? SDL_GetTicksNS() : 0;
            SDL_DelayNS(250000);
            if (g_timing_frame) {
                const Uint64 elapsed = SDL_GetTicksNS() - before;
                if (elapsed > g_max_poll_ns) g_max_poll_ns = elapsed;
            }
        }
    }
    if (g_timing_frame) g_poll_ns = SDL_GetTicksNS() - poll_start;
    SDL_WaitForGPUFences(g->dev, true, &GS(g)->lazy_fence, 1);
    const Uint64 cleanup = g_timing_frame ? SDL_GetTicksNS() : 0;
    SDL_ReleaseGPUFence(g->dev, GS(g)->lazy_fence);
    GS(g)->lazy_fence = NULL;
    if (g_timing_frame) g_cleanup_ns = SDL_GetTicksNS() - cleanup;
#ifdef F117_GPU_TIMESTAMPS
    profile_read(GS(g));
    if (g_timing_frame) g_readback_ns = SDL_GetTicksNS() - cleanup - g_cleanup_ns;
#endif
}

static void setup_pool_shutdown(void);
static void faces_thread_shutdown(gpu_compose *g);
static int faces_start_chunks(gpu_compose *g);

void gpu_compose_finish_profile(gpu_compose *g)
{
#ifdef F117_GPU_TIMESTAMPS
    if (!g || !g->set[0].profile_log) return;
    SDL_WaitForGPUIdle(g->dev);
    for (int i = 0; i < GSETS; i++) {
        gset *s = &g->set[i];
        profile_read(s);
        f117_timestamp_destroy(s->profile);
        s->profile = NULL;
        if (s->profile_log) fclose(s->profile_log);
        s->profile_log = NULL;
    }
#else
    (void)g;
#endif
}

int gpu_compose_can_instance(const gpu_compose *g)
{
    return g && g->hw.ok && g->hw.far_pipe;
}

void gpu_compose_destroy(gpu_compose *g)
{
    if (!g) return;
    if (g->dev) {
        SDL_WaitForGPUIdle(g->dev);
        for (int si = 0; si < 2; si++) if (g->set[si].lazy_fence) { SDL_ReleaseGPUFence(g->dev, g->set[si].lazy_fence); g->set[si].lazy_fence = NULL; }
        if (g->warmup_fence) { SDL_ReleaseGPUFence(g->dev, g->warmup_fence); g->warmup_fence = NULL; }
    }
    gpu_compose_finish_profile(g);
    if (g->dev) {
        for (int si = 0; si < 2; si++) {
            gset *q = &g->set[si];
            gbuf *all[] = { &q->bt, &q->pt, &q->pe, &q->po, &q->pal, &q->st, &q->se, &q->so, &q->sw, &q->hid, &q->tf, &q->src, &q->tag, &q->dac,
                            &q->colour, &q->index_, &q->invz, &q->owner, &q->strokez, &q->outpix };
            for (size_t i = 0; i < sizeof all / sizeof *all; i++) if (all[i]->buf) SDL_ReleaseGPUBuffer(g->dev, all[i]->buf);
            if (q->up) SDL_ReleaseGPUTransferBuffer(g->dev, q->up);
            if (q->down) SDL_ReleaseGPUTransferBuffer(g->dev, q->down);
            if (q->up2) SDL_ReleaseGPUTransferBuffer(g->dev, q->up2);
            for (int k = 0; k < 4; k++) if (q->hw.pt[k]) SDL_ReleaseGPUTexture(g->dev, q->hw.pt[k]);
            if (q->hw.tout) SDL_ReleaseGPUTexture(g->dev, q->hw.tout);
            if (q->hw.tpal) SDL_ReleaseGPUTexture(g->dev, q->hw.tpal);
            if (q->hw.dpt) SDL_ReleaseGPUTexture(g->dev, q->hw.dpt);
            for (int e = 0; e < 2; e++) if (q->hw.edge[e]) SDL_ReleaseGPUTexture(g->dev, q->hw.edge[e]);
            if (q->hw.surf) SDL_ReleaseGPUTexture(g->dev, q->hw.surf);
            if (q->hw.far_vtx_vb) SDL_ReleaseGPUBuffer(g->dev, q->hw.far_vtx_vb);
            if (q->hw.far_inst_vb) SDL_ReleaseGPUBuffer(g->dev, q->hw.far_inst_vb);
            if (q->hw.vb) SDL_ReleaseGPUBuffer(g->dev, q->hw.vb);
            if (q->hw.up) SDL_ReleaseGPUTransferBuffer(g->dev, q->hw.up);
            if (q->hw.up_other) SDL_ReleaseGPUTransferBuffer(g->dev, q->hw.up_other);
            free(q->hw.v.p);
            free(q->hw.seg.p); free(q->hw.piece.p); free(q->hw.work.p); free(q->hw.joined.p);
            for (int ck = 0; ck < HW_CHUNKS; ck++) {
                free(q->hw.ch[ck].poly.p); free(q->hw.ch[ck].line.p);
                free(q->hw.ch[ck].info.p); free(q->hw.ch[ck].point.p);
                free(q->hw.ch[ck].seg.p);
            }
        }
        for (int k = 0; k < HK_N; k++) if (g->hw.pipe[k]) SDL_ReleaseGPUGraphicsPipeline(g->dev, g->hw.pipe[k]);
        if (g->hw.far_pipe) SDL_ReleaseGPUGraphicsPipeline(g->dev, g->hw.far_pipe);
        if (g->hw.rpipe) SDL_ReleaseGPUGraphicsPipeline(g->dev, g->hw.rpipe);
        if (g->hw.pexport) SDL_ReleaseGPUComputePipeline(g->dev, g->hw.pexport);
        if (g->hw.preplace_tex) SDL_ReleaseGPUComputePipeline(g->dev, g->hw.preplace_tex);
        if (g->hw.smp) SDL_ReleaseGPUSampler(g->dev, g->hw.smp);
        if (g->p_bands) SDL_ReleaseGPUComputePipeline(g->dev, g->p_bands);
        if (g->p_polys) SDL_ReleaseGPUComputePipeline(g->dev, g->p_polys);
        if (g->p_strokes) SDL_ReleaseGPUComputePipeline(g->dev, g->p_strokes);
        if (g->p_replace) SDL_ReleaseGPUComputePipeline(g->dev, g->p_replace);
        if (g->p_hud) SDL_ReleaseGPUComputePipeline(g->dev, g->p_hud);
        if (g->p_present) SDL_ReleaseGPUComputePipeline(g->dev, g->p_present);
        for (int k = 0; k < 2; k++) if (g->targets[k]) SDL_ReleaseGPUTexture(g->dev, g->targets[k]);
        if (g->tgt_down) SDL_ReleaseGPUTransferBuffer(g->dev, g->tgt_down);
        if (g->own_device) SDL_DestroyGPUDevice(g->dev);
    }
    faces_thread_shutdown(g);
    setup_pool_shutdown();
    for (int si = 0; si < GSETS; si++) {
        gscratch *sc = &g->set[si].sc;
        free(sc->faces.words);
        free(sc->polys.t); free(sc->strokes.t);
        for (int k = 0; k < SETUP_CHUNKS; k++) { free(sc->cpoly[k].t); free(sc->cstroke[k].t); free(sc->cword[k].p); }
        free(sc->band_words.p); free(sc->poly_words.p); free(sc->poly_ents.p); free(sc->poly_off.p);
        free(sc->stroke_tri_words.p); free(sc->stroke_ents.p); free(sc->stroke_off.p); free(sc->stroke_words.p);
    }
    free(g);
}

void gpu_compose_times(const gpu_compose *g, double *setup_ms, double *gpu_ms, double *copy_ms)
{
    if (copy_ms) *copy_ms = g ? GS(g)->copy_ms : 0.0;
    if (setup_ms) *setup_ms = g ? GS(g)->setup_ms : 0.0;
    if (gpu_ms) *gpu_ms = g ? GS(g)->gpu_ms : 0.0;
}

double gpu_compose_wait_ms(const gpu_compose *g)
{
    return g ? GS(g)->wait_ms : 0.0;
}

/* ---- CPU setup ---- */

/* Exact coverage (remaster_raster.c, on by default, F117_RASTER_EXACT=0 turns it off; docs/gpu-compositor.md "Step 2 design"): the same integers the CPU's itri_covers tests, handed to the shaders. */
static int exact_on(void)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("F117_RASTER_EXACT"); on = !(e && *e == '0'); }
    return on;
}

static void put64(uint32_t *w, long long v) { const uint64_t u = (uint64_t)v; w[0] = (uint32_t)u; w[1] = (uint32_t)(u >> 32); }

/* words 0 to 11 of wd: for the three edges (a to b, b to c, c to a) the change of the edge value per pixel in x and in y, as int64; word 12: 1 when the area is positive */
static void put_exact_steps(uint32_t *wd, const ctri *tr)
{
    for (int k = 0; k < 3; k++) {
        const long long xi = tr->q[2 * k], yi = tr->q[2 * k + 1], xj = tr->q[(2 * k + 2) % 6], yj = tr->q[(2 * k + 3) % 6];
        put64(wd + 4 * k, -(yj - yi) * 256);
        put64(wd + 4 * k + 2, (xj - xi) * 256);
    }
    wd[12] = tr->area > 0 ? 1u : 0u;
}

/* the three edge values at the centre of the tile's first pixel, as int64 */
static void put_exact_origin(uint32_t *en, const ctri *tr, int tx, int ty)
{
    const long long px = (long long)tx * TILE * 256 + 128, py = (long long)ty * TILE * 256 + 128;
    for (int k = 0; k < 3; k++) {
        const long long xi = tr->q[2 * k], yi = tr->q[2 * k + 1], xj = tr->q[(2 * k + 2) % 6], yj = tr->q[(2 * k + 3) % 6];
        put64(en + 2 * k, EX_SUB(EX_MUL(xj - xi, py - yi), EX_MUL(yj - yi, px - xi)));
    }
}

/* Exact mode: whether any pixel centre of tile (tx, ty) can be covered by the snapped triangle, from the same int64 edge values as ex_covers. */
static int tile_touches_exact(const ctri *tr, int tx, int ty)
{
    const int pos = tr->area > 0;
    for (int k = 0; k < 3; k++) {
        const long long xi = tr->q[2 * k], yi = tr->q[2 * k + 1], xj = tr->q[(2 * k + 2) % 6], yj = tr->q[(2 * k + 3) % 6];
        long long best = 0; int first = 1;
        for (int cy2 = 0; cy2 < 2; cy2++)
            for (int cx2 = 0; cx2 < 2; cx2++) {
                const long long px = ((long long)tx * TILE + cx2 * (TILE - 1)) * 256 + 128, py = ((long long)ty * TILE + cy2 * (TILE - 1)) * 256 + 128;
                long long e = EX_SUB(EX_MUL(xj - xi, py - yi), EX_MUL(yj - yi, px - xi));
                if (!pos) e = -e;
                if (first || e > best) { best = e; first = 0; }
            }
        if (best < 0) return 0;
    }
    return 1;
}

/* Diagnostic cycle counters for the classify loop (F117_REMASTER_TIMING prints them): 0 bands, 1 polygons, 2 strokes, 3 depth planes, 4 snapped vertices, 5 the whole loop. */
#if defined(_MSC_VER)
#include <intrin.h>
#define CYC() (g_cyc_on ? __rdtsc() : 0ull)
#else
#define CYC() 0ull
#endif
static int g_cyc_on;
static unsigned long long g_cyc[6], g_cnt[6];
/* Part B (13 November 2026): the counters run only with F117_CLASSIFY_COUNTERS set (g_cyc_on, read once a picture in gpu_compose_begin). They used to run on
 * every polygon, stroke and vertex on every classify thread: locked adds on the same few cache lines, which kept the classify from scaling past about 8 threads. */
#define CADD(a, i, v) do { if (g_cyc_on) atom_add64(&(a)[i], (v)); } while (0)
/* read once per picture in gpu_compose_begin (the classify loop can run on several threads) */
static int g_q_check, g_plane_check;
/* The plane setup as it was before ex_llround and ex_pow2 (llround and ldexp), for F117_BIN_CHECK=1 to compare the depth-only setup with. */
static void planes_ref(ex_planes *p, const ex_tri *t, const double v[EX_PLANES][3])
{
    const double xa = (double)t->q[0] / 256.0, ya = (double)t->q[1] / 256.0, xb = (double)t->q[2] / 256.0, yb = (double)t->q[3] / 256.0;
    const double xc = (double)t->q[4] / 256.0, yc = (double)t->q[5] / 256.0;
    const double d = (xb - xa) * (yc - ya) - (xc - xa) * (yb - ya);
    long long mx = t->q[0], my = t->q[1];
    if (t->q[2] < mx) mx = t->q[2];
    if (t->q[4] < mx) mx = t->q[4];
    if (t->q[3] < my) my = t->q[3];
    if (t->q[5] < my) my = t->q[5];
    p->ox = ex_floor_div256(mx); p->oy = ex_floor_div256(my);
    for (int k = 0; k < EX_PLANES; k++) {
        const double scale = ldexp(1.0, k == 0 ? EX_SCALE_IZ : EX_SCALE_RGB);
        const double gx = ((v[k][1] - v[k][0]) * (yc - ya) - (v[k][2] - v[k][0]) * (yb - ya)) / d;
        const double gy = ((v[k][2] - v[k][0]) * (xb - xa) - (v[k][1] - v[k][0]) * (xc - xa)) / d;
        const double b0 = v[k][0] + gx * ((double)p->ox + 0.5 - xa) + gy * ((double)p->oy + 0.5 - ya);
        double r0 = b0 * scale, r1 = gx * scale, r2 = gy * scale;
        if (!(r0 > -9.0e18)) r0 = -9.0e18;
        if (!(r0 < 9.0e18)) r0 = 9.0e18;
        if (!(r1 > -9.0e18)) r1 = -9.0e18;
        if (!(r1 < 9.0e18)) r1 = 9.0e18;
        if (!(r2 > -9.0e18)) r2 = -9.0e18;
        if (!(r2 < 9.0e18)) r2 = 9.0e18;
        p->base[k] = (uint64_t)llround(r0); p->px[k] = (uint64_t)llround(r1); p->py[k] = (uint64_t)llround(r2);
    }
}

static int c_add(clist *l, uint32_t w7, uint32_t paint_index, uint32_t paint_owner, uint32_t kind, sv a, sv b, sv c, int w, int h)
{
    if (exact_on() && ex_outside(a.x, a.y, b.x, b.y, c.x, c.y)) {       /* the same guard-band clip as remaster_raster.c, from the same exact.h code */
        const ex_vtx in[3] = { { a.x, a.y, { a.iz, 0, 0, 0 } }, { b.x, b.y, { b.iz, 0, 0, 0 } }, { c.x, c.y, { c.iz, 0, 0, 0 } } };
        ex_vtx o[16]; const int m = ex_guard_clip(in, 3, o);
        for (int k = 1; k + 1 < m; k++) {
            const sv p = { o[0].x, o[0].y, o[0].a[0] }, q = { o[k].x, o[k].y, o[k].a[0] }, r = { o[k + 1].x, o[k + 1].y, o[k + 1].a[0] };
            if (!c_add(l, w7, paint_index, paint_owner, kind, p, q, r, w, h)) return 0;
        }
        return 1;
    }
    const double den = (b.y - c.y) * (a.x - c.x) + (c.x - b.x) * (a.y - c.y);
    if (fabs(den) < 1e-12) return 1;
    const double minx = fmin(a.x, fmin(b.x, c.x)), maxx = fmax(a.x, fmax(b.x, c.x));
    const double miny = fmin(a.y, fmin(b.y, c.y)), maxy = fmax(a.y, fmax(b.y, c.y));
    int x0 = (int)floor(minx - 0.5), x1 = (int)ceil(maxx - 0.5), y0 = (int)floor(miny - 0.5), y1 = (int)ceil(maxy - 0.5);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > w - 1) x1 = w - 1;
    if (y1 > h - 1) y1 = h - 1;
    if (x0 > x1 || y0 > y1) return 1;
    if (l->n == l->cap) {
        const size_t cap = l->cap ? l->cap * 2 : 1024;
        ctri *q = (ctri *)realloc(l->t, cap * sizeof *q);
        if (!q) return 0;
        l->t = q; l->cap = cap;
    }
    ctri *t = &l->t[l->n++];
    memset(t, 0, sizeof *t);
    t->a1d = (b.y - c.y) / den; t->b1d = (c.x - b.x) / den; t->a2d = (c.y - a.y) / den; t->b2d = (a.x - c.x) / den;
    t->a1 = (float)t->a1d; t->b1 = (float)t->b1d; t->a2 = (float)t->a2d; t->b2 = (float)t->b2d;
    t->ciz = (float)c.iz; t->diz1 = (float)(a.iz - c.iz); t->diz2 = (float)(b.iz - c.iz);
    t->w7 = w7; t->paint_index = paint_index; t->paint_owner = paint_owner; t->kind = kind;
    t->cx = c.x; t->cy = c.y;
    t->bbox[0] = x0; t->bbox[1] = x1; t->bbox[2] = y0; t->bbox[3] = y1;
    const unsigned long long cv = CYC();
    t->q[0] = ex_llround(a.x * 256.0); t->q[1] = ex_llround(a.y * 256.0);
    t->q[2] = ex_llround(b.x * 256.0); t->q[3] = ex_llround(b.y * 256.0);
    t->q[4] = ex_llround(c.x * 256.0); t->q[5] = ex_llround(c.y * 256.0);
    CADD(g_cyc, 4, CYC() - cv); CADD(g_cnt, 4, 1);
    {
        if (g_q_check) {        /* F117_BIN_CHECK=1: the snapped vertices against llround, and 2^k against ldexp */
            static unsigned long long n; static unsigned bad;
            const double in[6] = { a.x * 256.0, a.y * 256.0, b.x * 256.0, b.y * 256.0, c.x * 256.0, c.y * 256.0 };
            for (int k = 0; k < 6; k++) if (t->q[k] != llround(in[k])) { bad++; if (bad < 4) fprintf(stderr, "[round-check] differs: %.17g %lld %lld\n", in[k], t->q[k], llround(in[k])); }
            if (ex_pow2(EX_SCALE_IZ) != ldexp(1.0, EX_SCALE_IZ) || ex_pow2(EX_SCALE_RGB) != ldexp(1.0, EX_SCALE_RGB)) bad++;
            n += 6;
            if (n % 120000000ull < 6) fprintf(stderr, "[round-check] %llu values checked, %u differ\n", n, bad);
        }
    }
    t->area = (t->q[2] - t->q[0]) * (t->q[5] - t->q[1]) - (t->q[4] - t->q[0]) * (t->q[3] - t->q[1]);
    if (exact_on() && t->area == 0) { l->n--; return 1; }      /* the CPU fill skips a triangle with no area */
    if (t->area != 0) {
        ex_tri et; memcpy(et.q, t->q, sizeof et.q); et.area = t->area;
        const double pv[EX_PLANES][3] = { { a.iz, b.iz, c.iz }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } };
        ex_planes pl;
        const unsigned long long cq = CYC();
        ex_plane0_make(&pl, &et, a.iz, b.iz, c.iz);
        CADD(g_cyc, 3, CYC() - cq); CADD(g_cnt, 3, 1);
        if (g_plane_check) {      /* the full setup must give the same plane 0, origin and zero colour planes */
            ex_planes full; planes_ref(&full, &et, pv);
            static unsigned bad; static unsigned n;
            n++;
            if (memcmp(&full, &pl, sizeof pl)) { bad++; if (bad < 4) fprintf(stderr, "[plane-check] differs (%u of %u)\n", bad, n); }
            else if (n % 200000 == 0) fprintf(stderr, "[plane-check] %u triangles checked, %u differ\n", n, bad);
        }
        t->dbase = (long long)pl.base[0]; t->dpx = (long long)pl.px[0]; t->dpy = (long long)pl.py[0]; t->dox = pl.ox; t->doy = pl.oy;
    }
    return 1;
}

static int clip_near(const remaster_v3 *in, int n, double near_z, dv3 *out)
{
    int m = 0;
    for (int i = 0; i < n && m < MAX_POLY - 1; i++) {
        const remaster_v3 a = in[i], b = in[(i + 1) % n];
        const int ina = a.z >= near_z, inb = b.z >= near_z;
        if (ina) out[m++] = (dv3){ a.x, a.y, a.z };
        if (ina != inb) {
            const double k = (near_z - a.z) / ((double)b.z - a.z);
            out[m++] = (dv3){ a.x + k * ((double)b.x - a.x), a.y + k * ((double)b.y - a.y), near_z };
        }
    }
    return m;
}

/* Read once per picture in gpu_compose_begin, not once per record: an uncached getenv scans the whole environment block (about 1.6 microseconds a record at 36,000 to 70,000
 * records a picture was 59 of the 63 ms of CPU setup on the owner's late flight, 10 November 2026). */
static int g_square_pen = 1;

static int add_polygon(clist *l, const gpu_trace_rec *r, int w, int h)
{
    const int n = r->n;
    if (n < 3 || n > MAX_POLY - 2) return 1;
    dv3 c[MAX_POLY];
    const int m = clip_near(r->v, n, (double)r->near_z, c);
    if (m < 3) return 1;
    sv s[MAX_POLY];
    for (int i = 0; i < m; i++) {
        s[i].x = r->cx + r->sx * c[i].x / c[i].z;
        s[i].y = r->cy + r->sy * c[i].y / c[i].z;
        s[i].iz = (r->inv_depth_scale > 0.0 ? r->inv_depth_scale : 1.0) / c[i].z;
    }
    uint32_t kind = r->kind == REMASTER_T_LOGIC ? (uint32_t)r->op + 1u : 0u;
    const uint32_t cv = r->kind == REMASTER_T_LOGIC ? r->value : r->color;
    for (int i = 1; i + 1 < m; i++) if (!c_add(l, cv, r->paint_index, r->paint_owner, kind, s[0], s[i], s[i + 1], w, h)) return 0;
    return 1;
}

/* remaster_line's setup to its two triangles; sets *drawn when the CPU would go on to draw. */
static int add_stroke(clist *l, const gpu_trace_rec *r, int w, int h, uint32_t id, uint32_t *words, int *drawn)
{
    *drawn = 0;
    const remaster_v3 a = r->v[0], b = r->v[1];
    const double width_px = r->width;
    const int line_point = a.x == b.x && a.y == b.y && a.z == b.z;
    const double near_z = (double)r->near_z;
    double ax = a.x, ay = a.y, az = a.z, bx = b.x, by = b.y, bz = b.z;
    if (az < near_z && bz < near_z) return 1;
    if (az < near_z) { const double k = (near_z - az) / (bz - az); ax += k * (bx - ax); ay += k * (by - ay); az = near_z; }
    else if (bz < near_z) { const double k = (near_z - bz) / (az - bz); bx += k * (ax - bx); by += k * (ay - by); bz = near_z; }
    const double bias = r->line_bias > 0.0 ? r->line_bias : 1.5;
    const double scale = r->inv_depth_scale > 0.0 ? r->inv_depth_scale : 1.0;
    const sv sa = { r->cx + r->sx * ax / az, r->cy + r->sy * ay / az, bias * (scale / az) };
    const sv sb = { r->cx + r->sx * bx / bz, r->cy + r->sy * by / bz, bias * (scale / bz) };
    if ((sa.y + width_px < 0 && sb.y + width_px < 0) || (sa.y - width_px > h && sb.y - width_px > h) ||
        (sa.x + width_px < 0.0 && sb.x + width_px < 0.0) || (sa.x - width_px > w && sb.x - width_px > w)) return 1;
    int radius = (int)ceil(width_px / 2.0);
    if (radius > 4) radius = 4;
    double dx = sb.x - sa.x, dy = sb.y - sa.y;
    const double len = sqrt(dx * dx + dy * dy);
    const double dz = len > 1e-9 ? (sb.iz - sa.iz) / (len * len) : 0.0;
    const double depth_dx = dz * dx, depth_dy = dz * dy;
    if (len < 1e-9) { dx = 1.0; dy = 0.0; } else { dx /= len; dy /= len; }
    const double hw = width_px / 2.0;
    const double px = -dy * hw, py = dx * hw;
    const double ex = dx * hw, ey = dy * hw;
    const double cap_z = depth_dx * ex + depth_dy * ey;
    const sv q0 = { sa.x + px - ex, sa.y + py - ey, sa.iz - cap_z }, q1 = { sa.x - px - ex, sa.y - py - ey, sa.iz - cap_z };
    const sv q2 = { sb.x - px + ex, sb.y - py + ey, sb.iz + cap_z }, q3 = { sb.x + px + ex, sb.y + py + ey, sb.iz + cap_z };
    if (g_square_pen) {
        square_pen_point hull[16]; sv v[16];
        const int count = square_pen_hull(sa.x, sa.y, sb.x, sb.y, hw, hull);
        for (int k=0;k<count;k++) {
            v[k].x=hull[k].x; v[k].y=hull[k].y;
            v[k].iz=sa.iz+depth_dx*(v[k].x-sa.x)+depth_dy*(v[k].y-sa.y);
        }
        for (int k=1;k<count-1;k++) if (!c_add(l,id,0,0,0,v[0],v[k],v[k+1],w,h)) return 0;
    } else {
        if (!c_add(l, id, 0, 0, 0, q0, q1, q2, w, h) || !c_add(l, id, 0, 0, 0, q0, q2, q3, w, h)) return 0;
    }
    memset(words, 0, STROKE_WORDS * 4);
    words[0] = r->color; words[1] = r->paint_index; words[2] = r->paint_owner; words[3] = line_point ? 1u | (uint32_t)r->up << 1 : 0u; words[4] = (uint32_t)radius;
    { const remaster_own_rule own = remaster_own(remaster_own_class(scale), r->sy); memcpy(&words[14], &own.room, 4); memcpy(&words[15], &own.near_iz, 4); }
    const float f[9] = { (float)sa.x, (float)sa.y, (float)sb.x, (float)sb.y, (float)depth_dx, (float)depth_dy, (float)sa.x, (float)sa.y, (float)sa.iz };
    for (int k = 0; k < 9; k++) memcpy(&words[5 + k], &f[k], 4);
    /* words 16 to 23: the segment's ends in double precision, for the decal rule's nearest point (stroke_hidden in strokes_x.hlsl), so it lands in the
     * same pixel as the CPU's decal_stroke_hidden, which works in doubles (6 November: two end pixels of near-clipped outlines differed) */
    const double ends[4] = { sa.x, sa.y, sb.x, sb.y };
    memcpy(&words[16], ends, sizeof ends);
    /* words 5 to 8 (the float copies of the ends above, unused since the ends are doubles): the depth slopes as doubles, for the point-against-edge correction
     * (remaster_raster.c: line_depth_dx * (aux_x - px) + line_depth_dy * (aux_y - py) in double, then to float; 7 November, far lights at camera depth 5.6e7) */
    memcpy(&words[5], &depth_dx, 8); memcpy(&words[7], &depth_dy, 8);
    *drawn = 1;
    return 1;
}

/* Bin the triangles into tiles in their order: offsets (tiles + 1 words) and entries (3 words each: triangle, the two weights at the tile's first pixel centre).
 * The reference form: every tile of each triangle's box is tested (the float weights, and in exact mode tile_touches_exact). Kept for the float path and as the
 * oracle of bin_tiles_fast (F117_BIN_CHECK=1 compares the two on every picture). */
static int bin_tiles_ref(const clist *l, int tilesx, int tilesy, vec *off_v, vec *ents_v, size_t *nents_out)
{
    const int ntiles = tilesx * tilesy;
    uint32_t *off = (uint32_t *)vec_reserve(off_v, ((size_t)ntiles + 1) * 4);
    if (!off) return 0;
    memset(off, 0, ((size_t)ntiles + 1) * 4);
    uint32_t *cursor = (uint32_t *)malloc(((size_t)ntiles + 1) * 4);
    if (!cursor) return 0;
    uint32_t *ents = NULL;
    size_t nents = 0;
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 1) {
            for (int k = 0; k < ntiles; k++) cursor[k] = off[k];
            ents = (uint32_t *)vec_reserve(ents_v, (nents ? nents : 1) * 36);
            if (!ents) { free(cursor); return 0; }
        }
        size_t count = 0;
        for (size_t ti = 0; ti < l->n; ti++) {
            const ctri *tr = &l->t[ti];
            const int tx0 = tr->bbox[0] / TILE, tx1 = tr->bbox[1] / TILE, ty0 = tr->bbox[2] / TILE, ty1 = tr->bbox[3] / TILE;
            for (int ty = ty0; ty <= ty1; ty++)
                for (int tx = tx0; tx <= tx1; tx++) {
                    const double ox = tx * TILE + 0.5, oy = ty * TILE + 0.5;
                    const double l1 = tr->a1d * (ox - tr->cx) + tr->b1d * (oy - tr->cy), l2 = tr->a2d * (ox - tr->cx) + tr->b2d * (oy - tr->cy);
                    double m1 = -1e300, m2 = -1e300, m3 = -1e300;
                    for (int cy2 = 0; cy2 < 2; cy2++)
                        for (int cx2 = 0; cx2 < 2; cx2++) {
                            const double ddx = cx2 * (TILE - 1.0), ddy = cy2 * (TILE - 1.0);
                            const double a = l1 + tr->a1d * ddx + tr->b1d * ddy, b = l2 + tr->a2d * ddx + tr->b2d * ddy, c3 = 1.0 - a - b;
                            if (a > m1) m1 = a;
                            if (b > m2) m2 = b;
                            if (c3 > m3) m3 = c3;
                        }
                    if (exact_on()) {
                        /* Exact mode: decide with the same integer edges the shader tests. Snapping moves a vertex by up to 1/512 px, so the float weights
                         * above can reject a tile whose first pixel the snapped triangle still covers (6 November: a water polygon's corner pixel, drawn by
                         * the CPU and missed by the GPU). An edge is linear, so if even its best tile corner is on the outside, no pixel of the tile is in. */
                        if (!tile_touches_exact(tr, tx, ty)) continue;
                    } else if (m1 < -1e-3 || m2 < -1e-3 || m3 < -1e-3) continue;
                    const int tile = ty * tilesx + tx;
                    if (pass == 0) { off[tile + 1]++; count++; }
                    else {
                        const uint32_t at = cursor[tile]++;
                        const float f1 = (float)l1, f2 = (float)l2;
                        uint32_t *en = &ents[9 * at];
                        en[0] = (uint32_t)ti; memcpy(&en[1], &f1, 4); memcpy(&en[2], &f2, 4);
                        put_exact_origin(en + 3, tr, tx, ty);
                    }
                }
        }
        if (pass == 0) { nents = count; for (int k = 0; k < ntiles; k++) off[k + 1] += off[k]; }
    }
    free(cursor);
    *nents_out = nents;
    return 1;
}

/* floor and ceiling of a / b for any signs (b != 0) */
static long long floor_div_ll(long long a, long long b)
{
    long long q = a / b;
    if (a % b != 0 && ((a < 0) != (b < 0))) q--;
    return q;
}
static long long ceil_div_ll(long long a, long long b) { return -floor_div_ll(-a, b); }

/* Exact mode: the tiles of row ty that tile_touches_exact accepts are an interval of columns. For an edge, the best value over a tile's four corners is
 * sdx * (py - yi) - sdy * (px - xi) at the corner whose offset (0 or 15 pixels, in x and in y) has the better sign of the two steps, the same corner for every tile;
 * with px = (tx * 16 + cx * 15) * 256 + 128 it is C0 - m * tx, linear in tx, so "not negative" is a half-line of columns, solved here with integer division.
 * *lo and *hi come in as the box's columns and go out as the accepted ones (hi < lo: none). Values stay below 2^60 (the guard band is 2^20 pixels). */
static void tile_row_span(const ctri *tr, int ty, int *lo, int *hi)
{
    const int pos = tr->area > 0;
    for (int k = 0; k < 3 && *lo <= *hi; k++) {
        const long long xi = tr->q[2 * k], yi = tr->q[2 * k + 1], xj = tr->q[(2 * k + 2) % 6], yj = tr->q[(2 * k + 3) % 6];
        const long long sdx = pos ? xj - xi : xi - xj, sdy = pos ? yj - yi : yi - yj;
        const int cy2 = sdx > 0 ? 1 : 0, cx2 = sdy < 0 ? 1 : 0;
        const long long py = ((long long)ty * TILE + cy2 * (TILE - 1)) * 256 + 128;
        const long long px0 = (long long)cx2 * (TILE - 1) * 256 + 128;
        const long long c0 = sdx * (py - yi) - sdy * (px0 - xi);
        const long long m = sdy * (TILE * 256);
        if (m > 0) {
            const long long h = floor_div_ll(c0, m);
            if (h < (long long)*hi) *hi = h < -1 ? -1 : (int)h;
        } else if (m < 0) {
            const long long c = ceil_div_ll(c0, m);
            if (c > (long long)*lo) *lo = c > 0x3FFFFFFF ? 0x3FFFFFFF : (int)c;
        } else if (c0 < 0) {
            *hi = *lo - 1;
        }
    }
}

/* Exact mode, the same entries and offsets as bin_tiles_ref, found by columns per row instead of testing every tile of the box. */
static int bin_tiles_fast(const clist *l, int tilesx, int tilesy, vec *off_v, vec *ents_v, size_t *nents_out)
{
    const int ntiles = tilesx * tilesy;
    uint32_t *off = (uint32_t *)vec_reserve(off_v, ((size_t)ntiles + 1) * 4);
    if (!off) return 0;
    memset(off, 0, ((size_t)ntiles + 1) * 4);
    uint32_t *cursor = (uint32_t *)malloc(((size_t)ntiles + 1) * 4);
    if (!cursor) return 0;
    uint32_t *ents = NULL;
    size_t nents = 0;
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 1) {
            for (int k = 0; k < ntiles; k++) cursor[k] = off[k];
            ents = (uint32_t *)vec_reserve(ents_v, (nents ? nents : 1) * 36);
            if (!ents) { free(cursor); return 0; }
        }
        size_t count = 0;
        for (size_t ti = 0; ti < l->n; ti++) {
            const ctri *tr = &l->t[ti];
            const int tx0 = tr->bbox[0] / TILE, tx1 = tr->bbox[1] / TILE, ty0 = tr->bbox[2] / TILE, ty1 = tr->bbox[3] / TILE;
            for (int ty = ty0; ty <= ty1; ty++) {
                int lo = tx0, hi = tx1;
                tile_row_span(tr, ty, &lo, &hi);
                for (int tx = lo; tx <= hi; tx++) {
                    const int tile = ty * tilesx + tx;
                    if (pass == 0) { off[tile + 1]++; count++; }
                    else {
                        const double ox = tx * TILE + 0.5, oy = ty * TILE + 0.5;
                        const double l1 = tr->a1d * (ox - tr->cx) + tr->b1d * (oy - tr->cy), l2 = tr->a2d * (ox - tr->cx) + tr->b2d * (oy - tr->cy);
                        const uint32_t at = cursor[tile]++;
                        const float f1 = (float)l1, f2 = (float)l2;
                        uint32_t *en = &ents[9 * at];
                        en[0] = (uint32_t)ti; memcpy(&en[1], &f1, 4); memcpy(&en[2], &f2, 4);
                        put_exact_origin(en + 3, tr, tx, ty);
                    }
                }
            }
        }
        if (pass == 0) { nents = count; for (int k = 0; k < ntiles; k++) off[k + 1] += off[k]; }
    }
    free(cursor);
    *nents_out = nents;
    return 1;
}

static int bin_tiles_threaded(const clist *l, int tilesx, int tilesy, vec *off_v, vec *ents_v, size_t *nents_out);

/* The binning used: the fast form in exact mode, the reference otherwise. F117_BIN_CHECK=1 also runs the reference and reports any difference in the offsets or the entries. */
static int bin_tiles(const clist *l, int tilesx, int tilesy, vec *off_v, vec *ents_v, size_t *nents_out)
{
    static int bin_ref = -1;            /* F117_BIN_REF=1: the reference binning (for paired A/B timing) */
    if (bin_ref < 0) bin_ref = getenv("F117_BIN_REF") != NULL;
    if (!exact_on() || bin_ref) return bin_tiles_ref(l, tilesx, tilesy, off_v, ents_v, nents_out);
    if (!getenv("F117_BIN_CHECK")) return bin_tiles_threaded(l, tilesx, tilesy, off_v, ents_v, nents_out);
    if (!bin_tiles_fast(l, tilesx, tilesy, off_v, ents_v, nents_out)) return 0;
    vec ro = { 0 }, re = { 0 };
    size_t n2 = 0;
    static unsigned checks, bad;
    const int ok = bin_tiles_ref(l, tilesx, tilesy, &ro, &re, &n2);
    const int same = ok && n2 == *nents_out && !memcmp(ro.p, off_v->p, ((size_t)tilesx * tilesy + 1) * 4) && !memcmp(re.p, ents_v->p, n2 * 36);
    checks++; if (!same) bad++;
    if (!same || checks % 500 == 0) fprintf(stderr, "[bin-check] %u lists checked, %u differ%s\n", checks, bad, same ? "" : " (this one)");
    free(ro.p); free(re.p);
    return 1;
}

static void tri_words(uint32_t *wd, const ctri *tr)
{
    memcpy(&wd[0], &tr->a1, 4); memcpy(&wd[1], &tr->b1, 4); memcpy(&wd[2], &tr->a2, 4); memcpy(&wd[3], &tr->b2, 4);
    memcpy(&wd[4], &tr->ciz, 4); memcpy(&wd[5], &tr->diz1, 4); memcpy(&wd[6], &tr->diz2, 4);
    put_exact_steps(wd + 12, tr);
    wd[25] = (uint32_t)(int32_t)tr->dox; wd[26] = (uint32_t)(int32_t)tr->doy;
    put64(wd + 27, tr->dbase); put64(wd + 29, tr->dpx); put64(wd + 31, tr->dpy);
}

/* one band triangle (the fast form's 24 words); 0 when the CPU draws nothing from it */
static int band_triangle(uint32_t *wd, const gpu_trace_rec *r, const sv s[3], const double rgb[3][3], int w, int h)
{
    const sv a = s[0], b = s[1], c = s[2];
    const double den = (b.y - c.y) * (a.x - c.x) + (c.x - b.x) * (a.y - c.y);
    if (fabs(den) < 1e-12) return 0;
    const double minx = fmin(a.x, fmin(b.x, c.x)), maxx = fmax(a.x, fmax(b.x, c.x));
    const double miny = fmin(a.y, fmin(b.y, c.y)), maxy = fmax(a.y, fmax(b.y, c.y));
    int x0 = (int)floor(minx - 0.5), x1 = (int)ceil(maxx - 0.5), y0 = (int)floor(miny - 0.5), y1 = (int)ceil(maxy - 0.5);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > w - 1) x1 = w - 1;
    if (y1 > h - 1) y1 = h - 1;
    const float f[18] = { (float)((b.y - c.y) / den), (float)((c.x - b.x) / den), (float)((c.y - a.y) / den), (float)((a.x - c.x) / den), (float)c.x, (float)c.y,
                          (float)c.iz, (float)(a.iz - c.iz), (float)(b.iz - c.iz),
                          (float)(rgb[0][0] - rgb[2][0]), (float)(rgb[0][1] - rgb[2][1]), (float)(rgb[0][2] - rgb[2][2]),
                          (float)(rgb[1][0] - rgb[2][0]), (float)(rgb[1][1] - rgb[2][1]), (float)(rgb[1][2] - rgb[2][2]),
                          (float)rgb[2][0], (float)rgb[2][1], (float)rgb[2][2] };
    memset(wd, 0, 64 * 4);
    for (int k = 0; k < 18; k++) memcpy(&wd[k], &f[k], 4);
    {   /* exact form: the snapped vertices, the area's sign, the plane origin and the four planes (exact.h) */
        ex_tri et;
        if (!ex_setup(&et, a.x, a.y, b.x, b.y, c.x, c.y)) { if (exact_on()) return 0; }
        else {
            const double pv[EX_PLANES][3] = { { a.iz, b.iz, c.iz }, { rgb[0][0], rgb[1][0], rgb[2][0] }, { rgb[0][1], rgb[1][1], rgb[2][1] }, { rgb[0][2], rgb[1][2], rgb[2][2] } };
            ex_planes pl; ex_planes_make(&pl, &et, pv);
            for (int k = 0; k < 6; k++) put64(wd + 24 + 2 * k, et.q[k]);
            wd[36] = et.area > 0 ? 1u : 0u;
            wd[37] = (uint32_t)(int32_t)pl.ox; wd[38] = (uint32_t)(int32_t)pl.oy;
            for (int k = 0; k < EX_PLANES; k++) { put64(wd + 40 + 6 * k, (long long)pl.base[k]); put64(wd + 42 + 6 * k, (long long)pl.px[k]); put64(wd + 44 + 6 * k, (long long)pl.py[k]); }
        }
    }
    wd[18] = r->paint_index;
    wd[19] = (uint32_t)x0; wd[20] = (uint32_t)x1; wd[21] = (uint32_t)y0; wd[22] = (uint32_t)y1;
    return 1;
}

typedef struct { gbuf *b; const void *data; Uint32 bytes; SDL_GPUBufferUsageFlags usage; } seg;

/* F117_GPU_PASS_TIMES=1 (diagnostic): each compute pass of the begin step is submitted on its own and waited for, so its wall time (GPU work plus one
 * submit and fence) is known; the means are printed every 120 pictures. The sum is longer than the normal run, which overlaps the passes. */
/* F117_DECAL_SIMPLE: on by default (Remastered GPU compositor); =0 restores the exact decal rule. The strokes shader then skips the neighbourhood walk of the rule (not exact: about 216 of 8.3 million pixels
 * differ on the late flight at 4K), which cuts the strokes pass from about 11.9 to 3.0 ms. docs/gpu-compositor.md. */
/* F117_HIDDEN_LINES=0: lines and lights show through what stands up to 3% in front of them, as before R186 (remaster_hidden_lines in remaster_raster.c) */
static int hidden_lines_on(void) { static int on = -1; if (on < 0) { const char *e = getenv("F117_HIDDEN_LINES"); on = !(e && atoi(e) == 0); } return on; }
static Uint32 decal_simple_on(void) { static int on = -1; if (on < 0) { const char *e = getenv("F117_DECAL_SIMPLE"); on = !(e && e[0] == '0'); } return (Uint32)on; }
static int pass_times_on(void) { static int on = -1; if (on < 0) on = getenv("F117_GPU_PASS_TIMES") != NULL; return on; }
static void pass_split(gpu_compose *g, SDL_GPUCommandBuffer **cb, int idx, Uint64 *mark)
{
    static double sum[6]; static unsigned n[6]; static const char *name[6] = { "upload", "bands", "polygons", "strokes (points)", "strokes (pixels)", "-" };
    SDL_GPUFence *f = SDL_SubmitGPUCommandBufferAndAcquireFence(*cb);
    SDL_WaitForGPUFences(g->dev, true, &f, 1);
    SDL_ReleaseGPUFence(g->dev, f);
    const Uint64 now = SDL_GetTicksNS();
    sum[idx] += (double)(now - *mark) / 1e6; n[idx]++;
    *mark = now;
    *cb = SDL_AcquireGPUCommandBuffer(g->dev);
    if (idx == 4 && n[4] % 120 == 0) {
        fprintf(stderr, "[gpu-pass] mean of %u pictures (ms, each pass on its own): ", n[4]);
        for (int k = 0; k < 5; k++) if (n[k]) fprintf(stderr, "%s %.2f%s", name[k], sum[k] / n[k], k < 4 ? ", " : "\n");
    }
}


/* ---- The CPU setup on several threads (10 November 2026) -------------------------------------------------------------------------------------------------
 * The classify loop turns each polygon and line record into triangles independently; only their order matters. The records are split into SETUP_CHUNKS
 * contiguous ranges, each range builds its own lists, and the lists are merged in range order (a stroke's id, which the shader indexes by, is the number of
 * strokes drawn before it, so each range's ids are shifted by the strokes of the earlier ranges), which is exactly the serial order. One thread runs
 * the serial loop (the reference); F117_SETUP_CHECK=1 runs both every picture and compares the lists and the stroke words byte for byte. */
typedef void (*pool_fn)(void *arg, int idx);
typedef struct {
    SDL_Thread *th[32]; int nworkers;
    SDL_Semaphore *go, *done;
    pool_fn fn; void *arg; int njobs;
    SDL_AtomicInt next, quit;
} setup_pool;
static setup_pool *g_pool[GSETS];       /* one fork-join pool per set: the setups of two pictures can run at once */
static int g_setup_threads = -1;

static int pool_worker(void *u)
{
    setup_pool *p = (setup_pool *)u;
    for (;;) {
        SDL_WaitSemaphore(p->go);
        if (SDL_GetAtomicInt(&p->quit)) break;
        int j;
        while ((j = SDL_AddAtomicInt(&p->next, 1)) < p->njobs) p->fn(p->arg, j);
        SDL_SignalSemaphore(p->done);
    }
    return 0;
}

static void setup_pool_shutdown(void)
{
    for (int si = 0; si < GSETS; si++) {
        setup_pool *p = g_pool[si];
        if (!p) continue;
        g_pool[si] = NULL;
        SDL_SetAtomicInt(&p->quit, 1);
        for (int i = 0; i < p->nworkers; i++) SDL_SignalSemaphore(p->go);
        for (int i = 0; i < p->nworkers; i++) SDL_WaitThread(p->th[i], NULL);
        SDL_DestroySemaphore(p->go); SDL_DestroySemaphore(p->done);
        free(p);
    }
}

/* How many threads the setup uses (including the caller): half the logical cores, 1 to 8; 1 (serial) under F117_BIN_CHECK. */
static int setup_threads(void)
{
    if (g_setup_threads >= 0) return g_setup_threads;
    int n = SDL_GetNumLogicalCPUCores() / 2; if (n > 12) n = 12; if (n < 1) n = 1;
    { const char *e = getenv("F117_SETUP_THREADS"); if (e && atoi(e) >= 1 && atoi(e) <= 16) n = atoi(e); }   /* (R101: the pools together oversubscribe 16 cores) */
    if (getenv("F117_BIN_CHECK")) n = 1;      /* the check modes keep static counters */
    g_setup_threads = n;
    return n;
}

static void setup_pool_ensure(int si)
{
    const int nt = setup_threads();
    setup_pool **pp = &g_pool[si];
    if (nt > 1 && !*pp) {
        setup_pool *p = (setup_pool *)calloc(1, sizeof *p);
        if (p) {
            p->go = SDL_CreateSemaphore(0); p->done = SDL_CreateSemaphore(0);
            for (int i = 0; i < nt - 1 && p->go && p->done; i++) { p->th[i] = SDL_CreateThread(pool_worker, "setup", p); if (!p->th[i]) break; p->nworkers++; }
            *pp = p;
        }
    }
}

/* The same without the caller: the helpers start, and the caller goes on with something else until pool_finish (which takes the jobs left). One at a time. */
static void pool_start(pool_fn fn, void *arg, int njobs)
{
    setup_pool_ensure(g_set_tls);
    setup_pool *p = g_pool[g_set_tls];
    if (!p || p->nworkers == 0) { for (int j = 0; j < njobs; j++) fn(arg, j); return; }
    p->fn = fn; p->arg = arg; p->njobs = njobs;
    SDL_SetAtomicInt(&p->next, 0);
    for (int i = 0; i < p->nworkers; i++) SDL_SignalSemaphore(p->go);
}
static void pool_finish(void)
{
    setup_pool *p = g_pool[g_set_tls];
    if (!p || p->nworkers == 0) return;
    int j;
    while ((j = SDL_AddAtomicInt(&p->next, 1)) < p->njobs) p->fn(p->arg, j);
    for (int i = 0; i < p->nworkers; i++) SDL_WaitSemaphore(p->done);
}

static void pool_run(pool_fn fn, void *arg, int njobs)
{
    setup_pool_ensure(g_set_tls);
    setup_pool *p = g_pool[g_set_tls];
    if (!p || p->nworkers == 0) { for (int j = 0; j < njobs; j++) fn(arg, j); return; }
    p->fn = fn; p->arg = arg; p->njobs = njobs;
    SDL_SetAtomicInt(&p->next, 0);
    for (int i = 0; i < p->nworkers; i++) SDL_SignalSemaphore(p->go);
    int j;
    while ((j = SDL_AddAtomicInt(&p->next, 1)) < njobs) fn(arg, j);
    for (int i = 0; i < p->nworkers; i++) SDL_WaitSemaphore(p->done);
}

/* ---- The binning on several threads (14 November 2026) ---------------------------------------------------------------------------------------------------
 * bin_tiles_fast is a two-pass counting sort in triangle order. Here the triangles are split into BIN_CHUNKS contiguous ranges: each range counts its own tiles
 * (pass 0), the counts of the ranges are turned into each range's start inside every tile (the ranges in order, so a tile's entries stay in triangle order: the
 * serial order exactly), and each range then writes its entries (pass 1). One thread and short lists run bin_tiles_fast; F117_SETUP_CHECK=1 compares
 * the offsets and the entries of both byte for byte on every call. */
#define BIN_CHUNKS 16
typedef struct {
    const clist *l; int tilesx, ntiles; uint32_t *off; uint32_t *cnt; uint32_t *ents; size_t per; int pass;
} bin_ctx;

static void bin_job(void *vc, int k)
{
    bin_ctx *c = (bin_ctx *)vc; const clist *l = c->l;
    uint32_t *cnt = c->cnt + (size_t)k * c->ntiles;
    const size_t a = (size_t)k * c->per, b = a + c->per < l->n ? a + c->per : l->n;
    if (c->pass == 0) memset(cnt, 0, (size_t)c->ntiles * 4);
    for (size_t ti = a; ti < b; ti++) {
        const ctri *tr = &l->t[ti];
        const int tx0 = tr->bbox[0] / TILE, tx1 = tr->bbox[1] / TILE, ty0 = tr->bbox[2] / TILE, ty1 = tr->bbox[3] / TILE;
        for (int ty = ty0; ty <= ty1; ty++) {
            int lo = tx0, hi = tx1;
            tile_row_span(tr, ty, &lo, &hi);
            for (int tx = lo; tx <= hi; tx++) {
                const int tile = ty * c->tilesx + tx;
                if (c->pass == 0) cnt[tile]++;
                else {
                    const double ox = tx * TILE + 0.5, oy = ty * TILE + 0.5;
                    const double l1 = tr->a1d * (ox - tr->cx) + tr->b1d * (oy - tr->cy), l2 = tr->a2d * (ox - tr->cx) + tr->b2d * (oy - tr->cy);
                    const uint32_t at = c->off[tile] + cnt[tile]++;
                    const float f1 = (float)l1, f2 = (float)l2;
                    uint32_t *en = &c->ents[9 * (size_t)at];
                    en[0] = (uint32_t)ti; memcpy(&en[1], &f1, 4); memcpy(&en[2], &f2, 4);
                    put_exact_origin(en + 3, tr, tx, ty);
                }
            }
        }
    }
}

/* per tile block: the chunks' counts become each chunk's start inside the tile, and the tile's total goes to off[tile + 1] */
static void bin_prefix_job(void *vc, int blk)
{
    bin_ctx *c = (bin_ctx *)vc;
    const int per = (c->ntiles + 31) / 32, t0 = blk * per, t1 = t0 + per < c->ntiles ? t0 + per : c->ntiles;
    for (int t = t0; t < t1; t++) c->off[t + 1] = 0;
    for (int k = 0; k < BIN_CHUNKS; k++) {
        uint32_t *cnt = c->cnt + (size_t)k * c->ntiles;
        for (int t = t0; t < t1; t++) { const uint32_t n = cnt[t]; cnt[t] = c->off[t + 1]; c->off[t + 1] += n; }
    }
}

static int bin_tiles_threaded(const clist *l, int tilesx, int tilesy, vec *off_v, vec *ents_v, size_t *nents_out)
{
    if (setup_threads() <= 1 || l->n < 2048) return bin_tiles_fast(l, tilesx, tilesy, off_v, ents_v, nents_out);
    const int ntiles = tilesx * tilesy;
    static uint32_t *cnt_s[GSETS]; static size_t cnt_cap_s[GSETS];
    uint32_t *cnt = cnt_s[g_set_tls]; size_t cnt_cap = cnt_cap_s[g_set_tls];
    if (cnt_cap < (size_t)BIN_CHUNKS * ntiles) {
        uint32_t *q = (uint32_t *)realloc(cnt, (size_t)BIN_CHUNKS * ntiles * 4);
        if (!q) return bin_tiles_fast(l, tilesx, tilesy, off_v, ents_v, nents_out);
        cnt = q; cnt_cap = (size_t)BIN_CHUNKS * ntiles;
        cnt_s[g_set_tls] = cnt; cnt_cap_s[g_set_tls] = cnt_cap;
    }
    uint32_t *off = (uint32_t *)vec_reserve(off_v, ((size_t)ntiles + 1) * 4);
    if (!off) return 0;
    bin_ctx c; memset(&c, 0, sizeof c);
    c.l = l; c.tilesx = tilesx; c.ntiles = ntiles; c.off = off; c.cnt = cnt; c.ents = NULL;
    c.per = (l->n + BIN_CHUNKS - 1) / BIN_CHUNKS;
    off[0] = 0;
    c.pass = 0; pool_run(bin_job, &c, BIN_CHUNKS);
    pool_run(bin_prefix_job, &c, 32);
    for (int t = 0; t < ntiles; t++) off[t + 1] += off[t];
    const size_t nents = off[ntiles];
    uint32_t *ents = (uint32_t *)vec_reserve(ents_v, (nents ? nents : 1) * 36);
    if (!ents) return 0;
    c.ents = ents; c.pass = 1; pool_run(bin_job, &c, BIN_CHUNKS);
    *nents_out = nents;
    static int check = -1;
    if (check < 0) check = getenv("F117_SETUP_CHECK") != NULL;
    if (check) {
        static unsigned n, bad; vec ro = { 0 }, re = { 0 }; size_t n2 = 0;
        const int ok = bin_tiles_fast(l, tilesx, tilesy, &ro, &re, &n2);
        const int same = ok && n2 == nents && !memcmp(ro.p, off, ((size_t)ntiles + 1) * 4) && !memcmp(re.p, ents, n2 * 36);
        n++; if (!same) bad++;
        if (!same && bad < 4) fprintf(stderr, "[setup-check] binning differs (call %u, %zu vs %zu entries)\n", n, n2, nents);
        if (n % 240 == 0) fprintf(stderr, "[setup-check] %u binnings checked, %u differ\n", n, bad);
        free(ro.p); free(re.p);
    }
    return 1;
}

static int clist_reserve(clist *l, size_t n)
{
    if (l->cap >= n) return 1;
    size_t cap = l->cap ? l->cap : 1024; while (cap < n) cap *= 2;
    ctri *q = (ctri *)realloc(l->t, cap * sizeof *q);
    if (!q) return 0;
    l->t = q; l->cap = cap;
    return 1;
}

static inline const gpu_trace_rec *trace_record_at(const gpu_compose_in *in, uint32_t i)
{
    if (in->spans && in->nspans) {
        uint32_t lo = 0, hi = in->nspans;
        while (lo + 1 < hi) {
            const uint32_t mid = (lo + hi) >> 1;
            if (in->spans[mid].base <= i) lo = mid; else hi = mid;
        }
        return &in->spans[lo].recs[i - in->spans[lo].base];
    }
    return in->line_recs && i >= in->nscene ? &in->line_recs[i - in->nscene] : &in->recs[i];
}

typedef struct {
    const gpu_compose_in *in;
    uint32_t si, end;
    const gpu_trace_rec *recs;
    uint32_t base;
} trace_cursor;

static inline void trace_cursor_init(trace_cursor *c, const gpu_compose_in *in, uint32_t start)
{
    c->in = in;
    if (in->spans && in->nspans) {
        uint32_t lo = 0, hi = in->nspans;
        while (lo + 1 < hi) {
            const uint32_t mid = (lo + hi) >> 1;
            if (in->spans[mid].base <= start) lo = mid; else hi = mid;
        }
        c->si = lo;
        c->base = in->spans[lo].base;
        c->end = c->base + in->spans[lo].n;
        c->recs = in->spans[lo].recs;
    } else if (in->line_recs && start >= in->nscene) {
        c->si = 1; c->base = in->nscene; c->end = in->nrec; c->recs = in->line_recs;
    } else {
        c->si = 0; c->base = 0; c->end = in->line_recs ? in->nscene : in->nrec; c->recs = in->recs;
    }
}

static inline const gpu_trace_rec *trace_cursor_at(trace_cursor *c, uint32_t i)
{
    while (i >= c->end) {
        if (c->in->spans && c->in->nspans) {
            c->si++;
            c->base = c->in->spans[c->si].base;
            c->end = c->base + c->in->spans[c->si].n;
            c->recs = c->in->spans[c->si].recs;
        } else {
            c->si = 1; c->base = c->in->nscene; c->end = c->in->nrec; c->recs = c->in->line_recs;
        }
    }
    return &c->recs[i - c->base];
}

/* The serial loop over the polygon and line records (bands are handled by the caller): the reference. */
static int classify_serial(clist *pl, clist *sl, uint32_t *sw, uint32_t *nstrokes_out, const gpu_compose_in *in, int w, int h)
{
    uint32_t nstrokes = 0;
    for (uint32_t i = 0; i < in->nrec; i++) {
        const gpu_trace_rec *r = trace_record_at(in, i);
        if (r->kind == REMASTER_T_POLYGON || r->kind == REMASTER_T_LOGIC) {
            const unsigned long long cp = CYC();
            if (!add_polygon(pl, r, w, h)) return 0;
            CADD(g_cyc, 1, CYC() - cp); CADD(g_cnt, 1, 1);
        } else if (r->kind == REMASTER_T_LINE) {
            int drawn = 0;
            const unsigned long long cs = CYC();
            if (!add_stroke(sl, r, w, h, nstrokes, sw + (size_t)nstrokes * STROKE_WORDS, &drawn)) return 0;
            CADD(g_cyc, 2, CYC() - cs); CADD(g_cnt, 2, 1);
            if (drawn) nstrokes++;
        }
    }
    *nstrokes_out = nstrokes;
    return 1;
}

typedef struct {
    gpu_compose *g; gscratch *sc; const gpu_compose_in *in; int w, h;
    uint32_t per;                       /* records a chunk */
    volatile int fail;
    uint32_t drawn[SETUP_CHUNKS], sofs[SETUP_CHUNKS];       /* strokes drawn in a chunk; strokes drawn before it */
    size_t pofs[SETUP_CHUNKS], tofs[SETUP_CHUNKS];          /* polygon and stroke triangles before the chunk */
    uint32_t *sw;
} cls_ctx;

static Uint64 g_chunk_ns[SETUP_CHUNKS];   /* F117_CLASSIFY_SPLIT diagnostic: each chunk's own time */
static void classify_job_body(void *vc, int k);
static void classify_job(void *vc, int k) { classify_job_body(vc, k); SDL_SetAtomicInt(&((cls_ctx *)vc)->sc->cdone[k], 1); }
static void classify_job_body(void *vc, int k)
{
    cls_ctx *c = (cls_ctx *)vc; gscratch *sc = c->sc; const gpu_compose_in *in = c->in;
    /* Part B (14 November 2026): the chunk's list headers and its stroke count live in locals and are stored once at the end. The 32 headers (sc->cpoly[k], sc->cstroke[k])
     * and c->drawn[k] sit next to each other in memory, and every triangle and stroke wrote them from a different thread: false sharing, which kept the classify no
     * faster on 8 threads than on one. */
    clist lp = sc->cpoly[k], ls = sc->cstroke[k]; lp.n = 0; ls.n = 0;
    clist *pl = &lp, *sl = &ls; uint32_t drawn_local = 0;
    sc->cpoly[k].n = 0; sc->cstroke[k].n = 0; c->drawn[k] = 0;
    const uint64_t a64 = (uint64_t)k * c->per;
    if (a64 >= in->nrec) return;
    const uint32_t a = (uint32_t)a64, b = (uint32_t)(a64 + c->per < in->nrec ? a64 + c->per : in->nrec);
    const Uint64 t_job0 = SDL_GetTicksNS(); (void)t_job0;
    uint32_t *words = (uint32_t *)vec_reserve(&sc->cword[k], (size_t)(b - a) * STROKE_WORDS * 4);
    if (!words) { c->fail = 1; return; }
    for (uint32_t i = a; i < b; i++) {
        const gpu_trace_rec *r = trace_record_at(in, i);
        if (r->kind == REMASTER_T_POLYGON || r->kind == REMASTER_T_LOGIC) {
            const unsigned long long cp = CYC();
            if (!add_polygon(pl, r, c->w, c->h)) { c->fail = 1; break; }
            CADD(g_cyc, 1, CYC() - cp); CADD(g_cnt, 1, 1);
        } else if (r->kind == REMASTER_T_LINE) {
            int drawn = 0;
            const unsigned long long cs = CYC();
            if (!add_stroke(sl, r, c->w, c->h, drawn_local, words + (size_t)drawn_local * STROKE_WORDS, &drawn)) { c->fail = 1; break; }
            CADD(g_cyc, 2, CYC() - cs); CADD(g_cnt, 2, 1);
            if (drawn) drawn_local++;
        }
    }
    sc->cpoly[k] = lp; sc->cstroke[k] = ls; c->drawn[k] = drawn_local;      /* one store each (the lists may have grown) */
    g_chunk_ns[k] = SDL_GetTicksNS() - t_job0;
}

static void merge_job(void *vc, int k)
{
    cls_ctx *c = (cls_ctx *)vc; gscratch *sc = c->sc;
    const clist *pl = &sc->cpoly[k], *sl = &sc->cstroke[k];
    if (pl->n) memcpy(sc->polys.t + c->pofs[k], pl->t, pl->n * sizeof(ctri));
    for (size_t j = 0; j < sl->n; j++) { ctri *d = &sc->strokes.t[c->tofs[k] + j]; *d = sl->t[j]; d->w7 += c->sofs[k]; }
    if (c->drawn[k]) memcpy(c->sw + (size_t)c->sofs[k] * STROKE_WORDS, sc->cword[k].p, (size_t)c->drawn[k] * STROKE_WORDS * 4);
}

/* The classify of polygons and lines, into SC(g)->polys, SC(g)->strokes and sw (nrec * STROKE_WORDS words). */
static int classify_records(gpu_compose *g, const gpu_compose_in *in, int w, int h, uint32_t *sw, uint32_t *nstrokes_out)
{
    const int nt = setup_threads();
    if (nt <= 1 || in->nrec < 2048) return classify_serial(&SC(g)->polys, &SC(g)->strokes, sw, nstrokes_out, in, w, h);
    cls_ctx c; memset(&c, 0, sizeof c);
    c.g = g; c.sc = SC(g); c.in = in; c.w = w; c.h = h; c.fail = 0; c.sw = sw;
    c.per = (in->nrec + SETUP_CHUNKS - 1) / SETUP_CHUNKS;
    SC(g)->faces_early = 0;
    if (decal_faces_enabled()) { for (int k = 0; k < SETUP_CHUNKS; k++) SDL_SetAtomicInt(&SC(g)->cdone[k], 0); SC(g)->faces_early = faces_start_chunks(g); }
    const Uint64 t_pool0 = SDL_GetTicksNS();
    pool_run(classify_job, &c, SETUP_CHUNKS);
    {   static int on = -1; static unsigned n; static double sp, ss, sm, sx;
        if (on < 0) on = getenv("F117_CLASSIFY_SPLIT") != NULL;
        if (on) {
            double sum = 0, mx = 0; for (int k = 0; k < SETUP_CHUNKS; k++) { const double ms = g_chunk_ns[k] / 1e6; sum += ms; if (ms > mx) mx = ms; }
            sp += (SDL_GetTicksNS() - t_pool0) / 1e6; ss += sum; sm += mx; n++;
            if (n % 60 == 0) fprintf(stderr, "[classify-split] %u: pool wall %.2f ms, chunk sum %.2f, longest chunk %.2f\n", n, sp / n, ss / n, sm / n);
        }
    }
    if (c.fail) return 0;
    size_t np = 0, nsz = 0; uint32_t nd = 0;
    for (int k = 0; k < SETUP_CHUNKS; k++) {
        c.pofs[k] = np; c.tofs[k] = nsz; c.sofs[k] = nd;
        np += SC(g)->cpoly[k].n; nsz += SC(g)->cstroke[k].n; nd += c.drawn[k];
    }
    if (!clist_reserve(&SC(g)->polys, np) || !clist_reserve(&SC(g)->strokes, nsz)) return 0;
    SC(g)->polys.n = np; SC(g)->strokes.n = nsz;
    pool_run(merge_job, &c, SETUP_CHUNKS);
    *nstrokes_out = nd;
    static int check = -1;
    if (check < 0) check = getenv("F117_SETUP_CHECK") != NULL;
    if (check) {                         /* the serial result, compared byte for byte */
        static unsigned n, bad; clist rp = { 0 }, rs = { 0 }; uint32_t rn = 0;
        uint32_t *rw = (uint32_t *)malloc((size_t)(in->nrec ? in->nrec : 1) * STROKE_WORDS * 4);
        int ok = rw && classify_serial(&rp, &rs, rw, &rn, in, w, h);
        if (ok) ok = rp.n == SC(g)->polys.n && rs.n == SC(g)->strokes.n && rn == nd &&
                     (!rp.n || !memcmp(rp.t, SC(g)->polys.t, rp.n * sizeof(ctri))) && (!rs.n || !memcmp(rs.t, SC(g)->strokes.t, rs.n * sizeof(ctri))) &&
                     (!rn || !memcmp(rw, sw, (size_t)rn * STROKE_WORDS * 4));
        n++; if (!ok) bad++;
        if (!ok && bad < 4) fprintf(stderr, "[setup-check] differs at picture %u (polys %zu vs %zu, strokes %zu vs %zu, drawn %u vs %u)\n", n, rp.n, SC(g)->polys.n, rs.n, SC(g)->strokes.n, rn, nd);
        if (n % 120 == 0) fprintf(stderr, "[setup-check] %u pictures checked, %u differ\n", n, bad);
        free(rp.t); free(rs.t); free(rw);
    }
    return 1;
}

#define UP_PIECE ((size_t)1 << 20)
typedef struct { Uint8 *dst; const Uint8 *src; size_t n; } up_piece;
typedef struct { up_piece *p; } up_ctx;
static void up_job(void *vc, int k) { const up_piece *q = &((up_ctx *)vc)->p[k]; memcpy(q->dst, q->src, q->n); }

/* Job 0 of the pack pool builds the decal face list (serial by nature: the chains depend on the insertion order, so it stays one loop in triangle
 * order); the pack chunks run beside it on the other threads (14 November 2026). It reads SC(g)->polys and writes only SC(g)->faces; the chunks write only pw and stw. */
typedef struct { gscratch *sc; uint32_t *pw, *stw; int faces, faces_async; } pack_ctx;
static void faces_add_tri(gscratch *sc, const ctri *tr)
{
    if (tr->kind) return; /* logic fills do not write surface depth */
    ex_tri tri; memcpy(tri.q, tr->q, sizeof tri.q); tri.area = tr->area;
    ex_planes plane = {0}; plane.ox = tr->dox; plane.oy = tr->doy;
    plane.base[0] = (uint64_t)tr->dbase; plane.px[0] = (uint64_t)tr->dpx; plane.py[0] = (uint64_t)tr->dpy;
    df_add_ex(&sc->faces, tr->paint_owner, &tri, &plane, 0);      /* R182: no search for repeats, which walked up to 540 faces for each face of a far patch of land; each triangle comes once here */
}
static void faces_build(gscratch *sc)
{
    df_reset(&sc->faces);
    for (size_t k = 0; k < sc->polys.n; ++k) faces_add_tri(sc, &sc->polys.t[k]);
}
/* The same list built from the classify's chunk lists (cpoly[0..SETUP_CHUNKS-1], whose concatenation in order is polys), each as soon as its chunk is finished, so
 * the work overlaps the classify. Same triangles in the same order: the same list. */
static void faces_build_chunks(gscratch *sc)
{
    df_reset(&sc->faces);
    for (int k = 0; k < SETUP_CHUNKS; k++) {
        while (!SDL_GetAtomicInt(&sc->cdone[k])) SDL_CPUPauseInstruction();
        const clist *l = &sc->cpoly[k];
        for (size_t j = 0; j < l->n; j++) faces_add_tri(sc, &l->t[j]);
    }
}
/* Part B (16 November 2026): the decal face list is one serial loop in triangle order (5.5 ms at the end of the flight), and it needs only the classified polygons, so
 * it runs on a thread of its own from the end of the classify, beside the binning and the pack chunks. Same loop, same list, byte for byte. One thread per scratch set: a
 * call that returns early leaves it running, and the next call on the set (or the destroy) waits for it before touching the lists. */
typedef struct { gscratch *sc; } fth_arg;
static fth_arg g_fth_arg[GSETS];
static int faces_thread_main(void *u)
{
    gscratch *sc = ((fth_arg *)u)->sc;
    for (;;) {
        SDL_WaitSemaphore(sc->fth.go);
        if (sc->fth.quit) break;
        if (sc->fth.chunks) faces_build_chunks(sc); else faces_build(sc);
        SDL_SignalSemaphore(sc->fth.done);
    }
    return 0;
}
static void faces_wait(gscratch *sc) { if (sc->fth.running) { SDL_WaitSemaphore(sc->fth.done); sc->fth.running = 0; } }
static int faces_start_mode(gpu_compose *g, int chunks)
{
    gscratch *sc = SC(g);
    faces_wait(sc);
    sc->fth.chunks = chunks;
    if (!sc->fth.th) {
        sc->fth.go = SDL_CreateSemaphore(0); sc->fth.done = SDL_CreateSemaphore(0);
        g_fth_arg[g_set_tls].sc = sc;
        if (sc->fth.go && sc->fth.done) sc->fth.th = SDL_CreateThread(faces_thread_main, "faces", &g_fth_arg[g_set_tls]);
        if (!sc->fth.th) return 0;
    }
    sc->fth.running = 1;
    SDL_SignalSemaphore(sc->fth.go);
    return 1;
}
static int faces_start(gpu_compose *g) { return faces_start_mode(g, 0); }
static int faces_start_chunks(gpu_compose *g) { return setup_threads() > 1 && faces_start_mode(g, 1); }
static void faces_thread_shutdown(gpu_compose *g)
{
    for (int si = 0; si < GSETS; si++) {
        gscratch *sc = &g->set[si].sc;
        faces_wait(sc);
        if (!sc->fth.th) continue;
        sc->fth.quit = 1; SDL_SignalSemaphore(sc->fth.go); SDL_WaitThread(sc->fth.th, NULL); sc->fth.th = NULL;
        SDL_DestroySemaphore(sc->fth.go); SDL_DestroySemaphore(sc->fth.done); sc->fth.go = sc->fth.done = NULL; sc->fth.quit = 0;
    }
}
static void pack_job(void *vc, int k)
{
    const pack_ctx *c = (const pack_ctx *)vc;
    if (k == 0) { if (c->faces && !c->faces_async) faces_build(c->sc); return; }
    k--;
    const size_t np = c->sc->polys.n, ns = c->sc->strokes.n;
    const size_t p0 = np * k / SETUP_CHUNKS, p1 = np * (k + 1) / SETUP_CHUNKS, s0 = ns * k / SETUP_CHUNKS, s1 = ns * (k + 1) / SETUP_CHUNKS;
    if (p1 > p0) memset(c->pw + p0 * 40, 0, (p1 - p0) * 160);
    if (s1 > s0) memset(c->stw + s0 * 40, 0, (s1 - s0) * 160);
    for (size_t j = p0; j < p1; j++) {
        const ctri *tr = &c->sc->polys.t[j]; uint32_t *wd = c->pw + j * 40;
        tri_words(wd, tr); wd[7] = tr->w7; wd[8] = tr->paint_index; wd[9] = tr->paint_owner; wd[10] = tr->kind;
    }
    for (size_t j = s0; j < s1; j++) { const ctri *tr = &c->sc->strokes.t[j]; uint32_t *wd = c->stw + j * 40; tri_words(wd, tr); wd[7] = tr->w7; }
}

/* ---- The hardware-rasterised composite (F117_HW_RASTER, on by default; owner's decision of 17 November 2026: pictures may differ from the exact compositor by a pixel here and there).
 * The records the compute path classifies are drawn here with the graphics pipeline: polygons with a depth buffer, the AND / OR / stipple fills as blend MIN / MAX / 0.5 on index
 * bit planes, the strokes as quads, then a resolve pass (palette lookup, the sea's smoothing) and an export pass into the pixel buffers the replace step reads. Same inputs and
 * outputs as gpu_compose_begin's compute passes; docs/gpu-compositor.md, "the hardware path". The rules still approximated: the ground rule (owner bit 11), the same-object decal
 * tolerance, the neighbour rules of strokes. */
typedef hw_seg_t hw_seg;
static int hw_seg_push(vec *v, size_t first, size_t count, int kind)
{
    const size_t n = v->n / sizeof(hw_seg);
    hw_seg *S = (hw_seg *)v->p;
    if (n > 0 && kind != HK_ZRESET && kind != HK_GROUND && S[n - 1].kind == kind && S[n - 1].first + S[n - 1].count == first) {
        S[n - 1].count += count;
        return 1;
    }
    if (!vec_reserve(v, (n + 1) * sizeof(hw_seg))) return 0;
    ((hw_seg *)v->p)[n] = (hw_seg){ first, count, kind, { 0, 0, 0, 0 } };
    hw_box_all(((hw_seg *)v->p)[n].box);
    return 1;
}
/* F117_HW_LAYERS=0: the batches stay as the picture's order makes them (hw_join_layers) */
static int hw_layers_on(void) { static int on = -1; if (on < 0) { const char *e = getenv("F117_HW_LAYERS"); on = !(e && atoi(e) == 0); } return on; }
/* a batch of a chunk's polygons, with the box they cover; to be put in layers, it stays apart from the one before it */
static int hw_chunk_seg(hw_chunk *ck, size_t first, size_t count, int kind)
{
    const size_t at = ck->seg.n;
    if (!hw_layers_on()) return hw_seg_push(&ck->seg, first, count, kind);
    if (!vec_reserve(&ck->seg, at + sizeof(hw_seg))) return 0;
    hw_seg *q = (hw_seg *)((char *)ck->seg.p + at);
    *q = (hw_seg){ first, count, kind, { ck->box[0], ck->box[1], ck->box[2], ck->box[3] } };
    hw_box_none(ck->box);
    return 1;
}
/* On by default since 3 December 2026 (the owner, after full-screen timing and pictures); F117_HW_RASTER=0, F117_HW_CLIP_BANDS=0 and F117_HW_GROUND_TIES=0 turn each off.
 * The exact compute compositor stays the checker: the picture guards set F117_HW_RASTER=0. */
static int hw_on(void) { static int on = -1; if (on < 0) { const char *e = getenv("F117_HW_RASTER"); on = !(e && e[0] == '0'); } return on; }
static int hw_ground_ties(void)
{
    static int on = -1;
    if (on < 0) {
        const char *value = getenv("F117_HW_GROUND_TIES");
        on = !(value && atoi(value) == 0);
    }
    return on;
}

/* F117_HW_GROUND_UNDER=0 turns off the over-the-ground rule (on with F117_HW_GROUND_TIES) */
static int hw_ground_under(void)
{
    static int on = -1;
    if (on < 0) { const char *value = getenv("F117_HW_GROUND_UNDER"); on = hw_ground_ties() && !(value && atoi(value) == 0); }
    return on;
}

/* A later face of the same object wins a depth tie within a hundredth of a percent (the exact compositor's k = 0.9999): its depth is scaled
 * by 1 / 0.9999 when built (a stripe painted on a hangar door showed a row of the door through it). On with F117_HW_GROUND_TIES; F117_HW_POLY_TIE=0 off. */
static int hw_poly_tie(void)
{
    static int on = -1;
    if (on < 0) { const char *value = getenv("F117_HW_POLY_TIE"); on = hw_ground_ties() && !(value && atoi(value) == 0); }
    return on;
}

static int hw_fuse_resolve(void) { static int on = -1; if (on < 0) { const char *e = getenv("F117_FUSE_HW_RESOLVE"); on = !(e && atoi(e) == 0); } return on; }
static int hw_edge_scissor(void) { static int on = -1; if (on < 0) { const char *e = getenv("F117_HW_EDGE_SCISSOR"); on = !(e && atoi(e) == 0); } return on; }

/* The lines and the lights look up what the polygons left at a pixel, the owner and its depth (surf): they are drawn in a pass that does not draw to it. */
static int hw_reads_surface(int kind) { return kind == HK_LINE || kind == HK_LINE_GROUND || (kind >= HK_POINT && kind < HK_N); }

/* Lights against lines, as the exact compositor sorts them (strokes_x.hlsl, "stroke competition"): the nearer one shows, not the later one, or a dark ground line
 * drawn later covers the lights in front of it. The lines are drawn first; the depth, slope and object of the last and of the nearest line at each pixel go into two textures (HK_EDGE_LAST, HK_EDGE_NEAR), the
 * polygons' owner and depth into a third (surf), and the lights' pixel shader
 * (point_ps in hw.hlsl) compares itself with both. F117_HW_STROKE_DEPTH=0: the later one shows. */
static int hw_square_lines(void);
static int hw_stroke_depth(void)
{
    static int on = -1;
    if (on < 0) { const char *value = getenv("F117_HW_STROKE_DEPTH"); on = hw_ground_under() && hw_square_lines() && !(value && atoi(value) == 0); }
    return on;
}

/* lines with screen-aligned square ends, as the default draws them (on unless F117_HW_SQUARE_LINES=0) */
static int hw_square_lines(void)
{
    static int on = -1;
    if (on < 0) { const char *value = getenv("F117_HW_SQUARE_LINES"); on = !(value && atoi(value) == 0); }
    return on;
}

static SDL_GPUShader *hw_shader(SDL_GPUDevice *d, const char *dir, const char *name, SDL_GPUShaderStage st, const char *entry, Uint32 samplers)       /* samplers: a vertex program's count of number blocks instead */
{
    size_t sz = 0; SDL_GPUShaderFormat format; void *code = gpu_program_load(d, dir, name, &sz, &format);
    if (!code) return NULL;
    SDL_GPUShaderCreateInfo ci; memset(&ci, 0, sizeof ci);
    ci.code = (const Uint8 *)code; ci.code_size = sz; ci.entrypoint = gpu_program_entry(format, entry); ci.format = format; ci.stage = st; if (st == SDL_GPU_SHADERSTAGE_VERTEX) ci.num_uniform_buffers = samplers;
    else { ci.num_samplers = samplers; ci.num_uniform_buffers = strcmp(entry, "rps") != 0; }      /* OwnSurface in hw.hlsl */
    SDL_GPUShader *s = SDL_CreateGPUShader(d, &ci);
    SDL_free(code);
    return s;
}
enum { HB_OVR, HB_NONE, HB_MIN, HB_MAX, HB_STIP, HB_ADD };
static SDL_GPUColorTargetDescription hw_target(SDL_GPUTextureFormat f, int b)
{
    SDL_GPUColorTargetDescription t; memset(&t, 0, sizeof t); t.format = f;
    SDL_GPUColorTargetBlendState *s = &t.blend_state;
    if (b == HB_NONE) { s->enable_color_write_mask = true; s->color_write_mask = 0; }
    else if (b == HB_MIN || b == HB_MAX || b == HB_ADD) {
        s->enable_blend = true; s->src_color_blendfactor = s->src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE; s->dst_color_blendfactor = s->dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        s->color_blend_op = s->alpha_blend_op = b == HB_MIN ? SDL_GPU_BLENDOP_MIN : b == HB_ADD ? SDL_GPU_BLENDOP_ADD : SDL_GPU_BLENDOP_MAX;
    } else if (b == HB_STIP) {
        s->enable_blend = true; s->src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA; s->dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA; s->color_blend_op = SDL_GPU_BLENDOP_ADD;
        /* the alpha stays the pixel's own: the resolve reads alpha 0.7..0.8 as the deferred flash's mark (hw.hlsl rps), and a stipple's alpha is its
         * opacity, so a true-blend cell (R113) of opacity 179..204 came out as palette colour 0Dh (18 Dec; the original's half never fell in that band) */
        s->src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO; s->dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE; s->alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    }
    return t;
}

/* the pipelines, once; 0 when a shader or pipeline is missing (the caller then uses the compute path) */
static int hw_init(gpu_compose *g)
{
    if (g->hw.tried) return g->hw.ok;
    g->hw.tried = 1;
    SDL_GPUDevice *d = g->dev; const char *dir = g->shader_dir;
    SDL_GPUShader *vs = hw_shader(d, dir, "gpu_hw_vs", SDL_GPU_SHADERSTAGE_VERTEX, "vs", 0), *ps = hw_shader(d, dir, "gpu_hw_ps", SDL_GPU_SHADERSTAGE_FRAGMENT, "ps", 0);
    SDL_GPUShader *rvs = hw_shader(d, dir, "gpu_hw_rvs", SDL_GPU_SHADERSTAGE_VERTEX, "rvs", 0), *rps = hw_shader(d, dir, "gpu_hw_rps", SDL_GPU_SHADERSTAGE_FRAGMENT, "rps", 5);
    SDL_GPUShader *ground_vs = hw_ground_ties() ? hw_shader(d, dir, "gpu_hw_ground_vs", SDL_GPU_SHADERSTAGE_VERTEX, "ground_vs", 0) : NULL;
    if (!vs || !ps || !rvs || !rps) { fprintf(stderr, "[hw-raster] shaders missing beside the program: the compute path is used\n"); return 0; }
    SDL_GPUShader *under_vs = hw_ground_ties() ? hw_shader(d, dir, "gpu_hw_under_vs", SDL_GPU_SHADERSTAGE_VERTEX, "under_vs", 0) : NULL;
    SDL_GPUShader *ground_obj_vs = hw_ground_ties() ? hw_shader(d, dir, "gpu_hw_ground_obj_vs", SDL_GPU_SHADERSTAGE_VERTEX, "ground_obj_vs", 0) : NULL;
    SDL_GPUShader *edge_ps = hw_stroke_depth() ? hw_shader(d, dir, "gpu_hw_edge_ps", SDL_GPU_SHADERSTAGE_FRAGMENT, "edge_ps", 1) : NULL;
    SDL_GPUShader *line_ps = hw_stroke_depth() ? hw_shader(d, dir, "gpu_hw_line_ps", SDL_GPU_SHADERSTAGE_FRAGMENT, "line_ps", 1) : NULL;
    SDL_GPUShader *point_ps = hw_stroke_depth() ? hw_shader(d, dir, "gpu_hw_point_ps", SDL_GPU_SHADERSTAGE_FRAGMENT, "point_ps", 3) : NULL;
    if (hw_ground_ties() && (!ground_vs || !under_vs || !ground_obj_vs)) return 0;
    if (hw_stroke_depth() && (!edge_ps || !line_ps || !point_ps)) return 0;
    size_t sz = 0; SDL_GPUShaderFormat format; void *code = gpu_program_load(d, dir, "gpu_hw_export", &sz, &format);
    if (code) {
        SDL_GPUComputePipelineCreateInfo ci; memset(&ci, 0, sizeof ci);
        ci.code = (const Uint8 *)code; ci.code_size = sz; ci.entrypoint = gpu_program_entry(format, "main"); ci.format = format;
        ci.num_readonly_storage_textures = 2; ci.num_readwrite_storage_buffers = 3; ci.num_uniform_buffers = 1; ci.threadcount_x = 16; ci.threadcount_y = 16; ci.threadcount_z = 1;
        g->hw.pexport = SDL_CreateGPUComputePipeline(d, &ci);
        SDL_free(code);
    }
    if (!g->hw.pexport) { fprintf(stderr, "[hw-raster] the export shader is missing or refused: the compute path is used\n"); return 0; }
    code = gpu_program_load(d, dir, "gpu_replace_hw_tex", &sz, &format);
    if (code) {
        SDL_GPUComputePipelineCreateInfo ci; memset(&ci, 0, sizeof ci);
        ci.code = (const Uint8 *)code; ci.code_size = sz; ci.entrypoint = gpu_program_entry(format, "main"); ci.format = format;
        ci.num_readonly_storage_textures = 5; ci.num_readonly_storage_buffers = 4; ci.num_readwrite_storage_textures = 1; ci.num_uniform_buffers = 1;
        ci.threadcount_x = 16; ci.threadcount_y = 16; ci.threadcount_z = 1;
        g->hw.preplace_tex = SDL_CreateGPUComputePipeline(d, &ci);
        SDL_free(code);
    }
    SDL_GPUVertexBufferDescription vb = { 0, sizeof(hw_vtx), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0 };
    SDL_GPUVertexAttribute at[5] = { { 0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(hw_vtx, x) }, { 1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT, offsetof(hw_vtx, d) },
                                     { 2, 0, SDL_GPU_VERTEXELEMENTFORMAT_UINT, offsetof(hw_vtx, c) }, { 3, 0, SDL_GPU_VERTEXELEMENTFORMAT_UINT, offsetof(hw_vtx, own) },
                                     { 4, 0, SDL_GPU_VERTEXELEMENTFORMAT_UINT, offsetof(hw_vtx, tag) } };
    const char *points = getenv("F117_HW_POINT_INSTANCES");
    SDL_GPUShader *point_vs = !(points && *points == '0') && point_ps && hw_square_lines()
        ? hw_shader(d, dir, "gpu_hw_point_vs", SDL_GPU_SHADERSTAGE_VERTEX, "point_vs", 0) : NULL;
    SDL_GPUVertexBufferDescription point_vb = { 0, sizeof(hw_point), SDL_GPU_VERTEXINPUTRATE_INSTANCE, 0 };
    SDL_GPUVertexAttribute point_at[] = { { 0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(hw_point, x0) },
        { 1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT, offsetof(hw_point, d) },
        { 2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(hw_point, x1) },
        { 3, 0, SDL_GPU_VERTEXELEMENTFORMAT_UINT, offsetof(hw_point, c) },
        { 4, 0, SDL_GPU_VERTEXELEMENTFORMAT_UINT, offsetof(hw_point, own) },
        { 5, 0, SDL_GPU_VERTEXELEMENTFORMAT_UINT, offsetof(hw_point, tag) } };
    const SDL_GPUTextureFormat FC = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    static const int blends[HK_N][4] = { { HB_OVR, HB_OVR, HB_OVR, HB_OVR }, { HB_OVR, HB_OVR, HB_OVR, HB_OVR }, { 0, 0, 0, 0 },
                                         { HB_NONE, HB_MIN, HB_MIN, HB_ADD }, { HB_NONE, HB_MAX, HB_MAX, HB_ADD }, { HB_STIP, HB_NONE, HB_NONE, HB_OVR }, { HB_OVR, HB_OVR, HB_OVR, HB_OVR },
                                         { HB_OVR, HB_OVR, HB_OVR, HB_OVR }, { HB_OVR, HB_OVR, HB_OVR, HB_OVR }, { HB_NONE, HB_NONE, HB_NONE, HB_NONE }, { HB_OVR, HB_OVR, HB_OVR, HB_OVR }, { HB_OVR, HB_OVR, HB_OVR, HB_OVR }, { HB_OVR, HB_OVR, HB_OVR, HB_OVR } };
    for (int pk = 0; pk < HK_N; pk++) {
        const int info = pk >= HK_EDGE_UNDER, k = pk >= HK_POINT ? HK_LINE : pk;
        if (pk >= HK_POINT && !point_ps) continue;
        if (k == HK_ZRESET) continue;
        if (k >= HK_GROUND && !ground_vs) continue;
        SDL_GPUColorTargetDescription ct[5]; for (int j = 0; j < 4; j++) ct[j] = hw_target(FC, blends[k][j]);
        /* the polygons' owner and depth: what paints a surface writes it, lines, lights and logic fills leave it */
        const int surface = k == HK_POLY || k == HK_DOT || k == HK_GROUND || k == HK_GROUND_TIE || k == HK_OBJ || k == HK_GROUND_OBJ;
        ct[4] = hw_target(SDL_GPU_TEXTUREFORMAT_R32G32_UINT, surface ? HB_OVR : HB_NONE);
        SDL_GPUGraphicsPipelineCreateInfo pi; memset(&pi, 0, sizeof pi);
        pi.vertex_shader = k == HK_GROUND_TIE ? ground_vs : k == HK_UNDER ? under_vs : k == HK_GROUND_OBJ ? ground_obj_vs : vs; pi.fragment_shader = info ? edge_ps : pk >= HK_POINT ? point_ps : line_ps && hw_reads_surface(pk) ? line_ps : ps;
        pi.vertex_input_state.vertex_buffer_descriptions = &vb; pi.vertex_input_state.num_vertex_buffers = 1; pi.vertex_input_state.vertex_attributes = at; pi.vertex_input_state.num_vertex_attributes = SDL_arraysize(at);
        pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL; pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE; pi.rasterizer_state.enable_depth_clip = false;
        pi.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
        pi.depth_stencil_state.compare_op = k == HK_DOT || k == HK_UNDER || k == HK_LINE_GROUND ? SDL_GPU_COMPAREOP_ALWAYS : SDL_GPU_COMPAREOP_GREATER_OR_EQUAL;
        pi.depth_stencil_state.enable_depth_test = true;
        pi.depth_stencil_state.enable_depth_write = (k == HK_POLY || k == HK_DOT || k == HK_GROUND || k == HK_UNDER || k == HK_OBJ || k == HK_GROUND_OBJ);
        if (pi.depth_stencil_state.enable_depth_write || k == HK_LINE || k == HK_GROUND_TIE || k == HK_LINE_GROUND) {
            /* Stencil bit 0 protects old-style far dots from strokes. Bit 1 marks
             * ground so the coplanar redraw applies only over a ground surface. */
            SDL_GPUStencilOpState so; memset(&so, 0, sizeof so);
            so.fail_op = SDL_GPU_STENCILOP_KEEP; so.depth_fail_op = SDL_GPU_STENCILOP_KEEP;
            /* HK_UNDER: where a polygon covers ground (bit 1), the depth goes to the far plane and the mark is cleared, so the
             * polygon then draws over the ground and its own segment still sorts by depth (the exact compositor's k = 0). */
            so.pass_op = k == HK_UNDER ? SDL_GPU_STENCILOP_ZERO : pi.depth_stencil_state.enable_depth_write ? SDL_GPU_STENCILOP_REPLACE : SDL_GPU_STENCILOP_KEEP;
            /* Ground (reference 2) tests bit 2 (an object's pixel): HK_GROUND where it is clear, HK_GROUND_OBJ (depth / 1.03) where it is set. */
            so.compare_op = k == HK_LINE || k == HK_GROUND_OBJ ? SDL_GPU_COMPAREOP_NOT_EQUAL : k == HK_GROUND_TIE || k == HK_UNDER || k == HK_LINE_GROUND || (k == HK_GROUND && ground_obj_vs) ? SDL_GPU_COMPAREOP_EQUAL : SDL_GPU_COMPAREOP_ALWAYS;
            pi.depth_stencil_state.enable_stencil_test = true; pi.depth_stencil_state.front_stencil_state = so; pi.depth_stencil_state.back_stencil_state = so;
            pi.depth_stencil_state.compare_mask = k == HK_LINE ? 1 : k == HK_GROUND_TIE || k == HK_UNDER || k == HK_LINE_GROUND ? 2 : (k == HK_GROUND && ground_obj_vs) || k == HK_GROUND_OBJ ? 4 : 7;
            pi.depth_stencil_state.write_mask = 7;
        }
        pi.target_info.color_target_descriptions = ct; pi.target_info.num_color_targets = hw_reads_surface(pk) || !hw_stroke_depth() ? 4 : 5; pi.target_info.depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT_S8_UINT; pi.target_info.has_depth_stencil_target = true;
        if (pk >= HK_POINT) {
            /* The lights decide in their shader (HK_POINT: no tests here). HK_EDGE_UNDER: the ground under a line is pushed to the far plane, since lines ignore it;
             * then HK_EDGE_NEAR keeps the nearest line. The scene's depth is not used after this. HK_EDGE_LAST and HK_EDGE_LAST_GROUND: tested as the lines are drawn. */
            static const struct { int test, z_always, z_write, mask; } t[HK_N - HK_POINT] = { { 0, 0, 0, 0 }, { 1, 1, 1, 2 }, { 1, 0, 1, 1 }, { 1, 0, 0, 1 }, { 1, 1, 0, 2 } };
            const int q = pk - HK_POINT;
            SDL_GPUStencilOpState so; memset(&so, 0, sizeof so);
            so.fail_op = so.depth_fail_op = so.pass_op = SDL_GPU_STENCILOP_KEEP;
            so.compare_op = pk == HK_EDGE_NEAR || pk == HK_EDGE_LAST ? SDL_GPU_COMPAREOP_NOT_EQUAL : SDL_GPU_COMPAREOP_EQUAL;
            pi.depth_stencil_state.compare_op = t[q].z_always ? SDL_GPU_COMPAREOP_ALWAYS : SDL_GPU_COMPAREOP_GREATER_OR_EQUAL;
            pi.depth_stencil_state.enable_depth_test = pi.depth_stencil_state.enable_stencil_test = t[q].test != 0;
            pi.depth_stencil_state.enable_depth_write = t[q].z_write != 0;
            pi.depth_stencil_state.front_stencil_state = so; pi.depth_stencil_state.back_stencil_state = so;
            pi.depth_stencil_state.compare_mask = (Uint8)t[q].mask; pi.depth_stencil_state.write_mask = 0;
            if (pk == HK_EDGE_UNDER) pi.vertex_shader = under_vs;
        }
        if (info) { ct[0] = hw_target(SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT, pk == HK_EDGE_UNDER ? HB_NONE : HB_OVR); pi.target_info.num_color_targets = 1; }
        if (pk == HK_POINT && point_vs) {
            pi.vertex_shader = point_vs;
            pi.vertex_input_state.vertex_buffer_descriptions = &point_vb;
            pi.vertex_input_state.vertex_attributes = point_at;
            pi.vertex_input_state.num_vertex_attributes = SDL_arraysize(point_at);
            g->hw.pipe[pk] = SDL_CreateGPUGraphicsPipeline(d, &pi);
            SDL_ReleaseGPUShader(d, point_vs);
            point_vs = NULL;
            if (g->hw.pipe[pk]) {
                g->hw.point_instances = 1;
                fprintf(stderr, "[hw-raster] point-light instances on\n");
                continue;
            }
            pi.vertex_shader = vs;
            pi.vertex_input_state.vertex_buffer_descriptions = &vb;
            pi.vertex_input_state.vertex_attributes = at;
            pi.vertex_input_state.num_vertex_attributes = SDL_arraysize(at);
        }
        g->hw.pipe[pk] = SDL_CreateGPUGraphicsPipeline(d, &pi);
        if (!g->hw.pipe[pk]) {
            if (point_vs) SDL_ReleaseGPUShader(d, point_vs);
            if (ground_vs) SDL_ReleaseGPUShader(d, ground_vs);
            if (under_vs) SDL_ReleaseGPUShader(d, under_vs);
            if (ground_obj_vs) SDL_ReleaseGPUShader(d, ground_obj_vs);
            if (edge_ps) SDL_ReleaseGPUShader(d, edge_ps);
            if (line_ps) SDL_ReleaseGPUShader(d, line_ps);
            if (point_ps) SDL_ReleaseGPUShader(d, point_ps);
            SDL_ReleaseGPUShader(d, vs); SDL_ReleaseGPUShader(d, ps); SDL_ReleaseGPUShader(d, rvs); SDL_ReleaseGPUShader(d, rps);
            fprintf(stderr, "[hw-raster] pipeline %d refused: %s\n", pk, SDL_GetError());
            return 0;
        }
    }
    if (line_ps) SDL_ReleaseGPUShader(d, line_ps);
    if (ground_vs) SDL_ReleaseGPUShader(d, ground_vs);
    if (under_vs) SDL_ReleaseGPUShader(d, under_vs);
    if (ground_obj_vs) SDL_ReleaseGPUShader(d, ground_obj_vs);
    if (edge_ps) SDL_ReleaseGPUShader(d, edge_ps);
    if (point_ps) SDL_ReleaseGPUShader(d, point_ps);
    {   /* Opt-in GPU far-scenery instancing pipeline (F117_GPU_FAR_INST=1, Step 3): reuses ps(VOut i) and 5-target depth/stencil state. */
        SDL_GPUShader *far_vs = hw_shader(d, dir, "gpu_hw_far_vs", SDL_GPU_SHADERSTAGE_VERTEX, "far_inst_vs", 1);
        if (far_vs) {
            SDL_GPUColorTargetDescription ct[5];
            for (int j = 0; j < 4; j++) ct[j] = hw_target(FC, HB_OVR);
            ct[4] = hw_target(SDL_GPU_TEXTUREFORMAT_R32G32_UINT, HB_OVR);
            SDL_GPUVertexBufferDescription fvb[2] = {
                { 0, sizeof(gpu_far_vtx), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0 },
                { 1, sizeof(gpu_far_inst), SDL_GPU_VERTEXINPUTRATE_INSTANCE, 0 },
            };
            SDL_GPUVertexAttribute fat[7] = {
                { 0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(gpu_far_vtx, lx) },
                { 1, 0, SDL_GPU_VERTEXELEMENTFORMAT_UINT,   offsetof(gpu_far_vtx, mesh_item) },
                { 2, 0, SDL_GPU_VERTEXELEMENTFORMAT_UINT,   offsetof(gpu_far_vtx, idx_bias) },
                { 3, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(gpu_far_inst, ox) },
                { 4, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT,  offsetof(gpu_far_inst, scale) },
                { 5, 1, SDL_GPU_VERTEXELEMENTFORMAT_UINT,   offsetof(gpu_far_inst, own) },
                { 6, 1, SDL_GPU_VERTEXELEMENTFORMAT_UINT,   offsetof(gpu_far_inst, tag) },
            };
            SDL_GPUGraphicsPipelineCreateInfo pi; memset(&pi, 0, sizeof pi);
            pi.vertex_shader = far_vs; pi.fragment_shader = ps;
            pi.vertex_input_state.vertex_buffer_descriptions = fvb; pi.vertex_input_state.num_vertex_buffers = 2;
            pi.vertex_input_state.vertex_attributes = fat; pi.vertex_input_state.num_vertex_attributes = 7;
            pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
            pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL; pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE; pi.rasterizer_state.enable_depth_clip = false;
            pi.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
            pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_GREATER_OR_EQUAL;
            pi.depth_stencil_state.enable_depth_test = true;
            pi.depth_stencil_state.enable_depth_write = true;
            SDL_GPUStencilOpState so; memset(&so, 0, sizeof so);
            so.fail_op = SDL_GPU_STENCILOP_KEEP; so.depth_fail_op = SDL_GPU_STENCILOP_KEEP; so.pass_op = SDL_GPU_STENCILOP_REPLACE;
            so.compare_op = SDL_GPU_COMPAREOP_ALWAYS;
            pi.depth_stencil_state.enable_stencil_test = true; pi.depth_stencil_state.front_stencil_state = so; pi.depth_stencil_state.back_stencil_state = so;
            pi.depth_stencil_state.compare_mask = 7; pi.depth_stencil_state.write_mask = 7;
            pi.target_info.color_target_descriptions = ct; pi.target_info.num_color_targets = hw_stroke_depth() ? 5 : 4;
            pi.target_info.depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT_S8_UINT; pi.target_info.has_depth_stencil_target = true;
            g->hw.far_pipe = SDL_CreateGPUGraphicsPipeline(d, &pi);
            SDL_ReleaseGPUShader(d, far_vs);
        }
    }
    SDL_ReleaseGPUShader(d, vs); SDL_ReleaseGPUShader(d, ps);
    {
        SDL_GPUColorTargetDescription ct = hw_target(FC, HB_OVR);
        SDL_GPUGraphicsPipelineCreateInfo pi; memset(&pi, 0, sizeof pi);
        pi.vertex_shader = rvs; pi.fragment_shader = rps; pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL; pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE; pi.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
        pi.target_info.color_target_descriptions = &ct; pi.target_info.num_color_targets = 1;
        g->hw.rpipe = SDL_CreateGPUGraphicsPipeline(d, &pi);
        SDL_ReleaseGPUShader(d, rvs); SDL_ReleaseGPUShader(d, rps);
        if (!g->hw.rpipe) { fprintf(stderr, "[hw-raster] resolve pipeline refused: %s\n", SDL_GetError()); return 0; }
    }
    SDL_GPUSamplerCreateInfo si; memset(&si, 0, sizeof si); si.min_filter = si.mag_filter = SDL_GPU_FILTER_NEAREST; si.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    si.address_mode_u = si.address_mode_v = si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    g->hw.smp = SDL_CreateGPUSampler(d, &si);
    if (!g->hw.smp) return 0;
    fprintf(stderr, "[hw-raster] on: pictures are drawn with the graphics pipeline (a pixel here and there from the exact compositor)\n");
    g->hw.ok = 1;
    return 1;
}

typedef struct { double x, y, z; } hw_dv;
static int hw_clip(const remaster_v3 *in, int n, double nz, hw_dv *out)
{
    int m = 0;
    for (int i = 0; i < n && m < 38; i++) {
        const remaster_v3 a = in[i], b = in[(i + 1) % n];
        const int ia = a.z >= nz, ib = b.z >= nz;
        if (ia) out[m++] = (hw_dv){ a.x, a.y, a.z };
        if (ia != ib) { const double k = (nz - a.z) / ((double)b.z - a.z); out[m++] = (hw_dv){ a.x + k * ((double)b.x - a.x), a.y + k * ((double)b.y - a.y), nz }; }
    }
    return m;
}
/* the clear: the whole picture at the far plane, with no palette index */
static int hw_emit_clear(vec *v, uint32_t colour)
{
    static const float xy[6][2] = { { -1, 1 }, { 1, 1 }, { -1, -1 }, { 1, 1 }, { 1, -1 }, { -1, -1 } };
    const size_t n = v->n / sizeof(hw_vtx);
    if (!vec_reserve(v, (n + 6) * sizeof(hw_vtx))) return 0;
    hw_vtx *q = (hw_vtx *)v->p + n;
    for (int k = 0; k < 6; k++) q[k] = (hw_vtx){ xy[k][0], xy[k][1], 1e-6f, hw_pack_colour(colour, 0xFFFF), hw_own_index(16, 0xFFFF), 0 };
    return 1;
}

static int hw_ensure_tex(gpu_compose *g, gset *s, int w, int h)
{
    if (s->hw.w == w && s->hw.h == h && s->hw.pt[0]) return 1;
    if (getenv("F117_HW_TIMING")) fprintf(stderr, "[hw-raster] set %d: targets made for %dx%d (were %dx%d)\n", (int)(s - g->set), w, h, s->hw.w, s->hw.h);
    for (int k = 0; k < 4; k++) if (s->hw.pt[k]) { SDL_ReleaseGPUTexture(g->dev, s->hw.pt[k]); s->hw.pt[k] = NULL; }
    if (s->hw.tout) { SDL_ReleaseGPUTexture(g->dev, s->hw.tout); s->hw.tout = NULL; }
    if (s->hw.dpt) { SDL_ReleaseGPUTexture(g->dev, s->hw.dpt); s->hw.dpt = NULL; }
    for (int e = 0; e < 2; e++) if (s->hw.edge[e]) { SDL_ReleaseGPUTexture(g->dev, s->hw.edge[e]); s->hw.edge[e] = NULL; }
    if (s->hw.surf) { SDL_ReleaseGPUTexture(g->dev, s->hw.surf); s->hw.surf = NULL; }
    SDL_GPUTextureCreateInfo ti; memset(&ti, 0, sizeof ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D; ti.width = (Uint32)w; ti.height = (Uint32)h; ti.layer_count_or_depth = 1; ti.num_levels = 1; ti.sample_count = SDL_GPU_SAMPLECOUNT_1;
    ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM; ti.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_READ;
    for (int k = 0; k < 4; k++) if (!(s->hw.pt[k] = SDL_CreateGPUTexture(g->dev, &ti))) return 0;
    if (!(s->hw.tout = SDL_CreateGPUTexture(g->dev, &ti))) return 0;
    if (hw_stroke_depth()) {
        SDL_GPUTextureCreateInfo ei = ti; ei.format = SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT; ei.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        for (int e = 0; e < 2; e++) if (!(s->hw.edge[e] = SDL_CreateGPUTexture(g->dev, &ei))) return 0;
        ei.format = SDL_GPU_TEXTUREFORMAT_R32G32_UINT;
        if (!(s->hw.surf = SDL_CreateGPUTexture(g->dev, &ei))) return 0;
    }
    ti.format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT_S8_UINT; ti.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
    if (!(s->hw.dpt = SDL_CreateGPUTexture(g->dev, &ti))) return 0;
    if (!s->hw.tpal) {
        SDL_GPUTextureCreateInfo pi = ti; pi.width = 256; pi.height = 1; pi.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM; pi.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_READ;
        if (!(s->hw.tpal = SDL_CreateGPUTexture(g->dev, &pi))) return 0;
    }
    s->hw.w = w; s->hw.h = h; s->hw.edge_dirty = 1;
    g->warmup_done = 0;
    return 1;
}

/* the same job as gpu_compose_begin's compute path, for F117_HW_RASTER; 1 on success, 0 when the compute path has to be used */
typedef struct { const gpu_compose_in *in; hw_chunk *ch; double fw, fh; float DS; int clip_bands, ground_ties, poly_tie, square_lines, stroke_depth, point_instances; uint32_t far_at; double kx, ky; int layers; float unit_x, unit_y; } hw_build_ctx;   /* kx, ky: pixels drawn per pixel of the picture (gpu_compose_in.rw, rh) */
/* a polygon that takes part in the same-object tie: a flat polygon, not a far dot, not ground (with the ground rules on) */
static int hw_tie_counted(const hw_build_ctx *x, const gpu_trace_rec *r)
{
    return x->poly_tie && r->kind == REMASTER_T_POLYGON && r->paint_owner != 0xFFFFF7FEu && !(x->ground_ties && (r->paint_owner & 0x800u));
}
/* The wide sky strips can extend tens of thousands of pixels beyond the viewport.
 * Clip their shared edges in double precision before the hardware's float clipper.
 * Carry the gradient with the edge; rounding colours here would introduce seams. */
typedef struct { double x, y, c[3]; } hw_band_vertex;
static int hw_band_clip(hw_band_vertex *v, int n, double w, double h)
{
    hw_band_vertex tmp[48];
    for (int edge = 0; edge < 4 && n; edge++) {
        const int axis = edge / 2;
        const double bound = edge & 1 ? (axis ? h : w) : 0.0;
        int out = 0;
        for (int k = 0; k < n; k++) {
            const hw_band_vertex a = v[k], b = v[(k + 1) % n];
            const double av = axis ? a.y : a.x, bv = axis ? b.y : b.x;
            const int ai = edge & 1 ? av <= bound : av >= bound, bi = edge & 1 ? bv <= bound : bv >= bound;
            if (ai) tmp[out++] = a;
            if (ai != bi) {
                const double t = (bound - av) / (bv - av);
                hw_band_vertex p = { a.x + t * (b.x - a.x), a.y + t * (b.y - a.y), { 0, 0, 0 } };
                if (axis) p.y = bound; else p.x = bound;
                for (int j = 0; j < 3; j++) p.c[j] = a.c[j] + t * (b.c[j] - a.c[j]);
                tmp[out++] = p;
            }
        }
        n = out; memcpy(v, tmp, (size_t)n * sizeof *v);
    }
    return n;
}
/* R181: 1 when the triangle can colour a pixel: a pixel's centre lies in it, or within REACH of a pixel of it. The graphics card draws a pixel only when its centre is inside, and may move a corner
 * to its own grid first (1/256 of a pixel with Direct3D, at worst 1/16 elsewhere, so 1/32 away). Over a dense town most of the 900,000 triangles of a picture are smaller than a pixel. */
static int hw_box_seen(const double (*at)[2], int n)            /* the same for the box around n corners */
{
    const double REACH = 0.04;
    double x0 = at[0][0], x1 = x0, y0 = at[0][1], y1 = y0;
    for (int k = 1; k < n; k++) { const double x = at[k][0], y = at[k][1]; if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
    if (!(x0 > -32.0 && y0 > -32.0 && x1 < 65536.0 && y1 < 65536.0)) return 1;
    return (int)(x0 - REACH - 0.5 + 64.0) + 1 <= (int)(x1 + REACH - 0.5 + 64.0) && (int)(y0 - REACH - 0.5 + 64.0) + 1 <= (int)(y1 + REACH - 0.5 + 64.0);
}
static int hw_tri_seen(const double a[2], const double b[2], const double c[2])
{
    const double REACH = 0.04;
    double x0 = a[0] < b[0] ? a[0] : b[0], x1 = a[0] > b[0] ? a[0] : b[0], y0 = a[1] < b[1] ? a[1] : b[1], y1 = a[1] > b[1] ? a[1] : b[1];
    if (c[0] < x0) x0 = c[0]; if (c[0] > x1) x1 = c[0]; if (c[1] < y0) y0 = c[1]; if (c[1] > y1) y1 = c[1];
    if (!(x1 - x0 < 3.0 && y1 - y0 < 3.0 && x0 > -16.0 && y0 > -16.0 && x1 < 65536.0 && y1 < 65536.0)) return 1;
    const int i0 = (int)(x0 - REACH - 0.5 + 64.0) - 63, i1 = (int)(x1 + REACH - 0.5 + 64.0) - 64, j0 = (int)(y0 - REACH - 0.5 + 64.0) - 63, j1 = (int)(y1 + REACH - 0.5 + 64.0) - 64;    /* the centres i + 0.5 that the box reaches */
    if (i0 > i1 || j0 > j1) return 0;
    const double *e[4] = { a, b, c, a };
    const double turn = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]) < 0 ? -1.0 : 1.0;
    for (int j = j0; j <= j1; j++) for (int i = i0; i <= i1; i++) {
        int in = 1;
        for (int k = 0; k < 3 && in; k++) {
            const double dx = (e[k + 1][0] - e[k][0]) * turn, dy = (e[k + 1][1] - e[k][1]) * turn;
            if (dx * (j + 0.5 - e[k][1]) - dy * (i + 0.5 - e[k][0]) < -REACH * (fabs(dx) + fabs(dy)) - 1e-9) in = 0;
        }
        if (in) return 1;
    }
    return 0;
}

static inline int hw_emit_poly(hw_build_ctx *x, hw_chunk *ck, const gpu_compose_in *in,
                               int *cur, size_t *curfirst, uint32_t *prev_obj, unsigned *run_k,
                               const double tie_tbl[64], double inv_fw2, double inv_fh2,
                               uint32_t r_kind, uint8_t r_op, uint32_t r_value, uint32_t r_color,
                               uint32_t r_paint_index, uint32_t r_paint_owner,
                               const remaster_v3 *r_v, int r_n, const uint32_t *r_colors,
                               double cx, double cy, double sx, double sy, double nz, double sc,
                               uint32_t rec_idx, int is_raw)
{
    const float DS = x->DS;
    vec *pv = &ck->poly;
    const size_t nv0 = pv->n / sizeof(hw_vtx);
#define HNDCX(vx) ((float)((vx) * inv_fw2 - 1.0))
#define HNDCY(vy) ((float)(1.0 - (vy) * inv_fh2))
    /* The same-object tie (hw_poly_tie). The exact rule: a later face wins while its depth is at least 0.9999 of the depth stored. The stored
     * depth here is already scaled, so the k-th face of a run of one object's faces takes 1 / 0.9999^k: each then beats the one before it as in
     * the exact compositor (a single 1 / 0.9999 for every face gave the faces of a run equal standing, and rounding picked between a hangar
     * door's overlapping faces pixel by pixel: R49). The run is decided before clipping and counted from
     * the record stream, so a clipped-away face and a chunk boundary do not restart it. */
    double tie_scale = 1.0;
    const int counted = x->poly_tie && r_kind == REMASTER_T_POLYGON && r_paint_owner != 0xFFFFF7FEu && !(x->ground_ties && (r_paint_owner & 0x800u));
    if (counted) {
        const uint32_t obj = r_paint_owner >> 12;
        if (*prev_obj == 0xFFFFFFFFu) {
            *run_k = 0;
            if (is_raw) {
                remaster_cursor back; remaster_cursor_at(&back, (const remaster_frame *)in->raw_prims);
                for (uint32_t j = rec_idx; j-- > 0; ) {
                    const remaster_prim *q = remaster_frame_at(&back, j);
                    if (q->kind != SCENE_POLYGON || q->n < 3) continue;
                    unsigned tmp_idx = 0;
                    if (word_style(q->colour_word, q->darken, &tmp_idx) != 0) continue;
                    if (!(x->poly_tie && q->owner != 0xFFFFF7FEu && !(x->ground_ties && (q->owner & 0x800u)))) continue;
                    if ((q->owner >> 12) != obj) break;
                    (*run_k)++;
                }
            } else {
                for (uint32_t j = rec_idx; j-- > 0; ) {
                    const gpu_trace_rec *q = trace_record_at(in, j);
                    if (!hw_tie_counted(x, q)) continue;
                    if ((q->paint_owner >> 12) != obj) break;
                    (*run_k)++;
                }
            }
        } else if (obj == *prev_obj) (*run_k)++;
        else *run_k = 0;
        if (*run_k) tie_scale = *run_k < 64 ? tie_tbl[*run_k] : pow(0.9999, (double)*run_k);
        *prev_obj = obj;
    }
    /* A stipple takes the tie scale of the run it falls in: it is laid over what that run's last face drew (an R113 true-blend cell over its own solid cell,
     * all of one sprite's cells one owner), which the exact compositor compares by the depth stored, iz >= 0.9999 d; unscaled, it lay behind a run's later
     * faces (up to 1 / 0.9999^k nearer) and failed, so the hardware path showed the stepped picture (18 Dec). At a chunk's start the run is found as a face finds it. */
    else if (x->poly_tie && r_kind == REMASTER_T_LOGIC && r_op == REMASTER_STIPPLE) {
        if (*prev_obj == 0xFFFFFFFFu) {
            uint32_t obj = 0xFFFFFFFFu; int n = -1;
            remaster_cursor back; remaster_cursor_at(&back, (const remaster_frame *)in->raw_prims);
            for (uint32_t j = rec_idx; j-- > 0; ) {
                uint32_t qo; int qc;
                if (is_raw) {
                    const remaster_prim *q = remaster_frame_at(&back, j);
                    unsigned tmp_idx = 0;
                    qc = q->kind == SCENE_POLYGON && q->n >= 3 && word_style(q->colour_word, q->darken, &tmp_idx) == 0 &&
                         q->owner != 0xFFFFF7FEu && !(x->ground_ties && (q->owner & 0x800u));
                    qo = q->owner >> 12;
                } else {
                    const gpu_trace_rec *q = trace_record_at(in, j);
                    qc = hw_tie_counted(x, q); qo = q->paint_owner >> 12;
                }
                if (!qc) continue;
                if (obj == 0xFFFFFFFFu) obj = qo;
                else if (qo != obj) break;
                n++;
            }
            if (obj != 0xFFFFFFFFu) { *prev_obj = obj; *run_k = n; }
        }
        if (*prev_obj != 0xFFFFFFFFu && *run_k) tie_scale = *run_k < 64 ? tie_tbl[*run_k] : pow(0.9999, (double)*run_k);
    }
    float px_[40], py_[40], pd[40];
    const double d_scale = sc * (double)DS / tie_scale;
    int all_front = r_n >= 3 && r_n <= 40;
    for (int k = 0; k < r_n && all_front; k++) if (r_v[k].z < nz) all_front = 0;
    int m;
    if (all_front) {
        m = r_n;
        for (int k = 0; k < m; k++) {
            const double iz = 1.0 / (double)r_v[k].z;
            px_[k] = HNDCX(cx + sx * (double)r_v[k].x * iz);
            py_[k] = HNDCY(cy + sy * (double)r_v[k].y * iz);
            pd[k] = (float)(d_scale * iz);
        }
    } else {
        hw_dv c[40]; m = hw_clip(r_v, r_n, nz, c); if (m < 3) return 1;
        for (int k = 0; k < m; k++) {
            const double iz = 1.0 / c[k].z;
            px_[k] = HNDCX(cx + sx * c[k].x * iz);
            py_[k] = HNDCY(cy + sy * c[k].y * iz);
            pd[k] = (float)(d_scale * iz);
        }
    }
    float min_x = px_[0], max_x = px_[0], min_y = py_[0], max_y = py_[0];
    for (int k = 1; k < m; k++) {
        if (px_[k] < min_x) min_x = px_[k]; if (px_[k] > max_x) max_x = px_[k];
        if (py_[k] < min_y) min_y = py_[k]; if (py_[k] > max_y) max_y = py_[k];
    }
    if (max_x < -1.0f || min_x > 1.0f || max_y < -1.0f || min_y > 1.0f) return 1;
    int sk = HK_POLY; uint32_t own = r_kind == REMASTER_T_SHADED ? 16u | 32u : 0u, idx = r_paint_index, col0 = r_color;
    if (in->late_palette && r_kind == REMASTER_T_POLYGON && idx == 0x0D) own |= 128u;
    if (r_kind == REMASTER_T_POLYGON && r_paint_owner == 0xFFFFF7FEu) sk = HK_DOT;
    if (x->ground_ties && r_kind == REMASTER_T_POLYGON && (r_paint_owner & 0x800u)) sk = HK_GROUND;
    if (x->ground_ties && r_kind == REMASTER_T_POLYGON && sk == HK_POLY && (r_paint_owner >> 12) != 0) sk = HK_OBJ;
    if (r_kind == REMASTER_T_LOGIC) {
        idx = r_value & 255u;
        if (r_op == REMASTER_STIPPLE) { sk = HK_STIP; own = 2 | (r_value >> 8 & 255u) << 16; col0 = in->palette[r_value & 255]; }   /* bits 16..23: R113 opacity (hw.hlsl) */
        /* own bit 2: a fill that can move the ground's stripes to a water's colours (band_palette_moves) */
        else if (r_op == REMASTER_OR) { sk = HK_OR; own = 1 | ((r_value & 0x0F) == 0 ? 4u : 0u); }
        else { sk = HK_AND; own = 1 | ((r_value & 0x6F) == 0x6F ? 4u : 0u); }
    }
    if (counted) own |= (uint32_t)*run_k << 12;           /* ps in hw.hlsl takes the tie's scale off the depth it keeps for lights and lines (R189) */
    uint64_t unseen = 0;                    /* bit k: the triangle 0, k, k + 1 reaches no pixel's centre */
    {
        static int skip = -1;
        if (skip < 0) { const char *e = getenv("F117_HW_UNSEEN"); skip = !(e && atoi(e) == 0); }       /* 0: every triangle is sent */
        const double pw = x->fw * x->kx * 0.5, ph = x->fh * x->ky * 0.5;
        if (skip && r_kind != REMASTER_T_SHADED && (max_x - min_x) * pw < 24.0 && (max_y - min_y) * ph < 24.0) {
            double at[40][2]; int left = 0;
            for (int k = 0; k < m; k++) { at[k][0] = ((double)px_[k] + 1.0) * pw; at[k][1] = (1.0 - (double)py_[k]) * ph; }
            if (hw_box_seen(at, m)) for (int k = 1; k + 1 < m; k++) if (hw_tri_seen(at[0], at[k], at[k + 1])) left++; else unseen |= 1ull << k;
            if (!left) { if (sk != HK_GROUND) ck->cut = 1; return 1; }
        }
    }
    if (!nv0) ck->head_cut = ck->cut;
    const int apart = x->layers && sk == *cur && sk != HK_GROUND && nv0 > *curfirst && !hw_box_near(ck->box, min_x, min_y, max_x, max_y, x->unit_x, x->unit_y);
    if (sk != *cur || (sk == HK_GROUND && ck->cut) || apart) {           /* ground patches with something else between them stay two draws even when that something is left out */
        if (nv0 > *curfirst && !hw_chunk_seg(ck, *curfirst, nv0 - *curfirst, *cur)) { ck->fail = 1; return 0; }
        *cur = sk; *curfirst = nv0;
    }
    ck->cut = 0;
    hw_box_join(ck->box, min_x, min_y, max_x, max_y);
    size_t nv_add = (size_t)(m - 2) * 3;
    for (uint64_t u = unseen; u; u &= u - 1) nv_add -= 3;
    if (!vec_reserve(pv, (nv0 + nv_add) * sizeof(hw_vtx))) { ck->fail = 1; return 0; }
    hw_vtx *out = (hw_vtx *)pv->p + nv0;
    const uint32_t tag = r_kind == REMASTER_T_POLYGON ? r_paint_owner : 0u;
    const int shaded = r_kind == REMASTER_T_SHADED;
    hw_vtx pk[40];
    if (shaded) {
        const float inv255 = 1.0f / 255.0f;
        for (int k = 0; k < m; k++) {
            const uint32_t col = r_colors && k < r_n ? r_colors[k] : col0;
            const float rgb[3] = { (float)((col >> 16) & 255) * inv255, (float)((col >> 8) & 255) * inv255, (float)(col & 255) * inv255 };
            pk[k].x = px_[k]; pk[k].y = py_[k];
            hw_pack_band(&pk[k], pd[k], rgb, idx);
        }
    } else {
        const uint32_t pc = hw_pack_colour(col0, idx), po = hw_own_index(own, idx);
        for (int k = 0; k < m; k++) pk[k] = (hw_vtx){ px_[k], py_[k], pd[k], pc, po, tag };
    }
    for (int k = 1; k + 1 < m; k++) { if (unseen >> k & 1) continue; out[0] = pk[0]; out[1] = pk[k]; out[2] = pk[k + 1]; out += 3; }
#undef HNDCX
#undef HNDCY
    return 1;
}

static inline int hw_emit_line(hw_build_ctx *x, hw_chunk *ck, const gpu_compose_in *in,
                               double inv_fw2, double inv_fh2,
                               const remaster_v3 v0, const remaster_v3 v1,
                               double cx, double cy, double sx, double sy, double nz, double sc, double bias,
                               double r_width, uint32_t r_color, uint32_t r_paint_index, uint32_t r_paint_owner)
{
    const double fw = x->fw, fh = x->fh; const float DS = x->DS;
#define HNDCX(vx) ((float)((vx) * inv_fw2 - 1.0))
#define HNDCY(vy) ((float)(1.0 - (vy) * inv_fh2))
    if (v0.z < nz && v1.z < nz) return 1;
    hw_dv a = { v0.x, v0.y, v0.z }, b = { v1.x, v1.y, v1.z };
    if (a.z < nz) { const double k = (nz - a.z) / (b.z - a.z); a = (hw_dv){ a.x + k * (b.x - a.x), a.y + k * (b.y - a.y), nz }; }
    else if (b.z < nz) { const double k = (nz - b.z) / (a.z - b.z); b = (hw_dv){ b.x + k * (a.x - b.x), b.y + k * (a.y - b.y), nz }; }
    const double ax = cx + sx * a.x / a.z, ay = cy + sy * a.y / a.z, bx = cx + sx * b.x / b.z, by = cy + sy * b.y / b.z;
    double dx = bx - ax, dy = by - ay, L = sqrt(dx * dx + dy * dy); const double hwid = (r_width > 1.0 ? r_width : 1.0) * 0.5;
    if ((ax < -hwid - 2.0 && bx < -hwid - 2.0) || (ax > fw + hwid + 2.0 && bx > fw + hwid + 2.0) ||
        (ay < -hwid - 2.0 && by < -hwid - 2.0) || (ay > fh + hwid + 2.0 && by > fh + hwid + 2.0))
        return 1;
    if (L < 1e-6) { dx = 1; dy = 0; L = 1; }
    const double nx = -dy / L * hwid, ny = dx / L * hwid, ex = dx / L * hwid, ey = dy / L * hwid;
    const double ax0 = ax - ex, ay0 = ay - ey, bx0 = bx + ex, by0 = by + ey;
    const double line_tol = 0.97;
    const float da = (float)(bias * sc / a.z * DS / line_tol), db = (float)(bias * sc / b.z * DS / line_tol);
    const uint32_t pi = r_paint_index;
    const int is_point = x->stroke_depth && v0.x == v1.x && v0.y == v1.y && v0.z == v1.z;
    vec *lv = is_point ? &ck->point : &ck->line;
    uint32_t own = x->stroke_depth ? 8u | ((r_paint_owner & 0x800u) ? 64u : 0u) | (hidden_lines_on() ? 0x400u : 0u) | (r_paint_owner & 0xFFFFF000u) : 8u;
    if (in->late_palette && pi == 0x0D) own |= 128u;
    if (x->stroke_depth) { const int c = remaster_own_class(sc); own |= (c & 1 ? 4u : 0u) | (c & 2 ? 0x800u : 0u); }      /* room_of in hw.hlsl */
    const uint32_t pc = hw_pack_colour(r_color, pi), po = hw_own_index(own, pi);
    const uint32_t centre = is_point ? ax >= 0 && ay >= 0 && ax * x->kx < 8191 && ay * x->ky < 8191 ? (uint32_t)(ax * x->kx * 8.0 + 0.5) << 16 | (uint32_t)(ay * x->ky * 8.0 + 0.5) : 0xFFFFFFFFu : 0u;      /* a light: its centre in eighths of a pixel, all ones: off the picture */
    if (is_point) {
        int x0 = (int)floor(ax - hwid - 2.0), y0 = (int)floor(ay - hwid - 2.0);
        int x1 = (int)ceil(ax + hwid + 2.0), y1 = (int)ceil(ay + hwid + 2.0);
        if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0;
        if (x1 > (int)fw) x1 = (int)fw; if (y1 > (int)fh) y1 = (int)fh;
        if (x0 < x1 && y0 < y1) {
            if (!ck->has_pt) { ck->pt_x0 = x0; ck->pt_y0 = y0; ck->pt_x1 = x1; ck->pt_y1 = y1; ck->has_pt = 1; }
            else { if (x0 < ck->pt_x0) ck->pt_x0 = x0; if (y0 < ck->pt_y0) ck->pt_y0 = y0; if (x1 > ck->pt_x1) ck->pt_x1 = x1; if (y1 > ck->pt_y1) ck->pt_y1 = y1; }
        }
    }
    if (is_point && x->point_instances) {
        const size_t offset = lv->n;
        if (!vec_reserve(lv, offset + sizeof(hw_point))) { ck->fail = 1; return 0; }
        hw_point *point = (hw_point *)((char *)lv->p + offset);
        /* a small light on a stretched canvas: a whole number of pixels each way, so it does not change between one and two as it moves */
        double hx = hwid, hy = hwid;
        if (x->kx != 1.0 && 2.0 * hwid * x->kx < 4.0) { const double c = floor(2.0 * hwid * x->kx + 0.5); hx = (c > 1.0 ? c : 1.0) * 0.5 / x->kx; }
        if (x->ky != 1.0 && 2.0 * hwid * x->ky < 4.0) { const double c = floor(2.0 * hwid * x->ky + 0.5); hy = (c > 1.0 ? c : 1.0) * 0.5 / x->ky; }
        *point = (hw_point){ HNDCX(ax - hx), HNDCY(ay - hy), da, HNDCX(ax + hx), HNDCY(ay + hy), pc, po, centre };
        return 1;
    }
    const size_t line_from = lv->n;
    const double slope = L > 1e-6 && x->stroke_depth ? ((double)db - da) / (L * L) : 0.0, slope_x = slope * dx, slope_y = slope * dy;
    if (x->square_lines) {
        /* The default stamps a screen-aligned square along the line, so its ends are flat on top: the shape is the hull of the two end squares'
         * corners (a hexagon; a rectangle when the line is level or upright), each corner with its own end's depth. F117_HW_SQUARE_LINES=0: the old rotated quad. */
        int H[16];
        const int nh = hw_square_hull(ax, ay, bx, by, hwid, H);
        if (nh >= 3) {
            const size_t nlv = line_from / sizeof(hw_vtx), nv_add = (size_t)(nh - 2) * 3;
            if (!vec_reserve(lv, (nlv + nv_add) * sizeof(hw_vtx))) { ck->fail = 1; return 0; }
            hw_vtx *lout = (hw_vtx *)lv->p + nlv, pk[16];
            uint32_t away[16];                          /* each corner's place across and along the line, in pixels drawn (line_middle in hw.hlsl, R189) */
            const double ux = dx * x->kx, uy = dy * x->ky, ul = sqrt(ux * ux + uy * uy), half = ul * 0.5 > 1.25 ? ul * 0.5 : 1.25;
            const int has_away = x->stroke_depth && !is_point && ul > 1e-6 && remaster_own_steps() > 0.0;      /* seen end on a line has no direction */
            for (int q = 0; q < nh; q++) {
                double px, py;
                hw_square_corner(ax, ay, bx, by, hwid, H[q], &px, &py);
                const double qx = (px - ax) * x->kx, qy = (py - ay) * x->ky;
                away[q] = has_away ? hw_line_away((qy * ux - qx * uy) / ul, ((qx * ux + qy * uy) / ul - ul * 0.5) / half) : 0u;
                pk[q] = (hw_vtx){ HNDCX(px), HNDCY(py), (float)(x->stroke_depth ? da + slope_x * (px - ax) + slope_y * (py - ay) : H[q] & 4 ? db : da), pc, po, has_away ? away[q] : centre };
            }
            for (int q = 1; q + 1 < nh; q++, lout += 3) { lout[0] = pk[0]; lout[1] = pk[q]; lout[2] = pk[q + 1]; }
            if (x->stroke_depth && !is_point) {     /* the same shape again, with the slope in place of the colour */
                const size_t iv = ck->info.n / sizeof(hw_vtx);
                if (!vec_reserve(&ck->info, (iv + nv_add) * sizeof(hw_vtx))) { ck->fail = 1; return 0; }
                hw_vtx *iout = (hw_vtx *)ck->info.p + iv;
                const uint32_t sx_bits = hw_float_bits((float)(slope_x / x->kx)), sy_bits = hw_float_bits((float)(slope_y / x->ky));      /* per pixel drawn, not per pixel of the picture */
                for (int q = 0; q < nh; q++) { pk[q].c = sx_bits; pk[q].own = own | HW_OWN_SLOPE; pk[q].tag = sy_bits; if (has_away) { pk[q].c = 0; pk[q].own |= 16u; pk[q].tag = away[q]; } }
                for (int q = 1; q + 1 < nh; q++, iout += 3) { iout[0] = pk[0]; iout[1] = pk[q]; iout[2] = pk[q + 1]; }
            }
        }
        return 1;
    }
    {
        const size_t nlv = lv->n / sizeof(hw_vtx);
        if (!vec_reserve(lv, (nlv + 6) * sizeof(hw_vtx))) { ck->fail = 1; return 0; }
        hw_vtx *lout = (hw_vtx *)lv->p + nlv;
        const float x_p = HNDCX(ax0 + nx), y_p = HNDCY(ay0 + ny);
        const float x_m = HNDCX(ax0 - nx), y_m = HNDCY(ay0 - ny);
        const float x_bp = HNDCX(bx0 + nx), y_bp = HNDCY(by0 + ny);
        const float x_bm = HNDCX(bx0 - nx), y_bm = HNDCY(by0 - ny);
        const hw_vtx qv[6] = {
            { x_p, y_p, da, pc, po, 0 },
            { x_m, y_m, da, pc, po, 0 },
            { x_bp, y_bp, db, pc, po, 0 },
            { x_m, y_m, da, pc, po, 0 },
            { x_bm, y_bm, db, pc, po, 0 },
            { x_bp, y_bp, db, pc, po, 0 },
        };
        memcpy(lout, qv, sizeof qv);
    }
#undef HNDCX
#undef HNDCY
    return 1;
}

/* a shaded band clipped to the picture (hw_band_clip); 0 when memory runs out */
static int hw_emit_band(hw_chunk *ck, const gpu_trace_rec *r, int *cur, size_t *curfirst, double fw, double fh, double inv_fw2, double inv_fh2,
                        double cx, double cy, double sx, double sy, double nz, double sc, float DS)
{
    vec *pv = &ck->poly;
    const size_t nv0 = pv->n / sizeof(hw_vtx);
    hw_band_vertex b[48];
    for (int k = 0; k < r->n; k++) {
        if (r->v[k].z < nz) return 1;
        b[k].x = cx + sx * (double)r->v[k].x / r->v[k].z;
        b[k].y = cy + sy * (double)r->v[k].y / r->v[k].z;
        for (int j = 0; j < 3; j++) b[k].c[j] = (double)(r->colors[k] >> (16 - 8 * j) & 255) / 255.0;
    }
    const int m = hw_band_clip(b, r->n, fw, fh);
    if (*cur != HK_POLY) {
        if (nv0 > *curfirst && !hw_chunk_seg(ck, *curfirst, nv0 - *curfirst, *cur)) { ck->fail = 1; return 0; }
        *cur = HK_POLY; *curfirst = nv0;
    }
    if (m < 3) return 1;
    hw_box_all(ck->box);
    if (!vec_reserve(pv, (nv0 + (size_t)(m - 2) * 3) * sizeof(hw_vtx))) { ck->fail = 1; return 0; }
    hw_vtx *out = (hw_vtx *)pv->p + nv0, pk[48];
    const float d = (float)(sc / r->v[0].z * DS);
    for (int k = 0; k < m; k++) {
        const float rgb[3] = { (float)b[k].c[0], (float)b[k].c[1], (float)b[k].c[2] };
        pk[k].x = (float)(b[k].x * inv_fw2 - 1.0); pk[k].y = (float)(1.0 - b[k].y * inv_fh2);
        hw_pack_band(&pk[k], d, rgb, r->paint_index);
    }
    for (int k = 1; k + 1 < m; k++, out += 3) { out[0] = pk[0]; out[1] = pk[k]; out[2] = pk[k + 1]; }
    return 1;
}

/* Chunk k of the hardware path's vertex build: the polygons and logic fills of the records from..to in order (with the segments of equal kind they make), then their strokes. */
static void hw_build_job(void *vc, int k)
{
    hw_build_ctx *x = (hw_build_ctx *)vc; hw_chunk *ck = &x->ch[k]; const gpu_compose_in *in = x->in;
    const double fw = x->fw, fh = x->fh, inv_fw2 = 2.0 / fw, inv_fh2 = 2.0 / fh; const float DS = x->DS;
    static double tie_tbl[64]; static int tie_init;
    if (!tie_init) { for (int tk = 0; tk < 64; tk++) tie_tbl[tk] = pow(0.9999, (double)tk); tie_init = 1; }
    vec *pv = &ck->poly; pv->n = 0; ck->line.n = 0; ck->info.n = 0; ck->point.n = 0; ck->seg.n = 0; ck->fail = 0; ck->late_palette_unsafe = 0; ck->has_pt = 0; ck->cut = ck->head_cut = 0; hw_box_none(ck->box);
#define HSEG(hf, hc, hk) do { if ((hc) && !hw_chunk_seg(ck, (hf), (hc), (hk))) { ck->fail = 1; return; } } while (0)
    int cur = HK_POLY; size_t curfirst = 0;
    uint32_t prev_obj = 0xFFFFFFFFu;        /* the object of the last polygon (hw_poly_tie) */
    unsigned run_k = 0;                     /* its place in a run of one object's faces */
    if (in->raw_prims && in->nraw_prims) {
        if (k == 0) {
            trace_cursor cur_hdr;
            if (in->nrec) trace_cursor_init(&cur_hdr, in, 0);
            for (uint32_t i = 0; i < in->nrec; i++) {
                const gpu_trace_rec *r = trace_cursor_at(&cur_hdr, i);
                const double cx = r->cx, cy = r->cy, sx = r->sx, sy = r->sy, nz = (double)r->near_z, sc = r->inv_depth_scale > 0 ? r->inv_depth_scale : 1.0;
                const size_t nv0 = pv->n / sizeof(hw_vtx);
                if (i == x->far_at) {
                    HSEG(curfirst, nv0 - curfirst, cur);
                    curfirst = nv0;
                    if (!hw_seg_push(&ck->seg, 0, 0, HK_FAR)) { ck->fail = 1; return; }
                }
                if (r->kind == REMASTER_T_CLEAR) {
                    if (!hw_emit_clear(pv, r->color)) { ck->fail = 1; return; }
                hw_box_all(ck->box);
                } else if (r->kind == REMASTER_T_ZRESET) {
                    HSEG(curfirst, nv0 - curfirst, cur); curfirst = nv0; cur = HK_POLY;
                    if (!hw_seg_push(&ck->seg, 0, 0, HK_ZRESET)) { ck->fail = 1; return; }
                } else if (r->kind == REMASTER_T_POLYGON || r->kind == REMASTER_T_SHADED || r->kind == REMASTER_T_LOGIC) {
                    if (x->clip_bands && r->kind == REMASTER_T_SHADED && r->n >= 3 && r->n <= 16) {
                        if (!hw_emit_band(ck, r, &cur, &curfirst, fw, fh, inv_fw2, inv_fh2, cx, cy, sx, sy, nz, sc, DS)) return;
                        continue;
                    }
                    if (!hw_emit_poly(x, ck, in, &cur, &curfirst, &prev_obj, &run_k, tie_tbl, inv_fw2, inv_fh2,
                                      r->kind, r->op, r->value, r->color, r->paint_index, r->paint_owner,
                                      r->v, r->n, r->colors, cx, cy, sx, sy, nz, sc, i, 0)) return;
                }
            }
            if (x->far_at == in->nrec) {
                const size_t nv0 = pv->n / sizeof(hw_vtx);
                HSEG(curfirst, nv0 - curfirst, cur);
                curfirst = nv0;
                if (!hw_seg_push(&ck->seg, 0, 0, HK_FAR)) { ck->fail = 1; return; }
            }
        }
        remaster_cursor raw; remaster_cursor_at(&raw, (const remaster_frame *)in->raw_prims);
        const double cx = in->raw_cx, cy = in->raw_cy, sx = in->raw_sx, sy = in->raw_sy, line_w = in->raw_line_w;
        const int far_persp = in->raw_far_light_perspective, late_palette = in->late_palette;
        const uint32_t *palette = in->palette;
        int has_cw = 0, last_ok = 0, last_style = 0;
        uint16_t last_cw = 0; uint8_t last_dk = 0;
        uint32_t last_col = 0; unsigned last_idx = 0;
        for (uint32_t i = ck->from; i < ck->to; i++) {
            const remaster_prim *pr = remaster_frame_at(&raw, i);
            const int is_poly = pr->kind == SCENE_POLYGON && pr->n >= 3;
            const int is_line = pr->kind == SCENE_LINES || pr->kind == SCENE_DOTS;
            if (!is_poly && !is_line) continue;
            uint32_t colour; unsigned idx = 0; int style = 0;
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
                if ((high < 0xFB && (high == 0x0D || low == 0x0D)) || (style == 3 && is_poly)) { ck->late_palette_unsafe = 1; return; }
            }
            const double nz = pr->flat ? remaster_ground_near_z(pr->inv_depth_scale) : (double)0x10000;
            const double sc = pr->inv_depth_scale > 0.0 ? pr->inv_depth_scale : 1.0;
            if (is_poly) {
                if (style >= 1) {
                    const uint8_t op = (uint8_t)(style == 1 ? REMASTER_AND : style == 2 ? REMASTER_OR : REMASTER_STIPPLE);
                    if (!hw_emit_poly(x, ck, in, &cur, &curfirst, &prev_obj, &run_k, tie_tbl, inv_fw2, inv_fh2,
                                      REMASTER_T_LOGIC, op, idx | (unsigned)pr->alpha << 8, 0, 0, 0,
                                      pr->v, pr->n, NULL, cx, cy, sx, sy, nz, sc, i, 1)) return;
                } else {
                    if (!hw_emit_poly(x, ck, in, &cur, &curfirst, &prev_obj, &run_k, tie_tbl, inv_fw2, inv_fh2,
                                      REMASTER_T_POLYGON, 0, 0, colour, (uint16_t)idx, pr->owner,
                                      pr->v, pr->n, NULL, cx, cy, sx, sy, nz, sc, i, 1)) return;
                }
            } else {
                const int is_lines = pr->kind == SCENE_LINES;
                const int count = is_lines ? (pr->n > 1 ? pr->n - 1 : 0) : pr->n;
                for (int m = 0; m < count; m++) {
                    const double w_px = is_lines ? remaster_far_width(pr, m, m + 1, line_w, far_persp)
                                                 : remaster_far_width(pr, m, m, line_w * 1.5, far_persp);
                    const remaster_v3 v1 = is_lines ? pr->v[m + 1] : pr->v[m];
                    if (!hw_emit_line(x, ck, in, inv_fw2, inv_fh2, pr->v[m], v1,
                                      cx, cy, sx, sy, nz, sc, 1.0, w_px, colour, (uint16_t)idx, pr->owner)) return;
                }
            }
        }
        HSEG(curfirst, pv->n / sizeof(hw_vtx) - curfirst, cur);
        return;
    }
    trace_cursor cur_poly;
    if (ck->from < ck->to) trace_cursor_init(&cur_poly, in, ck->from);
    for (uint32_t i = ck->from; i < ck->to; i++) {
        const gpu_trace_rec *r = trace_cursor_at(&cur_poly, i);
        const double cx = r->cx, cy = r->cy, sx = r->sx, sy = r->sy, nz = (double)r->near_z, sc = r->inv_depth_scale > 0 ? r->inv_depth_scale : 1.0;
        const size_t nv0 = pv->n / sizeof(hw_vtx);
        if (i == x->far_at) {
            HSEG(curfirst, nv0 - curfirst, cur);
            curfirst = nv0;
            if (!hw_seg_push(&ck->seg, 0, 0, HK_FAR)) { ck->fail = 1; return; }
        }
        if (r->kind == REMASTER_T_CLEAR) {
            if (!hw_emit_clear(pv, r->color)) { ck->fail = 1; return; }
                hw_box_all(ck->box);
        } else if (r->kind == REMASTER_T_ZRESET) {
            HSEG(curfirst, nv0 - curfirst, cur); curfirst = nv0; cur = HK_POLY;
            if (!hw_seg_push(&ck->seg, 0, 0, HK_ZRESET)) { ck->fail = 1; return; }
        } else if (r->kind == REMASTER_T_POLYGON || r->kind == REMASTER_T_SHADED || r->kind == REMASTER_T_LOGIC) {
            if (x->clip_bands && r->kind == REMASTER_T_SHADED && r->n >= 3 && r->n <= 16) {
                if (!hw_emit_band(ck, r, &cur, &curfirst, fw, fh, inv_fw2, inv_fh2, cx, cy, sx, sy, nz, sc, DS)) return;
                continue;
            }
            if (!hw_emit_poly(x, ck, in, &cur, &curfirst, &prev_obj, &run_k, tie_tbl, inv_fw2, inv_fh2,
                              r->kind, r->op, r->value, r->color, r->paint_index, r->paint_owner,
                              r->v, r->n, r->colors, cx, cy, sx, sy, nz, sc, i, 0)) return;
        }
    }
    HSEG(curfirst, pv->n / sizeof(hw_vtx) - curfirst, cur);
    {   /* the strokes and dots: quads with square caps, depth scaled by 1 / 0.97 (the decal tolerance) */
        trace_cursor cur_line;
        if (ck->line_from < ck->line_to) trace_cursor_init(&cur_line, in, ck->line_from);
        for (uint32_t i = ck->line_from; i < ck->line_to; i++) {
            const gpu_trace_rec *r = trace_cursor_at(&cur_line, i); if (r->kind != REMASTER_T_LINE) continue;
            const double cx = r->cx, cy = r->cy, sx = r->sx, sy = r->sy, nz = (double)r->near_z, sc = r->inv_depth_scale > 0 ? r->inv_depth_scale : 1.0, bias = r->line_bias > 0 ? r->line_bias : 1.5;
            if (!hw_emit_line(x, ck, in, inv_fw2, inv_fh2, r->v[0], r->v[1], cx, cy, sx, sy, nz, sc, bias, r->width, r->color, r->paint_index, r->paint_owner)) return;
        }
    }
#undef HSEG
}

typedef struct { uint32_t seg; size_t off; } hw_piece;       /* a chunk's batch: the picture's batch it went into, and how far in */
typedef struct { uint8_t *m; hw_chunk *ch; int nch; size_t base[4][HW_CHUNKS]; const hw_piece *piece; const size_t *to; size_t piece_of[HW_CHUNKS]; } hw_copy_ctx;      /* the byte where each chunk's polygons, lines, line information and lights go; with piece, the polygons go batch by batch, each to its place in to */
static void hw_copy_job(void *vc, int k)
{
    hw_copy_ctx *x = (hw_copy_ctx *)vc;
    const int list = k / x->nch, j = k % x->nch; const hw_chunk *c = &x->ch[j];
    const vec *v = list == 0 ? &c->poly : list == 1 ? &c->line : list == 2 ? &c->info : &c->point;
    if (list == 0 && x->piece) {
        const hw_seg *cs = (const hw_seg *)c->seg.p; const int n = (int)(c->seg.n / sizeof(hw_seg));
        for (int q = 0; q < n; q++) {
            const hw_piece *p = x->piece + x->piece_of[j] + q;
            if (cs[q].count) memcpy(x->m + (x->to[p->seg] + p->off) * sizeof(hw_vtx), (const hw_vtx *)v->p + cs[q].first, cs[q].count * sizeof(hw_vtx));
        }
    } else if (v->n) memcpy(x->m + x->base[list][j], v->p, v->n);
}

static int hw_resolve(gpu_compose *g, gset *s, SDL_GPUCommandBuffer *cb)
{
    SDL_GPUColorTargetInfo cti = { 0 };
    cti.texture = s->hw.tout;
    cti.load_op = SDL_GPU_LOADOP_DONT_CARE;
    cti.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, &cti, 1, NULL);
    if (!rp) { fprintf(stderr, "[hw-raster] resolve pass refused: %s\n", SDL_GetError()); return 0; }
    SDL_BindGPUGraphicsPipeline(rp, g->hw.rpipe);
    SDL_GPUTextureSamplerBinding sb[5] = { { s->hw.pt[0], g->hw.smp }, { s->hw.pt[1], g->hw.smp }, { s->hw.pt[2], g->hw.smp }, { s->hw.pt[3], g->hw.smp }, { s->hw.tpal, g->hw.smp } };
    SDL_BindGPUFragmentSamplers(rp, 0, sb, 5);
    SDL_DrawGPUPrimitives(rp, 3, 1, 0, 0);
    SDL_EndGPURenderPass(rp);
    profile_mark(g, cb, "hw_resolve_end");
    return 1;
}

/* The picture's batches put together by layers (hw_layers.h): s->hw.seg becomes the joined list, and the copying puts every batch's vertices where its layer has them. 1 when done; 0: the list
 * is as it was. F117_HW_LAYERS=0 turns it off. */
static int hw_join_layers(gset *s, hw_copy_ctx *cc, int w, int h)
{
    const int n = (int)(s->hw.seg.n / sizeof(hw_seg));
    if (!hw_layers_on()) return 0;
    const size_t tiles = hw_layer_tiles(w, h), to_at = (size_t)n * sizeof(size_t);
    if (!vec_reserve(&s->hw.work, to_at + (tiles + (size_t)n) * sizeof(uint32_t)) || !vec_reserve(&s->hw.joined, (size_t)n * sizeof(hw_seg))) return 0;
    size_t *to = (size_t *)s->hw.work.p;
    uint32_t *layer = (uint32_t *)((char *)s->hw.work.p + to_at);
    int16_t *tile = (int16_t *)(layer + n);
    const int layers = hw_layers((const hw_seg *)s->hw.seg.p, n, w, h, 1u << HK_ZRESET | 1u << HK_FAR, 1u << HK_GROUND, tile, layer);
    if (!layers || !vec_reserve(&s->hw.v, (size_t)layers * HW_LAYER_KINDS * sizeof(size_t))) return 0;
    const int m = hw_layers_join((const hw_seg *)s->hw.seg.p, n, layers, layer, (size_t *)s->hw.v.p, (hw_seg *)s->hw.joined.p, to);
    s->hw.v.n = 0;
    s->hw.joined.n = (size_t)m * sizeof(hw_seg);
    const vec t = s->hw.seg; s->hw.seg = s->hw.joined; s->hw.joined = t;
    cc->piece = (const hw_piece *)s->hw.piece.p; cc->to = to;
    return layers;
}
/* R192. A picture waits for the card to finish the set's picture before it, so that one at most is on its way. The wait stood before the draw calls were written;
 * nothing in them needs it: the card runs what it is given in order, and the upload takes turns between two buffers. Now it stands before the hand-over, so writing the
 * calls (4 to 5 ms over Central Europe) overlaps the card's work and no longer adds to it. F117_HW_LATE_WAIT=0: as before. */
static int hw_late_wait(const gset *s)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("F117_HW_LATE_WAIT"); on = !(e && atoi(e) == 0); }
#ifdef F117_GPU_TIMESTAMPS
    if (s->profile) return 0;               /* the time stamps of the picture before are read while nothing else is being written */
#else
    (void)s;
#endif
    return on;
}
static int hw_begin(gpu_compose *g, const gpu_compose_in *in, Uint64 t_start)
{
    if (!hw_init(g)) return 0;
    gset *s = GS(g);
    const int w = in->w, h = in->h, tw = in->tw;
    const int rw = in->rw > 0 ? in->rw : tw, rh = in->rh > 0 ? in->rh : h, own_size = rw != tw || rh != h;      /* the pixels drawn */
    const double kx = (double)rw / tw, ky = (double)rh / h;
    if (own_size && (!hw_fuse_resolve() || !g->hw.preplace_tex || !g->targets[0] || g->tgt_w != rw || g->tgt_h != rh)) return 0;
    const size_t px = (size_t)rw * rh;
    s->hw.seg.n = 0;
    vec *vv = &s->hw.v; vv->n = 0;
    double maxiz = in->max_inv_z;
    const int check_depth_bound = !in->raw_prims && getenv("F117_RECORD_DEPTH_BOUND_CHECK") != NULL;      /* built straight from the frame there are no records to scan: remaster_live.c checks the bound itself */
    if (!(maxiz > 0) || check_depth_bound) {
        double scanned = 0;
        for (uint32_t i = 0; i < in->nrec; i++) {
            const gpu_trace_rec *r = trace_record_at(in, i);
            if (r->near_z > 0 && (r->kind == REMASTER_T_POLYGON || r->kind == REMASTER_T_LINE)) {
                const double scale = r->inv_depth_scale > 0 ? r->inv_depth_scale : 1.0;
                const double inv_z = scale / r->near_z;
                if (inv_z > scanned) scanned = inv_z;
            }
        }
        if (check_depth_bound && maxiz > 0 && maxiz != scanned)
            fprintf(stderr, "[hw-depth-bound] recorder %.17g differs from scan %.17g\n", maxiz, scanned);
        maxiz = scanned;
    }
    const float DS = maxiz > 0 ? (float)(1.0 / maxiz) : 1.0f;
    const double fw = (double)tw, fh = (double)h;
    int nch = 1, nmade = 0, nlayer = 0;
    size_t nvtx = 0, nbytes = 0, info_first = 0, info_count = 0;
    int has_pt = 0, pt_x0 = tw, pt_y0 = h, pt_x1 = 0, pt_y1 = 0;
    hw_copy_ctx cc; memset(&cc, 0, sizeof cc);
    {   /* the vertices on the setup pool, in contiguous chunks of the records: the same vertices in the same order as one serial pass, merged here */
        static int serial = -1; if (serial < 0) serial = getenv("F117_HW_BUILD_SERIAL") != NULL;     /* =1: one chunk, the serial order (the check that the chunks merge to the same vertices) */
        const uint32_t total_items = in->raw_prims && in->nraw_prims ? in->nraw_prims : in->nrec;
        nch = total_items >= 4096 && !serial ? HW_CHUNKS : 1;
        static int clip_bands = -1;
        if (clip_bands < 0) { const char *e = getenv("F117_HW_CLIP_BANDS"); clip_bands = !(e && atoi(e) == 0); }
        static double unit_px = -1; if (unit_px < 0) { const char *e = getenv("F117_HW_UNIT"); unit_px = e ? atof(e) : 32; }
        hw_build_ctx bx = { in, s->hw.ch, fw, fh, DS, clip_bands, hw_ground_ties(), hw_poly_tie(), hw_square_lines(), hw_stroke_depth(), g->hw.point_instances, UINT32_MAX, kx, ky, hw_layers_on(), (float)(2.0 * unit_px / rw), (float)(2.0 * unit_px / rh) };
        /* Split the stream after the background, even when the first
         * object would otherwise merge with the last band. */
        if (in->nfar_inst) {
            bx.far_at = 0;
            while (bx.far_at < in->nrec) {
                int kind = trace_record_at(in, bx.far_at)->kind;
                if (kind != REMASTER_T_CLEAR && kind != REMASTER_T_SHADED && kind != REMASTER_T_ZRESET) break;
                bx.far_at++;
            }
        }
        if (in->raw_prims && in->nraw_prims) {
            for (int k = 0; k < nch; k++) {
                s->hw.ch[k].from = (uint32_t)((uint64_t)in->nraw_prims * k / nch);
                s->hw.ch[k].to = (uint32_t)((uint64_t)in->nraw_prims * (k + 1) / nch);
                s->hw.ch[k].line_from = s->hw.ch[k].line_to = 0;
            }
        } else if (in->nscene > 0 && in->nscene < in->nrec) {
            const uint32_t nlines = in->nrec - in->nscene;
            for (int k = 0; k < nch; k++) {
                s->hw.ch[k].from = (uint32_t)((uint64_t)in->nscene * k / nch);
                s->hw.ch[k].to = (uint32_t)((uint64_t)in->nscene * (k + 1) / nch);
                s->hw.ch[k].line_from = in->nscene + (uint32_t)((uint64_t)nlines * k / nch);
                s->hw.ch[k].line_to = in->nscene + (uint32_t)((uint64_t)nlines * (k + 1) / nch);
            }
        } else {
            for (int k = 0; k < nch; k++) {
                s->hw.ch[k].from = s->hw.ch[k].line_from = (uint32_t)((uint64_t)in->nrec * k / nch);
                s->hw.ch[k].to = s->hw.ch[k].line_to = (uint32_t)((uint64_t)in->nrec * (k + 1) / nch);
            }
        }
        pool_run(hw_build_job, &bx, nch);
        for (int k = 0; k < nch; k++) if (s->hw.ch[k].fail || s->hw.ch[k].late_palette_unsafe) return 0;
        size_t base = 0;
        int cut = 0;                        /* something was left out between the last polygon merged and this chunk's first */
        s->hw.piece.n = 0;
        for (int k = 0; k < nch; k++) {
            const hw_chunk *c = &s->hw.ch[k];
            if (c->has_pt) {
                if (!has_pt) { pt_x0 = c->pt_x0; pt_y0 = c->pt_y0; pt_x1 = c->pt_x1; pt_y1 = c->pt_y1; has_pt = 1; }
                else { if (c->pt_x0 < pt_x0) pt_x0 = c->pt_x0; if (c->pt_y0 < pt_y0) pt_y0 = c->pt_y0; if (c->pt_x1 > pt_x1) pt_x1 = c->pt_x1; if (c->pt_y1 > pt_y1) pt_y1 = c->pt_y1; }
            }
            const int cnseg = (int)(c->seg.n / sizeof(hw_seg));
            const hw_seg *cs = (const hw_seg *)c->seg.p;
            cc.piece_of[k] = s->hw.piece.n / sizeof(hw_piece);
            if (!vec_reserve(&s->hw.piece, s->hw.piece.n + (size_t)cnseg * sizeof(hw_piece))) return 0;
            for (int j = 0; j < cnseg; j++) {
                hw_seg_t sg = cs[j];
                if (sg.kind != HK_ZRESET) sg.first += base;
                hw_seg *last = s->hw.seg.n ? (hw_seg *)((char *)s->hw.seg.p + s->hw.seg.n) - 1 : NULL;
                if (j == 0 && sg.kind == HK_GROUND && !cut && !c->head_cut && last && last->kind == HK_GROUND && last->first + last->count == sg.first) {       /* one run of ground across two chunks */
                    last->count += sg.count;
                    hw_box_join(last->box, sg.box[0], sg.box[1], sg.box[2], sg.box[3]);
                } else if (!hw_layers_on()) { if (!hw_seg_push(&s->hw.seg, sg.first, sg.count, sg.kind)) return 0; continue; }
                else {
                    if (!vec_reserve(&s->hw.seg, s->hw.seg.n + sizeof(hw_seg))) return 0;
                    last = (hw_seg *)((char *)s->hw.seg.p + s->hw.seg.n) - 1;
                    *last = sg;
                }
                if (hw_layers_on()) ((hw_piece *)s->hw.piece.p)[cc.piece_of[k] + (size_t)j] = (hw_piece){ (uint32_t)(s->hw.seg.n / sizeof(hw_seg) - 1), sg.first - last->first };
            }
            if (c->poly.n) cut = c->cut; else cut |= c->cut;
            cc.base[0][k] = base * sizeof(hw_vtx); base += c->poly.n / sizeof(hw_vtx);
        }
        if (!in->raw_prims && bx.far_at == in->nrec && !hw_seg_push(&s->hw.seg, 0, 0, HK_FAR)) return 0;
        nmade = (int)(s->hw.seg.n / sizeof(hw_seg));
        nlayer = hw_join_layers(s, &cc, rw, rh);
        /* then the lines, their slopes and the lights; the lights are last, since as instances they have their own size */
        size_t start[5]; start[1] = base * sizeof(hw_vtx);
        for (int list = 1; list <= 3; list++) {
            size_t at = start[list];
            for (int k = 0; k < nch; k++) { const hw_chunk *c = &s->hw.ch[k]; cc.base[list][k] = at; at += list == 1 ? c->line.n : list == 2 ? c->info.n : c->point.n; }
            start[list + 1] = at;
        }
        if (start[2] > start[1] && !hw_seg_push(&s->hw.seg, base, (start[2] - start[1]) / sizeof(hw_vtx), HK_LINE)) return 0;
        info_first = start[2] / sizeof(hw_vtx); info_count = (start[3] - start[2]) / sizeof(hw_vtx);
        const size_t npoint = (start[4] - start[3]) / (g->hw.point_instances ? sizeof(hw_point) : sizeof(hw_vtx));
        if (npoint && !hw_seg_push(&s->hw.seg, start[3] / sizeof(hw_vtx), npoint, HK_POINT)) return 0;
        nvtx = start[3] / sizeof(hw_vtx) + npoint;
        nbytes = start[4];
        cc.ch = s->hw.ch; cc.nch = nch;
    }
    const hw_seg *S = (const hw_seg *)s->hw.seg.p;
    const int nseg = (int)(s->hw.seg.n / sizeof(hw_seg));
    const Uint64 t_built = SDL_GetTicksNS();
    const int late_wait = hw_late_wait(s);
    if (!late_wait) lazy_fence_wait(g);      /* overlap hw_build_job CPU work with the previous frame's GPU work on this set */
    else { SDL_GPUTransferBuffer *b = s->hw.up; const Uint32 c = s->hw.upcap; s->hw.up = s->hw.up_other; s->hw.upcap = s->hw.upcap_other; s->hw.up_other = b; s->hw.upcap_other = c; }
#ifdef F117_GPU_TIMESTAMPS
    if (s->profile && s->profile_pending) {
        SDL_WaitForGPUIdle(g->dev);
        f117_timestamp_destroy(s->profile); s->profile = NULL;
        fprintf(stderr, "[gpu-timestamp] incomplete previous frame; profiling disabled for this set\n");
    }
    s->profile_frame = g_timing_frame;
    s->profile_pending = s->profile != NULL;
#endif
    const Uint64 t_fence_done = SDL_GetTicksNS();
    if (!hw_ensure_tex(g, s, rw, rh)) return 0;
    const Uint32 vbytes = (Uint32)(nbytes ? nbytes : sizeof(hw_vtx));
    const Uint32 pbytes = (Uint32)(px * 4), game_bytes = (Uint32)(((size_t)w * h + 7) & ~(size_t)3);
    const SDL_GPUBufferUsageFlags RO = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ, RW = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE;
    if (s->hw.vcap < vbytes) {
        if (s->hw.vb) SDL_ReleaseGPUBuffer(g->dev, s->hw.vb);
        Uint32 cap = s->hw.vcap ? s->hw.vcap : (1u << 20); while (cap < vbytes) cap *= 2;
        SDL_GPUBufferCreateInfo bi = { SDL_GPU_BUFFERUSAGE_VERTEX, cap, 0 };
        s->hw.vb = SDL_CreateGPUBuffer(g->dev, &bi); s->hw.vcap = s->hw.vb ? cap : 0;
        if (!s->hw.vb) return 0;
    }
    static int no_fused_hw = -1;
    if (no_fused_hw < 0) { const char *e = getenv("F117_NO_FUSED_REPLACE"); no_fused_hw = e && atoi(e) != 0; }
    const int need_export = !own_size && !in->late_palette && (no_fused_hw || !hw_fuse_resolve() || !g->hw.preplace_tex || !g->targets[0]);
    if (need_export) {
        gbuf *expbufs[] = { &s->colour, &s->invz, &s->strokez };
        for (int k = 0; k < 3; k++) if (!gbuf_ensure(g->dev, expbufs[k], RW, pbytes)) return 0;
    }
    if (!gbuf_ensure(g->dev, &s->tf, RO, 1024) || !gbuf_ensure(g->dev, &s->src, RO, game_bytes) || !gbuf_ensure(g->dev, &s->tag, RO, game_bytes) || !gbuf_ensure(g->dev, &s->dac, RO, 768)) return 0;
    const int have_far = in->nfar_inst > 0 && in->nfar_vtx > 0 && g->hw.far_pipe != NULL;
    const Uint32 far_vbytes = have_far ? in->nfar_vtx * (Uint32)sizeof(gpu_far_vtx) : 0;
    const Uint32 far_ibytes = have_far ? in->nfar_inst * (Uint32)sizeof(gpu_far_inst) : 0;
    if (have_far) {
        if (far_vbytes > s->hw.far_vtx_cap) {
            if (s->hw.far_vtx_vb) SDL_ReleaseGPUBuffer(g->dev, s->hw.far_vtx_vb);
            Uint32 cap = s->hw.far_vtx_cap ? s->hw.far_vtx_cap : (1u << 16);
            while (cap < far_vbytes) cap *= 2u;
            SDL_GPUBufferCreateInfo bi = { SDL_GPU_BUFFERUSAGE_VERTEX, cap, 0 };
            s->hw.far_vtx_vb = SDL_CreateGPUBuffer(g->dev, &bi);
            s->hw.far_vtx_cap = s->hw.far_vtx_vb ? cap : 0;
        }
        if (far_ibytes > s->hw.far_inst_cap) {
            if (s->hw.far_inst_vb) SDL_ReleaseGPUBuffer(g->dev, s->hw.far_inst_vb);
            Uint32 cap = s->hw.far_inst_cap ? s->hw.far_inst_cap : (1u << 18);
            while (cap < far_ibytes) cap *= 2u;
            SDL_GPUBufferCreateInfo bi = { SDL_GPU_BUFFERUSAGE_VERTEX, cap, 0 };
            s->hw.far_inst_vb = SDL_CreateGPUBuffer(g->dev, &bi);
            s->hw.far_inst_cap = s->hw.far_inst_vb ? cap : 0;
        }
        if (!s->hw.far_vtx_vb || !s->hw.far_inst_vb) return 0;
    }
    /* the palette at a 512-byte boundary: SDL's D3D12 upload makes a new buffer for every texture upload from an offset that is not one (D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT), and that creation stalled the worker 25-45 ms now and then (R101, 10 Dec) */
    const Uint32 pal_off = (vbytes + 511u) & ~511u;
    const Uint32 far_voff = pal_off + 2048u;
    const Uint32 far_ioff = (far_voff + far_vbytes + 15u) & ~15u;
    const Uint32 total = have_far ? far_ioff + far_ibytes : pal_off + 1024 + 1024;
    if (s->hw.upcap < total) {
        if (s->hw.up) SDL_ReleaseGPUTransferBuffer(g->dev, s->hw.up);
        SDL_GPUTransferBufferCreateInfo ti = { SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, total + total / 2, 0 };
        s->hw.up = SDL_CreateGPUTransferBuffer(g->dev, &ti); s->hw.upcap = s->hw.up ? ti.size : 0;
        if (!s->hw.up) return 0;
    }
    int copying = 0;            /* the helpers are filling the upload buffer: HW_COPIED waits for them and unmaps it */
#define HW_COPIED() do { if (copying) { pool_finish(); copying = 0; } SDL_UnmapGPUTransferBuffer(g->dev, s->hw.up); } while (0)
    Uint64 t_mapped = 0, t_copied = 0, t_acq = 0;
    const Uint64 t_ensured = SDL_GetTicksNS();
    {
        Uint8 *m = (Uint8 *)SDL_MapGPUTransferBuffer(g->dev, s->hw.up, true);
        if (!m) return 0;
        t_mapped = SDL_GetTicksNS();
        cc.m = m;
        if (nvtx) { pool_start(hw_copy_job, &cc, 4 * nch); copying = 1; } else memset(m, 0, sizeof(hw_vtx));     /* beside the draw calls below (R181) */
        t_copied = SDL_GetTicksNS();
        memcpy(m + pal_off, in->palette, 1024);
        uint32_t *fl = (uint32_t *)(m + pal_off + 1024);
        for (int k = 0; k < 256; k++) fl[k] = in->tagflags[k];
        if (have_far) {
            memcpy(m + far_voff, in->far_vtx, far_vbytes);
            memcpy(m + far_ioff, in->far_inst, far_ibytes);
        }
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(g->dev);
    if (!cb) { HW_COPIED(); return 0; }
    t_acq = SDL_GetTicksNS();
    {   /* OwnSurface in hw.hlsl; one view a picture */
        double sy = in->raw_sy; int up = in->raw_up;
        if (!in->raw_prims) for (uint32_t i = 0; i < in->nrec; i++) { const gpu_trace_rec *r = trace_record_at(in, i); if (r->kind == REMASTER_T_LINE) { sy = r->sy; up = r->up; break; } }
        const remaster_own_rule rule = remaster_own(remaster_own_class(64.0), sy * ky);
        const float own[4] = { rule.room / DS, rule.near_iz * DS, (float)remaster_up_x(up), (float)remaster_up_y(up) };
        SDL_PushGPUFragmentUniformData(cb, 0, own, sizeof own);
    }
    profile_mark(g, cb, "hw_upload_begin");
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    { SDL_GPUTransferBufferLocation f = { s->hw.up, 0 }; SDL_GPUBufferRegion t = { s->hw.vb, 0, vbytes }; SDL_UploadToGPUBuffer(cp, &f, &t, false); }
    { SDL_GPUTextureTransferInfo f = { s->hw.up, pal_off, 256, 1 }; SDL_GPUTextureRegion t; memset(&t, 0, sizeof t); t.texture = s->hw.tpal; t.w = 256; t.h = 1; t.d = 1; SDL_UploadToGPUTexture(cp, &f, &t, false); }
    { SDL_GPUTransferBufferLocation f = { s->hw.up, pal_off + 1024 }; SDL_GPUBufferRegion t = { s->tf.buf, 0, 1024 }; SDL_UploadToGPUBuffer(cp, &f, &t, false); }
    if (have_far && s->hw.far_vtx_vb && s->hw.far_inst_vb) {
        SDL_GPUTransferBufferLocation sv = { s->hw.up, far_voff }; SDL_GPUBufferRegion dv = { s->hw.far_vtx_vb, 0, far_vbytes };
        SDL_UploadToGPUBuffer(cp, &sv, &dv, false);
        SDL_GPUTransferBufferLocation si = { s->hw.up, far_ioff }; SDL_GPUBufferRegion di = { s->hw.far_inst_vb, 0, far_ibytes };
        SDL_UploadToGPUBuffer(cp, &si, &di, false);
    }
    SDL_EndGPUCopyPass(cp);
    profile_mark(g, cb, "hw_upload_end");

    const Uint64 t_cpass = SDL_GetTicksNS(); Uint64 slow_begin = 0; int slow_k = -1;
    int first = 1, clear_depth = 1, targets = 0;
    SDL_GPURenderPass *rp = NULL;           /* one render pass until a depth reset (pipelines and stencil references change inside it) */
    for (int k = 0; k < nseg; k++) {
        if (S[k].kind == HK_ZRESET) { if (rp) { SDL_EndGPURenderPass(rp); rp = NULL; } clear_depth = 1; continue; }
        if (S[k].kind == HK_POINT) {       /* the line information the lights read: its own pass, with the scene's depth */
            if (rp) { SDL_EndGPURenderPass(rp); rp = NULL; }
            if (info_count || s->hw.edge_dirty) {
                const int sc_x0 = (int)floor(pt_x0 * kx), sc_x1 = (int)ceil(pt_x1 * kx), sc_y0 = (int)floor(pt_y0 * ky), sc_y1 = (int)ceil(pt_y1 * ky);
                const SDL_Rect pt_sc = { sc_x0, sc_y0, (sc_x1 < rw ? sc_x1 : rw) - sc_x0, (sc_y1 < rh ? sc_y1 : rh) - sc_y0 };
                const int use_sc = hw_edge_scissor() && info_count && has_pt && pt_sc.w > 0 && pt_sc.h > 0;
                for (int e = 0; e < 2; e++) {      /* first the last line at each pixel, with the scene's depth as it is, then the nearest one */
                    SDL_GPUColorTargetInfo ei; memset(&ei, 0, sizeof ei); ei.texture = s->hw.edge[e]; ei.load_op = SDL_GPU_LOADOP_CLEAR; ei.store_op = SDL_GPU_STOREOP_STORE;
                    SDL_GPUDepthStencilTargetInfo di; memset(&di, 0, sizeof di); di.texture = s->hw.dpt; di.load_op = di.stencil_load_op = clear_depth ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
                    di.store_op = di.stencil_store_op = SDL_GPU_STOREOP_STORE;
                    clear_depth = 0;
                    SDL_GPURenderPass *ep = SDL_BeginGPURenderPass(cb, &ei, 1, &di);
                    if (!ep) { fprintf(stderr, "[hw-raster] line information pass refused: %s\n", SDL_GetError()); HW_COPIED(); SDL_CancelGPUCommandBuffer(cb); return 0; }
                    if (use_sc) SDL_SetGPUScissor(ep, &pt_sc);
                    SDL_GPUBufferBinding eb = { s->hw.vb, 0 }; SDL_BindGPUVertexBuffers(ep, 0, &eb, 1);
                    const SDL_GPUTextureSamplerBinding surf = { s->hw.surf, g->hw.smp };      /* what hides the lines (line_hidden in hw.hlsl) */
                    for (int pass = 0; pass < 2 && info_count; pass++) {
                        static const int pipe[2][2] = { { HK_EDGE_LAST, HK_EDGE_LAST_GROUND }, { HK_EDGE_UNDER, HK_EDGE_NEAR } }, ref[2][2] = { { 1, 2 }, { 2, 1 } };
                        SDL_BindGPUGraphicsPipeline(ep, g->hw.pipe[pipe[e][pass]]);
                        SDL_SetGPUStencilReference(ep, (Uint8)ref[e][pass]);
                        SDL_BindGPUFragmentSamplers(ep, 0, &surf, 1);
                        SDL_DrawGPUPrimitives(ep, (Uint32)info_count, 1, (Uint32)info_first, 0);
                    }
                    SDL_EndGPURenderPass(ep);
                }
                s->hw.edge_dirty = info_count > 0;
            }
        }
        const int ntarget = !hw_reads_surface(S[k].kind) && hw_stroke_depth() ? 5 : 4;      /* the lines and lights read the owner texture, so they do not draw to it */
        if (rp && ntarget != targets) { SDL_EndGPURenderPass(rp); rp = NULL; }
        targets = ntarget;
        if (!rp) {
        SDL_GPUColorTargetInfo cti[5]; memset(cti, 0, sizeof cti);
        cti[4].texture = s->hw.surf; cti[4].load_op = clear_depth ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD; cti[4].store_op = SDL_GPU_STOREOP_STORE;
        for (int j = 0; j < 4; j++) { cti[j].texture = s->hw.pt[j]; cti[j].load_op = first ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD; cti[j].store_op = SDL_GPU_STOREOP_STORE; }
        SDL_GPUDepthStencilTargetInfo dti; memset(&dti, 0, sizeof dti); dti.texture = s->hw.dpt; dti.load_op = clear_depth ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD; dti.store_op = SDL_GPU_STOREOP_STORE; dti.clear_depth = 0.0f;
        dti.stencil_load_op = clear_depth ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD; dti.stencil_store_op = SDL_GPU_STOREOP_STORE; dti.clear_stencil = 0;
        { const Uint64 q = SDL_GetTicksNS(); rp = SDL_BeginGPURenderPass(cb, cti, (Uint32)ntarget, &dti); if (SDL_GetTicksNS() - q > slow_begin) { slow_begin = SDL_GetTicksNS() - q; slow_k = k; } }
        if (!rp) { fprintf(stderr, "[hw-raster] render pass refused: %s\n", SDL_GetError()); HW_COPIED(); SDL_CancelGPUCommandBuffer(cb); return 0; }
        first = 0; clear_depth = 0;
        }
        if (S[k].kind == HK_FAR) {
            if (!have_far) continue;
            static int reported;
            if (!reported) {
                fprintf(stderr, "[hw-raster] first distant batch %u instances, %u template vertices\n", in->nfar_inst, in->nfar_vtx);
                reported = 1;
            }
            SDL_BindGPUGraphicsPipeline(rp, g->hw.far_pipe);
            SDL_SetGPUStencilReference(rp, 4); /* same object marker as HK_OBJ */
            SDL_PushGPUVertexUniformData(cb, 0, &in->far_proj, sizeof in->far_proj);
            SDL_GPUBufferBinding fbb[2] = { { s->hw.far_vtx_vb, 0 }, { s->hw.far_inst_vb, 0 } };
            SDL_BindGPUVertexBuffers(rp, 0, fbb, 2);
            for (uint32_t fi = 0; fi < in->nfar_inst; ) {
                const uint32_t fv = in->far_inst[fi].first_vtx, nv = in->far_inst[fi].nvtx;
                uint32_t cnt = 1;
                while (fi + cnt < in->nfar_inst && in->far_inst[fi + cnt].first_vtx == fv && in->far_inst[fi + cnt].nvtx == nv) cnt++;
                if (nv) SDL_DrawGPUPrimitives(rp, nv, cnt, fv, fi);
                fi += cnt;
            }
            continue;
        }
        const int kind = S[k].kind;
        if (kind == HK_POINT) {
            SDL_GPUBufferBinding pb = { s->hw.vb, g->hw.point_instances ? (Uint32)(S[k].first * sizeof(hw_vtx)) : 0 };
            SDL_BindGPUVertexBuffers(rp, 0, &pb, 1);
            SDL_GPUTextureSamplerBinding tb[3] = { { s->hw.edge[0], g->hw.smp }, { s->hw.edge[1], g->hw.smp }, { s->hw.surf, g->hw.smp } };
            SDL_BindGPUGraphicsPipeline(rp, g->hw.pipe[HK_POINT]);
            SDL_BindGPUFragmentSamplers(rp, 0, tb, 3);
            if (g->hw.point_instances) SDL_DrawGPUPrimitives(rp, 6, (Uint32)S[k].count, 0, 0);
            else SDL_DrawGPUPrimitives(rp, (Uint32)S[k].count, 1, (Uint32)S[k].first, 0);
            continue;
        }
        SDL_GPUBufferBinding ub = { s->hw.vb, 0 };
        if ((kind == HK_POLY || kind == HK_OBJ) && hw_ground_under() && g->hw.pipe[HK_UNDER]) {
            SDL_BindGPUGraphicsPipeline(rp, g->hw.pipe[HK_UNDER]);
            SDL_SetGPUStencilReference(rp, 2);
            SDL_BindGPUVertexBuffers(rp, 0, &ub, 1);
            SDL_DrawGPUPrimitives(rp, (Uint32)S[k].count, 1, (Uint32)S[k].first, 0);
        }
        SDL_BindGPUGraphicsPipeline(rp, g->hw.pipe[kind]);
        SDL_SetGPUStencilReference(rp, kind == HK_GROUND ? 2 : kind == HK_POLY ? 0 : kind == HK_OBJ ? 4 : 1);
        const SDL_GPUTextureSamplerBinding surf = { s->hw.surf, g->hw.smp };
        if (targets == 4 && hw_stroke_depth()) SDL_BindGPUFragmentSamplers(rp, 0, &surf, 1);      /* line_ps */
        SDL_GPUBufferBinding bb = { s->hw.vb, 0 }; SDL_BindGPUVertexBuffers(rp, 0, &bb, 1);
        SDL_DrawGPUPrimitives(rp, (Uint32)S[k].count, 1, (Uint32)S[k].first, 0);
        if (kind == HK_GROUND && g->hw.pipe[HK_GROUND_OBJ]) {
            SDL_BindGPUGraphicsPipeline(rp, g->hw.pipe[HK_GROUND_OBJ]);
            SDL_SetGPUStencilReference(rp, 2);
            SDL_DrawGPUPrimitives(rp, (Uint32)S[k].count, 1, (Uint32)S[k].first, 0);
        }
        if (kind == HK_LINE && hw_ground_under() && g->hw.pipe[HK_LINE_GROUND]) {
            /* a ground object never hides another object's lines (the exact compositor's decal_hidden, !on_ground): over ground the depth is not tested */
            SDL_BindGPUGraphicsPipeline(rp, g->hw.pipe[HK_LINE_GROUND]);
            SDL_SetGPUStencilReference(rp, 2);
            if (hw_stroke_depth()) SDL_BindGPUFragmentSamplers(rp, 0, &surf, 1);
            SDL_DrawGPUPrimitives(rp, (Uint32)S[k].count, 1, (Uint32)S[k].first, 0);
        }
        if (kind == HK_GROUND) {
            SDL_BindGPUGraphicsPipeline(rp, g->hw.pipe[HK_GROUND_TIE]);
            SDL_SetGPUStencilReference(rp, 2);
            SDL_DrawGPUPrimitives(rp, (Uint32)S[k].count, 1, (Uint32)S[k].first, 0);
        }
    }
    if (rp) SDL_EndGPURenderPass(rp);
    profile_mark(g, cb, "hw_raster_end");
    const Uint64 t_ras = SDL_GetTicksNS(); Uint64 t_res = 0, t_exp = 0;
    s->hw_resolved = 0;
    if (need_export) {
        if (!hw_resolve(g, s, cb)) { HW_COPIED(); SDL_CancelGPUCommandBuffer(cb); return 0; }
        s->hw_resolved = 1;
    }
    t_res = SDL_GetTicksNS();
    s->hw_used = 1;
    s->hw_exported = 0;
    if (need_export) {
        /* export into the pixel buffers the replace step reads */
        SDL_GPUStorageBufferReadWriteBinding rw[3] = { { s->colour.buf, false }, { s->invz.buf, false }, { s->strokez.buf, false } };
        SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cb, NULL, 0, rw, 3);
        if (!c) { fprintf(stderr, "[hw-raster] export pass refused: %s\n", SDL_GetError()); HW_COPIED(); SDL_CancelGPUCommandBuffer(cb); return 0; }
        SDL_BindGPUComputePipeline(c, g->hw.pexport);
        SDL_GPUTexture *rt[2] = { s->hw.tout, s->hw.pt[3] };
        SDL_BindGPUComputeStorageTextures(c, 0, rt, 2);
        const Uint32 u[4] = { (Uint32)tw, (Uint32)h, 0, 0 };
        SDL_PushGPUComputeUniformData(cb, 0, u, sizeof u);
        SDL_DispatchGPUCompute(c, ((Uint32)tw + 15) / 16, ((Uint32)h + 15) / 16, 1);
        SDL_EndGPUComputePass(c);
        s->hw_exported = 1;
    }
    t_exp = SDL_GetTicksNS();
    if (!in->late_palette) profile_mark(g, cb, "hw_export_end");
    profile_resolve(g, cb);
    HW_COPIED();
#undef HW_COPIED
    const Uint64 t_prepass = SDL_GetTicksNS();
    if (late_wait) lazy_fence_wait(g);
    SDL_SubmitGPUCommandBuffer(cb);
    s->params = *in; s->params.recs = NULL; s->params.line_recs = NULL; s->params.spans = NULL; s->params.nspans = 0; s->params.palette = NULL; s->params.src = NULL; s->params.tag = NULL; s->params.dac = NULL; s->params.tagflags = NULL;
    s->pbytes = pbytes; s->game_bytes = game_bytes; s->npix_game = (size_t)w * h;
    s->setup_ms = (double)(t_built - t_start) / 1e6;
    for (int k = 0; k < 9; k++) g_last_phase[k] = 0;
    g_last_phase[0] = (double)(t_built - t_start) / 1e6; g_last_phase[4] = (double)(t_prepass - t_built) / 1e6; g_last_phase[5] = (double)(nvtx / 3);
    {   /* F117_HW_TIMING (diagnostic): the CPU side of a hardware picture, mean of each 120 */
        static int on = -1; static double sb, sg; static unsigned n; static double nvs;
        if (on < 0) on = getenv("F117_HW_TIMING") ? (atoi(getenv("F117_HW_TIMING")) == 2 ? 2 : 1) : 0;
        if (on && t_prepass - t_fence_done > 8000000)   /* R101: which call a slow upload spends its time in */
            fprintf(stderr, "[hw-slow] ensure %.2f map %.2f copy %.2f acquire %.2f record %.2f (copy pass %.2f raster %.2f, slowest render pass begin %.2f at segment %d of %d; resolve %.2f export %.2f profile %.2f)\n",
                    (double)(t_ensured - t_fence_done) / 1e6, (double)(t_mapped - t_ensured) / 1e6, (double)(t_copied - t_mapped) / 1e6, (double)(t_acq - t_copied) / 1e6, (double)(t_prepass - t_acq) / 1e6,
                    (double)(t_cpass - t_acq) / 1e6, (double)(t_ras - t_cpass) / 1e6, (double)slow_begin / 1e6, slow_k, nseg, (double)(t_res - t_ras) / 1e6, (double)(t_exp - t_res) / 1e6, (double)(t_prepass - t_exp) / 1e6);
        if (on == 2)   /* =2: every picture (R101: which part of the setup grows) */
            fprintf(stderr, "[hw-pic] build %.2f upload %.2f raster %.2f nvtx %zu nrec %u batches %d in %d layers, joined %d\n", (double)(t_built - t_start) / 1e6, (double)(t_prepass - t_built) / 1e6, (double)(t_ras - t_cpass) / 1e6, nvtx, in->nrec, nmade, nlayer, nseg);
        if (on) {
            sb += (double)(t_built - t_start) / 1e6; sg += (double)(t_prepass - t_built) / 1e6; nvs += (double)(nvtx / 3);
            if (++n % 120 == 0) fprintf(stderr, "[hw-timing] mean of %u: vertices built in %.2f ms (%.0f triangles), uploaded and submitted in %.2f ms\n", n, sb / n, nvs / n, sg / n);
        }
    }
    s->t_begin = SDL_GetTicksNS();
    s->begun = 1;
    return 1;
}

int gpu_compose_begin(gpu_compose *g, const gpu_compose_in *in)
{
    if (!g || !in) return 0;
    GS(g)->begun = 0; GS(g)->hw_used = 0; GS(g)->hw_resolved = 0; GS(g)->hw_exported = 0;
    const Uint64 t_start = SDL_GetTicksNS();
    if (hw_on() && hw_begin(g, in, t_start)) return 1;
    if (!has_exact(g)) return 0;        /* the processor draws this picture */
    if (in->raw_prims || (in->rw > 0 && in->rw != in->tw) || (in->rh > 0 && in->rh != in->h)) return 0;
    lazy_fence_wait(g);      /* the previous compose on this set may still be running on the GPU (F117_GPU_LAZY_FENCE) */
#ifdef F117_GPU_TIMESTAMPS
    gset *profile_set = GS(g);
    if (profile_set->profile && profile_set->profile_pending) {
        SDL_WaitForGPUIdle(g->dev);
        f117_timestamp_destroy(profile_set->profile); profile_set->profile = NULL;
        fprintf(stderr, "[gpu-timestamp] incomplete previous frame; profiling disabled for this set\n");
    }
    profile_set->profile_frame = g_timing_frame;
    profile_set->profile_pending = profile_set->profile != NULL;
#endif
    faces_wait(SC(g));       /* a previous call on this set that returned early may have left the face list running */
    if (in->late_palette) return 0;
    const int w = in->w, h = in->h, tw = in->tw;
    const size_t px = (size_t)tw * h;
    if (px * 4 > 0x7FFFFFFFu) { say(g, "the picture is too large"); return 0; }

    {   g_square_pen = square_pen_enabled();
        g_q_check = g_plane_check = getenv("F117_BIN_CHECK") != NULL;
        g_cyc_on = getenv("F117_CLASSIFY_COUNTERS") != NULL;      /* the per-record counters (F117_REMASTER_TIMING alone prints the phases without them) */
        exact_on(); decal_faces_enabled();
    }
    /* classify the records: the clear and the bands first, then polygons, then the lines; anything else is not handled */
    int phase = 0;
    SC(g)->polys.n = 0; SC(g)->strokes.n = 0;
    uint32_t nband = 0, nstrokes = 0;
    uint32_t *bw = (uint32_t *)vec_reserve(&SC(g)->band_words, (size_t)4096 * 64 * 4);
    uint32_t *sw = (uint32_t *)vec_reserve(&SC(g)->stroke_words, (size_t)(in->nrec ? in->nrec : 1) * STROKE_WORDS * 4);
    if (!bw || !sw) return 0;
    const size_t band_cap = SC(g)->band_words.cap / (64 * 4);
    const unsigned long long c_loop = CYC();
    /* the order rules first (serial, cheap), then the bands (serial: a handful a picture), then the polygons and lines (several threads) */
    for (uint32_t i = 0; i < in->nrec; i++) {
        const gpu_trace_rec *r = trace_record_at(in, i);
        switch (r->kind) {
        case REMASTER_T_CLEAR: case REMASTER_T_ZRESET: case REMASTER_T_WINDOW: break;
        case REMASTER_T_SHADED: if (phase != 0) { say(g, "a band after a polygon"); return 0; } break;
        case REMASTER_T_POLYGON: case REMASTER_T_LOGIC: if (phase > 1) { say(g, "a polygon after a line"); return 0; } phase = 1; break;
        case REMASTER_T_LINE: if (!r->line_decal || !r->line_order) { say(g, "lines without the decal rules"); return 0; } phase = 2; break;
        default: say(g, "an unknown record"); return 0;
        }
    }
    for (uint32_t i = 0; i < in->nrec; i++) {
        const gpu_trace_rec *r = trace_record_at(in, i);
        if (r->kind != REMASTER_T_SHADED) continue;
        if (r->n < 3 || r->n > 14) continue;
        sv s[MAX_POLY]; double rgb[MAX_POLY][3]; int ok = 1;
        for (int k = 0; k < r->n; k++) {
            if (r->v[k].z < r->near_z) { ok = 0; break; }
            s[k].x = r->cx + r->sx * (double)r->v[k].x / r->v[k].z;
            s[k].y = r->cy + r->sy * (double)r->v[k].y / r->v[k].z;
            s[k].iz = (r->inv_depth_scale > 0.0 ? r->inv_depth_scale : 1.0) / (double)r->v[k].z;
            rgb[k][0] = r->colors[k] >> 16 & 255; rgb[k][1] = r->colors[k] >> 8 & 255; rgb[k][2] = r->colors[k] & 255;
        }
        if (!ok) continue;
        if (exact_on()) for (int k = 0; k < r->n; k++) if (fabs(s[k].x) > EX_GUARD || fabs(s[k].y) > EX_GUARD) { say(g, "a band vertex outside the exact guard band"); return 0; }
        for (int k = 1; k + 1 < r->n; k++) {
            const sv tr[3] = { s[0], s[k], s[k + 1] };
            const double col[3][3] = { { rgb[0][0], rgb[0][1], rgb[0][2] }, { rgb[k][0], rgb[k][1], rgb[k][2] }, { rgb[k + 1][0], rgb[k + 1][1], rgb[k + 1][2] } };
            if (nband >= band_cap) { say(g, "too many band triangles"); return 0; }
            const unsigned long long cb = CYC();
            if (band_triangle(bw + (size_t)nband * 64, r, tr, col, tw, h)) nband++;
            CADD(g_cyc, 0, CYC() - cb); CADD(g_cnt, 0, 1);
        }
    }
    const Uint64 t_bands_built = SDL_GetTicksNS();
    SC(g)->faces_early = 0;       /* set by classify_records when it started the face list itself */
    const Uint64 t_pre_classify = SDL_GetTicksNS();
    if (!classify_records(g, in, tw, h, sw, &nstrokes)) return 0;
    {   static int on = -1; static unsigned n; static double a, b, c2;
        if (on < 0) on = getenv("F117_CLASSIFY_SPLIT") != NULL;
        if (on) {
            const Uint64 now = SDL_GetTicksNS();
            a += (t_bands_built - t_start) / 1e6; b += (t_pre_classify - t_bands_built) / 1e6; c2 += (now - t_pre_classify) / 1e6;
            if (++n % 60 == 0) fprintf(stderr, "[classify-split] phase: before bands %.2f ms, after bands %.2f, classify_records %.2f\n", a / n, b / n, c2 / n);
        }
    }
    CADD(g_cyc, 5, CYC() - c_loop); CADD(g_cnt, 5, 1);
    const Uint64 t_classified = SDL_GetTicksNS();
    const int faces_async = SC(g)->faces_early || (decal_faces_enabled() && setup_threads() > 1 && faces_start(g));
    const int tilesx = (tw + TILE - 1) / TILE, tilesy = (h + TILE - 1) / TILE;
    size_t npents = 0, nsents = 0;
    if (!bin_tiles(&SC(g)->polys, tilesx, tilesy, &SC(g)->poly_off, &SC(g)->poly_ents, &npents)) return 0;
    if (!bin_tiles(&SC(g)->strokes, tilesx, tilesy, &SC(g)->stroke_off, &SC(g)->stroke_ents, &nsents)) return 0;
    const Uint64 t_binned = SDL_GetTicksNS();
    uint32_t *pw = (uint32_t *)vec_reserve(&SC(g)->poly_words, (SC(g)->polys.n ? SC(g)->polys.n : 1) * 160);
    uint32_t *stw = (uint32_t *)vec_reserve(&SC(g)->stroke_tri_words, (SC(g)->strokes.n ? SC(g)->strokes.n : 1) * 160);
    if (!pw || !stw) return 0;
    if (!SC(g)->polys.n) memset(pw, 0, 160);        /* the one-triangle minimum upload of an empty list stays zero, as before */
    if (!SC(g)->strokes.n) memset(stw, 0, 160);
    const int use_faces = decal_faces_enabled();
    {   const Uint64 pk0 = SDL_GetTicksNS();
        pack_ctx pc = { SC(g), pw, stw, use_faces, faces_async }; pool_run(pack_job, &pc, SETUP_CHUNKS + 1); faces_wait(SC(g));
        static int on = -1; static unsigned n; static double sw_;
        if (on < 0) on = getenv("F117_CLASSIFY_SPLIT") != NULL;
        if (on) { sw_ += (SDL_GetTicksNS() - pk0) / 1e6; if (++n % 60 == 0) fprintf(stderr, "[classify-split] pack pool wall %.2f ms (the face list runs beside the binning, on its own thread)\n", sw_ / n); }
    }
    uint32_t flags[256];
    for (int k = 0; k < 256; k++) flags[k] = in->tagflags[k];

    const Uint32 stroke_words = (nstrokes ? nstrokes : 1) * STROKE_WORDS;
    Uint32 face_offset = 0, sw_bytes = stroke_words * 4;
    if (use_faces) {
        if (SC(g)->faces.failed) return 0;
        const size_t face_words = DF_START + SC(g)->faces.count * DF_STRIDE;
        if (face_words > UINT32_MAX / 4 - stroke_words) return 0;
        sw_bytes += (Uint32)(face_words * 4);
        sw = (uint32_t *)vec_reserve(&SC(g)->stroke_words, sw_bytes);
        if (!sw) return 0;
        face_offset = stroke_words;
        memcpy(sw + face_offset, SC(g)->faces.words, face_words * 4);
    }

    const Uint64 t_packed = SDL_GetTicksNS();
    /* GPU resources */
    const Uint32 pbytes = (Uint32)(px * 4);
    const SDL_GPUBufferUsageFlags RO = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ, RW = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE;
    const size_t npix_game = (size_t)w * h;
    const Uint32 game_bytes = (Uint32)((npix_game + 7) & ~(size_t)3);
    const Uint32 nstroke_b = (Uint32)((nstrokes ? nstrokes : 1) * 4);
    seg segs[] = {
        { &GS(g)->bt, bw, (Uint32)((nband ? nband : 1) * 256), RO },
        { &GS(g)->pt, pw, (Uint32)((SC(g)->polys.n ? SC(g)->polys.n : 1) * 160), RO },
        { &GS(g)->pe, SC(g)->poly_ents.p, (Uint32)((npents ? npents : 1) * 36), RO },
        { &GS(g)->po, SC(g)->poly_off.p, (Uint32)(((size_t)tilesx * tilesy + 1) * 4), RO },
        { &GS(g)->pal, in->palette, 1024, RO },
        { &GS(g)->st, stw, (Uint32)((SC(g)->strokes.n ? SC(g)->strokes.n : 1) * 160), RO },
        { &GS(g)->se, SC(g)->stroke_ents.p, (Uint32)((nsents ? nsents : 1) * 36), RO },
        { &GS(g)->so, SC(g)->stroke_off.p, (Uint32)(((size_t)tilesx * tilesy + 1) * 4), RO },
        { &GS(g)->sw, sw, sw_bytes, RO },
        { &GS(g)->tf, flags, 1024, RO },
    };
    const int nseg = (int)(sizeof segs / sizeof *segs);
    Uint32 total = 0;
    for (int k = 0; k < nseg; k++) { if (!gbuf_ensure(g->dev, segs[k].b, segs[k].usage, segs[k].bytes)) return 0; total += (segs[k].bytes + 15u) & ~15u; }
    if (!gbuf_ensure(g->dev, &GS(g)->hid, RW, nstroke_b)) return 0;
    gbuf *pixbufs[] = { &GS(g)->colour, &GS(g)->index_, &GS(g)->invz, &GS(g)->owner, &GS(g)->strokez, &GS(g)->outpix };
    for (int k = 0; k < 6; k++) if (!gbuf_ensure(g->dev, pixbufs[k], RW, pbytes)) return 0;
    if (GS(g)->up_cap < total) {
        if (GS(g)->up) SDL_ReleaseGPUTransferBuffer(g->dev, GS(g)->up);
        SDL_GPUTransferBufferCreateInfo ti = { SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, total + total / 2, 0 };
        GS(g)->up = SDL_CreateGPUTransferBuffer(g->dev, &ti); GS(g)->up_cap = GS(g)->up ? ti.size : 0;
        if (!GS(g)->up) return 0;
    }
    if (GS(g)->down_cap < pbytes) {
        if (GS(g)->down) SDL_ReleaseGPUTransferBuffer(g->dev, GS(g)->down);
        SDL_GPUTransferBufferCreateInfo ti = { SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, pbytes, 0 };
        GS(g)->down = SDL_CreateGPUTransferBuffer(g->dev, &ti); GS(g)->down_cap = GS(g)->down ? pbytes : 0;
        if (!GS(g)->down) return 0;
    }
    if (!gbuf_ensure(g->dev, &GS(g)->src, RO, game_bytes) || !gbuf_ensure(g->dev, &GS(g)->tag, RO, game_bytes) || !gbuf_ensure(g->dev, &GS(g)->dac, RO, 768)) return 0;
    const Uint64 t_prepared = SDL_GetTicksNS();
    {
        Uint8 *m = (Uint8 *)SDL_MapGPUTransferBuffer(g->dev, GS(g)->up, true), *p = m;
        if (!m) return 0;
        /* Part B (16 November 2026): each segment's data is copied once, in 1 MB pieces on the setup pool, and only the bytes after the data are zeroed. The upload memory
         * is write-combined, so the earlier zero-then-copy wrote every byte twice from one thread. The bytes uploaded are the same. */
        static up_piece pieces_s[GSETS][512]; up_piece *pieces = pieces_s[g_set_tls]; int np = 0, spill = 0;
        for (int k = 0; k < nseg; k++) {
            const Uint32 bytes = segs[k].bytes;
            size_t n = 0;
            if (segs[k].data) {
                n = bytes;
                if (segs[k].b == &GS(g)->src || segs[k].b == &GS(g)->tag) n = npix_game;
                if (n > bytes) n = bytes;
            }
            if (n < bytes) memset(p + n, 0, bytes - n);
            for (size_t o = 0; o < n; o += UP_PIECE) {
                const size_t c = n - o < UP_PIECE ? n - o : UP_PIECE;
                if (np < 512) { pieces[np].dst = p + o; pieces[np].src = (const Uint8 *)segs[k].data + o; pieces[np].n = c; np++; }
                else { memcpy(p + o, (const Uint8 *)segs[k].data + o, c); spill = 1; }
            }
            p += (bytes + 15u) & ~15u;
        }
        (void)spill;
        { up_ctx uc = { pieces }; pool_run(up_job, &uc, np); }
        SDL_UnmapGPUTransferBuffer(g->dev, GS(g)->up);
    }
    const Uint64 t_setup = SDL_GetTicksNS();

    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(g->dev);
    if (!cb) return 0;
    const Uint64 t_acquired = SDL_GetTicksNS();
    profile_mark(g, cb, "upload_begin");
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    {
        Uint32 at = 0;
        for (int k = 0; k < nseg; k++) {
            SDL_GPUTransferBufferLocation from = { GS(g)->up, at };
            SDL_GPUBufferRegion to = { segs[k].b->buf, 0, segs[k].bytes };
            SDL_UploadToGPUBuffer(cp, &from, &to, false);
            at += (segs[k].bytes + 15u) & ~15u;
        }
    }
    SDL_EndGPUCopyPass(cp);
    profile_mark(g, cb, "upload_end");
    Uint64 pmark = SDL_GetTicksNS();
    if (pass_times_on()) { pmark = t_setup; pass_split(g, &cb, 0, &pmark); if (!cb) return 0; }

    SDL_GPUBuffer *b_colour = GS(g)->colour.buf, *b_index = GS(g)->index_.buf, *b_invz = GS(g)->invz.buf, *b_owner = GS(g)->owner.buf, *b_strokez = GS(g)->strokez.buf;
    {   /* bands: the clear, the sky and ground, depth and owner zero */
        SDL_GPUStorageBufferReadWriteBinding rw[4] = { { b_colour, false }, { b_index, false }, { b_invz, false }, { b_owner, false } };
        const Uint32 u[4] = { (Uint32)tw, (Uint32)h, nband, exact_on() ? 1u : 0u };
        SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cb, NULL, 0, rw, 4);
        SDL_BindGPUComputePipeline(c, g->p_bands);
        SDL_BindGPUComputeStorageBuffers(c, 0, &GS(g)->bt.buf, 1);
        SDL_PushGPUComputeUniformData(cb, 0, u, sizeof u);
        SDL_DispatchGPUCompute(c, ((Uint32)tw + 63) / 64, (Uint32)h, 1);
        SDL_EndGPUComputePass(c);
        profile_mark(g, cb, "bands_end");
        if (pass_times_on()) pass_split(g, &cb, 1, &pmark);
    }
    if (SC(g)->polys.n) {
        SDL_GPUStorageBufferReadWriteBinding rw[4] = { { b_colour, false }, { b_index, false }, { b_invz, false }, { b_owner, false } };
        SDL_GPUBuffer *ro[4] = { GS(g)->pt.buf, GS(g)->pe.buf, GS(g)->po.buf, GS(g)->pal.buf };
        const Uint32 u[4] = { (Uint32)tw, (Uint32)h, (Uint32)tilesx, exact_on() ? 1u : 0u };
        SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cb, NULL, 0, rw, 4);
        SDL_BindGPUComputePipeline(c, g->p_polys);
        SDL_BindGPUComputeStorageBuffers(c, 0, ro, 4);
        SDL_PushGPUComputeUniformData(cb, 0, u, sizeof u);
        SDL_DispatchGPUCompute(c, (Uint32)tilesx, (Uint32)tilesy, 1);
        SDL_EndGPUComputePass(c);
        profile_mark(g, cb, "polygons_end");
        if (pass_times_on()) pass_split(g, &cb, 2, &pmark);
    }
    for (int mode = nstrokes ? 0 : 1; mode < 2; mode++) {      /* strokes: the points behind their own surface, then the pixels (always: it writes the stroke depth the replace step reads) */
        SDL_GPUStorageBufferReadWriteBinding rw[6] = { { b_colour, false }, { b_index, false }, { b_invz, false }, { b_owner, false }, { GS(g)->hid.buf, false }, { b_strokez, false } };
        SDL_GPUBuffer *ro[4] = { GS(g)->st.buf, GS(g)->se.buf, GS(g)->so.buf, GS(g)->sw.buf };
        const Uint32 u[8] = { (Uint32)mode, (Uint32)tw, (Uint32)h, (Uint32)tilesx, nstrokes, exact_on() ? 1u : 0u, face_offset, decal_simple_on() | (hidden_lines_on() ? 0u : 2u) };
        SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cb, NULL, 0, rw, 6);
        SDL_BindGPUComputePipeline(c, g->p_strokes);
        SDL_BindGPUComputeStorageBuffers(c, 0, ro, 4);
        SDL_PushGPUComputeUniformData(cb, 0, u, sizeof u);
        if (mode == 0) SDL_DispatchGPUCompute(c, 256, (nstrokes / 4096 + 16) / 16, 1);
        else SDL_DispatchGPUCompute(c, (Uint32)tilesx, (Uint32)tilesy, 1);
        SDL_EndGPUComputePass(c);
        profile_mark(g, cb, mode == 0 ? "points_end" : "strokes_end");
        if (pass_times_on()) pass_split(g, &cb, 3 + mode, &pmark);
    }
    GS(g)->params = *in; GS(g)->params.recs = NULL; GS(g)->params.line_recs = NULL; GS(g)->params.spans = NULL; GS(g)->params.nspans = 0; GS(g)->params.palette = NULL; GS(g)->params.src = NULL; GS(g)->params.tag = NULL; GS(g)->params.dac = NULL; GS(g)->params.tagflags = NULL;
    GS(g)->pbytes = pbytes; GS(g)->game_bytes = game_bytes; GS(g)->npix_game = npix_game;
    profile_resolve(g, cb);
    const Uint64 t_prepass = SDL_GetTicksNS();
    SDL_SubmitGPUCommandBuffer(cb);               /* the raster passes run while the caller makes the game's picture */
    g_last_phase[7] = (double)(t_acquired - t_setup) / 1e6; g_last_phase[8] = (double)(SDL_GetTicksNS() - t_prepass) / 1e6;
    GS(g)->setup_ms = (double)(t_setup - t_start) / 1e6;
    g_last_phase[0] = (double)(t_classified - t_start) / 1e6; g_last_phase[1] = (double)(t_binned - t_classified) / 1e6; g_last_phase[2] = (double)(t_packed - t_binned) / 1e6;
    g_last_phase[3] = (double)(t_prepared - t_packed) / 1e6; g_last_phase[4] = (double)(t_setup - t_prepared) / 1e6;
    g_last_phase[5] = (double)(SC(g)->polys.n + SC(g)->strokes.n); g_last_phase[6] = (double)total / 1048576.0;
    if (getenv("F117_REMASTER_TIMING")) {   /* diagnostic: where the CPU setup goes, every 120th picture (stderr) */
        static double sum[5], mb, ents, trisn; static unsigned count;
        sum[0] += (double)(t_classified - t_start) / 1e6; sum[1] += (double)(t_binned - t_classified) / 1e6; sum[2] += (double)(t_packed - t_binned) / 1e6;
        sum[3] += (double)(t_prepared - t_packed) / 1e6; sum[4] += (double)(t_setup - t_prepared) / 1e6;
        mb += (double)total / 1048576.0; ents += (double)(npents + nsents); trisn += (double)(SC(g)->polys.n + SC(g)->strokes.n);
        if (++count % 120 == 0)
            fprintf(stderr, "[gpu-phases] mean of %u: classify %.2f, bin %.2f, pack %.2f, buffers %.2f, copy %.2f ms; %.0f triangles, %.0f entries, %.1f MB uploaded\n",
                    count, sum[0] / count, sum[1] / count, sum[2] / count, sum[3] / count, sum[4] / count, trisn / count, ents / count, mb / count);
        if (count % 120 == 0 && g_cyc[5]) {     /* the classify loop by record kind, as shares of its cycles scaled to its measured milliseconds */
            const double ms = sum[0] / count, tot = (double)g_cyc[5];
            fprintf(stderr, "[gpu-classify] mean of %u: bands %.2f ms (%.0f a picture), polygons %.2f (%.0f), strokes %.2f (%.0f); of these, depth planes %.2f (%.0f triangles), snapped vertices %.2f; %.0f cycles a triangle for planes, %.0f for vertices\n",
                    count, ms * (double)g_cyc[0] / tot, (double)g_cnt[0] / count, ms * (double)g_cyc[1] / tot, (double)g_cnt[1] / count, ms * (double)g_cyc[2] / tot, (double)g_cnt[2] / count,
                    ms * (double)g_cyc[3] / tot, (double)g_cnt[3] / count, ms * (double)g_cyc[4] / tot, g_cnt[3] ? (double)g_cyc[3] / (double)g_cnt[3] : 0.0, g_cnt[4] ? (double)g_cyc[4] / (double)g_cnt[4] : 0.0);
        }
    }
    GS(g)->t_begin = SDL_GetTicksNS();
    GS(g)->begun = 1;
    return 1;
}

void gpu_compose_set_strokes(gpu_compose *g, const void *strokes, int n)
{
    if (!g) return;
    GS(g)->hud_s = strokes; GS(g)->hud_n = strokes ? n : 0;
}

void gpu_compose_set_rows(gpu_compose *g, uint64_t key, int w, int y0, int y1)
{
    if (!g) return;
    GS(g)->rows_next.key = key; GS(g)->rows_next.w = w; GS(g)->rows_next.y0 = y0; GS(g)->rows_next.y1 = y1;
}

void gpu_compose_set_canvas_picture(gpu_compose *g)
{
    if (g) GS(g)->canvas_picture = 1;
}

static volatile uint32_t g_late_colour;
void gpu_compose_set_late_colour(uint32_t colour) { g_late_colour = colour; }
int gpu_compose_finish(gpu_compose *g, const uint8_t *src, const uint8_t *tag, const uint8_t *dac, uint32_t *wide_out)
{
    if (!g) return 0;
    const int canvas_picture = GS(g)->canvas_picture;
    GS(g)->canvas_picture = 0;
    if (!GS(g)->begun || !src || !tag || !dac) return 0;
    GS(g)->begun = 0;
    if (canvas_picture) {
        gpu_compose_in *p = &GS(g)->params;
        p->w = p->tw; p->xoff = 0; p->x0 = 0; p->x1 = p->tw; p->y0 = 0; p->y1 = p->h;
        GS(g)->npix_game = (size_t)p->tw * p->h;
        GS(g)->game_bytes = (Uint32)((GS(g)->npix_game + 7) & ~(size_t)3);
        if (!gbuf_ensure(g->dev, &GS(g)->src, SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ, GS(g)->game_bytes) ||
            !gbuf_ensure(g->dev, &GS(g)->tag, SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ, GS(g)->game_bytes)) return 0;
        GS(g)->hud_n = 0;
    }
    const int w = GS(g)->params.w, h = GS(g)->params.h, tw = GS(g)->params.tw, rw = GS(g)->params.rw > 0 ? GS(g)->params.rw : tw, rh = GS(g)->params.rh > 0 ? GS(g)->params.rh : h, own_size = rw != tw || rh != h;
    if (g->targets[0] && GS(g)->hw_used && (g->tgt_w != rw || g->tgt_h != rh)) return 0;      /* the window changed size after the first half */
    uint32_t *own_out = NULL;
    if (own_size) { own_out = wide_out; wide_out = NULL; GS(g)->hud_n = 0; }      /* the picture exists only in the target texture: read back from there */
    const Uint32 pbytes = GS(g)->pbytes, game_bytes = GS(g)->game_bytes;
    const int late_palette = GS(g)->params.late_palette;
    const Uint32 off_tag = (game_bytes + 15u) & ~15u, off_dac = 2 * off_tag;
    const Uint32 off_pal = (off_dac + 768 + 511) & ~511u;
    const Uint32 total2 = late_palette ? off_pal + 256 : off_dac + 768;
    if (GS(g)->up2_cap < total2) {
        if (GS(g)->up2) SDL_ReleaseGPUTransferBuffer(g->dev, GS(g)->up2);
        SDL_GPUTransferBufferCreateInfo ti = { SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, total2 + total2 / 4, 0 };
        GS(g)->up2 = SDL_CreateGPUTransferBuffer(g->dev, &ti); GS(g)->up2_cap = GS(g)->up2 ? ti.size : 0;
        if (!GS(g)->up2) return 0;
    }
    /* Step A: only the rows that differ from what this set's buffers already hold (gpu_compose_set_rows) */
    int part = 0; Uint32 p_off = 0, p_len = 0;
    {
        grows *nx = &GS(g)->rows_next, *ls = &GS(g)->rows_last;
        if (nx->key && nx->w == w && ls->key == nx->key && ls->w == w && ls->src == src && ls->tag == tag && ls->bs == GS(g)->src.buf && ls->bt == GS(g)->tag.buf) {
            int y0 = nx->y0, y1 = nx->y1;
            if (ls->y1 > ls->y0) { if (y1 <= y0) { y0 = ls->y0; y1 = ls->y1; } else { if (ls->y0 < y0) y0 = ls->y0; if (ls->y1 > y1) y1 = ls->y1; } }
            if (y0 < 0) y0 = 0;
            if (y1 > h) y1 = h;
            part = 1; p_off = y1 > y0 ? (Uint32)y0 * (Uint32)w : 0; p_len = y1 > y0 ? (Uint32)(y1 - y0) * (Uint32)w : 0;
        }
        ls->key = nx->key; ls->w = nx->w; ls->y0 = nx->y0; ls->y1 = nx->y1; ls->src = src; ls->tag = tag; ls->bs = GS(g)->src.buf; ls->bt = GS(g)->tag.buf;
        nx->key = 0;
        if (part) GS(g)->rows_part++; else GS(g)->rows_whole++;
        if ((GS(g)->rows_part + GS(g)->rows_whole) % 600 == 0 && GS(g)->rows_part) fprintf(stderr, "[stepa-upload] %llu banded uploads, %llu whole\n", (unsigned long long)GS(g)->rows_part, (unsigned long long)GS(g)->rows_whole);
    }
    {
        Uint8 *m = (Uint8 *)SDL_MapGPUTransferBuffer(g->dev, GS(g)->up2, true);
        if (!m) return 0;
        /* Only the alignment tails need zeros (everything else is overwritten): zeroing the whole mapped buffer cost a second full pass over about 10 MB a picture. */
        const Uint32 np = GS(g)->npix_game;
        if (part) {      /* rows [p0, p1) only, each plane from the buffer's start (tags at off_tag) */
            memcpy(m, src + p_off, p_len); memcpy(m + off_tag, tag + p_off, p_len);
        } else {
            memcpy(m, src, np); memset(m + np, 0, off_tag - np);
            memcpy(m + off_tag, tag, np); memset(m + off_tag + np, 0, off_dac - off_tag - np);
        }
        palette_fade_expand8(dac, m + off_dac);      /* eight bits a channel: the dusk fade's colours, else v << 2 | v >> 4 (the shaders read them as they are) */
        if (late_palette) {
            const uint8_t *flash = dac + 3 * 0x0D;
            const uint32_t own = g_late_colour;
            memset(m + off_pal, 0, 256);
            for (int i = 0; i < 3; i++) m[off_pal + i] = own ? (uint8_t)(own >> 8 * i) : (uint8_t)(flash[2 - i] << 2 | flash[2 - i] >> 4);
            m[off_pal + 3] = 255;
        }
        SDL_UnmapGPUTransferBuffer(g->dev, GS(g)->up2);
    }
    static int split = -1, no_fused = -1;
    if (split < 0) {
        split = getenv("F117_GPU_PRESENT_SPLIT") != NULL;
        const char *nf = getenv("F117_NO_FUSED_REPLACE"); no_fused = nf && atoi(nf) != 0;
    }
    const int fused_hw = !no_fused && hw_fuse_resolve() && GS(g)->hw_used && !GS(g)->hw_exported && g->hw.preplace_tex &&
                         g->targets[0] && !wide_out && GS(g)->hud_n == 0 && (!split || own_size);
    if (own_size && !fused_hw) return 0;
    if (!fused_hw) {
        const SDL_GPUBufferUsageFlags RW = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE;
        gbuf *fb[] = { &GS(g)->colour, &GS(g)->invz, &GS(g)->strokez, &GS(g)->outpix };
        for (int k = 0; k < 4; k++) if (!gbuf_ensure(g->dev, fb[k], RW, pbytes)) return 0;
    }
    if (wide_out && GS(g)->down_cap < pbytes) {
        if (GS(g)->down) SDL_ReleaseGPUTransferBuffer(g->dev, GS(g)->down);
        SDL_GPUTransferBufferCreateInfo ti = { SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, pbytes, 0 };
        GS(g)->down = SDL_CreateGPUTransferBuffer(g->dev, &ti); GS(g)->down_cap = GS(g)->down ? pbytes : 0;
        if (!GS(g)->down) return 0;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(g->dev);
    if (!cb) return 0;
    profile_mark(g, cb, "picture_upload_begin");
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    {
        SDL_GPUTransferBufferLocation f1 = { GS(g)->up2, 0 }, f2 = { GS(g)->up2, off_tag }, f3 = { GS(g)->up2, off_dac };
        SDL_GPUBufferRegion t1 = { GS(g)->src.buf, 0, game_bytes }, t2 = { GS(g)->tag.buf, 0, game_bytes }, t3 = { GS(g)->dac.buf, 0, 768 };
        if (part) { t1.offset = t2.offset = p_off; t1.size = t2.size = p_len; }
        if (!part || p_len) { SDL_UploadToGPUBuffer(cp, &f1, &t1, false); SDL_UploadToGPUBuffer(cp, &f2, &t2, false); }
        SDL_UploadToGPUBuffer(cp, &f3, &t3, false);
        if (late_palette) {
            SDL_GPUTextureTransferInfo from = { GS(g)->up2, off_pal, 64, 1 };
            SDL_GPUTextureRegion to = { 0 };
            to.texture = GS(g)->hw.tpal; to.x = 0x0D; to.w = to.h = to.d = 1;
            SDL_UploadToGPUTexture(cp, &from, &to, false);
        }
    }
    SDL_EndGPUCopyPass(cp);
    profile_mark(g, cb, "picture_upload_end");
    SDL_GPUBuffer *b_colour = GS(g)->colour.buf, *b_invz = GS(g)->invz.buf, *b_strokez = GS(g)->strokez.buf, *b_out = GS(g)->outpix.buf;
    if (fused_hw) {
        if (late_palette) profile_mark(g, cb, "hw_export_end");
        SDL_GPUStorageTextureReadWriteBinding tb = { g->targets[g->cur_write], 0, 0, false };
        SDL_GPUTexture *rt[5] = { GS(g)->hw.pt[0], GS(g)->hw.pt[1], GS(g)->hw.pt[2], GS(g)->hw.pt[3], GS(g)->hw.tpal };
        SDL_GPUBuffer *ro[4] = { GS(g)->tf.buf, GS(g)->src.buf, GS(g)->tag.buf, GS(g)->dac.buf };
        const int32_t u[12] = { w, h, tw, GS(g)->params.xoff, GS(g)->params.x0, GS(g)->params.x1, GS(g)->params.y0, GS(g)->params.y1, GS(g)->params.complete, rh, rw, 0 };
        SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cb, &tb, 1, NULL, 0);
        SDL_BindGPUComputePipeline(c, g->hw.preplace_tex);
        SDL_BindGPUComputeStorageTextures(c, 0, rt, 5);
        SDL_BindGPUComputeStorageBuffers(c, 0, ro, 4);
        SDL_PushGPUComputeUniformData(cb, 0, u, sizeof u);
        SDL_DispatchGPUCompute(c, ((Uint32)rw + 15) / 16, ((Uint32)rh + 15) / 16, 1);
        SDL_EndGPUComputePass(c);
        profile_mark(g, cb, "replace_end");
        profile_mark(g, cb, "hud_end");
        profile_mark(g, cb, "present_end");
    } else {
        if (GS(g)->hw_used && (late_palette || !GS(g)->hw_resolved)) {
            if (!hw_resolve(g, GS(g), cb)) { SDL_CancelGPUCommandBuffer(cb); return 0; }
            GS(g)->hw_resolved = 1;
        }
        if (GS(g)->hw_used && !GS(g)->hw_exported) {
            SDL_GPUStorageBufferReadWriteBinding rw3[3] = { { b_colour, false }, { b_invz, false }, { b_strokez, false } };
            SDL_GPUComputePass *ce = SDL_BeginGPUComputePass(cb, NULL, 0, rw3, 3);
            SDL_BindGPUComputePipeline(ce, g->hw.pexport);
            SDL_GPUTexture *rt[2] = { GS(g)->hw.tout, GS(g)->hw.pt[3] };
            SDL_BindGPUComputeStorageTextures(ce, 0, rt, 2);
            const Uint32 ue[4] = { (Uint32)tw, (Uint32)h, 0, 0 };
            SDL_PushGPUComputeUniformData(cb, 0, ue, sizeof ue);
            SDL_DispatchGPUCompute(ce, ((Uint32)tw + 15) / 16, ((Uint32)h + 15) / 16, 1);
            SDL_EndGPUComputePass(ce);
            GS(g)->hw_exported = 1;
        }
        if (late_palette) profile_mark(g, cb, "hw_export_end");
    {   /* the replace step */
        SDL_GPUStorageBufferReadWriteBinding rw[4] = { { b_colour, false }, { b_invz, false }, { b_strokez, false }, { b_out, false } };
        SDL_GPUBuffer *ro[4] = { GS(g)->tf.buf, GS(g)->src.buf, GS(g)->tag.buf, GS(g)->dac.buf };
        const int32_t u[12] = { w, h, tw, GS(g)->params.xoff, GS(g)->params.x0, GS(g)->params.x1, GS(g)->params.y0, GS(g)->params.y1, GS(g)->params.complete, 0, 0, 0 };
        SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cb, NULL, 0, rw, 4);
        SDL_BindGPUComputePipeline(c, g->p_replace);
        SDL_BindGPUComputeStorageBuffers(c, 0, ro, 4);
        SDL_PushGPUComputeUniformData(cb, 0, u, sizeof u);
        SDL_DispatchGPUCompute(c, ((Uint32)tw + 15) / 16, ((Uint32)h + 15) / 16, 1);
        SDL_EndGPUComputePass(c);
    }
    profile_mark(g, cb, "replace_end");
    if (GS(g)->hud_n > 0 && g->p_hud) {   /* GPU step A: the HUD strokes over the picture */
        const int ns = GS(g)->hud_n; GS(g)->hud_n = 0;
        const Uint32 bytes = (Uint32)ns * 64u;
        if (GS(g)->hud_cap < bytes) {
            if (GS(g)->hud_buf) SDL_ReleaseGPUBuffer(g->dev, GS(g)->hud_buf);
            if (GS(g)->hud_up) SDL_ReleaseGPUTransferBuffer(g->dev, GS(g)->hud_up);
            const Uint32 cap = bytes * 2;
            SDL_GPUBufferCreateInfo bi = { SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ, cap, 0 };
            SDL_GPUTransferBufferCreateInfo ti = { SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, cap, 0 };
            GS(g)->hud_buf = SDL_CreateGPUBuffer(g->dev, &bi); GS(g)->hud_up = SDL_CreateGPUTransferBuffer(g->dev, &ti);
            GS(g)->hud_cap = GS(g)->hud_buf && GS(g)->hud_up ? cap : 0;
        }
        int maxw = 0, maxh = 0;
        const drawlist_gpu_stroke *s = (const drawlist_gpu_stroke *)GS(g)->hud_s;
        for (int i = 0; i < ns; i++) { if (s[i].bw > maxw) maxw = s[i].bw; if (s[i].bh > maxh) maxh = s[i].bh; }
        Uint8 *m = GS(g)->hud_cap ? (Uint8 *)SDL_MapGPUTransferBuffer(g->dev, GS(g)->hud_up, true) : NULL;
        if (m && maxw > 0 && maxh > 0) {
            memcpy(m, s, bytes);
            SDL_UnmapGPUTransferBuffer(g->dev, GS(g)->hud_up);
            SDL_GPUCopyPass *hp = SDL_BeginGPUCopyPass(cb);
            SDL_GPUTransferBufferLocation f = { GS(g)->hud_up, 0 }; SDL_GPUBufferRegion t = { GS(g)->hud_buf, 0, bytes };
            SDL_UploadToGPUBuffer(hp, &f, &t, true);
            SDL_EndGPUCopyPass(hp);
            SDL_GPUStorageBufferReadWriteBinding rw1 = { b_out, false };
            SDL_GPUBuffer *ro2[3] = { GS(g)->hud_buf, GS(g)->dac.buf, GS(g)->tag.buf };
            Uint32 u[8] = { (Uint32)w, (Uint32)h, (Uint32)tw, (Uint32)GS(g)->params.xoff, 0, 0, 0, 0 };
            { static const int cover[] = { DT_BLIT_UNHELD, DT_BLIT_COARSE, DT_SPRITE, DT_SPRITE_RLE };
              for (unsigned i = 0; i < sizeof cover / sizeof cover[0]; i++) u[4 + cover[i] / 32] |= 1u << (cover[i] % 32); }
            SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cb, NULL, 0, &rw1, 1);
            SDL_BindGPUComputePipeline(c, g->p_hud);
            SDL_BindGPUComputeStorageBuffers(c, 0, ro2, 3);
            SDL_PushGPUComputeUniformData(cb, 0, u, sizeof u);
            SDL_DispatchGPUCompute(c, ((Uint32)maxw + 15) / 16, ((Uint32)maxh + 15) / 16, (Uint32)ns);
            SDL_EndGPUComputePass(c);
        } else if (m) SDL_UnmapGPUTransferBuffer(g->dev, GS(g)->hud_up);
    }
    profile_mark(g, cb, "hud_end");
    if (split && g->targets[0] && g->p_present) {
        SDL_GPUFence *f1 = SDL_SubmitGPUCommandBufferAndAcquireFence(cb);
        if (!f1) return 0;
        SDL_WaitForGPUFences(g->dev, true, &f1, 1);
        SDL_ReleaseGPUFence(g->dev, f1);
        cb = SDL_AcquireGPUCommandBuffer(g->dev);
        if (!cb) return 0;
    }
    if (g->targets[0] && g->p_present) {        /* piece 3: the picture into the wrapped texture, on the GPU */
        SDL_GPUStorageTextureReadWriteBinding tb = { g->targets[g->cur_write], 0, 0, false };
        const Uint32 u[4] = { (Uint32)tw, (Uint32)h, 0, 0 };
        SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cb, &tb, 1, NULL, 0);
        SDL_BindGPUComputePipeline(c, g->p_present);
        SDL_BindGPUComputeStorageBuffers(c, 0, &b_out, 1);
        SDL_PushGPUComputeUniformData(cb, 0, u, sizeof u);
        SDL_DispatchGPUCompute(c, ((Uint32)tw + 15) / 16, ((Uint32)h + 15) / 16, 1);
        SDL_EndGPUComputePass(c);
    }
    profile_mark(g, cb, "present_end");
    }
    if (wide_out) {
        cp = SDL_BeginGPUCopyPass(cb);
        SDL_GPUBufferRegion bk = { b_out, 0, pbytes }; SDL_GPUTransferBufferLocation into = { GS(g)->down, 0 }; SDL_DownloadFromGPUBuffer(cp, &bk, &into);
        SDL_EndGPUCopyPass(cp);
    }
    profile_mark(g, cb, "download_end");
    profile_resolve(g, cb);
    SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cb);
    if (!fence) return 0;
    static int lazy = -1;
    if (lazy < 0) { const char *e = getenv("F117_GPU_LAZY_FENCE"); lazy = e ? atoi(e) != 0 : 1; }
#ifdef F117_GPU_TIMESTAMPS
    if (GS(g)->profile) GS(g)->profile_pending = 2;
    const int profiling_sync = GS(g)->profile && !g->profile_lazy;
#else
    const int profiling_sync = 0;
#endif
    /* Finish the first picture while the loading screen is still up.
     * Otherwise the second worker job pays the entire cold fence wait. */
    const int cold = !g->first_submitted;
    g->first_submitted = 1;
    if (lazy && !cold && !wide_out && !profiling_sync && g->targets[0]) {
        /* Nothing reads this picture back on the CPU: the queue orders the renderer's draw after it, and the set waits for this fence before its next use. */
        GS(g)->lazy_fence = fence;
        GS(g)->wait_ms = 0.0;
        GS(g)->gpu_ms = GS(g)->copy_ms = 0.0;
        g->last_written = g->cur_write; g->cur_write ^= 1;
        return !own_out || gpu_compose_read_target(g, own_out);
    }
    const Uint64 t_wait = SDL_GetTicksNS();
    SDL_WaitForGPUFences(g->dev, true, &fence, 1);
    SDL_ReleaseGPUFence(g->dev, fence);
#ifdef F117_GPU_TIMESTAMPS
    profile_read(GS(g));
#endif
    const Uint64 t_gpu = SDL_GetTicksNS();
    GS(g)->wait_ms = (double)(t_gpu - t_wait) / 1e6;          /* how long the caller blocked on the GPU: its work not hidden behind the caller's */
    if (g->targets[0]) { g->last_written = g->cur_write; g->cur_write ^= 1; }

    if (wide_out) {
        const void *got = SDL_MapGPUTransferBuffer(g->dev, GS(g)->down, false);
        if (!got) return 0;
        memcpy(wide_out, got, pbytes);
        SDL_UnmapGPUTransferBuffer(g->dev, GS(g)->down);
    }
    GS(g)->gpu_ms = (double)(t_gpu - GS(g)->t_begin) / 1e6;       /* from the end of the first half: the raster passes overlap what the caller did meanwhile */
    if (own_out && !gpu_compose_read_target(g, own_out)) return 0;
    GS(g)->copy_ms = (double)(SDL_GetTicksNS() - t_gpu) / 1e6;
    return 1;
}

int gpu_compose_run(gpu_compose *g, const gpu_compose_in *in, uint32_t *wide_out)
{
    return gpu_compose_begin(g, in) && gpu_compose_finish(g, in->src, in->tag, in->dac, wide_out);
}

int gpu_compose_make_targets(gpu_compose *g, int w, int h)
{
    if (!g || !g->p_present || w < 1 || h < 1) return 0;
    SDL_WaitForGPUIdle(g->dev);       /* a lazily fenced compose may still be writing the old targets */
    for (int k = 0; k < 2; k++) if (g->targets[k]) { SDL_ReleaseGPUTexture(g->dev, g->targets[k]); g->targets[k] = NULL; }
    if (g->tgt_down) { SDL_ReleaseGPUTransferBuffer(g->dev, g->tgt_down); g->tgt_down = NULL; }
    SDL_GPUTextureCreateInfo ti;
    memset(&ti, 0, sizeof ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE;
    ti.width = (Uint32)w; ti.height = (Uint32)h; ti.layer_count_or_depth = 1; ti.num_levels = 1;
    for (int k = 0; k < 2; k++) {
        g->targets[k] = SDL_CreateGPUTexture(g->dev, &ti);
        if (!g->targets[k]) { for (int j = 0; j < 2; j++) if (g->targets[j]) { SDL_ReleaseGPUTexture(g->dev, g->targets[j]); g->targets[j] = NULL; } return 0; }
    }
    g->tgt_w = w; g->tgt_h = h; g->cur_write = 0; g->last_written = 0;
    setup_pool_ensure(0);
    setup_pool_ensure(1);
    const SDL_GPUBufferUsageFlags RO = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ;
    const Uint32 game_bytes = (Uint32)(((size_t)w * h + 7) & ~(size_t)3);
    const Uint32 off_tag = (game_bytes + 15u) & ~15u, off_dac = 2u * off_tag;
    const Uint32 off_pal = (off_dac + 768u + 511u) & ~511u, total2 = off_pal + 256u;
    for (int si = 0; si < GSETS; si++) {
        gset *s = &g->set[si];
        if (hw_on()) {
            if (s->hw.vcap < (32u << 20)) {
                if (s->hw.vb) SDL_ReleaseGPUBuffer(g->dev, s->hw.vb);
                SDL_GPUBufferCreateInfo bi = { SDL_GPU_BUFFERUSAGE_VERTEX, (32u << 20), 0 };
                s->hw.vb = SDL_CreateGPUBuffer(g->dev, &bi); s->hw.vcap = s->hw.vb ? (32u << 20) : 0;
            }
            if (s->hw.upcap < (36u << 20)) {
                if (s->hw.up) SDL_ReleaseGPUTransferBuffer(g->dev, s->hw.up);
                SDL_GPUTransferBufferCreateInfo ti = { SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, (36u << 20), 0 };
                s->hw.up = SDL_CreateGPUTransferBuffer(g->dev, &ti); s->hw.upcap = s->hw.up ? (36u << 20) : 0;
            }
            if (s->hw.upcap_other < s->hw.upcap && hw_late_wait(s)) {
                if (s->hw.up_other) SDL_ReleaseGPUTransferBuffer(g->dev, s->hw.up_other);
                SDL_GPUTransferBufferCreateInfo ti = { SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, s->hw.upcap, 0 };
                s->hw.up_other = SDL_CreateGPUTransferBuffer(g->dev, &ti); s->hw.upcap_other = s->hw.up_other ? s->hw.upcap : 0;
                Uint8 *m = s->hw.up_other ? (Uint8 *)SDL_MapGPUTransferBuffer(g->dev, s->hw.up_other, true) : NULL;
                if (m) { memset(m, 0, s->hw.upcap_other); SDL_UnmapGPUTransferBuffer(g->dev, s->hw.up_other); }      /* its memory is made now, not in the second picture */
            }
        }
        gbuf_ensure(g->dev, &s->tf, RO, 1024);
        gbuf_ensure(g->dev, &s->dac, RO, 768);
        gbuf_ensure(g->dev, &s->src, RO, game_bytes);
        gbuf_ensure(g->dev, &s->tag, RO, game_bytes);
        if (s->up2_cap < total2) {
            if (s->up2) SDL_ReleaseGPUTransferBuffer(g->dev, s->up2);
            SDL_GPUTransferBufferCreateInfo ti = { SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, total2 + total2 / 4, 0 };
            s->up2 = SDL_CreateGPUTransferBuffer(g->dev, &ti); s->up2_cap = s->up2 ? ti.size : 0;
        }
        vec_reserve(&s->hw.seg, 1024 * sizeof(hw_seg)); s->hw.seg.n = 0;
        for (int ck = 0; ck < HW_CHUNKS; ck++) { vec_reserve(&s->hw.ch[ck].seg, 1024 * sizeof(hw_seg)); s->hw.ch[ck].seg.n = 0; }
    }
    if (hw_on() && hw_init(g)) {
        hw_ensure_tex(g, &g->set[0], w, h);
        hw_ensure_tex(g, &g->set[1], w, h);
        gpu_compose_warmup_pass(g);
    }
    return 1;
}

void gpu_compose_warmup_pass(gpu_compose *g)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("F117_GPU_HOLD_WARMUP"); on = !(e && atoi(e) == 0); }
    if (!on || !g || !g->dev || !hw_on() || !g->hw.ok || !g->set[0].hw.pt[0] || !g->set[0].hw.tout || !g->set[0].hw.vb) return;
    if (g->warmup_fence) {
        if (!SDL_QueryGPUFence(g->dev, g->warmup_fence)) return;
        SDL_ReleaseGPUFence(g->dev, g->warmup_fence);
        g->warmup_fence = NULL;
        const Uint64 took = SDL_GetTicksNS() - g->warmup_at;
        if (took > 250000000ull) g->warmup_load = 0;                                     /* a new loading screen */
        else if (took < 60000000ull) g->warmup_load = g->warmup_load >= 64 ? 96 : g->warmup_load + 32;
    }
    if (g->warmup_load < 32) g->warmup_load = 32;
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(g->dev);
    if (!cb) return;
    { const float own[4] = { 0 }; SDL_PushGPUFragmentUniformData(cb, 0, own, sizeof own); }      /* OwnSurface in hw.hlsl */
    if (!g->warmup_done) {
        const Uint32 zbytes = 3 * (Uint32)sizeof(hw_vtx);
        for (int si = 0; si < GSETS; si++) {
            gset *s = &g->set[si];
            if (!s->hw.pt[0] || !s->hw.vb || !s->hw.up) continue;
            Uint8 *m = (Uint8 *)SDL_MapGPUTransferBuffer(g->dev, s->hw.up, true);
            if (m) {
                memset(m, 0, zbytes);
                SDL_UnmapGPUTransferBuffer(g->dev, s->hw.up);
                SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
                SDL_GPUTransferBufferLocation fl = { s->hw.up, 0 }; SDL_GPUBufferRegion to = { s->hw.vb, 0, zbytes };
                SDL_UploadToGPUBuffer(cp, &fl, &to, false);
                SDL_EndGPUCopyPass(cp);
            }
            const int ntarget = hw_stroke_depth() ? 5 : 4;
            SDL_GPUColorTargetInfo cti[5]; memset(cti, 0, sizeof cti);
            cti[4].texture = s->hw.surf; cti[4].load_op = SDL_GPU_LOADOP_CLEAR; cti[4].store_op = SDL_GPU_STOREOP_STORE;
            for (int j = 0; j < 4; j++) { cti[j].texture = s->hw.pt[j]; cti[j].load_op = SDL_GPU_LOADOP_CLEAR; cti[j].store_op = SDL_GPU_STOREOP_STORE; }
            SDL_GPUDepthStencilTargetInfo dti; memset(&dti, 0, sizeof dti);
            dti.texture = s->hw.dpt; dti.load_op = SDL_GPU_LOADOP_CLEAR; dti.store_op = SDL_GPU_STOREOP_STORE;
            dti.stencil_load_op = SDL_GPU_LOADOP_CLEAR; dti.stencil_store_op = SDL_GPU_STOREOP_STORE;
            SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, cti, (Uint32)ntarget, &dti);
            if (rp) {
                SDL_GPUBufferBinding bb = { s->hw.vb, 0 }; SDL_BindGPUVertexBuffers(rp, 0, &bb, 1);
                for (int pk = 0; pk < HK_POINT; pk++) {
                    if (!g->hw.pipe[pk] || (ntarget == 5 && hw_reads_surface(pk))) continue;
                    SDL_BindGPUGraphicsPipeline(rp, g->hw.pipe[pk]);
                    SDL_SetGPUStencilReference(rp, pk == HK_GROUND || pk == HK_GROUND_TIE || pk == HK_UNDER || pk == HK_GROUND_OBJ || pk == HK_LINE_GROUND ? 2 : pk == HK_OBJ ? 4 : pk == HK_LINE ? 1 : 0);
                    SDL_DrawGPUPrimitives(rp, 3, 1, 0, 0);
                }
                SDL_EndGPURenderPass(rp);
            }
            if (hw_stroke_depth() && s->hw.edge[0] && s->hw.edge[1] && s->hw.surf) {
                for (int e = 0; e < 2; e++) {
                    SDL_GPUColorTargetInfo ei; memset(&ei, 0, sizeof ei); ei.texture = s->hw.edge[e]; ei.load_op = SDL_GPU_LOADOP_CLEAR; ei.store_op = SDL_GPU_STOREOP_STORE;
                    SDL_GPUDepthStencilTargetInfo di; memset(&di, 0, sizeof di); di.texture = s->hw.dpt; di.load_op = di.stencil_load_op = SDL_GPU_LOADOP_LOAD;
                    di.store_op = di.stencil_store_op = SDL_GPU_STOREOP_STORE;
                    SDL_GPURenderPass *ep = SDL_BeginGPURenderPass(cb, &ei, 1, &di);
                    if (ep) {
                        SDL_GPUBufferBinding eb = { s->hw.vb, 0 }; SDL_BindGPUVertexBuffers(ep, 0, &eb, 1);
                        static const int pipe[2][2] = { { HK_EDGE_LAST, HK_EDGE_LAST_GROUND }, { HK_EDGE_UNDER, HK_EDGE_NEAR } }, ref[2][2] = { { 1, 2 }, { 2, 1 } };
                        for (int pass = 0; pass < 2; pass++) if (g->hw.pipe[pipe[e][pass]]) {
                            SDL_BindGPUGraphicsPipeline(ep, g->hw.pipe[pipe[e][pass]]);
                            SDL_SetGPUStencilReference(ep, (Uint8)ref[e][pass]);
                            SDL_GPUTextureSamplerBinding surf = { s->hw.surf, g->hw.smp };
                            SDL_BindGPUFragmentSamplers(ep, 0, &surf, 1);
                            SDL_DrawGPUPrimitives(ep, 3, 1, 0, 0);
                        }
                        SDL_EndGPURenderPass(ep);
                    }
                }
                s->hw.edge_dirty = 1;
                if (g->hw.pipe[HK_POINT]) {
                    for (int j = 0; j < 4; j++) cti[j].load_op = SDL_GPU_LOADOP_LOAD;
                    dti.load_op = dti.stencil_load_op = SDL_GPU_LOADOP_LOAD;
                    SDL_GPURenderPass *pp = SDL_BeginGPURenderPass(cb, cti, 4, &dti);
                    if (pp) {
                        SDL_GPUBufferBinding pb = { s->hw.vb, 0 }; SDL_BindGPUVertexBuffers(pp, 0, &pb, 1);
                        SDL_GPUTextureSamplerBinding tb[3] = { { s->hw.edge[0], g->hw.smp }, { s->hw.edge[1], g->hw.smp }, { s->hw.surf, g->hw.smp } };
                        static const int line[2] = { HK_LINE, HK_LINE_GROUND };
                        for (int pass = 0; pass < 2; pass++) if (g->hw.pipe[line[pass]]) {
                            SDL_BindGPUGraphicsPipeline(pp, g->hw.pipe[line[pass]]);
                            SDL_SetGPUStencilReference(pp, (Uint8)(pass + 1));
                            SDL_BindGPUFragmentSamplers(pp, 0, &tb[2], 1);
                            SDL_DrawGPUPrimitives(pp, 3, 1, 0, 0);
                        }
                        SDL_BindGPUGraphicsPipeline(pp, g->hw.pipe[HK_POINT]);
                        SDL_BindGPUFragmentSamplers(pp, 0, tb, 3);
                        if (g->hw.point_instances) SDL_DrawGPUPrimitives(pp, 6, 1, 0, 0);
                        else SDL_DrawGPUPrimitives(pp, 3, 1, 0, 0);
                        SDL_EndGPURenderPass(pp);
                    }
                }
            }
            if (g->hw.preplace_tex && g->targets[si] && s->tf.buf && s->src.buf && s->tag.buf && s->dac.buf) {
                SDL_GPUStorageTextureReadWriteBinding tb = { g->targets[si], 0, 0, false };
                SDL_GPUTexture *rt[5] = { s->hw.pt[0], s->hw.pt[1], s->hw.pt[2], s->hw.pt[3], s->hw.tpal };
                SDL_GPUBuffer *ro[4] = { s->tf.buf, s->src.buf, s->tag.buf, s->dac.buf };
                const int32_t u[12] = { 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
                SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cb, &tb, 1, NULL, 0);
                if (c) {
                    SDL_BindGPUComputePipeline(c, g->hw.preplace_tex);
                    SDL_BindGPUComputeStorageTextures(c, 0, rt, 5);
                    SDL_BindGPUComputeStorageBuffers(c, 0, ro, 4);
                    SDL_PushGPUComputeUniformData(cb, 0, u, sizeof u);
                    SDL_DispatchGPUCompute(c, 1, 1, 1);
                    SDL_EndGPUComputePass(c);
                }
            }
        }
        g->warmup_done = 1;
    } else {
        gset *s = &g->set[0];
        const int ntarget = hw_stroke_depth() ? 5 : 4;
        SDL_GPUColorTargetInfo cti[5]; memset(cti, 0, sizeof cti);
        cti[4].texture = s->hw.surf; cti[4].load_op = SDL_GPU_LOADOP_CLEAR; cti[4].store_op = SDL_GPU_STOREOP_STORE;
        for (int j = 0; j < 4; j++) { cti[j].texture = s->hw.pt[j]; cti[j].load_op = SDL_GPU_LOADOP_CLEAR; cti[j].store_op = SDL_GPU_STOREOP_STORE; }
        SDL_GPUDepthStencilTargetInfo dti; memset(&dti, 0, sizeof dti);
        dti.texture = s->hw.dpt; dti.load_op = SDL_GPU_LOADOP_CLEAR; dti.store_op = SDL_GPU_STOREOP_STORE;
        dti.stencil_load_op = SDL_GPU_LOADOP_CLEAR; dti.stencil_store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPURenderPass *rp = SDL_BeginGPURenderPass(cb, cti, (Uint32)ntarget, &dti);
        if (rp) {
            SDL_BindGPUGraphicsPipeline(rp, g->hw.pipe[HK_POLY]);
            SDL_SetGPUStencilReference(rp, 0);
            SDL_GPUBufferBinding bb = { s->hw.vb, 0 }; SDL_BindGPUVertexBuffers(rp, 0, &bb, 1);
            SDL_DrawGPUPrimitives(rp, 0, 1, 0, 0);
            SDL_EndGPURenderPass(rp);
        }
        if (!hw_fuse_resolve() || !g->hw.preplace_tex || !g->targets[0]) hw_resolve(g, s, cb);
        /* The menus and the loading screen leave the card in its lowest power state (RTX 3060: 210 MHz of 1,800), and it speeds up only after about a quarter of a second
         * of real work: without this the first four pictures of a mission took 20 to 45 ms each. So the last, full-size step of a picture runs a few times over the empty
         * targets, for as long as the loading screen is up: 32 times at first (about 35 ms at the lowest speed), then up to 96 (about 35 ms at full speed), so that the card stays
         * busy and the loading screen is not held up for long. Nothing shows the result. F117_HOLD_WARMUP_LOAD=N: always N times (0: none). */
        static int fixed = -2;
        if (fixed == -2) { const char *e = getenv("F117_HOLD_WARMUP_LOAD"); fixed = e ? atoi(e) : -1; }
        const int load = fixed >= 0 ? fixed : g->warmup_load;
        if (load > 0 && g->hw.preplace_tex && g->targets[0] && s->tf.buf && s->src.buf && s->tag.buf && s->dac.buf) {
            SDL_GPUStorageTextureReadWriteBinding tb = { g->targets[0], 0, 0, false };
            SDL_GPUTexture *rt[5] = { s->hw.pt[0], s->hw.pt[1], s->hw.pt[2], s->hw.pt[3], s->hw.tpal };
            SDL_GPUBuffer *ro[4] = { s->tf.buf, s->src.buf, s->tag.buf, s->dac.buf };
            const int32_t u[12] = { 1, g->tgt_h, g->tgt_w, 0, 0, 0, 0, 0, 0, g->tgt_h, g->tgt_w, 0 };
            for (int k = 0; k < load; k++) {
                SDL_GPUComputePass *c = SDL_BeginGPUComputePass(cb, &tb, 1, NULL, 0);
                if (!c) break;
                SDL_BindGPUComputePipeline(c, g->hw.preplace_tex);
                SDL_BindGPUComputeStorageTextures(c, 0, rt, 5);
                SDL_BindGPUComputeStorageBuffers(c, 0, ro, 4);
                SDL_PushGPUComputeUniformData(cb, 0, u, sizeof u);
                SDL_DispatchGPUCompute(c, ((Uint32)g->tgt_w + 15) / 16, ((Uint32)g->tgt_h + 15) / 16, 1);
                SDL_EndGPUComputePass(c);
            }
        }
    }
    g->warmup_at = SDL_GetTicksNS();
    g->warmup_fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cb);
}

SDL_GPUTexture *gpu_compose_target(gpu_compose *g, int i) { return g && i >= 0 && i < 2 ? g->targets[i] : NULL; }
int gpu_compose_last_written(const gpu_compose *g) { return g ? g->last_written : 0; }

int gpu_compose_read_target(gpu_compose *g, uint32_t *out)
{
    if (!g || !g->targets[0] || !out) return 0;
    const Uint32 bytes = (Uint32)((size_t)g->tgt_w * g->tgt_h * 4);
    if (!g->tgt_down) {
        SDL_GPUTransferBufferCreateInfo ti = { SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, bytes, 0 };
        g->tgt_down = SDL_CreateGPUTransferBuffer(g->dev, &ti);
        if (!g->tgt_down) return 0;
    }
    SDL_GPUCommandBuffer *cb = SDL_AcquireGPUCommandBuffer(g->dev);
    if (!cb) return 0;
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cb);
    SDL_GPUTextureRegion tr;
    memset(&tr, 0, sizeof tr);
    tr.texture = g->targets[g->last_written]; tr.w = (Uint32)g->tgt_w; tr.h = (Uint32)g->tgt_h; tr.d = 1;
    SDL_GPUTextureTransferInfo xi = { g->tgt_down, 0, 0, 0 };
    SDL_DownloadFromGPUTexture(cp, &tr, &xi);
    SDL_EndGPUCopyPass(cp);
    SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cb);
    if (!fence) return 0;
    SDL_WaitForGPUFences(g->dev, true, &fence, 1);
    SDL_ReleaseGPUFence(g->dev, fence);
    const uint8_t *p = (const uint8_t *)SDL_MapGPUTransferBuffer(g->dev, g->tgt_down, false);
    if (!p) return 0;
    for (size_t i = 0; i < (size_t)g->tgt_w * g->tgt_h; i++) out[i] = (uint32_t)p[4 * i + 3] << 24 | (uint32_t)p[4 * i] << 16 | (uint32_t)p[4 * i + 1] << 8 | p[4 * i + 2];
    SDL_UnmapGPUTransferBuffer(g->dev, g->tgt_down);
    return 1;
}
