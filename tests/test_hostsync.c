/* The presentation library's threads, locks and clock as the game hands them over (hostsync.h, sdlsync.c). */
#include "hostsync.h"
#include "sdlsync.h"
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)
enum { THREADS = 8, ROUNDS = 20000 };
static void *mx, *rw, *go, *done;
static long under_mutex, a, b;
static atom_int claimed, torn, readers, most_readers;
static unsigned char taken[THREADS * ROUNDS];

static int work(void *u)
{
    const int writer = *(const int *)u == 0;
    g_hostsync->sem_wait(go);
    for (int i = 0; i < ROUNDS; i++) {
        const int k = (int)atom_next(&claimed) - 1;                  /* every number to one thread only */
        taken[k]++;
        g_hostsync->lock(mx); under_mutex++; g_hostsync->unlock(mx);
        if (writer) { hostsync_write(rw); a++; b++; hostsync_rw_unlock(rw); }
        else {                                                         /* a reader never sees half of a writer's change */
            hostsync_read(rw);
            if (a != b) atom_set(&torn, 1);
            hostsync_rw_unlock(rw);
        }
    }
    g_hostsync->sem_post(done);
    return 7;
}
/* Two readers hold the lock at the same time: each waits in it for the other. */
static int reader(void *u)
{
    (void)u;
    hostsync_read(rw);
    atom_next(&readers);
    const double t0 = hostsync_ms();
    while (atom_get(&readers) < 2 && hostsync_ms() - t0 < 5000.0) g_hostsync->nap();
    if (atom_get(&readers) == 2) atom_set(&most_readers, 2);
    hostsync_rw_unlock(rw);
    return 0;
}
static int deep(void *u)                                               /* the stack a thread is given is really there */
{
    volatile char room[6 << 20];
    for (size_t i = sizeof room; i > 0; i -= 4096) room[i - 1] = 1;
    *(int *)u = room[4095];
    return 0;
}
static int hold(void *u) { (void)u; if (g_hostsync->try_lock(g_sync_record)) { atom_set(&torn, 2); g_hostsync->unlock(g_sync_record); } return 0; }

int main(void)
{
    /* without the host's calls: no lock, no thread, a clock all the same */
    CHECK(!g_hostsync);
    hostsync_read(NULL); hostsync_write(NULL); hostsync_rw_unlock(NULL);
    CHECK(hostsync_ms() > 0.0);
    CHECK(sdlsync_install() && g_hostsync && g_sync_world && g_sync_record);
    void *const world = g_sync_world;
    CHECK(sdlsync_install() && g_sync_world == world);               /* a second time changes nothing */

    mx = g_hostsync->mutex_new(); rw = g_hostsync->rw_new(); go = g_hostsync->sem_new(); done = g_hostsync->sem_new();
    CHECK(mx && rw && go && done);
    void *th[THREADS]; int id[THREADS];
    for (int i = 0; i < THREADS; i++) { id[i] = i; CHECK((th[i] = g_hostsync->spawn(work, &id[i], "test", 0)) != NULL); }
    for (int i = 0; i < THREADS; i++) g_hostsync->sem_post(go);
    for (int i = 0; i < THREADS; i++) g_hostsync->sem_wait(done);
    for (int i = 0; i < THREADS; i++) g_hostsync->join(th[i]);
    CHECK(under_mutex == (long)THREADS * ROUNDS && a == ROUNDS && b == ROUNDS && !atom_get(&torn));
    CHECK(atom_get(&claimed) == THREADS * ROUNDS);
    for (int i = 0; i < THREADS * ROUNDS; i++) CHECK(taken[i] == 1);

    void *r1 = g_hostsync->spawn(reader, NULL, "reader", 0), *r2 = g_hostsync->spawn(reader, NULL, "reader", 0);
    CHECK(r1 && r2);
    g_hostsync->join(r1); g_hostsync->join(r2);
    CHECK(atom_get(&most_readers) == 2);

    CHECK(g_hostsync->try_lock(g_sync_record));                       /* taken: another thread does not get it */
    void *h = g_hostsync->spawn(hold, NULL, "try", 0); CHECK(h); g_hostsync->join(h);
    g_hostsync->unlock(g_sync_record);
    CHECK(!atom_get(&torn));

    int got = 0;
    void *d = g_hostsync->spawn(deep, &got, "deep", (size_t)8 << 20); CHECK(d); g_hostsync->join(d);
    CHECK(got == 1);

    void *cv = g_hostsync->cond_new(); CHECK(cv);
    const double t0 = hostsync_ms();
    g_hostsync->lock(mx); g_hostsync->wait(cv, mx, 50); g_hostsync->unlock(mx);
    const double waited = hostsync_ms() - t0;
    CHECK(waited >= 30.0 && waited < 5000.0);                         /* a real clock: processor time would stand still while waiting */
    CHECK(g_hostsync->cores() >= 1);
    puts("threads, locks and clock: ok");
    return 0;
}
