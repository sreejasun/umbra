#!/usr/bin/env bash
#
# Build the offline routing engine (the C++ core compiled to WebAssembly) into
# web/offline/umbra-engine.{mjs,wasm}. The web app offers "Offline maps" once
# these files exist.
#
# Usage:
#   scripts/build_wasm.sh            # uses emcmake if on PATH, else the Emscripten Docker image
#
# Needs either Emscripten (https://emscripten.org) or Docker.

set -euo pipefail
cd "$(dirname "$0")/.."

EMSDK_IMAGE="emscripten/emsdk:7.0.5"
BUILD_DIR="build/wasm"
OUT_DIR="web/offline"

build() {
  emcmake cmake -S . -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release "$@"
  cmake --build "$BUILD_DIR" --target umbra_engine
}

if command -v emcmake >/dev/null 2>&1; then
  build "$@"
else
  echo "emcmake not found: building in $EMSDK_IMAGE" >&2
  # A separate build directory inside the container: its paths differ from the host's.
  BUILD_DIR="build/wasm-docker"
  docker run --rm -v "$PWD":/src -w /src -u "$(id -u):$(id -g)" -e HOME=/tmp "$EMSDK_IMAGE" \
    bash -c "$(declare -f build); BUILD_DIR=$BUILD_DIR; build $*"
fi

mkdir -p "$OUT_DIR"
cp "$BUILD_DIR/umbra-engine.mjs" "$BUILD_DIR/umbra-engine.wasm" "$OUT_DIR/"
ls -l "$OUT_DIR"
