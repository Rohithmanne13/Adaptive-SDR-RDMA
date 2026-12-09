#!/usr/bin/env python3
"""
export_tables.py — collect processed results into results/tables/results_tables.xlsx
(one sheet per experiment + an index sheet).  Only data that exists in
results/processed is exported; missing experiments are listed as PENDING.
"""
from __future__ import annotations

import sys
from pathlib import Path

import pandas as pd

sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import PROCESSED, TABLES  # noqa: E402

ORDER = ["R1_paper_claims_check", "R2_model_validation", "E1_summary", "E2_summary", "E3_summary", "E4_summary",
         "E4_adaptive_vs_fixed", "E5_summary", "E6_summary", "E7_summary", "E8_summary", "E8_adaptive_vs_fixed",
         "E9_summary", "E9_adaptive_vs_fixed", "E10_summary", "E11_summary", "E11_adaptive_vs_fixed",
         "E12_summary", "E13_summary", "E13_adaptive_vs_fixed", "E10_cluster_summary", "S1_ring_allreduce_model", "headline_numbers"]


def main():
    TABLES.mkdir(parents=True, exist_ok=True)
    out = TABLES / "results_tables.xlsx"
    index = []
    with pd.ExcelWriter(out, engine="openpyxl") as xw:
        for name in ORDER:
            f = PROCESSED / f"{name}.csv"
            if not f.exists():
                index.append({"sheet": name[:31], "rows": 0, "status": "PENDING (no processed data)"})
                continue
            d = pd.read_csv(f)
            d.to_excel(xw, sheet_name=name[:31], index=False)
            index.append({"sheet": name[:31], "rows": len(d), "status": "from " + f.name})
        idx = pd.DataFrame(index)
        idx.loc[len(idx)] = {"sheet": "NOTE", "rows": "",
                             "status": "Times are virtual simulator times (ms); losses are simulated; CPU columns in E10 are measured."}
        idx.to_excel(xw, sheet_name="index", index=False)
    print(f"wrote {out} ({sum(1 for i in index if i['rows'])} sheets with data)")


if __name__ == "__main__":
    main()
