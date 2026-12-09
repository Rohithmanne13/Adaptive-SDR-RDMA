# Experiment plan, ablations and contribution-to-experiment mapping

## 1. Common settings
| Setting | Value |
|---|---|
| Scenarios | **LH** 400 Gbit/s, RTT 25 ms (paper Sec. 5.2) · **MET** 100 Gbit/s, 1 ms (assumed) · **DC** 200 Gbit/s, 5 µs (assumed InfiniBand-HDR-like) |
| Packet (MTU) | 4 KiB; a chunk of c bytes = ⌈c/4096⌉ packets; a chunk is lost if any packet is lost |
| Timeouts | RTO = (1+α)·RTT with α = 2 (paper: 3 RTT); FTO slack β = 0.5 RTT (artifact) |
| CPU profile | `paper` (XOR 12.5, MDS 6.25 GB/s/core, 4 cores — derived from paper Sec. 5.2.1) unless stated; `measured` = this implementation on the executing machine; `none` = free |
| Loss | packet-level Bernoulli (random) or Gilbert (burst, mean burst B packets) — **simulated** |
| Repetitions | 5 per configuration, distinct seeds; 20–300 messages each (fewer for huge messages); 5 warm-up messages not recorded |
| Statistics | median of per-repetition means, IQR, mean ± 95 % CI (t, 4 dof); pooled p50/p99/p99.9 |
| Initial parameters from the brief | sizes 4 KiB, 64 KiB, 256 KiB, 1 MiB, 4 MiB; chunks 4, 16, 64 KiB; loss 0, 0.1 %, 1 %, 5 %, 10 %; random & burst; strategies none, SR, XOR, adaptive (+ parity variants) |

## 2. Experiment matrix
| ID | Investigates | Grid (abridged) | Main metrics |
|---|---|---|---|
| R1 | Reproduction of the paper's model results (Fig. 3, 9, 10d, 15, Sec. 5.2.1 claims) | artifact defaults | slowdown, speed-up, P(fallback) |
| R2 | Our simulator vs the official model | LH; 128 KiB–1 GiB; 1e-6–1e-2; SR-RTO, XOR(32,8), MDS(32,8); CPU free | relative error |
| E1 | Baseline transfer, no recovery | LH, DC × brief grid | delivery probability, loss-free time |
| E2 | Selective retransmission | + SR-RTO, SR-NACK | completion, recovery latency, retransmitted bytes, RTO/NACK events |
| E3 | XOR/MDS erasure coding | + XOR(32,8), XOR(8,2), MDS(32,8) × paper/minimal NACK | completion, parity overhead, fallback rate, retransmitted bytes |
| E4 | Adaptive vs fixed | LH, DC; 4 KiB–128 MiB; 0–10 % (+1e-5, 1e-4); random/burst | ratio to best fixed, speed-up vs worst |
| E5 | Message size | 4 KiB–1 GiB; 1e-5 and 1e-3 | recovery latency vs size |
| E6 | Chunk (bitmap) size | 4–256 KiB; 1/16/128 MiB | completion vs chunk size |
| E7 | Loss rate | 0, 1e-7 … 1e-1 | recovery latency, bytes on the wire |
| E8 | Random vs burst | burst length 1–32 packets; 4 MiB, 128 MiB | completion vs burst length; burst-aware vs burst-blind controller |
| E9 | Adaptive parity | all valid XOR/MDS (k∈{8,16,32,64}, m∈{1,2,4,8}) + adaptive | completion vs overhead (Pareto) |
| E10 | CPU & communication overhead (real bytes) | data mode; 64 KiB–16 MiB; measured CPU | encode/decode/receive CPU time, codec throughput |
| E11 | Ablation | adaptive variants (below) + fixed; stationary and 4-phase non-stationary loss; paper and measured CPU | ratio to full controller |
| E12 | Sensitivity | RTT, bandwidth, α, λ, coding cores, CPU profile | slowdown vs parameter |
| E13 | Cluster-calibrated scenario (link = measured IB loopback 45.9 Gbit/s, RTT 4.1 µs; CPU = measured cluster codec profile) | brief grid on scenario CL | ratio to best fixed |
| S1 | Scalability **model** | ring Allreduce, 2–16 datacenters, stage times sampled from simulator | mean, p99.9 |

## 3. Ablations (E11) — what each one tests
| Variant | Change | Tests the value of |
|---|---|---|
| `adaptive` | full controller | reference |
| `adaptive/oracle` | true chunk-level loss parameters instead of estimates | estimation error (upper bound of the model) |
| `adaptive/no_size` | decides as if every message were 1 MiB | message-size awareness |
| `adaptive/no_pattern` | forces q̂11 = p̂ (i.i.d. model) | burst awareness |
| `adaptive/no_parity` | only SR or EC(32,8) | adaptive parity configuration |
| `adaptive/no_cpu` | ignores CPU cost in the objective | performance (CPU) awareness |
| fixed SR-NACK, XOR(32,8), MDS(32,8) | no adaptation | adaptivity as a whole |
Non-stationary block: 60 messages each of (1e-5, random), (1e-2, burst 16),
(1e-3, random), (3e-3, burst 32) — tests tracking of changing conditions.

## 4. Contribution-to-experiment mapping
| Contribution (workstream) | Validated by |
|---|---|
| C1 Adaptive reliability selection | E4 (main), E7, E5, E11 (fixed vs adaptive), S1 |
| C2 Adaptive erasure coding & parity configuration | E9 (Pareto + `no_parity`), E3, E11 |
| C3 Message-size- and chunk-size-aware optimisation | E5, E6, E11 (`no_size`) |
| C4 Loss-pattern-aware recovery (random vs burst) | E8 (burst sweep, `no_pattern`), E11 non-stationary, unit test of the Markov DP |
| C5 Performance-aware optimisation (latency, throughput, overhead, CPU) | E10 (measured CPU), E12 (cores, CPU profile), E11 (`no_cpu`), E3 (minimal NACK bytes) |
| Baseline reproduction | R1, R2, E1–E3 |
| Strategy comparison SR vs EC | E2, E3, E4, E7 |
| Adaptive algorithm evaluation | E4, E8, E9, E11 |
| Ablation studies | E11 |
| Sensitivity analysis | E12, E6 |
| Scalability modelling | S1 (model, not multi-node) |

## 5. Required plots (brief §15) and where they are
| Plot | File (results/figures/) |
|---|---|
| Recovery latency vs message size | `E5_recovery_latency_vs_message_size.png` |
| Recovery latency vs loss rate | `E7_recovery_and_bytes_vs_loss_rate.png` (top row) |
| Bytes transmitted vs loss rate | `E7_recovery_and_bytes_vs_loss_rate.png` (bottom row) |
| Parity overhead vs recovery time | `E9_parity_overhead_vs_completion.png` |
| CPU cost vs message size | `E10_cpu_cost_vs_message_size.png` |
| Strategy comparison | `E4_strategy_comparison_*.png`, `E2_*`, `E3_*` |
| Adaptive strategy selection | `E4_adaptive_selection.png`, `E8_adaptive_selection.png` |
| Ablation comparison | `E11_ablation_*.png` |
