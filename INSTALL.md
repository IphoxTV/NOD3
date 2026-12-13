# Installing NOD3

There is **no binary release and no package-manager install yet**
(no license file either — see `RELEASE_GATE.md`). You run NOD3
from a checkout of this repository. That is currently the whole
installation: nothing is copied into system directories, no
network is needed, and deleting the checkout removes everything
except executables you built yourself.

## Requirements

- A C11 compiler in PATH: `cc`/`gcc`/`clang` on Linux/macOS,
  MSVC `cl` (or gcc/clang) on Windows.
- Python 3, for the one-command runner and the test suites.
  Using the compiler directly needs no Python.
- Optional: CMake ≥ 3.16, GNU Make.

## One command

From the repository root:

```sh
python3 tools/nod3.py run examples/general/mod_main.n3
# red 3 distinct 3
```

First run builds the compiler (`src/nod3c.c`, one C11 translation
unit) into `build_general/nod3c` and caches compiled programs
under `build_general/.cache/`; unchanged programs skip the C
compiler. Verified 2026-12-13 from a clean copy with no
`build_general/` present (Linux, GCC 13.3, Python 3.12): exact
output above. First-run time is dominated by compiling the
compiler (~13 s CPU here; wall clock varies with machine load),
warm re-runs are a few seconds, and a built program starts in
~1–2 ms.

Then, your own program anywhere on disk:

```sh
python3 tools/nod3.py run /path/to/hello.n3
python3 tools/nod3.py build /path/to/hello.n3 -o /tmp/hello
/tmp/hello        # standalone: only the system C library (+ libm)
```

## Manual build (no Python)

```sh
make                # -> build_general/nod3c   (or: make CC=clang)
make test           # build + general regression
```

or CMake (`cmake -S . -B build && cmake --build build` →
`build/nod3c`), or on Windows `build.bat` from a Visual Studio x64
Developer Command Prompt (→ `build_general\nod3c.exe`). Detail,
WASM and packages: `BUILDING.md`.

`cmake --install build --prefix <dir>` installs only
`<dir>/bin/nod3c` — verified 2026-12-13: that binary alone cannot
resolve `std/...` imports (`cannot import source: .../std/json.n3`)
until `NOD3_HOME` points at the checkout, with which it works.
There is no self-contained installed layout yet.

Note on copying `nod3c` elsewhere: `std/...` imports resolve
relative to the importing file, then `$NOD3_HOME/std/`, then next
to the executable (`<exe>/std/`, `<exe>/../std/`,
`<exe>/../../std/`). If you move the compiler away from the
checkout, set `NOD3_HOME` to the checkout root, or keep using
`tools/nod3.py` from the checkout (it sets `NOD3_HOME` itself).

## Guided demo

```sh
python3 tools/nod3.py build demo/logvault/logvault.n3 -o /tmp/logvault
cp -r demo/logvault/sample /tmp/lv-sample
cd /tmp/lv-sample && /tmp/logvault scan && /tmp/logvault backup
```

Full walkthrough with expected output: `demo/logvault/README.md`.
