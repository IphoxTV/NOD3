# NOD3 targets and parity contract

Status: declared 2026-12-11 (M4, steps 1-3). This document names **one**
reference language and **one** official native profile, so "parity" has a
referent. Everything else is historical or experimental.

Current state 2026-12-13: head `e51ef03`, CI run #48 green (Linux
GCC/Clang, Windows MSVC + PE64 parity over the 78-case corpus; macOS
non-blocking). The local `.github/workflows/ci.yml` additionally
defines a `linux-extended` job that is **not uploaded** (no
`workflows` permission in the GitHub integration; upload needs
the maintainer via browser), so CI #48 is not evidence for the extended
suites. Reproducible current numbers: `bench/numeri/README.md`.

## Declared targets

| Target | Role | Entry point |
|---|---|---|
| **General C11** | The language. Reference semantics; portable to Linux/macOS/Windows via any C11 compiler. | `nod3c --general source.n3 program.c`, then `cc program.c` |
| **PE64 IR79** | Official native target: tagged values + auto-GC + ASLR + unwind, direct Win64 PE, no C compiler needed. | `nod3c_unified --ir79-native-auto-gc-aslr-unwind source.n3 program.exe` |
| PE64 IR80 | Experimental historical profile: strict UTF-8→UTF-16 WinAPI-W file paths (now also in IR79, Fronte C) but rejects the M9/M10 system/network builtins. Not the contract. | `--ir80-native-unicode-files` |
| WebAssembly/WASI | General C11 compiled to wasm32-wasip1 (M11): same language, WASI preview 1 surface limits declared below. Execution proven locally with wasi-sdk 25.0 + Node WASI (dated run below); not a CI job, toolchain not vendored. | `python tools/nod3.py wasm program.n3` |
| Legacy GP36 / IR42 / IR43 / IR74-76 / IR59 | Frozen historical profiles. Byte-identity and old receipts are preserved; new semantics work does **not** go here. | various `--irNN-*` flags |

General and the IR37 native lowering are two body-compilers over a shared
tokenizer/import/signature front-end, so parity is a continuously tested
property, not a structural one. The corpus in `tests/parity/` is that test.

## Definition of parity

For a corpus case, General and IR79 are at parity when all of these match:

1. **stdout**, after CRLF→LF normalization;
2. **exit code** (runtime errors exit 2 on both);
3. **declared output files** (exact bytes, listed in the manifest).

Not part of parity: stderr/error message text (since blocco C the
PE64 agent budget trace also carries `(file:line)` per frame and
the frames-total line, byte-identical to General in the emulator
gate; non-budget PE runtime errors remain a silent exit 2),
compile-time
diagnostic wording, performance, binary size, GC timing. A case that is known to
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
| Functions | 1024 | 1024 (maturita2 B, was 256; tree-shaking keeps only functions reachable from `main`, literals compacted to referenced ones, so std imports no longer consume the ceiling with dead code) |
| Parameters per function | 24 | 24 (M13, was 4; unwind frame vars below still bound params+locals) |
| Locals per function | 2048 slots | 64 |
| String literals | <1024 bytes each, no declared count cap | 2048 slots total (M13, was 32 default / 48 `try_*` / 512 system tiers), <=1023 bytes each; record labels share the slots; 10 slots are private runtime names, so 2038 user literal occurrences (not deduplicated) with no `try_*` table, 1997 with the M9 system table, 1979 with the M13 network table (minus 2 per record type, graph node slots, and one per declared capability root); the 1 MiB `.data` section is the real bound for many/long literals |
| Unwind frame vars | n/a | params + locals + hidden slots; frame <=560 bytes (maturita2 B: split allocation past the 240-byte UWOP_SET_FPREG nibble limit; structural unwind simulation only, real Windows RtlVirtualUnwind unverified) |
| Emitted code / relocations | C compiler decides | code buffer 4 MiB, 65536 relocation/runtime-check slots and 65536 call/branch/GC/formatter patch slots (maturita2 B, was 1 MiB/32768); PE section trimmed to emitted bytes. Per-function IR cap 4096 ops / 512 labels, so the generated closure dispatch bounds very large closure sets before the function ceiling |
| Record types × fields | 256 × 24 | bounded by label slots above |
| Graph modules / nodes / inputs | 12 modules | 12 modules (M13, was 4), 16 nodes, 4 inputs/seek axes |
| File read / text ops | 4 MiB | 4 MiB (M13, was 32 KiB; stdin 1 MiB on both) |
| List / map size | up to ~1M entries | segments of 128 / 32 with checked growth |
| Recursion | explicit cap 256, clean runtime error | no declared cap (Windows stack) |
| Heap budget | 64 MiB | 64 MiB |
| Builtins | 100 | same 100 names known to the IR (36 through M8, +14 system builtins in M9, +4 network builtins in M10, +4 binary-I/O/TCP-server and +14 numeric builtins in M13, +7 M14 Blocco A capability-pack (5 `try_sqlite_*` now on both backends, `try_poll`/`try_https_request` General only), +5 M14 Blocco B graphics (General only), +6 M14 Blocco C dense-array (both backends), +2 SUPERARE blocco 5 binary-TCP builtins (General only, rejected by name on PE64) +7 thread-pack builtins and +1 try_gfx_clipboard (General only) (both backends since Blocco C; PE64 thread blob, emulator-verified, real Windows unverified)) |
| Function values / closures | lambda arity <=23, captures <=256 | lambda arity <=23 (env + params <= 24, M13), captures <=256; each lambda/reference + one dispatch counts toward the 1024-function ceiling (dead-code lambdas stay reachable through dispatch: shaking is conservative there) |

## Capabilities and sandbox (M9)

A program may declare, once, at top level in the root file (after
imports): `capabilities file_read "data", file_write "out", env,
process, stdin, network;` Categories are `file_read`, `file_write`,
`env`, `process`, `stdin`, `network` (the six `try_tcp_*` builtins,
plus M14 `try_poll`/`try_https_request`), `native` (M14 typed
`native fn` declarations; legacy full access does not cover it), and
`graphics` (M14 Blocco B `try_gfx_*`; legacy full access does not
cover it either, and `try_gfx_save` also needs `file_write` with its
path under the write roots), and `thread` (thread pack
`try_thread_*`; legacy full access does not cover it either, and
agent mode refuses it). `try_sqlite_open` requires both
`file_read` and `file_write`. Enforcement is in the shared front-end, so both backends
reject identically at compile time (`file:line:col`) when a builtin
needs an undeclared category. Since maturita2 D enforcement is by
reachability from `main`/script top level (direct/transitive calls,
callbacks, closures, qualified aliases): effect builtins inside
unreachable imported functions do not force the declaration, while a
reachable imported effect without declaration stays a compile error.
Resolution is by name, conservatively: ambiguity counts as reachable
(false refusal possible, never false permission). A library checked
without `main` counts everything reachable. `capabilities;` = none.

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
it. Roots are not a substitute for OS permissions. Exception
(blocco C): an anchored root (`"./data"`, below) is
symlink-resolved on POSIX in every mode, not only agent mode —
anchoring is the confinement a program opts into by source
location. Plain cwd roots stay lexical outside agent mode.

A root written `"./data"` is anchored to the directory of the root
source file, captured at compile time (maturita2 D); paths are still
written `data/a.txt` (or `./data/a.txt`). A plain `"data"` root stays
cwd-relative, as before. Anchoring means a distributed binary points
at the build-time source directory. **Declared divergence:** backends
without anchoring (PE64 IR79, IR37 bridge) reject an anchored
root at compile time with a defined error naming the divergence
(blocco C; previously a silent runtime deny) whenever a path
check for that root is emitted — fail closed, never silently
cwd-relative. The anchored path is symlink-resolved on POSIX.

System builtin limits, both backends unless noted: `try_list_dir`
max 10,000 names in OS order (std `fs_glob` sorts); `try_run` argv
max 64 strings, no `"` in arguments, timeout 1..600,000 ms, stdout
captured up to 32 KiB, no shell; `sleep_ms` 0..3,600,000; `exit`
0..255. Native only: system paths max 259 bytes ASCII (divergence
classes 2+6; `try_*` file paths themselves are WinAPI-W UTF-8
since Fronte C), `try_cwd` result max 1023 bytes, `try_set_env` name/value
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
timeouts). `https://` in `std/http.n3` is the defined error
`https_unsupported`; real HTTPS is the M14 pack `std/https.n3` over
the system OpenSSL loaded at runtime (verification always on,
hostname checked, SNI, `*_ca` variants trust one PEM CA file,
https→http redirect is `redirect_downgrade`, absent libssl is
`https_unavailable`; General only, `docs/https.md`). There is no
home-grown TLS and nothing is vendored or linked at build time.
POST bodies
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
by the 4 MiB `try_read_text` cap on both backends (M13). `std/sqlite.n3` is real SQLite since M14, as a capability pack over
the system libsqlite3 loaded at runtime by declared base name
(`libsqlite3.so.0` / `libsqlite3.dylib`; on Windows only the
System32 `winsqlite3.dll` by absolute path, search restricted to
System32, CI #25); absent library is the defined error
`sqlite_unavailable`. Parameters are always bound, transactions are
plain SQL through `sqlite_exec`, one prepared statement is cached per
handle+SQL, query caps are 10000 rows / 64 columns (`docs/sqlite.md`).
The amalgamation obtained in M13 (SQLite 3.55.0, `sqlite3.c`
9,796,105 bytes, ~38 s compile, ~1.2 MB binary) is deliberately
**not vendored**: ~10.5 MB of repo and ~38 s per database program to
replace a library every target OS ships is the sad dependency this
project refuses. Both backends since Fronte C (2026-12-13): PE64
IR79 emits a freestanding pack blob (`src/nod3_ir88_native_pack.h`,
`src/nod3_ir88_pack_blob.c`) that loads only the System32
`winsqlite3.dll` by absolute path with the search restricted to
System32, exactly like General on Windows; absence is the defined
`sqlite_unavailable`, never a stub. Evidence is emulator-only
(Unicorn dirty-stack parity, `tests/parity/pe64_emu_parity.py`, with
a `winsqlite3.dll` test double forwarding to the host libsqlite3):
execution against the real `winsqlite3.dll` on real Windows is
**not yet verified**. Corpus cases `std_sqlite_pack` and
`sqlite_errors` are `identical` in the 74-case manifest. `tests/network_integration.py` re-checks that no
vendored `sqlite3.c` is in the repo.

M14 also adds the enabling architecture (`docs/native.md`): typed
`native fn` declarations under the `native` capability (base-name
library only, required types, compile-time arity/type checks,
defined load errors, no runtime `dlopen` surface) and the single
event loop `std/event.n3` over `try_poll` (timers + TCP readiness +
`fn` callbacks, `docs/event.md`). Packs are isolated runtime headers
included only when used; a program using none of them compiles the
pre-M14 runtime and links nothing extra. Evidence is local Linux
only (`tests/m14_packs_integration.py`, `bench/m14_packs_bench.py`);
Windows/macOS pack behaviour is declared, not yet evidenced.

M14 Blocco B adds three surfaces on the same rules. Graphics
(`docs/graphics.md`): own portable C11 software framebuffer pack
(`include/nod3_pack_graphics.h`, included only when used) under the
`graphics` capability, deterministic frame hash, own PNG/PPM
encoders, input events through `gfx_present` or the event loop
(`std/graphics_event.n3`); a real window is best-effort X11 loaded
at runtime on POSIX (declared `window_unavailable` / headless
fallback otherwise, no SDL, nothing linked). Windows/macOS get
headless only until a native window backend exists. Cooperative
tasks (`docs/task.md`, `std/task.n3`, pure NOD3, both backends):
step-function tasks, channels, virtual-time timers, defined
deadlock/cancellation/budgets, no threads. Real threads
(`docs/thread.md`, `std/thread.n3`, both backends, `thread`
capability): OS threads (pthread/CreateThread) running a 1-arg fn
on deep copies of captures/argument, result/channel values copied
back, worker errors as join results, cooperative cancellation,
bounded channels with timeouts, collector paused while a worker is
alive (64 MiB budget still bounds total allocation); the
https/sqlite/graphics/array packs coexist by main-thread
confinement (every pack builtin is `thread_unsafe_builtin` inside
a worker, main may call them while workers live), while user
`native fn` declarations cannot be combined with threads
(frontend refuses by name: foreign code can call anything). Web backend
(`docs/web.md`, `std/web.n3`): routing, form/JSON bodies with
limits, signed session cookies, escaping templates, static files
under capability roots, cooperative multi-client serving with
background tasks; no TLS server (HTTPS pack is client-only).
Evidence is local Linux only
(`tests/m14_blocco_b_integration.py`, `bench/m14_blocco_b_bench.py`).

## Numeric builtins (M13 blocco 3)

`sin cos tan asin acos atan atan2 sinh cosh tanh log log10 exp pow`
join `sqrt abs floor ceil` on both backends (72 builtins at M13;
79 since the M14 Blocco A pack builtins, 84 since the Blocco B
graphics builtins, 90 since the Blocco C array builtins, 92
since the SUPERARE blocco 5 binary-TCP builtins and 99 since the
thread-pack builtins; of these, `try_poll`/`try_https_request`,
the graphics and binary-TCP builtins are General only,
while `try_sqlite_*`/`try_arr_*` run on both backends since
Fronte C and `try_thread_*` since Blocco C).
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
`$NOD3_PACKAGES/<name>/`. The compiler re-verifies the imported
module's SHA-256 at compile time against the packed manifest and,
for `vendor/`/`.nod3/packages/` trees, against `nod3.lock.json`
(`PACKAGES.md`); `nod3pkg verify --project` re-hashes installed
trees against the lockfile. Package code runs under the root program's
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
filename encoding). M14 packs on WASI: `try_poll` is
`network_unsupported`, HTTPS/SQLite/native declarations report
their defined unavailable errors (no dynamic loading in preview 1).
The corpus has since grown to 78 cases (Fronte C added
`unicode_file_ops`, `sqlite_errors`, `ml_ops_errors`; Blocco C added
the thread cases); the WASM evidence above is the dated 69-case run
and a 78-case WASM re-run (with the new unicode/sqlite/thread cases
excluded on the same declared grounds) is still owed — not claimed
here. The local workflow's `linux-extended` job runs
`tests/wasm_parity.py` without a toolchain, which is a declared
SKIP, not evidence.

## IR80 promotion: residual decision (M11)

IR80 (native Unicode filenames) was **not promoted** in M11, and
that promotion decision was never taken. Fronte C (2026-12-13)
closed the underlying divergence inside IR79 itself instead: IR79
`try_*` file paths are now strict UTF-8→UTF-16 WinAPI-W, so IR79
remains the official native profile with Unicode file paths, IR80
stays an experimental historical profile (it still rejects the
M9/M10 system/network builtins), and no IR80 promotion is needed
for filenames. Evidence is emulator-only (see divergence 1 below);
real-Windows execution is not yet verified.

M14 Blocco C closes the remaining NON rows on the same rules.
ML/data science (`docs/ml.md`, `std/ml.n3`): own dense f64 array
pack (`include/nod3_pack_array.h`, included only when used, pure
C11, no BLAS/numpy, nothing loaded), six `try_arr_*` builtins,
**no capability** (pure computation), immutable handles with
defined dimension/handle/budget errors (64 live arrays, 4M
elements each, 8M live total), linreg/k-means/2-layer MLP in
pure NOD3 over the pack. Measured vs pure Python: matmul 256
~70x, dot 1M ~54x, demo-size MLP training ~3.3x; tiny-model
training loses on call overhead (declared). Mobile
(`docs/mobile.md`) stays not covered: clang's AArch64 backend
emits real ELF objects locally, but generated hosted C11 needs a
target sysroot (Android NDK/iOS SDK/cross sysroot) that is absent
here and was not installed; no packaging/GUI/platform surface.
(Superseded for Android by SUPERARE2 blocco 5 + Blocco D/E with
an outside-repo NDK: debug/release-unsigned APK+AAB multi-ABI,
native input/lifecycle/storage/network/audio/sensors/platform
API, targetSdk 35 store-preparable — `docs/mobile.md`,
`docs/android-store.md`. iOS remains not covered; on-device
run unverified.)
The WASM bridge was re-proven on the 69-case corpus (60 PASS /
0 FAIL / 9 declared SKIPPED, ML pack PASS, sqlite pack skipped:
no dlopen in WASI). Embedded/realtime (`docs/embedded.md`) stays
not covered with measurements: hello 21,544 B / ~1 ms startup /
runs at a 16 KiB heap budget, but hosted libc is required and
tracing-GC pauses measured ~13-36 ms under churn; no
freestanding subset was faked.

## Declared semantic divergences (today)

1. **Unicode filenames — closed for `try_*` file paths (Fronte C,
   2026-12-13).** IR79 file paths are strict UTF-8→UTF-16 WinAPI-W
   (`MultiByteToWideChar` with `MB_ERR_INVALID_CHARS`), matching
   General, which opens UTF-8 paths on every platform (wide
   `_wfopen`/WinAPI-W on Windows). Corpus cases `unicode_filename`
   and `unicode_file_ops` are `identical` in the 74-case manifest,
   verified on the General arm (74/74) and on PE64 under the Unicorn
   dirty-stack emulator (`tests/parity/pe64_emu_parity.py`);
   execution on real Windows is **not yet verified**. Residual:
   the M9 system/env surface stays WinAPI-A (classes 2+6 below) —
   a non-ASCII system path/env name is the defined
   `invalid_path`/`invalid_env`, never a mojibake alias.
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

9. **Remaining General-only packs.** Typed `native fn`
   declarations, `try_poll`, `try_https_request`, the Blocco B
   `try_gfx_*` graphics builtins, and the binary-TCP
   `try_tcp_send_bytes`/`try_tcp_recv_bytes` builtins are
   implemented on General C11 (system libraries loaded at runtime
   by declared base name where needed) and rejected at compile
   time by name on PE64 IR79. The `try_sqlite_*`, `try_arr_*`
   and `try_thread_*` packs are **no longer in this class**:
   since Fronte C (2026-12-13) PE64 IR79 emits sqlite/array
   from a freestanding pack blob (SQLite via the System32
   `winsqlite3.dll` by absolute path, absence =
   `sqlite_unavailable`; the array pack is pure computation),
   and since Blocco C (2026-12-13) the thread pack from a
   freestanding thread blob (`src/nod3_ir90_thread_blob.c`:
   CreateThread/SRW/condition-variable/TLS imports only when
   used, copy semantics, channels, cooperative cancellation;
   declared PE64 differences: generic
   `worker_error: runtime error` message text and cancellation
   checked at function entries/IR labels instead of every
   statement). Thread + sqlite/array pack coexistence is the
   same main-thread confinement on both backends (pack builtin
   in a worker = `thread_unsafe_builtin`; `try_sqlite_available`
   in a worker is a runtime error, generic message on PE64).
   The internal raster primitive `__raster_shaded` (not a
   public builtin: the 100-name surface is unchanged) is in
   the same class: implemented in the General and freestanding
   runtimes as an exact C replica of the shaded branch of
   `std/gfx3d.n3` `g3_render_core`, refused at compile time
   by name on PE64 IR79 (no native blob). No parity-corpus
   case uses it; `std/scene3d.n3` reaches it only through the
   compiled path (`s3_compile`/`s3_render_compiled`), while
   the classic pure-NOD3 `s3_render`/`g3_render_shaded` route
   remains PE64 (tree-shaking drops the compiled path when
   unreachable, verified by
   `tests/raster_shaded_integration.py`). The internal keyed-sort
   primitive `__sort_keyed` behind `std/idiom.n3`
   `sort_by`/`sort_desc_by` (flat key decoration, numeric radix /
   string merge in the General and freestanding runtimes) is
   likewise refused by name on PE64 IR79 (no native blob yet):
   a PE64 program calling sort_by/sort_desc_by is a compile-time
   refusal, declared here, not a silent divergence; sort_num/
   sort_str/sort_with remain pure NOD3 and PE64-safe.
   The internal string/list primitive `__strlist_op` is in the
   same class: one kind-multiplexed native form (not a public
   builtin: the 100-name surface is unchanged) behind existing
   `std/` wrappers — `std/idiom.n3` `chars`, `pop_list`/`take`/
   `drop`/`copy_list`, `index_of`, `extend_list`, `index_by`,
   `merge_maps`, `count_by`, `group_by`, `group_sum` (and
   `group_count` through it), `std/text.n3` `trim`/
   `starts_with`/`ends_with`/`replace`, and `std/list.n3`
   `contains_value`/`count_value`/`reverse_list` — implemented
   in the General and freestanding runtimes and refused at
   compile time by name on PE64 IR79 (no native blob yet):
   `internal primitive __strlist_op is General-only
   (string/list ops): not available on PE64 IR79`. A PE64
   program reaching any of those wrappers (directly or through
   another `std/` function that calls one) is therefore a
   compile-time refusal, declared here, not a silent
   divergence; no program silently changes meaning, and the
   wrappers' names, signatures and General-backend semantics
   are the public contract either way.
   Corpus cases `std_sqlite_pack`, `sqlite_errors`,
   `std_ml_pack`, `ml_ops_errors`, `thread_pack`,
   `thread_channel`, `thread_copy_cancel`,
   `thread_worker_error` and `thread_pack_coexistence` are
   `identical` in the parity manifest — PE64 arm verified under the Unicorn emulator
   only (cooperative guest-thread scheduler for the thread
   cases: it proves blob logic and the WinAPI surface, not
   true parallel execution or preemption), real Windows
   **not yet verified**. The remaining class is a scope
   divergence, not a semantic one: no program silently changes
   meaning between backends. `std/task.n3` is pure NOD3 and runs on
   both; `std/web.n3` serving uses `try_poll`, so it is General-only
   in practice.

## What parity is NOT

Passing this corpus does not qualify: GC root completeness, ABI/SEH
unwind on all paths, ASLR/PE hardening, clean-Windows acceptance, or the
1.0 release. Those remain separate NO-GO gates
(`docs/history/NOD3_1_0_RELEASE_GATES.md`, `docs/history/PROJECT_CURRENT_STATUS.md`). M4 closes
when the corpus runs green on both backends in CI with only declared
divergences — nothing more is claimed.

## Coverage and release gate (M12)

Zone-by-zone coverage against Python (covered / partial / not
covered / blocked, with evidence and limits) is declared in
`COVERAGE.md`. The 1.0 evidence checklist, the complete residual
limit/divergence list, and the decisions reserved to the maintainer (IR80
promotion, license, frozen contract, clean-Windows acceptance,
WASM residuals, repo visibility) are in
`RELEASE_GATE.md`. No decision there is taken; the release remains
NO-GO / preview. M12 also extended the LLM benchmark to 15 tasks with
a Python arm (`bench/llm/README.md`, measured but not independent)
and the fuzzers to runtime-input and HTTP-response surfaces
(`tests/fuzz_extended.py`).

## Known doc debt

- Builtin count: 99 names in General, IR37, LLM_SPEC, arity table
  and GBNF grammar alike (`tests/check_consistency.py`), recounted
  M6 at 36, extended by the 14 M9 system, 4 M10 network,
  18 M13, 7 M14 Blocco A pack, 5 M14 Blocco B graphics,
  6 M14 Blocco C array, 2 binary-TCP and 7 thread-pack builtins.
  Historical reports keep their dated counts; history is not
  renumbered.
- README's current-facing head still cites CI run #33 / `d97985d` and
  the older spec sizes (13,375 + 4,345 bytes) as of 2026-12-13; the
  current state is head `e51ef03`, CI #48, spec 14,262 + 4,312 bytes
  (`bench/numeri/README.md`). This document is normative for target
  status until README is aligned.


## Agent intent on PE64 IR79 (SUPERARE2 blocco 4, 2026-12-12)

`intent agent` is parsed and capability-enforced by the shared
frontend on both backends (default deny, literal path/host checks).
Since SUPERARE2 blocco 4 the native IR79 profile also enforces the
runtime surface: ops budget (ticks at the same statement boundaries
as General), time deadline (QPC; checked every 1024 ops, before
every effect builtin and in `sleep_ms`), memory budget (charged
managed bytes in the allocator), output budget (whole print charged
before writing), audit JSON of effect builtins appended to the
supervisor-declared `NOD3_AUDIT_FILE` (opened once at init; the
program never receives the handle and cannot name or disable it),
seed virtual clock, dynamic host allowlist in connect/listen, and
`budget_exceeded` errors byte-identical to General (message, repair,
trace, exit 2). Every other unified profile (IR43/59/74/75/76/80,
IR36 native/C11) still refuses agent programs with a defined error
instead of silently dropping enforcement; `--general-auto` falls
back to General, which enforces everything.

Evidence is emulator-only so far (Unicorn, dirty 0xAA stack,
byte-identical stdout/stderr/exit/audit/files vs General, 108 PASS
in tests/superare2_pe64_agent_integration.py); execution on real
Windows is NOT verified and SKIPPED is not PASS. Residual declared
divergences: symlink resolution in the root check is POSIX-only
(PE/Windows lexical); charged memory bytes are backend accounting,
so the exact crossing point can differ from General (like
`memory_used()`), and General charges `args()` before agent init
while PE parses lazily; an audit path longer than 4095 bytes means
no audit file on PE; QPC failure disables the time budget;
General-only packs (https/poll/gfx/tcp_bytes; sqlite/arr run on
both backends since Fronte C) are rejected
by name on PE including in agent mode; non-budget PE runtime errors
remain a silent exit 2 where General prints a message and trace.
Details: docs/agent.md, bench/superare/REPORT.md.
