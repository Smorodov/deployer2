@echo off
echo TEST 3: Replace 1st and 3rd occurrences
if exist test.txt del test.txt
..\..\build\deployer.exe test.dpl
if errorlevel 1 exit /b 1
..\..\build\compare_files.exe line-equals test.txt "Line 1: Goodbye World"
if errorlevel 1 exit /b 1
..\..\build\compare_files.exe line-equals test.txt "Line 2: Hello World"
if errorlevel 1 exit /b 1
..\..\build\compare_files.exe line-equals test.txt "Line 3: Goodbye World"
if errorlevel 1 exit /b 1
..\..\build\compare_files.exe line-equals test.txt "Line 4: Hello World"
if errorlevel 1 exit /b 1
..\..\build\compare_files.exe line-equals test.txt "Line 5: Hello World"
if errorlevel 1 exit /b 1
echo PASSED
exit /b 0