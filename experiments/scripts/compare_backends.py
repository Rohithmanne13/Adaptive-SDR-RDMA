#!/usr/bin/env python3
"""
compare_backends.py — verify that the transcribed artifact model gives the SAME
numbers as the unmodified official artifact code.

    ./scripts/fetch_artifact.sh
    python3 experiments/scripts/reproduce_artifact_model.py r1 --backend official
    python3 experiments/scripts/compare_backends.py

Compares every CSV in results/raw/R1 with results/raw/R1_official (max relative
difference per file; stochastic tail file uses the same numpy seed).
"""
import sys
from pathlib import Path

import numpy as np
import pandas as pd

sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import RAW  # noqa: E402

a, b = RAW / "R1", RAW / "R1_official"
if not b.exists():
    sys.exit("results/raw/R1_official missing: run reproduce_artifact_model.py r1 --backend official first")
worst = 0.0
for f in sorted(a.glob("*.csv")):
    x, y = pd.read_csv(f), pd.read_csv(b / f.name)
    num = x.select_dtypes("number").columns
    d = np.nanmax(np.abs(x[num].values - y[num].values) / np.maximum(np.abs(y[num].values), 1e-300))
    worst = max(worst, d)
    print(f"{f.name:40s} max relative difference = {d:.3e}")
print("IDENTICAL (to floating-point precision)" if worst < 1e-9 else "DIFFERENCES FOUND — inspect the files above")
