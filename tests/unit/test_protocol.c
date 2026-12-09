/**
 * @file test_protocol.c
 * @brief Unit tests for Component A (chunking/integrity/reconstruction) and
 *        Component B (selective retransmission building blocks + transfer).
 */
#include "test_util.h"
#include "../../src/baseline/chunk_protocol.h"
#include "../../src/retransmission/selective_repeat.h"
#include "../../src/common/crc32.h"
#include "../../src/common/rng.h"

static uint8_t *make_data(size_t n, uint64_t seed)
{
    uint8_t *b = (uint8_t *)malloc(n);
    sdr_rng_t r; sdr_rng_seed(&r, seed);
    for (size_t i = 0; i < n; i++) b[i] = (uint8_t)sdr_rng_next(&r);
    return b;
}

TEST(header_roundtrip_and_corruption)
{
    sdr_chunk_hdr_t h = { SDR_MAGIC, SDR_PROTOCOL_VERSION, SDR_CF_LAST, 0, 42, 7, 8, 100, 12345678901ull, 4096, 0xAABBCCDD, 0x11223344, 0 };
    uint8_t w[SDR_HDR_BYTES], w2[SDR_HDR_BYTES];
    sdr_hdr_encode(&h, w);
    sdr_chunk_hdr_t g;
    CHECK_EQ(sdr_hdr_decode(w, &g), SDR_OK);
    CHECK_EQ(g.msg_id, 42); CHECK_EQ(g.chunk_id, 7); CHECK_EQ(g.total_chunks, 8);
    CHECK(g.msg_size == 12345678901ull); CHECK_EQ(g.payload_crc, 0xAABBCCDDu); CHECK_EQ(g.flags, SDR_CF_LAST);
    for (int byte = 0; byte < (int)SDR_HDR_BYTES; byte++) {   /* every single-byte corruption is caught */
        memcpy(w2, w, sizeof(w));
        w2[byte] ^= 0x10;
        CHECK(sdr_hdr_decode(w2, &g) != SDR_OK);
    }
}

TEST(geometry)
{
    CHECK_EQ(sdr_num_chunks(1, 64), 1);
    CHECK_EQ(sdr_num_chunks(4096, 4096), 1);
    CHECK_EQ(sdr_num_chunks(4097, 4096), 2);
    CHECK_EQ(sdr_chunk_len(4097, 4096, 1), 1);
    CHECK_EQ(sdr_chunk_len(4097, 4096, 2), 0);
    CHECK_EQ(sdr_num_chunks(0, 4096), 0);         /* invalid metadata */
    CHECK_EQ(sdr_num_chunks(100, 8), 0);          /* chunk below minimum */
}

TEST(reassembly_any_order_with_duplicates)
{
    const uint64_t n = 10 * 1000 + 17; const uint32_t cs = 1000;
    uint8_t *d = make_data(n, 1);
    sdr_tx_msg_t tx; sdr_rx_msg_t rx;
    CHECK_EQ(sdr_tx_init(&tx, 9, d, n, cs), SDR_OK);
    CHECK_EQ(sdr_rx_init(&rx, 9, n, cs), SDR_OK);
    CHECK_EQ(tx.n_chunks, 11);
    uint8_t hdr[SDR_HDR_BYTES];
    for (int pass = 0; pass < 2; pass++)                 /* second pass = all duplicates */
        for (int i = (int)tx.n_chunks - 1; i >= 0; i--) {  /* reverse order */
            sdr_tx_data_header(&tx, (uint32_t)i, pass ? SDR_CF_RETX : 0, hdr);
            int rc = sdr_rx_accept(&rx, hdr, d + (uint64_t)i * cs, sdr_chunk_len(n, cs, (uint32_t)i));
            CHECK_EQ(rc, pass ? SDR_DUPLICATE : SDR_OK);
            if (pass == 0 && i > 0) CHECK_EQ(sdr_rx_finalize(&rx), SDR_ERR_INCOMPLETE);  /* never early success */
        }
    CHECK_EQ(rx.duplicates, 11);
    CHECK_EQ(sdr_rx_finalize(&rx), SDR_OK);
    CHECK(memcmp(rx.buf, d, n) == 0);
    sdr_tx_free(&tx); sdr_rx_free(&rx); free(d);
}

TEST(integrity_and_invalid_metadata_rejected)
{
    const uint64_t n = 5000; const uint32_t cs = 1024;
    uint8_t *d = make_data(n, 2);
    sdr_tx_msg_t tx, other; sdr_rx_msg_t rx;
    sdr_tx_init(&tx, 1, d, n, cs);
    sdr_tx_init(&other, 2, d, n, cs);                   /* different message id */
    sdr_rx_init(&rx, 1, n, cs);
    uint8_t hdr[SDR_HDR_BYTES], bad[1024];
    /* corrupted payload */
    sdr_tx_data_header(&tx, 0, 0, hdr);
    memcpy(bad, d, cs); bad[100] ^= 1;
    CHECK_EQ(sdr_rx_accept(&rx, hdr, bad, cs), SDR_ERR_PAYLOAD_CRC);
    CHECK(!sdr_bitmap_test(&rx.bitmap, 0));             /* corrupted chunk == lost chunk */
    /* wrong message id */
    sdr_tx_data_header(&other, 0, 0, hdr);
    CHECK_EQ(sdr_rx_accept(&rx, hdr, d, cs), SDR_ERR_WRONG_MESSAGE);
    /* wrong payload length (last chunk is 904 bytes) */
    sdr_tx_data_header(&tx, 4, 0, hdr);
    CHECK_EQ(sdr_rx_accept(&rx, hdr, d + 4 * cs, cs), SDR_ERR_BAD_LENGTH);
    CHECK_EQ(sdr_rx_accept(&rx, hdr, d + 4 * cs, 904), SDR_OK);
    /* out-of-range chunk id and inconsistent geometry, crafted with a valid header CRC */
    sdr_chunk_hdr_t h; sdr_hdr_decode(hdr, &h);
    h.chunk_id = 99; sdr_hdr_encode(&h, hdr);
    CHECK_EQ(sdr_rx_accept(&rx, hdr, d, 904), SDR_ERR_OUT_OF_RANGE);
    h.chunk_id = 1; h.total_chunks = 6; sdr_hdr_encode(&h, hdr);
    CHECK_EQ(sdr_rx_accept(&rx, hdr, d, 904), SDR_ERR_BAD_LENGTH);
    /* parity chunk is not data */
    sdr_tx_parity_header(&tx, 0, d, cs, hdr);
    CHECK_EQ(sdr_rx_accept(&rx, hdr, d, cs), SDR_ERR_INVALID_ARG);
    CHECK(rx.rejected >= 6);
    CHECK_EQ(rx.accepted, 1);
    sdr_tx_free(&tx); sdr_tx_free(&other); sdr_rx_free(&rx); free(d);
}

TEST(message_crc_catches_bad_reconstruction)
{
    const uint64_t n = 4096; const uint32_t cs = 1024;
    uint8_t *d = make_data(n, 3);
    sdr_tx_msg_t tx; sdr_rx_msg_t rx;
    sdr_tx_init(&tx, 5, d, n, cs); sdr_rx_init(&rx, 5, n, cs);
    uint8_t hdr[SDR_HDR_BYTES];
    for (uint32_t i = 0; i < 3; i++) { sdr_tx_data_header(&tx, i, 0, hdr); sdr_rx_accept(&rx, hdr, d + i * cs, cs); }
    uint8_t wrong[1024]; memset(wrong, 0x42, sizeof(wrong));   /* a buggy "decoder" installs garbage */
    CHECK_EQ(sdr_rx_install_recovered(&rx, 3, wrong), SDR_OK);
    CHECK(sdr_rx_complete(&rx));
    CHECK_EQ(sdr_rx_finalize(&rx), SDR_ERR_MESSAGE_CRC);       /* NOT reported as success */
    sdr_tx_free(&tx); sdr_rx_free(&rx); free(d);
}

TEST(receive_table_multiple_ids_and_stale)
{
    const uint64_t n = 3000; const uint32_t cs = 1000;
    uint8_t *a = make_data(n, 10), *b = make_data(n, 11);
    sdr_tx_msg_t ta, tb; sdr_tx_init(&ta, 100, a, n, cs); sdr_tx_init(&tb, 200, b, n, cs);
    sdr_rx_table_t t; CHECK_EQ(sdr_rx_table_init(&t, 2), SDR_OK);
    CHECK(sdr_rx_table_post(&t, 100, n, cs) >= 0);
    CHECK(sdr_rx_table_post(&t, 200, n, cs) >= 0);
    CHECK_EQ(sdr_rx_table_post(&t, 300, n, cs), SDR_ERR_TABLE_FULL);
    uint8_t hdr[SDR_HDR_BYTES];
    for (uint32_t i = 0; i < 3; i++) {                  /* interleave two messages */
        sdr_tx_data_header(&tb, i, 0, hdr); CHECK_EQ(sdr_rx_table_deliver(&t, hdr, b + i * cs, cs), SDR_OK);
        sdr_tx_data_header(&ta, i, 0, hdr); CHECK_EQ(sdr_rx_table_deliver(&t, hdr, a + i * cs, cs), SDR_OK);
    }
    sdr_rx_msg_t *ra = sdr_rx_table_find(&t, 100), *rb = sdr_rx_table_find(&t, 200);
    CHECK_EQ(sdr_rx_finalize(ra), SDR_OK); CHECK_EQ(sdr_rx_finalize(rb), SDR_OK);
    CHECK(memcmp(ra->buf, a, n) == 0 && memcmp(rb->buf, b, n) == 0);
    CHECK_EQ(sdr_rx_table_release(&t, 100), SDR_OK);
    sdr_tx_data_header(&ta, 0, SDR_CF_RETX, hdr);        /* late packet of a completed message */
    CHECK_EQ(sdr_rx_table_deliver(&t, hdr, a, cs), SDR_ERR_STALE);
    CHECK_EQ(t.stale_drops, 1);
    CHECK(sdr_rx_table_post(&t, 300, n, cs) >= 0);       /* slot reused */
    sdr_rx_table_free(&t); sdr_tx_free(&ta); sdr_tx_free(&tb); free(a); free(b);
}

TEST(sack_encoding)
{
    sdr_bitmap_t bm; sdr_bitmap_init(&bm, 300);
    for (uint32_t i = 0; i < 300; i++) if (i != 10 && i != 12 && i != 280) sdr_bitmap_set(&bm, i);
    sdr_sack_t ack; sdr_sack_build(&bm, &ack);
    CHECK_EQ(ack.cum_ack, 10);
    CHECK(sdr_sack_acked(&ack, 9) && !sdr_sack_acked(&ack, 10) && sdr_sack_acked(&ack, 11) && !sdr_sack_acked(&ack, 12));
    CHECK(sdr_sack_acked(&ack, 265));
    CHECK(!sdr_sack_acked(&ack, 280));                   /* beyond the 256-bit window: unknown */
    uint32_t miss[4];
    CHECK_EQ(sdr_sr_missing(&bm, 0, 300, miss, 4), 3);
    sdr_bitmap_free(&bm);
}

/* deterministic channel: drop chunk ids in a list on the first `drop_attempts` attempts */
typedef struct { const uint32_t *ids; int n; uint32_t drop_attempts; int corrupt_id; } chan_t;
static int chan(void *u, uint32_t id, uint32_t att)
{
    chan_t *c = (chan_t *)u;
    if ((int)id == c->corrupt_id && att == 0) return 2;
    for (int i = 0; i < c->n; i++) if (c->ids[i] == id && att < c->drop_attempts) return 1;
    return 0;
}

TEST(selective_repeat_resends_only_missing)
{
    const uint64_t n = 64 * 1024 + 5; const uint32_t cs = 4096;
    uint8_t *d = make_data(n, 4), *out = (uint8_t *)malloc(n);
    const uint32_t ids[] = { 0, 3, 16 };
    chan_t c = { ids, 3, 2, 7 };                         /* 3 chunks lost twice, chunk 7 corrupted once */
    sdr_sr_stats_t st;
    CHECK_EQ(sdr_sr_transfer(d, n, cs, 1, chan, &c, 10, out, &st), SDR_OK);
    CHECK(memcmp(out, d, n) == 0);
    CHECK_EQ(st.rounds, 2);
    CHECK_EQ(st.chunks_retx, 3 + 1 + 3);                 /* round1: 0,3,7,16 ; round2: 0,3,16 */
    CHECK_EQ(st.chunks_sent, 17 + 7);
    CHECK_EQ(st.corrupted, 1);
    chan_t never = { ids, 3, 1000, -1 };                 /* chunks never get through */
    CHECK_EQ(sdr_sr_transfer(d, n, cs, 2, chan, &never, 5, out, &st), SDR_ERR_INCOMPLETE);
    free(d); free(out);
}

int main(void)
{
    RUN(header_roundtrip_and_corruption);
    RUN(geometry);
    RUN(reassembly_any_order_with_duplicates);
    RUN(integrity_and_invalid_metadata_rejected);
    RUN(message_crc_catches_bad_reconstruction);
    RUN(receive_table_multiple_ids_and_stale);
    RUN(sack_encoding);
    RUN(selective_repeat_resends_only_missing);
    return test_summary("unit/protocol");
}
