/* runlog.h - what the runtime log says about the computer, for a player's problem report (R163; the owner, 31 December 2026).
 *
 * All of it is written once, at the start: the version of the game, the system, processor and memory, the settings in use, the displays,
 * and how the picture is drawn (graphics card and driver). Nothing here runs while the game plays. The player's own folder is written
 * as ~ so that a log sent to someone does not carry the name of the account. The log file itself: hostfiles.h, and main.c on Windows. */
#ifndef F117R_RUNLOG_H
#define F117R_RUNLOG_H

#include <SDL3/SDL.h>
#include <stdio.h>

/* Text with every mention of the player's own folder shortened to ~. home may be NULL. Returns out. */
char *runlog_private(char *out, size_t cap, const char *text, const char *home);

/* The same for a file name printed in a message: good until this thread's fourth call after it. */
const char *runlog_path(const char *path);

/* The game's version, the system, the processor and the memory. base_dir holds source-version.txt when setup built the game. */
void runlog_system(FILE *f, const char *base_dir);
/* The options in use: the settings file's, then the command line's (config_merge's list). */
void runlog_options(FILE *f, int argc, char **argv);
/* After the window is made: the displays, and what draws the picture. */
void runlog_display(FILE *f, SDL_Window *win, SDL_Renderer *ren);

#ifndef _WIN32
/* As Windows' runtime_log_open: with no file or pipe taking the output, it goes to logs/f117a-<date>-<time>.log beside the program, the
 * newest HOSTLOG_KEEP kept. And a crash writes its signal and where it happened there. */
void runlog_open(const char *base_dir, int argc, char **argv);
void runlog_crash_handler(void);
int runlog_is_own(void);                 /* the output goes to the log that runlog_open made */
#endif

#endif
