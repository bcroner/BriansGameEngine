#!/usr/bin/env bash
set -e
cd "$(dirname "$0")/.."

VERSION="${1:-v1.3.0}"
ARCH="$(uname -m)"
DIST_DIR="dist/${VERSION}"
rm -rf "${DIST_DIR}"
mkdir -p "${DIST_DIR}/macos-${ARCH}" "${DIST_DIR}/webgl2"

echo "[BGE Release] 1/3 Building native macOS (${ARCH}) Release binaries..."
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure

cp build/BriansGameEditor "${DIST_DIR}/macos-${ARCH}/"
cp build/BriansGamePlayer "${DIST_DIR}/macos-${ARCH}/"
[ -f build/bwgf_modeler_subbuild/bwgf_modeler ] && cp build/bwgf_modeler_subbuild/bwgf_modeler "${DIST_DIR}/macos-${ARCH}/" || true
cp -R Sandbox "${DIST_DIR}/macos-${ARCH}/"
cp LICENSE README.md ARCHITECTURE.md "${DIST_DIR}/macos-${ARCH}/"

tar -czf "dist/BriansGameEngine-${VERSION}-macos-${ARCH}.tar.gz" -C "${DIST_DIR}" "macos-${ARCH}"

echo "[BGE Release] 2/3 Building WebAssembly / WebGL2 standalone player..."
./Web/build_web.sh
cp WebBuild/index.html WebBuild/index.js WebBuild/index.wasm WebBuild/index.data "${DIST_DIR}/webgl2/"
(cd "${DIST_DIR}/webgl2" && zip -qr "../../BriansGameEngine-${VERSION}-webgl2.zip" .)

echo "[BGE Release] 3/3 Generating SHA-256 checksums..."
(cd dist && shasum -a 256 "BriansGameEngine-${VERSION}-macos-${ARCH}.tar.gz" "BriansGameEngine-${VERSION}-webgl2.zip" > "SHA256SUMS-${VERSION}.txt")

ls -lh dist/
