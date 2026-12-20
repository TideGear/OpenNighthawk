/* palette_fade.c - the dusk fade (R113): see palette_fade.h. */
#include "palette_fade.h"

#include "tls.h"

#include <stdlib.h>
#include <string.h>

/* The game's bands (vgame_frame_palette_cycle) and how many seconds apart each steps. */
static int band_of(unsigned k)
{
    if (k >= 0x10 && k <= 0x4F) return 0;
    if (k >= 0x60 && k <= 0x9F) return 1;
    if (k >= 0xA0 && k <= 0xCF) return 2;
    if (k >= 0xD0) return 3;
    return -1;
}
static unsigned band_seconds(int band) { return band == 0 ? 128u : 64u; }

/* What readers see: published whole. A composite pins the one current when it starts (palette_fade_pin, from
 * remaster_live_set_palette) and reads only that one, so every pixel of a picture uses the same fade, however long it
 * takes; the main thread never writes a slot that is current or pinned. */
typedef struct {
    uint8_t on[256];        /* the entry is fading */
    uint8_t target[768];    /* the six-bit value it fades toward: a palette holding another value gets the usual colour */
    uint8_t rgb[768];       /* the faded colour, eight bits a channel */
} fade_pub;
static fade_pub g_pub[4];
static volatile int g_cur = -1;     /* the published one, -1: none */
static volatile int g_pin = -2;     /* the composite's (-2: no composite pinned, -1: pinned when none was published) */
static volatile int g_pin_setup = -2;               /* the pipeline's setup thread's, mirrored for the writer */
static F117_TLS int g_pin_thread = -2;              /* that thread's own */

void palette_fade_pin(int on) { g_pin = on ? g_cur : -2; }
void palette_fade_pin_thread(int on) { g_pin_thread = on ? g_cur : -2; g_pin_setup = g_pin_thread; }

/* The slot a reader on this thread uses: its own pin, the composite's, else the current one. */
static int reader_slot(void)
{
    if (g_pin_thread != -2) return g_pin_thread;
    const int p = g_pin;
    return p != -2 ? p : g_cur;
}

static int g_enabled = -1;
void palette_fade_enable(int on) { g_enabled = on ? 1 : 0; }
int palette_fade_enabled(void)
{
    if (g_enabled < 0) { const char *e = getenv("F117_DUSK_FADE"); g_enabled = !(e && atoi(e) == 0); }
    return g_enabled;
}

/* The main thread's own state. */
static uint8_t g_prev[768];
static int g_have_prev;
static uint8_t g_from[768];         /* eight-bit colour the fade starts from */
static unsigned g_start[256], g_dur[256];
static uint8_t g_active[256];

static uint8_t expand(uint8_t v) { return (uint8_t)(v << 2 | v >> 4); }

/* The colour entry k shows at `now` (eight bits a channel) for the live six-bit palette d. */
static void shown(const uint8_t *d, unsigned k, unsigned now, uint8_t out[3])
{
    for (int c = 0; c < 3; c++) {
        const int to = expand(d[k * 3 + c]);
        if (!g_active[k]) { out[c] = (uint8_t)to; continue; }
        const int from = g_from[k * 3 + c];
        const unsigned el = now - g_start[k];
        out[c] = (uint8_t)(from + ((to - from) * (int)el * 2 + (to > from ? (int)g_dur[k] : -(int)g_dur[k])) / (2 * (int)g_dur[k]));
    }
}

static void publish_none(void) { g_cur = -1; }

void palette_fade_update(const uint8_t *dac6, int in_flight, unsigned seconds)
{
    if (!palette_fade_enabled() || !in_flight || !dac6) {
        memset(g_active, 0, sizeof g_active);
        g_have_prev = 0;
        publish_none();
        return;
    }
    const unsigned now = seconds & 0xFFFFu;
    for (unsigned k = 0; k < 256; k++)      /* a fade past its end, or a clock that went back (a seek), is over */
        if (g_active[k] && ((now - g_start[k]) & 0xFFFFu) >= g_dur[k]) g_active[k] = 0;
    if (g_have_prev && memcmp(g_prev, dac6, 768)) {
        /* One band, every changed byte by one unit: a time-of-day step. Entry 0Dh (the blinking flash colour) is
         * left out of the test and always shown as drawn. */
        int band = -1, step = 1;
        for (unsigned k = 0; k < 256 && step; k++) {
            if (k == 0x0D) continue;
            int changed = 0;
            for (int c = 0; c < 3; c++) {
                const int dlt = (int)dac6[k * 3 + c] - (int)g_prev[k * 3 + c];
                if (dlt) { changed = 1; if (dlt > 1 || dlt < -1) step = 0; }
            }
            if (!changed) continue;
            const int b = band_of(k);
            if (b < 0 || (band >= 0 && b != band)) step = 0;
            band = b;
        }
        for (unsigned k = 0; k < 256; k++) {
            if (!memcmp(&g_prev[k * 3], &dac6[k * 3], 3)) continue;
            if (step && k != 0x0D) {
                uint8_t from[3];
                shown(g_prev, k, now, from);        /* where it stands now, so a fade that is still running carries on from there */
                memcpy(&g_from[k * 3], from, 3);
                g_start[k] = now; g_dur[k] = band_seconds(band); g_active[k] = 1;
            } else g_active[k] = 0;
        }
    }
    memcpy(g_prev, dac6, 768);
    g_have_prev = 1;
    int any = 0;
    for (unsigned k = 0; k < 256 && !any; k++) any = g_active[k];
    if (!any) { publish_none(); return; }
    int slot = 0;
    while (slot == g_cur || slot == g_pin || slot == g_pin_setup) slot++;    /* four slots, at most three in use */
    fade_pub *p = &g_pub[slot];
    for (unsigned k = 0; k < 256; k++) {
        p->on[k] = g_active[k];
        if (!g_active[k]) continue;
        memcpy(&p->target[k * 3], &dac6[k * 3], 3);
        shown(dac6, k, now, &p->rgb[k * 3]);
    }
    g_cur = slot;
}

uint32_t palette_fade_colour(const uint8_t *dac6, unsigned index)
{
    const uint8_t *d = &dac6[(index & 255) * 3];
    const int cur = reader_slot();
    if (cur >= 0) {
        const fade_pub *p = &g_pub[cur];
        const unsigned k = index & 255;
        if (p->on[k] && !memcmp(&p->target[k * 3], d, 3))
            return 0xFF000000u | (uint32_t)p->rgb[k * 3] << 16 | (uint32_t)p->rgb[k * 3 + 1] << 8 | p->rgb[k * 3 + 2];
    }
    return 0xFF000000u | (uint32_t)expand(d[0]) << 16 | (uint32_t)expand(d[1]) << 8 | expand(d[2]);
}

void palette_fade_expand8(const uint8_t *dac6, uint8_t *out8)
{
    const int cur = reader_slot();
    if (cur < 0) { for (int i = 0; i < 768; i++) out8[i] = expand(dac6[i]); return; }
    for (unsigned k = 0; k < 256; k++) {
        const uint32_t c = palette_fade_colour(dac6, k);
        out8[k * 3] = (uint8_t)(c >> 16); out8[k * 3 + 1] = (uint8_t)(c >> 8); out8[k * 3 + 2] = (uint8_t)c;
    }
}
