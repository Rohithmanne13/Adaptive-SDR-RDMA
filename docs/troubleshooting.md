# Troubleshooting

| Symptom | Cause | Fix |
|---|---|---|
| `make: warning: Clock skew detected` and odd test results after editing headers | file timestamps on Windows/WSL (`/mnt/c`) or network file systems | `make clean && make` (the Makefile tracks header dependencies, but skewed clocks can still confuse make) |
| `build/sdrsim not found` from the Python scripts | not built | `./scripts/build.sh` |
| `ModuleNotFoundError: pandas/scipy/matplotlib` | Python packages missing | `python3 -m pip install --user -r requirements.txt` |
| `infeasible loss parameters` | Gilbert model with burst length B too small for loss p (needs p·(1/B)/(1−p) ≤ 1) | larger `--burst` or smaller `--loss` |
| `bad --strategy` | typo | `none`, `sr_rto`, `sr_nack`, `xor:K:M` (m ≤ k), `mds:K:M` (k+m ≤ 256, m ≤ 16, k ≤ 128) |
| Very slow runs | `--data` with large messages, or MDS with big k (unoptimised RS) | use model mode (omit `--data`) for > 16 MiB; reduce `--trials` |
| Messages reported `success=0` | `--strategy none` with loss (expected), or the safety cap (200·(M+P)+100000 transmissions) at extreme loss | check `lost_total`; reduce loss or chunk size |
| `scripts/fetch_artifact.sh` fails | no network / GitHub blocked | copy the artifact repository manually into `third_party/sdr-rdma-artifact` |
| `git: Unknown option: -C` | old git (the cluster has 1.8.3) | fixed in `fetch_artifact.sh` (uses `cd` instead); update the project if you see it |
| `SyntaxError: future feature annotations is not defined` | Python 3.6 (cluster) running a script that needs 3.7+ | fixed for the reproduction scripts; otherwise run with Python ≥ 3.7 |
| `No module named pandas` on the cluster | the cluster's Python 3.6 has numpy only | `pip3 install --target ~/BT2024144/pylibs pandas==1.1.5 matplotlib==3.3.4` and `export PYTHONPATH=~/BT2024144/pylibs` |
| `ec-perf cannot be built … missing CUDA toolkit` | the authors' benchmark requires an NVIDIA GPU + CUDA, GCC 10+ | expected on the course cluster; documented in `paper/reproduction_notes.md` §4 |
| `reproduce_artifact_model.py r2` complains | `results/raw/R2` missing | `python3 experiments/scripts/run_experiments.py R2` |
| `ibv_devinfo: command not found` on the cluster | rdma-core not in PATH / not installed | `module avail rdma`; report it — the project does not need it |
| `ib_write_bw` hangs in `cluster_rdma_microbench.sh` | firewall/port in use, or device name wrong | pass the device explicitly: `./scripts/cluster_rdma_microbench.sh mlx5_0` |
| ASan reports | a real bug — please keep the log | `make sanitize`, attach `results/logs/tests_asan_*.log` |
| Different numbers on another machine | measured CPU profile differs (E10, `cpu=measured` blocks) | expected; everything else is seed-deterministic |
