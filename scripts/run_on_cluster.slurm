#!/bin/bash
# run_on_cluster.slurm — SLURM job to run the full pipeline on ONE cluster node.
# Edit partition/account/time to match the course cluster, then: sbatch scripts/run_on_cluster.slurm
#SBATCH --job-name=nwc-sdr-adaptive
#SBATCH --nodes=1
#SBATCH --ntasks=1
#SBATCH --cpus-per-task=32
#SBATCH --time=02:00:00
#SBATCH --output=results/logs/slurm_%j.out
##SBATCH --partition=<PARTITION>
##SBATCH --account=<ACCOUNT>
set -euo pipefail
cd "$SLURM_SUBMIT_DIR"
module load gcc python 2>/dev/null || true
./scripts/environment_check.sh
./scripts/cluster_rdma_microbench.sh || echo "perftest calibration skipped"
./scripts/run_all_experiments.sh -j "${SLURM_CPUS_PER_TASK:-16}"
