/* main.c - the game in a window: SDL3 video, input, audio and MIDI around
 * the emulated PC.
 *
 *   f117a [--data DIR] [--save DIR] [--engine recomp|interp] [--ips N] [--timing dosbox|386]
 *         [--scale N] [--fullscreen] [--no-aspect] [--midi N] [--log FILE]
 *         [--audio-queue-log FILE]
 *         [--audio-dump FILE] [--present scan|replay|interp|rerun] [--present-scale N]
 *         [--present-line-width N] [--present-age interp|extrapolate] [--present-log FILE] [--config FILE | --no-config]
 *
 * Every option can also be kept in f117a.ini beside the executable (or the
 * file --config names): see config.h. The command line overrides it.
 *
 * The machine runs on its own clock (instructions); this loop keeps that
 * clock level with the wall clock, hands it the keyboard, mouse and stick
 * between slices, plays the audio it produced and shows the last frame its
 * VGA scanned out. None of that changes what the program computes: the
 * same inputs at the same instruction counts give the same run.
 *
 * --present replay shows, in flight, the Stage 1 replay of the original's
 * draw records (src/present/drawfeed.h) in place of the scanned-out picture:
 * the same picture at 320x200, each logic frame from its close, and the
 * scanned one wherever the replay does not hold the screen. --present interp
 * shows the in-between frames of the last two logic frames (Stage 3) at the
 * display's own rate: each is drawn just before the frame is presented (with
 * vsync), at the machine's clock then, a logic step behind (--present-age
 * extrapolate: predicted past the newer one instead, no step behind).
 * --present-scale N draws the replayed picture N times finer (Stage 2): the
 * model polygons from their vertices, fine HUD strokes, pixel text/art. --present-log FILE
 * writes, for each frame presented, the host clock, the machine's clock, the
 * logic frames shown and t.
 *
 * Host keys (chosen not to collide with the game's own bindings):
 *   Alt+Enter          toggle fullscreen
 *   Ctrl+Alt+F12       quit
 *   Ctrl+Alt+P         pause / resume
 */
#include "machine.h"
#include "present.h"
#include "audio.h"
#include "midistream.h"
#include "settings.h"
#include "crt.h"
#include "colourblind.h"
#include "controls.h"
#include "joymap.h"
#include "ask.h"
#include "couch.h"
#include "hostfiles.h"
#include "runlog.h"
#include "remap.h"
#include "keyref.h"
#include "manualview.h"
#include "subtitles.h"
#include "macsound.h"
#include "maclook.h"
#include "sidecar.h"
#include "soundpolicy.h"
#include "remaster_live.h"
#include "cockpit_ext.h"
#include "palette_fade.h"
#include "mac_palette.h"
#include "tls.h"
#include "remaster_scene.h"
#include "gpu_compose.h"
#include "gpu_device.h"
#include "nocard.h"
#include "preload.h"
#include "font8x16.h"
#ifdef _WIN32
#include <process.h>
#else
#include <fcntl.h>
#include <spawn.h>
extern char **environ;
#endif
#include "recomp_rt.h"
#include "fixes.h"
#include "inputlog.h"
#include "keys.h"
#include "host_clock.h"
#include "runhealth.h"
#include "bgwrite.h"
#include "portable.h"
#include "sdlsync.h"
#include "rashader.h"
#include "config.h"
#include "mt32.h"
#include "midiport.h"
#include "drawfeed.h"
#include "hud_overlay.h"
#include "hud_state.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#include <intrin.h>
#include <mmsystem.h>
#include <objbase.h>
#endif

typedef struct {
    machine_t       m;
    uint8_t        *mem;
    audio_t        *audio;
    present_frame   frame;            /* the last frame the VGA scanned out */
    int             have_frame;
    int             audio_failed;
    midistream      midi;
    midi_levels     parts;
    int             roland_munt;   /* Munt plays the Roland, in our own mix */
    FILE           *record;           /* --record: every input as it is applied */
    int             roland_out;       /* Roland MIDI goes somewhere: Munt or a MIDI port */
    int             roland_unheard;   /* the game sent Roland MIDI with nowhere to play it */
    midiport       *midi_out;         /* a real MIDI port (--roland windows or port, --midi) */
} host_t;

static host_t H;
static io_write_fn replay_out_delegate;
static uint64_t replay_out_from, replay_out_until;

static void replay_trace_out(cpu_t *cpu, uint16_t port, uint32_t value, int width)
{
    /* Snapshot CPUs inherit the callback but only live writes belong here. */
    const int trace = cpu == &H.m.cpu && cpu->icount >= replay_out_from &&
                      cpu->icount < replay_out_until;
    const uint64_t before = cpu->icount;
    replay_out_delegate(cpu, port, value, width);
    if (trace)
        fprintf(H.m.log, "[replay-out] %llu/%llu %04x:%04x port %04x width %d value %08x hash %016llx\n",
                (unsigned long long)before, (unsigned long long)cpu->icount,
                (unsigned)cpu->op_cs, (unsigned)cpu->op_ip, (unsigned)port, width,
                (unsigned)value, (unsigned long long)H.m.io_hash);
}

/* --present replay */
static int g_loop_timing;                 /* F117_LOOP_TIMING */
static uint64_t g_bt[6], g_bt_pass0[6];                /* F117_LOOP_TIMING: the build's steps (collect, wait for the worker, apply the picture, publish and plan, the copy, other) */
static double g_ph[8];   /* F117_SLOW_FRAME_TRACE: this iteration's copy-block phases in ms: slice, job done, begin, pairing, blend, block total, commit_rerun, live_commit */
static uint64_t g_iter_run_ns, g_iter_collect_ns;   /* this loop iteration's machine step, and the draw-feed collection inside it (F117_SLOW_FRAME_TRACE) */
static uint64_t g_sf_t[4];   /* F117_SLOW_FRAME_TRACE: this pass's step end, build start and end, upload end */
static uint64_t g_iter_ns, g_cost_ns;     /* the loop iteration's start, and its work before the present call (the --present-log cost column) */

/* F117_WORK_METER=1 (also on with F117_SLOW_FRAME_TRACE): the main thread's own CPU time per loop iteration (QueryThreadCycleTime, cycles turned into ms by the TSC rate measured at the
 * first use), beside the wall time. A late frame (cost over 16.7 ms) is "self-caused" when the thread's CPU time plus its waits on our own threads exceed 16.7 ms, and "preempted" when the wall
 * time exceeds CPU + waits by more than 2 ms (the OS gave the core to someone else): work metrics that stay valid when the PC is busy. */
static uint64_t g_iter_cyc;
static double g_cyc_per_ms;
static uint64_t thread_cycles(void)
{
#ifdef _WIN32
    ULONG64 c = 0; QueryThreadCycleTime(GetCurrentThread(), &c); return (uint64_t)c;
#else
    return 0;
#endif
}
static void work_meter_init(void)
{
    if (g_cyc_per_ms > 0) return;
#ifdef _WIN32
    const uint64_t t0 = SDL_GetTicksNS(); const uint64_t c0 = __rdtsc();
    while (SDL_GetTicksNS() - t0 < 30000000ull) {}
    g_cyc_per_ms = (double)(__rdtsc() - c0) / ((double)(SDL_GetTicksNS() - t0) / 1e6);
#else
    g_cyc_per_ms = 1.0;           /* no thread cycle counter here: the CPU column reads 0 */
#endif
}
/* F117_STALL_DIAG=MS: each step of the game, of the render copy or of one of the copy's helpers that took longer than MS milliseconds, with the thread's own CPU time in it
 * and the process's page faults and file operations meanwhile. Wall time far over the CPU time: the thread waited or was not given a core. */
typedef struct { uint64_t ns, cyc; unsigned long faults; unsigned long long io; } stall_mark;
static double g_stall_ms;                 /* 0: off */
static void stall_counts(stall_mark *m)
{
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pm; IO_COUNTERS io;
    memset(&pm, 0, sizeof pm); memset(&io, 0, sizeof io);
    K32GetProcessMemoryInfo(GetCurrentProcess(), &pm, sizeof pm); GetProcessIoCounters(GetCurrentProcess(), &io);
    m->faults = pm.PageFaultCount; m->io = io.WriteOperationCount + io.ReadOperationCount + io.OtherOperationCount;
#else
    m->faults = 0; m->io = 0;
#endif
}
static stall_mark stall_begin(void)
{
    stall_mark m; memset(&m, 0, sizeof m);
    if (g_stall_ms > 0) { stall_counts(&m); m.cyc = thread_cycles(); m.ns = SDL_GetTicksNS(); }
    return m;
}
static void stall_end(const stall_mark *m, const char *what)
{
    if (!m->ns) return;
    const double wall = (double)(SDL_GetTicksNS() - m->ns) / 1e6;
    if (wall < g_stall_ms) return;
    const double cpu = (double)(thread_cycles() - m->cyc) / g_cyc_per_ms;
    stall_mark e; stall_counts(&e);
    rerun_note("[stall] at %.1f ms: %s took %.1f ms, its thread's CPU time %.1f ms; page faults %lu, file operations %llu\n",
               (double)m->ns / 1e6, what, wall, cpu, e.faults - m->faults, e.io - m->io);
}
static void work_meter_frame_cyc(double wall_ms, double wait_ms, uint64_t cyc)
{
    static double cpu[1200]; static unsigned n, late, self, pre, over33;
    const double cpu_ms = g_cyc_per_ms > 0 ? (double)cyc / g_cyc_per_ms : 0.0;
    if (n < 1200) cpu[n] = cpu_ms;
    n++;
    if (wall_ms > 16.7) {
        late++;
        if (cpu_ms + wait_ms > 16.7) self++;
        else if (wall_ms - cpu_ms - wait_ms > 2.0) pre++;
        if (wall_ms > 33.0) over33++;
    }
    if (n == 600) {
        double v[600]; for (int k = 0; k < 600; k++) v[k] = cpu[k];
        for (int a = 1; a < 600; a++) { const double x = v[a]; int b = a; while (b > 0 && v[b - 1] > x) { v[b] = v[b - 1]; b--; } v[b] = x; }
        fprintf(stderr, "[work-meter] 600 frames: main-thread CPU median %.2f p99 %.2f max %.2f ms; late (wall >16.7): %u, self-caused %u, preempted %u, other %u; over 33: %u\n", v[300], v[593], v[599], late, self, pre, late - self - pre, over33);
        n = late = self = pre = over33 = 0;
    }
}
static uint64_t g_lt_run, g_lt_build, g_lt_upload, g_lt_present, g_lt_last, g_lt_icount, g_lt_disc;
/* Ctrl+Alt+C: the picture as shown, saved as screenshots/<session>-clock<flight clock>.bmp beside the sessions folder: the
 * session names the flight, the clock the moment a replay of it jumps to */
static char g_shots_dir[800], g_session_name[64];
static int g_portable;                     /* portable.txt beside the exe: data, screenshots and logs in the install folder (hostfiles.h) */
static char g_base_dir[800];                /* the exe's folder, ending with a separator */
static int g_setup_running;                 /* SETUP.EXE is the running program */
static int g_setup_yn;                      /* its joystick question has had its Y or N (couch.h: the D-pad then picks the driver) */
static char g_pictures_dir[800];           /* --screenshots DIR (ini: screenshots): where Tab saves PNG pictures; empty: Pictures\OpenNighthawk */
static int g_shot_legacy;                  /* a replay (or F117_TAB_SHOT_AT, test tooling): the older screenshots/<session>-clock<N>.bmp names, which the test scripts read */
static char g_shot_note_buf[160];
static unsigned g_shot_now;
static uint64_t g_shot_note_until;
static const char *g_shot_note;
/* Mac graphics chosen without its files: said on the screen when the game starts and when the setting is switched on, whatever Screenshot note says. */
static const char MAC_FILES_NOTE[] = "Mac graphics: its files are missing (see Settings, Display)";
static void mac_files_note(void) { g_shot_note = MAC_FILES_NOTE; g_shot_note_until = SDL_GetTicks() + 8000; }
/* A screenshot is written by its own thread: compressing a 4K PNG on the main thread held the game for about a quarter of a second.
 * The thread gets its own copy of the picture; one save runs at a time (a second shot waits for the first, so names stay unique). */
static struct { SDL_Thread *thread; SDL_AtomicInt done; SDL_Surface *sf; char path[1000], name[200], err[200]; int bmp, ok; } g_shot_job;
static int SDLCALL shot_save_main(void *unused)
{
    (void)unused;
    g_shot_job.ok = g_shot_job.bmp ? SDL_SaveBMP(g_shot_job.sf, g_shot_job.path) : SDL_SavePNG(g_shot_job.sf, g_shot_job.path);
    if (!g_shot_job.ok) snprintf(g_shot_job.err, sizeof g_shot_job.err, "%s", SDL_GetError());
    SDL_SetAtomicInt(&g_shot_job.done, 1);
    return 0;
}
/* Report a finished save; with wait, finish the one running first. */
static void shot_finish(int wait)
{
    if (!g_shot_job.sf || (!wait && !SDL_GetAtomicInt(&g_shot_job.done))) return;
    if (g_shot_job.thread) { SDL_WaitThread(g_shot_job.thread, NULL); g_shot_job.thread = NULL; }
    SDL_DestroySurface(g_shot_job.sf);
    g_shot_job.sf = NULL;
    fprintf(stderr, "[shot] %s%s\n", g_shot_job.ok ? "" : "could not write ", runlog_path(g_shot_job.path));
    if (!g_shot_job.ok) fprintf(stderr, "[shot] %s\n", g_shot_job.err);
    if (g_shot_job.ok && g_shot_job.name[0]) { snprintf(g_shot_note_buf, sizeof g_shot_note_buf, "Saved %s", g_shot_job.name); g_shot_note = g_shot_note_buf; }
    else g_shot_note = g_shot_job.ok ? "Screenshot saved" : "Screenshot failed - see console";
    g_shot_note_until = SDL_GetTicks() + 2500;
}
static void shot_save(const uint32_t *px, int w, int h, const char *path, const char *name, int bmp)
{
    shot_finish(1);
    SDL_Surface *sf = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_XRGB8888);
    if (!sf) { fprintf(stderr, "[shot] %s\n", SDL_GetError()); g_shot_note = "Screenshot failed - see console"; g_shot_note_until = SDL_GetTicks() + 2500; return; }
    for (int y = 0; y < h; y++) memcpy((uint8_t *)sf->pixels + (size_t)y * sf->pitch, px + (size_t)y * w, (size_t)w * 4);
    g_shot_job.sf = sf; g_shot_job.bmp = bmp; g_shot_job.ok = 0; g_shot_job.err[0] = 0;
    snprintf(g_shot_job.path, sizeof g_shot_job.path, "%s", path);
    snprintf(g_shot_job.name, sizeof g_shot_job.name, "%s", name);
    SDL_SetAtomicInt(&g_shot_job.done, 0);
    g_shot_job.thread = SDL_CreateThread(shot_save_main, "screenshot", NULL);
    if (!g_shot_job.thread) shot_save_main(NULL);
}
static unsigned g_lt_iter;
static uint64_t g_lt_hook[3], g_lt_calls[3];   /* ticks and calls: OPL writes, speaker toggles, vsyncs */
static struct { uint32_t lin; uint16_t cs, ip; unsigned n; } g_lt_slow[64];   /* where the machine was when a slice ran slow */
static int g_lt_nslow;
static int g_replay;                  /* 1 replay, 2 interp (with g_rerun: in-between pictures drawn by the original on a copy) */
static int g_rerun;
static drawfeed g_feed;
static drawlive g_live;
static uint64_t g_presented;          /* VGA frames shown from the replay */
static int g_scale, g_age, g_line_width; /* optional presentation settings */
static int g_fit_scale;               /* --presentation remastered: --present-scale from the display's height */
/* Hybrid sound, the Mac's own moments (owner 16 Dec 2026; off by default since that evening: "I'm increasingly thinking we shouldn't play
 * the mac only sounds at all, or at least have them off by default"). --mac-only-sounds (off): the Mac's recordings where DOS is silent,
 * the hangar door as a flight opens (324), countermeasures empty (307), the pause opening and closing (325), the Transfer Request's
 * approval (325, the Mac's APPROVED stamp; DOS signs there); --mac-engine (off): the Mac's engine,
 * 311 then the loop 500, and 312, in place of the DOS engine (ids 24 and 25; the DOS note from the airspeed, 23, is not played). Both
 * only when effects come from the Mac recordings. The watched VGAME entries (docs/sound-code-proof.md): */
static int g_mac_only, g_mac_engine;
static unsigned g_hk_door = ~0u, g_hk_empty = ~0u, g_hk_pause = ~0u, g_hk_engine = ~0u, g_hk_stamp = ~0u;
static int g_pause_open, g_door_done;
static int g_sub_normal, g_sub_top, g_shot_note_on = 1;   /* --subtitle-size normal, --subtitle-position top, --screenshot-note no */
static refresh_mode g_refresh_opt;
static int g_vsync_opt = 1, g_low_latency_opt = 0, g_screen_shake = 1;   /* --vsync, --low-latency, --screen-shake */
static int g_subtitles;                /* --subtitles: show the radio calls as text (subtitles.h) */
static subtitles g_sub;
static const char *g_manual_file;      /* --manual FILE (ini: manual): the PDF the Manual tab shows; NULL: the game's own (manualview.h) */
static macsound *g_mac;                /* --mac-sounds DIR: the Macintosh recordings (macsound.h); NULL: none */
static sp_source g_source[SP_KINDS];   /* the player's override per kind (soundpolicy.h): SP_NONE = the default order */

/* Hybrid sound (docs/sound-board.md): the machine's exec hook fires when the game makes its far call into the sound
 * driver (VGAME 1E42:0313, the id the game wants at SS:SP+4). Music, speech and effects each have a default source
 * and the player may override it (--music-source, --sound-source: default, mac or dos). Only the Mac recordings are
 * the host's to play; whatever is not taken here goes on to the DOS driver as the original does. The game's own
 * priority gate has already admitted the request by the time it gets here, so that part of the original is unchanged. */
static int g_remaster;                 /* --presentation remastered */
static uint8_t *g_rbuf; static size_t g_rbuf_cap;
static uint32_t *g_rrgb; static uint8_t *g_rmask; static int g_rtrue;   /* the true colour of the Remastered pixels, when composed */
static remaster_live *g_remaster_src;       /* the frame the last remaster_apply used (the wide view uses the same) */
/* Part B Stage 2 (F117_STAGE2): the scenes of the last three game steps, the copy being sliced across frames, and the pairing of the two steps being shown. */
static struct {
    remaster_live *scene;
    remaster_live *proj_scene;
    remaster_frame_copy *sc[4];
    uint64_t seq[4];
    int next, job;
    uint64_t job_seq, launched;
    remaster_stage2_pairs *pairs[3];                      /* [0] and [1] made on the pairing thread, [2] made at once when neither is ready */
    uint64_t pa[3], pb[3];                                /* the step scenes a pairing is for */
    int pvalid[3], pnext;
    int pq, pq_a, pq_b; uint64_t pq_sa, pq_sb;            /* a pairing asked for while the thread was busy: slots and step seqs */
    unsigned held;
    unsigned started, finished, late, extrap, boot, slices, blended;
    double slice_ms_max, slice_ms, pair_ms, begin_ms, blend_ms; unsigned blend_n, pairs_made;
} g_s2;
static unsigned g_s2_ev;
/* F117_STAGE2_EVENTS=CLOCK (diagnostic): the first 400 events from that machine clock on */
static unsigned long long s2_ev_from(void) { static long long v = -2; if (v == -2) { const char *e = getenv("F117_STAGE2_EVENTS"); v = e ? strtoll(e, NULL, 0) : -1; } return v < 0 ? ~0ull : (unsigned long long)v; }
#define S2EV(...) do { if (g_s2_ev < 400 && H.m.cpu.icount >= s2_ev_from()) { g_s2_ev++; fprintf(stderr, "[s2-event] " __VA_ARGS__); } } while (0)
/* The pairing of two step scenes (about 7 ms) runs on a thread of its own: it reads two scene slots, which are not rewritten for two more steps, and writes one pairing buffer. */
static struct { SDL_Thread *th; SDL_Semaphore *go, *done; int busy, buf; const remaster_frame_copy *a, *b; int ok; double ms, end_ms, launch_ms; } g_pth;
static int pair_thread_main(void *u)
{
    (void)u;
    for (;;) {
        SDL_WaitSemaphore(g_pth.go);
        const double pt0 = (double)SDL_GetTicksNS() / 1e6;
        g_pth.ok = remaster_stage2_pair(g_s2.pairs[g_pth.buf], g_pth.a, g_pth.b);
        g_pth.ms = (double)SDL_GetTicksNS() / 1e6 - pt0; g_pth.end_ms = (double)SDL_GetTicksNS() / 1e6;
        SDL_SignalSemaphore(g_pth.done);
    }
    return 0;
}
/* Starts the queued pairing when the thread is free (the slots it names are still the scenes it was asked for). */
static void s2_pair_launch(void)
{
    if (!g_s2.pq || g_pth.busy || !g_pth.th) return;
    g_s2.pq = 0;
    if (g_s2.seq[g_s2.pq_a] != g_s2.pq_sa || g_s2.seq[g_s2.pq_b] != g_s2.pq_sb) return;      /* a slot has been reused meanwhile */
    const int pbuf = g_s2.pnext; g_s2.pnext ^= 1;
    g_s2.pa[pbuf] = g_s2.pq_sa; g_s2.pb[pbuf] = g_s2.pq_sb; g_s2.pvalid[pbuf] = 0;
    g_pth.buf = pbuf; g_pth.a = g_s2.sc[g_s2.pq_a]; g_pth.b = g_s2.sc[g_s2.pq_b]; g_pth.busy = 1;
    g_pth.launch_ms = (double)SDL_GetTicksNS() / 1e6;
    SDL_SignalSemaphore(g_pth.go);
}

/* A scene copy has finished (rerun_step returned 1): keep its scene and start the pairing with the step before it on the pairing thread. */
static void s2_job_done(void)
{
    const int ok = drawlive_scene_ok();
    S2EV("job for step %llu finished (ok %d, %zu primitives, %u collector frames) at clock %llu, slices so far %u, host ms %.2f\n",
         (unsigned long long)g_s2.job_seq, ok, remaster_live_done_prims(g_s2.scene), remaster_live_frames(g_s2.scene),
         (unsigned long long)H.m.cpu.icount, g_s2.slices, (double)SDL_GetTicksNS() / 1e6);
    g_s2.job = 0;
    if (ok && remaster_live_done_take(g_s2.scene, g_s2.sc[g_s2.next])) {
        const int k = g_s2.next;
        g_s2.seq[k] = g_s2.job_seq; g_s2.next = (g_s2.next + 1) % 4; g_s2.finished++;
        for (int q = 0; q < 4; q++) if (g_s2.seq[q] + 1 == g_s2.job_seq && g_pth.th) { g_s2.pq = 1; g_s2.pq_a = q; g_s2.pq_b = k; g_s2.pq_sa = g_s2.seq[q]; g_s2.pq_sb = g_s2.job_seq; break; }
        s2_pair_launch();
    }
}
static int g_early_ran;                     /* an early scene slice ran in this iteration (F117_STAGE2_EARLY_SLICE): the regular slice after the wait is token-sized */
static remaster_live *g_rlive_copy;       /* Remastered's collector for the rerun copies (rerun.h): the frame of the picture a copy drew */
/* Part B pipeline (16 November 2026): one collector instance per pipeline slot, so the next picture's scene can be committed while the previous picture's setup still reads its own;
 * g_rlive_copy is the current slot's instance (main thread). g_apply_rl is the instance the calling thread's composite is for (the worker's stage B, per picture). */
static remaster_live *g_rlive_copies[3];
static F117_TLS remaster_live *g_apply_rl;
static remaster_live *g_rlive;         /* Remastered's view of the running game (remaster_live.h) */
static unsigned g_rlive_base = ~0u;
static unsigned g_marker_hook = ~0u;

/* Widescreen Remastered: in a window wider than 4:3 the world fills the window and the game's own 320 x 200 picture (HUD,
 * cockpit) stays at its size in the middle, so nothing is cut off and the crosshair stays at the centre. It is composed in the
 * same pass as the Remastered 3D view (remaster_live_compose). The picture is built in the shape the fine picture has before the
 * 4:3 stretch: 1.2 times the window's width over its height, 200n rows tall. */
static SDL_Renderer *g_ren;            /* the window's renderer, for its output size */
static int g_aspect_on = 1;            /* the 4:3 shape is kept (not --no-aspect) */
static const char *g_view_choice = "wide";   /* Remastered view: wide (fills a wide window) or 4:3 (the original's framing, black bars at the sides) */
static const char *g_marker_size_choice = "100", *g_marker_angle_choice = "40", *g_marker_outline_choice = "0", *g_marker_choice = "triangle"; /* Map marker size and nose angle (R69) */
static const char *g_marker_outline_colour_choice = "000000";   /* R104: the outline's colour, RRGGBB; black by default (owner 11 Dec) */
/* "RRGGBB" or "#RRGGBB" hex into 0xRRGGBB: 1, else 0 */
static int parse_rgb_hex(const char *s, uint32_t *rgb)
{
    if (!s) return 0;
    if (*s == '#') s++;
    uint32_t x = 0;
    for (int k = 0; k < 6; k++) {
        const char c = s[k];
        const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return 0;
        x = x << 4 | (uint32_t)d;
    }
    if (s[6]) return 0;
    *rgb = x;
    return 1;
}
static const char *g_far_light_choice = "perspective"; /* Far light size: original or perspective (R35) */
static const char *g_detail_choice = "full"; /* Model detail: full (every model at its finest version, the default) or original (by distance, as the game does) */
static SDL_Texture *g_wtex;
static uint32_t *g_wpix;
static int g_ww;                       /* the wide canvas's width, in the game's fine pixels (200 * g_scale of them down) */
static int g_rw, g_wh;                 /* the finished wide picture's size: the same, or the display's own (own_size_on) */
static int g_wide_shown;               /* the last presented picture was the wide one: the mouse maps through it */
static int g_wide_filled;              /* g_wpix holds the picture composed this time */
/* Piece 3 (F117_GPU_PRESENT=1, docs/gpu-compositor.md): the renderer is an SDL GPU renderer on the compositor's own device and the compositor writes the finished picture into two
 * textures that are wrapped as renderer textures and drawn with no readback; g_wpix then holds nothing unless a readback is asked for (hash, shots, CRT filters, verification). */
static gpu_compose *g_gpu;
static SDL_Texture *g_gtex[2];           /* the two targets, wrapped */
static SDL_Texture *g_wshow;             /* the wide texture to draw this time: g_wtex (g_wpix uploaded) or one of g_gtex */
static int g_gpu_present;                /* the renderer is a GPU renderer and the compositor is on its device */
static int g_gpu_tex_fresh;              /* the picture composed this time is in a wrapped texture */
static int gpu_tex_mode(void);           /* 0 the readback path, 1 texture only, 2 texture and readback into g_wpix */
static SDL_Texture *g_mtex, *g_otex;     /* Remastered with the Macintosh graphics: the picture with its cockpit laid over it, and that cockpit (640 x 480) */
static int g_mac_shown = -1;             /* Remastered: the Macintosh picture on the screen (maclook.h), as its ticket */
static int g_mac_under;                  /* the picture composed this time is a world for the Macintosh's cockpit (remaster_live_done_mac) */
#define WIDE_IS(t) ((t) == g_wtex || (t) == g_gtex[0] || (t) == g_gtex[1] || ((t) && (t) == g_mtex))

static int own_size_on(void);
/* Where the wide picture goes in the window: all of it, or with own_size_on a 4:3 box in the middle of a window that is not wider than 4:3 (or with --remaster-view 4:3). Whole
 * pixels, so a picture of the box's own size is drawn one to one. 1 when it is the 4:3 box. */
static int wide_rect(SDL_Rect *r)
{
    int ow = 0, oh = 0;
    SDL_GetRenderOutputSize(g_ren, &ow, &oh);
    *r = (SDL_Rect){ 0, 0, ow, oh };
    if (oh <= 0 || ow <= 0 || !own_size_on()) return 0;
    if (strcmp(g_view_choice, "4:3") && (double)ow / (double)oh >= 4.0 / 3.0 + 0.04) return 0;
    if ((long long)ow * 3 >= (long long)oh * 4) r->w = (oh * 4 + 1) / 3; else r->h = (ow * 3 + 2) / 4;
    r->x = (ow - r->w) / 2; r->y = (oh - r->h) / 2;
    return 1;
}

/* The width, in fine pixels, of the wide picture the window wants, or 0 when it is not wider than 4:3 (then the 4:3 picture is used; with own_size_on it is a wide picture
 * with no margins, 320 * g_scale across). */
static int wide_width(void)
{
    if (!g_ren || !g_aspect_on || g_scale < 1) return 0;
    SDL_Rect box;
    if (wide_rect(&box)) return 320 * g_scale;
    if (!strcmp(g_view_choice, "4:3")) return 0;                 /* --remaster-view 4:3: the 4:3 Remastered picture, whatever the window's shape */
    const int ow = box.w, oh = box.h;
    if (oh <= 0) return 0;
    const double a = (double)ow / (double)oh;
    if (a < 4.0 / 3.0 + 0.04) return 0;
    const int wide_w = (int)(200.0 * g_scale * a * 1.2 + 0.5) & ~1;
    return wide_w < 320 * g_scale || wide_w > 16384 ? 0 : wide_w;
}

/* Remastered with the Macintosh graphics (R144): our own world, seen through its camera, under its cockpit and head-up display. The copies made from now on are. */
static void mac_world_apply(void)
{
    static int was;
    const int on = g_remaster && g_rerun && maclook_on() && wide_width() > 0;
    if (on == was) return;
    was = on;
    rerun_set_pictures(on ? maclook_effects() : NULL);
    remaster_live_set_mac_camera(on);
    if (!on) gpu_compose_set_late_colour(0);
}

/* The Remastered scene at the display's own size (R107; until 16 December 2026 an option, `remaster-resolution`, stretched by default). The game's pixels are 1.2 times as tall as wide, so step 9 draws 3840 x 1800 and the display stretched it to
 * 3840 x 2160; here the scene has every pixel of the 2160. With the step Picture detail picks for this window (the largest that fits) the size is the window's, whatever it is
 * (1080 lines are 4.5 steps); another step keeps its own detail, 240 square pixels down for each, or the canvas as it is when the window has no more lines than that. The GPU
 * compositor and, without it, the CPU's (remaster_live_compose); the checks of one against the other keep the 200. */
static int own_size_on(void)
{
    static int can = -1;
    if (!g_ren) return 0;
    if (can < 0) {
        const char *e = getenv("F117_OWN_SIZE");                  /* F117_OWN_SIZE=0: the canvas, stretched (the guards' baselines are the canvas's) */
        can = !getenv("F117_GPU_COMPOSE_CHECK") && !getenv("F117_REMASTER_THREADCHECK") && !(e && atoi(e) == 0);
    }
    return can;
}
static void own_size(int *w, int *h)
{
    if (!own_size_on()) return;
    SDL_Rect r;
    wide_rect(&r);
    if (r.h >= 240 * g_scale && r.h < 240 * (g_scale + 1) && r.w >= *w) { *w = r.w; *h = r.h; }
    else if (r.h > *h) *h = 240 * g_scale;      /* a window of fewer lines than the canvas already shows every pixel it has */
}

/* The texture and the pixels for a wide picture wide_w across (made again when the shape changes). */
static int wide_prepare(int wide_w)
{
    if (g_wtex && g_wpix && g_ww == wide_w) { int rw = wide_w, rh = 200 * g_scale; own_size(&rw, &rh); if (rw == g_rw && rh == g_wh) return 1; }
    const uint64_t wp0 = SDL_GetTicksNS(); const int wp_old = g_ww;
    if (g_wtex) SDL_DestroyTexture(g_wtex);
    free(g_wpix);
    g_wtex = NULL; g_wpix = NULL;
    g_ww = wide_w; g_rw = wide_w; g_wh = 200 * g_scale;
    own_size(&g_rw, &g_wh);
    if (g_rw != g_ww || g_wh != 200 * g_scale) remaster_live_set_own_size(g_rw, g_wh); else remaster_live_set_own_size(0, 0);
    g_wtex = SDL_CreateTexture(g_ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, g_rw, g_wh);
    g_wpix = (uint32_t *)malloc(sizeof *g_wpix * (size_t)g_rw * g_wh);
    for (int k = 0; k < 2; k++) if (g_gtex[k]) { SDL_DestroyTexture(g_gtex[k]); g_gtex[k] = NULL; }
    if (g_gpu_present && g_gpu && gpu_compose_make_targets(g_gpu, g_rw, g_wh)) {
        for (int k = 0; k < 2; k++) {
            SDL_PropertiesID pr = SDL_CreateProperties();
            SDL_SetPointerProperty(pr, SDL_PROP_TEXTURE_CREATE_GPU_TEXTURE_POINTER, gpu_compose_target(g_gpu, k));
            SDL_SetNumberProperty(pr, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, g_rw);
            SDL_SetNumberProperty(pr, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, g_wh);
            SDL_SetNumberProperty(pr, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, SDL_PIXELFORMAT_RGBA32);
            SDL_SetNumberProperty(pr, SDL_PROP_TEXTURE_CREATE_ACCESS_NUMBER, SDL_TEXTUREACCESS_STATIC);
            g_gtex[k] = SDL_CreateTextureWithProperties(g_ren, pr);
            SDL_DestroyProperties(pr);
            if (!g_gtex[k]) { fprintf(stderr, "[gpu-present] cannot wrap the compositor's texture: %s\n", SDL_GetError()); break; }
        }
        if (!g_gtex[0] || !g_gtex[1]) { for (int k = 0; k < 2; k++) if (g_gtex[k]) { SDL_DestroyTexture(g_gtex[k]); g_gtex[k] = NULL; } }
    }
    if (getenv("F117_SLOW_FRAME_TRACE")) fprintf(stderr, "[wide-prepare] width %d -> %d rebuilt in %.2f ms\n", wp_old, wide_w, (double)(SDL_GetTicksNS() - wp0) / 1e6);
    return g_wtex && g_wpix;
}

/* The game's own fine picture with the 3D view replaced by the Remastered render (remaster_live_composite); the
 * original fine picture when there is nothing to compose. */
static int g_pw_done_taken;             /* the late-picture check has already taken the worker's "done" (issue #4) */
static int g_pw_late_noted;             /* this picture has been counted late once */
static uint64_t g_pw_release_ns;        /* when the worker was given the picture under way (default path), for the log's slowest picture */
static runhealth g_health;               /* sound gaps, dropped game time and late pictures, for the log (runhealth.h) */
/* Issue #4: may the loop leave a picture the worker has not finished and run the machine on? cond: the path allows it (main.c's check) */
static int late_picture_skip_ok(int cond)
{
    static int off = -1;
    if (off < 0) {   /* the switch, and every picture check: a check wants each picture, so it waits as before */
        const char *e = getenv("F117_LATE_PICTURE_WAIT");
        off = (e && atoi(e) != 0) || getenv("F117_REMASTER_THREADCHECK") || getenv("F117_GPU_COMPOSE_CHECK") || getenv("F117_WORKER_COMPOSE_CHECK") ||
              getenv("F117_BLEND_CHECK") || getenv("F117_STAGE2_PAIR_CHECK");
    }
    return cond && !off;
}
static int g_pipe;                      /* F117_PIPELINE=1 (Part B): the setup of the next picture runs on its own thread while the previous picture is drawn; the picture shown is one frame older (docs/gpu-compositor.md) */
static int g_pw_compose = 1;            /* F117_NO_WORKER_COMPOSE=1: the main thread composes, as before */
static int diag_pic_fp(void) { static int on = -1; if (on < 0) on = getenv("F117_PIC_FP") != NULL; return on; }     /* diagnostics that fingerprint each picture and composite (docs/gpu-compositor.md, step 5) */
static int diag_copy_fp(void) { static int on = -1; if (on < 0) on = getenv("F117_COPY_FP") != NULL; return on; }
static const uint8_t *remaster_apply_ex(const uint8_t *hi, const uint8_t *dac, int ww_given, int on_worker);

/* The GPU compositor (F117_GPU_COMPOSE=1; docs/gpu-compositor.md): compute passes on a device of its own, the wide Remastered picture read back into the same buffer the CPU
 * compositor fills. It declines a frame it cannot handle and the CPU compositor takes it. F117_GPU_COMPOSE_CHECK=1 runs both and compares. */
static SDL_Mutex *g_gpu_lock;
static int own_size_on(void);
static int gpu_compose_finish_cb(const uint8_t *src, const uint8_t *tag, const uint8_t *dac, uint32_t *wide_out);
static int gpu_compose_cb(const gpu_compose_in *in, uint32_t *wide_out)
{
    if (!g_gpu) return 0;
    SDL_LockMutex(g_gpu_lock);
    if (own_size_on()) {                                   /* the picture is made in the window's texture: shown from there, not read back (33 MB at 4K) and uploaded again */
        const int begun = gpu_compose_begin(g_gpu, in);
        SDL_UnlockMutex(g_gpu_lock);
        return begun && gpu_compose_finish_cb(in->src, in->tag, in->dac, wide_out);
    }
    const int ok = gpu_compose_run(g_gpu, in, wide_out);
    if (ok && getenv("F117_REMASTER_TIMING")) {            /* where the GPU run's milliseconds go, every 120th picture */
        static double sum_s, sum_g, sum_c; static unsigned n;
        double st, gt, ct;
        gpu_compose_times(g_gpu, &st, &gt, &ct);
        sum_s += st; sum_g += gt; sum_c += ct;
        if (++n % 120 == 0) fprintf(stderr, "[gpu-compose] mean of %u: CPU setup and upload %.2f ms, GPU compute and readback %.2f ms, copy into the picture buffer %.2f ms\n", n, sum_s / n, sum_g / n, sum_c / n);
    }
    SDL_UnlockMutex(g_gpu_lock);
    return ok;
}
static int gpu_compose_begin_cb(const gpu_compose_in *in)
{
    if (!g_gpu) return 0;
    if (!g_pipe) SDL_LockMutex(g_gpu_lock);     /* (the pipeline's setup thread touches only its buffer set, never the targets the lock guards: the previous picture's finish runs meanwhile) */
    const int ok = gpu_compose_begin(g_gpu, in);
    if (ok && getenv("F117_REMASTER_TIMING")) {
        static double setup_sum; static unsigned samples;
        double setup_ms = 0.0;
        gpu_compose_times(g_gpu, &setup_ms, NULL, NULL);
        setup_sum += setup_ms;
        if (++samples % 120 == 0)
            fprintf(stderr, "[gpu-setup] mean of %u: CPU preparation %.2f ms, latest scene %u records\n", samples, setup_sum / samples, in->nrec);
    }
    if (!g_pipe) SDL_UnlockMutex(g_gpu_lock);
    return ok;
}
static int gpu_compose_finish_cb(const uint8_t *src, const uint8_t *tag, const uint8_t *dac, uint32_t *wide_out)
{
    if (!g_gpu) return 0;
    SDL_LockMutex(g_gpu_lock);
    const int tex = g_gpu_present && g_gtex[0] && g_gtex[1] && gpu_tex_mode() != 0 && !getenv("F117_GPU_COMPOSE_CHECK");
    const int both = tex && gpu_tex_mode() == 2;                           /* texture and readback: hash, shots, CRT filters */
    const int check = g_gpu_present && getenv("F117_GPU_PRESENT_CHECK") && g_gtex[0];
    if (src == g_live.shown_hi && tag == g_live.shown_tag) gpu_compose_set_rows(g_gpu, g_live.shown_key, 320 * g_scale, g_live.shown_y0, g_live.shown_y1);   /* step A: the rows the HUD changed */
    else gpu_compose_set_rows(g_gpu, 0, 0, 0, 0);
    gpu_compose_set_strokes(g_gpu, src == g_live.shown_hi && g_live.shown_strokes ? g_live.sink.s : NULL, src == g_live.shown_hi ? g_live.shown_strokes : 0);   /* GPU step A: the HUD strokes */
    cockpit_ext_pic ext;
    if (remaster_live_whole_is(src)) { gpu_compose_set_canvas_picture(g_gpu); gpu_compose_set_rows(g_gpu, 0x656C6F6877ull, g_ww, 0, 0); }                        /* a world shown whole: always the same empty picture */
    if (cockpit_ext_is(src, &ext)) { gpu_compose_set_canvas_picture(g_gpu); gpu_compose_set_rows(g_gpu, ext.key, ext.w, ext.y0, ext.y1); }                 /* a cockpit side view extended to the canvas */
    const int ok = gpu_compose_finish(g_gpu, src, tag, dac, tex && !both ? NULL : wide_out);
    if (ok && (tex || (check && wide_out))) g_gpu_tex_fresh = 1;
    if (ok && check && wide_out) {                                           /* the texture against the readback buffer, every 60th picture */
        static uint32_t *back; static size_t cap; static unsigned n, bad_total;
        const size_t px = (size_t)g_rw * g_wh;
        if (cap < px) { free(back); back = (uint32_t *)malloc(px * 4); cap = back ? px : 0; }
        if (back && gpu_compose_read_target(g_gpu, back)) {
            size_t bad = 0, shown = 0;
            for (size_t i = 0; i < px; i++)
                if (back[i] != wide_out[i]) { bad++; if (n == 0 && shown < 8) { shown++; fprintf(stderr, "[gpu-present] differs at %zu,%zu: texture %08X, readback %08X\n", i % (size_t)g_ww, i / (size_t)g_ww, back[i], wide_out[i]); } }
            {   /* is the texture the previous picture? */
                static uint32_t *prev; static size_t pcap; size_t lag = 0;
                if (pcap < px) { free(prev); prev = (uint32_t *)calloc(px, 4); pcap = prev ? px : 0; }
                static uint32_t *prevtex; static size_t ptcap; size_t lead = 0;
                if (ptcap < px) { free(prevtex); prevtex = (uint32_t *)calloc(px, 4); ptcap = prevtex ? px : 0; }
                if (prevtex) { for (size_t i = 0; i < px; i++) lead += prevtex[i] != wide_out[i]; memcpy(prevtex, back, px * 4); }
                if (n < 4) fprintf(stderr, "[gpu-present] picture %u: the previous texture differs from this readback in %zu pixels\n", n, lead);
                if (prev) { for (size_t i = 0; i < px; i++) lag += back[i] != prev[i]; memcpy(prev, wide_out, px * 4); }
                if (n < 3) fprintf(stderr, "[gpu-present] picture %u: texture differs from this readback in %zu pixels, from the previous readback in %zu\n", n, bad, lag);
            }
            bad_total += (unsigned)bad;
            if (++n % 60 == 1) fprintf(stderr, "[gpu-present] %u pictures checked: the wrapped texture differs from the readback in %u pixels in all (this one %zu of %zu)\n", n, bad_total, bad, px);
        }
    }
    SDL_UnlockMutex(g_gpu_lock);
    return ok;
}
/* The cockpit's side views in a wide window (Remastered, --extended-cockpit, on by default): their artwork from the install and the patches, read once, when Remastered first
 * needs it. F117_EXTENDED_COCKPIT=0 or 1 overrides the setting (tests). */
static int g_ext_cockpit = 1;
static const char *g_ext_data;
static void ext_cockpit_apply(void)
{
    static int loaded;
    const char *e = getenv("F117_EXTENDED_COCKPIT");
    const int on = e && *e ? *e != '0' : g_ext_cockpit;
    if (on && !loaded && g_remaster && g_ext_data) { loaded = 1; cockpit_ext_load(g_ext_data); }
    cockpit_ext_enable(on);
}
/* The GPU compositor and GPU presentation (F117_GPU_COMPOSE, F117_GPU_PRESENT) are on by default in Remastered with a real display (6 November
 * 2026, the owner: at 3840 x 2160 the CPU compositor fell to 7 to 30 pictures a second and slowed the game; the GPU held 50 to 60). Off when
 * either variable is 0, and by default with the dummy video driver or the software renderer, which the checksum guards and headless checks use,
 * so their baselines stay the CPU compositor's. Without a usable GPU device the CPU compositor is used as before. */
static int gpu_present_wanted(void)
{
    const char *e = getenv("F117_GPU_PRESENT");
    if (e) return e[0] && e[0] != '0';
    const char *video = SDL_GetCurrentVideoDriver();
    if (video && !strcmp(video, "dummy")) return 0;
    const char *render = getenv("SDL_RENDER_DRIVER");
    if (render && !strcmp(render, "software")) return 0;
    return 1;
}
static int gpu_wanted(const char *var)
{
    const char *e = getenv(var);
    if (e) return e[0] && e[0] != '0';
    if (!g_remaster) return 0;
    const char *video = SDL_GetCurrentVideoDriver();
    if (video && !strcmp(video, "dummy")) return 0;
    const char *render = getenv("SDL_RENDER_DRIVER");
    if (render && !strcmp(render, "software")) return 0;
    return 1;
}
static int g_gpu_tried;                  /* Remastered has looked for a graphics card that can draw the picture */
static void gpu_compose_start(void)
{
    g_gpu_tried = g_remaster;
    if (g_gpu || !gpu_wanted("F117_GPU_COMPOSE")) return;
    const char *base = SDL_GetBasePath();
    SDL_GPUDevice *rdev = g_gpu_present && g_ren ? SDL_GetGPURendererDevice(g_ren) : NULL;
    g_gpu = !rdev ? gpu_compose_create(base ? base : ".") : gpu_device_stand_in(rdev) ? NULL : gpu_compose_create_on(rdev, base ? base : ".");
    if (g_gpu_present && !rdev) fprintf(stderr, "[gpu-compose] F117_GPU_PRESENT needs the GPU renderer; the readback path is used\n");
    if (!g_gpu) { fprintf(stderr, "[gpu-compose] no usable GPU device or shaders beside the executable: the CPU compositor is used\n"); return; }
    g_gpu_lock = SDL_CreateMutex();
    remaster_live_set_gpu(gpu_compose_cb, gpu_compose_begin_cb, gpu_compose_finish_cb);
    fprintf(stderr, "[gpu-compose] on\n");
}
static const uint8_t *remaster_apply(const uint8_t *hi) { return remaster_apply_ex(hi, H.frame.dac, -1, 0); }
/* F117_SKIP_COMPOSE_BEFORE=CLOCK (test tooling for recording a trace late in a flight): until the machine's clock reaches CLOCK no Remastered composite is made (the
 * picture is the game's own), so a long replay costs the game's logic and its own picture only. The game's logic is not affected; the recorded trace is compared byte for
 * byte with a full replay's before this is relied on. */
static int compose_skipped(void)
{
    static uint64_t until; static int init;
    if (!init) { const char *s = getenv("F117_SKIP_COMPOSE_BEFORE"); until = s ? strtoull(s, NULL, 0) : 0; init = 1; }
    return until && H.m.cpu.icount < until;
}
/* ww_given -1: work out the wide picture here (main thread: it may make a texture); otherwise the width the main thread worked out. on_worker: only a picture
 * from a rerun copy is composed (the live machine's frame is written by the main thread meanwhile), else NULL. */
static const uint8_t *remaster_apply_ex(const uint8_t *hi, const uint8_t *dac, int ww_given, int on_worker)
{
    if (!g_remaster || !g_rlive || !hi || !g_live.shown_tag || g_scale < 1) return hi;
    if (compose_skipped()) return on_worker ? NULL : hi;
    const size_t size = (size_t)320 * g_scale * 200 * g_scale;
    if (g_rbuf_cap < size) {
        free(g_rbuf); free(g_rrgb); free(g_rmask);
        g_rbuf = (uint8_t *)malloc(size);
        g_rrgb = (uint32_t *)malloc(size * sizeof *g_rrgb);
        g_rmask = (uint8_t *)malloc(size);
        g_rbuf_cap = g_rbuf && g_rrgb && g_rmask ? size : 0;
    }
    g_rtrue = 0;
    if (!g_rbuf_cap) return hi;
    /* The frame that belongs to the picture: a rerun copy's own when the picture came from one (the same moment as its mask), else the
     * live machine's last frame (a logic step's own picture). */
    remaster_live *const copy_inst = g_apply_rl ? g_apply_rl : g_rlive_copy;      /* the pipeline's picture-own scene instance when its stage B (or the main thread, for it) set one */
    remaster_live *src = g_live.shown_copy && g_rlive_copy ? copy_inst : g_rlive;
    if (on_worker && src != copy_inst) return NULL;
    if (getenv("F117_REMASTER_COPYCHECK")) {
        static unsigned calls;
        static unsigned every; if (!every) { const int e = atoi(getenv("F117_REMASTER_COPYCHECK")); every = e > 1 ? (unsigned)e : 120; }   /* =N: every Nth picture (a prime avoids the logic-step phase) */
        if (++calls % every == 1) fprintf(stderr, "[copycheck] picture from %s: copy frame %zu primitives, live frame %zu\n", src == g_rlive_copy ? "a copy" : "the live machine", g_rlive_copy ? remaster_live_done_prims(g_rlive_copy) : 0, remaster_live_done_prims(g_rlive));
    }
    g_remaster_src = src;
    g_wide_filled = 0;
    g_mac_under = 0;
    int ww = ww_given;
    if (ww_given < 0) {
        ww = wide_width();
        if (ww && !wide_prepare(ww)) ww = 0;
        rerun_set_wide(ww ? ww * 130 / (320 * g_scale) : 100);
    }   /* the copies see 30% wider than the canvas shows, so a big object (a hangar) is still asked for while part of it is in view (the cull tests the centre; the side planes, in the copy only) */
    const uint64_t t0 = SDL_GetPerformanceCounter();
    const int composed = remaster_live_compose(src, &H.m, g_scale, hi, g_live.shown_tag, dac, g_rbuf, g_rrgb, g_rmask, ww, ww ? g_wpix : NULL);
    g_wide_filled = composed && ww;
    g_mac_under = g_wide_filled && remaster_live_done_mac(src);
    if (getenv("F117_REMASTER_TIMING")) {               /* diagnostic: where a Remastered picture's milliseconds go (stderr, every 120th) */
        static double sum; static unsigned n;
        sum += (double)(SDL_GetPerformanceCounter() - t0) * 1000.0 / (double)SDL_GetPerformanceFrequency();
        if (++n % 120 == 0) { fprintf(stderr, "[timing] composite %.2f ms (mean of %u)\n", sum / n, n); }
    }
    if (diag_pic_fp() && !on_worker) {   /* diagnostic: how this composite was decided */
        static unsigned n_cd;
        fprintf(stderr, "[compdec] %u src %s done_prims %zu composed %d ww %d\n", ++n_cd, src == g_rlive_copy ? "copy" : "live", remaster_live_done_prims(src), composed, ww);
    }
    if (!composed) return hi;
    g_rtrue = 1;
    return g_rbuf;
}

/* After convert_fine has turned the fine picture's palette indices into pixels: the Remastered 3D view in true colour. */
static void remaster_true_colour(uint32_t *pixels, size_t count)
{
    if (!g_rtrue || !g_rmask || !g_rrgb) return;
    for (size_t i = 0; i < count; i++)
        if (g_rmask[i]) pixels[i] = g_rrgb[i];
}

/* The Macintosh's cockpit over the world composed with this picture: as pixels, and over g_wpix or the texture that is shown. */
static struct { uint32_t px[MACLOOK_W * MACLOOK_H]; int on; maclook_wash wash; } g_over;
static uint16_t g_vgame_ds;
static void over_take(void)
{
    const maclook_shot *mac = g_mac_under ? maclook_wait(g_mac_shown, 0) : NULL;
    g_over.on = mac != NULL;
    if (!mac) return;
    const uint8_t *ds = H.m.mem + ((uint32_t)g_vgame_ds << 4);
    g_over.wash = maclook_over(mac, H.frame.dac, ds, H.m.cpu.icount, H.m.ips, g_over.px);
    uint32_t c[256], effect[19];
    maclook_colours(mac, H.frame.dac, ds, c);
    memcpy(effect, c + 0x50, 16 * sizeof *c);
    effect[16] = c[0x4B]; effect[17] = c[0x3C];              /* the tracers' pens (12:06F4E) */
    effect[18] = c[0x0F];                                    /* fires and exhausts (12:0687A) */
    remaster_live_set_mac_colours(effect);
    gpu_compose_set_late_colour(effect[18]);
}
static void over_pixels(uint32_t *px)
{
    const int side = (int)((long long)(g_ww - 320 * g_scale) * g_rw / (2 * g_ww));
    if (g_over.on) maclook_lay(g_over.px, g_over.wash, px, g_rw, g_wh, side, g_rw - side);
}
static void over_texture(SDL_Renderer *ren)
{
    if (!g_over.on) return;
    float w = 0, h = 0;
    if (g_mtex) SDL_GetTextureSize(g_mtex, &w, &h);
    if ((int)w != g_rw || (int)h != g_wh) {
        if (g_mtex) SDL_DestroyTexture(g_mtex);
        g_mtex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, g_rw, g_wh);
    }
    if (!g_otex && (g_otex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, MACLOOK_W, MACLOOK_H)) != NULL) {
        SDL_SetTextureScaleMode(g_otex, SDL_SCALEMODE_PIXELART);
        SDL_SetTextureBlendMode(g_otex, SDL_BLENDMODE_BLEND_PREMULTIPLIED);
    }
    if (!g_mtex || !g_otex || !SDL_SetRenderTarget(ren, g_mtex)) return;
    SDL_SetTextureBlendMode(g_wshow, SDL_BLENDMODE_NONE);
    SDL_SetTextureBlendMode(g_mtex, SDL_BLENDMODE_NONE);
    SDL_RenderTexture(ren, g_wshow, NULL, NULL);
    if (g_over.wash.red || g_over.wash.dark) {
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        if (g_over.wash.red) {
            SDL_SetRenderDrawColor(ren, MAC_FLASH_RGB >> 16, MAC_FLASH_RGB >> 8 & 255, MAC_FLASH_RGB & 255, 128);
            SDL_RenderFillRect(ren, NULL);
        }
        if (g_over.wash.dark) {
            SDL_SetRenderDrawColor(ren, 0, 0, 0, (Uint8)((g_over.wash.dark * 255 + 50) / 100));
            SDL_RenderFillRect(ren, NULL);
        }
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
    }
    SDL_UpdateTexture(g_otex, NULL, g_over.px, MACLOOK_W * 4);
    const float across = 320.0f * (float)g_scale * (float)g_rw / (float)g_ww;
    const SDL_FRect at = { ((float)g_rw - across) / 2, 0, across, (float)g_wh };
    SDL_RenderTexture(ren, g_otex, NULL, &at);
    SDL_SetRenderTarget(ren, NULL);
    g_wshow = g_mtex;
}

/* The wide picture composed with this picture, in the texture; 0 when there is none (the window is not wide, or nothing was composed). */
static int wide_make(SDL_Renderer *ren, int aspect)
{
    (void)aspect;
    if (!g_wide_filled || !g_wtex || !g_wpix) return 0;
    over_take();
    if (g_gpu_tex_fresh && g_gtex[0] && g_gtex[1]) {                         /* drawn straight from the compositor's texture */
        g_gpu_tex_fresh = 0;
        if (gpu_tex_mode() == 2 && !getenv("F117_GPU_PRESENT_CHECK")) { gpu_compose_read_target(g_gpu, g_wpix); over_pixels(g_wpix); }
        g_wshow = g_gtex[gpu_compose_last_written(g_gpu)];
        over_texture(ren);
        return 1;
    }
    g_gpu_tex_fresh = 0;
    over_pixels(g_wpix);
    SDL_UpdateTexture(g_wtex, NULL, g_wpix, g_rw * 4);
    g_wshow = g_wtex;
    return 1;
}

/* The AdLib sidecar (--adlib-effects, sidecar.h): a second driver holding the effects beside Roland's music. Its OPL
 * writes go to a chip of their own (g_side_audio) at the main machine's clock, never earlier than the last write. */
static sidecar_t *g_side;
static int g_hook_flight;               /* the loaded program is the flight program: its sound 31 is the bay doors, not START's launch animation */
static int g_vgame_start_hold;          /* R53: hold the last loading screen after VGAME.EXE loads until the first widescreen Remastered picture is ready */
static uint64_t g_vgame_start_icount;
/* High refresh: two copy threads take turns over three record lists and scene instances, and each builds its model templates and buffers on its first copy
 * (14 to 27 ms each, measured). The hold lasts until every pairing has run once, so none of those first copies is a late picture in the flight. */
#define START_COPIES_WARM 6
static int g_start_copies;              /* render copies shown to the hold since the flight program loaded */
/* The flight program's first step is drawn before its state is set up (heading 000, the wrong weapon, the panel's top
 * missing): the original shows it for about 50 ms. The hold lasts until the picture has none of it. */
static int vgame_start_ready(uint64_t older, uint64_t newer, double t)
{
    static uint64_t start, first;
    if (start != g_vgame_start_icount) { start = g_vgame_start_icount; first = UINT64_MAX; }
    for (int k = 0; k < DRAWLIVE_POOL; k++)
        if (g_live.step[k].end > start && g_live.step[k].seq < first) first = g_live.step[k].seq;
    return first != UINT64_MAX && (older > first || (newer > first && t >= 1.0));
}
static int g_hold_w, g_hold_h;
static int start_hold_disabled(void)
{
    static int no_start_hold = -1;
    if (no_start_hold < 0) { const char *e = getenv("F117_NO_START_HOLD"); no_start_hold = e && atoi(e) != 0; }
    return no_start_hold;
}
static unsigned g_speed_hook = ~0u;
static int g_stub_passed = -1;           /* the effect id the sound stub just let through to the driver, and when: not to be mirrored again at the driver entry */
static uint64_t g_stub_passed_at;
static FILE *g_host_accept;          /* optional host integration evidence; never guest state */
static int g_adlib_effects = -1;      /* --adlib-effects: the AdLib driver in a sidecar plays the effects (Roland: music); unset: on with --sound roland */
static audio_t *g_side_audio;
static const char *const volume_keys[SP_KINDS] = {"speech-volume", "music-volume", "effects-volume"};
static int g_levels[SP_KINDS] = {100, 100, 100};
static int g_master_volume = 50;
/* The volume of each source, 0 to 200, 100 balanced. What 100 stands for comes from measuring the same sounds from every source
 * (docs/r103-audio.md): against the AdLib, which keeps its DOSBox level, the Mac recordings are about 7 dB louder, Munt's music about 5 dB
 * quieter and the PC speaker's radio calls about 14 dB quieter than the Mac's. */
static const char *const source_keys[SP_SPEAKER + 1] = {NULL, "mac-volume", "roland-volume", "adlib-volume", "speaker-volume"};
static int g_source_volume[SP_SPEAKER + 1] = {0, 100, 100, 100, 100};
static char g_driver;

static unsigned sound_word(unsigned offset)
{
    unsigned addr = ((unsigned)H.m.cpu.seg[S_DS] << 4) + offset;
    return H.m.mem[addr & 0xfffff] | (H.m.mem[(addr + 1) & 0xfffff] << 8);
}
static uint64_t g_side_now, g_side_last, g_side_ticks, g_side_writes, g_side_requests, g_side_failed;
static void side_opl(void *user, uint64_t icount, uint8_t reg, uint8_t val)
{
    (void)user; (void)icount;
    g_side_writes++;
    if (g_side_now < g_side_last) g_side_now = g_side_last;
    audio_opl_write(g_side_audio, g_side_now, reg, val);
    if (g_host_accept) fprintf(g_host_accept, "{\"kind\":\"opl\",\"clock\":%llu,\"reg\":%u,\"value\":%u}\n",
                              (unsigned long long)g_side_now, reg, val);
    g_side_last = g_side_now;
}
static void side_request(const machine_t *m, uint16_t id)
{
    g_side_now = m->cpu.icount;
    g_side_requests++;
    if (getenv("F117_SOUND_LOG") && id != 23) fprintf(stderr, "[sidecar] id %u at clock %llu\n", (unsigned)id, (unsigned long long)m->cpu.icount);
    const uint16_t sp = (uint16_t)(m->cpu.r[R_SP] + 6);
    const uint32_t ss = (uint32_t)m->cpu.seg[S_SS] << 4;
    const uint16_t value = id == 23 ? (uint16_t)(m->mem[(ss + sp) & 0xFFFFF] |
        m->mem[(ss + (uint16_t)(sp + 1)) & 0xFFFFF] << 8) : 0;
    const int ok = sidecar_request_arg(g_side, id, value);
    if (!ok) g_side_failed++;
    if (g_host_accept) {
        const uint32_t ds = (uint32_t)m->cpu.seg[S_DS] << 4;
        const uint16_t thrust = id == 23 ? (uint16_t)(m->mem[(ds + 0x2E0A) & 0xFFFFF] | m->mem[(ds + 0x2E0B) & 0xFFFFF] << 8) : 0;
        const uint16_t observed = id == 23 ? (uint16_t)(m->mem[(ds + 0xB194) & 0xFFFFF] | m->mem[(ds + 0xB195) & 0xFFFFF] << 8) : 0;
        fprintf(g_host_accept, "{\"kind\":\"request\",\"clock\":%llu,\"id\":%u,\"value\":%u,\"thrust\":%u,\"observed_knots\":%u,\"ok\":%d}\n",
                (unsigned long long)m->cpu.icount, id, value, thrust, observed, ok);
    }
}
/* The game's timer ticks at 60.001 Hz of the machine's clock: run the sidecar's ticks that have come due. */
static void side_run(const machine_t *m, uint64_t ips)
{
    if (!g_side) return;
    const uint64_t due = (uint64_t)((double)m->cpu.icount * 60.001 / (double)ips);
    while (g_side_ticks < due) {
        g_side_now = (uint64_t)((double)(g_side_ticks + 1) * (double)ips / 60.001);
        sidecar_tick(g_side);
        g_side_ticks++;
    }
}

/* The rerun copies' collector (rerun_set_collector): only Remastered's entries, into the copy's own instance. A copy has no sound hook. */
/* Part B Stage 2: a scene copy (sliced across frames) collects into an instance of its own, so it never touches the frame the worker composes from. g_coll is set around its slices. */
static F117_TLS remaster_live *g_coll;
#define COLL() (g_coll ? g_coll : g_rlive_copy)
/* F117_COPY_THREAD: the scene copy's thread collects into the Stage 2 scene instance for good (g_coll is per thread) */
static void copy_thread_init(void) { g_coll = g_s2.scene; remaster_live_ignore_palette_override(1); }   /* a copy's colours come from its own machine's palette, as on the main thread */
static void s2_warmup(void)
{
    if (!g_s2.sc[0]) {
        for (int k = 0; k < 4; k++) { g_s2.sc[k] = remaster_frame_copy_new(); g_s2.seq[k] = ~0ull; }
        for (int k = 0; k < 3; k++) { g_s2.pairs[k] = remaster_stage2_pairs_new(); g_s2.pa[k] = g_s2.pb[k] = ~0ull; }
        g_s2.launched = ~0ull;
        rerun_set_thread_init(copy_thread_init);
        g_pth.go = SDL_CreateSemaphore(0); g_pth.done = SDL_CreateSemaphore(0);
        if (g_pth.go && g_pth.done) g_pth.th = SDL_CreateThread(pair_thread_main, "stage2-pair", NULL);
    }
    if (!g_s2.proj_scene) g_s2.proj_scene = remaster_live_new(960, 720);
}
static void copy_begin(void *user) { (void)user; if (COLL()) remaster_live_copy_begin(COLL()); }
static int copy_end_hold(void *user) { (void)user; return remaster_live_end_hold(COLL()); }
static int copy_end_cut(void *user) { (void)user; return remaster_live_end_cut(COLL()); }
static int copy_exec(void *user, machine_t *m, unsigned index)
{
    (void)user;
    if (!COLL() || g_rlive_base == ~0u || index < g_rlive_base) return 0;
    return remaster_live_exec(COLL(), m, index - g_rlive_base);
}

static int copy_native(void *user, machine_t *m, const rerun_native *n)
{
    (void)user;
    return COLL() ? remaster_live_native(COLL(), m, n) : 0;
}

static void copy_mfd_pose(void *user, machine_t *m)
{
    (void)user;
    if (COLL()) remaster_live_mfd_pose(COLL(), m);
}

static void copy_model_step(void *user, machine_t *m)
{
    (void)user;
    if (COLL()) remaster_live_model_step(COLL(), m);
}

static int copy_native_batch(void *user, machine_t *m, const rerun_native *spec, const unsigned char *elig, size_t n, unsigned char *took)
{
    (void)user;
    return COLL() ? remaster_live_native_batch(COLL(), m, spec, elig, n, took) : 0;
}

static int copy_native_rebatch(void *user, machine_t *m, const rerun_native *spec, const unsigned char *elig, size_t n, unsigned char *took)
{
    (void)user;
    return COLL() ? remaster_live_native_rebatch(COLL(), m, spec, elig, n, took) : 0;
}

static void copy_native_commit(void *user, machine_t *m, size_t k)
{
    (void)user;
    if (COLL()) remaster_live_native_commit(COLL(), m, k);
}

static void copy_native_commit_range(void *user, machine_t *m, size_t k0, size_t k1)
{
    (void)user;
    if (COLL()) remaster_live_native_commit_range(COLL(), m, k0, k1);
}

static void copy_placement_return(void *user, machine_t *m, int returned)
{
    (void)user;
    if (COLL()) remaster_live_placement_return(COLL(), m, returned);
}

static void copy_overlay_line(void *user, double x0, double y0, double x1, double y1, unsigned colour_word)
{
    (void)user;
    if (COLL()) remaster_live_overlay_line(COLL(), x0, y0, x1, y1, colour_word);
}

static void copy_overlay_rect(void *user, double x, double y, double w, double h, unsigned colour_word, int clip_rows, int layer)
{
    (void)user;
    if (COLL()) remaster_live_overlay_rect(COLL(), x, y, w, h, colour_word, clip_rows, layer);
}

static void copy_overlay_dot(void *user, double x, double y, unsigned colour_word)
{
    (void)user;
    if (COLL()) remaster_live_overlay_dot(COLL(), x, y, colour_word);
}

static void copy_far_air_dot(void *user, double x, double y, double size, int depth, unsigned unit, unsigned colour_word)
{
    (void)user;
    if (COLL()) remaster_live_far_air_dot(COLL(), x, y, size, depth, unit, colour_word);
}

static void copy_place(void *user, char what, unsigned id, double x, double y, double size) { (void)user; remaster_live_place(what, id, x, y, size); }
static int mac_effects(void)         /* the effects come from the Mac recordings (the policy, as for any effect) */
{
    return g_mac && sp_choose(SP_SOUND, SP_BIT(SP_MAC) | SP_BIT(SP_ROLAND) | SP_BIT(SP_ADLIB) | SP_BIT(SP_SPEAKER), g_source[SP_SOUND]) == SP_MAC;
}
static int on_exec_hook(void *user, machine_t *m, unsigned index)
{
    (void)user;
    if (index == g_hk_door || index == g_hk_empty || index == g_hk_pause || index == g_hk_engine || index == g_hk_stamp) {   /* only watched: the original runs on */
        if (!g_mac_only || !mac_effects()) { g_pause_open = 0; if (index == g_hk_door) g_door_done = 1; return 0; }
        const char *what = NULL;
        if (index == g_hk_door) {                                                    /* 1BCE, the flight's frame loop: its first picture follows */
            if (!g_door_done) { macsound_play_resource(g_mac, 324, 0, 0); what = "hangar door (324)"; }   /* 1BCE is also the loop's top: once a flight */
            g_door_done = 1;
        }
        else if (index == g_hk_stamp) {                                              /* START 28CE, a cel animation starts: from 5E19 it is the */
            const uint32_t at = ((uint32_t)m->cpu.seg[S_SS] << 4) + m->cpu.r[R_SP];  /* Transfer Request's stamp (event 11h of 5BF0), the Mac's APPROVED */
            if ((m->mem[at & 0xFFFFF] | m->mem[(at + 1) & 0xFFFFF] << 8) == 0x5E1C) { macsound_play_resource(g_mac, 325, 0, 0); what = "transfer approved (325)"; }
        }
        else if (index == g_hk_pause) { macsound_play_resource(g_mac, 325, 0, 0); g_pause_open = 1; what = "pause opens (325)"; }   /* 3A4E, Alt+P */
        else if (index == g_hk_engine) {                                             /* D41F: the pause's last call is the engine's restart */
            if (g_pause_open) { macsound_play_resource(g_mac, 325, 0, 0); what = "pause closes (325)"; }
            g_pause_open = 0;
        } else {                                                                     /* 462E, release_hold(index): nothing left to release */
            const uint32_t ss = (uint32_t)m->cpu.seg[S_SS] << 4;
            const uint16_t sp = (uint16_t)(m->cpu.r[R_SP] + 2);
            const uint16_t kind = (uint16_t)(m->mem[(ss + sp) & 0xFFFFF] | m->mem[(ss + (uint16_t)(sp + 1)) & 0xFFFFF] << 8);
            const uint32_t at = ((uint32_t)m->cpu.seg[S_DS] << 4) + (uint16_t)(0x3668 + 2 * kind);
            if ((int16_t)(m->mem[at & 0xFFFFF] | m->mem[(at + 1) & 0xFFFFF] << 8) <= 0) { macsound_play_resource(g_mac, 307, 0, 0); what = "countermeasures empty (307)"; }
        }
        if (what && getenv("F117_SOUND_LOG")) fprintf(stderr, "[sound] Mac-only moment: %s at clock %llu\n", what, (unsigned long long)m->cpu.icount);
        return 0;
    }
    if (g_marker_hook != ~0u && index == g_rlive_base + 2)
        rerun_hud_marker_view(m); /* 1450: preserve the scene camera before models/MFDs replace it */
    if (index == g_marker_hook && index < m->exec_hook_n && m->exec_hook[index].ip == 0xB5DC) {
        rerun_hud_marker_project(m);
        return 0;
    }
    /* Continuous speed updates can bypass the library slot. Mirror them at
     * its bound driver entry, while retaining the native call and timing. */
    if (index == g_speed_hook) {
        const uint32_t ss = (uint32_t)m->cpu.seg[S_SS] << 4;
        const uint16_t sp = (uint16_t)(m->cpu.r[R_SP] + 4);
        const uint16_t id = (uint16_t)(m->mem[(ss + sp) & 0xFFFFF] | m->mem[(ss + (uint16_t)(sp + 1)) & 0xFFFFF] << 8);
        if (getenv("F117_SOUND_LOG") && id != 23) fprintf(stderr, "[sound-driver] id %u at clock %llu\n", (unsigned)id, (unsigned long long)m->cpu.icount);   /* every other request reaching the driver entry */
        /* Any other effect that reaches the driver without passing the stub (id 19, from the keys, in the owner's flight) is the same
         * bypass as request 23: the AdLib sidecar plays it if the policy gives effects to AdLib, unless the stub itself just let this
         * one through. */
        if (g_side && id >= 4 && id <= 35 && id != 23) {
            const int from_stub = g_stub_passed == (int)id && m->cpu.icount - g_stub_passed_at < 20000;
            g_stub_passed = -1;
            if (!from_stub && sp_choose(SP_SOUND, (g_mac && macsound_has(g_mac, id) ? SP_BIT(SP_MAC) : 0) | SP_BIT(SP_ROLAND) | SP_BIT(SP_ADLIB) | SP_BIT(SP_SPEAKER), g_source[SP_SOUND]) == SP_ADLIB) side_request(m, id);
        }
        if (g_side && id == 23 && !(g_mac_engine && mac_effects())) {
            if (getenv("F117_SOUND_LOG")) {
                const uint16_t arg = (uint16_t)(sp + 2);
                const uint16_t speed = (uint16_t)(m->mem[(ss + arg) & 0xFFFFF] | m->mem[(ss + (uint16_t)(arg + 1)) & 0xFFFFF] << 8);
                const uint32_t at = ((uint32_t)m->cpu.seg[S_DS] << 4) + 0x2E0A;
                const uint16_t thrust = (uint16_t)(m->mem[at & 0xFFFFF] | m->mem[(at + 1) & 0xFFFFF] << 8);
                fprintf(stderr, "[sound-driver] id 23 speed %u thrust %u at clock %llu\n", speed, thrust, (unsigned long long)m->cpu.icount);
            }
            side_request(m, id);
        }
        return 0; /* preserve the native call, its state and its timing */
    }
    if (g_rlive && g_rlive_base != ~0u && index >= g_rlive_base) return remaster_live_exec(g_rlive, m, index - g_rlive_base);
    if (index != 0) return 0;                                   /* index 0 is the sound stub; the others are Remastered's */
    const uint16_t id = (uint16_t)(m->mem[(((uint32_t)m->cpu.seg[S_SS] << 4) + (uint16_t)(m->cpu.r[R_SP] + 4)) & 0xFFFFF] |
                                   m->mem[(((uint32_t)m->cpu.seg[S_SS] << 4) + (uint16_t)(m->cpu.r[R_SP] + 5)) & 0xFFFFF] << 8);
    static int log_requests = -1;
    if (log_requests < 0) log_requests = getenv("F117_SOUND_LOG") != NULL;   /* diagnostic: every request */
    if (g_side && g_hook_flight && g_speed_hook == ~0u && m->exec_hook_n < EXEC_HOOKS_LIVE_MAX) {
        const uint32_t at = ((uint32_t)m->cpu.seg[S_CS] << 4) + m->cpu.ip;
        if (m->mem[at & 0xFFFFF] == 0xEA) {
            g_speed_hook = m->exec_hook_n++;
            m->exec_hook[g_speed_hook].ip = (uint16_t)(m->mem[(at + 1) & 0xFFFFF] | m->mem[(at + 2) & 0xFFFFF] << 8);
            m->exec_hook[g_speed_hook].cs = (uint16_t)(m->mem[(at + 3) & 0xFFFFF] | m->mem[(at + 4) & 0xFFFFF] << 8);
        }
    }
    if (log_requests) fprintf(stderr, "[sound] id %u%s at clock %llu\n", (unsigned)id, g_mac && macsound_has(g_mac, id) ? " (has recording)" : "", (unsigned long long)m->cpu.icount);
    if (g_subtitles && id >= 41 && id <= 45) {                    /* the radio call as text, named by the request itself (every driver) */
        int words[3];
        const int n = macsound_speech_words(id, m->mem[0x46C], words);
        /* 43 is good or nice landing by a tick counter in the driver; a recording the host plays uses its own, the drivers' own are
         * heard by the detector (Roland, PC speaker), so only the Mac's choice is named here */
        if (n && (id != 43 || (g_mac && macsound_has(g_mac, id) && sp_choose(SP_SPEECH, SP_BIT(SP_MAC) | SP_BIT(SP_SPEAKER), g_source[SP_SPEECH]) == SP_MAC)))
            sub_call(&g_sub, words, n, (unsigned long)SDL_GetTicks());
    }
    if (id == 0 && g_mac) macsound_stop_all(g_mac);              /* stop: the DOS drivers silence everything, so do the recordings (a skipped cutscene's music) */
    if ((id == 24 || id == 25) && g_mac_engine && mac_effects() && macsound_has_resource(g_mac, 311) && macsound_has_resource(g_mac, 500) &&
        macsound_has_resource(g_mac, 312)) {                                      /* the Mac's engine: the DOS driver never starts its own */
        /* DOS asks for 24 again after effects that cut its engine note (a flare, for one); the Mac's engine plays on its own voice */
        const int running = macsound_resource_playing(g_mac, 500);
        if (id == 24) { if (!running) macsound_play_resource(g_mac, 311, 0, 500); }
        else { macsound_stop_resource(g_mac, 500); macsound_play_resource(g_mac, 312, 0, 0); }
        if (log_requests) fprintf(stderr, "[sound] id %u: Mac engine %s\n", (unsigned)id, id == 25 ? "312" : running ? "already running" : "311 then 500");
        m->cpu.r[R_AX] = 0;
        return 1;
    }
    const int has_mac = g_mac && macsound_has(g_mac, id);
    if (!has_mac && !g_side) return 0;
    const sp_kind kind = id == 3 || (id >= 36 && id <= 39) ? SP_MUSIC : id >= 41 && id <= 45 ? SP_SPEECH : SP_SOUND;
    /* Whichever DOS driver is loaded; with the AdLib sidecar (--adlib-effects) the loaded driver is Roland's and AdLib
     * is the sidecar's, so an effect the policy gives to AdLib goes there and music stays with Roland. */
    const unsigned dos_any = SP_BIT(SP_ROLAND) | SP_BIT(SP_ADLIB) | SP_BIT(SP_SPEAKER);
    const sp_source use = sp_choose(kind, (has_mac ? SP_BIT(SP_MAC) : 0) | dos_any, g_source[kind]);
    /* A request the host takes answers as the driver does: the driver's entry 1 returns its handler's result in AX, and the one
     * caller that reads it is the busy-poll (id 2: START, END and PLAYER loop `or ax, ax; jne` until the driver says 0), which is
     * never taken here. Every other call site ignores AX (checked over all of them, docs/sound-code-proof.md), so 0 is right. */
    if (use == SP_MAC) {
        const int played = macsound_play_tick(g_mac, id, m->mem[0x46C]);
        if (played) m->cpu.r[R_AX] = 0;
        if (log_requests && played) fprintf(stderr, "[sound] id %u: Mac recording %d\n", (unsigned)id, macsound_resource(id));
        return played;
    }
    /* The hybrid rule (owner): sound effects are AdLib's, music is Roland's. Ids 4 to 35 are the effects (flight, the front end's picks
     * and marks, the weapons page); id 0 (stop) reaches both drivers; the busy-poll (2), the music (3, 36 to 39), the release (40) and
     * the speech (41 to 45) stay with the driver that is loaded. */
    if (g_side && id == 0) side_request(m, 0);
    if (use == SP_ADLIB && g_side && id >= 4 && id <= 35) {
        side_request(m, id);
        m->cpu.r[R_AX] = 0;
        return 1;
    }
    g_stub_passed = id; g_stub_passed_at = m->cpu.icount;      /* the native driver gets this one: its entry hook must not mirror it too */
    return 0;
}
static sp_source parse_source_option(const char *flag, const char *v)
{
    if (!strcmp(v, "dos")) return SP_ADLIB;          /* any DOS driver: the Mac recording is not taken */
    const int s = sp_parse_source(v);
    if (s < 0 || s == SP_ROLAND || s == SP_ADLIB || s == SP_SPEAKER) {
        fprintf(stderr, "%s takes default, mac or dos\n", flag);
        exit(2);
    }
    return (sp_source)s;
}
static int g_sub_p61;
static int g_crt, g_crt_mask, g_crt_glow;   /* --crt, --crt-mask, --crt-glow: scanlines, the phosphor mask, the glow on the finished picture (crt.h) */
static int g_crt_scanlines = 50;            /* --crt-scanlines 0|25|50|75|100: GPU CRT scanline gap depth (%) */
static int g_crt_lines = 200;               /* --crt-lines 200|240|400|480: virtual CRT scanline count */
static int g_crt_beam = 1;                  /* --crt-beam sharp|soft|bloom: 0=sharp, 1=soft, 2=bloom */
static int g_crt_mask_type = 1;             /* --crt-mask-type aperture|slot|shadow: 1=aperture, 2=slot, 3=shadow */
static int g_crt_brightness = 115;          /* --crt-brightness 100|115|130|145: OLED brightness compensation (%) */
static int g_crt_curve = 0;                 /* --crt-curve off|subtle|medium: 0=off, 1=subtle, 2=medium */
static SDL_GPUDevice *g_crt_gpu_dev;
static SDL_GPUShader *g_crt_gpu_shader;
static SDL_GPURenderState *g_crt_gpu_state;
/* --shader PRESET.slangp: a RetroArch shader preset through librashader (rashader.h), Original presentation;
 * --shader-params "name=value;name=value" sets its parameters. It replaces the built-in CRT while it runs. */
static rashader *g_rashader;
static char g_shader_path[1024], g_shader_params[16384];
static int g_shader_lines = 400;             /* --shader-lines N: a detailed picture is box-filtered down to N lines before the preset (0: the full picture) */
static int g_shader_all = 1;                 /* --shader-pictures all|original: the preset on every picture, or on the Original picture only */
static int g_shader_used;                   /* the last picture went through the preset (the Tab shot reads it back) */
static void shader_apply_params(void)
{
    char *buf = SDL_strdup(g_shader_params);
    if (!buf) return;
    for (char *tok = strtok(buf, ";"); tok; tok = strtok(NULL, ";")) {
        char *eq = strchr(tok, '=');
        if (!eq) continue;
        *eq = 0;
        while (*tok == ' ') tok++;
        if (!rashader_set_param_named(g_rashader, tok, (float)atof(eq + 1)))
            if (rashader_param_count(g_rashader)) fprintf(stderr, "[shader] the preset has no parameter %s (or it already holds that value)\n", tok);
    }
    SDL_free(buf);
}
static void shader_init(SDL_Renderer *ren)
{
    if (!g_shader_path[0] || g_rashader) return;
    char why[400];
    g_rashader = rashader_open(ren, g_shader_path, why, sizeof why);
    if (!g_rashader) { fprintf(stderr, "[shader] RetroArch preset off: %s\n", why); return; }
    if (g_crt || g_crt_mask || g_crt_glow || g_crt_curve > 0) fprintf(stderr, "[shader] the built-in CRT effect is off while the RetroArch preset runs\n");
    rashader_set_virtual_lines(g_rashader, g_shader_lines);
    shader_apply_params();
}

typedef struct {
    float dst_x, dst_y, dst_w, dst_h;
    float uv_sx, uv_sy, texel_x, texel_y;
    float crt_on, virt_lines, scan_str, beam;
    float mask_type, brightness, glow, curve;
} crt_gpu_uniforms;

static int crt_any_active(void) { return g_crt || g_crt_mask || g_crt_glow || g_crt_curve > 0; }

static void gpu_crt_init(SDL_Renderer *ren)
{
    if (!g_gpu_present || !ren || g_crt_gpu_state) return;
    SDL_GPUDevice *dev = SDL_GetGPURendererDevice(ren);
    if (!dev) return;
    const char *base = SDL_GetBasePath();
    size_t sz = 0;
    SDL_GPUShaderFormat format;
    void *code = gpu_program_load(dev, base ? base : ".", "gpu_crt", &sz, &format);
    if (!code) { fprintf(stderr, "[gpu-crt] cannot load gpu_crt beside the program (%s): fallback to CPU filter\n", runlog_path(SDL_GetError())); return; }
    SDL_GPUShaderCreateInfo sci;
    memset(&sci, 0, sizeof sci);
    sci.code = (const Uint8 *)code;
    sci.code_size = sz;
    sci.entrypoint = gpu_program_entry(format, "main");
    sci.format = format;
    sci.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    sci.num_samplers = 1;
    sci.num_uniform_buffers = 1;
    SDL_GPUShader *sh = SDL_CreateGPUShader(dev, &sci);
    SDL_free(code);
    if (!sh) { fprintf(stderr, "[gpu-crt] SDL_CreateGPUShader: %s\n", SDL_GetError()); return; }
    SDL_GPURenderStateCreateInfo rci;
    memset(&rci, 0, sizeof rci);
    rci.fragment_shader = sh;
    SDL_GPURenderState *st = SDL_CreateGPURenderState(ren, &rci);
    if (!st) {
        fprintf(stderr, "[gpu-crt] SDL_CreateGPURenderState: %s\n", SDL_GetError());
        SDL_ReleaseGPUShader(dev, sh);
        return;
    }
    g_crt_gpu_dev = dev;
    g_crt_gpu_shader = sh;
    g_crt_gpu_state = st;
}
static int g_colourblind;             /* --colourblind: the colour-blind filter on the finished picture (colourblind.h) */
/* controller buttons acting as keys (--pad-keys, controls.h): the button, the key it presses, and whether it is held now */
#define PAD_KEYS_MAX 16
static struct { int button; SDL_Scancode key; int held; } g_padkeys[PAD_KEYS_MAX];
static int g_npadkeys;
static controls_config g_pad;         /* controller mapping (controls.h), from the INI file */
static joymap_config g_jm;             /* joysticks, throttles, pedals and switches (joymap.h), from the INI file and options */
/* Every connected joystick or controller, in the order they arrived; the first is "the controller" of the pad-* settings. */
#define JOY_DEVICES 16
static struct { SDL_JoystickID id; SDL_Joystick *joy; SDL_Gamepad *pad; char name[JM_DEVICE_NAME]; int ordinal; } g_dev[JOY_DEVICES];
static int g_ndev;
static uint64_t g_calib_until;         /* live port readings wait until SETUP's scripted calibration is over (machine clock) */
static int g_setup_hide;               /* SETUP is being answered by us: its text screen is not shown */
static uint64_t g_setup_icount;        /* when SETUP.EXE loaded */
static int g_stick_yes;                /* SETUP was told there is a joystick (joymap.h) */
static int g_keystick_held, g_keystick_x, g_keystick_y;   /* the held arrow and keypad keys, and the stick position they make */
static int g_firehold[2], g_jkheld[JM_MAX_KEYS];
static uint16_t g_vgame_ds;            /* VGAME's data segment while it runs (load segment + 1E42h), else 0 */
static uint32_t *g_crt_buf; static size_t g_crt_cap;

/* The picture as the display should get it: with --crt, the scanline filter, and with --colourblind the colour filter, applied to a copy. */
/* 0: the readback path (no GPU renderer, or the compositor off); 1: draw the compositor's texture with no readback; 2: the same and also read it back into g_wpix, because something reads
 * the pixels (a CRT filter, the colour-blind filter, a frame hash, F117_PRESENT_SHOTS, the verification) */
static int gpu_tex_mode(void)
{
    if (!g_gpu_present) return 0;
    /* The worker checker compares g_wpix before presentation, so its first
     * composite must populate that buffer as well as the GPU texture. */
    if ((!g_crt_gpu_state && crt_any_active()) || g_colourblind || getenv("F117_PRESENT_HASH_FROM") || getenv("F117_PRESENT_SHOTS") || getenv("F117_WORKER_COMPOSE_CHECK")) return 2;
    return 1;
}

static const uint32_t *crt_view_cpu(const uint32_t *px, int w, int h, int with_crt)
{
    const int do_crt = with_crt && (g_crt || g_crt_mask || g_crt_glow);
    if (!do_crt && !g_colourblind) return px;
    if ((size_t)w * h > g_crt_cap) {
        free(g_crt_buf);
        g_crt_buf = (uint32_t *)malloc((size_t)w * h * 4);
        g_crt_cap = g_crt_buf ? (size_t)w * h : 0;
    }
    if (!g_crt_buf) return px;
    const uint32_t *cur = px;
    if (do_crt && g_crt_glow) { crt_glow(cur, g_crt_buf, w, h); cur = g_crt_buf; }
    if (do_crt && g_crt) { crt_scanlines(cur, g_crt_buf, w, h); cur = g_crt_buf; }
    if (do_crt && g_crt_mask) { crt_mask(cur, g_crt_buf, w, h); cur = g_crt_buf; }
    if (g_colourblind) colourblind_apply(cur, g_crt_buf, w, h, g_colourblind);
    return g_crt_buf;
}
static const uint32_t *crt_view(const uint32_t *px, int w, int h) { return crt_view_cpu(px, w, h, 1); }
/* With a RetroArch preset on, the preset reads the CPU picture, so the 4:3 texture is not drawn and its upload was a second copy of
 * every frame. It is left owed (the size here) and made only if the picture is drawn without the preset after all. */
static struct { int w, h; } g_due_tex, g_due_fine;
static void upload_due(SDL_Texture *t, const uint32_t *px, int *w, int *h)
{
    if (!*w) return;
    SDL_Rect r = { 0, 0, *w, *h };
    SDL_UpdateTexture(t, &r, crt_view_cpu(px, *w, *h, g_crt_gpu_state == NULL), *w * 4);
    *w = *h = 0;
}
static const uint8_t *g_fine;         /* the finer picture to show, or NULL */
static FILE *g_present_log;           /* --present-log */
#define TIMING_BUF (32u << 20)        /* the timing files stay in memory until the run ends: a write to a busy hard disk (15 to 480 ms seen) would be measured as a hitch of the game (R101) */

/* With --present interp the in-between picture is drawn one host frame ahead
 * on a worker thread (planned for the clock a frame on), while the main thread
 * runs the machine, collects the replay and shows the picture drawn last
 * frame. The worker only reads the published steps; the main thread publishes
 * new ones only while the worker is idle (docs/presentation.md). */
typedef struct {
    int busy;
    int set;                              /* the GPU compositor's buffer set this picture uses (pipeline: alternates) */
    int a_ok, a_released, a_done, b_released;   /* pipeline: the setup stage's result and where the picture is in its two stages */
    int rel_mark;                         /* pipeline: how many steps were queued for release when the picture was planned */
    remaster_live *rl;                    /* pipeline: the scene instance this picture was committed into (its setup and its composite read this one) */
    drawlive_plan plan;
    uint64_t plan_clock;
    Uint64 timing_id, planned_ns, copy_ns, view_clock;
    int late_flash_palette;
    present_frame frame;
    int got;
    int mac;                              /* the Macintosh picture of this plan (maclook.h), as its ticket + 1; 0: none */
    int ww, composed;                     /* the wide picture's width the composite is to use; whether the worker composed this picture */
    const uint8_t *fine;                  /* the composed picture (g_rbuf), when composed */
} present_worker;
static present_worker g_pws[2];
static uint64_t g_present_plan_age;
static present_worker *g_pwc = &g_pws[0];
#define g_pw (*g_pwc)
/* The threads and their queues. Legacy (no pipeline): one thread does a picture's setup, picture step and compose. Pipeline: `sthread` does the setup (stage A) of the newest
 * picture while `thread` does the picture step and compose (stage B) of the one before; the main thread shows the picture B finished, one frame later than the legacy order. */
static struct {
    SDL_Thread *thread, *sthread;
    SDL_Semaphore *go, *done, *sgo, *sdone;
    int rotate_buffers, overlap_copy;
    int quit;
    int bq[8], bh, bt, aq[8], ah, at;
    int fifo[2], nfifo, jobs;             /* the pictures in flight, oldest first, by slot; how many have been planned */
} g_pwx;
static int g_pw_pending;               /* a job is planned and not yet released to the worker: it is released just before the present call, after the main thread has uploaded the previous picture (the composite fills buffers the upload reads) */
/* Pipeline: the newest picture's stage A (its setup) starts as soon as its plan is filled in: it reads only its own scene and palette, not the buffers the main thread uploads from. */
static int g_a_new;                   /* a stage A was started this iteration */
static void pw_release_a(void)
{
    if (g_pipe && g_pw_pending && g_pwx.nfifo > 0) {
        const int s = g_pwx.fifo[g_pwx.nfifo - 1];
        g_pw_pending = 0; g_a_new = 1;
        g_pws[s].a_released = 1;
        g_pwx.aq[g_pwx.at++ & 7] = s;
        SDL_SignalSemaphore(g_pwx.sgo);
    }
}
/* block: at the end of the iteration, wait for the oldest unreleased picture's own stage A before releasing its stage B (the next picture's A is already queued behind it); elsewhere B is released only when A is already known to be finished. */
static void pw_release_ex(int block)
{
    if (!g_pipe) { if (g_pw_pending) { g_pw_pending = 0; g_pw_release_ns = SDL_GetTicksNS(); SDL_SignalSemaphore(g_pwx.go); } return; }
    pw_release_a();
    for (int i = 0; i < g_pwx.nfifo; i++) {         /* stage B, in order, for the first picture not yet released: once its own stage A has finished (waited for here: the next picture's scene is committed without waiting for it) */
        present_worker *w = &g_pws[g_pwx.fifo[i]];
        if (w->b_released) continue;
        if (block && g_a_new && i == g_pwx.nfifo - 1) break;     /* the picture whose setup was released this iteration: its finish goes out next iteration, so the setups overlap the finishes */
        if (block && !w->a_done && w->a_released) { SDL_WaitSemaphore(g_pwx.sdone); w->a_done = 1; }      /* setups finish in the order they were released */
        if (w->a_done) {
            /* The flash's DAC entry cycles while the picture waits for composition. */
            if (w->late_flash_palette) {
                const uint8_t *dac = H.m.scan_valid ? H.m.scan_dac : H.m.dac_display;
                memcpy(w->frame.dac + 3 * 0x0D, dac + 3 * 0x0D, 3);
            }
            w->b_released = 1;
            g_pwx.bq[g_pwx.bt++ & 7] = g_pwx.fifo[i];
            SDL_SignalSemaphore(g_pwx.go);
        }
        break;
    }
}
/* Stage A of the pipeline (on its own thread): the GPU compositor's setup for the scene committed for this picture, the same call the legacy worker makes first. */
static void pw_release(void) { pw_release_ex(0); }

/* The copy ahead (R101; since 19 Dec off at 60 Hz, where it added one frame of latency and 4K holds 60 on all eight flights without it, and on with High-refresh; F117_COPY_AHEAD=1/0 forces it): the render copy of the next picture runs on its own thread. At the end of a pass that
 * handed a picture to the worker, the main thread publishes and plans the next picture as the early copy would at the start of the next pass, and this thread runs
 * its copy while the main thread presents and runs the game's next step; the next pass takes the finished copy where the early copy ran. For a given clock the
 * plan and so the copy are the same as without it; the picture is drawn one pass later. The copy works on snapshot machines and writes only its record list and
 * the copy's scene instance; the main thread waits for it (copy_ahead_drain) before anything that changes what a copy reads: a seek, a live setting, the end. */
static struct {
    SDL_Thread *thread;
    SDL_Semaphore *go, *done;
    drawlive_plan plan;
    present_frame frame;                  /* the machine's frame the plan was made from: the worker draws the copy with it (its palette), as the default pairs a plan with its own pass's frame */
    int busy, quit, ww, valid, used;
    int ahead;                            /* the copy ahead (one frame older); without it the thread makes every copy when asked, and on time (copy_ontime_start) */
    int ontime;                           /* the copy in flight was planned for the next pass's own clock */
    uint64_t clock;                       /* the machine's clock when the copy in flight was planned */
    Uint64 planned_ns;
    double ms;                            /* the last copy's own time */
} g_ca;
typedef struct {
    SDL_Thread *thread;
    SDL_Semaphore *go, *done;
    drawlive_plan plan;
    present_frame frame;
    int id, buf, quit, ww, valid;
    Uint64 planned_ns;
    double ms;
} ca2_slot;
static struct {
    int on, head, count, next_buf, used, used_buf;
    Uint64 used_planned_ns;
    double used_ms;
    present_frame used_frame;
    ca2_slot slot[2];
    rerun_list rlist[3];
} g_ca2;
static int copy_ahead2_main(void *u);
static int copy_ahead_main(void *u)
{
    (void)u;
    for (;;) {
        SDL_WaitSemaphore(g_ca.go);
        if (g_ca.quit) break;
        const uint64_t t0 = SDL_GetTicksNS();
        remaster_live_ignore_palette_override(1);   /* the worker may be composing with its frame's palette override (as the early copy) */
        const stall_mark sm = stall_begin();
        drawlive_prepare_rerun(&g_live, &g_ca.plan);
        stall_end(&sm, "render copy");
        remaster_live_ignore_palette_override(0);
        g_ca.ms = (double)(SDL_GetTicksNS() - t0) / 1e6;
        SDL_SignalSemaphore(g_ca.done);
    }
    return 0;
}
/* --mac-graphics, live. Original has no observer of its own; while this is on it has the one that takes the states. */
static void mac_graphics_set(int on)
{
    if (on == maclook_wanted()) return;
    maclook_enable(on);
    if (on && !maclook_available()) mac_files_note();
    if (!g_replay && maclook_available()) {
        if (!on) maclook_original_stop();
        observe_set(on ? maclook_original_observer(H.mem) : NULL);
    }
}

/* Wait for a copy in flight; its result is not used (the next pass plans and copies afresh). */
static void copy_ahead_drain(void)
{
    if (g_ca.busy) { SDL_WaitSemaphore(g_ca.done); g_ca.busy = 0; }
    g_ca.valid = 0;
    while (g_ca2.count > 0) {
        SDL_WaitSemaphore(g_ca2.slot[g_ca2.head].done);
        g_ca2.slot[g_ca2.head].valid = 0;
        g_ca2.head = (g_ca2.head + 1) & 1;
        g_ca2.count--;
    }
}
static int pw_a_applies(const present_worker *w)
{
    return g_gpu && g_pw_compose && g_rlive_copy && w->ww && !compose_skipped() && (w->plan.rerun_ready || w->plan.rerun_inline || w->plan.stage2);
}
static int present_setup_main(void *u)
{
    if (g_remaster) remaster_live_warmup();
    (void)u;
    for (;;) {
        SDL_WaitSemaphore(g_pwx.sgo);
        if (g_pwx.quit) break;
        present_worker *w = &g_pws[g_pwx.aq[g_pwx.ah++ & 7]];
        gpu_compose_use_set(w->set);
        w->a_ok = 0;
        const char *late_resolve = w->late_flash_palette ? getenv("F117_STAGE2_LATE_RESOLVE") : NULL;
        if ((!w->late_flash_palette || (late_resolve && atoi(late_resolve))) && pw_a_applies(w)) {
            const Uint64 a0 = SDL_GetTicksNS();
            remaster_live_set_palette_thread(w->frame.dac);
            w->a_ok = remaster_live_gpu_begin_ex(w->rl ? w->rl : g_rlive_copy, &H.m, g_scale, w->ww, w->late_flash_palette);
            remaster_live_set_palette_thread(NULL);
            {   /* F117_SETUP_TIMING=1 (diagnostic): how long the setup stage takes, and how often it is over 12 ms */
                static int on = -1; static double sum, worst; static unsigned n, over;
                if (on < 0) on = getenv("F117_SETUP_TIMING") != NULL;
                if (on) {
                    const double ms = (double)(SDL_GetTicksNS() - a0) / 1e6;
                    sum += ms; if (ms > worst) worst = ms; if (ms > 12.0) over++;
                    {   /* F117_SETUP_SLOW=MS: each setup longer than that, with its phases (the first 80 lines) */
                        static double slow_ms = -2, last_end = 0; static unsigned slow_n;
                        const double since_prev = last_end > 0 ? (double)a0 / 1e6 - last_end : 0.0; last_end = (double)SDL_GetTicksNS() / 1e6;
                        if (slow_ms == -2) { const char *e = getenv("F117_SETUP_SLOW"); slow_ms = e ? atof(e) : -1; }
                        if (slow_ms > 0 && ms > slow_ms && slow_n < 80) {
                            double ph[9], rec, recn; gpu_compose_last_phases(ph); remaster_live_last_record(&rec, &recn); slow_n++;
                            fprintf(stderr, "[setup-slow] picture %u clock %llu: %.1f ms = record %.1f (%.0f records) + classify %.1f + bin %.1f + pack %.1f + buffers %.1f + copy %.1f; %.0f triangles, %.1f MB; acquire %.1f, submit %.1f; %.1f ms since the previous setup ended\n",
                                    n + 1, (unsigned long long)H.m.cpu.icount, ms, rec, recn, ph[0], ph[1], ph[2], ph[3], ph[4], ph[5], ph[6], ph[7], ph[8], since_prev);
                        }
                    }
                    if (++n % 60 == 0) fprintf(stderr, "[setup] %u pictures: mean %.2f ms, worst %.2f, %u over 12 ms\n", n, sum / n, worst, over);
                }
            }
        }
        SDL_SignalSemaphore(g_pwx.sdone);
    }
    return 0;
}
static uint64_t g_frame_ips;          /* guest clocks in one host frame */

/* R167: eight colours, 98h to 9Fh, belong to the cockpit's picture when one is up and to the jet in the views from outside (1039:0000 / 009D / 00B7). The picture
 * is a step or two older than the machine whose palette it is shown with, so after a change of view the last pictures of the old view had the new one's colours (the jet
 * light green for four pictures before the cockpit came back). They get the eight as they stood at the end of the step they are drawn from, which is the start of the next
 * one; with no next one, its own start's, unless that step itself changes the view ([C0A6] is the view asked for, [2E7A] the one up). [368C] says whether a cockpit is up;
 * the game sets it before the colours. */
static void view_colours(present_frame *f, const drawlive_plan *plan)
{
    static int on = -1; if (on < 0) { const char *e = getenv("F117_CLEAN_CUTS"); on = !(e && atoi(e) == 0); }      /* (rerun_clean_cuts answers during a copy only) */
    if (!on || !g_remaster || !g_vgame_ds || f->text || plan->kind < PLAN_OLDER) return;
    const int next = plan->kind != PLAN_NEWER && plan->sb >= 0 && plan->sb < DRAWLIVE_POOL && plan->sb != plan->sa && g_live.step[plan->sb].have_compose &&
                     g_live.step[plan->sb].snap.valid && g_live.step[plan->sb].snap.mem;
    const int slot = plan->kind == PLAN_NEWER || next ? plan->sb : plan->sa;
    if (slot < 0 || slot >= DRAWLIVE_POOL) return;
    const drawlive_step *s = &g_live.step[slot];
    if (!s->have_compose || !s->snap.valid || !s->snap.mem) return;
    const uint8_t *was = s->snap.mem + (((uint32_t)g_vgame_ds << 4) & 0xFFFFF), *now = H.m.mem + (((uint32_t)g_vgame_ds << 4) & 0xFFFFF);
    if (!memcmp(was + 0x368C, now + 0x368C, 2) || (!next && memcmp(was + 0x2E7A, was + 0xC0A6, 2))) return;
    memcpy(f->dac + 3 * 0x98, s->snap.m.dac_display + 3 * 0x98, 3 * 8);
}

/* Plan once per displayed picture. A late worker can yield back to the game
 * loop while this copy is running. Its snapshot and palette remain paired. */
static void copy_ahead2_start(const present_frame *fresh, int timed)
{
    if (!g_ca2.on || g_ca2.count >= 2 || g_s2.scene || !g_remaster || !g_rlive || !g_rlive_copies[2] ||
        g_scale < 1 || g_live.check || !g_live.defer_release) return;
    const int ww = wide_width();
    if (ww != g_pw.ww || (ww && (!g_wtex || !g_wpix || g_ww != ww))) return;
    ca2_slot *s = &g_ca2.slot[(g_ca2.head + g_ca2.count) & 1];
    drawlive_publish(&g_live);
    if (!drawlive_plan_interp(&g_live, &H.m, fresh, H.m.cpu.icount + (g_age ? g_frame_ips : 0), &s->plan)) return;
    s->buf = g_ca2.next_buf;
    g_ca2.next_buf = (g_ca2.next_buf + 1) % 3;
    s->planned_ns = timed ? SDL_GetTicksNS() : 0;
    s->frame = *fresh;
    rerun_set_wide(ww ? ww * 130 / (320 * g_scale) : 100);
    s->ww = ww; s->valid = 1;
    g_ca2.count++;
    SDL_SignalSemaphore(s->go);
}
/* May the copy of the next picture start here? Not during a replay's seek, except at its end: with two copies in flight (High refresh), both threads and all
 * three record lists make their first copies, which are slow, over the last steps of the seek (a fifth of a second of the game each) and not in the first pictures after it. */
static int copy_ahead_seek_ok(uint64_t seek_target)
{
    const uint64_t left = g_ca2.on ? H.m.ips * 8 / 5 : 2000000ull;
    return !seek_target || H.m.cpu.icount + left >= seek_target;
}
/* When time is short (R101, 30 Dec). The late-picture check (issue #4) comes before the copy, so the copy waited for the worker: one after the other they fit a
 * refresh only while both are short. When the last pictures' drawing and copy together would not, the main thread makes the next picture's copy while the worker
 * still draws, as the early copy did before that check, and leaves it where the copy ahead leaves its own. At all other times the plan is made as late as before. */
static struct { double draw_ms, copy_ms; int left, off, count; } g_tight = { .off = -1 };      /* draw_ms: the worker's, read after its "done" */
/* The copy on time (R192): when the game's step and the copy together take half a refresh or more on the main thread, or the above holds, the copy is made on its own
 * thread while the main thread presents and runs the game's step. It adds no delay: it is planned for the clock the next pass will have, where the copy ahead is
 * planned for the clock the pass has now. All copies are made on that thread, so what it keeps between copies (model templates, sizes) is there when it is needed. */
static struct { int mode, left; uint64_t last_clock, step; unsigned made, held, refused; } g_ontime = { .mode = -1 };      /* mode: F117_ONTIME_COPY: 0 off, 1 when time is short, 2 always */
static void tight_note(double refresh_ms, double game_ms)
{
    if (g_tight.off < 0) { const char *e = getenv("F117_TIGHT_COPY"); g_tight.off = e && !atoi(e); }
    if (g_tight.draw_ms + g_tight.copy_ms > refresh_ms - 3.0) g_tight.left = 60;               /* (3: the game's step, the present call, some room) */
    else if (g_tight.left) g_tight.left--;
    if (g_tight.left || g_ontime.mode == 2 || game_ms + g_tight.copy_ms > refresh_ms * 0.5) g_ontime.left = 120;
    else if (g_ontime.left) g_ontime.left--;
}
/* A copy now, on the copy's thread, waited for. */
static void copy_now(drawlive_plan *plan)
{
    if (!g_ca.thread || g_ca.ahead || g_ca.busy) { drawlive_prepare_rerun(&g_live, plan); return; }
    g_ca.plan = *plan;
    SDL_SignalSemaphore(g_ca.go);
    SDL_WaitSemaphore(g_ca.done);
    *plan = g_ca.plan;
}
/* At the end of a pass that handed a picture to the worker. step: how far the machine's clock will have gone by the next pass. */
static void copy_ontime_start(const present_frame *fresh, int timed, uint64_t step)
{
    if (!g_ontime.left || !g_ca.thread || g_ca.ahead || g_ca2.on || g_ca.busy || g_s2.scene || !g_remaster || !g_rlive || !g_rlive_copy ||
        g_scale < 1 || g_live.check || !g_live.defer_release) return;
    const int ww = wide_width();
    if (ww != g_pw.ww || (ww && (!g_wtex || !g_wpix || g_ww != ww))) return;
    drawlive_publish(&g_live);
    if (!drawlive_plan_lead(&g_live, &H.m, fresh, H.m.cpu.icount + (g_age ? g_frame_ips : 0), step, &g_ca.plan)) { g_ontime.held++; return; }
    g_ca.planned_ns = timed ? SDL_GetTicksNS() : 0;
    rerun_set_wide(ww ? ww * 130 / (320 * g_scale) : 100);
    g_ca.clock = H.m.cpu.icount;
    g_ca.ww = ww; g_ca.valid = 1; g_ca.busy = 1; g_ca.ontime = 1;
    if (++g_ontime.made % 300 == 0 && getenv("F117_COPY_AHEAD_LOG"))
        fprintf(stderr, "[on-time copy] %u copies beside the game's step, %u not started (the next step was needed), %u not used; the last %.2f ms, the worker %.2f\n",
                g_ontime.made, g_ontime.held, g_ontime.refused, g_ca.ms, g_tight.draw_ms);
    SDL_SignalSemaphore(g_ca.go);
}
static void tight_copy(const present_frame *fresh, int timed)
{
    if (!g_tight.left || g_tight.off || g_ca.ahead || g_ca2.on || g_ca.busy || g_s2.scene || !g_remaster || !g_rlive || !g_rlive_copy ||
        g_scale < 1 || g_live.check || !g_live.defer_release) return;
    const int ww = wide_width();
    if (ww != g_pw.ww || (ww && (!g_wtex || !g_wpix || g_ww != ww))) return;
    if (!g_ca.done && !(g_ca.done = SDL_CreateSemaphore(0))) return;
    drawlive_publish(&g_live);
    if (!drawlive_plan_interp(&g_live, &H.m, fresh, H.m.cpu.icount + (g_age ? g_frame_ips : 0), &g_ca.plan)) return;
    const uint64_t t0 = SDL_GetTicksNS();
    g_ca.planned_ns = timed ? t0 : 0;
    g_ca.frame = *fresh;
    rerun_set_wide(ww ? ww * 130 / (320 * g_scale) : 100);
    remaster_live_ignore_palette_override(1);                   /* the worker may be composing with its frame's palette override */
    copy_now(&g_ca.plan);
    remaster_live_ignore_palette_override(0);
    g_tight.copy_ms = g_ca.ms = (double)(SDL_GetTicksNS() - t0) / 1e6;
    if (++g_tight.count % 300 == 0 && getenv("F117_COPY_AHEAD_LOG"))
        fprintf(stderr, "[tight-copy] %d copies made while the worker drew; the last %.2f ms, the worker %.2f\n", g_tight.count, g_ca.ms, g_tight.draw_ms);
    g_ca.clock = H.m.cpu.icount;
    g_ca.ww = ww; g_ca.valid = 1; g_ca.busy = 1; g_ca.ontime = 0;
    SDL_SignalSemaphore(g_ca.done);
}
static void copy_ahead_start(const present_frame *fresh, int timed)
{
    if (g_ca2.on) { copy_ahead2_start(fresh, timed); return; }
    if (!g_ca.ahead || g_ca.busy || g_s2.scene || !g_remaster || !g_rlive || !g_rlive_copy ||
        g_scale < 1 || g_live.check || !g_live.defer_release) return;
    const int ww = wide_width();
    if (ww != g_pw.ww || (ww && (!g_wtex || !g_wpix || g_ww != ww))) return;
    drawlive_publish(&g_live);
    if (!drawlive_plan_interp(&g_live, &H.m, fresh, H.m.cpu.icount + (g_age ? g_frame_ips : 0), &g_ca.plan)) return;
    g_ca.planned_ns = timed ? SDL_GetTicksNS() : 0;
    g_ca.frame = *fresh;
    rerun_set_wide(ww ? ww * 130 / (320 * g_scale) : 100);
    g_ca.ww = ww; g_ca.valid = 1; g_ca.busy = 1; g_ca.ontime = 0;
    SDL_SignalSemaphore(g_ca.go);
}

/* Distinct palettes, presented and scanned out, for the summary: a presentation that freezes the palette
 * shows one against the machine's many (the colour cycling of the gun rounds, fades). */
#define PAL_SET_MAX 1024
typedef struct { uint64_t h[PAL_SET_MAX]; int n; } pal_set;
static pal_set g_pal_shown, g_pal_scanned;
static void pal_note(pal_set *s, const uint8_t *dac)
{
    uint64_t h = 1469598103934665603ull;
    for (int i = 0; i < 768; i++) h = (h ^ dac[i]) * 1099511628211ull;
    for (int k = 0; k < s->n; k++) if (s->h[k] == h) return;
    if (s->n < PAL_SET_MAX) s->h[s->n++] = h;
}

/* Pipeline bookkeeping on the main thread. Which slot this iteration works on: the oldest picture in flight when its stage B has been released (its result is shown now), else the free slot (it takes the next picture). */
static void pw_select(void)
{
    int sel = 0;
    g_a_new = 0;
    if (g_pwx.nfifo > 0) sel = (g_pwx.nfifo == 2 || g_pws[g_pwx.fifo[0]].b_released) ? g_pwx.fifo[0] : g_pwx.fifo[0] ^ 1;
    g_pwc = &g_pws[sel];
}
/* Waits for the setup stage still running, if any (there is at most one: the newest picture's). */
static void pw_wait_a(void)
{
    for (int i = 0; i < g_pwx.nfifo; i++) {
        present_worker *w = &g_pws[g_pwx.fifo[i]];
        if (w->a_released && !w->a_done) { SDL_WaitSemaphore(g_pwx.sdone); w->a_done = 1; }
    }
}
/* R101: the game's picture made on its own thread while the worker starts the GPU's scene (the two share no data: the setup reads the render copy's
 * scene, the picture the steps' records; F117_PIPELINE's setup thread already ran them side by side). F117_PICTURE_THREAD=0 makes them one after the other. */
static struct { SDL_Thread *thread; SDL_Semaphore *go, *done; present_worker *w; int quit; } g_pic;
static int picture_main(void *u)
{
    (void)u;
    for (;;) {
        SDL_WaitSemaphore(g_pic.go);
        if (g_pic.quit) break;
        g_pic.w->got = drawlive_render(&g_live, &g_pic.w->plan, &g_pic.w->frame);
        SDL_SignalSemaphore(g_pic.done);
    }
    return 0;
}
static int present_worker_main(void *u)
{
    (void)u;
    present_worker *w = &g_pws[0];
    unsigned buffer_index = 0;
    /* Diagnostic CPU elapsed times; GPU execution overlaps these stages. */
    const char *timing_path = getenv("F117_WORKER_TIMING");
    FILE *timing = timing_path && *timing_path ? fopen(timing_path, "w") : NULL;
    if (timing) setvbuf(timing, NULL, _IOFBF, TIMING_BUF);
    unsigned long long timing_frame = 0;
    if (timing_path && *timing_path && !timing)
        fprintf(stderr, "[worker-timing] cannot open %s\n", timing_path);
    if (timing) fprintf(timing, "frame,got,composed,gpu_begin_ns,picture_ns,compose_ns,total_ns,gpu_wait_ns,gpu_span_ns,step,fence_ns,max_poll_ns,poll_ns,release_ns,readback_ns\n");
    for (;;) {
        SDL_WaitSemaphore(g_pwx.go);
        if (g_pwx.quit) break;
        if (g_pipe) {     /* stage B of the next picture in order; its setup (stage A) has finished */
            w = &g_pws[g_pwx.bq[g_pwx.bh++ & 7]];
            gpu_compose_use_set(w->set);
            g_apply_rl = w->rl;
            remaster_live_set_gpu_begun(w->rl ? w->rl : g_rlive_copy, w->a_ok);
        } else if (g_pwx.rotate_buffers && pw_a_applies(w)) {
            /* Reuse each scratch set only after its own fence. This gives
             * the preceding submission time to finish without queueing an
             * extra render copy or changing the swapchain limit. */
            gpu_compose_use_set(buffer_index++ & 1);
        }
        if (timing) {
            w->timing_id = ++timing_frame;
            gpu_compose_timing_frame(timing_frame);
        }
        const Uint64 work0 = SDL_GetTicksNS(), wt0 = timing ? work0 : 0;
        const int side = !g_pipe && g_pic.thread && pw_a_applies(w);
        if (side) { g_pic.w = w; SDL_SignalSemaphore(g_pic.go); }     /* the picture, meanwhile */
        if (!g_pipe && pw_a_applies(w)) {
            /* the GPU draws the scene (it needs none of the game's own picture) while this thread makes that picture below */
            remaster_live_set_palette(w->frame.dac);
            remaster_live_gpu_begin(g_rlive_copy, &H.m, g_scale, w->ww);
            remaster_live_set_palette(NULL);
        }
        const Uint64 wt1 = timing ? SDL_GetTicksNS() : 0;
        if (side) SDL_WaitSemaphore(g_pic.done);              /* picture_ns: then only what the picture took past the setup */
        else w->got = drawlive_render(&g_live, &w->plan, &w->frame);
        const Uint64 wt2 = timing ? SDL_GetTicksNS() : 0;
        w->composed = 0;
        if (w->got && g_pw_compose) {
            /* The Remastered composite of this picture, here and not on the machine's thread: it reads the rerun copy's frame (which no copy touches until the
             * main thread has waited for this job) and the frame's own palette. A picture from the live machine's frame is composed by the main thread. */
            remaster_live_set_palette(w->frame.dac);
            w->fine = remaster_apply_ex(g_live.shown_hi, w->frame.dac, w->ww, 1);
            remaster_live_set_palette(NULL);
            w->composed = w->fine != NULL;
        }
        if (timing) {
            const Uint64 wt3 = SDL_GetTicksNS();
            /* the GPU's share: how long compose blocked on the GPU fence, and the span from the scene's submission to that fence (overlapping the picture) */
            double gspan = 0.0;
            if (g_gpu) gpu_compose_times(g_gpu, NULL, &gspan, NULL);
            const double gwait = g_gpu ? gpu_compose_wait_ms(g_gpu) : 0.0;
            fprintf(timing, "%llu,%d,%d,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu\n", timing_frame, w->got, w->composed,
                    (unsigned long long)(wt1 - wt0), (unsigned long long)(wt2 - wt1),
                    (unsigned long long)(wt3 - wt2), (unsigned long long)(wt3 - wt0),
                    (unsigned long long)(gwait * 1e6), (unsigned long long)(gspan * 1e6), (unsigned long long)w->plan.newer,
                    (unsigned long long)(gpu_compose_fence_wait_ms() * 1e6), (unsigned long long)gpu_compose_max_poll_ns(),
                    (unsigned long long)gpu_compose_poll_ns(), (unsigned long long)gpu_compose_cleanup_ns(),
                    (unsigned long long)gpu_compose_readback_ns());   /* fence_ns: the begin's wait for the GPU to finish the set's previous picture (R101) */
        }
        g_tight.draw_ms = (double)(SDL_GetTicksNS() - work0) / 1e6 - (g_gpu ? gpu_compose_fence_wait_ms() : 0.0);
        SDL_SignalSemaphore(g_pwx.done);
    }
    if (timing) fclose(timing);
    return 0;
}

#define PAL_HELPERS 3
typedef struct {
    SDL_Thread *thread;
    SDL_Semaphore *go, *done;
    const uint32_t *pal;
    const uint8_t *src;
    uint32_t *dst;
    size_t from, to, width;
    int quit;
} pal_helper;
static pal_helper g_pal[PAL_HELPERS];

static void pal_rows(const uint32_t *pal, const uint8_t *src, uint32_t *dst, size_t from, size_t to)
{
    for (size_t k = from; k < to; k++) dst[k] = pal[src[k]];
}

static int pal_helper_main(void *u)
{
    pal_helper *p = (pal_helper *)u;
    for (;;) {
        SDL_WaitSemaphore(p->go);
        if (p->quit) break;
        pal_rows(p->pal, p->src, p->dst, p->from, p->to);
        SDL_SignalSemaphore(p->done);
    }
    return 0;
}

/* Helpers for the Remastered composite: a picture's rows are shared among them and the calling thread (remaster_live_set_parallel). */
#define PAR_HELPERS 15
typedef struct {
    SDL_Thread *thread;
    SDL_Semaphore *go, *done;
    void (*fn)(void *, int);
    void *arg;
    int part, quit;
} par_helper;
static par_helper g_par[PAR_HELPERS];
static par_helper g_cpar[PAR_HELPERS];                /* the render copy's own helpers (the far scenery's choosing), apart from the composite's */
static par_helper g_cpar2[PAR_HELPERS];
static F117_TLS par_helper *g_copy_pool;
static par_helper g_bpar[PAR_HELPERS];                /* the Stage 2 blend's own helpers: the scene copy may run on its own thread (F117_COPY_THREAD) beside the display loop */
static int copy_ahead2_main(void *u)
{
    ca2_slot *s = (ca2_slot *)u;
    g_copy_pool = s->id ? g_cpar2 : g_cpar;
    for (;;) {
        SDL_WaitSemaphore(s->go);
        if (s->quit) break;
        const uint64_t t0 = SDL_GetTicksNS();
        g_coll = g_rlive_copies[s->buf];
        remaster_live_ignore_palette_override(1);
        const stall_mark sm = stall_begin();
        drawlive_prepare_rerun_to(&g_live, &s->plan, &g_ca2.rlist[s->buf]);
        stall_end(&sm, s->id ? "render copy 1" : "render copy 0");
        remaster_live_ignore_palette_override(0);
        g_coll = NULL;
        s->ms = (double)(SDL_GetTicksNS() - t0) / 1e6;
        SDL_SignalSemaphore(s->done);
    }
    return 0;
}
static par_helper g_ppar[PAR_HELPERS];                /* the Stage 2 pairing thread's own helpers (a pool serves one caller at a time) */

static int par_helper_main(void *u)
{
    par_helper *p = (par_helper *)u;
    for (;;) {
        SDL_WaitSemaphore(p->go);
        if (p->quit) break;
        const stall_mark sm = stall_begin();
        p->fn(p->arg, p->part);
        stall_end(&sm, "helper");
        SDL_SignalSemaphore(p->done);
    }
    return 0;
}

static void par_run_on(par_helper *pool, void (*fn)(void *, int), void *arg, int parts)
{
    int used = 0;
    for (int h = 0; h < PAR_HELPERS && h + 1 < parts; h++) {
        par_helper *p = &pool[h];
        if (!p->thread) { fn(arg, h + 1); continue; }          /* no helper: this share is done here */
        p->fn = fn; p->arg = arg; p->part = h + 1;
        SDL_SignalSemaphore(p->go);
        used |= 1 << h;
    }
    fn(arg, 0);
    for (int h = 0; h < PAR_HELPERS; h++)
        if (used & (1 << h)) SDL_WaitSemaphore(pool[h].done);
}
static void par_run(void (*fn)(void *, int), void *arg, int parts) { par_run_on(g_par, fn, arg, parts); }
static void par_run_copy(void (*fn)(void *, int), void *arg, int parts) { par_run_on(g_copy_pool ? g_copy_pool : g_cpar, fn, arg, parts); }
static void par_run_pair(void (*fn)(void *, int), void *arg, int parts) { par_run_on(g_ppar, fn, arg, parts); }
static void par_run_blend(void (*fn)(void *, int), void *arg, int parts) { par_run_on(g_bpar, fn, arg, parts); }


/* The fine picture through the frame's palette, in bands on the helpers. */
static void convert_fine(const uint8_t *dac, const uint8_t *src, uint32_t *dst, size_t n)
{
    uint32_t pal[256];
    for (int k = 0; k < 256; k++) {
        pal[k] = palette_fade_colour(dac, (unsigned)k);   /* the dusk fade's colour while the entry fades, else v << 2 | v >> 4 */
    }
    const size_t width = (size_t)320 * (g_scale < 1 ? 1 : g_scale), rows = n / width;
    const size_t band = rows / (PAL_HELPERS + 1) * width;
    for (int h = 0; h < PAL_HELPERS; h++) {
        pal_helper *p = &g_pal[h];
        const size_t from = band * (size_t)h, to = band * (size_t)(h + 1);
        if (!p->thread) { pal_rows(pal, src, dst, from, to); continue; }       /* no helper: this band is done here */
        p->pal = pal; p->src = src; p->dst = dst; p->from = from; p->to = to;
        SDL_SignalSemaphore(p->go);
    }
    pal_rows(pal, src, dst, band * PAL_HELPERS, n);
    for (int h = 0; h < PAL_HELPERS; h++)
        if (g_pal[h].thread) SDL_WaitSemaphore(g_pal[h].done);
}

/* ---- machine hooks ------------------------------------------------------ */

static void on_opl(void *u, uint64_t icount, uint8_t reg, uint8_t val)
{
    (void)u;
    const uint64_t t0 = g_loop_timing ? SDL_GetPerformanceCounter() : 0;
    if (H.audio) {
        sp_kind kind = SP_SOUND;
        if (g_driver == 'A' && reg >= 0xb0 && reg <= 0xb5 && (val & 32)) {
            /* ASOUND stores the initial score pointer in each voice at +0Eh.
             * Music tables flank the effects table. Channels 6-8 carry effects. */
            unsigned tune = sound_word(0x190a + (reg - 0xb0) * 0x1e + 14);
            if ((tune >= 0x766 && tune <= 0xe24) || (tune >= 0xfe0 && tune <= 0x154c)) kind = SP_MUSIC;
        }
        /* R118: the sample byte a speech level was made from - carried by D2's scheduled writes, or, in ASOUND's own loop (its OUT at
         * CS:0D4Ch, file offset 28ACh), still under DS:SI. D107 plays the speech at the speaker driver's pitch. */
        if (g_driver == 'A' && reg == 0x43) {
            if (H.m.opl_src) audio_speech_source(H.audio, (uint8_t)(H.m.opl_src - 1));
            else if (H.m.cpu.ip == 0x0D4C || H.m.cpu.ip == 0x0D4D)
                audio_speech_source(H.audio, H.m.mem[(((unsigned)H.m.cpu.seg[S_DS] << 4) + H.m.cpu.r[R_SI]) & 0xfffff]);
            audio_set_speech_pitch(H.audio, fixes_is_on("D107"));
        }
        audio_opl_voice(H.audio, icount, reg, val, kind);
    }
    if (g_loop_timing) { g_lt_hook[0] += SDL_GetPerformanceCounter() - t0; g_lt_calls[0]++; }
}

static void on_speaker(void *u, uint64_t icount)
{
    (void)u;
    const uint64_t t0 = g_loop_timing ? SDL_GetPerformanceCounter() : 0;
    if (g_loop_timing) g_lt_calls[1]++;
    if (H.audio) {
        audio_speaker(H.audio, &H.m, icount);
        if (g_driver == 'I' && (H.m.port61 & 3) == 3 && H.m.pit[2].mode != 0) {
            /* The single ISOUND voice stores its current sequence at DS:37h. */
            unsigned tune = sound_word(0x37);
            audio_speaker_music(H.audio, tune == 0x25d || tune == 0x13f2 || tune == 0x17f4 || tune == 0xeac);
        }
    }
    if (g_loop_timing) g_lt_hook[1] += SDL_GetPerformanceCounter() - t0;
    if (g_sub.ready) {          /* the radio calls as text: the counts written to PIT counter 2 in mode 0 */
        const uint8_t p61 = H.m.port61 & 3;
        if (p61 != g_sub_p61) g_sub_p61 = p61;
        else if (!H.m.pit[2].null_count && H.m.pit[2].mode == 0 && p61 == 3)
            sub_count(&g_sub, H.m.pit[2].reload, (unsigned long)SDL_GetTicks());
    }
}

static bgwrite g_bgw;                  /* the input recording, the health lines and the few mid-flight messages go to disk on a thread of their own */
static void note_bg(const char *text) { bgwrite_line(&g_bgw, stderr, text); }

/* Replay timing records only arrival times. Never log key or pointer values. */
static FILE *input_times;
static Uint64 input_origin;

static void on_input(void *u, const machine_input *in)
{
    if (input_times) fprintf(input_times, "%llu,%llu\n", SDL_GetTicksNS() - input_origin, H.m.cpu.icount);
    (void)u;
    if (H.record) {
        char line[160];            /* written and flushed at once, on the writer's thread: a session killed mid-flight keeps its log, and a slow disk does not hold up the picture */
        if (inputlog_format(line, sizeof line, in) > 0) bgwrite_line(&g_bgw, H.record, line);
    }
}

/* F117_VGA_CENSUS=1 (diagnostic, owner 27 Nov: "what else might we have missed?"): the original reaches the screen through the VGA registers as well as through its
 * drawing (the screen shake jitters the CRTC start address, MGRAPHIC 019C:1251/125C), and the Remastered picture is built from the drawing alone. At each VGA frame,
 * every sequencer, graphics, CRTC and attribute register, the miscellaneous output and the PEL mask are compared with the last frame's; each change is logged
 * ([vga] clock, register, old, new), so every hardware-level effect a flight uses is named. The DAC is not logged here (the presented palettes already follow it). */
static void vga_census(const machine_t *m, uint64_t icount)
{
    static int on = -1; static uint8_t last[8 + 16 + 32 + 32 + 2]; static int have; static unsigned left = 20000;
    if (on < 0) on = getenv("F117_VGA_CENSUS") != NULL;
    if (!on || !left) return;
    {   static uint8_t d0[3]; static int dh; static unsigned dn;   /* DAC colour 0Dh (the library's flash colour, MGRAPHIC 019C:125C) */
        {   static uint8_t all[768]; static int ah;     /* the whole DAC: how many colours changed since the last frame */
            static unsigned only0d;                         /* changes to colour 0Dh alone (the flash cycle) are counted, every other change is logged with its index range */
            if (ah) { int nchg = 0, first = -1, lastk = -1; for (int k = 0; k < 256; k++) if (memcmp(all + 3 * k, m->dac + 3 * k, 3)) { nchg++; if (first < 0) first = k; lastk = k; }
                if (nchg == 1 && first == 0x0D) only0d++;
                else if (nchg && dn < 20000) { dn++; fprintf(stderr, "[vga] clock %llu dac %d colours changed, %02X-%02X, first %02X: %02X%02X%02X -> %02X%02X%02X (0D-only changes before: %u)\n", (unsigned long long)icount, nchg, first, lastk, first, all[3*first], all[3*first+1], all[3*first+2], m->dac[3*first], m->dac[3*first+1], m->dac[3*first+2], only0d); only0d = 0; } }
            memcpy(all, m->dac, 768); ah = 1; }
        memcpy(d0, m->dac + 3 * 0x0D, 3); dh = 1; }
    uint8_t now[sizeof last];
    memcpy(now, m->seq, 8); memcpy(now + 8, m->gc, 16); memcpy(now + 24, m->crtc, 32); memcpy(now + 56, m->attr, 32); now[88] = m->misc_out; now[89] = m->pel_mask;
    if (have) for (int i = 0; i < (int)sizeof now && left; i++) if (now[i] != last[i]) {
        const char *g = i < 8 ? "seq" : i < 24 ? "gc" : i < 56 ? "crtc" : i < 88 ? "attr" : i == 88 ? "misc" : "pel";
        const int r = i < 8 ? i : i < 24 ? i - 8 : i < 56 ? i - 24 : i < 88 ? i - 56 : 0;
        fprintf(stderr, "[vga] clock %llu %s %02X: %02X -> %02X\n", (unsigned long long)icount, g, r, last[i], now[i]); left--;
    }
    memcpy(last, now, sizeof last); have = 1;
}

/* F117_REMASTER_SHAKE=1 (opt-in, R57): the original jolts the picture while the library's shake count runs (60 frames when the aircraft takes damage,
 * VGAME 7A1F via MGRAPHIC 019C:1251; 019C:125C writes CRTC 0Dh = random 0..3 each frame), so the scanned picture starts 0, 4, 8 or 12 pixels into the
 * page: it moves left by that many game pixels. The Remastered picture is built from the game's drawing, not the scanout, so it never moved; this
 * moves it by the same amount in picture pixels. Returns the shift in picture pixels. */
static int remaster_shake_px(int w)
{
    const char *e = getenv("F117_REMASTER_SHAKE");
    if ((e ? atoi(e) == 0 : !g_screen_shake) || H.frame.text) return 0;
    const int start = H.frame.start % 320;
    if (start <= 0 || start > 12) return 0;
    (void)w;
    return start * (g_scale > 0 ? g_scale : 1);     /* g_scale picture pixels per game pixel (x = 480 + 9 gx at 4K) */
}

static void on_vsync(void *u, uint64_t icount)
{
    (void)u; (void)icount;
    vga_census(&H.m, icount);
    const uint64_t t0 = g_loop_timing ? SDL_GetPerformanceCounter() : 0;
    if (g_loop_timing) g_lt_calls[2]++;
    present_capture(&H.m, &H.frame);
    hud_overlay_note_palette(H.frame.dac);
    if (g_loop_timing && g_replay != 1) g_lt_hook[2] += SDL_GetPerformanceCounter() - t0;
    if (g_replay == 1) {                  /* interp is drawn when the host presents */
        drawlive_update(&g_live, &g_feed);
        g_presented += (uint64_t)(g_replay == 2 ? drawlive_present_interp(&g_live, &H.m, &H.frame)
                                                : drawlive_present(&g_live, &H.m, &H.frame));
        g_fine = remaster_apply(g_live.shown_hi);
    }
    H.have_frame = 1;
}

static void midi_output(void *u, const uint8_t *msg, size_t len)
{
    (void)u;
    if (!audio_midi_message(H.audio, msg, len)) H.audio_failed = 1;
    if (H.midi_out) midiport_send(H.midi_out, msg, len);
}

/* A Roland on a MIDI port is outside our mix: only its expression can follow the slider, and only downwards. */
static int midi_level(int kind)
{
    const int v = g_source_volume[SP_ROLAND];
    return H.roland_munt || v >= 100 ? g_levels[kind] : g_levels[kind] * v / 100;
}

static void apply_volumes(void)
{
    const int *v = g_source_volume;
    /* With another sound board playing beside it the PC speaker only speaks; alone it keeps its DOSBox level. */
    const int speaker = v[SP_SPEAKER] * (g_driver == 'R' ? 2 : 1);
    audio_set_levels(H.audio, g_levels);
    audio_set_levels(g_side_audio, g_levels);
    audio_set_source_gains(H.audio, v[SP_ADLIB], v[SP_ROLAND] * 2, speaker);
    audio_set_source_gains(g_side_audio, v[SP_ADLIB], 100, 100);
    macsound_set_gain(g_mac, v[SP_MAC] * 45 / 100);
}

static void midi_part(void *u, const uint8_t *msg, size_t len)
{
    int music = 0;
    if (g_driver == 'R' && len == 3 && (msg[0] & 0xf0) == 0x90 && msg[2]) {
        int ch = msg[0] & 15;
        if ((ch >= 1 && ch <= 7) || ch == 9) {
            /* RSOUND uses parts 1-7 and 9, with the score pointer at +14h. */
            unsigned tune = sound_word(0x2290 + (ch == 9 ? 7 : ch - 1) * 0x22 + 0x14);
            music = tune >= 0x1b8 && tune <= 0x12b2;
        }
    }
    midi_levels_send(&H.parts, msg, len, music, midi_level(SP_MUSIC), midi_level(SP_SOUND), midi_output, u);
}

static void on_midi(void *u, uint64_t icount, uint8_t b)
{
    (void)u;
    {   /* F117_MIDI_LOG=FILE (diagnostic): every byte the game sends to the MPU data port, with the machine clock */
        static FILE *mlog; static int tried;
        if (!tried) { tried = 1; const char *path = getenv("F117_MIDI_LOG"); if (path) mlog = fopen(path, "w"); }
        if (mlog) fprintf(mlog, "%llu %02X\n", (unsigned long long)icount, (unsigned)b);
    }
    if (!H.roland_out && !H.roland_unheard) H.roland_unheard = 1;
    audio_midi_advance(H.audio, icount);
    unsigned long dropped = H.midi.dropped;
    midistream_byte(&H.midi, b, midi_part, NULL);
    if (H.midi.dropped != dropped) H.audio_failed = 1;
}

/* ---- input --------------------------------------------------------------- */

/* An SDL (USB HID) scancode as the PC set-1 byte a DOS keyboard sends, with
 * 0x100 set for a grey key that arrives after an E0 prefix. 0 for keys a
 * 1991 AT keyboard does not have. (The Reimp's table, platform_sdl3.c.) */
#include "host_keys.h"

/* A draw-distance choice as world units: original turns the extra walks off, maximum is every ring to the limit of the guest's 16-bit cell offsets. -1: not a choice. */
static const char *g_draw_choice = "original";           /* the draw distance in force, for the menu */
static const char *g_pick_choice = "exact";             /* the far object order in force, for the menu */
static const char *g_dot_choice = "near";            /* the terrain-dot distance in force, for the menu */
static int dot_levels(const char *v) { return !strcmp(v, "maximum") ? 3 : !strcmp(v, "far") ? 2 : !strcmp(v, "near") ? 1 : !strcmp(v, "original") ? 0 : -1; }
static int draw_distance_units(const char *v)
{
    if (!strcmp(v, "maximum")) return 1 << 22;
    if (!strcmp(v, "far")) return 20000;
    if (!strcmp(v, "near")) return 12000;
    if (!strcmp(v, "original")) return 0;
    char *end; const long n = strtol(v, &end, 10);
    return *v && !*end && n >= 0 && n <= (1 << 26) ? (int)n : -1;
}


/* The Keys tab as the remapper: the next row of the page that has a default game key, from `from` in direction dir (or from if none). */
static int keyref_step(int page, int from, int dir)
{
    int n; const keyref_row *rows = keyref_rows(page, &n);
    for (int i = from + dir; i >= 0 && i < n; i += dir) if (keyref_row_default(&rows[i])) return i;
    return from;
}
static int keyref_first(int page) { int n; keyref_rows(page, &n); const keyref_row *r = keyref_rows(page, &n); return n > 0 && keyref_row_default(&r[0]) ? 0 : keyref_step(page, 0, 1) ; }

static int save_remaps(const char *path)
{
    char *pairs=remap_export(), *text=config_read_file(path);
    char *out=pairs ? config_set(text ? text : "","remap",*pairs ? pairs : NULL) : NULL;
    FILE *f=out ? fopen(path,"wb") : NULL;
    int ok=0;
    if(f) {ok=fputs(out,f)>=0; if(fclose(f))ok=0;}
    free(pairs);free(text);free(out);return ok;
}

static int settings_root_steps(int row)
{
    settings_state state={0}; settings_open(&state);
    return settings_steps_to_row(&state,row);
}

static SDL_Scancode padkey_from_name(const char *name)
{
    if (!strncmp(name, "Scan", 4) && name[4]) {
        char *end;
        const long id = strtol(name + 4, &end, 10);
        if (!*end && id > 0 && id < SDL_SCANCODE_COUNT && *SDL_GetScancodeName((SDL_Scancode)id)) return (SDL_Scancode)id;
    }
    return SDL_GetScancodeFromName(name);
}

/* The controller-key list as f117a.ini holds it ("2:G,3:Left Shift"), written from the table; NULL clears the key. */
static void padkeys_save(const char *settings_path)
{
    char list[PAD_KEYS_MAX * (CONTROLS_KEYNAME + 6)] = "";
    for (int j = 0; j < g_npadkeys; j++) {
        const size_t used = strlen(list);
        const char *kname = SDL_GetScancodeName(g_padkeys[j].key);
        char coded[24];
        if (strpbrk(kname, ",;:")) { snprintf(coded, sizeof coded, "Scan%d", g_padkeys[j].key); kname = coded; }
        snprintf(list + used, sizeof list - used, "%s%d:%s", used ? "," : "", g_padkeys[j].button, kname);
    }
    char *text = config_read_file(settings_path);
    char *out = config_set(text ? text : "", "pad-keys", list[0] ? list : NULL);
    FILE *f = out ? fopen(settings_path, "wb") : NULL;
    if (f) { fputs(out, f); fclose(f); }
    free(text);
    free(out);
}

/* a controller button now acts as a key (a button already mapped is changed) */
static void padkeys_set(int button, SDL_Scancode key)
{
    int j = 0;
    while (j < g_npadkeys && g_padkeys[j].button != button) j++;
    if (j == g_npadkeys) { if (g_npadkeys == PAD_KEYS_MAX) return; g_npadkeys++; }
    g_padkeys[j].button = button; g_padkeys[j].key = key; g_padkeys[j].held = 0;
}

static void key_event(SDL_Scancode s, int down)
{
    if (s == SDL_SCANCODE_PAUSE) {
        if (!down) return;
        static const uint8_t pause[6] = { 0xE1, 0x1D, 0x45, 0xE1, 0x9D, 0xC5 };
        for (int i = 0; i < 6; i++) machine_key_byte(&H.m, pause[i]);
        return;
    }
    const unsigned code = pc_scancode(s);
    if (!code) return;
    if (down && g_setup_running && (s == SDL_SCANCODE_Y || s == SDL_SCANCODE_N)) g_setup_yn = 1;
    if (code & 0x100) machine_key_byte(&H.m, 0xE0);
    machine_key_byte(&H.m, (uint8_t)((code & 0x7F) | (down ? 0 : 0x80)));
}

/* ---- joysticks, throttles, pedals and switches (joymap.h) ---------------- */

static void dev_number(void)
{
    for (int i = 0; i < g_ndev; i++) {
        g_dev[i].ordinal = 1;
        for (int j = 0; j < i; j++) if (!strcmp(g_dev[j].name, g_dev[i].name)) g_dev[i].ordinal++;
    }
}

static void dev_open(SDL_JoystickID id)
{
    for (int i = 0; i < g_ndev; i++) if (g_dev[i].id == id) return;
    if (g_ndev == JOY_DEVICES) return;
    SDL_Joystick *j = SDL_OpenJoystick(id);
    if (!j) return;
    g_dev[g_ndev].id = id;
    g_dev[g_ndev].joy = j;
    g_dev[g_ndev].pad = SDL_IsGamepad(id) ? SDL_OpenGamepad(id) : NULL;
    const char *name = SDL_GetJoystickName(j);
    snprintf(g_dev[g_ndev].name, sizeof g_dev[g_ndev].name, "%s", name && *name ? name : "Joystick");
    for (char *c = g_dev[g_ndev].name; *c; c++) if (*c == '|' || *c == '/' || *c == '\n' || *c == '\r') *c = ' ';   /* the INI's separators */
    g_ndev++;
    dev_number();
    fprintf(stderr, "[joystick] connected: %s (%d axes, %d buttons, %d hats)\n", g_dev[g_ndev - 1].name,
            SDL_GetNumJoystickAxes(j), SDL_GetNumJoystickButtons(j), SDL_GetNumJoystickHats(j));
}

static void dev_close(SDL_JoystickID id)
{
    for (int i = 0; i < g_ndev; i++) {
        if (g_dev[i].id != id) continue;
        fprintf(stderr, "[joystick] disconnected: %s\n", g_dev[i].name);
        if (g_dev[i].pad) SDL_CloseGamepad(g_dev[i].pad);
        SDL_CloseJoystick(g_dev[i].joy);
        memmove(&g_dev[i], &g_dev[i + 1], (size_t)(g_ndev - i - 1) * sizeof g_dev[0]);
        g_ndev--;
        dev_number();
        return;
    }
}

static int dev_index(SDL_JoystickID id)
{
    for (int i = 0; i < g_ndev; i++) if (g_dev[i].id == id) return i;
    return -1;
}

/* the device a control names: the first connected one when it names none */
static int dev_find(const jm_source *s)
{
    if (s->kind == JM_PAD_BUTTON || s->kind == JM_PAD_HALF) {           /* a gamepad's own numbering: only a gamepad has it */
        for (int i = 0; i < g_ndev; i++) if (g_dev[i].pad && (!s->device[0] || (g_dev[i].ordinal == s->ordinal && !strcmp(g_dev[i].name, s->device)))) return i;
        return -1;
    }
    if (!s->device[0]) return g_ndev ? 0 : -1;
    for (int i = 0; i < g_ndev; i++) if (g_dev[i].ordinal == s->ordinal && !strcmp(g_dev[i].name, s->device)) return i;
    return -1;
}

/* A control's raw reading (axis -32768..32767, button 0/1, hat bits); *present is 0 when its device is not connected. */
static int src_raw(const jm_source *s, int *present)
{
    const int d = dev_find(s);
    *present = d >= 0;
    if (d < 0) return 0;
    switch (s->kind) {
    case JM_AXIS: case JM_HALF: return SDL_GetJoystickAxis(g_dev[d].joy, s->index);
    case JM_BUTTON: return SDL_GetJoystickButton(g_dev[d].joy, s->index);
    case JM_HAT: return SDL_GetJoystickHat(g_dev[d].joy, s->index);
    case JM_PAD_BUTTON: return SDL_GetGamepadButton(g_dev[d].pad, (SDL_GamepadButton)s->index);
    case JM_PAD_HALF: return SDL_GetGamepadAxis(g_dev[d].pad, (SDL_GamepadAxis)s->index);
    default: *present = 0; return 0;
    }
}

/* A control's game key (joy-keys, R117): "Shift+" holds Shift around the key. With look on hold (the default), letting go
 * of a control that chose one of the four looks (Shift / . , M) presses F1, the cockpit, but only while the game still
 * shows the view that control chose ([C0A6]); a view picked since by anything else is left alone. Key presses only:
 * recorded and replayed like the keyboard's, the game's logic untouched. */
static int g_look_view;                /* the view the last control's look chose, while it is held; 0 none */
static uint64_t g_f1_up_ns;            /* the centring F1's release, due at this host time; 0 none */
static void joy_key(const char *name, int down, uint64_t now_ns)
{
    const int shift = !strncmp(name, "Shift+", 6);
    const SDL_Scancode sc = SDL_GetScancodeFromName(shift ? name + 6 : name);
    if (sc == SDL_SCANCODE_UNKNOWN) return;
    if (down) { if (shift) key_event(SDL_SCANCODE_LSHIFT, 1); key_event(sc, 1); }
    else { key_event(sc, 0); if (shift) key_event(SDL_SCANCODE_LSHIFT, 0); }
    const int view = jm_look_view(name);
    if (!view) return;
    if (down) { g_look_view = view; return; }
    if (g_jm.look_latch || g_look_view != view) return;
    g_look_view = 0;
    if (!g_vgame_ds || g_f1_up_ns) return;
    const unsigned at = (((unsigned)g_vgame_ds << 4) + 0xC0A6u) & 0xFFFFFu;
    if ((H.m.mem[at] | H.m.mem[(at + 1) & 0xFFFFFu] << 8) != view) return;
    key_event(SDL_SCANCODE_F1, 1);
    g_f1_up_ns = now_ns + 60000000u;                                     /* held 60 ms, as the throttle's pulses */
}

/* The game's key pulses for the throttle and switches: one at a time, held 60 ms, with Shift for + and _. */
static struct { SDL_Scancode sc; int shift; uint64_t release_ns, free_ns; int down; } g_pulse;
static int hotas_log(void) { static int on = -1; if (on < 0) on = getenv("F117_HOTAS_LOG") != NULL; return on; }

static int pulse_busy(uint64_t now) { return g_pulse.down || now < g_pulse.free_ns; }
static void pulse_start(int ch, uint64_t now)
{
    SDL_Scancode sc = SDL_SCANCODE_UNKNOWN;
    int shift = 0;
    switch (ch) {
    case '=': sc = SDL_SCANCODE_EQUALS; break;
    case '+': sc = SDL_SCANCODE_EQUALS; shift = 1; break;
    case '-': sc = SDL_SCANCODE_MINUS; break;
    case '_': sc = SDL_SCANCODE_MINUS; shift = 1; break;
    case '6': sc = SDL_SCANCODE_6; break;
    case '9': sc = SDL_SCANCODE_9; break;
    case '0': sc = SDL_SCANCODE_0; break;
    default: return;
    }
    if (shift) key_event(SDL_SCANCODE_LSHIFT, 1);
    key_event(sc, 1);
    g_pulse.sc = sc; g_pulse.shift = shift; g_pulse.down = 1;
    g_pulse.release_ns = now + 60000000ull;
    if (hotas_log()) fprintf(stderr, "[hotas] clock=%llu key %c\n", (unsigned long long)H.m.cpu.icount, ch);
}
static void pulse_tick(uint64_t now)
{
    if (!g_pulse.down || now < g_pulse.release_ns) return;
    key_event(g_pulse.sc, 0);
    if (g_pulse.shift) key_event(SDL_SCANCODE_LSHIFT, 0);
    g_pulse.down = 0;
    g_pulse.free_ns = now + 40000000ull;
}

/* F117_VJOY="name:axes:buttons:hats[:pad];..." (diagnostic, tests): virtual joysticks, attached before the game starts; with
 * :pad, an SDL virtual gamepad (its buttons in SDL_GamepadButton order: 0 south ... 4 back ... 11-14 the D-pad).
 * F117_VJOY_SCRIPT="clock:device:a|b|h:index:value,..." (clocks ascending; the machine clock plus the time spent
 * paused, in clocks): from that clock, an axis (-32768 to
 * 32767), a button (0 or 1) or a hat (SDL_HAT_* bits) of the numbered virtual joystick (from 0) takes that value;
 * kind c disconnects (0) or reconnects (1) the device; kind k presses (1) or releases (0) the key with SDL scancode
 * index, as an SDL key event (device ignored).
 * F117_JOY_IN_REPLAY=1: the stick feed, keys and switches also run while a replay plays (the replay's own inputs stay). */
static SDL_Joystick *g_vjoy[8];
static SDL_VirtualJoystickDesc g_vjoy_desc[8];
static int g_nvjoy;
typedef struct { uint64_t clock; int dev; char kind; int index, value; } vjoy_event;
static vjoy_event g_vscript[256];
static int g_nvscript, g_vscript_at;
static int vjoy_setup(void)
{
    const char *spec = getenv("F117_VJOY");
    if (!spec) return 0;
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");   /* a hidden test window never has focus */
    static char buf[8192];
    snprintf(buf, sizeof buf, "%s", spec);
    for (char *item = strtok(buf, ";"); item && g_nvjoy < 8; item = strtok(NULL, ";")) {
        char name[64] = "Virtual";
        int axes = 4, buttons = 8, hats = 1;
        char kind[8] = "";
        if (sscanf(item, "%63[^:]:%d:%d:%d:%7s", name, &axes, &buttons, &hats, kind) < 1) continue;
        SDL_VirtualJoystickDesc d;
        SDL_INIT_INTERFACE(&d);
        d.type = !strcmp(kind, "pad") ? SDL_JOYSTICK_TYPE_GAMEPAD : SDL_JOYSTICK_TYPE_FLIGHT_STICK;
        d.naxes = (Uint16)axes; d.nbuttons = (Uint16)buttons; d.nhats = (Uint16)hats;
        d.name = SDL_strdup(name);
        const SDL_JoystickID id = SDL_AttachVirtualJoystick(&d);
        if (!id) { fprintf(stderr, "F117_VJOY: %s\n", SDL_GetError()); continue; }
        g_vjoy_desc[g_nvjoy] = d;
        g_vjoy[g_nvjoy++] = SDL_OpenJoystick(id);
    }
    const char *script = getenv("F117_VJOY_SCRIPT");
    if (script) {
        snprintf(buf, sizeof buf, "%s", script);
        for (char *item = strtok(buf, ","); item && g_nvscript < 256; item = strtok(NULL, ",")) {
            unsigned long long clock; int dev, index, value; char kind;
            if (sscanf(item, "%llu:%d:%c:%d:%d", &clock, &dev, &kind, &index, &value) == 5) {
                g_vscript[g_nvscript].clock = clock; g_vscript[g_nvscript].dev = dev; g_vscript[g_nvscript].kind = kind;
                g_vscript[g_nvscript].index = index; g_vscript[g_nvscript].value = value; g_nvscript++;
            }
        }
    }
    return g_nvjoy;
}
static void vjoy_run(uint64_t clock)
{
    while (g_vscript_at < g_nvscript && g_vscript[g_vscript_at].clock <= clock) {
        const int at = g_vscript_at++;
        const vjoy_event *e = &g_vscript[at];
        if (hotas_log()) fprintf(stderr, "[vjoy] clock=%llu %d %c %d = %d\n", (unsigned long long)clock, e->dev, e->kind, e->index, e->value);
        if (e->kind == 'k') {                  /* as the keyboard would send it, so the menu sees it too */
            SDL_Event kev;
            SDL_zero(kev);
            kev.type = e->value ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
            kev.key.scancode = (SDL_Scancode)e->index;
            kev.key.key = SDL_GetKeyFromScancode(kev.key.scancode, SDL_KMOD_NONE, false);
            kev.key.down = e->value != 0;
            SDL_PushEvent(&kev);
            continue;
        }
        if (e->dev < 0 || e->dev >= g_nvjoy) continue;
        if (e->kind == 'c') {
            if (!e->value && g_vjoy[e->dev]) {
                const SDL_JoystickID id = SDL_GetJoystickID(g_vjoy[e->dev]);
                SDL_CloseJoystick(g_vjoy[e->dev]); g_vjoy[e->dev] = NULL;
                SDL_DetachVirtualJoystick(id);
            } else if (e->value && !g_vjoy[e->dev]) {
                const SDL_JoystickID id = SDL_AttachVirtualJoystick(&g_vjoy_desc[e->dev]);
                if (id) g_vjoy[e->dev] = SDL_OpenJoystick(id);
            }
            continue;
        }
        if (!g_vjoy[e->dev]) continue;
        if (e->kind == 'a') SDL_SetJoystickVirtualAxis(g_vjoy[e->dev], e->index, (Sint16)e->value);
        else if (e->kind == 'b') SDL_SetJoystickVirtualButton(g_vjoy[e->dev], e->index, e->value != 0);
        else if (e->kind == 'h') SDL_SetJoystickVirtualHat(g_vjoy[e->dev], e->index, (Uint8)e->value);
        SDL_UpdateJoysticks();
    }
}

static uint8_t vgame_peek8(uint16_t off) { return H.m.mem[(((uint32_t)g_vgame_ds << 4) + off) & 0xFFFFF]; }
static uint16_t vgame_peek16(uint16_t off) { return (uint16_t)(vgame_peek8(off) | vgame_peek8((uint16_t)(off + 1)) << 8); }

/* The throttle lever and the switches, followed by the game's own keys while VGAME flies (joymap.h). A lever or switch
 * that moves makes its setting pending; the key is pressed, the game's state read again, until they agree or a few
 * seconds pass (the gear does not move on the ground). Nothing happens while nothing moves, so the keyboard's
 * throttle and switch keys keep working. */
static struct { int level, pending, last_key, last_value, unchanged; uint64_t next_ns, give_up_ns; } g_thr = { -1, 0, 0, 0, 0, 0, 0 };
static struct { int pressed, known, pending; uint64_t next_ns, give_up_ns; } g_swst[JM_MAX_SWITCHES];
static int g_hotas_flight;                 /* VGAME's DS the state above belongs to */

static void hotas_tick(uint64_t now, int active)
{
    pulse_tick(now);
    if (!g_vgame_ds) { g_hotas_flight = 0; return; }
    const int fresh = g_hotas_flight != g_vgame_ds;
    if (fresh) {                           /* a new flight: take the controls' positions as they are, press nothing */
        g_hotas_flight = g_vgame_ds;
        g_thr.level = -1; g_thr.pending = 0;
        for (int j = 0; j < JM_MAX_SWITCHES; j++) g_swst[j].known = 0, g_swst[j].pending = 0;
    }
    if (g_jm.throttle.kind == JM_AXIS) {
        int present;
        const int raw = src_raw(&g_jm.throttle, &present);
        if (present) {
            const int level = jm_throttle_level(jm_axis(&g_jm.throttle, raw), g_thr.level);
            if (g_thr.level >= 0 && level != g_thr.level) { g_thr.pending = 1; g_thr.last_key = 0; g_thr.unchanged = 0; g_thr.give_up_ns = now + 3000000000ull; }
            if (hotas_log() && level != g_thr.level) fprintf(stderr, "[hotas] clock=%llu throttle lever %d\n", (unsigned long long)H.m.cpu.icount, level);
            g_thr.level = level;
        }
    }
    for (int j = 0; j < g_jm.nswitches; j++) {
        int present;
        const int raw = src_raw(&g_jm.switches[j].src, &present);
        if (!present) continue;
        const int on = jm_pressed(&g_jm.switches[j].src, raw, g_swst[j].pressed);
        if (g_swst[j].known && on != g_swst[j].pressed) { g_swst[j].pending = 1; g_swst[j].give_up_ns = now + 10000000000ull; }
        if (hotas_log() && (!g_swst[j].known || on != g_swst[j].pressed))
            fprintf(stderr, "[hotas] clock=%llu %s switch %s\n", (unsigned long long)H.m.cpu.icount, jm_switch_name(g_jm.switches[j].what), on ? "on" : "off");
        g_swst[j].pressed = on; g_swst[j].known = 1;
    }
    if (!active || pulse_busy(now)) return;
    if (g_thr.pending && now >= g_thr.next_ns) {
        const int current = vgame_peek16(0x2E0A);          /* the throttle, 0..100 (VGAME 1F2D) */
        const int key = jm_throttle_key(current, g_thr.level);
        if (g_thr.last_key) g_thr.unchanged = current == g_thr.last_value ? g_thr.unchanged + 1 : 0;
        if (!key || now > g_thr.give_up_ns || jm_throttle_stuck(key, g_thr.last_key, g_thr.unchanged)) { g_thr.pending = 0; if (hotas_log()) fprintf(stderr, "[hotas] clock=%llu throttle settled game=%d lever=%d%s\n", (unsigned long long)H.m.cpu.icount, current, g_thr.level, key ? " (gave up)" : ""); }
        else { pulse_start(key, now); g_thr.last_key = key; g_thr.last_value = current; g_thr.next_ns = now + 150000000ull; return; }
    }
    for (int j = 0; j < g_jm.nswitches; j++) {
        if (!g_swst[j].pending || now < g_swst[j].next_ns) continue;
        const int what = g_jm.switches[j].what;
        const int state = jm_switch_state(what, vgame_peek8(0xA098), vgame_peek8(0x9B34));
        if (state == g_swst[j].pressed || now > g_swst[j].give_up_ns) {
            g_swst[j].pending = 0;
            if (hotas_log()) fprintf(stderr, "[hotas] clock=%llu %s settled game=%d switch=%d%s\n", (unsigned long long)H.m.cpu.icount, jm_switch_name(what), state, g_swst[j].pressed, state == g_swst[j].pressed ? "" : " (gave up)");
            continue;
        }
        pulse_start(jm_switch_key(what), now);
        g_swst[j].next_ns = now + 400000000ull;
        return;
    }
}

/* ---- press-to-bind: the Controls page and the Keys tab (settings.h SBIND_*, joymap.h jm_capture) ---- */
static jm_snapshot g_bind_base[JOY_DEVICES];
static SDL_JoystickID g_bind_ids[JOY_DEVICES];
static int g_bind_nbase = -1;              /* devices in the baseline; -1: none taken */
static jm_source g_bind_src;               /* SBIND_KEY: the control waiting for its key */

static void bind_snapshot(int d, jm_snapshot *snap)
{
    SDL_Joystick *j = g_dev[d].joy;
    memset(snap, 0, sizeof *snap);
    const int na = SDL_GetNumJoystickAxes(j), nb = SDL_GetNumJoystickButtons(j), nh = SDL_GetNumJoystickHats(j);
    snap->naxes = na < 0 ? 0 : na > JM_SNAP_AXES ? JM_SNAP_AXES : na;
    snap->nbuttons = nb < 0 ? 0 : nb > JM_SNAP_BUTTONS ? JM_SNAP_BUTTONS : nb;
    snap->nhats = nh < 0 ? 0 : nh > JM_SNAP_HATS ? JM_SNAP_HATS : nh;
    for (int i = 0; i < snap->naxes; i++) snap->axis[i] = SDL_GetJoystickAxis(j, i);
    for (int i = 0; i < snap->nbuttons; i++) snap->button[i] = SDL_GetJoystickButton(j, i) ? 1 : 0;
    for (int i = 0; i < snap->nhats; i++) snap->hat[i] = SDL_GetJoystickHat(j, i);
}

/* While active, the control the player moves on any device (a first-device gamepad skipped when skip_pad0: its buttons
 * already arrive as events), with its device named; 0 while nothing has moved. The first call takes the baseline, and a
 * device connected or removed takes it again. */
static int bind_detect(int active, int mode, int skip_pad0, jm_source *out)
{
    if (!active) { g_bind_nbase = -1; return 0; }
    int same = g_bind_nbase == g_ndev;
    for (int d = 0; same && d < g_ndev; d++) same = g_bind_ids[d] == g_dev[d].id;
    if (!same) {
        for (int d = 0; d < g_ndev; d++) { bind_snapshot(d, &g_bind_base[d]); g_bind_ids[d] = g_dev[d].id; }
        g_bind_nbase = g_ndev;
        return 0;
    }
    for (int d = 0; d < g_ndev; d++) {
        if (skip_pad0 && d == 0 && g_dev[0].pad) continue;
        jm_snapshot now;
        bind_snapshot(d, &now);
        jm_source src;
        memset(&src, 0, sizeof src);
        if (!jm_capture(&g_bind_base[d], &now, mode, &src)) continue;
        snprintf(src.device, sizeof src.device, "%s", g_dev[d].name);
        src.ordinal = g_dev[d].ordinal;
        *out = src;
        g_bind_nbase = -1;
        return 1;
    }
    return 0;
}

/* The settings menu's RetroArch shader screen (shadermenu.h): the host lists folders, loads and turns off presets, and applies slider moves. */
static void joy_save(const char *settings_path, const char *key, const char *value);
typedef struct { shadermenu *m; } shader_list_ctx;
static SDL_EnumerationResult shader_list_cb(void *ud, const char *dirname, const char *fname)
{
    shadermenu *m = ((shader_list_ctx *)ud)->m;
    char full[SM_PATH + SM_NAME];
    const size_t dl = strlen(dirname);
    snprintf(full, sizeof full, "%s%s%s", dirname, dl && (dirname[dl - 1] == '/' || dirname[dl - 1] == '\\') ? "" : "/", fname);
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(full, &info)) return SDL_ENUM_CONTINUE;
    const size_t fl = strlen(fname);
    const int dir = info.type == SDL_PATHTYPE_DIRECTORY;
    if (!dir && !(fl > 7 && !SDL_strcasecmp(fname + fl - 7, ".slangp"))) return SDL_ENUM_CONTINUE;
    if (fname[0] == '.' || fl >= SM_NAME) return SDL_ENUM_CONTINUE;
    shadermenu_add_entry(m, fname, dir);
    return SDL_ENUM_CONTINUE;
}
static int shader_entry_cmp(const void *a, const void *b) { return SDL_strcasecmp((const char *)a, (const char *)b); }
static void shader_list_dir(shadermenu *m)
{
    shadermenu_clear_entries(m);
    shader_list_ctx ctx = { m };
    SDL_EnumerateDirectory(m->dir, shader_list_cb, &ctx);
    /* folders first, then presets, each by name (the entries are sorted with a flag in front, then split again) */
    struct { char key[SM_NAME + 2]; } sorted[SM_MAX_ENTRIES];
    for (int i = 0; i < m->nentries; i++) snprintf(sorted[i].key, sizeof sorted[i].key, "%c%s", m->eisdir[i] ? '0' : '1', m->ename[i]);
    qsort(sorted, (size_t)m->nentries, sizeof sorted[0], shader_entry_cmp);
    const int n = m->nentries;
    m->nentries = 0;
    for (int i = 0; i < n; i++) shadermenu_add_entry(m, sorted[i].key + 1, sorted[i].key[0] == '0');
    m->list_want = 0;
}
static void shader_menu_params(shadermenu *m)
{
    shadermenu_clear_params(m);
    for (int i = 0; g_rashader && i < rashader_param_count(g_rashader); i++) {
        const rashader_param *p = rashader_param_at(g_rashader, i);
        shadermenu_add_param(m, p->name, p->desc, p->initial, p->minimum, p->maximum, p->step, p->value);
    }
}
static void shader_menu_service(SDL_Renderer *ren, settings_state *set, const char *settings_path)
{
    shadermenu *m = &set->sm;
    if (m->prep) {
        m->prep = 0;
        snprintf(m->preset, sizeof m->preset, "%s", g_shader_path);
        for (char *c = m->preset; *c; c++) if (*c == '\\') *c = '/';
        char start[SM_PATH] = "";
        if (m->preset[0]) { snprintf(start, sizeof start, "%s", m->preset); char *sl = strrchr(start, '/'); if (sl) *sl = 0; }
        if (!start[0] && m->dir[0]) snprintf(start, sizeof start, "%s", m->dir);
        if (!start[0]) {   /* where a player keeps RetroArch's shaders */
            const char *appdata = getenv("APPDATA");
            char cand[4][SM_PATH];
            snprintf(cand[0], SM_PATH, "%s/RetroArch/shaders/shaders_slang", appdata ? appdata : "");
            snprintf(cand[1], SM_PATH, "%s/RetroArch/shaders", appdata ? appdata : "");
            snprintf(cand[2], SM_PATH, "C:/RetroArch-Win64/shaders/shaders_slang");
            snprintf(cand[3], SM_PATH, "C:/RetroArch/shaders/shaders_slang");
            for (int i = 0; i < 4 && !start[0]; i++) { SDL_PathInfo pi; if (cand[i][0] != '/' && SDL_GetPathInfo(cand[i], &pi) && pi.type == SDL_PATHTYPE_DIRECTORY) snprintf(start, sizeof start, "%s", cand[i]); }
        }
        if (!start[0]) { const char *base = SDL_GetBasePath(); snprintf(start, sizeof start, "%s", base ? base : "C:/"); }
        for (char *c = start; *c; c++) if (*c == '\\') *c = '/';
        { size_t n = strlen(start); while (n > 3 && start[n - 1] == '/') start[--n] = 0; }
        snprintf(m->dir, sizeof m->dir, "%s", start);
        m->use_all = g_shader_all; m->lines = g_shader_lines;
        shader_menu_params(m);
        char why[160] = "";
        if (!g_rashader) rashader_available(why, sizeof why);
        if (!g_gpu_present) snprintf(m->status, sizeof m->status, "Needs the GPU renderer: this window does not use it.");
        else if (g_rashader) snprintf(m->status, sizeof m->status, "In use: %d pass%s, %d settings.", rashader_pass_count(g_rashader), rashader_pass_count(g_rashader) == 1 ? "" : "es", rashader_param_count(g_rashader));
        else snprintf(m->status, sizeof m->status, "%s", g_shader_path[0] ? "The preset did not load; see the log." : (why[0] && strncmp(why, "librashader ABI", 15) ? why : "Choose a preset to start."));
    }
    if (m->list_want) shader_list_dir(m);
    if (m->off_req) {
        m->off_req = 0;
        if (g_rashader) { rashader_close(g_rashader); g_rashader = NULL; }
        g_shader_path[0] = 0; g_shader_params[0] = 0;
        shadermenu_clear_params(m);
        shadermenu_set_status(m, "Off: the plain picture is shown.");
    }
    if (m->load_req) {
        m->load_req = 0;
        char why[300];
        if (g_rashader) { rashader_close(g_rashader); g_rashader = NULL; }
        snprintf(g_shader_path, sizeof g_shader_path, "%s", m->load_path);
        g_shader_params[0] = 0;
        g_rashader = g_gpu_present ? rashader_open(ren, g_shader_path, why, sizeof why) : NULL;
        if (!g_gpu_present) snprintf(why, sizeof why, "Needs the GPU renderer: this window does not use it.");
        if (g_rashader) rashader_set_virtual_lines(g_rashader, g_shader_lines);
        snprintf(m->preset, sizeof m->preset, "%s", m->load_path);
        shader_menu_params(m);
        if (g_rashader) snprintf(m->status, sizeof m->status, "Loaded: %d pass%s, %d settings.", rashader_pass_count(g_rashader), rashader_pass_count(g_rashader) == 1 ? "" : "es", rashader_param_count(g_rashader));
        else { snprintf(m->status, sizeof m->status, "Not loaded: %s", why); g_shader_path[0] = 0; }
    }
    if (m->option_req) {
        m->option_req = 0;
        g_shader_all = m->use_all; g_shader_lines = m->lines;
        if (g_rashader) rashader_set_virtual_lines(g_rashader, g_shader_lines);
    }
    if (m->param_req) {
        const int i = m->param_req - 1;
        m->param_req = 0;
        if (g_rashader && i >= 0 && i < m->nparams) rashader_set_param(g_rashader, i, m->p[i].val);
    }
    if (m->closed) {
        m->closed = 0;
        static char list[sizeof g_shader_params];
        if (!shadermenu_format_params(m, list, sizeof list)) fprintf(stderr, "[shader] some changed settings could not be kept in f117a.ini (too many or too long); this run still uses them\n");
        snprintf(g_shader_params, sizeof g_shader_params, "%s", list);
        char lines_text[16];
        snprintf(lines_text, sizeof lines_text, "%d", g_shader_lines);
        joy_save(settings_path, "shader", g_rashader ? g_shader_path : NULL);
        joy_save(settings_path, "shader-params", g_rashader && list[0] ? list : NULL);
        joy_save(settings_path, "shader-lines", g_shader_lines != 400 ? lines_text : NULL);
        joy_save(settings_path, "shader-pictures", g_shader_all ? NULL : "original");
    }
}

/* One f117a.ini key written now (NULL removes it), as the controller keys are. */
static void joy_save(const char *settings_path, const char *key, const char *value)
{
    if (!settings_path[0]) return;
    char *text = config_read_file(settings_path);
    char *out = config_set(text ? text : "", key, value && value[0] ? value : NULL);
    FILE *f = out ? fopen(settings_path, "wb") : NULL;
    if (f) { fputs(out, f); fclose(f); }
    free(text);
    free(out);
}

static void joy_save_lists(const char *settings_path)
{
    char list[JM_MAX_KEYS * (JM_DEVICE_NAME + JM_KEYNAME + 16)];
    joymap_format_keys(&g_jm, list, sizeof list);
    joy_save(settings_path, "joy-keys", list);
    joy_save(settings_path, "joy-keys-version", JM_KEYS_VERSION);       /* the list is the player's own now, defaults included */
    joymap_format_switches(&g_jm, list, sizeof list);
    joy_save(settings_path, "joy-switches", list);
}

/* The switches' positions are taken again (nothing pressed) after the list changes. */
static void switches_forget(void) { for (int j = 0; j < JM_MAX_SWITCHES; j++) g_swst[j].known = 0, g_swst[j].pending = 0; }

/* What the Controls page's bind rows hold. */
static void bind_texts(settings_state *set)
{
    char t[96];
    const jm_source *one[5] = { &g_jm.stick_x, &g_jm.stick_y, &g_jm.throttle, &g_jm.fire1, &g_jm.fire2 };
    static const char *const unset[5] = { "(gamepad left stick)", "(gamepad left stick)", "", "(Fire 1 button)", "(Fire 2 button)" };   /* defaults in brackets: not blue */
    for (int k = 0; k < 5; k++) {
        if (one[k]->kind == JM_NONE) snprintf(t, sizeof t, "%s", unset[k]);
        else jm_source_describe(one[k], t, sizeof t);
        settings_set_bind_text(set, SBIND_STICK_X + k, t);
    }
    for (int what = 0; what < JM_SWITCH_KINDS; what++) {
        t[0] = 0;
        for (int j = 0; j < g_jm.nswitches; j++) {
            if (g_jm.switches[j].what != what) continue;
            char one_text[96];
            jm_source_describe(&g_jm.switches[j].src, one_text, sizeof one_text);
            const size_t used = strlen(t);
            snprintf(t + used, sizeof t - used, "%s%s", used ? ", " : "", one_text);
        }
        settings_set_bind_text(set, SBIND_GEAR + what, t);
    }
    if (g_jm.nkeys) snprintf(t, sizeof t, "%d control%s", g_jm.nkeys, g_jm.nkeys == 1 ? "" : "s"); else t[0] = 0;
    settings_set_bind_text(set, SBIND_KEY, t);
}

/* A control the Controls page captured: used now and saved now. */
static void bind_apply(settings_state *set, const char *settings_path, int code, const jm_source *src)
{
    char text[128], desc[96];
    jm_source_format(src, text, sizeof text);
    jm_source_describe(src, desc, sizeof desc);
    static const char *const key[5] = { "joy-stick-x", "joy-stick-y", "joy-throttle", "joy-fire1", "joy-fire2" };
    jm_source *one[5] = { &g_jm.stick_x, &g_jm.stick_y, &g_jm.throttle, &g_jm.fire1, &g_jm.fire2 };
    if (code >= SBIND_STICK_X && code <= SBIND_FIRE2) {
        *one[code] = *src;
        joy_save(settings_path, key[code], text);
        if (code == SBIND_THROTTLE) g_thr.level = -1, g_thr.pending = 0;   /* the new lever's position is taken as it is */
    } else if (code >= SBIND_GEAR && code <= SBIND_BRAKES) {
        if (!joymap_set_switch(&g_jm, src, code - SBIND_GEAR)) { snprintf(set->note, sizeof set->note, "Too many switches"); goto done; }
        switches_forget();
        joy_save_lists(settings_path);
    } else if (code == SBIND_KEY) {                         /* the key comes next */
        g_bind_src = *src;
        set->bind_stage = 2;
        snprintf(set->note, sizeof set->note, "%.60s", desc);
        return;
    }
    snprintf(set->note, sizeof set->note, "%.60s", desc);
done:
    set->bind_target = 0;
    set->bind_stage = 0;
}

/* Clear joystick bindings: the controls above go back to their defaults, now and in the file. */
static void bind_clear(settings_state *set, const char *settings_path)
{
    for (int j = 0; j < g_jm.nkeys; j++)                     /* a key held through it is let go */
        if (g_jkheld[j]) { const SDL_Scancode sc = SDL_GetScancodeFromName(g_jm.keys[j].key); if (sc != SDL_SCANCODE_UNKNOWN) key_event(sc, 0); g_jkheld[j] = 0; }
    jm_source none;
    memset(&none, 0, sizeof none);
    g_jm.stick_x = g_jm.stick_y = g_jm.throttle = g_jm.fire1 = g_jm.fire2 = none;
    g_jm.nkeys = 0;
    g_jm.nswitches = 0;
    switches_forget();
    g_thr.level = -1; g_thr.pending = 0;
    static const char *const keys[] = { "joy-stick-x", "joy-stick-y", "joy-throttle", "joy-fire1", "joy-fire2", "joy-keys", "joy-switches" };
    for (unsigned k = 0; k < sizeof keys / sizeof keys[0]; k++) joy_save(settings_path, keys[k], NULL);
    snprintf(set->note, sizeof set->note, "Joystick bindings cleared");
}

/* Each frame: the Controls page's waiting row. */
static void bind_frame(settings_state *set, const char *settings_path)
{
    if (!set->open) return;
    bind_texts(set);
    if (set->clear_joy) { set->clear_joy = 0; bind_clear(set, settings_path); }
    const int code = set->bind_target - 1;
    const int waiting = set->bind_target && set->bind_stage == 1;
    if (waiting && !g_ndev) snprintf(set->note, sizeof set->note, "No controller is connected");
    jm_source src;
    if (bind_detect(waiting, code <= SBIND_THROTTLE ? JM_CAPTURE_AXIS : JM_CAPTURE_PRESS, 0, &src)) bind_apply(set, settings_path, code, &src);
}

/* ---- the picture ---------------------------------------------------------- */

static SDL_FRect output_rect(SDL_Renderer *ren, int aspect)
{
    int ow = 0, oh = 0;
    SDL_GetRenderOutputSize(ren, &ow, &oh);
    /* The original filled a 4:3 monitor: 320x200 pixels are 1.2 times as
     * tall as they are wide. */
    float want = aspect ? 4.0f / 3.0f : (H.frame.text ? 640.0f / 400.0f : 320.0f / 200.0f);
    float w = (float)ow, h = (float)ow / want;
    if (h > (float)oh) { h = (float)oh; w = h * want; }
    SDL_FRect r = { ((float)ow - w) / 2.0f, ((float)oh - h) / 2.0f, w, h };
    return r;
}

static void window_to_guest(SDL_Renderer *ren, int aspect, float wx, float wy, int *gx, int *gy)
{
    float rx = wx, ry = wy;
    SDL_RenderCoordinatesFromWindow(ren, wx, wy, &rx, &ry);
    SDL_FRect r = output_rect(ren, aspect);
    if (g_wide_shown && g_ww > 0 && g_wh > 0) {          /* the wide Remastered view: the game's picture sits in the middle at its own size */
        SDL_Rect b;
        wide_rect(&b);
        const float n = (float)g_scale, tx = b.w > 0 ? (rx - (float)b.x) / (float)b.w * (float)g_ww : 0.0f, ty = b.h > 0 ? (ry - (float)b.y) / (float)b.h * 200.0f : 0.0f;
        float gxf = (tx - (float)(g_ww - 320 * (int)n) / 2.0f) / n;
        *gx = gxf < 0 ? 0 : gxf > 319.0f ? 319 : (int)gxf;
        *gy = ty < 0 ? 0 : ty > 199.0f ? 199 : (int)ty;
        return;
    }
    float u = (rx - r.x) / r.w, v = (ry - r.y) / r.h;
    if (u < 0) u = 0;
    if (u > 0.9999f) u = 0.9999f;
    if (v < 0) v = 0;
    if (v > 0.9999f) v = 0.9999f;
    *gx = (int)(u * 320.0f);
    *gy = (int)(v * 200.0f);
}

/* The other way: the window position of a point of the game's 320 x 200 picture (its middle). */
static void guest_to_window(SDL_Renderer *ren, int aspect, int gx, int gy, float *wx, float *wy)
{
    float rx, ry;
    if (g_wide_shown && g_ww > 0 && g_wh > 0) {
        SDL_Rect b;
        wide_rect(&b);
        const float n = (float)g_scale;
        const float tx = (float)(g_ww - 320 * (int)n) / 2.0f + ((float)gx + 0.5f) * n;
        rx = (float)b.x + tx / (float)g_ww * (float)b.w;
        ry = (float)b.y + ((float)gy + 0.5f) / 200.0f * (float)b.h;
    } else {
        const SDL_FRect r = output_rect(ren, aspect);
        rx = r.x + ((float)gx + 0.5f) / 320.0f * r.w;
        ry = r.y + ((float)gy + 0.5f) / 200.0f * r.h;
    }
    SDL_RenderCoordinatesToWindow(ren, rx, ry, wx, wy);
}

/* The DOS mouse driver is relative: when the game puts its cursor somewhere (the driver's "set position" call, as when it jumps to
 * a button), the next movement continues from there. Here the host sends absolute positions, so the game's cursor used to jump
 * back to the (hidden) Windows cursor. Whenever the game moves its cursor with no mouse input of ours pending, the Windows cursor is
 * moved to the same place, so the next real movement starts from the game's cursor. Not in a replay (its inputs come from the log). */
static int g_mouse_dirty;               /* a mouse event of ours is on its way into the machine */
static int g_mouse_seen_x = -1, g_mouse_seen_y = -1;
static int g_mouse_sent_x = -1, g_mouse_sent_y = -1;   /* what our last mouse event put in the driver (its coordinates) */
static void mouse_follow_game(SDL_Window *win, SDL_Renderer *ren, int aspect, int skip)
{
    if (H.m.in_qn) return;                                 /* an input is still waiting: the driver's position is not settled */
    const int mx = H.m.mouse_x, my = H.m.mouse_y;
    if (g_mouse_dirty) {                                   /* ours: accepted, unless the game moved the cursor as well (a click that jumps it) */
        g_mouse_dirty = 0; g_mouse_seen_x = mx; g_mouse_seen_y = my;
        if (mx == g_mouse_sent_x && my == g_mouse_sent_y) return;
    } else if (mx == g_mouse_seen_x && my == g_mouse_seen_y) return;
    g_mouse_seen_x = mx; g_mouse_seen_y = my;              /* the game moved it */
    if (skip || SDL_GetMouseFocus() != win) return;               /* a replay or the settings menu: the cursor is not ours to move */
    float wx = 0, wy = 0;
    guest_to_window(ren, aspect, mx / 2, my, &wx, &wy);
    SDL_WarpMouseInWindow(win, wx, wy);
}

/* ---- main ------------------------------------------------------------------ */

static const char *default_data_dir(void)
{
    static const char *candidates[] = {
        "D:\\GOG\\F-117A", "C:\\GOG Games\\F-117A", "C:\\Program Files (x86)\\GOG Galaxy\\Games\\F-117A",
        /* Steam keeps the game in a subfolder; its files are identical to GOG's. */
        "C:\\Program Files (x86)\\Steam\\steamapps\\common\\F-117A Nighthawk Stealth Fighter\\F-117A",
        "C:\\Program Files\\Steam\\steamapps\\common\\F-117A Nighthawk Stealth Fighter\\F-117A",
        ".", NULL };
    for (int i = 0; candidates[i]; i++) {
        char p[600];
        snprintf(p, sizeof p, "%s" HOST_SEP "F117.COM", candidates[i]);
        FILE *f = fopen(p, "rb");
        if (f) { fclose(f); return candidates[i]; }
    }
    return NULL;
}

/* An MT-32 control and PCM ROM pair in a folder, recognised by content
 * (mt32_find_roms: Munt's SHA-1 table), whatever the files are called. */
static int find_mt32_roms(const char *dir, const char **ctrl, const char **pcm, char *what, size_t what_size)
{
    int count = 0;
    char **names = SDL_GlobDirectory(dir, NULL, 0, &count);
    if (!names) return 0;
    static char paths[256][1024];
    const char *files[256];
    int n = 0;
    const size_t dl = strlen(dir);
    const char *sep = dl && (dir[dl - 1] == '\\' || dir[dl - 1] == '/') ? "" : HOST_SEP;
    for (int i = 0; i < count && n < 256; i++) {
        snprintf(paths[n], sizeof paths[n], "%s%s%s", dir, sep, names[i]);
        SDL_PathInfo info;
        if (SDL_GetPathInfo(paths[n], &info) && info.type == SDL_PATHTYPE_FILE && info.size <= 1048576) {
            files[n] = paths[n];
            n++;
        }
    }
    SDL_free(names);
    return mt32_find_roms(files, n, ctrl, pcm, what, what_size);
}

/* A replay's fixes: only those the command line itself names, not f117a.ini's; the log's own come on top. Returns how many were named. */
static int cli_fixes(int argc, char **argv)
{
    int from = 1, n = 0;
    fixes_enable("all", 0);
    for (int i = 1; i < argc; i++) if (!strcmp(argv[i], CONFIG_CLI_MARK)) from = i + 1;      /* no mark: no settings file was read */
    for (int i = from; i + 1 < argc; i++) {
        const int one = !strcmp(argv[i], "--fix"), set = !strcmp(argv[i], "--fixes");
        if (!strcmp(argv[i], "--terrain-masking")) { fixes_enable("TERRAIN", !strcmp(argv[++i], "realistic")); n++; continue; }
        if (!one && !set) continue;
        const char *v = argv[++i];
        n++;
        if (!strcmp(v, one ? "none" : "original")) fixes_enable("all", 0);
        else if (one) fixes_enable(v, 1);
        else if (!strcmp(v, "recommended")) fixes_enable("all", 1);
    }
    return n;
}

/* Saves carry the fix set that last wrote them (docs/roadmap.md, Phase 3), in a file beside the save
 * folder, never in it: the game sees only its own files. Crossing between the original game (every fix
 * off) and a fixed set warns once, since a saved state one setting produces may be one the other never
 * could; other changes of the set pass silently. */
/* R115 (owner, 18 Dec 2026): with no fix holding the pace (D1REAL off), the game runs at the pace of a PC of its era, not a
 * modern machine's. Each era PC is a clock of this machine's DOSBox-style model tuned to 86Box's processor in a low flight
 * (owner, 19 Dec: match the flight, where the game is played): the same frames a second within 1.3% (docs/speed-sweep.md,
 * "A busier scene"); on the parked jet these run 10 to 21% faster than 86Box. Modern, or an Advanced override (a timing model or
 * a clock other than the default), leaves the machine as it was. A replay brings its own clock. */
static const char *g_era_pc;                 /* --era-pc / era-pc in f117a.ini; NULL: never chosen */
static uint64_t era_clock(const char *v)
{
    static const struct { const char *name; uint64_t ips; } ERA[] = {
        { "386DX-25", 4150000ull }, { "386DX-33", 5400000ull }, { "386DX-40", 5800000ull },
        { "486SX-25", 6550000ull }, { "486DX-33", 7850000ull } };
    for (size_t i = 0; v && i < sizeof ERA / sizeof ERA[0]; i++) if (!strcmp(v, ERA[i].name)) return ERA[i].ips;
    return 0;
}
static int pace_held_by_fixes(void)
{
    char cur[FIXES_TEXT];
    fixes_enabled(cur, sizeof cur);
    for (const char *p = cur; (p = strstr(p, "D1REAL")) != NULL; p += 6)
        if ((p == cur || p[-1] == ' ' || p[-1] == ',') && (p[6] == 0 || p[6] == ' ' || p[6] == ',')) return 1;
    return 0;
}

/* A question in the game's window waits for its answer, so it is asked only where somebody can see it: not in a hidden window, a test run or
 * without a real display (CI) - unless F117_ASK_SCRIPT answers it, the test of the question itself. */
static int someone_to_ask(void)
{
    if (getenv("F117_ASK_SCRIPT")) return 1;
    const char *video = SDL_GetCurrentVideoDriver();
    return !getenv("F117_HIDDEN_WINDOW") && !getenv("F117_SETTINGS_AUTOTEST") && !getenv("F117_SHOT_AUTOTEST") &&
           video && strcmp(video, "dummy") && strcmp(video, "offscreen");
}

/* Terrain masking (docs/terrain-masking.md) for a player who never chose: settings from before it existed, brought up to date without the
 * setup wizard's question. Asked once, before the game starts, with "on" marked, and the answer is saved. Never in a replay or a test run, nor
 * without a settings file. A screen of the game's window (ask.h), so a gamepad can answer. */
static int g_terrain = -1;                   /* --terrain-masking / terrain-masking in f117a.ini: 1 realistic, 0 original; -1: never chosen */
static int terrain_ask_wanted(const char *settings_path)
{
    return g_terrain < 0 && !fixes_is_on("TERRAIN") && settings_path[0] && someone_to_ask();
}
/* F117_ASK_SCRIPT (test): "Down,Return", "Move:X:Y", "Click:X:Y" in window pixels, "Shot:FILE.bmp", "Close"; one step a picture. */
static void ask_script(SDL_Window *win, SDL_Renderer *ren, int step)
{
    const char *p = getenv("F117_ASK_SCRIPT");
    for (; p && step > 0; step--) { p = strchr(p, ','); if (p) p++; }
    if (!p || !*p) return;
    char item[300]; snprintf(item, sizeof item, "%.*s", (int)strcspn(p, ","), p);
    float x = 0, y = 0;
    SDL_Event e; SDL_zero(e);
    if (!strncmp(item, "Shot:", 5)) {
        SDL_Surface *s = SDL_RenderReadPixels(ren, NULL);
        if (s) { SDL_SaveBMP(s, item + 5); SDL_DestroySurface(s); }
    } else if (sscanf(item, "Move:%f:%f", &x, &y) == 2 || sscanf(item, "Click:%f:%f", &x, &y) == 2) {
        const int click = item[0] == 'C';
        e.type = click ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_MOTION;
        if (click) { e.button.windowID = SDL_GetWindowID(win); e.button.button = SDL_BUTTON_LEFT; e.button.down = true; e.button.x = x; e.button.y = y; }
        else { e.motion.windowID = SDL_GetWindowID(win); e.motion.x = x; e.motion.y = y; }
        SDL_PushEvent(&e);
    } else if (!strcmp(item, "Close")) { e.type = SDL_EVENT_QUIT; SDL_PushEvent(&e); }
    else if (item[0]) { e.type = SDL_EVENT_KEY_DOWN; e.key.windowID = SDL_GetWindowID(win); e.key.scancode = SDL_GetScancodeFromName(item); e.key.down = true; SDL_PushEvent(&e); }
}
/* One question over the whole window, for the keyboard, the mouse and a gamepad: SDL's own message box knows no gamepad. 0 or 1, the answer;
 * -1 the window was closed. esc: the answer Esc and a gamepad's B take, -1 for none. clock and step: the scripted test controls' clock
 * (vjoy_run) as it opens, and what each picture adds. */
static int ask_window(SDL_Window *win, SDL_Renderer *ren, SDL_Texture *tex, int aspect, const char *title, const char *text,
                      const char *first, const char *second, int esc, uint64_t clock, uint64_t step)
{
    static uint32_t px[ASK_W * ASK_H];
    ask_state q = { title, text, { first, second }, 0, 0 };
    int closed = 0;
    SDL_ShowCursor();
    for (int picture = 0; !q.done && !closed; picture++) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            int gx, gy, key = 0;
            switch (ev.type) {
            case SDL_EVENT_QUIT: closed = 1; break;
            case SDL_EVENT_JOYSTICK_ADDED: dev_open(ev.jdevice.which); break;
            case SDL_EVENT_JOYSTICK_REMOVED: dev_close(ev.jdevice.which); break;
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN: key = couch_menu_scancode(ev.gbutton.button); break;
            case SDL_EVENT_KEY_DOWN: if (!ev.key.repeat) key = ev.key.scancode == SDL_SCANCODE_KP_ENTER ? SDL_SCANCODE_RETURN : (int)ev.key.scancode; break;
            case SDL_EVENT_MOUSE_MOTION:
                window_to_guest(ren, aspect, ev.motion.x, ev.motion.y, &gx, &gy);
                ask_point(&q, 2 * gx, 2 * gy, 0); break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
                window_to_guest(ren, aspect, ev.button.x, ev.button.y, &gx, &gy);
                if (ev.button.button == SDL_BUTTON_LEFT) ask_point(&q, 2 * gx, 2 * gy, 1);
                break;
            default: break;
            }
            if (key == SDL_SCANCODE_UP) ask_press(&q, ASK_UP);
            if (key == SDL_SCANCODE_DOWN) ask_press(&q, ASK_DOWN);
            if (key == SDL_SCANCODE_RETURN) ask_press(&q, ASK_ACCEPT);
            if (key == SDL_SCANCODE_ESCAPE && esc >= 0 && !q.done) { q.choice = esc; q.done = 1; }
        }
        ask_render(&q, px);
        const SDL_FRect dst = output_rect(ren, aspect);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        SDL_UpdateTexture(tex, NULL, px, ASK_W * 4);
        SDL_RenderTexture(ren, tex, NULL, &dst);
        vjoy_run(clock + (uint64_t)picture * step);
        ask_script(win, ren, picture);
        SDL_RenderPresent(ren);
        SDL_Delay(10);
    }
    SDL_HideCursor();
    return closed ? -1 : q.choice;
}
/* 1 realistic, 0 original, -1 the window was closed. */
static int terrain_ask(SDL_Window *win, SDL_Renderer *ren, SDL_Texture *tex, int aspect)
{
    const int answer = ask_window(win, ren, tex, aspect, "TERRAIN MASKING", TERRAIN_QUESTION, "On: mountains hide you, and your targets",
                                  "Off: as in the original game", -1, 0, 1);
    fprintf(stderr, "[terrain-masking] asked: %s\n", answer < 0 ? "closed" : answer ? "original" : "realistic");
    return answer < 0 ? -1 : answer == 0;
}

/* A player who chose no era PC yet (an f117a.ini from before 18 Dec), without a fix holding the pace: asked once, the answer
 * saved. Never asked without a settings file. 0 when the window was closed instead. */
static int era_offer(SDL_Window *win, SDL_Renderer *ren, SDL_Texture *tex, int aspect, const char *settings_path)
{
    if (g_era_pc || !settings_path[0] || !tex || !someone_to_ask()) return 1;
    const int answer = ask_window(win, ren, tex, aspect, "PC OF THE ERA",
        "You are playing without the real-time fixes, so the game's pace depends on the PC it runs on. "
        "On a modern PC it runs faster than on any PC of 1991, which changes the game (enemy missiles hit less often). "
        "Play at the pace of a 486DX-33, the best PC of its day? "
        "You can change this at any time: press ` and choose PC of the era.", "Use a 486DX-33", "Keep modern speed", 1, 0, 1);
    fprintf(stderr, "[era-pc] asked: %s\n", answer < 0 ? "closed" : answer ? "modern" : "486DX-33");
    if (answer < 0) return 0;                                            /* asked again next time */
    g_era_pc = answer ? "Modern" : "486DX-33";
    joy_save(settings_path, "era-pc", g_era_pc);
    return 1;
}

/* No usable graphics card, and the scenery set to reach far (nocard.h, R187): offered once, the answer saved; yes shortens the reach whenever there is no card, and
 * draw-distance itself stays as it is, for the day the card works. 0 when the window was closed instead. */
static int g_nocard = NOCARD_UNDECIDED;      /* --no-card-shorten / no-card-shorten in f117a.ini */
static nocard_step nocard_due(int can_ask)
{
    return g_gpu_tried && g_remaster ? nocard_next(g_gpu != NULL, draw_distance_units(g_draw_choice), draw_distance_units(NOCARD_DISTANCE), g_nocard, can_ask) : NOCARD_NOTHING;
}
static int nocard_offer(SDL_Window *win, SDL_Renderer *ren, SDL_Texture *tex, int aspect, const char *settings_path, int ask, uint64_t clock, uint64_t step)
{
    if (ask) {
        char text[600], now[24];
        snprintf(now, sizeof now, "%s", g_draw_choice);
        if (now[0] >= 'a' && now[0] <= 'z') now[0] -= 32;
        snprintf(text, sizeof text, NOCARD_QUESTION, now);
        const int answer = ask_window(win, ren, tex, aspect, NOCARD_TITLE, text, NOCARD_YES, NOCARD_NO, 1, clock, step);
        if (answer < 0) { fprintf(stderr, "[no-card] asked: closed\n"); return 0; }
        g_nocard = answer ? NOCARD_KEEP : NOCARD_SHORTEN;
        joy_save(settings_path, "no-card-shorten", answer ? "no" : "yes");
    }
    fprintf(stderr, "[no-card] no usable graphics card: draw distance %s%s%s\n", g_draw_choice, g_nocard == NOCARD_SHORTEN ? " shortened to " NOCARD_DISTANCE : " kept", ask ? " (asked)" : "");
    if (g_nocard == NOCARD_SHORTEN) { g_draw_choice = NOCARD_DISTANCE; rerun_set_distance(draw_distance_units(g_draw_choice)); }
    return 1;
}

/* A save's fix set without terrain masking: that is a setting of its own and leaves nothing behind in a save. */
static void without_terrain(char *ids)
{
    char *p = strstr(ids, "TERRAIN");
    if (!p) return;
    char *rest = p + strlen("TERRAIN");
    if (*rest == ' ') rest++; else if (p > ids) p--;
    memmove(p, rest, strlen(rest) + 1);
}

static void save_fixset_check(const char *save, SDL_Window *win)
{
    char path[760], cur[FIXES_TEXT], prev[FIXES_TEXT] = { 0 };
    size_t len = strlen(save);
    while (len && (save[len - 1] == '/' || save[len - 1] == '\\')) len--;   /* beside the folder, not in it */
    snprintf(path, sizeof path, "%.*s.fixset", (int)len, save);
    fixes_enabled(cur, sizeof cur);
    without_terrain(cur);
    FILE *f = fopen(path, "rb");
    if (f) {
        const size_t n = fread(prev, 1, sizeof prev - 1, f);
        prev[n] = 0;
        prev[strcspn(prev, "\r\n")] = 0;
        fclose(f);
        if (!prev[0] != !cur[0] && !getenv("F117_HIDDEN_WINDOW")) {   /* a hidden test run shows no dialog: one reached the owner's screen (18 Dec) */
            char text[400];
            snprintf(text, sizeof text,
                     "These saves were last played %s, and this session plays %s.\n\n"
                     "A pilot's saved state from one may be one the other could never produce.",
                     prev[0] ? "with fixes" : "as the original game, with every fix off",
                     cur[0] ? "with fixes" : "as the original game, with every fix off");
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "F-117A", text, win);
        }
    }
    f = fopen(path, "wb");
    if (f) { fprintf(f, "%s\n", cur); fclose(f); }
}

/* The settings menu saved a setting that is read when the game starts: offer to start it again. 1 yes, 0 later, -1 the window was closed. */
static int restart_wanted(SDL_Window *win, SDL_Renderer *ren, SDL_Texture *tex, int aspect, uint64_t clock, uint64_t step)
{
    if(getenv("F117_SETTINGS_AUTOTEST"))return 1;
    if (!someone_to_ask()) return 0;
    const int answer = ask_window(win, ren, tex, aspect, "SETTINGS SAVED", "Some of these settings apply when the game next starts. "
                                  "Restart now? A mission in progress is not saved.", "Restart now", "Later", 1, clock, step);
    fprintf(stderr, "[settings-restart] asked: %s\n", answer < 0 ? "closed" : answer ? "later" : "now");
    return answer < 0 ? -1 : answer == 0;
}

/* Start the game again with the arguments it was given (each quoted: the C runtime joins them into one
 * command line, so a path with a space would otherwise split). The caller then quits. */
static int restart_game(char **orig_argv, const char *extra1, const char *extra2)
{
    if (getenv("F117_RESTART_DRYRUN")) {            /* diagnostic: say what would be started, start nothing */
        for (int i = 0; orig_argv[i]; i++) fprintf(stderr, "%s ", orig_argv[i]);
        fprintf(stderr, "%s %s\n", extra1 ? extra1 : "", extra2 ? extra2 : "");
        return 1;
    }
#ifdef _WIN32
    int n = 0;
    while (orig_argv[n]) n++;
    char **q = (char **)calloc((size_t)n + 3, sizeof *q);
    if (!q) return 0;
    for (int i = 0; i < n; i++) {
        q[i] = config_quote_arg(orig_argv[i]);
        if (!q[i]) {for(int j=0;j<i;j++)free(q[j]);free(q);return 0;}
    }
    int m = n;
    if (extra1) q[m++] = config_quote_arg(extra1);
    if (extra2) q[m++] = config_quote_arg(extra2);
    int ok=1;
    for(int i=0;i<m;i++) if(!q[i])ok=0;
    if(ok) {
        if(getenv("F117_SETTINGS_SCRIPT")) {set_env("F117_SETTINGS_SCRIPT","");set_env("F117_SETTINGS_CHILD","1");}
        const intptr_t child=_spawnvp(_P_NOWAIT,orig_argv[0],(const char *const *)q);
        ok=child!=-1;
        if(getenv("F117_SETTINGS_TRACE"))fprintf(stderr,"[settings-restart] pid %lu\n",ok ? (unsigned long)GetProcessId((HANDLE)child) : 0ul);
        if(ok)CloseHandle((HANDLE)child);
    }
    for(int i=0;i<m;i++)free(q[i]);free(q);
    return ok;
#else
    int n = 0;
    while (orig_argv[n]) n++;
    char **q = (char **)calloc((size_t)n + 3, sizeof *q);
    if (!q) return 0;
    memcpy(q, orig_argv, (size_t)n * sizeof *q);
    if (extra1) q[n++] = (char *)extra1;
    if (extra2) q[n++] = (char *)extra2;
    if (getenv("F117_SETTINGS_SCRIPT")) { set_env("F117_SETTINGS_SCRIPT", ""); set_env("F117_SETTINGS_CHILD", "1"); }
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    if (runlog_is_own()) {                          /* the output goes to our own log: the new game then opens a log of its own */
        posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
        posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    }
    pid_t child = 0;
    const int rc = posix_spawnp(&child, q[0], &fa, NULL, q, environ);
    posix_spawn_file_actions_destroy(&fa);
    free(q);
    if (rc) fprintf(stderr, "restart: %s\n", strerror(rc));
    if (getenv("F117_SETTINGS_TRACE")) fprintf(stderr, "[settings-restart] pid %ld\n", rc ? 0L : (long)child);
    return !rc;
#endif
}

/* --sound adlib|roland|speaker: answer SETUP's two questions ourselves (is there a joystick: no; which sound driver),
 * as the gate's routes do: keys typed at fixed instruction counts after SETUP starts. Never during a replay, which
 * brings its own inputs; the typed keys are recorded like any other input. */
static char g_setup_sound;                           /* the digit SETUP wants: '1' speaker, '2' AdLib, '3' Roland; 0 = ask */
static int g_settings_child;
static char g_script_shot[300];                      /* F117_SETTINGS_SCRIPT, Shot:FILE.bmp: save the window there before this picture is shown */

static void setup_key(machine_t *m, uint64_t at, char key)
{
    char text[2] = { key, 0 };
    const char *k = text;
    uint8_t mk[4], br[4];
    int nm, nb;
    if (!keys_next(&k, mk, &nm, br, &nb)) return;
    const uint64_t hold = 540000;                    /* as 60 ms at the gate's 9 million a second */
    for (int i = 0; i < nm; i++) { machine_input in = { 0 }; in.at = at; in.type = INPUT_KEY; in.byte = mk[i]; machine_input_at(m, &in); }
    for (int i = 0; i < nb; i++) { machine_input in = { 0 }; in.at = at + hold; in.type = INPUT_KEY; in.byte = br[i]; machine_input_at(m, &in); }
}

static void app_module_load(void *user, machine_t *m, const char *name, const uint8_t *file, size_t len, int kind,
                            uint16_t load_seg, uint16_t reloc)
{
    recomp_module_load(user, m, name, file, len, kind, load_seg, reloc);
    if(getenv("F117_SETTINGS_TRACE") && (kind!=MODLOAD_OVERLAY))
        fprintf(stderr,"[settings-module] child=%d %s clock=%llu seg=%04X\n",g_settings_child,name,(unsigned long long)m->cpu.icount,(unsigned)load_seg);
    if (kind == MODLOAD_OVERLAY && strlen(name) == 10 && !SDL_strcasecmp(name + 1, "SOUND.117")) {   /* the driver SETUP chose, for the log (issue #4) */
        static char last;
        const char c = (char)SDL_toupper((unsigned char)name[0]);
        g_driver = c;
        apply_volumes();                            /* the speaker's level depends on the driver */
        if (c != last) {
            last = c;
            fprintf(stderr, "[sound] the game loaded %s (%s); AdLib effects beside it %s, Mac recordings %s\n", name,
                    c == 'A' ? "AdLib" : c == 'R' ? "Roland" : c == 'I' ? "PC speaker" : "?", g_side ? "on" : "off", g_mac ? "on" : "off");
        }
    }
    if (kind != MODLOAD_OVERLAY) {
        m->exec_hook_n = 0;
        g_hk_door = g_hk_empty = g_hk_pause = g_hk_engine = g_hk_stamp = ~0u;   /* a new program: every watch is placed again */
        g_speed_hook = ~0u;
        g_rlive_base = ~0u;
        g_marker_hook = ~0u;
        g_hook_flight = !SDL_strcasecmp(name, "VGAME.EXE");
        g_vgame_ds = g_hook_flight ? (uint16_t)(load_seg + 0x1E42) : 0;     /* VGAME's DGROUP (tools/landing_pilot.py) */
        g_setup_hide = 0;
        g_setup_running = !SDL_strcasecmp(name, "SETUP.EXE");
        g_setup_yn = 0;
        g_vgame_start_hold = g_hook_flight; g_start_copies = 0;
        g_vgame_start_icount = m->cpu.icount;
        if (g_mac || g_side || g_subtitles) {                                  /* each program's sound stub: a far jump slot the driver patches */
            static const struct { const char *name; uint16_t seg, ip; } slot[] = {
                { "VGAME.EXE", 0x1E42, 0x0313 }, { "START.EXE", 0x0A95, 0x6BB1 }, { "END.EXE", 0x05FA, 0x25F3 },
                { "PLAYER.EXE", 0x02A3, 0x13B9 },       /* the intro: its music is id 3 */
            };
            for (unsigned k = 0; k < sizeof slot / sizeof slot[0]; k++)
                if (!SDL_strcasecmp(name, slot[k].name)) {
                    m->exec_hook[0].cs = (uint16_t)(load_seg + slot[k].seg);
                    m->exec_hook[0].ip = slot[k].ip;
                    m->exec_hook_n = 1;
                }
        }
        g_hk_stamp = ~0u;
        if (g_mac && !SDL_strcasecmp(name, "START.EXE") && m->exec_hook_n < EXEC_HOOKS_LIVE_MAX) {   /* the Mac-only moment of the front end */
            g_hk_stamp = m->exec_hook_n++;
            m->exec_hook[g_hk_stamp].cs = load_seg;
            m->exec_hook[g_hk_stamp].ip = 0x28CE;
        }
        if (!SDL_strcasecmp(name, "VGAME.EXE")) {
            if (g_remaster && !g_rlive) {
                g_rlive = remaster_live_new(960, 720);
                ext_cockpit_apply();
                if (!g_gpu) gpu_compose_start();
                if (g_scale >= 1) { const int ww = wide_width(); if (ww) wide_prepare(ww); }
            }
            if (g_rlive) g_rlive_base = remaster_live_arm(g_rlive, m, load_seg);
            g_marker_hook = ~0u;
            if (g_rlive && rerun_hud_markers_precise()) {
                if (m->exec_hook_n < EXEC_HOOKS_LIVE_MAX) {
                    g_marker_hook = m->exec_hook_n++;
                    m->exec_hook[g_marker_hook].cs = load_seg;
                    m->exec_hook[g_marker_hook].ip = 0xB5DC;
                } else fprintf(stderr, "[marker] no slot for the read-only projection watch\n");
            }
            static const rerun_collector coll = { copy_begin, copy_exec, NULL, NULL, copy_native, copy_placement_return, copy_native_batch, copy_native_commit, copy_overlay_dot, copy_overlay_rect, copy_overlay_line, copy_native_commit_range, copy_far_air_dot, copy_native_rebatch, copy_end_hold, copy_end_cut, NULL, copy_mfd_pose, copy_model_step };
            static rerun_collector coll_places;
            if (remaster_live_places_wanted()) { coll_places = coll; coll_places.place = copy_place; }
            if (g_rlive && !g_rlive_copy) {                 /* the copies' collector: the same watched entries (the snapshot keeps the table) */
                g_rlive_copy = remaster_live_new(960, 720);
                if (getenv("F117_STAGE2")) g_s2.scene = remaster_live_new(960, 720);   /* Stage 2: the sliced scene copies' own instance (not deferred: its done frame is cloned at once) */
                g_rlive_copies[0] = g_rlive_copy;
                if (g_rlive_copy && (getenv("F117_PIPELINE") || g_ca2.on)) g_rlive_copies[1] = remaster_live_new(960, 720);
                if (g_rlive_copy && g_ca2.on) g_rlive_copies[2] = remaster_live_new(960, 720);
                /* worker mode: the copy stages its frame and the loop commits it (this object exists only once the game is loaded, after the worker thread was made) */
                if (g_rlive_copy && g_pwx.thread && !getenv("F117_BLEND_CHECK"))
                    for (int k = 0; k < 3; k++) if (g_rlive_copies[k]) remaster_live_set_deferred(g_rlive_copies[k], 1);
            }
            if (g_rlive_copy) rerun_set_collector(coll_places.place ? &coll_places : &coll);
            g_hk_door = g_hk_empty = g_hk_pause = g_hk_engine = ~0u; g_pause_open = 0; g_door_done = 0;
            if (g_mac) {                                    /* the Mac-only moments (g_mac_only, read at each one): watched, never taken */
                static const uint16_t ip[4] = { 0x1BCE, 0x462E, 0x3A4E, 0xD41F };
                unsigned *const slot[4] = { &g_hk_door, &g_hk_empty, &g_hk_pause, &g_hk_engine };
                for (int k = 0; k < 4 && m->exec_hook_n < EXEC_HOOKS_LIVE_MAX; k++) {
                    *slot[k] = m->exec_hook_n++;
                    m->exec_hook[*slot[k]].cs = load_seg;
                    m->exec_hook[*slot[k]].ip = ip[k];
                }
            }
        }
    }
    if (kind != MODLOAD_OVERLAY && g_setup_sound && !SDL_strcasecmp(name, "SETUP.EXE")) {
        /* The joystick question: yes when one is wanted (joystick = yes, or auto with a controller connected). SETUP
         * then asks for its calibration, typed here as port readings (joymap.h jm_calibration): the centre and the
         * corner SETUP measures are exactly the port values a live stick gives at those positions. */
        const int stick = g_jm.joystick == 1 || (g_jm.joystick == 2 && g_ndev > 0);
        if(getenv("F117_SETTINGS_TRACE"))fprintf(stderr,"[settings-autoanswer] child=%d %c %c\n",g_settings_child,stick ? 'Y' : 'N',g_setup_sound);
        g_setup_hide = 1;
        g_stick_yes = stick;
        g_setup_icount = m->cpu.icount;
        setup_key(m, m->cpu.icount + 200000, stick ? 'Y' : 'N');
        if (!stick) setup_key(m, m->cpu.icount + 2000000, g_setup_sound);
        else {
            const double ips = m->ips ? (double)m->ips : 60000000.0;
            jm_calibration_step st[16];
            const int n = jm_calibration(st, 16);
            for (int i = 0; i < n; i++) {
                const uint64_t at = m->cpu.icount + (uint64_t)(st[i].at * ips);
                if (st[i].x < 0) { setup_key(m, at, g_setup_sound); g_calib_until = at; continue; }
                machine_input in = { 0 };
                in.at = at; in.type = INPUT_JOY; in.present = 1;
                in.axis[0] = (uint16_t)st[i].x; in.axis[1] = (uint16_t)st[i].y; in.axis[2] = in.axis[3] = 0x100;
                in.buttons = (uint16_t)st[i].buttons;
                machine_input_at(m, &in);
            }
        }
    }
}

static int newest_first(const void *a, const void *b)
{
    return strcmp(*(char *const *)b, *(char *const *)a);
}

/* Watch a flight: the recorded sessions (sessions/session-<time>/ beside the save folder) that have an input log,
 * newest first, each shown as its date and the log's size. */
static void fill_flight_list(settings_state *st, const char *save_dir)
{
    char sessions[900];
    snprintf(sessions, sizeof sessions, "%s/../sessions", save_dir);
    int n = 0;
    char **names = SDL_GlobDirectory(sessions, "session-*", 0, &n);
    if (!names) return;
    qsort(names, (size_t)n, sizeof *names, newest_first);
    int listed = 0;
    for (int k = 0; k < n && listed < 16; k++) {
        char log[1000];
        snprintf(log, sizeof log, "%s/%s/input.log", sessions, names[k]);
        SDL_PathInfo info;
        if (!SDL_GetPathInfo(log, &info) || info.type != SDL_PATHTYPE_FILE) continue;
        unsigned y, mo, d, h, mi, se;
        char what[64];
        if (sscanf(names[k], "session-%4u%2u%2u-%2u%2u%2u", &y, &mo, &d, &h, &mi, &se) == 6)
            snprintf(what, sizeof what, "%04u-%02u-%02u %02u:%02u:%02u  %llu KB", y, mo, d, h, mi, se,
                     (unsigned long long)((info.size + 1023) / 1024));
        else snprintf(what, sizeof what, "%s", names[k]);
        settings_set_flight(st, listed++, names[k], what);
    }
    SDL_free(names);
}

/* A message over the picture on a dark band, in the 8x16 font: doubled when it fits the 640-wide frame, else at its own size,
 * word-wrapped onto up to three lines so nothing is cut off. bottom_anchor: the band's bottom edge is at y (it grows upward,
 * for subtitles); otherwise its top edge is at y (it grows downward, for notes). The two live in different places so they never overlap. */
static void draw_banner(uint32_t *px, const char *text, int y, int bottom_anchor, int want_big)
{
    enum { MAXW = 600, MAXLINES = 3 };
    const int len = (int)strlen(text);
    const int big = want_big && len * 16 <= MAXW;
    const int sc = big ? 2 : 1, cw = 8 * sc, ch = 16 * sc, per = MAXW / cw;
    char lines[MAXLINES][128];
    int starts[MAXLINES], lens[MAXLINES], n = 0, pos = 0;
    while (pos < len && n < MAXLINES) {
        while (text[pos] == ' ') pos++;
        if (pos >= len) break;
        int end = pos + per;
        if (end >= len) end = len;
        else { int k = end; while (k > pos && text[k] != ' ') k--; if (k > pos) end = k; }
        int l = end - pos; if (l > 127) l = 127;
        memcpy(lines[n], text + pos, (size_t)l); lines[n][l] = 0;
        starts[n] = pos; lens[n] = l; n++;
        pos = end;
    }
    if (n == 0) return;
    if (pos < len && n == MAXLINES) { /* still more: end the last line with dots instead of dropping it silently */
        int l = lens[n - 1]; if (l > per) l = per;
        if (l > 3) { lines[n - 1][l - 3] = '.'; lines[n - 1][l - 2] = '.'; lines[n - 1][l - 1] = '.'; lines[n - 1][l] = 0; lens[n - 1] = l; }
    }
    (void)starts;
    const int pad = 6, bh = n * ch + 2 * pad;
    const int top = bottom_anchor ? y - bh : y;
    int widest = 0;
    for (int i = 0; i < n; i++) if (lens[i] > widest) widest = lens[i];
    const int bw = widest * cw + 4 * pad, bx = (640 - bw) / 2;
    for (int yy = top; yy < top + bh; yy++)
        for (int xx = bx; xx < bx + bw; xx++)
            if (xx >= 0 && xx < 640 && yy >= 0 && yy < 400) px[yy * 640 + xx] = 0xC0000000u;
    for (int i = 0; i < n; i++) {
        const int w = lens[i] * cw, x0 = (640 - w) / 2, y0 = top + pad + i * ch;
        for (int j = 0; j < lens[i]; j++) {
            const unsigned char c0 = (unsigned char)lines[i][j];
            for (int r = 0; r < 16; r++)
                for (int c = 0; c < 8; c++)
                    if (FONT8X16[c0][r] & (0x80 >> c))
                        for (int dy = 0; dy < sc; dy++)
                            for (int dx = 0; dx < sc; dx++) {
                                const int xx = x0 + j * cw + c * sc + dx, yy = y0 + r * sc + dy;
                                if (xx >= 0 && xx < 640 && yy >= 0 && yy < 400) px[yy * 640 + xx] = 0xFFFFFFFFu;
                            }
        }
    }
}
/* The subtitle line over the picture: large when it fits, wrapped and smaller when not, above the lower edge. */
static void draw_subtitle(uint32_t *px, const char *line) { if (g_sub_top) draw_banner(px, line, 8, 0, !g_sub_normal); else draw_banner(px, line, 368, 1, !g_sub_normal); }
/* A short note (screenshot saved, ...): small, at the top of the picture, clear of the subtitles. */
static void draw_note(uint32_t *px, const char *line) { if (g_sub_top) draw_banner(px, line, 368, 1, 0); else draw_banner(px, line, 8, 0, 0); }

/* The settings menu's fix picker: every fix with what it does and whether it is on in this run (fixes_list). */
_Static_assert(SETTINGS_MAX_FIXES >= FIXES_MAX, "the menu must hold every fix");
static void fill_fix_picker(settings_state *st)
{
    FILE *f = tmpfile();
    if (!f) return;
    fixes_list(f);
    rewind(f);
    char line[512];
    for (int i = 0; fgets(line, sizeof line, f) && i < SETTINGS_MAX_FIXES; i++) {
        char id[16] = "", state[8] = "";
        int used = 0;
        if (sscanf(line, "%15s %7s %n", id, state, &used) < 2 || !strcmp(id, "TERRAIN")) { i--; continue; }     /* it has a row of its own */
        char *what = line + used;
        what[strcspn(what, "\r\n")] = 0;
        settings_set_fix(st, i, id, what, !strcmp(state, "on"));
        st->pick_default[i]=(unsigned char)fixes_default_enabled(id);
        if(getenv("F117_SETTINGS_TRACE"))fprintf(stderr,"[settings-default-fix] %s=%d\n",id,st->pick_default[i]);
    }
    fclose(f);
}

/* The picker closed with a change: write fixes = custom and the list of fixes that are on to the INI file. */
static void write_custom_fixes(settings_state *st, const char *path)
{
    char list[FIXES_TEXT] = "";
    for (int i = 0; i < st->pick_count; i++)
        if (st->pick_on[i]) {
            const size_t used = strlen(list);
            snprintf(list + used, sizeof list - used, "%s%s", used ? ", " : "", st->pick_id[i]);
        }
    char *text = config_read_file(path);
    char *a = config_set(text ? text : "", "fixes", "custom");
    char *b = a ? config_set(a, "fix", list[0] ? list : "none") : NULL;
    FILE *f = b ? fopen(path, "wb") : NULL;
    if (f) {
        fputs(b, f);
        fclose(f);
        settings_mark_saved(st, "fixes", "custom");
        st->fixes_edited=1;
        snprintf(st->note, sizeof st->note, "Custom fixes saved; applies after restart");
    } else snprintf(st->note, sizeof st->note, "Could not write f117a.ini");
    free(text);
    free(a);
    free(b);
}

/* The game's data folder (saved pilots, recorded flights, screenshots, the watch copy) is %APPDATA%\OpenNighthawk. Before 10 November 2026 it was
 * %APPDATA%\F117Recomp\F-117A. The first run after the rename moves the old folder there, so nothing is lost and the recorded flights still replay; if the new folder
 * already exists both are left alone. Only for the default location: a --save folder is never touched. On Windows both come from the APPDATA environment variable
 * (a test can point it at a scratch folder); elsewhere the platform's preference folder is used. The result ends with a path separator. */
static void default_data_folder(char *out, size_t cap)
{
    if (g_portable) {                                   /* portable.txt: everything stays in the install folder */
        hostfiles_portable_data(out, cap, g_base_dir);
        char dir[800];
        snprintf(dir, sizeof dir, "%s", out);
        const size_t n = strlen(dir);
        if (n && (dir[n - 1] == '\\' || dir[n - 1] == '/')) dir[n - 1] = 0;
        SDL_CreateDirectory(dir);
        return;
    }
#ifdef _WIN32
    const char *appdata = getenv("APPDATA");
    if (appdata && *appdata) {
        char old_dir[900], old_parent[900], new_dir[900];
        snprintf(old_dir, sizeof old_dir, "%s\\F117Recomp\\F-117A", appdata);
        snprintf(old_parent, sizeof old_parent, "%s\\F117Recomp", appdata);
        snprintf(new_dir, sizeof new_dir, "%s\\OpenNighthawk", appdata);
        SDL_PathInfo info;
        if (SDL_GetPathInfo(old_dir, &info) && info.type == SDL_PATHTYPE_DIRECTORY && !SDL_GetPathInfo(new_dir, &info)) {
            if (SDL_RenamePath(old_dir, new_dir)) {
                SDL_RemovePath(old_parent);         /* only succeeds when it is empty */
                fprintf(stderr, "Moved the saved pilots and recorded flights from %s to %s\n", runlog_path(old_dir), runlog_path(new_dir));
            } else {
                fprintf(stderr, "Could not move %s to %s (%s); a new data folder is started there\n", runlog_path(old_dir), runlog_path(new_dir), SDL_GetError());
            }
        }
        SDL_CreateDirectory(new_dir);
        snprintf(out, cap, "%s\\", new_dir);
        return;
    }
#endif
    char *base = SDL_GetPrefPath(NULL, "OpenNighthawk");
    snprintf(out, cap, "%s", base ? base : "./");
    SDL_free(base);
}

#ifdef _WIN32
/* On a crash (always installed, 8 Dec 2026; formerly F117_CRASH_TRACE): the fault and a symbolised stack on stderr, so the runtime log keeps it
 * (dbghelp.dll loaded at run time; the .pdb beside the executable). */
#include <dbghelp.h>
typedef BOOL (WINAPI *symInit_fn)(HANDLE, PCSTR, BOOL);
typedef BOOL (WINAPI *symFromAddr_fn)(HANDLE, DWORD64, PDWORD64, PSYMBOL_INFO);
typedef BOOL (WINAPI *symLine_fn)(HANDLE, DWORD64, PDWORD, PIMAGEHLP_LINE64);
static LONG WINAPI crash_trace_filter(EXCEPTION_POINTERS *ep)
{
    static volatile LONG once;
    if (InterlockedExchange(&once, 1)) return EXCEPTION_CONTINUE_SEARCH;
    fprintf(stderr, "[crash] exception %08lX at %p (thread %lu)", (unsigned long)ep->ExceptionRecord->ExceptionCode, ep->ExceptionRecord->ExceptionAddress, (unsigned long)GetCurrentThreadId());
    if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && ep->ExceptionRecord->NumberParameters >= 2)
        fprintf(stderr, ", %s address %p", ep->ExceptionRecord->ExceptionInformation[0] ? "writing" : "reading", (void *)ep->ExceptionRecord->ExceptionInformation[1]);
    fprintf(stderr, "\n");
    HMODULE dh = LoadLibraryA("dbghelp.dll");
    symInit_fn init = dh ? (symInit_fn)GetProcAddress(dh, "SymInitialize") : NULL;
    symFromAddr_fn from = dh ? (symFromAddr_fn)GetProcAddress(dh, "SymFromAddr") : NULL;
    symLine_fn line = dh ? (symLine_fn)GetProcAddress(dh, "SymGetLineFromAddr64") : NULL;
    char dir[MAX_PATH]; GetModuleFileNameA(NULL, dir, sizeof dir);
    char *slash = strrchr(dir, '\\'); if (slash) *slash = 0;
    const HANDLE proc = GetCurrentProcess();
    if (init) init(proc, dir, TRUE);
    void *frames[32];
    const USHORT n = CaptureStackBackTrace(0, 32, frames, NULL);
    for (USHORT i = 0; i < n; i++) {
        char buf[sizeof(SYMBOL_INFO) + 256];
        SYMBOL_INFO *sym = (SYMBOL_INFO *)buf; memset(sym, 0, sizeof *sym); sym->SizeOfStruct = sizeof(SYMBOL_INFO); sym->MaxNameLen = 255;
        DWORD64 disp = 0; DWORD ld = 0; IMAGEHLP_LINE64 il; memset(&il, 0, sizeof il); il.SizeOfStruct = sizeof il;
        const int have = from && from(proc, (DWORD64)(uintptr_t)frames[i], &disp, sym);
        const int haveline = have && line && line(proc, (DWORD64)(uintptr_t)frames[i], &ld, &il);
        fprintf(stderr, "[crash]   #%u %p %s%s", (unsigned)i, frames[i], have ? sym->Name : "?", haveline ? " " : "");
        if (haveline) fprintf(stderr, "%s:%lu", runlog_path(il.FileName), (unsigned long)il.LineNumber);
        fprintf(stderr, "\n");
    }
    fflush(stderr);
    bgwrite_drain(&g_bgw, 500);                        /* the last inputs before the crash reach the recording */
    return EXCEPTION_CONTINUE_SEARCH;
}

/* Rotating runtime logs (hostfiles.h): with no console, file or pipe taking the output (started from a shortcut, Explorer or
 * RecompLauncher), what the app prints goes to logs\f117a-YYYYMMDD-HHMMSS.log beside the exe, and only the newest
 * HOSTLOG_KEEP are kept. Output that is already redirected (scripts, tests, the gates) is left as it is. */
static void runtime_log_open(int argc, char **argv)
{
    HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
    if (h != NULL && h != INVALID_HANDLE_VALUE && GetFileType(h) != FILE_TYPE_UNKNOWN) return;
    char dir[900];
    snprintf(dir, sizeof dir, "%slogs", g_base_dir);
    CreateDirectoryA(dir, NULL);
    char pattern[960], *names[256];
    int n = 0;
    snprintf(pattern, sizeof pattern, "%s\\f117a-*.log", dir);
    WIN32_FIND_DATAA fd;
    HANDLE find = FindFirstFileA(pattern, &fd);
    if (find != INVALID_HANDLE_VALUE) {
        do if (n < 256 && !(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) names[n++] = _strdup(fd.cFileName);
        while (FindNextFileA(find, &fd));
        FindClose(find);
    }
    int old[256];
    const int drop = hostlog_old((const char *const *)names, n, HOSTLOG_KEEP, old);
    char path[1100];
    for (int i = 0; i < drop; i++) { snprintf(path, sizeof path, "%s\\%s", dir, names[old[i]]); DeleteFileA(path); }
    for (int i = 0; i < n; i++) free(names[i]);
    SYSTEMTIME t;
    GetLocalTime(&t);
    char name[64];
    hostlog_name(name, sizeof name, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    snprintf(path, sizeof path, "%s\\%s", dir, name);
    for (int k = 2; GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES && k < 50; k++)   /* two starts in one second */
        snprintf(path, sizeof path, "%s\\%.*s-%d.log", dir, (int)strlen(name) - 4, name, k);
    if (!freopen(path, "a", stderr)) return;
    setvbuf(stderr, NULL, _IONBF, 0);                   /* a crash report must reach the file */
    if (freopen(path, "a", stdout)) setvbuf(stdout, NULL, _IONBF, 0);
    fprintf(stderr, "OpenNighthawk runtime log, started %04d-%02d-%02d %02d:%02d:%02d%s\ncommand line:", t.wYear, t.wMonth, t.wDay,
            t.wHour, t.wMinute, t.wSecond, g_portable ? " (portable)" : "");
    char text[1200];
    for (int i = 0; i < argc; i++) fprintf(stderr, " %s", runlog_private(text, sizeof text, argv[i], getenv("USERPROFILE")));
    fputc('\n', stderr);
}
#endif

/* ---- the couch: a gamepad alone (couch.h) ---------------------------------- */
_Static_assert(COUCH_BTN_SOUTH == (int)SDL_GAMEPAD_BUTTON_SOUTH && COUCH_BTN_EAST == (int)SDL_GAMEPAD_BUTTON_EAST &&
               COUCH_BTN_BACK == (int)SDL_GAMEPAD_BUTTON_BACK && COUCH_BTN_START == (int)SDL_GAMEPAD_BUTTON_START &&
               COUCH_BTN_DPAD_UP == (int)SDL_GAMEPAD_BUTTON_DPAD_UP && COUCH_BTN_DPAD_DOWN == (int)SDL_GAMEPAD_BUTTON_DPAD_DOWN &&
               COUCH_BTN_WEST == (int)SDL_GAMEPAD_BUTTON_WEST && COUCH_BTN_NORTH == (int)SDL_GAMEPAD_BUTTON_NORTH &&
               COUCH_BTN_LEFT_SHOULDER == (int)SDL_GAMEPAD_BUTTON_LEFT_SHOULDER && COUCH_BTN_RIGHT_SHOULDER == (int)SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER &&
               COUCH_BTN_RIGHT_STICK == (int)SDL_GAMEPAD_BUTTON_RIGHT_STICK &&
               COUCH_BTN_DPAD_LEFT == (int)SDL_GAMEPAD_BUTTON_DPAD_LEFT && COUCH_BTN_DPAD_RIGHT == (int)SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
               "couch.h button numbers are SDL's");
_Static_assert(COUCH_SC_RETURN == (int)SDL_SCANCODE_RETURN && COUCH_SC_ESCAPE == (int)SDL_SCANCODE_ESCAPE && COUCH_SC_GRAVE == (int)SDL_SCANCODE_GRAVE &&
               COUCH_SC_UP == (int)SDL_SCANCODE_UP && COUCH_SC_DOWN == (int)SDL_SCANCODE_DOWN && COUCH_SC_LEFT == (int)SDL_SCANCODE_LEFT &&
               COUCH_SC_MINUS == (int)SDL_SCANCODE_MINUS && COUCH_SC_EQUALS == (int)SDL_SCANCODE_EQUALS && COUCH_SC_F1 == (int)SDL_SCANCODE_F1 &&
               COUCH_SC_PAGEUP == (int)SDL_SCANCODE_PAGEUP && COUCH_SC_TAB == (int)SDL_SCANCODE_TAB &&
               COUCH_AXIS_LEFT_TRIGGER == (int)SDL_GAMEPAD_AXIS_LEFT_TRIGGER && COUCH_AXIS_RIGHT_TRIGGER == (int)SDL_GAMEPAD_AXIS_RIGHT_TRIGGER &&
               COUCH_SC_PAGEDOWN == (int)SDL_SCANCODE_PAGEDOWN && COUCH_SC_RIGHT == (int)SDL_SCANCODE_RIGHT, "couch.h key numbers are SDL's");

/* A mark in the raw code of the keys this program pushes itself (no keyboard sends F1xx): PAD, a gamepad button stood for it; ALONE, no
 * release follows it. */
enum { HOST_KEY_PAD = 0xF101, HOST_KEY_ALONE = 0xF102 };
static int host_key_is(Uint16 raw, int mark) { return (raw & 0xFF00) == 0xF100 && (raw & mark & 0xFF); }
static int g_menu_pad;                 /* the menu was last used from a gamepad: the tab strip names its buttons */

/* A gamepad's key press and release for the app's own keyboard handling (the menu), as if typed. */
static void push_host_key(SDL_Scancode sc, SDL_Keymod mod)
{
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_KEY_DOWN; e.key.scancode = sc; e.key.key = SDL_GetKeyFromScancode(sc, SDL_KMOD_NONE, false); e.key.down = true;
    e.key.mod = mod; e.key.raw = HOST_KEY_PAD;
    SDL_PushEvent(&e);
    e.type = SDL_EVENT_KEY_UP; e.key.down = false;
    SDL_PushEvent(&e);
}

/* Back is the player's own when a controller key or fire button uses it. */
static int couch_back_bound(void)
{
    if (g_pad.fire1 == SDL_GAMEPAD_BUTTON_BACK || g_pad.fire2 == SDL_GAMEPAD_BUTTON_BACK) return 1;
    for (int j = 0; j < g_npadkeys; j++) if (g_padkeys[j].button == SDL_GAMEPAD_BUTTON_BACK) return 1;
    return 0;
}

/* A gamepad button press: SETUP's answers while it waits for them, the menu's keys while it is open, Back to open it.
 * Returns 1 when the press was taken here. live: not a replay; menu_ok: the menu can open (a settings file, its texture). */
static int couch_button(const settings_state *set, int button, int live, int menu_ok, int ref_open, int ref_wait)
{
    if (manualview_is_open()) {                      /* the Manual tab: X and Y change the size, R3 opens the page's note (the triggers: couch_trigger) */
        const int sc = couch_manual_scancode(button);
        if (sc) { push_host_key((SDL_Scancode)sc, SDL_KMOD_NONE); return 1; }
    }
    if (set->open || ref_open || manualview_is_open()) {
        if (ref_wait || (set->open && (set->bind_target || set->text_edit >= 0))) return 0;   /* waiting for a control, or typing */
        if (button == SDL_GAMEPAD_BUTTON_BACK && couch_back_toggles(couch_back_bound())) { push_host_key(SDL_SCANCODE_GRAVE, SDL_KMOD_NONE); return 1; }
        const int step = couch_tab_step(button);     /* LB and RB: the tab before or after, as Shift+Tab and Tab */
        if (step) { push_host_key(SDL_SCANCODE_TAB, step < 0 ? SDL_KMOD_LSHIFT : SDL_KMOD_NONE); return 1; }
        const int sc = couch_menu_scancode(button);
        if (sc) { push_host_key((SDL_Scancode)sc, SDL_KMOD_NONE); return 1; }
        return 0;
    }
    if (live && g_setup_running && !g_setup_hide) {      /* SETUP is asking: typed keys, recorded like the keyboard's */
        const char ch = couch_setup_key(button, g_setup_yn);
        if (ch) {
            setup_key(&H.m, H.m.cpu.icount, ch);
            if (ch == 'Y' || ch == 'N') g_setup_yn = 1;
            return 1;
        }
    }
    if (button == SDL_GAMEPAD_BUTTON_BACK && live && menu_ok && couch_back_toggles(couch_back_bound())) {
        push_host_key(SDL_SCANCODE_GRAVE, SDL_KMOD_NONE);
        return 1;
    }
    return 0;
}

/* A gamepad's axis moved: in the Manual tab a pulled trigger turns the page. */
static void couch_trigger(int axis, int value)
{
    static int held[2];
    const int sc = couch_manual_trigger(axis, value, held);
    if (sc && manualview_is_open()) push_host_key((SDL_Scancode)sc, SDL_KMOD_NONE);
}

/* A game window started from another program (a launcher, a script) opens behind the window in use, and Windows then composes it
 * instead of flipping it straight to the screen: a full-screen 4K picture ran 51 against 58 pictures a second behind VS Code.
 * Ask for the foreground at start, and again for the first second of the loop if another window still holds it. */
static int window_is_foreground(SDL_Window *w)
{
#ifdef _WIN32
    HWND h = (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    return h && GetForegroundWindow() == h;
#else
    return (SDL_GetWindowFlags(w) & SDL_WINDOW_INPUT_FOCUS) != 0;
#endif
}
static void window_take_foreground(SDL_Window *w)
{
    if (!w || getenv("F117_NO_FOREGROUND") || (SDL_GetWindowFlags(w) & SDL_WINDOW_HIDDEN) || window_is_foreground(w)) return;
#ifdef _WIN32
    HWND h = (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    if (h) {
        HWND fg = GetForegroundWindow();
        const DWORD ft = fg ? GetWindowThreadProcessId(fg, NULL) : 0, me = GetCurrentThreadId();
        if (ft && ft != me) AttachThreadInput(me, ft, TRUE);      /* the foreground lock lets a thread that shares input with the foreground window change it */
        SetForegroundWindow(h);
        BringWindowToTop(h);
        if (ft && ft != me) AttachThreadInput(me, ft, FALSE);
    }
#endif
    SDL_RaiseWindow(w);
}

/* The taskbar over a full-screen game (R101, 10 Dec): Windows keeps the taskbar above every window except one its shell has taken for a full-screen
 * program, and after another window had the focus for a moment (a dialog, a launcher, a script) the shell went on keeping it above the game once the
 * game was in front again; Windows then composed the game instead of flipping it to the screen. The game marks its window as full screen
 * (ITaskbarList2::MarkFullscreenWindow) and, while it is full screen and in front, looks once a second at what is on top at the bottom edge of its
 * window; the taskbar there is marked again and put back under the game. F117_NO_FULLSCREEN_MARK=1 leaves it. The checks and the times the taskbar
 * was found on top go to the log at the end ("[taskbar]"). */
static unsigned g_tb_checks, g_tb_over;
#ifdef _WIN32
typedef struct tbl2 tbl2;
typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(tbl2 *, const IID *, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(tbl2 *);
    ULONG (STDMETHODCALLTYPE *Release)(tbl2 *);
    HRESULT (STDMETHODCALLTYPE *HrInit)(tbl2 *);
    HRESULT (STDMETHODCALLTYPE *AddTab)(tbl2 *, HWND);
    HRESULT (STDMETHODCALLTYPE *DeleteTab)(tbl2 *, HWND);
    HRESULT (STDMETHODCALLTYPE *ActivateTab)(tbl2 *, HWND);
    HRESULT (STDMETHODCALLTYPE *SetActiveAlt)(tbl2 *, HWND);
    HRESULT (STDMETHODCALLTYPE *MarkFullscreenWindow)(tbl2 *, HWND, BOOL);
} tbl2_vtbl;
struct tbl2 { const tbl2_vtbl *v; };
static const GUID clsid_taskbar = { 0x56FDF344, 0xFD6D, 0x11d0, { 0x95, 0x8A, 0x00, 0x60, 0x97, 0xC9, 0xA0, 0x90 } };
static const GUID iid_taskbar2 = { 0x602D4995, 0xB13A, 0x429b, { 0xA6, 0x6E, 0x19, 0x35, 0xE4, 0x4F, 0x43, 0x17 } };
static void window_mark_fullscreen(HWND h)
{
    tbl2 *t = NULL;
    const HRESULT ci = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (SUCCEEDED(CoCreateInstance(&clsid_taskbar, NULL, CLSCTX_INPROC_SERVER, &iid_taskbar2, (void **)&t)) && t) {
        t->v->HrInit(t); t->v->MarkFullscreenWindow(t, h, TRUE); t->v->Release(t);
    }
    if (SUCCEEDED(ci)) CoUninitialize();
}
#endif
static void window_keep_over_taskbar(SDL_Window *w, int fullscreen)
{
#ifdef _WIN32
    static int off = -1; static Uint64 next;
    if (off < 0) off = getenv("F117_NO_FULLSCREEN_MARK") != NULL;
    /* Topmost while full screen and in front, so the taskbar cannot sit above (R101, on by default 10 Dec: the taskbar was over the game in 7 of 8 flights, 0 of 3 with it;
     * F117_FULLSCREEN_TOPMOST=0 turns it off). Dropped at once, every call, when the game leaves the front, full screen or view, so it never covers another window. */
    static int topmost_on = -1, topmost;
    static HWND topmost_h;
    if (topmost_on < 0) topmost_on = !(getenv("F117_FULLSCREEN_TOPMOST") && atoi(getenv("F117_FULLSCREEN_TOPMOST")) == 0);
    if (topmost && (off || !w || !fullscreen || (SDL_GetWindowFlags(w) & SDL_WINDOW_HIDDEN) || !window_is_foreground(w))) {
        topmost = 0; SetWindowPos(topmost_h, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    if (off || !w || !fullscreen || (SDL_GetWindowFlags(w) & SDL_WINDOW_HIDDEN)) return;
    const Uint64 now = SDL_GetTicks();
    if (now < next) return;
    next = now + 1000;
    HWND h = (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    if (!window_is_foreground(w)) return;
    RECT rc;
    if (!h || !GetWindowRect(h, &rc)) return;
    static HWND marked;
    if (marked != h) { marked = h; window_mark_fullscreen(h); }
    if (topmost_on && !topmost) { topmost = 1; topmost_h = h; SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); }
    POINT pt = { (rc.left + rc.right) / 2, rc.bottom - 2 };
    HWND top = GetAncestor(WindowFromPoint(pt), GA_ROOT);
    if (!g_tb_checks && getenv("F117_TASKBAR_DIAG")) {   /* once: the game's and the monitor's rectangles, the window at the bottom edge and its styles */
        MONITORINFO mi = { sizeof mi };
        GetMonitorInfoA(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi);
        char cls[64] = ""; RECT tr = { 0 };
        if (top) { GetClassNameA(top, cls, sizeof cls); GetWindowRect(top, &tr); }
        fprintf(stderr, "[taskbar-diag] game %ld,%ld-%ld,%ld style %08lx ex %08lx; monitor %ld,%ld-%ld,%ld; at the bottom edge %s %ld,%ld-%ld,%ld ex %08lx visible %d; dpi awareness %d\n",
                rc.left, rc.top, rc.right, rc.bottom, (unsigned long)GetWindowLongA(h, GWL_STYLE), (unsigned long)GetWindowLongA(h, GWL_EXSTYLE),
                mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right, mi.rcMonitor.bottom, cls, tr.left, tr.top, tr.right, tr.bottom,
                top ? (unsigned long)GetWindowLongA(top, GWL_EXSTYLE) : 0ul, top ? IsWindowVisible(top) : -1,
                (int)GetAwarenessFromDpiAwarenessContext(GetThreadDpiAwarenessContext()));
    }
    g_tb_checks++;
    if (top && top != h) {
        char cls[64] = "";
        GetClassNameA(top, cls, sizeof cls);
        if (!strcmp(cls, "Shell_TrayWnd") || !strcmp(cls, "Shell_SecondaryTrayWnd")) {
            g_tb_over++;
            window_mark_fullscreen(h);
            SetWindowPos(h, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
    }
#else
    (void)w; (void)fullscreen;
#endif
}

int main(int argc, char **argv)
{
    sdlsync_install();            /* before anything can use the presentation library's threads or clock */
    {   /* the exe's folder; portable.txt there keeps the data in it (hostfiles.h) */
        const char *b = SDL_GetBasePath();
        snprintf(g_base_dir, sizeof g_base_dir, "%s", b ? b : "");
        char marker[900];
        SDL_PathInfo info;
        snprintf(marker, sizeof marker, "%sportable.txt", g_base_dir);
        g_portable = g_base_dir[0] && SDL_GetPathInfo(marker, &info) && info.type == SDL_PATHTYPE_FILE;
    }
#ifdef _WIN32
    runtime_log_open(argc, argv);
    SetUnhandledExceptionFilter(crash_trace_filter);    /* a crash leaves its fault and stack in the output (the runtime log) */
#else
    runlog_open(g_base_dir, argc, argv);
    runlog_crash_handler();
#endif
    g_settings_child=getenv("F117_SETTINGS_CHILD")!=NULL;
    const char *data = NULL, *save = NULL, *log_path = NULL;
    int data_option=0;
    const char *mac_sounds_path=NULL, *mac_files_path=NULL;
    const char *audio_queue_log_path = NULL;
    const char *audio_dump_path = NULL;
    uint64_t ips = MACHINE_APP_IPS;
    unsigned sim_hz = 15;
    int scale = 3, fullscreen = 0, aspect = 1, midi_dev = -2;
    int engine = ENGINE_RECOMP;
    const char *coverage = NULL, *record = NULL, *replay = NULL, *watch = NULL;
    double seek_secs = 0;
    uint64_t time_us = 0, exit_after = 0;
    audio_opl_backend opl_backend = AUDIO_OPL_DBOPL;
    int speaker_model = 0;                  /* speaker.h: realsound */
    int speech_dac = 1;                     /* R103: AdLib speech as DAC samples */
    int no_record = 0;
    const char *mt32_control = NULL, *mt32_pcm = NULL;
    unsigned int mt32_seed = 0;
    int mt32_seed_set = 0;

    /* The settings menu (Ctrl+Alt+S) writes the INI file the run reads, and restarts with the arguments
     * as typed; --no-config leaves it without a file, so the menu is not offered. */
    char **orig_argv = argv;
    char settings_path[1024] = "";

    /* f117a.ini (beside the executable, or --config FILE): its options go
     * ahead of the command line's, so the command line wins. */
    {
        int explicit_ = 0;
        const char *ini = config_path(argc, argv, SDL_GetBasePath(), &explicit_);
        {
            int no_config = 0;
            for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "--no-config")) no_config = 1;
            if (!no_config) {
                const char *base = SDL_GetBasePath();
                snprintf(settings_path, sizeof settings_path, "%s%s", ini ? "" : base ? base : "", ini ? ini : "f117a.ini");
            }
        }
        if (ini) {
            char *text = config_read_file(ini);
            char err[300], dir[1024], **merged = NULL;
            if (!text) {
                snprintf(err, sizeof err, "Cannot read the configuration file %s", ini);
                fprintf(stderr, "%s\n", err);
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "F-117A", err, NULL);
                return 2;
            }
            snprintf(dir, sizeof dir, "%s", ini);
            char *slash = strrchr(dir, '\\'), *fwd = strrchr(dir, '/');
            if (fwd > slash) slash = fwd;
            if (slash) slash[1] = 0; else dir[0] = 0;
            const int n = config_merge(text, dir, argc, argv, &merged, err, sizeof err);
            free(text);
            if (n < 0) {
                fprintf(stderr, "%s (%s)\n", err, ini);
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "F-117A", err, NULL);
                return 2;
            }
            argc = n;
            argv = merged;
        }
        runlog_system(stderr, g_base_dir);
        runlog_options(stderr, argc, argv);
    }
    /* Normal play enables all fixes, including the timing/balance options.
     * Recorded sessions keep their
     * recorded fix set (old logs without a fix header mean the original),
     * whatever the settings file says; --fix and --fixes on the command line
     * can still add fixes to a diagnostic replay. */
    int replay_requested = 0, fixes_custom = 0, replay_fixes_cli = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--replay")) replay_requested = 1;
        /* --replay-fixes cli: run the replay with the fixes the command line names, not the ones its log header records */
        if (!strcmp(argv[i], "--replay-fixes") && i + 1 < argc && !strcmp(argv[i + 1], "cli")) replay_fixes_cli = 1;
        /* --fixes custom (a Custom fix set): start from none, so the --fix IDs given add to nothing, wherever they
         * come relative to it in the file */
        if (!strcmp(argv[i], "--fixes") && i + 1 < argc && !strcmp(argv[i + 1], "custom")) fixes_custom = 1;
    }
    if (!replay_requested)
        fixes_enable("all", fixes_custom ? 0 : 1);
    const char *fix_choice=fixes_custom ? "custom" : "recommended";

    controls_defaults(&g_pad);
    joymap_defaults(&g_jm);
    int from_cli = 0, cli_roland = 0;
    enum { ROLAND_UNSET, ROLAND_MUNT, ROLAND_WINDOWS, ROLAND_OFF } roland = ROLAND_UNSET;
    const char *mt32_roms = NULL;

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(a, CONFIG_CLI_MARK)) { from_cli = 1; continue; }
        /* a Roland output named on the command line replaces the file's */
        if (from_cli && !cli_roland && (!strcmp(a, "--midi") || !strcmp(a, "--mt32-control") || !strcmp(a, "--mt32-pcm") ||
                                        !strcmp(a, "--roland") || !strcmp(a, "--mt32-roms"))) {
            cli_roland = 1;
            roland = ROLAND_UNSET; midi_dev = -2;
            mt32_control = mt32_pcm = mt32_roms = NULL;
        }
        if (!strcmp(a, "--roland") && v) {
            if (!strcmp(v, "munt")) roland = ROLAND_MUNT;
            else if (!strcmp(v, "windows") || !strcmp(v, "port")) roland = ROLAND_WINDOWS;       /* one meaning, two names: a MIDI port of the system */
            else if (!strcmp(v, "off")) roland = ROLAND_OFF;
            else { fprintf(stderr, "--roland takes munt, windows (or port) or off\n"); return 2; }
            i++; continue;
        }
        if (!strcmp(a, "--mt32-roms") && v) { mt32_roms = v; i++; continue; }
        if (!strcmp(a, "--config") && v) { i++; continue; }
        if (!strcmp(a, "--no-config")) continue;
        if (!strcmp(a, "--data") && v) { data = v; data_option=1; i++; }
        else if (!strcmp(a, "--record") && v) { record = v; i++; }
        else if (!strcmp(a, "--no-record")) no_record = 1;
        else if (!strcmp(a, "--crt")) g_crt = 1;
        else if (!strcmp(a, "--crt-mask")) g_crt_mask = 1;
        else if (!strcmp(a, "--crt-glow")) g_crt_glow = 1;
        else if (!strcmp(a, "--crt-scanlines") && v) {
            if (!strcmp(v, "0") || !strcmp(v, "25") || !strcmp(v, "50") || !strcmp(v, "75") || !strcmp(v, "100")) g_crt_scanlines = atoi(v);
            else { fprintf(stderr, "--crt-scanlines takes 0, 25, 50, 75 or 100\n"); return 2; }
            i++;
        }
        else if (!strcmp(a, "--shader") && v) { snprintf(g_shader_path, sizeof g_shader_path, "%s", v); i++; }
        else if (!strcmp(a, "--shader-lines") && v) { g_shader_lines = atoi(v); if (g_shader_lines < 0) g_shader_lines = 0; i++; }
        else if (!strcmp(a, "--shader-pictures") && v) { g_shader_all = strcmp(v, "original") != 0; i++; }
        else if (!strcmp(a, "--shader-params") && v) { snprintf(g_shader_params, sizeof g_shader_params, "%s", v); i++; }
        else if (!strcmp(a, "--crt-lines") && v) {
            if (!strcmp(v, "200") || !strcmp(v, "240") || !strcmp(v, "400") || !strcmp(v, "480")) g_crt_lines = atoi(v);
            else { fprintf(stderr, "--crt-lines takes 200, 240, 400 or 480\n"); return 2; }
            i++;
        }
        else if (!strcmp(a, "--crt-beam") && v) {
            if (!strcmp(v, "sharp")) g_crt_beam = 0;
            else if (!strcmp(v, "soft")) g_crt_beam = 1;
            else if (!strcmp(v, "bloom")) g_crt_beam = 2;
            else { fprintf(stderr, "--crt-beam takes sharp, soft or bloom\n"); return 2; }
            i++;
        }
        else if (!strcmp(a, "--crt-mask-type") && v) {
            if (!strcmp(v, "aperture")) g_crt_mask_type = 1;
            else if (!strcmp(v, "slot")) g_crt_mask_type = 2;
            else if (!strcmp(v, "shadow")) g_crt_mask_type = 3;
            else { fprintf(stderr, "--crt-mask-type takes aperture, slot or shadow\n"); return 2; }
            i++;
        }
        else if (!strcmp(a, "--crt-brightness") && v) {
            if (!strcmp(v, "100") || !strcmp(v, "115") || !strcmp(v, "130") || !strcmp(v, "145")) g_crt_brightness = atoi(v);
            else { fprintf(stderr, "--crt-brightness takes 100, 115, 130 or 145\n"); return 2; }
            i++;
        }
        else if (!strcmp(a, "--crt-curve") && v) {
            if (!strcmp(v, "off")) g_crt_curve = 0;
            else if (!strcmp(v, "subtle")) g_crt_curve = 1;
            else if (!strcmp(v, "medium")) g_crt_curve = 2;
            else { fprintf(stderr, "--crt-curve takes off, subtle or medium\n"); return 2; }
            i++;
        }
        else if (!strcmp(a, "--colourblind") && v) {
            g_colourblind = colourblind_parse(v);
            if (g_colourblind < 0) { fprintf(stderr, "--colourblind takes off, protanopia, deuteranopia or tritanopia\n"); return 2; }
            i++;
        }
        else if (!strcmp(a, "--sound") && v) {
            if (!strcmp(v, "speaker")) g_setup_sound = '1';
            else if (!strcmp(v, "adlib")) g_setup_sound = '2';
            else if (!strcmp(v, "roland")) g_setup_sound = '3';
            else if (!strcmp(v, "ask")) g_setup_sound = 0;
            else { fprintf(stderr, "--sound takes ask, adlib, roland or speaker\n"); return 2; }
            i++;
        }
        else if (!strcmp(a, "--subtitles")) g_subtitles = 1;
        else if (!strcmp(a, "--subtitle-size") && v) {
            if (!strcmp(v, "auto")) g_sub_normal = 0;
            else if (!strcmp(v, "normal")) g_sub_normal = 1;
            else { fprintf(stderr, "--subtitle-size takes auto or normal\n"); return 2; }
            i++;
        }
        else if (!strcmp(a, "--subtitle-position") && v) {
            if (!strcmp(v, "bottom")) g_sub_top = 0;
            else if (!strcmp(v, "top")) g_sub_top = 1;
            else { fprintf(stderr, "--subtitle-position takes bottom or top\n"); return 2; }
            i++;
        }
        else if ((!strcmp(a, "--mac-only-sounds") || !strcmp(a, "--mac-engine")) && v) {
            const int on = !strcmp(v, "yes") ? 1 : !strcmp(v, "no") ? 0 : -1;
            if (on < 0) { fprintf(stderr, "%s takes yes or no\n", a); return 2; }
            if (a[6] == 'o') g_mac_only = on; else g_mac_engine = on;
            i++;
        }
        else if (!strcmp(a, "--screenshot-note") && v) {
            if (!strcmp(v, "yes")) g_shot_note_on = 1;
            else if (!strcmp(v, "no")) g_shot_note_on = 0;
            else { fprintf(stderr, "--screenshot-note takes yes or no\n"); return 2; }
            i++;
        }
        else if (!strcmp(a, "--high-refresh") && v) {
            if (!strcmp(v, "off")) g_refresh_opt = REFRESH_OFF;
            else if (!strcmp(v, "auto")) g_refresh_opt = REFRESH_AUTO;
            else if (!strcmp(v, "on")) g_refresh_opt = REFRESH_ON;
            else { fprintf(stderr, "--high-refresh takes off, auto or on\n"); return 2; }
            i++;
        }
        else if (!strcmp(a, "--vsync") && v) {
            if (!strcmp(v, "yes")) g_vsync_opt = 1;
            else if (!strcmp(v, "no")) g_vsync_opt = 0;
            else { fprintf(stderr, "--vsync takes yes or no\n"); return 2; }
            i++;
        }
        else if (!strcmp(a, "--low-latency") && v) {
            if (!strcmp(v, "yes")) g_low_latency_opt = 1;
            else if (!strcmp(v, "no")) g_low_latency_opt = 0;
            else { fprintf(stderr, "--low-latency takes yes or no\n"); return 2; }
            i++;
        }
        else if (!strcmp(a, "--screen-shake") && v) {
            if (!strcmp(v, "yes")) g_screen_shake = 1;
            else if (!strcmp(v, "no")) g_screen_shake = 0;
            else { fprintf(stderr, "--screen-shake takes yes or no\n"); return 2; }
            i++;
        }
        else if (!strcmp(a, "--adlib-effects")) g_adlib_effects = 1;
        else if (!strcmp(a, "--no-adlib-effects")) g_adlib_effects = 0;
        else if (!strcmp(a, "--mac-sounds") && v) { mac_sounds_path=v;g_mac = macsound_load(v, AUDIO_RATE); if (!g_mac) fprintf(stderr, "--mac-sounds: no NNN.wav recordings in %s\n", runlog_path(v)); i++; }
        else if (!strcmp(a, "--music-source") && v) { g_source[SP_MUSIC] = parse_source_option(a, v); i++; }
        else if (!strcmp(a, "--sound-source") && v) { g_source[SP_SOUND] = parse_source_option(a, v); i++; }
        else if (!strcmp(a, "--remap") && v) {
            if (remap_add(v) < 0) { fprintf(stderr, "--remap takes pairs of key names, e.g. Q:W (SDL names: A, Left Shift, F5, Keypad 4)\n"); return 2; }
            i++;
        }
        else if (!strncmp(a, "--pad-", 6) && v) {          /* controller mapping (controls.h) */
            const long n = strtol(v, NULL, 10);
            const int on = v[0] == 'y' || v[0] == 'Y' || v[0] == 't' || v[0] == 'T' || n == 1;
            if (!strcmp(a, "--pad-deadzone")) { if (n < 0 || n > 50) { fprintf(stderr, "--pad-deadzone takes 0 to 50\n"); return 2; } g_pad.deadzone = (int)n; }
            else if (!strcmp(a, "--pad-fire1") || !strcmp(a, "--pad-fire2")) {
                if (n < 0 || n > 31) { fprintf(stderr, "%s takes a button number 0 to 31\n", a); return 2; }
                if (!strcmp(a, "--pad-fire1")) g_pad.fire1 = (int)n; else g_pad.fire2 = (int)n;
            }
            else if (!strcmp(a, "--pad-keys")) {
                int btn[PAD_KEYS_MAX]; char names[PAD_KEYS_MAX][CONTROLS_KEYNAME];
                const int k = controls_pad_keys(v, btn, names, PAD_KEYS_MAX);
                if (k < 0) { fprintf(stderr, "--pad-keys takes button:key pairs, e.g. 2:G,3:Left Shift (SDL key names)\n"); return 2; }
                g_npadkeys = 0;
                for (int j = 0; j < k; j++) {
                    const SDL_Scancode sc = padkey_from_name(names[j]);
                    if (sc == SDL_SCANCODE_UNKNOWN) { fprintf(stderr, "--pad-keys: no key named %s\n", names[j]); return 2; }
                    g_padkeys[g_npadkeys].button = btn[j]; g_padkeys[g_npadkeys].key = sc; g_padkeys[g_npadkeys].held = 0; g_npadkeys++;
                }
            }
            else if (!strcmp(a, "--pad-invert-x")) g_pad.invert_x = on;
            else if (!strcmp(a, "--pad-invert-y")) g_pad.invert_y = on;
            else { fprintf(stderr, "unknown option %s\n", a); return 2; }
            i++;
        }
        else if ((!strcmp(a, "--joystick") || !strcmp(a, "--key-stick") || !strcmp(a, "--look") || !strncmp(a, "--joy-", 6)) && v) {   /* joymap.h */
            if (!joymap_set_option(&g_jm, a + 2, v)) { fprintf(stderr, "%s: not a valid value: %s (see docs/controllers.md)\n", a, v); return 2; }
            i++;
        }
        else if (!strcmp(a, "--manual") && v) { g_manual_file = v; i++; }
        else if (!strcmp(a, "--screenshots") && v) { snprintf(g_pictures_dir, sizeof g_pictures_dir, "%s", v); i++; }
        else if (!strcmp(a, "--replay") && v) { replay = v; i++; }
        else if (!strcmp(a, "--watch") && v) { watch = v; i++; }
        else if (!strcmp(a, "--seek") && v) { seek_secs = atof(v); i++; }       /* a replay starts this many seconds in */
        else if (!strcmp(a, "--time-us") && v) { time_us = strtoull(v, NULL, 0); i++; }
        else if (!strcmp(a, "--exit-after") && v) { exit_after = strtoull(v, NULL, 0); i++; }
        else if (!strcmp(a, "--opl") && v) {
            if (!strcmp(v, "dbopl")) opl_backend = AUDIO_OPL_DBOPL;
            else if (!strcmp(v, "nuked")) opl_backend = AUDIO_OPL_NUKED;
            else { fprintf(stderr, "--opl requires dbopl or nuked\n"); return 2; }
            i++;
        }
        else if (!strcmp(a, "--master-volume") && v) {
            if (!*v || strspn(v, "0123456789") != strlen(v) || strtol(v, NULL, 10) > 100) {
                fprintf(stderr, "%s takes an integer from 0 to 100\n", a);
                return 2;
            }
            g_master_volume = atoi(v);
            i++;
        }
        else if ((!strcmp(a, "--music-volume") || !strcmp(a, "--speech-volume") || !strcmp(a, "--effects-volume")) && v) {
            if (!*v || strspn(v, "0123456789") != strlen(v) || strtol(v, NULL, 10) > 100) {
                fprintf(stderr, "%s takes an integer from 0 to 100\n", a);
                return 2;
            }
            for (int k = 0; k < SP_KINDS; ++k) if (!strcmp(a + 2, volume_keys[k])) g_levels[k] = atoi(v);
            i++;
        }
        else if ((!strcmp(a, "--mac-volume") || !strcmp(a, "--roland-volume") || !strcmp(a, "--adlib-volume") || !strcmp(a, "--speaker-volume")) && v) {
            if (!*v || strspn(v, "0123456789") != strlen(v) || strtol(v, NULL, 10) > 200) {
                fprintf(stderr, "%s takes an integer from 0 to 200\n", a);
                return 2;
            }
            for (int k = SP_MAC; k <= SP_SPEAKER; ++k) if (!strcmp(a + 2, source_keys[k])) g_source_volume[k] = atoi(v);
            i++;
        }
        else if (!strcmp(a, "--adlib-speech") && v) {
            if (!strcmp(v, "dac")) speech_dac = 1;
            else if (!strcmp(v, "dac-levels")) speech_dac = 2;
            else if (!strcmp(v, "opl")) speech_dac = 0;
            else { fprintf(stderr, "--adlib-speech takes dac, dac-levels or opl\n"); return 2; }
            i++;
        }
        else if (!strcmp(a, "--speaker") && v) {
            if (!strcmp(v, "realsound")) speaker_model = 0;
            else if (!strcmp(v, "pwm")) speaker_model = 1;
            else { fprintf(stderr, "--speaker takes realsound or pwm\n"); return 2; }
            i++;
        }
        else if (!strcmp(a, "--save") && v) { save = v; i++; }
        else if (!strcmp(a, "--log") && v) { log_path = v; i++; }
        else if (!strcmp(a, "--audio-queue-log") && v) { audio_queue_log_path = v; i++; }
        else if (!strcmp(a, "--audio-dump") && v) { audio_dump_path = v; i++; }
        else if (!strcmp(a, "--ips") && v) { ips = strtoull(v, NULL, 0); i++; }
        else if (!strcmp(a, "--sim-hz") && v) {
            if (strcmp(v, "8") && strcmp(v, "15")) {
                fprintf(stderr, "--sim-hz requires 8 or 15\n"); return 2;
            }
            sim_hz = (unsigned)atoi(v); i++;
        }
        else if (!strcmp(a, "--era-pc") && v) {
            if (!era_clock(v) && strcmp(v, "Modern")) { fprintf(stderr, "--era-pc takes 386DX-25, 386DX-33, 386DX-40, 486SX-25, 486DX-33 or Modern\n"); return 2; }
            g_era_pc = v; i++;
        }
        else if (!strcmp(a, "--timing") && v) {
            /* dosbox (the default): this machine's instruction model, run by the app at 60 million
             * instructions a second (--ips); GOG DOSBox ran 9 million (--ips 9000000), at which a
             * parked jet draws 11.6 frames a second (docs/bugs.md D1). 386: the 386DX/33 profile,
             * the pace of a 1991 PC (src/cpu/timing386.h) */
            if (!strcmp(v, "386")) { set_env("F117R_TIMING", "386"); ips = MACHINE_386_IPS; }
            else if (!strcmp(v,"dosbox")) set_env("F117R_TIMING","");
            else { fprintf(stderr, "--timing takes dosbox or 386\n"); return 2; }
            i++;
        }
        else if (!strcmp(a, "--scale") && v) { scale = atoi(v); i++; }
        else if (!strcmp(a, "--midi") && v) { midi_dev = atoi(v); i++; }
        else if (!strcmp(a, "--mt32-control") && v) { mt32_control = v; i++; }
        else if (!strcmp(a, "--mt32-pcm") && v) { mt32_pcm = v; i++; }
        else if (!strcmp(a, "--mt32-seed") && v) {
            mt32_seed = (unsigned int)strtoul(v, NULL, 0); mt32_seed_set = 1; i++;
        }
        else if (!strcmp(a, "--engine") && v) { engine = !strcmp(v, "interp") ? ENGINE_INTERP : ENGINE_RECOMP; i++; }
        else if (!strcmp(a, "--coverage") && v) { coverage = v; i++; }
        else if (!strcmp(a, "--fix") && v) {
            if (!strcmp(v, "none")) fixes_enable("all", 0);
            else if (!fixes_enable(v, 1)) { fprintf(stderr, "no fix %s (--list-fixes)\n", v); return 2; }
            if (strcmp(v, "TERRAIN")) fix_choice=!strcmp(v,"none") ? "original" : !strcmp(v,"all") && strcmp(fix_choice,"custom") ? "recommended" : "custom";
            i++;
        }
        else if (!strcmp(a, "--replay-fixes") && v) {
            if (strcmp(v, "log") && strcmp(v, "cli")) { fprintf(stderr, "--replay-fixes takes log or cli\n"); return 2; }
            i++;
        }
        else if (!strcmp(a, "--list-fixes")) { fixes_list(stdout); return 0; }
        else if (!strcmp(a, "--present") && v) {
            if (strcmp(v, "replay") && strcmp(v, "scan") && strcmp(v, "interp") && strcmp(v, "rerun")) {
                fprintf(stderr, "--present takes scan, replay, interp or rerun\n");
                return 2;
            }
            g_rerun = !strcmp(v, "rerun");
            g_replay = !strcmp(v, "replay") ? 1 : !strcmp(v, "interp") || g_rerun ? 2 : 0;
            i++;
        }
        else if (!strcmp(a, "--present-log") && v) {
            g_present_log = fopen(v, "w");
            if (!g_present_log) { fprintf(stderr, "cannot write %s\n", v); return 2; }
            setvbuf(g_present_log, NULL, _IOFBF, TIMING_BUF);
            fprintf(g_present_log, "host_ns icount older newer t replayed cost_ns\n");
            i++;
        }
        else if (!strcmp(a, "--presentation") && v) {
            /* the re-release's presentation setting (docs/roadmap.md, Phase 3): shorthand for the --present
             * options, which a later one still refines; Remastered needs its own renderer */
            if (!strcmp(v, "original")) { g_replay = g_rerun = g_scale = g_fit_scale = g_remaster = 0; }
            else if (!strcmp(v, "remastered") || !strcmp(v, "enhanced")) {
                if (v[0] == 'e') fprintf(stderr, "[options] Enhanced was retired: this is Remastered\n");      /* 31 Dec 2026 (R175); older settings files still say it */
                g_replay = 2; g_rerun = 1; g_fit_scale = 1;
                g_remaster = 1;                                   /* the game's own fine picture with the 3D view redrawn (remaster_live.h) */
                set_env("F117_PRESENT_DIAG", "1");              /* the origin planes say which pixels are the 3D view */
            }
            else { fprintf(stderr, "--presentation takes original or remastered\n"); return 2; }
            i++;
        }
        else if (!strcmp(a, "--fixes") && v) {
            fix_choice=v;
            /* the re-release's fix setting: original (none) or recommended (the normal-play set); a later
             * --fix ID adds one, or after --fix none picks single fixes (Custom) */
            if (!strcmp(v, "original")) fixes_enable("all", 0);
            else if (!strcmp(v, "recommended")) { fixes_enable("all", 0); fixes_enable("all", 1); }
            else if (!strcmp(v, "custom")) { /* the set the --fix options name, started from none above */ }
            else { fprintf(stderr, "--fixes takes original, recommended or custom\n"); return 2; }
            i++;
        }
        else if (!strcmp(a, "--terrain-masking") && v) {
            if (strcmp(v, "original") && strcmp(v, "realistic")) { fprintf(stderr, "--terrain-masking takes original or realistic\n"); return 2; }
            g_terrain = !strcmp(v, "realistic"); i++;
        }
        else if (!strcmp(a, "--no-card-shorten") && v) {               /* without a usable graphics card, draw no farther than Near: the player's answer */
            if (nocard_parse(v) < 0) { fprintf(stderr, "--no-card-shorten takes yes or no\n"); return 2; }
            g_nocard = nocard_parse(v); i++;
        }
        else if (!strcmp(a, "--pick-order") && v) {                     /* Remastered: exact (the game's order) or fast (radix sort of the far-scenery picks) */
            if (strcmp(v, "exact") && strcmp(v, "fast")) { fprintf(stderr, "--pick-order takes exact or fast\n"); return 2; }
            rerun_set_pick_order(!strcmp(v, "fast")); g_pick_choice = v; i++;
        }
        else if (!strcmp(a, "--remaster-resolution") && v) i++;       /* retired 16 Dec 2026 (the scene is always at the display's own size): settings files that still have it keep working */
        else if (!strcmp(a, "--remaster-view") && v) {                 /* Remastered: wide (fills a wide window) or 4:3 (the original's framing) */
            if (strcmp(v, "wide") && strcmp(v, "4:3")) { fprintf(stderr, "--remaster-view takes wide or 4:3\n"); return 2; }
            g_view_choice = v; i++;
        }
        else if (!strcmp(a, "--extended-cockpit") && v) {              /* Remastered: the side views' artwork continued to a wide window's edges */
            if (strcmp(v, "yes") && strcmp(v, "no")) { fprintf(stderr, "--extended-cockpit takes yes or no\n"); return 2; }
            g_ext_cockpit = !strcmp(v, "yes"); i++;
        }
        else if (!strcmp(a, "--mac-palette") && v) {                   /* the Macintosh version's darker nights (R144) */
            if (strcmp(v, "yes") && strcmp(v, "no")) { fprintf(stderr, "--mac-palette takes yes or no\n"); return 2; }
            mac_palette_enable(!strcmp(v, "yes")); i++;
        }
        else if (!strcmp(a, "--mac-graphics") && v) {                  /* the Macintosh version's flight graphics, from the player's own copy (R144) */
            if (strcmp(v, "yes") && strcmp(v, "no")) { fprintf(stderr, "--mac-graphics takes yes or no\n"); return 2; }
            maclook_enable(!strcmp(v, "yes")); i++;
        }
        else if (!strcmp(a, "--mac-graphics-files") && v) { mac_files_path = v; i++; }
        else if (!strcmp(a, "--model-detail") && v) {                  /* Remastered: full (every model at its finest version) or original (by distance) */
            if (strcmp(v, "full") && strcmp(v, "original")) { fprintf(stderr, "--model-detail takes full or original\n"); return 2; }
            g_detail_choice = v; remaster_scene_set_full_detail(!strcmp(v, "full")); i++;
        }
        else if (!strcmp(a, "--far-light-size") && v) {                /* Remastered: original, or perspective (lights and lines beyond the game's reach shrink with distance) */
            if (strcmp(v, "original") && strcmp(v, "perspective")) { fprintf(stderr, "--far-light-size takes original or perspective\n"); return 2; }
            g_far_light_choice = v; remaster_live_set_far_light_size(!strcmp(v, "perspective")); i++;
        }
        else if ((!strcmp(a, "--map-marker-size") || !strcmp(a, "--map-marker-angle")) && v) {      /* Remastered: the aircraft's triangle on the moving map */
            const int size = !strcmp(a, "--map-marker-size"), n = atoi(v);
            if (n < (size ? 25 : 10) || n > (size ? 400 : 120)) { fprintf(stderr, "%s takes %s\n", a, size ? "25 to 400 (per cent)" : "10 to 120 (degrees)"); return 2; }
            if (size) { hud_overlay_map_marker_size(n); g_marker_size_choice = v; } else { hud_overlay_map_marker_angle(n); g_marker_angle_choice = v; }
            i++;
        }
        else if (!strcmp(a, "--map-marker") && v) {                   /* Remastered: the map's aircraft as the triangle (the default) or the original's arrow sprite */
            if (strcmp(v, "triangle") && strcmp(v, "original")) { fprintf(stderr, "--map-marker takes triangle or original\n"); return 2; }
            g_marker_choice = v; i++;
        }
        else if (!strcmp(a, "--map-marker-outline") && v) {          /* Remastered (R104): the dark outline round the map triangle, in game pixels */
            char *end; const double t = strtod(v, &end);
            if (end == v || *end || t < 0 || t > 4) { fprintf(stderr, "--map-marker-outline takes 0 to 4 (game pixels; 0 none)\n"); return 2; }
            hud_overlay_map_marker_outline(t); g_marker_outline_choice = v;
            i++;
        }
        else if (!strcmp(a, "--map-marker-outline-colour") && v) {   /* Remastered (R104): the outline's colour, RRGGBB hex (the nearest of the game's colours is drawn) */
            uint32_t rgb;
            if (!parse_rgb_hex(v, &rgb)) { fprintf(stderr, "--map-marker-outline-colour takes RRGGBB (hex, e.g. 000000 black)\n"); return 2; }
            hud_overlay_map_marker_outline_colour(rgb); g_marker_outline_colour_choice = v;
            i++;
        }
        else if (!strcmp(a, "--dot-distance") && v) {                  /* Remastered: how far the small dark ground dots are drawn (original, near, far, maximum) */
            if (dot_levels(v) < 0) { fprintf(stderr, "--dot-distance takes original, near, far or maximum\n"); return 2; }
            remaster_live_set_dot_levels(dot_levels(v)); g_dot_choice = v; i++;
        }
        else if (!strcmp(a, "--draw-distance") && v) {                 /* Remastered: how far scenery is drawn (maximum, far, near, original, or world units) */
            if (draw_distance_units(v) < 0) { fprintf(stderr, "--draw-distance takes maximum, far, near, original or a number of units\n"); return 2; }
            rerun_set_distance(draw_distance_units(v)); g_draw_choice = v;
            i++;
        }
        else if (!strcmp(a, "--present-scale") && v && !strcmp(v, "auto")) i++;      /* the settings menu's choice: as fine as the display allows */
        else if (!strcmp(a, "--present-scale") && v) {
            g_fit_scale = 0;
            g_scale = atoi(v);
            if (g_scale < 1 || g_scale > 16) { fprintf(stderr, "--present-scale takes 1 to 16\n"); return 2; }
            i++;
        }
        else if (!strcmp(a, "--present-line-width") && v && !strcmp(v, "auto")) { g_line_width = 0; i++; }
        else if (!strcmp(a, "--present-line-width") && v) {
            char *end;
            const long width = strtol(v, &end, 10);
            if (!*v || *end || width < 0 || width > 20) { fprintf(stderr, "--present-line-width takes auto or 0 to 20 (0 is an alias for auto)\n"); return 2; }
            g_line_width = (int)width;
            i++;
        }
        else if (!strcmp(a, "--present-age") && v) {
            if (strcmp(v, "interp") && strcmp(v, "extrapolate")) { fprintf(stderr, "--present-age takes interp or extrapolate\n"); return 2; }
            g_age = !strcmp(v, "extrapolate");
            i++;
        }
        else if (!strcmp(a, "--fullscreen")) fullscreen = 1;
        else if (!strcmp(a, "--no-aspect")) aspect = 0;
        else {
            fprintf(stderr,
                "usage: f117a [--data DIR] [--save DIR] [--engine recomp|interp] [--ips N] [--timing dosbox|386]\n"
                "             [--scale N] [--fullscreen] [--no-aspect] [--midi N] [--log FILE]\n"
                "             [--record FILE | --no-record] [--replay FILE] [--time-us N]\n"
                "             [--sim-hz 8|15] (D1REAL cadence; default 15 at 60000000 ips; replay restores recorded choice)\n"
                "             [--master-volume 0..100] [--music-volume 0..100] [--effects-volume 0..100] [--speech-volume 0..100]\n"
                "             [--mac-volume 0..200] [--roland-volume 0..200] [--adlib-volume 0..200] [--speaker-volume 0..200]\n"
                "             [--mac-only-sounds yes|no] [--mac-engine yes|no]\n"
                "             [--exit-after CLOCKS] [--opl dbopl|nuked] [--speaker realsound|pwm] [--adlib-speech dac|dac-levels|opl]\n"
                "             [--audio-queue-log FILE]\n"
                "             [--presentation original|remastered] [--fixes original|recommended|custom] [--sound ask|adlib|roland|speaker] [--watch latest|SESSION] [--seek SECONDS]\n"
                "             [--draw-distance maximum|far|near|original|N] [--no-card-shorten yes|no] [--dot-distance original|near|far|maximum] [--far-light-size original|perspective] [--map-marker triangle|original] [--map-marker-size N] [--map-marker-angle N] [--map-marker-outline N] [--pick-order exact|fast] [--remaster-view wide|4:3] [--extended-cockpit yes|no] [--mac-palette yes|no] [--model-detail full|original]\n"
                "             [--crt] [--crt-scanlines 0|25|50|75|100] [--crt-lines 200|240|400|480] [--crt-beam sharp|soft|bloom]\n"
                "             [--crt-mask] [--crt-mask-type aperture|slot|shadow] [--crt-brightness 100|115|130|145] [--crt-glow] [--crt-curve off|subtle|medium] [--shader PRESET.slangp] [--shader-lines N (default 400, 0 = full picture)] [--shader-pictures all|original] [--shader-params \"name=value;...\"]\n"
                "             [--colourblind off|protanopia|deuteranopia|tritanopia] [--subtitles]\n"
"             [--subtitle-size auto|normal] [--subtitle-position bottom|top] [--screenshot-note yes|no]\n"
"             [--high-refresh off|auto|on] [--vsync yes|no] [--low-latency yes|no] [--screen-shake yes|no]\n"
                "             [--screenshots DIR] [--manual FILE.pdf] [--mac-sounds DIR] [--music-source default|mac|dos] [--sound-source default|mac|dos] [--adlib-effects | --no-adlib-effects]\n"
                "             [--remap A:B] [--pad-deadzone N] [--pad-fire1 N] [--pad-fire2 N] [--pad-invert-x Y|N] [--pad-invert-y Y|N] [--pad-keys B:KEY,...]\n"
                "             [--joystick auto|yes|no] [--key-stick yes|no] [--look hold|latch] [--joy-stick-x|--joy-stick-y|--joy-throttle|--joy-fire1|--joy-fire2 CONTROL]\n"
                "             [--joy-keys CONTROL:KEY|...] [--joy-switches CONTROL:gear|flaps|brakes|...] (docs/controllers.md)\n"
                "             [--mt32-seed N] [--coverage FILE] [--replay-fixes log|cli]\n"
                "             [--audio-dump FILE] [--present scan|replay|interp|rerun] [--present-scale N]\n"
                "             [--present-line-width auto|0..20] [--present-age interp|extrapolate] [--present-log FILE]\n"
                "             [--roland munt|windows|port|off] [--mt32-roms DIR]\n"
                "             [--mt32-control FILE --mt32-pcm FILE] [--fix ID|all|none]... [--list-fixes]\n"
                "             [--config FILE | --no-config]   (default: f117a.ini beside f117a.exe)\n");
            return 2;
        }
    }
    joymap_finish(&g_jm);                                                 /* joy-keys from before the gamepad defaults get them */
    hud_overlay_map_triangle(g_remaster && strcmp(g_marker_choice, "original"));
    if(getenv("F117_SETTINGS_TRACE"))fprintf(stderr,"[settings-start] child=%d sound=%c presentation=%s ips=%llu\n",
        g_settings_child,g_setup_sound ? g_setup_sound : '?',g_remaster ? "remastered" : g_replay==2 ? "rerun" : "original",(unsigned long long)ips);
    /* --roland and --mt32-roms: the simple form of the Roland options */
    if (roland == ROLAND_WINDOWS) {
        mt32_control = mt32_pcm = NULL;
        if (midi_dev == -2) midi_dev = -1;                    /* the MIDI mapper */
    } else if (roland == ROLAND_OFF) {
        mt32_control = mt32_pcm = NULL;
        midi_dev = -2;
    } else if (roland == ROLAND_MUNT || (roland == ROLAND_UNSET && mt32_roms && midi_dev == -2)) {
        midi_dev = -2;
        if (!mt32_control || !mt32_pcm) {
            const char *ctrl = NULL, *pcm = NULL;
            char what[120];
            if (!mt32_roms || !find_mt32_roms(mt32_roms, &ctrl, &pcm, what, sizeof what)) {
                char msg[1300];
                snprintf(msg, sizeof msg, mt32_roms
                    ? "No MT-32 control ROM with its PCM ROM found in %s. Munt recognises the ROMs by content "
                      "(MT-32 control 1.04-1.07 or 2.03-2.07, CM-32L), whatever the files are called."
                    : "Roland through Munt needs your MT-32 ROMs: set mt32-roms to the folder holding them.%s",
                    mt32_roms ? mt32_roms : "");
                fprintf(stderr, "%s\n", runlog_path(msg));
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "F-117A", msg, NULL);
                return 2;
            }
            fprintf(stderr, "Roland: Munt with %s (%s, %s)\n", what, runlog_path(ctrl), runlog_path(pcm));
            mt32_control = ctrl; mt32_pcm = pcm;
        }
    }
    if ((mt32_control != NULL) != (mt32_pcm != NULL) || (mt32_control && midi_dev != -2)) {
        fprintf(stderr, "Supply both --mt32-control and --mt32-pcm; choose one Roland output\n");
        return 2;
    }
    if (mt32_seed_set && !mt32_control) {
        fprintf(stderr, "--mt32-seed requires --mt32-control and --mt32-pcm\n");
        return 2;
    }
    if (!data) data = default_data_dir();
    if (!data) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "F-117A",
            "Could not find the game. Point --data at the folder holding F117.COM "
            "(your own GOG, Steam or original installation).", NULL);
        return 1;
    }
    if (g_subtitles) {                              /* the detector's templates come from the player's own SPEECH.117 */
        char sp[1100];
        snprintf(sp, sizeof sp, "%s/SPEECH.117", data);
        static uint8_t speech_bytes[26408 + 1];
        FILE *sf = fopen(sp, "rb");
        const size_t got = sf ? fread(speech_bytes, 1, sizeof speech_bytes, sf) : 0;
        if (sf) fclose(sf);
        if (!sub_init(&g_sub, speech_bytes, got)) fprintf(stderr, "subtitles: %s is not the game's SPEECH.117; none shown\n", sp);
    }
    char save_buf[700];
    if (!save) {
        char base[800];
        default_data_folder(base, sizeof base);                          /* %APPDATA%\OpenNighthawk\ */
        snprintf(save_buf, sizeof save_buf, "%ssave", base);
        save = save_buf;
    }
#ifndef _WIN32
    SDL_CreateDirectory(save);          /* "save/../sessions" is found only while "save" exists; Windows works such a path out by its name alone */
#endif
    snprintf(g_shots_dir, sizeof g_shots_dir, "%s/../screenshots", save);
    /* --watch latest|SESSION: replay a recorded flight (sessions/session-<time>/ beside the save folder) from
     * a scratch copy of the save it started with, so the player's own saves are never touched. */
    char watch_log[900], watch_save[900];
    if (watch) {
        char sessions[800], name[200] = "";
        snprintf(sessions, sizeof sessions, "%s/../sessions", save);      /* where the recorder writes them */
        if (strcmp(watch, "latest")) snprintf(name, sizeof name, "%s", watch);
        else {
            int n = 0;
            char **names = SDL_GlobDirectory(sessions, "session-*", 0, &n);
            for (int k = 0; names && k < n; k++) {
                char probe[1000];
                snprintf(probe, sizeof probe, "%s/%s/input.log", sessions, names[k]);
                FILE *pf = fopen(probe, "rb");
                if (pf && strcmp(names[k], name) > 0) snprintf(name, sizeof name, "%s", names[k]);
                if (pf) fclose(pf);
            }
            SDL_free(names);
        }
        snprintf(watch_log, sizeof watch_log, "%s/%s/input.log", sessions, name);
        FILE *lf = name[0] ? fopen(watch_log, "rb") : NULL;
        if (!lf) {
            fprintf(stderr, "No recorded flight to watch (%s)\n", runlog_path(name[0] ? watch_log : sessions));
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "F-117A", "There is no recorded flight to watch yet.", NULL);
        } else {
            fclose(lf);
            snprintf(watch_save, sizeof watch_save, "%s/../watch-save", save);
            int n = 0;
            char **old = SDL_GlobDirectory(watch_save, NULL, 0, &n);
            for (int k = 0; old && k < n; k++) {
                char p[1000];
                snprintf(p, sizeof p, "%s/%s", watch_save, old[k]);
                SDL_RemovePath(p);
            }
            SDL_free(old);
            SDL_CreateDirectory(watch_save);
            char start[1000];
            snprintf(start, sizeof start, "%s/%s/save-start", sessions, name);
            char **files = SDL_GlobDirectory(start, NULL, 0, &n);
            for (int k = 0; files && k < n; k++) {
                char from[1100], to[1000];
                snprintf(from, sizeof from, "%s/%s", start, files[k]);
                snprintf(to, sizeof to, "%s/%s", watch_save, files[k]);
                SDL_CopyFile(from, to);
            }
            SDL_free(files);
            replay = watch_log;
            save = watch_save;
            fprintf(stderr, "Watching %s\n", name);
        }
    }

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_JOYSTICK | SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    vjoy_setup();
    SDL_Window *win = NULL;
    SDL_Renderer *ren = NULL;
    int win_w = 320 * scale, win_h = 240 * scale;
    {   /* F117_WINDOW=WxH (diagnostic): a window of another shape, for the widescreen Remastered view */
        const char *spec = getenv("F117_WINDOW");
        int ww = 0, wh = 0;
        if (spec && sscanf(spec, "%dx%d", &ww, &wh) == 2 && ww >= 320 && wh >= 240 && ww <= 8192 && wh <= 8192) { win_w = ww; win_h = wh; }
    }
    {   /* Steam Big Picture or a Steam Deck starts in full screen unless the settings file says fullscreen (couch.h) */
        int ini_says = 0;
        if (settings_path[0]) {
            char *text = config_read_file(settings_path), value[16];
            ini_says = text && config_get(text, "fullscreen", value, sizeof value);
            free(text);
        }
        fullscreen = couch_start_fullscreen(fullscreen, ini_says, getenv("SteamTenfoot"), getenv("SteamDeck"));
    }
    const Uint64 win_flags = SDL_WINDOW_RESIZABLE | (fullscreen ? SDL_WINDOW_FULLSCREEN : 0) |
                             (getenv("F117_HIDDEN_WINDOW") ? SDL_WINDOW_HIDDEN : 0);   /* diagnostic: a real renderer (GPU) without showing a window, for timing */
    if (gpu_present_wanted()) {                /* piece 3: SDL's own GPU renderer, shared with the GPU compositor and CRT post-process */
        win = SDL_CreateWindow("F-117A Nighthawk Stealth Fighter 2.0", win_w, win_h, win_flags);
        int no_device = 0;
        SDL_GPUDevice *own = win ? gpu_device_for_renderer(&no_device) : NULL;      /* Vulkan: our own device, with what the programs need; it lives as long as the program */
        ren = win && !no_device ? SDL_CreateGPURenderer(own, win) : NULL;
        if (win && !ren) { fprintf(stderr, "[gpu-present] no GPU renderer (%s): the ordinary renderer is used\n", SDL_GetError()); SDL_DestroyWindow(win); win = NULL; }
        else if (ren) { g_gpu_present = 1; gpu_crt_init(ren); shader_init(ren); }
    }
    if (g_shader_path[0] && !g_rashader && !g_gpu_present) fprintf(stderr, "[shader] RetroArch preset off: it needs the GPU renderer, which this run does not use\n");
    if (!win && !SDL_CreateWindowAndRenderer("F-117A Nighthawk Stealth Fighter 2.0", win_w, win_h, win_flags, &win, &ren)) {
        fprintf(stderr, "SDL_CreateWindowAndRenderer: %s\n", SDL_GetError());
        return 1;
    }
    window_take_foreground(win);
    runlog_display(stderr, win, ren);
    SDL_SetRenderVSync(ren, (getenv("F117_NO_VSYNC") || !g_vsync_opt) ? 0 : 1);   /* F117_NO_VSYNC=1 or --vsync no: with vsync the GPU renderer blocks in its draw calls for the next swapchain image, which the work-per-frame column counts */
    g_ren = ren; g_aspect_on = aspect;
    if (g_fit_scale) {
        /* as fine as the display's height allows at 4:3 (2160 lines: 9, 1440: 6, 1080: 4) */
        const SDL_DisplayMode *mode = SDL_GetDesktopDisplayMode(SDL_GetDisplayForWindow(win));
        g_scale = mode ? mode->h / 240 : 4;
        if (g_scale < 1) g_scale = 1;
        if (g_scale > 16) g_scale = 16;
        settings_set_auto_scale(g_scale);        /* the menu labels "auto" with what it picked here */
    }
    SDL_Texture *tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888,
                                         SDL_TEXTUREACCESS_STREAMING, MACLOOK_W, MACLOOK_H);
    SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);
    /* the finer picture (--present-scale) has a texture of its own size */
    SDL_Texture *tex_fine = NULL;
    uint32_t *fine_pixels = NULL;
    if (g_replay && g_scale > 1) {
        tex_fine = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, 320 * g_scale, 200 * g_scale);
        fine_pixels = (uint32_t *)malloc(sizeof *fine_pixels * 320 * g_scale * 200 * g_scale);
        if (tex_fine) SDL_SetTextureScaleMode(tex_fine, SDL_SCALEMODE_LINEAR);
    }
    /* the settings menu's overlay: transparent, drawn over the game's picture while the menu is open */
    SDL_Texture *tex_menu = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, 640, 400);
    if (tex_menu) {
        SDL_SetTextureScaleMode(tex_menu, SDL_SCALEMODE_NEAREST);
        SDL_SetTextureBlendMode(tex_menu, SDL_BLENDMODE_BLEND);
    }
    static uint32_t menu_pixels[640 * 400];
    settings_state g_set;
    memset(&g_set, 0, sizeof g_set);
    SDL_HideCursor();
    int display_logged = 0;

    SDL_AudioSpec spec = { SDL_AUDIO_S16, 2, AUDIO_RATE };
    SDL_AudioStream *stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (stream) {
        SDL_SetAudioStreamGain(stream, (float)g_master_volume / 100.0f);
        SDL_ResumeAudioStreamDevice(stream);
    }
    {   /* the log: the sound device, for reports (issue #4) */
        SDL_AudioSpec dev = { 0 }; int dev_frames = 0;
        const SDL_AudioDeviceID id = stream ? SDL_GetAudioStreamDevice(stream) : 0;
        const char *dn = id ? SDL_GetAudioDeviceName(id) : NULL;
        if (!stream) fprintf(stderr, "[sound] no sound device: %s\n", SDL_GetError());
        else if (id && SDL_GetAudioDeviceFormat(id, &dev, &dev_frames))
            fprintf(stderr, "[sound] device %s (%s), %d Hz, %d channels, %d-frame buffer\n", dn ? dn : "?", SDL_GetCurrentAudioDriver(), dev.freq, dev.channels, dev_frames);
    }
    /* A replay's clock must be known before creating either audio backend. */
    if (replay) {
        inputlog_read_header(replay, &ips, &time_us);
        if (!inputlog_read_cadence(replay, &sim_hz)) {
            fprintf(stderr, "%s has an invalid simulation cadence\n", replay);
            SDL_Quit(); return 2;
        }
        char ids[FIXES_TEXT];
        inputlog_read_fixes(replay, ids, sizeof ids);
        /* what normal play and the settings file switched on is not part of a recorded flight (--watch, or --replay beside an f117a.ini) */
        const int cli_fix_flags = cli_fixes(argc, argv);
        if (replay_fixes_cli) {
            fprintf(stderr, "replay fixes: the command line's set, not the log's (%s)\n", ids[0] ? ids : "none");
        } else {
            char before[FIXES_TEXT], after[FIXES_TEXT];
            fixes_enabled(before, sizeof before);
            if (!fixes_enable_list(ids)) {
                fprintf(stderr, "%s names an unknown fix: %s\n", runlog_path(replay), ids);
                SDL_Quit(); return 2;
            }
            fixes_enabled(after, sizeof after);
            /* a replay runs the fixes its log records so that it reproduces the session; --fix and --fixes only add to them */
            if (cli_fix_flags && strcmp(before, after))
                fprintf(stderr, "replay fixes: %s records [%s], which are on whatever --fix/--fixes say; "
                        "--replay-fixes cli runs only the command line's set\n", runlog_path(replay), ids);
        }
    }
    H.audio = audio_create_backend(ips, opl_backend);
    if (H.audio) audio_set_speaker_model(H.audio, speaker_model);
    audio_set_speech_dac(H.audio, speech_dac);
    if (replay) {   /* the AdLib sidecar changes the machine's timeline: a replay has what the recorded flight had (R28, 7 November) */
        int logged;
        if (inputlog_read_adlib_effects(replay, &logged)) {
            if (g_adlib_effects >= 0 && g_adlib_effects != logged) fprintf(stderr, "adlib-effects: the log was recorded with it %s; the replay uses that\n", logged ? "on" : "off");
            g_adlib_effects = logged;
        }
    }
    if (g_adlib_effects < 0) g_adlib_effects = g_setup_sound == '3' && !replay;   /* the default: with Roland chosen, not in a replay */
    if (g_adlib_effects > 0) {                      /* the AdLib sidecar: ASOUND.117 from the install, a chip of its own */
        char path[1024];
        snprintf(path, sizeof path, "%s/ASOUND.117", data);
        FILE *df = fopen(path, "rb");
        uint8_t *dfile = NULL; long dlen = 0;
        if (df) { fseek(df, 0, SEEK_END); dlen = ftell(df); rewind(df); dfile = dlen > 0 ? malloc((size_t)dlen) : NULL;
                  if (dfile && fread(dfile, 1, (size_t)dlen, df) != (size_t)dlen) { free(dfile); dfile = NULL; } fclose(df); }
        g_side_audio = audio_create_backend(ips, opl_backend);
        audio_set_speech_dac(g_side_audio, speech_dac);
        if (dfile && g_side_audio) g_side = sidecar_new_adlib(dfile, (size_t)dlen, side_opl, NULL);
        free(dfile);
        if (!g_side) { fprintf(stderr, "--adlib-effects: could not start the AdLib driver from %s\n", runlog_path(path)); audio_destroy(g_side_audio); g_side_audio = NULL; }
    }
    if (mt32_control) {
        char error[256];
        if (mt32_seed_set) srand(mt32_seed);
        if (!audio_enable_mt32(H.audio, mt32_control, mt32_pcm, error, sizeof error)) {
            fprintf(stderr, "%s\n", error);
            audio_destroy(H.audio); SDL_Quit(); return 1;
        }
        H.roland_out = H.roland_munt = 1;
    }
    apply_volumes();

    if (midi_dev != -2) {
        char what[200], all[600];
        H.midi_out = midiport_open(midi_dev, what, sizeof what);
        if (H.midi_out) H.roland_out = 1;
        fprintf(stderr, H.midi_out ? "Roland: MIDI to %s\n" : "Roland: no MIDI output: %s\n", what);
        if (midiport_list(all, sizeof all)) fprintf(stderr, "MIDI ports: %s\n", all);
    }
    midistream_init(&H.midi);
    midi_levels_init(&H.parts);

    {
        int n = 0;
        SDL_JoystickID *ids = SDL_GetJoysticks(&n);
        for (int i = 0; ids && i < n; i++) dev_open(ids[i]);
        SDL_free(ids);
    }

    H.mem = (uint8_t *)malloc(MEM_SIZE);
    H.m.log = log_path ? fopen(log_path, "w") : NULL;
    H.m.engine = engine;
    recomp_init(&H.m);
    if (coverage) recomp_set_coverage(&H.m, coverage);
    machine_hooks hooks;
    memset(&hooks, 0, sizeof hooks);
    hooks.opl_write = on_opl;
    hooks.speaker = on_speaker;
    hooks.vsync = on_vsync;
    hooks.midi_byte = on_midi;
    hooks.module_load = app_module_load;
    hooks.exec = on_exec_hook;
    hooks.file_data = fixes_file_data;
    if (g_replay) {
        drawfeed_init(&g_feed, H.mem);
        drawlive_init(&g_live);
        g_live.left_at = &g_feed.left_at;
        g_live.interp = g_replay == 2;
        g_live.extrapolate = g_age;
        if (g_scale) drawlive_set_scale(&g_live, g_scale);
        drawlive_set_line_width(&g_live, g_line_width);
        if (g_rerun) { drawfeed_set_rerun(&g_feed); drawlive_set_rerun(&g_live); }
        observe_set(&g_feed.obs);
    }
    if (mac_files_path) {
        char note[1400] = "";
        if (!maclook_load(mac_files_path, note, sizeof note)) fprintf(stderr, "--mac-graphics-files: %s\n", runlog_path(note));
    }
    if (maclook_wanted() && !maclook_available()) { fprintf(stderr, "[mac-graphics] no Macintosh files: showing the DOS graphics\n"); if (!replay) mac_files_note(); }
    if (!g_replay && maclook_on()) observe_set(maclook_original_observer(H.mem));
    /* A replay brings its own speed and boot time; a recording writes ours. */
    if (replay) g_setup_sound = 0;                  /* a replay brings its own inputs, SETUP's answers included */
    /* Tab in a replay saves to Pictures\OpenNighthawk like a live flight (owner, 20 Nov); the acceptance test's
     * replay (F117_SHOT_AUTOTEST) keeps the screenshots/<session>-clock<N>.bmp names it reads */
    if (replay && getenv("F117_SHOT_AUTOTEST")) g_shot_legacy = 1;
    if (!time_us) time_us = machine_local_time_us();
    if (!replay) {                                  /* a replay brings its recorded set, terrain masking included */
        if (tex_menu && terrain_ask_wanted(settings_path)) {
            g_terrain = terrain_ask(win, ren, tex_menu, aspect);
            if (g_terrain < 0) { SDL_Quit(); return 0; }                  /* closed without an answer: asked again next time */
            joy_save(settings_path, "terrain-masking", g_terrain ? "realistic" : "original");
        }
        if (g_terrain >= 0) fixes_enable("TERRAIN", g_terrain);
        save_fixset_check(save, win);
    }
    if (!replay && !pace_held_by_fixes()) {         /* R115: the era PC's pace, unless overridden */
        const char *t = getenv("F117R_TIMING");
        const int overridden = ips != MACHINE_APP_IPS || (t && *t);
        if (!overridden && !era_offer(win, ren, tex_menu, aspect, settings_path)) { SDL_Quit(); return 0; }
        if (!overridden && era_clock(g_era_pc)) {
            ips = era_clock(g_era_pc);
            fprintf(stderr, "[era-pc] %s: %llu instructions a second\n", g_era_pc, (unsigned long long)ips);
        }
    }
    hud_state_fixes(fixes_is_on("Q17"));       /* the state-driven HUD draws what the fixed game draws */
    if (!machine_boot(&H.m, H.mem, data, save, "F117.COM", ips, time_us, &hooks)) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "F-117A", H.m.fault, win);
        return 1;
    }
    H.m.sim_hz = sim_hz;
    if (replay && H.m.log) {
        const char *from = getenv("F117_REPLAY_OUT_FROM");
        const char *until = getenv("F117_REPLAY_OUT_UNTIL");
        if (from && until) {
            replay_out_from = strtoull(from, NULL, 10);
            replay_out_until = strtoull(until, NULL, 10);
            if (replay_out_until > replay_out_from) {
                replay_out_delegate = H.m.cpu.io_write;
                H.m.cpu.io_write = replay_trace_out;
            }
        }
    }
    /* Every live session is recorded unless told otherwise: a log costs a
     * few kilobytes, and it is what lets any session be replayed under both
     * engines later (tools/run_route.py style, f117run --replay). */
    char auto_record[900];
    if (!record && !replay && !no_record) {
        /* sessions/session-<time>/: input.log, and save-start/ - the save
         * folder as the session found it, which a replay must start from. */
        time_t now = time(NULL);
        struct tm *lt = localtime(&now);
        char dir[800], start_dir[850];
        snprintf(dir, sizeof dir, "%s/../sessions/session-%04d%02d%02d-%02d%02d%02d", save,
                 lt ? lt->tm_year + 1900 : 0, lt ? lt->tm_mon + 1 : 0, lt ? lt->tm_mday : 0,
                 lt ? lt->tm_hour : 0, lt ? lt->tm_min : 0, lt ? lt->tm_sec : 0);
        snprintf(start_dir, sizeof start_dir, "%s/save-start", dir);
        SDL_CreateDirectory(start_dir);
        snprintf(g_shots_dir, sizeof g_shots_dir, "%s/../screenshots", save);
        { const char *b = strrchr(dir, '/'); snprintf(g_session_name, sizeof g_session_name, "%s", b ? b + 1 : dir); }
        int n = 0;
        char **names = SDL_GlobDirectory(save, NULL, 0, &n);
        for (int k = 0; names && k < n; k++) {
            char from[900], to[900];
            snprintf(from, sizeof from, "%s/%s", save, names[k]);
            snprintf(to, sizeof to, "%s/%s", start_dir, names[k]);
            SDL_CopyFile(from, to);
        }
        SDL_free(names);
        snprintf(auto_record, sizeof auto_record, "%s/input.log", dir);
        record = auto_record;
        char note[900];
        snprintf(note, sizeof note, "%s/replay.txt", dir);
        FILE *nf = fopen(note, "w");
        if (nf) {
            fprintf(nf, "Replay this session headless under either engine:\n\n"
                        "  f117run --engine recomp --data \"%s\" --save <a copy of save-start> "
                        "--replay input.log --steps <clocks>\n\nor in the window:\n\n"
                        "  f117a --data \"%s\" --save <a copy of save-start> --replay input.log\n",
                    data, data);
            fclose(nf);
        }
    }
    if (record) {
        H.record = fopen(record, "w");
        if (H.record) {
            inputlog_header(H.record, ips, time_us);
            inputlog_cadence(H.record, sim_hz);
            inputlog_adlib_effects(H.record, g_adlib_effects > 0);
            char ids[FIXES_TEXT];
            fixes_enabled(ids, sizeof ids);
            inputlog_fixes(H.record, ids);
            H.m.on_input = on_input;
        }
    }
    inputlog_reader *player = NULL;
    if (replay && !(player = inputlog_open(replay))) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "F-117A", "Cannot read the replay file.", win);
        return 1;
    }
    /* Live input during a replay would make it a different session. */
    const int live = player == NULL, menu_live = live || getenv("F117_MENU_IN_REPLAY") != NULL;      /* diagnostic: the menu over a replayed flight, for a picture of it there */
    unsigned last_axis[2] = { 0x200, 0x200 }, last_buttons = 0x100;
    static uint32_t pixels[MACLOOK_W * MACLOOK_H];     /* the game's screen: 640 x 400, or the Macintosh's 640 x 480 */
    static int16_t abuf[AUDIO_RATE * 2];
    FILE *audio_queue_log = audio_queue_log_path ? fopen(audio_queue_log_path, "w") : NULL;
    FILE *audio_dump = audio_dump_path ? fopen(audio_dump_path, "wb") : NULL;
    const char *host_accept_path = getenv("F117_HOST_ACCEPT_LOG");
    if (host_accept_path) {
        g_host_accept = fopen(host_accept_path, "w");
        if (!g_host_accept) { fprintf(stderr, "cannot write host acceptance log %s\n", host_accept_path); H.audio_failed = 1; }
        else fprintf(g_host_accept, "{\"kind\":\"format\",\"version\":1,\"sample_rate\":%d,\"ips\":%llu}\n", AUDIO_RATE, (unsigned long long)ips);
    }
    if (audio_queue_log_path && !audio_queue_log)
        fprintf(stderr, "cannot write audio queue log %s\n", audio_queue_log_path);
    if (audio_dump_path && !audio_dump)
        fprintf(stderr, "cannot write audio dump %s\n", audio_dump_path);
    if (audio_queue_log)
        fputs("host_ns icount target_clock discarded_clocks queued_before_bytes produced_frames queued_after_bytes cleared\n",
              audio_queue_log);
    if (audio_queue_log && mt32_seed_set)
        fprintf(audio_queue_log, "# mt32_seed=%u\n", mt32_seed);
    g_ext_data = data;
    if (g_remaster) {
        ext_cockpit_apply();
        gpu_compose_start();
        remaster_live_warmup();
        if (g_scale >= 1) { const int ww = wide_width(); if (ww) wide_prepare(ww); }
    }
    if (g_replay == 2) {
        const SDL_DisplayMode *mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win));
        const double hz = mode && mode->refresh_rate >= 10 ? mode->refresh_rate : 60.0;
        g_frame_ips = (uint64_t)((double)H.m.ips / hz);
        if (!getenv("F117_PRESENT_THREADS_OFF")) {
            g_pwx.go = SDL_CreateSemaphore(0);
            g_pwx.done = SDL_CreateSemaphore(0);
            if (getenv("F117_PIPELINE") && atoi(getenv("F117_PIPELINE")) != 0) {
                g_pwx.sgo = SDL_CreateSemaphore(0); g_pwx.sdone = SDL_CreateSemaphore(0);
                g_pipe = g_pwx.sgo && g_pwx.sdone && (g_pwx.sthread = SDL_CreateThread(present_setup_main, "present-setup", NULL)) != NULL;
                if (g_pipe) fprintf(stderr, "[pipeline] on: the next picture's setup runs while the previous one is drawn; the picture shown is one frame older\n");
            }
            const char *rotate = getenv("F117_ROTATE_BUFFERS");
            int vsync = 0;
            const int synced = SDL_GetRenderVSync(ren, &vsync) ? vsync != 0 : g_vsync_opt && !getenv("F117_NO_VSYNC");
            const int high_refresh = config_high_refresh(g_refresh_opt, g_remaster && g_gpu_present && g_gpu, hz, synced);
            const char *inst = getenv("F117_GPU_FAR_INST");
            remaster_live_far_instances(gpu_compose_can_instance(g_gpu) && (inst ? atoi(inst) != 0 : high_refresh));
            g_pwx.rotate_buffers = !g_pipe && g_remaster && g_gpu_present &&
                (rotate ? atoi(rotate) != 0 : mode && hz >= 59 && hz <= 61 &&
                 SDL_GetRenderVSync(ren, &vsync) && vsync == 1);
            const char *overlap = getenv("F117_OVERLAP_COPY");
            g_pwx.overlap_copy = g_pwx.rotate_buffers && (overlap ? atoi(overlap) != 0 : g_low_latency_opt);
            if (g_pwx.go && g_pwx.done) g_pwx.thread = SDL_CreateThread(present_worker_main, "present-draw", NULL);
            if (g_pwx.thread && g_pwx.rotate_buffers)
                fprintf(stderr, "[gpu-compose] alternating GPU scratch buffers\n");
            if (g_pwx.thread && !g_pipe && g_remaster && (getenv("F117_COPY_AHEAD") ? atoi(getenv("F117_COPY_AHEAD")) != 0 : high_refresh)) {   /* 19 Dec: off at 60 Hz (no added frame), on with High-refresh (its two copies in flight build on it); F117_COPY_AHEAD=1/0 forces it */
                const char *ca2_env = getenv("F117_COPY_AHEAD2");
                if (ca2_env ? atoi(ca2_env) != 0 : high_refresh) {
                    int ok2 = 1;
                    for (int s = 0; s < 2; s++) {
                        g_ca2.slot[s].id = s;
                        g_ca2.slot[s].go = SDL_CreateSemaphore(0);
                        g_ca2.slot[s].done = SDL_CreateSemaphore(0);
                        if (g_ca2.slot[s].go && g_ca2.slot[s].done)
                            g_ca2.slot[s].thread = SDL_CreateThread(copy_ahead2_main, s ? "render-copy-1" : "render-copy-0", &g_ca2.slot[s]);
                        if (!g_ca2.slot[s].thread) ok2 = 0;
                    }
                    if (ok2) { g_ca2.on = 1; fprintf(stderr, "[copy-ahead2] on: two render copies in flight (experimental 120 Hz)\n"); }
                }
                if (!g_ca2.on) {
                    g_ca.go = SDL_CreateSemaphore(0); g_ca.done = SDL_CreateSemaphore(0);
                    if (g_ca.go && g_ca.done) g_ca.thread = SDL_CreateThread(copy_ahead_main, "render-copy", NULL);
                    g_ca.ahead = g_ca.thread != NULL;
                    if (g_ca.thread && g_pwx.overlap_copy)
                        fprintf(stderr, "[copy-ahead] planning after game advance, overlapping the previous draw\n");
                }
                else if (g_ca.thread)
                    fprintf(stderr, "[copy-ahead] on: the next picture's render copy runs on its own thread while the game runs; the picture shown is one frame older\n");
            }
            {
                const char *e = getenv("F117_ONTIME_COPY");
                g_ontime.mode = e ? atoi(e) : 1;
                if (g_pwx.thread && !g_pipe && g_remaster && g_ontime.mode && !g_ca2.on && !g_ca.thread && !getenv("F117_STAGE2") && !getenv("F117_BLEND_CHECK")) {
                    if (!g_ca.go) g_ca.go = SDL_CreateSemaphore(0);
                    if (!g_ca.done) g_ca.done = SDL_CreateSemaphore(0);
                    if (g_ca.go && g_ca.done) g_ca.thread = SDL_CreateThread(copy_ahead_main, "render-copy", NULL);
                }
            }
            if (g_pwx.thread && !g_pipe && g_remaster && !(getenv("F117_PICTURE_THREAD") && atoi(getenv("F117_PICTURE_THREAD")) == 0)) {   /* R101, on by default */
                g_pic.go = SDL_CreateSemaphore(0); g_pic.done = SDL_CreateSemaphore(0);
                if (g_pic.go && g_pic.done) g_pic.thread = SDL_CreateThread(picture_main, "present-picture", NULL);
            }
            if (g_pwx.thread && g_rlive_copy && !g_rlive_copies[0]) g_rlive_copies[0] = g_rlive_copy;
            if (g_pwx.thread && g_rlive_copy && !getenv("F117_BLEND_CHECK"))
                for (int k = 0; k < 3; k++) if (g_rlive_copies[k]) remaster_live_set_deferred(g_rlive_copies[k], 1);   /* the copy stages its frame; the loop commits it after the copy */
            if (g_remaster && !g_rlive) {
                g_rlive = remaster_live_new(960, 720);
                if (g_rlive && !g_rlive_copy) {
                    g_rlive_copy = remaster_live_new(960, 720);
                    if (getenv("F117_STAGE2")) g_s2.scene = remaster_live_new(960, 720);
                    g_rlive_copies[0] = g_rlive_copy;
                    if (g_rlive_copy && (getenv("F117_PIPELINE") || g_ca2.on))
                        g_rlive_copies[1] = remaster_live_new(960, 720);
                    if (g_rlive_copy && g_ca2.on)
                        g_rlive_copies[2] = remaster_live_new(960, 720);
                    if (g_rlive_copy && g_pwx.thread && !getenv("F117_BLEND_CHECK"))
                        for (int k = 0; k < 3; k++) if (g_rlive_copies[k]) remaster_live_set_deferred(g_rlive_copies[k], 1);
                }
            }
            if (g_s2.scene) s2_warmup();
            const char *collect_env = getenv("F117_COLLECT_THREAD");
            if (g_pwx.thread && (collect_env ? atoi(collect_env) != 0 : 1) && g_replay == 2) {   /* the replay of each closed frame on a helper thread, on by default since 10 Dec (R101: it took 4.4 ms off every fourth pass of the main thread; F117_COLLECT_THREAD=0 turns it off); sync (a fixed cadence) keeps the results independent of timing */
                const char *sync_env = getenv("F117_COLLECT_SYNC");      /* diagnostic: 0 times a fixed-rate replay with the helper running free, as in play (its pictures then depend on timing) */
                const int sync = sync_env ? atoi(sync_env) != 0 : getenv("F117_REPLAY_FIXED_CADENCE") != NULL ||
                                 getenv("F117_REPLAY_FIXED_HZ") != NULL;
                if (drawlive_collector_start(&g_live, &g_feed, sync)) fprintf(stderr, "[collector] on%s: closed frames are replayed on a helper thread\n", sync ? " (synchronised)" : "");
            }
            if (g_pwx.thread) g_live.defer_release = 1;   /* the oldest step is released after the loop has waited for the worker */
            for (int k = 0; k < PAL_HELPERS; k++) {
                g_pal[k].go = SDL_CreateSemaphore(0);
                g_pal[k].done = SDL_CreateSemaphore(0);
                if (g_pal[k].go && g_pal[k].done)
                    g_pal[k].thread = SDL_CreateThread(pal_helper_main, "present-palette", &g_pal[k]);
            }
            if (g_remaster) {
                /* Keep modest pictures on four workers; larger rasters
                 * have enough rows to benefit from a larger share. */
                int parts = g_scale >= 6 && SDL_GetNumLogicalCPUCores() >= 16 ? 8 : 4;
                if (!g_gpu) {          /* R182: the processor draws the scene itself: all its threads but two (the game, the sound), 4 to 16 */
                    parts = SDL_GetNumLogicalCPUCores() - 2;
                    if (parts < 4) parts = 4;
                    if (parts > 1 + PAR_HELPERS) parts = 1 + PAR_HELPERS;
                }
                const char *threads = getenv("F117_REMASTER_THREADS");
                if (threads) {
                    const int requested = atoi(threads);
                    if (requested >= 1 && requested <= 1 + PAR_HELPERS) parts = requested;
                }
                int made = 0;
                for (int k = 0; k + 1 < parts; k++) {
                    g_par[k].go = SDL_CreateSemaphore(0);
                    g_par[k].done = SDL_CreateSemaphore(0);
                    if (g_par[k].go && g_par[k].done) { g_par[k].thread = SDL_CreateThread(par_helper_main, "remaster-rows", &g_par[k]); made += g_par[k].thread != NULL; }
                }
                if (made + 1 == parts) remaster_live_set_parallel(par_run, parts);
                {   /* the copy's own pool, for the far scenery's choosing and placing: F117_CHOOSE_THREADS (1 turns it off, at most 16), default on large pictures
                     * 12 with 24 or more logical cores, 8 with 16 or more, else 4. The output is the same either way (R101). */
                    /* 12 with 24 or more logical cores (11 Dec, airair 6.4-6.95 G: the batch's p90 2.5 to 1.8 ms, the copy's 10.6 to 9.9; 16 gained nothing more) */
                    int cparts = g_scale >= 6 && SDL_GetNumLogicalCPUCores() >= 24 ? 12 : g_scale >= 6 && SDL_GetNumLogicalCPUCores() >= 16 ? 8 : 4;
                    const char *ct = getenv("F117_CHOOSE_THREADS");
                    if (ct && atoi(ct) >= 1 && atoi(ct) <= 1 + PAR_HELPERS) cparts = atoi(ct);
                    int cmade = 0;
                    for (int k = 0; k + 1 < cparts; k++) {
                        g_cpar[k].go = SDL_CreateSemaphore(0);
                        g_cpar[k].done = SDL_CreateSemaphore(0);
                        if (g_cpar[k].go && g_cpar[k].done) { g_cpar[k].thread = SDL_CreateThread(par_helper_main, "copy-scenery", &g_cpar[k]); cmade += g_cpar[k].thread != NULL; }
                        if (g_ca2.on) {
                            g_cpar2[k].go = SDL_CreateSemaphore(0);
                            g_cpar2[k].done = SDL_CreateSemaphore(0);
                            if (g_cpar2[k].go && g_cpar2[k].done) g_cpar2[k].thread = SDL_CreateThread(par_helper_main, "copy-scenery-2", &g_cpar2[k]);
                        }
                    }
                    /* the Stage 2 blend and the commit keep at most 8 parts; the far scenery's choosing and its native batch take the whole pool */
                    if (cparts > 1 && cmade + 1 == cparts) { rerun_set_parallel(par_run_copy, cparts); remaster_live_set_stage2_parallel(par_run_copy, cparts > 8 ? 8 : cparts); remaster_live_set_batch_parts(cparts); }
                    if (cparts > 1 && cmade + 1 == cparts && getenv("F117_COPY_THREAD") && atoi(getenv("F117_COPY_THREAD"))) {
                        int bmade = 0;
                        for (int k = 0; k + 1 < cparts; k++) {
                            g_bpar[k].go = SDL_CreateSemaphore(0);
                            g_bpar[k].done = SDL_CreateSemaphore(0);
                            if (g_bpar[k].go && g_bpar[k].done) { g_bpar[k].thread = SDL_CreateThread(par_helper_main, "blend-rows", &g_bpar[k]); bmade += g_bpar[k].thread != NULL; }
                        }
                        if (bmade + 1 == cparts) remaster_live_set_blend_parallel(par_run_blend);
                    }
                }
                {   /* the pairing's own pool: F117_PAIR_THREADS (1 turns it off), default 8 with the pairing thread */
                    int pparts = 8;
                    const char *pt = getenv("F117_PAIR_THREADS");
                    if (pt && atoi(pt) >= 1 && atoi(pt) <= 1 + PAR_HELPERS) pparts = atoi(pt);
                    int pmade = 0;
                    for (int k = 0; k + 1 < pparts; k++) {
                        g_ppar[k].go = SDL_CreateSemaphore(0);
                        g_ppar[k].done = SDL_CreateSemaphore(0);
                        if (g_ppar[k].go && g_ppar[k].done) { g_ppar[k].thread = SDL_CreateThread(par_helper_main, "stage2-pair-help", &g_ppar[k]); pmade += g_ppar[k].thread != NULL; }
                    }
                    if (pparts > 1 && pmade + 1 == pparts) remaster_live_set_stage2_pair_parallel(par_run_pair, pparts);
                }
            }
        }
    }
    const uint64_t start_ns = SDL_GetTicksNS();
    uint64_t paused_ns = 0, pause_began = 0;
    uint64_t discarded_clocks = 0;
    const int slow_frame_trace = getenv("F117_SLOW_FRAME_TRACE") != NULL;
    const int work_meter_on = slow_frame_trace || getenv("F117_WORK_METER") != NULL;
    if (work_meter_on) work_meter_init();
    const char *frame_hash_from = getenv("F117_PRESENT_HASH_FROM");
    const uint64_t frame_hash_clock = frame_hash_from ? strtoull(frame_hash_from, NULL, 0) : 0;
    /* Fixed guest clocks are a repeatable workload, not a display measurement. */
    const char *fixed_hz = getenv("F117_REPLAY_FIXED_HZ");
    if (fixed_hz && strcmp(fixed_hz, "60") && strcmp(fixed_hz, "120")) {
        fprintf(stderr, "F117_REPLAY_FIXED_HZ must be 60 or 120\n");
        return 2;
    }
    const unsigned replay_hz = fixed_hz ? (unsigned)atoi(fixed_hz) : getenv("F117_REPLAY_FIXED_CADENCE") ? 60 : 0;
    const uint64_t replay_frame_clocks = player && replay_hz ? ips / replay_hz : 0;
    if (player && fixed_hz) g_frame_ips = replay_frame_clocks;
    const char *frame_path = getenv("F117_FRAME_TIMING");
    FILE *frames = frame_path ? fopen(frame_path, "w") : NULL;
    if (frames) setvbuf(frames, NULL, _IOFBF, TIMING_BUF);
    if (frame_path && (!frames || !g_present_log)) {
        fprintf(stderr, "Frame timing needs --present-log and a writable F117_FRAME_TIMING path\n");
        return 2;
    }
    const char *input_path = getenv("F117_INPUT_TIMING");
    if (input_path) {
        if (!player || !frames || !(input_times = fopen(input_path, "w"))) {
            fprintf(stderr, "Input timing needs a replay, frame timing and a writable F117_INPUT_TIMING path\n");
            return 2;
        }
        fprintf(input_times, "host_ns,clock\n");
        input_origin = start_ns;
        H.m.on_input = on_input;
    }
    Uint64 game_ns = 0, sync_ns = 0;
    if (frames) {
        fprintf(frames, "host_ns,frame,game_ns,copy_ns,sync_ns,present_ns,plan_age_ns,seeking,dry,lost_ms,loading,scene,clear,return_ns,view_clock\n");
        fprintf(stderr, "[benchmark] fixed_hz=%u seek=%.3f hidden=%d\n", player ? replay_hz : 0, seek_secs, getenv("F117_HIDDEN_WINDOW") != NULL);
    }
    g_loop_timing = slow_frame_trace || work_meter_on || getenv("F117_LOOP_TIMING") != NULL;
    g_pw_compose = getenv("F117_NO_WORKER_COMPOSE") == NULL;
    int replay_x4 = 4;                              /* a replay's speed in quarters: 4 is normal */
    int jump_typing = 0;                            /* a replay: G pressed, the second to jump to being typed */
    unsigned long jump_secs = 0;
    uint64_t vt_ns = 0, vt_last = 0;                /* a replay's own clock, run at that speed */
    uint64_t seek_target = player && seek_secs > 0 ? (uint64_t)(seek_secs * (double)ips) : 0;   /* a replay runs flat out to here */
    int tabs_on = 0, esc_swallow = 0, switch_to_settings = 0;      /* the Esc menu: settings and keys as two tabs (a flight only: the original does nothing with Esc there) */
    int set_parked = 0;                                            /* the Settings tab was left for another one: its page and unsaved changes wait in g_set */
    int running = 1, paused = 0, menu_paused = 0, diag_frame = 0, ref_open = 0, ref_page = 0, ref_cursor = -1, ref_wait = 0, ref_paused = 0, man_paused = 0, ref_frame = 0, sk_frame = 0;
    int mouse_buttons = 0;

#ifdef _WIN32
    {   /* F117_PROCESS_PRIORITY (trial, the stalls of R107's full-screen run): 1 above-normal priority, 2 no power throttling, 3 both */
        const char *e = getenv("F117_PROCESS_PRIORITY"); const int v = e ? atoi(e) : 0;
        if (v & 1) SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
        if (v & 2) { PROCESS_POWER_THROTTLING_STATE t = { PROCESS_POWER_THROTTLING_CURRENT_VERSION, PROCESS_POWER_THROTTLING_EXECUTION_SPEED, 0 }; SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &t, sizeof t); }
    }
#endif
    { const char *e = getenv("F117_STALL_DIAG"); if (e && atof(e) > 0) { work_meter_init(); g_stall_ms = atof(e); } }
    if (bgwrite_start(&g_bgw)) { rerun_note_to = note_bg; mt32_note_to = note_bg; }
    static preload pre;                                            /* F117_PRELOAD=0: what a flight needs comes from the disk when it is needed, as before R192 */
    { const char *e = getenv("F117_PRELOAD"); if (!e || atoi(e)) preload_start(&pre, data); }
    while (running) {
        g_iter_ns = SDL_GetTicksNS(); g_iter_cyc = thread_cycles();
        { static int fg_tries; if (fg_tries < 60 && !window_is_foreground(win)) { fg_tries++; window_take_foreground(win); } else fg_tries = 60; }
        window_keep_over_taskbar(win, fullscreen);
        {   /* nocard.h: at the first picture, or once Remastered is chosen later */
            const nocard_step due = nocard_due(live && settings_path[0] && tex_menu && someone_to_ask());
            if (due != NOCARD_NOTHING) {
                const uint64_t asked = SDL_GetTicksNS();
                copy_ahead_drain();
                if (!nocard_offer(win, ren, tex_menu, aspect, settings_path, due == NOCARD_ASK, H.m.cpu.icount, ips / 100)) { running = 0; continue; }
                if (!paused) paused_ns += SDL_GetTicksNS() - asked;
            }
        }
        /* A bounded integration script uses ordinary SDL keys, never guest edits.
         * Comma-separated SDL key names; Open means the normal menu shortcut. Pad:b:INDEX:VALUE and Pad:a:INDEX:VALUE set a button or
         * an axis of the first virtual device (F117_VJOY); State:NAME prints what is open; At:CLOCK waits for that moment, MacGraphics:1 or 0. */
        {
            static char *script, *next;
            static int loaded, frame;
            if(!loaded) {loaded=1;const char *e=getenv("F117_SETTINGS_SCRIPT");if(e)script=next=SDL_strdup(e);}
            if(next && !strncmp(next,"At:",3) && H.m.cpu.icount < strtoull(next+3,NULL,0)) {}                         /* At:CLOCK waits for the machine's clock */
            else if(next && *next && ++frame>=5) {
                char key[300];size_t len=strcspn(next,",");
                if(len<sizeof key && !strncmp(next,"Shot:",5)) snprintf(g_script_shot,sizeof g_script_shot,"%.*s",(int)len-5,next+5);   /* the window as it is, menus and all: Shot:FILE.bmp */
                else if(!strncmp(next,"Pad:",4)) {
                    char kind=0;int index=0,value=0;
                    if(g_vjoy[0] && sscanf(next+4,"%c:%d:%d",&kind,&index,&value)==3) {
                        if(kind=='a')SDL_SetJoystickVirtualAxis(g_vjoy[0],index,(Sint16)value);
                        else SDL_SetJoystickVirtualButton(g_vjoy[0],index,value!=0);
                        SDL_UpdateJoysticks();
                    }
                }
                else if(!strncmp(next,"MacGraphics:",12)) mac_graphics_set(next[12]=='1');            /* as the setting does; for a replay, where the menu does not open */
                else if(!strncmp(next,"State:",6)) {
                    int defs;settings_defs(&defs);                       /* row: the action rows count from 0, the settings below it */
                    fprintf(stderr,"[menu-state] %.*s settings=%d page=%d row=%d waiting=%d keys=%d wait=%d manual=%d strip=%d pad=%d paused=%d swallow=%d scanlines=%d fullscreen=%d\n",
                            (int)len-6,next+6,g_set.open,g_set.page,g_set.cursor-defs,set_parked,ref_open,ref_wait,
                            manualview_is_open(),tabs_on,g_menu_pad,paused,esc_swallow,g_crt_scanlines,fullscreen);
                }
                else if(len<sizeof key) {
                    memcpy(key,next,len);key[len]=0;
                    SDL_Event e;SDL_zero(e);e.type=SDL_EVENT_KEY_DOWN;
                    if(!strcmp(key,"Open")) {e.key.scancode=SDL_SCANCODE_S;e.key.mod=(SDL_Keymod)(SDL_KMOD_CTRL|SDL_KMOD_ALT);}
                    else if(!strcmp(key,"OpenKeys")) {e.key.scancode=SDL_SCANCODE_K;e.key.mod=(SDL_Keymod)(SDL_KMOD_CTRL|SDL_KMOD_ALT);}
                    else if(!strcmp(key,"Quit")) e.type=SDL_EVENT_QUIT;                      /* the window is closed */
                    else if(!strcmp(key,"Shift+Tab")) {e.key.scancode=SDL_SCANCODE_TAB;e.key.mod=SDL_KMOD_LSHIFT;}
                    else e.key.scancode=SDL_GetScancodeFromName(key);
                    if(e.type==SDL_EVENT_QUIT || e.key.scancode!=SDL_SCANCODE_UNKNOWN)SDL_PushEvent(&e);
                }
                next+=len;if(*next==',')++next;
            }
        }
        /* F117_MENU_AUTOTEST=1 (diagnostic): a few frames in, press Ctrl+Alt+S, move to Fullscreen, change it,
         * move to Save and press Enter, as a player's keys would arrive; F117_MENU_SHOT=FILE.ppm saves the
         * menu's picture while it is open. Lets the real menu path run in a window-less check. */
        static int diag_next;
        static int diag_rows=-1;
        if(diag_rows<0) {settings_defs(&diag_rows);diag_rows=settings_root_steps(diag_rows);}
        /* open; down to Fullscreen (row 3); change it; down to Save (row diag_rows); Enter */
        const int diag_steps = 1 + 3 + 1 + (diag_rows - 3) + 1;
        if (getenv("F117_MENU_AUTOTEST") && ++diag_frame >= 5 && diag_next < diag_steps) {
            const int k = diag_next++;
            SDL_Event e;
            SDL_zero(e);
            e.type = SDL_EVENT_KEY_DOWN;
            e.key.scancode = k == 0 ? SDL_SCANCODE_S : k == 4 ? SDL_SCANCODE_RIGHT : k == diag_steps - 1 ? SDL_SCANCODE_RETURN : SDL_SCANCODE_DOWN;
            e.key.mod = k == 0 ? (SDL_Keymod)(SDL_KMOD_LCTRL | SDL_KMOD_LALT) : 0;
            SDL_PushEvent(&e);
        }
        /* F117_ESC_AUTOTEST=1 (diagnostic, with F117_ESC_ANYWHERE=1): Esc, Tab, Tab, Tab, Esc one every 10 frames from frame 10, and a line of
         * state after each ([esc] settings open, keys open, tab strip, paused). */
        {
            static int esc_frame;
            if (getenv("F117_ESC_AUTOTEST")) {
                ++esc_frame;
                if (esc_frame % 10 == 0 && esc_frame >= 10 && esc_frame <= 60) {
                    static const SDL_Scancode seq[6] = { SDL_SCANCODE_GRAVE, SDL_SCANCODE_TAB, SDL_SCANCODE_TAB, SDL_SCANCODE_TAB, SDL_SCANCODE_ESCAPE, SDL_SCANCODE_ESCAPE };   /* the last Esc, with the menu closed, belongs to the game */
                    SDL_Event e; SDL_zero(e); e.type = SDL_EVENT_KEY_DOWN; e.key.scancode = seq[esc_frame / 10 - 1];
                    SDL_PushEvent(&e);
                }
                if (esc_frame % 10 == 5 && esc_frame <= 65)
                    fprintf(stderr, "[esc] after key %d: settings %d, keys %d, manual %d, strip %d, paused %d\n", esc_frame / 10, g_set.open, ref_open, manualview_is_open(), tabs_on, paused);
            }
        }
        /* F117_REF_AUTOTEST=1 (diagnostic): press Ctrl+Alt+K, then Right twice, so the key reference's third page is
         * up; F117_MENU_SHOT=FILE.ppm saves its picture. */
        {
            static int ref_next;
            if (getenv("F117_REF_AUTOTEST") && !getenv("F117_SETTINGS_SCRIPT") && ++ref_frame >= 5 && ref_next < 3) {
                const int k = ref_next++;
                SDL_Event e;
                SDL_zero(e);
                e.type = SDL_EVENT_KEY_DOWN;
                e.key.scancode = k == 0 ? SDL_SCANCODE_K : SDL_SCANCODE_RIGHT;
                e.key.mod = k == 0 ? (SDL_Keymod)(SDL_KMOD_LCTRL | SDL_KMOD_LALT) : 0;
                SDL_PushEvent(&e);
            }
        }
        {
            if (getenv("F117_JUMP_AUTOTEST")) {      /* diagnostic, with --watch: frames 100 to 103 type G 6 0 Enter (go to second 60) */
                ++sk_frame;
                static const SDL_Scancode typed[4] = { SDL_SCANCODE_G, SDL_SCANCODE_6, SDL_SCANCODE_0, SDL_SCANCODE_RETURN };
                if (sk_frame >= 100 && sk_frame < 104) {
                    SDL_Event e;
                    SDL_zero(e);
                    e.type = SDL_EVENT_KEY_DOWN;
                    e.key.scancode = typed[sk_frame - 100];
                    SDL_PushEvent(&e);
                }
            }
        }
        /* Exercise screenshot keys through the real event loop in a headless check. */
        if (getenv("F117_SHOT_AUTOTEST")) {
            static unsigned shot_frame;
            ++shot_frame;
            if (shot_frame >= 4 && shot_frame <= 8) {
                SDL_Event e; SDL_zero(e); e.type = SDL_EVENT_KEY_DOWN;
                e.key.scancode = shot_frame == 4 ? SDL_SCANCODE_P : shot_frame == 7 ? SDL_SCANCODE_C : SDL_SCANCODE_TAB;
                if (shot_frame == 4 || shot_frame == 7) e.key.mod = (SDL_Keymod)(SDL_KMOD_LCTRL | SDL_KMOD_LALT);
                e.key.repeat = shot_frame == 8;
                SDL_PushEvent(&e);
                if (shot_frame == 5) SDL_PushEvent(&e);  /* two taps before the next presentation */
            }
            if (shot_frame == 10) { SDL_Event e; SDL_zero(e); e.type = SDL_EVENT_QUIT; SDL_PushEvent(&e); }
        }
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            switch (ev.type) {
            case SDL_EVENT_QUIT: running = 0; break;
            case SDL_EVENT_JOYSTICK_ADDED: dev_open(ev.jdevice.which); break;
            case SDL_EVENT_JOYSTICK_REMOVED: dev_close(ev.jdevice.which); break;
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN: case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
                if (ev.type == SDL_EVENT_JOYSTICK_BUTTON_DOWN) {         /* a gamepad's press arrives as both events: the gamepad one counts */
                    const int d = dev_index(ev.jbutton.which);
                    if (d >= 0 && g_dev[d].pad) break;
                }
                if (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && couch_button(&g_set, ev.gbutton.button, live, settings_path[0] != 0 && tex_menu != NULL,
                                                                ref_open, ref_wait))
                    break;
                if (ref_open && ref_wait && dev_index(ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ? ev.gbutton.which : ev.jbutton.which) == 0 &&
                           g_dev[0].pad) {                          /* the Keys tab: the first gamepad's button for this row's game key (others: bind_detect) */
                    const int button = ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ? ev.gbutton.button : ev.jbutton.button;
                    int n; const keyref_row *rows = keyref_rows(ref_page, &n);
                    const char *def = ref_cursor >= 0 && ref_cursor < n ? keyref_row_default(&rows[ref_cursor]) : NULL;
                    if (def && button >= 0 && button <= 31 && !strncmp(def, "Shift+", 6)) {   /* a key with Shift: as a gamepad control (joy-keys) */
                        jm_source src; memset(&src, 0, sizeof src); src.kind = JM_PAD_BUTTON; src.index = button; src.ordinal = 1;
                        if (joymap_set_key(&g_jm, &src, def)) joy_save_lists(settings_path);
                    } else if (def && button >= 0 && button <= 31) { padkeys_set(button, SDL_GetScancodeFromName(def)); padkeys_save(settings_path); }
                    ref_wait = 0;
                }
                break;
            case SDL_EVENT_GAMEPAD_AXIS_MOTION: couch_trigger(ev.gaxis.axis, ev.gaxis.value); break;
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
            case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
                display_logged = 0;
                break;
            case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP: {
                const int down = ev.type == SDL_EVENT_KEY_DOWN;
                const SDL_Keymod mod = ev.key.mod;
                const int man_open = manualview_is_open();
                if (down) g_menu_pad = host_key_is(ev.key.raw, HOST_KEY_PAD);
                /* Screenshots precede replay dispatch so both shortcuts work there too. */
                if ((ev.key.scancode == SDL_SCANCODE_TAB && !g_set.open && !ref_open && !man_open &&
                     !(mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT))) ||
                    (ev.key.scancode == SDL_SCANCODE_C && (mod & SDL_KMOD_CTRL) && (mod & SDL_KMOD_ALT))) {
                    if (down && !ev.key.repeat) ++g_shot_now;
                    break;
                }
                if (down && !live && !man_open) {           /* a replay: speed keys, and Ctrl+Alt+R to start it again */
                    const SDL_Scancode rs = ev.key.scancode;
                    int changed = 1;
                    if (jump_typing) {                                   /* G, then the second to go to, then Enter (Esc gives up) */
                        int digit = -1;
                        if (rs >= SDL_SCANCODE_1 && rs <= SDL_SCANCODE_9) digit = rs - SDL_SCANCODE_1 + 1;
                        else if (rs == SDL_SCANCODE_0 || rs == SDL_SCANCODE_KP_0) digit = 0;
                        else if (rs >= SDL_SCANCODE_KP_1 && rs <= SDL_SCANCODE_KP_9) digit = rs - SDL_SCANCODE_KP_1 + 1;
                        if (digit >= 0) { if (jump_secs < 100000) jump_secs = jump_secs * 10 + (unsigned)digit; }
                        else if (rs == SDL_SCANCODE_BACKSPACE) jump_secs /= 10;
                        else if (rs == SDL_SCANCODE_ESCAPE) jump_typing = 0;
                        else if (rs == SDL_SCANCODE_RETURN || rs == SDL_SCANCODE_KP_ENTER) {
                            jump_typing = 0;
                            const double now_s = (double)H.m.cpu.icount / (double)ips;
                            if ((double)jump_secs > now_s) {              /* on: flat out, muted, to there */
                                copy_ahead_drain();
                                seek_target = (uint64_t)jump_secs * ips;
                                fprintf(stderr, "replay seek to second %lu (clock %llu)\n", jump_secs, (unsigned long long)seek_target);
                            } else {                                      /* back: start again, flat out to there */
                                char secs[32];
                                snprintf(secs, sizeof secs, "%lu", jump_secs);
                                restart_game(orig_argv, "--seek", secs);
                                running = 0;
                            }
                        }
                        if (jump_typing) {
                            char title[96];
                            snprintf(title, sizeof title, "F-117A - replay: go to second %lu_   (Enter goes, Esc cancels)", jump_secs);
                            SDL_SetWindowTitle(win, title);
                        } else SDL_SetWindowTitle(win, "F-117A - replay");
                        break;
                    }
                    if (rs == SDL_SCANCODE_G && !(mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT))) { jump_typing = 1; jump_secs = 0; changed = 0; SDL_SetWindowTitle(win, "F-117A - replay: go to second _   (Enter goes, Esc cancels)"); }
                    else if (rs == SDL_SCANCODE_EQUALS || rs == SDL_SCANCODE_KP_PLUS) { if (replay_x4 < 64) replay_x4 *= 2; }
                    else if (rs == SDL_SCANCODE_MINUS || rs == SDL_SCANCODE_KP_MINUS) { if (replay_x4 > 1) replay_x4 /= 2; }
                    else if (rs == SDL_SCANCODE_0 || rs == SDL_SCANCODE_KP_0) replay_x4 = 4;
                    else if (rs == SDL_SCANCODE_RIGHTBRACKET) {          /* ] jumps 30 seconds on: flat out, muted */
                        copy_ahead_drain();
                        seek_target = H.m.cpu.icount + 30 * ips;
                        fprintf(stderr, "replay seek to clock %llu, wall %llu ms\n", (unsigned long long)seek_target, (unsigned long long)SDL_GetTicks());
                        changed = 0;
                    } else if (rs == SDL_SCANCODE_LEFTBRACKET) {         /* [ jumps 30 seconds back: start again, flat out to there */
                        const double now_s = (double)H.m.cpu.icount / (double)ips;
                        char secs[32];
                        snprintf(secs, sizeof secs, "%.2f", now_s > 30 ? now_s - 30 : 0.0);
                        restart_game(orig_argv, "--seek", secs);
                        running = 0;
                        changed = 0;
                    }
                    else if (rs == SDL_SCANCODE_R && (mod & SDL_KMOD_CTRL) && (mod & SDL_KMOD_ALT)) {
                        restart_game(orig_argv, NULL, NULL);
                        running = 0;
                        changed = 0;
                    } else changed = 0;
                    if (changed) {
                        char title[96];
                        snprintf(title, sizeof title, "F-117A - replay at %gx   (+ faster, - slower, 0 normal, Ctrl+Alt+R again)", replay_x4 / 4.0);
                        SDL_SetWindowTitle(win, title);
                        fprintf(stderr, "replay speed %gx at clock %llu, wall %llu ms\n", replay_x4 / 4.0, (unsigned long long)H.m.cpu.icount, (unsigned long long)(SDL_GetTicks()));
                        break;
                    }
                }
                if (down && ev.key.scancode == SDL_SCANCODE_RETURN && (mod & SDL_KMOD_ALT) && !(mod & SDL_KMOD_CTRL)) {
                    fullscreen = !fullscreen;
                    SDL_SetWindowFullscreen(win, fullscreen);
                    break;
                }
                if (down && (ev.key.scancode == SDL_SCANCODE_ESCAPE || ev.key.scancode == SDL_SCANCODE_GRAVE) && (g_set.open || ref_open || man_open) && !host_key_is(ev.key.raw, HOST_KEY_ALONE)) esc_swallow = 1;   /* an Esc the menu takes is not the game's */
                if (!down && (ev.key.scancode == SDL_SCANCODE_ESCAPE || ev.key.scancode == SDL_SCANCODE_GRAVE) && esc_swallow) { esc_swallow = 0; break; }   /* the key-up of the Esc that opened or closed the menu */
                if (down && ev.key.scancode == SDL_SCANCODE_GRAVE && (man_open || (tabs_on && (g_set.open || ref_open))) && !(mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT))) {
                    SDL_Event back; SDL_zero(back); back.type = SDL_EVENT_KEY_DOWN; back.key.scancode = SDL_SCANCODE_ESCAPE;   /* the ` key closes the menu as Esc does (one level back) */
                    back.key.raw = HOST_KEY_ALONE | (host_key_is(ev.key.raw, HOST_KEY_PAD) ? HOST_KEY_PAD : 0);
                    SDL_PushEvent(&back);
                    break;
                }
                /* The ` (tilde) key opens the menu, in a mission and in the front-end screens alike. Esc is NOT taken while the menu is closed: the game uses it (it cancels the flight's
                 * Alt+Q quit dialog, tested with the quit route: Alt+Q, Esc, Y does not exit), PLAYER skips its title animation with it and
                 * START's text entry cancels on it. In the menu itself Esc closes or backs out, as before. */
                if (down && ev.key.scancode == SDL_SCANCODE_GRAVE && menu_live && settings_path[0] && !g_set.open && !ref_open && !man_open && tex_menu && !(mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT))) {
                    tabs_on = 1; switch_to_settings = 1; esc_swallow = 1;                   /* ` in flight: the menu, on its Settings tab */
                }
                if (down && tabs_on && ev.key.scancode == SDL_SCANCODE_TAB && !ev.key.repeat && !(man_open && g_set.open)) {      /* Tab: the next tab, Shift+Tab the one before (not from inside a list or a question) */
                    const int from = g_set.open ? 0 : ref_open ? 1 : man_open ? 2 : -1;
                    if (from > 0 || (from == 0 && !g_set.picker && !g_set.flight_picker && !g_set.text_picker && !g_set.sm.open && !g_set.bind_target)) {
                        const int to = couch_tab_to(from, mod & SDL_KMOD_SHIFT ? -1 : 1, KEYREF_TABS);
                        if (from == 0) {                                                   /* Settings waits as it is, unsaved changes and all */
                            g_set.open = 0; set_parked = 1; g_set.restart_armed = 0;
                            SDL_StopTextInput(win);
                            if (menu_paused) { paused_ns += SDL_GetTicksNS() - pause_began; paused = 0; menu_paused = 0; }
                        } else if (from == 1) {
                            ref_open = 0; ref_wait = 0;
                            if (ref_paused) { paused_ns += SDL_GetTicksNS() - pause_began; paused = 0; ref_paused = 0; }
                        } else {
                            manualview_close();
                            if (man_paused) { paused_ns += SDL_GetTicksNS() - pause_began; paused = 0; man_paused = 0; }
                        }
                        if (to == 0) switch_to_settings = 1;
                        else if (to == 1) {
                            ref_open = 1; ref_page = 0; ref_cursor = keyref_first(0); ref_wait = 0;
                            if (!paused) { paused = 1; pause_began = SDL_GetTicksNS(); ref_paused = 1; }
                        } else {
                            manualview_open(g_manual_file, data);
                            if (!paused) { paused = 1; pause_began = SDL_GetTicksNS(); man_paused = 1; }
                        }
                    }
                    if (!switch_to_settings) break;
                }
                if ((down && (mod & SDL_KMOD_CTRL) && (mod & SDL_KMOD_ALT) && ev.key.scancode == SDL_SCANCODE_S &&
                    menu_live && settings_path[0] && !g_set.open && !ref_open && !man_open && tex_menu) ||
                    (switch_to_settings && menu_live && settings_path[0] && !g_set.open && !ref_open && !manualview_is_open() && tex_menu)) {      /* not man_open: Tab has just closed it */
                    switch_to_settings = 0;
                    if (set_parked) {                                      /* back from another tab: as it was left */
                        set_parked = 0; g_set.open = 1;
                        SDL_StartTextInput(win);
                        if (!paused) { paused = 1; pause_began = SDL_GetTicksNS(); menu_paused = 1; }
                        break;
                    }
                    char *text = config_read_file(settings_path);          /* NULL if the file is not there yet */
                    settings_load(&g_set, text);
                    free(text);
                    settings_open(&g_set);
                    if(data_option)settings_mark_folder_saved(&g_set,"data",data);
                    if(mt32_roms)settings_mark_folder_saved(&g_set,"mt32-roms",mt32_roms);
                    if(mac_sounds_path)settings_mark_folder_saved(&g_set,"mac-sounds",mac_sounds_path);
                    if(g_pictures_dir[0] && !g_shot_legacy)settings_mark_folder_saved(&g_set,"screenshots",g_pictures_dir);
                    SDL_StartTextInput(win);                              /* for the Folders screen; the other screens ignore typed text */
                    settings_set_live(&g_set, "fullscreen", fullscreen ? 1 : 0);
                    {   /* the menu shows what is running: options given on the command line (a .bat) are not in the file, so mark them */
                        char b[40];
                        for (int cat = 0; cat < SP_KINDS; ++cat) {
                            snprintf(b, sizeof b, "%d", g_levels[cat]);
                            settings_mark_saved(&g_set, volume_keys[cat], b);
                            settings_set_live(&g_set, volume_keys[cat], g_levels[cat]);
                        }
                        for (int k = SP_MAC; k <= SP_SPEAKER; ++k) {
                            snprintf(b, sizeof b, "%d", g_source_volume[k]);
                            settings_mark_saved(&g_set, source_keys[k], b);
                            settings_set_live(&g_set, source_keys[k], g_source_volume[k]);
                        }
                        settings_mark_saved(&g_set, "presentation", g_remaster ? "remastered" : "original");
                        settings_mark_saved(&g_set,"fixes",fix_choice);
                        settings_mark_saved(&g_set, "terrain-masking", fixes_is_on("TERRAIN") ? "realistic" : "original");
                        if (g_era_pc) settings_mark_saved(&g_set, "era-pc", g_era_pc);
                        if (g_replay == 2 || g_remaster) {
                            snprintf(b, sizeof b, "%d", g_scale);
                            settings_mark_saved(&g_set, "present-scale", g_scale > 0 && !g_fit_scale ? b : "auto");   /* auto running at 9 is still auto */
                        }
                        if (g_setup_sound) settings_mark_saved(&g_set, "sound", g_setup_sound == '1' ? "speaker" : g_setup_sound == '2' ? "adlib" : "roland");
                        g_set.preserve_sound=g_setup_sound!=0;
                        settings_mark_saved(&g_set,"speaker",speaker_model ? "pwm" : "realsound");
                        settings_mark_saved(&g_set,"adlib-speech",speech_dac == 2 ? "dac-levels" : speech_dac ? "dac" : "opl");
                        settings_mark_saved(&g_set,"opl",opl_backend==AUDIO_OPL_NUKED ? "nuked" : "dbopl");
                        settings_mark_saved(&g_set,"music-source",g_source[SP_MUSIC]==SP_NONE ? "default" : g_source[SP_MUSIC]==SP_MAC ? "mac" : "dos");
                        settings_mark_saved(&g_set,"sound-source",g_source[SP_SOUND]==SP_NONE ? "default" : g_source[SP_SOUND]==SP_MAC ? "mac" : "dos");
                        settings_mark_saved(&g_set,"roland",mt32_control ? "munt" : midi_dev!=-2 ? ROLAND_PORT_NAME : "off");
                        snprintf(b,sizeof b,"%u",sim_hz);settings_mark_saved(&g_set,"sim-hz",b);
                        settings_mark_saved(&g_set,"colourblind",g_colourblind==1 ? "protanopia" : g_colourblind==2 ? "deuteranopia" : g_colourblind==3 ? "tritanopia" : "off");
                        settings_mark_saved(&g_set,"present-age",g_age ? "extrapolate" : "interp");
                        settings_mark_saved(&g_set,"timing",getenv("F117R_TIMING") && !strcmp(getenv("F117R_TIMING"),"386") ? "386" : "dosbox");
                        snprintf(b,sizeof b,"%d",g_line_width);settings_mark_saved(&g_set,"present-line-width",g_line_width ? b : "auto");
                        snprintf(b,sizeof b,"%d",scale);settings_mark_saved(&g_set,"scale",b);
                        settings_mark_saved(&g_set, "crt", g_crt ? "yes" : "no");
                        settings_set_live(&g_set, "crt", g_crt ? 1 : 0);
                        snprintf(b, sizeof b, "%d", g_crt_scanlines);
                        settings_mark_saved(&g_set, "crt-scanlines", b);
                        settings_set_live(&g_set, "crt-scanlines", g_crt_scanlines / 25);
                        snprintf(b, sizeof b, "%d", g_crt_lines);
                        settings_mark_saved(&g_set, "crt-lines", b);
                        settings_set_live(&g_set, "crt-lines", g_crt_lines == 240 ? 1 : g_crt_lines == 400 ? 2 : g_crt_lines == 480 ? 3 : 0);
                        settings_mark_saved(&g_set, "crt-beam", g_crt_beam == 0 ? "sharp" : g_crt_beam == 2 ? "bloom" : "soft");
                        settings_set_live(&g_set, "crt-beam", g_crt_beam);
                        settings_mark_saved(&g_set, "crt-mask", g_crt_mask ? "yes" : "no");
                        settings_set_live(&g_set, "crt-mask", g_crt_mask ? 1 : 0);
                        settings_mark_saved(&g_set, "crt-mask-type", g_crt_mask_type == 2 ? "slot" : g_crt_mask_type == 3 ? "shadow" : "aperture");
                        settings_set_live(&g_set, "crt-mask-type", g_crt_mask_type >= 1 && g_crt_mask_type <= 3 ? g_crt_mask_type - 1 : 0);
                        snprintf(b, sizeof b, "%d", g_crt_brightness);
                        settings_mark_saved(&g_set, "crt-brightness", b);
                        settings_set_live(&g_set, "crt-brightness", (g_crt_brightness - 100) / 15);
                        settings_mark_saved(&g_set, "crt-glow", g_crt_glow ? "yes" : "no");
                        settings_set_live(&g_set, "crt-glow", g_crt_glow ? 1 : 0);
                        settings_mark_saved(&g_set, "crt-curve", g_crt_curve == 1 ? "subtle" : g_crt_curve == 2 ? "medium" : "off");
                        settings_set_live(&g_set, "crt-curve", g_crt_curve);
                        settings_mark_saved(&g_set, "subtitles", g_subtitles ? "yes" : "no");
                        settings_mark_saved(&g_set, "subtitle-size", g_sub_normal ? "normal" : "auto");
                        settings_set_live(&g_set, "subtitle-size", g_sub_normal);
                        settings_mark_saved(&g_set, "subtitle-position", g_sub_top ? "top" : "bottom");
                        settings_set_live(&g_set, "subtitle-position", g_sub_top);
                        settings_mark_saved(&g_set, "screenshot-note", g_shot_note_on ? "yes" : "no");
                        settings_mark_saved(&g_set, "mac-only-sounds", g_mac_only ? "yes" : "no");
                        settings_set_live(&g_set, "mac-only-sounds", g_mac_only);
                        settings_mark_saved(&g_set, "mac-engine", g_mac_engine ? "yes" : "no");
                        settings_set_live(&g_set, "mac-engine", g_mac_engine);
                        settings_set_live(&g_set, "screenshot-note", g_shot_note_on);
                        settings_mark_saved(&g_set, "high-refresh", g_refresh_opt == REFRESH_ON ? "on" : g_refresh_opt == REFRESH_AUTO ? "auto" : "off");
                        settings_mark_saved(&g_set, "vsync", g_vsync_opt ? "yes" : "no");
                        settings_mark_saved(&g_set, "low-latency", g_low_latency_opt ? "yes" : "no");
                        settings_set_live(&g_set, "low-latency", g_low_latency_opt);
                        settings_mark_saved(&g_set, "screen-shake", g_screen_shake ? "yes" : "no");
                        settings_set_live(&g_set, "screen-shake", g_screen_shake);
                        settings_mark_saved(&g_set, "no-aspect", g_aspect_on ? "no" : "yes");
                        settings_mark_saved(&g_set, "adlib-effects", g_adlib_effects > 0 ? "yes" : "no");
                        snprintf(b, sizeof b, "%llu", (unsigned long long)ips);
                        settings_mark_saved(&g_set, "ips", b);
                        snprintf(b, sizeof b, "%d", g_pad.deadzone);
                        settings_mark_saved(&g_set, "pad-deadzone", b);
                        snprintf(b, sizeof b, "%d", g_pad.fire1);
                        settings_mark_saved(&g_set, "pad-fire1", b);
                        snprintf(b, sizeof b, "%d", g_pad.fire2);
                        settings_mark_saved(&g_set, "pad-fire2", b);
                        settings_mark_saved(&g_set, "pad-invert-x", g_pad.invert_x ? "yes" : "no");
                        settings_mark_saved(&g_set, "pad-invert-y", g_pad.invert_y ? "yes" : "no");
                        settings_mark_saved(&g_set, "engine", H.m.engine == ENGINE_INTERP ? "interp" : "recomp");
                        settings_mark_saved(&g_set, "draw-distance", g_draw_choice);
                        settings_mark_saved(&g_set, "dot-distance", g_dot_choice);
                        settings_mark_saved(&g_set, "pick-order", g_pick_choice);
                        settings_mark_saved(&g_set, "remaster-view", g_view_choice);
                        settings_mark_saved(&g_set, "extended-cockpit", g_ext_cockpit ? "yes" : "no");
                        settings_set_live(&g_set, "extended-cockpit", g_ext_cockpit);
                        settings_mark_saved(&g_set, "mac-palette", mac_palette_enabled() ? "yes" : "no");
                        settings_set_live(&g_set, "mac-palette", mac_palette_enabled());
                        settings_mark_saved(&g_set, "mac-graphics", maclook_wanted() ? "yes" : "no");
                        settings_set_live(&g_set, "mac-graphics", maclook_wanted());
                        settings_set_mac_files(&g_set, maclook_available());
                        if (mac_files_path) settings_mark_folder_saved(&g_set, "mac-graphics-files", mac_files_path);
                        settings_mark_saved(&g_set, "model-detail", g_detail_choice);
                        settings_mark_saved(&g_set, "far-light-size", g_far_light_choice);
                        settings_mark_saved(&g_set, "map-marker-size", g_marker_size_choice);
                        settings_mark_saved(&g_set, "map-marker-angle", g_marker_angle_choice);
                        settings_mark_saved(&g_set, "map-marker-outline", g_marker_outline_choice);
                        settings_mark_saved(&g_set, "map-marker-outline-colour", g_marker_outline_colour_choice);
                        settings_mark_saved(&g_set, "map-marker", g_marker_choice);
                    }
                    fill_fix_picker(&g_set);
                    fill_flight_list(&g_set, save);
                    if (!paused) { paused = 1; pause_began = SDL_GetTicksNS(); menu_paused = 1; }
                    break;
                }
                if (down && (mod & SDL_KMOD_CTRL) && (mod & SDL_KMOD_ALT) && ev.key.scancode == SDL_SCANCODE_K &&
                    live && !g_set.open && !man_open && tex_menu) {              /* the on-screen key reference */
                    ref_open = !ref_open;
                    ref_page = 0; ref_cursor = keyref_first(0); ref_wait = 0;
                    if (ref_open && !paused) { paused = 1; pause_began = SDL_GetTicksNS(); ref_paused = 1; }
                    else if (!ref_open && ref_paused) { paused_ns += SDL_GetTicksNS() - pause_began; paused = 0; ref_paused = 0; }
                    if (!set_parked || ref_open) break;
                }
                if (man_open) {                                     /* the manual has the keyboard; over the settings, Tab and Esc go back to them */
                    if (down && (ev.key.scancode == SDL_SCANCODE_TAB ? g_set.open && !ev.key.repeat : manualview_key(&ev.key))) {
                        manualview_close();
                        if (man_paused) { paused_ns += SDL_GetTicksNS() - pause_began; paused = 0; man_paused = 0; }
                    }
                    if (!set_parked || manualview_is_open()) break;
                }
                if (ref_open) {                                     /* the reference has the keyboard: the Keys tab, which also remaps */
                    if (down) {
                        const SDL_Scancode sc = ev.key.scancode;
                        int n; const keyref_row *rows = keyref_rows(ref_page, &n);
                        const keyref_row *row = ref_cursor >= 0 && ref_cursor < n ? &rows[ref_cursor] : NULL;
                        const char *def = keyref_row_default(row);
                        if (ref_wait) {                             /* waiting for the key to give this row */
                            if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_GRAVE) ref_wait = 0;
                            else if (def && strncmp(def, "Shift+", 6) && (pc_scancode(sc) || sc == SDL_SCANCODE_PAUSE) && !ev.key.repeat) {   /* a Shift row takes controls only */
                                const SDL_Scancode game = SDL_GetScancodeFromName(def);
                                char *before = remap_export();
                                if (before && remap_assign(sc, game) && save_remaps(settings_path)) snprintf(g_set.note, sizeof g_set.note, "Key binding saved");
                                else { if (before) { remap_clear(); remap_add(before); } snprintf(g_set.note, sizeof g_set.note, "Could not save key binding"); }
                                free(before);
                                ref_wait = 0;
                            }
                        } else if (sc == SDL_SCANCODE_RIGHT && ref_page + 1 < KEYREF_PAGES) { ref_page++; ref_cursor = keyref_first(ref_page); }
                        else if (sc == SDL_SCANCODE_LEFT && ref_page > 0) { ref_page--; ref_cursor = keyref_first(ref_page); }
                        else if (sc == SDL_SCANCODE_UP) ref_cursor = keyref_step(ref_page, ref_cursor < 0 ? n : ref_cursor, -1);
                        else if (sc == SDL_SCANCODE_DOWN) ref_cursor = keyref_step(ref_page, ref_cursor < 0 ? -1 : ref_cursor, 1);
                        else if ((sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER) && def) ref_wait = 1;
                        else if (sc == SDL_SCANCODE_BACKSPACE && def) {          /* this row's default key again */
                            const SDL_Scancode game = SDL_GetScancodeFromName(def);
                            if (game != SDL_SCANCODE_UNKNOWN) {
                                char *before = remap_export();
                                if (before && remap_assign(game, game) && save_remaps(settings_path)) snprintf(g_set.note, sizeof g_set.note, "Key binding saved");
                                else { if (before) { remap_clear(); remap_add(before); } snprintf(g_set.note, sizeof g_set.note, "Could not save key binding"); }
                                free(before);
                            }
                            const SDL_Scancode pad_key = game;                      /* and no controller button sends it */
                            int kept = 0;
                            for (int j = 0; j < g_npadkeys; j++) if (g_padkeys[j].key != pad_key) g_padkeys[kept++] = g_padkeys[j];
                            if (kept != g_npadkeys) { g_npadkeys = kept; padkeys_save(settings_path); }
                            if (joymap_clear_key(&g_jm, def)) joy_save_lists(settings_path);   /* nor any joystick control */
                        } else if (sc == SDL_SCANCODE_ESCAPE) {
                            ref_open = 0;
                            if (ref_paused) { paused_ns += SDL_GetTicksNS() - pause_began; paused = 0; ref_paused = 0; }
                        }
                    }
                    if (!set_parked || ref_open) break;
                }
                if (set_parked && !ref_open && !manualview_is_open()) {      /* the menu closed from another tab: Settings' unsaved changes go, as when it is closed itself */
                    set_parked = 0; g_set.open = 1; g_set.page = SETTINGS_MAIN;
                    ev.key.scancode = SDL_SCANCODE_ESCAPE;
                }
                if (g_set.open) {                           /* the menu has the keyboard */
                    if (down) {
                        if (g_set.bind_target && g_set.bind_stage == 2) {   /* Control as a key: this is the key */
                            const SDL_Scancode bsc = ev.key.scancode;
                            const char *name = SDL_GetScancodeName(bsc);
                            if (bsc == SDL_SCANCODE_ESCAPE) g_set.note[0] = 0;
                            else if (name && *name && joymap_set_key(&g_jm, &g_bind_src, name)) {
                                joy_save_lists(settings_path);
                                char desc[96];
                                jm_source_describe(&g_bind_src, desc, sizeof desc);
                                snprintf(g_set.note, sizeof g_set.note, "%.40s: %.20s", desc, name);
                            } else snprintf(g_set.note, sizeof g_set.note, "Could not bind that key");
                            g_set.bind_target = 0; g_set.bind_stage = 0;
                            break;
                        }
                        const SDL_Scancode sc = ev.key.scancode;
                        const int k = sc == SDL_SCANCODE_UP ? SKEY_UP : sc == SDL_SCANCODE_DOWN ? SKEY_DOWN :
                                      sc == SDL_SCANCODE_LEFT ? SKEY_LEFT : sc == SDL_SCANCODE_RIGHT ? SKEY_RIGHT :
                                      sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER ? SKEY_ENTER :
                                      sc == SDL_SCANCODE_ESCAPE ? SKEY_ESC : sc == SDL_SCANCODE_BACKSPACE ? SKEY_BACKSPACE :
                                      sc == SDL_SCANCODE_PAGEUP ? SKEY_PAGEUP : sc == SDL_SCANCODE_PAGEDOWN ? SKEY_PAGEDOWN :
                                      sc == SDL_SCANCODE_HOME ? SKEY_HOME : sc == SDL_SCANCODE_END ? SKEY_END : -1;
                        if (sc == SDL_SCANCODE_V && (mod & SDL_KMOD_CTRL) && g_set.text_picker && g_set.text_edit >= 0) {   /* a paste into the folder being typed */
                            char *clip = SDL_GetClipboardText();
                            if (clip) { settings_text_input(&g_set, clip); SDL_free(clip); }
                        } else if (k >= 0) settings_key_event(&g_set, (settings_key)k);
                        if (g_set.manual_now) { g_set.manual_now = 0; manualview_open(g_manual_file, data); }      /* Game manual...: over the menu, which keeps the pause */
                        if (g_set.picks_changed && !g_set.picker) { g_set.picks_changed = 0; write_custom_fixes(&g_set, settings_path); }
                        if (g_set.changed_live) {
                            g_set.changed_live = 0;
                            int count;
                            const setting_def *defs = settings_defs(&count);
                            for (int j = 0; j < count; ++j) {
                                if (!strcmp(defs[j].key, "master-volume")) {
                                    g_master_volume = g_set.value[j];
                                    if (stream) SDL_SetAudioStreamGain(stream, (float)g_master_volume / 100.0f);
                                }
                                for (int cat = 0; cat < SP_KINDS; ++cat)
                                    if (!strcmp(defs[j].key, volume_keys[cat])) g_levels[cat] = g_set.value[j];
                                for (int k = SP_MAC; k <= SP_SPEAKER; ++k)
                                    if (!strcmp(defs[j].key, source_keys[k])) g_source_volume[k] = g_set.value[j];
                            }
                            midi_levels_update(&H.parts, midi_level(SP_MUSIC), midi_level(SP_SOUND), midi_output, NULL);
                            apply_volumes();
                            copy_ahead_drain();   /* (a live setting can change what the copy reads) */
                            int n; const setting_def *d = settings_defs(&n);
                            for (int i = 0; i < n; i++) {
                                if (!strcmp(d[i].key, "pick-order")) { rerun_set_pick_order(!strcmp(settings_value(&g_set, i), "fast")); g_pick_choice = d[i].choices[g_set.value[i]]; }
                                if (!strcmp(d[i].key, "remaster-view")) g_view_choice = d[i].choices[g_set.value[i]];
                                if (!strcmp(d[i].key, "extended-cockpit")) { g_ext_cockpit = !strcmp(settings_value(&g_set, i), "yes"); ext_cockpit_apply(); }
                                if (!strcmp(d[i].key, "mac-palette")) mac_palette_enable(!strcmp(settings_value(&g_set, i), "yes"));
                                if (!strcmp(d[i].key, "mac-graphics")) mac_graphics_set(!strcmp(settings_value(&g_set, i), "yes"));
                                if (!strcmp(d[i].key, "model-detail")) { g_detail_choice = d[i].choices[g_set.value[i]]; remaster_scene_set_full_detail(!strcmp(g_detail_choice, "full")); }
                                if (!strcmp(d[i].key, "far-light-size")) { g_far_light_choice = d[i].choices[g_set.value[i]]; remaster_live_set_far_light_size(!strcmp(g_far_light_choice, "perspective")); }
                                if (!strcmp(d[i].key, "map-marker-size")) { g_marker_size_choice = d[i].choices[g_set.value[i]]; hud_overlay_map_marker_size(atoi(settings_value(&g_set, i))); }
                                if (!strcmp(d[i].key, "map-marker")) { g_marker_choice = d[i].choices[g_set.value[i]]; hud_overlay_map_triangle(g_remaster && strcmp(g_marker_choice, "original")); }
                                if (!strcmp(d[i].key, "map-marker-outline")) { g_marker_outline_choice = d[i].choices[g_set.value[i]]; hud_overlay_map_marker_outline(atof(settings_value(&g_set, i))); }
                                if (!strcmp(d[i].key, "map-marker-outline-colour")) { uint32_t rgb; if (parse_rgb_hex(settings_value(&g_set, i), &rgb)) { g_marker_outline_colour_choice = settings_value(&g_set, i); hud_overlay_map_marker_outline_colour(rgb); } }
                                if (!strcmp(d[i].key, "map-marker-angle")) { g_marker_angle_choice = d[i].choices[g_set.value[i]]; hud_overlay_map_marker_angle(atoi(settings_value(&g_set, i))); }
                                if (!strcmp(d[i].key, "dot-distance")) { remaster_live_set_dot_levels(dot_levels(settings_value(&g_set, i))); g_dot_choice = d[i].choices[g_set.value[i]]; }
                                if (!strcmp(d[i].key, "draw-distance")) { rerun_set_distance(draw_distance_units(settings_value(&g_set, i))); g_draw_choice = d[i].choices[g_set.value[i]];
                                                                                 if (nocard_due(1) != NOCARD_NOTHING) g_nocard = NOCARD_KEEP; }     /* chosen here without a graphics card: it stands */
                                if (!strcmp(d[i].key, "fullscreen")) {
                                    fullscreen = !strcmp(settings_value(&g_set, i), "yes");
                                    SDL_SetWindowFullscreen(win, fullscreen);
                                }
                                if (!strcmp(d[i].key, "crt")) g_crt = !strcmp(settings_value(&g_set, i), "yes");
                                if (!strcmp(d[i].key, "crt-scanlines")) g_crt_scanlines = atoi(settings_value(&g_set, i));
                                if (!strcmp(d[i].key, "crt-lines")) g_crt_lines = atoi(settings_value(&g_set, i));
                                if (!strcmp(d[i].key, "crt-beam")) {
                                    const char *bv = settings_value(&g_set, i);
                                    g_crt_beam = !strcmp(bv, "sharp") ? 0 : !strcmp(bv, "bloom") ? 2 : 1;
                                }
                                if (!strcmp(d[i].key, "crt-mask")) g_crt_mask = !strcmp(settings_value(&g_set, i), "yes");
                                if (!strcmp(d[i].key, "crt-mask-type")) {
                                    const char *mv = settings_value(&g_set, i);
                                    g_crt_mask_type = !strcmp(mv, "slot") ? 2 : !strcmp(mv, "shadow") ? 3 : 1;
                                }
                                if (!strcmp(d[i].key, "crt-brightness")) g_crt_brightness = atoi(settings_value(&g_set, i));
                                if (!strcmp(d[i].key, "crt-glow")) g_crt_glow = !strcmp(settings_value(&g_set, i), "yes");
                                if (!strcmp(d[i].key, "subtitle-size")) g_sub_normal = !strcmp(settings_value(&g_set, i), "normal");
                                if (!strcmp(d[i].key, "subtitle-position")) g_sub_top = !strcmp(settings_value(&g_set, i), "top");
                                if (!strcmp(d[i].key, "screenshot-note")) g_shot_note_on = !strcmp(settings_value(&g_set, i), "yes");
                                if (!strcmp(d[i].key, "mac-only-sounds")) g_mac_only = !strcmp(settings_value(&g_set, i), "yes");
                                if (!strcmp(d[i].key, "mac-engine")) {
                                    g_mac_engine = !strcmp(settings_value(&g_set, i), "yes");
                                    if (!g_mac_engine && g_mac) macsound_stop_resource(g_mac, 500);   /* the DOS engine comes back at its next start (24) */
                                }
                                if (!strcmp(d[i].key, "low-latency")) {
                                    g_low_latency_opt = !strcmp(settings_value(&g_set, i), "yes");
                                    const char *ov = getenv("F117_OVERLAP_COPY");
                                    g_pwx.overlap_copy = g_pwx.rotate_buffers && (ov ? atoi(ov) != 0 : g_low_latency_opt);
                                }
                                if (!strcmp(d[i].key, "screen-shake")) g_screen_shake = !strcmp(settings_value(&g_set, i), "yes");
                                if (!strcmp(d[i].key, "crt-curve")) {
                                    const char *cv = settings_value(&g_set, i);
                                    g_crt_curve = !strcmp(cv, "subtle") ? 1 : !strcmp(cv, "medium") ? 2 : 0;
                                }
                            }
                        }
                        if (!g_set.open) {
                            SDL_StopTextInput(win);
                            if (menu_paused) { paused_ns += SDL_GetTicksNS() - pause_began; paused = 0; menu_paused = 0; }
                            if (g_set.watch_now) { restart_game(orig_argv, "--watch", g_set.watch_name[0] ? g_set.watch_name : "latest"); running = 0; }
                            if (g_set.quit_now) { g_set.quit_now = 0; running = 0; }   /* Quit OpenNighthawk (couch.h) */
                            if (g_set.restart_now) {                                    /* Restart the game: as it was started, so with its intro */
                                g_set.restart_now = 0;
                                if (restart_game(orig_argv, NULL, NULL)) running = 0;
                                else SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "F-117A", "The game could not restart.", win);
                            }
                            if (g_set.saved_now) {
                                const int restart = g_set.want_restart;
                                int bindings_ok=1;
                                if(!g_set.reset_all) {bindings_ok=save_remaps(settings_path);if(bindings_ok)padkeys_save(settings_path);}
                                char *text = config_read_file(settings_path);
                                char *out = bindings_ok ? settings_apply(&g_set, text) : NULL;
                                FILE *f = out ? fopen(settings_path, "wb") : NULL;
                                int wrote=0;
                                if (f) {wrote=fputs(out,f)>=0;if(fclose(f))wrote=0;}
                                if (!wrote) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "F-117A", "Could not write f117a.ini", win);
                                free(text);
                                free(out);
                                if(wrote && g_set.reset_all) {remap_clear();g_npadkeys=0;}
                                else if(wrote && g_nocard==NOCARD_KEEP && !g_gpu && draw_distance_units(g_draw_choice)>draw_distance_units(NOCARD_DISTANCE)) joy_save(settings_path,"no-card-shorten","no");
                                int again = 0;
                                if (wrote && restart) {                                 /* the game waits meanwhile, and its clock with it */
                                    const uint64_t asked = SDL_GetTicksNS();
                                    copy_ahead_drain();
                                    again = restart_wanted(win, ren, tex_menu, aspect, H.m.cpu.icount + (uint64_t)((double)paused_ns * (double)ips / 1e9), ips / 100);
                                    if (!paused) paused_ns += SDL_GetTicksNS() - asked;   /* (paused by hand: that pause counts it) */
                                    if (again < 0) running = 0;
                                }
                                if (again > 0) {
                                    char **next=settings_restart_args(&g_set,orig_argv,settings_path);
                                    if(next && restart_game(next,NULL,NULL))running=0;
                                    else SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"F-117A","Settings saved, but the game could not restart.",win);
                                    free(next);
                                }
                            }
                        }
                    }
                    break;
                }
                if (down && (mod & SDL_KMOD_CTRL) && (mod & SDL_KMOD_ALT)) {
                    if (ev.key.scancode == SDL_SCANCODE_F12) { running = 0; break; }
                    if (ev.key.scancode == SDL_SCANCODE_P) {
                        paused = !paused;
                        if (paused) pause_began = SDL_GetTicksNS();
                        else paused_ns += SDL_GetTicksNS() - pause_began;
                        break;
                    }
                }
                if (live) {
                    const SDL_Scancode gk = remap_apply(ev.key.scancode);
                    int bit = 0;
                    switch (gk) {
                    case SDL_SCANCODE_LEFT: case SDL_SCANCODE_KP_4: bit = 1; break;
                    case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_KP_6: bit = 2; break;
                    case SDL_SCANCODE_UP: case SDL_SCANCODE_KP_8: bit = 4; break;
                    case SDL_SCANCODE_DOWN: case SDL_SCANCODE_KP_2: bit = 8; break;
                    case SDL_SCANCODE_KP_7: bit = 1 | 4; break;
                    case SDL_SCANCODE_KP_9: bit = 2 | 4; break;
                    case SDL_SCANCODE_KP_1: bit = 1 | 8; break;
                    case SDL_SCANCODE_KP_3: bit = 2 | 8; break;
                    default: break;
                    }
                    if (bit) { if (down) g_keystick_held |= bit; else g_keystick_held &= ~bit; }   /* the diagonals hold two directions */
                    if (!paused) key_event(gk, down);                 /* repeats re-send the make code */
                }
                break;
            }
            case SDL_EVENT_TEXT_INPUT:                  /* typed text for the Folders screen */
                if (g_set.open && g_set.text_picker && g_set.text_edit >= 0) settings_text_input(&g_set, ev.text.text);
                break;
            case SDL_EVENT_MOUSE_WHEEL:
                if (manualview_is_open()) manualview_mouse(ren, &ev);
                break;
            case SDL_EVENT_MOUSE_MOTION: {
                if (manualview_is_open()) { manualview_mouse(ren, &ev); break; }
                if (!live) break;
                int gx, gy;
                window_to_guest(ren, aspect, ev.motion.x, ev.motion.y, &gx, &gy);
                machine_mouse(&H.m, gx, gy, mouse_buttons, (int)ev.motion.xrel, (int)ev.motion.yrel);
                g_mouse_dirty = 1; g_mouse_sent_x = gx * 2; g_mouse_sent_y = gy;
                break;
            }
            case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP: {
                if (manualview_is_open()) { manualview_mouse(ren, &ev); break; }
                if (!live) break;
                int bit = ev.button.button == SDL_BUTTON_LEFT ? 1 : ev.button.button == SDL_BUTTON_RIGHT ? 2 : 0;
                if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) mouse_buttons |= bit; else mouse_buttons &= ~bit;
                int gx, gy;
                window_to_guest(ren, aspect, ev.button.x, ev.button.y, &gx, &gy);
                machine_mouse(&H.m, gx, gy, mouse_buttons, 0, 0);
                g_mouse_dirty = 1; g_mouse_sent_x = gx * 2; g_mouse_sent_y = gy;
                break;
            }
            default: break;
            }
        }
        if (!running) break;
        if (g_set.open) shader_menu_service(ren, &g_set, settings_path);

        /* The analog stick on the game port: axes 0..255, buttons (controls.h: dead zone, inversion, fire buttons). */
        {
            const uint64_t now_ns = SDL_GetTicksNS();
            static uint64_t last_stick_ns;
            const double dt = last_stick_ns ? (double)(now_ns - last_stick_ns) / 1e9 : 0.0;
            last_stick_ns = now_ns;
            static int joy_replay = -1;
            if (joy_replay < 0) joy_replay = getenv("F117_JOY_IN_REPLAY") != NULL;
            const int feed = live || joy_replay;
            if (g_nvscript) {                                 /* the script's clock: the machine's, plus time spent paused (the menu) */
                const uint64_t paused_all = paused_ns + (paused ? now_ns - pause_began : 0);
                vjoy_run(H.m.cpu.icount + (uint64_t)((double)paused_all * (double)ips / 1e9));
            }
            bind_frame(&g_set, settings_path);
            if (ref_open && ref_wait && !g_set.open) {         /* the Keys tab: any joystick control for this row's game key */
                int nrows; const keyref_row *krows = keyref_rows(ref_page, &nrows);
                const char *def = ref_cursor >= 0 && ref_cursor < nrows ? keyref_row_default(&krows[ref_cursor]) : NULL;
                jm_source src;
                if (def && bind_detect(1, JM_CAPTURE_PRESS, 1, &src)) {
                    if (joymap_set_key(&g_jm, &src, def)) joy_save_lists(settings_path);
                    ref_wait = 0;
                }
            } else if (!(g_set.open && g_set.bind_target)) bind_detect(0, 0, 0, NULL);
            /* SETUP stays hidden only while our answers run (about 1.3 s of machine time); if it is still up after
             * 5 s something unexpected is on screen, so show it */
            if (g_setup_hide && H.m.cpu.icount - g_setup_icount > (uint64_t)(H.m.ips ? H.m.ips : 60000000u) * 5u) {
                g_setup_hide = 0;
                fprintf(stderr, "[setup] still running after 5 s: showing it\n");
            }
            hotas_tick(now_ns, feed && !paused && !g_set.open && !ref_open && !manualview_is_open());
            /* The analog stick on the game port: axes 0..255, buttons (controls.h: dead zone, inversion, fire buttons;
             * joymap.h: other axes and buttons, the keyboard on the stick). */
            if (feed && H.m.cpu.icount > g_calib_until) {         /* buttons that act as keys work with the game's joystick on or off */
                int present;
                for (int j = 0; j < g_npadkeys; j++) {              /* buttons that act as keys: a press or release of the key */
                    const int now = !g_ndev ? 0 : g_dev[0].pad ? SDL_GetGamepadButton(g_dev[0].pad, (SDL_GamepadButton)g_padkeys[j].button)
                                                                  : SDL_GetJoystickButton(g_dev[0].joy, g_padkeys[j].button);
                    if (now != g_padkeys[j].held) {
                        g_padkeys[j].held = now;
                        if (!paused) key_event(g_padkeys[j].key, now);
                    }
                }
                for (int j = 0; j < g_jm.nkeys; j++) {              /* any control of any device as a key */
                    const int raw = src_raw(&g_jm.keys[j].src, &present);
                    const int now = present && jm_pressed(&g_jm.keys[j].src, raw, g_jkheld[j]);
                    if (now != g_jkheld[j]) {
                        g_jkheld[j] = now;
                        if (!paused) joy_key(g_jm.keys[j].key, now, now_ns);
                    }
                }
                if (g_f1_up_ns && now_ns >= g_f1_up_ns) { key_event(SDL_SCANCODE_F1, 0); g_f1_up_ns = 0; }
            }
            const int port_on = g_jm.joystick != 0 && (g_setup_sound ? g_stick_yes : g_ndev > 0);
            if (feed && port_on && H.m.cpu.icount > g_calib_until) {
                int rx = 0, ry = 0, present;
                unsigned held = 0;
                if (g_jm.stick_x.kind == JM_AXIS) rx = jm_axis(&g_jm.stick_x, src_raw(&g_jm.stick_x, &present));
                else if (g_ndev) rx = g_dev[0].pad ? SDL_GetGamepadAxis(g_dev[0].pad, SDL_GAMEPAD_AXIS_LEFTX) : SDL_GetJoystickAxis(g_dev[0].joy, 0);
                if (g_jm.stick_y.kind == JM_AXIS) ry = jm_axis(&g_jm.stick_y, src_raw(&g_jm.stick_y, &present));
                else if (g_ndev) ry = g_dev[0].pad ? SDL_GetGamepadAxis(g_dev[0].pad, SDL_GAMEPAD_AXIS_LEFTY) : SDL_GetJoystickAxis(g_dev[0].joy, 1);
                if (g_jm.key_stick) {                               /* the arrow keys on the stick: the game ignores them while a stick is on */
                    jm_key_stick(g_keystick_held, dt, &g_keystick_x, &g_keystick_y);
                    rx += g_keystick_x; ry += g_keystick_y;
                    if (rx > 32767) rx = 32767; if (rx < -32767) rx = -32767;
                    if (ry > 32767) ry = 32767; if (ry < -32767) ry = -32767;
                }
                const jm_source *fs[2] = { &g_jm.fire1, &g_jm.fire2 };
                const int fbtn[2] = { g_pad.fire1, g_pad.fire2 };
                for (int f = 0; f < 2; f++) {
                    int on = 0;
                    if (fs[f]->kind != JM_NONE) { const int raw = src_raw(fs[f], &present); on = present && jm_pressed(fs[f], raw, g_firehold[f]); g_firehold[f] = on; }
                    else if (g_ndev) on = g_dev[0].pad ? SDL_GetGamepadButton(g_dev[0].pad, (SDL_GamepadButton)fbtn[f]) : SDL_GetJoystickButton(g_dev[0].joy, fbtn[f]);
                    if (on) held |= 1u << fbtn[f];
                }
                const unsigned b = controls_buttons(&g_pad, held);
                unsigned axis[4] = { controls_axis(&g_pad, rx, g_pad.invert_x), controls_axis(&g_pad, ry, g_pad.invert_y), 0x100, 0x100 };
                if (axis[0] != last_axis[0] || axis[1] != last_axis[1] || b != last_buttons) {
                    machine_joystick(&H.m, 1, axis, b);
                    last_axis[0] = axis[0]; last_axis[1] = axis[1]; last_buttons = b;
                }
            }
        }

        if (player) {                                       /* a replay's own clock: real time passed times the speed */
            const uint64_t real = SDL_GetTicksNS();
            if (vt_last && !paused) vt_ns += (real - vt_last) * (uint64_t)replay_x4 / 4;
            vt_last = real;
        }
        /* Keep the machine's clock level with the wall clock. */
        if (!paused) {
            uint64_t now_ns = SDL_GetTicksNS() - start_ns - paused_ns;
            if (player) now_ns = vt_ns;                      /* a replay runs on its own clock, at the chosen speed */
            /* Never more than 100 ms behind: after a stall, catch up gently
             * rather than racing. */
            uint64_t target = host_clock_target(now_ns, ips, H.m.cpu.icount, &discarded_clocks);
            if (exit_after && target > exit_after) target = exit_after;
            if (seek_target) {                                 /* a seek: as fast as the machine goes until it gets there */
                if (H.m.cpu.icount >= seek_target) {
                    seek_target = 0;
                    vt_ns = (uint64_t)((double)H.m.cpu.icount * 1e9 / (double)ips);   /* then pace from here */
                    discarded_clocks = 0;
                    fprintf(stderr, "replay seek done at clock %llu, wall %llu ms\n", (unsigned long long)H.m.cpu.icount, (unsigned long long)SDL_GetTicks());
                } else target = H.m.cpu.icount + ips / 5 < seek_target ? H.m.cpu.icount + ips / 5 : seek_target;
            }
            /* Diagnostics can use the same replay clock sequence on both
             * runs, regardless of how long the previous picture took. */
            if (replay_frame_clocks && !seek_target) {
                target = H.m.cpu.icount + replay_frame_clocks;
                if (exit_after && target > exit_after) target = exit_after;
            }
            const uint64_t lt_run0 = SDL_GetTicksNS();
            const stall_mark stall_game = stall_begin();
            static int run_cap_ms = -1;
            if (run_cap_ms < 0) { const char *e = getenv("F117_RUN_SLICE_CAP_MS"); run_cap_ms = e ? atoi(e) : 8; }
            unsigned run_slices = 0;
            g_iter_collect_ns = 0; memset(g_ph, 0, sizeof g_ph);
            while (H.m.cpu.icount < target) {
                uint64_t until = H.m.cpu.icount + ips / 1000;  /* 1 ms slices */
                if (until > target) until = target;
                /* F117_REPLAY_INSN_TRACE=FROM,UNTIL,FILE (diagnostic, the copy thread's parity race): inside the window the live machine steps one instruction
                 * boundary at a time and each is written to FILE (clock, CS:IP, registers, segments, flags), as f117run --trace does, to find where two runs part */
                static int it_init; static uint64_t it_from, it_until; static FILE *it_file;
                if (!it_init) {
                    it_init = 1;
                    const char *e = getenv("F117_REPLAY_INSN_TRACE");
                    if (e) { char *p1, *p2; it_from = strtoull(e, &p1, 0); if (*p1 == ',') { it_until = strtoull(p1 + 1, &p2, 0); if (*p2 == ',') it_file = fopen(p2 + 1, "w"); } }
                }
                if (it_file && H.m.cpu.icount < it_until) {
                    if (H.m.cpu.icount >= it_from) until = H.m.cpu.icount + 1;
                    else if (it_from < until) until = it_from;
                }
                inputlog_feed(player, &H.m, until + ips);
                const uint64_t sl0 = g_loop_timing ? SDL_GetPerformanceCounter() : 0;
                int rc = machine_run(&H.m, until);
                if (it_file && H.m.cpu.icount > it_from && H.m.cpu.icount <= it_until) {
                    const cpu_t *c = &H.m.cpu;
                    fprintf(it_file, "%llu %04X:%04X AX=%04X BX=%04X CX=%04X DX=%04X SI=%04X DI=%04X BP=%04X SP=%04X DS=%04X ES=%04X SS=%04X FL=%04X\n", (unsigned long long)c->icount,
                            c->seg[S_CS], c->ip, c->r[R_AX], c->r[R_BX], c->r[R_CX], c->r[R_DX], c->r[R_SI], c->r[R_DI], c->r[R_BP], c->r[R_SP], c->seg[S_DS], c->seg[S_ES], c->seg[S_SS], c->flags);
                    if (H.m.cpu.icount >= it_until) { fclose(it_file); it_file = NULL; }
                }
                {   /* F117_REPLAY_SLICE_TRACE=FROM,UNTIL (diagnostic): the live machine's registers after each slice in that clock window, to find where two runs part */
                    static int st_init; static uint64_t st_from, st_until;
                    if (!st_init) { st_init = 1; const char *e = getenv("F117_REPLAY_SLICE_TRACE"); if (e) { char *end; st_from = strtoull(e, &end, 0); if (*end == ',') st_until = strtoull(end + 1, NULL, 0); } }
                    if (st_until && H.m.cpu.icount >= st_from && H.m.cpu.icount < st_until && H.m.log)
                        fprintf(H.m.log, "[slice] %llu rc %d %04x:%04x ax %04x bx %04x cx %04x dx %04x si %04x di %04x bp %04x sp %04x fl %04x if %d\n", (unsigned long long)H.m.cpu.icount, rc,
                                (unsigned)H.m.cpu.seg[S_CS], (unsigned)H.m.cpu.ip, (unsigned)H.m.cpu.r[R_AX], (unsigned)H.m.cpu.r[R_BX], (unsigned)H.m.cpu.r[R_CX], (unsigned)H.m.cpu.r[R_DX],
                                (unsigned)H.m.cpu.r[R_SI], (unsigned)H.m.cpu.r[R_DI], (unsigned)H.m.cpu.r[R_BP], (unsigned)H.m.cpu.r[R_SP], (unsigned)H.m.cpu.flags, 0);
                }
                if (g_loop_timing && (SDL_GetPerformanceCounter() - sl0) * 1250 > SDL_GetPerformanceFrequency()) {   /* a 1 ms slice that took over 0.8 ms (normally about 0.3) */
                    const uint32_t lin = ((uint32_t)H.m.cpu.seg[S_CS] << 4) + H.m.cpu.ip;
                    int k = 0;
                    while (k < g_lt_nslow && g_lt_slow[k].lin != lin) k++;
                    if (k == g_lt_nslow && k < 64) { g_lt_slow[k].lin = lin; g_lt_slow[k].cs = H.m.cpu.seg[S_CS]; g_lt_slow[k].ip = H.m.cpu.ip; g_lt_slow[k].n = 0; g_lt_nslow++; }
                    if (k < g_lt_nslow) g_lt_slow[k].n++;
                }
                if (g_replay == 2) {
                    const uint64_t cl0 = g_loop_timing ? SDL_GetTicksNS() : 0;
                    if (g_pwx.thread) { if (g_live.thread) drawlive_collector_kick(&g_live, 0); else drawlive_collect(&g_live, &g_feed); }
                    else drawlive_update(&g_live, &g_feed);
                    if (g_loop_timing) g_iter_collect_ns += SDL_GetTicksNS() - cl0;
                }
                if (rc == RUN_EXITED) { running = 0; break; }
                if (rc == RUN_FAULT) {
                    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "F-117A: the machine stopped", H.m.fault, win);
                    running = 0;
                    break;
                }
                run_slices++;
                if (!seek_target && !replay_frame_clocks && run_cap_ms > 0 && run_slices > 0 &&
                    SDL_GetTicksNS() - lt_run0 >= (uint64_t)run_cap_ms * 1000000ull)
                    break;
            }
            g_iter_run_ns = SDL_GetTicksNS() - lt_run0;
            if (!seek_target) stall_end(&stall_game, "the game's step");
            g_lt_run += g_iter_run_ns;
            if (frames) game_ns += g_iter_run_ns;
            if (g_loop_timing) g_sf_t[0] = SDL_GetTicksNS();
            mouse_follow_game(win, ren, aspect, replay != NULL || g_set.open);
            if (H.audio) {
                audio_advance(H.audio, H.m.cpu.icount);
                const int queued_before = stream ? SDL_GetAudioStreamQueued(stream) : 0;
                size_t produced_frames = 0;
                size_t n;
                static int feeding_was;
                const int feeding = stream && replay_x4 == 4 && !seek_target;
                if (feeding && !feeding_was) {
                    /* 60 ms of silence ahead of the sound whenever it starts being fed (the start, the end of a seek, a replay back at normal
                     * speed), so the device never waits on the frames that follow. Queued here, with all start-up work behind: queued before
                     * it, Remastered's setup and slow first pass used the cushion up and the sound ran dry (R98); queued once at the start, a
                     * seek used it up. */
                    static int16_t silence[AUDIO_RATE / 1000 * 60 * 2];
                    SDL_PutAudioStreamData(stream, silence, (int)sizeof silence);
                }
                feeding_was = feeding;
                if (g_side) { side_run(&H.m, ips); audio_advance(g_side_audio, H.m.cpu.icount); }
                while ((n = audio_take(H.audio, abuf, AUDIO_RATE)) > 0) {
                    const uint64_t first = g_host_accept ? audio_next_frame(H.audio) - n : 0;
                    size_t side_frames = 0; uint64_t side_first = 0; double side_energy = 0.0;
                    if (g_side) {                                     /* the sidecar's AdLib effects over Roland's music */
                        static int16_t sbuf[AUDIO_RATE * 2];
                        const size_t got = audio_take(g_side_audio, sbuf, n);
                        if (g_host_accept) {
                            side_frames = got; side_first = audio_next_frame(g_side_audio) - got;
                            for (size_t k = 0; k < got * 2; ++k) side_energy += (double)sbuf[k] * sbuf[k];
                        }
                        for (size_t k = 0; k < got * 2; k++) {
                            const int v = abuf[k] + sbuf[k];
                            abuf[k] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
                        }
                    }
                    macsound_mix_levels(g_mac, abuf, n, g_levels);                     /* the Mac recordings over the driver's output */
                    if (g_host_accept) {
                        double mix_energy = 0.0;
                        for (size_t k = 0; k < n * 2; ++k) mix_energy += (double)abuf[k] * abuf[k];
                        fprintf(g_host_accept, "{\"kind\":\"audio\",\"first\":%llu,\"frames\":%zu,\"side_first\":%llu,\"side_frames\":%zu,\"side_energy\":%.0f,\"mix_energy\":%.0f}\n",
                                (unsigned long long)first, n, (unsigned long long)side_first, side_frames, side_energy, mix_energy);
                    }
                    if (audio_dump && fwrite(abuf, 4, n, audio_dump) != n)
                        H.audio_failed = 1;
                    if (stream && replay_x4 == 4 && !seek_target) {   /* a replay off normal speed, or seeking, is silent */
                        SDL_PutAudioStreamData(stream, abuf, (int)(n * 4));
                        produced_frames += n;
                    }
                }
                /* The machine runs on the wall clock and the device on its
                 * own crystal; if the two drift apart by more than a
                 * quarter second, drop the backlog rather than lag. */
                if (stream && replay_x4 == 4 && !seek_target && !paused) {   /* keep a cushion in the queue (host_audio_speed) */
                    static int low = 1 << 30; static uint64_t window; static float speed = 1.0f;
                    static int fed, was_dry;          /* the queue has had sound in it: before that, empty is not a gap */
                    const int dry = fed && queued_before == 0;   /* the device had taken everything: it is playing silence, or about to */
                    if (dry && !was_dry) runhealth_dry(&g_health);   /* each dry spell once */
                    was_dry = dry;
                    if (produced_frames) fed = 1;
                    const uint64_t now = SDL_GetTicksNS();
                    if (queued_before < low) low = queued_before;
                    if (now - window > 500000000ull) {
                        const float next = window ? host_audio_speed(low / (AUDIO_RATE * 4 / 1000), speed) : 1.0f;
                        if (next != speed && SDL_SetAudioStreamFrequencyRatio(stream, next)) speed = next;
                        low = 1 << 30; window = now;
                    }
                }
                const int queued_after = stream ? SDL_GetAudioStreamQueued(stream) : 0;
                const int cleared = stream && queued_after > AUDIO_RATE * 4 / 4;
                if (cleared)
                    SDL_ClearAudioStream(stream);
                if (audio_queue_log) {
                    fprintf(audio_queue_log, "%llu %llu %llu %llu %d %llu %d %d\n",
                            (unsigned long long)(SDL_GetTicksNS() - start_ns),
                            (unsigned long long)H.m.cpu.icount,
                            (unsigned long long)target,
                            (unsigned long long)discarded_clocks,
                            queued_before,
                            (unsigned long long)produced_frames,
                            queued_after, cleared);
                    if (cleared) fflush(audio_queue_log);
                }
            }
            {   /* F117_POKE=CLOCK:PHYSADDR:HEXBYTES[,...][;CLOCK:...] (diagnostic): write bytes into the machine's memory once, when the clock reaches CLOCK;
                 * for testing a guess about the game's state (the machine is not otherwise touched) */
                static const char *pk; static int pinit; static uint64_t pat;
                if (!pinit) { pinit = 1; pk = getenv("F117_POKE"); if (pk) pat = strtoull(pk, NULL, 0); }
                if (pk && pat && H.m.cpu.icount >= pat) {
                    const char *q = strchr(pk, ':');
                    pk = strchr(pk, ';');                              /* the next moment, if one is given */
                    if (pk) pk++;
                    pat = pk ? strtoull(pk, NULL, 0) : 0;
                    while (q) {
                        const int seg_ds = q[1] == '@';                /* @OFFSET: in the flight's data segment */
                        const unsigned long long addr = strtoull(q + 1 + seg_ds, NULL, 16) + (seg_ds ? (unsigned long long)g_vgame_ds << 4 : 0);
                        const char *hex = strchr(q + 1, ':');
                        if (!hex) break;
                        unsigned long long k = 0;
                        for (hex++; hex[0] && hex[1] && hex[0] != ',' && hex[0] != ';'; hex += 2, k++) {
                            char b2[3] = { hex[0], hex[1], 0 };
                            H.m.mem[(addr + k) & 0xFFFFF] = (uint8_t)strtoul(b2, NULL, 16);
                        }
                        fprintf(stderr, "poked %llu bytes at %05llX, clock %llu\n", k, addr, (unsigned long long)H.m.cpu.icount);
                        q = hex[0] == ',' ? hex : NULL;
                    }
                }
            }
            {   /* F117_EMIT_PUFFS=START:DSBASE:ZC:XC (diagnostic): from clock START the real game is put into the state where it emits smoke by itself: [3D96] (the object whose trail
                 * frame_trail, VGAME 48B8, draws; matched.c 2023) = 0 and that object's position, the words at B2D0 / B2D2 (east, north), set to a point at view-space depth ZC and lateral
                 * offset +-XC from the aircraft (the side flips every 40 million clocks; the point is solved through the live view matrix at B082 and the puff's starting altitude 40h, as 0xB5DC
                 * measures it). Nothing is drawn or written into the trail table here: frame_trail makes a puff at that position every eighth frame and rises and ages them, and the
                 * flight's draw loop draws them. DSBASE is VGAME's data segment as a physical address (hex, 37DE0 for this install). */
                static const char *ep; static int einit, side = 1, placed; static uint64_t estart, enext, ekeep; static long edb; static int ezc, exc; static uint16_t east, north;
                if (!einit) {
                    einit = 1; ep = getenv("F117_EMIT_PUFFS");
                    if (ep) { char *q; estart = strtoull(ep, &q, 0); edb = strtol(q + 1, &q, 16); ezc = (int)strtol(q + 1, &q, 0); exc = (int)strtol(q + 1, &q, 0); }
                }
                if (ep && H.m.cpu.icount >= estart) {
                    uint8_t *mem = H.m.mem;
                    #define EW(off) ((uint16_t)(mem[(edb + (off)) & 0xFFFFF] | mem[(edb + (off) + 1) & 0xFFFFF] << 8))
                    #define EPUT(off, v) do { mem[(edb + (off)) & 0xFFFFF] = (uint8_t)(v); mem[(edb + (off) + 1) & 0xFFFFF] = (uint8_t)((v) >> 8); } while (0)
                    if (H.m.cpu.icount >= enext) {
                        enext = H.m.cpu.icount + 40000000ull; side = -side;
                        double A[3][3];                                   /* comp_a = sum_c A[a][c] * v_c, v = (east offset, altitude offset, north offset): B792's pairing, fixmul = a * b / 32768 */
                        for (int a2 = 0; a2 < 3; a2++) for (int c2 = 0; c2 < 3; c2++) A[a2][c2] = (int16_t)EW(0xB082 + 6 * c2 + 2 * a2) / 32768.0;
                        const double oa = (double)((int16_t)((int16_t)0x40 - (int16_t)EW(0x2DF4)) >> 5);
                        const double xc = side * exc, zc = ezc;
                        const double r0 = xc - A[0][1] * oa, r2 = zc - A[2][1] * oa;
                        const double det = A[0][0] * A[2][2] - A[0][2] * A[2][0];
                        if (det > 0.05 || det < -0.05) {
                            const double ox = (r0 * A[2][2] - A[0][2] * r2) / det, oy = (A[0][0] * r2 - A[2][0] * r0) / det;
                            east = (uint16_t)(EW(0xC0D0) - (uint16_t)(int)lround(ox)); north = (uint16_t)(EW(0xC0DE) + (uint16_t)(int)lround(oy)); placed = 1;
                            fprintf(stderr, "[emit-puffs] clock %llu source side %d east %u north %u (aircraft %u,%u alt %u) offsets %.0f %.0f oa %.0f\n", (unsigned long long)H.m.cpu.icount, side, east, north, EW(0xC0D0), EW(0xC0DE), EW(0x2DF4), ox, oy, oa);
                        }
                    }
                    if (placed && H.m.cpu.icount >= ekeep) { ekeep = H.m.cpu.icount + 1500000ull; EPUT(0x3D96, 0); EPUT(0xB2D0, east); EPUT(0xB2D2, north); }
                    #undef EW
                    #undef EPUT
                }
            }
            {   /* F117_EMIT_WRECK=START:DSBASE:ZC:XC:HEIGHT (diagnostic): from clock START the game is put into the state of a falling wreck (matched.c vgame_ai_destroy sets the words
                 * C0D2 east, C0E4 north and C62E height from the killed unit and [B782] to 80h; vgame_free_fall, 04958, then lowers it and the moving-objects pass draws the model at 9DFD
                 * while the height is above zero and [DEBE] is between -256 and 0). The position is solved like F117_EMIT_PUFFS's so that the point sits at view depth ZC and lateral offset XC
                 * (side flipping every 40 million clocks), at altitude HEIGHT; the words are set again every 20,000 clocks (under one frame: the fall would end it within frames) so the wreck stays where it is. Nothing is drawn here. */
                static const char *wp; static int winit, wside = 1, wplaced; static uint64_t wstart, wnext, wkeep; static long wdb; static int wzc, wxc, wh; static uint16_t weast, wnorth;
                if (!winit) {
                    winit = 1; wp = getenv("F117_EMIT_WRECK");
                    if (wp) { char *q; wstart = strtoull(wp, &q, 0); wdb = strtol(q + 1, &q, 16); wzc = (int)strtol(q + 1, &q, 0); wxc = (int)strtol(q + 1, &q, 0); wh = (int)strtol(q + 1, &q, 0); }
                }
                if (wp && H.m.cpu.icount >= wstart) {
                    uint8_t *mem = H.m.mem;
                    #define WW(off) ((uint16_t)(mem[(wdb + (off)) & 0xFFFFF] | mem[(wdb + (off) + 1) & 0xFFFFF] << 8))
                    #define WPUT(off, v) do { mem[(wdb + (off)) & 0xFFFFF] = (uint8_t)(v); mem[(wdb + (off) + 1) & 0xFFFFF] = (uint8_t)((v) >> 8); } while (0)
                    if (H.m.cpu.icount >= wnext) {
                        wnext = H.m.cpu.icount + 40000000ull; wside = -wside;
                        double A[3][3];
                        for (int a2 = 0; a2 < 3; a2++) for (int c2 = 0; c2 < 3; c2++) A[a2][c2] = (int16_t)WW(0xB082 + 6 * c2 + 2 * a2) / 32768.0;
                        const double oa = (double)((int16_t)((int16_t)wh - (int16_t)WW(0x2DF4)) >> 5);
                        const double xc = wside * wxc, zc = wzc;
                        const double r0 = xc - A[0][1] * oa, r2 = zc - A[2][1] * oa;
                        const double det = A[0][0] * A[2][2] - A[0][2] * A[2][0];
                        if (det > 0.05 || det < -0.05) {
                            const double ox = (r0 * A[2][2] - A[0][2] * r2) / det, oy = (A[0][0] * r2 - A[2][0] * r0) / det;
                            weast = (uint16_t)(WW(0xC0D0) - (uint16_t)(int)lround(ox)); wnorth = (uint16_t)(WW(0xC0DE) + (uint16_t)(int)lround(oy)); wplaced = 1;
                            fprintf(stderr, "[emit-wreck] clock %llu side %d east %u north %u height %d (aircraft %u,%u alt %u) offsets %.0f %.0f oa %.0f\n", (unsigned long long)H.m.cpu.icount, wside, weast, wnorth, wh, WW(0xC0D0), WW(0xC0DE), WW(0x2DF4), ox, oy, oa);
                        }
                    }
                    if (wplaced && H.m.cpu.icount >= wkeep) { wkeep = getenv("F117_EMIT_WRECK_ONCE") ? ~0ull : H.m.cpu.icount + 20000ull;   /* F117_EMIT_WRECK_ONCE=1: set the state once and let the game's own fall (04958) run */ WPUT(0xC0D2, weast); WPUT(0xC0E4, wnorth); WPUT(0xC62E, wh); WPUT(0xB782, 0x80); }
                    #undef WW
                    #undef WPUT
                }
            }
            {   /* F117_DUMP_RAM=CLOCK:FILE (diagnostic): the machine's 1 MB of memory once, when the clock reaches CLOCK; CLOCK+EVERY:FILE writes FILE-<millions of clocks>.ram again and again */
                static const char *spec; static int init; static uint64_t at, every;
                if (!init) { init = 1; spec = getenv("F117_DUMP_RAM"); if (spec) { char *e; at = strtoull(spec, &e, 0); if (*e == '+') every = strtoull(e + 1, NULL, 0); } }
                if (spec && at && H.m.cpu.icount >= at) {
                    char name[600];
                    const char *colon = strchr(spec, ':');
                    if (every) snprintf(name, sizeof name, "%s-%05llu.ram", colon ? colon + 1 : "", (unsigned long long)(at / 1000000));
                    else snprintf(name, sizeof name, "%s", colon ? colon + 1 : "");
                    at = every ? at + every : 0;
                    FILE *df = colon ? fopen(name, "wb") : NULL;
                    if (df) { fwrite(H.m.mem, 1, 0x100000, df); fclose(df); fprintf(stderr, "memory dumped at clock %llu\n", (unsigned long long)H.m.cpu.icount); }
                }
            }
            {   /* F117_FIX_FROM=CLOCK:ID[,ID...] (diagnostic): these fixes switched on when a replay reaches CLOCK, so a flight can be compared from the same moment with and without them */
                static const char *spec; static int init;
                if (!init) { init = 1; spec = getenv("F117_FIX_FROM"); }
                if (spec && H.m.cpu.icount >= strtoull(spec, NULL, 0)) {
                    char id[32];
                    for (const char *p = strchr(spec, ':'); p; p = strchr(p + 1, ',')) if (sscanf(p + 1, "%31[A-Za-z0-9]", id) == 1) fprintf(stderr, "fix %s %s at clock %llu\n", id, fixes_enable(id, 1) ? "on" : "unknown", (unsigned long long)H.m.cpu.icount);
                    spec = NULL;
                }
            }
            {   /* F117_STEP_LOG=FILE (diagnostic): at every step of a flight ([3D8E]) the clock and VGAME's words 2D00h to 3FFFh and 9900h to E5FFh, 24,584 bytes a step: the jet, all aircraft, missiles */
                static FILE *sf; static int init; static uint16_t last;
                if (!init) { const char *e = getenv("F117_STEP_LOG"); init = 1; sf = e && *e ? fopen(e, "wb") : NULL; }
                if (sf && g_vgame_ds && vgame_peek16(0x3D8E) != last) {
                    const uint8_t *ds = H.m.mem + ((uint32_t)g_vgame_ds << 4);
                    last = vgame_peek16(0x3D8E);
                    fwrite(&H.m.cpu.icount, 8, 1, sf); fwrite(ds + 0x2D00, 1, 0x1300, sf); fwrite(ds + 0x9900, 1, 0x4D00, sf);
                }
            }
            if (H.audio_failed || (exit_after && H.m.cpu.icount >= exit_after)) running = 0;
        }

        /* Show the last frame the VGA scanned out, or with --present interp the
         * in-between frame at the machine's clock now. */
        uint64_t frame_wait_ns = 0, frame_copy_ns = 0;
        Uint64 view_clock = 0, returned_ns = 0;
        Uint64 shown_id = 0, shown_plan = 0, shown_copy = 0, present_ns = 0, plan_age_ns = 0;
        int scene_shown = 0;
        int picture_skipped = 0;                                /* a late picture: this pass built and showed nothing (issue #4) */
        const uint64_t lt_build0 = g_loop_timing ? SDL_GetTicksNS() : 0;
        g_sf_t[1] = lt_build0;
        memcpy(g_bt_pass0, g_bt, sizeof g_bt);
        if (!H.have_frame) present_capture(&H.m, &H.frame);
        hud_overlay_note_palette(H.frame.dac);      /* R104: the map outline's nearest colour */
        /* R113 dusk fade: the live palette, before anything this pass composes with it; Remastered, in flight.
         * R144: with it the Macintosh's darker nights, in every presentation. */
        {   palette_fade_in fi = { H.m.dac, NULL, NULL, 0, g_vgame_ds && !H.frame.text, 0, 0, g_replay == 2, NULL };
            if (fi.in_flight) {
                const uint32_t ds = (uint32_t)g_vgame_ds << 4;
                const uint8_t *mem = H.m.mem;
                const unsigned w = (unsigned)(vgame_peek8(0x368A) | vgame_peek8(0x368B) << 8);
                fi.work = mem + ds + 0x104A;                                /* the working palette, stepped by VGAME 4E5F */
                fi.target = mem + ds + (w ? 0x1C4A : 0x164A);               /* its target ([368A] picks the second) */
                fi.seconds = (unsigned)(vgame_peek8(0x9912) | vgame_peek8(0x9913) << 8);
                fi.cycling = !(vgame_peek8(0x43DC) | vgame_peek8(0x43DD));
                fi.cockpit = (vgame_peek8(0x368C) | vgame_peek8(0x368D)) != 0;
                if (ds + 0x10000u > 0x100000u) fi.in_flight = 0;
                else fi.mac_ds = mem + ds;
            }
            palette_fade_update(&fi);
        }
        int got = 0;
        double t_shown = 0;
        uint64_t older = 0, newer = 0;
        int fine_ready = 0;
        int flight_clear = 0;
        int flight_copy = 0;
        if (g_replay == 2) {
            present_capture(&H.m, &H.frame);
            hud_overlay_note_palette(H.frame.dac);
            /* Not only while VGAME runs: only a flight makes a finer picture, and the last one can be finished a moment after
             * the debriefing program has been loaded (R127: one picture of the old view in the black after a crash). */
            flight_clear = present_graphics_cleared(&H.frame);
            if (g_pwx.thread) {
                /* The machine as it stands now: the next plan and its palette come from this, not from the
                 * frame shown below, which carries the previous plan's picture and palette (handing that on
                 * froze the palette: the driver's colour cycling, e.g. the gun rounds, and every fade). */
                static present_frame fresh;
                uint64_t bt0 = g_loop_timing ? SDL_GetTicksNS() : 0, bt1;
                fresh = H.frame;
                if (H.m.ips && !H.frame.text) drawfeed_flush_stale(&g_feed, H.m.cpu.icount, H.m.ips / 8);
                mac_world_apply();
                if (g_live.thread) drawlive_collector_kick(&g_live, 1); else drawlive_collect(&g_live, &g_feed);
                if (g_loop_timing) { bt1 = SDL_GetTicksNS(); g_bt[0] += bt1 - bt0; bt0 = bt1; }
                if (g_pwx.overlap_copy && g_pw.busy && !seek_target) copy_ahead_start(&fresh, frames != NULL);
                /* Issue #4: a picture that is not ready does not hold the game up. Waiting for it slowed the machine below real time, and the sound,
                 * which the machine makes as it runs, ran dry. While the worker still draws, the loop goes back to running the machine (after at most
                 * 1 ms here, so it never spins) and shows the picture when it is done. Only on the default path: the pipeline, Stage 2, checks, seeks
                 * and fixed-cadence replays wait as before; F117_LATE_PICTURE_WAIT=1 restores the wait everywhere. */
                if (g_pw.busy && late_picture_skip_ok(!g_pipe && !g_s2.scene && !g_live.check && !seek_target && !replay_frame_clocks)) {
                    const Uint64 wait_start = frames ? SDL_GetTicksNS() : 0;
                    if (!g_pw_done_taken && SDL_WaitSemaphoreTimeout(g_pwx.done, 1)) g_pw_done_taken = 1;
                    int ready = g_pw_done_taken && (!g_pw.mac || maclook_ready_in(g_pw.mac - 1, 1));
                    if (frames) sync_ns += SDL_GetTicksNS() - wait_start;
                    if (!ready && g_tight.left && !g_ca.busy) {
                        tight_copy(&fresh, frames != NULL);
                        if (!g_pw_done_taken && SDL_TryWaitSemaphore(g_pwx.done)) g_pw_done_taken = 1;
                        ready = g_pw_done_taken && (!g_pw.mac || maclook_ready(g_pw.mac - 1));
                    }
                    if (!ready) { if (!g_pw_late_noted) { g_pw_late_noted = 1; runhealth_late(&g_health); } picture_skipped = 1; goto picture_not_ready; }
                }
                /* Overlap (docs/gpu-compositor.md, step 5): while the worker still draws the previous picture, publish, plan and run the copy for the next one, and
                 * only then wait. Safe because the plan carries the steps it names and the replayed picture, the oldest step is released after the wait, the copy
                 * writes its own record list and staged frame (committed after the wait), and the wide width is unchanged. */
                if (g_pipe) pw_select();
                if (g_pipe && g_rlive_copies[1]) g_rlive_copy = g_rlive_copies[g_pwc - g_pws];       /* this slot's scene instance: the previous picture of the slot has finished */
                int early = 0, early_planned = 0, early_copied = 0;
                Uint64 early_ns = 0, early_copy_ns = 0;
                drawlive_plan eplan;
                g_ca.used = 0;
                g_ca2.used = 0;
                if (g_ca2.on && g_pw.busy && copy_ahead_seek_ok(seek_target) && g_ca2.count == 1) copy_ahead2_start(&fresh, frames != NULL);
                if (g_ca2.on && g_ca2.count > 0) {
                    ca2_slot *s = &g_ca2.slot[g_ca2.head];
                    const uint64_t cw0 = SDL_GetTicksNS();
                    SDL_WaitSemaphore(s->done);
                    if (frames) sync_ns += SDL_GetTicksNS() - cw0;
                    if (g_loop_timing) { const uint64_t cw1 = SDL_GetTicksNS(); g_bt[4] += cw1 - cw0; bt0 = cw1; }
                    g_ca2.head = (g_ca2.head + 1) & 1;
                    g_ca2.count--;
                    const int ww0 = wide_width();
                    if (s->valid && ww0 == s->ww && ww0 == g_pw.ww && g_pw.busy && g_remaster && g_rlive && g_rlive_copies[s->buf] && !g_live.check && g_live.defer_release) {
                        early = early_planned = early_copied = 1;
                        eplan = s->plan;
                        g_ca2.used = 1;
                        g_ca2.used_buf = s->buf;
                        g_ca2.used_planned_ns = s->planned_ns;
                        g_ca2.used_ms = s->ms;
                        g_ca2.used_frame = s->frame;
                    }
                    s->valid = 0;
                } else if (g_ca.busy) {   /* Consume the threaded copy, whether planned last pass or above before the worker check. */
                    const uint64_t cw0 = SDL_GetTicksNS();
                    SDL_WaitSemaphore(g_ca.done);
                    if (frames) sync_ns += SDL_GetTicksNS() - cw0;
                    g_ca.busy = 0;
                    if (!g_ca.ahead && H.m.cpu.icount - g_ca.clock > H.m.ips / 4) g_ca.valid = 0;      /* (left over from before a break in the flight) */
                    if (g_ca.ontime && g_ca.valid && (fresh.text || !drawlive_current(&g_live, &H.m))) { g_ca.valid = 0; g_ontime.refused++; }      /* (the game's step has left the view) */
                    if (g_ca.ontime) g_tight.copy_ms = g_ca.ms;
                    if (g_loop_timing) { const uint64_t cw1 = SDL_GetTicksNS(); g_bt[4] += cw1 - cw0; bt0 = cw1; }   /* the wait for it counts as the copy */
                    { static double wsum, csum; static unsigned wn; wsum += (double)(SDL_GetTicksNS() - cw0) / 1e6; csum += g_ca.ms; wn++;
                      if (getenv("F117_COPY_AHEAD_LOG") && wn % 300 == 0) fprintf(stderr, "[copy-ahead] %u copies: %.2f ms each on its thread, the loop waited %.2f ms each for it\n", wn, csum / wn, wsum / wn); }
                    const int ww0 = wide_width();
                    if (g_ca.valid && ww0 == g_ca.ww && ww0 == g_pw.ww && g_pw.busy && g_remaster && g_rlive && g_rlive_copy && !g_live.check && g_live.defer_release) {
                        early = early_planned = early_copied = 1;
                        eplan = g_ca.plan;
                        g_ca.used = 1;
                    }
                    g_ca.valid = 0;
                }
                if (!early) {
                    static int overlap = -1;
                    if (overlap < 0) overlap = !getenv("F117_BLEND_CHECK") && !getenv("F117_STAGE2");   /* the copy runs before the wait: the picture costs the larger of its halves, not their sum (docs/gpu-compositor.md, step 5) */
                    if (overlap && g_pw.busy && g_remaster && g_rlive && g_rlive_copy && g_scale >= 1 && !g_live.check && g_live.defer_release) {
                        const int ww0 = wide_width();
                        if (ww0 == g_pw.ww && (ww0 == 0 || (g_wtex && g_wpix && g_ww == ww0))) {
                            early = 1;
                            drawlive_publish(&g_live);
                            if (drawlive_plan_interp(&g_live, &H.m, &fresh, H.m.cpu.icount + (g_age ? g_frame_ips : 0), &eplan)) {
                                early_planned = 1;
                                if (frames) early_ns = SDL_GetTicksNS();
                                rerun_set_wide(ww0 ? ww0 * 130 / (320 * g_scale) : 100);
                                {
                                    remaster_live_ignore_palette_override(1);   /* the worker may be composing with its frame's palette override */
                                    const uint64_t ec0 = SDL_GetTicksNS();
                                    copy_now(&eplan);
                                    g_tight.copy_ms = (double)(SDL_GetTicksNS() - ec0) / 1e6;
                                    if (frames) early_copy_ns = SDL_GetTicksNS() - early_ns;
                                    remaster_live_ignore_palette_override(0);
                                    early_copied = 1;
                                    if (g_loop_timing) { const uint64_t ec1 = SDL_GetTicksNS(); g_bt[4] += ec1 - ec0; bt0 = ec1; }   /* the early copy is counted as the copy, not as the wait */
                                }
                            }
                        }
                    }
                }
                {   /* F117_STAGE2_EARLY_SLICE=1 (opt-in): Stage 2's running scene copy gets a slice while the worker still draws the previous picture, not after the wait for it.
                     * At the missile hit the copy (about 6 ms) and the worker (about 9 ms) otherwise run back to back, about 16 ms a picture; the slice steps the copy into its own
                     * scene instance, which the worker never reads (the commit comes after the wait), under the palette guard the early copy of the default path uses.
                     * It is bounded at 6 ms. */
                    g_early_ran = 0;
                    static int early_slice = -1; const double early_ms = 6.0;
                    if (early_slice < 0) { const char *e = getenv("F117_STAGE2_EARLY_SLICE"); early_slice = e ? atoi(e) != 0 : 1; }
                    if (early_slice && g_pw.busy && g_s2.job && g_s2.sc[0]) {
                        const double es0 = (double)SDL_GetTicksNS() / 1e6;
                        remaster_live_ignore_palette_override(1);
                        g_coll = g_s2.scene;
                        const int edone = drawlive_scene_step(&g_live, (uint64_t)(early_ms * 1e6));
                        g_coll = NULL;
                        remaster_live_ignore_palette_override(0);
                        g_early_ran = 1;
                        if (edone) s2_job_done();
                        static double e_sum; static unsigned e_n, e_done; e_sum += (double)SDL_GetTicksNS() / 1e6 - es0; e_n++; e_done += edone ? 1u : 0u;
                        if (getenv("F117_STAGE2_LOG") && e_n % 300 == 0) fprintf(stderr, "[stage2-early] %u early slices, %.2f ms each, %u finished a copy\n", e_n, e_sum / e_n, e_done);
                    }
                }
                /* the picture planned a frame ago, drawn meanwhile by the worker */
                g_fine = NULL;
                if (g_pw.busy) {
                    pw_release();                            /* (a job planned and never released would be waited for for ever) */
                    const Uint64 done_start = frames ? SDL_GetTicksNS() : 0;
                    if (!g_pw_done_taken) SDL_WaitSemaphore(g_pwx.done);
                    if (frames) sync_ns += SDL_GetTicksNS() - done_start;   /* (taken: the late-picture check above already saw it finish) */
                    g_pw_done_taken = 0; g_pw_late_noted = 0;
                    if (H.m.ips) tight_note(1000.0 * (double)g_frame_ips / (double)H.m.ips, (double)g_iter_run_ns / 1e6);
                    if (!g_pipe && g_pw_release_ns) runhealth_wait(&g_health, (double)(SDL_GetTicksNS() - g_pw_release_ns) / 1e6);
                    if (g_loop_timing) { bt1 = SDL_GetTicksNS(); frame_wait_ns = bt1 - bt0; g_bt[1] += frame_wait_ns; bt0 = bt1; }
                    g_pw.busy = 0;
                    if (g_pipe) { g_pwx.fifo[0] = g_pwx.fifo[1]; g_pwx.nfifo--; }
                    older = g_pw.plan.older; newer = g_pw.plan.newer; t_shown = g_pw.plan.t_shown;
                    g_present_plan_age = H.m.cpu.icount >= g_pw.plan_clock ? H.m.cpu.icount - g_pw.plan_clock : 0;
                    got = g_pw.got;
                    if (g_pw.mac) {
                        const int ticket = g_pw.mac - 1;
                        g_pw.mac = 0;
                        if (maclook_wait(ticket, -1)) { maclook_free(g_mac_shown); g_mac_shown = ticket; }
                        else maclook_free(ticket);
                    }
                    shown_id = g_pw.timing_id;
                    shown_plan = g_pw.planned_ns;
                    view_clock = g_pw.view_clock;
                    shown_copy = g_pw.copy_ns;
                    if (got) {
                        flight_copy = g_live.shown_copy;
                        if (g_vgame_start_hold && flight_copy) g_start_copies++;
                        memcpy(H.frame.vram, g_pw.frame.vram, sizeof H.frame.vram);
                        memcpy(H.frame.dac, g_pw.frame.dac, sizeof H.frame.dac);
                        H.frame.text = g_pw.frame.text;
                        const int start_hold_discard = !start_hold_disabled() && g_vgame_start_hold && g_remaster && g_scale >= 1 &&
                                                       !compose_skipped() && g_hold_w > 0 && g_hold_h > 0 &&   /* (R97: the 4:3 framing holds too) */
                                                       g_hook_flight && !H.frame.text &&
                                                       !(H.m.ips && H.m.cpu.icount - g_vgame_start_icount > H.m.ips * 3) &&
                                                       (!vgame_start_ready(older, newer, t_shown) ||
                                                        (!flight_copy && draw_distance_units(g_draw_choice) > 0)) &&
                                                       !diag_pic_fp();
                        if (g_pw.composed) g_fine = g_pw.fine;
                        else if (!start_hold_discard) {   /* composed here (a picture the worker did not make): on the pipeline, never beside the setup thread, and on the buffer set of the picture that has just finished */
                            if (g_pipe) { pw_wait_a(); gpu_compose_use_set(g_pw.set); g_apply_rl = g_pw.rl; }
                            g_fine = remaster_apply(g_live.shown_hi);
                            if (g_pipe) { gpu_compose_use_set(0); g_apply_rl = NULL; }
                        }   /* composed on the worker, or here when it was a live-machine picture */
                        if (diag_pic_fp()) {   /* diagnostic: fingerprints of the job's picture layer output and its composite, to compare runs */
                            static unsigned n_pf; unsigned long long hv = 1469598103934665603ull, hh = hv, hf = hv;
                            for (size_t q = 0; q < sizeof H.frame.vram; q++) { hv ^= H.frame.vram[q]; hv *= 1099511628211ull; }
                            if (g_live.shown_hi && g_scale > 0) { const size_t fine_n = (size_t)320 * g_scale * 200 * g_scale; for (size_t q = 0; q < fine_n; q++) { hh ^= g_live.shown_hi[q]; hh *= 1099511628211ull; } }
                            if (g_fine && g_scale > 0) { const size_t fine_n = (size_t)320 * g_scale * 200 * g_scale; for (size_t q = 0; q < fine_n; q++) { hf ^= g_fine[q]; hf *= 1099511628211ull; } }
                            fprintf(stderr, "[picfp] %u kind %d t %.6f vram %016llx hi %016llx fine %016llx\n", ++n_pf, g_pw.plan.kind, g_pw.plan.t, hv, hh, hf);
                        }
                        if (g_pw.composed && g_rbuf_cap && getenv("F117_WORKER_COMPOSE_CHECK")) {
                            /* the same composite again here, from the same inputs (the copy's frame, the frame's palette, the width): every output byte must agree */
                            static uint8_t *kb, *km; static uint32_t *kr, *kw; static size_t kcap, kwcap;
                            static unsigned same, differ;
                            const size_t size = (size_t)320 * g_scale * 200 * g_scale, wsize = g_wide_filled ? (size_t)g_rw * g_wh : 0;
                            if (kcap < size) { free(kb); free(km); free(kr); kb = (uint8_t *)malloc(size); km = (uint8_t *)malloc(size); kr = (uint32_t *)malloc(size * 4); kcap = kb && km && kr ? size : 0; }
                            if (kwcap < wsize) { free(kw); kw = (uint32_t *)malloc(wsize * 4); kwcap = kw ? wsize : 0; }
                            if (kcap >= size && kwcap >= wsize) {
                                memcpy(kb, g_rbuf, size); memcpy(km, g_rmask, size); memcpy(kr, g_rrgb, size * 4);
                                if (wsize) memcpy(kw, g_wpix, wsize * 4);
                                const int was_true = g_rtrue, was_wide = g_wide_filled;
                                remaster_live_set_palette(g_pw.frame.dac);
                                const uint8_t *again = remaster_apply_ex(g_live.shown_hi, g_pw.frame.dac, g_pw.ww, 1);
                                remaster_live_set_palette(NULL);
                                int ok = again == g_rbuf && was_true == g_rtrue && was_wide == g_wide_filled && !memcmp(kb, g_rbuf, size) && !memcmp(km, g_rmask, size) &&
                                         !memcmp(kr, g_rrgb, size * 4) && (!wsize || !memcmp(kw, g_wpix, wsize * 4));
                                if (!ok) {   /* is the composite itself repeatable on the main thread? a third run against the second */
                                    static uint8_t *k2b; static uint32_t *k2w; static size_t k2cap, k2w_cap;
                                    if (k2cap < size) { free(k2b); k2b = (uint8_t *)malloc(size); k2cap = k2b ? size : 0; }
                                    if (k2w_cap < wsize) { free(k2w); k2w = (uint32_t *)malloc(wsize * 4); k2w_cap = k2w ? wsize : 0; }
                                    if (k2cap >= size && k2w_cap >= wsize) {
                                        memcpy(k2b, g_rbuf, size); if (wsize) memcpy(k2w, g_wpix, wsize * 4);
                                        remaster_live_set_palette(g_pw.frame.dac);
                                        remaster_apply_ex(g_live.shown_hi, g_pw.frame.dac, g_pw.ww, 1);
                                        remaster_live_set_palette(NULL);
                                        const int repeatable = !memcmp(k2b, g_rbuf, size) && (!wsize || !memcmp(k2w, g_wpix, wsize * 4));
                                        size_t dw = 0; if (wsize) for (size_t q = 0; q < wsize; q++) dw += k2w[q] != g_wpix[q];
                                        size_t dwk = 0; if (wsize) for (size_t q = 0; q < wsize; q++) dwk += kw[q] != k2w[q];
                                        fprintf(stderr, "[compose-check] main twice: %s (%zu wide pixels differ); worker vs main %zu wide pixels\n", repeatable ? "repeatable" : "NOT repeatable", dw, dwk);
                                    }
                                }
                                if (ok) same++; else { differ++; fprintf(stderr, "[compose-check] differs at composite %u (again %s, true %d/%d, wide %d/%d, ww %d)\n", same + differ, again == g_rbuf ? "same buffer" : "other", was_true, g_rtrue, was_wide, g_wide_filled, g_pw.ww); }
                                if ((same + differ) % 200 == 0) fprintf(stderr, "[compose-check] %u composites the same on the worker and the main thread, %u differ\n", same, differ);
                            }
                        }
                        if (g_fine && tex_fine && !H.frame.text && !g_wide_filled && !start_hold_discard) {
                            convert_fine(H.frame.dac, g_fine, fine_pixels, (size_t)320 * g_scale * 200 * g_scale);
                            remaster_true_colour(fine_pixels, (size_t)320 * g_scale * 200 * g_scale);
                            fine_ready = 1;
                        }
                    }
                }
                if (g_loop_timing) { bt1 = SDL_GetTicksNS(); g_bt[2] += bt1 - bt0; bt0 = bt1; }
                if (!early) drawlive_publish(&g_live);   /* the worker is idle: nothing renders from the old steps (early: published before the wait) */
                if (getenv("F117_EARLY_LOG")) fprintf(stderr, "[early] clock %llu early %d copied %d ahead %d\n", (unsigned long long)H.m.cpu.icount, early, early_copied, g_ca.ahead);   /* diagnostic (R101): which path planned this pass's picture */
                if (g_pipe) {   /* the picture planned a frame later may still draw from the steps queued after its plan: free only what was queued before it */
                    const int keep = g_pwx.nfifo > 0 ? g_pws[g_pwx.fifo[0]].rel_mark : g_live.nrelease;
                    drawlive_release_pending_n(&g_live, keep);
                    for (int i = 0; i < g_pwx.nfifo; i++) g_pws[g_pwx.fifo[i]].rel_mark -= keep;
                } else
                drawlive_release_pending(&g_live);  /* (defer_release: the oldest step goes now that the worker is idle) */
                drawlive_plan plan;
                /* Interpolation shows the clock as it stands (a frame later than the drawing, which
                 * leads the display by one); extrapolation is a prediction and looks a frame ahead. */
                if (early ? early_planned : drawlive_plan_interp(&g_live, &H.m, &fresh, H.m.cpu.icount + (g_age ? g_frame_ips : 0), &plan)) {
                    if (early) plan = eplan;
                    g_pw.late_flash_palette = 0;
                    if (g_loop_timing) { bt1 = SDL_GetTicksNS(); g_bt[3] += bt1 - bt0; bt0 = bt1; }
                    if (g_remaster && g_rlive && g_scale >= 1) {         /* the wide picture the next composite is to use (it may make a texture: here), and the copies' wider view */
                        int ww = wide_width();
                        if (ww && !wide_prepare(ww)) ww = 0;
                        rerun_set_wide(ww ? ww * 130 / (320 * g_scale) : 100);
                        g_pw.ww = ww;
                    } else g_pw.ww = 0;
                    if (g_remaster && g_rlive_copy && plan.kind == PLAN_BETWEEN && !plan.extrapolate && g_s2.scene) {
                        /* Part B Stage 2 (docs/gpu-compositor.md). The scene of each game step is made once, by a copy of the newest pair at t = 1 that runs in slices of a few
                         * milliseconds across the display frames (the copy has to run on the machine's thread, but not all at once); the picture of an interval blends the
                         * scenes of its two steps at its t and shows the nearer step's own picture layer. The copy of a step starts when the step is published, about a step before
                         * its interval is shown. A scene that is late holds the previous one (counted); at the start, the copies are made at once. */
                        static int s_log = -1; static double s_slice_ms = -1;
                        const double br0 = (double)SDL_GetTicksNS() / 1e6; double c_slice = 0, c_done = 0, c_pair = 0, c_blend = 0, c_begin = 0;
                        if (s_log < 0) { s_log = getenv("F117_STAGE2_LOG") != NULL; const char *e = getenv("F117_STAGE2_SLICE_MS"); s_slice_ms = e ? atof(e) : 5.0; }
                        if (!g_s2.sc[0]) s2_warmup();
                        if (g_pth.busy && SDL_TryWaitSemaphore(g_pth.done)) {            /* the pairing thread has finished one */
                            g_pth.busy = 0;
                            g_s2.pvalid[g_pth.buf] = g_pth.ok;
                            S2EV("pairing for step %llu: %.2f ms of work, launched host ms %.2f, finished %.2f, noticed %.2f\n", (unsigned long long)g_s2.pb[g_pth.buf], g_pth.ms, g_pth.launch_ms, g_pth.end_ms, (double)SDL_GetTicksNS() / 1e6);
                        }
                        s2_pair_launch();
                        /* F117_STAGE2_EAGER=1 (experiment, R45): a copy that finishes lets the next step's copy start in the same frame, the copy the next pictures need gets its full slice,
                         * and the pairing this picture needs is waited for up to 3 ms (the scene was usable about six frames after its step, and needed after about three: extrapolation and holds) */
                        static int s_eager = -1;
                        static double s_eager_ms = -1;
                        if (s_eager < 0) { const char *e = getenv("F117_STAGE2_EAGER"); s_eager = e ? atoi(e) : 0; const char *m = getenv("F117_STAGE2_EAGER_SLICE"); s_eager_ms = m ? atof(m) : -1; }   /* bits: 1 next copy in the same frame, 2 the needed copy gets a larger slice (F117_STAGE2_EAGER_SLICE ms, default the full slice), 4 wait up to 3 ms for the needed pairing */
                        for (int s2_pass = 0; s2_pass < ((s_eager & 1) ? 2 : 1); s2_pass++) {
                        int s2_done_now = 0;
                        {   /* the newest published step's scene: start its copy (the first slice follows at once) */
                            const drawlive_step *na, *nb;
                            drawlive_steps(&g_live, &na, &nb);
                            if (nb && !g_s2.job && nb->seq != g_s2.launched) {
                                const double b0 = (double)SDL_GetTicksNS() / 1e6;
                                g_s2.launched = nb->seq;
                                g_coll = g_s2.scene;
                                if (drawlive_scene_begin(&g_live)) { g_s2.job = 1; g_s2.job_seq = nb->seq; g_s2.started++; S2EV("job for step %llu (the step ended at clock %llu) started at clock %llu, host ms %.2f\n", (unsigned long long)nb->seq, (unsigned long long)nb->end, (unsigned long long)H.m.cpu.icount, (double)SDL_GetTicksNS() / 1e6); }
                                g_coll = NULL;
                                g_s2.begin_ms += (double)SDL_GetTicksNS() / 1e6 - b0;
                                c_begin = (double)SDL_GetTicksNS() / 1e6 - b0;
                            }
                        }
                        if (g_s2.job) {                          /* this frame's slice of the running copy */
                            const double sl0 = (double)SDL_GetTicksNS() / 1e6;
                            g_coll = g_s2.scene;
                            static double s_adapt = -2;       /* F117_STAGE2_SLICE_ADAPT=T (ms): this slice gets what is left of T after the time this frame has already spent (the machine step, the picture), between 1.5 ms and the slice size; 0 off */
                            if (s_adapt < -1) { const char *e = getenv("F117_STAGE2_SLICE_ADAPT"); s_adapt = e ? atof(e) : 0.0; }
                            double budget_ms = s_slice_ms;
                            if (s_adapt > 0) {
                                const double spent = (double)(SDL_GetTicksNS() - g_iter_ns) / 1e6;
                                budget_ms = (s_adapt - 2.5) - spent;
                                if (budget_ms < 1.5) budget_ms = 1.5;
                                if (budget_ms > s_slice_ms) budget_ms = s_slice_ms;
                            }
                            if (g_early_ran) budget_ms = 0.3;          /* the early slice did this iteration's copying while the worker drew */
                            if ((s_eager & 2) && g_s2.job_seq <= (uint64_t)plan.newer + (plan.t > 0.5 ? 1u : 0u)) { const double want = s_eager_ms > 0 ? s_eager_ms : s_slice_ms; if (budget_ms < want) budget_ms = want; }
                            const int done = drawlive_scene_step(&g_live, (uint64_t)(budget_ms * 1e6));
                            g_coll = NULL;
                            const double sl = (double)SDL_GetTicksNS() / 1e6 - sl0;
                            c_slice = sl;
                            g_s2.slices++; g_s2.slice_ms += sl; if (sl > g_s2.slice_ms_max) g_s2.slice_ms_max = sl;
                            if (done) { const double d0 = (double)SDL_GetTicksNS() / 1e6; s2_job_done(); c_done = (double)SDL_GetTicksNS() / 1e6 - d0; s2_done_now = 1; }
                        }
                        if (!s2_done_now) break;
                        }
                        if ((s_eager & 4) && g_pth.busy && g_s2.pa[g_pth.buf] == plan.older && g_s2.pb[g_pth.buf] == plan.newer && SDL_WaitSemaphoreTimeout(g_pth.done, 3)) {
                            g_pth.busy = 0;
                            g_s2.pvalid[g_pth.buf] = g_pth.ok;
                            S2EV("pairing for step %llu waited for: %.2f ms of work, noticed %.2f\n", (unsigned long long)g_s2.pb[g_pth.buf], g_pth.ms, (double)SDL_GetTicksNS() / 1e6);
                            s2_pair_launch();
                        }
                        int ka = -1, kb = -1, kp = -1;
                        for (int k = 0; k < 4; k++) { if (g_s2.seq[k] == plan.older) ka = k; if (g_s2.seq[k] == plan.newer) kb = k; }
                        static int s2_start_hold = -1;
                        if (s2_start_hold < 0) { const char *e = getenv("F117_STAGE2_START_HOLD"); s2_start_hold = e && atoi(e) != 0; }
                        if (!s2_start_hold && (ka < 0 || kb < 0) && !g_s2.job && g_s2.finished == 0) {
                            /* the start: the two scenes of this interval at once, as the legacy copy would make them */
                            drawlive_plan p0 = plan, p1 = plan;
                            p0.t = 0.0; p1.t = 1.0;
                            S2EV("boot copies for steps %llu and %llu at clock %llu\n", (unsigned long long)plan.older, (unsigned long long)plan.newer, (unsigned long long)H.m.cpu.icount);
                            if (g_pipe) pw_wait_a();             /* the commits below replace the scene the previous picture's setup reads */
                            drawlive_prepare_rerun(&g_live, &p0); drawlive_commit_rerun(&g_live, &p0); remaster_live_commit(g_rlive_copy);
                            if (p0.rerun_ready && remaster_live_done_clone(g_rlive_copy, g_s2.sc[g_s2.next])) { g_s2.seq[g_s2.next] = plan.older; ka = g_s2.next; g_s2.next = (g_s2.next + 1) % 4; }
                            drawlive_prepare_rerun(&g_live, &p1); drawlive_commit_rerun(&g_live, &p1); remaster_live_commit(g_rlive_copy);
                            if (ka >= 0 && p1.rerun_ready && remaster_live_done_clone(g_rlive_copy, g_s2.sc[g_s2.next])) { g_s2.seq[g_s2.next] = plan.newer; kb = g_s2.next; g_s2.next = (g_s2.next + 1) % 4; g_s2.boot++; }
                            else ka = -1;
                        }
                        int ok = 0;
                        double use_t = plan.t;
                        const int have_scenes = ka >= 0 && kb >= 0;
                        if (have_scenes)                         /* this interval's own pairing, when the thread has finished it: never waited for */
                            for (int q = 0; q < 3 && kp < 0; q++) if (g_s2.pvalid[q] && g_s2.pa[q] == plan.older && g_s2.pb[q] == plan.newer) kp = q;
                        {   /* F117_STAGE2_FORCE_EXTRAP=T (diagnostic): a picture at t below T uses the previous interval's pairing, as when the copy is late (live play) */
                            static double force_extrap = -1.0;
                            if (force_extrap < 0.0) { const char *e = getenv("F117_STAGE2_FORCE_EXTRAP"); force_extrap = e ? atof(e) : 0.0; }
                            if (kp >= 0 && plan.t < force_extrap) kp = -1;
                        }
                        if (kp >= 0) ok = 1;
                        else {
                            /* not ready: carry on from the previous interval, its pairing at t above 1 (a straight extrapolation); else the newest pairing held at its end */
                            int hold = 0;
                            for (int q = 0; q < 3 && kp < 0; q++) if (g_s2.pvalid[q] && g_s2.pb[q] == plan.older) kp = q;
                            if (kp < 0) {
                                for (int q = 0; q < 3; q++) if (g_s2.pvalid[q] && (kp < 0 || g_s2.pb[q] > g_s2.pb[kp])) kp = q;
                                hold = kp >= 0;
                            }
                            if (kp >= 0) {
                                int xa = -1, xb = -1;
                                for (int k = 0; k < 4; k++) { if (g_s2.seq[k] == g_s2.pa[kp]) xa = k; if (g_s2.seq[k] == g_s2.pb[kp]) xb = k; }
                                ok = xa >= 0 && xb >= 0;
                                if (ok) {
                                    ka = xa; kb = xb;
                                    if (hold) { use_t = 1.0; g_s2.held++; } else { use_t = 1.0 + plan.t; if (use_t > 1.5) use_t = 1.5; g_s2.extrap++; }
                                }
                            } else if (have_scenes) {            /* no pairing exists at all (the start): launch on the pairing thread under start_hold, else build synchronously */
                                if (s2_start_hold) {
                                    s2_pair_launch();
                                } else {
                                    const double pr0 = (double)SDL_GetTicksNS() / 1e6;
                                    if (remaster_stage2_pair(g_s2.pairs[2], g_s2.sc[ka], g_s2.sc[kb])) { kp = 2; g_s2.pa[2] = plan.older; g_s2.pb[2] = plan.newer; g_s2.pvalid[2] = 1; ok = 1; }
                                    g_s2.pair_ms += (double)SDL_GetTicksNS() / 1e6 - pr0; g_s2.pairs_made++;
                                    c_pair = (double)SDL_GetTicksNS() / 1e6 - pr0;
                                }
                            }
                        }
                        {   /* F117_STAGE2_TRACE=CLOCK (diagnostic): every picture from that clock: which pairing it shows and at what t (proper = this interval's own pairing; extrap = the previous interval's at t above 1; held = the newest pairing at its end) */
                            static uint64_t tr_from = ~0ull; static int tr_init, tr_n;
                            if (!tr_init) { const char *e = getenv("F117_STAGE2_TRACE"); tr_from = e ? strtoull(e, NULL, 0) : ~0ull; tr_init = 1; }
                            if (tr_from != ~0ull && H.m.cpu.icount >= tr_from && tr_n < 600) {
                                const int proper = kp >= 0 && ok && g_s2.pa[kp] == plan.older && g_s2.pb[kp] == plan.newer;
                                tr_n++;
                                fprintf(stderr, "[s2-trace] clock %llu interval %llu-%llu t %.3f: %s use_t %.3f ok %d job %d have_scenes %d\n", (unsigned long long)H.m.cpu.icount,
                                        (unsigned long long)plan.older, (unsigned long long)plan.newer, plan.t, !ok ? "NO-BLEND" : proper ? "proper" : use_t > 1.0 ? "extrap" : "held", use_t, ok, g_s2.job, have_scenes);
                            }
                        }
                        const double bl0 = (double)SDL_GetTicksNS() / 1e6;
                        static int s2_target_view = -1;
                        if (s2_target_view < 0) {
                            const char *value = getenv("F117_STAGE2_TARGET_VIEW");
                            s2_target_view = value && atoi(value) != 0;
                        }
                        rerun_forward_view target_view;
                        const int have_view = ok && s2_target_view && drawlive_stage2_view(&g_live, &plan, &target_view);
                        static int marker_scene = -1;
                        if (marker_scene < 0) {
                            /* Run a same-build control with the old HUD screen-centre blend. */
                            const char *setting = getenv("F117_HUD_MARKERS_SCENE");
                            marker_scene = rerun_hud_markers_precise() && (!setting || strcmp(setting, "0") != 0);
                        }
                        int blended = ok && remaster_live_stage2_blend(g_rlive_copy, g_s2.sc[ka], g_s2.sc[kb], g_s2.pairs[kp], use_t,
                                                                           have_view ? &target_view : NULL,
                                                                           marker_scene ? &plan.marker_view : NULL);
                        static int hit_projectiles = -1;
                        if (hit_projectiles < 0) {
                            const char *e = getenv("F117_STAGE2_HIT_PROJECTILES");
                            hit_projectiles = !(e && atoi(e) == 0);   /* owner-approved default on (29 Nov; =0 disables) */
                        }
                        if (blended && hit_projectiles && have_view && plan.sa >= 0 && plan.sb >= 0) {
                            const rerun_snap *a = &g_live.step[plan.sa].snap, *b = &g_live.step[plan.sb].snap;
                            const unsigned slots = remaster_stage2_projectile_slots(g_s2.sc[ka], g_s2.sc[kb], &H.m);
                            if (slots) {
                                { const char *ep = getenv("F117_STAGE2_HIT_PALETTE"); g_pw.late_flash_palette = !(ep && atoi(ep) == 0); }
                                if (!g_s2.proj_scene) g_s2.proj_scene = remaster_live_new(960, 720);
                                const rerun_snap *pose_a = a, *pose_b = b;
                                /* The projectile stands at the same moment as the rest of this picture's scene (plan.t on the
                                 * smoothed playback clock), so it moves with the world. A pose on the real-time clock ran ahead of
                                 * the scene and was clamped at the newest step: the owner saw it jump and stall (25 Nov 23:27). */
                                double pose_t = plan.t;
                                if (pose_t > 1.0) {
                                    const drawlive_step *previous, *newest;
                                    drawlive_steps(&g_live, &previous, &newest);
                                    if (previous && newest && previous->seq == plan.newer && newest->seq == plan.newer + 1) {
                                        pose_a = b;
                                        pose_b = &newest->snap;
                                        pose_t -= 1.0;
                                    } else pose_t = 1.0;
                                }
                                /* The whole restricted copy stands at the pose clock, not the plan clock. */
                                const int copied = rerun_draw_projectiles(pose_a, pose_b, pose_t, pose_a, pose_b, pose_t,
                                                                          slots, g_s2.proj_scene);
                                blended = copied && remaster_stage2_add_projectiles(g_rlive_copy, g_s2.proj_scene, slots);
                            }
                        }
                        if (blended) {
                            g_s2.blend_ms += (double)SDL_GetTicksNS() / 1e6 - bl0; g_s2.blend_n++; g_s2.blended++;
                            c_blend = (double)SDL_GetTicksNS() / 1e6 - bl0;
                            plan.stage2 = 1; plan.rerun_ready = 0; plan.rerun_inline = 0;
                        } else { S2EV("no blend: ok %d ka %d kb %d kp %d older %llu newer %llu job %d finished %u\n", ok, ka, kb, kp, (unsigned long long)plan.older, (unsigned long long)plan.newer, g_s2.job, g_s2.finished);
                            if (s2_start_hold && plan.kind == PLAN_BETWEEN) {   /* no scene pair yet: show the nearer step's own finished picture and let the copy job go on in its slices, instead of finishing it here and taking the legacy copy */
                                plan.kind = plan.t >= 0.5 ? PLAN_NEWER : PLAN_OLDER; plan.rerun_ready = 0; plan.rerun_inline = 0;
                            } else {
                            if (g_s2.job) { g_coll = g_s2.scene; while (!drawlive_scene_step(&g_live, ~0ull)) {} g_coll = NULL; s2_job_done(); }      /* the legacy copy needs the copy machine free */
                            drawlive_prepare_rerun(&g_live, &plan); } }      /* no scene yet: the legacy copy for this picture (so the worker composes it: never on the main thread beside the setup thread) */
                        g_ph[0] = c_slice; g_ph[1] = c_done; g_ph[2] = c_begin; g_ph[3] = c_pair; g_ph[4] = c_blend; g_ph[5] = (double)SDL_GetTicksNS() / 1e6 - br0;
                        {   /* F117_STAGE2_SLOW=MS (diagnostic): the pictures whose Stage 2 branch took longer than that, with its parts */
                            static double slow_ms = -2; static unsigned slow_n;
                            if (slow_ms == -2) { const char *e = getenv("F117_STAGE2_SLOW"); slow_ms = e ? atof(e) : -1; }
                            const double tot = (double)SDL_GetTicksNS() / 1e6 - br0;
                            if (slow_ms > 0 && tot > slow_ms && slow_n < 60 && H.m.cpu.icount >= s2_ev_from())
                                { slow_n++; fprintf(stderr, "[s2-slow] %.1f ms at clock %llu t %.2f: slice %.1f, job done (clone) %.1f, begin %.1f, pairing at once %.1f, blend %.1f, extrapolating %d\n", tot, (unsigned long long)H.m.cpu.icount, plan.t, c_slice, c_done, c_begin, c_pair, c_blend, use_t > 1.0); }
                        }
                        if (s_log && (g_s2.blended % 40) == 0 && g_s2.blended)
                            fprintf(stderr, "[stage2] clock %llu: %u copies started, %u finished, %u slices (%.2f ms each, longest %.1f), %u pictures extrapolated, %u boot; copy begin %.2f ms, pairing at once %.2f ms (%u), blend %.2f ms a picture\n", (unsigned long long)H.m.cpu.icount,
                                    g_s2.started, g_s2.finished, g_s2.slices, g_s2.slices ? g_s2.slice_ms / g_s2.slices : 0.0, g_s2.slice_ms_max, g_s2.extrap, g_s2.boot, g_s2.started ? g_s2.begin_ms / g_s2.started : 0.0,
                                    g_s2.pairs_made ? g_s2.pair_ms / g_s2.pairs_made : 0.0, g_s2.pairs_made, g_s2.blend_n ? g_s2.blend_ms / g_s2.blend_n : 0.0);
                    } else if (g_remaster && g_rlive_copy && plan.kind == PLAN_BETWEEN && !plan.extrapolate && getenv("F117_BLEND_CHECK")) {
                        /* piece 2: the copy at t = 0 and t = 1, then at t; the blend of the first two against the third */
                        static remaster_frame_copy *ca, *cb, *cc;
                        if (!ca) { ca = remaster_frame_copy_new(); cb = remaster_frame_copy_new(); cc = remaster_frame_copy_new(); }
                        drawlive_plan p0 = plan, p1 = plan;
                        p0.t = 0.0; p1.t = 1.0;
                        drawlive_prepare_rerun(&g_live, &p0); drawlive_commit_rerun(&g_live, &p0); if (g_rlive_copy) remaster_live_commit(g_rlive_copy); const int oka = p0.rerun_ready && remaster_live_done_clone(g_rlive_copy, ca);
                        drawlive_prepare_rerun(&g_live, &p1); drawlive_commit_rerun(&g_live, &p1); if (g_rlive_copy) remaster_live_commit(g_rlive_copy); const int okb = p1.rerun_ready && remaster_live_done_clone(g_rlive_copy, cb);
                        drawlive_prepare_rerun(&g_live, &plan);
                        if (oka && okb && plan.rerun_ready && remaster_live_done_clone(g_rlive_copy, cc)) { remaster_blend_report(ca, cb, cc, plan.t); remaster_stage2_truth_report(ca, cb, cc, plan.t);
                            {   /* is the copy at t = 0 / t = 1 one of the live game's own recorded steps? */
                                static unsigned long long total, exact_a, exact_b; int sim = -1; size_t simn = 0;
                                const int ma = remaster_live_ring_match(ca, &sim, &simn), mb = remaster_live_ring_match(cb, &sim, &simn);
                                total++; exact_a += ma >= 0; exact_b += mb >= 0;
                                if (total % 60 == 1) fprintf(stderr, "[blend-ring] closest live step: age %d, %zu of the copy's %zu primitives identical in place (copy at t = 0: %zu primitives)\n", sim, simn, remaster_frame_copy_prims(ca), remaster_frame_copy_prims(ca));
                                if (total % 60 == 1) fprintf(stderr, "[blend-ring] %llu frames: the copy at t = 0 is one of the live steps (newest 8) in %.1f%%, at t = 1 in %.1f%%; this one: ages %d and %d\n", total, 100.0 * (double)exact_a / (double)total, 100.0 * (double)exact_b / (double)total, ma, mb);
                            }
 if (g_pw.ww > 0 && getenv("F117_BLEND_PICTURE")) remaster_blend_picture_check(g_rlive_copy, &H.m, g_scale, g_pw.ww, ca, cb, plan.t); }
                    } else if (!early_copied)
                    copy_now(&plan);   /* the copy runs here, on the machine's thread (early: it ran before the wait) */
                    const double pc0 = (double)SDL_GetTicksNS() / 1e6;
                    if (g_ca2.used) drawlive_commit_rerun_from(&g_live, &plan, &g_ca2.rlist[g_ca2.used_buf]);
                    else drawlive_commit_rerun(&g_live, &plan);   /* its records go to the job */
                    g_ph[6] = (double)SDL_GetTicksNS() / 1e6 - pc0;
                    if (g_pipe && !g_rlive_copies[1]) pw_wait_a();   /* one shared instance: the setup of the previous picture reads the committed scene and must have finished before the next replaces it */
                    const double lc0 = (double)SDL_GetTicksNS() / 1e6;
                    if (g_ca2.used) { g_rlive_copy = g_rlive_copies[g_ca2.used_buf]; g_pw.rl = g_rlive_copy; }
                    if (g_rlive_copy) remaster_live_commit(g_rlive_copy);   /* its frame becomes the one the worker will compose (deferred mode: the worker is idle here) */
                    g_ph[7] = (double)SDL_GetTicksNS() / 1e6 - lc0;
                    if (g_rlive_copy && plan.rerun_ready && diag_copy_fp()) {   /* diagnostic: what this copy produced, to compare runs */
                        static unsigned n_fp;
                        fprintf(stderr, "[copyfp] %u clock %llu t %.6f frame %016llx records %016llx\n", ++n_fp, (unsigned long long)H.m.cpu.icount, plan.t,
                                remaster_live_done_fingerprint(g_rlive_copy), drawlive_job_fingerprint(&g_live));
                        const char *dump = getenv("F117_COPY_DUMP");   /* F117_COPY_DUMP=N: copy N's primitives and records to copydump_prims.txt and copydump_records.txt */
                        if (dump && (unsigned)atoi(dump) == n_fp) {
                            FILE *f = fopen("copydump_prims.txt", "w"); if (f) { remaster_live_done_dump(g_rlive_copy, f); fclose(f); }
                            f = fopen("copydump_records.txt", "w"); if (f) { drawlive_job_dump(&g_live, f); fclose(f); }
                        }
                    }
                    if (g_loop_timing) { bt1 = SDL_GetTicksNS(); frame_copy_ns = bt1 - bt0; g_bt[4] += frame_copy_ns; bt0 = bt1; }
                    g_pw.plan = plan;
                    g_pw.view_clock = 0;
                    if (input_times && plan.kind >= PLAN_OLDER) {
                        /* Freeze the contributing snapshot clock before releasing the ring slot. */
                        int newer_view = plan.kind == PLAN_NEWER || (plan.kind == PLAN_BETWEEN && plan.t > 0);
                        int slot = newer_view ? plan.sb : plan.sa;
                        if (slot >= 0 && slot < DRAWLIVE_POOL) {
                            const drawlive_step *step = &g_live.step[slot];
                            if (step->seq == (newer_view ? plan.newer : plan.older) && step->snap.valid)
                                g_pw.view_clock = step->snap.m.cpu.icount;
                        }
                    }
                    g_pw.planned_ns = g_ca2.used ? g_ca2.used_planned_ns : g_ca.used ? g_ca.planned_ns : early_ns;
                    g_pw.copy_ns = g_ca2.used ? (Uint64)(g_ca2.used_ms * 1e6) : g_ca.used ? (Uint64)(g_ca.ms * 1e6) : early_copy_ns;
                    g_pw.plan_clock = H.m.cpu.icount;
                    /* the Macintosh graphics: in Remastered for a copy that was made for them, without the world */
                    g_pw.mac = g_remaster && plan.rerun_ready && remaster_live_done_mac(g_rlive_copy) ? maclook_ask_plan(&g_live, &plan, H.m.ips) + 1 : 0;
                    g_pw.frame = g_ca2.used ? g_ca2.used_frame : g_ca.used && !g_ca.ontime ? g_ca.frame : fresh;   /* (the copy on time: this pass's own frame) the copy ahead's plan was made from the previous pass's frame (10 Dec: its palette, at a fade, changed 1 picture in 901) */
                    view_colours(&g_pw.frame, &plan);
                    g_ca.used = 0;
                    g_ca2.used = 0;
                    g_pw.rl = g_rlive_copy;
                    g_pw.busy = 1;
                    if (g_pipe) {
                        g_pw.set = g_pwx.jobs++ & 1;
                        g_pw.a_released = g_pw.a_done = g_pw.b_released = 0; g_pw.a_ok = 0;
                        g_pw.rel_mark = g_live.nrelease;
                        g_pwx.fifo[g_pwx.nfifo++] = (int)(g_pwc - g_pws);
                    }
                    g_pw_pending = 1;
                    pw_release_a();                        /* released before the present call (pw_release) */
                    if (g_ca.ahead && getenv("F117_COPY_AHEAD_LOG")) {
                        static int shown;
                        if (shown < 8 && (g_ca.busy || g_s2.scene || seek_target || !g_rlive_copy || !g_live.defer_release || wide_width() != g_pw.ww)) {
                            shown++;
                            fprintf(stderr, "[copy-ahead] not started: busy %d stage2 %d seek %d copy %d defer %d wide %d/%d\n", g_ca.busy, g_s2.scene != NULL, seek_target != 0,
                                    g_rlive_copy != NULL, g_live.defer_release, wide_width(), g_pw.ww);
                        }
                    }
                    if (!g_pwx.overlap_copy && copy_ahead_seek_ok(seek_target)) copy_ahead_start(&fresh, frames != NULL);
                    {   /* how far the clock goes in a pass: one refresh, or what the last pass took where pictures come more slowly */
                        const uint64_t gone = H.m.cpu.icount - g_ontime.last_clock;
                        g_ontime.last_clock = H.m.cpu.icount;
                        g_ontime.step = gone > g_frame_ips * 3 / 2 && gone < g_frame_ips * 4 ? gone : g_frame_ips * (player ? (uint64_t)replay_x4 : 4) / 4;
                        if (!seek_target && !paused && (!replay_frame_clocks || g_ontime.mode == 2)) copy_ontime_start(&fresh, frames != NULL, g_ontime.step);
                    }
                }
            } else {
                if (H.m.ips && !H.frame.text) drawfeed_flush_stale(&g_feed, H.m.cpu.icount, H.m.ips / 8);
                drawlive_update(&g_live, &g_feed);
                got = drawlive_present_interp(&g_live, &H.m, &H.frame);
                flight_copy = g_live.shown_copy;
                g_fine = remaster_apply(g_live.shown_hi);
                const drawlive_step *a, *b;
                drawlive_steps(&g_live, &a, &b);
                if (a && b) {
                    const double span = b->end > a->end ? (double)(b->end - a->end) : 0;
                    older = a->seq; newer = b->seq;
                    t_shown = span > 0 ? ((double)H.m.cpu.icount - (double)b->end) / span : 0.0;
                }
            }
            g_presented += (uint64_t)got;
        }
        if (g_loop_timing) g_lt_build += (g_sf_t[2] = SDL_GetTicksNS()) - lt_build0;
        const uint64_t lt_upload0 = g_loop_timing ? SDL_GetTicksNS() : 0;
        int w, h, wide = 0;
        SDL_Texture *show = tex;
        if (g_replay && !H.frame.text) {
            pal_note(&g_pal_shown, H.frame.dac);
            if (H.m.scan_valid) pal_note(&g_pal_scanned, H.m.scan_dac);
        }
        /* R97: the 4:3 framing holds the loading screen too. Its first pictures cost the same to compose (the render copy builds its
         * model templates on first sight), and without the hold the game ran on in real time while the main thread spent about 90 ms
         * on each: 0.7 to 0.8 s of game time dropped as the mission started. */
        const int want_start_hold = !start_hold_disabled() && g_vgame_start_hold && g_remaster && g_scale >= 1 &&
                                    !compose_skipped() && g_hold_w > 0 && g_hold_h > 0;
        if (g_vgame_start_hold && (!g_hook_flight || H.frame.text || compose_skipped() || (H.m.ips && H.m.cpu.icount - g_vgame_start_icount > H.m.ips * 3)))
            g_vgame_start_hold = 0;
        if (flight_clear && g_fine && !(want_start_hold && g_vgame_start_hold)) {
            /* VGAME clears the scanned page before leaving for debriefing.
             * A finished render job can still carry the last flight scene. */
            present_capture(&H.m, &H.frame);
            g_fine = NULL;
            got = 0;
        }
        const maclook_shot *mac = NULL;                       /* the Macintosh graphics (R144): Original shows its whole picture */
        if (maclook_on() && !g_replay && !H.frame.text) mac = maclook_original(&H.m, replay != NULL);
        if (mac) {
            maclook_fill(mac, H.frame.dac, H.m.mem + ((uint32_t)g_vgame_ds << 4), H.m.cpu.icount, H.m.ips, pixels);
            w = MACLOOK_W; h = MACLOOK_H;
            g_due_tex.w = w; g_due_tex.h = h;
            if (!g_rashader) upload_due(tex, pixels, &g_due_tex.w, &g_due_tex.h);
            g_fine = NULL;                                    /* (the hash, the shots and the filters below read `pixels`) */
        } else if (g_fine && tex_fine && !H.frame.text) {    /* the finer picture, with the frame's palette */
            w = 320 * g_scale; h = 200 * g_scale;
            /* The wide composite already contains the centre, HUD and cockpit.
             * Converting and uploading a separate 4:3 texture here would be
             * unused work whenever that complete wide picture is displayed. */
            const int wide_ready = wide_make(ren, aspect);
            /* Extra scenery belongs to the render copy. The live scene can make
             * a valid wide picture before the first copy is available. */
            const int hold_ready = !want_start_hold || (vgame_start_ready(older, newer, t_shown) &&
                                                        ((flight_copy && (!g_ca2.on || g_start_copies >= START_COPIES_WARM)) ||
                                                         draw_distance_units(g_draw_choice) == 0));
            if (wide_ready && hold_ready) {
                g_vgame_start_hold = 0;
                show = g_wshow ? g_wshow : g_wtex; w = g_rw; h = g_wh; wide = 1;
            } else if (want_start_hold && g_vgame_start_hold && (!hold_ready || wide_width() > 0)) {
                w = g_hold_w; h = g_hold_h; show = tex;
            } else {
                if (want_start_hold && hold_ready) g_vgame_start_hold = 0;   /* 4:3: the first real picture is ready (and composed: it was not discarded) */
                if (!fine_ready) {
                    convert_fine(H.frame.dac, g_fine, fine_pixels, (size_t)w * h);
                    remaster_true_colour(fine_pixels, (size_t)w * h);
                }
                g_due_fine.w = w; g_due_fine.h = h;
                if (!(g_rashader && g_shader_all)) upload_due(tex_fine, fine_pixels, &g_due_fine.w, &g_due_fine.h);
                show = tex_fine;
            }
        } else if (want_start_hold && g_vgame_start_hold) {
            if (g_gpu && !g_pw_pending && !g_pw.busy) gpu_compose_warmup_pass(g_gpu);
            w = g_hold_w; h = g_hold_h; show = tex;
        } else {
            const uint64_t blink_ns = (paused ? pause_began : SDL_GetTicksNS()) - paused_ns;
            present_render(&H.frame, pixels, &w, &h, (int)((blink_ns / 266666666ull) & 1));
            g_due_tex.w = w; g_due_tex.h = h;
            if (!g_rashader) upload_due(tex, pixels, &g_due_tex.w, &g_due_tex.h);
            if (!g_hook_flight) { g_hold_w = w; g_hold_h = h; }
        }
        if (g_loop_timing) g_lt_upload += (g_sf_t[3] = SDL_GetTicksNS()) - lt_upload0;
        if (frame_hash_from && got && H.m.cpu.icount >= frame_hash_clock) {
            const uint32_t *px = crt_view(WIDE_IS(show) ? g_wpix : show == tex_fine ? fine_pixels : pixels, w, h);
            static uint32_t *shake_px; static size_t shake_n;
            const int sh_px = WIDE_IS(show) ? remaster_shake_px(w) : 0;
            if (sh_px > 0) {                            /* F117_REMASTER_SHAKE: the shot shows the jolt as the window does (the picture moved left, black at the right) */
                if (shake_n < (size_t)w * h) { free(shake_px); shake_px = (uint32_t *)malloc((size_t)w * h * 4); shake_n = shake_px ? (size_t)w * h : 0; }
                if (shake_px) { for (int r = 0; r < h; r++) { memcpy(shake_px + (size_t)r * w, px + (size_t)r * w + sh_px, (size_t)(w - sh_px) * 4); memset(shake_px + (size_t)r * w + (w - sh_px), 0, (size_t)sh_px * 4); } px = shake_px; }
            }
            uint64_t hash = 14695981039346656037ull;
            for (size_t i = 0; i < (size_t)w * h; ++i)
                hash = (hash ^ (px[i] & 0xFFFFFFu)) * 1099511628211ull;
            fprintf(stderr, "[present-hash] %llu %dx%d %016llx\n",
                    (unsigned long long)H.m.cpu.icount, w, h, (unsigned long long)hash);
        }
        /* F117_PRESENT_SHOTS=PREFIX (diagnostic): pictures just made ready for display.
         * Capture COUNT pictures per clock in the comma-separated FROM list, as PREFIX<icount>.ppm. */
        {
            static const char *shots, *next_from;
            static uint64_t from, left, count, step = 1, seen;
            static int shots_init, rows;
            if (!shots_init) {
                shots_init = 1; shots = getenv("F117_PRESENT_SHOTS");
                const char *f = getenv("F117_PRESENT_SHOTS_FROM"), *c = getenv("F117_PRESENT_SHOTS_COUNT");
                next_from = f;
                count = c ? strtoull(c, NULL, 0) : 60;
                const char *r = getenv("F117_PRESENT_SHOTS_ROWS");
                rows = r ? atoi(r) : 0;
                { const char *st = getenv("F117_PRESENT_SHOTS_STEP"); if (st && atoi(st) > 1) step = (uint64_t)atoi(st); }   /* every Nth picture */
                from = 0; left = count;
                if (next_from) {
                    char *end;
                    from = strtoull(next_from, &end, 0);
                    next_from = *end == ',' ? end + 1 : NULL;
                }
            }
            if (shots && left && H.m.cpu.icount >= from && (++seen % step) == 0) {
                if (getenv("F117_SHOT_STEPS")) {      /* diagnostic (Part A, 14 Nov 2026): the steps this picture is drawn between, and their end clocks, to pair a shot with the records of the draw calls that made it */
                    unsigned long long eo = 0, en = 0; int fo = 0, fn = 0;
                    for (int k = 0; k < DRAWLIVE_POOL; k++) {
                        if (g_live.step[k].seq == older && g_live.step[k].end) { eo = g_live.step[k].end; fo = 1; }
                        if (g_live.step[k].seq == newer && g_live.step[k].end) { en = g_live.step[k].end; fn = 1; }
                    }
                    fprintf(stderr, "[shot-steps] clock %llu older %llu end %llu%s newer %llu end %llu%s t %.6f\n", (unsigned long long)H.m.cpu.icount, (unsigned long long)older, eo, fo ? "" : "?", (unsigned long long)newer, en, fn ? "" : "?", t_shown);
                }
                static int shots_half = -1;
                if (shots_half < 0) shots_half = getenv("F117_PRESENT_SHOTS_HALF") != NULL;
                if (shots_half) {   /* F117_PRESENT_SHOTS_HALF=1 (diagnostic, for motion clips): every picture kept in memory at half size (2 x 2 averaged) and all written when COUNT are held, so the loop is not slowed by file writes */
                    static struct { uint64_t clock; uint8_t *rgb; int w, h; } held[4096]; static int nheld;
                    const uint32_t *px = crt_view(WIDE_IS(show) ? g_wpix : show == tex_fine ? fine_pixels : pixels, w, h);
            static uint32_t *shake_px; static size_t shake_n;
            const int sh_px = WIDE_IS(show) ? remaster_shake_px(w) : 0;
            if (sh_px > 0) {                            /* F117_REMASTER_SHAKE: the shot shows the jolt as the window does (the picture moved left, black at the right) */
                if (shake_n < (size_t)w * h) { free(shake_px); shake_px = (uint32_t *)malloc((size_t)w * h * 4); shake_n = shake_px ? (size_t)w * h : 0; }
                if (shake_px) { for (int r = 0; r < h; r++) { memcpy(shake_px + (size_t)r * w, px + (size_t)r * w + sh_px, (size_t)(w - sh_px) * 4); memset(shake_px + (size_t)r * w + (w - sh_px), 0, (size_t)sh_px * 4); } px = shake_px; }
            }
                    const int w2 = w / 2, h2 = (rows >= 2 && rows < h ? rows : h) / 2;
                    uint8_t *rgb = nheld < 4096 ? (uint8_t *)malloc((size_t)w2 * h2 * 3) : NULL;
                    if (rgb) {
                        for (int y = 0; y < h2; y++)
                            for (int x = 0; x < w2; x++) {
                                const uint32_t a = px[(size_t)(2 * y) * w + 2 * x], b = px[(size_t)(2 * y) * w + 2 * x + 1], c = px[(size_t)(2 * y + 1) * w + 2 * x], d = px[(size_t)(2 * y + 1) * w + 2 * x + 1];
                                uint8_t *o = rgb + ((size_t)y * w2 + x) * 3;
                                o[0] = (uint8_t)((((a >> 16) & 255) + ((b >> 16) & 255) + ((c >> 16) & 255) + ((d >> 16) & 255) + 2) / 4);
                                o[1] = (uint8_t)((((a >> 8) & 255) + ((b >> 8) & 255) + ((c >> 8) & 255) + ((d >> 8) & 255) + 2) / 4);
                                o[2] = (uint8_t)(((a & 255) + (b & 255) + (c & 255) + (d & 255) + 2) / 4);
                            }
                        held[nheld].clock = H.m.cpu.icount; held[nheld].rgb = rgb; held[nheld].w = w2; held[nheld].h = h2; nheld++;
                        left--;
                    } else left = 0;
                    if (!left) {
                        for (int k = 0; k < nheld; k++) {
                            char hp[900]; snprintf(hp, sizeof hp, "%s%llu.ppm", shots, (unsigned long long)held[k].clock);
                            FILE *hf = fopen(hp, "wb");
                            if (hf) { fprintf(hf, "P6\n%d %d\n255\n", held[k].w, held[k].h); fwrite(held[k].rgb, 1, (size_t)held[k].w * held[k].h * 3, hf); fclose(hf); }
                            free(held[k].rgb);
                        }
                        nheld = 0;
                    }
                } else {
                char path[900]; snprintf(path, sizeof path, "%s%llu.ppm", shots, (unsigned long long)H.m.cpu.icount);
                FILE *sf = fopen(path, "wb");
                if (sf) {
                    const uint32_t *px = crt_view(WIDE_IS(show) ? g_wpix : show == tex_fine ? fine_pixels : pixels, w, h);   /* as the window shows it: filters included */
                    fprintf(sf, "P6\n%d %d\n255\n", w, h);
                    for (int k = 0; k < w * h; k++) { const uint8_t rgb[3] = { (uint8_t)(px[k] >> 16), (uint8_t)(px[k] >> 8), (uint8_t)px[k] }; fwrite(rgb, 1, 3, sf); }
                    fclose(sf); left--;
                }
                }
                if (!left && next_from) {
                    char *end;
                    from = strtoull(next_from, &end, 0);
                    next_from = *end == ',' ? end + 1 : NULL;
                    seen = 0; left = count;
                }
            }
        }
        {   /* F117_TAB_SHOT_AT=CLOCK,CLOCK,... (test tooling): the Tab screenshot at those machine clocks, for replays (Tab itself is not recorded) */
            static int init; static uint64_t at[1024]; static int n_at, next;
            if (!init) { init = 1; const char *e = getenv("F117_TAB_SHOT_AT"); while (e && *e && n_at < 1024) { at[n_at++] = strtoull(e, (char **)&e, 0); if (*e == ',') e++; else break; } }
            while (next < n_at && H.m.cpu.icount >= at[next]) { next++; g_shot_now++; }
        }
        shot_finish(0);
        while (g_shot_now) {
            --g_shot_now;
            shot_finish(1);                                     /* the file before this one exists before its name is chosen */
            char path[1000], shown_name[200] = "";
            SDL_PathInfo info;
            const int legacy = (g_shot_legacy || getenv("F117_TAB_SHOT_AT")) && !g_pictures_dir[0] && !getenv("F117_SHOT_PNG");   /* an explicit --screenshots folder (or F117_SHOT_PNG, test tooling) always gets the new PNG names, replays included */
            if (legacy) {
                if (g_shots_dir[0]) SDL_CreateDirectory(g_shots_dir);
                snprintf(path, sizeof path, "%s/%s-clock%llu.bmp", g_shots_dir[0] ? g_shots_dir : ".", g_session_name[0] ? g_session_name : "replay", (unsigned long long)H.m.cpu.icount);
                for (unsigned suffix = 1; SDL_GetPathInfo(path, &info); ++suffix)
                    snprintf(path, sizeof path, "%s/%s-clock%llu-%u.bmp", g_shots_dir, g_session_name[0] ? g_session_name : "replay", (unsigned long long)H.m.cpu.icount, suffix);
            } else {
                /* Pictures\OpenNighthawk\OpenNighthawk 2026-11-07 15-30-12.png (a second one in the same second gets " (2)") */
                if (!g_pictures_dir[0] && g_portable) hostfiles_portable_pictures(g_pictures_dir, sizeof g_pictures_dir, g_base_dir);
                if (!g_pictures_dir[0]) { const char *pic = SDL_GetUserFolder(SDL_FOLDER_PICTURES); snprintf(g_pictures_dir, sizeof g_pictures_dir, "%sOpenNighthawk", pic ? pic : "./"); }
                SDL_CreateDirectory(g_pictures_dir);
                time_t now = time(NULL); struct tm *lt = localtime(&now);
                char stamp[64];
                snprintf(stamp, sizeof stamp, "OpenNighthawk %04d-%02d-%02d %02d-%02d-%02d", lt ? lt->tm_year + 1900 : 0, lt ? lt->tm_mon + 1 : 0, lt ? lt->tm_mday : 0, lt ? lt->tm_hour : 0, lt ? lt->tm_min : 0, lt ? lt->tm_sec : 0);
                snprintf(path, sizeof path, "%s/%s.png", g_pictures_dir, stamp);
                snprintf(shown_name, sizeof shown_name, "%s.png", stamp);
                for (unsigned suffix = 2; SDL_GetPathInfo(path, &info); ++suffix) {
                    snprintf(path, sizeof path, "%s/%s (%u).png", g_pictures_dir, stamp, suffix);
                    snprintf(shown_name, sizeof shown_name, "%s (%u).png", stamp, suffix);
                }
            }
            if (WIDE_IS(show) && g_gpu && gpu_tex_mode() == 1) {
                /* GPU presentation draws the compositor's texture without reading it back, so g_wpix still holds the last picture the CPU made
                 * (every Tab capture of a GPU flight was the same stale runway picture, 6 November): read the shown picture back for the shot */
                SDL_LockMutex(g_gpu_lock);
                gpu_compose_read_target(g_gpu, g_wpix);
                SDL_UnlockMutex(g_gpu_lock);
                if (show == g_mtex) over_pixels(g_wpix);
            }
            const uint32_t *px = crt_view(WIDE_IS(show) ? g_wpix : show == tex_fine ? fine_pixels : pixels, w, h);
            static uint32_t *shake_px; static size_t shake_n;
            const int sh_px = WIDE_IS(show) ? remaster_shake_px(w) : 0;
            if (sh_px > 0) {                            /* F117_REMASTER_SHAKE: the shot shows the jolt as the window does (the picture moved left, black at the right) */
                if (shake_n < (size_t)w * h) { free(shake_px); shake_px = (uint32_t *)malloc((size_t)w * h * 4); shake_n = shake_px ? (size_t)w * h : 0; }
                if (shake_px) { for (int r = 0; r < h; r++) { memcpy(shake_px + (size_t)r * w, px + (size_t)r * w + sh_px, (size_t)(w - sh_px) * 4); memset(shake_px + (size_t)r * w + (w - sh_px), 0, (size_t)sh_px * 4); } px = shake_px; }
            }
            int shot_w = w, shot_h = h;
            if (g_shader_used && g_rashader && !rashader_read(g_rashader, &px, &shot_w, &shot_h)) { shot_w = w; shot_h = h; }   /* what the window shows: the preset's last output */
            shot_save(px, shot_w, shot_h, path, shown_name, legacy);
        }
        SDL_FRect srcf = { 0, 0, (float)w, (float)h };
        g_wide_shown = wide;
        SDL_FRect dst = output_rect(ren, aspect);
        SDL_FRect dstv = dst;                                   /* the picture; dst stays the 4:3 shape the overlays use */
        if (wide) { SDL_Rect b; wide_rect(&b); dstv.x = (float)b.x; dstv.y = (float)b.y; dstv.w = (float)b.w; dstv.h = (float)b.h; }
        if (WIDE_IS(show)) { const int sh = remaster_shake_px(w); if (sh > 0) dstv.x -= (float)sh * dstv.w / (float)w; }   /* F117_REMASTER_SHAKE (opt-in) */
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        SDL_Texture *shader_tex = NULL;
        g_shader_used = 0;
        if (g_setup_hide && !g_set.open) {
            /* SETUP is being answered for the player: its text and calibration screens are not shown */
        } else if (g_rashader && (g_shader_all || (!WIDE_IS(show) && show != tex_fine)) &&   /* Remastered too, unless the player chose Original only */
                   (shader_tex = WIDE_IS(show) ? ((g_gpu && gpu_tex_mode() == 1)
                                                      ? rashader_frame_gpu(g_rashader, show, w, h, (int)SDL_lroundf(dstv.w), (int)SDL_lroundf(dstv.h))
                                                      : rashader_frame(g_rashader, g_wpix, w, h, (int)SDL_lroundf(dstv.w), (int)SDL_lroundf(dstv.h)))
                                             : rashader_frame(g_rashader, crt_view_cpu(show == tex_fine ? fine_pixels : pixels, w, h, 0), w, h, (int)SDL_lroundf(dstv.w), (int)SDL_lroundf(dstv.h))) != NULL) {
            /* the RetroArch preset, whichever picture is shown: drawn 1:1 into the picture's place */
            SDL_FRect at = { SDL_roundf(dstv.x), SDL_roundf(dstv.y), SDL_roundf(dstv.w), SDL_roundf(dstv.h) };
            SDL_RenderTexture(ren, shader_tex, NULL, &at);
            g_shader_used = 1;
        } else if (g_crt_gpu_state && crt_any_active()) {
            if (show == tex) upload_due(tex, pixels, &g_due_tex.w, &g_due_tex.h);
            if (tex_fine && show == tex_fine) upload_due(tex_fine, fine_pixels, &g_due_fine.w, &g_due_fine.h);
            float tw = 0.0f, th = 0.0f;
            SDL_GetTextureSize(show, &tw, &th);
            crt_gpu_uniforms u;
            u.dst_x = dstv.x; u.dst_y = dstv.y; u.dst_w = dstv.w; u.dst_h = dstv.h;
            u.uv_sx = (tw > 0.0f) ? (float)w / tw : 1.0f;
            u.uv_sy = (th > 0.0f) ? (float)h / th : 1.0f;
            u.texel_x = (tw > 0.0f) ? 1.0f / tw : 0.0f;
            u.texel_y = (th > 0.0f) ? 1.0f / th : 0.0f;
            u.crt_on = g_crt ? 1.0f : 0.0f;
            u.virt_lines = (float)g_crt_lines;
            u.scan_str = (float)g_crt_scanlines / 100.0f;
            u.beam = (float)g_crt_beam;
            u.mask_type = g_crt_mask ? (float)g_crt_mask_type : 0.0f;
            u.brightness = (float)g_crt_brightness / 100.0f;
            u.glow = g_crt_glow ? 1.0f : 0.0f;
            u.curve = (g_crt_curve == 1) ? 0.10f : (g_crt_curve == 2) ? 0.22f : 0.0f;
            SDL_SetGPURenderStateFragmentUniforms(g_crt_gpu_state, 0, &u, sizeof u);
            SDL_SetGPURenderState(ren, g_crt_gpu_state);
            SDL_RenderTexture(ren, show, &srcf, &dstv);
            SDL_SetGPURenderState(ren, NULL);
        } else {
            if (show == tex) upload_due(tex, pixels, &g_due_tex.w, &g_due_tex.h);
            if (tex_fine && show == tex_fine) upload_due(tex_fine, fine_pixels, &g_due_fine.w, &g_due_fine.h);
            SDL_RenderTexture(ren, show, &srcf, &dstv);
        }
        const int man_shown = manualview_is_open();
        if (!g_set.open && !ref_open && !man_shown) tabs_on = 0;
        if (g_set.open && tex_menu && !man_shown) {
            memset(menu_pixels, 0, sizeof menu_pixels);
            settings_render(&g_set, menu_pixels, 640, 400);
            if (tabs_on) keyref_tabs(0, g_menu_pad, menu_pixels, 640, 400);
            const char *shot = getenv("F117_MENU_SHOT");
            const char *shot_state=getenv("F117_MENU_SHOT_STATE");
            const int shot_ready=(!shot_state ||
                (!strcmp(shot_state,"audio") && g_set.page==SETTINGS_AUDIO) ||
                (!strcmp(shot_state,"advanced") && g_set.page==SETTINGS_ADVANCED) ||
                (!strcmp(shot_state,"controls") && g_set.page==SETTINGS_CONTROLS) ||
                (!strcmp(shot_state,"reset") && g_set.reset_all));
            if (shot && shot_ready) {
                FILE *sf = fopen(shot, "wb");
                if (sf) {
                    fprintf(sf, "P6\n640 400\n255\n");
                    for (int k = 0; k < 640 * 400; k++) {
                        const uint8_t rgb[3] = { (uint8_t)(menu_pixels[k] >> 16), (uint8_t)(menu_pixels[k] >> 8), (uint8_t)menu_pixels[k] };
                        fwrite(rgb, 1, 3, sf);
                    }
                    fclose(sf);
                }
            }
            SDL_UpdateTexture(tex_menu, NULL, menu_pixels, 640 * 4);
            SDL_RenderTexture(ren, tex_menu, NULL, &dst);
        }
        if ((g_sub.ready || g_subtitles) && !g_set.open && !ref_open && !man_shown && tex_menu) {      /* the radio call as text */
            const char *line = sub_text(&g_sub, (unsigned long)SDL_GetTicks());
            if (line) {
                memset(menu_pixels, 0, sizeof menu_pixels);
                draw_subtitle(menu_pixels, line);
                SDL_UpdateTexture(tex_menu, NULL, menu_pixels, 640 * 4);
                SDL_RenderTexture(ren, tex_menu, NULL, &dst);
            }
        }
        if (ref_open && tex_menu) {
            memset(menu_pixels, 0, sizeof menu_pixels);
            {   /* each remappable row shows the physical key that now sends its game key; blue when that is not the default */
                static char names[24][KEYREF_KEYS_CHARS + 1]; const char *bound[24] = { 0 }; int changed[24] = { 0 };
                int n; const keyref_row *rows = keyref_rows(ref_page, &n);
                for (int i = 0; i < n && i < 24; i++) {
                    const char *def = keyref_row_default(&rows[i]);
                    if (!def) continue;
                    const int shifted = !strncmp(def, "Shift+", 6);
                    const SDL_Scancode game = shifted ? SDL_SCANCODE_UNKNOWN : SDL_GetScancodeFromName(def), from = shifted ? game : remap_source(game);
                    char pads[96] = "";
                    int u = 0, controls = 0, defaults = 1;
                    for (int j = 0; j < g_npadkeys; j++) if (!shifted && g_padkeys[j].key == game && u < 80) { u += snprintf(pads + u, sizeof pads - (size_t)u, " + pad %d", g_padkeys[j].button); defaults = 0; }
                    for (int j = 0; j < g_jm.nkeys; j++) {               /* the controls bound to it (joy-keys), several allowed */
                        if (strcmp(g_jm.keys[j].key, def) || u >= 80) continue;
                        char d[64]; jm_source_describe(&g_jm.keys[j].src, d, sizeof d);
                        u += snprintf(pads + u, sizeof pads - (size_t)u, " + %s", d);
                        controls++;
                    }
                    if (controls) {                                     /* only the default gamepad bindings: not shown as changed */
                        joymap_config dflt; joymap_defaults(&dflt);
                        int nd = 0;
                        for (int k = 0; k < dflt.nkeys; k++) if (!strcmp(dflt.keys[k].key, def)) nd++;
                        for (int j = 0; j < g_jm.nkeys && defaults; j++) {
                            if (strcmp(g_jm.keys[j].key, def)) continue;
                            int k = 0;
                            while (k < dflt.nkeys && !(jm_source_equal(&dflt.keys[k].src, &g_jm.keys[j].src) && !strcmp(dflt.keys[k].key, def))) k++;
                            if (k == dflt.nkeys) defaults = 0;
                        }
                        if (controls != nd) defaults = 0;
                    } else {
                        joymap_config dflt; joymap_defaults(&dflt);
                        for (int k = 0; k < dflt.nkeys; k++) if (!strcmp(dflt.keys[k].key, def)) defaults = 0;   /* a default removed */
                    }
                    if (from == game && !pads[0] && defaults) continue;
                    snprintf(names[i], sizeof names[i], "%s%s", shifted ? rows[i].keys : from == SDL_SCANCODE_UNKNOWN ? "(no key)" : SDL_GetScancodeName(from), pads);
                    bound[i] = names[i]; changed[i] = !(from == game && defaults);
                }
                keyref_render_bind(ref_page, menu_pixels, 640, 400, ref_cursor, ref_wait, bound, changed);
            }
            if (tabs_on) keyref_tabs(1, g_menu_pad, menu_pixels, 640, 400);
            const char *rshot = getenv("F117_MENU_SHOT");
            if (rshot && getenv("F117_REF_AUTOTEST")) {
                FILE *sf = fopen(rshot, "wb");
                if (sf) {
                    fprintf(sf, "P6\n640 400\n255\n");
                    for (int k = 0; k < 640 * 400; k++) {
                        const uint8_t rgb[3] = { (uint8_t)(menu_pixels[k] >> 16), (uint8_t)(menu_pixels[k] >> 8), (uint8_t)menu_pixels[k] };
                        fwrite(rgb, 1, 3, sf);
                    }
                    fclose(sf);
                }
            }
            SDL_UpdateTexture(tex_menu, NULL, menu_pixels, 640 * 4);
            SDL_RenderTexture(ren, tex_menu, NULL, &dst);
        }
        if (man_shown && tex_menu) manualview_draw(ren, tex_menu, menu_pixels, &dst, tabs_on, g_menu_pad);
        if (live && g_setup_running && !g_setup_hide && tex_menu && !man_shown && g_ndev > 0 && g_dev[0].pad) {   /* SETUP's questions from the couch (couch.h) */
            memset(menu_pixels, 0, sizeof menu_pixels);
            draw_note(menu_pixels, couch_setup_hint(g_setup_yn));
            SDL_UpdateTexture(tex_menu, NULL, menu_pixels, 640 * 4);
            SDL_RenderTexture(ren, tex_menu, NULL, &dst);
        }
        if ((g_shot_note_on || g_shot_note == MAC_FILES_NOTE) && g_shot_note && SDL_GetTicks() < g_shot_note_until && tex_menu) {
            memset(menu_pixels, 0, sizeof menu_pixels);
            draw_note(menu_pixels, g_shot_note);
            SDL_UpdateTexture(tex_menu, NULL, menu_pixels, 640 * 4);
            SDL_RenderTexture(ren, tex_menu, NULL, &dst);
        }
        if (g_pipe && !g_a_new) pw_wait_a();     /* no picture was planned this iteration: the setup still running is the previous one's */
        pw_release_ex(1);
        if (frames) scene_shown = wide || (tex_fine && show == tex_fine);
        const uint64_t lt_pr0 = SDL_GetTicksNS();
        g_cost_ns = lt_pr0 - g_iter_ns;                         /* everything this iteration did before presenting: the machine, the picture, the upload */
        const uint64_t wm_cyc = work_meter_on && got ? thread_cycles() - g_iter_cyc : 0;
        {   /* F117_SHOWN_LOG=FILE (diagnostic, tools/shown_flicker.py): what the window is about to show, one line a picture: the clock, which picture it is, its plan, and the
             * mean brightness of 16 x 9 fields of the finished window (every filter included), so a flash that no captured picture has can be found. F117_SHOWN_FROM: the first clock. */
            static FILE *shown_log; static int shown_init; static uint64_t shown_from;
            if (!shown_init) { shown_init = 1; const char *e = getenv("F117_SHOWN_LOG"), *f = getenv("F117_SHOWN_FROM"); if (e && *e) shown_log = fopen(e, "w"); if (f) shown_from = strtoull(f, NULL, 10); }
            if (shown_log && H.m.cpu.icount >= shown_from) {
                SDL_Surface *raw = SDL_RenderReadPixels(ren, NULL), *sf = raw ? SDL_ConvertSurface(raw, SDL_PIXELFORMAT_XRGB8888) : NULL;
                fprintf(shown_log, "%llu %.3f %s %dx%d at %.1f,%.1f,%.1f,%.1f got %d kind %d%s t %.3f %llu-%llu", (unsigned long long)H.m.cpu.icount, (double)SDL_GetTicksNS() / 1e6,
                        WIDE_IS(show) ? "wide" : show == tex_fine ? "fine" : "vga", w, h, dstv.x, dstv.y, dstv.w, dstv.h, got, (int)g_live.diag_kind, g_live.shown_copy ? "c" : "-", g_live.diag_t,
                        (unsigned long long)g_live.diag_older, (unsigned long long)g_live.diag_newer);
                if (sf) for (int by = 0; by < 9; by++) for (int bx = 0; bx < 16; bx++) {
                    uint64_t sum = 0, n = 0;
                    for (int y = by * sf->h / 9; y < (by + 1) * sf->h / 9; y += 2) {
                        const uint32_t *px = (const uint32_t *)((const uint8_t *)sf->pixels + (size_t)y * sf->pitch);
                        for (int x = bx * sf->w / 16; x < (bx + 1) * sf->w / 16; x += 3) { const uint32_t q = px[x]; sum += (q >> 16 & 255) + (q >> 8 & 255) + (q & 255); n++; }
                    }
                    fprintf(shown_log, " %.2f", n ? (double)sum / (3.0 * (double)n) : 0.0);
                }
                fprintf(shown_log, "\n");
                SDL_DestroySurface(sf); SDL_DestroySurface(raw);
            }
        }
        if (g_script_shot[0]) { SDL_Surface *sf = SDL_RenderReadPixels(ren, NULL); if (sf) { SDL_SaveBMP(sf, g_script_shot); SDL_DestroySurface(sf); } g_script_shot[0] = 0; }
        SDL_RenderPresent(ren);
        returned_ns = SDL_GetTicksNS();
        present_ns = returned_ns - lt_pr0;
        if (shown_plan) plan_age_ns = lt_pr0 + present_ns - shown_plan;
        g_lt_present += present_ns;
        if (work_meter_on && got) work_meter_frame_cyc((double)g_cost_ns / 1e6, (double)frame_wait_ns / 1e6, wm_cyc);
        static uint64_t slow_frame_ns = 0;
        if (slow_frame_trace && !slow_frame_ns) { const char *e = getenv("F117_SLOW_FRAME_MS"); slow_frame_ns = (uint64_t)((e ? atof(e) : 12.0) * 1e6); if (!slow_frame_ns) slow_frame_ns = 1; }
        if (slow_frame_trace && got && g_cost_ns >= slow_frame_ns)
            fprintf(stderr, "[slow-frame] clock %llu segments: to the step's end %.3f, to the build %.3f, build %.3f, upload %.3f, to the present %.3f; total %.3f ms, worker wait %.3f, render copy %.3f, machine step %.3f, of it draw-feed collection %.3f; copy phases: slice %.1f, done %.1f, begin %.1f, pair %.1f, blend %.1f, s2 block %.1f, commit_rerun %.1f, live_commit %.1f\n",
                    (unsigned long long)H.m.cpu.icount,
                    (double)(g_sf_t[0] - g_iter_ns) / 1e6, (double)(g_sf_t[1] - g_sf_t[0]) / 1e6, (double)(g_sf_t[2] - g_sf_t[1]) / 1e6, (double)(g_sf_t[3] - g_sf_t[2]) / 1e6, (double)(lt_pr0 - g_sf_t[3]) / 1e6,
                    (double)g_cost_ns / 1e6,
                    (double)frame_wait_ns / 1e6, (double)frame_copy_ns / 1e6, (double)g_iter_run_ns / 1e6, (double)g_iter_collect_ns / 1e6,
                    g_ph[0], g_ph[1], g_ph[2], g_ph[3], g_ph[4], g_ph[5], g_ph[6], g_ph[7]);
        if (slow_frame_trace && got && g_cost_ns >= slow_frame_ns && g_loop_timing)   /* this pass's build steps (F117_LOOP_TIMING), the rest of the build unnamed */
            fprintf(stderr, "[slow-frame] build steps: collect %.3f, wait %.3f, apply %.3f, publish and plan %.3f, copy %.3f, other %.3f ms\n",
                    (double)(g_bt[0] - g_bt_pass0[0]) / 1e6, (double)(g_bt[1] - g_bt_pass0[1]) / 1e6, (double)(g_bt[2] - g_bt_pass0[2]) / 1e6,
                    (double)(g_bt[3] - g_bt_pass0[3]) / 1e6, (double)(g_bt[4] - g_bt_pass0[4]) / 1e6,
                    (double)((g_sf_t[2] - g_sf_t[1]) - (g_bt[0] - g_bt_pass0[0]) - (g_bt[1] - g_bt_pass0[1]) - (g_bt[2] - g_bt_pass0[2]) - (g_bt[3] - g_bt_pass0[3]) - (g_bt[4] - g_bt_pass0[4])) / 1e6);
    picture_not_ready:                                        /* (a late picture: nothing was built or shown this pass; the machine runs on) */
        {   /* the log's health lines (runhealth.h): game time dropped because the machine fell behind the wall clock, outside seeks */
            static uint64_t disc_seen;
            if (discarded_clocks > disc_seen && !seek_target && H.m.ips) runhealth_behind(&g_health, (double)(discarded_clocks - disc_seen) * 1000.0 / (double)H.m.ips);
            disc_seen = discarded_clocks;
            char hl[320];
            if (runhealth_tick(&g_health, SDL_GetTicksNS(), H.m.cpu.icount, H.m.ips, hl, sizeof hl - 1)) { strcat(hl, "\n"); bgwrite_line(&g_bgw, stderr, hl); }
        }
        if (g_loop_timing) {                                  /* F117_LOOP_TIMING: where the loop's wall time goes, every 2 s */
            const uint64_t now = SDL_GetTicksNS();
            if (!g_lt_last) { g_lt_last = now; g_lt_icount = H.m.cpu.icount; g_lt_disc = discarded_clocks; }
            if (now - g_lt_last >= 2000000000ull) {
                fprintf(stderr, "[loop] wall %.1f s: icount +%.0fM (discarded +%.0fM); run %.0f ms, build %.0f ms, upload %.0f ms, present %.0f ms, other %.0f ms, %u iterations; hooks: opl %.0f ms (%llu), speaker %.0f ms (%llu), vsync %.0f ms (%llu)\n",
                        (double)(now - start_ns) / 1e9, (double)(H.m.cpu.icount - g_lt_icount) / 1e6, (double)(discarded_clocks - g_lt_disc) / 1e6,
                        (double)g_lt_run / 1e6, (double)g_lt_build / 1e6, (double)g_lt_upload / 1e6,
                        (double)g_lt_present / 1e6, (double)(now - g_lt_last - g_lt_run - g_lt_build - g_lt_upload - g_lt_present) / 1e6, g_lt_iter,
                        1e3 * (double)g_lt_hook[0] / (double)SDL_GetPerformanceFrequency(), (unsigned long long)g_lt_calls[0],
                        1e3 * (double)g_lt_hook[1] / (double)SDL_GetPerformanceFrequency(), (unsigned long long)g_lt_calls[1],
                        1e3 * (double)g_lt_hook[2] / (double)SDL_GetPerformanceFrequency(), (unsigned long long)g_lt_calls[2]);
                fprintf(stderr, "[loop]   build per frame: collect %.2f ms, wait for the worker %.2f, apply the picture %.2f, publish and plan %.2f, the copy %.2f\n",
                        (double)g_bt[0] / 1e6 / (g_lt_iter ? g_lt_iter : 1), (double)g_bt[1] / 1e6 / (g_lt_iter ? g_lt_iter : 1), (double)g_bt[2] / 1e6 / (g_lt_iter ? g_lt_iter : 1),
                        (double)g_bt[3] / 1e6 / (g_lt_iter ? g_lt_iter : 1), (double)g_bt[4] / 1e6 / (g_lt_iter ? g_lt_iter : 1));
                memset(g_bt, 0, sizeof g_bt);
                memset(g_lt_hook, 0, sizeof g_lt_hook); memset(g_lt_calls, 0, sizeof g_lt_calls);
                for (int pass = 0; pass < 4 && g_lt_nslow; pass++) {          /* the places slow slices ended, most first */
                    int best = 0;
                    for (int k = 1; k < g_lt_nslow; k++) if (g_lt_slow[k].n > g_lt_slow[best].n) best = k;
                    if (!g_lt_slow[best].n) break;
                    fprintf(stderr, "[loop]   slow slices ended at %04X:%04X (%05X) x%u\n", g_lt_slow[best].cs, g_lt_slow[best].ip, g_lt_slow[best].lin, g_lt_slow[best].n);
                    g_lt_slow[best].n = 0;
                }
                g_lt_nslow = 0;
                g_lt_last = now; g_lt_icount = H.m.cpu.icount; g_lt_disc = discarded_clocks;
                g_lt_run = g_lt_build = g_lt_upload = g_lt_present = 0; g_lt_iter = 0;
            }
            g_lt_iter++;
        }
        /* Compare live machine state across renderer modes at fixed replay
         * intervals so a final hash mismatch can be localized before shutdown. */
        if (g_replay && H.m.log) {
            static int hash_interval_read;
            static uint64_t hash_interval, next_hash;
            if (!hash_interval_read) {
                const char *value = getenv("F117_REPLAY_HASH_EVERY");
                if (value) hash_interval = strtoull(value, NULL, 10);
                const char *from = getenv("F117_REPLAY_HASH_FROM");
                next_hash = from ? strtoull(from, NULL, 10) : hash_interval;
                hash_interval_read = 1;
            }
            const uint64_t clock = H.m.cpu.icount;
            if (hash_interval && clock >= next_hash) {
                fprintf(H.m.log, "[replay-hash] clock %llu hash %016llx\n",
                        (unsigned long long)clock, (unsigned long long)machine_state_hash(&H.m));
                uint64_t ram = 1469598103934665603ull;
                for (size_t i = 0; i < MEM_SIZE; i++)
                    ram = (ram ^ H.m.mem[i]) * 1099511628211ull;
                fprintf(H.m.log, "[replay-state] %llu ram %016llx io %016llx ip %04x flags %04x scan %llu/%llu\n",
                        (unsigned long long)clock, (unsigned long long)ram,
                        (unsigned long long)H.m.io_hash, (unsigned)H.m.cpu.ip, (unsigned)H.m.cpu.flags,
                        (unsigned long long)H.m.scan_frame, (unsigned long long)H.m.scan_time);
                const uint64_t until_next = hash_interval - clock % hash_interval;
                if (until_next > UINT64_MAX - clock) hash_interval = 0;
                else next_hash = clock + until_next;
            }
        }
        if (g_present_log && !display_logged) {
            int width = 0, height = 0, vsync = 0;
            const SDL_DisplayMode *mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win));
            SDL_GetCurrentRenderOutputSize(ren, &width, &height);
            SDL_GetRenderVSync(ren, &vsync);
            fprintf(g_present_log, "# display renderer=%s output=%dx%d refresh=%.6f vsync=%d scale=%d fullscreen=%d foreground=%d\n",
                    SDL_GetRendererName(ren), width, height, mode ? mode->refresh_rate : 0.0, vsync, g_scale,
                    (SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN) != 0, window_is_foreground(win));
            if (!(player && fixed_hz) && mode && mode->refresh_rate >= 10) g_frame_ips = (uint64_t)((double)H.m.ips / mode->refresh_rate);
            display_logged = 1;
        }
        if (g_present_log && !picture_skipped) {              /* when the frame went out, and what it showed (a skipped pass showed nothing) */
            const Uint64 logged = SDL_GetTicksNS();
            if (frames) {
                fprintf(frames, "%llu,%llu,%llu,%llu,%llu,%llu,%llu,%d,%u,%.6f,%d,%d,%d,%llu,%llu\n",
                        logged - start_ns, shown_id, game_ns, shown_copy, sync_ns, present_ns,
                        plan_age_ns, seek_target != 0,
                        g_health.dry_all, g_health.behind_all_ms, g_vgame_start_hold != 0,
                        scene_shown, flight_clear, returned_ns ? returned_ns - start_ns : 0, view_clock);
                game_ns = sync_ns = 0;
            }
            fprintf(g_present_log, "%llu %llu %llu %llu %.6f %d %llu\n", (unsigned long long)(logged - start_ns),
                    (unsigned long long)H.m.cpu.icount, (unsigned long long)older, (unsigned long long)newer, t_shown, got, (unsigned long long)g_cost_ns);
        }
        /* Roland chosen in the game with no MIDI output: say so once, rather
         * than play an unexplained silence. */
        if (H.roland_unheard == 1) {
            H.roland_unheard = 2;
            static const char *msg = "Roland music has no output: in f117a.ini set roland = munt and mt32-roms to "
                                     "the folder with your MT-32 ROMs"
#ifdef _WIN32
                                     ", or roland = windows (Windows MIDI)"
#else
                                     ", or connect a MIDI synthesizer and set roland = port"
#endif
                                     ;
            fputs(msg, stderr);
            fputc(10, stderr);
            SDL_SetWindowTitle(win, "F-117A - no Roland output: set roland in f117a.ini");
        }
    }

    {   /* the log's health summary (runhealth.h) */
        char hl[320];
        runhealth_summary(&g_health, (double)(SDL_GetTicksNS() - start_ns) / 1e9, hl, sizeof hl);
        fprintf(stderr, "%s\n", hl);
    }
    if (g_tb_checks) fprintf(stderr, "[taskbar] checked %u times while the game was full screen and in front; on top of it %u times\n", g_tb_checks, g_tb_over);
    maclook_quit();
    preload_stop(&pre);
    if (SDL_GetAtomicInt(&pre.rounds)) fprintf(stderr, "[preload] %.1f MB of the program, %.1f MB of the game's files; the last of %d rounds took %.0f ms\n", (double)pre.program / 1e6, (double)pre.game / 1e6, SDL_GetAtomicInt(&pre.rounds), pre.ms);
    copy_ahead_drain();
    if (g_ca.thread) { g_ca.quit = 1; SDL_SignalSemaphore(g_ca.go); SDL_WaitThread(g_ca.thread, NULL); g_ca.thread = NULL; }
    for (int s = 0; s < 2; s++) {
        if (g_ca2.slot[s].thread) {
            g_ca2.slot[s].quit = 1; SDL_SignalSemaphore(g_ca2.slot[s].go);
            SDL_WaitThread(g_ca2.slot[s].thread, NULL); g_ca2.slot[s].thread = NULL;
        }
        if (g_ca2.slot[s].go) SDL_DestroySemaphore(g_ca2.slot[s].go);
        if (g_ca2.slot[s].done) SDL_DestroySemaphore(g_ca2.slot[s].done);
    }
    for (int k = 0; k < PAR_HELPERS; k++)
        if (g_cpar2[k].thread) {
            g_cpar2[k].quit = 1; SDL_SignalSemaphore(g_cpar2[k].go);
            SDL_WaitThread(g_cpar2[k].thread, NULL); g_cpar2[k].thread = NULL;
            SDL_DestroySemaphore(g_cpar2[k].go); SDL_DestroySemaphore(g_cpar2[k].done);
        }
    drawlive_collector_stop(&g_live);
    if (g_pwx.thread) {
        if (g_pipe) {
            pw_wait_a();
            for (int i = 0; i < 2; i++) pw_release_ex(1);
            for (int i = 0; i < g_pwx.nfifo; i++) if (g_pws[g_pwx.fifo[i]].b_released) SDL_WaitSemaphore(g_pwx.done);
            g_pwx.quit = 1;
            SDL_SignalSemaphore(g_pwx.sgo);
            SDL_WaitThread(g_pwx.sthread, NULL);
        } else {
            pw_release();
            if (g_pw.busy && !g_pw_done_taken) SDL_WaitSemaphore(g_pwx.done);
            g_pwx.quit = 1;
        }
        SDL_SignalSemaphore(g_pwx.go);
        SDL_WaitThread(g_pwx.thread, NULL);
    }
    if (g_pic.thread) { g_pic.quit = 1; SDL_SignalSemaphore(g_pic.go); SDL_WaitThread(g_pic.thread, NULL); g_pic.thread = NULL; }
    for (int k = 0; k < PAL_HELPERS; k++)
        if (g_pal[k].thread) {
            g_pal[k].quit = 1;
            SDL_SignalSemaphore(g_pal[k].go);
            SDL_WaitThread(g_pal[k].thread, NULL);
        }
    for (int k = 0; k < PAR_HELPERS; k++) {
        if (g_cpar[k].thread) {
            g_cpar[k].quit = 1;
            SDL_SignalSemaphore(g_cpar[k].go);
            SDL_WaitThread(g_cpar[k].thread, NULL);
        }
        if (g_par[k].thread) {
            g_par[k].quit = 1;
            SDL_SignalSemaphore(g_par[k].go);
            SDL_WaitThread(g_par[k].thread, NULL);
        }
    }
    bgwrite_stop(&g_bgw);
    if (H.record) fclose(H.record);
    gpu_compose_finish_profile(g_gpu);
    if (input_times) { fclose(input_times); input_times = NULL; }
    if (frames) fclose(frames);
    if (g_present_log) fclose(g_present_log);
    inputlog_close(player);
    if (H.m.log) {
        /* The same summary line f117run prints, so a session can be
         * checked against a headless replay of its log. */
        const uint64_t hsh = machine_state_hash(&H.m);
        fprintf(H.m.log, "stopped at icount %llu; program %s; final hash %016llx\n",
                (unsigned long long)H.m.cpu.icount, dos_current_program(&H.m), (unsigned long long)hsh);
        recomp_report(&H.m, H.m.log);
        if (g_replay)
            fprintf(H.m.log, "[present] replay: %llu logic frames, %llu equal to the display at their close, %llu not; "
                    "%llu VGA frames presented from the replay, %llu of them in-between frames\n", (unsigned long long)g_live.frames,
                    (unsigned long long)g_live.exact, (unsigned long long)g_live.inexact, (unsigned long long)g_presented,
                    (unsigned long long)g_live.inbetweens);
        if (g_replay)
            fprintf(H.m.log, "[present] palettes: %d distinct presented, %d distinct scanned out (counted up to %d)\n",
                    g_pal_shown.n, g_pal_scanned.n, PAL_SET_MAX);
        if (g_rerun)
            fprintf(H.m.log, "[present] rerun: %llu in-between pictures drawn by the original on a copy, %llu fell back to "
                    "interpolation, %.0f instructions a copy\n", (unsigned long long)g_live.rerun_drawn,
                    (unsigned long long)g_live.rerun_fell_back,
                    g_live.rerun_drawn ? (double)g_live.rerun_insn / (double)g_live.rerun_drawn : 0.0);
    }
    recomp_shutdown(&H.m);
    machine_shutdown(&H.m);
    midiport_close(H.midi_out);
    if (H.m.log) fclose(H.m.log);
    if (audio_queue_log) fclose(audio_queue_log);
    if (audio_dump) fclose(audio_dump);
    if (g_host_accept) { if (fclose(g_host_accept)) H.audio_failed = 1; g_host_accept = NULL; }
    audio_destroy(H.audio);
    if (g_side) { if (getenv("F117_SOUND_LOG")) fprintf(stderr, "[sidecar] %llu requests (%llu failed), %llu ticks, %llu OPL writes\n", (unsigned long long)g_side_requests, (unsigned long long)g_side_failed, (unsigned long long)g_side_ticks, (unsigned long long)g_side_writes); sidecar_free(g_side); audio_destroy(g_side_audio); }
    if (g_rashader) { rashader_close(g_rashader); g_rashader = NULL; }
    shot_finish(1);
    shadermenu_free(&g_set.sm);
    manualview_quit();
    if (g_crt_gpu_state) { SDL_DestroyGPURenderState(g_crt_gpu_state); g_crt_gpu_state = NULL; }
    if (g_crt_gpu_shader && g_crt_gpu_dev) { SDL_ReleaseGPUShader(g_crt_gpu_dev, g_crt_gpu_shader); g_crt_gpu_shader = NULL; }
    if(getenv("F117_SETTINGS_TRACE"))fprintf(stderr,"[settings-exit] child=%d rc=%d\n",g_settings_child,H.audio_failed ? 1 : 0);
    SDL_Quit();
    return H.audio_failed ? 1 : 0;
}
