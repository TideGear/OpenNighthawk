/* manual.h - the menu's Manual tab: which page, how large and which part of it is shown, the contents list, typing a page
 * number, and the search.
 *
 * Logic and the text drawn over the page only (tests/test_manual.c); manualview.c fetches the pages and puts them in the window. The host
 * pauses the machine while the manual is open, as for the settings; nothing here touches the game. */
#ifndef F117R_MANUAL_H
#define F117R_MANUAL_H

#include <stdint.h>

#include "manualtext.h"
#include "pdfoutline.h"

typedef enum { MANUAL_UP, MANUAL_DOWN, MANUAL_LEFT, MANUAL_RIGHT, MANUAL_ENTER, MANUAL_ESC, MANUAL_BACKSPACE, MANUAL_PAGEUP, MANUAL_PAGEDOWN,
    MANUAL_HOME, MANUAL_END, MANUAL_ZOOM_IN, MANUAL_ZOOM_OUT, MANUAL_FIND, MANUAL_NEXT, MANUAL_PREVIOUS, MANUAL_NOTE, MANUAL_DIGIT0 } manual_key;   /* MANUAL_DIGIT0 + 0 to 9 */

#define MANUAL_QUERY 48

typedef struct {
    int page, pages;                    /* the page shown, from 0; pages is 0 until the file is read */
    int zoom;                           /* a step: 0 shows the whole page */
    double x, y;                        /* the part of the page left of and above the view, as a fraction of the page */
    double page_w, page_h, view_w, view_h;      /* window pixels, from the last manual_place */
    const pdfoutline_entry *entries;    /* the table of contents, borrowed; none when count is 0 */
    int count;
    int contents, cursor, top;          /* the contents list is up; its marked line and its first line */
    int note;                           /* the errata note for this page is up */
    int typed;                          /* the page number being typed, or -1 */
    double wheel;                       /* parts of a wheel notch (a touchpad sends many) not yet used */
    const manualtext *text;             /* the words on the pages, borrowed; NULL: not known for this file */
    int searching;                      /* the search line is up: 1, or -1 to say that this file cannot be searched */
    char query[MANUAL_QUERY];           /* what was typed */
    manualtext_hit *hits;               /* where it stands; hits[hit] is the one the reader is at */
    int nhits, hit, origin;             /* origin: the page to look from while typing goes on */
    int reveal;                         /* keep the active hit in view through zoom changes until the reader pans or turns a page */
} manual_state;

#define MANUAL_W 640                    /* the text layer's size: the menu's */
#define MANUAL_H 400
#define MANUAL_TOP 34                   /* the page is shown between these lines of the text layer, under the tabs and over the footer */
#define MANUAL_BOTTOM 374
#define MANUAL_CONTENTS_LINES 18

/* Start with nothing read and nothing looked for, also to let go of everything; a page and zoom from before are kept when pages turns out to hold them. */
void manual_opened(manual_state *s);
/* The file is read. */
void manual_loaded(manual_state *s, int pages, const pdfoutline_entry *entries, int count, const manualtext *text);
/* One key; repeat for a held one, which scrolls but does not run on into the next page of a zoomed manual. Returns 1 when it closes the manual. */
int manual_press(manual_state *s, int key, int repeat);
/* A typed character (printable ASCII): it goes into the search line; a letter or a slash opens that first. */
void manual_type(manual_state *s, int c);
/* The search's places on the page shown: how many, and the first one's number in s->hits. */
int manual_marks(const manual_state *s, int *first);
/* The mouse wheel (notches, up positive): scrolls, turns pages at their ends, moves the contents list; with zoom it changes the size. */
void manual_wheel(manual_state *s, double notches, int zoom);
/* The page dragged by dx, dy window pixels. */
void manual_drag(manual_state *s, double dx, double dy);
/* The mouse over the contents list or footer note cue, in text-layer coordinates; a click acts on it and returns 1 when taken. */
int manual_point(manual_state *s, int x, int y, int click);
/* The errata note for the page now shown (known game manual only), or NULL when the page has none. */
const char *manual_note(const manual_state *s);
/* Where the page goes in a view of vw*vh window pixels, for a page of w*h points: its top left corner relative to the view's and
 * its size, all in window pixels (outside the view when zoomed). */
void manual_place(manual_state *s, double vw, double vh, double w, double h, double *x, double *y, double *pw, double *ph);
/* The contents entry the page belongs to, or -1. */
int manual_section(const manual_state *s);
/* The text over the page: the footer, and the contents list or message (NULL for none) when there is one. px is MANUAL_W*MANUAL_H ARGB, cleared. */
void manual_render(const manual_state *s, const char *message, uint32_t *px);

#endif
