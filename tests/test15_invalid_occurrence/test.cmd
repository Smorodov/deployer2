@echo off
setlocal
cd /d "%~dp0"
if exist generated.txt del /q generated.txt
copy /y target.expected.txt target.txt >nul
"..\..\build\deployer.exe" test.dpl
if not errorlevel 1 goto failed
if exist generated.txt goto failed
"..\..\build\compare_files.exe" equals-file target.txt target.expected.txt
if errorlevel 1 goto failed
if exist "backup\20261206101500" goto failed
echo PASSED
exit /b 0
:failed
echo FAILED
exit /b 1
