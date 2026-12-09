/**
 * @file xor_ec.c
 * @brief XOR modulo-group erasure code (see ec.h for the scheme).
 */
#include "ec.h"
#include <string.h>

void sdr_xor_into(uint8_t *dst, const uint8_t *src, size_t len)
{
    size_t i = 0;
    /* 32 bytes per iteration; memcpy-based loads keep this strict-aliasing
     * safe and are turned into vector loads/stores by the compiler at -O2+. */
    for (; i + 32 <= len; i += 32) {
        uint64_t a[4], b[4];
        memcpy(a, dst + i, 32); memcpy(b, src + i, 32);
        a[0] ^= b[0]; a[1] ^= b[1]; a[2] ^= b[2]; a[3] ^= b[3];
        memcpy(dst + i, a, 32);
    }
    for (; i + 8 <= len; i += 8) {
        uint64_t a, b;
        memcpy(&a, dst + i, 8); memcpy(&b, src + i, 8);
        a ^= b;
        memcpy(dst + i, &a, 8);
    }
    for (; i < len; i++) dst[i] ^= src[i];
}

int sdr_xor_encode(uint32_t k_s, uint32_t m, size_t len,
                   const uint8_t *const *data, uint8_t *const *parity)
{
    if (k_s == 0 || m == 0 || !data || !parity) return SDR_ERR_INVALID_ARG;
    uint32_t p = sdr_min_u32(m, k_s);
    for (uint32_t j = 0; j < p; j++) {
        if (!parity[j] || !data[j]) return SDR_ERR_INVALID_ARG;
        memcpy(parity[j], data[j], len);                 /* first member: i = j */
        for (uint32_t i = j + m; i < k_s; i += m) sdr_xor_into(parity[j], data[i], len);
    }
    return SDR_OK;
}

bool sdr_xor_recoverable(uint32_t k_s, uint32_t m, const bool *present, const bool *ppresent)
{
    uint32_t p = sdr_min_u32(m, k_s);
    for (uint32_t g = 0; g < p; g++) {
        uint32_t miss = 0;
        for (uint32_t i = g; i < k_s; i += m) miss += present[i] ? 0u : 1u;
        if (miss > 1) return false;
        if (miss == 1 && !ppresent[g]) return false;
    }
    return true;
}

int sdr_xor_decode(uint32_t k_s, uint32_t m, size_t len, uint8_t *const *data, bool *present,
                   const uint8_t *const *parity, const bool *ppresent,
                   uint32_t *rec_out, uint32_t *nrec)
{
    if (k_s == 0 || m == 0 || !data || !present || !ppresent) return SDR_ERR_INVALID_ARG;
    uint32_t p = sdr_min_u32(m, k_s), nr = 0;
    bool all = true;
    for (uint32_t g = 0; g < p; g++) {
        int32_t lost = -1; uint32_t miss = 0;
        for (uint32_t i = g; i < k_s; i += m) if (!present[i]) { miss++; lost = (int32_t)i; }
        if (miss == 0) continue;
        if (miss > 1 || !ppresent[g] || !parity || !parity[g]) { all = false; continue; }
        /* lost = parity XOR (all other members of the group) */
        uint8_t *dst = data[lost];
        memcpy(dst, parity[g], len);
        for (uint32_t i = g; i < k_s; i += m)
            if ((int32_t)i != lost) sdr_xor_into(dst, data[i], len);
        present[lost] = true;
        if (rec_out) rec_out[nr] = (uint32_t)lost;
        nr++;
    }
    if (nrec) *nrec = nr;
    return all ? SDR_OK : SDR_ERR_UNRECOVERABLE;
}
