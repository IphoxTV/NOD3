@echo off
rem NOD3 General C11 compiler - Windows/MSVC build and install.
rem
rem   build.bat                    build build_general\nod3c.exe
rem   build.bat test               build, then run
rem                                tests\general_regression.py if
rem                                Python is available
rem   build.bat install <prefix>   build, then install the
rem                                self-contained relocatable layout
rem                                to <prefix> (quote it if it
rem                                contains spaces):
rem                                  <prefix>\bin\nod3.bat
rem                                  <prefix>\bin\nod3c.bat
rem                                  <prefix>\lib\nod3\bin\nod3c.exe
rem                                  <prefix>\lib\nod3\{std,include,
rem                                    tools,spec,demo,examples,
rem                                    docs,grammar}
rem                                  <prefix>\README.md etc.
rem                                Same layout as cmake --install,
rem                                make install and the prebuilt
rem                                bundle; see INSTALL.md. The
rem                                launchers resolve everything
rem                                relative to themselves (%~dp0),
rem                                so no NOD3_HOME is needed and the
rem                                prefix can be moved or renamed.
rem                                Re-running install over the same
rem                                prefix is idempotent; it does not
rem                                delete files a newer version
rem                                dropped, so prefer a clean prefix.
rem
rem Exit codes: 0 ok, 1 build/install step failed, 2 usage error
rem (unknown argument, missing prefix, prefix is the checkout,
rem cl.exe not found).
rem
rem Run from a Visual Studio x64 Developer Command Prompt (cl.exe
rem in PATH). The regression rebuilds the compiler itself; CC=cl
rem forces it to use MSVC instead of any gcc/clang also in PATH.
rem See BUILDING.md.

setlocal EnableExtensions
cd /d "%~dp0"
if errorlevel 1 (
  echo [ERROR] cannot enter the checkout directory "%~dp0".
  exit /b 1
)

rem ---- argument parsing (defined errors, no silent ignores) ----
set "ACTION=build"
set "PREFIX="
if "%~1"=="" goto :args_done
if /i "%~1"=="test" set "ACTION=test"
if /i "%~1"=="test" goto :args_done
if /i "%~1"=="install" set "ACTION=install"
if /i "%~1"=="install" goto :args_install
echo [ERROR] unknown argument "%~1". Usage: build.bat [test ^| install ^<prefix^>]
exit /b 2
:args_install
if "%~2"=="" (
  echo [ERROR] usage: build.bat install ^<prefix^>
  exit /b 2
)
if not "%~3"=="" (
  echo [ERROR] unexpected extra argument "%~3". Quote the prefix if it contains spaces.
  exit /b 2
)
set "PREFIX=%~2"
:args_done
if not "%ACTION%"=="test" goto :args_checked
if not "%~2"=="" (
  echo [ERROR] unexpected extra argument "%~2". Usage: build.bat test
  exit /b 2
)
:args_checked

where cl.exe >NUL 2>&1
if errorlevel 1 (
  echo [ERROR] cl.exe not found. Run from a Visual Studio x64 Developer Command Prompt.
  exit /b 2
)

if not exist "build_general" mkdir "build_general"
if errorlevel 1 (
  echo [ERROR] cannot create build_general directory.
  exit /b 1
)

cl /nologo /O2 /std:c11 /W4 /Iinclude /Fe:build_general\nod3c.exe src\nod3c.c
if errorlevel 1 (
  echo [FAIL] MSVC build of nod3c failed.
  exit /b 1
)
echo [PASS] Built build_general\nod3c.exe

if "%ACTION%"=="install" goto :install
if "%ACTION%"=="test" goto :test
exit /b 0

:test
where python >NUL 2>&1
if errorlevel 1 (
  echo [SKIP] Python not found in PATH; regression test not run.
  exit /b 0
)
set CC=cl
python tests\general_regression.py
if errorlevel 1 exit /b 1
exit /b 0

:install
rem Resolve to an absolute path (relative prefixes and trailing
rem backslashes normalised); quoting keeps spaces intact.
for %%I in ("%PREFIX%") do set "PREFIX=%%~fI"
rem Refuse installing into the checkout itself: tools\nod3.py
rem would see src\ next to bin\ and stay in checkout mode.
set "SRC_DIR=%~dp0"
if "%SRC_DIR:~-1%"=="\" set "SRC_DIR=%SRC_DIR:~0,-1%"
if /i "%PREFIX%"=="%SRC_DIR%" (
  echo [ERROR] prefix "%PREFIX%" is the checkout itself; choose another directory.
  exit /b 2
)
set "LIB=%PREFIX%\lib\nod3"
for %%D in ("bin" "lib\nod3\bin" "lib\nod3\std" "lib\nod3\include" "lib\nod3\tools" "lib\nod3\spec" "lib\nod3\examples\general" "lib\nod3\demo\logvault" "lib\nod3\docs" "lib\nod3\grammar") do (
  if not exist "%PREFIX%\%%~D" mkdir "%PREFIX%\%%~D"
  if errorlevel 1 (
    echo [ERROR] cannot create directory "%PREFIX%\%%~D".
    exit /b 1
  )
)

copy /y "build_general\nod3c.exe" "%LIB%\bin\" >NUL
if errorlevel 1 goto :copy_failed

rem bin\nod3.bat launcher: finds tools\nod3.py relative to itself.
> "%PREFIX%\bin\nod3.bat" echo @echo off
>>"%PREFIX%\bin\nod3.bat" echo rem nod3 launcher (installed layout): forwards to ..\lib\nod3\tools\nod3.py,
>>"%PREFIX%\bin\nod3.bat" echo rem resolved relative to this file (%%~dp0); no NOD3_HOME needed.
>>"%PREFIX%\bin\nod3.bat" echo rem Needs Python 3 in PATH as "python" (or the py launcher).
>>"%PREFIX%\bin\nod3.bat" echo where python ^>NUL 2^>^&1
>>"%PREFIX%\bin\nod3.bat" echo if errorlevel 1 goto :try_py
>>"%PREFIX%\bin\nod3.bat" echo python "%%~dp0..\lib\nod3\tools\nod3.py" %%*
>>"%PREFIX%\bin\nod3.bat" echo exit /b %%ERRORLEVEL%%
>>"%PREFIX%\bin\nod3.bat" echo :try_py
>>"%PREFIX%\bin\nod3.bat" echo where py ^>NUL 2^>^&1
>>"%PREFIX%\bin\nod3.bat" echo if errorlevel 1 goto :no_python
>>"%PREFIX%\bin\nod3.bat" echo py -3 "%%~dp0..\lib\nod3\tools\nod3.py" %%*
>>"%PREFIX%\bin\nod3.bat" echo exit /b %%ERRORLEVEL%%
>>"%PREFIX%\bin\nod3.bat" echo :no_python
>>"%PREFIX%\bin\nod3.bat" echo echo [ERROR] Python 3 not found in PATH; bin\nod3c.bat works without it. 1^>^&2
>>"%PREFIX%\bin\nod3.bat" echo exit /b 2
if errorlevel 1 goto :copy_failed

rem bin\nod3c.bat forwarder: real compiler in lib\nod3\bin, so its
rem exe-relative ..\std lookup works with no NOD3_HOME.
> "%PREFIX%\bin\nod3c.bat" echo @echo off
>>"%PREFIX%\bin\nod3c.bat" echo rem nod3c forwarder (installed layout): the real compiler is
>>"%PREFIX%\bin\nod3c.bat" echo rem ..\lib\nod3\bin\nod3c.exe, resolved relative to this
>>"%PREFIX%\bin\nod3c.bat" echo rem file (%%~dp0) so std imports resolve exe-relative with no
>>"%PREFIX%\bin\nod3c.bat" echo rem NOD3_HOME. No Python needed.
>>"%PREFIX%\bin\nod3c.bat" echo "%%~dp0..\lib\nod3\bin\nod3c.exe" %%*
>>"%PREFIX%\bin\nod3c.bat" echo exit /b %%ERRORLEVEL%%
if errorlevel 1 goto :copy_failed

copy /y "std\*.n3" "%LIB%\std\" >NUL
if errorlevel 1 goto :copy_failed
copy /y "std\README.md" "%LIB%\std\" >NUL
if errorlevel 1 goto :copy_failed
copy /y "include\*.h" "%LIB%\include\" >NUL
if errorlevel 1 goto :copy_failed
copy /y "tools\*.py" "%LIB%\tools\" >NUL
if errorlevel 1 goto :copy_failed
copy /y "tools\*.n3" "%LIB%\tools\" >NUL
if errorlevel 1 goto :copy_failed
copy /y "docs\spec\*.md" "%LIB%\spec\" >NUL
if errorlevel 1 goto :copy_failed
copy /y "LLM_SPEC.md" "%LIB%\spec\" >NUL
if errorlevel 1 goto :copy_failed
copy /y "LLM_SPEC_CORE.md" "%LIB%\spec\" >NUL
if errorlevel 1 goto :copy_failed
copy /y "docs\*.md" "%LIB%\docs\" >NUL
if errorlevel 1 goto :copy_failed
copy /y "grammar\*.gbnf" "%LIB%\grammar\" >NUL
if errorlevel 1 goto :copy_failed
for %%F in (README.md INSTALL.md BUILDING.md PACKAGES.md GENERAL_LANGUAGE.md) do (
  copy /y "%%F" "%PREFIX%\" >NUL
  if errorlevel 1 goto :copy_failed
)
xcopy /e /i /y /q "examples\general" "%LIB%\examples\general" >NUL
if errorlevel 1 goto :copy_failed
xcopy /e /i /y /q "demo\logvault" "%LIB%\demo\logvault" >NUL
if errorlevel 1 goto :copy_failed
if exist "%LIB%\demo\logvault\__pycache__" rmdir /s /q "%LIB%\demo\logvault\__pycache__"
if exist "%LIB%\demo\logvault\bench-results.json" del /q "%LIB%\demo\logvault\bench-results.json"
if exist "%LIB%\examples\general\__pycache__" rmdir /s /q "%LIB%\examples\general\__pycache__"

rem Verify the installed chain end to end before claiming success:
rem forwarder -> real compiler, and the std tree it resolves.
call "%PREFIX%\bin\nod3c.bat" --version >NUL
if errorlevel 1 (
  echo [ERROR] installed bin\nod3c.bat --version failed.
  exit /b 1
)
if not exist "%LIB%\std\json.n3" (
  echo [ERROR] installed std tree incomplete: "%LIB%\std\json.n3" missing.
  exit /b 1
)
if not exist "%LIB%\include\nod3_general_runtime.h" (
  echo [ERROR] installed include tree incomplete.
  exit /b 1
)
echo [PASS] Installed NOD3 to "%PREFIX%" (add "%PREFIX%\bin" to PATH; see INSTALL.md)
exit /b 0

:copy_failed
echo [ERROR] install copy step failed for prefix "%PREFIX%".
exit /b 1
