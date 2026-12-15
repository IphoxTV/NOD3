# NOD3 1.0 release gate — license decided (Apache-2.0), rest open

Status: prepared 2026-12-11 (M12). This document collects the evidence
checklist for a 1.0 and the decisions that are the maintainer's alone. **One
decision is now taken**: on 2026-12-14 the maintainer confirmed the Apache
License, Version 2.0 — `LICENSE` (official text) and `NOTICE`
(copyright Dario Serafini / IphoxTV, third-party font attribution)
are in the tree and in the installed prefix/bundle. Everything else
is unchanged: IR80 is not promoted, the repository stays private,
nothing is published, and the release stays NO-GO / preview until
the maintainer takes the remaining decisions in the last section. Historical gate detail
is in `docs/history/NOD3_1_0_RELEASE_GATES.md`; declared semantics, ceilings and
divergences are in `TARGETS.md`; zone coverage is in `COVERAGE.md`.

Update 2026-12-13 (evidence only, decisions below unchanged and
still open): head `e51ef03`, CI run #48 is green (Linux GCC/Clang,
Windows MSVC + PE64 parity; macOS non-blocking), so checklist
items 3-4 (Windows parity + CI matrix) have a green run at this
head over the 78-case parity corpus; the general regression is 100
checks and there are 99 public builtins (dated 90/90, 69/74-case and
90-builtin lines below are historical; reproducible current numbers
in `bench/numeri/README.md`). Boundary: CI #48 ran the uploaded
workflow (matrix + regression + blocco A/B + Windows parity). The
local `.github/workflows/ci.yml` adds a `linux-extended` job for
the pack/registry/agent/tooling/thread/FFI/GUI/ML/web suites, but
it is **not uploaded** -- the GitHub integration has no `workflows`
permission and uploading needs the maintainer via browser -- so those suites
still have local Linux evidence only. Item 16 (clean-Windows
acceptance), the contract/visibility decisions, and a
truly external LLM run remain owed. (The license decision named
here was taken on 2026-12-14: Apache-2.0, section B below; this
dated update is otherwise historical.) Residual lines below are
corrected inline where Fronte C / sistema / blocchi A-E superseded
them (IR79 Unicode `try_*` paths, `try_sqlite_*`/`try_arr_*` and
thread pack on both backends -- PE64 emulator-verified, real
Windows still unverified; Android partial without device/store;
REPL/formatter/LSP exist as declared minima). No decision below is
taken at that date: license/visibility/IR80-promotion remained
the maintainer's (license since decided, 2026-12-14, Apache-2.0; visibility
and IR80-promotion still his), and IR80 promotion is no longer
needed for filenames.

## Evidence checklist

State at M12 (local, uncommitted batch M8–M12; CI runs only at
milestone upload per policy in `ROADMAP.md`). "Owed" means the check
exists but its evidence does not yet: a SKIP is never counted as PASS.

| # | Evidence | State at M13 | Where |
|---|---|---|---|
| 1 | General regression | PASS, 100 checks; green in CI #48 at `e51ef03` (dated 90/90 below is historical) | `tests/general_regression.py` |
| 2 | Parity corpus, General | PASS locally, 80/80 (integration gate 2026-12-13; dated 69/69 below is historical) | `tests/parity/manifest.json`, `tests/parity/run_parity.py` |
| 3 | Parity corpus, PE64 IR79 runtime | **Green in CI #48 at `e51ef03`** (Windows MSVC job, 78-case corpus); local Linux native arm remains SKIPPED, not PASS, and emulator evidence is not real-Windows evidence | Windows CI job |
| 4 | CI matrix (Linux GCC, Linux Clang, macOS, Windows MSVC) | **Green: run #48 at `e51ef03`**; macOS non-blocking by the maintainer's decision, Linux/Windows blocking. The local `linux-extended` job is not uploaded (no `workflows` permission; the maintainer/browser) and has no run yet | `.github/workflows/ci.yml` |
| 5 | Consistency anti-drift | PASS locally and in CI #48 Linux GCC job (99 builtins current; 90 at M14 Blocco C, identical in General/IR37/LLM_SPEC/arity/grammar, limits vs code, cited files) | `tests/check_consistency.py` |
| 6 | Parser fuzz | PASS locally: base 600 cases + extended 3,000 cases, 0 crash/timeout | `tests/fuzz_parser.py`, `tests/fuzz_extended.py` |
| 7 | Runtime input fuzz (JSON/CSV/regex/encoding/format/datetime) | PASS locally: 600 deterministic inputs, defined errors only | `tests/fuzz_extended.py` |
| 8 | HTTP response fuzz | PASS locally: 200 random responses from a local fixture, defined results only | `tests/fuzz_extended.py`, `tests/network_integration.py` |
| 9 | Package hostile cases | PASS locally, 84/84 package + 42/42 registry HTTP (2026-12-13; dated 34/34 is historical); not in uploaded CI, in local `linux-extended` job | `tests/package_integration.py` |
| 10 | Large program beyond old limits | PASS locally (801 functions) | `tests/large_program.py` |
| 11 | Native compile ASan/UBSan, all parity cases | PASS locally, 68/68 (compile only; runtime is item 3) | local gate, `ROADMAP.md` M13 entry |
| 12 | WASM parity | **PASS locally, not in CI** (M13 blocco 3, re-run M14 Blocco C): wasi-sdk 25.0 outside the repo + Node WASI, 60 PASS / 0 FAIL / 9 declared SKIPPED of 69 (sqlite pack skipped: no dlopen in WASI; ML array pack PASS); two latent bugs found+fixed (wasi `_POSIX_C_SOURCE`, 8 MiB stack). Without a toolchain it is still SKIP with evidence, not PASS | `tests/wasm_parity.py`, `tools/wasm_target.py`, `TARGETS.md` |
| 13 | LLM benchmark | Measured but **not independent** (author had project context); fresh-context external run owed. NOD3 13/15 first-shot pass, 15/15 after 1 repair; Python 14/15, 15/15 after 1 repair; NOD3 source 1.89x Python bytes plus 23,270-byte spec | `bench/llm/README.md` |
| 14 | Runtime benchmark | fib(25) / loop 10M tracked per milestone, no codegen regression M8–M14 (fib(25) 0.013 s, loop 10M 0.082 s, `--check` 0.002 s at M14 Blocco C; current reproducible numbers in `bench/numeri/` (2026-12-13 run under load, caveat declared there)) | `bench/benchmark.py`, `ROADMAP.md` |
| 15 | Docs coherence | PASS locally at M13 blocco 3 (counts/states aligned; consistency gate green) | `TARGETS.md`, `COVERAGE.md`, `LLM_SPEC.md`, `std/README.md`, `BUILDING.md`, `PACKAGES.md` |
| 16 | Clean-Windows acceptance | **Owed**: procedure below, not yet executed on a clean machine | this document |
| 17 | Coverage declaration | Done M12, honest matrix incl. not-covered/blocked zones | `COVERAGE.md` |

A 1.0 claim needs, at minimum: items 3, 4 and 16 green, item 12
either green or explicitly excluded from the 1.0 scope, item 13
either run independently or the LLM-cost claim softened to what was
measured, and the decisions below taken by the maintainer.

## Residual limits and divergences (complete list at M13 blocco 3)

Semantic divergences General vs IR79 (normative text in `TARGETS.md`):
1. Unicode filenames: closed for IR79 `try_*` file paths (Fronte C,
   WinAPI-W UTF-8, emulator-verified; real Windows unverified);
   residual ANSI surface is item 6. IR80 promotion no longer needed
   for filenames.
2. args/env encoding: native Windows ANSI vs General raw bytes;
   ASCII agrees.
3. GC triggering observable via `gc()`/`memory_used()` values/timing.
4. Graph seek last-digit precision may differ between backends.
5. Parameter reassignment rejected by the IR79 frontend (shadow-var
   workaround in `std/`).
6. M9 system surface on native is WinAPI-A (dir names, cwd, env,
   `try_run` argv are ANSI bytes).
7. Frozen legacy profile does exact integer division; General/IR79
   do IEEE-754 `/`. Only matters if a frozen profile is used as target.
8. Transcendental last ulp: General libm vs IR79 x87 (domain and
   overflow behaviour identical; round before printing/comparing).

Capability/coverage residuals (detail in `COVERAGE.md`):
- HTTPS/TLS + native declarations + event loop: M14 capability
  packs on General (system OpenSSL loaded at runtime, defined
  unavailable errors, PE64 compile-time rejection as declared
  divergence). SQLite and ML arrays run on both backends since
  Fronte C (PE64 emulator-verified). Local Linux evidence only for
  the packs; Windows/macOS pack evidence still owed (section E).
- WASM: execution proven locally (item 12) but toolchain not
  vendored and no CI job; WASI surface has no
  sockets/processes/file-lock by design.
- No UDP, IPv6 literals, TLS web server (`std/web.n3` is HTTP;
  HTTPS pack is client-only). Real threads exist (copy-semantics,
  both backends; PE64 emulator-verified), GUI widgets-as-data and
  native windows exist (blocco A/sistema), ML/data science is
  partial (dense array pack + matmul, `docs/ml.md`), mobile is
  partial (Android APK/AAB proven, no device run, no iOS, no
  store/firma -- the maintainer's decision), embedded/realtime remains not
  covered with measured boundaries (`docs/embedded.md`).
- Packages: signed self-hosted read-only HTTP registry exists (no public/central registry, publish local, plain HTTP = trusted LAN); `import "pkg:..."`
  re-verifies module SHA-256 at compile time against the packed
  manifest and `nod3.lock.json` (`PACKAGES.md`), and
  `nod3pkg verify --project` re-hashes the installed tree.
- Capabilities are opt-in: no declaration = legacy full access;
  file roots are lexical, symlinks not resolved.
- Native ceilings below General (1024 functions since maturita2 B, 24 params,
  2048 literal slots — `TARGETS.md` table); IR80 also
  rejects the M9/M10 system/network builtins.
- Text-only I/O (NUL rejected), byte-string semantics, recursion
  ≤256, 64 MiB heap budget, SHA-256/SHA-1/FNV native both backends
  (hash-native), regex subset with
  step budget, JSON depth ≤64, HTTP body ≤256 KiB; trig |x|≤1e7.
- REPL (`tools/nod3repl.py`), self-hosted formatter, minimal LSP
  and task step debugger exist as declared minima; no full
  debugger/profiler (`std/test.n3` unit-test framework since M13).

## Decisions reserved to the maintainer (license decided; no decision taken here on the rest)

### A. Promote IR80 to official native profile?
- Yes: native Unicode filenames become contract (divergence 1
  closes); but IR80 currently rejects the M9 system and M10 network
  builtins, so promotion first requires porting those emits to the
  IR80 profile and re-running the full Windows parity corpus on it.
  Until that work is done, "promote" would shrink the native surface.
- No (current state): IR79 stays official, non-ASCII native filenames
  stay a declared divergence, IR80 stays experimental.
- Either way the General backend is unaffected.

### B. License — DECIDED 2026-12-14: Apache-2.0
the maintainer confirmed the Apache License, Version 2.0. `LICENSE` carries
the official text verbatim and `NOTICE` the copyright line
(Dario Serafini / IphoxTV) plus the third-party font attribution
(SIL Open Font License 1.1 data in `include/nod3_font_ptext.h`,
which stays under its own terms). Both files ship at the root of
the installed prefix and the prebuilt bundle, as Apache-2.0
redistribution requires. This decides the license only: it does
not publish anything, change repository visibility, or lift the
1.0 NO-GO above. Rights already granted under Apache-2.0 to anyone
who received a copy are irrevocable for that copy, per the license.

Options as recorded before the decision (historical):
- MIT: maximal adoption, anyone may use/copy/sell with attribution;
  irrevocable for copies already distributed.
- Apache-2.0: like MIT plus explicit patent grant and NOTICE terms;
  slightly heavier, common for infrastructure. **Chosen.**
- Proprietary / all rights reserved: full control, no third-party
  use without permission; blocks community adoption and package
  ecosystem growth.
- No license (state before 2026-12-14): default copyright applied —
  others could not legally copy/redistribute; fine while the repo
  is private, ambiguous the moment anything is shared.

### C. Frozen public contract
- Freezing means: the 99 builtins (current count; 90 at M12), language syntax/semantics,
  `LLM_SPEC.md` surface, std module signatures, package format and
  capability names become compatibility promises; breaking changes
  then need a major version and migration notes.
- Not freezing (current state): preview semantics may still change
  between milestones, which is how M8–M12 could move fast; users
  (and LLM prompts) must pin a revision.
- A middle option exists: freeze General + LLM_SPEC only, keep IR79
  ceilings/divergences and package format explicitly unstable.
- Proposed preview contract (2026-12-14, not a freeze):
  `STABILITY.md` tiers the surface (intended-stable core /
  preview / experimental) under the `2.3.0-rc.7-dev` preview
  published 2026-12-15 (`docs/preview-proposal.md`).
  Freezing remains the maintainer's decision above.

### D. Clean-Windows acceptance
Procedure, to run on a Windows machine/VM with no dev tools beyond a
stock install, recording versions and timings:
1. Fresh checkout of the milestone commit; no `build_general/`
   artifacts carried over.
2. Build the General compiler with the documented path (`build.bat`
   with MSVC if present, else the documented fallback) and run
   `tests/general_regression.py`.
3. Run `tests/parity/run_parity.py` (General vs PE64 IR79) and keep
   the JSON; expect only declared divergences.
4. Compile and run `examples/std_demo.n3` and one program per zone (JSON,
   HTTP against a local server, package import from a packed
   `.nod3pkg`) using only `BUILDING.md`/`PACKAGES.md` instructions.
5. Verify a produced `.exe` runs on the same clean machine with no
   runtime DLLs beyond Windows system libraries.
6. Record every step that needed undocumented knowledge as a doc bug.
Pass = all steps green with no undocumented fixes. This has not been
executed yet; CI Windows is not a substitute (it has dev tools).

### E. Residual blockers: capability packs (M14) / WASM
Updated M14 Blocco C (2026-12-12, M14 complete locally). HTTPS, SQLite, typed native
declarations, the event loop, and the Blocco B graphics pack are
implemented as General-only capability packs (`docs/native.md`,
`docs/https.md`, `docs/sqlite.md`, `docs/event.md`,
`docs/graphics.md`); Blocco B also adds pure-NOD3 cooperative tasks
(`docs/task.md`) and a web backend (`docs/web.md`, serving
General-only via `try_poll`). Isolated runtime headers
included only when used, system libraries loaded at runtime by
declared base name, nothing vendored, nothing linked at build time,
defined unavailable errors, PE64 compile-time rejection by name
(declared divergence 9 in `TARGETS.md`). Local Linux evidence:
`tests/m14_packs_integration.py` 13/13 (FFI libm/libc,
compile-error permission cases, SQLite injection/rollback/BLOB,
event timers+IO, HTTPS against a local TLS server),
`tests/m14_blocco_b_integration.py` 35/35 (graphics/tasks/web),
`tests/m14_blocco_c_integration.py` 31/31 (ML arrays/models,
mobile cross-toolchain evidence, embedded boundary measurements),
and `bench/m14_packs_bench.py` / `bench/m14_blocco_b_bench.py` /
`bench/m14_blocco_c_bench.py` vs Python. The Blocco C array pack
loads no system library at all (pure C11), so its Windows/macOS
risk is only MSVC/libm compilation, still unproven there.

Still owed before any 1.0 claim on these surfaces:
- Windows evidence: OpenSSL is not part of Windows (user install
  `libssl-3-x64.dll` or absent = `https_unavailable`); SQLite via
  `sqlite3.dll`/`winsqlite3.dll` (the latter undocumented,
  version-varying, unprobed); LoadLibrary/GetProcAddress loader path
  written but unproven; MSVC build of generated pack code unproven.
- macOS evidence: `libssl.dylib` is deprecated/absent on modern
  macOS (Homebrew OpenSSL under `/opt/homebrew` is tried); system
  `libsqlite3.dylib` and dlopen paths unproven there.
- PE64 surface: SQLite/ML/thread packs run on IR79 since Fronte
  C/Blocco C (emulator-verified, real Windows unverified); HTTPS
  and native declarations remain General-only by declared
  divergence. A native HTTPS (Schannel/WinHTTP) surface is a
  separate milestone with emulator + Windows CI evidence, not a
  relabeling of the General pack.
- The amalgamation remains deliberately not vendored (~10.5 MB,
  ~38 s compile; M13 evidence and decision in `docs/sqlite.md`).

- WASM — execution proven locally, CI/toolchain decision pending.
  Exact reproduction: download
  `wasi-sdk-25.0-x86_64-linux.tar.gz` from the WebAssembly/wasi-sdk
  GitHub release `wasi-sdk-25` (114,450,290 bytes, SHA-256
  `52640dde13599bf127a95499e61d6d640256119456d1af8897ab6725bcf3d89c`),
  extract, then
  `WASI_SDK_PATH=<sdk> python3 tests/wasm_parity.py --require`
  → 60 PASS / 0 FAIL / 9 declared SKIPPED of 69 (Node WASI
  runtime; re-run at M14 Blocco C).
  Remaining decision: add wasi-sdk to CI (download/cache ~114 MB,
  one more job) or keep WASM a locally-proven, non-CI target; and
  whether WASM is in the 1.0 scope at all.
- Mobile/embedded scope: mobile is partial since blocchi D/E
  (Android APK/AAB + platform API proven with declared toolchain,
  store-preparable; no device/emulator run, no iOS, release
  unsigned by design). Remaining decisions are the maintainer's: device
  evidence, signing/store publication, iOS. Embedded remains not
  covered with measured boundaries; commissioning a freestanding
  subset profile or declaring it out of scope is still open.
  Neither was faked.
- Each can be: done before 1.0, declared out of 1.0 scope, or left
  as a post-1.0 milestone. The matrix in `COVERAGE.md` must match
  whichever is chosen.

### F. Repository visibility
- Private (current state): no external users, CI minutes are the
  scarce resource. The license question is no longer dormant or
  open — Apache-2.0 is decided and in the tree (section B) — but
  adding it changed nothing about visibility by itself.
- Public: contract (C) becomes urgent, issues/PRs and security
  reports need an owner, and the LLM-cost claim needs the
  independent benchmark (item 13) before it is made in public.

Idee batch locale Linux, nessun push: decisioni residue invariate + cookie/auth, WebSocket, quote capacita CPU/memoria.

Agent batch locale Linux, nessun push: intent/budget/audit/replay
provati in bench/agent + tests/agent_integration.py; divergenza PE64
budget/audit dichiarata in TARGETS; benchmark LLM indipendente e
carico GitHub restano decisioni the maintainer.

SUPERARE closure (2026-12-12, local Linux, no push/CI): 10-front
program closed with measured verdicts (`bench/superare/REPORT.md`
final table, `docs/TESI.md`). Still owed before any 1.0/public
claim, unchanged in kind: Windows/macOS evidence (native IR79
parity SKIPPED here, pack loaders unproven there), independent LLM
benchmark (token-total claim currently loses to Python), mobile
NDK/emulator evidence or explicit out-of-scope, WASM toolchain in
CI or declared local-only, license/visibility decisions. New
declared minima: self-hosted formatter (bulk throughput below
CPython regex), local WASM playground (precompiled demos only),
minimal LSP (no hover/completion), task step debugger
(cooperative steps). Spec 14,519 bytes, 92 builtins, final gates
green locally (regression 90/90, General parity 69/69, consistency,
fuzz, large, agent, package, web, idee, blocco68, tooling).
