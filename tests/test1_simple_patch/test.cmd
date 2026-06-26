@echo off
echo TEST 1: Simple patch
if exist test.txt del test.txt
..\..\build\deployer.exe test.dpl
if errorlevel 1 exit /b 1
findstr "Hello Again World" test.txt >nul
if errorlevel 1 exit /b 1
echo PASSED
exit /b 0