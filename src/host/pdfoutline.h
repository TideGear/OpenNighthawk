/* pdfoutline.h - a PDF's own table of contents (its bookmarks), for the manual viewer.
 *
 * Windows' PDF component draws pages and nothing more, so the bookmarks are read from the file here. Files whose objects lie open with a
 * classic cross-reference table are read (the game's Manual.pdf is one); any other gives no entries, and the viewer then offers no contents
 * list. The data is not trusted: every read is checked against its end, and every walk is limited. */
#ifndef F117R_PDFOUTLINE_H
#define F117R_PDFOUTLINE_H

#include <stddef.h>
#include <stdint.h>

#define PDFOUTLINE_TITLE 72

typedef struct {
    int level;                          /* 0 for a chapter, 1 for what is under it, ... */
    int page;                           /* from 0 */
    char title[PDFOUTLINE_TITLE];       /* printable ASCII */
} pdfoutline_entry;

/* The bookmarks of the PDF in data (n bytes), in reading order: at most capacity of them into out; how many. 0 when there are none to read. */
int pdfoutline_read(const uint8_t *data, size_t n, pdfoutline_entry *out, int capacity);

#endif
