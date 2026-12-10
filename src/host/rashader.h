/* RetroArch shader presets (.slangp) through librashader, on the SDL GPU renderer's Direct3D 12 device.
 * librashader.dll is optional: setup downloads the official prebuilt one; without it (or its runtime DLLs, or the
 * SDL bridge, or a Direct3D 12 renderer) rashader_open says why and the picture is drawn as before. */
#ifndef F117_RASHADER_H
#define F117_RASHADER_H
#include <SDL3/SDL.h>
#include <stddef.h>
#include <stdint.h>

/* Every parameter the preset declares (no cap: big presets declare hundreds). */
typedef struct rashader_param {
    char *name;                 /* whole, however long: it is the key a saved value is set by */
    char desc[96];              /* shortened if longer: only shown */
    float initial, minimum, maximum, step, value;
} rashader_param;

typedef struct rashader rashader;

/* Load the preset for this renderer. NULL on failure, with the reason in why. */
rashader *rashader_open(SDL_Renderer *ren, const char *preset_path, char *why, size_t why_n);
void rashader_close(rashader *s);
/* Run the preset on an XRGB8888 picture (w x h) into a texture of out_w x out_h, drawn with SDL_RenderTexture.
 * The shader's GPU work is submitted before the renderer's, so the picture is the same frame's (no added latency).
 * NULL if the frame failed (the reason is logged once); draw the plain picture then. */
SDL_Texture *rashader_frame(rashader *s, const uint32_t *xrgb, int w, int h, int out_w, int out_h);
/* The same for a picture already on the GPU (the compositor's wide texture): w x h of it is used. */
SDL_Texture *rashader_frame_gpu(rashader *s, SDL_Texture *picture, int w, int h, int out_w, int out_h);
/* A picture taller than this many lines is box-filtered down to it (width by its shape) before the preset sees it, so a
 * CRT preset draws its scanlines for that many lines, not for every line of a detailed picture. 0 = as it is. */
void rashader_set_virtual_lines(rashader *s, int lines);
int rashader_param_count(const rashader *s);
const rashader_param *rashader_param_at(const rashader *s, int i);
/* Set a parameter by index (clamped to its range); returns 1 if it changed. */
int rashader_set_param(rashader *s, int i, float value);
int rashader_set_param_named(rashader *s, const char *name, float value);
/* The last output as XRGB8888, read back from the GPU (waits for it): for screenshots. The buffer is the module's own,
 * valid until the next call; 0 when there is no output yet. */
int rashader_read(rashader *s, const uint32_t **px, int *w, int *h);
int rashader_pass_count(const rashader *s);
const char *rashader_preset(const rashader *s);
/* "librashader 0.12 (API 5)" or why it cannot load; does not need a renderer. */
int rashader_available(char *why, size_t why_n);

#endif
