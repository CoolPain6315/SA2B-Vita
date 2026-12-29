/* Host (macOS/Linux) clock for sa2v: monotonic microseconds. Not for the Vita build. */
#include "sa2v_rt.h"
#include <time.h>
static uint64_t now(void *ctx) {
    (void)ctx;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}
const sa2v_clock sa2v_clock_posix = {0, now};
