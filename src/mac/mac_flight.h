/* mac_flight.h - the Macintosh release's flight pictures, drawn by its own code from this game's state (R144, 29 Dec 2026).
 *
 * The two releases were compiled from nearly the same source: the same variables, tables and routines, in another order and
 * byte order. mac_flight_draw copies what the drawing code reads out of the game's data segment into the Macintosh program's
 * variables, then calls the program's own routines for the instruments, the displays, the head-up display and the final
 * picture. The game itself is not touched: the data segment is only read, and what the Macintosh code changes in its own
 * memory is written over at the next picture.
 *
 * The program, its art and its worlds are the player's own copy; nothing of them is in this project. */
#ifndef F117_MAC_FLIGHT_H
#define F117_MAC_FLIGHT_H

#include "mac_host.h"

typedef struct mac_flight mac_flight;

/* What a picture is drawn from: the game's data segment, and the words 38h to 43h of the campaign block it points to. */
typedef struct mac_state { uint8_t ds[0x10000], campaign[12]; } mac_state;
void mac_state_take(mac_state *s, const uint8_t *mem, uint16_t segment);    /* from the machine's first megabyte */

enum {
    MAC_OWN_WORLD = 1,      /* the program draws the 3-D world too; without it the world is left out: its pixels are MAC_CLEAR */
    MAC_BLACK_ZERO = 2,     /* fix D199: colour number 0 of the models is black, as in the DOS release, not the Macintosh's white */
    MAC_CLEAR = 0x0D        /* a colour number the program neither draws nor recolours from: text goes in as 01h and its art as
                             * 01h to 0Bh, and 03:02D0E then turns every such pixel of the rectangle into the wanted colour */
};

/* The resource forks of the program, its art and its worlds, in that order. NULL and `error` on failure. */
mac_flight *mac_flight_open(const uint8_t *const fork[MAC_FILES], const size_t size[MAC_FILES], char *error, size_t room);
void mac_flight_close(mac_flight *f);

/* The time of the next pictures: 60ths of a second on any clock that only goes forward (blinking lamps), and how much of the
 * game's step has passed, 0 to 255 (the running message strip). */
void mac_flight_time(mac_flight *f, uint32_t ticks, unsigned part);

/* Draws the picture for a state. 1 = drawn; 0 = the program stopped (mac_flight_error), and the caller shows the DOS picture. */
int mac_flight_draw(mac_flight *f, const mac_state *s, unsigned how);
const char *mac_flight_error(const mac_flight *f);

/* The jet has just been hit: the program turns the whole screen this red (12:064D0) for the moment the game stands still. */
int mac_flight_flash(const mac_flight *f);
enum { MAC_FLASH_RGB = 0xD20000 };

/* The sixteen stripes of the sky and the sixteen of the ground (12:05F40) as they were painted in the picture just drawn, each from
 * the horizon outward: corners 0 and 1 on the edge nearer the horizon, 3 and 2 on the other, in the picture's pixels. drawn is 0
 * when the picture has none (no world, or a low detail level, which has one colour each). */
typedef struct { int drawn, w, h; struct { int colour, x[4], y[4]; } q[32]; } mac_stripes;
const mac_stripes *mac_flight_stripes(const mac_flight *f);
/* How dark the whole screen is, 0 to 100 of 100: the pilot blacks out at 8 G. The colours do not have it (the program turns the screen's
 * own brightness down). */
int mac_flight_dark(const mac_flight *f);

/* The glass of the cockpit's two displays in the forward view (view word 0): columns and rows, first and last. The map and the
 * cameras use the stripes' colour numbers too. */
static const struct { short x0, y0, x1, y1; } MAC_DISPLAYS[2] = { { 248, 270, 390, 415 }, { 428, 299, 525, 399 } };

/* The picture: 640 x 480 colour numbers and the 256 colours for them. */
const uint8_t *mac_flight_picture(const mac_flight *f, int *row);
void mac_flight_colours(mac_flight *f, uint8_t rgb[256][3]);
/* A picture of smoke (0 to 7) or of a blast (0 to 15), as the program cut it from its art (11:055A4): w x h colour numbers of its own
 * 50h to 5Fh, 0 where one sees through, its corner x, y from the point it stands for, and how many of its pixels make one when the
 * effect is one pixel across (11:05D32, 11:05CDA). 0 when there is no such picture. */
typedef struct { int w, h, x, y, per; uint8_t px[96 * 96]; } mac_effect;
int mac_flight_effect(mac_flight *f, int blast, unsigned n, mac_effect *out);
mac_host *mac_flight_host(mac_flight *f);

#endif
