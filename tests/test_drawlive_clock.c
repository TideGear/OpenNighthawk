/* ROM-free playback-clock regression: the first replayed frame need not
 * have a usable predecessor. Its absence must not switch clock domains. */
#include "drawfeed.h"
#include "machine.h"
#include <stdio.h>
#include <string.h>

static drawlive r;
static machine_t m;
static present_frame f;
static char pair_token; /* planner checks presence only; it never reads the pairing */
static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "line %d: %s\n", __LINE__, #c); failures++; } } while (0)

static double position(const drawlive_plan *p)
{
    if (p->kind == PLAN_NEWER || p->kind == PLAN_REPLAY) return (double)p->newer;
    if (p->kind == PLAN_OLDER) return (double)p->older;
    return (double)p->older + p->t;
}

static void startup(int snapshots)
{
    memset(&r, 0, sizeof r);
    memset(&m, 0, sizeof m);
    m.ips = 60000000; m.video_mode = 0x13;
    m.nproc = 1; strcpy(m.procs[0].name, "VGAME.EXE");
    r.rerun = r.smooth = r.shown = 1;
    r.ia = -1; r.im = 0; r.ib = 1;
    r.ema = 4000000; r.pull_in = .05;
    r.step[0].seq = 1; r.step[0].end = 4000000;
    r.step[1].seq = 2; r.step[1].end = 8000000;
    r.picture_seq = 2; r.picture_end = 8000000;
    drawlive_plan p;
    m.cpu.icount = 12000000; /* publication can lag a close while the worker draws */
    CHECK(drawlive_plan_interp(&r, &m, &f, m.cpu.icount, &p));
    /* Frame 1 was unseeded: pair 1/2 is unavailable. Frame 3 now closes,
     * while the smoothed position still lies before the first valid pair. */
    r.ia = 0; r.im = 1; r.ib = 2;
    r.step[2].seq = 3; r.step[2].end = 12000000;
    r.step[2].pair = (interp_pairing *)&pair_token;
    r.step[1].have_compose = r.step[2].have_compose = snapshots;
    r.picture_seq = 3; r.picture_end = 12000000;
    double previous = 0;
    for (uint64_t clock = 14700000; clock <= 21000000; clock += 300000) {
        m.cpu.icount = clock;
        CHECK(drawlive_plan_interp(&r, &m, &f, clock, &p));
        const double at = position(&p);
        CHECK(at >= previous);
        CHECK(at >= 2 && at <= 3);
        CHECK(p.kind == PLAN_BETWEEN && p.sa == 1 && p.sb == 2);
        previous = at;
    }
}

static void static_hold_and_flush(void)
{
    static uint8_t fake_mem[0xB0000];
    memset(&r, 0, sizeof r);
    memset(&m, 0, sizeof m);
    m.mem = fake_mem;
    m.ips = 60000000; m.video_mode = 0x13;
    m.nproc = 1; strcpy(m.procs[0].name, "VGAME.EXE");
    r.shown = 1;
    r.picture = r.blank;
    r.picture_end = 1000000;
    /* Past ips/4: static matching VRAM stays current; any direct VRAM change drops immediately. */
    m.cpu.icount = r.picture_end + m.ips;
    memset(r.blank, 0x2A, sizeof r.blank);
    memset(m.mem + 0xA0000, 0x2A, 64000);
    CHECK(drawlive_current(&r, &m) == 1);
    m.mem[0xA0000 + 1234] = 0x0F;
    CHECK(drawlive_current(&r, &m) == 0);
    /* Presented open frame flushes after max_age and preserves next-frame compose capture. */
    static drawfeed feed;
    drawfeed_init(&feed, m.mem);
    drawfeed_set_rerun(&feed);
    const int32_t d44[5] = { 44, 64000, 0xA000, 0xA000, 0 };
    feed.obs.frame_phase(feed.obs.user, 1000000);
    feed.frame[feed.open].have_compose = 1;
    feed.obs.prim(feed.obs.user, 1001000, 'D', d44, 5);
    CHECK(feed.count == 0 && feed.presented == 1);
    CHECK(drawfeed_flush_stale(&feed, 1001000 + m.ips / 16, m.ips / 8) == 0);
    CHECK(drawfeed_flush_stale(&feed, 1001000 + m.ips / 8, m.ips / 8) == 1);
    CHECK(feed.count == 1 && feed.presented == 0 && feed.just_flushed == 1);
    CHECK(feed.frame[feed.head].snap.held);
    rerun_snap_swap(&feed.frame[feed.head].snap, &feed.next_snap);
    CHECK(feed.next_snap.held && !feed.frame[feed.head].snap.held);
    feed.obs.frame_phase(feed.obs.user, 1001000 + m.ips);
    CHECK(feed.just_flushed == 0);
    drawfeed_free(&feed);
}

/* R172: the game draws its moving map again before the view's composition: the frame that is open by then still gets its snapshot. */
static void map_first(void)
{
    static uint8_t mem[0x110000];
    static drawfeed feed;
    const int32_t d44[5] = { 44, 64000, 0xA000, 0xA000, 0 };
    for (int map = 0; map < 2; map++) {
        memset(&m, 0, sizeof m);
        m.mem = mem;
        drawfeed_init(&feed, mem);
        drawfeed_set_rerun(&feed);
        feed.obs.frame_phase(feed.obs.user, 1000000);
        feed.obs.prim(feed.obs.user, 1001000, 'D', d44, 5);
        feed.obs.frame_phase(feed.obs.user, 2000000);        /* the map's scene, before the composition */
        CHECK(feed.count == 1 && !feed.presented);
        feed.frame[feed.open].map_only = map;                /* (what the machine's state says in the game) */
        m.cpu.icount = 2100000;
        feed.obs.compose(feed.obs.user, &m);
        CHECK(feed.frame[feed.open].have_compose == map && !feed.have_next_snap);
        feed.obs.frame_phase(feed.obs.user, 2200000);        /* the view's scene: the same frame */
        CHECK(feed.count == 1 && feed.frame[feed.open].phases == 2 && feed.frame[feed.open].have_compose == map && !feed.frame[feed.open].map_only);
        CHECK(!map || feed.frame[feed.open].snap.m.cpu.icount == 2100000);
        drawfeed_free(&feed);
    }
}

int main(void)
{
    startup(1);
    startup(0);  /* copy unavailable: draw-list fallback uses the same clock */
    static_hold_and_flush();
    map_first();
    if (failures) return 1;
    puts("playback clock: startup, copy fallback, static stall hold, and a map drawn before the view OK");
    return 0;
}
