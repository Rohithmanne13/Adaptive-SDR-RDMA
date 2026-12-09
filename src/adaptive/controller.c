/**
 * @file controller.c
 * @brief Online estimator and model-predictive strategy selection.
 */
#include "controller.h"
#include <math.h>
#include <string.h>

void sdr_est_init(sdr_estimator_t *e, double lambda, double prior_p, double prior_weight)
{
    memset(e, 0, sizeof(*e));
    e->lambda = (lambda > 0 && lambda <= 1) ? lambda : 1.0;
    if (prior_p <= 0) prior_p = 1e-4;
    if (prior_weight <= 0) prior_weight = 100.0;
    e->a0 = prior_p * prior_weight;
    e->b0 = (1.0 - prior_p) * prior_weight;
    e->c  = 2.0;
}

void sdr_est_update(sdr_estimator_t *e, const uint8_t *trace, uint32_t len)
{
    if (!trace || len == 0) return;
    e->n *= e->lambda; e->l *= e->lambda; e->n1 *= e->lambda; e->l11 *= e->lambda;
    for (uint32_t i = 0; i < len; i++) {
        e->n += 1; e->l += trace[i] ? 1 : 0;
        if (i > 0 && trace[i - 1]) { e->n1 += 1; e->l11 += trace[i] ? 1 : 0; }
    }
    e->messages++;
}

void sdr_est_get(const sdr_estimator_t *e, sdr_chunk_loss_t *out)
{
    double p = (e->l + e->a0) / (e->n + e->a0 + e->b0);
    double q = (e->l11 + e->c * p) / (e->n1 + e->c);
    if (q < p) q = p;     /* negative correlation is not modelled: treat as i.i.d. */
    out->p = p; out->q11 = q;
}

void sdr_ctrl_init(sdr_controller_t *c, const sdr_net_params_t *np, const sdr_cpu_params_t *cpu,
                   int use_xor, int use_mds, int sr_rto, int minimal_request,
                   int no_parity, uint32_t k0, uint32_t m0)
{
    memset(c, 0, sizeof(*c));
    c->np = *np;
    if (cpu) c->cpu = *cpu;
    c->ref_size = 1u << 20;
    c->max_overhead = 1.0;   /* parity <= data bytes; allows replication of 1-chunk messages */
    sdr_strategy_t sr = { 0 };
    sr.kind = sr_rto ? SDR_STRAT_SR_RTO : SDR_STRAT_SR_NACK;
    sr.fallback_nack = 1;
    c->cand[c->ncand++] = sr;
    static const uint32_t K[] = { 8, 16, 32, 64 };
    static const uint32_t Mv[] = { 1, 2, 4, 8 };
    for (int code = 0; code < 2; code++) {
        if (code == 0 && !use_xor) continue;
        if (code == 1 && !use_mds) continue;
        sdr_ec_kind_t kind = code == 0 ? SDR_EC_XOR : SDR_EC_MDS;
        if (no_parity) {
            sdr_strategy_t s = { SDR_STRAT_EC, kind, k0, m0, 1, minimal_request };
            c->cand[c->ncand++] = s;
            break;
        }
        for (unsigned a = 0; a < sizeof(K) / sizeof(K[0]); a++)
            for (unsigned b = 0; b < sizeof(Mv) / sizeof(Mv[0]); b++) {
                if (Mv[b] * 2 > K[a] || c->ncand >= SDR_CTRL_MAX_CAND) continue;
                sdr_strategy_t s = { SDR_STRAT_EC, kind, K[a], Mv[b], 1, minimal_request };
                c->cand[c->ncand++] = s;
            }
    }
    sdr_est_init(&c->est, 0.9, 1e-4, 100.0);
}

const sdr_strategy_t *sdr_ctrl_decide(sdr_controller_t *c, uint64_t msg_size, uint32_t chunk_size,
                                      const sdr_chunk_loss_t *override_loss)
{
    sdr_chunk_loss_t cl;
    if (override_loss) cl = *override_loss; else sdr_est_get(&c->est, &cl);
    if (c->no_pattern) cl.q11 = cl.p;
    uint64_t size = c->no_size ? c->ref_size : msg_size;
    sdr_cpu_params_t cpu = c->cpu;
    if (c->no_cpu) cpu.w_cpu = 0.0;

    double best = INFINITY; uint32_t bi = 0;
    sdr_prediction_t pred, bestp; memset(&bestp, 0, sizeof(bestp));
    for (uint32_t i = 0; i < c->ncand; i++) {
        sdr_predict(&c->np, size, chunk_size, &c->cand[i], &cl, &cpu, &pred);
        if (c->max_overhead > 0 && pred.overhead_ratio > c->max_overhead + 1e-12) continue;
        if (pred.t_total < best) { best = pred.t_total; bi = i; bestp = pred; }
    }
    c->last_idx = bi;
    c->last_pred = bestp;
    return &c->cand[bi];
}
