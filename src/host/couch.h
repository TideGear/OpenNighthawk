/* couch.h - playing from the couch with only a controller (roadmap, "Controller-only startup and exit", owner 16 Nov 2026).
 *
 * Pure decisions, unit-tested in tests/test_couch.c; src/host/main.c turns them into keys:
 *   - SETUP's own questions (sound driver "Ask"): A types Y and B types N at the joystick question; then the D-pad's
 *     left, down and right type 1, 2 and 3 at the sound-driver question. The keys go to the game as typed keys, so
 *     they are recorded and replayed like the keyboard's.
 *   - The menu: Back opens and closes it; the D-pad moves, A selects, B goes back, LB and RB go to the tab before or
 *     after (issue #7). In the Manual the triggers turn pages. These keys never reach the game.
 *   - Steam Big Picture or a Steam Deck starts in full screen unless the settings or the command line say otherwise.
 *
 * Button numbers are SDL3's SDL_GamepadButton values and keys SDL3's SDL_Scancode values (main.c checks both at
 * compile time), so this file needs no SDL header. */
#ifndef F117_COUCH_H
#define F117_COUCH_H

enum {
    COUCH_BTN_SOUTH = 0, COUCH_BTN_EAST = 1, COUCH_BTN_WEST = 2, COUCH_BTN_NORTH = 3,
    COUCH_BTN_BACK = 4, COUCH_BTN_GUIDE = 5, COUCH_BTN_START = 6, COUCH_BTN_RIGHT_STICK = 8, COUCH_BTN_LEFT_SHOULDER = 9, COUCH_BTN_RIGHT_SHOULDER = 10,
    COUCH_BTN_DPAD_UP = 11, COUCH_BTN_DPAD_DOWN = 12, COUCH_BTN_DPAD_LEFT = 13, COUCH_BTN_DPAD_RIGHT = 14
};
enum { COUCH_AXIS_LEFT_TRIGGER = 4, COUCH_AXIS_RIGHT_TRIGGER = 5 };   /* SDL_GamepadAxis; 0 at rest to 32767 */
enum {
    COUCH_SC_RETURN = 40, COUCH_SC_ESCAPE = 41, COUCH_SC_TAB = 43, COUCH_SC_GRAVE = 53, COUCH_SC_MINUS = 45, COUCH_SC_EQUALS = 46, COUCH_SC_F1 = 58, COUCH_SC_PAGEUP = 75, COUCH_SC_PAGEDOWN = 78,
    COUCH_SC_RIGHT = 79, COUCH_SC_LEFT = 80, COUCH_SC_DOWN = 81, COUCH_SC_UP = 82
};

/* While SETUP waits for its own answers: the character a gamepad button types, or 0 for none.
 * yn_done: the joystick question has been answered (a Y or N was typed, from the keyboard or the pad). */
char couch_setup_key(int button, int yn_done);

/* The hint shown at the top of the picture while SETUP waits and a gamepad is connected. */
const char *couch_setup_hint(int yn_done);

/* The settings menu or the key list is open: the key a gamepad button stands for there, or 0. B is Escape, so it
 * leaves a page, then closes the menu. Back is handled by couch_back_toggles. */
int couch_menu_scancode(int button);

/* The menu's tabs: -1 for LB (the tab before), 1 for RB (the tab after), 0 for any other button. */
int couch_tab_step(int button);
/* The tab `step` away from tab `from` of `tabs`, going round at the ends. */
int couch_tab_to(int from, int step, int tabs);

/* The Manual tab is open: what the buttons the menu leaves free do there (X smaller, Y larger, R3 the page's note), or 0. */
int couch_manual_scancode(int button);

/* The Manual tab: the key a trigger's movement stands for (LT Page Up, RT Page Down) when it is pulled past half way, else 0.
 * held keeps each trigger's state between calls (0 at first): it counts again only after going back under a quarter. */
int couch_manual_trigger(int axis, int value, int held[2]);

/* Back opens or closes the settings menu unless the player has bound it to something else (pad-keys or joy-keys). */
int couch_back_toggles(int back_bound);

/* Start in full screen? cmdline_fullscreen: --fullscreen given or fullscreen = yes in the settings;
 * ini_says: the settings file sets fullscreen at all (yes or no). Steam sets SteamTenfoot=1 for Big Picture and
 * SteamDeck=1 on a Steam Deck. */
int couch_start_fullscreen(int cmdline_fullscreen, int ini_says, const char *steam_tenfoot, const char *steam_deck);

#endif
