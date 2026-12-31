#!/usr/bin/env bash
# Builds the WebAssembly player into WebBuild/.
#   Web/build_web.sh                   the bundled Arena Wave Shooter and crystal viewer
#   Web/build_web.sh <exported game>   a game folder written by File > Export in the editor
set -euo pipefail
GAME="${1:-}"
[ -n "$GAME" ] && GAME="$(cd "$GAME" && pwd)"
cd "$(dirname "$0")/.."

if ! command -v emcmake > /dev/null; then
    if [ -f "$HOME/emsdk/emsdk_env.sh" ]; then
        # shellcheck disable=SC1091
        source "$HOME/emsdk/emsdk_env.sh"
    else
        echo "[BGE] emcmake not found. Install Emscripten, for example: brew install emscripten" >&2
        exit 1
    fi
fi

emcmake cmake -B build-web -DCMAKE_BUILD_TYPE=Release -DBGE_WEB_GAME="$GAME"
cmake --build build-web --target BriansGamePlayer --parallel

mkdir -p WebBuild
# The page loads its companions by name, so rename the references along with the files.
sed 's/BriansGamePlayer\.js/index.js/g' build-web/BriansGamePlayer.html > WebBuild/index.html
sed -e 's/BriansGamePlayer\.wasm/index.wasm/g' -e 's/BriansGamePlayer\.data/index.data/g' build-web/BriansGamePlayer.js > WebBuild/index.js
cp build-web/BriansGamePlayer.wasm WebBuild/index.wasm
cp build-web/BriansGamePlayer.data WebBuild/index.data
echo "[BGE] Done. Run: python3 -m http.server 8080 -d WebBuild"
