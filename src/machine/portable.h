/* portable.h - the few C library calls that have another name outside Windows. */
#ifndef F117R_PORTABLE_H
#define F117R_PORTABLE_H
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
static inline void set_env(const char *name, const char *value) { _putenv_s(name, value); }      /* an empty value takes the variable away */
#define text_same(a, b) (_stricmp((a), (b)) == 0)
#else
#include <strings.h>
static inline void set_env(const char *name, const char *value) { if (*value) setenv(name, value, 1); else unsetenv(name); }
#define text_same(a, b) (strcasecmp((a), (b)) == 0)
#endif
#endif
