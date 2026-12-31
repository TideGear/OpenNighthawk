/* hostfiles.c - portable mode folders and runtime log names (see hostfiles.h). */
#include "hostfiles.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void hostfiles_portable_data(char *out, size_t cap, const char *base_dir)
{
    snprintf(out, cap, "%suserdata" HOST_SEP, base_dir ? base_dir : "");
}

void hostfiles_portable_pictures(char *out, size_t cap, const char *base_dir)
{
    snprintf(out, cap, "%sscreenshots", base_dir ? base_dir : "");
}

void hostlog_name(char *out, size_t cap, int year, int month, int day, int hour, int minute, int second)
{
    snprintf(out, cap, "f117a-%04d%02d%02d-%02d%02d%02d.log", year, month, day, hour, minute, second);
}

int hostlog_is_ours(const char *name)
{
    /* f117a-YYYYMMDD-HHMMSS.log, or the same with -N before .log when two start in one second */
    if (!name || strncmp(name, "f117a-", 6)) return 0;
    const char *p = name + 6;
    for (int i = 0; i < 15; i++) {
        if (i == 8) { if (p[i] != '-') return 0; }
        else if (p[i] < '0' || p[i] > '9') return 0;
    }
    p += 15;
    if (*p == '-') { ++p; if (*p < '0' || *p > '9') return 0; while (*p >= '0' && *p <= '9') ++p; }
    return !strcmp(p, ".log");
}

static const char *const *g_names;
static int by_name(const void *a, const void *b)
{
    return strcmp(g_names[*(const int *)a], g_names[*(const int *)b]);
}

int hostlog_old(const char *const *names, int n, int keep_after_new, int *old)
{
    int *ours = (int *)malloc(sizeof(int) * (size_t)(n > 0 ? n : 1)), count = 0;
    if (!ours) return 0;
    for (int i = 0; i < n; i++) if (hostlog_is_ours(names[i])) ours[count++] = i;
    g_names = names;
    qsort(ours, (size_t)count, sizeof(int), by_name);   /* the time in the name sorts oldest first */
    const int keep = keep_after_new > 1 ? keep_after_new - 1 : 0, drop = count > keep ? count - keep : 0;
    for (int i = 0; i < drop; i++) old[i] = ours[i];
    free(ours);
    return drop;
}
