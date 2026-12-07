@echo off
echo TEST 4: Replace range 2-4
if exist test.txt del test.txt
..\..\build\deployer.exe test.dpl
if errorlevel 1 exit /b 1
..\..\build\compare_files.exe line-equals test.txt "Line 1: Hello World"
if errorlevel 1 exit /b 1
..\..\build\compare_files.exe line-equals test.txt "Line 2: Goodbye World"
if errorlevel 1 exit /b 1
..\..\build\compare_files.exe line-equals test.txt "Line 3: Goodbye World"
if errorlevel 1 exit /b 1
findstr /b /c:"Line 4: Goodbye World" test.txt >nul
if errorlevel 1 exit /b 1
..\..\build\compare_files.exe line-equals test.txt "Line 5: Hello World"
if errorlevel 1 exit /b 1
echo PASSED
exit /b 0