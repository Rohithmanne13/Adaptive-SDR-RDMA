#!/usr/bin/env bash
# build.sh — build the C library, the sdrsim tool and all tests, then run the tests.
#   ./scripts/build.sh            normal build + tests
#   ./scripts/build.sh --asan     additionally run all tests under AddressSanitizer + UBSan
# Logs: results/logs/build_<date>.log and results/logs/tests_<date>.log
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; cd "$ROOT"
mkdir -p results/logs
STAMP="$(date +%Y%m%d_%H%M%S)"
make clean >/dev/null
make -j"$(nproc)" 2>&1 | tee "results/logs/build_${STAMP}.log"
make test 2>&1 | tee "results/logs/tests_${STAMP}.log"
if [ "${1:-}" = "--asan" ]; then
  make sanitize 2>&1 | tee "results/logs/tests_asan_${STAMP}.log"
fi
echo "OK: build/sdrsim ready"
