/**
 * @file timing.c
 * @brief POSIX clock_gettime() based timers.
 */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "timing.h"
#include <time.h>

static uint64_t ts_ns(clockid_t id)
{
    struct timespec ts;
    if (clock_gettime(id, &ts) != 0) return 0;
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

uint64_t sdr_wall_ns(void) { return ts_ns(CLOCK_MONOTONIC); }

uint64_t sdr_cpu_ns(void)
{
#ifdef CLOCK_THREAD_CPUTIME_ID
    return ts_ns(CLOCK_THREAD_CPUTIME_ID);
#else
    return ts_ns(CLOCK_PROCESS_CPUTIME_ID);
#endif
}
