/* test_hw_layers.c - hw_layers.h: joined by layers, every pixel sees the same batches in the same order, no two batches of a kind that stands alone share a pixel within one joined
 * batch, nothing crosses a barrier, and every vertex has one place of its own. */
#include "hw_layers.h"
#include <stdio.h>
#include <stdlib.h>

enum { W = 333, H = 207, MOST = 600, ALONE = 7, BARRIER = 2, KINDS = 8 };
static uint64_t seed = 0x9E3779B97F4A7C15ull;
static double rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (double)(seed >> 11) / 9007199254740992.0; }
static uint64_t before[H][W], after[H][W];
static int stamp[H][W];
static hw_seg_t s[MOST], d[MOST];
static int px[MOST][4];
static uint32_t layer[MOST];
static size_t to[MOST];

int main(void)
{
    int16_t *tile = malloc(2 * hw_layer_tiles(W, H) * sizeof *tile);
    size_t *count = malloc((size_t)(MOST + 1) * HW_LAYER_KINDS * sizeof *count);
    char *taken = malloc(MOST * 64);
    unsigned bad = 0, joined = 0, batches = 0;
    if (!tile || !count || !taken) return 2;
    for (int picture = 0; picture < 1500; picture++) {
        const int n = 1 + (int)(rnd() * (MOST - 1)), largest = picture % 3 == 0 ? 300 : picture % 3 == 1 ? 40 : 6;
        size_t at = 0;
        memset(before, 0, sizeof before); memset(after, 0, sizeof after); memset(stamp, 0, sizeof stamp);
        for (int i = 0; i < n; i++) {
            const int kind = rnd() < 0.005 ? BARRIER : (int)(rnd() * KINDS) == BARRIER ? 0 : (int)(rnd() * 2) ? ALONE : 1 + (int)(rnd() * 2) * 3;
            s[i].kind = kind; s[i].first = at; s[i].count = kind == BARRIER ? 0 : 3 * (size_t)(1 + (int)(rnd() * 20)); at += s[i].count;
            int x0 = (int)(rnd() * (W + 40)) - 20, y0 = (int)(rnd() * (H + 40)) - 20, x1 = x0 + 1 + (int)(rnd() * largest), y1 = y0 + 1 + (int)(rnd() * largest);
            if (i == 0 && picture % 2) { x0 = y0 = -1000000; x1 = y1 = 1000000; }
            hw_box_none(s[i].box);
            hw_box_join(s[i].box, (float)(2.0 * x0 / W - 1.0), (float)(1.0 - 2.0 * y1 / H), (float)(2.0 * x1 / W - 1.0), (float)(1.0 - 2.0 * y0 / H));
            px[i][0] = x0 < 0 ? 0 : x0; px[i][1] = y0 < 0 ? 0 : y0; px[i][2] = x1 > W ? W : x1; px[i][3] = y1 > H ? H : y1;
            if (kind == BARRIER) { px[i][0] = px[i][1] = 0; px[i][2] = W; px[i][3] = H; }
            for (int y = px[i][1]; y < px[i][3]; y++) for (int x = px[i][0]; x < px[i][2]; x++) before[y][x] = before[y][x] * 1000003u + (unsigned)i + 1;
        }
        const int layers = hw_layers(s, n, W, H, 1u << BARRIER, 1u << ALONE, tile, layer);
        const int m = hw_layers_join(s, n, layers, layer, count, d, to);
        memset(taken, 0, at);
        int mark = 0, members = 0;
        for (int j = 0; j < m; j++) {
            mark++;
            for (int i = 0; i < n; i++) {
                if (s[i].kind != d[j].kind || (s[i].count ? to[i] < d[j].first || to[i] >= d[j].first + d[j].count : 0)) continue;
                if (s[i].kind == BARRIER) {          /* one barrier, one entry: the next one in order */
                    if (stamp[0][0] > 0 && i < stamp[0][0]) continue;
                    if (d[j].count) bad++;
                    stamp[0][0] = i + 1;
                }
                members++;
                for (size_t v = 0; v < s[i].count; v++) if (taken[to[i] + v]++) bad++;
                for (int y = px[i][1]; y < px[i][3]; y++) for (int x = px[i][0]; x < px[i][2]; x++) {
                    after[y][x] = after[y][x] * 1000003u + (unsigned)i + 1;
                    if (s[i].kind == ALONE) { if (x + y && stamp[y][x] == mark) bad++; if (x + y) stamp[y][x] = mark; }
                }
                if (s[i].kind == BARRIER) break;
            }
        }
        if (members != n && bad++ < 5) fprintf(stderr, "picture %d: %d of %d batches drawn\n", picture, members, n);
        for (size_t v = 0; v < at; v++) if (taken[v] != 1) bad++;
        if (memcmp(before, after, sizeof before) && bad++ < 5) fprintf(stderr, "picture %d: a pixel sees another order\n", picture);
        joined += (unsigned)m; batches += (unsigned)n;
    }
    printf("hw_layers: 1500 pictures, %u batches joined to %u, %u wrong\n", batches, joined, bad);
    free(tile); free(count); free(taken);
    return bad != 0 || joined * 2 > batches;
}
