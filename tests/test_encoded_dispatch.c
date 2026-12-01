/* Integration check for SETUP's self-decoding media-check overrides.
 * Usage: test_encoded_dispatch path/to/SETUP.EXE (the original game file).
 * This exercises the real module lookup and override dispatcher, not just the
 * bodies called directly by func_lockstep. No decoded file is written. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "machine.h"
#include "recomp_rt.h"
#include "recomp_gen.h"
#include "matched.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static machine_t m;
static int calls, failures;
#undef CHECK
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); failures++; } } while (0)

static int probe(machine_t *p) { calls++; p->cpu.icount++; p->cpu.ip++; return 1; }
static int step_at(uint16_t ip)
{
    m.cpu.seg[S_CS] = 0x41E1; m.cpu.ip = ip;
    m.cpu.icount = 1000; m.cpu.stop_at = 2000; m.cpu.charged = 0; m.cpu.io_cross = 0;
    return recomp_override_step(&m);
}

int main(int argc, char **argv)
{
    static const uint16_t entries[] = {0x0050,0x0141,0x01C2,0x022C,0x024C,0x0256,0x025D,0x02BB,0x02DA};
    const rc_module *mod = NULL;
    FILE *f;
    long length;
    uint8_t *file;
    if (argc != 2 || !(f = fopen(argv[1], "rb"))) { fprintf(stderr, "supply the original SETUP.EXE\n"); return 2; }
    if (fseek(f, 0, SEEK_END) || (length = ftell(f)) <= 0 || fseek(f, 0, SEEK_SET) ||
        !(file = malloc((size_t)length))) { fclose(f); return 2; }
    if (fread(file, 1, (size_t)length, f) != (size_t)length) { fclose(f); free(file); return 2; }
    fclose(f);
    for (unsigned i = 0; i < RC_NMODULES; i++)
        if (RC_MODULES[i]->file_hash == SETUP_47304) mod = RC_MODULES[i];
    if (!mod || mod->size < 0x211Cu || !(m.mem = calloc(1, MEM_SIZE))) { free(file); return 2; }
    cpu_init(&m.cpu, m.mem); m.cpu.user = &m;
    m.engine = ENGINE_RECOMP; m.ips = MACHINE_DEFAULT_IPS;
    /* Leave the production table off so the probe is the only body at each
     * address. Enable matching again before registering the probe rows. */
#ifdef _WIN32
    _putenv_s("F117R_NO_MATCHED", "1");
#else
    setenv("F117R_NO_MATCHED", "1", 1);
#endif
    recomp_init(&m);
#ifdef _WIN32
    _putenv_s("F117R_NO_MATCHED", "");
#else
    unsetenv("F117R_NO_MATCHED");
#endif
    for (unsigned i = 0; i < sizeof entries / sizeof entries[0]; i++) {
        const recomp_override o = {"P2ENC", "SETUP.EXE", SETUP_47304, 0x01E1, entries[i], probe, "test", 1};
        CHECK(recomp_override_add(&o) >= 0);
    }
    recomp_module_load(NULL, &m, "SETUP.EXE", file, (size_t)length, MODLOAD_EXEC, 0x4000, 0x4000);
    memcpy(m.mem + 0x40000, mod->image, mod->size);
    for (unsigned i = 0; i < sizeof entries / sizeof entries[0]; i++) CHECK(step_at(entries[i]) == 0);
    CHECK(calls == 0);
    for (unsigned ip = 0x0050; ip < 0x030C; ip++)
        if (ip < 0x00CE || ip >= 0x0141) m.mem[phys(0x41E1, (uint16_t)ip)] ^= (uint8_t)ip;
    for (unsigned i = 0; i < sizeof entries / sizeof entries[0]; i++) CHECK(step_at(entries[i]) == 1);
    if (calls != (int)(sizeof entries / sizeof entries[0])) fprintf(stderr, "probe calls: %d\n", calls);
    CHECK(calls == (int)(sizeof entries / sizeof entries[0]));
    m.mem[phys(0x41E1, 0x0060)] ^= 1; /* an altered non-entry byte invalidates every decoded body */
    for (unsigned i = 0; i < sizeof entries / sizeof entries[0]; i++) CHECK(step_at(entries[i]) == 0);
    CHECK(calls == (int)(sizeof entries / sizeof entries[0]));
    recomp_shutdown(&m); free(m.mem); free(file);
    if (!failures) puts("encoded dispatch: encoded and modified rows declined; all decoded entries dispatched");
    return failures ? 1 : 0;
}
