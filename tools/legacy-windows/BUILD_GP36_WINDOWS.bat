@echo off
setlocal EnableExtensions
cd /d "%~dp0..\.."
where cl.exe >NUL 2>&1
if errorlevel 1 (echo [ERROR] Run in Visual Studio x64 Developer Command Prompt. & exit /b 2)
if not exist "build_general\gp36_ir" mkdir "build_general\gp36_ir"
pushd "build_general\gp36_ir"
cl /nologo /O2 /MT /std:c11 /W4 /WX /wd4456 /wd4702 /I"..\..\include" /Fe:nod3c_gp36.exe "..\..\src\nod3c_gp36_entry.c" "..\..\src\nod3_typed_ir.c" /link /Brepro
if errorlevel 1 (popd & exit /b 10)
popd
echo [PASS] GP36 typed body IR compiler built.
exit /b 0
