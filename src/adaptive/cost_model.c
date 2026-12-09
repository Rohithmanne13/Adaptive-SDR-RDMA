/**
 * @file cost_model.c
 * @brief Expected completion-time model (see cost_model.h).
 *
 * Chunk-level loss chain: the state is "was the previous chunk on the wire
 * lost?".  P(L | L) = q11 and P(L | N) = r with r = p(1-q11)/(1-p), which
 * keeps the stationary loss rate equal to p.  For q11 == p the chain is
 * i.i.d. Bernoulli(p).  The mean burst length is 1/(1-q11).
 */
#include "cost_model.h"
#include <math.h>
#include <string.h>

static double clamp01(double x) { return x < 0 ? 0 : (x > 1 ? 1 : x); }

static double r_from(const sdr_chunk_loss_t *cl)
{
    double p = clamp01(cl->p), q = clamp01(cl->q11);
    if (p >= 1.0) return 1.0;
    return clamp01(p * (1.0 - q) / (1.0 - p));
}

static int is_iid(const sdr_chunk_loss_t *cl) { return fabs(cl->q11 - cl->p) < 1e-12; }

/* ---------- packet-level model -> chunk-level parameters ---------- */

typedef struct { double a, b, c, d; } m2_t;   /* [[a b],[c d]] */
static m2_t m2_mul(m2_t x, m2_t y)
{
    m2_t r = { x.a*y.a + x.b*y.c, x.a*y.b + x.b*y.d, x.c*y.a + x.d*y.c, x.c*y.b + x.d*y.d };
    return r;
}
static m2_t m2_pow(m2_t x, uint64_t n)
{
    m2_t r = { 1, 0, 0, 1 };
    while (n) { if (n & 1u) r = m2_mul(r, x); x = m2_mul(x, x); n >>= 1; }
    return r;
}

void sdr_chunk_loss_from_model(const sdr_loss_model_t *lm, uint32_t c, sdr_chunk_loss_t *out)
{
    if (c == 0) c = 1;
    if (lm->kind == SDR_LOSS_NONE) { out->p = 0; out->q11 = 0; return; }
    if (lm->kind == SDR_LOSS_BERNOULLI) {
        double pc = 1.0 - pow(1.0 - lm->p, (double)c);
        out->p = pc; out->q11 = pc;
        return;
    }
    /* GE: states {G,B}; "no-loss" weighted transition A0 = diag(1-h) * T */
    double s = lm->p_gb + lm->p_bg;
    double piB = s > 0 ? lm->p_gb / s : 0.0, piG = 1.0 - piB;
    m2_t A0 = { (1 - lm->h_g) * (1 - lm->p_gb), (1 - lm->h_g) * lm->p_gb,
                (1 - lm->h_b) * lm->p_bg,       (1 - lm->h_b) * (1 - lm->p_bg) };
    m2_t Ac = m2_pow(A0, c), A2c = m2_mul(Ac, Ac);
    double no1 = piG * (Ac.a + Ac.b) + piB * (Ac.c + Ac.d);       /* P(chunk has no loss)        */
    double no2 = piG * (A2c.a + A2c.b) + piB * (A2c.c + A2c.d);   /* P(two chunks have no loss)  */
    double pc = clamp01(1.0 - no1);
    double both = clamp01(1.0 - 2.0 * no1 + no2);                 /* P(both chunks lost)         */
    out->p = pc;
    out->q11 = pc > 0 ? clamp01(both / pc) : 0.0;
}

/* ---------- probability generating function of first-pass losses ---------- */

double sdr_pgf_losses(const sdr_chunk_loss_t *cl, uint64_t n, double s)
{
    if (n == 0) return 1.0;
    double p = clamp01(cl->p);
    if (is_iid(cl)) return pow(1.0 - p + p * s, (double)n);
    double q = clamp01(cl->q11), r = r_from(cl);
    /* row vector v over {N, L}; v1 = [(1-p), p*s]; v_{k+1} = v_k * A */
    m2_t A = { 1.0 - r, r * s, 1.0 - q, q * s };
    m2_t An = m2_pow(A, n - 1);
    double v0 = 1.0 - p, v1 = p * s;
    return v0 * (An.a + An.b) + v1 * (An.c + An.d);
}

double sdr_expected_rmax(const sdr_chunk_loss_t *cl, double M)
{
    if (M <= 0) return 0.0;
    double p = clamp01(cl->p);
    if (p <= 0) return 1.0;
    if (p >= 1) return INFINITY;
    double total = 1.0;                                  /* q = 1 */
    for (int q = 2; q < 100000; q++) {
        double s = (q == 2) ? 0.0 : 1.0 - pow(p, (double)(q - 2));
        double g;
        if (is_iid(cl) || M != floor(M)) {
            sdr_chunk_loss_t iid = { p, p };
            g = sdr_pgf_losses(&iid, 1, s);              /* = 1-p+ps */
            g = pow(g, M);
        } else {
            g = sdr_pgf_losses(cl, (uint64_t)M, s);
        }
        double term = 1.0 - g;
        if (term < 0) term = 0;
        total += term;
        if (term < 1e-13) break;
    }
    return total;
}

/* ---------- exact submessage failure probability (dynamic programming) ---------- */

#define DP_MAX_M 12u

double sdr_ec_sub_fail_prob(sdr_ec_kind_t kind, uint32_t k_s, uint32_t m, const sdr_chunk_loss_t *cl)
{
    double p = clamp01(cl->p);
    if (p <= 0) return 0.0;
    if (p >= 1) return 1.0;
    double q = clamp01(cl->q11), r = r_from(cl);
    uint32_t ps = (kind == SDR_EC_XOR) ? sdr_min_u32(m, k_s) : m;
    uint32_t npos = k_s + ps;

    if (kind == SDR_EC_MDS) {
        /* state: (prev lost?, number of losses 0..m); losses > m -> fail */
        double cur[2][SDR_MAX_EC_M + 2], nxt[2][SDR_MAX_EC_M + 2];
        memset(cur, 0, sizeof(cur));
        double fail = 0;
        for (uint32_t pos = 0; pos < npos; pos++) {
            memset(nxt, 0, sizeof(nxt));
            if (pos == 0) {
                nxt[0][0] = 1.0 - p;
                if (m >= 1) nxt[1][1] = p; else fail += p;
            } else {
                for (int pr = 0; pr < 2; pr++)
                    for (uint32_t c = 0; c <= m; c++) {
                        double w = cur[pr][c];
                        if (w == 0) continue;
                        double pl = pr ? q : r;
                        nxt[0][c] += w * (1 - pl);
                        if (c + 1 <= m) nxt[1][c + 1] += w * pl; else fail += w * pl;
                    }
            }
            memcpy(cur, nxt, sizeof(cur));
        }
        return clamp01(fail);
    }

    /* XOR: state (prev lost?, bitmask of modulo groups that already lost one chunk) */
    if (ps > DP_MAX_M) {
        /* fall back to the i.i.d. closed form of the paper (Appendix B) */
        double fail_all = 1.0;
        for (uint32_t g = 0; g < ps; g++) {
            uint32_t n = 1;                     /* parity */
            for (uint32_t i = g; i < k_s; i += m) n++;
            double ok = pow(1 - p, n) + n * p * pow(1 - p, n - 1);
            fail_all *= ok;
        }
        return clamp01(1.0 - fail_all);
    }
    static double bufA[2][1u << DP_MAX_M], bufB[2][1u << DP_MAX_M];
    uint32_t nm = 1u << ps;
    double (*cur)[1u << DP_MAX_M] = bufA, (*nxt)[1u << DP_MAX_M] = bufB;
    for (int pr = 0; pr < 2; pr++) for (uint32_t x = 0; x < nm; x++) cur[pr][x] = 0;
    double fail = 0;
    for (uint32_t pos = 0; pos < npos; pos++) {
        uint32_t g = pos < k_s ? (pos % m) : (pos - k_s);
        uint32_t bit = 1u << g;
        for (int pr = 0; pr < 2; pr++) for (uint32_t x = 0; x < nm; x++) nxt[pr][x] = 0;
        if (pos == 0) {
            nxt[0][0] = 1 - p;
            nxt[1][bit] = p;
        } else {
            for (int pr = 0; pr < 2; pr++)
                for (uint32_t x = 0; x < nm; x++) {
                    double w = cur[pr][x];
                    if (w == 0) continue;
                    double pl = pr ? q : r;
                    nxt[0][x] += w * (1 - pl);
                    if (x & bit) fail += w * pl; else nxt[1][x | bit] += w * pl;
                }
        }
        double (*tmp)[1u << DP_MAX_M] = cur; cur = nxt; nxt = tmp;
    }
    return clamp01(fail);
}

/* ---------- full prediction ---------- */

static double sr_time(const sdr_net_params_t *np, const sdr_chunk_loss_t *cl, double n_chunks,
                      double t_inj, double t_c, double rto_eff)
{
    double er = sdr_expected_rmax(cl, n_chunks);
    return t_inj + (er - 1.0) * (rto_eff + t_c) + np->rtt_s;
}

void sdr_predict(const sdr_net_params_t *np, uint64_t msg_size, uint32_t chunk_size,
                 const sdr_strategy_t *st, const sdr_chunk_loss_t *cl,
                 const sdr_cpu_params_t *cpu, sdr_prediction_t *out)
{
    memset(out, 0, sizeof(*out));
    uint32_t M = sdr_num_chunks(msg_size, chunk_size);
    if (M == 0) { out->t_total = INFINITY; return; }
    double t_c = sdr_tx_time(np, (uint64_t)chunk_size + np->hdr_bytes);
    double t_data = sdr_tx_time(np, msg_size + (uint64_t)M * np->hdr_bytes);
    double rtt = np->rtt_s, rto = (1.0 + np->alpha) * rtt;

    if (st->kind == SDR_STRAT_NONE) {
        out->t_net = t_data + rtt;
    } else if (st->kind == SDR_STRAT_SR_RTO || st->kind == SDR_STRAT_SR_NACK) {
        double rto_eff = (st->kind == SDR_STRAT_SR_NACK) ? rtt : rto;
        out->t_net = sr_time(np, cl, (double)M, t_data, t_c, rto_eff);
        if (st->kind == SDR_STRAT_SR_NACK) {
            /* [EXT] refinement: a lost chunk that is the LAST one sent in its round has no
             * successor to reveal the gap, so it waits for the RTO instead of ~1 RTT. */
            double er = sdr_expected_rmax(cl, (double)M);
            out->t_net += clamp01(cl->p) * (rto - rtt) * er;
        }
    } else {
        sdr_ec_layout_t lay;
        if (sdr_ec_layout_init(&lay, st->ec, M, st->k, st->m) != SDR_OK) { out->t_total = INFINITY; return; }
        uint32_t k_last = sdr_ec_sub_k(&lay, lay.L - 1);
        double f_full = lay.L > 1 ? sdr_ec_sub_fail_prob(st->ec, lay.k, lay.m, cl) : 0.0;
        double f_last = sdr_ec_sub_fail_prob(st->ec, k_last, lay.m, cl);
        double e_fail = (double)(lay.L - 1) * f_full + f_last;
        double p_ok = pow(1.0 - f_full, (double)(lay.L - 1)) * (1.0 - f_last);
        double p_fb = 1.0 - p_ok;
        double t_base = t_data + (double)lay.P * t_c;
        double n_retx = st->minimal_request ? e_fail : e_fail * (double)lay.k;
        double rto_fb = st->fallback_nack ? rtt : rto;
        double t_fb = 0.0;
        if (n_retx > 0) {
            sdr_chunk_loss_t iid = { cl->p, cl->p };
            t_fb = sr_time(np, &iid, n_retx, n_retx * t_c, t_c, rto_fb) - rtt;
        }
        out->t_net = t_base + rtt * (1.0 + p_fb * (np->beta + 1.0)) + t_fb;
        out->p_fallback = p_fb;
        out->e_failures = e_fail;
        out->overhead_ratio = (double)lay.P * chunk_size / (double)msg_size;

        if (cpu && cpu->ec_cores > 0) {
            double enc = st->ec == SDR_EC_XOR ? cpu->xor_enc_Bps : cpu->mds_enc_Bps;
            double dec = st->ec == SDR_EC_XOR ? cpu->xor_dec_Bps : cpu->mds_dec_Bps;
            double t_enc = enc > 0 ? (double)msg_size / (enc * cpu->ec_cores) : 0.0;
            double exposed = sdr_max_d(0.0, t_enc - t_data);
            uint32_t ps_last = sdr_ec_sub_p(&lay, lay.L - 1);
            double p_last_loss = 1.0 - sdr_pgf_losses(cl, (uint64_t)k_last + ps_last, 0.0);
            double t_dec = dec > 0 ? p_last_loss * (double)k_last * chunk_size / dec : 0.0;
            out->t_cpu_exposed = exposed + t_dec;
        }
    }
    double w = cpu ? cpu->w_cpu : 0.0;
    out->t_total = out->t_net + w * out->t_cpu_exposed;
}
