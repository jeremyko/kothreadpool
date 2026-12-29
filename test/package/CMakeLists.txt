cmake_minimum_required(VERSION 3.10)

# Builds the sample with the installed package. Used by .github/workflows/ci.yml
project(KoThreadPoolPackageTest CXX)

find_package(KoThreadPool REQUIRED)

add_executable(simple_test ../../sample/simple_test.cpp)
target_link_libraries(simple_test PRIVATE KoThreadPool::KoThreadPool)
