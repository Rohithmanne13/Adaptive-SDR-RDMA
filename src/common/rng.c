/**
 * @file rng.c
 * @brief xoshiro256** (Blackman & Vigna, public domain reference algorithm)
 *        with SplitMix64 seeding.
 */
#include "rng.h"

static uint64_t splitmix64(uint64_t *x)
{
    uint64_t z = (*x += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

static inline uint64_t rotl(uint64_t x, int k) { return (x << k) | (x >> (64 - k)); }

void sdr_rng_seed(sdr_rng_t *r, uint64_t seed)
{
    uint64_t x = seed;
    for (int i = 0; i < 4; i++) r->s[i] = splitmix64(&x);
}

uint64_t sdr_rng_next(sdr_rng_t *r)
{
    uint64_t *s = r->s;
    const uint64_t result = rotl(s[1] * 5, 7) * 9;
    const uint64_t t = s[1] << 17;
    s[2] ^= s[0]; s[3] ^= s[1]; s[1] ^= s[2]; s[0] ^= s[3];
    s[2] ^= t;
    s[3] = rotl(s[3], 45);
    return result;
}

double sdr_rng_uniform(sdr_rng_t *r)
{
    return (double)(sdr_rng_next(r) >> 11) * (1.0 / 9007199254740992.0);
}

int sdr_rng_bernoulli(sdr_rng_t *r, double p)
{
    if (p <= 0.0) return 0;
    if (p >= 1.0) return 1;
    return sdr_rng_uniform(r) < p;
}

uint64_t sdr_rng_derive(uint64_t seed, uint64_t stream)
{
    uint64_t x = seed ^ (stream * 0xD1B54A32D192ED03ull);
    (void)splitmix64(&x);
    return splitmix64(&x);
}
