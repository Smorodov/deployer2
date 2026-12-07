@echo off
setlocal
cd /d "%~dp0"
echo TEST 12: Fuzzy matching with UTF-8 text
copy /y russian.input.txt russian.txt >nul
if errorlevel 1 goto failed
echo [1/2] Running Deployer...
..\..\build\deployer.exe test.dpl
if errorlevel 1 goto failed
echo [2/2] Verifying resulting UTF-8 line from fixture...
..\..\build\compare_files.exe line-equals-file russian.txt expected_line.txt
if errorlevel 1 goto failed
echo PASSED
exit /b 0
:failed
echo FAILED
exit /b 1
