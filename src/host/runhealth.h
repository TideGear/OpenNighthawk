/* runhealth.h - what a player's log needs to tell a sound or speed problem apart (issue #4): how often the sound queue ran dry, how
 * much game time was dropped because the machine fell behind the wall clock, how many pictures were late, and the longest wait for
 * one. Counted every loop pass, written as one line per window that had trouble (at most one every RUNHEALTH_WINDOW_NS), and summed at
 * exit. Pure counting, no I/O: main.c prints the lines. */
#ifndef F117R_RUNHEALTH_H
#define F117R_RUNHEALTH_H
#include <stdint.h>
#include <stdio.h>

#define RUNHEALTH_WINDOW_NS 5000000000ull

typedef struct {
    uint64_t start_ns;                 /* this window's start; 0 before the first pass */
    unsigned dry, late;                /* the window's sound queue ran-dry passes and late pictures */
    double behind_ms, wait_ms;         /* game time dropped, the slowest picture, release to done */
    unsigned dry_all, late_all, windows_bad;
    double behind_all_ms, wait_all_ms;
} runhealth;

static inline void runhealth_dry(runhealth *h) { h->dry++; h->dry_all++; }
static inline void runhealth_late(runhealth *h) { h->late++; h->late_all++; }
static inline void runhealth_behind(runhealth *h, double ms) { if (ms > 0) { h->behind_ms += ms; h->behind_all_ms += ms; } }
static inline void runhealth_wait(runhealth *h, double ms)
{
    if (ms > h->wait_ms) h->wait_ms = ms;
    if (ms > h->wait_all_ms) h->wait_all_ms = ms;
}

/* At the end of a pass. Returns 1 and fills line when a window has closed with trouble in it: the sound ran dry, or more than 50 ms of
 * game time was dropped. A late picture alone is not trouble (the game kept real time without it); it is reported beside the rest. */
static inline int runhealth_tick(runhealth *h, uint64_t now_ns, uint64_t game_clock, uint64_t ips, char *line, size_t size)
{
    if (!h->start_ns) { h->start_ns = now_ns; return 0; }
    if (now_ns - h->start_ns < RUNHEALTH_WINDOW_NS) return 0;
    const int bad = h->dry > 0 || h->behind_ms > 50.0;
    if (bad) {
        h->windows_bad++;
        snprintf(line, size, "[health] game second %.1f, last %.1f s: sound ran dry %u times; game fell behind real time by %.0f ms; "
                 "%u pictures late; slowest picture %.1f ms",
                 ips ? (double)game_clock / (double)ips : 0.0, (double)(now_ns - h->start_ns) / 1e9, h->dry, h->behind_ms, h->late, h->wait_ms);
    }
    h->start_ns = now_ns; h->dry = h->late = 0; h->behind_ms = h->wait_ms = 0;
    return bad;
}

static inline void runhealth_summary(const runhealth *h, double run_s, char *line, size_t size)
{
    snprintf(line, size, "[health] at exit, %.0f s: sound ran dry %u times; game fell behind real time by %.0f ms in all; %u pictures late; "
             "slowest picture %.1f ms; %u five-second windows had trouble",
             run_s, h->dry_all, h->behind_all_ms, h->late_all, h->wait_all_ms, h->windows_bad);
}
#endif
