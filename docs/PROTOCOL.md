# PulseRoute datagram protocol v1

The repository version and the wire version are independent. One IPv4 UDP datagram carries exactly one frame. All multibyte fields use big-endian byte order. The maximum frame length is 1,200 bytes including the header. The base header carries no fragmentation fields. The optional session envelope described below uses payload bytes for reassembly metadata.

| Offset | Bytes | Field | Accepted values |
|---:|---:|---|---|
| 0 | 4 | Magic | ASCII `PRTE` |
| 4 | 1 | Wire version | 1 |
| 5 | 1 | Kind | 0 best effort, 1 acknowledgment, 2 reliable |
| 6 | 4 | Message ID | Unsigned 32-bit integer |
| 10 | 2 | Payload length | Exact number of bytes following the header |
| 12 | 0–1,188 | Payload | Empty for ACKs, nonempty for both data kinds |

Payloads may contain zero bytes. The [codec](../src/transport.cpp) rejects mismatched lengths, unknown kinds or versions, invalid magic and invalid sizes. The receiver skips malformed datagrams. Deadlines, priorities and replacement keys stay on the sender. An ACK confirms reception of an ID and carries no application processing or arrival time information.

## Example exchange

The first line encodes a reliable message with ID 4 and payload `brake`. The second line acknowledges it.

```text
50 52 54 45 01 02 00 00 00 04 00 05 62 72 61 6b 65
50 52 54 45 01 01 00 00 00 04 00 00
```

```mermaid
sequenceDiagram
    participant S as Sender
    participant R as Receiver
    participant A as Application
    S->>R: Reliable ID 4
    R--xS: ACK 4 lost
    R->>A: Deliver ID 4 once
    Note over S: Timeout, credit available, deadline still open
    S->>R: Retry ID 4
    R-->>S: ACK 4
    Note over R: Suppress duplicate
    Note over S: Confirm without taking an RTT sample
```

The default command-line sender allows three retries, starting with a 200 ms timeout. It accepts feedback only from its configured loopback peer. An ACK before the deadline can still resolve a message while its retry waits for credit. A message expires at the sender when the clock reaches its deadline. The benchmark separately counts first arrival exactly at the deadline as timely. A lost or late ACK can therefore leave a timely delivery unconfirmed.

## Session rules

- Assign a unique ID to each new message and reuse that ID on retries. The single-path receiver deduplicates reliable messages by source port and ID. It accepts repeated reliable copies during its grace period to resend ACKs. Best-effort data receives no ACK.
- Multipath reserves the high bit of the ID for probes. Both paths share one application ID space and receiver history. Reliable probes carry a single question mark byte, receive an ACK on their path and never reach the consumer. Each reliable replica receives its own ACK on the ingress path.
- Duplicate history ends with the session. A restart loses that history. There is no negotiation, authentication, encryption or durable exactly-once delivery. Use trusted, isolated experiments.

[Protocol and queue checks](../tests/checks.cpp) exercise encoding, malformed frames and deadline boundaries. [Loss tests](../tests/loss.py) use a UDP relay to drop data or acknowledgments.

## Session envelope

The [C++ client](CLIENT.md) uses an optional payload format above the base frame. Both endpoints must use the session API. The packet-level CLI treats payloads as opaque bytes. All offsets below start at the first payload byte. Integers use network byte order.

| Offset | Bytes | Field |
|---:|---:|---|
| 0 | 2 | ASCII `PS` |
| 2 | 1 | Envelope version 1 |
| 3 | 1 | OPEN 1, DATA 2 or CLOSE 3 |
| 4 | 4 | Session identifier S |
| 8 | 4 | Stream ID, DATA only |
| 12 | 4 | First packet ID of the message, DATA only |
| 16 | 2 | Zero-based fragment index, DATA only |
| 18 | 2 | Fragment count from 1 to 64, DATA only |
| 20 | variable | DATA bytes, up to 1,168 per fragment |

OPEN and CLOSE are reliable eight-byte payloads with packet IDs S and S + 4,097. The client chooses S with its high bit and low 13 bits clear. A receiver binds to one source port and session. Repeated OPEN during the active session and repeated CLOSE after shutdown receive another ACK. ACKs retain the base frame's zero-length payload.

DATA occupies disjoint contiguous ranges between S + 1 and S + 4,096. The outer packet ID must equal the first ID plus the fragment index. All nonfinal fragments are full. The receiver checks range, index, stream, count and reliability consistency before accepting fragments in any order. Reliable duplicates are acknowledged again. A complete range is emitted once. A missing fragment prevents partial delivery. CLOSE discards incomplete messages. Session identifiers provide correlation only and offer no authentication.
