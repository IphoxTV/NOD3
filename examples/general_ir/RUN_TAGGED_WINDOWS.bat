@echo off
setlocal EnableExtensions
for %%I in ("%~dp0..\..") do set "ROOT=%%~fI"
set "NOD3=%ROOT%\build_general\unified\nod3c_unified.exe"
set "OUTPUT=%ROOT%\build_general\unified\general_ir_demo"
if not exist "%NOD3%" (
  echo [ERROR] Build unified compiler first using tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat
  exit /b 2
)
where cl.exe >NUL 2>&1
if errorlevel 1 (
  echo [ERROR] Run from a Visual Studio x64 Developer Command Prompt.
  exit /b 2
)
if not exist "%OUTPUT%" mkdir "%OUTPUT%"
if errorlevel 1 exit /b 2
"%NOD3%" --general-ir "%~dp0gc_cycle.n3" "%OUTPUT%\gc_cycle.c"
if errorlevel 1 exit /b 2
cl /nologo /O2 /std:c11 /I"%ROOT%\include" /Fe:"%OUTPUT%\gc_cycle.exe" "%OUTPUT%\gc_cycle.c" /link /Brepro
if errorlevel 1 exit /b 2
"%OUTPUT%\gc_cycle.exe"
if errorlevel 1 exit /b 2
"%NOD3%" --general-ir "%~dp0fractional_division.n3" "%OUTPUT%\fractional.c"
if errorlevel 1 exit /b 2
cl /nologo /O2 /std:c11 /I"%ROOT%\include" /Fe:"%OUTPUT%\fractional.exe" "%OUTPUT%\fractional.c" /link /Brepro
if errorlevel 1 exit /b 2
"%OUTPUT%\fractional.exe"
exit /b %ERRORLEVEL%
