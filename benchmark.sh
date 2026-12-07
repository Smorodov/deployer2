#!/usr/bin/env bash
set -Eeuo pipefail
cd "$(dirname "$0")"
LOG=benchmark_results.log
run_benchmarks() {
  echo "Deployer 3 - performance benchmarks"
  date
  cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DDEPLOYER_BUILD_TESTS=OFF -DDEPLOYER_BUILD_BENCHMARKS=ON || return $?
  cmake --build build --target filescanner_benchmark patch_search_benchmark --parallel || return $?
  ./build/filescanner_benchmark > filescanner_benchmark.csv || return $?
  ./build/patch_search_benchmark > patch_search_benchmark.csv || return $?
  echo "BENCHMARK_RESULT=SUCCESS"
}
if run_benchmarks >"$LOG" 2>&1; then
  cat "$LOG"
  echo "CSV: filescanner_benchmark.csv, patch_search_benchmark.csv"
else
  status=$?
  echo "BENCHMARK_RESULT=FAILED (exit $status)" >>"$LOG"
  cat "$LOG"
  exit "$status"
fi
