# Project proposal

**Adaptive and Performance-Aware Software-Defined Reliability for RDMA Communication**

| | |
|---|---|
| Student name | Rohith Sai Manne |
| Student ID | BT2024144 |
| Course | Network-based Computing for HPC and AI (NWC 883) |
| Instructor | Prof. Karthikeyan Vaidyanathan |
| Foundation paper | M. Khalilov et al., *SDR-RDMA: Software-Defined Reliability Architecture for Planetary Scale RDMA Communication*, SC'25, DOI 10.1145/3712285.3759902, arXiv:2505.05366 |
| Date | 31 October 2026 |

## 1. Abstract
RDMA moves data directly between the memories of two computers, and its
reliability (what happens when packets are lost) is normally hard-wired into the
network card. The SDR-RDMA paper shows that, on long, lossy links between
datacenters, no single reliability scheme is best. Selective retransmission
wins for some message sizes and loss rates, and erasure coding wins for others.
The paper exposes a receive-buffer bitmap so that software can implement either
scheme. However, choosing and tuning the scheme is left to the user, and the
paper's performance model assumes that losses are independent. This project
proposes an adaptive controller on top of the bitmap. The controller estimates
the loss rate *and* its burstiness from the bitmap, predicts the completion
time of each candidate scheme with an extended version of the paper's model,
including CPU cost, and chooses one per message. The work will be evaluated in
a reproducible software simulator because only one InfiniBand node (the head node)
is usable by our account and no DPA hardware is available. It will be compared with every fixed strategy, an
oracle, and ablations. No results are claimed in this proposal.

## 2. Introduction
Large AI training jobs are beginning to span several datacenters connected by
links that are thousands of kilometres long. On such links a packet takes
milliseconds to arrive, and losses caused by congestion are common.
Retransmission-based reliability then costs whole round trips, whereas erasure
coding costs extra bandwidth and CPU time. SDR-RDMA makes the choice
programmable. This project studies how to make that choice automatically.

## 3. Background (course concepts used)
RDMA and its verbs/transports (RC, UC, UD), InfiniBand links and MTU, latency vs.
bandwidth, the bandwidth–delay product, message-size effects (eager vs.
rendezvous-like behaviour), Go-Back-N vs. selective repeat, acknowledgements and
timeouts, erasure codes (XOR parity, Reed–Solomon), collective operations (ring
Allreduce) and performance modelling (LogGP-style reasoning).

## 4. Problem statement
Given a message (size S, chunk size c), a link (bandwidth B, round-trip time
RTT) and a loss process whose rate and burstiness change over time, choose the
reliability scheme and its parameters, from SR or EC(k, m) with an XOR or MDS
code, so as to minimise the expected completion time, including CPU time that
cannot be hidden. The choice must be made before the message is sent, using
only information that SDR-RDMA's bitmap provides.

## 5. Motivation
* The paper itself states that optimal completion may need "per-connection
  reliability protocol provisioning" (Sec. 2.1) but offers only an offline
  decision map.
* Its model assumes i.i.d. losses (Sec. 4.2.1). Congestion losses are often
  bursty, and bursts are exactly what single-parity XOR groups cannot repair.

## 6. Research objectives
O1 Re-implement the SDR abstractions and both reliability families in software.
O2 Reproduce the paper's reliability model and selected results.
O3 Design an online, model-predictive controller (selection and parity).
O4 Extend the model to burst losses and CPU cost.
O5 Evaluate against fixed strategies, an oracle, and ablations; quantify
   sensitivity.
O6 Document everything so that another student can reproduce it.

## 7. Research questions
RQ1 Can our simulator reproduce the SDR-RDMA model's completion times?
RQ2 Does an adaptive controller match the best fixed strategy across message
    sizes, loss rates and link types, without knowing the conditions in advance?
RQ3 How much does burst-awareness (vs. an i.i.d. model) matter?
RQ4 How much do message-size awareness, adaptive parity and CPU-awareness
    contribute (ablation)?
RQ5 How sensitive are the conclusions to RTT, bandwidth, timeout settings,
    estimator memory and CPU speed?

## 8. Original paper contributions
(1) analysis of inter-datacenter reliability, (2) the SDR architecture with a
partial-completion bitmap API, (3) DPA offload at line rate, (4) a
simulation/analysis framework for SR vs EC (details: `paper/paper_summary.md`).

## 9. Proposed extensions (one coherent mechanism)
A burst-aware, performance-aware, model-predictive reliability controller:
(a) adaptive SR/EC selection, (b) adaptive parity (k, m, XOR vs MDS),
(c) message- and chunk-size-aware prediction, (d) loss-pattern awareness through
a Markov loss model estimated from the bitmap, and (e) CPU-aware cost.
In addition, a small protocol refinement: parity-aware minimal NACK.
Novelty is assessed in `paper/literature_review.md`. Items (a), (b) and (e)
are known ideas in hybrid-ARQ research applied to a new setting. Item (d) is
the main candidate for a new contribution.

## 10. Technical methodology
C11 library + discrete-event simulator. Chunk protocol with CRC-32. Bitmap
receiver. SR (RTO, NACK, SACK). XOR and Cauchy-RS codes. Bernoulli and
Gilbert–Elliott loss models. Cost model and estimator. Python for experiment
orchestration, statistics and plots. Unit, integration and correctness tests,
including sanitizers.

## 11. System architecture
See `docs/system_architecture.md` (layer and data-flow diagrams).

## 12. Experimental methodology
Experiments R1 (reproduction), R2 (model validation), E1–E12 (see
`docs/experiment_plan.md`), and S1 (scalability model). 5 repetitions per
configuration with warm-up and controlled seeds. Reported: median, IQR and
95 % CI. Message sizes 4 KiB–4 MiB (brief) and 16 MiB–1 GiB (paper scale).
Chunk sizes 4–64 KiB (up to 256 KiB). Loss rates 0–10 % (and 1e-7–1e-4).
Random and burst losses.

## 13. Hardware limitations
Only one usable InfiniBand node (the head node; the cluster's compute nodes are not available to our account) and no BlueField/DPA. Therefore: no independent RDMA
endpoint, no multi-node experiment, no long-haul link, and no DPA
reproduction. All network times are virtual, all losses are simulated, and CPU
costs are measured. The cluster is used for building, testing, CPU
measurements, and optional HCA loopback calibration.

## 14. Expected outcomes
A working, tested implementation; a reproduction of the paper's model results;
evidence (positive or negative) about adaptive selection and burst-awareness; a
report, slides, and a reproducible package.

## 15. Risks and mitigation
| Risk | Mitigation |
|---|---|
| Real RDMA impossible on one usable node | documented software simulator; label all results |
| Artifact needs DPA hardware | reproduce the hardware-independent model part |
| Model mismatch (controller wrong under some losses) | oracle and ablation experiments separate model error from estimation error; report honestly |
| Novelty overlap with hybrid-ARQ work | explicit A/B/C/D classification; narrow claims |
| Time (6 weeks) | software-first plan; experiments automated; weekly milestones |

## 16. Timeline
| Dates (2026) | Work |
|---|---|
| 31 Oct – 4 Nov | paper study, artifact inspection, cluster discovery |
| 5 – 11 Nov | baseline and software loss simulator |
| 12 – 18 Nov | selective retransmission and XOR erasure coding |
| 19 – 25 Nov | adaptive controller |
| 26 Nov – 2 Dec | experiments, tuning, ablations, plots |
| 3 – 10 Dec | report, presentation, documentation, validation, submission |
Biweekly updates: 14 Nov, 28 Nov, 10 Dec.

## 17. References
See `paper/references.bib` (key entries: Khalilov et al. SC'25; SPCL artifact;
IRN; SRNIC; Flor; LoWAR; Cloudburst; Maelstrom; DCP; COMET; Miodek et al.
ECRTS'26; Gilbert 1960; Elliott 1963; Patterson et al. 1988; Wicker &
Bhargava 1999).
