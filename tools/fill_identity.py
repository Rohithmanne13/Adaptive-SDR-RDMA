#!/usr/bin/env python3
"""
fill_identity.py — replace the identity placeholders in every source document,
then rebuild the deliverables.

    python3 tools/fill_identity.py --name "Full Name" --id "STUDENTID" [--given "Given"] [--family "Family"] [--prof "Prof. Full Name"]
    python3 tools/build_deliverables.py

Only the placeholders [YOUR FULL NAME], [YOUR STUDENT ID], [YOUR GIVEN NAME],
[YOUR FAMILY NAME] and (optionally) "Prof. Karthik `[confirm full name]`" are
replaced.  Run with --dry-run first to see which files change.
"""
import argparse
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SKIP = {"build", "build-asan", "third_party", "deliverables", "results"}

ap = argparse.ArgumentParser()
ap.add_argument("--name", required=True)
ap.add_argument("--id", required=True)
ap.add_argument("--given")
ap.add_argument("--family")
ap.add_argument("--prof")
ap.add_argument("--dry-run", action="store_true")
a = ap.parse_args()
rep = {"[YOUR FULL NAME]": a.name, "[YOUR STUDENT ID]": a.id}
if a.given:
    rep["[YOUR GIVEN NAME]"] = a.given
if a.family:
    rep["[YOUR FAMILY NAME]"] = a.family
if a.prof:
    rep["Prof. Karthik `[confirm full name]`"] = a.prof
    rep["Prof. Karthik `[confirm full name and e-mail address]`"] = a.prof
for p in ROOT.rglob("*"):
    rel = p.relative_to(ROOT)
    if p.is_dir() or rel.parts[0] in SKIP or p.suffix not in (".md", ".py", ".cff", ".csv", "") or p.name == "fill_identity.py":
        continue
    try:
        s = p.read_text()
    except UnicodeDecodeError:
        continue
    t = s
    for k, v in rep.items():
        t = t.replace(k, v)
    if t != s:
        print("update:", rel)
        if not a.dry_run:
            p.write_text(t)
print("now run: python3 tools/build_deliverables.py")
