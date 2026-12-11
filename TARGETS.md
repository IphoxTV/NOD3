# NOD3 targets and parity contract

Status: declared 2026-12-11 (M4, steps 1-3). This document names **one**
reference language and **one** official native profile, so "parity" has a
referent. Everything else is historical or experimental.

## Declared targets

| Target | Role | Entry point |
|---|---|---|
| **General C11** | The language. Reference semantics; portable to Linux/macOS/Windows via any C11 compiler. | `nod3c --general source.n3 program.c`, then `cc program.c` |
| **PE64 IR79** | Official native target: tagged values + auto-GC + ASLR + unwind, direct Win64 PE, no C compiler needed. | `nod3c_unified --ir79-native-auto-gc-aslr-unwind source.n3 program.exe` |
| PE64 IR80 | Experimental: IR79 + strict UTF-8→UTF-16 WinAPI-W file paths. Not the contract until promoted here. | `--ir80-native-unicode-files` |
| WebAssembly/WASI | General C11 compiled to wasm32-wasip1 (M11): same language, WASI preview 1 surface limits declared below. Not a parity-proven target until `tests/wasm_parity.py` runs green with a real toolchain. | `python tools/nod3.py wasm program.n3` |
| Legacy GP36 / IR42 / IR43 / IR74-76 / IR59 | Frozen historical profiles. Byte-identity and old receipts are preserved; new semantics work does **not** go here. | various `--irNN-*` flags |

General and the IR37 native lowering are two body-compilers over a shared
tokenizer/import/signature front-end, so parity is a continuously tested
property, not a structural one. The corpus in `tests/parity/` is that test.

## Definition of parity

For a corpus case, General and IR79 are at parity when all of these match:

1. **stdout**, after CRLF→LF normalization;
2. **exit code** (runtime errors exit 2 on both);
3. **declared output files** (exact bytes, listed in the manifest).

Not part of parity: stderr/error message text, compile-time diagnostic
wording, performance, binary size, GC timing. A case that is known to
differ is marked `declared_divergence` in `tests/parity/manifest.json`
with a reason; it is reported, never silently counted as PASS. Every
other case must match exactly, or the harness fails.

The oracle is the General backend of the **same revision** — no frozen
executables, no historical receipts. (The R2.D 10/10 native gate proved
parity once on a Windows PC, but it depends on `build_general/` artifacts
excluded from the repo, so it is not reproducible from a clean checkout.
This corpus replaces it as the repeatable gate.)

## Limits: General vs IR79

Same language, different ceilings. Exceeding a native ceiling is a
compile-time rejection on IR79, not a semantic difference — but it must
be declared here, not discovered.

| Limit | General C11 | PE64 IR79 |
|---|---|---|
| Functions | 1024 | 32 (unwind profiles) |
| Parameters per function | 24 | 4 |
| Locals per function | 2048 slots | 64 |
| String literals | <1024 bytes each, no declared count cap | 32 slots default (48 with `try_*`, 512 with atomic/lock/graph/system/network; raised M10 from 64 so std modules fit), 512 bytes each; record labels share the slots; 10 slots are private runtime names, so 22 user literal occurrences (not deduplicated) by default, 461 with the M9 system `try_*` table, 450 with the M10 network table (minus one per declared capability root); the 64 KiB `.data` section is the real bound for many/long literals |
| Unwind frame vars | n/a | <=24 vars per function (params + locals + hidden slots for `and`/`or` and effect-call statements); frame <=240 bytes |
| Emitted code / relocations | C compiler decides | code buffer 1 MiB, 32768 relocation/runtime-check slots (raised M8 from 128 KiB / 4096: stdlib-scale programs exceed both; PE section is trimmed to emitted bytes) |
| Record types × fields | 256 × 24 | bounded by label slots above |
| Graph modules / nodes / inputs | 12 modules | 4 modules, 16 nodes, 4 inputs/seek axes |
| File read / text ops | 4 MiB | **32 KiB** (stdin 1 MiB on both) |
| List / map size | up to ~1M entries | segments of 128 / 32 with checked growth |
| Recursion | explicit cap 256, clean runtime error | no declared cap (Windows stack) |
| Heap budget | 64 MiB | 64 MiB |
| Builtins | 54 | same 54 names known to the IR (36 through M8, +14 system builtins in M9, +4 network builtins in M10) |
| Function values / closures | lambda arity <=23, captures <=256 | lambda arity <=3 (env + params <= 4), captures <=256; each lambda/reference + one dispatch counts toward the 32-function ceiling |

## Capabilities and sandbox (M9)

A program may declare, once, at top level in the root file (after
imports): `capabilities file_read "data", file_write "out", env,
process, stdin, network;` Categories are `file_read`, `file_write`,
`env`, `process`, `stdin`, and `network` (real since M10: the four
`try_tcp_*` builtins require it). Enforcement is in the shared front-end, so both backends
reject identically at compile time (`file:line:col`) when a builtin
needs an undeclared category — including uses inside imported
modules. `capabilities;` declares none.

**No declaration = legacy full access.** This is deliberate: the
existing corpus, examples and std modules predate capabilities and
keep working unchanged. A program that wants the sandbox must opt in
by declaring; reviewers should treat a missing declaration as
unrestricted, not as safe.

`file_read`/`file_write` may carry up to 8 relative roots each. At
runtime a path under a rooted category must be relative, contain no
`..` component, and lie under a declared root (lexical prefix on a
component boundary); otherwise `try_*` returns `capability_denied`,
`file_exists` returns false, and fatal variants raise a runtime
error. The check is **lexical only: symlinks are not resolved** on
either backend, so a symlink inside a root can still point outside
it. Roots are not a substitute for OS permissions.

System builtin limits, both backends unless noted: `try_list_dir`
max 10,000 names in OS order (std `fs_glob` sorts); `try_run` argv
max 64 strings, no `"` in arguments, timeout 1..600,000 ms, stdout
captured up to 32 KiB, no shell; `sleep_ms` 0..3,600,000; `exit`
0..255. Native only: system paths max 259 bytes ASCII (divergence
class 1), `try_cwd` result max 1023 bytes, `try_set_env` name/value
max 259 bytes, and the M9 system builtins are not yet available
under experimental IR80 (compile-time rejection naming the builtin;
capability root checks do work there).

## Network and database (M10)

Client TCP only, both backends, identical result-map errors:
`try_tcp_connect(host, port, timeout_ms)`, `try_tcp_send(handle, data,
timeout_ms)`, `try_tcp_recv(handle, max_bytes, timeout_ms)` (one recv),
`try_tcp_close(handle)`. Handles are opaque generation-tagged ints
from a 16-slot runtime table: use-after-close, double close and forged
handles are `invalid_handle`; a 17th simultaneous connection is
`too_many_connections`; sockets left open at exit are closed by the
OS (declared leak). Connect error semantics are identical on General Windows/POSIX and
native IR79: `connect_failed` when the connection is refused or fails
before the deadline (both select write+except sets; a refused
nonblocking connect signals exceptfds on Windows), `timeout` only when
the deadline expires first. Timeouts are mandatory, 1..600,000 ms per
operation; send/recv payloads cap at 32,768 bytes per call
(`too_large`/`invalid_size`); a received NUL byte is
`binary_unsupported` (NOD3 strings have no embedded NUL); orderly peer
close on recv is `closed`. Host validation is identical on both
backends: 1..253 bytes of `[A-Za-z0-9._-]`, alphanumeric ends, no `..`
— so IPv6 literals are `invalid_host`, while hostnames resolving to
IPv6 connect fine. DNS resolution is bounded by the OS resolver, not
by `timeout_ms`, on both backends; resolver wildcarding makes exact
DNS-failure results environment-dependent, so parity cases assert
deterministic errors (closed port, invalid host/port/timeout/handle)
and live echo/timeout against a local fixture server, not DNS text.
Native imports `WS2_32.dll` only when a `try_tcp_*` builtin is used;
General on Windows needs Winsock at link time (MSVC via runtime
`#pragma comment`, MinGW/Clang via `-lws2_32`, wired in tools/harness).
IR80 rejects the network builtins at compile time like the M9 system
ones. There are no server sockets (no listen/accept) in M10.

`std/http.n3` is a pure-NOD3 HTTP/1.1 client over `try_tcp_*`:
`http_get(url, timeout_ms)` / `http_post(url, body, timeout_ms)`
return `{status, headers, body}` (any status is a success result),
follow at most 5 redirects, support `Content-Length` and chunked
bodies, cap the body at 262,144 bytes (`response_too_large`) and the
header block at 32,768 bytes, and reject malformed/truncated
responses as `malformed_response` without hanging (per-operation
timeouts). **HTTPS is not supported** — `https://` is the defined
error `https_unsupported`; there is no home-grown TLS. POST bodies
cap at ~32 KiB (the send cap, `request_too_large`).

`std/db.n3` is a real embedded tabular engine in pure NOD3 (tables,
insert/select with bound where/order/limit/offset, update, delete,
one-level transaction with rollback, atomic save via
`try_write_text_atomic`). **It is not SQLite and its file format is
not SQLite-compatible.** There is no SQL string language, so
injection is impossible by construction: `where_value` is always
bound data compared literally. Limits: 64 tables, 24 columns, 100,000
rows/table, scalar cells only (nil/bool/num/str), one process at a
time (no inter-process locking); on IR79 the database file is bounded
by the 32 KiB `try_read_text` cap (General: 4 MiB). `std/sqlite.n3`
is the declared-blocked SQLite interface: `sqlite_available()` is
false and every call returns `sqlite_unavailable`. Evidence
(2026-12-11): no SQLite amalgamation/header in this repo, no
`/usr/include/sqlite3.h` in the Linux build environment (runtime
`libsqlite3.so.0` only, no development symlink), and no declared
SQLite import surface for PE64 IR79; downloading was out of scope.
`tests/network_integration.py` re-checks that evidence live.

## Packages (M11)

Offline packages, specified in `PACKAGES.md`: a directory or
`.nod3pkg` zip with a nod3-package.json (name, strict semver
`MAJOR.MINOR.PATCH`, entry module, dependencies with `=,>=,<=,>,<,^,~`
constraints, per-file SHA-256 in the packed manifest) plus a
nod3.lock.json lockfile written at install. `tools/nod3pkg.py`
(`pack`/`verify`/`install`/`list`, also `tools/nod3.py pkg ...`)
installs only from local sources and a local `--from` directory —
**there is no network registry** — verifying every hash before
accepting anything, staging inside the destination, and refusing
hash mismatches, unlisted/missing files, duplicate or symlink
archive entries, absolute/`..` paths, malformed manifests,
dependency cycles, missing dependencies and version conflicts with
defined errors that install nothing. Destination is
`.nod3/packages/<name>/` (default) or `vendor/<name>/` (`--vendor`);
one version per name per project.

Programs import `import "pkg:name";` (manifest entry) or
`import "pkg:name/module.n3";`, plain or qualified. Resolution is in
the shared front-end (General and IR79 identical): ancestors of the
importing file looking for `.nod3/packages/<name>/` then
`vendor/<name>/`, then the working directory, then
`$NOD3_PACKAGES/<name>/`. The compiler does not re-verify hashes at
import time; `nod3pkg verify --project` re-hashes installed trees
against the lockfile. Package code runs under the root program's
capability declaration, and IR79 ceilings apply to the whole program
including package modules. Corpus case: `package_import` (fixture
packages under `tests/parity/vendor/`).

## WebAssembly / WASI (M11)

The General backend's generated C11 is the WASM source:
`python tools/nod3.py wasm program.n3` builds
`build_general/program.wasm` with Emscripten (`-sSTANDALONE_WASM=1`)
or clang `--target=wasm32-wasip1` plus a wasi-libc sysroot
(`$WASI_SYSROOT`, wasi-sdk, or a system sysroot), detected by
`tools/wasm_target.py`. `tests/wasm_parity.py` runs the parity corpus
(minus declared exclusions) under wasmtime/wasmer/Node WASI and
compares stdout/exit/declared files to the manifest.

**Status in this environment: SKIPPED, not PASS.** Evidence
(2026-12-11): clang 23.1.8 with wasm32/wasm64 targets and wasm-ld are
present and Node 24 provides a WASI preview 1 runtime, but there is
no emcc and no wasi-libc sysroot, so linking a WASI program fails
(`cannot open crt1.o`, `unable to find library -lc`, missing
`libclang_rt.builtins.a`). No download was performed. The harness
prints this probe evidence and reports a defined SKIP; WASM parity
is claimed only when it actually runs. The runtime's `__wasi__`
branches were syntax-checked on the host (`gcc -D__wasi__
-fsyntax-only`), which is not a substitute for compiling against
wasi-libc.

Declared WASI surface (preview 1): core language and data stdlib,
file I/O under preopened directories, env, args, stdin, clock and
sleep are expected to work through wasi-libc. There are no sockets
and no processes: `try_tcp_*` returns `network_unsupported` (after
the usual host/port/timeout validation), `try_run` returns
`process_unsupported` (after argv/timeout validation), and
`try_claim_file_lock` returns `lock_unsupported`; `getpid()` returns
1. Corpus exclusions follow: `network_errors`, `network_tcp`,
`std_http`, `system_run`, plus `unicode_filename` (host filename
encoding). HTTPS remains unsupported everywhere (M10).

## IR80 promotion: residual decision (M11)

IR80 (native Unicode filenames) is **not promoted** in M11: that
promotion is Dario's decision and has not been taken. Until it is,
IR79 remains the official native profile, IR80 stays experimental
(and rejects the M9/M10 system/network builtins), and native
non-ASCII filenames remain declared divergence 1 below. Nothing in
M11 changes that state; this paragraph is the declared residual.

## Declared semantic divergences (today)

1. **Unicode filenames (native only).** IR79 rejects non-ASCII paths
   (`invalid_path` for `try_*`). General opens UTF-8 paths on every
   platform (wide `_wfopen`/WinAPI-W on Windows since this batch;
   previously Windows General failed `not_found`, CI run #4). IR80 is
   the native fix. Corpus case: `unicode_filename` (declared).
   Single-arg numeric print is no longer divergent: native `print(x)`
   uses the same exact `%.15g` formatter as multi-arg print
   (corpus case `print_single_multi`, now identical).
2. **args/env encoding.** Native uses Windows ANSI APIs; General sees raw
   argv/getenv bytes. ASCII values agree (corpus case `env_lookup`,
   `llm_cli_args`); non-ASCII is divergence class 2.
3. **GC triggering.** General auto-collects at a threshold and on `gc()`;
   IR79 auto-GC runs only at verified safepoints. Observable only via
   `gc()`/`memory_used()` return values and timing — corpus cases must
   not print them.
4. **Graph seek precision.** Seek is a sampled search, not a proven
   optimum; the returned coordinate may differ in last digits between
   backends (General currently prints `4.99999996` for the parabola
   example). Corpus case `example_graph_bridge` is kept `identical` so
   CI produces evidence either way.
5. **Parameter reassignment (native only).** General parameters are
   mutable locals; the IR79 frontend rejects assigning to a parameter
   at compile time. Workaround used by `std/`: shadow with
   `var p: list = p;` as the first statement. Found in M8.
6. **System ANSI surface (native only).** The M9 system builtins use
   WinAPI-A on IR79: directory entry names, cwd, environment values
   set via `try_set_env`, and `try_run` arguments are ANSI bytes,
   where General uses UTF-8 (wide APIs on Windows). ASCII agrees;
   this is divergence classes 1+2 applied to the new surface.
7. **Legacy division.** The frozen legacy profile does exact integer
   division; General and tagged IR79 do IEEE-754 `/`. Only a divergence
   if someone uses a frozen profile as if it were the target.

## What parity is NOT

Passing this corpus does not qualify: GC root completeness, ABI/SEH
unwind on all paths, ASLR/PE hardening, clean-Windows acceptance, or the
1.0 release. Those remain separate NO-GO gates
(`NOD3_1_0_RELEASE_GATES.md`, `PROJECT_CURRENT_STATUS.md`). M4 closes
when the corpus runs green on both backends in CI with only declared
divergences — nothing more is claimed.

## Coverage and release gate (M12)

Zone-by-zone coverage against Python (covered / partial / not
covered / blocked, with evidence and limits) is declared in
`COVERAGE.md`. The 1.0 evidence checklist, the complete residual
limit/divergence list, and the decisions reserved to Dario (IR80
promotion, license, frozen contract, clean-Windows acceptance,
HTTPS/SQLite/WASM residuals, repo visibility) are in
`RELEASE_GATE.md`. No decision there is taken; the release remains
NO-GO / preview. M12 also extended the LLM benchmark to 15 tasks with
a Python arm (`bench/llm/README.md`, measured but not independent)
and the fuzzers to runtime-input and HTTP-response surfaces
(`tests/fuzz_extended.py`).

## Known doc debt

- Builtin count: 54 names in General, IR37 and LLM_SPEC alike
  (`tests/check_consistency.py`), recounted M6 at 36, extended by
  the 14 M9 system builtins and the 4 M10 network builtins.
  Historical reports keep their dated counts; history is not
  renumbered.
- README still describes IR79 as "opt-in experimental" (its historical
  sections predate M4); this document is normative for target status.
  Rewriting README's current-facing head is doc debt, not a semantic
  question.
