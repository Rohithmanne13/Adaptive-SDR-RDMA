/**
 * @file rs_ec.c
 * @brief Systematic Reed-Solomon (MDS) erasure code with a Cauchy generator
 *        matrix over GF(2^8).
 *
 * Generator:  parity_j = sum_i C[j][i] * data_i,   C[j][i] = 1 / (x_j + y_i)
 * with x_j = j (0<=j<m) and y_i = m + i (0<=i<k), all distinct in GF(256),
 * so x_j + y_i != 0 and every square submatrix of C is non-singular
 * (property of Cauchy matrices) -> any k of the k+m chunks recover the data.
 *
 * Decoding e missing data chunks (indices E) with e present parity rows J:
 *   S_j = parity_j - sum_{i not in E} C[j][i] data_i            (syndromes)
 *   [C[J][E]] * d_E = S_J   ->   d_E = inv(C[J][E]) * S_J
 * The e x e inverse is computed by Gauss-Jordan elimination in GF(256).
 * Subtraction equals addition (XOR) in characteristic 2.
 */
#include "ec.h"
#include <stdlib.h>
#include <string.h>

static uint8_t g_exp[512], g_log[256];
static volatile int g_gf_ready = 0;

static void gf_init(void)
{
    if (g_gf_ready) return;
    uint32_t x = 1;
    for (int i = 0; i < 255; i++) {
        g_exp[i] = (uint8_t)x;
        g_log[x] = (uint8_t)i;
        x <<= 1;
        if (x & 0x100u) x ^= 0x11Du;
    }
    for (int i = 255; i < 512; i++) g_exp[i] = g_exp[i - 255];
    g_log[0] = 0; /* unused */
    g_gf_ready = 1;
}

#if defined(__GNUC__)
__attribute__((constructor)) static void gf_ctor(void) { gf_init(); }
#endif

uint8_t sdr_gf_mul(uint8_t a, uint8_t b)
{
    if (!g_gf_ready) gf_init();
    if (a == 0 || b == 0) return 0;
    return g_exp[g_log[a] + g_log[b]];
}

uint8_t sdr_gf_inv(uint8_t a)
{
    if (!g_gf_ready) gf_init();
    if (a == 0) return 0;
    return g_exp[255 - g_log[a]];
}

static uint8_t cauchy(uint32_t m, uint32_t j, uint32_t i)
{
    return sdr_gf_inv((uint8_t)(j ^ (m + i)));
}

/* dst ^= c * src  (table-driven, one 256-entry row per coefficient) */
static void gf_mul_add(uint8_t *dst, const uint8_t *src, uint8_t c, size_t len)
{
    if (c == 0) return;
    if (c == 1) { sdr_xor_into(dst, src, len); return; }
    uint8_t row[256];
    row[0] = 0;
    for (int v = 1; v < 256; v++) row[v] = sdr_gf_mul((uint8_t)v, c);
    for (size_t b = 0; b < len; b++) dst[b] ^= row[src[b]];
}

int sdr_rs_encode(uint32_t k_s, uint32_t m, size_t len,
                  const uint8_t *const *data, uint8_t *const *parity)
{
    if (k_s == 0 || m == 0 || k_s + m > 256u || !data || !parity) return SDR_ERR_INVALID_ARG;
    for (uint32_t j = 0; j < m; j++) {
        memset(parity[j], 0, len);
        for (uint32_t i = 0; i < k_s; i++) gf_mul_add(parity[j], data[i], cauchy(m, j, i), len);
    }
    return SDR_OK;
}

bool sdr_rs_recoverable(uint32_t k_s, uint32_t m, const bool *present, const bool *ppresent)
{
    uint32_t miss = 0, pp = 0;
    for (uint32_t i = 0; i < k_s; i++) miss += present[i] ? 0u : 1u;
    for (uint32_t j = 0; j < m; j++) pp += ppresent[j] ? 1u : 0u;
    return miss <= pp;
}

/* Invert e x e matrix a (row-major) in place into inv. Returns 0 on success. */
static int gf_invert(uint8_t *a, uint8_t *inv, uint32_t e)
{
    memset(inv, 0, (size_t)e * e);
    for (uint32_t i = 0; i < e; i++) inv[i * e + i] = 1;
    for (uint32_t c = 0; c < e; c++) {
        uint32_t piv = c;
        while (piv < e && a[piv * e + c] == 0) piv++;
        if (piv == e) return -1;
        if (piv != c) {
            for (uint32_t t = 0; t < e; t++) {
                uint8_t x = a[c * e + t]; a[c * e + t] = a[piv * e + t]; a[piv * e + t] = x;
                x = inv[c * e + t]; inv[c * e + t] = inv[piv * e + t]; inv[piv * e + t] = x;
            }
        }
        uint8_t f = sdr_gf_inv(a[c * e + c]);
        for (uint32_t t = 0; t < e; t++) { a[c * e + t] = sdr_gf_mul(a[c * e + t], f); inv[c * e + t] = sdr_gf_mul(inv[c * e + t], f); }
        for (uint32_t r = 0; r < e; r++) {
            if (r == c || a[r * e + c] == 0) continue;
            uint8_t g = a[r * e + c];
            for (uint32_t t = 0; t < e; t++) {
                a[r * e + t]   ^= sdr_gf_mul(g, a[c * e + t]);
                inv[r * e + t] ^= sdr_gf_mul(g, inv[c * e + t]);
            }
        }
    }
    return 0;
}

int sdr_rs_decode(uint32_t k_s, uint32_t m, size_t len, uint8_t *const *data, bool *present,
                  const uint8_t *const *parity, const bool *ppresent,
                  uint32_t *rec_out, uint32_t *nrec)
{
    if (k_s == 0 || m == 0 || k_s + m > 256u || !data || !present || !ppresent) return SDR_ERR_INVALID_ARG;
    if (nrec) *nrec = 0;
    uint32_t E[256], J[256], e = 0, np = 0;
    for (uint32_t i = 0; i < k_s; i++) if (!present[i]) E[e++] = i;
    if (e == 0) return SDR_OK;
    for (uint32_t j = 0; j < m && np < e; j++) if (ppresent[j] && parity && parity[j]) J[np++] = j;
    if (np < e) return SDR_ERR_UNRECOVERABLE;

    int rc = SDR_ERR_NOMEM;
    uint8_t *A = (uint8_t *)malloc((size_t)e * e), *Ainv = (uint8_t *)malloc((size_t)e * e);
    uint8_t *S = (uint8_t *)malloc((size_t)e * len);
    if (!A || !Ainv || !S) goto out;

    /* syndromes S_r = parity_{J[r]} + sum_{i present} C[J[r]][i] * data_i */
    for (uint32_t r = 0; r < e; r++) {
        uint8_t *s = S + (size_t)r * len;
        memcpy(s, parity[J[r]], len);
        for (uint32_t i = 0; i < k_s; i++)
            if (present[i]) gf_mul_add(s, data[i], cauchy(m, J[r], i), len);
        for (uint32_t c = 0; c < e; c++) A[r * e + c] = cauchy(m, J[r], E[c]);
    }
    if (gf_invert(A, Ainv, e) != 0) { rc = SDR_ERR_UNRECOVERABLE; goto out; }
    for (uint32_t c = 0; c < e; c++) {
        uint8_t *dst = data[E[c]];
        memset(dst, 0, len);
        for (uint32_t r = 0; r < e; r++) gf_mul_add(dst, S + (size_t)r * len, Ainv[c * e + r], len);
        present[E[c]] = true;
        if (rec_out) rec_out[c] = E[c];
    }
    if (nrec) *nrec = e;
    rc = SDR_OK;
out:
    free(A); free(Ainv); free(S);
    return rc;
}
