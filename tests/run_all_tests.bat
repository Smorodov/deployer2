@echo off
chcp 65001 >nul
setlocal enabledelayedexpansion

set PASSED=0
set FAILED=0

echo ============================================================
echo RUNNING ALL TESTS
echo ============================================================
echo.

cd test1_simple_patch
echo [1/8] TEST 1: Simple patch
call test.cmd
if errorlevel 1 (
    set /a FAILED+=1
    echo FAILED
) else (
    set /a PASSED+=1
    echo PASSED
)
cd ..
echo.

cd test2_multiple_occurrences
echo [2/8] TEST 2: Replace second occurrence
call test.cmd
if errorlevel 1 (
    set /a FAILED+=1
    echo FAILED
) else (
    set /a PASSED+=1
    echo PASSED
)
cd ..
echo.

cd test3_array_occurrence
echo [3/8] TEST 3: Replace 1st and 3rd occurrences
call test.cmd
if errorlevel 1 (
    set /a FAILED+=1
    echo FAILED
) else (
    set /a PASSED+=1
    echo PASSED
)
cd ..
echo.

cd test4_range_occurrence
echo [4/8] TEST 4: Replace range 2-4
call test.cmd
if errorlevel 1 (
    set /a FAILED+=1
    echo FAILED
) else (
    set /a PASSED+=1
    echo PASSED
)
cd ..
echo.

cd test5_all_and_last
echo [5/8] TEST 5: ALL and LAST occurrences
call test.cmd
if errorlevel 1 (
    set /a FAILED+=1
    echo FAILED
) else (
    set /a PASSED+=1
    echo PASSED
)
cd ..
echo.

cd test6_combined_patches
echo [6/8] TEST 6: Multiple patches on same file
call test.cmd
if errorlevel 1 (
    set /a FAILED+=1
    echo FAILED
) else (
    set /a PASSED+=1
    echo PASSED
)
cd ..
echo.

cd test7_strict_mode
echo [7/8] TEST 7: Missing file error with strict mode
call test.cmd
if errorlevel 1 (
    set /a PASSED+=1
    echo PASSED
) else (
    set /a FAILED+=1
    echo FAILED
)
cd ..
echo.

cd test8_utf8_content
echo [8/8] TEST 8: UTF-8 content with Russian text
call test.cmd
if errorlevel 1 (
    set /a FAILED+=1
    echo FAILED
) else (
    set /a PASSED+=1
    echo PASSED
)
cd ..
echo.

echo ============================================================
echo RESULTS: PASSED = %PASSED%  FAILED = %FAILED%
echo ============================================================
pause