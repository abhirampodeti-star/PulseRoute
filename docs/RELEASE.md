# PulseRoute v1.1

PulseRoute now includes an installable C++20 client, weighted fair queueing and a five-policy benchmark dashboard.

## Changes

- Use `find_package(PulseRoute 1.1 CONFIG REQUIRED)` or embed the library with `add_subdirectory`. Both expose `PulseRoute::pulseroute`.
- Connect a loopback client to a session receiver. A message can span up to 64 fragments, with independent acknowledgments, bounded reassembly and duplicate suppression.
- Supply stream-specific replacement, priority, utility and lifetime settings. The client avoids retries that are predicted to arrive too late.
- Compare five scheduling strategies across 150 trials and inspect 80 multipath trials. The original 200 simulation records remain unchanged.
- Inspect RTT jitter and average queue delay in the sender's NET output.

## Compatibility

The base v1 datagram format is unchanged. Applications using the session envelope must use session-aware receivers. Rebuild C++ consumers against the new headers and library. The four-policy benchmark remains the default for replay compatibility. Pass `--policies fifo priority edf adaptive wfq` to include all five.

## Artifacts

The source archive includes the C++ library, command-line tools, dashboard, documentation, tests and recorded data. The Linux x86-64 archive contains the executables and benchmark drivers for Ubuntu 24.04 and compatible systems. Verify both downloads with `sha256sum -c SHA256SUMS`. The original v1.0 report in the source tree describes the four-policy study.

[Client API](https://github.com/abhirampodeti-star/PulseRoute/blob/v1.1/docs/CLIENT.md) · [Benchmarks](https://github.com/abhirampodeti-star/PulseRoute/blob/v1.1/benchmarks/README.md) · [Verification](https://github.com/abhirampodeti-star/PulseRoute/blob/v1.1/docs/VERIFICATION.md)
