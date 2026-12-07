#!/usr/bin/env bash
set -Eeuo pipefail
cd "$(dirname "$0")"
LOG=test_results.log
run_tests() {
  echo "Deployer 3 - full CTest suite"
  date
  cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DDEPLOYER_BUILD_TESTS=ON -DDEPLOYER_BUILD_BENCHMARKS=OFF || return $?
  cmake --build build --parallel || return $?
  ctest --test-dir build -C Release --output-on-failure || return $?
  echo "TEST_RESULT=SUCCESS"
}
if run_tests >"$LOG" 2>&1; then
  cat "$LOG"
else
  status=$?
  echo "TEST_RESULT=FAILED (exit $status)" >>"$LOG"
  cat "$LOG"
  exit "$status"
fi
