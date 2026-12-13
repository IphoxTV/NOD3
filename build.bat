@echo off
rem NOD3 General C11 compiler - Windows/MSVC build.
rem
rem   build.bat          build build_general\nod3c.exe
rem   build.bat test     build, then run tests\general_regression.py
rem                      if Python is available
rem   build.bat install <prefix>
rem                      build, then copy the self-contained layout
rem                      (bin\nod3c.exe, bin\nod3.bat, std\, include\,
rem                      tools\, examples\general\, demo\logvault\,
rem                      docs\, grammar\, spec/readme files) to
rem                      <prefix>. Same layout as cmake --install /
rem                      make install; see INSTALL.md. Install into
rem                      a clean prefix: copying over an old install
rem                      does not delete dropped files.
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

if /i "%~1"=="install" (
  if "%~2"=="" (
    echo [ERROR] usage: build.bat install ^<prefix^>
    exit /b 2
  )
  set "PREFIX=%~2"
  for %%D in (bin std include tools examples\general demo\logvault docs grammar) do (
    if not exist "%PREFIX%\%%D" mkdir "%PREFIX%\%%D"
    if errorlevel 1 exit /b 1
  )
  copy /y build_general\nod3c.exe "%PREFIX%\bin\" >NUL || exit /b 1
  > "%PREFIX%\bin\nod3.bat" echo @echo off
  >>"%PREFIX%\bin\nod3.bat" echo rem nod3 launcher (installed layout): forwards to tools\nod3.py.
  >>"%PREFIX%\bin\nod3.bat" echo rem Needs Python 3 in PATH as "python". See INSTALL.md.
  >>"%PREFIX%\bin\nod3.bat" echo python "%%~dp0..\tools\nod3.py" %%*
  copy /y std\*.n3 "%PREFIX%\std\" >NUL || exit /b 1
  copy /y std\README.md "%PREFIX%\std\" >NUL || exit /b 1
  copy /y include\*.h "%PREFIX%\include\" >NUL || exit /b 1
  copy /y tools\*.py "%PREFIX%\tools\" >NUL || exit /b 1
  copy /y tools\*.n3 "%PREFIX%\tools\" >NUL || exit /b 1
  for %%F in (README.md INSTALL.md BUILDING.md LLM_SPEC.md LLM_SPEC_CORE.md PACKAGES.md GENERAL_LANGUAGE.md) do (
    copy /y %%F "%PREFIX%\" >NUL || exit /b 1
  )
  xcopy /e /i /y /q examples\general "%PREFIX%\examples\general" >NUL || exit /b 1
  xcopy /e /i /y /q demo\logvault "%PREFIX%\demo\logvault" >NUL || exit /b 1
  if exist "%PREFIX%\demo\logvault\__pycache__" rmdir /s /q "%PREFIX%\demo\logvault\__pycache__"
  if exist "%PREFIX%\demo\logvault\bench-results.json" del /q "%PREFIX%\demo\logvault\bench-results.json"
  xcopy /e /i /y /q docs "%PREFIX%\docs" >NUL || exit /b 1
  copy /y grammar\*.gbnf "%PREFIX%\grammar\" >NUL || exit /b 1
  echo [PASS] Installed NOD3 to %PREFIX% ^(add %PREFIX%\bin to PATH; see INSTALL.md^)
  exit /b 0
)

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
