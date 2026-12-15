# NOD3

**Programs written by models, running on their own — fast, and under
control.** NOD3 is a small general-purpose language that compiles to a
**single native executable**: no interpreter, no runtime to install
next to your program, ~1–2 ms startup. It is built for the
scripting/data zone (text, JSON/CSV, files, CLI tools, HTTP, an
embedded store) and for programs written or reviewed by an LLM: the
whole language fits in a short spec, errors are values with
machine-readable repairs, and a program declares in its own source
what it is allowed to touch — intent, capability roots, budgets,
audit/replay for unsupervised agent runs. The control is mechanical,
not a prompt: a read outside the declared root is refused by the
compiled program itself.

```nod3
import "std/json.n3";
fn main() {
  let doc = parse_json("{\"name\": \"nod3\", \"n\": 3}")["value"];
  print(doc["name"], doc["n"], to_json(doc)["value"]);
  return 0;
}
```

> **Status:** version `2.3.0-rc.7-dev`, a public **pre-release
> preview** (2026-12-15) under the **Apache License 2.0**. This is a
> release candidate under active development, **not a 1.0**; there is
> no binary release yet, you build from source. CI is green 4/4
> (Linux GCC, Linux Clang, macOS Clang executed for real, Windows
> MSVC + PE64 parity 82/82). The stability contract is in
> [`docs/STABILITY.md`](docs/STABILITY.md); what is covered, partial
> or missing, zone by zone, is declared in
> [`docs/COVERAGE.md`](docs/COVERAGE.md) — if this README and that
> file disagree, it wins.

## Start here — a real app in 60 seconds

Requirements: Python 3 and a C11 compiler (`cc`/`gcc`/`clang` on
Linux/macOS, MSVC `cl` from a Developer Command Prompt on Windows).
Nothing to install first; this runs from the checkout:

```sh
python3 tools/try60.py            # build + compile the Ledger app + open it
python3 tools/try60.py --headless # no window (CI, SSH, containers)
```

Four timed phases, then a PASS/FAIL verdict against a 60 s budget —
over budget it exits 1 and says so instead of rounding down.
Details and measured numbers: [`docs/try60.md`](docs/try60.md).

## Try one small program

```sh
python3 tools/nod3.py run examples/general/mod_main.n3   # red 3 distinct 3
python3 tools/nod3.py run /path/to/hello.n3              # build (cached) + run
python3 tools/nod3.py check /path/to/hello.n3            # validate only, fast
python3 tools/nod3.py build /path/to/hello.n3 -o /tmp/hello && /tmp/hello
```

The built executable depends only on the system C library (and
`libm` on Linux). Prefer no Python, or an installed self-contained
prefix? See [`BUILDING.md`](BUILDING.md) and
[`INSTALL.md`](INSTALL.md). Guided examples (CLI, data, web, agent)
with verified output: [`examples/public/`](examples/public/README.md).

## Real programs, not snippets

### NOD3 Ledger — native GUI + SQLite + threads + audio

![NOD3 Ledger, headless frame at 960×600](examples/app/ledger.png)

![NOD3 Ledger in motion: tab click, amount entry, totals update](examples/app/ledger.gif)

One NOD3 source file (`examples/app/ledger.n3`) compiled to one
native executable: widgets-as-data GUI in a native window (X11 /
Cocoa / Win32) or headless with a hash-verifiable frame, real SQLite
(system library, parameterised queries), parallel statistics on
real threads, synthesised audio. Guide:
[`examples/app/README.md`](examples/app/README.md).

### NOD3 Studio — IDE-shaped desktop demo

![NOD3 Studio, dark theme, Vista menu open](examples/app/studio_00.png)

Menubar, toolbar, project tree, editor tabs with real buffers,
properties column, modal dialog — nested layout containers,
dark/light/high-contrast themes, OS clipboard in window, scripted
headless checks. Guide: [`examples/app/STUDIO.md`](examples/app/STUDIO.md).

### NOD3 Island — a 3D scene as data

![NOD3 Island, deterministic headless frame at 960x600](examples/app/island.png)

![NOD3 Island in motion: orbiting camera](examples/app/island.gif)

Camera, lights, standard materials, procedural textures and
ray-cast shadows declared as plain data (`std/scene3d.n3`), one
software z-buffer, deterministic headless frames; a Windows/WGL
GPU path was measured at ~140 fps on a GeForce GTX 1080. Guide:
[`examples/app/ISLAND.md`](examples/app/ISLAND.md).

Plus `demo/logvault/` — a real log tool whose Python equivalent
produces byte-identical output, with declared permissions instead
of hand-checked paths — and four unsupervised agent programs in
`examples/apps/` (backup-report, agent-triage, log-report,
drift-monitor) on the same declared-intent contract.

## Honest limits

- Threads are copy-semantics only (no shared mutable heap); no
  async/await syntax, no classes/generics, no bigint/decimal/complex.
- Ceilings are real and normative: recursion ≤ 256, heap budget
  64 MiB, file reads ≤ 4 MiB, HTTP body ≤ 256 KiB — full table in
  [`docs/TARGETS.md`](docs/TARGETS.md).
- No TLS web server (HTTPS pack is client-only), no public package
  registry yet (self-hosted signed registry or offline mirror:
  [`docs/PACKAGES.md`](docs/PACKAGES.md)), mobile and embedded are
  partial, GUI rendering is software. Zone by zone:
  [`docs/COVERAGE.md`](docs/COVERAGE.md).
- Compile times for programs importing much of `std/` are seconds
  of C compilation; startup of the result is ~1–2 ms. The cost is
  paid by the developer, not the user.
- Measured numbers with their boundaries — including where Python
  still wins — are in [`docs/overview.md`](docs/overview.md) and
  [`docs/confronto.md`](docs/confronto.md). Nothing is extrapolated.

## Verify it yourself

```sh
make test                                   # compiler + general regression
python3 tests/check_consistency.py          # anti-drift: builtins, limits, cited files
python3 tests/app_ledger_integration.py     # Ledger: headless frame, SQLite, stats
python3 demo/logvault/test_logvault.py      # 19 checks, NOD3 vs Python + agent
```

## Documentation

| File | What it is |
|---|---|
| [`docs/overview.md`](docs/overview.md) | The long-form overview: apps, demos, measured numbers, layout |
| [`INSTALL.md`](INSTALL.md) / [`BUILDING.md`](BUILDING.md) | Install a relocatable prefix; build detail (Make, CMake, Windows, WASM) |
| [`LLM_SPEC_CORE.md`](LLM_SPEC_CORE.md) / [`LLM_SPEC.md`](LLM_SPEC.md) | The language spec (short / full) |
| [`docs/COVERAGE.md`](docs/COVERAGE.md) | Zone-by-zone coverage with evidence and limits |
| [`docs/TARGETS.md`](docs/TARGETS.md) | Backend contract, ceilings, declared divergences |
| [`std/README.md`](std/README.md) | Standard library module map |
| [`docs/STABILITY.md`](docs/STABILITY.md) / [`docs/RELEASE_GATE.md`](docs/RELEASE_GATE.md) | Preview stability contract; 1.0 evidence checklist |
| [`CHANGELOG.md`](CHANGELOG.md) / [`CONTRIBUTING.md`](CONTRIBUTING.md) / [`SECURITY.md`](SECURITY.md) | Version state, contributing, reporting |
| [`docs/history/`](docs/history/) | Dated checkpoint reports, preserved verbatim; not current documentation |

Some documents are in Italian; the spec, coverage matrix and build
docs are in English.

## License

Copyright 2026 Dario Serafini (IphoxTV). Licensed under the Apache
License, Version 2.0: see [`LICENSE`](LICENSE) and
[`NOTICE`](NOTICE) (including third-party font attribution). The
license is not a 1.0 or stability promise — the status at the top
of this README applies.
