/**
 * @file netsim.c
 * @brief Discrete-event simulation of one SDR message transfer (see netsim.h).
 *
 * Unit numbering: data chunks are units [0, M); parity chunk with global
 * parity index q is unit M + q.  "received[u]" is the receiver bitmap over
 * all units (data bitmap + parity bitmap of the SDR receive buffer).
 */
#include "netsim.h"
#include "../baseline/chunk_protocol.h"
#include "../common/crc32.h"
#include "../common/timing.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ======================================================================
 * Event queue (binary min-heap ordered by (time, sequence number))
 * ==================================================================== */
enum { EV_LINK_FREE = 1, EV_ARRIVE, EV_TIMER, EV_NACK, EV_FTO, EV_ECNACK, EV_GTO };

typedef struct {
    double   t;
    uint64_t seq;
    uint32_t a, b;
    uint8_t  type, flag;
} event_t;

typedef struct { event_t *v; size_t n, cap; uint64_t seq; } heap_t;

static int heap_push(heap_t *h, double t, uint8_t type, uint32_t a, uint32_t b, uint8_t flag)
{
    if (h->n == h->cap) {
        size_t nc = h->cap ? h->cap * 2 : 1024;
        event_t *nv = (event_t *)realloc(h->v, nc * sizeof(event_t));
        if (!nv) return -1;
        h->v = nv; h->cap = nc;
    }
    event_t e = { t, h->seq++, a, b, type, flag };
    size_t i = h->n++;
    while (i > 0) {
        size_t p = (i - 1) / 2;
        event_t *pp = &h->v[p];
        if (pp->t < e.t || (pp->t == e.t && pp->seq < e.seq)) break;
        h->v[i] = *pp; i = p;
    }
    h->v[i] = e;
    return 0;
}

static int heap_pop(heap_t *h, event_t *out)
{
    if (h->n == 0) return 0;
    *out = h->v[0];
    event_t last = h->v[--h->n];
    size_t i = 0;
    for (;;) {
        size_t l = 2 * i + 1, r = l + 1, s = i;
        const event_t *best = &last;
        if (l < h->n && (h->v[l].t < best->t || (h->v[l].t == best->t && h->v[l].seq < best->seq))) { s = l; best = &h->v[l]; }
        if (r < h->n && (h->v[r].t < best->t || (h->v[r].t == best->t && h->v[r].seq < best->seq))) { s = r; best = &h->v[r]; }
        if (s == i) break;
        h->v[i] = h->v[s]; i = s;
    }
    if (h->n > 0) h->v[i] = last;
    return 1;
}

/* ======================================================================
 * Growable uint32 vector
 * ==================================================================== */
typedef struct { uint32_t *v; size_t n, cap; } vec_t;
static int vec_push(vec_t *a, uint32_t x)
{
    if (a->n == a->cap) {
        size_t nc = a->cap ? a->cap * 2 : 1024;
        uint32_t *nv = (uint32_t *)realloc(a->v, nc * sizeof(uint32_t));
        if (!nv) return -1;
        a->v = nv; a->cap = nc;
    }
    a->v[a->n++] = x;
    return 0;
}

#define FORCE_BIT 0x80000000u

/* ======================================================================
 * Public helpers
 * ==================================================================== */
void sdr_net_defaults(sdr_net_params_t *np)
{
    np->bw_gbps = 400.0; np->rtt_s = 25e-3; np->mtu = 4096;
    np->alpha = 2.0; np->beta = 0.5; np->hdr_bytes = 0;
    np->xor_enc_Bps = np->xor_dec_Bps = np->mds_enc_Bps = np->mds_dec_Bps = 0.0;
    np->ec_cores = 0;
}

double sdr_tx_time(const sdr_net_params_t *np, uint64_t bytes)
{
    return (double)bytes * 8.0 / (np->bw_gbps * 1e9);
}

void sdr_strategy_name(const sdr_strategy_t *st, char *buf, size_t cap)
{
    switch (st->kind) {
    case SDR_STRAT_NONE:    snprintf(buf, cap, "none"); break;
    case SDR_STRAT_SR_RTO:  snprintf(buf, cap, "sr_rto"); break;
    case SDR_STRAT_SR_NACK: snprintf(buf, cap, "sr_nack"); break;
    case SDR_STRAT_EC:      snprintf(buf, cap, "%s_%u_%u", sdr_ec_kind_str(st->ec), st->k, st->m); break;
    default:                snprintf(buf, cap, "unknown");
    }
}

int sdr_strategy_parse(const char *s, sdr_strategy_t *st)
{
    memset(st, 0, sizeof(*st));
    st->fallback_nack = 1;
    if (!s) return -1;
    if (!strcmp(s, "none"))    { st->kind = SDR_STRAT_NONE; return 0; }
    if (!strcmp(s, "sr_rto"))  { st->kind = SDR_STRAT_SR_RTO; return 0; }
    if (!strcmp(s, "sr_nack")) { st->kind = SDR_STRAT_SR_NACK; return 0; }
    unsigned k = 0, m = 0;
    if (sscanf(s, "xor:%u:%u", &k, &m) == 2) { st->kind = SDR_STRAT_EC; st->ec = SDR_EC_XOR; st->k = k; st->m = m; return 0; }
    if (sscanf(s, "mds:%u:%u", &k, &m) == 2) { st->kind = SDR_STRAT_EC; st->ec = SDR_EC_MDS; st->k = k; st->m = m; return 0; }
    return -1;
}

/* ======================================================================
 * Simulation state
 * ==================================================================== */
typedef struct {
    const sdr_net_params_t *np;
    const sdr_msg_params_t *mp;
    const sdr_strategy_t   *st;
    sdr_loss_model_t       *lm;
    sdr_rng_t              *rng;
    sdr_msg_result_t       *res;

    uint32_t M, P, U;              /* data, parity, total units          */
    sdr_ec_layout_t lay;
    int is_ec, use_nack_initial;
    double d, rto;

    /* sender */
    uint32_t *order;  uint32_t n_order, next_initial;
    uint32_t *tx_count, *psn_latest;
    uint8_t  *in_queue;
    vec_t     retxq;  size_t retxq_head;
    vec_t     psn2unit;  vec_t psn_isretx;
    int       link_busy;
    double    initial_end;

    /* receiver */
    bool     *received;
    double   *ack_time;
    uint32_t  data_received, rx_next_psn;
    uint8_t  *sub_done; uint32_t n_sub_done;
    int       fto_armed;
    vec_t     reqpool;

    /* data mode */
    uint8_t      *src;      /* padded sender data, M*chunk bytes */
    uint8_t      *ptx;      /* sender parity, P*chunk bytes      */
    uint8_t      *prx;      /* receiver parity, P*chunk bytes    */
    sdr_tx_msg_t  tx;
    sdr_rx_msg_t  rx;
    uint8_t      *scratch;
    uint8_t     **dptr; uint8_t **pptr; bool *pres; bool *ppres; uint32_t *rec;

    /* trace */
    uint8_t *trace; uint32_t trace_cap;

    /* CPU-in-the-loop */
    double   *par_ready;      /* time parity of submessage s is available */
    double    dec_s_per_byte; /* decode seconds per data byte (one core)  */
    double    last_sub_t;     /* latest submessage completion time        */
    double    last_tx_end;    /* end of previous transmission (for GE idle advance) */
    double    pkt_time;       /* MTU packet time on the link               */

    heap_t   h;
    int      done; double done_t;
    int      fatal;
} sim_t;

static uint64_t unit_bytes(const sim_t *s, uint32_t u)
{
    if (u < s->M) return sdr_chunk_len(s->mp->msg_size, s->mp->chunk_size, u);
    return s->mp->chunk_size;
}

static uint32_t unit_sub(const sim_t *s, uint32_t u)
{
    return u < s->M ? u / s->lay.k : sdr_ec_parity_sub(&s->lay, u - s->M);
}

static void enqueue(sim_t *s, uint32_t u, int force, double t)
{
    if (s->in_queue[u]) return;
    s->in_queue[u] = 1;
    if (vec_push(&s->retxq, u | (force ? FORCE_BIT : 0u)) != 0) { s->fatal = 1; return; }
    if (!s->link_busy) { s->link_busy = 1; heap_push(&s->h, t, EV_LINK_FREE, 0, 0, 0); }
}

/* ---------------- data-mode delivery ---------------- */
static int deliver_bytes(sim_t *s, uint32_t u, int corrupt, int retx)
{
    uint64_t c0 = sdr_cpu_ns();
    uint8_t hdr[SDR_HDR_BYTES];
    uint32_t len = (uint32_t)unit_bytes(s, u);
    const uint8_t *payload;
    int rc;
    if (u < s->M) {
        sdr_tx_data_header(&s->tx, u, retx ? SDR_CF_RETX : 0, hdr);
        payload = s->src + (uint64_t)u * s->mp->chunk_size;
        if (corrupt) { memcpy(s->scratch, payload, len); s->scratch[len / 2] ^= 0xA5u; payload = s->scratch; }
        rc = sdr_rx_accept(&s->rx, hdr, payload, len);
    } else {
        uint32_t q = u - s->M;
        const uint8_t *pp = s->ptx + (uint64_t)q * s->mp->chunk_size;
        sdr_tx_parity_header(&s->tx, q, pp, len, hdr);
        payload = pp;
        if (corrupt) { memcpy(s->scratch, pp, len); s->scratch[len / 2] ^= 0xA5u; payload = s->scratch; }
        sdr_chunk_hdr_t h;
        rc = sdr_hdr_decode(hdr, &h);
        if (rc == SDR_OK && (h.chunk_id != q || h.payload_len != len)) rc = SDR_ERR_BAD_LENGTH;
        if (rc == SDR_OK && sdr_crc32(payload, len) != h.payload_crc) rc = SDR_ERR_PAYLOAD_CRC;
        if (rc == SDR_OK) rc = sdr_rx_note_parity_header(&s->rx, &h);
        if (rc == SDR_OK) {
            if (s->received[u]) rc = SDR_DUPLICATE;
            else memcpy(s->prx + (uint64_t)q * s->mp->chunk_size, payload, len);
        }
    }
    s->res->cpu_rx_ns += sdr_cpu_ns() - c0;
    return rc;
}

/* Try to finish submessage sb (EC). Decodes in data mode. */
static void ec_try_sub(sim_t *s, uint32_t sb, double t)
{
    if (s->sub_done[sb]) return;
    uint32_t ks = sdr_ec_sub_k(&s->lay, sb), ps = sdr_ec_sub_p(&s->lay, sb);
    uint32_t d0 = sb * s->lay.k, p0 = s->M + sdr_ec_sub_pbase(&s->lay, sb);
    bool *pres = &s->received[d0], *ppres = &s->received[p0];
    if (!sdr_ec_recoverable(s->lay.kind, ks, s->lay.m, pres, ppres)) return;
    uint32_t missing = 0;
    for (uint32_t i = 0; i < ks; i++) missing += pres[i] ? 0u : 1u;
    if (missing > 0) {
        if (s->mp->data_mode) {
            uint64_t c0 = sdr_cpu_ns();
            for (uint32_t i = 0; i < ks; i++) { s->dptr[i] = sdr_rx_chunk_ptr(&s->rx, d0 + i); s->pres[i] = pres[i]; }
            for (uint32_t j = 0; j < ps; j++) { s->pptr[j] = s->prx + (uint64_t)(p0 - s->M + j) * s->mp->chunk_size; s->ppres[j] = ppres[j]; }
            uint32_t nr = 0;
            int rc = sdr_ec_decode(s->lay.kind, ks, s->lay.m, s->mp->chunk_size, s->dptr, s->pres,
                                   (const uint8_t *const *)s->pptr, s->ppres, s->rec, &nr);
            for (uint32_t r = 0; r < nr; r++) sdr_rx_mark_recovered(&s->rx, d0 + s->rec[r]);
            s->res->cpu_decode_ns += sdr_cpu_ns() - c0;
            if (rc != SDR_OK) { s->fatal = 2; return; }
        }
        double tdec = s->dec_s_per_byte * (double)ks * s->mp->chunk_size;   /* CPU-in-the-loop decode */
        for (uint32_t i = 0; i < ks; i++)
            if (!pres[i]) { pres[i] = true; s->ack_time[d0 + i] = t + tdec + s->d; s->data_received++; s->res->ec_recovered++; }
        t += tdec;
    }
    s->sub_done[sb] = 1;
    s->n_sub_done++;
    if (t > s->last_sub_t) s->last_sub_t = t;
    if (s->n_sub_done == s->lay.L) { s->done = 1; s->done_t = s->last_sub_t; }
}

/* ---------------- event handlers ---------------- */
static void on_link_free(sim_t *s, double t)
{
    uint32_t u = UINT32_MAX; int retx = 0;
    while (s->retxq_head < s->retxq.n) {
        uint32_t e = s->retxq.v[s->retxq_head++];
        uint32_t cand = e & ~FORCE_BIT;
        s->in_queue[cand] = 0;
        if (!(e & FORCE_BIT) && s->ack_time[cand] <= t) continue;    /* sender knows it is acked */
        u = cand; retx = 1; break;
    }
    if (u == UINT32_MAX) {
        if (s->next_initial < s->n_order) {
            uint32_t cand = s->order[s->next_initial];
            if (cand >= s->M && s->par_ready) {
                double ready = s->par_ready[unit_sub(s, cand)];
                if (ready > t) {                       /* encoder not done yet: link waits */
                    heap_push(&s->h, ready, EV_LINK_FREE, 0, 0, 0);
                    return;
                }
            }
            u = cand; s->next_initial++;
        } else { s->link_busy = 0; return; }
    }
    if (s->lm->kind == SDR_LOSS_GE && t > s->last_tx_end && s->pkt_time > 0)
        sdr_loss_advance(s->lm, s->rng, (t - s->last_tx_end) / s->pkt_time);

    uint64_t bytes = unit_bytes(s, u) + s->np->hdr_bytes;
    uint32_t pk = (uint32_t)sdr_ceil_div_u64(unit_bytes(s, u), s->np->mtu);
    if (pk == 0) pk = 1;
    int lost = 0;
    for (uint32_t i = 0; i < pk; i++) lost |= sdr_loss_next(s->lm, s->rng);
    int corrupt = 0;
    if (!lost && s->mp->corrupt_prob > 0) corrupt = sdr_rng_bernoulli(s->rng, s->mp->corrupt_prob);

    uint32_t psn = (uint32_t)s->psn2unit.n;
    if (vec_push(&s->psn2unit, u) || vec_push(&s->psn_isretx, (uint32_t)retx)) { s->fatal = 1; return; }
    s->tx_count[u]++;
    s->psn_latest[u] = psn;

    double tt = sdr_tx_time(s->np, bytes), end = t + tt;
    sdr_msg_result_t *r = s->res;
    r->tx_chunks++; r->wire_bytes += bytes;
    if (u >= s->M) r->parity_bytes += bytes;
    if (retx) { r->retx_chunks++; r->retx_bytes += bytes; }
    if (lost || corrupt) { r->lost_total++; if (!retx) r->initial_lost++; }
    if (!retx && s->trace && r->trace_len < s->trace_cap) s->trace[r->trace_len] = (uint8_t)(lost || corrupt);
    if (!retx) r->trace_len++;
    if (!retx && s->next_initial == s->n_order) s->initial_end = end;

    s->last_tx_end = end;
    heap_push(&s->h, end, EV_LINK_FREE, 0, 0, 0);
    if (!lost) heap_push(&s->h, end + s->d, EV_ARRIVE, u, psn, (uint8_t)corrupt);

    int timed = (s->st->kind == SDR_STRAT_SR_RTO || s->st->kind == SDR_STRAT_SR_NACK) || (s->is_ec && retx);
    if (timed) heap_push(&s->h, end + s->rto, EV_TIMER, u, s->tx_count[u], 0);

    if (s->is_ec && s->next_initial == s->n_order && !retx && u == s->order[s->n_order - 1]) {
        /* sender global timeout, armed once the whole first pass is injected */
        heap_push(&s->h, end + s->rto + s->np->beta * s->np->rtt_s, EV_GTO, 0, 0, 0);
    }
}

static void on_arrive(sim_t *s, double t, uint32_t u, uint32_t psn, int corrupt)
{
    /* gap detection on packet sequence numbers (no reordering in this channel) */
    if (psn >= s->rx_next_psn) {
        for (uint32_t q = s->rx_next_psn; q < psn; q++) {
            int is_retx = (int)s->psn_isretx.v[q];
            if (s->use_nack_initial || (s->is_ec && s->st->fallback_nack && is_retx))
                heap_push(&s->h, t + s->d, EV_NACK, s->psn2unit.v[q], q, 0);
        }
        s->rx_next_psn = psn + 1;
    }

    int ok;
    if (s->mp->data_mode) {
        int rc = deliver_bytes(s, u, corrupt, (int)s->psn_isretx.v[psn]);
        ok = (rc == SDR_OK);
        if (rc == SDR_DUPLICATE) { s->res->duplicates++; return; }
        if (!ok) s->res->rejected++;
    } else {
        ok = !corrupt;
        if (!ok) s->res->rejected++;
        else if (s->received[u]) { s->res->duplicates++; return; }
    }
    if (!ok) {
        /* the header identified the chunk, so a NACK can be sent at once */
        if (s->use_nack_initial || (s->is_ec && s->st->fallback_nack && s->psn_isretx.v[psn]))
            heap_push(&s->h, t + s->d, EV_NACK, u, psn, 0);
        return;
    }

    s->received[u] = true;
    s->ack_time[u] = t + s->d;
    if (u < s->M) s->data_received++;

    if (s->is_ec) {
        if (!s->fto_armed) {
            s->fto_armed = 1;
            double inj = 0;
            for (uint32_t i = 0; i < s->n_order; i++) inj += sdr_tx_time(s->np, unit_bytes(s, s->order[i]) + s->np->hdr_bytes);
            heap_push(&s->h, t + inj + s->np->beta * s->np->rtt_s, EV_FTO, 0, 0, 0);
        }
        ec_try_sub(s, unit_sub(s, u), t);
    } else if (s->data_received == s->M) {
        s->done = 1; s->done_t = t;
    }
}

static void on_timer(sim_t *s, double t, uint32_t u, uint32_t txc)
{
    if (s->tx_count[u] != txc) return;           /* a newer transmission exists */
    if (s->ack_time[u] <= t) return;             /* acknowledged in time        */
    s->res->rto_events++;
    enqueue(s, u, 0, t);
}

static void on_nack(sim_t *s, double t, uint32_t u, uint32_t psn)
{
    if (s->psn_latest[u] != psn) return;         /* already retransmitted       */
    if (s->ack_time[u] <= t) return;
    s->res->nack_events++;
    enqueue(s, u, 0, t);
}

static void on_fto(sim_t *s, double t)
{
    uint32_t start = (uint32_t)s->reqpool.n;
    for (uint32_t sb = 0; sb < s->lay.L; sb++) {
        if (s->sub_done[sb]) continue;
        uint32_t ks = sdr_ec_sub_k(&s->lay, sb), d0 = sb * s->lay.k;
        uint32_t p0 = s->M + sdr_ec_sub_pbase(&s->lay, sb);
        if (s->st->minimal_request) {
            uint32_t n = sdr_ec_min_request(s->lay.kind, ks, s->lay.m, &s->received[d0], &s->received[p0], s->rec);
            for (uint32_t i = 0; i < n; i++) vec_push(&s->reqpool, d0 + s->rec[i]);
        } else {
            for (uint32_t i = 0; i < ks; i++) vec_push(&s->reqpool, (d0 + i) | FORCE_BIT);
        }
    }
    uint32_t cnt = (uint32_t)s->reqpool.n - start;
    if (cnt == 0) return;
    s->res->fallback_used = 1;
    s->res->nack_events++;
    heap_push(&s->h, t + s->d, EV_ECNACK, start, cnt, 0);
}

static void on_ecnack(sim_t *s, double t, uint32_t start, uint32_t cnt)
{
    for (uint32_t i = 0; i < cnt; i++) {
        uint32_t e = s->reqpool.v[start + i];
        uint32_t u = e & ~FORCE_BIT;
        if (!(e & FORCE_BIT) && s->ack_time[u] <= t) continue;
        enqueue(s, u, (e & FORCE_BIT) != 0, t);
    }
}

static void on_gto(sim_t *s, double t)
{
    if (s->fto_armed) return;                    /* receiver is alive: FTO handles it */
    s->res->fallback_used = 1;
    for (uint32_t u = 0; u < s->M; u++) enqueue(s, u, 1, t);
}

/* ======================================================================
 * Setup / teardown
 * ==================================================================== */
static void sim_free(sim_t *s)
{
    free(s->order); free(s->tx_count); free(s->psn_latest); free(s->in_queue);
    free(s->retxq.v); free(s->psn2unit.v); free(s->psn_isretx.v); free(s->reqpool.v);
    free(s->received); free(s->ack_time); free(s->sub_done);
    free(s->src); free(s->ptx); free(s->prx); free(s->scratch);
    free(s->dptr); free(s->pptr); free(s->pres); free(s->ppres); free(s->rec);
    free(s->h.v); free(s->par_ready);
    if (s->mp && s->mp->data_mode) { sdr_tx_free(&s->tx); sdr_rx_free(&s->rx); }
}

int sdr_sim_message(const sdr_net_params_t *np, const sdr_msg_params_t *mp,
                    const sdr_strategy_t *st, sdr_loss_model_t *lm, sdr_rng_t *rng,
                    sdr_msg_result_t *res, uint8_t *trace, uint32_t trace_cap)
{
    if (!np || !mp || !st || !lm || !rng || !res) return SDR_ERR_INVALID_ARG;
    if (np->bw_gbps <= 0 || np->rtt_s < 0 || np->mtu == 0) return SDR_ERR_INVALID_ARG;
    memset(res, 0, sizeof(*res));
    uint64_t w0 = sdr_wall_ns();

    sim_t S; memset(&S, 0, sizeof(S));
    sim_t *s = &S;
    s->np = np; s->mp = mp; s->st = st; s->lm = lm; s->rng = rng; s->res = res;
    s->trace = trace; s->trace_cap = trace ? trace_cap : 0;
    s->M = sdr_num_chunks(mp->msg_size, mp->chunk_size);
    if (s->M == 0) return SDR_ERR_INVALID_ARG;
    s->is_ec = (st->kind == SDR_STRAT_EC);
    s->use_nack_initial = (st->kind == SDR_STRAT_SR_NACK);
    s->d = np->rtt_s / 2.0;
    s->rto = (1.0 + np->alpha) * np->rtt_s;
    if (s->is_ec) {
        int rc = sdr_ec_layout_init(&s->lay, st->ec, s->M, st->k, st->m);
        if (rc != SDR_OK) return rc;
        s->P = s->lay.P;
    } else {
        s->lay.k = s->M; s->lay.L = 1;
    }
    s->U = s->M + s->P;
    res->data_chunks = s->M; res->parity_chunks = s->P; res->payload_bytes = mp->msg_size;

    int rc = SDR_ERR_NOMEM;
    s->order = (uint32_t *)malloc(s->U * sizeof(uint32_t));
    s->tx_count = (uint32_t *)calloc(s->U, sizeof(uint32_t));
    s->psn_latest = (uint32_t *)calloc(s->U, sizeof(uint32_t));
    s->in_queue = (uint8_t *)calloc(s->U, 1);
    s->received = (bool *)calloc(s->U, sizeof(bool));
    s->ack_time = (double *)malloc(s->U * sizeof(double));
    s->sub_done = (uint8_t *)calloc(s->lay.L, 1);
    uint32_t kmax = s->is_ec ? s->lay.k : 1, mmax = s->is_ec ? s->lay.m : 1;
    s->rec = (uint32_t *)malloc((kmax + 1) * sizeof(uint32_t));
    if (!s->order || !s->tx_count || !s->psn_latest || !s->in_queue || !s->received ||
        !s->ack_time || !s->sub_done || !s->rec) goto out;
    for (uint32_t u = 0; u < s->U; u++) s->ack_time[u] = INFINITY;

    /* initial transmission order */
    if (s->is_ec) {
        uint32_t n = 0;
        for (uint32_t sb = 0; sb < s->lay.L; sb++) {
            uint32_t ks = sdr_ec_sub_k(&s->lay, sb), ps = sdr_ec_sub_p(&s->lay, sb);
            for (uint32_t i = 0; i < ks; i++) s->order[n++] = sb * s->lay.k + i;
            for (uint32_t j = 0; j < ps; j++) s->order[n++] = s->M + sdr_ec_sub_pbase(&s->lay, sb) + j;
        }
        s->n_order = n;
    } else {
        for (uint32_t u = 0; u < s->M; u++) s->order[u] = u;
        s->n_order = s->M;
    }

    double lossless = 0;
    for (uint32_t u = 0; u < s->M; u++) lossless += sdr_tx_time(np, unit_bytes(s, u) + np->hdr_bytes);
    res->lossless_s = lossless + np->rtt_s;

    s->pkt_time = sdr_tx_time(np, np->mtu);
    if (s->is_ec && np->ec_cores > 0) {
        double enc = st->ec == SDR_EC_XOR ? np->xor_enc_Bps : np->mds_enc_Bps;
        double dec = st->ec == SDR_EC_XOR ? np->xor_dec_Bps : np->mds_dec_Bps;
        if (enc > 0) {
            s->par_ready = (double *)malloc(s->lay.L * sizeof(double));
            if (!s->par_ready) goto out;
            double acc = 0, rate = enc * np->ec_cores;
            for (uint32_t sb = 0; sb < s->lay.L; sb++) {
                acc += (double)sdr_ec_sub_k(&s->lay, sb) * mp->chunk_size / rate;
                s->par_ready[sb] = acc;
            }
        }
        if (dec > 0) s->dec_s_per_byte = 1.0 / dec;
    }

    /* data mode buffers */
    if (mp->data_mode) {
        size_t cs = mp->chunk_size;
        s->src = (uint8_t *)calloc(s->M, cs);
        s->scratch = (uint8_t *)malloc(cs);
        if (!s->src || !s->scratch) goto out;
        sdr_rng_t drng; sdr_rng_seed(&drng, 0xC0FFEEull ^ mp->msg_id ^ mp->msg_size);
        for (uint64_t i = 0; i < mp->msg_size; i += 8) {
            uint64_t v = sdr_rng_next(&drng);
            size_t n = mp->msg_size - i < 8 ? (size_t)(mp->msg_size - i) : 8;
            memcpy(s->src + i, &v, n);
        }
        if (sdr_tx_init(&s->tx, mp->msg_id, s->src, mp->msg_size, mp->chunk_size) != SDR_OK) goto out;
        if (sdr_rx_init(&s->rx, mp->msg_id, mp->msg_size, mp->chunk_size) != SDR_OK) { sdr_tx_free(&s->tx); goto out; }
        if (s->is_ec) {
            s->ptx = (uint8_t *)calloc(s->P, cs);
            s->prx = (uint8_t *)calloc(s->P, cs);
            s->dptr = (uint8_t **)malloc(kmax * sizeof(uint8_t *));
            s->pptr = (uint8_t **)malloc(mmax * sizeof(uint8_t *));
            s->pres = (bool *)malloc(kmax * sizeof(bool));
            s->ppres = (bool *)malloc(mmax * sizeof(bool));
            if (!s->ptx || !s->prx || !s->dptr || !s->pptr || !s->pres || !s->ppres) goto out;
            uint64_t c0 = sdr_cpu_ns();
            for (uint32_t sb = 0; sb < s->lay.L; sb++) {
                uint32_t ks = sdr_ec_sub_k(&s->lay, sb), ps = sdr_ec_sub_p(&s->lay, sb);
                for (uint32_t i = 0; i < ks; i++) s->dptr[i] = s->src + (uint64_t)(sb * s->lay.k + i) * cs;
                for (uint32_t j = 0; j < ps; j++) s->pptr[j] = s->ptx + (uint64_t)(sdr_ec_sub_pbase(&s->lay, sb) + j) * cs;
                if (sdr_ec_encode(s->lay.kind, ks, s->lay.m, cs, (const uint8_t *const *)s->dptr, s->pptr) != SDR_OK) goto out;
            }
            res->cpu_encode_ns = sdr_cpu_ns() - c0;
        }
    }

    sdr_loss_reset(lm, rng);
    s->link_busy = 1;
    heap_push(&s->h, 0.0, EV_LINK_FREE, 0, 0, 0);

    /* safety limits: a message must finish within a generous horizon */
    const uint64_t max_tx = (uint64_t)s->U * 200u + 100000u;
    event_t e;
    while (!s->done && !s->fatal && heap_pop(&s->h, &e)) {
        res->events++;
        switch (e.type) {
        case EV_LINK_FREE: on_link_free(s, e.t); break;
        case EV_ARRIVE:    on_arrive(s, e.t, e.a, e.b, e.flag); break;
        case EV_TIMER:     on_timer(s, e.t, e.a, e.b); break;
        case EV_NACK:      on_nack(s, e.t, e.a, e.b); break;
        case EV_FTO:       on_fto(s, e.t); break;
        case EV_ECNACK:    on_ecnack(s, e.t, e.a, e.b); break;
        case EV_GTO:       on_gto(s, e.t); break;
        default: break;
        }
        if (res->tx_chunks > max_tx) { s->fatal = 3; break; }
    }

    if (s->done) {
        res->completion_s = s->done_t + s->d;
        if (mp->data_mode) {
            int frc = sdr_rx_finalize(&s->rx);
            res->verified = (frc == SDR_OK) && memcmp(s->rx.buf, s->src, (size_t)mp->msg_size) == 0;
            res->success = res->verified;
        } else {
            res->success = 1;
        }
    } else {
        res->completion_s = NAN;
        res->success = 0;
    }
    rc = (s->fatal == 1) ? SDR_ERR_NOMEM : SDR_OK;
    if (s->fatal == 2) { res->success = 0; res->verified = 0; }
out:
    res->sim_wall_ns = sdr_wall_ns() - w0;
    sim_free(s);
    return rc;
}
