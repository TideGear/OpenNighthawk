/* maclook.h - the Macintosh release's flight graphics as the host shows them (R144, 29 Dec 2026).
 *
 * mac_flight.h draws one picture from one state of the game. This keeps one such program on a thread of its own, hands it
 * states and gives back finished pictures. The three resource forks are the player's own (setup imports them); without them,
 * or when the program stops on something it does not know, every caller shows the DOS graphics. */
#ifndef F117_MACLOOK_H
#define F117_MACLOOK_H

#include "mac_flight.h"
#include "drawfeed.h"

enum { MACLOOK_W = MAC_SCREEN_W, MACLOOK_H = MAC_SCREEN_H, MACLOOK_JOBS = 6 };

typedef struct maclook_shot {
    uint8_t px[MACLOOK_W * MACLOOK_H];      /* colour numbers */
    uint8_t rgb[256][3];                    /* the program's own colours for them */
    int flash;                              /* the jet has just been hit (mac_flight_flash) */
    int dark;                               /* of 100, how dark the screen is: the pilot blacks out at 8 G (mac_flight_dark) */
    int own_world;                          /* the world is in the picture; else its pixels are MAC_CLEAR */
    sky_bands sky;                          /* the sky's and the ground's stripes in it */
    int cockpit;                            /* the view has the cockpit: [368C] */
    unsigned view;                          /* the view word [C0A6] */
    uint64_t clock;                         /* the caller's: what the picture was asked for at */
} maclook_shot;

/* Reads DIR/program.rsrc, art.rsrc and worlds.rsrc and starts the thread. 0 and a line in `note` when they are missing or not
 * the release this was made for. */
int maclook_load(const char *dir, char *note, size_t room);
int maclook_available(void);
void maclook_enable(int on);
int maclook_wanted(void);
int maclook_on(void);                       /* available, wanted, and the program has not stopped */
void maclook_quit(void);

/* One picture: maclook_begin gives a free job's state to fill in (NULL: none is free), maclook_ask puts it in line and returns
 * its ticket, maclook_wait gives its picture or NULL (failed, or not finished within ms; ms < 0 waits for it), maclook_free
 * gives the job back. Pictures are drawn in the order they are asked for. ticks and part: mac_flight_time. */
mac_state *maclook_begin(int *ticket);
void maclook_ask(int ticket, unsigned how, uint32_t ticks, unsigned part, uint64_t clock);
const maclook_shot *maclook_wait(int ticket, int ms);
int maclook_ready(int ticket);              /* finished, drawn or failed */
int maclook_ready_in(int ticket, int ms);   /* the same, waiting up to ms for it */
void maclook_free(int ticket);

/* The picture's 256 colours as 0xFFRRGGBB: the program's own below 60h (and 98h to 9Fh while the cockpit is shown), dimmed with
 * the screen when the game fades it, and the screen's present colours for the world. dac6: the six-bit palette on the screen;
 * ds: the game's data segment for the dimming, or NULL for none. */
void maclook_colours(const maclook_shot *s, const uint8_t *dac6, const uint8_t *ds, uint32_t out[256]);

/* What lies over the whole screen: red after a hit, then darkness of 100 at 8 G and more. */
typedef struct maclook_wash { int red, dark; } maclook_wash;

/* The whole picture in those colours, with the wash. A hit turns the Macintosh's screen red; here the red is mixed half and half with the
 * picture for half a second, once a hit, and never flickers. clock and ips: the machine's. smooth: the sky, the ground and the sea
 * without their stripes (sky_smooth.h), for Enhanced. */
void maclook_fill(const maclook_shot *s, const uint8_t *dac6, const uint8_t *ds, uint64_t clock, uint64_t ips, int smooth, uint32_t *out);

/* For Remastered, whose own world is under it: the picture with 0 where the world shows through (drawn without MAC_OWN_WORLD).
 * Returns the wash, for the world under it: red mixes it half and half with MAC_FLASH_RGB. maclook_lay does both
 * for a finished w x h picture, the Macintosh's from column x0 to x1; the display's texture has it from the graphics card (main.c). */
maclook_wash maclook_over(const maclook_shot *s, const uint8_t *dac6, const uint8_t *ds, uint64_t clock, uint64_t ips, uint32_t *out);
void maclook_lay(const uint32_t *over, maclook_wash wash, uint32_t *px, int w, int h, int x0, int x1);
/* The program's smoke and blasts for our own world, or NULL while its files are not loaded. */
const rerun_pictures *maclook_effects(void);

/* Enhanced and Remastered: asks for the picture of a plan (drawlive_plan_interp), from the snapshots of its steps. The ticket, or -1
 * when it has no snapshot or no job is free. */
int maclook_ask_plan(const drawlive *r, const drawlive_plan *p, unsigned how, uint64_t ips);

/* Original: one picture a game step, asked for as the game starts to draw it and shown when the game shows its own. The
 * observer to install while this is wanted (it only reads), and the picture for the screen as it is now: NULL while the
 * screen shows anything else (the quit question, a blank screen, the end of the flight). wait: for the pictures due. */
const f117_observer *maclook_original_observer(const uint8_t *mem);
const maclook_shot *maclook_original(const machine_t *m, int wait);
void maclook_original_stop(void);

#endif
