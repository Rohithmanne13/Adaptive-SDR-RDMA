/**
 * @file selective_repeat.c
 * @brief Selective-repeat building blocks and untimed reference transfer.
 */
#include "selective_repeat.h"
#include <stdlib.h>
#include <string.h>

uint32_t sdr_sr_missing(const sdr_bitmap_t *bm, uint32_t from, uint32_t to,
                        uint32_t *out, uint32_t max)
{
    return sdr_bitmap_missing(bm, from, to, out, max);
}

void sdr_sack_build(const sdr_bitmap_t *bm, sdr_sack_t *ack)
{
    memset(ack, 0, sizeof(*ack));
    uint32_t c = 0;
    while (c < bm->nbits && sdr_bitmap_test(bm, c)) c++;
    ack->cum_ack = c;
    uint32_t cap = SDR_SACK_WORDS * 64u;
    uint32_t n = bm->nbits - c < cap ? bm->nbits - c : cap;
    ack->nbits = n;
    for (uint32_t b = 0; b < n; b++)
        if (sdr_bitmap_test(bm, c + b)) ack->sel[b >> 6] |= 1ull << (b & 63u);
}

bool sdr_sack_acked(const sdr_sack_t *ack, uint32_t i)
{
    if (i < ack->cum_ack) return true;
    uint32_t b = i - ack->cum_ack;
    if (b >= ack->nbits) return false;
    return (ack->sel[b >> 6] >> (b & 63u)) & 1u;
}

/* Send one data chunk through the channel into rx. */
static void send_one(const sdr_tx_msg_t *tx, sdr_rx_msg_t *rx, uint32_t i, uint32_t attempt,
                     sdr_channel_fn ch, void *user, uint8_t *scratch, sdr_sr_stats_t *st)
{
    uint8_t hdr[SDR_HDR_BYTES];
    sdr_tx_data_header(tx, i, attempt ? SDR_CF_RETX : 0, hdr);
    uint32_t len = sdr_chunk_len(tx->msg_size, tx->chunk_size, i);
    const uint8_t *payload = tx->data + (uint64_t)i * tx->chunk_size;
    st->chunks_sent++;
    if (attempt) st->chunks_retx++;
    st->bytes_sent += SDR_HDR_BYTES + len;
    int action = ch ? ch(user, i, attempt) : 0;
    if (action == 1) { st->dropped++; return; }
    if (action == 2) {
        memcpy(scratch, payload, len);
        scratch[len / 2] ^= 0x5Au;               /* flip bits in flight */
        if (sdr_rx_accept(rx, hdr, scratch, len) == SDR_ERR_PAYLOAD_CRC) st->corrupted++;
        return;
    }
    (void)sdr_rx_accept(rx, hdr, payload, len);
}

int sdr_sr_transfer(const uint8_t *data, uint64_t msg_size, uint32_t chunk_size,
                    uint32_t msg_id, sdr_channel_fn ch, void *user, uint32_t max_rounds,
                    uint8_t *rx_out_buf, sdr_sr_stats_t *stats)
{
    sdr_sr_stats_t local;
    sdr_sr_stats_t *st = stats ? stats : &local;
    memset(st, 0, sizeof(*st));
    st->final_status = SDR_ERR_INCOMPLETE;
    if (!data || !rx_out_buf) return SDR_ERR_INVALID_ARG;

    sdr_tx_msg_t tx; sdr_rx_msg_t rx;
    int rc = sdr_tx_init(&tx, msg_id, data, msg_size, chunk_size);
    if (rc != SDR_OK) return rc;
    rc = sdr_rx_init(&rx, msg_id, msg_size, chunk_size);
    if (rc != SDR_OK) { sdr_tx_free(&tx); return rc; }

    uint32_t *missing = (uint32_t *)malloc((size_t)tx.n_chunks * sizeof(uint32_t));
    uint8_t  *scratch = (uint8_t *)malloc(chunk_size);
    if (!missing || !scratch) { rc = SDR_ERR_NOMEM; goto done; }

    /* (1)-(3): first pass, every chunk once */
    for (uint32_t i = 0; i < tx.n_chunks; i++) send_one(&tx, &rx, i, 0, ch, user, scratch, st);

    /* (4)-(6): request only the missing chunks until complete */
    for (uint32_t r = 1; !sdr_rx_complete(&rx) && r <= max_rounds; r++) {
        uint32_t nm = sdr_sr_missing(&rx.bitmap, 0, rx.n_chunks, missing, rx.n_chunks);
        st->rounds++;
        for (uint32_t q = 0; q < nm; q++) send_one(&tx, &rx, missing[q], r, ch, user, scratch, st);
    }

    /* (7): reconstruct + verify end to end */
    rc = sdr_rx_finalize(&rx);
    st->final_status = rc;
    if (rc == SDR_OK) memcpy(rx_out_buf, rx.buf, (size_t)msg_size);

done:
    free(missing); free(scratch);
    sdr_rx_free(&rx); sdr_tx_free(&tx);
    return rc;
}
