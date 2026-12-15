@echo off
setlocal EnableExtensions DisableDelayedExpansion
rem NOD3 N3TIR55: integrated native tagged PE64 (hash maps, keys, range, GC).
rem No C compiler, assembler or linker needed after unified compiler is built.
rem Usage: BUILD_NOD3_TAGGED_PE_WINDOWS.bat [source.n3] [output.exe]
set "ROOT=%~dp0..\..\"
set "NOD3=%ROOT%build_general\unified\nod3c_unified.exe"
if not exist "%NOD3%" (
  echo [NOD3 tagged] Missing compiler: "%NOD3%"
  echo Build it once with BUILD_NOD3_UNIFIED_WINDOWS.bat
  exit /b 2
)
set "SOURCE=%~1"
if "%SOURCE%"=="" set "SOURCE=%ROOT%examples\general_ir\native_tagged_integrated.n3"
set "OUTPUT=%~2"
if "%OUTPUT%"=="" set "OUTPUT=%ROOT%build_general\unified\nod3_tagged_integrated_demo.exe"
if not exist "%SOURCE%" (
  echo [NOD3 tagged] Source not found: "%SOURCE%"
  exit /b 2
)
"%NOD3%" --ir43-native-tagged "%SOURCE%" "%OUTPUT%"
if errorlevel 1 (
  echo [NOD3 tagged] Rejected by native backend; no output generated.
  exit /b 2
)
echo [NOD3 tagged] Direct Windows PE64: "%OUTPUT%"
exit /b 0
