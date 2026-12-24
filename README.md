# PulseRoute v0.3 | Deadline-aware selective reliability

From the extracted directory in WSL Ubuntu, run `bash run.sh`. Requires a C++20 compiler, CMake 3.20+, Ninja and Python 3 (standard library only for the integration tests). The script builds, runs 21 tests, prints the original comparison and starts a receiver and sender on a dynamically allocated port. It checks the packets actually received.

## Live demo in two terminals

1. In the first terminal run `./build/receiver 9000`. Wait for READY.
2. Within 60 seconds, in the second terminal run `./build/sender 9000 100`.
3. Expect brake (4), gps-new (3), diagnostics (1). The old GPS update was replaced before sending. Both processes exit automatically.

Both commands run inside the same WSL distribution from the project folder. If port 9000 is occupied, use another unused port in both terminals.

- `receiver [port [count [timeout_ms [linger_ms]]]]` defaults to 9000, 3 valid packets and 60000 ms to reach the requested count. Port 0 selects a free port. Invalid packets are counted and skipped. Timeout exits with code 2. Socket and argument failures exit with code 1.
- `sender [port [interval_ms [max_retries [rto_ms]]]]` defaults to 9000 and 100 ms. A fixed demonstration batch uses the v0.1 adaptive queue with an 80 kbps estimate. The first packet goes immediately. Subsequent sends wait 1–1000 ms as configured. TX reports local sends. Exit 2 indicates missing confirmations or incomplete sends.
- Loopback only (127.0.0.1). No root or external network access required. UDP does not guarantee delivery or order. The demo expects normal local delivery.

## Milestone 3 | Selective reliability

Brake and diagnostic packets request ACKs. GPS is best effort. A successful default run reports `acked=2 retries=0 exhausted=0`. Each reliable ID has its own timer. The sender uses a fixed 200 ms timeout and up to three retries after the initial send. It waits for the final ACK until timeout or deadline, whichever comes first. The 256-entry window accepts ACKs from the configured loopback peer only. IDs must be unique during a session.

The receiver counts each reliable (source port, ID) once and acknowledges repeats. After reaching the target it allows 800 ms for repeated ACKs. When tuning timers, allow at least max_retries times rto_ms plus scheduling margin for linger_ms. The cache lasts only for that process. A missing ACK leaves delivery uncertain. No persistent deduplication, authentication or remote networking is provided.

Reproduce a lost final ACK after building with `python3 tests/loss.py build loss_ack`. Expect one retry, one suppressed duplicate and three unique deliveries. Other relay cases are `loss_data`, `loss_gps` and `retry_limit`. They use local UDP sockets without root privileges. The next milestone covers RTT estimation and network monitoring.

## Implementation record

The receiver monitors a nonblocking socket and a monotonic one-shot timer with level-triggered epoll. It drains up to 32 packets per wakeup to keep timeouts responsive. The sender reuses the same reactor with timerfd for pacing. RAII closes descriptors on exit. The original synchronous demo retains its poll-based compatibility API. The updated receiver still accepts v0.1 best-effort data. Use matching v0.3 binaries for reliable traffic.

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

