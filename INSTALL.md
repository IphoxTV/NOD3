# Installing NOD3

**Just looking? Don't install anything yet.** From a checkout,
`python3 tools/try60.py` (or `--headless`) builds the compiler,
compiles the Ledger app and runs it, with preflight naming any
missing requirement first — see `docs/try60.md`. Install only
when you want NOD3 outside the checkout:

| Goal | Path |
|---|---|
| Try it / run the examples | checkout + `tools/try60.py`, `tools/nod3.py` (no install) |
| Use it from any directory | self-contained prefix below (CMake/Make/`build.bat`) |
| Hand someone a bundle | self-built prebuilt bundle below (unsigned, nothing published) |

There is **no published binary release and no package-manager
install yet** (publication is still the maintainer's open
decision, see `docs/RELEASE_GATE.md` and `docs/public-package.md`).
The code is licensed under the Apache License, Version 2.0
(`LICENSE` and `NOTICE` at the repository root, and at the root
of every installed prefix and prebuilt bundle below). Guided first programs:
`examples/public/README.md` (verified output).
What exists now is a self-contained **installed layout** you can
build from source, plus the machinery to produce a **prebuilt
bundle** of that layout for the current platform
(`tools/nod3_release.py`, below): compile the compiler once with
your C compiler and install it, with the standard library,
runtime headers and tools, into a prefix you choose. After that,
NOD3 works from any directory with no environment variable set,
and the prefix can be moved or renamed, spaces in the path
included. Running straight from a checkout also still works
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

On Windows, from a Visual Studio x64 Developer Command Prompt
(quote the prefix if it contains spaces; unknown arguments,
a missing prefix and installing into the checkout itself are
usage errors, exit code 2, a failed copy step is exit code 1):

```bat
build.bat install "C:\Program Files\nod3"
```

Then put `<prefix>/bin` on your PATH (or call the binaries by
full path). Install into a **clean prefix** — or uninstall first
(`make uninstall PREFIX=<dir>`; for CMake, delete the prefix):
re-running install over the same prefix is idempotent, but
copying over an old install does not delete files a newer
version dropped. Do not install into the checkout root itself
(`build.bat` refuses it). `DESTDIR=<stage>` staging works with
both CMake and Make, for packaging.
`-DNOD3_INSTALL_EXTRAS=OFF` (CMake) skips
examples/demo/docs/grammar for a minimal prefix.

## Prebuilt bundle (build it, verify it, nothing published)

`tools/nod3_release.py` packs the same installed layout, with a
compiler built for the **current** platform, into a zip with a
manifest and checksums:

```sh
python3 tools/nod3_release.py all --out dist --json
# dist/nod3-<version>-<system>-<machine>.zip (+ .sha256 sidecar)
python3 tools/nod3_release.py verify dist/nod3-*.zip --json
```

The bundle adds `MANIFEST.json` (version read from the built
`nod3c --version`, platform, C compiler, signing status) and
`SHA256SUMS` (sha256 of every other file, `sha256sum -c`
compatible inside the extracted top folder). Zip entries are
sorted with normalised timestamps (`SOURCE_DATE_EPOCH` if set,
else the 1980 zip epoch) and permissions, so two builds from the
same sources with the same compiler are byte-identical unless
the compiler binary itself embeds varying data. `verify`
extracts the bundle into a temporary path **with spaces**,
renames the prefix, checks every checksum, then smoke-tests the
extracted tree alone with a scrubbed environment (no
`NOD3_HOME`): `bin/nod3c --version`, a hello program importing
`std/json` + `std/cli` through the `bin/nod3` launcher and
through manual `cc -I<...>/lib/nod3/include`, and the
`demo/logvault` scan + backup + verify walkthrough (`--quick`
skips logvault). A C compiler and Python 3 must be in PATH for
the smoke, as for any installed prefix.

The bundle is **unsigned**: no signature is invented.
`MANIFEST.json` records the checksum and the platform
signing/notarisation commands (`signtool` on Windows,
`codesign` + `notarytool` on macOS, optional detached GPG on
Linux) for whoever holds the certificates. Signing,
notarisation and publishing the bundle anywhere are decisions
for the project owner and are **not** done by this script. The
bundle does carry `LICENSE` and `NOTICE` at its top level, as
Apache-2.0 redistribution requires. CMake/CPack is also configured for convenience archives
of the same tree (`cpack --config build/CPackConfig.cmake`:
ZIP everywhere, plus TGZ/TXZ on Unix); CPack archives carry no
manifest/checksums and publish nothing.

CI can prove the Windows and macOS paths with exactly:

```bat
build.bat install "%TEMP%\nod3 prefix (spazi)"
python tests\install_layout.py
python tools\nod3_release.py all --out dist --json
```

(`tests/install_layout.py` on Windows also runs `build.bat
install` itself, twice, into a spaced prefix and compares the
tree and launchers against the CMake install.)

Verified 2026-12-13 on Linux (GCC 13.3, CMake 3.28, Python 3.12,
shared VM under heavy parallel load — wall times include that
load; see `bench/sistema_install/`): `tests/install_layout.py`
copies the tree clean, installs via CMake and Make into prefixes
**with spaces in the path** (twice each: idempotent), renames the
prefix, builds and verifies the prebuilt bundle, checks the
CPack ZIP, and compiles+runs a `std/json` + `std/cli` program
from a different directory with a scrubbed environment (no
`NOD3_HOME`): 81 checks pass, 0 failures. Measured that day
(sources were also changing under parallel work, so byte counts
drift; counts predate `LICENSE`/`NOTICE` joining the prefix,
which adds those two files): full prefix 176–178 files, ~2.3 MB of file content;
minimal prefix (`NOD3_INSTALL_EXTRAS=OFF`) 106 files, 1.96 MB;
`lib/nod3/bin/nod3c` 443,168 bytes; bundle zip 775–797 KB
(180 files with manifest/checksums), CPack ZIP 840 KB, TGZ
738 KB, TXZ 589 KB; two bundle builds from the same tree
byte-identical (same sha256); bundle verify including the
logvault smoke 55–105 s wall under load (logvault build is the
bulk). The Windows `build.bat install` path produces the same
layout and launchers byte-for-byte by construction but was
**not executed on Windows** here (no MSVC/Wine on this machine):
CI proves it via `tests/install_layout.py` (commands above),
which on Windows runs `build.bat install` twice into a spaced
prefix and compares tree and launchers with the CMake install.
macOS is likewise CI-only proof (same CMake/Make paths, RPATH
`@loader_path`-relative).

## Installed layout

```
<prefix>/
  bin/nod3         launcher for lib/nod3/tools/nod3.py
                   (nod3.bat on Windows; resolves symlinks)
  bin/nod3c        forwarder to the real compiler
                   (nod3c.bat on Windows; no Python needed)
  lib/nod3/bin/nod3c     the compiler (nod3c.exe on Windows)
  lib/nod3/std/          standard library sources (.n3) + README.md
  lib/nod3/include/      runtime headers the generated C includes
  lib/nod3/tools/        Python tools (nod3.py, nod3fmt.py,
                         nod3pkg.py, nod3_release.py, ...)
  lib/nod3/spec/         docs/spec/*.md + LLM_SPEC.md + LLM_SPEC_CORE.md
  lib/nod3/examples/general/  lib/nod3/demo/logvault/
  lib/nod3/docs/  lib/nod3/grammar/
  README.md INSTALL.md BUILDING.md docs/PACKAGES.md docs/GENERAL_LANGUAGE.md
  LICENSE NOTICE
```

Only `bin/` is meant for PATH. The `lib/nod3/` subtree mirrors
the checkout root on purpose: the real compiler sits in
`lib/nod3/bin/`, so `std/` and `include/` are its siblings and
every existing lookup works unchanged — `import "std/x.n3"`
resolves exe-relative (`<exe>/../std`), and `tools/nod3.py`
finds `bin/nod3c`, `std/` and `include/` under its own root
`lib/nod3/`. The `bin/` launchers resolve their own real path
(symlinks on Unix, `%~dp0` on Windows) and forward, so no
absolute path is baked in and no `NOD3_HOME` is needed: that is
what makes the prefix relocatable, spaces included. On
Linux/macOS the compiler also carries a prefix-relative RPATH
(`$ORIGIN/../..` / `@loader_path/../..`, never a build path) so
a future shipped shared library under `lib/` would resolve
after a move; today it links only system libraries. Windows has
no RPATH: DLL lookup is exe-directory based.

Not shipped: `src/`, `tests/`, `bench/` (compiler sources and
suites — the installed compiler is prebuilt and is never rebuilt
in place), `tools/playground/` (prebuilt WASM web demo), and the
historical IR/native corpora under `examples/` other than
`examples/general/`. `LICENSE` (Apache-2.0) and `NOTICE` are
installed at the prefix root by every install path (CMake,
Make, `build.bat`) and included in the prebuilt bundle and the
CPack archives of the same tree.

## Use

```sh
nod3 run hello.n3 -- --greeting ciao   # build (cached) + run
nod3 build hello.n3                    # -> ./hello, standalone
nod3 check hello.n3                    # validate only
nod3 --version
```

`nod3` is `tools/nod3.py` in installed mode: it uses the prebuilt
`bin/nod3c`, adds `-I<prefix>/lib/nod3/include` and the platform link flags
for you, and caches compiled programs. The cache lives in
`<prefix>/lib/nod3/build_general/.cache/` while the prefix is writable
(removed with the prefix); with a read-only prefix (e.g. a system
install) it falls back to the per-user cache
(`$NOD3_CACHE_HOME`, else `$XDG_CACHE_HOME/nod3` or
`~/.cache/nod3`; `%LOCALAPPDATA%\nod3\cache` on Windows).
Default `nod3 build` output is `./<stem>` in the current
directory when installed (`build_general/<stem>` in a checkout).
Program builds default to `-O2`. On Unix, large programs (generated C
>= 256 KiB) prefer Clang when `CC` is unset and clang is present
(measured 2026-12-14: Ledger/Studio/Island warm build CPU -53..-59%
vs GCC, app headless -20..-34%, hashes identical; small programs keep
the cc/gcc default because Clang costs fib/closure runtime there;
`CC=` always wins, `NOD3_NO_CLANG_AUTO=1` disables, `--debug` and
Windows never auto-switch, and an auto-Clang failure retries with the
default compiler). With GCC/Clang the default is
plain single-TU (the whole static runtime optimised into the
program: fastest runtime there). The split runtime TU -- program
TU includes only the declarations header
(`include/nod3_general_runtime_decls.h`) and links one cached
runtime object per pack combination, compiler and flags (same cache
directory, keyed by the reachable runtime/pack header bytes; a read-only
prefix uses the per-user cache above) -- buys compile time but
with GCC/Clang costs tight-loop runtime (measured split/plain CPU:
matmul 1.95x, closure 1.10x, fib 1.06x), so there it is opt-in: it
engages automatically only for large programs (generated C
>= 256 KiB, e.g. Ledger/Studio/Island) or at any size with
`NOD3_RUNTIME_SPLIT=1`. MSVC is shape-dependent: on the Windows
PC split matmul ran 1.207 s vs plain 3.128 s (the opposite of
GCC) while split fib/closure cost +16%/+24%, so MSVC additionally
auto-splits small programs whose generated C carries the fused
nested-load multiply helper (the matmul shape) and stays plain
otherwise. `NOD3_RUNTIME_SPLIT=0` or `NOD3_NO_RUNTIME_SPLIT=1`
forces plain on every compiler, and
`NOD3_RUNTIME_SPLIT_MIN_BYTES=N` moves the auto size threshold.
Any
split failure, a stale declarations header, or `--debug` falls
back to the plain single-TU compile with a cached precompiled
runtime header (GCC/Clang/MSVC PCH, keyed by the headers, pack
defines, compiler, flags and, on MSVC, target architecture/SDK
environment; any PCH failure falls back to a plain compile;
`NOD3_NO_PCH=1` disables it). `nod3 build/run
--opt1` compiles faster at the cost of slower tight numeric
loops; `--debug` is `-g -O0`. The manual `cc` line below does
not use the split or the PCH. In a checkout, `nod3c` itself is
built at `-O1` on Unix when `CC` is unset (measured build CPU
-48% under GCC, byte-identical generated C; `NOD3_NOD3C_O2=1`
forces `-O2`, an explicit `CC` and Windows keep `-O2`/`/O2`),
and the frontend emit is cached in the same cache directory
keyed by the `nod3c` binary plus the source/import closure, so
unchanged programs skip the frontend as well as the C compiler
(`--no-cache` forces both; `NOD3_NO_EMIT_CACHE=1` disables the
emit cache).

Or drive the compiler directly, no Python involved:

```sh
<prefix>/bin/nod3c --general hello.n3 hello.c
cc -O2 -std=c11 -I<prefix>/lib/nod3/include hello.c -lm -o hello
./hello
```

Two facts make this work with no `NOD3_HOME`: `import "std/x.n3"`
resolves relative to the real compiler executable
(`lib/nod3/bin/../std/` among the candidates; the `bin/nod3c`
forwarder exists so PATH users get that behaviour too), and the
generated C includes `"nod3_general_runtime.h"`, which is why
the manual `cc` line needs `-I<prefix>/lib/nod3/include` —
without it the C compile fails on the missing header (verified;
`nod3 build`/`run` add it for you).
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
NOD3 full prefix ~2.3 MB of content, bundle zip under 0.8 MB (above); the distro Python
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
nod3 build lib/nod3/demo/logvault/logvault.n3 -o /tmp/logvault
cp -r lib/nod3/demo/logvault/sample /tmp/lv-sample
cd /tmp/lv-sample && /tmp/logvault scan && /tmp/logvault backup
```

Full walkthrough with expected output:
`lib/nod3/demo/logvault/README.md` in a prefix,
`demo/logvault/README.md` in a checkout.
