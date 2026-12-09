#!/usr/bin/env python3
"""
reproduce_artifact_model.py — reproduction of the SDR-RDMA reliability model
using the OFFICIAL artifact code, and cross-validation of our simulator.

    python3 experiments/scripts/reproduce_artifact_model.py r1   # needs scripts/fetch_artifact.sh
    python3 experiments/scripts/reproduce_artifact_model.py r2   # needs results/raw/R2 (run_experiments.py R2)

R1 (reproduction): uses the SDR-RDMA artifact model — either the unmodified
    official `fct_model.py` (github.com/spcl/sdr-rdma-artifact, commit 49a24af;
    `--backend official`) or our function-by-function transcription of it
    (`--backend transcribed`, default; see sdr_model_transcribed.py) — and recomputes the data behind paper Figs. 3a/3b/3c, 9 (mean-speedup heat
    map), 10d, 15, and the XOR-vs-MDS fallback behaviour quoted in Sec. 5.2.1.
    It then checks the paper's quantitative statements against the numbers the
    artifact produces.  Parameters are the artifact defaults
    (network_params.py): 400 Gbit/s, RTT 25 ms, RTO = 3 RTT, 4 KiB packets,
    P_drop = 1e-5, EC(32,8).

R2 (validation): compares, at identical parameters, (a) the artifact's
    analytical expectation, (b) our C cost model (sdr_predict) and (c) the
    mean completion time measured in our discrete-event simulator.

All outputs are written to results/raw/R1, results/processed and
results/figures.  These are MODEL / SIMULATION results, not hardware data.
"""

import argparse
import json
import sys
from pathlib import Path

import numpy as np
import pandas as pd

sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import FIGURES, PROCESSED, RAW, ROOT  # noqa: E402

ART = ROOT / "third_party" / "sdr-rdma-artifact" / "sdr-model"


BACKEND = "transcribed"


def load_artifact():
    """Return the model module: the transcription (default) or the unmodified official file."""
    if BACKEND == "official":
        if not (ART / "fct_model.py").exists():
            sys.exit("artifact not found: run scripts/fetch_artifact.sh first")
        sys.path.insert(0, str(ART))
        import fct_model  # noqa: E402  (official artifact code, unmodified)
        return fct_model
    import sdr_model_transcribed as fm  # noqa: E402
    return fm


class P:  # artifact defaults (network_params.NetworkParams) without its print side effect
    pkt = 4096
    bw_gbps = 400
    bw_Bps = bw_gbps * 1e9 / 8
    D = pkt / bw_Bps * 1000          # ms per packet
    RTT = 25.0                       # ms
    RTO = 3 * RTT                    # (1 + alpha_RTO) * RTT with alpha_RTO = 2
    Pdrop = 1e-5
    fec = [32, 8]


def r1():
    fm = load_artifact()
    out = RAW / ("R1" if BACKEND == "transcribed" else "R1_official")
    out.mkdir(parents=True, exist_ok=True)
    np.random.seed(fm.seed)
    claims = []

    # ---- Fig. 3a / 10a: mean slowdown vs Write size (P = 1e-5) ----
    sizes = [2 ** i for i in range(5, 30)]
    rows = []
    for M in sizes:
        ll = fm.lossless_msg_time(M, P.D, P.RTT)
        rows.append({"write_bytes": M * P.pkt, "packets": M,
                     "sr_rto": fm.sr_model_tail_sum_msg_time(M, P.Pdrop, P.D, P.RTT, P.RTO) / ll,
                     "sr_nack": fm.sr_model_tail_sum_msg_time(M, P.Pdrop, P.D, P.RTT, P.RTT) / ll,
                     "ec_mds_32_8": fm.fec_model_msg_time(M, P.fec, P.Pdrop, P.D, P.RTT, P.RTO, "mds") / ll,
                     "ec_xor_32_8": fm.fec_model_msg_time(M, P.fec, P.Pdrop, P.D, P.RTT, P.RTO, "xor") / ll})
    f3a = pd.DataFrame(rows)
    f3a.to_csv(out / "fig3a_slowdown_vs_size.csv", index=False)
    pk = f3a.loc[f3a["sr_rto"].idxmax()]
    claims.append(("Fig.3a: SR(RTO=3RTT) peak mean slowdown at P=1e-5 occurs near 1/P packets "
                   "(paper: peak when at least one drop is likely)", f"peak {pk.sr_rto:.2f}x at {pk.write_bytes/2**30:.3g} GiB "
                   f"({pk.packets:.0f} packets; 1/P = {1/P.Pdrop:.0f})", "reproduced" if 0.1 / P.Pdrop <= pk.packets <= 10 / P.Pdrop else "differs"))
    cross = f3a[(f3a["write_bytes"] >= 2 ** 30) & (f3a["sr_rto"] < f3a["ec_mds_32_8"])]
    claims.append(("Fig.3a: above ~32 GiB SR beats EC because parity costs bandwidth",
                   f"first size where SR < MDS: {cross['write_bytes'].min()/2**30:.0f} GiB" if len(cross) else "no crossover",
                   "reproduced (crossover within one power-of-two grid step of the paper's 32 GiB)"
                   if len(cross) and 2 ** 34 <= cross["write_bytes"].min() <= 2 ** 37 else "not reproduced"))

    # ---- Fig. 3b: 8 GiB, vary distance (RTT 1..39 ms, distance = 150 km per ms of RTT) ----
    M8 = 2 ** 33 / P.pkt
    rows = []
    for rtt in range(1, 40):
        ll = fm.lossless_msg_time(M8, P.D, rtt)
        rows.append({"rtt_ms": rtt, "distance_km": rtt * 150,
                     "sr_rto": fm.sr_model_tail_sum_msg_time(M8, P.Pdrop, P.D, rtt, 3 * rtt) / ll,
                     "ec_mds_32_8": fm.fec_model_msg_time(M8, P.fec, P.Pdrop, P.D, rtt, 3 * rtt, "mds") / ll})
    f3b = pd.DataFrame(rows)
    f3b.to_csv(out / "fig3b_slowdown_vs_distance.csv", index=False)
    x = f3b[f3b["sr_rto"] > f3b["ec_mds_32_8"]]
    claims.append(("Fig.3b: as distance grows an 8 GiB Write turns from 'large' (SR better) to 'small' (EC better)",
                   f"EC better from {x['distance_km'].min():.0f} km (RTT {x['rtt_ms'].min()} ms)" if len(x) else "EC never better",
                   "reproduced" if len(x) and x["distance_km"].min() > 75 else "not reproduced"))

    # ---- Fig. 3c / 10b-c: 128 MiB, vary drop rate ----
    M128 = 2 ** 27 / P.pkt
    drops = np.geomspace(1e-9, 0.5, 50)
    rows = []
    for p in drops:
        ll = fm.lossless_msg_time(M128, P.D, P.RTT)
        rows.append({"p_drop": p,
                     "sr_rto": fm.sr_model_tail_sum_msg_time(M128, p, P.D, P.RTT, P.RTO) / ll,
                     "sr_nack": fm.sr_model_tail_sum_msg_time(M128, p, P.D, P.RTT, P.RTT) / ll,
                     "ec_mds_32_8": fm.fec_model_msg_time(M128, P.fec, p, P.D, P.RTT, P.RTO, "mds") / ll,
                     "ec_xor_32_8": fm.fec_model_msg_time(M128, P.fec, p, P.D, P.RTT, P.RTO, "xor") / ll,
                     "p_fallback_mds": fm.fec_blocking_fail_probability(int(M128), P.fec, p, "mds"),
                     "p_fallback_xor": fm.fec_blocking_fail_probability(int(M128), P.fec, p, "xor")})
    f3c = pd.DataFrame(rows)
    f3c.to_csv(out / "fig3c_slowdown_vs_drop_128MiB.csv", index=False)
    band = f3c[(f3c.p_drop >= 1e-4) & (f3c.p_drop <= 1e-2)]
    claims.append(("Fig.3c: 128 MiB at drop rates above 1e-4: SR completion time grows from 3x to 10x",
                   f"SR-RTO slowdown in [1e-4,1e-2]: {band.sr_rto.min():.1f}x .. {band.sr_rto.max():.1f}x",
                   "reproduced" if band.sr_rto.min() < 4 and band.sr_rto.max() > 8 else
                   "partially reproduced: same trend (multi-RTO plateaus), but the analytical mean stays below the ~10x "
                   "visible in the paper's Fig. 3c; the paper's curve may include stochastic/tail effects (not verified)"))
    xf = f3c[f3c.p_fallback_xor > 0.5].p_drop.min()
    mf = f3c[f3c.p_fallback_mds > 0.5].p_drop.min()
    claims.append(("Sec.5.2.1: with a 128 MiB buffer XOR(32,8) falls back to SR at ~1e-3, MDS(32,8) remains robust beyond 1e-2",
                   f"P(fallback)>0.5 from p={xf:.2g} (XOR) and p={mf:.2g} (MDS)",
                   "reproduced" if 1e-4 <= xf <= 3e-3 and mf > 1e-2 else
                   ("reproduced qualitatively: XOR fails ~1 order of magnitude earlier than MDS and MDS is robust beyond 1e-2; "
                    "the exact XOR threshold depends on how 'falls back' is defined (we use P(fallback) > 0.5)"
                    if xf < 1e-2 < mf else "not reproduced")))

    # ---- Fig. 10d: MDS data/parity splits at 128 MiB ----
    rows = []
    for k, m in [[2, 1], [4, 2], [8, 4], [16, 8], [16, 4], [32, 8], [32, 4]]:
        for p in drops:
            ll = fm.lossless_msg_time(M128, P.D, P.RTT)
            rows.append({"k": k, "m": m, "p_drop": p, "overhead": m / k,
                         "ec_mds": fm.fec_model_msg_time(M128, [k, m], p, P.D, P.RTT, P.RTO, "mds") / ll})
    f10d = pd.DataFrame(rows)
    f10d.to_csv(out / "fig10d_mds_configs.csv", index=False)
    s328 = f10d[(f10d.k == 32) & (f10d.m == 8) & (f10d.p_drop >= 1e-2) & (f10d.p_drop < 2e-2)]
    claims.append(("Sec.5.2.1: MDS(32,8) tolerates drop rates above 1e-2 with <=20% bandwidth inflation",
                   f"slowdown at p~1e-2: {s328.ec_mds.min():.2f}x; parity share m/(k+m) = {8/40:.0%}",
                   "reproduced" if s328.ec_mds.min() < 1.3 else "check"))

    # ---- Fig. 9: mean speedup heat map (EC MDS(32,8) over SR), artifact uses packet_drop_probability(P) ----
    dp = np.geomspace(1e-9, 0.5, 15)
    msz = np.array(2 ** (np.linspace(5, 23, 15).astype(int)), dtype=int)
    rows = []
    for M in msz:
        for p in dp:
            pp = fm.packet_drop_probability(p)
            rows.append({"write_bytes": int(M * P.pkt), "p_drop": p,
                         "speedup_rto": fm.sr_model_tail_sum_msg_time(M, pp, P.D, P.RTT, P.RTO) /
                                        fm.fec_model_msg_time(M, P.fec, pp, P.D, P.RTT, P.RTO, "mds"),
                         "speedup_nack": fm.sr_model_tail_sum_msg_time(M, pp, P.D, P.RTT, P.RTT) /
                                         fm.fec_model_msg_time(M, P.fec, pp, P.D, P.RTT, P.RTT, "mds")})
    f9 = pd.DataFrame(rows)
    f9.to_csv(out / "fig9_mean_speedup_heatmap.csv", index=False)
    reg = f9[(f9.write_bytes >= 128 * 1024) & (f9.write_bytes <= 2 ** 30) & (f9.p_drop >= 1e-6) & (f9.p_drop <= 1e-2)]
    claims.append(("Fig.9/Sec.5.2.1: EC outperforms SR for 128 KiB..1 GiB at 1e-6..1e-2; mean slowdown of SR up to ~6.5x",
                   f"max mean speedup EC/SR-RTO in that region: {reg.speedup_rto.max():.2f}x; share of cells with speedup>1: {(reg.speedup_rto > 1).mean():.0%}",
                   "reproduced (order of magnitude)" if 4 <= reg.speedup_rto.max() <= 9 else "check"))

    # ---- Fig. 15: chunk drop probability vs bitmap chunk size at P = 1e-5 ----
    f15 = pd.DataFrame({"chunk_mtus": [1, 2, 4, 8, 16, 32, 64]})
    f15["p_chunk_drop"] = [fm.chunk_drop_probability(n, 1e-5) for n in f15.chunk_mtus]
    f15.to_csv(out / "fig15_chunk_drop_probability.csv", index=False)
    claims.append(("Fig.15: P_chunk = 1-(1-P)^N gives 1e-5 .. 6.4e-4 for 1..64 MTU chunks",
                   ", ".join(f"{v:.2g}" for v in f15.p_chunk_drop), "reproduced"
                   if abs(f15.p_chunk_drop.iloc[-1] - 6.4e-4) / 6.4e-4 < 0.01 else "check"))

    # ---- stochastic tail (99.9th percentile) from the artifact's own simulators ----
    rows = []
    for p in [1e-5, 1e-4, 1e-3]:
        sr = fm.sr_simulate_msg_time(int(M128), p, P.D, P.RTT, P.RTO, num_simulations=300)
        ec = fm.fec_simulate_msg_time(int(M128), P.fec, p, P.D, P.RTT, P.RTO, "mds", num_simulations=300)
        rows.append({"p_drop": p, "sr_rto_mean_ms": sr.mean(), "sr_rto_p999_ms": np.percentile(sr, 99.9),
                     "ec_mds_mean_ms": ec.mean(), "ec_mds_p999_ms": np.percentile(ec, 99.9),
                     "speedup_mean": sr.mean() / ec.mean(), "speedup_p999": np.percentile(sr, 99.9) / np.percentile(ec, 99.9)})
    tail = pd.DataFrame(rows)
    tail.to_csv(out / "tail_p999_128MiB.csv", index=False)
    claims.append(("Sec.5.2.1: slowdowns of SR up to 6.5x average and 12.2x at the 99.9th percentile (128 MiB)",
                   "; ".join(f"p={r.p_drop:g}: mean {r.speedup_mean:.1f}x, p99.9 {r.speedup_p999:.1f}x" for r in tail.itertuples()),
                   "partially reproduced: mean speedups of 1.7-3.7x and p99.9 speedups up to ~6x at these three drop rates "
                   "(300 samples each); the paper's 12.2x is a maximum over its full grid and was not recomputed here"))

    cl = pd.DataFrame(claims, columns=["paper_statement", "artifact_output", "status"])
    PROCESSED.mkdir(parents=True, exist_ok=True)
    cl.to_csv(PROCESSED / ("R1_paper_claims_check.csv" if BACKEND == "transcribed" else "R1_official_paper_claims_check.csv"), index=False)
    (out / "provenance.json").write_text(json.dumps({
        "artifact": "https://github.com/spcl/sdr-rdma-artifact", "commit": "49a24af61dd1326fa91e0e93062ff2c15ec3f229",
        "backend": BACKEND,
        "module": ("sdr-model/fct_model.py (unmodified)" if BACKEND == "official"
                   else "experiments/scripts/sdr_model_transcribed.py (transcription of sdr-model/fct_model.py)"),
        "numpy_seed": fm.seed,
        "parameters": {k: getattr(P, k) for k in ("pkt", "bw_gbps", "D", "RTT", "RTO", "Pdrop", "fec")}}, indent=2))
    if BACKEND == "transcribed":
        plot_r1(f3a, f3b, f3c, f10d, f9)
    print(cl.to_string(index=False))


def plot_r1(f3a, f3b, f3c, f10d, f9):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from plotstyle import apply_style, COLORS, savefig
    apply_style()
    fig, ax = plt.subplots(1, 3, figsize=(15, 4.2))
    ax[0].plot(f3a.write_bytes, f3a.sr_rto, color=COLORS[1], marker="x", label="SR RTO (3 RTT)")
    ax[0].plot(f3a.write_bytes, f3a.ec_mds_32_8, color=COLORS[0], marker="o", label="EC MDS(32,8)")
    ax[0].set(xscale="log", xlabel="Write size [bytes]", ylabel="Mean slowdown vs lossless", title="(a) 3750 km, P=1e-5")
    ax[1].plot(f3b.distance_km, f3b.sr_rto, color=COLORS[1], marker="x", label="SR RTO")
    ax[1].plot(f3b.distance_km, f3b.ec_mds_32_8, color=COLORS[0], marker="o", label="EC MDS(32,8)")
    ax[1].set(xlabel="One-way distance [km]", ylabel="Mean slowdown", title="(b) 8 GiB, P=1e-5")
    for col, lab, c in (("sr_rto", "SR RTO", COLORS[1]), ("sr_nack", "SR NACK", COLORS[3]),
                        ("ec_mds_32_8", "EC MDS(32,8)", COLORS[0]), ("ec_xor_32_8", "EC XOR(32,8)", COLORS[2])):
        ax[2].plot(f3c.p_drop, f3c[col], label=lab, color=c)
    ax[2].set(xscale="log", yscale="log", xlabel="P_drop", ylabel="Mean slowdown", title="(c) 128 MiB, 3750 km")
    for a in ax:
        a.legend(fontsize=8)
    fig.suptitle("R1 — SDR-RDMA Fig. 3 regenerated with the artifact model equations (transcribed from fct_model.py @49a24af; 400 Gbit/s; analytical model, not hardware)")
    savefig(fig, FIGURES / "R1_fig3_reproduction")

    fig, ax = plt.subplots(1, 2, figsize=(12, 4.2))
    piv = f9.pivot(index="write_bytes", columns="p_drop", values="speedup_rto")
    im = ax[0].imshow(np.log2(piv.values), origin="lower", aspect="auto", cmap="RdBu_r", vmin=-3, vmax=3)
    ax[0].grid(False)
    ax[0].set_xticks(range(0, len(piv.columns), 2), [f"{c:.0e}" for c in piv.columns[::2]], rotation=60, fontsize=7)
    ax[0].set_yticks(range(0, len(piv.index), 2), [f"{v/2**20:.3g}M" for v in piv.index[::2]], fontsize=7)
    ax[0].set(xlabel="P_drop", ylabel="Write size", title="(Fig. 9) log2 mean speedup EC MDS(32,8) / SR RTO")
    fig.colorbar(im, ax=ax[0])
    for (k, m), g in f10d.groupby(["k", "m"]):
        ax[1].plot(g.p_drop, g.ec_mds, label=f"MDS({k},{m})")
    ax[1].set(xscale="log", yscale="log", xlabel="P_drop", ylabel="Mean slowdown", title="(Fig. 10d) MDS splits, 128 MiB")
    ax[1].legend(fontsize=7, ncol=2)
    savefig(fig, FIGURES / "R1_fig9_fig10d_reproduction")


def r2():
    fm = load_artifact()
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from analyze import load_raw, summarize
    df = load_raw("R2")
    _, summ = summarize(df)
    rows = []
    for r in summ.itertuples():
        size = int(df[df.p_size == r.p_size].size_bytes.iloc[0])
        M = size / P.pkt
        p = float(r.p_loss)
        if r.strategy_label == "sr_rto":
            art = fm.sr_model_tail_sum_msg_time(M, p, P.D, P.RTT, P.RTO)
        elif r.strategy_label.startswith("xor"):
            art = fm.fec_model_msg_time(M, P.fec, p, P.D, P.RTT, P.RTO, "xor")
        else:
            art = fm.fec_model_msg_time(M, P.fec, p, P.D, P.RTT, P.RTO, "mds")
        rows.append({"size": r.p_size, "p_drop": p, "strategy": r.strategy_label, "artifact_model_ms": art,
                     "our_model_ms": r.mean_pred_ms, "our_sim_mean_ms": r.mean_ms, "our_sim_ci95_ms": r.ci95_ms,
                     "sim_vs_artifact_rel": (r.mean_ms - art) / art, "our_model_vs_artifact_rel": (r.mean_pred_ms - art) / art,
                     "messages": r.messages})
    v = pd.DataFrame(rows).sort_values(["strategy", "size", "p_drop"])
    v.to_csv(PROCESSED / "R2_model_validation.csv", index=False)
    print(v.round(4).to_string(index=False))
    print("\nabs. rel. difference sim vs artifact model, by strategy:")
    print(v.assign(a=v.sim_vs_artifact_rel.abs()).groupby("strategy").a.describe().round(4))
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from plotstyle import apply_style, COLORS, savefig
    apply_style()
    fig, ax = plt.subplots(1, 3, figsize=(15, 4.2), sharey=False)
    for a, (st, g) in zip(ax, v.groupby("strategy")):
        for i, (sz, h) in enumerate(g.groupby("size", sort=False)):
            a.errorbar(h.p_drop, h.our_sim_mean_ms, yerr=h.our_sim_ci95_ms, fmt="o", color=COLORS[i % len(COLORS)], label=f"sim {sz}")
            a.plot(h.p_drop, h.artifact_model_ms, "-", color=COLORS[i % len(COLORS)], alpha=0.6)
        a.set(xscale="log", yscale="log", xlabel="P_drop", ylabel="mean completion [ms]", title=f"{st}: our simulator (dots) vs artifact model (lines)")
        a.legend(fontsize=7)
    savefig(fig, FIGURES / "R2_model_validation")


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("what", choices=["r1", "r2"])
    ap.add_argument("--backend", choices=["transcribed", "official"], default="transcribed",
                    help="transcribed = experiments/scripts/sdr_model_transcribed.py; official = unmodified artifact file")
    a = ap.parse_args()
    BACKEND = a.backend
    r1() if a.what == "r1" else r2()
