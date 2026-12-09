#!/usr/bin/env bash
# run_adaptive.sh — E4 (adaptive vs fixed), E9 (adaptive parity), E11 (ablation).
set -euo pipefail; cd "$(dirname "$0")/.."
python3 experiments/scripts/run_experiments.py E4 E9 E11 "$@"
python3 experiments/scripts/analyze.py E4 E9 E11
