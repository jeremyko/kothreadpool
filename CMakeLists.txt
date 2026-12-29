cmake_minimum_required(VERSION 3.10)

project(KoThreadPool)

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

