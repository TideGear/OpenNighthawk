/* inflate.h - undoing zlib's compression (RFC 1950, 1951), for the text in the player's PDF manual and this project's corrections to it.
 *
 * Small and careful rather than fast: every length and distance is checked, and nothing is written past the room given. */
#ifndef F117R_INFLATE_H
#define F117R_INFLATE_H

#include <stddef.h>
#include <stdint.h>

/* The zlib stream in (n bytes) into out: how many bytes came out, or -1 when the stream is damaged, ends early or holds more than room. */
long inflate_zlib(const uint8_t *in, size_t n, uint8_t *out, size_t room);

#endif
