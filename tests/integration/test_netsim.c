/**
 * @file test_netsim.c
 * @brief Integration tests of the timed simulator with real data movement:
 *        every strategy must deliver byte-exact messages under random and
 *        burst loss and corruption; lossless timing must equal the model;
 *        no-recovery must fail under loss; minimal NACK must not send more
 *        than paper-mode NACK; simulation mean must agree with the model.
 */
#include "test_util.h"
#include "../../src/simulator/netsim.h"
#include "../../src/adaptive/cost_model.h"

static sdr_net_params_t lh(void) { sdr_net_params_t n; sdr_net_defaults(&n); return n; }

static int run1(const sdr_net_params_t *np, uint64_t size, uint32_t chunk, const char *strat,
                double p, double burst, int minimal, double corrupt, uint64_t seed, sdr_msg_result_t *r)
{
    sdr_strategy_t st; sdr_strategy_parse(strat, &st); st.minimal_request = minimal;
    sdr_loss_model_t lm;
    if (p <= 0) sdr_loss_none(&lm); else if (burst <= 1) sdr_loss_bernoulli(&lm, p); else sdr_loss_gilbert(&lm, p, burst);
    sdr_rng_t rng; sdr_rng_seed(&rng, seed);
    sdr_msg_params_t mp = { size, chunk, 1, corrupt, (uint32_t)seed };
    return sdr_sim_message(np, &mp, &st, &lm, &rng, r, NULL, 0);
}

TEST(lossless_timing_is_exact)
{
    sdr_net_params_t np = lh();
    const char *s[] = { "sr_rto", "sr_nack", "none", "xor:32:8", "mds:32:8" };
    for (int i = 0; i < 5; i++) {
        sdr_msg_result_t r;
        CHECK_EQ(run1(&np, 1u << 20, 4096, s[i], 0, 1, 0, 0, 1, &r), SDR_OK);
        CHECK(r.success && r.verified);
        /* the receiver completes as soon as the last DATA chunk arrives, so the
           parity of the last submessage (8 chunks here) is not on the critical path */
        double par_crit = r.parity_chunks ? (double)(r.parity_chunks - 8) : 0.0;
        double expect = r.lossless_s + par_crit * sdr_tx_time(&np, 4096);
        CHECK_NEAR(r.completion_s, expect, 1e-12);
        CHECK_EQ(r.retx_chunks, 0);
    }
}

TEST(all_strategies_deliver_under_loss)
{
    sdr_net_params_t np = lh();
    const char *s[] = { "sr_rto", "sr_nack", "xor:8:2", "xor:32:8", "mds:16:4", "mds:32:8" };
    const double ps[] = { 0.001, 0.01, 0.05, 0.1 };
    int runs = 0;
    for (int i = 0; i < 6; i++) for (int a = 0; a < 4; a++) for (int burst = 0; burst < 2; burst++)
        for (int minimal = 0; minimal < 2; minimal++) for (uint64_t seed = 1; seed <= 4; seed++) {
            sdr_msg_result_t r;
            CHECK_EQ(run1(&np, 256 * 1024 + 123, 4096, s[i], ps[a], burst ? 6.0 : 1.0, minimal, 0, seed * 7 + a, &r), SDR_OK);
            CHECK(r.success && r.verified);
            CHECK(r.completion_s >= r.lossless_s - 1e-12);
            runs++;
        }
    CHECK_EQ(runs, 6 * 4 * 2 * 2 * 4);
}

TEST(corruption_is_detected_and_repaired)
{
    sdr_net_params_t np = lh();
    const char *s[] = { "sr_rto", "sr_nack", "xor:16:4", "mds:16:4" };
    for (int i = 0; i < 4; i++) for (uint64_t seed = 1; seed <= 5; seed++) {
        sdr_msg_result_t r;
        CHECK_EQ(run1(&np, 200000, 4096, s[i], 0.01, 1, 1, 0.05, seed, &r), SDR_OK);
        CHECK(r.success && r.verified);
        CHECK(r.rejected > 0);                       /* corrupted chunks were caught by CRC */
    }
}

TEST(no_recovery_fails_under_loss)
{
    sdr_net_params_t np = lh();
    int fails = 0;
    for (uint64_t seed = 1; seed <= 20; seed++) {
        sdr_msg_result_t r;
        run1(&np, 1u << 20, 4096, "none", 0.05, 1, 0, 0, seed, &r);
        fails += !r.success;
        CHECK(!r.verified || r.success);
    }
    CHECK_EQ(fails, 20);                             /* P(no loss in 256 chunks) = 0.95^256 ~ 2e-6 */
}

TEST(duplicates_handled_paper_mode)
{
    /* paper-mode EC fallback resends whole submessages -> duplicates at receiver */
    sdr_net_params_t np = lh();
    int dups = 0;
    for (uint64_t seed = 1; seed <= 10; seed++) {
        sdr_msg_result_t r;
        run1(&np, 512 * 1024, 4096, "xor:32:8", 0.05, 1, 0, 0, seed, &r);
        CHECK(r.success && r.verified);
        dups += (int)r.duplicates;
    }
    CHECK(dups > 0);
}

TEST(minimal_request_sends_less)
{
    sdr_net_params_t np = lh();
    double paper = 0, minimal = 0;
    for (uint64_t seed = 1; seed <= 30; seed++) {
        sdr_msg_result_t a, b;
        run1(&np, 1u << 20, 4096, "xor:32:8", 0.02, 1, 0, 0, seed, &a);
        run1(&np, 1u << 20, 4096, "xor:32:8", 0.02, 1, 1, 0, seed, &b);
        CHECK(a.success && b.success);
        paper += (double)a.retx_bytes; minimal += (double)b.retx_bytes;
    }
    CHECK(minimal < paper);
}

TEST(large_message_16MiB_data_mode)
{
    sdr_net_params_t np = lh();
    sdr_msg_result_t r;
    CHECK_EQ(run1(&np, 16u << 20, 65536, "mds:32:8", 0.001, 4, 1, 0, 3, &r), SDR_OK);
    CHECK(r.success && r.verified);
    CHECK_EQ(run1(&np, 16u << 20, 4096, "xor:32:8", 0.005, 1, 0, 0, 4, &r), SDR_OK);
    CHECK(r.success && r.verified);
    CHECK(r.cpu_encode_ns > 0);
}

TEST(simulation_agrees_with_model_iid)
{
    /* SR-RTO under i.i.d. loss: the paper model is exact up to link-queueing effects
       when the message is shorter than the RTO (paper Sec. 4.2.2, case 1). */
    sdr_net_params_t np = lh();
    sdr_strategy_t st; sdr_strategy_parse("sr_rto", &st);
    sdr_loss_model_t lm; sdr_loss_bernoulli(&lm, 1e-3);
    sdr_rng_t rng; sdr_rng_seed(&rng, 11);
    double sum = 0; int n = 600;
    for (int i = 0; i < n; i++) {
        sdr_msg_params_t mp = { 4u << 20, 4096, 0, 0, (uint32_t)i };
        sdr_msg_result_t r; sdr_sim_message(&np, &mp, &st, &lm, &rng, &r, NULL, 0);
        CHECK(r.success);
        sum += r.completion_s;
    }
    sdr_chunk_loss_t cl = { 1e-3, 1e-3 };
    sdr_prediction_t pr; sdr_predict(&np, 4u << 20, 4096, &st, &cl, NULL, &pr);
    double rel = fabs(sum / n - pr.t_net) / pr.t_net;
    printf("    SR-RTO sim mean %.4f ms vs model %.4f ms (rel. diff %.2f%%)\n", sum / n * 1e3, pr.t_net * 1e3, rel * 100);
    CHECK(rel < 0.05);
}

TEST(cpu_in_the_loop_delays_parity_and_decode)
{
    sdr_net_params_t np = lh();
    sdr_msg_result_t free_r, cpu_r;
    CHECK_EQ(run1(&np, 16u << 20, 4096, "mds:32:8", 0, 1, 0, 0, 1, &free_r), SDR_OK);
    np.ec_cores = 1; np.mds_enc_Bps = 1e9; np.mds_dec_Bps = 1e9;        /* 1 GB/s: slower than the 50 GB/s link */
    CHECK_EQ(run1(&np, 16u << 20, 4096, "mds:32:8", 0, 1, 0, 0, 1, &cpu_r), SDR_OK);
    CHECK(cpu_r.success && cpu_r.verified);
    double enc = (double)(16u << 20) / 1e9;                              /* 16.8 ms of encoding */
    CHECK(cpu_r.completion_s >= free_r.completion_s + 0.9 * (enc - free_r.lossless_s + np.rtt_s));
    /* decode time appears only when chunks are actually rebuilt */
    sdr_msg_result_t lossy;
    np.mds_enc_Bps = 1e12;                                               /* encoding free, decoding 1 GB/s */
    CHECK_EQ(run1(&np, 1u << 20, 4096, "mds:32:8", 0.01, 1, 0, 0, 5, &lossy), SDR_OK);
    CHECK(lossy.success && lossy.verified);
    /* a decode of 32 chunks takes 131 us; it can overlap at most the remaining injection time (21 us) */
    double tdec = 32.0 * 4096 / 1e9, tinj = lossy.lossless_s - np.rtt_s;
    if (lossy.ec_recovered > 0) CHECK(lossy.completion_s > lossy.lossless_s + tdec - tinj - 1e-9);
}

TEST(burst_correlation_decays_with_idle_time)
{
    sdr_loss_model_t lm; sdr_rng_t r; sdr_rng_seed(&r, 3);
    sdr_loss_gilbert(&lm, 0.01, 16.0);
    int stay_short = 0, stay_long = 0, n = 0;
    for (int i = 0; i < 200000 && n < 3000; i++) {
        sdr_loss_reset(&lm, &r);
        if (!lm.bad) continue;
        n++;
        sdr_loss_model_t a = lm, b = lm;
        sdr_loss_advance(&a, &r, 1.0);      stay_short += a.bad;      /* 1 packet-time later */
        sdr_loss_advance(&b, &r, 1e6);      stay_long  += b.bad;      /* ~an RTO later */
    }
    CHECK((double)stay_short / n > 0.9);     /* 1 - 1/16 */
    CHECK((double)stay_long / n < 0.05);     /* back to ~stationary (1 %) */
}

int main(void)
{
    RUN(cpu_in_the_loop_delays_parity_and_decode);
    RUN(burst_correlation_decays_with_idle_time);
    RUN(lossless_timing_is_exact);
    RUN(all_strategies_deliver_under_loss);
    RUN(corruption_is_detected_and_repaired);
    RUN(no_recovery_fails_under_loss);
    RUN(duplicates_handled_paper_mode);
    RUN(minimal_request_sends_less);
    RUN(large_message_16MiB_data_mode);
    RUN(simulation_agrees_with_model_iid);
    return test_summary("integration/netsim");
}
