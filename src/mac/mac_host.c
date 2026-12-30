/* mac_host.c - memory, loader and system calls for the Macintosh release's own code: see mac_host.h (R144).
 *
 * The loader does what the program's CODE 1 does: unpack the global data (DATA and ZERO), relocate each segment by its CREL list
 * and point the jump table at the segments. tools/mac_palette_check.py has the same loader around another emulator.
 *
 * System calls follow Inside Macintosh: register calls (A000h-A7FFh) take and leave D0 and A0; Toolbox calls (A800h-AFFFh)
 * take their arguments from the stack, the last one on top, and leave a result in the room below them. */
#include "mac_host.h"
#include "mac_sane.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    MEMORY = 0x800000, A5_AT = 0x200000, STRINGS_AT = 0x10000, SEGMENT_AT = 0x20000,        /* segment n at 20000h + n * 10000h */
    RETURN_AT = 0x1000, HEAP_AT = 0x210000, HEAP_END = 0x700000, STACK_AT = 0x7FFF00,
    BLOCK = 8                                   /* before each heap block: its size, then the next free block or 0 */
};

uint32_t mac_at(uint32_t global) { return A5_AT + global; }
uint32_t mac_code(int segment, uint32_t offset) { return SEGMENT_AT + 0x10000 * (uint32_t)segment + offset; }
uint32_t mac_g16(mac_host *h, uint32_t g) { return m68k_r16(&h->cpu, mac_at(g)); }
uint32_t mac_g32(mac_host *h, uint32_t g) { return m68k_r32(&h->cpu, mac_at(g)); }
void mac_p8(mac_host *h, uint32_t g, uint32_t v) { m68k_w8(&h->cpu, mac_at(g), v); }
void mac_p16(mac_host *h, uint32_t g, uint32_t v) { m68k_w16(&h->cpu, mac_at(g), v); }
void mac_p32(mac_host *h, uint32_t g, uint32_t v) { m68k_w32(&h->cpu, mac_at(g), v); }

static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t be32(const uint8_t *p) { return be16(p) << 16 | be16(p + 2); }

/* --- the heap: first fit, blocks never move --- */

static uint32_t heap_new(mac_host *h, uint32_t size, int clear)
{
    m68k *c = &h->cpu;
    size = (size + 15) & ~15u;
    if (size < 16) size = 16;
    for (uint32_t before = 0, at = h->heap_free; at; before = at, at = m68k_r32(c, at - 4)) {
        const uint32_t have = m68k_r32(c, at - 8), next = m68k_r32(c, at - 4);
        if (have < size) continue;
        uint32_t rest = next;
        if (have >= size + BLOCK + 16) {
            rest = at + size + BLOCK;
            m68k_w32(c, rest - 8, have - size - BLOCK);
            m68k_w32(c, rest - 4, next);
            m68k_w32(c, at - 8, size);
        }
        if (before) m68k_w32(c, before - 4, rest); else h->heap_free = rest;
        m68k_w32(c, at - 4, 0);
        if (clear) memset(c->mem + at, 0, m68k_r32(c, at - 8));
        return at;
    }
    m68k_fail(c, "the Macintosh heap is full (%u bytes wanted)", (unsigned)size);
    return 0;
}

static void heap_free(mac_host *h, uint32_t at)
{
    m68k *c = &h->cpu;
    if (!at) return;
    uint32_t before = 0, next = h->heap_free;                               /* in order of address, so neighbours join */
    while (next && next < at) { before = next; next = m68k_r32(c, next - 4); }
    if (next && at + m68k_r32(c, at - 8) + BLOCK == next) {
        m68k_w32(c, at - 8, m68k_r32(c, at - 8) + BLOCK + m68k_r32(c, next - 8));
        next = m68k_r32(c, next - 4);
    }
    m68k_w32(c, at - 4, next);
    if (!before) { h->heap_free = at; return; }
    if (before + m68k_r32(c, before - 8) + BLOCK == at) {
        m68k_w32(c, before - 8, m68k_r32(c, before - 8) + BLOCK + m68k_r32(c, at - 8));
        m68k_w32(c, before - 4, next);
    } else m68k_w32(c, before - 4, at);
}

/* a handle: the address of the block's address; the block's exact size is kept beside it */
static uint32_t handle_new(mac_host *h, uint32_t size, int clear)
{
    const uint32_t at = heap_new(h, 8, 1);
    m68k_w32(&h->cpu, at, heap_new(h, size, clear));
    m68k_w32(&h->cpu, at + 4, size);
    return at;
}

void mac_handle_free(mac_host *h, uint32_t at)
{
    if (!at) return;
    heap_free(h, m68k_r32(&h->cpu, at));
    heap_free(h, at);
}

/* --- resources --- */

const uint8_t *mac_fork(const uint8_t *data, size_t size, size_t *fork_size)
{
    *fork_size = 0;
    if (!data || size < 26) return NULL;
    const uint32_t magic = be32(data);
    if (magic == 0x00051607u || magic == 0x00051600u) {
        const uint32_t n = be16(data + 24);
        for (uint32_t k = 0; k < n && 38 + 12 * (size_t)k <= size; k++) {
            const uint8_t *e = data + 26 + 12 * k;
            const uint32_t at = be32(e + 4), len = be32(e + 8);
            if (be32(e) == 2 && at <= size && len <= size - at) { *fork_size = len; return data + at; }
        }
        return NULL;
    }
    const uint32_t d = be32(data), m = be32(data + 4), dl = be32(data + 8), ml = be32(data + 12);
    if (d < 16 || (uint64_t)d + dl > size || (uint64_t)m + ml > size || ml < 30) return NULL;
    *fork_size = size;
    return data;
}

static int read_map(mac_host *h, int file)
{
    const uint8_t *f = h->file[file];
    const uint32_t size = h->file_size[file];
    if (size < 16) return 0;
    const uint32_t data = be32(f), map = be32(f + 4), map_size = be32(f + 12);
    if (map >= size || map_size > size - map || map_size < 30) return 0;
    const uint8_t *m = f + map;
    const uint32_t types = be16(m + 24);
    if (types + 2 > map_size) return 0;
    const uint32_t kinds = (be16(m + types) + 1) & 0xFFFF;
    for (uint32_t i = 0; i < kinds; i++) {
        if (types + 10 + 8 * i > map_size) return 0;
        const uint8_t *t = m + types + 2 + 8 * i;
        const uint32_t count = be16(t + 4) + 1, refs = types + be16(t + 6);
        if (refs + 12 * count > map_size) return 0;
        struct mac_res *more = realloc(h->res, (h->res_count + count) * sizeof *more);
        if (!more) return 0;
        h->res = more;
        for (uint32_t k = 0; k < count; k++) {
            const uint8_t *e = m + refs + 12 * k;
            const uint32_t at = data + (be32(e + 4) & 0xFFFFFF);
            if (at + 4 > size || be32(f + at) > size - at - 4) return 0;
            struct mac_res *r = &h->res[h->res_count++];
            memcpy(r->kind, t, 4);
            r->id = (int16_t)be16(e);
            r->at = at + 4;
            r->size = be32(f + at);
            r->handle = 0;
            r->file = file;
        }
    }
    return 1;
}

static struct mac_res *find(mac_host *h, const char *kind, int id)
{
    for (int k = 0; k < h->res_count; k++)
        if (!memcmp(h->res[k].kind, kind, 4) && h->res[k].id == id) return &h->res[k];
    return NULL;
}

/* --- pictures --- */

enum { PM_BASE = 0, PM_ROW = 4, PM_BOUNDS = 6, PM_DEPTH = 32, PM_TABLE = 42, PM_SIZE = 50, PORT_SIZE = 108, PORT_PIXMAP = 2, PORT_VERSION = 6, PORT_RECT = 16 };

static uint32_t new_port(mac_host *h, uint32_t rect, uint32_t table)
{
    m68k *c = &h->cpu;
    const int32_t top = (int16_t)m68k_r16(c, rect), left = (int16_t)m68k_r16(c, rect + 2), bottom = (int16_t)m68k_r16(c, rect + 4), right = (int16_t)m68k_r16(c, rect + 6);
    if (right <= left || bottom <= top) { m68k_fail(c, "an empty picture was asked for"); return 0; }
    const uint32_t row = (uint32_t)(right - left + 3) & ~3u;
    const uint32_t map = handle_new(h, PM_SIZE, 1), pm = m68k_r32(c, map), port = heap_new(h, PORT_SIZE, 1);
    m68k_w32(c, pm + PM_BASE, heap_new(h, row * (uint32_t)(bottom - top), 1));
    m68k_w16(c, pm + PM_ROW, 0x8000 | row);
    for (int k = 0; k < 8; k += 4) {
        m68k_w32(c, pm + PM_BOUNDS + k, m68k_r32(c, rect + k));
        m68k_w32(c, port + PORT_RECT + k, m68k_r32(c, rect + k));
    }
    m68k_w32(c, pm + 22, 0x00480000);
    m68k_w32(c, pm + 26, 0x00480000);
    m68k_w16(c, pm + PM_DEPTH, 8);
    m68k_w16(c, pm + 34, 1);
    m68k_w16(c, pm + 36, 8);
    const uint32_t own = handle_new(h, 8 + 8 * 256, 1);                     /* a GWorld has a copy of the table it is given */
    if (table) memcpy(c->mem + m68k_r32(c, own), c->mem + m68k_r32(c, table), 8 + 8 * 256);
    m68k_w32(c, pm + PM_TABLE, own);
    m68k_w32(c, port + PORT_PIXMAP, map);
    m68k_w16(c, port + PORT_VERSION, 0xC000);
    return port;
}

static void free_port(mac_host *h, uint32_t port)
{
    m68k *c = &h->cpu;
    if (!port) return;
    const uint32_t map = m68k_r32(c, port + PORT_PIXMAP), pm = m68k_r32(c, map);
    heap_free(h, m68k_r32(c, pm + PM_BASE));
    mac_handle_free(h, m68k_r32(c, pm + PM_TABLE));
    mac_handle_free(h, map);
    heap_free(h, port);
    if (h->port == port) h->port = h->screen_port;
}

typedef mac_box box;
static box read_box(m68k *c, uint32_t at)
{
    const box b = { (int16_t)m68k_r16(c, at), (int16_t)m68k_r16(c, at + 2), (int16_t)m68k_r16(c, at + 4), (int16_t)m68k_r16(c, at + 6) };
    return b;
}
static void write_box(m68k *c, uint32_t at, box b)
{
    m68k_w16(c, at, (uint32_t)b.top); m68k_w16(c, at + 2, (uint32_t)b.left); m68k_w16(c, at + 4, (uint32_t)b.bottom); m68k_w16(c, at + 6, (uint32_t)b.right);
}
static box common(box a, box b)
{
    const box r = { a.top > b.top ? a.top : b.top, a.left > b.left ? a.left : b.left, a.bottom < b.bottom ? a.bottom : b.bottom, a.right < b.right ? a.right : b.right };
    return r;
}

typedef struct { uint32_t base, row; box bounds; } bits;

/* a PixMap, or a colour port's own three words (their row word has the two top bits set and they start with the PixMap's handle) */
static bits read_bits(m68k *c, uint32_t at)
{
    bits b;
    if ((m68k_r16(c, at + 4) & 0xC000) == 0xC000) at = m68k_r32(c, m68k_r32(c, at));
    b.base = m68k_r32(c, at + PM_BASE);
    b.row = m68k_r16(c, at + PM_ROW) & 0x3FFF;
    b.bounds = read_box(c, at + PM_BOUNDS);
    if (!(m68k_r16(c, at + PM_ROW) & 0x8000) || m68k_r16(c, at + PM_DEPTH) != 8) m68k_fail(c, "a picture that is not 8 bits deep, pc %06X", (unsigned)c->pc);
    return b;
}

/* A region as QuickDraw keeps it: its size, its box and, unless it is a rectangle, the places where each line turns on or off, given
 * where they differ from the line above. region_line brings `on` (one byte a pixel, from the box's left) to a row, rows in order. */
typedef struct mac_region region;

static int region_open(m68k *c, uint32_t handle, region *r)
{
    memset(r, 0, sizeof *r);
    const uint32_t p = m68k_r32(c, handle), size = m68k_r16(c, p);
    r->b = read_box(c, p + 2);
    r->plain = size <= 10;
    r->at = p + 10;
    r->end = p + size;
    r->next = 0x7FFF;
    if (r->b.right - r->b.left > (int32_t)sizeof r->on) { m68k_fail(c, "a region too wide"); return 0; }
    if (r->plain) memset(r->on, 1, sizeof r->on);
    else { r->next = (int16_t)m68k_r16(c, r->at); r->at += 2; }
    return 1;
}
static void region_line(m68k *c, region *r, int32_t y)
{
    while (!r->plain && r->next != 0x7FFF && r->next <= y) {
        while (r->at < r->end) {
            const int32_t from = (int16_t)m68k_r16(c, r->at);
            r->at += 2;
            if (from == 0x7FFF) break;
            const int32_t to = (int16_t)m68k_r16(c, r->at);
            r->at += 2;
            for (int32_t x = from; x < to; x++)
                if (x >= r->b.left && x < r->b.right) r->on[x - r->b.left] ^= 1;
        }
        if (r->at >= r->end) { r->next = 0x7FFF; break; }
        r->next = (int16_t)m68k_r16(c, r->at);
        r->at += 2;
    }
}

/* CopyBits from one 8-bit picture to another, clipped to both and to the region. The program gives both pictures the same colour table
 * seed and draws in black on white, so QuickDraw moves the pixels as they are. Where the two rectangles differ in size it leaves out or
 * repeats rows and columns; the one place in flight is the head-up display's frame, copied 224 x 203 to 223 x 202 (CODE 7:01E34),
 * where one row and one column go. Which ones is QuickDraw's business and not in the program: the middle ones here. */
static int32_t from_of(int32_t k, int32_t from, int32_t to) { return from == to ? k : (int32_t)(((int64_t)2 * k + 1) * from / (2 * (int64_t)to)); }

static void copy_bits(mac_host *h, uint32_t from, uint32_t to, uint32_t from_rect, uint32_t to_rect, uint32_t mode, uint32_t mask)
{
    m68k *c = &h->cpu;
    const bits s = read_bits(c, from), d = read_bits(c, to);
    const box a = read_box(c, from_rect), b = read_box(c, to_rect);
    if (mode) { m68k_fail(c, "CopyBits in mode %u", (unsigned)mode); return; }
    const int32_t aw = a.right - a.left, ah = a.bottom - a.top, bw = b.right - b.left, bh = b.bottom - b.top;
    if (aw <= 0 || ah <= 0 || bw <= 0 || bh <= 0 || c->stop) return;
    box r = common(b, d.bounds);
    region *g = &h->mask;
    if (mask) { if (!region_open(c, mask, g)) return; r = common(r, g->b); }
    if (r.right <= r.left || r.bottom <= r.top) return;
    const int upwards = s.base == d.base && b.top > a.top;                  /* within one picture: never over what is still to be read */
    if (upwards && mask) { m68k_fail(c, "CopyBits within one picture through a region"); return; }
    for (int32_t k = 0; k < r.bottom - r.top; k++) {
        const int32_t y = upwards ? r.bottom - 1 - k : r.top + k, sy = a.top + from_of(y - b.top, ah, bh);
        if (mask) region_line(c, g, y);
        if (sy < s.bounds.top || sy >= s.bounds.bottom) continue;
        const uint32_t sp = s.base + (uint32_t)(sy - s.bounds.top) * s.row, dp = d.base + (uint32_t)(y - d.bounds.top) * d.row;
        if (sp + s.row > c->size || dp + d.row > c->size) { m68k_fail(c, "CopyBits outside memory"); return; }
        if (!mask && aw == bw) {
            int32_t x0 = r.left, x1 = r.right;
            const int32_t dx = a.left - b.left;
            if (x0 + dx < s.bounds.left) x0 = s.bounds.left - dx;
            if (x1 + dx > s.bounds.right) x1 = s.bounds.right - dx;
            if (x1 > x0) memmove(c->mem + dp + (x0 - d.bounds.left), c->mem + sp + (x0 + dx - s.bounds.left), (size_t)(x1 - x0));
            continue;
        }
        for (int32_t x = r.left; x < r.right; x++) {
            const int32_t sx = a.left + from_of(x - b.left, aw, bw);
            if (sx >= s.bounds.left && sx < s.bounds.right && (!mask || g->on[x - g->b.left])) c->mem[dp + (uint32_t)(x - d.bounds.left)] = c->mem[sp + (uint32_t)(sx - s.bounds.left)];
        }
    }
}

const uint8_t *mac_pixels(mac_host *h, uint32_t port, int *w, int *hgt, int *row)
{
    return port ? mac_pixmap(h, m68k_r32(&h->cpu, port + PORT_PIXMAP), w, hgt, row) : NULL;
}

uint8_t *mac_pixmap(mac_host *h, uint32_t handle, int *w, int *hgt, int *row)
{
    m68k *c = &h->cpu;
    if (!handle) return NULL;
    const bits b = read_bits(c, m68k_r32(c, handle));
    *w = (int)(b.bounds.right - b.bounds.left);
    *hgt = (int)(b.bounds.bottom - b.bounds.top);
    *row = (int)b.row;
    return b.base + b.row * (uint32_t)*hgt <= c->size ? c->mem + b.base : NULL;
}

/* --- system calls --- */

static uint32_t arg16(m68k *c) { const uint32_t v = m68k_r16(c, c->a[7]); c->a[7] += 2; return v; }
static uint32_t arg32(m68k *c) { const uint32_t v = m68k_r32(c, c->a[7]); c->a[7] += 4; return v; }

static void register_call(mac_host *h, unsigned op)
{
    m68k *c = &h->cpu;
    const uint32_t a0 = c->a[0], d0 = c->d[0];
    switch (op & 0xFF) {
    case 0x1E: c->a[0] = heap_new(h, d0, (op & 0x200) != 0); c->d[0] = 0; return;           /* NewPtr */
    case 0x1F: heap_free(h, a0); c->d[0] = 0; return;                                       /* DisposePtr */
    case 0x22: c->a[0] = handle_new(h, d0, (op & 0x200) != 0); c->d[0] = 0; return;         /* NewHandle */
    case 0x23: mac_handle_free(h, a0); c->d[0] = 0; return;                                     /* DisposeHandle */
    case 0x25: c->d[0] = m68k_r32(c, a0 + 4); return;                                       /* GetHandleSize */
    case 0x29: case 0x2A: case 0x49: case 0x4A: case 0x64: c->d[0] = 0; return;             /* HLock, HUnlock, HPurge, HNoPurge, MoveHHi */
    case 0x2E: {                                                                            /* BlockMove */
        const uint32_t a1 = c->a[1];
        if (a0 + d0 > c->size || a1 + d0 > c->size) { m68k_fail(c, "BlockMove outside memory"); return; }
        memmove(c->mem + a1, c->mem + a0, d0);
        c->d[0] = 0;
        return;
    }
    case 0x5D: return;                                                                      /* SwapMMUMode: always 32-bit addresses */
    default: m68k_fail(c, "system call %04X is not here, pc %06X", op, (unsigned)c->pc);
    }
}

static void toolbox_call(mac_host *h, unsigned op)
{
    m68k *c = &h->cpu;
    uint32_t p, q, r, s, t, u;
    switch (op) {
    case 0xA873: h->port = arg32(c); return;                                                /* SetPort */
    case 0xA874: m68k_w32(c, arg32(c), h->port); return;                                    /* GetPort */
    case 0xAA14: case 0xAA15: c->a[7] += 4; return;                                         /* RGBForeColor, RGBBackColor: always black and white */
    case 0xA852: case 0xA853: return;                                                       /* HideCursor, ShowCursor */
    case 0xA915: case 0xA91F: case 0xA981: c->a[7] += 4; return;                            /* ShowWindow, SelectWindow, DrawDialog */
    case 0xA91B: c->a[7] += 10; return;                                                     /* MoveWindow */
    case 0xA97C: c->a[7] += 10; m68k_w32(c, c->a[7], h->screen_port); return;               /* GetNewDialog: the one window there is */
    case 0xA975: m68k_w32(c, c->a[7], h->ticks); h->ticks += h->tick_step; return;          /* TickCount */
    case 0xA887: case 0xA888: case 0xA88A: c->a[7] += 2; return;                            /* TextFont, TextFace, TextSize: no text is drawn with them in flight */
    case 0xA8A7: {                                                                          /* SetRect(r, left, top, right, bottom) */
        box b;
        b.bottom = (int16_t)arg16(c); b.right = (int16_t)arg16(c); b.top = (int16_t)arg16(c); b.left = (int16_t)arg16(c);
        write_box(c, arg32(c), b);
        return;
    }
    case 0xA8A8: case 0xA8A9: {                                                             /* OffsetRect, InsetRect(r, dh, dv) */
        const int32_t dv = (int16_t)arg16(c), dh = (int16_t)arg16(c), far = op == 0xA8A8 ? 1 : -1;
        const uint32_t at = arg32(c);
        box b = read_box(c, at);
        b.top += dv; b.left += dh; b.bottom += far * dv; b.right += far * dh;
        write_box(c, at, b);
        return;
    }
    case 0xA8AA: {                                                                          /* SectRect(a, b, var r): Boolean */
        r = arg32(c); q = arg32(c); p = arg32(c);
        box b = common(read_box(c, p), read_box(c, q));
        const int any = b.right > b.left && b.bottom > b.top;
        if (!any) memset(&b, 0, sizeof b);
        write_box(c, r, b);
        m68k_w8(c, c->a[7], (uint32_t)any);
        return;
    }
    case 0xA8EC:                                                                            /* CopyBits(src, dst, srcRect, dstRect, mode, mask) */
        u = arg32(c); t = arg16(c); s = arg32(c); r = arg32(c); q = arg32(c); p = arg32(c);
        copy_bits(h, p, q, r, s, t, u);
        return;
    case 0xA9A0: {                                                                          /* GetResource(kind, id): Handle */
        const int id = (int16_t)arg16(c);
        const uint32_t kind = arg32(c);
        const char name[4] = { (char)(kind >> 24), (char)(kind >> 16), (char)(kind >> 8), (char)kind };
        struct mac_res *e = find(h, name, id);
        if (e && !e->handle) {
            e->handle = handle_new(h, e->size, 0);
            if (!c->stop) memcpy(c->mem + m68k_r32(c, e->handle), h->file[e->file] + e->at, e->size);
        }
        m68k_w32(c, c->a[7], e ? e->handle : 0);
        return;
    }
    case 0xA9A3:                                                                            /* ReleaseResource */
        p = arg32(c);
        for (int k = 0; k < h->res_count; k++) if (p && h->res[k].handle == p) { mac_handle_free(h, p); h->res[k].handle = 0; }
        return;
    case 0xA9E1:                                                                            /* HandToHand: A0 becomes a copy */
        p = c->a[0];
        q = m68k_r32(c, p + 4);
        r = handle_new(h, q, 0);
        if (c->stop) return;
        memcpy(c->mem + m68k_r32(c, r), c->mem + m68k_r32(c, p), q);
        c->a[0] = r;
        c->d[0] = 0;
        return;
    case 0xA9EB: if (!sane_call(c, &h->environment)) m68k_fail(c, "floating point operation %04X is not here", (unsigned)m68k_r16(c, c->a[7])); return;
    case 0xA9EE: {                                                                          /* Pack7: 0 = NumToString, D0 to the string at A0 */
        char text[16];
        if (arg16(c)) { m68k_fail(c, "Pack7 other than NumToString"); return; }
        const int n = snprintf(text, sizeof text, "%d", (int)(int32_t)c->d[0]);
        m68k_w8(c, c->a[0], (uint32_t)n);
        for (int k = 0; k < n; k++) m68k_w8(c, c->a[0] + 1 + (uint32_t)k, (uint8_t)text[k]);
        return;
    }
    case 0xAA24: mac_handle_free(h, arg32(c)); return;                                          /* DisposeCTable */
    case 0xAA28: c->a[7] += 10; return;                                                     /* MakeITable: colours are never looked up */
    case 0xAA2A: m68k_w32(c, c->a[7], 0x1100); return;                                      /* GetMainDevice */
    case 0xAA91:                                                                            /* NewPalette(entries, colours, usage, tolerance) */
        c->a[7] += 10;
        m68k_w32(c, c->a[7], handle_new(h, 16 + 16 * 256, 1));
        return;
    case 0xAA94: c->a[7] += 4; return;                                                      /* ActivatePalette */
    case 0xAA95: c->a[7] += 10; return;                                                     /* SetPalette(window, palette, updates) */
    case 0xAA97: c->a[7] += 2; return;                                                      /* PmForeColor */
    case 0xAA9E: c->a[7] += 8; return;                                                      /* SetEntryUsage(palette, entry, usage, tolerance) */
    case 0xAA9A: {                                                                          /* AnimatePalette(window, colours, from, to, count) */
        const uint32_t n = arg16(c), to = arg16(c), from = arg16(c), table = m68k_r32(c, arg32(c));
        c->a[7] += 4;
        for (uint32_t k = 0; k < n && to + k < 256; k++)
            for (uint32_t i = 0; i < 3; i++) h->screen_palette[to + k][i] = (uint8_t)m68k_r8(c, table + 8 + 8 * (from + k) + 2 + 2 * i);
        return;
    }
    case 0xAA99:                                                                            /* AnimateEntry(window, entry, colour) */
        p = arg32(c); q = arg16(c); c->a[7] += 4;
        for (uint32_t i = 0; i < 3; i++) h->screen_palette[q & 255][i] = (uint8_t)m68k_r8(c, p + 2 * i);
        return;
    case 0xAB1D:                                                                            /* QDExtensions: D0 says which */
        switch (c->d[0]) {
        case 0x160000:                                                                      /* NewGWorld(var world, depth, bounds, colours, device, flags): error */
            c->a[7] += 8; s = arg32(c); r = arg32(c); q = arg16(c); p = arg32(c);
            if (q != 8 && q != 0) { m68k_fail(c, "a GWorld %u bits deep", (unsigned)q); return; }
            m68k_w32(c, p, new_port(h, r, s));
            m68k_w16(c, c->a[7], 0);
            return;
        case 0x40001: c->a[7] += 4; m68k_w8(c, c->a[7], 1); return;                         /* LockPixels */
        case 0x40002: c->a[7] += 4; return;                                                 /* UnlockPixels */
        case 0x40004: free_port(h, arg32(c)); return;                                       /* DisposeGWorld */
        case 0x40007: c->a[7] += 4; return;                                                 /* CTabChanged: nothing is kept that hangs on a table's seed */
        case 0x4000F: p = arg32(c); m68k_w32(c, c->a[7], m68k_r32(c, m68k_r32(c, p))); return;  /* GetPixBaseAddr */
        case 0x40017: p = arg32(c); m68k_w32(c, c->a[7], m68k_r32(c, p + PORT_PIXMAP)); return; /* GetGWorldPixMap */
        default: m68k_fail(c, "QDExtensions %08X is not here, pc %06X", (unsigned)c->d[0], (unsigned)c->pc);
        }
        return;
    default: m68k_fail(c, "system call %04X is not here, pc %06X", op, (unsigned)c->pc);
    }
}

static void system_call(m68k *c, unsigned op)
{
    mac_host *h = c->user;
    h->calls++;
    if (op >= 0xA0F0 && op <= 0xA0FF && h->hook) { h->hook(h, op); return; }
    if (op & 0x800) toolbox_call(h, op); else register_call(h, op);
}

/* --- loading and calling --- */

static uint8_t *copy_of(const uint8_t *p, size_t n)
{
    uint8_t *q = malloc(n ? n : 1);
    if (q) memcpy(q, p, n);
    return q;
}

static const char *load(mac_host *h)
{
    m68k *c = &h->cpu;
    const struct mac_res *code0 = find(h, "CODE", 0), *data = find(h, "DATA", 0), *zero = find(h, "ZERO", 0), *strings = find(h, "STRS", 0);
    if (!code0 || !data || !zero || !strings || code0->file || code0->size < 16) return "not the Macintosh program";
    const uint8_t *app = h->file[0];
    h->globals = be32(app + code0->at + 4);
    if (h->globals > 0x60000 || strings->size > 0x10000) return "not the Macintosh program this was made for";
    uint32_t at = A5_AT - h->globals, i = 0, j = 0;                         /* CODE 1:00142: words, a zero word followed by a run of zeroes */
    while (at < A5_AT) {
        if (i + 2 > data->size) return "the Macintosh program's data is cut short";
        const uint32_t w = be16(app + data->at + i);
        i += 2;
        m68k_w16(c, at, w);
        at += 2;
        if (!w) {
            if (j + 2 > zero->size) return "the Macintosh program's data is cut short";
            at += be16(app + zero->at + j);
            j += 2;
        }
    }
    if (at != A5_AT) return "the Macintosh program's data does not unpack to its size";
    memcpy(c->mem + STRINGS_AT, app + strings->at, strings->size);
    const struct mac_res *drel = find(h, "DREL", 0);                        /* CODE 1:0016C: addresses inside the data; one word below 32K, else two */
    if (!drel) return "not the Macintosh program";
    for (uint32_t k = 0; k + 2 <= drel->size;) {
        uint32_t w = be16(app + drel->at + k);
        k += 2;
        if (w & 0x8000) w |= 0xFFFF0000u;
        else {
            if (k + 2 > drel->size) return "the Macintosh program's data is cut short";
            w = 0u - (w << 16 | be16(app + drel->at + k));
            k += 2;
        }
        const uint32_t p = A5_AT + (w & ~1u);
        m68k_w32(c, p, m68k_r32(c, p) + (w & 1 ? STRINGS_AT : A5_AT));
    }
    for (int n = 1; n < 16; n++) {                                          /* CODE 1:00194: an odd offset is relative to the strings, an even one to A5 */
        const struct mac_res *s = find(h, "CODE", n), *rel = find(h, "CREL", n);
        if (!s) continue;
        if (s->size > 0x10000) return "a segment of the Macintosh program is too large";
        const uint32_t to = SEGMENT_AT + 0x10000 * (uint32_t)n;
        memcpy(c->mem + to, app + s->at, s->size);
        for (uint32_t k = 0; rel && k + 2 <= rel->size; k += 2) {
            const uint32_t w = be16(app + rel->at + k), p = to + (w & 0xFFFE);
            m68k_w32(c, p, m68k_r32(c, p) + (w & 1 ? STRINGS_AT : A5_AT));
        }
    }
    for (uint32_t k = 16; k + 8 <= code0->size; k += 8) {                   /* the jump table as the segment loader leaves it: segment, jmp address */
        const uint8_t *e = app + code0->at + k;
        const uint32_t to = A5_AT + 0x20 + (k - 16);
        m68k_w16(c, to, be16(e + 4));
        m68k_w16(c, to + 2, 0x4EF9);
        m68k_w32(c, to + 4, SEGMENT_AT + 0x10000 * be16(e + 4) + 4 + be16(e));
    }
    return c->stop ? c->error : NULL;
}

int mac_call(mac_host *h, int segment, uint32_t offset, const void *args, int bytes)
{
    m68k *c = &h->cpu;
    if (c->stop) return 0;
    c->a[7] = STACK_AT - (uint32_t)bytes;
    if (bytes) memcpy(c->mem + c->a[7], args, (size_t)bytes);
    c->a[7] -= 4;
    m68k_w32(c, c->a[7], RETURN_AT);
    c->a[5] = A5_AT;
    c->a[6] = STACK_AT + 0x40;
    c->pc = mac_code(segment, offset);
    if (m68k_run(c, RETURN_AT, 400000000u)) return 1;
    m68k_fail(c, "CODE %d:%05X did not return", segment, (unsigned)offset);
    return 0;
}

mac_host *mac_host_open(const uint8_t *const fork[MAC_FILES], const size_t size[MAC_FILES], char *error, size_t room)
{
    mac_host *h = calloc(1, sizeof *h);
    const char *why = "out of memory";
    if (!h || !(h->cpu.mem = calloc(1, MEMORY))) goto bad;
    m68k *c = &h->cpu;
    c->size = MEMORY;
    c->user = h;
    c->trap = system_call;
    for (int k = 0; k < MAC_FILES; k++) {
        if (size[k] > 0x7FFFFFFF || !(h->file[k] = copy_of(fork[k], size[k]))) goto bad;
        h->file_size[k] = (uint32_t)size[k];
        if (!read_map(h, k)) { why = "a Macintosh file has no readable resources"; goto bad; }
    }
    if ((why = load(h)) != NULL) goto bad;
    h->heap_free = HEAP_AT + BLOCK;
    m68k_w32(c, h->heap_free - 8, HEAP_END - HEAP_AT - BLOCK);
    m68k_w32(c, h->heap_free - 4, 0);
    m68k_w32(c, 0x1100, 0x1110);                                            /* the main device's record: only its rectangle is asked for */
    const box screen = { 0, 0, MAC_SCREEN_H, MAC_SCREEN_W };
    write_box(c, 0x1110 + 0x22, screen);
    h->screen_port = h->port = new_port(h, 0x1110 + 0x22, 0);
    if (c->stop) { why = c->error; goto bad; }
    return h;
bad:
    if (error && room) snprintf(error, room, "%s", why ? why : "out of memory");
    mac_host_close(h);
    return NULL;
}

void mac_host_close(mac_host *h)
{
    if (!h) return;
    for (int k = 0; k < MAC_FILES; k++) free(h->file[k]);
    free(h->res);
    free(h->cpu.mem);
    free(h);
}
