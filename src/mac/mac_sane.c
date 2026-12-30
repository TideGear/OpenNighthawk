/* mac_sane.c - see mac_sane.h. After Apple's Numerics Manual: operation words, formats, comparison flags and environment word. */
#include "mac_sane.h"

typedef struct wide { uint64_t hi, lo; } wide;

static int nan(mac_ext a) { return (a.se & 0x7FFF) == 0x7FFF && (a.m << 1); }
static int infinite(mac_ext a) { return (a.se & 0x7FFF) == 0x7FFF && !(a.m << 1); }
static mac_ext make(int sign, unsigned e, uint64_t m) { const mac_ext x = { (uint16_t)((sign ? 0x8000 : 0) | e), m }; return x; }
static mac_ext not_a_number(void) { return make(1, 0x7FFF, 0xC000000000000000u); }
static mac_ext quiet(mac_ext a, mac_ext b)
{
    mac_ext r = !nan(a) ? b : !nan(b) ? a : a.m << 1 > b.m << 1 || (a.m == b.m && !(a.se & 0x8000)) ? a : b;
    r.m |= 0x4000000000000000u;
    return r;
}

/* the number as a mantissa with its first bit set, and its exponent */
static int unpack(mac_ext a, uint64_t *m)
{
    int e = a.se & 0x7FFF;
    if (!e) e = 1;
    for (*m = a.m; *m && !(*m >> 63); *m <<= 1) e--;
    return e;
}

static wide shift_right(wide v, int n)                                      /* what falls off stays as the last bit */
{
    if (n <= 0) return v;
    if (n >= 128) { const wide s = { 0, (v.hi | v.lo) != 0 }; return s; }
    uint64_t lost;
    if (n >= 64) {
        lost = v.lo | (n > 64 ? v.hi << (128 - n) : 0);
        v.lo = n > 64 ? v.hi >> (n - 64) : v.hi;
        v.hi = 0;
    } else {
        lost = v.lo << (64 - n);
        v.lo = v.lo >> n | v.hi << (64 - n);
        v.hi >>= n;
    }
    v.lo |= lost != 0;
    return v;
}

static int away(int sign, int rounding, uint64_t rest, int odd)             /* round the size up? */
{
    const uint64_t half = (uint64_t)1 << 63;
    if (rounding == SANE_NEAREST) return rest > half || (rest == half && odd);
    return rest && rounding == (sign ? SANE_DOWN : SANE_UP);
}

/* sign, exponent and a mantissa of 128 bits, of any size, to a number */
static mac_ext pack(int sign, int e, wide v, int rounding)
{
    if (!v.hi && !v.lo) return make(sign, 0, 0);
    while (!(v.hi >> 63)) { v.hi = v.hi << 1 | v.lo >> 63; v.lo <<= 1; e--; }
    if (e < 1) { v = shift_right(v, 1 - e); e = 1; }
    if (away(sign, rounding, v.lo, (int)(v.hi & 1)) && !++v.hi) { v.hi = (uint64_t)1 << 63; e++; }
    if (e >= 0x7FFF)
        return rounding == SANE_NEAREST || rounding == (sign ? SANE_DOWN : SANE_UP) ? make(sign, 0x7FFF, (uint64_t)1 << 63) : make(sign, 0x7FFE, ~(uint64_t)0);
    return make(sign, v.hi >> 63 ? (unsigned)e : 0, v.hi);
}

mac_ext sane_add(mac_ext a, mac_ext b, int rounding)
{
    if (nan(a) || nan(b)) return quiet(a, b);
    if (infinite(a)) return infinite(b) && ((a.se ^ b.se) & 0x8000) ? not_a_number() : a;
    if (infinite(b)) return b;
    wide x = { 0, 0 }, y = { 0, 0 };
    int ea = unpack(a, &x.hi), eb = unpack(b, &y.hi), sa = a.se >> 15, sb = b.se >> 15;
    if (!x.hi && !y.hi) return make(sa == sb ? sa : rounding == SANE_DOWN, 0, 0);
    if (!x.hi) return pack(sb, eb, y, rounding);
    if (!y.hi) return pack(sa, ea, x, rounding);
    if (ea < eb || (ea == eb && x.hi < y.hi)) { const wide t = x; x = y; y = t; int k = ea; ea = eb; eb = k; k = sa; sa = sb; sb = k; }
    x = shift_right(x, 1);                                                  /* room for a carry */
    y = shift_right(y, 1 + ea - eb);
    if (sa == sb) { x.lo += y.lo; x.hi += y.hi + (x.lo < y.lo); }
    else {
        const uint64_t borrow = x.lo < y.lo;
        x.lo -= y.lo; x.hi -= y.hi + borrow;
        if (!x.hi && !x.lo) return make(rounding == SANE_DOWN, 0, 0);
    }
    return pack(sa, ea + 1, x, rounding);
}

mac_ext sane_mul(mac_ext a, mac_ext b, int rounding)
{
    const int sign = (a.se ^ b.se) >> 15;
    if (nan(a) || nan(b)) return quiet(a, b);
    uint64_t x, y;
    const int ea = unpack(a, &x), eb = unpack(b, &y);
    if (infinite(a) || infinite(b)) return x && y ? make(sign, 0x7FFF, (uint64_t)1 << 63) : not_a_number();
    const uint64_t xl = x & 0xFFFFFFFFu, xh = x >> 32, yl = y & 0xFFFFFFFFu, yh = y >> 32;
    const uint64_t ll = xl * yl, hl = xh * yl, lh = xl * yh, mid = (ll >> 32) + (hl & 0xFFFFFFFFu) + (lh & 0xFFFFFFFFu);
    const wide v = { xh * yh + (hl >> 32) + (lh >> 32) + (mid >> 32), mid << 32 | (ll & 0xFFFFFFFFu) };
    return pack(sign, ea + eb - 0x3FFE, v, rounding);
}

mac_ext sane_div(mac_ext a, mac_ext b, int rounding)
{
    const int sign = (a.se ^ b.se) >> 15;
    if (nan(a) || nan(b)) return quiet(a, b);
    if (infinite(a)) return infinite(b) ? not_a_number() : make(sign, 0x7FFF, (uint64_t)1 << 63);
    if (infinite(b)) return make(sign, 0, 0);
    uint64_t x, y;
    const int ea = unpack(a, &x), eb = unpack(b, &y);
    if (!y) return x ? make(sign, 0x7FFF, (uint64_t)1 << 63) : not_a_number();
    if (!x) return make(sign, 0, 0);
    wide q = { 0, 0 };
    uint64_t rest = x;
    int over = 0;                                                           /* the bit above the rest */
    for (int k = 0; k < 66; k++) {                                          /* 64 bits, one more for the half, one in case the first is 0 */
        const int bit = over || rest >= y;
        if (bit) rest -= y;
        q.hi = q.hi << 1 | q.lo >> 63; q.lo = q.lo << 1 | (unsigned)bit;
        over = (int)(rest >> 63); rest <<= 1;
    }
    q.hi = q.hi << 62 | q.lo >> 2; q.lo = q.lo << 62 | (rest || over);      /* the first bit to the top */
    return pack(sign, ea - eb + 0x3FFF, q, rounding);
}

mac_ext sane_sqrt(mac_ext a, int rounding)
{
    if (nan(a)) return quiet(a, a);
    uint64_t m;
    const int e = unpack(a, &m);
    if (!m) return a;
    if (a.se & 0x8000) return not_a_number();
    if (infinite(a)) return a;
    const int odd = !(e & 1);                                               /* the bias is odd: an even exponent has a power of two left over */
    wide in = { odd ? m : m >> 1, odd ? 0 : m << 63 }, rest = { 0, 0 }, root = { 0, 0 };
    for (int k = 0; k < 66; k++) {                                          /* two bits in, one bit out */
        rest.hi = rest.hi << 2 | rest.lo >> 62; rest.lo = rest.lo << 2 | in.hi >> 62;
        in.hi = in.hi << 2 | in.lo >> 62; in.lo <<= 2;
        const wide probe = { root.hi << 2 | root.lo >> 62, root.lo << 2 | 1 };
        const int bit = rest.hi > probe.hi || (rest.hi == probe.hi && rest.lo >= probe.lo);
        if (bit) { const uint64_t borrow = rest.lo < probe.lo; rest.lo -= probe.lo; rest.hi -= probe.hi + borrow; }
        root.hi = root.hi << 1 | root.lo >> 63; root.lo = root.lo << 1 | (unsigned)bit;
    }
    root.hi = root.hi << 62 | root.lo >> 2; root.lo = root.lo << 62 | ((rest.hi | rest.lo) != 0);
    return pack(0, ((e - 0x3FFF - odd) >> 1) + 0x3FFF, root, rounding);
}

mac_ext sane_round(mac_ext a, int rounding)
{
    const int e = a.se & 0x7FFF, sign = a.se >> 15;
    if (nan(a)) return quiet(a, a);
    if (e >= 0x3FFF + 63 || !a.m) return a;
    wide v = { a.m, 0 };
    v = shift_right(v, 0x3FFF + 63 - (e ? e : 1));
    if (away(sign, rounding, v.lo, (int)(v.hi & 1))) v.hi++;
    v.lo = 0;
    return pack(sign, 0x3FFF + 63, v, SANE_NEAREST);
}

mac_ext sane_narrow(mac_ext a, int bits, int least, int most, int rounding)
{
    const int sign = a.se >> 15;
    uint64_t m;
    if (nan(a)) { a = quiet(a, a); a.m &= ~(uint64_t)0 << (64 - bits); return a; }
    int e = unpack(a, &m);
    if (infinite(a) || !m) return a;
    const int drop = 64 - bits + (e < least ? least - e : 0);
    wide v = { m, 0 };
    v = shift_right(v, drop);
    if (away(sign, rounding, v.lo, (int)(v.hi & 1))) v.hi++;
    v.lo = 0;
    const mac_ext r = pack(sign, e + drop, v, SANE_NEAREST);
    if ((r.se & 0x7FFF) > most) {
        if (rounding == SANE_NEAREST || rounding == (sign ? SANE_DOWN : SANE_UP)) return make(sign, 0x7FFF, (uint64_t)1 << 63);
        return make(sign, (unsigned)most, ~(uint64_t)0 << (64 - bits));
    }
    return r;
}

mac_ext sane_from_int(int64_t v)
{
    const wide w = { v < 0 ? 0u - (uint64_t)v : (uint64_t)v, 0 };
    return pack(v < 0, 0x3FFF + 63, w, SANE_NEAREST);
}

int sane_compare(mac_ext a, mac_ext b)
{
    if (nan(a) || nan(b)) return 2;
    uint64_t x, y;
    const int ea = unpack(a, &x), eb = unpack(b, &y), sa = a.se >> 15, sb = b.se >> 15;
    if (!x && !y) return 0;
    if (!x) return sb ? 1 : -1;
    if (!y || sa != sb) return sa ? -1 : 1;
    const int big = ea != eb ? (ea > eb ? 1 : -1) : x != y ? (x > y ? 1 : -1) : 0;
    return sa ? -big : big;
}

/* --- the call --- */

enum { EXTENDED, DOUBLE, SINGLE, INT16 = 4, INT32, COMP };                  /* bits 11 to 13 of the operation word */

static mac_ext load(m68k *c, uint32_t at, int format)
{
    if (format == EXTENDED) {
        const mac_ext x = { (uint16_t)m68k_r16(c, at), (uint64_t)m68k_r32(c, at + 2) << 32 | m68k_r32(c, at + 6) };
        return x;
    }
    if (format == INT16) return sane_from_int((int16_t)m68k_r16(c, at));
    if (format == INT32) return sane_from_int((int32_t)m68k_r32(c, at));
    if (format == COMP) {
        const uint64_t v = (uint64_t)m68k_r32(c, at) << 32 | m68k_r32(c, at + 4);
        return v == (uint64_t)1 << 63 ? not_a_number() : sane_from_int((int64_t)v);
    }
    const int one = format == SINGLE, eb = one ? 8 : 11, mb = one ? 23 : 52, bias = (1 << (eb - 1)) - 1;
    const uint64_t v = one ? m68k_r32(c, at) : (uint64_t)m68k_r32(c, at) << 32 | m68k_r32(c, at + 4);
    const int sign = (int)(v >> (eb + mb)), e = (int)(v >> mb) & ((1 << eb) - 1);
    const uint64_t m = (v & (((uint64_t)1 << mb) - 1)) << (63 - mb);
    if (e == (1 << eb) - 1) return make(sign, 0x7FFF, m | (uint64_t)1 << 63);
    const wide w = { e ? m | (uint64_t)1 << 63 : m, 0 };
    return pack(sign, (e ? e : 1) - bias + 0x3FFF, w, SANE_NEAREST);
}

static void store(m68k *c, uint32_t at, int format, mac_ext a, int rounding)
{
    if (format == EXTENDED) { m68k_w16(c, at, a.se); m68k_w32(c, at + 2, (uint32_t)(a.m >> 32)); m68k_w32(c, at + 6, (uint32_t)a.m); return; }
    const int sign = a.se >> 15;
    if (format >= INT16) {
        const int bits = format == INT16 ? 16 : format == INT32 ? 32 : 64;
        const mac_ext r = sane_round(a, rounding);
        const int e = (r.se & 0x7FFF) - 0x3FFF;
        uint64_t v = r.m && e >= 0 && e < 64 ? r.m >> (63 - e) : 0;
        const uint64_t limit = (uint64_t)1 << (bits - 1);
        if (nan(a) || infinite(a) || e >= 64 || v > limit || (v == limit && !sign)) v = limit;      /* out of range: the most negative number */
        else if (sign) v = 0u - v;
        if (bits == 16) m68k_w16(c, at, (uint32_t)v & 0xFFFF);
        else { if (bits == 64) { m68k_w32(c, at, (uint32_t)(v >> 32)); at += 4; } m68k_w32(c, at, (uint32_t)v); }
        return;
    }
    const int one = format == SINGLE, eb = one ? 8 : 11, mb = one ? 23 : 52, bias = (1 << (eb - 1)) - 1;
    const mac_ext r = sane_narrow(a, mb + 1, 0x3FFF - bias + 1, 0x3FFF + bias, rounding);
    uint64_t m = r.m;
    int e = (r.se & 0x7FFF) == 0x7FFF ? (1 << eb) - 1 : (r.se & 0x7FFF) - 0x3FFF + bias;
    if (!m) e = 0;
    else if (e < 1) { m >>= 1 - e; e = 0; }
    const uint64_t v = (uint64_t)sign << (eb + mb) | (uint64_t)e << mb | (m << 1 >> 1) >> (63 - mb);
    if (!one) { m68k_w32(c, at, (uint32_t)(v >> 32)); at += 4; }
    m68k_w32(c, at, (uint32_t)v);
}

int sane_call(m68k *c, uint16_t *environment)
{
    const unsigned op = m68k_r16(c, c->a[7]);
    const int format = op >> 11 & 7, rounding = *environment >> 13 & 3;
    const uint32_t to = m68k_r32(c, c->a[7] + 2), from = m68k_r32(c, c->a[7] + 6);
    static const uint16_t ONE_OPERAND = 1u << (0x12 / 2) | 1u << (0x14 / 2) | 1u << (0x16 / 2);
    if (format == 3 || format == 7 || (op & 0xC000)) return 0;
    if (op & 1) {                                                           /* about the environment: one address of a word */
        switch (op & 0x1F) {
        case 0x01: *environment = (uint16_t)m68k_r16(c, to); break;                                         /* set */
        case 0x03: m68k_w16(c, to, *environment); break;                                                    /* get */
        case 0x0D: m68k_w8(c, to, m68k_r8(c, to) ^ 0x80); break;                                            /* change the sign */
        case 0x0F: m68k_w8(c, to, m68k_r8(c, to) & 0x7F); break;                                            /* drop the sign */
        case 0x17: m68k_w16(c, to, *environment); *environment = 0; break;                                  /* enter a routine: save, then the default */
        case 0x19: *environment = (uint16_t)(m68k_r16(c, to) | (*environment & 0x1F00)); break;             /* leave it: restore, keep what happened */
        default: return 0;
        }
        c->a[7] += 6;
        return 1;
    }
    const int code = (int)(op & 0x1F);
    if (ONE_OPERAND >> (code / 2) & 1) {
        mac_ext a = load(c, to, EXTENDED);
        a = code == 0x12 ? sane_sqrt(a, rounding) : sane_round(a, code == 0x14 ? rounding : SANE_ZERO);
        store(c, to, EXTENDED, a, rounding);
        c->a[7] += 6;
        return 1;
    }
    if (code == 0x10) store(c, to, format, load(c, from, EXTENDED), rounding);
    else if (code == 0x0E) store(c, to, EXTENDED, load(c, from, format), rounding);
    else {
        mac_ext b = load(c, from, format);
        const mac_ext a = load(c, to, EXTENDED);
        if (code == 0x08 || code == 0x0A) {                                 /* the flags: less X N C, equal Z, neither V */
            const int k = sane_compare(a, b);
            c->x = c->n = c->c = k < 0; c->z = !k; c->v = k == 2;
        } else {
            if (code == 0x02 && !nan(b)) b.se ^= 0x8000;
            if (code > 0x06) return 0;
            store(c, to, EXTENDED, code == 0x04 ? sane_mul(a, b, rounding) : code == 0x06 ? sane_div(a, b, rounding) : sane_add(a, b, rounding), rounding);
        }
    }
    c->a[7] += 10;
    return 1;
}
