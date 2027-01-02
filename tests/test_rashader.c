/* test_rashader.c - RetroArch shaders (src/host/rashader.c) on this system's own way of drawing: Direct3D 12, Vulkan or Metal.
 * A small preset of ours (tests/shader: three passes, each swaps red and blue) on a made-up picture, twice its size, read back dot by dot.
 * 77 (skipped) without librashader beside the program or without a graphics card. Its arguments: the preset and, if wanted, how many pictures to draw (6). */
#include "../src/host/rashader.h"
#include "../src/present/gpu_device.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { W = 64, H = 40, K = 2 };
static uint32_t picture[W * H];

static int near8(unsigned a, unsigned b) { return a > b ? a - b <= 1 : b - a <= 1; }
static int check(rashader *s, int frame, float level)
{
    const uint32_t *px = NULL;
    int w = 0, h = 0, bad = 0;
    if (!rashader_read(s, &px, &w, &h) || w != W * K || h != H * K) { printf("frame %d: no picture came back (%dx%d)\n", frame, w, h); return 1; }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const uint32_t in = picture[(y / K) * W + x / K], got = px[y * w + x];
            const unsigned r = (unsigned)((float)(in & 255) * level * level * level + 0.5f), g = (unsigned)((float)(in >> 8 & 255) * level * level * level + 0.5f),
                           b = (unsigned)((float)(in >> 16 & 255) * level * level * level + 0.5f);
            if (level == 1.0f ? !(near8(got >> 16 & 255, r) && near8(got >> 8 & 255, g) && near8(got & 255, b))
                              : abs((int)(got >> 16 & 255) - (int)r) > 3 || abs((int)(got >> 8 & 255) - (int)g) > 3 || abs((int)(got & 255) - (int)b) > 3) {
                if (!bad++) printf("frame %d: %d,%d is %06X for %06X\n", frame, x, y, (unsigned)got, (unsigned)in);
            }
        }
    if (bad) printf("frame %d: %d wrong dots\n", frame, bad);
    return bad != 0;
}

int main(int argc, char **argv)
{
    char why[300] = "";
    if (argc < 2) { printf("usage: test_rashader PRESET.slangp\n"); return 2; }
    if (!SDL_Init(SDL_INIT_VIDEO)) { printf("skipped: no video: %s\n", SDL_GetError()); return 77; }
    if (!rashader_available(why, sizeof why)) { printf("skipped: %s\n", why); return 77; }
    SDL_Window *win = SDL_CreateWindow("shader test", W * K, H * K, SDL_WINDOW_HIDDEN);
    int failed = 0;
    SDL_GPUDevice *own = gpu_device_for_renderer(&failed);
    SDL_Renderer *ren = win && !failed ? SDL_CreateGPURenderer(own, win) : NULL;
    if (!ren) { printf("skipped: no graphics card renderer: %s\n", SDL_GetError()); return 77; }
    for (int i = 0; i < W * H; i++) picture[i] = (uint32_t)(i * 4 % 256) << 16 | (uint32_t)(i / W * 6) << 8 | (uint32_t)(255 - i % 200);
    int bad = 0, frames = argc > 2 ? atoi(argv[2]) : 6;
    rashader *s = rashader_open(ren, argv[1], why, sizeof why);
    if (!s) { printf("the preset did not open: %s\n", why); return 1; }
    if (rashader_pass_count(s) != 3 || rashader_param_count(s) != 1) { printf("%d passes, %d parameters\n", rashader_pass_count(s), rashader_param_count(s)); bad++; }
    for (int f = 0; f < frames; f++) {       /* more pictures than librashader keeps in flight */
        if (!rashader_frame(s, picture, W, H, W * K, H * K)) { printf("frame %d was not drawn\n", f); bad++; }
        else bad += check(s, f, 1.0f);
    }
    if (!rashader_set_param_named(s, "LEVEL", 0.5f) || !rashader_frame(s, picture, W, H, W * K, H * K)) { printf("the parameter\n"); bad++; }
    else bad += check(s, frames, 0.5f);
    if (!rashader_frame(s, picture, W, H, W, H)) { printf("another size was not drawn\n"); bad++; }
    SDL_RenderPresent(ren);
    rashader_close(s);
    printf("%s\n", bad ? "FAILED" : "the shader test passed");
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    if (own) SDL_DestroyGPUDevice(own);
    SDL_Quit();
    return bad != 0;
}
