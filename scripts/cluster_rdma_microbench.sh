#!/usr/bin/env bash
# cluster_rdma_microbench.sh — OPTIONAL calibration of the local HCA with perftest
# on the single cluster node.  Run INSIDE a job allocation on the compute node.
#
# What this measures: a LOOPBACK through the local HCA (server and client on the
# same node / same port).  It is NOT an independent remote endpoint, crosses no
# switch and no long-haul link, and must be reported as "loopback calibration".
# The numbers can be used to set realistic --bw values for the DC scenario.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; OUT="$ROOT/results/env/perftest_loopback_$(hostname)_$(date +%Y%m%d_%H%M%S).txt"
DEV="${1:-$(ibv_devices 2>/dev/null | awk 'NR==3{print $1}')}"
if ! command -v ib_write_bw >/dev/null; then echo "perftest not installed (ib_write_bw missing)"; exit 1; fi
if [ -z "$DEV" ]; then echo "no RDMA device found"; exit 1; fi
{
echo "# perftest LOOPBACK on $(hostname), device $DEV, $(date -Is) — NOT an independent endpoint"
for T in ib_write_bw ib_write_lat; do
  for S in 4096 65536 1048576; do
    echo "## $T size=$S"
    $T -d "$DEV" -s "$S" -F --report_gbits >/dev/null 2>&1 &   # server
    SP=$!; sleep 1
    $T -d "$DEV" -s "$S" -F --report_gbits localhost 2>&1 | tail -n 4  # client
    wait $SP 2>/dev/null
  done
done
} | tee "$OUT"
echo "saved: ${OUT#$ROOT/}"
