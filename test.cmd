@echo off
setlocal
pushd "%~dp0" || exit /b 1
set "result=1"

where.exe g++.exe >nul 2>nul
if errorlevel 1 (
    if not exist "D:\g++\ucrt64\bin\g++.exe" (
        echo Install MinGW-w64 and add its bin directory to PATH.
        goto finish
    )
    set "PATH=D:\g++\ucrt64\bin;%PATH%"
)

if not exist "build\" mkdir "build"
if not exist "build\" goto finish

call :testStep 1
set "result=%errorlevel%"
if not "%result%"=="0" goto finish
call :testStep 2 src\scene.cpp -lopengl32
set "result=%errorlevel%"
if not "%result%"=="0" goto finish
call :testStep 3 src\scene.cpp -lopengl32
set "result=%errorlevel%"
if not "%result%"=="0" goto finish
call :testStep 4 src\scene.cpp -lopengl32
set "result=%errorlevel%"

:finish
popd
exit /b %result%

:testStep
echo Building step %1 tests...
g++.exe -std=c++17 -O2 -Wall -Wextra -finput-charset=UTF-8 -fexec-charset=UTF-8 ^
    -static -Isrc -o build\Step%1Tests.exe src\tests\step%1.cpp %2 %3
set "result=%errorlevel%"
if not "%result%"=="0" (
    echo Step %1 test build failed with exit code %result%.
    exit /b %result%
)

echo Running step %1 tests...
build\Step%1Tests.exe
set "result=%errorlevel%"
if not "%result%"=="0" echo Step %1 tests failed with exit code %result%.
exit /b %result%
