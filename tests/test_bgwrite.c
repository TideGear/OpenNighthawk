/* test_bgwrite.c - the log writer's thread (bgwrite.h): every line arrives, in order, in its own file; a file that blocks does not hold up the caller. */
#include "bgwrite.h"
#include <stdlib.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#define pipe_(p) _pipe(p, 4096, _O_BINARY)
#define fdopen_ _fdopen
#define read_ _read
#else
#include <unistd.h>
#define pipe_(p) pipe(p)
#define fdopen_ fdopen
#define read_ read
#endif
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #c); exit(1); } } while (0)
static bgwrite b;
static int check_lines(FILE *f, int from, int step, int count)
{
    char got[64], want[64]; int n = 0;
    rewind(f);
    while (fgets(got, sizeof got, f)) { snprintf(want, sizeof want, "line %d\n", from + n * step); if (strcmp(got, want)) return 0; n++; }
    return n == count;
}
int main(void)
{
    FILE *a = tmpfile(), *c = tmpfile(), *l = tmpfile();
    char t[1001];
    CHECK(a && c && l && bgwrite_start(&b));
    for (int i = 0; i < 40000; i++) { snprintf(t, sizeof t, "line %d\n", i); bgwrite_line(&b, i & 1 ? c : a, t); }      /* far more than the queue holds */
    CHECK(bgwrite_drain(&b, 10000));
    CHECK(check_lines(a, 0, 2, 20000) && check_lines(c, 1, 2, 20000));
    for (int i = 0; i < 1000; i++) t[i] = (char)('a' + i % 26);
    t[1000] = 0;
    bgwrite_line(&b, l, t);                                  /* longer than one entry */
    int p[2];
    CHECK(pipe_(p) == 0);
    FILE *w = fdopen_(p[1], "wb");                           /* a file that takes nothing until it is read: a disk that does not answer */
    CHECK(w != NULL);
    char row[101]; memset(row, 'x', 99); row[99] = '\n'; row[100] = 0;
    const Uint64 t0 = SDL_GetTicksNS();
    for (int i = 0; i < 3000; i++) bgwrite_line(&b, w, row);
    const double ms = (double)(SDL_GetTicksNS() - t0) / 1e6;
    CHECK(!bgwrite_drain(&b, 50));                           /* still blocked, and the caller was not */
    CHECK(ms < 1000.0);
    static char in[65536]; int got = 0;
    while (got < 300000) { const int k = read_(p[0], in, sizeof in); CHECK(k > 0); got += k; }
    bgwrite_stop(&b);
    CHECK(got == 300000);
    char back[1002]; rewind(l); CHECK(fread(back, 1, sizeof back, l) == 1000 && !memcmp(back, t, 1000));
    fseek(l, 0, SEEK_END);
    bgwrite_line(&b, l, "after\n");                          /* after the stop: at once */
    CHECK(ftell(l) == 1006);
    printf("bgwrite: 40000 lines in order, 3000 lines to a blocked file given in %.2f ms\n", ms);
    return 0;
}
