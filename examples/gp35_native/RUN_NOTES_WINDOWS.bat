@echo off
setlocal
cd /d "%~dp0"
set "APP=..\..\build_general\gp35_ir\notes_gp35.exe"
if not exist "%APP%" set "APP=..\..\bin\notes_gp35.exe"
if not exist "%APP%" (
  echo [ERROR] GP35 Notes executable missing.
  exit /b 2
)
"%APP%"
exit /b %errorlevel%
