# NOD3 General C11 compiler (nod3c) — portable build.
#
#   cmake -S . -B build
#   cmake --build build            (add --config Release on multi-config
#                                   generators such as Visual Studio)
#   cmake --install build --prefix <dir>
#                                  self-contained layout, see INSTALL.md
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

# ---- Install: self-contained, relocatable prefix (INSTALL.md) ----
# Layout mirrors the checkout root so every existing lookup keeps
# working with no environment variable:
#   <prefix>/bin/nod3c     compiler; std/... imports resolve
#                          exe-relative via <exe>/../std (frontend)
#   <prefix>/bin/nod3      launcher for tools/nod3.py (needs Python 3)
#   <prefix>/std/          standard library (.n3 sources)
#   <prefix>/include/      runtime headers the generated C includes
#                          ("nod3_general_runtime.h": manual cc needs
#                          -I<prefix>/include; tools/nod3.py adds it)
#   <prefix>/tools/        Python tools (nod3.py detects this layout)
#   <prefix>/examples/general/, demo/logvault/, docs/, grammar/,
#   README/INSTALL/BUILDING/LLM_SPEC*/PACKAGES/GENERAL_LANGUAGE
#                          (NOD3_INSTALL_EXTRAS=OFF skips these)
# No absolute paths are baked in: the prefix can be moved/renamed
# after install, and DESTDIR staging works as usual. Deliberately
# not GNUInstallDirs: std/ and include/ must stay siblings of bin/
# for the exe-relative lookup, like GOROOT's bin/+src/ arrangement.
# Not shipped: src/, tests/, bench/ (compiler sources and suites;
# the installed compiler is prebuilt and never rebuilt in place),
# tools/playground/ (prebuilt WASM web demo), other examples/
# (historical IR/native corpora). No license file exists yet, so
# none is installed (RELEASE_GATE.md).
option(NOD3_INSTALL_EXTRAS
  "Install examples, demo, docs and grammar alongside the compiler" ON)

install(TARGETS nod3c RUNTIME DESTINATION bin)
install(DIRECTORY std/ DESTINATION std
        FILES_MATCHING PATTERN "*.n3" PATTERN "README.md")
install(DIRECTORY include/ DESTINATION include
        FILES_MATCHING PATTERN "*.h")
install(DIRECTORY tools/ DESTINATION tools
        FILES_MATCHING PATTERN "*.py" PATTERN "*.n3"
        PATTERN "playground" EXCLUDE PATTERN "__pycache__" EXCLUDE)
install(FILES README.md INSTALL.md BUILDING.md LLM_SPEC.md
              LLM_SPEC_CORE.md PACKAGES.md GENERAL_LANGUAGE.md
        DESTINATION .)
if(NOD3_INSTALL_EXTRAS)
  install(DIRECTORY examples/general/ DESTINATION examples/general
          PATTERN "__pycache__" EXCLUDE)
  install(DIRECTORY demo/logvault/ DESTINATION demo/logvault
          PATTERN "__pycache__" EXCLUDE
          PATTERN "bench-results.json" EXCLUDE)
  install(DIRECTORY docs/ DESTINATION docs
          FILES_MATCHING PATTERN "*.md")
  install(DIRECTORY grammar/ DESTINATION grammar
          FILES_MATCHING PATTERN "*.gbnf")
endif()

# bin/nod3 launcher, generated here so no extra source file exists
# to drift from tools/nod3.py. It resolves its own real path, so a
# symlink to it from elsewhere on PATH still finds the prefix.
if(WIN32)
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/nod3.bat"
    "@echo off\r\n"
    "rem nod3 launcher (installed layout): forwards to tools\\nod3.py.\r\n"
    "rem Needs Python 3 in PATH as \"python\". See INSTALL.md.\r\n"
    "python \"%~dp0..\\tools\\nod3.py\" %*\r\n")
  install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/nod3.bat" DESTINATION bin)
else()
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/nod3"
    "#!/usr/bin/env python3\n"
    "\"\"\"nod3 launcher (installed layout): forwards to ../tools/nod3.py.\n"
    "Resolves symlinks, so linking this file onto PATH keeps working.\n"
    "Needs Python 3; bin/nod3c alone needs none. See INSTALL.md.\"\"\"\n"
    "import os\n"
    "import sys\n"
    "from pathlib import Path\n"
    "\n"
    "root = Path(__file__).resolve().parent.parent\n"
    "os.execv(sys.executable,\n"
    "         [sys.executable, str(root / \"tools\" / \"nod3.py\"), *sys.argv[1:]])\n")
  install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/nod3" DESTINATION bin)
endif()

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
    # Hermetic: copies the tree to a temp dir, builds and installs
    # via CMake (and Make where available), then compiles+runs a
    # std/json+std/cli program from the prefix alone, env -i style.
    add_test(
      NAME install_layout
      COMMAND ${Python3_EXECUTABLE} tests/install_layout.py
      WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    )
  else()
    message(STATUS "Python3 not found: general_regression test not registered")
  endif()
endif()
