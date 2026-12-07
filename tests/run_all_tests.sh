#!/usr/bin/env bash
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BIN="${DEPLOYER_BIN:-$ROOT/build-linux/deployer}"
COMPARE="${COMPARE_BIN:-$ROOT/build-linux/compare_files}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
passed=0
failed=0
run_case() {
  local name="$1" expected="$2"; shift 2
  local src="$ROOT/tests/$name"
  local dst="$WORK/$name"
  mkdir -p "$dst"
  cp "$src/test.dpl" "$dst/"
  for f in "$src"/*.txt; do [[ -f "$f" ]] && cp "$f" "$dst/"; done
  if [[ "$name" == "test9_backup_failure" ]]; then
    printf 'ORIGINAL CONTENT\n' > "$dst/test.txt"
    mkdir -p "$dst/backup"
    printf 'blocked\n' > "$dst/backup/20260521120009"
  elif [[ "$name" == "test10_file_failure_exit_code" ]]; then
    mkdir -p "$dst/blocked"
  elif [[ "$name" == "test12_fuzzy_utf8" ]]; then
    cp "$src/russian.input.txt" "$dst/russian.txt"
  fi
  (cd "$dst" && "$BIN" test.dpl "$@") >"$dst/output.log" 2>&1
  local rc=$?
  local ok=1
  if [[ "$expected" == "success" && $rc -ne 0 ]]; then ok=0; fi
  if [[ "$expected" == "failure" && $rc -eq 0 ]]; then ok=0; fi
  # Every execution that reaches deployment processing must leave a concise
  # session summary in the same detailed deployment log.
  case "$name" in
    test1_simple_patch|test2_multiple_occurrences|test3_array_occurrence|test4_range_occurrence|test5_all_and_last|test6_combined_patches|test7_strict_mode|test8_utf8_content|test10_file_failure_exit_code|test11_fuzzy_match|test12_fuzzy_utf8|test18_ignore_ws_streaming|test19_ignore_ws_occurrence|test20_fuzzy_streaming_all|test21_fuzzy_streaming_last|test22_patch_leading_blank_lines)
      local session_dir
      session_dir="$(find "$dst/backup" -mindepth 1 -maxdepth 1 -type d -print -quit 2>/dev/null || true)"
      if [[ -z "$session_dir" || ! -f "$session_dir/deploy.log" ]] || ! grep -q '^\[SESSION_SUMMARY\] status=' "$session_dir/deploy.log" || ! grep -q 'directories_succeeded=' "$session_dir/deploy.log" || ! grep -q 'files_succeeded=' "$session_dir/deploy.log"; then
        echo "Missing SESSION_SUMMARY in deployment log for $name"
        ok=0
      fi
      ;;
  esac
  case "$name" in
    test1_simple_patch) "$COMPARE" contains "$dst/test.txt" "Hello Again World" || ok=0 ;;
    test2_multiple_occurrences) "$COMPARE" line-equals "$dst/test.txt" "Line 2: Goodbye World" || ok=0 ;;
    test3_array_occurrence) "$COMPARE" count "$dst/test.txt" "Goodbye World" 2 || ok=0 ;;
    test4_range_occurrence) "$COMPARE" count "$dst/test.txt" "Goodbye World" 3 || ok=0 ;;
    test5_all_and_last) "$COMPARE" count "$dst/test.txt" "Goodbye World" 3 || ok=0; "$COMPARE" contains "$dst/test2.txt" "Replaced last occurrence" || ok=0 ;;
    test6_combined_patches) "$COMPARE" contains "$dst/test.txt" "Age: 31" && "$COMPARE" contains "$dst/test.txt" "City: Boston" && "$COMPARE" contains "$dst/test.txt" "Phone: 987-654-3210" || ok=0 ;;
    test8_utf8_content) "$COMPARE" contains "$dst/hello.txt" "Пока Мир" && "$COMPARE" contains "$dst/hello.txt" "こんにちは世界" && "$COMPARE" contains "$dst/hello.txt" "Goodbye World" || ok=0 ;;
    test9_backup_failure)
      [[ $rc -ne 0 ]] && "$COMPARE" line-equals "$dst/test.txt" "ORIGINAL CONTENT" || ok=0 ;;
    test10_file_failure_exit_code)
      [[ $rc -ne 0 ]] || ok=0 ;;
    test11_fuzzy_match) "$COMPARE" line-equals "$dst/text.txt" "Hello World and Hello World" || ok=0 ;;
    test12_fuzzy_utf8) "$COMPARE" line-equals "$dst/russian.txt" "Привет мир" || ok=0 ;;
    test13_invalid_fuzzy_threshold) "$COMPARE" equals-file "$dst/target.txt" "$dst/expected.txt" || ok=0; [[ ! -e "$dst/backup/20261205092000" ]] || ok=0 ;;
    test14_mismatched_closing_timestamp) "$COMPARE" equals-file "$dst/target.txt" "$dst/expected.txt" || ok=0; [[ ! -e "$dst/backup/20261205093000" ]] || ok=0 ;;
    test15_invalid_occurrence) [[ ! -e "$dst/generated.txt" ]] || ok=0; "$COMPARE" equals-file "$dst/target.txt" "$dst/target.expected.txt" || ok=0; [[ ! -e "$dst/backup/20261206101500" ]] || ok=0 ;;
    test16_missing_replace) [[ ! -e "$dst/generated.txt" ]] || ok=0; "$COMPARE" equals-file "$dst/target.txt" "$dst/target.expected.txt" || ok=0; [[ ! -e "$dst/backup/20261206101600" ]] || ok=0 ;;
    test17_duplicate_search) [[ ! -e "$dst/generated.txt" ]] || ok=0; "$COMPARE" equals-file "$dst/target.txt" "$dst/target.expected.txt" || ok=0; [[ ! -e "$dst/backup/20261206101700" ]] || ok=0 ;;
    test18_ignore_ws_streaming) "$COMPARE" equals-file "$dst/target.txt" "$dst/expected.txt" || ok=0 ;;
    test19_ignore_ws_occurrence|test20_fuzzy_streaming_all|test21_fuzzy_streaming_last|test22_patch_leading_blank_lines) "$COMPARE" equals-file "$dst/target.txt" "$dst/expected.txt" || ok=0 ;;
  esac
  if [[ $ok -eq 1 ]]; then echo "PASS $name"; ((passed+=1)); else echo "FAIL $name (exit=$rc)"; tail -30 "$dst/output.log"; ((failed+=1)); fi
}
run_case test1_simple_patch success
run_case test2_multiple_occurrences success
run_case test3_array_occurrence success
run_case test4_range_occurrence success
run_case test5_all_and_last success
run_case test6_combined_patches success
run_case test7_strict_mode failure --strict
run_case test8_utf8_content success
run_case test9_backup_failure failure
run_case test10_file_failure_exit_code failure
run_case test11_fuzzy_match success
run_case test12_fuzzy_utf8 success
run_case test13_invalid_fuzzy_threshold failure
run_case test14_mismatched_closing_timestamp failure
run_case test15_invalid_occurrence failure
run_case test16_missing_replace failure
run_case test17_duplicate_search failure
run_case test18_ignore_ws_streaming success
run_case test19_ignore_ws_occurrence success
run_case test20_fuzzy_streaming_all success
run_case test21_fuzzy_streaming_last success
run_case test22_patch_leading_blank_lines success
printf '\nRESULTS: PASSED=%d FAILED=%d\n' "$passed" "$failed"
[[ $failed -eq 0 ]]
