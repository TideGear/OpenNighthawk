/* pdfoutline.c - reading a PDF's bookmarks (see pdfoutline.h). Positions are offsets into the file; 0 means "not there" (no value starts there). */
#include "pdfoutline.h"

#include "inflate.h"

#include <stdlib.h>
#include <string.h>

enum { MAX_OBJECTS = 1000000, MAX_PAGES = 20000, MAX_DEPTH = 24, MAX_STEPS = 20000 };

typedef struct {
    const uint8_t *d;
    size_t n;
    size_t *at;                         /* where object i begins, 0 for none */
    uint32_t objects;
    uint32_t *page;                     /* the object number of each page, in order */
    int pages, steps;
} pdf;

static int is_space(int c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == 0; }
static int is_digit(int c) { return c >= '0' && c <= '9'; }
static int is_delim(int c) { return c == '(' || c == ')' || c == '<' || c == '>' || c == '[' || c == ']' || c == '{' || c == '}' || c == '/' || c == '%'; }
static int byte_at(const pdf *p, size_t i) { return i < p->n ? p->d[i] : -1; }

static size_t skip_space(const pdf *p, size_t i)
{
    for (;;) {
        while (i < p->n && is_space(p->d[i])) i++;
        if (byte_at(p, i) != '%') return i;
        while (i < p->n && p->d[i] != '\r' && p->d[i] != '\n') i++;
    }
}

static int starts(const pdf *p, size_t i, const char *word)
{
    const size_t k = strlen(word);
    return i < p->n && p->n - i >= k && !memcmp(p->d + i, word, k);
}

/* An unsigned number at i; where it ends, or 0 when there is none (or it is absurdly long). */
static size_t number(const pdf *p, size_t i, uint64_t *value)
{
    uint64_t v = 0;
    size_t j = i;
    while (j < p->n && is_digit(p->d[j]) && j - i < 18) v = v * 10 + (uint64_t)(p->d[j++] - '0');
    if (j == i || (j < p->n && is_digit(p->d[j]))) return 0;
    *value = v;
    return j;
}

/* "12 0 R" at i: its end and the object's number, or 0. */
static size_t reference(const pdf *p, size_t i, uint32_t *object)
{
    uint64_t num, gen;
    size_t j = number(p, i, &num);
    if (!j || !is_space(byte_at(p, j))) return 0;
    j = number(p, skip_space(p, j), &gen);
    if (!j || !is_space(byte_at(p, j))) return 0;
    j = skip_space(p, j);
    if (byte_at(p, j) != 'R' || num >= p->objects) return 0;
    *object = (uint32_t)num;
    return j + 1;
}

/* Past the value at i, or 0 when it does not end. */
static size_t skip_value(const pdf *p, size_t i, int depth)
{
    uint32_t object;
    size_t j;
    if (depth > MAX_DEPTH) return 0;
    i = skip_space(p, i);
    const int c = byte_at(p, i);
    if (c < 0) return 0;
    if (c == '(') {
        int open = 0;
        for (; i < p->n; i++) {
            if (p->d[i] == '\\') i++;
            else if (p->d[i] == '(') open++;
            else if (p->d[i] == ')' && --open == 0) return i + 1;
        }
        return 0;
    }
    if (c == '[' || starts(p, i, "<<")) {
        const char *end = c == '[' ? "]" : ">>";
        i += strlen(end);
        for (;;) {
            i = skip_space(p, i);
            if (starts(p, i, end)) return i + strlen(end);
            if (!(i = skip_value(p, i, depth + 1))) return 0;
        }
    }
    if (c == '<') {
        while (i < p->n && p->d[i] != '>') i++;
        return i < p->n ? i + 1 : 0;
    }
    if ((j = reference(p, i, &object)) != 0) return j;
    j = i + (c == '/');
    while (j < p->n && !is_space(p->d[j]) && !is_delim(p->d[j])) j++;
    return j > i ? j : 0;                             /* a stray closing bracket is no value */
}

/* The value of /key in the dictionary at i, or 0. */
static size_t find(const pdf *p, size_t i, const char *key)
{
    const size_t k = strlen(key);
    if (!i) return 0;
    i = skip_space(p, i);
    if (!starts(p, i, "<<")) return 0;
    i += 2;
    for (;;) {
        i = skip_space(p, i);
        if (byte_at(p, i) != '/') return 0;           /* the end, or damage */
        const size_t name = ++i;
        while (i < p->n && !is_space(p->d[i]) && !is_delim(p->d[i])) i++;
        const int same = i - name == k && !memcmp(p->d + name, key, k);
        i = skip_space(p, i);
        if (same) return i < p->n ? i : 0;
        if (!(i = skip_value(p, i, 0))) return 0;
    }
}

/* Where the content of an object begins, or 0. */
static size_t object_at(const pdf *p, uint32_t object)
{
    uint64_t num, gen;
    if (object >= p->objects || !p->at[object]) return 0;
    size_t i = number(p, skip_space(p, p->at[object]), &num);
    if (!i || num != object || !(i = number(p, skip_space(p, i), &gen))) return 0;
    i = skip_space(p, i);
    if (!starts(p, i, "obj")) return 0;
    i = skip_space(p, i + 3);
    return i < p->n ? i : 0;
}

/* A value, or the object it refers to; *object is that object's number (0 when the value stands here). */
static size_t resolve(const pdf *p, size_t i, uint32_t *object)
{
    uint32_t r = 0;
    if (object) *object = 0;
    for (int hops = 0; i && hops < 8; hops++) {
        if (!reference(p, i, &r)) return i;
        if (object) *object = r;
        i = object_at(p, r);
    }
    return 0;
}

static size_t get(const pdf *p, size_t dict, const char *key, uint32_t *object) { return resolve(p, find(p, dict, key), object); }

/* The classic cross-reference tables, the newest first: a later table never replaces an entry. The newest trailer dictionary, or 0. */
static size_t read_xref(pdf *p)
{
    size_t from = p->n > 2048 ? p->n - 2048 : 0, start = 0, first_trailer = 0;
    uint64_t at = 0;
    for (size_t i = from; i + 9 <= p->n; i++) if (starts(p, i, "startxref")) start = i + 9;
    if (!start || !number(p, skip_space(p, start), &at)) return 0;
    for (int tables = 0; tables < 64; tables++) {
        if (at >= p->n) break;
        size_t i = skip_space(p, (size_t)at);
        if (!starts(p, i, "xref")) break;
        i = skip_space(p, i + 4);
        while (is_digit(byte_at(p, i))) {
            uint64_t base, count;
            if (!(i = number(p, i, &base)) || !(i = number(p, skip_space(p, i), &count))) return 0;
            i = skip_space(p, i);
            if (base > MAX_OBJECTS || count > MAX_OBJECTS || base + count > MAX_OBJECTS || count > (p->n - i) / 18) return 0;
            if (base + count > p->objects) {
                size_t *more = (size_t *)realloc(p->at, (size_t)(base + count) * sizeof *more);
                if (!more) return 0;
                memset(more + p->objects, 0, ((size_t)(base + count) - p->objects) * sizeof *more);
                p->at = more;
                p->objects = (uint32_t)(base + count);
            }
            for (uint64_t k = 0; k < count; k++) {
                uint64_t offset, gen;
                if (!(i = number(p, skip_space(p, i), &offset)) || !(i = number(p, skip_space(p, i), &gen))) return 0;
                i = skip_space(p, i);
                if (byte_at(p, i) == 'n' && offset < p->n && !p->at[base + k]) p->at[base + k] = (size_t)offset;
                i = skip_space(p, i + 1);
            }
        }
        if (!starts(p, i, "trailer")) break;
        const size_t trailer = skip_space(p, i + 7);
        if (!first_trailer) first_trailer = trailer;
        if (!number(p, find(p, trailer, "Prev"), &at) || !find(p, trailer, "Prev")) break;
    }
    return first_trailer;
}

/* The leaves of the page tree, in order. */
static void read_pages(pdf *p, size_t node, uint32_t object, int depth)
{
    if (!node || depth > MAX_DEPTH || ++p->steps > MAX_STEPS + MAX_PAGES) return;
    size_t kids = get(p, node, "Kids", NULL);
    if (!kids) {
        if (p->pages < MAX_PAGES && object) p->page[p->pages++] = object;
        return;
    }
    if (byte_at(p, kids) != '[') return;
    for (size_t i = skip_space(p, kids + 1); i < p->n && p->d[i] != ']'; i = skip_space(p, i)) {
        uint32_t kid;
        if (!(i = reference(p, i, &kid))) return;
        read_pages(p, object_at(p, kid), kid, depth + 1);
    }
}

/* The page a bookmark leads to, or -1: /Dest, or the /D of a GoTo action, beginning with the page's reference. */
static int target(const pdf *p, size_t item)
{
    uint32_t object;
    size_t dest = get(p, item, "Dest", NULL);
    if (!dest) {
        const size_t action = get(p, item, "A", NULL);
        if (!action || !starts(p, get(p, action, "S", NULL), "/GoTo")) return -1;
        dest = get(p, action, "D", NULL);
    }
    if (!dest || byte_at(p, dest) != '[' || !reference(p, skip_space(p, dest + 1), &object)) return -1;
    for (int i = 0; i < p->pages; i++) if (p->page[i] == object) return i;
    return -1;
}

static int hex(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

/* The bytes of the string at i (its escapes undone), at most capacity. */
static size_t string_bytes(const pdf *p, size_t i, uint8_t *out, size_t capacity)
{
    size_t k = 0;
    int open = 0, high = -1;
    if (byte_at(p, i) == '<') {
        for (i++; i < p->n && p->d[i] != '>' && k < capacity; i++) {
            const int v = hex(p->d[i]);
            if (v < 0) continue;
            if (high < 0) high = v; else { out[k++] = (uint8_t)(high << 4 | v); high = -1; }
        }
        if (high >= 0 && k < capacity) out[k++] = (uint8_t)(high << 4);
        return k;
    }
    if (byte_at(p, i) != '(') return 0;
    for (; i < p->n && k < capacity; i++) {
        int c = p->d[i];
        if (c == '(' && open++ == 0) continue;
        if (c == ')' && --open == 0) break;
        if (c == '\\') {
            if (++i >= p->n) break;
            c = p->d[i];
            if (c >= '0' && c <= '7') {
                int v = c - '0';
                for (int digits = 1; digits < 3 && i + 1 < p->n && p->d[i + 1] >= '0' && p->d[i + 1] <= '7'; digits++) v = v * 8 + p->d[++i] - '0';
                c = v & 255;
            } else if (c == '\r' || c == '\n') {      /* a line break in the file only */
                if (c == '\r' && byte_at(p, i + 1) == '\n') i++;
                continue;
            } else c = c == 'n' ? '\n' : c == 'r' ? '\r' : c == 't' ? '\t' : c == 'b' || c == 'f' ? ' ' : c;
        }
        out[k++] = (uint8_t)c;
    }
    return k;
}

/* The menu's font is plain: typographic quotes and dashes become the simple ones, control characters spaces, anything else unknown '?'. */
static int plain(unsigned c, int unicode)
{
    if (c < 32 || c == 127 || c == 160) return ' ';
    if (c < 127) return (int)c;
    if (unicode) return c == 0x2018 || c == 0x2019 ? '\'' : c == 0x201C || c == 0x201D ? '"' : c >= 0x2010 && c <= 0x2015 ? '-' : '?';
    return c == 0x8F || c == 0x90 ? '\'' : c == 0x8D || c == 0x8E ? '"' : c == 0x84 || c == 0x85 ? '-' : '?';
}

static void read_title(const pdf *p, size_t i, char *out)
{
    uint8_t raw[4 * PDFOUTLINE_TITLE];
    const size_t n = i ? string_bytes(p, i, raw, sizeof raw) : 0;
    const int wide = n >= 2 && raw[0] == 0xFE && raw[1] == 0xFF;
    size_t k = 0;
    for (size_t j = wide ? 2 : 0; j + (size_t)wide < n && k + 1 < PDFOUTLINE_TITLE; j += wide ? 2 : 1) {
        const int c = plain(wide ? (unsigned)raw[j] << 8 | raw[j + 1] : raw[j], wide);
        if (c == ' ' && (!k || out[k - 1] == ' ')) continue;
        out[k++] = (char)c;
    }
    while (k && out[k - 1] == ' ') k--;
    out[k] = 0;
}

static int read_items(pdf *p, size_t item, int level, pdfoutline_entry *out, int count, int capacity)
{
    while (item && level < 8 && count < capacity && ++p->steps < MAX_STEPS) {
        const int page = target(p, item);
        read_title(p, get(p, item, "Title", NULL), out[count].title);
        if (page >= 0 && out[count].title[0]) { out[count].level = level; out[count].page = page; count++; }
        count = read_items(p, get(p, item, "First", NULL), level + 1, out, count, capacity);
        item = get(p, item, "Next", NULL);
    }
    return count;
}

/* The file's objects and pages; the document's root dictionary, or 0. close_file in any case. */
static size_t open_file(pdf *p, const uint8_t *data, size_t n)
{
    uint32_t object = 0;
    memset(p, 0, sizeof *p);
    p->d = data;
    p->n = n;
    if (!data || n < 32 || memcmp(data, "%PDF-", 5)) return 0;
    const size_t trailer = read_xref(p);
    if (!trailer || !(p->page = (uint32_t *)malloc(MAX_PAGES * sizeof *p->page))) return 0;
    const size_t root = get(p, trailer, "Root", NULL), pages = get(p, root, "Pages", &object);
    read_pages(p, pages, object, 0);
    p->steps = 0;
    return root;
}

static void close_file(pdf *p) { free(p->page); free(p->at); }

int pdfoutline_read(const uint8_t *data, size_t n, pdfoutline_entry *out, int capacity)
{
    pdf p;
    int count = 0;
    const size_t root = open_file(&p, data, n);
    if (root) count = read_items(&p, get(&p, get(&p, root, "Outlines", NULL), "First", NULL), 0, out, count, capacity);
    close_file(&p);
    return count;
}

/* ---- the text behind the pages ---- */

enum { MAX_CONTENT = 4 << 20, MAX_WORD = 256 };
typedef struct { char *text; size_t n, room; int failed; } growing;

static void add(growing *g, const char *t, size_t n)
{
    if (g->failed) return;
    if (g->n + n > g->room) {
        const size_t room = g->room ? g->room * 2 + n : 65536;
        char *more = room > (64u << 20) ? NULL : (char *)realloc(g->text, room);
        if (!more) { g->failed = 1; return; }
        g->text = more;
        g->room = room;
    }
    memcpy(g->text + g->n, t, n);
    g->n += n;
}

/* The strings a page's drawing commands show: (...) Tj, <...> Tj and [...] TJ. */
static void read_commands(const uint8_t *d, size_t n, growing *g)
{
    pdf c;
    char word[MAX_WORD + 1];
    size_t k = 0, i = 0;
    memset(&c, 0, sizeof c);
    c.d = d;
    c.n = n;
    while ((i = skip_space(&c, i)) < n) {
        if (d[i] == '(' || (d[i] == '<' && byte_at(&c, i + 1) != '<')) {
            uint8_t raw[MAX_WORD];
            const size_t got = string_bytes(&c, i, raw, sizeof raw);
            for (size_t j = 0; j < got && k < MAX_WORD; j++) {
                const int v = raw[j] >= 'A' && raw[j] <= 'Z' ? raw[j] + 32 : raw[j];
                if ((v >= 'a' && v <= 'z') || is_digit(v)) word[k++] = (char)v;
            }
            if (!(i = skip_value(&c, i, 0))) return;
        } else if (is_delim(d[i])) {
            i++;
            if (d[i - 1] == '/') while (i < n && !is_space(d[i]) && !is_delim(d[i])) i++;
        } else {
            const size_t from = i;
            while (i < n && !is_space(d[i]) && !is_delim(d[i])) i++;
            const int c0 = d[from];
            if (is_digit(c0) || c0 == '-' || c0 == '.' || c0 == '+') continue;          /* a number, as between the strings of an array */
            if (i - from == 2 && c0 == 'T' && (d[from + 1] == 'j' || d[from + 1] == 'J') && k) { word[k++] = ' '; add(g, word, k); }
            k = 0;
        }
    }
}

static void read_stream(const pdf *p, size_t dict, uint8_t *room, growing *g)
{
    uint64_t length;
    const size_t end = dict ? skip_value(p, dict, 0) : 0, filter = get(p, dict, "Filter", NULL);
    size_t i = end ? skip_space(p, end) : 0;
    if (!i || !starts(p, i, "stream") || !number(p, get(p, dict, "Length", NULL), &length)) return;
    i += 6;
    if (byte_at(p, i) == '\r') i++;
    if (byte_at(p, i) == '\n') i++;
    if (i > p->n || length > p->n - i) return;
    if (!filter) { read_commands(p->d + i, (size_t)length, g); return; }
    if (!starts(p, filter, "/FlateDecode")) return;
    const long got = inflate_zlib(p->d + i, (size_t)length, room, MAX_CONTENT);
    if (got > 0) read_commands(room, (size_t)got, g);
}

int pdfoutline_read_words(const uint8_t *data, size_t n, pdfoutline_words *out)
{
    pdf p;
    growing g;
    uint8_t *room = NULL;
    memset(out, 0, sizeof *out);
    memset(&g, 0, sizeof g);
    const int ok = open_file(&p, data, n) && p.pages && (room = (uint8_t *)malloc(MAX_CONTENT)) != NULL &&
                   (out->start = (uint32_t *)malloc(((size_t)p.pages + 1) * sizeof *out->start)) != NULL;
    for (int i = 0; ok && i < p.pages; i++) {
        size_t at = get(&p, object_at(&p, p.page[i]), "Contents", NULL);
        out->start[i] = (uint32_t)g.n;
        if (byte_at(&p, at) != '[') { read_stream(&p, at, room, &g); continue; }
        uint32_t part;
        for (at = skip_space(&p, at + 1); (at = reference(&p, at, &part)) != 0; at = skip_space(&p, at)) read_stream(&p, object_at(&p, part), room, &g);
    }
    free(room);
    out->pages = p.pages;
    close_file(&p);
    add(&g, "", 1);                                                    /* the text ends with a 0 */
    out->text = g.text;
    if (!ok || g.failed) { pdfoutline_free_words(out); return 0; }
    out->start[out->pages] = (uint32_t)(g.n - 1);
    return 1;
}

void pdfoutline_free_words(pdfoutline_words *w)
{
    free(w->text);
    free(w->start);
    memset(w, 0, sizeof *w);
}
