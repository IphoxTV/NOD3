@echo off
setlocal EnableExtensions
for %%I in ("%~dp0..\..") do set "ROOT=%%~fI"
set "COMPILER=%ROOT%\build_general\unified\nod3c_unified.exe"
set "DEMO=%ROOT%\build_general\unified\typed_control_demo"
if not exist "%COMPILER%" (
  echo [ERROR] Missing typed-control compiler. Run tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat from x64 VS Developer Prompt.
  exit /b 2
)
if not exist "%DEMO%" mkdir "%DEMO%"
if errorlevel 1 exit /b 2
pushd "%DEMO%"
"%COMPILER%" --ir36-native "%~dp0control.n3" "%CD%\control.exe"
if errorlevel 1 (popd & exit /b 2)
"%CD%\control.exe"
set "CODE=%ERRORLEVEL%"
popd
exit /b %CODE%
