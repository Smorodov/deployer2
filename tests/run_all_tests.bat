@echo off
cd /d "%~dp0"
setlocal EnableExtensions EnableDelayedExpansion
set PASSED=0
set FAILED=0

echo ============================================================
echo DEPLOYER - FULL REGRESSION SUITE (22 TESTS)
echo ============================================================

for %%T in (test1_simple_patch test2_multiple_occurrences test3_array_occurrence test4_range_occurrence test5_all_and_last test6_combined_patches test7_strict_mode test8_utf8_content test9_backup_failure test10_file_failure_exit_code test11_fuzzy_match test12_fuzzy_utf8 test13_invalid_fuzzy_threshold test14_mismatched_closing_timestamp test15_invalid_occurrence test16_missing_replace test17_duplicate_search test18_ignore_ws_streaming test19_ignore_ws_occurrence test20_fuzzy_streaming_all test21_fuzzy_streaming_last test22_patch_leading_blank_lines) do call :runTest %%T

echo.
echo ============================================================
echo RESULTS: PASSED=!PASSED! FAILED=!FAILED!
echo ============================================================
if not "!FAILED!"=="0" exit /b 1
exit /b 0

:runTest
set TEST=%~1
echo.
echo Running !TEST! ...
pushd "%~dp0!TEST!"
if errorlevel 1 (
    echo FAILED - cannot enter test directory
    set /a FAILED+=1
    exit /b 0
)
rem Remove only this test's own fixed-timestamp backup output from prior runs.
for %%S in (20260521120001 20260521120002 20260521120003 20260521120004 20260521120005 20260521120006 20260521120008 20261205090000 20261205091000 20261205092000 20261205093000 20261206101500 20261206101600 20261206101700 20261207102800 20261207102900 20261207103400 20261207103500 20261207103800) do if exist "backup\%%S" rmdir /s /q "backup\%%S"
call test.cmd
if errorlevel 1 (
    echo FAILED: !TEST!
    set /a FAILED+=1
) else (
    echo PASSED: !TEST!
    set /a PASSED+=1
)
popd
exit /b 0
