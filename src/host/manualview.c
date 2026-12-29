/* manualview.c - the Manual tab in the window (see manualview.h). */
#include "manualview.h"

#include "keyref.h"
#include "manual.h"
#include "manualtext.h"
#include "pdfdoc.h"
#include "pdfoutline.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { CONTENTS_MAX = 512, WANTS = 4, KEPT = 8, LARGEST = 5000 };      /* LARGEST: pixels along a page's longer side; the scan holds no more */

typedef struct { int page, w, h; } want;                               /* a page and the size asked for */
typedef struct { want asked; int w, h; uint32_t *px; } drawn;          /* px NULL: it could not be drawn */
typedef struct { want asked; int w, h, used; SDL_Texture *tex; } kept;
typedef struct { int pages; float *size; pdfoutline_entry *entries; int count, known; manualtext text; } book;       /* known: the text is there */

static struct {
    /* shared with the worker, under the lock */
    SDL_Thread *thread;
    SDL_Mutex *lock;
    SDL_Condition *wake;
    int quit, open, failed;
    char path[1024], why[160];
    book *book;                                                        /* freed by the worker, and only after the manual was closed */
    want wants[WANTS], busy;
    int nwants;
    drawn ready[4];
    int nready;
    /* the main thread's */
    manual_state s;
    int seen, frame, found, dragging;
    kept pages[KEPT];
    SDL_FRect at;
} G;

static int same(const want *a, const want *b) { return a->page == b->page && abs(a->w - b->w) <= 1 && abs(a->h - b->h) <= 1; }

/* ---- the worker ---- */

static void book_free(book *b) { if (b) { manualtext_free(&b->text); free(b->size); free(b->entries); free(b); } }

static book *book_read(pdfdoc *d, const char *path)
{
    book *b = (book *)calloc(1, sizeof *b);
    if (!b) return NULL;
    b->pages = pdfdoc_pages(d);
    b->size = (float *)malloc((size_t)b->pages * 2 * sizeof *b->size);
    b->entries = (pdfoutline_entry *)malloc(CONTENTS_MAX * sizeof *b->entries);
    if (!b->size || !b->entries) { book_free(b); return NULL; }
    for (int i = 0; i < b->pages; i++) if (!pdfdoc_page_size(d, i, &b->size[2 * i], &b->size[2 * i + 1])) { b->size[2 * i] = 612; b->size[2 * i + 1] = 792; }
    size_t n = 0;
    void *file = SDL_LoadFile(path, &n);
    if (file) {
        b->count = pdfoutline_read((const uint8_t *)file, n, b->entries, CONTENTS_MAX);
        b->known = manualtext_open((const uint8_t *)file, n, &b->text) && b->text.pages == b->pages;
        fprintf(stderr, "[manual] %d pages, %d entries in the contents, %s\n", b->pages, b->count, b->known ? "its words are known" : "no search for this file");
    }
    SDL_free(file);
    return b;
}

static int SDLCALL worker(void *unused)
{
    pdfdoc *doc = NULL;
    (void)unused;
    SDL_LockMutex(G.lock);
    for (;;) {
        if (doc && (!G.open || G.quit)) {                              /* closed: let go of everything */
            book *b = G.book;
            G.book = NULL;
            G.nwants = 0;
            SDL_UnlockMutex(G.lock);
            book_free(b);
            pdfdoc_close(doc);
            doc = NULL;
            SDL_LockMutex(G.lock);
        } else if (G.quit) break;
        else if (G.open && !doc && !G.failed) {
            char path[sizeof G.path], why[sizeof G.why] = "The manual could not be read.";
            memcpy(path, G.path, sizeof path);
            SDL_UnlockMutex(G.lock);
            doc = pdfdoc_open(path, why, sizeof why);
            book *b = doc ? book_read(doc, path) : NULL;
            if (doc && !b) { pdfdoc_close(doc); doc = NULL; }
            SDL_LockMutex(G.lock);
            G.book = b;
            if (!doc) { G.failed = 1; memcpy(G.why, why, sizeof G.why); }
        } else if (doc && G.nwants && G.nready < (int)SDL_arraysize(G.ready)) {
            drawn r;
            SDL_zero(r);
            r.asked = G.busy = G.wants[0];
            memmove(G.wants, G.wants + 1, (size_t)--G.nwants * sizeof G.wants[0]);
            SDL_UnlockMutex(G.lock);
            r.px = pdfdoc_render(doc, r.asked.page, r.asked.w, r.asked.h, &r.w, &r.h);
            SDL_LockMutex(G.lock);
            G.busy.page = -1;
            if (G.open) G.ready[G.nready++] = r; else free(r.px);
        } else SDL_WaitCondition(G.wake, G.lock);
    }
    SDL_UnlockMutex(G.lock);
    return 0;
}

/* ---- the file ---- */

/* A PDF called "manual" in the folder: Manual.pdf first, else the first whose name holds the word. */
static int manual_in(const char *folder, char *path, size_t size)
{
    int n = 0, best = -1;
    char **names = SDL_GlobDirectory(folder, "*.pdf", SDL_GLOB_CASEINSENSITIVE, &n);
    for (int i = 0; names && i < n; i++) {
        if (!SDL_strcasecmp(names[i], "Manual.pdf")) { best = i; break; }
        if (best < 0 && !strchr(names[i], '/') && SDL_strcasestr(names[i], "manual")) best = i;
    }
    if (best >= 0) snprintf(path, size, "%s/%s", folder, names[best]);
    SDL_free(names);
    return best >= 0;
}

int manualview_find(const char *chosen, const char *data, char *path, size_t size)
{
    char folder[1100];
    if (chosen && *chosen) { snprintf(path, size, "%s", chosen); return 1; }
    if (data && *data) {
        int len = (int)strlen(data);
        while (len > 1 && (data[len - 1] == '/' || data[len - 1] == '\\')) len--;
        snprintf(folder, sizeof folder, "%.*s", len, data);
        if (manual_in(folder, path, size)) return 1;
        snprintf(folder, sizeof folder, "%.*s/../manual", len, data);              /* library\dos and library\manual */
        if (manual_in(folder, path, size)) return 1;
    }
    const char *base = SDL_GetBasePath();
    snprintf(folder, sizeof folder, "%slibrary/manual", base ? base : "");
    return manual_in(folder, path, size);
}

/* ---- the main thread ---- */

void manualview_open(const char *chosen, const char *data)
{
    if (G.open) return;
    if (!G.lock) { G.lock = SDL_CreateMutex(); G.wake = SDL_CreateCondition(); G.busy.page = -1; }
    if (!G.lock || !G.wake) return;
    char path[sizeof G.path];
    const int found = manualview_find(chosen, data, path, sizeof path);
    SDL_LockMutex(G.lock);
    G.open = 1;
    G.failed = !found;
    if (found) memcpy(G.path, path, sizeof path);
    else snprintf(G.why, sizeof G.why, "%s", "");
    SDL_UnlockMutex(G.lock);
    G.found = found;
    G.seen = 0;
    G.dragging = 0;
    manual_opened(&G.s);
    if (found && !G.thread) G.thread = SDL_CreateThread(worker, "manual", NULL);
    SDL_SignalCondition(G.wake);
    SDL_ShowCursor();
}

void manualview_close(void)
{
    if (!G.open) return;
    SDL_LockMutex(G.lock);
    G.open = 0;
    G.nwants = 0;
    for (int i = 0; i < G.nready; i++) free(G.ready[i].px);
    G.nready = 0;
    SDL_UnlockMutex(G.lock);
    SDL_SignalCondition(G.wake);
    for (int i = 0; i < KEPT; i++) if (G.pages[i].tex) SDL_DestroyTexture(G.pages[i].tex);
    SDL_zeroa(G.pages);
    manual_opened(&G.s);
    SDL_HideCursor();
}

int manualview_is_open(void) { return G.open; }

void manualview_quit(void)
{
    manualview_close();
    if (G.thread) {
        SDL_LockMutex(G.lock);
        G.quit = 1;
        SDL_UnlockMutex(G.lock);
        SDL_SignalCondition(G.wake);
        SDL_WaitThread(G.thread, NULL);
        G.thread = NULL;
    }
    SDL_DestroyCondition(G.wake);
    SDL_DestroyMutex(G.lock);
    G.wake = NULL;
    G.lock = NULL;
}

int manualview_key(const SDL_KeyboardEvent *ev)
{
    const SDL_Scancode sc = ev->scancode;
    const SDL_Keymod mod = ev->mod;
    const int plain = !(mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)), shift = (mod & SDL_KMOD_SHIFT) != 0;
    static const struct { SDL_Scancode sc; int key; } keys[] = {
        { SDL_SCANCODE_UP, MANUAL_UP }, { SDL_SCANCODE_DOWN, MANUAL_DOWN }, { SDL_SCANCODE_LEFT, MANUAL_LEFT }, { SDL_SCANCODE_RIGHT, MANUAL_RIGHT },
        { SDL_SCANCODE_RETURN, MANUAL_ENTER }, { SDL_SCANCODE_KP_ENTER, MANUAL_ENTER }, { SDL_SCANCODE_ESCAPE, MANUAL_ESC }, { SDL_SCANCODE_BACKSPACE, MANUAL_BACKSPACE },
        { SDL_SCANCODE_PAGEUP, MANUAL_PAGEUP }, { SDL_SCANCODE_PAGEDOWN, MANUAL_PAGEDOWN }, { SDL_SCANCODE_SPACE, MANUAL_PAGEDOWN }, { SDL_SCANCODE_HOME, MANUAL_HOME }, { SDL_SCANCODE_END, MANUAL_END },
        { SDL_SCANCODE_EQUALS, MANUAL_ZOOM_IN }, { SDL_SCANCODE_KP_PLUS, MANUAL_ZOOM_IN }, { SDL_SCANCODE_MINUS, MANUAL_ZOOM_OUT }, { SDL_SCANCODE_KP_MINUS, MANUAL_ZOOM_OUT },
        { SDL_SCANCODE_0, MANUAL_DIGIT0 }, { SDL_SCANCODE_KP_0, MANUAL_DIGIT0 } };
    int key = sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9 ? MANUAL_DIGIT0 + 1 + (int)(sc - SDL_SCANCODE_1) :
              sc >= SDL_SCANCODE_KP_1 && sc <= SDL_SCANCODE_KP_9 ? MANUAL_DIGIT0 + 1 + (int)(sc - SDL_SCANCODE_KP_1) : -1;
    for (size_t i = 0; key < 0 && i < SDL_arraysize(keys); i++) if (keys[i].sc == sc) key = keys[i].key;
    if (sc == SDL_SCANCODE_F1) key = MANUAL_NOTE;
    if (sc == SDL_SCANCODE_F3) key = shift ? MANUAL_PREVIOUS : MANUAL_NEXT;
    if (sc == SDL_SCANCODE_F && (mod & SDL_KMOD_CTRL)) key = MANUAL_FIND;
    if (key == MANUAL_ENTER && shift && G.s.searching > 0) key = MANUAL_PREVIOUS;
    /* the search takes what the keyboard's own layout writes on a key; + and the number pad's - still change the size */
    const int code = (int)(ev->key ? ev->key : SDL_GetKeyFromScancode(sc, SDL_KMOD_NONE, false));
    if (plain && code > 32 - (G.s.searching > 0) && code < 127 && (G.s.searching > 0 ? key != MANUAL_ZOOM_IN && sc != SDL_SCANCODE_KP_MINUS && key < MANUAL_DIGIT0 : key < 0)) {
        manual_type(&G.s, code);
        return 0;
    }
    return key >= 0 && manual_press(&G.s, key, ev->repeat);
}

static int text_point(SDL_Renderer *ren, float wx, float wy, int click)
{
    float x = 0, y = 0;
    if (G.at.w <= 0 || G.at.h <= 0 || !SDL_RenderCoordinatesFromWindow(ren, wx, wy, &x, &y)) return 0;
    return manual_point(&G.s, (int)floorf((x - G.at.x) * MANUAL_W / G.at.w), (int)floorf((y - G.at.y) * MANUAL_H / G.at.h), click);
}

void manualview_mouse(SDL_Renderer *ren, const SDL_Event *ev)
{
    if (ev->type == SDL_EVENT_MOUSE_WHEEL) {
        manual_wheel(&G.s, ev->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -ev->wheel.y : ev->wheel.y, (SDL_GetModState() & SDL_KMOD_CTRL) != 0);
    } else if (ev->type == SDL_EVENT_MOUSE_MOTION) {
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        if (G.dragging && SDL_RenderCoordinatesFromWindow(ren, 0, 0, &x0, &y0) && SDL_RenderCoordinatesFromWindow(ren, ev->motion.xrel, ev->motion.yrel, &x1, &y1)) manual_drag(&G.s, x1 - x0, y1 - y0);
        text_point(ren, ev->motion.x, ev->motion.y, 0);
    } else if (ev->type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev->button.button == SDL_BUTTON_LEFT) {
        if (!text_point(ren, ev->button.x, ev->button.y, 1) && !G.s.contents && !G.s.note) G.dragging = 1;
    } else if (ev->type == SDL_EVENT_MOUSE_BUTTON_UP && ev->button.button == SDL_BUTTON_LEFT) G.dragging = 0;
}

static kept *kept_page(const want *w, int any_size)
{
    kept *best = NULL;
    for (int i = 0; i < KEPT; i++) {
        kept *k = &G.pages[i];
        if (!k->used || k->asked.page != w->page) continue;
        if (same(&k->asked, w)) return k;
        if (any_size && k->tex && (!best || k->w > best->w)) best = k;
    }
    return best;
}

/* Take what the worker finished, as textures, in place of the page not shown for the longest. */
static void collect(SDL_Renderer *ren)
{
    drawn got[SDL_arraysize(G.ready)];
    SDL_LockMutex(G.lock);
    const int n = G.nready;
    memcpy(got, G.ready, sizeof got);
    G.nready = 0;
    SDL_UnlockMutex(G.lock);
    if (n) SDL_SignalCondition(G.wake);
    for (int i = 0; i < n; i++) {
        kept *to = &G.pages[0];
        for (int j = 1; j < KEPT; j++) if (G.pages[j].used < to->used) to = &G.pages[j];
        if (to->tex) SDL_DestroyTexture(to->tex);
        SDL_zerop(to);
        to->asked = got[i].asked;
        to->used = G.frame;
        if (got[i].px && (to->tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, got[i].w, got[i].h)) != NULL) {
            to->w = got[i].w;
            to->h = got[i].h;
            SDL_SetTextureBlendMode(to->tex, SDL_BLENDMODE_NONE);
            SDL_SetTextureScaleMode(to->tex, SDL_SCALEMODE_LINEAR);
            SDL_UpdateTexture(to->tex, NULL, got[i].px, got[i].w * 4);
        }
        free(got[i].px);
    }
}

/* The size to draw a page at: as it is shown, within what a texture can hold. */
static want want_for(int page, double w, double h)
{
    const double most = w > h ? w : h, k = most > LARGEST ? LARGEST / most : 1.0;
    want r = { page, (int)floor(w * k + 0.5), (int)floor(h * k + 0.5) };
    return r;
}

static void ask_for(const want *list, int n)
{
    want need[WANTS];
    int m = 0;
    SDL_LockMutex(G.lock);
    for (int i = 0; i < n; i++) {
        int have = kept_page(&list[i], 0) != NULL || (G.busy.page >= 0 && same(&G.busy, &list[i]));
        for (int j = 0; j < G.nready && !have; j++) have = same(&G.ready[j].asked, &list[i]);
        if (!have) need[m++] = list[i];
    }
    memcpy(G.wants, need, (size_t)m * sizeof need[0]);
    G.nwants = m;
    SDL_UnlockMutex(G.lock);
    if (m) SDL_SignalCondition(G.wake);
}

/* The places found on the page, which lies at to on the screen: laid over it as a marker pen would, the one the reader is at in orange with a line
 * around it. */
static void draw_marks(SDL_Renderer *ren, const SDL_FRect *to, const float *size)
{
    int first;
    const int n = manual_marks(&G.s, &first);
    const float kx = to->w / size[0], ky = to->h / size[1];
    for (int i = first; i < first + n; i++) {
        manualtext_box b[8];
        const int boxes = manualtext_boxes(G.s.text, G.s.hits[i], b, 8), here = i == G.s.hit;
        for (int j = 0; j < boxes; j++) {
            const SDL_FRect r = { floorf(to->x + (b[j].x0 - 1.0f) * kx), floorf(to->y + (b[j].y0 - 0.5f) * ky), ceilf((b[j].x1 - b[j].x0 + 2.0f) * kx), ceilf((b[j].y1 - b[j].y0 + 1.0f) * ky) };
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_MOD);
            if (here) SDL_SetRenderDrawColor(ren, 255, 170, 60, 255); else SDL_SetRenderDrawColor(ren, 255, 236, 90, 255);
            SDL_RenderFillRect(ren, &r);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
            if (!here) continue;
            const float line = ceilf(ky * 0.6f);
            const SDL_FRect edge[4] = { { r.x - line, r.y - line, r.w + 2 * line, line }, { r.x - line, r.y + r.h, r.w + 2 * line, line }, { r.x - line, r.y, line, r.h }, { r.x + r.w, r.y, line, r.h } };
            SDL_SetRenderDrawColor(ren, 224, 96, 0, 255);
            SDL_RenderFillRects(ren, edge, 4);
        }
    }
}

void manualview_draw(SDL_Renderer *ren, SDL_Texture *text, uint32_t *px, const SDL_FRect *at, int tabs, int pad)
{
    int ww = 0, wh = 0;
    if (!G.open || !SDL_GetCurrentRenderOutputSize(ren, &ww, &wh) || ww < 1 || wh < 1) return;
    G.frame++;
    G.at = *at;
    SDL_LockMutex(G.lock);
    const book *b = G.book;
    const int failed = G.failed;
    char why[sizeof G.why];
    memcpy(why, G.why, sizeof why);
    SDL_UnlockMutex(G.lock);
    if (b && !G.seen) { G.seen = 1; manual_loaded(&G.s, b->pages, b->entries, b->count, b->known ? &b->text : NULL); }
    collect(ren);

    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(ren, 22, 26, 32, 255);
    SDL_RenderFillRect(ren, NULL);

    const char *message = failed ? (G.found ? why : "No manual was found. The game's own is Manual.pdf in its folder: running setup again copies it. "
                                                    "Or name a PDF file in Settings, Folders..., Manual.") : !G.seen ? "Opening the manual..." : NULL;
    if (G.seen && b) {
        const int top = (int)(at->y + at->h * MANUAL_TOP / MANUAL_H), bottom = (int)(at->y + at->h * MANUAL_BOTTOM / MANUAL_H);
        const SDL_Rect view = { 0, top, ww, bottom - top > 1 ? bottom - top : 1 };
        const float *size = &b->size[2 * G.s.page];
        double x, y, w, h;
        manual_place(&G.s, view.w, view.h, size[0], size[1], &x, &y, &w, &h);
        /* This page as large as it is shown; then whole, to have something at once when the size changes; then the next one and the one before, whole. */
        want list[WANTS];
        int n = 0;
        list[n++] = want_for(G.s.page, w, h);
        for (int i = 0; i < 3; i++) {
            const int page = G.s.page + (i == 0 ? 0 : i == 1 ? 1 : -1);
            if (page < 0 || page >= b->pages) continue;
            const double pw = b->size[2 * page], ph = b->size[2 * page + 1], k = view.w / pw < view.h / ph ? view.w / pw : view.h / ph;
            list[n] = want_for(page, pw * k, ph * k);
            if (n > 1 || !same(&list[n], &list[0])) n++;
        }
        ask_for(list, n);
        const kept *k = kept_page(&list[0], 1);
        for (int i = 0; i < KEPT; i++) {                               /* let go of every other picture (a zoomed page is large), but not of the one shown */
            kept *o = &G.pages[i];
            int needed = !o->used || o == k;
            for (int j = 0; j < n; j++) needed |= same(&o->asked, &list[j]);
            if (needed) continue;
            if (o->tex) SDL_DestroyTexture(o->tex);
            SDL_zerop(o);
        }
        SDL_FRect to = { (float)floor(view.x + x + 0.5), (float)floor(view.y + y + 0.5), (float)w, (float)h };
        SDL_SetRenderClipRect(ren, &view);
        if (k && k->tex) {
            if (fabs(k->w - w) <= 2 && fabs(k->h - h) <= 2) { to.w = (float)k->w; to.h = (float)k->h; }      /* dot for dot */
            SDL_RenderTexture(ren, k->tex, NULL, &to);
            draw_marks(ren, &to, size);
        } else {                                                       /* not drawn yet: empty paper */
            SDL_SetRenderDrawColor(ren, 236, 236, 232, 255);
            SDL_RenderFillRect(ren, &to);
            if (k) message = "This page could not be drawn.";
        }
        SDL_SetRenderClipRect(ren, NULL);
    }
    memset(px, 0, (size_t)MANUAL_W * MANUAL_H * 4);
    manual_render(&G.s, message, px);
    if (tabs) keyref_tabs(2, pad, px, MANUAL_W, MANUAL_H);
    SDL_UpdateTexture(text, NULL, px, MANUAL_W * 4);
    SDL_RenderTexture(ren, text, NULL, at);
}
