/* rerun.h - in-between pictures drawn by the original itself (docs/presentation.md, "The current plan for 60+ fps").
 *
 * At each view composition (VGAME 0000:2F9D) the presentation keeps a snapshot of the machine. A picture between two
 * logic frames is made by running a throwaway copy of the earlier snapshot, with the inputs the composition reads -
 * the aircraft's position and attitude, the computer-flown aircraft and the weapons in flight - moved the fraction t
 * of the way to the later snapshot's, and collecting the draw records the original makes from there to its present.
 * The copy never reaches the real machine: its CPU calls back into the copy, its hooks, log, input recorder and OPL
 * schedule are cleared, and the observer's pending state is saved and restored around it. It runs on the machine's
 * own thread (the observer and the recompiled-code runtime are process globals). */
#ifndef F117R_RERUN_H
#define F117R_RERUN_H

#include "machine.h"
#include "interp.h"

#include <stddef.h>
#include <stdint.h>

typedef struct {
    machine_t m;
    uint8_t  *mem;           /* MEM_SIZE bytes, or NULL */
    void     *fix_pending;   /* the fixes' host state at the same moment */
    int       valid;
    int       held;          /* drawfeed closed this presented frame during a blocking wait */
    struct { double dx, dy; uint16_t at; int steps; } slide;     /* the moving map on its way to a new centre (R170, rerun.c map_slide_take): what is left of it at step `at`, in map units; 0 steps: none */
} rerun_snap;

typedef struct {
    uint32_t eye[2];
    int16_t height, attitude[3];
} rerun_forward_view;

int rerun_forward_view_at(const rerun_snap *a, const rerun_snap *b, double t, rerun_forward_view *view);

/* The flight's data segment the fraction t of the way from a to b: seg holds a's 64 KB on entry. Any thread; no copy is run. */
void rerun_state_between(const rerun_snap *a, const rerun_snap *b, double t, uint8_t seg[0x10000]);
void rerun_stage_effects(machine_t *m);     /* diagnostic: F117_STAGE_PUFFS and F117_STAGE_BLAST put into a state */

void rerun_snap_take(rerun_snap *s, const machine_t *m);
void rerun_snap_free(rerun_snap *s);
void rerun_snap_swap(rerun_snap *a, rerun_snap *b);

/* A copy's records, from the composition's entry to the phase after the original's present (the frame's close). The
 * presentation's frames begin at a phase (VGAME 1450, inside the composition), so a frame's drawing is the records
 * from `first` on. */
typedef struct {
    int32_t    *vals;
    size_t      nvals, cvals;
    interp_rec *rec;
    int         nrec, crec;
    int         presented;    /* the copy reached graphics entry 44 */
    int         first;        /* the first record after the copy's first frame phase (VGAME 1450), or -1 */
    int         slide;        /* the copy shows the moving map on its way to a new centre: its marks stand slide_px, slide_py further, in 1/65536 of an old pixel */
    int32_t     slide_px, slide_py;
    uint64_t    insn;         /* instructions the copy ran */
    uint64_t    checks, changed, blocked; /* cumulative isolation diagnostics */
} rerun_list;

void rerun_list_free(rerun_list *l);

/* Run a copy of a with its inputs moved the fraction t (0..1) towards b (b NULL or t 0: unchanged), and collect its
 * records into out. Returns 1 when the copy presented and its frame closed. Call only on the thread that runs the machine. */
/* The Far object order (Video settings): 0 exact, the game-order qsort of the far-scenery picks; 1 fast, a radix sort 0.65 ms cheaper that orders objects tied on distance by their listing order. */
void rerun_set_pick_order(int fast);
/* A thread pool for the far scenery's choosing (a pool of its own: the composite's runs at the same time); parts threads including the caller. */
void rerun_set_parallel(void (*run)(void (*fn)(void *, int), void *arg, int parts), int parts);
int rerun_why_model(unsigned model);   /* diagnostic: F117_FAR_WHY lists the model */
int rerun_draw(const rerun_snap *a, const rerun_snap *b, double t, rerun_list *out, int check);
/* The same copy in slices (Part B, Stage 2): rerun_begin does the setup and takes everything it needs from the snapshots (they may be released after it returns); rerun_step runs the copy
 * for about budget_ns of wall time and returns 0 while it is unfinished (the real observer is in place between calls), 1 when it has finished; rerun_job_ok tells whether the list is good.
 * One copy at a time, on the machine's thread, as rerun_draw. */
int rerun_begin(const rerun_snap *a, const rerun_snap *b, double t, rerun_list *out, int check);
int rerun_step(uint64_t budget_ns);
int rerun_job_ok(void);
/* The Stage 2 scene copy's step: rerun_step, or with F117_COPY_THREAD=1 the whole job on a thread of its own (poll: 0 running, 1 finished; budget ~0 waits). The thread runs `init` once first. */
int rerun_step_scene(uint64_t budget_ns);
void rerun_set_thread_init(void (*fn)(void));

/* Run the forward view's moving-object pass for the selected projectile
 * slots on a separate render copy. The collector receives only that pass. */
enum { RERUN_PROJECTILE_COUNT = 12 };
typedef struct {
    uint16_t model, ring, world[3];
} rerun_projectile_key;
rerun_projectile_key rerun_projectile_read(const uint8_t *mem, uint16_t ds, unsigned slot);
unsigned rerun_hit_projectiles(const machine_t *live);
struct remaster_live;
int rerun_draw_projectiles(const rerun_snap *a, const rerun_snap *b, double t,
                           const rerun_snap *pose_a, const rerun_snap *pose_b, double pose_t,
                           unsigned slots, struct remaster_live *scene);

/* An optional collector for the copies (Remastered's, docs/remastered-design.md "Plan: Remastered from the rerun copy"): a
 * copy runs with its host hooks cleared, so its execution hooks (the snapshot keeps machine_t.exec_hook) reach nobody. With a
 * collector set, each copy gets hooks.exec = exec (and hooks.user = user), and begin(user) is called just before the copy
 * runs and end(user) just after, whether or not it finished. The collector sees the copy's machine, never the real one. */
/* One static terrain object drawn natively (docs/scenery-distance.md, "Native far scenery"): the copy's own placement is skipped and the renderer
 * builds the pose from a template, patching only what depends on the object's place. pos is model_draw's position words (x, the height, minus y;
 * camera-relative, in the level's units), bank and model are what E2B6 hands over, darken is DS:48C4 as the game's detail-level routine gives it,
 * level is the ring scale (1..4) it is drawn in, shrink the bits (2 per ring) its own ring's units are finer than that, and eye the three world
 * longs of the viewpoint (for the ring-rounding correction). */
typedef struct {
    uint16_t bank, model;
    int16_t  pos[3];
    int16_t  eye_height;   /* origin subtracted from z, rounded and clamped in the drawn level */
    uint8_t  darken;
    uint8_t  darken_game;   /* the darken the game's own placement sets (by the drawn level's depth, before R47): objects of several parts, which the game always placed, keep it */
    int      level, shrink;
    uint32_t eye[3];
    double   eye_frac[3];   /* R108: the eye's part of a unit the copy's nudge rounded away (rerun_eye_frac) */
    int32_t  world[3];   /* the object's own world position (far_inst x, y, z), for the exact-placement check (F117_FAR_EXACT_LOG, R62) */
} rerun_native;

typedef struct {
    void (*begin)(void *user);
    int  (*exec)(void *user, machine_t *m, unsigned index);
    void (*end)(void *user);
    void *user;
    int  (*native)(void *user, machine_t *m, const rerun_native *n);   /* 1: drawn; 0: no template yet, the copy places it itself */
    void (*placement_return)(void *user, machine_t *m, int returned);
    /* Far scenery on helper threads (F117_FAR_PAR): native_batch builds the native placements of the picks flagged in elig (spec[k], k < n) at once, each in its own private
     * frame, and sets took[k] for those it made exactly as native would; native_commit(k) then appends pick k's primitives to the copy's frame, in pick order, as native would have.
     * Picks not taken go the serial way. Returns 0 when it did not run (nothing taken). */
    int  (*native_batch)(void *user, machine_t *m, const rerun_native *spec, const unsigned char *elig, size_t n, unsigned char *took);
    void (*native_commit)(void *user, machine_t *m, size_t k);
    /* A dot the game draws flat at a screen position (x, y in its 320 x 200 pixels, unclamped) that its own cull dropped because it lies outside the
     * 4:3 window, but which the wide picture shows (R41/R42): the renderer draws it in the margins. colour_word as a model's (FFxxh: palette pixel xx). */
    void (*overlay_dot)(void *user, double x, double y, unsigned colour_word);
    /* The same for a w x h block of the game's pixels at (x, y) (a run of a scaled sprite the game drew clipped at the 4:3 window's edge or dropped); clip_rows non-zero keeps
     * only the rows inside the game's 3D clip window, as the sprite blitter's own clip does. */
    void (*overlay_rect)(void *user, double x, double y, double w, double h, unsigned colour_word, int clip_rows, int layer);   /* colour_word bits 16..23: an opacity (R113), 0 solid */
    /* A one-game-pixel-wide line from (x0, y0) to (x1, y1) in the game's pixels (a gun tracer the game skipped because an end is off its screen).
     * colour_word bit 16: a head-up display's symbol, in front of every face; bits 17..31: its width in 1024ths of a game pixel (R174, REMASTER_THICK_ONE), 0 a whole one. */
    void (*overlay_line)(void *user, double x0, double y0, double x1, double y1, unsigned colour_word);
    /* The overlays' layers, in the order the original draws the flat things (later on top): 3 far dots (moving-objects pass, 983E), 2 smoke puffs (deferred, drawn by the compose walk D87C
     * after them), 1 tracers and 0 the blast (the display pass 9EFA, the last thing the frame draws; tracers before the blast). Each layer sits at its own depth, 0.2 percent apart, so a
     * tie cannot reorder them. */
    /* native_commit for the picks k0 .. k1 - 1 (all of them taken by native_batch, no other pick between them), at once: the same frame as the one-at-a-time commits, with the
     * copying done on the helper threads. NULL: the host has none. */
    void (*native_commit_range)(void *user, machine_t *m, size_t k0, size_t k1);
    void (*far_air_dot)(void *user, double x, double y, double size, int depth, unsigned unit, unsigned colour_word);
    /* native_batch again for the picks flagged in elig only, after the game has placed a pick itself (which can refresh that model's template, so that picks the first batch declined as
     * stale can now be made exactly as native would): the picks not flagged keep their results. NULL: the host has none. */
    int  (*native_rebatch)(void *user, machine_t *m, const rerun_native *spec, const unsigned char *elig, size_t n, unsigned char *took);
    int (*end_hold)(void *user);  /* finish an already drawn main view without starting another */
    int (*end_cut)(void *user);   /* R167: as end_hold, after the present, before the game changes the view or a display */
    void (*place)(void *user, char what, unsigned id, double x, double y, double size);   /* diagnostic (F117_SCENE_MOTION_LOG): where an overlay is drawn, in the game's pixels. NULL: not wanted */
    void (*mfd_pose)(void *user, machine_t *m);   /* R153: a model of the right display's picture has its place ready (120A:0317). NULL: the host leaves it as the game rounded it */
    void (*model_step)(void *user, machine_t *m);   /* R192: a model's corner (120A:06B5) or edge (120A:0A33) step is about to run. NULL: they run */
} rerun_collector;
void rerun_set_collector(const rerun_collector *c);   /* NULL clears it */
int rerun_clean_cuts(void);   /* a step that loads a new cockpit's picture gives whole pictures, never a half-drawn page (R167; Remastered only) */
/* The Macintosh's pictures of smoke (8) and blasts (16) instead of the game's in the copies' scenes, with its tracers' colours and
 * without the weapon box (its head-up display has one): NULL, the game's. px: w x h colour numbers, 0 where one sees through. x, y: from
 * the point to the picture's corner, and dw, dh: its size, all four in the game's pixels for an effect one game pixel across. */
typedef struct { int w, h; double x, y, dw, dh; const uint8_t *px; } rerun_picture;
typedef struct { rerun_picture smoke[8], blast[16]; } rerun_pictures;
void rerun_set_pictures(const rerun_pictures *p);
/* The copies' view widened to this percent (100 = the game's own): the cull's side planes only, in the copy only. */
void rerun_set_wide(int percent);
/* The extra terrain walks' reach in world units (0 turns them off; the 16-bit limit of the guest's cell offsets caps every ring, whatever is asked). */
void rerun_set_distance(int units);
/* Nonzero while the copy runs any extra terrain walk (not the game's own): the renderer takes those models from their geometry, so the copy skips the game's own face drawing for them. */
int rerun_extra_active(void);
void rerun_flush_overlays(const machine_t *m);   /* m: the machine whose frame is flushing (only its own dots); NULL: all */   /* adds the far overlays kept since the frame's start (rerun.c) */
/* F117_PROFILE: stamp a named moment of the copy being run (its instruction count and the wall clock); the collector calls it at the frame's own landmarks. */
void rerun_prof_mark(int label);
/* The scale difference, in bits (2 per ring), between the unit the object being placed is drawn in and its own ring's: the renderer shrinks its model by that much. */
int rerun_scale_shift(void);
void rerun_eye_frac(double frac[3]);   /* R108: this copy's camera, exact less written: x, y as the walk counts it ([C056], [B77E]), height (zero when not moved) */
int rerun_mfd_exact(void);
void rerun_mfd_frac(double frac[3]);   /* R153: the same for the camera of the right display's picture */
double rerun_mfd_reach(void);          /* that camera's exact distance to its target in map units; negative when it is not known */
void rerun_copy_place(unsigned long long *clock, double *t);   /* the copy being made: its step's clock and its place between the two steps */
void rerun_model_frac(const machine_t *m, unsigned ret, unsigned bp, double f[3]);   /* R152: the same for a model BB0D places (ret: who called it, bp: its frame) */
int rerun_air_swap(void);       /* F117_AIR_SWAP: an aircraft the loop draws as a model is a dot until its model is big enough to see (R102); 0 off */
int rerun_air_hold_take(int *id, int *unit);  /* the aircraft model just chosen by the loop: its depth (z', the units of the game's [DEBE] << 3); *id its held dot (0 none), *unit its unit. Clears them */
void rerun_air_hold_cancel(int id);   /* the model is big enough: its held dot is not drawn */
void rerun_air_hold_centre(int id, double x, double y);   /* the model's drawn centre, game pixels: the held dot glides onto it */
int rerun_air_hold_would_cull(int id, machine_t *m);   /* the model was drawn only because the copy lifted the far limits (R102): not to be shown */
void rerun_main_view(const machine_t *m);          /* the view's picture begins: its matrix is kept for the far dots, which are drawn later */
void rerun_air_held_release(const machine_t *m);   /* the HUD pass: held dots not cancelled become far dots (call before rerun_flush_overlays) */
int rerun_river_hidden(const machine_t *m, uint16_t ds);      /* D227: is the terrain piece being placed a river's straight stand-in where the river itself is drawn? */
int rerun_far_darken(void);   /* while the copy's far scenery has the game place a pick: that pick's darkening byte by its true depth (R47); else -1 */

/* R61: identify a HUD marker line from the original clipping call's stack.
 * Returns its B5DC caller, or zero for unrelated/fixed HUD geometry.
 * raw receives the unclipped endpoints, clipret the clipping call's return. */
unsigned rerun_hud_line_source(const machine_t *m, int raw[4], unsigned *clipret);
void rerun_mfd_puff(const machine_t *m, double offset[3]);  /* R170: a puff of smoke is being placed for the right display: its own part of a unit is added */
int rerun_hud_markers_precise(void);
void rerun_hud_marker_view(const machine_t *m); /* read-only 1450 watch, after scene-camera setup */
void rerun_hud_marker_project(const machine_t *m); /* read-only live B5DC watch */
/* Extend a seven-value N line without changing its coarse replay. Fields:
 * 7 source, 8/9 projected centre in 16.16, 10/11 original integer centre,
 * 12..15 original unclipped endpoints, 16 compact bit 0 / in-front bit 1 /
 * caller-specific target index plus one above bit 1 (zero when unknown).
 * 17..19 hold the guest projection point in scene units, 20..23 what a mark that
 * grows adds to its four endpoint words between two steps, in 16.16 (R170).
 * Live and speculative projection contexts remain separate across slices. */
int rerun_hud_marker_record(const machine_t *m, const int32_t line[7], int32_t out[INTERP_MARKER_WORDS]);

/* A message the drawing code may print in the middle of a flight: to `rerun_note_to` when the host set it (a thread of its own writes it,
 * so a slow disk does not hold up the picture, R101), else to stderr. */
extern void (*rerun_note_to)(const char *text);
void rerun_note(const char *fmt, ...);

#endif
