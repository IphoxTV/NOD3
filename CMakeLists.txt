# NOD3 General C11 compiler (nod3c) — portable build.
#
#   cmake -S . -B build
#   cmake --build build            (add --config Release on multi-config
#                                   generators such as Visual Studio)
#   cmake --install build --prefix <dir>
#                                  self-contained layout, see INSTALL.md
#   cpack --config build/CPackConfig.cmake
#                                  prebuilt bundle archive(s) of the
#                                  same layout (zip; +tgz/txz on Unix),
#                                  unsigned, nothing published
#   ctest --test-dir build         (optional, see NOD3_BUILD_TESTS)
#
# This builds only the General C11 compiler from src/nod3c.c. The native
# PE64 backend (src/nod3c_unified_entry.c) is Windows/MSVC-only and is not
# part of this build; see BUILDING.md.

cmake_minimum_required(VERSION 3.16)
project(nod3 C)

# Keep in sync with the --version string in src/nod3c.c; used for
# CPack archive names (tools/nod3_release.py reads it from the
# built binary instead, so it cannot drift there).
set(NOD3_VERSION "2.3.0-rc.7-dev")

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

# Relocatable binary: nod3c links only system libraries today, but
# pin a prefix-relative RPATH (never an absolute build path) so a
# future shipped shared library under lib/ resolves after the
# prefix is moved, on Linux ($ORIGIN) and macOS (@loader_path).
# Windows has no RPATH; DLL lookup is exe-directory based, and the
# real compiler sits next to where its DLLs would ship.
if(APPLE)
  set_target_properties(nod3c PROPERTIES
    MACOSX_RPATH ON
    BUILD_WITH_INSTALL_RPATH TRUE
    INSTALL_RPATH "@loader_path/../.."
    INSTALL_RPATH_USE_LINK_PATH FALSE)
elseif(UNIX)
  set_target_properties(nod3c PROPERTIES
    BUILD_WITH_INSTALL_RPATH TRUE
    INSTALL_RPATH "$ORIGIN/../.."
    INSTALL_RPATH_USE_LINK_PATH FALSE)
endif()

# ---- Install: self-contained, relocatable prefix (INSTALL.md) ----
#   <prefix>/bin/nod3[.bat]    launcher -> ../lib/nod3/tools/nod3.py
#   <prefix>/bin/nod3c[.bat]   forwarder -> ../lib/nod3/bin/nod3c
#   <prefix>/lib/nod3/bin/nod3c[.exe]
#                              the real compiler; std/... imports
#                              resolve exe-relative (<exe>/../std)
#   <prefix>/lib/nod3/std/     standard library (.n3 sources)
#   <prefix>/lib/nod3/include/ runtime headers the generated C
#                              includes ("nod3_general_runtime.h":
#                              manual cc needs -I<prefix>/lib/nod3/include;
#                              tools/nod3.py adds it)
#   <prefix>/lib/nod3/tools/   Python tools; nod3.py's root is
#                              lib/nod3/, where it finds bin/nod3c,
#                              std/ and include/ with no env var
#   <prefix>/lib/nod3/spec/    docs/spec/*.md + LLM_SPEC*.md
#   <prefix>/lib/nod3/demo/logvault/, examples/general/, docs/,
#   grammar/                   (NOD3_INSTALL_EXTRAS=OFF skips these)
#   <prefix>/README.md INSTALL.md BUILDING.md docs/PACKAGES.md
#             docs/GENERAL_LANGUAGE.md LICENSE NOTICE
# No absolute paths are baked in: the prefix can be moved/renamed
# after install (spaces included), and DESTDIR staging works as
# usual. Deliberately not GNUInstallDirs: the lib/nod3 subtree must
# mirror the checkout root for the exe-relative and tools lookups.
# Not shipped: src/, tests/, bench/ (compiler sources and suites;
# the installed compiler is prebuilt and never rebuilt in place),
# tools/playground/ (prebuilt WASM web demo), other examples/
# (historical IR/native corpora). LICENSE (Apache-2.0) and NOTICE
# are installed at the prefix root: redistribution requires them.
# The same layout is produced by Makefile, build.bat and
# tools/nod3_release.py; tests/install_layout.py compares trees.
option(NOD3_INSTALL_EXTRAS
  "Install examples, demo, docs and grammar alongside the compiler" ON)

install(TARGETS nod3c RUNTIME DESTINATION lib/nod3/bin)
install(DIRECTORY std/ DESTINATION lib/nod3/std
        FILES_MATCHING PATTERN "*.n3" PATTERN "README.md")
install(DIRECTORY include/ DESTINATION lib/nod3/include
        FILES_MATCHING PATTERN "*.h")
install(DIRECTORY tools/ DESTINATION lib/nod3/tools
        FILES_MATCHING PATTERN "*.py" PATTERN "*.n3"
        PATTERN "playground" EXCLUDE PATTERN "__pycache__" EXCLUDE)
install(DIRECTORY docs/spec/ DESTINATION lib/nod3/spec
        FILES_MATCHING PATTERN "*.md")
install(FILES LLM_SPEC.md LLM_SPEC_CORE.md DESTINATION lib/nod3/spec)
install(FILES README.md INSTALL.md BUILDING.md docs/PACKAGES.md
              docs/GENERAL_LANGUAGE.md LICENSE NOTICE
        DESTINATION .)
if(NOD3_INSTALL_EXTRAS)
  install(DIRECTORY examples/general/ DESTINATION lib/nod3/examples/general
          PATTERN "__pycache__" EXCLUDE)
  install(DIRECTORY demo/logvault/ DESTINATION lib/nod3/demo/logvault
          PATTERN "__pycache__" EXCLUDE
          PATTERN "bench-results.json" EXCLUDE)
  install(DIRECTORY docs/ DESTINATION lib/nod3/docs
          FILES_MATCHING PATTERN "*.md"
          PATTERN "spec" EXCLUDE)
  install(DIRECTORY grammar/ DESTINATION lib/nod3/grammar
          FILES_MATCHING PATTERN "*.gbnf")
endif()

# bin/ launchers, generated here so no extra source file exists to
# drift from tools/nod3.py. They resolve their own real path, so a
# symlink to them from elsewhere on PATH still finds the prefix.
# Byte-identical to the Makefile / build.bat / nod3_release.py
# launchers (checked by tests/install_layout.py).
if(WIN32)
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/nod3-launcher.bat"
    "@echo off\r\n"
    "rem nod3 launcher (installed layout): forwards to ..\\lib\\nod3\\tools\\nod3.py,\r\n"
    "rem resolved relative to this file (%~dp0); no NOD3_HOME needed.\r\n"
    "rem Needs Python 3 in PATH as \"python\" (or the py launcher).\r\n"
    "where python >NUL 2>&1\r\n"
    "if errorlevel 1 goto :try_py\r\n"
    "python \"%~dp0..\\lib\\nod3\\tools\\nod3.py\" %*\r\n"
    "exit /b %ERRORLEVEL%\r\n"
    ":try_py\r\n"
    "where py >NUL 2>&1\r\n"
    "if errorlevel 1 goto :no_python\r\n"
    "py -3 \"%~dp0..\\lib\\nod3\\tools\\nod3.py\" %*\r\n"
    "exit /b %ERRORLEVEL%\r\n"
    ":no_python\r\n"
    "echo [ERROR] Python 3 not found in PATH; bin\\nod3c.bat works without it. 1>&2\r\n"
    "exit /b 2\r\n")
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/nod3c-forwarder.bat"
    "@echo off\r\n"
    "rem nod3c forwarder (installed layout): the real compiler is\r\n"
    "rem ..\\lib\\nod3\\bin\\nod3c.exe, resolved relative to this\r\n"
    "rem file (%~dp0) so std imports resolve exe-relative with no\r\n"
    "rem NOD3_HOME. No Python needed.\r\n"
    "\"%~dp0..\\lib\\nod3\\bin\\nod3c.exe\" %*\r\n"
    "exit /b %ERRORLEVEL%\r\n")
  # Generated names differ from the installed ones: a build-dir
  # file literally named nod3c would collide with the target.
  install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/nod3-launcher.bat"
          DESTINATION bin RENAME nod3.bat)
  install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/nod3c-forwarder.bat"
          DESTINATION bin RENAME nod3c.bat)
else()
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/nod3-launcher"
    "#!/usr/bin/env python3\n"
    "\"\"\"nod3 launcher (installed layout): forwards to\n"
    "../lib/nod3/tools/nod3.py. Resolves symlinks, so linking this\n"
    "file onto PATH keeps working. Needs Python 3; bin/nod3c alone\n"
    "needs none. See INSTALL.md.\"\"\"\n"
    "import os\n"
    "import sys\n"
    "from pathlib import Path\n"
    "\n"
    "root = Path(__file__).resolve().parent.parent\n"
    "os.execv(sys.executable,\n"
    "         [sys.executable,\n"
    "          str(root / \"lib\" / \"nod3\" / \"tools\" / \"nod3.py\"),\n"
    "          *sys.argv[1:]])\n")
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/nod3c-forwarder"
    "#!/bin/sh\n"
    "# nod3c forwarder (installed layout): the real compiler lives in\n"
    "# ../lib/nod3/bin/ so its exe-relative ../std lookup and\n"
    "# tools/nod3.py root detection work unchanged. Resolves symlinks,\n"
    "# so linking this file onto PATH keeps working. No Python needed.\n"
    "self=$0\n"
    "while [ -L \"$self\" ]; do\n"
    "  dir=$(CDPATH= cd -- \"$(dirname -- \"$self\")\" && pwd)\n"
    "  self=$(readlink \"$self\")\n"
    "  case $self in /*) ;; *) self=$dir/$self ;; esac\n"
    "done\n"
    "dir=$(CDPATH= cd -- \"$(dirname -- \"$self\")\" && pwd)\n"
    "exec \"$dir/../lib/nod3/bin/nod3c\" \"$@\"\n")
  # Generated names differ from the installed ones: a build-dir
  # file literally named nod3c would collide with the target.
  install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/nod3-launcher"
          DESTINATION bin RENAME nod3)
  install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/nod3c-forwarder"
          DESTINATION bin RENAME nod3c)
endif()

# ---- CPack: prebuilt bundle archives of the install layout ----
# Configuration only: running cpack produces local archives, it
# publishes nothing and signs nothing (INSTALL.md). The canonical
# release bundle, with MANIFEST.json + SHA256SUMS and a verified
# smoke test, is tools/nod3_release.py; CPack is the convenience
# archive of the same tree. ZIP everywhere; TGZ/TXZ also on Unix
# (TXZ needs xz at packaging time).
set(CPACK_PACKAGE_NAME "nod3")
set(CPACK_PACKAGE_VERSION "${NOD3_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY
  "NOD3 general C11 compiler, standard library and tools (unsigned prebuilt bundle)")
string(TOLOWER "${CMAKE_SYSTEM_NAME}" NOD3_SYSTEM_LOWER)
string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" NOD3_PROCESSOR_LOWER)
set(CPACK_PACKAGE_FILE_NAME
  "nod3-${NOD3_VERSION}-${NOD3_SYSTEM_LOWER}-${NOD3_PROCESSOR_LOWER}")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "nod3")
set(CPACK_STRIP_FILES TRUE)
if(WIN32)
  set(CPACK_GENERATOR "ZIP")
else()
  set(CPACK_GENERATOR "ZIP;TGZ;TXZ")
endif()
include(CPack)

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
    # via CMake (and Make where available), builds+verifies the
    # prebuilt bundle, then compiles+runs a std/json+std/cli
    # program from the prefix alone, env -i style, including a
    # renamed prefix whose path contains spaces.
    add_test(
      NAME install_layout
      COMMAND ${Python3_EXECUTABLE} tests/install_layout.py
      WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    )
  else()
    message(STATUS "Python3 not found: general_regression test not registered")
  endif()
endif()
