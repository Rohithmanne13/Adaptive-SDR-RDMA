/**
 * @file loss_model.h
 * @brief Application-level (software) packet-loss models.
 *
 * THESE ARE SIMULATED LOSSES.  They are drawn from a pseudo-random model
 * inside this program and are NOT physical InfiniBand packet losses.
 *
 * Models
 *  - Bernoulli(p): every packet is dropped independently with probability p
 *    (the i.i.d. assumption used by the SDR-RDMA model, paper Sec. 4.2.1).
 *  - Gilbert-Elliott(p_gb, p_bg, h_g, h_b): two-state Markov chain
 *    (Good/Bad).  In state G a packet is lost with prob. h_g, in B with
 *    prob. h_b.  With h_g=0, h_b=1 (the "simple Gilbert" model) the
 *    stationary loss rate is pi_B = p_gb/(p_gb+p_bg) and the mean burst
 *    (run of consecutive losses) length is 1/p_bg.
 *
 * The chain advances once per transmitted packet in transmission order, so
 * bursts hit packets that are adjacent *on the wire* (data, parity and
 * retransmissions alike).
 */
#ifndef SDR_LOSS_MODEL_H
#define SDR_LOSS_MODEL_H

#include "../common/rng.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { SDR_LOSS_NONE = 0, SDR_LOSS_BERNOULLI = 1, SDR_LOSS_GE = 2 } sdr_loss_kind_t;

typedef struct {
    sdr_loss_kind_t kind;
    double p;                 /**< Bernoulli drop probability            */
    double p_gb, p_bg;        /**< GE transition probabilities           */
    double h_g, h_b;          /**< GE loss probability in Good / Bad     */
    int    bad;               /**< current GE state (1 = Bad)            */
    /* statistics */
    uint64_t packets, losses;
} sdr_loss_model_t;

/** No losses at all. */
void sdr_loss_none(sdr_loss_model_t *lm);
/** Independent losses with probability p. */
void sdr_loss_bernoulli(sdr_loss_model_t *lm, double p);
/**
 * Simple Gilbert burst model parameterized by the mean loss rate p and mean
 * burst length B >= 1 (in packets): p_bg = 1/B, p_gb = p/(B(1-p)), h_g=0, h_b=1.
 * B == 1 is NOT identical to Bernoulli: every burst then has length exactly
 * one (two consecutive losses are impossible).  Use sdr_loss_bernoulli()
 * for i.i.d. losses.  Returns -1 if (p, B) is infeasible (p_gb > 1).
 */
int  sdr_loss_gilbert(sdr_loss_model_t *lm, double p, double mean_burst);
/** Fully general Gilbert-Elliott model. */
void sdr_loss_ge(sdr_loss_model_t *lm, double p_gb, double p_bg, double h_g, double h_b);
/** Initialize the GE state from its stationary distribution. */
void sdr_loss_reset(sdr_loss_model_t *lm, sdr_rng_t *rng);
/**
 * Let the channel evolve for `slots` idle packet-times without transmitting
 * (GE only; exact n-step transition, n may be fractional):
 *   P(Bad after n | state) = pi_B + (1[state=Bad] - pi_B) * (1 - p_gb - p_bg)^n.
 * This makes burst correlation a function of TIME, so a retransmission sent
 * one RTO later is not artificially trapped in the same burst.
 */
void sdr_loss_advance(sdr_loss_model_t *lm, sdr_rng_t *rng, double slots);
/** Draw the fate of the next packet: 1 = lost, 0 = delivered. */
int  sdr_loss_next(sdr_loss_model_t *lm, sdr_rng_t *rng);
/** Theoretical stationary loss rate of the configured model. */
double sdr_loss_mean_rate(const sdr_loss_model_t *lm);
const char *sdr_loss_kind_str(sdr_loss_kind_t k);

#ifdef __cplusplus
}
#endif
#endif /* SDR_LOSS_MODEL_H */
