/**
 * @file loss_model.c
 * @brief Bernoulli and Gilbert-Elliott loss models.
 */
#include "loss_model.h"
#include <math.h>
#include <string.h>

void sdr_loss_none(sdr_loss_model_t *lm)
{
    memset(lm, 0, sizeof(*lm));
    lm->kind = SDR_LOSS_NONE;
}

void sdr_loss_bernoulli(sdr_loss_model_t *lm, double p)
{
    memset(lm, 0, sizeof(*lm));
    lm->kind = p > 0.0 ? SDR_LOSS_BERNOULLI : SDR_LOSS_NONE;
    lm->p = p < 0 ? 0 : (p > 1 ? 1 : p);
}

void sdr_loss_ge(sdr_loss_model_t *lm, double p_gb, double p_bg, double h_g, double h_b)
{
    memset(lm, 0, sizeof(*lm));
    lm->kind = SDR_LOSS_GE;
    lm->p_gb = p_gb; lm->p_bg = p_bg; lm->h_g = h_g; lm->h_b = h_b;
}

int sdr_loss_gilbert(sdr_loss_model_t *lm, double p, double mean_burst)
{
    if (p <= 0.0) { sdr_loss_none(lm); return 0; }
    if (p >= 1.0 || mean_burst < 1.0) return -1;
    double p_bg = 1.0 / mean_burst;
    double p_gb = p * p_bg / (1.0 - p);
    if (p_gb > 1.0) return -1;            /* infeasible (p too high for this burst length) */
    sdr_loss_ge(lm, p_gb, p_bg, 0.0, 1.0);
    return 0;
}

double sdr_loss_mean_rate(const sdr_loss_model_t *lm)
{
    switch (lm->kind) {
    case SDR_LOSS_BERNOULLI: return lm->p;
    case SDR_LOSS_GE: {
        double s = lm->p_gb + lm->p_bg;
        if (s <= 0) return lm->h_g;
        double pb = lm->p_gb / s;
        return (1 - pb) * lm->h_g + pb * lm->h_b;
    }
    default: return 0.0;
    }
}

void sdr_loss_reset(sdr_loss_model_t *lm, sdr_rng_t *rng)
{
    lm->packets = lm->losses = 0;
    if (lm->kind == SDR_LOSS_GE) {
        double s = lm->p_gb + lm->p_bg;
        double pb = s > 0 ? lm->p_gb / s : 0.0;
        lm->bad = sdr_rng_bernoulli(rng, pb);
    } else {
        lm->bad = 0;
    }
}

void sdr_loss_advance(sdr_loss_model_t *lm, sdr_rng_t *rng, double slots)
{
    if (lm->kind != SDR_LOSS_GE || slots <= 0) return;
    double s = lm->p_gb + lm->p_bg;
    if (s <= 0) return;
    double piB = lm->p_gb / s;
    double lam = 1.0 - s;
    double decay = (lam <= 0) ? 0.0 : pow(lam, slots);
    double pb = piB + ((lm->bad ? 1.0 : 0.0) - piB) * decay;
    lm->bad = sdr_rng_bernoulli(rng, pb);
}

int sdr_loss_next(sdr_loss_model_t *lm, sdr_rng_t *rng)
{
    int lost = 0;
    switch (lm->kind) {
    case SDR_LOSS_BERNOULLI:
        lost = sdr_rng_bernoulli(rng, lm->p);
        break;
    case SDR_LOSS_GE:
        /* emit according to the current state, then transition */
        lost = sdr_rng_bernoulli(rng, lm->bad ? lm->h_b : lm->h_g);
        if (lm->bad) { if (sdr_rng_bernoulli(rng, lm->p_bg)) lm->bad = 0; }
        else         { if (sdr_rng_bernoulli(rng, lm->p_gb)) lm->bad = 1; }
        break;
    default:
        lost = 0;
    }
    lm->packets++;
    lm->losses += (uint64_t)lost;
    return lost;
}

const char *sdr_loss_kind_str(sdr_loss_kind_t k)
{
    switch (k) {
    case SDR_LOSS_BERNOULLI: return "random";
    case SDR_LOSS_GE:        return "burst";
    default:                 return "none";
    }
}
