# Building NOD3

NOD3 has two backends with different portability:

- **General C11** (`nod3c --general programma.n3 programma.c`): the portable
  path. The compiler itself is a single C11 translation unit
  (`src/nod3c.c`) and the generated C11 compiles with GCC, Clang or MSVC.
  This is what the build files below produce.
- **Native PE64** (`src/nod3c_unified_entry.c`, the `BUILD_NOD3_*_WINDOWS.bat`
  scripts): Windows/MSVC only. It includes `windows.h` and does not build on
  Linux/macOS. It also accepts a typed subset of the language, not the full
  General semantics.

## Requirements

- A C11 compiler: GCC or Clang (Linux/macOS), MSVC (Windows).
- Optional: CMake ≥ 3.16, Python 3 (only for the regression test).

## Linux / macOS

With Make:

```sh
make                # or: make CC=clang
make test           # build + tests/general_regression.py (49 checks)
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

## Known limitations (honest list)

- `tests/general_regression.py` rebuilds the compiler itself, using `$CC`
  when set (else the first of cc/gcc/clang/cl in `PATH`). Set `CC` to the
  compiler you want validated — e.g. `CC=clang make test`, or `CC=cl` on
  Windows so MSVC is used even if MinGW is also installed.
- The native PE64 backend is Windows-only and covers a subset of General.
- General limits include: source ≤ 512 KiB/module, ≤ 128 functions,
  recursion depth ≤ 256, file reads ≤ 4 MiB, no networking/async/closures/
  generics/package manager yet, and a minimal standard library (`std/`).
- Verified so far: Linux/GCC (regression 49/49) and Windows/MSVC by the
  author. macOS/Clang and ARM are covered by CI configuration but were not
  yet verified on real hardware when this file was written.
