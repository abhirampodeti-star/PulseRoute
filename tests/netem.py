"""Smoke-test the two benchmark drivers on a disposable Linux NetEm host."""
import csv
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def trial(folder, *, multipath=False, blackout=False):
    binary = "pulse_paths" if multipath else "pulse_bench"
    driver = "paths.py" if multipath else "run.py"
    args = [sys.executable, ROOT / "benchmarks" / driver,
            "--binary", ROOT / "build/release" / binary,
            "--out", folder, "--mode", "netem", "--seeds", "11", "--duration-ms", "500"]
    if multipath:
        args += ["--scenarios", "asymmetric"]
    else:
        loss = "1000000" if blackout else "0"
        args += ["--custom", "10000", "5000", "0", loss, "--policies", "adaptive"]
    subprocess.run(args, check=True, timeout=60)
    with (folder / ("path_runs.csv" if multipath else "runs.csv")).open() as stream:
        rows = list(csv.DictReader(stream))
    if len(rows) != (4 if multipath else 1):
        raise AssertionError("unexpected number of NetEm trials")
    for row in rows:
        if row["mode"] != "netem" or (int(row["delivered"]) == 0) != blackout:
            raise AssertionError(row)
        if multipath and row["routing"] == "adaptive":
            if min(int(row[key]) for key in ("a_samples", "b_samples")) < 1:
                raise AssertionError(row)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        trial(Path(tmp))
        trial(Path(tmp), blackout=True)
        trial(Path(tmp), multipath=True)
    print("NetEm delivery, total loss and dual-path feedback passed.")
