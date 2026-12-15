@echo off
setlocal EnableExtensions
cd /d "%~dp0..\.."
where cl.exe >NUL 2>&1
if errorlevel 1 (echo [ERROR] Run from Visual Studio x64 Developer Command Prompt. & exit /b 2)
if not exist "build_general\unified" mkdir "build_general\unified"
pushd "build_general\unified"
cl /nologo /O2 /MT /std:c11 /W4 /WX /wd4456 /wd4702 /I"..\..\include" /Fe:nod3c_unified.exe "..\..\src\nod3c_unified_entry.c" "..\..\src\nod3_typed_ir.c" /link /Brepro
if errorlevel 1 (popd & exit /b 10)
popd
echo [PASS] NOD3 unified IR dual backend compiler built; GP36 baseline untouched.
exit /b 0
