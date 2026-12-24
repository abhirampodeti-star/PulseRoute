#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")"
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
./build/demo
python3 tests/processes.py build processes
