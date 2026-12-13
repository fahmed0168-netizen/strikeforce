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
# A build that cannot name itself is not shippable: the executable has to carry
# the version CMakeLists.txt says it is, not the version we remember building.
VERSION="$(sed -n 's/^project(Strikeforce VERSION \([0-9.]*\) .*/\1/p' "${ROOT}/CMakeLists.txt")"
if [ -z "${VERSION}" ]; then
    echo "could not read the project version from CMakeLists.txt" >&2
    exit 1
fi
# grep reads the binary directly: piping strings into grep -q closes the pipe
# early, and pipefail would then fail the check on a good build.
if ! LC_ALL=C grep -aqF -- "STRIKEFORCE v${VERSION}" "${BUILD_DIR}/STRIKEFORCE.exe"; then
    echo "the built executable does not report version ${VERSION}" >&2
    exit 1
fi
echo "Windows build: ${BUILD_DIR}/STRIKEFORCE.exe (reports v${VERSION})"
