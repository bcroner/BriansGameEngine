#!/usr/bin/env bash
set -e
cd "$(dirname "$0")/.."

if ! command -v emcmake &> /dev/null; then
    if [ -f "$HOME/emsdk/emsdk_env.sh" ]; then
        source "$HOME/emsdk/emsdk_env.sh"
    elif command -v brew &> /dev/null; then
        echo "[BGE] Installing Emscripten via Homebrew..."
        brew install emscripten
    else
        echo "[BGE] Error: emcmake not found. Install Emscripten (brew install emscripten)."
        exit 1
    fi
fi

emcmake cmake -B build-web -DCMAKE_BUILD_TYPE=Release
cmake --build build-web --target BriansGamePlayer -j$(sysctl -n hw.ncpu 2>/dev/null || nproc)
echo "[BGE] Build complete! Run: python3 -m http.server 8080 -d build-web"
