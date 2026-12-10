/* shadermenu.c - see shadermenu.h. */
#include "shadermenu.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VISIBLE 9

const int shadermenu_line_choices[4] = { 240, 400, 600, 0 };

void shadermenu_open(shadermenu *m, const char *preset, const char *start_dir)
{
    m->open = 1; m->browsing = 0; m->cursor = 0; m->top = 0; m->closed = 0;
    m->load_req = m->off_req = m->param_req = m->option_req = 0;
    snprintf(m->preset, sizeof m->preset, "%s", preset ? preset : "");
    if (start_dir && start_dir[0]) snprintf(m->dir, sizeof m->dir, "%s", start_dir);
}

void shadermenu_clear_params(shadermenu *m)
{
    for (int i = 0; i < m->nparams; i++) { free(m->p[i].name); m->p[i].name = NULL; }
    m->nparams = 0;
}

void shadermenu_free(shadermenu *m)
{
    shadermenu_clear_params(m);
    free(m->p);
    m->p = NULL; m->pcap = 0;
}

int shadermenu_add_param(shadermenu *m, const char *name, const char *desc, float initial, float min, float max, float step, float value)
{
    if (m->nparams >= m->pcap) {
        const int cap = m->pcap ? m->pcap * 2 : 64;
        sm_param *np = (sm_param *)realloc(m->p, (size_t)cap * sizeof *np);
        if (!np) return 0;
        m->p = np; m->pcap = cap;
    }
    char *copy = (char *)malloc(strlen(name) + 1);
    if (!copy) return 0;
    strcpy(copy, name);
    sm_param *q = &m->p[m->nparams++];
    q->name = copy;
    snprintf(q->desc, sizeof q->desc, "%s", desc ? desc : "");
    q->init = initial; q->min = min; q->max = max; q->step = step; q->val = value;
    return 1;
}

void shadermenu_clear_entries(shadermenu *m) { m->nentries = 0; m->bcursor = 0; m->btop = 0; m->list_want = 0; }

void shadermenu_add_entry(shadermenu *m, const char *name, int is_dir)
{
    if (m->nentries >= SM_MAX_ENTRIES) return;
    snprintf(m->ename[m->nentries], SM_NAME, "%s", name);
    m->eisdir[m->nentries++] = is_dir ? 1 : 0;
}

void shadermenu_set_status(shadermenu *m, const char *text) { snprintf(m->status, sizeof m->status, "%s", text ? text : ""); }

void shadermenu_parent(char *dir)
{
    size_t n = strlen(dir);
    while (n > 1 && dir[n - 1] == '/' && !(n == 3 && dir[1] == ':')) dir[--n] = 0;
    char *slash = strrchr(dir, '/');
    if (!slash) return;
    if (slash == dir || (slash == dir + 2 && dir[1] == ':')) slash[1] = 0;     /* "/" or "D:/" */
    else *slash = 0;
}

static float step_of(const shadermenu *m, int i)
{
    if (m->p[i].step > 0.0f) return m->p[i].step;
    const float span = m->p[i].max - m->p[i].min;
    return span > 0.0f ? span / 50.0f : 0.01f;
}

static void set_param(shadermenu *m, int i, float v)
{
    sm_param *q = &m->p[i];
    if (q->max > q->min) { if (v < q->min) v = q->min; if (v > q->max) v = q->max; }
    if (v == q->val) return;
    q->val = v;
    m->param_req = i + 1;
}

/* 0 (the full picture) is the largest choice. */
static long line_rank(int lines) { return lines > 0 ? lines : 1000000L; }

static void step_lines(shadermenu *m, int dir)
{
    int best = m->lines;
    long best_rank = -1;
    for (int i = 0; i < 4; i++) {
        const int c = shadermenu_line_choices[i];
        const long r = line_rank(c), cur = line_rank(m->lines);
        if (dir > 0 ? r > cur && (best_rank < 0 || r < best_rank) : r < cur && (best_rank < 0 || r > best_rank)) { best = c; best_rank = r; }
    }
    if (best_rank >= 0 && best != m->lines) { m->lines = best; m->option_req = 1; }
}

static void keep_in_view(int *cursor, int *top, int count)
{
    if (*cursor < 0) *cursor = 0;
    if (*cursor >= count) *cursor = count ? count - 1 : 0;
    if (*cursor < *top) *top = *cursor;
    if (*cursor >= *top + VISIBLE) *top = *cursor - VISIBLE + 1;
}

int shadermenu_key_event(shadermenu *m, shadermenu_key k)
{
    if (!m->open) return 0;
    if (m->browsing) {
        const int n = m->nentries + 1;            /* entry 0 of the list shown is ".." */
        int c = m->bcursor;                       /* 0 = "..", 1.. = entries */
        if (k == SMK_UP) c = (c + n - 1) % n;
        else if (k == SMK_DOWN) c = (c + 1) % n;
        else if (k == SMK_PAGEUP) c = c > VISIBLE ? c - VISIBLE : 0;
        else if (k == SMK_PAGEDOWN) c = c + VISIBLE < n ? c + VISIBLE : n - 1;
        else if (k == SMK_BACKSPACE || (k == SMK_ENTER && c == 0)) { shadermenu_parent(m->dir); m->list_want = 1; c = 0; }
        else if (k == SMK_ENTER || k == SMK_RIGHT) {
            const int e = c - 1;
            if (e >= 0 && e < m->nentries) {
                if (m->eisdir[e]) {
                    const size_t len = strlen(m->dir);
                    snprintf(m->dir + len, sizeof m->dir - len, "%s%s", len && m->dir[len - 1] == '/' ? "" : "/", m->ename[e]);
                    m->list_want = 1; c = 0;
                } else {
                    const size_t len = strlen(m->dir);
                    snprintf(m->load_path, sizeof m->load_path, "%s%s%s", m->dir, len && m->dir[len - 1] == '/' ? "" : "/", m->ename[e]);
                    m->load_req = 1; m->browsing = 0;
                }
            }
        } else if (k == SMK_ESC) m->browsing = 0;
        m->bcursor = c;
        keep_in_view(&m->bcursor, &m->btop, n);
        return 1;
    }
    const int rows = SM_FIRST_PARAM + m->nparams;
    int c = m->cursor;
    if (k == SMK_UP) c = (c + rows - 1) % rows;
    else if (k == SMK_DOWN) c = (c + 1) % rows;
    else if (k == SMK_PAGEUP) c = c > VISIBLE ? c - VISIBLE : 0;
    else if (k == SMK_PAGEDOWN) c = c + VISIBLE < rows ? c + VISIBLE : rows - 1;
    else if (k == SMK_ESC) { m->open = 0; m->closed = 1; }
    else if (c == 0 && (k == SMK_ENTER || k == SMK_RIGHT)) { m->browsing = 1; m->list_want = 1; m->bcursor = 0; m->btop = 0; }
    else if (c == 1 && (k == SMK_ENTER || k == SMK_RIGHT)) { m->off_req = 1; m->preset[0] = 0; shadermenu_clear_params(m); }
    else if (c == 2 && (k == SMK_ENTER || k == SMK_LEFT || k == SMK_RIGHT)) { m->use_all = !m->use_all; m->option_req = 1; }
    else if (c == 3 && (k == SMK_LEFT || k == SMK_RIGHT || k == SMK_ENTER)) step_lines(m, k == SMK_LEFT ? -1 : 1);
    else if (c >= SM_FIRST_PARAM) {
        const int i = c - SM_FIRST_PARAM;
        if (k == SMK_LEFT) set_param(m, i, m->p[i].val - step_of(m, i));
        else if (k == SMK_RIGHT || k == SMK_ENTER) set_param(m, i, m->p[i].val + step_of(m, i));
        else if (k == SMK_BACKSPACE) set_param(m, i, m->p[i].init);
    }
    m->cursor = c;
    keep_in_view(&m->cursor, &m->top, rows);
    return 1;
}

int shadermenu_format_params(const shadermenu *m, char *out, size_t n)
{
    size_t at = 0;
    if (n) out[0] = 0;
    for (int i = 0; i < m->nparams; i++) {
        if (m->p[i].val == m->p[i].init) continue;
        char one[400];
        const int len = snprintf(one, sizeof one, "%s%s=%.7g", at ? ";" : "", m->p[i].name, (double)m->p[i].val);
        if (len < 0 || len >= (int)sizeof one || at + (size_t)len + 1 > n) return 0;   /* a name too long to keep, or no room left */
        memcpy(out + at, one, (size_t)len + 1);
        at += (size_t)len;
    }
    return 1;
}

/* ---- drawing: 8x16 text through the settings menu's own helpers is not reachable from here, so a small copy ---- */
extern void settings_text_at(uint32_t *px, int w, int h, int x, int y, const char *t, uint32_t color);
extern void settings_wrapped_at(uint32_t *px, int w, int h, int x, int y, const char *t, int columns, int lines, uint32_t color);

static void fill(uint32_t *px, int w, int h, int x, int y, int bw, int bh, uint32_t c)
{
    for (int yy = y; yy < y + bh && yy < h; yy++)
        for (int xx = x; xx < x + bw && xx < w; xx++)
            if (xx >= 0 && yy >= 0) px[(size_t)yy * (size_t)w + (size_t)xx] = c;
}

static void clip_text(char *out, size_t n, const char *t, size_t cols)
{
    const size_t len = strlen(t);
    if (len <= cols) snprintf(out, n, "%s", t);
    else snprintf(out, n, "...%s", t + len - (cols - 3));
}

void shadermenu_render(const shadermenu *m, uint32_t *px, int w, int h, int x0, int y0, int pw, int ph)
{
    char line[200];
    if (m->browsing) {
        settings_text_at(px, w, h, x0 + 16, y0 + 10, "CHOOSE A PRESET (.slangp)", 0xFFFFFFFFu);
        clip_text(line, sizeof line, m->dir, 46);
        settings_text_at(px, w, h, x0 + 16, y0 + 30, line, 0xFF60B0FFu);
        const int n = m->nentries + 1;
        for (int i = m->btop; i < m->btop + VISIBLE && i < n; i++) {
            const int y = y0 + 52 + (i - m->btop) * 18, on = i == m->bcursor;
            const uint32_t col = on ? 0xFFFFE060u : 0xFFD0D0D0u;
            if (on) settings_text_at(px, w, h, x0 + 12, y, ">", col);
            if (i == 0) settings_text_at(px, w, h, x0 + 30, y, "[..]", col);
            else {
                snprintf(line, sizeof line, m->eisdir[i - 1] ? "[%.40s]" : "%.44s", m->ename[i - 1]);
                settings_text_at(px, w, h, x0 + 30, y, line, m->eisdir[i - 1] ? (on ? col : 0xFF60B0FFu) : col);
            }
        }
        if (m->nentries == 0) settings_text_at(px, w, h, x0 + 30, y0 + 70, "(no folders or presets here)", 0xFF909090u);
        settings_text_at(px, w, h, x0 + 16, y0 + ph - 38, "Enter: open or choose   Backspace: up", 0xFF909090u);
        settings_text_at(px, w, h, x0 + 16, y0 + ph - 22, "Esc: back", 0xFF909090u);
        return;
    }
    settings_text_at(px, w, h, x0 + 16, y0 + 10, "RETROARCH SHADER", 0xFFFFFFFFu);
    const int rows = SM_FIRST_PARAM + m->nparams;
    for (int r = m->top; r < m->top + VISIBLE && r < rows; r++) {
        const int y = y0 + 34 + (r - m->top) * 18, on = r == m->cursor;
        const uint32_t col = on ? 0xFFFFE060u : 0xFFD0D0D0u;
        if (on) settings_text_at(px, w, h, x0 + 12, y, ">", col);
        if (r == 0) {
            const char *name = strrchr(m->preset, '/');
            snprintf(line, sizeof line, "Preset  %.30s", m->preset[0] ? (name ? name + 1 : m->preset) : "(none: plain picture)");
            settings_text_at(px, w, h, x0 + 30, y, line, col);
        } else if (r == 1) settings_text_at(px, w, h, x0 + 30, y, "Turn the preset off", col);
        else if (r == 2) {
            snprintf(line, sizeof line, "Use on  < %s >", m->use_all ? "all pictures" : "Original only");
            settings_text_at(px, w, h, x0 + 30, y, line, col);
        } else if (r == 3) {
            if (m->lines > 0) snprintf(line, sizeof line, "Lines   < %d >", m->lines);
            else snprintf(line, sizeof line, "Lines   < full picture >");
            settings_text_at(px, w, h, x0 + 30, y, line, col);
        } else {
            const sm_param *q = &m->p[r - SM_FIRST_PARAM];
            snprintf(line, sizeof line, "%.19s", q->desc[0] ? q->desc : q->name);
            settings_text_at(px, w, h, x0 + 30, y, line, col);
            const int bx = x0 + 200, bw = 110;
            fill(px, w, h, bx, y + 6, bw, 4, 0xFF303840u);
            if (q->max > q->min) {
                float f = (q->val - q->min) / (q->max - q->min);
                if (f < 0.0f) f = 0.0f;
                if (f > 1.0f) f = 1.0f;
                fill(px, w, h, bx, y + 6, (int)(f * (float)bw), 4, q->val != q->init ? 0xFF60B0FFu : 0xFF909090u);
                fill(px, w, h, bx + (int)(f * (float)bw) - 1, y + 3, 3, 10, col);
            }
            snprintf(line, sizeof line, "%.4g", (double)q->val);   /* at most 9 columns: x 322..394 */
            settings_text_at(px, w, h, x0 + 322, y, line, q->val != q->init ? 0xFF60B0FFu : col);
        }
    }
    if (m->top > 0) settings_text_at(px, w, h, x0 + pw - 40, y0 + 10, "^", 0xFF909090u);
    if (m->top + VISIBLE < rows) settings_text_at(px, w, h, x0 + pw - 24, y0 + 10, "v", 0xFF909090u);
    if (m->status[0]) settings_wrapped_at(px, w, h, x0 + 16, y0 + ph - 40 - 4 * 16, m->status, 46, 4, 0xFFB0B0B0u);
    settings_text_at(px, w, h, x0 + 16, y0 + ph - 38, m->cursor >= 2 ? (m->cursor >= SM_FIRST_PARAM ? "Left/Right: change   Backspace: preset's value" : "Left/Right: change") : "Enter: choose a preset, or turn it off", 0xFF909090u);
    settings_text_at(px, w, h, x0 + 16, y0 + ph - 22, "Esc: back (the choice is saved)", 0xFF909090u);
    (void)pw;
}
