/* gpu_compose.h - the Remastered composite on the GPU (docs/gpu-compositor.md).
 *
 * Takes the raster calls of one composite (the records gpu_trace.h describes) and the replace step's inputs, runs the clear and bands, the polygons, the lines
 * and dots and the replace step as compute passes on its own SDL GPU device (no window), and returns the wide picture as the CPU compositor would have made it
 * (to within the float differences docs/gpu-compositor.md lists). The records come from the raster functions' trace hook, set to skip the CPU's drawing.
 * When the device, the shaders or the records cannot be handled it returns 0 and the caller uses the CPU compositor. */
#ifndef F117R_GPU_COMPOSE_H
#define F117R_GPU_COMPOSE_H

#include <stdint.h>
#include "gpu_trace.h"

typedef struct gpu_compose gpu_compose;

typedef struct {
    const gpu_trace_rec *recs;
    uint32_t n;
    uint32_t base;                  /* total records in preceding spans */
} gpu_trace_span;

typedef struct {
    float lx, ly, lz;
    uint32_t mesh_item;
    uint32_t idx_bias;
} gpu_far_vtx;

typedef struct {
    float ox, oy, oz;
    float scale;
    uint32_t own;
    uint32_t tag;
    uint32_t first_vtx;
    uint32_t nvtx;
} gpu_far_inst;

typedef struct {
    float cx, cy, sx, sy;
    float inv_fw2, inv_fh2, ds, near_z;
    uint32_t colors[256];
    float m0[4], m1[4], m2[4];
} gpu_far_proj;

typedef struct {
    const gpu_trace_rec *recs;
    uint32_t nrec;
    const uint32_t *palette;        /* 256 colours (0xAARRGGBB): the AND / OR / stipple fills */
    int w, h;                       /* the game's picture, in fine pixels */
    int tw;                         /* the canvas width (the wide picture) */
    int rw, rh;                     /* the pixels the scene is drawn and shown on, when not tw x h (0: tw x h): the display's own. All coordinates here stay in the tw x h
                                     * picture: the game's pixels are 1.2 times as tall as wide, so 3840 x 1800 fills 3840 x 2160 of the display. Drawn at that size the
                                     * scene has its own detail in every pixel, and the game's own picture (cockpit, HUD, text) gets the linear stretch the display gave the
                                     * whole picture before.
                                     * Hardware path with the fused replace step only; anything else is refused and the CPU compositor draws h rows. */
    int xoff;                       /* where the game's picture starts on the canvas */
    int x0, x1, y0, y1;             /* the game's 3D window in the picture's pixels */
    int complete;                   /* the scene owns its background */
    const uint8_t *src, *tag;       /* the game's picture (palette indices) and its origin tags, w * h */
    const uint8_t *dac;             /* 768 six-bit palette bytes */
    const uint8_t *tagflags;        /* 256: bit 0 scene tag, bit 1 outline tag, bit 2 span tag */
    const gpu_trace_rec *line_recs; /* optional second span, in draw order after the first */
    uint32_t nscene;                /* first span length when line_recs is supplied; nrec is the total */
    const gpu_trace_span *spans;    /* optional span array overriding recs/line_recs when nspans > 0 */
    uint32_t nspans;
    double max_inv_z;              /* positive if the live recorder already found the depth bound */
    int late_palette;               /* hardware raster defers DAC entry 0x0D to finish */
    const gpu_far_vtx *far_vtx;     /* optional GPU-instanced far scenery (F117_GPU_FAR_INST=1) */
    uint32_t nfar_vtx;
    const gpu_far_inst *far_inst;
    uint32_t nfar_inst;
    gpu_far_proj far_proj;
    const void *raw_prims;          /* optional remaster_frame for direct HW vertex build (nraw_prims of its primitives) */
    uint32_t nraw_prims;
    double raw_cx, raw_cy, raw_sx, raw_sy, raw_line_w;
    int raw_far_light_perspective;
    int raw_up;                     /* remaster_up_code; without raw_prims the records carry it */
} gpu_compose_in;

/* shader_dir holds gpu_bands_fast.dxil, gpu_polys.dxil, gpu_strokes.dxil, gpu_replace.dxil and gpu_present.dxil. NULL when there is no usable GPU device. */
gpu_compose *gpu_compose_create(const char *shader_dir);
/* The same on a device the caller owns (the app's GPU renderer's, SDL_GetGPURendererDevice): it is not destroyed with the compositor. */
struct SDL_GPUDevice;
struct SDL_GPUTexture;
gpu_compose *gpu_compose_create_on(struct SDL_GPUDevice *device, const char *shader_dir);
int gpu_compose_can_instance(const gpu_compose *g);
void gpu_compose_destroy(gpu_compose *g);
/* After the last worker has joined, before SDL tears down the renderer. */
void gpu_compose_finish_profile(gpu_compose *g);

/* In two halves, so the CPU can make the game's own picture while the GPU draws: begin takes everything but src, tag and dac (which it ignores), uploads and runs the bands,
 * polygons and strokes and returns without waiting; finish takes the game's picture, its tags and its palette, runs the replace step and writes the wide picture. 1 on success; 0 when
 * the CPU compositor has to be used (the reason is on stderr once). Finish without a successful begin returns 0. */
int gpu_compose_begin(gpu_compose *g, const gpu_compose_in *in);
int gpu_compose_finish(gpu_compose *g, const uint8_t *src, const uint8_t *tag, const uint8_t *dac, uint32_t *wide_out);
/* With late_palette: the colour of entry 0Dh as 0xFFRRGGBB instead of the palette's (the Macintosh graphics' fires), or 0. */
void gpu_compose_set_late_colour(uint32_t colour);
/* Step A: the next gpu_compose_finish on this thread's set may upload only rows [y0, y1) of its w-wide picture: outside them the picture equals the one
 * last uploaded to this set under the same nonzero key (a step's base). key 0 uploads all. */
/* GPU step A: the next gpu_compose_finish on this thread's set draws these HUD strokes (drawlist_gpu_stroke, 64 bytes each) over the picture after the replace step */
void gpu_compose_set_strokes(gpu_compose *g, const void *strokes, int n);
void gpu_compose_set_rows(gpu_compose *g, uint64_t key, int w, int y0, int y1);
/* The next gpu_compose_finish on this thread's set gets a picture (src, tag) as wide as the canvas instead of the one begin was told of (the extended cockpit,
 * cockpit_ext.h): it covers the canvas and its window is all of it. No HUD strokes are drawn over it. */
void gpu_compose_set_canvas_picture(gpu_compose *g);

/* Piece 3 (no readback): two w x h RGBA textures (double-buffered: finish writes one while the caller draws the other) that the compositor writes the finished picture into itself
 * (a compute pass after the replace step). The caller wraps them as textures of its own renderer (SDL_PROP_TEXTURE_CREATE_GPU_TEXTURE_POINTER, SDL_PIXELFORMAT_RGBA32) and draws the one
 * gpu_compose_last_written names. gpu_compose_make_targets returns 1 on success; gpu_compose_target(g, i) the i-th texture. With targets set, finish may be given a NULL wide_out
 * to skip the readback; with both, the readback still happens (verification). gpu_compose_read_target downloads the last written one as 0xAARRGGBB words (verification only). */
int gpu_compose_make_targets(gpu_compose *g, int w, int h);
void gpu_compose_warmup_pass(gpu_compose *g);
struct SDL_GPUTexture *gpu_compose_target(gpu_compose *g, int i);
int gpu_compose_last_written(const gpu_compose *g);
int gpu_compose_read_target(gpu_compose *g, uint32_t *out);

/* Both, one after the other: the wide picture, tw * h pixels, into wide_out. */
int gpu_compose_run(gpu_compose *g, const gpu_compose_in *in, uint32_t *wide_out);

/* Milliseconds of the last run: CPU setup, upload and compute (to the end of the submission), readback. For diagnostics. */
void gpu_compose_times(const gpu_compose *g, double *setup_ms, double *gpu_ms, double *copy_ms);
void gpu_compose_timing_frame(uint64_t id);
uint64_t gpu_compose_max_poll_ns(void);
uint64_t gpu_compose_poll_ns(void);
uint64_t gpu_compose_cleanup_ns(void);
uint64_t gpu_compose_readback_ns(void);
double gpu_compose_fence_wait_ms(void);   /* this thread's last wait for the GPU to finish the buffer set's previous picture (in gpu_compose_begin) */
/* Milliseconds the last gpu_compose_finish blocked waiting for the GPU's fence (the GPU work the caller's own work did not hide). For diagnostics. */
double gpu_compose_wait_ms(const gpu_compose *g);
/* The phases of the last setup run on this thread (F117_SETUP_SLOW): classify, bin, pack, buffers, copy in ms, triangles, MB uploaded, command buffer acquire (ms after the copy), submit (ms). */
void gpu_compose_last_phases(double out[9]);
/* The calling thread's buffer set (0 or 1) for begin and finish: two pictures can then be in flight (Part B pipeline). 0 by default. */
void gpu_compose_use_set(int k);

#endif
