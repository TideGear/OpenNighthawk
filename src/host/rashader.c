/* RetroArch shader presets through librashader (see rashader.h). */
#include "rashader.h"
#include "runlog.h"
#include <stdio.h>
#include <string.h>

/* One route for each way of drawing: Direct3D 12 (Windows), Vulkan (Linux, and Windows with SDL_GPU_DRIVER=vulkan) and Metal (macOS, where this file is
 * compiled as Objective-C). Vulkan needs the headers of the SDL that is built in (F117_RASHADER_VULKAN, CMakeLists.txt): only that SDL has the bridge. */
#if defined(_WIN32)
#define ROUTE_D3D12 1
#define LIBRA_RUNTIME_D3D12
#define LIB_NAME "librashader.dll"
#elif defined(__APPLE__)
#define LIB_NAME "librashader.dylib"
#else
#define LIB_NAME "librashader.so"
#endif
#if defined(F117_RASHADER_VULKAN)
#define ROUTE_VULKAN 1
#define LIBRA_RUNTIME_VULKAN
#endif
#if defined(__APPLE__) && defined(__OBJC__)
#define ROUTE_METAL 1
#define LIBRA_RUNTIME_METAL
#endif

/* Windows and macOS have setup's own copy. A Linux distribution's package may be older: versions 2 to 5 differ only in options added at the end. */
#if defined(_WIN32) || defined(__APPLE__)
#define OLDEST_API 5
#else
#define OLDEST_API 2
#endif

#if defined(ROUTE_D3D12) || defined(ROUTE_VULKAN) || defined(ROUTE_METAL)
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#else
#include <dlfcn.h>
static void *g_lib;                 /* opened by its path; the loader below asks by name only */
static void *lib_opened(const char *name, int mode) { (void)name; (void)mode; return g_lib; }
#define dlopen lib_opened
#endif
#if defined(_MSC_VER)
#pragma warning(push, 0)        /* the loader's no-op fallbacks leave their parameters unused */
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "../../third_party/librashader/librashader_ld.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#undef dlopen

#if defined(ROUTE_D3D12)
/* D3D12_RESOURCE_STATES values (d3d12.h): SDL keeps a sampled texture in ALL_SHADER_RESOURCE between passes;
 * librashader wants its input in PIXEL_SHADER_RESOURCE and its output in RENDER_TARGET. */
#define ST_ALL_SHADER_RESOURCE ((unsigned)D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE)
#define ST_PIXEL_SHADER_RESOURCE ((unsigned)D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)
#define ST_RENDER_TARGET ((unsigned)D3D12_RESOURCE_STATE_RENDER_TARGET)

typedef void *(*bridge_device_fn)(SDL_GPUDevice *);
typedef void *(*bridge_list_fn)(SDL_GPUCommandBuffer *);
typedef void *(*bridge_texture_fn)(SDL_GPUTexture *);
typedef void (*bridge_barrier_fn)(SDL_GPUCommandBuffer *, SDL_GPUTexture *, unsigned, unsigned);
#endif
#if defined(ROUTE_VULKAN)
/* tools/sdl-vulkan-bridge.inc, the device property F117.shader.vulkan */
typedef struct {
    void (*device)(SDL_GPUDevice *, void *out[5]);      /* physical device, instance, device, queue, vkGetInstanceProcAddr */
    void *(*command_buffer)(SDL_GPUCommandBuffer *);
    Uint64 (*texture)(SDL_GPUTexture *);
    void (*target)(SDL_GPUCommandBuffer *, SDL_GPUTexture *, bool);
} vulkan_bridge;
#endif
#if defined(ROUTE_METAL)
/* tools/sdl-metal-bridge.inc, the device property F117.shader.metal */
typedef struct {
    void *(*queue)(SDL_GPUDevice *);
    void *(*command_buffer)(SDL_GPUCommandBuffer *);
    void *(*texture)(SDL_GPUTexture *);
} metal_bridge;
#endif

static struct {
    int tried, ok;
    char why[300];
    libra_instance_t libra;
    size_t api;                  /* what both the library and its headers here know: it reads only the options of that version */
#if defined(ROUTE_D3D12)
    bridge_device_fn device;
    bridge_list_fn list;
    bridge_texture_fn texture;
    bridge_barrier_fn barrier;
#endif
} L;

enum { BY_D3D12 = 1, BY_VULKAN, BY_METAL };
#define RASHADER_LEVELS 6
struct rashader {
    SDL_Renderer *ren;
    SDL_GPUDevice *dev;
    int by;                                     /* BY_... */
#if defined(ROUTE_D3D12)
    libra_d3d12_filter_chain_t d3d12;
#endif
#if defined(ROUTE_VULKAN)
    libra_vk_filter_chain_t vk;
    const vulkan_bridge *vkb;
#endif
#if defined(ROUTE_METAL)
    libra_mtl_filter_chain_t mtl;
    const metal_bridge *mtlb;
#endif
    char preset[1024];
    int passes;
    int nparams;
    rashader_param *params;                     /* nparams of them, names allocated */
    SDL_GPUTexture *in_tex; int in_w, in_h;
    int virt_h;                                 /* 0, or the line count a bigger picture is box-filtered down to before the preset */
    struct { SDL_GPUTexture *t; int w, h; } lv[RASHADER_LEVELS];
    SDL_GPUTransferBuffer *in_buf;
    SDL_GPUTexture *out_tex; SDL_Texture *out_view; int out_w, out_h;
    size_t frame_count;
    uint64_t last_ns;
    int failed_logged;
    SDL_GPUTransferBuffer *rb; uint32_t rb_size;
    uint32_t *read; size_t read_cap;
    /* F117_SHADER_TIMES=1: a measuring mode (it waits for the GPU between steps, so the game runs slower with it):
     * every 5 s the log gets the CPU copy, the GPU's upload and downscale, and the preset's own passes, each alone. */
    int times;
    struct { int n; double cpu, prep, preset, cpu_max, prep_max, preset_max; uint64_t since; int in_w, in_h, v_w, v_h, out_w, out_h; } tm;
};

static void times_add(double *sum, double *max, double v) { *sum += v; if (v > *max) *max = v; }
static double ms_since(uint64_t t0) { return (double)(SDL_GetTicksNS() - t0) / 1e6; }
static void times_report(rashader *s)
{
    const uint64_t now = SDL_GetTicksNS();
    if (!s->tm.since) s->tm.since = now;
    if (now - s->tm.since < 5000000000ull || !s->tm.n) return;
    const double n = (double)s->tm.n;
    fprintf(stderr, "[shader-times] %d frames: picture %dx%d -> preset input %dx%d -> output %dx%d; CPU copy %.2f ms (max %.2f), "
            "GPU upload+downscale %.2f ms (max %.2f), GPU preset %.2f ms (max %.2f)\n",
            s->tm.n, s->tm.in_w, s->tm.in_h, s->tm.v_w, s->tm.v_h, s->tm.out_w, s->tm.out_h,
            s->tm.cpu / n, s->tm.cpu_max, s->tm.prep / n, s->tm.prep_max, s->tm.preset / n, s->tm.preset_max);
    memset(&s->tm, 0, sizeof s->tm);
    s->tm.since = now;
}

/* In the measuring mode: submit what is recorded, wait for it, and return the wait in ms plus a fresh command buffer. */
static double times_split(rashader *s, SDL_GPUCommandBuffer **cmd)
{
    const uint64_t t0 = SDL_GetTicksNS();
    SDL_SubmitGPUCommandBuffer(*cmd);
    SDL_WaitForGPUIdle(s->dev);
    const double ms = ms_since(t0);
    *cmd = SDL_AcquireGPUCommandBuffer(s->dev);
    return ms;
}

static void libra_why(libra_error_t err, const char *what, char *why, size_t n)
{
    char *msg = NULL;
    if (err && L.libra.error_write(err, &msg) == 0 && msg) {
        snprintf(why, n, "%s: %s", what, msg);
        L.libra.error_free_string(&msg);
    } else snprintf(why, n, "%s failed", what);
    if (err) L.libra.error_free(&err);
}

#if defined(_WIN32)
/* A DLL librashader.dll needs before it will load, and where a player gets it. */
static const char *missing_runtime(void)
{
    static const struct { const char *dll, *from; } need[] = {
        { "vcruntime140.dll", "the Visual C++ 2015-2022 x64 runtime" },
        { "vcruntime140_1.dll", "the Visual C++ 2015-2022 x64 runtime" },
        { "msvcp140.dll", "the Visual C++ 2015-2022 x64 runtime" },
        { "d3dx9_43.dll", "the DirectX June 2010 runtime" },
        { "d3dcompiler_47.dll", "Windows" },
        /* librashader makes a DXC compiler for every chain (a missing one is a crash, not an error) */
        { "dxcompiler.dll", "Microsoft's DXC; setup installs it" },
        { "dxil.dll", "Microsoft's DXC; setup installs it" },
    };
    static char out[200];
    for (size_t i = 0; i < sizeof need / sizeof need[0]; i++) {
        HMODULE h = LoadLibraryExA(need[i].dll, NULL, LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!h) { snprintf(out, sizeof out, "%s is missing (%s)", need[i].dll, need[i].from); return out; }
    }
    return NULL;
}

static int open_library(void)
{
    const char *base = SDL_GetBasePath();
    char path[1024];
    snprintf(path, sizeof path, "%slibrashader.dll", base ? base : "");
    if (!SDL_GetPathInfo(path, NULL)) {
        snprintf(L.why, sizeof L.why, "librashader.dll is not beside f117a.exe (setup installs it)");
        return 0;
    }
    const char *missing = missing_runtime();
    if (missing) { snprintf(L.why, sizeof L.why, "%s", missing); return 0; }
    wchar_t wpath[1024];
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, 1024) ||
        !LoadLibraryExW(wpath, NULL, LOAD_WITH_ALTERED_SEARCH_PATH)) {
        snprintf(L.why, sizeof L.why, "librashader.dll did not load (Windows error %lu)", (unsigned long)GetLastError());
        return 0;
    }
    return 1;
}
#else
/* Beside the game first, then (Linux) the one the distribution's own package installed. */
static int open_library(void)
{
    const char *base = SDL_GetBasePath();
    char path[1024];
    snprintf(path, sizeof path, "%s" LIB_NAME, base ? base : "");
    const int beside = SDL_GetPathInfo(path, NULL);
    g_lib = beside ? dlopen(path, RTLD_NOW | RTLD_LOCAL) : NULL;
#if !defined(__APPLE__)
    static const char *const system[] = { "librashader.so", "librashader.so.2" };
    for (int i = 0; !beside && !g_lib && i < 2; i++) g_lib = dlopen(system[i], RTLD_NOW | RTLD_LOCAL);
#endif
    if (g_lib) return 1;
    if (beside) { const char *e = dlerror(); snprintf(L.why, sizeof L.why, LIB_NAME " did not load: %s", e ? e : "no reason given"); }
    else snprintf(L.why, sizeof L.why, LIB_NAME " is not beside the game (docs/linux-macos.md says how to get it)");
    return 0;
}
#endif

static int load(void)
{
    if (L.tried) return L.ok;
    L.tried = 1;
    if (!open_library()) return 0;
    L.libra = librashader_load_instance();      /* finds the library just opened */
    if (!L.libra.instance_loaded) {
        snprintf(L.why, sizeof L.why, LIB_NAME " is not a compatible version (this game needs ABI %d)", (int)LIBRASHADER_CURRENT_ABI);
        return 0;
    }
    L.api = L.libra.instance_api_version();
    if (L.api < OLDEST_API) {
        snprintf(L.why, sizeof L.why, LIB_NAME " is too old (API %u, this game needs %d)", (unsigned)L.api, OLDEST_API);
        return 0;
    }
    if (L.api > LIBRASHADER_CURRENT_VERSION) L.api = LIBRASHADER_CURRENT_VERSION;
#if defined(ROUTE_D3D12)
    HMODULE sdl = GetModuleHandleA("SDL3.dll");
    if (sdl) {
        L.device = (bridge_device_fn)(void *)GetProcAddress(sdl, "F117_ShaderDevice");
        L.list = (bridge_list_fn)(void *)GetProcAddress(sdl, "F117_ShaderCommandList");
        L.texture = (bridge_texture_fn)(void *)GetProcAddress(sdl, "F117_ShaderTexture");
        L.barrier = (bridge_barrier_fn)(void *)GetProcAddress(sdl, "F117_ShaderBarrier");
    }
    if (!L.device || !L.list || !L.texture || !L.barrier) {
        snprintf(L.why, sizeof L.why, "this SDL3.dll has no shader bridge (build with the pinned SDL 3.4.8)");
        return 0;
    }
#endif
    snprintf(L.why, sizeof L.why, "librashader ABI %llu, API %llu", (unsigned long long)L.libra.instance_abi_version(), (unsigned long long)L.libra.instance_api_version());
    L.ok = 1;
    return 1;
}

#if defined(ROUTE_VULKAN)
/* librashader before 0.12 makes a view of its input for every picture and never releases it (found 1 January 2027 by Vulkan's checker; for Linux
 * there is no newer package). The library finds Vulkan's calls through the entry we hand it, so the two about views pass through here: the view of
 * an input is noted, forgotten when the library releases it itself (0.12 does, three pictures later), and released here when it is VIEW_AGE pictures old. */
enum { VIEWS = 32, VIEW_AGE = 8 };
static struct {
    SDL_SpinLock lock;
    PFN_vkGetInstanceProcAddr instance_proc;
    PFN_vkGetDeviceProcAddr device_proc;
    PFN_vkCreateImageView create;
    PFN_vkDestroyImageView destroy;
    const rashader *now;                        /* whose picture is being drawn, and its input */
    VkImage input;
    struct { const rashader *of; VkDevice dev; VkImageView view; size_t frame; } v[VIEWS];
} V;

static VKAPI_ATTR VkResult VKAPI_CALL view_create(VkDevice dev, const VkImageViewCreateInfo *info, const VkAllocationCallbacks *mem, VkImageView *view)
{
    const VkResult r = V.create(dev, info, mem, view);
    if (r != VK_SUCCESS || mem) return r;
    SDL_LockSpinlock(&V.lock);
    if (V.now && info->image == V.input)
        for (int i = 0; i < VIEWS; i++)
            if (!V.v[i].of) { V.v[i].of = V.now; V.v[i].dev = dev; V.v[i].view = *view; V.v[i].frame = V.now->frame_count; break; }
    SDL_UnlockSpinlock(&V.lock);
    return r;
}

static VKAPI_ATTR void VKAPI_CALL view_destroy(VkDevice dev, VkImageView view, const VkAllocationCallbacks *mem)
{
    SDL_LockSpinlock(&V.lock);
    for (int i = 0; i < VIEWS; i++) if (V.v[i].of && V.v[i].view == view && V.v[i].dev == dev) V.v[i].of = NULL;
    SDL_UnlockSpinlock(&V.lock);
    V.destroy(dev, view, mem);
}

static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL view_device_proc(VkDevice dev, const char *name)
{
    const PFN_vkVoidFunction f = V.device_proc(dev, name);
    if (f && !strcmp(name, "vkCreateImageView")) { V.create = (PFN_vkCreateImageView)f; return (PFN_vkVoidFunction)view_create; }
    if (f && !strcmp(name, "vkDestroyImageView")) { V.destroy = (PFN_vkDestroyImageView)f; return (PFN_vkVoidFunction)view_destroy; }
    return f;
}

static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL view_instance_proc(VkInstance instance, const char *name)
{
    const PFN_vkVoidFunction f = V.instance_proc(instance, name);
    if (f && !strcmp(name, "vkGetDeviceProcAddr")) { V.device_proc = (PFN_vkGetDeviceProcAddr)f; return (PFN_vkVoidFunction)view_device_proc; }
    return f;
}

/* Releases the views this shader's library left: the old ones, or all of them once the graphics card is idle. */
static void views_release(const rashader *s, int all)
{
    for (int i = 0; i < VIEWS; i++) {
        VkImageView view = VK_NULL_HANDLE; VkDevice dev = VK_NULL_HANDLE;
        SDL_LockSpinlock(&V.lock);
        if (V.v[i].of == s && (all || V.v[i].frame + VIEW_AGE <= s->frame_count)) { view = V.v[i].view; dev = V.v[i].dev; V.v[i].of = NULL; }
        SDL_UnlockSpinlock(&V.lock);
        if (view != VK_NULL_HANDLE) V.destroy(dev, view, NULL);
    }
}
#endif

/* The five things a route does; the rest of the file is the same for all. */
static libra_error_t chain_create(rashader *s, libra_shader_preset_t *preset)
{
#if defined(ROUTE_D3D12)
    if (s->by == BY_D3D12) {
        filter_chain_d3d12_opt_t opt;
        memset(&opt, 0, sizeof opt);
        opt.version = L.api;
        opt.force_hlsl_pipeline = false;    /* DXIL through DXC, librashader's default and its widest shader support */
        opt.frames_in_flight = 3;
        return L.libra.d3d12_filter_chain_create(preset, (ID3D12Device *)L.device(s->dev), &opt, &s->d3d12);
    }
#endif
#if defined(ROUTE_VULKAN)
    if (s->by == BY_VULKAN) {
        void *v[5] = { 0 };
        s->vkb->device(s->dev, v);
        libra_device_vk_t vk;
        memset(&vk, 0, sizeof vk);
        vk.physical_device = (VkPhysicalDevice)v[0]; vk.instance = (VkInstance)v[1]; vk.device = (VkDevice)v[2]; vk.queue = (VkQueue)v[3];
        V.instance_proc = (PFN_vkGetInstanceProcAddr)v[4];
        vk.entry = view_instance_proc;
        filter_chain_vk_opt_t opt;
        memset(&opt, 0, sizeof opt);
        opt.version = L.api;
        opt.frames_in_flight = 3;
        /* Deferred: a Vulkan queue takes one thread at a time and the compositor has its own, so SDL submits what the preset needs (its pictures). */
        SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(s->dev);
        if (!cmd) { L.libra.preset_free(preset); return NULL; }
        libra_error_t err = L.libra.vk_filter_chain_create_deferred(preset, vk, (VkCommandBuffer)s->vkb->command_buffer(cmd), &opt, &s->vk);
        SDL_SubmitGPUCommandBuffer(cmd);
        SDL_WaitForGPUIdle(s->dev);
        return err;
    }
#endif
#if defined(ROUTE_METAL)
    if (s->by == BY_METAL) {
        filter_chain_mtl_opt_t opt;
        memset(&opt, 0, sizeof opt);
        opt.version = L.api;
        return L.libra.mtl_filter_chain_create(preset, (id<MTLCommandQueue>)s->mtlb->queue(s->dev), &opt, &s->mtl);
    }
#endif
    return NULL;
}

static int chain_there(const rashader *s)
{
#if defined(ROUTE_D3D12)
    if (s->by == BY_D3D12) return s->d3d12 != NULL;
#endif
#if defined(ROUTE_VULKAN)
    if (s->by == BY_VULKAN) return s->vk != NULL;
#endif
#if defined(ROUTE_METAL)
    if (s->by == BY_METAL) return s->mtl != NULL;
#endif
    return 0;
}

static void chain_free(rashader *s)
{
    if (!chain_there(s)) return;
#if defined(ROUTE_D3D12)
    if (s->by == BY_D3D12) L.libra.d3d12_filter_chain_free(&s->d3d12);
#endif
#if defined(ROUTE_VULKAN)
    if (s->by == BY_VULKAN) { L.libra.vk_filter_chain_free(&s->vk); views_release(s, 1); }
#endif
#if defined(ROUTE_METAL)
    if (s->by == BY_METAL) L.libra.mtl_filter_chain_free(&s->mtl);
#endif
}

static libra_error_t chain_set_param(rashader *s, const char *name, float value)
{
#if defined(ROUTE_D3D12)
    if (s->by == BY_D3D12) return L.libra.d3d12_filter_chain_set_param(&s->d3d12, name, value);
#endif
#if defined(ROUTE_VULKAN)
    if (s->by == BY_VULKAN) return L.libra.vk_filter_chain_set_param(&s->vk, name, value);
#endif
#if defined(ROUTE_METAL)
    if (s->by == BY_METAL) return L.libra.mtl_filter_chain_set_param(&s->mtl, name, value);
#endif
    (void)name; (void)value;
    return NULL;
}

static int chain_passes(rashader *s)
{
    uint32_t n = 0;
    libra_error_t err = NULL;
#if defined(ROUTE_D3D12)
    if (s->by == BY_D3D12) err = L.libra.d3d12_filter_chain_get_active_pass_count(&s->d3d12, &n);
#endif
#if defined(ROUTE_VULKAN)
    if (s->by == BY_VULKAN) err = L.libra.vk_filter_chain_get_active_pass_count(&s->vk, &n);
#endif
#if defined(ROUTE_METAL)
    if (s->by == BY_METAL) err = L.libra.mtl_filter_chain_get_active_pass_count(&s->mtl, &n);
#endif
    if (err) { L.libra.error_free(&err); return 0; }
    return (int)n;
}

#define FRAME_OPTIONS(fo) do { memset(&(fo), 0, sizeof (fo)); \
    (fo).version = L.api; (fo).frame_direction = 1; (fo).aspect_ratio = (float)out_w / (float)out_h; \
    (fo).frametime_delta = delta; (fo).frames_per_second = delta ? 1000.0f / (float)delta : 60.0f; (fo).color_space = LIBRA_COLOR_SPACE_SDR; } while (0)

/* Records the preset on `cmd`; both textures are left as SDL keeps them, ready for sampling. 0 when the bridge had no native objects. */
static int chain_frame(rashader *s, SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *in, int in_w, int in_h, int out_w, int out_h, uint32_t delta, libra_error_t *err)
{
    const libra_viewport_t vp = { 0.0f, 0.0f, (uint32_t)out_w, (uint32_t)out_h };
    (void)in_w; (void)in_h;
#if defined(ROUTE_D3D12)
    if (s->by == BY_D3D12) {
        ID3D12GraphicsCommandList *list = (ID3D12GraphicsCommandList *)L.list(cmd);
        ID3D12Resource *in_res = (ID3D12Resource *)L.texture(in), *out_res = (ID3D12Resource *)L.texture(s->out_tex);
        if (!list || !in_res || !out_res) return 0;
        L.barrier(cmd, in, ST_ALL_SHADER_RESOURCE, ST_PIXEL_SHADER_RESOURCE);
        L.barrier(cmd, s->out_tex, ST_ALL_SHADER_RESOURCE, ST_RENDER_TARGET);
        libra_image_d3d12_t in_img, out_img;
        memset(&in_img, 0, sizeof in_img); memset(&out_img, 0, sizeof out_img);
        in_img.image_type = LIBRA_D3D12_IMAGE_TYPE_RESOURCE; in_img.handle.resource = in_res;
        out_img.image_type = LIBRA_D3D12_IMAGE_TYPE_RESOURCE; out_img.handle.resource = out_res;
        frame_d3d12_opt_t fo;
        FRAME_OPTIONS(fo);
        *err = L.libra.d3d12_filter_chain_frame(&s->d3d12, list, s->frame_count++, in_img, out_img, &vp, NULL, &fo);
        L.barrier(cmd, s->out_tex, ST_RENDER_TARGET, ST_ALL_SHADER_RESOURCE);
        L.barrier(cmd, in, ST_PIXEL_SHADER_RESOURCE, ST_ALL_SHADER_RESOURCE);
        return 1;
    }
#endif
#if defined(ROUTE_VULKAN)
    if (s->by == BY_VULKAN) {
        VkCommandBuffer list = (VkCommandBuffer)s->vkb->command_buffer(cmd);
        libra_image_vk_t in_img = { (VkImage)s->vkb->texture(in), VK_FORMAT_B8G8R8A8_UNORM, (uint32_t)in_w, (uint32_t)in_h };
        libra_image_vk_t out_img = { (VkImage)s->vkb->texture(s->out_tex), VK_FORMAT_B8G8R8A8_UNORM, (uint32_t)out_w, (uint32_t)out_h };
        if (!list || !in_img.handle || !out_img.handle) return 0;
        s->vkb->target(cmd, s->out_tex, true);
        frame_vk_opt_t fo;
        FRAME_OPTIONS(fo);
        views_release(s, 0);
        SDL_LockSpinlock(&V.lock); V.now = s; V.input = in_img.handle; SDL_UnlockSpinlock(&V.lock);
        *err = L.libra.vk_filter_chain_frame(&s->vk, list, s->frame_count++, in_img, out_img, &vp, NULL, &fo);
        SDL_LockSpinlock(&V.lock); V.now = NULL; SDL_UnlockSpinlock(&V.lock);
        s->vkb->target(cmd, s->out_tex, false);
        return 1;
    }
#endif
#if defined(ROUTE_METAL)
    if (s->by == BY_METAL) {
        id<MTLCommandBuffer> list = (id<MTLCommandBuffer>)s->mtlb->command_buffer(cmd);
        id<MTLTexture> in_img = (id<MTLTexture>)s->mtlb->texture(in), out_img = (id<MTLTexture>)s->mtlb->texture(s->out_tex);
        if (!list || !in_img || !out_img) return 0;
        frame_mtl_opt_t fo;
        FRAME_OPTIONS(fo);
        *err = L.libra.mtl_filter_chain_frame(&s->mtl, list, s->frame_count++, in_img, out_img, &vp, NULL, &fo);
        return 1;
    }
#endif
    return 0;
}

/* Which route this device takes; 0 with the reason in why. */
static int route_of(SDL_GPUDevice *dev, const char *driver, char *why, size_t why_n)
{
    if (!driver) { snprintf(why, why_n, "RetroArch shaders need the graphics card, and this window is drawn without it"); return 0; }
#if defined(ROUTE_D3D12)
    if (!strcmp(driver, "direct3d12")) {
        if (L.device(dev)) return BY_D3D12;
        snprintf(why, why_n, "no Direct3D 12 device");
        return 0;
    }
#endif
#if defined(ROUTE_VULKAN)
    if (!strcmp(driver, "vulkan")) {
        if (SDL_GetPointerProperty(SDL_GetGPUDeviceProperties(dev), "F117.shader.vulkan", NULL)) return BY_VULKAN;
        snprintf(why, why_n, "this SDL has no shader bridge (build with the pinned SDL 3.4.8)");
        return 0;
    }
#endif
#if defined(ROUTE_METAL)
    if (!strcmp(driver, "metal")) {
        if (SDL_GetPointerProperty(SDL_GetGPUDeviceProperties(dev), "F117.shader.metal", NULL)) return BY_METAL;
        snprintf(why, why_n, "this SDL has no shader bridge (build with the pinned SDL 3.4.8)");
        return 0;
    }
#endif
    (void)dev;
    snprintf(why, why_n, "RetroArch shaders cannot be drawn with %s", driver);
    return 0;
}

int rashader_available(char *why, size_t why_n)
{
    const int ok = load();
    if (why && why_n) snprintf(why, why_n, "%s", L.why);
    return ok;
}

rashader *rashader_open(SDL_Renderer *ren, const char *preset_path, char *why, size_t why_n)
{
    char tmp[300];
    if (!why) { why = tmp; why_n = sizeof tmp; }
    if (!load()) { snprintf(why, why_n, "%s", L.why); return NULL; }
    SDL_GPUDevice *dev = ren ? SDL_GetGPURendererDevice(ren) : NULL;
    const char *driver = dev ? SDL_GetGPUDeviceDriver(dev) : NULL;
    const int by = route_of(dev, driver, why, why_n);
    if (!by) return NULL;
    libra_shader_preset_t preset = NULL;
    libra_error_t err = L.libra.preset_create(preset_path, &preset);
    if (err) { libra_why(err, "the preset did not load", why, why_n); return NULL; }
    rashader *s = (rashader *)SDL_calloc(1, sizeof *s);
    if (!s) { L.libra.preset_free(&preset); snprintf(why, why_n, "out of memory"); return NULL; }
    s->ren = ren; s->dev = dev; s->by = by;
#if defined(ROUTE_VULKAN)
    s->vkb = (const vulkan_bridge *)SDL_GetPointerProperty(SDL_GetGPUDeviceProperties(dev), "F117.shader.vulkan", NULL);
#endif
#if defined(ROUTE_METAL)
    s->mtlb = (const metal_bridge *)SDL_GetPointerProperty(SDL_GetGPUDeviceProperties(dev), "F117.shader.metal", NULL);
#endif
    s->times = SDL_getenv("F117_SHADER_TIMES") && SDL_atoi(SDL_getenv("F117_SHADER_TIMES")) > 0;
    snprintf(s->preset, sizeof s->preset, "%s", preset_path);
    libra_preset_param_list_t list;
    memset(&list, 0, sizeof list);
    if (!L.libra.preset_get_runtime_params(&preset, &list)) {
        s->params = list.length ? (rashader_param *)SDL_calloc((size_t)list.length, sizeof *s->params) : NULL;
        for (uint64_t i = 0; s->params && i < list.length; i++) {
            const libra_preset_param_t *q = &list.parameters[i];
            int seen = 0;       /* older versions name a parameter once for every pass that declares it */
            for (int k = 0; k < s->nparams && !seen; k++) seen = q->name && !strcmp(s->params[k].name, q->name);
            if (seen) continue;
            char *name = SDL_strdup(q->name ? q->name : "");
            if (!name) break;
            rashader_param *p = &s->params[s->nparams++];
            p->name = name;
            snprintf(p->desc, sizeof p->desc, "%s", q->description && q->description[0] ? q->description : p->name);
            p->initial = q->initial; p->minimum = q->minimum; p->maximum = q->maximum; p->step = q->step;
            /* older versions give the shader's own start value here, not the one the preset sets */
            libra_error_t e = L.libra.preset_get_param(&preset, name, &p->initial);
            if (e) L.libra.error_free(&e);
            p->value = p->initial;
        }
        L.libra.preset_free_runtime_params(list);
    }
    const uint64_t t0 = SDL_GetTicksNS();
    err = chain_create(s, &preset);              /* consumes the preset */
    if (err || !chain_there(s)) {
        libra_why(err, "the preset did not compile", why, why_n);
        for (int i = 0; i < s->nparams; i++) SDL_free(s->params[i].name);
        SDL_free(s->params);
        SDL_free(s);
        return NULL;
    }
    /* The game's picture is never interlaced, but presets that guess from the line count (CRT-Royale: 289 to 576 lines) would
     * light every other line of a 400-line virtual picture. Their switch starts off here; the player can still turn it on. */
    for (int i = 0; i < s->nparams; i++)
        if (!strcmp(s->params[i].name, "interlace_detect_toggle") && s->params[i].value != 0.0f &&
            !chain_set_param(s, s->params[i].name, 0.0f)) {
            s->params[i].value = s->params[i].initial = 0.0f;
            fprintf(stderr, "[shader] %s turned off: the game's picture is not interlaced\n", s->params[i].name);
        }
    s->passes = chain_passes(s);
    fprintf(stderr, "[shader] loaded %s: %d pass(es), %d parameters, compiled in %.0f ms (%s, %s)\n", runlog_path(preset_path), s->passes, s->nparams,
            (double)(SDL_GetTicksNS() - t0) / 1e6, driver, L.why);
    snprintf(why, why_n, "%d passes", s->passes);
    return s;
}

static void drop_output(rashader *s)
{
    if (s->out_view) { SDL_DestroyTexture(s->out_view); s->out_view = NULL; }
    if (s->out_tex) { SDL_ReleaseGPUTexture(s->dev, s->out_tex); s->out_tex = NULL; }
    s->out_w = s->out_h = 0;
}

static void drop_readback(rashader *s)
{
    if (s->rb) { SDL_ReleaseGPUTransferBuffer(s->dev, s->rb); s->rb = NULL; }
    s->rb_size = 0;
    SDL_free(s->read); s->read = NULL; s->read_cap = 0;
}

static void drop_input(rashader *s)
{
    if (s->in_buf) { SDL_ReleaseGPUTransferBuffer(s->dev, s->in_buf); s->in_buf = NULL; }
    if (s->in_tex) { SDL_ReleaseGPUTexture(s->dev, s->in_tex); s->in_tex = NULL; }
    s->in_w = s->in_h = 0;
}

void rashader_close(rashader *s)
{
    if (!s) return;
    /* librashader's per-frame resources may still be in use by queued GPU work */
    SDL_WaitForGPUIdle(s->dev);
    chain_free(s);
    drop_output(s);
    drop_input(s);
    drop_readback(s);
    for (int i = 0; i < RASHADER_LEVELS; i++) if (s->lv[i].t) SDL_ReleaseGPUTexture(s->dev, s->lv[i].t);
    for (int i = 0; i < s->nparams; i++) SDL_free(s->params[i].name);
    SDL_free(s->params);
    SDL_free(s);
}

static int fail(rashader *s, const char *what)
{
    if (!s->failed_logged) { s->failed_logged = 1; fprintf(stderr, "[shader] %s: %s (the plain picture is shown)\n", what, SDL_GetError()); }
    return 0;
}

static int ensure_input(rashader *s, int w, int h)
{
    if (s->in_tex && s->in_w == w && s->in_h == h) return 1;
    drop_input(s);
    SDL_GPUTextureCreateInfo ti;
    memset(&ti, 0, sizeof ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D; ti.format = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
    ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER; ti.width = (Uint32)w; ti.height = (Uint32)h;
    ti.layer_count_or_depth = 1; ti.num_levels = 1; ti.sample_count = SDL_GPU_SAMPLECOUNT_1;
    s->in_tex = SDL_CreateGPUTexture(s->dev, &ti);
    SDL_GPUTransferBufferCreateInfo bi;
    memset(&bi, 0, sizeof bi);
    bi.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD; bi.size = (Uint32)w * (Uint32)h * 4u;
    s->in_buf = SDL_CreateGPUTransferBuffer(s->dev, &bi);
    if (!s->in_tex || !s->in_buf) { drop_input(s); return fail(s, "the shader's input texture"); }
    s->in_w = w; s->in_h = h;
    return 1;
}

static int ensure_output(rashader *s, int w, int h)
{
    if (s->out_tex && s->out_w == w && s->out_h == h) return 1;
    if (s->out_tex) SDL_WaitForGPUIdle(s->dev);     /* the renderer may still draw the old one */
    drop_output(s);
    SDL_GPUTextureCreateInfo ti;
    memset(&ti, 0, sizeof ti);
    ti.type = SDL_GPU_TEXTURETYPE_2D; ti.format = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
    ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET; ti.width = (Uint32)w; ti.height = (Uint32)h;
    ti.layer_count_or_depth = 1; ti.num_levels = 1; ti.sample_count = SDL_GPU_SAMPLECOUNT_1;
    s->out_tex = SDL_CreateGPUTexture(s->dev, &ti);
    if (!s->out_tex) return fail(s, "the shader's output texture");
    SDL_PropertiesID p = SDL_CreateProperties();
    SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, SDL_PIXELFORMAT_ARGB8888);
    SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_ACCESS_NUMBER, SDL_TEXTUREACCESS_STATIC);
    SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, w);
    SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, h);
    SDL_SetPointerProperty(p, SDL_PROP_TEXTURE_CREATE_GPU_TEXTURE_POINTER, s->out_tex);
    s->out_view = SDL_CreateTextureWithProperties(s->ren, p);
    SDL_DestroyProperties(p);
    if (!s->out_view) { drop_output(s); return fail(s, "the shader's output view"); }
    SDL_SetTextureScaleMode(s->out_view, SDL_SCALEMODE_NEAREST);    /* drawn 1:1 */
    s->out_w = w; s->out_h = h;
    return 1;
}

/* The virtual-resolution chain: successive 2x linear blits are exact box filters, the last one a smaller step. Returns the
 * texture the preset reads (a texture of this module's, never the caller's) and its size. */
static SDL_GPUTexture *virtual_source(rashader *s, SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *src, int sw, int sh, int *ow, int *oh)
{
    int th = s->virt_h > 0 && s->virt_h < sh ? s->virt_h : sh;
    int tw = (int)SDL_lroundf((float)th * (float)sw / (float)sh);
    if (tw < 1) tw = 1;
    SDL_GPUTexture *cur = src;
    int cw = sw, ch = sh, level = 0;
    while (cw != tw || ch != th) {
        int nw = cw / 2 >= tw ? cw / 2 : tw, nh = ch / 2 >= th ? ch / 2 : th;
        if (level >= RASHADER_LEVELS) break;
        if (!s->lv[level].t || s->lv[level].w != nw || s->lv[level].h != nh) {
            if (s->lv[level].t) { SDL_WaitForGPUIdle(s->dev); SDL_ReleaseGPUTexture(s->dev, s->lv[level].t); }
            SDL_GPUTextureCreateInfo ti;
            memset(&ti, 0, sizeof ti);
            ti.type = SDL_GPU_TEXTURETYPE_2D; ti.format = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
            ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET; ti.width = (Uint32)nw; ti.height = (Uint32)nh;
            ti.layer_count_or_depth = 1; ti.num_levels = 1; ti.sample_count = SDL_GPU_SAMPLECOUNT_1;
            s->lv[level].t = SDL_CreateGPUTexture(s->dev, &ti);
            s->lv[level].w = nw; s->lv[level].h = nh;
            if (!s->lv[level].t) return NULL;
        }
        SDL_GPUBlitInfo bi;
        memset(&bi, 0, sizeof bi);
        bi.source.texture = cur; bi.source.w = (Uint32)cw; bi.source.h = (Uint32)ch;
        bi.destination.texture = s->lv[level].t; bi.destination.w = (Uint32)nw; bi.destination.h = (Uint32)nh;
        bi.load_op = SDL_GPU_LOADOP_DONT_CARE; bi.filter = SDL_GPU_FILTER_LINEAR;
        SDL_BlitGPUTexture(cmd, &bi);
        cur = s->lv[level].t; cw = nw; ch = nh; level++;
    }
    *ow = cw; *oh = ch;
    return cur;
}

/* Run the preset on `in` (a texture of this module's, in_w x in_h) into the output; the command buffer is submitted here. */
static SDL_Texture *run_chain(rashader *s, SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *in, int in_w, int in_h, int out_w, int out_h)
{
    const uint64_t now = SDL_GetTicksNS();
    const uint32_t delta = s->last_ns ? (uint32_t)((now - s->last_ns) / 1000000ull) : 0;    /* milliseconds */
    s->last_ns = now;
    libra_error_t err = NULL;
    const int there = chain_frame(s, cmd, in, in_w, in_h, out_w, out_h, delta, &err);
    if (s->times) {
        const uint64_t t0 = SDL_GetTicksNS();
        SDL_SubmitGPUCommandBuffer(cmd);
        SDL_WaitForGPUIdle(s->dev);
        times_add(&s->tm.preset, &s->tm.preset_max, ms_since(t0));
        s->tm.n++; s->tm.out_w = out_w; s->tm.out_h = out_h;
        times_report(s);
    } else SDL_SubmitGPUCommandBuffer(cmd);
    if (err || !there) {
        if (!s->failed_logged) {
            char why[300];
            if (err) libra_why(err, "the preset's frame failed", why, sizeof why);
            else snprintf(why, sizeof why, "the bridge returned no native objects");
            s->failed_logged = 1;
            fprintf(stderr, "[shader] %s (the plain picture is shown)\n", why);
        }
        return NULL;
    }
    return s->out_view;
}

SDL_Texture *rashader_frame(rashader *s, const uint32_t *xrgb, int w, int h, int out_w, int out_h)
{
    if (!s || !xrgb || w <= 0 || h <= 0 || out_w <= 0 || out_h <= 0) return NULL;
    if (!ensure_input(s, w, h) || !ensure_output(s, out_w, out_h)) return NULL;
    if (s->times) SDL_WaitForGPUIdle(s->dev);    /* measuring: the renderer's earlier work is not counted as ours */
    const uint64_t t_cpu = SDL_GetTicksNS();
    uint32_t *dst = (uint32_t *)SDL_MapGPUTransferBuffer(s->dev, s->in_buf, true);
    if (!dst) { fail(s, "the shader's upload"); return NULL; }
    const size_t n = (size_t)w * h;
    for (size_t i = 0; i < n; i++) dst[i] = xrgb[i] | 0xFF000000u;    /* XRGB has no alpha; presets may read it */
    SDL_UnmapGPUTransferBuffer(s->dev, s->in_buf);
    if (s->times) times_add(&s->tm.cpu, &s->tm.cpu_max, ms_since(t_cpu));
    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(s->dev);   /* its own: librashader binds its own descriptor heaps */
    if (!cmd) { fail(s, "the shader's command buffer"); return NULL; }
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureTransferInfo src; memset(&src, 0, sizeof src);
    src.transfer_buffer = s->in_buf; src.pixels_per_row = (Uint32)w; src.rows_per_layer = (Uint32)h;
    SDL_GPUTextureRegion reg; memset(&reg, 0, sizeof reg);
    reg.texture = s->in_tex; reg.w = (Uint32)w; reg.h = (Uint32)h; reg.d = 1;
    SDL_UploadToGPUTexture(cp, &src, &reg, false);
    SDL_EndGPUCopyPass(cp);
    int vw = w, vh = h;
    SDL_GPUTexture *in = virtual_source(s, cmd, s->in_tex, w, h, &vw, &vh);
    if (!in) { SDL_SubmitGPUCommandBuffer(cmd); fail(s, "the shader's virtual picture"); return NULL; }
    if (s->times) {
        times_add(&s->tm.prep, &s->tm.prep_max, times_split(s, &cmd));
        s->tm.in_w = w; s->tm.in_h = h; s->tm.v_w = vw; s->tm.v_h = vh;
        if (!cmd) { fail(s, "the shader's command buffer"); return NULL; }
    }
    return run_chain(s, cmd, in, vw, vh, out_w, out_h);
}

SDL_Texture *rashader_frame_gpu(rashader *s, SDL_Texture *picture, int w, int h, int out_w, int out_h)
{
    if (!s || !picture || w <= 0 || h <= 0 || out_w <= 0 || out_h <= 0) return NULL;
    SDL_GPUTexture *src = (SDL_GPUTexture *)SDL_GetPointerProperty(SDL_GetTextureProperties(picture), SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, NULL);
    if (!src || !ensure_output(s, out_w, out_h)) return NULL;
    if (s->times) SDL_WaitForGPUIdle(s->dev);
    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(s->dev);
    if (!cmd) { fail(s, "the shader's command buffer"); return NULL; }
    int vw = w, vh = h;
    SDL_GPUTexture *in = NULL;
    /* always through a texture of this module's: the preset needs its input in a state only a texture of ours is known to be in */
    in = virtual_source(s, cmd, src, w, h, &vw, &vh);
    if (in == src) {   /* no step was needed: copy once */
        SDL_GPUBlitInfo bi; memset(&bi, 0, sizeof bi);
        if (!s->lv[0].t || s->lv[0].w != w || s->lv[0].h != h) {
            if (s->lv[0].t) { SDL_WaitForGPUIdle(s->dev); SDL_ReleaseGPUTexture(s->dev, s->lv[0].t); }
            SDL_GPUTextureCreateInfo ti; memset(&ti, 0, sizeof ti);
            ti.type = SDL_GPU_TEXTURETYPE_2D; ti.format = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
            ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET; ti.width = (Uint32)w; ti.height = (Uint32)h;
            ti.layer_count_or_depth = 1; ti.num_levels = 1; ti.sample_count = SDL_GPU_SAMPLECOUNT_1;
            s->lv[0].t = SDL_CreateGPUTexture(s->dev, &ti); s->lv[0].w = w; s->lv[0].h = h;
        }
        if (s->lv[0].t) {
            bi.source.texture = src; bi.source.w = (Uint32)w; bi.source.h = (Uint32)h;
            bi.destination.texture = s->lv[0].t; bi.destination.w = (Uint32)w; bi.destination.h = (Uint32)h;
            bi.load_op = SDL_GPU_LOADOP_DONT_CARE; bi.filter = SDL_GPU_FILTER_NEAREST;
            SDL_BlitGPUTexture(cmd, &bi);
            in = s->lv[0].t;
        } else in = NULL;
    }
    if (!in) { SDL_SubmitGPUCommandBuffer(cmd); fail(s, "the shader's virtual picture"); return NULL; }
    if (s->times) {
        times_add(&s->tm.prep, &s->tm.prep_max, times_split(s, &cmd));
        s->tm.in_w = w; s->tm.in_h = h; s->tm.v_w = vw; s->tm.v_h = vh;
        if (!cmd) { fail(s, "the shader's command buffer"); return NULL; }
    }
    return run_chain(s, cmd, in, vw, vh, out_w, out_h);
}

void rashader_set_virtual_lines(rashader *s, int lines) { if (s) s->virt_h = lines > 0 ? lines : 0; }

int rashader_param_count(const rashader *s) { return s ? s->nparams : 0; }
const rashader_param *rashader_param_at(const rashader *s, int i) { return s && i >= 0 && i < s->nparams ? &s->params[i] : NULL; }

int rashader_set_param(rashader *s, int i, float value)
{
    if (!s || i < 0 || i >= s->nparams) return 0;
    rashader_param *p = &s->params[i];
    if (p->maximum > p->minimum) { if (value < p->minimum) value = p->minimum; if (value > p->maximum) value = p->maximum; }
    if (value == p->value) return 0;
    libra_error_t err = chain_set_param(s, p->name, value);
    if (err) {
        char why[300];
        libra_why(err, p->name, why, sizeof why);
        fprintf(stderr, "[shader] a parameter was not set: %s\n", why);
        return 0;
    }
    p->value = value;
    return 1;
}

int rashader_set_param_named(rashader *s, const char *name, float value)
{
    for (int i = 0; s && name && i < s->nparams; i++)
        if (!strcmp(s->params[i].name, name)) return rashader_set_param(s, i, value);
    return 0;
}

int rashader_pass_count(const rashader *s) { return s ? s->passes : 0; }
const char *rashader_preset(const rashader *s) { return s ? s->preset : ""; }

int rashader_read(rashader *s, const uint32_t **px, int *w, int *h)
{
    if (!s || !s->out_tex || !px || !w || !h) return 0;
    const uint32_t size = (uint32_t)s->out_w * (uint32_t)s->out_h * 4u;
    if (s->rb_size != size) {
        if (s->rb) SDL_ReleaseGPUTransferBuffer(s->dev, s->rb);
        SDL_GPUTransferBufferCreateInfo bi;
        memset(&bi, 0, sizeof bi);
        bi.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD; bi.size = size;
        s->rb = SDL_CreateGPUTransferBuffer(s->dev, &bi);
        s->rb_size = s->rb ? size : 0;
        if (!s->rb) return 0;
    }
    if (s->read_cap < (size_t)size / 4) {
        SDL_free(s->read);
        s->read = (uint32_t *)SDL_malloc(size);
        s->read_cap = s->read ? size / 4 : 0;
        if (!s->read) return 0;
    }
    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(s->dev);
    if (!cmd) return 0;
    SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureRegion reg; memset(&reg, 0, sizeof reg);
    reg.texture = s->out_tex; reg.w = (Uint32)s->out_w; reg.h = (Uint32)s->out_h; reg.d = 1;
    SDL_GPUTextureTransferInfo dst; memset(&dst, 0, sizeof dst);
    dst.transfer_buffer = s->rb; dst.pixels_per_row = (Uint32)s->out_w; dst.rows_per_layer = (Uint32)s->out_h;
    SDL_DownloadFromGPUTexture(cp, &reg, &dst);
    SDL_EndGPUCopyPass(cp);
    SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    if (!fence) return 0;
    SDL_WaitForGPUFences(s->dev, true, &fence, 1);
    SDL_ReleaseGPUFence(s->dev, fence);
    const uint32_t *src = (const uint32_t *)SDL_MapGPUTransferBuffer(s->dev, s->rb, false);
    if (!src) return 0;
    const size_t n = (size_t)s->out_w * s->out_h;
    for (size_t i = 0; i < n; i++) s->read[i] = src[i] & 0xFFFFFFu;
    SDL_UnmapGPUTransferBuffer(s->dev, s->rb);
    *px = s->read; *w = s->out_w; *h = s->out_h;
    return 1;
}

#else   /* no way of drawing that librashader could use: an SDL that is not the one built in has no bridge */
struct rashader { int unused; };
int rashader_available(char *why, size_t why_n) { if (why && why_n) snprintf(why, why_n, "this build has no RetroArch shaders: it uses the system's SDL (docs/linux-macos.md)"); return 0; }
rashader *rashader_open(SDL_Renderer *ren, const char *p, char *why, size_t n) { (void)ren; (void)p; rashader_available(why, n); return NULL; }
void rashader_close(rashader *s) { (void)s; }
SDL_Texture *rashader_frame(rashader *s, const uint32_t *x, int w, int h, int ow, int oh) { (void)s; (void)x; (void)w; (void)h; (void)ow; (void)oh; return NULL; }
SDL_Texture *rashader_frame_gpu(rashader *s, SDL_Texture *p, int w, int h, int ow, int oh) { (void)s; (void)p; (void)w; (void)h; (void)ow; (void)oh; return NULL; }
void rashader_set_virtual_lines(rashader *s, int lines) { (void)s; (void)lines; }
int rashader_param_count(const rashader *s) { (void)s; return 0; }
const rashader_param *rashader_param_at(const rashader *s, int i) { (void)s; (void)i; return NULL; }
int rashader_set_param(rashader *s, int i, float v) { (void)s; (void)i; (void)v; return 0; }
int rashader_set_param_named(rashader *s, const char *n, float v) { (void)s; (void)n; (void)v; return 0; }
int rashader_pass_count(const rashader *s) { (void)s; return 0; }
int rashader_read(rashader *s, const uint32_t **px, int *w, int *h) { (void)s; (void)px; (void)w; (void)h; return 0; }
const char *rashader_preset(const rashader *s) { (void)s; return ""; }
#endif
