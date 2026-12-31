/* hud_overlay.c - see hud_overlay.h. */
#include "hud_overlay.h"
#include "palette_fade.h"

#include "diagtag.h"
#include "hud_cover.h"
#include "hud_state.h"
#include "map_marks.h"
#include "tls.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static int g_enabled = -1;

void hud_overlay_enable(int on) { g_enabled = on != 0; }

int hud_overlay_enabled(void)
{
    if (g_enabled < 0) {
        const char *e = getenv("F117_PRESENT_HUD");
        g_enabled = !(e && (!strcmp(e, "old") || !strcmp(e, "0") || !strcmp(e, "off")));
    }
    return g_enabled;
}

/* ---- fine pixels ------------------------------------------------------------------------------- */
typedef struct { drawlist_page *p; int W, H, n; uint8_t tag; } canvas;

static void put_fine(const canvas *c, int x, int y, int colour, int cl, int ct, int cr, int cb)
{
    if (x < cl || x >= cr || y < ct || y >= cb) return;
    drawlist_page *p = c->p;
    p->hi[(size_t)y * c->W + x] = (uint8_t)colour;
    if (p->tag) p->tag[(size_t)y * c->W + x] = c->tag;
    const unsigned a = (unsigned)((y / c->n) * 320 + x / c->n);
    p->strokes[a >> 3] |= (uint8_t)(1u << (a & 7));
    p->hud_strokes[a >> 3] |= (uint8_t)(1u << (a & 7));
}

static void fill_rect(const canvas *c, double x0, double y0, double x1, double y1, int colour, int cl, int ct, int cr, int cb)
{
    /* pixels whose centres lie in [x0, x1) x [y0, y1) */
    int ix0 = (int)ceil(x0 - 0.5), ix1 = (int)ceil(x1 - 0.5);
    int iy0 = (int)ceil(y0 - 0.5), iy1 = (int)ceil(y1 - 0.5);
    if (ix0 < cl) ix0 = cl;
    if (ix1 > cr) ix1 = cr;
    if (iy0 < ct) iy0 = ct;
    if (iy1 > cb) iy1 = cb;
    if (ix1 > ix0 && iy1 > iy0 && drawlist_sink_rect(c->p, ix0, iy0, ix1 - ix0, iy1 - iy0, colour, cl, ct, cr, cb)) return;   /* GPU step A */
    for (int y = iy0; y < iy1; y++)
        for (int x = ix0; x < ix1; x++) put_fine(c, x, y, colour, cl, ct, cr, cb);
}

/* a stroke of width w from (ax, ay) to (bx, by) with square end caps: the pixels whose centres lie in the
 * oriented rectangle that runs w/2 past each end and w/2 to each side. Axis-aligned strokes at cell
 * centres with w = N cover exactly the original's cells. */
static void thick_line(const canvas *c, double ax, double ay, double bx, double by, double w, int colour, int cl, int ct, int cr, int cb)
{
    drawlist_diag_stroke_tag(c->tag);
    drawlist_stroke(c->p, ax, ay, bx, by, w, colour, cl, ct, cr, cb);
}

static int gl(const hud_font *f, int at) { return at >= 0 && at < f->nglyph ? f->glyph[at] : 0; }

static void draw_text(const canvas *c, const hud_fprim *f, const hud_font *ft)
{
    const int N = c->n;
    const int mode = f->blk[1] & 0xFF, bg = f->blk[3] & 0xFF;
    int fg = f->blk[2] & 0xFF;
    const int rows = ft->height + ((f->blk[1] & 1) ? ft->extra : 0);
    int cl = 0, ct = 0, cr = c->W, cb = c->H;
    if (f->entry & 1) {
        const int t = (int16_t)f->blk[7] * N, b = ((int16_t)f->blk[8] + 1) * N;
        if (t > ct) ct = t;
        if (b < cb) cb = b;
    }
    if (f->entry & 2) { const int l = (int16_t)f->blk[9] * N; if (l > cl) cl = l; }
    if (f->entry & 4) { const int r = ((int16_t)f->blk[10] + 1) * N; if (r < cr) cr = r; }
    const int X0 = (int)floor(f->x0 + 0.5), Y0 = (int)floor(f->y0 + 0.5);
    const int fixed_w = ft->fixed ? (ft->fixed + ft->spacing) & 0xFF : 0;
    const int sh = (ft->shift - 1) & 0xFF;
    const int stride = ft->count << sh;
    int cx = 0;
    for (int i = 0; i < f->ntext; i++) {
        const int ch = f->text[i], nxt = i + 1 < f->ntext ? f->text[i + 1] : 0;
        if (ch & 0x80) { fg = ch & 0x7F; continue; }
        if (ch > ft->last || ch < ft->first) continue;
        const int w = fixed_w ? fixed_w : (ft->widths[ch - ft->first] + ft->spacing) & 0xFF;
        int draw = w;
        if (mode != 1 && nxt && draw) draw = (draw - ft->spacing) & 0xFF;
        const int g = (ch - ft->first) << sh;
        for (int r = 0; r < rows; r++) {
            const int at = g + r * stride;
            unsigned bits = ((unsigned)gl(ft, at) << 8 | (unsigned)gl(ft, at + 1)) & 0xFFFF;
            for (int k = 0; k < draw; k++) {
                const int on = (bits & 0x8000) != 0;
                bits = (bits << 1) & 0xFFFF;
                if (!on && mode != 1) continue;
                const int colour = on ? fg : bg;
                const int px = X0 + (cx + k) * N, py = Y0 + r * N;
                if (drawlist_sink_rect(c->p, px, py, N, N, colour, cl, ct, cr, cb)) continue;   /* GPU step A */
                for (int yy = 0; yy < N; yy++)
                    for (int xx = 0; xx < N; xx++) put_fine(c, px + xx, py + yy, colour, cl, ct, cr, cb);
            }
        }
        cx += w;
    }
}

/* ---- the pass ----------------------------------------------------------------------------------- */
enum { ST_PASSES, ST_DRAWN, ST_NO_TICKS, ST_NO_FONT, ST_NO_PAGE, ST_MISMATCH, ST_REPLACED, ST_KEPT, ST_UNSUPPORTED, ST_LEAKED, ST_PANEL,
       ST_PANEL_PASSES, ST_PANEL_DRAWN, ST_PANEL_MISSED, ST_NO_ART, ST_ART_CHANGED, ST_MAP_DRAWN, ST_MAP_KEPT };

void hud_overlay_stats(const drawlist *d, uint64_t out[HUD_STATS])
{
    out[ST_PASSES] = d->hud.passes; out[ST_DRAWN] = d->hud.drawn; out[ST_NO_TICKS] = d->hud.no_ticks;
    out[ST_NO_FONT] = d->hud.no_font; out[ST_NO_PAGE] = d->hud.no_page; out[ST_MISMATCH] = d->hud.mismatched;
    out[ST_REPLACED] = d->hud.replaced; out[ST_KEPT] = d->hud.kept; out[ST_UNSUPPORTED] = d->hud.unsupported;
    out[ST_LEAKED] = d->hud.leaked;
    out[ST_PANEL] = d->hud.panel_replaced;
    out[ST_PANEL_PASSES] = d->hud.panel_passes; out[ST_PANEL_DRAWN] = d->hud.panel_drawn; out[ST_PANEL_MISSED] = d->hud.panel_missed;
    out[ST_NO_ART] = d->hud.panel_no_art; out[ST_ART_CHANGED] = d->hud.art_changed;
    out[ST_MAP_DRAWN] = d->hud.map_drawn; out[ST_MAP_KEPT] = d->hud.map_kept;
}

const char *hud_overlay_stat_name(int k)
{
    static const char *const names[HUD_STATS] = { "HUD passes", "drawn from state", "no driver tick table", "no font yet", "no page",
                                          "records that left the prediction", "records replaced", "records kept", "unsupported",
                                          "replaced records that changed the fine picture", "panel items replaced",
                                          "panel passes", "panel passes drawn from state", "panel items not seen",
                                          "blits left to the original (no art yet)", "blit art changed after use",
                                          "map arrows drawn from state", "map arrows left to the original" };
    return k >= 0 && k < HUD_STATS ? names[k] : "";
}

/* a blit's art as N x N blocks at the fine top-left (X0, Y0), colour 0 transparent, inside [cl, cr) x [ct, cb) */
static void draw_art(const canvas *c, const uint8_t *px, int w, int h, int X0, int Y0, int cl, int ct, int cr, int cb)
{
    const int N = c->n;
    if (cl < 0) cl = 0;
    if (ct < 0) ct = 0;
    if (cr > c->W) cr = c->W;
    if (cb > c->H) cb = c->H;
    for (int r = 0; r < h; r++)
        for (int k = 0; k < w; k++) {
            const int colour = px[r * w + k];
            if (!colour) continue;
            if (drawlist_sink_rect(c->p, X0 + k * N, Y0 + r * N, N, N, colour, cl, ct, cr, cb)) continue;   /* GPU step A */
            for (int yy = 0; yy < N; yy++)
                for (int xx = 0; xx < N; xx++) put_fine(c, X0 + k * N + xx, Y0 + r * N + yy, colour, cl, ct, cr, cb);
        }
}

/* a pass's fine primitives, in order. 0 when a font or an art it needs is missing (nothing drawn then); *no_art
 * collects the sprites whose art is not known yet (they are skipped, and the original's record keeps them). */
static int fonts_ready(const hud_ov *o, const hud_fine_list *fl)
{
    for (int i = 0; i < fl->n; i++)
        if (fl->p[i].type == HF_TEXT) {
            const int idx = fl->p[i].blk[6];
            if (idx < 0 || idx >= HUD_FONTS || !o->font[idx].valid) return 0;
        }
    return 1;
}

static const hud_art *art_of(const hud_ov *o, const hud_fprim *f, int entry)
{
    return hud_art_find(o, entry, f->blk[0], f->blk[1], f->blk[2], f->blk[6], f->blk[7]);
}

static void draw_fine(drawlist *d, canvas *c, const hud_fine_list *fl, int sprite_entry)
{
    hud_ov *o = &d->hud;
    const double width = d->line_width ? d->line_width : d->n;
    for (int i = 0; i < fl->n; i++) {
        const hud_fprim *f = &fl->p[i];
        int cl = f->cl < 0 ? 0 : f->cl, ct = f->ct < 0 ? 0 : f->ct, cr = f->cr > c->W ? c->W : f->cr, cb = f->cb > c->H ? c->H : f->cb;
        if (f->type == HF_LINE) {
            c->tag = DT_HUD_STATE_LINE;
            thick_line(c, f->x0, f->y0, f->x1, f->y1, width, f->colour, cl, ct, cr, cb);
        } else if (f->type == HF_TEXT) {
            c->tag = DT_HUD_STATE_TEXT;
            draw_text(c, f, &o->font[f->blk[6]]);
        } else {
            const hud_art *a = art_of(o, f, sprite_entry ? sprite_entry : f->entry);
            if (!a) continue;
            c->tag = DT_HUD_STATE_TEXT;
            draw_art(c, a->px, a->w, a->h, (int)floor(f->x0 + 0.5), (int)floor(f->y0 + 0.5), cl, ct, cr, cb);
        }
    }
}

/* the records of the pass the fine picture does not draw itself, because a blit's art is not known yet: kept */
static void keep_sprites_without_art(const hud_ov *o, hud_exact_list *ex, const hud_fine_list *fl, int sprite_entry, uint64_t *no_art)
{
    for (int i = 0; i < fl->n; i++) {
        const hud_fprim *f = &fl->p[i];
        if (f->type != HF_SPRITE || art_of(o, f, sprite_entry ? sprite_entry : f->entry)) continue;
        (*no_art)++;
        for (int k = 0; k < ex->n; k++)
            if (ex->p[k].item == f->item && (ex->p[k].kind == HP_S18 || ex->p[k].kind == HP_S)) ex->p[k].keep = 1;
    }
}

static void end_panel(hud_ov *o)
{
    if (o->pcover.n) o->panel_missed += (uint64_t)hud_pcover_end(&o->pcover);
}

static int begin_pass(drawlist *d, const int32_t *v, int n)
{
    static F117_TLS hud_state st, fst;
    static F117_TLS hud_exact_list ex, fex;
    static F117_TLS hud_fine_list fl;
    hud_ov *o = &d->hud;
    o->cover.active = 0;
    end_panel(o);
    o->panel_valid = 0;
    o->passes++;
    if (!hud_overlay_enabled() || d->n <= 1) return 1;
    if (!hud_state_load(v, n, &st) || !hud_state_load_drawn(v, n, &fst)) { o->unsupported++; return 1; }
    if (!st.have_ticks) { o->no_ticks++; return 1; }
    drawlist_page *p = drawlist_page_of(d, d->seg);
    if (!p || !p->hi || p->n != d->n) { o->no_page++; return 1; }
    /* the skeleton's pass, whose records arrive, and the pass the picture is drawn from (the held older frame's) */
    if (hud_exact(&st, &ex) < 0 || hud_exact(&fst, &fex) < 0) { o->unsupported++; return 1; }
    if (hud_fine(&fst, d->n, &fex, &fl) < 0) { o->unsupported++; return 1; }
    if (!fonts_ready(o, &fl)) { o->no_font++; return 1; }
    keep_sprites_without_art(o, &ex, &fl, 18, &o->panel_no_art);
    canvas c = { p, 320 * d->n, 200 * d->n, d->n, DT_HUD_STATE_LINE };
    draw_fine(d, &c, &fl, 18);
    o->drawn++;
    hud_cover_begin(&o->cover, &ex);
    return 1;
}

/* the panel pass ('p', extended): its fine items drawn now, from the drawn state, and its records recognised as they come */
static int begin_panel(drawlist *d, const int32_t *v, int n)
{
    static F117_TLS hud_panel ps, pd;
    static F117_TLS uint8_t dss[0x10000], dsd[0x10000];
    static F117_TLS hud_exact_list ex;
    static F117_TLS hud_fine_list fl;
    hud_ov *o = &d->hud;
    end_panel(o);
    o->panel_valid = 0;
    if (!hud_overlay_enabled() || d->n <= 1) return 1;
    if (!hud_panel_load_ds(v, n, &ps, dss)) return 1;
    if (!ps.ext) { o->panel_valid = 1; o->panel = ps; return 1; }   /* a first-version record: its items by classify */
    o->panel_passes++;
    if (!hud_panel_load_drawn(v, n, &pd, dsd)) return 1;
    drawlist_page *p = drawlist_page_of(d, d->seg);
    if (!p || !p->hi || p->n != d->n) { o->no_page++; return 1; }
    if (hud_panel_exact(dss, &ps, 1, &ex, NULL) < 0) { o->unsupported++; return 1; }
    if (hud_panel_exact(dsd, &pd, d->n, NULL, &fl) < 0) { o->unsupported++; return 1; }
    if (!fonts_ready(o, &fl)) { o->no_font++; return 1; }
    keep_sprites_without_art(o, &ex, &fl, 0, &o->panel_no_art);
    canvas c = { p, 320 * d->n, 200 * d->n, d->n, DT_HUD_STATE_LINE };
    draw_fine(d, &c, &fl, 0);
    o->panel_drawn++;
    hud_pcover_begin(&o->pcover, &ex);
    o->pcover_seg = d->seg;
    return 1;
}

/* run a record of the pass the fine picture replaces with every page's fine mirror off, so the coarse
 * replay (and the colour and text state it keeps) goes on exactly as before */
static int g_debug;
void hud_overlay_debug(int on) { g_debug = on != 0; }

static void run_without_fine(drawlist *d, char kind, const int32_t *v, int n)
{
    int save[DRAWLIST_PAGES];
    uint8_t *before[DRAWLIST_PAGES] = { NULL };
    for (int k = 0; k < d->npages; k++) {
        save[k] = d->page[k].suppress;
        d->page[k].suppress = 1;
        if (g_debug && d->page[k].hi) {
            const size_t bytes = (size_t)320 * d->page[k].n * 200 * d->page[k].n;
            before[k] = (uint8_t *)malloc(bytes);
            if (before[k]) memcpy(before[k], d->page[k].hi, bytes);
        }
    }
    drawlist_record_plain(d, kind, v, n);
    for (int k = 0; k < d->npages; k++) {
        d->page[k].suppress = save[k];
        if (before[k]) {
            const size_t bytes = (size_t)320 * d->page[k].n * 200 * d->page[k].n;
            if (memcmp(before[k], d->page[k].hi, bytes)) d->hud.leaked++;
            free(before[k]);
        }
    }
}

/* ---- the first version's panel items: the flight-path marker and the two bars, recognised one by one ---------------- */
/* Draw one at its fine position. The marker is the record's own art (colour 0 transparent) as N x N blocks at the
 * fine position, clipped to the record's clip rectangle; a bar is a stroke in the library colour of the moment. 0 when
 * it cannot (no fine page, no colour): the original's record then draws it as before. */
static int draw_panel_item(drawlist *d, const hud_panel_item *it, const int32_t *v, int n)
{
    const int N = d->n;
    const uint16_t seg = (uint16_t)(it->kind == HPI_FPM ? v[1] : v[5]);
    drawlist_page *p = drawlist_page_of(d, seg);
    if (!p || !p->hi || p->n != N) return 0;
    canvas c = { p, 320 * N, 200 * N, N, DT_HUD_STATE_LINE };
    if (it->kind == HPI_FPM) {
        const int32_t *blk = v + 2;
        const int w = (int16_t)blk[6], h = (int16_t)blk[7];
        if (w <= 0 || h <= 0 || n - 14 != w * h) return 0;
        static F117_TLS uint8_t px[64000];
        for (int k = 0; k < w * h; k++) px[k] = (uint8_t)v[14 + k];
        c.tag = DT_HUD_STATE_TEXT;
        draw_art(&c, px, w, h, (int)floor(it->x0 * N + 0.5), (int)floor(it->y0 * N + 0.5), (int16_t)blk[10] * N,
                 (int16_t)blk[8] * N, ((int16_t)blk[11] + 1) * N, ((int16_t)blk[9] + 1) * N);
        return 1;
    }
    if (d->colour < 0) return 0;
    const double width = d->line_width ? d->line_width : N;
    thick_line(&c, (it->x0 + 0.5) * N, (it->y0 + 0.5) * N, (it->x1 + 0.5) * N, (it->y1 + 0.5) * N, width, d->colour, 0, 0, c.W, 91 * N);
    return 1;
}

/* ---- the moving map's arrow ('m', then its entry-73 blit) ----------------------------------------------------------- */
static int g_map_triangle;
static int g_marker_size = 100, g_marker_angle = 40;
static double g_marker_outline = 0;       /* R104: the dark outline round the triangle, in game pixels (0, the default: none; owner 11 Dec) */

void hud_overlay_map_marker_size(int percent) { g_marker_size = percent < 25 ? 25 : percent > 400 ? 400 : percent; }
void hud_overlay_map_marker_angle(int degrees) { g_marker_angle = degrees < 10 ? 10 : degrees > 120 ? 120 : degrees; }
void hud_overlay_map_marker_outline(double game_pixels) { g_marker_outline = game_pixels < 0 ? 0 : game_pixels > 4 ? 4 : game_pixels; }

/* R104 (owner 11 Dec): the outline's colour is set in RGB, black by default. The fine picture holds palette entries, so the entry nearest
 * the colour in the presented frame's palette is drawn (owner's choice: it then fades with the cockpit). Ties go to the lowest entry, so
 * black is entry 0 whenever entry 0 is black, as before the setting. Worked out on the main thread when the palette or the colour changes;
 * the replay reads one int. */
static uint32_t g_outline_rgb;
static uint8_t g_outline_pal[768];       /* eight bits a channel, as shown (palette_fade.h) */
static int g_outline_have_pal;
static volatile int g_outline_index;
static void outline_pick(void)
{
    if (!g_outline_have_pal) return;
    const int r = (int)(g_outline_rgb >> 16 & 255), g = (int)(g_outline_rgb >> 8 & 255), b = (int)(g_outline_rgb & 255);
    long best = -1;
    int at = 0;
    for (int i = 0; i < 256; i++) {
        const uint8_t *p = &g_outline_pal[i * 3];
        const int dr = p[0] - r, dg = p[1] - g, db = p[2] - b;
        const long e = 2L * dr * dr + 4L * dg * dg + 3L * db * db;
        if (best < 0 || e < best) { best = e; at = i; }
    }
    g_outline_index = at;
}
void hud_overlay_map_marker_outline_colour(uint32_t rgb) { g_outline_rgb = rgb & 0xFFFFFFu; outline_pick(); }
void hud_overlay_note_palette(const uint8_t *dac)
{
    if (!dac) return;
    uint8_t shown[768];
    palette_fade_expand8(dac, shown);
    if (g_outline_have_pal && !memcmp(g_outline_pal, shown, sizeof g_outline_pal)) return;
    memcpy(g_outline_pal, shown, sizeof g_outline_pal);
    g_outline_have_pal = 1;
    outline_pick();
}

void hud_overlay_map_triangle(int on)
{
    const char *e = getenv("F117_MAP_TRIANGLE");
    g_map_triangle = on && !(e && *e == '0');
}

/* A solid isosceles triangle, its nose along the heading, the middle of its length on (cx, cy) in cells. The shape is set
 * in screen proportions: a cell is 1.2 times as tall as it is wide. The sprite is 3 cells long, so 3.6 of its widths. The map's
 * own window clips it, as the game's copy of the window to the screen clips the sprite. */
static void fill_map_triangle(const canvas *c, const double x[3], const double y[3], int colour, int cl, int ct, int cr, int cb)
{
    double top = 1e9, bottom = -1e9;
    for (int k = 0; k < 3; k++) { if (y[k] < top) top = y[k]; if (y[k] > bottom) bottom = y[k]; }
    for (int row = (int)ceil(top - 0.5); row + 0.5 < bottom; row++) {                        /* each fine row: between the two edges its centre crosses */
        double l = 1e9, r = -1e9;
        for (int k = 0; k < 3; k++) {
            const int j = (k + 1) % 3;
            if ((y[k] <= row + 0.5) == (y[j] <= row + 0.5)) continue;
            const double at = x[k] + (x[j] - x[k]) * (row + 0.5 - y[k]) / (y[j] - y[k]);
            if (at < l) l = at;
            if (at > r) r = at;
        }
        if (r > l) fill_rect(c, l, row, r, row + 1, colour, cl, ct, cr, cb);
    }
}

/* R104 (GitHub #5, owner 11 Dec): zoomed in, the route's first leg is drawn white (pen 0Fh, VGAME 09216) and the triangle, white too, was lost on it, in
 * the original as well. With g_marker_outline above 0 the triangle is drawn over another (g_outline_index: black by default) whose every edge lies that many game pixels
 * further out, so the band is as wide along each edge and the corners stay sharp (owner, 14:42). The offset is taken in fine pixels, as they are shown:
 * the triangle scaled about its incentre by (inradius + band) / inradius. */
static void fill_map_outline(const canvas *c, const double x[3], const double y[3], double band, int colour, int cl, int ct, int cr, int cb)
{
    double len[3], per = 0;
    for (int k = 0; k < 3; k++) { const int a = (k + 1) % 3, b = (k + 2) % 3; len[k] = hypot(x[a] - x[b], y[a] - y[b]); per += len[k]; }
    const double area = fabs((x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0])) / 2;
    if (!(per > 0 && area > 0)) return;
    const double ix = (len[0] * x[0] + len[1] * x[1] + len[2] * x[2]) / per, iy = (len[0] * y[0] + len[1] * y[1] + len[2] * y[2]) / per;
    const double rin = 2 * area / per, grow = (rin + band) / rin;
    double ox[3], oy[3];
    for (int k = 0; k < 3; k++) { ox[k] = ix + (x[k] - ix) * grow; oy[k] = iy + (y[k] - iy) * grow; }
    fill_map_triangle(c, ox, oy, colour, cl, ct, cr, cb);
}
static void draw_map_triangle(const canvas *c, double cx, double cy, double hdg, int colour)
{
    enum { MAP_L = 74, MAP_T = 110, MAP_R = 151, MAP_B = 170 };
    const double half = 1.8 * g_marker_size / 100.0, wide = 2 * half * tan(g_marker_angle * (3.141592653589793 / 360.0));
    const double shape[3][2] = { { 0, half }, { wide, -half }, { -wide, -half } };      /* right of the heading, along it; in cell widths */
    const int N = c->n, cl = MAP_L * N, ct = MAP_T * N, cr = MAP_R * N, cb = MAP_B * N;
    const double a = hdg * (6.283185307179586 / 65536.0), sn = sin(a), cs = cos(a);
    double x[3], y[3];
    for (int k = 0; k < 3; k++) {
        x[k] = (cx + shape[k][0] * cs + shape[k][1] * sn) * N;
        y[k] = (cy + (shape[k][0] * sn - shape[k][1] * cs) / 1.2) * N;
    }
    if (g_marker_outline > 0) fill_map_outline(c, x, y, g_marker_outline * N, g_outline_index, cl, ct, cr, cb);
    fill_map_triangle(c, x, y, colour, cl, ct, cr, cb);
}

static int draw_map_arrow(drawlist *d, const int32_t *v, int n)
{
    hud_ov *o = &d->hud;
    double x, y;
    if (!hud_map_classify(&o->map, v, n, &x, &y)) return 0;
    drawlist_page *p = drawlist_page_of(d, (uint16_t)v[1]);
    if (!p || !p->hi || p->n != d->n) return 0;
    const int N = d->n;
    canvas c = { p, 320 * N, 200 * N, N, DT_HUD_STATE_TEXT };
    if (g_map_triangle && o->marks) return 1;
    if (g_map_triangle) {
        int colour = 0;
        for (int k = 0; k < 16 && !colour; k++) colour = o->map.art[k];
        if (colour) { draw_map_triangle(&c, x + 1, y + 1, o->map.c_hdg, colour); return 1; }   /* the sprite covers the cell of the position, rounded down, and one each side: on average its middle is the position itself */
    }
    draw_art(&c, o->map.art, 4, 4, (int)floor(x * N + 0.5), (int)floor(y * N + 0.5), 0, 0, c.W, c.H);
    return 1;
}

/* Cockpit map warning marks from VGAME 8719h: joined segments (caller 87BDh)
 * draw as smooth high-resolution strokes clipped to the map window, while
 * unjoined pulses (caller 8746h, join == 0) remain individual dots. */
static void draw_map_arc(const canvas *c, const int32_t *q, int width, int cl, int ct, int cr, int cb, double px, double py)
{
    const int blend = q[MM_KIND] == MAP_ARC_BLEND && q[MM_R] > 0;
    const double w = blend ? q[MM_R] / 65536.0 : 0.0;
    const double ax0 = q[MM_X0], ay0 = q[MM_Y0], ax1 = q[MM_X1], ay1 = q[MM_Y1];
    const double bx0 = blend ? (q[MM_CX] & 511) : ax0, by0 = blend ? (q[MM_CX] >> 9) : ay0;
    const double bx1 = blend ? (q[MM_CY] & 511) : ax1, by1 = blend ? (q[MM_CY] >> 9) : ay1;
    const double x0 = (ax0 + (bx0 - ax0) * w + 0.5 + px) * c->n;
    const double y0 = (ay0 + (by0 - ay0) * w + 0.5 + py) * c->n;
    const double x1 = (ax1 + (bx1 - ax1) * w + 0.5 + px) * c->n;
    const double y1 = (ay1 + (by1 - ay1) * w + 0.5 + py) * c->n;
    if ((q[MM_KEY] >> 12) == 0x8746 || (x0 == x1 && y0 == y1)) {
        const double h = width / 2.0;
        fill_rect(c, x0 - h, y0 - h, x0 + h, y0 + h, q[MM_COLOUR], cl, ct, cr, cb);
        return;
    }
    thick_line(c, x0, y0, x1, y1, width, q[MM_COLOUR], cl, ct, cr, cb);
}

/* Every moving mark on the cockpit map, on the display, in the order the game draws them, the player's marker last.
 * A dot covers the cells of its position rounded down, so on average it starts half a cell before the position. */
static void draw_map_marks(drawlist *d, char kind, const int32_t *v, int n)
{
    if (n < MW_HEAD || v[MW_COUNT] < 0 || n < MW_HEAD + MM_N * v[MW_COUNT]) return;
    drawlist_page *p = drawlist_page_of(d, (uint16_t)v[MW_SEG]);
    if (!p || !p->hi || p->n != d->n) return;
    const int N = d->n, cl = MAP_LEFT * N, ct = MAP_TOP * N, cr = MAP_RIGHT * N, cb = MAP_BOTTOM * N;
    canvas c = { p, 320 * N, 200 * N, N, DT_HUD_STATE_TEXT };
    const double px = v[MW_PX] / 65536.0, py = v[MW_PY] / 65536.0;
    for (int k = 0; k < v[MW_COUNT]; k++) {
        const int32_t *q = v + MW_HEAD + MM_N * k;
        if (q[MM_KIND] == MAP_ARC || q[MM_KIND] == MAP_ARC_BLEND) {
            draw_map_arc(&c, q, d->line_width ? d->line_width : N, cl, ct, cr, cb, px, py);
            continue;
        }
        double x0, y0, x1, y1;
        map_marks_screen(v, q[MM_X0] / 256.0, q[MM_Y0] / 256.0, &x0, &y0);
        if (q[MM_KIND] == MAP_DOT) {
            const double side = q[MM_X1];
            if (q[MM_Y1]) { x0 = floor(x0) + 0.5; y0 = floor(0x8B + floor((y0 - 0x8B) / 0.75) * 0.75) + 0.5; }
            x0 += px; y0 += py;
            fill_rect(&c, (x0 - 0.5) * N, (y0 - 0.5) * N, (x0 - 0.5 + side) * N, (y0 - 0.5 + side) * N, q[MM_COLOUR], cl, ct, cr, cb);
            continue;
        }
        map_marks_screen(v, q[MM_X1] / 256.0, q[MM_Y1] / 256.0, &x1, &y1);
        thick_line(&c, (x0 + px) * N, (y0 + py) * N, (x1 + px) * N, (y1 + py) * N, d->line_width ? d->line_width : N, q[MM_COLOUR], cl, ct, cr, cb);
    }
    /* R104 (owner 11 Dec): the triangle stays on top. The legs and arcs of an arcs record are drawn straight onto the display, over the map
     * the page already shows, whose triangle they crossed (the route's white first leg broke its outline): that triangle is drawn again after them. */
    hud_ov *o = &d->hud;
    int slot = o->tri[0].colour && o->tri[0].seg == v[MW_SEG] ? 0 : o->tri[1].colour && o->tri[1].seg == v[MW_SEG] ? 1 : -1;
    if (kind == MAP_ARCS_RECORD) {
        if (slot >= 0) draw_map_triangle(&c, o->tri[slot].x, o->tri[slot].y, o->tri[slot].hdg, o->tri[slot].colour);
        return;
    }
    if (slot < 0) slot = !o->tri[0].colour ? 0 : 1;
    o->tri[slot].seg = v[MW_SEG];
    o->tri[slot].colour = v[MW_COLOUR];
    if (v[MW_COLOUR]) {
        double x, y;
        map_marks_screen(v, v[MW_X] / 256.0, v[MW_Y] / 256.0, &x, &y);
        x += px; y += py;
        draw_map_triangle(&c, x, y, v[MW_HDG] / 256.0, v[MW_COLOUR]);
        o->tri[slot].x = x; o->tri[slot].y = y; o->tri[slot].hdg = v[MW_HDG] / 256.0;
    }
}

/* The record a GLIDE_RECORD announced, drawn at its exact place: 1 when done (the game's own is then run without the fine picture), 0 when it is not the one meant
 * or cannot be drawn finely. */
/* A scaled picture (graphics entry 22, drawlist.c scaled_sprite: the smoke and flames in the right display) at a fractional place and size: every source pixel gets its even
 * share of the box, kept to the block's window. The cells of either picture, the game's or this one, are marked as fine geometry, so the flat guard leaves them alone. */
static int draw_glide_sprite(drawlist_page *p, int N, const int32_t *g, const int32_t *v, int n)
{
    if (n < 22 || (int16_t)v[15] <= 0 || (int16_t)v[16] <= 0 || v[19] <= 0 || v[20] <= 0 || v[21] <= 0 || v[21] > n - 22) return 0;
    const int32_t *blk = v + 2, *data = v + 22;
    const int sw = v[19], sh = v[20], left = (int16_t)blk[9], top = (int16_t)blk[7], right = (int16_t)blk[10] + 1, bottom = (int16_t)blk[8] + 1, W = 320 * N;
    if (left < 0 || top < 0 || right > 320 || bottom > 200 || g[3] <= 0 || g[4] <= 0) return 0;
    const double x0 = (left + g[1] / 256.0) * N, y0 = (top + g[2] / 256.0) * N, pw = g[3] / 256.0 * N / sw, ph = g[4] / 256.0 * N / sh;
    int32_t at = 0;
    for (int j = 0; j < sh && at + 4 <= v[21]; j++) {
        const int len = (data[at] & 255) | (data[at + 1] & 255) << 8, lead = (data[at + 2] & 255) | (data[at + 3] & 255) << 8;
        if (at + 4 + len > v[21]) break;
        int r0 = (int)ceil(y0 + j * ph - 0.5), r1 = (int)ceil(y0 + (j + 1) * ph - 0.5);
        if (r0 < top * N) r0 = top * N;
        if (r1 > bottom * N) r1 = bottom * N;
        for (int i = 0; i < len && lead + i < sw && r1 > r0; i++) {
            const uint8_t c = (uint8_t)data[at + 4 + i];
            if (!c) continue;
            int c0 = (int)ceil(x0 + (lead + i) * pw - 0.5), c1 = (int)ceil(x0 + (lead + i + 1) * pw - 0.5);
            if (c0 < left * N) c0 = left * N;
            if (c1 > right * N) c1 = right * N;
            for (int y = r0; y < r1 && c1 > c0; y++) {
                memset(p->hi + (size_t)y * W + c0, c, (size_t)(c1 - c0));
                if (p->tag) memset(p->tag + (size_t)y * W + c0, DT_SPRITE_RLE, (size_t)(c1 - c0));
            }
        }
        at += 4 + len;
    }
    const int gx = left + (int16_t)v[13], gy = top + (int16_t)v[14];
    int cx0 = (int)floor(x0 / N), cx1 = (int)ceil(x0 / N + g[3] / 256.0), cy0 = (int)floor(y0 / N), cy1 = (int)ceil(y0 / N + g[4] / 256.0);
    if (gx < cx0) cx0 = gx; if (gx + (int16_t)v[15] > cx1) cx1 = gx + (int16_t)v[15];
    if (gy < cy0) cy0 = gy; if (gy + (int16_t)v[16] > cy1) cy1 = gy + (int16_t)v[16];
    for (int y = cy0 < top ? top : cy0; y < cy1 && y < bottom; y++)
        for (int x = cx0 < left ? left : cx0; x < cx1 && x < right; x++) { const unsigned a = (unsigned)(y * 320 + x); p->strokes[a >> 3] |= (uint8_t)(1u << (a & 7)); }
    return 1;
}
/* The moving map between two centres (R170): the window just shown is moved by up to half an old pixel, its edge filling what comes free. */
static void move_map(drawlist *d, const int32_t *g, const int32_t *v)
{
    drawlist_page *p = drawlist_page_of(d, (uint16_t)v[9]);
    const int N = d->n, W = 320 * N, left = v[4] * N, top = v[5] * N, w = v[6] * N, h = v[7] * N;
    const int sx = (int)lround(g[1] / 256.0 * N), sy = (int)lround(g[2] / 256.0 * N);
    if (!p || !p->hi || p->n != N || (!sx && !sy) || abs(sx) >= w || abs(sy) >= h || v[4] < 0 || v[5] < 0 || v[4] + v[6] > 320 || v[5] + v[7] > 200) return;
    for (int which = 0; which < 2; which++) {
        uint8_t *at = which ? p->tag : p->hi;
        if (!at) continue;
        for (int k = 0; k < h; k++) {
            const int y = sy > 0 ? h - 1 - k : k;
            int from = y - sy; if (from < 0) from = 0; if (from >= h) from = h - 1;
            uint8_t *to = at + (size_t)(top + y) * W + left;
            const uint8_t *src = at + (size_t)(top + from) * W + left;
            const uint8_t first = src[0], end = src[w - 1];
            memmove(to + (sx > 0 ? sx : 0), src + (sx < 0 ? -sx : 0), (size_t)(w - abs(sx)));
            if (sx > 0) memset(to, first, (size_t)sx); else if (sx < 0) memset(to + w + sx, end, (size_t)-sx);
        }
    }
    for (int y = v[5]; y < v[5] + v[7]; y++) for (int x = v[4]; x < v[4] + v[6]; x++) { const unsigned a = (unsigned)(y * 320 + x); p->strokes[a >> 3] |= (uint8_t)(1u << (a & 7)); }
}
static int draw_glide(drawlist *d, char kind, const int32_t *v, int n)
{
    hud_ov *o = &d->hud;
    const int N = d->n, what = o->glide.what;
    const int32_t *g = o->glide.v;
    if (kind == 'K') return 0;                                         /* a line's colour comes between */
    if (kind != (what == GLIDE_PICTURE ? 'S' : what == GLIDE_TEXT ? 'T' : what == GLIDE_SPRITE ? 'W' : 'N')) return 0;
    if (--o->glide.left <= 0) o->glide.what = GLIDE_NONE;
    drawlist_page *p = drawlist_page_of(d, (uint16_t)(kind == 'N' ? (n >= 7 ? v[5] : d->seg) : (n >= 2 ? v[1] : 0)));
    if (!p || !p->hi || p->n != N) return 0;
    if (kind == 'W') return draw_glide_sprite(p, N, g, v, n);
    canvas c = { p, 320 * N, 200 * N, N, DT_HUD_STATE_LINE };
    if (kind == 'S') {
        if (n < 14) return 0;
        const int32_t *blk = v + 2;
        const int w = (int16_t)blk[6], h = (int16_t)blk[7];
        if (w <= 0 || h <= 0 || n - 14 != w * h || w * h > HUD_ART_MAX) return 0;
        uint8_t px[HUD_ART_MAX];
        for (int k = 0; k < w * h; k++) px[k] = (uint8_t)v[14 + k];
        c.tag = DT_HUD_STATE_TEXT;
        draw_art(&c, px, w, h, (int)floor(((int16_t)blk[4] + g[1] / 256.0) * N + 0.5), (int)floor(((int16_t)blk[5] + g[2] / 256.0) * N + 0.5), (int16_t)blk[10] * N,
                 (int16_t)blk[8] * N, ((int16_t)blk[11] + 1) * N, ((int16_t)blk[9] + 1) * N);
        return 1;
    }
    if (kind == 'T') {
        if (n < 14 || v[13] <= 0 || v[13] > HUD_TEXT_MAX || 14 + v[13] > n || v[8] < 0 || v[8] >= HUD_FONTS || !o->font[v[8]].valid) return 0;
        hud_fprim f;
        memset(&f, 0, sizeof f);
        f.type = HF_TEXT; f.entry = (uint8_t)v[0]; f.ntext = (uint8_t)v[13];
        for (int k = 0; k < 11; k++) f.blk[k] = (uint16_t)v[2 + k];
        for (int k = 0; k < v[13]; k++) f.text[k] = (uint8_t)v[14 + k];
        f.x0 = ((int16_t)f.blk[4] + g[1] / 256.0) * N; f.y0 = ((int16_t)f.blk[5] + g[2] / 256.0) * N;
        c.tag = DT_HUD_STATE_TEXT;
        draw_text(&c, &f, &o->font[f.blk[6]]);
        return 1;
    }
    if (n < 4 || d->colour < 0) return 0;
    const int org = (n >= 7 ? v[6] : d->origin) & 0xFFFF, ox = org % 320, oy = org / 320;      /* as drawlist.c's own 'N' */
    const double sx[2] = { (int16_t)v[0] + ox, (int16_t)v[2] + ox }, sy[2] = { (int16_t)v[1] + oy, (int16_t)v[3] + oy };
    double x0, y0, x1, y1;
    int cl = 0, ct = 0, cr = c.W, cb = c.H;
    if (what == GLIDE_LINE) {
        x0 = g[1] / 256.0; y0 = g[2] / 256.0; x1 = g[3] / 256.0; y1 = g[4] / 256.0;
        const double dx = x1 - x0, dy = y1 - y0, len = sqrt(dx * dx + dy * dy), near_by = g[9] ? 64.0 : 6.0;      /* a line to a projected point: the game's end stands where the step's attitude puts it */
        for (int k = 0; k < 2; k++)                                    /* the game's line, clipped, must lie along it */
            if (len > 0.5 ? fabs((sx[k] - x0) * dy - (sy[k] - y0) * dx) > near_by * len : fabs(sx[k] - x0) + fabs(sy[k] - y0) > 5.0) return 0;
        cl = g[5] * N; cr = (g[6] + 1) * N; ct = g[7] * N; cb = (g[8] + 1) * N;
    } else { x0 = sx[0] + g[1] / 256.0; x1 = sx[1] + g[1] / 256.0; y0 = sy[0] + g[2] / 256.0; y1 = sy[1] + g[2] / 256.0; }
    thick_line(&c, (x0 + 0.5) * N, (y0 + 0.5) * N, (x1 + 0.5) * N, (y1 + 0.5) * N, d->line_width ? d->line_width : N, d->colour, cl, ct, cr, cb);
    return 1;
}

int hud_overlay_hook(drawlist *d, char kind, const int32_t *v, int n)
{
    hud_ov *o = &d->hud;
    if (kind == GLIDE_RECORD) {
        o->glide.what = GLIDE_NONE;
        if (n == GLIDE_WORDS && d->n > 1 && hud_overlay_enabled()) {
            memcpy(o->glide.v, v, sizeof o->glide.v);
            o->glide.what = v[0]; o->glide.left = v[0] == GLIDE_BOX ? 4 : 1;
            if (v[9] && o->box.have && o->box.x == v[10] && o->box.y == v[11]) {
                if (v[0] == GLIDE_TEXT) { o->glide.v[1] = o->box.dx; o->glide.v[2] = o->box.dy; }
                else if (v[0] == GLIDE_LINE) { o->glide.v[3] = v[10] * 256 + o->box.dx - 128; o->glide.v[4] = v[11] * 256 + o->box.dy - 128; }
            }
        }
        return 1;
    }
    if (kind == 'P') o->glide.what = GLIDE_NONE;
    if (o->glide.what == GLIDE_MAP) {
        o->glide.what = GLIDE_NONE;
        if (kind == 'C' && n >= 10) { drawlist_record_plain(d, kind, v, n); move_map(d, o->glide.v, v); return 1; }
    }
    if (kind == 'P') o->box.have = 0;
    if (kind == 'N' && n >= 17 && v[7] && (v[16] & 2)) {               /* a box round a target at its fractional point: its name, drawn next, stands with it */
        o->box.have = 1; o->box.x = v[10]; o->box.y = v[11];
        o->box.dx = (int32_t)(v[8] - v[10] * 65536) / 256; o->box.dy = (int32_t)(v[9] - v[11] * 65536) / 256;
    }
    if (kind == 'T' && o->glide.what == GLIDE_TEXT) hud_fonts_note(o, v, n);
    if (o->glide.what && draw_glide(d, kind, v, n)) { run_without_fine(d, kind, v, n); return 1; }
    const int marks = g_map_triangle && d->n > 1 && hud_overlay_enabled();
    if (marks && kind == MAP_MARKS_RECORD) { o->marks = 1; draw_map_marks(d, kind, v, n); return 1; }
    if (marks && kind == MAP_ARCS_RECORD) { draw_map_marks(d, kind, v, n); return 1; }
    if (marks && kind == 'N' && n == 8 && v[7] == MAP_MARK_LINE_MAGIC) { run_without_fine(d, kind, v, n); return 1; }
    switch (kind) {
    case 'P':
        o->cover.active = 0;
        end_panel(o);
        o->panel_valid = 0;
        o->map_valid = 0;
        return 0;
    case 'h':
        return begin_pass(d, v, n);
    case 'p':
        return begin_panel(d, v, n);
    case 'm': {
        /* the skeleton's words recognise the blit; the drawn state's arrow (the held older frame's) is what is drawn */
        static F117_TLS hud_map ms;
        o->map_valid = hud_overlay_enabled() && d->n > 1 && hud_map_load(v, n, &ms) && hud_map_load_drawn(v, n, &o->map);
        if (o->map_valid) {
            o->map.x0 = ms.x0; o->map.y0 = ms.y0; o->map.ox = ms.ox; o->map.oy = ms.oy; o->map.zoom = ms.zoom;
            o->map.sx_screen = ms.sx_screen; o->map.sy_screen = ms.sy_screen;
            o->map.src_x = ms.src_x;                   /* the blit's own source; the art may be the older frame's */
        }
        return 1;
    }
    case 'T':
        hud_fonts_note(o, v, n);
        /* fall through */
    case 'K': case 'N': case 'H': case 'S': {
        int handled = 0;
        if (o->cover.active) {
            const int r = hud_cover_step(&o->cover, kind, v, n);
            if (r != HC_NONE && r != HC_MISMATCH && kind == 'S' && o->cover.last == HI_RETICLE) hud_art_note(o, v, n);
            if (r == HC_REPLACED) { o->replaced++; run_without_fine(d, kind, v, n); return 1; }
            if (r == HC_KEPT) o->kept++;
            if (r == HC_MISMATCH) o->mismatched++;
            handled = r != HC_NONE;
        }
        if (!handled && o->pcover.active && kind != 'H') {
            const int r = hud_pcover_step(&o->pcover, kind, v, n);
            if (r != HC_NONE && kind == 'S' && o->pcover.last == PI_FPM) hud_art_note(o, v, n);
            if (r == HC_REPLACED) {
                /* the fine items were drawn on the page of the moment the pass began: a record for another page left it */
                const int seg = kind == 'N' ? (n >= 6 ? v[5] : -1) : (n >= 2 ? v[1] : -1);
                if (seg != o->pcover_seg) o->mismatched++;
                o->panel_replaced++;
                run_without_fine(d, kind, v, n);
                return 1;
            }
            handled = r != HC_NONE;
        }
        if (!handled && o->map_valid && kind == 'S' && n >= 1 && v[0] == 73) {
            o->map_valid = 0;
            if (draw_map_arrow(d, v, n)) { o->map_drawn++; run_without_fine(d, kind, v, n); return 1; }
            o->map_kept++;
            return 0;
        }
        if (!handled && o->panel_valid && (kind == 'S' || kind == 'N')) {
            hud_panel_item it;
            if (hud_panel_classify(&o->panel, kind, v, n, &it) && draw_panel_item(d, &it, v, n)) {
                o->panel_replaced++;
                run_without_fine(d, kind, v, n);
                return 1;
            }
        }
        return 0;
    }
    default:
        return 0;
    }
}
