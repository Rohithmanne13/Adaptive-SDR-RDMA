# Adaptive and Performance-Aware Software-Defined Reliability for RDMA Communication

## 1. Title page

**Final project report — NWC 883: Network-based Computing for HPC and AI**

| | |
|---|---|
| Student | Rohith Sai Manne |
| Student ID | BT2024144 |
| Instructor | Prof. Karthikeyan Vaidyanathan |
| Foundation paper | Khalilov et al., *SDR-RDMA: Software-Defined Reliability Architecture for Planetary Scale RDMA Communication*, SC'25, DOI 10.1145/3712285.3759902 |
| Submission date | 10 December 2026 |
| Status of results | Development-PC campaign of 31 Oct 2026; **cluster run on the course cluster head node (master.local) on 31 Oct 2026**: build, 40 tests with two compilers, environment report, IB loopback, codec profile, E10 (real bytes) and a smoke run of every experiment. A two-node run is pending (Section 14). |

> **How to read the numbers in this report.** All network times are *virtual*
> times produced by a discrete-event simulator. All packet losses are
> *simulated*, application-level losses (Bernoulli or Gilbert burst model). They
> are not physical InfiniBand losses. CPU times in Section 18.5 are *measured*.
> No multi-node, long-haul or DPA experiment was performed (only the head node of the cluster was usable by our account; no DPA).

## 2. Abstract
RDMA reliability is normally fixed in the network card. SDR-RDMA (SC'25) moves
it into software by exposing a receive-buffer bitmap, and shows that neither
selective retransmission (SR) nor erasure coding (EC) is always best for
long-haul links. The choice, however, is left to the user, and the paper's
completion-time model assumes independent losses. We built an adaptive
controller that estimates the loss rate and its burstiness from the bitmap,
predicts the completion time of SR and of 30 XOR/MDS(k, m) configurations with
the paper's model extended to Markov (bursty) losses and CPU cost, and selects
the fastest option per message. We implemented the SDR abstractions, SR, XOR
and Reed–Solomon coding and the controller in C (40 tests, sanitizer-clean). We
reproduced the paper's model results (6 of 9 quantitative statements directly)
and validated our simulator against the official model (median error ≤ 0.6 %).
In 182 simulated configurations (4 KiB–128 MiB, 0–10 % loss, random and burst,
long-haul and datacenter links), the controller was within 5 % of the best
fixed strategy chosen in hindsight in 93.4 % of cases. Its geometric-mean
ratio to that hindsight optimum was 0.999, against 1.098 for the best single
fixed strategy. It was up to 9.9× faster than the worst fixed strategy.
Ignoring burstiness made it up to 1.73× slower, and ignoring CPU cost (with
measured codec speeds) up to 2.5×. Its main weakness is heavy loss (5–10 %):
up to 1.22× slower than MDS(32, 8) under bursty loss on the long-haul link,
and up to 1.16× slower for small messages on the datacenter link.

## 3. Introduction
Training very large AI models increasingly uses several datacenters, connected
by links that are thousands of kilometres long. On such links the round-trip
time (RTT) is milliseconds, the bandwidth–delay product is gigabytes, and loss
rates vary over orders of magnitude [khalilov2025sdr, Fig. 2]. RDMA network
cards implement reliability in hardware (Go-Back-N/SR), so a lost packet costs
at least a round trip, and alternatives such as forward error correction cannot
be deployed without new silicon. SDR-RDMA solves the *mechanism* problem: a
software-defined reliability layer on top of unreliable RDMA writes, using a
receive bitmap that tells software exactly which chunks arrived. This project
addresses the *policy* problem left open: **which scheme, with which
parameters, for which message?**

*A 10th-standard explanation* (used in the presentation): we send a book page
by page and some pages get lost. Either the friend tells us which pages are
missing and we resend them (SR), or we add "recovery pages" in advance so the
friend can rebuild a missing page (EC). Our helper looks at the size of the
book, how often pages get lost, and whether they get lost in bunches, and picks
the cheaper method for each book.

![Analogy used in the presentation](../../docs/diagrams/analogy_book.png)

## 4. Background
* **RDMA transports.** RC (reliable, in-NIC retransmission), UC (unreliable;
  a multi-packet write is dropped entirely if one packet is lost), and UD
  (datagrams). SDR uses one-packet UC writes-with-immediate so that a loss
  affects only one packet [khalilov2025sdr, Sec. 3.2].
* **Selective repeat.** Per-chunk timers (RTO = (1+α)·RTT), cumulative and
  selective ACKs, and optionally NACKs; SR is at least as efficient as
  Go-Back-N [bertsekas1992datanetworks].
* **Erasure codes.** XOR parity (RAID-style [patterson1988raid]) repairs one
  loss per group. MDS/Reed–Solomon codes [wicker1999rs] repair any m losses
  among k+m chunks, at a higher CPU cost.
* **Burst losses.** Gilbert–Elliott two-state Markov channels
  [gilbert1960burst, elliott1963burst].
* **Course concepts used.** Latency vs. bandwidth, BDP, message-size regimes,
  ACK/NACK protocols, collectives (ring Allreduce), and performance modelling.

## 5. Related work
In-NIC reliability redesigns (IRN [mittal2018irn], SRNIC [wang2023srnic],
Flor [li2023flor], DCP [li2025dcp]) are retransmission-based with internal
state. FEC for transport and RDMA over WANs includes Maelstrom
[balakrishnan2008maelstrom], Cloudburst [zeng2022cloudburst], LoWAR
[zuo2024lowar] and COMET [qian2026comet]; these use FEC with fixed
configurations. Adaptive hybrid ARQ, which combines proactive and reactive
recovery and adapts redundancy, is established in general transport. A recent
example is Miodek et al. [miodek2026harq], whose controller also accounts for
coding complexity. Our novelty classification (A: in the paper, B: known
elsewhere, C: extension, D: potential gap) is in `paper/literature_review.md`.
Adaptive selection and adaptive parity are **B/C**; the burst-aware
generalisation of the SDR-RDMA completion-time model with online estimation
from the bitmap is the **D candidate**.

## 6. The original SDR-RDMA paper
The SDR SDK extends point-to-point RDMA with a partial-completion bitmap
(Table 1 API; order-based matching; per-packet writes; late-packet protection
with NULL memory keys and generations). Its backend is offloaded to the
NVIDIA DPA (multi-channel, up to 3.2 Tbit/s packet rates). On top of it the
authors build SR (RTO, SACK) and EC (XOR or MDS submessages with an SR
fallback). A completion-time model (i.i.d. losses) and stochastic simulations
show that the best scheme depends on message size, loss, distance and
bandwidth. Guided choice improves mean and p99.9 completion time by up to 5×
and 12×, and MDS(32, 8) is the balanced EC configuration. Details and
limitations: `paper/paper_summary.md`.

## 7. Problem statement
For a message (size S, chunk c) on a link (bandwidth B, RTT), with losses whose
rate *and* burstiness are unknown and may change, choose before transmission a
recovery strategy s ∈ {SR, XOR(k, m), MDS(k, m)} that minimises the expected
completion time including non-hidden CPU time, using only information that the
SDR bitmap exposes.

## 8. Research objectives
O1 software SDR abstractions; O2 reproduce the paper's model; O3 adaptive
controller; O4 burst and CPU extensions of the model; O5 evaluation against
fixed strategies, an oracle, ablations and sensitivity; O6 reproducible
documentation.

## 9. Research questions
RQ1 Does our simulator reproduce the SDR-RDMA model? RQ2 Does adaptation match
the best fixed strategy without prior knowledge? RQ3 Does burst-awareness
matter? RQ4 What does each controller input contribute? RQ5 How sensitive are
the results?

## 10. Proposed contributions
One mechanism with five facets (not five separate innovations): (C1) adaptive
SR/EC selection; (C2) adaptive parity (k, m, XOR vs MDS); (C3) message- and
chunk-size-aware prediction; (C4) loss-pattern awareness via a Markov loss model
estimated from the bitmap; (C5) CPU-aware objective and CPU-in-the-loop
evaluation. In addition, a protocol refinement: the parity-aware minimal NACK.
The contribution-to-experiment map is in `docs/experiment_plan.md` §4.

**How the extensions were developed.** I read the SDR-RDMA paper and thought of the possible extensions myself. I then used the Claude Code AI agent to structure them correctly, to check whether each one could be implemented on our course cluster (one usable InfiniBand node, no DPA), and to suggest further extensions.

## 11. System architecture
![Architecture](../../docs/diagrams/architecture.png)

A C11 library provides the chunk protocol (48-byte header with message id,
chunk id, geometry and CRC-32s), the receive bitmap, a multi-message receive
table, SR (RTO, NACK, SACK), XOR and Cauchy Reed–Solomon codes, the loss models,
a discrete-event simulator, and the controller. The `sdrsim` tool and Python
scripts drive the experiments.

![Data flow of one message](../../docs/diagrams/dataflow.png)

## 12. Algorithm design
**Controller.** For every candidate, compute
`J = E[T_net] + w·E[T_cpu,exposed]` and pick the minimum, subject to parity ≤ data.
There are no hand-tuned thresholds.

![Controller flowchart](../../docs/diagrams/controller_flowchart.png)

**Burst-aware network model.** At chunk level, the loss process is a
two-state Markov chain with marginal loss probability p and P(lost | previous
lost) = q11 (i.i.d. when q11 = p). For SR,
`E[T] = M·T_c + (E[R_max]−1)(RTO_eff + T_c) + RTT` with
`E[R_max] = 1 + Σ_{q≥2}[1 − G_N(1 − p^{q−2})]`, where G_N is the
probability-generating function of the number of first-pass losses. G_N is
computed exactly with a 2×2 matrix power, and it reduces to the paper's
formula for i.i.d. losses. For EC, the probability that a submessage cannot be
decoded is computed exactly by dynamic programming over the transmission order
(state: previous chunk lost?, modulo groups already hit for XOR, or loss count
for MDS). It then enters the paper's EC formula with fallback. **CPU term:**
`max(0, S/enc_rate − S/B)` (encoding that cannot hide behind injection) plus
the expected decode time of the last submessage.
**Estimator:** Beta-smoothed counts of losses and of loss-after-loss pairs in
the first-pass bitmap trace, with forgetting factor λ = 0.9 per message.
**Correctness rules:** success only if the bitmap is full and the
whole-message CRC matches; corrupted chunks are treated as lost; duplicates
never overwrite data. Details and proofs: `docs/algorithm.md`.

## 13. Implementation details
About 3 500 lines of C (`src/`), 950 lines of tests, 1 600 lines of Python. Two
modes: **data mode** (real bytes, real CRC, real XOR/RS encode/decode, measured
CPU) and **model mode** (bitmaps only, for large sweeps). The Gilbert chain
also evolves during idle time, so bursts are correlated in time rather than
per packet. CPU-in-the-loop: parity becomes available only after encoding, and
decoding delays completion. Code quality: `-Wall -Wextra -Wpedantic -Wshadow`
clean; **40 tests in 6 binaries (≈ 207 000 checks) passed, also under
AddressSanitizer and UBSan** (executed on the development PC). Testing included
every single-loss XOR recovery for 28 (k, m) pairs, all 512 loss patterns of
RS(6, 3), corruption and duplicate injection, and an 810-configuration
end-to-end matrix with byte-exact verification. See `docs/implementation_details.md`.

## 14. Experimental environment
| Item | Development PC (all results in this report) | Course cluster |
|---|---|---|
| CPU | Intel Core i7-13700HX, 24 logical CPUs | head node master.local: Intel Xeon E5-2630 v4 @ 2.20 GHz, 20 logical CPUs, 220 GB RAM |
| OS | Ubuntu 22.04.5 on WSL2, kernel 6.18.54.1 | CentOS 7, kernel 3.10.0-693 |
| Compiler / Python | gcc 11.4.0 / Python 3.10.12 | gcc 4.8.5 and devtoolset-9 gcc 9.3.1 / Python 3.6.8 |
| InfiniBand | none | mlx4_0, port ACTIVE, MTU 4096, link layer InfiniBand; perftest **loopback**: 45.9 Gbit/s (1 MiB), 2.75 µs one-way (4 KiB) |
| Second RDMA endpoint | no | 8 compute nodes exist (compute00–07, PBS), but jobs submitted as `student4` are held by PBS ("too many failed attempts to run"); **no two-node run was performed** |
| DPA / BlueField | no | no |
Cluster evidence: `results/env/environment_master.local_20261031_184024.txt`,
`results/env/perftest_loopback_master.local_20261031_184226.txt`,
`results/env/cluster_codec_profile.csv`, `results/logs/cluster/`. On the cluster all
40 tests passed with gcc 4.8.5 and with gcc 9.3.1. Sanitizer runs were **not**
possible there (the libasan/libubsan runtimes are not installed and require
root), so sanitizer evidence comes from the development PC only.

The environment report is generated by `scripts/environment_check.sh`, which
also records what each command can and cannot establish. On one node,
`ib_write_bw` against localhost is a loopback through one HCA, not an
independent endpoint, so the documented simulator fallback applies.

**Scenarios.** LH: 400 Gbit/s, RTT 25 ms (paper case study). DC: 200 Gbit/s,
5 µs (assumed InfiniBand-HDR-like). MET: 100 Gbit/s, 1 ms. MTU 4 KiB, RTO = 3
RTT, FTO slack 0.5 RTT. CPU profile `paper`: XOR 12.5 GB/s and MDS 6.25 GB/s per
core with 4 cores, derived from paper Sec. 5.2.1. `measured`: our codecs on the
executing machine.

## 15. Reproduction methodology
R1 recomputes the paper's model figures and checks 9 quantitative statements
with the artifact's model (`sdr-model/fct_model.py` at commit 49a24af). Because
executing downloaded code was not permitted in the development session, a
function-by-function transcription was run first. The unmodified official file was
then run on the course cluster (18 Nov 2026): every output is identical to the
transcription (max. relative difference 3.4e-13). R2 compares our
simulator (SR-RTO, XOR(32, 8), MDS(32, 8); 128 KiB–1 GiB; 1e-6–1e-2; CPU free)
with the official model. Details: `paper/reproduction_notes.md`.

## 16. Experiment design
13 experiment sets (R2, E1–E12) with 5 repetitions per configuration
(controlled, derived seeds; common random numbers across strategies), 20–300
messages per repetition, and 5 warm-up messages. In total **29 710 simulator runs
and 7 445 120 recorded messages** (plus R1/S1 model computations). E13 added
5 670 runs (1 701 000 messages) on the development PC, and E10 on the cluster
head node added 400 runs (12 000 messages): 35 780 runs in total. Statistics: median of repetition means, IQR,
95 % Student-t CI, pooled p99/p99.9. The brief's grid (4 KiB–4 MiB; 4/16/64
KiB chunks; 0–10 % loss; random/burst) is extended to paper scale (16 MiB–1 GiB;
1e-7–1e-4). Matrix: `docs/experiment_plan.md`.

## 17. Results

### 17.1 Reproduction (R1) and validation (R2)
![R1](../../results/figures/R1_fig3_reproduction.png)

Six of nine paper statements are reproduced directly (e.g. the maximum mean
EC/SR speed-up in the Fig. 9 region is **6.59×**, against the paper's ≈ 6.5×).
Three are reproduced qualitatively or partially: the 3–10× range of Fig. 3c
gives 3.7–6.2×; the XOR fall-back threshold depends on its definition; and the
12.2× p99.9 maximum was not recomputed over the full grid. In R2 the median
absolute difference between our simulator and the official model is **≈ 0 %
(MDS), 0.62 % (SR-RTO) and 0.01 % (XOR)**. Our C cost model equals the official
model to 1e-10. There are two explained deviations: XOR at 1 % loss (the
simulator uses already-received parity during the fallback; the model assumes
plain SR, so it is pessimistic by up to 50 %) and SR at 1 GiB (the model places
every loss at the end of the message; −6 %).

![R2](../../results/figures/R2_model_validation.png)

### 17.2 Baseline, SR and EC (E1–E3)
Without recovery a message is lost with probability 1 − (1 − p_chunk)^M (E1).
For example, at 1 % packet loss a 1 MiB message almost never arrives intact.
SR-RTO suffers whole multiples of 3 RTT. SR-NACK roughly halves the penalty but
keeps an RTO for tail losses. EC is near loss-free until its groups break
(E2/E3 figures). **Minimal NACK** (our extension) cuts retransmitted bytes by a
median of **73 %** (total 195 MB vs 327 MB over E3) at unchanged median
completion time. It is more than 5 % slower in 12.0 % of the 810 configurations
(97), 93 of them at very high loss (5–10 % packet loss), by up to 2.6×, because
the paper's whole-submessage resend gives spare redundancy against a lost
retransmission.

![E2](../../results/figures/E2_selective_retransmission.png)

### 17.3 Adaptive vs fixed strategies (E4) — main result
![E4 heat map, long-haul, random loss](../../results/figures/E4_strategy_comparison_LH_random.png)

| Strategy (E4, 182 configurations) | Geo-mean ratio to best fixed (hindsight) | Worst case |
|---|---|---|
| **adaptive** | **0.999** | **1.22×** |
| MDS(32,8) (best single fixed) | 1.098 | 1.84× |
| SR-NACK | 1.133 | 3.41× |
| XOR(32,8) | 1.164 | 2.86× |
| XOR(8,2) | 1.174 | 2.86× |
| SR-RTO | 1.351 | 7.83× |

The controller is within 5 % of the hindsight optimum in **93.4 %** of
configurations and at least as good in 65.4 %. It beats every fixed strategy by
more than 0.5 % (a margin chosen to ignore noise-level differences) in 6.6 %
(17.6 % without the margin), by up to 2× (0.49), because it can choose configurations outside the
fixed set: MDS(16, 8) at 5–10 % random loss on the long-haul link. Its speed-up over the worst fixed
strategy is 1.47× on average (geo-mean) and up to **9.9×**. On the long-haul
link with random loss it is the best (1.00) in almost every cell (figure above).
Its weak spot is **heavy loss (mostly 5–10 %)**. All 12 configurations where it
is more than 5 % slower than the best fixed strategy are at ≥ 1 % loss. Six are
bursty loss (burst length 8) on the long-haul link, where MDS(32, 8) is up to
1.22× faster (figure below). The other six are small messages (4 KiB–256 KiB)
on the datacenter link, five of them with random loss, where it is up to 1.16×
slower (Section 20).

![E4 heat map, long-haul, burst loss](../../results/figures/E4_strategy_comparison_LH_burst.png)

![Which strategy the controller chose](../../results/figures/E4_adaptive_selection.png)

### 17.4 Message size, chunk size and loss rate (E5–E7)
Recovery latency first grows with message size (more chunks, more chances of
loss) and then becomes negligible relative to injection for multi-GiB messages,
where SR wins. This is the same crossover the paper reports (E5). Across E5,
E6 and E7 the adaptive ratio to the hindsight optimum has a median of 1.000; it
ranges 0.90–1.005 (E5), 0.96–1.03 (E6) and 0.74–1.02 (E7). On the DC link SR is
always chosen, because microsecond RTTs make retransmission almost free.

![E5](../../results/figures/E5_recovery_latency_vs_message_size.png)
![E7](../../results/figures/E7_recovery_and_bytes_vs_loss_rate.png)

### 17.5 Random vs burst losses (E8)
With the burst model the controller is within 5 % of the best fixed strategy
in 94 % of the 36 configurations (worst 1.09×, at 128 MiB, 1 % loss, burst
length 4) and up to 15 % *better* than every fixed strategy (128 MiB, 1 %,
burst length 2). The **burst-blind variant is up to 1.73× slower**
(128 MiB, 1e-4, burst length 2), because an i.i.d. model over-estimates what
XOR modulo groups can repair when losses cluster.

![E8](../../results/figures/E8_random_vs_burst.png)

### 17.6 Adaptive parity (E9)
Compared with all 30 fixed XOR/MDS configurations plus SR at 128 MiB, the
adaptive choice is within 0–3 % of the best configuration. Without adaptive
parity (only SR or XOR(32, 8)) the controller is **2.54× slower** at 1 % random
loss.

![E9](../../results/figures/E9_parity_overhead_vs_completion.png)

### 17.7 CPU and communication overhead (E10, measured)
Every one of 12 000 real-byte transfers was verified byte-exact. Measured CPU
time per 16 MiB message (4 KiB chunks, 1 % loss) was: XOR(32, 8) encode ≈ 10.6
ms; MDS(32, 8) encode ≈ 188 ms (our unoptimised RS); receive processing
(header, CRC, copy) ≈ 48–83 ms. Codec throughput per core is XOR ≈ 2.8–3.2 GB/s,
MDS ≈ 0.11–0.16 GB/s, and CRC-32 ≈ 0.6–0.7 GB/s. At 400 Gbit/s (50 GB/s) such
an RS implementation could not be hidden, so CPU awareness matters (Section 19).

![E10](../../results/figures/E10_cpu_cost_vs_message_size.png)

### 17.8 Results on the course cluster
* **E10 on the cluster head node (real bytes, measured CPU):** 12 000 of 12 000
  transfers were verified byte-exact. Compared with the development PC, XOR
  encoding is 3–6× cheaper, Reed–Solomon about 1.4× cheaper and receive
  processing about 2× cheaper on the Xeon E5-2630 v4 (e.g. 16 MiB, XOR(32,8):
  encode 3.6 ms vs 10.6 ms). Codec throughput per core: XOR ≈ 9.5–17 GB/s,
  Reed–Solomon ≈ 0.06–0.18 GB/s, CRC-32 ≈ 1.2 GB/s
  (`results/env/cluster_codec_profile.csv`).
* **Smoke run on the cluster:** all 13 experiment configurations (5 748
  quick runs) completed with zero failed runs.
* **Authors' original code on the cluster (18 Nov 2026):** the unmodified
  `sdr-model/fct_model.py` (commit 49a24af) was run on the head node
  (`cluster_jobs/run_official_artifact.sh`). It gives the same verdicts on the
  paper's nine statements (six reproduced directly, e.g. 6.59× vs ≈ 6.5×; three
  partially), and its outputs are identical to our transcription (max. relative
  difference 3.4e-13). The authors' `ec-perf` benchmark (Fig. 11) could not be
  built: it requires CUDA and GCC 10+, which the cluster does not have.
* **E13: cluster-calibrated scenario.** The link uses the *measured* IB loopback
  (45.9 Gbit/s; RTT ≈ 4.1 µs derived from the 2.75 µs one-way latency minus
  4 KiB serialisation), and the CPU uses the *measured* cluster codec rates;
  losses are still simulated. Over 162 configurations the controller chose
  SR-NACK in every case, which is correct when a retransmission costs only
  microseconds. It was within 5 % of the best fixed strategy in 96.3 % of them
  (geo-mean 1.005, worst 1.26×). The CPU-blind variant was up to 7.3× slower.
  So inside a cluster the adaptive layer correctly "switches itself off" (pure
  SR); the benefit of EC appears only on long, lossy links.

## 18. Performance analysis
* **When EC wins:** messages near or below the BDP on long links with loss
  ≥ 1e-5, because a retransmission would cost ≥ 1 RTT (25 ms) while parity
  costs ≈ 25 % more injection (≈ 0.7 ms for 128 MiB at 400 Gbit/s).
* **When SR wins:** very large messages (injection ≫ RTT), and intra-cluster
  links (RTT of a few µs).
* **Parity amount:** more parity (m) for higher loss; under bursts, either
  wider interleaving (larger m relative to the burst) or MDS, or giving up on
  EC in favour of SR when bursts are longer than a group can absorb. The
  controller's choices (E4/E8 selection maps) follow exactly these patterns
  without hand-written rules.
* **Bytes on the wire:** EC adds a fixed overhead (m/k); SR adds bytes only
  for losses. Minimal NACK reduces fallback bytes (Section 17.2).
* **Scalability model (S1):** in a ring Allreduce across 2–16 datacenters
  (128 MiB buffer, stage times sampled from our simulator), the reliability
  cost compounds over 2N−2 stages. Adaptive and EC remain 1.6–2.2× (1.9–2.2× at 0.1 % loss) faster than
  SR-NACK and up to 4.1× faster than SR-RTO. This is a *model*, not a multi-node experiment.

![S1](../../results/figures/S1_scalability_ring_allreduce_model.png)

## 19. Ablation studies (E11) and sensitivity (E12)
| Variant (ratio to full controller) | stationary: median / max | non-stationary (4 phases) | measured CPU: geo-mean / max |
|---|---|---|---|
| oracle (true loss parameters) | 1.000 / 1.037 (geo-mean 0.996) | 0.981 | 1.004 / 1.031 |
| no message-size information | 1.000 / 1.100 | 1.012 | — |
| no loss-pattern (burst) information | 1.000 / 1.264 | 1.075 | — |
| no adaptive parity | 1.000 / **2.547** | 1.017 | — |
| no CPU term | 1.000 / 1.091 | 1.020 | **1.343 / 2.503** |
| fixed SR-NACK / XOR(32,8) / MDS(32,8) | up to 2.55 / 2.18 / 1.27 | 1.131 / 1.065 / 1.076 | 1.22 / 1.02 / 1.50 |

Interpretation: the estimator costs at most ≈ 4 % compared with knowing the
true loss parameters. Adaptive parity is the most valuable input under
stationary loss. Burst awareness matters most under bursts and changing
conditions, and CPU awareness becomes decisive when coding is slow. With
changing conditions the controller beats every fixed strategy by 6.5–13 %.
**Sensitivity (E12).** Relative to the best fixed strategy, the controller
stays at 0.92–1.04 across RTT from 5 µs to 100 ms (SR is chosen at µs RTTs and
EC at ms RTTs), 0.94–1.00 across 100–1 600 Gbit/s, 0.97–1.01 across α = 0–4
(SR-RTO degrades from 1.8× to 5.2×), and 0.98–1.02 across 1–32 coding cores
with measured CPU rates. In the non-stationary 4 MiB scenario, the median
completion time varies by only 5.5 % across λ ∈ [0.3, 1.0] (best at λ = 0.9,
29.27 ms; worst at λ = 0.99, 30.88 ms; 95 % CIs of ±0.8–1.8 ms overlap), so the
default λ = 0.9 is not a fragile choice. With the *measured* (slow, unoptimised) codec
rates, the full controller is at a geo-mean of 0.998 of the hindsight optimum
(max 1.18). The CPU-blind variant is at 1.55 (max **13.5×**, in the DC
scenario, where it chooses Reed–Solomon).

![E12](../../results/figures/E12_sensitivity.png)

![E11](../../results/figures/E11_ablation_b0.png)

## 20. Limitations
Simulation only: virtual time, simulated losses, one flow, no reordering, no
congestion control, lossless control path. One usable node (the head node; compute-node jobs held by the scheduler): no real RDMA endpoint and
no DPA. The model is a chunk-level two-state Markov chain with independence
assumptions. These approximations are least accurate at high loss rates,
which is where the controller's weaker results occur: heavy bursty loss on the
long-haul link and heavy loss for small messages on the datacenter link
(model mismatch). Our RS codec is unoptimised. Five repetitions per
configuration. The "best fixed" baseline is chosen in hindsight from noisy
medians. Novelty was assessed by a course-level literature review. Full list:
`paper/limitations.md`.

## 21. Future work
Two-node verbs prototype and WAN emulation; real loss traces; robustness to
model mismatch (closed-loop margin); ISA-L codecs; decision logic on the
DPA/NIC; multi-flow and congestion-control interaction; broader related work.
Roadmap: `docs/future_work.md`. This project is not yet publishable and no
publication is guaranteed.

## 22. Conclusion
Building on SDR-RDMA's bitmap, a model-predictive controller that also models
burstiness and CPU cost chooses near-optimal reliability strategies across a
wide range of simulated conditions, without being told those conditions. It
reproduces the paper's model, quantifies when each scheme wins, and shows
honestly where it falls short. The hardware-independent results are
reproducible end to end with one command. Validating them on real long-haul
RDMA links is the next step.

## 23. References
See `paper/references.bib`. Main entries: Khalilov et al., SC'25 (SDR-RDMA);
SPCL sdr-rdma-artifact @49a24af; Mittal et al., SIGCOMM'18 (IRN); Wang et al.,
NSDI'23 (SRNIC); Li et al., OSDI'23 (Flor); Li et al., SIGCOMM'25 (DCP); Zuo et
al., IWQoS'24 (LoWAR); Zeng et al., INFOCOM'22 (Cloudburst); Balakrishnan et
al., NSDI'08 (Maelstrom); Qian et al., FPL'26 / arXiv 2609.21774 (COMET);
Miodek, Böhmer, Herfet, ECRTS'26; McCann and Fendick, arXiv 1911.03265; Gilbert
1960; Elliott 1963; Patterson, Gibson, Katz 1988; Wicker and Bhargava 1999;
Blömer et al. 1995; Rizzo 1997; RFC 2018; Bertsekas and Gallager.

## 24. Appendices
A. Exact commands: `results/raw/<ID>/manifest.jsonl` (each run's command line and seed).
B. Environment: `results/raw/<ID>/environment.json`, `results/env/environment_*.txt`.
C. Test logs: `results/logs/tests_*.log`, `tests_asan_*.log`.
D. All summary tables: `results/tables/results_tables.xlsx`, `results/tables/*.md`.
