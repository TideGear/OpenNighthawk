/* test_ask.c - the question before the first start (src/host/ask.c): moving, answering, pointing, and that every word of it fits. */
#include "ask.h"
#include "nocard.h"
#include "../src/present/stand_in.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); failures++; } } while (0)
static uint32_t with[ASK_W * ASK_H], without[ASK_W * ASK_H];
static const char ON[] = "On: mountains hide you, and your targets", OFF[] = "Off: as in the original game";

/* No usable graphics card (src/host/nocard.c): when it is asked, what the answer does later, which devices are stand-ins, and that its words fit. */
static void no_card(void)
{
    const int near = 12000, far = 20000, maximum = 1 << 22;
    CHECK(nocard_next(1, maximum, near, NOCARD_UNDECIDED, 1) == NOCARD_NOTHING);      /* the card works */
    CHECK(nocard_next(1, maximum, near, NOCARD_SHORTEN, 1) == NOCARD_NOTHING);        /* ... again: the player's own distance is back */
    CHECK(nocard_next(0, maximum, near, NOCARD_UNDECIDED, 1) == NOCARD_ASK);
    CHECK(nocard_next(0, far, near, NOCARD_UNDECIDED, 1) == NOCARD_ASK);
    CHECK(nocard_next(0, near, near, NOCARD_UNDECIDED, 1) == NOCARD_NOTHING);         /* near enough already */
    CHECK(nocard_next(0, 0, near, NOCARD_UNDECIDED, 1) == NOCARD_NOTHING);
    CHECK(nocard_next(0, maximum, near, NOCARD_UNDECIDED, 0) == NOCARD_NOTHING);      /* nobody to ask: nothing changes by itself */
    CHECK(nocard_next(0, maximum, near, NOCARD_SHORTEN, 0) == NOCARD_APPLY);
    CHECK(nocard_next(0, maximum, near, NOCARD_KEEP, 1) == NOCARD_NOTHING);
    CHECK(nocard_parse("yes") == NOCARD_SHORTEN && nocard_parse("no") == NOCARD_KEEP && nocard_parse("near") == -2 && nocard_parse("") == -2);
    CHECK(stand_in_name("Microsoft Basic Render Driver") && stand_in_name("llvmpipe (LLVM 17.0.6, 256 bits)") && stand_in_name("SwiftShader Device (LLVM 10.0.0)"));
    CHECK(!stand_in_name("NVIDIA GeForce RTX 3060") && !stand_in_name("Intel(R) UHD Graphics 630") && !stand_in_name("") && !stand_in_name(NULL));

    static char text[800];
    snprintf(text, sizeof text, NOCARD_QUESTION, "4194304");                          /* longer than any name of a distance */
    ask_state s = { NOCARD_TITLE, text, { NOCARD_YES, NOCARD_NO }, 0, 0 };
    ask_render(&s, with);
    *strrchr(text, ' ') = 0; *strrchr(text, ' ') = 0;                       /* without "press `." */
    ask_render(&s, without);
    int last = -1, changed = 0;
    for (int i = 0; i < ASK_W * ASK_H; i++) if (with[i] != without[i]) { changed++; last = i / ASK_W; }
    CHECK(changed > 20 && last < 262);
}

int main(void)
{
    no_card();
    ask_state s = { "TERRAIN MASKING", TERRAIN_QUESTION, { ON, OFF }, 0, 0 };
    CHECK(s.choice == 0 && !s.done);                       /* "on" is marked at first */
    ask_press(&s, ASK_UP); CHECK(s.choice == 0 && !s.done);
    ask_press(&s, ASK_DOWN); CHECK(s.choice == 1 && !s.done);
    ask_press(&s, ASK_DOWN); CHECK(s.choice == 1);
    ask_press(&s, ASK_UP); CHECK(s.choice == 0);
    ask_press(&s, ASK_ACCEPT); CHECK(s.choice == 0 && s.done);

    /* the pointer: over each answer it marks it, a click takes it, and beside both nothing happens */
    int over[2] = { 0, 0 };
    for (int y = 0; y < ASK_H; y++)
        for (int x = 0; x < ASK_W; x += 7) {
            ask_state p = s; p.done = 0; p.choice = 0;
            ask_point(&p, x, y, 0); CHECK(!p.done);
            const int second = p.choice == 1;
            p = s; p.done = 0; p.choice = 1;
            ask_point(&p, x, y, 0);
            const int first = p.choice == 0;
            CHECK(!(first && second));
            over[0] += first; over[1] += second;
            p = s; p.done = 0;
            ask_point(&p, x, y, 1); CHECK(p.done == (first || second)); if (p.done) CHECK(p.choice == second);
        }
    CHECK(over[0] > 100 && over[0] == over[1]);

    /* the text ends well above the answers and inside the frame: without its last word the picture is another one, so nothing is cut */
    s.done = 0; ask_render(&s, with);
    static char shorter[sizeof TERRAIN_QUESTION]; strcpy(shorter, TERRAIN_QUESTION); *strrchr(shorter, ' ') = 0;
    ask_state t = s; t.text = shorter; ask_render(&t, without);
    int last = -1, changed = 0;
    for (int i = 0; i < ASK_W * ASK_H; i++) if (with[i] != without[i]) { changed++; last = i / ASK_W; }
    CHECK(changed > 20 && last > 160 && last < 262);       /* the first answer starts at 268 */
    t = s; t.text = ""; ask_render(&t, without);
    for (int i = 0; i < ASK_W * ASK_H; i++) if (with[i] != without[i]) CHECK(i % ASK_W >= 90 && i % ASK_W < 550);
    CHECK(strlen(ON) * 8 + 32 < 480 && strlen(OFF) * 8 + 32 < 480);
    if (failures) return 1;
    puts("first-start question: ok");
    return 0;
}
