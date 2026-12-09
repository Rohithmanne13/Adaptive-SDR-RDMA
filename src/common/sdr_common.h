/**
 * @file sdr_common.h
 * @brief Shared constants, status codes and small helpers for the
 *        Adaptive Software-Defined Reliability (A-SDR) project.
 *
 * Project : Adaptive and Performance-Aware Software-Defined Reliability
 *           for RDMA Communication (NWC course project, extension of
 *           SDR-RDMA, Khalilov et al., SC'25, arXiv:2505.05366).
 *
 * IMPORTANT SCOPE NOTE
 *   Everything in src/ is an application-level software model of the
 *   SDR-RDMA reliability layer.  It does NOT drive an RDMA NIC.  Packet
 *   loss is injected by a software loss model (src/simulator) and must
 *   never be described as physical InfiniBand packet loss.
 */
#ifndef SDR_COMMON_H
#define SDR_COMMON_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Version of the on-"wire" chunk header format (see baseline/chunk_protocol.h). */
#define SDR_PROTOCOL_VERSION   1u
/** Magic value placed at the start of every serialized chunk header ("SDR1"). */
#define SDR_MAGIC              0x31524453u

/** Upper bounds that keep all index arithmetic in 32 bits and memory sane. */
#define SDR_MAX_MESSAGE_BYTES  (1ull << 32)      /* 4 GiB  */
#define SDR_MIN_CHUNK_BYTES    64u
#define SDR_MAX_CHUNK_BYTES    (16u << 20)       /* 16 MiB */
#define SDR_MAX_CHUNKS         (1u << 22)        /* 4 Mi chunks */
#define SDR_MAX_EC_K           128u
#define SDR_MAX_EC_M           16u

/** Generic status codes returned by library functions (0 = success). */
typedef enum {
    SDR_OK                 =  0,
    SDR_ERR_INVALID_ARG    = -1,
    SDR_ERR_NOMEM          = -2,
    SDR_ERR_BAD_MAGIC      = -3,
    SDR_ERR_BAD_VERSION    = -4,
    SDR_ERR_HEADER_CRC     = -5,
    SDR_ERR_PAYLOAD_CRC    = -6,
    SDR_ERR_WRONG_MESSAGE  = -7,
    SDR_ERR_OUT_OF_RANGE   = -8,
    SDR_ERR_BAD_LENGTH     = -9,
    SDR_ERR_INCOMPLETE     = -10,
    SDR_ERR_MESSAGE_CRC    = -11,
    SDR_ERR_UNRECOVERABLE  = -12,
    SDR_ERR_STALE          = -13,
    SDR_ERR_TABLE_FULL     = -14,
    SDR_ERR_ALREADY_DONE   = -15
} sdr_status_t;

/** Human-readable name of a status code (static string, never NULL). */
const char *sdr_status_str(int status);

/** Integer ceiling division for unsigned 64-bit values (b must be > 0). */
static inline uint64_t sdr_ceil_div_u64(uint64_t a, uint64_t b) { return (a + b - 1) / b; }

static inline uint32_t sdr_min_u32(uint32_t a, uint32_t b) { return a < b ? a : b; }
static inline uint32_t sdr_max_u32(uint32_t a, uint32_t b) { return a > b ? a : b; }
static inline double   sdr_max_d(double a, double b)       { return a > b ? a : b; }
static inline double   sdr_min_d(double a, double b)       { return a < b ? a : b; }

#ifdef __cplusplus
}
#endif
#endif /* SDR_COMMON_H */
