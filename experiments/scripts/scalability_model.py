#!/usr/bin/env python3
"""
scalability_model.py — S1: scalability MODELLING of a ring Allreduce across N
datacenters (clearly NOT a multi-node experiment).

Method (SDR-RDMA Appendix C / Sec. 5.3):
  * ring Allreduce of a B-byte buffer over N datacenters = 2N-2 dependent
    point-to-point stages, each moving B/N bytes over the long-haul link;
  * finish-time recurrence  T(i,r) = max(T(i-1,r-1), T(i,r-1)) + t(i,r-1);
  * the stage durations t are SAMPLED from the empirical completion-time
    distribution of our single-link discrete-event simulator (sdrsim) for a
    message of B/N bytes and each reliability strategy;
  * 4000 Monte-Carlo trials per (N, strategy) -> mean and p99.9.

    python3 experiments/scripts/scalability_model.py [--buffer 128M] [--loss 1e-4 1e-3]
Outputs: results/raw/S1/*.csv (stage samples), results/processed/S1_ring_allreduce_model.csv
"""
from __future__ import annotations

import argparse
import json
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np
import pandas as pd

sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import CONFIGS, PROCESSED, RAW, SDRSIM, load_json, parse_size, stable_seed  # noqa: E402

STRATS = ["sr_rto", "sr_nack", "xor:32:8", "mds:32:8", "adaptive"]


def stage_samples(size: int, loss: float, strat: str, out: Path) -> np.ndarray:
    prof = load_json(CONFIGS / "scenarios.json")["_cpu_profiles"]["paper"]
    scen = load_json(CONFIGS / "scenarios.json")["LH"]
    args = [str(SDRSIM), "run", "--size", str(size), "--chunk", "4096", "--loss", str(loss), "--strategy", strat,
            "--trials", "400", "--warmup", "20", "--seed", str(stable_seed("S1", size, loss)), "--out", str(out)]
    for k, v in list(scen.items()) + list(prof.items()):
        args += [k, str(v)]
    subprocess.run(args, check=True, stderr=subprocess.DEVNULL)
    d = pd.read_csv(out)
    return d.loc[d.success == 1, "completion_us"].to_numpy() / 1e3, " ".join(args[1:])


def ring(samples: np.ndarray, n: int, trials: int, rng: np.random.Generator) -> np.ndarray:
    T = np.zeros((trials, n))
    for _ in range(2 * n - 2):
        t = rng.choice(samples, size=(trials, n))
        T = np.maximum(np.roll(T, 1, axis=1), T) + t
    return T.max(axis=1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--buffer", default="128M")
    ap.add_argument("--loss", nargs="+", type=float, default=[1e-4, 1e-3])
    ap.add_argument("--dcs", nargs="+", type=int, default=[2, 3, 4, 6, 8, 12, 16])
    a = ap.parse_args()
    B = parse_size(a.buffer)
    out = RAW / "S1"
    out.mkdir(parents=True, exist_ok=True)
    jobs = [(n, loss, s) for n in a.dcs for loss in a.loss for s in STRATS]
    def work(j):
        n, loss, s = j
        size = max(4096, B // n)
        f = out / f"stage_N{n}_p{loss:g}_{s.replace(':', '-')}.csv"
        smp, cmd = stage_samples(size, loss, s, f)
        return j, size, smp, cmd
    rows, cmds = [], []
    with ThreadPoolExecutor(20) as ex:
        for (n, loss, s), size, smp, cmd in ex.map(work, jobs):
            rng = np.random.default_rng(stable_seed("S1ring", n, loss, s) % 2 ** 32)
            tot = ring(smp, n, 4000, rng)
            rows.append({"datacenters": n, "loss": loss, "strategy": s, "stage_bytes": size, "stages": 2 * n - 2,
                         "stage_mean_ms": smp.mean(), "mean_ms": tot.mean(), "p99_ms": np.percentile(tot, 99),
                         "p999_ms": np.percentile(tot, 99.9), "lower_bound_ms": (2 * n - 2) * smp.mean()})
            cmds.append(cmd)
    df = pd.DataFrame(rows).sort_values(["loss", "strategy", "datacenters"])
    df.to_csv(PROCESSED / "S1_ring_allreduce_model.csv", index=False)
    (out / "commands.json").write_text(json.dumps(cmds, indent=1))
    print(df.round(2).to_string(index=False))


if __name__ == "__main__":
    main()
