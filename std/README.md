# NOD3 standard library (`std/`)

Modules written in NOD3 itself, importable with the normal import syntax.
They stay inside the declared General/IR79 subset (`TARGETS.md`): at most
4 parameters per function. Lists are never mutated
by these functions: sort/reverse return new lists.

> The older `core_math.n3` and `physics_kinematics.n3` in this folder are
> **not** part of this library: they are graph-DSL (v2.2) files, used via
> the `graph "..." as g;` bridge, not via `import`.

## Importing

Import paths are relative to the importing file and cannot contain `../`,
but `std/...` imports fall back to `$NOD3_HOME/std/...`, then to the
compiler executable's neighbourhood (`<exe>/std/`, `<exe>/../std/`,
`<exe>/../../std/`), then to `std/`, `../std/`, `../../std/`,
`../../../std/` from the working directory, so programs in
subdirectories can import the standard library. Setting `NOD3_HOME`
to the NOD3 root makes resolution deterministic from any directory
(the test harnesses and `tools/nod3.py` do this themselves):

```nod3
import sort;                       // short form = std/sort.n3
import "std/text.n3" as Text;      // qualified: Text.trim(...)
```

Demo (repo root): `python3 tools/nod3.py run std_demo.n3`

Note the native ceilings when importing several modules at once: since
M13 IR79 allows 256 functions total (including `main`) and 2048
string-literal slots (10 are private runtime names; literals are not
deduplicated), so importing several modules at once normally fits.
The M8 data modules below each import the shared `bytes.n3`
foundation (12 functions). `std_demo.n3` imports everything and is
therefore a General-only program.

## Modules

### `idiom.n3` — short LLM idioms (imports text+list only)

chars/lines/words/ints_in/parse_int_or/join_str, last/pop_list/
take/drop/index_of/unique/zip_lists/enumerate_list/sort_by,
map_of/get_or/inc_key/count_by/ok_or, col/sum_by/group_sum/
group_count/rows_to_maps, schema_of/schema_check (lite),
report_kv/report_rows/report_table/stats_line. Lists unmutated
except inc_key's map.

### `sort.n3` — sorting (merge sort, O(n log n), stable, returns a copy)

| Function | Signature | Notes |
|---|---|---|
| `sort_num` | `(list) -> list` | ascending, elements must be `num` |
| `sort_num_desc` | `(list) -> list` | descending |
| `sort_str` | `(list) -> list` | ascending byte order, elements must be `str` |
| `is_sorted_num` | `(list) -> bool` | empty/singleton: `true` |
| `is_sorted_str` | `(list) -> bool` | byte order; empty/singleton: `true` |

Bottom-up merge sort, O(n) extra space; the input is never mutated
and `sort_num_desc` is the exact reverse of `sort_num`. With 2+
elements every element is type-validated (runtime error on a wrong
type); empty/singleton lists are copied unchecked, preserving the
old insertion-sort behaviour. Stability is by construction (equal
plain `num`/`str` values are indistinguishable through this API).

### `text.n3` — strings (bytes; ASCII structure, UTF-8 passes through)

| Function | Signature | Notes |
|---|---|---|
| `is_space` | `(str) -> bool` | space, tab, LF, CR |
| `trim` | `(str) -> str` | strips those bytes at both ends |
| `starts_with` | `(str, str) -> bool` | |
| `ends_with` | `(str, str) -> bool` | |
| `replace` | `(str, str, str) -> str` | all non-overlapping occurrences; empty `from` = unchanged |
| `repeat_str` | `(str, int) -> str` | `n <= 0` gives `""` |
| `pad_left` | `(str, int, str) -> str` | pad char: use a 1-byte string |
| `pad_right` | `(str, int, str) -> str` | pad char: use a 1-byte string |

### `list.n3` — list helpers, including map/filter over `fn` values

| Function | Signature | Notes |
|---|---|---|
| `sum_num` | `(list) -> num` | empty: `0` |
| `average_num` | `(list) -> num` | empty: `0` |
| `min_num` | `(list) -> any` | empty: `nil` |
| `max_num` | `(list) -> any` | empty: `nil` |
| `contains_value` | `(list, any) -> bool` | `==`: scalars by value, collections by identity |
| `count_value` | `(list, any) -> int` | same equality |
| `reverse_list` | `(list) -> list` | new list, input untouched |
| `map_list` | `(list, fn) -> list` | new list of `f(element)` |
| `filter_list` | `(list, fn) -> list` | elements where `f(element)` is true |

### `test.n3` — minimal unit-test framework

| Function | Signature | Notes |
|---|---|---|
| `test_suite` | `(str) -> map` | suite state `{name, passed, failed, failures}`; no globals |
| `test_assert` | `(map, str, bool) -> bool` | prints `ok <name>` / `FAIL <name>`, returns the bool |
| `test_assert_eq` | `(map, str, any, any) -> bool` | `==` (scalars by value, collections by identity); prints got/want on failure |
| `test_assert_near` | `(map, str, num, num, num) -> bool` | `abs(got-want) <= tol` |
| `test_summary` | `(map) -> int` | prints `name: P passed, F failed` + failed names; returns F |
| `test_exit` | `(map) -> nil` | summary, then `exit(0)` if F=0 else `exit(1)`; never returns |

Assertions do not catch runtime errors: a crashing expression
aborts the program (exit 2) before recording anything.

### `math.n3` — numeric helpers

| Function | Signature | Notes |
|---|---|---|
| `clamp` | `(num, num, num) -> num` | assumes `lo <= hi` |
| `sign` | `(num) -> int` | `-1`, `0`, `1` |
| `pow_int` | `(num, int) -> num` | negative exponent: reciprocal |
| `gcd` | `(int, int) -> int` | always `>= 0`; `gcd(0,0) = 0` |
| `lcm` | `(int, int) -> int` | `>= 0`; `0` if either operand is `0` |

## Data modules (M8)

Written in NOD3 itself so General and IR79 run identical code. Fallible
functions return a result map `{"ok": bool, "value": any,
"error": str|nil}`, the same shape as the `try_*` builtins; error names
below are the exact `error` strings. Strings are bytes: UTF-8 text is
processed as its UTF-8 bytes everywhere.

### `bytes.n3` — byte foundation (12 functions, imported by the others)

No ord/chr builtin exists, so this maps a 1-byte string to its byte
value and back for every byte that occurs in valid UTF-8 plus tab/LF/CR
and printable ASCII: supported 9, 10, 13, 32..126, 128..191, 194..244.
Unsupported bytes (0..8, 11, 12, 14..31, 127, 192, 193, 245..255: NUL
and other controls cannot be written in a literal, the rest never
occur in valid UTF-8) give `-1` / `""`, and the data modules turn them
into a defined `"unsupported_byte"` error instead of guessing. For
arbitrary bytes including NUL, the M13 `try_read_bytes` /
`try_write_bytes` builtins (list of num 0..255, cap 1,000,000) are
the exact path; `read_bytes_file` / `write_bytes_file` wrap them.

| Function | Signature | Notes |
|---|---|---|
| `byte_value` | `(str) -> int` | 1-byte string to value, `-1` unsupported |
| `byte_char` | `(int) -> str` | value to 1-byte string, `""` unsupported |
| `bytes_of` | `(str) -> any` | list of byte values, `nil` if any unsupported |
| `string_of_bytes` | `(list) -> any` | inverse, `nil` if any unsupported |
| `result_ok` / `result_err` | `(any) -> map` / `(str) -> map` | result-map constructors |
| `type_code` | `(any) -> int` | 0 nil, 1 num, 2 bool, 3 str, 4 list, 5 map, 6 fn, 7 record |
| `empty_str` | `() -> str` | `""` without spending a literal slot |
| `is_byte_list` | `(list) -> bool` | every element int 0..255 |
| `read_bytes_file` | `(str) -> map` | M13: whole file as byte list, NUL included (`try_read_bytes`) |
| `write_bytes_file` | `(str, list) -> map` | M13: byte list to file (`try_write_bytes`) |

### `json.n3` — JSON (18 functions)

| Function | Signature | Notes |
|---|---|---|
| `parse_json` | `(str) -> map` | value: map/list/str/num/bool/nil |
| `to_json` | `(any) -> map` | value: compact JSON string |

Strict grammar: no trailing commas/comments, no leading zeros or `+`
in numbers, raw control bytes in strings invalid, duplicate keys keep
the last value. `\uXXXX` including surrogate pairs, encoded to UTF-8.
Nesting over 64 is `"too_deep"`; a `\u` escape (or `\b`/`\f`) for an
unrepresentable byte is `"unsupported_byte"`; malformed input and
number overflow are `"invalid_json"` (underflow gives 0, at most 19
significant digits kept exactly). `to_json` writes map keys in
insertion order, numbers via `str()` (`%.15g`, so `1e+20` is valid
JSON and integers past 15 digits may lose precision); fn/record values
are `"unsupported_value"`, cycles terminate as `"too_deep"`.

### `csv.n3` — CSV, RFC 4180 subset (4 functions)

| Function | Signature | Notes |
|---|---|---|
| `parse_csv` | `(str) -> map` | value: list of rows of str |
| `to_csv` | `(list) -> map` | value: CSV text, LF-joined, no trailing LF |

Quoted fields with `""` escapes, commas/newlines inside quotes, row
terminators LF/CRLF/CR, spaces kept, empty fields kept, empty input is
an empty list, a trailing terminator adds no row, a blank line is one
empty field, ragged rows are not checked. A quote inside an unquoted
field, junk after a closing quote, or an unterminated quote is
`"invalid_csv"`. `to_csv` quotes fields containing `,"` CR LF; cells
must be str (`"unsupported_value"` otherwise); an empty row writes an
empty line, which parses back as one empty field (declared ambiguity).

### `datetime.n3` — civil date/time <-> epoch (15 functions)

Pure functions on epoch seconds (UTC, no leap seconds, proleptic
Gregorian; no clock builtin until M9). Civil values are lists
`[year, month, day, hour, minute, second]` (IR79 allows 4 parameters).

| Function | Signature | Notes |
|---|---|---|
| `is_leap_year` | `(int) -> bool` | |
| `days_in_month` | `(int, int) -> int` | 0 for invalid month |
| `days_from_civil` | `(int, int, int) -> int` | days since 1970-01-01, assumes valid |
| `civil_from_days` | `(int) -> list` | `[year, month, day]` |
| `weekday_from_days` | `(int) -> int` | 0 Monday .. 6 Sunday |
| `epoch_to_civil` | `(int) -> list` | 6 fields, UTC |
| `civil_to_epoch` | `(list) -> map` | validates, `"invalid_date"` |
| `format_iso` | `(int) -> str` | `YYYY-MM-DDTHH:MM:SSZ` |
| `parse_iso` | `(str) -> map` | `YYYY-MM-DD`, optional `THH:MM:SS`, `Z` or `+HH:MM`/`-HH:MM` |

Exact while `|epoch| < 2^53`. `format_iso`/`parse_iso` cover years
0000..9999; no fractional seconds, space separator, or week dates.

### `regex.n3` — regular expressions (20 functions)

| Function | Signature | Notes |
|---|---|---|
| `regex_search` | `(pattern, text) -> map` | value: `{start, end, text, groups}` map or nil |
| `regex_match` | `(pattern, text) -> map` | value: bool, search semantics (anchor `^...$` for full) |
| `regex_replace` | `(pattern, text, replacement) -> map` | `$1`..`$9` groups, `$$` literal `$` |

Declared subset, byte semantics (`.` is one byte, `\w` is ASCII):
literals, `.` (not LF), classes `[abc]` `[a-z]` `[^...]`, escapes
`\d \D \w \W \s \S \n \r \t` and escaped punctuation, greedy
`* + ? {n} {n,} {n,m}` (bounds <= 1000), alternation, capturing and
`(?:...)` groups, `^`/`$` at text start/end only. Leftmost match,
left branch preferred. Not supported (`"invalid_regex"`): lazy
quantifiers, backreferences, lookahead, `\D\W\S` inside a class,
quantifier on an anchor, double quantifiers, unknown letter escapes.
A `{` that is not a valid `{n,m}` is a literal. Budgets per call:
100000 matcher steps and depth 180, pattern nesting 64; exhausting
them is `"regex_limit"`, never a hang. `$n` for a missing group in
replace is `"invalid_replacement"`; an empty match advances one byte.

### `encoding.n3` — base64 / hex (6 functions)

| Function | Signature | Notes |
|---|---|---|
| `base64_encode` / `base64_decode` | `(str) -> map` | standard alphabet, padding, strict decode |
| `hex_encode` / `hex_decode` | `(str) -> map` | lowercase out, either case in |

Strict decoding: no whitespace, exact length/padding
(`"invalid_base64"` / `"invalid_hex"`); decoded bytes that are not
representable are `"unsupported_byte"`.

### `hash.n3` — SHA-256 / FNV-1a (9 functions)

| Function | Signature | Notes |
|---|---|---|
| `sha256` | `(str) -> map` | value: 64 lowercase hex digits |
| `fnv1a32` | `(str) -> map` | value: int in [0, 2^32) |

Pure NOD3 (no bitwise operators: AND is a bit loop, XOR/rotations are
arithmetic on exact doubles). About 25k loop steps per 64-byte block,
roughly 0.14 s per KiB on General: fine for strings up to a few KiB,
slow for bulk data (declared limit).

### `format.n3` — number formatting/parsing (10 functions)

| Function | Signature | Notes |
|---|---|---|
| `format_num` | `(num, int) -> str` | fixed point, decimals clamped 0..15 |
| `format_grouped` | `(num, int, str) -> str` | integer part grouped in threes by sep |
| `pad_num` | `(int, int) -> str` | zero-pad, sign first: `pad_num(-42, 5)` = `"-0042"` |
| `format_percent` | `(num, int) -> str` | fraction to percent |
| `parse_num` | `(str) -> map` | strict decimal/scientific, `"invalid_number"` |

Rounding is half away from zero on `abs(x) * 10^decimals` in double
arithmetic (borderline cases follow the binary value). Exact while
`|x| * 10^decimals < 2^53`; beyond that `format_num` falls back to
`str(x)` rather than inventing digits. `parse_num` requires digits on
both sides of a point, rejects spaces/underscores/inf/nan words,
overflow is an error, underflow gives 0.

### `path.n3` — path manipulation + glob matching (M9, pure)

| Function | Signature | Notes |
|---|---|---|
| `path_join` | `(str, str) -> str` | absolute second piece replaces; joins with `/` |
| `path_dirname` | `(str) -> str` | `a/b` -> `a`, `/a` -> `/`, `a` -> `.` |
| `path_basename` | `(str) -> str` | trailing separators stripped |
| `path_ext` | `(str) -> str` | `.gz` including dot; `.gitignore` has no extension |
| `path_stem` | `(str) -> str` | basename without extension |
| `glob_match` | `(str, str) -> bool` | `*`, `?`, `[abc]`, `[a-z]`, `[!abc]`; bytewise |

Both `/` and `\` count as separators when splitting. No filesystem
access: pair with `fs.n3` or the `try_*` builtins.

### `fs.n3` — directory glob over `try_list_dir` (M9)

| Function | Signature | Notes |
|---|---|---|
| `fs_glob` | `(str, str) -> map` | dir + pattern -> sorted matching names |

Returns the try_* result map; listing failures pass through unchanged
(`not_found`, `capability_denied`, ...). Names are sorted ascending so
results are deterministic (`try_list_dir` itself returns OS order).
Needs the `file_read` capability when the program declares
capabilities. Imports `path.n3`.

### `cli.n3` — structured CLI parsing over `args()` (M9, pure)

| Function | Signature | Notes |
|---|---|---|
| `cli_parse` | `(list, list, list) -> map` | argv, value options, flag options |
| `cli_help` | `(str, list, list) -> str` | program name, value options, flags |

Forms: `--name value`, `--name=value`, `--flag`, `--` ends option
parsing, anything else is positional. A value option consumes the next
argument literally, even if it starts with `--`. Success value is
`{"options": map, "flags": map, "positional": list}` (flags present
only when given, last option value wins). Errors are result maps with
`unknown_option:--x`, `missing_value:--x` or `unexpected_value:--x`.

## Network and database modules (M10)

### `http.n3` — HTTP/1.1 client and one-request server over `try_tcp_*`

| Function | Signature | Notes |
|---|---|---|
| `http_get` | `(str, int) -> map` | url, timeout_ms |
| `http_post` | `(str, str, int) -> map` | url, body, timeout_ms |
| `http_serve_once` | `(int, fn, int) -> map` | M13 server: listener handle, handler, timeout_ms |

Success value is `{"status": int, "headers": map, "body": str}` with
header names lowercased (last value wins); any status, including 404,
is a success result. Follows at most 5 redirects (301/302/303 turn
POST into GET; 307/308 preserve), supports `Content-Length` and
chunked bodies and close-delimited bodies. **http:// only** here:
`https://` returns the defined error `https_unsupported` (use
`https.n3` below; no
home-grown TLS). Limits: body 262,144 bytes (`response_too_large`),
header block 32,768 bytes, POST body ~32 KiB (`request_too_large`),
timeout per socket operation (not an overall deadline). Errors:
`invalid_url`, `malformed_response`, `too_many_redirects`, plus
transport errors passed through (`dns_failed`, `connect_failed`,
`timeout`, `closed`, ...). Needs the `network` capability when the
program declares capabilities. `http_serve_once` (M13) accepts one
connection on a `try_tcp_listen` handle, passes
`{method, path, headers, body}` to the handler fn, which returns a
str body (200) or `{status, body}`; success value is
`{method, path, status}`. Head cap 32,768 bytes, body cap 262,144,
no chunked requests, connection closed after the reply; protocol
errors `malformed_request`, `request_too_large`, `invalid_response`.

### `db.n3` — embedded tabular database (not SQLite)

| Function | Signature | Notes |
|---|---|---|
| `db_open` | `(str) -> map` | missing file = empty database |
| `db_create_table` | `(map, str, list) -> map` | db, name, column names |
| `db_insert` | `(map, str, list) -> map` | value = rowid |
| `db_select` | `(map, str, map) -> map` | value = list of row maps |
| `db_update` | `(map, str, map) -> map` | value = rows changed |
| `db_delete` | `(map, str, map) -> map` | value = rows removed |
| `db_count` / `db_tables` | `(map, str) / (map) -> map` | |
| `db_save` | `(map) -> map` | atomic temp-file + rename |
| `db_begin` / `db_commit` / `db_rollback` | `(map) -> map` | one level |

A real embedded engine in pure NOD3 — **not SQLite and not
SQLite-format compatible** (own `NOD3DB1` text format). Queries are
structured maps, never SQL strings: `{"where_col", "where_op"
(=, !=, <, <=, >, >=), "where_value", "order_col", "order_desc",
"limit", "offset"}`, update adds `"set": {column: value}`.
`where_value` is bound data compared literally, so injection is
impossible by construction (`'; DROP TABLE users; --` is an inert
string). Cells are nil/bool/num/str; rows come back with `_rowid`.
Errors: `invalid_name`, `table_exists`, `unknown_table`,
`unknown_column`, `invalid_columns`, `invalid_row`,
`unsupported_value`, `invalid_query`, `invalid_db_file`,
`transaction_active`, `no_transaction`, `too_many_tables`,
`table_full`. Limits: 64 tables, 24 columns, 100,000 rows/table; one
process at a time; IR79 database files are bounded by the 32 KiB
`try_read_text` cap. Needs `file_read` (`db_open`) and `file_write`
(`db_save`/`db_commit`) capabilities when declared.

### `sqlite.n3` — real SQLite pack (M14, General only)

System libsqlite3 loaded at runtime; absent library =
`sqlite_unavailable`, `sqlite_available() -> bool` tells which.
`sqlite_open(str) -> map` (value int handle), `sqlite_exec(int, str,
list)`, `sqlite_query(int, str, list)` (rows as maps),
`sqlite_close(int)`, `sqlite_begin/commit/rollback(int)`,
`sqlite_version()`. Parameters always bound; needs `file_read` +
`file_write` when capabilities are declared. Mini-spec:
`docs/sqlite.md`. PE64 rejects the builtins at compile time
(declared divergence); `db.n3` stays the both-backends engine.

### `https.n3` — HTTPS pack (M14, General only)

System OpenSSL loaded at runtime, verification always on.
`https_get(str, int)`, `https_post(str, str, int)`,
`https_get_ca(str, int, str)`, `https_post_ca(str, str, int, str)`
(`*_ca` trusts one PEM CA file), `https_request(str, str, str, int,
str)`. Same result/limits as `http.n3`; https→http redirect is
`redirect_downgrade`; absent libssl is `https_unavailable`; needs
`network`. Mini-spec: `docs/https.md`.

### `event.n3` — single event loop (M14)

`event_loop(list, list, int) -> map`: timers `[{delay_ms, fn}]`,
watches `[{handle, fn}]` (TCP handles), `max_ms` deadline; value
`{fired, ready, elapsed_ms}`. Level-triggered readiness over the
`try_poll` builtin (General only); needs `network`. Mini-spec:
`docs/event.md`. Typed native declarations (`capabilities native;`
+ `native fn ... from "m" symbol "hypot";`) are in `docs/native.md`.

### `graphics.n3` / `graphics_event.n3` — software framebuffer (M14 Blocco B)

`gfx_open(int, int, str, str)`, `gfx_draw(int, list)` (batched
commands, validated whole), `gfx_present(int)` (frame hash + input
events), `gfx_close(int)`, `gfx_run(int, fn, int, int)`; frame
saving is the `try_gfx_save` builtin directly (own PNG/PPM).
Needs `capabilities graphics;` (legacy does not cover it), saving
also `file_write`. General only; X11 window at runtime on POSIX,
declared headless fallback. `graphics_event.n3` paces frames
through `event.n3` (also needs `network`). Mini-spec:
`docs/graphics.md`. Example: `examples/general/snake.n3`.

### `task.n3` — cooperative tasks (M14 Blocco B)

`run_tasks(list, map)`, `task_yield/sleep/wait/done`,
`channel_send/recv_now`, `task_cancel`, incremental
`task_new`/`task_run_slice`. Step-function tasks, channels,
virtual-time timers, defined deadlock/cancellation/budgets; no
threads, no capability needed, both backends. Mini-spec:
`docs/task.md`.

### `task_debug.n3` — task step debugger (SUPERARE blocco 10)

`task_debug_new/step/run_until/trace/serialize/replay`: one
budget-1 slice per step, breakpoint on completion, deterministic
virtual-time trace, replay from fresh specs compared byte-wise.
Mini-spec: `docs/task.md`, `docs/tooling.md`.

### `web.n3` — web backend (M14 Blocco B)

`web_app()`, `web_route`, `web_static`, `web_secret`,
`web_text/html/json/redirect`, `web_template` (escaping),
`web_serve` / `web_serve_tasks`. Routing, form/JSON limits, signed
session cookies, static files under capability roots, cooperative
multi-client server. Needs `network` (+ rooted `file_read`/
`file_write` for the import chain/static). No TLS server.
Mini-spec: `docs/web.md`. Example: `examples/general/web_app.n3`.

### `ml.n3` — dense arrays + small ML (M14 Blocco C)

`ml_from/ml_fill/ml_zeros/ml_ones/ml_pattern/ml_rand` create dense
f64 array handles; `ml_add/ml_sub/ml_mul/ml_matmul/ml_add_row/
ml_dot`, `ml_transpose/ml_scale/ml_shift/ml_relu/ml_sigmoid/
ml_tanh/ml_softmax_rows/ml_zscore/ml_normalize_rows/ml_colsum/
ml_rowsum`, `ml_sum/ml_mean/ml_std/ml_min/ml_max/ml_norm`,
`ml_shape/ml_get/ml_close`. Models: `ml_linreg`, `ml_kmeans`,
`ml_mlp_train`/`ml_mlp_predict`. Immutable arrays, defined
dimension/handle errors, 64 live arrays / 4M elements each / 8M
live total. No capability needed (pure computation), no
dependency, General only. Mini-spec: `docs/ml.md`. Example:
`examples/general/ml_demo.n3`.

## Tests

- `std_demo.n3` (repo root) exercises every function and prints
  deterministic output.
- `std/parity_list_case.n3` is the `std_list_map_filter` parity case
  (map/filter with capturing lambdas on both backends).
- `std/parity_sort_case.n3` is the `std_sort` case in the General/IR79
  parity corpus (`tests/parity/manifest.json`); it lives here because
  imports cannot use `../` to reach `std/` from `tests/parity/cases/`.
  The Windows CI job therefore compiles and runs `std/sort.n3` on the
  native PE64 backend too.
- One parity case per M8 module, same arrangement:
  `std/parity_bytes_case.n3`, `parity_encoding_case.n3`,
  `parity_hash_case.n3`, `parity_format_case.n3`, `parity_csv_case.n3`,
  `parity_datetime_case.n3`, `parity_json_case.n3`,
  `parity_regex_case.n3` (corpus ids `std_bytes`, `std_encoding`,
  `std_hash`, `std_format`, `std_csv`, `std_datetime`, `std_json`,
  `std_regex`). Each imports only its module, inside the IR79 ceilings.
- M9 parity cases: `std/parity_path_case.n3`, `parity_fs_case.n3`,
  `parity_cli_case.n3` (ids `std_path`, `std_fs_glob`, `std_cli`),
  plus `tests/parity/cases/system_fs.n3`, `tests/parity/cases/system_env_time.n3`,
  `tests/parity/cases/system_run.n3`, `tests/parity/cases/system_exit.n3`. (M9 originally left only 13 user
  literal occurrences for system programs; M10 raised the native
  literal ceiling to 512 slots, so system programs get 461 and
  network programs 450, minus one per declared capability root.)
- M10 parity cases: `tests/parity/cases/network_errors.n3` and
  `tests/parity/cases/network_tcp.n3`, `std/parity_http_case.n3`, `parity_db_case.n3`,
  `parity_sqlite_case.n3` (ids `network_errors`, `network_tcp`,
  `std_http`, `std_db`, `std_sqlite_pack`, the last a declared
  divergence: General runs real SQLite, PE64 rejects the pack). The network cases use the
  harness fixture server (`tests/parity/fixture_server.py`, ephemeral
  localhost port passed via `NOD3_TEST_PORT`/`NOD3_CLOSED_PORT`).
  `tests/network_integration.py` adds hostile-response, corruption
  and SQLite-evidence checks on the General backend.
- M13 parity cases: `tests/parity/cases/binary_bytes.n3`,
  `tests/parity/cases/network_server.n3`,
  `tests/parity/cases/network_server_errors.n3`,
  `std/parity_http_server_case.n3` (ids `binary_bytes`,
  `network_server`, `network_server_errors`, `std_http_server`).
  Server cases listen on an ephemeral port, write it to a port file,
  and the harness `fixture_client` connects and checks the reply.
- M13 blocco 3 parity cases: `tests/parity/cases/math_builtins.n3`
  (trig/hyperbolic/log/exp/pow rounded to 12 decimal digits in the
  program, the declared libm/x87 tolerance), `tests/parity/cases/math_domain_log.n3`,
  `tests/parity/cases/math_domain_pow.n3`,
  `tests/parity/cases/math_overflow_exp.n3` (domain/overflow
  runtime errors, exit 2), `std/parity_test_case.n3` (one deliberate
  failure, `test_exit` exits 1); `std_sort` also covers duplicates,
  descending, empty lists and a 5,000-element deterministic checksum.
- M11 package case: `tests/parity/cases/package_import.n3` imports
  `pkg:demo-greet` (fixture packages in `tests/parity/vendor/`,
  including a transitive `pkg:demo-shout` import inside the package);
  `tests/package_integration.py` covers pack/install/lockfile and
  hostile packages, `tests/wasm_parity.py` the WASM corpus (defined
  SKIP with evidence when no wasi toolchain is present).
