/* test_gpu_crt.c - D3D12 GPU CRT post-process regression test: proves gpu_crt.dxil links with SDL3's tri_texture vertex shader and produces non-black scanline/curved output even when source alpha is 0. */
#include <SDL3/SDL.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    float dst_x, dst_y, dst_w, dst_h;
    float uv_sx, uv_sy, texel_x, texel_y;
    float crt_on, virt_lines, scan_str, beam;
    float mask_type, brightness, glow, curve;
} crt_gpu_uniforms;

#define FAIL(...) do { fprintf(stderr, __VA_ARGS__); goto fail; } while (0)

int main(int argc, char **argv)
{
    int rc = 1;
    void *code = NULL;
    size_t code_size = 0;
    SDL_Window *win = NULL;
    SDL_Renderer *ren = NULL;
    SDL_GPUDevice *dev = NULL;
    SDL_GPUShader *sh = NULL;
    SDL_GPURenderState *st = NULL;
    SDL_Texture *tex = NULL;
    SDL_Surface *raw = NULL;
    SDL_Surface *surf = NULL;

    char fallback_path[1024];
    const char *dxil_path = (argc >= 2 && argv[1][0]) ? argv[1] : NULL;

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "SDL_Init skipped/failed: %s\n", SDL_GetError());
        return 77;
    }

    if (!dxil_path) {
        const char *base = SDL_GetBasePath();
        snprintf(fallback_path, sizeof fallback_path, "%sgpu_crt.dxil", base ? base : "./");
        dxil_path = fallback_path;
    }

    code = SDL_LoadFile(dxil_path, &code_size);
    if (!code) FAIL("cannot load %s: %s\n", dxil_path, SDL_GetError());

    win = SDL_CreateWindow("test_gpu_crt", 640, 400, SDL_WINDOW_HIDDEN);
    if (!win) FAIL("SDL_CreateWindow: %s\n", SDL_GetError());

    ren = SDL_CreateGPURenderer(NULL, win);
    if (!ren) {
        fprintf(stderr, "no GPU renderer (skipped): %s\n", SDL_GetError());
        rc = 77;
        goto fail;
    }

    dev = SDL_GetGPURendererDevice(ren);
    if (!dev || !(SDL_GetGPUShaderFormats(dev) & SDL_GPU_SHADERFORMAT_DXIL)) {
        fprintf(stderr, "DXIL GPU shader format unavailable (skipped)\n");
        rc = 77;
        goto fail;
    }

    SDL_GPUShaderCreateInfo sci;
    SDL_zero(sci);
    sci.code = (const Uint8 *)code;
    sci.code_size = code_size;
    sci.entrypoint = "main";
    sci.format = SDL_GPU_SHADERFORMAT_DXIL;
    sci.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    sci.num_samplers = 1;
    sci.num_uniform_buffers = 1;
    sh = SDL_CreateGPUShader(dev, &sci);
    if (!sh) FAIL("SDL_CreateGPUShader: %s\n", SDL_GetError());

    SDL_GPURenderStateCreateInfo rci;
    SDL_zero(rci);
    rci.fragment_shader = sh;
    st = SDL_CreateGPURenderState(ren, &rci);
    if (!st) FAIL("SDL_CreateGPURenderState: %s\n", SDL_GetError());

    const int tw = 320, th = 200;
    const int rw = 640, rh = 400;
    tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, tw, th);
    if (!tex) FAIL("SDL_CreateTexture: %s\n", SDL_GetError());
    SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);
    /* Exercise alpha=0 pixels with BLEND enabled so shader alpha must force 1.0. */
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);

    uint32_t pixels[320 * 200];
    for (int i = 0; i < tw * th; i++) pixels[i] = 0x00C0D0E0u;
    if (!SDL_UpdateTexture(tex, NULL, pixels, tw * 4)) {
        FAIL("SDL_UpdateTexture: %s\n", SDL_GetError());
    }

    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);

    crt_gpu_uniforms u;
    u.dst_x = 0.0f; u.dst_y = 0.0f; u.dst_w = (float)rw; u.dst_h = (float)rh;
    u.uv_sx = 1.0f; u.uv_sy = 1.0f;
    u.texel_x = 1.0f / (float)tw; u.texel_y = 1.0f / (float)th;
    u.crt_on = 1.0f; u.virt_lines = 200.0f; u.scan_str = 0.55f; u.beam = 1.0f;
    u.mask_type = 1.0f; u.brightness = 1.15f; u.glow = 1.0f; u.curve = 0.10f;

    if (!SDL_SetGPURenderStateFragmentUniforms(st, 0, &u, sizeof u)) {
        FAIL("SDL_SetGPURenderStateFragmentUniforms: %s\n", SDL_GetError());
    }
    if (!SDL_SetGPURenderState(ren, st)) {
        FAIL("SDL_SetGPURenderState: %s\n", SDL_GetError());
    }
    SDL_FRect srcf = { 0.0f, 0.0f, (float)tw, (float)th };
    SDL_FRect dstf = { 0.0f, 0.0f, (float)rw, (float)rh };
    if (!SDL_RenderTexture(ren, tex, &srcf, &dstf)) {
        FAIL("SDL_RenderTexture: %s\n", SDL_GetError());
    }
    SDL_SetGPURenderState(ren, NULL);

    raw = SDL_RenderReadPixels(ren, NULL);
    if (!raw) FAIL("SDL_RenderReadPixels: %s\n", SDL_GetError());

    const char *png_out = getenv("F117_GPU_CRT_TEST_PNG");
    if (png_out && png_out[0]) {
        SDL_Surface *xrgb = SDL_ConvertSurface(raw, SDL_PIXELFORMAT_XRGB8888);
        if (xrgb) {
            SDL_SavePNG(xrgb, png_out);
            SDL_DestroySurface(xrgb);
        }
    }

    surf = (raw->format == SDL_PIXELFORMAT_ARGB8888) ? raw : SDL_ConvertSurface(raw, SDL_PIXELFORMAT_ARGB8888);
    if (!surf) FAIL("SDL_ConvertSurface: %s\n", SDL_GetError());

    if (surf->w != rw || surf->h != rh) {
        FAIL("unexpected readback size %dx%d (expected %dx%d)\n", surf->w, surf->h, rw, rh);
    }

    const uint8_t *base_px = (const uint8_t *)surf->pixels;
    double center_luma_sum = 0.0;
    int center_count = 0;
    for (int y = 184; y < 216; y++) {
        const uint32_t *row = (const uint32_t *)(base_px + (size_t)y * surf->pitch);
        for (int x = 304; x < 336; x++) {
            uint32_t p = row[x];
            uint32_t r = (p >> 16) & 255u;
            uint32_t g = (p >> 8) & 255u;
            uint32_t b = p & 255u;
            center_luma_sum += 0.299 * r + 0.587 * g + 0.114 * b;
            center_count++;
        }
    }
    double mean_center = center_luma_sum / (double)center_count;
    if (mean_center <= 80.0) {
        FAIL("GPU CRT output is dark/black: mean center luma = %.2f\n", mean_center);
    }

    double min_row = 1e9, max_row = -1.0;
    for (int y = 190; y < 200; y++) {
        const uint32_t *row = (const uint32_t *)(base_px + (size_t)y * surf->pitch);
        double row_sum = 0.0;
        for (int x = 318; x < 324; x++) {
            uint32_t p = row[x];
            uint32_t r = (p >> 16) & 255u;
            uint32_t g = (p >> 8) & 255u;
            uint32_t b = p & 255u;
            row_sum += 0.299 * r + 0.587 * g + 0.114 * b;
        }
        double rl = row_sum / 6.0;
        if (rl < min_row) min_row = rl;
        if (rl > max_row) max_row = rl;
    }
    if (max_row - min_row < 10.0) {
        FAIL("scanline modulation missing: min_row=%.2f max_row=%.2f\n", min_row, max_row);
    }

    uint32_t corner = *(const uint32_t *)base_px;
    if (((corner >> 16) & 255u) > 2u || ((corner >> 8) & 255u) > 2u || (corner & 255u) > 2u) {
        FAIL("expected curved corner (0,0) to be black, got 0x%08X\n", corner);
    }

    printf("test_gpu_crt OK: driver=%s mean_center=%.2f scan_min=%.2f scan_max=%.2f\n",
           SDL_GetGPUDeviceDriver(dev), mean_center, min_row, max_row);
    rc = 0;

fail:
    if (surf && surf != raw) SDL_DestroySurface(surf);
    if (raw) SDL_DestroySurface(raw);
    if (tex) SDL_DestroyTexture(tex);
    if (st) SDL_DestroyGPURenderState(st);
    if (sh && dev) SDL_ReleaseGPUShader(dev, sh);
    if (ren) SDL_DestroyRenderer(ren);
    if (win) SDL_DestroyWindow(win);
    if (code) SDL_free(code);
    SDL_Quit();
    return rc;
}
