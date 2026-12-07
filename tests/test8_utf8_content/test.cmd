@echo off
setlocal
cd /d "%~dp0"
echo TEST 8: UTF-8 content with Russian and Japanese text
if exist hello.txt del hello.txt
echo [1/2] Running Deployer...
..\..\build\deployer.exe test.dpl
if errorlevel 1 goto failed
echo [2/2] Verifying UTF-8 output from fixture...
..\..\build\compare_files.exe contains-lines-file hello.txt expected_utf8_lines.txt
if errorlevel 1 goto failed
echo PASSED
exit /b 0
:failed
echo FAILED
exit /b 1
