/* manual.c - the Manual tab's logic and text (see manual.h). */
#include "manual.h"

#include "settings.h"

#include <stdio.h>
#include <string.h>

static const double ZOOMS[] = { 1.0, 1.25, 1.5, 2.0, 2.5, 3.0, 4.0 };
enum { NZOOMS = sizeof ZOOMS / sizeof ZOOMS[0], LIST_X = 40, LIST_Y = MANUAL_TOP + 2, LIST_W = 560, LIST_TOP = LIST_Y + 28, LIST_H = 28 + MANUAL_CONTENTS_LINES * 16 + 14 };
#define STEP 0.15                       /* one press of an arrow, or a notch of the wheel: this much of the view */

static double limit(double v, double page, double view)        /* the page's edges stay at the view's */
{
    const double most = page > view ? 1.0 - view / page : 0.0;
    return v > most ? most : v < 0.0 ? 0.0 : v;
}

static void settle(manual_state *s) { s->x = limit(s->x, s->page_w, s->view_w); s->y = limit(s->y, s->page_h, s->view_h); }

static void show(manual_state *s, int page, int end)           /* end: at its foot, coming back from the next page */
{
    if (page < 0 || page >= s->pages) return;
    s->page = page;
    s->y = end ? 1.0 : 0.0;
    settle(s);
}

void manual_opened(manual_state *s)
{
    s->pages = 0;
    s->entries = NULL;
    s->count = 0;
    s->contents = 0;
    s->typed = -1;
    s->wheel = 0;
}

void manual_loaded(manual_state *s, int pages, const pdfoutline_entry *entries, int count)
{
    s->pages = pages;
    s->entries = entries;
    s->count = count;
    if (s->page >= pages) { s->page = 0; s->zoom = 0; s->x = s->y = 0; }
}

int manual_section(const manual_state *s)
{
    int at = -1;
    for (int i = 0; i < s->count; i++) if (s->entries[i].page <= s->page && (at < 0 || s->entries[i].page >= s->entries[at].page)) at = i;
    if (at < 0) return -1;
    while (at > 0 && s->entries[at].page == s->page && s->entries[at - 1].page == s->page) at--;   /* the first of several that begin on this page */
    return at;
}

static void list_show(manual_state *s)
{
    if (s->cursor < 0) s->cursor = 0;
    if (s->cursor >= s->count) s->cursor = s->count - 1;
    if (s->cursor < s->top) s->top = s->cursor;
    if (s->cursor >= s->top + MANUAL_CONTENTS_LINES) s->top = s->cursor - MANUAL_CONTENTS_LINES + 1;
}

static void list_choose(manual_state *s)
{
    show(s, s->entries[s->cursor].page, 0);
    s->contents = 0;
}

static void zoom_by(manual_state *s, int step)
{
    const int to = s->zoom + step;
    if (to < 0 || to >= (int)NZOOMS || s->page_w <= 0 || s->page_h <= 0) return;
    const double k = ZOOMS[to] / ZOOMS[s->zoom];
    /* what is in the middle of the view stays there */
    const double cx = s->page_w > s->view_w ? s->x + s->view_w / s->page_w / 2 : 0.5, cy = s->page_h > s->view_h ? s->y + s->view_h / s->page_h / 2 : 0.5;
    s->zoom = to;
    s->page_w *= k; s->page_h *= k;
    s->x = cx - s->view_w / s->page_w / 2;
    s->y = cy - s->view_h / s->page_h / 2;
    settle(s);
}

/* Scroll by a part of the view; 1 when the page moved. */
static int scroll(manual_state *s, double right, double down)
{
    const double x = s->x, y = s->y;
    if (s->page_w <= 0 || s->page_h <= 0) return 0;
    s->x += right * s->view_w / s->page_w;
    s->y += down * s->view_h / s->page_h;
    settle(s);
    const double dx = s->x - x, dy = s->y - y;
    return dx > 1e-9 || dx < -1e-9 || dy > 1e-9 || dy < -1e-9;
}

static void turn(manual_state *s, int by) { show(s, s->page + by, 0); }

int manual_press(manual_state *s, int key, int repeat)
{
    if (s->contents) {
        switch (key) {
        case MANUAL_UP: s->cursor = s->cursor > 0 ? s->cursor - 1 : repeat ? 0 : s->count - 1; break;
        case MANUAL_DOWN: s->cursor = s->cursor + 1 < s->count ? s->cursor + 1 : repeat ? s->cursor : 0; break;
        case MANUAL_LEFT: do s->cursor--; while (s->cursor > 0 && s->entries[s->cursor].level); break;                    /* the chapter before */
        case MANUAL_RIGHT: { int i = s->cursor + 1; while (i < s->count && s->entries[i].level) i++; if (i < s->count) s->cursor = i; break; }
        case MANUAL_PAGEUP: s->cursor -= MANUAL_CONTENTS_LINES - 1; break;
        case MANUAL_PAGEDOWN: s->cursor += MANUAL_CONTENTS_LINES - 1; break;
        case MANUAL_HOME: s->cursor = 0; break;
        case MANUAL_END: s->cursor = s->count - 1; break;
        case MANUAL_ENTER: if (!repeat) list_choose(s); return 0;
        case MANUAL_ESC: case MANUAL_BACKSPACE: s->contents = 0; return 0;
        default: return 0;
        }
        list_show(s);
        return 0;
    }
    if (key == MANUAL_ESC) {
        if (s->typed < 0) return 1;
        s->typed = -1;
        return 0;
    }
    if (!s->pages) return 0;
    if (key >= MANUAL_DIGIT0 && key < MANUAL_DIGIT0 + 10) {
        const int digit = key - MANUAL_DIGIT0;
        if (s->typed < 0) s->typed = digit;
        else if (s->typed < 1000) s->typed = s->typed * 10 + digit;
        return 0;
    }
    if (s->typed >= 0 && (key == MANUAL_ENTER || key == MANUAL_BACKSPACE)) {
        if (key == MANUAL_BACKSPACE) { s->typed = s->typed >= 10 ? s->typed / 10 : -1; return 0; }
        show(s, s->typed < 1 ? 0 : s->typed > s->pages ? s->pages - 1 : s->typed - 1, 0);
        s->typed = -1;
        return 0;
    }
    s->typed = -1;
    const int whole = s->page_h <= s->view_h + 0.5, next_ok = !repeat || !s->zoom;
    switch (key) {
    case MANUAL_UP: if (!scroll(s, 0, -STEP) && next_ok) show(s, s->page - 1, !whole); break;
    case MANUAL_DOWN: if (!scroll(s, 0, STEP) && next_ok) turn(s, 1); break;
    case MANUAL_LEFT: if (!scroll(s, -STEP, 0) && next_ok) turn(s, -1); break;
    case MANUAL_RIGHT: if (!scroll(s, STEP, 0) && next_ok) turn(s, 1); break;
    case MANUAL_PAGEUP: turn(s, -1); break;
    case MANUAL_PAGEDOWN: turn(s, 1); break;
    case MANUAL_HOME: show(s, 0, 0); break;
    case MANUAL_END: show(s, s->pages - 1, 0); break;
    case MANUAL_ZOOM_IN: zoom_by(s, 1); break;
    case MANUAL_ZOOM_OUT: zoom_by(s, -1); break;
    case MANUAL_ENTER:
        if (s->count && !repeat) {
            const int at = manual_section(s);
            s->contents = 1;
            s->cursor = at < 0 ? 0 : at;
            s->top = s->cursor - MANUAL_CONTENTS_LINES / 2;
            if (s->top > s->count - MANUAL_CONTENTS_LINES) s->top = s->count - MANUAL_CONTENTS_LINES;
            if (s->top < 0) s->top = 0;
        }
        break;
    default: break;
    }
    return 0;
}

/* Whole notches: a touchpad sends many small parts of one. */
static int whole_notches(manual_state *s, double notches)
{
    if ((s->wheel > 0 && notches < 0) || (s->wheel < 0 && notches > 0)) s->wheel = 0;
    s->wheel += notches;
    const int n = (int)s->wheel;
    s->wheel -= n;
    return n;
}

void manual_wheel(manual_state *s, double notches, int zoom)
{
    int n;
    if (s->contents) {
        if (!(n = whole_notches(s, notches))) return;
        s->top -= 3 * n;
        if (s->top > s->count - MANUAL_CONTENTS_LINES) s->top = s->count - MANUAL_CONTENTS_LINES;
        if (s->top < 0) s->top = 0;
        if (s->cursor < s->top) s->cursor = s->top;
        if (s->cursor >= s->top + MANUAL_CONTENTS_LINES) s->cursor = s->top + MANUAL_CONTENTS_LINES - 1;
        return;
    }
    if (!s->pages || notches == 0) return;
    if (!zoom && scroll(s, 0, -notches * STEP)) { s->wheel = 0; return; }
    if (!(n = whole_notches(s, notches))) return;
    if (zoom) zoom_by(s, n > 0 ? 1 : -1);
    else show(s, s->page + (n > 0 ? -1 : 1), n > 0 && s->page_h > s->view_h + 0.5);
}

void manual_drag(manual_state *s, double dx, double dy)
{
    if (s->contents || s->page_w <= 0 || s->page_h <= 0) return;
    s->x -= dx / s->page_w;
    s->y -= dy / s->page_h;
    settle(s);
}

void manual_point(manual_state *s, int x, int y, int click)
{
    if (!s->contents || x < LIST_X || x >= LIST_X + LIST_W || y < LIST_TOP) return;
    const int line = (y - LIST_TOP) / 16;
    if (line >= MANUAL_CONTENTS_LINES || s->top + line >= s->count) return;
    s->cursor = s->top + line;
    if (click) list_choose(s);
}

void manual_place(manual_state *s, double vw, double vh, double w, double h, double *x, double *y, double *pw, double *ph)
{
    const double fit = vw / w < vh / h ? vw / w : vh / h;
    s->view_w = vw; s->view_h = vh;
    s->page_w = w * fit * ZOOMS[s->zoom];
    s->page_h = h * fit * ZOOMS[s->zoom];
    settle(s);
    *pw = s->page_w; *ph = s->page_h;
    *x = s->page_w > vw ? -s->x * s->page_w : (vw - s->page_w) / 2;
    *y = s->page_h > vh ? -s->y * s->page_h : (vh - s->page_h) / 2;
}

static void box(uint32_t *px, int x0, int y0, int w, int h, uint32_t fill, uint32_t edge)
{
    for (int y = y0; y < y0 + h; y++)
        for (int x = x0; x < x0 + w; x++)
            px[y * MANUAL_W + x] = x < x0 + 2 || x >= x0 + w - 2 || y < y0 + 2 || y >= y0 + h - 2 ? edge : fill;
}

static void text(uint32_t *px, int x, int y, const char *t, uint32_t colour) { settings_text_at(px, MANUAL_W, MANUAL_H, x, y, t, colour); }

void manual_render(const manual_state *s, const char *message, uint32_t *px)
{
    char line[96];
    if (message) {
        box(px, 100, 140, 440, 104, 0xFF101820u, 0xFFA0A0A0u);
        settings_wrapped_at(px, MANUAL_W, MANUAL_H, 116, 154, message, 51, 5, 0xFFD0D0D0u);
    }
    if (s->contents) {
        box(px, LIST_X, LIST_Y, LIST_W, LIST_H, 0xFF101820u, 0xFFA0A0A0u);
        text(px, LIST_X + 16, LIST_Y + 8, "CONTENTS", 0xFFFFFFFFu);
        if (s->top > 0) text(px, LIST_X + LIST_W - 40, LIST_Y + 8, "^", 0xFF909090u);
        if (s->top + MANUAL_CONTENTS_LINES < s->count) text(px, LIST_X + LIST_W - 24, LIST_Y + 8, "v", 0xFF909090u);
        for (int i = s->top; i < s->top + MANUAL_CONTENTS_LINES && i < s->count; i++) {
            const pdfoutline_entry *e = &s->entries[i];
            const int y = LIST_TOP + (i - s->top) * 16, on = i == s->cursor, indent = 2 * (e->level < 6 ? e->level : 6);
            const uint32_t colour = on ? 0xFFFFE060u : e->level ? 0xFFD0D0D0u : 0xFF60C8D8u;
            if (on) box(px, LIST_X + 6, y, LIST_W - 12, 16, 0xFF283848u, 0xFF283848u);
            const int room = 59 - indent;
            snprintf(line, sizeof line, (int)strlen(e->title) > room ? "%.*s..." : "%.*s", (int)strlen(e->title) > room ? room - 3 : room, e->title);
            text(px, LIST_X + 24 + 8 * indent, y, line, colour);
            snprintf(line, sizeof line, "%4d", e->page + 1);
            text(px, LIST_X + LIST_W - 52, y, line, colour);
            if (on) text(px, LIST_X + 10, y, ">", colour);
        }
    }
    /* the footer: where the reader is on the left, the keys on the right */
    for (int y = MANUAL_BOTTOM + 2; y < MANUAL_H - 2; y++) for (int x = 0; x < MANUAL_W; x++) px[y * MANUAL_W + x] = 0xFF101820u;
    const int fy = MANUAL_BOTTOM + 5;
    const char *keys = s->contents ? "Left/Right: chapter  Enter: open  Esc: back" : s->typed >= 0 ? "Enter: go there  Esc: cancel" :
                       !s->pages ? "Esc: close" : s->count ? "Enter: contents  +/-: size  Esc: close" : "Number: page  +/-: size  Esc: close";
    text(px, MANUAL_W - 12 - 8 * (int)strlen(keys), fy, keys, 0xFF909090u);
    if (!s->pages) return;
    if (s->typed >= 0) { snprintf(line, sizeof line, "Go to page %d_ of %d", s->typed, s->pages); text(px, 12, fy, line, 0xFFFFE060u); return; }
    const int at = manual_section(s), used = snprintf(line, sizeof line, "Page %d of %d", s->page + 1, s->pages), room = 76 - (int)strlen(keys) - used - 2;
    text(px, 12, fy, line, 0xFFD0D0D0u);
    if (at >= 0 && room >= 8) {
        const char *t = s->entries[at].title;
        snprintf(line, sizeof line, (int)strlen(t) > room ? "%.*s..." : "%.*s", (int)strlen(t) > room ? room - 3 : room, t);
        text(px, 12 + 8 * (used + 2), fy, line, 0xFF60C8D8u);
    }
}
