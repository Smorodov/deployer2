@echo off
setlocal
cd /d "%~dp0"
"..\..\build\deployer.exe" test.dpl
if not errorlevel 1 goto failed
"..\..\build\compare_files.exe" equals-file target.txt expected.txt
if errorlevel 1 goto failed
if exist "backup\20261205093000" goto failed
echo PASSED
exit /b 0
:failed
echo FAILED
exit /b 1
