/* joymap.h - joysticks, HOTAS throttles, pedals and switches on the original's controls (docs/controllers.md).
 *
 * The original reads a two-axis, two-button joystick on the game port and nothing else: throttle, gear, flaps and
 * brakes are keys. This maps any number of SDL joysticks onto that: chosen axes drive the port's stick, chosen buttons
 * its two fire buttons; a throttle lever is followed by pressing the game's own throttle keys until the game's throttle
 * matches it; a switch or toe brake that holds a position presses the gear, flaps or brake key when the game's state
 * differs from it. Every result is a port reading or a key press, so recordings and replays are unchanged in kind and
 * the game's logic is untouched. Pure logic: SDL stays in main.c.
 *
 * A control is written [DEVICE/]CONTROL. DEVICE is the name SDL reports, with #N for the Nth connected device of that
 * name (#1 may be left out); without it the first connected device is meant. CONTROL is aN (an axis; -aN reversed),
 * aN+ or aN- (an axis past half way in that direction, as a button), bN (a button) or hNu, hNd, hNl, hNr (a hat).
 * On a gamepad, gN is a button and gaN+ / gaN- an axis past half way, in SDL's gamepad numbering, the same on every
 * gamepad: g8 is the right stick pressed (R3), ga2 the right stick across (+ right), ga3 the right stick down (+ down).
 * Without a device they mean the first connected gamepad. */
#ifndef F117R_JOYMAP_H
#define F117R_JOYMAP_H

#include <stddef.h>
#include <stdint.h>

enum { JM_NONE, JM_AXIS, JM_HALF, JM_BUTTON, JM_HAT, JM_PAD_BUTTON, JM_PAD_HALF };
enum { JM_HAT_UP = 1, JM_HAT_RIGHT = 2, JM_HAT_DOWN = 4, JM_HAT_LEFT = 8 };   /* SDL_HAT_* values */

#define JM_DEVICE_NAME 64
typedef struct {
    char device[JM_DEVICE_NAME];   /* "" = the first connected device */
    int ordinal;                   /* 1 = the first device of that name */
    int kind;                      /* JM_NONE: not set */
    int index;                     /* axis, button or hat number */
    int sign;                      /* JM_AXIS: -1 reversed; JM_HALF: the direction that counts as pressed; JM_HAT: the direction bit */
} jm_source;

enum { JM_GEAR, JM_FLAPS, JM_BRAKES, JM_SWITCH_KINDS };   /* a switch's "on" is gear down, flaps out, brakes on */

#define JM_MAX_KEYS 64
#define JM_MAX_SWITCHES 8
#define JM_KEYNAME 32
typedef struct {
    int joystick;                  /* answer SETUP's joystick question: 0 no, 1 yes, 2 auto (yes when a controller is connected) */
    int key_stick;                 /* with the joystick on, the arrow and keypad keys also move the port's stick */
    int look_latch;                /* look: 0 hold (a control's look lasts while it is held, F1 on release), 1 latch (like the keys) */
    int keys_version, keys_given;  /* joy-keys-version as read, and whether a joy-keys list was (joymap_finish) */
    jm_source stick_x, stick_y;    /* JM_NONE: the first controller's left stick, as before */
    jm_source throttle;            /* an axis: forward (+) is full power */
    jm_source fire1, fire2;        /* JM_NONE: pad-fire1 and pad-fire2 on the first controller */
    int nkeys;
    struct { jm_source src; char key[JM_KEYNAME]; } keys[JM_MAX_KEYS];      /* a control that acts as a key */
    int nswitches;
    struct { jm_source src; int what; } switches[JM_MAX_SWITCHES];          /* a control whose position is gear, flaps or brakes */
} joymap_config;

void joymap_defaults(joymap_config *c);
/* The INI keys joystick, key-stick, look, joy-stick-x, joy-stick-y, joy-throttle, joy-fire1, joy-fire2, joy-keys and
 * joy-switches; anything missing or malformed keeps its default. Returns the number of keys read. The default joy-keys
 * are the gamepad's right stick on the four looks and R3 on the compact cockpit (JM_PAD_DEFAULTS); a joy-keys list
 * saved before they existed (no joy-keys-version 2) gets them added. */
int joymap_load(joymap_config *c, const char *ini_text);
/* One of those keys (or the command-line option of the same name without its dashes); 0 when the value is not valid. An
 * empty value puts the default back. joy-keys and joy-switches replace the whole list. */
int joymap_set_option(joymap_config *c, const char *key, const char *value);
/* After every option is read: a joy-keys list from before the gamepad defaults (no joy-keys-version 2) gets them added;
 * with version 2 and no list, the player removed every binding. joymap_load calls it. */
void joymap_finish(joymap_config *c);

#define JM_PAD_DEFAULTS "ga3-:Shift+/ | ga3+:Shift+. | ga2-:Shift+, | ga2+:Shift+M | g8:C"
#define JM_KEYS_VERSION "2"            /* written with joy-keys: the list is the player's own, defaults included */
/* The game's looks (Shift / . , M): the view each sets ([C0A6]: 44h ahead, 41h rear, 43h left, 42h right), else 0. */
int jm_look_view(const char *key);

/* "[DEVICE/]CONTROL" to a source; 0 when malformed. */
int jm_source_parse(const char *text, jm_source *s);
/* The source as that text (bufsize at least 96). */
void jm_source_format(const jm_source *s, char *buf, size_t size);
/* The same control on the same device. */
int jm_source_equal(const jm_source *a, const jm_source *b);
/* A short description for the menu: "Saitek X52 button 5", "T.16000M axis 2 reversed". */
void jm_source_describe(const jm_source *s, char *buf, size_t size);

/* The INI values of joy-keys ("SRC:KEY|SRC:KEY") and joy-switches ("SRC:gear|SRC:flaps"). */
void joymap_format_keys(const joymap_config *c, char *buf, size_t size);
void joymap_format_switches(const joymap_config *c, char *buf, size_t size);
/* Add or replace (same control) a key binding or a switch; 0 when the list is full. */
int joymap_set_key(joymap_config *c, const jm_source *s, const char *key);
int joymap_set_switch(joymap_config *c, const jm_source *s, int what);
/* Remove every key binding that sends `key`; returns how many. */
int joymap_clear_key(joymap_config *c, const char *key);
const char *jm_switch_name(int what);

/* A raw axis reading (-32768..32767) through a source: the signed position, reversed for -aN. */
int jm_axis(const jm_source *s, int raw);
/* A control as a button: buttons and hats as they are (raw 0/1, or the hat's bits); a half axis is pressed past half
 * way and released under a quarter, so a pedal resting near the threshold does not chatter. */
int jm_pressed(const jm_source *s, int raw, int was_pressed);

/* The throttle. The game's keys: = adds 10 (5 below 10), - takes 10, + is 100, _ is 0 (VGAME 1F2D). A lever position
 * (-32768 back .. 32767 forward) becomes one of the settings those keys reach (0, 5, 10, 20 ... 100); the previous
 * level is kept until the lever is clearly past the halfway point to another, so a lever near a boundary is steady. */
int jm_throttle_level(int lever, int previous_level);
/* The key that moves the game's throttle `current` toward `target`: '=', '-', '+' (full) or '_' (none), 0 when there. */
int jm_throttle_key(int current, int target);
/* Whether to stop pressing: `key` is the next press, `last_key` the one before (0: none yet) and `unchanged` how many
 * presses in a row left the game's throttle where it was. With engine damage the game caps the throttle every frame at
 * a value its keys may not reach, so the presses would go back and forth or push against the cap: stop when the
 * direction reverses, or after three presses that changed nothing (one dropped from a full keyboard buffer is retried). */
int jm_throttle_stuck(int key, int last_key, int unchanged);

/* The game's state of a switch, from VGAME's gear byte [A098] and switch byte [9B34]. */
int jm_switch_state(int what, uint8_t gear, uint8_t switches);
/* The game key that toggles it: '6', '9' or '0'. */
int jm_switch_key(int what);

/* The calibration SETUP asks for after a Y to its joystick question: press fire 1 and let go, fire 1 with the stick
 * centred, then the stick to both extremes and fire 2 (SETUP keeps measuring until it, so the game learns both ranges). Times are emulated seconds after SETUP starts; the
 * 0.3 s before the first press lets SETUP time 16 screen refreshes for its timer, and the gap after it its tick wait
 * (SETUP 0A4B). The sound driver's digit is typed at the time of the last entry, whose axes are -1. */
typedef struct { double at; int x, y, buttons; } jm_calibration_step;
int jm_calibration(jm_calibration_step *out, int max);

/* The keyboard on the port's stick (key_stick): held directions (bit 0 left, 1 right, 2 forward, 3 back) move a stick
 * position that ramps toward full deflection over about a third of a second and comes back at once on release.
 * *x, *y are -32767..32767 and are updated for dt seconds. */
void jm_key_stick(int held, double dt, int *x, int *y);

/* Press-to-bind: one device's controls when the menu started waiting (base) and now. jm_capture finds the control the
 * player moved: JM_CAPTURE_AXIS takes only an axis moved well away from where it rested (signed so the movement asked
 * for, right, back or forward, reads positive); JM_CAPTURE_PRESS takes a newly pressed button, a hat direction, or an
 * axis pushed well away from rest as a half axis (a toe brake, a trigger). Returns 1 with s set (its device left as
 * it was), 0 while nothing has moved. */
#define JM_SNAP_AXES 16
#define JM_SNAP_BUTTONS 64
#define JM_SNAP_HATS 4
typedef struct {
    int naxes, nbuttons, nhats;
    int16_t axis[JM_SNAP_AXES];
    uint8_t button[JM_SNAP_BUTTONS];
    uint8_t hat[JM_SNAP_HATS];
} jm_snapshot;
enum { JM_CAPTURE_AXIS, JM_CAPTURE_PRESS };
int jm_capture(const jm_snapshot *base, const jm_snapshot *now, int mode, jm_source *s);

#endif
