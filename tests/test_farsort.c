/* test_farsort.c - farsort.h gives exactly the permutation the platform qsort gives, on many tie-heavy arrays (R101). */
#include "farsort.h"
#include <stdio.h>

int main(void)
{
    static farsort_rec a[4000], b[4000];
    unsigned failures = 0, arrays = 0;
    static const uint64_t ranges[] = { 1, 2, 5, 40, 300, 5000, 1ull << 20, 1ull << 31 };
    for (size_t n = 0; n <= 3000; n += n < 40 ? 1 : 37)
        for (size_t r = 0; r < sizeof ranges / sizeof ranges[0]; r++)
            for (uint64_t seed = 1; seed <= 6; seed++, arrays++)
                if (!farsort_check_one(n, ranges[r], seed * 0x2545F4914F6CDD1Dull + n * 7 + r, a, b)) {
                    if (failures++ < 5) fprintf(stderr, "farsort: n %zu range %llu seed %llu differs from qsort\n", n, (unsigned long long)ranges[r], (unsigned long long)seed);
                }
    if (!farsort_selfcheck()) { fprintf(stderr, "farsort: the start-up self-check fails\n"); failures++; }
    printf("farsort: %u arrays against qsort, %u differ\n", arrays, failures);
    return failures ? 1 : 0;
}
