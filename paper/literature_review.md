# Literature review and novelty assessment

Search date: **31 October 2026**.  Sources: the SDR-RDMA paper and its
reference list, arXiv, publisher pages and authors' pages, found through web
searches on: RDMA reliability, software-defined reliability, selective
retransmission, (adaptive) erasure coding, hybrid ARQ, message-size
optimisation, burst-loss recovery, InfiniBand reliability and inter-datacenter
RDMA.  Bibliographic entries are in `references.bib`; every entry states how it
was verified.  **This is a course-project review, not an exhaustive systematic
survey** — a conference submission would need a broader search (see
`docs/future_work.md`).

## 1. Thematic review

### 1.1 Reliability inside RDMA NICs
* **Go-Back-N / Selective Repeat in the NIC.**  Commodity RNICs implement
  retransmission-based reliability in hardware; SDR-RDMA argues that this makes
  new schemes take a silicon generation to deploy [khalilov2025sdr, Sec. 2.2].
  SR is at least as efficient as Go-Back-N [bertsekas1992datanetworks].
* **IRN** [mittal2018irn] and **SRNIC** [wang2023srnic] redesign NIC loss
  recovery with per-connection bitmaps — but the bitmaps are internal to the
  (FPGA) NIC and the reliability scheme is fixed.
* **Flor** [li2023flor] adds selective retransmission over UC on ConnectX-4/5.
* **DCP** (SIGCOMM'25) [li2025dcp] revisits RDMA reliability for *lossy
  fabrics* inside a datacenter with a switch–NIC co-design (lossless control
  plane, lossy data plane): retransmission-based, not FEC, not adaptive.

### 1.2 Forward error correction / erasure coding for transport
* End-to-end FEC for TCP [lundqvist2004tcpfec]; **Maelstrom** — FEC proxy for
  lambda networks [balakrishnan2008maelstrom]; **Cloudburst** — coded packets
  over parallel paths in datacenters [zeng2022cloudburst].
* **LoWAR** [zuo2024lowar] — an FPGA FEC shim under RDMA for lossy WANs
  (ConnectX-5 + Xilinx U200, 40 ms RTT); FEC only, fixed configuration.
* **COMET** (FPL 2026) [qian2026comet] — FPGA packet-arrival tracking for
  erasure-coded multi-path RDMA over lossy WANs at 400 Gbit/s; focuses on the
  tracking hardware, not on choosing between ARQ and FEC.
* Code families: XOR/RAID-style parity [patterson1988raid], Reed–Solomon
  [wicker1999rs], Cauchy-RS [blomer1995cauchy], software erasure codes for
  protocols [rizzo1997erasure].

### 1.3 Adaptive hybrid ARQ / adaptive redundancy (general networking)
* Adapting FEC redundancy and combining proactive (FEC) and reactive (ARQ)
  recovery is an **established idea** in general transport and wireless
  networking (hybrid ARQ).  A recent, close example is **Miodek, Böhmer and
  Herfet (ECRTS 2026)** [miodek2026harq]: a closed-loop controller for the PRRT
  protocol that searches a near-optimal **HARQ coding configuration** under loss
  and deadline constraints and is **aware of encoding/decoding complexity**.
* Burstiness: Gilbert [gilbert1960burst] and Elliott [elliott1963burst] two-state
  models are the classical description of bursty channels; McCann & Fendick
  [mccann2019burstiness] study how erasure coding changes the burstiness of
  residual loss (under Bernoulli losses).

### 1.4 Inter-datacenter RDMA and collectives
* SDR-RDMA [khalilov2025sdr] — the foundation of this project (see
  `paper_summary.md`).  Related: offloaded broadcast/allgather with a software
  bitmap [khalilov2024bcast]; ring collectives [thakur2003mpich]; LogGP assumes
  lossless links [alexandrov1995loggp]; rendezvous protocols over InfiniBand
  [sur2006rendezvous] (course-relevant MPI background).

## 2. Contribution-by-contribution classification

Classes (as required by the project brief): **A** already implemented in the
original paper · **B** already investigated in related research · **C** possible
extension requiring further investigation · **D** potentially novel, supported by
a clear literature gap (**only within the scope of this review**).

| # | Proposed item | What SDR-RDMA already has | What related work has | Class | Our honest claim |
|---|---|---|---|---|---|
| 0 | Receive bitmap, chunk tracking, SR, XOR & MDS EC, EC→SR fallback | all of these (Sec. 3–4) | IRN/SRNIC/Flor bitmaps | **A** | We *re-implement* them in software (baseline), no novelty claimed |
| 1 | Adaptive selection between SR and EC | motivates per-connection provisioning (Sec. 2.1) and shows a static decision map (Fig. 9); **no online controller** | adaptive HARQ (e.g. [miodek2026harq]) | **B** (generally) / **C** (in the SDR-RDMA setting) | We build and evaluate an online, model-predictive selector on top of SDR's bitmap; the *idea* of adaptive ARQ/FEC is not new |
| 2 | Adaptive parity configuration (k, m, code) | sweeps configurations manually, picks MDS(32,8) (Sec. 5.2.1) | adaptive redundancy is standard in adaptive FEC/HARQ | **B** / **C** | Same as 1 — applied to SDR's XOR/MDS submessage layout |
| 3 | Message- and chunk-size-aware decisions | the *analysis* shows strong dependence on message size (Fig. 3, 9) and chunk size (Fig. 15) | — | **C** | The controller uses message size and chunk size explicitly; chunk size is an input, not optimised online |
| 4 | Random- vs **burst**-loss-aware recovery | model assumes **i.i.d.** drops (Sec. 4.2.1); XOR modulo groups give some interleaving | Gilbert–Elliott models; burst analysis of EC [mccann2019burstiness] | **D (candidate)** | **Generalising the SDR-RDMA completion-time model to a Markov (Gilbert) loss process** — exact DP for submessage decode failure + PGF-based SR term — and estimating burstiness online from the SDR bitmap.  We found no RDMA/SDR work doing this; a wider search is required before a publication claim |
| 5 | Performance-aware optimisation (latency, overhead, CPU) | measures CPU cost of XOR vs MDS (Fig. 11) but the model assumes full overlap | complexity-aware HARQ search [miodek2026harq] | **B** / **C** | CPU-in-the-loop timing in the simulator and an "exposed encode/decode time" term in the controller's objective |
| 6 | Parity-aware *minimal* NACK in EC fallback (request only the chunks needed to make a submessage decodable) | paper resends whole failed submessages (k chunks) | incremental redundancy in HARQ is related | **C** | Small, well-defined protocol refinement; we quantify its byte savings |

**Single coherent contribution.**  Items 1–5 are *not* five independent
innovations.  They are facets of one mechanism: a **burst-aware,
performance-aware, model-predictive reliability controller for SDR-style RDMA**
whose decisions follow from an extended version of the paper's own
completion-time model.  The part with the strongest novelty case is item 4
(burst-aware model + online estimation); items 1, 2 and 5 are established
ideas applied to a new setting.

## 3. Gaps that remain open after this project
* No evaluation on **real long-haul links** or with **measured loss traces**
  (our losses are simulated).
* No **hardware** implementation (DPA/NIC) of the controller; no evaluation of
  decision latency at line rate.
* Only XOR and an unoptimised RS code; no comparison against **ISA-L** speed.
* The review covers primarily RDMA/datacenter transport; an exhaustive search
  of the hybrid-ARQ literature (wireless, satellite, streaming) is still needed.
