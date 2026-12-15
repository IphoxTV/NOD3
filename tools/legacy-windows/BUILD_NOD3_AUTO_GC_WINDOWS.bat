@echo off
setlocal EnableExtensions DisableDelayedExpansion
rem N3TIR59 experimental opt-in GC: only parser-verified IR label safepoints.
rem This does not change --ir43-native-tagged or the frozen GP36 compiler.
rem Usage: BUILD_NOD3_AUTO_GC_WINDOWS.bat [source.n3] [output.exe]
set "ROOT=%~dp0..\..\"
set "NOD3=%ROOT%build_general\unified\nod3c_unified.exe"
if not exist "%NOD3%" (
  echo [NOD3 auto-GC] Missing unified compiler: "%NOD3%"
  echo First build with BUILD_NOD3_UNIFIED_WINDOWS.bat
  exit /b 2
)
set "SOURCE=%~1"
if "%SOURCE%"=="" set "SOURCE=%ROOT%examples\general_ir\native_auto_gc_pressure.n3"
set "OUTPUT=%~2"
if "%OUTPUT%"=="" set "OUTPUT=%ROOT%build_general\unified\nod3_auto_gc_demo.exe"
if not exist "%SOURCE%" (
  echo [NOD3 auto-GC] Source not found: "%SOURCE%"
  exit /b 2
)
"%NOD3%" --ir59-native-auto-gc "%SOURCE%" "%OUTPUT%"
if errorlevel 1 (
  echo [NOD3 auto-GC] Compilation rejected; existing target remains unchanged.
  exit /b 2
)
echo [NOD3 auto-GC] EXPERIMENTAL PE64 generated: "%OUTPUT%"
exit /b 0
