@echo off
setlocal
cd /d "%~dp0"
if exist blocked rmdir /s /q blocked
..\..\build\deployer.exe test.dpl
if not errorlevel 1 goto failed
if not exist blocked\NUL goto failed
rmdir /s /q blocked
echo PASSED
exit /b 0
:failed
if exist blocked rmdir /s /q blocked
echo FAILED
exit /b 1
