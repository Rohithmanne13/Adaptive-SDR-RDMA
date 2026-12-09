/**
 * @file rng.h
 * @brief Deterministic, seedable pseudo-random number generator
 *        (xoshiro256** seeded through SplitMix64).
 *
 * Every experiment passes an explicit 64-bit seed so that all runs are
 * bit-for-bit reproducible on the same binary.  rand()/srand() are never used.
 */
#ifndef SDR_RNG_H
#define SDR_RNG_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { uint64_t s[4]; } sdr_rng_t;

/** Seed the generator (any 64-bit value, including 0, is valid). */
void     sdr_rng_seed(sdr_rng_t *r, uint64_t seed);
/** Next raw 64-bit output. */
uint64_t sdr_rng_next(sdr_rng_t *r);
/** Uniform double in [0, 1) with 53 bits of randomness. */
double   sdr_rng_uniform(sdr_rng_t *r);
/** Bernoulli(p): returns 1 with probability p (p clamped to [0,1]). */
int      sdr_rng_bernoulli(sdr_rng_t *r, double p);
/** Derive an independent child seed from (seed, stream) — for per-run streams. */
uint64_t sdr_rng_derive(uint64_t seed, uint64_t stream);

#ifdef __cplusplus
}
#endif
#endif /* SDR_RNG_H */
