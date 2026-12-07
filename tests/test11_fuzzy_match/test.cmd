@echo off
setlocal
cd /d "%~dp0"
>text.txt echo Helo World and Helllo World
..\..\build\deployer.exe test.dpl
if errorlevel 1 goto failed
..\..\build\compare_files.exe line-equals text.txt "Hello World and Hello World"
if errorlevel 1 goto failed
echo PASSED
exit /b 0
:failed
echo FAILED
exit /b 1
