@echo off
echo TEST 4: Replace range 2-4
if exist test.txt del test.txt
..\..\build\deployer.exe test.dpl
if errorlevel 1 exit /b 1
findstr /b /c:"Line 1: Hello World" test.txt >nul
if errorlevel 1 exit /b 1
findstr /b /c:"Line 2: Goodbye World" test.txt >nul
if errorlevel 1 exit /b 1
findstr /b /c:"Line 3: Goodbye World" test.txt >nul
if errorlevel 1 exit /b 1
findstr /b /c:"Line 4: Goodbye World" test.txt >nul
if errorlevel 1 exit /b 1
findstr /b /c:"Line 5: Hello World" test.txt >nul
if errorlevel 1 exit /b 1
echo PASSED
exit /b 0