#!/usr/bin/env bash
set -e
mkdir -p WebBuild
if ! command -v emcc >/dev/null 2>&1; then
  echo "[WebExport] Emscripten (emcc) not found in PATH. Install via: brew install emscripten"
  exit 1
fi
emcc Web/main_web.cpp -O2 -s USE_WEBGL2=1 -s FULL_ES3=1 --shell-file Web/shell.html -o WebBuild/index.html
echo "[WebExport] Built WebBuild/index.html + WebBuild/index.wasm! Run: python3 -m http.server -d WebBuild 8080"
