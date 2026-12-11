# NOD3 General C11 compiler (nod3c) — portable build.
#
#   cmake -S . -B build
#   cmake --build build            (add --config Release on multi-config
#                                   generators such as Visual Studio)
#   ctest --test-dir build         (optional, see NOD3_BUILD_TESTS)
#
# This builds only the General C11 compiler from src/nod3c.c. The native
# PE64 backend (src/nod3c_unified_entry.c) is Windows/MSVC-only and is not
# part of this build; see BUILDING.md.

cmake_minimum_required(VERSION 3.16)
project(nod3 C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(NOD3_WERROR "Treat compiler warnings as errors" OFF)
option(NOD3_BUILD_TESTS "Register the General regression test with CTest" ON)

add_executable(nod3c src/nod3c.c)
target_include_directories(nod3c PRIVATE include)

if(MSVC)
  target_compile_options(nod3c PRIVATE /W4)
  if(NOD3_WERROR)
    target_compile_options(nod3c PRIVATE /WX)
  endif()
  # MSVC needs no separate math library.
else()
  target_compile_options(nod3c PRIVATE -Wall -Wextra)
  if(NOD3_WERROR)
    target_compile_options(nod3c PRIVATE -Werror)
  endif()
  find_library(NOD3_MATH_LIBRARY m)
  if(NOD3_MATH_LIBRARY)
    target_link_libraries(nod3c PRIVATE ${NOD3_MATH_LIBRARY})
  endif()
endif()

install(TARGETS nod3c RUNTIME DESTINATION bin)

if(NOD3_BUILD_TESTS)
  enable_testing()
  find_package(Python3 COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    # NOTE: tests/general_regression.py rebuilds build_general/nod3c itself,
    # using $CC if set (else cc/gcc/clang/cl). Set CC to the same compiler
    # as this build if you want the regression to validate that compiler.
    add_test(
      NAME general_regression
      COMMAND ${Python3_EXECUTABLE} tests/general_regression.py
      WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    )
  else()
    message(STATUS "Python3 not found: general_regression test not registered")
  endif()
endif()
