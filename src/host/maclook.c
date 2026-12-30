/* maclook.c - see maclook.h. */
#include "maclook.h"
#include "palette_fade.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { FREE, FILLING, WAITING, DRAWN, FAILED };
static struct {
    SDL_Thread *thread;
    SDL_Semaphore *go;
    SDL_Mutex *lock;
    SDL_Condition *changed;
    mac_flight *flight;
    int wanted, stopped, quit;
    int line[MACLOOK_JOBS], first, count;       /* the jobs in line, oldest first */
    struct { int state; mac_state s; maclook_shot shot; unsigned how, part; uint32_t ticks; } *job;
} g;

/* The release the addresses in mac_flight.c belong to: its three files, by a 64-bit FNV-1a of each resource fork. */
static const struct { const char *name; size_t size; uint64_t mark; } FORKS[MAC_FILES] = {
    { "program.rsrc", 549871, 0xb8383c8e484fcd3eull },
    { "art.rsrc", 2036091, 0xea39527f2cfbbde9ull },
    { "worlds.rsrc", 613675, 0xf2681b0fee5e1108ull },
};
static uint64_t mark_of(const uint8_t *p, size_t n)
{
    uint64_t h = 1469598103934665603ull;
    for (size_t k = 0; k < n; k++) h = (h ^ p[k]) * 1099511628211ull;
    return h;
}

static int main_loop(void *u)
{
    (void)u;
    for (;;) {
        SDL_WaitSemaphore(g.go);
        SDL_LockMutex(g.lock);
        if (g.quit) { SDL_UnlockMutex(g.lock); return 0; }
        const int n = g.line[g.first];
        const int stopped = g.stopped;
        SDL_UnlockMutex(g.lock);
        maclook_shot *t = &g.job[n].shot;
        int ok = 0;
        if (!stopped) {
            mac_flight_time(g.flight, g.job[n].ticks, g.job[n].part);
            const Uint64 began = SDL_GetTicksNS();
            ok = mac_flight_draw(g.flight, &g.job[n].s, g.job[n].how);
            {   static int log = -1; const uint8_t *d = g.job[n].s.ds;
                if (log < 0) log = getenv("F117_MAC_LOG") != NULL;                              /* diagnostic: every picture asked for */
                if (log) fprintf(stderr, "[mac-graphics] clock %llu step %u part %u view %02X took %.2f ms, message %d %.60s\n", (unsigned long long)t->clock, d[0x3D8E] | d[0x3D8F] << 8,
                                 g.job[n].part, t->view, (double)(SDL_GetTicksNS() - began) / 1e6, (int16_t)(d[0x40CC] | d[0x40CD] << 8), (const char *)d + 0xC5A4); }
            if (ok) {
                int row = 0;
                const uint8_t *p = mac_flight_picture(g.flight, &row);
                for (int y = 0; y < MACLOOK_H; y++) memcpy(t->px + (size_t)y * MACLOOK_W, p + (size_t)y * (size_t)row, MACLOOK_W);
                mac_flight_colours(g.flight, t->rgb);
                t->flash = mac_flight_flash(g.flight);
                const mac_stripes *e = mac_flight_stripes(g.flight);
                t->sky.valid = e->drawn; t->sky.ox = t->sky.oy = 0; t->sky.xmax = e->w - 1; t->sky.ymax = e->h - 1;
                t->sky.fine.n = BAND_QUADS;
                for (int k = 0; e->drawn && k < BAND_QUADS; k++) {
                    band_fquad *f = &t->sky.fine.q[k];
                    f->valid = 1; f->colour = (uint8_t)e->q[k].colour;
                    for (int j = 0; j < 4; j++) { f->x[j] = e->q[k].x[j]; f->y[j] = e->q[k].y[j]; }
                }
            } else fprintf(stderr, "[mac-graphics] the Macintosh program stopped (%s); showing the DOS graphics\n", mac_flight_error(g.flight));
        }
        SDL_LockMutex(g.lock);
        if (!ok) g.stopped = 1;
        g.job[n].state = ok ? DRAWN : FAILED;
        g.first = (g.first + 1) % MACLOOK_JOBS;
        g.count--;
        SDL_BroadcastCondition(g.changed);
        SDL_UnlockMutex(g.lock);
    }
}

int maclook_load(const char *dir, char *note, size_t room)
{
    if (g.flight) return 1;
    uint8_t *file[MAC_FILES] = { 0 };
    const uint8_t *fork[MAC_FILES];
    size_t size[MAC_FILES];
    int ok = 1;
    for (int k = 0; ok && k < MAC_FILES; k++) {
        char path[1200];
        snprintf(path, sizeof path, "%s/%s", dir, FORKS[k].name);
        size_t n = 0;
        file[k] = (uint8_t *)SDL_LoadFile(path, &n);
        fork[k] = file[k] ? mac_fork(file[k], n, &size[k]) : NULL;
        if (!file[k]) { ok = 0; snprintf(note, room, "%s is not there", path); }
        else if (!fork[k] || size[k] != FORKS[k].size || mark_of(fork[k], size[k]) != FORKS[k].mark) {
            ok = 0;
            snprintf(note, room, "%s is not from the Macintosh release this was made for", path);
        }
    }
    if (ok) {
        g.flight = mac_flight_open(fork, size, note, room);             /* it keeps copies */
        g.job = calloc(MACLOOK_JOBS, sizeof *g.job);
        g.go = SDL_CreateSemaphore(0);
        g.lock = SDL_CreateMutex();
        g.changed = SDL_CreateCondition();
        ok = g.flight && g.job && g.go && g.lock && g.changed && (g.thread = SDL_CreateThread(main_loop, "mac graphics", NULL)) != NULL;
        if (!ok && g.flight) { mac_flight_close(g.flight); g.flight = NULL; snprintf(note, room, "no room for the Macintosh graphics"); }
    }
    for (int k = 0; k < MAC_FILES; k++) SDL_free(file[k]);
    return ok;
}

int maclook_available(void) { return g.flight != NULL; }
void maclook_enable(int on) { g.wanted = on; }
int maclook_wanted(void) { return g.wanted; }
int maclook_on(void) { return g.wanted && g.thread && !g.stopped; }

void maclook_quit(void)
{
    if (!g.thread) return;
    SDL_LockMutex(g.lock); g.quit = 1; SDL_UnlockMutex(g.lock);
    SDL_SignalSemaphore(g.go);
    SDL_WaitThread(g.thread, NULL);
    g.thread = NULL;
}

mac_state *maclook_begin(int *ticket)
{
    *ticket = -1;
    if (!maclook_on()) return NULL;
    SDL_LockMutex(g.lock);
    for (int n = 0; n < MACLOOK_JOBS && *ticket < 0; n++) if (g.job[n].state == FREE) { g.job[n].state = FILLING; *ticket = n; }
    SDL_UnlockMutex(g.lock);
    return *ticket < 0 ? NULL : &g.job[*ticket].s;
}

void maclook_ask(int n, unsigned how, uint32_t ticks, unsigned part, uint64_t clock)
{
    maclook_shot *t = &g.job[n].shot;
    const uint8_t *ds = g.job[n].s.ds;
    t->own_world = (how & MAC_OWN_WORLD) != 0;
    t->view = ds[0xC0A6] | ds[0xC0A7] << 8;
    t->cockpit = (ds[0x368C] | ds[0x368D]) != 0;
    t->clock = clock;
    t->flash = 0;
    g.job[n].how = how; g.job[n].ticks = ticks; g.job[n].part = part;
    SDL_LockMutex(g.lock);
    g.job[n].state = WAITING;
    g.line[(g.first + g.count++) % MACLOOK_JOBS] = n;
    SDL_UnlockMutex(g.lock);
    SDL_SignalSemaphore(g.go);
}

int maclook_ready(int n)
{
    if (n < 0) return 1;
    SDL_LockMutex(g.lock);
    const int ready = g.job[n].state != WAITING;
    SDL_UnlockMutex(g.lock);
    return ready;
}

const maclook_shot *maclook_wait(int n, int ms)
{
    if (n < 0) return NULL;
    const Uint64 until = SDL_GetTicks() + (Uint64)(ms > 0 ? ms : 0);
    SDL_LockMutex(g.lock);
    while (g.job[n].state == WAITING) {
        if (ms < 0) { SDL_WaitCondition(g.changed, g.lock); continue; }
        const Uint64 now = SDL_GetTicks();
        if (now >= until || !SDL_WaitConditionTimeout(g.changed, g.lock, (Sint32)(until - now))) break;
    }
    const maclook_shot *t = g.job[n].state == DRAWN ? &g.job[n].shot : NULL;
    SDL_UnlockMutex(g.lock);
    return t;
}

int maclook_ready_in(int n, int ms)
{
    maclook_wait(n, ms);
    return maclook_ready(n);
}

void maclook_free(int n)
{
    if (n < 0) return;
    SDL_LockMutex(g.lock);
    while (g.job[n].state == WAITING) SDL_WaitCondition(g.changed, g.lock);
    g.job[n].state = FREE;
    SDL_UnlockMutex(g.lock);
}

void maclook_colours(const maclook_shot *s, const uint8_t *dac6, const uint8_t *ds, uint32_t out[256])
{
    /* How bright the screen is now: the cockpit's colours (10h to 4Fh) against what the game wants them to be (its working
     * palette at DS:104A). The game fades the whole screen through the palette: at the end of a flight, and when the pilot
     * blacks out. */
    unsigned is = 0, wanted = 0;
    for (unsigned k = 0x10 * 3; ds && k < 0x50 * 3; k++) { is += dac6[k]; wanted += ds[0x104A + k] & 0x3F; }
    /* (a hair darker is a time-of-day step on its way to the screen, not a fade) */
    const unsigned dim = ds && wanted && is * 32 < wanted * 31 ? is * 256u / wanted : 256;
    for (unsigned k = 0; k < 256; k++) {
        if (k >= 0x60 && !(k >= 0x98 && k < 0xA0 && s->cockpit) && k < 0xFF) { out[k] = palette_fade_colour(dac6, k); continue; }
        const uint8_t *c = s->rgb[k];
        out[k] = 0xFF000000u | (c[0] * dim >> 8) << 16 | (c[1] * dim >> 8) << 8 | c[2] * dim >> 8;
    }
}

void maclook_fill(const maclook_shot *s, const uint8_t *dac6, const uint8_t *ds, uint64_t clock, uint64_t ips, int smooth, uint32_t *out)
{
    static uint64_t red_from; static int was;
    static sky_smooth sky;
    uint32_t c[256];
    maclook_colours(s, dac6, ds, c);
    if (s->flash && !was) red_from = clock + 1;
    was = s->flash;
    if (red_from && clock + 1 >= red_from && clock + 1 - red_from < ips / 2) {
        for (int k = 0; k < 256; k++) c[k] = 0xFF000000u | (((c[k] & 0xFEFEFEu) + (MAC_FLASH_RGB & 0xFEFEFEu)) >> 1);
    } else red_from = 0;
    if (smooth && sky_smooth_make(&sky, &s->sky, c, 1, 1)) {
        for (int y = 0; y < MACLOOK_H; y++) sky_smooth_row(&sky, y, s->px + (size_t)y * MACLOOK_W, NULL, c, out + (size_t)y * MACLOOK_W, MACLOOK_W);
        for (int k = 0; k < 2 && !s->view; k++)
            for (int y = MAC_DISPLAYS[k].y0; y <= MAC_DISPLAYS[k].y1; y++)
                for (int x = MAC_DISPLAYS[k].x0; x <= MAC_DISPLAYS[k].x1; x++) out[y * MACLOOK_W + x] = c[s->px[y * MACLOOK_W + x]];
        return;
    }
    for (size_t k = 0; k < (size_t)MACLOOK_W * MACLOOK_H; k++) out[k] = c[s->px[k]];
}

int maclook_ask_plan(const drawlive *r, const drawlive_plan *p, unsigned how, uint64_t ips)
{
    if (p->kind == PLAN_NONE || !ips) return -1;
    const drawlive_step *a = p->sa >= 0 ? &r->step[p->sa] : NULL, *b = p->sb >= 0 ? &r->step[p->sb] : NULL;
    const int between = p->kind == PLAN_BETWEEN && a && b && a->snap.valid && b->snap.valid;
    const drawlive_step *from = between || p->kind == PLAN_OLDER ? a : b;
    if (!from || !from->snap.valid) return -1;
    int n;
    mac_state *s = maclook_begin(&n);
    if (!s) return -1;
    mac_state_take(s, from->snap.mem, from->snap.m.cpu.seg[S_DS]);
    const double t = between ? (p->t < 0 ? 0 : p->t > 1 ? 1 : p->t) : 0;
    uint64_t clock = from->snap.m.cpu.icount;
    if (between) {
        rerun_state_between(&a->snap, &b->snap, t, s->ds);
        clock += (uint64_t)(t * (double)(b->snap.m.cpu.icount - clock));
    }
    const int part = (int)(t * 256);
    maclook_ask(n, how, (uint32_t)(clock * 60 / ips), (unsigned)(part > 255 ? 255 : part), clock);
    return n;
}

/* ---- Original ------------------------------------------------------------ */

static struct {
    f117_observer obs;
    const uint8_t *mem;

    int asked, shown, due[MACLOOK_JOBS], ndue;      /* tickets: the step being drawn, the picture on the screen, those between */
    int presented;                                  /* the game has shown a picture since the last state was taken */
    uint64_t at;                                    /* when, and what it copied to the screen: the top `bytes` */
    size_t bytes;
    uint8_t screen[64000];
} o = { .asked = -1, .shown = -1, .presented = 1 };

static void o_phase(void *u, uint64_t clock) { (void)u; (void)clock; }
static void o_prim(void *u, uint64_t clock, char kind, const int32_t *v, int n)
{
    (void)u;
    if (kind != 'D' || n < 5 || v[0] != 44 || v[4]) return;         /* the page copy that shows a picture; it runs after this */
    o.presented = 1;
    o.at = clock;
    const uint32_t from = (uint32_t)(v[2] & 0xFFFF) << 4;
    o.bytes = v[1] > 0 && v[1] <= 64000 && from + (uint32_t)v[1] <= 0x100000u ? (size_t)v[1] : 0;
    memcpy(o.screen, o.mem + from, o.bytes);
    if (o.asked >= 0) { o.due[o.ndue++] = o.asked; o.asked = -1; }
}
static void o_compose(void *u, machine_t *m)
{
    (void)u;
    if (!o.presented || o.asked >= 0) return;                       /* a step's first composition only */
    mac_state *s = maclook_begin(&o.asked);
    if (!s) return;
    o.presented = 0;
    mac_state_take(s, m->mem, m->cpu.seg[S_DS]);
    maclook_ask(o.asked, MAC_OWN_WORLD, m->ips ? (uint32_t)(m->cpu.icount * 60 / m->ips) : 0, 0, m->cpu.icount);
}

const f117_observer *maclook_original_observer(const uint8_t *mem)
{
    o.mem = mem;
    o.obs.frame_phase = o_phase;
    o.obs.prim = o_prim;
    o.obs.compose = o_compose;
    return &o.obs;
}

void maclook_original_stop(void)
{
    if (!g.thread) return;
    maclook_free(o.asked); maclook_free(o.shown);
    for (int k = 0; k < o.ndue; k++) maclook_free(o.due[k]);
    o.asked = o.shown = -1; o.ndue = 0; o.presented = 1; o.at = 0; o.bytes = 0;
}

const maclook_shot *maclook_original(const machine_t *m, int wait)
{
    if (!maclook_on()) return NULL;
    while (o.ndue && (wait || maclook_ready(o.due[0]))) {
        if (wait) maclook_wait(o.due[0], -1);
        maclook_free(o.shown);
        o.shown = o.due[0];
        memmove(o.due, o.due + 1, (size_t)--o.ndue * sizeof *o.due);
    }
    if (o.shown < 0 || m->video_mode != 0x13 || strcmp(dos_current_program(m), "VGAME.EXE")) return NULL;
    /* The picture stands for what the game copied to the screen: once the copy is done, the screen must still hold it. */
    if (m->cpu.icount - o.at >= m->ips / 30 && memcmp(m->mem + 0xA0000, o.screen, o.bytes)) return NULL;
    return maclook_wait(o.shown, 0);
}
