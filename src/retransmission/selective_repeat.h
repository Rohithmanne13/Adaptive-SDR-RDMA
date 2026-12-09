/**
 * @file selective_repeat.h
 * @brief Component B — selective retransmission (Selective Repeat, SR).
 *
 * Two layers are provided:
 *
 *  1. Building blocks used by the timed simulator (simulator/netsim.c):
 *       - sdr_sr_missing():  receiver -> list of missing chunk ids (NACK)
 *       - sdr_sack_build():  cumulative ACK + selective-ACK window, the ACK
 *                            encoding described in SDR-RDMA Sec. 4.1.1
 *
 *  2. sdr_sr_transfer(): a self-contained, *untimed* request/response
 *     transfer that moves real bytes through the explicit chunk protocol:
 *         (1) divide the message into chunks, (2) send every chunk through
 *         a lossy channel, (3) receiver tracks arrivals in its bitmap,
 *         (4) receiver identifies missing chunks and requests ONLY those,
 *         (5) sender resends them, (6) repeat, (7) receiver reconstructs and
 *         verifies the whole-message CRC and returns success only then.
 *     The channel is a caller-supplied callback, so tests can drop or
 *     corrupt arbitrary chunks deterministically.
 */
#ifndef SDR_SELECTIVE_REPEAT_H
#define SDR_SELECTIVE_REPEAT_H

#include "../baseline/chunk_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Missing chunk ids in [from,to) — the content of a NACK. */
uint32_t sdr_sr_missing(const sdr_bitmap_t *bm, uint32_t from, uint32_t to,
                        uint32_t *out, uint32_t max);

#define SDR_SACK_WORDS 4   /* 256 selective bits per ACK */

/** Cumulative + selective acknowledgement. */
typedef struct {
    uint32_t cum_ack;                 /**< all chunks < cum_ack received          */
    uint32_t nbits;                   /**< valid selective bits after cum_ack      */
    uint64_t sel[SDR_SACK_WORDS];     /**< bit b == chunk (cum_ack + b) received   */
} sdr_sack_t;

void sdr_sack_build(const sdr_bitmap_t *bm, sdr_sack_t *ack);
/** True if the ACK proves chunk i was received. Chunks beyond the window are "unknown" (false). */
bool sdr_sack_acked(const sdr_sack_t *ack, uint32_t i);

/**
 * Channel callback: return 0 to deliver, 1 to drop, 2 to corrupt one byte of
 * the payload in flight.  `attempt` is 0 for the first transmission.
 */
typedef int (*sdr_channel_fn)(void *user, uint32_t chunk_id, uint32_t attempt);

typedef struct {
    uint32_t rounds;            /**< request/response rounds after the first pass */
    uint32_t chunks_sent;       /**< total data chunk transmissions               */
    uint32_t chunks_retx;       /**< retransmissions only                         */
    uint64_t bytes_sent;        /**< payload + header bytes                       */
    uint32_t dropped;           /**< drops reported by the channel                */
    uint32_t corrupted;         /**< corruptions detected (rejected by CRC)       */
    int      final_status;      /**< sdr_rx_finalize() result                     */
} sdr_sr_stats_t;

/**
 * Run an untimed selective-repeat transfer of `data` into `rx_out_buf`
 * (capacity >= msg_size).  Returns SDR_OK only if the message was fully
 * received and passed the end-to-end CRC within max_rounds rounds.
 */
int sdr_sr_transfer(const uint8_t *data, uint64_t msg_size, uint32_t chunk_size,
                    uint32_t msg_id, sdr_channel_fn ch, void *user, uint32_t max_rounds,
                    uint8_t *rx_out_buf, sdr_sr_stats_t *stats);

#ifdef __cplusplus
}
#endif
#endif /* SDR_SELECTIVE_REPEAT_H */
