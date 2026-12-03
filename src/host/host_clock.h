/* Keep host stalls from becoming permanent emulated-clock acceleration. */
#ifndef F117R_HOST_CLOCK_H
#define F117R_HOST_CLOCK_H
#include <stdint.h>

static inline uint64_t host_clock_target(uint64_t elapsed_ns, uint64_t ips,
                                         uint64_t current, uint64_t *discarded)
{
    uint64_t wall = (uint64_t)((double)elapsed_ns * (double)ips / 1e9);
    uint64_t target = wall > *discarded ? wall - *discarded : 0;
    uint64_t limit = current + ips / 10;
    if (target > limit) {
        *discarded += target - limit;
        target = limit;
    }
    return target;
}

/* The sound's playback speed. low_ms is the least audio left in the queue just before a refill over the last moment. A stall
 * uses the queue up and nothing the machine makes ever fills it again (it makes exactly real time), so each later slow picture
 * would leave a gap: play a little slow until there is a cushion, a little fast when the queue has grown late. */
static inline float host_audio_speed(int low_ms, float speed)
{
    if (low_ms < 5) return 0.99f;                    /* 10 ms gained a second */
    if (low_ms < 25) return speed < 1.0f ? speed : 0.995f;
    if (low_ms > 120) return 1.005f;
    if (speed < 1.0f) return low_ms < 45 ? speed : 1.0f;      /* keep going until the cushion is whole */
    return low_ms > 70 ? speed : 1.0f;
}
#endif
