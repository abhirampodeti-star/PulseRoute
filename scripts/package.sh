#!/usr/bin/env bash
# Package only the release CLI and benchmark drivers. Preserve executable bits.
set -euo pipefail
cd "$(dirname "$0")/.."
archive=PulseRoute-linux-x64.tar.gz
if [[ $(uname -sm) != "Linux x86_64" ]]; then
  echo "Packaging requires Linux x86_64" >&2
  exit 1
fi
tar -czf "build/$archive" docs/CLI.md benchmarks/{run,paths,lab}.py \
  build/release/{sender,receiver,demo,session_example,pulse_bench,pulse_paths}
(
  cd build
  sha256sum "$archive" > "$archive.sha256"
  sha256sum -c "$archive.sha256"
)
# Run from the extracted archive, without imports from the source tree.
stage=$(mktemp -d "$PWD/build/package.XXXXXXXX")
trap 'rm -rf -- "$stage"' EXIT
tar -xzf "build/$archive" -C "$stage"
python3 tests/processes.py "$stage/build/release" processes
cd "$stage"
build/release/demo
build/release/session_example
python3 benchmarks/run.py --binary build/release/pulse_bench --seeds 11 --duration-ms 200 --scenarios ideal
python3 benchmarks/paths.py --binary build/release/pulse_paths --seeds 11 --duration-ms 200 --scenarios outage
