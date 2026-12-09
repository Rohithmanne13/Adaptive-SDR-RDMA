/**
 * @file test_erasure.c
 * @brief Unit tests: XOR parity generation/recovery (incl. the A,B,C example,
 *        every single missing chunk, the one-loss-per-group limitation) and
 *        Reed-Solomon MDS recovery of every erasure pattern up to m.
 */
#include "test_util.h"
#include "../../src/erasure_coding/ec.h"
#include "../../src/common/rng.h"

TEST(xor_brief_example_A5_B7_C9)
{
    uint8_t A = 5, B = 7, C = 9, P = 0;
    const uint8_t *d[3] = { &A, &B, &C };
    uint8_t *p[1] = { &P };
    CHECK_EQ(sdr_xor_encode(3, 1, 1, d, p), SDR_OK);
    CHECK_EQ(P, 5 ^ 7 ^ 9);
    CHECK_EQ(P, 11);
    uint8_t Bl = 0;                                    /* B is lost */
    uint8_t *dd[3] = { &A, &Bl, &C };
    bool pres[3] = { true, false, true }, pp[1] = { true };
    const uint8_t *pc[1] = { &P };
    uint32_t rec[3], nr = 0;
    CHECK_EQ(sdr_xor_decode(3, 1, 1, dd, pres, pc, pp, rec, &nr), SDR_OK);
    CHECK_EQ(Bl, 7);
    CHECK_EQ(nr, 1); CHECK_EQ(rec[0], 1);
}

static void fill(uint8_t *b, size_t n, uint64_t seed)
{
    sdr_rng_t r; sdr_rng_seed(&r, seed);
    for (size_t i = 0; i < n; i++) b[i] = (uint8_t)sdr_rng_next(&r);
}

TEST(xor_every_single_missing_chunk)
{
    const uint32_t ks[] = { 1, 2, 3, 7, 8, 16, 32 }, ms[] = { 1, 2, 4, 8 };
    const size_t len = 257;  /* odd length exercises tail loops */
    for (unsigned a = 0; a < 7; a++) for (unsigned b = 0; b < 4; b++) {
        uint32_t k = ks[a], m = ms[b];
        uint32_t p = m < k ? m : k;
        uint8_t data[32][257], orig[32][257], par[8][257];
        uint8_t *dp[32]; uint8_t *pp[8];
        for (uint32_t i = 0; i < k; i++) { fill(data[i], len, i * 1000 + k); memcpy(orig[i], data[i], len); dp[i] = data[i]; }
        for (uint32_t j = 0; j < p; j++) pp[j] = par[j];
        CHECK_EQ(sdr_xor_encode(k, m, len, (const uint8_t *const *)dp, pp), SDR_OK);
        for (uint32_t lost = 0; lost < k; lost++) {
            bool pres[32], ppres[8];
            for (uint32_t i = 0; i < k; i++) pres[i] = (i != lost);
            for (uint32_t j = 0; j < p; j++) ppres[j] = true;
            memset(data[lost], 0xEE, len);
            CHECK(sdr_xor_recoverable(k, m, pres, ppres));
            uint32_t nr = 0;
            CHECK_EQ(sdr_xor_decode(k, m, len, dp, pres, (const uint8_t *const *)pp, ppres, NULL, &nr), SDR_OK);
            CHECK_EQ(nr, 1);
            CHECK(memcmp(data[lost], orig[lost], len) == 0);
        }
    }
}

TEST(xor_one_loss_per_group_limitation)
{
    /* k=8, m=2: groups {0,2,4,6} and {1,3,5,7} */
    bool pres[8], pp[2] = { true, true };
    for (int i = 0; i < 8; i++) pres[i] = true;
    pres[0] = pres[2] = false;                       /* two losses in group 0 */
    CHECK(!sdr_xor_recoverable(8, 2, pres, pp));
    pres[2] = true; pres[1] = false;                 /* one loss in each group */
    CHECK(sdr_xor_recoverable(8, 2, pres, pp));
    pp[1] = false;                                   /* ... but parity of group 1 lost */
    CHECK(!sdr_xor_recoverable(8, 2, pres, pp));
    /* the decoder repairs the recoverable group even if another fails */
    uint8_t d[8][16], par[2][16], orig0[16];
    uint8_t *dp[8]; uint8_t *ppp[2] = { par[0], par[1] };
    for (int i = 0; i < 8; i++) { fill(d[i], 16, (uint64_t)i); dp[i] = d[i]; }
    memcpy(orig0, d[0], 16);
    sdr_xor_encode(8, 2, 16, (const uint8_t *const *)dp, ppp);
    bool pr2[8] = { false, false, true, true, true, true, true, false }, pq2[2] = { true, true };
    memset(d[0], 0, 16);
    uint32_t nr = 0;
    CHECK_EQ(sdr_xor_decode(8, 2, 16, dp, pr2, (const uint8_t *const *)ppp, pq2, NULL, &nr), SDR_ERR_UNRECOVERABLE);
    CHECK_EQ(nr, 1);                                 /* group 0 repaired, group 1 (chunks 1 and 7) not */
    CHECK(memcmp(d[0], orig0, 16) == 0);
    CHECK(!pr2[1] && !pr2[7]);
}

TEST(gf256_field_properties)
{
    for (int a = 1; a < 256; a++) {
        CHECK_EQ(sdr_gf_mul((uint8_t)a, sdr_gf_inv((uint8_t)a)), 1);
        CHECK_EQ(sdr_gf_mul((uint8_t)a, 1), a);
        CHECK_EQ(sdr_gf_mul((uint8_t)a, 0), 0);
    }
    CHECK_EQ(sdr_gf_mul(2, 0x80), 0x1D);             /* x * x^7 = x^8 = x^4+x^3+x^2+1 */
    for (int a = 1; a < 256; a += 17) for (int b = 1; b < 256; b += 13)
        CHECK_EQ(sdr_gf_mul((uint8_t)a, (uint8_t)b), sdr_gf_mul((uint8_t)b, (uint8_t)a));
}

TEST(rs_recovers_every_pattern_up_to_m)
{
    const uint32_t k = 6, m = 3; const size_t len = 33;
    uint8_t data[6][33], orig[6][33], par[3][33];
    uint8_t *dp[6]; uint8_t *pp[3];
    for (uint32_t i = 0; i < k; i++) { fill(data[i], len, 77 + i); memcpy(orig[i], data[i], len); dp[i] = data[i]; }
    for (uint32_t j = 0; j < m; j++) pp[j] = par[j];
    CHECK_EQ(sdr_rs_encode(k, m, len, (const uint8_t *const *)dp, pp), SDR_OK);
    int tested = 0, failed_ok = 0;
    for (uint32_t mask = 0; mask < (1u << (k + m)); mask++) {     /* bit set = chunk lost */
        int losses = __builtin_popcount(mask);
        bool pres[6], ppres[3];
        for (uint32_t i = 0; i < k; i++) pres[i] = !(mask & (1u << i));
        for (uint32_t j = 0; j < m; j++) ppres[j] = !(mask & (1u << (k + j)));
        for (uint32_t i = 0; i < k; i++) if (!pres[i]) memset(data[i], 0xCD, len);
        int rec = sdr_rs_recoverable(k, m, pres, ppres);
        CHECK_EQ(rec, losses <= (int)m);
        uint32_t nr = 0;
        int rc = sdr_rs_decode(k, m, len, dp, pres, (const uint8_t *const *)pp, ppres, NULL, &nr);
        if (losses <= (int)m) {
            CHECK_EQ(rc, SDR_OK);
            for (uint32_t i = 0; i < k; i++) CHECK(memcmp(data[i], orig[i], len) == 0);
            tested++;
        } else {
            CHECK_EQ(rc, SDR_ERR_UNRECOVERABLE);
            failed_ok++;
        }
        for (uint32_t i = 0; i < k; i++) memcpy(data[i], orig[i], len);
    }
    CHECK(tested > 100 && failed_ok > 100);
}

TEST(rs_large_k32_m8)
{
    const uint32_t k = 32, m = 8; const size_t len = 4096;
    static uint8_t data[32][4096], orig[32][4096], par[8][4096];
    uint8_t *dp[32]; uint8_t *pp[8];
    for (uint32_t i = 0; i < k; i++) { fill(data[i], len, 5000 + i); memcpy(orig[i], data[i], len); dp[i] = data[i]; }
    for (uint32_t j = 0; j < m; j++) pp[j] = par[j];
    sdr_rs_encode(k, m, len, (const uint8_t *const *)dp, pp);
    bool pres[32], ppres[8];
    for (uint32_t i = 0; i < k; i++) pres[i] = true;
    for (uint32_t j = 0; j < m; j++) ppres[j] = true;
    const uint32_t lost[] = { 0, 5, 9, 17, 22, 30 };
    for (int i = 0; i < 6; i++) { pres[lost[i]] = false; memset(data[lost[i]], 0, len); }
    ppres[1] = ppres[6] = false;                     /* 6 data + 2 parity lost = 8 = m */
    uint32_t nr = 0;
    CHECK_EQ(sdr_rs_decode(k, m, len, dp, pres, (const uint8_t *const *)pp, ppres, NULL, &nr), SDR_OK);
    CHECK_EQ(nr, 6);
    for (uint32_t i = 0; i < k; i++) CHECK(memcmp(data[i], orig[i], len) == 0);
}

TEST(layout_and_min_request)
{
    sdr_ec_layout_t L;
    CHECK_EQ(sdr_ec_layout_init(&L, SDR_EC_XOR, 70, 32, 8), SDR_OK);
    CHECK_EQ(L.L, 3);
    CHECK_EQ(sdr_ec_sub_k(&L, 2), 6);
    CHECK_EQ(sdr_ec_sub_p(&L, 2), 6);                /* partial submessage: min(m, k_s) */
    CHECK_EQ(L.P, 8 + 8 + 6);
    CHECK_EQ(sdr_ec_parity_sub(&L, 17), 2);
    CHECK(sdr_ec_layout_init(&L, SDR_EC_XOR, 10, 4, 8) != SDR_OK);   /* m > k invalid for XOR */
    CHECK(sdr_ec_layout_init(&L, SDR_EC_MDS, 10, 250, 8) != SDR_OK);  /* k beyond limits */
    CHECK_EQ(sdr_ec_layout_init(&L, SDR_EC_MDS, 10, 32, 8), SDR_OK);
    CHECK_EQ(L.P, 8);

    /* XOR k=8,m=2: group 0 lost {0,2,4}, parity 0 present -> need 2; group 1 lost {1}, parity lost -> need 1 */
    bool pres[8] = { false, false, false, true, false, true, true, true }, pp[2] = { true, false };
    uint32_t out[8];
    CHECK_EQ(sdr_ec_min_request(SDR_EC_XOR, 8, 2, pres, pp, out), 3);
    /* MDS k=8,m=2: 4 missing, 1 parity -> need 3 */
    bool pp2[2] = { true, false };
    CHECK_EQ(sdr_ec_min_request(SDR_EC_MDS, 8, 2, pres, pp2, out), 3);
}

int main(void)
{
    RUN(xor_brief_example_A5_B7_C9);
    RUN(xor_every_single_missing_chunk);
    RUN(xor_one_loss_per_group_limitation);
    RUN(gf256_field_properties);
    RUN(rs_recovers_every_pattern_up_to_m);
    RUN(rs_large_k32_m8);
    RUN(layout_and_min_request);
    return test_summary("unit/erasure");
}
