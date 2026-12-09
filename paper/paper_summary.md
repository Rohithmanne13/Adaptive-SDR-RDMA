# Paper summary — SDR-RDMA (SC'25)

> Everything in this file is a statement about the **original paper or its
> artifact** and is traceable to a section/figure of the paper or to a file in
> the official repository.  Our own hypotheses and results are in other files.

## 1. Verified bibliographic record

| Field | Value | How it was verified (2026-10-31) |
|---|---|---|
| Title | *SDR-RDMA: Software-Defined Reliability Architecture for Planetary Scale RDMA Communication* | arXiv abstract page and PDF |
| Authors (19) | Mikhail Khalilov, Siyuan Shen, Marcin Chrapek, Tiancheng Chen, Kenji Nakano (ETH Zurich); Peter-Jan Gootzen, Salvatore Di Girolamo, Rami Nudelman, Gil Bloch (NVIDIA); Sreevatsa Anantharamu, Mahmoud Elhaddad, Jithin Jose, Abdul Kabbani, Scott Moe, Konstantin Taranov, Zhuolong Yu, Jie Zhang (Microsoft); Nicola Mazzoletti (CSCS); Torsten Hoefler (ETH Zurich & CSCS) | title page of the arXiv PDF |
| Venue | SC'25 — International Conference for High Performance Computing, Networking, Storage and Analysis, St. Louis, MO, USA, November 2025 | htor.ethz.ch publication page (pub=562) |
| DOI | 10.1145/3712285.3759902 | resolves (HTTP 302) to dl.acm.org; ACM page itself returned 403 to automated access |
| arXiv | 2505.05366 (cs.NI); v1 8 May 2025, v2 10 May 2025 | arXiv abstract page |
| Pages / volume | **not verified** (ACM page not accessible) | — |
| Official artifact | https://github.com/spcl/sdr-rdma-artifact — commit `49a24af` (21 Jul 2025) | cloned and inspected; its model run unmodified on the course cluster (18 Nov 2026) |

## 2. Problem and motivation (paper Sec. 1–2)

* AI training is starting to span **several datacenters** (power limits of a
  single site).  Inter-datacenter links have **millisecond RTTs**, drop rates that
  vary by orders of magnitude (Fig. 2: iperf3 UDP between Lugano and Lausanne,
  ~350 km: 1e-4…1e-2 for 1 KiB and 1e-3…>1e-1 for 8 KiB payloads), and very
  large bandwidth-delay products.
* Commodity RDMA NICs implement reliability (Go-Back-N / Selective Repeat) in
  the **ASIC**; changing it takes a silicon generation (3–4 years).
* **There is no single best reliability scheme** (Sec. 2.1, Fig. 3): Selective
  Repeat (SR) suffers whole RTOs when a drop happens in a message that is
  smaller than the bandwidth-delay product; Erasure Coding (EC) recovers in place
  but spends bandwidth on parity, which hurts very large messages.  The best
  choice depends on message size, drop rate, distance and bandwidth, and "may
  require per-connection reliability protocol provisioning" (Sec. 2.1).

## 3. Architecture (paper Sec. 3)

* **SDR SDK / middleware** between unreliable RDMA (UC Writes) and a
  software reliability layer.  Key abstraction: a **receive-buffer bitmap** —
  one bit per *chunk* (a multiple of the MTU) — giving **partial message
  completion**: the application learns exactly which chunks arrived.
* API (Table 1): `context_create`, `qp_create/connect`, `mr_reg`,
  `send_stream_start/continue/end` (streaming send, used for retransmission),
  `send_post` (one-shot send), `recv_post`, `recv_bitmap_get`, `recv_imm_get`,
  `recv_complete`.  **Order-based message matching** avoids exchanging buffer
  metadata.
* Data path: **one RDMA Write-with-immediate per packet** (so reordering does
  not drop whole UC messages).  The 32-bit immediate is split 10 bits message
  ID + 18 bits packet offset + 4 bits user immediate.  A per-packet backend
  bitmap is coalesced into the frontend chunk bitmap.
* **Late packet protection** (Sec. 3.3): NULL memory key after completion plus
  **message generations** (several internal QPs) against ID wrap-around.
* **Backend offload to the NVIDIA DPA** (BlueField-3/ConnectX-8, 256 hardware
  threads, Flex IO/DOCA SDK) with a **multi-channel** design (Sec. 3.4).

## 4. Reliability layers built on the bitmap (paper Sec. 4)

* **SR**: streaming send; per-chunk timeout `RTO = RTT + α·RTT`; receiver sends
  cumulative + selective ACKs encoding its bitmap.
* **EC**: message split into `L = M/k` data submessages of `k` chunks plus `m`
  parity chunks each (2L one-shot sends).  Receiver ACKs once all submessages
  are decodable.  **Fallback**: a fallback timeout `FTO` armed at the first
  arrival; on expiry the receiver NACKs failed submessages, which are then
  delivered with SR.  A global timeout prevents deadlock.
* **Completion-time model** (Sec. 4.2, App. A/B): i.i.d. chunk drops `P_drop`;
  `T_SR = M·T_inj + (E[R_max]−1)(RTO+T_inj) + RTT` with a tail-sum formula for
  `E[R_max]`; EC base time + fallback probability × timeout + expected SR time
  of failed submessages; closed forms for the decode-success probability of
  **XOR modulo-group** codes and **MDS** codes.

## 5. Evaluation (paper Sec. 5)

| Item | What the paper reports |
|---|---|
| Model validation | Python stochastic simulation matches the analytical expectation within 5 % (mean of 1000 samples) |
| Case study | 400 Gbit/s, 3750 km (25 ms RTT); SR with RTO = 3 RTT and SR "NACK" approximated by RTO = 1 RTT; XOR and MDS codes |
| Headline | guided choice/tuning of the reliability algorithm improves mean and 99.9th-percentile Write completion time by up to **5× and 12×** (Sec. 1) |
| EC vs SR map (Fig. 9) | EC beats SR for 128 KiB–1 GiB at 1e-6–1e-2 drop rates; SR slowdowns up to 6.5× (mean) and 12.2× (p99.9) |
| EC configuration | MDS(32,8) selected as "most balanced" — tolerates >1e-2 with ≤20 % bandwidth inflation |
| CPU cost (Fig. 11) | at 400 Gbit/s XOR encoding can be hidden with 4 CPU cores, MDS needs twice as many; XOR falls back to SR at ≈1e-3 for 128 MiB, MDS robust beyond 1e-2 |
| Collectives (Fig. 13, App. C) | ring Allreduce across datacenters: reliability cost accumulates over 2N−2 stages; EC speed-up 3×–6× |
| Hardware (Fig. 14–16) | Israel-1 nodes, BlueField-3, 400 Gbit/s RoCEv2 (Spectrum-X), DOCA 2.9.0: line rate from 512 KiB messages with 20 DPA threads; bitmap chunk-size trade-off; near-linear thread scaling towards 3.2 Tbit/s packet rates |

## 6. Contributions as stated by the authors (Sec. 1)

1. Analysis of inter-datacenter communication challenges.
2. SDR-RDMA architecture decoupling reliability logic from packet processing.
3. Data-path offloading (DPA) for line rate on current/next-generation NICs.
4. A framework to simulate/analyse SDR-based reliability algorithms.

## 7. Limitations (stated or directly implied by the paper)

| Limitation | Where |
|---|---|
| Completion-time model assumes **i.i.d.** chunk drops | Sec. 4.2.1 ("We assume that P_drop is i.i.d for each chunk") |
| SR model is only a **lower bound** for messages longer than the RTO | Sec. 4.2.2 case (2) |
| EC model assumes **full overlap** of encoding with injection | Sec. 4.2.3 |
| Choice of scheme/parameters is **guided/manual** (heat maps), not automatic | Sec. 1, 2.1, 5.2 |
| Small messages (<512 KiB) below RC throughput due to receive repost overhead | Sec. 5.4.1 |
| Message-ID wrap-around safety depends on RTT, link speed and message size | Sec. 3.3.2 |
| Backend acceleration needs NVIDIA DPA (BlueField-3/ConnectX-8) | Sec. 3.4 |

## 8. The official artifact (inspected at commit 49a24af)

| Directory | Content | Runs without BlueField/DPA? |
|---|---|---|
| `sdr-api/` | `sdr.h`, `sdr_mr.h` (API headers), `sdr_write_bw.c` (935-line ib_write_bw-like benchmark), `common/` OOB helpers | headers yes; the benchmark needs the SDR runtime/DOCA, which is **not** in the repository |
| `sdr-model/` | `fct_model.py` (317 lines), `network_params.py`, notebooks `fct_model.ipynb`, `ar_model.ipynb`, pre-rendered plots | **yes** (numpy, matplotlib, tqdm); **run on the course cluster** on 18 Nov 2026 |
| `ec-perf/` (submodule) | XOR-EC (CPU/GPU) and benchmarks of ISA-L, cm256, Leopard | **no on our cluster**: needs CUDA (hard requirement in its CMakeLists), GCC 10+, Google Benchmark, ISA-L (NASM); cloned on the cluster, not buildable |
| `iperf/` | scripts used for the drop-rate measurement of Fig. 2 | needs two sites |

No `LICENSE` file is present, so we do **not** redistribute the artifact; it is
fetched on demand with `scripts/fetch_artifact.sh`.
