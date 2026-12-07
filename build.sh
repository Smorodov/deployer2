#!/usr/bin/env bash
set -Eeuo pipefail
cd "$(dirname "$0")"
LOG=build_results.log
run_build() {
  echo "Deployer 3 - Release build"
  date
  cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DDEPLOYER_BUILD_TESTS=OFF -DDEPLOYER_BUILD_BENCHMARKS=OFF || return $?
  cmake --build build --parallel || return $?
  echo "BUILD_RESULT=SUCCESS"
}
if run_build >"$LOG" 2>&1; then
  cat "$LOG"
else
  status=$?
  echo "BUILD_RESULT=FAILED (exit $status)" >>"$LOG"
  cat "$LOG"
  exit "$status"
fi
