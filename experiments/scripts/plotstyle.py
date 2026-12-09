"""plotstyle.py — one consistent, colour-blind-safe style for every figure."""

from pathlib import Path

# Okabe-Ito palette (colour-blind safe)
COLORS = ["#0072B2", "#D55E00", "#009E73", "#CC79A7", "#E69F00", "#56B4E9", "#F0E442", "#000000"]
STRAT_COLORS = {
    "none": "#7f7f7f", "sr_rto": "#D55E00", "sr_nack": "#E69F00",
    "xor:32:8": "#009E73", "xor:8:2": "#56B4E9", "xor:64:8": "#2ca089",
    "mds:32:8": "#0072B2", "adaptive": "#CC79A7", "adaptive/no_pattern": "#9e5f8a",
}


def apply_style():
    import matplotlib as mpl
    mpl.rcParams.update({
        "figure.dpi": 110, "savefig.dpi": 160, "font.size": 10, "axes.titlesize": 10,
        "axes.grid": True, "grid.linestyle": "--", "grid.alpha": 0.4,
        "axes.spines.top": False, "axes.spines.right": False, "legend.frameon": False,
    })


def color_for(strategy: str, i: int = 0) -> str:
    return STRAT_COLORS.get(strategy, COLORS[i % len(COLORS)])


def savefig(fig, path_no_ext: Path, note: "str | None" = None):
    path_no_ext = Path(path_no_ext)
    path_no_ext.parent.mkdir(parents=True, exist_ok=True)
    if note:
        fig.text(0.01, 0.005, note, fontsize=7, color="#555555", ha="left", va="bottom")
    fig.tight_layout()
    fig.savefig(str(path_no_ext) + ".png", bbox_inches="tight")
    fig.savefig(str(path_no_ext) + ".pdf", bbox_inches="tight")
    import matplotlib.pyplot as plt
    plt.close(fig)
