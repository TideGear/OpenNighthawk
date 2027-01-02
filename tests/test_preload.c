/* test_preload.c - the thread that keeps the program and the game's flight files in memory (preload.h): every readable page of the program is there
 * afterwards, the right files of the game are read and no others, and it stops when asked. */
#include "preload.h"
#include <stdlib.h>
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #c); exit(1); } } while (0)
static void put(const char *path, size_t n)
{
    FILE *f = fopen(path, "wb");
    CHECK(f);
    for (size_t k = 0; k < n; k++) fputc((int)k, f);
    fclose(f);
}
#ifdef _WIN32
/* Pages of the program itself that are not in memory now. */
static size_t away(size_t *all)
{
    const unsigned char *base = (const unsigned char *)GetModuleHandleW(NULL);
    MEMORY_BASIC_INFORMATION r;
    size_t out = 0;
    *all = 0;
    for (const unsigned char *at = base; VirtualQuery(at, &r, sizeof r) == sizeof r && r.AllocationBase == (void *)base; at = (const unsigned char *)r.BaseAddress + r.RegionSize)
        for (size_t k = 0; r.State == MEM_COMMIT && k < r.RegionSize; k += 4096) {
            PSAPI_WORKING_SET_EX_INFORMATION w;
            memset(&w, 0, sizeof w);
            w.VirtualAddress = (void *)((const unsigned char *)r.BaseAddress + k);
            CHECK(K32QueryWorkingSetEx(GetCurrentProcess(), &w, sizeof w));
            ++*all;
            out += !w.VirtualAttributes.Valid;
        }
    return out;
}
#endif
int main(void)
{
    CHECK(preload_wanted("256PIT.PIC") && preload_wanted("cu.3dx") && preload_wanted("vn.3dG") && preload_wanted("speech.117"));
    CHECK(!preload_wanted("Roster.Fil") && !preload_wanted("vgame.exe") && !preload_wanted("pic") && !preload_wanted("manual.pdf"));
#ifdef _WIN32
    size_t all;
    K32EmptyWorkingSet(GetCurrentProcess());
    CHECK(away(&all) > all / 2);                     /* most of it is out */
#endif
    CHECK(SDL_CreateDirectory("preload-test"));
    put("preload-test/a.pic", 3000); put("preload-test/b.3DT", 70000); put("preload-test/Roster.Fil", 800); put("preload-test/big.pic", PRELOAD_FILE_MAX + 1);
    static preload p;
    CHECK(preload_start(&p, "preload-test"));
    while (!SDL_GetAtomicInt(&p.rounds)) SDL_Delay(1);
    CHECK(p.program > 4096 && p.game == 73000);
#ifdef _WIN32
    CHECK(away(&all) == 0);
#endif
    preload_stop(&p);
    CHECK(!p.thread && SDL_GetAtomicInt(&p.rounds) == 1);
    CHECK(preload_start(&p, NULL));                  /* no folder: the program alone */
    while (!SDL_GetAtomicInt(&p.rounds)) SDL_Delay(1);
    preload_stop(&p);
    CHECK(p.program > 4096 && p.game == 0);
    CHECK(preload_start(&p, "preload-test"));        /* stopped at once: the round ends early and no later one starts */
    preload_stop(&p);
    CHECK(!p.thread && SDL_GetAtomicInt(&p.rounds) == 1);
    SDL_RemovePath("preload-test/a.pic"); SDL_RemovePath("preload-test/b.3DT"); SDL_RemovePath("preload-test/Roster.Fil"); SDL_RemovePath("preload-test/big.pic"); SDL_RemovePath("preload-test");
    printf("preload: ok\n");
    return 0;
}
