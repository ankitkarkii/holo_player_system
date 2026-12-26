#!/bin/bash
set -e

cd "$(dirname "$0")"

echo "=========================================="
echo " Holo Player System — Build (Linux/Mac)"
echo "=========================================="

# Check dependencies
if ! command -v cmake &> /dev/null; then
    echo "ERROR: cmake not found. Install it first."
    exit 1
fi
if ! command -v g++ &> /dev/null && ! command -v clang++ &> /dev/null; then
    echo "ERROR: C++ compiler not found."
    exit 1
fi

# Download miniaudio if missing
if [ ! -f "third_party/miniaudio.h" ]; then
    echo "Downloading miniaudio..."
    mkdir -p third_party
    curl -sSL -o third_party/miniaudio.h https://raw.githubusercontent.com/mackron/miniaudio/master/miniaudio.h
    curl -sSL -o third_party/miniaudio.c https://raw.githubusercontent.com/mackron/miniaudio/master/miniaudio.c
    echo "miniaudio downloaded."
fi

# Create build dir
mkdir -p build
cd build

echo "Configuring CMake..."
cmake .. -DCMAKE_BUILD_TYPE=Release

echo "Building..."
cmake --build . --config Release

echo ""
echo "=========================================="
echo " Build complete!"
echo " Executable: ./build/holo_player"
echo "=========================================="