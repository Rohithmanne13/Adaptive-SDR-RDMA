#!/usr/bin/env bash
# run_erasure_coding.sh — E3 (XOR/MDS erasure coding) and E10 (CPU cost, data mode).
set -euo pipefail; cd "$(dirname "$0")/.."
python3 experiments/scripts/run_experiments.py E3 E10 "$@"
python3 experiments/scripts/analyze.py E3 E10
