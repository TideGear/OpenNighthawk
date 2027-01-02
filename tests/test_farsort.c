/* test_farsort.c - farsort.h gives exactly the permutation Windows' qsort gives, on many tie-heavy arrays (R101). On Windows each is
 * compared with qsort itself; every system must also reach the same sum over all the permutations (R163). */
#include "farsort.h"
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
static DWORD WINAPI sorter(void *j) { farsort_par_part(j, 1); return 0; }
#endif

#define ORDER_SUM 0x55eca600ec89a891ull       /* taken on Windows, where every array also matched qsort */

int main(void)
{
    static farsort_rec a[4000], b[4000];
    unsigned failures = 0, arrays = 0;
    uint64_t sum = 0xCBF29CE484222325ull;
    static const uint64_t ranges[] = { 1, 2, 5, 40, 300, 5000, 1ull << 20, 1ull << 31 };
    for (size_t n = 0; n <= 3000; n += n < 40 ? 1 : 37)
        for (size_t r = 0; r < sizeof ranges / sizeof ranges[0]; r++)
            for (uint64_t seed = 1; seed <= 6; seed++, arrays++) {
                const int same = farsort_check_one(n, ranges[r], seed * 0x2545F4914F6CDD1Dull + n * 7 + r, a, b);
                for (size_t i = 0; i < n; i++) sum = (sum ^ a[i].idx) * 0x100000001B3ull;
#ifdef _WIN32
                if (!same) {
                    if (failures++ < 5) fprintf(stderr, "farsort: n %zu range %llu seed %llu differs from qsort\n", n, (unsigned long long)ranges[r], (unsigned long long)seed);
                }
#else
                (void)same;
#endif
            }
    {   /* the sort by several threads (R192): the same records in the same places; on Windows by four threads at once, elsewhere the parts in another order on one */
        enum { N = 60000 };
        static farsort_rec c[N], d[N];
        static farsort_job job;
        static const size_t sizes[] = { 0, 1, 2, 1500, 1501, 4096, 20000, N };
        for (size_t n = 0; n < sizeof sizes / sizeof sizes[0]; n++)
            for (size_t r = 0; r < sizeof ranges / sizeof ranges[0]; r++) {
                uint64_t x = 0x9E3779B97F4A7C15ull * (n * 8 + r + 1);
                for (size_t i = 0; i < sizes[n]; i++) {
                    x ^= x << 13; x ^= x >> 7; x ^= x << 17;
                    c[i].key = ((x >> 20) % ranges[r]) | ((uint64_t)(1 + (x >> 8) % 4) << 32); c[i].idx = (uint32_t)i;
                }
                memcpy(d, c, sizeof c);
                farsort_exact(c, sizes[n]);
                farsort_par_start(&job, d, sizes[n]);
#ifdef _WIN32
                HANDLE h[3];
                for (int k = 0; k < 3; k++) h[k] = CreateThread(NULL, 0, sorter, &job, 0, NULL);
#endif
                farsort_par_part(&job, 0);
#ifdef _WIN32
                for (int k = 0; k < 3; k++) { WaitForSingleObject(h[k], INFINITE); CloseHandle(h[k]); }
#endif
                arrays++;
                for (size_t i = 0; i < sizes[n]; i++) if (c[i].idx != d[i].idx || c[i].key != d[i].key) { failures++; fprintf(stderr, "farsort: %zu records, range %llu: several threads give another order\n", sizes[n], (unsigned long long)ranges[r]); break; }
            }
    }
    if (!farsort_usable()) { fprintf(stderr, "farsort: the start-up self-check fails\n"); failures++; }
    if (sum != ORDER_SUM) { fprintf(stderr, "farsort: the orders sum to %016llx, not %016llx\n", (unsigned long long)sum, (unsigned long long)ORDER_SUM); failures++; }
    printf("farsort: %u arrays, %u differ\n", arrays, failures);
    return failures ? 1 : 0;
}
