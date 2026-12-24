# PulseRoute v0.1 | First runnable milestone

Run `bash run.sh` in Ubuntu with g++, CMake and Ninja installed. No root access or Python needed. To save a new CSV after building, use `./build/demo > run.csv`.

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

The v1 datagram has ASCII PRTE at offset 0, version 1 at 4, reserved zero at 5, a big-endian uint32 message ID at 6 and big-endian uint16 payload length at 10. Payload is 1 to 1188 bytes. No fragmentation.

## Progress

Completed the library build, packet codec, bounded queue, four policies and loopback tests with CTest.
Next split sender and receiver into separate processes with epoll and timerfd, then add ACKs, duplicate suppression, deadline-limited retries, RTT feedback and congestion control. Controlled netem trials, multipath, profiling, charts and the final report remain pending.
