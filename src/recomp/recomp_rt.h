/* recomp_rt.h - the recompiled code's runtime: which translations exist,
 * where each module is loaded now, and whether its bytes still match.
 *
 * See docs/architecture.md. In short: the recompiler translates each of
 * the game's modules from its unpacked, unrelocated image; at run time
 * every program or overlay DOS loads is matched to its module by the file
 * it came from, and registered at its load segment. A control transfer
 * into registered memory runs the translation when, and only when, the
 * bytes there are the bytes it was translated from (with the relocations
 * this load applied). Anything else - code no translation covers, a module
 * whose bytes changed, a CS that does not match - is interpreted, one
 * instruction at a time, by the reference interpreter. Correctness never
 * depends on how much was translated.
 */
#ifndef F117R_RECOMP_RT_H
#define F117R_RECOMP_RT_H

#include "machine.h"
#include "../present/tls.h"

void recomp_init(machine_t *m);
/* machine_hooks.module_load */
void recomp_module_load(void *user, machine_t *m, const char *name,
                        const uint8_t *file, size_t len, int kind,
                        uint16_t load_seg, uint16_t reloc);
/* Translated code from CS:IP until cpu.stop_at; 0 if none applies here. */
int  recomp_run(machine_t *m);
/* Record the instruction about to be interpreted (coverage / misses). */
void recomp_note_interp(machine_t *m);
/* Write coverage to `path` (appending) as instances are replaced and at
 * shutdown; NULL or "" turns it off. F117R_COVERAGE sets it at init. */
void recomp_set_coverage(machine_t *m, const char *path);
void recomp_shutdown(machine_t *m);
/* Counters: translated vs interpreted instructions, invalidations, misses. */
void recomp_report(machine_t *m, FILE *f);

/* ---- code overrides ----------------------------------------------------
 * Hand-written C that replaces the original's code at one address of one
 * module, under either engine: how code fixes attach (docs/bugs.md). An
 * override is registered off. Enabled, every instruction start at its
 * address runs the C instead; a translated region containing the address
 * is refused, so the interpreter, which looks first, reaches it. The C
 * returns 1 having left CS:IP and the clock where the replaced code would
 * have, or 0 to run the original instruction there after all. With none
 * enabled nothing changes: the run loop tests one counter. */
typedef int (*recomp_override_fn)(machine_t *m);
typedef struct {
    const char *id;          /* the switch, e.g. "D5" */
    const char *module;      /* upper-case file name, e.g. "VGAME.EXE" */
    uint64_t    file_hash;   /* FNV-1a 64 of the file as DOS reads it; 0 = any */
    uint16_t    seg, ip;     /* CS = load segment + seg */
    recomp_override_fn fn;
    const char *what;        /* one line, for --list-fixes */
    int         matched;     /* Phase 2 (1 near routine, 2 far, 3 interrupt): a hand-written equivalent of the code
                              * at this address, always on and placed only
                              * for the recompiled engine (the interpreter
                              * keeps running the original, so every route
                              * compares the two); F117R_NO_MATCHED=1 leaves
                              * them all out */
} recomp_override;
/* Register (off); the index, or -1 when the table is full. */
int  recomp_override_add(const recomp_override *o);
/* Switch every override with this id ("all" for every one); how many. */
int  recomp_override_enable(const char *id, int on);
/* Hooks the render copy's thread uses: request() before the program table changes (a module load, an override switch) must return only when no other thread runs guest code
 * through the runtime, release() after it. Left unset: nothing to do. */
void recomp_set_quiesce(void (*request)(void), void (*release)(void));
/* Overrides sharing a place, printed; the count of those not in `allowed` ("MODULE SEG:OFF"). */
int recomp_override_duplicates(FILE *f, const char *const *allowed);
/* 1 when an enabled fix (not a matched routine) is placed at a linear
 * address in [lo, hi): a matched routine spanning it declines, so the
 * original runs and the fix gets its turn. */
int  recomp_fix_placed_in(uint32_t lo, uint32_t hi);
/* The enabled overrides' ids, space-separated, each once ("" for none). */
void recomp_override_ids(char *out, size_t n);
/* Enabled overrides now placed in loaded modules. */
extern int recomp_overrides_live;
/* At CS:IP: 1 an override ran, -1 one asked for the original instruction,
 * 0 none is placed here. */
int  recomp_override_step(machine_t *m);

/* A fix can run a stretch of the game by itself and look at every address on the way (the mountain check, scene_contact in fixes.c). While recomp_own is set,
 * on this thread: what a matched routine calls is run by `run` instead of the machine; the scene walk (VGAME 04E6) asks `skip` before it places an object;
 * matched routines note no drawing; and a fix placed inside a routine does not keep it from running, since the stretch is the original's code without fixes. */
typedef struct { int (*run)(machine_t *m); int (*skip)(cpu_t *c); } recomp_own_run;
extern F117_TLS const recomp_own_run *recomp_own;
/* At CS:IP: 1 the matched routine placed there ran (never a fix or an observer), 0 there is none or it declined. */
int  recomp_matched_step(machine_t *m);

#endif
