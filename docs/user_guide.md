# User guide — execution and experiments

## 1. `sdrsim` in five commands
```bash
# one strategy, 200 messages of 4 MiB, 0.1 % random packet loss, long-haul link (defaults: 400 Gbit/s, 25 ms RTT)
./build/sdrsim run --size 4M --loss 1e-3 --strategy sr_nack --trials 200 --out sr.csv
# erasure coding, burst losses (mean burst 8 packets), minimal NACK fallback
./build/sdrsim run --size 4M --loss 1e-3 --burst 8 --strategy mds:32:8 --request minimal --out ec.csv
# the adaptive controller, with measured CPU rates of this machine
./build/sdrsim run --size 128M --loss 1e-3 --strategy adaptive --calibrate --trials 50 --out ad.csv
# intra-cluster-like link (assumed 200 Gbit/s, 5 us RTT), real bytes moved and verified
./build/sdrsim run --bw 200 --rtt-us 5 --size 1M --loss 1e-2 --strategy xor:32:8 --data --out dc.csv
# what does the model predict for every candidate?
./build/sdrsim predict --size 128M --loss 1e-3 --burst 8
```
`./build/sdrsim help` lists every option.  The stderr summary line shows how many
messages succeeded and the mean completion time.

### Output columns (one row per message)
`completion_us` virtual completion time · `lossless_us` loss-free reference ·
`slowdown` ratio · `tx_chunks`, `retx_chunks`, `parity_chunks`, `wire_bytes`,
`parity_bytes`, `retx_bytes`, `overhead_ratio` · `initial_lost`, `lost_total`,
`ec_recovered`, `duplicates`, `rejected`, `rto_events`, `nack_events`,
`fallback` · `cpu_encode_us`, `cpu_decode_us`, `cpu_rx_us` (measured, data mode) ·
`pred_us` model prediction · `est_p`, `est_q11` estimator state (adaptive) ·
`strategy_used` the strategy actually used for that message.

## 2. Experiment pipeline
```bash
python3 experiments/scripts/run_experiments.py E4            # one experiment (all reps)
python3 experiments/scripts/run_experiments.py all --quick   # smoke test of every config
python3 experiments/scripts/analyze.py E4                    # statistics
python3 experiments/scripts/make_figures.py                  # all figures with data
python3 experiments/scripts/headline_numbers.py              # headline numbers of the main results (E4, E3)
python3 experiments/scripts/paper_figure.py                  # figures of the 2-page paper (paper/extended_paper/)
python3 experiments/scripts/check_paper_numbers.py           # recompute every number in the 2-page paper and check it
python3 experiments/scripts/export_tables.py                 # results_tables.xlsx
./scripts/run_all_experiments.sh                             # everything, end to end
```

| ID | Question | Config |
|---|---|---|
| R1 | Does the official model reproduce the paper's figures/claims? | `reproduce_artifact_model.py r1` (transcription) or `r1 --backend official` (authors' unmodified code; on the cluster: `cluster_jobs/run_official_artifact.sh`) |
| R2 | Does our simulator agree with the official model? | `R2_model_validation.json` |
| E1 | Baseline (no recovery) | `E1_baseline.json` |
| E2 | Selective retransmission | `E2_retransmission.json` |
| E3 | XOR/MDS EC (+ minimal NACK) | `E3_erasure_coding.json` |
| E4 | Adaptive vs fixed strategies | `E4_adaptive.json` |
| E5 | Message size | `E5_message_size.json` |
| E6 | Chunk size | `E6_chunk_size.json` |
| E7 | Loss rate | `E7_loss_rate.json` |
| E8 | Random vs burst | `E8_loss_pattern.json` |
| E9 | Adaptive parity | `E9_adaptive_parity.json` |
| E10 | CPU & communication overhead (real bytes) | `E10_overhead.json` |
| E11 | Ablation | `E11_ablation.json` |
| E12 | Sensitivity (RTT, BW, α, λ, cores, CPU profile) | `E12_sensitivity.json` |
| E13 | Cluster-calibrated scenario (measured IB loopback + cluster CPU) | `E13_cluster_calibrated.json` |
| S1 | Scalability **model** (ring Allreduce) | `scalability_model.py` |

### Writing a new experiment
Copy a JSON file in `experiments/configs/`, change `id`, `title`, and the
`grid` (every key is an `sdrsim` flag, plus `scenario` ∈ {LH, MET, DC} and
`--strategy` which may be `adaptive/<ablation>`).  Optional: `"cpu":
"paper" | "measured" | "none"`, `"reps"`, `"trials_cap"`.

## 3. Interpreting results
See `docs/results_interpretation.md`.
