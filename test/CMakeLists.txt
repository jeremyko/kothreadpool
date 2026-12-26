cmake_minimum_required(VERSION 3.16) # required by googletest

include(FetchContent)

set(BUILD_GMOCK   OFF CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)

# The top level CMakeLists.txt uses the static runtime (/MT, /MTd). googletest must match.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

FetchContent_Declare(
  googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG        v1.17.0
  GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(googletest)

add_executable(kothreadpool_test kothreadpool_test.cpp)
target_link_libraries(kothreadpool_test PRIVATE GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(kothreadpool_test PROPERTIES TIMEOUT 60)
