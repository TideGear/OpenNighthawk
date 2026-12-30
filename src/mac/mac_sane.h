/* mac_sane.h - the Macintosh's floating point (SANE, Pack 4), as the Macintosh release's code calls it (R144).
 *
 * The program keeps its numbers in the 80-bit extended format and asks the system for each operation (trap A9EBh). This is that
 * arithmetic in whole-number steps, so that a result cut to a pixel is the same on every compiler and PC. */
#ifndef F117_MAC_SANE_H
#define F117_MAC_SANE_H

#include "m68k.h"

typedef struct mac_ext { uint16_t se; uint64_t m; } mac_ext;                /* sign and exponent (bias 3FFFh), 64-bit mantissa with its first bit shown */

enum { SANE_NEAREST, SANE_UP, SANE_DOWN, SANE_ZERO };                       /* rounding, as bits 13 and 14 of the environment word */

mac_ext sane_add(mac_ext a, mac_ext b, int rounding);
mac_ext sane_mul(mac_ext a, mac_ext b, int rounding);
mac_ext sane_div(mac_ext a, mac_ext b, int rounding);
mac_ext sane_sqrt(mac_ext a, int rounding);
mac_ext sane_round(mac_ext a, int rounding);                                /* to a whole number */
mac_ext sane_narrow(mac_ext a, int bits, int least, int most, int rounding);/* to a shorter format: its mantissa bits and exponent range */
mac_ext sane_from_int(int64_t v);
int sane_compare(mac_ext a, mac_ext b);                                     /* -1, 0, 1; 2 when one is not a number */

/* Trap A9EBh: the operation word and the addresses are on the stack. 0 when the operation is not one of those above. */
int sane_call(m68k *c, uint16_t *environment);

#endif
