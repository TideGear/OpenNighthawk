/* test_couch.c - playing with only a controller (src/host/couch.c) and the app's own folders and logs (src/host/hostfiles.c). */
#include "couch.h"
#include "hostfiles.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); failures++; } } while (0)

int main(void)
{
    /* SETUP's questions: A and B answer the joystick question, then the D-pad picks the driver */
    CHECK(couch_setup_key(COUCH_BTN_SOUTH, 0) == 'Y');
    CHECK(couch_setup_key(COUCH_BTN_EAST, 0) == 'N');
    CHECK(couch_setup_key(COUCH_BTN_DPAD_LEFT, 0) == 0);      /* no digit before the joystick answer */
    CHECK(couch_setup_key(COUCH_BTN_START, 0) == 0);
    CHECK(couch_setup_key(COUCH_BTN_DPAD_LEFT, 1) == '1');
    CHECK(couch_setup_key(COUCH_BTN_DPAD_DOWN, 1) == '2');
    CHECK(couch_setup_key(COUCH_BTN_DPAD_RIGHT, 1) == '3');
    CHECK(couch_setup_key(COUCH_BTN_SOUTH, 1) == 0);           /* A and B are fire buttons again (calibration) */
    CHECK(couch_setup_key(COUCH_BTN_EAST, 1) == 0);
    CHECK(couch_setup_key(COUCH_BTN_DPAD_UP, 1) == 0);
    CHECK(strstr(couch_setup_hint(0), "A = yes") != NULL);
    CHECK(strstr(couch_setup_hint(1), "2 AdLib") != NULL);

    /* the menu: D-pad moves, A selects, B backs out; other buttons do nothing there */
    CHECK(couch_menu_scancode(COUCH_BTN_DPAD_UP) == COUCH_SC_UP);
    CHECK(couch_menu_scancode(COUCH_BTN_DPAD_DOWN) == COUCH_SC_DOWN);
    CHECK(couch_menu_scancode(COUCH_BTN_DPAD_LEFT) == COUCH_SC_LEFT);
    CHECK(couch_menu_scancode(COUCH_BTN_DPAD_RIGHT) == COUCH_SC_RIGHT);
    CHECK(couch_menu_scancode(COUCH_BTN_SOUTH) == COUCH_SC_RETURN);
    CHECK(couch_menu_scancode(COUCH_BTN_EAST) == COUCH_SC_ESCAPE);
    CHECK(couch_menu_scancode(COUCH_BTN_WEST) == 0);
    CHECK(couch_menu_scancode(COUCH_BTN_BACK) == 0);
    /* the tabs: LB the one before, RB the one after, round at the ends; no other button, and in every tab alike */
    for (int b = 0; b < 32; b++) CHECK(couch_tab_step(b) == (b == COUCH_BTN_LEFT_SHOULDER ? -1 : b == COUCH_BTN_RIGHT_SHOULDER ? 1 : 0));
    for (int b = 0; b < 32; b++) CHECK(!couch_tab_step(b) || (!couch_manual_scancode(b) && !couch_menu_scancode(b)));
    CHECK(couch_tab_to(0, 1, 3) == 1 && couch_tab_to(1, 1, 3) == 2 && couch_tab_to(2, 1, 3) == 0);
    CHECK(couch_tab_to(0, -1, 3) == 2 && couch_tab_to(1, -1, 3) == 0 && couch_tab_to(2, -1, 3) == 1);
    {   /* the Manual tab's triggers: once a pull, again only after letting go; the sticks and a trigger at rest do nothing */
        int held[2] = { 0, 0 };
        CHECK(!couch_manual_trigger(COUCH_AXIS_RIGHT_TRIGGER, 0, held) && !couch_manual_trigger(COUCH_AXIS_RIGHT_TRIGGER, 16384, held));
        CHECK(couch_manual_trigger(COUCH_AXIS_RIGHT_TRIGGER, 20000, held) == COUCH_SC_PAGEDOWN);
        CHECK(!couch_manual_trigger(COUCH_AXIS_RIGHT_TRIGGER, 32767, held) && !couch_manual_trigger(COUCH_AXIS_RIGHT_TRIGGER, 12000, held) &&
              !couch_manual_trigger(COUCH_AXIS_RIGHT_TRIGGER, 30000, held));
        CHECK(couch_manual_trigger(COUCH_AXIS_LEFT_TRIGGER, 32767, held) == COUCH_SC_PAGEUP);      /* each on its own */
        CHECK(!couch_manual_trigger(COUCH_AXIS_RIGHT_TRIGGER, 100, held) && couch_manual_trigger(COUCH_AXIS_RIGHT_TRIGGER, 32767, held) == COUCH_SC_PAGEDOWN);
        for (int a = 0; a < 4; a++) CHECK(!couch_manual_trigger(a, 32767, held));
    }
    /* the Manual tab: X, Y and R3 as well, and nothing the menu already has */
    CHECK(couch_manual_scancode(COUCH_BTN_WEST) == COUCH_SC_MINUS && couch_manual_scancode(COUCH_BTN_NORTH) == COUCH_SC_EQUALS);
    CHECK(couch_manual_scancode(COUCH_BTN_RIGHT_STICK) == COUCH_SC_F1);
    for (int b = 0; b < 32; b++) CHECK(!couch_manual_scancode(b) || !couch_menu_scancode(b));
    CHECK(couch_back_toggles(0));
    CHECK(!couch_back_toggles(1));                               /* Back bound by the player: left alone */

    /* full screen: the command line and the settings file win over Steam's hints */
    CHECK(couch_start_fullscreen(1, 0, NULL, NULL));
    CHECK(couch_start_fullscreen(1, 1, NULL, NULL));
    CHECK(!couch_start_fullscreen(0, 0, NULL, NULL));
    CHECK(couch_start_fullscreen(0, 0, "1", NULL));              /* Big Picture */
    CHECK(couch_start_fullscreen(0, 0, NULL, "1"));              /* Steam Deck */
    CHECK(!couch_start_fullscreen(0, 1, "1", "1"));              /* fullscreen = no in the settings */
    CHECK(!couch_start_fullscreen(0, 0, "0", ""));

    /* portable folders */
    char p[128];
    hostfiles_portable_data(p, sizeof p, "C:\\Games\\ON\\");
    CHECK(!strcmp(p, "C:\\Games\\ON\\userdata" HOST_SEP));
    hostfiles_portable_pictures(p, sizeof p, "C:\\Games\\ON\\");
    CHECK(!strcmp(p, "C:\\Games\\ON\\screenshots"));

    /* runtime log names and rotation */
    hostlog_name(p, sizeof p, 2026, 12, 8, 21, 5, 9);
    CHECK(!strcmp(p, "f117a-20261208-210509.log"));
    CHECK(hostlog_is_ours("f117a-20261208-210509.log"));
    CHECK(hostlog_is_ours("f117a-20261208-210509-2.log"));
    CHECK(!hostlog_is_ours("setup-20261208-181550.log"));
    CHECK(!hostlog_is_ours("f117a-2026120-210509.log"));
    CHECK(!hostlog_is_ours("f117a-20261208-210509.txt"));
    CHECK(!hostlog_is_ours("f117a-20261208x210509.log"));
    {
        const char *names[] = { "f117a-20261208-100000.log", "setup-20261201-000000.log", "f117a-20261201-090000.log",
                                "notes.txt", "f117a-20261205-120000.log", "f117a-20261208-090000.log" };
        int old[8];
        const int n = hostlog_old(names, 6, 3, old);              /* 4 ours; keep 2 so the new one makes 3 */
        CHECK(n == 2);
        CHECK(n == 2 && old[0] == 2 && old[1] == 4);              /* 1 Dec, then 5 Dec */
        CHECK(hostlog_old(names, 6, 10, old) == 0);
        CHECK(hostlog_old(names, 6, 1, old) == 4);                /* keep only the new one */
        CHECK(hostlog_old(names, 0, 10, old) == 0);
    }

    if (failures) { fprintf(stderr, "%d failures\n", failures); return 1; }
    printf("couch and host files: all checks passed\n");
    return 0;
}
