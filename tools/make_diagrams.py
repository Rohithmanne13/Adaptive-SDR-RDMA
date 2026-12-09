#!/usr/bin/env python3
"""
make_diagrams.py — draw the explanatory diagrams (PNG) used in the docs, the
report and the slides: architecture, data flow, controller flowchart, and the
"book delivery" analogy pictures for the 10th-standard explanation.
These are illustrations, not data plots.
"""
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
from matplotlib.patches import FancyArrowPatch, FancyBboxPatch  # noqa: E402

OUT = Path(__file__).resolve().parents[1] / "docs" / "diagrams"
OUT.mkdir(parents=True, exist_ok=True)
BLUE, ORANGE, GREEN, PINK, GREY, YEL = "#0072B2", "#D55E00", "#009E73", "#CC79A7", "#999999", "#E69F00"


def box(ax, x, y, w, h, text, fc, fs=9, tc="white"):
    ax.add_patch(FancyBboxPatch((x, y), w, h, boxstyle="round,pad=0.02,rounding_size=0.03", fc=fc, ec="none"))
    ax.text(x + w / 2, y + h / 2, text, ha="center", va="center", fontsize=fs, color=tc, wrap=True)


def arrow(ax, x1, y1, x2, y2, text="", c="#333333", fs=8):
    ax.add_patch(FancyArrowPatch((x1, y1), (x2, y2), arrowstyle="-|>", mutation_scale=12, color=c, lw=1.3))
    if text:
        ax.text((x1 + x2) / 2 + 0.01, (y1 + y2) / 2, text, fontsize=fs, color=c, ha="left", va="center")


def canvas(w=10, h=6):
    fig, ax = plt.subplots(figsize=(w, h))
    ax.set_xlim(0, 1); ax.set_ylim(0, 1); ax.axis("off")
    return fig, ax


def save(fig, name):
    fig.savefig(OUT / f"{name}.png", dpi=170, bbox_inches="tight"); plt.close(fig)


def architecture():
    fig, ax = canvas(10, 6.2)
    box(ax, 0.30, 0.88, 0.40, 0.08, "Application / experiment driver (sdrsim)", GREY)
    box(ax, 0.05, 0.66, 0.90, 0.16, "", "#f3e6ee", tc="black")
    ax.text(0.07, 0.80, "Adaptive reliability controller (project contribution)", fontsize=9, color=PINK, weight="bold")
    box(ax, 0.07, 0.68, 0.25, 0.09, "Loss estimator\np̂, burstiness q̂11", PINK)
    box(ax, 0.375, 0.68, 0.25, 0.09, "Cost model E[T]\nMarkov-loss DP + CPU", PINK)
    box(ax, 0.68, 0.68, 0.25, 0.09, "Selector\nargmin E[T]+w·CPU", PINK)
    arrow(ax, 0.32, 0.725, 0.375, 0.725); arrow(ax, 0.625, 0.725, 0.68, 0.725)
    box(ax, 0.10, 0.47, 0.36, 0.12, "Selective repeat\nRTO · NACK · SACK", ORANGE)
    box(ax, 0.54, 0.47, 0.36, 0.12, "Erasure coding\nXOR modulo groups · Reed–Solomon\nFTO → (minimal) NACK fallback", GREEN)
    box(ax, 0.10, 0.27, 0.80, 0.12, "SDR abstraction: chunk protocol (48-B header, CRC-32, ids) + receive-buffer BITMAP", BLUE)
    box(ax, 0.10, 0.06, 0.80, 0.13, "Channel model in VIRTUAL time: link serialization, RTT/2 delay\n"
                                    "SIMULATED losses: Bernoulli (random) or Gilbert–Elliott (burst)", "#555555")
    arrow(ax, 0.5, 0.88, 0.5, 0.82)
    arrow(ax, 0.80, 0.68, 0.72, 0.59, "choose"); arrow(ax, 0.80, 0.68, 0.30, 0.59)
    arrow(ax, 0.28, 0.47, 0.28, 0.39); arrow(ax, 0.72, 0.47, 0.72, 0.39)
    arrow(ax, 0.5, 0.27, 0.5, 0.19); arrow(ax, 0.42, 0.19, 0.42, 0.27)
    arrow(ax, 0.06, 0.33, 0.06, 0.70, c=PINK)
    ax.text(0.035, 0.50, "bitmap loss trace", rotation=90, color=PINK, fontsize=8, ha="center", va="center")
    ax.plot([0.06, 0.10], [0.33, 0.33], color=PINK, lw=1.3)
    ax.plot([0.06, 0.07], [0.70, 0.70], color=PINK, lw=1.3)
    save(fig, "architecture")


def dataflow():
    fig, ax = canvas(11, 4.2)
    steps = [("1. Split message\ninto chunks\n(+ parity if EC)", BLUE), ("2. Send over\nlossy link", "#555555"),
             ("3. Receiver marks\nbitmap bits", BLUE), ("4a. EC: rebuild\nfrom parity", GREEN),
             ("4b. SR: request only\nmissing chunks", ORANGE), ("5. Verify CRC,\ndeliver, ACK", BLUE),
             ("6. Feed loss trace\nto estimator", PINK)]
    xs = [0.01, 0.15, 0.29, 0.43, 0.43, 0.70, 0.85]
    ys = [0.4, 0.4, 0.4, 0.62, 0.18, 0.4, 0.4]
    for (t, c), x, y in zip(steps, xs, ys):
        box(ax, x, y, 0.13 if x != 0.43 else 0.22, 0.2, t, c, fs=8)
    for a, b in ((0, 1), (1, 2)):
        arrow(ax, xs[a] + 0.13, 0.5, xs[b], 0.5)
    arrow(ax, 0.42, 0.55, 0.43, 0.68); arrow(ax, 0.42, 0.45, 0.43, 0.28)
    arrow(ax, 0.65, 0.72, 0.70, 0.55); arrow(ax, 0.65, 0.28, 0.70, 0.45)
    arrow(ax, 0.54, 0.18, 0.18, 0.38, "retransmit", c=ORANGE)
    arrow(ax, 0.83, 0.5, 0.85, 0.5)
    save(fig, "dataflow")


def flowchart():
    fig, ax = canvas(7, 9)
    items = [(0.85, "New message: size S, chunk c", GREY), (0.74, "Read estimate p̂, q̂11 (loss & burstiness)", PINK),
             (0.62, "For each candidate: SR, XOR(k,m), MDS(k,m)\npredict E[T_net] (Markov-loss model)", PINK),
             (0.50, "+ exposed CPU time (encode not hidden, decode)", PINK),
             (0.38, "Drop candidates over parity budget;\npick the smallest predicted time", PINK),
             (0.26, "Send the message with that strategy", BLUE),
             (0.14, "Read first-pass losses from bitmap\nupdate estimator (forgetting λ)", PINK)]
    for y, t, c in items:
        box(ax, 0.1, y, 0.8, 0.08, t, c, fs=9)
    for (y1, _, _), (y2, _, _) in zip(items, items[1:]):
        arrow(ax, 0.5, y1, 0.5, y2 + 0.08)
    ax.annotate("", xy=(0.92, 0.89), xytext=(0.92, 0.18), arrowprops=dict(arrowstyle="-|>", color=PINK, lw=1.3,
                connectionstyle="arc3,rad=-0.3"))
    ax.text(0.95, 0.5, "next\nmessage", color=PINK, fontsize=8)
    save(fig, "controller_flowchart")


def book(ax, x, y, labels, lost=(), colors=None, w=0.07):
    for i, lab in enumerate(labels):
        c = (colors or {}).get(i, "#4c78a8")
        if i in lost:
            ax.add_patch(FancyBboxPatch((x + i * (w + 0.01), y), w, 0.16, boxstyle="round,pad=0.005", fc="white", ec="#cc0000", ls="--", lw=1.5))
            ax.text(x + i * (w + 0.01) + w / 2, y + 0.08, "?", ha="center", va="center", fontsize=16, color="#cc0000")
        else:
            ax.add_patch(FancyBboxPatch((x + i * (w + 0.01), y), w, 0.16, boxstyle="round,pad=0.005", fc=c, ec="none"))
            ax.text(x + i * (w + 0.01) + w / 2, y + 0.08, lab, ha="center", va="center", fontsize=10, color="white")


def analogy():
    fig, ax = canvas(11, 7)
    ax.text(0.5, 0.97, "Sending a book to a friend, page by page", ha="center", fontsize=14, weight="bold")
    ax.text(0.02, 0.88, "Problem: some pages get lost on the way", fontsize=11, weight="bold")
    book(ax, 0.02, 0.68, ["1", "2", "3", "4", "5", "6"], lost=(2, 4))
    ax.text(0.02, 0.62, "Method 1 — Selective retransmission", fontsize=11, color=ORANGE, weight="bold", va="top")
    ax.text(0.02, 0.57, "Friend says: \"pages 3 and 5 are missing\".\nYou resend only those pages.\nCost: waiting for the message to travel back.",
            fontsize=10, color=ORANGE, va="top")
    ax.text(0.55, 0.88, "Method 2 — Erasure coding", fontsize=11, color=GREEN, weight="bold")
    book(ax, 0.55, 0.68, ["1", "2", "3", "P"], lost=(1,), colors={3: GREEN})
    ax.text(0.55, 0.62, "Also send a recovery page P = 1 ⊕ 2 ⊕ 3", fontsize=10, color=GREEN, va="top")
    ax.text(0.55, 0.57, "If page 2 is lost: 2 = 1 ⊕ 3 ⊕ P\n→ rebuilt immediately, no waiting.\nCost: one extra page; only ONE lost page\nper group can be rebuilt.",
            fontsize=10, color=GREEN, va="top")
    box(ax, 0.06, 0.05, 0.88, 0.22, "Our project: a smart helper that looks at the size of the book, how often pages get lost,\n"
                                    "and whether losses come in bunches (bursts) — and then picks the cheapest method\n"
                                    "(and how many recovery pages to add) for every book it sends.", PINK, fs=11)
    save(fig, "analogy_book")
    fig, ax = canvas(10, 3.6)
    ax.text(0.5, 0.92, "Why bursts matter: same number of lost pages, different outcome", ha="center", fontsize=12, weight="bold")
    ax.text(0.02, 0.75, "Random losses (spread out)", fontsize=10)
    book(ax, 0.02, 0.45, [str(i) for i in range(1, 9)], lost=(1, 6), w=0.045)
    ax.text(0.02, 0.30, "groups {1,3,5,7} {2,4,6,8}: one loss each → both rebuilt ✔", fontsize=9, color=GREEN)
    ax.text(0.52, 0.75, "Burst losses (bunched together)", fontsize=10)
    book(ax, 0.52, 0.45, [str(i) for i in range(1, 9)], lost=(2, 3, 4, 5), w=0.045)
    ax.text(0.52, 0.30, "4 adjacent pages lost → two per group → cannot rebuild ✘\n→ the helper must pick stronger codes or retransmission", fontsize=9, color="#cc0000")
    save(fig, "analogy_burst")


def rdma():
    fig, ax = canvas(10, 3.8)
    box(ax, 0.02, 0.3, 0.25, 0.45, "Computer A\nmemory", BLUE, fs=11)
    box(ax, 0.73, 0.3, 0.25, 0.45, "Computer B\nmemory", BLUE, fs=11)
    arrow(ax, 0.27, 0.62, 0.73, 0.62, "RDMA: network card copies memory → memory directly", c=GREEN)
    arrow(ax, 0.27, 0.40, 0.73, 0.40, "normal path: through the operating system (slower)", c=GREY)
    ax.text(0.5, 0.12, "Like a courier who walks straight into your friend's room and puts the parcel on the desk,\n"
                       "instead of leaving it at the reception, where someone has to carry it upstairs.", ha="center", fontsize=9)
    save(fig, "rdma_analogy")


def xor_example():
    fig, ax = canvas(9, 4.2)
    vals = [("A", 5), ("B", 7), ("C", 9)]
    for i, (n, v) in enumerate(vals):
        box(ax, 0.04 + i * 0.16, 0.62, 0.13, 0.22, f"{n} = {v}\n{v:04b}", BLUE, fs=12)
    box(ax, 0.55, 0.62, 0.16, 0.22, "P = A⊕B⊕C\n= 11\n1011", GREEN, fs=11)
    ax.text(0.79, 0.73, "sent with\nthe data", fontsize=10, color=GREEN, va="center")
    ax.text(0.04, 0.50, "B is lost on the way:", fontsize=11, color="#cc0000")
    box(ax, 0.04, 0.12, 0.13, 0.22, "A = 5\n0101", BLUE, fs=12)
    ax.add_patch(FancyBboxPatch((0.20, 0.12), 0.13, 0.22, boxstyle="round,pad=0.02", fc="white", ec="#cc0000", ls="--", lw=1.5))
    ax.text(0.265, 0.23, "B = ?", ha="center", va="center", fontsize=12, color="#cc0000")
    box(ax, 0.36, 0.12, 0.13, 0.22, "C = 9\n1001", BLUE, fs=12)
    box(ax, 0.55, 0.12, 0.16, 0.22, "P = 11\n1011", GREEN, fs=12)
    ax.text(0.74, 0.23, "B = A ⊕ C ⊕ P\n= 0101 ⊕ 1001 ⊕ 1011\n= 0111 = 7  ✔", fontsize=11, va="center")
    save(fig, "xor_example")


def bitmap():
    fig, ax = canvas(9, 3.2)
    ax.text(0.02, 0.88, "Message split into chunks; the receiver's bitmap marks what arrived", fontsize=11, weight="bold")
    bits = [1, 1, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1]
    for i, b in enumerate(bits):
        box(ax, 0.02 + i * 0.08, 0.40, 0.07, 0.30, f"{i}\n{'✔' if b else '✘'}", GREEN if b else "#cc0000", fs=10)
        ax.text(0.055 + i * 0.08, 0.27, str(b), ha="center", fontsize=13, family="monospace")
    ax.text(0.02, 0.08, "bitmap = 1101 1101 1111  →  software knows exactly that chunks 2 and 6 are missing", fontsize=10)
    save(fig, "bitmap")


if __name__ == "__main__":
    architecture(); dataflow(); flowchart(); analogy(); rdma(); xor_example(); bitmap()
    print("diagrams written to", OUT)
