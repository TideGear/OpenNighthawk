/* test_gpu_scene.c - the whole drawing code on this computer's graphics card, with a small made-up scene (no game files; docs/porting.md).
 *
 * Every program is loaded and every pipeline made, then a sky, a ground, crossing blocks, a see-through fill, lines and lights are drawn and the game's
 * own picture is laid over them. That is done twice: read back from the drawing code's buffers, and the way the game shows it, into the picture handed to SDL's
 * renderer (other programs). With F117_HW_RASTER=0 the three exact 64-bit programs draw instead, with a table of their own. The result is compared with Direct3D 12's (EXPECT: the mean colour of 16 x 10 parts of the picture), so that Vulkan and
 * Metal are held to the same picture. --print writes the table. Exit 77: no usable graphics card. */
#include "gpu_compose.h"
#include "gpu_device.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { W = 640, H = 400, BX = 16, BY = 10, TOLERANCE = 2 };
#include "test_gpu_scene.h"

static gpu_trace_rec g_rec[256];
static uint32_t g_n;

static int note(int kind, const remaster_target *t, const remaster_v3 *v, int n, const uint32_t *colors, uint32_t color, double width, int op, unsigned value)
{
    gpu_trace_rec *r = &g_rec[g_n++];
    memset(r, 0, sizeof *r);
    r->kind = kind; r->n = n; r->op = op; r->color = color; r->value = value; r->width = width;
    for (int i = 0; i < n && i < 16; i++) { r->v[i] = v[i]; if (colors) r->colors[i] = colors[i]; }
    r->cx = t->cx; r->cy = t->cy; r->sx = t->sx; r->sy = t->sy; r->inv_depth_scale = t->inv_depth_scale; r->line_bias = t->line_bias;
    r->near_z = t->near_z; r->line_decal = t->line_decal; r->line_order = t->line_order; r->paint_owner = t->paint_owner; r->paint_index = t->paint_index;
    return 1;
}
/* a point that lands on pixel (x, y) at depth z */
static remaster_v3 at(int x, int y, int32_t z)
{
    const remaster_v3 v = { (int32_t)((x - W / 2) * (double)z / 512.0), (int32_t)((y - H / 2) * (double)z / 512.0), z };
    return v;
}
static void quad(remaster_target *t, int x0, int y0, int x1, int y1, int32_t za, int32_t zb, uint32_t color, unsigned index, uint32_t owner)
{
    const remaster_v3 v[4] = { at(x0, y0, za), at(x1, y0, zb), at(x1, y1, zb), at(x0, y1, za) };
    t->paint_index = (uint16_t)index; t->paint_owner = owner;
    remaster_polygon(t, v, 4, color);
}

/* The mean colours of the 16 x 10 parts against the table; the number of parts too far from it. */
static int compare(const uint32_t *out, int print, const char *what)
{
    const char *hw = getenv("F117_HW_RASTER");
    const uint32_t (*expect)[BX] = hw && !atoi(hw) ? EXPECT_EXACT : EXPECT;
    int worst = 0, bad = 0;
    if (print) puts("static const uint32_t EXPECT[BY][BX] = {");
    for (int by = 0; by < BY; by++) {
        if (print) printf("    {");
        for (int bx = 0; bx < BX; bx++) {
            unsigned long sum[3] = { 0, 0, 0 };
            const int bw = W / BX, bh = H / BY;
            for (int y = by * bh; y < (by + 1) * bh; y++) for (int x = bx * bw; x < (bx + 1) * bw; x++) for (int c = 0; c < 3; c++) sum[c] += out[y * W + x] >> (16 - 8 * c) & 255;
            uint32_t mean = 0;
            for (int c = 0; c < 3; c++) {
                const int m = (int)((sum[c] + (unsigned long)(bw * bh) / 2) / (unsigned long)(bw * bh)), d = abs(m - (int)(expect[by][bx] >> (16 - 8 * c) & 255));
                mean = mean << 8 | (uint32_t)m;
                if (d > worst) worst = d;
                if (d > TOLERANCE) bad++;
            }
            if (print) printf(" 0x%06X%s", (unsigned)mean, bx + 1 < BX ? "," : " }");
            else if (bad && bad < 8) fprintf(stderr, "%s, part %d,%d: %06X, expected %06X\n", what, bx, by, (unsigned)mean, (unsigned)expect[by][bx]);
        }
        if (print) puts(by + 1 < BY ? "," : "\n};");
    }
    if (!print) printf("%s: the mean colours differ by %d of 255 at most\n", what, worst);
    return bad;
}

/* The software stand-in for a graphics card in Windows Server 2022 (GitHub's machines) gives up its device as soon as an exact program runs there: 0x887A0005, "device removed". Real cards,
 * and Mesa's stand-in with Vulkan's own checker watching, run the same programs. Only the exact mode, a developer's check, uses them: hardware drawing, which players have, passes there. So it is
 * skipped on that one device, and only when it says so itself. */
static int stand_in_gave_up(SDL_GPUDevice *dev)
{
    const char *name = SDL_GetStringProperty(SDL_GetGPUDeviceProperties(dev), SDL_PROP_GPU_DEVICE_NAME_STRING, ""), *exact = getenv("F117_HW_RASTER");
    if (!exact || strcmp(exact, "0") || !strstr(name, "Basic Render Driver") || !strstr(SDL_GetError(), "0x887A0005")) return 0;
    fprintf(stderr, "%s cannot run the exact programs (skipped): %s\n", name, SDL_GetError());
    return 1;
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    const int print = argc > 2 && !strcmp(argv[2], "--print");
    if (!SDL_Init(SDL_INIT_VIDEO)) { fprintf(stderr, "SDL_Init (skipped): %s\n", SDL_GetError()); return 77; }
    SDL_GPUDevice *dev = gpu_device_open();
    if (!dev) { fprintf(stderr, "no graphics card device (skipped): %s\n", SDL_GetError()); return 77; }
    printf("drawn with %s\n", SDL_GetGPUDeviceDriver(dev));
    gpu_compose *g = gpu_compose_create_on(dev, dir);
    if (!g) { fprintf(stderr, "the drawing code cannot start on this device\n"); return 1; }

    static uint32_t palette[256], out[W * H];
    static uint8_t src[W * H], tag[W * H], dac[768], flags[256];
    for (int i = 0; i < 256; i++) {
        dac[3 * i] = (uint8_t)(i & 63); dac[3 * i + 1] = (uint8_t)(i * 5 & 63); dac[3 * i + 2] = (uint8_t)(i * 11 & 63);
        palette[i] = 0xFF000000u | (uint32_t)(dac[3 * i] * 255 / 63) << 16 | (uint32_t)(dac[3 * i + 1] * 255 / 63) << 8 | (uint32_t)(dac[3 * i + 2] * 255 / 63);
    }
    remaster_target t;
    memset(&t, 0, sizeof t);
    t.w = W; t.h = H; t.cx = W / 2; t.cy = H / 2; t.sx = t.sy = 512; t.near_z = 0x10000; t.palette = palette; t.inv_depth_scale = 1; t.line_order = 1;
    remaster_trace_hook = note;
    remaster_clear(&t, 0xFF000000u);
    {   /* sky and ground, shaded from top to bottom */
        const int32_t far_z = 0x40000000;
        const remaster_v3 sky[4] = { at(0, 0, far_z), at(W, 0, far_z), at(W, 180, far_z), at(0, 180, far_z) }, ground[4] = { at(0, 180, far_z), at(W, 180, far_z), at(W, H, far_z), at(0, H, far_z) };
        const uint32_t sc[4] = { 0xFF1030A0u, 0xFF1030A0u, 0xFF90C0F0u, 0xFF90C0F0u }, gc[4] = { 0xFF608040u, 0xFF608040u, 0xFF304818u, 0xFF304818u };
        t.paint_index = 20; remaster_polygon_shaded(&t, sky, sc, 4);
        t.paint_index = 30; remaster_polygon_shaded(&t, ground, gc, 4);
        note(REMASTER_T_ZRESET, &t, NULL, 0, NULL, 0, 0.0, 0, 0);
    }
    quad(&t, 60, 120, 300, 320, 0x200000, 0x600000, 0xFFC04030u, 40, 0x100001);      /* two blocks that pass through each other */
    quad(&t, 160, 90, 420, 260, 0x500000, 0x280000, 0xFF30A0C0u, 41, 0x200001);
    quad(&t, 460, 150, 600, 330, 0x300000, 0x300000, 0xFFD0D0D0u, 42, 0x300001);
    {
        const remaster_v3 v[3] = { at(480, 160, 0x2C0000), at(590, 240, 0x2C0000), at(480, 320, 0x2C0000) };
        remaster_polygon_logic(&t, v, 3, REMASTER_STIPPLE, 9);
        const remaster_v3 w[3] = { at(90, 300, 0x180000), at(260, 380, 0x180000), at(90, 380, 0x180000) };
        remaster_polygon_logic(&t, w, 3, REMASTER_AND, 0x2C);
    }
    t.line_decal = 1; t.paint_owner = 0x300001; t.paint_index = 50;
    remaster_line(&t, at(465, 155, 0x300000), at(595, 325, 0x300000), 2.0, 0xFF202020u);
    t.paint_owner = 0x200002;
    remaster_line(&t, at(100, 200, 0x480000), at(410, 200, 0x480000), 3.0, 0xFFFFFF00u);
    for (int i = 0; i < 8; i++) { t.paint_owner = 0x400000u + (uint32_t)i; const remaster_v3 p = at(40 + 75 * i, 60 + 12 * i, 0x800000); remaster_line(&t, p, p, 4.0, 0xFFFFFFFFu); }
    { const remaster_v3 box[2] = { { 0, 0, 0 }, { W, 360, 0 } }; note(REMASTER_T_WINDOW, &t, box, 2, NULL, 0, 0.0, 0, 0); }
    remaster_trace_hook = NULL;

    flags[1] = 1;                                                       /* tag 1: the scene shows; tag 0: the game's own picture */
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        const int own = y >= 360 || (x >= 300 && x < 340 && y >= 20 && y < 40);
        src[y * W + x] = (uint8_t)(own ? 60 + (x / 40 + y / 20) % 40 : 20); tag[y * W + x] = (uint8_t)!own;
    }
    gpu_compose_in in;
    memset(&in, 0, sizeof in);
    in.recs = g_rec; in.nrec = g_n; in.palette = palette; in.w = W; in.h = H; in.tw = W; in.x1 = W; in.y1 = 360; in.complete = 1;
    in.src = src; in.tag = tag; in.dac = dac; in.tagflags = flags;
    if (!gpu_compose_run(g, &in, out)) { if (stand_in_gave_up(dev)) return 77; fprintf(stderr, "the drawing code declined the scene (SDL: %s)\n", SDL_GetError()); return 1; }

    int bad = compare(out, print, "read back");
    const char *shot = argc > 3 ? argv[3] : NULL;
    if (shot) {
        SDL_Surface *s = SDL_CreateSurfaceFrom(W, H, SDL_PIXELFORMAT_XRGB8888, out, W * 4);
        if (s) { SDL_SaveBMP(s, shot); SDL_DestroySurface(s); }
    }
    if (!print) {                                                       /* the game's way: into the picture shown, twice, so that both are written */
        if (!gpu_compose_make_targets(g, W, H)) { fprintf(stderr, "no pictures to show can be made\n"); return 1; }
        for (int k = 0; k < 2; k++) {
            memset(out, 0, sizeof out);
            if (!gpu_compose_run(g, &in, NULL) || !gpu_compose_read_target(g, out)) { fprintf(stderr, "the drawing code declined the scene on its way to the screen (SDL: %s)\n", SDL_GetError()); return 1; }
            bad += compare(out, 0, "as shown");
        }
    }
    gpu_compose_destroy(g);
    SDL_DestroyGPUDevice(dev);
    return !print && bad != 0;
}
