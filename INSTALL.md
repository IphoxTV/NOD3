# Installing NOD3

There is **no binary release and no package-manager install yet**
(no license file either — see `RELEASE_GATE.md`). What exists now
is a self-contained **installed layout built from source**: you
compile the compiler once with your C compiler and install it,
with the standard library, runtime headers and tools, into a
prefix you choose. After that, NOD3 works from any directory with
no environment variable set, and the prefix can be moved or
renamed. Running straight from a checkout also still works
(last section).

## Requirements

- A C11 compiler in PATH: `cc`/`gcc`/`clang` on Linux/macOS,
  MSVC `cl` (or gcc/clang) on Windows. Needed to build `nod3c`
  once, and again each time you compile a NOD3 program to a
  native executable (the generated C11 is compiled by it).
- Python 3, for the `nod3` runner and the other tools. Using
  `nod3c` directly needs no Python.
- One of: CMake ≥ 3.16, GNU Make (Unix), or a Visual Studio x64
  Developer Command Prompt (Windows, `build.bat`).
- No network access is needed at any point.

## Install

With CMake (all platforms):

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build            # add --config Release on Visual Studio
cmake --install build --prefix ~/.local/nod3
```

With Make (Linux/macOS):

```sh
make install PREFIX=~/.local/nod3
```

On Windows, from a Visual Studio x64 Developer Command Prompt:

```bat
build.bat install C:\nod3
```

Then put `<prefix>/bin` on your PATH (or call the binaries by
full path). Install into a **clean prefix** — or uninstall first
(`make uninstall PREFIX=<dir>`; for CMake, delete the prefix):
copying over an old install does not delete files a newer version
dropped. Do not install into the checkout root itself.
`DESTDIR=<stage>` staging works with both CMake and Make, for
packaging. `-DNOD3_INSTALL_EXTRAS=OFF` (CMake) skips
examples/demo/docs/grammar for a minimal prefix.

Verified 2026-12-13 on Linux (GCC 13.3, CMake 3.28, Python 3.12,
shared VM under load — wall times include that load):
`tests/install_layout.py` copies the tree clean, installs both
ways, and compiles+runs a `std/json` + `std/cli` program from a
different directory with a scrubbed environment (no `NOD3_HOME`),
including after renaming the prefix: all checks pass. Measured
that day: full prefix 174 files, 1.99 MB of file content
(`du` 2.4 MB); minimal prefix 95 files, 1.70 MB; `bin/nod3c`
385,400 bytes; CMake configure 1.5 s + build 25.1 s wall
(12.5 s user) + install 0.3 s; first `nod3 run` of the probe
program 10.7 s wall (3.4 s user, mostly the C compiler at `-O2`),
warm cached re-run 0.49 s wall. The Windows `build.bat install`
path mirrors the same layout but was **not executed on Windows**
for this change; the CMake path is the one to prefer there.

## Installed layout

```
<prefix>/
  bin/nod3c        the compiler (nod3c.exe on Windows)
  bin/nod3         launcher for tools/nod3.py (nod3.bat on Windows)
  std/             standard library sources (.n3) + README.md
  include/         runtime headers the generated C includes
  tools/           Python tools (nod3.py, nod3fmt.py, nod3pkg.py, ...)
  examples/general/  demo/logvault/  docs/  grammar/
  README.md INSTALL.md BUILDING.md LLM_SPEC.md LLM_SPEC_CORE.md
  PACKAGES.md GENERAL_LANGUAGE.md
```

The layout mirrors the checkout root on purpose: `std/` and
`include/` are siblings of `bin/`, so every existing lookup works
unchanged and no absolute path is baked in. That is what makes
the prefix relocatable (the same arrangement as Go's `GOROOT`
with `bin/` next to `src/`; Python and Node instead split
`bin/`, `lib/` and `include/` — see the comparison below).

Not shipped: `src/`, `tests/`, `bench/` (compiler sources and
suites — the installed compiler is prebuilt and is never rebuilt
in place), `tools/playground/` (prebuilt WASM web demo), and the
historical IR/native corpora under `examples/` other than
`examples/general/`. There is no license file yet, so none is
installed.

## Use

```sh
nod3 run hello.n3 -- --greeting ciao   # build (cached) + run
nod3 build hello.n3                    # -> ./hello, standalone
nod3 check hello.n3                    # validate only
nod3 --version
```

`nod3` is `tools/nod3.py` in installed mode: it uses the prebuilt
`bin/nod3c`, adds `-I<prefix>/include` and the platform link flags
for you, and caches compiled programs. The cache lives in
`<prefix>/build_general/.cache/` while the prefix is writable
(removed with the prefix); with a read-only prefix (e.g. a system
install) it falls back to the per-user cache
(`$NOD3_CACHE_HOME`, else `$XDG_CACHE_HOME/nod3` or
`~/.cache/nod3`; `%LOCALAPPDATA%\nod3\cache` on Windows).
Default `nod3 build` output is `./<stem>` in the current
directory when installed (`build_general/<stem>` in a checkout).
Program builds default to `-O2` with a cached precompiled runtime
header (GCC/Clang PCH in the same cache directory, keyed by the
headers, pack defines, compiler and flags; a read-only prefix
uses the per-user cache above, and any PCH failure falls back to
a plain compile; `NOD3_NO_PCH=1` disables it). `nod3 build/run
--opt1` compiles faster at the cost of slower tight numeric
loops; `--debug` is `-g -O0`. The manual `cc` line below does
not use the PCH.

Or drive the compiler directly, no Python involved:

```sh
<prefix>/bin/nod3c --general hello.n3 hello.c
cc -O2 -std=c11 -I<prefix>/include hello.c -lm -o hello
./hello
```

Two facts make this work with no `NOD3_HOME`: `import "std/x.n3"`
resolves relative to the compiler executable (`<exe>/../std/`
among the candidates), and the generated C includes
`"nod3_general_runtime.h"`, which is why the manual `cc` line
needs `-I<prefix>/include` — without it the C compile fails on
the missing header (verified; `nod3 build`/`run` add it for you).
A built program depends only on the system C library and libm
(verified with `ldd` on the probe program; capability packs add
the documented runtime-loaded libraries, and Windows sockets add
Winsock — see `BUILDING.md`).

Other tools in `tools/` are installed as-is. Verified from the
installed prefix on 2026-12-13: `nod3 fmt`, `nod3 pkg` and
`tools/nod3lint.py` respond correctly. The remaining tools were
not individually verified in installed mode; some were written
against the checkout layout (`build_general/`) and may still
assume it — treat the checkout as their supported home until
each is checked.

## How this compares to Python, Node and Go

Honest boundary first: Python, Node and Go ship **prebuilt
binaries** (installers/tarballs per platform) and need no C
compiler to run or build ordinary programs — Go compiles to
native code by itself, Python/Node interpret. NOD3 today ships
**source**: you need a C11 compiler to build `nod3c` once and to
compile each program, plus Python 3 for the `nod3` runner
(though not for `nod3c` or for built programs). In exchange the
install is small and the output is a standalone native
executable with no runtime to ship alongside it.

Sizes measured 2026-12-13 on this machine, with their limits:
NOD3 full prefix 1.99 MB of content (above); the distro Python
3.12 here is an 8.0 MB binary plus a 55 MB `/usr/lib/python3.12`
(`du`, includes the test suite — not the python.org installer
layout); the Node v24 binary here alone is 126.9 MB (distro
build, standard library embedded). Go is not installed on this
machine, so no local number is claimed for it; qualitatively its
official distribution is a prebuilt `GOROOT` tree (`bin/`,
`src/` with the standard library sources, `pkg/`, `doc/`) far
larger than this prefix, and it needs no C compiler for pure-Go
programs. None of these numbers are like-for-like — different
languages, different standard libraries — they only size the
install footprint.

## Run from a checkout instead

No install step: from the repository root,

```sh
python3 tools/nod3.py run examples/general/mod_main.n3
# red 3 distinct 3
```

First run builds the compiler into `build_general/nod3c` and
caches programs under `build_general/.cache/`; `tools/nod3.py`
sets `NOD3_HOME` itself so `std/...` imports resolve from any
directory. Your own program anywhere on disk:

```sh
python3 tools/nod3.py run /path/to/hello.n3
python3 tools/nod3.py build /path/to/hello.n3 -o /tmp/hello
/tmp/hello        # standalone: only the system C library (+ libm)
```

Manual equivalents (`make`, CMake, `build.bat`, WASM, packages):
`BUILDING.md`. Guided demo, from a checkout or an installed
prefix alike:

```sh
nod3 build demo/logvault/logvault.n3 -o /tmp/logvault   # or tools/nod3.py
cp -r demo/logvault/sample /tmp/lv-sample
cd /tmp/lv-sample && /tmp/logvault scan && /tmp/logvault backup
```

Full walkthrough with expected output: `demo/logvault/README.md`.
