@echo off
setlocal
cd /d "%~dp0"
copy /Y target.input.txt target.txt >nul
if errorlevel 1 exit /b 1
"..\..\build\deployer.exe" test.dpl
if errorlevel 1 exit /b 1
"..\..\build\compare_files.exe" equals-file target.txt expected.txt
if errorlevel 1 exit /b 1
echo PASSED
exit /b 0
