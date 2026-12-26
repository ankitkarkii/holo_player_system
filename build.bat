@echo off
cd /d "%~dp0"

echo ==========================================
echo  Holo Player System — Build (Windows)
echo ==========================================

:: Check for cmake
where cmake >nul 2>&1
if %errorlevel% neq 0 (
    echo ERROR: cmake not found. Install from https://cmake.org/download/
    pause
    exit /b 1
)

:: Check for miniaudio
if not exist "third_party\miniaudio.h" (
    echo.
    echo WARNING: third_party\miniaudio.h not found!
    echo Downloading miniaudio...
    powershell -Command "Invoke-WebRequest -Uri 'https://raw.githubusercontent.com/mackron/miniaudio/master/miniaudio.h' -OutFile 'third_party\miniaudio.h'"
    powershell -Command "Invoke-WebRequest -Uri 'https://raw.githubusercontent.com/mackron/miniaudio/master/miniaudio.c' -OutFile 'third_party\miniaudio.c'"
    if exist "third_party\miniaudio.h" (
        echo miniaudio downloaded successfully.
    ) else (
        echo ERROR: Could not download miniaudio. Download manually from:
        echo   https://github.com/mackron/miniaudio
        echo Place miniaudio.h and miniaudio.c in third_party/
        pause
        exit /b 1
    )
)

:: Create build dir
if not exist "build" mkdir build

cd build

:: Configure
echo.
echo Configuring CMake...
cmake .. -G "Visual Studio 17 2022" -A x64 -DCMAKE_BUILD_TYPE=Release
if %errorlevel% neq 0 (
    echo ERROR: CMake configure failed
    pause
    exit /b 1
)

:: Build
echo.
echo Building...
cmake --build . --config Release
if %errorlevel% neq 0 (
    echo ERROR: Build failed
    pause
    exit /b 1
)

echo.
echo ==========================================
echo  Build complete!
echo  Executable: build\Release\holo_player.exe
echo ==========================================
pause