# try60 — clean copy to running Ledger in 60 seconds

One command, from the repository root of a clean copy (no
`build_general/`, nothing prebuilt):

```sh
python3 tools/try60.py
```

Requirements: Python ≥ 3.9, a C11 compiler (`cc`/`gcc`/`clang`, MSVC
`cl` on Windows), and the system SQLite library the Ledger loads at
runtime (`libsqlite3.so.0` / `libsqlite3.dylib` / System32
`winsqlite3.dll`). No packages to install, no network. Missing
requirements are named in the preflight phase and exit nonzero
before any building starts.

## What it measures

Four timed phases against one 60 s wall-clock budget (child CPU
seconds are printed next to wall time on Unix, so a throttled or
shared machine is visible as such):

1. **preflight** — Python, C compiler, SQLite library, Ledger
   source, writable `build_general/`, display detection.
2. **build compiler** — `tools/nod3.py --version`, which builds
   `nod3c` into `build_general/` on first use. The line declares
   built / rebuilt / reused / prebuilt (installed layout): only
   "built" is the clean-copy cost.
3. **compile Ledger** — `tools/nod3.py build --no-cache
   examples/app/ledger.n3` to `build_general/try60/ledger[.exe]`.
   `--no-cache` means the executable is really compiled on every
   try60 run, never served from the program cache; from a clean
   copy the runtime-header PCH build is inside this phase too.
4. **run Ledger headless** — fresh database, one deterministic
   960×600 frame; `backend`/`rows`/`total_cents`/`hash` and the
   PNG (magic, IHDR size, > 5 KB) are verified, not just printed.

Then `TOTAL … / 60.0s PASS|FAIL`. Over budget in any phase kills
that phase and exits 1 with the phase named (and the
`--budget 180` re-run hint, with wall-vs-CPU throttling named);
a missing requirement exits 2 with the platform install hint
(compiler package / `xcode-select --install` / Visual Studio
Build Tools, SQLite runtime package); a window that fails to
open despite a detected display exits 1. There is no partial or
silent pass. On PASS, try60 prints the next steps — screenshot
and executable paths, running your own program, guided
examples, `INSTALL.md` — so first contact ends with somewhere
to go, not just a verdict.

## Window vs headless

The verdict is printed before any window opens. After a PASS, if a
display is detected — Linux: `$DISPLAY` (X11/XWayland backend;
`WAYLAND_DISPLAY` alone does not open a window), macOS/Windows: GUI
session assumed — the same executable opens in `window` mode and
try60 waits for you to close it, then reports the real backend and
frame count. Time with the window open is **not** counted: the
budget covers clean copy → running app. With no display, the
headless run is the declared result and the output says so.
`--headless` skips the window even on a desktop (CI);
`NOD3_GFX_HEADLESS=1` does the same. `--budget SECONDS` changes the
budget (default 60) for slower machines or failure-path testing.

Paths are relative to the repository root
(`build_general/try60/ledger.db`, `…/ledger.png`) because the
Ledger declares file capability roots `"."` and the check is
lexical: absolute paths outside the tree are refused with
`capability_denied`, by design. The try60 database is deleted and
reseeded on every run, so `rows`/`total_cents`/`hash` are the
fresh-seed values; the window phase then opens that same database.

## Measured

Clean copy (rsync of the checkout without `build_general/`) in
`/tmp`, Linux x86-64, Python 3.12.3, GCC 13.3 (`cc`), 2026-12-13,
on the shared 1.5-CPU development VM **while other build jobs were
running on it** (load average 6.2 at start). Wall clock is
therefore inflated roughly 3× over CPU; treat the CPU column as
the portable figure and the wall column as this machine, this
moment — not as a desktop measurement:

```
[1/4] preflight                0.01s  python 3.12.3, cc=cc, sqlite=libsqlite3.so.0 (dlopen ok), no display (DISPLAY unset; x11 backend needs it)
[2/4] build compiler          37.68s  built (was absent: clean copy)
[3/4] compile Ledger          45.10s  --no-cache, 529912 bytes
[4/4] run Ledger headless      0.13s  backend=headless rows=24 total_cents=96550 hash=e6ea141f662e0e8a png 960x600
TOTAL 82.93s wall, 25.59s child CPU
```

At the default 60 s budget on the same VM the run fails clearly
in phase 3 (`over 60.0s while compiling the Ledger`, exit 1, whole
process tree killed — no orphaned `cc1`) — repeated from another
clean copy at load average 0.64: compiler phase 36.59 s wall for
11.51 s CPU, i.e. the VM's CPU quota inflates wall ≈3.2× even
when idle. That is the designed failure behaviour, and the reason
the CPU column exists.

Clean-copy PASS at the default budget, same VM, 2026-12-14
(fresh copy without `build_general/`, `--headless`, no
`--budget` override):

```
[1/4] preflight                0.01s  python 3.12.3, cc=cc, sqlite=libsqlite3.so.0 (dlopen ok), headless forced by --headless
[2/4] build compiler          10.56s (cpu 10.53s)  built (was absent: clean copy)
[3/4] compile Ledger          24.27s (cpu 23.51s)  --no-cache, 850120 bytes
[4/4] run Ledger headless      0.06s (cpu 0.06s)  backend=headless rows=24 total_cents=96550 hash=f10e93478b6c852b png 960x600
TOTAL 34.89s / 60.0s, child cpu 34.10s  PASS
```

A second clean copy the same day measured 36.62 s wall. The
2026-12-13 failure above and these passes are both real: wall
clock on this shared VM is load-dependent, child CPU is the
portable figure. Clean copy again 2026-12-15 (fresh extraction
of the delivery package, `--headless`, default budget):
`TOTAL 55.88s / 60.0s, child cpu 20.79s PASS` — compiler
21.02 s wall / 6.40 s CPU, Ledger compile `--no-cache`
34.42 s wall / 14.31 s CPU, 757,008 bytes, headless run
rows=24 total_cents=96550 hash=c65c15d539de66c9. Wall rose
with VM load while child CPU fell (compile lever), which is
exactly why both columns exist. Warm re-run on the same VM, 2026-12-14
(`--headless --budget 300`, compiler reused, Ledger still
`--no-cache`): `TOTAL 22.71s PASS`, next-steps footer printed.
That is a warm number, not the clean-copy claim. Faster-looking
alternatives were measured and deliberately not adopted: Ledger
`--opt1` compiles in 9.94 s CPU vs 14.20 s at the default `-O2`
(PCH warm) but ships a slower executable, and `CC=clang` was not
faster (15.95 s CPU incl. its PCH). try60 measures the default
build a new user actually gets. The frame hash above is whatever
the current `ledger.n3` produces; it changes when the app does.

## Boundaries

- Windows and macOS paths (MSVC `cl` discovery, `winsqlite3.dll`
  preflight, cocoa/win32 window) are implemented from the same
  contracts `tools/nod3.py` and the graphics/SQLite packs already
  use, but were **not executed** for this document: only the Linux
  headless path above is measured. On Windows run from a Developer
  Command Prompt so `cl` is in `PATH`, or set `CC`.
- The window phase cannot confirm the first frame until the window
  closes (the Ledger prints its summary on exit); it reports the
  backend/frames from that summary and fails if the backend is not
  a real window.
- try60 never deletes an existing compiler or cache outside
  `build_general/try60/`; on a warm tree phases 2–3 declare
  reused/PCH-warm state instead of pretending to be a clean copy.
  For the clean-copy number, run it in a fresh copy.
- The Ledger itself, its rendering/SQLite/thread/audio boundaries:
  `examples/app/README.md`. Language status and ceilings:
  `COVERAGE.md`, `TARGETS.md`.
