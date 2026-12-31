/* sdlsync.c - see sdlsync.h. */
#include "sdlsync.h"
#include "hostsync.h"

#include <SDL3/SDL.h>
#include <stdlib.h>

static uint64_t ticks_ns(void) { return SDL_GetTicksNS(); }
static int cores(void) { return SDL_GetNumLogicalCPUCores(); }
static void nap(void) { SDL_Delay(1); }

static void *mutex_new(void) { return SDL_CreateMutex(); }
static void lock(void *m) { SDL_LockMutex((SDL_Mutex *)m); }
static int try_lock(void *m) { return SDL_TryLockMutex((SDL_Mutex *)m); }
static void unlock(void *m) { SDL_UnlockMutex((SDL_Mutex *)m); }

static void *cond_new(void) { return SDL_CreateCondition(); }
static void cond_wait(void *c, void *m, int ms) { SDL_WaitConditionTimeout((SDL_Condition *)c, (SDL_Mutex *)m, ms); }
static void broadcast(void *c) { SDL_BroadcastCondition((SDL_Condition *)c); }

static void *rw_new(void) { return SDL_CreateRWLock(); }
static void rw_read(void *l) { SDL_LockRWLockForReading((SDL_RWLock *)l); }
static void rw_write(void *l) { SDL_LockRWLockForWriting((SDL_RWLock *)l); }
static void rw_unlock(void *l) { SDL_UnlockRWLock((SDL_RWLock *)l); }

static void *sem_new(void) { return SDL_CreateSemaphore(0); }
static void sem_post(void *s) { SDL_SignalSemaphore((SDL_Semaphore *)s); }
static void sem_wait_for(void *s) { SDL_WaitSemaphore((SDL_Semaphore *)s); }

/* SDL's thread function has SDL's own calling convention, the library's an ordinary one: a few bytes carry the call across. */
typedef struct { int (*fn)(void *); void *arg; } boot;
static int SDLCALL enter(void *p)
{
    const boot b = *(boot *)p;
    free(p);
    return b.fn(b.arg);
}
static void *spawn(int (*fn)(void *), void *arg, const char *name, size_t stack)
{
    boot *b = (boot *)malloc(sizeof *b);
    if (!b) return NULL;
    b->fn = fn; b->arg = arg;
    const SDL_PropertiesID p = SDL_CreateProperties();
    SDL_SetPointerProperty(p, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, (void *)enter);
    SDL_SetStringProperty(p, SDL_PROP_THREAD_CREATE_NAME_STRING, name);
    SDL_SetPointerProperty(p, SDL_PROP_THREAD_CREATE_USERDATA_POINTER, b);
    if (stack) SDL_SetNumberProperty(p, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, (Sint64)stack);
    SDL_Thread *t = SDL_CreateThreadWithProperties(p);
    SDL_DestroyProperties(p);
    if (!t) free(b);
    return t;
}
static void join(void *t) { SDL_WaitThread((SDL_Thread *)t, NULL); }

int sdlsync_install(void)
{
    static const hostsync_ops ops = {
        ticks_ns, cores, nap, mutex_new, lock, try_lock, unlock, cond_new, cond_wait, broadcast,
        rw_new, rw_read, rw_write, rw_unlock, sem_new, sem_post, sem_wait_for, spawn, join
    };
    return hostsync_set(&ops);
}
