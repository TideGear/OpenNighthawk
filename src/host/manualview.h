/* manualview.h - the Manual tab in the window: finds the game's manual, has a thread of its own open it and draw its pages, and shows them.
 *
 * Pages are drawn at the size they have on the screen, the ones before and after ahead of time. Closing the manual lets go of the file, the
 * pictures and Windows' PDF component, so a flight that goes on afterwards carries nothing of it. Main thread only, but for the worker inside. */
#ifndef F117R_MANUALVIEW_H
#define F117R_MANUALVIEW_H

#include <stdint.h>

#include <SDL3/SDL.h>

/* Open it: chosen is the file the player named (manual in f117a.ini) or NULL, data the game's folder. */
void manualview_open(const char *chosen, const char *data);
void manualview_close(void);
int manualview_is_open(void);
/* A key pressed while it is open. Returns 1 when it asks to be closed (Esc). */
int manualview_key(const SDL_KeyboardEvent *key);
/* The mouse while it is open (motion, buttons, wheel). */
void manualview_mouse(SDL_Renderer *ren, const SDL_Event *ev);
/* Draw it over the window: text is the menu's 640x400 texture and px its pixels, at is where the menu goes; tabs draws the tab strip, pad with a gamepad's buttons in its hint. */
void manualview_draw(SDL_Renderer *ren, SDL_Texture *text, uint32_t *px, const SDL_FRect *at, int tabs, int pad);
/* Before SDL ends. */
void manualview_quit(void);

/* The manual's file: chosen when given, else a PDF called "manual" in the game's folder, in the library beside it, or in the library beside the
 * program. 0 when there is none. */
int manualview_find(const char *chosen, const char *data, char *path, size_t size);

#endif
