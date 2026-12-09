#!/bin/bash
# run_official_artifact.sh — run the AUTHORS' ORIGINAL SDR-RDMA model on the course cluster and compare it with
# the paper's published numbers and with this project's transcription.
#
# These are the exact commands used on 18 Nov 2026 on the cluster head node (master.local, CentOS 7,
# Python 3.6.8). Result: same verdicts on the paper's 9 quantitative statements; every output identical to
# the transcription (max. relative difference 3.4e-13). Log: results/logs/cluster/R1_official_cluster.log
#
# Usage (from anywhere):  bash cluster_jobs/run_official_artifact.sh
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT="$(pwd)"
LIBS="${PYLIBS:-$HOME/BT2024144/pylibs}"     # private library folder (does not touch the shared account)

# 1. the authors' repository at the paper's commit (git 1.8 compatible)
bash scripts/fetch_artifact.sh

# 2. Python libraries, installed privately (the cluster's Python 3.6 has numpy but no pandas/matplotlib)
if ! PYTHONPATH="$LIBS" python3 -c "import numpy, pandas, matplotlib" 2>/dev/null; then
  pip3 install -q --target "$LIBS" "numpy==1.19.5" "pandas==1.1.5" "matplotlib==3.3.4" "tqdm<4.65"
fi
export PYTHONPATH="$LIBS" MPLBACKEND=Agg

# 3. the transcription's outputs are needed for the comparison (results/raw/R1); regenerate if absent
[ -f results/raw/R1/fig9_mean_speedup_heatmap.csv ] || python3 experiments/scripts/reproduce_artifact_model.py r1

# 4. run the unmodified official sdr-model/fct_model.py, then compare
mkdir -p results/logs/cluster
{
  echo "== $(date -Is) on $(hostname): official SDR-RDMA artifact model (sdr-model/fct_model.py @ $(cd third_party/sdr-rdma-artifact && git rev-parse --short HEAD)), Python $(python3 -V 2>&1 | cut -d' ' -f2), numpy $(python3 -c 'import numpy; print(numpy.__version__)')"
  /usr/bin/time -f "elapsed %es" nice -n 10 python3 experiments/scripts/reproduce_artifact_model.py r1 --backend official
  echo "== compare official vs transcription"
  python3 experiments/scripts/compare_backends.py
} 2>&1 | tee results/logs/cluster/R1_official_cluster.log
echo "outputs: results/raw/R1_official/, results/processed/R1_official_paper_claims_check.csv"
