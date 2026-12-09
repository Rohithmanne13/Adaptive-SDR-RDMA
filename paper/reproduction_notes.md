# Reproduction report

**Scope statement.** We reproduced the *hardware-independent* part of SDR-RDMA,
its reliability model, and we validated our own simulator against it. We did
**not** reproduce the DPA/BlueField results, the 400 Gbit/s hardware throughput,
the inter-site iperf measurements, or the ISA-L encoding benchmark. This is
**not a complete reproduction of the paper.**

## 1. Original vs. our configuration
| Item | Original paper | Ours |
|---|---|---|
| Model code | `sdr-model/fct_model.py` (artifact @49a24af) | the **unmodified official file**, run on the course cluster (18 Nov 2026), and our transcription `experiments/scripts/sdr_model_transcribed.py` — identical results |
| Parameters | 400 Gbit/s, RTT 25 ms, RTO 3 RTT, 4 KiB packets, P = 1e-5, EC(32,8) | identical |
| Stochastic samples | notebook: 10–1000 per point | 300 per point (tail check) |
| Simulator | Python stochastic model | our discrete-event C simulator (R2) |
| Hardware | Israel-1, BlueField-3, Spectrum-X 400 Gbit/s, DOCA 2.9.0 | development PC (i7-13700HX, WSL2); course cluster: head node + 8 compute nodes, only the head node usable by our account, no DPA |
| CPU codec benchmark | XOR (AVX-512, OpenMP) vs ISA-L, Xeon 8580 | our scalar XOR and table-driven RS, measured with `sdrsim profile` |

## 2. R1 — paper statements checked with the artifact model
| Paper statement | Model output | Status |
|---|---|---|
| Fig. 3a: SR (RTO = 3 RTT) peak slowdown at P = 1e-5 near 1/P packets | peak 2.53× at 0.5 GiB (131 072 packets; 1/P = 100 000) | reproduced |
| Fig. 3a: above ~32 GiB SR beats EC (parity costs bandwidth) | first size where SR < MDS: 16 GiB | reproduced (within one power-of-two grid step) |
| Fig. 3b: with growing distance, 8 GiB turns from SR-better to EC-better | EC better from 2 250 km (RTT 15 ms) | reproduced |
| Fig. 3c: 128 MiB, drop rates above 1e-4: SR completion grows 3× → 10× | SR-RTO 3.7× … 6.2× on [1e-4, 1e-2] | partially (same multi-RTO plateaus; analytical mean stays below 10×) |
| Sec. 5.2.1: XOR(32,8) falls back at ≈1e-3, MDS(32,8) robust beyond 1e-2 | P(fallback) > 0.5 from 3.7e-3 (XOR), 6.5e-2 (MDS) | reproduced qualitatively (threshold definition) |
| Sec. 5.2.1: MDS(32,8) tolerates > 1e-2 with ≤ 20 % inflation | slowdown 1.02× at ≈1e-2; parity share 20 % | reproduced |
| Fig. 9: EC beats SR for 128 KiB–1 GiB at 1e-6–1e-2; SR slowdown up to ~6.5× | max mean speed-up EC/SR-RTO **6.59×**; EC better in 100 % of those cells | reproduced |
| Fig. 15: P_chunk = 1 − (1 − P)^N for 1–64 MTU | 1e-5 … 6.4e-4 | reproduced |
| Sec. 5.2.1: up to 6.5× mean / 12.2× p99.9 | mean 1.7–3.7×, p99.9 up to 6.2× at 1e-5/1e-4/1e-3 | partially (12.2× is a maximum over the paper's full grid; not recomputed) |

Figures: `results/figures/R1_fig3_reproduction.png`, `R1_fig9_fig10d_reproduction.png`.
Data: `results/raw/R1/*.csv`, `results/processed/R1_paper_claims_check.csv`.

**Official code on the cluster (done, 18 Nov 2026).** The authors' unmodified `sdr-model/fct_model.py`
(github.com/spcl/sdr-rdma-artifact @49a24af) was run on the course cluster head node (master.local, Python
3.6.8, numpy 1.19.5; 6.4 s). It gives the same verdicts on all nine statements, and `compare_backends.py`
reports every output **identical** to our transcription (max. relative difference 3.4e-13). Log:
`results/logs/cluster/R1_official_cluster.log`; data: `results/raw/R1_official/`,
`results/processed/R1_official_paper_claims_check.csv`.

## 3. R2 — our simulator vs the official model
75 configurations: SR-RTO, XOR(32,8) and MDS(32,8); 128 KiB–1 GiB; P = 1e-6–1e-2;
5 repetitions × 20–300 messages; CPU free and paper-mode fallback, to match
the model's assumptions.
| Strategy | Median abs. relative difference (simulation vs model) | Worst case and explanation |
|---|---|---|
| MDS(32,8) | ≈ 0.00 % | — |
| SR-RTO | 0.62 % | −6.2 % at 1 GiB: the artifact code assumes every lost chunk is the last one injected; in the simulator an early loss is retransmitted while the rest of the message is still being injected |
| XOR(32,8) | 0.01 % | −50 % at 128 MiB, P = 1e-2: in the simulator, parity already received keeps repairing chunks during the fallback, while the model treats the fallback as plain SR of k·E[failures] chunks (pessimistic) |
Our C cost model (`sdr_predict`) equals the artifact model to a relative error
below 1e-10 at all 75 points.
Data: `results/processed/R2_model_validation.csv`; figure `R2_model_validation.png`.

## 4. What we could not reproduce and why
| Paper item | Reason |
|---|---|
| DPA offload, thread scaling, packet rates (Fig. 14–16) | no BlueField-3/ConnectX-8, no DOCA; the SDR runtime is not in the artifact |
| 400 Gbit/s RoCE end-to-end tests | one usable node; no second endpoint |
| iperf inter-site drop rates (Fig. 2) | requires two remote sites |
| ISA-L vs XOR encoding throughput (Fig. 11) | `ec-perf` (github.com/spcl/ec-perf @328f777) was cloned on the cluster on 18 Nov 2026 but cannot be built there: its CMakeLists requires CUDA (`project(... LANGUAGES CXX CUDA)`, `find_package(CUDA REQUIRED)`) and C++20 (GCC 10+); the node has no GPU/CUDA, GCC ≤ 9.3 and no NASM for ISA-L. Closest evidence: our own XOR(32,8) encoder on the cluster's Xeon E5-2630 v4 runs at a median 14.4 GB/s per core at 64 KiB chunks (`results/env/cluster_codec_profile.csv`), i.e. 4 cores ≈ 58 GB/s > 50 GB/s, consistent with the paper's statement that XOR can be hidden with 4 cores at 400 Gbit/s. Our MDS encoder is unoptimised and is **not** comparable with ISA-L |
| Ring-Allreduce simulation (Fig. 13) | not re-run with the artifact notebook; our S1 model uses the same recurrence (App. C) with our simulator's stage times |
