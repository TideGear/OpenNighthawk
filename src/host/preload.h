/* preload.h - what a flight needs from the disk, in memory before it is needed (R192).
 *
 * The system brings a program into memory in pieces, each when its code first runs, and may drop a piece that has not run for long. On a hard disk one
 * piece takes 10 to 20 ms: a routine that runs for the first time in mid-flight then makes one picture late. The game's own reads are the same: it
 * loads the picture of a cockpit view from its file at every change of view. A thread of its own therefore goes through the program, the libraries
 * beside it and the game's pictures and models when the game starts, and again every PRELOAD_EVERY ms, which costs next to nothing when all is there. */
#ifndef PRELOAD_H
#define PRELOAD_H
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

#define PRELOAD_EVERY 180000                 /* ms between two rounds */
#define PRELOAD_FILE_MAX (1024 * 1024)       /* no file of the game's that a flight reads is this large */
typedef struct {
    SDL_Thread *thread;
    SDL_Semaphore *quit;
    char data[800];                          /* the game's folder, ending with a separator; empty: none */
    SDL_AtomicInt rounds, stop;              /* rounds finished; the game is closing */
    size_t program, game;                    /* bytes gone through in the last round */
    double ms;                               /* and how long it took */
} preload;

/* A file of the game's that it opens during a flight: pictures, models and the speech table. */
static int preload_wanted(const char *name)
{
    const char *dot = strrchr(name, '.');
    return dot && (!SDL_strcasecmp(dot, ".pic") || !SDL_strncasecmp(dot, ".3d", 3) || !SDL_strcasecmp(dot, ".117"));
}
static size_t preload_read(preload *p, const char *path, long most)      /* most: bytes, 0 for no limit */
{
    char buf[65536];
    size_t n, all = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    if (!most || (!fseek(f, 0, SEEK_END) && ftell(f) <= most && !fseek(f, 0, SEEK_SET)))
        while (!SDL_GetAtomicInt(&p->stop) && (n = fread(buf, 1, sizeof buf, f)) > 0) all += n;
    fclose(f);
    return all;
}
static SDL_EnumerationResult SDLCALL preload_file(void *u, const char *dir, const char *name)
{
    preload *p = (preload *)u;
    char path[1200];
    if (preload_wanted(name) && snprintf(path, sizeof path, "%s%s", dir, name) < (int)sizeof path) p->game += preload_read(p, path, PRELOAD_FILE_MAX);
    return SDL_GetAtomicInt(&p->stop) ? SDL_ENUM_SUCCESS : SDL_ENUM_CONTINUE;
}

#ifdef _WIN32
/* Every page of a loaded module that can be read; the bytes. */
static size_t preload_module(preload *p, const unsigned char *base)
{
    MEMORY_BASIC_INFORMATION r;
    size_t all = 0;
    for (const unsigned char *at = base; VirtualQuery(at, &r, sizeof r) == sizeof r && r.AllocationBase == (void *)base; at = (const unsigned char *)r.BaseAddress + r.RegionSize) {
        if (r.State != MEM_COMMIT || (r.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(r.Protect & 0xFF)) continue;
        const volatile unsigned char *b = (const volatile unsigned char *)r.BaseAddress;
        for (size_t k = 0; k < r.RegionSize; k += 4096) {
            if (!(k & 0xFFFFF) && SDL_GetAtomicInt(&p->stop)) return all;
            (void)b[k];
        }
        all += r.RegionSize;
    }
    return all;
}
static size_t preload_program(preload *p)
{
    HMODULE mod[512];
    DWORD need = 0;
    wchar_t own[1024], path[1024];
    const DWORD n = GetModuleFileNameW(NULL, own, 1024);
    size_t dir = n < 1024 ? n : 0, all = 0;
    while (dir && own[dir - 1] != L'\\') dir--;              /* the program's folder: the libraries in it are the game's own */
    if (!K32EnumProcessModules(GetCurrentProcess(), mod, sizeof mod, &need)) return preload_module(p, (const unsigned char *)GetModuleHandleW(NULL));
    for (DWORD i = 0; i < need / sizeof mod[0] && i < 512; i++) {
        const DWORD k = GetModuleFileNameW(mod[i], path, 1024);
        if (mod[i] == GetModuleHandleW(NULL) || (dir && k > dir && k < 1024 && !_wcsnicmp(path, own, dir))) all += preload_module(p, (const unsigned char *)mod[i]);
    }
    return all;
}
#else
static size_t preload_program(preload *p)    /* read as a file: the system then has its pages at hand */
{
    char own[1200];
#ifdef __APPLE__
    uint32_t n = sizeof own;
    if (_NSGetExecutablePath(own, &n)) return 0;
#else
    snprintf(own, sizeof own, "/proc/self/exe");
#endif
    return preload_read(p, own, 0);
}
#endif

static int SDLCALL preload_main(void *u)
{
    preload *p = (preload *)u;
    do {
        const Uint64 t0 = SDL_GetTicksNS();
        p->program = preload_program(p);
        p->game = 0;
        if (p->data[0]) SDL_EnumerateDirectory(p->data, preload_file, p);
        p->ms = (double)(SDL_GetTicksNS() - t0) / 1e6;
        SDL_AddAtomicInt(&p->rounds, 1);
    } while (!SDL_WaitSemaphoreTimeout(p->quit, PRELOAD_EVERY));
    return 0;
}
static int preload_start(preload *p, const char *data)
{
    const size_t n = data ? strlen(data) : 0;
    memset(p, 0, sizeof *p);
    if (n && n + 2 < sizeof p->data) snprintf(p->data, sizeof p->data, "%s%s", data, data[n - 1] == '/' || data[n - 1] == '\\' ? "" : "/");
    p->quit = SDL_CreateSemaphore(0);
    p->thread = p->quit ? SDL_CreateThread(preload_main, "preload", p) : NULL;
    return p->thread != NULL;
}
static void preload_stop(preload *p)
{
    if (!p->thread) return;
    SDL_SetAtomicInt(&p->stop, 1);
    SDL_SignalSemaphore(p->quit);
    SDL_WaitThread(p->thread, NULL);
    SDL_DestroySemaphore(p->quit);
    p->thread = NULL;
}
#endif
