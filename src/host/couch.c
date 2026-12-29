/* couch.c - playing from the couch with only a controller (see couch.h). */
#include "couch.h"

char couch_setup_key(int button, int yn_done)
{
    if (!yn_done) return button == COUCH_BTN_SOUTH ? 'Y' : button == COUCH_BTN_EAST ? 'N' : 0;
    /* SETUP's driver list: 1 PC speaker, 2 AdLib, 3 Roland (a main-row digit; docs/setup-autoanswer.md) */
    return button == COUCH_BTN_DPAD_LEFT ? '1' : button == COUCH_BTN_DPAD_DOWN ? '2' : button == COUCH_BTN_DPAD_RIGHT ? '3' : 0;
}

const char *couch_setup_hint(int yn_done)
{
    return yn_done ? "Controller: D-pad left 1 PC speaker, down 2 AdLib, right 3 Roland"
                   : "Controller: A = yes, B = no";
}

int couch_menu_scancode(int button)
{
    switch (button) {
    case COUCH_BTN_DPAD_UP: return COUCH_SC_UP;
    case COUCH_BTN_DPAD_DOWN: return COUCH_SC_DOWN;
    case COUCH_BTN_DPAD_LEFT: return COUCH_SC_LEFT;
    case COUCH_BTN_DPAD_RIGHT: return COUCH_SC_RIGHT;
    case COUCH_BTN_SOUTH: return COUCH_SC_RETURN;
    case COUCH_BTN_EAST: return COUCH_SC_ESCAPE;
    default: return 0;
    }
}

int couch_tab_step(int button)
{
    return button == COUCH_BTN_LEFT_SHOULDER ? -1 : button == COUCH_BTN_RIGHT_SHOULDER ? 1 : 0;
}

int couch_tab_to(int from, int step, int tabs)
{
    return ((from + step) % tabs + tabs) % tabs;
}

int couch_manual_trigger(int axis, int value, int held[2])
{
    if (axis != COUCH_AXIS_LEFT_TRIGGER && axis != COUCH_AXIS_RIGHT_TRIGGER) return 0;
    int *const h = &held[axis - COUCH_AXIS_LEFT_TRIGGER];
    if (*h) { if (value < 8192) *h = 0; return 0; }
    if (value <= 16384) return 0;
    *h = 1;
    return axis == COUCH_AXIS_LEFT_TRIGGER ? COUCH_SC_PAGEUP : COUCH_SC_PAGEDOWN;
}

int couch_manual_scancode(int button)
{
    switch (button) {
    case COUCH_BTN_WEST: return COUCH_SC_MINUS;
    case COUCH_BTN_NORTH: return COUCH_SC_EQUALS;
    case COUCH_BTN_RIGHT_STICK: return COUCH_SC_F1;
    default: return 0;
    }
}

int couch_back_toggles(int back_bound)
{
    return !back_bound;
}

static int set_to_one(const char *v)
{
    return v && v[0] == '1' && !v[1];
}

int couch_start_fullscreen(int cmdline_fullscreen, int ini_says, const char *steam_tenfoot, const char *steam_deck)
{
    if (cmdline_fullscreen) return 1;
    if (ini_says) return 0;                      /* the player chose: fullscreen = no stays windowed */
    return set_to_one(steam_tenfoot) || set_to_one(steam_deck);
}
