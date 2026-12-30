/* palette_fade.c - the dusk fade (R113): see palette_fade.h. */
#include "palette_fade.h"
#include "mac_palette.h"

#include "tls.h"

#include <stdlib.h>
#include <string.h>

/* The game's bands (vgame_frame_palette_cycle), how many seconds apart each steps and at which second of that interval. */
static int band_of(unsigned k)
{
    if (k >= 0x10 && k <= 0x4F) return 0;
    if (k >= 0x60 && k <= 0x9F) return 1;
    if (k >= 0xA0 && k <= 0xCF) return 2;
    if (k >= 0xD0) return 3;
    return -1;
}
static unsigned band_seconds(int band) { return band == 0 ? 128u : 64u; }
static unsigned band_phase(int band) { return band == 0 ? 64u : 16u * (unsigned)band; }

/* What readers see: published whole. A composite pins the one current when it starts (palette_fade_pin, from
 * remaster_live_set_palette) and reads only that one, so every pixel of a picture uses the same fade, however long it
 * takes; the main thread never writes a slot that is current or pinned. */
typedef struct {
    uint8_t on[256];        /* the entry is fading */
    uint8_t target[768];    /* the six-bit value the screen held when worked out: a palette holding another value gets the usual colour */
    uint8_t rgb[768];       /* the faded colour, eight bits a channel */
    uint8_t alt_on[256];    /* the band has just stepped: a picture drawn from a copy still holding the value before the step */
    uint8_t alt[768];       /* (the render copy runs behind the live machine) gets the colour the lead has arrived at too */
    uint8_t mac_on[256];    /* the Macintosh's colours (R144): the entry has them, for the DOS value of the band's current step, */
    uint8_t mac_six[3][768];        /* the one before and the one after (pictures drawn from a copy a little behind or ahead), */
    uint8_t mac_rgb[3][768];        /* eight bits a channel */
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

/* The main thread's own state: the working palette last pass, and the second at which each band was last seen to step. */
static uint8_t g_prev_work[768];
static int g_have_prev;
static unsigned g_stepped_at[4];
static int g_seen_step[4];
static uint8_t g_before[768];       /* each band's working palette before its last step */

static uint8_t expand(uint8_t v) { return (uint8_t)(v << 2 | v >> 4); }

static void publish_none(void) { g_cur = -1; }

/* The Macintosh's colours (R144) for the entries that have them, over whatever the fade filled in for the DOS colours.
 * `lead`: they move toward the next step as the DOS ones do; without it they step with the game. */
static int fill_mac(fade_pub *p, const uint8_t *ds, int lead, const unsigned prog[4], const unsigned span[4], unsigned now)
{
    mac_palette_state st;
    mac_palette_read(ds, &st);
    int steps[4], any = 0;
    for (int b = MAC_BAND_60; b <= MAC_BAND_COCKPIT; b++) steps[b] = mac_palette_steps(&st, b);
    memset(p->mac_on, 0, sizeof p->mac_on);
    for (unsigned k = 0x60; k < 256; k++) {
        const int b = mac_palette_band(k);
        if (steps[b] < 0 || (b == MAC_BAND_COCKPIT && st.cockpit)) continue;      /* the cockpit's eight greens are the same in both */
        const int fb = b == MAC_BAND_COCKPIT ? 1 : b + 1, n = steps[b];           /* the fade's band numbers, 1 to 3 */
        const int just = lead && g_seen_step[fb] && now - g_stepped_at[fb] <= 1u;
        uint8_t was[3], is[3], next[3];
        mac_palette_at(&st, k, n > 0 ? n - 1 : 0, was);
        mac_palette_at(&st, k, n, is);
        mac_palette_at(&st, k, st.stepping ? n + 1 : n, next);
        mac_palette_dos_at(&st, k, n, &p->mac_six[0][k * 3]);
        mac_palette_dos_at(&st, k, n > 0 ? n - 1 : 0, &p->mac_six[1][k * 3]);
        mac_palette_dos_at(&st, k, st.stepping ? n + 1 : n, &p->mac_six[2][k * 3]);
        for (int c = 0; c < 3; c++) {
            const int from = mac_palette_expand(is[c]), to = mac_palette_expand(next[c]);
            int v = from;
            if (lead && to != from) {
                const int num = (to - from) * (int)prog[fb] * 2, den = 2 * (int)span[fb];
                v = from + (num + (num >= 0 ? (int)span[fb] : -(int)span[fb])) / den;
            }
            p->mac_rgb[0][k * 3 + c] = (uint8_t)v;
            p->mac_rgb[1][k * 3 + c] = just ? (uint8_t)from : mac_palette_expand(was[c]);     /* the lead had arrived there */
            p->mac_rgb[2][k * 3 + c] = (uint8_t)to;
        }
        p->mac_on[k] = 1;
        any = 1;
    }
    return any;
}

void palette_fade_update(const palette_fade_in *in)
{
    const int fade = in && in->fade && palette_fade_enabled();
    const uint8_t *mac = in && in->mac_ds && mac_palette_enabled() ? in->mac_ds : NULL;
    if ((!fade && !mac) || !in->in_flight || !in->dac6 || !in->work || !in->target) {
        g_have_prev = 0;
        memset(g_seen_step, 0, sizeof g_seen_step);
        publish_none();
        return;
    }
    const unsigned now = in->seconds & 0xFFFFu;
    if (g_have_prev) {                  /* a band of the working palette changed: it stepped this second */
        int stepped[4] = { 0, 0, 0, 0 };
        for (unsigned k = 0; k < 256; k++) {
            const int b = band_of(k);
            if (b >= 0 && memcmp(&g_prev_work[k * 3], &in->work[k * 3], 3)) stepped[b] = 1;
        }
        for (unsigned k = 0; k < 256; k++) {
            const int b = band_of(k);
            if (b >= 0 && stepped[b]) memcpy(&g_before[k * 3], &g_prev_work[k * 3], 3);
        }
        for (int b = 0; b < 4; b++)
            if (stepped[b]) { g_stepped_at[b] = now; g_seen_step[b] = 1; }
    }
    memcpy(g_prev_work, in->work, 768);
    g_have_prev = 1;
    if (!in->cycling && !mac) { publish_none(); return; }
    /* How far each band is between its last step and its next: the next step is the first of its seconds from now on,
     * unless it has already happened this second. */
    unsigned prog[4], span[4];
    for (int b = 0; b < 4; b++) {
        const unsigned per = band_seconds(b), ph = band_phase(b);
        unsigned next = now + ((ph + per - now % per) % per);
        if (next == now && g_seen_step[b] && g_stepped_at[b] == now) next += per;
        span[b] = per;
        prog[b] = per - (next - now);   /* 0 just after a step, per at the step */
    }
    int slot = 0;
    while (slot == g_cur || slot == g_pin || slot == g_pin_setup) slot++;    /* four slots, at most three in use */
    fade_pub *p = &g_pub[slot];
    int any = 0;
    for (unsigned k = 0; k < 256; k++) {
        p->on[k] = 0;
        p->alt_on[k] = 0;
        const int b = band_of(k);
        if (b < 0 || !fade || !in->cycling) continue;
        if (b == 1 && k >= 0x98 && in->cockpit) continue;          /* stepped but not sent while the cockpit is shown */
        const uint8_t *d = &in->dac6[k * 3], *w = &in->work[k * 3], *t = &in->target[k * 3];
        /* Just stepped (this second or the last): a picture still drawn with the value before the step shows the colour
         * the lead arrived at, the working palette's own. */
        if (g_seen_step[b] && now - g_stepped_at[b] <= 1u && memcmp(&g_before[k * 3], d, 3)
            && (!memcmp(d, w, 3) || g_stepped_at[b] == now)) {
            memcpy(&p->alt[k * 3], &g_before[k * 3], 3);
            p->alt_on[k] = 1;
            if (!memcmp(d, w, 3) && !memcmp(w, t, 3)) {           /* that step reached the target: no lead follows */
                for (int c = 0; c < 3; c++) p->rgb[k * 3 + c] = (uint8_t)expand(w[c]);
                memcpy(&p->target[k * 3], d, 3);
                p->on[k] = 1;
                any = 1;
                continue;
            }
        }
        if (memcmp(d, w, 3)) {
            /* The band stepped this second but the screen has not been sent it yet: the lead has arrived, so show the
             * stepped colour rather than drop back to the old one for a picture. */
            int pending = g_seen_step[b] && g_stepped_at[b] == now;
            for (int c = 0; c < 3 && pending; c++)
                pending = w[c] == (uint8_t)(d[c] + (t[c] > d[c]) - (t[c] < d[c]));
            if (!pending) { p->alt_on[k] = 0; continue; }             /* the screen shows something else */
            for (int c = 0; c < 3; c++) p->rgb[k * 3 + c] = (uint8_t)expand(w[c]);
            memcpy(&p->target[k * 3], d, 3);
            p->on[k] = 1;
            any = 1;
            continue;
        }
        if (!memcmp(w, t, 3)) continue;                              /* no step is coming */
        for (int c = 0; c < 3; c++) {
            const int from = expand(w[c]), to = expand((uint8_t)(w[c] + (t[c] > w[c]) - (t[c] < w[c])));
            const int num = (to - from) * (int)prog[b] * 2, den = 2 * (int)span[b];
            p->rgb[k * 3 + c] = (uint8_t)(from + (num + (num >= 0 ? (int)span[b] : -(int)span[b])) / den);
        }
        memcpy(&p->target[k * 3], d, 3);
        p->on[k] = 1;
        any = 1;
    }
    if (mac) any |= fill_mac(p, mac, fade && in->cycling, prog, span, now);
    else memset(p->mac_on, 0, sizeof p->mac_on);
    if (!any) { publish_none(); return; }
    g_cur = slot;
}

uint32_t palette_fade_colour(const uint8_t *dac6, unsigned index)
{
    const uint8_t *d = &dac6[(index & 255) * 3];
    const int cur = reader_slot();
    if (cur >= 0) {
        const fade_pub *p = &g_pub[cur];
        const unsigned k = index & 255;
        if (p->mac_on[k])
            for (int j = 0; j < 3; j++)
                if (!memcmp(&p->mac_six[j][k * 3], d, 3)) {
                    const uint8_t *c = &p->mac_rgb[j][k * 3];
                    return 0xFF000000u | (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2];
                }
        if (p->on[k] && (!memcmp(&p->target[k * 3], d, 3) || (p->alt_on[k] && !memcmp(&p->alt[k * 3], d, 3))))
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
