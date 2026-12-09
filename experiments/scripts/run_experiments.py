#!/usr/bin/env python3
"""
run_experiments.py — expand an experiment configuration into sdrsim runs and
execute them in parallel, preserving everything needed to reproduce them.

Usage
    python3 experiments/scripts/run_experiments.py E4            # one experiment
    python3 experiments/scripts/run_experiments.py E1 E2 E3 -j 16
    python3 experiments/scripts/run_experiments.py all --quick   # smoke test (1 rep, few messages)

For every experiment <ID> the script writes
    results/raw/<ID>/<run_id>.csv     one row per simulated message (sdrsim output)
    results/raw/<ID>/<run_id>.log     sdrsim stderr (calibration, summary)
    results/raw/<ID>/manifest.jsonl   one JSON record per run: exact command, seed,
                                      parameters, exit code, start/end time
    results/raw/<ID>/environment.json machine + binary provenance

Seeds: the seed of a run depends on the experiment id, the configuration
(WITHOUT the strategy) and the repetition index, so all strategies of one
configuration see the same random stream start ("common random numbers"),
which makes paired comparisons fairer.  Warm-up messages (default 5) are
simulated but not recorded.

IMPORTANT: every network time produced here is VIRTUAL time from the
simulator's channel model, and every loss is a SIMULATED application-level
loss — not a physical InfiniBand measurement.
"""
import argparse
import itertools
import json
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import CONFIGS, RAW, SDRSIM, ROOT, load_json, machine_info, parse_size, stable_seed  # noqa: E402

SCENARIOS = load_json(CONFIGS / "scenarios.json")
CPU_PROFILES = SCENARIOS.get("_cpu_profiles", {})
_MEASURED = None


def measured_profile() -> dict:
    """Median of 3 codec profiles on THIS machine (4 KiB chunks), as sdrsim flags."""
    global _MEASURED
    if _MEASURED is None:
        rows = []
        for _ in range(3):
            out = subprocess.run([str(SDRSIM), "profile", "--chunk", "4096"], stdout=subprocess.PIPE, universal_newlines=True).stdout
            hdr, val = out.strip().splitlines()[:2]
            rows.append(dict(zip(hdr.split(","), map(float, val.split(",")))))
        med = lambda k: sorted(r[k] for r in rows)[1] * 1e9  # GB/s -> B/s
        _MEASURED = {"--xor-enc": med("xor_enc_GBps"), "--xor-dec": med("xor_dec_GBps"),
                     "--mds-enc": med("mds_enc_GBps"), "--mds-dec": med("mds_dec_GBps"), "--cores": 4}
    return _MEASURED


def cpu_flags(name: str) -> dict:
    if name == "measured":
        return dict(measured_profile())
    prof = CPU_PROFILES.get(name, {})
    return dict(prof) if isinstance(prof, dict) else {}


def trials_for(size, chunk, data, cap, phases):
    """Messages per repetition: more for small messages, fewer for huge ones."""
    if phases:
        return 0  # number of messages is given by the phase schedule
    chunks = max(1, -(-size // chunk))
    n = int(min(300, max(20, 2e6 / (chunks + 100))))
    if data:
        n = min(n, 30)
    if cap:
        n = min(n, cap)
    return n


def expand(cfg: dict, quick: bool):
    """Yield (run_id, args, params) for every grid point x repetition."""
    reps = 1 if quick else int(cfg.get("reps", 5))
    for bi, block in enumerate(cfg["blocks"]):
        grid = block["grid"]
        keys = list(grid.keys())
        for combo in itertools.product(*[grid[k] for k in keys]):
            p = dict(zip(keys, combo))
            if p.get("--burst", 1) not in (1, 1.0) and float(p.get("--loss", 0)) == 0:
                continue  # burst pattern is meaningless without loss
            strat = str(p.pop("--strategy"))
            ablation = None
            if strat.startswith("adaptive/"):
                strat, ablation = strat.split("/", 1)
            base_key = json.dumps({k: p[k] for k in sorted(p)}, sort_keys=True)
            for rep in range(reps):
                seed = stable_seed(cfg["id"], bi, base_key, rep)
                args = ["run"]
                scen = p.get("scenario", "LH")
                for k, v in SCENARIOS[scen].items():
                    if k.startswith("--") and k not in p:
                        # an explicit --rtt-ms in the grid overrides the scenario's --rtt-us and vice versa
                        if k in ("--rtt-us", "--rtt-ms") and ("--rtt-us" in p or "--rtt-ms" in p):
                            continue
                        args += [k, str(v)]
                for k, v in p.items():
                    if k == "scenario":
                        continue
                    if isinstance(v, bool):
                        if v:
                            args.append(k)
                        continue
                    args += [k, str(v)]
                cpu_name = block.get("cpu", cfg.get("cpu", "none"))
                for k, v in cpu_flags(cpu_name).items():
                    if k not in p:              # a grid value (e.g. --cores) overrides the profile
                        args += [k, str(v)]
                args += ["--strategy", strat]
                if ablation:
                    args += ["--ablation", ablation]
                size = parse_size(p.get("--size", "1M"))
                chunk = parse_size(p.get("--chunk", "4K"))
                phases = "--phases" in p
                n = trials_for(size, chunk, bool(p.get("--data")), cfg.get("trials_cap"), phases)
                if quick:
                    n = min(n, 10) if n else 0
                    if phases:
                        # shrink the phase schedule for smoke tests
                        sched = [x.split(":") for x in p["--phases"].split(",")]
                        args[args.index("--phases") + 1] = ",".join(f"{a}:{b}:10" for a, b, _ in sched)
                if n:
                    args += ["--trials", str(n)]
                args += ["--seed", str(seed), "--warmup", "5"]
                label_parts = [f"{k.strip('-')}={v}" for k, v in p.items()] + [f"strategy={strat}"]
                if ablation:
                    label_parts.append(f"ablation={ablation}")
                tag = block.get("tag", f"b{bi}")
                run_id = f"{tag}_" + "_".join(str(stable_seed(*label_parts, rep) % 10 ** 10).split()) + f"_r{rep}"
                params = dict(p, strategy=strat, ablation=ablation or "none", rep=rep, seed=seed, block=tag, trials=n, cpu=cpu_name)
                yield run_id, args, params


def run_one(exp_dir: Path, run_id: str, args: list, params: dict):
    out = exp_dir / f"{run_id}.csv"
    log = exp_dir / f"{run_id}.log"
    label = ";".join(f"{k}={v}" for k, v in params.items() if k not in ("seed",))
    cmd = [str(SDRSIM)] + args + ["--label", label.replace(",", "|"), "--out", str(out)]
    t0 = time.time()
    with open(log, "w") as lf:
        rc = subprocess.run(cmd, stderr=lf, stdout=subprocess.DEVNULL).returncode
    t1 = time.time()
    rel = [c if not c.startswith(str(ROOT)) else c.replace(str(ROOT) + "/", "") for c in cmd]
    return {"run_id": run_id, "command": " ".join(rel), "params": params, "exit_code": rc,
            "start_unix": t0, "end_unix": t1, "elapsed_s": round(t1 - t0, 3)}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("experiments", nargs="+", help="experiment ids (E1..E12, R2) or 'all'")
    ap.add_argument("-j", "--jobs", type=int, default=0, help="parallel runs (default: CPUs-2)")
    ap.add_argument("--quick", action="store_true", help="smoke test: 1 repetition, <=10 messages")
    ap.add_argument("--outdir", default=None, help="override results/raw")
    a = ap.parse_args()

    if not SDRSIM.exists():
        sys.exit("build/sdrsim not found: run `make` (or scripts/build.sh) first")
    ids = a.experiments
    if ids == ["all"]:
        ids = sorted({p.name.split("_")[0] for p in CONFIGS.glob("[ER]*_*.json")},
                     key=lambda s: (s[0], int(s[1:])))
    import os
    jobs = a.jobs or max(1, (os.cpu_count() or 4) - 2)
    raw = Path(a.outdir) if a.outdir else RAW
    for eid in ids:
        cfgp = next(CONFIGS.glob(f"{eid}_*.json"))
        cfg = load_json(cfgp)
        exp_dir = raw / (eid + ("_quick" if a.quick else ""))
        exp_dir.mkdir(parents=True, exist_ok=True)
        for old in exp_dir.glob("*"):
            old.unlink()
        runs = list(expand(cfg, a.quick))
        env = machine_info()
        env.update({"cpu_profile_measured": _MEASURED, "cpu_profile_paper": CPU_PROFILES.get("paper"),
                    "experiment": eid, "config_file": str(cfgp.relative_to(ROOT)), "config": cfg,
                    "runs": len(runs), "jobs": jobs, "quick": a.quick, "started": time.strftime("%Y-%m-%d %H:%M:%S %Z")})
        print(f"[{eid}] {cfg['title']}: {len(runs)} runs on {jobs} workers", flush=True)
        t0 = time.time()
        fails = 0
        with open(exp_dir / "manifest.jsonl", "w") as man, ThreadPoolExecutor(jobs) as ex:
            futs = [ex.submit(run_one, exp_dir, rid, args, params) for rid, args, params in runs]
            for i, f in enumerate(as_completed(futs), 1):
                rec = f.result()
                fails += rec["exit_code"] != 0
                man.write(json.dumps(rec) + "\n")
                if i % max(1, len(runs) // 10) == 0:
                    print(f"  {i}/{len(runs)} done ({time.time() - t0:.0f}s)", flush=True)
        env["finished"] = time.strftime("%Y-%m-%d %H:%M:%S %Z")
        env["wall_seconds"] = round(time.time() - t0, 1)
        env["failed_runs"] = fails
        (exp_dir / "environment.json").write_text(json.dumps(env, indent=2))
        print(f"[{eid}] finished in {time.time() - t0:.0f}s, failed runs: {fails}", flush=True)
        if eid == "E10" and not a.quick:
            prof = exp_dir / "codec_profile.csv"
            with open(prof, "w") as pf:
                first = True
                for ch in cfg.get("profile_chunks", ["4K"]):
                    for rep in range(int(cfg.get("reps", 5))):
                        r = subprocess.run([str(SDRSIM), "profile", "--chunk", str(parse_size(ch))],
                                           stdout=subprocess.PIPE, universal_newlines=True).stdout.strip().splitlines()
                        if first:
                            pf.write(r[0] + ",rep\n"); first = False
                        pf.write(r[1] + f",{rep}\n")
            print(f"[{eid}] codec profile written to {prof.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
