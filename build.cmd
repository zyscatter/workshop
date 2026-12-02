@echo off
setlocal
pushd "%~dp0" || exit /b 1

where.exe g++.exe >nul 2>nul
if errorlevel 1 (
    if not exist "D:\g++\ucrt64\bin\g++.exe" (
        echo Install MinGW-w64 and add its bin directory to PATH.
        goto failed
    )
    set "PATH=D:\g++\ucrt64\bin;%PATH%"
)

if not exist "build\" mkdir "build"
if not exist "build\" goto failed

g++.exe -std=c++17 -O2 -Wall -Wextra -finput-charset=UTF-8 -fexec-charset=UTF-8 ^
    -DUNICODE -D_UNICODE -municode -mwindows -static ^
    src\main.cpp src\scene.cpp src\architecture.cpp src\shadow.cpp src\texture.cpp src\viewport_bmp.cpp src\obj.cpp -o build\Workshop.exe ^
    -lglu32 -lopengl32 -lgdi32 -luser32 -lcomdlg32
if errorlevel 1 goto failed

echo Built build\Workshop.exe
popd
exit /b 0

:failed
popd
exit /b 1
