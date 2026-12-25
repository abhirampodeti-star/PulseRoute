# PulseRoute v1.0 | Deadline-aware UDP transport

[![PulseRoute CI](https://github.com/abhirampodeti-star/PulseRoute/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/abhirampodeti-star/PulseRoute/actions/workflows/ci.yml)

PulseRoute is a C++20 networking library and experiment suite for Linux. It schedules messages by urgency, size and estimated delivery probability. A sender can replace stale updates, retry reliable packets before their deadlines and switch between two paths when a link fails.

[System design and algorithms](docs/DESIGN.md) · [Wire protocol](docs/PROTOCOL.md) · [Transport demos](docs/TRANSPORT.md) · [Verification and delivery](docs/VERIFICATION.md)

[Technical report (PDF)](docs/PulseRoute-v1.0-Report.pdf) · [Five-minute demo](docs/DEMO.md) · [Release downloads](https://github.com/abhirampodeti-star/PulseRoute/releases/tag/v1.0)

## Quick start

On Ubuntu 24.04 or WSL 2, install a C++20 compiler, CMake 3.20+, Ninja and Python 3.12. See [Windows and Ubuntu setup](Requirements.txt) for a fresh machine. From the repository root, run the following command.

```bash
python3 scripts/demo.py
```

The demo builds the transport, shows how it recovers from a lost acknowledgment and reproduces 60 simulation trials. It starts a receiver on an available loopback port and checks three deliveries in order — brake, gps-new and diagnostics. The old GPS update is replaced before transmission. Only the Python standard library is required for this demo.

## Experiment results

The benchmark uses matched workloads and five random seeds per scenario. Each simulation generates traffic for five seconds, then allows one second for delivery. The figures below describe these simulations. There are no hard real-time guarantees.

| Experiment | Comparison | Result |
|---|---|---|
| [Dynamic network](benchmarks/README.md) | Adaptive vs FIFO | 51.54% vs 9.92% of offered utility delivered on time |
| [Path A outage](benchmarks/MULTIPATH.md) | Adaptive vs A only | 86% vs 56% of brake alerts on time |
| [Lossy alerts](benchmarks/MULTIPATH.md) | Critical copies vs adaptive alone | 243 vs 212 of 250 alerts on time, at 14,046 vs 7,601 mean forward bytes per trial |

Adaptive scheduling led on mean delivered utility in four of six scenarios. FIFO led on the poor link and priority led on the satellite-like link. See the [scheduling trials](benchmarks/results/runs.csv) and [multipath trials](benchmarks/results/path_runs.csv) for individual observations.

For all 52 transport tests and the original comparison demo, run `bash run.sh`. Then run `python3 benchmarks/run.py` and `python3 benchmarks/paths.py` to regenerate the two experiments under `build/`. For real UDP socket pairs on one host, try `python3 benchmarks/paths.py --mode loopback --duration-ms 500 --seeds 11`.

## Automated verification and delivery

[GitHub Actions](.github/workflows/ci.yml) checks the Release build, eight dashboard tests and deterministic replay of all 200 trials. A second build runs the transport suite under address and undefined-behavior sanitizers. Successful pushes to main provide a [Linux CLI archive](docs/CLI.md) and checksum in the Actions run. The [verification guide](docs/VERIFICATION.md) explains how to reproduce the checks locally.

## Benchmark explorer

Explore 200 recorded simulations in a Streamlit and Plotly dashboard. The dashboard reads the CSVs in [benchmarks/results](benchmarks/results) and runs independently of the C++ build.

![PulseRoute dashboard comparing adaptive scheduling with FIFO on a dynamic network](dashboard/preview.png)

Run these commands from the repository root in Ubuntu 24.04 under WSL 2. The [setup guide](Requirements.txt) covers Python 3.12 and the other development tools.

```bash
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r Requirements.txt
python -m streamlit run dashboard/app.py
```

Open [localhost:8501](http://localhost:8501) in Windows. Stop the server with Ctrl+C. Run `python tests/dashboard_checks.py -v` in the activated environment to check the data, charts and controls.

- **Scheduling** compares 120 trials across six network scenarios. Inspect deadline success by stream, latency percentiles, simulated drops, retransmission cost and host measurements.
- **Multipath** compares 80 trials across four scenarios. Select **Path A outage** to inspect failures and recoveries, or **Lossy alerts** to compare the benefit of critical copies with their traffic cost.
- Choose a scenario, strategy, baseline and seed. **All seeds** averages five runs. Each latency percentile is averaged across runs. Cards show the selected strategy and its difference from the baseline. Charts include all four strategies.
- **Export CSV** saves the selected strategy’s rows. Expand **Trial data** to download the same scenario and seed selection across all strategies. The two experiments use different workloads, so compare results within each view.

### Optional live UDP check

After building the transport, open **Scheduling → Live UDP check** and select **Run UDP check**. A separate table updates after each scheduler finishes. Download the four measured rows directly from the panel. This runs on the machine hosting Streamlit using local UDP sockets, seed 11, 500 ms of traffic and one second of drain per policy. No external network or special privileges are required. Host load can change these results. The experiment leaves the published CSVs untouched.
