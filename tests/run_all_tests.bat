@echo off
chcp 65001 >nul
setlocal enabledelayedexpansion

set LOG_FILE=test_results.log
set PASSED=0
set FAILED=0

REM ??????? ???-???? ? ????? ?????????
echo ============================================================ > %LOG_FILE%
echo RUNNING ALL TESTS >> %LOG_FILE%
echo ============================================================ >> %LOG_FILE%
echo. >> %LOG_FILE%

echo ============================================================
echo RUNNING ALL TESTS
echo ============================================================
echo.

cd test1_simple_patch
echo [1/8] TEST 1: Simple patch
echo [1/8] TEST 1: Simple patch >> %LOG_FILE%
call test.cmd >> %LOG_FILE% 2>&1
if errorlevel 1 (
    set /a FAILED+=1
    echo FAILED
    echo FAILED >> %LOG_FILE%
) else (
    set /a PASSED+=1
    echo PASSED
    echo PASSED >> %LOG_FILE%
)
cd ..
echo.
echo. >> %LOG_FILE%

cd test2_multiple_occurrences
echo [2/8] TEST 2: Replace second occurrence
echo [2/8] TEST 2: Replace second occurrence >> %LOG_FILE%
call test.cmd >> %LOG_FILE% 2>&1
if errorlevel 1 (
    set /a FAILED+=1
    echo FAILED
    echo FAILED >> %LOG_FILE%
) else (
    set /a PASSED+=1
    echo PASSED
    echo PASSED >> %LOG_FILE%
)
cd ..
echo.
echo. >> %LOG_FILE%

cd test3_array_occurrence
echo [3/8] TEST 3: Replace 1st and 3rd occurrences
echo [3/8] TEST 3: Replace 1st and 3rd occurrences >> %LOG_FILE%
call test.cmd >> %LOG_FILE% 2>&1
if errorlevel 1 (
    set /a FAILED+=1
    echo FAILED
    echo FAILED >> %LOG_FILE%
) else (
    set /a PASSED+=1
    echo PASSED
    echo PASSED >> %LOG_FILE%
)
cd ..
echo.
echo. >> %LOG_FILE%

cd test4_range_occurrence
echo [4/8] TEST 4: Replace range 2-4
echo [4/8] TEST 4: Replace range 2-4 >> %LOG_FILE%
call test.cmd >> %LOG_FILE% 2>&1
if errorlevel 1 (
    set /a FAILED+=1
    echo FAILED
    echo FAILED >> %LOG_FILE%
) else (
    set /a PASSED+=1
    echo PASSED
    echo PASSED >> %LOG_FILE%
)
cd ..
echo.
echo. >> %LOG_FILE%

cd test5_all_and_last
echo [5/8] TEST 5: ALL and LAST occurrences
echo [5/8] TEST 5: ALL and LAST occurrences >> %LOG_FILE%
call test.cmd >> %LOG_FILE% 2>&1
if errorlevel 1 (
    set /a FAILED+=1
    echo FAILED
    echo FAILED >> %LOG_FILE%
) else (
    set /a PASSED+=1
    echo PASSED
    echo PASSED >> %LOG_FILE%
)
cd ..
echo.
echo. >> %LOG_FILE%

cd test6_combined_patches
echo [6/8] TEST 6: Multiple patches on same file
echo [6/8] TEST 6: Multiple patches on same file >> %LOG_FILE%
call test.cmd >> %LOG_FILE% 2>&1
if errorlevel 1 (
    set /a FAILED+=1
    echo FAILED
    echo FAILED >> %LOG_FILE%
) else (
    set /a PASSED+=1
    echo PASSED
    echo PASSED >> %LOG_FILE%
)
cd ..
echo.
echo. >> %LOG_FILE%

cd test7_strict_mode
echo [7/8] TEST 7: Missing file error with strict mode
echo [7/8] TEST 7: Missing file error with strict mode >> %LOG_FILE%
call test.cmd >> %LOG_FILE% 2>&1
if errorlevel 1 (
    set /a FAILED+=1
    echo FAILED
    echo FAILED >> %LOG_FILE%
) else (
    set /a PASSED+=1
    echo PASSED
    echo PASSED >> %LOG_FILE%
)
cd ..
echo.
echo. >> %LOG_FILE%

cd test8_utf8_content
echo [8/8] TEST 8: UTF-8 content with Russian text
echo [8/8] TEST 8: UTF-8 content with Russian text >> %LOG_FILE%
call test.cmd >> %LOG_FILE% 2>&1
if errorlevel 1 (
    set /a FAILED+=1
    echo FAILED
    echo FAILED >> %LOG_FILE%
) else (
    set /a PASSED+=1
    echo PASSED
    echo PASSED >> %LOG_FILE%
)
cd ..
echo.
echo. >> %LOG_FILE%

echo ============================================================
echo RESULTS: PASSED = %PASSED%  FAILED = %FAILED%
echo ============================================================
echo. >> %LOG_FILE%
echo ============================================================ >> %LOG_FILE%
echo RESULTS: PASSED = %PASSED%  FAILED = %FAILED% >> %LOG_FILE%
echo ============================================================ >> %LOG_FILE%

echo.
echo Results saved to: %LOG_FILE%
pause