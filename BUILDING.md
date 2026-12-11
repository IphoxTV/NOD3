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
  declared divergences in `TARGETS.md` (parity corpus:
  `tests/parity/manifest.json`).

## Requirements

- A C11 compiler: GCC or Clang (Linux/macOS), MSVC (Windows).
- Optional: CMake ≥ 3.16, Python 3 (only for the regression test).

## Linux / macOS

With Make:

```sh
make                # or: make CC=clang
make test           # build + tests/general_regression.py (76 checks)
```

With CMake:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Either way you get the compiler at `build_general/nod3c` (Make) or
`build/nod3c` (CMake). Compile and run a NOD3 program:

```sh
./build_general/nod3c --general examples/general/mod_main.n3 build_general/nod3_program.c
cc -O2 -std=c11 -Iinclude build_general/nod3_program.c -lm -o build_general/nod3_program
./build_general/nod3_program
# red 3 distinct 3
```

`bash RUN_GENERAL_LINUX.sh examples/general/mod_main.n3` does the same in
one step (GCC).

## Windows (MSVC)

From a Visual Studio x64 Developer Command Prompt:

```bat
build.bat           :: builds build_general\nod3c.exe
build.bat test      :: also runs the regression, if Python is in PATH
```

Or with CMake:

```bat
cmake -S . -B build -A x64
cmake --build build --config Release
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
`*_unsupported` errors) are in `TARGETS.md`. In the current
development environment there is clang + wasm-ld + Node but no emcc
and no wasi sysroot, so WASM parity is SKIPPED with evidence, not
PASS, until a sysroot is installed.

## Packages (M11)

Offline, hash-verified packages: see `PACKAGES.md`.
`python tools/nod3pkg.py pack|verify|install|list ...` (also
`python tools/nod3.py pkg ...`); programs use `import "pkg:name";`.

## Known limitations (honest list)

- `tests/general_regression.py` rebuilds the compiler itself, using `$CC`
  when set (else the first of cc/gcc/clang/cl in `PATH`). Set `CC` to the
  compiler you want validated — e.g. `CC=clang make test`, or `CC=cl` on
  Windows so MSVC is used even if MinGW is also installed.
- The native PE64 backend is Windows-only, with lower ceilings than
  General (`TARGETS.md`); coverage by zone is in `COVERAGE.md`, the
  1.0 evidence checklist in `RELEASE_GATE.md`.
- General limits include: source ≤ 8 MiB/module, ≤ 1024 functions,
  recursion depth ≤ 256, file reads ≤ 4 MiB, client TCP/HTTP only
  (no server sockets, no TLS), no async/generics, offline packages
  only (no registry, `PACKAGES.md`), and a standard library in
  `std/`. General
  programs using sockets need Winsock on Windows (MSVC: runtime
  pragma; MinGW/Clang: `-lws2_32`, wired in tools/harness).
- Verified so far: CI matrix green at M7 (Linux GCC/Clang, macOS,
  Windows MSVC; parity General 32/32, IR79 31 PASS + 1 declared
  divergence). The M8-M12 batch is verified locally (regression
  76/76, parity General 53/53, native compile ASan/UBSan 53/53) and
  owes one milestone CI run, including Windows native runtime parity
  for the new cases. WASM parity is SKIPPED with evidence (no wasi
  sysroot/emcc), not PASS. ARM is covered by CI configuration only.
