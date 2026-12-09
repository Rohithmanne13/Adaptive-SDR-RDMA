#!/usr/bin/env bash
# fetch_artifact.sh — clone the OFFICIAL SDR-RDMA artifact (SC'25) into third_party/.
#
# Source verified on 2026-10-31: https://github.com/spcl/sdr-rdma-artifact
# Pinned commit (state inspected for this project): 49a24af61dd1326fa91e0e93062ff2c15ec3f229
# The artifact repository contains no LICENSE file, so it is NOT redistributed
# inside this project; it is fetched on demand and excluded from the ZIP archive.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DEST="$ROOT/third_party/sdr-rdma-artifact"
COMMIT=49a24af61dd1326fa91e0e93062ff2c15ec3f229
mkdir -p "$ROOT/third_party"
if [ ! -d "$DEST/.git" ]; then
  git clone https://github.com/spcl/sdr-rdma-artifact.git "$DEST"
fi
# (cd ...) instead of `git -C`: the course cluster has git 1.8.3, which has no -C option
(cd "$DEST" && git fetch --quiet origin) || true
(cd "$DEST" && git checkout --quiet "$COMMIT")
echo "artifact at $DEST (commit $(cd "$DEST" && git rev-parse HEAD))"
# Optional: the ec-perf submodule (XOR/ISA-L benchmarks, needs CMake, CUDA, Google Benchmark, ISA-L)
if [ "${WITH_EC_PERF:-0}" = "1" ]; then
  git clone https://github.com/spcl/ec-perf.git "$ROOT/third_party/ec-perf" || true
  (cd "$ROOT/third_party/ec-perf" && git submodule update --init --recursive)
fi
