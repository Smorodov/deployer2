@echo off
chcp 65001 >nul
echo TEST 8: UTF-8 content with Russian text
if exist hello.txt del hello.txt
..\..\build\deployer.exe test.dpl
