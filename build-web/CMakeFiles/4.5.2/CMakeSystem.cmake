set(CMAKE_HOST_SYSTEM "Darwin-25.5.0")
set(CMAKE_HOST_SYSTEM_NAME "Darwin")
set(CMAKE_HOST_SYSTEM_VERSION "25.5.0")
set(CMAKE_HOST_SYSTEM_PROCESSOR "arm64")

set(_CMAKE_INPUT_TOOLCHAIN_FILE [==[/opt/homebrew/Cellar/emscripten/7.0.5/libexec/cmake/Modules/Platform/Emscripten.cmake]==])
set(_CMAKE_SYSTEM_TOOLCHAIN_FILE "/opt/homebrew/Cellar/emscripten/7.0.5/libexec/cmake/Modules/Platform/Emscripten.cmake")
include("${_CMAKE_SYSTEM_TOOLCHAIN_FILE}")

set(CMAKE_SYSTEM "Emscripten-1")
set(CMAKE_SYSTEM_NAME "Emscripten")
set(CMAKE_SYSTEM_VERSION "1")
set(CMAKE_SYSTEM_PROCESSOR "x86")

set(CMAKE_CROSSCOMPILING "TRUE")

set(CMAKE_SYSTEM_LOADED 1)
