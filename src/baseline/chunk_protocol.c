/**
 * @file chunk_protocol.c
 * @brief Component A implementation: chunk header (de)serialization, sender
 *        descriptor, receiver reassembly with bitmap, receive table.
 */
#include "chunk_protocol.h"
#include "../common/crc32.h"
#include <stdlib.h>
#include <string.h>

/* ---------------- little-endian helpers ---------------- */
static void put32(uint8_t *p, uint32_t v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); p[2]=(uint8_t)(v>>16); p[3]=(uint8_t)(v>>24); }
static void put16(uint8_t *p, uint16_t v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); }
static void put64(uint8_t *p, uint64_t v) { put32(p, (uint32_t)v); put32(p + 4, (uint32_t)(v >> 32)); }
static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24); }
static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint64_t get64(const uint8_t *p) { return (uint64_t)get32(p) | ((uint64_t)get32(p + 4) << 32); }

void sdr_hdr_encode(const sdr_chunk_hdr_t *h, uint8_t out[SDR_HDR_BYTES])
{
    put32(out + 0,  h->magic);
    out[4] = h->version;
    out[5] = h->flags;
    put16(out + 6,  h->reserved);
    put32(out + 8,  h->msg_id);
    put32(out + 12, h->chunk_id);
    put32(out + 16, h->total_chunks);
    put32(out + 20, h->payload_len);
    put64(out + 24, h->msg_size);
    put32(out + 32, h->chunk_size);
    put32(out + 36, h->payload_crc);
    put32(out + 40, h->msg_crc);
    put32(out + 44, sdr_crc32(out, 44));
}

int sdr_hdr_decode(const uint8_t in[SDR_HDR_BYTES], sdr_chunk_hdr_t *h)
{
    if (!in || !h) return SDR_ERR_INVALID_ARG;
    h->magic        = get32(in + 0);
    h->version      = in[4];
    h->flags        = in[5];
    h->reserved     = get16(in + 6);
    h->msg_id       = get32(in + 8);
    h->chunk_id     = get32(in + 12);
    h->total_chunks = get32(in + 16);
    h->payload_len  = get32(in + 20);
    h->msg_size     = get64(in + 24);
    h->chunk_size   = get32(in + 32);
    h->payload_crc  = get32(in + 36);
    h->msg_crc      = get32(in + 40);
    h->header_crc   = get32(in + 44);
    if (h->magic != SDR_MAGIC)              return SDR_ERR_BAD_MAGIC;
    if (h->version != SDR_PROTOCOL_VERSION) return SDR_ERR_BAD_VERSION;
    if (sdr_crc32(in, 44) != h->header_crc) return SDR_ERR_HEADER_CRC;
    if (h->reserved != 0)                   return SDR_ERR_BAD_VERSION;
    return SDR_OK;
}

uint32_t sdr_num_chunks(uint64_t msg_size, uint32_t chunk_size)
{
    if (msg_size == 0 || msg_size > SDR_MAX_MESSAGE_BYTES) return 0;
    if (chunk_size < SDR_MIN_CHUNK_BYTES || chunk_size > SDR_MAX_CHUNK_BYTES) return 0;
    uint64_t n = sdr_ceil_div_u64(msg_size, chunk_size);
    if (n > SDR_MAX_CHUNKS) return 0;
    return (uint32_t)n;
}

uint32_t sdr_chunk_len(uint64_t msg_size, uint32_t chunk_size, uint32_t i)
{
    uint64_t off = (uint64_t)i * chunk_size;
    if (off >= msg_size) return 0;
    uint64_t rem = msg_size - off;
    return rem < chunk_size ? (uint32_t)rem : chunk_size;
}

/* ---------------- sender ---------------- */

int sdr_tx_init(sdr_tx_msg_t *tx, uint32_t msg_id, const uint8_t *data,
                uint64_t msg_size, uint32_t chunk_size)
{
    if (!tx || !data) return SDR_ERR_INVALID_ARG;
    memset(tx, 0, sizeof(*tx));
    uint32_t n = sdr_num_chunks(msg_size, chunk_size);
    if (n == 0) return SDR_ERR_INVALID_ARG;
    tx->chunk_crc = (uint32_t *)malloc((size_t)n * sizeof(uint32_t));
    if (!tx->chunk_crc) return SDR_ERR_NOMEM;
    tx->data = data; tx->msg_size = msg_size; tx->chunk_size = chunk_size;
    tx->n_chunks = n; tx->msg_id = msg_id;
    tx->msg_crc = sdr_crc32(data, (size_t)msg_size);
    for (uint32_t i = 0; i < n; i++)
        tx->chunk_crc[i] = sdr_crc32(data + (uint64_t)i * chunk_size, sdr_chunk_len(msg_size, chunk_size, i));
    return SDR_OK;
}

void sdr_tx_free(sdr_tx_msg_t *tx)
{
    if (!tx) return;
    free(tx->chunk_crc);
    tx->chunk_crc = NULL;
}

static void fill_common(const sdr_tx_msg_t *tx, sdr_chunk_hdr_t *h)
{
    memset(h, 0, sizeof(*h));
    h->magic = SDR_MAGIC; h->version = SDR_PROTOCOL_VERSION;
    h->msg_id = tx->msg_id; h->total_chunks = tx->n_chunks;
    h->msg_size = tx->msg_size; h->chunk_size = tx->chunk_size;
    h->msg_crc = tx->msg_crc;
}

int sdr_tx_data_header(const sdr_tx_msg_t *tx, uint32_t i, uint8_t extra_flags,
                       uint8_t out[SDR_HDR_BYTES])
{
    if (!tx || i >= tx->n_chunks) return SDR_ERR_OUT_OF_RANGE;
    sdr_chunk_hdr_t h;
    fill_common(tx, &h);
    h.flags = (uint8_t)(extra_flags & SDR_CF_RETX);
    if (i == tx->n_chunks - 1) h.flags |= SDR_CF_LAST;
    h.chunk_id = i;
    h.payload_len = sdr_chunk_len(tx->msg_size, tx->chunk_size, i);
    h.payload_crc = tx->chunk_crc[i];
    sdr_hdr_encode(&h, out);
    return SDR_OK;
}

void sdr_tx_parity_header(const sdr_tx_msg_t *tx, uint32_t pidx, const uint8_t *payload,
                          uint32_t len, uint8_t out[SDR_HDR_BYTES])
{
    sdr_chunk_hdr_t h;
    fill_common(tx, &h);
    h.flags = SDR_CF_PARITY;
    h.chunk_id = pidx;
    h.payload_len = len;
    h.payload_crc = sdr_crc32(payload, len);
    sdr_hdr_encode(&h, out);
}

/* ---------------- receiver ---------------- */

int sdr_rx_init(sdr_rx_msg_t *rx, uint32_t msg_id, uint64_t msg_size, uint32_t chunk_size)
{
    if (!rx) return SDR_ERR_INVALID_ARG;
    memset(rx, 0, sizeof(*rx));
    uint32_t n = sdr_num_chunks(msg_size, chunk_size);
    if (n == 0) return SDR_ERR_INVALID_ARG;
    rx->buf = (uint8_t *)calloc((size_t)n, chunk_size);
    if (!rx->buf) return SDR_ERR_NOMEM;
    if (sdr_bitmap_init(&rx->bitmap, n) != 0) { free(rx->buf); rx->buf = NULL; return SDR_ERR_NOMEM; }
    rx->msg_id = msg_id; rx->msg_size = msg_size; rx->chunk_size = chunk_size; rx->n_chunks = n;
    return SDR_OK;
}

void sdr_rx_free(sdr_rx_msg_t *rx)
{
    if (!rx) return;
    free(rx->buf); rx->buf = NULL;
    sdr_bitmap_free(&rx->bitmap);
}

static int reject(sdr_rx_msg_t *rx, int code) { rx->rejected++; rx->last_reject = code; return code; }

int sdr_rx_accept(sdr_rx_msg_t *rx, const uint8_t hdr[SDR_HDR_BYTES],
                  const uint8_t *payload, uint32_t len)
{
    if (!rx || !rx->buf || !hdr) return SDR_ERR_INVALID_ARG;
    sdr_chunk_hdr_t h;
    int st = sdr_hdr_decode(hdr, &h);
    if (st != SDR_OK) return reject(rx, st);
    if (h.flags & SDR_CF_PARITY)                     return reject(rx, SDR_ERR_INVALID_ARG);
    if (h.msg_id != rx->msg_id)                      return reject(rx, SDR_ERR_WRONG_MESSAGE);
    if (h.total_chunks != rx->n_chunks || h.msg_size != rx->msg_size ||
        h.chunk_size != rx->chunk_size)              return reject(rx, SDR_ERR_BAD_LENGTH);
    if (h.chunk_id >= rx->n_chunks)                  return reject(rx, SDR_ERR_OUT_OF_RANGE);
    uint32_t expect = sdr_chunk_len(rx->msg_size, rx->chunk_size, h.chunk_id);
    if (h.payload_len != expect || len != expect || !payload) return reject(rx, SDR_ERR_BAD_LENGTH);
    if (sdr_crc32(payload, len) != h.payload_crc)    return reject(rx, SDR_ERR_PAYLOAD_CRC);
    if (rx->msg_crc_known && h.msg_crc != rx->msg_crc) return reject(rx, SDR_ERR_MESSAGE_CRC);
    if (rx->finalized)                               return reject(rx, SDR_ERR_ALREADY_DONE);
    if (sdr_bitmap_test(&rx->bitmap, h.chunk_id)) { rx->duplicates++; return SDR_DUPLICATE; }
    if (!rx->msg_crc_known) { rx->msg_crc = h.msg_crc; rx->msg_crc_known = true; }
    memcpy(sdr_rx_chunk_ptr(rx, h.chunk_id), payload, len);
    sdr_bitmap_set(&rx->bitmap, h.chunk_id);
    rx->accepted++;
    return SDR_OK;
}

int sdr_rx_install_recovered(sdr_rx_msg_t *rx, uint32_t chunk_id, const uint8_t *data)
{
    if (!rx || !data) return SDR_ERR_INVALID_ARG;
    if (chunk_id >= rx->n_chunks) return SDR_ERR_OUT_OF_RANGE;
    if (sdr_bitmap_test(&rx->bitmap, chunk_id)) { rx->duplicates++; return SDR_DUPLICATE; }
    uint32_t len = sdr_chunk_len(rx->msg_size, rx->chunk_size, chunk_id);
    uint8_t *dst = sdr_rx_chunk_ptr(rx, chunk_id);
    memcpy(dst, data, len);
    if (len < rx->chunk_size) memset(dst + len, 0, rx->chunk_size - len); /* keep padding zero */
    sdr_bitmap_set(&rx->bitmap, chunk_id);
    rx->recovered++;
    return SDR_OK;
}

int sdr_rx_note_parity_header(sdr_rx_msg_t *rx, const sdr_chunk_hdr_t *h)
{
    if (!rx || !h) return SDR_ERR_INVALID_ARG;
    if (!(h->flags & SDR_CF_PARITY)) return SDR_ERR_INVALID_ARG;
    if (h->msg_id != rx->msg_id) return SDR_ERR_WRONG_MESSAGE;
    if (h->total_chunks != rx->n_chunks || h->msg_size != rx->msg_size || h->chunk_size != rx->chunk_size)
        return SDR_ERR_BAD_LENGTH;
    if (rx->msg_crc_known && h->msg_crc != rx->msg_crc) return SDR_ERR_MESSAGE_CRC;
    if (!rx->msg_crc_known) { rx->msg_crc = h->msg_crc; rx->msg_crc_known = true; }
    return SDR_OK;
}

int sdr_rx_mark_recovered(sdr_rx_msg_t *rx, uint32_t chunk_id)
{
    if (!rx) return SDR_ERR_INVALID_ARG;
    if (chunk_id >= rx->n_chunks) return SDR_ERR_OUT_OF_RANGE;
    if (sdr_bitmap_test(&rx->bitmap, chunk_id)) { rx->duplicates++; return SDR_DUPLICATE; }
    uint32_t len = sdr_chunk_len(rx->msg_size, rx->chunk_size, chunk_id);
    if (len < rx->chunk_size) memset(sdr_rx_chunk_ptr(rx, chunk_id) + len, 0, rx->chunk_size - len);
    sdr_bitmap_set(&rx->bitmap, chunk_id);
    rx->recovered++;
    return SDR_OK;
}

int sdr_rx_finalize(sdr_rx_msg_t *rx)
{
    if (!rx || !rx->buf) return SDR_ERR_INVALID_ARG;
    if (!sdr_rx_complete(rx)) return SDR_ERR_INCOMPLETE;
    if (!rx->msg_crc_known) return SDR_ERR_MESSAGE_CRC; /* nothing authentic was ever received */
    if (sdr_crc32(rx->buf, (size_t)rx->msg_size) != rx->msg_crc) return SDR_ERR_MESSAGE_CRC;
    rx->finalized = true;
    return SDR_OK;
}

/* ---------------- receive table ---------------- */

int sdr_rx_table_init(sdr_rx_table_t *t, uint32_t nslots)
{
    if (!t || nslots == 0) return SDR_ERR_INVALID_ARG;
    t->slots = (sdr_rx_slot_t *)calloc(nslots, sizeof(sdr_rx_slot_t));
    if (!t->slots) return SDR_ERR_NOMEM;
    t->nslots = nslots; t->stale_drops = 0;
    return SDR_OK;
}

void sdr_rx_table_free(sdr_rx_table_t *t)
{
    if (!t || !t->slots) return;
    for (uint32_t i = 0; i < t->nslots; i++)
        if (t->slots[i].in_use) sdr_rx_free(&t->slots[i].rx);
    free(t->slots); t->slots = NULL; t->nslots = 0;
}

sdr_rx_msg_t *sdr_rx_table_find(sdr_rx_table_t *t, uint32_t msg_id)
{
    if (!t || !t->slots) return NULL;
    for (uint32_t i = 0; i < t->nslots; i++)
        if (t->slots[i].in_use && t->slots[i].rx.msg_id == msg_id) return &t->slots[i].rx;
    return NULL;
}

int sdr_rx_table_post(sdr_rx_table_t *t, uint32_t msg_id, uint64_t msg_size, uint32_t chunk_size)
{
    if (!t || !t->slots) return SDR_ERR_INVALID_ARG;
    if (sdr_rx_table_find(t, msg_id)) return SDR_ERR_INVALID_ARG;  /* id already posted */
    for (uint32_t i = 0; i < t->nslots; i++) {
        if (!t->slots[i].in_use) {
            int st = sdr_rx_init(&t->slots[i].rx, msg_id, msg_size, chunk_size);
            if (st != SDR_OK) return st;
            t->slots[i].in_use = true;
            t->slots[i].generation++;
            return (int)i;
        }
    }
    return SDR_ERR_TABLE_FULL;
}

int sdr_rx_table_deliver(sdr_rx_table_t *t, const uint8_t hdr[SDR_HDR_BYTES],
                         const uint8_t *payload, uint32_t len)
{
    sdr_chunk_hdr_t h;
    int st = sdr_hdr_decode(hdr, &h);
    if (st != SDR_OK) return st;
    sdr_rx_msg_t *rx = sdr_rx_table_find(t, h.msg_id);
    if (!rx) { t->stale_drops++; return SDR_ERR_STALE; }
    return sdr_rx_accept(rx, hdr, payload, len);
}

int sdr_rx_table_release(sdr_rx_table_t *t, uint32_t msg_id)
{
    if (!t || !t->slots) return SDR_ERR_INVALID_ARG;
    for (uint32_t i = 0; i < t->nslots; i++) {
        if (t->slots[i].in_use && t->slots[i].rx.msg_id == msg_id) {
            sdr_rx_free(&t->slots[i].rx);
            t->slots[i].in_use = false;
            return SDR_OK;
        }
    }
    return SDR_ERR_STALE;
}
