# SQLite pack (M14): `std/sqlite.n3`

Real SQLite from the **system library**, loaded at runtime by declared
base name (`libsqlite3.so.0` on Linux — present even without the `-dev`
package — `libsqlite3.dylib` on macOS; on Windows only the System32
`winsqlite3.dll`, loaded by absolute system-directory path with the
DLL search restricted to System32 — CI #25: no `sqlite3.dll`
candidate from the working directory or PATH is ever loaded, so a
stray/incompatible DLL cannot be called through the pack ABI).
Absent library → `sqlite_available()`
is `false` and every call returns `sqlite_unavailable`.

**Windows calling convention:** `winsqlite3.dll` is built STDCALL
(unlike upstream `sqlite3.dll`, cdecl). The pack declares every
API pointer and the authorizer callback `__stdcall` on Windows;
on x64 that coincides with cdecl (CI never saw it), on x86 — the
default Developer Command Prompt — cdecl declarations corrupted
the stack on the first multi-argument call and Ledger died at
`sqlite_open` with `0xC0000005` at offset 0 (real-machine
2026-12-14). Loading also resolves and calls
`sqlite3_initialize` (checked) before any handle exists, and
every entry point re-checks the full symbol table
(`n3g_sqlite_ready`): a partial/failed load is
`sqlite_unavailable`, never a jump through a null pointer.
General C11 only; requires `file_read` + `file_write` when
capabilities are declared.

**Vendoring decision:** the official amalgamation (SQLite 3.55.0,
`sqlite3.c` 9,796,105 bytes, ~38 s compile, ~1.2 MB binary — M13
evidence) is deliberately **not** vendored. Adding ~10.5 MB to the
repo and ~38 s to every database program's build, to replace a
library every target OS already ships, is exactly the sad dependency
this project refuses. The declared runtime surface is the stable
SQLite C API (opaque `sqlite3`/`sqlite3_stmt`); if a future target
genuinely lacks a system SQLite, vendoring can be revisited as an
opt-in pack variant with the size declared up front.

```nod3
import "std/sqlite.n3";
capabilities file_read, file_write;
fn main() -> int {
    let db: int = sqlite_open("app.db")["value"];
    sqlite_exec(db, "CREATE TABLE t(id INTEGER PRIMARY KEY, name TEXT)",
                list());
    sqlite_exec(db, "INSERT INTO t(name) VALUES (?)", list("o'reilly"));
    let rows: map = sqlite_query(db, "SELECT id, name FROM t", list());
    print(rows["value"][0]["name"]);
    sqlite_close(db);
    return 0;
}
```

API:

- `sqlite_available() -> bool`, `sqlite_version() -> str|nil`.
- `sqlite_open(path) -> map`, value = int handle (`":memory:"`
  allowed, `"file:"` URIs rejected `invalid_path`, max 16 open,
  generation-tagged: use-after-close = `invalid_handle`).
- `sqlite_exec(db, sql, params) -> map`, value
  `{changes, last_insert_rowid}`. With parameters: exactly one
  statement (`sqlite_multiple_statements` otherwise). Without: a
  whole script (DDL, `BEGIN`/`COMMIT`/`ROLLBACK` — transactions are
  plain SQL; `sqlite_begin/commit/rollback(db)` helpers included).
- `sqlite_query(db, sql, params) -> map`, value = list of row maps
  `column -> nil/num/str/list-of-bytes` (BLOB), ≤ 10000 rows
  (`sqlite_too_many_rows`), ≤ 64 columns. Duplicate column names
  overwrite: alias them.
- `sqlite_close(db) -> map`.
- **Parameters are always bound** (`sqlite3_bind_*`), never
  concatenated: `nil`, `bool`, `int`, `num`, `str`, list of bytes
  0..255 (BLOB), ≤ 128 params, SQL ≤ 65536 bytes. One prepared
  statement is cached per handle+SQL, so insert loops pay prepare
  once (like Python `executemany`).
- Errors: `sqlite_unavailable`, `invalid_path`, `invalid_handle`,
  `invalid_sql`, `invalid_params`, `sqlite_multiple_statements`,
  `sqlite_too_many_rows`, `sqlite_too_many_columns`,
  `sqlite_binary_text`, `sqlite_not_authorized`, and
  `sqlite_error: <message>` for engine errors (constraints,
  missing table, …). Busy timeout 5 s.
- **One database file, confined** (blocco C hostile audit): an
  authorizer installed at open denies `ATTACH`, `DETACH`,
  `VACUUM INTO <file>` and `load_extension`
  (`sqlite_not_authorized`), so SQL text cannot read or write
  files outside the capability roots that governed the open.
  Plain `VACUUM` stays allowed. A library without
  `sqlite3_set_authorizer` is `sqlite_unavailable` (fail
  closed).

Measured locally (`bench/m14_packs_bench.py`, median of 3, startup
included): 10000 parameterized inserts in one transaction + aggregate
query — NOD3 0.034 s, Python `sqlite3` (`executemany`) 0.044 s, same
SQL and rows. Equivalent program: NOD3 19 lines, Python 9 lines.
Evidence: `tests/m14_packs_integration.py` (injection string stored
verbatim, rollback, BLOB round-trip, real `SQLite format 3` file).

PE64 IR79: same surface since Fronte C (2026-12-13). The native
emitter embeds a freestanding pack blob that loads only the
System32 `winsqlite3.dll` by absolute path with the search
restricted to System32 (the DLL is undocumented and
version-varying; absence is the defined `sqlite_unavailable`,
never a silent stub). Parity cases `std_sqlite_pack` and
`sqlite_errors` are `identical` in the 74-case manifest: General
arm 74/74, PE64 arm verified under the Unicorn emulator with a
`winsqlite3.dll` test double forwarding to the host libsqlite3 —
execution against the real DLL on real Windows is not yet
verified. `std/db.n3` remains the pure-NOD3 tabular engine.
