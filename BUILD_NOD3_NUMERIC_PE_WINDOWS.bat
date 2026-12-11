@echo off
setlocal EnableExtensions DisableDelayedExpansion
rem NOD3 N3TIR42: compile a numeric-only NOD3 program to a direct Windows PE64.
rem Does not call MSVC, a C compiler, or a linker.
rem Usage: BUILD_NOD3_NUMERIC_PE_WINDOWS.bat [source.n3] [output.exe]
set "ROOT=%~dp0"
set "NOD3=%ROOT%build_general\unified\nod3c_unified.exe"
if not exist "%NOD3%" (
  echo [NOD3 native-num] Missing unified compiler: "%NOD3%"
  echo Build the compiler once with BUILD_NOD3_UNIFIED_WINDOWS.bat.
  exit /b 2
)
set "SOURCE=%~1"
if "%SOURCE%"=="" set "SOURCE=%ROOT%examples\general_ir\native_num_ieee754.n3"
set "OUTPUT=%~2"
if "%OUTPUT%"=="" set "OUTPUT=%ROOT%build_general\unified\nod3_numeric_demo.exe"
if not exist "%SOURCE%" (
  echo [NOD3 native-num] Source not found: "%SOURCE%"
  exit /b 2
)
"%NOD3%" --ir42-native-num "%SOURCE%" "%OUTPUT%"
if errorlevel 1 (
  echo [NOD3 native-num] Compilation rejected. Existing output is not overwritten.
  exit /b 2
)
echo [NOD3 native-num] Direct Windows PE64 generated: "%OUTPUT%"
exit /b 0
