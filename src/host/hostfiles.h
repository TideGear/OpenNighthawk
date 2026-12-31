/* hostfiles.h - where the app keeps its own files: portable mode and the rotating runtime logs (roadmap, owner 16 Nov 2026).
 *
 * Portable mode: a file named portable.txt beside f117a.exe keeps everything in the install folder, so the folder can be
 * moved or copied with its data: pilots, recorded flights and the watch copy in userdata\, screenshots in screenshots\.
 * f117a.ini, the Mac recordings (mac-sounds\) and logs\ are beside the exe in every mode; relative paths in f117a.ini
 * are taken from its folder, so a game folder or MT-32 ROMs copied inside the install folder move with it too.
 *
 * Runtime logs: when the app has no console or redirected output (started from a shortcut, Explorer or RecompLauncher),
 * what it would print goes to logs\f117a-YYYYMMDD-HHMMSS.log beside the exe, crash reports included, and only the
 * newest HOSTLOG_KEEP logs are kept. Pure name logic here (tests/test_couch.c); main.c does the file work. */
#ifndef F117_HOSTFILES_H
#define F117_HOSTFILES_H

#include <stddef.h>

#define HOSTLOG_KEEP 10

/* Between a folder and a file's name. Elsewhere than on Windows a backslash is a letter of the name like any other (R163). */
#ifdef _WIN32
#define HOST_SEP "\\"
#else
#define HOST_SEP "/"
#endif

/* base_dir ends with a path separator (SDL_GetBasePath). out gets base_dir + "userdata\" (portable data folder). */
void hostfiles_portable_data(char *out, size_t cap, const char *base_dir);
/* out gets base_dir + "screenshots" (portable screenshots folder, no trailing separator). */
void hostfiles_portable_pictures(char *out, size_t cap, const char *base_dir);

/* "f117a-YYYYMMDD-HHMMSS.log" for the given local time. */
void hostlog_name(char *out, size_t cap, int year, int month, int day, int hour, int minute, int second);
/* Nonzero for a name hostlog_name makes (other files in logs\, such as setup logs, are never touched). */
int hostlog_is_ours(const char *name);
/* names: the folder's file names, any order. Fills old[] with the indices of the runtime logs to delete, oldest first,
 * so that keep_after_new - 1 remain and the new log makes keep_after_new. Returns how many. */
int hostlog_old(const char *const *names, int n, int keep_after_new, int *old);

#endif
