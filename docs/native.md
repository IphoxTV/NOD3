# Capability packs and typed native declarations (M14)

NOD3's core stays small: no FFI free-for-all, no vendored giants, no
link-time dependencies. What M14 adds is one enabling architecture —
**capability packs** — plus three packs built on it
([https.md](https.md), [sqlite.md](sqlite.md), [event.md](event.md)).
This file is the mini-spec for the architecture and the typed native
interface; `LLM_SPEC.md` only names them.

## The pack rule

A pack is an isolated runtime header (`include/nod3_pack_*.h`) plus a
`std/*.n3` module. The frontend emits `#define NOD3_PACK_<X>` into the
generated C **only when the program uses the pack**, so a program that
uses none of them compiles the pre-M14 runtime, links nothing extra,
and pays nothing (core benchmarks unchanged, see `bench/benchmark.py`).

Packs that need a system library (OpenSSL, SQLite) load it **at
runtime by declared base name** through one loader
(`include/nod3_pack_native.h`): `libssl.so.3` / `libssl.dylib` /
`libssl-3-x64.dll`, `libsqlite3.so.0` / `libsqlite3.dylib` /
`sqlite3.dll`. Nothing is linked at build time, so the same binary
runs with or without the library; absent library = the pack's defined
unavailable error (`https_unavailable`, `sqlite_unavailable`), never a
crash and never a silent fallback. On Windows the search is
restricted to System32 + the application directory
(`LoadLibraryExA` with `LOAD_LIBRARY_SEARCH_SYSTEM32 |
LOAD_LIBRARY_SEARCH_APPLICATION_DIR`, blocco C): the default
order also searches the current directory and PATH, so a stray
`ssl.dll` in the cwd would shadow the declared library; a DLL
bundled next to the executable stays loadable. POSIX `dlopen`
by base name never searches the cwd, but it does follow the
loader path (`DT_RPATH`, `LD_LIBRARY_PATH`/`DYLD_LIBRARY_PATH`,
cache, default directories): whoever controls the process
environment can shadow a declared library on POSIX (the loader
ignores those variables for setuid binaries). On Linux the
candidate order tries versioned sonames before the unversioned
`.so` (`libssl.so.3` before `libssl.so`, likewise
`libsqlite3.so.0`, `libm.so.6`), so a dev symlink or an
`LD_LIBRARY_PATH` copy does not shadow the declared system
version; a library that only ships `libfoo.so` still loads,
tried last. On Linux with glibc < 2.34 the
generated C carries a `NOD3-LINK: dl` marker and `tools/nod3.py` adds
`-ldl`; manual builds add `-ldl` themselves on such systems.

Each pack declares the exact C ABI surface it resolves (opaque types,
stable public symbols). If any symbol is missing the whole pack is
unavailable rather than half-working.

## Typed native declarations

```nod3
capabilities native;
native fn c_hypot(x: num, y: num) -> num from "m" symbol "hypot";
native fn c_strlen(s: str) -> int from "c" symbol "strlen";
fn main() -> int { print(c_hypot(3, 4), c_strlen("nod3")); return 0; }
```

Rules, all enforced at compile time (`file:line:col`):

- Root file only, top level, at most 64 declarations, at most 8
  parameters. Parameter and return types are **required**:
  `num`/`int`/`bool`/`str`/`handle`/`bytes`/`i32`/`f32` parameters
  (plus `out handle`, below), and the same set minus `bytes` plus
  `nil` (C `void`) as return. C mapping: `num`→`double`,
  `int`→`long long`, `bool`→`int`, `str`→`const char*`,
  `handle`→`void*`, `bytes`→`const unsigned char*`, `i32`→`int`,
  `f32`→`float`. Declare `i32`/`f32` when the C prototype really
  is `int`/`float`: reading a C `int` return as `int` (`long long`)
  loses the sign of negative error codes, which is exactly what
  ALSA-style status returns need.
- The `native` capability must be declared explicitly. Legacy
  full access (no `capabilities` declaration) does **not** cover
  native declarations: a program loads only libraries it declares in
  two places.
- Library is a **base name only** (`[A-Za-z0-9_.-]`, no path, no
  slash, no `..`); the runtime derives the platform file name
  (`"m"` → `libm.so.6`/`libm.dylib` on POSIX; on Windows there is no `m.dll`, so `"m"` resolves to the CRT — `ucrtbase.dll` first, `msvcrt.dll` fallback, with symbol lookup falling back across both since a math symbol may be exported by only one). On macOS
  a base name that is a system framework (`"AppKit"`, `"OpenGL"`,
  `"AudioToolbox"`) resolves to
  `/System/Library/Frameworks/<name>.framework/<name>` first, so
  Cocoa/OpenGL/CoreAudio are declarable the same way (blocco A:
  `examples/general/native_gl_cocoa.n3`,
  `native_audio_cocoa.n3`); `"objc"` reaches libobjc, and
  `objc_msgSend` may be declared under several typed names. `"c"` is
  the process-global symbol table on POSIX (`RTLD_DEFAULT`: libc
  plus everything already loaded globally, e.g. libm) and
  `ucrtbase.dll`/`msvcrt.dll` on Windows. There is no user-facing
  `dlopen`: NOD3 code cannot name a library at runtime and cannot
  resolve an undeclared symbol.
- The declaration becomes a normal typed NOD3 function: arity and
  statically known argument types are checked at compile time, values
  are checked again at the boundary, and it can be used as an `fn`
  value. Returns are validated: finite `num`
  (`native num return non-finite`), `int` within ±(2^53−1),
  non-null `str` of at most 1 MiB, copied after a **bounded** scan
  of at most 1 MiB + 1 bytes (`native_null_return`,
  `native str return too large`), else a defined runtime error,
  exit 2.
- Missing library/symbol at first call: defined runtime error
  `native_library_unavailable: <lib> (<symbol>)` /
  `native_symbol_unavailable: …`, exit 2.
- **Known libc/libm signatures are checked and adapted** (leva 5,
  `bench/debolezze/REPORT.md`): when the library is `"c"`, `"m"`,
  `"msvcrt"` or `"ucrtbase"` and the symbol is one of ~300 known
  ISO C/POSIX functions, the declared signature must match the
  true prototype in arity and category, or compilation fails with
  both signatures named. The call then goes through the **true**
  C signature with boundary conversions, which fixes widths the
  declared mapping cannot express: `strcmp` returns C `int` and
  now sign-extends (`-1`, not `4294967295`); `sinf` takes/returns
  `float`, converted to/from `num`; a pointer return may be
  declared `int` (opaque handle, e.g. `fopen`/`fclose`) or `bool`
  (non-null test, e.g. `getenv`); an `int` argument bound for a C
  `int`/`unsigned int` parameter is range-checked instead of
  truncated. Variadic functions (`printf`, …) may declare only
  their fixed parameters — there is no variadic declaration, and
  a non-variadic prototype would not set up the variadic ABI.
  Known data objects (`stdin`, `environ`, `errno`, …) are rejected
  as symbols: they are not functions. Long-double functions
  (`sinl`, …) are rejected: not declarable in NOD3 types. The same
  symbol name in any other library is not checked (it may be a
  different function) and keeps the declared mapping.
- **Trust boundary, declared — `native fn` is trusted FFI, not a
  sandbox:** for unknown libraries/symbols a declaration is still
  a promise about a C signature the compiler cannot verify. A
  wrong signature that faults is contained by the runtime guard
  below (`native_call_fault`, exit 2); one that does not fault
  returns garbage or corrupts memory exactly as in C itself. With
  `capabilities native` you can declare e.g. `system` from libc
  (correct signature) and execute it: that is arbitrary native
  code, by design; the known-signature table checks signature
  truth, it is not a permission list, and dangerous symbols are
  not denied (a denylist would be bypassable through any other
  library). Capability file roots and agent budgets are **not**
  enforced inside a native call — which is why `intent agent`
  refuses the `native` capability at compile time. The capability
  + declaration make the promise explicit, greppable, and absent
  by default; they do not sandbox native code. Only declare
  signatures you have verified against the library's own
  headers/documentation.

### Handle, bytes, out handle (FFI front)

Pointer-shaped C APIs (ALSA, SDL, most C libraries) are declarable
honestly, without a per-library pack:

```nod3
capabilities native;
native fn pcm_open(pcm: out handle, name: str, stream: i32,
                   mode: i32) -> i32 from "asound" symbol "snd_pcm_open";
native fn pcm_writei(pcm: handle, buf: bytes, frames: int) -> int
    from "asound" symbol "snd_pcm_writei";
```

- **`handle`** is an opaque C pointer carried as a NOD3 integer:
  `0` is NULL, `-1` the common error sentinel (`MAP_FAILED`). A
  pointer that fits the exactly-representable integer range
  (≤2^53−1) is carried raw. A pointer outside it — Windows x64
  kernel handles (`HWND`, `HDC`) are 32-bit values sign-extended
  to 64 bits, so one with the top bit set sits at
  `0xFFFFFFFFxxxxxxxx`, which no double spells exactly — is
  registered by the runtime and carried as a stable negative id
  (`-2`, `-3`, …; same pointer, same id, equality preserved);
  passing it back decodes to the exact pointer bits. The graphics
  pack's `native_handle`/`native_aux` use the same encoding. An
  id this process never issued, a non-integer or a value beyond
  ±(2^53−1) is a defined runtime error
  (`native handle argument invalid`), never a cast. NOD3 code
  cannot dereference a handle — store it, compare it (`h == 0`),
  pass it back. It is deliberately **not** generation-checked: the
  `native` capability is already arbitrary native code, so a forged
  integer is the declarer's own promise (trust boundary above);
  validation catches type confusion before the call, not malice.
  The legacy spelling (pointer declared `int`) keeps working.
- **`bytes`** is a list of integers 0–255 copied into a temporary
  `const unsigned char*` buffer for the call, then freed (cap
  16 MiB; a non-byte element is a defined error naming its index;
  an empty list yields a non-null buffer). It is **input-only**:
  callee writes are lost, so against a known libc/libm signature
  the compiler rejects `bytes` for known output buffers (`fread`,
  `memcpy` destination, `read`, …) with a repair pointing at
  `handle`. Length is **not** implicit — declare a separate `int`
  parameter, as the C prototype does. A `bytes` **return** is a
  compile error: without a length there is nothing safe to copy;
  return `handle` (or `str` for C strings) instead.
- **`out handle`** is a `void**` parameter the caller does **not**
  pass: the wrapper passes the address of a NULL-initialized local
  and returns the stored pointer after the call. A lone `out
  handle` with a `nil` return *is* the result (a `handle`);
  otherwise the result is a list — declared return first when
  non-`nil`, then each out handle in declaration order — so
  `pcm_open` above returns `[rc, pcm]`, with `pcm == 0` when the
  callee failed without storing. Only handles can be `out`:
  `out int` and friends are compile errors with a repair.
- Against a known libc/libm signature, `handle`/`bytes`/`out
  handle` must land on a true pointer parameter/return and
  `i32`/`f32` on a true `int`/`float`, or compilation fails naming
  both signatures — the known table now checks pointer/width
  categories, not just arity.

### Verifying declarations against a header: `tools/nod3ffi.py`

For a library outside the known table, the header is the ground
truth and the tool checks against it before anything runs:

```sh
python3 tools/nod3ffi.py /usr/include/alsa/pcm.h --lib asound
python3 tools/nod3ffi.py --check /usr/include/alsa/pcm.h prog.n3 --lib asound
```

The first generates declarations from the header's simple
prototypes (`T*`→`handle`, `T**`→`out handle`, `const char*`→`str`,
`const unsigned char*`/`const void*`→`bytes`, `int`/enum→`i32`,
`float`→`f32`, `long`/`size_t`/`unsigned int`→`int`; `--json` for
the verification table). Prototypes that cannot be declared
honestly — variadic, function pointers, struct by value, unknown
bare types — are listed as skipped with the reason, never silently
approximated; macros and complex declarations are not parsed
(declared boundary). `--check` verifies every declaration in a
program against the header and reports a mismatch as `file:line`
with the expected declaration as repair, exit 1 — a wrong signature
is caught there instead of segfaulting in foreign code.

### Without a header: audit, metadata, runtime guard

No header does not mean no evidence; three mitigations narrow the
trust, none of them verification:

```sh
python3 tools/nod3ffi.py --audit prog.n3 [--strict] [--json] [--no-probe]
```

- **Audit classification.** Every declaration is reported
  `verified-known` (in the compiler's libc/libm table, parsed
  from `src/nod3_capabilities.h` so it cannot drift) or
  `UNVERIFIED`, with risk flags (str return dereference, handle
  parameters, dangerous symbol names like `system`/`dlopen`).
  Symbol existence is probed by loading the declared library
  (initializers run, as at the program's first native call;
  `--no-probe` skips loading). `--strict` is the CI gate: exit 1
  on any unverified declaration, missing symbol, or
  object-as-function below.
- **ELF metadata.** The library file found here is parsed
  directly (`.dynsym`, never loaded): a symbol that is a data
  `OBJECT`/`TLS`/`COMMON` there is not a function however it is
  declared, and audit flags it as a strict failure; `FUNC` type
  and size are reported, absence from `.dynsym` is a risk flag.
  PE/Mach-O metadata is not parsed (declared): on Windows/macOS
  the metadata state is `not-probed`.
- **Runtime fault guard.** An unverified declaration's call (and
  its return validation, bounded str scan included) runs inside
  a guard: SIGSEGV/SIGBUS on POSIX, access violation via VEH on
  Windows (compile-shaped, not yet executed on real Windows)
  becomes the defined runtime error `native_call_fault: <name>
  faulted inside the foreign call ...`, exit 2, instead of a
  bare crash. Known libc/libm declarations skip the guard (zero
  overhead). This is containment, not verification: memory may
  already be corrupted before the fault, and a wrong signature
  that does not fault is not caught. `NOD3_NATIVE_NO_GUARD=1`
  disables arming (core dumps while debugging foreign code).
  Evidence: `tests/sistema_ffi_integration.py` no-header section
  (fault contained, guard-off raw SIGSEGV, audit/metadata/strict
  verdicts against a custom library).

General C11 only: PE64 IR79 rejects native declarations and the pack
builtins at compile time by name (declared divergence, `TARGETS.md`).
WASI has no dynamic loading: packs report their unavailable errors.

Serious working examples: `examples/general/native_packs.n3`,
`examples/general/native_audio.n3` (real ALSA playback: synthesis
from `std/audio.n3`, frames written through `out handle`/`bytes`;
device absent is a defined error, the ALSA `null` plugin device
needs no hardware), `native_audio_winmm.n3` /
`native_audio_cocoa.n3` (WinMM/NSSound playback), and
`native_gl_glx.n3` / `native_gl_wgl.n3` / `native_gl_cocoa.n3`
(OpenGL context + exact-pixel readback proof on each platform;
blocco A, `docs/graphics.md`).
Evidence: `tests/blocco_a_integration.py` (CI, all platforms),
`tests/m14_packs_integration.py`,
`tests/sistema_ffi_integration.py` (32 checks incl. no-header
guard/audit/metadata),
`bench/debolezze/test_leva5_native.py`, `bench/sistema_ffi/`
(boundary overhead: handle+i32 ≈60 ns/call vs ≈45 for the legacy
int spelling, bytes 1 KiB copy+validate ≈3.7 µs vs ≈0.65 µs for
`str`, out handle ≈ handle return).
