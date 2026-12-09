# Adaptive and Performance-Aware Software-Defined Reliability for RDMA Communication

NWC 883 — Network-based Computing for HPC and AI · course project ·
student Rohith Sai Manne (BT2024144)

**Foundation paper:** M. Khalilov et al., *SDR-RDMA: Software-Defined Reliability
Architecture for Planetary Scale RDMA Communication*, SC'25 —
DOI [10.1145/3712285.3759902](https://doi.org/10.1145/3712285.3759902),
arXiv [2505.05366](https://arxiv.org/abs/2505.05366), official artifact
[spcl/sdr-rdma-artifact](https://github.com/spcl/sdr-rdma-artifact).

## What this project does (one paragraph)
SDR-RDMA lets software see exactly which chunks of an RDMA message were lost
(a *bitmap*), so lost data can be recovered either by **selective
retransmission** (ask again only for the missing chunks) or by **erasure
coding** (send extra parity so the receiver can rebuild missing chunks). The
paper shows that neither is always best. This project builds an **adaptive
controller** that learns the loss rate **and how bursty the losses are** from
the bitmap. For every message it predicts the completion time of each option
with an extended version of the paper's own model, including CPU cost, and
picks the fastest one. Everything is implemented in C, tested, and evaluated in
a reproducible discrete-event simulator, because only the head node of the course
InfiniBand cluster (head node + 8 compute nodes) is usable by our account and there is no BlueField/DPA.

> **Honesty labels used everywhere:** network times are *virtual* (simulated),
> packet losses are *simulated* (not physical InfiniBand losses), CPU times in
> E10 and codec profiles are *measured*. No multi-node, long-haul or DPA
> experiment was performed.

## Quick start
```bash
python3 -m pip install --user -r requirements.txt   # numpy pandas scipy matplotlib (+ docx/pptx/openpyxl/reportlab)
./scripts/build.sh                                  # build + 40 C tests (add --asan for sanitizers)
./build/sdrsim run --size 4M --loss 1e-3 --burst 8 --strategy adaptive --trials 100 --out /tmp/a.csv
./scripts/run_all_experiments.sh                    # everything: R1, R2, E1–E13, S1, analysis, figures (~25 min on 24 threads)
```

## Repository map
| Path | Content |
|---|---|
| `src/` | C library + `sdrsim` tool (common, baseline, retransmission, erasure_coding, adaptive, simulator, profiler, tools) |
| `tests/` | unit / integration / correctness tests (`make test`, `make sanitize`) |
| `examples/` | compiled API example |
| `experiments/configs/` | JSON definitions of R2 and E1–E13 + scenarios and CPU profiles |
| `experiments/scripts/` | runner, analysis, figures, artifact reproduction (R1/R2), scalability model (S1), table export |
| `scripts/` | environment check, build, run scripts, cluster SLURM job, perftest loopback, artifact fetch |
| `cluster_jobs/` | exact jobs run on the course cluster: head-node run, official-artifact run, PBS probe, prepared two-node perftest |
| `results/` | `raw/` (per-message CSVs, manifests, environment), `processed/`, `tables/`, `figures/`, `env/`, `logs/` |
| `paper/` | paper summary, literature review & novelty classification, original-vs-proposed, gap analysis, reproduction notes, limitations, `references.bib`; **`paper/extended_paper/`: the 2-page extended research paper** (`Adaptive_SDR_RDMA.pdf`, LaTeX source, BibTeX, figures) |
| `docs/` | proposal, architecture, algorithm, implementation, installation, user guide, cluster setup (+ environment report template), API, experiment plan, contribution dossier, test report, results interpretation, reproducibility, troubleshooting, future work, diagrams |
| `report/` | proposal and final report (Markdown sources + DOCX/PDF) |
| `presentation/` | slides (PPTX/PDF) and speaker notes |
| `admin/` | registration spreadsheet (XLSX/CSV) |
| `deliverables/` | everything organised as folders 01–07 + `NWC_Project_Complete.zip` |

## Documentation index
Installation `docs/installation_guide.md` · Usage `docs/user_guide.md` ·
Cluster `docs/cluster_setup.md` · Architecture `docs/system_architecture.md` ·
Algorithms `docs/algorithm.md` · API `docs/api.md` · Experiments
`docs/experiment_plan.md` · Results `docs/results_interpretation.md` ·
Reproducibility `docs/reproducibility.md` · Troubleshooting
`docs/troubleshooting.md` · Future work `docs/future_work.md`.

## Status
* Implementation, tests (incl. sanitizers), experiments R1, R2, E1–E13, S1:
  **done on the development PC** (31 Oct 2026).
* On the course cluster (head node `master.local`, 31 Oct 2026): environment report,
  40/40 tests with gcc 4.8.5 and gcc 9.3.1, IB loopback, codec profile, E10, and a smoke
  run of all experiments — **done**. Two-node run: **blocked** (see `docs/cluster_setup.md` §7).
* Name/ID, professor approval, Google-Sheet sharing, presentation practice:
  **student actions pending**.

## Licence and credits
Project code: MIT (see `LICENSE`). The SDR-RDMA paper and artifact belong to
their authors; the artifact has no licence file and is therefore fetched, not
redistributed (`scripts/fetch_artifact.sh`).
`experiments/scripts/sdr_model_transcribed.py` is a transcription of the
artifact's `fct_model.py` for reproduction purposes, with attribution. The authors' unmodified
`fct_model.py` was also run on the course cluster (`cluster_jobs/run_official_artifact.sh`, 18 Nov 2026);
both give identical numbers (`results/logs/cluster/R1_official_cluster.log`).
Used Claude Code AI agent. I read the SDR-RDMA paper and thought of the possible extensions myself. I then used the Claude Code AI agent to structure them correctly, to check whether each one could be implemented on our course cluster, and to suggest further extensions.
