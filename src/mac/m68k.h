/* m68k.h - a small 68020 interpreter (R144, 29 Dec 2026).
 *
 * It runs the drawing code of the Macintosh release of the game from the player's own copy (mac_flight.h), so that the
 * Macintosh cockpit is drawn by the program that drew it in 1994 and not by a description of it. User mode only, no
 * floating point: an instruction it does not have stops the run with a message, it is never guessed at.
 * tools/mac_cpu_check.py compares it with another emulator, instruction by instruction. */
#ifndef F117_M68K_H
#define F117_M68K_H

#include <stdint.h>

typedef struct m68k m68k;
struct m68k {
    uint32_t d[8], a[8], pc;
    uint8_t x, n, z, v, c;                      /* the condition codes, each 0 or 1 */
    uint8_t *mem;                               /* big-endian, addresses 0 to size - 1 */
    uint32_t size;
    int stop;                                   /* set by m68k_fail, or by the trap routine to end the run */
    uint64_t count;                             /* instructions so far */
    void *user;
    void (*trap)(m68k *c, unsigned op);         /* a system call (A000h-AFFFh); pc is already past it */
    char error[160];
};

/* Runs until pc is `until`, something stops it or `limit` instructions have gone by. 1 = it reached `until`. */
int m68k_run(m68k *c, uint32_t until, uint64_t limit);
void m68k_fail(m68k *c, const char *format, ...);

uint32_t m68k_r8(m68k *c, uint32_t at);
uint32_t m68k_r16(m68k *c, uint32_t at);
uint32_t m68k_r32(m68k *c, uint32_t at);
void m68k_w8(m68k *c, uint32_t at, uint32_t v);
void m68k_w16(m68k *c, uint32_t at, uint32_t v);
void m68k_w32(m68k *c, uint32_t at, uint32_t v);

#endif
