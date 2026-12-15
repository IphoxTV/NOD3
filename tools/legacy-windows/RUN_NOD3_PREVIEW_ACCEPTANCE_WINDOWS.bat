@echo off
setlocal EnableExtensions
cd /d "%~dp0..\.."
where node.exe >NUL 2>&1
if errorlevel 1 (
 echo [NOD3 public preview NO-GO] Node.js is required to replay acceptance gates.
 exit /b 2
)
echo [NOD3 public preview] Current compiler + public preview (Unicode-safe IR79).
echo [NOD3 public preview] Stable version 1.0 remains NO-GO.
if /I "%~1"=="--verify" (
 call :gate "tests\MACRO_A_R42_RELEASE_READINESS_GATE.test.cjs" || exit /b 21
 exit /b 0
)
call :gate "tests\MACRO_A_R42_UNICODE_FAIL_CLOSED_GATE.test.cjs" || exit /b 11
call :gate "tests\MACRO_A_R42_FILE_CAP_CONTRACT_GATE.test.cjs" || exit /b 27
call :gate "tests\MACRO_A_R42_LEGACY_PE_PARITY_GATE.test.cjs" || exit /b 12
call :gate "tests\MACRO_A_R2D_NATIVE_GENERAL_10_RUNTIME_GATE.test.cjs" || exit /b 13
call :gate "tests\MACRO_A_R42_PREVIEW_PACKAGE_GATE.test.cjs" || exit /b 14
if /I "%~1"=="--quick" (
 call :gate "tests\MACRO_A_R42_RELEASE_READINESS_GATE.test.cjs" || exit /b 22
 echo [NOD3 public preview] PASS quick smoke. Stable 1.0 NO-GO.
 exit /b 0
)
call :gate "tests\MACRO_A_NATIVE_TRY_FILE_R2B2_BOUNDARIES_GATE.test.cjs" || exit /b 15
call :gate "tests\MACRO_A_R3F_PE_IMAGE_INTEGRITY_GATE.test.cjs" || exit /b 16
call :gate "tests\MACRO_A_R3D_IR77_ALL_HELPERS_GATE.test.cjs" || exit /b 17
call :gate "tests\MACRO_A_R3G2_IR79_COMBINED_GATE.test.cjs" || exit /b 18
call :gate "tests\MACRO_A_R3F2_GENERAL_FRAME_MATRIX_GATE.test.cjs" || exit /b 19
call :gate "tests\MACRO_A_R3F2_REAL_PRO_EPILOGUE_GATE.test.cjs" || exit /b 20
call :gate "tests\MACRO_A_R3G3_OOM_BOUNDARY_GATE.test.cjs" || exit /b 23
if /I "%~1"=="--deep" (
 call :gate "tests\MACRO_A_R3G3_NEAR_BUDGET_GATE.test.cjs" || exit /b 24
 call :gate "tests\MACRO_A_NATIVE_AUTO_GC_CFG_GATE.test.cjs" || exit /b 25
)
call :gate "tests\MACRO_A_R42_RELEASE_READINESS_GATE.test.cjs" || exit /b 26
echo [NOD3 public preview] PASS selected acceptance. NOD3 stable 1.0 is NOT released.
echo [NOD3 public preview] See build_general\unified\NOD3_R42_RELEASE_READINESS_MATRIX.json
exit /b 0

:gate
echo.
echo [NOD3 GATE] %~1
node.exe --test "%~1"
if errorlevel 1 (
 echo [NOD3 FAIL] %~1
 exit /b 1
)
exit /b 0
