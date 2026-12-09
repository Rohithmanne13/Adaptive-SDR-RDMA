#!/usr/bin/env bash
# run_all_experiments.sh — the complete pipeline, end to end:
#   environment report -> build + tests -> R1 reproduction -> R2 + E1..E12 -> analysis
#   -> scalability model -> figures -> Excel tables.
# Usage: ./scripts/run_all_experiments.sh [-j N] [--quick]
# Expected time on a 24-thread desktop: ~25 min (quick mode: ~2 min).
set -euo pipefail; cd "$(dirname "$0")/.."
mkdir -p results/logs
./scripts/environment_check.sh > /dev/null
./scripts/build.sh
python3 experiments/scripts/reproduce_artifact_model.py r1
python3 experiments/scripts/run_experiments.py R2 E1 E2 E3 E4 E5 E6 E7 E8 E9 E10 E11 E12 E13 "$@" | tee results/logs/campaign_$(date +%Y%m%d_%H%M%S).log
if [[ " $* " == *" --quick "* ]]; then echo "quick mode: raw results in results/raw/*_quick (not analyzed)"; exit 0; fi
# one process per experiment keeps peak memory low (E3/E4 have >1 million rows)
for e in R2 E1 E2 E3 E4 E5 E6 E7 E8 E9 E10 E11 E12 E13; do python3 experiments/scripts/analyze.py "$e"; done
python3 experiments/scripts/reproduce_artifact_model.py r2
python3 experiments/scripts/scalability_model.py
python3 experiments/scripts/make_figures.py
python3 experiments/scripts/headline_numbers.py
python3 experiments/scripts/paper_figure.py
python3 experiments/scripts/check_paper_numbers.py
python3 experiments/scripts/export_tables.py
echo "done: see results/processed, results/tables, results/figures"
