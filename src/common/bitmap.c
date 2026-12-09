/**
 * @file bitmap.c
 * @brief Receive-buffer bitmap implementation.
 */
#include "bitmap.h"
#include <stdlib.h>
#include <string.h>

int sdr_bitmap_init(sdr_bitmap_t *b, uint32_t nbits)
{
    if (!b) return -1;
    size_t nwords = ((size_t)nbits + 63u) / 64u;
    if (nwords == 0) nwords = 1;
    b->words = (uint64_t *)calloc(nwords, sizeof(uint64_t));
    if (!b->words) { b->nbits = b->count = 0; return -2; }
    b->nbits = nbits;
    b->count = 0;
    return 0;
}

void sdr_bitmap_free(sdr_bitmap_t *b)
{
    if (!b) return;
    free(b->words);
    b->words = NULL;
    b->nbits = b->count = 0;
}

void sdr_bitmap_clear(sdr_bitmap_t *b)
{
    if (!b || !b->words) return;
    memset(b->words, 0, (((size_t)b->nbits + 63u) / 64u) * sizeof(uint64_t));
    b->count = 0;
}

uint32_t sdr_bitmap_missing(const sdr_bitmap_t *b, uint32_t from, uint32_t to,
                            uint32_t *out, uint32_t max)
{
    if (!b || !b->words) return 0;
    if (to > b->nbits) to = b->nbits;
    uint32_t n = 0, i = from;
    while (i < to) {
        if ((i & 63u) == 0 && i + 64 <= to && b->words[i >> 6] == ~0ull) { i += 64; continue; }
        if (!sdr_bitmap_test(b, i)) {
            if (out && n < max) out[n] = i;
            n++;
        }
        i++;
    }
    return n;
}

uint32_t sdr_bitmap_count_range(const sdr_bitmap_t *b, uint32_t from, uint32_t to)
{
    if (!b || !b->words) return 0;
    if (to > b->nbits) to = b->nbits;
    uint32_t c = 0;
    for (uint32_t i = from; i < to; i++) c += sdr_bitmap_test(b, i) ? 1u : 0u;
    return c;
}
