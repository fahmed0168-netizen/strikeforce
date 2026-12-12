#!/usr/bin/env bash
# Builds the verification build: same engine and renderer, offscreen EGL context.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${ROOT}/build/linux"
cmake -S "${ROOT}" -B "${BUILD_DIR}" -DCMAKE_BUILD_TYPE=Release
cmake --build "${BUILD_DIR}" -j "$(nproc)"
echo "Verification build: ${BUILD_DIR}/STRIKEFORCE"
