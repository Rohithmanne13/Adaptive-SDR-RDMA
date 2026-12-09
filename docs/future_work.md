# Future work and publication roadmap

> This is a course project.  It is **not** publishable as it stands, and no
> publication can be guaranteed.  This page lists what would be needed.

## 1. What the current project demonstrates
* A complete, tested software implementation of SDR-style reliability (bitmap,
  SR with RTO/NACK/SACK, XOR and MDS erasure coding with fallback).
* A reproduction of the SDR-RDMA reliability *model* and a simulator that
  agrees with it (R1, R2).
* An online controller that, **in simulation**, tracks the best fixed strategy
  across message sizes, loss rates and link types, and an exact burst-aware
  extension of the paper's completion-time model.
* Honest negative/limiting findings (where the controller loses, e.g. heavy
  bursty loss) — see the final report.

## 2. What remains unresolved
* Does the controller's advantage survive **real** loss processes (not
  Bernoulli/Gilbert)?  Real traces are needed.
* Model mismatch under heavy bursts: the chunk-level two-state Markov model and
  the independence assumptions between submessages/retransmissions are
  approximations; a closed-loop safety margin (cf. Miodek et al., ECRTS'26) or a
  learned correction could help.
* Decision overhead at line rate (31 predictions per message) and its placement
  (host CPU vs NIC/DPA).
* Interaction with congestion control and with many concurrent flows.

## 3. Requires multiple nodes
* Real two-endpoint SDR transfers over UC/RC verbs (e.g. with rdma-core),
  first in one cluster, then with a WAN emulator (netem-like delay/loss on an
  RoCE path, or an emulation appliance).
* Ring/tree Allreduce over several nodes to validate the S1 scalability model.
* Measuring timer accuracy and receive-repost overheads (paper Sec. 5.4.1).

## 4. Requires DPA / BlueField hardware
* Running the official SDR SDK backend (DOCA/Flex IO) and moving the decision
  logic next to the bitmap updates on the DPA.
* Measuring packet rates with the controller enabled (paper Fig. 14–16 style).

## 5. Could be explored with real network packet loss
* Collect inter-site loss traces (the paper's `iperf/` scripts) and fit
  Gilbert/HMM models; replay traces in the simulator.
* Validate that burstiness estimated from SDR bitmaps matches the trace.

## 6. Before a conference submission
| Need | Why |
|---|---|
| Systematic related-work search (hybrid ARQ in wireless/satellite/streaming, adaptive FEC in QUIC/RTP, recent RDMA-WAN work) | novelty must be defensible |
| Comparison with strong baselines: best static configuration per deployment, LoWAR-style fixed FEC, threshold-based adaptive FEC, the paper's MDS(32,8) | show the controller's contribution, not just "adaptive beats fixed" |
| Optimised codecs (ISA-L) and real CPU measurements at 400 Gbit/s | the CPU term must reflect reality |
| Real hardware or emulated-WAN experiments with confidence intervals and tail latency | reviewers expect more than simulation |
| Theory: bounds on regret of the online controller; robustness to model error | stronger contribution |
| Artifact (code, data, scripts) with an evaluation badge | reproducibility norms at SC/SIGCOMM |
| Discussion with the SDR-RDMA authors (or citing their newer work) | avoid duplicating ongoing work |

## 7. Timeline after the course (suggestion)
1. Jan–Feb 2027: verbs-based two-node prototype + WAN emulation.
2. Mar–Apr 2027: trace collection and trace-driven evaluation.
3. May 2027: robustness extension (closed-loop margin), ISA-L integration.
4. Target: a workshop paper first (e.g. an SC or HPDC workshop), then a full
   paper if results hold.
