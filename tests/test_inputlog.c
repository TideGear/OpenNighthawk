#include "fixes.h"
#include "inputlog.h"
#include <stdio.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "line %d: %s\n", __LINE__, #c); return 1; } } while (0)

int main(void)
{
    const char *path = "test-cadence.input";
    const char *headers[] = {
        "# f117r-input ips=40000000 time_us=700000000000000\nK 100 01\n",
        "# f117r-input ips=40000000 time_us=700000000000000\n# f117r-sim-hz 15\n# f117r-fixes D1REAL\nK 100 01\n",
        "# f117r-sim-hz 14\n", "# f117r-sim-hz 15garbage\n",
        "# f117r-sim-hz 15\n# f117r-sim-hz 8\n", "# f117r-sim-hz\n"
    };
    for (unsigned i = 0; i < sizeof headers / sizeof headers[0]; i++) {
        FILE *f = fopen(path, "w");
        CHECK(f);
        fputs(headers[i], f); fclose(f);
        unsigned hz = 99;
        int ok = inputlog_read_cadence(path, &hz);
        CHECK(ok == (i < 2));
        if (ok) CHECK(hz == (i == 0 ? 8 : 15));
    }
    FILE *f = fopen(path, "w");
    CHECK(f);
    inputlog_header(f, 40000000, 700000000000000ull);
    inputlog_cadence(f, 8); /* legacy records remain byte compatible */
    fclose(f);
    f = fopen(path, "r");
    CHECK(f);
    char text[256] = {0};
    fread(text, 1, sizeof text - 1, f); fclose(f);
    CHECK(!strcmp(text, "# f117r-input ips=40000000 time_us=700000000000000\n"));
    f = fopen(path, "a"); CHECK(f);
    inputlog_cadence(f, 15); fclose(f);
    unsigned hz;
    CHECK(inputlog_read_cadence(path, &hz) && hz == 15);
    {   /* every fix on at once: the header names them all, and reading it back loses none (23 December: 256 characters held 52 of 64) */
        char all[FIXES_TEXT], back[FIXES_TEXT];
        fixes_enable("all", 1); fixes_enable("QUIZ", 1);
        fixes_enabled(all, sizeof all);
        fixes_enable("all", 0); fixes_enable("QUIZ", 0);
        CHECK(strlen(all) > 256 && strlen(all) + 16 < sizeof all && strstr(all, " QUIZ"));
        f = fopen(path, "w"); CHECK(f);
        inputlog_header(f, 40000000, 1); inputlog_fixes(f, all); inputlog_cadence(f, 15); fclose(f);
        inputlog_read_fixes(path, back, sizeof back);
        CHECK(!strcmp(all, back));
        CHECK(inputlog_read_cadence(path, &hz) && hz == 15);      /* a line after the long one is still a line */
        CHECK(fixes_enable_list(back));
        fixes_enabled(back, sizeof back);
        CHECK(!strcmp(all, back));
        fixes_enable("all", 0); fixes_enable("QUIZ", 0);
    }
    {   /* the AdLib sidecar flag: written 1 or 0, read back; a log without the line reports none (R28, 7 November) */
        int on = -1;
        CHECK(!inputlog_read_adlib_effects(path, &on) && on == -1);
        f = fopen(path, "a"); CHECK(f);
        inputlog_adlib_effects(f, 1); fclose(f);
        CHECK(inputlog_read_adlib_effects(path, &on) && on == 1);
        f = fopen(path, "w"); CHECK(f);
        inputlog_header(f, 40000000, 700000000000000ull); inputlog_adlib_effects(f, 0); inputlog_cadence(f, 15); fclose(f);
        CHECK(inputlog_read_adlib_effects(path, &on) && on == 0 && inputlog_read_cadence(path, &hz) && hz == 15);
        f = fopen(path, "w"); CHECK(f);
        fputs("# f117r-input ips=1 time_us=1\n# f117r-adlib-effects 7\nK 1 01\n", f); fclose(f);
        on = -1;
        CHECK(!inputlog_read_adlib_effects(path, &on) && on == -1);
    }
    remove(path);
    puts("recorded cadence and legacy defaults pass");
    return 0;
}
