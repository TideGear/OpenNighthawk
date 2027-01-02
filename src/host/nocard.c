/* nocard.c - see nocard.h. */
#include "nocard.h"

#include <string.h>

int nocard_parse(const char *value)
{
    if (!strcmp(value, "yes")) return NOCARD_SHORTEN;
    if (!strcmp(value, "no")) return NOCARD_KEEP;
    return -2;
}

nocard_step nocard_next(int card_works, int units, int limit, int answer, int can_ask)
{
    if (card_works || units <= limit || answer == NOCARD_KEEP) return NOCARD_NOTHING;
    if (answer == NOCARD_SHORTEN) return NOCARD_APPLY;
    return can_ask ? NOCARD_ASK : NOCARD_NOTHING;
}
