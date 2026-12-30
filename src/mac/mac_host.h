/* mac_host.h - a room for the Macintosh release's own code (R144, 29 Dec 2026).
 *
 * The memory, the loader and the system calls that the flight pictures of the Macintosh program need, around the interpreter
 * of m68k.h. The program, its art and its world data come from the player's own copy at run time; nothing of them is in this
 * project. A system call that is not here stops the run with its number: nothing is guessed.
 *
 * Its global data is reached the way the program does it: an offset below A5, written here as the program's own 32-bit
 * absolute address before relocation (FFFFC9F6h is the cockpit's picture record). */
#ifndef F117_MAC_HOST_H
#define F117_MAC_HOST_H

#include "m68k.h"

#include <stddef.h>

enum { MAC_FILES = 3, MAC_SCREEN_W = 640, MAC_SCREEN_H = 480 };

typedef struct { int32_t top, left, bottom, right; } mac_box;
struct mac_region { uint32_t at, end; mac_box b; int32_t next; int plain; uint8_t on[4096]; };

typedef struct mac_host mac_host;
struct mac_host {
    m68k cpu;
    uint32_t heap_free;                         /* first free block, 0 = none */
    uint32_t port, screen_port, screen_pixmap;  /* the current port; the screen's window */
    uint16_t environment;                       /* of the floating point: how to round */
    uint32_t ticks, tick_step;                  /* what TickCount answers, and how far each question moves it: 1 while the program sets
                                                   itself up, which waits for the clock in places, 0 while it draws */
    uint8_t screen_palette[256][3];             /* what the program last put on the screen's colours */
    struct mac_res { char kind[4]; int16_t id; uint32_t at, size, handle; int file; } *res;
    int res_count;
    uint8_t *file[MAC_FILES];
    uint32_t file_size[MAC_FILES];
    uint32_t globals;                           /* size of the global data below A5 */
    struct mac_region mask;                     /* CopyBits's working room */
    uint32_t calls;                             /* system calls so far */
    void (*hook)(mac_host *h, unsigned op);     /* for the calls A0F0h to A0FFh, which the system does not have: the caller's own */
    void *user;
};

/* Resource forks of the program, its art and its worlds (the forks alone: mac_fork below). NULL and `error` on failure. */
mac_host *mac_host_open(const uint8_t *const fork[MAC_FILES], const size_t size[MAC_FILES], char *error, size_t room);
void mac_host_close(mac_host *h);

/* The resource fork inside an AppleDouble or AppleSingle file, or the data itself when it is a bare fork. NULL when it is neither. */
const uint8_t *mac_fork(const uint8_t *data, size_t size, size_t *fork_size);

/* Calls a routine of the program: its CODE segment, its offset, and its arguments as they lie on the stack. 1 = it returned. */
int mac_call(mac_host *h, int segment, uint32_t offset, const void *args, int bytes);

void mac_handle_free(mac_host *h, uint32_t handle);     /* gives back a handle and its block */
uint32_t mac_code(int segment, uint32_t offset);    /* the address of an instruction */
uint32_t mac_at(uint32_t global);               /* the address of a global written as FFFFxxxxh */
uint32_t mac_g16(mac_host *h, uint32_t global);
uint32_t mac_g32(mac_host *h, uint32_t global);
void mac_p8(mac_host *h, uint32_t global, uint32_t v);
void mac_p16(mac_host *h, uint32_t global, uint32_t v);
void mac_p32(mac_host *h, uint32_t global, uint32_t v);

/* The pixels of a GWorld (8 bits each) or of the screen's window. NULL when it is none. */
const uint8_t *mac_pixels(mac_host *h, uint32_t port, int *w, int *hgt, int *row);
uint8_t *mac_pixmap(mac_host *h, uint32_t handle, int *w, int *hgt, int *row);      /* the same, from a pixmap's handle */

#endif
