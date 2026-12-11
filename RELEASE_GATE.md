# NOD3 1.0 release gate — prepared (M12), no decision taken

Status: prepared 2026-12-11 (M12). This document collects the evidence
checklist for a 1.0 and the decisions that are Dario's alone. **Nothing
here is decided**: no license is added, IR80 is not promoted, the
repository stays private, and the release stays NO-GO / preview until
Dario takes the decisions in the last section. Historical gate detail
is in `NOD3_1_0_RELEASE_GATES.md`; declared semantics, ceilings and
divergences are in `TARGETS.md`; zone coverage is in `COVERAGE.md`.

## Evidence checklist

State at M12 (local, uncommitted batch M8–M12; CI runs only at
milestone upload per policy in `ROADMAP.md`). "Owed" means the check
exists but its evidence does not yet: a SKIP is never counted as PASS.

| # | Evidence | State at M12 | Where |
|---|---|---|---|
| 1 | General regression | PASS locally, 76/76 | `tests/general_regression.py` |
| 2 | Parity corpus, General | PASS locally, 53/53 | `tests/parity/manifest.json`, `tests/parity/run_parity.py` |
| 3 | Parity corpus, PE64 IR79 runtime | **Owed**: native compile of all 53 cases under ASan/UBSan passes locally; runtime parity for M8–M12 cases has not run on Windows yet (last green Windows parity was M7, CI run #17: 31 PASS + 1 declared divergence) | Windows CI job |
| 4 | CI matrix (Linux GCC, Linux Clang, macOS, Windows MSVC) | **Owed for M8–M12**: one milestone run after upload; macOS non-blocking by Dario's decision, Linux/Windows blocking | `.github/workflows/ci.yml` |
| 5 | Consistency anti-drift | PASS locally (54 builtins identical in General/IR37/LLM_SPEC/arity, limits vs code, cited files) | `tests/check_consistency.py` |
| 6 | Parser fuzz | PASS locally: base 600 cases + extended 3,000 cases, 0 crash/timeout | `tests/fuzz_parser.py`, `tests/fuzz_extended.py` |
| 7 | Runtime input fuzz (JSON/CSV/regex/encoding/format/datetime) | PASS locally: 600 deterministic inputs, defined errors only | `tests/fuzz_extended.py` |
| 8 | HTTP response fuzz | PASS locally: 200 random responses from a local fixture, defined results only | `tests/fuzz_extended.py`, `tests/network_integration.py` |
| 9 | Package hostile cases | PASS locally, 34/34 | `tests/package_integration.py` |
| 10 | Large program beyond old limits | PASS locally (801 functions) | `tests/large_program.py` |
| 11 | Native compile ASan/UBSan, all parity cases | PASS locally, 53/53 (compile only; runtime is item 3) | local gate, `ROADMAP.md` M12 entry |
| 12 | WASM parity | **SKIP with evidence, not PASS**: no emcc, no wasi-libc sysroot in the dev environment (link probe fails on `crt1.o`/`-lc`/builtins); harness and declared WASI surface ready | `tests/wasm_parity.py`, `tools/wasm_target.py`, `TARGETS.md` |
| 13 | LLM benchmark | Measured but **not independent** (author had project context); fresh-context external run owed. NOD3 13/15 first-shot pass, 15/15 after 1 repair; Python 14/15, 15/15 after 1 repair; NOD3 source 1.89x Python bytes plus 23,270-byte spec | `bench/llm/README.md` |
| 14 | Runtime benchmark | fib(25) / loop 10M tracked per milestone, no codegen regression M8–M12 | `bench/benchmark.py`, `ROADMAP.md` |
| 15 | Docs coherence | PASS locally at M12 (counts/states aligned M8–M12; consistency gate green) | `TARGETS.md`, `COVERAGE.md`, `LLM_SPEC.md`, `std/README.md`, `BUILDING.md`, `PACKAGES.md` |
| 16 | Clean-Windows acceptance | **Owed**: procedure below, not yet executed on a clean machine | this document |
| 17 | Coverage declaration | Done M12, honest matrix incl. not-covered/blocked zones | `COVERAGE.md` |

A 1.0 claim needs, at minimum: items 3, 4 and 16 green, item 12
either green or explicitly excluded from the 1.0 scope, item 13
either run independently or the LLM-cost claim softened to what was
measured, and the decisions below taken by Dario.

## Residual limits and divergences (complete list at M12)

Semantic divergences General vs IR79 (normative text in `TARGETS.md`):
1. Unicode filenames: IR79 rejects non-ASCII paths; General opens
   UTF-8 everywhere; IR80 is the unpromoted native fix.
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

Capability/coverage residuals (detail in `COVERAGE.md`):
- HTTPS/TLS: not supported anywhere, defined error
  `https_unsupported`; no crypto beyond SHA-256/FNV-1a.
- SQLite: declared-blocked interface, `sqlite_unavailable`; `std/db.n3`
  is a different engine/format.
- WASM: execution unproven (item 12); WASI surface has no
  sockets/processes/file-lock by design.
- No server sockets, UDP, IPv6 literals, threads/async, GUI, web
  backend, ML/data science, mobile, embedded/realtime.
- Packages: offline only, no registry; compiler does not re-verify
  hashes at import (`nod3pkg verify --project` does).
- Capabilities are opt-in: no declaration = legacy full access;
  file roots are lexical, symlinks not resolved.
- Native ceilings far below General (32 functions, 4 params,
  32 KiB file read, literal slots — `TARGETS.md` table); IR80 also
  rejects the M9/M10 system/network builtins.
- Text-only I/O (NUL rejected), byte-string semantics, recursion
  ≤256, 64 MiB heap budget, SHA-256 ~0.14 s/KiB, regex subset with
  step budget, JSON depth ≤64, HTTP body ≤256 KiB.
- No REPL/debugger/profiler/formatter/LSP; no unit-test framework
  for user programs.

## Decisions reserved to Dario (none taken here)

### A. Promote IR80 to official native profile?
- Yes: native Unicode filenames become contract (divergence 1
  closes); but IR80 currently rejects the M9 system and M10 network
  builtins, so promotion first requires porting those emits to the
  IR80 profile and re-running the full Windows parity corpus on it.
  Until that work is done, "promote" would shrink the native surface.
- No (current state): IR79 stays official, non-ASCII native filenames
  stay a declared divergence, IR80 stays experimental.
- Either way the General backend is unaffected.

### B. License
- MIT: maximal adoption, anyone may use/copy/sell with attribution;
  irrevocable for copies already distributed.
- Apache-2.0: like MIT plus explicit patent grant and NOTICE terms;
  slightly heavier, common for infrastructure.
- Proprietary / all rights reserved: full control, no third-party
  use without permission; blocks community adoption and package
  ecosystem growth.
- No license (current state): default copyright applies — others may
  not legally copy/redistribute; fine while the repo is private,
  ambiguous the moment anything is shared.
- Note: adding a license is a file plus a decision; removing one
  later does not revoke rights already granted under it.

### C. Frozen public contract
- Freezing means: the 54 builtins, language syntax/semantics,
  `LLM_SPEC.md` surface, std module signatures, package format and
  capability names become compatibility promises; breaking changes
  then need a major version and migration notes.
- Not freezing (current state): preview semantics may still change
  between milestones, which is how M8–M12 could move fast; users
  (and LLM prompts) must pin a revision.
- A middle option exists: freeze General + LLM_SPEC only, keep IR79
  ceilings/divergences and package format explicitly unstable.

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
4. Compile and run `std_demo.n3` and one program per zone (JSON,
   HTTP against a local server, package import from a packed
   `.nod3pkg`) using only `BUILDING.md`/`PACKAGES.md` instructions.
5. Verify a produced `.exe` runs on the same clean machine with no
   runtime DLLs beyond Windows system libraries.
6. Record every step that needed undocumented knowledge as a doc bug.
Pass = all steps green with no undocumented fixes. This has not been
executed yet; CI Windows is not a substitute (it has dev tools).

### E. Residual blockers: HTTPS / SQLite / WASM
- HTTPS: needs a vetted TLS dependency decision (link OpenSSL/
  Schannel/WinHTTP on native, OpenSSL on General) plus certificate
  verification policy; home-grown TLS is ruled out. Until then
  `https_unsupported` is the contract.
- SQLite: needs the amalgamation (or system library + headers) in
  the repo/build and a PE64 import surface; then `std/sqlite.n3`
  becomes a real binding and `std/db.n3` stays as the zero-dependency
  option. Downloading/vendoring is Dario's call.
- WASM: needs wasi-sdk or Emscripten installed in the build
  environment, then `tests/wasm_parity.py` green; no code decision
  is pending, only toolchain availability.
- Each can be: done before 1.0, declared out of 1.0 scope, or left
  as a post-1.0 milestone. The matrix in `COVERAGE.md` must match
  whichever is chosen.

### F. Repository visibility
- Private (current state): no external users, license question is
  dormant, CI minutes are the scarce resource.
- Public: license (B) and contract (C) become urgent, issues/PRs and
  security reports need an owner, and the LLM-cost claim needs the
  independent benchmark (item 13) before it is made in public.
