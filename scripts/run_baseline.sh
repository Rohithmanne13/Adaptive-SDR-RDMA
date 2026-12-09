#!/usr/bin/env bash
# run_baseline.sh — E1: baseline message transfer without recovery (software simulator).
set -euo pipefail; cd "$(dirname "$0")/.."
python3 experiments/scripts/run_experiments.py E1 "$@"
python3 experiments/scripts/analyze.py E1
