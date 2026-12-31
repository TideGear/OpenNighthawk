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

typedef struct { uint64_t key; uint32_t idx; } farsort_rec;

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
