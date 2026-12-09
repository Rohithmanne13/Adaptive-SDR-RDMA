# Implementation details

## Languages and dependencies
* **C11** for everything performance-sensitive (protocol, codes, simulator,
  controller): ~3 500 lines in `src/`, no third-party libraries (only libc and
  libm).
* **Python 3** for orchestration, statistics and plots (numpy, pandas, scipy,
  matplotlib).
* The application-level protocol is explicit; there is **no MPI
  interception** (the brief forbids unsafe transparent interception).

## Source tree
```
src/common/          sdr_common.h (status codes, limits), crc32, rng (xoshiro256**), bitmap, timing
src/baseline/        chunk_protocol: 48-byte header, sender/receiver, receive table
src/retransmission/  selective_repeat: NACK list, SACK, untimed reference transfer
src/erasure_coding/  ec.h, ec_layout.c (submessages, minimal request), xor_ec.c, rs_ec.c (Cauchy RS)
src/simulator/       loss_model (Bernoulli, Gilbert-Elliott, idle-time evolution), netsim (discrete events)
src/adaptive/        cost_model (paper model + Markov extension + CPU), controller (estimator + selector)
src/profiler/        codec / CRC throughput measurement
src/tools/sdrsim.c   command-line driver (run / predict / profile)
tests/unit|integration|correctness/   40 tests; tests/test_util.h harness
examples/            compiled API example
```

## Key design decisions (and why)
| Decision | Reason |
|---|---|
| Explicit header instead of RDMA immediates | no RDMA verbs in a software model; makes identity/integrity checks testable |
| Zero-padded receive buffer | the last short chunk can participate in coding without special cases |
| Discrete-event simulation with a binary heap ordered by (time, sequence) | deterministic tie-breaking → reproducible runs |
| Retransmissions have priority over initial chunks | matches SR practice; avoids head-of-line waiting behind a long message |
| Packet-level losses, chunk-level bitmap | same semantics as SDR (Sec. 5.4.2) so chunk size has the correct effect |
| Gilbert chain evolves over idle time | burst correlation is temporal; prevents artificial loss of every retransmission |
| Data mode vs model mode | data mode proves correctness with real bytes and measures CPU; model mode makes 1 GiB × thousands of messages affordable |
| CPU-in-the-loop with configurable rates | makes the controller's CPU term and the simulator consistent; lets experiments use paper-class or measured rates |
| Estimator with Beta prior and forgetting | stable when no losses have been seen; tracks changes |
| Candidate set k ∈ {8,16,32,64}, m ∈ {1,2,4,8}, m ≤ k/2, parity ≤ data | covers the paper's configurations (incl. (32,8)); bounded decision cost (31 candidates: SR + 15 XOR + 15 MDS) |

## Performance of the implementation (development PC, i7-13700HX)
* Model mode: ~12 ms of real time to simulate one 128 MiB message (32 768 chunks).
* Controller decision: 31 predictions per message; each XOR prediction is an
  exact DP over ≤ 72 positions × ≤ 2·2⁸ states.
* Codecs (k=32, m=8, one core): XOR ≈ 2.8–3.2 GB/s, Cauchy-RS ≈ 0.11–0.16 GB/s
  (unoptimised, table-driven; ISA-L is far faster), CRC-32 ≈ 0.6–0.7 GB/s — E10 profile
  (`results/raw/E10/codec_profile.csv`, measured while other experiments ran; an earlier
  idle-machine run gave XOR ≈ 3.7–4.0 GB/s, RS ≈ 0.13–0.19 GB/s).

## Code-quality measures
`-Wall -Wextra -Wpedantic -Wshadow` clean; AddressSanitizer + UBSan test run;
every public function documented in its header; every error path frees memory;
deterministic seeds; no global mutable state except read-only lookup tables
(and the DP scratch buffers, documented as single-threaded).
