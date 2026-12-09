# API documentation (C library `libsdr.a`)

All functions return `SDR_OK` (0) on success or a negative `sdr_status_t`
(`sdr_status_str()` gives the name), unless stated otherwise.  Headers are
fully commented; this page is the overview.  Thread safety: all functions are
re-entrant on separate objects, except `sdr_ec_sub_fail_prob()` (static DP
buffers — single-threaded use).

## Common (`src/common/`)
| Function | Description |
|---|---|
| `uint32_t sdr_crc32(const void*, size_t)` / `sdr_crc32_update(crc, p, n)` | CRC-32 (IEEE), incremental |
| `sdr_rng_seed/next/uniform/bernoulli/derive` | xoshiro256** PRNG, deterministic |
| `sdr_bitmap_init/free/clear`, `sdr_bitmap_set` (false = duplicate), `sdr_bitmap_test`, `sdr_bitmap_full`, `sdr_bitmap_missing`, `sdr_bitmap_count_range` | receive bitmap |
| `sdr_wall_ns()`, `sdr_cpu_ns()` | monotonic wall clock, thread CPU clock |

## Component A — chunk protocol (`src/baseline/chunk_protocol.h`)
| Function | Description |
|---|---|
| `sdr_hdr_encode(h, out[48])`, `sdr_hdr_decode(in, h)` | explicit little-endian header with header CRC |
| `sdr_num_chunks(size, chunk)`, `sdr_chunk_len(size, chunk, i)` | geometry (0 = invalid) |
| `sdr_tx_init(tx, msg_id, data, size, chunk)`, `sdr_tx_free` | sender descriptor (pre-computes CRCs) |
| `sdr_tx_data_header(tx, i, flags, out)`, `sdr_tx_parity_header(tx, q, payload, len, out)` | build headers |
| `sdr_rx_init(rx, msg_id, size, chunk)`, `sdr_rx_free` | post a receive buffer |
| `sdr_rx_accept(rx, hdr, payload, len)` | validate + place a data chunk → `SDR_OK`, `SDR_DUPLICATE` (=1) or error |
| `sdr_rx_note_parity_header(rx, h)` | validate parity metadata, learn message CRC |
| `sdr_rx_mark_recovered(rx, id)`, `sdr_rx_install_recovered(rx, id, data)` | install EC-decoded chunks |
| `sdr_rx_complete(rx)`, `sdr_rx_finalize(rx)` | completeness; end-to-end check (only path to success) |
| `sdr_rx_table_init/post/deliver/find/release/free` | several concurrent message ids; stale-chunk rejection |

## Component B — selective retransmission (`src/retransmission/selective_repeat.h`)
| Function | Description |
|---|---|
| `sdr_sr_missing(bitmap, from, to, out, max)` | NACK list |
| `sdr_sack_build(bitmap, ack)`, `sdr_sack_acked(ack, i)` | cumulative + 256-bit selective ACK |
| `sdr_sr_transfer(data, size, chunk, id, channel_fn, user, max_rounds, out, stats)` | untimed request/response transfer through a caller-defined lossy channel |

## Component C — erasure coding (`src/erasure_coding/ec.h`)
| Function | Description |
|---|---|
| `sdr_ec_layout_init(lay, kind, M, k, m)` + `sdr_ec_sub_k/p/pbase`, `sdr_ec_parity_sub` | submessage layout |
| `sdr_xor_encode/decode/recoverable`, `sdr_xor_into` | XOR modulo-group code |
| `sdr_rs_encode/decode/recoverable`, `sdr_gf_mul/inv` | Cauchy Reed–Solomon over GF(2^8) |
| `sdr_ec_encode/decode/recoverable` | dispatch by kind |
| `sdr_ec_min_request(kind, k_s, m, present, ppresent, out)` | minimal NACK set |

## Simulator (`src/simulator/`)
| Function | Description |
|---|---|
| `sdr_loss_none/bernoulli/gilbert/ge`, `sdr_loss_reset/next/advance`, `sdr_loss_mean_rate` | loss models |
| `sdr_net_defaults(np)`, `sdr_tx_time(np, bytes)` | network parameters (incl. CPU-in-the-loop rates) |
| `sdr_strategy_parse(str, st)`, `sdr_strategy_name(st, buf, n)` | `none, sr_rto, sr_nack, xor:K:M, mds:K:M` |
| `sdr_sim_message(np, mp, st, lm, rng, res, trace, cap)` | simulate one message; fills `sdr_msg_result_t` |

## Adaptive controller (`src/adaptive/`)
| Function | Description |
|---|---|
| `sdr_chunk_loss_from_model(lm, pkts_per_chunk, out)` | true chunk-level (p, q11) of a packet model |
| `sdr_pgf_losses(cl, n, s)`, `sdr_expected_rmax(cl, M)`, `sdr_ec_sub_fail_prob(kind, k, m, cl)` | model building blocks |
| `sdr_predict(np, size, chunk, st, cl, cpu, out)` | expected completion time of a strategy |
| `sdr_est_init/update/get` | online estimator |
| `sdr_ctrl_init(c, np, cpu, xor, mds, sr_rto, minimal, no_parity, k0, m0)`, `sdr_ctrl_decide(c, size, chunk, override)` | controller |

## Profiler (`src/profiler/profiler.h`)
`sdr_profile_codes(chunk, budget_ms, out)` measures XOR/MDS encode/decode and
CRC throughput per core; `sdr_profile_to_cpu()` copies rates into
`sdr_cpu_params_t`.

## Minimal example
```c
#include "src/simulator/netsim.h"
#include "src/adaptive/controller.h"
sdr_net_params_t np; sdr_net_defaults(&np);            /* 400 Gbit/s, 25 ms */
sdr_cpu_params_t cpu = {12.5e9, 12.5e9, 6.25e9, 6.25e9, 4, 1.0};
sdr_controller_t ctl; sdr_ctrl_init(&ctl, &np, &cpu, 1, 1, 0, 0, 0, 32, 8);
sdr_loss_model_t lm; sdr_loss_gilbert(&lm, 1e-3, 8.0);  /* simulated burst loss */
sdr_rng_t rng; sdr_rng_seed(&rng, 1);
uint8_t trace[1 << 16];
for (int i = 0; i < 100; i++) {
    const sdr_strategy_t *st = sdr_ctrl_decide(&ctl, 4u << 20, 4096, NULL);
    sdr_msg_params_t mp = {4u << 20, 4096, 0, 0.0, (uint32_t)i};
    sdr_msg_result_t r;
    sdr_sim_message(&np, &mp, st, &lm, &rng, &r, trace, sizeof trace);
    sdr_est_update(&ctl.est, trace, r.trace_len);
}
```
