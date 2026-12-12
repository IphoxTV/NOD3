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
| Functions | 1024 | 256 (unwind profiles; M13, was 32) |
| Parameters per function | 24 | 24 (M13, was 4; unwind frame vars below still bound params+locals) |
| Locals per function | 2048 slots | 64 |
| String literals | <1024 bytes each, no declared count cap | 2048 slots total (M13, was 32 default / 48 `try_*` / 512 system tiers), <=1023 bytes each; record labels share the slots; 10 slots are private runtime names, so 2038 user literal occurrences (not deduplicated) with no `try_*` table, 1997 with the M9 system table, 1979 with the M13 network table (minus 2 per record type, graph node slots, and one per declared capability root); the 1 MiB `.data` section is the real bound for many/long literals |
| Unwind frame vars | n/a | <=24 vars per function (params + locals + hidden slots for `and`/`or` and effect-call statements); frame <=240 bytes |
| Emitted code / relocations | C compiler decides | code buffer 1 MiB, 32768 relocation/runtime-check slots and 32768 call/branch/GC/formatter patch slots (M13); PE section is trimmed to emitted bytes. Per-function IR cap is 4096 ops / 512 labels, so the generated closure dispatch function bounds very large closure sets before the 256-function ceiling |
| Record types × fields | 256 × 24 | bounded by label slots above |
| Graph modules / nodes / inputs | 12 modules | 12 modules (M13, was 4), 16 nodes, 4 inputs/seek axes |
| File read / text ops | 4 MiB | 4 MiB (M13, was 32 KiB; stdin 1 MiB on both) |
| List / map size | up to ~1M entries | segments of 128 / 32 with checked growth |
| Recursion | explicit cap 256, clean runtime error | no declared cap (Windows stack) |
| Heap budget | 64 MiB | 64 MiB |
| Builtins | 72 | same 72 names known to the IR (36 through M8, +14 system builtins in M9, +4 network builtins in M10, +4 binary-I/O/TCP-server and +14 numeric builtins in M13) |
| Function values / closures | lambda arity <=23, captures <=256 | lambda arity <=23 (env + params <= 24, M13), captures <=256; each lambda/reference + one dispatch counts toward the 256-function ceiling |

## Capabilities and sandbox (M9)

A program may declare, once, at top level in the root file (after
imports): `capabilities file_read "data", file_write "out", env,
process, stdin, network;` Categories are `file_read`, `file_write`,
`env`, `process`, `stdin`, and `network` (real since M10: the six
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

## Binary I/O and network (M10 client, M13 binary + server)

Binary files (M13): `try_read_bytes(path)` returns a list of num
0..255 (NUL included) and `try_write_bytes(path, list)` writes one,
both backends, identical result-map errors. A list is the only
byte-exact representation (`str` cannot hold NUL), so the size cap is
the list entry cap: 1,000,000 bytes on both backends (`too_large`
above it; text reads still allow 4 MiB). Every element is validated
before the file is opened, so an `invalid_byte` (non-num, fractional,
or outside 0..255) never truncates an existing file. Wrong argument
types are runtime errors, like the other `try_*` builtins; empty path
is `invalid_path`; capabilities are `file_read`/`file_write` with the
usual root checks (`capability_denied`). IR80 supports the byte
builtins with Unicode paths, like `try_read_text`.

TCP client and server, both backends, identical result-map errors:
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
ones. Server sockets (M13): `try_tcp_listen(host, port)` with port
0..65535 (0 = ephemeral) returns `{handle, port}` with the bound
port; `try_tcp_accept(handle, timeout_ms)` waits at most the timeout
and returns a client handle. Listener and client handles share the
16-slot table and are kind-tagged: send/recv on a listener or accept
on a client is `invalid_handle`. Backlog is 16; there is no
`SO_REUSEADDR`, so rebinding a live port is the defined error
`address_in_use` on every platform (other bind failures are
`bind_failed`, listen failures `listen_failed`, accept failures
`accept_failed`); accept checks for a free slot before waiting, so
`too_many_connections` never blocks. On WASI all six `try_tcp_*`
builtins are `network_unsupported` after argument validation.

`std/http.n3` is a pure-NOD3 HTTP/1.1 client over `try_tcp_*`:
`http_get(url, timeout_ms)` / `http_post(url, body, timeout_ms)`
return `{status, headers, body}` (any status is a success result),
follow at most 5 redirects, support `Content-Length` and chunked
bodies, cap the body at 262,144 bytes (`response_too_large`) and the
header block at 32,768 bytes, and reject malformed/truncated
responses as `malformed_response` without hanging (per-operation
timeouts). **HTTPS is not supported** — `https://` is the defined
error `https_unsupported`; there is no home-grown TLS. POST bodies
cap at ~32 KiB (the send cap, `request_too_large`). M13 adds
`http_serve_once(listener, handler, timeout_ms)`: one request on a
`try_tcp_listen` handle, handler receives `{method, path, headers,
body}` and returns a str body (200) or `{status, body}`; head cap
32,768 bytes, body cap 262,144, no chunked requests, connection
always closed after the reply (`malformed_request` /
`request_too_large` / `invalid_response` protocol errors).

`std/db.n3` is a real embedded tabular engine in pure NOD3 (tables,
insert/select with bound where/order/limit/offset, update, delete,
one-level transaction with rollback, atomic save via
`try_write_text_atomic`). **It is not SQLite and its file format is
not SQLite-compatible.** There is no SQL string language, so
injection is impossible by construction: `where_value` is always
bound data compared literally. Limits: 64 tables, 24 columns, 100,000
rows/table, scalar cells only (nil/bool/num/str), one process at a
time (no inter-process locking); on IR79 the database file is bounded
by the 4 MiB `try_read_text` cap on both backends (M13). `std/sqlite.n3`
is the declared-blocked SQLite interface: `sqlite_available()` is
false and every call returns `sqlite_unavailable`. Evidence
updated M13 blocco 3 (2026-12-12): the network is available and the
official amalgamation was obtained and verified outside the repo —
`sqlite-amalgamation-3550000.zip` (SQLite 3.55.0, public domain,
3,076,745 bytes, SHA3-256
`d1ae05ff834bde94ce8d795034d3727ea12fae09711b96703539ba580b824214`,
matching sqlite.org) containing `sqlite3.c` (9,796,105 bytes) and
`sqlite3.h` (699,967 bytes). A standalone feasibility build
(`gcc -O2 proto.c sqlite3.c -lm -lpthread -ldl`) works
(`sqlite 3.55.0 sum=42`) but takes ~38 s and produces a ~1.2 MB
binary, so `#include`-ing the amalgamation into every generated
program is not viable; General integration needs a separately
compiled/cached object and a build-flow change. Vendoring adds
~10.5 MB to the repo. The native PE64 side has no SQLite import
surface: the hand emitter cannot embed 9.8 MB of C, and the only
candidate, the `winsqlite3.dll` shipped with Windows, is an
undocumented, version-varying dependency that has not been probed
on Windows here. Integrating General-only would break the parity
contract, so nothing was integrated: vendoring + native surface is
Dario's decision (`RELEASE_GATE.md` section E, with exact
commands). `tests/network_integration.py` still re-checks that no
`sqlite3.h`/amalgamation is in the repo/build environment.

## Numeric builtins (M13 blocco 3)

`sin cos tan asin acos atan atan2 sinh cosh tanh log log10 exp pow`
join `sqrt abs floor ceil` on both backends (72 builtins total).
General uses the C library; IR79 uses x87 instructions
(`src/nod3_ir60_native_math.h`, same no-CRT-import pattern as
`sqrt`/`floor`: no msvcrt/ucrt surface is added). The native emit
sets the x87 control word explicitly (PC=64-bit, RC=nearest,
exceptions masked) and restores it, because the host default
differs (Windows 0x027F PC=53-bit; some emulators 0x0000 PC=24-bit,
which degrades `exp`/`asin`/`sinh` to ~1e-8).

Domain contract, identical on both backends: out-of-domain and
overflow are runtime errors (exit 2), never silent inf/nan — the
same rule as division by zero. `sin/cos/tan` require `|x| <= 1e7`
(declared bound: x87 argument reduction accuracy; libm could go
further, parity could not), `asin/acos` require `|x| <= 1`,
`log/log10` require `x > 0`, `exp/sinh/cosh` overflow is an error
and underflow is 0, `tanh` saturates to +-1, `pow` defines
`0^0 = 1` and rejects `0^negative` and negative base with
non-integer exponent; `atan2(0,0) = 0`. Integer exponents with
`|y| <= 4096` are exact squaring on the native side. Last-ulp
results may differ between libm and x87 (divergence 8 below):
corpus case `math_builtins` rounds to 12 decimal digits in the
program, which is the declared tolerance; domain/overflow cases
are `math_domain_log`, `math_domain_pow`, `math_overflow_exp`.
`std/sort.n3` is a bottom-up merge sort since M13 blocco 3
(O(n log n), stable, input never mutated, `sort_num_desc` is the
exact reverse of `sort_num`); `std/test.n3` is the minimal
unit-test framework (named assertions, pass/fail counts, summary,
`test_exit` exits 0/1 via `exit()`). The 14 new names are reserved
identifiers like every builtin (std/math.n3's `pow_int` parameter
was renamed `exp` -> `exponent`); user code declaring variables or
functions with these names must rename them.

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

**Status: execution proven locally (M13 blocco 3), not in CI.**
Evidence (2026-12-12): wasi-sdk 25.0 was downloaded outside the
repo (`wasi-sdk-25.0-x86_64-linux.tar.gz`, 114,450,290 bytes,
SHA-256 `52640dde13599bf127a95499e61d6d640256119456d1af8897ab6725bcf3d89c`)
and, with `WASI_SDK_PATH` pointing at it plus Node WASI,
`tests/wasm_parity.py --require` runs **60 PASS, 0 FAIL,
8 SKIPPED** of 68 corpus cases (skips are the declared
socket/process/unicode exclusions below). Running it for real
found and fixed two latent bugs: the runtime excluded `__wasi__`
from `_POSIX_C_SOURCE`, so wasi-libc hid `setenv`/`unsetenv` and
every case failed to build; and wasi-libc's default 64 KiB stack
trapped deep recursion/call chains, so `tools/wasm_target.py` now
links an 8 MiB stack (`-Wl,-z,stack-size=8388608`, emcc
`-sSTACK_SIZE=8388608`). Without a toolchain the harness still
reports a defined SKIP with probe evidence, never a fake PASS.
The toolchain is not vendored and WASM is not a CI job yet; that
remains a decision (`RELEASE_GATE.md` section E).

Declared WASI surface (preview 1): core language and data stdlib,
file I/O under preopened directories, env, args, stdin, clock and
sleep are expected to work through wasi-libc. There are no sockets
and no processes: `try_tcp_*` returns `network_unsupported` (after
the usual host/port/timeout validation), `try_run` returns
`process_unsupported` (after argv/timeout validation), and
`try_claim_file_lock` returns `lock_unsupported`; `getpid()` returns
1. Corpus exclusions follow: `network_errors`, `network_tcp`,
`std_http`, `network_server`, `network_server_errors`,
`std_http_server`, `system_run`, plus `unicode_filename` (host
filename encoding). HTTPS remains unsupported everywhere (M10).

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
8. **Transcendental last ulp.** General numeric builtins use the
   platform C library, IR79 uses x87 instructions; results can
   differ in the last ulp (and libm results can differ between
   operating systems). Domain/overflow behaviour is identical;
   programs that print transcendental results should round (the
   corpus rounds to 12 decimal digits, case `math_builtins`).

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

- Builtin count: 72 names in General, IR37, LLM_SPEC, arity table
  and GBNF grammar alike (`tests/check_consistency.py`), recounted
  M6 at 36, extended by the 14 M9 system, 4 M10 network and
  18 M13 builtins. Historical reports keep their dated counts;
  history is not renumbered.
- README still describes IR79 as "opt-in experimental" (its historical
  sections predate M4); this document is normative for target status.
  Rewriting README's current-facing head is doc debt, not a semantic
  question.
