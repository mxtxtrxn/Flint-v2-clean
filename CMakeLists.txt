cmake_minimum_required(VERSION 3.20)

project(flint LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

find_package(Threads REQUIRED)

add_library(flint_core STATIC
  src/dimacs.cpp
  src/drat.cpp
  src/formula.cpp
  src/generator.cpp
  src/solver.cpp
)
target_include_directories(flint_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(flint_core PUBLIC Threads::Threads)

if(MSVC)
  target_compile_options(flint_core PRIVATE /W4)
else()
  target_compile_options(flint_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(flint src/main.cpp)
target_link_libraries(flint PRIVATE flint_core)

include(CTest)
if(BUILD_TESTING)
  add_executable(flint_tests tests/test_main.cpp)
  target_link_libraries(flint_tests PRIVATE flint_core)
  add_test(NAME flint_tests COMMAND flint_tests)
endif()
