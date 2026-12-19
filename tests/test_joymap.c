/* test_joymap.c - joysticks, throttles, pedals and switches on the original's controls (src/host/joymap.c). */
#include "joymap.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static void round_trip(const char *text, const char *expect)
{
    jm_source s;
    char out[128];
    CHECK(jm_source_parse(text, &s));
    jm_source_format(&s, out, sizeof out);
    if (strcmp(out, expect)) { fprintf(stderr, "round trip %s -> %s (want %s)\n", text, out, expect); failures++; }
}

int main(void)
{
    /* the control syntax */
    round_trip("a2", "a2");
    round_trip("-a2", "-a2");
    round_trip("a5+", "a5+");
    round_trip("a5-", "a5-");
    round_trip("b31", "b31");
    round_trip("h0u", "h0u");
    round_trip("H1L", "h1l");
    round_trip("Saitek X52 Flight Control System/a2", "Saitek X52 Flight Control System/a2");
    round_trip("T-Rudder#1/a0", "T-Rudder/a0");
    round_trip("T-Rudder#2/a1+", "T-Rudder#2/a1+");
    round_trip("Odd / Name/b3", "Odd / Name/b3");          /* the control follows the last slash */
    round_trip("  T.16000M / b4  ", "T.16000M/b4");
    jm_source s, t;
    CHECK(!jm_source_parse("", &s));
    CHECK(!jm_source_parse("x3", &s));
    CHECK(!jm_source_parse("a", &s));
    CHECK(!jm_source_parse("-b2", &s));
    CHECK(!jm_source_parse("h0x", &s));
    CHECK(!jm_source_parse("/b2", &s));
    CHECK(!jm_source_parse("a2+x", &s));
    CHECK(jm_source_parse("Pedals#3/a1", &s) && s.ordinal == 3 && !strcmp(s.device, "Pedals") && s.kind == JM_AXIS && s.index == 1);
    CHECK(jm_source_parse("Pedals#3/a1", &s) && jm_source_parse("Pedals#3/-a1", &t) && jm_source_equal(&s, &t));
    CHECK(jm_source_parse("Pedals/a1+", &s) && jm_source_parse("Pedals/a1-", &t) && !jm_source_equal(&s, &t));
    CHECK(jm_source_parse("Pedals/b1", &s) && jm_source_parse("Pedals#2/b1", &t) && !jm_source_equal(&s, &t));
    {
        char d[128];
        jm_source_parse("T.16000M#2/-a2", &s); jm_source_describe(&s, d, sizeof d);
        CHECK(!strcmp(d, "T.16000M #2 axis 2 reversed"));
        jm_source_parse("h0d", &s); jm_source_describe(&s, d, sizeof d);
        CHECK(!strcmp(d, "controller hat 0 down"));
    }

    /* the settings */
    joymap_config c;
    CHECK(joymap_load(&c, NULL) == 0 && c.joystick == 2 && c.key_stick == 1 && c.stick_x.kind == JM_NONE && c.look_latch == 0);
    {   /* the default bindings (R117): the gamepad's right stick on the four looks, R3 on the compact cockpit */
        char keys[1024];
        joymap_format_keys(&c, keys, sizeof keys);
        CHECK(c.nkeys == 5 && !strcmp(keys, "ga3-:Shift+/ | ga3+:Shift+. | ga2-:Shift+, | ga2+:Shift+M | g8:C"));
        CHECK(jm_look_view("Shift+/") == 0x44 && jm_look_view("Shift+.") == 0x41 && jm_look_view("Shift+,") == 0x43 && jm_look_view("Shift+M") == 0x42 && !jm_look_view("C"));
        joymap_config d;
        joymap_load(&d, "joy-keys = X52/b5:G\n");                       /* a list saved before the defaults: they are added */
        CHECK(d.nkeys == 6 && !strcmp(d.keys[0].key, "G") && !strcmp(d.keys[5].key, "C"));
        joymap_load(&d, "joy-keys = X52/b5:G | g8:F1\n");               /* a control the player bound keeps its key */
        CHECK(d.nkeys == 6 && !strcmp(d.keys[1].key, "F1"));
        joymap_load(&d, "joy-keys = X52/b5:G\njoy-keys-version = 2\n");  /* the player's own list: as it is */
        CHECK(d.nkeys == 1);
        joymap_load(&d, "joy-keys-version = 2\n");                       /* every binding removed */
        CHECK(d.nkeys == 0);
        joymap_load(&d, "look = latch\n");
        CHECK(d.look_latch == 1 && d.nkeys == 5);
        CHECK(joymap_load(&d, "look = sometimes\n") == 0 && d.look_latch == 0);
    }
    {   /* gamepad controls in SDL's gamepad numbering */
        char txt[96], dsc[96];
        CHECK(jm_source_parse("ga2-", &s) && s.kind == JM_PAD_HALF && s.index == 2 && s.sign == -1);
        jm_source_format(&s, txt, sizeof txt); jm_source_describe(&s, dsc, sizeof dsc);
        CHECK(!strcmp(txt, "ga2-") && !strcmp(dsc, "right stick left"));
        CHECK(jm_source_parse("g8", &s) && s.kind == JM_PAD_BUTTON && s.index == 8);
        jm_source_format(&s, txt, sizeof txt); jm_source_describe(&s, dsc, sizeof dsc);
        CHECK(!strcmp(txt, "g8") && !strcmp(dsc, "R3"));
        CHECK(!jm_pressed(&s, 0, 0) && jm_pressed(&s, 1, 0));
        CHECK(jm_source_parse("ga3+", &s) && !jm_pressed(&s, 16000, 0) && jm_pressed(&s, 17000, 0) && jm_pressed(&s, 9000, 1));
        CHECK(!jm_source_parse("ga2", &s) && !jm_source_parse("g", &s) && !jm_source_parse("g40", &s));
    }
    const char *ini =
        "joy-keys-version = 2\n"
        "joystick = yes\n"
        "key-stick = no\n"
        "joy-stick-x = X52/a0\n"
        "joy-stick-y = X52/-a1\n"
        "joy-throttle = X52 Throttle/-a2\n"
        "joy-fire1 = X52/b0\n"
        "joy-fire2 = X52/h0d\n"
        "joy-keys = X52/b5:G | X52/h0u:F1 | Pedals/a2+:Space | bad entry | X52/b5:H\n"
        "joy-switches = X52 Throttle/b20:gear | Pedals/a0+:brakes | X52/b9:wings\n";
    CHECK(joymap_load(&c, ini) == 9);
    CHECK(c.joystick == 1 && c.key_stick == 0);
    CHECK(c.stick_x.kind == JM_AXIS && c.stick_x.sign == 1 && c.stick_y.sign == -1 && !strcmp(c.throttle.device, "X52 Throttle"));
    CHECK(c.fire1.kind == JM_BUTTON && c.fire2.kind == JM_HAT && c.fire2.sign == JM_HAT_DOWN);
    CHECK(c.nkeys == 3);                                       /* the malformed entry dropped, b5 replaced by H */
    CHECK(!strcmp(c.keys[0].key, "H") && !strcmp(c.keys[2].key, "Space"));
    CHECK(c.nswitches == 2 && c.switches[0].what == JM_GEAR && c.switches[1].what == JM_BRAKES && c.switches[1].src.kind == JM_HALF);
    {
        char keys[1024], sw[512];
        joymap_format_keys(&c, keys, sizeof keys);
        CHECK(!strcmp(keys, "X52/b5:H | X52/h0u:F1 | Pedals/a2+:Space"));
        joymap_format_switches(&c, sw, sizeof sw);
        CHECK(!strcmp(sw, "X52 Throttle/b20:gear | Pedals/a0+:brakes"));
        joymap_config d;
        char again[2048];
        snprintf(again, sizeof again, "joy-keys-version = 2\njoy-keys = %s\njoy-switches = %s\n", keys, sw);
        joymap_load(&d, again);
        CHECK(d.nkeys == 3 && d.nswitches == 2 && jm_source_equal(&d.keys[2].src, &c.keys[2].src));
    }
    CHECK(joymap_clear_key(&c, "F1") == 1 && c.nkeys == 2);
    CHECK(joymap_load(&c, "joy-stick-x = X52/b0\njoy-fire1 = X52/a1\n") == 0);   /* an axis where a button belongs, and the reverse */
    CHECK(joymap_load(&c, "joystick = sometimes\n") == 0 && c.joystick == 2);

    /* axes and buttons */
    jm_source_parse("a1", &s); CHECK(jm_axis(&s, -32768) == -32767 && jm_axis(&s, 1000) == 1000);
    jm_source_parse("-a1", &s); CHECK(jm_axis(&s, 1000) == -1000);
    jm_source_parse("a3+", &s);
    CHECK(!jm_pressed(&s, 16000, 0) && jm_pressed(&s, 17000, 0));
    CHECK(jm_pressed(&s, 9000, 1) && !jm_pressed(&s, 8000, 1));         /* hysteresis */
    CHECK(!jm_pressed(&s, -32768, 0));
    jm_source_parse("a3-", &s); CHECK(jm_pressed(&s, -32768, 0) && !jm_pressed(&s, 32767, 0));
    jm_source_parse("h0l", &s); CHECK(jm_pressed(&s, JM_HAT_LEFT | JM_HAT_UP, 0) && !jm_pressed(&s, JM_HAT_RIGHT, 0));
    jm_source_parse("b2", &s); CHECK(jm_pressed(&s, 1, 0) && !jm_pressed(&s, 0, 1));

    /* the throttle: the lever's ends, every level, steady near a boundary */
    CHECK(jm_throttle_level(-32768, -1) == 0 && jm_throttle_level(32767, -1) == 100);
    CHECK(jm_throttle_level(-32768 + 655, 40) == 0);                     /* under 2 %: idle */
    CHECK(jm_throttle_level(32767 - 655, 40) == 100);
    for (int pct = 0; pct <= 100; pct += 10) {
        const int lever = -32768 + (int)(pct * 655.35);
        CHECK(jm_throttle_level(lever, -1) == pct);
    }
    CHECK(jm_throttle_level(-32768 + (int)(5 * 655.35), -1) == 5);
    {
        const int at = -32768 + (int)(45.5 * 655.35);                   /* just past halfway from 40 to 50 */
        CHECK(jm_throttle_level(at, 40) == 40);
        CHECK(jm_throttle_level(at, 50) == 50);
        CHECK(jm_throttle_level(-32768 + (int)(47 * 655.35), 40) == 50);
    }
    /* the keys reach every level from every level, through the game's own arithmetic */
    for (int a = 0; a < 12; a++)
        for (int b = 0; b < 12; b++) {
            static const int L[] = { 0, 5, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100 };
            int cur = L[a], presses = 0;
            while (cur != L[b] && presses < 20) {
                const int k = jm_throttle_key(cur, L[b]);
                if (k == '=') cur += cur < 10 ? 5 : 10;
                else if (k == '-') cur -= 10;
                else if (k == '+') cur = 100;
                else if (k == '_') cur = 0;
                if (cur < 0) cur = 0;
                if (cur > 100) cur = 100;
                presses++;
            }
            if (cur != L[b]) { fprintf(stderr, "throttle %d -> %d never arrives\n", L[a], L[b]); failures++; }
            if (presses > 11) { fprintf(stderr, "throttle %d -> %d takes %d presses\n", L[a], L[b], presses); failures++; }
        }
    CHECK(jm_throttle_key(50, 50) == 0);
    /* engine damage: the game caps the throttle at a multiple of 4 every frame, which its keys may not reach */
    for (int cap = 0; cap <= 100; cap += 4)
        for (int b = 0; b < 12; b++) {
            static const int L[] = { 0, 5, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100 };
            int cur = cap, last = 0, last_value = 0, unchanged = 0, presses = 0;
            for (;;) {
                const int k = jm_throttle_key(cur, L[b]);
                if (last) unchanged = cur == last_value ? unchanged + 1 : 0;
                if (!k || jm_throttle_stuck(k, last, unchanged)) break;
                last = k; last_value = cur;
                if (k == '=') cur += cur < 10 ? 5 : 10;
                else if (k == '-') cur -= 10;
                else if (k == '+') cur = 100;
                else if (k == '_') cur = 0;
                if (cur < 0) cur = 0;
                if (cur > cap) cur = cap;
                if (++presses > 14) break;
            }
            if (presses > 14) { fprintf(stderr, "damaged throttle (cap %d) toward %d never stops\n", cap, L[b]); failures++; }
        }
    CHECK(jm_throttle_stuck('=', '-', 0) && jm_throttle_stuck('+', '-', 0) && !jm_throttle_stuck('=', '=', 2) && jm_throttle_stuck('+', '+', 3));

    /* switches: as the game's bytes read in flight (gear byte 1 down; switch bits 1 flaps, 3 brakes) */
    CHECK(jm_switch_state(JM_GEAR, 1, 0) == 1 && jm_switch_state(JM_GEAR, 0, 0xFF) == 0);
    CHECK(jm_switch_state(JM_FLAPS, 0, 0x02) == 1 && jm_switch_state(JM_FLAPS, 0, 0x09) == 0);
    CHECK(jm_switch_state(JM_BRAKES, 0, 0x08) == 1 && jm_switch_state(JM_BRAKES, 1, 0x03) == 0);
    CHECK(jm_switch_key(JM_GEAR) == '6' && jm_switch_key(JM_FLAPS) == '9' && jm_switch_key(JM_BRAKES) == '0');

    /* the calibration: fire 1 at the centre, then the corner before fire 2, the digit last */
    {
        jm_calibration_step st[16];
        const int n = jm_calibration(st, 16);
        CHECK(n >= 7 && st[n - 1].x < 0);
        CHECK(st[0].at >= 0.35 && st[1].at - st[0].at >= 0.4);
        int corner = -1, fire2 = -1;
        for (int i = 0; i < n - 1; i++) {
            CHECK(i == 0 || st[i].at > st[i - 1].at);
            if (st[i].x == 255 && corner < 0) corner = i;
            if (st[i].buttons & 2) { fire2 = i; CHECK(st[i].x == 255 && st[i].y == 255); }
        }
        CHECK(corner >= 0 && fire2 > corner);
        int low = -1;
        for (int i = 0; i < n - 1; i++) if (st[i].x == 0 && st[i].y == 0 && low < 0) low = i;
        CHECK(low >= 0 && low < corner);                                /* the low extreme comes before the high one */
    }

    /* the keyboard on the stick */
    {
        int x = 0, y = 0;
        jm_key_stick(2, 0.1, &x, &y);
        CHECK(x > 0 && x < 32767 && y == 0);
        for (int i = 0; i < 5; i++) jm_key_stick(2, 0.1, &x, &y);
        CHECK(x == 32767);
        jm_key_stick(1, 0.016, &x, &y);
        CHECK(x < 0 && x > -32767);                                     /* reversed: from the centre */
        jm_key_stick(4 | 8, 0.1, &x, &y);
        CHECK(x == 0 && y == 0);                                        /* opposite keys cancel */
        jm_key_stick(8, 0.5, &x, &y);
        CHECK(y > 0);
        jm_key_stick(0, 0.016, &x, &y);
        CHECK(x == 0 && y == 0);
    }

    /* press-to-bind */
    {
        jm_snapshot base = { 0 }, now;
        base.naxes = 4; base.nbuttons = 12; base.nhats = 1;
        base.axis[2] = -32768;                                         /* a toe brake or trigger at rest */
        base.button[5] = 1;                                             /* a button already held is not a press */
        base.hat[0] = 0;
        jm_source cap;
        memset(&cap, 0, sizeof cap);                                    /* jm_capture leaves the device to its caller, as main.c clears it */
        now = base;
        now.axis[0] = 9000; now.axis[1] = -15000;                       /* drift and small moves are nothing */
        CHECK(!jm_capture(&base, &now, JM_CAPTURE_AXIS, &cap) && !jm_capture(&base, &now, JM_CAPTURE_PRESS, &cap));
        now.axis[1] = 30000;                                            /* pulled back: axis 1, positive */
        CHECK(jm_capture(&base, &now, JM_CAPTURE_AXIS, &cap) && cap.kind == JM_AXIS && cap.index == 1 && cap.sign == 1);
        now = base; now.axis[3] = -32000;                               /* a lever pushed toward -: reversed */
        CHECK(jm_capture(&base, &now, JM_CAPTURE_AXIS, &cap) && cap.kind == JM_AXIS && cap.index == 3 && cap.sign == -1);
        now = base; now.axis[2] = 20000;                                /* the toe brake pressed: a half axis */
        CHECK(jm_capture(&base, &now, JM_CAPTURE_PRESS, &cap) && cap.kind == JM_HALF && cap.index == 2 && cap.sign == 1);
        char text[96];
        jm_source_format(&cap, text, sizeof text);
        CHECK(!strcmp(text, "a2+"));
        now = base; now.button[7] = 1;
        CHECK(!jm_capture(&base, &now, JM_CAPTURE_AXIS, &cap));         /* an axis was asked for */
        CHECK(jm_capture(&base, &now, JM_CAPTURE_PRESS, &cap) && cap.kind == JM_BUTTON && cap.index == 7);
        now = base; now.hat[0] = JM_HAT_LEFT;
        CHECK(jm_capture(&base, &now, JM_CAPTURE_PRESS, &cap) && cap.kind == JM_HAT && cap.index == 0 && cap.sign == JM_HAT_LEFT);
        jm_source_format(&cap, text, sizeof text);
        CHECK(!strcmp(text, "h0l"));
        now = base; now.button[5] = 1;
        CHECK(!jm_capture(&base, &now, JM_CAPTURE_PRESS, &cap));        /* still the same held button */
    }

    if (failures) { fprintf(stderr, "%d failures\n", failures); return 1; }
    printf("joymap: all checks passed\n");
    return 0;
}
