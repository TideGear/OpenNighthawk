/* runlog.c - the runtime log's description of the computer (see runlog.h). */
#ifndef _WIN32
#define _GNU_SOURCE 1              /* sigaction, uname, fstat beside -std=c11 */
#define _DARWIN_C_SOURCE 1
#endif
#include "runlog.h"

#include "config.h"
#include "hostfiles.h"
#include "tls.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <signal.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <unistd.h>
#ifdef __APPLE__
#include <sys/sysctl.h>
#endif
#ifdef __has_include
#if __has_include(<execinfo.h>)
#include <execinfo.h>
#define HAVE_BACKTRACE 1
#endif
#endif
#endif
#if defined(__x86_64__) && !defined(_MSC_VER)
#include <cpuid.h>
#elif defined(_M_X64)
#include <intrin.h>
#endif

char *runlog_private(char *out, size_t cap, const char *text, const char *home)
{
    size_t n = home ? strlen(home) : 0, o = 0;
    while (n && (home[n - 1] == '/' || home[n - 1] == '\\')) n--;
    if (n < 4) n = 0;                                           /* "/" or "C:\" is nobody's folder */
    while (*text && o + 1 < cap) {
        if (n && !SDL_strncasecmp(text, home, n) && (!text[n] || strchr("/\\\";,", text[n]))) { out[o++] = '~'; text += n; }
        else out[o++] = *text++;
    }
    if (cap) out[o] = 0;
    return out;
}

static const char *home_folder(void)
{
#ifdef _WIN32
    return getenv("USERPROFILE");
#else
    return getenv("HOME");
#endif
}

const char *runlog_path(const char *path)
{
    static F117_TLS char text[4][1200];
    static F117_TLS unsigned at;
    return runlog_private(text[at++ & 3], sizeof text[0], path ? path : "", home_folder());
}

/* The first line of a small file (or, with a key, what follows the key on its line), without quotes. 0: not there. */
#ifndef _WIN32
static int file_value(const char *path, const char *key, char *out, size_t cap)
{
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    char line[512];
    int found = 0;
    while (!found && fgets(line, sizeof line, f)) {
        if (strncmp(line, key, strlen(key))) continue;
        char *v = line + strlen(key);
        while (*v == ' ' || *v == '\t' || *v == ':' || *v == '=' || *v == '"') v++;
        v[strcspn(v, "\"\r\n")] = 0;
        snprintf(out, cap, "%s", v);
        found = 1;
    }
    fclose(f);
    return found;
}
#endif

static void system_name(char *out, size_t cap)
{
#ifdef _WIN32
    typedef LONG (WINAPI *version_fn)(OSVERSIONINFOW *);
    OSVERSIONINFOW v;
    memset(&v, 0, sizeof v);
    v.dwOSVersionInfoSize = sizeof v;
    const HMODULE nt = GetModuleHandleA("ntdll.dll");
    const version_fn get = nt ? (version_fn)(void *)GetProcAddress(nt, "RtlGetVersion") : NULL;      /* GetVersionEx answers for the program's manifest */
    if (!get || get(&v)) { snprintf(out, cap, "Windows"); return; }
    const HMODULE wine = nt && GetProcAddress(nt, "wine_get_version") ? nt : NULL;
    snprintf(out, cap, "Windows %lu%s (build %lu)%s", v.dwMajorVersion == 10 && v.dwBuildNumber >= 22000 ? 11ul : (unsigned long)v.dwMajorVersion,
             v.dwMinorVersion ? ".x" : "", (unsigned long)v.dwBuildNumber, wine ? ", through Wine" : "");
#elif defined(__APPLE__)
    char version[64] = "?", model[128] = "?";
    size_t n = sizeof version;
    sysctlbyname("kern.osproductversion", version, &n, NULL, 0);
    n = sizeof model;
    sysctlbyname("hw.model", model, &n, NULL, 0);
    snprintf(out, cap, "macOS %s, %s", version, model);
#else
    char name[200] = "Linux";
    struct utsname u;
    if (!file_value("/etc/os-release", "PRETTY_NAME=", name, sizeof name)) snprintf(name, sizeof name, "Linux");
    if (uname(&u)) snprintf(out, cap, "%s", name);
    else snprintf(out, cap, "%s, kernel %s %s", name, u.release, u.machine);
#endif
}

static void processor_name(char *out, size_t cap)
{
    snprintf(out, cap, "unknown processor");
#if defined(__APPLE__)
    size_t n = cap;
    sysctlbyname("machdep.cpu.brand_string", out, &n, NULL, 0);
#elif defined(__x86_64__) || defined(_M_X64)
    unsigned r[12];
    memset(r, 0, sizeof r);
#ifdef _MSC_VER
    int top[4];
    __cpuid(top, (int)0x80000000u);
    if ((unsigned)top[0] < 0x80000004u) return;
    for (int i = 0; i < 3; i++) __cpuid((int *)r + 4 * i, (int)(0x80000002u + (unsigned)i));
#else
    for (unsigned i = 0; i < 3; i++) if (!__get_cpuid(0x80000002u + i, r + 4 * i, r + 4 * i + 1, r + 4 * i + 2, r + 4 * i + 3)) return;
#endif
    char name[49];
    memcpy(name, r, 48);
    name[48] = 0;
    char *p = name;
    while (*p == ' ') p++;
    for (size_t n = strlen(p); n && p[n - 1] == ' '; n--) p[n - 1] = 0;
    if (*p) snprintf(out, cap, "%s", p);
#elif !defined(_WIN32)
    if (!file_value("/proc/cpuinfo", "model name", out, cap)) file_value("/proc/cpuinfo", "Model", out, cap);
#endif
}

void runlog_system(FILE *f, const char *base_dir)
{
    char path[1100], text[256];
    snprintf(path, sizeof path, "%ssource-version.txt", base_dir ? base_dir : "");
    long long when = 0;
    char id[41] = "";
    char *v = (char *)SDL_LoadFile(path, NULL);
    if (v && sscanf(v, "%lld %40[0-9a-f]", &when, id) != 2) id[0] = 0;
    SDL_free(v);
    if (id[0]) {
        const time_t t = (time_t)when;
        const struct tm *g = gmtime(&t);
        fprintf(f, "[system] OpenNighthawk source of %04d-%02d-%02d, commit %.12s\n", g ? g->tm_year + 1900 : 0, g ? g->tm_mon + 1 : 0, g ? g->tm_mday : 0, id);
    } else {                                                        /* a developer's build: its file's date (__DATE__ is an error to Zig, which setup uses) */
        SDL_PathInfo info;
        SDL_DateTime d;
#ifdef _WIN32
        snprintf(path, sizeof path, "%sf117a.exe", base_dir ? base_dir : "");
#else
        snprintf(path, sizeof path, "%sf117a", base_dir ? base_dir : "");
#endif
        if (SDL_GetPathInfo(path, &info) && SDL_TimeToDateTime(info.modify_time, &d, true))
            fprintf(f, "[system] OpenNighthawk, built %04d-%02d-%02d %02d:%02d without a version\n", d.year, d.month, d.day, d.hour, d.minute);
        else fprintf(f, "[system] OpenNighthawk, built without a version\n");
    }
    system_name(text, sizeof text);
    fprintf(f, "[system] %s\n", text);
    processor_name(text, sizeof text);
    const int sdl = SDL_GetVersion();
    fprintf(f, "[system] %s, %d threads, %d MB memory; SDL %d.%d.%d\n", text, SDL_GetNumLogicalCPUCores(), SDL_GetSystemRAM(),
            SDL_VERSIONNUM_MAJOR(sdl), SDL_VERSIONNUM_MINOR(sdl), SDL_VERSIONNUM_MICRO(sdl));
}

void runlog_options(FILE *f, int argc, char **argv)
{
    char text[1200];
    fprintf(f, "[options]");
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--fix") && i + 1 < argc) {               /* the settings file's many fixes as one list */
            fprintf(f, " --fix %s", argv[++i]);
            while (i + 2 < argc && !strcmp(argv[i + 1], "--fix")) { fprintf(f, ",%s", argv[i + 2]); i += 2; }
        } else if (!strcmp(argv[i], CONFIG_CLI_MARK)) { if (i + 1 < argc) fprintf(f, " | command line:"); }
        else fprintf(f, strchr(argv[i], ' ') ? " \"%s\"" : " %s", runlog_private(text, sizeof text, argv[i], home_folder()));
    fputc('\n', f);
}

void runlog_display(FILE *f, SDL_Window *win, SDL_Renderer *ren)
{
    const char *video = SDL_GetCurrentVideoDriver();
    int n = 0;
    SDL_DisplayID *ids = SDL_GetDisplays(&n);
    const SDL_DisplayID ours = SDL_GetDisplayForWindow(win);
    for (int i = 0; ids && i < n; i++) {
        const SDL_DisplayMode *m = SDL_GetDesktopDisplayMode(ids[i]);
        const char *name = SDL_GetDisplayName(ids[i]);
        if (m) fprintf(f, "[display] %s: %dx%d, %.2f Hz, scale %.2f%s\n", name ? name : "?", (int)((float)m->w * m->pixel_density), (int)((float)m->h * m->pixel_density),
                       m->refresh_rate, SDL_GetDisplayContentScale(ids[i]), ids[i] == ours ? " (the game's)" : "");
    }
    SDL_free(ids);
#ifdef __linux__
    const char *desktop = getenv("XDG_CURRENT_DESKTOP"), *session = getenv("XDG_SESSION_TYPE");
    fprintf(f, "[display] desktop %s, session %s\n", desktop && *desktop ? desktop : "?", session && *session ? session : "?");
#endif
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(win, &w, &h);
    const char *renderer = SDL_GetRendererName(ren);
    fprintf(f, "[display] window %dx%d%s through %s; picture drawn by \"%s\"", w, h, SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN ? " (full screen)" : "",
            video ? video : "?", renderer ? renderer : "?");
    SDL_GPUDevice *dev = SDL_GetGPURendererDevice(ren);
    if (dev) {
        const char *api = SDL_GetGPUDeviceDriver(dev);
        const SDL_PropertiesID p = SDL_GetGPUDeviceProperties(dev);
        fprintf(f, " with %s on %s, driver %s %s", api ? api : "?", SDL_GetStringProperty(p, SDL_PROP_GPU_DEVICE_NAME_STRING, "?"),
                SDL_GetStringProperty(p, SDL_PROP_GPU_DEVICE_DRIVER_NAME_STRING, ""), SDL_GetStringProperty(p, SDL_PROP_GPU_DEVICE_DRIVER_VERSION_STRING, "?"));
        /* tools/sdl-vulkan-wait.inc and sdl-metal-wait.inc; Direct3D 12 always has its own way */
        if (SDL_HasProperty(p, "F117.present.wait")) fprintf(f, "; %s", SDL_GetBooleanProperty(p, "F117.present.wait", false) ? "waits for each picture to be shown (short delay)" : "cannot tell when a picture is shown (longer delay)");
    }
    fputc('\n', f);
}

#ifndef _WIN32
static int g_own_log;
int runlog_is_own(void) { return g_own_log; }

void runlog_open(const char *base_dir, int argc, char **argv)
{
    struct stat st;
    if (!fstat(STDERR_FILENO, &st) && (S_ISREG(st.st_mode) || S_ISFIFO(st.st_mode))) return;      /* a script takes the output */
    const int terminal = isatty(STDERR_FILENO);
    char dir[900], path[1100];
    snprintf(dir, sizeof dir, "%slogs", base_dir);
    if (!SDL_CreateDirectory(dir)) return;
    int n = 0;
    char **names = SDL_GlobDirectory(dir, "f117a-*.log", 0, &n);
    int *old = names && n > 0 ? (int *)malloc(sizeof(int) * (size_t)n) : NULL;
    const int drop = old ? hostlog_old((const char *const *)names, n, HOSTLOG_KEEP, old) : 0;
    for (int i = 0; i < drop; i++) { snprintf(path, sizeof path, "%s/%s", dir, names[old[i]]); SDL_RemovePath(path); }
    free(old);
    SDL_free(names);
    const time_t now = time(NULL);
    const struct tm *t = localtime(&now);
    if (!t) return;
    char name[64];
    hostlog_name(name, sizeof name, t->tm_year + 1900, t->tm_mon + 1, t->tm_mday, t->tm_hour, t->tm_min, t->tm_sec);
    snprintf(path, sizeof path, "%s/%s", dir, name);
    for (int k = 2; SDL_GetPathInfo(path, NULL) && k < 50; k++)     /* two starts in one second */
        snprintf(path, sizeof path, "%s/%.*s-%d.log", dir, (int)strlen(name) - 4, name, k);
    FILE *test = fopen(path, "a");                                  /* a folder that cannot be written keeps the output where it is */
    if (!test) return;
    fclose(test);
    if (terminal) fprintf(stderr, "OpenNighthawk writes its log to %s\n", path);
    if (!freopen(path, "a", stderr)) return;
    g_own_log = 1;
    setvbuf(stderr, NULL, _IONBF, 0);                               /* a crash report must reach the file */
    if (freopen(path, "a", stdout)) setvbuf(stdout, NULL, _IONBF, 0);
    fprintf(stderr, "OpenNighthawk runtime log, started %04d-%02d-%02d %02d:%02d:%02d\ncommand line:", t->tm_year + 1900, t->tm_mon + 1, t->tm_mday, t->tm_hour, t->tm_min, t->tm_sec);
    char text[1200];
    for (int i = 0; i < argc; i++) fprintf(stderr, " %s", runlog_private(text, sizeof text, argv[i], home_folder()));
    fputc('\n', stderr);
}

/* Only what is allowed in a signal handler: write, and backtrace_symbols_fd, which allocates nothing once backtrace has been called. */
static void crash_signal(int sig, siginfo_t *info, void *context)
{
    (void)context;
    char line[96];
    size_t n = 0;
    const char *head = "[crash] signal ", *mid = " at address 0x";
    while (*head) line[n++] = *head++;
    if (sig >= 10) line[n++] = (char)('0' + sig / 10 % 10);
    line[n++] = (char)('0' + sig % 10);
    while (*mid) line[n++] = *mid++;
    const uintptr_t a = (uintptr_t)info->si_addr;
    for (int s = 60; s >= 0; s -= 4) line[n++] = "0123456789abcdef"[(a >> s) & 15];
    line[n++] = '\n';
    if (write(STDERR_FILENO, line, n) < 0) { /* nothing to be done */ }
#ifdef HAVE_BACKTRACE
    void *frames[32];
    backtrace_symbols_fd(frames, backtrace(frames, 32), STDERR_FILENO);
#endif
    raise(sig);                                                     /* SA_RESETHAND: this time the system's own end */
}

void runlog_crash_handler(void)
{
#ifdef HAVE_BACKTRACE
    void *first[2];
    (void)backtrace(first, 2);                                      /* loads what it needs now, not in the handler */
#endif
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = crash_signal;
    sa.sa_flags = SA_SIGINFO | (int)SA_RESETHAND;
    sigemptyset(&sa.sa_mask);
    const int signals[] = { SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT };
    for (size_t i = 0; i < sizeof signals / sizeof signals[0]; i++) sigaction(signals[i], &sa, NULL);
}
#endif
