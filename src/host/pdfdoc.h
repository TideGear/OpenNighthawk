/* pdfdoc.h - reading a PDF through the PDF component built into Windows 10 and 11 (Windows.Data.Pdf), for the manual viewer.
 *
 * Nothing is linked: the system DLLs are loaded when a document is first opened, so a game that never opens the manual never touches them.
 * One thread owns a document: open it, draw from it and close it on the same thread. Elsewhere than on Windows pdfdoc_open fails and says so. */
#ifndef F117R_PDFDOC_H
#define F117R_PDFDOC_H

#include <stddef.h>
#include <stdint.h>

typedef struct pdfdoc pdfdoc;

/* path is UTF-8. NULL on failure, with a line for the player in err. */
pdfdoc *pdfdoc_open(const char *path, char *err, size_t errlen);
void pdfdoc_close(pdfdoc *d);
int pdfdoc_pages(const pdfdoc *d);
/* The size of a page (from 0) in the document's own units. */
int pdfdoc_page_size(pdfdoc *d, int page, float *w, float *h);
/* Draw a page (from 0) at about w*h pixels, never more than a pixel over: ARGB, opaque, on white paper, malloc'd (the caller frees it), the
 * size it came out at in got_w and got_h. NULL on failure. */
uint32_t *pdfdoc_render(pdfdoc *d, int page, int w, int h, int *got_w, int *got_h);

#endif
