/**
 * @file controller.h
 * @brief Component D/E — online loss estimator and adaptive reliability
 *        controller (the project's main contribution).
 *
 * Estimator (receiver side, from SDR bitmaps):
 *   After each message the receiver knows, for every first-pass chunk in
 *   wire order, whether it arrived (bitmap bit set) or not (gap in packet
 *   sequence numbers / unset bit).  The estimator keeps exponentially
 *   forgotten counts
 *       n   = chunks observed,           l  = chunks lost,
 *       n1  = chunks whose predecessor was lost,  l11 = ... and also lost,
 *   and reports  p_hat   = (l + a0) / (n + a0 + b0)                 (loss rate)
 *                q11_hat = (l11 + c*p_hat) / (n1 + c)               (burstiness)
 *   i.e. Beta-prior smoothed estimates; with no evidence of correlation
 *   q11_hat shrinks to p_hat (i.i.d.).  Forgetting factor lambda in (0,1]
 *   is applied once per message so the controller tracks changing links.
 *
 * Controller:
 *   For every candidate in the configured set
 *       {SR} U {XOR(k,m), MDS(k,m) : k in K, m in Mset, valid}
 *   it evaluates the expected completion time with sdr_predict() (message
 *   size, chunk size, link BW/RTT, estimated p and q11, CPU rates), and
 *   picks argmin J = E[T_net] + w_cpu * E[T_cpu_exposed], optionally subject
 *   to a parity-overhead budget.  There are NO hand-tuned thresholds: the
 *   switching points between SR and EC, and the parity amount, all follow
 *   from the model.
 *
 * Ablation switches (Section 14 of the project brief):
 *   no_size     : decide as if every message had `ref_size` bytes
 *   no_pattern  : ignore burstiness (force q11_hat = p_hat)
 *   no_parity   : only {SR, fixed EC(k0,m0)} (no adaptive parity)
 *   no_cpu      : w_cpu = 0
 *   oracle      : use the TRUE chunk-level loss parameters (upper bound)
 */
#ifndef SDR_CONTROLLER_H
#define SDR_CONTROLLER_H

#include "cost_model.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    double n, l, n1, l11;      /**< forgotten counts             */
    double lambda;             /**< forgetting factor per message */
    double a0, b0, c;          /**< prior pseudo-counts           */
    uint32_t messages;
} sdr_estimator_t;

void sdr_est_init(sdr_estimator_t *e, double lambda, double prior_p, double prior_weight);
/** Feed the first-pass loss trace of one message (1 = lost) in wire order. */
void sdr_est_update(sdr_estimator_t *e, const uint8_t *trace, uint32_t len);
void sdr_est_get(const sdr_estimator_t *e, sdr_chunk_loss_t *out);

#define SDR_CTRL_MAX_CAND 96

typedef struct {
    sdr_net_params_t  np;
    sdr_cpu_params_t  cpu;
    sdr_strategy_t    cand[SDR_CTRL_MAX_CAND];
    uint32_t          ncand;
    double            max_overhead;   /**< parity budget (default 1.0 = parity may not exceed data); <= 0 disables */
    int               no_size, no_pattern, no_cpu;
    uint64_t          ref_size;
    sdr_estimator_t   est;
    /* last decision (for logging) */
    sdr_prediction_t  last_pred;
    uint32_t          last_idx;
} sdr_controller_t;

/**
 * Build the default candidate set:
 *   SR_NACK (or SR_RTO if sr_rto != 0), and for each code in {XOR, MDS}
 *   (enabled by flags) all (k,m) with k in {8,16,32,64}, m in {1,2,4,8}, m <= k/2.
 * With no_parity, only SR and EC(k0,m0) of the first enabled code.
 */
void sdr_ctrl_init(sdr_controller_t *c, const sdr_net_params_t *np, const sdr_cpu_params_t *cpu,
                   int use_xor, int use_mds, int sr_rto, int minimal_request,
                   int no_parity, uint32_t k0, uint32_t m0);

/** Choose a strategy for a message, using estimated (or given) chunk-level loss. */
const sdr_strategy_t *sdr_ctrl_decide(sdr_controller_t *c, uint64_t msg_size, uint32_t chunk_size,
                                      const sdr_chunk_loss_t *override_loss /* NULL = use estimator */);

#ifdef __cplusplus
}
#endif
#endif /* SDR_CONTROLLER_H */
