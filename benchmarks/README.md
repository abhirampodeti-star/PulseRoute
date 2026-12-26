# Scheduler benchmarks

## Results

Mean percentage of offered utility delivered on time across five paired seeds. Larger values are better. These are discrete-event simulation results with shared pacing, retry and congestion logic and a synthetic workload.

| Link | FIFO | Priority | EDF | Adaptive | WFQ |
|---|---:|---:|---:|---:|---:|
| Ideal | 16.841% | 89.102% | 24.668% | **93.112%** | 88.553% |
| Moderate | 0.868% | 38.055% | 4.320% | **38.636%** | 8.771% |
| Poor | **0.230%** | 0.225% | 0.052% | 0.197% | 0.104% |
| Severe loss | 0.451% | 7.165% | 2.791% | **7.365%** | 3.842% |
| Satellite-like | 0.056% | **0.082%** | 0.000% | 0.069% | 0.048% |
| Dynamic | 9.918% | 50.310% | 16.382% | **51.537%** | 45.597% |

The strongest adaptive result came on the ideal link. Its lead over priority was about four percentage points there. The gap was under one point on moderate and severe-loss links. Five runs per profile do not establish statistical significance. In the severe-loss case, priority actually delivered slightly more useful payload per second.

**A feedback blind spot.** Adaptive recorded zero usable RTT samples across the five poor runs and the five satellite-like runs. Its brake and obstacle ACKs cannot make a round trip before their deadlines. The sender discards expired tracking state, so late ACKs cannot update its RTT estimate. Initial pacing is conservative, and best-effort streams provide no ACKs. Even a high nominal bandwidth can be underused. For future experiments, test independent path probes or retained timing metadata against this baseline.

[Trial data](results/runs.csv) · [Summary](results/summary.csv) · [Host measurements](results/profile.csv)

The [weighted fair queueing runs](results/wfq_runs.csv) and [summary](results/wfq_summary.csv) extend the original four-policy experiment using the same seeds. Stream utility supplies the per-stream service weight. On the dynamic link, WFQ produced a higher mean Jain deadline fairness index than adaptive (0.833 vs 0.733) and lower timely utility (45.60% vs 51.54%). The [WFQ host profile](results/wfq_profile.csv) was collected separately. Compare timing only within equivalent execution environments.

## Reproduce from the repository root

Use Linux, C++20, CMake, Ninja and Python 3.10+ with the standard library. The recorded trials used GCC 14.2, Release mode and Python 3.12.

```bash
cmake -S . -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/release
ctest --test-dir build/release --output-on-failure
python3 benchmarks/run.py --binary build/release/pulse_bench --out build/results
diff benchmarks/results/runs.csv build/results/runs.csv
diff benchmarks/results/summary.csv build/results/summary.csv
python3 benchmarks/run.py --binary build/release/pulse_bench --policies wfq --out build/wfq
diff benchmarks/results/wfq_runs.csv build/wfq/runs.csv
diff benchmarks/results/wfq_summary.csv build/wfq/summary.csv
```

The default matrix runs six profiles × four policies × five seeds (11, 23, 37, 53, 71). Use `--policies fifo priority edf adaptive wfq` to run all five together. Host timings and memory in profile.csv vary. Use a separate output directory for each campaign. The runner replaces the three CSV files there.

After `bash run.sh`, the following shorter examples use the default build directory.

```bash
python3 benchmarks/run.py --scenarios poor dynamic --seeds 11 23 --out build/short
python3 benchmarks/run.py --custom 2000 30000 5000 10000 --seeds 11 --out build/custom
python3 benchmarks/run.py --mode loopback --duration-ms 1000 --seeds 11 --out build/live
```

Custom fields are kilobits/s, one-way delay in microseconds, uniform jitter half-width in microseconds, and loss in parts per million. The example requests 2 Mbps, 30 ± 5 ms and 1% loss. The phases column uses the same units. The driver rejects jitter exceeding the base delay.

## Workload

Each trial generates messages for 5 seconds and observes another second to cover the longest deadline. Every policy starts with an empty 128-entry queue and a fresh congestion controller. Nominal offered payload is about 3.46 Mbps. Camera and log data are independent chunks sized to fit in one datagram. No frame reassembly is assumed.

| Stream | Every (ms) | Payload (B) | Deadline (ms) | Utility | Service |
|---|---:|---:|---:|---:|---|
| Brake | 100 | 128 | 20 | 100 | Reliable |
| Obstacle | 25 | 512 | 50 | 40 | Reliable |
| GPS | 20 | 256 | 100 | 15 | Latest queued value |
| Sensor | 10 | 1024 | 500 | 5 | Best effort |
| Camera chunk | 4 | 1100 | 200 | 3 | Best effort |
| Log chunk | 50 | 1000 | 1000 | 1 | Reliable |

Each seed chooses an initial offset within each stream period. A stable merge assigns message IDs. Every default trial offers 2,350 messages worth 23,100 utility units. A full queue rejects new arrivals unless they replace an older update. All five policies use the library's actual Queue, Window, packet codec, eligibility checks, pacing, AIMD and selective retry logic. Due retries precede eligible new work under every policy. Receiver delivery uses the first copy, and each reliable copy generates an ACK.

## Link model

| Profile | Mbps | One-way delay | Loss per direction |
|---|---:|---:|---:|
| Ideal | 100 | 2 ms | 0% |
| Moderate | 10 | 30 ms | 1% |
| Poor | 2 | 100 ms | 5% |
| Severe | 5 | 50 ms | 15% |
| Satellite | 20 | 300 ms | 2% |
| Dynamic | 100 → 2 → 10 | 2 ± 0.5 → 100 ± 20 → 30 ± 5 ms | 0 → 5 → 1% |

Simulated links serialize datagrams in FIFO order independently in each direction. Serialization includes the PulseRoute header and excludes IP/UDP overhead. Drops still consume serialization time. Propagation jitter can reorder arrivals. The simulated link has no queue limit. Dynamic phases occupy equal thirds of the generation period. Packets retain the settings at send time, and the last phase continues through the drain. Loss and jitter draws are keyed by seed, message ID, attempt and direction. Differing transmission order cannot shift another message's random draws. Simulated time advances to the next arrival, admission, deadline or transmission opportunity.

**Live UDP.** Loopback mode uses two real connected UDP sockets, one process and a monotonic clock. Scheduling noise affects wall-clock trials. It has no injected impairments.

**Optional Linux NetEm lab.** On a dedicated lab host with Python 3.12+, iproute2, veth, netem, CAP_NET_ADMIN and CAP_SYS_ADMIN, run `python3 benchmarks/run.py --mode netem --scenarios ideal --seeds 11 --out build/kernel` with those privileges. Review code before privileged execution. Each trial creates two private network namespaces and connects them with a virtual Ethernet pair. Both egress interfaces get a rate, delay and loss profile. Cleanup removes the temporary namespaces on normal exit or handled errors. The kernel controls impairment randomness. Dynamic changes are simulation-only. A separate [Linux smoke test](../tests/netem.py) exercises the kernel path. The published table contains only simulations.

## CSV definitions

- DSR divides unique on-time deliveries by all generated messages. UDR divides their utility by total offered utility. Superseded, rejected and expired messages remain in the denominators. A first arrival exactly at deadline counts.
- Useful goodput is on-time payload bits divided by the full observation interval, including drain. Retry ratio uses retransmitted forward bytes divided by all forward transmission bytes including PulseRoute headers. ACK bytes are excluded. Simulated drops include both directions.
- Average and nearest-rank P50/P95/P99 latency use generation to first arrival, including late arrivals within the observation period. Empty latency fields mean no deliveries. The summary averages each per-run statistic over defined values. It reports population standard deviation for UDR.
- Queue mean is time-weighted. Peak is measured after admissions. Queue expiry ratio uses all generated messages. ACK expiry counts sender-side deadline closures, which can overlap successful delivery. Jain fairness uses six stream DSRs and returns zero when all are zero.
- Host profile records process CPU time, CPU percentage of one core against real elapsed time, peak resident KiB and mean successful new dispatch time in ns up to the send callback. These include harness overhead and vary with host load. Simulated time never sets the CPU denominator.
