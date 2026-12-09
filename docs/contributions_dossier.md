# Contribution and experiment dossier (mandatory coverage)

For each of the five contribution workstreams and six experimental
investigations required by `todo.txt`, this page lists: motivation, what the
original paper already does, what we add, the novelty class, the
algorithm/implementation, the configuration, the metrics, the actual results,
an analysis, the limitations and future improvements. Numbers come from
`results/processed` (simulation, development PC, 31 Oct 2026).

## Contribution workstreams

### C1 — Adaptive reliability selection
| Aspect | Content |
|---|---|
| Motivation | No scheme is always best (paper Fig. 3/9); conditions change |
| Original paper | Analyses SR vs EC and offers an offline decision map; no online selection |
| Our extension | Per-message, model-predictive choice between SR and EC |
| Novelty class | B in general (adaptive HARQ), C for SDR-RDMA |
| Algorithm / code | `sdr_ctrl_decide()` — argmin of predicted completion time over 31 candidates |
| Configuration | E4 grid (2 links × 7 sizes × 7 loss rates × 2 patterns), 5 repetitions |
| Metrics | median completion vs the best fixed strategy in hindsight; speed-up vs the worst |
| Results | within 5 % of the hindsight optimum in 93.4 % of 182 configurations; geo-mean 0.999 (best single fixed 1.098); up to 9.9× faster than the worst fixed |
| Analysis | chooses EC on long links for messages up to the BDP, SR for huge messages and µs-RTT links |
| Limitations | simulated losses; hindsight baseline from noisy medians |
| Future | real traces; regret analysis |

### C2 — Adaptive erasure coding and parity configuration
| Aspect | Content |
|---|---|
| Motivation | More parity: robust but costly; the right amount depends on loss |
| Original paper | Manual sweep, picks MDS(32,8) |
| Our extension | (k, m, XOR vs MDS) chosen per message |
| Novelty class | B / C |
| Algorithm / code | candidate set k∈{8,16,32,64}, m∈{1,2,4,8}, m≤k/2; exact decode-failure DP |
| Configuration | E9: 30 fixed EC + SR vs adaptive (128 MiB, 4 loss rates, random/burst) |
| Metrics | completion vs wire overhead (Pareto) |
| Results | adaptive within 0–3 % of the best of 31 fixed; without adaptive parity up to 2.54× slower |
| Analysis | higher m for higher loss; MDS(16,8) at 5–10 % loss beats the paper's (32,8) by up to 2× |
| Limitations | finite candidate set; unoptimised RS |
| Future | rateless/streaming codes; continuous parameter search |

### C3 — Message- and chunk-size-aware optimisation
| Aspect | Content |
|---|---|
| Motivation | Message size decides whether RTT or injection dominates; chunk size changes the chunk loss rate |
| Original paper | Shows the dependence (Fig. 3a, Fig. 15) |
| Our extension | Size and chunk size are explicit inputs of every prediction |
| Novelty class | C |
| Algorithm / code | `sdr_predict(size, chunk, …)`; chunk-level loss from packet-level loss |
| Configuration | E5 (4 KiB–1 GiB), E6 (chunks 4–256 KiB), E11 `no_size` |
| Metrics | recovery latency vs size; completion vs chunk size; ablation ratio |
| Results | E5 ratio to best 0.90–1.005; E6 0.96–1.03; `no_size` up to 1.10× slower |
| Analysis | size awareness matters most around the BDP |
| Limitations | chunk size not optimised online |
| Future | joint chunk-size selection (bitmap resolution vs PCIe/bitmap cost) |

### C4 — Loss-pattern-aware recovery (random vs burst)
| Aspect | Content |
|---|---|
| Motivation | Congestion losses are bursty; bursts break XOR groups |
| Original paper | i.i.d. model (Sec. 4.2.1) |
| Our extension | Markov-loss generalisation of the completion-time model + online burstiness estimation from the bitmap |
| Novelty class | **D candidate** (no RDMA/SDR work found doing this) |
| Algorithm / code | `sdr_pgf_losses`, `sdr_ec_sub_fail_prob` (exact DP), `sdr_est_*` |
| Configuration | E8 burst lengths 1–32 packets; E11 non-stationary phases; unit test vs brute force |
| Metrics | completion vs burst length; aware vs blind ratio |
| Results | burst-blind up to 1.73× slower; burst-aware within 5 % of the best in 94 % of 36 E8 configurations (worst 1.09×), up to 15 % better; non-stationary: `no_pattern` 7.5 % slower |
| Analysis | the blind model over-estimates XOR robustness under clustered losses |
| Limitations | two-state chunk model; heavy bursty loss still up to 1.22× behind MDS(32,8) (E4, long-haul); heavy loss with small messages on the DC link up to 1.16× |
| Future | HMM/multi-state models, closed-loop safety margin |

### C5 — Performance-aware optimisation (latency, throughput, overhead, CPU)
| Aspect | Content |
|---|---|
| Motivation | Coding costs CPU; at 400 Gbit/s slow codecs cannot be hidden |
| Original paper | Measures codec cost (Fig. 11) but assumes full overlap |
| Our extension | CPU-in-the-loop simulation; exposed-CPU term in the objective; minimal NACK to save bytes |
| Novelty class | B / C |
| Algorithm / code | `t_cpu_exposed` in `sdr_predict`; `par_ready`, decode delay in `netsim.c`; `sdr_ec_min_request` |
| Configuration | E10 (data mode, measured), E12 cores/CPU profile, E11 `no_cpu`, E3 minimal NACK |
| Metrics | CPU time per message; goodput; retransmitted bytes |
| Results | with measured codec speed: CPU-blind 1.55× geo-mean, up to 13.5× slower; minimal NACK −73 % retransmitted bytes (median) |
| Analysis | CPU-awareness decides XOR vs MDS when coding is slow; minimal NACK trades robustness for bytes at very high loss |
| Limitations | fixed per-byte CPU rates; no cache/contention model |
| Future | ISA-L, multi-core pipelines, DPA-side coding |

## Experimental investigations

| Investigation | Motivation | Configuration | Metrics | Result (actual) | Limitations |
|---|---|---|---|---|---|
| 1. Baseline reproduction (R1/R2, E1) | trust the foundation | artifact model defaults; 75 validation points | slowdowns, relative error | 6/9 statements reproduced directly, 3 partially (also with the authors' unmodified code on the cluster: identical); simulator vs model median error ≤ 0.62 % | model part only (no DPA/hardware results); transcription run on the dev PC and the authors' unmodified code run on the cluster (18 Nov 2026), identical outputs |
| 2. SR vs EC comparison (E2, E3, E7) | when does each win | 2 links × brief grid; loss sweeps | completion, recovery latency, bytes | EC wins on long links up to the BDP; SR on µs links and multi-GiB messages | simulated losses |
| 3. Adaptive vs both fixed strategies (E4, E8, E9) | does adaptation pay | see C1, C2, C4 | ratio to best/worst fixed | geo-mean 0.999 vs 1.098 (best fixed); worst 1.22 vs ≥ 1.84 | hindsight baseline |
| 4. Ablation (E11) | value of each input | 6 variants, stationary, non-stationary, measured CPU | ratio to full controller | parity ≤ 2.55×, burst ≤ 1.26×, size ≤ 1.10×, CPU ≤ 2.5×; oracle only ~0.4 % better | 5 repetitions |
| 5. Sensitivity (E12, E6) | robustness | RTT 5 µs–100 ms, BW 100–1600 Gbit/s, α 0–4, λ 0.3–1, cores 1–32 | ratio to best | 0.92–1.04 throughout; λ spread 5.5 % | one message size per sweep |
| 6. Scalability modelling (S1) | multi-DC collectives | ring Allreduce 2–16 DCs, stage times from the simulator | mean, p99.9 | adaptive/EC 1.6–2.2× (1.9–2.2× at 0.1 % loss) faster than SR-NACK, up to 4.1× vs SR-RTO | **model**, not multi-node |
