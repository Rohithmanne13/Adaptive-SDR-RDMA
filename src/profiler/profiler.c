/**
 * @file profiler.c
 * @brief Encode/decode/CRC throughput measurement.
 */
#include "profiler.h"
#include "../common/crc32.h"
#include "../common/rng.h"
#include "../common/timing.h"
#include <stdlib.h>
#include <string.h>

static volatile uint32_t g_sink;

typedef struct {
    uint32_t k, m, cs;
    uint8_t *data, *par, *work;
    uint8_t *dp[SDR_MAX_EC_K], *pp[SDR_MAX_EC_M];
    bool pres[SDR_MAX_EC_K], ppres[SDR_MAX_EC_M];
} bench_t;

static double measure(bench_t *b, int what, double budget_ms, uint32_t *iters)
{
    uint64_t budget = (uint64_t)(budget_ms * 1e6);
    uint64_t c0 = sdr_cpu_ns(), el = 0;
    uint32_t it = 0;
    uint64_t bytes = (uint64_t)b->k * b->cs;
    do {
        switch (what) {
        case 0: sdr_xor_encode(b->k, b->m, b->cs, (const uint8_t *const *)b->dp, b->pp); break;
        case 1: sdr_rs_encode(b->k, b->m, b->cs, (const uint8_t *const *)b->dp, b->pp); break;
        case 2: { /* XOR decode: one loss per modulo group */
            for (uint32_t i = 0; i < b->k; i++) b->pres[i] = (i >= b->m);
            for (uint32_t j = 0; j < b->m; j++) b->ppres[j] = true;
            uint32_t nr;
            sdr_xor_decode(b->k, b->m, b->cs, b->dp, b->pres, (const uint8_t *const *)b->pp, b->ppres, NULL, &nr);
            break; }
        case 3: { /* MDS decode: m losses */
            for (uint32_t i = 0; i < b->k; i++) b->pres[i] = (i >= b->m);
            for (uint32_t j = 0; j < b->m; j++) b->ppres[j] = true;
            uint32_t nr;
            sdr_rs_decode(b->k, b->m, b->cs, b->dp, b->pres, (const uint8_t *const *)b->pp, b->ppres, NULL, &nr);
            break; }
        case 4: g_sink ^= sdr_crc32(b->data, bytes); break;
        }
        it++;
        el = sdr_cpu_ns() - c0;
    } while (el < budget || it < 3);
    if (iters) *iters = it;
    return el > 0 ? (double)bytes * it / ((double)el * 1e-9) : 0.0;
}

int sdr_profile_codes(uint32_t chunk_size, double budget_ms, sdr_profile_t *out)
{
    if (!out || chunk_size == 0) return SDR_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    bench_t b; memset(&b, 0, sizeof(b));
    b.k = 32; b.m = 8; b.cs = chunk_size;
    b.data = (uint8_t *)malloc((size_t)b.k * chunk_size);
    b.par  = (uint8_t *)malloc((size_t)b.m * chunk_size);
    if (!b.data || !b.par) { free(b.data); free(b.par); return SDR_ERR_NOMEM; }
    sdr_rng_t r; sdr_rng_seed(&r, 42);
    for (size_t i = 0; i < (size_t)b.k * chunk_size; i++) b.data[i] = (uint8_t)sdr_rng_next(&r);
    for (uint32_t i = 0; i < b.k; i++) b.dp[i] = b.data + (size_t)i * chunk_size;
    for (uint32_t j = 0; j < b.m; j++) b.pp[j] = b.par + (size_t)j * chunk_size;

    out->chunk_size = chunk_size; out->k = b.k; out->m = b.m;
    out->xor_enc_Bps = measure(&b, 0, budget_ms, &out->iters);
    out->xor_dec_Bps = measure(&b, 2, budget_ms, NULL);
    out->mds_enc_Bps = measure(&b, 1, budget_ms, NULL);
    /* restore MDS parity for the MDS decode benchmark */
    out->mds_dec_Bps = measure(&b, 3, budget_ms, NULL);
    out->crc_Bps     = measure(&b, 4, budget_ms, NULL);
    free(b.data); free(b.par);
    return SDR_OK;
}

void sdr_profile_to_cpu(const sdr_profile_t *p, sdr_cpu_params_t *cpu)
{
    cpu->xor_enc_Bps = p->xor_enc_Bps; cpu->xor_dec_Bps = p->xor_dec_Bps;
    cpu->mds_enc_Bps = p->mds_enc_Bps; cpu->mds_dec_Bps = p->mds_dec_Bps;
}
