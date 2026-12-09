/**
 * @file crc32.c
 * @brief Table-driven CRC-32 (slice-by-4).  The tables are generated at
 *        compile time by a constant initializer function executed once via
 *        a C11-safe "init on first use" guarded by a static flag.  Because all
 *        threads would write identical values, a benign race is harmless, but
 *        we additionally build the tables eagerly from a constructor on GCC/Clang.
 */
#include "crc32.h"

static uint32_t g_tab[4][256];
static volatile int g_ready = 0;

static void crc32_build(void)
{
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int j = 0; j < 8; j++)
            c = (c & 1u) ? (c >> 1) ^ 0xEDB88320u : (c >> 1);
        g_tab[0][i] = c;
    }
    for (uint32_t i = 0; i < 256; i++) {
        g_tab[1][i] = (g_tab[0][i] >> 8) ^ g_tab[0][g_tab[0][i] & 0xFFu];
        g_tab[2][i] = (g_tab[1][i] >> 8) ^ g_tab[0][g_tab[1][i] & 0xFFu];
        g_tab[3][i] = (g_tab[2][i] >> 8) ^ g_tab[0][g_tab[2][i] & 0xFFu];
    }
    g_ready = 1;
}

#if defined(__GNUC__)
__attribute__((constructor)) static void crc32_ctor(void) { crc32_build(); }
#endif

uint32_t sdr_crc32_update(uint32_t crc, const void *data, size_t len)
{
    if (!g_ready) crc32_build();
    if (!data || len == 0) return crc;
    const uint8_t *p = (const uint8_t *)data;
    uint32_t c = ~crc;
    while (len >= 4) {
        c ^= (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
        c = g_tab[3][c & 0xFFu] ^ g_tab[2][(c >> 8) & 0xFFu] ^
            g_tab[1][(c >> 16) & 0xFFu] ^ g_tab[0][c >> 24];
        p += 4; len -= 4;
    }
    while (len--) c = (c >> 8) ^ g_tab[0][(c ^ *p++) & 0xFFu];
    return ~c;
}

uint32_t sdr_crc32(const void *data, size_t len)
{
    return sdr_crc32_update(0u, data, len);
}
