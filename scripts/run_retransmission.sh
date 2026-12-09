#!/usr/bin/env bash
# run_retransmission.sh — E2: selective retransmission (SR-RTO, SR-NACK).
set -euo pipefail; cd "$(dirname "$0")/.."
python3 experiments/scripts/run_experiments.py E2 "$@"
python3 experiments/scripts/analyze.py E2
