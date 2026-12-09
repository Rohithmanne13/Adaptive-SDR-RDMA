/**
 * @file test_common.c
 * @brief Unit tests: CRC-32, RNG determinism, bitmap (missing-chunk detection).
 */
#include "test_util.h"
#include "../../src/common/crc32.h"
#include "../../src/common/rng.h"
#include "../../src/common/bitmap.h"

TEST(crc32_known_vector)
{
    CHECK_EQ(sdr_crc32("123456789", 9), 0xCBF43926u);
    CHECK_EQ(sdr_crc32("", 0), 0u);
    CHECK_EQ(sdr_crc32("a", 1), 0xE8B7BE43u);
}

TEST(crc32_incremental_equals_oneshot)
{
    unsigned char buf[1000];
    for (int i = 0; i < 1000; i++) buf[i] = (unsigned char)(i * 31 + 7);
    uint32_t one = sdr_crc32(buf, 1000);
    uint32_t inc = sdr_crc32_update(0, buf, 333);
    inc = sdr_crc32_update(inc, buf + 333, 667);
    CHECK_EQ(one, inc);
    buf[500] ^= 1;
    CHECK(sdr_crc32(buf, 1000) != one);   /* single bit flip detected */
}

TEST(rng_deterministic_and_uniform)
{
    sdr_rng_t a, b;
    sdr_rng_seed(&a, 123); sdr_rng_seed(&b, 123);
    for (int i = 0; i < 100; i++) CHECK_EQ(sdr_rng_next(&a), sdr_rng_next(&b));
    sdr_rng_seed(&a, 7);
    double s = 0; int n = 200000, hits = 0;
    for (int i = 0; i < n; i++) { double u = sdr_rng_uniform(&a); CHECK(u >= 0 && u < 1); s += u; hits += sdr_rng_bernoulli(&a, 0.1); }
    CHECK_NEAR(s / n, 0.5, 0.005);
    CHECK_NEAR((double)hits / n, 0.1, 0.003);
    CHECK(sdr_rng_derive(1, 1) != sdr_rng_derive(1, 2));
}

TEST(bitmap_set_test_count_duplicates)
{
    sdr_bitmap_t b;
    CHECK_EQ(sdr_bitmap_init(&b, 130), 0);
    CHECK(!sdr_bitmap_full(&b));
    CHECK(sdr_bitmap_set(&b, 0));
    CHECK(sdr_bitmap_set(&b, 129));
    CHECK(!sdr_bitmap_set(&b, 129));          /* duplicate reported */
    CHECK_EQ(b.count, 2);
    CHECK(sdr_bitmap_test(&b, 129) && !sdr_bitmap_test(&b, 128));
    sdr_bitmap_free(&b);
}

TEST(bitmap_missing_detection)
{
    sdr_bitmap_t b;
    sdr_bitmap_init(&b, 200);
    for (uint32_t i = 0; i < 200; i++) if (i != 3 && i != 64 && i != 127 && i != 199) sdr_bitmap_set(&b, i);
    uint32_t miss[8];
    uint32_t n = sdr_bitmap_missing(&b, 0, 200, miss, 8);
    CHECK_EQ(n, 4);
    CHECK_EQ(miss[0], 3); CHECK_EQ(miss[1], 64); CHECK_EQ(miss[2], 127); CHECK_EQ(miss[3], 199);
    CHECK_EQ(sdr_bitmap_missing(&b, 4, 64, miss, 8), 0);
    CHECK_EQ(sdr_bitmap_count_range(&b, 0, 10), 9);
    for (uint32_t i = 0; i < 4; i++) sdr_bitmap_set(&b, miss[i]);
    CHECK(sdr_bitmap_full(&b));
    CHECK_EQ(sdr_bitmap_missing(&b, 0, 200, miss, 8), 0);
    sdr_bitmap_clear(&b);
    CHECK_EQ(b.count, 0);
    sdr_bitmap_free(&b);
}

int main(void)
{
    RUN(crc32_known_vector);
    RUN(crc32_incremental_equals_oneshot);
    RUN(rng_deterministic_and_uniform);
    RUN(bitmap_set_test_count_duplicates);
    RUN(bitmap_missing_detection);
    return test_summary("unit/common");
}
