# PulseRoute Linux command line

The GitHub Actions artifact contains x86-64 executables built on Ubuntu 24.04 and two Python benchmark drivers. Use Ubuntu 24.04 or a compatible Linux system, including WSL 2. The drivers need Python 3.12 with its standard library. No installation or elevated privileges are needed.

Unzip the Actions download into an empty directory. For a release download, use the SHA256SUMS file instead of the individual checksum below. The session example requires the v1.1 build or newer.

```bash
sha256sum -c PulseRoute-linux-x64.tar.gz.sha256
tar -xzf PulseRoute-linux-x64.tar.gz
build/release/demo
build/release/session_example
```

For a two-process demo, run `build/release/receiver 9000`. Once it prints `READY`, run `build/release/sender 9000 100` from a second terminal in the same directory and Linux environment. Expect brake, gps-new and diagnostics, in that order. The sender reports two acknowledgments and the receiver exits after a short grace period.

Run either experiment from the extraction directory. Each command replaces its own output CSVs.

```bash
python3 benchmarks/run.py --binary build/release/pulse_bench --out build/results
python3 benchmarks/paths.py --binary build/release/pulse_paths --out build/paths
```

The [source repository](https://github.com/abhirampodeti-star/PulseRoute) also includes the Streamlit dashboard, tests and experiment notes. Use the revision in the artifact name to find the exact source.
