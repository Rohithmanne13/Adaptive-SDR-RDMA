/**
 * @file test_e2e_matrix.c
 * @brief End-to-end correctness matrix (data mode): message sizes x chunk
 *        sizes x loss rates x loss patterns x strategies, plus edge cases
 *        (1-byte message, minimum chunk, size not a multiple of the chunk,
 *        fewer data chunks than k or m, 100 % first-pass loss of a 1-chunk
 *        message).  Every delivered message must be byte-identical and pass
 *        the end-to-end CRC; the simulator must never report success for
 *        corrupted or incomplete data.
 */
#include "test_util.h"
#include "../../src/simulator/netsim.h"

static int one(uint64_t size, uint32_t chunk, const char *strat, double p, double burst, int minimal,
               uint64_t seed, double rtt)
{
    sdr_net_params_t np; sdr_net_defaults(&np); np.rtt_s = rtt;
    sdr_strategy_t st; sdr_strategy_parse(strat, &st); st.minimal_request = minimal;
    sdr_loss_model_t lm;
    if (p <= 0) sdr_loss_none(&lm); else if (burst <= 1) sdr_loss_bernoulli(&lm, p); else if (sdr_loss_gilbert(&lm, p, burst)) return -1;
    sdr_rng_t rng; sdr_rng_seed(&rng, seed);
    sdr_msg_params_t mp = { size, chunk, 1, 0.0, (uint32_t)seed };
    sdr_msg_result_t r;
    if (sdr_sim_message(&np, &mp, &st, &lm, &rng, &r, NULL, 0) != SDR_OK) return -2;
    if (r.success != r.verified) return -3;
    return r.success ? 1 : 0;
}

TEST(matrix_from_project_brief)
{
    const uint64_t sizes[] = { 4096, 65536, 262144, 1u << 20, 4u << 20 };
    const uint32_t chunks[] = { 4096, 16384, 65536 };
    const double losses[] = { 0.0, 0.001, 0.01, 0.05, 0.10 };
    const char *strats[] = { "sr_rto", "sr_nack", "xor:32:8", "xor:8:2", "mds:32:8", "mds:8:4" };
    int cases = 0, delivered = 0;
    for (int a = 0; a < 5; a++) for (int b = 0; b < 3; b++) for (int c = 0; c < 5; c++)
        for (int pat = 0; pat < 2; pat++) for (int s = 0; s < 6; s++) {
            if (pat == 1 && losses[c] == 0) continue;
            int rc = one(sizes[a], chunks[b], strats[s], losses[c], pat ? 4.0 : 1.0, s % 2, 1000 + cases, 25e-3);
            CHECK(rc == 1);
            cases++; delivered += rc == 1;
        }
    printf("    %d/%d configurations delivered and verified\n", delivered, cases);
}

TEST(edge_cases)
{
    CHECK_EQ(one(1, 64, "sr_rto", 0.2, 1, 0, 1, 1e-3), 1);           /* 1-byte message */
    CHECK_EQ(one(1, 64, "xor:8:1", 0.2, 1, 0, 2, 1e-3), 1);          /* XOR of 1 chunk = replication */
    CHECK_EQ(one(1, 64, "mds:8:2", 0.2, 1, 1, 3, 1e-3), 1);
    CHECK_EQ(one(64 * 3 + 1, 64, "xor:32:8", 0.3, 1, 1, 4, 1e-3), 1); /* M=4 < m=8 */
    CHECK_EQ(one(100000, 4096, "mds:64:8", 0.05, 3, 0, 5, 1e-3), 1);  /* M=25 < k=64 */
    CHECK_EQ(one(4096, 4096, "sr_nack", 0.9, 1, 0, 6, 1e-6), 1);      /* very lossy, single chunk */
    CHECK_EQ(one(4096, 4096, "xor:8:1", 0.9, 1, 0, 7, 1e-6), 1);      /* global timeout path likely */
    CHECK_EQ(one(5u << 20, 1u << 20, "sr_rto", 0.01, 1, 0, 8, 1e-3), 1); /* 1 MiB chunks: 256 packets each */
    int ok = 0;
    for (uint64_t s = 0; s < 50; s++) ok += one(8192, 4096, "xor:8:1", 0.5, 1, 0, 100 + s, 1e-5) == 1;
    CHECK_EQ(ok, 50);                                                  /* GTO/FTO paths across many seeds */
}

int main(void)
{
    RUN(matrix_from_project_brief);
    RUN(edge_cases);
    return test_summary("correctness/e2e_matrix");
}
