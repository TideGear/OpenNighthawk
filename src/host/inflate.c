/* inflate.c - see inflate.h. The method is the one RFC 1951 describes: codes of each length are consecutive numbers, so a code is found by
 * counting through the lengths, one bit at a time. */
#include "inflate.h"

#include <string.h>

enum { MAX_BITS = 15 };

typedef struct {
    const uint8_t *in;
    size_t n, at;
    uint32_t bits;
    int have, bad;
    uint8_t *out;
    size_t room, k;
} state;

typedef struct { uint16_t count[MAX_BITS + 1], symbol[288]; } codes;

static int take(state *s, int want)
{
    while (s->have < want) {
        if (s->at >= s->n) { s->bad = 1; return 0; }
        s->bits |= (uint32_t)s->in[s->at++] << s->have;
        s->have += 8;
    }
    const int v = (int)(s->bits & ((1u << want) - 1));
    s->bits >>= want;
    s->have -= want;
    return v;
}

static int symbol(state *s, const codes *c)
{
    int code = 0, first = 0, index = 0;
    for (int length = 1; length <= MAX_BITS; length++) {
        code |= take(s, 1);
        if (s->bad) return -1;
        const int count = c->count[length];
        if (code - count < first) return c->symbol[index + (code - first)];
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    s->bad = 1;
    return -1;
}

/* The code of each symbol from its length. 0 when there are more codes than the lengths have room for. */
static int build(codes *c, const uint8_t *length, int n)
{
    int left = 1;
    uint16_t offset[MAX_BITS + 1];
    memset(c, 0, sizeof *c);
    for (int i = 0; i < n; i++) c->count[length[i]]++;
    c->count[0] = 0;
    for (int i = 1; i <= MAX_BITS; i++) if ((left = left * 2 - c->count[i]) < 0) return 0;
    offset[1] = 0;
    for (int i = 1; i < MAX_BITS; i++) offset[i + 1] = (uint16_t)(offset[i] + c->count[i]);
    for (int i = 0; i < n; i++) if (length[i]) c->symbol[offset[length[i]]++] = (uint16_t)i;
    return 1;
}

static void put(state *s, int byte)
{
    if (s->k < s->room) s->out[s->k++] = (uint8_t)byte; else s->bad = 1;
}

static void block(state *s, const codes *literal, const codes *distance)
{
    static const uint16_t length_base[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
    static const uint8_t length_extra[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
    static const uint16_t distance_base[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
    static const uint8_t distance_extra[30] = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };
    while (!s->bad) {
        const int v = symbol(s, literal);
        if (v < 0 || v == 256) return;
        if (v < 256) { put(s, v); continue; }
        if (v > 285) { s->bad = 1; return; }
        const int length = length_base[v - 257] + take(s, length_extra[v - 257]), d = symbol(s, distance);
        if (d < 0 || d > 29) { s->bad = 1; return; }
        const size_t back = (size_t)distance_base[d] + (size_t)take(s, distance_extra[d]);
        if (s->bad || back > s->k) { s->bad = 1; return; }
        for (int i = 0; i < length && !s->bad; i++) put(s, s->out[s->k - back]);
    }
}

static void stored(state *s)
{
    s->bits = 0;
    s->have = 0;
    if (s->n - s->at < 4) { s->bad = 1; return; }
    const uint8_t *p = s->in + s->at;
    const size_t length = (size_t)p[0] | (size_t)p[1] << 8;
    if (((size_t)p[2] | (size_t)p[3] << 8) != (length ^ 0xFFFF) || s->n - s->at - 4 < length || s->room - s->k < length) { s->bad = 1; return; }
    memcpy(s->out + s->k, p + 4, length);
    s->k += length;
    s->at += 4 + length;
}

static void dynamic(state *s)
{
    static const uint8_t order[19] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };
    uint8_t length[288 + 32 + 138];
    codes literal, distance;
    const int nl = take(s, 5) + 257, nd = take(s, 5) + 1, nc = take(s, 4) + 4;
    int i = 0;
    memset(length, 0, sizeof length);
    if (s->bad || nl > 286 || nd > 30) { s->bad = 1; return; }
    for (int j = 0; j < nc; j++) length[order[j]] = (uint8_t)take(s, 3);
    if (s->bad || !build(&literal, length, 19)) { s->bad = 1; return; }
    memset(length, 0, 19);
    while (i < nl + nd) {
        const int v = symbol(s, &literal);
        if (v < 0) return;
        if (v < 16) { length[i++] = (uint8_t)v; continue; }
        if (v == 16 && !i) { s->bad = 1; return; }
        const int fill = v == 16 ? length[i - 1] : 0, times = v == 16 ? 3 + take(s, 2) : v == 17 ? 3 + take(s, 3) : 11 + take(s, 7);
        if (s->bad || i + times > nl + nd) { s->bad = 1; return; }
        for (int j = 0; j < times; j++) length[i++] = (uint8_t)fill;
    }
    if (!length[256] || !build(&literal, length, nl) || !build(&distance, length + nl, nd)) { s->bad = 1; return; }
    block(s, &literal, &distance);
}

static void fixed(state *s)
{
    uint8_t length[288];
    codes literal, distance;
    for (int i = 0; i < 288; i++) length[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
    build(&literal, length, 288);
    for (int i = 0; i < 30; i++) length[i] = 5;
    build(&distance, length, 30);
    block(s, &literal, &distance);
}

long inflate_zlib(const uint8_t *in, size_t n, uint8_t *out, size_t room)
{
    state s;
    memset(&s, 0, sizeof s);
    if (!in || n < 6 || (in[0] & 15) != 8 || (in[0] * 256 + in[1]) % 31 || (in[1] & 32)) return -1;
    s.in = in; s.n = n; s.at = 2; s.out = out; s.room = room;
    for (int last = 0; !last && !s.bad;) {
        last = take(&s, 1);
        switch (take(&s, 2)) {
        case 0: if (!s.bad) stored(&s); break;
        case 1: fixed(&s); break;
        case 2: dynamic(&s); break;
        default: s.bad = 1;
        }
    }
    if (s.bad || s.n - s.at < 4) return -1;
    uint32_t a = 1, b = 0;                                             /* the checksum that ends the stream (Adler-32) */
    for (size_t i = 0; i < s.k; i++) { a = (a + out[i]) % 65521; b = (b + a) % 65521; }
    const uint8_t *sum = in + s.at;
    return ((uint32_t)sum[0] << 24 | (uint32_t)sum[1] << 16 | (uint32_t)sum[2] << 8 | sum[3]) == (b << 16 | a) ? (long)s.k : -1;
}
