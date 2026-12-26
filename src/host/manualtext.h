/* manualtext.h - the words of the game's PDF manual and where they stand on its pages, for the search in the Manual tab.
 *
 * The manual's pages are pictures. A scanner's software put a text behind them, but misread much of it ("wqr" for "war") and lost the order of
 * the lines. manualtext_data.c holds the corrections (tools/manual_text.py writes it): made for the one Manual.pdf that GOG and Steam both
 * deliver, applied here to the player's own file. No text of the manual is in this program: words missing from the file are stored so that only
 * the file itself makes them readable. */
#ifndef F117R_MANUALTEXT_H
#define F117R_MANUALTEXT_H

#include <stddef.h>
#include <stdint.h>

typedef struct { uint32_t at; uint16_t x0, y0, x1, y1; } manualtext_piece;     /* a word, or a part of one split at a line's end: text[at] up to the next
                                                                                 * piece's at; in half points from the page's top left corner */
typedef struct {
    int pages;
    uint32_t length, pieces;
    char *text;                         /* small letters, digits, hyphens and decimal points; ' ' after a word, '\n' after a page's last one */
    uint32_t *page;                     /* the first piece of each page, and of the page after the last */
    manualtext_piece *piece;            /* and one more, at the text's end */
} manualtext;

typedef struct { uint32_t from, to; } manualtext_hit;                          /* text[from] up to text[to] */
typedef struct { float x0, y0, x1, y1; } manualtext_box;                       /* points */

/* The words of the PDF in data (n bytes): 1, or 0 when it is not the file the corrections are for. */
int manualtext_open(const uint8_t *data, size_t n, manualtext *out);
void manualtext_free(manualtext *t);

/* The same from the text behind the pages and unpacked corrections; for manualtext_open and the tests. */
int manualtext_build(const char *text, const uint32_t *start, int pages, const uint8_t *raw, size_t n, manualtext *out);
#define MANUALTEXT_CHECK 0x811C9DC5u
#define MANUALTEXT_KEY 0x4D545831u
uint32_t manualtext_sum(const char *text, size_t n, uint32_t start);           /* with either start: whether it is the right text; the key to the words written out */
int manualtext_mask(uint32_t *key);                                            /* the next 7 bits laid over a letter written out */

/* What was typed as it is looked for: small letters, digits, single spaces and hyphens; a decimal point between digits; the rest left out. A space
 * at the end stays: it asks for the word's end. How many characters. */
size_t manualtext_query(const char *typed, char *out, size_t room);

/* Every place where what was typed stands, in order, into *hits (free it): how many. Hyphens may be left out or typed as spaces. A place begins at
 * a word's beginning; only if there is none anywhere, words the manual writes as one count too, and then places inside words. */
int manualtext_find(const manualtext *t, const char *typed, manualtext_hit **hits);

int manualtext_page_of(const manualtext *t, uint32_t at);                      /* the page (from 0) of a place in the text */
int manualtext_boxes(const manualtext *t, manualtext_hit h, manualtext_box *out, int capacity);        /* a hit's words, one box a line: how many */

/* manualtext_data.c */
extern const char *const manualtext_rows[];
extern const uint32_t manualtext_packed, manualtext_unpacked;

#endif
