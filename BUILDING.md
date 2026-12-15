# Building NOD3

NOD3 has two backends with different portability:

- **General C11** (`nod3c --general programma.n3 programma.c`): the portable
  path. The compiler itself is a single C11 translation unit
  (`src/nod3c.c`) and the generated C11 compiles with GCC, Clang or MSVC.
  This is what the build files below produce.
- **Native PE64 IR79** (`src/nod3c_unified_entry.c`, the
  `BUILD_NOD3_*_WINDOWS.bat` scripts): Windows/MSVC only. It includes
  `windows.h` and does not build on Linux/macOS. It is the official
  native target for the same language, under the lower ceilings and
  declared divergences in `docs/TARGETS.md` (parity corpus:
  `tests/parity/manifest.json`).

## Requirements

- A C11 compiler: GCC or Clang (Linux/macOS), MSVC (Windows).
- Python 3 for the one-command runner below and the test suites.
  Building/using `nod3c` directly needs no Python.
- Optional: CMake ≥ 3.16.

## One command (recommended first run)

From the repository root, with Python 3 and a C11 compiler in PATH:

```sh
python3 tools/nod3.py run examples/general/mod_main.n3
# red 3 distinct 3
```

`tools/nod3.py` builds the compiler into `build_general/` on first
use, caches unchanged programs under `build_general/.cache/`, sets
`NOD3_HOME` so `std/...` imports resolve from any directory, and
adds `-ldl`/`-lws2_32` where a program needs them. There is no
binary release yet, but there is now a self-contained installed
layout built from source (`cmake --install` / `make install
PREFIX=` / `build.bat install <prefix>`): `bin/nod3c` +
`bin/nod3` launcher + `std/` + `include/` + `tools/` in a
relocatable prefix that works from any directory with no
`NOD3_HOME`. Full story, layout and measured sizes: `INSTALL.md`.
Verified 2026-12-13 from a clean copy with no
`build_general/` (Linux, GCC 13.3, Python 3.12), and the
installed layout by `tests/install_layout.py` the same day. The
sections below are the manual equivalents.

## Linux / macOS

With Make:

```sh
make                # or: make CC=clang
make test           # build + tests/general_regression.py (100 checks, verified 2026-12-13)
make install PREFIX=~/.local/nod3   # self-contained prefix, INSTALL.md
make uninstall PREFIX=~/.local/nod3
```

With CMake:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
cmake --install build --prefix ~/.local/nod3   # -DNOD3_INSTALL_EXTRAS=OFF = minimal
```

Either way you get the compiler at `build_general/nod3c` (Make) or
`build/nod3c` (CMake). Compile and run a NOD3 program:

```sh
./build_general/nod3c --general examples/general/mod_main.n3 build_general/nod3_program.c
cc -O2 -std=c11 -Iinclude build_general/nod3_program.c -lm -o build_general/nod3_program
./build_general/nod3_program
# red 3 distinct 3
```

`bash tools/legacy-windows/RUN_GENERAL_LINUX.sh examples/general/mod_main.n3` does the same in
one step (GCC).

M14 capability packs (typed `native fn` declarations, `std/https.n3`,
`std/sqlite.n3`, `std/event.n3`, `std/graphics.n3`, `std/ml.n3` —
see `docs/native.md`, `docs/graphics.md`, `docs/ml.md`) need no
extra build dependency: system libraries (OpenSSL, libsqlite3,
libX11 for the optional graphics window) are loaded
at runtime by declared base name, and absent libraries are defined
errors. The only build note: on Linux with glibc < 2.34, generated C
using a pack carries a `NOD3-LINK: dl` marker and the manual `cc`
line above needs `-ldl` added (`tools/nod3.py` does it for you).

## Windows (MSVC)

From a Visual Studio x64 Developer Command Prompt:

```bat
build.bat           :: builds build_general\nod3c.exe
build.bat test      :: also runs the regression, if Python is in PATH
build.bat install C:\nod3   :: self-contained prefix, INSTALL.md
```

Or with CMake:

```bat
cmake -S . -B build -A x64
cmake --build build --config Release
cmake --install build --config Release --prefix C:\nod3
```

Compile and run a NOD3 program:

```bat
build_general\nod3c.exe --general examples\general\mod_main.n3 build_general\nod3_program.c
cl /nologo /O2 /std:c11 /Iinclude /Fe:build_general\nod3_program.exe build_general\nod3_program.c
build_general\nod3_program.exe
```

## WebAssembly / WASI (M11)

The generated C11 also targets WebAssembly through WASI preview 1.
You need Emscripten **or** clang with a wasi-libc sysroot (wasi-sdk),
plus a runtime (wasmtime, wasmer, or Node.js):

```sh
python tools/nod3.py wasm examples/general/mod_main.n3
# -> build_general/mod_main.wasm
wasmtime run --dir=.::. build_general/mod_main.wasm
# or, with Node: see tests/wasm_parity.py (built-in WASI runner)
python3 tests/wasm_parity.py   # corpus parity, or defined SKIP + evidence
```

Exact manual equivalent with wasi-sdk:

```sh
./build_general/nod3c --general prog.n3 prog.c
/opt/wasi-sdk/bin/clang --target=wasm32-wasip1 \
    --sysroot=/opt/wasi-sdk/share/wasi-sysroot \
    -O2 -std=c11 -Wall -Wextra -Iinclude prog.c -lm -o prog.wasm
wasmtime run --dir=.::. prog.wasm -- args...
```

Or with Emscripten: `emcc -sSTANDALONE_WASM=1 -O2 -std=c11 -Iinclude
prog.c -o prog.wasm`. Detection order and the probe evidence printed
when no toolchain is present live in `tools/wasm_target.py`; the
declared WASI surface limits (no sockets/processes/file lock, defined
`*_unsupported` errors) are in `docs/TARGETS.md`. The build links an
8 MiB stack (wasi-libc's 64 KiB default traps deep recursion).
Verified locally at M13 blocco 3 with wasi-sdk 25.0 downloaded
outside the repo: `WASI_SDK_PATH=<sdk> python3 tests/wasm_parity.py
--require` → 60 PASS / 0 FAIL / 9 declared SKIPPED of 69 under Node WASI
(count aligned 2026-12-13 with `docs/COVERAGE.md`/`docs/RELEASE_GATE.md`;
this file previously said 8).
Without a toolchain installed it is SKIPPED with evidence, not
PASS; WASM is not a CI job yet.

## Packages (M11)

Offline, hash-verified packages: see `docs/PACKAGES.md`.
`python tools/nod3pkg.py pack|verify|install|list ...` (also
`python tools/nod3.py pkg ...`); programs use `import "pkg:name";`.

## Known limitations (honest list)

- `import "std/x.n3"` resolves relative to the importing file, then
  `$NOD3_HOME/std/`, then relative to the compiler executable
  (`<exe>/std/`, `<exe>/../std/`, `<exe>/../../std/`), then `std/` and
  up to `../../../std/` from the working directory. The installed
  layout (`INSTALL.md`) relies on the exe-relative rule
  (`<prefix>/bin/nod3c` + `<prefix>/std/`), so no `NOD3_HOME` is
  needed there; set it only when compiling with a bare `nod3c`
  copied away from both checkout and prefix. The generated C also
  includes `"nod3_general_runtime.h"`: a manual `cc` line needs
  `-I<prefix>/include` (or `-Iinclude` in a checkout);
  `tools/nod3.py` adds it in both layouts.
- `tests/general_regression.py` rebuilds the compiler itself, using `$CC`
  when set (else the first of cc/gcc/clang/cl in `PATH`). Set `CC` to the
  compiler you want validated — e.g. `CC=clang make test`, or `CC=cl` on
  Windows so MSVC is used even if MinGW is also installed.
- The native PE64 backend is Windows-only, with lower ceilings than
  General (`docs/TARGETS.md`); coverage by zone is in `docs/COVERAGE.md`, the
  1.0 evidence checklist in `docs/RELEASE_GATE.md`.
- General limits include: source ≤ 8 MiB/module, ≤ 1024 functions,
  recursion depth ≤ 256, file reads ≤ 4 MiB, TCP client+server and
  HTTP client + web server (no TLS server; HTTPS is client-only),
  no async/await syntax or generics (cooperative tasks instead),
  offline packages
  only (no registry, `docs/PACKAGES.md`), and a standard library in
  `std/`. General
  programs using sockets need Winsock on Windows (MSVC: runtime
  pragma; MinGW/Clang: `-lws2_32`, wired in tools/harness).
- Verified so far: CI run #33 green at head `d97985d`
  (2026-12-13; Linux GCC/Clang and Windows MSVC blocking, macOS
  non-blocking, Windows General-vs-PE64 parity job included).
  The parity corpus has since grown to 74 cases
  (`tests/parity/manifest.json`); historical local evidence
  (regression now 100 checks — `make test` PASS 2026-12-13 from a clean copy; ASan/UBSan native compile, Unicorn PE
  emulator cases, WASM 60 PASS / 0 FAIL / 9 SKIPPED with a
  downloaded wasi-sdk) is recorded in `docs/COVERAGE.md` and
  `docs/RELEASE_GATE.md`. WASM has no CI job yet, ARM is covered by
  CI configuration only, and clean-Windows acceptance is still
  owed (`docs/RELEASE_GATE.md`).
