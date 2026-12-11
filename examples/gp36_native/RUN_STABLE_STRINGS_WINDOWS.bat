@echo off
setlocal
cd /d "%~dp0"
set "APP=..\..\build_general\gp36_ir\stable_strings.exe"
if not exist "%APP%" set "APP=..\..\bin\stable_strings.exe"
if not exist "%APP%" (
 echo [ERROR] GP36 example EXE missing.
 exit /b 2
)
"%APP%"
exit /b %errorlevel%
