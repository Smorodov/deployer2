@echo off
setlocal
cd /d "%~dp0"
echo TEST 6: Multiple patches on same file
if exist test.txt del test.txt
if not exist "..\..\build\deployer.exe" (
    echo ERROR: deployer.exe not found
    exit /b 1
)
if not exist "..\..\build\compare_files.exe" (
    echo ERROR: compare_files.exe not found
    exit /b 1
)
echo [1/2] Running Deployer...
..\..\build\deployer.exe test.dpl
set "DEPLOYER_RC=%ERRORLEVEL%"
echo Deployer exit code: %DEPLOYER_RC%
if not "%DEPLOYER_RC%"=="0" exit /b 1
if not exist test.txt (
    echo ERROR: Deployer did not create test.txt
    exit /b 1
)
echo [2/2] Comparing complete output with expected.txt...
..\..\build\compare_files.exe equals-file test.txt expected.txt
set "COMPARE_RC=%ERRORLEVEL%"
echo Comparator exit code: %COMPARE_RC%
if not "%COMPARE_RC%"=="0" exit /b 1
echo PASSED
exit /b 0
