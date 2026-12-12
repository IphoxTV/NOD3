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

| # | Evidence | State at M13 | Where |
|---|---|---|---|
| 1 | General regression | PASS locally, 90/90 | `tests/general_regression.py` |
| 2 | Parity corpus, General | PASS locally, 68/68 | `tests/parity/manifest.json`, `tests/parity/run_parity.py` |
| 3 | Parity corpus, PE64 IR79 runtime | **Owed**: native compile of all 68 cases under ASan/UBSan passes locally and the M13 new cases (binary/server, math, domain errors, sort, test framework) pass in the Unicorn PE emulator (dirty 0xAA stack, objdump 0 bad opcodes); runtime parity for M13 cases has not run on Windows yet (last green Windows parity was M12, CI run #20: 52 PASS + 1 declared divergence) | Windows CI job |
| 4 | CI matrix (Linux GCC, Linux Clang, macOS, Windows MSVC) | **Owed for M13**: one milestone run after upload; macOS non-blocking by Dario's decision, Linux/Windows blocking | `.github/workflows/ci.yml` |
| 5 | Consistency anti-drift | PASS locally (72 builtins identical in General/IR37/LLM_SPEC/arity/grammar, limits vs code, cited files) | `tests/check_consistency.py` |
| 6 | Parser fuzz | PASS locally: base 600 cases + extended 3,000 cases, 0 crash/timeout | `tests/fuzz_parser.py`, `tests/fuzz_extended.py` |
| 7 | Runtime input fuzz (JSON/CSV/regex/encoding/format/datetime) | PASS locally: 600 deterministic inputs, defined errors only | `tests/fuzz_extended.py` |
| 8 | HTTP response fuzz | PASS locally: 200 random responses from a local fixture, defined results only | `tests/fuzz_extended.py`, `tests/network_integration.py` |
| 9 | Package hostile cases | PASS locally, 34/34 | `tests/package_integration.py` |
| 10 | Large program beyond old limits | PASS locally (801 functions) | `tests/large_program.py` |
| 11 | Native compile ASan/UBSan, all parity cases | PASS locally, 68/68 (compile only; runtime is item 3) | local gate, `ROADMAP.md` M13 entry |
| 12 | WASM parity | **PASS locally, not in CI** (M13 blocco 3): wasi-sdk 25.0 downloaded outside the repo + Node WASI, 60 PASS / 0 FAIL / 8 declared SKIPPED of 68; two latent bugs found+fixed (wasi `_POSIX_C_SOURCE`, 8 MiB stack). Without a toolchain it is still SKIP with evidence, not PASS | `tests/wasm_parity.py`, `tools/wasm_target.py`, `TARGETS.md` |
| 13 | LLM benchmark | Measured but **not independent** (author had project context); fresh-context external run owed. NOD3 13/15 first-shot pass, 15/15 after 1 repair; Python 14/15, 15/15 after 1 repair; NOD3 source 1.89x Python bytes plus 23,270-byte spec | `bench/llm/README.md` |
| 14 | Runtime benchmark | fib(25) / loop 10M tracked per milestone, no codegen regression M8–M13 (fib(25) 0.012 s, loop 10M 0.082 s at M13 blocco 3) | `bench/benchmark.py`, `ROADMAP.md` |
| 15 | Docs coherence | PASS locally at M13 blocco 3 (counts/states aligned; consistency gate green) | `TARGETS.md`, `COVERAGE.md`, `LLM_SPEC.md`, `std/README.md`, `BUILDING.md`, `PACKAGES.md` |
| 16 | Clean-Windows acceptance | **Owed**: procedure below, not yet executed on a clean machine | this document |
| 17 | Coverage declaration | Done M12, honest matrix incl. not-covered/blocked zones | `COVERAGE.md` |

A 1.0 claim needs, at minimum: items 3, 4 and 16 green, item 12
either green or explicitly excluded from the 1.0 scope, item 13
either run independently or the LLM-cost claim softened to what was
measured, and the decisions below taken by Dario.

## Residual limits and divergences (complete list at M13 blocco 3)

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
8. Transcendental last ulp: General libm vs IR79 x87 (domain and
   overflow behaviour identical; round before printing/comparing).

Capability/coverage residuals (detail in `COVERAGE.md`):
- HTTPS/TLS: not supported anywhere, defined error
  `https_unsupported`; no crypto beyond SHA-256/FNV-1a. Plan and
  OpenSSL feasibility evidence: section E below.
- SQLite: declared-blocked interface, `sqlite_unavailable`; `std/db.n3`
  is a different engine/format. Amalgamation 3.55.0 obtained and
  verified outside the repo; vendoring + PE64 surface is Dario's
  decision (section E).
- WASM: execution proven locally (item 12) but toolchain not
  vendored and no CI job; WASI surface has no
  sockets/processes/file-lock by design.
- No UDP, IPv6 literals, threads/async, GUI, web
  backend, ML/data science, mobile, embedded/realtime.
- Packages: offline only, no registry; compiler does not re-verify
  hashes at import (`nod3pkg verify --project` does).
- Capabilities are opt-in: no declaration = legacy full access;
  file roots are lexical, symlinks not resolved.
- Native ceilings below General (256 functions, 24 params,
  2048 literal slots — `TARGETS.md` table); IR80 also
  rejects the M9/M10 system/network builtins.
- Text-only I/O (NUL rejected), byte-string semantics, recursion
  ≤256, 64 MiB heap budget, SHA-256 ~0.14 s/KiB, regex subset with
  step budget, JSON depth ≤64, HTTP body ≤256 KiB; trig |x|≤1e7.
- No REPL/debugger/profiler/formatter/LSP (`std/test.n3` unit-test
  framework exists since M13 blocco 3).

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
- Freezing means: the 72 builtins, language syntax/semantics,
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
Evidence refreshed M13 blocco 3 (2026-12-12); no dependency was
integrated and no home-grown cryptography was written.

- HTTPS/TLS — technical plan, decision reserved to Dario.
  Feasibility probe (outside the language, not integrated):
  OpenSSL 3.0.13 dev headers/library are present in the dev
  environment; a standalone C client (`SSL_CTX_new(TLS_client_method)`,
  `SSL_VERIFY_PEER` + CA file + `SSL_set1_host` hostname check)
  completed a TLS 1.3 handshake against a local `openssl s_server`
  with a self-signed cert (`verify=0`, `TLS_AES_256_GCM_SHA384`,
  HTTP response read). That proves the General-side dependency is
  usable; it proves nothing about the native side.
  Proposed surfaces if approved: General links OpenSSL
  (`-lssl -lcrypto`, MSVC needs an OpenSSL install — a new build
  dependency on every platform, and generated programs gain a
  runtime DLL dependency on Windows); native PE64 uses Schannel
  (SSPI, `secur32.dll`, OS certificate store, no shipped DLL) or
  WinHTTP (`winhttp.dll`, higher level, HTTP semantics included).
  Either way the language surface should stay small: extend
  `std/http.n3` to `https://` over a new opaque-handle builtin set
  mirroring `try_tcp_*` (connect/send/recv/close with the same
  handle table, timeouts and result-map errors, plus
  `tls_failed`/`cert_invalid`), capability `network`, SNI +
  hostname verification always on, system CA store by default, no
  option to disable verification in v1. Parity risks: certificate
  stores and TLS versions/ciphers differ by OS (error *classes*
  must be mapped, not raw codes); Schannel/WinHTTP emit code is a
  large new native surface (SSPI context buffers, credential
  handles) needing emulator + Windows CI evidence; OpenSSL version
  skew across Linux/macOS/Windows. Until Dario approves the
  dependency (OpenSSL on General + Schannel or WinHTTP native, or
  HTTPS out of scope), `https_unsupported` is the contract.
- SQLite — obtained, not integrated, decision reserved to Dario.
  Exact reproduction: `curl -O https://www.sqlite.org/2026/sqlite-amalgamation-3550000.zip`
  (3,076,745 bytes; SHA3-256
  `d1ae05ff834bde94ce8d795034d3727ea12fae09711b96703539ba580b824214`
  matches sqlite.org; public domain). Contents: `sqlite3.c`
  9,796,105 bytes, `sqlite3.h` 699,967 bytes. Standalone build
  proven: `gcc -O2 -std=c11 -I. proto.c sqlite3.c -lm -lpthread -ldl`
  → `sqlite 3.55.0 sum=42`, ~38 s compile, ~1.2 MB binary.
  Options: (1) vendor the amalgamation (+~10.5 MB repo) and compile
  it as a separate cached object for General (build-flow change in
  `tools/nod3.py`/Makefile/docs; generated programs link it only
  when SQLite builtins are used), plus a native surface — the only
  candidate is `winsqlite3.dll` (ships with Windows, undocumented,
  version varies by Windows build, unprobed here; needs a Windows
  probe of exports/behaviour before any promise); (2) General-only
  SQLite, which breaks the parity contract and is not recommended;
  (3) keep `std/db.n3` + blocked interface. No option was taken.
- WASM — execution proven locally, CI/toolchain decision pending.
  Exact reproduction: download
  `wasi-sdk-25.0-x86_64-linux.tar.gz` from the WebAssembly/wasi-sdk
  GitHub release `wasi-sdk-25` (114,450,290 bytes, SHA-256
  `52640dde13599bf127a95499e61d6d640256119456d1af8897ab6725bcf3d89c`),
  extract, then
  `WASI_SDK_PATH=<sdk> python3 tests/wasm_parity.py --require`
  → 60 PASS / 0 FAIL / 8 declared SKIPPED (Node WASI runtime).
  Remaining decision: add wasi-sdk to CI (download/cache ~114 MB,
  one more job) or keep WASM a locally-proven, non-CI target; and
  whether WASM is in the 1.0 scope at all.
- Each can be: done before 1.0, declared out of 1.0 scope, or left
  as a post-1.0 milestone. The matrix in `COVERAGE.md` must match
  whichever is chosen.

### F. Repository visibility
- Private (current state): no external users, license question is
  dormant, CI minutes are the scarce resource.
- Public: license (B) and contract (C) become urgent, issues/PRs and
  security reports need an owner, and the LLM-cost claim needs the
  independent benchmark (item 13) before it is made in public.
