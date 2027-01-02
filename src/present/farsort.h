/* farsort.h - the far scenery's pick order, exactly the order the platform qsort gives, in a fraction of the time (R101).
 *
 * The picks (about 23,000 a copy at Maximum distance) were sorted by qsort with a comparator call per comparison: 1.9 ms of the render copy,
 * on one thread. A faster sort that breaks ties differently moves a few pixels (the stable radix sort, F117_PICK_RADIX, does), so this one
 * is the Universal CRT's own algorithm (ucrt/stdlib/qsort.cpp: median of three, a three-way partition, an insertion sort up to 8
 * elements), line for line, on 16-byte {key, index} records with the comparator inlined. The algorithm looks only at the results of
 * comparisons, so on records that compare as the picks do it moves the equal ones the same way, and the permutation is the same.
 * farsort_selfcheck runs both on tie-heavy arrays before the first use on Windows; a Windows runtime whose qsort differs keeps its qsort.
 * Other systems (R163) always use this sort: their qsort orders ties in its own way, and the picture must be the one Windows draws. */
#ifndef F117R_FARSORT_H
#define F117R_FARSORT_H
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include "atom.h"

typedef struct { uint64_t key; uint32_t idx, row; } farsort_rec;      /* only key is compared; idx, and row where the picks still lie in several lists, say which one it is */

/* far_pick_cmp's order: the coarser level first, then the greater squared distance: descending by key = level << 32 | distance. */
static inline int farsort_cmp(const farsort_rec *a, const farsort_rec *b) { return a->key > b->key ? -1 : a->key < b->key ? 1 : 0; }
static int farsort_qcmp(const void *a, const void *b) { return farsort_cmp((const farsort_rec *)a, (const farsort_rec *)b); }

static inline void farsort_swap(farsort_rec *a, farsort_rec *b)
{
    if (a != b) { const farsort_rec t = *a; *a = *b; *b = t; }
}

static void farsort_short(farsort_rec *lo, farsort_rec *hi)
{
    while (hi > lo) {
        farsort_rec *max = lo;
        for (farsort_rec *p = lo + 1; p <= hi; p++)
            if (farsort_cmp(p, max) > 0) max = p;
        farsort_swap(max, hi);
        hi--;
    }
}

/* One step of the sort on lo..hi, more than 8 elements: *left is the last element of the lower part (lo..left) and *right the first of the upper one (right..hi). What
 * is left to sort lies in those two parts alone, and neither looks at the other: they can be sorted in any order, or by two threads at once. */
static inline void farsort_split(farsort_rec *lo, farsort_rec *hi, farsort_rec **left, farsort_rec **right)
{
        const size_t size = (size_t)(hi - lo) + 1;
        farsort_rec *mid = lo + size / 2;
        if (farsort_cmp(lo, mid) > 0) farsort_swap(lo, mid);
        if (farsort_cmp(lo, hi) > 0) farsort_swap(lo, hi);
        if (farsort_cmp(mid, hi) > 0) farsort_swap(mid, hi);
        farsort_rec *loguy = lo, *higuy = hi;
        for (;;) {
            if (mid > loguy) {
                do { loguy++; } while (loguy < mid && farsort_cmp(loguy, mid) <= 0);
            }
            if (mid <= loguy) {
                do { loguy++; } while (loguy <= hi && farsort_cmp(loguy, mid) <= 0);
            }
            do { higuy--; } while (higuy > mid && farsort_cmp(higuy, mid) > 0);
            if (higuy < loguy) break;
            farsort_swap(loguy, higuy);
            if (mid == higuy) mid = loguy;
        }
        higuy++;
        if (mid < higuy) {
            do { higuy--; } while (higuy > mid && farsort_cmp(higuy, mid) == 0);
        }
        if (mid >= higuy) {
            do { higuy--; } while (higuy > lo && farsort_cmp(higuy, mid) == 0);
        }
        *left = higuy; *right = loguy;
}

static void farsort_exact(farsort_rec *base, size_t num)
{
    farsort_rec *lostk[64], *histk[64];
    int stkptr = 0;
    if (num < 2) return;
    farsort_rec *lo = base, *hi = base + (num - 1);
recurse:;
    const size_t size = (size_t)(hi - lo) + 1;
    if (size <= 8) {
        farsort_short(lo, hi);
    } else {
        farsort_rec *higuy, *loguy;
        farsort_split(lo, hi, &higuy, &loguy);
        if (higuy - lo >= hi - loguy) {
            if (lo < higuy) { lostk[stkptr] = lo; histk[stkptr] = higuy; ++stkptr; }
            if (loguy < hi) { lo = loguy; goto recurse; }
        } else {
            if (loguy < hi) { lostk[stkptr] = loguy; histk[stkptr] = hi; ++stkptr; }
            if (lo < higuy) { hi = higuy; goto recurse; }
        }
    }
    --stkptr;
    if (stkptr >= 0) {
        lo = lostk[stkptr];
        hi = histk[stkptr];
        goto recurse;
    }
}

/* The same sort by several threads (R192): each takes a part that waits, splits it, leaves the smaller half for the others and goes on with the larger one, until it is
 * small. farsort_par_part runs on every thread of the pool, with the same job. The records end where farsort_exact puts them, since the two halves never touch each other. */
enum { FARSORT_ALONE = 1500, FARSORT_WAITING = 256 };
typedef struct { farsort_rec *lo[FARSORT_WAITING]; size_t n[FARSORT_WAITING]; int waiting; size_t left; atom_int lock; } farsort_job;      /* left: records not in their place yet */
static inline void farsort_lock(farsort_job *j) { while (atom_swap(&j->lock, 1)) atom_pause(); }
static inline void farsort_unlock(farsort_job *j) { atom_set(&j->lock, 0); }
static inline void farsort_par_start(farsort_job *j, farsort_rec *base, size_t num)
{
    j->lock = 0; j->left = num; j->waiting = num > 0;
    j->lo[0] = base; j->n[0] = num;
}
static inline void farsort_par_part(void *vj, int part)
{
    farsort_job *j = (farsort_job *)vj;
    size_t placed = 0;
    (void)part;
    for (;;) {
        farsort_rec *lo = NULL; size_t n = 0;
        farsort_lock(j);
        j->left -= placed; placed = 0;
        const int done = !j->left;
        if (j->waiting) { --j->waiting; lo = j->lo[j->waiting]; n = j->n[j->waiting]; }
        farsort_unlock(j);
        if (done) return;
        if (!lo) { atom_pause(); continue; }
        while (n > FARSORT_ALONE) {
            farsort_rec *a, *b, *hi = lo + (n - 1);
            farsort_split(lo, hi, &a, &b);
            const size_t low = (size_t)(a - lo) + 1, high = b <= hi ? (size_t)(hi - b) + 1 : 0;
            farsort_rec *other = low <= high ? lo : b; const size_t nother = low <= high ? low : high;
            placed += n - low - high;                                               /* those between the halves equal the one it was split at: they are in place */
            if (low <= high) { lo = b; n = high; } else n = low;
            int kept = !nother;
            if (!kept) {
                farsort_lock(j);
                if (j->waiting < FARSORT_WAITING) { j->lo[j->waiting] = other; j->n[j->waiting] = nother; j->waiting++; kept = 1; }
                farsort_unlock(j);
                if (!kept) { farsort_exact(other, nother); placed += nother; }
            }
        }
        farsort_exact(lo, n);
        placed += n;
    }
}

/* Both sorts on the same arrays; 1 when every permutation matches. Keys come from a small xorshift generator; `range` keys apart makes ties plentiful. */
static int farsort_check_one(size_t n, uint64_t range, uint64_t seed, farsort_rec *a, farsort_rec *b)
{
    uint64_t s = seed | 1;
    for (size_t i = 0; i < n; i++) {
        s ^= s << 13; s ^= s >> 7; s ^= s << 17;
        a[i].key = ((s >> 20) % range) | ((uint64_t)(1 + (s >> 8) % 4) << 32);
        a[i].idx = (uint32_t)i;
        b[i] = a[i];
    }
    farsort_exact(a, n);
    qsort(b, n, sizeof *b, farsort_qcmp);
    for (size_t i = 0; i < n; i++) if (a[i].idx != b[i].idx) return 0;
    return 1;
}

static int farsort_selfcheck(void)
{
    static const size_t sizes[] = { 2, 3, 9, 10, 17, 64, 255, 1000, 6000 };
    static const uint64_t ranges[] = { 1, 3, 40, 900, 100000, 1ull << 31 };
    farsort_rec *a = (farsort_rec *)malloc(6000 * sizeof *a), *b = (farsort_rec *)malloc(6000 * sizeof *b);
    int ok = a && b;
    for (size_t i = 0; ok && i < sizeof sizes / sizeof sizes[0]; i++)
        for (size_t j = 0; ok && j < sizeof ranges / sizeof ranges[0]; j++)
            ok = farsort_check_one(sizes[i], ranges[j], 0x9E3779B97F4A7C15ull * (i * 8 + j + 1), a, b);
    free(a); free(b);
    return ok;
}

/* Whether farsort_exact orders the picks: everywhere but on a Windows runtime whose own qsort differs from it. */
static inline int farsort_usable(void)
{
#ifdef _WIN32
    return farsort_selfcheck();
#else
    return 1;
#endif
}
#endif
