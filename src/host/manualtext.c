/* manualtext.c - see manualtext.h.
 *
 * The corrections (tools/manual_text.py writes them), little-endian:
 *
 *   "MTX1", pages, check of the text behind the pages, pieces, letters of the result, the lengths of the five lists that follow (each 32 bits)
 *   words     for each page a byte a word, and 0 at the page's end. Its low four bits: 1 the next word behind the page as it is, 2 to 12 that
 *             word with 1 to 11 changes, 13 a word written out. NOT_NEXT: another word than the next; NEW_LINE; SPLIT at the line's end
 *   letters   a change: 3 * (letters after the change before) + 0 for another letter, 1 for one put in, 2 for one taken out; then the letter
 *             (not for 2). A word written out: its letters, under manualtext_mask, the last with 128 added. A split word: how many letters stand on the first line
 *   jumps     how far from the next word
 *   lines     each line's top against the line before, its height, its left end against the line before
 *   widths    each word's gap after the one before (not the first of a line) and its width
 *
 * Numbers in the last three lists take 7 bits a byte, the lowest first; those that can be negative are stored as 2n, or -2n - 1. */
#include "manualtext.h"
#include "inflate.h"
#include "pdfoutline.h"

#include <stdlib.h>
#include <string.h>

enum { WRITTEN_OUT = 13, NOT_NEXT = 0x10, NEW_LINE = 0x20, SPLIT = 0x40, HEAD = 40, MOST_LETTERS = 64 };

typedef struct { const uint8_t *p, *end; int bad; } list;

static int next_byte(list *l)
{
    if (l->p == l->end) { l->bad = 1; return 0; }
    return *l->p++;
}

static int32_t number(list *l)
{
    uint32_t v = 0;
    for (int shift = 0; shift < 28; shift += 7) {
        const int c = next_byte(l);
        v |= (uint32_t)(c & 127) << shift;
        if (c < 128) return (int32_t)v;
    }
    l->bad = 1;
    return 0;
}

static int32_t signed_number(list *l)
{
    const int32_t v = number(l);
    return v & 1 ? -(v + 1) / 2 : v / 2;
}

static uint32_t u32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

uint32_t manualtext_sum(const char *text, size_t n, uint32_t h)
{
    for (size_t i = 0; i < n; i++) h = (h ^ (uint8_t)text[i]) * 16777619u;
    return h;
}

int manualtext_mask(uint32_t *key)
{
    *key = *key * 1103515245u + 12345u;
    return *key >> 16 & 127;
}

/* A word with its changes into out: its length, or 0 when something is wrong. */
static int changed(const char *from, int n, int changes, list *l, char *out)
{
    int at = 0, k = 0;
    for (int i = 0; i < changes; i++) {
        const int c = next_byte(l), to = at + c / 3, kind = c % 3;
        if (to > n || k + (to - at) >= MOST_LETTERS || (to == n && kind != 1)) return 0;
        while (at < to) out[k++] = from[at++];
        if (kind != 2) out[k++] = (char)next_byte(l);
        if (kind != 1) at++;
    }
    if (k + (n - at) > MOST_LETTERS) return 0;
    while (at < n) out[k++] = from[at++];
    return k;
}

int manualtext_build(const char *text, const uint32_t *start, int pages, const uint8_t *raw, size_t n, manualtext *out)
{
    memset(out, 0, sizeof *out);
    if (n < HEAD || memcmp(raw, "MTX1", 4) || pages < 1 || u32(raw + 4) != (uint32_t)pages || u32(raw + 8) != manualtext_sum(text, start[pages], MANUALTEXT_CHECK)) return 0;
    list l[5];
    size_t at = HEAD;
    for (int i = 0; i < 5; i++) {
        const uint32_t k = u32(raw + 20 + 4 * i);
        if (k > n - at) return 0;
        l[i].p = raw + at;
        l[i].end = l[i].p + k;
        l[i].bad = 0;
        at += k;
    }
    list *const words = &l[0], *const letters = &l[1], *const jumps = &l[2], *const lines = &l[3], *const widths = &l[4];
    const uint32_t pieces = u32(raw + 12), length = u32(raw + 16);
    if (at != n || pieces > n || length > 8 * n) return 0;
    out->pages = pages;
    out->text = (char *)malloc((size_t)length + 1);
    out->page = (uint32_t *)malloc(((size_t)pages + 1) * sizeof *out->page);
    out->piece = (manualtext_piece *)malloc(((size_t)pieces + 1) * sizeof *out->piece);
    uint32_t *const behind = (uint32_t *)malloc(((size_t)start[pages] + 2) * sizeof *behind);     /* where a page's words begin; one more for their end */
    int ok = out->text && out->page && out->piece && behind;
    uint32_t t = 0, k = 0, key = manualtext_sum(text, start[pages], MANUALTEXT_KEY);
    for (int p = 0; ok && p < pages; p++) {
        int32_t count = 0, use = 0, y = 0, x = 0, height = 0, end = 0;
        for (uint32_t i = start[p]; i < start[p + 1]; i++) if (i == start[p] || text[i - 1] == ' ') behind[count++] = i;
        behind[count] = start[p + 1];
        out->page[p] = k;
        for (int op; ok && (op = next_byte(words)) != 0; ) {
            char w[MOST_LETTERS + 1];
            int len = 0;
            const int how = op & 15;
            if (how == WRITTEN_OUT) {
                for (int c = 0; c < 128 && len < MOST_LETTERS; w[len++] = (char)((c & 127) ^ manualtext_mask(&key))) c = next_byte(letters);
            } else {
                if (op & NOT_NEXT) use += signed_number(jumps);
                if (how < 1 || how > WRITTEN_OUT || use < 0 || use >= count) { ok = 0; break; }
                len = changed(text + behind[use], (int)(behind[use + 1] - behind[use]) - 1, how - 1, letters, w);
                use++;
            }
            const int first = op & SPLIT ? next_byte(letters) : 0;                   /* letters on the first of two lines */
            if (!len || t + (uint32_t)len + 1 > length || first >= len) { ok = 0; break; }
            for (int part = 0; part <= (first > 0); part++) {
                if (part || (op & NEW_LINE)) {
                    y += signed_number(lines);
                    height = number(lines);
                    x += signed_number(lines);
                    end = x;
                } else {
                    end += signed_number(widths);
                }
                const int32_t from = end;
                end += number(widths);
                if (k == pieces || from < 0 || end > 65535 || y < 0 || height > 65535 - y) { ok = 0; break; }
                const manualtext_piece v = { t + (uint32_t)(part ? first : 0), (uint16_t)from, (uint16_t)y, (uint16_t)end, (uint16_t)(y + height) };
                out->piece[k++] = v;
            }
            memcpy(out->text + t, w, (size_t)len);
            t += (uint32_t)len;
            out->text[t++] = ' ';
        }
        if (k > out->page[p]) out->text[t - 1] = '\n';
    }
    free(behind);
    for (int i = 0; i < 5; i++) ok = ok && !l[i].bad && l[i].p == l[i].end;
    if (!ok || t != length || k != pieces) { manualtext_free(out); return 0; }
    const manualtext_piece last = { t, 0, 0, 0, 0 };
    out->text[t] = 0;
    out->piece[k] = last;
    out->page[pages] = k;
    out->length = t;
    out->pieces = k;
    return 1;
}

static int base64(int c)
{
    return c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
}

int manualtext_open(const uint8_t *data, size_t n, manualtext *out)
{
    pdfoutline_words w;
    memset(out, 0, sizeof *out);
    if (!pdfoutline_read_words(data, n, &w)) return 0;
    uint8_t *const packed = (uint8_t *)malloc((size_t)manualtext_packed + 3), *const raw = (uint8_t *)malloc(manualtext_unpacked);
    size_t k = 0;
    uint32_t bits = 0;
    int have = 0, ok = 0;
    if (packed && raw) {
        for (const char *const *row = manualtext_rows; *row; row++) {
            for (const char *c = *row; *c && base64(*c) >= 0 && k < manualtext_packed; c++) {
                bits = bits << 6 | (uint32_t)base64(*c);
                if ((have += 6) >= 8) packed[k++] = (uint8_t)(bits >> (have -= 8));
            }
        }
        ok = k == manualtext_packed && inflate_zlib(packed, k, raw, manualtext_unpacked) == (long)manualtext_unpacked &&
             manualtext_build(w.text, w.start, w.pages, raw, manualtext_unpacked, out);
    }
    free(packed);
    free(raw);
    pdfoutline_free_words(&w);
    return ok;
}

void manualtext_free(manualtext *t)
{
    free(t->text);
    free(t->page);
    free(t->piece);
    memset(t, 0, sizeof *t);
}

static int is_digit(int c) { return c >= '0' && c <= '9'; }
static int is_letter(int c) { return (c >= 'a' && c <= 'z') || is_digit(c); }

size_t manualtext_query(const char *typed, char *out, size_t room)
{
    size_t k = 0;
    for (const char *p = typed; *p && k + 1 < room; p++) {
        const int c = *p >= 'A' && *p <= 'Z' ? *p + 32 : *p, last = k ? out[k - 1] : ' ';
        if (is_letter(c)) out[k++] = (char)c;
        else if (c == '.' && is_digit(last) && is_digit(p[1])) out[k++] = '.';
        else if ((c == ' ' || c == '\t') && last != ' ' && last != '-') out[k++] = ' ';
        else if ((c == '-' || c == '/' || c == ':') && last != '-') { if (last == ' ' && k) k--; if (k) out[k++] = '-'; }
    }
    out[k] = 0;
    return k;
}

/* Where the query, looked for from text[j] on, ends; 0 when it is not there. loose: a space in it may be missing in the text. */
static uint32_t match(const char *text, uint32_t j, const char *q, int loose)
{
    for (; *q; q++) {
        if (*q == ' ') {
            if (text[j] == '\n' || text[j] == 0) return q[1] ? 0 : j;
            if (text[j] != ' ' && text[j] != '-') { if (loose && q[1]) continue; return 0; }
            if (!q[1]) return j;                                    /* a space at the end asks for the word's end and is no part of the place */
            j++;
        } else if (*q == '-') {
            if (text[j] == '-') { if (text[++j] == ' ' && q[1]) j++; }           /* as in "long- and medium-range" */
            else if (text[j] == ' ' && q[1]) j++;
            else if (!q[1] && text[j] != ' ' && text[j] != '\n') return 0;
        } else {
            if (text[j] == '-') j++;                                /* "standoff" finds "stand-off", and a word split at a line's end */
            if (text[j] != *q) return 0;
            j++;
        }
    }
    return j;
}

int manualtext_find(const manualtext *t, const char *typed, manualtext_hit **hits)
{
    char q[256];
    int count = 0, room = 0;
    *hits = NULL;
    if (!t->text || !manualtext_query(typed, q, sizeof q)) return 0;
    for (int pass = 0; pass < 3 && !count; pass++) {               /* 0: as typed; 1: "stand off" for "standoff"; 2: inside words */
        for (uint32_t i = 0; i < t->length; i++) {
            if (t->text[i] != q[0]) continue;
            const int before = i ? t->text[i - 1] : ' ';
            if (pass < 2 && (is_letter(before) || before == '.')) continue;
            const uint32_t to = match(t->text, i, q, pass > 0);
            if (!to) continue;
            if (count == room) {
                manualtext_hit *const more = (manualtext_hit *)realloc(*hits, (size_t)(room = room ? 2 * room : 64) * sizeof *more);
                if (!more) return count;
                *hits = more;
            }
            const manualtext_hit h = { i, to };
            (*hits)[count++] = h;
        }
    }
    return count;
}

/* The piece that text[at] belongs to. */
static uint32_t piece_of(const manualtext *t, uint32_t at)
{
    uint32_t a = 0, z = t->pieces;                                  /* piece[a].at <= at < piece[z].at */
    while (z - a > 1) {
        const uint32_t m = a + (z - a) / 2;
        if (t->piece[m].at <= at) a = m; else z = m;
    }
    return a;
}

int manualtext_page_of(const manualtext *t, uint32_t at)
{
    const uint32_t k = piece_of(t, at);
    int a = 0, z = t->pages;
    while (z - a > 1) {
        const int m = a + (z - a) / 2;
        if (t->page[m] <= k) a = m; else z = m;
    }
    return a;
}

int manualtext_boxes(const manualtext *t, manualtext_hit h, manualtext_box *out, int capacity)
{
    int n = 0;
    for (uint32_t k = piece_of(t, h.from), first = k; k < t->pieces && t->piece[k].at < h.to; k++) {
        const manualtext_piece *const p = &t->piece[k];
        const int same_line = k > first && p->y0 == p[-1].y0 && p->y1 == p[-1].y1 && p->x0 >= p[-1].x0;
        if (same_line) { out[n - 1].x1 = p->x1 / 2.0f; continue; }
        if (n == capacity) break;
        const manualtext_box b = { p->x0 / 2.0f, p->y0 / 2.0f, p->x1 / 2.0f, p->y1 / 2.0f };
        out[n++] = b;
    }
    return n;
}
