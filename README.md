# PulseRoute

[![Linux CI](https://github.com/abhirampodeti-star/PulseRoute/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/abhirampodeti-star/PulseRoute/actions/workflows/ci.yml)
[![Latest release](https://img.shields.io/github/v/release/abhirampodeti-star/PulseRoute?label=release)](https://github.com/abhirampodeti-star/PulseRoute/releases/latest)

**Deadline-aware UDP transport for C++20 on Linux.** PulseRoute schedules messages by their remaining lifetime, size and expected value. It can replace a queued position update, retry an unacknowledged alert while it can still arrive on time, or move traffic to a second path after a failure.

[Client API](docs/CLIENT.md) · [Wire protocol](docs/PROTOCOL.md) · [Architecture](docs/DESIGN.md) · [Benchmarks](benchmarks/README.md) · [Verification](docs/VERIFICATION.md)

## Quick start

On Ubuntu 24.04 or [Windows with WSL 2](docs/SETUP.md), run the following in Bash. The examples use local UDP sockets and need no external service.

```bash
sudo apt update
sudo apt install -y git build-essential cmake ninja-build python3
git clone https://github.com/abhirampodeti-star/PulseRoute.git
cd PulseRoute
python3 scripts/demo.py
```

The demo builds the C++ targets, sends three messages, drops an acknowledgment and verifies that the receiver delivers the retried message once. It then replays 60 simulation trials against the checked-in results. See [expected output and interpretation](docs/DEMO.md).

## Use the library

Build the [complete client example](examples/session.cpp) and run it locally.

```bash
cmake -S . -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/release --target session_example
./build/release/session_example
```

The example sends a 4,096-byte message across four datagrams. After the session opens, the application submits the payload and delivery requirements in one call.

```cpp
using namespace std::chrono_literals;

auto status = client.send(payload, {
    .stream = 7,
    .priority = 20,
    .lifetime = 2s,
    .reliable = true,
});
```

The return value reports queue admission. The application drives both peers with `poll()` and checks the receiver for complete messages. See the [client guide](docs/CLIENT.md) for backpressure, retries and shutdown.

Other CMake projects can link `PulseRoute::pulseroute` through `add_subdirectory` or an installed package. The library has no Python dependency.

## Transport capabilities

| Component | Behavior |
|---|---|
| Scheduling | FIFO, strict priority, earliest deadline first, weighted fair queueing and adaptive utility per byte |
| Reliability | Per-packet ACKs, bounded retries, duplicate suppression and optional arrival-time checks |
| Flow control | Bounded queues, per-stream replacement, byte-based AIMD and packet pacing |
| Telemetry | Smoothed RTT, RTT jitter, queue delay, timeout ratio and acknowledged delivery rate |
| Multipath | Independent path probes, failover and selective replication through the [two-path API](benchmarks/MULTIPATH.md) |

The session API targets trusted loopback applications. The multipath driver supports simulated links, connected UDP sockets and Linux network namespaces. The protocol provides no peer authentication, encryption, persistent duplicate history or hard real-time guarantee.

## Benchmark results

The benchmark suite covers **150 scheduling trials and 80 multipath trials**. Each scenario uses five paired seeds. Timely utility measures the share of offered message value that reaches the receiver by deadline.

| Simulated scenario | Observation |
|---|---|
| Changing bandwidth, delay and loss | Adaptive delivered 51.54% of utility on time, versus 50.31% for priority, 45.60% for weighted fair queueing and 9.92% for FIFO. |
| Temporary outage on path A | Adaptive routing met 86% of brake deadlines. Path B alone met 76.8% and path A alone met 56%. |
| Lossy links with critical copies | On-time alerts rose from 212 to 243 of 250. Forward traffic increased by 84.8%. |

Adaptive scheduling led on mean timely utility in four of six profiles. FIFO led on the poor link and priority on the satellite-like link. These are synthetic measurements. The [scheduling study](benchmarks/README.md) and [multipath study](benchmarks/MULTIPATH.md) describe the workloads, controls and limitations.

## Benchmark explorer

![PulseRoute comparing five scheduling policies on a dynamic link](dashboard/preview.png)

The dashboard reads the [recorded trials](benchmarks/results) directly. Filter by scenario, policy and seed, compare latency and deadlines, or export the selected trials as CSV. The optional live check requires a built `pulse_bench` executable.

```bash
sudo apt install -y python3-venv
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r Requirements.txt
python -m streamlit run dashboard/app.py
```

Open [localhost:8501](http://localhost:8501). The live check runs on the machine hosting Streamlit.

## Verification

```bash
# With the dashboard environment activated
bash scripts/verify.sh release
bash scripts/verify.sh sanitizers
```

The release checks build an external CMake consumer, test transport and dashboard behavior, and compare deterministic replay outputs byte for byte. The sanitizer build repeats the transport suite with AddressSanitizer and UndefinedBehaviorSanitizer.

[Build and test guide](docs/VERIFICATION.md) · [CLI reference](docs/TRANSPORT.md) · [Original v1.0 study, PDF](docs/PulseRoute-v1.0-Report.pdf) · [Releases](https://github.com/abhirampodeti-star/PulseRoute/releases)
