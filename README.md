# PulseRoute v0.8 | Deadline-aware UDP transport

PulseRoute sends time-sensitive messages over UDP. It compares scheduling policies, retries messages within their deadlines and switches between network paths when a link fails.

## Milestone 8 | Benchmark explorer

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

## Build and test the transport

From the repository root in WSL Ubuntu, run `bash run.sh`. Requires a C++20 compiler, CMake 3.20+, Ninja and Python 3 (standard library only for the integration tests). The script builds, runs 50 tests, prints the original comparison and starts a receiver and sender on a dynamically allocated port. It checks the packets actually received.

## Milestone 7 | Two-path transport

[Multipath guide](benchmarks/MULTIPATH.md) · [80 paired trials](benchmarks/results/path_runs.csv) · [Routing comparison](benchmarks/results/path_summary.csv)

After building, run `python3 benchmarks/paths.py` for deterministic trials or `python3 benchmarks/paths.py --mode loopback --duration-ms 500 --seeds 11` for two real UDP socket pairs. The new driver uses independent path probes, congestion windows and retry timers. Both paths share duplicate suppression. The existing single-path commands below still work.

## Milestone 6 | Benchmark results

[Experiment guide and results](benchmarks/README.md) · [120 simulation trials](benchmarks/results/runs.csv) · [Policy comparison](benchmarks/results/summary.csv)

After building, run `python3 benchmarks/run.py` to produce CSVs under `build/results`. The benchmark compares FIFO, strict priority, earliest deadline first and adaptive scheduling with matched traffic and random seeds. Adaptive led on mean delivered utility in four profiles. FIFO led on the poor link and priority led on the satellite-like link. All four struggled in both high-delay cases.

## Live demo in two terminals

1. In the first terminal run `./build/receiver 9000`. Wait for READY.
2. Within 60 seconds, in the second terminal run `./build/sender 9000 100`.
3. Expect brake (4), gps-new (3), diagnostics (1). The old GPS update was replaced before sending. Both processes exit automatically.

Both commands run inside the same WSL distribution from the project folder. If port 9000 is occupied, use another unused port in both terminals.

- `receiver [port [count [timeout_ms [linger_ms]]]]` defaults to 9000, 3 valid packets and 60000 ms to reach the requested count. Port 0 selects a free port. Invalid packets are counted and skipped. Timeout exits with code 2. Socket and argument failures exit with code 1.
- `sender [port [interval_ms [max_retries [initial_rto_ms [bulk_count]]]]]` defaults to 9000 and 100 ms. Omit bulk_count for the three-message demo. Set it to 1–10000 for a stream of full-sized reliable packets. The first packet goes immediately. The configured interval (1–1000 ms) sets the minimum gap between new packets. Congestion control can defer them longer. TX reports local sends. Exit 2 indicates missing confirmations or incomplete sends.
- Loopback only (127.0.0.1). No root or external network access required. UDP does not guarantee delivery or order. The demo expects normal local delivery.

## Milestone 5 | Congestion control

Run `python3 tests/flow.py build` after building. A local UDP peer withholds ACKs for the first four full datagrams, checks that no fifth datagram arrives for another 100 ms, then returns credit. The sender must deliver 24 packets without retries, grow the window to 9600 bytes and finish with zero bytes outstanding. The producer queue holds only 16 messages. For a manual run use `./build/receiver 9000 24` followed by `./build/sender 9000 1 2 2000 24` in a second terminal.

The final FLOW line reports the window, current and peak outstanding bytes, loss epochs (reductions), episodes with no eligible queue entry (stalls), estimated ACK delivery rate and pacing rate. Byte counts include the 12-byte application header and exclude UDP/IP headers.

- **AIMD.** Start with 4800 bytes. Each window of acknowledged bytes adds 1200 up to 307200. The first timeout halves the window down to a 1200-byte minimum. Attempts already in flight share one reduction. If outstanding bytes exceed the reduced window, sends wait until there is room again. Expiry alone releases bytes without a loss signal.
- **Pacing.** Every attempt consumes byte credit and advances the next send time by its serialization interval. The initial estimate uses 100 ms RTT. Subsequent pacing uses the window divided by smoothed RTT (minimum 1 ms), capped by a probe rate of 1.25 times the measured rate with a floor of one full packet per RTT. Actual sends also depend on the millisecond event timer and application interval. Best-effort traffic reserves credit for one estimated RTT and cannot grow the window.
- **Rate measurement.** Each clean ACK samples bytes acknowledged during that packet’s flight divided by elapsed time. New samples carry 1/8 weight. ACK batching and application demand can bias this estimate. It measures recent delivery, not physical link capacity.
- **Scheduling.** Due retries that fit go first in deadline order. New messages must fit the remaining credit regardless of priority. The adaptive score combines priority per byte, urgency and estimated success. Delivery time uses serialization plus half SRTT. The timeout ratio models failure, squared when there is time and permission for a second attempt. These are heuristics. The original single-process comparison below remains a fixed-rate baseline.
- **Backpressure.** Queue::try_push returns accepted, replaced, full or invalid. Callers retain their message when full and can resume after space opens. The sender pauses bulk production at capacity and shares one epoll loop for feedback, expiry and pacing.

## Milestone 4 | Monitoring

The sender prints a final NET line for its peer. Each first-attempt ACK before the message deadline contributes one monotonic round-trip time sample. Retransmitted packets still count toward delivery confirmation but give ambiguous timing (Karn’s algorithm). With zero samples, RTT fields are omitted.

- The first sample initializes SRTT to the measured RTT and RTTVAR to half that value. Later samples update RTTVAR with 1/4 of the absolute error against the previous SRTT and SRTT with 1/8 of the new measurement.
- The next new reliable message uses SRTT + max(1 ms, 4 × RTTVAR), rounded up to milliseconds and bounded to 50–5000 ms for this lab. Existing timers retain their original schedule. Each retry doubles its own wait up to 5000 ms. Deadlines still take precedence.
- The reported rto_ms is the base timeout for new messages. timeout_ratio is timeouts / (timeouts + confirmed ACKs), or zero before any outcomes. It estimates missing feedback per resolved reliable attempt. Lost data, delayed ACKs and lost ACKs can all cause timeouts. GPS and attempts terminated by expiry are excluded. A lost GPS message cannot be detected by this sender.

Run `ctest --test-dir build -R 'rtt|bounds|karn|backoff|independent|censored'` for deterministic timing tests. The UDP relay cases also check sample counts and timeout ratios.

## Milestone 3 | Selective reliability

Brake and diagnostic packets request ACKs. GPS is best effort. A successful default run reports `acked=2 retries=0 exhausted=0`. Each reliable ID has its own timer. The sender starts with a 200 ms timeout and up to three retries after the initial send. It waits for the final ACK until timeout or deadline, whichever comes first. The 256-entry window accepts ACKs from the configured loopback peer only. IDs must be unique during a session.

The receiver counts each reliable (source port, ID) once and acknowledges repeats. After reaching the target it allows 1600 ms for repeated ACKs. Choose linger_ms to cover the sum of retry intervals plus scheduling margin. Three retries starting at 200 ms take 200 + 400 + 800 = 1400 ms. Longer initial or learned timeouts may require increasing linger_ms. The cache lasts only for that process. A missing ACK leaves delivery uncertain. No persistent deduplication, authentication or remote networking is provided.

Reproduce a lost final ACK after building with `python3 tests/loss.py build loss_ack`. Expect one retry, one suppressed duplicate and three unique deliveries. Other relay cases are `loss_data`, `loss_gps` and `retry_limit`. They use local UDP sockets without root privileges.

## Implementation record

The receiver monitors a nonblocking socket and a monotonic one-shot timer with level-triggered epoll. It drains up to 32 packets per wakeup to keep timeouts responsive. The sender reuses the same reactor with timerfd for pacing. RAII closes descriptors on exit. The original synchronous demo retains its poll-based compatibility API. The updated receiver still accepts v0.1 best-effort data. Use matching v0.5 binaries for reliable traffic.

## Milestone 1 comparison demo

Run `bash run.sh` in Ubuntu with g++, CMake and Ninja installed. No root access needed. To save a new CSV after building, use `./build/demo > run.csv`.

## Demo

Two sockets in one process exchange real IPv4 UDP datagrams over loopback. The sender sleeps to approximate serialization at 80 kbps including the PulseRoute header. This is an illustrative workload, with no network impairment or measured bandwidth feedback. OS scheduling can change results.

|ID|Message|Deadline (ms)|Utility|
|--|--|--:|--:|
|1|Log|1000|2|
|2|Old position|300|3|
|3|Updated position|300|3|
|4|Brake alert|50|10|
|5|Sensor batch|35|5|

Each policy receives the same batch. Message 3 replaces 2 before transmission. Message 5 needs 81.2 ms, longer than its deadline. EDF selects it first. The adaptive policy prefers packets estimated to fit, then maximizes priority times (1 + serialization time / remaining lifetime) divided by wire bytes. If none fit it tries the shortest. This is a heuristic. The sender never interrupts a transmission.

Received IDs include late arrivals. Expired counts packets removed before sending. On-time utility sums the weights of packets received by deadline. The included sample is a single Linux run. Priority and adaptive tied on utility. This experiment cannot establish general superiority.

## Interface and decisions

See include/pulseroute/pulse.hpp. One thread owns the endpoints and bounded queue. The vector keeps arrival order for ties. Selection and expiry are linear in queue length. The caller supplies unique IDs and globally scoped replacement keys. Deadlines use the local monotonic clock and stay on the sender. Malformed packets raise std::invalid_argument.

The v1 datagram has ASCII PRTE at offset 0, version 1 at 4, kind at 5 (0 best effort, 1 ACK, 2 reliable), a big-endian uint32 message ID at 6 and big-endian uint16 payload length at 10. Data payload is 1 to 1188 bytes. ACKs use the original ID and zero payload. No fragmentation.

