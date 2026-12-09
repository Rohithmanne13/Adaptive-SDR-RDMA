#!/usr/bin/env python3
"""
paper_figure.py — the figures of the 2-page extended paper:
  fig_design.pdf   the adaptive reliability loop (schematic, no data);
  fig_results.pdf  the results figure, drawn only from processed data:

  (a) E4, 182 configurations: geometric-mean ratio of each strategy's median completion time to the
      best fixed strategy in hindsight (bars), worst case printed next to each bar.
      Source: results/processed/E4_summary.csv, E4_adaptive_vs_fixed.csv
  (b) E8, long-haul link, 128 MiB, 0.01 % packet loss: median completion time vs mean burst length for
      the burst-aware controller, the burst-blind ablation and the two strongest fixed strategies.
      Source: results/processed/E8_summary.csv

Simulation output (virtual network time, simulated losses); not InfiniBand hardware measurements.
Run:  python3 experiments/scripts/paper_figure.py
"""
from __future__ import annotations

import sys
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402
import pandas as pd  # noqa: E402

sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import PROCESSED, ROOT  # noqa: E402
from plotstyle import color_for  # noqa: E402

OUT = ROOT / "paper" / "extended_paper" / "fig_results"
KEYS = ["p_block", "p_cpu", "p_scenario", "p_size", "p_chunk", "p_loss", "p_burst"]
NAMES = {"adaptive": "Adaptive", "mds:32:8": "MDS(32,8)", "sr_nack": "SR-NACK",
         "xor:32:8": "XOR(32,8)", "xor:8:2": "XOR(8,2)", "sr_rto": "SR-RTO",
         "adaptive/no_pattern": "Adaptive, burst-blind"}


def geomean(x) -> float:
    return float(np.exp(np.log(np.asarray(x, dtype=float)).mean()))


def panel_a(ax):
    summ = pd.read_csv(PROCESSED / "E4_summary.csv")
    avf = pd.read_csv(PROCESSED / "E4_adaptive_vs_fixed.csv")
    avf = avf[avf["adaptive_variant"] == "adaptive"]
    fixed = summ[summ["strategy_label"] != "adaptive"]
    best = fixed.groupby(KEYS)["median_ms"].min().rename("best_ms")
    m = fixed.merge(best, on=KEYS)
    m["ratio"] = m["median_ms"] / m["best_ms"]
    rows = [("adaptive", geomean(avf["ratio_to_best"]), avf["ratio_to_best"].max())]
    rows += sorted(((k, geomean(g["ratio"]), g["ratio"].max()) for k, g in m.groupby("strategy_label")),
                   key=lambda r: r[1])
    y = np.arange(len(rows))[::-1]
    for yi, (k, gm, worst) in zip(y, rows):
        ax.barh(yi, gm - 0.95, left=0.95, height=0.62, color=color_for(k), edgecolor="white", linewidth=1)
        ax.text(gm + 0.006, yi, f"{gm:.3f}  (worst {worst:.2f}×)", va="center", fontsize=6.6, color="#222222")
    ax.set_yticks(y)
    ax.set_yticklabels([NAMES[k] for k, _, _ in rows], fontsize=7)
    ax.set_ylim(-0.6, len(rows) - 0.05)
    ax.set_xlim(0.95, 1.62)
    ax.axvline(1.0, color="#333333", linewidth=0.8, linestyle=":")
    ax.text(1.0, len(rows) - 0.35, " 1.0 = best fixed", fontsize=6, color="#333333", va="bottom")
    ax.set_xlabel("geo-mean of median / best fixed (lower is better)", fontsize=7)
    ax.set_title("(a) E4: 182 configurations", fontsize=7.5, loc="left")
    ax.grid(axis="y", visible=False)
    ax.tick_params(axis="x", labelsize=6.5)


def panel_b(ax):
    s = pd.read_csv(PROCESSED / "E8_summary.csv")
    s = s[(s["p_scenario"] == "LH") & (s["p_size"] == "128M") & np.isclose(s["p_loss"], 1e-4)]
    markers = {"adaptive": "o", "adaptive/no_pattern": "s", "mds:32:8": "^", "sr_nack": "D"}
    for k, mk in markers.items():
        g = s[s["strategy_label"] == k].sort_values("p_burst")
        ax.plot(g["p_burst"], g["median_ms"], marker=mk, markersize=3.6, linewidth=1.3,
                color=color_for(k), label=NAMES[k], linestyle="--" if k == "adaptive/no_pattern" else "-")
    ax.set_xscale("log", base=2)
    ax.set_xticks([1, 2, 4, 8, 16, 32])
    ax.set_xticklabels(["1\n(random)", "2", "4", "8", "16", "32"], fontsize=6.5)
    ax.tick_params(axis="y", labelsize=6.5)
    ax.set_xlabel("mean burst length [packets]", fontsize=7)
    ax.set_ylabel("median completion [ms]", fontsize=7)
    ax.set_title("(b) E8: long-haul, 128 MiB, 0.01 % loss", fontsize=7.5, loc="left")
    ax.legend(fontsize=6.0, loc="upper center", bbox_to_anchor=(0.5, 1.0), handlelength=2.0, ncol=2, columnspacing=0.8)
    ax.set_ylim(25, 70)
    ax.set_yticks([30, 40, 50, 60])


def design_figure(path_no_ext: Path):
    """Figure 1 of the paper: the adaptive reliability loop (a schematic, no data).

    Laid out in inches (1 data unit = 1 inch), so box sizes do not change with the figure size; after drawing,
    every label is checked to lie inside its box (with a margin) and no two labels may overlap.
    """
    from matplotlib.patches import FancyBboxPatch
    FW, FH = 3.4, 1.68
    fig = plt.figure(figsize=(FW, FH))
    ax = fig.add_axes([0, 0, 1, 1]); ax.set_xlim(0, FW); ax.set_ylim(0, FH); ax.axis("off")
    ink, accent, soft, grey = "#222222", "#CC79A7", "#F6E8F1", "#555555"
    fs, fs_s = 6.9, 6.0                        # printed ~7.1 / 6.2 pt after scaling to the column width
    boxes, labels = [], []

    def box(x, y, w, h, text):
        patch = FancyBboxPatch((x, y), w, h, boxstyle="round,pad=0,rounding_size=0.05", fc="white", ec=ink, lw=0.8)
        ax.add_patch(patch)
        t = ax.text(x + w / 2, y + h / 2, text, ha="center", va="center", fontsize=fs, color=ink, linespacing=1.2)
        boxes.append((t, (x, y, w, h))); labels.append(t)

    def label(x, y, text, **kw):
        t = ax.text(x, y, text, fontsize=kw.pop("fontsize", fs_s), color=kw.pop("color", grey), **kw)
        labels.append(t); return t

    def arrow(x0, y0, x1, y1, color=ink, ls="-"):
        ax.annotate("", xy=(x1, y1), xytext=(x0, y0),
                    arrowprops=dict(arrowstyle="-|>", lw=0.8, color=color, linestyle=ls, mutation_scale=7,
                                    shrinkA=0, shrinkB=0))

    W = 0.98                                   # box width
    xs = [0.06, 1.21, 2.36]                    # three columns
    Ht, yt = 0.52, 0.80                        # controller row: 3-line boxes
    Hb, yb = 0.36, 0.18                        # data-path row: 2-line boxes
    ax.add_patch(FancyBboxPatch((0.02, 0.72), FW - 0.04, 0.80, boxstyle="round,pad=0,rounding_size=0.07",
                                fc=soft, ec=accent, lw=0.9))
    label(0.09, 1.425, "Adaptive controller", fontsize=fs, color=ink, fontweight="bold", ha="left", va="center")
    box(xs[0], yt, W, Ht, "Estimator\nloss rate $\\hat{p}$\nburstiness $\\hat{q}_{11}$")
    box(xs[1], yt, W, Ht, "Cost model $J(s)$\nfor SR and 30\nXOR/MDS codes")
    box(xs[2], yt, W, Ht, "Pick fastest $s^{*}$\n(network time +\nexposed CPU)")
    box(xs[2], yb, W, Hb, "Sender (SDR)\nchunks + parity")
    box(xs[0], yb, W, Hb, "Receiver (SDR)\nbitmap + CRC")
    mid = yt + Ht / 2
    arrow(xs[0] + W, mid, xs[1], mid)
    arrow(xs[1] + W, mid, xs[2], mid)
    arrow(xs[2] + W / 2, yt, xs[2] + W / 2, yb + Hb)                          # s* -> sender
    ylink = yb + Hb / 2
    arrow(xs[2], ylink, xs[0] + W, ylink)                                     # data over the lossy link
    label(FW / 2, ylink + 0.035, "lossy link", ha="center", va="bottom")
    label(FW / 2, ylink - 0.035, "random or burst loss", ha="center", va="top")
    xb = xs[0] + W / 2
    arrow(xb, yb + Hb, xb, yt, color=accent)                                  # bitmap -> estimator
    label(xb + 0.04, (yb + Hb + 0.72) / 2, "bitmap", color=accent, ha="left", va="center")
    yn = 0.07
    ax.plot([xs[0] + W * 0.75, xs[0] + W * 0.75], [yb, yn], color=ink, lw=0.8, ls=(0, (2, 1.5)))
    ax.plot([xs[0] + W * 0.75, xs[2] + W * 0.25], [yn, yn], color=ink, lw=0.8, ls=(0, (2, 1.5)))
    arrow(xs[2] + W * 0.25, yn, xs[2] + W * 0.25, yb, ls=(0, (2, 1.5)))
    label(FW / 2, yn, "NACK: resend / repair", ha="center", va="center", bbox=dict(fc="white", ec="none", pad=0.6))
    xm = xs[1] + W / 2
    arrow(xm, FH - 0.03, xm, yt + Ht, color=grey)                             # message parameters enter the model
    label(xm + 0.04, FH - 0.09, "message size $S$, chunk $c$", ha="left", va="center")

    # ---- layout self-check: labels inside their boxes, no overlapping labels, nothing outside the figure
    fig.canvas.draw()
    r = fig.canvas.get_renderer(); inv = ax.transData.inverted()
    def ext(t):
        e = t.get_window_extent(r); (x0, y0), (x1, y1) = inv.transform([(e.x0, e.y0), (e.x1, e.y1)]); return x0, y0, x1, y1
    problems = []
    m = 0.025                                                                  # required margin in inches
    for t, (x, y, w, h) in boxes:
        x0, y0, x1, y1 = ext(t)
        if x0 < x + m or x1 > x + w - m or y0 < y + m or y1 > y + h - m:
            problems.append(f"label {t.get_text()!r} not inside its box with {m} in margin")
    E = [ext(t) for t in labels]
    for a in range(len(E)):
        x0, y0, x1, y1 = E[a]
        if x0 < 0 or y0 < 0 or x1 > FW or y1 > FH:
            problems.append(f"label {labels[a].get_text()!r} outside the figure")
        for b in range(a + 1, len(E)):
            u0, v0, u1, v1 = E[b]
            if x0 < u1 and u0 < x1 and y0 < v1 and v0 < y1:
                problems.append(f"labels overlap: {labels[a].get_text()!r} / {labels[b].get_text()!r}")
    if problems:
        raise SystemExit("design figure layout check failed:\n  " + "\n  ".join(problems))
    fig.savefig(str(path_no_ext) + ".pdf")
    fig.savefig(str(path_no_ext) + ".png", dpi=300)
    plt.close(fig)

def main() -> int:
    plt.rcParams.update({"font.family": "serif", "font.serif": ["Times New Roman", "Times", "DejaVu Serif"],
                         "axes.spines.top": False, "axes.spines.right": False, "legend.frameon": False,
                         "axes.grid": True, "grid.linestyle": "--", "grid.alpha": 0.35, "pdf.fonttype": 42})
    fig, (a, b) = plt.subplots(2, 1, figsize=(3.4, 2.8), gridspec_kw={"height_ratios": [1.0, 1.05]})
    panel_a(a)
    panel_b(b)
    fig.tight_layout(h_pad=0.6)
    OUT.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(str(OUT) + ".pdf", bbox_inches="tight")
    fig.savefig(str(OUT) + ".png", bbox_inches="tight", dpi=300)
    design_figure(OUT.parent / "fig_design")
    print(f"wrote {OUT}.pdf/.png and fig_design.pdf/.png")
    return 0


if __name__ == "__main__":
    sys.exit(main())
