/* ask.h - one question over the whole picture before the game starts: a title,
 * an explanation and two answers, for the keyboard, the mouse and a gamepad.
 * No SDL here: main.c translates the events and shows the picture. */
#ifndef F117R_ASK_H
#define F117R_ASK_H

#include <stdint.h>

enum { ASK_W = 640, ASK_H = 400 };
typedef enum { ASK_UP, ASK_DOWN, ASK_ACCEPT } ask_key;
typedef struct {
    const char *title, *text, *answer[2];
    int choice;                     /* the marked answer; 0 at first */
    int done;
} ask_state;

/* What the first start asks about terrain masking; the setup wizard says the same in its own words. */
#define TERRAIN_QUESTION \
    "In the original game radars, pilots and missiles see straight through mountains. " \
    "With realistic terrain masking, mountains and hills block the view for both sides. Fly low behind a ridge and the enemy loses you, " \
    "but you cannot lock, guide a laser bomb or photograph what you cannot see either. " \
    "Not sure? Leave it on. You can change it at any time: press ` and choose Terrain masking."

void ask_press(ask_state *s, ask_key k);
/* The pointer at a place of the ASK_W x ASK_H picture: marks the answer under it and, with click, takes it. */
void ask_point(ask_state *s, int x, int y, int click);
void ask_render(const ask_state *s, uint32_t *pixels);

#endif
