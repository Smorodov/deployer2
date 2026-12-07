@echo off
setlocal
cd /d "%~dp0"
if exist backup\20260521120009 rmdir /s /q backup\20260521120009
if exist backup\20260521120009 del /q backup\20260521120009
if not exist backup mkdir backup
>test.txt echo ORIGINAL CONTENT
echo blocked>backup\20260521120009
..\..\build\deployer.exe test.dpl
if not errorlevel 1 goto failed
..\..\build\compare_files.exe line-equals test.txt "ORIGINAL CONTENT"
if errorlevel 1 goto failed
 del /q backup\20260521120009
 echo PASSED
 exit /b 0
:failed
 del /q backup\20260521120009 2>nul
 echo FAILED
 exit /b 1
