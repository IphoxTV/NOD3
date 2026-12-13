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
  `num`/`int`/`bool`/`str` parameters, plus `nil` (C `void`) return.
  C mapping: `num`→`double`, `int`→`long long`, `bool`→`int`,
  `str`→`const char*`.
- The `native` capability must be declared explicitly. Legacy
  full access (no `capabilities` declaration) does **not** cover
  native declarations: a program loads only libraries it declares in
  two places.
- Library is a **base name only** (`[A-Za-z0-9_.-]`, no path, no
  slash, no `..`); the runtime derives the platform file name
  (`"m"` → `libm.so.6`/`libm.dylib`/msvcrt candidates). `"c"` is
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
  a promise about a C signature the compiler cannot verify, and a
  **wrong declared signature there segfaults instead of producing
  a defined error**, exactly as in C itself. With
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

General C11 only: PE64 IR79 rejects native declarations and the pack
builtins at compile time by name (declared divergence, `TARGETS.md`).
WASI has no dynamic loading: packs report their unavailable errors.

Serious working example: `examples/general/native_packs.n3`.
Evidence: `tests/m14_packs_integration.py`,
`bench/debolezze/test_leva5_native.py`.
