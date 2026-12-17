cmake_minimum_required(VERSION 3.16)
project(ForkBench VERSION 1.0.0 LANGUAGES CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "ForkBench builds for 64-bit only.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(forkbench
    src/main.cpp
    src/console.cpp
    src/smbios.cpp
    src/collect.cpp
    src/collect_cpu.cpp
    src/collect_gpu.cpp
    src/collect_memory.cpp
    src/collect_storage.cpp
    src/collect_os.cpp
    src/simd.cpp
    src/bench_cpu.cpp
    src/bench_memory.cpp
    src/bench_gpu.cpp
    src/bench_storage.cpp
    src/score.cpp
    src/report.cpp
    src/selftest.cpp
)

target_include_directories(forkbench PRIVATE src)
target_compile_definitions(forkbench PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    UNICODE
    _UNICODE
    _WIN32_WINNT=0x0A00
    PSAPI_VERSION=1
)

if(MINGW OR CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(forkbench PRIVATE -O3 -Wall -Wextra -Wno-unused-parameter -fno-fast-math)
    target_link_options(forkbench PRIVATE -static -static-libgcc -static-libstdc++)
endif()

target_link_libraries(forkbench PRIVATE
    d3d11
    dxgi
    d3dcompiler_47
    powrprof
    ole32
    advapi32
    psapi
    user32
)

set_target_properties(forkbench PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
