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

/* D8, the laser-guided bomb's pitch clamp. After the guidance writes its pitch demand, VGAME 0x6C0F
 * compares the bomb's pitch with -2048 and, when it is greater (shallower than 11.25 degrees down),
 * stores -2048 (0x6C17): the bomb can dive harder than that and never less, so the guidance can
 * steepen a dive and nothing else, and a bomb released beyond Z / 6.4 of range falls short. With the
 * fix the compare and the store are skipped and the guidance's own demand stands. */
static F117_TLS int d8_logged;
static int fix_d8_clamp(machine_t *m)
{
    cpu_t *c = &m->cpu;
    if (!d8_logged) {
        d8_logged = 1;
        dos_log(m, "[fix D8] bomb pitch clamp skipped @%llu\n", (unsigned long long)c->icount);
    }
    c->op_cs = c->seg[S_CS];
    c->op_ip = c->ip;
    c->ip = 0x6C1D;
    c->icount += 2;                  /* the compare and the jle */
    return 1;
}

/* D6, "stealth mountains". VGAME's detection (0x5582) multiplies range, bias and the cover of the
 * player's own 2,048-unit sector, cover = [0xB1A0 + (x >> 11) + ((y >> 11) << 4)] & 0x0C. Twenty sectors
 * of the shipped worlds (12 in CE, 7 in NC, 1 in CU) have cover 0, so nothing can ever detect the player in
 * them, from any bearing: flat ground, no base or carrier among them. Not proven a defect (docs/bugs.md D6);
 * with the fix a cover of 0 reads as the lowest nonzero value, 4, so those sectors are no better than any
 * other. The two instructions at 0x55EB (the load and the AND) are replaced. */
static F117_TLS int d6_logged;
static int fix_d6_cover(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t off = (uint16_t)(c->r[R_BX] + c->r[R_SI] + 0xB1A0);
    if (seg_read16(c, c->seg[S_DS], off) & 0x0C) return 0;       /* any other sector: the original's load and AND */
    if (!d6_logged) {
        d6_logged = 1;
        dos_log(m, "[fix D6] cover 0 read as 4 @%llu (sector byte at DS:%04X)\n", (unsigned long long)c->icount, off);
    }
    c->op_cs = c->seg[S_CS];
    c->op_ip = c->ip;
    c->r[R_AX] = 4;
    /* The flags an AND leaves for the result 4: CF, OF, PF, ZF, SF clear (the IMUL that follows overwrites them). */
    c->flags &= (uint16_t)~(0x0001u | 0x0004u | 0x0040u | 0x0080u | 0x0800u);
    c->ip = 0x55F2;
    c->icount += 2;                  /* the load and the AND */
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

/* Q21. The steering bracket's half-width [DEBE] is worked out at 0xAE9F from
 * the bracket corner [bp-30h]/[bp-2Eh] when the weapon type [bp-12h] is 1Eh.
 * The code that computes that corner (0xAD79-0xADDC) is skipped when the
 * aircraft is banked 45 degrees or more (|[2DF2]| >= 2000h, tested at
 * 0xAD81), so on that path the corner is stale stack and the width is
 * garbage. Chosen behaviour (owner, 25 October 2026): keep the previous
 * frame's width, that is, go on to 0xAEDE without storing. The roll test is
 * the original's: the 16-bit absolute value, compared signed. */
static int fix_q21_bracket_width(machine_t *m)
{
    cpu_t *c = &m->cpu;
    const uint16_t ss = c->seg[S_SS];
    if (seg_read16(c, ss, (uint16_t)(c->r[R_BP] - 0x12)) != 0x1E) return 0;
    const int16_t roll = (int16_t)seg_read16(c, c->seg[S_DS], 0x2DF2);
    const int16_t magnitude = (int16_t)(roll < 0 ? -roll : roll);
    if (magnitude < 0x2000) return 0;
    c->op_cs = c->seg[S_CS]; c->op_ip = c->ip;
    c->ip = 0xAEDE;
    c->icount++;
    return 1;
}

/* D105. The parked jets the game puts beside a field's runway end (VGAME
 * 0x03F3B, in the per-frame world update: the field's position plus 0Ah map
 * units east and ((field + slot) & 3) * 10h north, on the ground, marked busy so
 * the approach traffic never takes them) land wherever that offset falls. At
 * Siconella the nearer of the two stands nose-first inside the control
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

static const recomp_override OVERRIDES[] = {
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
    { "Q21", "VGAME.EXE", VGAME_47304, 0x0000, 0xAE9F, fix_q21_bracket_width, "steering bracket keeps its width when banked 45 degrees or more" },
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
    { "D8", "VGAME.EXE", VGAME_47304, 0x0000, 0x6C0F, fix_d8_clamp, "the laser-guided bomb's pitch clamp, skipped" },
    { "D6", "VGAME.EXE", VGAME_47304, 0x0000, 0x55EB, fix_d6_cover, "detection: a sector cover of 0 reads as 4" },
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
    /* D109. Level 3 tile 19 places patch 125h at (0,1024,1024).
     * Clear only the high byte of z in the loaded data. */
    { "D109", "ME.3DT", 3164, 2401, 0x04, 0x00 },
    { "D4", "LB.WLD", 2159, 0x53A, 0x00, 0x01 },
    { "D4", "ME.WLD", 2146, 0x597, 0x00, 0x01 },
    { "D4", "NC.WLD", 2383, 0x607, 0x00, 0x01 },
    { "D4", "NC.WLD", 2383, 0x1F1, 0x08, 0x09 },
    { "D4", "NC.WLD", 2383, 0x201, 0x08, 0x09 },
};

static const struct { const char *id, *what; } FIXES[] = {
    { "Q12b", "projectile map markers are always 2x2 instead of reading their size from saved SI" },
    { "D101", "the Transfer page erases only a remembered tick, never an unwritten stack slot" },
    { "Q23", "the roster fix-up masks every record's realism word, not record 0's ten times" },
    { "D18", "an airbase with no name is printed as nothing in the objective sentences instead of (null)" },
    { "Q13b", "the written orders test the landing base's record instead of the departure base's before naming the landing base" },
    { "Q4", "joystick axis scaling reads a zero calibrated span as the centre instead of raising a divide error" },
    { "Q22", "the armoury shortage greys out as many weapons as it draws, instead of counting a repeated draw twice" },
    { "Q21", "the steering bracket keeps the previous frame's width when banked 45 degrees or more, instead of computing it from stale stack" },
    { "Q13a", "a unit with no sensor reports a far range instead of stale stack to the detection tests" },
    { "Q20", "a briefing-map click no longer leaves its popup stuck on the map" },
    { "Q19", "the Enemy Troops overlay draws every troop cell instead of resuming its scan from a pixel coordinate" },
    { "Q18", "the campaign date wraps into the next year instead of printing January 32 and later" },
    { "Q17", "pitch-ladder labels past 90 degrees mirror inside the table instead of reading past it" },
    { "Q15", "AdLib noise take-over on generator B tests B's own count, not A's" },
    { "Q16", "MT-32 volume and pan modulation saturate at 0 and 7Fh instead of running into status bytes" },
    { "D105", "a jet parked at a runway end stands clear of the buildings instead of nose-first inside the Siconella tower's base" },
    { "D106", "a parked or taxiing aircraft seen from the air has only the shadow under it, not a second one cutting through it above the wings" },
    { "D104", "the PC speaker's engine note follows the airspeed and stops at a standstill" },
    { "Q14", "an overdue objective shows \"Time expired\" instead of the stale deadline" },
    { "Q12", "the cannon's ground test is given the unit it hit, not a stale stack word" },
    { "Q7", "zoomed views use object distance instead of the frustum limit for detail and far clipping" },
    { "D1", "frames are capped at 11.6 fps above 9 MIPS, matching the parked GOG baseline" },
    { "D1TTL", "long-lived incoming missiles can hit when their lifetime exceeds 32767 frames" },
    { "D1SLOT", "cancelled incoming missiles release their launcher slots instead of underflowing life to FFFF" },
    { "D1PROX", "incoming proximity uses a swept band calibrated to terminal speed at S=9" },
    { "D1REAL", "real-time simulation (app default fifteen/thirty steps/s; --sim-hz 8 selects legacy cadence)" },
    { "D1ACCEL", "incoming missile acceleration uses the S=9 rate per simulated second" },
    { "D2", "AdLib speech plays without stopping the game or risking its busy-wait hang" },
    { "D11", "saves are written to a temporary file and renamed into place, so an interrupted save keeps the old roster" },
    { "D4", "secret-airstrip missions in Libya, North Cape and the Middle East" },
    { "D5", "supply drops earn their delivery credit" },
    { "D12", "END's best-rating and total tally treats ratings as signed" },
    { "D34", "the destroyed-object table keeps records past 30 without overwriting" },
    { "D8", "the laser-guided bomb's guidance can flatten its dive: the 11.25-degree pitch clamp is skipped" },
    { "D3", "keypad digits answer SETUP's sound question with NumLock off, instead of quitting to DOS" },
    { "D6", "no terrain sector hides the player completely: a detection cover of 0 reads as the lowest nonzero cover" },
    { "SEA", "close the green seam in Vietnam's open water" },
    { "D108", "a Persian Gulf bridge's north ramp ends beside the pad at its end instead of inside the pad's corner building (96 places)" },
    { "D109", "OPTION (off unless named): lower ten floating Middle East desert patches to the ground" },
    { "D107", "AdLib speech plays at the PC speaker driver's pitch (7,552 samples a second) instead of 5 per cent higher; only the sound's playback changes" },
    { "QUIZ", "OPTION (off unless named): START's aircraft-identification quiz, the copy protection GOG's build skips" },
};
#define NFIXES (sizeof FIXES / sizeof FIXES[0])

static int g_on[NFIXES];

/* Explicit options stay off under all and are cleared by none. */
static int is_option(const char *id) { return !strcmp(id, "QUIZ") || !strcmp(id, "D109"); }

int fixes_default_enabled(const char *id)
{
    for(unsigned i=0;i<NFIXES;i++)if(!strcmp(id,FIXES[i].id))return !is_option(id);
    return 0;
}

/* Fixes that were retired: a session log recorded while they existed still names them, and --fix accepts them, both with no effect.
 * Q11 (full-width model range) culled the two aircraft parked beside the Siconella tower, which the original draws through the
 * 16-bit wrap it removed (docs/bugs.md, "Closed"; docs/owner-issues.md R7). */
static int is_retired(const char *id) { return !strcmp(id, "Q11"); }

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
    int clamp_logged, cover_logged, keypad_logged;
    uint8_t ext[D34_EXTRA][5];
} fixes_pending;

size_t fixes_pending_size(void) { return sizeof(fixes_pending); }

void fixes_pending_save(void *dst)
{
    fixes_pending *p = (fixes_pending *)dst;
    memset(p, 0, sizeof *p);
    p->next = d1_next; p->pace_logged = d1_logged; p->best_logged = d12_logged;
    p->ext_n = d34_n; p->ext_logged = d34_found_logged;
    p->clamp_logged = d8_logged; p->cover_logged = d6_logged; p->keypad_logged = d3_logged;
    memcpy(p->ext, d34_ext, sizeof p->ext);
}

void fixes_pending_restore(const void *src)
{
    const fixes_pending *p = (const fixes_pending *)src;
    d1_next = p->next; d1_logged = p->pace_logged; d12_logged = p->best_logged;
    d34_n = p->ext_n; d34_found_logged = p->ext_logged;
    d8_logged = p->clamp_logged; d6_logged = p->cover_logged; d3_logged = p->keypad_logged;
    memcpy(d34_ext, p->ext, sizeof d34_ext);
}
