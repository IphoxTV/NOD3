# NOD3 — long-form overview

> This is the detailed companion to the short [README](../README.md):
> apps, demos, measured numbers and repository layout in full.

**Programs written by models, running on their own — fast, and under
control.** NOD3 is a small general-purpose language that compiles to
a **single native executable**: no interpreter, no runtime to install
next to your program, ~1–2 ms startup. It is built for the
scripting/data zone (text, JSON/CSV, files, CLI tools, HTTP, an
embedded store) and for programs written or reviewed by an LLM: the
whole language fits in a short spec (`../LLM_SPEC_CORE.md`, 4,343
bytes; full spec `../LLM_SPEC.md`, 14,700 bytes), errors are values
with machine-readable repairs, and a program declares in its own
source what it is allowed to touch — intent, capability roots,
budgets, audit/replay for unsupervised agent runs. The control is
mechanical, not a prompt: a read outside the declared root is
refused by the compiled program itself (try `../examples/public/`,
four guided examples with verified output).

```nod3
import "std/json.n3";
fn main() {
  let doc = parse_json("{\"name\": \"nod3\", \"n\": 3}")["value"];
  print(doc["name"], doc["n"], to_json(doc)["value"]);
  return 0;
}
```

## Status — read this first

- Version `2.3.0-rc.7-dev`, published 2026-12-15 as a public
  **pre-release preview** (tag `2.3.0-rc.7-dev`). This is a
  **release candidate under active development, not a 1.0** and
  not a final release; there is no binary release yet, you build
  from source. It is licensed under the **Apache License,
  Version 2.0** (`../LICENSE`, with attribution in `../NOTICE`;
  copyright Dario Serafini / IphoxTV). The remaining 1.0
  decisions are the maintainer's, listed in `RELEASE_GATE.md`.
  The stability contract and the ranked weak points are in
  `STABILITY.md` and `product-audit-2026-12-14.md`.
- The most recent CI run is #70 at head `4f377c9`, green 4/4
  on 2026-12-15 (Linux GCC, Linux Clang, macOS Clang executed
  for real, Windows MSVC + PE64 parity incl. native threads;
  parity 82/82). The repository tidy-up and README screenshots
  done after that head are included in the published preview
  tree; their evidence is the local gates listed under
  "Verify it yourself" below, and the evidence state is in
  `COVERAGE.md`.
  The General↔PE64 parity corpus is 82 cases
  (`../tests/parity/manifest.json`), all `identical`.
- What is covered, partial, or not covered — zone by zone, with
  evidence and limits — is declared in `COVERAGE.md`. Ceilings and
  backend divergences are normative in `TARGETS.md`. If this README
  and those files disagree, they win.
- The previous README was a chronological checkpoint log; it is
  preserved verbatim in `history/README_HISTORY.md`.

## Start here — a real app in 60 seconds

Requirements: Python 3, a C11 compiler (`cc`/`gcc`/`clang` on
Linux/macOS, MSVC `cl` from a Developer Command Prompt on
Windows), and the system SQLite library the Ledger loads at
runtime. Nothing else: no packages to install, no network, and
nothing to install first — this runs from the checkout. (There
is no binary release yet; `../INSTALL.md` is the install path.)

From the repository root:

```sh
python3 ../tools/try60.py            # desktop: verdict, then the Ledger window opens
python3 ../tools/try60.py --headless # no window (CI, SSH, containers)
```

Four timed phases — preflight (missing requirements are named,
with the install hint, before anything builds), build the
compiler, compile the Ledger app with `--no-cache`, run it
headless on a fresh database and verify rows/total/frame hash/
PNG — then `TOTAL … / 60.0s PASS|FAIL` and the next steps
(screenshot path, executable, your own program, install). Over
budget exits 1 and says so instead of rounding down. Measured
on our throttled shared 1.5-CPU VM: a clean copy (no
`build_general/`) at the default budget **PASSed in 55.9 s wall
/ 20.8 s child CPU** on 2026-12-15 (34.9 s wall / 34.1 s CPU
on 2026-12-14; 82.9 s wall / 25.6 s CPU on 2026-12-13 under
heavier load) — wall clock on a shared machine is load, not
just code, which is why the CPU column is printed next to it.
Details: `try60.md`. The app
itself is shown below under "A real native app: NOD3 Ledger".

## Try it — one small program

Same requirements as above (the Ledger's SQLite is not needed
for this one). From the repository root:

```sh
python3 ../tools/nod3.py run ../examples/general/mod_main.n3
# red 3 distinct 3
```

The first run also builds the NOD3 compiler itself (one C11 file,
`../src/nod3c.c`) into `build_general/`; later runs reuse it and cache
unchanged programs. Verified again from a clean copy with no `build_general/` present
(Linux, Python 3.12, 2026-12-13, public-package pass): the command
above prints exactly that line; first run 13.4 s of CPU (86 s wall
on a throttled shared 1.5-CPU VM), warm re-runs reuse the cache.

Your own program, anywhere on disk:

```sh
python3 ../tools/nod3.py run /path/to/hello.n3        # build (cached) + run
python3 ../tools/nod3.py check /path/to/hello.n3      # validate only, fast
python3 ../tools/nod3.py build /path/to/hello.n3 -o /tmp/hello   # standalone exe
/tmp/hello
python3 ../tools/nod3.py fmt /path/to/hello.n3        # canonical format to stdout
python3 ../tools/nod3.py test /path/to/smoke_test.n3  # run *_test.n3 programs
python3 ../tools/nod3.py --help
```

The built executable depends only on the system C library (and
`libm` on Linux). `../std/...` imports resolve from any working
directory when you go through `../tools/nod3.py`.

Prefer no Python? Build the compiler directly (`make`, CMake, or
`../build.bat` on Windows) and use `nod3c --general` — see
`../BUILDING.md`. `bash ../tools/legacy-windows/RUN_GENERAL_LINUX.sh ../examples/general/mod_main.n3`
does build+run in one step on Linux/GCC.

### Or install a self-contained prefix

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
cmake --install build --prefix ~/.local/nod3   # or: make install PREFIX=~/.local/nod3
~/.local/nod3/bin/nod3 run /path/to/hello.n3
```

The installed prefix is self-contained and relocatable: `bin/nod3`
+ `bin/nod3c` launchers over `lib/nod3/` (`../std/`, `../include/`,
`../tools/`, ../examples/demo/docs) — 219 files, 3.94 MB of content
(`du` 4.3 MB), measured 2026-12-15 on Linux from a clean copy
(`make install`; a minimal prefix exists with
`-DNOD3_INSTALL_EXTRAS=OFF`, see `../INSTALL.md`). It works from any directory with
no `NOD3_HOME` set and after renaming the prefix (verified by
`../tests/install_layout.py`, CMake and Make layouts identical). The
honest boundary versus prebuilt-binary distributions
(Python/Node/Go): there is **no binary release and no package
manager yet** — you build from source, a C11 compiler is required
once to build `nod3c` and again to compile each NOD3 program, and
Python 3 is required for the `nod3` runner (not for `nod3c` itself
or for the executables it produces, which need only the system C
library). In exchange the prefix is ~4 MB and produced executables
ship with no runtime. The Windows `build.bat install` path mirrors
the layout but was not executed on Windows for this change; see
`../INSTALL.md`.

## Guided examples

`../examples/public/` — CLI, data, web, agent — each with the exact
command and the output verified by running it (2026-12-13, clean
copy): see `../examples/public/README.md`.

## A real native app: NOD3 Ledger

![NOD3 Ledger, headless frame at 960×600](../examples/app/ledger.png)

![NOD3 Ledger in motion: tab click, amount entry, totals and chart update](../examples/app/ledger.gif)

The GIF is rendered frame by frame by the app itself (no screen
recording, no overlays): tab click, row selection, chart toggle,
budget slider, typing `-12.50`, submit — balance and category bars
update. Frames are median-cut quantised to 255 colours for the
GIF palette (mean channel error 0.02; the PNG above is exact).
Regenerate both deterministically — GIF with
`python3 ../tools/make_ledger_gif.py` (`../examples/app/GIF.md`), PNG
with the headless command below plus
`python3 ../tools/optimize_png.py ../examples/app/ledger.png`
(lossless recompression of the app's stored PNG: 1,728,798 ->
41,560 bytes, pixels identical). Like the PNG, the GIF binary
may be excluded from source snapshots.

`../examples/app/ledger.n3` is a complete desktop-style application
written in NOD3 and compiled to a single native executable — not a
snippet, not a mock-up. It is the existence proof that the pieces
above compose into a program a person would actually open:

- **A real GUI from widgets-as-data.** The screen is a tree of node
  maps (`../std/ui.n3`: buttons, text input, listbox, checkbox/radio,
  slider, scrollbar, progress, tabs/menu) lowered to draw commands
  for the software framebuffer (`../std/graphics.n3`). The same tree
  renders in a native window (X11 on Linux, Cocoa on macOS, Win32
  on Windows) or headless, with no change to the program — which
  is why the screenshot above is reproducible in CI — same seed,
  same frame, same hash — instead of being a picture someone
  took once.
- **Persistent data in real SQLite.** Entries live in a SQLite
  database file through `../std/sqlite.n3` (parameterised queries,
  transactions), so state survives restarts and can be inspected
  with any SQLite tool. The database is the system `libsqlite3`
  loaded at runtime — nothing is vendored or reimplemented.
- **Parallel statistics on real threads.** Aggregates over the
  ledger are computed with `thread_map` (`../std/thread.n3`): real OS
  threads, copy semantics (no shared mutable heap), results back
  in input order.
- **Synthesised audio feedback.** Confirmation tones are computed
  by `../std/audio.n3` (deterministic PCM/WAV synthesis — no sample
  files, no SDL).
- **A deterministic headless mode.** `headless` renders one
  960×600 frame, writes it as PNG, and reports the frame hash, so
  the exact pixels a user would see are testable without a display.

Run it (from the repository root; the first run builds the
compiler, later runs reuse the cache):

```sh
# Headless: render the 960x600 frame to a PNG, no display needed
python3 ../tools/nod3.py run ../examples/app/ledger.n3 headless ../examples/app/ledger.db ../examples/app/ledger.png

# Window: open the native window and use the app
python3 ../tools/nod3.py run ../examples/app/ledger.n3 window ../examples/app/ledger.db

# Auto: window when a display is available, headless otherwise
python3 ../tools/nod3.py run ../examples/app/ledger.n3 auto ../examples/app/ledger.db ../examples/app/ledger.png
```

Paths are relative to the working directory: the app declares
file capability roots `"."`, and capability roots are lexical,
so absolute paths outside the working tree are refused
(`capability_denied`) by design. Usage is `ledger [headless|window|auto] [db] [png]`; the mode
defaults are the app's, the database and screenshot paths above
are explicit so nothing is written into the repository except the
PNG you asked for. Or build the standalone executable and run
that — no interpreter, no runtime to install next to it:

```sh
python3 ../tools/nod3.py build ../examples/app/ledger.n3 -o /tmp/nod3-ledger
/tmp/nod3-ledger headless ../examples/app/ledger.db ../examples/app/ledger.png
/tmp/nod3-ledger window ../examples/app/ledger.db
```

The screenshot binary (`../examples/app/ledger.png`) may be excluded
from source snapshots; it is a build artefact, not a source of
truth. Regenerate it exactly with the headless command above.
Full guide — architecture, interactions, data model, screenshot
regeneration, test: `../examples/app/README.md`. Integration test:

```sh
python3 ../tests/app_ledger_integration.py
```

Measured 2026-12-15 on the reference VM, fresh database, canonical paths above: executable
`757,008` bytes, seeded ledger
`24` rows / total `965.50 EUR (96,550 cents)` (one scripted
`-12.50` FOOD entry added), headless frame hash
`3b498743cce8181b` (the whole standalone headless run:
0.34 s wall on the throttled shared VM, ~0.07 s CPU).

Honest boundaries, so the screenshot does not overclaim: rendering
is **software** (own framebuffer, proportional anti-aliased
`ptext` widget text with embedded metrics and a bitmap title
font, RGB24, no GPU, no vsync, no font files loaded, no native
look-and-feel widgets); SQLite is the **system** library
loaded at runtime, so the executable still needs `libsqlite3`
present on the machine (absence is the defined
`sqlite_unavailable` error, not a crash); threads are
copy-semantics only; audio is synthesised PCM/WAV, with device
playback going through typed native declarations rather than a
bundled audio stack. And the status at the top of this README
still applies unchanged: this is a release candidate under active
development, licensed under Apache-2.0 (`../LICENSE`/`../NOTICE`) with
**a public pre-release preview, not a 1.0**. What the app proves is narrower and, for that reason,
checkable: one NOD3 source file, compiled to one native
executable, doing GUI + database + threads + audio + a
hash-verifiable headless frame.

## A complex desktop demo: NOD3 Studio

![NOD3 Studio, dark theme, Vista menu open](../examples/app/studio_00.png)

`../examples/app/studio.n3` is an IDE-shaped desktop application in
one NOD3 source file: menubar, twelve-action toolbar with search,
project sidebar (tree + symbol outline) behind a draggable split,
file table, editor tabs with real buffers and a line-number
gutter, output panel, properties column, informative statusbar
and a modal dialog — one 1440×864 window built as nested layout
containers (`dk_vbox`/`dk_hbox`/`dk_grid` with flex/min/max from
`../std/desktop.n3`), rendered with the proportional anti-aliased
`ptext` font and rounded panels under dark/light/high-contrast
themes with WCAG-checked contrast. The same tree runs headlessly
(scripted interactions through `dk_event`, 64 PASS/FAIL checks,
three hash-verifiable PNGs including light theme at DPI 1.25) and
in a native window, where Ctrl+C/X/V sync with the real OS
clipboard and headless clipboard attempts declare
`clipboard_unavailable` instead of faking it.

```sh
# Headless: scripted interactions, three screenshots, checks
python3 ../tools/nod3.py run ../examples/app/studio.n3 headless ../examples/app/studio

# Window: native window (X11 / Cocoa / Win32)
python3 ../tools/nod3.py run ../examples/app/studio.n3 window ../examples/app/studio
```

Honest boundaries: software rendering, no IME, flat menu
model, DPI scales geometry not glyphs, and the
accessibility tree is application data (validated, 0 audit
errors), not OS screen-reader exposure. Full guide:
`../examples/app/STUDIO.md`. Integration test:

```sh
python3 ../tests/studio_integration.py
```

## A 3D scene as data: NOD3 Island

![NOD3 Island, deterministic headless frame at 960x600](../examples/app/island.png)

![NOD3 Island in motion: orbiting camera over the island](../examples/app/island.gif)

`../examples/app/island.n3` is a low-poly 3D scene written as plain
data (`../std/scene3d.n3`): camera, ambient + directional + point
lights, 45 nodes with standard materials (matte, glossy, metal,
emissive), procedural textures evaluated per face, directional
shadows ray-cast once when the scene is compiled, linear fog and
one software z-buffer for the whole scene, so occlusion is
per-pixel. The frame above is not a screen recording: the app
renders it headlessly and deterministically (frame hash
`0383056f8d3bdbe6`, 1,803 triangles, 892 drawn after culling),
and the GIF is assembled from 12 orbit frames the app itself
saved. In a native window the same scene orbits live; a separate
GPU path (`../examples/app/island_gpu_wgl.n3`, Windows/WGL) was
measured on a GeForce GTX 1080 at ~140 fps for 600 frames.

```sh
# Headless: one deterministic 960x600 frame, no display needed
python3 ../tools/nod3.py run ../examples/app/island.n3 headless ../examples/app/island.png

# Window: orbit in a native window until key press or close
python3 ../tools/nod3.py run ../examples/app/island.n3 window

# Bench: 60 orbit frames, draw + present, ms/frame and fps
python3 ../tools/nod3.py run ../examples/app/island.n3 bench
```

Honest boundaries: the default renderer is software (per-face
shading, no shadow maps, no per-vertex normals or alpha
blending); the GPU path is immediate-mode OpenGL through typed
native declarations, not a shader pipeline. Full guide:
`../examples/app/ISLAND.md`. Integration test:
`python3 ../tests/island_integration.py`.

## Try it in 60 seconds — and where we lose

```sh
python3 ../tools/try60.py            # clean copy: build + compile Ledger + run/open it
python3 ../tools/try60.py --headless # no window, CI-friendly
```

One command, four timed phases (preflight, compiler build, Ledger
compile, headless run verified against the seeded totals), then
the native window opens when a display is available (the same
command as "Start here" above). Honest measurements on our
throttled shared VM, clean copy at the default budget: **55.9 s
wall / 20.8 s CPU, PASS** (2026-12-15; 34.9 s / 34.1 s on
2026-12-14) and 82.9 s wall / 25.6 s CPU under heavier load
(2026-12-13) — over budget the script
exits 1 and says so instead of rounding down, and the CPU column
separates throttling from code. Details and boundaries in
`try60.md`.

Small complete apps, one per audience: **Ledger** (desktop
GUI + SQLite + threads + audio, above) and four unsupervised
agent programs on the same declared-intent contract —
**backup-report** (recursive copy, SHA-256 verification, lock,
retries, deterministic manifest), **agent-triage** (ticket
queue summary, denied-probe verdict), **log-report**
(error-budget verdict over an event log) and **drift-monitor**
(tree-vs-manifest drift with exit-code alerting) — each with
minimum permissions, hard budgets, audit/replay and hostile
input counted or refused, never echoed. See `../examples/apps/`,
each with the exact command and verified output.

And the honest comparison, same task in NOD3 and Python with
sources side by side: `confronto.md`. Short version,
measured interleaved in one session (2026-12-14): on an
80,000-row CSV report **NOD3 is 1.9× faster at equal peak RSS**
(194 ms vs 379 ms median, 11.2 MiB both) since the streaming CSV
cursor replaced whole-table materialisation — before the cursor,
Python was 3.3–4.1× faster at ~77 MiB, and that history stays on
the page. On the small dataset **NOD3 is ~42× faster** (3 ms vs
104 ms) because it is a native executable. Output byte-identical
on every dataset. The ceiling that still bites: the cursor
streams rows over text read into memory, and a single read caps
at 4 MiB, so a larger export fails loudly (`error too_large`)
where Python streams any size. We publish the ceiling next to
the win because both are checkable.

## A serious demo: logvault

`../demo/logvault/` is a real log tool (scan → JSON report, incremental
backup with manifest, verify, HTTP serve) written in NOD3, with a
Python equivalent that produces **byte-identical stdout, exit codes
and files** on every tested scenario. Guided walkthrough with
expected output: `../demo/logvault/README.md`. Short version:

```sh
python3 ../tools/nod3.py build ../demo/logvault/logvault.n3 -o /tmp/logvault
cp -r ../demo/logvault/sample /tmp/lv-sample
cd /tmp/lv-sample
/tmp/logvault scan      # logs/*.log -> out/report.json + summary
/tmp/logvault backup    # incremental copy to backup/ + manifest.json
/tmp/logvault backup    # second run: copied=0 skipped=2 files=2
/tmp/logvault verify    # re-hash every .bak against the manifest
/tmp/logvault report    # human summary from out/report.json
```

Two things the demo exists to show:

- **Permissions are declared, not hand-checked.** One line —
  `capabilities file_read ".", file_write ".", network;` — and
  `/tmp/logvault scan --dir ../logs` is refused with
  `error scan_failed:capability_denied`, exit 1, with zero
  path-checking code in the app. (No declaration = legacy full
  access; the sandbox is opt-in. See `TARGETS.md`.)
- **An agent variant** (`../demo/logvault/logvault_agent.n3`) runs the
  same core under declared budgets and narrower roots, with an
  audit log; a symlink escaping the data root is denied and the
  secret never reaches the report (tested). See `agent.md`.

## Measured numbers, with their boundaries

All numbers below are from reports in this repo, measured on a
throttled shared 1.5-CPU VM. Ratios are indicative; absolute times
will differ on a quiet machine. Nothing here is extrapolated.

logvault, 40,000 log lines / 1.88 MB corpus, medians
(`../demo/logvault/bench-results.json`, reproduce with
`python3 ../demo/logvault/bench.py`):

| Measure | NOD3 exe | Python equivalent |
|---|---|---|
| scan 40k lines | 0.39 s | 0.13 s (NOD3 ~3× slower, declared) |
| backup, first (hashes 1.88 MB) | 0.0086 s | 0.43 s |
| startup (`report`, median of 21) | 1.4 ms | 87 ms |
| binary size | 585,400 B exe | 8,020,928 B python3 + script |
| source size | 11,895 B | 14,142 B (Python mirrors NOD3's CLI tables to match byte-for-byte; an idiomatic argparse version would be shorter) |

Micro-benchmarks (`COVERAGE.md`, SUPERARE2 blocco 1): loop 10M
7.16 ms vs 6.75 ms for equivalent C; fib(25) 1.77 ms vs 1.43 ms C
(startup included). NOD3 is close to C on these loops, not faster
than C, and the fib target was not reached on that VM. A larger
workload — a management-style app (`../bench/maturita/gestionale.n3`
vs `../bench/maturita/python/gestionale.py`, reports in
`../bench/maturita*/REPORT.md`) — is measured there with its frictions
declared (e.g. source-token cost above the Python equivalent); it
is a benchmark workload, not a shipped product.

LLM code generation: the spec is a fixed context cost Python does
not pay, and the fresh-context measurement so far is
**same-family / operator-attested, not external**
(`../bench/llm_fresh/README.md`). No number in this repo may be quoted
as external-model performance yet.

## What you get

- **Language**: functions, closures, lists/maps/records, result-map
  error handling (no exceptions), `graph`/`seek` numerical modules,
  100 builtins (incl. thread pack and clipboard). Byte-string semantics (`len`/`slice` are bytes,
  `lower` is ASCII-only).
- **Standard library** in `../std/` (written in NOD3): text, JSON, CSV,
  regex subset, datetime, hash/encoding, filesystem, CLI tables,
  HTTP client + web server, tabular DB, packages with a signed
  registry you can self-host read-only over HTTP on a LAN plus
  bundled libraries in `../libs/` (`PACKAGES.md`), cooperative tasks, and capability packs for
  HTTPS/SQLite/graphics/ML arrays (SQLite and ML arrays also run
  on PE64 IR79 since Fronte C, emulator-verified, real Windows
  unverified; HTTPS/graphics stay General-only). Module map:
  `../std/README.md`. Demo of everything:
  `python3 tools/nod3.py run examples/std_demo.n3` (General backend only,
  it imports the General-only packs too).
- **Tooling**: runner (`../tools/nod3.py`), formatter, REPL
  (`../tools/nod3repl.py`), minimal LSP, lint, package tool. Tooling
  is partial — e.g. the LSP has no hover/completion/rename; see the
  "Testing / dev tools" row in `COVERAGE.md`.
- **Targets**: General C11 is the reference semantics (Linux,
  macOS, Windows via any C11 compiler). PE64 IR79 is the official
  native Windows target (direct Win64 PE, no C compiler needed,
  lower ceilings, declared divergences). WebAssembly/WASI works
  locally with an external wasi-sdk/Emscripten but is not in CI
  yet. Detail: `TARGETS.md`, `../BUILDING.md`.

## Honest limits

- Threads are copy-semantics only (no shared mutable heap; GC
  paused while workers alive), no async/await syntax,
  no classes/generics, no bigint/decimal/complex.
- Recursion depth ≤ 256, heap budget 64 MiB, file reads ≤ 4 MiB,
  HTTP body ≤ 256 KiB, JSON depth ≤ 64. Full table: `TARGETS.md`.
- No TLS web server (HTTPS pack is client-only; use a reverse
  proxy), no UDP/IPv6 literals, no public package registry
  (self-hosted signed registry over HTTP/LAN or offline mirror
  only; publishing stays local). The local ecosystem is runnable
  end to end in one command: `../examples/local-registry/`. Preview
  semantics are not frozen: `STABILITY.md`.
- Mobile is partial (Android app proven to debug/release-unsigned
  APK+AAB multi-ABI with audio/sensors/platform API and store
  preparation, on-device run unverified; no iOS), embedded is partial (freestanding/arena
  profiles, no specific board port), GUI is a software framebuffer
  with widgets as data and software 3D (no GPU pack; OpenGL only
  through typed native declarations). See the corresponding rows
  in `COVERAGE.md`.
- Compile times for programs importing much of `../std/` are seconds
  of C compilation (the import graph is real; the General backend
  does not tree-shake). Startup of the result is ~1–2 ms; the cost
  is paid by the developer, not the user.

## Verify it yourself

```sh
make test                                   # compiler + general regression
python3 ../demo/logvault/test_logvault.py      # 19 checks, NOD3 vs Python + agent
python3 ../tests/app_ledger_integration.py     # NOD3 Ledger: headless frame, SQLite, stats
python3 ../tests/studio_integration.py         # NOD3 Studio: headless checks, screenshots, X11 window
python3 ../tests/check_consistency.py          # anti-drift: builtins, limits, cited files
```

`make test` and the logvault suite each take minutes of wall clock
on a throttled VM (they compile many programs); on a normal machine
they are much faster. The parity corpus (General vs PE64 IR79,
82 cases in `../tests/parity/manifest.json`, all `identical` —
including the Fronte C unicode/SQLite/ML and Blocco C thread
cases) runs on Windows CI; locally the General arm runs and
the native arm is
reported SKIPPED, never counted as PASS (PE64 evidence for the
new cases is Unicorn-emulator only, real Windows unverified).

## License

Copyright 2026 Dario Serafini (IphoxTV). NOD3 is licensed under
the Apache License, Version 2.0: see `../LICENSE` for the full text
and `../NOTICE` for attribution, including the third-party font
data in `../include/nod3_font_ptext.h`, which remains under the
SIL Open Font License 1.1 as stated there and in `../NOTICE`.
Redistributions must include `../LICENSE` and `../NOTICE` as the
Apache License requires; the installed prefix and the prebuilt
bundle carry both at their root (`../INSTALL.md`). The license
grants the rights it states in the code as distributed; it is
not a 1.0 or stability promise — the status at the top of this
README still applies.

## Repository layout

| Path | What lives there |
|---|---|
| `../src/` | Compiler: General frontend, typed IR, C11 and PE64 IR79 emitters (one C11 translation unit, `../src/nod3c.c`) |
| `../include/` | Runtime headers compiled into generated programs |
| `../std/` | Standard library, written in NOD3 |
| `../tools/` | Runner, formatter, REPL, LSP, package and mobile tools |
| `../examples/`, `../demo/` | Guided examples, Ledger/Studio apps, logvault demo |
| `../tests/` | Regression, integration gates, General↔PE64 parity corpus |
| `../bench/` | Dated benchmark reports with their raw results |
| `` | Topic guides (graphics, mobile, agent, packages, thesis) |
| `../grammar/` | GBNF grammar for constrained generation |

Historical checkpoint reports live in `history/`; secondary
documents live in `docs/`, legacy Windows scripts in
`tools/legacy-windows/`, so the root keeps only the README,
license, build entry points, the spec and `examples/std_demo.n3` (its
`std/...` imports resolve from the root).

## Documentation map

| File | What it is |
|---|---|
| `../INSTALL.md` | Self-contained installed prefix (~2 MB, relocatable) or checkout + one command; requirements (`cc` + Python runner), manual build |
| `../BUILDING.md` | Build detail: Make, CMake, Windows, WASM, packages |
| `COVERAGE.md` | Zone-by-zone coverage declaration with evidence and limits |
| `TARGETS.md` | Backend contract, ceilings, declared divergences |
| `../LLM_SPEC_CORE.md` / `../LLM_SPEC.md` | The language spec (short / full) |
| `../std/README.md` | Standard library module map |
| `../examples/public/README.md` | Four guided examples (CLI/data/web/agent), verified output |
| `../examples/app/README.md` | NOD3 Ledger: native GUI app (widgets, SQLite, threads, audio, headless screenshot) |
| `../examples/app/STUDIO.md` | NOD3 Studio: IDE-shaped desktop demo (nested containers, ptext, modal dialog, OS clipboard in window) |
| `../examples/app/ISLAND.md` | NOD3 Island: 3D scene as data (materials, procedural textures, baked shadows, software z-buffer, GPU/WGL path) |
| `history/` | 47 dated checkpoint reports and audits, preserved verbatim with an index; not current documentation |
| `../demo/logvault/README.md` | Guided demo + measured comparison vs Python |
| `../CHANGELOG.md` / `../CONTRIBUTING.md` / `../SECURITY.md` | Version state, how to contribute, how to report |
| `STABILITY.md` / `preview-proposal.md` | Preview stability contract (not frozen) and the original preview proposal |
| `product-audit-2026-12-14.md` | Ranked weak points with evidence and next measurable steps |
| `../examples/local-registry/` | One-command signed local registry + consumer, offline |
| `../LICENSE` / `../NOTICE` | Apache License 2.0 text; copyright and third-party attribution |
| `public-package.md` | What this public package contains and what is still the maintainer's call |
| `TESI.md` | Comparative thesis vs other language families (Italian, dated measurements) |
| `RELEASE_GATE.md` | 1.0 evidence checklist and the decisions still open |
| `history/README_HISTORY.md` | Archived checkpoint log (pre-2026-12-13 README) |

Some documents are in Italian; the spec, coverage matrix and build
docs are in English.
