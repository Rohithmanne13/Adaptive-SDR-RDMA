#!/usr/bin/env bash
# =============================================================================
# environment_check.sh — inspect the hardware/software environment of a node.
#
#   ./scripts/environment_check.sh            # writes results/env/environment_<host>_<date>.txt
#
# Safe to run on a login or compute node: read-only commands, nothing is
# installed or changed.  Every command is guarded (`command -v`), because NOT
# EVERY COMMAND EXISTS on every system.  For each check the report states what
# the command ESTABLISHES and what it CANNOT establish.
#
# Decision at the end: are two INDEPENDENT RDMA endpoints available?
#   - One node with one HCA port: NO.  ib_write_bw against localhost on the
#     same port is a LOOPBACK through the local HCA; it is useful to calibrate
#     the local NIC/PCIe path but it is NOT an independent remote endpoint and
#     exercises no InfiniBand link or switch.
#   - Two ACTIVE ports cabled to a switch on the same node: still the same
#     host/memory/PCIe root; acceptable only as a clearly-labelled "two-port
#     loopback", never as a multi-node experiment.
#   Therefore, on the confirmed 1-node cluster, the project uses the software
#   simulator for all reliability experiments (see docs/cluster_setup.md).
# =============================================================================
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT_DIR="$ROOT/results/env"
mkdir -p "$OUT_DIR"
HOST="$(hostname 2>/dev/null || echo unknown)"
STAMP="$(date +%Y%m%d_%H%M%S)"
OUT="$OUT_DIR/environment_${HOST}_${STAMP}.txt"

section() { printf '\n==================== %s ====================\n' "$1"; }
explain() { printf '# ESTABLISHES : %s\n# CANNOT TELL : %s\n' "$1" "$2"; }
run() {   # run "<command line>" only if its first word exists
  local first; first="$(echo "$1" | awk '{print $1}')"
  if command -v "$first" >/dev/null 2>&1; then
    echo "\$ $1"; timeout 20 bash -c "$1" 2>&1 | head -n "${2:-60}"
  else
    echo "\$ $1"; echo "  [not available: '$first' not found]"
  fi
}

{
echo "Environment report — generated $(date -Is) by scripts/environment_check.sh"
echo "Project: Adaptive and Performance-Aware Software-Defined Reliability for RDMA (NWC course project)"

section "OS / kernel"
explain "distribution, kernel version, whether this is a VM/WSL" "nothing about the network fabric"
run "uname -a"; run "cat /etc/os-release" 8
run "systemd-detect-virt"

section "CPU"
explain "CPU model, cores, NUMA layout, SIMD flags (AVX2/AVX-512 matter for XOR/MDS coding speed)" "achievable coding throughput (use: build/sdrsim profile)"
run "lscpu" 30
run "nproc"

section "Memory"
explain "installed and free memory, hugepages" "memory bandwidth"
run "free -h"; run "grep -i huge /proc/meminfo"

section "Compilers / Python"
explain "toolchain needed to build this project (gcc/clang, make, python3 + numpy/pandas/matplotlib)" "-"
run "gcc --version" 1; run "clang --version" 1; run "make --version" 1; run "python3 --version"
run "python3 -c 'import numpy, pandas, matplotlib, scipy; print(\"numpy\", numpy.__version__, \"pandas\", pandas.__version__)'"

section "MPI implementation"
explain "which MPI (MVAPICH2 / Open MPI / Intel MPI) is installed" "whether it was built with InfiniBand/UCX support (check ompi_info / mpiname -a)"
run "mpicc --version" 2; run "mpirun --version" 4; run "mpiname -a" 4; run "ompi_info --parsable" 5; run "ucx_info -v" 5

section "RDMA user-space packages"
explain "presence of rdma-core / libibverbs / perftest" "that the kernel driver is loaded or a port is up"
run "dpkg -l | grep -Ei 'rdma-core|ibverbs|perftest|mlnx|ofed'" 20
run "rpm -qa | grep -Ei 'rdma-core|ibverbs|perftest|mlnx|ofed'" 20
run "ofed_info -s"

section "InfiniBand devices"
explain "HCAs visible to user space (device names, GUIDs)" "link state or speed (see ibv_devinfo / ibstat)"
run "ibv_devices"
run "ls -l /dev/infiniband/"
explain "/dev/infiniband/uverbs* permissions decide whether an ordinary user can open the HCA" "-"

section "Ports / link state"
explain "port state (ACTIVE/DOWN), physical state, LID, rate (e.g. 200 Gb/sec HDR), MTU" "the remote side or the switch topology"
run "ibv_devinfo -v" 80
run "ibstat"
run "ibstatus"
run "rdma link show"

section "Fabric (needs switch connectivity and often root)"
explain "other nodes/switches reachable through the subnet" "anything if the port is not connected; may require privileges"
run "ibhosts" 20; run "ibswitches" 20; run "iblinkinfo" 20; run "sminfo"

section "RDMA benchmarking utilities (perftest)"
explain "whether ib_write_bw / ib_write_lat / ib_send_bw exist for calibration" "performance: they must be RUN (see scripts/cluster_rdma_microbench.sh)"
for t in ib_write_bw ib_write_lat ib_read_bw ib_send_bw ib_send_lat; do
  if command -v "$t" >/dev/null 2>&1; then echo "  $t: $(command -v $t)"; else echo "  $t: not found"; fi
done

section "Scheduler"
explain "batch system used to obtain the node (SLURM/PBS)" "-"
run "sinfo" 15; run "squeue -u $USER" 10; run "qstat" 10
echo "SLURM_JOB_ID=${SLURM_JOB_ID:-<none>}  SLURM_NODELIST=${SLURM_NODELIST:-<none>}"

section "NVIDIA BlueField / DPA (expected: NOT available)"
explain "presence of BlueField DPUs or DOCA/FlexIO SDK" "-"
run "lspci | grep -i -E 'mellanox|nvidia|bluefield'" 20
run "ls /opt/mellanox/doca"

section "Independent-endpoint assessment"
ACTIVE=0
if command -v ibv_devinfo >/dev/null 2>&1; then
  ACTIVE=$(ibv_devinfo 2>/dev/null | grep -c "PORT_ACTIVE")
fi
echo "ACTIVE InfiniBand ports on this node: $ACTIVE"
echo "Nodes available to this project (confirmed by the student): 1"
if [ "$ACTIVE" -ge 2 ]; then
  echo "Two active ports exist: a two-port LOOPBACK is possible, but it is the same host — label it as such."
fi
echo "CONCLUSION: no second, independent RDMA endpoint (no second node). Real long-haul or multi-node"
echo "reliability experiments are NOT possible; use the software simulator (build/sdrsim) and label all"
echo "network times as virtual and all losses as simulated. Local perftest loopback numbers may be used only"
echo "as calibration of the local HCA path (scripts/cluster_rdma_microbench.sh)."
} | tee "$OUT"

echo
echo "report written to: ${OUT#$ROOT/}"
