/* mac_flight.c - see mac_flight.h. */
#include "mac_flight.h"
int fixes_blink(uint16_t pictures, uint16_t rate);    /* fixes.c, D209 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { LAMPS = 37, NO_TARGET = 8, FLIR = 0x19, NAMES = 128, NAME_ROOM = 48, CHANGED = 30, LEFT_MAP = 0, RIGHT_CAMERA = 0x13, RIGHT_ROUTE = 0x14, RIGHT_ARMS = 0x15, RIGHT_ORDERS = 0x18,
       STRIP = 0, STRIP_BUSY = 4, IN_MIDDLE, OUTSIDE, KEPT,
       TRAP_SCENE = 0xA0F1, TRAP_FLASH, TRAP_SKY, TRAP_GROUND, FRAME_AT = 0x7F0000 };

struct mac_flight {
    mac_host *h;
    const mac_state *s;                             /* the game's state for this picture */
    int flash;
    mac_stripes stripes;
    int detail;                                     /* the detail level the distances were worked out for */
    int theatre;                                    /* the world that is loaded, -1 = none */
    int own_world;
    int step;                                       /* the game's picture counter at the last picture */
    int clock;                                      /* the mission clock at the last picture */
    int started;                                    /* the displays have been drawn for this flight */
    int cockpit;                                    /* the picture before this one had the cockpit */
    int no_target;                                  /* for how many steps the camera has had none */
    uint32_t right_seen, digits_seen, names_seen;               /* what the right display and the number displays were last drawn from */
    uint32_t names;                                 /* the place names, copied into the program's memory */
    uint8_t message[80];
    int message_time;
    unsigned part;                                  /* how much of the game's step has passed, in 256ths (mac_flight_time) */
    uint16_t kept[KEPT];                            /* the messages' counters as this step's first picture left them (COUNTERS) */
    uint8_t shown[KEPT];                            /* and which of the two standing messages it showed */
    uint32_t chance[2];                             /* the random numbers' seed before and after this step's first picture */
    uint16_t fire;                      /* the fire's colour in this step's pictures (EC40) */
    uint16_t scene_code[9], over_code[6];           /* as loaded: 12:04B9C, the three calls that draw the world, and the two that paint over it */
    uint16_t message_code;                          /* 11:0551A, as loaded */
    uint16_t zero[4];                               /* the models' colour number 0 in the four tables, as loaded */
};

static unsigned d8(const mac_flight *f, unsigned at) { return f->s->ds[at & 0xFFFF]; }
static unsigned d16(const mac_flight *f, unsigned at) { return d8(f, at) | d8(f, at + 1) << 8; }
static uint32_t d32(const mac_flight *f, unsigned at) { return d16(f, at) | (uint32_t)d16(f, at + 2) << 16; }

/* ---- the variables ----------------------------------------------------------------------------------------------------
 * Each row is a run of words that both programs keep in the same order: this game's offset in its data segment, the
 * Macintosh program's variable, how many. */
#define G(low_) (0xFFFF0000u + 0x##low_)
#define E(low_) (0xFFFE0000u + 0x##low_)
static const struct { uint16_t dos; uint16_t n; uint32_t mac; } WORDS[] = {
    { 0x2D94,  9, G(B982) },                        /* the jet's rotation matrix */
    { 0x2DEE,  5, G(B9DC) },                        /* heading, pitch, roll, height over the ground, altitude */
    { 0x2E9E, 10, E(F3E2) },                        /* the route: four points, the current one, the edited one */
    { 0xB838,  1, E(F3F6) },
    { 0x3664, 22, G(B8BC) },                        /* damage, fuel, chaff/flare/decoy, weapons, ... night, cockpit on, step rate */
    { 0x3D8A,  1, G(E706) }, { 0x3D8E, 1, G(C910) },
    { 0x3D90, 13, G(B8E8) },                        /* targets, radar sweep, view distance, time compression */
    { 0x39D8, 24, E(FF50) },                        /* chaff, flares and the decoy in the air */
    { 0x3A08, 64, E(FF80) },                        /* smoke */
    { 0x40CA,  1, G(C918) }, { 0x40B0, 1, G(C5F2) },
    { 0xC078,  1, G(CCDA) }, { 0xC07A, 1, G(CCDC) }, /* the angles of turning parts: rotors, a radar's dish */
    { 0x43E0,  1, G(C5A2) }, { 0x43E2, 1, G(E702) }, { 0x43E8, 1, G(C5F8) }, { 0x43EC, 1, G(E700) },
    { 0x4220,  1, G(C5EC) }, { 0x4222, 1, G(F796) }, { 0x9534, 1, G(F79C) },
    { 0x46F2,  1, G(E616) }, { 0x2646, 1, G(E60C) }, { 0x2E0A, 1, G(E606) }, { 0x2E0C, 1, G(E626) },
    { 0x98A0,  1, G(CDE0) }, { 0x98A2, 1, G(CD2C) }, { 0x98F6, 1, G(CDEA) }, { 0x991E, 1, G(CCFE) },
    { 0x990C,  1, G(CDE4) }, { 0x990E, 1, G(CCFC) }, { 0x9912, 1, G(CC7E) }, { 0x991A, 1, G(CD00) }, { 0x9922, 1, G(CDDA) },
    { 0x992C,  1, G(1A4E) }, { 0x992E, 1, G(CD1E) }, { 0x9930, 1, G(CDDC) }, { 0x9B36, 1, G(CDDE) },
    { 0xA098,  1, G(CCB4) }, { 0xC09E, 1, G(CCB6) }, { 0xE58A, 1, G(CCB8) }, { 0x9908, 1, G(CCBA) },   /* landing gear and bay doors: which way, how far */
    { 0x9D3C, 1, G(CD18) }, { 0x9D3E, 1, G(E5EE) },
    { 0xB03A,  1, G(CDEC) }, { 0xB07C, 1, G(E5B6) }, { 0xB07E, 1, G(CDE2) },
    { 0xB194,  1, G(CDF4) }, { 0xB198, 1, G(E724) }, { 0xB19A, 1, G(CC80) }, { 0xB19C, 1, G(CDE8) },
    { 0xB2B2,  1, G(E726) }, { 0xB2B8, 1, G(E6F6) },
    { 0xB2CE, 600, G(2068) },                       /* the places: 75 records of 16 bytes */
    { 0xB782,  1, G(CD1C) }, { 0xB784, 1, G(CDF6) },
    { 0xC000,  1, G(CB72) }, { 0xC09A, 1, G(CC7C) }, { 0xC09C, 1, G(CD26) }, { 0xC0A4, 1, G(CC74) }, { 0xC0A6, 1, G(3050) },
    { 0xC0AA,  1, G(CD28) }, { 0xC0CC, 1, G(CD0A) }, { 0xC0CE, 1, G(CDD6) }, { 0xC0D0, 1, G(E5B8) }, { 0xC0D2, 1, G(CD0E) },
    { 0xC0D6,  1, G(CD0C) }, { 0xC0DC, 1, G(CD16) }, { 0xC0DE, 1, G(E5BA) }, { 0xC0E0, 1, G(1A4C) }, { 0xC0E2, 1, G(CD20) },
    { 0xC0E4,  1, G(CD10) }, { 0xC166, 1, G(CD2E) }, { 0xC168, 1, G(CD30) },
    { 0xC5F4,  1, G(CC72) }, { 0xC62C, 1, G(CD22) }, { 0xC62E, 1, G(CD1A) },
    { 0xDEB4,  1, G(C92C) }, { 0xDEB8, 1, G(CD24) }, { 0xDED4, 1, G(E5C2) }, { 0xDECE, 1, G(CE24) }, { 0xDEF2, 1, G(CE26) }, { 0xDEF6, 1, G(CE28) }, { 0xE478, 1, G(CE00) }, /* the ejected pilot's camera; the last camera's heading, which that one keeps */
    { 0xDEFA, 1, G(CC78) },
    { 0xDEFC,  1, G(1A52) }, { 0xDEFE, 1, G(CC76) }, { 0xDF02, 1, G(CC7A) },
    { 0xE00C,  1, G(CDD8) }, { 0xE304, 18, G(2044) },    /* the two targets */
    { 0xE32A,  1, G(3054) }, { 0xE474, 1, G(CDEE) },
    { 0xE56C,  1, G(1A50) }, { 0xE572, 1, G(E6FA) }, { 0xE578, 1, G(CD2A) }, { 0xE57C, 1, G(E6FC) }, { 0xE582, 1, G(E6FE) },
    { 0xE586,  1, G(CDE6) },
};
static const struct { uint16_t dos; uint32_t mac; } LONGS[] = {
    { 0x2DFC, G(B9EA) }, { 0x2E00, G(B9EE) }, { 0x2E04, G(B9F2) }, { 0xBA3C, G(CC9E) }, { 0xC056, G(CCA2) },
};

/* Tables with a layout of their own. */
static void copy_tables(mac_flight *f)
{
    mac_host *h = f->h;
    for (unsigned n = 0; n < 30; n++)                                       /* aircraft and ships: words but for two longs */
        for (unsigned k = 0; k < 0x24; k += 2) {
            const unsigned from = 0xC16A + 0x24 * n + k;
            const uint32_t to = G(2518) + 0x24 * n + k;
            if (k == 8 || k == 12) { mac_p32(h, to, d32(f, from)); k += 2; }
            else mac_p16(h, to, d16(f, from));
        }
    for (unsigned n = 0; n < 12; n++)                                       /* missiles and bombs in the air */
        for (unsigned k = 0; k < 0x1C; k += 2) mac_p16(h, G(C452) + 0x1C * n + k, d16(f, 0x3C3A + 0x1C * n + k));
    const unsigned own = d16(f, 0xB198);                                    /* the first shells are the jet's own; the Macintosh marks those */
    for (unsigned n = 0; n < 20; n++) {
        const unsigned from = 0xE47A + 12 * n;
        for (unsigned k = 0; k < 12; k += 2) mac_p16(h, G(305C) + 14 * n + k, d16(f, from + k));
        mac_p16(h, G(305A) + 14 * n, n < own && d16(f, from));
    }
    for (unsigned n = 0; n < 16; n++) {                                     /* where the jet has been, for the view from behind */
        const unsigned from = 0xB094 + 16 * n;
        const uint32_t to = G(EAC4) + 16 * n;
        mac_p32(h, to, d32(f, from)); mac_p32(h, to + 4, d32(f, from + 4));
        for (unsigned k = 8; k < 16; k += 2) mac_p16(h, to + k, d16(f, from + k));
    }
    /* The objects on the ground: five scales of up to 32 tiles, each a list of 7-byte records that is the same in both games but for
     * the order of the bytes in a word. The last byte is the model; its top bit says that the place has a line in the list of
     * changed objects, which holds what stands there now (a mission's target, a wreck). */
    for (unsigned n = 0; n < 5 * 32; n++) {
        const unsigned count = d16(f, 0x061E + 2 * n), from = d16(f, 0xE330 + 2 * n);
        const uint32_t to = mac_g32(h, G(CE2E) + 4 * n);
        if (n % 32 >= mac_g16(h, G(BAFC) + 2 * (n / 32)) || count != mac_g16(h, G(BB06) + 2 * n)) continue;
        for (unsigned k = 0; k < count; k++) m68k_w8(&h->cpu, to + 7 * k + 6, d8(f, from + 7 * k + 6));
    }
    const unsigned changed = d16(f, 0x9932) <= CHANGED ? d16(f, 0x9932) : 0;
    for (unsigned n = 0; n < changed; n++) {
        for (unsigned k = 0; k < 4; k++) mac_p8(h, G(E75E) + 10 * n + k, d8(f, 0xB79E + 5 * n + k));
        mac_p8(h, G(E75E) + 10 * n + 8, d8(f, 0xB79E + 5 * n + 4));
    }
    mac_p16(h, G(E88A), changed);
    for (unsigned n = 0; n < 256; n++) mac_p8(h, G(2950) + n, d8(f, 0xB1A0 + n));       /* which squares of the map are whose */
    for (unsigned n = 0; n < 256; n++) mac_p8(h, G(BE48) + n, d8(f, 0x0960 + n));       /* the camera's zoom for each model */
}

static void copy_state(mac_flight *f)
{
    mac_host *h = f->h;
    for (size_t r = 0; r < sizeof WORDS / sizeof *WORDS; r++)
        for (unsigned k = 0; k < WORDS[r].n; k++) mac_p16(h, WORDS[r].mac + 2 * k, d16(f, WORDS[r].dos + 2 * k));
    for (size_t r = 0; r < sizeof LONGS / sizeof *LONGS; r++) mac_p32(h, LONGS[r].mac, d32(f, LONGS[r].dos));
    copy_tables(f);
    mac_p16(h, G(B050), 0);                                                 /* how far this picture turns those parts (11:026F2): the game has done it */
    mac_p8(h, G(CC84), d8(f, 0x294B));                                      /* the head-up display's size */
    mac_p16(h, G(E6F8), d8(f, 0x294A));                                     /* and how much of it is shown */
    mac_p16(h, G(B8BA), d8(f, 0xC6B2));
    mac_p16(h, G(E608), d16(f, 0x9B34) & ~0x0100u);                         /* the flight's switches, but for "take what lies under the sight" */
    for (unsigned k = 0; k < 8; k++) mac_p8(h, G(CDF8) + k, d8(f, 0x9900 + k));         /* the G reading */
    for (unsigned k = 0; k < sizeof f->s->campaign; k += 2) mac_p16(h, G(06C2) + 0x38 + k, f->s->campaign[k] | f->s->campaign[k + 1] << 8);
}

void mac_state_take(mac_state *s, const uint8_t *mem, uint16_t segment)
{
    const uint32_t from = (uint32_t)segment << 4, whole = from > 0xF0000 ? 0x100000 - from : 0x10000;
    memcpy(s->ds, mem + from, whole);
    if (whole < 0x10000) memcpy(s->ds + whole, mem, 0x10000 - whole);
    const uint32_t campaign = ((uint32_t)(s->ds[0x9926] | s->ds[0x9927] << 8) << 4) + (uint32_t)(s->ds[0x9924] | s->ds[0x9925] << 8);
    for (unsigned k = 0; k < sizeof s->campaign; k++) s->campaign[k] = mem[(campaign + 0x38 + k) & 0xFFFFF];
}

/* ---- the program's parts ---------------------------------------------------------------------------------------------- */
/* Calls a routine with words ('w') and longs ('l') as a C compiler of the time pushed them: the first argument lowest. */
static int run(mac_flight *f, int segment, uint32_t offset, const char *kinds, ...)
{
    uint8_t b[64];
    int n = 0;
    va_list v;
    va_start(v, kinds);
    for (; *kinds && n <= 60; kinds++) {
        const uint32_t x = va_arg(v, uint32_t);
        if (*kinds == 'l') { b[n++] = (uint8_t)(x >> 24); b[n++] = (uint8_t)(x >> 16); }
        b[n++] = (uint8_t)(x >> 8); b[n++] = (uint8_t)x;
    }
    va_end(v);
    return mac_call(f->h, segment, offset, b, n);
}

/* Runs a stretch of a routine, from `from` to just before `to`, with `locals` bytes of its own variables. */
static int stretch(mac_flight *f, int segment, uint32_t from, uint32_t to)
{
    m68k *c = &f->h->cpu;
    if (c->stop) return 0;
    c->a[6] = FRAME_AT; c->a[7] = FRAME_AT - 0x200;
    c->pc = mac_code(segment, from);
    return m68k_run(c, mac_code(segment, to), 100000000u);
}
static uint32_t local16(mac_flight *f, int at) { return m68k_r16(&f->h->cpu, (uint32_t)(FRAME_AT + at)); }

/* The pilot's sight: from 8 G on the program darkens the whole screen by 5 of 100 a step, under it the light returns by 10 (12:02D50, in
 * the routine that works the G out, which is this game's business here). CB6A is how dark it is. */
static int sight(mac_flight *f, int steps)
{
    if (steps > 20) steps = 20;                         /* black, or clear again */
    while (steps-- > 0) if (!stretch(f, 12, 0x02D50, 0x02DEE)) return 0;
    return 1;
}
int mac_flight_dark(const mac_flight *f) { return (int)mac_g16(f->h, G(CB6A)); }

static uint32_t mix(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }
static uint32_t mix_words(const mac_flight *f, uint32_t h, unsigned at, unsigned n) { while (n--) { h = mix(h, d16(f, at)); at += 2; } return h; }

/* The place names of the theatre: this game keeps 2-byte pointers to them, the Macintosh 4-byte ones. */
static void copy_names(mac_flight *f)       /* the places' and targets' names; the game fills some in after a flight has begun */
{
    mac_host *h = f->h;
    uint32_t seen = 2166136261u;
    for (unsigned n = 0; n < NAMES; n++) {
        const unsigned from = d16(f, 0xDF08 + 2 * n);
        const uint32_t to = f->names + NAME_ROOM * n;
        for (unsigned k = 0; k < NAME_ROOM; k++) {
            const unsigned c = from && k < NAME_ROOM - 1 ? d8(f, from + k) : 0;
            m68k_w8(&h->cpu, to + k, c);
            seen = mix(seen, c);
            if (!c) break;
        }
        mac_p32(h, G(1E44) + 4 * n, to);
    }
    f->names_seen = seen;
}

/* A theatre: its places, its ground and its models, from the player's own world file by the program's own loaders. */
static int load_theatre(mac_flight *f, int theatre)
{
    mac_p16(f->h, G(06FA), (uint32_t)theatre);
    if (!run(f, 2, 0x04F36, "") || !run(f, 2, 0x06764, "") || !run(f, 2, 0x068B2, "")) return 0;
    const uint32_t models = mac_g32(f->h, G(CB46));
    if (models) mac_handle_free(f->h, models);
    if (!stretch(f, 11, 0x01756, 0x0178E)) return 0;                        /* the third set of models is the theatre's own */
    for (unsigned k = 0; k < 0x40; k++) mac_p8(f->h, G(DE5A) + k, m68k_r8(&f->h->cpu, mac_at(G(BF58) + 0x40u * (unsigned)theatre + k)));   /* 13:01436 */
    /* Which piece of ground lies in which square is taken from the game that is being played. The two games' world files are the same
     * but for three squares of Kuwait: there the Macintosh has the map of the first DOS release (473.01), which leaves out the air bases
     * at Riyadh and Kuwait City. 473.02 put them in, and the rules land, take off and are shot at there (docs/mac-audit.md, M47). */
    static const struct { uint16_t dos, n; uint32_t mac; } SQUARES[] = { { 0x9F98, 256, G(DE9A) }, { 0x9D40, 512, G(DF9A) }, { 0x9B38, 512, G(E19A) }, { 0x9934, 512, G(E39A) } };
    for (unsigned r = 0; r < sizeof SQUARES / sizeof *SQUARES; r++)
        for (unsigned k = 0; k < SQUARES[r].n; k++) mac_p8(f->h, SQUARES[r].mac + k, d8(f, SQUARES[r].dos + k));
    f->theatre = theatre;
    f->started = 0;
    return 1;
}

static uint32_t lamp_at(mac_flight *f, int n) { return mac_g32(f->h, G(CC4A)) + 0x24u * (unsigned)n; }

/* The lamps: on and off as this game last drew them. Four blink on the Macintosh where this game's logic switches them every
 * picture; two of those are set by the head-up display's code, these two by the flight logic (13:0109A and 13:010F6). */
static int lamps(mac_flight *f)
{
    m68k *c = &f->h->cpu;
    for (int n = 0; n < LAMPS; n++) {
        const unsigned flags = d16(f, 0x9B34);
        unsigned want = d16(f, 0x4712 + 12u * (unsigned)n) ? 1 : 2;
        if (n == 0x16 || n == 0x17 || (n >= FLIR && n <= 0x1E)) continue;   /* the two displays' own */
        if (n == 3 || n == 4 || n == 0x24) want = m68k_r16(c, lamp_at(f, n) + 8);   /* drawn by the parts below */
        if (n == 0x1F) want = flags & 4 ? 3 : 2;
        if (n == 0x22) want = flags & 1 ? 2 : (int16_t)d16(f, 0xB194) < 250 ? 1 : 3;
        const unsigned drawn = m68k_r16(c, lamp_at(f, n) + 0x0A);
        if ((want != drawn || want >= 3) && want && !run(f, 2, 0x02FBE, "ww", (uint32_t)n, want)) return 0;
    }
    return 1;
}

static int digits(mac_flight *f)
{
    const uint32_t seen = mix(mix_words(f, 2166136261u, 0x3666, 4), d16(f, 0x2E0A));
    if (f->started && seen == f->digits_seen) return 1;
    f->digits_seen = seen;
    for (unsigned n = 1; n < 4; n++) if (!run(f, 2, 0x034D2, "w", n)) return 0;                     /* flares, chaff, decoys */
    return run(f, 2, 0x03490, "") && run(f, 2, 0x03694, "");                                            /* fuel, thrust */
}

/* The left display: the map with the route, the radar that is sweeping, the aircraft, the missiles and the jet, as the
 * flight logic draws them at every step (13:05AD8, 13:03152, 13:01742, 13:03E2E), or the page of numbers. */
static int left_display(mac_flight *f, int new_step)
{
    mac_host *h = f->h;
    m68k *c = &h->cpu;
    /* One more is the same stretch of land: this map has twice the dots. It starts at 2 (13:058FC) where this game starts at 1, and
     * its keys go down to 3 where this game's go down to 2. Both end at 9, so the closest map shows twice as much here. */
    const unsigned mode = d16(f, 0xDF06), zoom = d16(f, 0x40AE) < 9 ? d16(f, 0x40AE) + 1 : 9;
    if (!f->started || mode != mac_g16(h, G(3056)) || (mode == LEFT_MAP && zoom != mac_g16(h, G(C5F0)))) {
        mac_p16(h, G(C5F0), zoom);
        if (!run(f, 11, 0x0494C, "w", mode)) return 0;
        new_step = 1;
    }
    if (mode != LEFT_MAP || !new_step) return 1;
    if (!stretch(f, 13, 0x05ADA, 0x05B38)) return 0;                        /* the map, moved along when the jet nears its edge; the route */
    const uint32_t x = local16(f, -6), y = local16(f, -8);
    c->a[6] = FRAME_AT;
    if ((int16_t)d16(f, 0x3D98) > 0 && (int16_t)d16(f, 0xC09C) > 1) {       /* who has detected you: the size of the arc, then the mark, which is lit on odd counts of B8F0 (D209: by time) */
        if (!stretch(f, 13, 0x03386, 0x033E8)) return 0;
        const uint32_t count = mac_g16(h, G(B8F0));
        mac_p16(h, G(B8F0), (uint32_t)fixes_blink((uint16_t)d16(f, 0x3D98), (uint16_t)d16(f, 0x368E)));
        const int drawn = stretch(f, 13, 0x033E8, 0x03526);
        mac_p16(h, G(B8F0), count);
        if (!drawn) return 0;
    }
    const int blink = fixes_blink((uint16_t)d16(f, 0x3D8E), (uint16_t)d16(f, 0x368E));
    const uint32_t enemy = m68k_r8(c, mac_at(G(CC52))), bright = m68k_r8(c, mac_at(G(CC5D))), shot = m68k_r8(c, mac_at(G(CC4F)));
    for (unsigned n = 0; n < d16(f, 0xDEFC) && n < 30; n++) {
        const uint32_t at = G(2518) + 0x24 * n;
        if (!(m68k_r8(c, mac_at(at + 0x19)) & 2) || (n == 0 && d16(f, 0x990E) == 0)) continue;
        const uint32_t colour = n == 0 && (int16_t)d16(f, 0xE304) >= 5 && blink ? bright : enemy;
        if (!run(f, 11, 0x05108, "wwww", mac_g16(h, at + 2), mac_g16(h, at + 4), colour, 1u)) return 0;
    }
    for (unsigned n = 0; blink && n < 8; n++) {
        const uint32_t at = G(C452) + 0x1C * n;
        if (mac_g16(h, at + 14) && !run(f, 11, 0x05108, "wwww", mac_g16(h, at), mac_g16(h, at + 2), shot, 0u)) return 0;
    }
    const uint32_t turn = ((d16(f, 0x2DEE) + 0x1000u) & 0xFFFF) >> 13 & 7;
    return run(f, 3, 0x040C4, "lllww", (uint32_t)(FRAME_AT - 0x100), mac_g32(h, G(B1EA) + 4 * turn), mac_at(G(CA1E)), x, y);
}

static int right_display(mac_flight *f, int new_step)
{
    mac_host *h = f->h;
    const unsigned mode = d16(f, 0xE008);
    uint32_t seen = mix(2166136261u, mode);
    if (mode == RIGHT_ROUTE) seen = mix(mix_words(f, seen, 0x2E9E, 10), d16(f, 0xB838)), seen = mix(seen, d16(f, 0x3D8E) >> 5);
    if (mode == RIGHT_ARMS) seen = mix_words(f, seen, 0x3670, 8);
    if (mode == RIGHT_ORDERS) seen = mix(mix_words(f, mix(mix(seen, f->names_seen), d16(f, 0x9B34) & 0x6000), 0xE304, 18), d16(f, 0xDEB4) < d16(f, 0x9912));
    if (mode == RIGHT_CAMERA) {
        /* The camera's screen is wiped when the pilot looks in another direction (13:007B0) and when the cockpit comes back, not when
         * a target is lost: the next one is mostly found at once. With none for a while there is nothing to keep. */
        const int none = d16(f, 0x3D92) == 0xFFFF && d16(f, 0x3D94) == 0xFFFF;
        f->no_target = none ? f->no_target + (new_step && f->no_target < NO_TARGET) : 0;
        seen = mix(mix(seen, d16(f, 0xE582)), f->no_target == NO_TARGET);
    }
    if (f->started && f->cockpit && seen == f->right_seen && mode == mac_g16(h, G(3058))) return 1;
    f->right_seen = seen;
    return run(f, 11, 0x049F0, "w", mode);
}

/* Lines for the pilot. The Macintosh has two kinds (the second argument of 11:0551A): what the player has just done stands in the
 * middle of the head-up display for three seconds, and what others do runs through a strip below it. This game shows every line in
 * the middle. Which kind a line is follows from the game's own words for it: the first kind begins or ends with one of these. */
static unsigned capital(unsigned c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }       /* this game turns a text into capitals where it lies, when it is drawn */
static int same(const char *line, const char *words, size_t n)
{
    for (size_t k = 0; k < n; k++) if (capital((uint8_t)line[k]) != capital((uint8_t)words[k])) return 0;
    return 1;
}
static int middle_line(const mac_flight *f, const char *line)
{
    static const uint16_t BEGINS[] = { 0x4274, 0x42FB, 0x43A8, 0x43B6, 0x43C7, 0x43D4, 0x3E45, 0x3E93, 0x3EA7, 0x3EFA, 0x3F05, 0x3F1B, 0x2E80, 0x2E90, 0x3DD5 };
    enum { RELEASED = 0x3DF8, FIRED = 0x3F29, WEAPONS = 0x369A, WEAPON_SIZE = 0x1A, WEAPON_COUNT = 20 };
    const char *words = (const char *)f->s->ds;
    const size_t whole = strlen(line), released = strlen(words + RELEASED), fired = strlen(words + FIRED);
    for (unsigned n = 0; n < sizeof BEGINS / sizeof *BEGINS; n++) {
        const size_t part = strlen(words + BEGINS[n]);
        if (part && part <= whole && same(line, words + BEGINS[n], part)) return 1;
    }
    if (whole >= released && same(line + whole - released, words + RELEASED, released)) return 1;
    if (whole < fired || !same(line + whole - fired, words + FIRED, fired)) return 0;
    for (unsigned n = 0; n < WEAPON_COUNT; n++) {                           /* a missile of somebody else's runs through the strip */
        const char *name = words + WEAPONS + WEAPON_SIZE * n;
        if (strlen(name) == whole - fired && same(line, name, whole - fired)) return 1;
    }
    return 0;
}

static int messages(mac_flight *f)
{
    uint8_t text[80];
    unsigned k = 0;
    for (; k < sizeof text - 1 && d8(f, 0xC5A4 + k); k++) text[k] = (uint8_t)capital(d8(f, 0xC5A4 + k));
    memset(text + k, 0, sizeof text - k);
    const int left = (int16_t)d16(f, 0x40CC);
    const int fresh = left > 0 && (left > f->message_time || memcmp(text, f->message, sizeof text) != 0);
    f->message_time = left;
    if (!fresh) return 1;
    memcpy(f->message, text, sizeof text);
    for (k = 0; k < sizeof text; k++) m68k_w8(&f->h->cpu, FRAME_AT - 0x1000 + k, text[k]);
    m68k_w16(&f->h->cpu, mac_code(11, 0x0551A), f->message_code);
    const int ok = run(f, 11, 0x0551A, "lw", (uint32_t)(FRAME_AT - 0x1000), (uint32_t)middle_line(f, (const char *)text));
    m68k_w16(&f->h->cpu, mac_code(11, 0x0551A), 0x4E75);
    return ok;
}

/* The program counts a message's time in pictures, and a picture is a step of the game: the strip moves 7 pixels (11:005BE), and a
 * standing line has one picture less to go (11:0493A, 12:049F2). So only a step's first picture counts. The pictures between it and
 * the next step show the strip on its way there, and leave the counters as they found them. */
static const uint32_t COUNTERS[KEPT] = { G(AF50), G(AF4A), G(AF4C), G(AF4E), G(E6F0), G(E6F2), G(EAC2) };   /* the strip's way, lines, first, next, busy */
enum { SEED_OFFSET = 0x21C };                       /* rand's, below register A5 (4:04E7C) */
#define SEED (0u - SEED_OFFSET)
static void counters_before(mac_flight *f, int new_step)
{
    /* a blast has a shape by chance in every picture: the same one until the next step */
    if (new_step) f->chance[0] = mac_g32(f->h, SEED); else mac_p32(f->h, SEED, f->chance[0]);
    if (new_step) {
        f->shown[IN_MIDDLE] = mac_g16(f->h, COUNTERS[IN_MIDDLE]) != 0;
        f->shown[OUTSIDE] = mac_g16(f->h, COUNTERS[OUTSIDE]) != 0 || mac_g16(f->h, COUNTERS[STRIP_BUSY]) == 2;
        return;
    }
    if (f->kept[STRIP] >= 7) mac_p16(f->h, COUNTERS[STRIP], f->kept[STRIP] - 7 + (7 * f->part >> 8));
    for (unsigned k = IN_MIDDLE; k <= OUTSIDE; k++) mac_p16(f->h, COUNTERS[k], (uint32_t)f->kept[k] + f->shown[k]);
}
static void counters_after(mac_flight *f, int new_step)
{
    if (new_step) f->chance[1] = mac_g32(f->h, SEED); else mac_p32(f->h, SEED, f->chance[1]);
    for (unsigned k = 0; k < KEPT; k++) {
        if (new_step) f->kept[k] = (uint16_t)mac_g16(f->h, COUNTERS[k]);
        else mac_p16(f->h, COUNTERS[k], f->kept[k]);
    }
}

/* Steps without a picture: the messages move on as if there had been one for each. */
static int pass_steps(mac_flight *f, int n)
{
    mac_host *h = f->h;
    if (n > 250) n = 250;                               /* longer than any line lasts */
    for (unsigned k = IN_MIDDLE; k <= OUTSIDE; k++) {
        const int left = (int16_t)mac_g16(h, COUNTERS[k]);
        if (left > 0) mac_p16(h, COUNTERS[k], left > n ? (uint32_t)(left - n) : 0);
    }
    for (; f->cockpit && n > 0; n--) if (!run(f, 11, 0x005BE, "w", 0u)) return 0;
    for (unsigned k = 0; k < KEPT; k++) f->kept[k] = (uint16_t)mac_g16(h, COUNTERS[k]);
    return 1;
}

/* The stripes' corners, which the program has just worked out and is about to paint from: four rows of seventeen words, the left and
 * the right end of each edge across, then down. The cameras' displays are painted by the same routine; the main view's is the one
 * whose centre is the middle of the window. The instruction this call stands for is MOVEQ #0,D4. */
static void note_stripes(mac_flight *f, int ground)
{
    m68k *c = &f->h->cpu;
    mac_stripes *e = &f->stripes;
    c->d[4] = 0;
    if (2 * mac_g16(f->h, G(CC66)) != mac_g16(f->h, G(C924))) return;
    e->drawn = ground;
    e->w = (int)mac_g16(f->h, G(C924));
    e->h = (int)m68k_r16(c, mac_g32(f->h, G(C410)) + 0x10) + 2;             /* the clip window's last row, and the one below it that the ground fills */
    const int flat = m68k_r16(c, c->a[6] - 0x8A) != 0;
    for (int k = 0; k < 16; k++) {
        const int q = k + 16 * ground;
        e->q[q].colour = ground ? flat ? 0x7C : k < 2 ? 0x70 : 0x6F + k : flat ? 0x88 : 0x80 + k;
        for (int j = 0; j < 4; j++) {
            const uint32_t at = c->a[6] + 2 * (uint32_t)(k + (j > 1)), right = j == 1 || j == 2 ? 0x22 : 0;
            e->q[q].x[j] = (int16_t)m68k_r16(c, at - 0x22 - right);
            e->q[q].y[j] = (int16_t)m68k_r16(c, at - 0x66 - right);
        }
    }
}

/* The program's calls that are answered here. */
static void own_call(mac_host *h, unsigned op)
{
    if (op == TRAP_SKY || op == TRAP_GROUND) { note_stripes(h->user, op == TRAP_GROUND); return; }
    if (op == TRAP_FLASH) { ((mac_flight *)h->user)->flash = 1; return; }
    if (op != TRAP_SCENE) { m68k_fail(&h->cpu, "call %04X is not known", op); return; }
    /* between the world and what is drawn over it (12:04BA8): leaves the world out */
    int w = 0, high = 0, row = 0;
    uint8_t *p = mac_pixmap(h, mac_g32(h, G(AC48)), &w, &high, &row);
    for (int y = 0; p && y < high; y++) memset(p + (size_t)y * (size_t)row, MAC_CLEAR, (size_t)w);
}

/* D199. The models' colour numbers go through a table (EE46 for surfaces, 9:01D76; for lines EE46, F246, F046 or EC46, 9:01D96). It turns
 * number 0, the DOS release's black, into 0 of the screen's colours, which on a Macintosh is always white; its black is 255. The word's high
 * byte is 0, not FFh: a plain colour that the shading by light (9:00582) leaves alone, as it leaves 0. */
static const uint32_t COLOURS[4] = { G(EE46), G(F246), G(F046), G(EC46) };
static void black_zero(mac_flight *f, int on)
{
    for (unsigned k = 0; k < 4; k++) mac_p16(f->h, COLOURS[k], on ? 0x00FFu : f->zero[k]);
}

mac_flight *mac_flight_open(const uint8_t *const fork[MAC_FILES], const size_t size[MAC_FILES], char *error, size_t room)
{
    mac_flight *f = calloc(1, sizeof *f);
    if (!f) { if (error && room) snprintf(error, room, "out of memory"); return NULL; }
    if (!(f->h = mac_host_open(fork, size, error, room))) { free(f); return NULL; }
    mac_host *h = f->h;
    f->theatre = -1; f->step = -1; f->detail = -1;
    h->tick_step = 1;
    /* the colours' set-up at the program's start (5:02502), and its set-up for a flight (13:01436) without the screen's gamma, the
     * joystick and the keyboard */
    int ok = run(f, 2, 0x0580C, "") && run(f, 13, 0x01526, "") && run(f, 11, 0x0172E, "") && run(f, 12, 0x00030, "");
    mac_p16(h, G(B24C), 0);
    ok = ok && run(f, 11, 0x03A4E, "") && run(f, 12, 0x0566E, "") && run(f, 12, 0x04D36, "") && run(f, 12, 0x04F8A, "w", 0u)
        && run(f, 9, 0x026FC, "l", 0u) && run(f, 12, 0x06FC2, "") && run(f, 11, 0x055A4, "") && run(f, 2, 0x05D8C, "")
        && run(f, 13, 0x06828, "") && run(f, 11, 0x00004, "");
    for (uint32_t n = 0; ok && n < LAMPS; n++) ok = run(f, 2, 0x02FBE, "ww", n, 2u);
    ok = ok && run(f, 12, 0x04D26, "");                                     /* pictures may be shown from here on */
    h->tick_step = 0;
    mac_p16(h, G(CB68), 0);                                                 /* the screen is not faded out: no curtain at the first picture */
    mac_p16(h, G(EBDE), 0);
    mac_p32(h, G(C928), mac_at(G(EC46)));                                   /* the colours for the map, as every picture of the world leaves it (12:04BAE) */
    /* What is this game's own business does nothing here: the fade between views, sounds, and the game's logic, which both releases
     * have inside their drawing (a shell that hits an aircraft or the ground, a hit on the jet, their messages, which target the
     * tracking camera takes next). */
    static const struct { int segment; uint32_t at; uint16_t code; } NOT_HERE[] = {
        { 12, 0x04F32, 0x4E75 }, { 13, 0x01184, 0x4E75 }, { 13, 0x04E3E, 0x4E75 }, { 13, 0x04FBA, 0x4E75 }, { 13, 0x052EC, 0x4E75 },   /* RTS */
        { 10, 0x00108, 0x6000 }, { 10, 0x0010A, 0x0182 },                   /* BRA 0028C: the search for the next place to look at */
        { 10, 0x0070E, 0x601A },                                            /* BRA 0072A: the same for the next aircraft */
    };
    for (unsigned k = 0; k < sizeof NOT_HERE / sizeof *NOT_HERE; k++) m68k_w16(&h->cpu, mac_code(NOT_HERE[k].segment, NOT_HERE[k].at), NOT_HERE[k].code);
    f->message_code = (uint16_t)m68k_r16(&h->cpu, mac_code(11, 0x0551A));
    m68k_w16(&h->cpu, mac_code(11, 0x0551A), 0x4E75);
    m68k_w16(&h->cpu, mac_code(12, 0x064D0), TRAP_FLASH);                   /* the red screen after a hit: noted for the caller */
    m68k_w16(&h->cpu, mac_code(12, 0x064D2), 0x4E75);
    m68k_w16(&h->cpu, mac_code(12, 0x060A6), TRAP_SKY);
    m68k_w16(&h->cpu, mac_code(12, 0x062D2), TRAP_GROUND);
    for (unsigned k = 0; k < 3; k++) {
        f->over_code[k] = (uint16_t)m68k_r16(&h->cpu, mac_code(10, 0x00A9C + 2 * k));
        f->over_code[3 + k] = (uint16_t)m68k_r16(&h->cpu, mac_code(10, 0x00C3C + 2 * k));
    }
    for (unsigned k = 0; k < 9; k++) f->scene_code[k] = (uint16_t)m68k_r16(&h->cpu, mac_code(12, 0x04B9C + 2 * k));
    for (unsigned k = 0; k < 4; k++) f->zero[k] = (uint16_t)mac_g16(h, COLOURS[k]);
    f->names = 0x700000;                                                    /* between the heap and the stack (mac_host.c) */
    h->hook = own_call;
    h->user = f;
    if (!ok || h->cpu.stop) {
        if (error && room) snprintf(error, room, "%s", h->cpu.error);
        mac_flight_close(f);
        return NULL;
    }
    return f;
}

void mac_flight_close(mac_flight *f)
{
    if (!f) return;
    mac_host_close(f->h);
    free(f);
}

static void world(mac_flight *f, int own)
{
    if (own == f->own_world && f->started) return;
    f->own_world = own;
    static const uint16_t without[9] = { 0x4E71, 0x4E71, 0x4E71, 0, 0, 0, TRAP_SCENE, 0x4E71, 0x4E71 };   /* 0: as it is (the objects: 10:0006C) */
    for (unsigned k = 0; k < 9; k++) m68k_w16(&f->h->cpu, mac_code(12, 0x04B9C + 2 * k), own || !without[k] ? f->scene_code[k] : without[k]);
    /* the blast and the tracers, which are painted over the finished world: they belong to it (two calls of three words each) */
    static const uint32_t OVER[2] = { 0x00A9C, 0x00C3C };
    for (unsigned k = 0; k < 6; k++) m68k_w16(&f->h->cpu, mac_code(10, OVER[k / 3] + 2 * (k % 3)), own ? f->over_code[k] : 0x4E71);
}

int mac_flight_effect(mac_flight *f, int blast, unsigned n, mac_effect *out)
{
    m68k *c = &f->h->cpu;
    const uint32_t handle = n < (blast ? 16u : 8u) ? mac_g32(f->h, (blast ? G(B096) : G(B076)) + 4 * n) : 0;
    if (!handle) return 0;
    uint32_t p = m68k_r32(c, handle);
    #define WORD(at_) ((int16_t)m68k_r16(c, p + (at_)))
    const int top = WORD(8), high = WORD(12) - top;                         /* the rows that have something in them */
    out->w = WORD(6) - WORD(2); out->h = high; out->x = WORD(16); out->y = WORD(18) + top; out->per = blast ? 40 : 25;
    #undef WORD
    if (out->w < 1 || out->w > 96 || high < 1 || high > 96) return 0;
    const unsigned clear = m68k_r8(c, p + 20);
    memset(out->px, 0, sizeof out->px);
    p += 21;
    for (int y = 0; y < high; y++) {
        const unsigned skip = m68k_r16(c, p), count = m68k_r16(c, p + 2);
        for (unsigned k = 0; k < count && skip + k < (unsigned)out->w; k++) {
            const unsigned v = m68k_r8(c, p + 4 + k);
            if (v != clear) out->px[(unsigned)(y * out->w) + skip + k] = (uint8_t)v;
        }
        p += 4 + count;
    }
    return 1;
}

int mac_flight_draw(mac_flight *f, const mac_state *s, unsigned how)
{
    mac_host *h = f->h;
    if (h->cpu.stop) return 0;
    f->s = s;
    f->flash = 0;
    f->stripes.drawn = 0;
    const int theatre = s->campaign[0] | s->campaign[1] << 8;
    if (theatre != f->theatre && !load_theatre(f, theatre)) return 0;
    const int step = (int)d16(f, 0x3D8E), new_step = step != f->step, clock = (int)d16(f, 0x9912);
    const int skipped = step > f->step ? step - f->step - 1 : 0;            /* steps nobody asked a picture of */
    f->step = step;
    if (clock < f->clock) f->started = 0;                                   /* another flight over the same theatre */
    f->clock = clock;
    const unsigned infrared = mac_g16(h, G(C5A2));
    copy_state(f);
    if (f->started && infrared != d16(f, 0x43E0) && !run(f, 2, 0x02FBE, "ww", (uint32_t)FLIR, d16(f, 0x43E0) ? 1u : 2u)) return 0;     /* 13:00A94: the key */
    if (new_step || !f->started) copy_names(f);
    if (f->started && skipped && !pass_steps(f, skipped)) return 0;
    if (f->started && new_step && !sight(f, skipped + 1)) return 0;
    if (!f->started) {
        if (!run(f, 12, 0x00030, "") || !run(f, 11, 0x005BE, "w", 1u)) return 0;    /* no message of the flight before is left (13:01580) */
        mac_p16(h, G(E6F0), 0); mac_p16(h, G(E6F2), 0); mac_p16(h, G(EAC2), 0); mac_p16(h, G(CB6A), 0);
        memset(f->kept, 0, sizeof f->kept); memset(f->shown, 0, sizeof f->shown); memset(f->message, 0, sizeof f->message);
        f->message_time = 0;
    }
    if (f->detail != (int)d16(f, 0x990E)) {                                 /* how far away things are drawn, from the detail level */
        f->detail = (int)d16(f, 0x990E);
        if (!run(f, 13, 0x012CC, "")) return 0;
    }
    /* The Macintosh shows the forward and side views with or without the cockpit, whichever the player chose last (13:0071C). This
     * game shows them with it, and has a view of its own without it: 44h. */
    const unsigned view = d16(f, 0xC0A6);
    mac_p16(h, G(EBDC), view >= 0x44);
    if (view != 0x8C) mac_p16(h, G(EBF8), 0);                               /* the last view of a flight stays until the next flight */
    world(f, (how & MAC_OWN_WORLD) != 0);
    black_zero(f, (how & MAC_BLACK_ZERO) != 0);
    if (new_step && (!messages(f) || !run(f, 12, 0x0687A, ""))) return 0;       /* the second: the fire's next colour */
    const int cockpit = mac_g16(h, G(B8E4)) != 0;
    if (cockpit && (!lamps(f) || !digits(f) || !left_display(f, new_step) || !right_display(f, new_step))) return 0;
    f->cockpit = cockpit;
    f->started = 1;
    counters_before(f, new_step);
    /* the row of the flight path marker, which the line to where a bomb would fall starts from (10:024FA): as the head-up display
     * puts it (11:03E0A), but not the one of the picture before */
    mac_p16(h, G(E604), (m68k_r8(&h->cpu, mac_at(G(CC84))) ? 0x3Cu : mac_g16(h, G(CB5C))) + (uint32_t)((int16_t)d16(f, 0x98F6) >> 6));
    /* A picture that changes the view only sets the new one up: the art, its colours, the size of the world (12:04F8A). The next
     * one shows it. */
    uint32_t counters[KEPT];
    for (unsigned k = 0; k < KEPT; k++) counters[k] = mac_g16(h, COUNTERS[k]);
    const uint32_t seed = mac_g32(h, SEED);
    if (new_step) f->fire = (uint16_t)mac_g16(h, G(EC40));                  /* the screen's routine moves the fire's colour on as well */
    for (int again = 0; again < 3; again++) {
        const unsigned shown = mac_g16(h, G(EBF2)), size = mac_g16(h, G(EBF4));
        for (unsigned k = 0; k < KEPT; k++) mac_p16(h, COUNTERS[k], counters[k]);
        mac_p32(h, SEED, seed);
        mac_p16(h, G(EC40), f->fire);
        mac_p16(h, G(CD18), d16(f, 0x9D3C)); mac_p16(h, G(CD1E), d16(f, 0x992E));       /* a blast: its frame moves on while it is drawn (10:00AB0) */
        if (!run(f, 12, 0x03EE6, "")) return 0;
        if (mac_g16(h, G(B8E4)) && !run(f, 11, 0x03B36, "")) return 0;
        if (!run(f, 12, 0x04F8A, "w", 0u)) return 0;
        if (shown == mac_g16(h, G(EBF2)) && size == mac_g16(h, G(EBF4))) break;
    }
    counters_after(f, new_step);
    return 1;
}

void mac_flight_time(mac_flight *f, uint32_t ticks, unsigned part) { f->h->ticks = ticks; f->part = part > 255 ? 255 : part; }

const char *mac_flight_error(const mac_flight *f) { return f->h->cpu.error; }
const uint8_t *mac_flight_picture(const mac_flight *f, int *row) { int w, high; return mac_pixels(f->h, f->h->screen_port, &w, &high, row); }
mac_host *mac_flight_host(mac_flight *f) { return f->h; }
int mac_flight_flash(const mac_flight *f) { return f->flash; }
const mac_stripes *mac_flight_stripes(const mac_flight *f) { return &f->stripes; }

void mac_flight_colours(mac_flight *f, uint8_t rgb[256][3])
{
    m68k *c = &f->h->cpu;
    const uint32_t table = m68k_r32(c, mac_g32(f->h, G(AC7E)));
    for (unsigned n = 0; n < 256; n++) for (unsigned k = 0; k < 3; k++) rgb[n][k] = (uint8_t)m68k_r8(c, table + 8 + 8 * n + 2 + 2 * k);
    memset(rgb[0], 0xFF, 3);                                                /* the program sets 1..254 (2:05EDE); the system keeps these two */
    memset(rgb[255], 0, 3);
}
