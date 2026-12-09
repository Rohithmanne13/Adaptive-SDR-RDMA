/**
 * @file bitmap.h
 * @brief Receive-buffer bitmap — the central abstraction of SDR-RDMA.
 *
 * In SDR-RDMA (Khalilov et al., SC'25, Sec. 3.1.1) one bit of the
 * receive-buffer bitmap represents one *chunk* of the receive buffer; the
 * reliability layer polls the bitmap to learn which chunks were dropped.
 * This header provides the same abstraction in software: bit i == 1 means
 * chunk i has been received (and passed integrity checks).
 */
#ifndef SDR_BITMAP_H
#define SDR_BITMAP_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint64_t *words;   /**< 64 bits per word, bit i in words[i/64] */
    uint32_t  nbits;   /**< number of valid bits */
    uint32_t  count;   /**< number of set bits (maintained incrementally) */
} sdr_bitmap_t;

/** Allocate a zeroed bitmap of nbits bits. Returns 0 on success. */
int  sdr_bitmap_init(sdr_bitmap_t *b, uint32_t nbits);
/** Release memory (safe on zeroed / already-freed structs). */
void sdr_bitmap_free(sdr_bitmap_t *b);
/** Clear all bits. */
void sdr_bitmap_clear(sdr_bitmap_t *b);

/** Test bit i (i must be < nbits). */
static inline bool sdr_bitmap_test(const sdr_bitmap_t *b, uint32_t i)
{
    return (b->words[i >> 6] >> (i & 63u)) & 1u;
}

/**
 * Set bit i.  Returns true if the bit was newly set, false if it was
 * already set (duplicate).  Maintains the population count.
 */
static inline bool sdr_bitmap_set(sdr_bitmap_t *b, uint32_t i)
{
    uint64_t m = 1ull << (i & 63u);
    uint64_t *w = &b->words[i >> 6];
    if (*w & m) return false;
    *w |= m;
    b->count++;
    return true;
}

/** True if every bit is set. O(1). */
static inline bool sdr_bitmap_full(const sdr_bitmap_t *b) { return b->count == b->nbits; }

/**
 * Write indices of unset bits in [from, to) into out (capacity max).
 * Returns the number of missing indices found (may exceed max; only the
 * first max are written).  Uses word-level skipping, so a full bitmap is
 * scanned at 64 bits per step.
 */
uint32_t sdr_bitmap_missing(const sdr_bitmap_t *b, uint32_t from, uint32_t to,
                            uint32_t *out, uint32_t max);

/** Number of set bits in [from, to). */
uint32_t sdr_bitmap_count_range(const sdr_bitmap_t *b, uint32_t from, uint32_t to);

#ifdef __cplusplus
}
#endif
#endif /* SDR_BITMAP_H */
