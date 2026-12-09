#!/usr/bin/env python3
"""
check_paper_numbers.py — recompute every number quoted in the 2-page paper
(paper/extended_paper/Adaptive_SDR_RDMA.tex) from the project's own data and check it against the text.

For each claim it records: the text as written in the paper, the value recomputed from data, the source
file(s), and two checks:
  in_tex    the quoted text really appears in Adaptive_SDR_RDMA.tex
  matches   the recomputed value, rounded as in the paper, equals the quoted value
              (or, for ranges, the recomputed range rounds to the quoted range)
Claims that are facts quoted from the ORIGINAL SDR-RDMA paper are marked source = "SDR-RDMA paper" and are
checked against paper/paper_summary.md instead of recomputed.

Output: results/processed/paper_numbers_check.csv and a summary on stdout.  Exit code 1 if any check fails.
Needs only the processed data, the manifests, the logs and the sources (not the bulk per-message raw CSVs),
plus pandas and numpy. The course cluster's Python 3.6 has no pandas; there, run `pip3 install --user pandas numpy`
first, or run the check on any machine with the same files (the cluster copy is byte-identical).

Run from the project root:  python3 experiments/scripts/check_paper_numbers.py
"""
from __future__ import annotations

import glob
import json
import re
import sys
from pathlib import Path

import numpy as np
import pandas as pd

ROOT = Path(__file__).resolve().parents[2]
P = ROOT / "results" / "processed"
TEX = (ROOT / "paper" / "extended_paper" / "Adaptive_SDR_RDMA.tex").read_text()
TEX_FLAT = " ".join(TEX.split())
KEYS = ["p_block", "p_cpu", "p_scenario", "p_size", "p_chunk", "p_loss", "p_burst"]
rows = []


def gm(x):
    return float(np.exp(np.log(np.asarray(x, dtype=float)).mean()))


def csv(name):
    return pd.read_csv(P / name)


def claim(where, text, value, decimals, source, quoted=None, scale=1.0):
    """value: float or (lo, hi). quoted: the number(s) as written (defaults to parsing `text`)."""
    nums = quoted if quoted is not None else [float(x) for x in re.findall(r"\d+(?:\.\d+)?", text.replace("\\,", ""))]
    vals = list(value) if isinstance(value, (tuple, list)) else [value]
    got = [round(v * scale, decimals) for v in vals]
    want = [round(float(n), decimals) for n in nums[: len(got)]]
    ok = all(abs(g - w) < 10 ** (-decimals) / 2 + 1e-9 for g, w in zip(got, want))
    rows.append({"where": where, "paper_text": text, "recomputed": ", ".join(f"{v * scale:.4g}" for v in vals),
                 "source": source, "in_tex": " ".join(text.split()) in TEX_FLAT, "matches": ok})


def fact(where, text, source, evidence: bool):
    rows.append({"where": where, "paper_text": text, "recomputed": "n/a (fact)", "source": source,
                 "in_tex": " ".join(text.split()) in TEX_FLAT, "matches": bool(evidence)})


# ------------------------------------------------------------------ E4 (main result)
e4 = csv("E4_adaptive_vs_fixed.csv"); e4 = e4[e4["adaptive_variant"] == "adaptive"]
s4 = csv("E4_summary.csv")
fx = s4[s4["strategy_label"] != "adaptive"]
best = fx.groupby(KEYS)["median_ms"].min().rename("b")
m4 = fx.merge(best, on=KEYS); m4["r"] = m4["median_ms"] / m4["b"]
fixed_gm = {k: gm(g["r"]) for k, g in m4.groupby("strategy_label")}
src4 = "results/processed/E4_adaptive_vs_fixed.csv, E4_summary.csv"
claim("abstract", "In 182 simulated", len(e4), 0, src4)
claim("abstract", "93.4\\,\\% of cases", (e4["ratio_to_best"] <= 1.05).mean() * 100, 1, src4)
claim("abstract", "geo-mean 0.999", gm(e4["ratio_to_best"]), 3, src4)
claim("abstract", "up to 9.9\\x\\ faster than the worst", e4["speedup_vs_worst"].max(), 1, src4)
claim("results (1)", "in 65.4\\,\\% of cases", (e4["ratio_to_best"] <= 1 + 1e-12).mean() * 100, 1, src4)
claim("results (1)", "geo-mean 0.999 (worst 1.22\\x)", (gm(e4["ratio_to_best"]), e4["ratio_to_best"].max()), 2, src4,
      quoted=[0.999, 1.22])
claim("results (1)", "MDS(32,8), averages 1.098", fixed_gm["mds:32:8"], 3, src4, quoted=[1.098])
bad = e4[e4["ratio_to_best"] > 1.05]
lh = bad[(bad["p_scenario"] == "LH") & (bad["p_burst"] > 1)]; dc = bad[bad["p_scenario"] == "DC"]
claim("results weak spots", "trails MDS(32,8) by up to 1.22\\x", lh["ratio_to_best"].max(), 2, src4, quoted=[1.22])
claim("results weak spots", "up to 1.16\\x\\ slower for small DC messages", dc["ratio_to_best"].max(), 2, src4)
fact("results weak spots", "at 5--10\\,\\% loss", src4, bool((bad["p_loss"] >= 0.01).all()))

# ------------------------------------------------------------------ E3 minimal NACK
e3 = csv("E3_summary.csv"); k3 = KEYS + ["strategy_label"]
j = (e3[e3["p_request"] == "minimal"].set_index(k3)
     .join(e3[e3["p_request"] == "paper"].set_index(k3), lsuffix="_m", rsuffix="_p", how="inner"))
lossy = j[j["mean_retx_MB_p"] > 0]
claim("results (5)", "by a median of 73\\,\\%", (1 - lossy["mean_retx_MB_m"] / lossy["mean_retx_MB_p"]).median() * 100, 0,
      "results/processed/E3_summary.csv", quoted=[73])
claim("table 1", "minimal NACK ($-$73\\,\\% resent bytes)", (1 - lossy["mean_retx_MB_m"] / lossy["mean_retx_MB_p"]).median() * 100, 0,
      "results/processed/E3_summary.csv", quoted=[73])
claim("results (5)", "slower in 12\\,\\% of configurations",
      ((j["median_ms_m"] / j["median_ms_p"]) > 1.05).mean() * 100, 0, "results/processed/E3_summary.csv", quoted=[12])

# ------------------------------------------------------------------ E5-E9
for e, txt, quoted in [("E5", "0.90--1.005 (size)", [0.90, 1.005]), ("E6", "0.96--1.03 (chunk)", [0.96, 1.03]),
                       ("E7", "0.74--1.02 (loss rate)", [0.74, 1.02])]:
    a = csv(f"{e}_adaptive_vs_fixed.csv"); a = a[a["adaptive_variant"] == "adaptive"]["ratio_to_best"]
    dec = 3 if e == "E5" else 2
    claim("results (3)", txt, (round(a.min(), 2), a.max()), dec, f"results/processed/{e}_adaptive_vs_fixed.csv",
          quoted=quoted)
e8 = csv("E8_adaptive_vs_fixed.csv")
a8 = e8[e8["adaptive_variant"] == "adaptive"]; b8 = e8[e8["adaptive_variant"] == "adaptive/no_pattern"]
claim("results (4) / abstract", "burst-blind variant is up to 1.73\\x", b8["ratio_to_best"].max(), 2,
      "results/processed/E8_adaptive_vs_fixed.csv", quoted=[1.73])
claim("results (4)", "within 5\\,\\% in 94\\,\\% of 36 configs", ((a8["ratio_to_best"] <= 1.05).mean() * 100, len(a8)), 0,
      "results/processed/E8_adaptive_vs_fixed.csv", quoted=[94, 36])
claim("results (4)", "up to 15\\,\\% better than every fixed code", (1 - a8["ratio_to_best"].min()) * 100, 0,
      "results/processed/E8_adaptive_vs_fixed.csv", quoted=[15])
e9 = csv("E9_adaptive_vs_fixed.csv")
claim("results (2)", "within 0--3\\,\\% of the best", ((e9[e9["adaptive_variant"] == "adaptive"]["ratio_to_best"].min() - 1) * 100,
      (e9[e9["adaptive_variant"] == "adaptive"]["ratio_to_best"].max() - 1) * 100), 0,
      "results/processed/E9_adaptive_vs_fixed.csv", quoted=[0, 3])
claim("results (2)", "up to 2.54\\x\\ (E9)", e9[e9["adaptive_variant"] == "adaptive/no_parity"]["ratio_to_best"].max(), 2,
      "results/processed/E9_adaptive_vs_fixed.csv", quoted=[2.54])

# ------------------------------------------------------------------ E11 ablation
s11 = csv("E11_summary.csv"); s11["p_phases"] = s11["p_phases"].fillna("-"); k11 = KEYS + ["p_phases"]
full = s11[s11["strategy_label"] == "adaptive"][k11 + ["median_ms"]].rename(columns={"median_ms": "full"})
m11 = s11.merge(full, on=k11); m11["r"] = m11["median_ms"] / m11["full"]
def r11(block, label):
    return m11[(m11["p_block"] == block) & (m11["strategy_label"] == label)]["r"]
src11 = "results/processed/E11_summary.csv"
claim("results (2)", "2.55\\x\\ (E11)", r11("b0", "adaptive/no_parity").max(), 2, src11, quoted=[2.55])
claim("results (3)", "size-blind ablation is up to 1.10\\x", r11("b0", "adaptive/no_size").max(), 2, src11, quoted=[1.10])
claim("results (5) / abstract", "up to 2.5\\x\\ (E11)", r11("cpumeas", "adaptive/no_cpu").max(), 1, src11, quoted=[2.5])
fixed_b1 = [r11("b1", k).median() for k in ("mds:32:8", "sr_nack", "xor:32:8")]
claim("results (4)", "every fixed strategy by 6.5--13\\,\\%", ((min(fixed_b1) - 1) * 100, (max(fixed_b1) - 1) * 100), 0,
      src11, quoted=[6.5, 13])
orc = m11[m11["strategy_label"] == "adaptive/oracle"]["r"]
claim("results (4)", "costs at most 3.9\\,\\%", ((1 / orc).max() - 1) * 100, 1, src11, quoted=[3.9])

# ------------------------------------------------------------------ E12 sensitivity, E13 cluster-calibrated
e12 = csv("E12_adaptive_vs_fixed.csv"); a12 = e12[e12["adaptive_variant"] == "adaptive"]
src12 = "results/processed/E12_adaptive_vs_fixed.csv"
rr = a12[a12["p_block"] == "rtt"]["ratio_to_best"]; rb = a12[a12["p_block"] == "bw"]["ratio_to_best"]
claim("results robustness", "0.92--1.04 for RTT", (rr.min(), rr.max()), 2, src12, quoted=[0.92, 1.04])
claim("results robustness", "0.94--1.00 for", (rb.min(), rb.max()), 2, src12, quoted=[0.94, 1.00])
claim("results (5)", "13.5\\x\\ (E12)", e12[e12["adaptive_variant"] == "adaptive/no_cpu"]["ratio_to_best"].max(), 1, src12,
      quoted=[13.5])
e13 = csv("E13_adaptive_vs_fixed.csv"); a13 = e13[e13["adaptive_variant"] == "adaptive"]
fact("results robustness", "selects SR-NACK in all 162 configurations",
     "results/processed/E13_adaptive_vs_fixed.csv", len(a13) == 162 and (a13["adaptive_top_choice"] == "sr_nack").all())
lb = (ROOT / "results" / "env").glob("perftest_loopback_*.txt")
bw = None
for f in lb:
    mm = re.search(r"^\s*1048576\s+\d+\s+([\d.]+)\s+([\d.]+)", f.read_text(), re.M)
    if mm: bw = float(mm.group(2))
claim("results robustness", "IB loopback (45.9\\,Gbit/s)", bw, 1, "results/env/perftest_loopback_master.local_*.txt",
      quoted=[45.9])

# ------------------------------------------------------------------ E10 measured CPU
e10 = csv("E10_summary.csv"); g = e10[(e10["p_size"] == "16M") & (e10["p_chunk"] == "4K") & np.isclose(e10["p_loss"], 0.01)]
enc = g.set_index("strategy_label")["mean_cpu_encode_us"] / 1000
claim("results (5)", "takes $\\approx$188\\,ms", enc["mds:32:8"], 0, "results/processed/E10_summary.csv", quoted=[188])
claim("results (5)", "$\\approx$11\\,ms for XOR", enc["xor:32:8"], 0, "results/processed/E10_summary.csv", quoted=[11])
claim("results (5)", "all 12\\,000 real-byte transfers verified", (e10["messages"].sum(), e10["verified_rate"].min() * 100), 0,
      "results/processed/E10_summary.csv", quoted=[12000, 100])

# ------------------------------------------------------------------ S1 scalability model
s1 = csv("S1_ring_allreduce_model.csv").pivot_table(index=["loss", "datacenters"], columns="strategy", values="mean_ms")
ratio = pd.concat([s1["sr_nack"] / s1["adaptive"], s1["sr_nack"] / s1["mds:32:8"]])
claim("results robustness", "adaptive/EC 1.6--2.2\\x\\ faster than SR-NACK", (ratio.min(), ratio.max()), 1,
      "results/processed/S1_ring_allreduce_model.csv", quoted=[1.6, 2.2])

# ------------------------------------------------------------------ R1 / R2 reproduction
r1 = csv("R1_paper_claims_check.csv")
direct = r1["status"].str.startswith("reproduced") & ~r1["status"].str.contains("qualitatively")
claim("results reproduction", "six of nine", (direct.sum(), len(r1)), 0, "results/processed/R1_paper_claims_check.csv",
      quoted=[6, 9])
olog = ROOT / "results" / "logs" / "cluster" / "R1_official_cluster.log"
r1o = P / "R1_official_paper_claims_check.csv"
fact("results reproduction", "With the authors' unmodified model run on the testbed",
     "results/logs/cluster/R1_official_cluster.log, results/processed/R1_official_paper_claims_check.csv",
     olog.exists() and "master.local" in olog.read_text() and "IDENTICAL" in olog.read_text()
     and r1o.exists() and list(pd.read_csv(r1o)["status"]) == list(r1["status"]))
mx = float(re.search(r"([\d.]+)x", r1.loc[r1["paper_statement"].str.contains("Fig.9"), "artifact_output"].iloc[0]).group(1))
claim("results reproduction", "speed-up 6.59\\x", mx, 2, "results/processed/R1_paper_claims_check.csv", quoted=[6.59])
r2 = csv("R2_model_validation.csv"); med = (r2["sim_vs_artifact_rel"].abs() * 100).groupby(r2["strategy"]).median()
claim("results reproduction", "0.62\\,\\% (SR)", med["sr_rto"], 2, "results/processed/R2_model_validation.csv", quoted=[0.62])
claim("results reproduction", "0.01\\,\\% (XOR)", med["xor:32:8"], 2, "results/processed/R2_model_validation.csv", quoted=[0.01])
claim("results reproduction", "$\\approx$0\\,\\% (MDS)", med["mds:32:8"], 1, "results/processed/R2_model_validation.csv", quoted=[0])

# ------------------------------------------------------------------ campaign size, tests, design facts
runs = msgs = 0
for mf in glob.glob(str(ROOT / "results" / "raw" / "*" / "manifest.jsonl")):
    if mf.endswith("_quick/manifest.jsonl"):
        continue
    for line in open(mf):
        cmd = json.loads(line)["command"]; runs += 1
        t = re.search(r"--trials (\d+)", cmd); ph = re.search(r"--phases (\S+)", cmd)
        msgs += int(t.group(1)) if t else sum(int(x.split(":")[2]) for x in ph.group(1).split(",")) if ph else 0
claim("methodology", "35\\,780 runs", runs, 0, "results/raw/*/manifest.jsonl", quoted=[35780])
claim("methodology", "9.16\\,M messages", msgs / 1e6, 2, "results/raw/*/manifest.jsonl", quoted=[9.16])
ntests = sum(len(re.findall(r"^TEST\(", Path(f).read_text(), re.M)) for f in glob.glob(str(ROOT / "tests" / "*" / "test_*.c")))
claim("methodology", "all 40 tests", ntests, 0, "tests/*/test_*.c", quoted=[40])
logs = " ".join(Path(f).read_text() for f in glob.glob(str(ROOT / "results" / "logs" / "cluster" / "cluster_tests_gcc*.log")))
fact("methodology", "also on the testbed, gcc 4.8.5/9.3.1", "results/logs/cluster/cluster_tests_gcc48.log, _gcc9.log",
     logs.count("6 passed, 0 failed") >= 2)
asan = " ".join(Path(f).read_text() for f in glob.glob(str(ROOT / "results" / "logs" / "tests_asan_*.log")))
fact("methodology", "ASan/UBSan clean", "results/logs/tests_asan_*.log", "6 passed, 0 failed" in asan)
fact("design", "48-byte chunk headers", "src/baseline/chunk_protocol.h",
     "#define SDR_HDR_BYTES   48u" in (ROOT / "src/baseline/chunk_protocol.h").read_text())
ctl = (ROOT / "src/adaptive/controller.c").read_text()
fact("design", "forgetting factor $\\lambda=0.9$", "src/adaptive/controller.c", "sdr_est_init(&c->est, 0.9," in ctl)
fact("abstract / design", "30 XOR/MDS$(k,m)$ codes", "src/adaptive/controller.c (K={8,16,32,64}, M={1,2,4,8}, M*2<=K, XOR+MDS)",
     sum(1 for k in (8, 16, 32, 64) for mm_ in (1, 2, 4, 8) if mm_ * 2 <= k) * 2 == 30)
fact("table 1", "Argmin of predicted completion over 31 candidates", "src/adaptive/controller.c (1 SR + 30 EC)",
     "c->cand[c->ncand++] = sr;" in ctl)
scen = json.loads((ROOT / "experiments/configs/scenarios.json").read_text())
fact("methodology", "long-haul (LH) 400\\,Gbit/s, 25\\,ms RTT", "experiments/configs/scenarios.json",
     scen["LH"]["--bw"] == 400 and scen["LH"]["--rtt-ms"] == 25)
fact("methodology", "datacenter (DC) 200\\,Gbit/s, 5\\,$\\mu$s", "experiments/configs/scenarios.json",
     scen["DC"]["--bw"] == 200 and scen["DC"]["--rtt-us"] == 5)
summ = (ROOT / "paper" / "paper_summary.md").read_text()
fact("introduction", "up to 5\\x\\ and 12\\x", "SDR-RDMA paper (paper/paper_summary.md)", "5×" in summ and "12" in summ)

# ------------------------------------------------------------------ report
df = pd.DataFrame(rows)
out = P / "paper_numbers_check.csv"
df.to_csv(out, index=False)
fails = df[~(df["in_tex"] & df["matches"])]
print(f"{len(df)} claims checked: {len(df) - len(fails)} OK, {len(fails)} FAILED  ->  {out.relative_to(ROOT)}")
if len(fails):
    print(fails.to_string(index=False))
sys.exit(1 if len(fails) else 0)
