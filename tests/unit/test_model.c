/**
 * @file test_model.c
 * @brief Unit tests: loss models, cost model (against brute force and the
 *        closed forms of the SDR-RDMA paper), estimator and adaptive decisions.
 */
#include "test_util.h"
#include "../../src/simulator/loss_model.h"
#include "../../src/adaptive/cost_model.h"
#include "../../src/adaptive/controller.h"

TEST(bernoulli_rate)
{
    sdr_loss_model_t lm; sdr_rng_t r; sdr_rng_seed(&r, 1);
    sdr_loss_bernoulli(&lm, 0.05); sdr_loss_reset(&lm, &r);
    int n = 400000, l = 0;
    for (int i = 0; i < n; i++) l += sdr_loss_next(&lm, &r);
    CHECK_NEAR((double)l / n, 0.05, 0.002);
}

TEST(gilbert_rate_and_burst_length)
{
    sdr_loss_model_t lm; sdr_rng_t r; sdr_rng_seed(&r, 2);
    CHECK_EQ(sdr_loss_gilbert(&lm, 0.01, 8.0), 0);
    CHECK_NEAR(sdr_loss_mean_rate(&lm), 0.01, 1e-12);
    sdr_loss_reset(&lm, &r);
    int n = 2000000, l = 0, runs = 0, prev = 0;
    for (int i = 0; i < n; i++) { int x = sdr_loss_next(&lm, &r); l += x; if (x && !prev) runs++; prev = x; }
    CHECK_NEAR((double)l / n, 0.01, 0.001);
    CHECK_NEAR((double)l / runs, 8.0, 0.4);             /* mean burst length */
    CHECK(sdr_loss_gilbert(&lm, 0.6, 1.2) != 0);        /* infeasible: p_gb = 1.25 > 1 */
    CHECK(sdr_loss_gilbert(&lm, 0.1, 0.5) != 0);        /* burst length < 1 */
}

/* brute force: probability that an XOR/MDS submessage fails, by enumerating all loss patterns */
static double brute_fail(sdr_ec_kind_t kind, uint32_t k, uint32_t m, double p, double q11)
{
    uint32_t ps = kind == SDR_EC_XOR ? (m < k ? m : k) : m, n = k + ps;
    double r = p * (1 - q11) / (1 - p), fail = 0;
    for (uint32_t mask = 0; mask < (1u << n); mask++) {
        double pr = 1;
        for (uint32_t i = 0; i < n; i++) {
            int lost = (mask >> i) & 1;
            double pl = i == 0 ? p : (((mask >> (i - 1)) & 1) ? q11 : r);
            pr *= lost ? pl : 1 - pl;
        }
        bool pres[32], pp[16];
        for (uint32_t i = 0; i < k; i++) pres[i] = !((mask >> i) & 1);
        for (uint32_t j = 0; j < ps; j++) pp[j] = !((mask >> (k + j)) & 1);
        if (!sdr_ec_recoverable(kind, k, m, pres, pp)) fail += pr;
    }
    return fail;
}

TEST(sub_fail_dp_matches_brute_force)
{
    const double ps[] = { 0.01, 0.1, 0.3 }, qs_mult[] = { 1.0, 3.0 };
    const uint32_t cfg[][2] = { { 8, 2 }, { 6, 3 }, { 4, 4 }, { 5, 2 }, { 3, 4 } };
    for (int a = 0; a < 3; a++) for (int b = 0; b < 2; b++) for (int c = 0; c < 5; c++) {
        double p = ps[a], q = p * qs_mult[b]; if (q > 0.95) q = 0.95;
        sdr_chunk_loss_t cl = { p, q };
        for (int kind = 1; kind <= 2; kind++) {
            uint32_t k = cfg[c][0], m = cfg[c][1];
            if (kind == SDR_EC_XOR && m > k) continue;
            double dp = sdr_ec_sub_fail_prob((sdr_ec_kind_t)kind, k, m, &cl);
            double bf = brute_fail((sdr_ec_kind_t)kind, k, m, p, q);
            CHECK_NEAR(dp, bf, 1e-12);
        }
    }
}

TEST(sub_fail_matches_paper_appendix_b_iid)
{
    /* XOR: 1 - [(1-p)^n + n p (1-p)^(n-1)]^m with n = k/m + 1;  MDS: binomial tail */
    double p = 0.02; uint32_t k = 32, m = 8, n = k / m + 1;
    sdr_chunk_loss_t cl = { p, p };
    double ok_g = pow(1 - p, n) + n * p * pow(1 - p, n - 1);
    CHECK_NEAR(sdr_ec_sub_fail_prob(SDR_EC_XOR, k, m, &cl), 1 - pow(ok_g, m), 1e-12);
    double succ = 0; uint32_t N = k + m;
    for (uint32_t i = 0; i <= m; i++) succ += exp(lgamma(N + 1) - lgamma(i + 1) - lgamma(N - i + 1) + i * log(p) + (N - i) * log(1 - p));
    CHECK_NEAR(sdr_ec_sub_fail_prob(SDR_EC_MDS, k, m, &cl), 1 - succ, 1e-12);
}

TEST(pgf_and_rmax)
{
    sdr_chunk_loss_t iid = { 0.1, 0.1 };
    CHECK_NEAR(sdr_pgf_losses(&iid, 20, 0.0), pow(0.9, 20), 1e-12);
    CHECK_NEAR(sdr_pgf_losses(&iid, 20, 1.0), 1.0, 1e-12);
    /* Markov chain with q11 == p must equal i.i.d. */
    sdr_chunk_loss_t mk = { 0.1, 0.1 + 1e-15 };
    CHECK_NEAR(sdr_pgf_losses(&mk, 50, 0.3), pow(0.9 + 0.1 * 0.3, 50), 1e-9);
    /* bursty chain: P(no loss in n) is larger than i.i.d. */
    sdr_chunk_loss_t br = { 0.1, 0.8 };
    CHECK(sdr_pgf_losses(&br, 50, 0.0) > pow(0.9, 50));
    /* paper Appendix A: E[R_max] = sum_k 1-(1-P^k)^M */
    double M = 1000, p = 1e-3, ref = 0;
    for (int k = 0; k < 200; k++) ref += 1 - pow(1 - pow(p, k), M);
    sdr_chunk_loss_t c2 = { p, p };
    CHECK_NEAR(sdr_expected_rmax(&c2, M), ref, 1e-9);
    sdr_chunk_loss_t z = { 0, 0 };
    CHECK_NEAR(sdr_expected_rmax(&z, M), 1.0, 0);
}

TEST(chunk_level_params_from_packet_model)
{
    sdr_loss_model_t lm; sdr_loss_bernoulli(&lm, 0.01);
    sdr_chunk_loss_t cl; sdr_chunk_loss_from_model(&lm, 16, &cl);
    CHECK_NEAR(cl.p, 1 - pow(0.99, 16), 1e-12);         /* paper Sec. 5.4.2 formula */
    CHECK_NEAR(cl.q11, cl.p, 1e-12);
    sdr_loss_gilbert(&lm, 0.01, 10);
    sdr_chunk_loss_from_model(&lm, 1, &cl);
    CHECK_NEAR(cl.p, 0.01, 1e-9);
    CHECK_NEAR(cl.q11, 0.9, 1e-9);                        /* 1 - 1/B */
}

TEST(estimator_converges)
{
    sdr_estimator_t e; sdr_est_init(&e, 1.0, 1e-4, 100);
    sdr_loss_model_t lm; sdr_rng_t r; sdr_rng_seed(&r, 9);
    sdr_loss_gilbert(&lm, 0.02, 5); sdr_loss_reset(&lm, &r);
    uint8_t tr[1000];
    for (int msg = 0; msg < 200; msg++) {
        for (int i = 0; i < 1000; i++) tr[i] = (uint8_t)sdr_loss_next(&lm, &r);
        sdr_est_update(&e, tr, 1000);
    }
    sdr_chunk_loss_t cl; sdr_est_get(&e, &cl);
    CHECK_NEAR(cl.p, 0.02, 0.002);
    CHECK_NEAR(cl.q11, 0.8, 0.03);
    sdr_estimator_t z; sdr_est_init(&z, 0.9, 1e-4, 100);
    sdr_est_get(&z, &cl);
    CHECK_NEAR(cl.p, 1e-4, 1e-12);                       /* prior when nothing observed */
}

static const char *decide(const sdr_net_params_t *np, uint64_t size, uint32_t chunk, double p, double q, int nopat, char *buf)
{
    sdr_cpu_params_t cpu = { 3e9, 3e9, 3e8, 2e8, 4, 1.0 };
    static sdr_controller_t c;
    sdr_ctrl_init(&c, np, &cpu, 1, 1, 0, 0, 0, 32, 8);
    c.no_pattern = nopat;
    sdr_chunk_loss_t cl = { p, q };
    const sdr_strategy_t *s = sdr_ctrl_decide(&c, size, chunk, &cl);
    sdr_strategy_name(s, buf, 64);
    /* decision correctness: the chosen candidate has the minimum predicted cost */
    for (uint32_t i = 0; i < c.ncand; i++) {
        sdr_prediction_t pr; sdr_chunk_loss_t cl2 = cl; if (nopat) cl2.q11 = cl2.p;
        sdr_predict(np, size, chunk, &c.cand[i], &cl2, &cpu, &pr);
        if (pr.overhead_ratio <= c.max_overhead + 1e-12) CHECK(pr.t_total >= c.last_pred.t_total - 1e-15);
    }
    return buf;
}

TEST(adaptive_decisions_are_sane)
{
    char b[64];
    sdr_net_params_t lh; sdr_net_defaults(&lh);                    /* 400G, 25 ms */
    sdr_net_params_t dc = lh; dc.rtt_s = 4e-6; dc.bw_gbps = 200;   /* intra-cluster */
    CHECK(strncmp(decide(&lh, 128u << 20, 4096, 1e-9, 1e-9, 0, b), "sr", 2) == 0);   /* ~lossless: no parity */
    CHECK(strncmp(decide(&lh, 128u << 20, 4096, 1e-3, 1e-3, 0, b), "sr", 2) != 0);   /* lossy long haul: EC */
    CHECK(strncmp(decide(&dc, 1u << 20, 4096, 1e-3, 1e-3, 0, b), "sr", 2) == 0);     /* tiny RTT: SR */
    /* under bursty losses the burst-aware controller must not pick a weaker code than the burst-blind one */
    sdr_chunk_loss_t bur = { 2e-3, 0.75 };
    sdr_cpu_params_t cpu = { 3e9, 3e9, 3e8, 2e8, 4, 1.0 };
    char aware[64], blind[64];
    decide(&lh, 128u << 20, 4096, bur.p, bur.q11, 0, aware);
    decide(&lh, 128u << 20, 4096, bur.p, bur.q11, 1, blind);
    sdr_strategy_t sa, sb;
    unsigned k1, m1, k2, m2; char c1[8], c2[8];
    if (sscanf(aware, "%3[a-z]_%u_%u", c1, &k1, &m1) == 3 && sscanf(blind, "%3[a-z]_%u_%u", c2, &k2, &m2) == 3) {
        memset(&sa, 0, sizeof(sa)); memset(&sb, 0, sizeof(sb));
        sa.kind = sb.kind = SDR_STRAT_EC; sa.fallback_nack = sb.fallback_nack = 1;
        sa.ec = !strcmp(c1, "xor") ? SDR_EC_XOR : SDR_EC_MDS; sa.k = k1; sa.m = m1;
        sb.ec = !strcmp(c2, "xor") ? SDR_EC_XOR : SDR_EC_MDS; sb.k = k2; sb.m = m2;
        sdr_prediction_t pa, pb;
        sdr_predict(&lh, 128u << 20, 4096, &sa, &bur, &cpu, &pa);
        sdr_predict(&lh, 128u << 20, 4096, &sb, &bur, &cpu, &pb);
        CHECK(pa.t_total <= pb.t_total + 1e-12);          /* aware choice is at least as good under the true burst model */
    }
    printf("    aware=%s blind=%s\n", aware, blind);
}

int main(void)
{
    RUN(bernoulli_rate);
    RUN(gilbert_rate_and_burst_length);
    RUN(sub_fail_dp_matches_brute_force);
    RUN(sub_fail_matches_paper_appendix_b_iid);
    RUN(pgf_and_rmax);
    RUN(chunk_level_params_from_packet_model);
    RUN(estimator_converges);
    RUN(adaptive_decisions_are_sane);
    return test_summary("unit/model");
}
