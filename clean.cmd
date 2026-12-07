@echo off
setlocal EnableExtensions
cd /d "%~dp0"
if exist build rmdir /s /q build
if exist build (
    echo CLEAN_RESULT=FAILED
    exit /b 1
)
echo CLEAN_RESULT=SUCCESS
exit /b 0
