@echo off
echo TEST 5: ALL and LAST occurrences
if exist test.txt del test.txt
if exist test2.txt del test2.txt
..\..\build\deployer.exe test.dpl
if errorlevel 1 exit /b 1
..\..\build\compare_files.exe line-equals test.txt "Line 1: Goodbye World"
if errorlevel 1 exit /b 1
..\..\build\compare_files.exe line-equals test.txt "Line 2: Goodbye World"
if errorlevel 1 exit /b 1
..\..\build\compare_files.exe line-equals test.txt "Line 3: Goodbye World"
if errorlevel 1 exit /b 1
..\..\build\compare_files.exe line-equals test2.txt "First line"
if errorlevel 1 exit /b 1
..\..\build\compare_files.exe line-equals test2.txt "Replaced last occurrence"
if errorlevel 1 exit /b 1
..\..\build\compare_files.exe line-equals test2.txt "Last line"
if errorlevel 1 exit /b 1
echo PASSED
exit /b 0