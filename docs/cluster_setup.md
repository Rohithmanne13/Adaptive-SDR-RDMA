# Cluster setup and environment inspection

## 1. Confirmed facts about the course cluster (supplied by the student)
| Item | Value |
|---|---|
| Interconnect | InfiniBand |
| Nodes available | **1** |
| NVIDIA DPA / BlueField | **not available** |
| Project period | 31 Oct – 10 Dec 2026 |

### Facts measured on the cluster (31 Oct 2026, `results/env/environment_master.local_*.txt`)
| Item | Value |
|---|---|
| Access | head node `master.local` (shared account; work only in `~/BT2024144/`) |
| OS / CPU | CentOS 7 (kernel 3.10.0-693), Intel Xeon E5-2630 v4, 20 logical CPUs, 220 GB RAM |
| Compilers / Python | gcc 4.8.5, devtoolset-9 gcc 9.3.1 (`/opt/rh/devtoolset-9`), Intel 2018; Python 3.6.8 (numpy only) |
| InfiniBand on the head node | `mlx4_0`, PORT_ACTIVE, MTU 4096; perftest loopback 45.9 Gbit/s, 2.75 µs (4 KiB, one-way) |
| Scheduler | PBS (`/opt/pbs/bin`), queue `workq`, **8 compute nodes** compute00–07 |
| Two-node jobs | jobs submitted directly as `student4` are held by PBS ("too many failed attempts to run"); the shared `~/bin/qsub` wrapper reroutes jobs to run as another user (`student3`) — **not used** for this project (see §7) |
| Sanitizers | not available (libasan/libubsan runtimes missing for gcc 4.8 and gcc 9) |

The student's original constraint "1 node" therefore reflects what the
`student4` account can actually use, not the size of the cluster.

## 2. Step by step on the cluster
```bash
# on the login node
scp NWC_Project_Complete.zip <user>@<cluster>:~ && ssh <user>@<cluster>
unzip NWC_Project_Complete.zip && cd NWC_SDR_Adaptive_Project
module avail 2>&1 | grep -Ei 'gcc|python|mvapich|openmpi'     # find module names
module load gcc python                                       # adapt names
python3 -m pip install --user -r requirements.txt
# get a compute node (SLURM example; adapt partition/account)
salloc -N 1 -c 32 -t 02:00:00          # or: sbatch scripts/run_on_cluster.slurm
./scripts/environment_check.sh         # -> results/env/environment_<host>_<date>.txt
./scripts/build.sh --asan              # build + tests + sanitizers, logs in results/logs/
./scripts/cluster_rdma_microbench.sh   # OPTIONAL perftest loopback calibration
./scripts/run_all_experiments.sh -j 30 # full pipeline (~25-40 min)
```
Keep **every** generated file (`results/env`, `results/logs`, `results/raw`).

## 3. What each inspection command establishes
| Command | Establishes | Cannot establish |
|---|---|---|
| `uname -a`, `/etc/os-release` | kernel, distribution | — |
| `lscpu`, `nproc` | CPU model, cores, SIMD flags | coding throughput (use `sdrsim profile`) |
| `free -h` | memory size | memory bandwidth |
| `gcc --version`, `python3 --version` | toolchain | — |
| `mpirun --version`, `mpiname -a`, `ompi_info`, `ucx_info -v` | MPI flavour/version | whether the job will use IB (check transport env vars) |
| `ibv_devices` | HCAs visible to user space | link state |
| `ibv_devinfo -v`, `ibstat`, `ibstatus` | port state (ACTIVE), rate, MTU, LID | remote side, topology |
| `ls -l /dev/infiniband/` | device files and permissions | performance |
| `ibhosts`, `ibswitches`, `iblinkinfo` | fabric neighbours (may need root) | anything if the port is down |
| `ib_write_bw`, `ib_write_lat` (perftest) | local HCA loopback bandwidth/latency **if run** | behaviour of a remote endpoint or of a long-haul link |
| `sinfo`, `squeue` | scheduler and partitions | — |

## 4. Can we do *real* RDMA experiments?
**Decision rule implemented in `environment_check.sh`:**
* A second independent endpoint requires a **second host**.  With one node,
  `ib_write_bw localhost` (same port) is a **loopback through one HCA**: no
  cable, no switch, no remote memory — useful only as *calibration* of the
  local HCA/PCIe path.
* Two active ports on the same node can be cabled through a switch, but source
  and destination still share the same CPU, memory and PCIe root complex;
  results must be labelled "two-port loopback" and are **not** multi-node.
* Hence with only the head node usable, the reliability experiments are run
  with the **software simulator** (documented fallback).  The cluster is used to
  (1) build and test the code, (2) run every experiment on the cluster CPU so
  CPU-cost measurements (E10, `sdrsim profile`) reflect the cluster, and (3)
  optionally calibrate the DC scenario bandwidth from perftest loopback.

## 5. What to report from the cluster run
* `results/env/environment_*.txt` (verbatim, in the report appendix).
* `results/logs/tests_*.log` (tests executed on the cluster).
* `results/raw/E10/codec_profile.csv` (cluster CPU codec throughput).
* Comparison: development machine vs cluster for E10 and the measured-CPU
  blocks of E11/E12.  All other experiments are deterministic given the seed and
  the CPU profile, so they should reproduce the same virtual completion times
  (apart from measured CPU columns, wall-clock columns, and possible last-digit
  floating-point differences between compilers/libm versions).

## 6. Optional: official `ec-perf` on the cluster
`scripts/reproduce_ec_perf.sh` builds the paper's XOR/ISA-L benchmark. It needs CUDA (a hard requirement in
its CMakeLists), GCC ≥ 10, CMake ≥ 3.16, Google Benchmark and ISA-L/NASM. On the course cluster (no GPU, GCC ≤ 9.3,
no NASM) it was cloned on 18 Nov 2026 but cannot be built; the script now checks this and stops with that message.

### 6a. Running the authors' original model (done, 18 Nov 2026)
```bash
bash cluster_jobs/run_official_artifact.sh     # fetch artifact @49a24af, private libs, run, compare
```
It installs numpy/pandas/matplotlib into `~/BT2024144/pylibs` (`pip3 install --target`, so the shared account is
not changed) and writes `results/logs/cluster/R1_official_cluster.log`.

## 7. Two-node experiments: what is needed
A real two-endpoint test is the only hardware experiment that would add new
evidence (e.g. `ib_write_bw`/`ib_write_lat` between two compute nodes, or a
future verbs-based SDR prototype). `cluster_jobs/two_node_perftest.pbs` is
prepared for it. It needs one of:
1. the course staff to fix why `student4` jobs are held (preferred), or
2. explicit permission from the professor to use the `~/bin/qsub` rerouting
   wrapper (it runs the job as `student3`, opens `o+rx` permissions on the home
   directory and writes an audit log).
Until then, no two-node result exists and none is claimed.

## 8. What was actually run on the cluster (31 Oct 2026)
`cluster_jobs/run_headnode.sh` on the head node at `nice 10`, ≤ 6 workers:
tests with gcc 9.3.1 and gcc 4.8.5 (40/40 each), codec profile (3 repetitions),
perftest loopback, a smoke run of all experiment configurations (0 failed
runs), and E10 in full (400 runs, 12 000 messages, 100 % verified). Results are
in `results/env/`, `results/logs/cluster/`, `results/raw/E10_cluster/` and
`results/cluster_quick/`.

**18 Nov 2026 — authors' original code.** The official artifact was cloned on the cluster at the paper's
commit (`third_party/sdr-rdma-artifact`, 49a24af; git 1.8 has no `-C`, so the checkout was done inside the
folder). Its unmodified `sdr-model/fct_model.py` was run with libraries installed privately in
`~/BT2024144/pylibs` (`pip3 install --target`; numpy 1.19.5, pandas 1.1.5, matplotlib 3.3.4): same verdicts on
the paper's nine statements, outputs identical to our transcription (`results/logs/cluster/R1_official_cluster.log`).
The authors' `ec-perf` benchmark (`third_party/ec-perf`, 328f777) was cloned but cannot be built: it requires
CUDA and C++20 (GCC 10+); the node has no GPU/CUDA, GCC ≤ 9.3 and no NASM. The SDR runtime itself (`sdr-api`)
needs a BlueField-3/ConnectX-8 DPA and DOCA and was not attempted.
