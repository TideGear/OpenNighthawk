/* remaster_eval.h - pure primitive colour/style/width helpers shared by remaster_live.c and gpu_compose.c. */
#ifndef F117R_REMASTER_EVAL_H
#define F117R_REMASTER_EVAL_H

#include "remaster_scene.h"
#include "remaster_raster.h"

/* How wide a line or a light is drawn: whole up to a distance, in proportion beyond it, never under one screen pixel. A moving object's (reach, R185): an aircraft's lights and probes, the drag
 * chute's and a parachute's cords, whole as far as the side view's camera stands, so that farther off they get smaller with what they belong to. z is in the model's own units, which
 * inv_depth_scale takes to map units: z / inv_depth_scale = 8,192 a map unit, for every object. The scenery's (reach 0): whole as far as the original draws its ring (R35). */
static inline double remaster_far_width(const remaster_prim *p, int k0, int k1, double width, int perspective)
{
    if (p->thin && perspective) { const double w = width * p->thin / (double)REMASTER_THICK_ONE; return w < 1.0 ? 1.0 : w; }
    if (!perspective) return width;
    if (p->reach) {
        const double away = ((double)p->v[k0].z + (double)p->v[k1].z) * 0.5, whole = p->reach * 8192.0 * (p->inv_depth_scale > 0.0 ? p->inv_depth_scale : 1.0);
        if (away <= whole) return width;
        const double w = width * whole / away;
        return w < 1.0 ? 1.0 : w;
    }
    if (!p->shrink) return width;
    const double z = ((double)p->v[k0].z + (double)p->v[k1].z) * 0.5;
    const double reach = (double)((8191ll << 14) >> p->shrink);
    if (z <= reach) return width;
    const double w = width * reach / z;
    return w < 1.0 ? 1.0 : w;
}

/* R174: a gun round's thickness by its distance from the eye (depth, in map units of 15.6 m). Every round has the same real size, one game pixel seen from `whole`, so nearer is thicker and
 * farther is thinner, whoever fired it. In REMASTER_THICK_ONEths of a game pixel, at most 8 pixels (a round passing within 31 m); 0: the original's one pixel at any distance (whole 0). */
static inline unsigned remaster_round_width(double depth, double whole)
{
    if (!(whole > 0.0)) return 0;
    const double w = depth > whole / 8.0 ? whole / depth : 8.0;
    const unsigned v = (unsigned)(w * REMASTER_THICK_ONE + 0.5);
    return v ? v : 1u;
}

static inline int word_style(unsigned word, unsigned darken, unsigned *idx)
{
    const unsigned ah = word >> 8 & 255, al = word & 255;
    if (ah == 0xFB) return -1;
    if (ah == 0xFF) {
        unsigned pixel = al;
        if (al >= 0xA0) { const unsigned base = al & 0xF0; pixel = al >= darken + base ? al - darken : base; }
        *idx = pixel;
        return 0;
    }
    if (ah == 0xFE) { *idx = al; return 1; }
    if (ah == 0xFD) { *idx = al; return 2; }
    if (ah == 0xFC) { *idx = al; return 3; }
    *idx = ah;                                       /* a colour pair: the first colour stands for it */
    return 0;
}

static inline int word_colour_pal(const uint32_t palette[256], unsigned word, unsigned darken, uint32_t *out)
{
    const unsigned ah = word >> 8 & 255, al = word & 255;
    if (ah == 0xFB) return 0;
    if (ah == 0xFF) {
        unsigned pixel = al;
        if (al >= 0xA0) {
            const unsigned base = al & 0xF0;
            pixel = al >= darken + base ? al - darken : base;
        }
        *out = palette[pixel];
        return 1;
    }
    if (ah > 0xFB) { *out = palette[al]; return 1; }
    const uint32_t a = palette[ah], b = palette[al];
    *out = 0xFF000000u | ((((a >> 16 & 255) + (b >> 16 & 255)) / 2) << 16) | ((((a >> 8 & 255) + (b >> 8 & 255)) / 2) << 8) |
           (((a & 255) + (b & 255)) / 2);
    return 1;
}

#endif
