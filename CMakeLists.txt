cmake_minimum_required(VERSION 3.10)

project(KoThreadPool VERSION 1.0.0)

if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  set(KOTHREADPOOL_IS_TOP_LEVEL ON)
else()
  set(KOTHREADPOOL_IS_TOP_LEVEL OFF)
endif()

include(GNUInstallDirs)
find_package(Threads REQUIRED)

add_library(KoThreadPool INTERFACE)
add_library(KoThreadPool::KoThreadPool ALIAS KoThreadPool)
target_include_directories(KoThreadPool INTERFACE
  $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_features(KoThreadPool INTERFACE cxx_std_17)
target_link_libraries(KoThreadPool INTERFACE Threads::Threads)

option(KOTHREADPOOL_INSTALL "Add the install rules" ${KOTHREADPOOL_IS_TOP_LEVEL})
if(KOTHREADPOOL_INSTALL)
  include(CMakePackageConfigHelpers)
  set(KOTHREADPOOL_CMAKE_DIR ${CMAKE_INSTALL_DATADIR}/cmake/KoThreadPool)

  # The library is header only, so a 64 bit project can use a package installed by a 32 bit one.
  if(NOT CMAKE_VERSION VERSION_LESS 3.14)
    set(KOTHREADPOOL_ARCH_INDEPENDENT ARCH_INDEPENDENT)
  endif()
  write_basic_package_version_file(
    ${PROJECT_BINARY_DIR}/KoThreadPoolConfigVersion.cmake
    COMPATIBILITY SameMajorVersion
    ${KOTHREADPOOL_ARCH_INDEPENDENT})

  install(FILES include/KoThreadPool.hpp DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
  install(TARGETS KoThreadPool EXPORT KoThreadPoolTargets)
  install(EXPORT KoThreadPoolTargets
    NAMESPACE KoThreadPool::
    DESTINATION ${KOTHREADPOOL_CMAKE_DIR})
  install(FILES
    cmake/KoThreadPoolConfig.cmake
    ${PROJECT_BINARY_DIR}/KoThreadPoolConfigVersion.cmake
    DESTINATION ${KOTHREADPOOL_CMAKE_DIR})
endif()

# Another project needs only the target above, not the sample, tests and compiler options below.
if(NOT KOTHREADPOOL_IS_TOP_LEVEL)
  return()
endif()

include_directories(include)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /nologo /W3 /Gy /EHsc")
  set(CMAKE_CXX_FLAGS_DEBUG           " /MTd /ZI /Od ")
  set(CMAKE_CXX_FLAGS_RELEASE         " /MT  /O2 /DNDEBUG ")
  set(CMAKE_CXX_FLAGS_RELWITHDEBINFO  " /MT  /Zi /O2 /Ob1 /DNDEBUG ")
  set(CMAKE_CXX_FLAGS_MINSIZEREL      " /MT  /O1 /Ob1 /DNDEBUG ")
elseif(APPLE OR CMAKE_SYSTEM_NAME MATCHES "Linux")
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -pthread")
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall")
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -g")
endif()

if(MSVC)
  add_definitions(/wd4244 /wd4324)
elseif(APPLE OR CMAKE_SYSTEM_NAME MATCHES "Linux")
  add_definitions(-Wall)
endif()

add_subdirectory(sample)

option(KOTHREADPOOL_BUILD_TESTS "Build unit tests (downloads googletest)" OFF)
if(KOTHREADPOOL_BUILD_TESTS)
  enable_testing()
  add_subdirectory(test)
endif()

option(KOTHREADPOOL_BUILD_BENCHMARKS "Build benchmarks (downloads nanobench)" OFF)
if(KOTHREADPOOL_BUILD_BENCHMARKS)
  add_subdirectory(benchmark)
endif()

