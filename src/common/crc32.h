/**
 * @file crc32.h
 * @brief CRC-32 (IEEE 802.3, reflected polynomial 0xEDB88320).
 *
 * Used for per-chunk payload integrity, header integrity and whole-message
 * integrity.  Real InfiniBand links already protect packets with ICRC/VCRC;
 * the software CRC here protects the *application-level* reassembly logic
 * (e.g. against bugs in erasure decoding or misplaced chunks).
 *
 * Check value: crc32("123456789") == 0xCBF43926.
 */
#ifndef SDR_CRC32_H
#define SDR_CRC32_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** One-shot CRC-32 of a buffer. Returns 0 for (NULL, 0). Thread-safe. */
uint32_t sdr_crc32(const void *data, size_t len);

/**
 * Incremental CRC-32.  Start with crc = 0, feed buffers in order:
 *   c = sdr_crc32_update(0, a, la); c = sdr_crc32_update(c, b, lb);
 * The result equals sdr_crc32() of the concatenation.
 */
uint32_t sdr_crc32_update(uint32_t crc, const void *data, size_t len);

#ifdef __cplusplus
}
#endif
#endif /* SDR_CRC32_H */
