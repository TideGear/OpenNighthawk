/* remaster_live.h - Remastered's view of a running game through the machine's execution hooks
 * (docs/remastered-design.md, stage R3; docs/sound-board.md explains why the hooks live in the machine loop).
 *
 * Five entries of VGAME are watched (machine_t.exec_hook): the model request (120A:00CF, the model, position and the
 * bank at DS:8590 noted), the five places a projection returns to (120A:08D5, 0901, 0937, 096A, 0970: the first one a
 * request reaches finds the game's pose prepared, and remaster_scene_add reads it), and the per-frame draw routine
 * (0000:1450), where the previous frame's primitives are complete. Nothing here changes the guest.
 *
 * A frame can be written as a picture (a first approximation: colours come from the game's current palette by the
 * model's colour word, shades are not applied) so that the geometry can be looked at against the original's frame. */
#ifndef F117R_REMASTER_LIVE_H
#define F117R_REMASTER_LIVE_H

#include <stdio.h>
#include "machine.h"

#include <stdint.h>
#include "gpu_compose.h"
#include "rerun.h"

typedef struct remaster_live remaster_live;

remaster_live *remaster_live_new(int w, int h);
void remaster_live_free(remaster_live *r);

/* Watch the entries for a VGAME loaded at load_seg: appends to m->exec_hook and returns the index of the first. */
unsigned remaster_live_arm(remaster_live *r, machine_t *m, uint16_t load_seg);

/* A collector that gathers the model requests of a rerun copy (rerun.h): reset before the copy runs. After it the copy's
 * completed frame is the one remaster_live_composite and remaster_live_wide use. */
void remaster_live_far_instances(int enabled);
void remaster_live_copy_begin(remaster_live *r);
void remaster_live_set_deferred(remaster_live *r, int on);   /* a copy stages its frame; remaster_live_commit makes it the done frame (worker mode) */
void remaster_live_commit(remaster_live *r);
int remaster_live_end_hold(remaster_live *r);
int remaster_live_end_cut(remaster_live *r);   /* R167: the picture is presented and the game is about to change the view: the frame is whole, with or without a HUD pass */
unsigned long long remaster_live_done_fingerprint(const remaster_live *r);   /* F117_COPY_FP */
void remaster_live_done_dump(const remaster_live *r, FILE *f);               /* F117_COPY_DUMP */

/* The machine reached exec_hook[base + k]; k counts from the first entry armed here. Always returns 0 (never takes a
 * call). */
int remaster_live_exec(remaster_live *r, machine_t *m, unsigned k);
/* R153: called as a model of the right display's camera picture is placed (120A:0317): what rounding took from the place is put back. */
void remaster_live_mfd_pose(remaster_live *r, machine_t *m);
void remaster_live_model_step(remaster_live *r, machine_t *m);   /* R192: a copy is at a model's corner (120A:06B5) or edge (120A:0A33) step */

/* While set (on the calling thread), remaster_live_compose reads colours from this 768-byte six-bit palette instead of the machine's: the composite can then
 * run on another thread than the machine's, with the palette of the frame it belongs to. NULL: the machine's. */
void remaster_live_set_palette(const uint8_t *dac);
void remaster_live_last_record(double *ms, double *records);   /* F117_SETUP_SLOW: the last scene recording on this thread: milliseconds, records */
void remaster_live_warmup(void);
void remaster_live_set_palette_thread(const uint8_t *dac);   /* this thread only (the pipeline's setup thread): its palette, ahead of the shared override */
void remaster_live_ignore_palette_override(int on);   /* this thread, a copy's, ignores the override the worker set */
/* The GPU compositor (gpu_compose.h), registered by the app: given a composite's raster calls and the replace step's inputs it writes the wide picture and returns 1, or
 * returns 0 and the CPU compositor is used. NULL: always the CPU. F117_GPU_COMPOSE_CHECK also runs the CPU compositor and compares. */
typedef int (*remaster_gpu_fn)(const gpu_compose_in *in, uint32_t *wide_out);
typedef int (*remaster_gpu_begin_fn)(const gpu_compose_in *in);
typedef int (*remaster_gpu_finish_fn)(const uint8_t *src, const uint8_t *tag, const uint8_t *dac, uint32_t *wide_out);
void remaster_live_set_gpu(remaster_gpu_fn run, remaster_gpu_begin_fn begin, remaster_gpu_finish_fn finish);
/* The size of the finished wide picture when it is not wide_w x 200 * n (0, 0: that): the GPU draws the scene at this size (gpu_compose_in.rw, rh), and a wide picture the CPU
 * compositor made is stretched to it. wide_out then holds w * h pixels, at least wide_w x 200 * n. */
void remaster_live_set_own_size(int w, int h);
/* A w x h picture stretched linearly to rw x rh (neither smaller), in place: the display's own stretch. */
void remaster_stretch(uint32_t *px, int w, int h, int rw, int rh);
/* Starts the GPU compositor on the scene before the game's own picture exists, so the two overlap; the next remaster_live_compose of this scene finishes it. 1 when started. */
int remaster_live_gpu_begin(remaster_live *r, const machine_t *m, int n, int wide_w);
/* The pipeline's form: the result is returned and r->gpu_begun is left alone (the compose of the previous picture, on another thread, reads it); remaster_live_set_gpu_begun sets it for the compose that follows. */
int remaster_live_gpu_begin_ex(remaster_live *r, const machine_t *m, int n, int wide_w, int late_palette);
void remaster_live_set_gpu_begun(remaster_live *r, int begun);
/* Terrain dots: how many coarser levels beyond its own ring an object's dark dots are drawn (0 the original's reach .. 3 the whole map). */
/* The Macintosh graphics (R144): the copies' scenes are seen through the Macintosh's camera and composed without the game's picture (its cockpit, head-up display and
 * text), for the Macintosh's to be laid over them. done_mac: the frame a compose would use is such a one; whole_is: is this the (empty) picture under such a scene. The
 * colours are 0xFFRRGGBB: the Macintosh's 50h to 5Fh, for its smoke and blasts, the tracers' two, 4Bh and 3Ch, and the fires', 0Fh. */
void remaster_live_set_mac_camera(int on);
int remaster_live_done_mac(const remaster_live *r);
void remaster_live_set_mac_colours(const uint32_t c[19]);
int remaster_live_whole_is(const uint8_t *src);
void remaster_live_set_dot_levels(int levels);
void remaster_live_set_far_light_size(int perspective);   /* Far light size (R35): 0 Original, 1 Perspective */
int remaster_live_far_light_size(void);                     /* the setting in force: 1 Perspective, 0 Original */
/* A static terrain object drawn without the game's placement (rerun.h, rerun_native): 1 when drawn, 0 when no template of its model exists yet
 * for this frame's camera (the caller lets the copy place it, which makes one). F117_NATIVE_CHECK=1 compares each with the game's own. */
struct rerun_native_s;
int remaster_live_native(remaster_live *r, machine_t *m, const void *spec);
void remaster_live_placement_return(remaster_live *r, machine_t *m, int returned);
/* The far scenery's native placements on helper threads (rerun_collector.native_batch / native_commit); spec is an array of rerun_native. */
int remaster_live_native_batch(remaster_live *r, machine_t *m, const void *spec, const unsigned char *elig, size_t n, unsigned char *took);
int remaster_live_native_rebatch(remaster_live *r, machine_t *m, const void *spec, const unsigned char *elig, size_t n, unsigned char *took);   /* rerun_collector.native_rebatch */
/* R101 step 4: work for the calling thread's share of the next native batch, done before it takes picks (the far scenery's sort, overlapped with the
 * helpers' placing); one-shot. Then the batch's results reordered so that pick k's are what pick perm[k]'s were. */
void remaster_live_batch_first(void (*fn)(void *), void *arg);
int  remaster_live_native_permute(const uint32_t *perm, size_t n);
void remaster_live_native_commit(remaster_live *r, machine_t *m, size_t k);
void remaster_live_native_commit_range(remaster_live *r, machine_t *m, size_t k0, size_t k1);   /* picks k0 .. k1 - 1 at once, the same frame as one commit after another */
/* A flat dot the copy's game dropped outside the 4:3 window (rerun_collector.overlay_dot): one game pixel at that screen position (a square polygon),
   just beyond the near plane so it draws over the scene as the game's flat dot does. x, y in the game's 320 x 200 pixels (the pixel's corner). */
void remaster_live_overlay_dot(remaster_live *r, double x, double y, unsigned colour_word);
/* A w x h block of the game's pixels (a square polygon), the same way; clip_rows keeps only the rows inside the game's 3D clip window (r->window). */
void remaster_live_overlay_rect(remaster_live *r, double x, double y, double w, double h, unsigned colour_word, int clip_rows, int layer);
void remaster_live_place(char what, unsigned id, double x, double y, double size);   /* F117_SCENE_MOTION_LOG: an overlay's place, "o WHAT ID X Y SIZE" */
int remaster_live_places_wanted(void);
void remaster_live_far_air_dot(remaster_live *r, double x, double y, double size, int depth, unsigned unit, unsigned colour_word);
/* A line primitive of one game pixel's width between two points of the game's 320 x 200 screen, in front of the scene. */
void remaster_live_overlay_line(remaster_live *r, double x0, double y0, double x1, double y1, unsigned colour_word);

/* Compose the game's own fine picture (--present rerun; n times finer: 320n x 200n palette indices in src, the origin tag of
 * each pixel in tag when F117_PRESENT_DIAG is on, dac the six-bit palette) with the last completed frame's Remastered
 * 3D view: pixels that picture has for the 3D view are replaced by the nearest palette entry to the
 * Remastered colour; the HUD strokes (state-driven, on the fine grid), text, sprites and the cockpit art stay. dst
 * receives the result (same size; src is untouched). Returns 1 when anything was replaced. */
int remaster_live_composite(remaster_live *r, const machine_t *m, int n, const uint8_t *src, const uint8_t *tag,
                            const uint8_t *dac, uint8_t *dst, uint32_t *rgb, uint8_t *mask);
/* rgb and mask (320n x 200n, may be NULL) receive the true colour of every replaced pixel and a 1 in mask for it; the
 * display shows those instead of the palette entry of dst, which is how a smooth gradient avoids the palette's steps. */

#define REMASTER_PARTS 16

/* Let the composite share a picture's rows among workers: run(fn, arg, parts) must call fn(arg, 0) to fn(arg, parts - 1), in any
 * order or at once, and return when all are done. Without it (or parts 1) everything runs on the calling thread. */
void remaster_live_set_parallel(void (*run)(void (*fn)(void *, int), void *arg, int parts), int parts);

/* The composite, and with wide_w > 320n the widescreen picture too (the fit rule, docs/remastered-design.md): the world is drawn once
 * across a canvas wide_w pixels wide and 200n tall at the game's own projection scale, with its origin shifted to keep the crosshair at
 * the centre; the bands run off every side and nothing is cut at the clip window. The game's own picture is laid in the middle at its own
 * size (Remastered's pixel where it replaced one, the original's elsewhere), so the HUD and cockpit are uncropped. wide_out is wide_w x
 * 200n, 0xAARRGGBB; it needs rgb and mask (the composite's own outputs). wide_w 0: the plain composite. */
int remaster_live_compose(remaster_live *r, const machine_t *m, int n, const uint8_t *src, const uint8_t *tag,
                          const uint8_t *dac, uint8_t *dst, uint32_t *rgb, uint8_t *mask, int wide_w, uint32_t *wide_out);

/* Primitives collected for the frame being drawn, and frames completed. */
size_t remaster_live_prims(const remaster_live *r);
size_t remaster_live_done_prims(const remaster_live *r);      /* the last completed frame's */
/* Piece 2 (docs/gpu-compositor.md): a deep copy of the last completed frame's primitives and origin, and the check that blends two such frames (the game's copy at t = 0 and t = 1)
 * at t and compares the result with the copy's own frame at t: the screen-space error of the blended vertices. */
typedef struct remaster_frame_copy remaster_frame_copy;
remaster_frame_copy *remaster_frame_copy_new(void);
void remaster_frame_copy_free(remaster_frame_copy *c);
int remaster_live_done_clone(const remaster_live *r, remaster_frame_copy *out);
/* The same without the copy: the done frame's buffer is swapped into `out` (for an instance only the caller reads). */
int remaster_live_done_take(remaster_live *r, remaster_frame_copy *out);
/* Part B Stage 2 (F117_STAGE2): the pairing of two step scenes' primitives (made once per interval) and the scene of a picture at t between them, staged in a deferred-mode instance
 * (remaster_live_commit makes it the done frame). 0: not made. */
typedef struct remaster_stage2_pairs remaster_stage2_pairs;
remaster_stage2_pairs *remaster_stage2_pairs_new(void);
void remaster_stage2_pairs_free(remaster_stage2_pairs *p);
int remaster_stage2_pair(remaster_stage2_pairs *p, const remaster_frame_copy *a, const remaster_frame_copy *b);
/* The host's helper threads for the blend (the same signature as rerun_set_parallel's); parts threads including the caller. */
void remaster_live_set_stage2_parallel(void (*run)(void (*)(void *, int), void *, int), int parts);
void remaster_live_set_batch_parts(int parts);    /* the far scenery's native batch: parts of the copy's pool (up to 16) */
void remaster_live_set_blend_parallel(void (*run)(void (*)(void *, int), void *, int));
/* The pairing's own helper pool (not the copy's, which the main thread's blend shares): run(fn, arg, parts) runs fn(arg, 0..parts-1), parts at most 8. */
void remaster_live_set_stage2_pair_parallel(void (*run)(void (*)(void *, int), void *, int), int parts);
int remaster_live_stage2_blend(remaster_live *r, const remaster_frame_copy *a, const remaster_frame_copy *b, const remaster_stage2_pairs *pairs, double t,
                               const rerun_forward_view *view, interp_marker_view *marker_view);
unsigned remaster_stage2_projectile_slots(const remaster_frame_copy *a, const remaster_frame_copy *b,
                                          const machine_t *live);
int remaster_stage2_add_projectiles(remaster_live *r, const remaster_live *projectiles, unsigned slots);
void remaster_blend_report(const remaster_frame_copy *a, const remaster_frame_copy *b, const remaster_frame_copy *at, double t);
void remaster_stage2_truth_report(const remaster_frame_copy *a, const remaster_frame_copy *b, const remaster_frame_copy *at, double t);   /* F117_STAGE2_TRUTH=1 with F117_BLEND_CHECK */
/* The same on pictures: the copy's scene at t against the scene built from the blend, each drawn by the CPU scene renderer into a canvas tw wide. */
size_t remaster_frame_copy_prims(const remaster_frame_copy *c);
int remaster_live_ring_match(const remaster_frame_copy *c, int *which_similar, size_t *similar_prims);
void remaster_blend_picture_check(remaster_live *r, const machine_t *m, int n, int tw, const remaster_frame_copy *a, const remaster_frame_copy *b, double t);
unsigned remaster_live_frames(const remaster_live *r);

#endif
