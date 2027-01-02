/* stand_in.h - a graphics device that is a program drawing with the processor, which the system offers where no card or driver works: Windows' Basic Render Driver,
 * Mesa's llvmpipe... The compositor does not use one (R188): Windows 10's crashes while it prepares our programs, and our own drawing is made for the processor. */
#ifndef F117R_STAND_IN_H
#define F117R_STAND_IN_H
#include <stddef.h>

static inline int stand_in_name(const char *device)
{
    static const char *const names[] = { "basic render", "llvmpipe", "lavapipe", "softpipe", "swiftshader", NULL };
    for (int i = 0; device && names[i]; i++)
        for (const char *at = device; *at; at++) {
            size_t n = 0;
            while (names[i][n] && (at[n] >= 'A' && at[n] <= 'Z' ? at[n] + 32 : at[n]) == names[i][n]) n++;
            if (!names[i][n]) return 1;
        }
    return 0;
}

#endif
