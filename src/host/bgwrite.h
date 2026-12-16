/* bgwrite.h - text lines written to files on a thread of their own (R101).
 *
 * A write to a disk is normally finished in microseconds, but on a hard disk busy with something else it can take tens or hundreds of
 * milliseconds, and the thread that asked waits. The loop that runs the machine and shows the pictures must not be that thread: the
 * input recording is written at every key press and mouse move. The lines of all files go out in the order they were given, and each
 * batch is flushed, so a session killed mid-flight still keeps its log up to its last moments. */
#ifndef BGWRITE_H
#define BGWRITE_H
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>

#define BGW_LINES 4096                    /* a full queue makes the caller wait: nothing is ever dropped */
#define BGW_TEXT  352
typedef struct {
    SDL_Thread *thread;
    SDL_Mutex *lock;                      /* guards the fields below */
    SDL_Condition *more, *room;           /* a line came in (or quit); lines were written */
    unsigned head, tail;                  /* lines written and lines given, counted from the start */
    int quit;
    struct { FILE *f; unsigned n; char text[BGW_TEXT]; } line[BGW_LINES];
} bgwrite;

static int SDLCALL bgwrite_main(void *u)
{
    bgwrite *b = (bgwrite *)u;
    SDL_LockMutex(b->lock);
    for (;;) {
        while (b->head == b->tail && !b->quit) SDL_WaitCondition(b->more, b->lock);
        if (b->head == b->tail) break;
        const unsigned from = b->head, to = b->tail;
        SDL_UnlockMutex(b->lock);         /* the lines from..to-1 are this thread's until head moves */
        for (unsigned i = from; i != to; i++) {
            FILE *f = b->line[i % BGW_LINES].f;
            fwrite(b->line[i % BGW_LINES].text, 1, b->line[i % BGW_LINES].n, f);
            if (i + 1 == to || b->line[(i + 1) % BGW_LINES].f != f) fflush(f);
        }
        SDL_LockMutex(b->lock);
        b->head = to;
        SDL_BroadcastCondition(b->room);
    }
    SDL_UnlockMutex(b->lock);
    return 0;
}
/* Without the thread (it could not be made) bgwrite_line writes at once, as before. */
static int bgwrite_start(bgwrite *b)
{
    b->lock = SDL_CreateMutex(); b->more = SDL_CreateCondition(); b->room = SDL_CreateCondition();
    if (b->lock && b->more && b->room) b->thread = SDL_CreateThread(bgwrite_main, "log-writer", b);
    return b->thread != NULL;
}
static void bgwrite_line(bgwrite *b, FILE *f, const char *text)
{
    size_t n = strlen(text);
    if (!f || !n) return;
    if (b->lock) SDL_LockMutex(b->lock);
    if (!b->thread || b->quit) { fwrite(text, 1, n, f); fflush(f); if (b->lock) SDL_UnlockMutex(b->lock); return; }
    while (n) {                           /* longer than one entry: several in a row, under the one lock unless the queue is full */
        const size_t k = n < BGW_TEXT ? n : BGW_TEXT;
        while (b->tail - b->head == BGW_LINES) { SDL_SignalCondition(b->more); SDL_WaitCondition(b->room, b->lock); }
        b->line[b->tail % BGW_LINES].f = f;
        b->line[b->tail % BGW_LINES].n = (unsigned)k;
        memcpy(b->line[b->tail % BGW_LINES].text, text, k);
        b->tail++; text += k; n -= k;
    }
    SDL_SignalCondition(b->more);
    SDL_UnlockMutex(b->lock);
}
/* Wait up to `ms` for every line given so far to be on its way to the disk (the crash handler); 1 = done. */
static int bgwrite_drain(bgwrite *b, unsigned ms)
{
    if (!b->thread) return 1;
    const Uint64 until = SDL_GetTicks() + ms;
    for (;;) {
        if (SDL_TryLockMutex(b->lock)) {  /* (the crashed thread may hold it) */
            const int empty = b->head == b->tail;
            SDL_UnlockMutex(b->lock);
            if (empty) return 1;
        }
        if (SDL_GetTicks() >= until) return 0;
        SDL_Delay(1);
    }
}
/* Write what is left and end the thread; before the files are closed. Lines given afterwards (another thread may still give some) are written
 * at once, so the lock stays. */
static void bgwrite_stop(bgwrite *b)
{
    if (b->thread) {
        SDL_LockMutex(b->lock); b->quit = 1; SDL_SignalCondition(b->more); SDL_UnlockMutex(b->lock);
        SDL_WaitThread(b->thread, NULL); b->thread = NULL;
    }
}
#endif
