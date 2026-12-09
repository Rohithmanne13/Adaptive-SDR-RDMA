# Cluster environment report (template)

Fill this in from `results/env/environment_<cluster-host>_<date>.txt` produced
by `./scripts/environment_check.sh` on the **cluster compute node**. Copy
values; do not guess. Write "not available" when a command is missing.

| Item | Value (copied from the report) | Command |
|---|---|---|
| Date / job id | | `date`, `$SLURM_JOB_ID` |
| Hostname | | `hostname` |
| OS / kernel | | `/etc/os-release`, `uname -a` |
| CPU model, sockets, cores | | `lscpu` |
| SIMD (avx2 / avx512) | | `lscpu` flags |
| Memory | | `free -h` |
| Compiler | | `gcc --version` |
| Python + packages | | `python3 -c ...` |
| MPI implementation / version | | `mpirun --version`, `mpiname -a` |
| RDMA packages (rdma-core, perftest, OFED) | | `dpkg -l` / `rpm -qa`, `ofed_info -s` |
| HCA(s) | | `ibv_devices` |
| Port state / rate / MTU | | `ibv_devinfo -v`, `ibstat` |
| /dev/infiniband permissions | | `ls -l /dev/infiniband` |
| perftest available | | `command -v ib_write_bw` |
| Scheduler / partition | | `sinfo` |
| BlueField / DPA present | | `lspci` |
| Number of nodes available to the project | 1 (confirmed) | — |
| **Independent second RDMA endpoint?** | **No** (single usable node) | decision rule in `docs/cluster_setup.md` §4 |
| Optional perftest loopback (labelled loopback) | | `scripts/cluster_rdma_microbench.sh` |
| `make test` on the cluster | `[N passed / N failed]` | `scripts/build.sh --asan` |
| Codec profile on the cluster (GB/s per core) | XOR enc `[ ]`, MDS enc `[ ]`, CRC `[ ]` | `build/sdrsim profile --chunk 4096` |

**Conclusion to state in the report:** reliability experiments use the
software simulator (virtual time, simulated losses). The cluster node was used
for building, testing, measuring CPU costs and, optionally, loopback
calibration.
