/* hostsync.c - see hostsync.h. */
#include "hostsync.h"

#include <time.h>

const hostsync_ops *g_hostsync;
void *g_sync_world, *g_sync_record;

int hostsync_set(const hostsync_ops *ops)
{
    if (g_hostsync) return 1;
    void *const world = ops->rw_new(), *const record = ops->mutex_new();
    if (!world || !record) return 0;
    g_sync_world = world; g_sync_record = record;
    g_hostsync = ops;
    return 1;
}

double hostsync_ms(void)
{
    if (g_hostsync) return (double)g_hostsync->ticks_ns() / 1e6;
#ifdef TIME_UTC
    struct timespec t;
    if (timespec_get(&t, TIME_UTC) == TIME_UTC) return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
#endif
    return (double)clock() * 1000.0 / CLOCKS_PER_SEC;
}
