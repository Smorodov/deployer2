@echo off
echo TEST 2: Replace second occurrence
if exist test.txt del test.txt
..\..\build\deployer.exe test.dpl
if errorlevel 1 exit /b 1
findstr /b /c:"Line 2: Goodbye World" test.txt >nul
if errorlevel 1 exit /b 1
findstr /b /c:"Line 1: Hello World" test.txt >nul
if errorlevel 1 exit /b 1
findstr /b /c:"Line 3: Hello World" test.txt >nul
if errorlevel 1 exit /b 1
findstr /b /c:"Line 4: Hello World" test.txt >nul
if errorlevel 1 exit /b 1
echo PASSED
exit /b 0