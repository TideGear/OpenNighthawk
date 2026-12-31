/* drawfeed.h - the live path's first part (docs/presentation.md): the
 * observer's records handed to the host in memory, a logic frame at a time,
 * and the Stage 1 replay (drawlist.h) run on them as they arrive.
 *
 * A logic frame is the phases (game_draw calls) from one step's picture to
 * the next: it closes at the first phase after one that presented the work
 * page (graphics entry 44), as tools/interp_frame.py groups them. Closed
 * frames wait in a ring until the host takes them. The feed is an observer
 * (observe.h) and only reads: it asks the original for nothing but the
 * records and, once, the pages to seed a replay with, and at each frame's
 * close it copies the display as it stands, so the replay can be checked. */
#ifndef F117R_DRAWFEED_H
#define F117R_DRAWFEED_H

#include <stdio.h>
#include "observe.h"
#include "drawlist.h"
#include "interp.h"
#include "hires.h"
#include "present.h"
#include "rerun.h"
#include "map_marks.h"

#include <stddef.h>
#include <stdint.h>

#define DRAWFEED_FRAMES 8         /* ring slots: the frame being collected and up to 7 closed */

typedef struct {
    uint64_t seq;                 /* frames closed before this one */
    uint64_t start, end;          /* the clock at its first phase, and at the phase that closed it */
    int      phases;
    int      seeded;              /* it holds page dumps ('Z', 'Y', 'J') */
    int32_t *rec;                 /* each record: kind, n, the clock's low and high words, n values */
    size_t   len, cap;
    uint8_t  display[64000];      /* A000 at the close: what the replay must equal */
    /* rerun (rerun.h): the machine at the view composition that draws this frame (entered just before its first
     * phase, so at the end of the frame before) */
    rerun_snap snap;
    int      have_compose;
    int      map_only;            /* R172: so far it holds nothing but the game drawing its moving map again (Remastered): the view's composition is still to come */
    int      map_first;           /* R172: ... and came: the view's scene is its second phase */
} drawfeed_frame;

typedef struct {
    f117_observer  obs;           /* observe_set(&feed->obs) */
    const uint8_t *mem;           /* guest memory, read at each frame's close */
    map_marks      marks;         /* the cockpit map's moving marks */
    const machine_t *marker_machine; /* read only on the observer thread, for R61 line provenance */
    drawfeed_frame frame[DRAWFEED_FRAMES];
    unsigned       head, count;   /* the oldest closed frame and how many are closed */
    unsigned       open;          /* the open frame's slot, always (head + count) % DRAWFEED_FRAMES; kept apart so the observer reads it while the collector thread pops */
    int            presented;     /* the frame being collected has presented */
    int            just_flushed;  /* R53: open frame was closed early during a blocking stall; allow next on_compose */
    uint64_t       presented_at;  /* clock of the last D 44 present in the open frame */
    uint64_t       left_at;       /* clock at which the game itself put a whole picture on the display (the quit question), 0 from the next present on */
    int            want_seed;     /* dump the pages at the next phase */
    uint64_t       closed, dropped;
    int            rerun;         /* snapshot the machine at each frame's view composition */
    rerun_snap     next_snap;     /* taken at a composition after the open frame presented: it draws the next frame */
    int            have_next_snap;
    void          *lk;            /* the collector thread (drawlive_collector_start): guards the ring (head, count, closed, dropped) between the observer and the thread */
} drawfeed;

/* Set up (the observer included; install it with observe_set(&f->obs)). */
void drawfeed_init(drawfeed *f, const uint8_t *mem);
void drawfeed_free(drawfeed *f);

/* The oldest closed frame, or NULL; drawfeed_pop releases it. */
const drawfeed_frame *drawfeed_oldest(const drawfeed *f);
void drawfeed_pop(drawfeed *f);

/* Keep a snapshot of the machine at each frame's first view composition (rerun.h). */
void drawfeed_set_rerun(drawfeed *f);

/* Have the next phase bring the pages again. */
void drawfeed_reseed(drawfeed *f);

/* R53: close a presented open frame if the game has stalled past max_age
 * clocks without starting the next phase (e.g., blocking speech playback). */
int drawfeed_flush_stale(drawfeed *f, uint64_t icount, uint64_t max_age);

/* Walk a frame's records from *at (start at 0): 0 at the end. */
int drawfeed_next(const drawfeed_frame *fr, size_t *at, char *kind, uint64_t *icount, const int32_t **v, int *n);

/* A replayed frame kept for interpolation: its records, the replay as it
 * stood at its start, the picture it left, and how it pairs with the frame
 * before it. */
typedef struct {
    int32_t       *vals;
    size_t         nvals, cvals;
    interp_rec    *rec;
    int            nrec, crec;
    int            mark_rec[2];   /* last copied map and live warning records, or -1 */
    interp_frame  *parsed;
    drawlist       start;
    hires         *start_hires;   /* the sub-pixel builder at its start (with a scale) */
    drawlist       prehud;        /* F117_PREHUD: the replay as it stood when the frame's HUD pass began (its first 'h' record): a picture redraws only the records from there */
    hires         *prehud_hires;
    int            have_prehud;
    int            prehud_from;   /* the parsed record index the snapshot was taken at (a library line before 'h', or 'h') */
    uint64_t       gen;           /* step A: a number no other publication of this slot shares */
    uint8_t        picture[64000];
    uint8_t       *picture_hi;    /* and the fine picture it left */
    uint8_t       *picture_tag;   /* that picture's origin plane (diagtag.h), or NULL */
    sky_bands      sky;           /* and its sky and ground stripes */
    uint64_t       seq, end;
    int            map_first;     /* R172: the game drew its moving map again in this step, before the view */
    int            ok;            /* exact, and no page dump inside */
    interp_pairing *pair;         /* this step paired with the one before it, or NULL */
    rerun_snap     snap;          /* rerun: the machine at the view composition that draws the step */
    int            have_compose;
    int            state;         /* DRAWLIVE_FREE, _STAGED (collected, not yet shown) or _PUBLISHED */
} drawlive_step;

#define DRAWLIVE_POOL 9           /* steps: two published (three in rerun), one released late (defer_release), the rest collected and waiting */
#define DRAWLIVE_QUEUE 16
enum { DRAWLIVE_FREE, DRAWLIVE_STAGED, DRAWLIVE_PUBLISHED };

/* What drawlive_plan_interp decides to show. */
enum { PLAN_NONE, PLAN_REPLAY, PLAN_OLDER, PLAN_NEWER, PLAN_BETWEEN };
typedef struct {
    int      kind;
    double   t;                   /* PLAN_BETWEEN: where between the two steps */
    int      extrapolate;
    uint64_t older, newer;        /* the steps the picture comes from (a log's columns) */
    double   t_shown;
    int      rerun_ready;         /* rerun: drawlive_prepare_rerun has the copy's records for this plan */
    int      rerun_inline;        /* rerun: the render may run the copy itself (it is on the machine's thread) */
    int      stage2;              /* Part B Stage 2: the scene is a blend of two step scenes (staged by the host), the picture layer is the nearer step's own: no copy */
    interp_marker_view marker_view; /* camera selected by the scene blend for this picture */
    int      sa, sb;              /* the published steps (indexes) the picture is drawn between: always set by drawlive_plan_interp (the ring's own older and newer, or the smoothed clock's pair), else -1 */
    const uint8_t *picture, *picture_hi, *picture_tag;   /* the replayed picture the ring showed when the plan was made, for a PLAN_REPLAY or a fallback: the worker reads these, not the live ring */
} drawlive_plan;

/* The replay of the feed, a frame at a time: the picture it leaves on the
 * display, and how it compared with the display at each frame's close. With
 * interp set, the last two frames are kept and paired (interp.h), and the
 * picture at a moment between two closes is the in-between frame.
 *
 * Two threads may share it: the owner calls drawlive_collect, which only
 * touches the replay and the free steps, while another thread draws from the
 * published steps with drawlive_render. drawlive_publish changes what is
 * published and must not overlap a render. */
typedef struct {
    drawlist list;
    uint64_t next_seq;
    drawlist pending_start;        /* start of the frame currently being collected */
    hires *pending_hires;
    drawlist pending_prehud;       /* the same for the frame being collected */
    hires *pending_prehud_hires;
    int pending_prehud_have, prehud_on, pending_prehud_building, pending_prehud_from, pending_ord;   /* R54: the snapshot list is being fed; the parsed record index it stops at; the record ordinal */
    size_t *held_at; int *held_ord, nheld, cheld;   /* R54: the run of light records not yet fed to the snapshot list (positions in the frame's records) */
    uint64_t pending_seq;
    size_t pending_at;
    int pending_active, pending_phases;
    int      shown;               /* picture holds a replayed frame */
    const uint8_t *picture;       /* the newest published step's picture */
    uint8_t  blank[64000];        /* what picture holds before any step is published */
    uint64_t picture_seq, picture_end;
    uint64_t frames, exact, inexact, unseeded;
    /* interpolation */
    int            interp, check;  /* check: draw each pair a hair from each end and compare */
    drawlive_step  step[DRAWLIVE_POOL];
    int            ia, ib;         /* the published older and newer steps, -1 none */
    int            defer_release;  /* worker mode: drawlive_publish queues the oldest step's release (a job may still draw from it); drawlive_release_pending frees them */
    int            release_q[DRAWLIVE_POOL], nrelease;
    /* the smoothed playback clock (rerun): three steps are published (ia, im, ib, oldest first) and the picture is
     * drawn at a playback position, in steps, advanced by the machine's clock over a smoothed step duration and held
     * about one step behind the newest, so an uneven step never freezes or skips it (docs/presentation.md, "The step
     * clock"). It costs about a third of a step more picture age than showing each step as soon as it closes. */
    int            smooth, im;
    double         play_pos, ema;
    double         ema_alpha, pull_in;   /* clock tuning: weight of a new step duration, pull towards one step behind */
    double         extra_delay;          /* Part B Stage 2: steps the smoothed playback position is held further behind (F117_STAGE2_DELAY, default 0.75 with F117_STAGE2): the step's own scene is ready before its pictures are drawn, so no picture is extrapolated; at most 1 */
    uint64_t       play_icount, last_end;
    int            newest;         /* the last step kept, staged or published, -1 none */
    int            queue[DRAWLIVE_QUEUE]; /* collected steps (their index) and exact-frame failures (-1), in order */
    int            nqueue;
    interp_list    ilist;
    drawlist       scratch;
    uint64_t       pairs, pairs_exact, pairs_inexact, inbetweens;
    uint64_t       istats[IS_COUNT];  /* what the in-between frames shown moved and held (interp.h) */
    int            extrapolate;    /* the picture's age: 0 a step behind (interpolate), 1 none (extrapolate) */
    /* a picture scale times finer (Stage 2, hires.h); 0 none */
    int            scale;
    hires          *hr, *scratch_hr;
    const uint8_t *picture_hi;     /* the newest published step's fine picture */
    uint8_t       *inter_hi;       /* an in-between frame's */
    const uint8_t *shown_hi;       /* what the last render put in place of the scan, or NULL */
    const uint64_t *left_at;       /* the feed's left_at, set by the host: while it is not 0 the game shows a picture of its own (R147) */
    int            shown_copy;     /* the last render's picture is a rerun copy's (the collector's frame belongs to it) */
    /* diagnostic (F117_PRESENT_DIAG, diagtag.h): the origin plane of what was shown, or NULL, and
     * what the last render showed (a PLAN_ kind, t, the logic frames it drew from) */
    const uint8_t *picture_tag, *shown_tag;
    uint8_t       *inter_tag;
    int            diag_kind;
    double         diag_t;
    uint64_t       diag_older, diag_newer;
    uint64_t       fine_flat, fine_agree, fine_restored;
    /* Step A (F117_STEPA, with F117_PREHUD): the 2D layer before the HUD pass is the step's, drawn once; a picture restores, redraws, guards and uploads only
     * the coarse rows its HUD pass changed (docs/goal.md, handoff 26 Nov). sa_key names the step whose snapshot scratch and inter_hi hold outside those rows. */
    int            stepa, stepa_check, gpu_hud;
    int            prehud_auto, pre_hold, pre_n;   /* F117_PREHUD=auto: PREHUD only while the 2D layer is expensive (the controller in drawfeed.c) */
    double         pre_ema;
    drawlist_stroke_sink sink;     /* F117_GPU_HUD: the shown picture's HUD strokes, which the GPU draws (gpu_compose_set_strokes); shown_strokes 0 when none */
    int            shown_strokes;
    uint64_t       gen_next, sa_key, sa_ikey, sa_key_in, sa_ikey_in;   /* _in: as the last render left them (a render by another path leaves 0) */
    int            sa_y0[DRAWLIST_PAGES], sa_y1[DRAWLIST_PAGES], sa_iy0, sa_iy1;
    uint64_t       shown_key;      /* the shown fine picture equals the step's base (key) outside fine rows [shown_y0, shown_y1); 0: no such promise */
    int            shown_y0, shown_y1;
    uint64_t       sa_pictures, sa_rows, sa_full, sa_checked, sa_mismatch;
    /* rerun (rerun.h): in-between pictures drawn by the original on a copy of the machine */
    int            rerun;
    rerun_list     rlist;         /* the copy being made writes here */
    rerun_list     rlist_scene;   /* Part B Stage 2: the records of a step's scene copy (not drawn from: the picture layer is the step's own) */
    rerun_list     rlist_job;     /* the records the worker draws from: the copy's list is swapped in when the job is handed over (drawlive_prepare_rerun), so a later copy never overwrites it */
    interp_rec    *splice;
    int            nsplice, csplice;
    uint64_t       rerun_drawn, rerun_fell_back, rerun_t0_exact, rerun_t0_inexact, rerun_insn;
    /* the collector thread (drawlive_collector_start): replays and closes the frames the observer has closed, off the machine's thread */
    void          *lk, *cv, *thread;   /* lk guards the step states, the queue and newest between the thread and publish/release; cv wakes either side */
    int            hrun, hbusy, hblocked, hsync;
    drawfeed      *hfeed;
    drawfeed_frame hwork;              /* the frame the thread is closing (taken out of the ring so the observer never waits for it) */
} drawlive;

void drawlive_init(drawlive *r);

/* Draw a picture n times finer too (n >= 1): the model polygons refilled from
 * their vertices, the rest scaled; presented in place of the 320x200 one. */
void drawlive_set_scale(drawlive *r, int n);
void drawlive_set_line_width(drawlive *r, int width);

/* In-between pictures from the original's own drawing on a copy of the machine (rerun.h) instead of interpolated
 * draw lists; needs interp and a feed with drawfeed_set_rerun. Renders must then run on the machine's thread. */
void drawlive_set_rerun(drawlive *r);

/* Replay the records available, including the open frame, and stage every
 * closed frame the feed holds, releasing it. Open work never replaces the
 * last published picture. A frame that differs from the display at its close
 * is not shown, and the replay is seeded again; so is one after a frame the
 * ring dropped. Stops, leaving frames in the ring, while no step is free.
 * Returns the frames taken. */
int drawlive_collect(drawlive *r, drawfeed *f);

/* Make the staged frames the published ones, in order (the last two are kept,
 * paired). Frees the older steps; nothing may be rendering. */
void drawlive_publish(drawlive *r);
void drawlive_release_pending(drawlive *r);
void drawlive_release_pending_n(drawlive *r, int n);
unsigned long long drawlive_job_fingerprint(const drawlive *r);   /* F117_COPY_FP */
void drawlive_job_dump(const drawlive *r, FILE *f);               /* F117_COPY_DUMP */
void drawlive_commit_rerun(drawlive *r, const drawlive_plan *plan);   /* after drawlive_prepare_rerun, when no job draws from the job list */
void drawlive_commit_rerun_from(drawlive *r, const drawlive_plan *plan, rerun_list *src);

/* The collector thread (F117_COLLECT_THREAD=1, with the picture worker): the replay of each closed frame (about 3 to 5 ms of the machine
 * thread's step frame, the sub-pixel builder) and the close run on a helper thread. The host calls drawlive_collector_kick in place of
 * drawlive_collect, drawlive_publish and the release calls as before (they take the lock). sync: kick waits until every closed frame
 * has been taken (or the thread is blocked for a free step), so the results do not depend on timing (the replays and gates). */
typedef struct {                  /* the host's portable calls (SDL), so this library needs no SDL headers */
    void *(*mutex_new)(void);
    void  (*lock)(void *);
    void  (*unlock)(void *);
    void *(*cond_new)(void);
    void  (*wait)(void *cond, void *mutex, int ms);
    void  (*broadcast)(void *cond);
    void *(*spawn)(int (*fn)(void *), void *arg);
    void  (*join)(void *thread);
} drawlive_sync_ops;
int drawlive_collector_start(drawlive *r, drawfeed *f, int sync, const drawlive_sync_ops *ops);
void drawlive_collector_kick(drawlive *r, int wait);
void drawlive_collector_stop(drawlive *r);

/* drawlive_collect then drawlive_publish: the single-threaded form. */
int drawlive_update(drawlive *r, drawfeed *f);

/* The sky and ground stripes of the fine picture shown (shown_hi), or NULL. */
const sky_bands *drawlive_shown_sky(const drawlive *r);

/* The published older and newer steps, or NULL. */
void drawlive_steps(const drawlive *r, const drawlive_step **older, const drawlive_step **newer);

/* The replayed picture stands for the screen: a replayed frame is held, the
 * machine is in VGAME in mode 13h with the display at A000:0, and the last
 * frame closed less than a quarter second ago (a screen drawn without
 * game_draw shows the scanned picture after that). */
int drawlive_current(const drawlive *r, const machine_t *m);

/* Put the replayed picture in a captured frame (present.h) in place of the
 * scanned-out pixels, keeping its palette: 1 when it did. */
int drawlive_present(drawlive *r, const machine_t *m, present_frame *f);

/* With interp: the in-between picture at the machine's clock now, paced
 * against wall time independently of the game's faster mission clock,
 * between the two frames last closed: the older at the newer
 * one's close, the newer one a step later, so the picture is a step behind.
 * With extrapolate the newer is shown at its own close and the primitives move
 * on as they moved from the older (t from 1 to 2), so the picture has no age
 * added and is a prediction between closes. Falls back to drawlive_present
 * when no pair is held. With a scale, shown_hi is the fine picture shown. */
int drawlive_present_interp(drawlive *r, const machine_t *m, present_frame *f);

/* The same in two parts, so a worker thread can do the drawing. The plan is
 * cheap and reads only the published steps and the machine; icount is the
 * clock the picture is for (the machine's now, or a little later when the
 * picture will be shown a frame on). The render fills f->vram and shown_hi
 * and returns 1 when it put a picture there. A plan for another time or from
 * another publication must not be rendered. */
int drawlive_plan_interp(drawlive *r, const machine_t *m, const present_frame *f, uint64_t icount,
                         drawlive_plan *plan);
int drawlive_render(drawlive *r, const drawlive_plan *plan, present_frame *f);
/* Part B Stage 2: the scene of the newest step, a copy of the newest pair at t = 1 run in slices. begin: 1 started (the snapshots are no longer needed), 0 not started (no copy possible
 * now). step: 0 while running, 1 when finished; ok: the copy presented and closed its frame. The scene arrives in the collector of rerun_set_collector (the host's choice of instance). */
int drawlive_scene_begin(drawlive *r);
int drawlive_scene_step(drawlive *r, uint64_t budget_ns);
int drawlive_scene_ok(void);

/* rerun: run the copy of the machine a plan's in-between picture needs, on the machine's thread, so another thread
 * can then render the plan. A render never runs a copy unless the plan says it may (rerun_inline: the single-threaded
 * drawlive_present_interp); otherwise an unprepared plan is interpolated. */
void drawlive_prepare_rerun(drawlive *r, drawlive_plan *plan);
void drawlive_prepare_rerun_to(drawlive *r, drawlive_plan *plan, rerun_list *out);
int drawlive_stage2_view(const drawlive *r, const drawlive_plan *plan, rerun_forward_view *view);

#endif
