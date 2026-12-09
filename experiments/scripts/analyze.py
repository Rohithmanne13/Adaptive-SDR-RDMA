#!/usr/bin/env python3
"""
analyze.py — turn raw per-message CSVs into per-configuration statistics.

    python3 experiments/scripts/analyze.py E4            # one experiment
    python3 experiments/scripts/analyze.py all

Outputs (per experiment <ID>)
    results/processed/<ID>_per_rep.csv   one row per (configuration, strategy, repetition)
    results/processed/<ID>_summary.csv   one row per (configuration, strategy):
         median / IQR / mean / std / 95% CI (Student t over repetitions) of the
         per-repetition mean completion time, pooled p50/p99/p99.9 over all
         messages, success rate, bytes, parity/retransmission overhead, CPU.
    results/tables/<ID>_summary.md       compact Markdown table (median +- CI)

Statistics are computed ONLY from the raw files; nothing is filled in by hand.
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

import numpy as np
import pandas as pd
from scipy import stats

sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import PROCESSED, RAW, TABLES, parse_size  # noqa: E402

PARAM_ORDER = ["block", "cpu", "scenario", "rtt-ms", "bw", "alpha", "cores", "lambda", "size", "chunk", "loss", "burst",
               "phases", "request", "fallback", "data"]


def load_raw(eid: str, raw: Path = RAW) -> pd.DataFrame:
    d = raw / eid
    files = sorted(f for f in d.glob("*.csv") if f.name != "codec_profile.csv")
    if not files:
        raise FileNotFoundError(f"no raw CSV files in {d}")
    df = pd.concat((pd.read_csv(f) for f in files), ignore_index=True)
    # labels look like "scenario=LH;--size=16M;...;strategy=xor:32:8;ablation=none;rep=0;..."
    parsed = df["label"].str.split(";").apply(lambda xs: dict(x.split("=", 1) for x in xs if "=" in x))
    pf = pd.DataFrame(list(parsed)).rename(columns=lambda c: c.lstrip("-"))
    for c in pf.columns:
        df["p_" + c] = pf[c].values
    df["strategy_label"] = np.where(df["p_ablation"].fillna("none") == "none", df["p_strategy"],
                                    df["p_strategy"] + "/" + df["p_ablation"].fillna("none"))
    if "p_size" in df:
        df["size_bytes"] = df["p_size"].map(parse_size)
    if "p_chunk" in df:
        df["chunk_bytes"] = df["p_chunk"].map(parse_size)
    df["completion_ms"] = df["completion_us"] / 1e3
    return df


def config_cols(df: pd.DataFrame) -> list[str]:
    cols = []
    for k in PARAM_ORDER:
        c = "p_" + k
        if c in df.columns and df[c].nunique(dropna=False) >= 1 and df[c].notna().any():
            cols.append(c)
    return cols


def ci95(x: np.ndarray) -> float:
    x = x[~np.isnan(x)]
    if len(x) < 2:
        return float("nan")
    return float(stats.t.ppf(0.975, len(x) - 1) * x.std(ddof=1) / np.sqrt(len(x)))


def summarize(df: pd.DataFrame):
    cfg = config_cols(df)
    # blank configuration keys (a column used by only some blocks) break joins on NaN; use "-" instead
    df = df.copy()
    df[cfg] = df[cfg].fillna("-")
    keys = cfg + ["strategy_label"]
    ok = df[df["success"] == 1]
    per_rep = df.groupby(keys + ["p_rep"], dropna=False).agg(
        messages=("success", "size"),
        success_rate=("success", "mean"),
        verified_rate=("verified", "mean"),
        mean_completion_ms=("completion_ms", "mean"),
        mean_slowdown=("slowdown", "mean"),
        mean_wire_bytes=("wire_bytes", "mean"),
        mean_retx_bytes=("retx_bytes", "mean"),
        mean_parity_bytes=("parity_bytes", "mean"),
        mean_overhead_ratio=("overhead_ratio", "mean"),
        fallback_rate=("fallback", "mean"),
        mean_cpu_encode_us=("cpu_encode_us", "mean"),
        mean_cpu_decode_us=("cpu_decode_us", "mean"),
        mean_cpu_rx_us=("cpu_rx_us", "mean"),
        mean_pred_ms=("pred_us", lambda s: s.mean() / 1e3),
    ).reset_index()
    # completion statistics must only use successful messages
    succ_rep = ok.groupby(keys + ["p_rep"], dropna=False)["completion_ms"].mean().rename("mean_completion_ms_ok")
    per_rep = per_rep.merge(succ_rep.reset_index(), on=keys + ["p_rep"], how="left")

    # ---- vectorized aggregation (one pass per statistic; no per-group filtering) ----
    G = lambda frame: frame.groupby(keys, dropna=False)
    rep_stats = G(per_rep)["mean_completion_ms_ok"].agg(
        reps="size",
        median_ms=lambda x: float(np.nanmedian(x)) if x.notna().any() else np.nan,
        q25_ms=lambda x: float(np.nanpercentile(x, 25)) if x.notna().any() else np.nan,
        q75_ms=lambda x: float(np.nanpercentile(x, 75)) if x.notna().any() else np.nan,
        mean_ms="mean",
        std_ms="std",
        ci95_ms=lambda x: ci95(x.to_numpy(dtype=float)))
    msg_stats = G(df).agg(
        messages=("success", "size"), success_rate=("success", "mean"), verified_rate=("verified", "mean"),
        lossless_ms=("lossless_us", lambda x: x.mean() / 1e3),
        mean_wire_MB=("wire_bytes", lambda x: x.mean() / 1e6), mean_retx_MB=("retx_bytes", lambda x: x.mean() / 1e6),
        mean_parity_MB=("parity_bytes", lambda x: x.mean() / 1e6), mean_overhead_ratio=("overhead_ratio", "mean"),
        fallback_rate=("fallback", "mean"), mean_cpu_encode_us=("cpu_encode_us", "mean"),
        mean_cpu_decode_us=("cpu_decode_us", "mean"), mean_cpu_rx_us=("cpu_rx_us", "mean"),
        mean_pred_ms=("pred_us", lambda x: x.mean() / 1e3), size_bytes_msg=("size", "first"))
    ok_stats = G(ok).agg(
        p50_ms=("completion_ms", lambda x: np.percentile(x, 50)), p99_ms=("completion_ms", lambda x: np.percentile(x, 99)),
        p999_ms=("completion_ms", lambda x: np.percentile(x, 99.9)), max_ms=("completion_ms", "max"),
        mean_slowdown=("slowdown", "mean"), mean_ok_us=("completion_us", "mean"))
    used = df.groupby(keys + ["strategy_used"], dropna=False).size().rename("n").reset_index()
    tot = used.groupby(keys, dropna=False)["n"].transform("sum")
    used["share"] = used["n"] / tot
    top = used.sort_values("n", ascending=False).drop_duplicates(keys).set_index(keys)[["strategy_used", "share"]]
    top.columns = ["top_choice", "top_choice_share"]
    summ = rep_stats.join(msg_stats, how="left").join(ok_stats, how="left").join(top, how="left").reset_index()
    summ["goodput_Gbps"] = summ["size_bytes_msg"] * 8 / (summ["mean_ok_us"] * 1e-6) / 1e9
    summ = summ.drop(columns=["mean_ok_us"])
    # restore blanks so numeric configuration columns stay numeric in the CSV
    summ[cfg] = summ[cfg].replace("-", np.nan)
    per_rep[cfg] = per_rep[cfg].replace("-", np.nan)
    return per_rep, summ


def best_fixed_comparison(summ: pd.DataFrame) -> pd.DataFrame:
    """For each configuration: adaptive vs. best and worst fixed strategy (by median of rep means)."""
    cfg = [c for c in summ.columns if c.startswith("p_")]
    out = []
    for k, g in summ.groupby(cfg, dropna=False):
        fixed = g[~g["strategy_label"].str.startswith("adaptive") & (g["strategy_label"] != "none")]
        fixed = fixed[fixed["success_rate"] >= 0.999]
        if fixed.empty:
            continue
        b = fixed.loc[fixed["median_ms"].idxmin()]
        w = fixed.loc[fixed["median_ms"].idxmax()]
        for _, a in g[g["strategy_label"].str.startswith("adaptive")].iterrows():
            r = dict(zip(cfg, k if isinstance(k, tuple) else (k,)))
            r.update({"adaptive_variant": a["strategy_label"], "adaptive_ms": a["median_ms"], "adaptive_p99_ms": a["p99_ms"],
                      "adaptive_top_choice": a["top_choice"], "adaptive_top_share": a["top_choice_share"],
                      "best_fixed": b["strategy_label"], "best_fixed_ms": b["median_ms"], "best_fixed_p99_ms": b["p99_ms"],
                      "worst_fixed": w["strategy_label"], "worst_fixed_ms": w["median_ms"],
                      "ratio_to_best": a["median_ms"] / b["median_ms"], "speedup_vs_worst": w["median_ms"] / a["median_ms"],
                      "adaptive_success": a["success_rate"]})
            out.append(r)
    return pd.DataFrame(out)


def to_markdown(summ: pd.DataFrame, max_rows: int = 400) -> str:
    cfg = [c for c in summ.columns if c.startswith("p_") and summ[c].nunique() > 1]
    cols = cfg + ["strategy_label", "reps", "messages", "success_rate", "median_ms", "ci95_ms", "p99_ms", "mean_overhead_ratio", "top_choice"]
    t = summ[cols].head(max_rows).copy()
    for c in ("median_ms", "ci95_ms", "p99_ms"):
        t[c] = t[c].map(lambda v: f"{v:.4g}" if pd.notna(v) else "n/a")
    t["success_rate"] = t["success_rate"].map(lambda v: f"{v:.3f}")
    t["mean_overhead_ratio"] = t["mean_overhead_ratio"].map(lambda v: f"{v:.3f}")
    t.columns = [c.replace("p_", "") for c in t.columns]
    hdr = "| " + " | ".join(t.columns) + " |\n|" + "---|" * len(t.columns) + "\n"
    body = "\n".join("| " + " | ".join(str(v) for v in row) + " |" for row in t.itertuples(index=False))
    more = f"\n\n_{len(summ) - max_rows} more rows in the CSV file._" if len(summ) > max_rows else ""
    return hdr + body + more + "\n"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("experiments", nargs="+")
    ap.add_argument("--raw", default=None)
    a = ap.parse_args()
    raw = Path(a.raw) if a.raw else RAW
    ids = a.experiments
    if ids == ["all"]:
        ids = sorted([p.name for p in raw.iterdir() if p.is_dir() and not p.name.endswith("_quick")])
    PROCESSED.mkdir(parents=True, exist_ok=True)
    TABLES.mkdir(parents=True, exist_ok=True)
    for eid in ids:
        df = load_raw(eid, raw)
        per_rep, summ = summarize(df)
        per_rep.to_csv(PROCESSED / f"{eid}_per_rep.csv", index=False)
        summ.to_csv(PROCESSED / f"{eid}_summary.csv", index=False)
        (TABLES / f"{eid}_summary.md").write_text(f"# {eid} summary (generated by analyze.py from results/raw/{eid})\n\n"
                                                  "Times are VIRTUAL completion times from the simulator (ms). "
                                                  "median/ci95 over repetition means; p99 pooled over messages.\n\n"
                                                  + to_markdown(summ))
        cmp = best_fixed_comparison(summ)
        if not cmp.empty:
            cmp.to_csv(PROCESSED / f"{eid}_adaptive_vs_fixed.csv", index=False)
        print(f"[{eid}] {len(df)} messages -> {len(summ)} configuration/strategy rows"
              + (f", {len(cmp)} adaptive comparisons" if not cmp.empty else ""))


if __name__ == "__main__":
    main()
