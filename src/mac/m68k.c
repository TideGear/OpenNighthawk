/* m68k.c - a small 68020 interpreter (R144): see m68k.h. */
#include "m68k.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void m68k_fail(m68k *c, const char *format, ...)
{
    if (!c->error[0]) {
        va_list ap;
        va_start(ap, format);
        vsnprintf(c->error, sizeof c->error, format, ap);
        va_end(ap);
    }
    c->stop = 1;
}

static uint32_t outside(m68k *c, uint32_t at, const char *what)
{
    m68k_fail(c, "%s outside memory at %08X, pc %06X", what, (unsigned)at, (unsigned)c->pc);
    return 0;
}

uint32_t m68k_r8(m68k *c, uint32_t at) { return at < c->size ? c->mem[at] : outside(c, at, "read"); }
uint32_t m68k_r16(m68k *c, uint32_t at)
{
    if (at >= c->size - 1) return outside(c, at, "read");
    const uint8_t *p = c->mem + at;
    return (uint32_t)p[0] << 8 | p[1];
}
uint32_t m68k_r32(m68k *c, uint32_t at)
{
    if (at >= c->size - 3) return outside(c, at, "read");
    const uint8_t *p = c->mem + at;
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
void m68k_w8(m68k *c, uint32_t at, uint32_t v) { if (at < c->size) c->mem[at] = (uint8_t)v; else outside(c, at, "write"); }
void m68k_w16(m68k *c, uint32_t at, uint32_t v)
{
    if (at >= c->size - 1) { outside(c, at, "write"); return; }
    uint8_t *p = c->mem + at;
    p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v;
}
void m68k_w32(m68k *c, uint32_t at, uint32_t v)
{
    if (at >= c->size - 3) { outside(c, at, "write"); return; }
    uint8_t *p = c->mem + at;
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

/* sizes are in bytes: 1, 2 or 4 */
static uint32_t rd(m68k *c, uint32_t at, int size) { return size == 1 ? m68k_r8(c, at) : size == 2 ? m68k_r16(c, at) : m68k_r32(c, at); }
static void wr(m68k *c, uint32_t at, int size, uint32_t v) { if (size == 1) m68k_w8(c, at, v); else if (size == 2) m68k_w16(c, at, v); else m68k_w32(c, at, v); }
static uint32_t cut(uint32_t v, int size) { return size == 1 ? v & 0xFF : size == 2 ? v & 0xFFFF : v; }
static int32_t sx(uint32_t v, int size) { return size == 1 ? (int8_t)v : size == 2 ? (int16_t)v : (int32_t)v; }
static uint32_t top(int size) { return size == 1 ? 0x80u : size == 2 ? 0x8000u : 0x80000000u; }
static void put_d(m68k *c, int r, int size, uint32_t v)
{
    if (size == 1) c->d[r] = (c->d[r] & 0xFFFFFF00u) | (v & 0xFF);
    else if (size == 2) c->d[r] = (c->d[r] & 0xFFFF0000u) | (v & 0xFFFF);
    else c->d[r] = v;
}
static uint32_t next16(m68k *c) { const uint32_t v = m68k_r16(c, c->pc); c->pc += 2; return v; }
static uint32_t next32(m68k *c) { const uint32_t v = m68k_r32(c, c->pc); c->pc += 4; return v; }
static void push32(m68k *c, uint32_t v) { c->a[7] -= 4; m68k_w32(c, c->a[7], v); }
static uint32_t pop32(m68k *c) { const uint32_t v = m68k_r32(c, c->a[7]); c->a[7] += 4; return v; }

static void nz(m68k *c, uint32_t v, int size) { v = cut(v, size); c->n = (v & top(size)) != 0; c->z = v == 0; }
static void logic(m68k *c, uint32_t v, int size) { nz(c, v, size); c->v = 0; c->c = 0; }

static uint32_t add_f(m68k *c, uint32_t a, uint32_t b, int size)
{
    a = cut(a, size); b = cut(b, size);
    const uint32_t r = cut(a + b, size), t = top(size);
    nz(c, r, size);
    c->v = ((a ^ r) & (b ^ r) & t) != 0;
    c->x = c->c = r < a;
    return r;
}
/* a - b */
static uint32_t cmp_f(m68k *c, uint32_t a, uint32_t b, int size)
{
    a = cut(a, size); b = cut(b, size);
    const uint32_t r = cut(a - b, size), t = top(size);
    nz(c, r, size);
    c->v = ((a ^ b) & (a ^ r) & t) != 0;
    c->c = b > a;
    return r;
}
static uint32_t sub_f(m68k *c, uint32_t a, uint32_t b, int size) { const uint32_t r = cmp_f(c, a, b, size); c->x = c->c; return r; }
static uint32_t addx_f(m68k *c, uint32_t a, uint32_t b, int size)
{
    a = cut(a, size); b = cut(b, size);
    const uint64_t s = (uint64_t)a + b + c->x;
    const uint32_t r = cut((uint32_t)s, size), t = top(size);
    if (r) c->z = 0;
    c->n = (r & t) != 0;
    c->v = ((a ^ r) & (b ^ r) & t) != 0;
    c->x = c->c = s > (size == 4 ? 0xFFFFFFFFu : cut(0xFFFFFFFFu, size));
    return r;
}
static uint32_t subx_f(m68k *c, uint32_t a, uint32_t b, int size)
{
    a = cut(a, size); b = cut(b, size);
    const uint64_t s = (uint64_t)b + c->x;
    const uint32_t r = cut((uint32_t)(a - s), size), t = top(size);
    if (r) c->z = 0;
    c->n = (r & t) != 0;
    c->v = ((a ^ b) & (a ^ r) & t) != 0;
    c->x = c->c = s > a;
    return r;
}

static int cond(const m68k *c, unsigned cc)
{
    switch (cc) {
    case 0: return 1;
    case 1: return 0;
    case 2: return !c->c && !c->z;
    case 3: return c->c || c->z;
    case 4: return !c->c;
    case 5: return c->c;
    case 6: return !c->z;
    case 7: return c->z;
    case 8: return !c->v;
    case 9: return c->v;
    case 10: return !c->n;
    case 11: return c->n;
    case 12: return c->n == c->v;
    case 13: return c->n != c->v;
    case 14: return c->n == c->v && !c->z;
    default: return c->n != c->v || c->z;
    }
}

/* the index register of a brief or full extension word */
static uint32_t index_of(const m68k *c, unsigned w)
{
    const unsigned r = w >> 12 & 7;
    uint32_t v = w & 0x8000 ? c->a[r] : c->d[r];
    if (!(w & 0x0800)) v = (uint32_t)(int32_t)(int16_t)v;
    return v << (w >> 9 & 3);
}
static uint32_t indexed(m68k *c, uint32_t base)
{
    const unsigned w = next16(c);
    if (!(w & 0x0100)) return base + index_of(c, w) + (uint32_t)(int32_t)(int8_t)w;
    /* the 68020's full extension word */
    if (w & 0x80) base = 0;
    uint32_t bd = 0, od = 0;
    const uint32_t ix = w & 0x40 ? 0 : index_of(c, w);
    if ((w >> 4 & 3) == 2) bd = (uint32_t)(int32_t)(int16_t)next16(c); else if ((w >> 4 & 3) == 3) bd = next32(c);
    const unsigned how = w & 7;
    if ((how & 3) == 2) od = (uint32_t)(int32_t)(int16_t)next16(c); else if ((how & 3) == 3) od = next32(c);
    if (!how) return base + bd + ix;
    if (how & 4) return m68k_r32(c, base + bd) + ix + od;                 /* the index after the indirection */
    return m68k_r32(c, base + bd + ix) + od;
}

/* The address of a memory operand; modes 0, 1 and 7.4 are not addresses. */
static uint32_t ea(m68k *c, unsigned mode, unsigned r, int size)
{
    uint32_t at;
    const uint32_t step = (uint32_t)(size == 1 && r == 7 ? 2 : size);
    switch (mode) {
    case 2: return c->a[r];
    case 3: at = c->a[r]; c->a[r] += step; return at;
    case 4: c->a[r] -= step; return c->a[r];
    case 5: at = c->a[r]; return at + (uint32_t)(int32_t)(int16_t)next16(c);
    case 6: return indexed(c, c->a[r]);
    case 7:
        switch (r) {
        case 0: return (uint32_t)(int32_t)(int16_t)next16(c);
        case 1: return next32(c);
        case 2: at = c->pc; return at + (uint32_t)(int32_t)(int16_t)next16(c);
        case 3: return indexed(c, c->pc);
        }
    }
    m68k_fail(c, "addressing mode %u.%u at %06X", mode, r, (unsigned)c->pc);
    return 0;
}
static uint32_t get(m68k *c, unsigned mode, unsigned r, int size)
{
    if (mode == 0) return cut(c->d[r], size);
    if (mode == 1) return cut(c->a[r], size);
    if (mode == 7 && r == 4) return size == 4 ? next32(c) : size == 1 ? next16(c) & 0xFF : next16(c);
    return rd(c, ea(c, mode, r, size), size);
}

/* a destination that is read, changed and written */
typedef struct { unsigned mode, r; uint32_t at, v; } dest;
static dest take(m68k *c, unsigned op, int size)
{
    dest t = { op >> 3 & 7, op & 7, 0, 0 };
    if (t.mode == 0) t.v = cut(c->d[t.r], size);
    else if (t.mode == 1) t.v = c->a[t.r];
    else { t.at = ea(c, t.mode, t.r, size); t.v = rd(c, t.at, size); }
    return t;
}
static void give(m68k *c, const dest *t, int size, uint32_t v)
{
    if (t->mode == 0) put_d(c, (int)t->r, size, v);
    else if (t->mode == 1) c->a[t->r] = v;
    else wr(c, t->at, size, v);
}

static uint32_t shift(m68k *c, unsigned kind, int left, uint32_t v, unsigned n, int size)
{
    const int bits = size * 8;
    const uint32_t t = top(size);
    v = cut(v, size);
    c->v = 0;
    if (!n) { c->c = kind == 2 ? c->x : 0; nz(c, v, size); return v; }
    uint32_t last = 0;
    switch (kind) {
    case 0:                                                                 /* arithmetic */
        if (left) {
            uint8_t ov = 0;
            for (unsigned i = 0; i < n; i++) { last = (v & t) != 0; v = cut(v << 1, size); if (((v & t) != 0) != (last != 0)) ov = 1; }
            c->v = ov;
        } else {
            const int32_t s = sx(v, size);
            last = n >= (unsigned)bits ? s < 0 : (uint32_t)(s >> (n - 1)) & 1;
            v = cut((uint32_t)(s >> (n >= 31 ? 31 : n)), size);
        }
        c->x = (uint8_t)last;
        break;
    case 1:                                                                 /* logical */
        if (n > (unsigned)bits) { last = 0; v = 0; }
        else if (left) { last = v >> (bits - (int)n) & 1; v = n == (unsigned)bits ? 0 : cut(v << n, size); if (n == 32) v = 0; }
        else { last = v >> (n - 1) & 1; v = n >= 32 ? 0 : v >> n; }
        c->x = (uint8_t)last;
        break;
    case 2:                                                                 /* rotate through x */
        for (unsigned i = 0; i < n; i++) {
            if (left) { last = (v & t) != 0; v = cut(v << 1, size) | c->x; }
            else { last = v & 1; v = v >> 1 | (c->x ? t : 0); }
            c->x = (uint8_t)last;
        }
        break;
    default:                                                                /* rotate */
        for (unsigned i = 0; i < n; i++) {
            if (left) { last = (v & t) != 0; v = cut(v << 1, size) | last; }
            else { last = v & 1; v = v >> 1 | (last ? t : 0); }
        }
    }
    c->c = (uint8_t)last;
    nz(c, v, size);
    return v;
}

static uint32_t bcd(m68k *c, uint32_t a, uint32_t b, int add)
{
    int r;
    if (add) {
        r = (int)(a & 15) + (int)(b & 15) + c->x;
        if (r > 9) r += 6;
        r += (int)(a & 0xF0) + (int)(b & 0xF0);
        c->x = c->c = r > 0x9F;
        if (r > 0x9F) r += 0x60;
    } else {
        r = (int)(a & 15) - (int)(b & 15) - c->x;
        if (r < 0) r -= 6;
        r += (int)(a & 0xF0) - (int)(b & 0xF0);
        c->x = c->c = r < 0;
        if (r < 0) r -= 0x60;
    }
    if (r & 0xFF) c->z = 0;
    return (uint32_t)r & 0xFF;
}

static void bitfield(m68k *c, unsigned op)
{
    const unsigned w = next16(c), kind = op >> 8 & 7;
    int32_t off = w & 0x800 ? (int32_t)c->d[w >> 6 & 7] : (int32_t)(w >> 6 & 31);
    unsigned width = w & 0x20 ? c->d[w & 7] & 31 : w & 31;
    if (!width) width = 32;
    const unsigned r = w >> 12 & 7, mode = op >> 3 & 7, er = op & 7;
    const uint32_t mask = width == 32 ? 0xFFFFFFFFu : (1u << width) - 1;
    uint64_t v = 0;
    uint32_t at = 0, f;
    unsigned sh;
    if (mode == 0) {                                                        /* a register: the field wraps round */
        off &= 31;
        v = (uint64_t)c->d[er] << 32 | c->d[er];
        sh = 64 - (unsigned)off - width;
    } else {
        at = ea(c, mode, er, 1) + (uint32_t)(off >> 3);
        off &= 7;
        const unsigned bytes = ((unsigned)off + width + 7) / 8;
        for (unsigned i = 0; i < 8; i++) v = v << 8 | (i < bytes ? m68k_r8(c, at + i) : 0);
        sh = 64 - (unsigned)off - width;
    }
    f = (uint32_t)(v >> sh) & mask;
    c->n = f >> (width - 1) & 1; c->z = f == 0; c->v = 0; c->c = 0;
    uint32_t put;
    switch (kind) {
    case 0: return;                                                         /* bftst */
    case 1: c->d[r] = f; return;                                            /* bfextu */
    case 3: c->d[r] = f >> (width - 1) & 1 ? f | ~mask : f; return;         /* bfexts */
    case 5: { unsigned i = 0; while (i < width && !(f >> (width - 1 - i) & 1)) i++;
              c->d[r] = (w & 0x800 ? c->d[w >> 6 & 7] : (uint32_t)(w >> 6 & 31)) + i; return; }     /* bfffo */
    case 2: put = ~f & mask; break;                                         /* bfchg */
    case 4: put = 0; break;                                                 /* bfclr */
    case 6: put = mask; break;                                              /* bfset */
    default: put = c->d[r] & mask; c->n = put >> (width - 1) & 1; c->z = put == 0;          /* bfins */
    }
    if (mode == 0) {
        uint64_t m = (uint64_t)mask << sh, p = (uint64_t)put << sh;
        const uint32_t m32 = (uint32_t)(m >> 32) | (uint32_t)m, p32 = (uint32_t)(p >> 32) | (uint32_t)p;
        c->d[er] = (c->d[er] & ~m32) | p32;
    } else {
        v = (v & ~((uint64_t)mask << sh)) | (uint64_t)put << sh;
        const unsigned bytes = ((unsigned)off + width + 7) / 8;
        for (unsigned i = 0; i < bytes; i++) m68k_w8(c, at + i, (uint32_t)(v >> (56 - 8 * i)) & 0xFF);
    }
}

static void unknown(m68k *c, unsigned op) { m68k_fail(c, "instruction %04X at %06X", op, (unsigned)(c->pc - 2)); }

static void movem(m68k *c, unsigned op)
{
    const int size = op & 0x40 ? 4 : 2, load = op >> 10 & 1;
    const unsigned mode = op >> 3 & 7, r = op & 7, list = next16(c);
    if (!load && mode == 4) {                                               /* the list runs from a7 down to d0 */
        uint32_t at = c->a[r];
        const uint32_t was = at;
        for (int i = 0; i < 16; i++) if (list >> i & 1) {
            const int k = 15 - i;
            at -= (uint32_t)size;
            wr(c, at, size, k >= 8 ? (k - 8 == (int)r ? was - (uint32_t)size : c->a[k - 8]) : c->d[k]);
        }
        c->a[r] = at;
        return;
    }
    uint32_t at = mode == 3 ? c->a[r] : ea(c, mode, r, size);
    for (int k = 0; k < 16; k++) if (list >> k & 1) {
        if (load) {
            const uint32_t v = (uint32_t)sx(rd(c, at, size), size);
            if (k >= 8) c->a[k - 8] = v; else c->d[k] = v;
        } else wr(c, at, size, k >= 8 ? c->a[k - 8] : c->d[k]);
        at += (uint32_t)size;
    }
    if (mode == 3) c->a[r] = at;
}

static void group0(m68k *c, unsigned op)
{
    const unsigned mode = op >> 3 & 7, r = op & 7;
    if (op & 0x100 || (op & 0xF00) == 0x800) {                              /* single bits */
        if (op & 0x100 && mode == 1) { unknown(c, op); return; }            /* movep */
        unsigned bit = op & 0x100 ? c->d[op >> 9 & 7] : next16(c);
        const unsigned kind = op >> 6 & 3;
        const int size = mode == 0 ? 4 : 1;
        bit &= mode == 0 ? 31 : 7;
        if (kind == 0) { c->z = !(get(c, mode, r, size) >> bit & 1); return; }
        const dest t = take(c, op, size);
        c->z = !(t.v >> bit & 1);
        give(c, &t, size, kind == 1 ? t.v ^ 1u << bit : kind == 2 ? t.v & ~(1u << bit) : t.v | 1u << bit);
        return;
    }
    const unsigned what = op >> 9 & 7;
    if ((op >> 6 & 3) == 3 || what == 7) { unknown(c, op); return; }
    const int size = 1 << (op >> 6 & 3);
    const uint32_t imm = size == 4 ? next32(c) : cut(next16(c), size);
    if (mode == 7 && r == 4) { unknown(c, op); return; }                    /* to the condition codes */
    if (what == 6) { cmp_f(c, get(c, mode, r, size), imm, size); return; }
    const dest t = take(c, op, size);
    uint32_t v = 0;
    switch (what) {
    case 0: v = t.v | imm; logic(c, v, size); break;
    case 1: v = t.v & imm; logic(c, v, size); break;
    case 2: v = sub_f(c, t.v, imm, size); break;
    case 3: v = add_f(c, t.v, imm, size); break;
    case 5: v = t.v ^ imm; logic(c, v, size); break;
    default: unknown(c, op); return;
    }
    give(c, &t, size, v);
}

static void muldiv_long(m68k *c, unsigned op)
{
    const unsigned w = next16(c), lo = w >> 12 & 7, hi = w & 7;
    const uint32_t s = get(c, op >> 3 & 7, op & 7, 4);
    const int sgn = w >> 11 & 1, wide = w >> 10 & 1;
    if (!(op & 0x40)) {
        const uint64_t p = sgn ? (uint64_t)((int64_t)(int32_t)c->d[lo] * (int32_t)s) : (uint64_t)c->d[lo] * s;
        c->c = 0;
        if (wide) { c->d[hi] = (uint32_t)(p >> 32); c->d[lo] = (uint32_t)p; c->n = p >> 63 & 1; c->z = p == 0; c->v = 0; }
        else {
            c->d[lo] = (uint32_t)p;
            nz(c, (uint32_t)p, 4);
            c->v = sgn ? (int64_t)p != (int32_t)p : p >> 32 != 0;
        }
        return;
    }
    if (!s) { m68k_fail(c, "division by zero at %06X", (unsigned)c->pc); return; }
    c->c = 0;
    if (sgn) {
        const int64_t n = wide ? (int64_t)((uint64_t)c->d[hi] << 32 | c->d[lo]) : (int32_t)c->d[lo];
        const int64_t dv = (int32_t)s;
        if (n == INT64_MIN && dv == -1) { c->v = 1; return; }
        const int64_t q = n / dv, m = n % dv;
        if (q != (int32_t)q) { c->v = 1; return; }
        if (hi != lo) c->d[hi] = (uint32_t)m;
        c->d[lo] = (uint32_t)q;
    } else {
        const uint64_t n = wide ? (uint64_t)c->d[hi] << 32 | c->d[lo] : c->d[lo];
        const uint64_t q = n / s, m = n % s;
        if (q >> 32) { c->v = 1; return; }
        if (hi != lo) c->d[hi] = (uint32_t)m;
        c->d[lo] = (uint32_t)q;
    }
    c->v = 0;
    nz(c, c->d[lo], 4);
}

static void group4(m68k *c, unsigned op)
{
    const unsigned mode = op >> 3 & 7, r = op & 7;
    if ((op & 0x1C0) == 0x1C0 && !(op >> 9 & 7 && 0) && (op & 0xFF8) != 0x9C0) {                       /* lea; 49C0 is extb.l */
        if (mode < 2 || mode == 3 || mode == 4) { unknown(c, op); return; }
        c->a[op >> 9 & 7] = ea(c, mode, r, 4);
        return;
    }
    if ((op & 0xFF8) == 0x9C0) { c->d[r] = (uint32_t)(int32_t)(int8_t)c->d[r]; logic(c, c->d[r], 4); return; }
    if (op & 0x100) { unknown(c, op); return; }                             /* chk */
    const int size = 1 << (op >> 6 & 3);
    switch (op >> 8 & 15) {
    case 0x0: case 0x2: case 0x4: case 0x6: {
        if (size == 8) {                                                    /* to and from the condition codes and the status register */
            if ((op & 0xFC0) == 0x4C0) {
                const uint32_t v = get(c, mode, r, 2);
                c->x = v >> 4 & 1; c->n = v >> 3 & 1; c->z = v >> 2 & 1; c->v = v >> 1 & 1; c->c = v & 1;
                return;
            }
            if ((op & 0xFC0) == 0x0C0 || (op & 0xFC0) == 0x2C0) {
                const uint32_t v = (uint32_t)(c->x << 4 | c->n << 3 | c->z << 2 | c->v << 1 | c->c);
                if (mode == 0) put_d(c, (int)r, 2, v); else m68k_w16(c, ea(c, mode, r, 2), v);
                return;
            }
            unknown(c, op);
            return;
        }
        if ((op >> 8 & 15) == 2) {                                          /* clr */
            if (mode == 0) put_d(c, (int)r, size, 0); else wr(c, ea(c, mode, r, size), size, 0);
            c->n = 0; c->z = 1; c->v = 0; c->c = 0;
            return;
        }
        const dest t = take(c, op, size);
        uint32_t v;
        if ((op >> 8 & 15) == 0) v = subx_f(c, 0, t.v, size);
        else if ((op >> 8 & 15) == 4) v = sub_f(c, 0, t.v, size);
        else { v = cut(~t.v, size); logic(c, v, size); }
        give(c, &t, size, v);
        return;
    }
    case 0x8:
        if ((op & 0xFF8) == 0x808) { push32(c, c->a[r]); const uint32_t dsp = next32(c); c->a[r] = c->a[7]; c->a[7] += dsp; return; }      /* link.l */
        if ((op & 0xC0) == 0) { const dest t = take(c, op, 1); give(c, &t, 1, bcd(c, 0, t.v, 0)); return; }
        if ((op & 0xF8) == 0x40) { c->d[r] = c->d[r] >> 16 | c->d[r] << 16; logic(c, c->d[r], 4); return; }
        if ((op & 0xC0) == 0x40) { const uint32_t at = ea(c, mode, r, 4); push32(c, at); return; }
        if (mode == 0) {
            if (op & 0x40) { c->d[r] = (uint32_t)(int32_t)(int16_t)c->d[r]; logic(c, c->d[r], 4); }
            else { put_d(c, (int)r, 2, (uint32_t)(int32_t)(int8_t)c->d[r]); logic(c, c->d[r], 2); }
            return;
        }
        movem(c, op);
        return;
    case 0xA:
        if (size == 8) { const dest t = take(c, op, 1); logic(c, t.v, 1); give(c, &t, 1, t.v | 0x80); return; }     /* tas */
        logic(c, get(c, mode, r, size), size);
        return;
    case 0xC:
        if (op & 0x80) { movem(c, op); return; }
        muldiv_long(c, op);
        return;
    case 0xE:
        if ((op & 0xC0) == 0x80 || (op & 0xC0) == 0xC0) {
            const uint32_t at = ea(c, mode, r, 4);
            if (!(op & 0x40)) push32(c, c->pc);
            c->pc = at;
            return;
        }
        switch (op & 0xF8) {
        case 0x50: { push32(c, c->a[r]); const uint32_t dsp = (uint32_t)(int32_t)(int16_t)next16(c); c->a[r] = c->a[7]; c->a[7] += dsp; return; }
        case 0x58: c->a[7] = c->a[r]; c->a[r] = pop32(c); return;
        }
        switch (op) {
        case 0x4E71: return;
        case 0x4E74: { const uint32_t dsp = (uint32_t)(int32_t)(int16_t)next16(c); c->pc = pop32(c); c->a[7] += dsp; return; }
        case 0x4E75: c->pc = pop32(c); return;
        }
    }
    unknown(c, op);
}

/* The few small loops the program spends half its time in, done at once: fills, copies that leave a colour out, the walk along
 * an edge that notes each row's ends, a search in a text. `c->pc` is at the top of a loop that has just branched back. Every
 * pass but the last is done here, so the registers and the flags the loop leaves behind are the interpreter's own. */
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static void add_w(uint32_t *d, int v) { *d = (*d & 0xFFFF0000u) | ((*d + (uint32_t)v) & 0xFFFF); }
static int room(const m68k *c, uint32_t at, uint32_t n) { return at < c->size && n <= c->size - at; }

/* 9:00A08 (flat) and 9:00A3C (steep): from register d1 or d2, the error, and d3, the points left */
static void edge(m68k *c, int steep, int entered_low, uint32_t top_pc)
{
    uint32_t *e = &c->d[steep ? 2 : 1];
    const int less = (int16_t)c->d[steep ? 1 : 2], more = (int16_t)c->a[1], down = (int16_t)c->d[5];
    int low = entered_low;
    if (down != 2 && down != -2) return;
    while ((c->d[3] & 0xFFFF) != 0) {
        if (!room(c, c->a[2], 4) || !room(c, c->a[3], 4) || c->a[2] < 2 || c->a[3] < 2) break;
        uint8_t *first = c->mem + c->a[3], *last = c->mem + c->a[2];
        const int x = (int16_t)c->d[7];
        if (!low) {
            if (steep) {
                if (x < (int16_t)be16(first)) { first[0] = (uint8_t)(x >> 8); first[1] = (uint8_t)x; }
                if (x > (int16_t)be16(last)) { last[0] = (uint8_t)(x >> 8); last[1] = (uint8_t)x; }
            }
            add_w(e, -less);
            low = (int16_t)*e < 0;
            if (!low) {
                if (steep) { c->a[3] += (uint32_t)down; c->a[2] += (uint32_t)down; } else add_w(&c->d[7], 1);
                add_w(&c->d[3], -1);
                continue;
            }
        }
        if (!steep && x > (int16_t)be16(last)) { last[0] = (uint8_t)(x >> 8); last[1] = (uint8_t)x; }
        add_w(&c->d[3], -1);
        add_w(e, more);
        c->a[3] += (uint32_t)down; c->a[2] += (uint32_t)down;
        add_w(&c->d[7], 1);
        low = 0;
        if (!steep) {
            const int y = (int16_t)c->d[7];
            first = c->mem + c->a[3];
            if (y < (int16_t)be16(first)) { first[0] = (uint8_t)(y >> 8); first[1] = (uint8_t)y; }
        }
    }
    if (low) return;                                        /* (out of memory in the middle: cannot happen, the pass begins again) */
    c->pc = top_pc;
}

static void loops(m68k *c)
{
    const uint32_t at = c->pc;
    if (at < 0x40 || !room(c, at, 0x40)) return;
    const uint8_t *p = c->mem + at;
    const unsigned op = be16(p);
    if ((op & 0xF1F8) == 0x10C0 || (op & 0xF1F8) == 0x20C0) {
        const unsigned w = be16(p + 2), to = op >> 9 & 7, from = op & 7, size = op >> 12 == 1 ? 1 : 4;
        if ((w & 0xFFF8) == 0x51C8 && be16(p + 4) == 0xFFFC && (w & 7) != from) {              /* move Dn,(An)+; dbra */
            const uint32_t n = c->d[w & 7] & 0xFFFF, v = c->d[from];
            if (!n || !room(c, c->a[to], n * size)) return;
            uint8_t *q = c->mem + c->a[to];
            if (size == 1 || (v & 0xFF) * 0x01010101u == v) memset(q, (int)(v & 0xFF), (size_t)n * size);
            else for (uint32_t k = 0; k < n; k++, q += 4) { q[0] = (uint8_t)(v >> 24); q[1] = (uint8_t)(v >> 16); q[2] = (uint8_t)(v >> 8); q[3] = (uint8_t)v; }
            c->a[to] += n * size;
            put_d(c, (int)(w & 7), 2, 0);
        } else if (op == 0x18C7 && !memcmp(p + 2, "\x30\x05\x53\x45\x4A\x40\x66\xF6", 8)) {   /* 3:02EBA, a filled box */
            const uint32_t n = c->d[5] & 0xFFFF;
            if (!n || !room(c, c->a[4], n)) return;
            memset(c->mem + c->a[4], (int)(c->d[7] & 0xFF), n);
            c->a[4] += n;
            put_d(c, 5, 2, 0);
        }
        return;
    }
    switch (op) {
    case 0x9242:                                                                                /* 9:00A20, an edge flatter than it is wide */
        if (!memcmp(p - 24, "\xBE\x52\x6F\x02\x34\x87\x53\x43\x6B\x4E\xD2\x49\xD6\xC5\xD4\xC5\x52\x47\xBE\x53\x6C\x02\x36\x87\x92\x42\x6B\xE4\x52\x47\x51\xCB\xFF\xF8", 34)) edge(c, 0, 0, at);
        return;
    case 0xBE52:                                                                                /* 9:00A08 */
        if (!memcmp(p, "\xBE\x52\x6F\x02\x34\x87\x53\x43\x6B\x4E\xD2\x49\xD6\xC5\xD4\xC5\x52\x47\xBE\x53\x6C\x02\x36\x87\x92\x42\x6B\xE4\x52\x47\x51\xCB\xFF\xF8", 34)) edge(c, 0, 1, at + 24);
        return;
    case 0xBE53:                                                                                /* 9:00A48, a steep one */
        if (!memcmp(p - 12, "\x53\x43\x6B\x20\xD4\x49\xD6\xC5\xD4\xC5\x52\x47\xBE\x53\x6C\x02\x36\x87\xBE\x52\x6F\x02\x34\x87\x94\x41\x6B\xE4\xD6\xC5\xD4\xC5\x51\xCB\xFF\xEA", 36)) edge(c, 1, 0, at);
        return;
    case 0x5343:                                                                                /* 9:00A3C */
        if (!memcmp(p, "\x53\x43\x6B\x20\xD4\x49\xD6\xC5\xD4\xC5\x52\x47\xBE\x53\x6C\x02\x36\x87\xBE\x52\x6F\x02\x34\x87\x94\x41\x6B\xE4\xD6\xC5\xD4\xC5\x51\xCB\xFF\xEA", 36)) edge(c, 1, 1, at + 12);
        return;
    case 0xB413: {                                                                              /* 3:0432E, a row of a picture without its clear colour */
        const uint32_t n = c->d[0] & 0xFFFF;
        if (!n || memcmp(p, "\xB4\x13\x67\x02\x14\x93\x52\x8B\x52\x8A\x51\xC8\xFF\xF4", 14) || !room(c, c->a[3], n) || !room(c, c->a[2], n)) return;
        const uint8_t *from = c->mem + c->a[3], clear = (uint8_t)c->d[2];
        uint8_t *to = c->mem + c->a[2];
        for (uint32_t k = 0; k < n; k++) if (from[k] != clear) to[k] = from[k];
        c->a[3] += n; c->a[2] += n;
        put_d(c, 0, 2, 0);
        return;
    }
    case 0x0C18: {                                                                              /* 11:0136A, a letter's row */
        const uint32_t n = c->d[5] & 0xFFFF;
        if (!n || memcmp(p, "\x0C\x18\x00\x02\x67\x02\x12\x83\x52\x89\x51\xCD\xFF\xF4", 14) || !room(c, c->a[0], n) || !room(c, c->a[1], n)) return;
        const uint8_t *from = c->mem + c->a[0], ink = (uint8_t)c->d[3];
        uint8_t *to = c->mem + c->a[1];
        for (uint32_t k = 0; k < n; k++) if (from[k] != 2) to[k] = ink;
        c->a[0] += n; c->a[1] += n;
        put_d(c, 5, 2, 0);
        return;
    }
    case 0xBE14: {                                                                              /* 3:02D7A, one colour for another */
        const uint32_t n = c->d[4] & 0xFFFF;
        if (!n || memcmp(p, "\xBE\x14\x66\x02\x18\x86\x52\x8C\x30\x04\x53\x44\x4A\x40\x66\xF0", 16) || !room(c, c->a[4], n)) return;
        uint8_t *q = c->mem + c->a[4];
        for (uint32_t k = 0; k < n; k++) if (q[k] == (uint8_t)c->d[7]) q[k] = (uint8_t)c->d[6];
        c->a[4] += n;
        put_d(c, 4, 2, 0);
        return;
    }
    case 0x1419:                                                                                /* 4:05CBA, a letter in a text */
        if (memcmp(p, "\x14\x19\x67\xF4\xB4\x01\x66\xF8", 8)) return;
        while (c->a[1] < c->size && c->mem[c->a[1]] && c->mem[c->a[1]] != (uint8_t)c->d[1]) c->a[1]++;
        return;
    }
}

#ifdef M68K_PLAIN                                           /* tools/mac_loops_check: every pass by the interpreter */
#define LOOPS(c, dsp) (void)(dsp)
#else
#define LOOPS(c, dsp) do { if ((dsp) >= (uint32_t)-28) loops(c); } while (0)
#endif

static void step(m68k *c)
{
    const unsigned op = next16(c), mode = op >> 3 & 7, r = op & 7, r9 = op >> 9 & 7;
    c->count++;
    switch (op >> 12) {
    case 0x0: group0(c, op); return;
    case 0x1: case 0x2: case 0x3: {
        const int size = op >> 12 == 1 ? 1 : op >> 12 == 3 ? 2 : 4;
        const uint32_t v = get(c, mode, r, size);
        const unsigned dm = op >> 6 & 7;
        if (dm == 1) { c->a[r9] = (uint32_t)sx(v, size); return; }
        if (dm == 0) put_d(c, (int)r9, size, v); else wr(c, ea(c, dm, r9, size), size, v);
        logic(c, v, size);
        return;
    }
    case 0x4: group4(c, op); return;
    case 0x5: {
        if ((op & 0xC0) == 0xC0) {
            const unsigned cc = op >> 8 & 15;
            if (mode == 1) {                                                /* dbcc */
                const uint32_t at = c->pc;
                const uint32_t dsp = (uint32_t)(int32_t)(int16_t)next16(c);
                if (!cond(c, cc)) {
                    const uint32_t v = (c->d[r] - 1) & 0xFFFF;
                    put_d(c, (int)r, 2, v);
                    if (v != 0xFFFF) { c->pc = at + dsp; LOOPS(c, dsp); }
                }
                return;
            }
            if (mode == 7 && r >= 2) { unknown(c, op); return; }            /* trapcc */
            const uint32_t v = cond(c, cc) ? 0xFF : 0;
            if (mode == 0) put_d(c, (int)r, 1, v); else m68k_w8(c, ea(c, mode, r, 1), v);
            return;
        }
        const int size = 1 << (op >> 6 & 3);
        const uint32_t q = r9 ? r9 : 8;
        if (mode == 1) { c->a[r] = op & 0x100 ? c->a[r] - q : c->a[r] + q; return; }
        const dest t = take(c, op, size);
        give(c, &t, size, op & 0x100 ? sub_f(c, t.v, q, size) : add_f(c, t.v, q, size));
        return;
    }
    case 0x6: {
        const uint32_t at = c->pc;
        uint32_t dsp = (uint32_t)(int32_t)(int8_t)op;
        if ((op & 0xFF) == 0) dsp = (uint32_t)(int32_t)(int16_t)next16(c); else if ((op & 0xFF) == 0xFF) dsp = next32(c);
        const unsigned cc = op >> 8 & 15;
        if (cc == 1) push32(c, c->pc);
        if (cc == 1 || cond(c, cc)) { c->pc = at + dsp; if (cc > 1) LOOPS(c, dsp); }
        return;
    }
    case 0x7:
        if (op & 0x100) { unknown(c, op); return; }
        c->d[r9] = (uint32_t)(int32_t)(int8_t)op;
        logic(c, c->d[r9], 4);
        return;
    case 0x8: case 0xC: {
        const unsigned om = op >> 6 & 7;
        if (om == 3 || om == 7) {                                           /* word multiply and divide */
            const uint32_t s = get(c, mode, r, 2);
            if (op >> 12 == 0xC) { c->d[r9] = om == 3 ? (c->d[r9] & 0xFFFF) * s : (uint32_t)((int32_t)(int16_t)c->d[r9] * (int32_t)(int16_t)s); logic(c, c->d[r9], 4); return; }
            if (!s) { m68k_fail(c, "division by zero at %06X", (unsigned)c->pc); return; }
            c->c = 0;
            if (om == 3) {
                const uint32_t q = c->d[r9] / s;
                if (q > 0xFFFF) { c->v = 1; return; }
                c->d[r9] = c->d[r9] % s << 16 | q;
                c->v = 0; nz(c, q, 2);
            } else {
                const int64_t n = (int32_t)c->d[r9], dv = (int16_t)s, q = n / dv;
                if (q != (int16_t)q) { c->v = 1; return; }
                c->d[r9] = (uint32_t)(n % dv) << 16 | ((uint32_t)q & 0xFFFF);
                c->v = 0; nz(c, (uint32_t)q, 2);
            }
            return;
        }
        if (om >= 4 && mode < 2) {
            if (om == 4) {                                                  /* sbcd, abcd */
                const int add = op >> 12 == 0xC;
                if (mode == 0) put_d(c, (int)r9, 1, bcd(c, c->d[r9] & 0xFF, c->d[r] & 0xFF, add));
                else { const uint32_t s = m68k_r8(c, ea(c, 4, r, 1)), at = ea(c, 4, r9, 1); m68k_w8(c, at, bcd(c, m68k_r8(c, at), s, add)); }
                return;
            }
            if (op >> 12 == 8) { unknown(c, op); return; }
            uint32_t t;                                                     /* exg */
            if (om == 5 && mode == 0) { t = c->d[r9]; c->d[r9] = c->d[r]; c->d[r] = t; }
            else if (om == 5) { t = c->a[r9]; c->a[r9] = c->a[r]; c->a[r] = t; }
            else if (om == 6 && mode == 1) { t = c->d[r9]; c->d[r9] = c->a[r]; c->a[r] = t; }
            else unknown(c, op);
            return;
        }
        const int size = 1 << (om & 3);
        if (om < 4) {
            const uint32_t v = op >> 12 == 8 ? cut(c->d[r9], size) | get(c, mode, r, size) : cut(c->d[r9], size) & get(c, mode, r, size);
            put_d(c, (int)r9, size, v);
            logic(c, v, size);
        } else {
            const dest t = take(c, op, size);
            const uint32_t v = op >> 12 == 8 ? t.v | cut(c->d[r9], size) : t.v & cut(c->d[r9], size);
            give(c, &t, size, v);
            logic(c, v, size);
        }
        return;
    }
    case 0x9: case 0xD: {
        const unsigned om = op >> 6 & 7;
        const int add = op >> 12 == 0xD;
        if (om == 3 || om == 7) {
            const int size = om == 3 ? 2 : 4;
            const uint32_t v = (uint32_t)sx(get(c, mode, r, size), size);
            c->a[r9] = add ? c->a[r9] + v : c->a[r9] - v;
            return;
        }
        const int size = 1 << (om & 3);
        if (om >= 4 && mode < 2) {                                          /* addx, subx */
            if (mode == 0) put_d(c, (int)r9, size, add ? addx_f(c, c->d[r9], c->d[r], size) : subx_f(c, c->d[r9], c->d[r], size));
            else {
                const uint32_t s = rd(c, ea(c, 4, r, size), size), at = ea(c, 4, r9, size), t = rd(c, at, size);
                wr(c, at, size, add ? addx_f(c, t, s, size) : subx_f(c, t, s, size));
            }
            return;
        }
        if (om < 4) {
            const uint32_t s = get(c, mode, r, size);
            put_d(c, (int)r9, size, add ? add_f(c, c->d[r9], s, size) : sub_f(c, c->d[r9], s, size));
        } else {
            const dest t = take(c, op, size);
            give(c, &t, size, add ? add_f(c, t.v, c->d[r9], size) : sub_f(c, t.v, c->d[r9], size));
        }
        return;
    }
    case 0xA:
        c->trap(c, op);
        return;
    case 0xB: {
        const unsigned om = op >> 6 & 7;
        if (om == 3 || om == 7) { const int size = om == 3 ? 2 : 4; cmp_f(c, c->a[r9], (uint32_t)sx(get(c, mode, r, size), size), 4); return; }
        const int size = 1 << (om & 3);
        if (om < 4) { cmp_f(c, c->d[r9], get(c, mode, r, size), size); return; }
        if (mode == 1) { const uint32_t s = rd(c, ea(c, 3, r, size), size); cmp_f(c, rd(c, ea(c, 3, r9, size), size), s, size); return; }
        const dest t = take(c, op, size);
        const uint32_t v = t.v ^ cut(c->d[r9], size);
        give(c, &t, size, v);
        logic(c, v, size);
        return;
    }
    case 0xE:
        if ((op & 0xC0) == 0xC0) {
            if (op & 0x800) { bitfield(c, op); return; }
            const dest t = take(c, op, 2);
            give(c, &t, 2, shift(c, op >> 9 & 3, op >> 8 & 1, t.v, 1, 2));
            return;
        }
        {
            const int size = 1 << (op >> 6 & 3);
            const unsigned n = op & 0x20 ? c->d[r9] & 63 : r9 ? r9 : 8;
            put_d(c, (int)r, size, shift(c, op >> 3 & 3, op >> 8 & 1, c->d[r], n, size));
        }
        return;
    default:
        unknown(c, op);
    }
}

int m68k_run(m68k *c, uint32_t until, uint64_t limit)
{
    c->stop = 0;
    const uint64_t end = c->count + limit;
    while (c->pc != until) {
        if (c->count >= end) { m68k_fail(c, "still running after %llu instructions, pc %06X", (unsigned long long)limit, (unsigned)c->pc); return 0; }
        step(c);
        if (c->stop) return 0;
    }
    return 1;
}
