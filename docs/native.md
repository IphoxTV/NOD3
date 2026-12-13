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
by base name never searches the cwd. On Linux with glibc < 2.34 the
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
  slash); the runtime derives the platform file name (`"m"` →
  `libm.so`/`libm.dylib`/`msvcrt` candidates, `"c"` → the process C
  library). There is no user-facing `dlopen`: NOD3 code cannot name a
  library at runtime and cannot resolve an undeclared symbol.
- The declaration becomes a normal typed NOD3 function: arity and
  statically known argument types are checked at compile time, values
  are checked again at the boundary, and it can be used as an `fn`
  value. Returns are validated: finite `num`, `int` within ±(2^53−1),
  non-null `str` of at most 1 MiB (copied), else a defined runtime
  error (`native_null_return`, …).
- Missing library/symbol at first call: defined runtime error
  `native_library_unavailable: <lib> (<symbol>)` /
  `native_symbol_unavailable: …`, exit 2.
- **Trust boundary, declared — `native fn` is trusted FFI, not a
  sandbox:** a native declaration is a promise about a C signature
  the compiler cannot verify against the library. With
  `capabilities native` you can declare e.g. `system` from libc and
  execute it: that is arbitrary native code, by design. A **wrong
  declared signature segfaults instead of producing a defined
  error** — measured in the audit2 security front
  (`bench/audit2_sec/REPORT.md`, residual, medium severity):
  declaring `strlen -> str` (the real `strlen` returns an integer,
  not a string pointer) crashes the process. This cannot be fixed
  in the frontend without knowing the true signature, so the
  boundary is stated here, where `native` is documented: the
  capability + declaration make the promise explicit, greppable,
  and absent by default; they do not sandbox native code, and a
  wrong signature is undefined behaviour in C, exactly as in C
  itself. Only declare signatures you have verified against the
  library's own headers/documentation.

General C11 only: PE64 IR79 rejects native declarations and the pack
builtins at compile time by name (declared divergence, `TARGETS.md`).
WASI has no dynamic loading: packs report their unavailable errors.

Serious working example: `examples/general/native_packs.n3`.
Evidence: `tests/m14_packs_integration.py`.
