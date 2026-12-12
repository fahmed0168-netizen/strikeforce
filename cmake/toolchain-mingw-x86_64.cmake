# Cross compile STRIKEFORCE for Windows x64 from Linux using llvm-mingw.
# Usage: cmake -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-mingw-x86_64.cmake ..
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

set(SF_MINGW_PREFIX "x86_64-w64-mingw32")
if(DEFINED ENV{SF_LLVM_MINGW_BIN})
    set(SF_MINGW_BIN "$ENV{SF_LLVM_MINGW_BIN}")
else()
    set(SF_MINGW_BIN "/home/sandbox/llvmmingw/bin")
endif()

set(CMAKE_C_COMPILER   "${SF_MINGW_BIN}/${SF_MINGW_PREFIX}-clang")
set(CMAKE_CXX_COMPILER "${SF_MINGW_BIN}/${SF_MINGW_PREFIX}-clang++")
set(CMAKE_RC_COMPILER  "${SF_MINGW_BIN}/${SF_MINGW_PREFIX}-windres")
set(CMAKE_AR           "${SF_MINGW_BIN}/${SF_MINGW_PREFIX}-ar")
set(CMAKE_RANLIB       "${SF_MINGW_BIN}/${SF_MINGW_PREFIX}-ranlib")

# Baseline x86-64 only: no AVX, no AVX2, no SSE4.2 (target hardware is a Core 2 Duo).
set(SF_BASELINE_FLAGS "-march=x86-64 -mno-avx -mno-avx2 -mno-sse4.2")
set(CMAKE_C_FLAGS_INIT   "${SF_BASELINE_FLAGS}")
set(CMAKE_CXX_FLAGS_INIT "${SF_BASELINE_FLAGS}")
# Static runtime: the shipped build must not need any mingw runtime DLL.
set(CMAKE_EXE_LINKER_FLAGS_INIT "-static -static-libgcc")

set(CMAKE_FIND_ROOT_PATH "${SF_MINGW_BIN}/..")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
