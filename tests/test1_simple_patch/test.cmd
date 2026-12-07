@echo off
echo TEST 1: Simple patch
if exist test.txt del test.txt
..\..\build\deployer.exe test.dpl
if errorlevel 1 exit /b 1
..\..\build\compare_files.exe contains test.txt "Hello Again World"
if errorlevel 1 exit /b 1
findstr /C:"[SESSION_SUMMARY] status=SUCCESS" backup\20260521120001\deploy.log >nul
if errorlevel 1 exit /b 1
findstr /C:"directories_succeeded=" backup\20260521120001\deploy.log >nul
if errorlevel 1 exit /b 1
findstr /C:"files_succeeded=" backup\20260521120001\deploy.log >nul
if errorlevel 1 exit /b 1
echo PASSED
exit /b 0