#!/usr/bin/env bash
# Cross compiles the Windows x64 build from Linux with llvm-mingw.
# The produced executable statically links the C++ runtime, so the shipped zip
# needs no extra DLLs.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${ROOT}/build/windows"
export SF_LLVM_MINGW_BIN="${SF_LLVM_MINGW_BIN:-/home/sandbox/llvmmingw/bin}"
export PATH="${SF_LLVM_MINGW_BIN}:${PATH}"

cmake -S "${ROOT}" -B "${BUILD_DIR}" \
      -DCMAKE_TOOLCHAIN_FILE="${ROOT}/cmake/toolchain-mingw-x86_64.cmake" \
      -DCMAKE_BUILD_TYPE=Release \
      -DSF_BUILD_TESTS=OFF \
      -DSF_ALLOW_DISK_SHADERS=OFF
cmake --build "${BUILD_DIR}" -j "$(nproc)"
echo "Windows build: ${BUILD_DIR}/STRIKEFORCE.exe"
