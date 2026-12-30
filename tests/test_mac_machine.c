/* The Macintosh's processor and arithmetic (src/mac, R144) without the Macintosh program: random instructions against another
 * emulator's results (m68k_vectors.h, written by tools/mac_cpu_check.py), the cases that emulator gets wrong against the
 * processor's manual, how a run ends, and the floating point against this PC's. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "m68k.h"
#include "mac_sane.h"

static int bad;
#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #x); bad++; } } while (0)

enum { ROOM = 0x10000, CODE = 0xF000 };
static uint8_t mem[ROOM];

static const struct { uint8_t words, flags, digits; uint32_t mark; uint16_t code[5]; } V[] = {
#include "m68k_vectors.h"
};

/* Row n's registers, flags and memory: vector_state and vectors in tools/mac_cpu_check.py. */
static uint32_t rnd_x;
static uint32_t rnd(void) { rnd_x ^= rnd_x << 13; rnd_x ^= rnd_x >> 17; rnd_x ^= rnd_x << 5; return rnd_x; }
static void start(m68k *c, uint32_t n, int digits)
{
    memset(c, 0, sizeof *c);
    rnd_x = n * 2654435761u + 1;
    for (int k = 0; k < 8; k++) {
        const uint32_t kind = rnd() % 6, v = rnd();
        c->d[k] = kind < 2 ? v : kind == 2 ? v % 40 : kind == 3 ? 0 : kind == 4 ? v % 600 - 300 : 0xFFFF8000u;
        if (digits) c->d[k] &= 0x77777777u;
    }
    for (int k = 0; k < 8; k++) c->a[k] = 0x5000 + 2 * (rnd() % 0x400);
    const uint32_t f = rnd();
    c->x = f >> 4 & 1; c->n = f >> 3 & 1; c->z = f >> 2 & 1; c->v = f >> 1 & 1; c->c = f & 1;
    for (uint32_t i = 0; i < ROOM; i++) mem[i] = (uint8_t)((i * i * 7 + i * 31 + (i >> 3)) & (digits ? 0x77 : 0xFF));
    c->mem = mem; c->size = ROOM; c->pc = CODE;
}
static void put16(uint32_t at, unsigned v) { mem[at] = (uint8_t)(v >> 8); mem[at + 1] = (uint8_t)v; }
static uint32_t mark(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }
static unsigned flags(const m68k *c) { return (unsigned)(c->x << 4 | c->n << 3 | c->z << 2 | c->v << 1 | c->c); }

static void random_instructions(void)
{
    for (unsigned n = 0; n < sizeof V / sizeof V[0]; n++) {
        m68k c;
        start(&c, n, V[n].digits);
        uint32_t at = CODE, h = 2166136261u;
        for (int k = 0; k < V[n].words; k++, at += 2) put16(at, V[n].code[k]);
        put16(at, 0x42F8); put16(at + 2, 0x7FF0);                           /* what the generator had behind it */
        for (at += 4; at < CODE + 48; at += 2) put16(at, 0x4E71);
        m68k_run(&c, 0xFFFFFFFFu, 1);
        for (int k = 0; k < 8; k++) h = mark(h, c.d[k]);
        for (int k = 0; k < 8; k++) h = mark(h, c.a[k]);
        h = mark(mark(h, c.pc), flags(&c) & V[n].flags);
        for (at = 0; at < ROOM; at += 4) h = mark(h, m68k_r32(&c, at));
        if (h != V[n].mark) { printf("instruction %u (%04X %04X) differs: %s\n", n, V[n].code[0], V[n].words > 1 ? V[n].code[1] : 0, c.error); bad++; }
    }
}

/* One instruction at CODE from a cleared machine. */
static m68k one(uint32_t d0, uint32_t a0, unsigned w0, unsigned w1)
{
    m68k c = { .mem = mem, .size = ROOM, .pc = CODE };
    c.d[0] = d0; c.a[0] = a0; c.a[7] = 0x6000;
    put16(CODE, w0); put16(CODE + 2, w1);
    m68k_run(&c, CODE + 2, 1);
    return c;
}

static void by_the_manual(void)
{
    memset(mem, 0, sizeof mem);
    m68k c;
    put16(0x5006, 0x8001); c = one(0, 0x5000, 0xE0E8, 6);                   /* asr.w 6(a0): keeps the sign */
    CHECK(m68k_r16(&c, 0x5006) == 0xC000 && c.n && c.c && c.x && !c.v && !c.z);
    put16(0x5000, 0x8001); c = one(0, 0x5000, 0xE2D0, 0);                   /* lsr.w (a0): does not */
    CHECK(m68k_r16(&c, 0x5000) == 0x4000 && !c.n && c.c && c.x && !c.v);
    put16(0x5000, 0x4000); c = one(0, 0x5000, 0xE1D0, 0);                   /* asl.w (a0): the sign changed */
    CHECK(m68k_r16(&c, 0x5000) == 0x8000 && c.n && !c.c && c.v);
    mem[0x5000 - 1] = 3; mem[0x5FFE] = 5; c = one(0, 0x5000, 0x9F08, 0);    /* subx.b -(a0),-(a7): a7 by two */
    CHECK(c.a[7] == 0x5FFE && c.a[0] == 0x4FFF && mem[0x5FFE] == 2);
    c = one(0, 0x5000, 0x4E97, 0);                                          /* jsr (a7): to where it pointed before the push */
    CHECK(c.pc == 0x6000 && c.a[7] == 0x5FFC && m68k_r32(&c, 0x5FFC) == CODE + 2);
    c = one(0x13, 0, 0xC100, 0); CHECK(c.d[0] == 0x26);                     /* abcd d0,d0 */
    c = one(0x13, 0, 0x8100, 0); CHECK((c.d[0] & 0xFF) == 0 && !c.c);       /* sbcd d0,d0 */
}

/* Decimal digits: every pair of two-digit numbers, with and without a carry coming in, against plain arithmetic. */
static unsigned digits(int v) { return (unsigned)(v / 10 << 4 | v % 10); }
static void decimal(void)
{
    int wrong = 0;
    for (int n = 0; n < 40000; n++) {
        const int a = n % 100, b = n / 100 % 100, x = n / 10000 & 1, add = n / 20000, sum = add ? a + b + x : a - b - x;
        m68k c = { .mem = mem, .size = ROOM, .pc = CODE };
        c.d[0] = 0x1200 | digits(a); c.d[1] = digits(b); c.x = (uint8_t)x; c.z = 1;
        put16(CODE, add ? 0xC101 : 0x8101);                                 /* abcd d1,d0; sbcd d1,d0 */
        m68k_run(&c, CODE + 2, 1);
        const int out = sum < 0 || sum > 99, want = sum < 0 ? sum + 100 : sum % 100;
        wrong += c.d[0] != (0x1200 | digits(want)) || c.c != out || c.x != out || c.z != !want;
    }
    CHECK(wrong == 0);
}

static unsigned called;
static void system_call(m68k *c, unsigned op) { called = op; if (op == 0xA9F4) c->stop = 1; }
static void endings(void)
{
    memset(mem, 0, sizeof mem);
    /* moveq #10,d1; moveq #0,d0; loop: add.l d1,d0; dbra d1,loop; trap; rts */
    static const uint16_t sum[] = { 0x720A, 0x7000, 0xD081, 0x51C9, 0xFFFC, 0xA123, 0x4E75 };
    for (unsigned k = 0; k < 7; k++) put16(CODE + 2 * k, sum[k]);
    m68k c = { .mem = mem, .size = ROOM, .pc = CODE, .trap = system_call };
    c.a[7] = 0x6000; m68k_w32(&c, 0x6000, 0x1234);
    CHECK(m68k_run(&c, 0x1234, 1000) == 1 && c.d[0] == 55 && called == 0xA123 && c.a[7] == 0x6004 && c.count == 26);
    c = (m68k){ .mem = mem, .size = ROOM, .pc = CODE, .trap = system_call }; c.a[7] = 0x6000;
    CHECK(m68k_run(&c, 0x1234, 5) == 0 && c.error[0]);                      /* the limit */
    put16(CODE, 0xF200); c = (m68k){ .mem = mem, .size = ROOM, .pc = CODE };
    CHECK(m68k_run(&c, 0x1234, 5) == 0 && c.stop && strstr(c.error, "F200"));                /* an instruction it does not have */
    put16(CODE, 0x2010); c = (m68k){ .mem = mem, .size = ROOM, .pc = CODE }; c.a[0] = ROOM - 2;
    CHECK(m68k_run(&c, 0x1234, 5) == 0 && c.stop && c.error[0]);            /* memory it does not have */
    put16(CODE, 0xA9F4); c = (m68k){ .mem = mem, .size = ROOM, .pc = CODE, .trap = system_call };
    CHECK(m68k_run(&c, 0x1234, 5) == 0 && c.stop);                          /* a system call that ends the program */
}

/* The arithmetic. A float has 24 bits, so rounding first to the Macintosh's 64 and then to 24 gives what rounding once gives
 * (for + - * / and the square root, as 64 >= 2 * 24 + 2): the PC's own float results are the reference. */
static mac_ext from_float(float f)
{
    int e;
    const float m = frexpf(fabsf(f), &e);
    if (f == 0) return (mac_ext){ (uint16_t)(signbit(f) ? 0x8000 : 0), 0 };
    return (mac_ext){ (uint16_t)((signbit(f) ? 0x8000 : 0) | (e + 0x3FFE)), (uint64_t)ldexpf(m, 24) << 40 };
}
static int same(mac_ext got, float want)
{
    const mac_ext n = sane_narrow(got, 24, 0x3FFF - 126, 0x3FFF + 127, SANE_NEAREST), w = from_float(want);
    return n.m == w.m && (n.se == w.se || !w.m);
}
static float some_float(void)
{
    const uint32_t kind = rnd() % 4;
    float f = kind == 0 ? (float)(int32_t)(rnd() % 20001 - 10000) : kind == 1 ? (float)(int32_t)rnd() / 65536.0f : (float)rnd() / 4294967296.0f;
    return kind == 3 ? ldexpf(f, (int)(rnd() % 40) - 20) : f;
}
static int not_below(mac_ext a, mac_ext b) { const int k = sane_compare(a, b); return k == 0 || k == 1; }
static void arithmetic(void)
{
    rnd_x = 20261229;
    int wrong = 0;
    for (int n = 0; n < 200000; n++) {
        const float a = some_float(), b = some_float();
        const mac_ext x = from_float(a), y = from_float(b);
        const volatile float add = a + b, mul = a * b, div = b != 0 ? a / b : 0, root = sqrtf(fabsf(a));
        wrong += !same(sane_add(x, y, SANE_NEAREST), add);
        wrong += !same(sane_mul(x, y, SANE_NEAREST), mul);
        if (b != 0) wrong += !same(sane_div(x, y, SANE_NEAREST), div);
        wrong += !same(sane_sqrt(from_float(fabsf(a)), SANE_NEAREST), root);
        wrong += sane_compare(x, y) != (a > b) - (a < b);
        if (b != 0 && a != 0) {                                             /* the four ways to round: in order, one step apart at most */
            const mac_ext up = sane_div(x, y, SANE_UP), down = sane_div(x, y, SANE_DOWN), near = sane_div(x, y, SANE_NEAREST), zero = sane_div(x, y, SANE_ZERO);
            const uint64_t step = up.m > down.m ? up.m - down.m : down.m - up.m;
            wrong += !not_below(up, near) || !not_below(near, down) || (up.se == down.se && step > 1);
            wrong += (a < 0) != (b < 0) ? zero.m != up.m : zero.m != down.m;
        }
        const double whole = nearbyint((double)a);                          /* to a whole number, halves to the even one */
        const mac_ext r = sane_round(x, SANE_NEAREST), i = sane_from_int((int64_t)whole);
        wrong += whole != 0 ? r.m != i.m || r.se != i.se : r.m != 0;
    }
    for (int n = 0; n < 50000; n++) {                                       /* down to the smallest floats, which have fewer bits */
        const float a = ldexpf(some_float(), -60 - (int)(rnd() % 20)), b = ldexpf(some_float(), -60 - (int)(rnd() % 20));
        const volatile float mul = a * b;
        wrong += !same(sane_mul(from_float(a), from_float(b), SANE_NEAREST), mul);
    }
    /* below the smallest number the first bit is no longer set: halved nine times and doubled nine times it is itself again */
    const mac_ext small = { 1, 0xA500000000000000u }, half = from_float(0.5f), two = from_float(2.0f);
    mac_ext v = small;
    for (int k = 0; k < 9; k++) { const mac_ext w = sane_mul(v, half, SANE_NEAREST); wrong += sane_compare(w, v) != -1 || w.m >> 63; v = w; }
    for (int k = 0; k < 9; k++) v = sane_mul(v, two, SANE_NEAREST);
    wrong += v.se != small.se || v.m != small.m;
    CHECK(wrong == 0);
}

int main(void)
{
    random_instructions();
    by_the_manual();
    decimal();
    endings();
    arithmetic();
    printf(bad ? "%d wrong\n" : "the Macintosh's processor and arithmetic pass (%d wrong)\n", bad);
    return bad != 0;
}
