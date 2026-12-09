/**
 * @file profiler.h
 * @brief CPU-cost calibration of the erasure codes on THIS machine.
 *
 * The adaptive controller needs encode/decode rates (bytes of data per
 * CPU-second per core).  sdr_profile_codes() measures them by repeatedly
 * encoding/decoding a k=32, m=8 submessage of the given chunk size with the
 * thread CPU clock.  Results are machine-specific and are always written
 * to the experiment logs together with the CPU model.
 */
#ifndef SDR_PROFILER_H
#define SDR_PROFILER_H

#include "../adaptive/cost_model.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t chunk_size, k, m;
    double xor_enc_Bps, xor_dec_Bps, mds_enc_Bps, mds_dec_Bps;
    double crc_Bps;           /**< CRC-32 throughput (integrity cost) */
    uint32_t iters;
} sdr_profile_t;

/** Measure; budget_ms bounds the time spent per measurement (~4 measurements). */
int  sdr_profile_codes(uint32_t chunk_size, double budget_ms, sdr_profile_t *out);
/** Copy rates into a cpu-params struct (cores and weight are left to the caller). */
void sdr_profile_to_cpu(const sdr_profile_t *p, sdr_cpu_params_t *cpu);

#ifdef __cplusplus
}
#endif
#endif /* SDR_PROFILER_H */
