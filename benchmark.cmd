@echo off
setlocal EnableExtensions
cd /d "%~dp0"
set "LOG=benchmark_results.log"
>"%LOG%" echo Deployer 3 - performance benchmarks
>>"%LOG%" echo Started: %DATE% %TIME%

cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release -DDEPLOYER_BUILD_TESTS=OFF -DDEPLOYER_BUILD_BENCHMARKS=ON >>"%LOG%" 2>&1
if errorlevel 1 goto failed
cmake --build build --config Release --target filescanner_benchmark patch_search_benchmark --parallel >>"%LOG%" 2>&1
if errorlevel 1 goto failed
"build\filescanner_benchmark.exe" >"filescanner_benchmark.csv" 2>>"%LOG%"
if errorlevel 1 goto failed
"build\patch_search_benchmark.exe" >"patch_search_benchmark.csv" 2>>"%LOG%"
if errorlevel 1 goto failed
>>"%LOG%" echo BENCHMARK_RESULT=SUCCESS
echo BENCHMARK_RESULT=SUCCESS
echo Protocol: %LOG%
echo CSV: filescanner_benchmark.csv, patch_search_benchmark.csv
exit /b 0

:failed
>>"%LOG%" echo BENCHMARK_RESULT=FAILED
echo BENCHMARK_RESULT=FAILED
echo See %LOG%
type "%LOG%"
exit /b 1
