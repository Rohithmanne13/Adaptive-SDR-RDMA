/**
 * @file ec.h
 * @brief Component C (+ MDS extension) — erasure coding over chunk buffers.
 *
 * Layout (identical to SDR-RDMA Sec. 4.1.2 / 5.1.1):
 *   The M data chunks of a message are split into L = ceil(M/k) data
 *   "submessages" of k chunks (the last may hold k_s < k chunks).  Each
 *   submessage s gets p_s parity chunks.
 *
 * XOR code, EC_XOR(k,m)  (paper Sec. 5.1.1, RAID-style [Patterson'88]):
 *   parity j (0 <= j < m) = XOR of the data chunks i of the submessage with
 *   i mod m == j.  Each "modulo group" therefore has n = k/m data chunks + 1
 *   parity and tolerates the loss of AT MOST ONE chunk of the group.
 *   LIMITATION: two losses in the same modulo group are unrecoverable by
 *   XOR, even if other parities survived.  For a partial submessage with
 *   k_s < m only k_s parities are generated (p_s = min(m, k_s)).
 *
 *   Worked example from the project brief (k=3, m=1):
 *     A=5, B=7, C=9 -> P = A^B^C = 5^7^9 = 11;  if B is lost: B = A^C^P = 7.
 *
 * MDS code, EC_MDS(k,m)  (Reed-Solomon, systematic Cauchy matrix over GF(2^8)):
 *   recovers ANY e <= m missing data chunks of a submessage provided at
 *   least e parity chunks survived (i.e. any k of the k+m chunks suffice).
 *   Constraint: k + m <= 256.  This is an *unoptimized reference* codec
 *   (table-driven, no SIMD); its CPU cost is not comparable to Intel ISA-L.
 *
 * All buffers in a submessage have the same length `len` (the receive buffer
 * is zero-padded, so a short last data chunk is treated as zero-extended).
 */
#ifndef SDR_EC_H
#define SDR_EC_H

#include "../common/sdr_common.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { SDR_EC_NONE = 0, SDR_EC_XOR = 1, SDR_EC_MDS = 2 } sdr_ec_kind_t;

/* ---------------- layout ---------------- */

typedef struct {
    sdr_ec_kind_t kind;
    uint32_t M;        /**< data chunks in the message          */
    uint32_t k, m;     /**< data / parity chunks per submessage  */
    uint32_t L;        /**< number of submessages                */
    uint32_t P;        /**< total parity chunks in the message   */
} sdr_ec_layout_t;

/** Validate parameters and fill the layout. Requires 1<=m<=k (XOR) or k+m<=256 (MDS). */
int      sdr_ec_layout_init(sdr_ec_layout_t *lay, sdr_ec_kind_t kind, uint32_t M, uint32_t k, uint32_t m);
/** Number of data chunks in submessage s. */
uint32_t sdr_ec_sub_k(const sdr_ec_layout_t *lay, uint32_t s);
/** Number of parity chunks of submessage s. */
uint32_t sdr_ec_sub_p(const sdr_ec_layout_t *lay, uint32_t s);
/** Global index of the first parity chunk of submessage s. */
uint32_t sdr_ec_sub_pbase(const sdr_ec_layout_t *lay, uint32_t s);
/** Submessage containing global parity index pidx. */
uint32_t sdr_ec_parity_sub(const sdr_ec_layout_t *lay, uint32_t pidx);

/* ---------------- XOR code ---------------- */

/** dst ^= src over len bytes (word-wise, alias-safe). */
void sdr_xor_into(uint8_t *dst, const uint8_t *src, size_t len);

/** Compute p = min(m,k_s) parities: parity[j] = XOR_{i mod m == j} data[i]. */
int  sdr_xor_encode(uint32_t k_s, uint32_t m, size_t len,
                    const uint8_t *const *data, uint8_t *const *parity);

/** True if every modulo group has <= 1 missing data chunk, and the parity of each group with a missing chunk is present. */
bool sdr_xor_recoverable(uint32_t k_s, uint32_t m, const bool *present, const bool *ppresent);

/**
 * Reconstruct missing data chunks in place (data[i] must point to writable
 * storage for every i).  present[] is updated for recovered chunks and the
 * recovered indices are appended to rec_out (capacity k_s) if non-NULL.
 * Returns SDR_OK if all data chunks are present afterwards, else
 * SDR_ERR_UNRECOVERABLE (recoverable groups are still repaired).
 */
int  sdr_xor_decode(uint32_t k_s, uint32_t m, size_t len, uint8_t *const *data, bool *present,
                    const uint8_t *const *parity, const bool *ppresent,
                    uint32_t *rec_out, uint32_t *nrec);

/* ---------------- MDS (Reed-Solomon) code ---------------- */

/** GF(2^8) helpers (primitive polynomial 0x11D). Exposed for unit tests. */
uint8_t sdr_gf_mul(uint8_t a, uint8_t b);
uint8_t sdr_gf_inv(uint8_t a);   /* a != 0 */

int  sdr_rs_encode(uint32_t k_s, uint32_t m, size_t len,
                   const uint8_t *const *data, uint8_t *const *parity);
bool sdr_rs_recoverable(uint32_t k_s, uint32_t m, const bool *present, const bool *ppresent);
int  sdr_rs_decode(uint32_t k_s, uint32_t m, size_t len, uint8_t *const *data, bool *present,
                   const uint8_t *const *parity, const bool *ppresent,
                   uint32_t *rec_out, uint32_t *nrec);

/* ---------------- generic dispatch ---------------- */

int  sdr_ec_encode(sdr_ec_kind_t kind, uint32_t k_s, uint32_t m, size_t len,
                   const uint8_t *const *data, uint8_t *const *parity);
bool sdr_ec_recoverable(sdr_ec_kind_t kind, uint32_t k_s, uint32_t m,
                        const bool *present, const bool *ppresent);
int  sdr_ec_decode(sdr_ec_kind_t kind, uint32_t k_s, uint32_t m, size_t len,
                   uint8_t *const *data, bool *present,
                   const uint8_t *const *parity, const bool *ppresent,
                   uint32_t *rec_out, uint32_t *nrec);

/**
 * Minimal set of data chunks that must be retransmitted so that the
 * submessage becomes decodable (project extension "parity-aware NACK").
 * XOR: per failed group, (missing-1) chunks if its parity is present, else
 * all missing.  MDS: (missing - present_parity) chunks.
 * Writes local indices to out (capacity k_s); returns the count.
 */
uint32_t sdr_ec_min_request(sdr_ec_kind_t kind, uint32_t k_s, uint32_t m,
                            const bool *present, const bool *ppresent, uint32_t *out);

const char *sdr_ec_kind_str(sdr_ec_kind_t kind);

#ifdef __cplusplus
}
#endif
#endif /* SDR_EC_H */
