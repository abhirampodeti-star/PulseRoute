# Two-path transport and experiments

[Trial data](results/path_runs.csv) · [Summary](results/path_summary.csv) · [C++ interface](../include/pulseroute/multipath.hpp)

## Findings

Mean percentage of offered utility delivered by deadline over five paired simulations. The two single-path controls use the same probe, queue, retry and deadline logic as the dual-path runs.

| Workload | A only | B only | Adaptive | Adaptive with critical copies |
|---|---:|---:|---:|---:|
| Asymmetric links | 61.85% | 25.46% | 66.06% | 66.06% |
| A offline in middle third | 45.88% | 71.36% | 76.04% | 76.04% |
| Lossy links, alerts only | 78.00% | 86.80% | 84.80% | 97.20% |
| Long RTT on A | 0.75% | 25.46% | 26.13% | 26.13% |

- In the outage scenario, adaptive routing detected one failure and one recovery on A in every trial. It delivered 86% of brake alerts on time compared with 56% on A alone.
- In the alerts-only runs, the receiver got 243 of 250 alerts by deadline with copies and 212 without. Mean forward traffic grew from 7,601 to 14,046 bytes per run, including probes. The two-path modes used independent simulated links. Correlated outages could reduce the benefit.
- On asymmetric links, adaptive scheduling raised total utility while the brake deadline hit rate fell to 44% from 66% on A alone. The slower path already has twice the brake deadline in propagation delay. A short lookahead cannot guarantee credit or reserve future capacity on the faster path.
- The copy policy sent no replicas in the three mixed workloads. Its second path was busy or the estimated delivery time exceeded the deadline. The long-RTT scenario obtained RTT samples from independent probes, though neither path could deliver a brake alert in 20 ms.
- These are descriptive results from the synthetic workload. The dual-path cases also have additional capacity. The trials do not isolate a pure algorithmic speedup.

## Reproduction

Build from the project root. The only Python dependencies are in the standard library.

```bash
cmake -S . -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/release
ctest --test-dir build/release -R 'path' --output-on-failure
python3 benchmarks/paths.py --binary build/release/pulse_paths --out build/paths
diff benchmarks/results/path_runs.csv build/paths/path_runs.csv
diff benchmarks/results/path_summary.csv build/paths/path_summary.csv
```

Each row uses 5 seconds of traffic followed by 1 second of drain. Seeds 11, 23, 37, 53 and 71 are shared across four modes and four scenarios. The [v0.6 workload and link model](README.md) apply, with separate serialization clocks and random draws per path. Each path gets the same draw for a given seed, ID, local attempt number and direction across modes. The alerts-only workload filters the generated trace to 50 brake alerts per trial. The other workloads offer 2,350 messages each.

| Scenario | A | B |
|---|---|---|
| Asymmetric | 5 Mbps, 10 ms, 5% loss | 50 Mbps, 40 ms, 0.5% |
| Outage | 5 Mbps, 5 ± 0.5 ms, 0% → 100% → 0% | 10 Mbps, 8 ± 1 ms, 0% |
| Alerts | 5 Mbps, 5 ± 0.5 ms, 15% | 10 Mbps, 8 ± 1 ms, 10% |
| Long RTT | 20 Mbps, 300 ms, 2% | 50 Mbps, 40 ms, 0.5% |

Delays are one-way. Loss applies to data and ACKs independently. Forward bytes include PulseRoute headers, retransmissions, critical copies and probes. Per-path transmissions exclude probes. The timeout ratio measures missing ACK feedback. It cannot distinguish data loss from late or lost feedback. A missed probe can also arise from delay or loss on a working path.

## Live transport

```bash
python3 benchmarks/paths.py --binary build/release/pulse_paths --mode loopback --duration-ms 500 --seeds 11 --out build/live
ctest --test-dir build/release -R paths_live -V
```

The runner passes two connected UDP socket pairs to the C++ process. The live integration test uses two UDP forwarders and drops both directions on A from 0.6 to 1.9 seconds. It checks failure, recovery, duplicate suppression and continued delivery. Host timing affects live measurements.

Optional Linux lab mode uses `--mode netem --scenarios asymmetric --seeds 11` with the same binary. Each path uses its own pair of isolated network namespaces, virtual Ethernet pair and traffic-control configuration. See [lab prerequisites](README.md). This host lacks the Linux administration capabilities for that mode. The scheduled outage profile is simulation-only.

## Application integration

The original single-path sender and receiver remain compatible. The multipath driver is [pulse_paths](paths.cpp). Both ends share one session per run. Use one Multipath object and one PathReceiver per peer.

1. Submit unique application IDs below 2³¹. Only the low 31 bits are available because probes use the high bit. The 128-entry queue retains v0.5 backpressure and pending GPS replacement.
2. Call poll with monotonic time and send the returned packets on their indicated sockets immediately. Each path has its own congestion window, pacing timer, RTT samples and timeout estimator. The driver treats socket errors as fatal. Failure detection covers missing feedback.
3. At the receiver, pass packets from both sockets to the same PathReceiver. Deliver only when the result requests it. Return each ACK on the incoming path. Retain the receiver for the session, then discard it. Its duplicate set grows with unique delivered IDs.
4. Feed ACKs to acknowledge with the incoming path index. Wait until the next socket event, application submission or wake time. A valid ACK ends logical retries. Each remaining copy keeps its own flight charge until that path confirms, expires or times out.

Every enabled path attempts a 13-byte probe every 250 ms when credit permits, with one probe outstanding. The initial timeout is 800 ms. After a sample, the timeout is twice the path RTO clamped to 150–2,000 ms. Two consecutive probe timeouts suspend application sends. The next successful probe restores the path. Probes update RTT independently of short application deadlines and do not increase the window on success.

For each ready path the queue proposes an eligible message. The sender weighs utility per byte, remaining time, serialization, half the smoothed RTT, timeout history and window occupancy. It may defer an infeasible choice if the alternate path can finish pacing and still make the deadline. Reliable retries take precedence, with a penalty on the previous path and a maximum of three logical retries. Only the redundant mode may immediately copy a reliable message with priority at least 80 and payload up to 256 bytes. The second path must have pacing and congestion credit and a feasible arrival estimate.
