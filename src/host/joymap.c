/* joymap.c - joysticks, HOTAS throttles, pedals and switches (see joymap.h). */
#include "joymap.h"

#include "config.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void joymap_defaults(joymap_config *c)
{
    memset(c, 0, sizeof *c);
    c->joystick = 2;
    c->key_stick = 1;
    joymap_set_option(c, "joy-keys", JM_PAD_DEFAULTS);
    c->keys_given = 0;
}

int jm_look_view(const char *key)
{
    static const struct { const char *key; int view; } LOOKS[] = { { "Shift+/", 0x44 }, { "Shift+.", 0x41 }, { "Shift+,", 0x43 }, { "Shift+M", 0x42 } };
    for (unsigned i = 0; i < sizeof LOOKS / sizeof LOOKS[0]; i++) if (!strcmp(key, LOOKS[i].key)) return LOOKS[i].view;
    return 0;
}

static void copy_trim(char *out, size_t size, const char *from, size_t len)
{
    while (len && (*from == ' ' || *from == '\t')) { from++; len--; }
    while (len && (from[len - 1] == ' ' || from[len - 1] == '\t')) len--;
    if (len >= size) len = size - 1;
    memcpy(out, from, len);
    out[len] = 0;
}

int jm_source_parse(const char *text, jm_source *s)
{
    memset(s, 0, sizeof *s);
    s->ordinal = 1;
    char buf[160];
    copy_trim(buf, sizeof buf, text, strlen(text));
    if (!buf[0]) return 0;
    char *control = strrchr(buf, '/');
    if (control) {
        *control++ = 0;
        char *hash = strrchr(buf, '#');
        if (hash && hash[1]) {
            char *end;
            const long n = strtol(hash + 1, &end, 10);
            if (!*end && n >= 1 && n <= 16) { s->ordinal = (int)n; *hash = 0; }
        }
        copy_trim(s->device, sizeof s->device, buf, strlen(buf));
        if (!s->device[0]) return 0;
    } else control = buf;
    while (*control == ' ' || *control == '\t') control++;
    if (*control == 'g' || *control == 'G') {                         /* a gamepad's button or half axis, SDL's numbering */
        control++;
        const int axis = *control == 'a' || *control == 'A';
        if (axis) control++;
        char *end;
        const long n = strtol(control, &end, 10);
        if (end == control || n < 0 || n > 31) return 0;
        s->index = (int)n;
        if (!axis && !*end) { s->kind = JM_PAD_BUTTON; return 1; }
        if (axis && (*end == '+' || *end == '-') && !end[1]) { s->kind = JM_PAD_HALF; s->sign = *end == '+' ? 1 : -1; return 1; }
        return 0;
    }
    int reverse = 0;
    if (*control == '-') { reverse = 1; control++; }
    const char kind = *control++;
    char *end;
    const long n = strtol(control, &end, 10);
    if (end == control || n < 0 || n > 63) return 0;
    s->index = (int)n;
    if (kind == 'a' || kind == 'A') {
        if (!*end) { s->kind = JM_AXIS; s->sign = reverse ? -1 : 1; return 1; }
        if ((*end == '+' || *end == '-') && !end[1] && !reverse) { s->kind = JM_HALF; s->sign = *end == '+' ? 1 : -1; return 1; }
        return 0;
    }
    if (reverse) return 0;
    if ((kind == 'b' || kind == 'B') && !*end) { s->kind = JM_BUTTON; return 1; }
    if ((kind == 'h' || kind == 'H') && *end && !end[1]) {
        s->kind = JM_HAT;
        switch (*end) {
        case 'u': case 'U': s->sign = JM_HAT_UP; return 1;
        case 'd': case 'D': s->sign = JM_HAT_DOWN; return 1;
        case 'l': case 'L': s->sign = JM_HAT_LEFT; return 1;
        case 'r': case 'R': s->sign = JM_HAT_RIGHT; return 1;
        }
    }
    s->kind = JM_NONE;
    return 0;
}

void jm_source_format(const jm_source *s, char *buf, size_t size)
{
    char control[16] = "";
    switch (s->kind) {
    case JM_AXIS: snprintf(control, sizeof control, "%sa%d", s->sign < 0 ? "-" : "", s->index); break;
    case JM_HALF: snprintf(control, sizeof control, "a%d%c", s->index, s->sign < 0 ? '-' : '+'); break;
    case JM_BUTTON: snprintf(control, sizeof control, "b%d", s->index); break;
    case JM_HAT: snprintf(control, sizeof control, "h%d%c", s->index,
                          s->sign == JM_HAT_UP ? 'u' : s->sign == JM_HAT_DOWN ? 'd' : s->sign == JM_HAT_LEFT ? 'l' : 'r'); break;
    case JM_PAD_BUTTON: snprintf(control, sizeof control, "g%d", s->index); break;
    case JM_PAD_HALF: snprintf(control, sizeof control, "ga%d%c", s->index, s->sign < 0 ? '-' : '+'); break;
    default: if (size) buf[0] = 0; return;
    }
    if (!s->device[0]) snprintf(buf, size, "%s", control);
    else if (s->ordinal > 1) snprintf(buf, size, "%s#%d/%s", s->device, s->ordinal, control);
    else snprintf(buf, size, "%s/%s", s->device, control);
}

int jm_source_equal(const jm_source *a, const jm_source *b)
{
    if (a->kind != b->kind || a->index != b->index || strcmp(a->device, b->device) || a->ordinal != b->ordinal) return 0;
    return a->kind == JM_AXIS || a->kind == JM_BUTTON || a->kind == JM_PAD_BUTTON || a->sign == b->sign;   /* a reversed axis is the same control */
}

void jm_source_describe(const jm_source *s, char *buf, size_t size)
{
    char dev[JM_DEVICE_NAME + 8];
    if (!s->device[0]) snprintf(dev, sizeof dev, "controller");
    else if (s->ordinal > 1) snprintf(dev, sizeof dev, "%s #%d", s->device, s->ordinal);
    else snprintf(dev, sizeof dev, "%s", s->device);
    switch (s->kind) {
    case JM_AXIS: snprintf(buf, size, "%s axis %d%s", dev, s->index, s->sign < 0 ? " reversed" : ""); break;
    case JM_HALF: snprintf(buf, size, "%s axis %d %s", dev, s->index, s->sign < 0 ? "-" : "+"); break;
    case JM_BUTTON: snprintf(buf, size, "%s button %d", dev, s->index); break;
    case JM_HAT: snprintf(buf, size, "%s hat %d %s", dev, s->index,
                          s->sign == JM_HAT_UP ? "up" : s->sign == JM_HAT_DOWN ? "down" : s->sign == JM_HAT_LEFT ? "left" : "right"); break;
    case JM_PAD_BUTTON: {
        static const char *const NAMES[] = { "A", "B", "X", "Y", "Back", "Guide", "Start", "L3", "R3", "LB", "RB",
                                             "D-pad up", "D-pad down", "D-pad left", "D-pad right", "Misc" };
        if (s->index < (int)(sizeof NAMES / sizeof NAMES[0])) snprintf(buf, size, "%s%s%s", s->device[0] ? dev : "", s->device[0] ? " " : "", NAMES[s->index]);
        else snprintf(buf, size, "%s gamepad button %d", dev, s->index);
        break;
    }
    case JM_PAD_HALF: {
        static const char *const AXES[][2] = { { "left stick left", "left stick right" }, { "left stick up", "left stick down" },
                                               { "right stick left", "right stick right" }, { "right stick up", "right stick down" },
                                               { "LT", "LT" }, { "RT", "RT" } };
        if (s->index < 6) snprintf(buf, size, "%s%s%s", s->device[0] ? dev : "", s->device[0] ? " " : "", AXES[s->index][s->sign > 0]);
        else snprintf(buf, size, "%s gamepad axis %d %s", dev, s->index, s->sign < 0 ? "-" : "+");
        break;
    }
    default: snprintf(buf, size, "none");
    }
}

static const char *const SWITCH_NAMES[JM_SWITCH_KINDS] = { "gear", "flaps", "brakes" };
const char *jm_switch_name(int what) { return what >= 0 && what < JM_SWITCH_KINDS ? SWITCH_NAMES[what] : "?"; }

/* "SRC:VALUE|SRC:VALUE": the value follows the last colon of each entry (device names may hold colons, values do not). */
static int each_entry(const char *list, int (*take)(void *, const jm_source *, const char *), void *user)
{
    int n = 0;
    const char *p = list;
    while (*p) {
        const char *bar = strchr(p, '|');
        const size_t len = bar ? (size_t)(bar - p) : strlen(p);
        char entry[192];
        copy_trim(entry, sizeof entry, p, len);
        char *colon = strrchr(entry, ':');
        if (colon && colon != entry) {
            *colon = 0;
            jm_source s;
            char value[JM_KEYNAME];
            copy_trim(value, sizeof value, colon + 1, strlen(colon + 1));
            if (value[0] && jm_source_parse(entry, &s) && take(user, &s, value)) n++;
        }
        if (!bar) break;
        p = bar + 1;
    }
    return n;
}

static int take_key(void *user, const jm_source *s, const char *value) { return joymap_set_key((joymap_config *)user, s, value); }
static int take_switch(void *user, const jm_source *s, const char *value)
{
    for (int w = 0; w < JM_SWITCH_KINDS; w++)
        if (!strcmp(value, SWITCH_NAMES[w])) return joymap_set_switch((joymap_config *)user, s, w);
    return 0;
}

int joymap_set_key(joymap_config *c, const jm_source *s, const char *key)
{
    int j = 0;
    while (j < c->nkeys && !jm_source_equal(&c->keys[j].src, s)) j++;
    if (j == c->nkeys) { if (c->nkeys == JM_MAX_KEYS) return 0; c->nkeys++; }
    c->keys[j].src = *s;
    snprintf(c->keys[j].key, sizeof c->keys[j].key, "%s", key);
    return 1;
}

int joymap_set_switch(joymap_config *c, const jm_source *s, int what)
{
    int j = 0;
    while (j < c->nswitches && !jm_source_equal(&c->switches[j].src, s)) j++;
    if (j == c->nswitches) { if (c->nswitches == JM_MAX_SWITCHES) return 0; c->nswitches++; }
    c->switches[j].src = *s;
    c->switches[j].what = what;
    return 1;
}

int joymap_clear_key(joymap_config *c, const char *key)
{
    int kept = 0, removed = 0;
    for (int j = 0; j < c->nkeys; j++) {
        if (!strcmp(c->keys[j].key, key)) { removed++; continue; }
        c->keys[kept++] = c->keys[j];
    }
    c->nkeys = kept;
    return removed;
}

void joymap_format_keys(const joymap_config *c, char *buf, size_t size)
{
    size_t used = 0;
    if (size) buf[0] = 0;
    for (int j = 0; j < c->nkeys && used < size; j++) {
        char src[128];
        jm_source_format(&c->keys[j].src, src, sizeof src);
        const int w = snprintf(buf + used, size - used, "%s%s:%s", used ? " | " : "", src, c->keys[j].key);
        if (w < 0 || (size_t)w >= size - used) { buf[used] = 0; break; }
        used += (size_t)w;
    }
}

void joymap_format_switches(const joymap_config *c, char *buf, size_t size)
{
    size_t used = 0;
    if (size) buf[0] = 0;
    for (int j = 0; j < c->nswitches && used < size; j++) {
        char src[128];
        jm_source_format(&c->switches[j].src, src, sizeof src);
        const int w = snprintf(buf + used, size - used, "%s%s:%s", used ? " | " : "", src, jm_switch_name(c->switches[j].what));
        if (w < 0 || (size_t)w >= size - used) { buf[used] = 0; break; }
        used += (size_t)w;
    }
}

int joymap_set_option(joymap_config *c, const char *key, const char *value)
{
    if (!strcmp(key, "joystick")) {
        if (!strcmp(value, "no")) c->joystick = 0;
        else if (!strcmp(value, "yes")) c->joystick = 1;
        else if (!strcmp(value, "auto")) c->joystick = 2;
        else return 0;
        return 1;
    }
    if (!strcmp(key, "key-stick")) {
        if (!strcmp(value, "no")) c->key_stick = 0;
        else if (!strcmp(value, "yes")) c->key_stick = 1;
        else return 0;
        return 1;
    }
    if (!strcmp(key, "look")) {
        if (!strcmp(value, "hold")) c->look_latch = 0;
        else if (!strcmp(value, "latch")) c->look_latch = 1;
        else return 0;
        return 1;
    }
    static const struct { const char *key; size_t at; int axis; } SOURCES[] = {
        { "joy-stick-x", offsetof(joymap_config, stick_x), 1 }, { "joy-stick-y", offsetof(joymap_config, stick_y), 1 },
        { "joy-throttle", offsetof(joymap_config, throttle), 1 },
        { "joy-fire1", offsetof(joymap_config, fire1), 0 }, { "joy-fire2", offsetof(joymap_config, fire2), 0 },
    };
    for (unsigned i = 0; i < sizeof SOURCES / sizeof SOURCES[0]; i++) {
        if (strcmp(key, SOURCES[i].key)) continue;
        jm_source *dst = (jm_source *)((char *)c + SOURCES[i].at);
        jm_source t;
        if (!value[0]) { memset(dst, 0, sizeof *dst); return 1; }          /* empty: back to the default */
        if (!jm_source_parse(value, &t) || (SOURCES[i].axis ? t.kind != JM_AXIS : t.kind == JM_AXIS)) return 0;
        *dst = t;
        return 1;
    }
    if (!strcmp(key, "joy-keys")) { c->nkeys = 0; c->keys_given = value[0] != 0; return each_entry(value[0] ? value : JM_PAD_DEFAULTS, take_key, c) > 0; }   /* empty: the defaults */
    if (!strcmp(key, "joy-keys-version")) { char *end; const long v = strtol(value, &end, 10); if (end == value || *end || v < 0) return 0; c->keys_version = (int)v; return 1; }
    if (!strcmp(key, "joy-switches")) { c->nswitches = 0; return value[0] ? each_entry(value, take_switch, c) > 0 : 1; }
    return 0;
}

int joymap_load(joymap_config *c, const char *ini_text)
{
    static const char *const KEYS[] = { "joystick", "key-stick", "look", "joy-stick-x", "joy-stick-y", "joy-throttle",
                                        "joy-fire1", "joy-fire2", "joy-keys", "joy-switches" };
    joymap_defaults(c);
    if (!ini_text) return 0;
    int n = 0;
    char v[4096];
    for (unsigned i = 0; i < sizeof KEYS / sizeof KEYS[0]; i++) {
        if (!config_get(ini_text, KEYS[i], v, sizeof v) || !v[0]) continue;
        joymap_config before = *c;
        if (joymap_set_option(c, KEYS[i], v)) n++;
        else *c = before;                                                  /* malformed: the default stays */
    }
    if (config_get(ini_text, "joy-keys-version", v, sizeof v)) joymap_set_option(c, "joy-keys-version", v);
    joymap_finish(c);
    return n;
}

void joymap_finish(joymap_config *c)
{
    const int own = c->keys_version >= atoi(JM_KEYS_VERSION);
    if (own && !c->keys_given) c->nkeys = 0;                               /* the player removed every binding */
    else if (!own && c->keys_given) {                                      /* a list from before the gamepad defaults: add them */
        joymap_config d; memset(&d, 0, sizeof d);
        each_entry(JM_PAD_DEFAULTS, take_key, &d);
        for (int j = 0; j < d.nkeys; j++) {
            int k = 0;
            while (k < c->nkeys && !jm_source_equal(&c->keys[k].src, &d.keys[j].src)) k++;
            if (k == c->nkeys) joymap_set_key(c, &d.keys[j].src, d.keys[j].key);
        }
    }
}

int jm_axis(const jm_source *s, int raw)
{
    if (raw < -32767) raw = -32767;
    if (raw > 32767) raw = 32767;
    return s->sign < 0 ? -raw : raw;
}

int jm_pressed(const jm_source *s, int raw, int was_pressed)
{
    switch (s->kind) {
    case JM_BUTTON: case JM_PAD_BUTTON: return raw != 0;
    case JM_HAT: return (raw & s->sign) != 0;
    case JM_HALF: case JM_PAD_HALF: {
        const int v = s->sign < 0 ? -raw : raw;
        return was_pressed ? v > 8192 : v > 16384;
    }
    default: return 0;
    }
}

static const int LEVELS[] = { 0, 5, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100 };
#define NLEVELS ((int)(sizeof LEVELS / sizeof LEVELS[0]))

int jm_throttle_level(int lever, int previous_level)
{
    if (lever < -32768) lever = -32768;
    if (lever > 32767) lever = 32767;
    const double p = (lever + 32768) * 100.0 / 65535.0;
    if (p < 2.0) return 0;                       /* the ends always reach idle and full */
    if (p > 98.0) return 100;
    int best = 0;
    for (int i = 1; i < NLEVELS; i++)
        if ((p > LEVELS[i] ? p - LEVELS[i] : LEVELS[i] - p) < (p > LEVELS[best] ? p - LEVELS[best] : LEVELS[best] - p)) best = i;
    int prev = -1;
    for (int i = 0; i < NLEVELS; i++) if (LEVELS[i] == previous_level) prev = i;
    if (prev < 0 || prev == best) return LEVELS[best];
    /* keep the previous level unless the lever is past the midpoint toward the new one by a margin */
    const int toward = best > prev ? prev + 1 : prev - 1;
    const double mid = (LEVELS[prev] + LEVELS[toward]) / 2.0;
    const double margin = 1.5;
    if (best > prev ? p < mid + margin : p > mid - margin) return LEVELS[prev];
    return LEVELS[best];
}

int jm_throttle_key(int current, int target)
{
    if (current == target) return 0;
    if (target >= 100) return '+';
    if (target <= 0) return current > 10 ? '_' : '-';
    return target > current ? '=' : '-';
}

int jm_throttle_stuck(int key, int last_key, int unchanged)
{
    const int up = key == '=' || key == '+', last_up = last_key == '=' || last_key == '+';
    if (last_key && key && up != last_up) return 1;
    return unchanged >= 3;
}

int jm_switch_state(int what, uint8_t gear, uint8_t switches)
{
    switch (what) {
    case JM_GEAR: return gear & 1;               /* 1: down (VGAME C977 flips it) */
    case JM_FLAPS: return (switches >> 1) & 1;   /* set: out (VGAME C993) */
    case JM_BRAKES: return (switches >> 3) & 1;  /* set: on (VGAME 2003) */
    default: return 0;
    }
}

int jm_switch_key(int what)
{
    return what == JM_GEAR ? '6' : what == JM_FLAPS ? '9' : what == JM_BRAKES ? '0' : 0;
}

int jm_calibration(jm_calibration_step *out, int max)
{
    static const jm_calibration_step steps[] = {
        { 0.42, 128, 128, 1 },     /* press fire 1: SETUP times its timer first (16 refreshes) */
        { 0.87, 128, 128, 0 },     /* let go, after SETUP's tick wait */
        { 0.93, 128, 128, 1 },     /* fire 1 with the stick centred: the centre */
        { 0.99, 128, 128, 0 },
        { 1.05, 0, 0, 0 },         /* the corner SETUP measures is read until fire 2: the low extreme ... */
        { 1.11, 255, 255, 0 },     /* ... then the high one, so the game learns both ranges ... */
        { 1.17, 255, 255, 2 },     /* ... and fire 2 there ends it */
        { 1.23, 128, 128, 0 },     /* back to the centre, buttons up */
        { 1.29, -1, -1, 0 },       /* the sound driver's digit */
    };
    const int n = (int)(sizeof steps / sizeof steps[0]);
    for (int i = 0; i < n && i < max; i++) out[i] = steps[i];
    return n;
}

void jm_key_stick(int held, double dt, int *x, int *y)
{
    const double rate = 32767.0 * 3.0;           /* full deflection in a third of a second */
    const int step = (int)(rate * (dt > 0.1 ? 0.1 : dt < 0 ? 0 : dt)) + 1;
    const int want_x = (held & 1) && !(held & 2) ? -32767 : (held & 2) && !(held & 1) ? 32767 : 0;
    const int want_y = (held & 4) && !(held & 8) ? -32767 : (held & 8) && !(held & 4) ? 32767 : 0;
    int *v[2] = { x, y };
    const int want[2] = { want_x, want_y };
    for (int i = 0; i < 2; i++) {
        if (!want[i] || (want[i] > 0) != (*v[i] > 0)) *v[i] = 0;      /* released or reversed: back to the centre at once */
        if (want[i] > 0) *v[i] = *v[i] + step > want[i] ? want[i] : *v[i] + step;
        else if (want[i] < 0) *v[i] = *v[i] - step < want[i] ? want[i] : *v[i] - step;
    }
}

int jm_capture(const jm_snapshot *base, const jm_snapshot *now, int mode, jm_source *s)
{
    const int far = 20000;                       /* well past any resting drift or a twitch of the hand */
    int best = -1, best_d = 0;
    for (int i = 0; i < now->naxes && i < base->naxes && i < JM_SNAP_AXES; i++) {
        const int d = (int)now->axis[i] - (int)base->axis[i];
        if ((d < 0 ? -d : d) >= far && (d < 0 ? -d : d) > (best_d < 0 ? -best_d : best_d)) { best = i; best_d = d; }
    }
    if (best >= 0) {
        s->kind = mode == JM_CAPTURE_AXIS ? JM_AXIS : JM_HALF;
        s->index = best;
        s->sign = best_d > 0 ? 1 : -1;
        return 1;
    }
    if (mode == JM_CAPTURE_AXIS) return 0;
    for (int i = 0; i < now->nbuttons && i < base->nbuttons && i < JM_SNAP_BUTTONS; i++)
        if (now->button[i] && !base->button[i]) { s->kind = JM_BUTTON; s->index = i; s->sign = 1; return 1; }
    for (int i = 0; i < now->nhats && i < base->nhats && i < JM_SNAP_HATS; i++) {
        const int fresh = now->hat[i] & ~base->hat[i] & 15;
        for (int bit = 1; bit <= 8; bit <<= 1)
            if (fresh & bit) { s->kind = JM_HAT; s->index = i; s->sign = bit; return 1; }
    }
    return 0;
}
