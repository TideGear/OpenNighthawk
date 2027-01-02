/* rerun.c - see rerun.h. */
#include "rerun.h"
#include "remaster_live.h"
#include "remaster_eval.h"
#include "remaster_scene.h"
#include "drawlist.h"
#include "map_marks.h"
#include "hud_overlay.h"
#include "hud_state.h"
#include "tls.h"
#include "hostsync.h"
#include "farsort.h"
extern unsigned g_decl[6];     /* remaster_live.c: why the native batch declined a pick (diagnostic) */
#include "observe.h"
#include "../recomp/recomp_rt.h"
#include "../fixes/fixes.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>          /* only for the sliced copy's fiber, below */
#endif

static int air_reach(void);   /* the aircraft reach, following Draw distance (below rerun_set_distance) */

/* R170 (owner, 30 Dec 2026): when the arrow reaches the edge of the moving map, the game draws the map again round a point ahead of the jet (3D11, 8462), and arrow, land and marks
 * jump by up to half the window. Remastered lets the map slide there in half a second. What the steps' own state says is all it needs: the centre [40B2], [40B4] is another one at
 * the same zoom ([40AE]), with the map on ([DF06] 0) in the cockpit ([368C]) in both steps. The copies of the steps that follow draw the map between (map_slide_set). */
/* What is left of a way of (dx, dy) after u of its steps: it starts and ends slowly. */
static void map_slide_left(double dx, double dy, int steps, double u, double *x, double *y)
{
    const double e = steps > 0 && u < steps ? u / steps : 1.0, left = 1.0 - e * e * (3.0 - 2.0 * e);
    *x = dx * left; *y = dy * left;
}
static void map_slide_take(rerun_snap *s, const machine_t *m)
{
    static struct { int valid, on; uint16_t x, y, zoom, step; uint64_t clock; } last;
    static struct { double dx, dy; uint16_t at; int steps; } slide;
    const uint8_t *ds = m->mem + (((uint32_t)m->cpu.seg[S_DS] << 4) & 0xFFFFF);
#define W(at_) ((uint16_t)(ds[at_] | ds[(at_) + 1] << 8))
    if ((size_t)(ds - m->mem) + 0x10000 > MEM_SIZE) { last.valid = 0; memset(&s->slide, 0, sizeof s->slide); return; }
    const uint16_t x = W(0x40B2), y = W(0x40B4), zoom = W(0x40AE), step = W(0x3D8E), rate = W(0x368E);
    const int on = W(0x368C) != 0 && W(0xDF06) == 0 && zoom <= 9;
#undef W
    if (!last.valid || m->cpu.icount < last.clock || (uint16_t)(step - last.step) > 2 || !on || !last.on || zoom != last.zoom) slide.steps = 0;
    else if (x != last.x || y != last.y) {
        double dx, dy;
        map_slide_left(slide.dx, slide.dy, slide.steps, (uint16_t)(step - slide.at), &dx, &dy);
        slide.dx = dx + (int16_t)(uint16_t)(last.x - x); slide.dy = dy + (int16_t)(uint16_t)(last.y - y);
        const double cell = (double)(1 << (10 - zoom));            /* a new centre is at most a window away; the training flight's jump across the map is not a way to slide */
        slide.at = step; slide.steps = rate < 4 || fabs(slide.dx) > 80.0 * cell || fabs(slide.dy) * 0.75 > 62.0 * cell ? 0 : (rate + 1) / 2;
    } else if ((uint16_t)(step - slide.at) >= slide.steps) slide.steps = 0;
    last.valid = 1; last.on = on; last.x = x; last.y = y; last.zoom = zoom; last.step = step; last.clock = m->cpu.icount;
    s->slide.dx = slide.dx; s->slide.dy = slide.dy; s->slide.at = slide.at; s->slide.steps = slide.steps;
}

void rerun_snap_take(rerun_snap *s, const machine_t *m)
{
    if (!s->mem) s->mem = (uint8_t *)malloc(MEM_SIZE);
    if (!s->fix_pending) s->fix_pending = malloc(fixes_pending_size());
    if (!s->mem || !s->fix_pending) { s->valid = 0; return; }
    s->m = *m;
    memcpy(s->mem, m->mem, MEM_SIZE);
    fixes_pending_save(s->fix_pending);
    s->held = 0;
    s->valid = 1;
    map_slide_take(s, m);
}

void rerun_snap_free(rerun_snap *s)
{
    free(s->mem);
    free(s->fix_pending);
    memset(s, 0, sizeof *s);
}

void rerun_snap_swap(rerun_snap *a, rerun_snap *b)
{
    static machine_t tm;              /* the machine structure is large: not on the stack */
    tm = a->m; a->m = b->m; b->m = tm;
    uint8_t *mem = a->mem; a->mem = b->mem; b->mem = mem;
    void *fix_pending = a->fix_pending; a->fix_pending = b->fix_pending; b->fix_pending = fix_pending;
    const int valid = a->valid; a->valid = b->valid; b->valid = valid;
    const int held = a->held; a->held = b->held; b->held = held;
    double *p[2][2] = { { &a->slide.dx, &b->slide.dx }, { &a->slide.dy, &b->slide.dy } };
    for (int k = 0; k < 2; k++) { const double keep = *p[k][0]; *p[k][0] = *p[k][1]; *p[k][1] = keep; }
    const uint16_t at = a->slide.at; a->slide.at = b->slide.at; b->slide.at = at;
    const int steps = a->slide.steps; a->slide.steps = b->slide.steps; b->slide.steps = steps;
}

void rerun_list_free(rerun_list *l)
{
    free(l->vals);
    free(l->rec);
    memset(l, 0, sizeof *l);
}

/* ---- the copy's observer ------------------------------------------------- */

static F117_TLS rerun_list *g_out;
static F117_TLS int g_done;            /* the frame closed: a phase after the present */
static F117_TLS int g_end_at_present;   /* per copy: with two copies in flight the other one's must not clear it (a copy at a blocking hold then ran to its limit, 25 ms, and was dropped) */
static rerun_collector g_collector;

/* F117_COPY_DRAW_LOG=FILE (diagnostic): every two-dimensional record each copy draws, one a line, under a line with the copy's step and its place between the two
 * steps ("copy CLOCK T"): the kind, the return addresses up the stack (who drew it), the values. What moves with T glides; what changes only from step to step
 * jumps (tools/hud_motion.py). F117_COPY_DRAW_FROM and F117_COPY_DRAW_UNTIL bound the steps' clocks. */
static uint16_t rd16(const uint8_t *mem, uint16_t seg, uint16_t off);
static F117_TLS FILE *g_draw_log;
static F117_TLS machine_t g_copy;
static F117_TLS unsigned long long g_shown_clock; static F117_TLS double g_shown_t;     /* the copy being made: its step's clock and its place between the two steps */
void rerun_copy_place(unsigned long long *clock, double *t) { *clock = g_shown_clock; *t = g_shown_t; }
static void draw_log_begin(uint64_t clock, double t)
{
    static int on = -1; static uint64_t from, until = ~0ull; static FILE *f;
    if (on < 0) {
        const char *e = getenv("F117_COPY_DRAW_LOG"), *a = getenv("F117_COPY_DRAW_FROM"), *b = getenv("F117_COPY_DRAW_UNTIL");
        if (a) from = strtoull(a, NULL, 10);
        if (b) until = strtoull(b, NULL, 10);
        f = e && *e ? fopen(e, "w") : NULL;
        on = f != NULL;
    }
    g_draw_log = on && clock >= from && clock < until ? f : NULL;
    if (g_draw_log) fprintf(f, "copy %llu %.4f\n", (unsigned long long)clock, t);
}
static void draw_log(char kind, const int32_t *v, int n)
{
    if (!strchr("NTSCWLHpmg", kind)) return;                             /* g: the exact place of the record after it (R155) */
    const uint16_t ss = g_copy.cpu.seg[S_SS], sp = g_copy.cpu.r[R_SP];
    uint16_t bp = g_copy.cpu.r[R_BP];
    fprintf(g_draw_log, "%c %04X:%04X", kind, rd16(g_copy.mem, ss, (uint16_t)(sp + 2)), rd16(g_copy.mem, ss, sp));
    for (int k = 0; k < 4 && bp >= sp; k++) { fprintf(g_draw_log, ",%04X", rd16(g_copy.mem, ss, (uint16_t)(bp + 2))); const uint16_t up = rd16(g_copy.mem, ss, bp); if (up <= bp) break; bp = up; }
    for (int k = 0; k < n && k < (kind == 'C' ? 12 : 64); k++) fprintf(g_draw_log, " %d", (int)v[k]);
    fprintf(g_draw_log, "\n");
}
/* The copy's camera, at its present: the view ([C0A6]), the camera's place ([B2B4], [B77E], [B788]) and angles ([E478], [C0A8], [B79C]), the zoom ([3D9E]), the object
 * followed ([DED4]) and its place ([DEC4], [DECA], [DED2]), the jet's place ([BA3C], [C056], [2DF4]), what rounding took from the camera's place, from the jet's and from the object's (x, y as [C0DE] counts it, height). */
static void draw_log_fracs(double eye[3], double own[3], double obj[3]);
static void draw_log_view(void)
{
    const uint8_t *q = g_copy.mem; const uint16_t ds = g_copy.cpu.seg[S_DS];
    double f[3], own[3], obj[3]; draw_log_fracs(f, own, obj);
#define L32(o) ((int32_t)((uint32_t)rd16(q, ds, (o)) | (uint32_t)rd16(q, ds, (uint16_t)((o) + 2)) << 16))
    fprintf(g_draw_log, "V %02X %d %d %d %u %u %u %d %04X %d %d %d %d %d %d %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f\n", rd16(q, ds, 0xC0A6), L32(0xB2B4), L32(0xB77E), (int16_t)rd16(q, ds, 0xB788), rd16(q, ds, 0xE478),
            rd16(q, ds, 0xC0A8), rd16(q, ds, 0xB79C), rd16(q, ds, 0x3D9E), rd16(q, ds, 0xDED4), L32(0xDEC4), L32(0xDECA), (int16_t)rd16(q, ds, 0xDED2), L32(0xBA3C), L32(0xC056),
            (int16_t)rd16(q, ds, 0x2DF4), f[0], f[1], f[2], own[0], own[1], own[2], obj[0], obj[1], obj[2]);
#undef L32
}

static void displays_now(uint64_t icount);
static void append(char kind, uint64_t icount, const int32_t *v, int n)
{
    if (!g_out || g_done) return;
    if (kind == 'P' && g_out->presented) { g_done = 1; return; }
    if (kind == 'D' && n >= 1 && v[0] == 44 && !g_out->presented) displays_now(icount);
    if (kind == 'Z' || kind == 'Y' || kind == 'J' || kind == 'I') return;   /* as drawfeed's steps keep them; P marks the phase */
    const size_t need = g_out->nvals + 4 + (size_t)n;
    if (need > g_out->cvals) {
        size_t cap = g_out->cvals ? g_out->cvals : 1 << 16;
        while (cap < need) cap *= 2;
        int32_t *vals = (int32_t *)realloc(g_out->vals, cap * sizeof *vals);
        if (!vals) return;
        g_out->vals = vals;
        g_out->cvals = cap;
    }
    if (g_draw_log) draw_log(kind, v, n);
    int32_t *p = g_out->vals + g_out->nvals;
    p[0] = kind; p[1] = n; p[2] = (int32_t)(uint32_t)icount; p[3] = (int32_t)(uint32_t)(icount >> 32);
    if (n) memcpy(p + 4, v, (size_t)n * sizeof *v);
    g_out->nvals = need;
    if (kind == 'D' && n >= 1 && v[0] == 44) {
        if (g_draw_log) draw_log_view();
        g_out->presented = 1;
        if (g_end_at_present && g_collector.end_hold && g_collector.end_hold(g_collector.user)) g_done = 1;
    }
}

static void on_vertex(void *u, uint64_t icount, const int32_t xf[3], const int32_t px[2], int range, uint16_t xf_at, uint16_t px_at)
{
    (void)u;
    const int32_t v[8] = { xf[0], xf[1], xf[2], px[0], px[1], range, xf_at, px_at };
    append('V', icount, v, 8);
}

static unsigned marker_audit_prim(uint64_t icount, char kind, const int32_t *v, int n);
static int marker_audit_on(void);
static const machine_t *rerun_marker_copy_machine(void);
static F117_TLS machine_t g_copy;
/* The cockpit's two displays, as they stand at the present (R167, Remastered's copies only). The game draws both on the work page and copies them to the screen at the
 * start of the next step (2F9D), so what a copy draws at its own place between two steps was never seen: the displays stood still for a step, and after a switch to the
 * TAC the screen stayed empty for one. The copy shows them with its own picture instead: the same two blits, just before the present. The left one only while it is the
 * TAC ([DF06] 1; the map is on the work page since the step before, its marks drawn by map_marks.c), the right one once its camera has drawn (BCEF, g_mfd_drawn).
 * F117_CLEAN_CUTS=0: as before. */
enum { DISPLAY_W = 77, DISPLAY_H = 60 };
static F117_TLS struct { int seen; int32_t from, to; } g_display[2];
static F117_TLS struct { int on, calling, drawn; uint16_t x, y; double px, py; } g_slide;      /* the map between two centres (map_slide_set): the whole map unit it is drawn round, and what the picture then moves by, in old pixels */
static F117_TLS int g_mfd_drawn;
static void display_copy_seen(const int32_t *v, int n)
{
    if (n >= 10 && v[0] == 1 && v[3] == 0 && v[2] == 110 && v[5] == 110 && v[1] == v[4] && v[6] == DISPLAY_W && v[7] == DISPLAY_H && (v[1] == 74 || v[1] == 169)) {
        const int k = v[1] == 169;
        g_display[k].seen = 1; g_display[k].from = v[8]; g_display[k].to = v[9];
    }
}
static void displays_now(uint64_t icount)
{
    if (!rerun_clean_cuts()) return;
    const uint8_t *mem = g_copy.mem;
    const uint32_t ds = (uint32_t)g_copy.cpu.seg[S_DS] << 4;
    static F117_TLS int32_t v[10 + DISPLAY_W * DISPLAY_H];
    for (int k = 0; k < 2; k++) {
        const int slide = !k && g_slide.drawn;                       /* the map on its way to a new centre: the land this copy has drawn, then the steps' marks */
        if (!g_display[k].seen || !(k ? g_mfd_drawn : slide || (mem[(ds + 0xDF06) & 0xFFFFF] | mem[(ds + 0xDF07) & 0xFFFFF] << 8) == 1)) continue;
        const int x = k ? 169 : 74;
        const int32_t head[10] = { 1, x, 110, 0, x, 110, DISPLAY_W, DISPLAY_H, g_display[k].from, g_display[k].to };
        memcpy(v, head, sizeof head);
        for (int y = 0; y < DISPLAY_H; y++) for (int i = 0; i < DISPLAY_W; i++) v[10 + y * DISPLAY_W + i] = mem[(((uint32_t)head[8] << 4) + 320u * (110 + y) + x + i) & 0xFFFFF];
        if (slide) {
            const int32_t g[GLIDE_WORDS] = { GLIDE_MAP, (int32_t)lround(g_slide.px * 256.0), (int32_t)lround(g_slide.py * 256.0) };
            append(GLIDE_RECORD, icount, g, GLIDE_WORDS);
        }
        append('C', icount, v, 10 + DISPLAY_W * DISPLAY_H);
        if (slide) {
            append(MAP_MARKS_RECORD, icount, NULL, 0);
            append(MAP_ARCS_RECORD, icount, NULL, 0);
        }
    }
}

static int map_prim(uint64_t icount, char kind, const int32_t *v, int n)      /* the cockpit map's marks (map_marks.h) */
{
    if (kind == 'C') display_copy_seen(v, n);
    int32_t mark[8];
    const int is = kind == 'C' || kind == 'N' ? map_marks_copy_prim(&g_copy, kind, v, n, mark) : 0;
    if (is == 1) append(kind, icount, mark, 8);
    if (is == 2) {
        append(kind, icount, v, n);
        append(MAP_MARKS_RECORD, icount, NULL, 0);
        append(MAP_ARCS_RECORD, icount, NULL, 0);
    }
    return is;
}
static void on_prim(void *u, uint64_t icount, char kind, const int32_t *v, int n) { (void)u; if (!map_prim(icount, kind, v, n)) append(kind, icount, v, n); }
static void on_prim_audit(void *u, uint64_t icount, char kind, const int32_t *v, int n)
{
    (void)u;
    marker_audit_prim(icount, kind, v, n);
    if (map_prim(icount, kind, v, n)) return;
    if (kind == 'N' && n == 7 && rerun_hud_markers_precise()) {
        int32_t tagged[INTERP_MARKER_WORDS];
        /* The projection context is set at this copy's B5DC entry. */
        if (rerun_hud_marker_record(rerun_marker_copy_machine(), v, tagged)) {
            append(kind, icount, tagged, INTERP_MARKER_WORDS);
            return;
        }
    }
    append(kind, icount, v, n);
}

static void on_phase(void *u, uint64_t icount) { (void)u; append('P', icount, NULL, 0); }

/* the same records the presentation's feed asks for (drawfeed.c), without page dumps */
static void on_copy_compose(void *u, machine_t *m);
static const f117_observer g_copy_obs = { .user = NULL, .frame_phase = on_phase, .compose = on_copy_compose, .vertex = on_vertex, .prim = on_prim,
                                          .sources = 1, .hud = 1, .bands = 1, .no_pixels = 1 };
static F117_TLS f117_observer g_copy_audit_obs;

/* ---- the copy -------------------------------------------------------------- */

static F117_TLS machine_t g_copy;
static F117_TLS uint8_t  *g_copy_mem;
static F117_TLS void     *g_pending;
static F117_TLS void     *g_fix_pending;
static F117_TLS void     *g_fix_after;
static F117_TLS machine_t g_before;
static F117_TLS uint8_t *g_before_mem;
static F117_TLS int g_blocked;
int rerun_clean_cuts(void)          /* R167: whole pictures at a view change, in Remastered (the collector is set for its copies only); F117_CLEAN_CUTS=0: as before */
{
    static int on = -1; if (on < 0) { const char *e = getenv("F117_CLEAN_CUTS"); on = !(e && atoi(e) == 0); }
    return on && g_collector.overlay_rect != NULL;
}

void (*rerun_note_to)(const char *text);
void rerun_note(const char *fmt, ...)
{
    char text[320];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    if (rerun_note_to) rerun_note_to(text);
    else fputs(text, stderr);
}

/* No DOS operation, including a chained call to its native stub, may touch
 * the host from a speculative draw. BIOS/device operations use the copy. */
static int clean_cut(machine_t *m)   /* 1: the copy ends here, with the picture it has presented */
{
    if (!rerun_clean_cuts() || !g_out || !g_out->presented || g_done || !g_collector.end_cut || !g_collector.end_cut(g_collector.user)) return 0;
    g_done = 1;
    m->exited = 1;
    m->cpu.stop_at = 0;
    return 1;
}
/* What the game does after the present to change the view or a display belongs to the next picture, not to this one: the copy ends at the door. 2F9D (the next step's
 * picture) clears the page for another view and loads its cockpit; 81E8 and 825D (the left and the right display's mode) change the buttons' lights a step before the
 * display itself. */
static int clean_cut_exec(machine_t *m)
{
    if (m->cpu.ip != 0x2F9D && m->cpu.ip != 0x81E8 && m->cpu.ip != 0x825D) return 0;
    if (m->cpu.ip == 0x2F9D && g_slide.calling) { m->cpu.r[R_SP] = (uint16_t)(m->cpu.r[R_SP] + 4); g_slide.calling = 0; return 1; }      /* back from map_slide_begin's call: its two words go */
    const uint16_t ds = m->cpu.seg[S_DS], to = rd16(m->mem, m->cpu.seg[S_SS], (uint16_t)(m->cpu.r[R_SP] + 2));
    if (m->cpu.ip == 0x2F9D ? rd16(m->mem, ds, 0xC0A6) != rd16(m->mem, ds, 0x2E7A) : rd16(m->mem, ds, 0x368C) && to != rd16(m->mem, ds, m->cpu.ip == 0x81E8 ? 0xDF06 : 0xE008)) clean_cut(m);
    return 1;
}
static int copy_int(cpu_t *c, uint8_t vec)
{
    if (vec == 0x21 || vec == 0xE3 || vec == 0x20) {
        /* The draw polls DOS's console status and reads its clock. These
         * services use only the copy's memory and emulated time. */
        const unsigned ah = c->r[R_AX] >> 8;
        if (vec != 0x20 && (ah == 0x0B || ah == 0x2C)) return dos_int_hook(c, vec);
        /* R167: a view change opens the new cockpit's picture at the start of the next step. The copy's own picture is finished by then: that is its end, not a failure. */
        if (machine_of(c) == &g_copy && clean_cut(machine_of(c))) return 1;
        static int reports;
        if (reports++ < 4) rerun_note("[rerun] blocked DOS vector %02X AX %04X at %04X:%04X\n", vec, c->r[R_AX], c->op_cs, c->op_ip);
        if (machine_of(c) == &g_copy) g_blocked = 1;
        machine_of(c)->exited = 1;
        c->stop_at = 0;
        return 1;
    }
    return dos_int_hook(c, vec);
}

static void copy_machine_init(machine_t *copy, uint8_t *mem, const rerun_snap *snap)
{
    *copy = snap->m;
    memcpy(mem, snap->mem, MEM_SIZE);
    copy->mem = mem;
    copy->cpu.mem = mem;
    copy->cpu.user = copy;
    copy->cpu.cover = NULL;
    copy->cpu.int_hook = copy_int;
    memset(copy->files, 0, sizeof copy->files);
    memset(&copy->hooks, 0, sizeof copy->hooks);
    copy->log = NULL;
    copy->on_input = NULL;
    copy->on_input_user = NULL;
    copy->opl_sched = NULL;
    copy->opl_sched_n = copy->opl_sched_i = copy->opl_sched_cap = 0;
    copy->trap_on = 0;
}

static uint16_t rd16(const uint8_t *mem, uint16_t seg, uint16_t off)
{
    const uint32_t a = ((uint32_t)seg << 4) + off;
    return (uint16_t)(mem[a & 0xFFFFF] | mem[(a + 1) & 0xFFFFF] << 8);
}

static void wr16(uint8_t *mem, uint16_t seg, uint16_t off, uint16_t v)
{
    const uint32_t a = ((uint32_t)seg << 4) + off;
    mem[a & 0xFFFFF] = (uint8_t)v;
    mem[(a + 1) & 0xFFFFF] = (uint8_t)(v >> 8);
}

static uint32_t rd32(const uint8_t *mem, uint16_t seg, uint16_t off)
{
    return rd16(mem, seg, off) | (uint32_t)rd16(mem, seg, (uint16_t)(off + 2)) << 16;
}

static void wr32(uint8_t *mem, uint16_t seg, uint16_t off, uint32_t v)
{
    wr16(mem, seg, off, (uint16_t)v);
    wr16(mem, seg, (uint16_t)(off + 2), (uint16_t)(v >> 16));
}

static int32_t lerp_i(int32_t d, double t) { const double x = d * t; return (int32_t)(x < 0 ? x - 0.5 : x + 0.5); }

int rerun_forward_view_at(const rerun_snap *a, const rerun_snap *b, double t, rerun_forward_view *view)
{
    if (!a->valid || !b->valid) return 0;
    const uint16_t da = a->m.cpu.seg[S_DS], db = b->m.cpu.seg[S_DS];
    if (rd16(a->mem, da, 0xC0A6) || rd16(b->mem, db, 0xC0A6)) return 0;
    static const uint16_t xy[] = { 0xBA3C, 0xC056 };
    for (int axis = 0; axis < 2; axis++) {
        const uint32_t from = rd16(a->mem, da, xy[axis]) | (uint32_t)rd16(a->mem, da, xy[axis] + 2) << 16;
        const uint32_t to = rd16(b->mem, db, xy[axis]) | (uint32_t)rd16(b->mem, db, xy[axis] + 2) << 16;
        view->eye[axis] = from + (uint32_t)lerp_i((int32_t)(to - from), t);
    }
    const uint16_t height = rd16(a->mem, da, 0x2DF4);
    const uint16_t height_b = rd16(b->mem, db, 0x2DF4);
    view->height = (int16_t)(uint16_t)(height + lerp_i((int16_t)(uint16_t)(height_b - height), t) + 24);
    for (int axis = 0; axis < 3; axis++) {
        const uint16_t offset = (uint16_t)(0x2DEE + 2 * axis);
        const uint16_t from = rd16(a->mem, da, offset), to = rd16(b->mem, db, offset);
        view->attitude[axis] = (int16_t)(uint16_t)(from + lerp_i((int16_t)(uint16_t)(to - from), t));
    }
    return 1;
}

/* a 16-bit value moved t of the way along the signed (wrapping) difference */
static void nudge16(uint8_t *dst, uint16_t ds, const uint8_t *amem, const uint8_t *bmem, uint16_t bds, uint16_t at, double t)
{
    const uint16_t va = rd16(amem, ds, at), vb = rd16(bmem, bds, at);
    wr16(dst, ds, at, (uint16_t)(va + lerp_i((int16_t)(uint16_t)(vb - va), t)));
}

static uint32_t nudge32(uint8_t *dst, uint16_t ds, const uint8_t *amem, const uint8_t *bmem, uint16_t bds, uint16_t at, double t)
{
    const uint32_t va = rd32(amem, ds, at), vb = rd32(bmem, bds, at);
    const uint32_t v = va + (uint32_t)lerp_i((int32_t)(vb - va), t);
    wr32(dst, ds, at, v);
    return v;
}

static int16_t sdiff(uint16_t a, uint16_t b) { return (int16_t)(uint16_t)(b - a); }

/* An orientation (heading, pitch and roll, 16-bit angles of a full turn) moved t of the way. The game keeps pitch within
 * a quarter turn, so a model that pitches through the vertical is stored as the same orientation spelled with heading
 * and roll half a turn away and the pitch reflected (psi + 8000h, 8000h - theta, phi + 8000h): each step then changes
 * heading and roll by nearly half a turn while the model barely moves. Moving each angle by its own shortest difference
 * would twist the model half a turn about the vertical between the two steps, so b is taken in whichever of the two
 * spellings is nearer a. */
static void att_between(uint16_t out[3], const uint16_t a[3], const uint16_t b[3], double t)
{
    uint16_t hb = b[0], pb = b[1], rb = b[2];
    const int direct = abs(sdiff(a[0], hb)) + abs(sdiff(a[1], pb)) + abs(sdiff(a[2], rb));
    const uint16_t h2 = (uint16_t)(hb + 0x8000), p2 = (uint16_t)(0x8000 - pb), r2 = (uint16_t)(rb + 0x8000);
    if (abs(sdiff(a[0], h2)) + abs(sdiff(a[1], p2)) + abs(sdiff(a[2], r2)) < direct) { hb = h2; pb = p2; rb = r2; }
    out[0] = (uint16_t)(a[0] + lerp_i(sdiff(a[0], hb), t));
    out[1] = (uint16_t)(a[1] + lerp_i(sdiff(a[1], pb), t));
    out[2] = (uint16_t)(a[2] + lerp_i(sdiff(a[2], rb), t));
}
static void nudge_att(uint8_t *dst, uint16_t ds, const uint8_t *amem, uint16_t ads, const uint8_t *bmem, uint16_t bds,
                      uint16_t hdg, uint16_t pit, uint16_t rol, double t)
{
    const uint16_t a[3] = { rd16(amem, ads, hdg), rd16(amem, ads, pit), rd16(amem, ads, rol) };
    const uint16_t b[3] = { rd16(bmem, bds, hdg), rd16(bmem, bds, pit), rd16(bmem, bds, rol) };
    uint16_t v[3];
    att_between(v, a, b, t);
    wr16(dst, ds, hdg, v[0]); wr16(dst, ds, pit, v[1]); wr16(dst, ds, rol, v[2]);
}

static F117_TLS int g_nudge_quiet;     /* rerun_state_between: the state only, nothing for the renderer */
static F117_TLS double g_chase_frac[3];
static double frac_of(int32_t d, double t);
/* The chase view (84h) looks from where the jet was a second ago: the composition takes the camera from one of the 16 remembered places
 * at B094 (x, y, height, heading, pitch, roll; matched.c compose_preset), picked by the frame counter [3D8E] less the frames a second
 * [368E]. The next step's is the next place, so the picture between two steps needs the place between those two: without it the jet
 * moved every picture and its camera only once a step (found 29 December 2026). F117_NUDGE_CHASE=0 leaves it stepping. */
static void nudge_chase(uint8_t *dst, uint16_t ds, const uint8_t *amem, const uint8_t *bmem, uint16_t bds, double t)
{
    static int on = -1; if (on < 0) { const char *e = getenv("F117_NUDGE_CHASE"); on = !(e && atoi(e) == 0); }
    if (!on || rd16(amem, ds, 0xC0A6) != 0x84 || rd16(bmem, bds, 0xC0A6) != 0x84) return;
    const uint16_t pa = (uint16_t)(0xB094 + 16 * ((rd16(amem, ds, 0x3D8E) - rd16(amem, ds, 0x368E)) & 15));
    const uint16_t pb = (uint16_t)(0xB094 + 16 * ((rd16(bmem, bds, 0x3D8E) - rd16(bmem, bds, 0x368E)) & 15));
    const int32_t dx = (int32_t)(rd32(bmem, bds, pb) - rd32(amem, ds, pa)), dy = (int32_t)(rd32(bmem, bds, (uint16_t)(pb + 4)) - rd32(amem, ds, (uint16_t)(pa + 4)));
    if (dx > 0x8000 || dx < -0x8000 || dy > 0x8000 || dy < -0x8000) return;      /* a place from another flight, or none yet */
    if (!g_nudge_quiet) {
        g_chase_frac[0] = frac_of(dx, t); g_chase_frac[1] = -frac_of(dy, t);
        g_chase_frac[2] = frac_of(sdiff(rd16(amem, ds, (uint16_t)(pa + 8)), rd16(bmem, bds, (uint16_t)(pb + 8))), t);
    }
    wr32(dst, ds, pa, rd32(amem, ds, pa) + (uint32_t)lerp_i(dx, t));
    wr32(dst, ds, (uint16_t)(pa + 4), rd32(amem, ds, (uint16_t)(pa + 4)) + (uint32_t)lerp_i(dy, t));
    wr16(dst, ds, (uint16_t)(pa + 8), (uint16_t)(rd16(amem, ds, (uint16_t)(pa + 8)) + lerp_i(sdiff(rd16(amem, ds, (uint16_t)(pa + 8)), rd16(bmem, bds, (uint16_t)(pb + 8))), t)));
    uint16_t a[3], b[3], v[3];
    for (unsigned k = 0; k < 3; k++) { a[k] = rd16(amem, ds, (uint16_t)(pa + 10 + 2 * k)); b[k] = rd16(bmem, bds, (uint16_t)(pb + 10 + 2 * k)); }
    att_between(v, a, b, t);
    for (unsigned k = 0; k < 3; k++) wr16(dst, ds, (uint16_t)(pa + 10 + 2 * k), v[k]);
}

/* The inputs the composition reads, moved t of the way: the aircraft (32-bit X/Y at BA3C/C056; heading, pitch, roll,
 * height above ground and altitude at 2DEE..2DF6); the computer-flown aircraft (VGAME 5852: 24h-byte slots at C16A,
 * [DEFC] of them; +2/+4 the X/Y at 1/32 of +8/+0C, +6 height, +10/+12/+14 attitude moved as one orientation, only a
 * slot of the same type and state in both); the weapons in flight (VGAME 683E: twelve 1Ch-byte records at 3C3A;
 * +0/+2/+4 X/Y/height, +6 speed, +8/+0A/+0C heading/pitch/roll, +0E life, +10 type, only one alive with the same type
 * in both). */
static F117_TLS struct { int valid; int32_t x, y; int16_t z; double f[3]; } g_proj_exact[RERUN_PROJECTILE_COUNT];
/* The flare (the owner's 28 Nov "flare, puff and blast do not move smoothly"): the decoy flare ([C0D2] x, [C0E4] y in map units,
 * [C62E] height; placed as model 11 through BB0D from 9E43, returning to 9E46, matched.c 34806) moved once a step and in whole map units (32 scene units).
 * Its exact position between the two steps, in scene units, for the copy's BB0D hook. */
static F117_TLS struct { int valid; int32_t x, y; int16_t z; double f[3]; } g_flare_exact;
/* What the rounding to whole scene units took from each thing the copy moved (R152): exact less written, in x, the walk's north (0x00100000 - [C056] for the jet, the
 * records' own y for the rest) and height. The chase view's remembered place has its own. Zero for a thing the copy did not move. */
static F117_TLS double g_own_frac[3], g_air_frac[64][3];
/* A smoke puff rises 4 units a step and drifts north by its height / 512 whole map units (32 scene units each) a step (frame_trail, VGAME 48B8): what the copy's part of a
 * step adds to the place in the table, in scene units; x never changes. Zero for a slot that takes a new puff in this step, and for a copy not moved. */
static F117_TLS double g_puff_part[16][3];
static void nudge_projectile(uint8_t *dst, uint16_t ds, uint16_t at, const machine_t *ma, const machine_t *mb,
                             const uint8_t *a, uint16_t ads, const uint8_t *b, uint16_t bds, double t)
{
    /* With D218 (fixes.c) a missile keeps what its whole map units leave over: its exact place is the record's plus that. All zero without it. */
    const unsigned slot = (at - 0x3C3Au) / 0x1C;
    const uint16_t xa = rd16(a, ads, at), ya = rd16(a, ads, (uint16_t)(at + 2)), za = rd16(a, ads, (uint16_t)(at + 4));
    double la[2], lb[2];
    fixes_missile_left(ma, slot, xa, ya, la);
    if (rd16(a, ads, (uint16_t)(at + 0x0E)) && (la[0] != 0.0 || la[1] != 0.0) && slot < RERUN_PROJECTILE_COUNT) {    /* gone in the next step: it waits at its exact place */
        const double x = 32.0 * la[0], y = 32.0 * la[1];
        g_proj_exact[slot].valid = 1;
        g_proj_exact[slot].x = (int32_t)((uint32_t)xa << 5) + (int32_t)floor(x + 0.5); g_proj_exact[slot].f[0] = x - floor(x + 0.5);
        g_proj_exact[slot].y = (int32_t)((uint32_t)ya << 5) + (int32_t)floor(y + 0.5); g_proj_exact[slot].f[1] = y - floor(y + 0.5);
        g_proj_exact[slot].z = (int16_t)za; g_proj_exact[slot].f[2] = 0.0;
    }
    if (!rd16(a, ads, (uint16_t)(at + 0x0E)) || !rd16(b, bds, (uint16_t)(at + 0x0E)) ||
        rd16(a, ads, (uint16_t)(at + 0x10)) != rd16(b, bds, (uint16_t)(at + 0x10))) return;
    for (int k = 0; k < 3; k++) {
        const uint16_t addr = (uint16_t)(at + 2 * k);
        const uint16_t base = rd16(a, ads, addr);
        wr16(dst, ds, addr, (uint16_t)(base + lerp_i(sdiff(base, rd16(b, bds, addr)), t)));
    }
    {   /* the exact position in scene units (1/32 map unit), handed to BB0D by the copy's hook (projectile_exact_exec) */
        if (slot < RERUN_PROJECTILE_COUNT) {
            g_proj_exact[slot].valid = 1;
            g_proj_exact[slot].x = (int32_t)((uint32_t)xa << 5) + lerp_i((int32_t)sdiff(xa, rd16(b, bds, at)) * 32, t);
            g_proj_exact[slot].y = (int32_t)((uint32_t)ya << 5) + lerp_i((int32_t)sdiff(ya, rd16(b, bds, (uint16_t)(at + 2))) * 32, t);
            g_proj_exact[slot].z = (int16_t)(za + lerp_i(sdiff(za, rd16(b, bds, (uint16_t)(at + 4))), t));
            g_proj_exact[slot].f[0] = frac_of((int32_t)sdiff(xa, rd16(b, bds, at)) * 32, t);
            g_proj_exact[slot].f[1] = frac_of((int32_t)sdiff(ya, rd16(b, bds, (uint16_t)(at + 2))) * 32, t);
            g_proj_exact[slot].f[2] = frac_of(sdiff(za, rd16(b, bds, (uint16_t)(at + 4))), t);
            fixes_missile_left(mb, slot, rd16(b, bds, at), rd16(b, bds, (uint16_t)(at + 2)), lb);
            if (la[0] != 0.0 || la[1] != 0.0 || lb[0] != 0.0 || lb[1] != 0.0) {
                const double x = 32.0 * (la[0] + t * (sdiff(xa, rd16(b, bds, at)) + lb[0] - la[0]));
                const double y = 32.0 * (la[1] + t * (sdiff(ya, rd16(b, bds, (uint16_t)(at + 2))) + lb[1] - la[1]));
                g_proj_exact[slot].x = (int32_t)((uint32_t)xa << 5) + (int32_t)floor(x + 0.5); g_proj_exact[slot].f[0] = x - floor(x + 0.5);
                g_proj_exact[slot].y = (int32_t)((uint32_t)ya << 5) + (int32_t)floor(y + 0.5); g_proj_exact[slot].f[1] = y - floor(y + 0.5);
                wr16(dst, ds, at, (uint16_t)(xa + (int32_t)floor(x / 32.0 + 0.5)));
                wr16(dst, ds, (uint16_t)(at + 2), (uint16_t)(ya + (int32_t)floor(y / 32.0 + 0.5)));
            }
        }
    }
    nudge_att(dst, ds, a, ads, b, bds, (uint16_t)(at + 8), (uint16_t)(at + 10), (uint16_t)(at + 12), t);
}

/* R108 (owner, 17 Dec: the scenery moved in jumps while taxiing): the eye's part of a unit the nudge rounded away. At taxi speed the eye moves one or two
 * scene units a step, so a copy's eye, written in whole units, held for several pictures and then jumped (the tower's edge 2.7 pixels at 4K a unit). The walk's
 * placements read the eye as written; the renderer shifts each model by what was rounded away (remaster_ring_camera_offset_frac) as it already does for a
 * coarser ring's rounding. Per copy: x ([BA3C]), y as the map counts it ([C0DE]: 0x00100000 - [C056]) and height ([2DF4]), exact less written; zero for a copy not
 * moved. The walk and the renderer count the other way, along [C056] / [B77E]: eye_frac_walk turns the sense of y. (R108 handed it over unturned until 30 Dec 2026:
 * the correction then doubled the rounding along that axis instead of removing it, in every view. F117_EYE_FRAC_NORTH=1 gives that back, for measuring.) */
static F117_TLS double g_eye_frac[3];
static double walk_sense(void)
{
    static double sense; if (sense == 0.0) { const char *e = getenv("F117_EYE_FRAC_NORTH"); sense = e && atoi(e) > 0 ? 1.0 : -1.0; }
    return sense;
}
static void eye_frac_walk(double frac[3]) { frac[0] = g_eye_frac[0]; frac[1] = walk_sense() * g_eye_frac[1]; frac[2] = g_eye_frac[2]; }
void rerun_eye_frac(double frac[3]) { eye_frac_walk(frac); }
static double frac_of(int32_t d, double t) { return d * t - lerp_i(d, t); }
/* The copy's place between its two steps (0 for a copy not moved), for what grows in stages rather than moving: a smoke puff's size. */
static F117_TLS double g_nudge_t;
/* (Owner, 17 Dec: puff size should grow smoothly.) A puff's age goes up by one every eighth frame (frame_trail, VGAME 48B8: when [3D8E] & 7 is 0, before the
 * frame count goes up), and its size is 1/2, 5/8, 3/4, 7/8 and then all of 256 / |[DEBE]| for ages 0 to 4. The age as a continuous number: the frames since the
 * last ageing ((counter - 1) & 7 after the step) and the copy's part of the next, in eighths, so the size grows through each stage instead of jumping at its
 * start; the game's own size at each ageing frame. F117_PUFF_GROW=0: the game's stages. */
/* With D208 (fixes.c) smoke and explosions count eighths of a second, not pictures: `gone` of them have passed after the step the copy starts from, `per` go by in a step.
 * 1 when the fix is at work. */
static int effect_time(const uint8_t *mem, uint16_t ds, double *gone, double *per)
{
    const unsigned rate = rd16(mem, ds, 0x368E), n = rd16(mem, ds, 0x3D8E);
    if (!rate || rate == 8 || !fixes_is_on("D208")) { *gone = n & 15; *per = 1.0; return 0; }
    *gone = 8.0 * (n % (16u * rate)) / rate; *per = 8.0 / rate;
    return 1;
}
/* How much of the way to its next ageing a puff is. Over a burning target every eighth count ages it. Behind a burning aircraft every second does: then the newest puff, [3A88],
 * is alive and new. Smoke that is only left over grows no older. (Without D208 every eighth picture, as before.) */
static double puff_part(const machine_t *m, uint16_t ds)
{
    double gone, per;
    if (!effect_time(m->mem, ds, &gone, &per)) return (((rd16(m->mem, ds, 0x3D8E) - 1u) & 7u) + g_nudge_t) / 8.0;
    const int column = rd16(m->mem, ds, 0x3D96) != 0xFFFF;
    const uint16_t last = (uint16_t)(0x3A08 + 8 * (rd16(m->mem, ds, 0x3A88) & 15));
    if (!column && (!rd16(m->mem, ds, last) || rd16(m->mem, ds, (uint16_t)(last + 6)))) return 0.0;
    const double every = column ? 8.0 : 2.0, part = (fmod(gone + 15.0, every) + per * g_nudge_t) / every;
    return part > 1.0 ? 1.0 : part;
}
static double puff_age(const machine_t *m, uint16_t ds, int age)
{
    static int on = -1; if (on < 0) { const char *e = getenv("F117_PUFF_GROW"); on = !(e && atoi(e) == 0); }
    if (age < 0) return 0.0;
    if (!on || age >= 4) return age > 4 ? 4.0 : (double)age;
    const double a = age + puff_part(m, ds);
    return a > 4.0 ? 4.0 : a;
}
static double puff_scale(double age) { return 0.5 + 0.125 * age; }   /* 1/2 at age 0 to all of it at 4, an eighth an age: the game's table f[] */

/* ---- the instruments between two steps (R155, owner 30 Dec 2026; Remastered only) ----
 * The heading and altitude scales and the pitch ladder glide because the copy's heading, height and attitude are moved; the airspeed scale, the bars, the flight path
 * marker and the gun sight read words of their own, which stood still from step to step. They are moved here: raw airspeed [B07E] and whole knots [B194] (= [B07E] / 27),
 * command speed [E474] (the stall bar's other half), vertical speed [E586], the flight path marker's height [98F6] and, while the same target is followed in the same
 * mode ([E32A] 1, [3D92]), the gun sight's place [E572], [E57C] in sixteenths of an old pixel, kept exactly in g_sight. The TAC and the ILS need no word moved: their
 * lines and symbols are placed exactly at the call (glide_exec). F117_GLIDE_INSTRUMENTS=0 leaves all of it stepping. */
static int glide_on(void)
{
    static int on = -1; if (on < 0) { const char *e = getenv("F117_GLIDE_INSTRUMENTS"); on = !(e && atoi(e) == 0); }
    return on && g_collector.overlay_rect != NULL;                   /* the collector is set for Remastered's copies only */
}
static F117_TLS struct { int valid; double x, y; } g_sight;
/* R170 (owner, 30 Dec 2026: these glide too). A cannon round flies on by its own speed (E480, a step's worth in map units, height in scene units) from where the last step left
 * it (E47A): t of a step on for the copy, in scene units, added where its two ends are projected. Its record is left alone, so the copy's hit tests see what the game saw.
 * F117_GLIDE_EFFECTS=0 leaves the rounds, the sizes of the lock and detection marks, the right display's smoke and the map stepping. */
static int glide_effects(void)
{
    static int on = -1; if (on < 0) { const char *e = getenv("F117_GLIDE_EFFECTS"); on = !(e && atoi(e) == 0); }
    return on && g_collector.overlay_rect != NULL;
}
/* The map on its way to a new centre (map_slide_take): where it is for this copy. The land is drawn a whole number of old pixels from the new centre, so it keeps its shape, and the
 * picture is moved by the rest; the marks are the steps' own, moved by the whole way that is left. */
static void map_slide_set(const rerun_snap *a, const rerun_snap *b, double t, rerun_list *out)
{
    memset(&g_slide, 0, sizeof g_slide);
    out->slide = 0;
    if (!a->slide.steps || !glide_effects() || !rerun_clean_cuts()) return;
    const uint16_t ds = a->m.cpu.seg[S_DS], step = rd16(a->mem, ds, 0x3D8E), zoom = rd16(a->mem, ds, 0x40AE);
    const double part = b && b->valid && t > 0 && rd16(b->mem, b->m.cpu.seg[S_DS], 0x3D8E) != step ? t : 0.0;
    double dx, dy;
    map_slide_left(a->slide.dx, a->slide.dy, a->slide.steps, (uint16_t)(step - a->slide.at) + part, &dx, &dy);
    if (zoom > 9 || (dx == 0.0 && dy == 0.0)) return;
    const double cell = (double)(1 << (10 - zoom)), nx = floor(dx / cell + 0.5), ny = floor(dy * 0.75 / cell + 0.5);
    const int wx = (int)floor(nx * cell + 0.5), wy = (int)floor(ny * cell / 0.75 + 0.5);
    g_slide.on = 1;
    g_slide.x = (uint16_t)(rd16(a->mem, ds, 0x40B2) + wx); g_slide.y = (uint16_t)(rd16(a->mem, ds, 0x40B4) + wy);
    g_slide.px = (wx - dx) / cell; g_slide.py = (wy - dy) * 0.75 / cell;
    out->slide = 1; out->slide_px = (int32_t)lround(-dx / cell * 65536.0); out->slide_py = (int32_t)lround(-dy * 0.75 / cell * 65536.0);
    if (getenv("F117_GLIDE_LOG")) fprintf(stderr, "[glide] map clock %llu t %.2f: %.2f %.2f cells to go, drawn round %u %u, moved %.3f %.3f\n", (unsigned long long)a->m.cpu.icount, part, dx / cell, dy * 0.75 / cell, g_slide.x, g_slide.y, g_slide.px, g_slide.py);
}
/* The land for this copy is drawn first, by the game's own routine (8462), as in the step in which it draws the map again: before the view's composition, which then shows it. */
static void map_slide_begin(machine_t *s)
{
    cpu_t *c = &s->cpu;
    if (!g_slide.on || c->ip != 0x2F9D) { g_slide.on = 0; return; }
    const uint16_t ds = c->seg[S_DS];
    cpu_push16(c, rd16(s->mem, ds, 0xC0DE)); cpu_push16(c, rd16(s->mem, ds, 0xC0D0)); cpu_push16(c, 0x2F9D);
    c->ip = 0x8462;
    g_slide.calling = 1;
}
static int map_slide_exec(machine_t *m)                              /* 1: the address was one of these */
{
    cpu_t *c = &m->cpu;
    if (c->ip != 0x86CA && c->ip != 0x11A8) return 0;
    const uint16_t ss = c->seg[S_SS], ds = c->seg[S_DS], sp = c->r[R_SP], ret = rd16(m->mem, ss, sp);
    if (c->ip == 0x86CA && ret == 0x3CFD && glide_effects()) {
        /* The next step's test whether the arrow is in the window, after this copy's picture: it may not draw the map again. That would not be seen, and new land can want a file
         * from the disk, which would end the copy without a picture. So the arrow counts as inside. */
        const unsigned shift = (10u - rd16(m->mem, ds, 0x40AE)) & 15u;
        const uint16_t px = rd16(m->mem, ss, (uint16_t)(sp + 2)), py = rd16(m->mem, ss, (uint16_t)(sp + 4));
        const int x = ((int16_t)(uint16_t)(px - rd16(m->mem, ds, 0x40B2)) >> shift) + 0x70, y = (((int16_t)(uint16_t)(py - rd16(m->mem, ds, 0x40B4)) >> shift) * 3 >> 2) + 0x8B;
        if (x <= (int16_t)rd16(m->mem, ds, 0xDEC0) || x >= (int16_t)rd16(m->mem, ds, 0xE32E) - 1 || y <= (int16_t)rd16(m->mem, ds, 0xDEC2) || y >= (int16_t)rd16(m->mem, ds, 0xE470) - 1) {
            wr16(m->mem, ds, 0x40B2, px); wr16(m->mem, ds, 0x40B4, py);
        }
    } else if (c->ip == 0x11A8 && ret == 0x8524 && g_slide.calling) {   /* the land: 11A8(block, x / 2, 4000h - y / 2, 9 - zoom), after 8462 has worked out its own centre */
        wr16(m->mem, ds, 0x40B2, g_slide.x); wr16(m->mem, ds, 0x40B4, g_slide.y);
        wr16(m->mem, ss, (uint16_t)(sp + 4), (uint16_t)((int16_t)g_slide.x / 2)); wr16(m->mem, ss, (uint16_t)(sp + 6), (uint16_t)(0x4000 - (int16_t)g_slide.y / 2));
        g_slide.drawn = 1;
    }
    return 1;
}
static F117_TLS double g_round_part[20][3];
static void glide_line(uint64_t icount, double x0, double y0, double x1, double y1, int left, int right, int top, int bottom);
static void nudge_rounds(uint16_t ds, const uint8_t *amem, const uint8_t *bmem, uint16_t bds, double t)
{
    memset(g_round_part, 0, sizeof g_round_part);
    if (!glide_effects()) return;
    /* With D211 (fixes.c) a round's velocity is that of an eighth of a second and a picture adds its part of it, to the nearest whole unit: `phase` pictures of the second
     * have added theirs, and what the rounding left over is added here. */
    const int rate = rd16(amem, ds, 0x368E), timed = rate > 8 && fixes_is_on("D211"), phase = timed ? rd16(amem, ds, 0x3D8E) % rate : 0;
    for (unsigned i = 0; i < 20; i++) {
        const uint16_t at = (uint16_t)(0xE47A + 12 * i);
        int moved = 0;
        for (unsigned k = 0; k < 12; k += 2) moved |= rd16(amem, ds, (uint16_t)(at + k)) != rd16(bmem, bds, (uint16_t)(at + k));
        if (!rd16(amem, ds, at) || (!moved && !timed)) continue;     /* no round here, or the game stands still */
        for (unsigned k = 0; k < 3; k++) {
            const int step = (int16_t)rd16(amem, ds, (uint16_t)(at + 6 + 2 * k));
            const double left = timed ? 8.0 * step * phase / rate - fixes_round_at(8 * step * phase, rate) : 0.0;
            g_round_part[i][k] = (left + (moved ? t * step * (timed ? 8.0 / rate : 1.0) : 0.0)) * (k < 2 ? 32.0 : 1.0);
        }
    }
}
/* The marks that grow with the picture counter (R170): the ring round a new detection has [368E] - [3D98] for its size, the beacon's [3D8E] mod [368E]; both grow by one each
 * picture (with D215 by eight a second) and start again. (B4F5, B171: a hexagon, half as wide as its size, three quarters as high; half of it on the small display.) What the copy's part of a step adds to
 * the four end words of the side being drawn, whose clipping call returns to `clipret`. */
static void marker_growth(const machine_t *m, uint16_t ds, unsigned source, unsigned clipret, const int raw[4], int32_t more[4])
{
    static const struct { uint16_t ret; int8_t end[4]; } SIDE[6] = {   /* x and y of both ends in eighths of the size */
        { 0xB228, { 0, -6, 8, -3 } }, { 0xB239, { 8, -3, 8, 3 } }, { 0xB249, { 8, 3, 0, 6 } }, { 0xB259, { 0, 6, -8, 3 } }, { 0xB267, { -8, 3, -8, -3 } }, { 0xB277, { -8, -3, 0, -6 } } };
    memset(more, 0, 4 * sizeof *more);
    if (!glide_effects() || (source != 0xA4ED && source != 0xAD26 && source != 0xB00B)) return;
    const int rate = rd16(m->mem, ds, 0x368E), compact = m->mem[(((uint32_t)ds << 4) + 0x294B) & 0xFFFFF] != 0;
    if (rate <= 0) return;
    const int whole = source == 0xB00B ? (int16_t)rd16(m->mem, ds, 0x3D8E) % rate : rate - (int16_t)rd16(m->mem, ds, 0x3D98);
    const double size = (whole + g_nudge_t) * (fixes_is_on("D215") ? 8.0 / rate : 1.0) / (compact ? 2.0 : 1.0);       /* (D215: eight a second) */
    const int centre[2] = { (int16_t)rd16(m->mem, ds, 0x4A10), (int16_t)rd16(m->mem, ds, 0x4A18) };
    if (whole < 0 || whole > 256) return;
    for (unsigned i = 0; i < 6; i++) if (SIDE[i].ret == clipret) {
        for (unsigned k = 0; k < 4; k++) {
            const double add = centre[k & 1] + SIDE[i].end[k] * size / 8.0 - raw[k];
            if (fabs(add) > 2.5) { memset(more, 0, 4 * sizeof *more); return; }      /* not the mark it was taken for: as the game drew it */
            more[k] = (int32_t)lround(add * 65536.0);
        }
        if (getenv("F117_GLIDE_LOG")) fprintf(stderr, "[glide] ring %04X size %d exactly %.2f\n", source, compact ? whole / 2 : whole, size);
        return;
    }
}
/* The seeker's cross and bracket on the right display (B27E, B33A) open by the stages below, one for every count of D208's clock, and start again: between two of them the
 * copy opens on, past the last one too. 87FD draws each line; `ret` says which. */
static void glide_seeker(const machine_t *m, uint16_t ds, uint16_t ss, uint16_t ret, uint16_t bp)
{
    const int cross = ret <= 0xB338, count = cross ? 6 : 7, i = (int16_t)rd16(m->mem, ds, 0x430E);
    if (!glide_effects() || !rd16(m->mem, ss, (uint16_t)(bp + 4))) return;           /* it opens only while it pulses */
    const uint16_t table = cross ? 0x4310 : 0x4320;
    const int shown = (int16_t)rd16(m->mem, ss, (uint16_t)(bp - (cross ? 2 : 12))), before = (i + count - 1) % count;
    double gone, per;
    effect_time(m->mem, ds, &gone, &per);
    /* the call has already counted on (B2C2, B380: by none, one or more), so the stage is the one with the size it took */
    int stage = -1;
    for (int k = 0; k < count && stage < 0; k++) { const int at = (before + 1 + k) % count; if ((int16_t)rd16(m->mem, ds, (uint16_t)(table + 2 * at)) == shown) stage = at; }
    if (stage < 0) return;
    const double u = fmin(stage + gone - floor(gone) + per * g_nudge_t, count);
    const int from = u >= count - 1 ? count - 2 : (int)floor(u);
    const int a = (int16_t)rd16(m->mem, ds, (uint16_t)(table + 2 * from)), b = (int16_t)rd16(m->mem, ds, (uint16_t)(table + 2 * from + 2));
    const double w = a + (b - a) * (u - from), h = 0.75 * w;
    if (fabs(w - shown) > 6.0) return;
    if (getenv("F117_GLIDE_LOG")) fprintf(stderr, "[glide] seeker %04X %d exactly %.2f\n", ret, shown, w);
    const double xl = fmax(207.0 - w, 169.0), xr = fmin(207.0 + w, 245.0), yt = fmax(140.0 - h, 110.0), yb = fmin(140.0 + h, 169.0);
    double x0 = 207.0, y0 = 140.0, x1 = 207.0, y1 = 140.0;
    switch (ret) {
    case 0xB2EA: x0 -= w + 7; x1 -= w + 1; break;
    case 0xB304: x0 += w + 1; x1 += w + 7; break;
    case 0xB31E: y0 -= w + 7; y1 -= w + 1; break;
    case 0xB338: y0 += w + 1; y1 += w + 7; break;
    case 0xB3FD: x0 = x1 = xl; y0 = yt; y1 = yb; break;
    case 0xB40F: y0 = y1 = yb; x0 = xl; x1 = xr; break;
    case 0xB421: x0 = x1 = xr; y0 = yb; y1 = yt; break;
    default:     y0 = y1 = yt; x0 = xr; x1 = xl; break;
    }
    glide_line(m->cpu.icount, x0, y0, x1, y1, 0, 319, 0, 199);
}
/* Smoke and flames in the right display's picture (R170). The game places them as points (C5B2 by BC5F, C4BA) and draws each as a scaled picture round the whole pixel its point falls
 * on, a puff as wide as 512 / |[DEBE]| times its age's part (B7E6: the depth from the jet in eights of map units). The exact depth is worked out as B7E6 is called, the puff's own
 * part of a step goes into its place (remaster_live.c), and when it is drawn (1B2E, from DF74) the point just turned ([7CD2]) gives the exact place. */
static void camera_own(const machine_t *m, uint16_t ds, double p[3]);
static F117_TLS struct { int valid; uint16_t at[3]; double size; } g_mfd_puff[16];
static void mfd_puff_size(const machine_t *m)                       /* B7E6 called from C5ED: SI is the slot's offset, the jet's place in whole map units comes after the puff's */
{
    const cpu_t *c = &m->cpu;
    const uint16_t ss = c->seg[S_SS], ds = c->seg[S_DS], sp = c->r[R_SP];
    const unsigned slot = c->r[R_SI] / 8u;
    if (rd16(m->mem, ss, sp) != 0xC5F0 || c->r[R_SI] % 8u || slot >= 16) return;
    double own[3], d[3];
    camera_own(m, ds, own);
    own[0] /= 32.0; own[1] /= 32.0;
    for (unsigned k = 0; k < 3; k++) {
        const uint16_t puff = rd16(m->mem, ss, (uint16_t)(sp + 2 + 2 * k)), eye = rd16(m->mem, ss, (uint16_t)(sp + 8 + 2 * k));
        const double part = own[k] - floor(own[k] / 65536.0) * 65536.0 - eye;
        d[k] = (double)(int16_t)(uint16_t)(k < 2 ? eye - puff : puff - eye) + (fabs(part) < (k < 2 ? 2.0 : 64.0) ? (k < 2 ? part : -part) : 0.0) + (k < 2 ? -g_puff_part[slot][k] / 32.0 : g_puff_part[slot][k]);
    }
    const double z = 2.0 * (d[0] * (int16_t)rd16(m->mem, ds, 0x49C2) + d[2] / 32.0 * (int16_t)rd16(m->mem, ds, 0x49C8) - d[1] * (int16_t)rd16(m->mem, ds, 0x49CE)) / 65536.0;
    const double size = 512.0 * puff_scale(puff_age(m, ds, (int16_t)rd16(m->mem, ds, (uint16_t)(0x3A0E + 8 * slot)))) / fabs((z - 3.5) / 8.0);
    g_mfd_puff[slot].valid = 0; g_mfd_puff[slot].size = size < 4.0 ? 4.0 : size > 255.0 ? 255.0 : size;
}
void rerun_mfd_puff(const machine_t *m, double offset[3])
{
    const cpu_t *c = &m->cpu;
    const uint16_t ss = c->seg[S_SS], ds = c->seg[S_DS], sp = c->r[R_SP];
    const unsigned slot = c->r[R_SI] / 8u;
    if (!glide_effects() || rd16(m->mem, ss, (uint16_t)(c->r[R_BP] + 2)) != 0xC668 || c->r[R_SI] % 8u || slot >= 16) return;
    offset[0] += g_puff_part[slot][0]; offset[1] += g_puff_part[slot][2]; offset[2] -= g_puff_part[slot][1];
    static const uint16_t from[3] = { 0x49AC, 0x49AE, 0x49B0 };
    for (unsigned k = 0; k < 3; k++) g_mfd_puff[slot].at[k] = (uint16_t)(rd16(m->mem, ss, (uint16_t)(sp + 10 + 2 * k)) - rd16(m->mem, ds, from[k]));
    g_mfd_puff[slot].valid = 1;
}
static void glide_smoke(const machine_t *m)                          /* 1B2E(x, y, size, picture), from DF74 */
{
    const cpu_t *c = &m->cpu;
    const uint16_t ss = c->seg[S_SS], ds = c->seg[S_DS], sp = c->r[R_SP];
    if (!glide_effects() || rd16(m->mem, ss, sp) != 0xDF77) return;
    const int gx = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 2)), gy = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 4)), gs = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 6));
    const int32_t t[3] = { (int32_t)rd32(m->mem, ds, 0x7CD2), (int32_t)rd32(m->mem, ds, 0x7CD6), (int32_t)rd32(m->mem, ds, 0x7CDA) };
    if (!t[2] || gs <= 0) return;
    double size = gs;
    if (rd16(m->mem, ds, 0x4986) == 0x25)
        for (unsigned i = 0; i < 16; i++)
            if (g_mfd_puff[i].valid && g_mfd_puff[i].at[0] == rd16(m->mem, ds, 0x4994) && g_mfd_puff[i].at[1] == rd16(m->mem, ds, 0x4996) && g_mfd_puff[i].at[2] == rd16(m->mem, ds, 0x4998)) { size = g_mfd_puff[i].size; break; }
    const double x = 256.0 * t[0] / t[2] + (int16_t)rd16(m->mem, ds, 0x8602) - 0xA9, y = 256.0 * t[1] / t[2] + (int16_t)rd16(m->mem, ds, 0x8604) - 0x6E;
    if (getenv("F117_GLIDE_LOG")) fprintf(stderr, "[glide] smoke %d %d size %d exactly %.2f %.2f size %.2f model %02X turned %d %d %d\n", gx, gy, gs, x, y, size, rd16(m->mem, ds, 0x4986), t[0], t[1], t[2]);
    if (fabs(x - gx) > 3.0 || fabs(y - gy) > 3.0 || fabs(size - gs) > 4.0 + gs / 4.0) return;      /* not the point it was taken for: as the game drew it */
    const int32_t v[GLIDE_WORDS] = { GLIDE_SPRITE, (int32_t)lround((x - 0.5 - size / 2.0) * 256.0), (int32_t)lround((y - 0.5 - size * 0.375) * 256.0), (int32_t)lround(size * 256.0), (int32_t)lround(size * 192.0) };
    append(GLIDE_RECORD, c->icount, v, GLIDE_WORDS);
}
static void nudge_instruments(uint8_t *dst, uint16_t ds, const uint8_t *amem, const uint8_t *bmem, uint16_t bds, double t)
{
    g_sight.valid = 0;
    if (!glide_on()) return;
    static const uint16_t shown[] = { 0xB07E, 0xE474, 0xE586, 0x98F6 };
    for (unsigned k = 0; k < sizeof shown / sizeof *shown; k++) nudge16(dst, ds, amem, bmem, bds, shown[k], t);
    if (rd16(amem, ds, 0xB194) == rd16(amem, ds, 0xB07E) / 27u && rd16(bmem, bds, 0xB194) == rd16(bmem, bds, 0xB07E) / 27u)
        wr16(dst, ds, 0xB194, (uint16_t)(rd16(dst, ds, 0xB07E) / 27u));
    else nudge16(dst, ds, amem, bmem, bds, 0xB194, t);
    if (rd16(amem, ds, 0xE32A) == 1 && rd16(bmem, bds, 0xE32A) == 1 && rd16(amem, ds, 0x3D92) == rd16(bmem, bds, 0x3D92)) {
        const uint16_t x = rd16(amem, ds, 0xE572), y = rd16(amem, ds, 0xE57C);
        g_sight.x = (int16_t)x + sdiff(x, rd16(bmem, bds, 0xE572)) * t; g_sight.y = (int16_t)y + sdiff(y, rd16(bmem, bds, 0xE57C)) * t;
        g_sight.valid = 1;
        nudge16(dst, ds, amem, bmem, bds, 0xE572, t); nudge16(dst, ds, amem, bmem, bds, 0xE57C, t);
    }
}

/* With D210 (fixes.c) the gear and the bay doors change by a stage in an eighth of a second, not in a step. How far they are t of the way from a to b: every stage takes the eighth
 * of a second after the clock's count that began it, so they start and stop without a jump. -1: standing still (the copy's own stage is right). */
static double stage_of(const rerun_snap *a, const rerun_snap *b, int gear, double t)
{
    const uint16_t ds = a->m.cpu.seg[S_DS], at = gear ? 0xC09E : 0x9908;
    const int rate = rd16(a->mem, ds, 0x368E), n = rd16(a->mem, ds, 0x3D8E), sa = (int16_t)rd16(a->mem, ds, at);
    const int sb = b && b->valid && t > 0 ? (int16_t)rd16(b->mem, b->m.cpu.seg[S_DS], at) : sa;
    const machine_stage *last = &a->m.fix_stage[gear];
    const double now = 8.0 * (n % rate + t) / rate;
    const int next = 8 * (n % rate) / rate + 1;                      /* the clock's next count: where a step between a and b falls */
    double v = sa;
    if (sa != sb && now >= next) v = sa + (sb - sa) * (now - next);
    else {
        const uint16_t since = (uint16_t)(n - last->at);             /* 1: the last step was made just before a */
        if (last->set && since >= 1 && since <= rate) {
            const double gone = 8.0 * (last->at % rate + since + t) / rate - 8 * (last->at % rate + 1) / rate;
            if (gone >= 0.0 && gone < 1.0) v = last->from + (sa - last->from) * gone;
        }
    }
    return v == sa ? -1.0 : v == floor(v) ? v + 1e-6 : v;            /* a whole number would show the copy's own stage */
}
static int stages_by_time(const rerun_snap *a) { return rd16(a->mem, a->m.cpu.seg[S_DS], 0x368E) > 8 && fixes_is_on("D210"); }
static void set_stages(const rerun_snap *a, const rerun_snap *b, double t)
{
    double gear = -1.0, bay = -1.0;
    if (stages_by_time(a)) { gear = stage_of(a, b, 1, t); bay = stage_of(a, b, 0, t); }
    remaster_scene_set_morph(gear >= 0.0 ? gear - 1.0 : -1.0, bay);
}

static void nudge(uint8_t *dst, uint16_t ds, const rerun_snap *sa, const rerun_snap *sb, uint16_t bds, double t)
{
    const uint8_t *amem = sa->mem, *bmem = sb->mem;
    for (int i = 0; i < RERUN_PROJECTILE_COUNT; i++) g_proj_exact[i].valid = 0;
    g_nudge_t = rd16(amem, ds, 0x3D8E) != rd16(bmem, bds, 0x3D8E) ? t : 0.0;      /* the game stands still: nothing grows */
    {   /* the gear's and bay doors' stages between the two steps (remaster_scene.c, morph_apply); -1 where they do not change */
        const int ga = (int16_t)rd16(amem, ds, 0xC09E), gb = (int16_t)rd16(bmem, bds, 0xC09E);
        int ba = (int16_t)rd16(amem, ds, 0x9908), bb = (int16_t)rd16(bmem, bds, 0x9908);
        static int stage_bay = -1; if (stage_bay < 0) stage_bay = getenv("F117_STAGE_BAY") != NULL;
        if (stage_bay) {   /* F117_STAGE_BAY=1 (the R113 bay-door pictures): the doors cycle by the frame counter (DS:3D8E) over 16 steps - closed, one step half
                            * open, open, one step half, closed - stepping a frame at a time as the game's own animation does (matched.c D348..D374) */
            static const int8_t cyc[16] = { 0, 0, 0, 0, 0, 0, 1, 2, 2, 2, 2, 2, 2, 2, 1, 0 };
            ba = cyc[rd16(amem, ds, 0x3D8E) & 15]; bb = cyc[rd16(bmem, bds, 0x3D8E) & 15];
            wr16(dst, ds, 0x9908, (uint16_t)ba);   /* the copy is step a's: its own stage (b's made the stepped pictures a step early) */
        }
        if (!g_nudge_quiet && stages_by_time(sa) && !stage_bay) set_stages(sa, sb, t);
        else if (!g_nudge_quiet) remaster_scene_set_morph(ga != gb ? (ga - 1) + t * (gb - ga) : -1.0, ba != bb ? ba + t * (bb - ba) : -1.0);
    }
    {   static int on = -1; if (on < 0) { const char *e = getenv("F117_EYE_FRAC"); on = !(e && atoi(e) == 0); }   /* F117_EYE_FRAC=0: whole units, as before */
        if (on) {
            g_eye_frac[0] = frac_of((int32_t)(rd32(bmem, bds, 0xBA3C) - rd32(amem, ds, 0xBA3C)), t);
            g_eye_frac[1] = -frac_of((int32_t)(rd32(bmem, bds, 0xC056) - rd32(amem, ds, 0xC056)), t);
            g_eye_frac[2] = frac_of(sdiff(rd16(amem, ds, 0x2DF4), rd16(bmem, bds, 0x2DF4)), t);
            memcpy(g_own_frac, g_eye_frac, sizeof g_own_frac);          /* the jet's own place; the camera's is the jet's only in the cockpit (camera_exact) */
        } }
    {   const uint32_t ex = nudge32(dst, ds, amem, bmem, bds, 0xBA3C, t), ey = nudge32(dst, ds, amem, bmem, bds, 0xC056, t);
        static int nlog = -1; if (nlog < 0) nlog = getenv("F117_NUDGE_LOG") != NULL;   /* diagnostic: the copy's eye per picture */
        if (nlog) fprintf(stderr, "[nudge] t %.3f eye a %08X b %08X -> %08X | %08X %08X -> %08X frame a %u b %u\n", t, rd32(amem, ds, 0xBA3C), rd32(bmem, bds, 0xBA3C), ex,
                          rd32(amem, ds, 0xC056), rd32(bmem, bds, 0xC056), ey, rd16(amem, ds, 0x3D8E), rd16(bmem, bds, 0x3D8E)); }
    nudge_chase(dst, ds, amem, bmem, bds, t);
    if (!g_nudge_quiet) nudge_rounds(ds, amem, bmem, bds, t);
    static const uint16_t own[] = { 0x2DEE, 0x2DF0, 0x2DF2, 0x2DF4, 0x2DF6 };
    for (int k = 0; k < 5; k++) nudge16(dst, ds, amem, bmem, bds, own[k], t);
    /* R108 (owner, 17 Dec: the radar on the tower still turns at the old rate): the scene's two animation angles, words 15 and 16 of the object settings
     * table at C05A that turning parts pick (model 73's dish: word 16, [C07A], 1800h a step at [4ED0] = 6), advanced once a step after the deferred draw
     * (matched.c vgame_scene_finish_walk, D87C: [C07A] += [4ED0] << 10, [C078] += that + [4ED0] << 7), so each step's snapshot holds the angles its picture
     * was drawn with. Moved along the signed difference (a step's advance is well under half a turn). F117_NUDGE_ANIM=0 leaves them stepping. */
    static int anim = -1; if (anim < 0) { const char *e = getenv("F117_NUDGE_ANIM"); anim = !(e && atoi(e) == 0); }
    if (anim) { nudge16(dst, ds, amem, bmem, bds, 0xC078, t); nudge16(dst, ds, amem, bmem, bds, 0xC07A, t); }
    const uint16_t n = rd16(amem, ds, 0xDEFC);
    if (n == rd16(bmem, bds, 0xDEFC))
        for (uint16_t i = 0; i < n && i < 64; i++) {
            const uint16_t at = (uint16_t)(0xC16A + 0x24 * i);
            if (rd16(amem, ds, (uint16_t)(at + 0x16)) != rd16(bmem, bds, (uint16_t)(at + 0x16)) ||
                rd16(amem, ds, (uint16_t)(at + 0x18)) != rd16(bmem, bds, (uint16_t)(at + 0x18))) continue;
            const uint32_t x = nudge32(dst, ds, amem, bmem, bds, (uint16_t)(at + 0x08), t);
            const uint32_t y = nudge32(dst, ds, amem, bmem, bds, (uint16_t)(at + 0x0C), t);
            wr16(dst, ds, (uint16_t)(at + 2), (uint16_t)(x >> 5));
            wr16(dst, ds, (uint16_t)(at + 4), (uint16_t)(y >> 5));
            if (!g_nudge_quiet) {
                g_air_frac[i][0] = frac_of((int32_t)(rd32(bmem, bds, (uint16_t)(at + 0x08)) - rd32(amem, ds, (uint16_t)(at + 0x08))), t);
                g_air_frac[i][1] = frac_of((int32_t)(rd32(bmem, bds, (uint16_t)(at + 0x0C)) - rd32(amem, ds, (uint16_t)(at + 0x0C))), t);
                g_air_frac[i][2] = frac_of(sdiff(rd16(amem, ds, (uint16_t)(at + 0x06)), rd16(bmem, bds, (uint16_t)(at + 0x06))), t);
            }
            nudge16(dst, ds, amem, bmem, bds, (uint16_t)(at + 0x06), t);
            nudge_att(dst, ds, amem, ds, bmem, bds, (uint16_t)(at + 0x10), (uint16_t)(at + 0x12), (uint16_t)(at + 0x14), t);
        }
    for (int i = 0; i < RERUN_PROJECTILE_COUNT; i++)
        nudge_projectile(dst, ds, (uint16_t)(0x3C3A + 0x1C * i), &sa->m, &sb->m, amem, ds, bmem, bds, t);
    g_flare_exact.valid = 0;
    if ((int16_t)rd16(amem, ds, 0xC62E) > 0 && (int16_t)rd16(bmem, bds, 0xC62E) > 0) {   /* a flare alive in both steps */
        const uint16_t xa = rd16(amem, ds, 0xC0D2), ya = rd16(amem, ds, 0xC0E4), za = rd16(amem, ds, 0xC62E);
        const int dx = sdiff(xa, rd16(bmem, bds, 0xC0D2)), dy = sdiff(ya, rd16(bmem, bds, 0xC0E4)), dz = sdiff(za, rd16(bmem, bds, 0xC62E));
        if (abs(dx) < 64 && abs(dy) < 64 && abs(dz) < 2048) {                      /* not a new flare: a step's fall and drift */
            g_flare_exact.valid = 1;
            g_flare_exact.x = (int32_t)((uint32_t)xa << 5) + lerp_i(dx * 32, t);
            g_flare_exact.y = (int32_t)((uint32_t)ya << 5) + lerp_i(dy * 32, t);
            g_flare_exact.z = (int16_t)(za + lerp_i(dz, t));
            g_flare_exact.f[0] = frac_of(dx * 32, t); g_flare_exact.f[1] = frac_of(dy * 32, t); g_flare_exact.f[2] = frac_of(dz, t);
            wr16(dst, ds, 0xC0D2, (uint16_t)(xa + lerp_i(dx, t)));
            wr16(dst, ds, 0xC0E4, (uint16_t)(ya + lerp_i(dy, t)));
            wr16(dst, ds, 0xC62E, (uint16_t)g_flare_exact.z);
        }
    }
    if (!g_nudge_quiet) for (unsigned i = 0; i < 16; i++) {
        const uint16_t at = (uint16_t)(0x3A08 + 8 * i), x = rd16(amem, ds, at);
        const int north = sdiff(rd16(amem, ds, (uint16_t)(at + 2)), rd16(bmem, bds, (uint16_t)(at + 2))), up = sdiff(rd16(amem, ds, (uint16_t)(at + 4)), rd16(bmem, bds, (uint16_t)(at + 4)));
        double gone, per;
        if (effect_time(amem, ds, &gone, &per)) {                                                  /* D208: 4 units and height / 512 for every count, the parts of one kept apart by the fix */
            const int same = x != 0 && rd16(bmem, bds, at) == x && fabs(up - 4.0 * per) < 1.0 && abs(north) <= 64;
            const double rise = 4.0 * gone, drift = (double)((int16_t)rd16(amem, ds, (uint16_t)(at + 4)) >> 9);
            g_puff_part[i][1] = same ? 32.0 * drift * (gone - floor(gone) + per * t) : 0.0; g_puff_part[i][2] = same ? rise - floor(rise) + 4.0 * per * t : 0.0;
            continue;
        }
        const int same = x != 0 && rd16(bmem, bds, at) == x && up == 4 && abs(north) <= 64;      /* the slot's own puff, a step on */
        g_puff_part[i][1] = same ? north * 32 * t : 0.0; g_puff_part[i][2] = same ? up * t : 0.0;
    }
    if (!g_nudge_quiet) nudge_instruments(dst, ds, amem, bmem, bds, t);
}

/* The flight's data segment between two steps, for a drawing that needs the state alone (the Macintosh graphics, mac_flight.h): what
 * the copies' inputs are moved by, and what the instruments show moving: the airspeed (raw and in knots), the vertical speed, the
 * flight path marker, and the jet's place in map units, which the game works out from the exact one. seg holds a's segment on entry. */
void rerun_state_between(const rerun_snap *a, const rerun_snap *b, double t, uint8_t seg[0x10000])
{
    if (!b || !b->valid || t <= 0) return;
    if (t > 1) t = 1;
    const uint16_t ds = a->m.cpu.seg[S_DS], bds = b->m.cpu.seg[S_DS];
    if (((uint32_t)ds << 4) + 0x10000u > 0x100000u) return;
    struct { double eye[3], own[3], t; char proj[sizeof g_proj_exact], flare[sizeof g_flare_exact]; } keep;       /* a copy may be under way on this thread */
    memcpy(keep.eye, g_eye_frac, sizeof keep.eye); memcpy(keep.own, g_own_frac, sizeof keep.own); keep.t = g_nudge_t;
    memcpy(keep.proj, g_proj_exact, sizeof keep.proj); memcpy(keep.flare, &g_flare_exact, sizeof keep.flare);
    uint8_t *dst = (uint8_t *)((uintptr_t)seg - ((uintptr_t)ds << 4));
    g_nudge_quiet = 1;
    nudge(dst, ds, a, b, bds, t);
    g_nudge_quiet = 0;
    static const uint16_t shown[] = { 0xB07E, 0xB194, 0xE586, 0x98F6 };
    for (unsigned k = 0; k < sizeof shown / sizeof *shown; k++) nudge16(dst, ds, a->mem, b->mem, bds, shown[k], t);
    wr16(dst, ds, 0xC0D0, (uint16_t)((rd32(dst, ds, 0xBA3C) + 16u) >> 5));
    wr16(dst, ds, 0xC0DE, (uint16_t)((0x100000u - rd32(dst, ds, 0xC056) + 15u) >> 5));
    memcpy(g_eye_frac, keep.eye, sizeof keep.eye); memcpy(g_own_frac, keep.own, sizeof keep.own); g_nudge_t = keep.t;
    memcpy(g_proj_exact, keep.proj, sizeof keep.proj); memcpy(&g_flare_exact, keep.flare, sizeof keep.flare);
}

/* ---- the outside views' exact camera (R152, 30 Dec: a player's report, and the owner's: the jet and the followed target shook in the outside views) ----
 *
 * compose_emit (VGAME 2F9D, matched.c vgame_frame_compose) places the camera in whole scene units and aims a tracking view by the bearing between two places in whole
 * map units (32 scene units), one of which the copy does not move between the steps. At 4K a scene unit is 5 to 10 pixels at the distance of an outside view's jet or
 * target. R108 then gave every view the part of a unit rounded away from the JET's place, which is right only with the camera in the jet: in the outside views it
 * shook the nearest model by up to a unit a picture. So the copy works the camera out exactly, from the exact places, by the game's own rules:
 *   camera_bearing  the game's bearing (C702) for the tracking views' aim (returning to 3386h and 339Ch) and for the target camera on the right display (VGAME BCEF,
 *                   returning to BE08h and BE1Fh), from exact places, to the nearest 1/65536 turn;
 *   camera_exact    at the view matrix (DFA9 from 3570h): the camera's place written to the nearest unit, what is left over in g_eye_frac.
 * Only Remastered's copies have the hooks. F117_CAMERA_EXACT=0 leaves the camera as the game rounds it (and no part of a unit added outside the cockpit). */
static int camera_exact_on(void)
{
    static int on = -1; if (on < 0) { const char *e = getenv("F117_CAMERA_EXACT"); on = !(e && atoi(e) == 0); }
    return on;
}
/* What rounding took from a model BB0D places, by the address the call returns to (matched.c, moving objects 97xx-9EF4): the renderer places the model by the exact
 * camera, so the model needs its own part of a unit too or the two do not move together. */
void rerun_model_frac(const machine_t *m, unsigned ret, unsigned bp, double f[3])
{
    f[0] = f[1] = f[2] = 0.0;
    if (!camera_exact_on()) return;
    const double *g = NULL;
    const uint16_t ss = m->cpu.seg[S_SS];
    if (ret == 0x9B11 || ret == 0x9CA8) {                             /* an aircraft, its shadow: the caller's [bp - 22h] is the unit */
        const unsigned u = rd16(m->mem, ss, (uint16_t)(rd16(m->mem, ss, (uint16_t)bp) - 0x22));
        if (u < 64) g = g_air_frac[u];
    } else if (ret == 0x9DE1) {                                       /* a weapon: BB0D keeps the record's offset (SI) below its locals */
        const unsigned at = rd16(m->mem, ss, (uint16_t)(bp - 0x12));
        if (at % 0x1C == 0 && at / 0x1C < RERUN_PROJECTILE_COUNT && g_proj_exact[at / 0x1C].valid) g = g_proj_exact[at / 0x1C].f;
    } else if (ret == 0x9E46) { if (g_flare_exact.valid) g = g_flare_exact.f; }
    else if (ret == 0x9EB8 || ret == 0x9EF4 || ret == 0x9897) g = g_own_frac;      /* the player's jet, its shadow; the jet in view 8Bh, placed before everything else */
    if (!g) return;
    f[0] = g[0]; f[1] = walk_sense() * g[1]; f[2] = ret == 0x9CA8 || ret == 0x9EF4 ? 0.0 : g[2];     /* a shadow lies on the ground */
}
static double camera_turn(double a) { return a * (3.14159265358979323846 / 32768.0); }
/* R165: the game's 3-D code turns the view and every model by 1452:03AB, whose sines come from a table with one entry for every eight angle units and nothing between
 * (1452:0006, 1452:0033): 65536 / 8 directions to the turn, 2.4 pixels apart at 4K, so all scenery went from one to the next in hops while the horizon, the dots and the
 * head-up display (1056A, which goes between its entries) turned smoothly. Remastered's copies take the exact sines: the same matrix, to the nearest word. Quarter turns
 * are exact in the table already and stay the game's own (level_piece_matrix knows unturned pieces by them). F117_TURN_EXACT=0 leaves the table's. */
static int turn_exact_on(void)
{
    static int on = -1; if (on < 0) { const char *e = getenv("F117_TURN_EXACT"); on = !(e && atoi(e) == 0); }
    return on;
}
static int turn_exact(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t ss = c->seg[S_SS], ds = c->seg[S_DS], sp = c->r[R_SP], out = rd16(m->mem, ss, (uint16_t)(sp + 0x0A));
    uint16_t a[3];
    double s[3], k[3];
    for (int i = 0; i < 3; i++) a[i] = rd16(m->mem, ss, (uint16_t)(sp + 4 + 2 * i));
    if (!turn_exact_on() || !((a[0] | a[1] | a[2]) & 0x3FFF)) return 0;
    for (int i = 0; i < 3; i++) { s[i] = sin(camera_turn(a[i])); k[i] = cos(camera_turn(a[i])); }
    const double r[9] = { k[2] * k[0] - s[2] * s[1] * s[0], s[2] * k[0] + k[2] * s[1] * s[0], -k[1] * s[0], -s[2] * k[1], k[2] * k[1], s[1],
                          k[2] * s[0] + s[2] * s[1] * k[0], s[2] * s[0] - k[2] * s[1] * k[0], k[1] * k[0] };
    for (int i = 0; i < 9; i++) wr16(m->mem, ds, (uint16_t)(out + 2 * i), (uint16_t)(int16_t)lround(32767.0 * r[i]));
    static const uint16_t at[3] = { 0x919C, 0x91A0, 0x91A4 };           /* each sine and its cosine, as the routine leaves them */
    for (int i = 0; i < 3; i++) { wr16(m->mem, ds, at[i], (uint16_t)(int16_t)lround(32767.0 * s[i])); wr16(m->mem, ds, (uint16_t)(at[i] + 2), (uint16_t)(int16_t)lround(32767.0 * k[i])); }
    c->r[R_BX] = rd16(m->mem, ds, 0x91A2); c->r[R_DX] = rd16(m->mem, ds, (uint16_t)(out + 0x10)); c->r[R_AX] = 0;
    c->icount += 200;                                                   /* about what the routine takes */
    return 1;                                                           /* taken: the machine returns to the caller */
}
/* C702 without its roundings: the angle of (x, y), 65536 to the turn, 0 along +y and 4000h along +x, by the game's own approximation (up to half a degree off, so the
 * view keeps the game's composition). That one is 77 too large at the diagonals, where the two halves of a quadrant meet 154 apart (the view hopped there): taken off
 * over the last tenth. */
static double camera_bearing_of(double x, double y)
{
    const double ax = fabs(x), ay = fabs(y);
    if (ax == 0.0 && ay == 0.0) return 0.0;
    const double t = (ax < ay ? ax / ay : ay / ax) * 16384.0;
    double a = t * (10240.0 - fabs(4915.0 - t) * 2816.0 / 16384.0) / 16384.0;
    const double end = 16384.0 * (10240.0 - (16384.0 - 4915.0) * 2816.0 / 16384.0) / 16384.0 - 8192.0;
    if (t > 14745.6) a -= end * (t - 14745.6) / 1638.4;
    if (ax > ay) a = 16384.0 - a;                       /* from the +y axis, in the first quadrant */
    if (y < 0) a = 32768.0 - a;
    return x < 0 ? 65536.0 - a : a;
}
static double camera_dist(double a, double b) { a = fabs(a); b = fabs(b); return a > b ? a + b / 2 : b + a / 2; }     /* C6B3: the larger and half the smaller */
static void camera_own(const machine_t *m, uint16_t ds, double p[3])            /* the jet: x, north, height */
{
    p[0] = (double)(int32_t)rd32(m->mem, ds, 0xBA3C) + g_own_frac[0];
    p[1] = (double)(int32_t)(0x00100000u - rd32(m->mem, ds, 0xC056)) + g_own_frac[1];
    p[2] = (double)(int16_t)rd16(m->mem, ds, 0x2DF4) + g_own_frac[2];
}
/* The object a tracking view follows ([DED4]; its place as the game has it at [DEC4], [DECA], [DED2]), exactly: an aircraft's or a weapon's own; the jet itself, which
 * the game follows from behind when the weapon slot is empty (32B5: the place set at 2FAE stays); a ground object stands at a whole place, and so does a weapon the
 * view keeps looking at after its end. */
static void camera_object(const machine_t *m, uint16_t ds, double o[3])
{
    o[0] = (double)(int32_t)rd32(m->mem, ds, 0xDEC4); o[1] = (double)(int32_t)rd32(m->mem, ds, 0xDECA); o[2] = (double)(int16_t)rd16(m->mem, ds, 0xDED2);
    const unsigned tag = rd16(m->mem, ds, 0xDED4);
    double e[3];
    if (tag & 0x100) return;
    if (tag & 0x80) {
        const unsigned u = tag & 0x7F;
        if (u >= 64) return;
        for (int k = 0; k < 3; k++) o[k] += g_air_frac[u][k];
        return;
    }
    if (o[0] == (double)(int32_t)rd32(m->mem, ds, 0xBA3C) && o[1] == (double)(int32_t)(0x00100000u - rd32(m->mem, ds, 0xC056)) && o[2] == (double)(int16_t)rd16(m->mem, ds, 0x2DF4)) {
        for (int k = 0; k < 3; k++) o[k] += g_own_frac[k];
        return;
    }
    if (tag >= RERUN_PROJECTILE_COUNT || !g_proj_exact[tag].valid) return;
    e[0] = g_proj_exact[tag].x + g_proj_exact[tag].f[0]; e[1] = g_proj_exact[tag].y + g_proj_exact[tag].f[1]; e[2] = g_proj_exact[tag].z + g_proj_exact[tag].f[2];
    if (fabs(e[0] - o[0]) <= 33.0 && fabs(e[1] - o[1]) <= 33.0 && fabs(e[2] - o[2]) <= 2.0) { o[0] = e[0]; o[1] = e[1]; o[2] = e[2]; }
}
static void draw_log_fracs(double eye[3], double own[3], double obj[3])      /* for F117_COPY_DRAW_LOG's V line */
{
    const uint16_t ds = g_copy.cpu.seg[S_DS]; double o[3];
    camera_object(&g_copy, ds, o);
    o[0] -= (double)(int32_t)rd32(g_copy.mem, ds, 0xDEC4); o[1] -= (double)(int32_t)rd32(g_copy.mem, ds, 0xDECA); o[2] -= (double)(int16_t)rd16(g_copy.mem, ds, 0xDED2);
    for (int k = 0; k < 3; k++) { eye[k] = g_eye_frac[k]; own[k] = g_own_frac[k]; obj[k] = o[k]; }
}
static F117_TLS struct { unsigned long long aim, place, refused; } g_camera_count;
/* The right display's camera picture (R153, 30 Dec 2026; matched.c vgame_camera_image, VGAME BCEF): what rounding took from its camera's place (as g_eye_frac), and the
 * exact distance to its target in map units (negative: not known). */
static F117_TLS double g_mfd_frac[3], g_mfd_reach = -1.0;
void rerun_mfd_frac(double frac[3]) { frac[0] = g_mfd_frac[0]; frac[1] = walk_sense() * g_mfd_frac[1]; frac[2] = g_mfd_frac[2]; }
double rerun_mfd_reach(void) { return g_mfd_reach; }
/* That picture's target, exactly: its arguments are x and y in whole map units and the height (bp: its frame); a followed aircraft's own place (ABE0) is known better. */
static void mfd_target(const machine_t *m, uint16_t ds, uint16_t bp, double o[3])
{
    const uint16_t ss = m->cpu.seg[S_SS];
    o[0] = 32.0 * (int16_t)rd16(m->mem, ss, (uint16_t)(bp + 6)); o[1] = 32.0 * (int16_t)rd16(m->mem, ss, (uint16_t)(bp + 8)); o[2] = (int16_t)rd16(m->mem, ss, (uint16_t)(bp + 10));
    const unsigned u = rd16(m->mem, ds, 0x3D92) & 0x7F;
    if (rd16(m->mem, ss, (uint16_t)(bp + 2)) == 0xABE3 && u < 64) {
        const uint16_t at = (uint16_t)(0xC16A + 0x24 * u);
        o[0] = (double)(int32_t)rd32(m->mem, ds, (uint16_t)(at + 0x08)) + g_air_frac[u][0]; o[1] = (double)(int32_t)rd32(m->mem, ds, (uint16_t)(at + 0x0C)) + g_air_frac[u][1];
        o[2] += g_air_frac[u][2];
    }
}
/* The bearing (C702) at the four calls above: answered here and returned from. A target nearer than two map units is left to the game. */
static void camera_bearing(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t ss = c->seg[S_SS], ds = c->seg[S_DS], ret = rd16(m->mem, ss, c->r[R_SP]), bp = c->r[R_BP];
    if (ret != 0x3386 && ret != 0x339C && ret != 0xBE08 && ret != 0xBE1F) return;
    double p[3], o[3];
    camera_own(m, ds, p);
    if (ret == 0x3386 || ret == 0x339C) camera_object(m, ds, o);
    else { mfd_target(m, ds, bp, o); if (ret == 0xBE08) g_mfd_reach = -1.0; }
    const double dx = (o[0] - p[0]) / 32.0, dy = (o[1] - p[1]) / 32.0, flat = camera_dist(dx, dy);
    if (flat < 2.0) { g_camera_count.refused++; return; }
    const double a = ret == 0x3386 || ret == 0xBE08 ? camera_bearing_of(dx, -dy) : camera_bearing_of((o[2] - p[2]) / 32.0, flat);
    const uint16_t now = (uint16_t)(unsigned)llround(a);
    {   /* F117_CAMERA_LOG=1 (diagnostic): the game's own rounded arguments beside the exact ones */
        static int on = -1; if (on < 0) on = getenv("F117_CAMERA_LOG") != NULL;
        if (on) fprintf(stderr, "[camera] clock %llu %04X of %d %d exactly %.3f %.3f: %u\n", (unsigned long long)c->icount, ret, (int16_t)rd16(m->mem, ss, (uint16_t)(c->r[R_SP] + 2)),
                        (int16_t)rd16(m->mem, ss, (uint16_t)(c->r[R_SP] + 4)), ret == 0x3386 || ret == 0xBE08 ? dx : (o[2] - p[2]) / 32.0, ret == 0x3386 || ret == 0xBE08 ? -dy : flat, now); }
    g_camera_count.aim++;
    if (ret == 0xBE1F) g_mfd_reach = camera_dist((o[2] - p[2]) / 32.0, flat);
    c->r[R_AX] = now;
    c->ip = cpu_pop16(c);
}
/* The camera's place in the outside views, by compose_emit's rules (matched.c 38281-38700: 84h the place of a second ago, 85h beside the jet, 87h behind it, 88h beyond
 * the jet from the object followed, 89h and 8Bh beyond the object from the jet, a weapon from behind). */
static void camera_exact(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t ss = c->seg[S_SS], ds = c->seg[S_DS];
    if (rd16(m->mem, ss, c->r[R_SP]) != 0x3573) return;
    const unsigned view = rd16(m->mem, ds, 0xC0A6), tag = rd16(m->mem, ds, 0xDED4);
    if (!(view & 0x80)) return;                                      /* the camera is the jet: nudge() has its part of a unit */
    double p[3], o[3], x, n, h;
    const double was[3] = { (double)(int32_t)rd32(m->mem, ds, 0xB2B4), (double)(int32_t)(0x00100000u - rd32(m->mem, ds, 0xB77E)), (double)(int16_t)rd16(m->mem, ds, 0xB788) };
    const unsigned zoom = rd16(m->mem, ds, 0x3D9E) & 15;
    const double reach = 24.0 * (1u << zoom), up = 4.0 * (1u << zoom), turned = camera_turn(rd16(m->mem, ds, 0xE478)), pitch = camera_turn((int16_t)rd16(m->mem, ds, 0xC0A8));
    double slack = 2.0;
    g_eye_frac[0] = g_eye_frac[1] = g_eye_frac[2] = 0.0;
    camera_own(m, ds, p);
    if (view == 0x84) { x = was[0] + g_chase_frac[0]; n = was[1] + g_chase_frac[1]; h = was[2] + g_chase_frac[2]; }
    else if (view == 0x85 || view == 0x87) {
        const double a = camera_turn((uint16_t)(rd16(m->mem, ds, 0x2DEE) + (view == 0x85 ? 0x4000 : 0x8000)));
        x = p[0] + reach * sin(a); n = p[1] - reach * cos(a); h = p[2] + (view == 0x85 ? 24.0 : up);
    } else if (view == 0x88 || view == 0x89 || view == 0x8B) {
        camera_object(m, ds, o);
        if (!(tag & 0x180)) {
            const uint16_t at = (uint16_t)(0x3C3A + 0x1C * tag);
            const double a = camera_turn(rd16(m->mem, ds, (uint16_t)(at + 8))), q = camera_turn((int16_t)(rd16(m->mem, ds, (uint16_t)(at + 10)) - 0x400)), back = 16.0 * (1u << zoom);
            x = o[0] - back * cos(q) * sin(a); n = o[1] + back * cos(q) * cos(a); h = o[2] - back * sin(q);
            slack = 36.0;                                             /* the game has the weapon in whole map units */
        } else if (view == 0x88) { x = p[0] - reach * cos(pitch) * sin(turned); n = p[1] + reach * cos(pitch) * cos(turned); h = p[2] + up - reach * sin(pitch); }
        else { x = o[0] - reach * cos(pitch) * sin(turned); n = o[1] + reach * cos(pitch) * cos(turned); h = o[2] + up - reach * sin(pitch); }
    } else return;                                                    /* 8Ch: a fixed place in whole map units */
    if (h < 16.0) h = 16.0;                                           /* 3579h: never lower */
    const double held = was[2] < 16.0 ? 16.0 : was[2];
    if (fabs(x - was[0]) > slack || fabs(n - was[1]) > slack || fabs(h - held) > slack) {    /* not the rule above after all: the game's place, its rounding left in */
        static int told; g_camera_count.refused++;
        if (told < 5) { told++; fprintf(stderr, "[camera] view %02X object %04X zoom %u: exact %.2f %.2f %.2f, the game's %.0f %.0f %.0f\n", view, tag, zoom, x, n, h, was[0], was[1], held); }
        return;
    }
    const double wx = floor(x + 0.5), wn = floor(n + 0.5), wh = floor(h + 0.5);
    wr32(m->mem, ds, 0xB2B4, (uint32_t)(int32_t)wx); wr32(m->mem, ds, 0xB77E, 0x00100000u - (uint32_t)(int32_t)wn); wr16(m->mem, ds, 0xB788, (uint16_t)(int16_t)wh);
    g_eye_frac[0] = x - wx; g_eye_frac[1] = n - wn; g_eye_frac[2] = h - wh;
    g_camera_count.place++;
}

/* The camera's place for the right display's picture, as its terrain walk begins (04E6 returning to C254h, the frame BCEF's own): the game takes the target's place in
 * whole map units less its range along the line of sight, so the ground behind a moving target went by in jumps of 32 scene units. Written to the nearest unit where the
 * game keeps it ([B792], [B796], [B834] and the walk's arguments), what is left over in g_mfd_frac. F117_MFD_EXACT=0 leaves the game's. */
static int mfd_exact_on(void)
{
    static int on = -1; if (on < 0) { const char *e = getenv("F117_MFD_EXACT"); on = !(e && atoi(e) == 0) && camera_exact_on(); }
    return on;
}
int rerun_mfd_exact(void) { return mfd_exact_on(); }
static void mfd_exact(machine_t *m)
{
    const cpu_t *c = &m->cpu;
    const uint16_t ss = c->seg[S_SS], ds = c->seg[S_DS], sp = c->r[R_SP], bp = c->r[R_BP];
    g_mfd_frac[0] = g_mfd_frac[1] = g_mfd_frac[2] = 0.0;
    if (!mfd_exact_on()) return;
    const unsigned mode = rd16(m->mem, ss, (uint16_t)(bp + 0x12));
    const double was[3] = { (double)(int32_t)rd32(m->mem, ds, 0xB792), (double)(int32_t)(0x00100000u - rd32(m->mem, ds, 0xB796)), (double)(int32_t)rd32(m->mem, ds, 0xB834) };
    double e[3], slack = 34.0;
    if (mode == 4) {                                                  /* from a weapon: its record in whole map units */
        const unsigned slot = rd16(m->mem, ds, 0xB07C);
        if (slot >= RERUN_PROJECTILE_COUNT || !g_proj_exact[slot].valid) return;
        e[0] = g_proj_exact[slot].x + g_proj_exact[slot].f[0]; e[1] = g_proj_exact[slot].y + g_proj_exact[slot].f[1]; e[2] = g_proj_exact[slot].z + g_proj_exact[slot].f[2];
    } else if (mode == 3 || rd16(m->mem, ss, (uint16_t)(bp - 0x20)) > rd16(m->mem, ds, 0xC5A2)) {       /* near, or straight ahead: the view's own place ([B2B4], [B77E], [B788]) */
        e[0] = (double)(int32_t)rd32(m->mem, ds, 0xB2B4) + g_eye_frac[0]; e[1] = (double)(int32_t)(0x00100000u - rd32(m->mem, ds, 0xB77E)) + g_eye_frac[1];
        e[2] = (double)(int16_t)rd16(m->mem, ds, 0xB788) + g_eye_frac[2];
    } else {
        const double range = 32.0 * rd16(m->mem, ss, (uint16_t)(bp - 0x20)), h = camera_turn(rd16(m->mem, ds, 0xDF00)), p = camera_turn((int16_t)rd16(m->mem, ds, 0x953C));
        mfd_target(m, ds, bp, e);
        e[0] -= range * cos(p) * sin(h); e[1] += range * cos(p) * cos(h); e[2] -= range * sin(p);
        slack = 36.0;
    }
    if (e[2] < 16.0) e[2] = 16.0;
    static int log = -1; if (log < 0) log = getenv("F117_CAMERA_LOG") != NULL;
    const int ok = fabs(e[0] - was[0]) <= slack && fabs(e[1] - was[1]) <= slack && fabs(e[2] - was[2]) <= 4.0;
    if (log || !ok) {
        static int told;
        if (log || told++ < 5) fprintf(stderr, "[camera] right display, clock %llu mode %u: exact %.3f %.3f %.3f, the game's %.0f %.0f %.0f%s\n", (unsigned long long)c->icount, mode, e[0], e[1], e[2], was[0], was[1], was[2], ok ? "" : " (left alone)");
    }
    if (!ok) { g_camera_count.refused++; return; }
    int32_t w[3];
    for (int k = 0; k < 3; k++) { w[k] = (int32_t)floor(e[k] + 0.5); g_mfd_frac[k] = e[k] - w[k]; }
    const uint32_t v[3] = { (uint32_t)w[0], 0x00100000u - (uint32_t)w[1], (uint32_t)w[2] };
    static const uint16_t at[3] = { 0xB792, 0xB796, 0xB834 };
    for (int k = 0; k < 3; k++) { wr32(m->mem, ds, at[k], v[k]); wr32(m->mem, ss, (uint16_t)(sp + 6 + 4 * k), v[k]); }
    g_camera_count.place++;
}

/* ---- the TAC's, the ILS's and the gun sight's exact places (R155) ----
 * These are drawn by the game's own calls at whole old pixels (12 at 4K). At each call the copy works the place out exactly by the game's formula and hands it on in a
 * GLIDE_RECORD just before the call's own record; the picture draws that one there (hud_overlay.c). The game's own calls and values stay as they are.
 *   8ED6  a map point on the TAC: 112 + X, 152 - Y after turning by the heading, 2^(7 - [40B0]) map units a pixel; called for the grid's line ends, the aircraft, the
 *         weapons, the ground objects, the jet and the decoys, told apart by the address it returns to;
 *   114A:0070 a clipped line (the TAC's grid and the weapons' tails), 114A:01DB the box round a target, 114A:03AD a symbol, 114A:03FD a picture (the gun sight, from 7E0B);
 *   87FD and 898F a line and a text of the ILS (971A). */
static F117_TLS struct { double x, y; } g_tac[2];                    /* the last two points of 8ED6: [1] the newer */
static F117_TLS double g_ils_x;
static double camera_turn(double a);
static void glide_label(const machine_t *m, int tx, int ty);
static void glide_bomb_line(const machine_t *m, uint16_t ds, uint16_t ss, uint16_t sp);
static void glide_bomb_bracket(const machine_t *m, uint16_t ds, int k);
static void glide_line(uint64_t icount, double x0, double y0, double x1, double y1, int left, int right, int top, int bottom)
{
    const int32_t v[GLIDE_WORDS] = { GLIDE_LINE, (int32_t)lround(x0 * 256.0), (int32_t)lround(y0 * 256.0), (int32_t)lround(x1 * 256.0), (int32_t)lround(y1 * 256.0), left, right, top, bottom };
    append(GLIDE_RECORD, icount, v, GLIDE_WORDS);
}
static void glide_shift(uint64_t icount, int what, double dx, double dy)
{
    if (fabs(dx) > 16.0 || fabs(dy) > 16.0) return;                  /* not the point it was taken for: the game's place (which is worked out from the jet's place at the step, up to several pixels back) */
    const int32_t v[GLIDE_WORDS] = { what, (int32_t)lround(dx * 256.0), (int32_t)lround(dy * 256.0) };
    append(GLIDE_RECORD, icount, v, GLIDE_WORDS);
}
static void tac_point(const machine_t *m)
{
    const cpu_t *c = &m->cpu;
    const uint16_t ss = c->seg[S_SS], ds = c->seg[S_DS], sp = c->r[R_SP], ret = rd16(m->mem, ss, sp), ax = rd16(m->mem, ss, (uint16_t)(sp + 2)), ay = rd16(m->mem, ss, (uint16_t)(sp + 4));
    const unsigned i = rd16(m->mem, ss, (uint16_t)(c->r[R_BP] - 0x0E));
    const uint16_t jx = rd16(m->mem, ds, 0xC0D0), jy = rd16(m->mem, ds, 0xC0DE);
    double own[3], ux = 0.0, uy = 0.0;                                /* what the point is beyond its whole map unit */
    camera_own(m, ds, own);
    if (ret == 0x8BF2 && i < 64) {
        const uint16_t at = (uint16_t)(0xC16A + 0x24 * i);
        ux = ((double)(int32_t)rd32(m->mem, ds, (uint16_t)(at + 0x08)) + g_air_frac[i][0]) / 32.0 - ax;
        uy = ((double)(int32_t)rd32(m->mem, ds, (uint16_t)(at + 0x0C)) + g_air_frac[i][1]) / 32.0 - ay;
    } else if (ret == 0x8D2D && i < RERUN_PROJECTILE_COUNT && g_proj_exact[i].valid) {
        ux = (g_proj_exact[i].x + g_proj_exact[i].f[0]) / 32.0 - ax; uy = (g_proj_exact[i].y + g_proj_exact[i].f[1]) / 32.0 - ay;
    } else if (ret == 0x8E46) { ux = own[0] / 32.0 - ax; uy = own[1] / 32.0 - ay; }
    if (fabs(ux) > 64.0 || fabs(uy) > 64.0) ux = uy = 0.0;           /* the jet's own word [C0D0] stands still through a step */
    const double s = 1.0 / (double)(1 << ((7 - rd16(m->mem, ds, 0x40B0)) & 31)), h = camera_turn(rd16(m->mem, ds, 0x2DEE));
    const double x = ((int16_t)(uint16_t)(ax - jx) + ux - (own[0] / 32.0 - jx)) * s, y = ((int16_t)(uint16_t)(jy - ay) - uy + (own[1] / 32.0 - jy)) * s;
    g_tac[0] = g_tac[1];
    g_tac[1].x = 112.0 + cos(h) * x - sin(h) * y;
    g_tac[1].y = 152.0 - (sin(h) * x + cos(h) * y);
}
static int glide_exec(machine_t *m)                                  /* 1: the address was one of these */
{
    const cpu_t *c = &m->cpu;
    const uint16_t ss = c->seg[S_SS], ds = c->seg[S_DS], sp = c->r[R_SP], ret = rd16(m->mem, ss, sp), bp = c->r[R_BP];
    static int log = -1; if (log < 0) log = getenv("F117_GLIDE_LOG") != NULL;      /* diagnostic: each exact place beside the game's */
#define ARG(k) ((int16_t)rd16(m->mem, ss, (uint16_t)(sp + (k))))
    const int tx = (int16_t)rd16(m->mem, ds, 0x4A10), ty = (int16_t)rd16(m->mem, ds, 0x4A18);      /* 8ED6's own answer */
    const double dx = g_tac[1].x - tx, dy = g_tac[1].y - ty;
    switch (c->ip) {
    case 0x8ED6: tac_point(m); return 1;
    case 0xB7E6: mfd_puff_size(m); return 1;
    case 0x1B2E: glide_smoke(m); return 1;
    case 0x0070:
        if (ret == 0x8B5A || ret == 0x8BBD) {                         /* far calls return five bytes on: 8B55, 8BB8 are the calls */
            if (log) fprintf(stderr, "[glide] grid %d %d %d %d exactly %.2f %.2f %.2f %.2f\n", ARG(4), ARG(6), ARG(8), ARG(10), g_tac[0].x, g_tac[0].y, g_tac[1].x, g_tac[1].y);
            glide_line(c->icount, g_tac[0].x, g_tac[0].y, g_tac[1].x, g_tac[1].y, ARG(12), ARG(14), ARG(16), ARG(18));
        } else if (ret == 0x8D09) {
            const double a = camera_turn(rd16(m->mem, ss, (uint16_t)(bp - 4))), len = rd16(m->mem, ss, (uint16_t)(bp - 0x12));
            if (log) fprintf(stderr, "[glide] weapon %d %d %d %d exactly %.2f %.2f %.2f %.2f\n", ARG(4), ARG(6), ARG(8), ARG(10), g_tac[1].x, g_tac[1].y, g_tac[1].x - len * sin(a), g_tac[1].y + len * cos(a));
            if (fabs(dx) < 16.0 && fabs(dy) < 16.0)
                glide_line(c->icount, g_tac[1].x, g_tac[1].y, g_tac[1].x - len * sin(a), g_tac[1].y + len * cos(a), ARG(12), ARG(14), ARG(16), ARG(18));
        } else if (ret == 0x8868 && rd16(m->mem, ss, (uint16_t)(sp + 30)) == 0xAE40) glide_bomb_line(m, ds, ss, sp);      /* through 881F, the HUD's clipped line */
        return 1;
    case 0x0006:
        if (ret == 0xAF45 || ret == 0xAF59 || ret == 0xAF74) glide_bomb_bracket(m, ds, ret == 0xAF45 ? 0 : ret == 0xAF59 ? 1 : 2);
        return 1;
    case 0x01DB:
        if (ret == 0x8C1D || ret == 0x8C44 || ret == 0x8DA6 || ret == 0x8DCA) {
            if (log) fprintf(stderr, "[glide] box %04X at %d %d exactly %.2f %.2f\n", ret, tx, ty, g_tac[1].x, g_tac[1].y);
            glide_shift(c->icount, GLIDE_BOX, dx, dy);
        }
        return 1;
    case 0x03AD:
        if (ret >= 0x8A90 && ret < 0x8ED6) {
            if (log) fprintf(stderr, "[glide] symbol %04X at %d %d exactly %.2f %.2f\n", ret, tx, ty, g_tac[1].x, g_tac[1].y);
            glide_shift(c->icount, GLIDE_PICTURE, dx, dy);
        }
        return 1;
    case 0x03FD:
        if (ret == 0x7E10 && g_sight.valid) {
            const double unit = (double)(1 << ((m->mem[(((uint32_t)ds << 4) + 0x294B) & 0xFFFFF] + 4) & 31)), x = 0x9F + g_sight.x / unit - 6.0, y = 0x34 + g_sight.y / unit - 5.0;
            if (log) fprintf(stderr, "[glide] sight %d %d exactly %.2f %.2f\n", ARG(4), ARG(6), x, y);
            glide_shift(c->icount, GLIDE_PICTURE, x - ARG(4), y - ARG(6));
        }
        return 1;
    case 0x87FD:
        if (ret == 0x97C1 || (ret > 0x97C1 && ret < 0x983E)) {        /* the ILS: the needle across, then the one up and down (971A's rules, unrounded) */
            const uint16_t at = (uint16_t)(0xB2D0 + 16 * rd16(m->mem, ds, 0xE00C)); double own[3];
            camera_own(m, ds, own);
            const double x = rd16(m->mem, ds, at) - own[0] / 32.0, y = rd16(m->mem, ds, (uint16_t)(at + 2)) - own[1] / 32.0;
            if (ret == 0x97C1) {
                double a = fmod(hud_bearing_f(x, (y < 0 ? -fabs(x) : fabs(x)) - y) - rd16(m->mem, ds, 0x2DEE), 65536.0);
                if (a >= 32768.0) a -= 65536.0; else if (a < -32768.0) a += 65536.0;
                g_ils_x = 159.0 + a / 256.0;
                if (g_ils_x < 139.0) g_ils_x = 139.0; else if (g_ils_x > 181.0) g_ils_x = 181.0;
                if (log) fprintf(stderr, "[glide] ILS across %d exactly %.2f\n", ARG(2), g_ils_x);
                if (fabs(g_ils_x - ARG(2)) < 8.0) glide_line(c->icount, g_ils_x, ARG(4), g_ils_x, ARG(8), 0, 319, 0, 199); else g_ils_x = ARG(2);
            } else {
                const int ship = m->mem[(((uint32_t)ds << 4) + ((at + 7) & 0xFFFF)) & 0xFFFFF] & 2;
                double u = ship ? (own[2] - 128.0) / 128.0 - (fabs(y) - 24.0) / 32.0 : own[2] / 128.0 - (fabs(y) - 56.0) / 64.0;
                u = 56.0 + (u < -16.0 ? -16.0 : u > 16.0 ? 16.0 : u);
                if (log) fprintf(stderr, "[glide] ILS height %d exactly %.2f\n", ARG(4), u);
                if (fabs(u - ARG(4)) < 8.0) glide_line(c->icount, ARG(2), u, ARG(6), u, 0, 319, 0, 199);
            }
        } else if (ret == 0xB2EA || ret == 0xB304 || ret == 0xB31E || ret == 0xB338 || ret == 0xB3FD || ret == 0xB40F || ret == 0xB421 || ret == 0xB433) glide_seeker(m, ds, ss, ret, bp);
        return 1;
    case 0x898F:
        if (ret == 0x97D8) glide_shift(c->icount, GLIDE_TEXT, g_ils_x - 6.0 - ARG(4), 0.0);
        else if (ret == 0xB575) glide_label(m, tx, ty);               /* the name under a detected ground site (B4F5): with its box */
        return 1;
    default: return 0;
    }
#undef ARG
}

rerun_projectile_key rerun_projectile_read(const uint8_t *mem, uint16_t ds, unsigned slot)
{
    const uint16_t at = (uint16_t)(0x3C3A + 0x1C * slot);
    const uint16_t type = rd16(mem, ds, (uint16_t)(at + 0x10));
    return (rerun_projectile_key){
        rd16(mem, ds, (uint16_t)(0x33A4 + 0x12 * type)),
        rd16(mem, ds, (uint16_t)(at + 0x0E)) != 0,
        {rd16(mem, ds, at), rd16(mem, ds, (uint16_t)(at + 2)), rd16(mem, ds, (uint16_t)(at + 4))}
    };
}

unsigned rerun_hit_projectiles(const machine_t *live)
{
    const uint8_t *mem = live->mem;
    const uint16_t ds = live->cpu.seg[S_DS];
    if ((int16_t)rd16(mem, ds, 0x9D3C) <= 0) return 0;
    /* VGAME 6F1B leaves the incoming projectile in its slot for 2*S ticks
     * after the hit. Only this short post-impact draw needs a new pose. */
    const unsigned remaining = 2u * rd16(mem, ds, 0x368E);
    unsigned slots = 0;
    for (unsigned slot = 0; slot < 8; slot++) {
        const unsigned life = rd16(mem, ds, (uint16_t)(0x3C48 + 0x1C * slot));
        if (life && life <= remaining) slots |= 1u << slot;
    }
    return slots;
}

static int g_wide_pct;   /* defined below (rerun_set_wide) */
/* A projectile's position is kept in whole map units (the record's +0/+2 x and y; BB0D receives them shifted left by 5 into 32-bit scene
 * units). A missile one to four map units from the eye, interpolated between two steps and rounded to a whole map unit, snapped by up to
 * half a unit against a camera that moves smoothly in scene units: the owner's jittery missile (25 Nov 23:27). The restricted copy keeps
 * each reposed slot's exact position in scene units here and hands it to BB0D in place of the rounded one. */
static F117_TLS int g_proj_k = -1;      /* the render copy's BB0D hook (the wide copy): the same exact position for every picture copy, not only the restricted one */
static int projectile_exact_exec(machine_t *m)
{
    cpu_t *c = &m->cpu;
    if (c->ip == 0xBB0D) {
        /* The projectile loop's model call (9DDE, returning to 9DE1) with SI the slot's record offset: words at SP+4/6 the 32-bit x,
         * SP+8/A the 32-bit y, SP+C the height (matched.c, projectile loop and VGAME BB0D). Give it the exact interpolated position. */
        const uint16_t ss = c->seg[S_SS], sp = c->r[R_SP];
        const unsigned slot = c->r[R_SI] / 0x1C;
        if (rd16(m->mem, ss, sp) == 0x9DE1 && c->r[R_SI] % 0x1C == 0 && slot < RERUN_PROJECTILE_COUNT && g_proj_exact[slot].valid) {
            wr16(m->mem, ss, (uint16_t)(sp + 4), (uint16_t)g_proj_exact[slot].x);
            wr16(m->mem, ss, (uint16_t)(sp + 6), (uint16_t)((uint32_t)g_proj_exact[slot].x >> 16));
            wr16(m->mem, ss, (uint16_t)(sp + 8), (uint16_t)g_proj_exact[slot].y);
            wr16(m->mem, ss, (uint16_t)(sp + 10), (uint16_t)((uint32_t)g_proj_exact[slot].y >> 16));
            wr16(m->mem, ss, (uint16_t)(sp + 12), (uint16_t)g_proj_exact[slot].z);
        }
        if (rd16(m->mem, ss, sp) == 0x9E46 && g_flare_exact.valid) {          /* the flare's model call (9E43): the same argument layout */
            wr16(m->mem, ss, (uint16_t)(sp + 4), (uint16_t)g_flare_exact.x);
            wr16(m->mem, ss, (uint16_t)(sp + 6), (uint16_t)((uint32_t)g_flare_exact.x >> 16));
            wr16(m->mem, ss, (uint16_t)(sp + 8), (uint16_t)g_flare_exact.y);
            wr16(m->mem, ss, (uint16_t)(sp + 10), (uint16_t)((uint32_t)g_flare_exact.y >> 16));
            wr16(m->mem, ss, (uint16_t)(sp + 12), (uint16_t)g_flare_exact.z);
        }
    }
    return 0;
}
static int projectile_copy_exec(void *user, machine_t *m, unsigned hook)
{
    if (hook < 5) {
        const int r = remaster_live_exec(user, m, hook);
        /* The per-frame draw routine's entry (VGAME 1450, the horizon bands: 16 sky and 16 ground fills in software, about 214,000 of this pass's
         * 221,000 instructions, 4.5 of its 4.7 ms) paints nothing this pass keeps: only the projectile's own primitives are used. Return from it
         * (a near call; the caller pops its argument). */
        if (hook == 2 && m->cpu.ip == 0x1450) m->cpu.ip = cpu_pop16(&m->cpu);
        return r;
    }
    cpu_t *c = &m->cpu;
    if (c->ip == 0xBB0D) return projectile_exact_exec(m);
    if (c->ip == 0x03AB) return turn_exact(m);
    {   /* The projectile loop's placement test (B5DC, called from 9D86 and returning to 9D89) decides whether a slot is on
         * screen ([4A10] is FFFFh when not) and whether it is a model or a dot ([DEBE] above -32). The scene copies make
         * that call with the view matrix the Remastered view uses (wide_air_exec: every row divided by the reach,
         * F117_WIDE_AIR_REACH, default 200; the x row also by three times the width percentage), so a missile in the wide
         * margins, or at up to twice the game's distance, is drawn as a model there. This copy makes the same call with
         * the same matrix, or it would drop a missile the step scenes drew and the picture would switch between the
         * two (owner, 25 Nov 23:27). The matrix is the game's own again when the call returns. */
        static F117_TLS int16_t saved[9];
        static F117_TLS int have_saved;
        const uint16_t ds = c->seg[S_DS];
        if (c->ip == 0xB5DC && rd16(m->mem, c->seg[S_SS], c->r[R_SP]) == 0x9D89) {
            const int reach = air_reach();
            static int env = -2;
            if (env == -2) { const char *e = getenv("F117_WIDE_VIEW"); env = e ? atoi(e) : -1; }
            const int pct = env >= 100 ? env : g_wide_pct;
            if (pct > 100 && !getenv("F117_WIDE_NO_AIR")) {
                for (int col = 0; col < 3; col++)
                    for (int row = 0; row < 3; row++) {
                        const uint16_t at = (uint16_t)(0xB082 + 6 * col + 2 * row);
                        const int64_t w = (int16_t)rd16(m->mem, ds, at);
                        saved[3 * col + row] = (int16_t)w;
                        const int64_t div = (int64_t)reach * (row == 0 ? pct * 3 : 100);   /* in 1/10000, as wide_air_exec */
                        wr16(m->mem, ds, at, (uint16_t)(int16_t)(w * 10000 / div));
                    }
                have_saved = 1;
            }
            return 0;
        }
        if (c->ip == 0x9D89 && have_saved) {
            for (int col = 0; col < 3; col++)
                for (int row = 0; row < 3; row++)
                    wr16(m->mem, ds, (uint16_t)(0xB082 + 6 * col + 2 * row), (uint16_t)saved[3 * col + row]);
            have_saved = 0;
            return 0;
        }
    }
    const uint16_t ret = rd16(m->mem, c->seg[S_SS], c->r[R_SP]);
    if (c->ip == 0x04C7 && ret == 0x0410) {
        /* Skip the scene dispatch's timer wait in this draw-only copy. */
        wr16(m->mem, c->seg[S_SS], (uint16_t)(c->r[R_SP] + 2), 0);
        return 0;
    }
    if (c->ip != 0x04E6 || ret != 0x04A2) return 0;
    /* Scene dispatch calls the terrain walk with eight words. Skip the
     * walk and stop after the moving-object and deferred-draw passes. */
    m->trap_on = 1;
    m->trap_cs = c->seg[S_CS];
    m->trap_ip = 0x04AB;
    m->trap_sp = (uint16_t)(c->r[R_SP] + 18);
    c->ip = cpu_pop16(c);
    return 0;   /* the hook's handled return would pop a far address */
}

int rerun_draw_projectiles(const rerun_snap *a, const rerun_snap *b, double t,
                           const rerun_snap *pose_a, const rerun_snap *pose_b, double pose_t,
                           unsigned slots, remaster_live *scene)
{
    if (!a || !a->valid || !pose_a || !pose_a->valid || !slots || !scene) return 0;
    const uint16_t ds = a->m.cpu.seg[S_DS];
    if (rd16(a->mem, ds, 0xC0A6) != 0) return 0;
    static machine_t copy;
    static uint8_t *mem;
    static void *pending, *fix_pending;
    if (!mem) mem = malloc(MEM_SIZE);
    if (!pending) pending = malloc(observe_pending_size());
    if (!fix_pending) fix_pending = malloc(fixes_pending_size());
    if (!mem || !pending || !fix_pending) return 0;

    copy_machine_init(&copy, mem, a);
    copy.engine = ENGINE_INTERP;   /* this pass stops within a matched scene routine */
    /* the pass draws a model; the sound driver's timer interrupt took about 90% of its 221,000 instructions (sampled 26 Nov: segments 291E and 087B), and nothing it does is drawn */
    copy.pic_imr = 0xFF;
    copy.irq0_next = ~0ull;
    g_eye_frac[0] = g_eye_frac[1] = g_eye_frac[2] = 0; g_nudge_t = 0; set_stages(a, NULL, 0.0);
    memset(g_own_frac, 0, sizeof g_own_frac); memset(g_air_frac, 0, sizeof g_air_frac); memset(g_chase_frac, 0, sizeof g_chase_frac); memset(g_puff_part, 0, sizeof g_puff_part); memset(g_round_part, 0, sizeof g_round_part); g_flare_exact.valid = 0;
    memset(g_mfd_frac, 0, sizeof g_mfd_frac); g_mfd_reach = -1.0;
    if (b && b->valid && t > 0)
        nudge(mem, ds, a, b, b->m.cpu.seg[S_DS], t > 1 ? 1 : t);
    for (unsigned slot = 0; slot < RERUN_PROJECTILE_COUNT; slot++) {
        const uint16_t at = (uint16_t)(0x3C3A + 0x1C * slot);
        g_proj_exact[slot].valid = 0;
        if ((slots & (1u << slot)) && pose_b && pose_b->valid) {
            const uint16_t ads = pose_a->m.cpu.seg[S_DS], bds = pose_b->m.cpu.seg[S_DS];
            /* the same condition as nudge_projectile: alive in both steps with the same type */
            if (rd16(pose_a->mem, ads, (uint16_t)(at + 0x0E)) && rd16(pose_b->mem, bds, (uint16_t)(at + 0x0E)) &&
                rd16(pose_a->mem, ads, (uint16_t)(at + 0x10)) == rd16(pose_b->mem, bds, (uint16_t)(at + 0x10))) {
                const double tt = pose_t < 0 ? 0 : pose_t > 1 ? 1 : pose_t;
                const uint16_t xa = rd16(pose_a->mem, ads, at), ya = rd16(pose_a->mem, ads, (uint16_t)(at + 2)), za = rd16(pose_a->mem, ads, (uint16_t)(at + 4));
                g_proj_exact[slot].x = (int32_t)((uint32_t)xa << 5) + lerp_i((int32_t)sdiff(xa, rd16(pose_b->mem, bds, at)) * 32, tt);
                g_proj_exact[slot].y = (int32_t)((uint32_t)ya << 5) + lerp_i((int32_t)sdiff(ya, rd16(pose_b->mem, bds, (uint16_t)(at + 2))) * 32, tt);
                g_proj_exact[slot].z = (int16_t)(za + lerp_i(sdiff(za, rd16(pose_b->mem, bds, (uint16_t)(at + 4))), tt));
                g_proj_exact[slot].valid = 1;
            }
        }
        if (slots & (1u << slot)) {
            const uint16_t ads = pose_a->m.cpu.seg[S_DS];
            for (unsigned word = 0; word < 0x1C; word += 2) {
                const uint16_t addr = (uint16_t)(at + word);
                wr16(mem, ds, addr, rd16(pose_a->mem, ads, addr));
            }
            if (pose_b && pose_b->valid)
                nudge_projectile(mem, ds, at, &pose_a->m, &pose_b->m, pose_a->mem, ads, pose_b->mem, pose_b->m.cpu.seg[S_DS], pose_t);
        } else wr16(mem, ds, (uint16_t)(at + 0x0E), 0);
    }
    for (unsigned slot = 0; slot < 16; slot++)
        wr16(mem, ds, (uint16_t)(0x3A08 + 8 * slot), 0);
    wr16(mem, ds, 0xDEFC, 0);   /* aircraft count */
    wr16(mem, ds, 0xC62E, 0);   /* flare altitude */
    wr16(mem, ds, 0x3D94, 0);   /* ground selection */
    wr16(mem, ds, 0x3D92, 0xFFFF);

    const uint16_t cs = copy.cpu.seg[S_CS];
    copy.exec_hook_n = 0;
    remaster_live_arm(scene, &copy, cs);
    copy.exec_hook[copy.exec_hook_n].cs = cs;
    copy.exec_hook[copy.exec_hook_n++].ip = 0x04E6;
    copy.exec_hook[copy.exec_hook_n].cs = cs;
    copy.exec_hook[copy.exec_hook_n++].ip = 0x04C7;
    copy.exec_hook[copy.exec_hook_n].cs = cs;
    copy.exec_hook[copy.exec_hook_n++].ip = 0xB5DC;
    copy.exec_hook[copy.exec_hook_n].cs = cs;
    copy.exec_hook[copy.exec_hook_n++].ip = 0x9D89;
    if (copy.exec_hook_n < EXEC_HOOKS_MAX) { copy.exec_hook[copy.exec_hook_n].cs = cs; copy.exec_hook[copy.exec_hook_n++].ip = 0xBB0D; }
    if (copy.exec_hook_n < EXEC_HOOKS_MAX && turn_exact_on()) { copy.exec_hook[copy.exec_hook_n].cs = (uint16_t)(cs + 0x1452); copy.exec_hook[copy.exec_hook_n++].ip = 0x03AB; }
    copy.hooks.exec = projectile_copy_exec;
    copy.hooks.user = scene;
    remaster_live_copy_begin(scene);

    const f117_observer *observer = g_f117_observer;
    observe_pending_save(pending);
    fixes_pending_save(fix_pending);
    observe_set(NULL);
    observe_pending_clear();
    fixes_pending_restore(a->fix_pending);
    const int result = machine_run(&copy, copy.cpu.icount + 1000000);
    fixes_pending_restore(fix_pending);
    observe_pending_restore(pending);
    observe_set(observer);
    free(copy.opl_sched);
    copy.opl_sched = NULL;
    return result == RUN_TRAP;
}

void rerun_set_collector(const rerun_collector *c)
{
    if (c) g_collector = *c; else memset(&g_collector, 0, sizeof g_collector);
    drawlist_box_overlay(g_collector.overlay_line != NULL);
}

/* The widened view for the margins (docs/remastered-design.md, step 4). VGAME's cull (0x0E3AC, which calls 0x0E3BF) rejects an object whose
 * view-space |x'| exceeds 1.25 x ((|z'| + T) >> cl), T the side allowance of the mode, table[mode] at [E56A] (eight words). T is all the
 * allowance the game makes for an object's own size, so a hangar was dropped as soon as its centre crossed the original screen's edge.
 * In the copy only, every T is raised to 18,000 (the sum with |z'| must stay under 0x7FFF: the far plane is 13,332), which every caller
 * of the cull sees (it is reached by direct calls in compiled code as well as through its entry, where a hook would have missed it). */
static int g_wide_pct = 100;
void rerun_set_wide(int percent) { g_wide_pct = percent < 100 ? 100 : percent > 400 ? 400 : percent; }

/* Aircraft (the parked jets, the other planes) are tested by their own routine, VGAME 0xB5DC, before any model is asked for: it puts the
 * aircraft's position into view space with the matrix at DS:[B082..] (row a of it: the words at B082 + 2a, B088 + 2a, B08E + 2a) and keeps
 * it while |x'| is within about |z'|, a 45-degree cone, so a jet in the wide margins is never drawn. The aircraft loop reaches 0xB5DC
 * through the run loop, so an exec hook sees it: at the first call of a copy's frame it divides the x row by the view's width factor,
 * which widens that cone by the same factor (the aircraft's own drawing does not read that row; its position on the 320-pixel screen,
 * [4A10], is off in the copy, which only the margins see). */
/* Scenery distance. The terrain walk (VGAME 04E6) draws, on each of four rings, only nine cells of a 4 x 4 block around the viewer's own cell
 * (the sector table at [034C], offsets -1..2). The rings are four grids over the one static world: ring 4 the coarsest (an 8 x 8 map of cells
 * 262,144 units wide), ring 1 the finest (a 256 x 256 map of cells 4,096 units wide, from 0810's scales 1, 4, 16 and 64), and each object
 * lives on exactly one ring by size, so the small things (lit windows, roofs, patches, the radar dish) show only a few cells out. The
 * guest keeps a cell's position as a 16-bit (offset << 12), so an offset beyond -8..7 cells wraps: that is the far limit of any ring
 * (28,672 units on ring 1, 114,688 on ring 2, 458,752 on ring 3, the whole map on ring 4), and why shifting the table six or twelve
 * cells drew nothing. The copy's extra walks therefore feed the walker explicit cells: row r of the table is the X offsets of sector r and the
 * Y offsets of sector r + 2 (nine pairs), so a pass writes up to nine chosen (dx, dy) offsets into the rows of the current sector, enables
 * one ring, and calls 04E6 with all eight original words (pitch forced level, because a steep downward pitch reads the near tables [04CC] instead).
 * The guest's own cull (E3AC, E3BF) and tile lookup (0871) then decide what is seen; cells the game's own call draws are skipped. The far plane
 * [48E6] is raised and the side allowances lowered so their sum with the depth stays under 7FFFh. The reach is adjustable:
 * rerun_set_distance (world units; the menu's Draw distance) or F117_WIDE_DISTANCE; 0 turns the extra walks off. See docs/scenery-distance.md. */
/* The terrain map, read natively (VGAME 0871 and 0810, matched in matched.c): which tile a cell holds on a ring, and whether it holds anything.
 * Level 4 is an 8-wide byte map at DS:B03C (cells offset by 2), level 3 a 16-wide one at 9F98; levels 2, 1 and 0 read a 4 x 4 block of their parent
 * at 9D40, 9B38 and 9934. A cell outside [0506 + 2 level] answers tile 0, which is a real tile: the guest would draw tile 0's objects there, so
 * the extra walks never ask for such a cell. A tile's object count is [061E + 2 (32 ring + tile)]; a cell with none draws nothing. */
static int cell_tile(const machine_t *m, uint16_t ds, int level, int x, int y)
{
    if (level == 4) { x += 2; y += 2; }
    if (x < 0 || y < 0 || x >= (int16_t)rd16(m->mem, ds, (uint16_t)(0x506 + 2 * level)) || y >= (int16_t)rd16(m->mem, ds, (uint16_t)(0x506 + 2 * level))) return -1;
    if (level == 4) return m->mem[(((uint32_t)ds << 4) + (uint16_t)(0xB03C + x + y * 8)) & 0xFFFFF];
    if (level == 3) return m->mem[(((uint32_t)ds << 4) + (uint16_t)(0x9F98 + x + y * 16)) & 0xFFFFF];
    static const uint16_t block[3] = { 0x9934, 0x9B38, 0x9D40 };
    const int parent = cell_tile(m, ds, level + 1, x >> 2, y >> 2);
    if (parent < 0) return 0;
    return m->mem[(((uint32_t)ds << 4) + (uint16_t)(block[level] + parent * 16 + (y & 3) * 4 + (x & 3))) & 0xFFFFF];
}
/* The viewer's cell on a ring: 0810's scale of a position long (level 1 as it is, 2 to 4 divided by 4, 16, 64 to nearest), shifted down by 12. */
static int64_t cell_scaled(int level, uint32_t v)
{
    static const int shift[5] = { 0, 0, 2, 4, 6 };
    int64_t s = (int32_t)v;
    if (shift[level]) s = (s + ((int64_t)1 << (shift[level] - 1))) >> shift[level];
    return s;
}
static int cell_base(int level, uint32_t v) { return (int)(cell_scaled(level, v) >> 12); }
extern F117_TLS int remaster_prim_source;     /* remaster_scene.c: which placement is emitting primitives (diagnostic, F117_PRIM_HIST) */
static F117_TLS int g_walk_k = -1;               /* the copy's own exec-hook index: set in rerun_begin before the job runs, read by the copy's hooks (shared on purpose) */
/* The copy's far-scenery placement is running (rerun_extra_active). Per thread: with the copy on its own thread (F117_COPY_THREAD=1) a shared flag let the
 * live machine's model hook see the copy's placement as its own, so the live game skipped drawing a model's faces (remaster_live_exec pops the return:
 * less work, ahead in the same clocks, a different screen and machine hash; the copy thread's parity race, slice 307, 24 Nov). */
F117_TLS static int g_walk_busy;
static double walk_ms(void) { return hostsync_ms(); }
static int g_distance = 0;                           /* the Near setting: far scenery one scale coarser (4 times the reach). Far (20000) is two, Maximum (1 << 22) three: the whole map */
void rerun_set_distance(int units) { g_distance = units < 0 ? 0 : units > (1 << 26) ? (1 << 26) : units; }

/* The aircraft reach in percent (R72 A8, owner 4 Dec): how far an aircraft or missile is a model rather than a dot. The game's own (100) when
 * Draw distance is Original, so every Original setting shows the game's dots; 200 (a model at twice the distance) when it is extended. An extra
 * model is the game's own far model with the game's own lights. F117_WIDE_AIR_REACH=PERCENT overrides (diagnostic; at least 100). */
static int air_reach(void)
{
    static int env = -2;
    if (env == -2) { const char *e = getenv("F117_WIDE_AIR_REACH"); env = e ? (atoi(e) < 100 ? 100 : atoi(e)) : -1; }
    return env > 0 ? env : g_distance > 0 ? 200 : 100;
}
static F117_TLS unsigned g_walk_calls;
enum { PROF_MARKS = 8 };
static int g_prof = -1;
static F117_TLS uint64_t g_prof_ic[PROF_MARKS]; static F117_TLS double g_prof_ms[PROF_MARKS]; static F117_TLS int g_prof_set[PROF_MARKS];
static F117_TLS machine_t *g_prof_m;
static double walk_ms(void);
static void rerun_yield_point(void);
void rerun_prof_mark(int label)
{
    if (g_prof <= 0 || label < 0 || label >= PROF_MARKS || !g_prof_m) return;
    g_prof_ic[label] = g_prof_m->cpu.icount; g_prof_ms[label] = walk_ms(); g_prof_set[label] = 1;
}
F117_TLS static int g_coarse_busy;
int rerun_extra_active(void) { return g_walk_busy; }
static int walk_second(machine_t *m)
{
    cpu_t *c = &m->cpu;
    static int env_done;
    if (!env_done) {
        env_done = 1;
        const char *e = getenv("F117_WIDE_DISTANCE");
        if (e) g_distance = atoi(e) < 0 ? 0 : atoi(e);
        const char *s = getenv("F117_WIDE_SCENERY");
        if (s && atoi(s) == 0) g_distance = 0;
    }
    if (g_distance <= 0) return 0;
    const uint64_t icount_before = c->icount;
    const double ms_before = walk_ms();
    int passes = 0;
    static double ring_ins[5], ring_cells[5], ring_passes[5], ring_ms[5]; static unsigned ring_n;
    const size_t values_before = g_out ? g_out->nvals : 0;
    const uint16_t ds = c->seg[S_DS], ss = c->seg[S_SS];
    uint16_t arguments[8];                                              /* 04E6's eight words: heading, pitch, three world-coordinate longs */
    for (int i = 0; i < 8; i++) arguments[i] = rd16(m->mem, ss, (uint16_t)(c->r[R_SP] + 2 + 2 * i));
    arguments[1] = 0;                                                    /* level: a steep downward pitch would read the near tables [04CC] instead */
    static int far_plane = -1;
    if (far_plane < 0) { const char *e = getenv("F117_WIDE_SCENERY_FAR"); far_plane = e ? atoi(e) : 30000; if (far_plane > 32000) far_plane = 32000; }
    uint16_t table[72], enable[5], allow[8], far_was;
    const uint16_t base = rd16(m->mem, ds, 0xE56A);
    for (int i = 0; i < 72; i++) table[i] = rd16(m->mem, ds, (uint16_t)(0x034C + 2 * i));
    for (int r = 1; r <= 4; r++) enable[r] = rd16(m->mem, ds, (uint16_t)(0x04FA + 2 * r));
    for (int md = 0; md < 8; md++) allow[md] = rd16(m->mem, ds, (uint16_t)(base + 2 * md));
    far_was = rd16(m->mem, ds, 0x48E6);
    const unsigned sector = ((uint16_t)(0x1000 - arguments[0])) >> 13, sector_y = (sector + 2) & 7;
    uint16_t sv_r[8], sv_seg[4];
    for (int i = 0; i < 8; i++) sv_r[i] = c->r[i];
    for (int i = 0; i < 4; i++) sv_seg[i] = c->seg[i];
    const uint16_t sv_ip = c->ip, sv_fl = c->flags;
    const uint8_t on = m->trap_on;
    const uint16_t tcs = m->trap_cs, tip = m->trap_ip, tsp = m->trap_sp;
    const uint64_t until = m->run_until, stop = c->stop_at;
    wr16(m->mem, ds, 0x48E6, (uint16_t)far_plane);
    for (int md = 0; md < 8; md++) if (allow[md] > 32600 - far_plane) wr16(m->mem, ds, (uint16_t)(base + 2 * md), (uint16_t)(32600 - far_plane));
    int bad = 0;
    for (int ring = 4; ring >= 1; ring--) {
        const uint64_t ring_ic = c->icount; const int ring_p0 = passes; const double ring_t0 = walk_ms();
        const long cell = 4096L << (2 * (ring - 1));              /* a cell's width in world units on this ring */
        int radius = (int)((g_distance + cell - 1) / cell);
        if (radius > 7) radius = 7;                               /* the 16-bit limit of a cell offset */
        if (radius < 2) radius = 2;
        for (int r = 1; r <= 4; r++) wr16(m->mem, ds, (uint16_t)(0x04FA + 2 * r), r == ring ? enable[r] : 0);
        if (!enable[ring]) continue;
        const int base_x = cell_base(ring, arguments[2] | (uint32_t)arguments[3] << 16), base_y = cell_base(ring, arguments[4] | (uint32_t)arguments[5] << 16);
        int dx[256], dy[256], n = 0;                              /* outward from the viewer's cell, skipping the nine the game's own call draws */
        for (int k = 0; k <= radius; k++)
            for (int y = -k; y <= k; y++)
                for (int x = -k; x <= k; x++) {
                    if ((x < 0 ? -x : x) != k && (y < 0 ? -y : y) != k) continue;
                    int own = 0;
                    for (int i = 0; i < 9; i++) if ((int16_t)table[sector * 9 + i] == x && (int16_t)table[sector_y * 9 + i] == y) own = 1;
                    if (own || n >= 256) continue;
                    const int t = cell_tile(m, ds, ring, base_x + x, base_y + y);       /* outside the map, or no objects there: nothing to draw */
                    if (t < 0 || rd16(m->mem, ds, (uint16_t)(0x061E + 2 * (ring * 32 + t))) == 0) continue;
                    dx[n] = x; dy[n] = y; n++;
                }
        int pad_x = 0, pad_y = 0, have_pad = 0;                  /* an in-map cell with no objects fills the last pass (an outside cell would answer tile 0) */
        for (int y = -7; y <= 7 && !have_pad; y++)
            for (int x = -7; x <= 7 && !have_pad; x++) {
                const int t = cell_tile(m, ds, ring, base_x + x, base_y + y);
                if (t >= 0 && rd16(m->mem, ds, (uint16_t)(0x061E + 2 * (ring * 32 + t))) == 0) { pad_x = x; pad_y = y; have_pad = 1; }
            }
        for (int at = 0; at < n; at += 9) {
            for (int i = 0; i < 9; i++) {
                const int j = at + i < n ? at + i : (have_pad ? -1 : at);   /* (no empty cell anywhere: the pass's first cell again) */
                wr16(m->mem, ds, (uint16_t)(0x034C + 2 * (sector * 9 + i)), (uint16_t)(int16_t)(j >= 0 ? dx[j] : pad_x));
                wr16(m->mem, ds, (uint16_t)(0x034C + 2 * (sector_y * 9 + i)), (uint16_t)(int16_t)(j >= 0 ? dy[j] : pad_y));
            }
            for (int i = 0; i < 8; i++) c->r[i] = sv_r[i];
            for (int i = 0; i < 4; i++) c->seg[i] = sv_seg[i];
            c->flags = sv_fl;
            for (int i = 7; i >= 0; i--) cpu_push16(c, arguments[i]);
            cpu_push16(c, 0x04E6);                                    /* the return address: never run, the trap stops at it */
            c->ip = 0x04E6;
            m->trap_on = 1; m->trap_cs = c->seg[S_CS]; m->trap_ip = 0x04E6; m->trap_sp = (uint16_t)(c->r[R_SP] + 2);
            g_walk_busy = 1;
            int rc = RUN_SLICE;
            const uint64_t limit = c->icount + 200000000ull;          /* a throwaway copy: no slice to keep, only a bound */
            while (rc == RUN_SLICE && c->icount < limit) rc = machine_run(m, limit);
            g_walk_busy = 0;
            if (rc != RUN_TRAP) bad++;
            passes++;
        }
        ring_ms[ring] += walk_ms() - ring_t0; ring_ins[ring] += (double)(c->icount - ring_ic); ring_cells[ring] += n; ring_passes[ring] += passes - ring_p0;
    }
    if (enable[1] && enable[2]) {               /* ring 1 past its reach, drawn at ring 2's scale */
        /* Ring 1's small objects past its own 16-bit reach, drawn through ring 2's coarser scale (a quarter of the units, so four times the
         * range). The ring-2 cell is a 4 x 4 block of ring-1 cells (block table 9B38), so for each ring-2 cell a merged tile list is built in
         * scratch memory from its ring-1 children: each entry's x and y moved by the child's place in the block and all three divided by 4. The
         * ring-2 slot of that cell's tile is pointed at the list for the pass and put back after. The children the ring-1 passes already draw
         * (within r1 cells of the viewer) are left out, so every object is drawn once. */
        const int ring1_cells = (int)((g_distance + 4095) / 4096);
        int r1 = ring1_cells > 7 ? 7 : ring1_cells; if (r1 < 2) r1 = 2;
        const int b1x = cell_base(1, arguments[2] | (uint32_t)arguments[3] << 16), b1y = cell_base(1, arguments[4] | (uint32_t)arguments[5] << 16);
        const int b2x = cell_base(2, arguments[2] | (uint32_t)arguments[3] << 16), b2y = cell_base(2, arguments[4] | (uint32_t)arguments[5] << 16);
        enum { SCRATCH = 0x0F00, MAXITEMS = 225 };
        static unsigned scratch_at = 0xFFFFFFFFu;
        if (scratch_at == 0xFFFFFFFFu) {                          /* a run of zero bytes in the data segment, found once */
            unsigned run = 0; scratch_at = 0;
            for (unsigned a = 0; a < 0x10000; a++) {
                if (m->mem[(((uint32_t)ds << 4) + a) & 0xFFFFF] == 0) { if (++run >= SCRATCH + 16) { scratch_at = a - run + 1 + 8; break; } } else run = 0;
            }
        }
        if (scratch_at) {
            uint8_t keep[SCRATCH];
            const double cb0 = walk_ms();
            for (unsigned k = 0; k < SCRATCH; k++) keep[k] = m->mem[(((uint32_t)ds << 4) + scratch_at + k) & 0xFFFFF];
            struct item { int pdx, pdy, t2, at, n; } items[MAXITEMS]; int nitems = 0;
            int pad_x = 0, pad_y = 0, have_pad = 0, pad_t = 0;
            unsigned used = 0;
            for (int k = 0; k <= 7; k++)
                for (int py = -k; py <= k; py++)
                    for (int px = -k; px <= k; px++) {
                        if ((px < 0 ? -px : px) != k && (py < 0 ? -py : py) != k) continue;
                        const int t2 = cell_tile(m, ds, 2, b2x + px, b2y + py);
                        if (t2 < 0 || nitems >= MAXITEMS) continue;
                        struct { int16_t x, y, z; uint8_t type; } list[160]; int ln = 0;
                        for (int j = 0; j < 4; j++)
                            for (int i = 0; i < 4; i++) {
                                const int fx = (b2x + px) * 4 + i, fy = (b2y + py) * 4 + j;
                                const int dxc = fx - b1x, dyc = fy - b1y, d = (dxc < 0 ? -dxc : dxc) > (dyc < 0 ? -dyc : dyc) ? (dxc < 0 ? -dxc : dxc) : (dyc < 0 ? -dyc : dyc);
                                if (d <= r1 || d > ring1_cells) continue;
                                const int t1 = cell_tile(m, ds, 1, fx, fy);
                                if (t1 < 0) continue;
                                const unsigned cnt = rd16(m->mem, ds, (uint16_t)(0x061E + 2 * (32 + t1))), p = rd16(m->mem, ds, (uint16_t)(0xE330 + 2 * (32 + t1)));
                                for (unsigned e = 0; e < cnt && ln < 160; e++) {
                                    const uint16_t a = (uint16_t)(p + 7 * e);
                                    list[ln].x = (int16_t)(((int16_t)rd16(m->mem, ds, a) + 4096 * i - 6144 + 2) >> 2);
                                    list[ln].y = (int16_t)(((int16_t)rd16(m->mem, ds, (uint16_t)(a + 2)) + 4096 * j - 6144 + 2) >> 2);
                                    list[ln].z = (int16_t)(((int16_t)rd16(m->mem, ds, (uint16_t)(a + 4)) + 2) >> 2);
                                    list[ln].type = m->mem[(((uint32_t)ds << 4) + (uint16_t)(a + 6)) & 0xFFFFF];
                                    ln++;
                                }
                            }
                        if (!ln || used + 7u * ln > SCRATCH) continue;
                        for (int e = 0; e < ln; e++) {
                            const uint16_t a = (uint16_t)(scratch_at + used + 7 * e);
                            wr16(m->mem, ds, a, (uint16_t)list[e].x); wr16(m->mem, ds, (uint16_t)(a + 2), (uint16_t)list[e].y);
                            wr16(m->mem, ds, (uint16_t)(a + 4), (uint16_t)list[e].z); m->mem[(((uint32_t)ds << 4) + (uint16_t)(a + 6)) & 0xFFFFF] = list[e].type;
                        }
                        items[nitems].pdx = px; items[nitems].pdy = py; items[nitems].t2 = t2; items[nitems].at = (int)(scratch_at + used); items[nitems].n = ln;
                        used += 7u * ln; nitems++;
                    }
            unsigned item_tiles = 0;
            for (int q = 0; q < nitems; q++) item_tiles |= 1u << items[q].t2;
            for (int y = -7; y <= 7 && !have_pad; y++)           /* an empty in-map cell whose tile no item uses fills the last pass */
                for (int x = -7; x <= 7 && !have_pad; x++) {
                    const int t = cell_tile(m, ds, 2, b2x + x, b2y + y);
                    if (t >= 0 && !(item_tiles >> t & 1) && rd16(m->mem, ds, (uint16_t)(0x061E + 2 * (64 + t))) == 0) { pad_x = x; pad_y = y; pad_t = t; have_pad = 1; }
                }
            { static double acc; static unsigned nn; acc += walk_ms() - cb0; if (++nn % 300 == 0 && getenv("F117_WIDE_WALK_STATS")) fprintf(stderr, "[walk]   coarse list build: %.2f ms a copy\n", acc / nn); }
            /* the passes: up to nine cells with distinct tiles (the slot is by tile), the rest padded with the empty cell */
            int done[MAXITEMS] = { 0 }, left = nitems;
            for (int r = 1; r <= 4; r++) wr16(m->mem, ds, (uint16_t)(0x04FA + 2 * r), r == 2 ? enable[r] : 0);
            while (left > 0) {
                int pick[9], np = 0; unsigned tiles = 0;
                for (int q = 0; q < nitems && np < 9; q++) if (!done[q] && !(tiles >> items[q].t2 & 1)) { pick[np++] = q; tiles |= 1u << items[q].t2; done[q] = 1; left--; }
                if (!np) break;
                uint16_t sp[9], sn[9];
                for (int i = 0; i < 9; i++) {
                    const int q = i < np ? pick[i] : (have_pad ? -1 : pick[0]);
                    wr16(m->mem, ds, (uint16_t)(0x034C + 2 * (sector * 9 + i)), (uint16_t)(int16_t)(q >= 0 ? items[q].pdx : pad_x));
                    wr16(m->mem, ds, (uint16_t)(0x034C + 2 * (sector_y * 9 + i)), (uint16_t)(int16_t)(q >= 0 ? items[q].pdy : pad_y));
                }
                for (int i = 0; i < np; i++) {
                    const uint16_t sl = (uint16_t)(2 * (64 + items[pick[i]].t2));
                    sp[i] = rd16(m->mem, ds, (uint16_t)(0xE330 + sl)); sn[i] = rd16(m->mem, ds, (uint16_t)(0x061E + sl));
                    wr16(m->mem, ds, (uint16_t)(0xE330 + sl), (uint16_t)items[pick[i]].at); wr16(m->mem, ds, (uint16_t)(0x061E + sl), (uint16_t)items[pick[i]].n);
                }
                for (int i = 0; i < 8; i++) c->r[i] = sv_r[i];
                for (int i = 0; i < 4; i++) c->seg[i] = sv_seg[i];
                c->flags = sv_fl;
                for (int i = 7; i >= 0; i--) cpu_push16(c, arguments[i]);
                cpu_push16(c, 0x04E6);
                c->ip = 0x04E6;
                m->trap_on = 1; m->trap_cs = c->seg[S_CS]; m->trap_ip = 0x04E6; m->trap_sp = (uint16_t)(c->r[R_SP] + 2);
                g_walk_busy = 1; g_coarse_busy = 1;
                int rc = RUN_SLICE;
                const uint64_t limit = c->icount + 200000000ull;
                while (rc == RUN_SLICE && c->icount < limit) rc = machine_run(m, limit);
                g_walk_busy = 0; g_coarse_busy = 0;
                if (rc != RUN_TRAP) bad++;
                passes++;
                for (int i = 0; i < np; i++) {
                    const uint16_t sl = (uint16_t)(2 * (64 + items[pick[i]].t2));
                    wr16(m->mem, ds, (uint16_t)(0xE330 + sl), sp[i]); wr16(m->mem, ds, (uint16_t)(0x061E + sl), sn[i]);
                }
            }
            for (unsigned k = 0; k < SCRATCH; k++) m->mem[(((uint32_t)ds << 4) + scratch_at + k) & 0xFFFFF] = keep[k];
        }
    }
    ring_n++;
    if (getenv("F117_WIDE_WALK_STATS")) { static unsigned mx, calls; const unsigned d = rd16(m->mem, ds, 0x49F4); if (d > mx) mx = d; if (++calls % 300 == 0) fprintf(stderr, "[walk] deferred list after the extra walks: %u of 50 now, %u at most\n", d, mx); }
    m->trap_on = on; m->trap_cs = tcs; m->trap_ip = tip; m->trap_sp = tsp; m->run_until = until; c->stop_at = stop;
    for (int i = 0; i < 72; i++) wr16(m->mem, ds, (uint16_t)(0x034C + 2 * i), table[i]);
    for (int r = 1; r <= 4; r++) wr16(m->mem, ds, (uint16_t)(0x04FA + 2 * r), enable[r]);
    for (int md = 0; md < 8; md++) wr16(m->mem, ds, (uint16_t)(base + 2 * md), allow[md]);
    wr16(m->mem, ds, 0x48E6, far_was);
    if (bad) fprintf(stderr, "[wide] %d extra terrain walks did not return\n", bad);
    {   /* F117_WIDE_WALK_STATS: what the extra walks cost, every 300th copy (stderr) */
        static int stats = -1; static double ms_sum, ins_sum, val_sum, pass_sum; static unsigned n;
        if (stats < 0) stats = getenv("F117_WIDE_WALK_STATS") != NULL;
        if (stats) {
            ms_sum += walk_ms() - ms_before; ins_sum += (double)(c->icount - icount_before); pass_sum += passes; val_sum += (double)((g_out ? g_out->nvals : 0) - values_before);
            if (++n % 300 == 0) {
                fprintf(stderr, "[walk] mean of %u: %.2f ms, %.0f instructions, %.1f passes, %.0f values\n", n, ms_sum / n, ins_sum / n, pass_sum / n, val_sum / n);
                for (int r = 4; r >= 1; r--) fprintf(stderr, "[walk]   ring %d: %.0f cells, %.1f passes, %.0f instructions, %.2f ms\n", r, ring_cells[r] / ring_n, ring_passes[r] / ring_n, ring_ins[r] / ring_n, ring_ms[r] / ring_n);
            }
        }
    }
    for (int i = 0; i < 8; i++) c->r[i] = sv_r[i];
    for (int i = 0; i < 4; i++) c->seg[i] = sv_seg[i];
    c->ip = sv_ip; c->flags = sv_fl;
    return 0;
}

/* ---- Native far scenery ------------------------------------------------------------------------------------------------------------
 * The extra terrain walks above feed the game's own walker explicit cells. The walker keeps a cell's position as a 16-bit word in its ring's
 * units, which is the limit of a ring's reach, and it repeats for every in-between frame the whole per-cell and per-object setup of objects that
 * never move (about four fifths of its placements are culled at once). This path does not use the walker. The terrain is static: once per
 * mission (keyed on the tile data) every object of every ring is listed with its position in its ring's units (cell * 4096 + 2048 + the
 * entry's offsets, the walker's own sum); each copy then, for every object, takes the finest scale (ring 1 .. 4: the unit grows by 4 each time)
 * at which its offset from the eye fits the game's 16-bit camera-relative words, runs the game's own camera transform and cull (VGAME E3BF,
 * ported exactly) on it, and hands only the survivors to the game's placement routine (E2B6) with the scale in [E328] and the eye's position
 * in the same units in [49AC..49B0]: exactly what the walker leaves there. The renderer shrinks a model drawn at a coarser scale than its
 * own ring by the same factor (rerun_scale_shift). Objects the game's own call draws (its nine cells of a ring, where the ring is drawn at
 * all) are left to it. The copy only: the live machine is never touched. */
typedef struct { int32_t x, y, z; int16_t cx, cy; uint8_t ring, type, entry; int8_t on; } far_inst;       /* on: the entry of its tile it stands on (D192), or -1 */
static far_inst *g_inst; static size_t g_ninst, g_cap_inst; static uint64_t g_world_key;
/* The objects are listed cell by cell (row-major per ring), so a window of cells is a few runs of the list: cell_first[ring][row * side + column] is where a cell's
 * objects start, with one more entry at the end. */
static uint32_t *g_cell_first[5]; static int g_cell_lo[5], g_cell_side[5];
F117_TLS static int g_scale_shift;
F117_TLS static int g_air_hold, g_air_hold_id, g_air_hold_unit;   /* R102: the depth and held dot of the aircraft whose model the loop is about to place (rerun_air_hold_take) */
int rerun_air_hold_take(int *id, int *unit) { const int d = g_air_hold; *id = g_air_hold_id; *unit = g_air_hold_unit; g_air_hold = 0; g_air_hold_id = 0; return d; }
/* R102 (owner, 10 Dec 23:15, after the first try kept the dot under the model: "Can't we do a clean swap from dot to model?"): at 4K the model the game
 * swaps in at its dot depth is a few dark screen pixels or none (the game's own drawer emits nothing for it at first, the Original too: long2 13.790 to
 * 13.885 G shows no pixel of it), so the dot vanished and nothing showed for over a second. An aircraft the loop draws as a model (the game's choice or the
 * Remastered reach) keeps its far dot, the same white dot from the same projection as beyond the game's swap (far_air_project), held until the frame's HUD
 * pass; the renderer cancels it (rerun_air_hold_cancel) and draws the model instead once a face of the model covers F117_AIR_SWAP_PX square game pixels
 * (default 0, any face; remaster_live.c air_model_or_dot; then latched); a smaller model's faces are dropped. Never both. F117_AIR_SWAP=0: as before (the reach's models keep the game's
 * dot as well, R72 A9; the game's own models are drawn at any size). */
int rerun_air_swap(void) { static int on = -1; if (on < 0) { const char *e = getenv("F117_AIR_SWAP"); on = !(e && atoi(e) == 0); } return on; }
static F117_TLS struct { int id, unit, range, cancelled, would_cull, would_cull_set, have_centre; double cx, cy; machine_t *m; } g_air_held[32];
static F117_TLS int g_air_nheld, g_air_held_seq;
void rerun_air_hold_cancel(int id) { for (int k = 0; k < g_air_nheld; k++) if (g_air_held[k].id == id) g_air_held[k].cancelled = 1; }
void rerun_air_hold_centre(int id, double x, double y) { for (int k = 0; k < g_air_nheld; k++) if (g_air_held[k].id == id) { g_air_held[k].have_centre = 1; g_air_held[k].cx = x; g_air_held[k].cy = y; } }
/* R102, the lift (F117_AIR_LIFT, default on; 0 off): after the game's swap the aircraft loop places the model, but VGAME E3BF culls it past the object far
 * limits (matched.c camera_cull: the z high word beyond [48E6] or past the class's [48F6 + 2 * [49AA]], the range metric [49A8] beyond [48E6]), so the game
 * draws nothing of it (long2 13.796 to 13.883 G). For a held aircraft the render copy lifts both limits for that one call (BB0D from 9B0E) and puts them back
 * at the next point test (B5DC: every later aircraft, projectile and flare passes it first), the HUD pass or the next frame. The model the game then draws is
 * not shown: the renderer takes its drawn centre (rerun_air_hold_centre) and drops it while the saved limits would have culled it, so the held dot can glide
 * onto the place the model appears. Only the copy's memory is touched; the game is not. */
F117_TLS static int g_lift_on, g_lift_id; F117_TLS static machine_t *g_lift_m; F117_TLS static uint16_t g_lift_save[9];
static int air_lift_enabled(void) { static int on = -1; if (on < 0) { const char *e = getenv("F117_AIR_LIFT"); on = !(e && atoi(e) == 0); } return on; }
static void air_lift(machine_t *m, int id)
{
    if (g_lift_on) return;
    const uint16_t ds = m->cpu.seg[S_DS];
    g_lift_save[0] = rd16(m->mem, ds, 0x48E6);
    for (int i = 0; i < 8; i++) g_lift_save[1 + i] = rd16(m->mem, ds, (uint16_t)(0x48F6 + 2 * i));
    wr16(m->mem, ds, 0x48E6, 0x7FFF);
    for (int i = 0; i < 8; i++) wr16(m->mem, ds, (uint16_t)(0x48F6 + 2 * i), 0x8000);
    g_lift_on = 1; g_lift_id = id; g_lift_m = m;
}
static int air_would_cull(machine_t *m)               /* E3BF's tests with the saved limits, on what it left: z at 4990 (high word 4992), class 49AA, metric 49A8 */
{
    const uint16_t ds = m->cpu.seg[S_DS];
    const int16_t di = (int16_t)rd16(m->mem, ds, 0x4992);
    {   static int fl = -1; if (fl < 0) fl = getenv("F117_AIR_REC_LOG") != NULL;
        if (fl) fprintf(stderr, "[air-lift] clock %llu z hi %d class %u limit %d class limit %d metric %d | z %08X x %08X y %08X\n", (unsigned long long)m->cpu.icount, di, rd16(m->mem, ds, 0x49AA) & 7,
                        (int16_t)g_lift_save[0], (int16_t)g_lift_save[1 + (rd16(m->mem, ds, 0x49AA) & 7)], (int16_t)rd16(m->mem, ds, 0x49A8),
                        (unsigned)rd16(m->mem, ds, 0x4992) << 16 | rd16(m->mem, ds, 0x4990), (unsigned)rd16(m->mem, ds, 0x498A) << 16 | rd16(m->mem, ds, 0x4988), (unsigned)rd16(m->mem, ds, 0x498E) << 16 | rd16(m->mem, ds, 0x498C)); }
    if (di > (int16_t)g_lift_save[0]) return 1;
    /* The near test (the z high word below the class's [48F6 + 2 * [49AA]], the centre that far behind the eye) is not counted (R108, owner 17 Dec: the
     * parked jet by the tower vanished in the 4:3 area and the margin while the Original showed it). The Remastered reach hands BB0D a different scale
     * exponent than the game's own depth would (the copy's -572 against the class's -526 at 10.579 G of session-20261217-160831), so a near jet the
     * game draws failed it here; a model beside the eye is drawn and clipped by Remastered (R46). F117_AIR_NEAR_CULL=1 counts it again (as before). */
    static int near_cull = -1; if (near_cull < 0) { const char *e = getenv("F117_AIR_NEAR_CULL"); near_cull = e && atoi(e) != 0; }
    if (near_cull && di < (int16_t)g_lift_save[1 + (rd16(m->mem, ds, 0x49AA) & 7)]) return 1;
    return (int16_t)rd16(m->mem, ds, 0x49A8) > (int16_t)g_lift_save[0];
}
static void air_unlift(machine_t *m)
{
    if (!g_lift_on || (m && g_lift_m != m)) return;
    const uint16_t ds = g_lift_m->cpu.seg[S_DS];
    const int wc = air_would_cull(g_lift_m);
    for (int k = 0; k < g_air_nheld; k++) if (g_air_held[k].id == g_lift_id && !g_air_held[k].would_cull_set) { g_air_held[k].would_cull = wc; g_air_held[k].would_cull_set = 1; }
    wr16(g_lift_m->mem, ds, 0x48E6, g_lift_save[0]);
    for (int i = 0; i < 8; i++) wr16(g_lift_m->mem, ds, (uint16_t)(0x48F6 + 2 * i), g_lift_save[1 + i]);
    g_lift_on = 0;
}
int rerun_air_hold_would_cull(int id, machine_t *m)
{
    for (int k = 0; k < g_air_nheld; k++) if (g_air_held[k].id == id && g_air_held[k].would_cull_set) return g_air_held[k].would_cull;
    return g_lift_on && g_lift_id == id ? air_would_cull(m) : 0;
}
F117_TLS static int g_far_darken = -1;   /* the far pick being placed by the game: its R47 darkening byte (by the depth in its own ring), for F117_FAR_FADE_ALL */
int rerun_far_darken(void) { return g_far_darken; }
int rerun_scale_shift(void) { return g_scale_shift ? g_scale_shift : (g_coarse_busy ? 2 : 0); }

/* The bytes the list of world objects is built from (world_build, cell_tile), and no others: a change here rebuilds the list (about 83,000 objects, 2 to 2.7 ms in one copy).
 * Each block is 200h bytes, as the game loads it (VGAME 0xE946: 32 tiles of 16 cells). Until 15 December 2026 this read 204h: past 9D40's block lies [9F42], an angle
 * the game changes in flight, so the same list was rebuilt every few pictures. A tile number over 31 would read past its block: then the old length is kept. */
static uint64_t world_key(const machine_t *m, uint16_t ds)
{
    unsigned over = 0;
    for (unsigned k = 0; k < 256; k++) over |= m->mem[(((uint32_t)ds << 4) + (uint16_t)(0x9F98 + k)) & 0xFFFFF] & 0xE0u;
    for (unsigned k = 0; k < 0x200; k++) over |= m->mem[(((uint32_t)ds << 4) + (uint16_t)(0x9D40 + k)) & 0xFFFFF] & 0xE0u;
    const unsigned block_bytes = over ? 0x204 : 0x200;
    uint64_t h = 1469598103934665603ull;
#define MIX(v) (h = (h ^ (uint64_t)(uint8_t)(v)) * 1099511628211ull)
    for (int i = 0; i < 12; i++) MIX(m->mem[(((uint32_t)ds << 4) + 0x506 + i) & 0xFFFFF]);
    for (int r = 1; r <= 4; r++)
        for (int t = 0; t < 32; t++) {
            const unsigned slot = (unsigned)(r * 32 + t), n = rd16(m->mem, ds, (uint16_t)(0x061E + 2 * slot)), p = rd16(m->mem, ds, (uint16_t)(0xE330 + 2 * slot));
            MIX(n); MIX(n >> 8); MIX(p); MIX(p >> 8);
            for (unsigned k = 0; k < 7 * n; k++) MIX(m->mem[(((uint32_t)ds << 4) + (uint16_t)(p + k)) & 0xFFFFF]);
        }
    for (unsigned k = 0; k < 64; k++) MIX(m->mem[(((uint32_t)ds << 4) + (uint16_t)(0xB03C + k)) & 0xFFFFF]);
    for (unsigned k = 0; k < 256; k++) MIX(m->mem[(((uint32_t)ds << 4) + (uint16_t)(0x9F98 + k)) & 0xFFFFF]);
    static const uint16_t blocks[3] = { 0x9934, 0x9B38, 0x9D40 };
    for (int b = 0; b < 3; b++) for (unsigned k = 0; k < block_bytes; k++) MIX(m->mem[(((uint32_t)ds << 4) + (uint16_t)(blocks[b] + k)) & 0xFFFFF]);
#undef MIX
    return h;
}

static void world_build(const machine_t *m, uint16_t ds)
{
    g_ninst = 0;
    for (int r = 1; r <= 4; r++) {
        const int size = (int16_t)rd16(m->mem, ds, (uint16_t)(0x506 + 2 * r));
        const int lo = r == 4 ? -2 : 0, hi = r == 4 ? size - 2 : size;       /* ring 4's map has a two-cell border (cell_tile adds 2) */
        const int side = hi - lo > 0 ? hi - lo : 0;
        free(g_cell_first[r]);
        g_cell_first[r] = (uint32_t *)calloc((size_t)side * side + 1, sizeof(uint32_t));
        g_cell_lo[r] = lo; g_cell_side[r] = g_cell_first[r] ? side : 0;
        for (int y = lo; y < hi; y++)
            for (int x = lo; x < hi; x++) {
                if (g_cell_first[r]) g_cell_first[r][(size_t)(y - lo) * side + (x - lo)] = (uint32_t)g_ninst;
                const int t = cell_tile(m, ds, r, x, y);
                if (t < 0) continue;
                const unsigned slot = (unsigned)(r * 32 + t), n = rd16(m->mem, ds, (uint16_t)(0x061E + 2 * slot)), p = rd16(m->mem, ds, (uint16_t)(0xE330 + 2 * slot));
                for (unsigned e = 0; e < n; e++) {
                    if (g_ninst == g_cap_inst) {
                        g_cap_inst = g_cap_inst ? g_cap_inst * 2 : 4096;
                        g_inst = (far_inst *)realloc(g_inst, g_cap_inst * sizeof *g_inst);
                        if (!g_inst) { g_cap_inst = g_ninst = 0; return; }
                    }
                    const uint16_t a = (uint16_t)(p + 7 * e);
                    far_inst *f = &g_inst[g_ninst++];
                    f->x = x * 4096 + 2048 + (int16_t)rd16(m->mem, ds, a);
                    f->y = y * 4096 + 2048 + (int16_t)rd16(m->mem, ds, (uint16_t)(a + 2));
                    f->z = (int16_t)rd16(m->mem, ds, (uint16_t)(a + 4));
                    f->cx = (int16_t)x; f->cy = (int16_t)y; f->ring = (uint8_t)r; f->entry = (uint8_t)e;
                    f->type = m->mem[(((uint32_t)ds << 4) + (uint16_t)(a + 6)) & 0xFFFFF];
                    f->on = (int8_t)fixes_stands_on(m, ds, (uint16_t)p, (int)n, (int)e);
                }
            }
        if (g_cell_first[r]) g_cell_first[r][(size_t)side * side] = (uint32_t)g_ninst;
    }
}

/* E3BF camera transform. Keep the game's 32-bit wrap before taking the
 * high word of the doubled dot product. */
static int16_t far_axis(const int16_t matrix[9], int axis, int16_t x, int16_t y, int16_t z)
{
    uint32_t a = (uint32_t)((int32_t)matrix[6 + axis] * y);
    a += (uint32_t)((int32_t)matrix[3 + axis] * z);
    a += (uint32_t)((int32_t)matrix[axis] * x);
    return (int16_t)((a << 1) >> 16);
}

/* Side allowances are in the object's own ring units. */
int rerun_why_model(unsigned model)               /* F117_FAR_WHY=M0,M1,...: is this model one of the listed (diagnostic) */
{
    static int init, n, list[8];
    if (!init) { init = 1; const char *e = getenv("F117_FAR_WHY"); for (const char *q = e; q && *q && n < 8; ) { list[n++] = atoi(q); const char *c2 = strchr(q, ','); q = c2 ? c2 + 1 : NULL; } }
    for (int i = 0; i < n; i++) if ((int)model == list[i]) return 1;
    return 0;
}
static int g_up_raised;                          /* the wide copy raised the up allowance table (F117_WIDE_UP_ALLOW), so far_cull clamps it to leave room for the depth */
static const uint16_t *g_allow_saved;           /* the across-test table as the copy had it (the wide copy raises it), before far_scenery lowers it for the coarser levels */
static F117_TLS int g_cull_reason;                       /* which check of the last far_cull call rejected the object (1 far plane, 2 near plane, 3 across, 4 up, 5 metric), diagnostic */
/* The environment switches far_cull and the choosing read, taken once before the choosing runs on several threads. */
static int why_on, skip, force_base;
static void far_cull_init(void)
{
    static int done;
    if (done) return;
    why_on = getenv("F117_CULL_WHY") != NULL;
    { const char *e = getenv("F117_CULL_SKIP"); skip = e ? atoi(e) : 0; }  /* diagnostic mask: 1 across test, 2 up test, 4 metric test (own-level objects only) */
    force_base = getenv("F117_NATIVE_FORCE_BASE") != NULL;               /* experiment, native-walk: ring 4's first entry of a tile is never culled */
    done = 1;
}
static int far_cull(const machine_t *m, uint16_t ds, uint16_t ss, const int16_t matrix[9],
                    int16_t x, int16_t y, int16_t z, int16_t zh, unsigned lod, int shift)
{
    static unsigned why[7];                  /* F117_CULL_WHY: which check first rejects an own-level object (shift 0), printed every 20000 */
#define CULL_FAIL(k) do { g_cull_reason = (k) + 1; if (why_on && shift == 0) { why[k]++; if ((why[0] + why[1] + why[2] + why[3] + why[4] + why[5] + why[6]) % 20000 == 0) fprintf(stderr, "[cull-why] own-level objects: far plane %u, near plane %u, across %u, up %u, metric %u, visible %u, early-visible %u\n", why[0], why[1], why[2], why[3], why[4], why[5], why[6]); } return 0; } while (0)
    if (zh > (int16_t)rd16(m->mem, ds, 0x48E6)) CULL_FAIL(0);
    const uint16_t lod2 = (uint16_t)(lod << 1);
    if (zh < (int16_t)rd16(m->mem, ds, (uint16_t)(lod2 + 0x48F6))) CULL_FAIL(1);
    if (rd16(m->mem, ds, 0x438E) != 0) return 1;
    const int16_t xh = far_axis(matrix, 0, x, y, z), yh = far_axis(matrix, 1, x, y, z);
    const int16_t di = (int16_t)(zh < 0 ? (uint16_t)(-zh) : (uint16_t)zh);   /* |z|, 8000h staying 8000h */
    const uint16_t t_across = (uint16_t)(rd16(m->mem, ds, 0xE56A) + lod2), t_up = (uint16_t)(rd16(m->mem, ds, 0xE570) + lod2);
    const unsigned cl = (m->mem[(((uint32_t)ds << 4) + 0x294B) & 0xFFFFF] ^ 1) & 31;
    /* Own-level objects in native-walk mode: the original table value, not the lowered one (the lowering keeps the coarser levels' sums under 8000h and would reject objects the game keeps). */
    const int16_t across_word = g_allow_saved && shift == 0 && lod < 8 ? (int16_t)g_allow_saved[lod] : (int16_t)rd16(m->mem, ds, t_across);
    int16_t ax = (int16_t)((int16_t)(di + (across_word >> shift)) >> cl);
    int16_t si = (int16_t)(ax + (ax >> 2));
    /* The game's cone (1.25 x the depth plus the allowance) is for its own 4:3 picture. Coarser levels have a small
     * allowance (the lowered table, shifted down), and far_scenery lowers the table to 32600 - far_plane (2600)
     * for own-level far picks (shift == 0) too, so far objects in the wide margins are dropped unless widened.
     * Widen the cone by the wide picture's factor (docs/owner-issues.md R30); F117_FAR_WIDE_ACROSS=0 restores
     * the original cone. */
    static int widen = -1;
    if (widen < 0) { const char *e = getenv("F117_FAR_WIDE_ACROSS"); widen = e ? atoi(e) : 1; }
    if (widen && g_wide_pct > 100) { int32_t w = ((int32_t)si * g_wide_pct) / 100; si = (int16_t)(w > 32767 ? 32767 : w); }
    const int16_t axx = xh < 0 ? (int16_t)-xh : xh;
    if (axx > si && !((skip & 1) && shift == 0)) CULL_FAIL(2);
    /* A raised up allowance (the wide copy) must leave room for the depth in 16 bits, as the across allowance is lowered in the far walks. */
    int16_t up_word = (int16_t)rd16(m->mem, ss, t_up);
    if (g_up_raised) { const int room = 32600 - (int)(int16_t)rd16(m->mem, ds, 0x48E6); if (up_word > room && room > 0) up_word = (int16_t)room; }   /* only with the raised table: off, the game's own value is used unchanged */
    ax = (int16_t)((int16_t)(di + (up_word >> shift)) >> cl);
    int16_t up = ax;
    if (m->mem[(((uint32_t)ds << 4) + 0x368C) & 0xFFFFF] != 0) up = (int16_t)(((int16_t)((up >> 3) + ax)) >> 1);
    const int16_t ayy = yh < 0 ? (int16_t)-yh : yh;
    /* The same for the up test: the original's 3D view ends at the top of the cockpit panel, but the wide picture's margins show the world down to the
     * bottom of the screen, so a far object below the old view's edge (including own-level far picks at shift == 0 since far_scenery caps the table at
     * 32600 - far_plane) was dropped there (R30, lower margins). Percent of the up cone for wide pictures: F117_FAR_WIDE_UP (default 400. Measured on
     * the owner's flights, 7 Nov: 300 and 600 are identical to 400 on one session, 200 loses 93 pixels on the other, 100 loses more; the ceiling is
     * the 16-bit sum with the depth; 100 = the game's cone; shown to add the missing lower-margin lights, docs/owner-issues.md R30). */
    static int widen_up = -1;
    if (widen_up < 0) { const char *e = getenv("F117_FAR_WIDE_UP"); widen_up = e ? atoi(e) : 400; if (widen_up < 100) widen_up = 100; }
    if (widen_up > 100 && g_wide_pct > 100) { int32_t u = ((int32_t)up * widen_up) / 100; up = (int16_t)(u > 32767 ? 32767 : u); }
    if (ayy > up && !((skip & 2) && shift == 0)) CULL_FAIL(3);
    const int16_t metric = (int16_t)(((int16_t)(axx + ayy) >> 2) + di);
    if (!((skip & 4) && shift == 0) && metric > (int16_t)rd16(m->mem, ds, 0x48E6)) CULL_FAIL(4);
    g_cull_reason = 0;
    if (why_on && shift == 0) why[5]++;
    return 1;
}

/* VGAME 1039:011A, scene_detail_level, as E2B6 keeps it in DS:48C4 (the fade by depth): 0 for an orthographic view, else the signed byte of the camera
 * z high word's top (a negative one as 0) halved, the class [49AA] taken off, clamped to 0..31 and halved again; 0 when [43E6] is clear. */
static uint8_t far_detail(const machine_t *m, uint16_t ds, int16_t zh, unsigned lod)
{
    if (m->mem[(((uint32_t)ds << 4) + 0x7D8E) & 0xFFFFF]) return 0;
    int a = (int8_t)(uint8_t)((uint16_t)zh >> 8);
    if (a < 0) a = 0;
    a >>= 1;
    int t = (int8_t)(uint8_t)(a - (int)lod);
    if (t < 0) t = 0;
    if (t > 0x1F) t = 0x1F;
    return m->mem[(((uint32_t)ds << 4) + 0x43E6) & 0xFFFFF] ? (uint8_t)(t >> 1) : 0;
}

/* VGAME 0FBD, scene_override (matched.c): the override table at DS:B79E ([9932] entries of five bytes: ring, entry in the tile, cell x, cell y, and a
 * replacement type), searched from the last down; what the game keeps there is the state of changed objects (a destroyed building shows its wreck). The walker
 * asks it for every entry, with the ring it walks, the entry's number in its tile and the cell's absolute coordinates (low bytes). -1 when there is none. */
static int far_override(const machine_t *m, uint16_t ds, const far_inst *f, const uint8_t (*more)[5], int nmore)
{
    for (int i = nmore - 1; i >= 0; i--)                     /* D34 keeps the records past the game's thirty itself: newest first, as its lookup */
        if (more[i][0] == f->ring && more[i][1] == f->entry && more[i][2] == (uint8_t)f->cx && more[i][3] == (uint8_t)f->cy) return more[i][4];
    const int count = (int16_t)rd16(m->mem, ds, 0x9932);
    for (int i = count - 1; i >= 0; i--) {
        const uint32_t at = ((uint32_t)ds << 4) + (uint16_t)(0xB79E + 5 * i);
        if (m->mem[at & 0xFFFFF] == f->ring && m->mem[(at + 1) & 0xFFFFF] == f->entry && m->mem[(at + 2) & 0xFFFFF] == (uint8_t)f->cx && m->mem[(at + 3) & 0xFFFFF] == (uint8_t)f->cy)
            return m->mem[(at + 4) & 0xFFFFF];
    }
    return -1;
}

typedef struct { int idx, level, ring; uint32_t distance_squared; int16_t x, y, z, ox, oy, oz; uint16_t model; uint8_t darken, darken_game; uint8_t own, defers; int8_t own_k; uint8_t entry; } far_pick;
static int g_order_own;
static int far_pick_cmp(const void *a, const void *b)
{
    const far_pick *p = (const far_pick *)a, *q = (const far_pick *)b;
    if (p->level != q->level) return q->level - p->level;                   /* coarsest (farthest) scale first */
    if (g_order_own) {                                                      /* F117_NATIVE_ORDER=1 (with F117_NATIVE_WALK): the game's own cells last, in its visiting order, entries in tile order */
        if ((p->own_k >= 0) != (q->own_k >= 0)) return p->own_k >= 0 ? 1 : -1;
        if (p->own_k >= 0) return p->own_k != q->own_k ? p->own_k - q->own_k : (int)p->entry - (int)q->entry;
    }
    return p->distance_squared < q->distance_squared ? 1 : p->distance_squared > q->distance_squared ? -1 : 0;
}

/* The picks' order, far_pick_cmp's (coarsest level first, then the farthest first), by a stable radix sort: four counting passes (the squared distance
 * descending in 11, 11 and 10 bits, then the level descending) instead of qsort's comparator calls, which took 0.74 ms for 9,800 picks. Equal keys keep
 * their listing order (qsort's order for them was unspecified). Opt-in (F117_PICK_RADIX=1): it changed 5 pixels of 42 of 1,401 Maximum frames (9 at Far) of the banked
 * flight against qsort's tie order, with the other two flights identical (docs/scenery-distance.md). */
static int g_pick_fast = -1;                      /* the Far object order setting: 0 exact (qsort), 1 fast (radix); -1 not set: F117_PICK_RADIX decides */
void rerun_set_pick_order(int fast) { g_pick_fast = fast ? 1 : 0; }

/* Whether the exact fast sort below will order the picks (then far_sort_exact can also give the permutation). */
static int far_sort_exact_on(size_t n)
{
    if (g_pick_fast < 0) g_pick_fast = getenv("F117_PICK_RADIX") != NULL;        /* the Far object order setting wins once it has been set */
    /* The exact order, fast (R101): the platform qsort's own algorithm on compact records (farsort.h), checked against the platform's qsort before its first use.
     * F117_PICK_QSORT=1 keeps the qsort call itself (to compare the two). */
    static int exact = -1;
    if (exact < 0) { const char *e = getenv("F117_PICK_QSORT"); exact = !(e && atoi(e)) && farsort_usable(); }
    return !g_pick_fast && !g_order_own && n <= 0x7FFFFFFF && exact;
}
static void (*g_choose_par)(void (*fn)(void *, int), void *arg, int parts);
static int g_choose_parts;
/* The steps of the sort on the copy's pool (R192): the records made, sorted (farsort_par_part), and the picks gathered by them and copied back. */
typedef struct { far_pick *p, *out; farsort_rec *rec; size_t n; int parts, step; farsort_job sort; } far_sort_par_job;
static void far_sort_par_part(void *vj, int part)
{
    far_sort_par_job *j = (far_sort_par_job *)vj;
    const size_t from = j->n * (size_t)part / (size_t)j->parts, to = j->n * (size_t)(part + 1) / (size_t)j->parts;
    if (j->step == 0) for (size_t i = from; i < to; i++) { j->rec[i].key = ((uint64_t)(uint32_t)j->p[i].level << 32) | j->p[i].distance_squared; j->rec[i].idx = (uint32_t)i; }
    else if (j->step == 1) farsort_par_part(&j->sort, part);
    else if (j->step == 2) for (size_t i = from; i < to; i++) j->out[i] = j->p[j->rec[i].idx];
    else memcpy(j->p + from, j->out + from, (to - from) * sizeof *j->p);
}
/* F117_FAR_SORT_PAR (default on, 0 off): the same order as one thread's sort. */
static int far_sort_par_on(size_t n)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("F117_FAR_SORT_PAR"); on = !(e && atoi(e) == 0); }
    return on && g_choose_par && g_choose_parts > 1 && n >= 4096;
}
/* The picks in the exact order; perm (if not NULL) gets each sorted place's index before the sort. 0: not done (no memory), the picks untouched. */
static int far_sort_exact(far_pick *p, size_t n, uint32_t *perm)
{
    static F117_TLS farsort_rec *rec; static F117_TLS far_pick *out; static F117_TLS size_t rcap;
    if (rcap < n) {                                            /* half as much again: grown to the exact count it was moved at nearly every copy of a climbing count */
        const size_t nc = n + n / 2;
        farsort_rec *r2 = (farsort_rec *)realloc(rec, nc * sizeof *rec); if (r2) rec = r2;
        far_pick *o2 = (far_pick *)realloc(out, nc * sizeof *out); if (o2) out = o2;
        rcap = r2 && o2 ? nc : rcap;
    }
    if (rcap < n) return 0;
    if (!perm && far_sort_par_on(n)) {
        static F117_TLS far_sort_par_job j;
        j.p = p; j.out = out; j.rec = rec; j.n = n; j.parts = g_choose_parts;
        for (j.step = 0; j.step < 4; j.step++) {
            if (j.step == 1) farsort_par_start(&j.sort, rec, n);
            g_choose_par(far_sort_par_part, &j, j.parts);
        }
        return 1;
    }
    for (size_t i = 0; i < n; i++) { rec[i].key = ((uint64_t)(uint32_t)p[i].level << 32) | p[i].distance_squared; rec[i].idx = (uint32_t)i; }
    farsort_exact(rec, n);
    for (size_t i = 0; i < n; i++) out[i] = p[rec[i].idx];
    memcpy(p, out, n * sizeof *p);
    if (perm) for (size_t i = 0; i < n; i++) perm[i] = rec[i].idx;
    return 1;
}

/* The sort as the calling thread's share of the batch (F117_FAR_SORT_OVERLAP). */
typedef struct { far_pick *p; size_t n; uint32_t *perm; int ran, ok; double ms; } far_sort_job;
static void far_sort_job_run(void *arg)
{
    far_sort_job *j = (far_sort_job *)arg;
    const double t0 = walk_ms();
    j->ok = far_sort_exact(j->p, j->n, j->perm);
    j->ms = walk_ms() - t0;
    j->ran = 1;
}
/* The batch's inputs and results, made in the picks' order before the sort, in the sorted order: place k gets what was at perm[k]. */
static int far_permute_batch(const uint32_t *perm, size_t n, rerun_native *spec, unsigned char *elig, unsigned char *took)
{
    static F117_TLS rerun_native *ts; static F117_TLS unsigned char *te, *tt; static F117_TLS size_t cap;
    if (n > cap) {
        rerun_native *a = (rerun_native *)realloc(ts, (n + n / 2) * sizeof *a); if (a) ts = a;
        unsigned char *b = (unsigned char *)realloc(te, n + n / 2); if (b) te = b;
        unsigned char *c = (unsigned char *)realloc(tt, n + n / 2); if (c) tt = c;
        if (!a || !b || !c) return 0;
        cap = n + n / 2;
    }
    for (size_t k = 0; k < n; k++) { ts[k] = spec[perm[k]]; te[k] = elig[perm[k]]; tt[k] = took[perm[k]]; }
    memcpy(spec, ts, n * sizeof *ts); memcpy(elig, te, n); memcpy(took, tt, n);
    return 1;
}

static void far_sort_picks(far_pick *p, size_t n)
{
    static F117_TLS far_pick *tmp; static F117_TLS size_t cap;
    if (g_pick_fast < 0) g_pick_fast = getenv("F117_PICK_RADIX") != NULL;        /* the Far object order setting wins once it has been set */
    const int use_qsort = !g_pick_fast;
    if (n < 2) return;
    if (far_sort_exact_on(n) && far_sort_exact(p, n, NULL)) return;
    if (use_qsort || n > 0x7FFFFFFF) { qsort(p, n, sizeof *p, far_pick_cmp); return; }
    if (cap < n) { far_pick *q = (far_pick *)realloc(tmp, (n + n / 2) * sizeof *tmp); if (!q) { qsort(p, n, sizeof *p, far_pick_cmp); return; } tmp = q; cap = n + n / 2; }
    static F117_TLS unsigned count[2048];
    far_pick *from = p, *to = tmp;
    for (int pass = 0; pass < 4; pass++) {
        const int buckets = pass == 3 ? 4 : 2048;
        memset(count, 0, (size_t)buckets * sizeof *count);
        for (size_t i = 0; i < n; i++) {
            const uint32_t d = ~from[i].distance_squared;
            count[pass == 0 ? d & 2047u : pass == 1 ? (d >> 11) & 2047u : pass == 2 ? d >> 22 : (unsigned)(4 - from[i].level) & 3u]++;
        }
        unsigned sum = 0;
        for (int b = 0; b < buckets; b++) { const unsigned c = count[b]; count[b] = sum; sum += c; }
        for (size_t i = 0; i < n; i++) {
            const uint32_t d = ~from[i].distance_squared;
            to[count[pass == 0 ? d & 2047u : pass == 1 ? (d >> 11) & 2047u : pass == 2 ? d >> 22 : (unsigned)(4 - from[i].level) & 3u]++] = from[i];
        }
        far_pick *t = from; from = to; to = t;
    }
}

static int g_native_walk;                                 /* F117_NATIVE_WALK=1: the game's own terrain walk is skipped in the copy and its cells placed natively too */
static int g_far_native = 1;                              /* the far scenery is placed natively (docs/scenery-distance.md); F117_FAR_WALKER=1 returns to the extra terrain walks */

/* ---- The far scenery's choosing, one row of cells at a time, so that rows can run on several threads. Each row writes its own list; the lists are joined in row order,
 * which is the order the single loop produced them in, so the picks (and qsort's result on them) are the same. ---- */
typedef struct {
    int ring_i, lo;
    int64_t cx0, cx1, lower[5][3], upper[5][3];
} choose_ring;
typedef struct { int ring; int64_t cy; } choose_row;
typedef struct { far_pick *p; size_t n, cap; unsigned seen, culled, deep; int fail; } choose_buf;
typedef struct {
    machine_t *m;
    uint16_t ds, ss;
    const int16_t *matrix;
    const uint16_t *model_by_type;
    const uint8_t *class_by_type;
    int64_t (*eye_l)[3];
    int64_t (*base)[2];
    int extra_levels, reach;
    const int *game_would, *game_draws, *step_lo, *step_hi, *own_x, *own_y;
    const choose_ring *rings;
    const choose_row *rows;
    choose_buf *bufs;
    int nrows, parts;
    atom_int *next;                                          /* rows taken so far: whichever thread is free takes the next one */
    const uint8_t (*more)[5]; int nmore;                     /* D34's records, taken on the copy's thread (they are per thread) */
    const uint32_t *rivers_once;                             /* D227 on: the eye's two longs; else NULL */
    int wrecks_bare;                                         /* D192: what stood on a destroyed object is not drawn */
} choose_ctx;

/* D227. Is a piece of ring 3 at x, y (its ring's units) a river's straight stand-in with the river itself in the picture? The finer pieces (ring 2) are drawn up to
 * two levels (Near) or three (Far, Maximum) coarser, to a depth of 8000 units of that level, and the river wanders up to 6 km from the 8 km piece: so wherever the piece
 * is nearer than that less 14 km. Beyond it, and at the original draw distance, the stand-in stays. eye: the viewpoint's longs, 2048 to a km. */
static int river_hidden(const machine_t *m, uint16_t ds, uint16_t word, int32_t x, int32_t y, const uint32_t eye[2])
{
    if (g_distance <= 0 || !rd16(m->mem, ds, 0x04FA + 2 * 2)) return 0;
    const double reach = (g_distance >= 16000 ? 8000.0 * 64 : 8000.0 * 16) - 14 * 2048.0, dx = x * 16.0 - (double)(int32_t)eye[0], dy = y * 16.0 - (double)(int32_t)eye[1];
    return dx * dx + dy * dy < reach * reach && fixes_river_standin(m, rd16(m->mem, ds, (uint16_t)(0xB78A + 2 * ((word & 0x7FFF) >> 8))), word & 0x7Fu, x, y);
}
/* The same for a piece the copy's own terrain walk places (at E2B6, called at 06A3): its square, tile and entry are in the walk's frame, as D192 reads them. */
int rerun_river_hidden(const machine_t *m, uint16_t ds)
{
    const cpu_t *c = &m->cpu;
    const uint16_t ss = c->seg[S_SS], sp = c->r[R_SP], bp = c->r[R_BP];
    if (rd16(m->mem, ss, sp) != 0x06A6 || (uint16_t)(bp - sp) != 0x30 || rd16(m->mem, ds, 0xE328) != 3) return 0;
    const uint16_t list = rd16(m->mem, ds, (uint16_t)(0xE330 + 2 * (32 * 3 + rd16(m->mem, ss, (uint16_t)(bp - 0x1E))))), piece = (uint16_t)(list + 7 * rd16(m->mem, ss, (uint16_t)(bp - 0x0C)));
    const int cx = (int16_t)(rd16(m->mem, ss, (uint16_t)(bp - 0x16)) + rd16(m->mem, ss, (uint16_t)(bp - 2))), cy = (int16_t)(rd16(m->mem, ss, (uint16_t)(bp - 0x18)) + rd16(m->mem, ss, (uint16_t)(bp - 4)));
    const uint32_t eye[2] = { rd16(m->mem, ss, (uint16_t)(bp + 8)) | (uint32_t)rd16(m->mem, ss, (uint16_t)(bp + 10)) << 16, rd16(m->mem, ss, (uint16_t)(bp + 12)) | (uint32_t)rd16(m->mem, ss, (uint16_t)(bp + 14)) << 16 };
    return river_hidden(m, ds, rd16(m->mem, ss, (uint16_t)(sp + 2)), cx * 4096 + 2048 + (int16_t)rd16(m->mem, ds, piece), cy * 4096 + 2048 + (int16_t)rd16(m->mem, ds, (uint16_t)(piece + 2)), eye) && fixes_is_on("D227");
}

static void far_choose_row(const choose_ctx *cc, const choose_ring *rg, int64_t cy, choose_buf *o)
{
    machine_t *m = cc->m;
    const uint16_t ds = cc->ds, ss = cc->ss;
    const cpu_t *c = &m->cpu;
    const int16_t *matrix = cc->matrix;
    const uint16_t *model_by_type = cc->model_by_type;
    const uint8_t *class_by_type = cc->class_by_type;
    int64_t (*eye_l)[3] = cc->eye_l;
    int64_t (*base)[2] = cc->base;
    const int extra_levels = cc->extra_levels, reach = cc->reach;
    const int *game_would = cc->game_would, *game_draws = cc->game_draws, *step_lo = cc->step_lo, *step_hi = cc->step_hi, *own_x = cc->own_x, *own_y = cc->own_y;
    const int64_t (*lower)[3] = rg->lower, (*upper)[3] = rg->upper;
    const int ring_i = rg->ring_i, lo = rg->lo, side = g_cell_side[ring_i];
    const int64_t cx0 = rg->cx0, cx1 = rg->cx1;
    unsigned tr_seen = 0, tr_culled = 0, tr_deep = 0;
    (void)ring_i;
    {
          const size_t first_i = g_cell_first[ring_i][(size_t)(cy - lo) * side + (size_t)(cx0 - lo)], last_i = g_cell_first[ring_i][(size_t)(cy - lo) * side + (size_t)(cx1 - lo) + 1];
          for (size_t i = first_i; i < last_i; i++) {
        const far_inst *f = &g_inst[i];
        const int r = f->ring;
        tr_seen++;
        const int64_t dcx = f->cx - base[r][0], dcy = f->cy - base[r][1];
        far_pick pk; int chosen = 0, resolved = 0, same_type = 0, last_reason = 0;
        pk.own_k = -1; pk.entry = f->entry;
        uint16_t w = 0; uint8_t klass = 0;
        for (int l = r; l <= 4 && l <= r + extra_levels && !chosen; l++) {
            if (eye_l[l][2] >= 0x7FFF || eye_l[l][2] < 0) continue;
            const int s = 2 * (l - r);
            if (f->x < lower[l][0] || f->x >= upper[l][0] ||
                f->y < lower[l][1] || f->y >= upper[l][1] ||
                f->z < lower[l][2] || f->z >= upper[l][2]) continue;
            const int64_t half = s ? ((int64_t)1 << (s - 1)) : 0;
            const int64_t qx = (f->x + half) >> s, qy = (f->y + half) >> s, qz = (f->z + half) >> s;
            const int64_t ez = eye_l[l][2] < 2 ? 2 : eye_l[l][2];
            const int64_t ddx = qx - eye_l[l][0], ddy = qy - eye_l[l][1], ddz = qz - ez;
            pk.x = (int16_t)(uint16_t)qx; pk.y = (int16_t)(uint16_t)qy; pk.z = (int16_t)(uint16_t)qz;
            pk.ox = (int16_t)(uint16_t)eye_l[l][0]; pk.oy = (int16_t)(uint16_t)eye_l[l][1]; pk.oz = (int16_t)(uint16_t)ez;
            const int16_t x = (int16_t)(pk.x - pk.ox), y = (int16_t)(pk.y - pk.oy), z = (int16_t)(pk.z - pk.oz);
            const int16_t zh = far_axis(matrix, 2, x, y, z);
            if ((zh < 0 ? -(int)zh : (int)zh) >= reach) {
                if (l == r + extra_levels || l == 4) tr_deep++;
                continue;
            }
            if (!resolved) {
                if (f->on >= 0 && cc->wrecks_bare) {                             /* D192: the tower or hull it stands on is a wreck now */
                    const far_inst *under = f + f->on - f->entry;                /* a tile's entries lie together */
                    const int wreck = far_override(m, ds, under, cc->more, cc->nmore);
                    if (wreck >= 0 && ((wreck ^ under->type) & 0x7F)) { chosen = -1; break; }
                }
                const int ov = far_override(m, ds, f, cc->more, cc->nmore);
                const unsigned type = (ov < 0 ? f->type : (unsigned)ov) & 0x7F;
                same_type = ov >= 0 && type == (f->type & 0x7Fu);
                w = (uint16_t)(model_by_type[type] | (same_type ? 0x8000u : 0));
                klass = class_by_type[type];
                resolved = 1;
                if (r == 3 && cc->rivers_once && river_hidden(m, ds, w, f->x, f->y, cc->rivers_once)) { chosen = -1; break; }
            }
            g_cull_reason = 0;
            const int visible = (force_base && g_native_walk && f->ring == 4 && f->entry == 0) || far_cull(m, ds, ss, matrix, x, y, z, zh, klass & 7u, s);
            last_reason = visible ? 0 : g_cull_reason;
            chosen = 1; pk.level = l; pk.model = w; pk.defers = (klass & 0x80) != 0 || same_type; pk.own = same_type ? 1 : 0;    /* (an own, deferring pick goes through the game) */
            if (!visible) { chosen = -1; tr_culled++; break; }
            {   /* The fade by depth takes the depth in the object's own ring's units (R47, 24 Nov): zh is in the drawn level's, 4 times coarser per level, so a far
                 * object read 4 or 16 times nearer, faded too little, and turned darker at once when it moved to a finer level (the owner's mountains at 8.909 G
                 * of the late flight, 188 lines from shrink 4 to 2). F117_FAR_FADE=0: the drawn level's depth (the first version); 1: the own ring's depth (the
                 * game's fade carried on past its reach); 2: the own ring's depth held at the game's reach (8191), the fade the game gives at the edge of its drawing. */
                static int fade = -1;
                if (fade < 0) { const char *e = getenv("F117_FAR_FADE"); fade = e ? atoi(e) : 1; }   /* 1 (true depth) by default: owner decision 25 Nov 22:15 after seeing the mountains flicker and the lines pop; 0 is the old behaviour, 2 holds the fade at the game reach */
                int16_t zf = zh;
                if (fade && s) {
                    int64_t own = (int64_t)(zh < 0 ? 0 : zh) << s;
                    if (fade == 2 && own > 8191) own = 8191;
                    zf = (int16_t)(own > 32767 ? 32767 : own);
                }
                pk.darken = far_detail(m, ds, zf, klass & 7u);
                pk.darken_game = far_detail(m, ds, zh, klass & 7u);   /* the game's own, by the drawn level's depth: what its placement of the object sets */
            }
            /* The comparator groups by ring first, so the ring's scale and
             * the square root do not affect ordering within that group. */
            pk.distance_squared = (uint32_t)(ddx * ddx + ddy * ddy + ddz * ddz);
        }
        {   /* F117_FAR_WHY=M0,M1,... (diagnostic): what the selection did with every object of those model numbers in the cells around the viewer, in the first copies */
            static int why_init; static unsigned why_left; static int why_models[8], why_n;
            if (!why_init) {
                why_init = 1; const char *e = getenv("F117_FAR_WHY");
                for (const char *q = e; q && *q && why_n < 8; ) { why_models[why_n++] = atoi(q); const char *c2 = strchr(q, ','); q = c2 ? c2 + 1 : NULL; }
                { const char *mx = getenv("F117_FAR_WHY_MAX"); why_left = why_n ? (mx ? (unsigned)atoi(mx) : 200u) : 0; }
            }
            static unsigned long long why_from; static int why_from_init;
            if (!why_from_init) { why_from_init = 1; const char *e2 = getenv("F117_FAR_WHY_FROM"); why_from = e2 ? strtoull(e2, NULL, 0) : 0; }
            if (why_left && c->icount >= why_from && ((dcx >= -2 && dcx <= 3 && dcy >= -2 && dcy <= 3))) {
                const unsigned mi = model_by_type[f->type & 0x7F] & 0x7F;
                for (int q = 0; q < why_n; q++)
                    if ((int)mi == why_models[q]) {
                        why_left--;
                        int owncell = 0;     /* chosen, but left to the game's own walk (its own cell at its own level): the placement below skips it */
                        if (chosen == 1 && pk.level == r && game_would[r] && game_draws[r])
                            for (int k = step_lo[r]; k < step_hi[r]; k++) if (own_x[k] == dcx && own_y[k] == dcy) owncell = 1;
                        fprintf(stderr, "[why] clock %llu model %u ring %d cell %d,%d entry %d %spos %d,%d,%d level %d detail %u: %s\n", (unsigned long long)c->icount, mi, f->ring, (int)dcx, (int)dcy, f->entry,
                                owncell ? "owncell " : "",
                                (int)(int16_t)(uint16_t)(f->x - eye_l[f->ring][0]), (int)(int16_t)(uint16_t)(f->z - (eye_l[f->ring][2] < 2 ? 2 : eye_l[f->ring][2])), (int)(int16_t)(uint16_t)-(f->y - eye_l[f->ring][1]),
                                chosen == 1 ? pk.level : -1, chosen == 1 ? (unsigned)pk.darken : 0u,
                                chosen == 1 ? "chosen" : chosen == -1 ? (last_reason == 1 ? "culled by the game's visibility test, check 1 far plane" : last_reason == 2 ? "culled by the game's visibility test, check 2 near plane" : last_reason == 3 ? "culled by the game's visibility test, check 3 across" : last_reason == 4 ? "culled by the game's visibility test, check 4 up" : last_reason == 5 ? "culled by the game's visibility test, check 5 metric" : "culled by the game's visibility test, check ?") : "no level within reach or bounds");
                    }
            }
        }
        if (chosen != 1) continue;
        if (pk.level == r && game_would[r]) {                                     /* the game's own cells */
            int own = 0, own_k = -1;
            for (int k = step_lo[r]; k < step_hi[r]; k++) if (own_x[k] == dcx && own_y[k] == dcy) { own = 1; if (own_k < 0) own_k = k; }
            if (own && game_draws[r]) continue;
            pk.own = (uint8_t)own; pk.own_k = (int8_t)own_k;
        }
        pk.idx = (int)i; pk.ring = r;
        if (o->n == o->cap) {
            const size_t nc = o->cap ? o->cap * 2 : 256;
            far_pick *q = (far_pick *)realloc(o->p, nc * sizeof *q);
            if (!q) { o->fail = 1; return; }
            o->p = q; o->cap = nc;
        }
        o->p[o->n++] = pk;
          }
    }
    o->seen += tr_seen; o->culled += tr_culled; o->deep += tr_deep;
}

static void far_choose_part(void *arg, int part)
{
    const choose_ctx *cc = (const choose_ctx *)arg;
    (void)part;
    for (int j; (j = (int)atom_next(cc->next) - 1) < cc->nrows; ) {
        choose_buf *o = &cc->bufs[j];
        o->n = 0; o->seen = o->culled = o->deep = 0; o->fail = 0;
        far_choose_row(cc, &cc->rings[cc->rows[j].ring - 1], cc->rows[j].cy, o);
    }
}

void rerun_set_parallel(void (*run)(void (*fn)(void *, int), void *arg, int parts), int parts) { g_choose_par = run; g_choose_parts = parts; }

/* The far scenery's phases yield to the display loop between them (see far_scenery_body). */
static void far_yield(void)
{
    rerun_yield_point();
}
static int far_scenery_body(machine_t *m);
static int far_scenery(machine_t *m)
{
    rerun_prof_mark(2);
    const int rc = far_scenery_body(m);
    rerun_prof_mark(3);
    return rc;
}
/* The rows' lists joined and sorted in one (R192): the records point into the lists, so the picks are written once, in their sorted places, by the helpers, where they were joined by
 * the calling thread (2.3 MB over Central Europe's 56,700, 0.35 ms), sorted into a second list and copied back. The same order: the records stand as the joined list's would and only
 * the keys are compared. Each part also notes the models of the picks whose class byte may say "defer" (far_scenery_body clears those). */
typedef struct { const choose_buf *bufs; const size_t *at; int nrows; far_pick *out; farsort_rec *rec; size_t n; int parts, step; uint64_t (*defer)[512]; farsort_job sort; } far_join_job;
static void far_join_part(void *vj, int part)
{
    far_join_job *j = (far_join_job *)vj;
    const size_t from = j->n * (size_t)part / (size_t)j->parts, to = j->n * (size_t)(part + 1) / (size_t)j->parts;
    if (j->step == 0) {
        uint64_t *defer = j->defer[part];
        memset(defer, 0, sizeof j->defer[part]);
        int r = 0, hi = j->nrows;
        while (hi - r > 1) { const int mid = r + (hi - r) / 2; if (j->at[mid] <= from) r = mid; else hi = mid; }      /* at[r] <= from < at[r + 1] */
        for (size_t i = from; i < to; r++) {
            const far_pick *p = j->bufs[r].p;
            const size_t end = j->at[r + 1] < to ? j->at[r + 1] : to;
            for (size_t k = i - j->at[r]; i < end; i++, k++) {
                j->rec[i].key = ((uint64_t)(uint32_t)p[k].level << 32) | p[k].distance_squared; j->rec[i].idx = (uint32_t)k; j->rec[i].row = (uint32_t)r;
                if (p[k].defers && !p[k].own) defer[(p[k].model & 0x7FFF) >> 6] |= 1ull << (p[k].model & 63);
            }
        }
    } else if (j->step == 1) farsort_par_part(&j->sort, part);
    else for (size_t i = from; i < to; i++) j->out[i] = j->bufs[j->rec[i].row].p[j->rec[i].idx];
}
/* out: room for n picks. defer: a bit for each model word noted. 0: no memory, nothing done. */
static int far_join_sorted(const choose_buf *bufs, int nrows, far_pick *out, size_t n, uint64_t defer[512])
{
    static F117_TLS farsort_rec *rec; static F117_TLS size_t rcap;
    static F117_TLS size_t *at; static F117_TLS int acap;
    static F117_TLS uint64_t (*per)[512]; static F117_TLS int pcap;
    static F117_TLS far_join_job j;
    if (rcap < n) { free(rec); rcap = n + n / 2; rec = (farsort_rec *)malloc(rcap * sizeof *rec); if (!rec) rcap = 0; }
    if (acap < nrows + 1) { free(at); acap = nrows + 1 + nrows / 2; at = (size_t *)malloc((size_t)acap * sizeof *at); if (!at) acap = 0; }
    if (pcap < g_choose_parts) { free(per); pcap = g_choose_parts; per = (uint64_t (*)[512])malloc((size_t)pcap * sizeof *per); if (!per) pcap = 0; }
    if (!rcap || !acap || !pcap) return 0;
    at[0] = 0;
    for (int r = 0; r < nrows; r++) at[r + 1] = at[r] + bufs[r].n;
    j.bufs = bufs; j.at = at; j.nrows = nrows; j.out = out; j.rec = rec; j.n = n; j.parts = g_choose_parts; j.defer = per;
    for (j.step = 0; j.step < 3; j.step++) {
        if (j.step == 1) farsort_par_start(&j.sort, rec, n);
        g_choose_par(far_join_part, &j, j.parts);
    }
    memset(defer, 0, 512 * sizeof *defer);
    for (int p = 0; p < j.parts; p++) for (int w = 0; w < 512; w++) defer[w] |= per[p][w];
    return 1;
}

/* The batch's inputs built, and after the batch put in the sorted order, on the copy's pool (11 Dec, R101 step 4): the same bytes as the loops on one
 * thread (each place written once, from inputs no part writes), about 0.27 ms off the copy thread at airair's peak. F117_FAR_PREP_PAR=0: one thread. */
typedef struct { const far_pick *picks; size_t n; uint16_t ds; const uint8_t *mem; const uint32_t *eye; const double *frac; rerun_native *spec; unsigned char *elig; int parts; } far_prep_job;
static void far_prep_part(void *vj, int part)
{
    const far_prep_job *j = (const far_prep_job *)vj;
    const size_t from = j->n * (size_t)part / (size_t)j->parts, to = j->n * (size_t)(part + 1) / (size_t)j->parts;
    for (size_t k = from; k < to; k++) {
        const far_pick *pk = &j->picks[k];
        const far_inst *f = &g_inst[pk->idx];
        rerun_native *spec = &j->spec[k];
        j->elig[k] = !(pk->own && pk->defers);
        const unsigned bank_idx = (pk->model & 0x7FFF) >> 8;
        spec->bank = rd16(j->mem, j->ds, (uint16_t)(0xB78A + 2 * bank_idx));
        spec->model = (uint16_t)(pk->model & 0x7F);
        spec->pos[0] = (int16_t)(uint16_t)(pk->x - pk->ox);
        spec->pos[1] = (int16_t)(uint16_t)(pk->z - pk->oz); spec->eye_height = pk->oz;
        spec->pos[2] = (int16_t)(uint16_t)(0 - (uint16_t)(pk->y - pk->oy));
        spec->darken = pk->darken; spec->darken_game = pk->darken_game; spec->level = pk->level; spec->shrink = 2 * (pk->level - f->ring);
        spec->eye[0] = j->eye[0]; spec->eye[1] = j->eye[1]; spec->eye[2] = j->eye[2]; memcpy(spec->eye_frac, j->frac, sizeof spec->eye_frac);
        spec->world[0] = f->x; spec->world[1] = f->y; spec->world[2] = f->z;
    }
}
static int far_prep_par_on(size_t n)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("F117_FAR_PREP_PAR"); on = !(e && e[0] == '0'); }
    return on && g_choose_par && g_choose_parts > 1 && n >= 4096;
}
typedef struct { const uint32_t *perm; size_t n; rerun_native *spec, *ts; unsigned char *elig, *took, *te, *tt; int parts, back; } far_perm_job;
static void far_perm_part(void *vj, int part)
{
    const far_perm_job *j = (const far_perm_job *)vj;
    const size_t from = j->n * (size_t)part / (size_t)j->parts, to = j->n * (size_t)(part + 1) / (size_t)j->parts;
    if (!j->back) for (size_t k = from; k < to; k++) { j->ts[k] = j->spec[j->perm[k]]; j->te[k] = j->elig[j->perm[k]]; j->tt[k] = j->took[j->perm[k]]; }
    else { memcpy(j->spec + from, j->ts + from, (to - from) * sizeof *j->ts); memcpy(j->elig + from, j->te + from, to - from); memcpy(j->took + from, j->tt + from, to - from); }
}
/* far_permute_batch on the pool: every place gathered first (reads only the old arrays), then copied back. */
static int far_permute_batch_par(const uint32_t *perm, size_t n, rerun_native *spec, unsigned char *elig, unsigned char *took)
{
    if (!far_prep_par_on(n)) return far_permute_batch(perm, n, spec, elig, took);
    static F117_TLS rerun_native *ts; static F117_TLS unsigned char *te, *tt; static F117_TLS size_t cap;
    if (n > cap) {
        rerun_native *a = (rerun_native *)realloc(ts, (n + n / 2) * sizeof *a); if (a) ts = a;
        unsigned char *b = (unsigned char *)realloc(te, n + n / 2); if (b) te = b;
        unsigned char *c = (unsigned char *)realloc(tt, n + n / 2); if (c) tt = c;
        if (!a || !b || !c) return 0;
        cap = n + n / 2;
    }
    far_perm_job j = { perm, n, spec, ts, elig, took, te, tt, g_choose_parts, 0 };
    g_choose_par(far_perm_part, &j, j.parts);
    j.back = 1;
    g_choose_par(far_perm_part, &j, j.parts);
    return 1;
}

static int far_scenery_body(machine_t *m)
{
    cpu_t *c = &m->cpu;
    static int env_done;
    if (!env_done) {
        env_done = 1;
        const char *e = getenv("F117_WIDE_DISTANCE");
        if (e) g_distance = atoi(e) < 0 ? 0 : atoi(e);
        const char *s = getenv("F117_WIDE_SCENERY");
        if (s && atoi(s) == 0) g_distance = 0;
        g_native_walk = getenv("F117_NATIVE_WALK") != NULL;
        g_order_own = g_native_walk && getenv("F117_NATIVE_ORDER") != NULL;
    }
    if (g_distance <= 0) return 0;
    const double ms0 = walk_ms();
    const uint16_t ds = c->seg[S_DS], ss = c->seg[S_SS];
    uint16_t arguments[8];
    for (int i = 0; i < 8; i++) arguments[i] = rd16(m->mem, ss, (uint16_t)(c->r[R_SP] + 2 + 2 * i));
    const uint64_t key = world_key(m, ds);
    hostsync_read(g_sync_world);
    if (key != g_world_key || !g_ninst) {
        hostsync_rw_unlock(g_sync_world);
        hostsync_write(g_sync_world);
        if (key != g_world_key || !g_ninst) { world_build(m, ds); g_world_key = key; }
        hostsync_rw_unlock(g_sync_world);
        hostsync_read(g_sync_world);
    }
    if (!g_ninst) { hostsync_rw_unlock(g_sync_world); return 0; }
    const uint32_t eye_long[3] = { arguments[2] | (uint32_t)arguments[3] << 16, arguments[4] | (uint32_t)arguments[5] << 16, arguments[6] | (uint32_t)arguments[7] << 16 };
    double eye_part[3]; eye_frac_walk(eye_part);
    int64_t eye_l[5][3];                                                    /* the eye in each level's units, 810's rounding */
    for (int l = 1; l <= 4; l++) for (int a = 0; a < 3; a++) eye_l[l][a] = cell_scaled(l, eye_long[a]);
    uint16_t enable[5];
    for (int r = 1; r <= 4; r++) enable[r] = rd16(m->mem, ds, (uint16_t)(0x04FA + 2 * r));
    /* The game's own call: a ring is drawn when enabled and its eye height fits (0 .. 7FFEh in the ring's units); it draws nine cells a sector's
     * table names (or, below -60 degrees of pitch, the near tables [04CC]/[04DE]). Those cells are left to it. */
    const unsigned sector = ((uint16_t)(0x1000 - arguments[0])) >> 13, sector_y = (sector + 2) & 7;
    int own_x[16], own_y[16];
    const int near_tables = (int16_t)arguments[1] < (int16_t)0xD555;
    /* The walk's step rules (VGAME 0581 to 05A1 and 0764 to 0775): a ring takes steps 0 to 8 of the table, except that ring 4 at detail [990E] >= 2 goes on to step 15 (reading the
     * table's following entries, as the game does) and rings 1 to 3 at detail < 2 skip steps 0 to 3. Followed only in native-walk mode (F117_NATIVE_WALK). */
    const int detail = (int16_t)rd16(m->mem, ds, 0x990E);
    const int nown = g_native_walk ? 16 : 9;
    int step_lo[5], step_hi[5];
    for (int r = 1; r <= 4; r++) { step_lo[r] = g_native_walk && r != 4 && detail < 2 ? 4 : 0; step_hi[r] = g_native_walk && r == 4 && detail >= 2 ? 16 : 9; }
    for (int i = 0; i < nown; i++) {
        if (near_tables) { own_x[i] = (int16_t)rd16(m->mem, ds, (uint16_t)(0x04CC + 2 * i)); own_y[i] = (int16_t)rd16(m->mem, ds, (uint16_t)(0x04DE + 2 * i)); }
        else { own_x[i] = (int16_t)rd16(m->mem, ds, (uint16_t)(0x034C + 2 * (sector * 9 + i))); own_y[i] = (int16_t)rd16(m->mem, ds, (uint16_t)(0x034C + 2 * (sector_y * 9 + i))); }
    }
    /* the reach: how many coarser levels an object may be drawn at beyond its own ring (each 4 times the reach): Near 1, Far 2, Maximum 3 (the whole map) */
    const int extra_levels = g_distance >= (1 << 22) ? 3 : g_distance >= 16000 ? 2 : 1;
    int game_draws[5] = { 0 }, game_would[5] = { 0 }, radius[5] = { 0 };
    int64_t base[5][2];
    for (int r = 1; r <= 4; r++) {
        game_would[r] = enable[r] && eye_l[r][2] >= 0 && eye_l[r][2] < 0x7FFF;      /* the game's own walk draws this ring */
        game_draws[r] = !g_native_walk && game_would[r];                               /* ... and the far scenery leaves its cells to it */
        base[r][0] = eye_l[r][0] >> 12; base[r][1] = eye_l[r][1] >> 12;
        const long cell = 4096L << (2 * (r - 1));
        long rad = (g_distance + cell - 1) / cell; if (rad < 2) rad = 2;
        radius[r] = 1 << 20;                                  /* no cell radius: the level limit decides */
        (void)rad;
    }
    const uint16_t base_w = rd16(m->mem, ds, 0xE56A), far_was = rd16(m->mem, ds, 0x48E6), e328 = rd16(m->mem, ds, 0xE328);
    uint16_t allow[8], org[3];
    for (int md = 0; md < 8; md++) allow[md] = rd16(m->mem, ds, (uint16_t)(base_w + 2 * md));
    g_allow_saved = g_native_walk ? allow : NULL;
    for (int i = 0; i < 3; i++) org[i] = rd16(m->mem, ds, (uint16_t)(0x49AC + 2 * i));
    static int far_plane = -1;
    if (far_plane < 0) { const char *e = getenv("F117_WIDE_SCENERY_FAR"); far_plane = e ? atoi(e) : 30000; if (far_plane > 32000) far_plane = 32000; }
    wr16(m->mem, ds, 0x48E6, (uint16_t)far_plane);
    for (int md = 0; md < 8; md++) if (allow[md] > 32600 - far_plane) wr16(m->mem, ds, (uint16_t)(base_w + 2 * md), (uint16_t)(32600 - far_plane));
    /* Model mapping and class are stable during selection. Guest placement
     * can change the class table later, so keep this cache local. */
    int16_t matrix[9];
    for (unsigned i = 0; i < 9; i++) matrix[i] = (int16_t)rd16(m->mem, ds, (uint16_t)(0x49BE + 2 * i));
    uint16_t model_by_type[128];
    uint8_t class_by_type[128];
    for (unsigned type = 0; type < 128; type++) {
        const uint16_t model = rd16(m->mem, ds, (uint16_t)(0x0510 + 2 * type));
        const unsigned bank = (model & 0x7FFF) >> 8;
        const uint16_t classes = rd16(m->mem, ds, (uint16_t)(0x0A60 + 2 * bank));
        model_by_type[type] = model;
        class_by_type[type] = m->mem[(((uint32_t)ds << 4) + (uint16_t)(classes + (model & 0x7F))) & 0xFFFFF];
    }
    /* the picks: each object once, at the finest level where its camera depth is under the game's reach (8191 units; 8000 here) */
    static F117_TLS far_pick *picks; static F117_TLS size_t pick_cap;
    size_t npick = 0;
    const int level_lim = 24000, reach = 8000;
    unsigned tr_seen = 0, tr_culled = 0, tr_deep = 0;
    static F117_TLS choose_row *rows; static F117_TLS choose_buf *bufs; static F117_TLS size_t rows_cap;
    choose_ring rings[4];
    int nrows = 0;
    int joined = 0;                                            /* the picks are joined and sorted already (far_join_sorted); join_defer then has the models that may defer */
    static F117_TLS uint64_t join_defer[512];
    double join_ms = 0.0;
    for (int ring_i = 1; ring_i <= 4; ring_i++) {
        if (!enable[ring_i] || !g_cell_side[ring_i]) continue;
        /* the cells an object of this ring can be drawn from: its coarsest allowed level reaches 8000 units of that level, plus a margin for the object's own offset */
        const int top = ring_i + extra_levels < 4 ? ring_i + extra_levels : 4;
        const double reach_cells = 8000.0 * (double)(1 << (2 * (top - 1))) / (4096.0 * (double)(1 << (2 * (ring_i - 1))));
        const int rad = (int)reach_cells + 3;
        /* Hoist the exact rounded-coordinate bounds out of the object loop. */
        int64_t lower[5][3], upper[5][3];
        for (int l = ring_i; l <= top; l++) {
            const int64_t scale = (int64_t)1 << (2 * (l - ring_i));
            for (int axis = 0; axis < 3; axis++) {
                const int64_t eye = eye_l[l][axis];
                const int64_t origin = axis == 2 && eye < 2 ? 2 : eye;
                lower[l][axis] = (origin - level_lim) * scale - scale / 2;
                upper[l][axis] = (origin + level_lim + 1) * scale - scale / 2;
            }
        }
        const int lo = g_cell_lo[ring_i], side = g_cell_side[ring_i];
        int64_t cx0 = base[ring_i][0] - rad, cx1 = base[ring_i][0] + rad, cy0 = base[ring_i][1] - rad, cy1 = base[ring_i][1] + rad;
        if (cx0 < lo) cx0 = lo; if (cy0 < lo) cy0 = lo;
        if (cx1 > lo + side - 1) cx1 = lo + side - 1; if (cy1 > lo + side - 1) cy1 = lo + side - 1;
        choose_ring *rg = &rings[ring_i - 1];
        rg->ring_i = ring_i; rg->lo = lo; rg->cx0 = cx0; rg->cx1 = cx1;
        memcpy(rg->lower, lower, sizeof lower); memcpy(rg->upper, upper, sizeof upper);
        for (int64_t cy = cy0; cy <= cy1; cy++) {
            if ((size_t)nrows == rows_cap) {
                const size_t nc = rows_cap ? rows_cap * 2 : 512;
                choose_row *r2 = (choose_row *)realloc(rows, nc * sizeof *r2);
                choose_buf *b2 = (choose_buf *)realloc(bufs, nc * sizeof *b2);
                if (r2) rows = r2;
                if (b2) { memset(b2 + rows_cap, 0, (nc - rows_cap) * sizeof *b2); bufs = b2; }
                if (!r2 || !b2) {
                    hostsync_rw_unlock(g_sync_world);
                    return 0;
                }
                rows_cap = nc;
            }
            rows[nrows].ring = ring_i; rows[nrows].cy = cy; nrows++;
        }
    }
    {
        far_cull_init();
        static int serial = -1;            /* the diagnostics that print or count while choosing keep it on one thread */
        if (serial < 0) serial = getenv("F117_FAR_WHY") != NULL || getenv("F117_CULL_WHY") != NULL || getenv("F117_NATIVE_FORCE_BASE") != NULL ? 1 : 0;
        atom_int taken = 0;
        choose_ctx cx = { m, ds, ss, matrix, model_by_type, class_by_type, eye_l, base, extra_levels, reach, game_would, game_draws, step_lo, step_hi, own_x, own_y, rings, rows, bufs, nrows, 1, &taken, NULL, 0 };
        cx.more = fixes_scene_records(&cx.nmore);
        cx.wrecks_bare = fixes_is_on("D192");
        cx.rivers_once = fixes_is_on("D227") ? eye_long : NULL;
        if (!serial && g_choose_par && g_choose_parts > 1 && nrows >= 8) { cx.parts = g_choose_parts; g_choose_par(far_choose_part, &cx, cx.parts); }
        else far_choose_part(&cx, 0);
        size_t total = 0;
        for (int j = 0; j < nrows; j++) {
            if (bufs[j].fail) {
                hostsync_rw_unlock(g_sync_world);
                return 0;
            }
            total += bufs[j].n;
        }
        if (total > pick_cap) {
            size_t nc = pick_cap ? pick_cap : 1024;
            while (nc < total) nc *= 2;
            far_pick *q = (far_pick *)realloc(picks, nc * sizeof *picks);
            if (!q) {
                pick_cap = npick = 0;
                hostsync_rw_unlock(g_sync_world);
                return 0;
            }
            picks = q; pick_cap = nc;
        }
        const double t0 = walk_ms();
        joined = !serial && total <= 0x7FFFFFFF && far_sort_exact_on(total) && far_sort_par_on(total) && far_join_sorted(bufs, nrows, picks, total, join_defer);
        if (joined) join_ms = walk_ms() - t0;
        for (int j = 0; j < nrows; j++) {
            if (bufs[j].n && !joined) memcpy(picks + npick, bufs[j].p, bufs[j].n * sizeof *picks);
            npick += bufs[j].n; tr_seen += bufs[j].seen; tr_culled += bufs[j].culled; tr_deep += bufs[j].deep;
        }
    }
    hostsync_rw_unlock(g_sync_world);
    far_yield();       /* a sliced copy can give the display loop its turn between the far scenery's phases too (choosing, sort, the batch were one stretch of 7 to 8 ms that no slice budget could split) */
    /* R101 step 4 (F117_FAR_SORT_OVERLAP, default on, 0 off): when the helpers will place the picks (the batch below), the calling thread sorts them as its own share of
     * that batch while the helpers place them unsorted (each pick is made alone, whatever its place), and the results are put in the sorted order after; the commits,
     * the game's own placements and every number keep the sorted order. Only with the exact sort and when the deferral bits to clear (below) are few enough that
     * all of them are cleared in any order. */
    static int par_on = -1;
    if (par_on < 0) { const char *e = getenv("F117_FAR_PAR"); par_on = e ? atoi(e) != 0 : 1; }
    static int overlap_on = -1;
    if (overlap_on < 0) { const char *e = getenv("F117_FAR_SORT_OVERLAP"); overlap_on = !(e && atoi(e) == 0); }
    int overlap = overlap_on && par_on && g_collector.native && g_collector.native_batch && g_collector.native_commit && npick >= 2048 && far_sort_exact_on(npick) && !far_sort_par_on(npick);      /* (sorted by the whole pool first, the picks need no second order) */
    int defer_late = 0;            /* the deferral bits below cleared after the sort (in its order), not before the batch */
    if (overlap) {
        /* The bits cleared are the first 256 deferring picks' in the sorted order. Few enough: the same set in any order. More: they are cleared after the sort, which
         * is the same only if the batch cannot read them: every class byte outside what the helpers read of the data segment (48C4, 4EE6, the pose and template
         * 7B28 to 7DFF, the part angle words from [7D4E]) and outside every model bank they read. Else no overlap. */
        unsigned clear = 0; uint32_t lo = 0xFFFFFFFFu, hi = 0;          /* distinct bytes: the loop clears each once, later picks of it find the bit clear */
        uint16_t distinct[257];
        static F117_TLS uint32_t stamp[32768], gen;                               /* the byte depends on the model word only: each looked at once a copy */
        if (++gen == 0) { memset(stamp, 0, sizeof stamp); gen = 1; }
        for (size_t k = 0; k < npick; k++) {
            if (picks[k].own || !picks[k].defers) continue;
            if (stamp[picks[k].model & 0x7FFF] == gen) continue;
            stamp[picks[k].model & 0x7FFF] = gen;
            const unsigned bank_idx = (picks[k].model & 0x7FFF) >> 8, idx = picks[k].model & 0x7F;
            const uint16_t at = (uint16_t)(rd16(m->mem, ds, (uint16_t)(0x0A60 + 2 * bank_idx)) + idx);
            if (!(m->mem[(((uint32_t)ds << 4) + at) & 0xFFFFF] & 0x80)) continue;
            if (at < lo) lo = at;
            if (at > hi) hi = at;
            unsigned d = 0; while (d < clear && d < 257 && distinct[d] != at) d++;
            if (d == clear && clear < 257) distinct[clear++] = at;
        }
        if (clear > 256) {
            const uint32_t settings = rd16(m->mem, ds, 0x7D4E);
            const uint32_t reads[4][2] = { { 0x48C4, 0x48C5 }, { 0x4EE6, 0x4EE7 }, { 0x7B28, 0x7DFF }, { settings, settings + 511 } };
            int apart = 1;
            for (int q = 0; q < 4; q++) if (!(hi < reads[q][0] || lo > reads[q][1])) apart = 0;
            const uint32_t alo = ((uint32_t)ds << 4) + lo, ahi = ((uint32_t)ds << 4) + hi;
            uint16_t seen[64]; unsigned nseen = 0;
            for (size_t k = 0; k < npick && apart; k++) {
                const uint16_t bank = rd16(m->mem, ds, (uint16_t)(0xB78A + 2 * ((picks[k].model & 0x7FFF) >> 8)));
                unsigned s = 0; while (s < nseen && seen[s] != bank) s++;
                if (s < nseen) continue;
                if (nseen < 64) seen[nseen++] = bank; else { apart = 0; break; }
                const uint32_t b0 = (uint32_t)bank << 4, b1 = b0 + 0xFFFF;
                if (!(ahi < b0 || alo > b1)) apart = 0;
            }
            if (apart) defer_late = 1; else overlap = 0;
        }
    }
    const double sort_t0 = walk_ms();
    if (!overlap && !joined) far_sort_picks(picks, npick);
    double sort_ms = walk_ms() - sort_t0 + join_ms;
    far_yield();
    { static double acc; static unsigned nn; acc += walk_ms() - sort_t0; if (++nn % 600 == 0 && getenv("F117_SORT_PROBE")) fprintf(stderr, "[sort] %.3f ms a copy to sort %zu picks\n", acc / nn, npick); }
    {   /* F117_FAR_TRACE=FROM: one line a copy from that clock: the attitude, and what the far scenery chose */
        static int tr = -1; static unsigned long long tr_from;
        if (tr < 0) { const char *e = getenv("F117_FAR_TRACE"); tr = e != NULL; tr_from = e ? strtoull(e, NULL, 0) : 0; }
        if (tr && c->icount >= tr_from)
            fprintf(stderr, "[far-trace] clock %llu heading %04X pitch %04X roll %04X: %u seen, %u culled, %u too deep, %zu drawn\n", (unsigned long long)c->icount,
                    rd16(m->mem, ds, 0x2DEE), rd16(m->mem, ds, 0x2DF0), rd16(m->mem, ds, 0x2DF2), tr_seen, tr_culled, tr_deep, npick);
    }
    /* place them: natively where the renderer has a template for the model, else through the game's own placement (which makes one) */
    const double ms1 = walk_ms();
    uint16_t sv_r[8], sv_seg[4];
    for (int i = 0; i < 8; i++) sv_r[i] = c->r[i];
    for (int i = 0; i < 4; i++) sv_seg[i] = c->seg[i];
    const uint16_t sv_ip = c->ip, sv_fl = c->flags;
    const uint8_t on = m->trap_on;
    const uint16_t tcs = m->trap_cs, tip = m->trap_ip, tsp = m->trap_sp;
    const uint64_t until = m->run_until, stop = c->stop_at;
    int bad = 0; unsigned native = 0, guest = 0, guest_inel = 0;
    static int stats = -1;
    static double slow_far_ms = -1;                    /* F117_FAR_SLOW=MS (diagnostic): a line for each copy whose far scenery took longer than MS, with where the time went */
    if (slow_far_ms < 0) { const char *e = getenv("F117_FAR_SLOW"); slow_far_ms = e ? atof(e) : 0; }
    if (stats < 0) stats = getenv("F117_WIDE_WALK_STATS") != NULL || slow_far_ms > 0;
    double guest_ms = 0.0;
    /* the walker's frame, as the renderer's hook reads it: the eye longs at BP + 8, BP + 0Ch, BP + 10h */
    for (int i = 0; i < 8; i++) c->r[i] = sv_r[i];
    for (int i = 0; i < 4; i++) c->seg[i] = sv_seg[i];
    c->flags = sv_fl;
    for (int i = 7; i >= 0; i--) cpu_push16(c, arguments[i]);
    cpu_push16(c, 0x04E6);
    cpu_push16(c, c->r[R_BP]);
    c->r[R_BP] = c->r[R_SP];
    const uint16_t frame_sp = c->r[R_SP];
    /* E2B6 defers an object whose class byte has bit 7 (the table at [0A60 + 2 * bank], by model) into the game's own 50-entry list, which drops
     * its farthest entry when full: far objects placed through the game filled it and pushed out the game's own (lights and buildings flickered while
     * banking). In the copy, while the far scenery is placed, those bits are cleared so such an object is drawn at once (the renderer orders by depth),
     * and put back after: the list the game's own frame uses is not touched. */
    struct { uint16_t at; uint8_t was; } nodefer[256]; unsigned n_nodefer = 0;
    int by_model = joined;                                          /* from the models noted at the join: the same bytes, unless there are too many for the list and the order decides which */
    for (unsigned w = 0; w < 512 && by_model; w++)
        for (uint64_t bits = join_defer[w]; bits; bits &= bits - 1) {
            unsigned b = 0; while (!(bits >> b & 1)) b++;
            const unsigned model = w << 6 | b;
            const uint16_t at = (uint16_t)(rd16(m->mem, ds, (uint16_t)(0x0A60 + 2 * (model >> 8))) + (model & 0x7F));
            uint8_t *p = &m->mem[(((uint32_t)ds << 4) + at) & 0xFFFFF];
            if (!(*p & 0x80)) continue;
            if (n_nodefer == 256) { by_model = 0; break; }
            nodefer[n_nodefer].at = at; nodefer[n_nodefer].was = *p; n_nodefer++;
            *p &= 0x7F;
        }
    if (joined && !by_model) while (n_nodefer) { n_nodefer--; m->mem[(((uint32_t)ds << 4) + nodefer[n_nodefer].at) & 0xFFFFF] = nodefer[n_nodefer].was; }
    for (size_t k = 0; k < npick && n_nodefer < 256 && !defer_late && !by_model; k++) {     /* (defer_late: below, once the picks are sorted) */
        if (picks[k].own || !picks[k].defers) continue;                /* own cells keep deferral, and selection already read the class bits */
        const unsigned bank_idx = (picks[k].model & 0x7FFF) >> 8, idx = picks[k].model & 0x7F;
        const uint16_t at = (uint16_t)(rd16(m->mem, ds, (uint16_t)(0x0A60 + 2 * bank_idx)) + idx);
        uint8_t *p = &m->mem[(((uint32_t)ds << 4) + at) & 0xFFFFF];
        if (!(*p & 0x80)) continue;
        nodefer[n_nodefer].at = at; nodefer[n_nodefer].was = *p; n_nodefer++;
        *p &= 0x7F;
    }
    /* F117_FAR_PAR (default on, 0 off): the native placements built on helper threads first, merged below in pick order (the collector's native_batch / native_commit) */
    static F117_TLS rerun_native *bspec; static F117_TLS unsigned char *belig, *btook; static F117_TLS size_t bcap; static double batch_ms_acc, commit_ms_acc;
    const double commit_before = commit_ms_acc, batch_before = batch_ms_acc;
    unsigned decl_before[6]; memcpy(decl_before, g_decl, sizeof decl_before);
    int batched = 0, sorted = !overlap;
    {
        if (par_on && g_collector.native && g_collector.native_batch && g_collector.native_commit && npick >= 2048) {
            if (npick > bcap) {
                free(bspec); free(belig); free(btook);
                bcap = npick + npick / 2;
                bspec = (rerun_native *)malloc(bcap * sizeof *bspec); belig = (unsigned char *)malloc(bcap); btook = (unsigned char *)malloc(bcap);
                if (!bspec || !belig || !btook) { free(bspec); free(belig); free(btook); bspec = NULL; belig = btook = NULL; bcap = 0; }
            }
            if (bcap && far_prep_par_on(npick)) {
                far_prep_job pj = { picks, npick, ds, m->mem, eye_long, eye_part, bspec, belig, g_choose_parts };
                g_choose_par(far_prep_part, &pj, pj.parts);
            }
            if (bcap) {
                for (size_t k = 0; k < npick && !far_prep_par_on(npick); k++) {
                    const far_pick *pk = &picks[k];
                    const far_inst *f = &g_inst[pk->idx];
                    rerun_native *spec = &bspec[k];
                    belig[k] = !(pk->own && pk->defers);
                    const unsigned bank_idx = (pk->model & 0x7FFF) >> 8;
                    spec->bank = rd16(m->mem, ds, (uint16_t)(0xB78A + 2 * bank_idx));
                    spec->model = (uint16_t)(pk->model & 0x7F);
                    spec->pos[0] = (int16_t)(uint16_t)(pk->x - pk->ox);
                    spec->pos[1] = (int16_t)(uint16_t)(pk->z - pk->oz); spec->eye_height = pk->oz;
                    spec->pos[2] = (int16_t)(uint16_t)(0 - (uint16_t)(pk->y - pk->oy));
                    spec->darken = pk->darken; spec->darken_game = pk->darken_game; spec->level = pk->level; spec->shrink = 2 * (pk->level - f->ring);
                    spec->eye[0] = eye_long[0]; spec->eye[1] = eye_long[1]; spec->eye[2] = eye_long[2]; memcpy(spec->eye_frac, eye_part, sizeof spec->eye_frac);
                    spec->world[0] = f->x; spec->world[1] = f->y; spec->world[2] = f->z;
                }
                far_yield();
                const double bt0 = stats ? walk_ms() : 0.0;
                far_sort_job sj = { picks, npick, NULL, 0, 0, 0.0 };
                static F117_TLS uint32_t *perm; static F117_TLS size_t perm_cap;
                if (overlap && perm_cap < npick) { uint32_t *q = (uint32_t *)realloc(perm, (npick + npick / 2) * sizeof *q); if (q) { perm = q; perm_cap = npick + npick / 2; } }
                if (overlap && perm_cap >= npick) { sj.perm = perm; remaster_live_batch_first(far_sort_job_run, &sj); }
                batched = g_collector.native_batch(g_collector.user, m, bspec, belig, npick, btook);
                remaster_live_batch_first(NULL, NULL);
                if (stats) batch_ms_acc += walk_ms() - bt0;
                if (overlap) {
                    if (sj.ran) { sorted = sj.ok; sort_ms = sj.ms; }
                    /* the batch made the picks in their order before the sort: put its results in the sorted order, or drop them */
                    if (batched && !(sj.ran && sj.ok && far_permute_batch_par(perm, npick, bspec, belig, btook) && remaster_live_native_permute(perm, npick))) batched = 0;                }
                far_yield();
            }
        }
    }
    if (!sorted) { const double t0 = walk_ms(); far_sort_picks(picks, npick); sort_ms = walk_ms() - t0; }   /* the overlap could not sort (no memory, or no batch ran) */
    for (size_t k = 0; k < npick && n_nodefer < 256 && defer_late; k++) {      /* the same clearing as above, in the sorted order (the batch cannot read these bytes) */
        if (picks[k].own || !picks[k].defers) continue;
        const unsigned bank_idx = (picks[k].model & 0x7FFF) >> 8, idx = picks[k].model & 0x7F;
        const uint16_t at = (uint16_t)(rd16(m->mem, ds, (uint16_t)(0x0A60 + 2 * bank_idx)) + idx);
        uint8_t *p = &m->mem[(((uint32_t)ds << 4) + at) & 0xFFFFF];
        if (!(*p & 0x80)) continue;
        nodefer[n_nodefer].at = at; nodefer[n_nodefer].was = *p; n_nodefer++;
        *p &= 0x7F;
    }
    if (n_nodefer == 256) REMASTER_LIMIT("models drawn at once");
    /* A run of picks the batch took is committed at once (the copying on the helper threads) when the next pick that is not one of them comes, or at the end:
     * the same frame, serial numbers and order as one commit after another, since nothing else adds to the frame inside a run. */
    const int use_range = g_collector.native_commit_range != NULL;
    size_t run0 = 0; int in_run = 0;
    /* The picks the batch declined as stale (their model's template was captured under an older light or camera: the camera turns) are placed one at a time below, the first of each model by
     * the game, which refreshes that model's template. After such a placement the model's later declined picks are made again by the batch (the template is fresh now): each one then sees the
     * memory and the templates the one-at-a-time path would see at its turn, so the picture is the same and a slow copy (9 to 12 ms of placing in a turn) is not. F117_FAR_REBATCH=0 turns it off. */
    static F117_TLS unsigned *rcand; static F117_TLS unsigned char *relig, *rmade; static F117_TLS size_t rcap;
    size_t ncand = 0, cpos = 0, ncand0 = 0, rb_calls = 0, rb_made = 0; int rb_posechg = 0;     /* (the last three: F117_FAR_SLOW reports them) */
    uint16_t hopeless_bank[64], hopeless_model[64]; unsigned nhopeless = 0;       /* models whose repeat took nothing: not tried again in this copy */
    {
        static int rebatch_on = -1;
        if (rebatch_on < 0) { const char *e = getenv("F117_FAR_REBATCH"); rebatch_on = !(e && atoi(e) == 0); }
        if (batched && rebatch_on && g_collector.native_rebatch) {
            if (npick > rcap) {
                free(rcand); free(relig); free(rmade);
                rcap = npick + npick / 2;
                rcand = (unsigned *)malloc(rcap * sizeof *rcand); relig = (unsigned char *)calloc(rcap, 1); rmade = (unsigned char *)calloc(rcap, 1);
                if (!rcand || !relig || !rmade) { free(rcand); free(relig); free(rmade); rcand = NULL; relig = rmade = NULL; rcap = 0; }
            }
            if (rcap) {
                memset(relig, 0, npick); memset(rmade, 0, npick);
                for (size_t k = 0; k < npick; k++) {
                    uint64_t eight;
                    if (!(k & 7) && k + 8 <= npick && (memcpy(&eight, btook + k, 8), !((eight - 0x0101010101010101ull) & ~eight & 0x8080808080808080ull))) { k += 7; continue; }      /* eight taken: nearly all are */
                    if (belig[k] && !btook[k]) rcand[ncand++] = (unsigned)k;
                }
                if (ncand < 48) ncand = 0;
                ncand0 = ncand;
            }
        }
    }
    for (size_t k = 0; k < npick; k++) {
        if ((k & 63) == 63) rerun_yield_point();      /* a sliced copy gives the display loop its turn here (state is clean between picks) */
        const far_pick *pk = &picks[k];
        const far_inst *f = &g_inst[pk->idx];
        if (use_range && batched && btook[k]) { if (!in_run) { run0 = k; in_run = 1; } native++; continue; }
        if (in_run) { const double ct0 = stats ? walk_ms() : 0.0; g_collector.native_commit_range(g_collector.user, m, run0, k); if (stats) commit_ms_acc += walk_ms() - ct0; in_run = 0; }
        if (batched && btook[k]) { const double ct0 = stats ? walk_ms() : 0.0; g_collector.native_commit(g_collector.user, m, k); if (stats) commit_ms_acc += walk_ms() - ct0; native++; continue; }
        if (g_collector.native && !(pk->own && pk->defers)) {
            rerun_native spec;
            const unsigned bank_idx = (pk->model & 0x7FFF) >> 8;
            spec.bank = rd16(m->mem, ds, (uint16_t)(0xB78A + 2 * bank_idx));
            spec.model = (uint16_t)(pk->model & 0x7F);
            spec.pos[0] = (int16_t)(uint16_t)(pk->x - pk->ox);
            spec.pos[1] = (int16_t)(uint16_t)(pk->z - pk->oz); spec.eye_height = pk->oz;
            spec.pos[2] = (int16_t)(uint16_t)(0 - (uint16_t)(pk->y - pk->oy));
            spec.darken = pk->darken; spec.darken_game = pk->darken_game; spec.level = pk->level; spec.shrink = 2 * (pk->level - f->ring);
            spec.eye[0] = eye_long[0]; spec.eye[1] = eye_long[1]; spec.eye[2] = eye_long[2]; memcpy(spec.eye_frac, eye_part, sizeof spec.eye_frac);
            spec.world[0] = f->x; spec.world[1] = f->y; spec.world[2] = f->z;
            remaster_prim_source = 1;
            const int took = g_collector.native(g_collector.user, m, &spec);
            remaster_prim_source = 0;
            if (took) { native++; continue; }
        }
        uint8_t pose_before[24];
        if (ncand) {                                           /* the camera matrix and the light words the helpers' results depend on, as they stand before the game places this one */
            for (int q = 0; q < 18; q++) pose_before[q] = m->mem[(((uint32_t)ds << 4) + 0x7B28 + q) & 0xFFFFF];
            for (int q = 0; q < 6; q++) pose_before[18 + q] = m->mem[(((uint32_t)ds << 4) + 0x7C9C + q) & 0xFFFFF];
        }
        guest++; if (pk->own && pk->defers) guest_inel++;
        remaster_prim_source = pk->own && pk->defers ? 3 : 2;
        const double guest_start = stats ? walk_ms() : 0.0;
        { static int set_flags = -1; if (set_flags < 0) set_flags = getenv("F117_NATIVE_C06E") != NULL;   /* experiment: the walk sets [C070] and [C06E] from [98A4] before each entry */
          if (set_flags) { const uint16_t v98 = rd16(m->mem, ds, 0x98A4); wr16(m->mem, ds, 0xC070, v98); wr16(m->mem, ds, 0xC06E, v98); } }
        wr16(m->mem, ds, 0xE328, (uint16_t)pk->level);
        wr16(m->mem, ds, 0x49AC, (uint16_t)pk->ox); wr16(m->mem, ds, 0x49AE, (uint16_t)pk->oy); wr16(m->mem, ds, 0x49B0, (uint16_t)pk->oz);
        g_scale_shift = 2 * (pk->level - f->ring);
        g_far_darken = pk->darken;
        g_walk_busy = 1;
        c->r[R_SP] = frame_sp;
        cpu_push16(c, (uint16_t)pk->z); cpu_push16(c, (uint16_t)pk->y); cpu_push16(c, (uint16_t)pk->x);
        cpu_push16(c, 0); cpu_push16(c, 0); cpu_push16(c, 0);
        cpu_push16(c, pk->model);
        cpu_push16(c, 0x06A6);
        c->ip = 0xE2B6;
        m->trap_on = 1; m->trap_cs = c->seg[S_CS]; m->trap_ip = 0x06A6; m->trap_sp = (uint16_t)(c->r[R_SP] + 2);
        int rc = RUN_SLICE;
        const uint64_t limit = c->icount + 200000000ull;
        while (rc == RUN_SLICE && c->icount < limit) rc = machine_run(m, limit);
        if (g_collector.placement_return) g_collector.placement_return(g_collector.user, m, rc == RUN_TRAP);
        if (stats) guest_ms += walk_ms() - guest_start;
        if (rc != RUN_TRAP) bad++;
        {   /* F117_FAR_WHY (diagnostic): a pick of one of those models went through the game's own placement */
            static int wl = -1; static unsigned left = 200;
            if (wl < 0) wl = getenv("F117_FAR_WHY") != NULL;
            if (wl && left && rerun_why_model(pk->model & 0x7F)) {
                left--;
                fprintf(stderr, "[why] model %u ring %d level %d own %d defers %d: placed by the game, result %s\n", (unsigned)(pk->model & 0x7F), pk->ring, pk->level, pk->own, pk->defers, rc == RUN_TRAP ? "returned" : "did not return");
            }
        }
        g_walk_busy = 0; g_scale_shift = 0; g_far_darken = -1; remaster_prim_source = 0;
        if (ncand) {
            int same = 1;
            for (int q = 0; q < 18; q++) if (m->mem[(((uint32_t)ds << 4) + 0x7B28 + q) & 0xFFFFF] != pose_before[q]) same = 0;
            for (int q = 0; q < 6; q++) if (m->mem[(((uint32_t)ds << 4) + 0x7C9C + q) & 0xFFFFF] != pose_before[18 + q]) same = 0;
            /* The game's placement can set the camera matrix and light words (at the start of a copy they are whatever the last drawn thing left: in a turn none of the templates match and the batch
             * declines every pick; the first placement sets the terrain's). What the helpers made under the old words is then dropped, and every declined pick is made again under the new ones.
             * Unchanged words: only this model's later picks are (its template was just refreshed). */
            if (!same) {
                for (size_t j = k + 1; j < npick; j++) if (rmade[j]) { btook[j] = 0; rmade[j] = 0; }
                rb_posechg++;
                if (rb_posechg > 4) ncand = 0;
            }
            if (ncand) {
                const uint16_t gb = bspec[k].bank, gm = bspec[k].model;
                int tried = 0;
                if (same) for (unsigned h = 0; h < nhopeless; h++) if (hopeless_bank[h] == gb && hopeless_model[h] == gm) tried = 1;
                if (!tried) {
                    while (cpos < ncand && rcand[cpos] <= k) cpos++;
                    size_t cnt = 0;
                    for (size_t q = cpos; q < ncand; q++) { const unsigned j = rcand[q]; if (!btook[j] && (!same || (bspec[j].bank == gb && bspec[j].model == gm))) { relig[j] = 1; cnt++; } }
                    if (cnt >= 48) {
                        const double bt0 = stats ? walk_ms() : 0.0;
                        const int ok = g_collector.native_rebatch(g_collector.user, m, bspec, relig, npick, btook);
                        if (stats) batch_ms_acc += walk_ms() - bt0;
                        size_t made = 0; rb_calls++;
                        for (size_t q = cpos; q < ncand; q++) { const unsigned j = rcand[q]; if (relig[j]) { relig[j] = 0; if (ok && btook[j]) { rmade[j] = 1; made++; } } }
                        rb_made += made;
                        if (!made) {
                            if (!same) ncand = 0;
                            else if (nhopeless < 64) { hopeless_bank[nhopeless] = gb; hopeless_model[nhopeless] = gm; nhopeless++; }
                            else REMASTER_LIMIT("models not tried again");
                        }
                    } else {
                        for (size_t q = cpos; q < ncand; q++) relig[rcand[q]] = 0;
                    }
                }
            }
        }
    }
    if (in_run) { const double ct0 = stats ? walk_ms() : 0.0; g_collector.native_commit_range(g_collector.user, m, run0, npick); if (stats) commit_ms_acc += walk_ms() - ct0; in_run = 0; }
    g_walk_busy = 0; g_scale_shift = 0; g_far_darken = -1; remaster_prim_source = 0;
    while (n_nodefer) { n_nodefer--; m->mem[(((uint32_t)ds << 4) + nodefer[n_nodefer].at) & 0xFFFFF] = nodefer[n_nodefer].was; }
    m->trap_on = on; m->trap_cs = tcs; m->trap_ip = tip; m->trap_sp = tsp; m->run_until = until; c->stop_at = stop;
    wr16(m->mem, ds, 0x48E6, far_was);
    for (int md = 0; md < 8; md++) wr16(m->mem, ds, (uint16_t)(base_w + 2 * md), allow[md]);
    wr16(m->mem, ds, 0xE328, e328);
    for (int i = 0; i < 3; i++) wr16(m->mem, ds, (uint16_t)(0x49AC + 2 * i), org[i]);
    for (int i = 0; i < 8; i++) c->r[i] = sv_r[i];
    for (int i = 0; i < 4; i++) c->seg[i] = sv_seg[i];
    c->ip = sv_ip; c->flags = sv_fl;
    if (g_native_walk) { wr16(m->mem, ds, 0xE328, 0); c->ip = cpu_pop16(c); }     /* the walk is done: return from it (a near call; the caller drops the arguments) */
    if (bad) fprintf(stderr, "[far] %d placements did not return\n", bad);
    {   /* F117_FAR_TRACE: how full the game's 50-entry deferred-draw list is once the far scenery has been placed (a full list drops its farthest entry, 0DB47) */
        static int tr = -1; static unsigned mx;
        if (tr < 0) tr = getenv("F117_FAR_TRACE") != NULL;
        if (tr) { const unsigned d = rd16(m->mem, ds, 0x49F4); if (d > mx) mx = d; fprintf(stderr, "[far-trace] deferred %u of 50 (most %u), guest-placed %u, native %u\n", d, mx, guest, native); }
    }
    if (slow_far_ms > 0) {
        const double all = walk_ms() - ms0;
        if (all > slow_far_ms)
            fprintf(stderr, "[far-slow] clock %llu: %.1f ms in all: choosing %.1f, sort %.1f (%zu picks), the rest of the placing %.1f (batch %.1f, commit %.1f, by the game %.1f for %u of them)\n",
                    (unsigned long long)c->icount, all, ms1 - ms0 - sort_ms, sort_ms, npick, all - (ms1 - ms0) - (batch_ms_acc - batch_before) - (commit_ms_acc - commit_before) - guest_ms,
                    batch_ms_acc - batch_before, commit_ms_acc - commit_before, guest_ms, guest);
        if (all > slow_far_ms)
            fprintf(stderr, "[far-slow]   batched %d, native %u, by the game %u; batch declined (bank, no template, parts<0, matrix, light, refused): %u %u %u %u %u %u\n",
                    batched, native, guest, g_decl[0] - decl_before[0], g_decl[1] - decl_before[1], g_decl[2] - decl_before[2], g_decl[3] - decl_before[3], g_decl[4] - decl_before[4], g_decl[5] - decl_before[5]);
        if (all > slow_far_ms)
            fprintf(stderr, "[far-slow]   repeat batch: %zu candidates, %zu calls, %zu picks made, camera or light words changed by the game %d times\n", ncand0, rb_calls, rb_made, rb_posechg);
    }
    {
        static double sel_ms, run_ms, fallback_ms; static unsigned n, picked, total, nat, gst, gst_inel;
        if (stats) {
            fallback_ms += guest_ms;
            sel_ms += ms1 - ms0; run_ms += walk_ms() - ms1; picked += (unsigned)npick; total += (unsigned)g_ninst; nat += native; gst += guest; gst_inel += guest_inel;
            ++n; static int every = 0; if (!every) { const char *e = getenv("F117_WIDE_WALK_STATS"); every = e && atoi(e) > 1 ? atoi(e) : 300; }
            if (n <= 5 || n % every == 0) fprintf(stderr, "[far] batch %.2f ms, commits %.2f ms a copy; mean of %u: %.2f ms choosing (%u objects listed), %.2f ms placing %.0f survivors (%.0f native, %.0f by the game in %.2f ms)\n", batch_ms_acc / n, commit_ms_acc / n, n, sel_ms / n, total / n, run_ms / n, (double)picked / n, (double)nat / n, (double)gst / n, fallback_ms / n);
            if (n <= 5 || n % every == 0) { extern unsigned g_decl[6]; fprintf(stderr, "[far] declines so far (bank, no template, parts<0, matrix, light, refused): %u %u %u %u %u %u\n", g_decl[0], g_decl[1], g_decl[2], g_decl[3], g_decl[4], g_decl[5]); }
            if (n <= 5 || n % every == 0) fprintf(stderr, "[far] of the guest-placed: %.0f a copy are own-cell deferring objects (not eligible for the native path), %.0f declined by it\n", (double)gst_inel / n, (double)(gst - gst_inel) / n);
        }
    }
    return 0;
}

static F117_TLS int g_air_k = -1, g_air_done; static int g_air_pct = 100;
/* R41/R42 groundwork (F117_WIDE_AIR_PROBE=1, diagnostic): the game's own matrix is left alone and, at the return of the aircraft loop's call of 0xB5DC (9BDF),
 * the point's true camera-space x', y', z' and screen position are computed from the unwidened matrix and compared with what the routine stored in [4A10]/[4A18]. */
static F117_TLS int g_air_ret_k = -1;
static F117_TLS int16_t g_air_orig[3][3];       /* the matrix words as the game left them, [vector component][axis] (B082 + 6c + 2a) */
static F117_TLS int16_t g_air_r[3][3], g_air_w[3][3];   /* F117_WIDE_DOTS: this frame's matrix divided by the reach only, and also with the x row widened */
static F117_TLS int16_t g_air_ow[3][3];                 /* F117_WIDE_DOTS: the game's own matrix with only the x row widened (a model of a caller without the reach) */
/* The offset 0xB5DC turns into the body frame: ([C0D0] - x, (alt - [2DF4]) >> 5, y - [C0DE]) as B792 pairs them with the matrix's rows, in the
 * outside view ([C0A6] bit 7) less the camera's own offset, the 32-bit [BA3C] - [B2B4], [B788] - [2DF4] and [C056] - [B77E], each >> 5 (0x0EF74). */
static void air_vector(machine_t *m,uint16_t ds, int16_t x, int16_t y, int16_t alt, int16_t v[3])
{
    int16_t ox = (int16_t)(rd16(m->mem, ds, 0xC0D0) - (uint16_t)x), oy = (int16_t)((uint16_t)y - rd16(m->mem, ds, 0xC0DE));
    int16_t oa = (int16_t)((int16_t)((uint16_t)alt - rd16(m->mem, ds, 0x2DF4)) >> 5);
    if (m->mem[(((uint32_t)ds << 4) + 0xC0A6) & 0xFFFFF] & 0x80) {
        const int32_t dx = (int32_t)(((uint32_t)rd16(m->mem, ds, 0xBA3E) << 16 | rd16(m->mem, ds, 0xBA3C)) - ((uint32_t)rd16(m->mem, ds, 0xB2B6) << 16 | rd16(m->mem, ds, 0xB2B4)));
        const int32_t dy = (int32_t)(((uint32_t)rd16(m->mem, ds, 0xC058) << 16 | rd16(m->mem, ds, 0xC056)) - ((uint32_t)rd16(m->mem, ds, 0xB780) << 16 | rd16(m->mem, ds, 0xB77E)));
        const int32_t da = (int32_t)(int16_t)rd16(m->mem, ds, 0xB788) - (int32_t)rd16(m->mem, ds, 0x2DF4);
        ox = (int16_t)(ox - (int16_t)(uint16_t)(dx >> 5)); oy = (int16_t)(oy - (int16_t)(uint16_t)(dy >> 5)); oa = (int16_t)(oa - (int16_t)(uint16_t)(da >> 5));
    }
    v[0] = ox; v[1] = oa; v[2] = oy;
}
/* The camera's offset from the aircraft in the outside views, in the units air_vector works in (zero in the cockpit views): an eye-relative point
 * (ox, oa, oy) is the world point x = C0D0 - cam[0] - ox, y = C0DE + cam[2] + oy, alt = 2DF4 + 32 * (cam[1] + oa). R72 finding A1. */
static void air_camera_offset(machine_t *m, uint16_t ds, int cam[3])
{
    int16_t v[3];
    const int16_t x = (int16_t)rd16(m->mem, ds, 0xC0D0), y = (int16_t)rd16(m->mem, ds, 0xC0DE), alt = (int16_t)rd16(m->mem, ds, 0x2DF4);
    air_vector(m, ds, x, y, alt, v);                 /* the aircraft itself: 0 in the cockpit, minus the camera's offset outside */
    cam[0] = -v[0]; cam[1] = -v[1]; cam[2] = -v[2];
}
static int g_air_dots = -1;              /* F117_WIDE_DOTS (default on, 0 disables): per-call matrix (true placement for dots) and margin dots (R41/R42) */
static F117_TLS int g_air_last_model;             /* F117_WIDE_DOTS: the last 0xB5DC call goes on to draw a 3D model (widened matrix) */
static int16_t air_fixmul(int16_t a, int16_t b)      /* VGAME 104E:0000: (a * b) shifted right 14, rounded by the next bit, then the sums are 32-bit in B792 */
{
    const int32_t q = (int32_t)a * (int32_t)b;
    return (int16_t)(((q << 1) >> 16) + (((uint32_t)q >> 14) & 1u));
}
/* F117_WIDE_DOTS, at the entry of 0xB5DC from the aircraft loop (returning to 9BDF) or the projectile loop (9D89), for a call that will not draw a
 * model, so the caller draws a dot if the point is on the screen: the point's true screen position from the game's own matrix (the one the call
 * sees), exactly as the routine computes it (matched.c, camera_effect_point): in front when z' < 0; x and y halved when [294B] is set;
 * x = (x' * 256) / z' + A0h; q = (y' * 256) / z', y = q - (q >> 2) plus 3Ch / 34h ([294B] set / clear) when [368C] is set, else 64h. The game
 * keeps a point only inside 0..13Fh across and 0..60h (0..C7h with [368C] clear) down; one outside the 320 x 200 picture is drawn in the margin
 * as the game draws its dot: one pixel in the pen colour (pen 0x886A, then the far line call), 15 for an aircraft (9B16), 29h for projectile
 * slots 0 to 7 and 13 for slots 8 to 11 (9D39, the slot at the caller's [bp - 22]). A point inside the picture that the game drops is under the
 * cockpit (outside the view's rows), so the game's own picture stands. F117_WIDE_DOTS_LOG=1 (diagnostic) logs each margin dot and checks the
 * prediction against the routine's own [4A10]/[4A18] at the next call (nothing between them writes those words in either loop). */
/* A smoke-trail puff (the trail loop's call of 0xB5DC, returning to 9A04): the game draws it as a scaled sprite at the projected point and drops it when that point is
 * off the 320-pixel screen. Everything below is read from the matched code, not measured: the loop draws only when -256 < [DEBE] < 0 (9A0E, 9A15); the size is
 * camimage_scale(age, |256 / [DEBE]|) (9A1D, EE0C, far 114A:0461: age 0: v/2, 1: v/2 + v/8, 2: v/2 + v/4, 3: v/2 + v/4 + v/8, else v); the deferred record (D9FE) carries
 * x = [4A10], y = [4A18], size and the model word 400h + ((age & 14) >> 1), and the compose walk (DC46) draws kind = model & 7 with compose_draw_sprite (1AE9): the sprite's
 * far pointer is [kind * 4 + 920A]:[kind * 4 + 9208], its top left (x - half(size), y - half(t)) with t = size - (size >> 2) and half(v) = v >> 1 for v >= 0, its drawn width size
 * and height t; the blitter (MGRAPHIC 0C95) reads the sprite's width and height words, then a record per row: [n: word][k: word] and n pixel bytes (k transparent pixels
 * before them, colour 0 transparent), and scales across and down with its Bresenham error terms: row error starts at -t and adds the sprite's height per drawn row, taking the
 * source row on while it is not negative (each step the drawn height off), likewise across with the width and the drawn width. Here the whole sprite is generated and only the
 * pixels outside the 4:3 picture's x range 0..319 are added (inside it the game's own picture stands, a puff it dropped included), rows inside the 3D clip window. */
static void wide_puff_overlay(machine_t *m, uint16_t ds, int sx, int sy, int size, unsigned kind, uint16_t table, unsigned kinds, int layer, int whole)
{
    if (!g_collector.overlay_rect || size <= 0 || size > 400 || kind >= kinds) return;
    static int full = -1;                           /* whole: the game dropped the sprite (its centre is off the 320 screen), so all of it is drawn, the overhang into the 4:3 picture too. F117_WIDE_PUFF_FULL=1 (diagnostic, the proof of the decode): the whole sprite, inside the 4:3 picture too, over the game's own: the picture must not change */
    if (full < 0) full = getenv("F117_WIDE_PUFF_FULL") != NULL;
    const int all = full || whole;
    {   static int plog = -1;                       /* F117_WIDE_DOTS_LOG=1: each puff with the sprite's extent */
        if (plog < 0) { const char *e = getenv("F117_WIDE_DOTS_LOG"); plog = e ? (e[0] == '3' ? 2 : 1) : 0; }   /* 3: every puff, inside the 4:3 picture too (the R44 size check) */
        if (plog && (plog == 2 || all || sx - (size >> 1) < 0 || sx + size - (size >> 1) > 320))
            fprintf(stderr, "[wide-puff] clock %llu x %d y %d size %d kind %u\n", (unsigned long long)m->cpu.icount, sx, sy, size, kind);
    }
    const uint16_t seg = rd16(m->mem, ds, (uint16_t)(table + 2 + kind * 4)), off = rd16(m->mem, ds, (uint16_t)(table + kind * 4));
    const uint32_t base = (((uint32_t)seg << 4) + off) & 0xFFFFF;
    const int sw = (int)(m->mem[base] | m->mem[(base + 1) & 0xFFFFF] << 8), sh = (int)(m->mem[(base + 2) & 0xFFFFF] | m->mem[(base + 3) & 0xFFFFF] << 8);
    const int dw = size, dh = size - (size >> 2);
    if (sw <= 0 || sh <= 0 || sw > 256 || sh > 256 || dh <= 0) return;
    const int x0 = sx - (dw >> 1), y0 = sy - (dh >> 1);
    uint32_t row = (base + 4) & 0xFFFFF;
    int ry = 0, ev = -dh;
    uint8_t line[260];
    for (int r = 0; r < dh && ry < sh; r++) {
        const int n = (int)(m->mem[row] | m->mem[(row + 1) & 0xFFFFF] << 8), k = (int)(m->mem[(row + 2) & 0xFFFFF] | m->mem[(row + 3) & 0xFFFFF] << 8);
        if (n > 0 && n < 512) {
            memset(line, 0, sizeof line);
            for (int i = 0; i < n && k + i < sw; i++) line[k + i] = m->mem[(row + 4 + (uint32_t)i) & 0xFFFFF];
            int cur = 0, e = -dw, run_x = 0, run_c = 0;
            for (int i = 0; i <= dw; i++) {
                const int c = i < dw && cur < sw ? line[cur] : 0;
                if (i == dw || c != run_c) {                                  /* the run [run_x, i) of colour run_c ends */
                    if (run_c) {
                        const int xa = x0 + run_x, xb = x0 + i;
                        if (all) g_collector.overlay_rect(g_collector.user, (double)xa, (double)(y0 + r), (double)(xb - xa), 1.0, 0xFF00u | (unsigned)run_c, 1, layer);
                        else if (xa < 0) g_collector.overlay_rect(g_collector.user, (double)xa, (double)(y0 + r), (double)((xb < 0 ? xb : 0) - xa), 1.0, 0xFF00u | (unsigned)run_c, 1, layer);
                        if (!all && xb > 320) { const int xs = xa > 320 ? xa : 320; g_collector.overlay_rect(g_collector.user, (double)xs, (double)(y0 + r), (double)(xb - xs), 1.0, 0xFF00u | (unsigned)run_c, 1, layer); }
                    }
                    run_x = i; run_c = c;
                }
                if (i < dw) { e += sw; if (e >= 0) { do { cur++; e -= dw; } while (e >= 0); } }
            }
        }
        ev += sh;
        if (ev >= 0) { do { row = (row + (uint32_t)(m->mem[row] | m->mem[(row + 1) & 0xFFFFF] << 8) + 4) & 0xFFFFF; ry++; ev -= dh; } while (ev >= 0 && ry < sh); }
    }
}

/* A puff past the game's cut (|[DEBE]| >= 256, so the sprite would be one game pixel or less): the loop does not draw it (9A0E, 9A15), the overlay draws it at its true size,
 * 256 / |[DEBE]| times the age factor (1/2, 5/8, 3/4, 7/8, 1) game pixels square, at least one screen pixel (the compositor's minimum), in the sprite's most frequent colour: below one game
 * pixel the blitter's footprint is one source pixel that is often transparent, so a colour has to be chosen; the mode is the choice, stated in the audit. Rows clip to the 3D window. */
/* (Owner 28 Nov) A puff or blast sprite drawn whole as overlay rectangles at a fractional top left (x0, y0) and drawn size
 * dw x dh in game pixels, each source pixel dw/sw x dh/sh (the game's blitter scales by whole pixels with Bresenham steps; here the same source pixels are
 * spread evenly, so the sprite moves and grows smoothly picture by picture). Runs of one colour in a source row are one rectangle; colour 0 is transparent;
 * rows are kept inside the 3D clip window as the blitter's own clip does. */
static const rerun_pictures *volatile g_pictures;       /* the Macintosh's (rerun_set_pictures), or NULL */
void rerun_set_pictures(const rerun_pictures *p) { g_pictures = p; }
static const rerun_picture *own_picture(uint16_t table, unsigned kind)
{
    const rerun_pictures *p = g_pictures;
    return !p ? NULL : table == 0x9208 ? kind < 8 ? &p->smoke[kind] : NULL : kind < 16 ? &p->blast[kind] : NULL;
}
static void wide_sprite_fine(machine_t *m, uint16_t ds, double x0, double y0, double dw, double dh, unsigned kind, uint16_t table, unsigned kinds, int layer)
{
    if (!g_collector.overlay_rect || dw <= 0.0 || dh <= 0.0 || dw > 400.0 || kind >= kinds) return;
    const rerun_picture *o = own_picture(table, kind);
    if (o) {
        for (int j = 0; j < o->h; j++)
            for (int i = 0, e; i < o->w; i = e) {
                const uint8_t *q = o->px + (size_t)j * o->w;
                for (e = i + 1; e < o->w && q[e] == q[i]; e++) {}
                if (q[i]) g_collector.overlay_rect(g_collector.user, x0 + i * dw / o->w, y0 + j * dh / o->h, (e - i) * dw / o->w, dh / o->h, 0xFF00u | q[i], 0, layer);
            }
        return;
    }
    const uint16_t seg = rd16(m->mem, ds, (uint16_t)(table + 2 + kind * 4)), off = rd16(m->mem, ds, (uint16_t)(table + kind * 4));
    const uint32_t base = (((uint32_t)seg << 4) + off) & 0xFFFFF;
    const int sw = (int)(m->mem[base] | m->mem[(base + 1) & 0xFFFFF] << 8), sh = (int)(m->mem[(base + 2) & 0xFFFFF] | m->mem[(base + 3) & 0xFFFFF] << 8);
    if (sw <= 0 || sh <= 0 || sw > 256 || sh > 256) return;
    const double pw = dw / sw, ph = dh / sh;
    uint32_t row = (base + 4) & 0xFFFFF;
    for (int j = 0; j < sh; j++) {
        const int n = (int)(m->mem[row] | m->mem[(row + 1) & 0xFFFFF] << 8), k = (int)(m->mem[(row + 2) & 0xFFFFF] | m->mem[(row + 3) & 0xFFFFF] << 8);
        if (n < 0 || n > 512 || k < 0 || k > 512) return;
        int i = 0;
        while (i < n && k + i < sw) {
            const uint8_t c = m->mem[(row + 4 + (uint32_t)i) & 0xFFFFF];
            int e = i + 1;
            while (e < n && k + e < sw && m->mem[(row + 4 + (uint32_t)e) & 0xFFFFF] == c) e++;
            if (c) g_collector.overlay_rect(g_collector.user, x0 + (k + i) * pw, y0 + j * ph, (e - i) * pw, ph, 0xFF00u | c, 1, layer);
            i = e;
        }
        row = (row + (uint32_t)n + 4) & 0xFFFFF;
    }
}
/* R113 (owner 18 Dec: true blend for the impact blast and the smoke puffs). A sprite's pixels as a grid (colour 0 transparent), read as wide_sprite_fine reads them. */
static int sprite_grid(machine_t *m, uint16_t ds, uint16_t table, unsigned kind, uint8_t *g, int *pw, int *ph)
{
    const rerun_picture *o = own_picture(table, kind);
    if (o) { memcpy(g, o->px, (size_t)o->w * o->h); *pw = o->w; *ph = o->h; return 1; }
    const uint16_t seg = rd16(m->mem, ds, (uint16_t)(table + 2 + kind * 4)), off = rd16(m->mem, ds, (uint16_t)(table + kind * 4));
    const uint32_t base = (((uint32_t)seg << 4) + off) & 0xFFFFF;
    const int sw = (int)(m->mem[base] | m->mem[(base + 1) & 0xFFFFF] << 8), sh = (int)(m->mem[(base + 2) & 0xFFFFF] | m->mem[(base + 3) & 0xFFFFF] << 8);
    if (sw <= 0 || sh <= 0 || sw > 256 || sh > 256) return 0;
    memset(g, 0, (size_t)sw * (size_t)sh);
    uint32_t row = (base + 4) & 0xFFFFF;
    for (int j = 0; j < sh; j++) {
        const int n = (int)(m->mem[row] | m->mem[(row + 1) & 0xFFFFF] << 8), k = (int)(m->mem[(row + 2) & 0xFFFFF] | m->mem[(row + 3) & 0xFFFFF] << 8);
        if (n < 0 || n > 512 || k < 0 || k > 512) return 0;
        for (int i = 0; i < n && k + i < sw; i++) g[j * sw + k + i] = m->mem[(row + 4 + (uint32_t)i) & 0xFFFFF];
        row = (row + (uint32_t)n + 4) & 0xFFFFF;
    }
    *pw = sw; *ph = sh;
    return 1;
}
static int edges_merge(int na, int nb, double *out)   /* the cell edges of two grids laid over one box, 0..1: i/na and j/nb, each once */
{
    int i = 0, j = 0, n = 0;
    while (i <= na || j <= nb) {
        const double a = i <= na ? (double)i / na : 2.0, b = j <= nb ? (double)j / nb : 2.0;
        const double v = a < b ? a : b;
        if (!n || v - out[n - 1] > 1e-9) out[n++] = v;
        if (a - v <= 1e-9) i++;
        if (b - v <= 1e-9) j++;
    }
    return n;
}
/* Picture ka giving way to picture kb, u of the way (0..1), both stretched over the same box as wide_sprite_fine draws one: the box is cut at every pixel edge of
 * either picture, and each run of cells with the same pair of colours is drawn as the mix (1 - u) ka + u kb. Where both pictures have a pixel, ka solid and kb over it
 * at opacity u; where only ka has one, ka at 1 - u; where only kb, kb at u (the scene shows through the rest). F117_SPRITE_BLEND=0: the game's stepped pictures. */
static void blend_sprite_fine(machine_t *m, uint16_t ds, double x0, double y0, double dw, double dh, unsigned ka, unsigned kb, double u, uint16_t table, unsigned kinds, int layer)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("F117_SPRITE_BLEND"); on = !(e && e[0] == '0'); }
    const unsigned a = u <= 0.0 ? 0u : u >= 1.0 ? 255u : (unsigned)lround(u * 255.0);
    {   static int blog = -1;                       /* F117_SPRITE_BLEND_LOG=1 (diagnostic): each sprite drawn, with its two pictures and the opacity */
        if (blog < 0) blog = getenv("F117_SPRITE_BLEND_LOG") != NULL;
        if (blog) fprintf(stderr, "[sprite-blend] clock %llu table %04X %u -> %u opacity %u/255 at %.2f,%.2f size %.2f\n", (unsigned long long)m->cpu.icount, table, ka, kb, on ? a : 0u, x0, y0, dw);
    }
    if (!on || a == 0 || ka == kb || kb >= kinds) { wide_sprite_fine(m, ds, x0, y0, dw, dh, ka, table, kinds, layer); return; }
    if (a == 255) { wide_sprite_fine(m, ds, x0, y0, dw, dh, kb, table, kinds, layer); return; }
    if (!g_collector.overlay_rect || dw <= 0.0 || dh <= 0.0 || dw > 400.0 || ka >= kinds) return;
    uint8_t *ga = (uint8_t *)malloc(2 * 65536 + 2 * 514 * sizeof(double));
    if (!ga) return;
    uint8_t *gb = ga + 65536;
    const int rows = g_pictures == NULL;            /* kept to the rows of the game's window; the Macintosh's cockpit has a taller one, and covers what is below it */
    double *ex = (double *)(gb + 65536), *ey = ex + 514;
    int wa, ha, wb, hb;
    if (sprite_grid(m, ds, table, ka, ga, &wa, &ha) && sprite_grid(m, ds, table, kb, gb, &wb, &hb)) {
        const int nx = edges_merge(wa, wb, ex), ny = edges_merge(ha, hb, ey);
        for (int r = 0; r + 1 < ny; r++) {
            const double my = (ey[r] + ey[r + 1]) / 2.0;
            const int ra = (int)(my * ha), rb = (int)(my * hb);
            int run = 0;
            for (int q = 0; q + 1 <= nx - 1; q++) {
                const double mx = (ex[q] + ex[q + 1]) / 2.0;
                const unsigned ca = ga[ra * wa + (int)(mx * wa)], cb = gb[rb * wb + (int)(mx * wb)];
                const int last = q + 2 > nx - 1;
                unsigned na = 0, nb = 0;
                if (!last) { const double nm = (ex[q + 1] + ex[q + 2]) / 2.0; na = ga[ra * wa + (int)(nm * wa)]; nb = gb[rb * wb + (int)(nm * wb)]; }
                if (!last && na == ca && nb == cb) continue;               /* the run goes on */
                const double rx = x0 + ex[run] * dw, rw = (ex[q + 1] - ex[run]) * dw, ry = y0 + ey[r] * dh, rh = (ey[r + 1] - ey[r]) * dh;
                if (ca && cb) {
                    g_collector.overlay_rect(g_collector.user, rx, ry, rw, rh, 0xFF00u | ca, rows, layer);
                    if (cb != ca) g_collector.overlay_rect(g_collector.user, rx, ry, rw, rh, 0xFF00u | cb | a << 16, rows, layer);
                } else if (ca) g_collector.overlay_rect(g_collector.user, rx, ry, rw, rh, 0xFF00u | ca | (255u - a) << 16, rows, layer);
                else if (cb) g_collector.overlay_rect(g_collector.user, rx, ry, rw, rh, 0xFF00u | cb | a << 16, rows, layer);
                run = q + 1;
            }
        }
    }
    free(ga);
}
static unsigned wide_sprite_mode_colour(machine_t *m, uint16_t ds, uint16_t table, unsigned kind)
{
    const rerun_picture *o = own_picture(table, kind);
    if (o) {
        unsigned n[256] = { 0 }, best = 0;
        for (int i = 0; i < o->w * o->h; i++) n[o->px[i]]++;
        for (unsigned c = 1; c < 256; c++) if (n[c] > n[best] || !best) best = c;
        return best;
    }
    const uint16_t seg = rd16(m->mem, ds, (uint16_t)(table + 2 + kind * 4)), off = rd16(m->mem, ds, (uint16_t)(table + kind * 4));
    const uint32_t base = (((uint32_t)seg << 4) + off) & 0xFFFFF;
    const int sw = (int)(m->mem[base] | m->mem[(base + 1) & 0xFFFFF] << 8), sh = (int)(m->mem[(base + 2) & 0xFFFFF] | m->mem[(base + 3) & 0xFFFFF] << 8);
    if (sw <= 0 || sh <= 0 || sw > 256 || sh > 256) return 0;
    unsigned count[256] = { 0 };
    uint32_t row = (base + 4) & 0xFFFFF;
    for (int r = 0; r < sh; r++) {
        const int n = (int)(m->mem[row] | m->mem[(row + 1) & 0xFFFFF] << 8), k = (int)(m->mem[(row + 2) & 0xFFFFF] | m->mem[(row + 3) & 0xFFFFF] << 8);
        if (n < 0 || n > 512) return 0;
        for (int i = 0; i < n && k + i < sw; i++) count[m->mem[(row + 4 + (uint32_t)i) & 0xFFFFF]]++;
        row = (row + (uint32_t)n + 4) & 0xFFFFF;
    }
    unsigned best = 0, bc = 0;
    for (unsigned c = 1; c < 256; c++) if (count[c] > bc) { bc = count[c]; best = c; }
    return best;
}
static void place_note(char what, unsigned id, double x, double y, double size);
static void wide_puff_far(machine_t *m, uint16_t ds, double fx, double fy, double z, int age, unsigned kind)
{
    if (!g_collector.overlay_rect || z >= 0 || kind >= 8) return;
    const double depth = -(z - 3.5) / 8.0;                          /* |[DEBE]| >= 256 here */
    const double size = 256.0 / depth * puff_scale(puff_age(m, ds, age));
    if (fx < -4000 || fx > 4000 || fy < -4000 || fy > 4000) return;
    const unsigned c = wide_sprite_mode_colour(m, ds, 0x9208, kind);
    if (!c) return;
    static int plog = -1;
    if (plog < 0) { const char *e = getenv("F117_WIDE_DOTS_LOG"); plog = e && e[0] == '3'; }
    if (plog) fprintf(stderr, "[wide-puff-far] clock %llu x %.2f y %.2f depth %.0f size %.3f kind %u colour %u\n", (unsigned long long)m->cpu.icount, fx, fy, depth, size, kind, c);
    place_note('S', m->cpu.r[R_SI], fx, fy, size);
    g_collector.overlay_rect(g_collector.user, fx - size / 2, fy - size / 2, size, size, 0xFF00u | c, g_pictures == NULL, -(int)(-z > 2147483647.0 ? 2147483647.0 : -z));   /* true depth (-z', not |[DEBE]| = -z' >> 3): the original depth-sorts puffs with the other deferred objects */
}

/* The view's eye, as the game's projections take it: the aircraft ([BA3C]:[BA3E], [C056]:[C058], [2DF4]) in the cockpit views, the camera ([B2B4]:[B2B6], [B77E]:[B780],
 * [B788]) in the outside views ([C0A6] bit 7): B5DC subtracts the camera's offset from the aircraft's (matched.c vgame_camera_effect_point) and BB0D corrects its
 * origin the same way (matched.c vgame_draw_model_in_view, step 2), which leaves the camera as the origin. 18 Dec: one rule for every precise effect. */
static int view_outside(const machine_t *m, uint16_t ds) { return (m->mem[(((uint32_t)ds << 4) + 0xC0A6) & 0xFFFFF] & 0x80) != 0; }
static void view_eye(const machine_t *m, uint16_t ds, uint32_t *ex, uint32_t *ey, uint16_t *eh)
{
    const int o = view_outside(m, ds);
    *ex = (uint32_t)rd16(m->mem, ds, o ? 0xB2B4 : 0xBA3C) | (uint32_t)rd16(m->mem, ds, o ? 0xB2B6 : 0xBA3E) << 16;
    *ey = (uint32_t)rd16(m->mem, ds, o ? 0xB77E : 0xC056) | (uint32_t)rd16(m->mem, ds, o ? 0xB780 : 0xC058) << 16;
    *eh = rd16(m->mem, ds, o ? 0xB788 : 0x2DF4);
}
/* B5DC's outside-view correction in its own whole units: the 32-bit [BA3C] - [B2B4] and [C056] - [B77E] and the word [B788] - [2DF4], each >> 5 (0x0EF74);
 * zero in the cockpit views. B5DC's offsets are (C0D0 - x - cx, y - C0DE - cy, ((alt - 2DF4) >> 5) - ca). */
static void view_camera_offset(const machine_t *m, uint16_t ds, int *cx, int *cy, int *ca)
{
    *cx = *cy = *ca = 0;
    if (!view_outside(m, ds)) return;
    const uint32_t ax = (uint32_t)rd16(m->mem, ds, 0xBA3C) | (uint32_t)rd16(m->mem, ds, 0xBA3E) << 16, ex = (uint32_t)rd16(m->mem, ds, 0xB2B4) | (uint32_t)rd16(m->mem, ds, 0xB2B6) << 16;
    const uint32_t ay = (uint32_t)rd16(m->mem, ds, 0xC056) | (uint32_t)rd16(m->mem, ds, 0xC058) << 16, ey = (uint32_t)rd16(m->mem, ds, 0xB77E) | (uint32_t)rd16(m->mem, ds, 0xB780) << 16;
    *cx = (int)((int32_t)(ax - ex) >> 5); *cy = (int)((int32_t)(ay - ey) >> 5);
    *ca = (int)(int16_t)(rd16(m->mem, ds, 0xB788) - rd16(m->mem, ds, 0x2DF4)) >> 5;
}
static F117_TLS struct { int valid, on; int16_t sx, sy; uint16_t ret; } g_dot_prev;
static uint16_t abs_w(uint16_t v) { const uint16_t sg = (v & 0x8000) ? 0xFFFF : 0; return (uint16_t)((v ^ sg) - sg); }
/* The falling wreck (the call returning to 9DFD) and what the game draws of it. Every step below is read from the matched code:
 * - 9E00..9E0F (matched.c 34805): the wreck model (model 11, BB0D) is requested only when [C62E] is not zero and -256 < [DEBE] < 0, [DEBE] = z' >> 3 of the call's own B5DC;
 * - BB0D (matched.c 48553): x32 = [C0D2] << 5 and y32 = [C0E4] << 5 less the view origin ([BA3C]:[BA3E], [C056]:[C058] + 0x01000000 for y), z = [C62E] - [2DF4];
 *   all three shifted left by the scale (5 if [B782] is zero or less, else 6, less 3, or 2 when [294B] is set; negative: arithmetic right), and the model is dropped when the low word of
 *   x or y has |v| >= 7FFFh; with bit 7 of [C0A6] the origin is the camera ([B2B4]:[B2B6], [B77E]:[B780], [B788]; view_eye);
 * - E2B6 (matched.c 13347 ff.): the point (x low, -y low, z + (z != 0)) goes to E3BF, whose camera space is the matrix at 49BE/49C4/49CA (word [49CA + 2i] * y, [49C4 + 2i] * z,
 *   [49BE + 2i] * x, summed, doubled; i = 0 x, 1 y, 2 z, high words) and which culls the object when the z high word is above [48E6] or below [48F6 + 2 * class]
 *   (class = the low three bits of the byte at [[0A60 + 2 * (model >> 8)] + model & 7Fh], for model 11), when |x| or |y| leaves the cockpit frustum ([438E] clear: the second frustum is not modelled),
 *   or when the range metric ((|x| + |y|) >> 2) + |z| is above [48E6].
 * Returns 1 when the game draws the model, 0 when it does not, -1 when the state is one this does not model. */
static int wreck_game_draws(machine_t *m, uint16_t ds, uint16_t ss)
{
    if (rd16(m->mem, ds, 0xC62E) == 0 || rd16(m->mem, ds, 0x438E) != 0) return -1;
    const int zoom = m->mem[(((uint32_t)ds << 4) + 0x294B) & 0xFFFFF] != 0;
    uint32_t ox, oy; uint16_t oh; view_eye(m, ds, &ox, &oy, &oh);                    /* BB0D's origin, the camera in the outside views */
    int32_t rx = (int32_t)(((uint32_t)rd16(m->mem, ds, 0xC0D2) << 5) - ox), ry = (int32_t)(((uint32_t)rd16(m->mem, ds, 0xC0E4) << 5) + oy - 0x01000000u);
    int16_t rz = (int16_t)(rd16(m->mem, ds, 0xC62E) - oh);
    const int sc = ((int16_t)rd16(m->mem, ds, 0xB782) <= 0 ? 5 : 6) - (zoom ? 2 : 3);      /* 9E0F: signed, zero or less (the fall rate; it is negative all the way down) */
    if (sc > 0) { rx = (int32_t)((uint32_t)rx << sc); ry = (int32_t)((uint32_t)ry << sc); rz = (int16_t)((uint16_t)rz << sc); }
    else if (sc < 0) { rx >>= -sc; ry >>= -sc; rz = (int16_t)(rz >> -sc); }
    if (abs_w((uint16_t)rx) >= 0x7FFF || abs_w((uint16_t)ry) >= 0x7FFF) return 0;
    if (fixes_is_on("D162")) {                          /* with D162 the game tests the whole distance: near every 8 km it no longer draws the wreck close by, so the dot is ours to draw */
        const int64_t fx = (int32_t)(((uint32_t)rd16(m->mem, ds, 0xC0D2) << 5) - ox), fy = (int32_t)(((uint32_t)rd16(m->mem, ds, 0xC0E4) << 5) + oy - 0x00100000u);
        const int64_t sx = sc > 0 ? fx * (1 << sc) : fx >> -sc, sy = sc > 0 ? fy * (1 << sc) : fy >> -sc;      /* as fix_d162_range */
        if (sx <= -0x7FFF || sx >= 0x7FFF || sy <= -0x7FFF || sy >= 0x7FFF) return 0;
    }
    const int16_t bp = (int16_t)(uint16_t)rx, bx = (int16_t)(-(int16_t)(uint16_t)ry), cx = (int16_t)(rz + 1);   /* the height is not zero here */
    int32_t hi[3];
    for (int i = 0; i < 3; i++) {
        const int32_t acc = (int32_t)(int16_t)rd16(m->mem, ds, (uint16_t)(0x49CA + 2 * i)) * bx + (int32_t)(int16_t)rd16(m->mem, ds, (uint16_t)(0x49C4 + 2 * i)) * cx + (int32_t)(int16_t)rd16(m->mem, ds, (uint16_t)(0x49BE + 2 * i)) * bp;
        hi[i] = (int16_t)(((uint32_t)acc << 1) >> 16);
    }
    const int16_t zh = (int16_t)hi[2];
    const uint16_t model = 11, tab = rd16(m->mem, ds, (uint16_t)(0x0A60 + 2 * ((model >> 8) & 0x7F)));
    const unsigned lod = (m->mem[(((uint32_t)ds << 4) + (uint16_t)(tab + (model & 0xFF))) & 0xFFFFF]) & 7u, lod2 = lod * 2;
    if (zh > (int16_t)rd16(m->mem, ds, 0x48E6)) return 0;
    if (zh < (int16_t)rd16(m->mem, ds, (uint16_t)(0x48F6 + lod2))) return 0;
    const unsigned cl = (unsigned)(zoom ^ 1);
    const int16_t az = (int16_t)abs_w((uint16_t)zh);
    int16_t lim = (int16_t)((int16_t)(az + (int16_t)(rd16(m->mem, ds, 0xE56A) + lod2)) >> cl);
    const int16_t xlim = (int16_t)(lim + (lim >> 2)), ax = (int16_t)abs_w((uint16_t)hi[0]);
    if (ax > xlim) return 0;
    int16_t up = (int16_t)((int16_t)(az + (int16_t)rd16(m->mem, ss, (uint16_t)(rd16(m->mem, ds, 0xE570) + lod2))) >> cl);
    if (m->mem[(((uint32_t)ds << 4) + 0x368C) & 0xFFFFF]) up = (int16_t)(((int16_t)((up >> 3) + up)) >> 1);
    const int16_t ay = (int16_t)abs_w((uint16_t)hi[1]);
    if (ay > up) return 0;
    const int16_t metric = (int16_t)((int16_t)((int16_t)(ax + ay) >> 2) + az);
    {   static int dl = -1; if (dl < 0) { const char *e = getenv("F117_WIDE_DOTS_LOG"); dl = e && e[0] == '3'; }
        if (dl) fprintf(stderr, "[wreck-calc] rx %d ry %d rz %d sc %d | bp %d bx %d cx %d | hi %d %d %d lod %u | xlim %d up %d metric %d 48E6 %d near %d\n", (int)rx, (int)ry, (int)rz, sc, bp, bx, cx, hi[0], hi[1], hi[2], lod, xlim, up, metric, (int)(int16_t)rd16(m->mem, ds, 0x48E6), (int)(int16_t)rd16(m->mem, ds, (uint16_t)(0x48F6 + lod2))); }
    return !(metric > (int16_t)rd16(m->mem, ds, 0x48E6));
}
static int fine_screen_point_at(const machine_t *m, uint16_t ds, int32_t X, int32_t Y, int Z, const double part[3], int wrap, unsigned zoom, double *fx, double *fy, double v_out[3]);
static void wide_wreck(machine_t *m, uint16_t ds, uint16_t ss, const int32_t comp[3], int zoom)
{
    static int on = -1;                             /* on by default; F117_WIDE_WRECK=0 draws no dot (the game's own picture) */
    if (on < 0) { const char *e = getenv("F117_WIDE_WRECK"); on = !(e && e[0] == '0'); }
    if (!on || !g_collector.overlay_rect || comp[2] >= 0) return;
    const int16_t debe = (int16_t)(uint16_t)(comp[2] >> 3);
    const int in_range = debe < 0 && debe > -256;
    const int drawn = in_range ? wreck_game_draws(m, ds, ss) : 0;
    static int wl = -1; if (wl < 0) { const char *e = getenv("F117_WIDE_DOTS_LOG"); wl = e && e[0] == '3'; }
    const int64_t sx = ((int64_t)comp[0] * 256) / comp[2] + 0xA0;
    const int16_t q = (int16_t)(((int64_t)comp[1] * 256) / comp[2]);
    int sy = q - (int16_t)(q >> 2);
    const int rows = rd16(m->mem, ds, 0x368C) != 0;
    sy += rows ? (zoom ? 0x3C : 0x34) : 0x64;
    if (wl) fprintf(stderr, "[wreck] clock %llu z' %d debe %d in_range %d game_draws %d at %lld,%d\n", (unsigned long long)m->cpu.icount, (int)(-comp[2]), (int)debe, in_range, drawn, (long long)sx, sy);
    if (drawn != 0) return;                         /* the game draws it (1), or this state is not modelled (-1): no dot */
    const int inside = sx >= 0 && sx <= 0x13F;
    if (sy < 0 || sy > (inside ? (rows ? 0x60 : 0xC7) : 199) || sx < -4000 || sx > 4000) return;
    /* The parachute's own size: about 8 m, half the game pixel a far aircraft's dot is at 256 map units, so that the dot takes over where the model ends (97) without a jump. Until R185 it was one
     * game pixel as far as 8,191, the scenery's number, which is in units 32 times smaller than these: 128 km. */
    const double depth = -(double)comp[2], w = !remaster_live_far_light_size() ? 1.0 : fmin(128.0 / depth, 2.0);
    {   /* centred on the exact projection (the routine's arithmetic without its integer truncation): the original draws a model at its true sub-pixel place, and with a
     * depth test a dot on the rounded pixel can fall under the horizon's ground, which the true point is above (seen at depth 4,000, 12 Nov) */
    double fx = (double)comp[0] * 256.0 / (double)comp[2] + 160.0;
    double fy = (double)comp[1] * 256.0 / (double)comp[2] * 0.75 + (rows ? (zoom ? 0x3C : 0x34) : 0x64);
    /* comp comes from whole map units, a game pixel or more near the eye: the wreck's own place between the two steps, from the exact eye (R162) */
    static const double none[3] = { 0, 0, 0 };
    double px, py;
    const int fine = g_flare_exact.valid ? fine_screen_point_at(m, ds, g_flare_exact.x, g_flare_exact.y, g_flare_exact.z, g_flare_exact.f, 0, (unsigned)zoom, &px, &py, NULL)
                                         : fine_screen_point_at(m, ds, (int32_t)((uint32_t)rd16(m->mem, ds, 0xC0D2) << 5), (int32_t)((uint32_t)rd16(m->mem, ds, 0xC0E4) << 5), (int16_t)rd16(m->mem, ds, 0xC62E), none, 0, (unsigned)zoom, &px, &py, NULL);
    if (fine) { fx = px - 0.5; fy = py - 0.5; }
    const int centre = (int16_t)rd16(m->mem, ds, 0x8602);      /* the models are drawn about this column, 159; the game's dots and the HUD about 160. An aircraft's dot glides onto its model; this one stands there (R185) */
    if (centre > 150 && centre < 170) fx += centre - 160;
    place_note('w', 0, fx, fy, w);
    g_collector.overlay_rect(g_collector.user, fx - w / 2, fy - w / 2, w, w, 0xFF00u, 0, -(int)(depth < 1.0 ? 1.0 : depth));   /* at its true depth: the original draws the wreck as a depth-tested model */   /* palette index 0: the wreck's pixels in the original are black */ }
}


/* The gun tracer (the display pass, section 2, matched.c 68428): its tail is projected by the call returning to A203 and its head, half a velocity step ahead, by the call returning to
 * A236; the game draws the line (114A:0006, clipped to the 320 x 91 view) only when BOTH ends are on the screen: "the gun's reach is the window". A tracer with an end off the 320 screen
 * but both ends in front of the eye is drawn here by the part of the line outside x 0..319, in the pen the game would use: 0Dh for the player's slots (index below [B198]), 29h for an
 * enemy's (A24E..A251; the slot is the caller's local at bp - 24h). The hit tests are the game's own and stay: a tracer in a margin cannot hit, as in the original. */
static F117_TLS struct { int front, on; double x, y; } g_tail;

static int tracer_precise(void)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("F117_WIDE_TRACER_PRECISE"); on = !(e && atoi(e) == 0); }
    return on;
}

/* B5DC's outside-camera origin in scene units, before it rounds the offsets,
 * matrix products and divisions to whole units. Use the same unwidened matrix
 * and row 64h for the fine extension into the margins. */
static void wide_tracer_line(machine_t *m, uint16_t ds, uint16_t ss, double hx, double hy)
{
    if (!g_collector.overlay_line || !g_tail.front) return;
    const int slot = (int16_t)rd16(m->mem, ss, (uint16_t)(m->cpu.r[R_BP] - 0x24)), players = (int16_t)rd16(m->mem, ds, 0xB198);
    const unsigned colour = 0xFF00u | (slot < players ? 0x0Du : 0x29u);
    const double x0 = g_tail.x, y0 = g_tail.y, x1 = hx, y1 = hy;
    if (x0 == x1 && y0 == y1) return;
    {   static int tlog = -1;                       /* F117_WIDE_DOTS_LOG=1: each tracer drawn in a margin */
        if (tlog < 0) tlog = getenv("F117_WIDE_DOTS_LOG") != NULL;
        if (tlog) fprintf(stderr, "[wide-tracer] clock %llu slot %d (%d player slots) from %.1f,%.1f to %.1f,%.1f pen %02X\n", (unsigned long long)m->cpu.icount, slot, players, x0, y0, x1, y1, colour & 255);
    }
    /* the part with x < 0 and the part with x >= 320, by the line's parameter */
    const double lim[2] = { 0.0, 320.0 };
    for (int side = 0; side < 2; side++) {
        double t0 = 0.0, t1 = 1.0;
        const double dx = x1 - x0;
        if (dx == 0.0) { if (side == 0 ? x0 >= lim[0] : x0 < lim[1]) continue; }
        else {
            const double tc = (lim[side] - x0) / dx;                 /* where the line crosses the edge */
            if ((side == 0) == (dx > 0.0)) { if (tc < t1) t1 = tc; } else { if (tc > t0) t0 = tc; }   /* x < 0 is the early part if the line runs right, the late part if left */
        }
        if (t1 <= t0) continue;
        g_collector.overlay_line(g_collector.user, x0 + dx * t0, y0 + (y1 - y0) * t0, x0 + dx * t1, y0 + (y1 - y0) * t1, colour);
    }
}

static F117_TLS struct { int i, range; machine_t *m; int16_t pt[3]; unsigned colour; double tx, ty, tw; } g_air_late[64];   /* tw > 0: glide the dot that far onto (tx, ty) (R102) */
static F117_TLS double g_glide_tx, g_glide_ty, g_glide_tw;
static F117_TLS unsigned g_glide_n[64]; static F117_TLS uint64_t g_glide_last[64];   /* i < 0: a projectile dot, slot -1 - i, at pt (x, y, alt) */
static F117_TLS int g_air_nlate;

/* B5DC subtracts positions as 16-bit map units. Wrap the same range
 * in scene units so the low five fractional bits survive. */
static double weapon_box_map_offset(uint32_t delta)
{
    const uint32_t half_turn = 0x8000u * 32u;
    return ((int32_t)((delta + half_turn) & (2u * half_turn - 1u)) - (int32_t)half_turn) / 32.0;
}

/* A point in scene units (1/32 map unit; X, Y 32-bit, Z the height word) to fine game-screen coordinates, as BB0D places a model: relative to the view
 * origin x [BA3C/BA3E], y 0x00100000 - [C056/C058], height [2DF4], through the picture's view matrix 7B28 (as the far dots), no integer divisions,
 * halved on the zoomed view. Returns 1 with *fx, *fy when the point is in front of the eye. (The flat-overlay audit, 27 Nov: the weapon box, tracers.) */
static F117_TLS struct { double part[3]; int wrap; } g_fine_point;      /* the point's own part of a unit (fine_screen_point_at), and whether the offsets wrap as B5DC's do (the weapon box, R83) */
/* The view's own matrix [7B28], kept as its picture begins (remaster_live.c, the routine at 1450h). The far dots wait for the first deferred model or the HUD pass
 * (rerun_flush_overlays); when the view has no deferred model, the next one belongs to the right display's camera, whose matrix is in [7B28] by then, and every distant
 * aircraft and weapon stood where that camera would show it (R162, 30 Dec: a missile's dot 47 old pixels above the missile). */
static F117_TLS struct { const machine_t *m; int16_t w[9]; } g_main_view;
void rerun_main_view(const machine_t *m)
{
    const uint16_t ds = m->cpu.seg[S_DS];
    g_main_view.m = m;
    for (unsigned k = 0; k < 9; k++) g_main_view.w[k] = (int16_t)rd16(m->mem, ds, (uint16_t)(0x7B28 + 2 * k));
}
static F117_TLS const int16_t *g_fine_view;                          /* not NULL: this matrix, for the far dots */
static F117_TLS double g_fine_z;   /* the last fine_screen_point's view-space depth (the units of the game's own z', [DEBE] = z' >> 3) */
static int fine_screen_point_camera(const machine_t *m, uint16_t ds, int32_t X, int32_t Y, int Z, unsigned zoom,
                                    const int16_t camera[9], double *fx, double *fy, double v_out[3])
{
    /* The eye: the aircraft ([BA3C], [C056], [2DF4]) in the cockpit views, in the outside views ([C0A6] bit 7) the camera ([B2B4], [B77E], [B788]): the game's
     * B5DC takes the aircraft's offset less the camera's own (matched.c, vgame_camera_effect_point), which leaves the camera as the origin (18 Dec: one helper
     * for every view; the outside tracer had its own projection with another matrix and pixel rule) */
    uint32_t ox, oy; uint16_t eye_h;
    if (camera) { ox = (uint32_t)rd16(m->mem, ds, 0xBA3C) | (uint32_t)rd16(m->mem, ds, 0xBA3E) << 16; oy = (uint32_t)rd16(m->mem, ds, 0xC056) | (uint32_t)rd16(m->mem, ds, 0xC058) << 16; eye_h = rd16(m->mem, ds, 0x2DF4); }
    else view_eye(m, ds, &ox, &oy, &eye_h);
    const double none[3] = { 0, 0, 0 }, *part = !camera && m == &g_copy ? g_eye_frac : none;      /* R152: the copy's camera, exactly */
    const double *own = g_fine_point.part;
    const uint32_t ex = ox - (uint32_t)X, ey = (uint32_t)Y + oy - 0x00100000u;
    const double v[3] = { (g_fine_point.wrap ? weapon_box_map_offset(ex) : (double)(int32_t)ex / 32.0) + (part[0] - own[0]) / 32.0, ((double)(int16_t)((uint16_t)Z - eye_h) - part[2] + own[2]) / 32.0,
                          (g_fine_point.wrap ? weapon_box_map_offset(ey) : (double)(int32_t)ey / 32.0) - (part[1] - own[1]) / 32.0 };
    if (v_out) { v_out[0] = v[0]; v_out[1] = v[1]; v_out[2] = v[2]; }
    double comp[3];
    for (int a = 0; a < 3; a++) {
        comp[a] = 0;
        for (int c = 0; c < 3; c++) {
            const double w = camera ? camera[3 * c + a] : g_fine_view ? g_fine_view[3 * c + a] : (int16_t)rd16(m->mem, ds, (uint16_t)(0x7B28 + 2 * (3 * c + a)));
            comp[a] += 2.0 * w * (a == 1 ? 4.0 / 3.0 : 1.0) * (c == 0 ? 1.0 : -1.0) * v[c] / 16384.0;
        }
    }
    /* No halving here for the compact cockpit ([294B]): the scene matrix 7B28 already holds it (vgame_model_matrix doubles its column 2; renderer-motion-audit.md),
     * as does a saved scene camera. The effect path halved again until 18 Dec, which put the cockpit's precise tracers at half their offset from the centre in the
     * compact cockpit (found by F117_FINE_CHECK: exact 4.9 px right of the centre where B5DC put 9). */
    (void)zoom;
    g_fine_z = comp[2];
    if (!(comp[2] < 0.0)) return 0;
    *fx = comp[0] * 256.0 / comp[2] + 160.0;
    *fy = comp[1] * 256.0 / comp[2] * 0.75 + (zoom ? 0x3C : 0x34);   /* the HUD's rows (hud_state.c); effects add B5DC's cockpit-off row (effect_row_offset) */
    return 1;
}
/* R102 (11 Dec): the precise tracer and weapon box took the exact point plus half a game pixel, the centre of a whole pixel; but their lines are scene lines
 * projected as a model's vertices are (remaster_live_overlay_line; remaster_project: 256 v / z + 160, no half pixel), so they sat half a game pixel right of and
 * below the missile they mark (4.5 screen pixels at 4K), as the far dots did. The game's own box at the truncated pixel averages the exact point too.
 * F117_FINE_HALF_PIXEL=0 puts the half pixel back for those effects. */
static double fine_half_pixel(void)
{
    static int on = -1; if (on < 0) { const char *e = getenv("F117_FINE_HALF_PIXEL"); on = !(e && atoi(e) == 0); }
    return on ? 0.5 : 0.0;
}
/* B5DC's row for an effect: 3Ch / 34h ([294B] set / clear) with the cockpit shown ([368C]), as the helper gives it, 64h with the cockpit off (a look view, an
 * outside view: matched.c vgame_camera_effect_point). The HUD's own markers keep 34h / 3Ch. */
static double effect_row_offset(const machine_t *m, uint16_t ds, unsigned zoom)
{
    return rd16(m->mem, ds, 0x368C) == 0 ? (double)(0x64 - (zoom ? 0x3C : 0x34)) : 0.0;
}
static int fine_screen_point(const machine_t *m, uint16_t ds, int32_t X, int32_t Y, int Z, unsigned zoom, double *fx, double *fy, double v_out[3])
{
    if (!fine_screen_point_camera(m, ds, X, Y, Z, zoom, NULL, fx, fy, v_out)) return 0;
    *fy += effect_row_offset(m, ds, zoom);
    /* Preserve the old effect callers' pixel-centred convention. Projected
     * HUD strokes consume the continuous camera point directly. */
    *fx += 0.5;
    *fy += 0.5;
    return 1;
}

/* The same for a point that has a part of a unit of its own, as a moving thing has between two steps. */
static int fine_screen_point_at(const machine_t *m, uint16_t ds, int32_t X, int32_t Y, int Z, const double part[3], int wrap, unsigned zoom, double *fx, double *fy, double v_out[3])
{
    memcpy(g_fine_point.part, part, sizeof g_fine_point.part); g_fine_point.wrap = wrap;
    const int front = fine_screen_point(m, ds, X, Y, Z, zoom, fx, fy, v_out);
    memset(&g_fine_point, 0, sizeof g_fine_point);
    return front;
}
/* F117_SCENE_MOTION_LOG: where an overlay's middle is drawn: s smoke, S far smoke, e the blast, w the wreck's dot, t and h a tracer's ends, b the weapon's box, a an aircraft's dot, p a weapon's */
static void place_note(char what, unsigned id, double x, double y, double size)
{
    if (g_collector.place) g_collector.place(g_collector.user, what, id, x, y, size);
}

/* Move a B5DC call's point (x, y, alt words at SP+2/4/6) 64 units behind the eye, so the game reports it off and draws nothing for it (render copy only). */
static void point_behind_eye(machine_t *m, uint16_t ds, uint16_t ss, uint16_t sp)
{
    const double wx = (int16_t)rd16(m->mem, ds, 0xB082 + 4), wa = (int16_t)rd16(m->mem, ds, 0xB088 + 4), wy = (int16_t)rd16(m->mem, ds, 0xB08E + 4);
    const double l = sqrt(wx * wx + wa * wa + wy * wy);
    if (l <= 0.0) return;
    const int ox = (int)lround(64.0 * wx / l), oy = (int)lround(64.0 * wy / l), oa = (int)lround(64.0 * wa / l);
    int cx, cy, ca; view_camera_offset(m, ds, &cx, &cy, &ca);   /* the outside camera's own offset, as B5DC subtracts it */
    wr16(m->mem, ss, (uint16_t)(sp + 2), (uint16_t)(rd16(m->mem, ds, 0xC0D0) - (uint16_t)cx - (uint16_t)ox));
    wr16(m->mem, ss, (uint16_t)(sp + 4), (uint16_t)(rd16(m->mem, ds, 0xC0DE) + (uint16_t)cy + (uint16_t)oy));
    wr16(m->mem, ss, (uint16_t)(sp + 6), (uint16_t)(rd16(m->mem, ds, 0x2DF4) + (uint16_t)((ca + oa) * 32)));
}

static F117_TLS struct { int valid; double x, y, z; } g_tracer_tail;
/* R174 (owner, 31 Dec 2026: "The size of the tracers needs to make logical sense regardless of if it's the players fire, the enemies nearby, or enemies far away"): a round's streak, from its head to
 * its tail. The original draws every streak one pixel thick, near or far: it had nothing thinner. So a round 2.7 km away looked as big as one that leaves the gun, and a burst became a blob. Here
 * every round has one real thickness, a game pixel seen from NEAR map units (15.6 m each; yours are drawn from 7 to 172 of them, the enemy's come from up to 330), and distance does the rest, down
 * to one screen pixel. The streak is as long as a field, so its far end is thinner than its near end: along the screen the thickness runs in a straight line (it goes as 1 / depth, as the
 * position does), drawn as a few pieces. d0 and d1: the two ends' distances ahead, in map units. It follows Far light size (remaster_far_width). F117_TRACER_SIZE=NEAR tries others; 0: off. */
static void tracer_draw(double x0, double y0, double d0, double x1, double y1, double d1, unsigned colour)
{
    static double whole = -1.0;
    if (whole < 0.0) {
        const char *e = getenv("F117_TRACER_SIZE");
        const double w = e ? atof(e) : 16.0;
        whole = w > 0.0 ? w : 0.0;
    }
    const double w0 = remaster_round_width(d0, whole), w1 = remaster_round_width(d1, whole);
    int n = 1 + (int)(fabs(w1 - w0) * 8.0 / REMASTER_THICK_ONE);      /* a piece for every eighth of a pixel */
    if (n > 24) n = 24;
    for (int k = 0; k < n; k++) {
        const double a = (double)k / n, b = (double)(k + 1) / n;
        const unsigned w = (unsigned)(w0 + (w1 - w0) * (a + b) * 0.5 + 0.5);
        g_collector.overlay_line(g_collector.user, x0 + (x1 - x0) * a, y0 + (y1 - y0) * a, x0 + (x1 - x0) * b, y0 + (y1 - y0) * b, colour | w << 17);
    }
}

/* R61 diagnostic: connect each projected HUD point to the original line
 * records and their guest call frames, without changing the copy or adding
 * execution hooks. A line is labelled with the latest projection, not assumed
 * to belong to it: the return chain distinguishes the marker's geometry from
 * fixed HUD lines drawn later in the pass. */
typedef struct {
    const machine_t *machine, *view_machine;
    unsigned caller, target_key;
    int32_t world[3];
    int front, have_view;
    double x, y;
    int16_t camera[9];
} marker_projection;
static F117_TLS marker_projection g_marker_audit, g_marker_live;
static const machine_t *rerun_marker_copy_machine(void) { return g_marker_audit.machine; }
static int marker_audit_on(void)
{
    static int on = -1;
    if (on < 0) on = getenv("F117_MARKER_AUDIT") != NULL;
    return on;
}
static int marker_caller(unsigned ret)
{
    switch (ret) {
    case 0xA335: case 0xA4BE: case 0xA4ED: case 0xA9DD: case 0xAADF:
    case 0xAD26: case 0xADDF: case 0xAE8D: case 0xAFE9: case 0xB00B:
        return 1;
    default: return 0;
    }
}
int rerun_hud_markers_precise(void)
{
    static int on = -1;
    if (on < 0) {
        const char *dots = getenv("F117_WIDE_DOTS");
        const char *hm = getenv("F117_HUD_MARKERS_PRECISE");
        on = !(hm && atoi(hm) == 0) && !getenv("F117_WIDE_NO_AIR") && !(dots && dots[0] == '0');
    }
    return on;
}
unsigned rerun_hud_line_source(const machine_t *m, int raw[4], unsigned *clipret)
{
    *clipret = 0;
    memset(raw, 0, 4 * sizeof *raw);
    if (!m) return 0;
    const uint16_t ss = m->cpu.seg[S_SS];
    const uint16_t sp = m->cpu.r[R_SP];
    /* The graphics library uses BP as scratch, so it is not a frame-chain
     * pointer here. Locate 881F's far return (8868 and the VGAME segment).
     * Its nine arguments, six local bytes and saved BP precede the near
     * return and original four endpoints. Bound the read to 128 stack bytes. */
    for (unsigned hook = 0; hook < m->exec_hook_n; hook++) {
        if (m->exec_hook[hook].ip != 0x1450) continue;
        const uint16_t cs = m->exec_hook[hook].cs;
        for (unsigned off = 0; off + 42 <= 128; off += 2) {
            const uint16_t at = (uint16_t)(sp + off);
            if (rd16(m->mem, ss, at) != 0x8868 || rd16(m->mem, ss, (uint16_t)(at + 2)) != cs) continue;
            const unsigned left = rd16(m->mem, ss, (uint16_t)(at + 22));
            const unsigned right = rd16(m->mem, ss, (uint16_t)(at + 24));
            const unsigned top = rd16(m->mem, ss, (uint16_t)(at + 26));
            if (!((left == 48 && right == 271 && top == 15) ||
                  (left == 99 && right == 220 && top == 30))) continue;
            if (rd16(m->mem, ss, (uint16_t)(at + 18)) != 90 || rd16(m->mem, ss, (uint16_t)(at + 20)) != 0) continue;
            *clipret = rd16(m->mem, ss, (uint16_t)(at + 30));
            for (unsigned k = 0; k < 4; k++) raw[k] = (int16_t)rd16(m->mem, ss, (uint16_t)(at + 32 + 2 * k));
            switch (*clipret) {
            case 0xB0E4: case 0xB100: case 0xB11C: case 0xB138:
                switch (rd16(m->mem, ss, (uint16_t)(at + 40))) {
                case 0xA4CB: return 0xA4BE;
                case 0xAF7A: return 0xAE8D;
                case 0xAFF6: return 0xAFE9;
                default: return 0;
                }
            case 0xB1D6: case 0xB1E8: case 0xB1FA: case 0xB228: case 0xB239:
            case 0xB249: case 0xB259: case 0xB267: case 0xB277: {
                const uint16_t bp = rd16(m->mem, ss, (uint16_t)(at + 28));
                switch (rd16(m->mem, ss, (uint16_t)(bp + 2))) {
                case 0xA481: return 0xA335;
                case 0xA9F4: return 0xA9DD;
                case 0xAB7A: return 0xAADF;
                case 0xAE22: return 0xADDF;
                case 0xB535: {
                    const uint16_t label_bp = rd16(m->mem, ss, bp);
                    switch (rd16(m->mem, ss, (uint16_t)(label_bp + 2))) {
                    case 0xA510: return 0xA4ED;
                    case 0xAD47: return 0xAD26;
                    case 0xB024: return 0xB00B;
                    default: return 0;
                    }
                }
                default: return 0; /* weapon-in-flight box has its own switch */
                }
            }
            default: return 0; /* fixed bracket and bottom-edge fallback */
            }
        }
        break;
    }
    return 0;
}
static void marker_view_capture(marker_projection *p, const machine_t *m)
{
    const uint16_t ds = m->cpu.seg[S_DS];
    const uint16_t view = rd16(m->mem, m->cpu.seg[S_SS], (uint16_t)(m->cpu.r[R_SP] + 2));
    /* BCEF has its own sky pass. Its view block is [4070], as the scene
     * collector distinguishes it; it must not replace the forward camera. */
    if (view && view == rd16(m->mem, ds, 0x4070)) return;
    p->view_machine = m;
    p->have_view = rd16(m->mem, ds, 0xC0A6) == 0;
    for (unsigned k = 0; k < 9; k++) p->camera[k] = (int16_t)rd16(m->mem, ds, (uint16_t)(0x7B28 + 2 * k));
}
void rerun_hud_marker_view(const machine_t *m)
{
    marker_view_capture(&g_marker_live, m);
}
/* ---- the bomb aiming symbols (R155: 9EFA, section 10) ----
 * Where a free-fall bomb would hit, the game works out in whole numbers: the angle of its fall (B96C), 32 times its sine in whole steps plus one (SI at the call), the
 * distance ahead and the point itself in whole map units. From one picture to the next that moves the mark by whole old pixels. Here is the same formula without the
 * rounding, except for the sine's whole steps: they move the mark by up to an eighth of the distance, the pilot aims by it, and so it stays where the game has it. The
 * point 128 units ahead of a target, where the diamond stands (B0C2, from A4BE, AE8D and AFE9), was rounded the same way. Both in map units, y as the call passes it. */
static F117_TLS struct { int valid; double x, y; } g_impact;
static int bomb_aim_point(const machine_t *m, uint16_t ds, unsigned ret, uint16_t x, uint16_t y, double *ex, double *ey)
{
    const double h = camera_turn(rd16(m->mem, ds, 0x2DEE));
    if (ret == 0xADDF) {
        g_impact.valid = 0;
        const double alt = (int16_t)rd16(m->mem, ds, 0x2DF4), pitch = fabs((double)(int16_t)rd16(m->mem, ds, 0x2DF0));
        const int sine = (int16_t)m->cpu.r[R_SI];
        if (alt < 0 || sine <= 0) return 0;
        const double rel = camera_turn((16384.0 - pitch) * 4096.0 / (alt + 4096.0) - 16384.0), fall = alt * cos(rel) / sine;
        double own[3];
        camera_own(m, ds, own);
        *ex = own[0] / 32.0 + sin(h) * fall; *ey = own[1] / 32.0 - cos(h) * fall;
    } else {
        const int unit = (int16_t)rd16(m->mem, ds, 0x3D94);
        if (unit < 0) return 0;
        const uint16_t at = (uint16_t)(0xB2D0 + 16 * unit);
        *ex = rd16(m->mem, ds, at) + 128.0 * sin(h); *ey = rd16(m->mem, ds, (uint16_t)(at + 2)) - 128.0 * cos(h);
    }
    const double dx = fabs(*ex - (int16_t)x), dy = fabs(*ey - (int16_t)y), most = ret == 0xADDF ? 64.0 : 2.5;      /* the mark's own is reckoned from the jet's place at the step */
    if (getenv("F117_GLIDE_LOG")) fprintf(stderr, "[glide] %s %d %d exactly %.2f %.2f\n", ret == 0xADDF ? "bomb mark" : "point ahead", (int16_t)x, (int16_t)y, *ex, *ey);
    if (dx > most || dy > most) return 0;                            /* not the point it was taken for: the game's */
    if (ret == 0xADDF) { g_impact.valid = 1; g_impact.x = *ex; g_impact.y = *ey; }
    return 1;
}
static double hud_path_row(const machine_t *m, uint16_t ds)          /* the flight path marker's row (7BD8), unrounded */
{
    return (m->mem[(((uint32_t)ds << 4) + 0x294B) & 0xFFFFF] ? 0x3C : 0x34) + (int16_t)rd16(m->mem, ds, 0x98F6) / 64.0;
}
static void glide_bomb_line(const machine_t *m, uint16_t ds, uint16_t ss, uint16_t sp)      /* AE3D: from the flight path marker to the bomb's mark, or to the window's lower edge */
{
    const marker_projection *p = &g_marker_audit;
    const int gx = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 36)), gy = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 38));
    const double row = hud_path_row(m, ds);
    double x = gx, y = gy;
    int box = 0;
    if (p->machine == m && p->caller == 0xADDF && p->front && fabs(p->x - gx) < 64.0 && fabs(p->y - gy) < 64.0) { x = p->x - 0.5; y = p->y - 0.5; box = 1; }   /* a box's lines have their own half pixel */
    else if (gy == 0x5A) x = 160.0 + sin(camera_turn(rd16(m->mem, ds, 0x2DF2))) * (90.0 - row) * 4.0 / 3.0;
    if (fabs(x - gx) > 64.0) return;
    int32_t v[GLIDE_WORDS] = { GLIDE_LINE, 160 * 256, (int32_t)lround(row * 256.0), (int32_t)lround(x * 256.0), (int32_t)lround(y * 256.0),
                               (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 12)), (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 14)), (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 16)),
                               (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 18)), box, gx, gy };
    append(GLIDE_RECORD, m->cpu.icount, v, GLIDE_WORDS);
    if (getenv("F117_GLIDE_LOG")) fprintf(stderr, "[glide] bomb line to %d %d exactly %.2f %.2f\n", gx, gy, x, y);
}
static void glide_bomb_bracket(const machine_t *m, uint16_t ds, int k)      /* AF40, AF54, AF6F: the bracket's left, right and upper line; half its width is an eighth of the distance */
{
    const int unit = (int16_t)rd16(m->mem, ds, 0x3D94), half = (int16_t)rd16(m->mem, ds, 0xDEBE);
    if (unit < 0) return;
    const uint16_t at = (uint16_t)(0xB2D0 + 16 * unit);
    const double tx = rd16(m->mem, ds, at), ty = rd16(m->mem, ds, (uint16_t)(at + 2)), most = m->mem[(((uint32_t)ds << 4) + 0x294B) & 0xFFFFF] ? 0x3A : 0x40;
    double own[3];
    camera_own(m, ds, own);
    double w = (g_impact.valid ? camera_dist(g_impact.x - tx, g_impact.y - ty) : camera_dist(own[0] / 32.0 - tx, own[1] / 32.0 - ty)) / 8.0;      /* a free-fall bomb's mark, or the jet */
    if (w > most) w = most;
    if (fabs(w - half) > 4.0) return;
    if (k == 0 && getenv("F117_GLIDE_LOG")) fprintf(stderr, "[glide] bracket %d exactly %.2f\n", half, w);
    if (k == 0) glide_line(m->cpu.icount, 159.0 - w, 33.0, 159.0 - w, 30.0, 0, 319, 0, 199);
    else if (k == 1) glide_line(m->cpu.icount, 160.0 + w, 33.0, 160.0 + w, 30.0, 0, 319, 0, 199);
    else glide_line(m->cpu.icount, 159.0 - w, 30.0, 160.0 + w, 30.0, 0, 319, 0, 199);
}
static void marker_projection_capture(marker_projection *p, const machine_t *m, unsigned ret)
{
    p->machine = m; p->caller = marker_caller(ret) ? ret : 0; p->x = p->y = 0.0; p->front = 0;
    p->target_key = 0;
    if (!p->caller) return;
    const uint16_t ds = m->cpu.seg[S_DS], ss = m->cpu.seg[S_SS], sp = m->cpu.r[R_SP];
    const uint16_t x = rd16(m->mem, ss, (uint16_t)(sp + 2)), y = rd16(m->mem, ss, (uint16_t)(sp + 4));
    const int16_t z = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 6));
    const unsigned zoom = m->mem[(((uint32_t)ds << 4) + 0x294B) & 0xFFFFF];
    int32_t world_x = (int32_t)((uint32_t)x << 5), world_y = (int32_t)((uint32_t)y << 5);
    if (ret == 0xAADF || ret == 0xAD26) {
        /* The lock gets its index from AIR_TARGET and the ring from
         * ~DETECTOR. BB0D places the air model using the motion longs.
         * Check that this is the unit whose coarse point was passed. */
        const unsigned unit = ret == 0xAADF ? rd16(m->mem, ds, 0x3D92)
                                            : (uint16_t)~rd16(m->mem, ds, 0xC0AA);
        if (unit < 64 && unit < rd16(m->mem, ds, 0xDEFC)) {
            p->target_key = unit + 1;
            const uint16_t at = (uint16_t)(0xC16A + 0x24 * unit);
            const uint32_t ux = rd32(m->mem, ds, (uint16_t)(at + 8));
            const uint32_t uy = rd32(m->mem, ds, (uint16_t)(at + 12));
            if ((uint16_t)(ux >> 5) == x && (uint16_t)(uy >> 5) == y &&
                (int16_t)rd16(m->mem, ds, (uint16_t)(at + 6)) == z) {
                world_x = (int32_t)ux;
                world_y = (int32_t)uy;
            }
        }
    }
    if ((ret == 0xADDF || ret == 0xAE8D || ret == 0xAFE9 || ret == 0xA4BE) && m == &g_copy && glide_on()) {
        double ex, ey;
        if (bomb_aim_point(m, ds, ret, x, y, &ex, &ey)) { world_x = (int32_t)lround(ex * 32.0); world_y = (int32_t)lround(ey * 32.0); }
    }
    /* Each caller keeps its own target namespace. The beacon ring uses
     * the frame's active objective, which may differ from GROUND_TARGET. */
    int16_t ground_target = -1;
    switch (ret) {
    case 0xA335: case 0xA4BE: case 0xA9DD: case 0xAE8D: case 0xAFE9:
        ground_target = (int16_t)rd16(m->mem, ds, 0x3D94);
        break;
    case 0xA4ED:
        ground_target = (int16_t)rd16(m->mem, ds, 0xC0AA);
        break;
    case 0xB00B:
        ground_target = (int16_t)rd16(m->mem, ss, (uint16_t)(m->cpu.r[R_BP] - 0x26));
        break;
    }
    if (ground_target >= 0) p->target_key = (unsigned)ground_target + 1;
    p->world[0] = world_x;
    p->world[1] = world_y;
    p->world[2] = z;
    if (p->have_view && p->view_machine == m && rd16(m->mem, ds, 0xC0A6) == 0)
        p->front = fine_screen_point_camera(m, ds, world_x, world_y, z, zoom, p->camera, &p->x, &p->y, NULL);
}
/* The name of a marked place (B575, a text centred under the point [4A10], [4A18]) stands where its box does: the box's own fractional point, as its lines carry
 * it. The game's whole point goes with the record, so that the picture can take the box's final place when it has drawn that box (hud_overlay.c). */
static void glide_label(const machine_t *m, int tx, int ty)
{
    const marker_projection *p = &g_marker_audit;
    if (p->machine != m || !p->caller || !p->front || !isfinite(p->x) || !isfinite(p->y)) return;
    const double dx = p->x - tx, dy = p->y - ty;                     /* in a fast roll many pixels: the game projects with the step's own attitude, the box with the picture's */
    if (fabs(dx) > 64.0 || fabs(dy) > 64.0) return;
    const int32_t v[GLIDE_WORDS] = { GLIDE_TEXT, (int32_t)lround(dx * 256.0), (int32_t)lround(dy * 256.0), 0, 0, 0, 0, 0, 0, 1, tx, ty };
    append(GLIDE_RECORD, m->cpu.icount, v, GLIDE_WORDS);
    if (getenv("F117_GLIDE_LOG")) fprintf(stderr, "[glide] label at %d %d exactly %.2f %.2f\n", tx, ty, p->x, p->y);
}
void rerun_hud_marker_project(const machine_t *m)
{
    marker_projection_capture(&g_marker_live, m, rd16(m->mem, m->cpu.seg[S_SS], m->cpu.r[R_SP]));
}
int rerun_hud_marker_record(const machine_t *m, const int32_t line[7], int32_t out[INTERP_MARKER_WORDS])
{
    if (!m) return 0;
    const marker_projection *p = m == g_marker_live.machine ? &g_marker_live : &g_marker_audit;
    if (p->machine != m || !p->caller || !p->front) return 0;
    int raw[4]; unsigned clipret;
    const unsigned source = rerun_hud_line_source(m, raw, &clipret);
    if (!source || source != p->caller) return 0;
    const uint16_t ds = m->cpu.seg[S_DS];
    memcpy(out, line, 7 * sizeof *out); out[7] = (int32_t)source;
    const int front = p->front && isfinite(p->x) && isfinite(p->y) && fabs(p->x) < 32760 && fabs(p->y) < 32760;
    out[8] = front ? (int32_t)llround(p->x * 65536.0) : 0;
    out[9] = front ? (int32_t)llround(p->y * 65536.0) : 0;
    out[10] = (int16_t)rd16(m->mem, ds, 0x4A10); out[11] = (int16_t)rd16(m->mem, ds, 0x4A18);
    for (int k = 0; k < 4; k++) out[12 + k] = raw[k];
    out[16] = (m->mem[(((uint32_t)ds << 4) + 0x294B) & 0xFFFFF] != 0) |
              (front ? 2 : 0) | (int32_t)(p->target_key << 2);
    memcpy(out + INTERP_MARKER_WORLD, p->world, sizeof p->world);
    if (m == &g_copy) marker_growth(m, ds, source, clipret, raw, out + INTERP_MARKER_GROWTH);
    else memset(out + INTERP_MARKER_GROWTH, 0, 4 * sizeof *out);
    return 1;
}
static unsigned marker_audit_prim(uint64_t icount, char kind, const int32_t *v, int n)
{
    if (!marker_audit_on() || kind != 'N' || n < 7 || !g_marker_audit.caller || !g_marker_audit.machine) return 0;
    const machine_t *m = g_marker_audit.machine;
    const uint16_t ds = m->cpu.seg[S_DS];
    int raw[4]; unsigned clipret;
    const unsigned source = rerun_hud_line_source(m, raw, &clipret);
    fprintf(stderr, "[marker-line] clock %llu latest %04X game %d %d line %d %d %d %d origin %d clipret %04X raw %d %d %d %d source %04X\n",
            (unsigned long long)icount, g_marker_audit.caller,
            (int16_t)rd16(m->mem, ds, 0x4A10), (int16_t)rd16(m->mem, ds, 0x4A18),
            (int)v[0], (int)v[1], (int)v[2], (int)v[3], (int)v[6], clipret, raw[0], raw[1], raw[2], raw[3], source);
    return 0;
}

static void wide_dot_at_entry(machine_t *m, uint16_t ds, uint16_t ss, uint16_t sp, uint16_t ret)
{
    static int log = -1;
    if (log < 0) { const char *e = getenv("F117_WIDE_DOTS_LOG"); log = e ? (e[0] == '2' ? 2 : 1) : 0; }
    const unsigned view = m->mem[(((uint32_t)ds << 4) + 0xC0A6) & 0xFFFFF], zoom = m->mem[(((uint32_t)ds << 4) + 0x294B) & 0xFFFFF];
    {   /* F117_FINE_CHECK=1 (diagnostic): for each effect call (tracers A203/A236, the blast 9A04, puffs A298), the exact helper against B5DC's own integer arithmetic
         * (air_vector, the matrix at B082 this call sees, air_fixmul; the model proved on 45,500 calls, wide-margin-audit.md), both from B5DC's whole-unit offsets, so the
         * check tests the helper's rules (matrix, view, [294B] halving, [368C] row) and not the exact eye, which differs from whole units by design. The game truncates,
         * so the exact point should lie within about a pixel of its pixel. Counts cockpit and outside views apart. */
        static int chk = -1; static F117_TLS unsigned long long n[2], far1[2]; static F117_TLS double worst[2];
        if (chk < 0) chk = getenv("F117_FINE_CHECK") != NULL;
        if (chk && (ret == 0xA203 || ret == 0xA236 || ret == 0x9A04 || ret == 0xA298 || ret == 0x9F49)) {   /* 9F49: the weapon box, a check of its own projection rule */
            const int16_t x = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 2)), y = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 4)), alt = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 6));
            int16_t v[3]; air_vector(m, ds, x, y, alt, v);
            int32_t comp[3];
            for (int a = 0; a < 3; a++) { comp[a] = 0; for (int c = 0; c < 3; c++) comp[a] += air_fixmul((int16_t)rd16(m->mem, ds, (uint16_t)(0xB082 + 6 * c + 2 * a)), v[c]); }
            if (zoom) { comp[0] >>= 1; comp[1] >>= 1; }
            uint32_t ex, ey; uint16_t eh; view_eye(m, ds, &ex, &ey, &eh);
            double fx, fy;
            const int ok = fine_screen_point_camera(m, ds, (int32_t)(ex - (uint32_t)(v[0] * 32)), (int32_t)((uint32_t)(v[2] * 32) - ey + 0x00100000u), (int)(uint16_t)(eh + v[1] * 32),
                                                    zoom, NULL, &fx, &fy, NULL);
            fy += effect_row_offset(m, ds, zoom);
            const int64_t gx_ = comp[2] < 0 ? ((int64_t)comp[0] * 256) / comp[2] + 0xA0 : 0;
            if (comp[2] < -8 && ok && gx_ > -320 && gx_ < 640) {     /* on the screen or in a margin (far off it, a unit's rounding is many pixels) */                                /* in front and not at the eye, where one unit is many pixels */
                const int rows = rd16(m->mem, ds, 0x368C) != 0;
                const int64_t gx = ((int64_t)comp[0] * 256) / comp[2] + 0xA0;
                const int16_t q = (int16_t)(((int64_t)comp[1] * 256) / comp[2]);
                const int gy = (int16_t)(q - (int16_t)(q >> 2)) + (rows ? (zoom ? 0x3C : 0x34) : 0x64);
                const double dx = fx - (double)gx, dy = fy - (double)gy, d = fabs(dx) > fabs(dy) ? fabs(dx) : fabs(dy);
                const int o = (view & 0x80) != 0; n[o]++; if (d > 1.5) far1[o]++; if (d > worst[o]) worst[o] = d;
                static F117_TLS unsigned shown_fx;
                if (d > 1.5 && (far1[o] <= 12 || ((ret == 0x9A04 || ret == 0xA298) && ++shown_fx <= 12)))
                    fprintf(stderr, "[fine-check] %s ret %04X view %02X zoom %u cockpit %u depth %d: exact %.2f,%.2f game %lld,%d\n", o ? "outside" : "cockpit", ret, view, zoom, rows,
                            (int)-comp[2], fx, fy, (long long)gx, gy);
                if ((n[0] + n[1]) % 20 == 0) fprintf(stderr, "[fine-check] cockpit %llu calls, %llu off by more than 1.5 px, worst %.2f | outside %llu, %llu, worst %.2f\n", n[0], far1[0], worst[0], n[1], far1[1], worst[1]);
            }
        }
    }
    if (marker_audit_on() || rerun_hud_markers_precise()) {
        marker_projection_capture(&g_marker_audit, m, ret);
        if (g_marker_audit.caller && marker_audit_on()) {
            const uint16_t x = rd16(m->mem, ss, (uint16_t)(sp + 2)), y = rd16(m->mem, ss, (uint16_t)(sp + 4));
            const int16_t z = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 6));
            fprintf(stderr, "[marker-point] clock %llu caller %04X view %02X zoom %u front %d fine %.6f %.6f point %u %u %d target-key %u\n",
                    (unsigned long long)m->cpu.icount, ret, view, zoom, g_marker_audit.front,
                    g_marker_audit.x, g_marker_audit.y, x, y, z, g_marker_audit.target_key);
        }
    }
    /* F117_WIDE_BOX_PRECISE=1 (off by default; flat-overlay audit, owner 27 Nov): the weapon-in-flight box (symbology section 1, matched.c 68380: B5DC from 9F46, then
     * the marker B171 at SCREEN_X/Y, size 6, unlocked, pen 11h for slots 0-7, 0Ah for 8-11) placed from the weapon's precise position. The game's B5DC takes the altitude
     * offset in whole horizontal units ((alt - [2DF4]) >> 5) and rounds to whole pixels, while the missile's model is placed with the altitude unrounded, so close to the
     * camera the game's box lands well off the missile and jumps (the owner's SA-N-4 at 14.09-14.12 G). Here: the same offsets with the altitude unrounded, the picture's
     * own view matrix (7B28, as the far dots), no integer divisions; the box's geometry is B171's (half-width size, half-height size - size >> 2, size halved on the small
     * HUD, nothing when [368C] is 0), drawn as four lines in the game's pen, clipped to the HUD clip box of 881F ((48, 15)-(271, 90), small HUD (99, 30)-(220, 90)).
     * The game's own box is not drawn in this render copy: the call's point is moved behind the eye, so B5DC reports it off and section 1 skips the marker. */
    /* F117_WIDE_TRACER_PRECISE (on by default; flat-overlay audit, 27 Nov): gun tracers (symbology section 2, matched.c 68460): the tail is projected by B5DC
     * from 0xA200 (return A203), the head, half a velocity step ahead, from 0xA233 (return A236), and the library line joins the two whole-pixel points. Here both
     * are placed at fine precision from the same scene-unit view origin as the models, the line drawn in the tracer's pen (0Dh, the cycling colour, for the
     * player's; 29h for the enemy's), and the game's own line is skipped in this render copy by moving the head's point behind the eye (the copy's hit tests
     * after it are discarded with the copy; the live game is untouched). */
    if ((ret == 0xA203 || ret == 0xA236) && g_collector.overlay_line) {            /* every view (18 Dec): the helper's eye follows the view */
        if (tracer_precise()) {
            const int16_t x = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 2)), y = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 4)), alt = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 6));
            double fx, fy;
            const unsigned round = rd16(m->mem, ss, (uint16_t)(m->cpu.r[R_BP] - 0x24));
            static const double none[3] = { 0, 0, 0 };
            const int on = fine_screen_point_at(m, ds, (int32_t)((uint32_t)(uint16_t)x << 5), (int32_t)((uint32_t)(uint16_t)y << 5), alt, round < 20 ? g_round_part[round] : none, 0, zoom, &fx, &fy, NULL);
            fx -= fine_half_pixel(); fy -= fine_half_pixel();   /* R102: at the exact point, as the models are drawn */
            if (on) place_note(ret == 0xA203 ? 't' : 'h', round, fx, fy, -g_fine_z / 2.0);          /* its distance ahead, in map units */
            if (ret == 0xA203) { g_tracer_tail.valid = on; g_tracer_tail.x = fx; g_tracer_tail.y = fy; g_tracer_tail.z = g_fine_z; return; }
            if (on && g_tracer_tail.valid) {
                const int idx = (int16_t)rd16(m->mem, ss, (uint16_t)(m->cpu.r[R_BP] - 0x24)), players = (int16_t)rd16(m->mem, ds, 0xB198);
                const unsigned colour = 0xFF00u | (g_pictures ? idx % 5 ? 0x3Cu : 0x4Bu : idx < players ? 0x0Du : 0x29u);    /* (the Macintosh: every fifth one is red, 10:00C00) */
                tracer_draw(fx, fy, -g_fine_z / 2.0, g_tracer_tail.x, g_tracer_tail.y, -g_tracer_tail.z / 2.0, colour);      /* g_fine_z counts half units */
            }
            g_tracer_tail.valid = 0;
            point_behind_eye(m, ds, ss, sp);
            return;
        }
    }
    if (ret == 0x9F49 && !(view & 0x80) && g_collector.overlay_line && !g_pictures) {
        static int precise = -1; if (precise < 0) { const char *e = getenv("F117_WIDE_BOX_PRECISE"); precise = !(e && atoi(e) == 0); }
        const int slot = (int16_t)rd16(m->mem, ss, (uint16_t)(m->cpu.r[R_BP] - 0x24));
        if (precise && slot >= 0 && slot < 12) {
            const int16_t x = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 2)), y = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 4)), alt = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 6));
            /* In scene units (1/32 map unit), as BB0D places the missile's model: the view origin x [BA3C/BA3E], y 0x00100000 - [C056/C058] (measured 27 Nov: matches C0DE in whole units for every slot), height [2DF4];
             * the missile at its whole map unit << 5, or its exact interpolated position when the exact-projectile copy has one. Whole map units for the
             * camera (C0D0/C0DE, as B5DC uses) are up to a unit off, which at a few units' range moves the box tens of pixels (the 27 Nov sheet). */
            int32_t X = (int32_t)((uint32_t)(uint16_t)x << 5), Y = (int32_t)((uint32_t)(uint16_t)y << 5); int Z = alt;
            if (slot < RERUN_PROJECTILE_COUNT && g_proj_exact[slot].valid) { X = g_proj_exact[slot].x; Y = g_proj_exact[slot].y; Z = g_proj_exact[slot].z; }
            /* R162: with the weapon's and the eye's parts of a unit, and not halved a second time in the compact cockpit (the matrix 7B28 holds that already: the same
             * mistake as the tracers' of 18 Dec, which had been left here) */
            static const double none[3] = { 0, 0, 0 };
            const int rows = rd16(m->mem, ds, 0x368C) != 0;
            double fx, fy;
            if (fine_screen_point_at(m, ds, X, Y, Z, slot < RERUN_PROJECTILE_COUNT && g_proj_exact[slot].valid ? g_proj_exact[slot].f : none, 1, zoom, &fx, &fy, NULL) && rows) {
                fx -= fine_half_pixel(); fy -= fine_half_pixel();
                place_note('b', (unsigned)slot, fx, fy, 0.0);
                const double size = zoom ? 3.0 : 6.0, hh = zoom ? 3.0 : 5.0;
                const double cx0 = zoom ? 99.0 : 48.0, cx1 = zoom ? 221.0 : 272.0, cy0 = zoom ? 30.0 : 15.0, cy1 = 91.0;
                const double L = fx - size, R = fx + size, T = fy - hh, B = fy + hh;
                const double e[4][4] = { { L, B, L, T }, { L, B, R, B }, { R, B, R, T }, { R, T, L, T } };
                const unsigned colour = 0x10000u | 0xFF00u | (slot < 8 ? 0x11u : 0x0Au);   /* bit 16: on top of every face (remaster_live_overlay_line) */
                for (int k = 0; k < 4; k++) {          /* Liang-Barsky against the clip box */
                    double t0 = 0.0, t1 = 1.0;
                    const double dx = e[k][2] - e[k][0], dy = e[k][3] - e[k][1];
                    const double pp[4] = { -dx, dx, -dy, dy }, qq[4] = { e[k][0] - cx0, cx1 - e[k][0], e[k][1] - cy0, cy1 - e[k][1] };
                    int keep = 1;
                    for (int q = 0; q < 4 && keep; q++) {
                        if (pp[q] == 0.0) { if (qq[q] < 0.0) keep = 0; }
                        else { const double r = qq[q] / pp[q]; if (pp[q] < 0.0) { if (r > t1) keep = 0; else if (r > t0) t0 = r; } else { if (r < t0) keep = 0; else if (r < t1) t1 = r; } }
                    }
                    if (keep) g_collector.overlay_line(g_collector.user, e[k][0] + dx * t0, e[k][1] + dy * t0, e[k][0] + dx * t1, e[k][1] + dy * t1, colour);
                }
            }
            /* the game's own box off: the point 64 units behind the eye */
            const double wx = (int16_t)rd16(m->mem, ds, 0xB082 + 4), wa = (int16_t)rd16(m->mem, ds, 0xB088 + 4), wy = (int16_t)rd16(m->mem, ds, 0xB08E + 4);
            const double l = sqrt(wx * wx + wa * wa + wy * wy);
            if (l > 0.0) {
                const int ox = (int)lround(64.0 * wx / l), oy = (int)lround(64.0 * wy / l), oa = (int)lround(64.0 * wa / l);
                wr16(m->mem, ss, (uint16_t)(sp + 2), (uint16_t)(rd16(m->mem, ds, 0xC0D0) - (uint16_t)ox));
                wr16(m->mem, ss, (uint16_t)(sp + 4), (uint16_t)(rd16(m->mem, ds, 0xC0DE) + (uint16_t)oy));
                wr16(m->mem, ss, (uint16_t)(sp + 6), (uint16_t)(rd16(m->mem, ds, 0x2DF4) + (uint16_t)(oa * 32)));
            }
            return;
        }
    }
    if ((ret == 0x9A04 || ret == 0xA298) && g_collector.overlay_rect) {             /* every view (18 Dec) */
        /* A smoke puff (trail slot, SI) or the impact blast at its exact place and size for this picture, from the scene-unit
         * view origin (fine_screen_point, as the precise box), the game's own sprite then kept off (the point behind the eye: the trail loop skips the
         * puff, the blast pass skips its sprite and still counts its clock). The game's choices stand: the puff only while -256 < [DEBE] < 0 (9A0E), its
         * size camimage_scale(age, 256 / |[DEBE]|) (EE0C) and kind (age & 14) >> 1; the blast 256 / |[DEBE]| (A2A6), doubled on the ground (A2B3), phase
         * 10h - |clock| (A2C3); here [DEBE] from the fine depth, not truncated (below). */
        const int16_t x = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 2)), y = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 4)), alt = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 6));
        double fx, fy;
        static const double still[3] = { 0, 0, 0 };
        const unsigned slot = m->cpu.r[R_SI] >> 3;
        const int front = fine_screen_point_at(m, ds, (int32_t)((uint32_t)(uint16_t)x << 5), (int32_t)((uint32_t)(uint16_t)y << 5), alt,
                                               ret == 0x9A04 && slot < 16 && m == &g_copy ? g_puff_part[slot] : still, 0, zoom, &fx, &fy, NULL);
        /* fine_screen_point's depth is twice the game's z' (measured: ratio 1.9 to 2.05), and [DEBE] = z' >> 3, an arithmetic shift that rounds
         * towards minus infinity: the middle of its interval, (z' - 3.5) / 8, keeps the sizes continuous and equal to the game's on average */
        const double debe = (g_fine_z / 2.0 - 3.5) / 8.0;
        if (front && debe < 0.0) {
            if (ret == 0x9A04 && debe > -256.0) {
                const uint16_t si = m->cpu.r[R_SI];
                const int age = (int16_t)rd16(m->mem, ds, (uint16_t)(si + 0x3A0E));
                const double size = 256.0 / -debe * puff_scale(puff_age(m, ds, age)), t = size * 0.75;
                /* R113: the picture (age & 14) >> 1 holds two ages of eight frames; across them it gives way to the next one (none after the last, 7, or when
                 * the next age would wrap the picture to 0), u the frames gone of those sixteen plus the copy's part of the next */
                const unsigned kind = (unsigned)((age & 14) >> 1) & 7u, knext = (unsigned)(((age | 1) + 1) & 14) >> 1;
                const double u = age < 0 ? 0.0 : ((age & 1) + puff_part(m, ds)) / 2.0;
                const rerun_picture *o = own_picture(0x9208, kind);
                place_note('s', si, fx - 0.5, fy - 0.5, size);
                if (o) blend_sprite_fine(m, ds, fx - 0.5 + o->x * size, fy - 0.5 + o->y * size, o->dw * size, o->dh * size, kind, knext > kind ? knext : kind, u, 0x9208, 8, -(int)(-g_fine_z / 2.0 > 2147483647.0 ? 2147483647.0 : -g_fine_z / 2.0));
                else blend_sprite_fine(m, ds, fx - 0.5 - size / 2.0, fy - 0.5 - t / 2.0, size, t, kind, knext > kind ? knext : kind, u, 0x9208, 8, -(int)(-g_fine_z / 2.0 > 2147483647.0 ? 2147483647.0 : -g_fine_z / 2.0));
                point_behind_eye(m, ds, ss, sp);
                return;
            }
            if (ret == 0x9A04) {                    /* past the game's cut: true size, one screen pixel at least (R44 item 3 follow-up) */
                static int far_on = -1; if (far_on < 0) { const char *e = getenv("F117_WIDE_PUFFS"); far_on = !(e && e[0] == '0'); }
                const int age = (int16_t)rd16(m->mem, ds, (uint16_t)(m->cpu.r[R_SI] + 0x3A0E));
                if (far_on) wide_puff_far(m, ds, fx - 0.5, fy - 0.5, g_fine_z / 2.0, age, (unsigned)((age & 14) >> 1) & 7u);
                point_behind_eye(m, ds, ss, sp);
                return;
            }
            if (ret == 0xA298) {
                const int clock = (int16_t)rd16(m->mem, ds, 0x9D3C);
                int phase = 0x10 - abs(clock);
                double size = 256.0 / -debe, onward = g_nudge_t, gone, per;
                if (effect_time(m->mem, ds, &gone, &per) && clock != 0 && phase >= 0) {      /* D208: the clock counts eighths of a second; the picture lies between two of them */
                    const double at = phase + gone - floor(gone) + per * g_nudge_t;
                    phase = at < 15.0 ? (int)at : 15; onward = at < 15.0 ? at - phase : 0.0;
                }
                if (rd16(m->mem, ds, 0xC0DC) == 0) size *= 2.0;
                const double t = size * 0.75;
                /* R113: the next pass shows phase + 1 unless the blast ends there (|clock| 1 is its last picture); the copy is g_nudge_t of the way to it */
                const int next = 16 - abs(clock) < 15 && phase + 1 < 16 ? phase + 1 : phase;
                const rerun_picture *o = own_picture(0x91B8, (unsigned)phase);
                place_note('e', 0, fx - 0.5, fy - 0.5, size);
                if (o && clock != 0 && phase >= 0) blend_sprite_fine(m, ds, fx - 0.5 + o->x * size, fy - 0.5 + o->y * size, o->dw * size, o->dh * size, (unsigned)phase, (unsigned)next, onward, 0x91B8, 16, 0);
                else if (clock != 0 && phase >= 0 && phase < 16) blend_sprite_fine(m, ds, fx - 0.5 - size / 2.0, fy - 0.5 - t / 2.0, size, t, (unsigned)phase, (unsigned)next, onward, 0x91B8, 16, 0);
                point_behind_eye(m, ds, ss, sp);
                return;
            }
        }
    }
    if (log && g_dot_prev.valid) {                  /* the previous call's prediction against what the routine stored */
        static unsigned long long checked, differ; static unsigned shown;
        const uint16_t gx = rd16(m->mem, ds, 0x4A10), gy = rd16(m->mem, ds, 0x4A18);
        const int same = g_dot_prev.on ? gx == (uint16_t)g_dot_prev.sx && gy == (uint16_t)g_dot_prev.sy : gx == 0xFFFF;
        checked++;
        if (!same) {
            differ++;
            if (shown < 20) { shown++; fprintf(stderr, "[wide-dot] DIFFERS clock %llu caller %04X view %02X zoom %u: predicted %s %d,%d, game %u,%u\n", (unsigned long long)m->cpu.icount, g_dot_prev.ret, view, zoom, g_dot_prev.on ? "on" : "off", g_dot_prev.sx, g_dot_prev.sy, gx, gy); }
        }
        if (checked % 500 == 0) fprintf(stderr, "[wide-dot] check: %llu dot calls predicted, %llu differ\n", checked, differ);
    }
    if (log == 2) {                                 /* the active text block's rectangle (matched.c 13934: words +14, +16, +18, +20 of the record at [4010]) every 2000th call */
        static unsigned calls;
        if (calls++ % 2000 == 0) {
            const uint16_t blk = rd16(m->mem, ds, 0x4010);
            fprintf(stderr, "[wide-block] clock %llu caller %04X block %04X +4 %u +14 %d +16 %d +18 %d +20 %d | 4028 block %04X +14 %d +16 %d +18 %d +20 %d\n", (unsigned long long)m->cpu.icount, ret, blk, rd16(m->mem, ds, (uint16_t)(blk + 4)),
                    (int16_t)rd16(m->mem, ds, (uint16_t)(blk + 14)), (int16_t)rd16(m->mem, ds, (uint16_t)(blk + 16)), (int16_t)rd16(m->mem, ds, (uint16_t)(blk + 18)), (int16_t)rd16(m->mem, ds, (uint16_t)(blk + 20)),
                    rd16(m->mem, ds, 0x4028), (int16_t)rd16(m->mem, ds, (uint16_t)(rd16(m->mem, ds, 0x4028) + 14)), (int16_t)rd16(m->mem, ds, (uint16_t)(rd16(m->mem, ds, 0x4028) + 16)),
                    (int16_t)rd16(m->mem, ds, (uint16_t)(rd16(m->mem, ds, 0x4028) + 18)), (int16_t)rd16(m->mem, ds, (uint16_t)(rd16(m->mem, ds, 0x4028) + 20)));
        }
    }
    g_dot_prev.valid = 0;
    if (ret != 0x9BDF && ret != 0x9D89 && ret != 0x9A04 && ret != 0x9DFD && ret != 0xA298 && ret != 0xA203 && ret != 0xA236 && log < 2) return;   /* F117_WIDE_DOTS_LOG=2: every caller's true position too (flight display pass, puffs) */
    int16_t v[3];
    air_vector(m, ds, (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 2)), (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 4)), (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 6)), v);
    int32_t comp[3];
    for (int a = 0; a < 3; a++) { comp[a] = 0; for (int c = 0; c < 3; c++) comp[a] += air_fixmul(g_air_orig[c][a], v[c]); }
    if (zoom) { comp[0] >>= 1; comp[1] >>= 1; }     /* SAR, RCR: the 32-bit value halved */
    if (ret == 0xA203) g_tail.front = 0;
    if (log && ret == 0x9D89 && comp[2] < 0) {     /* step 1 of the far-size question: how deep do missiles and bullets get? a line at each new record, per projectile slot class */
        static F117_TLS int32_t deepest[2];
        const int player = (int16_t)rd16(m->mem, ss, (uint16_t)(m->cpu.r[R_BP] - 0x22)) >= 8;
        if (-comp[2] > deepest[player]) { deepest[player] = -comp[2]; fprintf(stderr, "[proj-depth] clock %llu %s projectile: new deepest %d world units\n", (unsigned long long)m->cpu.icount, player ? "player" : "enemy", (int)deepest[player]); }
    }
    if (ret == 0x9DFD) { if (comp[2] < 0) wide_wreck(m, ds, ss, comp, (int)zoom); return; }
    if (comp[2] >= 0) { g_dot_prev.valid = ret == 0x9BDF || ret == 0x9D89 || ret == 0xA203 || ret == 0xA236; g_dot_prev.on = 0; g_dot_prev.ret = ret; return; }   /* behind the eye: off, and no dot */
    if (ret == 0xA298) {                            /* the impact blast (display pass section 3, matched.c 68847): the sprite 1A98(x, y, size, phase), same driver call as a puff's */
        static int blast_on = -1;
        if (blast_on < 0) { const char *e = getenv("F117_WIDE_PUFFS"); blast_on = !(e && e[0] == '0'); }     /* the sprite family shares the switch */
        const int16_t depth = (int16_t)(uint16_t)(comp[2] >> 3), clock = (int16_t)rd16(m->mem, ds, 0x9D3C);
        if (blast_on && depth < 0 && clock != 0) {
            int size = abs((int)(256 / (int)depth));                                /* 0x100 / [DEBE], IDIV, ABS (A2A6..A2AE) */
            if (rd16(m->mem, ds, 0xC0DC) == 0) size <<= 1;                          /* a ground blast is twice as wide (A2B3) */
            const int phase = 0x10 - abs((int)clock);                                /* A2C0..A2C3 */
            const int64_t px = ((int64_t)comp[0] * 256) / comp[2] + 0xA0;
            const int16_t q = (int16_t)(((int64_t)comp[1] * 256) / comp[2]);
            int py = q - (int16_t)(q >> 2);
            py += rd16(m->mem, ds, 0x368C) ? (zoom ? 0x3C : 0x34) : 0x64;
            if (phase >= 0 && phase < 16) wide_puff_overlay(m, ds, (int)px, py, size, (unsigned)phase, 0x91B8, 16, 0, !(px >= 0 && px <= 0x13F && py >= 0 && py <= (rd16(m->mem, ds, 0x368C) ? 0x60 : 0xC7)));
        }
        return;
    }
    if (ret == 0x9A04) {                            /* a smoke puff: the sprite outside the 4:3 picture (see wide_puff_overlay) */
        /* F117_WIDE_PUFFS=1 (off by default): none of the ten long recorded flights scanned (11 Nov) contains a smoke trail, so the sprite decode has not been
         * proven on a real puff; F117_WIDE_PUFF_FULL=1 (the proof mode) enables it too. */
        static int puffs_on = -1;      /* on by default (owner, 11 Nov 22:27); F117_WIDE_PUFFS=0 turns the margin puffs and the blast off */
        if (puffs_on < 0) { const char *e = getenv("F117_WIDE_PUFFS"); puffs_on = !(e && e[0] == '0'); }
        const int16_t depth = (int16_t)(uint16_t)(comp[2] >> 3);
        if (puffs_on && depth < 0 && depth > -256) {
            const uint16_t si = m->cpu.r[R_SI];
            const int age = (int16_t)rd16(m->mem, ds, (uint16_t)(si + 0x3A0E));
            const int v = abs((int)(int16_t)(256 / depth));
            int size = v;
            if (age == 0) size = v >> 1;
            else if (age == 1) size = (v >> 1) + (v >> 3);
            else if (age == 2) size = (v >> 1) + (v >> 2);
            else if (age == 3) size = (v >> 1) + (v >> 2) + (v >> 3);
            const int64_t px = ((int64_t)comp[0] * 256) / comp[2] + 0xA0;
            const int16_t q = (int16_t)(((int64_t)comp[1] * 256) / comp[2]);
            int py = q - (int16_t)(q >> 2);
            py += rd16(m->mem, ds, 0x368C) ? (zoom ? 0x3C : 0x34) : 0x64;
            wide_puff_overlay(m, ds, (int)px, py, size, (unsigned)((rd16(m->mem, ds, (uint16_t)(si + 0x3A0E)) & 14) >> 1) & 7u, 0x9208, 8, -(int)(comp[2] < -1 ? -comp[2] : 1), !(px >= 0 && px <= 0x13F && py >= 0 && py <= (rd16(m->mem, ds, 0x368C) ? 0x60 : 0xC7)));
        }
        return;
    }
    const int64_t sx = ((int64_t)comp[0] * 256) / comp[2] + 0xA0;
    const int16_t q = (int16_t)(((int64_t)comp[1] * 256) / comp[2]);
    int16_t sy = (int16_t)(q - (int16_t)(q >> 2));
    const int rows = rd16(m->mem, ds, 0x368C) != 0;
    sy = (int16_t)(sy + (rows ? (zoom ? 0x3C : 0x34) : 0x64));
    int64_t sx_t = sx;
    if (ret == 0xA203 || ret == 0xA236) {        /* F117_WIDE_TRACER_SHIFT=N (diagnostic, proves the margin path on a real tracer): the tracer's x moved by N game pixels */
        static int shift = -999;
        if (shift == -999) { const char *e = getenv("F117_WIDE_TRACER_SHIFT"); shift = e ? atoi(e) : 0; }
        sx_t += shift;
    }
    const int on = sx_t >= 0 && sx_t <= 0x13F && sy >= 0 && sy <= (rows ? 0x60 : 0xC7);
    if (log == 2) fprintf(stderr, "[wide-pt] clock %llu caller %04X view %02X zoom %u true x %lld y %d %s args %d %d %d\n", (unsigned long long)m->cpu.icount, ret, view, zoom, (long long)sx, sy, on ? "on" : "off",
                           (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 2)), (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 4)), (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 6)));
    if (log == 2 && (ret == 0xAD26 || ret == 0xA4ED))     /* the detection ring's projection (air unit AD26, ground site A4ED): the state B4F5 will test (matched.c 24061) */
        fprintf(stderr, "[wide-ring] clock %llu caller %04X countdown %d S %d detector %d margin %d predicted %s x %lld y %d\n", (unsigned long long)m->cpu.icount, ret,
                (int16_t)rd16(m->mem, ds, 0x3D98), (int16_t)rd16(m->mem, ds, 0x368E), (int16_t)rd16(m->mem, ds, 0xC0AA), (int)(int16_t)rd16(m->mem, ds, 0x368E) - (int)(int16_t)rd16(m->mem, ds, 0x3D98), on ? "on" : "off", (long long)sx, sy);
    if (ret != 0x9BDF && ret != 0x9D89 && ret != 0xA203 && ret != 0xA236 && !(log == 2 && (ret == 0xAD26 || ret == 0xA4ED))) return;
    if (ret == 0xA203 || ret == 0xA236) {
        static int tr_on = -1;                      /* on by default (owner, 11 Nov 22:27); F117_WIDE_TRACERS=0 turns the margin tracers off */
        if (tr_on < 0) { const char *e = getenv("F117_WIDE_TRACERS"); tr_on = !(e && e[0] == '0'); }
        double tx = (double)sx_t + 0.5, ty = (double)sy + 0.5;
        const int tracer_front = 1, tracer_on = on;   /* the integer margin line, F117_TRACER_PRECISE=0 only: the precise tracer above serves every view */
        if (ret == 0xA203) { g_tail.front = tracer_front; g_tail.on = tracer_on; g_tail.x = tx; g_tail.y = ty; }
        else if (tr_on && tracer_front && !(tracer_on && g_tail.on)) wide_tracer_line(m, ds, ss, tx, ty); /* FULL draws across the game's own line for comparison. */
        if (ret == 0xA236) g_tail.front = 0;
    }
    g_dot_prev.valid = ret == 0x9BDF || ret == 0x9D89 || ret == 0xA203 || ret == 0xA236; g_dot_prev.on = on; g_dot_prev.sx = (int16_t)sx; g_dot_prev.sy = sy; g_dot_prev.ret = ret;
    if (ret == 0xA203 || ret == 0xA236 || ret == 0x9A04) return;
    /* R56 (owner, 27 Nov: the MiG-23's white dot "shaking around trying to fit the old low-resolution positions"): an aircraft the game draws as a dot (inside its 4,800 reach) is a
     * whole game pixel at a whole-pixel place, 9 screen pixels at 4K, moved 15 times a second. F117_FAR_AIR_FINE=1: such a dot (one the game shows, in the 4:3 picture or in a
     * margin) goes to the far aircraft overlay instead, projected when the overlays are flushed with the picture's own view matrix and without the integer divisions, sized by
     * the Far light size rule (one game pixel at the model/dot swap depth, smaller beyond; Original: one game pixel), depth-tested; the game's own dot is not drawn in this render
     * copy: the call's point is moved 64 units behind the eye, so the routine reports it behind ([DEBE] >= 0) and the loop goes on to the next aircraft (matched.c 34700).
     * Projectile dots (the projectile loop, 9D89, a missile or shell too far for its model) the same way, in the game's pen (29h for slots 0-7, 0Dh for 8-11: matched.c 34773);
     * the routine marks a point behind the eye off screen ([4A10] = FFFFh), which the projectile loop skips (matched.c 34788). Flat-overlay audit, 27 Nov. */
    if ((ret == 0x9BDF || ret == 0x9D89) && (on || sx < 0 || sx > 0x13F || sy < 0 || sy > 199) && g_collector.overlay_rect) {
        static int fine = -1; if (fine < 0) { const char *e = getenv("F117_FAR_AIR_FINE"); fine = !(e && atoi(e) == 0); }
        const double wx = (int16_t)rd16(m->mem, ds, 0xB082 + 4), wa = (int16_t)rd16(m->mem, ds, 0xB088 + 4), wy = (int16_t)rd16(m->mem, ds, 0xB08E + 4);
        const double l = sqrt(wx * wx + wa * wa + wy * wy);
        const int unit = (int16_t)rd16(m->mem, ss, (uint16_t)(m->cpu.r[R_BP] - 0x22));
        if (fine && l > 0.0 && unit >= 0 && unit < (ret == 0x9D89 ? 12 : 64) && g_air_nlate < 64) {
            const int16_t x = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 2)), y = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 4));
            int dx = (int16_t)(rd16(m->mem, ds, 0xC0D0) - (uint16_t)x), dy = (int16_t)(rd16(m->mem, ds, 0xC0DE) - (uint16_t)y);
            dx = dx < 0 ? -dx : dx; dy = dy < 0 ? -dy : dy;
            int range = (dx > dy ? dx : dy) + ((dx > dy ? dy : dx) >> 1);
            if (range > 0x7FFF) range = 0x7FFF;
            g_air_late[g_air_nlate].i = ret == 0x9D89 ? -1 - unit : unit; g_air_late[g_air_nlate].range = range; g_air_late[g_air_nlate].m = m;
            g_air_late[g_air_nlate].pt[0] = x; g_air_late[g_air_nlate].pt[1] = y; g_air_late[g_air_nlate].pt[2] = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 6));
            g_air_late[g_air_nlate].colour = ret == 0x9D89 ? (unit < 8 ? 0xFF29u : 0xFF0Du) : 0xFF0Fu; g_air_late[g_air_nlate].tw = 0.0; g_air_nlate++;
            const int ox = (int)lround(64.0 * wx / l), oy = (int)lround(64.0 * wy / l), oa = (int)lround(64.0 * wa / l);   /* offsets x = C0D0 - x, y = y - C0DE, alt = (alt - 2DF4) >> 5 */
            int cam[3]; air_camera_offset(m, ds, cam);       /* behind the camera, which in an outside view is not the aircraft (A1) */
            wr16(m->mem, ss, (uint16_t)(sp + 2), (uint16_t)(rd16(m->mem, ds, 0xC0D0) - (uint16_t)(cam[0] + ox)));
            wr16(m->mem, ss, (uint16_t)(sp + 4), (uint16_t)(rd16(m->mem, ds, 0xC0DE) + (uint16_t)(cam[2] + oy)));
            wr16(m->mem, ss, (uint16_t)(sp + 6), (uint16_t)(rd16(m->mem, ds, 0x2DF4) + (uint16_t)((cam[1] + oa) * 32)));
            g_dot_prev.valid = 0;
            return;
        }
    }
    {   static int dl3 = -1; if (dl3 < 0) { const char *e = getenv("F117_WIDE_DOTS_LOG"); dl3 = e && e[0] == '3'; }
        if (dl3 && (ret == 0x9BDF || ret == 0x9D89)) fprintf(stderr, "[dot-all] clock %llu %s on %d x %lld y %d unit %d\n", (unsigned long long)m->cpu.icount, ret == 0x9D89 ? "projectile" : "aircraft", on, (long long)sx, sy, (int)(int16_t)rd16(m->mem, ss, (uint16_t)(m->cpu.r[R_BP] - 0x22))); }
    if (on || !(sx < 0 || sx > 0x13F || sy < 0 || sy > 199) || !g_collector.overlay_dot) return;
    unsigned colour = 0xFF0F;
    if (ret == 0x9D89) colour = (int16_t)rd16(m->mem, ss, (uint16_t)(m->cpu.r[R_BP] - 0x22)) < 8 ? 0xFF29 : 0xFF0D;
    if (log) fprintf(stderr, "[wide-dot] clock %llu %s view %02X zoom %u x %lld y %d colour %04X\n", (unsigned long long)m->cpu.icount, ret == 0x9D89 ? "projectile" : "aircraft", view, zoom, (long long)sx, sy, colour);
    {   /* F117_WIDE_DOT_SWEEP=1 (test only): the margin dot moved 5 game pixels left and 6 up per 4 million clocks (a different place in each shot, to see where the layering rule shows it and where it hides it) */
        static int sweep = -1; if (sweep < 0) sweep = getenv("F117_WIDE_DOT_SWEEP") != NULL;
        if (sweep) { const int k = (int)((m->cpu.icount / 4000000ull) % 8); g_collector.overlay_dot(g_collector.user, (double)(sx - 5 * k), (double)(sy - 6 * k), colour); return; } }
    g_collector.overlay_dot(g_collector.user, (double)sx, (double)sy, colour);
}

/* R43, far aircraft: see private/r43_far_aircraft.py and docs/wide-margin-audit.md. Called once per frame from the walk hook. */
/* The far aircraft overlay (and the test row) are decided at the frame's start, but the original paints those dots in 983E, after the terrain walk's immediate objects and before the
 * deferred pass D87C. They are kept here and added to the frame by rerun_flush_overlays(), called when the first deferred model is requested (its caller is in DC46, 0DE00h to 0DFFFh),
 * at the HUD pass or when the frame ends, whichever comes first; the layer (99) then paints them over what is in the frame and the deferred objects after them cover them. */
/* Each kept dot carries the machine whose frame found it, and a flush takes only its own machine's (R45, 21 Nov: the far white dot before takeoff blinked off in
 * menus 2 and 3 at live speed). A Stage 2 scene copy runs in slices across display frames; when another copy reached its flush between the scene's walk hook and
 * the scene's own flush, it took the scene's dots (projected with the other copy's matrix into the other copy's frame) and the scene had none: whole steps without
 * the dot. Per thread as well, for the copy thread. F117_FAR_AIR_SHARED=1 restores the shared list (the first version). */
static F117_TLS struct { double x, y, w; int depth; unsigned unit; const machine_t *m; unsigned colour; } g_pend[160];
static F117_TLS int g_npend;
static void far_air_project(machine_t *m, int i, int range, const int16_t *pt, unsigned colour);
static int far_air_shared(void) { static int s = -1; if (s < 0) s = getenv("F117_FAR_AIR_SHARED") != NULL; return s; }
/* R102: at the HUD pass, every model has been drawn: the held dots no model took over join the far dots (rerun_flush_overlays draws them next) */
void rerun_air_held_release(const machine_t *m)
{
    air_unlift((machine_t *)m);
    int keep = 0;
    for (int k = 0; k < g_air_nheld; k++) {
        if (m && g_air_held[k].m != m) { g_air_held[keep++] = g_air_held[k]; continue; }
        if (!g_air_held[k].cancelled && g_air_nlate < 64) {
            const int u = g_air_held[k].unit;
            g_air_late[g_air_nlate].i = u; g_air_late[g_air_nlate].range = g_air_held[k].range; g_air_late[g_air_nlate].m = g_air_held[k].m;
            g_air_late[g_air_nlate].colour = 0xFF0Fu; g_air_late[g_air_nlate].tw = 0.0;
            if (u >= 0 && u < 64) {                      /* the glide: from the dot's own place onto the model's drawn centre over F117_AIR_GLIDE pictures (default 30) */
                static int frames = -1; if (frames < 0) { const char *e = getenv("F117_AIR_GLIDE"); frames = e ? atoi(e) : 30; if (frames < 1) frames = 1; }
                if (g_walk_calls - g_glide_last[u] > 2) g_glide_n[u] = 0;
                g_glide_last[u] = g_walk_calls;
                if (g_air_held[k].have_centre) {
                    const unsigned n = ++g_glide_n[u];
                    g_air_late[g_air_nlate].tx = g_air_held[k].cx; g_air_late[g_air_nlate].ty = g_air_held[k].cy;
                    g_air_late[g_air_nlate].tw = n >= (unsigned)frames ? 1.0 : (double)n / frames;
                }
            }
            g_air_nlate++;
        }
    }
    g_air_nheld = keep;
}
void rerun_flush_overlays(const machine_t *m)
{
    const int shared = far_air_shared();
    {   int keep = 0, foreign = 0;
        for (int k = 0; k < g_air_nlate; k++) {
            if (shared || g_air_late[k].m == m || !m) { g_glide_tx = g_air_late[k].tx; g_glide_ty = g_air_late[k].ty; g_glide_tw = g_air_late[k].i >= 0 ? g_air_late[k].tw : 0.0; far_air_project(g_air_late[k].m, g_air_late[k].i, g_air_late[k].range, g_air_late[k].i < 0 ? g_air_late[k].pt : NULL, g_air_late[k].colour); }
            else { g_air_late[keep++] = g_air_late[k]; foreign++; }
        }
        g_air_nlate = shared ? 0 : keep;
        static int flog = -1, shown;
        if (flog < 0) flog = getenv("F117_WIDE_DOTS_LOG") != NULL;
        if (flog && foreign && shown++ < 200) { fprintf(stderr, "[far-aircraft] flush for machine %p left %d dots of another machine frame", (const void *)m, foreign); fputc(10, stderr); }
    }
    static int depth_test = -1;
    if (depth_test < 0) {
        const char *value = getenv("F117_FAR_AIR_DEPTH");
        depth_test = value && atoi(value) != 0;
    }
    int keep = 0;
    for (int i = 0; i < g_npend; i++) {
        if (!shared && m && g_pend[i].m && g_pend[i].m != m) { g_pend[keep++] = g_pend[i]; continue; }
        if (depth_test && g_collector.far_air_dot && g_pend[i].depth > 0)
            g_collector.far_air_dot(g_collector.user, g_pend[i].x, g_pend[i].y, g_pend[i].w, g_pend[i].depth, g_pend[i].unit, g_pend[i].colour);
        else if (g_collector.overlay_rect)
            g_collector.overlay_rect(g_collector.user, g_pend[i].x, g_pend[i].y, g_pend[i].w, g_pend[i].w, g_pend[i].colour, 0, 99);
    }
    g_npend = keep;
}
/* One far aircraft's dot from the game's current view matrix (B082..), the unit's record and the pose now in memory: the same arithmetic as the aircraft test's (R43). */
static void far_air_project(machine_t *m, int i, int range, const int16_t *pt, unsigned colour)
{
    const uint16_t ds = m->cpu.seg[S_DS];
    /* The game's matrix, [vector component][axis] = the word at B082 + 6c + 2a, as the aircraft test multiplies it (comp[a] = sum of M[c][a] * v[c], the same as the verified
     * margin-dot prediction above). Until 20 Nov this code built the array the other way round and multiplied by its transpose, the inverse rotation: in a bank the dot went the
     * wrong way (R45, the owner's far white dot). The game's own words for this frame are what the aircraft hook saved at its first call (g_air_orig: the words in memory by now are
     * the hook's widened ones); without a call this frame, the words in memory are the game's. */
    int16_t M[3][3];                 /* the picture's own view matrix, in the aircraft test's layout */
    /* The game's own B082 matrix is the same for every in-between picture of a step (it is copied from the aircraft's state at the step: owner, 20 Nov, with the log of both): the
     * game's own dots move 15 times a second against a scene that moves every picture. The scene's view matrix at 7B28 is built for the picture's moment, and B082 is it, measured
     * on the owner's takeoff and bank to 0.8%: twice every word, the second column (the vertical axis) divided by the 0.75 squash the game draws with, the second and third rows
     * negated. The far dots use that for the picture's own moment. */
    {
        for (int c = 0; c < 3; c++) for (int a = 0; a < 3; a++) {
            const double w = g_main_view.m == m ? g_main_view.w[3 * c + a] : (int16_t)rd16(m->mem, ds, (uint16_t)(0x7B28 + 2 * (3 * c + a)));
            double b = 2.0 * w * (a == 1 ? 4.0 / 3.0 : 1.0) * (c == 0 ? 1.0 : -1.0);
            if (a == 2 && m->mem[(((uint32_t)ds << 4) + 0x294B) & 0xFFFFF]) b /= 2.0;      /* the compact cockpit's matrix has this column doubled; across and down are halved below (R162: the doubled one ran into the limit here) */
            b = b > 32767.0 ? 32767.0 : b < -32768.0 ? -32768.0 : b;
            M[c][a] = (int16_t)lround(b);
        }
    }
    const int rows = rd16(m->mem, ds, 0x368C) != 0, zoom = m->mem[(((uint32_t)ds << 4) + 0x294B) & 0xFFFFF] != 0;
    const uint16_t rec = (uint16_t)(0xC16A + 36 * (i < 0 ? 0 : i));
    {   /* F117_FAR_AIR_MATRIX_LOG=1 (diagnostic): the game's aircraft-test matrix (B082, as the game left it) beside the scene's view matrix (7B28) and the attitude (2DEE..2DF2), 40 lines */
        static int ml = -1; static unsigned left = 40;
        if (ml < 0) ml = getenv("F117_FAR_AIR_MATRIX_LOG") != NULL;
        if (ml && left && i == 3) {
            left--;
            fprintf(stderr, "[air-matrix] clock %llu done %d B082", (unsigned long long)m->cpu.icount, g_air_done);
            for (int c = 0; c < 3; c++) for (int a = 0; a < 3; a++) fprintf(stderr, " %d", g_air_done ? g_air_orig[c][a] : (int16_t)rd16(m->mem, ds, (uint16_t)(0xB082 + 6 * c + 2 * a)));
            fprintf(stderr, " 7B28");
            for (int w = 0; w < 9; w++) fprintf(stderr, " %d", (int16_t)rd16(m->mem, ds, (uint16_t)(0x7B28 + 2 * w)));
            fprintf(stderr, " att %d %d %d\n", (int16_t)rd16(m->mem, ds, 0x2DEE), (int16_t)rd16(m->mem, ds, 0x2DF0), (int16_t)rd16(m->mem, ds, 0x2DF2));
        }
    }
    const int16_t x = pt ? pt[0] : (int16_t)rd16(m->mem, ds, (uint16_t)(rec + 2)), y = pt ? pt[1] : (int16_t)rd16(m->mem, ds, (uint16_t)(rec + 4)), alt = pt ? pt[2] : (int16_t)rd16(m->mem, ds, (uint16_t)(rec + 6));
        int16_t v[3];
        air_vector(m, ds, x, y, alt, v);
        int32_t comp[3];
        for (int a = 0; a < 3; a++) { comp[a] = 0; for (int c = 0; c < 3; c++) comp[a] += air_fixmul(M[c][a], v[c]); }
        if (zoom) { comp[0] >>= 1; comp[1] >>= 1; }
        if (comp[2] >= 0) return;                                                                 /* behind the eye */
        const int64_t sx = ((int64_t)comp[0] * 256) / comp[2] + 0xA0;
        const int16_t q = (int16_t)(((int64_t)comp[1] * 256) / comp[2]);
        const int sy = (int16_t)(q - (int16_t)(q >> 2)) + (rows ? (zoom ? 0x3C : 0x34) : 0x64);
        /* Size. Far light size Perspective (the default): an aircraft beyond the game's 4,800 is sized as the aircraft itself would look, one game pixel at the
         * depth where the game swaps its model for a dot (the aircraft loop draws the model while [DEBE] = z' >> 3 stays above -32, so below a depth of 256:
         * matched.c 34700, VGAME 9BDF) and smaller in proportion beyond, never under one screen pixel (remaster_live_overlay_rect grows it to that). At 4K that is
         * one screen pixel from about 2,300 on, so every far aircraft. Lights keep the shared rule: a light is seen by its brightness, an aircraft at dusk only
         * by its size (owner, 21 Nov, the recommendation taken). Original: the shared rule, one game pixel to 8,191 and 8,191 / depth beyond. */
        const double depth = -(double)comp[2];
        const double w = remaster_live_far_light_size() ? (depth > 256.0 ? 256.0 / depth : 1.0) : depth > 8191.0 ? 8191.0 / depth : 1.0;
        {   static int flog = -1;                      /* F117_WIDE_DOTS_LOG=1: each unit the far-aircraft overlay draws */
            if (flog < 0) flog = getenv("F117_WIDE_DOTS_LOG") != NULL;
            if (flog) fprintf(stderr, "[far-aircraft] clock %llu unit %d range %d depth %.0f at %lld,%d width %.3f flags %02X type %u\n", (unsigned long long)m->cpu.icount, i, range, depth, (long long)sx, sy, w, m->mem[(((uint32_t)ds << 4) + rec + 0x18) & 0xFFFFF], rd16(m->mem, ds, (uint16_t)(rec + 0x16)));
            if (flog) fprintf(stderr, "[far-aircraft-pos] unit %d pos %d %d alt %d | eye %d %d alt %d\n", i, x, y, alt, (int16_t)rd16(m->mem, ds, 0xC0D0), (int16_t)rd16(m->mem, ds, 0xC0DE), (int16_t)rd16(m->mem, ds, 0x2DF4));
        }
        /* F117_FAR_AIR_FINE=1 (owner R56, 26 Nov: distant aircraft dots shook between whole game pixels): the same projection without the integer divisions, so the dot
         * sits where the aircraft is at the fine picture's scale (the game's own dot is the whole pixel sx, sy; its centre is sx + 0.5) */
        static int fine = -1; if (fine < 0) { const char *e = getenv("F117_FAR_AIR_FINE"); fine = !(e && atoi(e) == 0); }
        double fx = (double)sx + 0.5, fy = (double)sy + 0.5;
        if (fine) {
            const double qf = (double)comp[1] * 256.0 / (double)comp[2];
            /* R102 (11 Dec): the exact point is the dot's centre, as a model's vertex is drawn at its exact point (draw_scene_ex: x * ux + xoff). Until
             * then this added half a pixel, taking the whole pixel's centre sx + 0.5 for the point; but sx is the point truncated, whose pixel's centre
             * averages the point itself, so every fine far dot sat half a game pixel right of and below where its model appears (long2 13.896 G: the
             * dot 14 screen pixels right of the MiG's body and 3.5 below; without the half pixel, y matches). */
            fx = (double)comp[0] * 256.0 / (double)comp[2] + 160.0;
            fy = qf * 0.75 + (rows ? (zoom ? 0x3C : 0x34) : 0x64);
        }
        double px = fx, py = fy; int precise_ok = 0;
        {   /* R102 (11 Dec), F117_FAR_AIR_PRECISE (default on; 0 off): an aircraft's dot from its 32-bit position (the record's words at +8..+14, the ones its model is
             * placed from: matched.c 34995) and the eye's (BA3C, C056; the outside views' camera B2B4, B77E, as air_vector), not the 16-bit ones the game's point
             * test uses, which are those divided by 32 and rounded down (long2 13.883 G: x 925,038 / 32 = 28,907.4, the word 28,907): the dot stepped by a whole
             * unit, about a game pixel at the swap depth, and sat half a unit short of the model on average. */
            static int precise = -1; if (precise < 0) { const char *e = getenv("F117_FAR_AIR_PRECISE"); precise = !(e && atoi(e) == 0); }
            const int slot = -1 - i;                                  /* a weapon's dot: from its exact place, when the copy has one */
            if (precise && fine && pt && slot >= 0 && slot < RERUN_PROJECTILE_COUNT && g_proj_exact[slot].valid && m == &g_copy &&
                abs((g_proj_exact[slot].x >> 5) - x) < 3 && abs((g_proj_exact[slot].y >> 5) - y) < 3) {
                double ox, oy;
                g_fine_view = g_main_view.m == m ? g_main_view.w : NULL;
                if (fine_screen_point_at(m, ds, g_proj_exact[slot].x, g_proj_exact[slot].y, g_proj_exact[slot].z, g_proj_exact[slot].f, 0, (unsigned)zoom, &ox, &oy, NULL)) { px = ox - 0.5; py = oy - 0.5; precise_ok = 1; }
                g_fine_view = NULL;
            }
            if (precise && fine && !pt && i >= 0) {
                const int outside = (m->mem[(((uint32_t)ds << 4) + 0xC0A6) & 0xFFFFF] & 0x80) != 0;
                const int32_t ax = (int32_t)((uint32_t)rd16(m->mem, ds, (uint16_t)(rec + 10)) << 16 | rd16(m->mem, ds, (uint16_t)(rec + 8)));
                const int32_t ay = (int32_t)((uint32_t)rd16(m->mem, ds, (uint16_t)(rec + 14)) << 16 | rd16(m->mem, ds, (uint16_t)(rec + 12)));
                const int32_t ex = (int32_t)((uint32_t)rd16(m->mem, ds, outside ? 0xB2B6 : 0xBA3E) << 16 | rd16(m->mem, ds, outside ? 0xB2B4 : 0xBA3C));
                const int32_t ey = (int32_t)((uint32_t)rd16(m->mem, ds, outside ? 0xB780 : 0xC058) << 16 | rd16(m->mem, ds, outside ? 0xB77E : 0xC056));
                const double ea = outside ? (double)(int16_t)rd16(m->mem, ds, 0xB788) : (double)(int16_t)rd16(m->mem, ds, 0x2DF4);
                const double model_alt = (double)alt - (outside ? 0.0 : 16.0);   /* the model's height: 16 below the record's outside the outside views (matched.c 34992) */
                static const double none[3] = { 0, 0, 0 };
                const int now = m == &g_copy;                         /* R162: the parts of a unit that rounding dropped, the eye's and the aircraft's, as the model has them */
                const double *fe = now ? g_eye_frac : none, *fa = now && i < 64 ? g_air_frac[i] : none;
                const double vd[3] = { ((double)(int32_t)((uint32_t)ex - (uint32_t)ax) + fe[0] - fa[0]) / 32.0, (model_alt - ea - fe[2] + fa[2]) / 32.0,
                                       ((double)(int32_t)((uint32_t)ay + (uint32_t)ey - 0x00100000u) - fe[1] + fa[1]) / 32.0 };
                double cd[3];
                for (int a = 0; a < 3; a++) { cd[a] = 0.0; for (int c = 0; c < 3; c++) cd[a] += (double)M[c][a] * vd[c] / 16384.0; }
                if (zoom) { cd[0] /= 2.0; cd[1] /= 2.0; }
                /* the two agree to the coarse words' rounding and the way the jet goes in a step (its word [C0D0] stands still until the next; with a limit of two units, until
                 * 30 Dec, the dot hopped back a whole old pixel at the end of a step, R162), or the precise words are not what they are taken for: then the coarse result stands */
                if (cd[2] < 0.0 && fabs(vd[0] - v[0]) < 64.0 && fabs(vd[2] - v[2]) < 64.0 && fabs(vd[1] - v[1]) < 2.0) {
                    px = cd[0] * 256.0 / cd[2] + 160.0;
                    py = cd[1] * 256.0 / cd[2] * 0.75 + (rows ? (zoom ? 0x3C : 0x34) : 0x64);
                    precise_ok = 1;
                }
            }
        }
        {   static int fl = -1; if (fl < 0) fl = getenv("F117_AIR_REC_LOG") != NULL;
            if (fl) fprintf(stderr, "[air-dot] clock %llu unit %d centre %.3f,%.3f precise %.3f,%.3f (%s) whole pixel %lld,%d depth %.0f\n", (unsigned long long)m->cpu.icount, i, fx, fy, px, py, precise_ok ? "used" : "not used", (long long)sx, sy, depth); }
        fx = px; fy = py;
        if (g_glide_tw > 0.0) { fx += g_glide_tw * (g_glide_tx - fx); fy += g_glide_tw * (g_glide_ty - fy); }
        {   static int fl2 = -1; if (fl2 < 0) fl2 = getenv("F117_AIR_REC_LOG") != NULL;
            if (fl2 && g_glide_tw > 0.0) fprintf(stderr, "[air-glide] clock %llu unit %d weight %.3f target %.3f,%.3f dot %.3f,%.3f\n", (unsigned long long)m->cpu.icount, i, g_glide_tw, g_glide_tx, g_glide_ty, fx, fy); }
        g_glide_tw = 0.0;
        place_note(i < 0 ? 'p' : 'a', i < 0 ? (unsigned)(-1 - i) : (unsigned)i, fx, fy, w);
        if (g_npend < 160) {
            g_pend[g_npend].x = fx - w / 2;
            g_pend[g_npend].y = fy - w / 2;
            g_pend[g_npend].w = w;
            g_pend[g_npend].depth = (int)depth;
            g_pend[g_npend].unit = i < 0 ? 0x100u + (unsigned)(-1 - i) : (unsigned)i;
            g_pend[g_npend].m = m;
            g_pend[g_npend].colour = colour;
            g_npend++;
        }
}
/* The units the walk hook found (R45, 20 Nov): their dots are projected when the overlays are flushed, not at the frame's start. At the walk hook the matrix at B082 is still the
 * one the snapshot's step left, so every in-between picture of a step put the dot in one place and it moved only 15 times a second, against a scene that moves every picture
 * (the owner's far white dot on takeoff, 'up and down more than it should when banking'). */
static void far_aircraft_dots(machine_t *m)
{
    {   /* F117_WIDE_DOT_ROW=Y (test only): a row of far dots, one game pixel every 3 pixels from x -50 to 370 at row Y, drawn through the same layer as the far aircraft dots: which of them a building hides, and which survive over sky and ground, in one picture */
        static int row = -2; if (row == -2) { const char *e = getenv("F117_WIDE_DOT_ROW"); row = e ? atoi(e) : -1; }
        if (row >= 0 && g_collector.overlay_dot) for (int x = -50; x <= 370 && g_npend < 160; x += 3) { g_pend[g_npend].x = x; g_pend[g_npend].y = row; g_pend[g_npend].w = 1.0; g_pend[g_npend].depth = 0; g_pend[g_npend].m = m; g_pend[g_npend].colour = 0xFF0F; g_npend++; } }
    static int on = -1;
    if (on < 0) { const char *e = getenv("F117_WIDE_FAR_AIRCRAFT"); on = e ? (e[0] == '2' ? 2 : e[0] == '1') : 1; }      /* ON by default (owner, 13 Nov, after the picture); F117_WIDE_FAR_AIRCRAFT=0 turns it off; the reach is the Draw distance setting; 2 (diagnostic): every aircraft, the ones the game draws included: the overlay must land on the game's own dot */
    if (!on || !g_collector.overlay_rect || (on == 1 && g_distance <= 4800)) return;
    if (!far_air_shared()) {   /* a new frame of this machine: what its last frame left unflushed is stale */
        int keep = 0;
        for (int k = 0; k < g_air_nlate; k++) if (g_air_late[k].m != m) g_air_late[keep++] = g_air_late[k];
        g_air_nlate = keep;
        keep = 0;
        for (int k = 0; k < g_npend; k++) if (g_pend[k].m != m) g_pend[keep++] = g_pend[k];
        g_npend = keep;
    }
    const uint16_t ds = m->cpu.seg[S_DS];
    /* Every view: the outside views (bit 7 of [C0A6]) are widescreen and reach as far as the cockpit's; air_vector takes the camera's offset (R72 A1) */
    const int count = (int16_t)rd16(m->mem, ds, 0xDEFC);
    if (count <= 0 || count > 64) return;
    for (int i = 0; i < count; i++) {
        const uint16_t rec = (uint16_t)(0xC16A + 36 * i);
        if (!(m->mem[(((uint32_t)ds << 4) + rec + 0x18) & 0xFFFFF] & 2)) continue;                 /* the loop's first test: flags (C182) & 2 */
        const int16_t x = (int16_t)rd16(m->mem, ds, (uint16_t)(rec + 2)), y = (int16_t)rd16(m->mem, ds, (uint16_t)(rec + 4));
        int dx = (int16_t)(rd16(m->mem, ds, 0xC0D0) - (uint16_t)x), dy = (int16_t)(rd16(m->mem, ds, 0xC0DE) - (uint16_t)y);      /* point_range, then vg_dist */
        dx = dx < 0 ? -dx : dx; dy = dy < 0 ? -dy : dy;
        int range = (dx > dy ? dx : dy) + ((dx > dy ? dy : dx) >> 1);
        if (range > 0x7FFF) range = 0x7FFF;
        if (on == 1 && (range < 4800 || range > g_distance)) continue;                              /* the game draws it, or the setting's reach ends */
        if (g_air_nlate < 64) { g_air_late[g_air_nlate].i = i; g_air_late[g_air_nlate].range = range; g_air_late[g_air_nlate].m = m; g_air_late[g_air_nlate].colour = 0xFF0Fu; g_air_late[g_air_nlate].tw = 0.0; g_air_nlate++; }   /* white, as the game's own (9B16); without it the dot took colour 0 (black) or an earlier weapon's */
    }
}

/* F117_STAGE_PUFFS=1 (diagnostic, the proof of the smoke puff overlay): no recorded flight has a smoke trail, so each frame, in the render copy only (it is thrown away and the real game
 * is not touched), four puffs are put into the game's own trail table (16 slots of 8 bytes at DS:3A08: east, north, altitude, age; matched.c 34606) at world positions that project (by the
 * live matrix at B082, B792's pairing, fixmul = a * b / 32768) to chosen screen points at depth [DEBE] = -8: left margin, across the left edge, across the right edge, right margin. The
 * game's own puff loop (9A04) then draws them through its normal sprite path. Positions are solved from the view's camera: the aircraft in the cockpit views, in the outside
 * views less the camera's own offset (view_camera_offset, as B5DC subtracts it; 18 Dec). */
static void stage_puffs(machine_t *m)
{
    static int on = -1, blast = -1;
    if (on < 0) { on = getenv("F117_STAGE_PUFFS") != NULL; blast = getenv("F117_STAGE_BLAST") != NULL; }
    if (!on && !blast) return;
    const uint16_t ds = m->cpu.seg[S_DS];
    int cx, cy, ca; view_camera_offset(m, ds, &cx, &cy, &ca);
    double A[3][3];
    for (int a = 0; a < 3; a++) for (int c = 0; c < 3; c++) A[a][c] = (int16_t)rd16(m->mem, ds, (uint16_t)(0xB082 + 6 * c + 2 * a)) / 32768.0;   /* comp_a = sum_c A[a][c] * v_c, v = (east offset, altitude offset, north offset) */
    const double det = A[0][0] * (A[1][1] * A[2][2] - A[1][2] * A[2][1]) - A[0][1] * (A[1][0] * A[2][2] - A[1][2] * A[2][0]) + A[0][2] * (A[1][0] * A[2][1] - A[1][1] * A[2][0]);
    if (fabs(det) < 0.5) return;
    double inv[3][3];
    inv[0][0] = (A[1][1] * A[2][2] - A[1][2] * A[2][1]) / det; inv[0][1] = (A[0][2] * A[2][1] - A[0][1] * A[2][2]) / det; inv[0][2] = (A[0][1] * A[1][2] - A[0][2] * A[1][1]) / det;
    inv[1][0] = (A[1][2] * A[2][0] - A[1][0] * A[2][2]) / det; inv[1][1] = (A[0][0] * A[2][2] - A[0][2] * A[2][0]) / det; inv[1][2] = (A[0][2] * A[1][0] - A[0][0] * A[1][2]) / det;
    inv[2][0] = (A[1][0] * A[2][1] - A[1][1] * A[2][0]) / det; inv[2][1] = (A[0][1] * A[2][0] - A[0][0] * A[2][1]) / det; inv[2][2] = (A[0][0] * A[1][1] - A[0][1] * A[1][0]) / det;
    const int rows = rd16(m->mem, ds, 0x368C) != 0, zoom = m->mem[(((uint32_t)ds << 4) + 0x294B) & 0xFFFFF] != 0;
    const int off = rows ? (zoom ? 0x3C : 0x34) : 0x64;
    static const int px_m[4] = { -40, 8, 312, 358 }, px_c[4] = { 100, 140, 180, 220 };
    static int pcycle = -1; if (pcycle < 0) pcycle = getenv("F117_STAGE_PUFFS_CYCLE") != NULL;
    /* F117_STAGE_PUFFS_CYCLE=1 (the R113 video): four puffs across the middle whose ages run on as the game's do, one step every 8 frames (DS:3D8E), 4 apart */
    const int *px = pcycle ? px_c : px_m;
    int age[4];
    for (int i = 0; i < 4; i++) age[i] = pcycle ? (int)((((unsigned)rd16(m->mem, ds, 0x3D8E) - 1u) >> 3) + 4u * (unsigned)i) & 15 : i;   /* the game ages a puff when the count is a multiple of 8 before it goes up (frame_trail): after the step, (count - 1) >> 3 */
    /* F117_STAGE_DEPTH=Z and F117_STAGE_ROW=Y (the layering pictures): the staged puffs and blast at depth Z (default 64) and screen row Y (default 40 for the puffs,
     * 60 for the blast), to put them behind or in front of a model */
    static double sdepth = -1.0; static int srow = -2;
    if (sdepth < 0.0) { const char *e = getenv("F117_STAGE_DEPTH"); sdepth = e ? atof(e) : 64.0; const char *r = getenv("F117_STAGE_ROW"); srow = r ? atoi(r) : -1; }
    for (int i = 0; i < 4 && on; i++) {
        const double zc = -sdepth;                                            /* default [DEBE] = z' >> 3 = -8: the sprite is 256 / 8 = 32 wide before the age's scale */
        const double xc = (px[i] - 160) * zc / 256.0, q = ((srow >= 0 ? srow : 40) - off) * 4.0 / 3.0, yc = q * zc / 256.0;
        const double c[3] = { xc, yc, zc };
        double v[3];
        for (int r = 0; r < 3; r++) v[r] = inv[r][0] * c[0] + inv[r][1] * c[1] + inv[r][2] * c[2];
        const int ox = (int)lround(v[0]), oa = (int)lround(v[1]), oy = (int)lround(v[2]);
        const uint16_t slot = (uint16_t)(0x3A08 + 8 * (8 + i));
        wr16(m->mem, ds, slot, (uint16_t)(rd16(m->mem, ds, 0xC0D0) - (uint16_t)cx - (uint16_t)ox));
        wr16(m->mem, ds, (uint16_t)(slot + 2), (uint16_t)(rd16(m->mem, ds, 0xC0DE) + (uint16_t)cy + (uint16_t)oy));
        wr16(m->mem, ds, (uint16_t)(slot + 4), (uint16_t)(rd16(m->mem, ds, 0x2DF4) + (uint16_t)((ca + oa) * 32)));
        wr16(m->mem, ds, (uint16_t)(slot + 6), (uint16_t)age[i]);
    }
    if (blast) {                                    /* F117_STAGE_BLAST=X: an air blast (no unit followed) at screen x X (default -30), depth -8, clock 0Ch (phase 4);
                                                     * F117_STAGE_BLAST_CYCLE=1: the clock runs 10h down to 1 by the game's frame counter (DS:3D8E, one step a frame), then 8 frames
                                                     * without a blast, over and over (the R113 video: the copy is thrown away, so the clock is set again each frame) */
        const int bx = atoi(getenv("F117_STAGE_BLAST"));
        const double zc = -sdepth, xc = ((bx ? bx : -30) - 160) * zc / 256.0, q = ((srow >= 0 ? srow : 60) - off) * 4.0 / 3.0, yc = q * zc / 256.0;
        const double c[3] = { xc, yc, zc };
        double v[3];
        for (int r = 0; r < 3; r++) v[r] = inv[r][0] * c[0] + inv[r][1] * c[1] + inv[r][2] * c[2];
        const int ox = (int)lround(v[0]), oa = (int)lround(v[1]), oy = (int)lround(v[2]);
        wr16(m->mem, ds, 0xC0CC, (uint16_t)(rd16(m->mem, ds, 0xC0D0) - (uint16_t)cx - (uint16_t)ox));
        wr16(m->mem, ds, 0xC0D6, (uint16_t)(rd16(m->mem, ds, 0xC0DE) + (uint16_t)cy + (uint16_t)oy));
        wr16(m->mem, ds, 0xC0DC, (uint16_t)(rd16(m->mem, ds, 0x2DF4) + (uint16_t)((ca + oa) * 32)));
        wr16(m->mem, ds, 0x992E, 0xFFFF);
        static int cycle = -1; if (cycle < 0) cycle = getenv("F117_STAGE_BLAST_CYCLE") != NULL;
        const unsigned k = (unsigned)rd16(m->mem, ds, 0x3D8E) % 24u;
        wr16(m->mem, ds, 0x9D3C, cycle ? (uint16_t)(k < 16 ? 16 - k : 0) : 0x000C);
    }
}

void rerun_stage_effects(machine_t *m) { stage_puffs(m); }

static F117_TLS int g_probe_label_k = -1, g_probe_marker_k = -1;   /* F117_RING_PROBE=1 (diagnostic): hooks at B4F5 (marker label) and B171 (lock marker) */
/* R124: the game keeps at most 50 deferred objects ([49F4] pointers at 4E6C to 22-byte records at 4A20, the farthest first), and a full list
 * drops its farthest for each new one (VGAME DB3C). A wide view or a farther Draw distance meets that limit over busy ground, and far mountains
 * and buildings vanished. In Remastered's copy every dropped record is kept, and when the game draws the list (DC46, called from D87C) all of
 * them are drawn, farthest first, 50 at a time: the list is filled again and the routine called once more for each lot. The game's own 4:3
 * picture at its own distance keeps the limit. F117_DEFER_ALL=0 turns this off. */
#define DEFER_LIST 50
#define DEFER_REC 22
#define DEFER_MORE 1024
static F117_TLS struct { const machine_t *m; int n, total, at; uint8_t rec[DEFER_MORE + DEFER_LIST][DEFER_REC]; } g_defer;

static void defer_begin(machine_t *m, int scene)         /* a terrain walk starts; scene: the forward view's, not the camera display's */
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("F117_DEFER_ALL"); on = !(e && atoi(e) == 0); }
    g_defer.m = on && scene && g_collector.overlay_rect && (g_air_pct > 130 || g_distance > 0) ? m : NULL;     /* 130: the 4:3 picture (rerun_set_wide) */
    g_defer.n = g_defer.total = g_defer.at = 0;
}

static void defer_keep(machine_t *m)                     /* DB3C: a new object; a full list is about to drop its first */
{
    const uint16_t ds = m->cpu.seg[S_DS];
    if (g_defer.m != m || rd16(m->mem, ds, 0x49F4) != DEFER_LIST || g_defer.n >= DEFER_MORE) return;
    const uint16_t at = rd16(m->mem, ds, 0x4E6C);
    for (int i = 0; i < DEFER_REC; i++) g_defer.rec[g_defer.n][i] = m->mem[(((uint32_t)ds << 4) + (uint16_t)(at + i)) & 0xFFFFF];
    g_defer.n++;
}

static int32_t defer_distance(const uint8_t *r) { return (int32_t)((uint32_t)r[0] | (uint32_t)r[1] << 8 | (uint32_t)r[2] << 16 | (uint32_t)r[3] << 24); }

static void defer_draw(machine_t *m)                     /* DC46: the list is about to be drawn */
{
    cpu_t *c = &m->cpu;
    const uint16_t ds = c->seg[S_DS];
    {   /* F117_DEFER_STATS=1 (diagnostic): how often the list is full when it is drawn, and how many dropped objects were kept */
        static int on = -1; static F117_TLS unsigned pictures, full, most;
        if (on < 0) on = getenv("F117_DEFER_STATS") != NULL;
        if (on && rd16(m->mem, c->seg[S_SS], c->r[R_SP]) == 0xD883) {
            if (rd16(m->mem, ds, 0x49F4) >= DEFER_LIST) full++;
            const unsigned kept = g_defer.m == m ? (unsigned)g_defer.n : 0;
            if (kept > most) most = kept;
            if (++pictures % 100 == 0) fprintf(stderr, "[defer] full in %u of %u pictures; %u dropped objects kept now, %u at most\n", full, pictures, kept, most);
        }
    }
    if (g_defer.m != m || (!g_defer.n && !g_defer.total)) return;
    if (!g_defer.total) {
        if (rd16(m->mem, c->seg[S_SS], c->r[R_SP]) != 0xD883) return;
        const int count = rd16(m->mem, ds, 0x49F4);
        for (int k = 0; k < count && k < DEFER_LIST; k++) {
            const uint16_t at = rd16(m->mem, ds, (uint16_t)(0x4E6C + 2 * k));
            for (int i = 0; i < DEFER_REC; i++) g_defer.rec[g_defer.n][i] = m->mem[(((uint32_t)ds << 4) + (uint16_t)(at + i)) & 0xFFFFF];
            g_defer.n++;
        }
        g_defer.total = g_defer.n; g_defer.at = 0;
        for (int k = 1; k < g_defer.total; k++) {        /* the farthest first, equal ones as the list had them. Nearly sorted already */
            uint8_t r[DEFER_REC]; memcpy(r, g_defer.rec[k], DEFER_REC);
            const int32_t d = defer_distance(r); int j = k;
            for (; j > 0 && defer_distance(g_defer.rec[j - 1]) < d; j--) memcpy(g_defer.rec[j], g_defer.rec[j - 1], DEFER_REC);
            memcpy(g_defer.rec[j], r, DEFER_REC);
        }
    }
    const int left = g_defer.total - g_defer.at, lot = left > DEFER_LIST ? (left - 1) % DEFER_LIST + 1 : left;     /* the last lot is the nearest 50: the game's own list */
    for (int k = 0; k < lot; k++) {
        const uint16_t at = (uint16_t)(0x4A20 + DEFER_REC * k);
        wr16(m->mem, ds, (uint16_t)(0x4E6C + 2 * k), at);
        for (int i = 0; i < DEFER_REC; i++) m->mem[(((uint32_t)ds << 4) + (uint16_t)(at + i)) & 0xFFFFF] = g_defer.rec[g_defer.at + k][i];
    }
    wr16(m->mem, ds, 0x49F4, (uint16_t)lot);
    g_defer.at += lot;
    if (g_defer.at < g_defer.total) cpu_push16(c, 0xDC46);     /* returns here for the next lot */
    else g_defer.m = NULL;
}

static int wide_air_exec(void *user, machine_t *m, unsigned k)
{
    if (m->cpu.ip == 0xDB3C) { defer_keep(m); return 0; }
    if (m->cpu.ip == 0xDC46) { defer_draw(m); return 0; }
    if (m->cpu.ip == 0xC702) { camera_bearing(m); return 0; }
    if (m->cpu.ip == 0xDFA9) { camera_exact(m); return 0; }
    if (m->cpu.ip == 0x03AB) return turn_exact(m);
    if (clean_cut_exec(m) || map_slide_exec(m) || glide_exec(m)) return 0;
    if (m->cpu.ip == 0x0317) { if (g_collector.mfd_pose) g_collector.mfd_pose(g_collector.user, m); return 0; }
    if (m->cpu.ip == 0x06B5 || m->cpu.ip == 0x0A33) { if (g_collector.model_step) g_collector.model_step(g_collector.user, m); return 0; }
    if ((int)k == g_probe_label_k || (int)k == g_probe_marker_k) {   /* log the arguments (cdecl: [sp+2..] after the return address) */
        const uint16_t ds = m->cpu.seg[S_DS], ss = m->cpu.seg[S_SS], sp = m->cpu.r[R_SP];
        if ((int)k == g_probe_label_k)
            fprintf(stderr, "[ring-probe] clock %llu B4F5 label text %04X pen %d margin %d ret %04X | 4A10 %u 4A18 %u 368C %u 294B %u countdown %d S %d\n", (unsigned long long)m->cpu.icount,
                    rd16(m->mem, ss, (uint16_t)(sp + 2)), (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 4)), (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 6)), rd16(m->mem, ss, sp),
                    rd16(m->mem, ds, 0x4A10), rd16(m->mem, ds, 0x4A18), rd16(m->mem, ds, 0x368C), m->mem[(((uint32_t)ds << 4) + 0x294B) & 0xFFFFF], (int16_t)rd16(m->mem, ds, 0x3D98), (int16_t)rd16(m->mem, ds, 0x368E));
        else
            fprintf(stderr, "[ring-probe] clock %llu B171 marker x %d y %d size %d locked %d pen %d ret %04X\n", (unsigned long long)m->cpu.icount, (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 2)), (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 4)),
                    (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 6)), (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 8)), (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 10)), rd16(m->mem, ss, sp));
        return 0;
    }
    if ((int)k == g_proj_k && m->cpu.ip == 0xBB0D && g_air_hold_id > 0 && air_lift_enabled() &&
        rd16(m->mem, m->cpu.seg[S_SS], m->cpu.r[R_SP]) == 0x9B11) air_lift(m, g_air_hold_id);   /* R102: a held aircraft's model, past the object far limits */
    if ((int)k == g_proj_k) return projectile_exact_exec(m);   /* BB0D: a close projectile at its exact interpolated position (R52) */
    if ((int)k == g_walk_k) {
        /* VGAME BCEF's camera MFD uses the guest terrain walk, as the
         * cockpit receives its image from the original drawing pass. */
        if (rd16(m->mem, m->cpu.seg[S_SS], m->cpu.r[R_SP]) == 0xC254) { g_mfd_drawn = 1; mfd_exact(m); defer_begin(m, 0); return 0; }
        if (!g_walk_busy) defer_begin(m, 1);
        g_walk_calls++;
        g_npend = 0;                                /* a frame's pending far overlays never carry over */
        g_air_nlate = 0;
        air_unlift(m);
        g_air_nheld = 0;
        stage_puffs(m);
        far_aircraft_dots(m);
        {   /* F117_VIEW_LOG=1 (diagnostic): once per frame the view matrix words [49BE..] and the aircraft test's [B082..] (the turned-view reference warps one
             * view to the other with them), the heading [2DEE], the picture's row offset flags [368C] [294B] and the clock */
            static int vlog = -1;
            if (vlog < 0) vlog = getenv("F117_VIEW_LOG") != NULL;
            if (vlog) {
                const uint16_t dsv = m->cpu.seg[S_DS];
                fprintf(stderr, "[view] ds %04X clock %llu heading %u 368C %u 294B %u 49BE", dsv, (unsigned long long)m->cpu.icount, rd16(m->mem, dsv, 0x2DEE), rd16(m->mem, dsv, 0x368C), m->mem[(((uint32_t)dsv << 4) + 0x294B) & 0xFFFFF]);
                for (int i = 0; i < 9; i++) fprintf(stderr, " %d", (int)(int16_t)rd16(m->mem, dsv, (uint16_t)(0x49BE + 2 * i)));
                fprintf(stderr, " B082");
                for (int i = 0; i < 9; i++) fprintf(stderr, " %d", (int)(int16_t)rd16(m->mem, dsv, (uint16_t)(0xB082 + 2 * i)));
                fputc(10, stderr);
            }
        }
        { static int init; if (!init) { init = 1; if (getenv("F117_FAR_WALKER")) g_far_native = 0; } }
        return g_walk_busy ? 0 : (g_far_native ? far_scenery(m) : walk_second(m));
    }
    if ((int)k == g_air_ret_k) {         /* 9BDF: back from B5DC for an aircraft; the arguments x, y, alt are still at SS:SP */
        const uint16_t dsr = m->cpu.seg[S_DS], ssr = m->cpu.seg[S_SS], spr = m->cpu.r[R_SP];
        if (!(m->mem[(((uint32_t)dsr << 4) + 0xC0A6) & 0xFFFFF] & 0x80)) {
            const int16_t x = (int16_t)rd16(m->mem, ssr, spr), y = (int16_t)rd16(m->mem, ssr, (uint16_t)(spr + 2)), alt = (int16_t)rd16(m->mem, ssr, (uint16_t)(spr + 4));
            const int16_t ox = (int16_t)(rd16(m->mem, dsr, 0xC0D0) - (uint16_t)x), oy = (int16_t)((uint16_t)y - rd16(m->mem, dsr, 0xC0DE));
            const int16_t oa = (int16_t)((int16_t)((uint16_t)alt - rd16(m->mem, dsr, 0x2DF4)) >> 5);
            const int16_t v[3] = { ox, oa, oy };
            int32_t comp[3];
            for (int a = 0; a < 3; a++) { comp[a] = 0; for (int c = 0; c < 3; c++) comp[a] += air_fixmul(g_air_orig[c][a], v[c]); }
            static unsigned long long total, match_pos, match_neg, offscreen_game, inside_wide; static unsigned shown;
            const uint16_t gx = rd16(m->mem, dsr, 0x4A10), gy = rd16(m->mem, dsr, 0x4A18);
            const int64_t zp = comp[2];
            if (zp != 0) {
                const int64_t sx_pos = ((int64_t)comp[0] * 256) / zp + 0xA0, sx_neg = ((int64_t)comp[0] * 256) / (-zp) + 0xA0;
                if (gx != 0xFFFF) {
                    total++;
                    {   /* the y the margin dots use (F117_WIDE_DOTS), against the game's [4A18] */
                        static unsigned long long ytotal, ymatch; static unsigned yshown;
                        const int16_t q = (int16_t)(((int64_t)comp[1] * 256) / zp);
                        int16_t sy = (int16_t)(q - (int16_t)(q >> 2));
                        if (rd16(m->mem, dsr, 0x368C)) sy = (int16_t)(sy + (m->mem[(((uint32_t)dsr << 4) + 0x294B) & 0xFFFFF] ? 0x3C : 0x34)); else sy = (int16_t)(sy + 0x64);
                        ytotal++; if ((uint16_t)sy == gy) ymatch++;
                        else if (yshown < 6) { yshown++; fprintf(stderr, "[air-probe] y: game %u, formula %d (q %d)\n", gy, sy, q); }
                        if (ytotal % 100 == 0) fprintf(stderr, "[air-probe] y formula matched %llu of %llu on-screen points\n", ymatch, ytotal);
                    }
                    if ((uint16_t)sx_pos == gx) match_pos++;
                    if ((uint16_t)sx_neg == gx) match_neg++;
                    if (shown < 8 && (uint16_t)sx_pos != gx && (uint16_t)sx_neg != gx) { shown++; fprintf(stderr, "[air-probe] game x %u y %u; x' %d y' %d z' %d -> pos %lld neg %lld\n", gx, gy, comp[0], comp[1], comp[2], (long long)sx_pos, (long long)sx_neg); }
                } else {
                    offscreen_game++;
                    static unsigned long long behind, left_far, left_near, right_near, right_far, centre;
                    const int64_t sx = ((int64_t)comp[0] * 256) / zp + 0xA0;
                    if (zp > 0) behind++;                       /* z' is negative in front */
                    else if (sx < -160) left_far++; else if (sx < 0) left_near++; else if (sx >= 640) right_far++; else if (sx >= 320) right_near++; else centre++;
                    if (offscreen_game % 500 == 0) fprintf(stderr, "[air-probe] %llu points off screen for the game (and %llu compared on screen, + formula matched %llu): behind the eye %llu; in front with the true x < -160: %llu, -160..-1: %llu, 0..319 (cut by the view's rows or cone): %llu, 320..639: %llu, 640 or more: %llu\n", offscreen_game, total, match_pos, behind, left_far, left_near, centre, right_near, right_far);
                }
                if (total && total % 25 == 0 && 0) fprintf(stderr, "[air-probe]");
                (void)inside_wide;
            }
        }
        return 0;
    }
    if ((int)k != g_air_k) {
        return g_collector.exec ? g_collector.exec(user, m, k) : 0;
    }
    air_unlift(m);                                   /* R102: the lift lasts one model call */
    const uint16_t ds = m->cpu.seg[S_DS];
    if (!g_air_done) {
        g_air_done = 1;
        g_dot_prev.valid = 0;                    /* the margin dots' check never spans two frames */
        g_marker_audit.caller = 0; g_impact.valid = 0;
        /* Row a of the matrix is the words at B082 + 2a, B088 + 2a and B08E + 2a (a = 0 x', 1 y', 2 z'). The x row is divided by the width
         * factor three times over (the cone; the test is on the centre), and all three rows by the reach: the aircraft's size indicator [DEBE]
         * is z' >> 3 and the game draws a model only
         * once it is big enough (else a dot), while every screen position is a ratio of the three and does not move, so dividing them all
         * by 2 makes an aircraft a model at twice the distance. The reach follows Draw distance (air_reach, R72 A8). */
        const int reach = air_reach();
        static int probe = -1;
        if (probe < 0) probe = getenv("F117_WIDE_AIR_PROBE") != NULL;
        static int turned_dots = -1; if (turned_dots < 0) turned_dots = getenv("F117_WIDE_DOTS_TURNED") != NULL;   /* with F117_TURN_VIEW: the game's own dots and the predictions use the turned scene's matrix, so a dot that is in the margin unturned is in the middle turned (test only) */
        {   /* F117_MATRIX_LOG=1 (test only): the matrix B5DC uses (B082) and the scene's (49BE), word by word, to fit the one from the other */
            static int ml = -1, nml; if (ml < 0) ml = getenv("F117_MATRIX_LOG") != NULL;
            if (ml && nml++ < 3) { fprintf(stderr, "[matrix] clock %llu B082:", (unsigned long long)m->cpu.icount); for (int i = 0; i < 9; i++) fprintf(stderr, " %d", (int)(int16_t)rd16(m->mem, ds, (uint16_t)(0xB082 + 2 * i)));
                fprintf(stderr, " | 49BE:"); for (int i = 0; i < 9; i++) fprintf(stderr, " %d", (int)(int16_t)rd16(m->mem, ds, (uint16_t)(0x49BE + 2 * i))); fputc(10, stderr); } }
        for (int a = 0; a < 3; a++)
            for (int c = 0; c < 3; c++) {
                const uint16_t at = (uint16_t)(0xB082 + 6 * c + 2 * a);
                int64_t w = (int16_t)rd16(m->mem, ds, at);
                if (turned_dots) { const int16_t t = (int16_t)rd16(m->mem, ds, (uint16_t)(0x49BE + 6 * c + 2 * a)); w = ((a == 1) != (c == 1)) ? -t : t; }   /* M_B = D M_49 D, D = diag(1, -1, 1) (audit, 11 Nov): the turned scene's matrix for the flat things */
                g_air_orig[c][a] = (int16_t)w;
                const int64_t div = (int64_t)reach * (a == 0 ? g_air_pct * 3 : 100);       /* in 1/10000 */
                g_air_r[c][a] = (int16_t)(w * 10000 / ((int64_t)reach * 100));
                g_air_w[c][a] = (int16_t)(w * 10000 / div);
                g_air_ow[c][a] = (int16_t)(a == 0 ? w * 10000 / ((int64_t)g_air_pct * 300) : w);
                if (!probe && g_air_dots <= 0) wr16(m->mem, ds, at, (uint16_t)(int16_t)(w * 10000 / div));
            }
    }
    /* The test is on the aircraft's centre, so a jet right beside the viewer, its centre level with the eye or just behind it, was dropped
     * while its nose or tail was still in view. For the aircraft walk's call (the one returning to 9BDF) such a jet, its centre less than its
     * size (F117_AIR_RADIUS, 0: off) behind the eye, is tested at a point moved forward along the view to just in front of the eye. A jet in
     * front is left alone: the same depth also says how near it is ([DEBE], a model only when near), so moving every jet would turn near
     * ones into dots. Only the copy's test sees the moved point (the arguments are the caller's copies, dropped after the call), and the model
     * is drawn at its own position, Remastered clipping what is behind the eye. The offsets are x = C0D0 - x, y = y - C0DE and
     * alt = (alt - 2DF4) >> 5, and B792 pairs the z' column's words with them as B082 + 4 with x, B088 + 4 with alt and B08E + 4 with y;
     * z' is negative in front. */
    const uint16_t ss = m->cpu.seg[S_SS], sp = m->cpu.r[R_SP];
    static int radius = -1;
    if (radius < 0) { const char *e = getenv("F117_AIR_RADIUS"); radius = e ? atoi(e) : 800; }
    if (radius > 0 && rd16(m->mem, ss, sp) == 0x9BDF) {                          /* every view (18 Dec): B5DC's offsets less the outside camera's */
        int cx, cy, ca; view_camera_offset(m, ds, &cx, &cy, &ca);
        const double wx = (int16_t)rd16(m->mem, ds, 0xB082 + 4), wa = (int16_t)rd16(m->mem, ds, 0xB088 + 4), wy = (int16_t)rd16(m->mem, ds, 0xB08E + 4);
        const double l = sqrt(wx * wx + wa * wa + wy * wy);
        const int16_t x = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 2)), y = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 4)), alt = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 6));
        const double ox = (int16_t)(rd16(m->mem, ds, 0xC0D0) - (uint16_t)x - (uint16_t)cx), oy = (int16_t)((uint16_t)y - rd16(m->mem, ds, 0xC0DE) - (uint16_t)cy);
        const double oa = ((int16_t)((uint16_t)alt - rd16(m->mem, ds, 0x2DF4)) >> 5) - ca;
        const double along = l > 0.0 ? (wx * ox + wy * oy + wa * oa) / l : -1.0;   /* the centre's distance behind the eye (negative: in front) */
        if (along > -16.0 && along < radius) {
            const double step = along + 16.0;                                           /* to 16 units in front */
            const int sx = (int)lround(-step * wx / l), sy = (int)lround(-step * wy / l), sa = (int)lround(-step * wa / l);
            wr16(m->mem, ss, (uint16_t)(sp + 2), (uint16_t)(x - sx));
            wr16(m->mem, ss, (uint16_t)(sp + 4), (uint16_t)(y + sy));
            wr16(m->mem, ss, (uint16_t)(sp + 6), (uint16_t)(alt + 32 * sa));
        }
    }
    if (g_air_dots > 0) {
        /* The routine's depth [DEBE] is the 32-bit z' >> 3 from the matrix in memory (the reach-only one; its z column is the same in both). The caller
         * draws a 3D model when: the aircraft loop (9BDF), [DEBE] < 0 and, shifted right by the byte at [bp - 38], above -32; projectiles (9D89), above -32;
         * the flare (9DFD), between -256 and 0; smoke puffs (9A04) never. Only such a call gets the widened x row (its model is placed by its own position);
         * every other call keeps the game's placement and cull, so a far dot lands where the original puts it. */
        /* Which matrix the call sees (R44): the Remastered reach (an aircraft or projectile a model at twice the distance) is for the two loops that
         * choose between a model and a dot, and only when the reach says model: then the reach-divided matrix with the widened x row, whose [DEBE]
         * is the one the reach intends. Everything else - every dot, smoke puffs (sized from [DEBE]), the flare's distance, the flight display pass's
         * markers - sees the game's own matrix, so its placement, size and cut are the original's to the pixel (a flare model gets only the widened x
         * row). The dot decision agrees with the game's: a point the reach calls a dot has an even more negative [DEBE] in the game's own matrix. */
        const uint16_t ret = rd16(m->mem, ss, sp);
        int16_t v[3];
        air_vector(m, ds, (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 2)), (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 4)), (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 6)), v);
        const int reach_call = ret == 0x9BDF || ret == 0x9D89;
        int32_t z = 0;
        for (int c = 0; c < 3; c++) z += air_fixmul(reach_call ? g_air_r[c][2] : g_air_orig[c][2], v[c]);
        const int16_t depth = (int16_t)(uint16_t)(z >> 3);
        int model = 0;
        if (ret == 0x9BDF) {
            if (depth < 0) {
                const unsigned cl = m->mem[(((uint32_t)ss << 4) + (uint16_t)(m->cpu.r[R_BP] - 38)) & 0xFFFFF];
                const int16_t shifted = cl >= 15 ? (int16_t)-1 : (int16_t)(depth >> cl);
                model = shifted > -32;
            }
        } else if (ret == 0x9D89) model = depth > -32;
        else if (ret == 0x9DFD) model = depth < 0 && depth > -256;
        g_air_last_model = model;
        int16_t (*mat)[3] = model ? (reach_call ? g_air_w : g_air_ow) : g_air_orig;
        /* R46 (owner, 20 Nov): the aircraft loop's point test also cuts on the screen rows the original cockpit hides, and in the wide margins those rows are visible beside it:
         * the parked jet by the tower vanished while its place in the margin was on screen (default renderer, model 3, 2,359,016,397). For an aircraft the game's own test would drop
         * horizontally (outside its 45-degree cone: the margins) the y row of the point test is divided by F117_WIDE_AIR_UP percent / 100 (default 300), so the vertical cut is that
         * much farther out; an aircraft inside the cone keeps the game's own vertical test, so the 4:3 area is as before. 100 turns it off. The model's pose is not touched. */
        static int up = -1;
        if (up < 0) { const char *e = getenv("F117_WIDE_AIR_UP"); up = e ? atoi(e) : 300; if (up < 100) up = 100; }
        int margin_air = 0;
        if (model && ret == 0x9BDF && up > 100) {
            int32_t xo = 0;
            for (int c = 0; c < 3; c++) xo += air_fixmul(g_air_orig[c][0], v[c]);
            const int32_t zo = z;
            margin_air = abs(xo) > abs(zo);
        }
        for (int a = 0; a < 3; a++)
            for (int c = 0; c < 3; c++)
                wr16(m->mem, ds, (uint16_t)(0xB082 + 6 * c + 2 * a), (uint16_t)(margin_air && a == 1 ? (int)mat[c][a] * 100 / up : mat[c][a]));
        if (ret == 0x9BDF) { g_air_hold = 0; g_air_hold_id = 0; }
        if (ret == 0x9D89) {   static int plog = -1; if (plog < 0) plog = getenv("F117_PROJ_SWAP_LOG") != NULL;   /* R102 item 2 (diagnostic): the projectile loop's model-or-dot choice */
            if (plog) { int32_t zo = 0; for (int c = 0; c < 3; c++) zo += air_fixmul(g_air_orig[c][2], v[c]);
                fprintf(stderr, "[proj-test] clock %llu slot %d model %d depth %d game depth %d\n", (unsigned long long)m->cpu.icount, (int)(int16_t)rd16(m->mem, ss, (uint16_t)(m->cpu.r[R_BP] - 0x22)), model, depth, (int16_t)(uint16_t)(zo >> 3)); } }
        if (model && ret == 0x9BDF && rerun_air_swap()) {    /* R102: the dot is held; the renderer cancels it when the model's faces are big enough (remaster_live.c) */
            int32_t zh = 0;
            for (int c = 0; c < 3; c++) zh += air_fixmul(g_air_orig[c][2], v[c]);
            g_air_hold = zh < 0 ? (int)(-zh > 0x7FFFFFFF ? 0x7FFFFFFF : -zh) : 0;
            const int unit = (int16_t)rd16(m->mem, ss, (uint16_t)(m->cpu.r[R_BP] - 0x22));
            {   static int rl = -1; if (rl < 0) rl = getenv("F117_AIR_REC_LOG") != NULL;   /* (diagnostic) the point test's words beside the model's */
                if (rl && unit >= 0 && unit < 64) { const uint16_t rb = (uint16_t)(0xC16A + 36 * unit);
                    fprintf(stderr, "[air-rec] clock %llu unit %d test %d %d %d model x %d:%u y %d:%u alt %d angles %d %d %d depth %d\n", (unsigned long long)m->cpu.icount, unit,
                            (int16_t)rd16(m->mem, ds, (uint16_t)(rb + 2)), (int16_t)rd16(m->mem, ds, (uint16_t)(rb + 4)), (int16_t)rd16(m->mem, ds, (uint16_t)(rb + 6)),
                            (int16_t)rd16(m->mem, ds, (uint16_t)(rb + 10)), rd16(m->mem, ds, (uint16_t)(rb + 8)), (int16_t)rd16(m->mem, ds, (uint16_t)(rb + 14)), rd16(m->mem, ds, (uint16_t)(rb + 12)),
                            (int16_t)rd16(m->mem, ds, (uint16_t)(rb + 6)), (int16_t)rd16(m->mem, ds, (uint16_t)(rb + 16)), (int16_t)rd16(m->mem, ds, (uint16_t)(rb + 18)), (int16_t)rd16(m->mem, ds, (uint16_t)(rb + 20)), g_air_hold); } }
            if (g_air_hold > 0 && unit >= 0 && unit < 64 && g_air_nheld < 32 && g_collector.overlay_rect) {
                const int16_t x = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 2)), y = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 4));
                int dx = (int16_t)(rd16(m->mem, ds, 0xC0D0) - (uint16_t)x), dy = (int16_t)(rd16(m->mem, ds, 0xC0DE) - (uint16_t)y);
                dx = dx < 0 ? -dx : dx; dy = dy < 0 ? -dy : dy;
                int range = (dx > dy ? dx : dy) + ((dx > dy ? dy : dx) >> 1);
                if (range > 0x7FFF) range = 0x7FFF;
                g_air_hold_id = ++g_air_held_seq > 0 ? g_air_held_seq : (g_air_held_seq = 1);
                g_air_hold_unit = unit;
                g_air_held[g_air_nheld].id = g_air_hold_id; g_air_held[g_air_nheld].unit = unit; g_air_held[g_air_nheld].range = range;
                g_air_held[g_air_nheld].cancelled = 0; g_air_held[g_air_nheld].m = m;
                g_air_held[g_air_nheld].would_cull = 0; g_air_held[g_air_nheld].would_cull_set = 0; g_air_held[g_air_nheld].have_centre = 0; g_air_nheld++;
            }
        } else if (model && ret == 0x9BDF && g_collector.overlay_rect) {   /* R72 A9: the reach makes this aircraft a model where the game would draw its one-pixel dot; a model smaller than a pixel shows nothing, so the dot stays too */
            static int keep = -1; if (keep < 0) { const char *e = getenv("F117_AIR_REACH_DOT"); keep = !(e && atoi(e) == 0); }
            int32_t zg = 0;
            for (int c = 0; c < 3; c++) zg += air_fixmul(g_air_orig[c][2], v[c]);
            const int16_t dg = (int16_t)(uint16_t)(zg >> 3);
            const unsigned clg = m->mem[(((uint32_t)ss << 4) + (uint16_t)(m->cpu.r[R_BP] - 38)) & 0xFFFFF];
            const int game_model = dg < 0 && (clg >= 15 ? -1 : (int16_t)(dg >> clg)) > -32;
            const int unit = (int16_t)rd16(m->mem, ss, (uint16_t)(m->cpu.r[R_BP] - 0x22));
            if (keep && !game_model && unit >= 0 && unit < 64 && g_air_nlate < 64) {
                const int16_t x = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 2)), y = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 4));
                int dx = (int16_t)(rd16(m->mem, ds, 0xC0D0) - (uint16_t)x), dy = (int16_t)(rd16(m->mem, ds, 0xC0DE) - (uint16_t)y);
                dx = dx < 0 ? -dx : dx; dy = dy < 0 ? -dy : dy;
                int range = (dx > dy ? dx : dy) + ((dx > dy ? dy : dx) >> 1);
                if (range > 0x7FFF) range = 0x7FFF;
                g_air_late[g_air_nlate].i = unit; g_air_late[g_air_nlate].range = range; g_air_late[g_air_nlate].m = m;
                g_air_late[g_air_nlate].pt[0] = x; g_air_late[g_air_nlate].pt[1] = y; g_air_late[g_air_nlate].pt[2] = (int16_t)rd16(m->mem, ss, (uint16_t)(sp + 6));
                g_air_late[g_air_nlate].colour = 0xFF0Fu; g_air_late[g_air_nlate].tw = 0.0; g_air_nlate++;
            }
        }
        wide_dot_at_entry(m, ds, ss, sp, (model && ret != 0x9DFD) ? 0 : ret);
    }
    return 0;
}

/* ---- The copy on a fiber (Windows): a sliced copy yields from any yield point (between machine slices, every 64 placements of the far scenery) back to the display loop when its
 * wall-time budget is spent, and is resumed where it stopped on the next call of rerun_step. Same thread, so the observer, the recompiled-code runtime and the thread-local
 * state behave as in rerun_draw. A copy run without a budget (rerun_draw) does not use the fiber. Elsewhere the copy yields only between machine slices. */
#ifdef _WIN32
static F117_TLS void *g_fiber, *g_main_fiber;
static F117_TLS int g_in_fiber, g_fiber_done;
static F117_TLS double g_deadline_ms = 1e300;
static F117_TLS int g_fiber_failed;
#endif
/* F117_COPY_THREAD=1 (Part B, off by default): a Stage 2 scene copy runs on a thread of its own (rerun_step_scene), start to finish, while the display loop carries on; the loop only
 * polls for the end. The thread has its own observer and fixes state (thread-local), and parks at the copy's yield points while the runtime changes its program table (a module load or
 * an override switch: recomp_set_quiesce), when the job in flight is marked stale and its result is dropped. */
static atom_int g_q_flag, g_q_parked, g_thr_done, g_stale;
static int g_thr_started;                    /* the main thread's own */
static void *g_thr_go, *g_thr_fin, *g_thr_h;
static F117_TLS int g_on_copy_thread;
static void (*g_thr_init)(void);
static int g_thr_mode = -1;
void rerun_set_thread_init(void (*fn)(void)) { g_thr_init = fn; }
static void rerun_yield_point(void)
{
#ifdef _WIN32
    if (g_in_fiber && walk_ms() >= g_deadline_ms) SwitchToFiber(g_main_fiber);
#endif
    if (g_on_copy_thread && atom_get(&g_q_flag)) {      /* the runtime is changing its program table: wait here until it is done */
        atom_set(&g_q_parked, 1);
        while (atom_get(&g_q_flag)) g_hostsync->nap();
        atom_set(&g_q_parked, 0);
    }
}
static F117_TLS machine_t *g_run_machine;
static F117_TLS uint64_t g_run_limit;
/* the copy's machine loop: until the frame closes, the instruction limit or a fault */
static int copy_run_body(void)
{
    machine_t *s = g_run_machine;
    while (!g_done && s->cpu.icount < g_run_limit) {
        if (machine_run(s, s->cpu.icount + 20000) != RUN_SLICE) return 1;
        rerun_yield_point();
    }
    return 0;
}
#ifdef _WIN32
static void CALLBACK copy_fiber_proc(void *arg)
{
    (void)arg;
    g_fiber_failed = copy_run_body();
    g_fiber_done = 1;
    for (;;) SwitchToFiber(g_main_fiber);        /* a fiber must not return */
}
#endif

/* ---- A copy run in slices (Part B, Stage 2): rerun_begin does the setup, rerun_step runs the copy for a wall-time budget and puts the real observer back in between, so the
 * display loop can spend a few milliseconds a frame on a copy instead of seventeen at once. The copy needs the snapshots only in rerun_begin (it takes its own copy of the
 * memory and of the fixes' state there); one copy at a time. rerun_draw below is begin and step without a budget. */
static F117_TLS struct {
    int running, began, ok, check;
    rerun_list *out;
    const machine_t *real_machine;
    uint64_t start, limit, a_icount;
    int (*marker_next_exec)(void *, machine_t *, unsigned);
} g_job;
static F117_TLS void *g_cpend, *g_cfix;     /* the copy's own observer and fixes state, kept while the real ones are in place between slices */

static int marker_copy_exec(void *user, machine_t *m, unsigned k)
{
    if (k < m->exec_hook_n) {
        if (m->exec_hook[k].ip == 0x1450) marker_view_capture(&g_marker_audit, m);
        if (m->exec_hook[k].ip == 0xB5DC)
            marker_projection_capture(&g_marker_audit, m, rd16(m->mem, m->cpu.seg[S_SS], m->cpu.r[R_SP]));
    }
    return g_job.marker_next_exec ? g_job.marker_next_exec(user, m, k) : 0;
}

/* F117_EYE_AT=EAST,NORTH,HEIGHT[,HEADING,PITCH,ROLL[,VIEW]] (diagnostic, pictures from anywhere; owner 18 Dec): the copy's eye put at a map position
 * in scene units - EAST is [BA3C] and NORTH is [C056] (32 bits each; the static audits' x and y; north grows with [C056]), and the map cells
 * [C0D0] = EAST >> 5 and [C0DE] = (100000h - NORTH) >> 5 follow - at HEIGHT ([2DF4]), turned to HEADING, PITCH and ROLL in degrees ([2DEE], [2DF0], [2DF2]; 0 north, 90 east), and drawn
 * in VIEW ([C0A6] and the last view [2E7A], hex; only 0, the cockpit, gives the moved eye's picture: see the warning below). Only the copy changes, and
 * it is thrown away: the game runs on as recorded. F117_EYE_AT_FROM=CLOCK starts it at that clock. Applied when the copy starts and again at each frame composition the copy
 * enters (19 Dec): a copy that starts before the game's flight step had its heading and height recomputed by it, so the cockpit-off pictures showed the live attitude. */
static int eye_at_apply(uint8_t *mem, uint16_t ds, uint64_t icount)
{
    static int at_init, at_n; static double at_v[7];
    static unsigned long long at_from;
    if (!at_init) {
        at_init = 1; const char *e = getenv("F117_EYE_AT");
        if (e) {
            char vbuf[16] = ""; at_n = sscanf(e, "%lf,%lf,%lf,%lf,%lf,%lf,%15s", &at_v[0], &at_v[1], &at_v[2], &at_v[3], &at_v[4], &at_v[5], vbuf);
            if (at_n >= 7) at_v[6] = (double)strtoul(vbuf, NULL, 16);
        }
        const char *f = getenv("F117_EYE_AT_FROM"); at_from = f ? strtoull(f, NULL, 0) : 0;
    }
    if (at_n < 3 || icount < at_from) return 0;
    const uint32_t east = (uint32_t)(int64_t)at_v[0], c056 = (uint32_t)(int64_t)at_v[1];
    wr16(mem, ds, 0xBA3C, (uint16_t)east); wr16(mem, ds, 0xBA3E, (uint16_t)(east >> 16));
    wr16(mem, ds, 0xC056, (uint16_t)c056); wr16(mem, ds, 0xC058, (uint16_t)(c056 >> 16));
    wr16(mem, ds, 0xC0D0, (uint16_t)(east >> 5)); wr16(mem, ds, 0xC0DE, (uint16_t)((0x100000u - c056) >> 5));
    wr16(mem, ds, 0x2DF4, (uint16_t)(int16_t)at_v[2]);
    static const uint16_t ang[3] = { 0x2DEE, 0x2DF0, 0x2DF2 };
    for (int k = 0; k < 3 && at_n >= 4 + k; k++) wr16(mem, ds, ang[k], (uint16_t)(int32_t)lround(at_v[3 + k] * 65536.0 / 360.0));
    if (at_n >= 7) { wr16(mem, ds, 0xC0A6, (uint16_t)at_v[6]); wr16(mem, ds, 0x2E7A, (uint16_t)at_v[6]); }
    {   /* Known limit (19 Dec): in any view but the cockpit's ([C0A6] not 0, cockpit off 44h included) the shown picture stays the live eye's although
         * the copy's eye is moved (traced to the scene's entry); say so rather than hand over a picture that is not the moved eye's. */
        static int warned; const uint16_t view = rd16(mem, ds, 0xC0A6);
        if (view && !warned) { warned = 1; fprintf(stderr, "[eye-at] WARNING: view %02X is not the cockpit's: pictures in it show the live eye, not F117_EYE_AT's (only the cockpit view moves)\n", view); }
    }
    g_eye_frac[0] = g_eye_frac[1] = g_eye_frac[2] = 0;
    return 1;
}

/* F117_CAM_AT=AZ,EL,DIST[;AZ,EL,DIST...] (diagnostic, R131: the player's jet from every side): the picture's camera on a circle round the jet - AZ degrees from its nose
 * (0 in front, 90 its right side, 180 behind), EL degrees above it, DIST scene units away (the side view's own is 384) - looking at it. It is the game's chase view (84h) with all
 * 16 remembered places at B094h set to this one (matched.c, compose_preset). With a list, the next one every F117_CAM_PERIOD clocks (default 50000000) from F117_CAM_FROM.
 * F117_CAM_SET=CHUTE,GEAR,BAY also sets the parachute (0, 1), the gear [C09E] (0 up to 3 down) and the bay doors [9908] (0 to 2); -1 leaves one alone.
 * Only the drawing copy changes. The jet's own heading, pitch, bank and place are the flight's. */
static void cam_at_apply(uint8_t *mem, uint16_t ds, uint64_t icount)
{
    enum { MOST = 64 };
    static int init, n, set_n, set[3]; static double at[MOST][3];
    static unsigned long long from, period = 50000000;
    if (!init) {
        init = 1;
        const char *e = getenv("F117_CAM_AT");
        while (e && *e && n < MOST && sscanf(e, "%lf,%lf,%lf", &at[n][0], &at[n][1], &at[n][2]) == 3) { n++; e = strchr(e, ';'); if (e) e++; }
        if ((e = getenv("F117_CAM_FROM")) != NULL) from = strtoull(e, NULL, 0);
        if ((e = getenv("F117_CAM_PERIOD")) != NULL && strtoull(e, NULL, 0)) period = strtoull(e, NULL, 0);
        if ((e = getenv("F117_CAM_SET")) != NULL) set_n = sscanf(e, "%d,%d,%d", &set[0], &set[1], &set[2]);
    }
    if (icount < from) return;
    if (set_n > 0 && set[0] >= 0) mem[(((uint32_t)ds << 4) + 0x9B34) & 0xFFFFF] = (uint8_t)((mem[(((uint32_t)ds << 4) + 0x9B34) & 0xFFFFF] & ~8) | (set[0] ? 8 : 0));
    if (set_n > 1 && set[1] >= 0) wr16(mem, ds, 0xC09E, (uint16_t)set[1]);
    if (set_n > 2 && set[2] >= 0) wr16(mem, ds, 0x9908, (uint16_t)set[2]);
    if (!n) return;
    const double *a = at[(icount - from) / period % (unsigned)n], turn = 3.14159265358979 / 180.0;
    const double bearing = rd16(mem, ds, 0x2DEE) * 360.0 / 65536.0 + a[0], flat = a[2] * cos(a[1] * turn);
    const uint32_t x = (uint32_t)(rd16(mem, ds, 0xBA3C) | (uint32_t)rd16(mem, ds, 0xBA3E) << 16) + (uint32_t)(int32_t)lround(flat * sin(bearing * turn));
    const uint32_t y = (uint32_t)(rd16(mem, ds, 0xC056) | (uint32_t)rd16(mem, ds, 0xC058) << 16) + (uint32_t)(int32_t)lround(flat * cos(bearing * turn));
    const uint16_t word[8] = { (uint16_t)x, (uint16_t)(x >> 16), (uint16_t)y, (uint16_t)(y >> 16), (uint16_t)(rd16(mem, ds, 0x2DF4) + (int)lround(a[2] * sin(a[1] * turn))),
                               (uint16_t)(int32_t)lround((bearing + 180.0) * 65536.0 / 360.0), (uint16_t)(int32_t)lround(-a[1] * 65536.0 / 360.0), 0 };
    for (int k = 0; k < 16; k++) for (int i = 0; i < 8; i++) wr16(mem, ds, (uint16_t)(0xB094 + 16 * k + 2 * i), word[i]);
    wr16(mem, ds, 0xC0A6, 0x84); wr16(mem, ds, 0x2E7A, 0x84);
}
static void on_copy_compose(void *u, machine_t *m) { (void)u; eye_at_apply(m->mem, m->cpu.seg[S_DS], m->cpu.icount); cam_at_apply(m->mem, m->cpu.seg[S_DS], m->cpu.icount); }

int rerun_begin(const rerun_snap *a, const rerun_snap *b, double t, rerun_list *out, int check)
{
    if (g_job.running) return 0;
    out->nvals = 0;
    out->nrec = 0;
    out->presented = 0;
    out->insn = 0;
    if (!a || !a->valid) return 0;
    if (!g_copy_mem && !(g_copy_mem = (uint8_t *)malloc(MEM_SIZE))) return 0;
    if (!g_pending && !(g_pending = malloc(observe_pending_size()))) return 0;
    if (!g_fix_pending && !(g_fix_pending = malloc(fixes_pending_size()))) return 0;
    const machine_t *real_machine = (const machine_t *)a->m.cpu.user;
    if (check) {
        if (!real_machine || (!g_before_mem && !(g_before_mem = (uint8_t *)malloc(MEM_SIZE)))) return 0;
        if (!g_fix_after && !(g_fix_after = malloc(fixes_pending_size()))) return 0;
        g_before = *real_machine;
        memcpy(g_before_mem, real_machine->mem, MEM_SIZE);
    }
    machine_t *s = &g_copy;
    copy_machine_init(s, g_copy_mem, a);
    memset(&g_marker_audit, 0, sizeof g_marker_audit);
    if (g_collector.exec) { s->hooks.exec = g_collector.exec; s->hooks.user = g_collector.user; }
    {   /* F117_COPY_INTERP=1 (diagnostic, the copy thread's parity race): the copy runs on the interpreter only, so it never enters the recompiled-code
         * runtime's shared tables (lookup, verdicts, floating instances); the live machine keeps its own engine */
        static int interp = -1;
        if (interp < 0) { const char *e = getenv("F117_COPY_INTERP"); interp = e && atoi(e) != 0; }
        if (interp) s->engine = ENGINE_INTERP;
    }
    draw_log_begin(a->m.cpu.icount, b && b->valid ? t : 0.0);
    const uint16_t ds = s->cpu.seg[S_DS];
    for (int i = 0; i < RERUN_PROJECTILE_COUNT; i++) g_proj_exact[i].valid = 0;   /* only a reposed copy has exact positions */
    g_eye_frac[0] = g_eye_frac[1] = g_eye_frac[2] = 0; g_nudge_t = 0; set_stages(a, NULL, 0.0);
    memset(g_own_frac, 0, sizeof g_own_frac); memset(g_air_frac, 0, sizeof g_air_frac); memset(g_chase_frac, 0, sizeof g_chase_frac); memset(g_puff_part, 0, sizeof g_puff_part); memset(g_round_part, 0, sizeof g_round_part); g_flare_exact.valid = 0;
    g_shown_clock = a->m.cpu.icount; g_shown_t = b && b->valid ? t : 0.0;
    memset(g_mfd_frac, 0, sizeof g_mfd_frac); g_mfd_reach = -1.0; g_mfd_drawn = 0; g_display[0].seen = g_display[1].seen = 0;
    map_slide_set(a, b, t > 1 ? 1 : t, out);
    if (b && b->valid && t > 0) nudge(g_copy_mem, ds, a, b, b->m.cpu.seg[S_DS], t > 1 ? 1 : t);
    {   /* F117_TURN_VIEW=N (diagnostic, the turned-view reference, docs/wide-margin-audit.md): the copy's pilot turned by N units of the game's angle
         * (65536 = 360 degrees) before the frame is drawn. The forward view's heading is [2DEE] (matched.c, compose_forward: [E478] = [2DEE], the view
         * matrix is built from it), so the copy draws the same world from a heading turned by N; the game's own 4:3 picture of the turned view is the
         * reference for what the wide picture shows in its margin. The copy is thrown away: nothing of the real game changes. */
        static int turn = -99999;
        if (turn == -99999) { const char *e = getenv("F117_TURN_VIEW"); turn = e ? atoi(e) : 0; }
        if (turn) wr16(g_copy_mem, ds, 0x2DEE, (uint16_t)(rd16(g_copy_mem, ds, 0x2DEE) + (unsigned)turn));
        /* F117_EYE_SHIFT=DX,DN,DH[,PITCH] (diagnostic, the clipping audit's look from elsewhere): the copy's eye moved DX scene units east ([BA3C]),
         * DN north ([C056] down), DH up ([2DF4]), and pitched by PITCH ([2DF0]); thrown away with the copy */
        static int shift_init; static int sh[4];
        if (!shift_init) { shift_init = 1; const char *e = getenv("F117_EYE_SHIFT"); if (e) sscanf(e, "%d,%d,%d,%d", &sh[0], &sh[1], &sh[2], &sh[3]); }
        if (sh[0] || sh[1] || sh[2] || sh[3]) {
            const uint32_t x = (uint32_t)(rd16(g_copy_mem, ds, 0xBA3C) | (uint32_t)rd16(g_copy_mem, ds, 0xBA3E) << 16) + (uint32_t)sh[0];
            const uint32_t y = (uint32_t)(rd16(g_copy_mem, ds, 0xC056) | (uint32_t)rd16(g_copy_mem, ds, 0xC058) << 16) - (uint32_t)sh[1];
            wr16(g_copy_mem, ds, 0xBA3C, (uint16_t)x); wr16(g_copy_mem, ds, 0xBA3E, (uint16_t)(x >> 16));
            wr16(g_copy_mem, ds, 0xC056, (uint16_t)y); wr16(g_copy_mem, ds, 0xC058, (uint16_t)(y >> 16));
            wr16(g_copy_mem, ds, 0x2DF4, (uint16_t)(rd16(g_copy_mem, ds, 0x2DF4) + (unsigned)sh[2]));
            wr16(g_copy_mem, ds, 0x2DF0, (uint16_t)(rd16(g_copy_mem, ds, 0x2DF0) + (unsigned)sh[3]));
        }
        eye_at_apply(g_copy_mem, ds, s->cpu.icount);
    }
    {
        static int env = -2;
        if (env == -2) { const char *e = getenv("F117_WIDE_VIEW"); env = e ? atoi(e) : -1; }   /* F117_WIDE_VIEW=PERCENT (diagnostic; 100: off) overrides */
        const int pct = env >= 100 ? env : g_wide_pct;
        if (pct > 100) {
            const unsigned allowance = 18000u;          /* the side allowance raised to, every class (the cull adds it to |z'| in 16 bits) */
            const uint16_t base = rd16(g_copy_mem, ds, 0xE56A);
            for (int md = 0; md < 8; md++) {
                const uint16_t at = (uint16_t)(base + 2 * md);
                /* The near plane tests an object's centre, so a hangar beside the taxiing jet vanished while its near half was still in
                 * view. The game's own side allowance for the class (the table's first value) is its measure of how far the class
                 * reaches from its centre: the near plane moves back by that much (F117_WIDE_NEAR=0 leaves it). */
                static int near_on = -1;
                if (near_on < 0) { const char *e = getenv("F117_WIDE_NEAR"); near_on = !(e && e[0] == '0'); }
                if (near_on) {
                    const int back = rd16(g_copy_mem, ds, at) > 12000 ? 12000 : (int)rd16(g_copy_mem, ds, at);
                    const int v = (int16_t)rd16(g_copy_mem, ds, (uint16_t)(0x48F6 + 2 * md)) - back;
                    wr16(g_copy_mem, ds, (uint16_t)(0x48F6 + 2 * md), (uint16_t)(int16_t)(v < -32000 ? -32000 : v));
                }
                if (rd16(g_copy_mem, ds, at) < allowance) wr16(g_copy_mem, ds, at, (uint16_t)allowance);
            }
            /* The same for the vertical allowance: the cull's up test (|y'| against (|z'| + up allowance) >> cl, the table at ss:[E570], eight words)
             * dropped buildings and terrain once they passed the original view's top or bottom edge, which the wide picture shows in its lower margins
             * (owner, 7 Nov 12:09: things disappear as they move into the bottom left or right). F117_WIDE_UP_ALLOW=0 leaves it. */
            static int up_val = -1;      /* F117_WIDE_UP_ALLOW=N: the allowance in world units (0 off; default the same as the sideways one) */
            if (up_val < 0) { const char *e = getenv("F117_WIDE_UP_ALLOW"); up_val = e ? atoi(e) : (int)allowance; if (up_val > 18000) up_val = 18000; }
            g_up_raised = up_val > 0;
            if (up_val > 0) {
                const uint16_t ssg = s->cpu.seg[S_SS], base_up = rd16(g_copy_mem, ds, 0xE570);
                for (int md = 0; md < 8; md++) {
                    const uint16_t at = (uint16_t)(base_up + 2 * md);
                    if (rd16(g_copy_mem, ssg, at) < (unsigned)up_val) wr16(g_copy_mem, ssg, at, (uint16_t)up_val);
                }
            }
        }
        /* The hooks (far scenery past the game's reach, the far aircraft, the fine flat overlays) serve every Remastered copy, the 4:3 view included:
         * until 3 December they were installed only for a view wider than 4:3, so Remastered view 4:3 silently lost Draw distance and every fine
         * overlay (R72 finding A4). The collector is set only for Remastered's copies (main.c), so --present rerun stays the game's own drawing. */
        if (pct > 100 || g_collector.overlay_rect) {
            g_air_k = -1; g_air_ret_k = -1; g_air_done = 0; g_air_pct = pct;
            if (g_air_dots < 0) { const char *e = getenv("F117_WIDE_DOTS"); g_air_dots = !(e && e[0] == '0'); }
            g_probe_label_k = g_probe_marker_k = -1;
            const int ring_probe = getenv("F117_RING_PROBE") != NULL;
            if (ring_probe && s->exec_hook_n + 2 <= EXEC_HOOKS_MAX) {   /* the probe takes the two spare slots: the aircraft test and the walk are not installed */
                for (unsigned k = 0; k < s->exec_hook_n; k++)
                    if (s->exec_hook[k].ip == 0x1450) {
                        g_probe_label_k = (int)s->exec_hook_n; s->exec_hook[s->exec_hook_n].cs = s->exec_hook[k].cs; s->exec_hook[s->exec_hook_n].ip = 0xB4F5; s->exec_hook_n++;
                        g_probe_marker_k = (int)s->exec_hook_n; s->exec_hook[s->exec_hook_n].cs = s->exec_hook[k].cs; s->exec_hook[s->exec_hook_n].ip = 0xB171; s->exec_hook_n++;
                        s->hooks.exec = wide_air_exec;
                        break;
                    }
            }
            if (!ring_probe && !getenv("F117_WIDE_NO_AIR")) {
                /* Reuse the read-only live marker watch in a render copy;
                 * duplicate hook addresses would steal each other's callback. */
                for (unsigned k = 0; k < s->exec_hook_n; k++) if (s->exec_hook[k].ip == 0xB5DC) {
                    g_air_k = (int)k; s->hooks.exec = wide_air_exec; break;
                }
            }
            if (g_air_k < 0 && !ring_probe && !getenv("F117_WIDE_NO_AIR") && s->exec_hook_n < EXEC_HOOKS_MAX) {      /* F117_WIDE_NO_AIR (diagnostic): the aircraft test left alone */
                for (unsigned k = 0; k < s->exec_hook_n; k++)       /* VGAME's load segment: the per-frame draw routine's watch (0x1450) is at its relative 0 */
                    if (s->exec_hook[k].ip == 0x1450) {
                        g_air_k = (int)s->exec_hook_n;
                        s->exec_hook[s->exec_hook_n].cs = s->exec_hook[k].cs;
                        s->exec_hook[s->exec_hook_n].ip = 0xB5DC;
                        s->exec_hook_n++;
                        s->hooks.exec = wide_air_exec;
                        g_air_ret_k = -1;
                        if (g_air_dots < 0) { const char *e = getenv("F117_WIDE_DOTS"); g_air_dots = !(e && e[0] == '0'); }   /* on by default (owner, 11 Nov); F117_WIDE_DOTS=0 restores the squashed placement */
                        /* The table has room for two hooks past the live ones (EXEC_HOOKS_MAX): this one and the far scenery walk's below. The margin dots
                         * therefore work from this entry hook alone (R44: two return hooks took the walk's slot and the far scenery vanished without a word).
                         * The probe's return hook (diagnostic) is installed after the walk, only if there is room. */
                        break;
                    }
            }
            g_walk_k = -1;
            if (s->exec_hook_n < EXEC_HOOKS_MAX)                    /* the walk's reach is decided when it runs (rerun_set_distance), not here */
                for (unsigned k = 0; k < s->exec_hook_n; k++)
                    if (s->exec_hook[k].ip == 0x1450) {
                        g_walk_k = (int)s->exec_hook_n;
                        s->exec_hook[s->exec_hook_n].cs = s->exec_hook[k].cs;
                        s->exec_hook[s->exec_hook_n].ip = 0x04E6;
                        s->exec_hook_n++;
                        s->hooks.exec = wide_air_exec;
                        break;
                    }
            g_proj_k = -1;
            {
            if (g_air_k >= 0 && s->exec_hook_n < EXEC_HOOKS_MAX) {   /* R52: the missile's exact position for this copy too */
                g_proj_k = (int)s->exec_hook_n;
                s->exec_hook[s->exec_hook_n].cs = s->exec_hook[g_air_k].cs;
                s->exec_hook[s->exec_hook_n].ip = 0xBB0D;
                s->exec_hook_n++;
            } }
            if (g_air_k >= 0 && getenv("F117_WIDE_AIR_PROBE") && s->exec_hook_n < EXEC_HOOKS_MAX) {
                g_air_ret_k = (int)s->exec_hook_n;
                s->exec_hook[s->exec_hook_n].cs = s->exec_hook[g_air_k].cs;
                s->exec_hook[s->exec_hook_n].ip = 0x9BDF;
                s->exec_hook_n++;
            }
            if (g_walk_k >= 0 && s->exec_hook_n + 2 <= EXEC_HOOKS_MAX) {      /* R124: the deferred list's two, told apart by their address */
                static const uint16_t at[2] = { 0xDB3C, 0xDC46 };
                for (int q = 0; q < 2; q++) {
                    s->exec_hook[s->exec_hook_n].cs = s->exec_hook[g_walk_k].cs;
                    s->exec_hook[s->exec_hook_n].ip = at[q];
                    s->exec_hook_n++;
                }
            }
            if (g_walk_k >= 0 && g_collector.overlay_rect && camera_exact_on() && s->exec_hook_n + 2 <= EXEC_HOOKS_MAX) {      /* R152: the exact camera's two */
                static const uint16_t at[2] = { 0xC702, 0xDFA9 };
                for (int q = 0; q < 2; q++) {
                    s->exec_hook[s->exec_hook_n].cs = s->exec_hook[g_walk_k].cs;
                    s->exec_hook[s->exec_hook_n].ip = at[q];
                    s->exec_hook_n++;
                }
            }
            if (g_walk_k >= 0 && g_collector.mfd_pose && (mfd_exact_on() || getenv("F117_SCENE_MOTION_LOG")) && s->exec_hook_n < EXEC_HOOKS_MAX) {      /* R153: the right display's models, as their place is ready (120A:0317) */
                s->exec_hook[s->exec_hook_n].cs = (uint16_t)(s->exec_hook[g_walk_k].cs + 0x120A);
                s->exec_hook[s->exec_hook_n].ip = 0x0317;
                s->exec_hook_n++;
            }
            if (g_walk_k >= 0 && g_collector.model_step && s->exec_hook_n + 2 <= EXEC_HOOKS_MAX) {      /* R192: a hill's two steps that only its own face drawing reads */
                static const uint16_t at[2] = { 0x06B5, 0x0A33 };
                for (int q = 0; q < 2; q++) {
                    s->exec_hook[s->exec_hook_n].cs = (uint16_t)(s->exec_hook[g_walk_k].cs + 0x120A);
                    s->exec_hook[s->exec_hook_n].ip = at[q];
                    s->exec_hook_n++;
                }
            }
            if (g_walk_k >= 0 && g_collector.overlay_rect && turn_exact_on() && s->exec_hook_n < EXEC_HOOKS_MAX) {      /* R165: the exact turns (1452:03AB) */
                s->exec_hook[s->exec_hook_n].cs = (uint16_t)(s->exec_hook[g_walk_k].cs + 0x1452);
                s->exec_hook[s->exec_hook_n].ip = 0x03AB;
                s->exec_hook_n++;
            }
            if (g_walk_k >= 0 && glide_on() && s->exec_hook_n + 10 <= EXEC_HOOKS_MAX) {      /* R155: the instruments' exact places */
                static const struct { uint16_t seg, ip; } at[10] = { { 0, 0x8ED6 }, { 0, 0x87FD }, { 0, 0x898F }, { 0x114A, 0x0070 }, { 0x114A, 0x01DB }, { 0x114A, 0x03AD }, { 0x114A, 0x03FD },
                                                                      { 0x114A, 0x0006 }, { 0, 0xB7E6 }, { 0, 0x1B2E } };
                for (int q = 0; q < 10; q++) {
                    s->exec_hook[s->exec_hook_n].cs = (uint16_t)(s->exec_hook[g_walk_k].cs + at[q].seg);
                    s->exec_hook[s->exec_hook_n].ip = at[q].ip;
                    s->exec_hook_n++;
                }
            }
            if (g_walk_k >= 0 && glide_effects() && s->exec_hook_n + 2 <= EXEC_HOOKS_MAX) {      /* R170: the map drawn round a centre of its own */
                static const uint16_t at[2] = { 0x86CA, 0x11A8 };
                for (int q = 0; q < 2; q++) { s->exec_hook[s->exec_hook_n].cs = s->exec_hook[g_walk_k].cs; s->exec_hook[s->exec_hook_n].ip = at[q]; s->exec_hook_n++; }
            }
            if (g_walk_k >= 0 && rerun_clean_cuts() && s->exec_hook_n + 3 <= EXEC_HOOKS_MAX) {      /* R167: a view or a display is about to change */
                static const uint16_t at[3] = { 0x2F9D, 0x81E8, 0x825D };
                for (int q = 0; q < 3; q++) { s->exec_hook[s->exec_hook_n].cs = s->exec_hook[g_walk_k].cs; s->exec_hook[s->exec_hook_n].ip = at[q]; s->exec_hook_n++; }
            }
            {   static int warned;                                  /* a hook that did not fit is a picture that silently lacks something: say so */
                const int want_air = !getenv("F117_WIDE_NO_AIR"), want_probe = getenv("F117_WIDE_AIR_PROBE") != NULL;
                int watch = 0;                                      /* VGAME's draw watch present: the hooks belong to this program */
                for (unsigned k = 0; k < s->exec_hook_n; k++) if (s->exec_hook[k].ip == 0x1450) watch = 1;
                if (!warned && watch && ((want_air && g_air_k < 0) || g_walk_k < 0 || (want_probe && g_air_ret_k < 0))) {
                    warned = 1;
                    fprintf(stderr, "[wide] WARNING: render-copy hooks missing (table of %d full or no draw watch): aircraft test %s, far scenery walk %s, probe %s\n",
                            (int)EXEC_HOOKS_MAX, g_air_k >= 0 ? "on" : "MISSING", g_walk_k >= 0 ? "on" : "MISSING", !want_probe ? "not asked" : g_air_ret_k >= 0 ? "on" : "MISSING");
                }
            }
        }
    }
    /* This watch also serves 4:3 copies. The chained hook belongs to the job:
     * the main thread sets it up and the copy may run on a worker. */
    if (rerun_hud_markers_precise() || marker_audit_on()) {
        g_job.marker_next_exec = s->hooks.exec;
        s->hooks.exec = marker_copy_exec;
    }
    map_slide_begin(s);
    /* the copy's own observer and fixes state, made now from the real ones and the snapshot's, so no snapshot is read after this */
    if (!g_cpend && !(g_cpend = malloc(observe_pending_size()))) return 0;
    if (!g_cfix && !(g_cfix = malloc(fixes_pending_size()))) return 0;
    observe_pending_save(g_pending);
    fixes_pending_save(g_fix_pending);
    fixes_pending_restore(a->fix_pending);
    fixes_pending_save(g_cfix);
    fixes_pending_drawing(g_cfix);
    observe_pending_clear();
    observe_pending_save(g_cpend);
    observe_pending_restore(g_pending);
    fixes_pending_restore(g_fix_pending);
    g_job.out = out; g_job.check = check; g_job.real_machine = real_machine; g_job.a_icount = a->m.cpu.icount;
    g_job.start = s->cpu.icount; g_job.limit = g_job.start + (s->ips / 4 > 4000000ull ? s->ips / 4 : 4000000ull);
    atom_set(&g_stale, 0);
    g_job.running = 1; g_job.began = 0; g_job.ok = 0;
    return 1;
}

/* Runs the copy for about budget_ns of wall time (~0: to the end). 0: still running; 1: finished (rerun_job_ok says whether the list is good). */
int rerun_job_ok(void)
{
    if (atom_get(&g_stale)) return 0;            /* the program table changed while the copy ran: its picture belongs to the old one */
    return g_job.ok;
}

static int rerun_step_run(uint64_t budget_ns)
{
    if (!g_job.running) return 1;
    machine_t *s = &g_copy;
    rerun_list *out = g_job.out;
    const machine_t *real_machine = g_job.real_machine;
    const int check = g_job.check;
    const uint64_t start = g_job.start, limit = g_job.limit;
    const f117_observer *real = g_f117_observer;
    observe_pending_save(g_pending);
    fixes_pending_save(g_fix_pending);
    observe_pending_restore(g_cpend);
    fixes_pending_restore(g_cfix);
    if (marker_audit_on() || rerun_hud_markers_precise()) {
        g_copy_audit_obs = g_copy_obs;
        g_copy_audit_obs.prim = on_prim_audit;
        observe_set(&g_copy_audit_obs);
    } else observe_set(&g_copy_obs);
    g_out = out;
    if (!g_job.began) {
        g_job.began = 1;
        g_marker_audit.caller = 0; g_impact.valid = 0;
        g_marker_audit.machine = NULL;
        g_done = 0;
        g_blocked = 0;
        if (g_prof < 0) g_prof = getenv("F117_PROFILE") != NULL;
        if (g_prof) { g_prof_m = s; memset(g_prof_set, 0, sizeof g_prof_set); g_prof_ic[0] = s->cpu.icount; g_prof_ms[0] = walk_ms(); g_prof_set[0] = 1; }
        if (g_collector.begin) g_collector.begin(g_collector.user);
    }
    const double t0 = walk_ms();
    int failed = 0;
    static double acc_run, acc_end, acc_post, worst_run; static unsigned njobs; static int tdiag = -1;
    if (tdiag < 0) tdiag = getenv("F117_RERUN_STEP_DIAG") != NULL;
    g_run_machine = s; g_run_limit = limit;
    int finished;
#ifdef _WIN32
    if (g_fiber || budget_ns != ~0ull) {
        if (!g_main_fiber) g_main_fiber = IsThreadAFiber() ? GetCurrentFiber() : ConvertThreadToFiber(NULL);
        if (!g_fiber && g_main_fiber) { g_fiber_done = 0; g_fiber_failed = 0; g_fiber = CreateFiberEx(1 << 16, 64u << 20, 0, copy_fiber_proc, NULL); }
    }
    if (g_fiber) {
        g_deadline_ms = budget_ns == ~0ull ? 1e300 : t0 + (double)budget_ns / 1e6;
        g_in_fiber = 1;
        SwitchToFiber(g_fiber);
        g_in_fiber = 0;
        failed = g_fiber_failed;
        finished = g_fiber_done || failed;
        if (finished) { DeleteFiber(g_fiber); g_fiber = NULL; }
    } else
#endif
    {
        while (!g_done && s->cpu.icount < limit) {
            if (machine_run(s, s->cpu.icount + 20000) != RUN_SLICE) { failed = 1; break; }
            if (budget_ns != ~0ull && (walk_ms() - t0) * 1e6 >= (double)budget_ns) break;
        }
        finished = g_done || failed || s->cpu.icount >= limit;
    }
    if (!finished && g_job.began && s->cpu.icount >= limit) finished = 1;
    const double t_run = walk_ms() - t0;
    acc_run += t_run; if (t_run > worst_run) worst_run = t_run;
    if (!finished) {                       /* between slices: keep the copy's state, put the real one back */
        observe_pending_save(g_cpend);
        fixes_pending_save(g_cfix);
        g_out = NULL;
        observe_set(real);
        observe_pending_restore(g_pending);
        fixes_pending_restore(g_fix_pending);
        return 0;
    }
    const double te0 = walk_ms();
    if (g_collector.end) g_collector.end(g_collector.user);
    acc_end += walk_ms() - te0;
    if (g_prof) {
        rerun_prof_mark(7);
        /* labels: 0 the copy starts, 1 the per-frame draw routine is entered (the end of the frame being drawn), 2 the game's terrain walk begins (the far
         * scenery starts), 3 the far scenery is done, 4 the HUD pass, 7 the copy ends. Taken in the order they happened. */
        static const char *name[PROF_MARKS] = { "copy start", "frame draw routine", "terrain walk", "far scenery done", "HUD pass", "", "", "copy end" };
        static double sum_ms[PROF_MARKS][PROF_MARKS], sum_ic[PROF_MARKS][PROF_MARKS]; static unsigned n, seen[PROF_MARKS][PROF_MARKS];
        int order[PROF_MARKS], k = 0;
        for (int l = 0; l < PROF_MARKS; l++) if (g_prof_set[l]) order[k++] = l;
        for (int i = 1; i < k; i++) for (int j = i; j > 0 && g_prof_ic[order[j]] < g_prof_ic[order[j - 1]]; j--) { const int t = order[j]; order[j] = order[j - 1]; order[j - 1] = t; }
        for (int i = 1; i < k; i++) {
            const int a = order[i - 1], c2 = order[i];
            sum_ms[a][c2] += g_prof_ms[c2] - g_prof_ms[a]; sum_ic[a][c2] += (double)(g_prof_ic[c2] - g_prof_ic[a]); seen[a][c2]++;
        }
        {   /* F117_PROFILE_SLOW=MS (diagnostic): this copy's stretches when its instructions took more than MS of wall time in all (slices summed) */
            static double slow_ms = -1;
            if (slow_ms < 0) { const char *e = getenv("F117_PROFILE_SLOW"); slow_ms = e ? atof(e) : 0; }
            if (slow_ms > 0 && k > 1) {
                double wall = 0; for (int i = 1; i < k; i++) wall += g_prof_ms[order[i]] - g_prof_ms[order[i - 1]];
                if (wall > slow_ms) {
                    fprintf(stderr, "[profile-slow] copy from clock %llu, %.1f ms across its slices:", (unsigned long long)g_job.a_icount, wall);
                    for (int i = 1; i < k; i++) fprintf(stderr, " | %s to %s %.1f ms %llu insns", name[order[i - 1]], name[order[i]], g_prof_ms[order[i]] - g_prof_ms[order[i - 1]], (unsigned long long)(g_prof_ic[order[i]] - g_prof_ic[order[i - 1]]));
                    fputc('\n', stderr);
                }
            }
        }
        if (++n % 40 == 0) {
            fprintf(stderr, "[profile] mean of %u copies, per stretch (wall ms, original instructions):\n", n);
            double tot_ms = 0, tot_ic = 0;
            for (int a = 0; a < PROF_MARKS; a++) for (int c2 = 0; c2 < PROF_MARKS; c2++) if (seen[a][c2]) {
                const double ms = sum_ms[a][c2] / n, ic = sum_ic[a][c2] / n;       /* per copy, whether or not the stretch occurs in every one */
                fprintf(stderr, "[profile]   %-18s to %-18s %6.2f ms %9.0f\n", name[a], name[c2], ms, ic);
                tot_ms += ms; tot_ic += ic;
            }
            fprintf(stderr, "[profile]   %-42s %6.2f ms %9.0f\n", "total", tot_ms, tot_ic);
        }
    }
    if (getenv("F117_WIDE_VIEW_DIAG")) fprintf(stderr, "[wide] copy records %d, vertices-ish values %zu\n", out->nrec, out->nvals);
    g_out = NULL;
    observe_set(real);
    observe_pending_restore(g_pending);
    fixes_pending_restore(g_fix_pending);
    free(s->opl_sched);               /* a fix may have scheduled private speech during the copy */
    s->opl_sched = NULL;
    out->blocked += g_blocked != 0;
    if (check) {
        fixes_pending_save(g_fix_after);
        out->checks++;
        if (memcmp(&g_before, real_machine, sizeof g_before) || memcmp(g_before_mem, real_machine->mem, MEM_SIZE) ||
            memcmp(g_fix_pending, g_fix_after, fixes_pending_size())) {
            out->changed++;
            return 0;
        }
    }
    out->insn = s->cpu.icount - start;
    /* the records, as interp_rec over the values */
    out->nrec = 0;
    out->first = -1;
    for (size_t at = 0; at + 4 <= out->nvals;) {
        const int32_t *p = out->vals + at;
        if (p[0] == 'P') {                            /* not a draw record: it marks where the frame begins */
            if (out->first < 0) out->first = out->nrec;
            at += 4 + (size_t)p[1];
            continue;
        }
        if (out->nrec == out->crec) {
            out->crec = out->crec ? 2 * out->crec : 4096;
            interp_rec *rec = (interp_rec *)realloc(out->rec, (size_t)out->crec * sizeof *out->rec);
            if (!rec) { out->crec /= 2; return 0; }
            out->rec = rec;
        }
        const interp_rec r = { (char)p[0], (uint64_t)(uint32_t)p[2] | (uint64_t)(uint32_t)p[3] << 32, p + 4, p[1] };
        out->rec[out->nrec++] = r;
        at += 4 + (size_t)p[1];
    }
    g_job.ok = out->presented && g_done && !g_blocked;
    if (!g_job.ok) {   /* F117_COPY_FAIL_LOG=1 (diagnostic, R166): each picture whose copy gave nothing, and why; the host then shows the game's own scene without the far scenery */
        static int on = -1; if (on < 0) on = getenv("F117_COPY_FAIL_LOG") != NULL;
        if (on) fprintf(stderr, "[copy-fail] from clock %llu, %llu instructions of %llu: presented %d, closed %d, blocked %d, stopped at %04X:%04X, view %02X\n", (unsigned long long)g_job.a_icount,
                        (unsigned long long)out->insn, (unsigned long long)(limit - start), out->presented, g_done, g_blocked, s->cpu.seg[S_CS], s->cpu.ip, rd16(s->mem, s->cpu.seg[S_DS], 0xC0A6));
    }
    g_job.running = 0;
    acc_post += walk_ms() - te0;
    if (tdiag && ++njobs % 10 == 0) fprintf(stderr, "[rerun-step] %u copies: machine run %.2f ms, collector end + post %.2f ms (end alone %.2f), longest single slice %.2f ms\n", njobs, acc_run / njobs, acc_post / njobs, acc_end / njobs, worst_run);
    return 1;
}

int rerun_step(uint64_t budget_ns) { return rerun_step_run(budget_ns); }

static void rerun_quiesce_request(void)
{
    if (!g_thr_h || !g_thr_started || atom_get(&g_thr_done)) return;       /* no job in flight on the thread */
    atom_set(&g_stale, 1);
    atom_set(&g_q_flag, 1);
    const double t0 = hostsync_ms();
    while (!atom_get(&g_q_parked) && !atom_get(&g_thr_done) && hostsync_ms() - t0 < 5000.0) g_hostsync->nap();
    if (!atom_get(&g_q_parked) && !atom_get(&g_thr_done)) fprintf(stderr, "[rerun] the copy thread did not park within 5 s; going on\n");
}
static void rerun_quiesce_release(void) { atom_set(&g_q_flag, 0); }
static struct {
    machine_t copy, before;
    uint8_t *copy_mem, *before_mem;
    void *pending, *fix_pending, *fix_after, *cpend, *cfix;
    rerun_list *out;
    int done, blocked, proj_k, walk_k, air_k, air_ret_k, probe_label_k, probe_marker_k;
    int job_running, job_began, job_ok, job_check, end_at_present;
    rerun_list *job_out;
    const machine_t *job_real_machine;
    uint64_t job_start, job_limit, job_a_icount;
    int (*job_marker_next_exec)(void *, machine_t *, unsigned);
} g_thr_ctx;
static int copy_thread_main(void *u)
{
    (void)u;
    g_on_copy_thread = 1;
    if (g_thr_init) g_thr_init();
    for (;;) {
        g_hostsync->sem_wait(g_thr_go);
        g_copy = g_thr_ctx.copy; g_copy.cpu.user = &g_copy; g_before = g_thr_ctx.before;
        g_copy_mem = g_thr_ctx.copy_mem; g_before_mem = g_thr_ctx.before_mem;
        g_pending = g_thr_ctx.pending; g_fix_pending = g_thr_ctx.fix_pending; g_fix_after = g_thr_ctx.fix_after;
        g_cpend = g_thr_ctx.cpend; g_cfix = g_thr_ctx.cfix;
        g_out = g_thr_ctx.out; g_done = g_thr_ctx.done; g_blocked = g_thr_ctx.blocked;
        g_proj_k = g_thr_ctx.proj_k; g_walk_k = g_thr_ctx.walk_k; g_air_k = g_thr_ctx.air_k; g_air_ret_k = g_thr_ctx.air_ret_k;
        g_probe_label_k = g_thr_ctx.probe_label_k; g_probe_marker_k = g_thr_ctx.probe_marker_k;
        g_job.running = g_thr_ctx.job_running; g_job.began = g_thr_ctx.job_began; g_job.ok = g_thr_ctx.job_ok; g_job.check = g_thr_ctx.job_check;
        g_job.out = g_thr_ctx.job_out; g_job.real_machine = g_thr_ctx.job_real_machine;
        g_job.start = g_thr_ctx.job_start; g_job.limit = g_thr_ctx.job_limit; g_job.a_icount = g_thr_ctx.job_a_icount;
        g_job.marker_next_exec = g_thr_ctx.job_marker_next_exec; g_end_at_present = g_thr_ctx.end_at_present;
        rerun_step_run(~0ull);
        g_thr_ctx.done = g_done; g_thr_ctx.blocked = g_blocked;
        g_thr_ctx.job_running = g_job.running; g_thr_ctx.job_began = g_job.began; g_thr_ctx.job_ok = g_job.ok;
        atom_set(&g_thr_done, 1);
        g_hostsync->sem_post(g_thr_fin);
    }
}

/* A Stage 2 scene copy: the sliced step of the display loop, or (F117_COPY_THREAD=1) the whole job on the copy thread, polled. Budget ~0: wait for the end. 0 running, 1 finished. */
int rerun_step_scene(uint64_t budget_ns)
{
    if (g_thr_mode < 0 && !g_hostsync) g_thr_mode = 0;      /* one thread only */
    if (g_thr_mode < 0) { const char *e = getenv("F117_COPY_THREAD"); g_thr_mode = e ? atoi(e) : 0; }   /* 1: polled; 2: the loop waits for the end (a deterministic comparison with the sliced copy) */
    if (g_thr_mode == 2) budget_ns = ~0ull;
    if (g_thr_mode) {
        if (!g_thr_h) {
            g_thr_go = g_hostsync->sem_new();
            g_thr_fin = g_hostsync->sem_new();
            if (g_thr_go && g_thr_fin) g_thr_h = g_hostsync->spawn(copy_thread_main, NULL, "scene-copy", (size_t)64 << 20);
            if (!g_thr_h) { g_thr_mode = 0; fprintf(stderr, "[rerun] the copy thread could not be made: the sliced copy stays\n"); }
            else recomp_set_quiesce(rerun_quiesce_request, rerun_quiesce_release);
        }
        if (g_thr_h) {
            if (!g_thr_started) {
                if (!g_job.running) return 1;
                g_thr_ctx.copy = g_copy; g_thr_ctx.before = g_before;
                g_thr_ctx.copy_mem = g_copy_mem; g_thr_ctx.before_mem = g_before_mem;
                g_thr_ctx.pending = g_pending; g_thr_ctx.fix_pending = g_fix_pending; g_thr_ctx.fix_after = g_fix_after;
                g_thr_ctx.cpend = g_cpend; g_thr_ctx.cfix = g_cfix;
                g_thr_ctx.out = g_out; g_thr_ctx.done = g_done; g_thr_ctx.blocked = g_blocked;
                g_thr_ctx.proj_k = g_proj_k; g_thr_ctx.walk_k = g_walk_k; g_thr_ctx.air_k = g_air_k; g_thr_ctx.air_ret_k = g_air_ret_k;
                g_thr_ctx.probe_label_k = g_probe_label_k; g_thr_ctx.probe_marker_k = g_probe_marker_k;
                g_thr_ctx.job_running = g_job.running; g_thr_ctx.job_began = g_job.began; g_thr_ctx.job_ok = g_job.ok; g_thr_ctx.job_check = g_job.check;
                g_thr_ctx.job_out = g_job.out; g_thr_ctx.job_real_machine = g_job.real_machine;
                g_thr_ctx.job_start = g_job.start; g_thr_ctx.job_limit = g_job.limit; g_thr_ctx.job_a_icount = g_job.a_icount;
                g_thr_ctx.job_marker_next_exec = g_job.marker_next_exec; g_thr_ctx.end_at_present = g_end_at_present;
                g_thr_started = 1; atom_set(&g_thr_done, 0); g_hostsync->sem_post(g_thr_go);
            }
            if (budget_ns != ~0ull && !atom_get(&g_thr_done)) return 0;
            g_hostsync->sem_wait(g_thr_fin);
            g_done = g_thr_ctx.done; g_blocked = g_thr_ctx.blocked;
            g_job.running = g_thr_ctx.job_running; g_job.began = g_thr_ctx.job_began; g_job.ok = g_thr_ctx.job_ok;
            g_thr_started = 0;
            return 1;
        }
    }
    return rerun_step_run(budget_ns);
}

int rerun_draw(const rerun_snap *a, const rerun_snap *b, double t, rerun_list *out, int check)
{
    if (!rerun_begin(a, b, t, out, check)) return 0;
    /* The feed already closed this picture at a blocking hold. Waiting for
     * the next phase here would exhaust the copy budget and drop the scene. */
    g_end_at_present = a->held && b && b->valid &&
        b->m.cpu.icount > g_job.limit;
    while (!rerun_step(~0ull)) {}
    g_end_at_present = 0;
    return g_job.ok;
}
