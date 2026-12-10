/* The RetroArch shader screen's logic (shadermenu.h): browsing, choosing, sliders, and the saved parameter list. */
#include "shadermenu.h"
#include "settings.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(int argc, char **argv)
{
    static shadermenu m;
    char dir[64];
    snprintf(dir, sizeof dir, "D:/shaders/crt/deep");
    shadermenu_parent(dir); CHECK(!strcmp(dir, "D:/shaders/crt"));
    shadermenu_parent(dir); shadermenu_parent(dir); CHECK(!strcmp(dir, "D:/"));
    shadermenu_parent(dir); CHECK(!strcmp(dir, "D:/"));            /* a drive root stays */
    snprintf(dir, sizeof dir, "/usr"); shadermenu_parent(dir); CHECK(!strcmp(dir, "/"));

    shadermenu_open(&m, "", "D:/shaders");
    m.prep = 0;
    shadermenu_add_param(&m, "curvature", "Curvature", 1.0f, 0.0f, 2.0f, 0.5f, 1.0f);
    shadermenu_add_param(&m, "gamma", "", 2.4f, 1.0f, 3.0f, 0.0f, 2.4f);      /* no step: a fiftieth of the range */
    /* sliders */
    m.use_all = 1; m.lines = 400;
    /* the options rows: Use on, Lines */
    shadermenu_key_event(&m, SMK_DOWN); shadermenu_key_event(&m, SMK_DOWN);     /* row 2: Use on */
    CHECK(m.cursor == 2);
    shadermenu_key_event(&m, SMK_RIGHT);
    CHECK(!m.use_all && m.option_req);
    m.option_req = 0;
    shadermenu_key_event(&m, SMK_ENTER); CHECK(m.use_all && m.option_req);
    m.option_req = 0;
    shadermenu_key_event(&m, SMK_DOWN);                                         /* row 3: Lines, 240 400 600 full */
    CHECK(m.cursor == 3);
    shadermenu_key_event(&m, SMK_RIGHT); CHECK(m.lines == 600 && m.option_req);
    shadermenu_key_event(&m, SMK_RIGHT); CHECK(m.lines == 0);                   /* the full picture */
    shadermenu_key_event(&m, SMK_RIGHT); CHECK(m.lines == 0);                   /* the end of the list */
    shadermenu_key_event(&m, SMK_LEFT); shadermenu_key_event(&m, SMK_LEFT); shadermenu_key_event(&m, SMK_LEFT);
    CHECK(m.lines == 240);
    shadermenu_key_event(&m, SMK_LEFT); CHECK(m.lines == 240);
    m.lines = 300; m.option_req = 0;                                            /* a count from the command line steps to its neighbours */
    shadermenu_key_event(&m, SMK_RIGHT); CHECK(m.lines == 400);
    m.lines = 300; shadermenu_key_event(&m, SMK_LEFT); CHECK(m.lines == 240);
    m.option_req = 0;
    /* sliders */
    shadermenu_key_event(&m, SMK_DOWN);                                         /* row 4: the first parameter */
    CHECK(m.cursor == SM_FIRST_PARAM);
    shadermenu_key_event(&m, SMK_RIGHT);
    CHECK(m.p[0].val == 1.5f && m.param_req == 1);
    m.param_req = 0;
    for (int i = 0; i < 5; i++) shadermenu_key_event(&m, SMK_RIGHT);
    CHECK(m.p[0].val == 2.0f);                                                  /* clamped to the maximum */
    shadermenu_key_event(&m, SMK_BACKSPACE); CHECK(m.p[0].val == 1.0f);         /* the preset's own value */
    shadermenu_key_event(&m, SMK_LEFT); shadermenu_key_event(&m, SMK_LEFT); shadermenu_key_event(&m, SMK_LEFT);
    CHECK(m.p[0].val == 0.0f);
    shadermenu_key_event(&m, SMK_DOWN); shadermenu_key_event(&m, SMK_RIGHT);
    CHECK(m.p[1].val > 2.43f && m.p[1].val < 2.45f);                            /* 2.4 + 0.04 */
    char list[128];
    CHECK(shadermenu_format_params(&m, list, sizeof list));
    CHECK(!strncmp(list, "curvature=0;gamma=2.44", 22));
    shadermenu_key_event(&m, SMK_BACKSPACE);
    shadermenu_format_params(&m, list, sizeof list);
    CHECK(!strcmp(list, "curvature=0"));                                        /* only what differs */
    {   /* no cap on parameters, and a long name is kept whole */
        static shadermenu big;
        char name[200], expect[300];
        memset(name, 'n', 150); name[150] = 0;
        shadermenu_open(&big, "", NULL); big.prep = 0;
        for (int i = 0; i < 600; i++) {
            char n[32]; snprintf(n, sizeof n, "param%d", i);
            CHECK(shadermenu_add_param(&big, i == 599 ? name : n, n, 0.0f, 0.0f, 1.0f, 0.1f, 0.0f));
        }
        CHECK(big.nparams == 600 && !strcmp(big.p[599].name, name));
        big.cursor = SM_FIRST_PARAM + 599; big.top = big.cursor;
        shadermenu_key_event(&big, SMK_RIGHT);
        char out[600];
        CHECK(shadermenu_format_params(&big, out, sizeof out));
        snprintf(expect, sizeof expect, "%s=0.1", name);
        CHECK(!strcmp(out, expect));                                            /* whole: it still names the right parameter */
        char tiny[40];
        CHECK(!shadermenu_format_params(&big, tiny, sizeof tiny));               /* too long to keep: reported, not cut */
        shadermenu_key_event(&big, SMK_PAGEDOWN); CHECK(big.cursor == SM_FIRST_PARAM + 599);
        shadermenu_free(&big);
        CHECK(big.nparams == 0 && !big.p);
    }
    /* browsing */
    m.cursor = 0;
    shadermenu_key_event(&m, SMK_ENTER);
    CHECK(m.browsing && m.list_want);
    shadermenu_clear_entries(&m);
    shadermenu_add_entry(&m, "crt", 1);
    shadermenu_add_entry(&m, "a.slangp", 0);
    shadermenu_key_event(&m, SMK_DOWN);                                         /* entry 0 is ".." */
    shadermenu_key_event(&m, SMK_ENTER);
    CHECK(!strcmp(m.dir, "D:/shaders/crt") && m.list_want && m.bcursor == 0);
    shadermenu_clear_entries(&m);
    shadermenu_add_entry(&m, "royale.slangp", 0);
    shadermenu_key_event(&m, SMK_DOWN); shadermenu_key_event(&m, SMK_ENTER);
    CHECK(m.load_req && !strcmp(m.load_path, "D:/shaders/crt/royale.slangp") && !m.browsing);
    shadermenu_key_event(&m, SMK_ESC);
    CHECK(!m.open && m.closed);
    /* turning off */
    shadermenu_open(&m, "x.slangp", NULL); m.prep = 0;
    shadermenu_key_event(&m, SMK_DOWN); shadermenu_key_event(&m, SMK_ENTER);
    CHECK(m.off_req && !m.preset[0]);
    /* through the settings menu: a Video-page row opens it */
    static settings_state s;
    settings_load(&s, "");
    settings_open(&s);
    s.page = SETTINGS_FILTERS;
    int rows[64];
    const int n = settings_menu_rows(&s, rows, 64);
    s.cursor = rows[n - 2];                                                     /* the row before Back */
    settings_key_event(&s, SKEY_ENTER);
    CHECK(s.sm.open && s.sm.prep);
    settings_key_event(&s, SKEY_ESC);
    CHECK(!s.sm.open && s.sm.closed && s.open);                                 /* leaving the screen keeps the menu */
    static uint32_t px[640 * 400];
    settings_set_auto_scale(1);
    s.sm.open = 1; settings_render(&s, px, 640, 400);                           /* draws without crashing */
    s.sm.browsing = 1; settings_render(&s, px, 640, 400);
    if (argc > 1) {                                    /* test_shadermenu OUT_PREFIX: the two screens as pictures, to look at */
        static shadermenu v;
        shadermenu_open(&v, "D:/shaders/crt/crt-geom.slangp", "D:/shaders/crt"); v.prep = 0;
        shadermenu_add_param(&v, "CRTgamma", "CRT Gamma", 2.4f, 0.1f, 5.0f, 0.1f, 2.4f);
        shadermenu_add_param(&v, "curvature", "Curvature Toggle", 1.0f, 0.0f, 1.0f, 1.0f, 0.0f);
        shadermenu_add_param(&v, "SCANLINE_WEIGHT", "Scanline weight and a very long description", 0.3f, 0.1f, 0.5f, 0.01f, 0.4f);
        for (int i = 0; i < 12; i++) { char n[32]; snprintf(n, sizeof n, "p%d", i); shadermenu_add_param(&v, n, n, 0.5f, 0.0f, 1.0f, 0.05f, 0.5f); }
        shadermenu_set_status(&v, "Not loaded: librashader.dll cannot load: dxcompiler.dll is missing; it comes with Microsoft's DirectX Shader Compiler");
        v.use_all = 1; v.lines = 400;
        v.cursor = 5;
        for (int page = 0; page < 2; page++) {
            if (page) {
                v.browsing = 1; shadermenu_clear_entries(&v);
                shadermenu_add_entry(&v, "crt", 1); shadermenu_add_entry(&v, "blurs", 1);
                shadermenu_add_entry(&v, "crt-geom.slangp", 0); shadermenu_add_entry(&v, "crt-royale.slangp", 0); v.bcursor = 3;
            }
            memset(px, 0, sizeof px);
            memcpy(&s.sm, &v, sizeof v);
            settings_render(&s, px, 640, 400);
            char name[512]; snprintf(name, sizeof name, "%s%d.ppm", argv[1], page);
            FILE *f = fopen(name, "wb");
            if (f) { fprintf(f, "P6\n640 400\n255\n"); for (int i = 0; i < 640 * 400; i++) { fputc((px[i] >> 16) & 255, f); fputc((px[i] >> 8) & 255, f); fputc(px[i] & 255, f); } fclose(f); }
        }
    }
    {   /* CRT rows that do nothing while their switch is off are not listed */
        static settings_state f;
        int rows[64], with = 0, without = 0;
        settings_load(&f, "crt = yes\ncrt-mask = yes\n"); settings_open(&f); f.page = SETTINGS_FILTERS;
        with = settings_menu_rows(&f, rows, 64);
        settings_load(&f, "crt = no\ncrt-mask = no\n"); settings_open(&f); f.page = SETTINGS_FILTERS;
        without = settings_menu_rows(&f, rows, 64);
        CHECK(with - without == 4);
        if (argc > 1) {                                   /* the main page and the Filters page as pictures */
            static uint32_t pp[640 * 400];
            for (int pg = 0; pg < 2; pg++) {
                settings_load(&f, "crt = yes\n"); settings_open(&f);
                if (pg) { f.page = SETTINGS_FILTERS; settings_menu_rows(&f, rows, 64); f.cursor = rows[0]; }
                memset(pp, 0, sizeof pp);
                settings_render(&f, pp, 640, 400);
                char name[512]; snprintf(name, sizeof name, "%spage%d.ppm", argv[1], pg);
                FILE *o = fopen(name, "wb");
                if (o) { fprintf(o, "P6 640 400 255 "); for (int i = 0; i < 640 * 400; i++) { fputc((pp[i] >> 16) & 255, o); fputc((pp[i] >> 8) & 255, o); fputc(pp[i] & 255, o); } fclose(o); }
            }
        }
    }
    if (!fails) printf("shader menu passes\n");
    return fails ? 1 : 0;
}
