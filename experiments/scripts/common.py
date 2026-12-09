"""
common.py — shared helpers for experiment orchestration, analysis and plotting.

Paths are resolved relative to the project root, so scripts can be run from
anywhere:  python3 experiments/scripts/<script>.py ...
"""
import hashlib
import json
import os
import platform
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CONFIGS = ROOT / "experiments" / "configs"
RAW = ROOT / "results" / "raw"
PROCESSED = ROOT / "results" / "processed"
TABLES = ROOT / "results" / "tables"
FIGURES = ROOT / "results" / "figures"
ENV = ROOT / "results" / "env"
SDRSIM = ROOT / "build" / "sdrsim"

SIZE_SUFFIX = {"K": 1024, "M": 1024 ** 2, "G": 1024 ** 3}


def parse_size(s) -> int:
    """'4K' -> 4096, '128M' -> 134217728, 4096 -> 4096."""
    if isinstance(s, (int, float)):
        return int(s)
    s = str(s).strip()
    if s[-1].upper() in SIZE_SUFFIX:
        return int(float(s[:-1]) * SIZE_SUFFIX[s[-1].upper()])
    return int(float(s))


def human_size(n: int) -> str:
    for unit, f in (("GiB", 1024 ** 3), ("MiB", 1024 ** 2), ("KiB", 1024)):
        if n >= f and n % f == 0:
            return f"{n // f} {unit}"
    return f"{n} B"


def stable_seed(*parts) -> int:
    """Deterministic 63-bit seed from arbitrary parts (independent of Python's hash randomization)."""
    h = hashlib.sha256("|".join(map(str, parts)).encode()).digest()
    return int.from_bytes(h[:8], "little") & ((1 << 63) - 1)


def file_sha256(p: Path) -> str:
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def machine_info() -> dict:
    """Facts about the machine that executes the experiments (for provenance)."""
    info = {"hostname": platform.node(), "platform": platform.platform(), "python": platform.python_version()}
    try:
        cpu = [l for l in open("/proc/cpuinfo") if l.startswith("model name")]
        info["cpu_model"] = cpu[0].split(":", 1)[1].strip() if cpu else "unknown"
        info["logical_cpus"] = os.cpu_count()
    except OSError:
        pass
    try:
        info["gcc"] = subprocess.run(["gcc", "--version"], stdout=subprocess.PIPE, stderr=subprocess.PIPE, universal_newlines=True).stdout.splitlines()[0]
    except Exception:  # noqa: BLE001
        info["gcc"] = "unknown"
    if SDRSIM.exists():
        info["sdrsim_sha256"] = file_sha256(SDRSIM)
    return info


def load_json(p: Path):
    with open(p) as f:
        return json.load(f)
