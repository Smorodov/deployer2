@echo off
setlocal
cd /d "%~dp0"
"..\..\build\deployer.exe" test.dpl
if errorlevel 1 goto failed
"..\..\build\compare_files.exe" equals-file target.txt expected.txt
if errorlevel 1 goto failed
echo PASSED
exit /b 0
:failed
echo FAILED
exit /b 1
