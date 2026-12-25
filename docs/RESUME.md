# PulseRoute | Résumé bullets

**C++20 · Linux · UDP · epoll · CMake · Python · GitHub Actions**

- Built a C++20 UDP transport with nonblocking sockets, epoll, deadline-aware retries and a 256-entry reliable window, with 52 automated transport tests covering delivery, loss and recovery.
- Compared four scheduling policies across 120 seeded simulations. On a changing link, adaptive scheduling delivered 51.54% of offered utility on time, versus 50.31% for strict priority and 9.92% for FIFO.
- Implemented two-path failover with independent probes and congestion windows. In five simulated outages, adaptive routing met 86% of brake deadlines, versus 56% on the interrupted path alone and 76.8% on the backup alone.
- Evaluated selective replication in a lossy simulation, improving on-time alert delivery from 212 to 243 of 250 alerts at the cost of 84.8% more forward traffic.

## Evidence for interview preparation

| Claim | Where to check it |
|---|---|
| Reliable window and tests | [Window implementation](../src/reliability.cpp) and [verification guide](VERIFICATION.md) |
| Scheduling | [Trial data](../benchmarks/results/runs.csv) and [policy means](../benchmarks/results/summary.csv), dynamic profile |
| Outage | [Routing means](../benchmarks/results/path_summary.csv), outage rows and mean_brake_dsr |
| Replication | [Path trials](../benchmarks/results/path_runs.csv), alerts rows grouped by routing. Sum on_time, generated and forward_bytes across seeds. |

The [interview demo](DEMO.md) reproduces the three numerical comparisons. All reported network performance figures are simulation results.
