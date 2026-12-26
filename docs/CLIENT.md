# C++ client API

Use [Client and SessionReceiver](../include/pulseroute/session.hpp) for one-way messages on IPv4 loopback. Each object owns a nonblocking socket and belongs to one event loop. The [runnable example](../examples/session.cpp) keeps both peers in one process. In separate processes, pass the receiver's bound port to the client.

## CMake integration

With a vendored checkout, add the source directory and link the exported target. The tools and tests default to off when embedded.

```cmake
add_subdirectory(third_party/PulseRoute)
target_link_libraries(my_app PRIVATE PulseRoute::pulseroute)
```

For a standalone installation, build only the library and install it under a user-owned prefix.

```bash
cmake -S . -B build/lib -G Ninja -DCMAKE_BUILD_TYPE=Release -DPULSEROUTE_BUILD_TOOLS=OFF
cmake --build build/lib
cmake --install build/lib --prefix "$PWD/build/prefix"
cmake -S examples -B build/example -G Ninja -DCMAKE_PREFIX_PATH="$PWD/build/prefix"
cmake --build build/example
./build/example/consumer
```

The [example CMake project](../examples/CMakeLists.txt) uses `find_package(PulseRoute 1.1 CONFIG REQUIRED)`. Include `<pulseroute/session.hpp>` in the application.

## Session lifecycle

1. Construct a receiver and call `client.connect(receiver.port())`. The client enters `opening` and transmits a reliable OPEN.
2. Poll both peers until the client reports `State::open`. The receiver binds the session to the opening source port and session identifier. A handshake timeout or exhausted retry limit leads to `State::failed`.
3. Call `client.send(payload, options)` with a nonempty binary string or string view. The queue copies accepted bytes. Keep polling until the receiver returns a complete `Delivery` with a stream number and payload.
4. When the client has drained and pacing permits it, `close()` sends a reliable CLOSE and returns true. Continue polling through the closing handshake. Allow the receiver to acknowledge repeated CLOSE frames if feedback is lost. Create fresh objects for the next session.

The example sleeps briefly between polls. An event loop can monitor `native_handle()` for readability and use `client.wake()` to schedule pending work. Call `poll()` after submission. Calls must be serialized. A socket error raises `std::system_error`.

## Message options

| Field | Semantics |
|---|---|
| `stream` | Stream identifier used for delivery, replacement and fair scheduling |
| `priority` | 1 to 255. Also the service weight for weighted fair queueing |
| `lifetime` | Positive relative lifetime up to one hour, measured from admission |
| `reliable` | Request individual fragment ACKs and up to three retries |
| `replace` | Replace an unsent single-fragment update on this stream |
| `utility` | Finite nonnegative value for adaptive ranking. Zero selects the priority |

The 128-slot queue reports `accepted`, `replaced`, `full` or `invalid`. A capacity rejection leaves the entire message with the caller. Retry a full queue after making progress. Invalid requests include oversized payloads, fragmented replacements and an exhausted session ID budget.

Each session allows 4,096 data packet IDs, including IDs consumed by replaced updates. One message spans at most 64 fragments of 1,168 payload bytes each (74,752 bytes). A missing fragment prevents delivery. The receiver retains incomplete assemblies and completed ID ranges until close or destruction. This bounds storage by the session budget. Delivery order can differ from submission order.

## Feedback and expiry

The client estimates retry arrival using the current pacing rate and half the smoothed RTT after a clean sample is available. If the estimate exceeds remaining lifetime, the client suppresses the retry but accepts a late ACK until expiry. The lower-level `Window` defaults to deadline-only retry behavior for compatibility with the original experiments.

`client.drained()` means no queued or outstanding work remains. It cannot establish application-level success. Inspect `queue_stats()` for queue expiry and replacement, and `window()` for confirmed, retried, suppressed, expired and exhausted packets. These counters include handshake traffic. Confirm success at the receiver when delivery matters.

For path selection, use the separate [multipath API](../benchmarks/MULTIPATH.md). The session envelope is independent of the single-datagram CLI and benchmark formats.
