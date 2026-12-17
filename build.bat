@echo off
setlocal
cd /d "%~dp0"
where cmake >nul 2>&1 || (echo CMake was not found on PATH.& exit /b 1)
where g++ >nul 2>&1 || (echo g++ was not found on PATH.& exit /b 1)
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
if errorlevel 1 exit /b 1
cmake --build build --parallel
if errorlevel 1 exit /b 1
echo.
echo Built build\forkbench.exe
exit /b 0
