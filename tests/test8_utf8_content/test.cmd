@echo off
chcp 65001 >nul
echo TEST 8: UTF-8 content with Russian text
if exist hello.txt del hello.txt
..\..\build\deployer.exe test.dpl
if errorlevel 1 exit /b 1
findstr "Пока Мир" hello.txt >nul
if errorlevel 1 exit /b 1
findstr "Goodbye World" hello.txt >nul
if errorlevel 1 exit /b 1
findstr "こんにちは世界" hello.txt >nul
if errorlevel 1 exit /b 1
echo PASSED
exit /b 0