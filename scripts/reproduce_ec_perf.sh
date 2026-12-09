#!/usr/bin/env bash
# reproduce_ec_perf.sh — OPTIONAL: build the official SDR-RDMA `ec-perf` benchmark
# (github.com/spcl/ec-perf; XOR-EC vs Intel ISA-L, paper Fig. 11).
#
# Status (18 Nov 2026): cloned on the course cluster (third_party/ec-perf, commit 328f777) but it CANNOT be
# built there. Its CMakeLists.txt declares `project(ec-benchmark LANGUAGES CXX CUDA)` and
# `find_package(CUDA REQUIRED)`, and sets CMAKE_CXX_STANDARD 20 (GCC 10+). The cluster head node has no
# NVIDIA GPU / CUDA toolkit, GCC <= 9.3 (devtoolset-9) and no NASM (needed by ISA-L). Building it would
# require modifying the authors' build, so it would no longer be their code. See paper/reproduction_notes.md §4.
# Run this script on a machine that has CUDA >= 11.4, GCC >= 10, CMake >= 3.16 and NASM.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"

missing=()
command -v nvcc  >/dev/null 2>&1 || missing+=("CUDA toolkit (nvcc)")
command -v nasm  >/dev/null 2>&1 || missing+=("NASM (for ISA-L)")
CMAKE=$(command -v cmake3 || command -v cmake || true)
[ -n "$CMAKE" ] || missing+=("CMake >= 3.16")
gccmaj=$(gcc -dumpversion 2>/dev/null | cut -d. -f1 || echo 0)
[ "${gccmaj:-0}" -ge 10 ] || missing+=("GCC >= 10 (found $(gcc -dumpversion 2>/dev/null || echo none))")
if [ ${#missing[@]} -gt 0 ]; then
  echo "ec-perf cannot be built on $(hostname): missing ${missing[*]}" >&2
  echo "(this is the documented result on the course cluster; see paper/reproduction_notes.md §4)" >&2
  exit 2
fi

WITH_EC_PERF=1 "$ROOT/scripts/fetch_artifact.sh"
cd "$ROOT/third_party/ec-perf"
(cd libraries/isa-l && make -f Makefile.unx)
mkdir -p build && cd build && "$CMAKE" .. && make -j"$(nproc)"
echo "built; see third_party/ec-perf/README.md for the benchmark options used in the paper (128 MiB, 64 KiB chunks, k=32, m=8)"
