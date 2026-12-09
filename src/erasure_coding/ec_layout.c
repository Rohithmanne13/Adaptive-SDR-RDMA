/**
 * @file ec_layout.c
 * @brief Submessage layout, generic dispatch and minimal-request computation.
 */
#include "ec.h"
#include <string.h>

int sdr_ec_layout_init(sdr_ec_layout_t *lay, sdr_ec_kind_t kind, uint32_t M, uint32_t k, uint32_t m)
{
    if (!lay || M == 0 || k == 0 || m == 0) return SDR_ERR_INVALID_ARG;
    if (kind == SDR_EC_XOR && m > k) return SDR_ERR_INVALID_ARG;
    if (kind == SDR_EC_MDS && k + m > 256u) return SDR_ERR_INVALID_ARG;
    if (kind != SDR_EC_XOR && kind != SDR_EC_MDS) return SDR_ERR_INVALID_ARG;
    if (k > SDR_MAX_EC_K || m > SDR_MAX_EC_M) return SDR_ERR_INVALID_ARG;
    memset(lay, 0, sizeof(*lay));
    lay->kind = kind; lay->M = M; lay->k = k; lay->m = m;
    lay->L = (uint32_t)sdr_ceil_div_u64(M, k);
    lay->P = (lay->L - 1) * m + sdr_ec_sub_p(lay, lay->L - 1);
    return SDR_OK;
}

uint32_t sdr_ec_sub_k(const sdr_ec_layout_t *lay, uint32_t s)
{
    if (s + 1 < lay->L) return lay->k;
    return lay->M - (lay->L - 1) * lay->k;
}

uint32_t sdr_ec_sub_p(const sdr_ec_layout_t *lay, uint32_t s)
{
    uint32_t ks = sdr_ec_sub_k(lay, s);
    return lay->kind == SDR_EC_XOR ? sdr_min_u32(lay->m, ks) : lay->m;
}

uint32_t sdr_ec_sub_pbase(const sdr_ec_layout_t *lay, uint32_t s) { return s * lay->m; }

uint32_t sdr_ec_parity_sub(const sdr_ec_layout_t *lay, uint32_t pidx) { return pidx / lay->m; }

int sdr_ec_encode(sdr_ec_kind_t kind, uint32_t k_s, uint32_t m, size_t len,
                  const uint8_t *const *data, uint8_t *const *parity)
{
    if (kind == SDR_EC_XOR) return sdr_xor_encode(k_s, m, len, data, parity);
    if (kind == SDR_EC_MDS) return sdr_rs_encode(k_s, m, len, data, parity);
    return SDR_ERR_INVALID_ARG;
}

bool sdr_ec_recoverable(sdr_ec_kind_t kind, uint32_t k_s, uint32_t m,
                        const bool *present, const bool *ppresent)
{
    if (kind == SDR_EC_XOR) return sdr_xor_recoverable(k_s, m, present, ppresent);
    if (kind == SDR_EC_MDS) return sdr_rs_recoverable(k_s, m, present, ppresent);
    return false;
}

int sdr_ec_decode(sdr_ec_kind_t kind, uint32_t k_s, uint32_t m, size_t len,
                  uint8_t *const *data, bool *present,
                  const uint8_t *const *parity, const bool *ppresent,
                  uint32_t *rec_out, uint32_t *nrec)
{
    if (kind == SDR_EC_XOR) return sdr_xor_decode(k_s, m, len, data, present, parity, ppresent, rec_out, nrec);
    if (kind == SDR_EC_MDS) return sdr_rs_decode(k_s, m, len, data, present, parity, ppresent, rec_out, nrec);
    return SDR_ERR_INVALID_ARG;
}

uint32_t sdr_ec_min_request(sdr_ec_kind_t kind, uint32_t k_s, uint32_t m,
                            const bool *present, const bool *ppresent, uint32_t *out)
{
    uint32_t n = 0;
    if (kind == SDR_EC_XOR) {
        uint32_t p = sdr_min_u32(m, k_s);
        for (uint32_t g = 0; g < p; g++) {
            uint32_t miss = 0;
            for (uint32_t i = g; i < k_s; i += m) miss += present[i] ? 0u : 1u;
            if (miss == 0) continue;
            uint32_t need = ppresent[g] ? miss - 1 : miss;   /* one can be rebuilt from parity */
            for (uint32_t i = g; i < k_s && need > 0; i += m)
                if (!present[i]) { out[n++] = i; need--; }
        }
    } else if (kind == SDR_EC_MDS) {
        uint32_t miss = 0, pp = 0;
        for (uint32_t i = 0; i < k_s; i++) miss += present[i] ? 0u : 1u;
        for (uint32_t j = 0; j < m; j++) pp += ppresent[j] ? 1u : 0u;
        uint32_t need = miss > pp ? miss - pp : 0;
        for (uint32_t i = 0; i < k_s && need > 0; i++)
            if (!present[i]) { out[n++] = i; need--; }
    }
    return n;
}

const char *sdr_ec_kind_str(sdr_ec_kind_t kind)
{
    switch (kind) {
    case SDR_EC_XOR: return "xor";
    case SDR_EC_MDS: return "mds";
    default:         return "none";
    }
}
