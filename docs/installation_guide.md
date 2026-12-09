# Installation, dependency and build guide

## 1. Dependencies

| Purpose | Required | Version used during development | Notes |
|---|---|---|---|
| C compiler | gcc ≥ 9 or clang ≥ 10 (C11) | gcc 11.4.0 | no RDMA libraries needed |
| Build | GNU make | 4.3 | |
| Math library | libm | glibc | |
| Experiments/analysis | Python ≥ 3.8 with numpy, pandas, scipy, matplotlib | Python 3.10.12, numpy/pandas/scipy/matplotlib from Ubuntu 22.04 + pip | `pip install --user -r requirements.txt` |
| Document generation (optional) | python-docx, python-pptx, openpyxl, reportlab | 1.2.0 / 1.0.2 / 3.1.5 / 5.1.0 | only for `tools/build_deliverables.py` |
| Artifact reproduction (optional) | git, network access | — | `scripts/fetch_artifact.sh` |
| Sanitizers (optional) | gcc/clang with ASan/UBSan | gcc 11.4 | `make sanitize` |
| Cluster calibration (optional) | rdma-core, perftest | — | `scripts/cluster_rdma_microbench.sh` |

Nothing requires root.  No InfiniBand hardware is required to build or run
anything in this project.

## 2. Install
```bash
# 1. get the project (unzip NWC_Project_Complete.zip or copy the folder)
cd NWC_SDR_Adaptive_Project
# 2. Python packages (user-level)
python3 -m pip install --user -r requirements.txt
# 3. build + run all tests
./scripts/build.sh            # or: make && make test
./scripts/build.sh --asan     # additionally run every test under ASan/UBSan
```
Expected final line of `make test`: `== C test binaries: 6 passed, 0 failed ==`.

## 3. Build targets
| Command | Result |
|---|---|
| `make` | `build/libsdr.a`, `build/sdrsim`, `build/tests/**` |
| `make test` | runs all C test binaries |
| `make sanitize` | separate `build-asan/` tree, tests with AddressSanitizer + UBSan |
| `make clean` | removes `build/` and `build-asan/` |
| `make OPT=-O3 CC=clang` | other compiler/optimisation |

## 4. Quick check that everything works (≈ 2 minutes)
```bash
./build/sdrsim run --size 4M --loss 1e-3 --strategy adaptive --trials 50 --out /tmp/a.csv
python3 experiments/scripts/run_experiments.py E4 --quick
```

## 5. On the course cluster
See `docs/cluster_setup.md` (module loads, SLURM script, what to record).
