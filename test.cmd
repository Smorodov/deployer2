@echo off
setlocal EnableExtensions
cd /d "%~dp0"
set "LOG=test_results.log"
>"%LOG%" echo Deployer 3 - full CTest suite
>>"%LOG%" echo Started: %DATE% %TIME%

cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release -DDEPLOYER_BUILD_TESTS=ON -DDEPLOYER_BUILD_BENCHMARKS=OFF >>"%LOG%" 2>&1
if errorlevel 1 goto failed
cmake --build build --config Release --parallel >>"%LOG%" 2>&1
if errorlevel 1 goto failed
ctest --test-dir build -C Release --output-on-failure >>"%LOG%" 2>&1
if errorlevel 1 goto failed
>>"%LOG%" echo TEST_RESULT=SUCCESS
echo TEST_RESULT=SUCCESS
echo Protocol: %LOG%
exit /b 0

:failed
>>"%LOG%" echo TEST_RESULT=FAILED
echo TEST_RESULT=FAILED
echo See %LOG%
type "%LOG%"
exit /b 1
