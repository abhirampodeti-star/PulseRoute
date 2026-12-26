#!/usr/bin/env bash
# Run from any directory with the project virtual environment active for release.
set -euo pipefail
cd "$(dirname "$0")/.."

case "${1:-release}" in
  release)
    build=build/release
    config=(-DCMAKE_BUILD_TYPE=Release)
    ;;
  sanitizers)
    build=build/sanitizers
    # Avoid PIE shadow-memory conflicts on Linux with high ASLR entropy.
    config=(-DCMAKE_BUILD_TYPE=Debug
            "-DCMAKE_CXX_FLAGS=-O1 -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie"
            -DCMAKE_EXE_LINKER_FLAGS=-no-pie)
    export ASAN_OPTIONS=detect_leaks=1:halt_on_error=1
    export UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1
    ;;
  *)
    echo "Usage: bash scripts/verify.sh [release|sanitizers]" >&2
    exit 2
    ;;
esac

cmake -S . -B "$build" -G Ninja -DBUILD_TESTING=ON -DPULSEROUTE_BUILD_TOOLS=ON -DPULSEROUTE_BUILD_TESTS=ON \
  -DPython3_EXECUTABLE="$(command -v python3)" "${config[@]}"
cmake --build "$build" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-2}"
ctest --test-dir "$build" --output-on-failure --no-tests=error --timeout 60
if [[ "$build" == build/sanitizers ]]; then
  exit 0
fi

# Build an independent consumer against only the installed package.
cmake --install "$build" --prefix "$PWD/$build/stage"
cmake -S examples -B "$build/consumer" -G Ninja -DCMAKE_PREFIX_PATH="$PWD/$build/stage"
cmake --build "$build/consumer"
"$build/consumer/consumer"
python3 tests/dashboard_checks.py -v
out="$build/replay"
python3 benchmarks/run.py --binary "$build/pulse_bench" --out "$out"
python3 benchmarks/paths.py --binary "$build/pulse_paths" --out "$out"
# Host resource usage in profile.csv varies between executions.
for csv in runs.csv summary.csv path_runs.csv path_summary.csv; do
  diff -u "benchmarks/results/$csv" "$out/$csv"
done
python3 benchmarks/run.py --binary "$build/pulse_bench" --policies wfq --out "$out/wfq"
for csv in runs.csv summary.csv; do
  diff -u "benchmarks/results/wfq_$csv" "$out/wfq/$csv"
done
echo "All published trial and summary CSVs match."
