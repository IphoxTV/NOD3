@echo off
rem NOD3 General C11 compiler - Windows/MSVC build.
rem
rem   build.bat          build build_general\nod3c.exe
rem   build.bat test     build, then run tests\general_regression.py
rem                      if Python is available
rem
rem Run from a Visual Studio x64 Developer Command Prompt (cl.exe in PATH).
rem The regression rebuilds the compiler itself; CC=cl forces it to use
rem MSVC instead of any gcc/clang that may also be in PATH.
rem See BUILDING.md.

setlocal EnableExtensions
cd /d "%~dp0"

where cl.exe >NUL 2>&1
if errorlevel 1 (
  echo [ERROR] cl.exe not found. Run from a Visual Studio x64 Developer Command Prompt.
  exit /b 2
)

if not exist "build_general" mkdir "build_general"

cl /nologo /O2 /std:c11 /W4 /Iinclude /Fe:build_general\nod3c.exe src\nod3c.c
if errorlevel 1 (
  echo [FAIL] MSVC build of nod3c failed.
  exit /b 1
)
echo [PASS] Built build_general\nod3c.exe

if /i "%~1"=="test" (
  where python >NUL 2>&1
  if errorlevel 1 (
    echo [SKIP] Python not found in PATH; regression test not run.
  ) else (
    set CC=cl
    python tests\general_regression.py
    if errorlevel 1 exit /b 1
  )
)

exit /b 0
