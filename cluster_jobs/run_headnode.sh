#!/bin/bash
# run_headnode.sh — lightweight cluster run on the HEAD node (master.local), as user student4.
# Compute-node jobs could not be started directly by student4 (PBS: "job held, too many failed
# attempts to run"), so this runs at low priority (nice 10) with at most 6 parallel workers.
cd "$(dirname "$0")/.."
LOG=results/logs/cluster_headnode_run.log
exec > >(tee "$LOG") 2>&1
echo "== start $(date -Is) on $(hostname) as $(whoami)"
echo "== [1] tests with devtoolset-9 gcc 9.3.1 (second compiler)"
nice -n 10 make clean >/dev/null; nice -n 10 make -j6 CC=/opt/rh/devtoolset-9/root/usr/bin/gcc >/dev/null 2>results/logs/cluster_build_gcc9.err
nice -n 10 make test CC=/opt/rh/devtoolset-9/root/usr/bin/gcc 2>&1 | tee results/logs/cluster_tests_gcc9.log | grep -E "tests,|=="
echo "== [2] rebuild with system gcc 4.8.5 (binary used for all experiments below)"
nice -n 10 make clean >/dev/null; nice -n 10 make -j6 >/dev/null 2>results/logs/cluster_build_gcc48.err; nice -n 10 make test 2>&1 | tee results/logs/cluster_tests_gcc48.log | grep -E "=="
echo "== [3] codec CPU profile (Xeon E5-2630 v4), 3 repetitions x 5 chunk sizes"
for r in 1 2 3; do for c in 1024 4096 16384 65536 262144; do nice -n 10 ./build/sdrsim profile --chunk $c | tail -1; done; done | sed "1i chunk_bytes,k,m,xor_enc_GBps,xor_dec_GBps,mds_enc_GBps,mds_dec_GBps,crc32_GBps" > results/env/cluster_codec_profile.csv
cat results/env/cluster_codec_profile.csv
echo "== [4] perftest LOOPBACK through the head-node HCA (NOT an independent endpoint)"
nice -n 10 ./scripts/cluster_rdma_microbench.sh mlx4_0 > /dev/null 2>&1; ls results/env/perftest_loopback_* 2>/dev/null
echo "== [5] quick smoke run of every experiment (1 rep, <=10 messages)"
nice -n 10 python3 experiments/scripts/run_experiments.py all --quick -j 6 | grep -E "^\["
echo "== [6] E10 full (data mode, measured CPU)"
nice -n 10 python3 experiments/scripts/run_experiments.py E10 -j 6 | grep -E "^\["
echo "== done $(date -Is)"
