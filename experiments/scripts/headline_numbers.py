#!/usr/bin/env python3
"""
headline_numbers.py — compute the headline numbers of the main result (E4: adaptive controller vs fixed
strategies) directly from the processed data, and write them to results/processed/headline_numbers.csv.

Every number quoted in report Section 17.3 (and the abstract / slides) can be traced to a row here.
Nothing is typed in by hand: the inputs are results/processed/E4_adaptive_vs_fixed.csv and
results/processed/E4_summary.csv, both produced by analyze.py from results/raw/E4.

Definitions
  ratio_to_best  = median completion time of the adaptive controller / median completion time of the best
                   fixed strategy *for that configuration* (chosen in hindsight). 1.0 = as good as the best.
  geo-mean       = geometric mean over the 182 E4 configurations (the right average for ratios).
  "beats every fixed strategy" uses a 0.5 % noise margin: ratio_to_best < 0.995.

Run:  python3 experiments/scripts/headline_numbers.py      (before export_tables.py)
"""
from __future__ import annotations

import sys
from pathlib import Path

import numpy as np
import pandas as pd

sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import PROCESSED  # noqa: E402

KEYS = ["p_block", "p_cpu", "p_scenario", "p_size", "p_chunk", "p_loss", "p_burst"]
BEAT_MARGIN = 0.995      # "faster than the best fixed strategy" = more than 0.5 % faster (noise margin)
NEAR_OPTIMAL = 1.05      # "within 5 % of the hindsight optimum"
EPS = 1e-12


def geomean(x) -> float:
    return float(np.exp(np.log(np.asarray(x, dtype=float)).mean()))


def main() -> int:
    avf_f, sum_f = PROCESSED / "E4_adaptive_vs_fixed.csv", PROCESSED / "E4_summary.csv"
    if not avf_f.exists() or not sum_f.exists():
        print(f"missing {avf_f.name} or {sum_f.name}: run analyze.py on E4 first", file=sys.stderr)
        return 1
    avf = pd.read_csv(avf_f)
    avf = avf[avf["adaptive_variant"] == "adaptive"]
    summ = pd.read_csv(sum_f)
    r = avf["ratio_to_best"]
    n = len(avf)
    src_a, src_s = "results/processed/" + avf_f.name, "results/processed/" + sum_f.name

    rows = []

    def add(metric, value, unit, definition, source):
        rows.append({"experiment": "E4", "metric": metric, "value": round(float(value), 4), "unit": unit,
                     "definition": definition, "source": source, "configurations": n})

    add("adaptive_within_5pct_of_best", (r <= NEAR_OPTIMAL).mean() * 100, "% of configs",
        f"share of configurations with ratio_to_best <= {NEAR_OPTIMAL}", src_a)
    add("adaptive_at_least_as_good_as_best", (r <= 1 + EPS).mean() * 100, "% of configs",
        "share of configurations with ratio_to_best <= 1.0", src_a)
    add("adaptive_beats_every_fixed", (r < BEAT_MARGIN).mean() * 100, "% of configs",
        f"share of configurations with ratio_to_best < {BEAT_MARGIN} (more than 0.5 % faster than the best fixed)", src_a)
    add("adaptive_beats_every_fixed_strict", (r < 1 - EPS).mean() * 100, "% of configs",
        "share of configurations with ratio_to_best < 1.0 (any margin, includes noise-level differences)", src_a)
    add("adaptive_best_ratio_to_best", r.min(), "ratio", "minimum ratio_to_best (largest win over the best fixed)", src_a)
    add("adaptive_geomean_ratio_to_best", geomean(r), "ratio", "geometric mean of ratio_to_best", src_a)
    add("adaptive_worst_ratio_to_best", r.max(), "ratio", "maximum ratio_to_best (worst case)", src_a)
    add("adaptive_geomean_speedup_vs_worst_fixed", geomean(avf["speedup_vs_worst"]), "x",
        "geometric mean of (worst fixed median / adaptive median)", src_a)
    add("adaptive_max_speedup_vs_worst_fixed", avf["speedup_vs_worst"].max(), "x",
        "maximum of (worst fixed median / adaptive median)", src_a)

    fixed = summ[summ["strategy_label"] != "adaptive"]
    best = fixed.groupby(KEYS)["median_ms"].min().rename("best_ms")
    m = fixed.merge(best, on=KEYS)
    m["ratio"] = m["median_ms"] / m["best_ms"]
    for label, g in sorted(m.groupby("strategy_label"), key=lambda kv: geomean(kv[1]["ratio"])):
        add(f"fixed_{label}_geomean_ratio_to_best", geomean(g["ratio"]), "ratio",
            f"fixed strategy {label}: geometric mean of its median / best fixed median", src_s)
        add(f"fixed_{label}_worst_ratio_to_best", g["ratio"].max(), "ratio",
            f"fixed strategy {label}: maximum of its median / best fixed median", src_s)

    # E3: parity-aware minimal NACK vs the paper's whole-submessage resend (same configuration, same seeds)
    e3_f = PROCESSED / "E3_summary.csv"
    if e3_f.exists():
        e3 = pd.read_csv(e3_f)
        k3 = KEYS + ["strategy_label"]
        j = (e3[e3["p_request"] == "minimal"].set_index(k3)
             .join(e3[e3["p_request"] == "paper"].set_index(k3), lsuffix="_min", rsuffix="_paper", how="inner"))
        src3 = "results/processed/" + e3_f.name
        lossy = j[j["mean_retx_MB_paper"] > 0]
        red = 1 - lossy["mean_retx_MB_min"] / lossy["mean_retx_MB_paper"]
        ratio = j["median_ms_min"] / j["median_ms_paper"]
        slower = j[ratio > NEAR_OPTIMAL]
        e3_rows = [
            ("minimal_nack_median_retx_byte_reduction", red.median() * 100, "%",
             "median over configurations with retransmissions of 1 - retx bytes(minimal) / retx bytes(paper)", len(lossy)),
            ("minimal_nack_median_completion_ratio", ratio.median(), "ratio",
             "median of median completion (minimal) / median completion (paper)", len(j)),
            ("minimal_nack_slower_than_paper", (ratio > NEAR_OPTIMAL).mean() * 100, "% of configs",
             f"share of configurations where minimal NACK is more than {NEAR_OPTIMAL - 1:.0%} slower than the paper's resend", len(j)),
            ("minimal_nack_slower_at_5_to_10pct_loss", (slower.index.get_level_values("p_loss") >= 0.05).sum(), "configs",
             "of those slower configurations, how many are at 5-10 % packet loss", len(slower)),
            ("minimal_nack_worst_ratio", ratio.max(), "ratio", "maximum of median completion (minimal) / (paper)", len(j)),
        ]
        for metric, value, unit, definition, nconf in e3_rows:
            rows.append({"experiment": "E3", "metric": metric, "value": round(float(value), 4), "unit": unit,
                         "definition": definition, "source": src3, "configurations": nconf})

    out = PROCESSED / "headline_numbers.csv"
    pd.DataFrame(rows).to_csv(out, index=False)
    print(f"wrote {out} ({len(rows)} numbers from {n} E4 configurations)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
