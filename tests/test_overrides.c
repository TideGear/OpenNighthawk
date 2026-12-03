/* ROM-free regressions for code overrides (recomp_rt.h): where they are
 * placed, when they run, that a disabled one changes nothing, and how a
 * recorded session names the ones that were on. */
#include "machine.h"
#include "recomp_rt.h"
#include "inputlog.h"
#include "fixes.h"
#include "observe.h"
#include "matched.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static machine_t m;
static int failures, calls, answer = 1;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "line %d: %s\n", __LINE__, #c); failures++; } } while (0)

static int skip_two(machine_t *mm)
{
    calls++;
    if (!answer) return 0;
    mm->cpu.ip = (uint16_t)(mm->cpu.ip + 2);
    mm->cpu.icount++;
    return 1;
}

static uint64_t fnv1a64(const uint8_t *p, size_t n)
{
    uint64_t h = 0xCBF29CE484222325ull;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 0x100000001B3ull; }
    return h;
}

static struct { uint64_t at; uint8_t reg, val; } writes[16];
static int nwrites;
static void opl_seen(void *user, uint64_t icount, uint8_t reg, uint8_t val)
{
    (void)user;
    if (nwrites < 16) { writes[nwrites].at = icount; writes[nwrites].reg = reg; writes[nwrites].val = val; }
    nwrites++;
}

static int step_at(uint16_t cs, uint16_t ip)
{
    m.cpu.seg[S_CS] = cs;
    m.cpu.ip = ip;
    return recomp_override_step(&m);
}

/* Matched routines and observer hooks share a module's placements. Large
 * batches must not silently discard the hooks after the old 256-slot limit. */
static void check_override_capacity(void)
{
    enum { COUNT = 300, FIRST = 0x10, SEG = 0x6000 };
    static uint8_t image[0x200];
    const int live_before = recomp_overrides_live;
    for (unsigned i = 0; i < COUNT; i++) {
        const recomp_override o = { "CAP", "MANY.OVL", 0, 0,
            (uint16_t)(FIRST + i), skip_two, "placement capacity" };
        CHECK(recomp_override_add(&o) >= 0);
    }
    recomp_module_load(NULL, &m, "MANY.OVL", image, sizeof image,
                       MODLOAD_OVERLAY, SEG, SEG);
    CHECK(recomp_overrides_live == live_before);
    CHECK(recomp_override_enable("CAP", 1) == COUNT);
    CHECK(recomp_overrides_live == live_before + COUNT);
    const int calls_before = calls;
    answer = 1;
    CHECK(step_at(SEG, FIRST) == 1);
    CHECK(step_at(SEG, FIRST + COUNT - 1) == 1);
    CHECK(calls == calls_before + 2);
    CHECK(step_at(SEG, FIRST + COUNT) == 0);
    CHECK(recomp_override_enable("CAP", 0) == COUNT);
    CHECK(recomp_overrides_live == live_before);
    CHECK(step_at(SEG, FIRST + COUNT - 1) == 0);
}

/* Registration order need not follow address order. Aliased physical
 * addresses must still dispatch only under their registered CS. */
static int lookup_other(machine_t *mm) { mm->cpu.ip += 3; return 1; }
static void check_lookup(int bench)
{
    enum { COUNT = 1009, SEG = 0x8000, FIRST = 0x10 };
    static const uint8_t image[0x1000] = { 0x90 };
    for (int i = 0; i < COUNT; i++) {
        const int p = (i * 37) % COUNT;
        const recomp_override o = { "LOOK", "LOOKUP.OVL", 0, 0,
            (uint16_t)(FIRST + 2 * p), p & 1 ? lookup_other : skip_two, "sparse lookup" };
        CHECK(recomp_override_add(&o) >= 0);
    }
    const recomp_override alias = { "LOOK", "LOOKUP.OVL", 0, 1, 0,
        lookup_other, "same physical address, different CS" };
    CHECK(recomp_override_add(&alias) >= 0);
    recomp_module_load(NULL, &m, "LOOKUP.OVL", image, sizeof image,
                       MODLOAD_OVERLAY, SEG, SEG);
    CHECK(recomp_override_enable("LOOK", 1) == COUNT + 1);
    answer = 1;
    for (int p = 0; p < COUNT; p++) {
        const uint16_t ip = (uint16_t)(FIRST + 2 * p);
        CHECK(step_at(SEG, ip) == 1);
        CHECK(m.cpu.ip == ip + (p & 1 ? 3 : 2));
        CHECK(step_at(SEG, ip + 1) == 0);
        if (p) CHECK(step_at(SEG + 1, ip - 16) == 0);
    }
    CHECK(step_at(SEG + 1, 0) == 1 && m.cpu.ip == 3);
    if (bench) {
        const clock_t began = clock();
        for (int i = 0; i < 1000000; i++)
            step_at(SEG, (uint16_t)(FIRST + 2 * ((i * 37u) % COUNT)));
        printf("lookup benchmark: 1000000 calls, %.6f seconds\n",
               (double)(clock() - began) / CLOCKS_PER_SEC);
    }
    CHECK(recomp_override_enable("LOOK", 0) == COUNT + 1);
    CHECK(step_at(SEG, FIRST) == 0 && step_at(SEG + 1, 0) == 0);
}


/* A nested DOS load can replace the executing override's module. Its call
 * and event-overrun reports must still belong to the original override. */
static int replace_self(machine_t *mm)
{
    static const uint8_t replacement[0x40] = { 0x90 };
    recomp_module_load(NULL, mm, "REPLACE.OVL", replacement, sizeof replacement,
                       MODLOAD_OVERLAY, 0x7000, 0x7000);
    mm->cpu.icount += 2;
    return 1;
}

static void check_replaced_override_report(void)
{
    static const uint8_t image[0x40] = { 0xC3 };
    const recomp_override o = { "matched", "UNLOAD.OVL", 0, 0, 0x10,
        replace_self, "replaced during call", 1 };
    CHECK(recomp_override_add(&o) >= 0);
    recomp_module_load(NULL, &m, "UNLOAD.OVL", image, sizeof image,
                       MODLOAD_OVERLAY, 0x7000, 0x7000);
    m.engine = ENGINE_RECOMP;
    m.cpu.stop_at = m.cpu.icount + 1;
    CHECK(step_at(0x7000, 0x10) == 1);
    FILE *f = tmpfile();
    CHECK(f != NULL);
    if (f) {
        char report[16384];
        recomp_report(&m, f);
        rewind(f);
        const size_t n = fread(report, 1, sizeof report - 1, f);
        report[n] = 0;
        CHECK(strstr(report, "[matched] UNLOAD.OVL 0000:0010 replaced during call: ran 1 times") != NULL);
        CHECK(strstr(report, "[matched] OVERRUN UNLOAD.OVL 0000:0010 replaced during call: past the event limit 1 times, the first by 1 instructions") != NULL);
        fclose(f);
    }
}

/* The observer reads a projected vertex without touching the machine. */
static int obs_calls, obs_range;
static int32_t obs_xf[3], obs_px[2];
static void obs_vertex_seen(void *u, uint64_t icount, const int32_t xf[3], const int32_t px[2], int range,
                            uint16_t xf_at, uint16_t px_at)
{
    (void)u; (void)icount; (void)xf_at; (void)px_at;
    obs_calls++; obs_range = range;
    for (int k = 0; k < 3; k++) obs_xf[k] = xf[k];
    for (int k = 0; k < 2; k++) obs_px[k] = px[k];
}
static void check_observer(void)
{
    static const f117_observer o = { 0, 0, obs_vertex_seen, 0 };
    memset(m.mem + 0x20000, 0, 0x100);
    m.cpu.seg[S_DS] = 0x2000;
    /* camera-space vertex at DS:0010: x = -2, y = 0x00012345, z with the high word 0x0200 (near) */
    const uint32_t xf[3] = { 0xFFFFFFFEu, 0x00012345u, 0x02001234u };
    for (int k = 0; k < 3; k++)
        for (int b = 0; b < 4; b++) m.mem[0x20010 + 4 * k + b] = (uint8_t)(xf[k] >> (8 * b));
    const uint32_t px[2] = { 0xFFFFFF9Du, 0x000000C8u };           /* -99, 200 */
    for (int k = 0; k < 2; k++)
        for (int b = 0; b < 4; b++) m.mem[0x20040 + 4 * k + b] = (uint8_t)(px[k] >> (8 * b));
    m.mem[0x27D8E] = 0;
    const uint64_t before = fnv1a64(m.mem + 0x20000, 0x100);
    const uint16_t sp = m.cpu.r[R_SP];
    observe_vertex(&m, 0x0010, 0x0040);                              /* no observer: nothing */
    CHECK(obs_calls == 0);
    observe_set(&o);
    observe_vertex(&m, 0x0010, 0x0040);
    CHECK(obs_calls == 1 && obs_range == 0);
    CHECK(obs_xf[0] == -2 && obs_xf[1] == 0x12345 && obs_xf[2] == 0x02001234);
    CHECK(obs_px[0] == -99 && obs_px[1] == 200);
    m.mem[0x20010 + 0x0A] = 0x80;                                    /* z high word 0x8000.. behind the eye */
    m.mem[0x20010 + 0x0B] = 0xFF;
    observe_vertex(&m, 0x0010, 0x0040);
    CHECK(obs_calls == 2 && obs_range == 2 && obs_px[0] == 0 && obs_px[1] == 0);
    m.mem[0x20010 + 0x0A] = 0x10; m.mem[0x20010 + 0x0B] = 0x00;     /* z high word 0x10: mid range */
    observe_vertex(&m, 0x0010, 0x0040);
    CHECK(obs_range == 1 && obs_px[0] == -99);
    m.mem[0x20010 + 0x0A] = 0x34; m.mem[0x20010 + 0x0B] = 0x12;     /* restore the bytes compared below */
    m.mem[0x20010 + 0x0A] = (uint8_t)(xf[2] >> 16); m.mem[0x20010 + 0x0B] = (uint8_t)(xf[2] >> 24);
    CHECK(fnv1a64(m.mem + 0x20000, 0x100) == before);                /* it read, and wrote nothing */
    CHECK(m.cpu.r[R_SP] == sp);
    m.mem[0x27D8E] = 21;
    m.mem[0x2001A] = m.mem[0x2001B] = 0; /* Z=0 is valid for a map object. */
    const cpu_t saved = m.cpu;
    const uint64_t all_memory = fnv1a64(m.mem, MEM_SIZE);
    observe_vertex(&m, 0x0010, 0x0040);
    CHECK(obs_range == 3 && obs_px[0] == -99 && obs_px[1] == 200);
    CHECK(!memcmp(&m.cpu, &saved, sizeof saved));
    CHECK(fnv1a64(m.mem, MEM_SIZE) == all_memory);
    observe_set(NULL);
}

static int graphics_calls, graphics_entry;
static uint64_t graphics_clock;
static void graphics_seen(void *u, uint64_t clock, char kind, const int32_t *v, int n)
{
    (void)u;
    CHECK(kind == 'X' && n == 3);
    graphics_calls++; graphics_entry = v[0]; graphics_clock = clock;
}

/* The matched thunk must emit the same entry record before its far jump,
 * and a declined one must emit it too: the original code then runs the
 * jump with no hook (R64). */
static void check_observed_graphics_thunks(void)
{
    static const f117_observer observer = { 0, 0, 0, graphics_seen };
    static const uint16_t ips[] = { 0x021E, 0x0228, 0x022D };
    const cpu_t saved = m.cpu;
    observe_set(&observer);
    for (unsigned k = 0; k < sizeof ips / sizeof ips[0]; k++) {
        const recomp_override *o = NULL;
        for (unsigned i = 0; i < matched_count(); i++) {
            const recomp_override *candidate = matched_entry(i);
            if (!strcmp(candidate->module, "VGAME.EXE") && candidate->seg == 0x1E42 && candidate->ip == ips[k]) o = candidate;
        }
        CHECK(o != NULL);
        if (!o) continue;
        m.cpu.seg[S_CS] = 0x2000; m.cpu.ip = ips[k];
        m.cpu.icount = 100; m.cpu.stop_at = 100;
        const uint32_t a = phys(0x2000, ips[k]);
        m.mem[a + 1] = 0x34; m.mem[a + 2] = 0x12;
        m.mem[a + 3] = 0x78; m.mem[a + 4] = 0x56;
        const int before = graphics_calls;
        CHECK(o->fn(&m) == 0 && graphics_calls == before + 1 && graphics_clock == 100);
        m.cpu.stop_at = 101;
        CHECK(o->fn(&m) == 1);
        CHECK(graphics_calls == before + 2 && graphics_entry == (ips[k] - 0x011A) / 5 && graphics_clock == 100);
        CHECK(m.cpu.ip == 0x1234 && m.cpu.seg[S_CS] == 0x5678 && m.cpu.icount == 101);
    }
    observe_set(NULL);
    m.cpu = saved;
}

static int edge_calls, edge_n;
static uint64_t edge_clock;
static int32_t edge_values[18];
static void obs_edge_seen(void *u, uint64_t at, char kind, const int32_t *v, int n)
{
    (void)u;
    CHECK(kind == 'G' && n == 18);
    edge_calls++; edge_n = n; edge_clock = at;
    if (n == 18) memcpy(edge_values, v, sizeof edge_values);
}
static void observer_put(uint16_t at, uint32_t value, int bytes)
{
    for (int k = 0; k < bytes; k++)
        m.mem[phys(m.cpu.seg[S_DS], (uint16_t)(at + k))] = (uint8_t)(value >> (8 * k));
}
static void check_edge_snapshot(void)
{
    static const f117_observer o = { 0, 0, 0, obs_edge_seen };
    const cpu_t saved = m.cpu;
    const uint16_t segments[] = { 0x2000, 0xA000, 0xFFFF };
    /* The first camera record and second projection cross offset FFFF;
     * the last segment also crosses the physical one-megabyte wrap. */
    const int32_t values[2][6] = {
        { -2, 0x12345678, (int32_t)0xFFFFABCDu, -99, 200, 0 },
        { 123, -456, 0x01001234, (int32_t)0x80001234u, -300, 1 }
    };
    for (int s = 0; s < 3; s++) {
        /* Exercise camera and projection wraps separately: using both
         * FFFE and FFFF at once would deliberately overlap the records. */
        const uint16_t index[2] = { s == 0 ? 0x1CA5 : 0, s == 0 ? 8 : 0x294B };
        m.cpu.seg[S_DS] = segments[s];
        m.cpu.t386 = 1; m.cpu.t386_vga_lo = 0xA0000;
        m.cpu.t386_vga_size = 0x10000; m.cpu.t386_vga_byte = 32;
        m.cpu.t386_dev = 17; m.cpu.icount = 1234567;
        observer_put(0x7D8E, s ? 21 : 0, 1);
        observer_put(0x8602, 0xFF9D, 2); observer_put(0x8604, 52, 2);
        int32_t expected[18] = { 0x5EEA, (uint16_t)(index[0] + 0xD6B4),
            (uint16_t)(index[1] + 0xD6B4), 0xFF9D, 52 };
        for (int e = 0; e < 2; e++) {
            const uint16_t camera = (uint16_t)(2u * index[e] + 0xC6B4u);
            const uint16_t projected = (uint16_t)expected[1 + e];
            for (int k = 0; k < 3; k++) observer_put((uint16_t)(camera + 4 * k), (uint32_t)values[e][k], 4);
            for (int k = 0; k < 2; k++) observer_put((uint16_t)(projected + 4 * k), (uint32_t)values[e][3 + k], 4);
            memcpy(expected + 5 + 6 * e, values[e], sizeof values[e]);
        }
        expected[17] = s ? 21 : 0;
        const cpu_t before = m.cpu;
        const uint64_t memory = fnv1a64(m.mem, MEM_SIZE);
        const int calls_before = edge_calls;
        observe_set(NULL);
        observe_edge_prepared(&m, 0x5EEA, index[0], index[1]);
        CHECK(edge_calls == calls_before);
        observe_set(&o);
        observe_edge_prepared(&m, 0x5EEA, index[0], index[1]);
        CHECK(edge_calls == calls_before + 1 && edge_n == 18);
        CHECK(edge_clock == before.icount);
        CHECK(memcmp(edge_values, expected, sizeof expected) == 0);
        CHECK(memcmp(&m.cpu, &before, sizeof before) == 0);
        CHECK(fnv1a64(m.mem, MEM_SIZE) == memory);
    }
    observe_set(NULL);
    m.cpu = saved;
}

/* A switched-on fix takes the place of the parity routine at its address, whichever of the two was
 * registered first: the parity routine is registered first here, as recomp_init does, and once the fix
 * is on only the fix runs there (recomp_override_step). */
static int parity_calls, fix_calls;
static int parity_routine(machine_t *mm)
{
    parity_calls++;
    mm->cpu.ip = (uint16_t)(mm->cpu.ip + 2);
    mm->cpu.icount++;
    return 1;
}
static int fix_routine(machine_t *mm)
{
    fix_calls++;
    mm->cpu.ip = (uint16_t)(mm->cpu.ip + 4);
    mm->cpu.icount++;
    return 1;
}

static void check_fix_takes_place(void)
{
    enum { SEG = 0x6400, IP = 0x0040 };
    static uint8_t image[0x200];
    m.engine = ENGINE_RECOMP;                  /* parity routines run only on the recompiled engine */
    const recomp_override parity = { "PARITY", "FIXPLACE.OVL", 0, 0, IP, parity_routine, "parity routine (test)", 1 };
    const recomp_override fix = { "FIXTEST", "FIXPLACE.OVL", 0, 0, IP, fix_routine, "fix (test)" };
    CHECK(recomp_override_add(&parity) >= 0);
    CHECK(recomp_override_add(&fix) >= 0);
    recomp_module_load(NULL, &m, "FIXPLACE.OVL", image, sizeof image, MODLOAD_OVERLAY, SEG, SEG);
    CHECK(step_at(SEG, IP) == 1 && parity_calls == 1 && fix_calls == 0);   /* the fix is off: the parity routine */
    CHECK(recomp_override_enable("FIXTEST", 1) == 1);
    CHECK(step_at(SEG, IP) == 1 && parity_calls == 1 && fix_calls == 1);   /* on: the fix alone */
    CHECK(recomp_override_enable("FIXTEST", 0) == 1);
    CHECK(step_at(SEG, IP) == 1 && parity_calls == 2 && fix_calls == 1);   /* off again */
}

/* Passive hooks must run when the original body runs: interpreter and 386
 * bypass matched bodies. A hook declines after reading, so the caller then
 * executes the original instruction exactly once. */
static int passive_calls;
static int passive_seen(machine_t *mm) { (void)mm; passive_calls++; return 0; }
static void check_original_observer(void)
{
    enum { SEG = 0x6800, IP = 0x0020 };
    static uint8_t image[0x100];
    const recomp_override o = { "observe", "ORIGOBS.OVL", 0, 0, IP, passive_seen, "original observer (test)", 1 };
    CHECK(recomp_override_add(&o) >= 0);
    const recomp_override parity = { "PARITYOBS", "ORIGOBS.OVL", 0, 0, IP + 2, parity_routine, "shared parity entry (test)", 1 };
    const recomp_override shared = { "observe", "ORIGOBS.OVL", 0, 0, IP + 2, passive_seen, "shared observer (test)", 1 };
    CHECK(recomp_override_add(&parity) >= 0);
    CHECK(recomp_override_add(&shared) >= 0);
    recomp_module_load(NULL, &m, "ORIGOBS.OVL", image, sizeof image, MODLOAD_OVERLAY, SEG, SEG);
    for (int engine = 0; engine < 2; engine++) for (int profile = 0; profile < 2; profile++) {
        m.engine = engine ? ENGINE_RECOMP : ENGINE_INTERP;
        m.cpu.t386 = profile;
        m.cpu.io_cross = 17;
        m.cpu.seg[S_CS] = SEG; m.cpu.ip = IP;
        const cpu_t before = m.cpu;
        const uint64_t memory = fnv1a64(m.mem, MEM_SIZE);
        const int n = passive_calls;
        CHECK(recomp_override_step(&m) == -1 && passive_calls == n + 1);
        CHECK(!memcmp(&m.cpu, &before, sizeof before));
        CHECK(fnv1a64(m.mem, MEM_SIZE) == memory);
    }
    /* A profile bypass of a parity body must still visit an observer later
     * in the placement list. The default recomp path uses the body itself. */
    for (int engine = 0; engine < 2; engine++) for (int profile = 0; profile < 2; profile++) {
        m.engine = engine ? ENGINE_RECOMP : ENGINE_INTERP;
        m.cpu.t386 = profile; m.cpu.io_cross = 17;
        m.cpu.seg[S_CS] = SEG; m.cpu.ip = IP + 2;
        const cpu_t before = m.cpu;
        const int n = passive_calls, pn = parity_calls;
        const int result = recomp_override_step(&m);
        if (!engine || profile) {
            CHECK(result == -1 && passive_calls == n + 1 && parity_calls == pn);
            CHECK(!memcmp(&m.cpu, &before, sizeof before));
        } else {
            CHECK(result == 1 && passive_calls == n && parity_calls == pn + 1);
        }
    }
    m.cpu.t386 = 0;
    m.cpu.io_cross = 0;
}

int main(int argc, char **argv)
{
    m.mem = calloc(1, MEM_SIZE);
    if (!m.mem) return 1;
    cpu_init(&m.cpu, m.mem);
    m.cpu.user = &m;
    recomp_init(&m);

    static uint8_t file[0x400];
    for (unsigned i = 0; i < sizeof file; i++) file[i] = (uint8_t)(i * 7);
    const uint64_t hash = fnv1a64(file, sizeof file);
    const recomp_override good = { "T1", "GAME.OVL", hash, 0x0001, 0x0020, skip_two, "test" };
    const recomp_override other = { "T2", "GAME.OVL", hash ^ 1, 0x0000, 0x0040, skip_two, "wrong file" };
    const recomp_override named = { "T3", "OTHER.OVL", 0, 0x0000, 0x0050, skip_two, "wrong name" };
    /* Matched routines (src/matched) are registered first, by recomp_init. */
    const int base = recomp_override_add(&good);
    CHECK(base >= 0);
    CHECK(recomp_override_add(&other) == base + 1);
    CHECK(recomp_override_add(&named) == base + 2);
    CHECK(recomp_override_add(&(recomp_override){ "X", "Y", 0, 0, 0, NULL, "" }) == -1);

    /* Registered but off: nothing is placed, before or after a load. */
    recomp_module_load(NULL, &m, "game.ovl", file, sizeof file, MODLOAD_OVERLAY, 0x2000, 0x2000);
    memcpy(m.mem + 0x20000, file, sizeof file);   /* the loader writes the image after announcing it */
    CHECK(recomp_overrides_live == 0);
    CHECK(step_at(0x2001, 0x0020) == 0 && calls == 0);

    /* On: placed at CS = load segment + 1, IP 0x20 (linear 0x20030) only. */
    CHECK(recomp_override_enable("T1", 1) == 1);
    CHECK(recomp_overrides_live == 1);
    CHECK(step_at(0x2001, 0x0020) == 1 && calls == 1 && m.cpu.ip == 0x0022);
    CHECK(step_at(0x2001, 0x0021) == 0 && calls == 1);
    /* The same linear address under another CS is a different instruction. */
    CHECK(step_at(0x2000, 0x0030) == 0 && calls == 1);
    /* Declining asks for the original instruction. */
    answer = 0;
    CHECK(step_at(0x2001, 0x0020) == -1 && calls == 2);
    answer = 1;

    /* A file whose hash differs, or another module's name, places nothing. */
    CHECK(recomp_override_enable("T2", 1) == 1 && recomp_override_enable("T3", 1) == 1);
    CHECK(recomp_overrides_live == 1);
    CHECK(step_at(0x2000, 0x0040) == 0 && step_at(0x2000, 0x0050) == 0);

    /* "all" switches every one; off removes the placement at once. */
    CHECK(recomp_override_enable("all", 0) == 3);
    CHECK(recomp_overrides_live == 0);
    CHECK(step_at(0x2001, 0x0020) == 0 && calls == 2);
    CHECK(recomp_override_enable("missing", 1) == 0);

    /* Enabled before the module arrives: placed by the load itself, and
     * gone when another load overwrites the module. */
    recomp_override_enable("T1", 1);
    recomp_module_load(NULL, &m, "game.ovl", file, sizeof file, MODLOAD_OVERLAY, 0x3000, 0x3000);
    memcpy(m.mem + 0x30000, file, sizeof file);
    CHECK(recomp_overrides_live == 2);
    CHECK(step_at(0x3001, 0x0020) == 1 && calls == 3);
    static uint8_t junk[0x40];
    recomp_module_load(NULL, &m, "junk.ovl", junk, sizeof junk, MODLOAD_OVERLAY, 0x3002, 0x3002);
    memcpy(m.mem + 0x30020, junk, sizeof junk);
    CHECK(recomp_overrides_live == 1);
    CHECK(step_at(0x3001, 0x0020) == 0 && calls == 3);
    CHECK(step_at(0x2001, 0x0020) == 1 && calls == 4);

    /* The enabled ids, each once, are what a recorded session names. */
    char ids[64];
    recomp_override_enable("all", 0);
    recomp_override_ids(ids, sizeof ids);
    CHECK(!strcmp(ids, ""));
    recomp_override_enable("T3", 1);
    recomp_override_enable("T1", 1);
    recomp_override_ids(ids, sizeof ids);
    CHECK(!strcmp(ids, "T1 T3"));

    /* The log line: written only when fixes are on, read back exactly. */
    const char *path = "test_overrides.log";
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    if (f) {
        inputlog_header(f, 9000000, 1);
        inputlog_fixes(f, "");
        fclose(f);
        char back[64] = "x";
        inputlog_read_fixes(path, back, sizeof back);
        CHECK(!strcmp(back, ""));
    }
    f = fopen(path, "w");
    if (f) {
        inputlog_header(f, 9000000, 1);
        inputlog_fixes(f, ids);
        fprintf(f, "K 100 1E\n");
        fclose(f);
        char back[64] = "";
        inputlog_read_fixes(path, back, sizeof back);
        CHECK(!strcmp(back, "T1 T3"));
        uint64_t ips = 0, t = 0;
        inputlog_read_header(path, &ips, &t);
        CHECK(ips == 9000000 && t == 1);
        inputlog_reader *r = inputlog_open(path);
        CHECK(r && !inputlog_done(r));     /* the comment line is not an input */
        inputlog_close(r);
    }
    remove(path);

    /* Data corrections (D4's world half): only the named file of the right
     * size, only the byte expected there, only while the fix is on, and
     * wherever the read window falls. */
    static uint8_t wld[2159];
    uint8_t got[16];
    memset(wld, 0, sizeof wld);
    memcpy(got, wld + 0x530, 16);
    fixes_file_data(NULL, &m, "lb.wld", 2159, 0x530, got, 16);
    CHECK(got[0x0A] == 0);                                     /* off */
    CHECK(fixes_enable("D4", 1) == 1);
    fixes_file_data(NULL, &m, "lb.wld", 2159, 0x530, got, 16);
    CHECK(got[0x0A] == 1);                                     /* LB.WLD 0x53A */
    memset(got, 0, sizeof got);
    fixes_file_data(NULL, &m, "LB.WLD", 2160, 0x530, got, 16);
    CHECK(got[0x0A] == 0);                                     /* another size */
    fixes_file_data(NULL, &m, "PG.WLD", 2159, 0x530, got, 16);
    CHECK(got[0x0A] == 0);                                     /* another file */
    got[0x0A] = 7;
    fixes_file_data(NULL, &m, "LB.WLD", 2159, 0x530, got, 16);
    CHECK(got[0x0A] == 7);                                     /* not the shipped byte */
    uint8_t one = 0;
    fixes_file_data(NULL, &m, "LB.WLD", 2159, 0x53A, &one, 1);
    CHECK(one == 1);                                           /* a one-byte window */
    uint8_t nc[2] = { 0x08, 0x08 };
    fixes_file_data(NULL, &m, "NC.WLD", 2383, 0x1F1, nc, 1);
    fixes_file_data(NULL, &m, "NC.WLD", 2383, 0x201, nc + 1, 1);
    CHECK(nc[0] == 0x09 && nc[1] == 0x09);                     /* North Cape's credit bit */
    char on[64];
    fixes_enabled(on, sizeof on);
    CHECK(!strcmp(on, "D4"));
    fixes_enable("all", 0);
    one = 0;
    fixes_file_data(NULL, &m, "LB.WLD", 2159, 0x53A, &one, 1);
    CHECK(one == 0);

    /* A fix's scheduled OPL writes (D2's speech): each at its own time,
     * a shadow address read when issued, and the guest's channel-0 writes
     * held off only while any remain. */
    m.ips = 9000000;
    pc_reset(&m);
    m.hooks.opl_write = opl_seen;
    m.cpu.icount = 1000;
    CHECK(machine_opl_scheduled_until(&m) == 0);
    CHECK(machine_opl_schedule(&m, 1500, 0x43, 0x08, 0));
    CHECK(machine_opl_schedule(&m, 2000, 0xB0, 0, 0x5000));
    CHECK(machine_opl_scheduled_until(&m) == 2000);
    pc_io_write(&m.cpu, 0x388, 0x43, 1);
    pc_io_write(&m.cpu, 0x389, 0x11, 1);                   /* channel 0: held off */
    pc_io_write(&m.cpu, 0x388, 0x44, 1);
    pc_io_write(&m.cpu, 0x389, 0x22, 1);                   /* channel 1: passes */
    CHECK(nwrites == 1 && writes[0].reg == 0x44 && m.opl_sched_dropped == 1);
    m.cpu.icount = 1499; pc_events(&m);
    CHECK(nwrites == 1);                                   /* not yet due */
    m.mem[0x5000] = 0x31;
    m.cpu.icount = 2100; pc_events(&m);
    CHECK(nwrites == 3 && writes[1].at == 1500 && writes[1].val == 0x08);
    CHECK(writes[2].at == 2000 && writes[2].reg == 0xB0 && writes[2].val == 0x31);
    CHECK(machine_opl_scheduled_until(&m) == 0);
    pc_io_write(&m.cpu, 0x388, 0xB0, 1);
    pc_io_write(&m.cpu, 0x389, 0x20, 1);                   /* free again */
    CHECK(nwrites == 4 && writes[3].reg == 0xB0 && writes[3].val == 0x20);
    machine_shutdown(&m);

    check_observer();
    check_edge_snapshot();
    check_observed_graphics_thunks();
    check_override_capacity();
    check_replaced_override_report();
    /* No two of the real tables' entries share a place, except where the matched routine calls the
     * observer itself (vgame_horizon_bands, vgame_model_edge_spans and vgame_model_poly_finish): at one address only the
     * first that applies runs, and a merge once left two observer hooks idle this way. */
    static const char *const deliberate[] = { "VGAME.EXE 0000:1450", "VGAME.EXE 0000:2F9D", "VGAME.EXE 130D:004A", "VGAME.EXE 130D:0116", "VGAME.EXE 120A:0B3B", "VGAME.EXE 0FB2:01E6", "VGAME.EXE 120A:00CF", "VGAME.EXE 1377:004C", "VGAME.EXE 1377:0055", "VGAME.EXE 1377:005E", "VGAME.EXE 1E42:021E", "VGAME.EXE 1E42:0228", "VGAME.EXE 1E42:022D", NULL };
    observe_register();
    fixes_register();
    CHECK(recomp_override_duplicates(stdout, deliberate) == 0);
    check_fix_takes_place();
    check_original_observer();
    check_lookup(argc == 2 && !strcmp(argv[1], "--bench"));
    recomp_shutdown(&m);
    if (failures) { fprintf(stderr, "%d failures\n", failures); return 1; }
    printf("code overrides: all checks passed\n");
    return 0;
}
