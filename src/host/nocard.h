/* nocard.h - the draw distance on a PC whose graphics card the game cannot use (R187). The processor then draws the picture, and how far
 * the scenery reaches decides how long that takes, so the game offers once to draw it nearer. No SDL here. */
#ifndef F117R_NOCARD_H
#define F117R_NOCARD_H

/* no-card-shorten in f117a.ini: the player's answer. */
enum { NOCARD_UNDECIDED = -1, NOCARD_KEEP = 0, NOCARD_SHORTEN = 1 };
/* What the offer shortens the distance to (main.c's draw_distance_units). */
#define NOCARD_DISTANCE "near"
#define NOCARD_TITLE "NO USABLE GRAPHICS CARD"
#define NOCARD_QUESTION \
    "The game cannot use this PC's graphics card, so the processor draws the picture, which is much slower. " \
    "How far the scenery reaches matters most, and your Draw distance is %s. Shorten it to Near for now? " \
    "Your own choice comes back once the card works; a newer graphics driver may help. " \
    "You can change Draw distance at any time: press `."
#define NOCARD_YES "Shorten it to Near"
#define NOCARD_NO "Keep it as it is"

typedef enum { NOCARD_NOTHING, NOCARD_ASK, NOCARD_APPLY } nocard_step;

/* "yes" or "no" as an answer; -2 for anything else. */
int nocard_parse(const char *value);
/* What to do when the picture is drawn with card_works 0 or 1, the scenery reaching units while the offer's distance is limit, and this answer.
 * can_ask: somebody can see a question, and its answer can be kept. */
nocard_step nocard_next(int card_works, int units, int limit, int answer, int can_ask);

#endif
