/* cockpit_ext.h - the cockpit's side views extended to a wide window (Remastered; docs/presentation.md, "Extended cockpit").
 *
 * The game's three side views (256LEFT.PIC, 256REAR.PIC, 256RIGHT.PIC) are 320 columns of artwork, so in a wide window the cockpit
 * stopped at the edges of the 4:3 picture. The patches (cockpit_patch.h) hold only the columns added beside them; the game's own part is
 * read from the player's install. When the game's picture shows one of the views, cockpit_ext_apply makes the picture and its origin tags
 * as wide as the canvas: the left view against the canvas's left edge, the right view against its right edge, the rear view in the
 * middle, what does not fit cut off. The compositors then see a picture with no margins, and the scene shows wherever the art is
 * see-through (index 0). The ALTITUDE readout of the left console moves with the console. Nothing here reads or changes the machine: the view is recognised from the picture itself, which is a few
 * pictures older than the machine. */
#ifndef F117R_COCKPIT_EXT_H
#define F117R_COCKPIT_EXT_H

#include <stddef.h>
#include <stdint.h>

enum { COCKPIT_LEFT, COCKPIT_REAR, COCKPIT_RIGHT, COCKPIT_VIEWS };

/* A .PIC file (LZW, then 90h run lengths) into 64,000 palette indices: 1, or 0 when the file is damaged. */
int cockpit_ext_decode(const uint8_t *file, size_t size, uint8_t out[64000]);

/* Read the three pictures from the install and add the patches. Returns how many views are ready: one whose file is missing or is not the
 * one the patch was made for keeps the game's own framing. */
int cockpit_ext_load(const char *data_dir);
/* The same for one view from memory (tests too): the game's 64,000 indices, and the added columns as run/index pairs. */
int cockpit_ext_set(int view, const uint8_t core[64000], int left, int right, const uint8_t *runs, size_t size);
void cockpit_ext_enable(int on);

typedef struct {
    const uint8_t *src, *tag;     /* tw x 200n: palette indices and origin tags (diagtag.h) */
    int w, h, view;
    uint64_t key;                 /* the same while only rows [y0, y1) can differ from the plain art (gpu_compose_set_rows) */
    int y0, y1;
} cockpit_ext_pic;

/* The game's fine picture (320n x 200n, src and tag) on a canvas tw wide: 1 and the wide picture when it shows a side view, else 0. The
 * picture is valid until the next call; one caller at a time, as remaster_live_compose. */
int cockpit_ext_apply(int n, const uint8_t *src, const uint8_t *tag, int tw, cockpit_ext_pic *out);
/* Is src the picture the last apply made? 1 and the picture. */
int cockpit_ext_is(const uint8_t *src, cockpit_ext_pic *out);

#endif
