@echo off
echo TEST 3: Replace 1st and 3rd occurrences
if exist test.txt del test.txt
..\..\build\deployer.exe test.dpl
if errorlevel 1 exit /b 1
findstr /b /c:"Line 1: Goodbye World" test.txt >nul
if errorlevel 1 exit /b 1
findstr /b /c:"Line 2: Hello World" test.txt >nul
if errorlevel 1 exit /b 1
findstr /b /c:"Line 3: Goodbye World" test.txt >nul
if errorlevel 1 exit /b 1
findstr /b /c:"Line 4: Hello World" test.txt >nul
if errorlevel 1 exit /b 1
findstr /b /c:"Line 5: Hello World" test.txt >nul
if errorlevel 1 exit /b 1
echo PASSED
exit /b 0