@echo off
echo TEST 6: Multiple patches on same file
if exist test.txt del test.txt
..\..\build\deployer.exe test.dpl
if errorlevel 1 exit /b 1
findstr /c:"Name: John" test.txt >nul
if errorlevel 1 exit /b 1
findstr /c:"Age: 31" test.txt >nul
if errorlevel 1 exit /b 1
findstr /c:"City: Boston" test.txt >nul
if errorlevel 1 exit /b 1
findstr /c:"Phone: 987-654-3210" test.txt >nul
if errorlevel 1 exit /b 1
findstr /c:"Age: 30" test.txt >nul
if not errorlevel 1 exit /b 1
findstr /c:"City: New York" test.txt >nul
if not errorlevel 1 exit /b 1
findstr /c:"Phone: 123-456-7890" test.txt >nul
if not errorlevel 1 exit /b 1
echo PASSED
exit /b 0