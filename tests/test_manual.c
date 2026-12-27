/* test_manual.c - the Manual tab without its window: reading a PDF's bookmarks (src/host/pdfoutline.c), and turning, scrolling, zooming, the
 * contents list, typed page numbers and the search (src/host/manual.c); and what the search stands on: undoing zlib's compression
 * (src/host/inflate.c) and correcting the text behind the pages (src/host/manualtext.c). The PDFs are made here; nothing of the game's own
 * manual is in this file. With the player's Manual.pdf: test_manual --words, --text, --find or --every (with_file below). */
#include "inflate.h"
#include "manual.h"
#include "manualtext.h"
#include "pdfoutline.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); failures++; } } while (0)

/* A PDF of five pages in a tree of two levels, with bookmarks of three levels written in every way the reader knows. */
static char pdf[8192];
static size_t pdf_n;
static void make_pdf(void)
{
    static const char *const object[] = {
        "<</Type/Catalog/Pages 2 0 R/Outlines 10 0 R>>",
        "<</Type/Pages/Count 5/Kids[3 0 R 6 0 R 4 0 R]>>",
        "<</Type/Pages/Parent 2 0 R/Count 2/Kids[ 5 0 R  7 0 R ]>>",
        "<</Type/Pages/Parent 2 0 R/Count 2/Kids[8 0 R 9 0 R]>>",
        "<</Type/Page/Parent 3 0 R>>", "<</Type/Page/Parent 2 0 R>>", "<</Type/Page/Parent 3 0 R>>",
        "<</Type/Page/Parent 4 0 R>>", "<</Type/Page/Parent 4 0 R>>",
        "<</Type/Outlines/First 11 0 R/Last 14 0 R>>",
        "<</Title(One \\(1\\) \\\r\nof\\0402\\r)/Dest[5 0 R/Fit]/Next 14 0 R/First 12 0 R>>",       /* 11: escapes, a line break inside, a control character */
        "<</Odd<</Title(wrong)>>/Title<FEFF004900740020201900730020>/A 13 0 R/Next 15 0 R/First 17 0 R>>",   /* 12: hexadecimal UTF-16, through an action */
        "<</S/GoTo/D[7 0 R/XYZ null null 0]>>",
        "<</Title 16 0 R % a note\n/Dest [ 9 0 R /Fit ]>>",                                        /* 14: a title that stands elsewhere */
        "<</Title(No page)/A<</S/URI/URI(x)>>>>",                                                  /* 15: leads out of the document */
        "(Last (one))",
        "<</Title(Deep)/Dest[6 0 R]>>",
    };
    enum { N = sizeof object / sizeof object[0] };
    size_t at[N];
    int n = snprintf(pdf, sizeof pdf, "%%PDF-1.4\n");
    for (int i = 0; i < N; i++) { at[i] = (size_t)n; n += snprintf(pdf + n, sizeof pdf - (size_t)n, "%d 0 obj\n%s\nendobj\n", i + 1, object[i]); }
    const int old = n;                                              /* an older table that points object 1 elsewhere, then the newer one */
    n += snprintf(pdf + n, sizeof pdf - (size_t)n, "xref\n0 %d\n0000000000 65535 f\r\n", N + 1);
    for (int i = 0; i < N; i++) n += snprintf(pdf + n, sizeof pdf - (size_t)n, "%010u 00000 n\r\n", i ? (unsigned)at[i] : 9u);
    n += snprintf(pdf + n, sizeof pdf - (size_t)n, "trailer\n<</Size %d/Root 1 0 R>>\nstartxref\n%d\n%%%%EOF\n", N + 1, old);
    const int newer = n;
    n += snprintf(pdf + n, sizeof pdf - (size_t)n, "xref\n1 1\n%010u 00000 n \ntrailer\n<</Size %d/Root 1 0 R/Prev %d>>\nstartxref\n%d\n%%%%EOF\n", (unsigned)at[0], N + 1, old, newer);
    pdf_n = (size_t)n;
}

static void test_outline(void)
{
    static pdfoutline_entry e[64];
    make_pdf();
    CHECK(pdfoutline_read((const uint8_t *)pdf, pdf_n, e, 64) == 4);
    CHECK(!strcmp(e[0].title, "One (1) of 2") && e[0].level == 0 && e[0].page == 0);
    CHECK(!strcmp(e[1].title, "It 's") && e[1].level == 1 && e[1].page == 1);
    CHECK(!strcmp(e[2].title, "Deep") && e[2].level == 2 && e[2].page == 2);
    CHECK(!strcmp(e[3].title, "Last (one)") && e[3].level == 0 && e[3].page == 4);
    CHECK(pdfoutline_read((const uint8_t *)pdf, pdf_n, e, 2) == 2);
    CHECK(pdfoutline_read(NULL, 0, e, 64) == 0 && pdfoutline_read((const uint8_t *)"%PDF-", 5, e, 64) == 0);

    /* damaged files: cut at every length, and bytes changed at random. The copy ends exactly at its block's end, so reading past it is caught by
     * a checking allocator, and what comes back is always well formed. */
    uint32_t seed = 12345;
    for (int round = 0; round < 40000; round++) {
        const size_t n = round < (int)pdf_n ? (size_t)round : pdf_n;
        uint8_t *copy = (uint8_t *)malloc(n ? n : 1);
        if (!copy) break;
        memcpy(copy, pdf, n);
        if (round >= (int)pdf_n)
            for (int k = 0; k < 1 + round % 6; k++) {
                seed = seed * 1103515245u + 12345u;
                const size_t where = (seed >> 8) % n;
                seed = seed * 1103515245u + 12345u;
                copy[where] = round & 1 ? (uint8_t)(seed >> 16) : (uint8_t)"0123456789<>[]()/R \\"[(seed >> 16) % 20];
            }
        const int count = pdfoutline_read(copy, n, e, 64);
        int good = count >= 0 && count <= 64;
        for (int i = 0; good && i < count; i++) good = e[i].page >= 0 && e[i].page < 20000 && e[i].level >= 0 && e[i].level < 8 && e[i].title[0] && memchr(e[i].title, 0, sizeof e[i].title);
        CHECK(good);
        free(copy);
    }
    /* bookmarks and page trees that lead back to themselves end */
    static const char loop[] = "%PDF-1.4\n1 0 obj<</Pages 2 0 R/Outlines 3 0 R>>endobj 2 0 obj<</Kids[2 0 R 2 0 R 4 0 R]>>endobj 3 0 obj<</First 5 0 R>>endobj 4 0 obj<<>>endobj 5 0 obj<</Title(x)/Next 5 0 R/First 5 0 R/Dest[4 0 R]>>endobj ";
    char buf[1024];
    int n = snprintf(buf, sizeof buf, "%s", loop);
    const int table = n;
    n += snprintf(buf + n, sizeof buf - (size_t)n, "xref\n0 6\n0000000000 65535 f\r\n");
    for (int i = 1; i <= 5; i++) { char head[16]; snprintf(head, sizeof head, "%d 0 obj", i); n += snprintf(buf + n, sizeof buf - (size_t)n, "%010u 00000 n\r\n", (unsigned)(strstr(buf, head) - buf)); }
    n += snprintf(buf + n, sizeof buf - (size_t)n, "trailer<</Root 1 0 R>>startxref %d ", table);
    CHECK(pdfoutline_read((const uint8_t *)buf, (size_t)n, e, 64) == 64);
}

static size_t from_hex(const char *hex, uint8_t *out)
{
    size_t n = 0;
    for (unsigned v; sscanf(hex + 2 * n, "%2x", &v) == 1; n++) out[n] = (uint8_t)v;
    return n;
}

/* Streams zlib itself wrote: with codes of their own, with the fixed ones, and stored as they are. */
static void test_inflate(void)
{
    static const char dynamic[] =
        "78da75568996c2200cfc157fadbb3dacabadb5d6ebebb7398019c079af2805428e49d27eebce875e86e7380d87fbfcec6e34aef7ae39df8f3e9bc6e1"
        "78b7fd57c5b19986e676b834575fb35185c94bfed3c7db825859fa15c81f79d655d7e391b0f1d6b44db87f32d0ba9eaa29ee1aea6612a223e82fcf8f"
        "4265f98a097b1ba233046102927f1c269bf568db64bd5cb52c8b9e8c1e0a4fda66024cb4abe33f6475df934b21463a4044fc74d42105de2eb1d1ae8d"
        "11a0fb6d320ad0b168b07a2078cfc12c32217af01556b66ad4a2a68d215bae041f645380c0154ca971040b48e01ea1058d8ccac8f37ae9b4db81ae7d"
        "3c1e148cd180c4f39d22dd5ebfdfb69092e86948195955034c8dc14ab1fb53f87c4799074c29fec14cf257a7d309f2778dfc393b74828692238af252"
        "24a40864122029e1fcb665dcd4ba410c73953b034888deca1844f4e62c849b93a2ec41450a0eeba20900ceb191c804fecaf44207ad02779e02d35534"
        "886e6132d79cfa50901551a3ac269a30db3acf98e9e8944a2a065e97140e6581bc55ab11c4c6ac857c3e1f3036da0ee1229d3643e6df76079a0154c9"
        "835fb4ba20c37c49759c0c235374db92d72f4799025f6253e41af05c1c4b7e8306408d49102a459e82998245f7476bd28004d72cd9919172a8d599c1"
        "900eda6bad60be118c40bbc5f3dcc958e5799e550107dd1a7d6c08d3acd74f534a63e448ba115a4be6b6c80001ed106592840a67239df63651617311"
        "53265b590551f56a88493c4d88bf5fbe26aa65cb59b3237ee621011768b0a94f5d2e585c6a9d2a95803c5bf15aee8ba17c2932c7c79db5f7e5177156"
        "1ed17ceff6638de39831d0e965ca9f8dfc1d871fca66442b5f92ff604e6881";
    static const char fixed[] =
        "78012b4a4c492c5228429000395f065f";
    static const char stored[] =
        "7801010800f7ff61732069742069730c7702ce";
    static uint8_t in[1024], want[3100], out[3200];
    size_t n = from_hex(dynamic, in), k = 0;
    uint32_t seed = 1;
    while (k < 3000) {                                                  /* the text it was made of */
        static const char *const words[8] = { "radar", "wing", "stealth", "tower", "night", "hangar", "fuel", "map" };
        seed = seed * 1103515245u + 12345u;
        k += (size_t)snprintf((char *)want + k, 16, "%s ", words[(seed >> 16) % 8]);
        if ((seed >> 20) % 5 == 0) for (uint32_t i = (seed >> 8) % 9; i > 0; i--) want[k++] = (uint8_t)('a' + (seed >> 24) % 26);
    }
    CHECK(inflate_zlib(in, n, out, 3000) == 3000 && !memcmp(out, want, 3000));
    CHECK(inflate_zlib(in, n, out, 2999) == -1);
    CHECK(inflate_zlib(NULL, 0, out, 10) == -1);
    for (size_t cut = 0; cut < n; cut++) CHECK(inflate_zlib(in, cut, out, 3000) == -1);
    int passed = 0;
    for (size_t bit = 0; bit < 8 * n; bit++) {                          /* any one bit wrong is noticed, and nothing is written past the room */
        in[bit / 8] ^= (uint8_t)(1 << bit % 8);
        memset(out + 3000, 0xA5, 200);
        passed += inflate_zlib(in, n, out, 3000) >= 0 && memcmp(out, want, 3000);
        for (int i = 3000; i < 3200; i++) passed += out[i] != 0xA5;
        in[bit / 8] ^= (uint8_t)(1 << bit % 8);
    }
    CHECK(!passed);
    n = from_hex(fixed, in);
    CHECK(inflate_zlib(in, n, out, 100) == 17 && !memcmp(out, "radar radar radar", 17));
    n = from_hex(stored, in);
    CHECK(inflate_zlib(in, n, out, 8) == 8 && !memcmp(out, "as it is", 8) && inflate_zlib(in, n, out, 7) == -1);
}

/* The text a PDF's pages hold, from commands as they are and compressed, in one part or several. */
static void test_words(void)
{
    static const char page[] =
        "78da730a51d0773354303452084953d0082e494d8c31343529c9d0d55408c95288d670cba9d4d4353235b0313134373136b48b0df152d050d053004b"
        "6b6496a8178359ae2100a26e1235";
    uint8_t packed[256];
    char buf[2048];
    size_t at[8];
    const size_t k = from_hex(page, packed);
    int n = snprintf(buf, sizeof buf, "%%PDF-1.4\n");
#define OBJECT(i, ...) (at[i] = (size_t)n, n += snprintf(buf + n, sizeof buf - (size_t)n, "%d 0 obj\n", i), n += snprintf(buf + n, sizeof buf - (size_t)n, __VA_ARGS__))
    OBJECT(1, "<</Pages 2 0 R>>endobj\n");
    OBJECT(2, "<</Kids[3 0 R 4 0 R]>>endobj\n");
    OBJECT(3, "<</Type/Page/Contents 5 0 R>>endobj\n");
    OBJECT(4, "<</Type/Page/Contents[6 0 R 5 0 R]>>endobj\n");
    OBJECT(5, "<</Filter/FlateDecode/Length %d>>stream\r\n", (int)k);
    memcpy(buf + n, packed, k);
    n += (int)k;
    n += snprintf(buf + n, sizeof buf - (size_t)n, "\nendstream endobj\n");
    OBJECT(6, "<</Length 9>>stream\n(F-15) Tj\nendstream endobj\n");
    const int table = n;
    n += snprintf(buf + n, sizeof buf - (size_t)n, "xref\n0 7\n0000000000 65535 f\r\n");
    for (int i = 1; i <= 6; i++) n += snprintf(buf + n, sizeof buf - (size_t)n, "%010u 00000 n\r\n", (unsigned)at[i]);
    n += snprintf(buf + n, sizeof buf - (size_t)n, "trailer<</Root 1 0 R>>startxref %d ", table);
    pdfoutline_words w;
    CHECK(pdfoutline_read_words((const uint8_t *)buf, (size_t)n, &w) == 1);
    CHECK(w.pages == 2 && w.start[1] == 19 && w.start[2] == strlen(w.text) && !strcmp(w.text, "stealth flyat1 its f15 stealth flyat1 its "));
    pdfoutline_free_words(&w);
    CHECK(pdfoutline_read_words((const uint8_t *)buf, 40, &w) == 0 && !w.text);
    uint32_t seed = 4;                                                  /* damaged: nothing, or whole pages of letters, digits and spaces */
    for (int round = 0; round < 20000; round++) {
        const size_t part = round < n ? (size_t)round : (size_t)n;
        uint8_t *copy = (uint8_t *)malloc(part ? part : 1);
        if (!copy) break;
        memcpy(copy, buf, part);
        for (int i = 0; round >= n && i < 1 + round % 4; i++) {
            seed = seed * 1103515245u + 12345u;
            const size_t where = (seed >> 8) % part;
            seed = seed * 1103515245u + 12345u;
            copy[where] = round & 1 ? (uint8_t)(seed >> 16) : (uint8_t)"0123456789<>[]()/R \\"[(seed >> 16) % 20];
        }
        if (pdfoutline_read_words(copy, part, &w)) {
            int good = w.start[0] == 0 && w.start[w.pages] == strlen(w.text) && w.text[strspn(w.text, "abcdefghijklmnopqrstuvwxyz0123456789 ")] == 0;
            for (int i = 0; good && i < w.pages; i++) good = w.start[i] <= w.start[i + 1];
            CHECK(good);
            pdfoutline_free_words(&w);
        } else CHECK(!w.text && !w.start);
        free(copy);
    }
}

static const pdfoutline_entry TOC[] = { { 0, 0, "Cover" }, { 0, 4, "First" }, { 1, 4, "First, one" }, { 1, 6, "First, two" }, { 0, 9, "Second" }, { 1, 9, "Second, one" } };
static double px, py, pw, ph;

/* Corrections for a text of three pages, put together by hand (the format: src/host/manualtext.c). */
static const char BEHIND[] = "wqr ol the worid abc stealth craft ";
static const uint32_t BEHIND_START[] = { 0, 21, 21, 35 };
static const char TEXT[] = "war of the stand-off world concen-trations 30.5 ab xabcy\naircraft\ncraft stealth\n";
static uint8_t raw[512];
static size_t raw_n;
static struct { uint8_t b[128]; int n; } lists[5];
static void put(int list, int v) { lists[list].b[lists[list].n++] = (uint8_t)v; }
static void put_signed(int list, int v) { v = v < 0 ? -2 * v - 1 : 2 * v; while (v > 127) { put(list, (v & 127) | 128); v >>= 7; } put(list, v); }
static uint32_t key;
static void put_word(const char *t) { while (t[1]) put(1, *t++ ^ manualtext_mask(&key)); put(1, (*t ^ manualtext_mask(&key)) | 128); }
static void put_line(int y, int h, int x) { put_signed(3, y); put(3, h); put_signed(3, x); }
static void put32(uint32_t v) { for (int i = 0; i < 4; i++) raw[raw_n++] = (uint8_t)(v >> 8 * i); }
static void make_corrections(void)
{
    enum { AS_IS = 1, WRITTEN = 13, NOT_NEXT = 0x10, NEW_LINE = 0x20, SPLIT = 0x40 };
    memset(lists, 0, sizeof lists);
    raw_n = 0;
    key = manualtext_sum(BEHIND, 35, MANUALTEXT_KEY);
    put(0, NEW_LINE | 2); put(1, 3 * 1); put(1, 'a'); put_line(20, 18, 200); put(4, 60);                         /* war, of wqr */
    put(0, 2); put(1, 3 * 1); put(1, 'f'); put_signed(4, 8); put(4, 30);                                         /* of, of ol */
    put(0, NEW_LINE | AS_IS); put_line(24, 18, -100); put(4, 50);                                                /* the */
    put(0, WRITTEN); put_word("stand-off"); put_signed(4, 8); put(4, 120);
    put(0, 2); put(1, 3 * 3); put(1, 'l'); put_signed(4, 8); put(4, 80);                                         /* world, of worid */
    put(0, WRITTEN | SPLIT); put_word("concen-trations"); put(1, 7); put_signed(4, 8); put(4, 100); put_line(24, 18, 0); put(4, 90);
    put(0, WRITTEN); put_word("30.5"); put_signed(4, 8); put(4, 40);
    put(0, 2); put(1, 3 * 2 + 2); put_signed(4, -4); put(4, 20);                                                 /* ab, of abc */
    put(0, NOT_NEXT | 3); put_signed(2, -1); put(1, 1); put(1, 'x'); put(1, 3 * 3 + 1); put(1, 'y'); put_signed(4, 8); put(4, 60);      /* xabcy, of abc */
    put(0, 0);
    put(0, NEW_LINE | WRITTEN); put_word("aircraft"); put_line(600, 18, 700); put(4, 100); put(0, 0);
    put(0, NEW_LINE | NOT_NEXT | AS_IS); put_signed(2, 1); put_line(500, 18, 600); put(4, 70);
    put(0, NOT_NEXT | AS_IS); put_signed(2, -2); put_signed(4, 8); put(4, 90); put(0, 0);
    memcpy(raw, "MTX1", 4); raw_n = 4;
    put32(3); put32(manualtext_sum(BEHIND, 35, MANUALTEXT_CHECK)); put32(13); put32((uint32_t)strlen(TEXT));
    for (int i = 0; i < 5; i++) put32((uint32_t)lists[i].n);
    for (int i = 0; i < 5; i++) { memcpy(raw + raw_n, lists[i].b, (size_t)lists[i].n); raw_n += (size_t)lists[i].n; }
}

static int found(const manualtext *t, const char *typed, const char *text_there)      /* how many places; -1 when the first one's text is another */
{
    manualtext_hit *h;
    const int n = manualtext_find(t, typed, &h);
    const int right = !n || (h[0].to - h[0].from == strlen(text_there) && !memcmp(t->text + h[0].from, text_there, strlen(text_there)));
    for (int i = 0; i < n; i++) CHECK(h[i].from < h[i].to && h[i].to <= t->length && (!i || h[i].from > h[i - 1].from));
    free(h);
    return right ? n : -1;
}

static void test_text(void)
{
    manualtext t;
    make_corrections();
    CHECK(manualtext_build(BEHIND, BEHIND_START, 3, raw, raw_n, &t) == 1);
    if (!t.text) return;
    CHECK(!strcmp(t.text, TEXT) && t.length == strlen(TEXT) && t.pieces == 13 && t.pages == 3);
    CHECK(t.page[0] == 0 && t.page[1] == 11 - 1 && t.page[2] == 11 && t.page[3] == 13);
    CHECK(t.piece[0].x0 == 200 && t.piece[0].x1 == 260 && t.piece[0].y0 == 20 && t.piece[0].y1 == 38);
    CHECK(t.piece[1].x0 == 268 && t.piece[2].x0 == 100 && t.piece[2].y0 == 44 && t.piece[6].x0 == 100 && t.piece[6].y0 == 68 && t.piece[8].x0 == 234);
    CHECK(t.piece[10].x0 == 700 && t.piece[10].y0 == 600 && t.piece[12].x0 == 678 && t.piece[12].x1 == 768);
    CHECK(manualtext_page_of(&t, 0) == 0 && manualtext_page_of(&t, 56) == 0 && manualtext_page_of(&t, 57) == 1 && manualtext_page_of(&t, 66) == 2 && manualtext_page_of(&t, t.length - 1) == 2);

    char q[64];
    manualtext_query("  \"Don't\"  LOOK / at: 1,000.5 or -- 3.  ", q, sizeof q);
    CHECK(!strcmp(q, "dont look-at-1000.5 or-3 "));
    CHECK(manualtext_query("..--  //", q, sizeof q) == 0 && manualtext_query("abcdef", q, 4) == 3 && !strcmp(q, "abc"));

    CHECK(found(&t, "war", "war") == 1 && found(&t, "War of THE", "war of the") == 1 && found(&t, "wa", "wa") == 1);
    CHECK(found(&t, "standoff", "stand-off") == 1 && found(&t, "stand off", "stand-off") == 1 && found(&t, "stand-off", "stand-off") == 1 && found(&t, "st and", "stand") == 1);
    CHECK(found(&t, "stand- off", "stand-off") == 1 && found(&t, "off", "off") == 1 && found(&t, "off world", "off world") == 1);
    CHECK(found(&t, "concentrations", "concen-trations") == 1 && found(&t, "trations", "trations") == 1);
    CHECK(found(&t, "craft", "craft") == 1 && found(&t, "raft", "raft") == 2 && found(&t, "air craft", "aircraft") == 1);           /* aircraft holds craft, but does not begin with it */
    CHECK(found(&t, "a", "ab") == -1 && found(&t, "a", "a") == 2 && found(&t, "ab ", "ab") == 1 && found(&t, "craf ", "") == 0);
    CHECK(found(&t, "30.5", "30.5") == 1 && found(&t, "305", "") == 0 && found(&t, "30.", "30") == 1 && found(&t, "5", "5") == 1);
    CHECK(found(&t, "xabcy aircraft", "") == 0 && found(&t, "xabcy ", "xabcy") == 1 && found(&t, "stealth ", "stealth") == 1);        /* a page's end */
    CHECK(found(&t, "", "") == 0 && found(&t, "  ", "") == 0 && found(&t, "?", "") == 0 && found(&t, "zebra", "") == 0);

    manualtext_hit *h;
    manualtext_box b[4];
    CHECK(manualtext_find(&t, "of the stand", &h) == 1 && manualtext_boxes(&t, h[0], b, 4) == 2);                    /* two lines; the words of one in one box */
    CHECK(b[0].x0 == 134 && b[0].x1 == 149 && b[0].y0 == 10 && b[0].y1 == 19 && b[1].x0 == 50 && b[1].x1 == 139 && manualtext_boxes(&t, h[0], b, 1) == 1);
    free(h);
    CHECK(manualtext_find(&t, "concentra", &h) == 1 && manualtext_boxes(&t, h[0], b, 4) == 2 && b[1].x0 == 50 && b[1].y0 == 34);
    free(h);
    CHECK(manualtext_find(&t, "concen", &h) == 1 && manualtext_boxes(&t, h[0], b, 4) == 1);
    free(h);
    manualtext_free(&t);
    CHECK(manualtext_find(&t, "war", &h) == 0 && !h);

    /* another text, or damaged corrections: refused, or something whole; both copies end at their block's end */
    char other[36];
    memcpy(other, BEHIND, 36);
    other[3] = 'x';
    CHECK(manualtext_build(other, BEHIND_START, 3, raw, raw_n, &t) == 0 && !t.text);
    CHECK(manualtext_build(BEHIND, BEHIND_START, 2, raw, raw_n, &t) == 0);
    uint32_t seed = 99;
    int refused = 0;
    for (int round = 0; round < 60000; round++) {
        const size_t n = round < (int)raw_n ? (size_t)round : raw_n;
        uint8_t *copy = (uint8_t *)malloc(n ? n : 1);
        if (!copy) break;
        memcpy(copy, raw, n);
        for (int k = 0; round >= (int)raw_n && k < 1 + round % 3; k++) {
            seed = seed * 1103515245u + 12345u;
            const size_t where = 12 + (seed >> 8) % (n - 12);
            seed = seed * 1103515245u + 12345u;
            copy[where] = round & 1 ? (uint8_t)(seed >> 16) : (uint8_t)(copy[where] ^ 1 << (seed >> 16) % 8);
        }
        if (manualtext_build(BEHIND, BEHIND_START, 3, copy, n, &t)) {
            int good = t.pages == 3 && t.page[0] == 0 && t.page[3] == t.pieces && t.text[t.length] == 0;
            for (uint32_t k = 0; good && k < t.pieces; k++) good = t.piece[k].at < t.piece[k + 1].at && t.piece[k].x0 <= t.piece[k].x1 && t.piece[k].y0 <= t.piece[k].y1;
            CHECK(good);
            CHECK(manualtext_find(&t, "a", &h) >= 0);
            free(h);
        } else {
            refused++;
            CHECK(!t.text && !t.page && !t.piece);
        }
        manualtext_free(&t);
        free(copy);
    }
    CHECK(refused > (int)raw_n && refused < 60000);
}
static void place(manual_state *s) { manual_place(s, 1600, 900, 600, 540, &px, &py, &pw, &ph); }

static void test_pages(void)
{
    manual_state s;
    memset(&s, 0, sizeof s);
    manual_opened(&s);
    CHECK(manual_section(&s) == -1);
    CHECK(manual_press(&s, MANUAL_DOWN, 0) == 0 && s.page == 0);        /* not read yet */
    CHECK(manual_press(&s, MANUAL_ESC, 0) == 1);
    manual_loaded(&s, 12, TOC, 6, NULL);
    place(&s);
    CHECK(fabs(ph - 900) < 1e-6 && fabs(pw - 1000) < 1e-6 && fabs(px - 300) < 1e-6 && fabs(py) < 1e-6);      /* whole, in the middle */

    /* whole pages: every arrow turns them, held keys too, and both ends hold */
    manual_press(&s, MANUAL_UP, 0); CHECK(s.page == 0);
    manual_press(&s, MANUAL_DOWN, 0); CHECK(s.page == 1);
    manual_press(&s, MANUAL_RIGHT, 1); CHECK(s.page == 2);
    manual_press(&s, MANUAL_LEFT, 0); CHECK(s.page == 1);
    manual_press(&s, MANUAL_PAGEDOWN, 0); CHECK(s.page == 2);
    manual_press(&s, MANUAL_PAGEUP, 0); CHECK(s.page == 1);
    manual_press(&s, MANUAL_END, 0); CHECK(s.page == 11);
    manual_press(&s, MANUAL_DOWN, 0); CHECK(s.page == 11);
    manual_press(&s, MANUAL_HOME, 0); CHECK(s.page == 0);

    /* zoomed: the middle stays, arrows scroll to the edge, only a fresh press goes on to the next page, and back up arrives at its foot */
    manual_press(&s, MANUAL_ZOOM_OUT, 0); CHECK(s.zoom == 0);
    manual_press(&s, MANUAL_ZOOM_IN, 0); manual_press(&s, MANUAL_ZOOM_IN, 0); manual_press(&s, MANUAL_ZOOM_IN, 0);
    place(&s);
    CHECK(fabs(ph - 1800) < 1e-6 && fabs(py + 450) < 1e-6 && fabs(px + 200) < 1e-6);
    for (int i = 0; i < 40; i++) { manual_press(&s, MANUAL_DOWN, 1); place(&s); CHECK(py <= 0 && py + ph >= 900 - 1e-6); }
    CHECK(s.page == 0 && fabs(py + ph - 900) < 1e-6);
    manual_press(&s, MANUAL_DOWN, 0); place(&s); CHECK(s.page == 1 && py == 0);
    manual_press(&s, MANUAL_UP, 0); place(&s); CHECK(s.page == 0 && fabs(py + ph - 900) < 1e-6);
    for (int i = 0; i < 40; i++) manual_press(&s, MANUAL_RIGHT, 1);
    place(&s); CHECK(s.page == 0 && fabs(px + pw - 1600) < 1e-6);
    manual_press(&s, MANUAL_RIGHT, 0); CHECK(s.page == 1);
    manual_drag(&s, 5000, 5000); place(&s); CHECK(px == 0 && py == 0);
    manual_drag(&s, -10, -20); place(&s); CHECK(fabs(px + 10) < 1e-6 && fabs(py + 20) < 1e-6);
    for (int i = 0; i < 20; i++) manual_press(&s, MANUAL_ZOOM_IN, 0);
    place(&s); CHECK(fabs(ph - 3600) < 1e-6);
    for (int i = 0; i < 20; i++) manual_press(&s, MANUAL_ZOOM_OUT, 0);
    place(&s); CHECK(s.zoom == 0 && fabs(px - 300) < 1e-6 && fabs(py) < 1e-6);

    /* the wheel: a notch turns a whole page, a touchpad's small parts add up, and zoomed it scrolls first */
    manual_press(&s, MANUAL_HOME, 0);
    manual_wheel(&s, -1, 0); CHECK(s.page == 1);
    manual_wheel(&s, 1, 0); CHECK(s.page == 0);
    for (int i = 0; i < 9; i++) manual_wheel(&s, -0.125, 0);
    CHECK(s.page == 1);
    manual_wheel(&s, 1, 1); CHECK(s.zoom == 1 && s.page == 1);
    place(&s); manual_wheel(&s, -1, 0); CHECK(s.page == 1 && s.y > 0);
    for (int i = 0; i < 10 && s.page == 1; i++) manual_wheel(&s, -1, 0);
    CHECK(s.page == 2 && s.y == 0);
    manual_wheel(&s, -1, 1); CHECK(s.zoom == 0);

    /* typing a page number */
    place(&s);
    manual_press(&s, MANUAL_DIGIT0 + 1, 0); manual_press(&s, MANUAL_DIGIT0 + 0, 0); CHECK(s.typed == 10 && s.page == 2);
    manual_press(&s, MANUAL_ENTER, 0); CHECK(s.page == 9 && s.typed == -1 && !s.contents);
    manual_press(&s, MANUAL_DIGIT0 + 9, 0); manual_press(&s, MANUAL_DIGIT0 + 9, 0); manual_press(&s, MANUAL_ENTER, 0); CHECK(s.page == 11);
    manual_press(&s, MANUAL_DIGIT0 + 0, 0); manual_press(&s, MANUAL_ENTER, 0); CHECK(s.page == 0);
    manual_press(&s, MANUAL_DIGIT0 + 5, 0); manual_press(&s, MANUAL_BACKSPACE, 0); CHECK(s.typed == -1);
    manual_press(&s, MANUAL_DIGIT0 + 5, 0); CHECK(manual_press(&s, MANUAL_ESC, 0) == 0 && s.typed == -1 && s.page == 0);
    for (int i = 0; i < 30; i++) manual_press(&s, MANUAL_DIGIT0 + 9, 0);
    CHECK(s.typed > 0 && s.typed < 10000);
    manual_press(&s, MANUAL_ESC, 0);

    /* another file with fewer pages: from its start; the same one again: where it was */
    manual_press(&s, MANUAL_END, 0);
    manual_opened(&s); manual_loaded(&s, 12, TOC, 6, NULL); CHECK(s.page == 11);
    manual_opened(&s); manual_loaded(&s, 3, NULL, 0, NULL); CHECK(s.page == 0);
    manual_press(&s, MANUAL_ENTER, 0); CHECK(!s.contents);              /* no contents to show */
}

static void test_contents(void)
{
    manual_state s;
    memset(&s, 0, sizeof s);
    manual_opened(&s);
    manual_loaded(&s, 12, TOC, 6, NULL);
    place(&s);
    static const int section[12] = { 0, 0, 0, 0, 1, 2, 3, 3, 3, 4, 5, 5 };
    for (s.page = 0; s.page < 12; s.page++) CHECK(manual_section(&s) == section[s.page]);
    s.page = 7;
    manual_press(&s, MANUAL_ENTER, 0); CHECK(s.contents && s.cursor == 3 && s.top == 0);
    CHECK(manual_press(&s, MANUAL_ESC, 0) == 0 && !s.contents && s.page == 7);
    manual_press(&s, MANUAL_ENTER, 0);
    manual_press(&s, MANUAL_LEFT, 0); CHECK(s.cursor == 1);
    manual_press(&s, MANUAL_RIGHT, 0); CHECK(s.cursor == 4);
    manual_press(&s, MANUAL_RIGHT, 0); CHECK(s.cursor == 4);
    manual_press(&s, MANUAL_DOWN, 0); manual_press(&s, MANUAL_DOWN, 1); CHECK(s.cursor == 5);      /* held: stops at the end */
    manual_press(&s, MANUAL_DOWN, 0); CHECK(s.cursor == 0);
    manual_press(&s, MANUAL_UP, 0); CHECK(s.cursor == 5);
    manual_press(&s, MANUAL_PAGEUP, 0); CHECK(s.cursor == 0);
    manual_press(&s, MANUAL_LEFT, 0); CHECK(s.cursor == 0);
    manual_press(&s, MANUAL_END, 0); manual_press(&s, MANUAL_ENTER, 0); CHECK(!s.contents && s.page == 9 && s.y == 0);

    /* the mouse marks and opens a line; beside the list and under its last line nothing happens */
    manual_press(&s, MANUAL_ENTER, 0);
    int marked[6] = { 0 };
    for (int y = 0; y < MANUAL_H; y++) { s.cursor = -1; manual_point(&s, 300, y, 0); if (s.cursor >= 0) marked[s.cursor]++; }
    for (int i = 0; i < 6; i++) CHECK(marked[i] == 16);
    s.cursor = 2;
    manual_point(&s, 5, 100, 1); CHECK(s.contents && s.cursor == 2);
    for (int y = 0; y < MANUAL_H && s.contents; y++) { manual_point(&s, 300, y, 0); if (s.cursor == 3) manual_point(&s, 300, y, 1); }
    CHECK(!s.contents && s.page == 6);

    /* a long list scrolls with its marked line in view */
    static pdfoutline_entry many[200];
    for (int i = 0; i < 200; i++) { many[i].level = i % 5 != 0; many[i].page = i; snprintf(many[i].title, sizeof many[i].title, "Entry %d", i); }
    manual_loaded(&s, 200, many, 200, NULL);
    s.page = 199;
    manual_press(&s, MANUAL_ENTER, 0); CHECK(s.cursor == 199 && s.top == 200 - MANUAL_CONTENTS_LINES);
    static const int keys[] = { MANUAL_UP, MANUAL_PAGEUP, MANUAL_LEFT, MANUAL_DOWN, MANUAL_PAGEDOWN, MANUAL_RIGHT, MANUAL_HOME, MANUAL_END };
    uint32_t seed = 7;
    for (int i = 0; i < 5000; i++) {
        seed = seed * 1103515245u + 12345u;
        if ((seed >> 16) % 9 == 8) manual_wheel(&s, (seed >> 20) & 1 ? 1 : -1, 0); else manual_press(&s, keys[(seed >> 16) % 9], 0);
        CHECK(s.contents && s.cursor >= 0 && s.cursor < 200 && s.top >= 0 && s.top <= 200 - MANUAL_CONTENTS_LINES && s.cursor >= s.top && s.cursor < s.top + MANUAL_CONTENTS_LINES);
    }
}

static void type(manual_state *s, const char *t) { while (*t) manual_type(s, *t++); }

static void test_search(void)
{
    manual_state s;
    manualtext t;
    int first;
    make_corrections();
    if (!manualtext_build(BEHIND, BEHIND_START, 3, raw, raw_n, &t)) { CHECK(0); return; }
    memset(&s, 0, sizeof s);
    manual_opened(&s);
    type(&s, "w"); manual_press(&s, MANUAL_FIND, 0); manual_press(&s, MANUAL_NEXT, 0); CHECK(!s.searching);              /* not read yet */
    manual_loaded(&s, 3, TOC, 3, &t);
    manual_place(&s, 1600, 900, 600, 540, &px, &py, &pw, &ph);

    /* a letter opens it, and each one looks again from the page where it began */
    type(&s, " "); CHECK(!s.searching);
    type(&s, "5-"); CHECK(!s.searching);
    s.page = 1;
    type(&s, "a"); CHECK(s.searching == 1 && s.nhits == 2 && s.hit == 1 && s.page == 1 && manual_marks(&s, &first) == 1 && first == 1);
    type(&s, "b"); CHECK(s.nhits == 1 && s.page == 0 && manual_marks(&s, &first) == 1 && first == 0);
    /* A hit near the top stays visible when zooming after the first frame. Scrolling gives control back to the reader. */
    place(&s);
    manual_press(&s, MANUAL_ZOOM_IN, 0); place(&s);
    manual_wheel(&s, 1, 1); place(&s);
    CHECK(s.zoom == 2 && py + 34.0 / 540 * ph >= 0 && py + 43.0 / 540 * ph <= 900);
    manual_wheel(&s, -1, 0); place(&s);
    CHECK(py < 0);
    manual_press(&s, MANUAL_ZOOM_OUT, 0); place(&s);
    manual_press(&s, MANUAL_ZOOM_OUT, 0); place(&s);
    type(&s, "z"); CHECK(s.nhits == 0 && s.page == 0 && manual_marks(&s, &first) == 0);
    manual_press(&s, MANUAL_NEXT, 0); CHECK(s.page == 0);
    manual_press(&s, MANUAL_BACKSPACE, 0); manual_press(&s, MANUAL_BACKSPACE, 0); CHECK(!strcmp(s.query, "a") && s.page == 1);
    manual_press(&s, MANUAL_BACKSPACE, 0); CHECK(s.searching == 1 && !s.query[0] && !s.nhits);
    manual_press(&s, MANUAL_BACKSPACE, 0); CHECK(!s.searching);

    /* on and back, round both ends; from the page shown after the reader turned pages */
    s.page = 0;
    type(&s, "raf"); CHECK(s.nhits == 2 && s.page == 1);
    manual_press(&s, MANUAL_DOWN, 0); CHECK(s.page == 2 && s.hit == 1);
    manual_press(&s, MANUAL_ENTER, 1); CHECK(s.page == 1 && s.hit == 0);
    manual_press(&s, MANUAL_UP, 0); CHECK(s.page == 2 && s.hit == 1);
    manual_press(&s, MANUAL_PREVIOUS, 0); CHECK(s.page == 1);
    manual_press(&s, MANUAL_HOME, 0); CHECK(s.page == 0 && s.searching == 1 && manual_marks(&s, &first) == 0);
    manual_press(&s, MANUAL_NEXT, 0); CHECK(s.page == 1);
    manual_press(&s, MANUAL_HOME, 0); manual_press(&s, MANUAL_UP, 0); CHECK(s.page == 2);
    manual_press(&s, MANUAL_PAGEUP, 0); manual_press(&s, MANUAL_PAGEUP, 0); CHECK(s.page == 0);
    type(&s, "t"); CHECK(s.page == 1);

    /* Esc ends the search, not the manual; F3 takes it up again; the size changes meanwhile, and the place found comes into view */
    CHECK(manual_press(&s, MANUAL_ESC, 0) == 0 && !s.searching && manual_marks(&s, &first) == 0);
    manual_press(&s, MANUAL_NEXT, 0); CHECK(s.searching == 1 && s.page == 2 && !strcmp(s.query, "raft"));
    for (int i = 0; i < 6; i++) manual_press(&s, MANUAL_ZOOM_IN, 0);
    manual_press(&s, MANUAL_NEXT, 0);                                   /* aircraft: 350 to 400 of 600 points across, 300 to 309 of 540 down */
    manual_place(&s, 1600, 900, 600, 540, &px, &py, &pw, &ph);
    CHECK(s.page == 1 && fabs(ph - 3600) < 1e-6 && fabs(px + 375.0 / 600 * pw - 800) < 1e-6 && fabs(py + 304.5 / 540 * ph - 450) < 1e-6);
    manual_drag(&s, 50, 0);
    const double x = px;
    manual_place(&s, 1600, 900, 600, 540, &px, &py, &pw, &ph); CHECK(fabs(px - x - 50) < 1e-6);        /* and stays where it is dragged */
    manual_press(&s, MANUAL_ENTER, 0); manual_place(&s, 1600, 900, 600, 540, &px, &py, &pw, &ph);      /* craft: 300 to 335, 250 to 259 */
    CHECK(s.page == 2 && fabs(px + 317.5 / 600 * pw - 800) < 1e-6 && fabs(py + 254.5 / 540 * ph - 450) < 1e-6);

    /* digits, spaces and hyphens belong to it; so does a slash that opens it; no more than fits */
    manual_press(&s, MANUAL_FIND, 0); CHECK(s.searching == 1 && !s.query[0]);
    type(&s, "3"); manual_press(&s, MANUAL_DIGIT0, 0); type(&s, ".5 -"); CHECK(!strcmp(s.query, "30.5 -") && s.typed == -1);
    manual_press(&s, MANUAL_ESC, 0);
    type(&s, "/"); CHECK(s.searching == 1 && !s.query[0]);
    for (int i = 0; i < 100; i++) type(&s, "x");
    CHECK(strlen(s.query) == MANUAL_QUERY - 1);
    manual_press(&s, MANUAL_ESC, 0);
    manual_press(&s, MANUAL_ENTER, 0); CHECK(s.contents);
    type(&s, "w"); CHECK(!s.contents && s.searching == 1);              /* from the contents list too */
    manual_press(&s, MANUAL_ESC, 0);
    CHECK(manual_press(&s, MANUAL_ESC, 0) == 1);

    /* a file whose words are not known says so until the next key */
    manual_loaded(&s, 3, TOC, 3, NULL);
    type(&s, "w"); CHECK(s.searching == -1 && !s.nhits);
    CHECK(manual_press(&s, MANUAL_ESC, 0) == 0 && !s.searching);
    manual_press(&s, MANUAL_FIND, 0); CHECK(s.searching == -1);
    s.page = 0;
    manual_press(&s, MANUAL_PAGEDOWN, 0); CHECK(!s.searching && s.page == 1);
    manual_opened(&s);
    CHECK(!s.hits && !s.text);
    manualtext_free(&t);
}

/* Every text stays inside: the longest titles, the largest numbers, every state. Drawing beyond the layer would hit the guard rows. */
static void test_render(void)
{
    enum { GUARD = 64 * MANUAL_W };
    uint32_t *all = (uint32_t *)malloc((MANUAL_W * MANUAL_H + 2 * GUARD) * sizeof *all);
    if (!all) return;
    uint32_t *layer = all + GUARD;
    static pdfoutline_entry longest[30];
    for (int i = 0; i < 30; i++) { longest[i].level = i % 8; longest[i].page = 9000 + i; memset(longest[i].title, 'W', sizeof longest[i].title - 1); }
    manual_state s;
    memset(&s, 0, sizeof s);
    manual_opened(&s);
    manualtext t;
    make_corrections();
    CHECK(manualtext_build(BEHIND, BEHIND_START, 3, raw, raw_n, &t));
    for (int state = 0; state < 11; state++) {
        if (state == 1) { manual_loaded(&s, 9999, longest, 30, NULL); s.page = 9998; }
        if (state == 2) manual_press(&s, MANUAL_ENTER, 0);
        if (state == 3) { manual_press(&s, MANUAL_ESC, 0); for (int k = 0; k < 4; k++) manual_press(&s, MANUAL_DIGIT0 + 9, 0); }
        if (state == 4) manual_press(&s, MANUAL_ESC, 0);
        if (state == 5) { manual_loaded(&s, 9999, NULL, 0, NULL); s.page = 9998; }
        if (state == 6) type(&s, "w");
        if (state == 7) { manual_loaded(&s, 3, TOC, 3, &t); type(&s, "w"); s.nhits = 88888; s.hit = 12; }
        if (state == 8) { s.nhits = 1; s.hit = 0; for (int k = 0; k < 60; k++) type(&s, "w"); }
        if (state == 9) { for (int k = 0; k < 60; k++) manual_press(&s, MANUAL_BACKSPACE, 0); type(&s, "a"); s.nhits = 88888; memset(s.query, 'w', MANUAL_QUERY - 1); s.query[MANUAL_QUERY - 1] = 0; s.hit = 0; }
        if (state == 10) { s.nhits = 1; manual_opened(&s); manual_loaded(&s, 3, TOC, 3, &t); manual_press(&s, MANUAL_FIND, 0); }
        for (int i = 0; i < MANUAL_W * MANUAL_H + 2 * GUARD; i++) all[i] = i < GUARD || i >= GUARD + MANUAL_W * MANUAL_H ? 0xDEADBEEFu : 0;
        manual_render(&s, state == 0 || state == 4 ? "A message of some length, which has to be wrapped inside its box and may run over two or three lines of it." : NULL, layer);
        int guard = 1, footer = 0, over = 0;
        for (int i = 0; i < GUARD; i++) guard &= all[i] == 0xDEADBEEFu && all[GUARD + MANUAL_W * MANUAL_H + i] == 0xDEADBEEFu;
        CHECK(guard);
        for (int y = MANUAL_BOTTOM + 2; y < MANUAL_H - 2; y++) {
            footer += layer[y * MANUAL_W + 320] != 0;
            for (int x = 0; x < 12; x++) over += layer[y * MANUAL_W + x] != 0xFF101820u || layer[y * MANUAL_W + MANUAL_W - 1 - x] != 0xFF101820u;     /* the margins stay clear of text */
        }
        CHECK(footer == MANUAL_H - 4 - MANUAL_BOTTOM && !over);
        for (int y = 0; y < MANUAL_TOP; y++) for (int x = 0; x < MANUAL_W; x++) over += layer[y * MANUAL_W + x] != 0;       /* the tabs' place */
        CHECK(!over);
        if (state == 2) {                                              /* the list's frame is whole: no title ran over its right edge or past its last line */
            int frame = 0;
            for (int y = 60; y < 340; y++) for (int x = 598; x < 600; x++) frame += layer[y * MANUAL_W + x] != 0xFFA0A0A0u;
            CHECK(!frame);
            for (int y = 60; y < 340; y++) for (int x = 600; x < MANUAL_W; x++) frame += layer[y * MANUAL_W + x] != 0;
            CHECK(!frame);
        }
    }
    manual_opened(&s);
    manualtext_free(&t);
    free(all);
}

static void test_notes(void)
{
    enum { GUARD = 64 * MANUAL_W };
    uint32_t *all = (uint32_t *)malloc((MANUAL_W * MANUAL_H + 2 * GUARD) * sizeof *all);
    if (!all) return;
    uint32_t *layer = all + GUARD;
    manual_state s;
    manualtext t;
    make_corrections();
    CHECK(manualtext_build(BEHIND, BEHIND_START, 3, raw, raw_n, &t));
    memset(&s, 0, sizeof s);
    manual_opened(&s);

    /* unknown PDFs and other page counts never show game errata */
    manual_loaded(&s, 184, TOC, 6, NULL);
    s.page = 23;
    CHECK(!manual_note(&s));
    manual_press(&s, MANUAL_NOTE, 0);
    CHECK(!s.note);
    manual_loaded(&s, 3, TOC, 3, &t);
    CHECK(!manual_note(&s));

    /* the 184-page game manual: F1 and the footer cue open and close the note; Esc and turning pages close it */
    manual_loaded(&s, 184, TOC, 6, &t);
    s.page = 0;
    CHECK(!manual_note(&s));
    manual_press(&s, MANUAL_NOTE, 0);
    CHECK(!s.note);
    s.page = 23;                                                        /* PDF 24: Gear is 6, not 8 */
    CHECK(manual_note(&s) && strstr(manual_note(&s), "6") != NULL);
    manual_press(&s, MANUAL_NOTE, 0);
    CHECK(s.note);
    CHECK(manual_press(&s, MANUAL_ESC, 0) == 0 && !s.note);             /* closes the note, not the manual */
    CHECK(manual_point(&s, 290, MANUAL_BOTTOM + 8, 1) == 1 && s.note);  /* clicking F1: note in the footer opens it */
    CHECK(manual_point(&s, 100, 100, 1) == 1 && !s.note);               /* clicking anywhere dismisses it */
    manual_press(&s, MANUAL_NOTE, 0);
    CHECK(s.note);
    manual_press(&s, MANUAL_PAGEDOWN, 0);                               /* turning to PDF 25 closes the previous page's note */
    CHECK(s.page == 24 && !s.note && manual_note(&s) != NULL);

    /* every errata page renders cleanly inside the text layer and margins, closed and open */
    int count = 0;
    for (int p = 0; p < 184; p++) {
        s.page = p;
        s.note = 0;
        if (!manual_note(&s)) continue;
        count++;
        for (int open = 0; open <= 1; open++) {
            s.note = open;
            for (int i = 0; i < MANUAL_W * MANUAL_H + 2 * GUARD; i++) all[i] = i < GUARD || i >= GUARD + MANUAL_W * MANUAL_H ? 0xDEADBEEFu : 0;
            manual_render(&s, NULL, layer);
            int guard = 1, over = 0;
            for (int i = 0; i < GUARD; i++) guard &= all[i] == 0xDEADBEEFu && all[GUARD + MANUAL_W * MANUAL_H + i] == 0xDEADBEEFu;
            for (int y = MANUAL_BOTTOM + 2; y < MANUAL_H - 2; y++)
                for (int x = 0; x < 12; x++) over += layer[y * MANUAL_W + x] != 0xFF101820u || layer[y * MANUAL_W + MANUAL_W - 1 - x] != 0xFF101820u;
            for (int y = 0; y < MANUAL_TOP; y++) for (int x = 0; x < MANUAL_W; x++) over += layer[y * MANUAL_W + x] != 0;
            CHECK(guard && !over);
        }
    }
    CHECK(count >= 50);
    manual_opened(&s);
    manualtext_free(&t);
    free(all);
}

/* The player's own Manual.pdf, for tools/manual_text.py and by hand: --words, the text behind its pages; --text, the corrected words and their
 * places; --find, where something stands; --every, all one-, two- and three-word queries on each page. */
static int with_file(const char *mode, const char *path, const char *typed)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 1;
    fseek(f, 0, SEEK_END);
    const size_t n = (size_t)ftell(f);
    rewind(f);
    uint8_t *data = (uint8_t *)malloc(n + 1);
    const int read = data && fread(data, 1, n, f) == n;
    fclose(f);
    pdfoutline_words w;
    manualtext t;
    manualtext_hit *hits = NULL;
    int ok = read;
    if (ok && !strcmp(mode, "--words")) {
        if ((ok = pdfoutline_read_words(data, n, &w)) != 0) {
            for (int i = 0; i < w.pages; i++) printf("%.*s\n", (int)(w.start[i + 1] - w.start[i]), w.text + w.start[i]);
            pdfoutline_free_words(&w);
        }
    } else if (ok && (ok = manualtext_open(data, n, &t)) != 0) {
        const int every = !strcmp(mode, "--every");
        int looked = 0, missed = 0;
        clock_t longest = 0;
        for (uint32_t k = 0, end = 0; every && k < t.pieces; k++) {
            const uint32_t from = t.piece[k].at;
            if (from < end) continue;                                   /* the second part of a split word */
            for (end = from; t.text[end] != ' ' && t.text[end] != '\n'; ) end++;
            end++;
            uint32_t to = from;
            for (int words = 1; words <= 3 && (to == from || t.text[to - 1] == ' '); words++) {
                char want[256];                                            /* up to three words of 64 letters plus spaces */
                while (t.text[to] != ' ' && t.text[to] != '\n') to++;
                to++;
                if (to - from >= sizeof want) { missed++; break; }
                snprintf(want, sizeof want, "%.*s ", (int)(to - from) - 1, t.text + from);
                const clock_t began = clock();
                const int places = manualtext_find(&t, want, &hits);
                if (clock() - began > longest) longest = clock() - began;
                int there = 0;
                for (int i = 0; i < places; i++) there |= hits[i].from == from && hits[i].to == to - 1;
                free(hits);
                looked++;
                if (!there && ++missed <= 10) printf("page %d: %s\n", manualtext_page_of(&t, from) + 1, want);
            }
        }
        if (every) {
            printf("%d looked for, %d not found where they stand, %ld ms at most\n", looked, missed, (long)(longest * 1000 / CLOCKS_PER_SEC));
            ok = looked > 0 && !missed;
        }
        for (int p = 0; !typed && !every && p < t.pages; p++) {
            for (uint32_t k = t.page[p]; k < t.page[p + 1]; k++) {
                const manualtext_piece *v = &t.piece[k];
                const uint32_t space = v[1].at > v->at && (t.text[v[1].at - 1] == ' ' || t.text[v[1].at - 1] == '\n');
                printf("%d %.*s %u %u %u %u\n", p + 1, (int)(v[1].at - v->at - space), t.text + v->at, v->x0, v->y0, v->x1, v->y1);
            }
        }
        const int count = typed ? manualtext_find(&t, typed, &hits) : 0;
        for (int i = 0; i < count; i++) {
            manualtext_box b[8];
            const int boxes = manualtext_boxes(&t, hits[i], b, 8);
            const uint32_t from = hits[i].from < 30 ? 0 : hits[i].from - 30;
            printf("page %d, %d box%s, %.0f %.0f: ", manualtext_page_of(&t, hits[i].from) + 1, boxes, boxes == 1 ? "" : "es", b[0].x0, b[0].y0);
            for (uint32_t c = from; c < hits[i].to + 30 && c < t.length; c++) {
                if (c == hits[i].from) putchar('[');
                putchar(t.text[c] == '\n' ? '|' : t.text[c]);
                if (c + 1 == hits[i].to) putchar(']');
            }
            putchar('\n');
        }
        if (typed) { printf("%d places\n", count); free(hits); }
        manualtext_free(&t);
    }
    free(data);
    if (!ok) fprintf(stderr, "%s failed for %s\n", mode, path);
    return !ok;
}

int main(int argc, char **argv)
{
    if (argc >= 3) return with_file(argv[1], argv[2], argc > 3 ? argv[3] : NULL);
    test_outline();
    test_inflate();
    test_words();
    test_text();
    test_pages();
    test_contents();
    test_search();
    test_render();
    test_notes();
    if (failures) { fprintf(stderr, "%d failures\n", failures); return 1; }
    puts("ok");
    return 0;
}
