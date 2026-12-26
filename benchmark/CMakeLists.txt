cmake_minimum_required(VERSION 3.14) # required by FetchContent_MakeAvailable

# Set these to measure another library under the same conditions. See README.md
set(KOTHREADPOOL_BENCHMARK_ADAPTER "${CMAKE_CURRENT_SOURCE_DIR}/pool_adapter.hpp"
    CACHE FILEPATH "Header that defines struct Pool")
set(KOTHREADPOOL_BENCHMARK_INCLUDE_DIRS "" CACHE STRING "Additional include directories")
set(KOTHREADPOOL_BENCHMARK_CXX_STANDARD 17 CACHE STRING "C++ standard of the benchmark")

if(MSVC)
  # The top level CMakeLists.txt sets /O3, which MSVC ignores.
  set(CMAKE_CXX_FLAGS_RELEASE "/MT /O2 /DNDEBUG")
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
FetchContent_Declare(
  nanobench
  GIT_REPOSITORY https://github.com/martinus/nanobench.git
  GIT_TAG        v4.3.11
  GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(nanobench)

add_executable(kothreadpool_benchmark benchmark.cpp)
target_link_libraries(kothreadpool_benchmark PRIVATE nanobench)
target_include_directories(kothreadpool_benchmark PRIVATE ${KOTHREADPOOL_BENCHMARK_INCLUDE_DIRS})
target_compile_definitions(kothreadpool_benchmark PRIVATE
  KOTHREADPOOL_BENCHMARK_ADAPTER="${KOTHREADPOOL_BENCHMARK_ADAPTER}")
set_target_properties(kothreadpool_benchmark PROPERTIES
  CXX_STANDARD ${KOTHREADPOOL_BENCHMARK_CXX_STANDARD})
