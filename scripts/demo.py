"""Demonstrate delivery, ACK loss and three reproducible comparisons on Linux."""
import csv
from pathlib import Path
import statistics
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build" / "release"
BENCH = ROOT / "benchmarks"


def run(*args, quiet=False):
    subprocess.run(args, cwd=ROOT, check=True, stdout=subprocess.DEVNULL if quiet else None)


def rows(directory, name, scenarios):
    def read(folder):
        with (folder / name).open(newline="") as stream:
            return [r for r in csv.DictReader(stream) if r["scenario"] in scenarios]

    actual = read(directory)
    if not actual or actual != read(BENCH / "results"):
        raise RuntimeError(f"{name} differs from the published simulations")
    return actual


def simulate(directory):
    run(sys.executable, BENCH / "run.py", "--binary", BUILD / "pulse_bench",
        "--scenarios", "dynamic", "--out", directory, quiet=True)
    run(sys.executable, BENCH / "paths.py", "--binary", BUILD / "pulse_paths",
        "--scenarios", "outage", "alerts", "--out", directory, quiet=True)
    runs = rows(directory, "runs.csv", {"dynamic"})
    paths = rows(directory, "path_runs.csv", {"outage", "alerts"})

    print("Dynamic link | mean share of utility delivered on time")
    for policy in ("fifo", "priority", "edf", "adaptive"):
        mean = statistics.mean(float(r["udr"]) for r in runs if r["policy"] == policy)
        print(f"  {policy:10} {mean:7.2%}")
    print("Path A outage | brake alerts delivered within 20 ms")
    for mode in ("a_only", "b_only", "adaptive"):
        group = [r for r in paths if r["scenario"] == "outage" and r["routing"] == mode]
        print(f"  {mode:10} {statistics.mean(float(r['brake_dsr']) for r in group):7.2%}")
    print("Lossy alerts | on-time alerts and total forward bytes across five runs")
    for mode in ("adaptive", "redundant"):
        group = [r for r in paths if r["scenario"] == "alerts" and r["routing"] == mode]
        timely = sum(int(r["on_time"]) for r in group)
        offered = sum(int(r["generated"]) for r in group)
        traffic = sum(int(r["forward_bytes"]) for r in group)
        print(f"  {mode:10} {timely}/{offered}   {traffic:,} bytes")
    print(f"Verified {len(runs) + len(paths)} simulation rows against benchmarks/results.")


def main():
    print("Building the C++20 release targets...", flush=True)
    run("cmake", "-S", ROOT, "-B", BUILD, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release", "-DPULSEROUTE_BUILD_TOOLS=ON",
        f"-DPython3_EXECUTABLE={sys.executable}")
    run("cmake", "--build", BUILD, "--parallel", "2", "--target", "sender", "receiver",
        "pulse_bench", "pulse_paths")
    print("\n1 / Local UDP | send three messages", flush=True)
    run(sys.executable, ROOT / "tests/processes.py", BUILD, "processes")
    print("\n2 / Local UDP | drop the first ACK for diagnostics", flush=True)
    run(sys.executable, ROOT / "tests/loss.py", BUILD, "loss_ack")
    print("\n3 / Simulations | replay three scenarios", flush=True)
    with tempfile.TemporaryDirectory() as directory:
        simulate(Path(directory))


if __name__ == "__main__":
    main()
