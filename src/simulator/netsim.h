/**
 * @file netsim.h
 * @brief Discrete-event, chunk-level simulator of one reliable RDMA-Write-like
 *        message transfer over a lossy, delayed channel, using the SDR
 *        receive-bitmap abstraction and a selectable reliability protocol.
 *
 * TIME MODEL (virtual time, seconds) — NOT measured network time
 *   - one sender link of bandwidth B serializes transmissions (FIFO,
 *     retransmissions have priority over not-yet-sent initial chunks);
 *   - a chunk of w wire bytes occupies the link for T_tx = 8w/B;
 *   - it arrives d = RTT/2 after its last byte left the sender;
 *   - the control path (ACK/NACK) is lossless with one-way delay d and no
 *     bandwidth cost (same assumption as the SDR-RDMA model, Sec. 4.2);
 *   - a chunk of c = ceil(bytes/MTU) packets is lost if ANY packet is lost
 *     (SDR bitmap chunk semantics, paper Sec. 5.4.2).
 *
 * PROTOCOLS (paper Sec. 4.1, plus project extensions marked [EXT])
 *   NONE     : send once, no recovery (baseline; may fail).
 *   SR_RTO   : selective repeat; per-chunk timer RTO = (1+alpha)*RTT,
 *              selective ACK per received chunk.
 *   SR_NACK  : SR_RTO plus receiver-side gap detection on packet sequence
 *              numbers: a gap triggers an immediate NACK (RTO remains as the
 *              fallback for tail losses).  [More realistic than the paper's
 *              "RTO = 1 RTT" best-case approximation of NACK.]
 *   EC       : data split in submessages of k chunks + m parity chunks
 *              (XOR or MDS).  Receiver arms the fallback timeout
 *              FTO = T_inject_all + beta*RTT at the first arrival; on expiry
 *              it NACKs the failed submessages, which are then delivered with
 *              SR (RTO timers, optional NACK).  A sender global timeout
 *              covers the case where no chunk at all arrived.
 *              request mode PAPER   : resend all k data chunks of a failed
 *                                     submessage (as in the paper/artifact);
 *              request mode MINIMAL : [EXT] resend only the chunks needed to
 *                                     make the submessage decodable.
 *
 * DATA MODE: when enabled, real bytes are moved: chunk headers are
 * serialized, the receiver validates every chunk (CRC), parity is really
 * computed and missing chunks are really decoded, and the result is only
 * successful if the final whole-message CRC and a byte comparison pass.
 * CPU time of encode/decode/receive processing is measured with the thread
 * CPU clock.  MODEL MODE skips the bytes (bitmaps only) for large sweeps.
 */
#ifndef SDR_NETSIM_H
#define SDR_NETSIM_H

#include "../common/sdr_common.h"
#include "../common/rng.h"
#include "../erasure_coding/ec.h"
#include "loss_model.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    double   bw_gbps;     /**< link bandwidth, Gbit/s                          */
    double   rtt_s;       /**< round-trip time, seconds                        */
    uint32_t mtu;         /**< packet payload bytes (loss granularity)         */
    double   alpha;       /**< RTO = (1+alpha)*RTT  (paper: RTO = 3 RTT)        */
    double   beta;        /**< FTO slack = beta*RTT (artifact model: 0.5)       */
    uint32_t hdr_bytes;   /**< per-chunk header bytes counted on the wire (0 = paper model) */
    /* CPU-in-the-loop model [EXT]: encode/decode rates in bytes of DATA per
     * second per core, and the number of cores used for coding.  If
     * ec_cores == 0 or a rate is 0, coding is assumed to be fully overlapped
     * (free), exactly as in the SDR-RDMA model.  Otherwise
     *   - parity of submessage s is available only when the (pipelined)
     *     encoder has processed submessages 0..s; the link waits for it;
     *   - a submessage that needs decoding completes decode_time later. */
    double   xor_enc_Bps, xor_dec_Bps, mds_enc_Bps, mds_dec_Bps;
    uint32_t ec_cores;
} sdr_net_params_t;

typedef enum {
    SDR_STRAT_NONE = 0, SDR_STRAT_SR_RTO = 1, SDR_STRAT_SR_NACK = 2, SDR_STRAT_EC = 3
} sdr_strat_kind_t;

typedef struct {
    sdr_strat_kind_t kind;
    sdr_ec_kind_t    ec;            /**< for SDR_STRAT_EC                       */
    uint32_t         k, m;          /**< EC(k,m)                                */
    int              fallback_nack; /**< EC fallback SR uses gap NACKs (1) or RTO only (0) */
    int              minimal_request; /**< [EXT] 1 = minimal NACK, 0 = paper (whole submessage) */
} sdr_strategy_t;

typedef struct {
    uint64_t msg_size;
    uint32_t chunk_size;
    int      data_mode;      /**< 1 = move & verify real bytes                  */
    double   corrupt_prob;   /**< data mode: P(delivered chunk has a flipped byte) */
    uint32_t msg_id;
} sdr_msg_params_t;

typedef struct {
    int      success;            /**< message delivered (and verified in data mode) */
    int      verified;           /**< data mode: final CRC + memcmp passed         */
    double   completion_s;       /**< virtual time until sender gets the final ACK */
    double   lossless_s;         /**< reference: data injection time + RTT          */
    uint32_t data_chunks;        /**< M                                             */
    uint32_t parity_chunks;      /**< P (EC only)                                   */
    uint32_t tx_chunks;          /**< all chunk transmissions                       */
    uint32_t retx_chunks;        /**< retransmissions (incl. EC fallback)           */
    uint64_t wire_bytes;         /**< all bytes put on the wire                     */
    uint64_t payload_bytes;      /**< message size                                  */
    uint64_t parity_bytes;       /**< parity bytes on the wire                      */
    uint64_t retx_bytes;         /**< retransmitted bytes on the wire               */
    uint32_t initial_lost;       /**< chunks lost/corrupted in the first pass       */
    uint32_t lost_total;         /**< all lost/corrupted transmissions              */
    uint32_t ec_recovered;       /**< data chunks rebuilt from parity               */
    uint32_t duplicates;         /**< duplicate deliveries at the receiver          */
    uint32_t rejected;           /**< deliveries rejected by integrity checks       */
    uint32_t rto_events, nack_events;
    int      fallback_used;      /**< EC: FTO-NACK or global timeout happened       */
    uint64_t cpu_encode_ns, cpu_decode_ns, cpu_rx_ns;
    uint64_t sim_wall_ns;        /**< real time spent simulating                    */
    uint64_t events;
    /* first-pass loss trace in transmission order (for the estimator) */
    uint32_t trace_len;
} sdr_msg_result_t;

/** Sensible defaults: 400 Gbit/s, 25 ms RTT, 4 KiB MTU, alpha=2, beta=0.5 (paper Sec. 5.2). */
void sdr_net_defaults(sdr_net_params_t *np);

/** Transmission time of `bytes` wire bytes. */
double sdr_tx_time(const sdr_net_params_t *np, uint64_t bytes);

/**
 * Simulate one message.  `trace` (capacity trace_cap, may be NULL) receives
 * one byte per first-pass transmission in wire order: 1 = lost, 0 = arrived.
 * Returns SDR_OK if the simulation ran (inspect res->success), or an error.
 */
int sdr_sim_message(const sdr_net_params_t *np, const sdr_msg_params_t *mp,
                    const sdr_strategy_t *st, sdr_loss_model_t *lm, sdr_rng_t *rng,
                    sdr_msg_result_t *res, uint8_t *trace, uint32_t trace_cap);

/** Short textual name, e.g. "sr_rto", "sr_nack", "ec_xor_32_8", "none". */
void sdr_strategy_name(const sdr_strategy_t *st, char *buf, size_t cap);
/** Parse "none|sr_rto|sr_nack|xor:K:M|mds:K:M". Returns 0 on success. */
int  sdr_strategy_parse(const char *s, sdr_strategy_t *st);

#ifdef __cplusplus
}
#endif
#endif /* SDR_NETSIM_H */
