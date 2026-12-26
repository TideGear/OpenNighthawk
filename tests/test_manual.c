/* test_manual.c - the Manual tab without its window: reading a PDF's bookmarks (src/host/pdfoutline.c), and turning, scrolling, zooming, the
 * contents list and typed page numbers (src/host/manual.c). The PDF is made here; nothing of the game's own manual is in this file. */
#include "manual.h"
#include "pdfoutline.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static const pdfoutline_entry TOC[] = { { 0, 0, "Cover" }, { 0, 4, "First" }, { 1, 4, "First, one" }, { 1, 6, "First, two" }, { 0, 9, "Second" }, { 1, 9, "Second, one" } };
static double px, py, pw, ph;
static void place(manual_state *s) { manual_place(s, 1600, 900, 600, 540, &px, &py, &pw, &ph); }

static void test_pages(void)
{
    manual_state s;
    memset(&s, 0, sizeof s);
    manual_opened(&s);
    CHECK(manual_section(&s) == -1);
    CHECK(manual_press(&s, MANUAL_DOWN, 0) == 0 && s.page == 0);        /* not read yet */
    CHECK(manual_press(&s, MANUAL_ESC, 0) == 1);
    manual_loaded(&s, 12, TOC, 6);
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
    manual_opened(&s); manual_loaded(&s, 12, TOC, 6); CHECK(s.page == 11);
    manual_opened(&s); manual_loaded(&s, 3, NULL, 0); CHECK(s.page == 0);
    manual_press(&s, MANUAL_ENTER, 0); CHECK(!s.contents);              /* no contents to show */
}

static void test_contents(void)
{
    manual_state s;
    memset(&s, 0, sizeof s);
    manual_opened(&s);
    manual_loaded(&s, 12, TOC, 6);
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
    manual_loaded(&s, 200, many, 200);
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
    for (int state = 0; state < 6; state++) {
        if (state == 1) { manual_loaded(&s, 9999, longest, 30); s.page = 9998; }
        if (state == 2) manual_press(&s, MANUAL_ENTER, 0);
        if (state == 3) { manual_press(&s, MANUAL_ESC, 0); for (int k = 0; k < 4; k++) manual_press(&s, MANUAL_DIGIT0 + 9, 0); }
        if (state == 4) manual_press(&s, MANUAL_ESC, 0);
        if (state == 5) { manual_loaded(&s, 9999, NULL, 0); s.page = 9998; }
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
    free(all);
}

int main(void)
{
    test_outline();
    test_pages();
    test_contents();
    test_render();
    if (failures) { fprintf(stderr, "%d failures\n", failures); return 1; }
    puts("ok");
    return 0;
}
