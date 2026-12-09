/**
 * @file chunk_protocol.h
 * @brief Component A — baseline message chunking, integrity checking and
 *        reconstruction (explicit application-level protocol).
 *
 * A message of `msg_size` bytes is split into n = ceil(msg_size/chunk_size)
 * data chunks (the last one may be shorter).  Every chunk travels with a
 * fixed 48-byte little-endian header:
 *
 *   off size field         meaning
 *   ---- ---- ------------  -------------------------------------------------
 *    0    4   magic         SDR_MAGIC ("SDR1")
 *    4    1   version       SDR_PROTOCOL_VERSION
 *    5    1   flags         SDR_CF_PARITY | SDR_CF_RETX | SDR_CF_LAST
 *    6    2   reserved      must be 0
 *    8    4   msg_id        message identifier (sequence information)
 *   12    4   chunk_id      data index (0..n-1) or global parity index
 *   16    4   total_chunks  n (number of DATA chunks in the message)
 *   20    4   payload_len   bytes of payload that follow the header
 *   24    8   msg_size      total message size in bytes
 *   32    4   chunk_size    nominal chunk size in bytes
 *   36    4   payload_crc   CRC-32 of the payload bytes
 *   40    4   msg_crc       CRC-32 of the whole message (end-to-end check)
 *   44    4   header_crc    CRC-32 of header bytes [0, 44)
 *
 * Correctness rules enforced by the receiver (sdr_rx_accept):
 *   1. A chunk is accepted only if magic, version, header CRC, message id,
 *      geometry (n, msg_size, chunk_size), index range, payload length and
 *      payload CRC are all valid — otherwise it is rejected and NOT marked
 *      in the bitmap (a corrupted chunk is treated exactly like a lost one).
 *   2. Duplicates never overwrite already-accepted data (idempotent).
 *   3. A message is reported successful only by sdr_rx_finalize(), which
 *      requires a full bitmap AND a matching whole-message CRC.  Incomplete
 *      or corrupted messages can therefore never be returned as success.
 *
 * Wire format is explicit (byte-by-byte encoding), so it is independent of
 * struct padding and host endianness.
 */
#ifndef SDR_CHUNK_PROTOCOL_H
#define SDR_CHUNK_PROTOCOL_H

#include "../common/sdr_common.h"
#include "../common/bitmap.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SDR_HDR_BYTES   48u

#define SDR_CF_PARITY   0x01u  /**< payload is erasure-coding parity        */
#define SDR_CF_RETX     0x02u  /**< chunk is a retransmission               */
#define SDR_CF_LAST     0x04u  /**< last data chunk of the message          */

/** Positive (non-error) result: chunk was valid but already present. */
#define SDR_DUPLICATE   1

/** Decoded (host-order) chunk header. */
typedef struct {
    uint32_t magic;
    uint8_t  version;
    uint8_t  flags;
    uint16_t reserved;
    uint32_t msg_id;
    uint32_t chunk_id;
    uint32_t total_chunks;
    uint32_t payload_len;
    uint64_t msg_size;
    uint32_t chunk_size;
    uint32_t payload_crc;
    uint32_t msg_crc;
    uint32_t header_crc;     /**< filled by sdr_hdr_encode / checked by decode */
} sdr_chunk_hdr_t;

/** Serialize h into out[48]; computes and stores header_crc. */
void sdr_hdr_encode(const sdr_chunk_hdr_t *h, uint8_t out[SDR_HDR_BYTES]);

/**
 * Parse and validate magic, version, reserved field and header CRC.
 * Returns SDR_OK or SDR_ERR_BAD_MAGIC / SDR_ERR_BAD_VERSION / SDR_ERR_HEADER_CRC.
 */
int sdr_hdr_decode(const uint8_t in[SDR_HDR_BYTES], sdr_chunk_hdr_t *h);

/** Number of data chunks for a message (0 on invalid geometry). */
uint32_t sdr_num_chunks(uint64_t msg_size, uint32_t chunk_size);
/** Payload length of data chunk i (last chunk may be shorter). */
uint32_t sdr_chunk_len(uint64_t msg_size, uint32_t chunk_size, uint32_t i);

/* ------------------------------------------------------------------------
 * Sender side
 * --------------------------------------------------------------------- */

/** Sender-side message descriptor. The data buffer is borrowed, not owned. */
typedef struct {
    const uint8_t *data;
    uint64_t       msg_size;
    uint32_t       chunk_size;
    uint32_t       n_chunks;
    uint32_t       msg_id;
    uint32_t       msg_crc;
    uint32_t      *chunk_crc;   /**< pre-computed CRC of every data chunk */
} sdr_tx_msg_t;

/** Validate geometry, compute message and per-chunk CRCs. */
int  sdr_tx_init(sdr_tx_msg_t *tx, uint32_t msg_id, const uint8_t *data,
                 uint64_t msg_size, uint32_t chunk_size);
void sdr_tx_free(sdr_tx_msg_t *tx);

/** Build the serialized header for data chunk i. `extra_flags` may add SDR_CF_RETX. */
int  sdr_tx_data_header(const sdr_tx_msg_t *tx, uint32_t i, uint8_t extra_flags,
                        uint8_t out[SDR_HDR_BYTES]);

/** Build the header for a parity chunk with global parity index pidx. */
void sdr_tx_parity_header(const sdr_tx_msg_t *tx, uint32_t pidx, const uint8_t *payload,
                          uint32_t len, uint8_t out[SDR_HDR_BYTES]);

/* ------------------------------------------------------------------------
 * Receiver side (one posted receive buffer)
 * --------------------------------------------------------------------- */

typedef struct {
    uint32_t   msg_id;
    uint64_t   msg_size;
    uint32_t   chunk_size;
    uint32_t   n_chunks;
    uint32_t   msg_crc;        /**< learned from first valid chunk */
    bool       msg_crc_known;
    uint8_t   *buf;            /**< n_chunks*chunk_size bytes, zero padded */
    sdr_bitmap_t bitmap;       /**< bit i == chunk i present & verified    */

    /* statistics */
    uint32_t   accepted;
    uint32_t   duplicates;
    uint32_t   recovered;      /**< chunks installed by the EC decoder      */
    uint32_t   rejected;       /**< chunks that failed any validation       */
    int        last_reject;    /**< status code of most recent rejection    */
    bool       finalized;
} sdr_rx_msg_t;

/** "Post a receive buffer" for a message whose size is known in advance. */
int  sdr_rx_init(sdr_rx_msg_t *rx, uint32_t msg_id, uint64_t msg_size, uint32_t chunk_size);
void sdr_rx_free(sdr_rx_msg_t *rx);

/**
 * Deliver one DATA chunk (serialized header + payload).
 * Returns SDR_OK (newly accepted), SDR_DUPLICATE, or a negative error.
 * Parity chunks are rejected here with SDR_ERR_INVALID_ARG; they are
 * handled by the erasure-coding layer.
 */
int  sdr_rx_accept(sdr_rx_msg_t *rx, const uint8_t hdr[SDR_HDR_BYTES],
                   const uint8_t *payload, uint32_t len);

/**
 * Install a chunk reconstructed by the erasure decoder (no header).
 * Does not overwrite a chunk that is already present.
 */
int  sdr_rx_install_recovered(sdr_rx_msg_t *rx, uint32_t chunk_id, const uint8_t *data);

/**
 * Learn/validate message metadata from an authenticated (header-CRC checked)
 * PARITY chunk header: geometry must match the posted buffer, and the
 * end-to-end message CRC is recorded if no data chunk has delivered it yet
 * (needed when every data chunk of a message is rebuilt from parity).
 */
int  sdr_rx_note_parity_header(sdr_rx_msg_t *rx, const sdr_chunk_hdr_t *h);

/**
 * Mark chunk_id as present after the erasure decoder already wrote the
 * reconstructed bytes in place (into sdr_rx_chunk_ptr()).  Re-zeroes the
 * padding of a short last chunk.  Returns SDR_OK or SDR_DUPLICATE.
 */
int  sdr_rx_mark_recovered(sdr_rx_msg_t *rx, uint32_t chunk_id);

/** Pointer to the (padded) storage of chunk i inside the receive buffer. */
static inline uint8_t *sdr_rx_chunk_ptr(sdr_rx_msg_t *rx, uint32_t i)
{
    return rx->buf + (uint64_t)i * rx->chunk_size;
}

static inline bool sdr_rx_complete(const sdr_rx_msg_t *rx) { return sdr_bitmap_full(&rx->bitmap); }

/**
 * Final end-to-end check.  Returns SDR_OK only if all chunks are present
 * and CRC-32(buf[0, msg_size)) equals the sender's msg_crc.
 */
int  sdr_rx_finalize(sdr_rx_msg_t *rx);

/* ------------------------------------------------------------------------
 * Receive table: several concurrently posted messages (multiple msg ids).
 * A chunk for a message id that is not posted (e.g. a late packet for an
 * already completed message) is rejected with SDR_ERR_STALE — the software
 * analogue of SDR-RDMA's NULL-mkey / generation protection (paper Sec. 3.3).
 * --------------------------------------------------------------------- */

typedef struct {
    bool          in_use;
    uint32_t      generation;
    sdr_rx_msg_t  rx;
} sdr_rx_slot_t;

typedef struct {
    sdr_rx_slot_t *slots;
    uint32_t       nslots;
    uint32_t       stale_drops;
} sdr_rx_table_t;

int  sdr_rx_table_init(sdr_rx_table_t *t, uint32_t nslots);
void sdr_rx_table_free(sdr_rx_table_t *t);
/** Post a receive; returns slot index >= 0 or SDR_ERR_TABLE_FULL / other error. */
int  sdr_rx_table_post(sdr_rx_table_t *t, uint32_t msg_id, uint64_t msg_size, uint32_t chunk_size);
/** Route a chunk to its posted message.  Same return codes as sdr_rx_accept plus SDR_ERR_STALE. */
int  sdr_rx_table_deliver(sdr_rx_table_t *t, const uint8_t hdr[SDR_HDR_BYTES],
                          const uint8_t *payload, uint32_t len);
/** Look up a posted message by id (NULL if not posted). */
sdr_rx_msg_t *sdr_rx_table_find(sdr_rx_table_t *t, uint32_t msg_id);
/** Complete/release a posted message; later chunks for it become stale. */
int  sdr_rx_table_release(sdr_rx_table_t *t, uint32_t msg_id);

#ifdef __cplusplus
}
#endif
#endif /* SDR_CHUNK_PROTOCOL_H */
