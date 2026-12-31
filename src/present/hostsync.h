/* hostsync.h - the one set of threads, locks, semaphores and clock the presentation library uses, on every system (docs/porting.md, step 1).
 * The library needs no SDL: the game hands it these calls at the start (src/host/sdlsync.c). A program that does not (the runner without a window,
 * the tests, the tools) runs everything on its own thread, so nothing needs a lock there and no helper is started. */
#ifndef F117R_HOSTSYNC_H
#define F117R_HOSTSYNC_H

#include "atom.h"

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint64_t (*ticks_ns)(void);
    int   (*cores)(void);                 /* logical processors */
    void  (*nap)(void);                   /* gives up the processor for a moment */
    void *(*mutex_new)(void);
    void  (*lock)(void *mutex);
    int   (*try_lock)(void *mutex);       /* 1: taken */
    void  (*unlock)(void *mutex);
    void *(*cond_new)(void);
    void  (*wait)(void *cond, void *mutex, int ms);
    void  (*broadcast)(void *cond);
    void *(*rw_new)(void);                /* many readers or one writer */
    void  (*rw_read)(void *rw);
    void  (*rw_write)(void *rw);
    void  (*rw_unlock)(void *rw);
    void *(*sem_new)(void);               /* starts at 0 */
    void  (*sem_post)(void *sem);
    void  (*sem_wait)(void *sem);
    void *(*spawn)(int (*fn)(void *), void *arg, const char *name, size_t stack);      /* stack 0: the system's own size */
    void  (*join)(void *thread);
} hostsync_ops;

/* Once, on the main thread, before any other thread runs. 0 when a lock could not be made (the library then stays on one thread). */
int hostsync_set(const hostsync_ops *ops);

extern const hostsync_ops *g_hostsync;    /* NULL: one thread */
extern void *g_sync_world;                /* rw: the list of scenery objects (rerun.c) */
extern void *g_sync_record;               /* mutex: the scene recorder's helpers (remaster_live.c) */

double hostsync_ms(void);                 /* milliseconds from an arbitrary start */

static inline void hostsync_read(void *rw)       { if (g_hostsync) g_hostsync->rw_read(rw); }
static inline void hostsync_write(void *rw)      { if (g_hostsync) g_hostsync->rw_write(rw); }
static inline void hostsync_rw_unlock(void *rw)  { if (g_hostsync) g_hostsync->rw_unlock(rw); }
#endif
