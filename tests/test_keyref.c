/* test_keyref.c - the on-screen key reference: every line fits its panel, pages are filled and draw in bounds. */
#include "keyref.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { printf("line %d: %s\n", __LINE__, #c); return 1; } } while (0)

int main(void)
{
    int total = 0;
    for (int page = 0; page < KEYREF_PAGES; page++) {
        int n;
        const keyref_row *rows = keyref_rows(page, &n);
        CHECK(rows && n >= 10 && n <= 16);                  /* a page fits its panel: 16 rows of 18 pixels */
        for (int i = 0; i < n; i++) {
            CHECK(rows[i].keys && rows[i].keys[0]);
            CHECK((int)strlen(rows[i].keys) <= (rows[i].what ? KEYREF_KEYS_CHARS : 40));
            if (rows[i].what) CHECK((int)strlen(rows[i].what) <= KEYREF_WHAT_CHARS);
        }
        total += n;
    }
    CHECK(total > 50);
    /* the Keys tab remaps: rows with a default game key (not headings, not the program's own page), each with a short key name */
    int remappable = 0;
    for (int page = 0; page < KEYREF_PAGES; page++) {
        int n;
        const keyref_row *rows = keyref_rows(page, &n);
        for (int i = 0; i < n; i++) {
            const char *d = keyref_row_default(&rows[i]);
            if (!rows[i].what) CHECK(!d);
            if (d) { CHECK(d[0] && strlen(d) <= 12 && page < KEYREF_PAGES - 1); remappable++; }
        }
    }
    CHECK(remappable >= 27);
    {   /* tracking camera: M looks left, < (comma) looks right, and all four directions and the zoom remap */
        int n;
        const keyref_row *p3 = keyref_rows(3, &n);
        CHECK(n >= 7 && p3[1].what && !strcmp(p3[1].what, "Cam ahead") && !strcmp(keyref_row_default(&p3[1]), "/"));
        CHECK(p3[2].what && !strcmp(p3[2].what, "Cam rear") && !strcmp(keyref_row_default(&p3[2]), "."));
        CHECK(p3[3].what && !strcmp(p3[3].what, "Cam left") && p3[3].keys[0] == 'M' && !strcmp(keyref_row_default(&p3[3]), "M"));
        CHECK(p3[4].what && !strcmp(p3[4].what, "Cam right") && p3[4].keys[0] == '<' && !strcmp(keyref_row_default(&p3[4]), ","));
        CHECK(p3[5].what && !strcmp(p3[5].what, "Cam zoom in") && !strcmp(p3[5].keys, "]") && !strcmp(keyref_row_default(&p3[5]), "]"));
        CHECK(p3[6].what && !strcmp(p3[6].what, "Cam zoom out") && !strcmp(p3[6].keys, "[") && !strcmp(keyref_row_default(&p3[6]), "["));
    }
    /* the manual's keys that matter most are all present */
    const char *must[] = { "Shift F10", "F2", "F7", "space bar", "Backspace", "Shift F8", "Ctrl+Alt+S", "Ctrl+Alt+K", "Ctrl+Alt+P", NULL };
    for (int k = 0; must[k]; k++) {
        int found = 0;
        for (int page = 0; page < KEYREF_PAGES; page++) {
            int n;
            const keyref_row *rows = keyref_rows(page, &n);
            for (int i = 0; i < n; i++)
                if (rows[i].what && !strncmp(rows[i].keys, must[k], strlen(must[k]))) found = 1;
        }
        CHECK(found);
    }
    CHECK(strlen(keyref_tabs_hint(0)) <= KEYREF_HINT_CHARS && strlen(keyref_tabs_hint(1)) <= KEYREF_HINT_CHARS);   /* the strip's hint fits beside the tabs */
    CHECK(strstr(keyref_tabs_hint(0), "Tab") && strstr(keyref_tabs_hint(1), "LB/RB"));
    enum { W = 640, H = 400 };
    uint32_t *px = (uint32_t *)calloc((size_t)W * H, 4);
    CHECK(px);
    {   /* the cursor, the prompt and a changed (blue) binding draw inside the buffer */
        const char *bound[16] = { 0 }; int changed[16] = { 0 };
        bound[1] = "Q"; changed[1] = 1;
        memset(px, 0, (size_t)W * H * 4);
        keyref_render_bind(1, px, W, H, 1, 0, bound, changed);
        int blue = 0;
        for (int i = 0; i < W * H; i++) blue += px[i] == 0xFF60B0FFu;
        CHECK(blue > 0);
        keyref_render_bind(1, px, W, H, 1, 1, bound, changed);
    }
    for (int pad = 0; pad < 2; pad++) for (int tab = 0; tab < KEYREF_TABS; tab++) {   /* the hint starts right of the last tab's name and its underline */
        memset(px, 0, (size_t)W * H * 4);
        keyref_tabs(tab, pad, px, W, H);
        int first = W;
        for (int y = 6; y < 30; y++) for (int x = 0; x < W; x++) if (px[y * W + x] == 0xFF707070u && x < first) first = x;
        CHECK(first < W && first >= (W - 560) / 2 + 16 + (KEYREF_TABS - 1) * 112 + 100);
    }
    for (int page = 0; page < KEYREF_PAGES; page++) {
        memset(px, 0, (size_t)W * H * 4);
        keyref_render(page, px, W, H);
        int lit = 0, outside = 0;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++)
                if (px[y * W + x]) {
                    lit++;
                    if (x < (W - 560) / 2 || x >= (W + 560) / 2 || y < (H - 372) / 2 || y >= (H + 372) / 2) outside++;
                }
        CHECK(lit > 20000 && !outside);
    }
    free(px);
    for (int page = 0; page < KEYREF_PAGES; page++) {   /* every text fits where it is drawn (as the settings test checks its own) */
        int n, lines = 0;
        const keyref_row *rows = keyref_rows(page, &n);
        CHECK(32 + (n - 1) * 18 + 16 <= 372 - 54);          /* the last row ends above the note */
        for (int i = 0; i < n; i++) {
            if (rows[i].what) { CHECK(strlen(rows[i].what) <= KEYREF_WHAT_CHARS); CHECK(strlen(rows[i].keys) <= 42); }
            else CHECK(strlen(rows[i].keys) <= 66);
        }
        for (const char *t = keyref_note(page); *t; lines++) {   /* the renderer's wrap: up to 66 columns, back to a space */
            int len = (int)strlen(t) > 66 ? 66 : (int)strlen(t);
            if (t[len]) while (len > 0 && t[len] != ' ') len--;
            if (len <= 0) len = 66;
            t += len;
            while (*t == ' ') t++;
        }
        if (lines > 2) printf("page %d note takes %d lines: %s\n", page, lines, keyref_note(page));
        CHECK(lines <= 2);
    }
    puts("key reference passes");
    return 0;
}
