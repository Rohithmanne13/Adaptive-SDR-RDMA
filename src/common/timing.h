/**
 * @file timing.h
 * @brief Wall-clock and per-thread CPU-time measurement.
 *
 * Two clocks are used deliberately and never mixed:
 *  - sdr_wall_ns():  CLOCK_MONOTONIC — real elapsed time on this machine.
 *  - sdr_cpu_ns():   CLOCK_THREAD_CPUTIME_ID — CPU time consumed by the
 *                    calling thread (used for encode/decode/bitmap costs).
 * Network time in the simulator is *virtual* (modelled) time and is kept in
 * separate fields; see simulator/netsim.h.
 */
#ifndef SDR_TIMING_H
#define SDR_TIMING_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

uint64_t sdr_wall_ns(void);
uint64_t sdr_cpu_ns(void);

#ifdef __cplusplus
}
#endif
#endif /* SDR_TIMING_H */
