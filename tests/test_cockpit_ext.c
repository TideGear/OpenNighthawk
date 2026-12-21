/* test_cockpit_ext.c - the cockpit's side views on a wide canvas (cockpit_ext.h), with made-up artwork: where each view lies, what is
 * cut off, the ALTITUDE window, what else the game draws, and the rows given for the partial upload. */
#include "cockpit_ext.h"
#include "diagtag.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

enum { N = 2, W = 320 * N, H = 200 * N, LEFTW = 194, REARW = 126 };
static uint8_t core[COCKPIT_VIEWS][64000], src[W * H], tag[W * H];

static uint8_t patch_index(int col) { return (uint8_t)(100 + col % 100); }

static void make_view(int v, int left, int right)
{
    static uint8_t runs[400 * 200 * 2];
    size_t k = 0;
    for (int y = 0; y < 200; y++) {
        for (int x = 0; x < 320; x++) core[v][y * 320 + x] = (uint8_t)(y < 100 ? 0 : 1 + v + (x + y) % 20);
        for (int c = 0; c < left + right; c++) { runs[k++] = 1; runs[k++] = y < 100 ? 0 : patch_index(c); }
    }
    CHECK(cockpit_ext_set(v, core[v], left, right, runs, k));
    CHECK(!cockpit_ext_set(v, core[v], left, right, runs, k - 2));      /* a patch that does not fill the columns is refused */
}

static void show(int v)                                          /* the game's picture of a view: the scene (index 200) under the art */
{
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            const uint8_t c = core[v][y / N * 320 + x / N];
            src[y * W + x] = c ? c : 200; tag[y * W + x] = c ? DT_BLIT_UNHELD : DT_MODEL_SOLID;
        }
}

static void put(int x, int y, int w, int h, uint8_t index, uint8_t t)
{
    for (int b = y * N; b < (y + h) * N; b++)
        for (int a = x * N; a < (x + w) * N; a++) { src[b * W + a] = index; tag[b * W + a] = t; }
}

/* The whole canvas against the rule: art column = (x - x0) / N, opaque art as itself, the rest the scene's. */
static size_t wrong(const cockpit_ext_pic *p, int v, int x0, int left, int cols)
{
    size_t bad = 0;
    for (int y = 0; y < p->h; y++)
        for (int x = 0; x < p->w; x++) {
            const int c = x < x0 ? -1 : (x - x0) / N;
            uint8_t want = 0;
            if (c >= 0 && c < cols && y / N >= 100)
                want = c < left ? patch_index(c) : c < left + 320 ? core[v][y / N * 320 + c - left] : patch_index(c - 320);
            bad += p->src[y * p->w + x] != want || p->tag[y * p->w + x] != (want ? DT_BLIT_UNHELD : DT_SPANPOLY_FINE);
        }
    return bad;
}

int main(void)
{
    cockpit_ext_pic p, q;
    show(COCKPIT_LEFT);
    CHECK(!cockpit_ext_apply(N, src, tag, W + 200, &p));         /* no artwork: the game's own picture */
    make_view(COCKPIT_LEFT, 0, LEFTW);
    make_view(COCKPIT_REAR, REARW, REARW);
    make_view(COCKPIT_RIGHT, LEFTW, 0);

    static const int widths[] = { W + 2, W + 214, W + 388, W + 389, W + 700 };       /* narrower than the art, its width, wider */
    for (unsigned k = 0; k < sizeof widths / sizeof widths[0]; k++) {
        const int tw = widths[k];
        show(COCKPIT_LEFT);
        CHECK(cockpit_ext_apply(N, src, tag, tw, &p) && p.view == COCKPIT_LEFT && p.w == tw && p.h == H);
        CHECK(wrong(&p, COCKPIT_LEFT, 0, 0, 320 + LEFTW) == 0);
        show(COCKPIT_RIGHT);
        CHECK(cockpit_ext_apply(N, src, tag, tw, &p) && p.view == COCKPIT_RIGHT);
        {   /* the right view's columns count from the canvas's right edge; shift so that the rule's division stays on whole columns */
            size_t bad = 0;
            for (int y = 100 * N; y < H; y++)
                for (int x = 0; x < tw; x++) {
                    const int c = (320 + LEFTW) - 1 - (tw - 1 - x) / N;
                    const uint8_t want = c < 0 ? 0 : c < LEFTW ? patch_index(c) : core[COCKPIT_RIGHT][y / N * 320 + c - LEFTW];
                    bad += p.src[y * tw + x] != want;
                }
            CHECK(bad == 0);
        }
        show(COCKPIT_REAR);
        CHECK(cockpit_ext_apply(N, src, tag, tw, &p) && p.view == COCKPIT_REAR);
        {   /* the game's own part stays where the plain wide picture has it */
            size_t bad = 0;
            for (int y = 100 * N; y < H; y++) bad += memcmp(p.src + y * tw + (tw - W) / 2, src + y * W, W) != 0;
            CHECK(bad == 0);
        }
    }
    CHECK(!cockpit_ext_apply(N, src, tag, W, &p));               /* a 4:3 canvas has nothing to extend */

    const int tw = W + 214, xoff = (tw - W) / 2;
    /* the ALTITUDE window moves with the console */
    show(COCKPIT_LEFT);
    CHECK(cockpit_ext_apply(N, src, tag, tw, &p));
    const uint64_t key = p.key;
    put(200, 186, 3, 3, 250, DT_TEXT);
    CHECK(cockpit_ext_apply(N, src, tag, tw, &p));
    CHECK(p.key == key && p.y0 <= 185 * N && p.y1 >= 190 * N && p.y1 <= 191 * N);
    CHECK(p.src[186 * N * tw + 200 * N] == 250 && p.src[(189 * N - 1) * tw + 203 * N - 1] == 250);
    CHECK(p.src[186 * N * tw + 200 * N + xoff] != 250);          /* and is not left behind in the middle */
    CHECK(cockpit_ext_is(p.src, &q) && q.key == p.key && !cockpit_ext_is(src, &q));
    /* a message in the middle stays in the middle, over the art and over the scene, and is gone with the next picture */
    put(100, 90, 60, 20, 251, DT_TEXT);
    CHECK(cockpit_ext_apply(N, src, tag, tw, &p));
    CHECK(p.src[95 * N * tw + 110 * N + xoff] == 251 && p.tag[95 * N * tw + 110 * N + xoff] == DT_TEXT);
    CHECK(p.src[105 * N * tw + 110 * N + xoff] == 251 && p.y0 == 90 * N);
    show(COCKPIT_LEFT);
    CHECK(cockpit_ext_apply(N, src, tag, tw, &p) && p.key == key && wrong(&p, COCKPIT_LEFT, 0, 0, 320 + LEFTW) == 0);
    /* a menu over the console: the window under it does not show the menu's pixels at the console */
    put(150, 170, 120, 30, 252, DT_TEXT);
    CHECK(cockpit_ext_apply(N, src, tag, tw, &p));
    CHECK(p.src[187 * N * tw + 200 * N + xoff] == 252 && p.src[187 * N * tw + (150 * N + xoff) - 2] != 252);
    /* the front panel's digits, redrawn while the side view is still shown, are left out */
    show(COCKPIT_RIGHT);
    CHECK(cockpit_ext_apply(N, src, tag, tw, &p));
    put(261, 191, 14, 7, 0, DT_BLIT_UNHELD);
    CHECK(cockpit_ext_apply(N, src, tag, tw, &p) && p.y1 == p.y0);
    /* a sprite of the scene goes behind the art that is now beside it */
    show(COCKPIT_REAR);
    put(100, 50, 4, 4, 240, DT_SPRITE);
    CHECK(cockpit_ext_apply(N, src, tag, tw, &p) && p.key != key && p.src[51 * N * tw + 101 * N + xoff] == 240);
    /* another picture altogether, and the option off */
    memset(src, 200, sizeof src);
    CHECK(!cockpit_ext_apply(N, src, tag, tw, &p) && !cockpit_ext_is(p.src, &q));
    show(COCKPIT_REAR);
    cockpit_ext_enable(0);
    CHECK(!cockpit_ext_apply(N, src, tag, tw, &p));
    cockpit_ext_enable(1);
    CHECK(cockpit_ext_apply(N, src, tag, tw, &p));
    /* a damaged file is refused, not read past its end */
    static const uint8_t bad_pic[] = { 0xF5, 0x00, 0xFF, 0xFF, 0x12, 0x34 };
    static uint8_t out[64000];
    CHECK(!cockpit_ext_decode(bad_pic, sizeof bad_pic, out) && !cockpit_ext_decode(bad_pic, 1, out));
    printf(fails ? "%d checks failed\n" : "all checks passed\n", fails);
    return fails != 0;
}
