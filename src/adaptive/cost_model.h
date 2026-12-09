/**
 * @file cost_model.h
 * @brief Interpretable expected-completion-time model used by the adaptive
 *        controller (Component D/E/F).
 *
 * Starting point: the SDR-RDMA message-completion-time model (paper
 * Sec. 4.2 and Appendix A/B; official artifact sdr-model/fct_model.py),
 * which assumes i.i.d. chunk drops.  This file reproduces that model and
 * generalizes it [EXT] to a chunk-level two-state Markov (Gilbert) loss
 * process, so that the controller can reason about BURST losses:
 *
 *   SR  : E[T] = M*T_c + (E[R_max]-1)*(RTO_eff + T_c) + RTT
 *         E[R_max] = sum_{q>=1} P(R_max >= q),
 *         P(R_max >= q) = 1 - G_N(1 - p^(q-2))   for q >= 2,
 *         where G_N(s) = E[s^N] is the probability generating function of
 *         the number N of chunks lost in the first pass (computed exactly
 *         for the Markov chain by a 2x2 matrix power), and retransmissions
 *         (spaced by >= one RTT) are lost independently with prob. p.
 *         For i.i.d. losses G_N(s) = (1-p+ps)^M and the formula reduces to
 *         the paper's 1-(1-p^(q-1))^M.
 *   EC  : E[T] = (M+P)*T_c + RTT + P_fb*(beta+1)*RTT + [E T_SR(n_retx)] - RTT
 *         P_fb = 1 - prod_s (1 - P_fail(s)) and n_retx = k*E[failures]
 *         (paper mode) or ~E[failures] (minimal-request mode),
 *         with P_fail(s) computed EXACTLY under the Markov chain by dynamic
 *         programming over the submessage transmission order
 *         (data chunks, then parity chunks; XOR modulo groups / MDS count).
 *   CPU [EXT]: encode time that cannot be hidden behind injection,
 *         max(0, bytes/enc_rate - bytes/BW), plus the expected decode time
 *         of the final submessage, which lies on the critical path.
 */
#ifndef SDR_COST_MODEL_H
#define SDR_COST_MODEL_H

#include "../simulator/netsim.h"
#include "../baseline/chunk_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Chunk-level loss description: marginal loss p and P(loss | previous chunk lost) q11. */
typedef struct {
    double p;      /**< chunk loss probability                        */
    double q11;    /**< P(chunk lost | previous chunk on the wire lost); q11 == p means i.i.d. */
} sdr_chunk_loss_t;

/** CPU cost parameters (measured by profiler/ or supplied). Rates in bytes/second per core. */
typedef struct {
    double xor_enc_Bps, xor_dec_Bps;
    double mds_enc_Bps, mds_dec_Bps;
    uint32_t ec_cores;     /**< cores available for encoding/decoding */
    double w_cpu;          /**< weight of exposed CPU time (1 = count fully, 0 = ignore) */
} sdr_cpu_params_t;

typedef struct {
    double t_net;          /**< predicted network completion time (s)   */
    double t_cpu_exposed;  /**< predicted exposed CPU time (s)          */
    double t_total;        /**< t_net + w_cpu * t_cpu_exposed           */
    double p_fallback;     /**< EC: probability of SR fallback          */
    double e_failures;     /**< EC: expected failed submessages         */
    double overhead_ratio; /**< parity bytes / data bytes               */
} sdr_prediction_t;

/** Chunk-level parameters implied by a packet-level loss model and c packets per chunk (exact for Bernoulli/GE). */
void   sdr_chunk_loss_from_model(const sdr_loss_model_t *lm, uint32_t pkts_per_chunk, sdr_chunk_loss_t *out);

/** E[s^N], N = losses among n consecutive chunks under the chunk-level Markov chain. */
double sdr_pgf_losses(const sdr_chunk_loss_t *cl, uint64_t n, double s);

/** Expected maximum number of transmissions over M chunks (tail-sum formula). */
double sdr_expected_rmax(const sdr_chunk_loss_t *cl, double M);

/** Probability that a submessage of k_s data + p_s parity chunks cannot be decoded. */
double sdr_ec_sub_fail_prob(sdr_ec_kind_t kind, uint32_t k_s, uint32_t m, const sdr_chunk_loss_t *cl);

/**
 * Predict the expected completion time of a message of `msg_size` bytes
 * cut into `chunk_size`-byte chunks under strategy `st`.
 */
void sdr_predict(const sdr_net_params_t *np, uint64_t msg_size, uint32_t chunk_size,
                 const sdr_strategy_t *st, const sdr_chunk_loss_t *cl,
                 const sdr_cpu_params_t *cpu, sdr_prediction_t *out);

#ifdef __cplusplus
}
#endif
#endif /* SDR_COST_MODEL_H */
