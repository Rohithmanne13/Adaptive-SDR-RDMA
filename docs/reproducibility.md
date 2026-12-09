# Reproducibility guide

## Principles
1. **Every number in the report comes from a file in `results/`** produced by
   a script in `experiments/scripts/`.  Nothing is typed in by hand.
2. **Raw data is preserved**: `results/raw/<ID>/<run>.csv` (one row per
   message), `<run>.log` (stderr), `manifest.jsonl` (exact command, seed,
   parameters, exit code, timestamps), `environment.json` (machine, compiler,
   SHA-256 of the `sdrsim` binary, CPU profile, configuration).
3. **Deterministic randomness**: all randomness flows from `--seed`; seeds are
   derived from (experiment, configuration-without-strategy, repetition), so all
   strategies of a configuration share a seed (common random numbers).
4. **Repetitions & statistics**: 5 repetitions per configuration (different
   seeds), 20–300 messages each (depending on size), 5 warm-up messages that are
   simulated but not recorded.  Reported: median of repetition means, IQR,
   mean ± 95 % CI (Student t, 4 d.o.f.), pooled p50/p99/p99.9.
5. **Separation of real and simulated**: virtual network times vs measured CPU
   times are separate columns; losses are always "simulated".

## Re-running everything
```bash
./scripts/run_all_experiments.sh              # build, tests, R1, R2, E1–E13, S1, analysis, figures, tables
```
Single experiment: `python3 experiments/scripts/run_experiments.py E8 && python3 experiments/scripts/analyze.py E8 && python3 experiments/scripts/make_figures.py`.

## Verifying the artifact transcription
```bash
./scripts/fetch_artifact.sh
python3 experiments/scripts/reproduce_artifact_model.py r1 --backend official
python3 experiments/scripts/compare_backends.py      # expects "IDENTICAL"
```
**Done:** on the course cluster (master.local, Python 3.6.8, numpy 1.19.5) on 18 Nov 2026, the UNMODIFIED official `sdr-model/fct_model.py` (commit 49a24af) was run; its outputs are identical to the transcription to floating-point precision (max. relative difference 3.4e-13); log `results/logs/cluster/R1_official_cluster.log`,
data `results/raw/R1_official/`, `results/processed/R1_official_paper_claims_check.csv`.
On the cluster's Python 3.6, install the libraries privately first:
`pip3 install --target ~/BT2024144/pylibs numpy==1.19.5 pandas==1.1.5 matplotlib==3.3.4` and run with
`PYTHONPATH=~/BT2024144/pylibs`. (During the original development session, executing downloaded code was not
permitted, which is why the transcription exists.)

## Versions used for the reported results
See `results/raw/*/environment.json` and `results/env/environment_*.txt`.
Development machine: Intel Core i7-13700HX (24 logical CPUs), Ubuntu 22.04.5
under WSL2 (kernel 6.18.54.1-microsoft-standard-WSL2), gcc 11.4.0, Python 3.10.12.

## Known sources of non-determinism
* measured CPU rates (`cpu=measured` blocks, E10 CPU columns, `sdrsim profile`);
* `sim_wall_us` (wall-clock time of the simulation itself);
* thread scheduling does not affect results (each run is a single-threaded process).
