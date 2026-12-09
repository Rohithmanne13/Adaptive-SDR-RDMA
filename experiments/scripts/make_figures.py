#!/usr/bin/env python3
"""
make_figures.py — generate every figure from results/processed/*_summary.csv.

    python3 experiments/scripts/make_figures.py          # all figures whose data exist

Figures are produced ONLY from processed experiment output (which analyze.py
derives from the raw CSVs).  If an experiment has not been run, its figure is
skipped and listed as PENDING; nothing is ever drawn from invented numbers.

"Recovery latency" = median completion time minus the loss-free completion
time of the same message (the time spent because of losses).
All times are VIRTUAL times of the discrete-event simulator; losses are
SIMULATED application-level losses (see docs/limitations).
"""
from __future__ import annotations

import sys
from pathlib import Path

import numpy as np
import pandas as pd

sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import FIGURES, PROCESSED, parse_size  # noqa: E402
from plotstyle import apply_style, color_for, savefig  # noqa: E402

import matplotlib  # noqa: E402
matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402

NOTE = "Simulation output (virtual network time, simulated losses) — not InfiniBand hardware measurements."
MADE, PENDING = [], []


def load(eid):
    f = PROCESSED / f"{eid}_summary.csv"
    if not f.exists():
        PENDING.append(eid)
        return None
    d = pd.read_csv(f)
    if "p_size" in d:
        d["size_b"] = d["p_size"].map(parse_size)
    if "p_chunk" in d:
        d["chunk_b"] = d["p_chunk"].map(parse_size)
    d["recovery_ms"] = (d["median_ms"] - d["lossless_ms"]).clip(lower=0)
    return d


def done(name):
    MADE.append(name)


def size_label(b):
    for u, f in (("G", 2 ** 30), ("M", 2 ** 20), ("K", 2 ** 10)):
        if b >= f:
            return f"{b / f:g}{u}"
    return f"{b}B"


# ---------------------------------------------------------------- E1
def fig_e1():
    d = load("E1")
    if d is None:
        return
    fig, ax = plt.subplots(1, 2, figsize=(11, 4))
    for i, (scen, g) in enumerate(d[d.p_burst == 1].groupby("p_scenario")):
        pass
    g = d[(d.p_burst == 1) & (d.p_chunk == "4K") & (d.p_scenario == "LH")]
    for i, (sz, h) in enumerate(g.sort_values("size_b").groupby("size_b")):
        h = h.sort_values("p_loss")
        ax[0].plot(h.p_loss.clip(lower=1e-4), h.success_rate, marker="o", label=size_label(sz))
    ax[0].set(xscale="log", xlabel="packet loss rate (0 plotted at 1e-4)", ylabel="P(message delivered without recovery)",
              title="E1: unprotected transfer (LH, 4 KiB chunks, random loss)")
    ax[0].legend(title="message", fontsize=8)
    g = d[(d.p_loss == 0) & (d.p_chunk == "4K")]
    for scen, h in g.groupby("p_scenario"):
        h = h.sort_values("size_b")
        ax[1].plot(h.size_b, h.median_ms, marker="o", label=scen)
    ax[1].set(xscale="log", yscale="log", xlabel="message size [bytes]", ylabel="loss-free completion [ms]",
              title="E1: loss-free completion time")
    ax[1].legend()
    savefig(fig, FIGURES / "E1_baseline", NOTE); done("E1_baseline")


# ---------------------------------------------------------------- E2/E3
def fig_e2_e3():
    for eid, title in (("E2", "selective retransmission"), ("E3", "erasure coding")):
        d = load(eid)
        if d is None:
            continue
        g = d[(d.p_chunk == "4K") & (d.p_burst == 1)]
        if "p_request" in g:
            g = g[g.p_request == "paper"]
        fig, ax = plt.subplots(1, 2, figsize=(11, 4))
        for a, scen in zip(ax, ("LH", "DC")):
            h0 = g[g.p_scenario == scen]
            for i, ((strat, sz), h) in enumerate(h0[h0.p_size.isin(["64K", "4M"])].groupby(["strategy_label", "size_b"])):
                h = h.sort_values("p_loss")
                a.plot(h.p_loss.clip(lower=1e-4), h.median_ms / h.lossless_ms, marker="o", ls="-" if sz > 2 ** 20 else "--",
                       color=color_for(strat, i), label=f"{strat} {size_label(sz)}")
            a.set(xscale="log", xlabel="packet loss rate", ylabel="median slowdown vs loss-free",
                  title=f"{eid} {title}: {scen}")
            a.legend(fontsize=7)
        savefig(fig, FIGURES / f"{eid}_{title.replace(' ', '_')}", NOTE); done(f"{eid}")
    d = load("E3")
    if d is not None and "p_request" in d:
        g = d[(d.p_chunk == "4K") & (d.p_scenario == "LH") & (d.p_loss > 0)]
        piv = g.pivot_table(index=["p_size", "p_loss", "p_burst", "strategy_label"], columns="p_request", values="mean_retx_MB")
        piv = piv.dropna()
        fig, ax = plt.subplots(figsize=(6, 4.5))
        ax.scatter(piv["paper"], piv["minimal"], s=14, color=color_for("adaptive"))
        m = max(piv.max().max(), 1e-6)
        ax.plot([1e-4, m], [1e-4, m], "k--", lw=0.8)
        ax.set(xscale="symlog", yscale="symlog", xlabel="retransmitted MB, paper NACK (whole submessage)",
               ylabel="retransmitted MB, minimal NACK [ext.]", title="E3: parity-aware minimal NACK vs paper NACK")
        savefig(fig, FIGURES / "E3_minimal_vs_paper_nack", NOTE); done("E3_minimal_nack")


# ---------------------------------------------------------------- E4 (strategy comparison + adaptive)
def fig_e4():
    d = load("E4")
    if d is None:
        return
    cmpf = PROCESSED / "E4_adaptive_vs_fixed.csv"
    # (6) strategy comparison: heat map of median completion normalized to best per configuration
    for scen in ("LH", "DC"):
        for burst in (1, 8):
            g = d[(d.p_scenario == scen) & (d.p_burst == burst) & (d.p_loss > 0) & (d.strategy_label != "none")]
            if g.empty:
                continue
            g = g.assign(cfg=g.p_size + " / " + g.p_loss.map(lambda v: f"{v:g}"))
            piv = g.pivot_table(index="cfg", columns="strategy_label", values="median_ms")
            order = g.sort_values(["size_b", "p_loss"]).cfg.unique()
            piv = piv.loc[order]
            norm = piv.div(piv.min(axis=1), axis=0)
            fig, ax = plt.subplots(figsize=(8, max(4, 0.22 * len(norm))))
            im = ax.imshow(np.log2(norm.values), cmap="magma_r", aspect="auto", vmin=0, vmax=2)
            ax.grid(False)
            ax.set_xticks(range(len(norm.columns)), norm.columns, rotation=40, ha="right")
            ax.set_yticks(range(len(norm.index)), norm.index, fontsize=7)
            for (i, j), v in np.ndenumerate(norm.values):
                ax.text(j, i, f"{v:.2f}", ha="center", va="center", fontsize=6, color="white" if v > 1.9 else "black")
            fig.colorbar(im, ax=ax, label="log2(median / best median)")
            ax.set_title(f"E4: completion time relative to the best strategy — {scen}, {'random' if burst == 1 else 'burst B=8'} loss")
            savefig(fig, FIGURES / f"E4_strategy_comparison_{scen}_{'random' if burst == 1 else 'burst'}", NOTE)
            done(f"E4_heat_{scen}_{burst}")
    if cmpf.exists():
        c = pd.read_csv(cmpf)
        c = c[c.adaptive_variant == "adaptive"]
        fig, ax = plt.subplots(1, 2, figsize=(11, 4))
        for i, (scen, h) in enumerate(c.groupby("p_scenario")):
            ax[0].hist(h.ratio_to_best, bins=np.linspace(0.6, 1.6, 41), alpha=0.6, label=scen, color=["#0072B2", "#D55E00"][i % 2])
        ax[0].axvline(1, color="k", lw=0.8)
        ax[0].set(xlabel="adaptive median / best fixed median (per configuration)", ylabel="configurations",
                  title="E4: adaptive vs best fixed (chosen in hindsight)")
        ax[0].legend()
        for i, (scen, h) in enumerate(c.groupby("p_scenario")):
            ax[1].hist(h.speedup_vs_worst, bins=np.linspace(0.8, 6, 53), alpha=0.6, label=scen, color=["#0072B2", "#D55E00"][i % 2])
        ax[1].set(xlabel="worst fixed median / adaptive median", ylabel="configurations", title="E4: speed-up over worst fixed strategy")
        ax[1].legend()
        savefig(fig, FIGURES / "E4_adaptive_vs_fixed_distribution", NOTE); done("E4_dist")


def fig_e4_summary():
    """Compact summary for slides: geo-mean and worst ratio to the hindsight-best fixed strategy."""
    d = load("E4")
    if d is None:
        return
    d = d[d.strategy_label != "none"]
    cfg = ["p_scenario", "p_size", "p_loss", "p_burst"]
    best = d[~d.strategy_label.str.startswith("adaptive")].groupby(cfg).median_ms.min().rename("best")
    d = d.join(best, on=cfg)
    d["r"] = d.median_ms / d.best
    g = d.groupby("strategy_label").r.agg(gmean=lambda x: float(np.exp(np.log(x).mean())), worst="max").sort_values("gmean")
    fig, ax = plt.subplots(1, 2, figsize=(11, 4))
    cols = [color_for(s, i) for i, s in enumerate(g.index)]
    ax[0].bar(g.index, g.gmean, color=cols)
    ax[0].axhline(1, color="k", lw=0.8)
    ax[0].set(ylim=(0.9, max(1.4, g.gmean.max() * 1.05)), ylabel="geo-mean of median / best fixed",
              title="E4 (182 configurations): average")
    ax[1].bar(g.index, g.worst, color=cols)
    ax[1].axhline(1, color="k", lw=0.8)
    ax[1].set(ylabel="worst case: median / best fixed", title="E4: worst configuration")
    for a in ax:
        a.grid(axis="x")
        plt.setp(a.get_xticklabels(), rotation=30, ha="right")
        for p_ in a.patches:
            a.annotate(f"{p_.get_height():.2f}", (p_.get_x() + p_.get_width() / 2, p_.get_height()), ha="center", va="bottom", fontsize=8)
    savefig(fig, FIGURES / "E4_summary_bars", NOTE); done("E4_summary")


def fig_selection(eid="E4"):
    """(7) which strategy the adaptive controller chose, per configuration."""
    d = load(eid)
    if d is None:
        return
    a = d[(d.strategy_label == "adaptive") & (d.p_loss > 0)]
    if a.empty:
        return
    a = a.assign(cfg=a.p_scenario + " " + a.p_size + " B=" + a.p_burst.astype(str))
    piv = a.pivot_table(index="cfg", columns="p_loss", values="top_choice", aggfunc="first")
    shares = a.pivot_table(index="cfg", columns="p_loss", values="top_choice_share", aggfunc="first")
    cats = sorted(a.top_choice.unique(), key=lambda s: (not s.startswith("sr"), s))
    idx = {c: i for i, c in enumerate(cats)}
    fig, ax = plt.subplots(figsize=(9, max(4, 0.32 * len(piv))))
    cmap = plt.get_cmap("tab20", len(cats))
    vals = piv.apply(lambda col: col.map(idx)).values.astype(float)
    ax.imshow(vals, cmap=cmap, aspect="auto", vmin=-0.5, vmax=len(cats) - 0.5)
    ax.grid(False)
    for (i, j), v in np.ndenumerate(piv.values):
        if isinstance(v, str):
            ax.text(j, i, f"{v}\n{shares.values[i, j]:.0%}", ha="center", va="center", fontsize=6)
    ax.set_xticks(range(len(piv.columns)), [f"{c:g}" for c in piv.columns])
    ax.set_yticks(range(len(piv.index)), piv.index, fontsize=7)
    ax.set(xlabel="packet loss rate", title=f"{eid}: strategy chosen most often by the adaptive controller (share of messages)")
    savefig(fig, FIGURES / f"{eid}_adaptive_selection", NOTE); done(f"{eid}_selection")


# ---------------------------------------------------------------- E5 (1) recovery latency vs message size
def fig_e5():
    d = load("E5")
    if d is None:
        return
    fig, ax = plt.subplots(2, 2, figsize=(12, 8))
    for col, scen in enumerate(("LH", "DC")):
        for row, loss in enumerate(sorted(d.p_loss.unique())):
            a = ax[row, col]
            g = d[(d.p_scenario == scen) & (d.p_loss == loss)]
            for i, (s, h) in enumerate(g.groupby("strategy_label")):
                h = h.sort_values("size_b")
                a.plot(h.size_b, h.recovery_ms + 1e-6, marker="o", color=color_for(s, i), label=s)
            a.set(xscale="log", yscale="log", xlabel="message size [bytes]", ylabel="recovery latency [ms] (median - loss-free)",
                  title=f"E5: {scen}, loss {loss:g}")
            a.legend(fontsize=7)
    savefig(fig, FIGURES / "E5_recovery_latency_vs_message_size", NOTE); done("E5")


# ---------------------------------------------------------------- E6 chunk size
def fig_e6():
    d = load("E6")
    if d is None:
        return
    fig, ax = plt.subplots(1, 3, figsize=(15, 4))
    for a, sz in zip(ax, ("1M", "16M", "128M")):
        g = d[(d.p_scenario == "LH") & (d.p_size == sz) & (d.p_loss == 1e-3) & (d.p_burst == 1)]
        for i, (s, h) in enumerate(g.groupby("strategy_label")):
            h = h.sort_values("chunk_b")
            a.plot(h.chunk_b, h.median_ms, marker="o", color=color_for(s, i), label=s)
        a.set(xscale="log", xlabel="chunk (bitmap) size [bytes]", ylabel="median completion [ms]", title=f"E6: LH, {sz}, packet loss 1e-3")
        a.legend(fontsize=7)
    savefig(fig, FIGURES / "E6_chunk_size", NOTE); done("E6")


# ---------------------------------------------------------------- E7 (2) recovery vs loss, (3) bytes vs loss
def fig_e7():
    d = load("E7")
    if d is None:
        return
    panels = [("LH", "128M"), ("MET", "16M"), ("DC", "16M"), ("DC", "1M")]
    fig, ax = plt.subplots(2, 4, figsize=(18, 8))
    for col, (scen, sz) in enumerate(panels):
        g = d[(d.p_scenario == scen) & (d.p_size == sz) & (d.strategy_label != "none")]
        for i, (s, h) in enumerate(g.groupby("strategy_label")):
            h = h.sort_values("p_loss")
            x = h.p_loss.clip(lower=1e-8)
            ax[0, col].plot(x, h.recovery_ms + 1e-6, marker="o", ms=3, color=color_for(s, i), label=s)
            ax[1, col].plot(x, h.mean_wire_MB, marker="o", ms=3, color=color_for(s, i), label=s)
        ax[0, col].set(xscale="log", yscale="log", xlabel="packet loss rate (0 at 1e-8)", ylabel="recovery latency [ms]",
                       title=f"E7: {scen}, {sz}")
        ax[1, col].set(xscale="log", xlabel="packet loss rate", ylabel="bytes transmitted [MB] (mean)", title=f"E7: {scen}, {sz}")
        ax[0, col].legend(fontsize=6)
    savefig(fig, FIGURES / "E7_recovery_and_bytes_vs_loss_rate", NOTE); done("E7")


# ---------------------------------------------------------------- E8 burst
def fig_e8():
    d = load("E8")
    if d is None:
        return
    fig, ax = plt.subplots(2, 3, figsize=(16, 8))
    for row, sz in enumerate(("4M", "128M")):
        for col, loss in enumerate((1e-4, 1e-3, 1e-2)):
            a = ax[row, col]
            g = d[(d.p_size == sz) & (d.p_loss == loss)]
            for i, (s, h) in enumerate(g.groupby("strategy_label")):
                h = h.sort_values("p_burst")
                a.plot(h.p_burst, h.median_ms, marker="o", color=color_for(s, i), label=s,
                       lw=2.2 if s.startswith("adaptive") else 1.2)
            a.set(xscale="log", xlabel="mean burst length [packets] (1 = random)", ylabel="median completion [ms]",
                  title=f"E8: LH {sz}, loss {loss:g}")
            a.legend(fontsize=6)
    savefig(fig, FIGURES / "E8_random_vs_burst", NOTE); done("E8")


# ---------------------------------------------------------------- E9 (4) parity overhead vs recovery time + adaptive parity
def fig_e9():
    d = load("E9")
    if d is None:
        return
    fig, ax = plt.subplots(2, 4, figsize=(18, 8))
    for row, burst in enumerate((1, 8)):
        for col, loss in enumerate(sorted(d.p_loss.unique())):
            a = ax[row, col]
            g = d[(d.p_loss == loss) & (d.p_burst == burst)]
            ec = g[g.strategy_label.str.contains(":")]
            for code, mk in (("xor", "o"), ("mds", "s")):
                h = ec[ec.strategy_label.str.startswith(code)]
                a.scatter(h.mean_overhead_ratio, h.median_ms, marker=mk, s=18, label=f"fixed {code.upper()}(k,m)", alpha=0.75)
            for s, mk in (("sr_nack", "x"), ("adaptive", "*"), ("adaptive/no_parity", "P")):
                h = g[g.strategy_label == s]
                a.scatter(h.mean_overhead_ratio, h.median_ms, marker=mk, s=90, color=color_for(s), label=s)
            a.set(xlabel="wire overhead (parity + retransmissions) / data", ylabel="median completion [ms]",
                  title=f"E9: 128 MiB LH, loss {loss:g}, {'random' if burst == 1 else 'burst B=8'}")
            a.legend(fontsize=6)
    savefig(fig, FIGURES / "E9_parity_overhead_vs_completion", NOTE); done("E9")


# ---------------------------------------------------------------- E10 (5) CPU cost vs message size
def fig_e10():
    d = load("E10")
    if d is None:
        return
    fig, ax = plt.subplots(1, 3, figsize=(16, 4.2))
    g = d[(d.p_chunk == "4K") & (d.p_loss == 1e-2)]
    for i, (s, h) in enumerate(g.groupby("strategy_label")):
        h = h.sort_values("size_b")
        ax[0].plot(h.size_b, (h.mean_cpu_encode_us + 1e-3) / 1e3, marker="o", color=color_for(s, i), label=s)
        ax[1].plot(h.size_b, (h.mean_cpu_decode_us + 1e-3) / 1e3, marker="o", color=color_for(s, i), label=s)
        ax[2].plot(h.size_b, h.mean_cpu_rx_us / 1e3, marker="o", color=color_for(s, i), label=s)
    for a, t in zip(ax, ("encode", "decode", "receive processing (header+CRC+copy)")):
        a.set(xscale="log", yscale="log", xlabel="message size [bytes]", ylabel="CPU time per message [ms]",
              title=f"E10: measured {t} CPU (4 KiB chunks, loss 1e-2)")
        a.legend(fontsize=7)
    savefig(fig, FIGURES / "E10_cpu_cost_vs_message_size",
            "MEASURED thread CPU time on the development machine (data mode, real bytes). Network time is virtual.")
    done("E10")
    prof = Path(str(PROCESSED).replace("processed", "raw")) / "E10" / "codec_profile.csv"
    if prof.exists():
        p = pd.read_csv(prof).groupby("chunk_bytes").median().reset_index()
        fig, ax = plt.subplots(figsize=(6.5, 4))
        for col, lab in (("xor_enc_GBps", "XOR encode"), ("xor_dec_GBps", "XOR decode"), ("mds_enc_GBps", "MDS encode"),
                         ("mds_dec_GBps", "MDS decode"), ("crc32_GBps", "CRC-32")):
            ax.plot(p.chunk_bytes, p[col], marker="o", label=lab)
        ax.set(xscale="log", yscale="log", xlabel="chunk size [bytes]", ylabel="GB/s per core (data bytes)",
               title="E10: codec throughput, k=32, m=8 (this implementation)")
        ax.legend(fontsize=8)
        savefig(fig, FIGURES / "E10_codec_throughput", "MEASURED on the development machine; unoptimized reference codecs (not ISA-L).")
        done("E10_profile")


# ---------------------------------------------------------------- E11 (8) ablation
def fig_e11():
    d = load("E11")
    if d is None:
        return
    for block, title in (("b0", "stationary loss"), ("b1", "non-stationary loss (4 phases)"), ("cpumeas", "measured CPU rates")):
        g = d[d.p_block == block] if "p_block" in d else d
        if g.empty:
            continue
        keys = [c for c in ("p_size", "p_loss", "p_burst", "p_phases") if c in g and g[c].notna().any()]
        g = g.assign(cfg=g[keys].astype(str).agg(" ".join, axis=1))
        base = g[g.strategy_label == "adaptive"].set_index("cfg").median_ms
        g = g.assign(rel=g.median_ms / g.cfg.map(base))
        order = ["adaptive", "adaptive/oracle", "adaptive/no_size", "adaptive/no_pattern", "adaptive/no_parity", "adaptive/no_cpu",
                 "sr_nack", "xor:32:8", "mds:32:8"]
        order = [o for o in order if o in g.strategy_label.unique()]
        data = [g[g.strategy_label == o].rel.dropna().values for o in order]
        fig, ax = plt.subplots(figsize=(10, 4.5))
        ax.boxplot(data, labels=order, showmeans=True)
        ax.axhline(1, color="k", lw=0.8)
        ax.set(ylabel="median completion / full adaptive (per configuration)",
               title=f"E11 ablation — {title}: >1 means the variant is slower than the full controller")
        plt.setp(ax.get_xticklabels(), rotation=30, ha="right")
        savefig(fig, FIGURES / f"E11_ablation_{block}", NOTE); done(f"E11_{block}")


# ---------------------------------------------------------------- E12 sensitivity
def fig_e12():
    d = load("E12")
    if d is None:
        return
    specs = [("rtt", "p_rtt-ms", "RTT [ms]", True), ("bw", "p_bw", "bandwidth [Gbit/s]", True), ("alpha", "p_alpha", "alpha (RTO=(1+alpha)RTT)", False),
             ("cores", "p_cores", "coding cores (measured CPU rates)", True), ("lambda", "p_lambda", "forgetting factor lambda", False)]
    specs = [s for s in specs if s[1] in d.columns]
    fig, ax = plt.subplots(1, len(specs), figsize=(4.2 * len(specs), 4))
    ax = np.atleast_1d(ax)
    for a, (tag, col, xl, logx) in zip(ax, specs):
        g = d[d.p_block == tag].copy()
        if g.empty:
            continue
        g[col] = g[col].astype(float)
        if "p_loss" in g and g.p_loss.notna().any():
            g = g[g.p_loss == g.p_loss.dropna().min()] if tag != "cores" else g[g.p_burst == 1]
        if "p_size" in g:
            g = g[g.p_size == "128M"] if (g.p_size == "128M").any() else g
        for i, (s, h) in enumerate(g.groupby("strategy_label")):
            h = h.sort_values(col)
            y = h.median_ms / h.lossless_ms
            a.plot(h[col], y, marker="o", color=color_for(s, i), label=s)
        a.set(xscale="log" if logx else "linear", xlabel=xl, ylabel="median slowdown vs loss-free", title=f"E12: {tag}")
        a.legend(fontsize=6)
    savefig(fig, FIGURES / "E12_sensitivity", NOTE); done("E12")
    g = d[d.p_block == "cpuprof"] if "p_block" in d else pd.DataFrame()
    if not g.empty:
        g = g[g.p_scenario == "LH"]
        g = g.assign(cfg=g.p_size + " " + g.p_loss.map(lambda v: f"{v:g}"))
        piv = g.pivot_table(index="cfg", columns="strategy_label", values="median_ms")
        norm = piv.div(piv.min(axis=1), axis=0)
        fig, ax = plt.subplots(figsize=(8, 4))
        norm.plot(kind="bar", ax=ax, width=0.8)
        ax.axhline(1, color="k", lw=0.8)
        ax.set(ylabel="median / best", title="E12: with MEASURED (unoptimized) codec rates, CPU-awareness matters (LH)")
        savefig(fig, FIGURES / "E12_cpu_profile_measured", NOTE); done("E12_cpu")


# ---------------------------------------------------------------- scalability model
def fig_scal():
    f = PROCESSED / "S1_ring_allreduce_model.csv"
    if not f.exists():
        PENDING.append("S1")
        return
    d = pd.read_csv(f)
    fig, ax = plt.subplots(1, 2, figsize=(11, 4))
    for i, (s, h) in enumerate(d.groupby("strategy")):
        h = h.sort_values("datacenters")
        ax[0].plot(h.datacenters, h.mean_ms, marker="o", color=color_for(s, i), label=s)
        ax[1].plot(h.datacenters, h.p999_ms, marker="o", color=color_for(s, i), label=s)
    ax[0].set(xlabel="datacenters N in the ring", ylabel="mean Allreduce time [ms]", title="S1: ring Allreduce (MODEL)")
    ax[1].set(xlabel="datacenters N in the ring", ylabel="p99.9 Allreduce time [ms]", title="S1: tail (MODEL)")
    for a in ax:
        a.legend(fontsize=7)
    savefig(fig, FIGURES / "S1_scalability_ring_allreduce_model",
            "MODEL: recurrence of SDR-RDMA Appendix C driven by per-stage times sampled from our single-link simulator; not a multi-node experiment.")
    done("S1")


def main():
    apply_style()
    FIGURES.mkdir(parents=True, exist_ok=True)
    for f in (fig_e1, fig_e2_e3, fig_e4, fig_e4_summary, fig_selection, fig_e5, fig_e6, fig_e7, fig_e8, fig_e9, fig_e10, fig_e11, fig_e12, fig_scal):
        try:
            f()
        except Exception as e:  # keep going; report clearly
            print(f"[warn] {f.__name__} failed: {e}")
    fig_selection("E8")
    print("figures made:", ", ".join(MADE))
    print("PENDING (no processed data yet):", ", ".join(sorted(set(PENDING))) or "none")


if __name__ == "__main__":
    main()
