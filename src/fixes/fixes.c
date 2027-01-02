/* fixes.c - the switchable fixes. See fixes.h.
 *
 * A fix is code overrides (recomp_rt.h), data corrections applied as DOS
 * reads a file, or both. Each is pinned to the shipped files it was written
 * against: an override by the program's file hash, a data correction by
 * file name, size and the byte it replaces.
 *
 * The recompiler reads OVERRIDES below (recompiler/recomp.py
 * override_sites) to give each address a region of its own; keep each
 * entry's id, module, hash, segment and offset on one line in this form.
 */
#include "../present/tls.h"
#include "sight.h"
#include "fixes.h"
#include "recomp_rt.h"
#include "x86_sem.h"
#include "weapon_sweep.h"

#include <stdlib.h>
#include <string.h>

/* The files the GOG and Steam releases ship (byte-identical): MicroProse's final 473.04 update. */
#define VGAME_47304 0x8287450CCA85106FULL
#define START_47304 0xC65ECC83823E4907ULL
#define ASOUND_47304 0x9CD012D9D4A2CF30ULL
#define RSOUND_47304 0x14F2AE43AE88ED82ULL
#define ISOUND_47304 0x10F8563448FCD578ULL
#define END_47304   0xFA7167EE4E377EC1ULL
#define SETUP_47304 0xEDD5021CF28E7FC4ULL
#define MPS_LOGO_47304 0x02B05A7CAB0B4197ULL

/* D5. VGAME's impact gate at 0x06D1C admits weapon types 1Eh, 1Dh and 1Ch;
 * anything else reaches the jmp at 0x6D2E to the skip at 0x6EBB. A supply
 * drop is type 26h, so the credit path at 0x6E4C - which tests for 26h
 * itself, at 0x6D35 - never runs. The fix lets 26h continue to 0x6D31 as
 * the three admitted types do; every other type still takes the jmp. */
static int fix_d5(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t type = seg_read16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] - 0x12));
    c->op_cs = c->seg[S_CS];
    c->op_ip = c->ip;
    c->ip = type == 0x26 ? 0x6D31 : 0x6EBB;
    c->icount++;                     /* the one instruction it replaces */
    return 1;
}

/* D1TTL. A ground SA-5 starts with range(150) * S * 16 frames of life:
 * 33,600 at S=14, 36,000 at S=15. Slots are active until this WORD is zero
 * (0x708D), but the proximity hit guard at 0x6F19 uses signed JLE after
 * comparing it with 4*S. Thus a newly launched SA-5 cannot hit until its
 * lifetime falls below 32,768, about three minutes later at S=15.
 * Use unsigned JBE for valid lifetimes at this one branch. A seeker can
 * clear life at 0x72A5 before the move decrements it to FFFF; do not turn
 * FFFF-range abandoned missiles into new damage sources. This bound cannot
 * identify an old abandoned counter after it decays into the valid range;
 * preventing lifetime underflow is the separate D1SLOT repair.
 * No shipped weapon
 * starts above range(150) * maxS(15) * 16 = 36,000 frames.
 * The countdown, motion, guidance,
 * clocks and the intentional final 4*S-frame hit suppression are retained.
 * With the fix off the shipped signed comparison still runs. */
static int fix_d1ttl_hit(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t life = seg_read16(c, c->seg[S_DS], (uint16_t)(c->r[R_SI] + 0x3C48));
    const int skip = life <= 36000 ? (c->flags & (F_CF | F_ZF)) != 0
        : (c->flags & F_ZF) != 0 || ((c->flags & F_SF) != 0) != ((c->flags & F_OF) != 0);
    c->op_cs = c->seg[S_CS];
    c->op_ip = c->ip;
    c->ip = skip ? 0x6F72 : 0x6F1B;
    c->icount++;
    return 1;
}

/* D1SLOT. An incoming seeker can cancel its missile by clearing life at
 * 72A5, but the common movement path still reaches DEC at 6CA6. Zero then
 * becomes FFFF, occupying the launcher's (index & 7) slot again. Keep the
 * cancelled life zero at this boundary. Retain the original DEC flags and
 * instruction count; all positive lifetimes and player slots decline to
 * the original instruction. This is separate from D1TTL's hit guard. */
static int fix_d1slot_countdown(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const int16_t slot = (int16_t)seg_read16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] - 0x1E));
    if (slot < 0 || slot >= 8 ||
        seg_read16(c, c->seg[S_DS], (uint16_t)(c->r[R_SI] + 0x3C48)) != 0) return 0;
    (void)alu_dec(c, 0, 1);            /* the replaced DEC, including preserved CF */
    c->op_cs = c->seg[S_CS];
    c->op_ip = c->ip;
    c->ip = 0x6CAA;
    c->icount++;
    return 1;
}

static uint64_t weapon_epoch(const machine_t *m)
{
    return m->nproc ? m->procs[m->nproc - 1].start_icount : 0;
}

/* D1REAL: real-time simulation, fifteen steps for normal play or legacy eight.
 * Enter at D441 rather than inside it so the whole-routine matched override
 * cannot bypass this correction. The original code derives every S rate.
 * Eight uses S4 for 2x compression; fifteen keeps S15 and doubles cadence.
 */
static int fix_d1real_rates(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const int compressed = seg_read16(c, c->seg[S_DS], 0x3DA8) == 2;
    const uint16_t S = m->sim_hz == 15 ? 15 : compressed ? 4 : 8;
    frame_pacer_rate(&m->fix_real_pacer, c->icount, m->ips, weapon_epoch(m),
                     m->sim_hz == 15 ? (compressed ? 30 : 15) : 8);
    seg_write16(c, c->seg[S_DS], 0x368E, S);
    alu_sub(c, S, 15, 1, 0);
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0xD446; c->icount++;
    return 1;
}

static int fix_d1real_frame(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const unsigned hz = m->sim_hz == 15
        ? (seg_read16(c, c->seg[S_DS], 0x3DA8) == 2 ? 30 : 15) : 8;
    const uint64_t wait = frame_pacer_wait_rate(&m->fix_real_pacer, c->icount,
                                                m->ips, weapon_epoch(m), hz);
    if (wait) {
        c->icount = wait < c->stop_at ? wait : c->stop_at;
        return 1;                   /* service events without retiring INC */
    }
    const uint16_t frame = seg_read16(c, c->seg[S_DS], 0x3D8E);
    seg_write16(c, c->seg[S_DS], 0x3D8E, (uint16_t)alu_inc(c, frame, 1));
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0x435D; c->icount++;
    return 1;
}

static int fix_d1real_pause(machine_t *m)
{
    m->fix_real_pacer.next = 0;
    m->fix_real_pacer.remainder = 0;
    return 0;                       /* original pause runs unchanged */
}

/* D1PROX v2. Capture before movement without replacing an instruction.
 * Sweep relative to the player's previous/current positions when this is
 * the same live weapon on consecutive frames. A fresh launch, staged move
 * or new program starts against the current player position instead.
 */
static int fix_d1prox_start(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t ds = c->seg[S_DS];
    const int16_t slot = (int16_t)seg_read16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] - 0x1E));
    if (slot < 0 || slot >= 8) return 0;
    machine_weapon_sweep *s = &m->fix_weapon_sweep[slot];
    const uint16_t w = (uint16_t)(0x3C3A + slot * 28);
    const uint16_t life = seg_read16(c, ds, (uint16_t)(w + 14));
    const uint16_t type = seg_read16(c, ds, (uint16_t)(w + 16));
    const uint16_t frame = seg_read16(c, ds, 0x3D8E);
    const uint64_t epoch = weapon_epoch(m);
    if (!life || life > 36000 || type > 0x26) {
        s->valid = s->captured = 0;
        return 0;
    }
    uint16_t p[3], target[3];
    const uint16_t player[3] = { 0xC0D0, 0xC0DE, 0x2DF4 };
    int continuous = s->valid && s->epoch == epoch && s->ds == ds
        && (uint16_t)(s->frame + 1) == frame && s->life == life && s->type == type;
    for (int j = 0; j < 3; j++) {
        p[j] = seg_read16(c, ds, (uint16_t)(w + j * 2));
        target[j] = seg_read16(c, ds, player[j]);
        if (s->end[j] != p[j]) continuous = 0;
    }
    for (int j = 0; j < 3; j++) {
        const uint16_t old_target = continuous ? s->target[j] : target[j];
        s->a[j] = weapon_delta16(p[j], old_target);
        s->target_delta[j] = weapon_delta16(target[j], old_target);
        s->start[j] = p[j];
        s->target[j] = target[j];
    }
    s->epoch = epoch; s->ds = ds; s->frame = frame; s->life = life; s->type = type;
    s->valid = 0; s->captured = 1;
    return 0;                       /* all guest state is untouched */
}

/* A physical band calibrated to terminal-speed reach at S=9, separately
 * from movement sampling. This is an explicit balance reference, not a
 * recovered warhead constant. Guidance, lifetime/damage guards and player
 * weapons still use their original code. JA's flags and quotient survive.
 */
static int fix_d1prox_hit(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t ds = c->seg[S_DS];
    const int16_t slot = (int16_t)seg_read16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] - 0x1E));
    if (slot < 0 || slot >= 8) return 0;
    machine_weapon_sweep *s = &m->fix_weapon_sweep[slot];
    if (!s->captured || s->ds != ds || s->epoch != weapon_epoch(m)
        || s->frame != seg_read16(c, ds, 0x3D8E)) return 0;
    const uint16_t w = (uint16_t)(0x3C3A + slot * 28);
    const uint16_t life = seg_read16(c, ds, (uint16_t)(w + 14));
    int32_t b[3];
    for (int j = 0; j < 3; j++) {
        s->end[j] = seg_read16(c, ds, (uint16_t)(w + j * 2));
        b[j] = s->a[j] + weapon_delta16(s->end[j], s->start[j]) - s->target_delta[j];
    }
    s->life = life; s->valid = life && life <= 36000; s->captured = 0;
    const int terminal = (int16_t)seg_read16(c, ds, (uint16_t)(0x339E + s->type * 18)) / 64;
    if (terminal <= 0) return 0;
    const weapon_point a = { s->a[0], s->a[1], s->a[2] }, end = { b[0], b[1], b[2] };
    const int hit = weapon_sweep_hits(a, end, terminal * 8 / 9);
    c->op_cs = c->seg[S_CS];
    c->op_ip = c->ip;
    c->ip = hit ? 0x6F00 : 0x6EFD;
    c->icount++;
    return 1;
}

/* D1ACCEL. The original TEST at 7221 admits an increment on odd frames.
 * Integrate 9/2 speed units per simulated second (the S=9 reference), using
 * LCM(2,4,...,30) so every allowed S contributes an exact integer fraction.
 * Initial parity preserves the original increment pattern at S=9. State
 * belongs to the machine and resets for a new launch, program or gap.
 */
#define WEAPON_ACCEL_UNIT 720720u
static int fix_d1accel_test(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t ds = c->seg[S_DS];
    const int16_t slot = (int16_t)seg_read16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] - 0x1E));
    const int S = (int16_t)seg_read16(c, ds, 0x368E);
    if (slot < 0 || slot >= 8 || S < 1 || S > 15) return 0;
    const uint16_t w = (uint16_t)(0x3C3A + slot * 28), frame = seg_read16(c, ds, 0x3D8E);
    const uint16_t life = seg_read16(c, ds, (uint16_t)(w + 14));
    const uint16_t type = seg_read16(c, ds, (uint16_t)(w + 16));
    const uint16_t speed = seg_read16(c, ds, (uint16_t)(w + 6));
    machine_weapon_accel *s = &m->fix_weapon_accel[slot];
    if (!life || life > 36000 || type > 0x26 || (int16_t)speed < 0) {
        s->valid = 0;
        return 0;
    }
    const uint64_t epoch = weapon_epoch(m);
    if (!s->valid || s->epoch != epoch || s->ds != ds || s->type != type
        || (uint16_t)(s->frame + 1) != frame || (uint16_t)(s->life - 1) != life || s->speed != speed)
        s->phase = (frame & 1) ? WEAPON_ACCEL_UNIT / 2 : 0;
    s->phase += 9 * WEAPON_ACCEL_UNIT / (2 * S);
    s->pending = s->phase / WEAPON_ACCEL_UNIT;
    s->phase %= WEAPON_ACCEL_UNIT;
    s->epoch = epoch; s->ds = ds; s->frame = frame; s->life = life; s->type = type;
    s->speed = speed; s->valid = 1;
    alu_logic(c, s->pending != 0, 0);
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0x7226; c->icount++;
    return 1;
}

static int fix_d1accel_increment(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const int16_t slot = (int16_t)seg_read16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] - 0x1E));
    if (slot < 0 || slot >= 8) return 0;
    machine_weapon_accel *s = &m->fix_weapon_accel[slot];
    if (!s->valid || s->ds != c->seg[S_DS] || s->epoch != weapon_epoch(m)
        || s->frame != seg_read16(c, c->seg[S_DS], 0x3D8E) || !s->pending) return 0;
    uint16_t speed = seg_read16(c, c->seg[S_DS], (uint16_t)(c->r[R_BX] + 0x3C40));
    const uint16_t want = c->r[R_AX];
    while (s->pending && speed < want) { speed = (uint16_t)alu_inc(c, speed, 1); s->pending--; }
    s->pending = 0; s->speed = speed;
    seg_write16(c, c->seg[S_DS], (uint16_t)(c->r[R_BX] + 0x3C40), speed);
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0x722F; c->icount++;
    return 1;
}

/* D12. END's tally after a survived mission (0x042C-0x045E): the rating comes
 * back in AX, and ES:BX is the pilot's record, whose word at +2Eh is the best
 * rating and whose dword at +32h is the running total. 0x0443 compares the
 * best with the rating unsigned (`jae`), so a negative best (65,524 for -12)
 * is never replaced by a better one and the first negative rating always
 * replaces the initial 0; 0x0450 zero-extends the rating (`sub dx,dx`), so -12
 * adds as +65,524. The fixes compare signed and sign-extend (`cwd`). Both leave
 * every other path, and both clocks, as they were. */
static F117_TLS int d12_logged;
static int fix_d12_best(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t best = seg_read16(c, c->seg[S_ES], (uint16_t)(c->r[R_BX] + 0x2E)), rating = c->r[R_AX];
    const int keep = (int16_t)best >= (int16_t)rating;
    if (keep != (best >= rating) && !d12_logged) {
        d12_logged = 1;
        dos_log(m, "[fix D12] best %d, rating %d: %s @%llu (ES:BX %04X:%04X)\n", (int16_t)best, (int16_t)rating,
                keep ? "kept" : "replaced", (unsigned long long)c->icount, c->seg[S_ES], c->r[R_BX]);
    }
    c->op_cs = c->seg[S_CS];
    c->op_ip = c->ip;
    c->ip = keep ? 0x044D : 0x0449;
    c->icount += 2;                  /* the cmp and the jae */
    return 1;
}

static int fix_d12_total(machine_t *m)
{
    cpu_t *c = &m->cpu;
    c->r[R_DX] = (c->r[R_AX] & 0x8000) ? 0xFFFF : 0x0000;
    c->op_cs = c->seg[S_CS];
    c->op_ip = c->ip;
    c->ip = 0x0452;
    c->icount++;                     /* the one instruction it replaces */
    return 1;
}

/* D4, the program half. START's mission table (DGROUP 0A95h:11DA, 82
 * entries of 12 bytes) opens each entry with its theatre mask; entries 0-3,
 * the secret-airstrip landings and supply drops, carry 0002h, the Persian
 * Gulf alone. At START's entry, once LZEXE has unpacked it and before any
 * of its own code runs, the four become 0027h: Libya, the Gulf, North Cape
 * and the Middle East, the theatres whose world data carries airstrips.
 * START is loaded afresh after every flight, so this runs each time. The
 * original instruction then runs as it would have. */
static int fix_d4_table(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t dgroup = (uint16_t)(c->seg[S_CS] + 0x0A95);
    for (unsigned i = 0; i < 4; i++) {
        const uint32_t at = phys(dgroup, (uint16_t)(0x11DA + i * 12));
        if (mem_read8(c, at) == 0x02 && mem_read8(c, at + 1) == 0x00) mem_write8(c, at, 0x27);
    }
    return 0;
}

/* D34. VGAME 0x00F3D appends a 5-byte record (level, object, cell x,
 * cell y, type) for every distinct object destroyed or replaced, to the
 * table at DS:B79E with its count at [0x9932], and never stops: record 31
 * lands on the target camera's depth and the F7/F8 flag at B838, later ones
 * on the world lookup's result and the event log. The table has room for
 * 30. With the fix the first 30 stay where the original keeps them and the
 * rest go to an extension outside the guest, the way the Reimp's scene.c
 * does. Every place a record is reached is covered: the append (0x0F97),
 * the lookup (0x0FBD, which leaves the record's index in [0x950C]), and the
 * two that use that index, a type write (0x0F7E) and a type read
 * (0x0D5E). Each declines, so the original runs, until the table is full:
 * a fixed flight is the original's to the instruction until record 31. */
#define D34_ROOM  30
#define D34_EXTRA 4096
static F117_TLS uint8_t d34_ext[D34_EXTRA][5];
static F117_TLS int d34_n, d34_found_logged;
static F117_TLS int drawing_copy;                /* this machine is a copy that only draws a picture */
const uint8_t (*fixes_scene_records(int *n))[5] { *n = d34_n; return (const uint8_t (*)[5])d34_ext; }

static uint16_t ds_read16(cpu_t *c, uint16_t off) { return seg_read16(c, c->seg[S_DS], off); }
static void ds_write16(cpu_t *c, uint16_t off, uint16_t v)
{
    mem_write8(c, phys(c->seg[S_DS], off), (uint8_t)v);
    mem_write8(c, phys(c->seg[S_DS], (uint16_t)(off + 1)), (uint8_t)(v >> 8));
}

/* VGAME's entry: each flight starts with an empty extension. */
static int fix_d34_start(machine_t *m)
{
    (void)m;
    d34_n = 0;
    d34_found_logged = 0;
    return 0;
}

/* 0x0F97: the append, reached when the lookup found no record. */
static int fix_d34_append(machine_t *m)
{
    cpu_t *c = &m->cpu;
    if (ds_read16(c, 0x9932) < D34_ROOM) return 0;
    const uint16_t src = (uint16_t)(seg_read16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] + 4)) + 0x0E);
    if (d34_n < D34_EXTRA) {
        for (int k = 0; k < 5; k++) d34_ext[d34_n][k] = mem_read8(c, phys(c->seg[S_DS], (uint16_t)(src + k)));
        d34_n++;
        dos_log(m, "[fix D34] destroyed-object record %d kept past the table @%llu\n",
                D34_ROOM + d34_n, (unsigned long long)c->icount);
    }
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0x0FB1;
    c->icount += 10;                 /* the append's own instructions */
    return 1;
}

/* 0x0FBD: lookup(level, object, x, y), newest record first. AL is the
 * record's type, AH the high byte of the table count less one (always 0
 * here: the leak Q3 needs 256 records in the table, which the fix never
 * lets it hold), [0x950C] the index or -1, BX the last index times 5. */
static int fix_d34_lookup(machine_t *m)
{
    cpu_t *c = &m->cpu;
    if (!d34_n) return 0;
    const uint16_t ss = c->seg[S_SS], sp = c->r[R_SP];
    uint8_t key[4];
    for (int k = 0; k < 4; k++) key[k] = (uint8_t)seg_read16(c, ss, (uint16_t)(sp + 2 + 2 * k));
    const int in_table = ds_read16(c, 0x9932);
    int found = -1, scanned = 0;
    uint8_t type = 0;
    for (int i = D34_ROOM + d34_n - 1; i >= 0 && found < 0; i--) {
        if (i < D34_ROOM && i >= in_table) continue;
        uint8_t rec[5];
        for (int k = 0; k < 5; k++)
            rec[k] = i < D34_ROOM ? mem_read8(c, phys(c->seg[S_DS], (uint16_t)(0xB79E + i * 5 + k)))
                                  : d34_ext[i - D34_ROOM][k];
        scanned++;
        c->r[R_BX] = (uint16_t)(i * 5);
        if (!memcmp(rec, key, 4)) { found = i; type = rec[4]; }
    }
    if (found >= D34_ROOM && !d34_found_logged) {
        d34_found_logged = 1;
        dos_log(m, "[fix D34] lookup found record %d past the table @%llu\n",
                found + 1, (unsigned long long)c->icount);
    }
    ds_write16(c, 0x950C, (uint16_t)found);
    c->r[R_AX] = (uint16_t)((uint16_t)((in_table - 1) & 0xFF00) | type);
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = seg_read16(c, ss, sp);   /* near ret */
    c->r[R_SP] = (uint16_t)(sp + 2);
    c->icount += 8u + 9u * (unsigned)scanned;
    return 1;
}

/* 0x0F7E: imul bx, [0x950C], 5 / mov [bx+B7A2], al - a found record's
 * type rewritten; past the table, in the extension. */
static int fix_d34_set_type(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const int16_t i = (int16_t)ds_read16(c, 0x950C);
    if (i < D34_ROOM) return 0;
    if (i - D34_ROOM < d34_n) d34_ext[i - D34_ROOM][4] = (uint8_t)c->r[R_AX];
    c->r[R_BX] = (uint16_t)(i * 5);
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0x0F87;
    c->icount += 2;
    return 1;
}

/* 0x0D5E: imul bx, [0x950C], 5 / mov al, [bx+B7A2] - the same, read. */
static int fix_d34_get_type(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const int16_t i = (int16_t)ds_read16(c, 0x950C);
    if (i < D34_ROOM) return 0;
    const uint8_t type = i - D34_ROOM < d34_n ? d34_ext[i - D34_ROOM][4] : 0;
    c->r[R_AX] = (uint16_t)((c->r[R_AX] & 0xFF00) | type);
    c->r[R_BX] = (uint16_t)(i * 5);
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0x0D67;
    c->icount += 2;
    return 1;
}

/* D2. ASOUND.117 0x2552 speaks a word on the AdLib: 0x1DBA silences the
 * music voices and spins until the timer's sequencer has cleared them,
 * 0x2577 programs channel 0 and masks the timer interrupt, 0x2661 writes
 * one carrier level per sample, timed on PIT counter 2 (mode 2, divisor
 * 150), and 0x2593 keys off and unmasks. The game stops for the whole word
 * and the spin can deadlock. The fix plays the same OPL writes - the same
 * setup, levels and timing - from the machine's own schedule and returns at
 * once: nothing waits and the timer keeps running, so the game and music
 * go on while the word plays on channel 0 (the music's own channel-0 writes
 * are held off meanwhile; afterwards the channel is restored from the
 * driver's register shadow at DS:1A06). The Sound Blaster arms ([17F2] 1
 * or 2) are left as they are.
 *
 * BX is a CS-relative list of (end, start, segment) runs ended by a zero
 * word; a run's bytes are at (segment + [17E2]):start..end-1, and each
 * byte's level is CS:[18h + byte / 4]. Segment 0x01B6 is the code's place
 * in the image, DS the image's start. */
static int fix_d2_speech(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t cs = c->seg[S_CS], ds = (uint16_t)(cs - 0x01B6);
    if (seg_read16(c, ds, 0x17F2) != 0) return 0;          /* not the AdLib arm */
    const uint64_t ips = m->ips;
    const uint64_t pit = 1193182ull;
    uint64_t at = c->icount;
    const uint64_t busy = machine_opl_scheduled_until(m);
    if (busy > at) at = busy;                               /* after a word still playing */
    static const uint8_t setup[][2] = {
        { 0x20, 0x23 }, { 0x23, 0x28 }, { 0x40, 0x3F }, { 0x43, 0x3F }, { 0x60, 0xAF },
        { 0x63, 0xAF }, { 0x80, 0x0D }, { 0x83, 0x0F }, { 0xC0, 0x05 }, { 0xE0, 0x00 },
        { 0xE3, 0x02 }, { 0xB0, 0x01 }, { 0xA0, 0x8F }, { 0xB0, 0x2E },
    };
    int ok = 1;
    for (unsigned i = 0; i < sizeof setup / sizeof setup[0]; i++)
        ok &= machine_opl_schedule(m, at, setup[i][0], setup[i][1], 0);
    at += 0x988 * ips / pit;                                /* 0x2649's counter-0 wait */
    ok &= machine_opl_schedule(m, at, 0xA0, 0x00, 0);
    ok &= machine_opl_schedule(m, at, 0xB0, 0x20, 0);
    const uint16_t base = seg_read16(c, ds, 0x17E2);
    uint64_t n = 0;
    for (uint16_t bx = c->r[R_BX];; bx = (uint16_t)(bx + 6)) {
        const uint16_t end = seg_read16(c, cs, bx);
        if (!end) break;
        const uint16_t start = seg_read16(c, cs, (uint16_t)(bx + 2));
        const uint16_t seg = (uint16_t)(seg_read16(c, cs, (uint16_t)(bx + 4)) + base);
        for (uint16_t si = start; si != end; si++) {
            const uint8_t sample = mem_read8(c, phys(seg, si));
            const uint8_t level = mem_read8(c, phys(cs, (uint16_t)(0x18 + (sample >> 2))));
            n++;
            ok &= machine_opl_schedule_src(m, at + n * 150u * ips / pit, 0x43, level, sample);   /* the byte rides along for the host's mix (R118) */
        }
    }
    at += (n + 1) * 150u * ips / pit;
    ok &= machine_opl_schedule(m, at, 0xB0, 0x00, 0);       /* 0x2593's key-off */
    /* Channel 0 as the music left it in the driver's shadow, key last. */
    static const uint8_t restore[] = { 0x20, 0x23, 0x40, 0x43, 0x60, 0x63, 0x80, 0x83,
                                       0xE0, 0xE3, 0xC0, 0xA0, 0xB0 };
    for (unsigned i = 0; i < sizeof restore; i++)
        ok &= machine_opl_schedule(m, at, restore[i], 0, phys(ds, (uint16_t)(0x1A06 + restore[i])));
    if (!ok) return 0;                                      /* no memory: speak as the original */
    dos_log(m, "[fix D2] word of %llu samples scheduled @%llu\n",
            (unsigned long long)n, (unsigned long long)c->icount);
    c->op_cs = cs; c->op_ip = c->ip;
    c->ip = seg_read16(c, c->seg[S_SS], c->r[R_SP]);       /* near ret */
    c->r[R_SP] = (uint16_t)(c->r[R_SP] + 2);
    c->icount += 4;
    return 1;
}

/* D1. VGAME's frame-rate controller (0x441D-0x44A9, the tail of 0x3ADA)
 * measures the frame rate every 4S frames and sets S = [0x368E], the
 * divisor of every per-second rate, to it. The original frame loop waits,
 * and the speed study did not reproduce the claimed 15-to-3 oscillation.
 * This optional limiter preserves the parked GOG baseline on faster CPUs:
 * at 0x441D, which every frame passes once, a frame that arrives before its
 * slot waits there (time passes, interrupts are serviced, as in a HLT
 * loop), capping faster CPUs at the parked baseline of 11.6 frames a
 * second, measured on boot_to_flight at 9 MIPS, where S settles at 9.
 * Airborne scenes can run faster at that same CPU speed. The controller
 * is untouched: at this cap S settles at 9 and the mission clock runs
 * about 1.2882 times real time, rather than at real time. Pinning S without
 * pacing ran the world three times too fast at 40 MIPS. There the fix gives S 9,
 * 11.6 frames a second and GOG's mission clock to the tick over 160 s of
 * flight. At GOG's speed and below it never waits: the machine runs as the
 * original, hash for hash. */
#define D1_FPS_X10 116
#define D1_GOG_IPS 9000000u          /* GOG DOSBox's cycles=9000, the default */
static F117_TLS uint64_t d1_next;             /* clock at which the next frame may start */
static F117_TLS int d1_logged;
static int fix_on(const char *id);
static int fix_d1_pace(machine_t *m)
{
    /* D1REAL owns the cadence; the independent older cap would prevent
     * fifteen/thirty updates. Preserve legacy eight-step recordings. */
    if (m->sim_hz == 15 && fix_on("D1REAL")) return 0;
    cpu_t *c = &m->cpu;
    const uint64_t period = m->ips * 10 / D1_FPS_X10, now = c->icount;
    /* GOG's own speed and slower: holding its faster frames would change
     * the play the default machine gives. */
    if (m->ips <= D1_GOG_IPS) return 0;
    if (d1_next > now + period) d1_next = 0;           /* a new machine */
    if (now >= d1_next) {
        /* This frame's slot has come: the next one is a period later, or a
         * period from now after a slow frame, so time is never banked. */
        d1_next = d1_next && now < d1_next + period ? d1_next + period : now + period;
        return 0;                                      /* run the original */
    }
    if (!d1_logged) {
        d1_logged = 1;
        dos_log(m, "[fix D1] frames paced at %d.%d a second @%llu\n", D1_FPS_X10 / 10, D1_FPS_X10 % 10,(unsigned long long)now);
    }
    c->icount = d1_next < c->stop_at ? d1_next : c->stop_at;   /* wait at 0x441D */
    return 1;
}

/* D3. SETUP's sound question reads a key through MISC.EXE's DOS read (INT 21h
 * AH=01h, which leaves AH 1) and quits to DOS when the word is 100h
 * (0x042D-0x0437): the 0 an extended key reads as first. With NumLock off a
 * keypad digit is an extended key - keypad 1 is End, 4F00h - so it ends the
 * game where the main-row digit selects a driver. The fix takes a keypad
 * key's scan code, which CON holds for the next read, and stores the word
 * the main-row digit reads as (0131h for 1); the original compare then runs
 * on it. Any other extended key still quits. */
static const uint8_t D3_KEYPAD[0x53] = {
    [0x47] = '7', [0x48] = '8', [0x49] = '9', [0x4B] = '4', [0x4D] = '6',
    [0x4F] = '1', [0x50] = '2', [0x51] = '3', [0x52] = '0' };
static F117_TLS int d3_logged;
static int fix_d3_keypad(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t at = (uint16_t)(c->r[R_BP] - 0x46);
    const uint8_t scan = m->con_cache;
    if (seg_read16(c, c->seg[S_SS], at) != 0x100 || scan >= sizeof D3_KEYPAD || !D3_KEYPAD[scan]) return 0;
    m->con_cache = 0;
    seg_write16(c, c->seg[S_SS], at, (uint16_t)(0x100 | D3_KEYPAD[scan]));
    if (!d3_logged) {
        d3_logged = 1;
        dos_log(m, "[fix D3] keypad scan %02X read as '%c' @%llu\n", scan, D3_KEYPAD[scan], (unsigned long long)c->icount);
    }
    return 0;                        /* the original compare, on the digit */
}

/* QUIZ. START's aircraft-identification quiz (the copy protection). The GOG and Steam START.EXE has the call at 001D patched to three
 * NOPs (`74 03 90 90 90`, retail `74 03 E8 E3 06`), so the quiz code (0583 and its helpers) never runs. This option
 * restores the call: at 001D, reached when the `je` at 001B is not taken, the return address 0020 is pushed and the
 * quiz routine at 0703 runs (it draws the silhouette screen, reads the answer, stores 1 or 0 in the pilot record's
 * word at +22h and shows the verdict). The three NOPs' clocks are replaced by the call's one. An option, not a repair:
 * off unless named, and `all` never switches it on. */
static int fix_quiz(machine_t *m)
{
    cpu_t *c = &m->cpu;
    cpu_push16(c, 0x0020);
    c->ip = 0x0703;
    c->icount += 1;                  /* the CALL */
    return 1;
}

/* Q7. The zoomed frustum leaves its vertical limit in SI and signed z in
 * DI. The shared range tail expects |x| and |z|, as the cockpit arm supplies.
 * Restore those inputs before the original five instructions compute |y|.
 * Returning zero keeps their flags, clocks and event boundaries intact. */
static int fix_q7_range(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const int32_t x = (int16_t)seg_read16(c, c->seg[S_DS], 0x498A);
    const int32_t z = (int16_t)c->r[R_DI];
    c->r[R_SI] = (uint16_t)(x < 0 ? -x : x);
    c->r[R_DI] = (uint16_t)(z < 0 ? -z : z);
    return 0;
}

/* Q12. The display pass calls the ground-impact eligibility test (0x792E)
 * with nothing pushed, so the callee reads whatever word is on top of the
 * stack for the unit hit; its other caller pushes the unit. Push [bp-0Ah]
 * (the unit hit) under the call and return to 0xA154, inside the CALL's own
 * operand and so never an instruction start, where the second hook drops the
 * argument and resumes at the original return address. The extra word lives
 * in the guest stack, so a stop anywhere in the callee leaves a consistent
 * machine. A unit equal to the stale word changes nothing and declines. */
static int fix_q12_call(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t unit = seg_read16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] - 0x0A));
    if (unit == seg_read16(c, c->seg[S_SS], c->r[R_SP])) return 0;
    cpu_push16(c, unit);
    cpu_push16(c, 0xA154);
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0x792E;
    c->icount++;                     /* the CALL; the pushed argument is free */
    return 1;
}
static int fix_q12_return(machine_t *m)
{
    cpu_t *c = &m->cpu;
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->r[R_SP] = (uint16_t)(c->r[R_SP] + 2);
    c->ip = 0xA156;
    c->icount++;                     /* the POP that drops the argument */
    return 1;
}

/* Q14. The overdue branch copies "Time expired" into the shared buffer
 * 0x98A6, but that buffer was already copied into the local line at
 * [bp-18h] that the panel displays, so the text never shows. Copy it into
 * the local line instead: the PUSH of the buffer's address at 0x969C
 * becomes a push of BP-18h. */
static int fix_q14_overdue(machine_t *m)
{
    cpu_t *c = &m->cpu;
    cpu_push16(c, (uint16_t)(c->r[R_BP] - 0x18));
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0x969F;
    c->icount++;
    return 1;
}

/* Q15. ASOUND.117's noise take-over for generator B (IP 0x0F8B, image
 * 0x2AEB) tests generator A's count [19DCh] where the A arm at 0x0EF6 tests
 * it and B's own is [19FCh]. Read B's count: AL = [19FCh], and the original
 * AND/JE that follow decide on it. */
static int fix_q15_noise_b(machine_t *m)
{
    cpu_t *c = &m->cpu;
    set_r8(c, R_AL, mem_read8(c, phys(c->seg[S_DS], 0x19FC)));
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0x0F8E;
    c->icount++;
    return 1;
}

/* Q16. RSOUND.117's volume (0x0348) and pan (0x039D) modulators add a signed
 * step to a byte with no bound; past 7Fh the MT-32 reads the byte as a status
 * byte. Each three-instruction run (load step, add to the field, reload the
 * field) becomes one saturating update, clamped to 0..7Fh, never masked, and
 * the original `sub ah, ah` that follows rebuilds the flags. */
static int q16_modulate(machine_t *m, uint16_t step, uint16_t field, uint16_t next)
{
    cpu_t *c = &m->cpu;
    const uint16_t ds = c->seg[S_DS];
    const uint16_t bx = c->r[R_BX];
    const int v = (int)mem_read8(c, phys(ds, (uint16_t)(bx + field)))
                + (int)(int8_t)mem_read8(c, phys(ds, (uint16_t)(bx + step)));
    const uint8_t out = (uint8_t)(v < 0 ? 0 : v > 0x7F ? 0x7F : v);
    mem_write8(c, phys(ds, (uint16_t)(bx + field)), out);
    set_r8(c, R_AL, out);
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = next;
    c->icount += 3;
    return 1;
}
static int fix_q16_volume(machine_t *m) { return q16_modulate(m, 2, 0x0C, 0x0351); }
static int fix_q16_pan(machine_t *m) { return q16_modulate(m, 3, 0x0E, 0x03A6); }

/* D104. The PC speaker's engine request (17h, cs:06D4) is called with the id at [BP+6] and the airspeed in knots at [BP+8], as in the
 * other two drivers, but stores [BP+6]: the engine speed word [0250] is always 23, so the note ignores the airspeed and does not stop
 * at a standstill. The whole routine (clamp to 700, store, near return), with the right word and the original's instruction count. */
static int fix_d104_engine_speed(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t speed = seg_read16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] + 8));
    const int below = (int16_t)speed < 0x02BC;
    alu_op(c, 7, speed, 0x02BC, 1);
    c->r[R_AX] = below ? speed : 0x02BC;
    seg_write16(c, c->seg[S_DS], 0x0250, c->r[R_AX]);
    c->op_cs = c->seg[S_CS]; c->op_ip = 0x06E2;
    c->ip = cpu_pop16(c);
    c->icount += below ? 5 : 6;
    return 1;
}

/* Q17. The pitch ladder's label index [2C2Ch] has no bound: it runs from 2
 * (pitch -90) to 20 (+90) in the 23-entry label table at 2C30h, and a steeper
 * attitude reads index -1 (the index word itself, whose FFh becomes a label
 * colour of 7Fh for the rest of the flight) or 23 (the output slot). Outside
 * the table the fix mirrors about the vertical (4 - i below, 40 - i above), as
 * the Amiga port does, clamped to 0..22, and loads DI as the original's mov
 * and two shl do (0x08FB, left side; 0x095C, right side). */
static int q17_label(machine_t *m, uint16_t next)
{
    cpu_t *c = &m->cpu;
    const int idx = (int16_t)seg_read16(c, c->seg[S_DS], 0x2C2C);
    if (idx >= 0 && idx <= 22) return 0;
    int mirrored = idx < 0 ? 4 - idx : 40 - idx;
    if (mirrored < 0) mirrored = 0;
    if (mirrored > 22) mirrored = 22;
    c->r[R_DI] = (uint16_t)(mirrored * 4);
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = next;
    c->icount += 3;
    return 1;
}
static int fix_q17_left(machine_t *m) { return q17_label(m, 0x0903); }
static int fix_q17_right(machine_t *m) { return q17_label(m, 0x0964); }

/* Q18. START's date loop (0x02613) walks months with no bound: a month past
 * 12 reads the day count at 8C2h + month beyond the 12-entry table, where the
 * 13th byte is 80 (the "P" of the text that follows). A long campaign
 * therefore stays in "month 13" and prints January 32..59. The wrap that
 * the code applies once after the loop belongs before each table read: past
 * month 12, take 12 off and count the year. The month is read unsigned, as
 * the original's own test after the loop does. The original loop head then
 * runs, and the test after it (0x02621) can no longer find a month past 12. */
static int fix_q18_month_wrap(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t ss = c->seg[S_SS];
    const uint16_t month = seg_read16(c, ss, (uint16_t)(c->r[R_BP] - 4));
    if (month <= 12) return 0;
    seg_write16(c, ss, (uint16_t)(c->r[R_BP] - 4), (uint16_t)(month - 12));
    seg_write16(c, ss, (uint16_t)(c->r[R_BP] - 2), (uint16_t)(seg_read16(c, ss, (uint16_t)(c->r[R_BP] - 2)) + 1));
    return 0;
}

/* Q19. START's Enemy Troops overlay (0x01AB6) scans a 16 by 16 grid with the
 * loop counters [bp-6] (column) and [bp-4] (row), and after each troop cell
 * stores the sprite's pixel x and y into those same counters (0x01AF7,
 * 0x01B09), so the scan resumes from a screen coordinate: a theatre's 4-17
 * troop cells show 1-4 markers. Each hook skips its store (the MOV is three
 * bytes, one instruction); the pixel position was already pushed from AX. */
static int fix_q19_skip(machine_t *m, uint16_t next)
{
    cpu_t *c = &m->cpu;
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = next;
    c->icount++;
    return 1;
}
static int fix_q19_column(machine_t *m) { return fix_q19_skip(m, 0x1AFA); }
static int fix_q19_row(machine_t *m) { return fix_q19_skip(m, 0x1B0C); }

/* Q20. In the briefing key loop a click on a map site redraws the page and
 * then draws the site's popup itself (0x011D1, CALL 0x1C2F). The hover hook
 * (0x011DB) remembers the item it last drew in [D096h]; when the cursor moved
 * onto the site in the same poll that took the click, the hook still holds the
 * old item, so it draws and saves the popup again on its next pass and the
 * popup stays on the map until the next redraw. When the remembered item is
 * not a site ([D096h] <= 8) the hook will draw the popup, so the click leaves
 * the CALL out; its pushed argument stays where the original's CALL leaves it
 * (nothing pops it on either path). */
static int fix_q20_popup(machine_t *m)
{
    cpu_t *c = &m->cpu;
    if (mem_read8(c, phys(c->seg[S_DS], 0xD096)) > 8) return 0;
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0x11D4;
    c->icount++;                     /* the CALL */
    return 1;
}

/* Q13a. The detection routine (0x5582) leaves at 0x5594 without writing its
 * two outputs when the unit has no sensor (sensor word 0 or -1), so the
 * caller's bearing and range locals hold stale stack: usually a value that
 * fails every test, but a small one can announce "Visual ID" or launch. A
 * sensorless unit cannot detect: report it as far away (range 7FFFh, bearing
 * 0) before the original `sub ax, ax` returns strength 0, which makes the
 * range tests refuse as they do in the common case. */
static int fix_q13a_sensorless(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t ss = c->seg[S_SS], ds = c->seg[S_DS];
    const uint16_t bearing = seg_read16(c, ss, (uint16_t)(c->r[R_BP] + 0x0C));
    const uint16_t range = seg_read16(c, ss, (uint16_t)(c->r[R_BP] + 0x0E));
    seg_write16(c, ds, bearing, 0);
    seg_write16(c, ds, range, 0x7FFF);
    return 0;
}

/* Q21. With the free-fall bomb (weapon 1Eh) the display pass works out where
 * the bomb would land (0xAD89-0xADD5, into [bp-2Eh]/[bp-30h]), draws the
 * impact marker (0xADD8-0xAE40), and later gets the steering bracket's
 * half-width [DEBE] from that impact point (0xAE9F-0xAEDB). Banked 45 degrees
 * or more (|[2DF2]| >= 2000h, compared signed at 0xAD81) it skips both the
 * marker and the calculation, so the width comes from stale stack. The
 * calculation uses height, pitch and heading, never the bank, so it is right
 * at any bank: run it always, and leave out only the marker the original hides
 * in a steep bank. (Until 22 December 2026 this fix kept [DEBE] as it was, which is the
 * target's depth from 0xAE8A and not the previous width.) */
static int fix_q21_impact(machine_t *m)          /* 0xAD81: cmp ax,2000h; ax = |bank| */
{
    cpu_t *c = &m->cpu;
    if ((int16_t)c->r[R_AX] < 0x2000) return 0;
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0xAD89;
    c->icount++;
    return 1;
}
static int fix_q21_no_marker(machine_t *m)       /* 0xADD8: the impact point is stored, its projection not begun */
{
    cpu_t *c = &m->cpu;
    const int16_t bank = (int16_t)seg_read16(c, c->seg[S_DS], 0x2DF2);
    if ((int16_t)(bank < 0 ? -bank : bank) < 0x2000) return 0;
    c->r[R_SP] = (uint16_t)(c->r[R_SP] + 2);     /* the projection's first argument, pushed at 0xADC1 */
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0xAE43;
    c->icount++;
    return 1;
}

/* D105. The parked jets the game puts beside a field's runway end (VGAME
 * 0x03F3B, in the per-frame world update: the field's position plus 0Ah map
 * units east and ((field + slot) & 3) * 10h north, on the ground, marked busy so
 * the approach traffic never takes them) land wherever that offset falls. At
 * Sigonella the nearer of the two stands nose-first inside the control
 * tower's base (owner, 17 Dec 2026). The fix moves a jet parked on such a spot
 * clear of the building, in the game's own state (map cell +2/+4 and fine
 * position +8 to +0Eh of the unit, as the parking code derives it: cell << 5),
 * so its drawing, shadow and target position move together. The
 * hook is the world update's entry (0x03ADA), every frame: parking runs later
 * in that routine, so a jet re-parked when the nearest field changes is moved
 * on the next frame. Only a unit on the ground, marked parked (+18h bit 1),
 * exactly on a listed spot, is moved; moved, it is off the spot. */
/* Conservative horizontal clearances subtract a 61-unit radius around the
 * parked jet from the distance to the nearest building's bounding box.
 * Three or four cells east clears the tower bases and the long building.
 * Shelters (Kuwait, Middle East, Persian Gulf): every listed spot lies on a
 * shelter's open end, two cells west of its centre line, so a jet there has a
 * wing through the side wall at most of the headings the game rolls. Those
 * jets move two cells east onto the centre line and face out of the shelter
 * (heading 0, one of the headings the game itself rolls): front half out,
 * back half inside, no part in a wall, at least 42 scene units of room each
 * side at the ground (90 in Kuwait). heading -1 keeps the game's roll. */
static const struct { uint16_t x, y; int16_t dx, dy; int32_t heading; } D105_SPOTS[] = {
    /* Central Europe, at least 51 scene units clear */
    { 0x0F4A, 0x12E0, 3, 0, -1 },
    { 0x0F4A, 0x22E0, 3, 0, -1 },
    { 0x0D4A, 0x52E0, 3, 0, -1 },
    { 0x0D4A, 0x5AE0, 3, 0, -1 },
    { 0x0D4A, 0x72E0, 3, 0, -1 },
    /* Kuwait shelters */
    { 0x0D4A, 0x7560, 2, 0, 0 },
    { 0x254A, 0x7560, 2, 0, 0 },
    { 0x654A, 0x7160, 2, 0, 0 },
    { 0x774A, 0x4F60, 2, 0, 0 },
    /* Libya, at least 83 scene units clear */
    { 0x784A, 0x1E60, 4, 0, -1 },
    { 0x204A, 0x1060, 4, 0, -1 },
    /* Middle East shelters */
    { 0x2F4A, 0x6760, 2, 0, 0 },
    { 0x3D4A, 0x7560, 2, 0, 0 },
    { 0x754A, 0x7560, 2, 0, 0 },
    /* Persian Gulf shelters */
    { 0x0CCA, 0x42E0, 2, 0, 0 },
    { 0x24CA, 0x62E0, 2, 0, 0 },
    { 0x2B4A, 0x5E60, 2, 0, 0 },
    { 0x0B4A, 0x2E60, 2, 0, 0 },
    { 0x68CA, 0x5CE0, 2, 0, 0 },
    { 0x574A, 0x7460, 2, 0, 0 },
    { 0x7CCA, 0x7AE0, 2, 0, 0 },
};
static int fix_d105_spots(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t ds = c->seg[S_DS];
    const uint16_t n = seg_read16(c, ds, 0xDEFC);
    /* tuning only: F117_D105_TRY=X:Y:DX:DY (hex cells, decimal shift) replaces the table; F117_D105_HEADING=H sets every parked jet's heading */
    static int tinit; static int try_on, heading_on; static unsigned tx, ty; static int tdx, tdy; static unsigned th;
    if (!tinit) {
        tinit = 1;
        const char *e = getenv("F117_D105_TRY"); if (e && sscanf(e, "%x:%x:%d:%d", &tx, &ty, &tdx, &tdy) == 4) try_on = 1;
        const char *h = getenv("F117_D105_HEADING"); if (h && sscanf(h, "%x", &th) == 1) heading_on = 1;
    }
    for (uint16_t u = 0; u < n && u < 64; u++) {
        const uint16_t at = (uint16_t)(0xC16A + 0x24 * u);
        if (!(seg_read16(c, ds, (uint16_t)(at + 0x18)) & 2) || seg_read16(c, ds, (uint16_t)(at + 6))) continue;
        const uint16_t x = seg_read16(c, ds, (uint16_t)(at + 2)), y = seg_read16(c, ds, (uint16_t)(at + 4));
        {   static int dlog = -1; static uint16_t seen[64][2];      /* F117_D105_LOG=1 (diagnostic): each parked unit's cell as it changes */
            if (dlog < 0) dlog = getenv("F117_D105_LOG") != NULL;
            if (dlog && (seen[u][0] != x || seen[u][1] != y)) { seen[u][0] = x; seen[u][1] = y; fprintf(stderr, "[d105] clock %llu unit %u parked at %04X %04X heading %04X model %u\n", (unsigned long long)c->icount, u, x, y, seg_read16(c, ds, (uint16_t)(at + 0x10)), seg_read16(c, ds, (uint16_t)(at + 0x16))); }
        }
        if (heading_on) seg_write16(c, ds, (uint16_t)(at + 0x10), (uint16_t)th);
        for (unsigned s = 0; s < (try_on ? 1u : sizeof D105_SPOTS / sizeof D105_SPOTS[0]); s++) {
            const unsigned sx = try_on ? tx : D105_SPOTS[s].x, sy = try_on ? ty : D105_SPOTS[s].y;
            const int dx = try_on ? tdx : D105_SPOTS[s].dx, dy = try_on ? tdy : D105_SPOTS[s].dy;
            if (x != sx || y != sy) continue;
            const uint16_t nx = (uint16_t)(x + dx), ny = (uint16_t)(y + dy);
            const uint32_t fx = (uint32_t)nx << 5, fy = (uint32_t)ny << 5;
            seg_write16(c, ds, (uint16_t)(at + 2), nx);
            seg_write16(c, ds, (uint16_t)(at + 4), ny);
            seg_write16(c, ds, (uint16_t)(at + 8), (uint16_t)fx);
            seg_write16(c, ds, (uint16_t)(at + 0x0A), (uint16_t)(fx >> 16));
            seg_write16(c, ds, (uint16_t)(at + 0x0C), (uint16_t)fy);
            seg_write16(c, ds, (uint16_t)(at + 0x0E), (uint16_t)(fy >> 16));
            if (!try_on && D105_SPOTS[s].heading >= 0) seg_write16(c, ds, (uint16_t)(at + 0x10), (uint16_t)D105_SPOTS[s].heading);
            break;
        }
    }
    return 0;
}

/* D106. The aircraft loop (VGAME 0x9C07-0x9CA5) gives every aircraft below
 * 999 a flat shadow, model 4, drawn at the ground's height ([bp-1Ch]: 0, or
 * 128 over a carrier's field), and then draws the aircraft model itself 16
 * lower than its altitude (0x9CD4, unless a second view is in use, [C0A6]
 * bit 7). An aircraft on the ground (altitude 0, or 128 on a deck) is drawn
 * with its base 16 under the shadow, so the shadow's plane cuts through it
 * just above the wings and, seen from above, shows as a second outline over
 * the jet (owner, 18 Dec 2026). The model carries its own flat outline
 * underneath, the shadow that looks right. The original already leaves model
 * 4 out while the eye is at 128 (0x9C68). The fix leaves it out too while the
 * aircraft is drawn below the shadow's plane. The hook is the model drawing
 * routine's entry (0xBB0D), a call target every engine and the render copies
 * dispatch through: it acts only on the call from the shadow site (return
 * address 0x9CA8, model 4), reads the unit from the loop's frame ([bp-22h];
 * BB0D has not yet pushed BP) and the shadow's height from the call's
 * arguments, and returns to the caller, which drops the arguments as after
 * the drawing. Only drawing changes. */
static int fix_d106_ground_shadow(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t ss = c->seg[S_SS], ds = c->seg[S_DS], sp = c->r[R_SP];
    if (seg_read16(c, ss, sp) != 0x9CA8 || seg_read16(c, ss, (uint16_t)(sp + 2)) != 4) return 0;
    const uint16_t unit = seg_read16(c, ss, (uint16_t)(c->r[R_BP] - 0x22));
    const int16_t shadow = (int16_t)seg_read16(c, ss, (uint16_t)(sp + 0x0C));
    int drawn = (int16_t)seg_read16(c, ds, (uint16_t)(0xC170 + 0x24 * unit));
    if (!(mem_read8(c, phys(ds, 0xC0A6)) & 0x80)) drawn -= 16;
    { static int dbg = -1; if (dbg < 0) dbg = getenv("F117_D106_LOG") != NULL;   /* F117_D106_LOG=1 (diagnostic): each test, its heights and the eye */
      if (dbg) fprintf(stderr, "[d106] clock %llu unit %u alt %d shadow %d c0a6 %02X eye %d drawn %d\n", (unsigned long long)c->icount, unit, (int16_t)seg_read16(c, ds, (uint16_t)(0xC170 + 0x24 * unit)), shadow, mem_read8(c, phys(ds, 0xC0A6)), (int16_t)seg_read16(c, ds, 0x2DF4), drawn); }
    if (drawn >= shadow) return 0;
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = cpu_pop16(c);
    c->icount++;
    return 1;
}

/* Q22. START's armoury shortage (0x00E23) draws random entries r of the
 * 16-byte table at 01C4h until rnd(5) of them are marked; refusing entry r
 * is meant to need its substitute weapon (the table's byte) still available.
 * It tests the substitute's flag (0x00E6B) but never r's own flag, so a draw
 * of an entry already refused counts again without refusing anything new: in
 * 13.8% of sessions fewer weapons are greyed out than were drawn. Chosen
 * behaviour (owner, 25 October 2026): add the missing self-check at 0x00E71,
 * the store: an entry already marked is drawn again without counting. This
 * changes how many random numbers a session draws, and so the missions
 * generated after it. */
static int fix_q22_self_check(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t entry = seg_read16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] - 6));
    if (!mem_read8(c, phys(c->seg[S_DS], (uint16_t)(entry + 0xD878)))) return 0;
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0x0E7C;
    c->icount++;
    return 1;
}

/* Q4. The joystick axis scaling (1058:0D09, linear 0x11289) divides by the calibrated span of
 * the side the stick is on, [si+2CBAh] below the centre (1058:0D3C) and
 * [si+2CC2h] above it (1058:0D67), with no test. The calibration never stores
 * a zero span, so only a corrupt settings block reaches it, and the divide
 * error then ends the game. A zero span carries no information: take the
 * quotient as 0, which the code after the DIV turns into the centre
 * position of its side (7Fh below, 80h above). */
static int q4_span(machine_t *m, uint16_t span_at, uint16_t next)
{
    cpu_t *c = &m->cpu;
    if (seg_read16(c, c->seg[S_DS], (uint16_t)(c->r[R_SI] + span_at)) != 0) return 0;
    c->r[R_AX] = 0;
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = next;
    c->icount++;
    return 1;
}
static int fix_q4_low(machine_t *m) { return q4_span(m, 0x2CBA, 0x0D40); }
static int fix_q4_high(machine_t *m) { return q4_span(m, 0x2CC2, 0x0D6B); }

/* Q13b. The written orders choose the name printed for the landing base
 * (0x022E7-0x02326): they test whether a base record's first word is zero,
 * then read that word from the landing base's record ([E074h]) - but the
 * test (0x022E7) looks at the departure base's record ([E062h]). A world
 * whose landing record has a zero first word therefore prints name 0 where
 * the byte at +0Eh was meant; one whose departure record is zero skips a
 * name the landing record has. The test now loads the landing base, as the
 * Amiga port does. */
static int fix_q13b_landing_record(machine_t *m)
{
    cpu_t *c = &m->cpu;
    c->r[R_BX] = seg_read16(c, c->seg[S_DS], 0xE074);
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0x22EB;
    c->icount++;
    return 1;
}

/* D18. The objective sentences (0x02651 onward) take the target's name from
 * the name table by the first word of its record, and when that word is zero
 * (an airbase with no name) keep a NULL pointer in [bp-4] (0x0267B). The
 * sentence builders pass it to sprintf's %s (0x026B0, 0x0279E, 0x027CE,
 * 0x027E7), which prints "(null)". Point it at an empty string instead: the
 * eight bytes at the start of the data segment are zero (the run time's
 * null-pointer check area). No shipped world reaches it. */
static int fix_d18_empty_name(machine_t *m)
{
    cpu_t *c = &m->cpu;
    seg_write16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] - 4), 0x0004);
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0x2680;
    c->icount++;
    return 1;
}

/* Q23. The roster fix-up (0x06D07) walks the ten 50h-byte records from D892h
 * with the pointer [bp-2], and each pass is meant to reduce that record's
 * realism word (+42h) to one bit before it tests it (0x06D1C). The AND names
 * the first record's word (D8D4h) instead of [bp-2]+42h, so it masks record 0
 * ten times and the others never. Only a roster edited outside the game, with
 * a realism value above 1 in a later record, shows it. Mask the record the
 * pass is on; for record 0 the original instruction is the same and runs. */
static int fix_q23_mask_record(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t record = seg_read16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] - 2));
    if (record == 0xD892) return 0;
    const uint16_t at = (uint16_t)(record + 0x42);
    seg_write16(c, c->seg[S_DS], at, (uint16_t)(seg_read16(c, c->seg[S_DS], at) & 1));
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0x6D21;
    c->icount++;
    return 1;
}

/* D101. The Transfer page reads [bp-0Ah] before any setting change writes
 * it. Initialize a no-previous-tick sentinel, then omit both erase copies
 * until the slot is 0..6. A staged slot 11 really changes visible pixels:
 * out-of-range y indexes arbitrary row-table words, not y*320.
 * 5BF8 is inside MOV AX's operand; the continuation keeps the added store
 * and the original MOV separate at every instruction/event boundary. */
static int fix_d101_init(machine_t *m)
{
    cpu_t *c = &m->cpu;
    seg_write16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] - 10), 0xFFFF);
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0x5BF8; c->icount++;
    return 1;
}
static int fix_d101_init_return(machine_t *m)
{
    cpu_t *c = &m->cpu;
    c->r[R_AX] = 0x5A8A;
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0x5BFA; c->icount++;
    return 1;
}
static int fix_d101_erase(machine_t *m)
{
    cpu_t *c = &m->cpu;
    if (seg_read16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] - 10)) < 7) return 0;
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0x5CFC; c->icount++;
    return 1;
}

/* Q12b. The projectile marker call at 707B supplies x/y/colour but omits
 * the fourth (large) argument. The stack then exposes the saved SI. Add
 * an explicit 1 before the original three pushes and drop all four words
 * afterward. 7072 is the original PUSH immediate's operand, used only as
 * a continuation so the two pushes can stop independently. */
static int fix_q12b_size(machine_t *m)
{
    cpu_t *c = &m->cpu;
    cpu_push16(c, 1);
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0x7072; c->icount++;
    return 1;
}
static int fix_q12b_colour(machine_t *m)
{
    cpu_t *c = &m->cpu;
    cpu_push16(c, 0x11);
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0x7073; c->icount++;
    return 1;
}
static int fix_q12b_drop(machine_t *m)
{
    cpu_t *c = &m->cpu;
    c->r[R_SP] = (uint16_t)alu_op(c, 0, c->r[R_SP], 8, 1);
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0x7081; c->icount++;
    return 1;
}

/* ---- Wave 1 of the fix plan (docs/fix-plan.md): combat and detection. Every
 * hook replaces one faulty instruction or corrects one value and leaves the
 * rest to the original. Evidence for each: docs/bugs.md under its ID. */
#define AIRCRAFT(slot, field) ((uint16_t)((field) + 36 * (slot)))   /* 36-byte records; field as an address of slot 0 */
#define MISSILE(slot, field)  ((uint16_t)((field) + 28 * (slot)))   /* 28-byte records, 0-7 incoming, 8-11 the player's */
#define DECOY(k, field)       ((uint16_t)((field) + 12 * (k)))      /* 12-byte records: 0 the decoy, 1-3 flares and chaff */
static uint16_t bp_read16(cpu_t *c, int off) { return seg_read16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] + off)); }
static void bp_write16(cpu_t *c, int off, uint16_t v) { seg_write16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] + off), v); }
static int go_on_at(cpu_t *c, uint16_t ip)
{
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = ip;
    c->icount++;
    return 1;
}

/* D110. A flare or chaff whose timer runs out keeps its kind (+6), and the
 * missile loop looks only at the kind. 0x475B follows the countdown: clear
 * the kind with the timer. The decoy (kind 3) is not touched: the routine
 * still needs it for the lamp, and no missile looks at it.
 * D110T. The routine leaves after the first running timer, so one item holds
 * up the others. 0x4775 is its exit: go on with the next record instead. */
static int fix_d110_expired(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t kind = ds_read16(c, (uint16_t)(c->r[R_BX] + 0x39DE));
    if (!ds_read16(c, (uint16_t)(c->r[R_BX] + 0x39E0)) && (kind == 1 || kind == 2))
        ds_write16(c, (uint16_t)(c->r[R_BX] + 0x39DE), 0);
    return 0;
}
static int fix_d110t_next(machine_t *m)
{
    cpu_t *c = &m->cpu;
    return bp_read16(c, -2) < 4 ? go_on_at(c, 0x4743) : 0;
}

/* D111. The frame counter [3D8E] is unsigned; three divisions take it as
 * signed and go wrong past 32,767: the aircraft scan schedule (0x627F), the
 * tracer slot (0x47D9) and the radio beacon's label (0xB011). */
static int fix_d111_scan(machine_t *m) { m->cpu.r[R_DX] = 0; return go_on_at(&m->cpu, 0x6280); }
static int fix_d111_tracer(machine_t *m) { m->cpu.r[R_AX] >>= 1; return go_on_at(&m->cpu, 0x47DB); }
static int fix_d111_beacon(machine_t *m)
{
    cpu_t *c = &m->cpu;
    if (ds_read16(c, 0x368E) < 2) return 0;          /* the signed quotient would not fit */
    c->r[R_DX] = 0;
    return go_on_at(c, 0xB012);
}

/* D112. The seeker's tail test (0x72B0) runs for kind 0, second-generation
 * heat-seekers; the manual and the jammer code (0x7123) give the limit to the
 * first generation, kind -1. The AIM-9W and SA-9 are first generation too:
 * D175 corrects their kind. */
static int fix_d112_tail(machine_t *m)
{
    cpu_t *c = &m->cpu;
    return go_on_at(c, bp_read16(c, 0x0C) == 0xFFFF ? 0x72B6 : 0x72CC);
}

/* D113. The Lockheed gear penalty is given only while the whole switch word
 * [9B34] is 0. Bit 0 is the gear, clear when it is down. */
static int fix_d113_gear(machine_t *m)
{
    return go_on_at(&m->cpu, ds_read16(&m->cpu, 0x9B34) & 1 ? 0x45AB : 0x4573);
}

/* D114. EE0C cannot make 8000h, exactly half a turn, positive, so tests for
 * "nearly straight ahead" accept a target exactly behind. Placed where nine
 * such tests take EE0C's answer; the shared routine stays as it is. */
static int fix_d114_half_turn(machine_t *m)
{
    if (m->cpu.r[R_AX] == 0x8000) m->cpu.r[R_AX] = 0x7FFF;
    return 0;
}

/* D115. 0x5656 shifts the low word of a 32-bit product. Shift the product. */
static int fix_d115_product(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const int32_t product = (int32_t)((uint32_t)c->r[R_DX] << 16 | c->r[R_AX]);
    int32_t strength = product >> 4;
    if (strength > 32767) strength = 32767;
    if (strength < -32768) strength = -32768;
    c->r[R_AX] = (uint16_t)strength;
    return go_on_at(c, 0x5659);
}

/* D116. The pause between ground scans counts down without a floor and wraps
 * after 32,770 frames. Stop at -1: 0 still blocks scans and has a meaning of its own. */
static int fix_d116_floor(machine_t *m)
{
    return (int16_t)ds_read16(&m->cpu, 0x3D98) < 0 ? go_on_at(&m->cpu, 0x528A) : 0;
}

/* D121. A flare, chaff or decoy is taken from the stock before a free record
 * is looked for. With none free, leave before the count: no round, no sound.
 * A decoy lost to a damaged dispenser (damage bit 40h) stays lost. */
static int fix_d121_free_first(machine_t *m)
{
    cpu_t *c = &m->cpu;
    if ((int16_t)c->r[R_AX] <= 0) return 0;
    if (bp_read16(c, 4) == 3) {
        if (!ds_read16(c, 0x39E0) || (ds_read16(c, 0x3664) & 0x40)) return 0;
    } else {
        for (int k = 1; k < 4; k++) if (!ds_read16(c, DECOY(k, 0x39E0))) return 0;
    }
    return go_on_at(c, 0x4655);
}

/* D122. The missile loop asks the seeker (0x7243) about every flare and chaff,
 * and the seeker's lost-target rule (0x72A5) deletes the missile when the
 * thing asked about is far behind it. Let the rule count only for a flare or
 * chaff the missile has been following. One bit per missile and record,
 * cleared when either is used anew; it travels with fixes_pending. */
static F117_TLS uint8_t d122_followed[8];
static int fix_d122_follow(machine_t *m)         /* 0x71B4: the seeker saw record [bp-22h] */
{
    cpu_t *c = &m->cpu;
    const uint16_t slot = bp_read16(c, -0x1E);
    if (slot < 8) d122_followed[slot] |= (uint8_t)(1u << (bp_read16(c, -0x22) & 3));
    return 0;
}
static int fix_d122_lost(machine_t *m)           /* 0x72A5: missile life = 0 */
{
    cpu_t *c = &m->cpu;
    if (bp_read16(c, 2) != 0x71AA) return 0;     /* asked about the player, not a flare or chaff */
    const uint16_t loop = bp_read16(c, 0), slot = bp_read16(c, 4);
    const uint16_t k = seg_read16(c, c->seg[S_SS], (uint16_t)(loop - 0x22));
    return slot < 8 && !(d122_followed[slot] >> (k & 3) & 1) ? go_on_at(c, 0x72AB) : 0;
}
static int d122_launched(machine_t *m, uint16_t record)
{
    if (record < 8 * 28) d122_followed[record / 28] = 0;
    return 0;
}
static int fix_d122_launch_di(machine_t *m) { return d122_launched(m, m->cpu.r[R_DI]); }
static int fix_d122_launch_si(machine_t *m) { return d122_launched(m, m->cpu.r[R_SI]); }
static int fix_d122_release(machine_t *m)        /* 0x46AF: record [bp-4] is given a new flare or chaff */
{
    const uint16_t k = bp_read16(&m->cpu, -4);
    for (int i = 0; i < 8; i++) d122_followed[i] &= (uint8_t)~(1u << (k & 3));
    return 0;
}

/* D123. A weapon leaves the bay before a free slot among the player's four is
 * looked for. With none free, leave before the count. The external tank
 * (-2) goes through here without needing a slot. */
static int fix_d123_free_first(machine_t *m)
{
    cpu_t *c = &m->cpu;
    if ((int16_t)bp_read16(c, -2) == -2) return 0;
    for (int i = 8; i < 12; i++) if (!ds_read16(c, MISSILE(i, 0x3C48))) return 0;
    return go_on_at(c, 0x78FA);
}

/* D131. The patrol pick runs one past the last site. Treat the empty entry as
 * the routine treats an unsuitable site: pick again. */
static int fix_d131_past_end(machine_t *m)
{
    cpu_t *c = &m->cpu;
    return c->r[R_BX] == ds_read16(c, 0xC0E0) ? go_on_at(c, 0x5960) : 0;
}

/* D163. The two Rockeyes (weapons 7 and 11) have each other's row in the
 * effectiveness table, in VGAME and in START's copy. Read the other's. */
static uint16_t d163_row(uint16_t row) { return row == 7 * 16 ? 11 * 16 : row == 11 * 16 ? 7 * 16 : row; }
static int d163_read(machine_t *m, uint16_t row, uint16_t column, uint16_t table, uint16_t next)
{
    cpu_t *c = &m->cpu;
    if (d163_row(row) == row) return 0;
    const uint8_t rating = mem_read8(c, phys(c->seg[S_DS], (uint16_t)(table + d163_row(row) + column)));
    c->r[R_AX] = (uint16_t)((c->r[R_AX] & 0xFF00) | rating);
    return go_on_at(c, next);
}
static int fix_d163_vgame(machine_t *m) { return d163_read(m, m->cpu.r[R_BX], m->cpu.r[R_SI], 0x3898, 0x8A8B); }
static int fix_d163_start_a(machine_t *m) { return d163_read(m, m->cpu.r[R_SI], m->cpu.r[R_BX], 0x1D86, 0x52B6); }
static int fix_d163_start_b(machine_t *m) { return d163_read(m, m->cpu.r[R_SI], m->cpu.r[R_BX], 0x1D86, 0x52EE); }

/* D169. Friendly ground sites never scan the player (0x5172), friendly
 * aircraft do and raise the enemy's alarm. The game gives four types to
 * friendly traffic and to nothing else (0x3E85-0x3FC2): F-18 (8, 10), F-15
 * (21), A-10 (28). Neutral traffic is C-5 or A-6. A slot may have been neutral
 * a moment ago, so what it knew of the player goes too. */
static int fix_d169_friendly(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t slot = seg_read16(c, c->seg[S_SS], (uint16_t)(c->r[R_SP] + 2));
    const uint16_t type = ds_read16(c, AIRCRAFT(slot, 0xC180));
    if (type != 8 && type != 10 && type != 21 && type != 28) return 0;
    ds_write16(c, AIRCRAFT(slot, 0xC18C), 0);
    ds_write16(c, AIRCRAFT(slot, 0xC182), (uint16_t)(ds_read16(c, AIRCRAFT(slot, 0xC182)) & ~8));
    const uint16_t back = seg_read16(c, c->seg[S_SS], c->r[R_SP]);
    c->r[R_SP] = (uint16_t)(c->r[R_SP] + 2);
    return go_on_at(c, back);
}

/* D170. Detection is signal + EMV > 100, and nothing asks for a signal, so an
 * EMV above 100 is seen by aircraft without a radar at any distance, by every
 * radar over ground of strength 0, and past a radar's range. The manual (p. 49)
 * needs the two bars to overlap: without a signal there is no detection. One
 * exception: an aircraft without a radar can see the player by eye, within
 * the game's own distance for that (0x6559-0x6565: 8 km, 4 at night). It has no
 * range yet, because 0x5582 leaves early, so it is worked out here. */
static uint16_t d170_distance(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2)   /* as C6B3 / 64: the longer side plus half the shorter, in km */
{
    const int x = x1 > x2 ? x1 - x2 : x2 - x1, y = y1 > y2 ? y1 - y2 : y2 - y1;
    return (uint16_t)((x > y ? x + y / 2 : y + x / 2) >> 6);
}
static int fix_d170_air(machine_t *m)            /* 0x6504, slot [bp+4] */
{
    cpu_t *c = &m->cpu;
    const uint16_t radar = bp_read16(c, -0x14), slot = bp_read16(c, 4);
    if ((int16_t)bp_read16(c, -0x1C) > 0) return 0;
    if (radar == 0 || radar == 0xFFFF) {
        const uint16_t km = d170_distance(ds_read16(c, 0xC0D0), ds_read16(c, 0xC0DE),
                                          ds_read16(c, AIRCRAFT(slot, 0xC16C)), ds_read16(c, AIRCRAFT(slot, 0xC16E)));
        seg_write16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] - 0x10), km);
        if (km < 8 >> (ds_read16(c, 0x368A) & 15)) return 0;
    }
    return go_on_at(c, 0x66CD);
}
static int fix_d170_ground(machine_t *m)         /* 0x53D1 */
{
    return (int16_t)bp_read16(&m->cpu, -0x2A) > 0 ? 0 : go_on_at(&m->cpu, 0x5566);
}
static int fix_d170_clock(machine_t *m)          /* 0x5678: AX = the signal; being seen ends accelerated time */
{
    return (int16_t)m->cpu.r[R_AX] > 0 ? 0 : go_on_at(&m->cpu, 0x5684);
}

/* D172. START tries 21 random bases for a fighter and then keeps the last,
 * even a missile site. 0x4D13 follows the tries: if the pick fails the
 * loop's own test (0x4CF7-0x4D06), take the next entry that passes it. */
static int d172_base(cpu_t *c, uint16_t i)
{
    const uint16_t at = (uint16_t)(i << 4);
    return (ds_read16(c, (uint16_t)(at - 0x341A)) & 0x0801) == 1 && !ds_read16(c, (uint16_t)(at - 0x3416));
}
static int fix_d172_next_base(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t picked = bp_read16(c, -0x0C), count = ds_read16(c, 0xE084);
    if (count <= 3 || picked < 3 || picked >= count || d172_base(c, picked)) return 0;
    for (uint16_t i = picked;;) {
        if (++i >= count) i = 3;
        if (i == picked) return 0;                   /* no proper base left: keep the pick, as now */
        if (d172_base(c, i)) { seg_write16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] - 0x0C), i); return 0; }
    }
}

/* D117. An enemy round goes into slot (frame >> 2) & 3 on the first of four
 * frames (0x5B4E), but 0x5876 empties that slot on all four, so it lives for
 * one frame. Empty it on the first only, before a new round goes in. */
static int fixes_enemy_round_due(cpu_t *c);      /* below, with D211: fired by time, the first picture is another one */
static int fix_d117_keep_round(machine_t *m)
{
    return fixes_enemy_round_due(&m->cpu) ? 0 : go_on_at(&m->cpu, 0x588C);
}

/* D117, the other half. The rounds now live long enough to come down, and the
 * code after the hit tests treats every round on the ground as the player's:
 * it destroys what stands there, credits the player and can complete the
 * mission. An enemy round keeps its puff of dust and does nothing else, as in
 * the original, where it never got that far. */
static int fix_d117_ground(machine_t *m)
{
    cpu_t *c = &m->cpu;
    return (int16_t)bp_read16(c, -0x24) >= (int16_t)ds_read16(c, 0xB198) ? go_on_at(c, 0xA1D9) : 0;
}

/* D178. An enemy round's climb is the sine of the fighter's pitch negated
 * (0x5BA5), but the fighter itself climbs by the sine of its pitch (0x603C) and
 * so do the player's rounds (0x4831): a diving fighter fires upwards. Leave
 * the negation out. */
static int fix_d178_round_climb(machine_t *m)
{
    return go_on_at(&m->cpu, 0x5BA7);
}

/* D118. A round with either end off the screen skips its hit tests with its
 * drawing (0xA239-0xA244). Skip the drawing only: 0x9F9C starts the tests.
 * Not in a copy that only draws: Remastered draws the rounds itself, so to
 * the copy all are off the screen, and between two steps they are at places
 * where the game never tests them. */
static int fix_d118_unseen_round(machine_t *m)
{
    cpu_t *c = &m->cpu;
    if (drawing_copy) return 0;
    return ds_read16(c, 0x4A10) == 0xFFFF || bp_read16(c, -0x38) == 0xFFFF ? go_on_at(c, 0x9F9C) : 0;
}

/* D168. Beyond 8 km a missile whose launcher no longer tracks the player flies
 * straight (0x71C8-0x7204). Missiles that guide themselves skip that: all
 * heat-seekers (kind 0 and -1) and the radar AA-10 (type 21), which has its
 * own radar (manual pp. 81, 140, 147). Its kind, 3, is also the SA-10's. */
static int fix_d168_own_guidance(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t type = bp_read16(c, -0x12);
    return type == 21 || (int16_t)ds_read16(c, (uint16_t)(0x33A0 + 18 * type)) <= 0 ? go_on_at(c, 0x7209) : 0;
}

/* D174. The same test trusts the launcher's tracking mark, which outlives the
 * launcher. A destroyed site (flag 80h) or aircraft (20h) guides nothing. The
 * game's exception for launchers 1 and 2 stays. */
static int fix_d174_dead_launcher(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const int16_t launcher = (int16_t)ds_read16(c, MISSILE(bp_read16(c, -0x1E), 0x3C50));
    const int dead = launcher > 0 ? launcher > 2 && ds_read16(c, (uint16_t)(0xB2D6 + 16 * launcher)) & 0x80
                                  : ds_read16(c, AIRCRAFT(-launcher, 0xC182)) & 0x20;
    if (!dead) return 0;
    seg_write16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] - 6), 0);
    return go_on_at(c, 0x7209);
}

/* D169N. A neutral ground site that detects the player does not raise the
 * enemy's alarm (0x541A); a neutral aircraft does (0x654F). Neutral traffic is
 * A-6 (24) or C-5 (27), chosen at 0x3ED1-0x3EEC, and nothing else is. */
static int fix_d169n_neutral(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t type = ds_read16(c, AIRCRAFT(bp_read16(c, 4), 0xC180));
    return type == 24 || type == 27 ? go_on_at(c, 0x6552) : 0;
}

/* D175 to D177. Numbers in the program's own tables that differ from the
 * manual. They are corrected in memory as the program starts, so every reader
 * sees the same number; a word that is not the shipped one is left alone. */
typedef struct { uint16_t at, shipped, right; } table_word;
static int set_table_words(machine_t *m, const table_word *w, int n)
{
    for (int i = 0; i < n; i++)
        if (ds_read16(&m->cpu, w[i].at) == w[i].shipped) ds_write16(&m->cpu, w[i].at, w[i].right);
    return 0;
}
#define SET_TABLE_WORDS(m, w) set_table_words((m), (w), (int)(sizeof (w) / sizeof (w)[0]))
#define V_MISSILE(type, field) (0x3394 + 18 * (type) + (field))    /* +8 range, +0Ch seeker kind, +0Eh turning */
#define V_RADAR(type, field)   (0x2EBA + 14 * (type) + (field))    /* +0 range, +4 flags: 1 Doppler, 2 all round */
#define V_PLANE_RADAR(type)    (0x300C + 32 * (type))
#define S_RADAR(type, field)   (0x15CE + 14 * (type) + (field))    /* START's copy, for the briefing's map */
static int fix_d175_first_generation(machine_t *m)
{
    static const table_word w[] = { { V_MISSILE(32, 0x0C), 0, 0xFFFF }, { V_MISSILE(39, 0x0C), 0, 0xFFFF } };
    return SET_TABLE_WORDS(m, w);
}
static int fix_d176_sa2_turn(machine_t *m)
{
    static const table_word w[] = { { V_MISSILE(1, 0x0E), 4, 1 } };
    return SET_TABLE_WORDS(m, w);
}
/* D177. The SA-12: START's copy, which draws the briefing's map, already has
 * the manual's numbers (range 150, radar 290 km and quality 6); VGAME's has
 * 125, 250 and 5. SA-N-4 and SA-N-7 have each other's kind of radar in both. */
static int fix_d177_vgame(machine_t *m)
{
    static const table_word w[] = { { V_MISSILE(6, 8), 125, 150 }, { V_RADAR(6, 0), 250, 290 }, { V_RADAR(6, 2), 5, 6 },
                                    { V_RADAR(8, 4), 1, 0 }, { V_RADAR(11, 4), 0, 1 } };
    return SET_TABLE_WORDS(m, w);
}
static int fix_d177_start(machine_t *m)
{
    static const table_word w[] = { { S_RADAR(8, 4), 1, 0 }, { S_RADAR(11, 4), 0, 1 } };
    return SET_TABLE_WORDS(m, w);
}
/* D177R. The Tu-95 (15) gets the SA-11's radar, 200 km pulse; the F-14 the
 * game puts in for the MiG-29 target in the Persian Gulf (12) gets the other
 * F-14s', 80 km Doppler. Neither has flag 2, so both see only to the front. */
static int fix_d177r_radars(machine_t *m)
{
    static const table_word w[] = { { V_PLANE_RADAR(15), 0, 5 }, { V_PLANE_RADAR(12), 0xFFFF, 19 } };
    return SET_TABLE_WORDS(m, w);
}

/* D200. 0x2CB9 turns the jet's matrix into angles. Each angle comes out between north and south on one side only (an arc sine or cosine of sizes) and is
 * put in its quadrant by the signs of two words, s and k: s below 0 with k above 0 turns it over (0x2D51, 0x2DCB, 0x2E1B), s below 0 with k below 0 is
 * handled before, but nobody asks for k exactly 0. Then a quarter turn left (C000h) stays a quarter turn right (4000h): flying due west the jet is
 * turned to due east. Done here, at the common end 0x2E1F, for the heading and the bank, as the Macintosh does (12:03A62, 03B6C). With the jet straight
 * up or down ([bp-2], the pitch's cosine, 0) the heading comes from other words by a rule both versions share: left alone. VGAME C702 and START 5743
 * ask for the zero themselves. */
static int fix_d200_quarter(machine_t *m)
{
    cpu_t *c = &m->cpu;
    if (!bp_read16(c, -2)) return 0;
    if (!ds_read16(c, 0x2DA4) && (int16_t)ds_read16(c, 0x2D98) < 0) ds_write16(c, 0x2DEE, (uint16_t)-ds_read16(c, 0x2DEE));
    if (!ds_read16(c, 0x2D9C) && (int16_t)ds_read16(c, 0x2D9A) < 0) ds_write16(c, 0x2DF2, (uint16_t)-ds_read16(c, 0x2DF2));
    return 0;
}

/* D201. The moving map's colour table (DS:7D90) paints Key West's own colour
 * 22h as sea (2). It is land: 4, as its sister 26h and every other land. */
static int fix_d201_island(machine_t *m)
{
    static const table_word w[] = { { 0x7DD4, 0xFF02, 0xFF04 } };
    return SET_TABLE_WORDS(m, w);
}

/* D219, D221, D222, D224. What the moving map leaves out. 11FE walks the scenery's
 * levels, 13F1 draws one piece of it through the model routine (120A:00CF),
 * which takes the model's form for the distance: on the map always the first.
 * The pieces' models are in the segment [B78C]: a table of lists of (range,
 * form), a form with its corners, edges and faces. */
#define ON_THE_GROUND 128        /* in the piece's own units; what flies, the clouds, is at 128 and 1024 */
typedef struct { int corners, polygons, flat, land, low[2], high[2]; } land_form;      /* land: polygons in the colours of land and water; low, high: how far it reaches, east and south */
static uint16_t land16(cpu_t *c, unsigned at) { return seg_read16(c, ds_read16(c, 0xB78C), (uint16_t)at); }
static unsigned land8(cpu_t *c, unsigned at) { return land16(c, at) & 0xFF; }
static land_form land_form_at(cpu_t *c, unsigned at)
{
    land_form f = { 0, 0, 1, 0, { 0, 0 }, { 0, 0 } };
    const int parts = (int16_t)land16(c, at + 2);
    at += 4 + 8 * (parts > 1 ? parts - 1 : 0);
    const int corners = (int16_t)land16(c, at), faces = (int16_t)land16(c, at + 2), nfaces = abs(faces);
    f.corners = abs(corners);
    at += 4;
    if (corners <= 0 || corners > 255 || nfaces > 255) return f;
    for (int k = 0, guard = 0; k < nfaces && guard < 1024; guard++) {       /* the faces' directions, with part marks and conditions between them */
        const unsigned word = land16(c, at);
        if (word >> 8 == 0x80) at += 2; else if (word == 0x8100) at += 4; else { at += 10; k++; }
    }
    for (int k = 0; k < nfaces; k++) at += 1 + land8(c, at);
    if (faces < 0) at += 1 + 2 * nfaces;
    for (int k = 0, guard = 0; k < corners && guard < 1024; guard++) {
        const unsigned word = land16(c, at);
        if (word >= 0x8000 && word < 0x8010) { at += 2; continue; }
        if (land16(c, at + 2)) f.flat = 0;
        for (int axis = 0; axis < 2; axis++) {
            const int v = (int16_t)land16(c, at + 4 * axis);
            if (!k || v < f.low[axis]) f.low[axis] = v;
            if (!k || v > f.high[axis]) f.high[axis] = v;
        }
        at += 6; k++;
    }
    at += 2 + 2 * land16(c, at);                                            /* the edges */
    for (int k = 0; k < (nfaces ? nfaces : 1); k++) {
        unsigned p = nfaces ? land16(c, at + 2 * k) : at;
        for (int guard = 0; guard < 256; guard++) {
            const unsigned op = land8(c, p++), n = op & 31;
            if (op == 0xFF || (!n && !(op & 0x80))) break;
            if (op & 0x80) { p++; continue; }
            p += n + 1;
            if (op & 0x60) continue;                                        /* points or lines */
            const unsigned colour = land8(c, p - 1);
            f.polygons++;
            f.land += colour == 0x31 || colour == 0x32 || colour == 0x22 || colour == 0x26 || colour == 0x39 || colour == 0x01;
        }
    }
    return f;
}
static unsigned land_forms(cpu_t *c, unsigned type) { return land16(c, 2 + 2 * (type & 0xFF)); }

/* D219. Some models have nothing to show close by, as the next finer level of
 * the scenery draws the thing itself there: two-kilometre pieces of river, and
 * the towns of the desert theatres. The map takes that empty form, and the finer
 * level is not on it (or not at this zoom). 1439 pushes the piece's height, 0. The
 * model routine turns it into a distance (the product's high word, with the view
 * matrix's [7B32], -3FFFh on the map) and takes the form for that distance: a height
 * that reaches the first form with something in it changes nothing else, as the map
 * looks straight down and does not make distant things smaller. */
static int fix_d219_form(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const unsigned list = land_forms(c, bp_read16(c, 4));
    if (land_form_at(c, land16(c, list + 2)).corners) return 0;
    for (unsigned k = 1; k < 8 && land16(c, list + 4 * k - 4) < 0x8000; k++)
        if (land_form_at(c, land16(c, list + 4 * k + 2)).corners > 1) {
            const unsigned scale = (unsigned)abs((int16_t)ds_read16(c, 0x7B32));
            const unsigned height = scale ? ((land16(c, list + 4 * k - 4) + 2u) << 16) / scale : 0x8000;
            if (height > 0x7FFF) return 0;
            cpu_push16(c, (uint16_t)height);
            return go_on_at(c, 0x143B);
        }
    return 0;
}

/* D221. A level whose squares would be 16 pixels or less is not drawn (1248),
 * so the wide zooms lack what only the finer one has: Key West, shallow water
 * and small lakes. One level further down, with squares of 8 or 16 pixels, its
 * land and water are drawn as well, and nothing else of it (127F). */
#define MAP_SQUARE 0x950E
static int fix_d221_level(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t pass = ds_read16(c, 0x9518), size = c->r[R_AX];
    return (pass == 3 || pass == 2) && (size == 8 || size == 16) ? go_on_at(c, 0x1250) : 0;
}
static int river_on_map(machine_t *m, unsigned model);
static int fix_d221_piece(machine_t *m)
{
    cpu_t *c = &m->cpu;
    if ((int16_t)ds_read16(c, MAP_SQUARE) > 16) return 0;
    const unsigned type = ds_read16(c, (uint16_t)(ds_read16(c, 0xE476) + 6));
    if (ds_read16(c, 0xE328) == 2 && fix_on("D227") && river_on_map(m, type)) return 0;
    const land_form f = land_form_at(c, land16(c, land_forms(c, type) + 2));
    return f.flat && f.polygons && 2 * f.land >= f.polygons ? 0 : go_on_at(c, 0x12B3);
}

/* D222. 1283 leaves out whatever is not at height 0. That keeps the clouds off
 * the map, but also pieces of ground stored a little above it: 125 dark patches
 * in Vietnam, and the decks of the aircraft carriers. */
static int fix_d222_raised(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const int16_t height = (int16_t)ds_read16(c, (uint16_t)(c->r[R_BX] + 4));
    return height > 0 && height < ON_THE_GROUND ? go_on_at(c, 0x1289) : 0;
}

/* D224. 11FE draws the pieces of the squares the window touches, but a piece may
 * reach over the border of its own square (shallows by up to 32 km, lakes, parts of
 * a coast), and it was gone as soon as the window lay wholly in the next square.
 * The walk now goes one square further on each side (1273, after the bounds), and of
 * those squares it takes only the pieces that reach into the window (1289); a square
 * with none counts as an empty one (130E). No piece reaches further than a
 * quarter of a square over its border. */
static int map_square(cpu_t *c, int axis, int at)     /* the square under a place in the window, as 13B9 has it */
{
    const int v = (int16_t)(at - ds_read16(c, axis ? 0x0D20 : 0x0D1E)), size = (int16_t)ds_read16(c, MAP_SQUARE);
    return ((axis ? v * 4 / 3 : v) + (int16_t)ds_read16(c, axis ? 0x9514 : 0x9512)) / size;
}
static int map_square_beside(cpu_t *c)                /* is the walk's square (x [bp-0Ch], y [bp-0Eh]) one the window does not touch? */
{
    for (int axis = 0; axis < 2; axis++) {
        const int at = (int16_t)bp_read16(c, axis ? -0x0E : -0x0C);
        if (at < map_square(c, axis, 0) || at > map_square(c, axis, ds_read16(c, axis ? 0x2295 : 0x2293))) return 1;
    }
    return 0;
}
static int map_piece_reaches(cpu_t *c, unsigned piece)
{
    const unsigned list = land_forms(c, ds_read16(c, (uint16_t)(piece + 6))), shift = ds_read16(c, 0xDEF8) & 15;
    land_form f = land_form_at(c, land16(c, list + 2));
    for (unsigned k = 1; !f.corners && k < 8 && land16(c, list + 4 * k - 4) < 0x8000; k++) f = land_form_at(c, land16(c, list + 4 * k + 2));      /* D219's */
    for (int axis = 0; axis < 2; axis++) {
        const int at = ((int16_t)bp_read16(c, axis ? -4 : -0x14) * (1 << shift)) + (int16_t)ds_read16(c, (uint16_t)(piece + 2 * axis));
        const int low = at + (axis ? -f.high[1] : f.low[0]), high = at + (axis ? -f.low[1] : f.high[0]);      /* the piece's second axis runs the other way */
        const int a = -(int16_t)ds_read16(c, axis ? 0x0D20 : 0x0D1E), b = a + ds_read16(c, axis ? 0x2295 : 0x2293) + 1;
        if (high < (axis ? a * 4 / 3 - 1 : a) * (1 << shift) || low > (axis ? b * 4 / 3 + 1 : b) * (1 << shift)) return 0;
    }
    return 1;
}
static int fix_d224_further(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const int last = (int16_t)ds_read16(c, 0x9510) - 1;
    for (int axis = 0; axis < 2; axis++) {
        const int low = axis ? -8 : -6, high = axis ? -2 : -0x12;
        if ((int16_t)bp_read16(c, low) > 0) bp_write16(c, low, (uint16_t)(bp_read16(c, low) - 1));
        if ((int16_t)bp_read16(c, high) < last) bp_write16(c, high, (uint16_t)(bp_read16(c, high) + 1));
    }
    return 0;
}
static int fix_d224_square(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const unsigned row = 32u * ds_read16(c, 0xE328) + c->r[R_AX];
    if (c->r[R_AX] == 0xFFFF || !map_square_beside(c)) return 0;
    const unsigned pieces = ds_read16(c, (uint16_t)(2 * row + 0x061E)), at = ds_read16(c, (uint16_t)(2 * row - 0x1CD0));
    for (unsigned k = 0; k < pieces && k < 256; k++)
        if ((int16_t)ds_read16(c, (uint16_t)(at + 7 * k + 4)) < ON_THE_GROUND && map_piece_reaches(c, at + 7 * k)) return 0;
    c->r[R_AX] = 0xFFFF;
    return 0;
}
static int fix_d224_piece(machine_t *m)
{
    cpu_t *c = &m->cpu;
    return map_square_beside(c) && !map_piece_reaches(c, c->r[R_BX]) ? go_on_at(c, 0x12B3) : 0;
}

/* D227. Seven theatres have their rivers twice: in pieces of 8 km on level 3 of
 * the scenery, one straight line each, to be seen from afar, and in pieces of 2 km
 * with all the bends on level 2. The game draws both, so that a second, straight
 * river runs beside the bends. A straight piece whose two ends the finer river
 * joins is left out where the finer river is drawn. Fifteen have no finer river or
 * only half of one and stay: found by following the files of all nine theatres
 * (their middles in steps of 4 km, east and north; no other theatre has a stand-in there).
 * At zooms 4 and 5 the map has level 3 only: there the finer river takes its place (D221's
 * extra level). */
static unsigned bank16(const machine_t *m, uint16_t bank, unsigned at) { return m->mem[phys(bank, (uint16_t)at)] | (unsigned)m->mem[phys(bank, (uint16_t)(at + 1))] << 8; }
static int river_form(const machine_t *m, uint16_t bank, unsigned form)      /* one part with two corners, and one line in the rivers' colour */
{
    if (!form) return 0;                                                    /* nothing at this distance */
    const unsigned faces = bank16(m, bank, form + 6);
    if (bank16(m, bank, form + 2) != 1 || bank16(m, bank, form + 4) != 2 || faces > 1) return 0;
    unsigned p = form + 8;
    if (faces) { p += 10; p += 1 + (bank16(m, bank, p) & 0xFF); }
    p += 12;                                                                /* the corners */
    if (bank16(m, bank, p) != 1) return 0;
    p += 4;                                                                 /* the edge */
    if (faces) p = bank16(m, bank, p);
    return (bank16(m, bank, p) & 0xFF) == 0x41 && (bank16(m, bank, p + 1) & 0xFF) == 0xFA;
}
int fixes_river_standin(const machine_t *m, uint16_t bank, unsigned model, long x, long y)     /* a piece of level 3 at x, y (128 to a km) */
{
    static const uint8_t ALONE[][2] = { { 83, 59 }, { 84, 63 }, { 85, 61 }, { 87, 60 }, { 91, 43 }, { 92, 47 }, { 93, 45 }, { 95, 44 },      /* Cuba */
                                        { 2, 34 }, { 10, 58 }, { 11, 19 }, { 13, 21 }, { 18, 26 }, { 50, 90 }, { 82, 106 } };      /* Korea */
    const unsigned list = bank16(m, bank, 2 + 2 * (model & 0x7F));
    if (bank16(m, bank, list) < 0x8000 || !river_form(m, bank, bank16(m, bank, list + 2))) return 0;
    for (unsigned k = 0; k < sizeof ALONE / sizeof ALONE[0]; k++)
        if (labs(x - 512L * ALONE[k][0]) < 256 && labs(y - 512L * ALONE[k][1]) < 256) return 0;
    return 1;
}
/* On the map a river of level 2 with nothing close by (model 65 in Cuba, Korea and Vietnam) shows through D219 only. */
static int river_on_map(machine_t *m, unsigned model)
{
    cpu_t *c = &m->cpu;
    const uint16_t bank = ds_read16(c, 0xB78C);
    const unsigned list = bank16(m, bank, 2 + 2 * (model & 0x7F));
    return river_form(m, bank, bank16(m, bank, list + 2)) ||
           (bank16(m, bank, list) < 0x8000 && !bank16(m, bank, bank16(m, bank, list + 2) + 4) && river_form(m, bank, bank16(m, bank, list + 6)) && fix_on("D219"));
}
static int fix_d227_map(machine_t *m)        /* 128C: a piece about to be drawn on the moving map */
{
    cpu_t *c = &m->cpu;
    const int square = (int16_t)ds_read16(c, MAP_SQUARE);                    /* the next finer level's are a quarter: drawn when more than 16 pixels, and D221 draws 8 and 16 */
    if (ds_read16(c, 0xE328) != 3 || square < 32 || (square <= 64 && !fix_on("D221"))) return 0;
    const unsigned piece = c->r[R_BX];
    const uint16_t bank = ds_read16(c, 0xB78C);
    const unsigned list = bank16(m, bank, 2 + 2 * 65);
    if (!fix_on("D219") && bank16(m, bank, list) < 0x8000 && !bank16(m, bank, bank16(m, bank, list + 2) + 4) && river_form(m, bank, bank16(m, bank, list + 6))) return 0;      /* the finer river is not on the map */
    const long x = (int16_t)bp_read16(c, -0x0C) * 4096L + 2048 + (int16_t)ds_read16(c, (uint16_t)piece);
    const long y = (int16_t)bp_read16(c, -0x0E) * 4096L + 2048 + (int16_t)ds_read16(c, (uint16_t)(piece + 2));
    return fixes_river_standin(m, bank, ds_read16(c, (uint16_t)(piece + 6)), x, y) ? go_on_at(c, 0x12B3) : 0;
}

/* D202, D203. The helper 0xC67A holds a value between two limits, but takes
 * anything at or below -90 degrees (-4000h) for one that has wrapped and
 * answers with the upper limit. 0x5852 steers every computer-flown aircraft
 * through it three times: the heading error (0x5D47), the bank wanted
 * (0x5D9E) and the change of bank (0x5DC6). So a goal far to the left turned
 * them right (D203), and one banked past 90 degrees to the right was rolled
 * on round instead of back (D202). Here with an ordinary limit. The change of
 * bank is the difference of two banks and may pass half a turn: it is
 * reckoned without wrapping, so the roll always goes through level. */
static uint16_t within(int value, int low, int high) { return (uint16_t)(value < low ? low : value > high ? high : value); }
static int limited(cpu_t *c, int value, uint16_t back)      /* at a call of 0xC67A: value, low, high pushed; the caller drops them */
{
    const uint16_t ss = c->seg[S_SS], sp = c->r[R_SP];
    c->r[R_AX] = within(value, (int16_t)seg_read16(c, ss, (uint16_t)(sp + 2)), (int16_t)seg_read16(c, ss, (uint16_t)(sp + 4)));
    return go_on_at(c, back);
}
static int fix_d203_heading(machine_t *m) { cpu_t *c = &m->cpu; return limited(c, (int16_t)seg_read16(c, c->seg[S_SS], c->r[R_SP]), 0x5D4A); }
static int fix_d203_bank(machine_t *m)    { cpu_t *c = &m->cpu; return limited(c, (int16_t)seg_read16(c, c->seg[S_SS], c->r[R_SP]), 0x5DA1); }
static int bank_change(cpu_t *c, uint16_t plane) { return (int16_t)bp_read16(c, -0x34) - (int16_t)ds_read16(c, (uint16_t)(plane - 0x3E82)); }
static int fix_d203_roll(machine_t *m)           /* 0x5DC3: the change is in AX, not pushed yet; only for a bank to the left (the rest is D202's) */
{
    cpu_t *c = &m->cpu;
    if ((int16_t)bp_read16(c, -0x34) >= 0) return 0;
    c->r[R_SI] = c->r[R_BX];
    cpu_push16(c, c->r[R_AX]);
    return limited(c, bank_change(c, c->r[R_SI]), 0x5DC9);
}
static int fix_d202_roll(machine_t *m)           /* 0x5DC6: the same, on the way to level or to a bank to the right */
{
    cpu_t *c = &m->cpu;
    return (int16_t)bp_read16(c, -0x34) < 0 ? 0 : limited(c, bank_change(c, c->r[R_SI]), 0x5DC9);
}

/* D204. 0xD87C ends the drawing of a scene and turns the two radar dishes'
 * angles by a fixed step: [4ED0] (6) x 400h to [C07A], 9/8 of that to [C078].
 * It counted pictures, so a faster machine turned them faster (84 turns a
 * minute at our 15 pictures a second, 24 to 45 on machines of the time), and
 * the map's redraw and the right display's camera, which end their scenes here
 * too, each gave another step. Now 45 turns a minute whatever the machine
 * does (owner, 30 December 2026; a 486DX-33 did that, 7.9 pictures a second):
 * the step for eight pictures a second over the game's own rate [368E], from
 * the picture counter [3D8E] so that no part is lost, and in the view only. */
static uint16_t dish_step(cpu_t *c, uint32_t step)
{
    const uint32_t rate = ds_read16(c, 0x368E), n = ds_read16(c, 0x3D8E);
    if (!rate) return (uint16_t)step;
    return (uint16_t)((step * 8u * (n % rate + 1)) / rate - (step * 8u * (n % rate)) / rate);
}
static int fix_d204_dish(machine_t *m)           /* 0xD888 */
{
    cpu_t *c = &m->cpu;
    if (bp_read16(c, 2) == 0x04AB) {
        const uint32_t step = (uint32_t)ds_read16(c, 0x4ED0) << 10;
        ds_write16(c, 0xC07A, (uint16_t)(ds_read16(c, 0xC07A) + dish_step(c, step)));
        ds_write16(c, 0xC078, (uint16_t)(ds_read16(c, 0xC078) + dish_step(c, step + step / 8)));
    }
    return go_on_at(c, 0xD8A2);
}

/* D205. Near straight up or down 0x2CB9 reads the heading and the bank from
 * numbers close to 0 and picks the quarter by signs that say little there, and
 * above 80 degrees the matrix is made anew from the angles at every step
 * ([2DFB]), so what is wrong stays. The jet turned by 10 to 30 degrees in one
 * step, at the worst by half a turn. Here, at 0x2E34 (after D200's place),
 * above 80 degrees only: the heading from its own two numbers, the pitch from
 * three instead of one, and the bank from the whole matrix under that heading,
 * so the angles make the same matrix again however near the vertical it is.
 * With both of the heading's numbers 0 the bank is 0 and the heading carries
 * the whole turn, as the game itself has it there.
 *
 * With the attitude right, another rule stood in the way. 0x259D lets the
 * pilot pull only what 8 G leaves over after the G of a level turn at this
 * bank (table 0x2D14), whatever the pitch: nothing at all from 84 to 96
 * degrees. Straight up or down the bank says only which way the wings point,
 * so a loop that went by the vertical at such a bank stopped there: the jet
 * hung on its nose with the stick held back until it hit the ground (the wrong
 * angles used to shake it loose after a step or two). A level turn's G holds
 * the weight, and less of it lies across the jet the steeper it flies, so at
 * 0x25BB, above 80 degrees, its share goes down with the cosine of the pitch,
 * from all of it at 80 degrees to none straight up or down. */
static uint16_t direction(int64_t s, int64_t k)  /* the angle with s as its sine and k as its cosine, in whole numbers (CORDIC); 10000h is a full turn */
{
    static const int32_t ARC[] = { 536870912, 316933406, 167458907, 85004756, 42667331, 21354465, 10679838, 5340245, 2670163, 1335087,
                                   667544, 333772, 166886, 83443, 41722, 20861, 10430, 5215 };      /* arc tangent of 2^-i; 2^32 is a full turn */
    uint32_t angle = 0;
    s *= 1 << 20; k *= 1 << 20;
    if (k < 0) { s = -s; k = -k; angle = 0x80000000u; }
    for (int i = 0; i < 18; i++) {
        const int64_t part = (int64_t)1 << i, sx = s / part, kx = k / part;
        if (s >= 0) { k += sx; s -= kx; angle += (uint32_t)ARC[i]; } else { k -= sx; s += kx; angle -= (uint32_t)ARC[i]; }
    }
    return (uint16_t)((angle + 0x8000u) >> 16);
}
static int64_t level_part(cpu_t *c, int64_t r[9])        /* the jet's matrix [2D94], and sixteen times the cosine of its pitch: the length of the heading's two numbers */
{
    int64_t level = 0;
    for (int i = 0; i < 9; i++) r[i] = (int16_t)ds_read16(c, (uint16_t)(0x2D94 + 2 * i));
    for (int64_t b = 1 << 20; b; b >>= 1) if ((level + b) * (level + b) <= 256 * (r[2] * r[2] + r[8] * r[8])) level += b;
    return level;
}
static int fix_d205_pull(machine_t *m)           /* 0x25BB: AX is the level turn's G, sixteen to one */
{
    cpu_t *c = &m->cpu;
    int64_t r[9];
    if (abs((int16_t)ds_read16(c, 0x2DF0)) <= 0x38E3) return 0;
    const int64_t level = level_part(c, r), most = 16 * 5690;                    /* the cosine of 80 degrees */
    if (level < most) c->r[R_AX] = (uint16_t)(c->r[R_AX] * level / most);
    return 0;
}
static int fix_d205_vertical(machine_t *m)       /* 0x2E34 */
{
    cpu_t *c = &m->cpu;
    int64_t r[9];
    if (abs((int16_t)ds_read16(c, 0x2DF0)) <= 0x38E3) return 0;
    const int64_t level = level_part(c, r);
    ds_write16(c, 0x2DF0, direction(-16 * r[5], level));
    if (!level) { ds_write16(c, 0x2DEE, direction(-r[6], r[0])); ds_write16(c, 0x2DF2, 0); return 0; }
    ds_write16(c, 0x2DEE, direction(r[2], r[8]));
    ds_write16(c, 0x2DF2, direction(r[2] * r[7] - r[8] * r[1], r[8] * r[0] - r[2] * r[6]));
    return 0;
}

/* D206, D208, D209. What moves or changes by a fixed step for every picture,
 * tied to time at the speed it has at eight pictures a second, a 486DX-33's, as
 * for D204 (owner, 30 December 2026: "I don't want anything playing too fast or
 * too slow"). The clock below counts eighths of a second from the picture
 * counter [3D8E] and the game's own rate [368E]; it repeats after 16 seconds,
 * a whole number of the eights and twos the smoke counts in. At eight pictures
 * a second every fix here leaves the original's code alone. */
static uint32_t effect_clock(cpu_t *c, uint32_t pictures)
{
    const uint32_t rate = ds_read16(c, 0x368E);
    return 8u * (ds_read16(c, 0x3D8E) % (16u * rate) + pictures) / rate;
}
static int effects_as_they_are(cpu_t *c) { const uint16_t rate = ds_read16(c, 0x368E); return rate == 0 || rate == 8; }
static uint16_t effect_steps(cpu_t *c) { return (uint16_t)(effect_clock(c, 1) - effect_clock(c, 0)); }

/* D206. 0x4958 lets the wreck of a shot-down aircraft rise and fall: the speed
 * [B782] goes down by 12 to -16, then the height [C62E] moves by it. */
static int fix_d206_fall(machine_t *m)           /* 0x4958 */
{
    cpu_t *c = &m->cpu;
    if (effects_as_they_are(c) || (int16_t)ds_read16(c, 0xC62E) <= 0) return 0;
    const int rate = ds_read16(c, 0x368E);
    int height = (int16_t)ds_read16(c, 0xC62E), speed = (int16_t)ds_read16(c, 0xB782);
    for (int at = 8 * (ds_read16(c, 0x3D8E) % rate), left = 8; left;) {         /* in parts of an eighth of a second: rate of them make one */
        const int in = at % rate, part = left < rate - in ? left : rate - in;
        if (!in && speed > -16) speed -= 12;
        height += speed * (in + part) / rate - speed * in / rate;
        at += part; left -= part;
    }
    ds_write16(c, 0xB782, (uint16_t)speed);
    ds_write16(c, 0xC62E, (uint16_t)height);
    return go_on_at(c, 0x4972);
}

/* D208. Sixteen puffs of smoke at 3A08 (east, north, height, age). 0x48B8, over
 * a burning target: every puff rises by 4 and drifts, and every eighth step a
 * new one starts and the others grow older. In 0x5852 a burning aircraft leaves
 * one every second step (0x5EBB), and without a burning target one goes out
 * every second step (0x5858). [3A88] is the last puff's number; nothing else
 * reads it, so it says here which one is next, whatever the rate does. */
#define PUFF(i, field) ((uint16_t)(0x3A08 + 8 * ((i) & 15) + (field)))
static void new_puff(cpu_t *c, uint16_t slot, uint16_t east, uint16_t north, uint16_t height)
{
    ds_write16(c, PUFF(slot, 0), east); ds_write16(c, PUFF(slot, 2), north); ds_write16(c, PUFF(slot, 4), height); ds_write16(c, PUFF(slot, 6), 0);
    for (uint16_t i = 0; i < 16; i++)
        if (i != (slot & 15) && ds_read16(c, PUFF(i, 0))) ds_write16(c, PUFF(i, 6), (uint16_t)(ds_read16(c, PUFF(i, 6)) + 1));
}
static int fix_d208_column(machine_t *m)         /* 0x48B8 */
{
    cpu_t *c = &m->cpu;
    const uint16_t target = ds_read16(c, 0x3D96);
    if (effects_as_they_are(c) || target == 0xFFFF) return 0;
    const uint32_t rate = ds_read16(c, 0x368E), n = ds_read16(c, 0x3D8E) % (16u * rate);
    const uint16_t up = (uint16_t)(32 * (n + 1) / rate - 32 * n / rate);         /* 32 a second, a little in every picture */
    for (uint16_t i = 0; i < 16; i++) ds_write16(c, PUFF(i, 4), (uint16_t)(ds_read16(c, PUFF(i, 4)) + up));
    for (uint32_t t = effect_clock(c, 0), end = effect_clock(c, 1); t < end; t++) {
        for (uint16_t i = 0; i < 16; i++) {
            const uint16_t height = ds_read16(c, PUFF(i, 4));
            ds_write16(c, PUFF(i, 2), (uint16_t)(ds_read16(c, PUFF(i, 2)) + (height >> 9 | (height & 0x8000 ? 0xFF80 : 0))));
        }
        if (t & 7) continue;
        const uint16_t slot = (uint16_t)((ds_read16(c, 0x3A88) + 1) & 15), at = (uint16_t)(0xB2D0 + 16 * target);
        new_puff(c, slot, ds_read16(c, at), ds_read16(c, (uint16_t)(at + 2)),
                 (uint16_t)(0x40 + 32 * (n + 1) / rate - 4 * (t + 1)));      /* where it is at the end of this picture */
        ds_write16(c, 0x3A88, slot);
    }
    return go_on_at(c, 0x4957);
}
static uint16_t even_steps(cpu_t *c) { return (uint16_t)((effect_clock(c, 1) + 1) / 2 - (effect_clock(c, 0) + 1) / 2); }
static int fix_d208_out(machine_t *m)            /* 0x5858 */
{
    cpu_t *c = &m->cpu;
    if (effects_as_they_are(c)) return 0;
    if (ds_read16(c, 0x3D96) == 0xFFFF) for (uint16_t n = even_steps(c); n; n--) {
        const uint16_t slot = (uint16_t)((ds_read16(c, 0x3A88) + 1) & 15);
        ds_write16(c, PUFF(slot, 0), 0); ds_write16(c, 0x3A88, slot);
    }
    return go_on_at(c, 0x5876);
}
static int fix_d208_trail(machine_t *m)          /* 0x5EBB: BX is the aircraft's place in its table */
{
    cpu_t *c = &m->cpu;
    if (effects_as_they_are(c)) return 0;
    const uint16_t n = even_steps(c), plane = c->r[R_BX];
    if (ds_read16(c, 0x3D96) != 0xFFFF) ds_write16(c, 0x3A88, (uint16_t)((ds_read16(c, 0x3A88) + n) & 15));      /* 0x5858 has done it otherwise */
    for (uint16_t k = n; k; k--)
        new_puff(c, (uint16_t)(ds_read16(c, 0x3A88) - k + 1), ds_read16(c, (uint16_t)(plane - 0x3E94)), ds_read16(c, (uint16_t)(plane - 0x3E92)), ds_read16(c, (uint16_t)(plane - 0x3E90)));
    return go_on_at(c, 0x5F20);
}
static int fix_d208_blast(machine_t *m)          /* 0xA2E3: AX is 1 towards 0 for an explosion's clock [9D3C], which runs for 16 steps */
{
    cpu_t *c = &m->cpu;
    if (effects_as_they_are(c)) return 0;
    const int left = abs((int16_t)ds_read16(c, 0x9D3C)), n = effect_steps(c);
    c->r[R_AX] = (uint16_t)((int16_t)c->r[R_AX] * (n < left ? n : left));
    return 0;
}
static int fix_d208_flame(machine_t *m)          /* 0xC4D0, 0xC5A4: the picture of a flame in the right display's camera */
{
    cpu_t *c = &m->cpu;
    if (effects_as_they_are(c)) return 0;
    const uint16_t at = (uint16_t)(c->r[R_BX] + 0x3A8E);
    ds_write16(c, at, (uint16_t)(ds_read16(c, at) + effect_steps(c)));
    return go_on_at(c, (uint16_t)(c->ip + 4));
}
static int fix_d208_pulse(machine_t *m)          /* 0xB2C2, 0xB380: the size of the seeker's cross (six) and bracket (seven) */
{
    cpu_t *c = &m->cpu;
    if (effects_as_they_are(c)) return 0;
    const int cross = c->ip == 0xB2C2;
    ds_write16(c, 0x430E, (uint16_t)((ds_read16(c, 0x430E) + effect_steps(c)) % (cross ? 6 : 7)));
    return go_on_at(c, cross ? 0xB2D3 : 0xB391);
}

/* D209. What blinks looks at the lowest bit of the picture counter, so it goes
 * on and off with every picture: 15 times a second here, 8 on a 486DX-33. Above
 * eight pictures a second it now changes eight times a second; below, once a
 * picture is all there is. Fourteen places: the stall warning, the marks of the
 * head-up display, the camera's messages, contacts on the displays and the
 * lamps of the gear and the bay doors. (Six more places are below.)
 * The mark on the map where a radar has detected you looks at the lowest bit
 * of the second's countdown [3D98] instead: the same rule with that number. */
int fixes_blink(uint16_t pictures, uint16_t rate)
{
    return rate <= 8 || !fixes_is_on("D209") ? pictures & 1 : (int)(8u * (pictures % (16u * rate)) / rate & 1);
}
static int fix_d209_test(machine_t *m)           /* test byte [3D8E], 1 */
{
    cpu_t *c = &m->cpu;
    if (ds_read16(c, 0x368E) <= 8) return 0;
    alu_logic(c, (uint32_t)fixes_blink(ds_read16(c, 0x3D8E), ds_read16(c, 0x368E)), 0);
    return go_on_at(c, (uint16_t)(c->ip + 5));
}
static int fix_d209_load(machine_t *m)           /* mov al, [3D8E] or [3D98], with "and ax, 1" next */
{
    cpu_t *c = &m->cpu;
    if (ds_read16(c, 0x368E) <= 8) return 0;
    const uint16_t counter = c->ip == 0x51F2 || c->ip == 0x523D ? 0x3D98 : 0x3D8E;
    c->r[R_AX] = (uint16_t)((c->r[R_AX] & 0xFF00) | fixes_blink(ds_read16(c, counter), ds_read16(c, 0x368E)));
    return go_on_at(c, (uint16_t)(c->ip + 3));
}

/* D210. What counts pictures to take its time, by the clock above: the stages of
 * the bay doors (0 to 2) and the landing gear (0 to 3), one each picture; the
 * seat that carries the pilot out; and four short waits that count down once a
 * picture: the camera's shutter [4222], the change of target [B2BA], the next
 * release of a weapon [43EC] and a key's repeat [2E0E]. */
static int fix_d210_stage(machine_t *m)          /* 0xD356, 0xD374: bay doors [9908]; 0xD3B1, 0xD3C5: gear [C09E] */
{
    cpu_t *c = &m->cpu;
    if (effects_as_they_are(c)) return 0;
    const int gear = c->ip >= 0xD3B1, more = c->ip == 0xD356 || c->ip == 0xD3B1, last = gear ? 3 : 2, steps = effect_steps(c);
    const uint16_t at = gear ? 0xC09E : 0x9908;
    const int from = (int16_t)ds_read16(c, at), to = more ? (from + steps > last ? last : from + steps) : (from < steps ? 0 : from - steps);
    if (steps) { m->fix_stage[gear].from = (int16_t)from; m->fix_stage[gear].at = ds_read16(c, 0x3D8E); m->fix_stage[gear].set = 1; }
    ds_write16(c, at, (uint16_t)to);
    return go_on_at(c, (uint16_t)(c->ip + 4));
}
static int seat_steps(cpu_t *c)                  /* eighths of a second that begin in this picture */
{
    const int rate = ds_read16(c, 0x368E), at = 8 * (ds_read16(c, 0x3D8E) % rate);
    return (at + 8 + rate - 1) / rate - (at + rate - 1) / rate;
}
static int fix_d210_seat(machine_t *m)           /* 0x23DC: [C09A] counts, and the seat's height [DEF6] gets 32 less the count, between -12 and 16 */
{
    cpu_t *c = &m->cpu;
    if (effects_as_they_are(c)) return 0;
    const int rate = ds_read16(c, 0x368E);
    int count = (int16_t)ds_read16(c, 0xC09A), rise = 0;
    for (int at = 8 * (ds_read16(c, 0x3D8E) % rate), left = 8; left;) {
        const int in = at % rate, part = left < rate - in ? left : rate - in;
        if (!in) count++;
        const int speed = 32 - count > 16 ? 16 : 32 - count < -12 ? -12 : 32 - count;
        rise += speed * (in + part) / rate - speed * in / rate;
        at += part; left -= part;
    }
    ds_write16(c, 0xC09A, (uint16_t)count);
    c->r[R_AX] = (uint16_t)rise;
    return go_on_at(c, 0x2400);
}
static int fix_d210_wreck(machine_t *m)          /* 0x2463: the empty jet blows up once, in one of the four pictures of counts 16 to 19 */
{
    cpu_t *c = &m->cpu;
    if (effects_as_they_are(c)) return 0;
    const int count = (int16_t)ds_read16(c, 0xC09A);
    return go_on_at(c, count >= 17 && count - seat_steps(c) < 17 ? 0x246C : 0x24BD);
}
static int fix_d210_wait(machine_t *m)           /* 0xA5F3, 0x98A1, 0xD186, 0x1FA2: dec word [n], when it is more than 0 */
{
    cpu_t *c = &m->cpu;
    if (effects_as_they_are(c)) return 0;
    const uint16_t at = seg_read16(c, c->seg[S_CS], (uint16_t)(c->ip + 2));
    const int left = (int16_t)ds_read16(c, at), steps = effect_steps(c);
    const int to = at == 0x4222 && left == 4 && steps ? 3 : left < steps ? 0 : left - steps;       /* the picture is judged at 3: never go past it */
    ds_write16(c, at, (uint16_t)to);
    return go_on_at(c, (uint16_t)(c->ip + 4));
}
static int fix_d210_judge(machine_t *m)          /* 0xA7B2: at 3 the picture just taken is judged; once, however long the shutter stays there */
{
    cpu_t *c = &m->cpu;
    if (effects_as_they_are(c) || ds_read16(c, 0x4222) != 3 || effect_steps(c)) return 0;
    return go_on_at(c, 0xAAAA);
}

/* D211. Your cannon fires a round in every second picture and an enemy's one in
 * every fourth: 7.5 and 3.75 a second at fifteen pictures, 4 and 2 on a
 * 486DX-33. The places for your rounds stop at 16 ([B198] = twice the pictures a
 * second, at most 16), so above eight pictures a second the oldest round was
 * also overwritten before its four seconds were over: at fifteen after 2.1, half
 * the cannon's reach. A round costs 40 / pictures a second, cut to a whole number:
 * 5 at eight (20 a second), 2 at fifteen (15 a second); here always 5. */
static int due(cpu_t *c, uint32_t every) { return (effect_clock(c, 1) + every - 1) / every != (effect_clock(c, 0) + every - 1) / every; }
static int faster(cpu_t *c) { return ds_read16(c, 0x368E) > 8; }
static int fix_d211_round(machine_t *m) { return faster(&m->cpu) ? go_on_at(&m->cpu, due(&m->cpu, 2) ? 0x47C8 : 0x48B5) : 0; }        /* 0x47BE */
static int fix_d211_place(machine_t *m)          /* 0x47D6: the picture counter's half, which picks the round's place */
{
    cpu_t *c = &m->cpu;
    if (!faster(c)) return 0;
    c->r[R_AX] = (uint16_t)((effect_clock(c, 0) + 1) / 2);
    return go_on_at(c, 0x47DB);
}
static int fix_d211_used(machine_t *m)           /* 0x4806: -40 over the pictures a second */
{
    if (!faster(&m->cpu)) return 0;
    m->cpu.r[R_AX] = (uint16_t)-5;
    return go_on_at(&m->cpu, 0x480E);
}
static int fix_d211_near(machine_t *m)           /* 0x9F5E: how close a round must pass to an aircraft, 17Ah / sqrt(4 (S + 2)); that made up for the number of rounds, which is now the one of S = 8 */
{
    if (!faster(&m->cpu)) return 0;
    m->cpu.r[R_AX] = 8;
    return go_on_at(&m->cpu, 0x9F61);
}
/* How far a round flies in a picture is 112 / pictures a second, an enemy's 224: 14 and 28 map units at eight, but 7 and 14 at fifteen, 105 and 210 a second,
 * and so short a step points 2 degrees wrong where 14 points 1. Now a round always has the step of eight pictures a second, and this picture's part of it. */
static int part_of_step(cpu_t *c, int step)
{
    const int rate = ds_read16(c, 0x368E), at = 8 * (ds_read16(c, 0x3D8E) % rate);
    return fixes_round_at(step * (at + 8), rate) - fixes_round_at(step * at, rate);
}
int fixes_round_at(int step_time, int rate) { const int n = 2 * step_time + rate, d = 2 * rate; return n >= 0 ? n / d : -((d - 1 - n) / d); }     /* the nearest whole number to step_time / rate */
static int fix_d211_fly(machine_t *m)            /* 0x4798: place += velocity, for east, south and height */
{
    cpu_t *c = &m->cpu;
    if (!faster(c)) return 0;
    for (int k = 0; k < 6; k += 2) {
        const uint16_t at = (uint16_t)(c->r[R_BX] - 0x1B86 + k);
        ds_write16(c, at, (uint16_t)(ds_read16(c, at) + part_of_step(c, (int16_t)ds_read16(c, (uint16_t)(at + 6)))));
    }
    return go_on_at(c, 0x47B0);
}
static int fix_d211_speed(machine_t *m) { if (!faster(&m->cpu)) return 0; m->cpu.r[R_AX] = 14; return go_on_at(&m->cpu, 0x482D); }       /* 0x4825 */
static int fix_d211_enemy_speed(machine_t *m) { if (!faster(&m->cpu)) return 0; m->cpu.r[R_AX] = 28; return go_on_at(&m->cpu, 0x5B9D); } /* 0x5B95 */
static uint16_t enemy_place(cpu_t *c) { return (uint16_t)((effect_clock(c, 1) + 127) % 128 / 4 & 3); }
static int fix_d211_enemy(machine_t *m) { return faster(&m->cpu) ? go_on_at(&m->cpu, due(&m->cpu, 4) ? 0x5B55 : 0x5B80) : 0; }        /* 0x5B4E */
static int fix_d211_enemy_place(machine_t *m)    /* 0x5B83, and 0x5879 where the place is emptied first */
{
    cpu_t *c = &m->cpu;
    if (!faster(c)) return 0;
    c->r[R_AX] = enemy_place(c);
    return go_on_at(c, c->ip == 0x5B83 ? 0x5B8C : 0x587F);
}
static int fixes_enemy_round_due(cpu_t *c) { return faster(c) && fixes_is_on("D211") ? due(c, 4) : !(ds_read16(c, 0x3D8E) & 3); }

/* D212. Every 128th picture an aircraft may take off from the nearest field
 * (0x4023), 1,024 pictures long the same radars rest (0x50DA): 8.5 and 68
 * seconds at fifteen pictures a second, 16 and 128 on a 486DX-33. An aircraft
 * taking off raises its nose at 21 degrees a second instead of 11 (0x5DEA). */
static int fix_d212_field(machine_t *m)          /* 0x4023 */
{
    cpu_t *c = &m->cpu;
    if (effects_as_they_are(c)) return 0;
    return go_on_at(c, ds_read16(c, 0x3D8E) % (16u * ds_read16(c, 0x368E)) ? 0x4096 : 0x402A);
}
static int fix_d212_which(machine_t *m)          /* 0x4038: every second time the other of two aircraft */
{
    cpu_t *c = &m->cpu;
    if (effects_as_they_are(c)) return 0;
    return go_on_at(c, ds_read16(c, 0x3D8E) / (16u * ds_read16(c, 0x368E)) & 1 ? 0x403F : 0x4045);
}
static int fix_d212_climb(machine_t *m)          /* 0x5DEA: an aircraft that has just left the ground raises its nose by 100h (1.4 degrees) in every picture */
{
    cpu_t *c = &m->cpu;
    if (effects_as_they_are(c)) return 0;
    const uint16_t nose = (uint16_t)(c->r[R_BX] - 0x3E84);
    ds_write16(c, nose, (uint16_t)(ds_read16(c, nose) + 0x800 / ds_read16(c, 0x368E)));
    return go_on_at(c, 0x5DEF);
}
static int fix_d212_radars(machine_t *m)         /* 0x50DA */
{
    cpu_t *c = &m->cpu;
    if (effects_as_they_are(c)) return 0;
    c->r[R_AX] = (uint16_t)(ds_read16(c, 0x3D8E) / (128u * ds_read16(c, 0x368E)));
    return go_on_at(c, 0x50E0);
}

/* D213. Your own missile gains a unit of speed in every second picture until it
 * has its full speed (0x6943). D1ACCEL does the same for the enemy's. */
static int fix_d213_gain(machine_t *m)           /* 0x6943 */
{
    cpu_t *c = &m->cpu;
    if (effects_as_they_are(c)) return 0;
    return go_on_at(c, due(c, 2) ? 0x694A : 0x6955);
}

/* D214. Turbulence, the lowered gear and damage push the jet by chance, anew in
 * every picture (0x2332). Above eight pictures a second a push now stays for an
 * eighth of a second, so the shaking is as fast and as strong as at eight. */
static int fix_d214_push(machine_t *m)           /* 0x2332 */
{
    cpu_t *c = &m->cpu;
    const uint16_t n = ds_read16(c, 0x3D8E), last = m->fix_push.at;
    if (!faster(c)) return 0;
    m->fix_push.at = n;
    if (effect_steps(c) || (uint16_t)(n - last) != 1) return 0;
    ds_write16(c, 0xDEB6, (uint16_t)(ds_read16(c, 0xDEB6) + m->fix_push.roll));
    ds_write16(c, 0xE472, (uint16_t)(ds_read16(c, 0xE472) + m->fix_push.pull));
    return go_on_at(c, 0x2355);
}
static int fix_d214_roll(machine_t *m) { m->fix_push.roll = m->cpu.r[R_AX]; return 0; }      /* 0x2340 */
static int fix_d214_pull(machine_t *m) { m->fix_push.pull = m->cpu.r[R_AX]; return 0; }      /* 0x2351 */

/* D215. The ring round something just detected and the beacon's ring grow by one
 * in every picture for a second: to 15 at fifteen pictures a second, to 8 on a
 * 486DX-33. Now they grow by eight a second. */
static int fix_d215_ring(machine_t *m)           /* 0xA4F0, 0xAD29: mov ax, [368E]; sub ax, [3D98] */
{
    cpu_t *c = &m->cpu;
    if (effects_as_they_are(c)) return 0;
    const int rate = ds_read16(c, 0x368E);
    c->r[R_AX] = (uint16_t)(8 * (rate - (int16_t)ds_read16(c, 0x3D98)) / rate);
    return go_on_at(c, (uint16_t)(c->ip + 7));
}
static int fix_d215_beacon(machine_t *m)         /* 0xB00E: [3D8E] mod [368E] */
{
    cpu_t *c = &m->cpu;
    if (effects_as_they_are(c)) return 0;
    const int rate = ds_read16(c, 0x368E);
    c->r[R_DX] = (uint16_t)(8 * (ds_read16(c, 0x3D8E) % rate) / rate);
    return go_on_at(c, 0xB016);
}

/* D216. The engine nears the throttle by a quarter of what is missing in a
 * second, cut to a whole percent in every picture, and by one percent more in
 * every picture (0x24E4): from nothing to full thrust in 7.2 seconds on a
 * 486DX-33, in 5.3 at fifteen pictures a second. */
static int fix_d216_thrust(machine_t *m)         /* 0x24E4 */
{
    cpu_t *c = &m->cpu;
    if (effects_as_they_are(c)) return 0;
    const int throttle = (int16_t)ds_read16(c, 0x2E0A);
    int thrust = (int16_t)ds_read16(c, 0xB19C);
    for (int n = effect_steps(c); n > 0; n--) {
        thrust += (throttle - thrust) / 4 / 8;
        if (throttle > thrust) thrust++;
    }
    if (thrust > throttle) thrust = throttle;
    ds_write16(c, 0xB19C, (uint16_t)thrust);
    c->r[R_AX] = (uint16_t)thrust; c->r[R_CX] = 4;
    return go_on_at(c, 0x2519);
}

/* D217. An aircraft gains 40 units of speed a second (0x5E09): 40 / pictures a
 * second, cut to a whole number, in every picture: 30 a second at fifteen. */
static int fix_d217_gain(machine_t *m)           /* 0x5E09 */
{
    cpu_t *c = &m->cpu;
    if (effects_as_they_are(c)) return 0;
    const int rate = ds_read16(c, 0x368E), at = ds_read16(c, 0x3D8E) % rate;
    c->r[R_AX] = (uint16_t)(40 * (at + 1) / rate - 40 * at / rate);
    return go_on_at(c, 0x5E11);
}

/* D218. A missile or bomb moves by whole map units in every picture: 4 x speed /
 * pictures a second, cut, then its part to the east and to the south, each to
 * the nearest (0x6C63). At fifteen pictures a second a missile of 900 knots
 * covers 46 units a second instead of 56, and flies up to 12 degrees beside its
 * heading instead of 5. Now the step is the one of eight pictures a second, and
 * what a picture leaves over is kept for the next (machine_t.fix_missile). */
static int fix_d218_step(machine_t *m)           /* 0x6C63: shl ax, 2; cdq; idiv [368E] */
{
    cpu_t *c = &m->cpu;
    if (effects_as_they_are(c)) return 0;
    c->r[R_AX] = (uint16_t)((int16_t)(uint16_t)(c->r[R_AX] << 2) / 8);
    return go_on_at(c, 0x6C6B);
}
static int missile_part(cpu_t *c, int32_t *left, int step)
{
    const int rate = ds_read16(c, 0x368E);
    const int32_t all = *left + fixes_round_at(8 * 65536 * step, rate);
    const int whole = fixes_round_at(all, 65536);
    *left = all - 65536 * whole;
    return whole;
}
static int fix_d218_east(machine_t *m)           /* 0x6C78: add [si+3C3A], ax */
{
    cpu_t *c = &m->cpu;
    const unsigned slot = c->r[R_SI] / 0x1C;
    if (effects_as_they_are(c) || slot >= 12) return 0;
    machine_missile *s = &m->fix_missile[slot];
    const uint16_t x = ds_read16(c, (uint16_t)(c->r[R_SI] + 0x3C3A)), y = ds_read16(c, (uint16_t)(c->r[R_SI] + 0x3C3C));
    if (s->x != x || s->y != y) s->left[0] = s->left[1] = 0;         /* another missile, or its first picture */
    c->r[R_AX] = (uint16_t)missile_part(c, &s->left[0], (int16_t)c->r[R_AX]);
    s->x = (uint16_t)(x + c->r[R_AX]); s->y = y;
    return 0;
}
static int fix_d218_south(machine_t *m)          /* 0x6C88: sub [si+3C3C], ax */
{
    cpu_t *c = &m->cpu;
    const unsigned slot = c->r[R_SI] / 0x1C;
    if (effects_as_they_are(c) || slot >= 12) return 0;
    machine_missile *s = &m->fix_missile[slot];
    c->r[R_AX] = (uint16_t)-missile_part(c, &s->left[1], -(int16_t)c->r[R_AX]);
    s->y = (uint16_t)(s->y - c->r[R_AX]);
    return 0;
}
void fixes_missile_left(const machine_t *m, unsigned slot, uint16_t x, uint16_t y, double left[2])
{
    left[0] = left[1] = 0;
    if (slot >= 12 || !fix_on("D218") || m->fix_missile[slot].x != x || m->fix_missile[slot].y != y) return;
    for (int k = 0; k < 2; k++) left[k] = m->fix_missile[slot].left[k] / 65536.0;
}

static int fix_d209_second(machine_t *m)         /* 0x6A67, 0x6A7D: test byte [3D8E], 2 */
{
    cpu_t *c = &m->cpu;
    if (!faster(c)) return 0;
    alu_logic(c, fixes_is_on("D209") ? effect_clock(c, 0) >> 1 & 1 : 0, 0);
    return go_on_at(c, (uint16_t)(c->ip + 5));
}
static int fix_d209_beep(machine_t *m) { return faster(&m->cpu) ? go_on_at(&m->cpu, due(&m->cpu, 4) ? 0x6A94 : 0x6AAD) : 0; }         /* 0x6A8D: the missile warning, every fourth picture */

/* D195. Damage bit 20h (fuel leak, 0x2530) drives cockpit lamp 0Fh (0x83E9),
 * whose descriptor at DS:3F8Ah (3F30h + 0Fh * 6) names panel element 9 (FIRE,
 * 24, 127) instead of element 10 (FUEL, defined at DS:4780h as 44, 127, 18x8
 * and otherwise unused). Point lamp 0Fh at element 10 as VGAME starts. */
static int fix_d195_fuel_lamp(machine_t *m)
{
    static const table_word w[] = { { 0x3F8A, 9, 10 } };
    return SET_TABLE_WORDS(m, w);
}

/* D196. Four weapon designations where the programs disagree with each other
 * and the manual's tables: "AGM-650" in START and END (VGAME has "AGM-65D"),
 * and "AGM-86A", "Fireeye" and "ISC B-1" in VGAME (START and END have "AGM-84A",
 * "FIREYE"/"Fireye" and "ISCB-1"). Fixed in memory inside each program's existing slots.
 * The flight never shows the first half of a weapon's name (only +0Ah of its 26-byte
 * record is read), so AGM-84A and ISCB-1 there change nothing on the screen. */
static int fix_d196_vgame(machine_t *m)
{
    static const table_word w[] = { { 0x36FC, 0x3638, 0x3438 }, { 0x37D6, 0x7965, 0x6579 }, { 0x37D8, 0x0065, 0x0000 },
                                    { 0x3818, 0x2043, 0x4243 }, { 0x381A, 0x2D42, 0x312D }, { 0x381C, 0x0031, 0x0000 } };
    return SET_TABLE_WORDS(m, w);
}
static int fix_d196_start(machine_t *m)
{
    static const table_word w[] = { { 0xA494, 0x2030, 0x2044 } };
    return SET_TABLE_WORDS(m, w);
}
static int fix_d196_end(machine_t *m)
{
    static const table_word w[] = { { 0x1240, 0x2030, 0x2044 } };
    return SET_TABLE_WORDS(m, w);
}

/* ---- Wave 2 of the fix plan: flight, navigation and displays. */
static uint8_t ds_read8(cpu_t *c, uint16_t at) { return mem_read8(c, phys(c->seg[S_DS], at)); }

/* D197. Fourteen misspelled towns on the theatres' maps. START reads a map's
 * names (START 0x54BB, 2EEh bytes at DD70, one after another) and hands them to
 * the flight and to END, so one place is enough: 0x7D71, the next routine START
 * calls, before anything uses a name. Some names change length, so the names
 * after them move and the table of their addresses (DC70, at most 128) is made
 * again. Every map has room for it (the fullest has 57 bytes to spare). */
static int fix_d197_towns(machine_t *m)          /* START 0x7D71, the terrain tables' entry */
{
    static const struct { const char *is, *should; } TOWN[] = {
        { "Stupsk", "Slupsk" }, { "Grossenhaim", "Grossenhain" }, { "Konmarno", "Komarno" }, { "Neuberg", "Neuburg" },
        { "Poznam", "Poznan" }, { "Kaiserlautern", "Kaiserslautern" }, { "Bruno", "Brno" }, { "Cunapua", "Cunagua" },
        { "Kildenstroy", "Kildinstroy" }, { "Sodanklya", "Sodankyla" }, { "Alakurtii", "Alakurtti" },
        { "Bandar Khomenyi", "Bandar Khomeini" }, { "Oaysumah", "Qaysumah" }, { "Pnom Penh", "Phnom Penh" },
    };
    enum { TEXT = 0xDD70, INDEX = 0xDC70, SIZE = 0x2EE };
    cpu_t *c = &m->cpu;
    char was[SIZE + 1], now[2 * SIZE + 32];
    unsigned n = 0, changed = 0;
    for (unsigned i = 0; i < SIZE; i++) was[i] = (char)ds_read8(c, (uint16_t)(TEXT + i));
    was[SIZE] = 0;
    memset(now, 0, sizeof now);
    for (unsigned i = 0; i < SIZE && n < SIZE; i += (unsigned)strlen(was + i) + 1) {
        const char *name = was + i;
        for (unsigned k = 0; k < sizeof TOWN / sizeof TOWN[0]; k++)
            if (!strcmp(name, TOWN[k].is)) { name = TOWN[k].should; changed = 1; break; }
        memcpy(now + n, name, strlen(name) + 1);
        n += (unsigned)strlen(name) + 1;
    }
    if (!changed) return 0;
    if (n > SIZE) now[SIZE - 1] = 0;
    for (unsigned i = 0, k = 1; i < SIZE; i++) {
        mem_write8(c, phys(c->seg[S_DS], (uint16_t)(TEXT + i)), (uint8_t)now[i]);
        if (!now[i] && k < 0x80) ds_write16(c, (uint16_t)(INDEX + 2 * k++), (uint16_t)(TEXT + i + 1));
    }
    return 0;
}
static void ds_write8(cpu_t *c, uint16_t at, uint8_t v) { mem_write8(c, phys(c->seg[S_DS], at), v); }

/* D119. With the navigation display up, Home and End (keypad 7 and 1 too)
 * take a minute off the mission clock or add one. Skip both sums. */
static int fix_d119_end(machine_t *m) { return go_on_at(&m->cpu, 0xD2D1); }
static int fix_d119_home(machine_t *m) { return go_on_at(&m->cpu, 0xD2D9); }

/* D120. The bearing to the next waypoint, and the step to the one after, are
 * worked out in the middle of drawing the main HUD (0x7F6B-0x7FEC). The
 * routine leaves before that without a cockpit (0x79EF) and in every view but
 * the forward one (0x7A97), and the small HUD has a bearing of its own that
 * never steps (0x8080). Send all three through the game's calculation, then
 * back to where each was going. */
static int fix_d120_bearing(machine_t *m) { return go_on_at(&m->cpu, 0x7F6B); }
static int fix_d120_small_hud(machine_t *m) { return go_on_at(&m->cpu, 0x7F75); }
static int fix_d120_back(machine_t *m)           /* 0x7FEF: the bearing is stored, its marker not begun */
{
    cpu_t *c = &m->cpu;
    if (ds_read16(c, 0xC0A6) || !ds_read16(c, 0x368C)) return go_on_at(c, 0x8140);
    if (!ds_read8(c, 0x294B)) return 0;
    c->r[R_AX] = ds_read16(c, 0xC0A4);
    return go_on_at(c, 0x80A3);
}

/* D124. A round that lands while an explosion is on the screen is judged at
 * the explosion (0xA101-0xA135). Judge it where it
 * landed: the explosion's place and timer wait on the stack, and come back
 * unless the round destroyed something, which moves the explosion there.
 * D159. The judging looks up the building at that spot (0xB850), and one that
 * is not on the target list is written into record 0 - the record that also
 * holds a designated building that is not on the list. Keep the player's.
 * The loop keeps nothing on the stack between rounds, so its depth tells what
 * is waiting: 4 words for D124, 5 for D159, D159's on top. */
static int round_words(cpu_t *c) { return (uint16_t)(c->r[R_BP] - 0x4A - c->r[R_SP]) / 2; }
static int fix_d124_own_place(machine_t *m)      /* 0xA101 */
{
    cpu_t *c = &m->cpu;
    if ((int16_t)ds_read16(c, 0x9D3C) <= 0) return 0;
    static const uint16_t place[3] = { 0xC0CC, 0xC0D6, 0xC0DC };
    const uint16_t round = (uint16_t)(12 * bp_read16(c, -0x24) + 0xE47A);
    for (int i = 0; i < 3; i++) {
        cpu_push16(c, ds_read16(c, place[i]));
        ds_write16(c, place[i], ds_read16(c, (uint16_t)(round + 2 * i)));
    }
    cpu_push16(c, ds_read16(c, 0x9D3C));
    ds_write16(c, 0x9D3C, 1);
    return go_on_at(c, 0xA123);
}
static int fix_d124_place_back(machine_t *m)     /* 0xA1DC: mov ax,[B198] */
{
    cpu_t *c = &m->cpu;
    if (round_words(c) != 4) return 0;
    const uint16_t timer = cpu_pop16(c), z = cpu_pop16(c), y = cpu_pop16(c), x = cpu_pop16(c);
    if (ds_read16(c, 0x9D3C) != 0x10) {          /* 0x10: the round destroyed something */
        ds_write16(c, 0xC0CC, x); ds_write16(c, 0xC0D6, y); ds_write16(c, 0xC0DC, z);
        ds_write16(c, 0x9D3C, timer);
    }
    c->r[R_AX] = ds_read16(c, 0xB198);
    return go_on_at(c, 0xA1DF);
}
static const uint16_t D159_KEPT[5] = { 0xB2D0, 0xB2D2, 0xB2DC, 0x3D96, 0x9D3E };
static int fix_d159_keep(machine_t *m)           /* 0xA123: imul bx,[bp-24h],0Ch */
{
    cpu_t *c = &m->cpu;
    if (ds_read16(c, 0x3D94)) return 0;          /* record 0 is not the designated target */
    for (int i = 0; i < 5; i++) cpu_push16(c, ds_read16(c, D159_KEPT[i]));
    c->r[R_BX] = (uint16_t)(12 * bp_read16(c, -0x24));
    return go_on_at(c, 0xA127);
}
static int fix_d159_put_back(machine_t *m)       /* 0xA1D9: inc word [bp-24h] */
{
    cpu_t *c = &m->cpu;
    const int words = round_words(c);
    if (words != 5 && words != 9) return 0;
    uint16_t was[5];
    for (int i = 4; i >= 0; i--) was[i] = cpu_pop16(c);
    if (ds_read16(c, 0xB2D0) != was[0] || ds_read16(c, 0xB2D2) != was[1]) {      /* another building was looked at */
        for (int i = 0; i < 3; i++) ds_write16(c, D159_KEPT[i], was[i]);
        /* [3D96] is the target that smokes: 0 now means that the other
         * building was destroyed, and record 0 no longer says where it is. */
        if (!ds_read16(c, 0x3D96)) ds_write16(c, 0x3D96, 0xFFFF);
        else if (!was[3]) ds_write16(c, 0x3D96, 0);
        ds_write16(c, 0x9D3E, was[4]);           /* the designated target was not destroyed */
    }
    const uint16_t at = (uint16_t)(c->r[R_BP] - 0x24);
    seg_write16(c, c->seg[S_SS], at, (uint16_t)(seg_read16(c, c->seg[S_SS], at) + 1));
    return go_on_at(c, 0xA1DC);
}

/* D126. The catapult asks only whether a deck is below ([C0CE], its height).
 * Also ask whether the jet stands on it. */
static int fix_d126_on_deck(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t deck = ds_read16(c, 0xC0CE);
    return deck && ds_read16(c, 0x2DF4) != deck ? go_on_at(c, 0x2060) : 0;
}

/* D127. The nose drop below stall speed is a fixed amount per step. Scale it
 * to 8 steps a second, the rate the owner approved (fix plan, question 3). */
static int fix_d127_rate(machine_t *m)           /* 0x297E: shr ax,cl */
{
    cpu_t *c = &m->cpu;
    const uint32_t s = ds_read16(c, 0x368E), drop = c->r[R_AX] >> (c->r[R_CX] & 0x1F);
    c->r[R_AX] = (uint16_t)(s ? (drop * 8 + s / 2) / s : drop);
    return go_on_at(c, 0x2980);
}

/* D128. Height above the deck is shifted without its sign on the way to the
 * glide slope bar. Only the carrier's path comes here; a runway's height is
 * unsigned and stays so. */
static int fix_d128_below_deck(machine_t *m)
{
    cpu_t *c = &m->cpu;
    if (c->r[R_CX] >= 0x80) return 0;
    c->r[R_CX] = 0xFFFF;                         /* (height - 80h) >> 7 for every height below the deck */
    return go_on_at(c, 0x9814);
}

/* D129. A parked jet counts once in 16 frames and the flight ends above
 * 16 / S, so the wait shrinks as the machine gets faster. End it two seconds
 * after the message, which comes with count 1 (fix plan, question 4). */
static int fix_d129_wait(machine_t *m)
{
    cpu_t *c = &m->cpu;
    c->r[R_AX] = (uint16_t)(1 + (ds_read16(c, 0x368E) + 4) / 8);
    return go_on_at(c, 0x4260);
}

/* D130. (set height - height) * 16 - climb rate overflows 16 bits when the
 * jet is 2,048 feet or more from the set height, and turns round. The limits
 * that follow are EC00h and 0C00h; apply them to the true sum. */
static int fix_d130_true_sum(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const int32_t want = (ds_read16(c, 0x3684) - ds_read16(c, 0x2DF4)) * 16 - (int16_t)ds_read16(c, 0x98F6);
    if (want >= -32768 && want <= 32767) return 0;
    c->r[R_AX] = want < 0 ? 0xEC00 : 0x0C00;
    return go_on_at(c, 0x229C);
}

/* D132. The map's fuel estimate for a leg of [bp-1Ah] steps of 8 seconds is
 * (throttle squared / 1000 + leak) * 5 a step. The engine burns throttle
 * squared / 1000 + 2 + leak every two seconds, and with the throttle closed
 * nothing, or the leak alone with D142. AX is throttle squared / 1000 here
 * and CX the leak. */
static int fix_d132_true_burn(machine_t *m)
{
    cpu_t *c = &m->cpu;
    uint32_t burn = (uint32_t)c->r[R_AX] + 2 + c->r[R_CX];
    if (!ds_read16(c, 0x2E0A)) burn = fix_on("D142") ? c->r[R_CX] : 0;
    burn *= 4u * bp_read16(c, -0x1A);
    c->r[R_AX] = (uint16_t)(burn > 0x7FFF ? 0x7FFF : burn);
    return go_on_at(c, 0x90E4);
}

/* D133. LOCK for the laser-guided bomb (class 1Ch) reads the depth of the last
 * point drawn, [DEBE] (cells / 8, negative ahead), which keeps its old value
 * while the target is out of view. The range test then gets the distance, as
 * the game measures it (0xC6B3), in the same 56 cells a unit; and "ahead"
 * becomes 22.5 degrees off the nose, the limit of the bomb's own steering
 * (0x7286), from the bearing the routine has just worked out. */
static int fix_d133_range(machine_t *m)          /* 0xA3B2 */
{
    cpu_t *c = &m->cpu;
    if (bp_read16(c, -0x20) != 0x1C || ds_read16(c, 0x4A10) != 0xFFFF) return 0;
    const uint16_t target = (uint16_t)(16 * ds_read16(c, 0x3D94));
    int32_t dx = (int16_t)(ds_read16(c, 0xC0D0) - ds_read16(c, (uint16_t)(target + 0xB2D0)));
    int32_t dy = (int16_t)(ds_read16(c, 0xC0DE) - ds_read16(c, (uint16_t)(target + 0xB2D2)));
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    c->r[R_AX] = (uint16_t)((dx > dy ? dx + dy / 2 : dy + dx / 2) / 56);
    return go_on_at(c, 0xA3BB);
}
static int fix_d133_ahead(machine_t *m)          /* 0xA3EA */
{
    cpu_t *c = &m->cpu;
    const int off = (int16_t)(ds_read16(c, 0x952E) - ds_read16(c, 0x2DEE));
    return go_on_at(c, off > -0x1000 && off < 0x1000 ? 0xA3F1 : 0xA457);
}

/* D141. A parked jet's ground height is taken from the field nearest the
 * player. Take it from the jet's own field, the first word of its record. */
static int fix_d141_own_field(machine_t *m)
{
    cpu_t *c = &m->cpu;
    c->r[R_SI] = ds_read16(c, (uint16_t)(c->r[R_BX] + 0xC16A));
    return go_on_at(c, 0x6156);
}

/* D142. With the throttle closed the whole fuel step is skipped, the leak
 * (damage bit 20h, [C5F4] every two seconds) with it. */
static int fix_d142_leak(machine_t *m)
{
    cpu_t *c = &m->cpu;
    if (ds_read16(c, 0x2E0A) || !(ds_read16(c, 0x3664) & 0x20)) return 0;
    ds_write16(c, 0x3666, (uint16_t)(ds_read16(c, 0x3666) - ds_read16(c, 0xC5F4)));
    return go_on_at(c, 0x2555);
}

/* D143. The fuel bar's running total goes far below nothing, wraps and is
 * drawn full. Stop it at empty. */
static int fix_d143_floor(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t left = bp_read16(c, -6);
    seg_write16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] - 6), left > c->r[R_AX] ? (uint16_t)(left - c->r[R_AX]) : 0);
    return go_on_at(c, 0x91F0);
}

/* D146. "Drop supplies now" asks whether station 0 holds anything. Ask whether
 * any of the four holds the supplies, store type 18. */
static int fix_d146_supplies(machine_t *m)
{
    cpu_t *c = &m->cpu;
    for (uint16_t s = 0; s < 4; s++)
        if (ds_read16(c, (uint16_t)(0x3670 + 4 * s)) == 18 && ds_read16(c, (uint16_t)(0x3672 + 4 * s)))
            return go_on_at(c, 0xB08A);
    return go_on_at(c, 0xB091);
}

/* D155. The player's weapons fly in slots 8 to 11; the camera picture tests
 * for "above 8", twice. */
static int fix_d155_picture(machine_t *m) { return ds_read16(&m->cpu, 0xB07C) == 8 ? go_on_at(&m->cpu, 0xA822) : 0; }
static int fix_d155_window(machine_t *m) { return ds_read16(&m->cpu, 0xB07C) == 8 ? go_on_at(&m->cpu, 0xB450) : 0; }

/* D158. Both clock routines add the take-off hour to the hours flown and never
 * go back to 00. The text at [98A6] holds just the two digits here. */
static int fix_d158_midnight(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const int tens = ds_read8(c, 0x98A6) - '0', ones = ds_read8(c, 0x98A7) - '0';
    if (tens < 0 || tens > 9 || ones < 0 || ones > 9 || 10 * tens + ones < 24) return 0;
    const int hour = (10 * tens + ones) % 24;
    ds_write8(c, 0x98A6, (uint8_t)('0' + hour / 10));
    ds_write8(c, 0x98A7, (uint8_t)('0' + hour % 10));
    return 0;
}

/* D162. A parachute's offset from the eye (0xBB0D) is scaled and cut to 16
 * bits, so a far one is drawn as a near one. Its own test of the range looks
 * at the cut value. Do the sum in full - 100000h turns the map's y round, not
 * the 1000000h written at 0xBB50 - and draw it only when it fits. Q11 did this
 * for every model with the wrong constant and hid them all. */
static uint32_t ds_read32(cpu_t *c, uint16_t at) { return ds_read16(c, at) | (uint32_t)ds_read16(c, (uint16_t)(at + 2)) << 16; }
static int fix_d162_range(machine_t *m)          /* 0x9E41: the arguments are pushed, all but the model */
{
    cpu_t *c = &m->cpu;
    const int outside = ds_read16(c, 0xC0A6) & 0x80;
    uint16_t arg[9];
    for (int i = 0; i < 9; i++) arg[i] = seg_read16(c, c->seg[S_SS], (uint16_t)(c->r[R_SP] + 2 * i));
    int64_t dx = (int32_t)((arg[0] | (uint32_t)arg[1] << 16) - ds_read32(c, outside ? 0xB2B4 : 0xBA3C));
    int64_t dy = (int32_t)((arg[2] | (uint32_t)arg[3] << 16) + ds_read32(c, outside ? 0xB77E : 0xC056) - 0x100000u);
    const int shift = (int16_t)arg[8] - (ds_read8(c, 0x294B) ? 2 : 3);
    if (shift > 0) { dx *= 1 << shift; dy *= 1 << shift; }
    else { dx >>= -shift; dy >>= -shift; }
    if (dx > -0x7FFF && dx < 0x7FFF && dy > -0x7FFF && dy < 0x7FFF) return 0;
    c->r[R_SP] = (uint16_t)(c->r[R_SP] + 18);
    return go_on_at(c, 0x9E49);
}

/* D125 and D167. The game knows one good way to tell that something is inside
 * a mountain: it draws the picture, and a model that surrounds the eye marks
 * it ([C6B2]). Run that same pass (0x03CE to 0x04B1) with the eye anywhere,
 * draw nothing, take the mark and put everything back: memory, registers and
 * clock are exactly as before. The routines left out only draw or copy
 * pictures. `mountains` leaves out what is not one (type flag 10h) and
 * everything that moves. Returns 1 or 0, and -1 if the pass did not finish. */
typedef struct { uint32_t x, y; uint16_t z, yaw, pitch, bank; int mountains; } scene_eye;
enum { SCENE_MEMORY = 0xA0000 };
static F117_TLS uint8_t *scene_kept;
/* The game's own first two tests of a model (120A:00CF: its range, 02B2: its
 * reach), asked before the object is placed: a model that fails either is never
 * contact, whatever the rest of its drawing finds. Most are far too far away, and
 * leaving them out saves over half of a check's time. The object is [E476], its
 * type as drawn at bp-14h, the camera's place [49AC] and its matrix 7B28. */
static int scene_out_of_reach(cpu_t *c)
{
    const uint16_t object = ds_read16(c, 0xE476), word = ds_read16(c, (uint16_t)(0x0510 + 2 * (bp_read16(c, -0x14) & 0x7F)));
    const uint16_t library = (word >> 8) & 0x7F, model = word & 0x7F;
    if (!library || (library & 4)) return 0;     /* not drawn as this one model */
    const uint16_t seg = ds_read16(c, (uint16_t)(0xB78A + 2 * library));
    if (seg_read16(c, seg, 0) <= model) return 0;
    const int32_t at[3] = { (int16_t)(ds_read16(c, object) - ds_read16(c, 0x49AC)),
        (int16_t)(ds_read16(c, (uint16_t)(object + 4)) - ds_read16(c, 0x49B0)),
        (int16_t)(ds_read16(c, 0x49AE) - ds_read16(c, (uint16_t)(object + 2))) };
    int32_t eye[3];                              /* the high words the tests use */
    for (int k = 0; k < 3; k++) {
        uint32_t sum = 0;
        for (int r = 0; r < 3; r++) sum += (uint32_t)(at[r] * (int16_t)ds_read16(c, (uint16_t)(0x7B28 + 6 * r + 2 * k)));
        eye[k] = (int16_t)(sum >> 16);
        if (eye[k] == -0x8000) return 0;
    }
    const int32_t depth = abs(eye[2]);
    uint16_t level = seg_read16(c, seg, (uint16_t)(2 * model + 2));
    int n = 0;
    while (depth > seg_read16(c, seg, level)) { level = (uint16_t)(level + 4); if (++n == 8) return 0; }
    const int32_t own = seg_read16(c, seg, seg_read16(c, seg, (uint16_t)(level + 2)));
    if (own >= 0x2000) return 0;
    if (own <= depth) return 1;
    const int32_t reach = 2 * eye[2] + own;
    return reach < 0 || abs(eye[0]) > reach + 1 || abs(eye[1]) > reach + 1;
}
/* The pass: every address is looked at before its instruction runs. The matched routines (proven equal to the original's) take most of the steps; what they call comes
 * back here, and two are left to the original's instructions because something inside them is left out: 03CE, which also ends the pass, and the model's own 120A:00CF. */
static F117_TLS struct { uint16_t cs; int mountains, left, found, matched; } scene_pass;
static int scene_leave_out(cpu_t *c)             /* at 0689: this object need not be placed */
{
    return (scene_pass.mountains && !(ds_read8(c, (uint16_t)(0x960 + (ds_read8(c, (uint16_t)(ds_read16(c, 0xE476) + 6)) & 0x7F))) & 0x10)) || scene_out_of_reach(c);
}
static int scene_pass_run(machine_t *m)
{
    cpu_t *c = &m->cpu;
    while (scene_pass.left-- > 0) {
        if (m->trap_on && c->ip == m->trap_ip && c->r[R_SP] == m->trap_sp && c->seg[S_CS] == m->trap_cs) return RUN_TRAP;
        const uint16_t seg = (uint16_t)(c->seg[S_CS] - scene_pass.cs), ip = c->ip;
        if (!seg) {
            if (ip == 0x04B1) { scene_pass.found = (ds_read16(c, 0xC6B2) & 0xFF) != 0; break; }
            if (ip == 0x04C7 || ip == 0x1450 || ip == 0x1AE9 || ip == 0x886A || (scene_pass.mountains && ip == 0x983E)) {
                c->ip = cpu_pop16(c);
                continue;
            }
            if (ip == 0x0689 && scene_leave_out(c)) { c->ip = 0x06A9; continue; }
        } else if (seg == 0x1E42 || seg == 0x114A || (seg == 0x120A && ip == 0x0F97)) {
            c->ip = cpu_pop16(c);
            c->seg[S_CS] = cpu_pop16(c);
            c->r[R_AX] = 0;
            continue;
        } else if (seg == 0x120A && ip == 0x0190) { c->ip = 0x019F; continue; }
        if (scene_pass.matched && !(seg == 0 ? ip == 0x03CE : seg == 0x120A && ip == 0x00CF) && recomp_matched_step(m)) continue;
        if (cpu_step(c)) break;
    }
    scene_pass.left = 0;
    return RUN_SLICE;
}
static int scene_pass_start(machine_t *m, int matched)
{
    static const recomp_own_run own = { scene_pass_run, scene_leave_out };
    cpu_t *c = &m->cpu;
    const uint8_t trap = m->trap_on;
    const recomp_own_run *outer = recomp_own;
    scene_pass.left = 1000000; scene_pass.found = -1; scene_pass.matched = matched;
    m->trap_on = 0;
    c->stop_at = UINT64_MAX;                     /* nothing is due in the pass: the matched routines need not leave room */
    recomp_own = &own;
    scene_pass_run(m);
    recomp_own = outer;
    m->trap_on = trap;
    return scene_pass.found;
}
/* F117_CONTACT_CHECK=1: the pass again with the original's instructions alone; the answer, all memory and the registers must be the same. */
static F117_TLS uint8_t *scene_checked;          /* the memory the pass started from, and the one it ended with */
static void scene_check_keep(const cpu_t *c)
{
    if (!scene_checked) scene_checked = malloc(2 * SCENE_MEMORY);
    if (scene_checked) memcpy(scene_checked, c->mem, SCENE_MEMORY);
}
static void scene_pass_check(machine_t *m, const cpu_t *start, int found)
{
    static F117_TLS unsigned checked, wrong;
    cpu_t *c = &m->cpu;
    if (!scene_checked) return;
    const cpu_t after = *c;
    uint8_t *const mem = scene_checked + SCENE_MEMORY;
    memcpy(mem, c->mem, SCENE_MEMORY);
    memcpy(c->mem, scene_checked, SCENE_MEMORY);
    *c = *start;
    const int plain = scene_pass_start(m, 0);
    const int bad = plain != found || memcmp(mem, c->mem, SCENE_MEMORY) || memcmp(after.r, c->r, sizeof c->r) || memcmp(after.seg, c->seg, sizeof c->seg) || after.ip != c->ip || after.flags != c->flags ||
                    after.icount != c->icount;
    if (bad && wrong++ < 10) {
        uint32_t k = 0;
        while (k < SCENE_MEMORY && mem[k] == c->mem[k]) k++;
        fprintf(stderr, "[contact-check] DIFFERENT: answer %d and %d, first byte %05X, clock %llu and %llu, ip %04X and %04X, flags %04X and %04X\n", found, plain, (unsigned)k,
                (unsigned long long)(after.icount - start->icount), (unsigned long long)(c->icount - start->icount), after.ip, c->ip, after.flags, c->flags);
    }
    if (++checked % 100 == 0) fprintf(stderr, "[contact-check] %u passes, %u differ\n", checked, wrong);
}
static int scene_contact(machine_t *m, const scene_eye *eye)
{
    cpu_t *c = &m->cpu;
    if (!scene_kept && !(scene_kept = malloc(SCENE_MEMORY))) return -1;
    const cpu_t kept = *c;
    const uint16_t cs = c->seg[S_CS];
    memcpy(scene_kept, c->mem, SCENE_MEMORY);
    ds_write16(c, 0xC0A6, 0);                    /* the forward view */
    ds_write16(c, 0x262A, 0);
    ds_write16(c, 0x7D8E, 0);
    ds_write16(c, 0xC6B2, 0);
    uint16_t yaw = eye->yaw, pitch = eye->pitch, bank = eye->bank;
    if ((int16_t)pitch > 0x4000 || (int16_t)pitch < -0x4000) {
        pitch = (uint16_t)(0x8000 - pitch); yaw = (uint16_t)(yaw + 0x8000); bank = (uint16_t)(0x8000 - bank);
    }
    ds_write16(c, 0xE478, yaw); ds_write16(c, 0xC0A8, pitch); ds_write16(c, 0xB79C, bank);
    ds_write16(c, 0xB2B4, (uint16_t)eye->x); ds_write16(c, 0xB2B6, (uint16_t)(eye->x >> 16));
    ds_write16(c, 0xB77E, (uint16_t)eye->y); ds_write16(c, 0xB780, (uint16_t)(eye->y >> 16));
    ds_write16(c, 0xB788, eye->z);
    const uint16_t lines = !ds_read16(c, 0x368C) ? 0xC8 : ds_read16(c, 0x2E08) ? 0x6B : 0x5B;
    const uint16_t arg[14] = { lines, 0x140, 0, 0, (int16_t)eye->z < 0 ? 0xFFFF : 0, eye->z,
        (uint16_t)(eye->y >> 16), (uint16_t)eye->y, (uint16_t)(eye->x >> 16), (uint16_t)eye->x,
        bank, pitch, (uint16_t)-yaw, 0x37A8 };
    for (int i = 0; i < 14; i++) cpu_push16(c, arg[i]);
    c->ip = 0x03CE;
    c->flags &= (uint16_t)~F_IF;
    scene_pass.cs = cs; scene_pass.mountains = eye->mountains;
    static int check = -1;
    if (check < 0) check = getenv("F117_CONTACT_CHECK") != NULL;
    const cpu_t start = *c;
    if (check) scene_check_keep(c);
    const int found = scene_pass_start(m, 1);
    if (check) scene_pass_check(m, &start, found);
    memcpy(c->mem, scene_kept, SCENE_MEMORY);
    *c = kept;
    return found;
}

/* D125. In an outside view the mark belongs to the camera and is ignored
 * (0x42E5), and nothing looks at the jet. Ask at the jet's own place; the game
 * then does what it does in the cockpit: a crash, or 500 feet up in the easier
 * flight mode. Not after an ejection: the empty jet's ground crash is left out
 * too (0x429B). */
static int fix_d125_outside(machine_t *m)        /* 0x42DE */
{
    cpu_t *c = &m->cpu;
    if (!(ds_read16(c, 0xC0A6) & 0x80) || (ds_read8(c, 0x9F96) & 1)) return 0;      /* bit 0: D173's */
    if (ds_read16(c, 0xC09A) || ds_read16(c, 0x2E0C)) return go_on_at(c, 0x4326);
    const scene_eye eye = { ds_read32(c, 0xBA3C), ds_read32(c, 0xC056), (uint16_t)(ds_read16(c, 0x2DF4) + 0x18),
        ds_read16(c, 0x2DEE), ds_read16(c, 0x2DF0), ds_read16(c, 0x2DF2), 0 };
    return go_on_at(c, scene_contact(m, &eye) > 0 ? 0x42EC : 0x4326);
}

/* D167. The mountain check for missiles (0x6CC6) and other aircraft (0x5E55)
 * is a routine of its own, 0x78FD(x, y, z), that misses the last object of
 * every map square, whole kinds of mountain and all but the finest map level.
 * Answer it with the picture's check. */
static int fix_d167_mountain(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t ss = c->seg[S_SS], sp = c->r[R_SP];
    const scene_eye eye = { (uint32_t)(int32_t)(int16_t)seg_read16(c, ss, (uint16_t)(sp + 2)) << 5,
        (uint32_t)(0x8000 - (int32_t)(int16_t)seg_read16(c, ss, (uint16_t)(sp + 4))) << 5,
        seg_read16(c, ss, (uint16_t)(sp + 6)), 0, 0, 0, 1 };
    const int found = scene_contact(m, &eye);
    if (found < 0) return 0;
    ds_write16(c, 0xC6B2, found ? 0x80 : 0);
    const uint16_t back = cpu_pop16(c);
    return go_on_at(c, back);
}

/* D173. Near a carrier the ground is the deck, 128 feet up, for a jet at any
 * height: from below it is lifted onto the deck. Let the deck carry only a
 * jet that is at deck height or was one step before (the flight record keeps
 * the last 16 heights). Lower, the ground is the sea and the ship is solid.
 * The game's contact check never finds the ship (its models carry no solid
 * flag), so its outline is here: all eight theatres with a carrier draw one
 * ship, some turned round, and what is the same both ways is, in cells of
 * 1/64 km, a hull of 4.5 x 26 to each side below 112 feet and a deck edge of
 * 7.5 x 30 above. Contact is bit 0 of the game's own mark [9F96], whose bit
 * 7 means "the eye is inside a model"; the game's check then does the rest. */
static int fix_d173_deck(machine_t *m)           /* 0x4109: [C0CE] = 80h */
{
    cpu_t *c = &m->cpu;
    const uint16_t before = (uint16_t)(((ds_read16(c, 0x3D8E) - 1) & 15) * 16);
    if (ds_read16(c, 0x2DF4) >= 0x80 || ds_read16(c, (uint16_t)(before + 0xB09C)) >= 0x80) return 0;
    if (ds_read16(c, 0xC09A) || ds_read16(c, 0x2E0C)) return 0;
    return go_on_at(c, 0x410F);
}
static int fix_d173_hull(machine_t *m)           /* 0x41C0: the jet is inside the field's rectangle */
{
    cpu_t *c = &m->cpu;
    const uint16_t site = (uint16_t)(ds_read16(c, 0xE00C) << 4);
    if (!(ds_read8(c, (uint16_t)(site + 0xB2D7)) & 2) || ds_read16(c, 0xC0CE)) return 0;
    const int32_t x = (int32_t)ds_read32(c, 0xBA3C) - (int32_t)ds_read16(c, (uint16_t)(site + 0xB2D0)) * 32;
    const int32_t y = 0x8000 * 32 - (int32_t)ds_read32(c, 0xC056) - (int32_t)ds_read16(c, (uint16_t)(site + 0xB2D2)) * 32;
    const int edge = ds_read16(c, 0x2DF4) >= 0x70;
    if (abs(x) <= (edge ? 240 : 144) && abs(y) <= (edge ? 960 : 832)) ds_write8(c, 0x9F96, (uint8_t)(ds_read8(c, 0x9F96) | 1));
    return go_on_at(c, 0x41B5);                  /* outside the field: no ground but the sea */
}
static int fix_d173_contact(machine_t *m)        /* 0x42E5: contact; an outside view ignores a model's */
{
    cpu_t *c = &m->cpu;
    const uint8_t mark = ds_read8(c, 0x9F96);
    if (!(mark & 1)) return 0;
    ds_write8(c, 0x9F96, (uint8_t)(mark & ~1));
    return go_on_at(c, 0x42EC);
}

/* ---- Wave 3 of the fix plan: scoring, screens, start-up and sound. */

/* D134. Map cells share one object list, and destroying an object sets bit 7
 * of its type there (0x0FB1), so its copies elsewhere carry the mark too.
 * The hit code then counts and logs type + 80h, and a building that is not on
 * the target list goes into record 0 that way (0xB8E7). Count, log and record
 * the plain type. 0x792E keeps the mark: it tells a building already
 * destroyed from one that is not. */
static int fix_d134_count(machine_t *m)          /* 0x74D0: the hit's counter and its log entry's type */
{
    cpu_t *c = &m->cpu;
    const uint16_t type = ds_read16(c, c->r[R_BX]);
    if (type & 0xFF00 || !(type & 0x80)) return 0;
    c->r[R_SI] = type & 0x7F;
    ds_write8(c, (uint16_t)(c->r[R_SI] + 0xC0E6), (uint8_t)(ds_read8(c, (uint16_t)(c->r[R_SI] + 0xC0E6)) + 1));
    cpu_push16(c, c->r[R_SI]);
    return go_on_at(c, 0x74D8);
}
static int fix_d134_record(machine_t *m)         /* 0xB8E7: mov ax,[bx] */
{
    cpu_t *c = &m->cpu;
    const uint16_t type = ds_read16(c, c->r[R_BX]);
    if (type & 0xFF00 || !(type & 0x80)) return 0;
    c->r[R_AX] = type & 0x7F;
    return go_on_at(c, 0xB8E9);
}
/* The satellite map gives the marked type to the model drawer, which has no
 * such model and draws nothing: right for the building that was destroyed,
 * wrong for its copies. A copy has no entry in the table of replaced objects. */
static int fix_d134_map(machine_t *m)            /* 0x12AA: sub ah,ah, the type in AL */
{
    cpu_t *c = &m->cpu;
    if (!(c->r[R_AX] & 0x80)) return 0;
    const uint8_t key[4] = { (uint8_t)ds_read16(c, 0xE328), (uint8_t)bp_read16(c, -0x0A),
                             (uint8_t)bp_read16(c, -0x0C), (uint8_t)bp_read16(c, -0x0E) };
    const int n = ds_read16(c, 0x9932);
    for (int i = 0; i < n + d34_n; i++) {
        int same = 1;
        for (int k = 0; k < 4 && same; k++)
            same = (i < n ? ds_read8(c, (uint16_t)(0xB79E + 5 * i + k)) : d34_ext[i - n][k]) == key[k];
        if (same) return 0;
    }
    set_r8(c, R_AL, (uint8_t)(c->r[R_AX] & 0x7F));
    return 0;
}

/* D137. Leaving the world screen writes the pilots' table to disk before the
 * choices made there, which are in the flying pilot's own record, have been
 * copied to it. Copy the three: theatre, tension and mission type. */
static int fix_d137_choices(machine_t *m)        /* START 0x5DFE: call 7272 */
{
    cpu_t *c = &m->cpu;
    const uint16_t at = ds_read16(c, 0xCACA), seg = ds_read16(c, 0xCACC);
    const uint8_t pilot = mem_read8(c, phys(seg, at));
    if (pilot >= 10) return 0;
    for (uint16_t k = 0x38; k <= 0x3C; k += 2)
        ds_write16(c, (uint16_t)(0xD892 + 0x50 * pilot + k), seg_read16(c, seg, (uint16_t)(at + k)));
    return 0;
}

/* D140. An unauthorised target of this kind is counted only when it costs
 * nothing, and it always costs something. The other kinds count a target that
 * costs points (0x3495). */
static int fix_d140_count(machine_t *m)          /* END 0x324C: je 3251 */
{
    cpu_t *c = &m->cpu;
    return go_on_at(c, c->r[R_CX] ? 0x3251 : 0x34EA);
}

/* D147. The end of the flight sets a negative rating to 0, but a full event
 * log has no entry for the end. The two places that ask for the rating of the
 * whole flight then read it as an enormous one. */
static int fix_d147_rating(machine_t *m)         /* END 0x0428, 0x2BFC: after call 3021 */
{
    cpu_t *c = &m->cpu;
    if (c->r[R_AX] & 0x8000) c->r[R_AX] = 0;
    return 0;
}

/* D198. A mission's score is multiplied by a number for its theatre (0E68h,
 * in eighths), but the table has five numbers for nine theatres: the last four
 * read the next table, for the kind of mission (0E72h). The fifth, Vietnam,
 * pays 8, as easy Libya does. START's own table of the theatres' risk (DS:0060)
 * has all nine: 0 2 5 6 3 3 4 2 5. The first four pay 8, 10, 12 and 13 for
 * their risk; the other five get what that scale gives for theirs. */
static int fix_d198_pay(machine_t *m)            /* END 0x354B: the number is in AX, SI is 2 * theatre */
{
    static const uint8_t PAY[5] = { 11, 11, 11, 10, 12 };    /* Vietnam, Middle East, Desert Storm, Cuba, Korea */
    cpu_t *c = &m->cpu;
    const unsigned k = (unsigned)(c->r[R_SI] >> 1) - 4;
    if (k < sizeof PAY) c->r[R_AX] = PAY[k];
    return 0;
}

/* D148. The award to show is one byte ([643A]), and a medal for points
 * overwrites the Purple Heart. Show the Purple Heart's page first.
 * D157. After a promotion the Purple Heart's award is cleared. Keep it. */
static F117_TLS uint8_t d148_heart, d148_kept[4];    /* earned in this debriefing; the other awards, meanwhile */
static F117_TLS int d148_first;
static const uint16_t D148_AWARDS[4] = { 0x643A, 0x55DD, 0x55E2, 0x55DA };
static int fix_d148_earned(machine_t *m)         /* END 0x2583: past the Purple Heart's test */
{
    d148_heart = ds_read8(&m->cpu, 0x643A) == 1;
    d148_first = 0;
    return 0;
}
static int fix_d148_page(machine_t *m)           /* END 0x22DD: call 2703, the awards' pages */
{
    cpu_t *c = &m->cpu;
    if (d148_first) {                            /* back from the Purple Heart's page */
        d148_first = 0;
        for (int i = 0; i < 4; i++) ds_write8(c, D148_AWARDS[i], d148_kept[i]);
        return 0;
    }
    if (!d148_heart || ds_read8(c, 0x643A) <= 1) return 0;
    d148_heart = 0;
    d148_first = 1;
    for (int i = 0; i < 4; i++) {
        d148_kept[i] = ds_read8(c, D148_AWARDS[i]);
        ds_write8(c, D148_AWARDS[i], i == 0);
    }
    cpu_push16(c, 0x22DD);
    return go_on_at(c, 0x2703);
}
static int fix_d157_keep(machine_t *m) { return go_on_at(&m->cpu, 0x2AF6); }   /* END 0x2AF1 */

/* D150. The quit question keeps the screen in page 1, which the report uses
 * as its clean background. Put the background back after a No. */
static F117_TLS uint8_t d150_page[64000];
static F117_TLS uint16_t d150_seg;
static int fix_d150_save(machine_t *m)           /* END 0x2197: call 3E61 */
{
    cpu_t *c = &m->cpu;
    d150_seg = ds_read16(c, 0x55D2);
    for (unsigned i = 0; i < sizeof d150_page; i++) d150_page[i] = mem_read8(c, phys(d150_seg, (uint16_t)i));
    return 0;
}
static int fix_d150_back(machine_t *m)           /* END 0x219A, after it */
{
    cpu_t *c = &m->cpu;
    if (d150_seg) for (unsigned i = 0; i < sizeof d150_page; i++) mem_write8(c, phys(d150_seg, (uint16_t)i), d150_page[i]);
    d150_seg = 0;
    return 0;
}

/* D151. The search for the box under the pointer stops one short. */
static int fix_d151_last(machine_t *m)           /* START 0x0FFC: cmp ax,[bp-4] */
{
    cpu_t *c = &m->cpu;
    return go_on_at(c, (int16_t)c->r[R_AX] >= (int16_t)bp_read16(c, -4) ? 0x1001 : 0x1064);
}

/* D156. Two of 20 names are left out. After stepping over one, test again. */
static int fix_d156_again(machine_t *m)          /* START 0x06A4: inc [bp-1E] */
{
    cpu_t *c = &m->cpu;
    seg_write16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] - 0x1E), (uint16_t)(bp_read16(c, -0x1E) + 1));
    return go_on_at(c, 0x0694);
}

/* D135. The logo's clock is the low half of the BIOS tick count, as a signed
 * number: once an hour it turns negative and the wait for the next picture
 * never ends. What is left of a wait is never more than that picture's own
 * time, so compare the difference; if it is more, the count went back to 0 at
 * midnight, and the time runs on from there. Take the count itself, not the
 * value in DX:AX: the logo reads its two low bytes one after the other
 * (0045:007C, 0085), and a tick between them gives a time 256 ticks ago. */
static int fix_d135_wait(machine_t *m)           /* MPS_LOGO 0006:0270, the clock in DX:AX */
{
    cpu_t *c = &m->cpu;
    const uint16_t due = bp_read16(c, -0x30C), now = seg_read16(c, 0x0040, 0x006C);
    const uint16_t table = bp_read16(c, -4), seg = bp_read16(c, -2);
    const uint16_t time = seg_read16(c, seg, (uint16_t)(table + 0x14 + 0x0E * bp_read16(c, -0x30E) + 4));
    const int16_t left = (int16_t)(due - now);
    if (left > 0 && left <= time) return go_on_at(c, 0x026B);
    if (left > 0) seg_write16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] - 0x30C), now);
    return go_on_at(c, 0x0280);
}

/* D165. The fades wait until the tick count reaches a value 4 ahead, which it
 * never does when it goes back to 0 at midnight first. */
static int four_ticks(machine_t *m, uint16_t wait, uint16_t done)
{
    cpu_t *c = &m->cpu;
    const uint32_t due = (uint32_t)bp_read16(c, -2) << 16 | bp_read16(c, -4);
    const uint32_t left = due - ((uint32_t)c->r[R_DX] << 16 | c->r[R_AX]);
    return go_on_at(c, left >= 1 && left <= 4 ? wait : done);
}
static int fix_d165_start(machine_t *m) { return four_ticks(m, 0x31E9, 0x31F6); }   /* START 0x31DD */
static int fix_d165_end(machine_t *m) { return four_ticks(m, 0x1744, 0x1751); }     /* END 0x1738 */

/* D136. The keyboard stick ignores the keypad while Shift is down, and a key
 * let go then stays held for the game. Take the release, never the press. */
static int fix_d136_release(machine_t *m)        /* VGAME 1132:00BD: or ah,ah */
{
    cpu_t *c = &m->cpu;
    if (!(c->r[R_AX] & 0xFF00) || !(c->r[R_AX] & 0x80)) return 0;
    return go_on_at(c, 0x00C4);
}

/* D138. A joystick that stops answering reads FFFFh. Compare it unsigned, as
 * VGAME does and as MicroProse did in all three programs of 473.02: full
 * deflection, instead of a division that overflows. */
static int beyond_centre(machine_t *m, uint16_t high, uint16_t low)
{
    cpu_t *c = &m->cpu;
    return go_on_at(c, c->flags & (F_CF | F_ZF) ? low : high);
}
static int fix_d138_start(machine_t *m) { return beyond_centre(m, 0x84F6, 0x84C9); }   /* START 0x84C7: jns */
static int fix_d138_end(machine_t *m)            /* END 0x4433: jns; END widens its range to what it reads, but not to this */
{
    return beyond_centre(m, m->cpu.r[R_DX] == 0xFFFF ? 0x4470 : 0x4462, 0x4435);
}

/* D152. Q16's fault in the same driver's pitch bend. */
static int fix_d152_bend(machine_t *m) { return q16_modulate(m, 1, 0x0D, 0x0377); }    /* 023E:036E */

/* D153. A chord may have more notes than the four the driver keeps for each
 * channel, and the rest are kept in the next channel's four: they are never
 * ended, and that channel's own are lost. Keep up to four more here. */
static F117_TLS uint8_t d153_more[16][4];        /* 0: none, else the note + 1 */
static uint8_t *d153_note(cpu_t *c, int i)       /* the channel's note i, from 4 on */
{
    return i >= 4 && i < 8 ? &d153_more[ds_read8(c, 0x23A0) & 15][i - 4] : NULL;
}
static int fix_d153_same(machine_t *m)           /* 0x01CC: cmp [bx+23A2],al - already sounding? */
{
    cpu_t *c = &m->cpu;
    const int i = (int8_t)bp_read16(c, -6);
    if (i < 4) return 0;
    const uint8_t *kept = d153_note(c, i);
    return go_on_at(c, !kept || *kept == (uint8_t)(c->r[R_AX] + 1) ? 0x01F3 : 0x01D2);
}
static int fix_d153_keep(machine_t *m)           /* 0x01EF: mov [bx+23A2],al */
{
    cpu_t *c = &m->cpu;
    uint8_t *kept = d153_note(c, (int8_t)bp_read16(c, -6));
    if (!kept) return 0;
    *kept = (uint8_t)(c->r[R_AX] + 1);
    return go_on_at(c, 0x01F3);
}
static int fix_d153_end(machine_t *m)            /* 0x043F: the channel's four are ended */
{
    cpu_t *c = &m->cpu;
    uint8_t *kept = d153_more[ds_read8(c, 0x23A0) & 15];
    for (int i = 0; i < 4; i++) {
        if (!kept[i]) continue;
        mem_write8(c, phys(c->seg[S_SS], (uint16_t)(c->r[R_BP] - 2)), (uint8_t)(kept[i] - 1));
        mem_write8(c, phys(c->seg[S_SS], (uint16_t)(c->r[R_BP] - 4)), 4);    /* past the four: 0x0420 */
        kept[i] = 0;
        return go_on_at(c, 0x03FD);              /* sends the note's end, then comes back here */
    }
    return 0;
}
static int fix_d153_clear(machine_t *m)          /* 0x0420: the ended note's place, FFh */
{
    cpu_t *c = &m->cpu;
    return (bp_read16(c, -4) & 0xFF) >= 4 ? go_on_at(c, 0x0436) : 0;
}

/* D154. Two explosions choose one of four variations from BX, which always
 * holds the sound's own number here. Use the driver's random numbers
 * (01B6:03C4), as its two other varied sounds do. */
static uint16_t d154_random(cpu_t *c)
{
    uint16_t r = (uint16_t)(0x9248 + ds_read16(c, 0x17E4));
    r = (uint16_t)(r >> 3 | r << 13);
    ds_write16(c, 0x17E4, r);
    return r;
}
static int fix_d154_small(machine_t *m) { cpu_t *c = &m->cpu; c->r[R_BX] = d154_random(c) >> 1; return go_on_at(c, 0x0861); }
static int fix_d154_large(machine_t *m) { cpu_t *c = &m->cpu; c->r[R_BX] = d154_random(c) >> 1; return go_on_at(c, 0x0878); }

/* SA-14. VGAME 0x5737 launches a shoulder-fired missile at the jet over enemy
 * troops, at most one try every 16 seconds, and nothing calls it. Call it
 * once a game second, where the second's own work begins. */
static int fix_sa14_second(machine_t *m)         /* 0x4382: mov word [bp-0Eh],0 */
{
    cpu_t *c = &m->cpu;
    seg_write16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] - 0x0E), 0);
    cpu_push16(c, 0x4387);
    return go_on_at(c, 0x5737);
}

/* D180. The RAD lamp lights for every seeker but kind 0 (0x6A77), and the
 * first infrared generation is kind -1. The IR lamp (0x6A65) and the map
 * (0x8D45) treat both as infrared. */
static int fix_d180_lamp(machine_t *m)           /* 0x6A7B: je 0x6A8D */
{
    return (int16_t)bp_read16(&m->cpu, -0x24) < 0 ? go_on_at(&m->cpu, 0x6A8D) : 0;
}

/* D181. A bearing of 0 is taken for "no target" (0x6AAD), but it is due north.
 * The next test, 0x6AB6, asks whether there is a target. */
static int fix_d181_north(machine_t *m) { return go_on_at(&m->cpu, 0x6AB6); }

/* D182. The G readout: the load factor [990C] is in sixteenths. The digit after
 * the point is the eighths; make it the tenths, cut off like the whole
 * part. Between 0 and -1 the whole part is 0 and loses the sign: give the text
 * its minus, except for -1/16, which reads 0.0. */
static int fix_d182_tenths(machine_t *m)         /* 0x2600: AX = the size of the load factor */
{
    cpu_t *c = &m->cpu;
    c->r[R_AX] = (uint16_t)((c->r[R_AX] & 15) * 10 >> 4);
    return go_on_at(c, 0x2605);
}
static int fix_d182_sign(machine_t *m)           /* 0x25E6: the text at 9900h is the whole part */
{
    cpu_t *c = &m->cpu;
    const int16_t g = (int16_t)ds_read16(c, 0x990C);
    if (g < -1 && g > -16) { ds_write16(c, 0x9900, 0x302D); ds_write16(c, 0x9902, 0); }      /* "-0" */
    return 0;
}

/* D183. The supply beacon's label is written in [98A2], the colour of the last
 * detection, so 0xB01A overwrites that. The label routine is given its colour as
 * an argument too: take that (0xB554) and leave [98A2] alone. Its two other
 * callers (0xA50D, 0xAD44) pass [98A2] itself. */
static int fix_d183_keep(machine_t *m) { return go_on_at(&m->cpu, 0xB01D); }
static int fix_d183_colour(machine_t *m)
{
    cpu_t *c = &m->cpu;
    cpu_push16(c, bp_read16(c, 6));
    return go_on_at(c, 0xB558);
}

/* D184. The landing picture's sky should go from the painted dawn or dusk to
 * day or night in an hour of the game's clock (1800 of the event log's units).
 * The routine takes the takeoff for the landing, so no time ever passes, and
 * the sum after that is wrong as well. A flight always ends with an entry:
 * take the log's last one, and mix the program's own tables (1396h painted,
 * 1336h day, 13F6h night). */
static int fix_d184_sky(machine_t *m)            /* END 0x3781, the search is over */
{
    cpu_t *c = &m->cpu;
    unsigned last = 0;
    while (last < 255 && ds_read8(c, (uint16_t)(0x5E3C + 6 * (last + 1)))) last++;
    uint16_t span = (uint16_t)(ds_read16(c, (uint16_t)(0x5E38 + 6 * last)) - ds_read16(c, 0x5E38));
    if (span > 1800) span = 1800;
    const int evening = mem_read8(c, phys(ds_read16(c, 0x7224), (uint16_t)(ds_read16(c, 0x7222) + 0x33)));
    const uint16_t to = evening ? 0x13F6 : 0x1336;
    for (uint16_t i = 0; i < 96; i++) {
        const int painted = ds_read8(c, (uint16_t)(0x1396 + i));
        ds_write8(c, (uint16_t)(0x2165 + i), (uint8_t)(painted + (ds_read8(c, (uint16_t)(to + i)) - painted) * span / 1800));
    }
    return go_on_at(c, 0x3881);
}

/* D185. One radar in three of those "believed to be under repair" is switched
 * off for the mission, and loses its radar type while the briefing still needs
 * it. Keep the type, and clear it when the mission is handed over: the flight
 * gets what it always got. */
static int fix_d185_keep(machine_t *m) { return go_on_at(&m->cpu, 0x4224); }     /* START 0x4221: mov [bx+6],ax */
static int fix_d185_hand_over(machine_t *m)      /* START 0x5625, the handover's entry */
{
    cpu_t *c = &m->cpu;
    const uint16_t last = ds_read16(c, 0xD33C);
    for (uint16_t i = 0; i <= last && i < 128; i++)
        if ((ds_read8(c, (uint16_t)(0xCBE6 + 16 * i)) & 0xC0) == 0xC0) ds_write16(c, (uint16_t)(0xCBE4 + 16 * i), 0);
    return 0;
}

/* D186. The jet shakes from turbulence near the ground, from the gear and from
 * flight control damage. Turbulence is (500 - height) times the speed: above
 * 500 feet it goes below 0 and cancels the other two. Stop it at 0. */
static int fix_d186_turbulence(machine_t *m)     /* 0x22D6: AX = the turbulence */
{
    if (m->cpu.r[R_AX] & 0x8000) m->cpu.r[R_AX] = 0;
    return 0;
}

/* D187. A destroyed ground target raises the alarm on Green and Regular only.
 * The manual names no level: "when you destroy the target, the enemy will
 * certainly be alerted". Skip the test of the level. */
static int fix_d187_alarm(machine_t *m) { return go_on_at(&m->cpu, 0x758D); }    /* 0x758B: jge past the alarm */

/* D188. Eleven misspelled words and three doubled ones in the game's texts. START
 * and END have the same routine that breaks a text into lines: it has just
 * copied one line to [bp-110h], [bp-10h] letters long. Correct the line there;
 * its width is measured after this, and the text itself stays as it is. */
static int d188_correct(char *line, unsigned size)       /* 1: something was corrected */
{
    static const struct { const char *is, *should; } WORD[] = {
        { "decription", "description" }, { "photograhped", "photographed" }, { "replinishmet", "replenishment" },
        { "sabatoged", "sabotaged" }, { "surveilance", "surveillance" }, { "weaponand", "weapon and" },
        { "achievment", "achievement" }, { "lieuteneant", "lieutenant" }, { "ehough", "enough" },
        { "Schwarzkoff", "Schwarzkopf" }, { "that analyst can", "that analysts can" },
        { " a a surprise", " a surprise" }, { "of the the report", "of the report" }, { "against against", "against" },
    };
    int changed = 0;
    for (unsigned w = 0; w < sizeof WORD / sizeof WORD[0]; w++) {
        char *at = strstr(line, WORD[w].is);
        const size_t is = strlen(WORD[w].is), should = strlen(WORD[w].should);
        if (!at || strlen(line) - is + should >= size) continue;
        memmove(at + should, at + is, strlen(at + is) + 1);
        memcpy(at, WORD[w].should, should);
        changed = 1;
    }
    return changed;
}
enum { D188_LINE = -0x110, D188_LENGTH = -0x10, D188_START = -4, D188_NEXT = -0x0A, D188_LAST = -0x0C, D188_LIMIT = 0x0C, D188_SIZE = 250 };
static void d188_store(cpu_t *c, const char *line)
{
    const unsigned n = (unsigned)strlen(line);
    for (unsigned i = 0; i < n; i++) mem_write8(c, phys(c->seg[S_SS], (uint16_t)(c->r[R_BP] + D188_LINE + i)), (uint8_t)line[i]);
    seg_write16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] + D188_LENGTH), (uint16_t)n);
}
static int fix_d188_line(machine_t *m)           /* START 0x382B, END 0x1B2A */
{
    cpu_t *c = &m->cpu;
    char line[D188_SIZE];
    const unsigned n = bp_read16(c, D188_LENGTH);
    if (!n || n >= sizeof line - 8) return 0;
    for (unsigned i = 0; i < n; i++) line[i] = (char)mem_read8(c, phys(c->seg[S_SS], (uint16_t)(c->r[R_BP] + D188_LINE + i)));
    line[n] = 0;
    if (d188_correct(line, sizeof line)) d188_store(c, line);
    return 0;
}
/* The line's width is in AX. The words were divided over the lines as they
 * were spelled, and a longer word can take the line over the limit: a
 * centred line is then drawn across the whole screen. Its last word goes
 * to the next line: the text is read again from the space before it. */
static int fix_d188_width(machine_t *m)          /* START 0x383E, END 0x1B3D */
{
    cpu_t *c = &m->cpu;
    char line[D188_SIZE];
    const uint16_t start = bp_read16(c, D188_START), next = bp_read16(c, D188_NEXT);
    unsigned n = (uint16_t)(next - start);
    if (c->r[R_AX] <= bp_read16(c, D188_LIMIT) || !n || n >= sizeof line - 8) return 0;
    if (ds_read8(c, next) == '-') n++;
    for (unsigned i = 0; i < n; i++) line[i] = (char)ds_read8(c, (uint16_t)(start + i));
    line[n] = 0;
    char *space = strrchr(line, ' ');
    if (!space || space == line) return 0;
    char whole[D188_SIZE];
    memcpy(whole, line, n + 1);
    if (!d188_correct(whole, sizeof whole)) return 0;    /* too long as it was written: not from this fix */
    *space = 0;
    const uint16_t cut = (uint16_t)(start + (space - line));
    d188_correct(line, sizeof line);
    d188_store(c, line);
    seg_write16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] + D188_NEXT), cut);
    mem_write8(c, phys(c->seg[S_SS], (uint16_t)(c->r[R_BP] + D188_LAST)), 0);      /* more text follows */
    c->r[R_SP] += 4;                             /* the two arguments of the width routine */
    return go_on_at(c, (uint16_t)(c->ip - 0x13));
}

/* D192. The radar on a control tower's roof (Libya, Persian Gulf) and an
 * aircraft carrier's bridge and radar are objects of their own in the map's
 * tile, above the tower or the hull. A hit changes only the record of the
 * object that was struck, so they stayed in the air over the wreck. With the
 * fix the scene walk (0x04E6) passes over an object that stands on one the
 * table of destroyed objects lists with another type. The hook is the entry
 * of the placement routine (0xE2B6), a call target: it acts only on the
 * walk's own call (return address 0x06A6, its frame of 20h bytes and seven
 * arguments above), for an object above the ground, and returns to the walk,
 * which drops the arguments, as after an object out of view. Remastered
 * chooses its scenery itself, by the same rule (rerun.c). */
static int16_t tile_word(const machine_t *m, uint16_t ds, uint16_t at)
{
    const uint32_t p = (uint32_t)ds << 4;
    return (int16_t)(m->mem[(p + at) & 0xFFFFF] | m->mem[(p + (uint16_t)(at + 1)) & 0xFFFFF] << 8);
}

/* The object of the tile (n records of 7 bytes at `list`: x, y, z, type) that this one stands on; -1 when it stands on none. */
int fixes_stands_on(const machine_t *m, uint16_t ds, uint16_t list, int n, int entry)
{
    enum { REACH = 100 };                        /* the carrier's radar is 88 from the hull's middle, a tower's 72 up; the clouds, 128 up over a piece of ground, stay out */
    const uint16_t me = (uint16_t)(list + 7 * entry);
    const int up = tile_word(m, ds, (uint16_t)(me + 4));
    if (up <= 0 || up > REACH) return -1;
    int best = -1; long nearest = 0;
    for (int i = 0; i < n; i++) {
        const uint16_t at = (uint16_t)(list + 7 * i);
        const long dx = (long)tile_word(m, ds, at) - tile_word(m, ds, me), dy = (long)tile_word(m, ds, (uint16_t)(at + 2)) - tile_word(m, ds, (uint16_t)(me + 2));
        if (i == entry || tile_word(m, ds, (uint16_t)(at + 4)) || labs(dx) > REACH || labs(dy) > REACH) continue;
        const long d = dx * dx + dy * dy;
        if (best < 0 || d < nearest) { best = i; nearest = d; }
    }
    return best;
}

static int fix_d192_standing(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t ss = c->seg[S_SS], ds = c->seg[S_DS], sp = c->r[R_SP], bp = c->r[R_BP];
    if (seg_read16(c, ss, sp) != 0x06A6 || (int16_t)seg_read16(c, ss, (uint16_t)(sp + 0x0E)) <= 0) return 0;
    const int count = (int16_t)ds_read16(c, 0x9932);
    if ((count <= 0 && !d34_n) || (uint16_t)(bp - sp) != 0x30) return 0;
    const uint16_t ring = ds_read16(c, 0xE328), slot = (uint16_t)(2 * (32 * ring + seg_read16(c, ss, (uint16_t)(bp - 0x1E))));
    const uint16_t list = ds_read16(c, (uint16_t)(0xE330 + slot));
    const int under = fixes_stands_on(m, ds, list, (int16_t)ds_read16(c, (uint16_t)(0x061E + slot)), seg_read16(c, ss, (uint16_t)(bp - 0x0C)));
    if (under < 0) return 0;
    const uint8_t key[4] = { (uint8_t)ring, (uint8_t)under, (uint8_t)(seg_read16(c, ss, (uint16_t)(bp - 0x16)) + seg_read16(c, ss, (uint16_t)(bp - 2))),
                             (uint8_t)(seg_read16(c, ss, (uint16_t)(bp - 0x18)) + seg_read16(c, ss, (uint16_t)(bp - 4))) };
    int type = -1;                               /* the newest record of the object below, as 0x0FBD looks it up */
    for (int i = d34_n - 1; i >= 0 && type < 0; i--) if (!memcmp(d34_ext[i], key, 4)) type = d34_ext[i][4];
    for (int i = count - 1; i >= 0 && type < 0; i--) {
        uint8_t rec[5];
        for (int k = 0; k < 5; k++) rec[k] = mem_read8(c, phys(ds, (uint16_t)(0xB79E + 5 * i + k)));
        if (!memcmp(rec, key, 4)) type = rec[4];
    }
    if (type < 0 || !((type ^ mem_read8(c, phys(ds, (uint16_t)(list + 7 * under + 6)))) & 0x7F)) return 0;      /* standing, or hit and still itself */
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = cpu_pop16(c);
    c->icount++;
    return 1;
}

/* TERRAIN (docs/terrain-masking.md), an option of its own: a mountain between
 * two sides hides them from each other. Whoever is hidden is treated as the
 * game treats someone it does not see: every hook goes to the original's own
 * "not seen" path. Heights get 24 feet, an antenna's or a cockpit's. */
enum { SIGHT_EYE = 24 };
static sight_point sight_at(uint16_t x, uint16_t y, uint16_t z)     /* a map position: 1/64 km, y from the north edge */
{
    const sight_point p = { (int32_t)x * 32, (0x8000 - (int32_t)y) * 32, (int16_t)z + SIGHT_EYE };
    return p;
}
static sight_point sight_jet(cpu_t *c)
{
    const sight_point p = { (int32_t)ds_read32(c, 0xBA3C), (int32_t)ds_read32(c, 0xC056), (int16_t)ds_read16(c, 0x2DF4) + SIGHT_EYE };
    return p;
}
static sight_point sight_site(cpu_t *c, uint16_t site)
{
    const uint16_t at = (uint16_t)(16 * site);
    return sight_at(ds_read16(c, (uint16_t)(at + 0xB2D0)), ds_read16(c, (uint16_t)(at + 0xB2D2)), 0);
}
static sight_point sight_aircraft(cpu_t *c, uint16_t slot)
{
    return sight_at(ds_read16(c, AIRCRAFT(slot, 0xC16C)), ds_read16(c, AIRCRAFT(slot, 0xC16E)), ds_read16(c, AIRCRAFT(slot, 0xC170)));
}
static sight_point sight_missile(cpu_t *c, uint16_t slot)
{
    const uint16_t at = (uint16_t)(28 * slot);
    return sight_at(ds_read16(c, (uint16_t)(at + 0x3C3A)), ds_read16(c, (uint16_t)(at + 0x3C3C)), ds_read16(c, (uint16_t)(at + 0x3C3E)));
}
static int hidden(machine_t *m, sight_point a, sight_point b) { return sight_blocked(m, m->cpu.seg[S_DS], &a, &b); }

/* Radars, on the ground and in the air: 0x5582(x, y, height, ...) has the
 * signal at bp-0Eh. Behind a mountain it is far below nothing, so that not even
 * a signature above 100 (which needs no signal without D170) is seen. */
static int terrain_signal(machine_t *m)          /* 0x5675 */
{
    cpu_t *c = &m->cpu;
    if ((int16_t)bp_read16(c, -0x0E) <= 0 && (int16_t)ds_read16(c, 0x3D8A) <= 100) return 0;
    if (!hidden(m, sight_at(bp_read16(c, 4), bp_read16(c, 6), bp_read16(c, 8)), sight_jet(c))) return 0;
    seg_write16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] - 0x0E), 0x8000);
    return go_on_at(c, 0x5684);
}
/* An enemy aircraft without a radar looks for the jet by eye. */
static int terrain_eyes(machine_t *m)            /* 0x6507: AX = the signal; slot [bp+4] */
{
    cpu_t *c = &m->cpu;
    const uint16_t radar = bp_read16(c, -0x14);
    if ((radar != 0 && radar != 0xFFFF) || (int16_t)(c->r[R_AX] + ds_read16(c, 0x3D8A)) <= 100) return 0;
    return hidden(m, sight_aircraft(c, bp_read16(c, 4)), sight_jet(c)) ? go_on_at(c, 0x66CD) : 0;
}
/* Troops with an SA-14 aim by eye. The place is chosen (SI = the new missile's record). */
static int terrain_troops(machine_t *m)          /* 0x57DE */
{
    cpu_t *c = &m->cpu;
    const uint16_t si = c->r[R_SI];
    return hidden(m, sight_at(ds_read16(c, (uint16_t)(si + 0x3C3A)), ds_read16(c, (uint16_t)(si + 0x3C3C)), 0), sight_jet(c)) ? go_on_at(c, 0x584E) : 0;
}
/* A missile that sees the jet with its own seeker: a heat-seeker, the AA-10,
 * or any in the last 8 km. The others follow their launcher, whose own turn
 * loses the jet (above). Hidden, it flies straight on, as after the seeker's
 * other failures. A decoy in the jet's place is not hidden. */
static int terrain_seeker(machine_t *m)          /* 0x7139 */
{
    cpu_t *c = &m->cpu;
    if (!bp_read16(c, -6) || ds_read16(c, 0x39E0)) return 0;
    if ((int16_t)bp_read16(c, -0x24) > 0 && bp_read16(c, -0x12) != 21 && bp_read16(c, -0x10) > 0x200) return 0;
    const uint16_t slot = bp_read16(c, -0x1E);
    if (!hidden(m, sight_missile(c, slot), sight_jet(c))) return 0;
    seg_write16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] - 6), 0);
    seg_write16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] - 8), ds_read16(c, (uint16_t)(28 * slot + 0x3C42)));
    return 0;
}
/* The same for the player's air-to-air missiles: 0x68F7 asks whether this one saw aircraft [bp-22h]. */
static int terrain_own_missile(machine_t *m)
{
    cpu_t *c = &m->cpu;
    if (bp_read16(c, -4) && hidden(m, sight_missile(c, bp_read16(c, -0x1E)), sight_aircraft(c, bp_read16(c, -0x22))))
        seg_write16(c, c->seg[S_SS], (uint16_t)(c->r[R_BP] - 4), 0);
    return 0;
}
/* A laser-guided bomb needs the jet's laser on the target all the way. */
static int terrain_laser(machine_t *m)           /* 0x69E5 */
{
    cpu_t *c = &m->cpu;
    const uint16_t target = ds_read16(c, 0x3D94);
    if (bp_read16(c, -0x12) != 0x1C || target == 0xFFFF) return 0;
    return hidden(m, sight_jet(c), sight_site(c, target)) ? go_on_at(c, 0x6A32) : 0;
}
/* The player's lock: accepted at 0xA3F1 (laser bomb), 0xA42A (the other weapons for ground targets) and 0xAB4D (air). */
static int terrain_ground_lock(machine_t *m)
{
    cpu_t *c = &m->cpu;
    return hidden(m, sight_jet(c), sight_site(c, ds_read16(c, 0x3D94))) ? go_on_at(c, 0xA457) : 0;
}
static int terrain_air_lock(machine_t *m)
{
    cpu_t *c = &m->cpu;
    return hidden(m, sight_jet(c), sight_aircraft(c, ds_read16(c, 0x3D92) & 0x7F)) ? go_on_at(c, 0xAB67) : 0;
}
/* A photograph of target [bp-34h] counts at 0xA6B3. */
static int terrain_photo(machine_t *m)
{
    cpu_t *c = &m->cpu;
    return hidden(m, sight_jet(c), sight_site(c, bp_read16(c, -0x34))) ? go_on_at(c, 0xA6BB) : 0;
}
/* The camera's picture (0xBCEF) has its eye close to the target, so it would
 * look through the mountain. The routine does all its own bookkeeping first:
 * the direction to the target in [DF00], which turns the camera ([E582]) and
 * with it the search for the next target, the zoom's record, the heights.
 * Only then, at 0xC0A5, it starts to draw. There a hidden target gets the
 * display's own background (114A:0280) instead, and the routine goes on after
 * its drawing. [9D38], the game's "a picture was drawn", is 2 until the caption
 * is written. The bearing, the name, the distance and the box stay: the map
 * knows them. */
static int terrain_no_picture(machine_t *m)      /* 0xC0A5 */
{
    cpu_t *c = &m->cpu;
    const uint16_t from = bp_read16(c, 2);
    if (from != 0xA77B && from != 0xA8BD && from != 0xABE3) return 0;       /* the photograph's, the ground and the air camera */
    const uint16_t slot = mem_read16(c, phys(c->seg[S_SS], (uint16_t)(bp_read16(c, 0) - 0x34)));    /* the caller's own local */
    if (!hidden(m, sight_jet(c), from == 0xABE3 ? sight_aircraft(c, slot) : sight_site(c, slot))) return 0;
    ds_write16(c, 0x7D80, 0x7D90);               /* as the end of the drawing leaves it (0xC338) */
    ds_write16(c, 0x9D38, 2);
    for (int i = 0; i < 5; i++) cpu_push16(c, 0);
    cpu_push16(c, 0x9F);
    cpu_push16(c, 2);
    cpu_push16(c, c->seg[S_CS]);
    cpu_push16(c, 0xC36E);                       /* add sp,0Eh: the end of the original's last drawing call */
    const uint16_t panel = seg_read16(c, c->seg[S_CS], 0xB0BA);     /* the far call at 0xB0B7: its segment */
    const int r = go_on_at(c, 0x0280);
    c->seg[S_CS] = panel;
    return r;
}
static int terrain_caption(machine_t *m)         /* 0xA77B, 0xA8BD, 0xABE3: add sp,12h */
{
    cpu_t *c = &m->cpu;
    static const char words[] = "Target Hidden";
    if (ds_read16(c, 0x9D38) != 2) return 0;
    ds_write16(c, 0x9D38, 1);
    for (unsigned i = 0; i < sizeof words; i++) ds_write8(c, (uint16_t)(0x98A6 + i), (uint8_t)words[i]);
    const uint16_t back = c->ip;
    c->r[R_SP] = (uint16_t)(c->r[R_SP] + 8);     /* four of the nine words, for the text routine's four */
    cpu_push16(c, ds_read16(c, 0x43E0) ? 0 : (uint16_t)(int16_t)(int8_t)ds_read8(c, 0x2CA0));
    cpu_push16(c, 0x8B);
    cpu_push16(c, 0xB5);
    cpu_push16(c, 0x98A6);
    cpu_push16(c, back);
    return go_on_at(c, 0x898F);
}

static const recomp_override OVERRIDES[] = {
    { "D110", "VGAME.EXE", VGAME_47304, 0x0000, 0x475B, fix_d110_expired, "an expired flare or chaff loses its kind" },
    { "D110T", "VGAME.EXE", VGAME_47304, 0x0000, 0x4775, fix_d110t_next, "every countermeasure timer runs" },
    { "D111", "VGAME.EXE", VGAME_47304, 0x0000, 0x627F, fix_d111_scan, "aircraft scan schedule: unsigned frame counter" },
    { "D111", "VGAME.EXE", VGAME_47304, 0x0000, 0x47D9, fix_d111_tracer, "tracer slot: unsigned frame counter" },
    { "D111", "VGAME.EXE", VGAME_47304, 0x0000, 0xB011, fix_d111_beacon, "beacon label: unsigned frame counter" },
    { "D112", "VGAME.EXE", VGAME_47304, 0x0000, 0x72B0, fix_d112_tail, "the tail test is the first generation's" },
    { "D113", "VGAME.EXE", VGAME_47304, 0x0000, 0x4566, fix_d113_gear, "the gear penalty tests the gear switch alone" },
    { "D114", "VGAME.EXE", VGAME_47304, 0x0000, 0x561A, fix_d114_half_turn, "half a turn is not ahead: radar aspect" },
    { "D114", "VGAME.EXE", VGAME_47304, 0x0000, 0x647E, fix_d114_half_turn, "half a turn is not ahead: aircraft radar cone" },
    { "D114", "VGAME.EXE", VGAME_47304, 0x0000, 0x65DB, fix_d114_half_turn, "half a turn is not ahead: air launch cone" },
    { "D114", "VGAME.EXE", VGAME_47304, 0x0000, 0x7285, fix_d114_half_turn, "half a turn is not ahead: missile seeker cone" },
    { "D114", "VGAME.EXE", VGAME_47304, 0x0000, 0x72C6, fix_d114_half_turn, "half a turn is not ahead: missile tail test" },
    { "D114", "VGAME.EXE", VGAME_47304, 0x0000, 0x766F, fix_d114_half_turn, "half a turn is not ahead: release roll limit" },
    { "D114", "VGAME.EXE", VGAME_47304, 0x0000, 0xA679, fix_d114_half_turn, "half a turn is not ahead: photo heading" },
    { "D114", "VGAME.EXE", VGAME_47304, 0x0000, 0xCD33, fix_d114_half_turn, "half a turn is not ahead: ejection roll" },
    { "D115", "VGAME.EXE", VGAME_47304, 0x0000, 0x5656, fix_d115_product, "radar return: the whole product is scaled" },
    { "D116", "VGAME.EXE", VGAME_47304, 0x0000, 0x5286, fix_d116_floor, "the ground-scan pause stops at -1" },
    { "D121", "VGAME.EXE", VGAME_47304, 0x0000, 0x4640, fix_d121_free_first, "no countermeasure is spent without a free record" },
    { "D122", "VGAME.EXE", VGAME_47304, 0x0000, 0x71B4, fix_d122_follow, "remember the flare or chaff a missile follows" },
    { "D122", "VGAME.EXE", VGAME_47304, 0x0000, 0x72A5, fix_d122_lost, "only a flare or chaff it followed can lose a missile" },
    { "D122", "VGAME.EXE", VGAME_47304, 0x0000, 0x551B, fix_d122_launch_di, "a ground launch follows nothing yet" },
    { "D122", "VGAME.EXE", VGAME_47304, 0x0000, 0x6661, fix_d122_launch_di, "an air launch follows nothing yet" },
    { "D122", "VGAME.EXE", VGAME_47304, 0x0000, 0x581E, fix_d122_launch_si, "an infantry launch follows nothing yet" },
    { "D122", "VGAME.EXE", VGAME_47304, 0x0000, 0x46AF, fix_d122_release, "a new flare or chaff has no followers" },
    { "D123", "VGAME.EXE", VGAME_47304, 0x0000, 0x76F4, fix_d123_free_first, "no weapon is spent without a free slot" },
    { "D131", "VGAME.EXE", VGAME_47304, 0x0000, 0x5974, fix_d131_past_end, "a patrol never heads for the empty entry" },
    { "D117", "VGAME.EXE", VGAME_47304, 0x0000, 0x5876, fix_d117_keep_round, "an enemy round's slot is emptied once, not four times" },
    { "D117", "VGAME.EXE", VGAME_47304, 0x0000, 0xA12D, fix_d117_ground, "an enemy round that comes down destroys nothing for the player" },
    { "D178", "VGAME.EXE", VGAME_47304, 0x0000, 0x5BA5, fix_d178_round_climb, "an enemy round climbs or dives with the fighter that fired it" },
    { "D180", "VGAME.EXE", VGAME_47304, 0x0000, 0x6A7B, fix_d180_lamp, "a first-generation infrared missile lights the IR lamp only" },
    { "D181", "VGAME.EXE", VGAME_47304, 0x0000, 0x6AB1, fix_d181_north, "a bearing of 0 is due north, not \"no target\"" },
    { "D182", "VGAME.EXE", VGAME_47304, 0x0000, 0x2600, fix_d182_tenths, "the G readout's last digit is tenths" },
    { "D182", "VGAME.EXE", VGAME_47304, 0x0000, 0x25E6, fix_d182_sign, "the G readout keeps its minus between 0 and -1" },
    { "D183", "VGAME.EXE", VGAME_47304, 0x0000, 0xB01A, fix_d183_keep, "the beacon's label leaves the detection colour alone" },
    { "D183", "VGAME.EXE", VGAME_47304, 0x0000, 0xB554, fix_d183_colour, "a marker's label is written in the colour it was given" },
    { "D184", "END.EXE", END_47304, 0x0000, 0x3781, fix_d184_sky, "the landing picture's sky at the time of the landing" },
    { "D185", "START.EXE", START_47304, 0x0000, 0x4221, fix_d185_keep, "a radar under repair keeps its type for the briefing" },
    { "D185", "START.EXE", START_47304, 0x0000, 0x5625, fix_d185_hand_over, "a radar under repair is switched off for the flight" },
    { "D186", "VGAME.EXE", VGAME_47304, 0x0000, 0x22D6, fix_d186_turbulence, "turbulence stops at 0 above 500 feet" },
    { "D187", "VGAME.EXE", VGAME_47304, 0x0000, 0x758B, fix_d187_alarm, "a destroyed ground target raises the alarm on every level" },
    { "D188", "START.EXE", START_47304, 0x0000, 0x382B, fix_d188_line, "misspelled words are corrected in the line about to be drawn" },
    { "D188", "END.EXE", END_47304, 0x0000, 0x1B2A, fix_d188_line, "misspelled words are corrected in the line about to be drawn" },
    { "D188", "START.EXE", START_47304, 0x0000, 0x383E, fix_d188_width, "a corrected line that became too long gives its last word to the next" },
    { "D188", "END.EXE", END_47304, 0x0000, 0x1B3D, fix_d188_width, "a corrected line that became too long gives its last word to the next" },
    { "D192", "VGAME.EXE", VGAME_47304, 0x0000, 0xE2B6, fix_d192_standing, "what stood on a destroyed object goes with it" },
    { "D119", "VGAME.EXE", VGAME_47304, 0x0000, 0xD2CC, fix_d119_end, "End: a minute on the mission clock, skipped" },
    { "D119", "VGAME.EXE", VGAME_47304, 0x0000, 0xD2D4, fix_d119_home, "Home: a minute off the mission clock, skipped" },
    { "D120", "VGAME.EXE", VGAME_47304, 0x0000, 0x79EF, fix_d120_bearing, "no cockpit: the waypoint bearing all the same" },
    { "D120", "VGAME.EXE", VGAME_47304, 0x0000, 0x7A97, fix_d120_bearing, "not the forward view: the waypoint bearing all the same" },
    { "D120", "VGAME.EXE", VGAME_47304, 0x0000, 0x8080, fix_d120_small_hud, "small HUD: the full bearing calculation, with its step" },
    { "D120", "VGAME.EXE", VGAME_47304, 0x0000, 0x7FEF, fix_d120_back, "bearing stored: back to where the view was going" },
    { "D124", "VGAME.EXE", VGAME_47304, 0x0000, 0xA101, fix_d124_own_place, "a round that lands during an explosion is judged at its own place" },
    { "D124", "VGAME.EXE", VGAME_47304, 0x0000, 0xA1DC, fix_d124_place_back, "the explosion on the screen comes back" },
    { "D159", "VGAME.EXE", VGAME_47304, 0x0000, 0xA123, fix_d159_keep, "the designated building is kept while a round is judged" },
    { "D159", "VGAME.EXE", VGAME_47304, 0x0000, 0xA1D9, fix_d159_put_back, "the designated building comes back" },
    { "D125", "VGAME.EXE", VGAME_47304, 0x0000, 0x42DE, fix_d125_outside, "outside views: solid contact at the jet's place" },
    { "D126", "VGAME.EXE", VGAME_47304, 0x0000, 0x2025, fix_d126_on_deck, "the catapult needs a jet on the deck" },
    { "D127", "VGAME.EXE", VGAME_47304, 0x0000, 0x297E, fix_d127_rate, "the nose drop of a stall per second" },
    { "D128", "VGAME.EXE", VGAME_47304, 0x0000, 0x97FA, fix_d128_below_deck, "the carrier glide slope keeps the sign" },
    { "D129", "VGAME.EXE", VGAME_47304, 0x0000, 0x4258, fix_d129_wait, "two seconds from the landing message to the end" },
    { "D130", "VGAME.EXE", VGAME_47304, 0x0000, 0x228E, fix_d130_true_sum, "the height hold's sum without overflow" },
    { "D132", "VGAME.EXE", VGAME_47304, 0x0000, 0x90DC, fix_d132_true_burn, "the fuel estimate uses the engine's burn" },
    { "D133", "VGAME.EXE", VGAME_47304, 0x0000, 0xA3B2, fix_d133_range, "laser bomb lock: the distance of a target out of view" },
    { "D133", "VGAME.EXE", VGAME_47304, 0x0000, 0xA3EA, fix_d133_ahead, "laser bomb lock: within 22.5 degrees of the nose" },
    { "D141", "VGAME.EXE", VGAME_47304, 0x0000, 0x6152, fix_d141_own_field, "a parked jet stands at its own field's height" },
    { "D142", "VGAME.EXE", VGAME_47304, 0x0000, 0x252A, fix_d142_leak, "the leak goes on with the throttle closed" },
    { "D143", "VGAME.EXE", VGAME_47304, 0x0000, 0x91ED, fix_d143_floor, "the fuel bar's total stops at empty" },
    { "D146", "VGAME.EXE", VGAME_47304, 0x0000, 0xB083, fix_d146_supplies, "the supply message looks for supplies on every station" },
    { "D155", "VGAME.EXE", VGAME_47304, 0x0000, 0xA81B, fix_d155_picture, "camera picture: the first weapon slot too" },
    { "D155", "VGAME.EXE", VGAME_47304, 0x0000, 0xB449, fix_d155_window, "camera window: the first weapon slot too" },
    { "D158", "VGAME.EXE", VGAME_47304, 0x0000, 0x9319, fix_d158_midnight, "arrival time: hours go back to 00" },
    { "D158", "VGAME.EXE", VGAME_47304, 0x0000, 0x9381, fix_d158_midnight, "current time: hours go back to 00" },
    { "D162", "VGAME.EXE", VGAME_47304, 0x0000, 0x9E41, fix_d162_range, "a parachute out of range is not drawn" },
    { "D167", "VGAME.EXE", VGAME_47304, 0x0000, 0x78FD, fix_d167_mountain, "the mountain check uses the picture's own test" },
    { "D173", "VGAME.EXE", VGAME_47304, 0x0000, 0x4109, fix_d173_deck, "a carrier's deck does not lift a jet from below" },
    { "D134", "VGAME.EXE", VGAME_47304, 0x0000, 0x74D0, fix_d134_count, "a hit is counted and logged under the building's plain type" },
    { "D134", "VGAME.EXE", VGAME_47304, 0x0000, 0xB8E7, fix_d134_record, "an unlisted building's record gets its plain type" },
    { "D134", "VGAME.EXE", VGAME_47304, 0x0000, 0x12AA, fix_d134_map, "the satellite map draws the copies of a destroyed building" },
    { "D137", "START.EXE", START_47304, 0x0000, 0x5DFE, fix_d137_choices, "the pilots' table gets the choices before it is saved" },
    { "D140", "END.EXE", END_47304, 0x0000, 0x324C, fix_d140_count, "an unauthorised target that costs points is counted" },
    { "D147", "END.EXE", END_47304, 0x0000, 0x0428, fix_d147_rating, "a negative final rating is 0" },
    { "D147", "END.EXE", END_47304, 0x0000, 0x2BFC, fix_d147_rating, "a negative final rating is 0, on the report too" },
    { "D148", "END.EXE", END_47304, 0x0000, 0x2583, fix_d148_earned, "remembers a Purple Heart before a points medal" },
    { "D148", "END.EXE", END_47304, 0x0000, 0x22DD, fix_d148_page, "the Purple Heart's page, then the other awards'" },
    { "D157", "END.EXE", END_47304, 0x0000, 0x2AF1, fix_d157_keep, "a promotion keeps the Purple Heart's award" },
    { "D150", "END.EXE", END_47304, 0x0000, 0x2197, fix_d150_save, "the report's background is kept during the quit question" },
    { "D150", "END.EXE", END_47304, 0x0000, 0x219A, fix_d150_back, "the report's background comes back after No" },
    { "D151", "START.EXE", START_47304, 0x0000, 0x0FFC, fix_d151_last, "the briefing map's last box answers too" },
    { "D156", "START.EXE", START_47304, 0x0000, 0x06A4, fix_d156_again, "the quiz tests again after leaving out a name" },
    { "D135", "MPS_LOGO.EXE", MPS_LOGO_47304, 0x0006, 0x0270, fix_d135_wait, "the logo's wait survives the clock's sign change" },
    { "D165", "START.EXE", START_47304, 0x0000, 0x31DD, fix_d165_start, "a fade's wait survives midnight, menus and briefing" },
    { "D165", "END.EXE", END_47304, 0x0000, 0x1738, fix_d165_end, "a fade's wait survives midnight, debriefing" },
    { "D136", "VGAME.EXE", VGAME_47304, 0x1132, 0x00BD, fix_d136_release, "a steering key let go with Shift down is let go" },
    { "D138", "START.EXE", START_47304, 0x0000, 0x84C7, fix_d138_start, "a joystick that does not answer reads as full deflection" },
    { "D138", "END.EXE", END_47304, 0x0000, 0x4433, fix_d138_end, "a joystick that does not answer reads as full deflection" },
    { "D152", "RSOUND.117", RSOUND_47304, 0x023E, 0x036E, fix_d152_bend, "MT-32 pitch bend modulator stays within 0..7Fh" },
    { "D153", "RSOUND.117", RSOUND_47304, 0x023E, 0x01CC, fix_d153_same, "a chord's fifth note and on: already sounding?" },
    { "D153", "RSOUND.117", RSOUND_47304, 0x023E, 0x01EF, fix_d153_keep, "a chord's fifth note and on: remembered" },
    { "D153", "RSOUND.117", RSOUND_47304, 0x023E, 0x043F, fix_d153_end, "a chord's fifth note and on: ended" },
    { "D153", "RSOUND.117", RSOUND_47304, 0x023E, 0x0420, fix_d153_clear, "a chord's fifth note and on: the next channel's notes kept" },
    { "D154", "ASOUND.117", ASOUND_47304, 0x01B6, 0x085F, fix_d154_small, "AdLib explosion: a random variation" },
    { "D154", "ASOUND.117", ASOUND_47304, 0x01B6, 0x0876, fix_d154_large, "AdLib explosion: a random variation" },
    { "D173", "VGAME.EXE", VGAME_47304, 0x0000, 0x41C0, fix_d173_hull, "below a carrier's deck: the hull is solid" },
    { "D173", "VGAME.EXE", VGAME_47304, 0x0000, 0x42E5, fix_d173_contact, "contact with the hull counts in every view" },
    { "D118", "VGAME.EXE", VGAME_47304, 0x0000, 0xA239, fix_d118_unseen_round, "a round off the screen is still tested for hits" },
    { "D163", "VGAME.EXE", VGAME_47304, 0x0000, 0x8A87, fix_d163_vgame, "the Rockeyes' ratings, each its own" },
    { "D163", "START.EXE", START_47304, 0x0000, 0x52B2, fix_d163_start_a, "the Rockeyes' ratings in the default load" },
    { "D163", "START.EXE", START_47304, 0x0000, 0x52EA, fix_d163_start_b, "the Rockeyes' ratings in the default load" },
    { "D168", "VGAME.EXE", VGAME_47304, 0x0000, 0x71C8, fix_d168_own_guidance, "self-guided missiles do not need their launcher" },
    { "D169N", "VGAME.EXE", VGAME_47304, 0x0000, 0x654F, fix_d169n_neutral, "neutral aircraft do not raise the enemy's alarm" },
    { "D169", "VGAME.EXE", VGAME_47304, 0x0000, 0x63F2, fix_d169_friendly, "friendly aircraft do not scan the player" },
    { "D170", "VGAME.EXE", VGAME_47304, 0x0000, 0x6504, fix_d170_air, "no signal, no detection: aircraft" },
    { "D170", "VGAME.EXE", VGAME_47304, 0x0000, 0x53D1, fix_d170_ground, "no signal, no detection: ground sites" },
    { "D170", "VGAME.EXE", VGAME_47304, 0x0000, 0x5678, fix_d170_clock, "no signal, no detection: accelerated time" },
    { "SA14", "VGAME.EXE", VGAME_47304, 0x0000, 0x4382, fix_sa14_second, "enemy troops try an SA-14 once a second (the routine keeps to every 16th)" },
    { "D172", "START.EXE", START_47304, 0x0000, 0x4D13, fix_d172_next_base, "a fighter gets a base it can use" },
    { "D174", "VGAME.EXE", VGAME_47304, 0x0000, 0x71CF, fix_d174_dead_launcher, "a destroyed launcher guides nothing" },
    { "D175", "VGAME.EXE", VGAME_47304, 0x0000, 0x0019, fix_d175_first_generation, "AIM-9W and SA-9: first-generation seekers" },
    { "D176", "VGAME.EXE", VGAME_47304, 0x0000, 0x001E, fix_d176_sa2_turn, "SA-2: very poor turning" },
    { "D177", "VGAME.EXE", VGAME_47304, 0x0000, 0x0021, fix_d177_vgame, "the SA-12's ranges and radar, and the SA-N-4's and SA-N-7's radars" },
    { "D177", "START.EXE", START_47304, 0x0000, 0x0010, fix_d177_start, "the SA-N-4's and SA-N-7's radars in the briefing" },
    { "D177R", "VGAME.EXE", VGAME_47304, 0x0000, 0x0024, fix_d177r_radars, "radars for the Tu-95 and the F-14 target" },
    { "D195", "VGAME.EXE", VGAME_47304, 0x0000, 0x0027, fix_d195_fuel_lamp, "the fuel-leak damage lamp lights FUEL instead of FIRE" },
    { "D200", "VGAME.EXE", VGAME_47304, 0x0000, 0x2E1F, fix_d200_quarter, "a quarter turn left is not taken for one to the right" },
    { "D201", "VGAME.EXE", VGAME_47304, 0x0000, 0x0030, fix_d201_island, "Key West's colour on the moving map is land" },
    { "D219", "VGAME.EXE", VGAME_47304, 0x0000, 0x1439, fix_d219_form, "the map takes a model's first form that shows something" },
    { "D221", "VGAME.EXE", VGAME_47304, 0x0000, 0x1248, fix_d221_level, "one finer level on the map at every zoom" },
    { "D221", "VGAME.EXE", VGAME_47304, 0x0000, 0x127F, fix_d221_piece, "of that level only land and water" },
    { "D222", "VGAME.EXE", VGAME_47304, 0x0000, 0x1283, fix_d222_raised, "pieces of ground a little above it are on the map" },
    { "D224", "VGAME.EXE", VGAME_47304, 0x0000, 0x1273, fix_d224_further, "the map's walk goes one square further on each side" },
    { "D224", "VGAME.EXE", VGAME_47304, 0x0000, 0x1289, fix_d224_piece, "of a square beside the window only what reaches into it" },
    { "D224", "VGAME.EXE", VGAME_47304, 0x0000, 0x130E, fix_d224_square, "a square beside the window with nothing that does is empty" },
    { "D227", "VGAME.EXE", VGAME_47304, 0x0000, 0x128C, fix_d227_map, "a river's straight stand-in is not on the map beside the river itself" },
    { "D202", "VGAME.EXE", VGAME_47304, 0x0000, 0x5DC6, fix_d202_roll, "the change of bank keeps its sign" },
    { "D203", "VGAME.EXE", VGAME_47304, 0x0000, 0x5D47, fix_d203_heading, "the heading error keeps its sign" },
    { "D203", "VGAME.EXE", VGAME_47304, 0x0000, 0x5D9E, fix_d203_bank, "the bank wanted keeps its sign" },
    { "D203", "VGAME.EXE", VGAME_47304, 0x0000, 0x5DC3, fix_d203_roll, "the change to a bank to the left keeps its sign" },
    { "D204", "VGAME.EXE", VGAME_47304, 0x0000, 0xD888, fix_d204_dish, "the radar dishes turn by time, not by picture" },
    { "D205", "VGAME.EXE", VGAME_47304, 0x0000, 0x2E34, fix_d205_vertical, "near the vertical the angles make the same attitude again" },
    { "D205", "VGAME.EXE", VGAME_47304, 0x0000, 0x25BB, fix_d205_pull, "near the vertical the bank does not hold the stick" },
    { "D206", "VGAME.EXE", VGAME_47304, 0x0000, 0x4958, fix_d206_fall, "a shot-down aircraft falls by time, not by picture" },
    { "D208", "VGAME.EXE", VGAME_47304, 0x0000, 0x48B8, fix_d208_column, "the smoke over a burning target, by time" },
    { "D208", "VGAME.EXE", VGAME_47304, 0x0000, 0x5858, fix_d208_out, "old smoke goes out, by time" },
    { "D208", "VGAME.EXE", VGAME_47304, 0x0000, 0x5EBB, fix_d208_trail, "the smoke behind a burning aircraft, by time" },
    { "D208", "VGAME.EXE", VGAME_47304, 0x0000, 0xA2E3, fix_d208_blast, "an explosion, by time" },
    { "D208", "VGAME.EXE", VGAME_47304, 0x0000, 0xC4D0, fix_d208_flame, "a flame in the target camera, by time" },
    { "D208", "VGAME.EXE", VGAME_47304, 0x0000, 0xC5A4, fix_d208_flame, "a flame in the target camera, by time" },
    { "D208", "VGAME.EXE", VGAME_47304, 0x0000, 0xB2C2, fix_d208_pulse, "the pulse of the seeker's cross, by time" },
    { "D208", "VGAME.EXE", VGAME_47304, 0x0000, 0xB380, fix_d208_pulse, "the pulse of the seeker's bracket, by time" },
    { "D209", "VGAME.EXE", VGAME_47304, 0x0000, 0x7AAC, fix_d209_load, "the stall warning blinks by time" },
    { "D209", "VGAME.EXE", VGAME_47304, 0x0000, 0x7ABF, fix_d209_load, "the stall warning blinks by time" },
    { "D209", "VGAME.EXE", VGAME_47304, 0x0000, 0x7AD2, fix_d209_load, "the stall warning blinks by time" },
    { "D209", "VGAME.EXE", VGAME_47304, 0x0000, 0x7C87, fix_d209_load, "the tracking cross blinks by time" },
    { "D209", "VGAME.EXE", VGAME_47304, 0x0000, 0x51F2, fix_d209_load, "the radar that has detected you blinks on the map by time" },
    { "D209", "VGAME.EXE", VGAME_47304, 0x0000, 0x523D, fix_d209_load, "the aircraft that has detected you blinks on the map by time" },
    { "D209", "VGAME.EXE", VGAME_47304, 0x0000, 0x7C21, fix_d209_test, "a mark on the head-up display blinks by time" },
    { "D209", "VGAME.EXE", VGAME_47304, 0x0000, 0x7D40, fix_d209_test, "the sink marker blinks by time" },
    { "D209", "VGAME.EXE", VGAME_47304, 0x0000, 0xA798, fix_d209_test, "the camera message blinks by time" },
    { "D209", "VGAME.EXE", VGAME_47304, 0x0000, 0xA87E, fix_d209_test, "the camera message blinks by time" },
    { "D209", "VGAME.EXE", VGAME_47304, 0x0000, 0xAA45, fix_d209_test, "a mark on a display blinks by time" },
    { "D209", "VGAME.EXE", VGAME_47304, 0x0000, 0xACA8, fix_d209_test, "a mark on a display blinks by time" },
    { "D209", "VGAME.EXE", VGAME_47304, 0x0000, 0xAF26, fix_d209_test, "a mark on a display blinks by time" },
    { "D209", "VGAME.EXE", VGAME_47304, 0x0000, 0xB493, fix_d209_test, "the seeker blinks by time" },
    { "D209", "VGAME.EXE", VGAME_47304, 0x0000, 0xD37F, fix_d209_test, "the bay door lamp blinks by time" },
    { "D209", "VGAME.EXE", VGAME_47304, 0x0000, 0xD3D8, fix_d209_test, "the gear lamp blinks by time" },
    { "D209", "VGAME.EXE", VGAME_47304, 0x0000, 0x6245, fix_d209_test, "an aircraft near you blinks on the display by time" },
    { "D209", "VGAME.EXE", VGAME_47304, 0x0000, 0x706A, fix_d209_test, "a missile near you blinks on the display by time" },
    { "D209", "VGAME.EXE", VGAME_47304, 0x0000, 0x686C, fix_d209_test, "the missile lamp blinks by time" },
    { "D209", "VGAME.EXE", VGAME_47304, 0x0000, 0x6A67, fix_d209_second, "the infrared lamp blinks by time" },
    { "D209", "VGAME.EXE", VGAME_47304, 0x0000, 0x6A7D, fix_d209_second, "the radar lamp blinks by time" },
    { "D209", "VGAME.EXE", VGAME_47304, 0x0000, 0x6A8D, fix_d209_beep, "the missile warning sounds by time" },
    { "D210", "VGAME.EXE", VGAME_47304, 0x0000, 0xD356, fix_d210_stage, "the bay doors open by time" },
    { "D210", "VGAME.EXE", VGAME_47304, 0x0000, 0xD374, fix_d210_stage, "the bay doors close by time" },
    { "D210", "VGAME.EXE", VGAME_47304, 0x0000, 0xD3B1, fix_d210_stage, "the gear comes down by time" },
    { "D210", "VGAME.EXE", VGAME_47304, 0x0000, 0xD3C5, fix_d210_stage, "the gear goes up by time" },
    { "D210", "VGAME.EXE", VGAME_47304, 0x0000, 0x23DC, fix_d210_seat, "the ejection seat rises and falls by time" },
    { "D210", "VGAME.EXE", VGAME_47304, 0x0000, 0x2463, fix_d210_wreck, "the empty jet blows up once" },
    { "D210", "VGAME.EXE", VGAME_47304, 0x0000, 0xA5F3, fix_d210_wait, "the camera's shutter, by time" },
    { "D210", "VGAME.EXE", VGAME_47304, 0x0000, 0xA7B2, fix_d210_judge, "a picture is judged once" },
    { "D210", "VGAME.EXE", VGAME_47304, 0x0000, 0x98A1, fix_d210_wait, "the wait after a change of target, by time" },
    { "D210", "VGAME.EXE", VGAME_47304, 0x0000, 0xD186, fix_d210_wait, "the wait between two releases, by time" },
    { "D210", "VGAME.EXE", VGAME_47304, 0x0000, 0x1FA2, fix_d210_wait, "a key's wait, by time" },
    { "D211", "VGAME.EXE", VGAME_47304, 0x0000, 0x47BE, fix_d211_round, "your cannon fires four rounds a second" },
    { "D211", "VGAME.EXE", VGAME_47304, 0x0000, 0x47D6, fix_d211_place, "sixteen places for four seconds of rounds" },
    { "D211", "VGAME.EXE", VGAME_47304, 0x0000, 0x4806, fix_d211_used, "the ammunition of one round" },
    { "D211", "VGAME.EXE", VGAME_47304, 0x0000, 0x9F5E, fix_d211_near, "how close a round must pass goes with four rounds a second" },
    { "D211", "VGAME.EXE", VGAME_47304, 0x0000, 0x5B4E, fix_d211_enemy, "an enemy cannon fires two rounds a second" },
    { "D211", "VGAME.EXE", VGAME_47304, 0x0000, 0x5B83, fix_d211_enemy_place, "the place of an enemy round" },
    { "D211", "VGAME.EXE", VGAME_47304, 0x0000, 0x5879, fix_d211_enemy_place, "the place of an enemy round" },
    { "D211", "VGAME.EXE", VGAME_47304, 0x0000, 0x4798, fix_d211_fly, "a round flies by time" },
    { "D211", "VGAME.EXE", VGAME_47304, 0x0000, 0x4825, fix_d211_speed, "the speed of your round" },
    { "D211", "VGAME.EXE", VGAME_47304, 0x0000, 0x5B95, fix_d211_enemy_speed, "the speed of an enemy's round" },
    { "D212", "VGAME.EXE", VGAME_47304, 0x0000, 0x4023, fix_d212_field, "a take-off from the nearest field, by time" },
    { "D212", "VGAME.EXE", VGAME_47304, 0x0000, 0x4038, fix_d212_which, "which aircraft takes off, by time" },
    { "D212", "VGAME.EXE", VGAME_47304, 0x0000, 0x50DA, fix_d212_radars, "which radars rest, by time" },
    { "D212", "VGAME.EXE", VGAME_47304, 0x0000, 0x5DEA, fix_d212_climb, "an aircraft taking off raises its nose by time" },
    { "D213", "VGAME.EXE", VGAME_47304, 0x0000, 0x6943, fix_d213_gain, "your missiles gain speed by time" },
    { "D214", "VGAME.EXE", VGAME_47304, 0x0000, 0x2332, fix_d214_push, "a push of turbulence lasts an eighth of a second" },
    { "D214", "VGAME.EXE", VGAME_47304, 0x0000, 0x2340, fix_d214_roll, "the push to the side" },
    { "D214", "VGAME.EXE", VGAME_47304, 0x0000, 0x2351, fix_d214_pull, "the push up or down" },
    { "D215", "VGAME.EXE", VGAME_47304, 0x0000, 0xA4F0, fix_d215_ring, "the ring round a site just detected grows by time" },
    { "D215", "VGAME.EXE", VGAME_47304, 0x0000, 0xAD29, fix_d215_ring, "the ring round an aircraft just detected grows by time" },
    { "D215", "VGAME.EXE", VGAME_47304, 0x0000, 0xB00E, fix_d215_beacon, "the beacon's ring grows by time" },
    { "D216", "VGAME.EXE", VGAME_47304, 0x0000, 0x24E4, fix_d216_thrust, "the engine follows the throttle by time" },
    { "D217", "VGAME.EXE", VGAME_47304, 0x0000, 0x5E09, fix_d217_gain, "an aircraft gains 40 units of speed a second" },
    { "D218", "VGAME.EXE", VGAME_47304, 0x0000, 0x6C63, fix_d218_step, "a missile's step is the one of eight pictures a second" },
    { "D218", "VGAME.EXE", VGAME_47304, 0x0000, 0x6C78, fix_d218_east, "this picture's part of it, to the east" },
    { "D218", "VGAME.EXE", VGAME_47304, 0x0000, 0x6C88, fix_d218_south, "this picture's part of it, to the south" },
    { "D196", "VGAME.EXE", VGAME_47304, 0x0000, 0x002D, fix_d196_vgame, "Fireye in flight, and the stored names AGM-84A and ISCB-1" },
    { "D196", "START.EXE", START_47304, 0x0000, 0x0013, fix_d196_start, "AGM-65D Maverick in the armoury" },
    { "D196", "END.EXE", END_47304, 0x0000, 0x0010, fix_d196_end, "AGM-65D Maverick in the debriefing" },
    { "D197", "START.EXE", START_47304, 0x0000, 0x7D71, fix_d197_towns, "misspelled towns are corrected as a map is loaded" },
    { "D198", "END.EXE", END_47304, 0x0000, 0x354B, fix_d198_pay, "every theatre has a reward number of its own" },
    { "Q12b", "VGAME.EXE", VGAME_47304, 0x0000, 0x7071, fix_q12b_size, "projectile map marker has explicit 2x2 size" },
    { "Q12b", "VGAME.EXE", VGAME_47304, 0x0000, 0x7072, fix_q12b_colour, "projectile marker colour continuation" },
    { "Q12b", "VGAME.EXE", VGAME_47304, 0x0000, 0x707E, fix_q12b_drop, "projectile marker drops all four arguments" },
    { "D101", "START.EXE", START_47304, 0x0000, 0x5BF7, fix_d101_init, "Transfer page initializes its previous tick slot" },
    { "D101", "START.EXE", START_47304, 0x0000, 0x5BF8, fix_d101_init_return, "Transfer page initialization continuation" },
    { "D101", "START.EXE", START_47304, 0x0000, 0x5CAA, fix_d101_erase, "Transfer page erases only a remembered tick" },
    { "Q23", "START.EXE", START_47304, 0x0000, 0x6D1C, fix_q23_mask_record, "roster fix-up masks each record's realism word" },
    { "D18", "START.EXE", START_47304, 0x0000, 0x267B, fix_d18_empty_name, "an unnamed airbase prints nothing instead of (null)" },
    { "Q13b", "START.EXE", START_47304, 0x0000, 0x22E7, fix_q13b_landing_record, "written orders test the landing base's record" },
    { "Q4", "VGAME.EXE", VGAME_47304, 0x1058, 0x0D3C, fix_q4_low, "joystick scaling survives a zero low span" },
    { "Q4", "VGAME.EXE", VGAME_47304, 0x1058, 0x0D67, fix_q4_high, "joystick scaling survives a zero high span" },
    { "Q22", "START.EXE", START_47304, 0x0000, 0x0E71, fix_q22_self_check, "armoury shortage does not count an entry twice" },
    { "D105", "VGAME.EXE", VGAME_47304, 0x0000, 0x3ADA, fix_d105_spots, "a jet parked on a spot inside a building is moved clear" },
    { "D106", "VGAME.EXE", VGAME_47304, 0x0000, 0xBB0D, fix_d106_ground_shadow, "an aircraft on the ground gets no shadow cutting through it" },
    { "Q21", "VGAME.EXE", VGAME_47304, 0x0000, 0xAD81, fix_q21_impact, "bomb impact point worked out when banked 45 degrees or more" },
    { "Q21", "VGAME.EXE", VGAME_47304, 0x0000, 0xADD8, fix_q21_no_marker, "impact marker still hidden when banked 45 degrees or more" },
    { "Q13a", "VGAME.EXE", VGAME_47304, 0x0000, 0x5594, fix_q13a_sensorless, "a sensorless unit reports itself far away" },
    { "Q20", "START.EXE", START_47304, 0x0000, 0x11D1, fix_q20_popup, "briefing popup is left to the hover hook" },
    { "Q19", "START.EXE", START_47304, 0x0000, 0x1AF7, fix_q19_column, "troop overlay keeps its column counter" },
    { "Q19", "START.EXE", START_47304, 0x0000, 0x1B09, fix_q19_row, "troop overlay keeps its row counter" },
    { "Q18", "START.EXE", START_47304, 0x0000, 0x2613, fix_q18_month_wrap, "campaign date wraps past December" },
    { "Q17", "VGAME.EXE", VGAME_47304, 0x1058, 0x08FB, fix_q17_left, "pitch-ladder label index stays inside the table" },
    { "Q17", "VGAME.EXE", VGAME_47304, 0x1058, 0x095C, fix_q17_right, "pitch-ladder label index stays inside the table" },
    { "Q15", "ASOUND.117", ASOUND_47304, 0x01B6, 0x0F8B, fix_q15_noise_b, "AdLib noise take-over reads generator B's own count" },
    { "Q16", "RSOUND.117", RSOUND_47304, 0x023E, 0x0348, fix_q16_volume, "MT-32 volume modulator saturates at 0..7Fh" },
    { "Q16", "RSOUND.117", RSOUND_47304, 0x023E, 0x039D, fix_q16_pan, "MT-32 pan modulator saturates at 0..7Fh" },
    { "D104", "ISOUND.117", ISOUND_47304, 0x019C, 0x06D4, fix_d104_engine_speed, "the PC speaker's engine note is given the airspeed, not the request number" },
    { "Q14", "VGAME.EXE", VGAME_47304, 0x0000, 0x969C, fix_q14_overdue, "overdue objective text goes to the displayed line" },
    { "Q12", "VGAME.EXE", VGAME_47304, 0x0000, 0xA153, fix_q12_call, "cannon ground test is given the unit hit" },
    { "Q12", "VGAME.EXE", VGAME_47304, 0x0000, 0xA154, fix_q12_return, "cannon ground test: drop the argument" },
    { "Q7", "VGAME.EXE", VGAME_47304, 0x0000, 0xE4AC, fix_q7_range, "zoomed-view range uses absolute camera coordinates" },
    { "D5", "VGAME.EXE", VGAME_47304, 0x0000, 0x6D2E, fix_d5, "the supply-drop impact gate" },
    { "D1", "VGAME.EXE", VGAME_47304, 0x0000, 0x441D, fix_d1_pace, "frames paced at the parked GOG baseline" },
    { "TERRAIN", "VGAME.EXE", VGAME_47304, 0x0000, 0x5675, terrain_signal, "a radar signal through a mountain is no signal" },
    { "TERRAIN", "VGAME.EXE", VGAME_47304, 0x0000, 0x6507, terrain_eyes, "a pilot without radar does not see through a mountain" },
    { "TERRAIN", "VGAME.EXE", VGAME_47304, 0x0000, 0x57DE, terrain_troops, "troops with an SA-14 do not see through a mountain" },
    { "TERRAIN", "VGAME.EXE", VGAME_47304, 0x0000, 0x7139, terrain_seeker, "an enemy seeker loses the jet behind a mountain" },
    { "TERRAIN", "VGAME.EXE", VGAME_47304, 0x0000, 0x68F7, terrain_own_missile, "the player's missile loses an aircraft behind a mountain" },
    { "TERRAIN", "VGAME.EXE", VGAME_47304, 0x0000, 0x69E5, terrain_laser, "the laser does not reach a target behind a mountain" },
    { "TERRAIN", "VGAME.EXE", VGAME_47304, 0x0000, 0xA3F1, terrain_ground_lock, "no laser lock through a mountain" },
    { "TERRAIN", "VGAME.EXE", VGAME_47304, 0x0000, 0xA42A, terrain_ground_lock, "no lock on a ground target through a mountain" },
    { "TERRAIN", "VGAME.EXE", VGAME_47304, 0x0000, 0xAB4D, terrain_air_lock, "no lock on an aircraft through a mountain" },
    { "TERRAIN", "VGAME.EXE", VGAME_47304, 0x0000, 0xA6B3, terrain_photo, "no photograph through a mountain" },
    { "TERRAIN", "VGAME.EXE", VGAME_47304, 0x0000, 0xC0A5, terrain_no_picture, "the camera shows no target behind a mountain" },
    { "TERRAIN", "VGAME.EXE", VGAME_47304, 0x0000, 0xA77B, terrain_caption, "Target Hidden, on the photograph's camera" },
    { "TERRAIN", "VGAME.EXE", VGAME_47304, 0x0000, 0xA8BD, terrain_caption, "Target Hidden, on the ground camera" },
    { "TERRAIN", "VGAME.EXE", VGAME_47304, 0x0000, 0xABE3, terrain_caption, "Target Hidden, on the air camera" },
    { "QUIZ", "START.EXE", START_47304, 0x0000, 0x001D, fix_quiz, "the aircraft-identification quiz call the GOG and Steam builds patched out" },
    { "D1REAL", "VGAME.EXE", VGAME_47304, 0x0000, 0xD441, fix_d1real_rates, "selected simulation rates" },
    { "D1REAL", "VGAME.EXE", VGAME_47304, 0x0000, 0x4359, fix_d1real_frame, "selected real-time simulation cadence" },
    { "D1REAL", "VGAME.EXE", VGAME_47304, 0x0000, 0x3A4E, fix_d1real_pause, "pause resets simulation deadline" },
    { "D1REAL", "VGAME.EXE", VGAME_47304, 0x0000, 0x2071, fix_d1real_pause, "quit dialog resets simulation deadline" },
    { "D1TTL", "VGAME.EXE", VGAME_47304, 0x0000, 0x6F19, fix_d1ttl_hit, "incoming weapon lifetime compared unsigned" },
    { "D1SLOT", "VGAME.EXE", VGAME_47304, 0x0000, 0x6CA6, fix_d1slot_countdown, "cancelled incoming weapon life stays zero" },
    { "D1PROX", "VGAME.EXE", VGAME_47304, 0x0000, 0x6C50, fix_d1prox_start, "incoming weapon movement captured for proximity sweep" },
    { "D1PROX", "VGAME.EXE", VGAME_47304, 0x0000, 0x6EFB, fix_d1prox_hit, "incoming proximity uses a swept physical band" },
    { "D1ACCEL", "VGAME.EXE", VGAME_47304, 0x0000, 0x7221, fix_d1accel_test, "incoming acceleration integrated per simulated second" },
    { "D1ACCEL", "VGAME.EXE", VGAME_47304, 0x0000, 0x722B, fix_d1accel_increment, "incoming acceleration fractional increment" },
    { "D4", "START.EXE", START_47304, 0x0000, 0x8EDC, fix_d4_table, "START's entry: airstrip mission masks" },
    { "D34", "VGAME.EXE", VGAME_47304, 0x0000, 0xE6BE, fix_d34_start, "VGAME's entry: empty extension" },
    { "D34", "VGAME.EXE", VGAME_47304, 0x0000, 0x0F97, fix_d34_append, "destroyed-object append" },
    { "D34", "VGAME.EXE", VGAME_47304, 0x0000, 0x0FBD, fix_d34_lookup, "destroyed-object lookup" },
    { "D34", "VGAME.EXE", VGAME_47304, 0x0000, 0x0F7E, fix_d34_set_type, "found record's type, written" },
    { "D34", "VGAME.EXE", VGAME_47304, 0x0000, 0x0D5E, fix_d34_get_type, "found record's type, read" },
    { "D2", "ASOUND.117", ASOUND_47304, 0x01B6, 0x09F2, fix_d2_speech, "AdLib speech without the busy-wait" },
    { "D12", "END.EXE", END_47304, 0x0000, 0x0443, fix_d12_best, "END's best-rating compare, signed" },
    { "D12", "END.EXE", END_47304, 0x0000, 0x0450, fix_d12_total, "END's rating total, sign-extended" },
    { "D3", "SETUP.EXE", SETUP_47304, 0x0000, 0x042D, fix_d3_keypad, "the sound question: a keypad digit, not a quit" },
};

/* A byte corrected as it is read. */
typedef struct {
    const char *id, *file;
    long size, offset;
    uint8_t from, to;
} data_fix;

/* D4, the world half (the Reimp's src/core/world.c, by file offset): the
 * airstrip object's class byte, 0 in Libya, the Middle East and North
 * Cape, becomes 1 as in the Gulf; North Cape's two airstrips gain flag
 * bit 0, which the flight engine needs to credit a landing. */
static const data_fix DATA[] = {
    /* Vietnam model 60 meets open water model 20. Extend the latter's
     * west edge from -2048 to -2056 to cover the projection gap.
     * All coastline vertices and the source file stay untouched. */
    { "SEA", "VN.3DX", 50745, 6062, 0x00, 0xf8 },
    { "SEA", "VN.3DX", 50745, 6063, 0xf8, 0xf7 },
    { "SEA", "VN.3DX", 50745, 6068, 0x00, 0xf8 },
    { "SEA", "VN.3DX", 50745, 6069, 0xf8, 0xf7 },
    /* D108. A Persian Gulf map tile puts a river bridge (model 13F) at
     * (0, 1024) and a walled pad (model 128) at (256, 1536); the bridge's
     * north ramp runs 32 units into the pad's 64-high corner building, in
     * all 96 places the tile is used. The pad's x becomes 320 (64 east),
     * leaving a 32-unit gap. Record at 755: flag, x, z, y, model. */
    { "D108", "PG.3DT", 3100, 756, 0x00, 0x40 },
    /* D190. In the jet's model with its gear down (33), faces 4Eh and 4Fh draw
     * the braking parachute's cable: "an invisible face; line F2h in colour
     * EFh; end". Every piece of the parachute (model 35) has the condition
     * 87h 01h before it, drawn only while it is out; the cable has none.
     * The invisible face does nothing (120A:0D0E skips it), so the
     * condition takes its place: "if the parachute is out: the line; end". */
    { "D190", "STFLT.3DX", 48363, 45131, 0x03, 0x87 },
    { "D190", "STFLT.3DX", 48363, 45132, 0xf0, 0x01 },
    { "D190", "STFLT.3DX", 48363, 45133, 0xf1, 0x41 },
    { "D190", "STFLT.3DX", 48363, 45134, 0xf2, 0xef },
    { "D190", "STFLT.3DX", 48363, 45135, 0xff, 0xf2 },
    { "D190", "STFLT.3DX", 48363, 45136, 0x41, 0xff },
    { "D190", "STFLT.3DX", 48363, 45140, 0x03, 0x87 },
    { "D190", "STFLT.3DX", 48363, 45141, 0xf1, 0x01 },
    { "D190", "STFLT.3DX", 48363, 45142, 0xf0, 0x41 },
    { "D190", "STFLT.3DX", 48363, 45143, 0xf2, 0xef },
    { "D190", "STFLT.3DX", 48363, 45144, 0xff, 0xf2 },
    { "D190", "STFLT.3DX", 48363, 45145, 0x41, 0xff },
    /* D191. The jet has two models: 31, gear up (model 24 shares its data),
     * and 33, gear down. In both, face 1 paints the top of the wings with
     * their ailerons. Face 5, in the same plane and painted later, is the
     * sheet of the right wing alone, so it covers the right aileron and the
     * strip before it; the left wing's sheet is the first thing face 1
     * paints. The two faces trade their paint (words 1 and 5 of the table of
     * faces). */
    { "D191", "STFLT.3DX", 48363, 38770, 0xc3, 0x45 },
    { "D191", "STFLT.3DX", 48363, 38771, 0x98, 0x99 },
    { "D191", "STFLT.3DX", 48363, 38778, 0x45, 0xc3 },
    { "D191", "STFLT.3DX", 48363, 38779, 0x99, 0x98 },
    { "D191", "STFLT.3DX", 48363, 44116, 0xdd, 0x5f },
    { "D191", "STFLT.3DX", 48363, 44117, 0xad, 0xae },
    { "D191", "STFLT.3DX", 48363, 44124, 0x5f, 0xdd },
    { "D191", "STFLT.3DX", 48363, 44125, 0xae, 0xad },
    /* D109. Level 3 tile 19 places patch 125h at (0,1024,1024).
     * Clear only the high byte of z in the loaded data. */
    { "D109", "ME.3DT", 3164, 2401, 0x04, 0x00 },
    /* D223. Cuba's rivers are drawn twice: as lines in 2 km pieces (level 2)
     * from a distance, as real water (level 1) close by. In tile 2 of level 2,
     * used in eight squares, the last piece of the line (model 55h, straight)
     * ends 2 km beside the next square's first: here it takes the corner
     * (54h), as the water does. In tile 3 the southernmost piece turns back (54h at
     * x = -1536) where the water goes on (41h at x = -512). */
    { "D223", "CU.3DT", 2700, 1538, 0x55, 0x54 },
    { "D223", "CU.3DT", 2700, 1549, 0xfa, 0xfe },
    { "D223", "CU.3DT", 2700, 1554, 0x54, 0x41 },
    { "D4", "LB.WLD", 2159, 0x53A, 0x00, 0x01 },
    { "D4", "ME.WLD", 2146, 0x597, 0x00, 0x01 },
    { "D4", "NC.WLD", 2383, 0x607, 0x00, 0x01 },
    { "D4", "NC.WLD", 2383, 0x1F1, 0x08, 0x09 },
    { "D4", "NC.WLD", 2383, 0x201, 0x08, 0x09 },
};

static const struct { const char *id, *what; } FIXES[] = {
    { "D110", "an expired flare or chaff no longer goes on fooling missiles" },
    { "D110T", "flares, chaff and the decoy all count down, instead of one at a time" },
    { "D111", "enemy aircraft go on scanning, and the map keeps its mountains, after the frame counter passes 32767 (about 36 minutes)" },
    { "D112", "first-generation heat-seekers need to see your tail and later ones do not, instead of the other way round" },
    { "D113", "lowered gear makes the Lockheed aircraft easier to detect whatever the other switches say" },
    { "D114", "a target, photo or roll exactly half a turn away no longer counts as straight ahead" },
    { "D115", "a radar about 495 km away can no longer spot you through a calculation error" },
    { "D116", "ground radars go on scanning after a very long calm" },
    { "D121", "a flare, chaff or decoy is kept when there is no free slot to release it into" },
    { "D122", "a missile is no longer destroyed by a flare or chaff behind it that it never followed" },
    { "D123", "a fifth weapon is kept in the bay while four are in flight, instead of being lost" },
    { "D131", "enemy aircraft no longer patrol towards the empty corner of the map" },
    { "D117", "enemy cannon rounds fly on to you instead of vanishing one frame after they are fired" },
    { "D118", "cannon rounds hit whether or not they are on the screen" },
    { "D178", "enemy fighters above or below you fire at you instead of the opposite way" },
    { "D180", "early heat-seeking missiles light only the IR warning lamp, not the radar one too" },
    { "D181", "missiles and guided bombs steer to a target exactly due north of them" },
    { "D182", "the G meter shows real tenths, and the minus sign between 0 and -1 G" },
    { "D183", "the ring around whoever detected you keeps its colour near a supply drop beacon" },
    { "D184", "the sky in the landing picture matches the time you landed" },
    { "D185", "the briefing map shows a radar that is switched off for repairs, with its note" },
    { "D186", "a damaged jet shakes above 500 feet too, and so does one flying fast with its gear down" },
    { "D187", "destroying a ground target alerts the enemy on Veteran and Elite too, not only on Green and Regular" },
    { "D188", "spelling mistakes in the briefings, menus and debriefing are corrected" },
    { "D190", "the cable of your landing parachute shows only when the parachute is out" },
    { "D191", "your jet shows both ailerons from above, not only the left one" },
    { "D192", "a destroyed control tower takes the radar on its roof with it, and a sunk aircraft carrier its bridge and radar; they no longer hang in the air" },
    { "D195", "a holed fuel tank lights the FUEL warning lamp instead of FIRE" },
    { "D196", "weapon names are spelled right: AGM-65D Maverick in the armoury and debriefing, and Fireye in flight" },
    { "D197", "fourteen misspelled towns are corrected on the maps and in the orders, such as Slupsk, Poznan, Neuburg, Sodankyla and Phnom Penh" },
    { "D198", "missions in Vietnam, the Middle East, Desert Storm, Cuba and Korea score more, as their danger deserves" },
    { "D200", "turning through due west no longer turns the jet round to due east for a moment, or for good" },
    { "D201", "the moving map shows the land of Key West instead of open sea" },
    { "D219", "the moving map shows every stretch of the rivers in Cuba, Korea and Vietnam, and the towns of the desert theatres" },
    { "D221", "the moving map shows small islands, shallow water and lakes at the wide zooms too" },
    { "D222", "the moving map shows pieces of ground that are stored a little above it, such as patches in Vietnam" },
    { "D223", "a river in Cuba no longer breaks off for two kilometres, from the cockpit or on the map (9 places)" },
    { "D224", "the moving map keeps showing shallow water, lakes and coasts that reach in from just outside the picture" },
    { "D227", "rivers no longer have a second, straight river beside their bends, on the moving map and in Remastered out of the window" },
    { "D202", "a MiG-29 searching for you no longer rolls over and over" },
    { "D203", "other aircraft turn left for a goal on their left, instead of the long way round to the right; enemy fighters find you sooner" },
    { "D204", "radar dishes turn at the same speed on any PC, 45 turns a minute" },
    { "D205", "flying straight up or straight down no longer turns the jet to another direction" },
    { "D206", "the wreck of an aircraft you shot down falls at the same speed on any PC" },
    { "D208", "smoke, flames, explosions and the pulse of the lock marks run at the same speed on any PC" },
    { "D209", "warning lamps, blinking marks and the missile warning keep the same speed on any PC" },
    { "D210", "landing gear, bay doors, the ejection, the camera and the pause between two releases take as long on any PC" },
    { "D211", "your cannon and the enemy's fire as many rounds a second on any PC, and the rounds fly as fast and as far" },
    { "D212", "aircraft take off from nearby fields, and radars take turns resting, as often on any PC" },
    { "D213", "your own missiles gain speed equally fast on any PC" },
    { "D214", "turbulence and damage shake the jet equally fast on any PC" },
    { "D215", "the ring round something just detected and the beacon's ring grow to the same size on any PC" },
    { "D216", "the engine takes as long to follow the throttle on any PC" },
    { "D217", "other aircraft gain speed equally fast on any PC" },
    { "D218", "missiles and bombs fly equally fast and straight on any PC" },
    { "D199", "with Macintosh graphics, a wreck in Central Europe has black walls as in the DOS game, not white ones" },
    { "D119", "Home and End no longer move the mission clock while the navigation display is up" },
    { "D120", "the autopilot follows the waypoints in every view and with the small HUD" },
    { "D124", "cannon rounds count where they land, not where the last explosion is" },
    { "D159", "a cannon hit on another building no longer moves your designated target" },
    { "D125", "mountains and buildings stop you in outside views too" },
    { "D126", "the carrier catapult works only from the deck, not when you fly over it" },
    { "D127", "a stall drops the nose at the same rate whatever the frame rate" },
    { "D128", "the carrier glide slope tells you to climb when you are below the deck" },
    { "D129", "the flight goes on for two seconds after the landing message" },
    { "D130", "the autopilot climbs back to its set height from more than 2,048 feet below it" },
    { "D132", "the map's fuel estimate uses the fuel the engine really burns" },
    { "D133", "a laser-guided bomb shows LOCK only for a target the bomb can steer to" },
    { "D141", "parked jets stand on their own field's ground, not the nearest field's" },
    { "D142", "a holed fuel tank goes on leaking with the throttle closed" },
    { "D143", "the map's fuel bar reads empty, not full, when the fuel will not last" },
    { "D146", "\"Drop supplies now\" appears only when you carry supplies, on any station" },
    { "D155", "the first of the four weapon slots gets its camera picture too" },
    { "D158", "waypoint times go back to 00:00 at midnight" },
    { "D162", "a parachute far away is no longer drawn close by" },
    { "D167", "missiles and other aircraft meet every mountain, not only some" },
    { "D173", "a carrier's hull is solid; flying into it no longer lifts you onto the deck" },
    { "D134", "hitting a building is logged as what it is, even after a building of the same kind was destroyed elsewhere" },
    { "D137", "your theatre, tension and mission type are saved when you leave the world screen" },
    { "D140", "the debriefing counts every unauthorised target that costs you points" },
    { "D147", "a long flight with a negative rating no longer earns the Medal of Honor" },
    { "D148", "the Purple Heart's page is shown before a medal for points" },
    { "D157", "the Purple Heart's page is shown after a promotion too" },
    { "D150", "the debriefing stays readable after Alt+Q and No" },
    { "D151", "the last box on the briefing map can be clicked" },
    { "D156", "the aircraft quiz always lists the right answer" },
    { "D135", "the logo no longer hangs near half past the hour" },
    { "D165", "the menus and debriefing no longer hang at midnight" },
    { "D136", "a steering key released while Shift is down lets go of the stick" },
    { "D138", "unplugging the joystick no longer ends the menus" },
    { "D152", "an MT-32 sound no longer sends invalid pitch bends" },
    { "D153", "MT-32 chords of more than four notes end with the rest" },
    { "D154", "AdLib explosions vary instead of always sounding the same" },
    { "D163", "the Rockeye and Rockeye II have their own ratings instead of each other's" },
    { "D168", "heat-seekers and the radar AA-10 go on homing when their launcher loses you, because they guide themselves" },
    { "D169", "friendly aircraft no longer detect you and raise the enemy's alarm" },
    { "D169N", "neutral aircraft that see you no longer raise the enemy's alarm" },
    { "D170", "nothing detects you without a radar signal, except an aircraft close enough to see you" },
    { "SA14", "enemy troops fire the shoulder-launched SA-14 the manual describes; the original never calls that routine" },
    { "D172", "every enemy fighter is given a base it can take off from" },
    { "D174", "a radar-guided missile more than 8 km away loses you when its launcher is destroyed" },
    { "D175", "the enemy AIM-9W and the SA-9 are first-generation heat-seekers, as in the manual" },
    { "D176", "the SA-2 turns very poorly, as in the manual, instead of as well as the Rapier" },
    { "D177", "the SA-12 has the ranges and radar of the manual and the briefing, and the SA-N-4 and SA-N-7 have their own kinds of radar" },
    { "D177R", "the Tu-95 and the Persian Gulf's F-14 target have a radar that looks forward" },
    { "Q12b", "a missile or bomb always has the right size of marker on the map" },
    { "D101", "clicking a setting on the Transfer page no longer erases a few wrong pixels" },
    { "Q23", "every pilot's realism setting is checked when the roster is loaded, not only the first pilot's (matters only for an edited roster file)" },
    { "D18", "an airbase without a name is left out of the objective text instead of showing as (null)" },
    { "Q13b", "the written orders check the right airbase before they print where to land (no theatre in the game shows the fault)" },
    { "Q4", "damaged joystick calibration no longer ends the game; the stick reads as centred" },
    { "Q22", "a weapon shortage in the armoury takes away as many weapons as it should, without counting one twice" },
    { "Q21", "the bomb steering bracket keeps its right width when you bank 45 degrees or more" },
    { "Q13a", "an enemy unit without a sensor can no longer report seeing you or fire at you by accident" },
    { "Q20", "a click on the briefing map no longer leaves its popup stuck there" },
    { "Q19", "the briefing map's Enemy Troops view shows every troop area, not only the first few" },
    { "Q18", "the campaign date goes on into the next year instead of printing January 32 and later" },
    { "Q17", "the pitch ladder's numbers stay right, and keep their colour, when you fly past straight up or straight down" },
    { "Q15", "an AdLib noise effect that repeats starts clearly each time" },
    { "Q16", "MT-32 volume and left-right position stop at their limits instead of running on into wrong commands" },
    { "D105", "a jet parked at a runway end stands clear of the buildings, not with its nose inside the Sigonella tower's base" },
    { "D106", "a parked or taxiing aircraft seen from the air has only the shadow under it, not a second one cutting through it above the wings" },
    { "D104", "the PC speaker's engine note follows the airspeed and stops at a standstill" },
    { "Q14", "an objective that is too late shows \"Time expired\" instead of its old deadline" },
    { "Q12", "the cannon checks the unit it really hit, so a wreck cannot be destroyed a second time" },
    { "Q7", "objects in zoomed views no longer lose detail or vanish too early" },
    { "D1", "the original's game speed is held steady on fast PCs, at 11.6 frames a second (D1REAL replaces this in normal play)" },
    { "D1TTL", "an SA-5 can hit you at any frame rate; at high rates it was harmless for up to about three minutes" },
    { "D1SLOT", "a launcher can fire again after its missile has lost you, instead of staying blocked" },
    { "D1PROX", "how close a missile must come to hurt you no longer depends on the frame rate (a balance choice)" },
    { "D1REAL", "one second in flight lasts one real second on any PC (--sim-hz 8 gives the older pace)" },
    { "D1ACCEL", "enemy missiles gain speed equally fast at any frame rate" },
    { "D2", "AdLib speech plays without pausing the game, and can no longer hang it" },
    { "D11", "an interrupted save keeps your old roster instead of damaging it" },
    { "D4", "secret-airstrip missions can also come up in Libya, North Cape and the Middle East" },
    { "D5", "supply drops earn the credit for their delivery" },
    { "D12", "negative mission ratings count as negative in the career totals (the game never shows these totals)" },
    { "D34", "destroying more than 30 objects in one mission no longer damages the game's memory" },
    { "D3", "the number pad answers SETUP's sound question with NumLock off too, instead of quitting to DOS" },
    { "SEA", "the green seam in Vietnam's open sea is closed" },
    { "D108", "a Persian Gulf bridge no longer runs into the building at its north end (96 places)" },
    { "D109", "ten patches of Middle East desert that floated in the air lie on the ground" },
    { "D107", "AdLib speech has the same pitch as on the PC speaker, instead of about 5 percent higher" },
    { "TERRAIN", "OPTION, with its own setting (Terrain masking): mountains and hills hide you from the enemy, and the enemy from you" },
    { "QUIZ", "OPTION (off unless you choose it): the aircraft quiz at the start, the copy protection that the GOG version leaves out" },
};
#define NFIXES (sizeof FIXES / sizeof FIXES[0])
_Static_assert(NFIXES <= FIXES_MAX, "raise FIXES_MAX in fixes.h");

static int g_on[NFIXES];

/* Explicit options stay off under all and are cleared by none. */
static int is_option(const char *id) { return !strcmp(id, "QUIZ") || !strcmp(id, "TERRAIN"); }

int fixes_default_enabled(const char *id)
{
    for(unsigned i=0;i<NFIXES;i++)if(!strcmp(id,FIXES[i].id))return !is_option(id);
    return 0;
}

/* Fixes that were retired: a session log recorded while they existed still names them, and --fix accepts them, both with no effect.
 * Q11 (full-width model range) used 1000000h where the map's y turns round at 100000h, so it hid every aircraft and missile;
 * D162 has the right sum, for the one model that needs it (docs/bugs.md, Q11).
 * D6 raised zero exposure to 4 even in mountain sectors (docs/bugs.md D6).
 * D8 let laser-guided bombs glide on level from any height; the shipped limit is the reach the manual describes (docs/bugs.md D8).
 * D189 put aircraft in front of hangars in the Original presentation, which keeps the original's drawing (owner, 24 December 2026). */
static int is_retired(const char *id) { return !strcmp(id, "Q11") || !strcmp(id, "D6") || !strcmp(id, "D8") || !strcmp(id, "D189"); }

void fixes_register(void)
{
    static int done;
    if (done) return;
    done = 1;
    for (unsigned i = 0; i < sizeof OVERRIDES / sizeof OVERRIDES[0]; i++) recomp_override_add(&OVERRIDES[i]);
}

static int fix_on(const char *id)
{
    for (unsigned i = 0; i < NFIXES; i++) if (!strcmp(FIXES[i].id, id)) return g_on[i];
    return 0;
}

int fixes_is_on(const char *id) { return fix_on(id); }

int fixes_enable(const char *id, int on)
{
    fixes_register();
    int n = 0;
    if (is_retired(id)) return 1;                  /* named by an old log or command line: accepted, nothing to switch */
    for (unsigned i = 0; i < NFIXES; i++) {
        if (strcmp(id, "all") && strcmp(id, FIXES[i].id)) continue;
        if (!strcmp(id, "all") && on && is_option(FIXES[i].id)) continue;   /* `all` never switches an option on (it still clears one) */
        g_on[i] = on != 0;
        recomp_override_enable(FIXES[i].id, on);
        n++;
    }
    dos_atomic_saves = fix_on("D11");
    return n;
}

void fixes_list(FILE *f)
{
    fixes_register();
    for (unsigned i = 0; i < NFIXES; i++)
        fprintf(f, "%-4s %-3s %s\n", FIXES[i].id, g_on[i] ? "on" : "off", FIXES[i].what);
}

void fixes_enabled(char *out, size_t n)
{
    size_t used = 0;
    if (n) out[0] = 0;
    for (unsigned i = 0; i < NFIXES; i++) {
        if (!g_on[i]) continue;
        int w = snprintf(out + used, n > used ? n - used : 0, "%s%s", used ? " " : "", FIXES[i].id);
        if (w > 0) used += (size_t)w;
    }
}

int fixes_enable_list(const char *ids)
{
    char id[32];
    int ok = 1;
    for (const char *p = ids; *p; ) {
        while (*p == ' ') p++;
        size_t len = strcspn(p, " ");
        if (!len) break;
        snprintf(id, sizeof id, "%.*s", (int)len, p);
        if (!fixes_enable(id, 1)) ok = 0;
        p += len;
    }
    return ok;
}

static int same_name(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        const char x = (char)(*a >= 'a' && *a <= 'z' ? *a - 32 : *a);
        const char y = (char)(*b >= 'a' && *b <= 'z' ? *b - 32 : *b);
        if (x != y) return 0;
    }
    return !*a && !*b;
}

void fixes_file_data(void *user, machine_t *m, const char *name, long size, long pos,
                     uint8_t *buf, size_t n)
{
    (void)user; (void)m;
    for (unsigned i = 0; i < sizeof DATA / sizeof DATA[0]; i++) {
        const data_fix *d = &DATA[i];
        if (d->offset < pos || d->offset >= pos + (long)n || d->size != size) continue;
        if (!same_name(d->file, name) || !fix_on(d->id)) continue;
        uint8_t *b = buf + (d->offset - pos);
        if (*b == d->from) *b = d->to;
    }
}

/* Most fix state belongs to machine_t already. These older host globals
 * must also be private to a speculative presentation draw: D1's limiter
 * changes future simulation timing even when real guest memory is untouched. */
typedef struct {
    uint64_t next;
    int pace_logged, best_logged, ext_n, ext_logged;
    int keypad_logged;
    uint8_t ext[D34_EXTRA][5];
    uint8_t followed[8];
    uint8_t more[16][4];
    int drawing;
} fixes_pending;

size_t fixes_pending_size(void) { return sizeof(fixes_pending); }

void fixes_pending_save(void *dst)
{
    fixes_pending *p = (fixes_pending *)dst;
    memset(p, 0, sizeof *p);
    p->next = d1_next; p->pace_logged = d1_logged; p->best_logged = d12_logged;
    p->ext_n = d34_n; p->ext_logged = d34_found_logged;
    p->keypad_logged = d3_logged;
    memcpy(p->ext, d34_ext, sizeof p->ext);
    memcpy(p->followed, d122_followed, sizeof p->followed);
    memcpy(p->more, d153_more, sizeof p->more);
    p->drawing = drawing_copy;
}

void fixes_pending_drawing(void *saved) { ((fixes_pending *)saved)->drawing = 1; }

void fixes_pending_restore(const void *src)
{
    const fixes_pending *p = (const fixes_pending *)src;
    d1_next = p->next; d1_logged = p->pace_logged; d12_logged = p->best_logged;
    d34_n = p->ext_n; d34_found_logged = p->ext_logged;
    d3_logged = p->keypad_logged;
    memcpy(d34_ext, p->ext, sizeof d34_ext);
    memcpy(d122_followed, p->followed, sizeof d122_followed);
    memcpy(d153_more, p->more, sizeof d153_more);
    drawing_copy = p->drawing;
}
