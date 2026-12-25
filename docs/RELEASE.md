# PulseRoute v1.0

This release combines a C++20 UDP transport for Linux, an interactive benchmark dashboard and 200 reproducible network simulations. It includes deadline-aware scheduling, selective retries, congestion control, two-path failover and optional duplication of urgent messages.

## Choose a download

- **PulseRoute-v1.0-Submission.zip** contains the complete source, dashboard, tests, raw results, project report and interview guide. Extract it and start with README.md.
- **PulseRoute-v1.0-Report.pdf** is the standalone seven-page technical report.
- **PulseRoute-linux-x64.tar.gz** contains the five tested Linux executables, benchmark drivers and CLI instructions for Ubuntu 24.04 x86-64 or compatible WSL 2 systems.
- **SHA256SUMS** lists checksums for these three files. Run `sha256sum -c SHA256SUMS` in the directory containing all three downloads.

## Quick demonstration

From the extracted submission directory on Ubuntu with a C++20 compiler, CMake, Ninja and Python 3.12, run `python3 scripts/demo.py`. This demonstrates delivery and ACK loss using real UDP loopback sockets, then reproduces 60 simulated trials.

## Verification and scope

The release checks cover 52 transport tests, eight dashboard tests, address and undefined-behavior sanitizers, byte-for-byte replay of the published simulations and a smoke test of the unpacked CLI. Results describe controlled simulations and local UDP experiments. Physical network behavior and privileged NetEm integration remain unverified.

[Report](https://github.com/abhirampodeti-star/PulseRoute/blob/v1.0/docs/PulseRoute-v1.0-Report.pdf) · [Interview demo](https://github.com/abhirampodeti-star/PulseRoute/blob/v1.0/docs/DEMO.md) · [Verification guide](https://github.com/abhirampodeti-star/PulseRoute/blob/v1.0/docs/VERIFICATION.md)
