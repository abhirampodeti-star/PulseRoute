# How a PulseRoute message travels

A brake alert has a 20 ms deadline in the [benchmark workload](../benchmarks/workload.hpp). A log chunk has a full second. Both can require acknowledgment, but sending the log first may consume the alert's remaining time. PulseRoute makes a new decision whenever pacing and congestion credit permit another datagram. It cannot interrupt a datagram that has already left the sender.

## System design

```mermaid
flowchart LR
    Producer -->|message| Q[Bounded queue]
    Q -->|eligible messages| S[Scheduler]
    S --> W[Transmission window]
    W -->|encode| U[UDP or simulated link]
    U -->|decode| R[Receiver]
    R -->|first delivery| App[Consumer]
    R -->|selective ACK| W
    W --> M[RTT and congestion estimates]
    M -->|byte budget and timing| S
    W -->|retry before deadline| U
```

The [sender](../apps/sender.cpp) and [receiver](../apps/receiver.cpp) run as independent Linux processes. Each process owns a nonblocking loopback socket. A single event loop handles IO, timeouts and producer work. The [reactor](../src/reactor.cpp) watches the socket and a monotonic timer with epoll. A ready timer takes precedence, and the loop reads at most 32 datagrams per batch. This gives timers a chance to fire under sustained traffic.

The [benchmark](../benchmarks/main.cpp) drives the same scheduling and window logic from a synthetic trace. Its link abstraction provides either a virtual clock and simulated arrivals, or connected UDP sockets with real elapsed time. The [two-path driver](../benchmarks/paths.cpp) uses a separate routing controller. Running the ordinary sender does not enable multipath.

## Ownership and interfaces

```mermaid
classDiagram
    class Queue {
        +try_push(message, now) Admission
        +expire(now)
        +candidate(policy, now, budget)
        +take(policy, now, budget)
    }
    class Window {
        +service(now, send)
        +dispatch(queue, now, send, policy)
        +acknowledge(packet, now)
        +wake(queue, application_ready)
    }
    class Multipath {
        +submit(message, now)
        +poll(now)
        +acknowledge(path, packet, now)
        +wake(now)
    }
    Queue "1" *-- "0..*" Message : pending
    Message *-- Packet
    Window *-- NetworkMonitor
    Window *-- Congestion
    Window ..> Queue : dispatch
    Multipath *-- Queue
    Multipath "1" *-- "2" Route
    Route *-- Window
    Reactor --> Endpoint : watches
```

- **Lifetime.** The endpoint owns its socket. Reactor owns the epoll and timer descriptors. The endpoint must remain open while watched. Queue and window state belong to the event loop. Callers must serialize mutations.
- **Admission.** Supply a unique ID, a positive priority and an absolute deadline on the local steady clock. Queued updates replace only entries with the same stream ID and replacement key. An accepted update replaces its unsent predecessor. An invalid update preserves the current unexpired value. A full queue returns control to the producer.
- **Selection.** Expire stale entries before calling `candidate`. Its pointer is valid only until queue mutation. `take` expires entries and transfers the chosen message by value. The vector preserves insertion order on equal scores. With the default scheduler, scanning and removal each take O(q) for q queued messages.
- **Accounting.** The sample sender holds 16 queued messages. A window tracks at most 256 reliable IDs in an ordered map. Lookup costs O(log n), and expiration and retry selection scan up to n entries. Receiver duplicate history grows with the number of distinct IDs during a session. Long-lived deployments would need session rotation or a bounded replay policy.

## Scheduling policies

The [session API](CLIENT.md) handles packetization and ACK bookkeeping for applications. Lower-level callers can use the queue and window independently. A session chooses a policy at construction.

**Weighted fair queueing (WFQ)** uses a self-clocked approximation. The scheduler considers the first eligible packet per stream. It adds wire bytes divided by priority to that stream's virtual service and selects the smallest resulting finish value. Only dispatch commits the charge. A newly active stream starts at current virtual time. Retired streams keep no credit. Keep priority constant within a stream for stable service weights. Equal finish values retain insertion order.

The fair scheduler uses O(q log s) work per selection for q queued packets across s active streams, and O(s) service state. Expiry and replacement do not charge service. Pacing and byte credit still apply. This policy provides no strict delay bound.

## Adaptive scheduling

The [queue](../src/queue.cpp) first rejects candidates that exceed the available wire bytes or require a full reliable window. FIFO, priority and earliest deadline first pick the oldest, highest priority and earliest expiring eligible message respectively. The adaptive policy uses the following estimates.

| Symbol | Meaning |
|---|---|
| B | Payload length plus the 12-byte header |
| T | Seconds remaining until deadline |
| C | Estimated delivery time in seconds, 8B / pacing rate + estimated one-way delay |
| p | Fraction of resolved feedback outcomes that timed out |
| U | Explicit utility when positive, otherwise message priority |

For a feasible candidate, the score is **U × (1 − p) × (1 + C / T) / B**. If a reliable message can fit one retry before its deadline, substitute p² for p. This assumes independent failures. With C greater than T, the score is −C. If all messages look late, the least costly one can still be sent. Probability and propagation estimates can be wrong, especially when feedback is sparse.

For example, a 128-byte alert occupies 140 wire bytes. At 2 Mbps, serialization takes 0.56 ms. With 5 ms of propagation, the predicted 5.56 ms fits a 20 ms deadline. At 30 ms of propagation, even an empty queue cannot meet that deadline.

## Feedback, pacing and multipath

[Window](../include/pulseroute/reliability.hpp) services expired attempts and eligible retries before new data. Its next wake accounts for pacing, application readiness, outstanding timeouts, releases and deadlines. A first-attempt ACK updates the smoothed round-trip time and variation. Karn's rule excludes ambiguous retransmitted samples. The [monitor](../include/pulseroute/monitor.hpp) rounds SRTT + max(1 ms, 4 × variation) up to milliseconds after limiting the estimate to 50–5,000 ms. Retry intervals double up to five seconds. A timeout may reflect a lost ACK or delay as well as lost data.

[Congestion control](../src/congestion.cpp) starts at 4,800 bytes. One window of credited ACKs grows the window by 1,200 bytes up to 307,200. A timeout halves it down to a minimum of 1,200. Other attempts outstanding at that reduction share the same loss event. Best-effort sends hold credit for an estimated RTT and cannot grow the window. Each charge advances the next pacing opportunity by the datagram's estimated serialization time.

[Multipath](../src/multipath.cpp) owns a 128-message queue, two independent windows and up to 512 pending logical deliveries. It evaluates eligible retries before new data. Each ready path proposes a candidate. Among feasible candidates it favors higher expected utility per byte and discounts estimated arrival time relative to remaining lifetime and the fraction of window credit in use. A late path can wait for a faster path's pacing timer.

Two missed probes mark a path down. Its pending attempts release credit, and work may migrate to the other path. Probes continue so a matching ACK can restore the route. In redundant mode, only reliable payloads of at most 256 bytes with priority at least 80 can receive a simultaneous copy. The alternate path must be available, have credit and predict timely arrival. The first eligible ACK ends logical retries. Each outstanding copy retains its own charge until resolved.

## Experiment limits

[Scheduling results](../benchmarks/README.md) include a case where the adaptive policy wins on utility yet loses on useful payload rate. [Multipath results](../benchmarks/MULTIPATH.md) show that sending extra copies improves timely alerts in the lossy scenario while increasing traffic. The experiments use five seeds and synthetic workloads. Independent paths can add capacity and reduce correlated losses. Generalizing to shared bottlenecks or physical vehicles requires additional evidence.

See the [protocol specification](PROTOCOL.md) for wire bytes and receiver behavior and the [verification guide](VERIFICATION.md) for automated checks.
