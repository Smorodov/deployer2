@echo off
echo TEST 7: Missing file error with strict mode
if exist nonexistent.txt del nonexistent.txt
..\..\build\deployer.exe test.dpl --strict
if errorlevel 1 (
    echo PASSED
    exit /b 0
)
echo FAILED
exit /b 1