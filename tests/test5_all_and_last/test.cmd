@echo off
echo TEST 5: ALL and LAST occurrences
if exist test.txt del test.txt
if exist test2.txt del test2.txt
..\..\build\deployer.exe test.dpl
if errorlevel 1 exit /b 1
findstr /b /c:"Line 1: Goodbye World" test.txt >nul
if errorlevel 1 exit /b 1
findstr /b /c:"Line 2: Goodbye World" test.txt >nul
if errorlevel 1 exit /b 1
findstr /b /c:"Line 3: Goodbye World" test.txt >nul
if errorlevel 1 exit /b 1
findstr /b /c:"First line" test2.txt >nul
if errorlevel 1 exit /b 1
findstr /b /c:"Replaced last occurrence" test2.txt >nul
if errorlevel 1 exit /b 1
findstr /b /c:"Last line" test2.txt >nul
if errorlevel 1 exit /b 1
echo PASSED
exit /b 0