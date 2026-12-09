#include "runhealth.h"
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main(void)
{
    runhealth h = { 0 };
    char line[512];
    const uint64_t ips = 60000000, s = 1000000000ull;
    CHECK(!runhealth_tick(&h, 1 * s, 0, ips, line, sizeof line));            /* the first pass starts the window */
    /* a clean window: late pictures alone, a little dropped time, no line */
    runhealth_late(&h); runhealth_wait(&h, 40.0); runhealth_behind(&h, 20.0);
    CHECK(!runhealth_tick(&h, 3 * s, 0, ips, line, sizeof line));            /* not yet five seconds */
    CHECK(!runhealth_tick(&h, 6 * s, 0, ips, line, sizeof line));
    CHECK(h.windows_bad == 0 && h.late == 0 && h.behind_ms == 0.0);
    /* a window where the sound ran dry */
    runhealth_dry(&h); runhealth_dry(&h); runhealth_wait(&h, 150.0); runhealth_late(&h);
    CHECK(runhealth_tick(&h, 11 * s, 39 * ips, ips, line, sizeof line));
    CHECK(strstr(line, "game second 39.0") && strstr(line, "ran dry 2 times") && strstr(line, "slowest picture 150.0 ms"));
    /* a window where only game time was dropped, more than 50 ms */
    runhealth_behind(&h, 300.0);
    CHECK(runhealth_tick(&h, 16 * s, 45 * ips, ips, line, sizeof line));
    CHECK(strstr(line, "behind real time by 300 ms"));
    runhealth_summary(&h, 20.0, line, sizeof line);
    CHECK(strstr(line, "ran dry 2 times") && strstr(line, "by 320 ms in all") && strstr(line, "2 pictures late") &&
          strstr(line, "150.0 ms") && strstr(line, "2 five-second windows"));
    puts("runhealth: ok");
    return 0;
}
