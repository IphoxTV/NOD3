# NOD3

**Programs written by models, running on their own — fast, and under
control.** NOD3 is a small general-purpose language that compiles to
a **single native executable**: no interpreter, no runtime to install
next to your program, ~1–2 ms startup. It is built for the
scripting/data zone (text, JSON/CSV, files, CLI tools, HTTP, an
embedded store) and for programs written or reviewed by an LLM: the
whole language fits in a short spec (`LLM_SPEC_CORE.md`, 4,312
bytes; full spec `LLM_SPEC.md`, 14,262 bytes), errors are values
with machine-readable repairs, and a program declares in its own
source what it is allowed to touch — intent, capability roots,
budgets, audit/replay for unsupervised agent runs. The control is
mechanical, not a prompt: a read outside the declared root is
refused by the compiled program itself (try `examples/public/`,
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

- Version `2.3.0-rc.7-dev`. This is a **release candidate under
  active development, not a 1.0** and not yet a public release:
  there is **no license file yet** (default copyright applies;
  choosing a license and making the repository public are the
  maintainer's decisions, deliberately not taken here) and the
  remaining 1.0 decisions are listed in `RELEASE_GATE.md`.
- CI run #48 is green 4/4 at head `e51ef03` (Linux GCC/Clang,
  Windows MSVC + PE64 parity incl. native threads, macOS executed).
  Regression 100/100, General↔PE64 parity with no divergences
  (maintainer-attested state, 2026-12-13; see `COVERAGE.md`).
- What is covered, partial, or not covered — zone by zone, with
  evidence and limits — is declared in `COVERAGE.md`. Ceilings and
  backend divergences are normative in `TARGETS.md`. If this README
  and those files disagree, they win.
- The previous README was a chronological checkpoint log; it is
  preserved verbatim in `README_HISTORY.md`.

## Try it — one command

Requirements: a C11 compiler (`cc`/`gcc`/`clang` on Linux/macOS,
MSVC `cl` or gcc/clang on Windows) and Python 3 for the runner.
Nothing else: no packages to install, no network.

From the repository root:

```sh
python3 tools/nod3.py run examples/general/mod_main.n3
# red 3 distinct 3
```

The first run also builds the NOD3 compiler itself (one C11 file,
`src/nod3c.c`) into `build_general/`; later runs reuse it and cache
unchanged programs. Verified again from a clean copy with no `build_general/` present
(Linux, Python 3.12, 2026-12-13, public-package pass): the command
above prints exactly that line; first run 13.4 s of CPU (86 s wall
on a throttled shared 1.5-CPU VM), warm re-runs reuse the cache.

Your own program, anywhere on disk:

```sh
python3 tools/nod3.py run /path/to/hello.n3        # build (cached) + run
python3 tools/nod3.py check /path/to/hello.n3      # validate only, fast
python3 tools/nod3.py build /path/to/hello.n3 -o /tmp/hello   # standalone exe
/tmp/hello
python3 tools/nod3.py fmt /path/to/hello.n3        # canonical format to stdout
python3 tools/nod3.py test /path/to/smoke_test.n3  # run *_test.n3 programs
python3 tools/nod3.py --help
```

The built executable depends only on the system C library (and
`libm` on Linux). `std/...` imports resolve from any working
directory when you go through `tools/nod3.py`.

Prefer no Python? Build the compiler directly (`make`, CMake, or
`build.bat` on Windows) and use `nod3c --general` — see
`BUILDING.md`. `bash RUN_GENERAL_LINUX.sh examples/general/mod_main.n3`
does build+run in one step on Linux/GCC.

### Or install a self-contained prefix

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
cmake --install build --prefix ~/.local/nod3   # or: make install PREFIX=~/.local/nod3
~/.local/nod3/bin/nod3 run /path/to/hello.n3
```

The installed prefix is self-contained and relocatable: `bin/nod3c`
+ `bin/nod3` launcher, `std/`, `include/`, `tools/`, examples/demo/
docs — 174 files, 1.99 MB of content (`du` 2.4 MB; minimal prefix
with `-DNOD3_INSTALL_EXTRAS=OFF`: 95 files, 1.70 MB), measured
2026-12-13 on Linux (GCC 13.3, shared VM under load;
`bench/audit2_install/REPORT.md`). It works from any directory with
no `NOD3_HOME` set and after renaming the prefix (verified by
`tests/install_layout.py`, CMake and Make layouts identical). The
honest boundary versus prebuilt-binary distributions
(Python/Node/Go): there is **no binary release and no package
manager yet** — you build from source, a C11 compiler is required
once to build `nod3c` and again to compile each NOD3 program, and
Python 3 is required for the `nod3` runner (not for `nod3c` itself
or for the executables it produces, which need only the system C
library). In exchange the prefix is ~2 MB and produced executables
ship with no runtime. The Windows `build.bat install` path mirrors
the layout but was not executed on Windows for this change; see
`INSTALL.md`.

## Guided examples

`examples/public/` — CLI, data, web, agent — each with the exact
command and the output verified by running it (2026-12-13, clean
copy): see `examples/public/README.md`.

## A serious demo: logvault

`demo/logvault/` is a real log tool (scan → JSON report, incremental
backup with manifest, verify, HTTP serve) written in NOD3, with a
Python equivalent that produces **byte-identical stdout, exit codes
and files** on every tested scenario. Guided walkthrough with
expected output: `demo/logvault/README.md`. Short version:

```sh
python3 tools/nod3.py build demo/logvault/logvault.n3 -o /tmp/logvault
cp -r demo/logvault/sample /tmp/lv-sample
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
- **An agent variant** (`demo/logvault/logvault_agent.n3`) runs the
  same core under declared budgets and narrower roots, with an
  audit log; a symlink escaping the data root is denied and the
  secret never reaches the report (tested). See `docs/agent.md`.

## Measured numbers, with their boundaries

All numbers below are from reports in this repo, measured on a
throttled shared 1.5-CPU VM. Ratios are indicative; absolute times
will differ on a quiet machine. Nothing here is extrapolated.

logvault, 40,000 log lines / 1.88 MB corpus, medians
(`demo/logvault/bench-results.json`, reproduce with
`python3 demo/logvault/bench.py`):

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
workload — a management-style app (`bench/maturita/gestionale.n3`
vs `bench/maturita/python/gestionale.py`, reports in
`bench/maturita*/REPORT.md`) — is measured there with its frictions
declared (e.g. source-token cost above the Python equivalent); it
is a benchmark workload, not a shipped product.

LLM code generation: the spec is a fixed context cost Python does
not pay, and the fresh-context measurement so far is
**same-family / operator-attested, not external**
(`bench/llm_fresh/README.md`). No number in this repo may be quoted
as external-model performance yet.

## What you get

- **Language**: functions, closures, lists/maps/records, result-map
  error handling (no exceptions), `graph`/`seek` numerical modules,
  99 builtins (incl. thread pack). Byte-string semantics (`len`/`slice` are bytes,
  `lower` is ASCII-only).
- **Standard library** in `std/` (written in NOD3): text, JSON, CSV,
  regex subset, datetime, hash/encoding, filesystem, CLI tables,
  HTTP client + web server, tabular DB, packages with a signed
  registry you can self-host read-only over HTTP on a LAN plus
  bundled libraries in `libs/` (`PACKAGES.md`), cooperative tasks, and capability packs for
  HTTPS/SQLite/graphics/ML arrays (SQLite and ML arrays also run
  on PE64 IR79 since Fronte C, emulator-verified, real Windows
  unverified; HTTPS/graphics stay General-only). Module map:
  `std/README.md`. Demo of everything:
  `python3 tools/nod3.py run std_demo.n3` (General backend only,
  it imports the General-only packs too).
- **Tooling**: runner (`tools/nod3.py`), formatter, REPL
  (`tools/nod3repl.py`), minimal LSP, lint, package tool. Tooling
  is partial — e.g. the LSP has no hover/completion/rename; see the
  "Testing / dev tools" row in `COVERAGE.md`.
- **Targets**: General C11 is the reference semantics (Linux,
  macOS, Windows via any C11 compiler). PE64 IR79 is the official
  native Windows target (direct Win64 PE, no C compiler needed,
  lower ceilings, declared divergences). WebAssembly/WASI works
  locally with an external wasi-sdk/Emscripten but is not in CI
  yet. Detail: `TARGETS.md`, `BUILDING.md`.

## Honest limits

- Threads are copy-semantics only (no shared mutable heap; GC
  paused while workers alive), no async/await syntax,
  no classes/generics, no bigint/decimal/complex.
- Recursion depth ≤ 256, heap budget 64 MiB, file reads ≤ 4 MiB,
  HTTP body ≤ 256 KiB, JSON depth ≤ 64. Full table: `TARGETS.md`.
- No TLS web server (HTTPS pack is client-only; use a reverse
  proxy), no UDP/IPv6 literals, no public package registry
  (self-hosted signed registry over HTTP/LAN or offline mirror
  only; publishing stays local).
- Mobile is partial (Android app proven to debug/release-unsigned
  APK+AAB multi-ABI with audio/sensors/platform API and store
  preparation, on-device run unverified; no iOS), embedded is partial (freestanding/arena
  profiles, no specific board port), GUI is a software framebuffer
  with widgets as data and software 3D (no GPU pack; OpenGL only
  through typed native declarations). See the corresponding rows
  in `COVERAGE.md`.
- Compile times for programs importing much of `std/` are seconds
  of C compilation (the import graph is real; the General backend
  does not tree-shake). Startup of the result is ~1–2 ms; the cost
  is paid by the developer, not the user.

## Verify it yourself

```sh
make test                                   # compiler + general regression
python3 demo/logvault/test_logvault.py      # 19 checks, NOD3 vs Python + agent
python3 tests/check_consistency.py          # anti-drift: builtins, limits, cited files
```

`make test` and the logvault suite each take minutes of wall clock
on a throttled VM (they compile many programs); on a normal machine
they are much faster. The parity corpus (General vs PE64 IR79,
78 cases in `tests/parity/manifest.json`, all `identical` —
including the Fronte C unicode/SQLite/ML and Blocco C thread
cases) runs on Windows CI; locally the General arm runs and
the native arm is
reported SKIPPED, never counted as PASS (PE64 evidence for the
new cases is Unicorn-emulator only, real Windows unverified).

## Documentation map

| File | What it is |
|---|---|
| `INSTALL.md` | Self-contained installed prefix (~2 MB, relocatable) or checkout + one command; requirements (`cc` + Python runner), manual build |
| `BUILDING.md` | Build detail: Make, CMake, Windows, WASM, packages |
| `COVERAGE.md` | Zone-by-zone coverage declaration with evidence and limits |
| `TARGETS.md` | Backend contract, ceilings, declared divergences |
| `LLM_SPEC_CORE.md` / `LLM_SPEC.md` | The language spec (short / full) |
| `std/README.md` | Standard library module map |
| `examples/public/README.md` | Four guided examples (CLI/data/web/agent), verified output |
| `demo/logvault/README.md` | Guided demo + measured comparison vs Python |
| `CHANGELOG.md` / `CONTRIBUTING.md` / `SECURITY.md` | Version state, how to contribute, how to report |
| `docs/public-package.md` | What this public package contains and what is still the maintainer's call |
| `docs/TESI.md` | Comparative thesis vs other language families (Italian, dated measurements) |
| `RELEASE_GATE.md` | 1.0 evidence checklist and the decisions still open |
| `README_HISTORY.md` | Archived checkpoint log (pre-2026-12-13 README) |

Some documents are in Italian; the spec, coverage matrix and build
docs are in English.
