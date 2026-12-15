# NOD3 standard library (`std/`)

Modules written in NOD3 itself, importable with the normal import syntax.
They stay inside the declared General/IR79 subset (`docs/TARGETS.md`): at most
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

Demo (repo root): `python3 tools/nod3.py run examples/std_demo.n3`

Note the native ceilings when importing several modules at once:
IR79 allows 1024 functions total (tree-shaken to those reachable
from `main`) and 2048 string-literal slots. The General backend
compiles every imported function (no tree-shaking), so import cost
is real there: a small CLI importing cli+fs+path+idiom+json+
datetime+format is ~170 functions and seconds of C compile; import
once, in one form (plain+alias of the same module duplicates it).
The M8 data modules below each import the shared `bytes.n3`
foundation (12 functions). `examples/std_demo.n3` imports everything and is
therefore a General-only program.

## Modules

### `idiom.n3` — short LLM idioms (imports text+list+sort only)

One import, no capability. Lists/maps are never mutated except
`inc_key`/`add_key`'s map. Fallible inputs give defined values
(nil/empty/default), not exceptions. Also brings text+list+sort
(`trim`, `starts_with`, `map_list`, `filter_list`, `sort_str`, ...).
Style note: std internals are typed on purpose (native ceilings,
documentation); user code should follow the lean style of
`LLM_SPEC_CORE.md` and `examples/general` (omit annotations,
`a[i]=v`, `for i, x in xs`, literals, idiom verbs) instead of
imitating std internals.

| Function | Signature | Notes |
|---|---|---|
| `chars` | `(str) -> list` | 1-byte strings |
| `lines` | `(str) -> list` | trailing newline adds no empty line; CRLF: trailing CR dropped |
| `words` | `(str) -> list` | whitespace-split, empties dropped |
| `ints_in` | `(str) -> list` | integers appearing in text, in order |
| `join_str` | `(list, str) -> str` | `join` with `str()` conversion |
| `parse_int_or` | `(str, int) -> int` | trimmed; fallback on malformed |
| `parse_num_or` | `(str, num) -> num` | strict decimal, same grammar as `parse_num`; fallback on malformed/overflow |
| `char_at` | `(str, int) -> str` | 1 byte at index; `""` out of range |
| `last` | `(list) -> any` | empty: `nil` |
| `pop_list` | `(list) -> list` | new list without last element |
| `take` / `drop` | `(list, int) -> list` | new list; counts clamp |
| `index_of` | `(list, any) -> int` | first `==` index, else `-1` |
| `copy_list` | `(list) -> list` | shallow copy |
| `unique` | `(list) -> list` | first occurrences, order kept; O(n) seen-map for str, flat-index radix for num; O(n²) worst case only for mixed lists / collections/fn/records (declared) |
| `zip_lists` | `(list, list) -> list` | `[[a0,b0],...]`, stops at shorter |
| `enumerate_list` | `(list) -> list` | `[[0,x0],[1,x1],...]` |
| `pairs_sort_by_key` | `(list) -> list` | stable merge sort of `[key, payload]` pairs by key (homogeneous num or str) |
| `sort_by` | `(list, fn) -> list` | stable, key `f(x)` (all num or all str) computed once per element into a flat key list, native keyed sort (num radix / str merge); input untouched |
| `sort_desc_by` | `(list, fn) -> list` | stable descending twin of `sort_by`; pre-sort ascending for tie-breaks |
| `diff_keys` | `(map, map) -> list` | sorted keys differing or missing on either side (watcher change set) |
| `max_by` / `min_by` | `(list, fn) -> any` | element with largest/smallest numeric key, first on ties; empty: `nil`; O(n) |
| `extend_list` | `(list, list) -> list` | new list, a then b; inputs untouched |
| `find_by` | `(list, fn) -> any` | first element with `f(x)` true, else `nil` |
| `index_by` | `(list, fn) -> map` | `str(f(x)) -> x`; duplicate keys: last wins |
| `cmp_num` / `cmp_str` | `(num, num) -> int` / `(str, str) -> int` | comparators for `sort_with`: -1, 0 or 1 |
| `sort_with` | `(list, fn) -> list` | stable merge sort by comparator `cmp(a,b)->num`, O(n log n); input untouched |
| `map_of` | `(list) -> map` | `["a",1,"b",2]`; odd trailing element ignored |
| `get_or` | `(map, str, any) -> any` | value or fallback |
| `inc_key` | `(map, str) -> int` | `m[key] += 1` from 0; **mutates m**, returns new count |
| `add_key` | `(map, str, num) -> num` | `m[key] += delta` from 0; **mutates m**, returns new value |
| `merge_maps` | `(map, map) -> map` | new map, second overrides first; inputs unmutated (config defaults) |
| `count_by` | `(list) -> map` | frequencies `str(value) -> count`, insertion order |
| `ok_or` | `(map, any) -> any` | result-map unwrap with fallback |
| `ok_map` | `(map, fn) -> map` | transform a result's value on success; error passes through unchanged, `f` not called |
| `ok_then` | `(map, fn) -> map` | chain a fallible step: `f(value)` returns a result; error passes through unchanged |
| `err_prefix` | `(map, str) -> map` | rewrap an error with context prefix; success untouched |
| `first_err` | `(list) -> any` | first failing result, else `nil` (list evaluates eagerly: independent calls only) |
| `all_ok` | `(list) -> map` | collect values into ok result, else first failing result unchanged (eager, see `first_err`) |
| `sorted_keys` | `(map) -> list` | keys sorted ascending |
| `sum_field` | `(list, str) -> num` | sum of `row[key]`; missing/non-num counts 0 |
| `group_by` | `(list, fn) -> map` | `str(f(x)) -> [x...]`, first-key order |
| `count_where` | `(list, fn) -> int` | elements where `f(x)` is true |
| `col` | `(list, int) -> list` | column by index from list-of-lists rows |
| `sum_by` | `(list, int) -> num` | sum of a column |
| `group_sum` | `(list, int, int) -> map` | `str(row[key]) -> sum of row[val]` |
| `group_count` | `(list, int) -> map` | `str(row[key]) -> count` |
| `rows_to_maps` | `(list, list) -> list` | headers + rows -> list of maps |
| `schema_of` | `(list) -> map` | `["name","str","age","int"]` -> schema for `schema_check` |
| `schema_check` | `(map, map) -> map` | lite: `{ok, errors: ["missing:f"\|"type:f:t"\|"unknown:f"], value: cleaned}`; full repairs/defaults/ranges: `schema.n3` |
| `report_kv` | `(map) -> str` | `k=v` lines, insertion order |
| `report_rows` | `(list) -> str` | rows as space-joined lines |
| `report_table` | `(list, list) -> str` | aligned table, headers + rows |
| `stats_line` | `(list) -> str` | `count=.. sum=.. mean=.. min=.. max=..`; empty: `count=0` |

`result_ok(value) -> map` / `result_err(error) -> map` are
deliberately **not** in idiom: they live in `bytes.n3`, imported by
every data module (json/csv/schema/format/...), so a second
definition here would make `import idiom; import json;` a
duplicate-function error, and importing bytes here would drag its
file capability into this capability-free module. Import `bytes`
(or any data module) to build result maps.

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
| `upper` | `(str) -> str` | ASCII upper-case, mirror of `lower()` builtin |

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

### `json.n3` — JSON

| Function | Signature | Notes |
|---|---|---|
| `parse_json` | `(str) -> map` | value: map/list/str/num/bool/nil |
| `to_json` | `(any) -> map` | value: compact JSON string |
| `read_json_file` | `(str) -> map` | read + parse in one call (`file_read`) |
| `write_json_atomic` | `(str, any) -> map` | serialize + atomic write + trailing NL (`file_write`) |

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
`parse_json` is native on both backends (cinque-b, internal
primitive behind the same API and semantics; no new public
builtin): linear work, object keys interned per parse on General,
allocations charged to the managed-memory/agent budgets, and the
list/map 1,000,000 entry caps apply as defined runtime errors.
Under `intent agent` a parse is one native call for the ops
budget; the memory budget still charges every allocation.

### `csv.n3` — CSV, RFC 4180 subset

| Function | Signature | Notes |
|---|---|---|
| `parse_csv` | `(str) -> map` | value: list of rows of str (whole table) |
| `csv_cursor` | `(str) -> list` | opaque streaming cursor over the text |
| `csv_next` | `(list) -> any` | next row (list of str) or nil at end/error |
| `csv_failed` | `(list) -> bool` | true when csv_next stopped on invalid_csv |
| `to_csv` | `(list) -> map` | value: CSV text, LF-joined, no trailing LF |

Quoted fields with `""` escapes, commas/newlines inside quotes, row
terminators LF/CRLF/CR, spaces kept, empty fields kept, empty input is
an empty list, a trailing terminator adds no row, a blank line is one
empty field, ragged rows are not checked. A quote inside an unquoted
field, junk after a closing quote, or an unterminated quote is
`"invalid_csv"`. `to_csv` quotes fields containing `,"` CR LF; cells
must be str (`"unsupported_value"` otherwise); an empty row writes an
empty line, which parses back as one empty field (declared ambiguity).
The row parser is native on both backends (internal primitive, no new
public builtin). For large input prefer the streaming cursor
(`csv_cursor`/`csv_next`/`csv_failed`): it materializes one row at a
time instead of the whole table; rows before an `invalid_csv` error
are delivered, and `csv_failed` reports it after the nil row.
`parse_csv` is the same cursor collected, all-or-nothing.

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
| `epoch_to_civil` | `(num) -> list` | 6 fields, UTC; fraction floored |
| `civil_to_epoch` | `(list) -> map` | validates, `"invalid_date"` |
| `format_iso` | `(num) -> str` | `YYYY-MM-DDTHH:MM:SSZ`; `format_iso(now_epoch())` works |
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

### `hash.n3` — SHA-256 / SHA-1 / FNV-1a (6 functions)

| Function | Signature | Notes |
|---|---|---|
| `sha256` | `(str) -> map` | value: 64 lowercase hex digits |
| `sha1` | `(str) -> map` | value: 40 lowercase hex digits |
| `sha1_bytes` | `(str) -> map` | value: list of 20 byte values |
| `fnv1a32` | `(str) -> map` | value: int in [0, 2^32) |

Native on both backends (hash-native internal primitive `__hash`,
same API/semantics, zero new public builtin; `kit.n3`
`sha256_bytes`/`hmac_sha256` use it too). Blocks are compressed
streaming over the in-memory input with O(1) extra state, so bulk
data is fine; an unsupported byte is `"unsupported_byte"`. Pure
computation: no capability is needed. See
`bench/hash_native/REPORT.md` for measurements.

### `format.n3` — number formatting/parsing (10 functions)

| Function | Signature | Notes |
|---|---|---|
| `format_num` | `(num, int) -> str` | fixed point, decimals clamped 0..15 |
| `format_grouped` | `(num, int, str) -> str` | integer part grouped in threes by sep, decimal point |
| `format_grouped_dec` | `(num, int, str, str) -> str` | group sep + decimal sep: `1.234.567,89` |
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
| `fs_walk` | `(str) -> map` | recursive: sorted relative file paths (`/` separators) |
| `fs_mkdir_p` | `(str) -> map` | mkdir -p, idempotent; existing file is `exists` |
| `fs_files` | `(str, str, bool, int) -> map` | dir, glob on basename, recursive, min size -> `[{name,size,mtime}]` by name, dirs excluded, stat failures skipped |
| `fs_snapshot` | `(str, str) -> map` | recursive name -> mtime map (compare with idiom `diff_keys`) |

Returns the try_* result map; listing failures pass through unchanged
(`not_found`, `capability_denied`, ...). Names are sorted ascending so
results are deterministic (`try_list_dir` itself returns OS order).
Needs the `file_read` capability when the program declares
capabilities (`fs_mkdir_p`: `file_write`). Imports `path.n3`.

### `cli.n3` — CLI parsing, dispatch and process idioms (M9 + cinque-a)

| Function | Signature | Notes |
|---|---|---|
| `cli_parse` | `(list, list, list) -> map` | argv, value options, flag options |
| `cli_help` | `(str, list, list) -> str` | program name, value options, flags |
| `cli_help_desc` | `(str, list, list) -> str` | entries name or `[name, description]`, aligned |
| `cli_spec` | `(list, list) -> map` | argv + spec table -> flat typed opts + `positional` |
| `cli_usage` | `(str, list) -> str` | help text from the same spec table |
| `cli_main` | `(list, str, list, any) -> int` | subcommand dispatch, labels map or nil |
| `env_or` / `arg_at` | `(str, str) -> str` / `(int, any) -> any` | value or fallback (`env` for `env_or`) |
| `run_out` | `(list, int) -> map` | `{ok, exit, out (trimmed), error}` (`process`) |
| `run_retry` | `(list, int, int, fn) -> int` | retry with `on_attempt(i, r) -> bool` stop (`process`) |
| `exit_code` | `(int) -> int` | child exit as main return: `<0 -> 1`, `>255 -> 255` |
| `claim_lock` | `(str, str) -> bool` | claim file lock, print `<prefix> <error>` if held (`file_write`) |

Forms: `--name value`, `--name=value`, `--flag`, `--` ends option
parsing, anything else is positional (including `-h` in `cli_parse`;
there are no short options, repeated options keep the last value).
A value option consumes the next argument literally, even if it
starts with `--`. `cli_parse` success value is
`{"options": map, "flags": map, "positional": list}` (flags present
only when given, last option value wins). Errors are result maps with
`unknown_option:--x`, `missing_value:--x` or `unexpected_value:--x`.

First-class form: one spec table drives parsing, typed values,
defaults, required options, minimums and help, so they cannot drift:

```text
[["dir", "str", ".", "directory"], ["keep", "int", nil, "how many", 0],
 ["ratio", "num", 1.5, "ratio"], ["json", "flag", false, "JSON output"]]
```

Entry `[name, type, default, description]` plus optional numeric
minimum; types `str|int|num|flag`; a nil default means required
(`missing_option:--x`), a bad or under-minimum value is
`invalid_value:--x`, a malformed spec is `invalid_spec` (defined,
never a crash). `cli_spec` value is one flat map (typed options,
defaults filled, flags bool) plus `positional` (that name is
reserved). `cli_usage(prog, spec)` renders the same table.
`cli_main(argv, prog, commands, labels)` is subcommand dispatch:
commands are `[name, spec-or-fn, fn(opts) -> int]`; no args /
`help` / `-h` / `--help` print usage for every command and return
0, `<cmd> -h` prints that usage and returns 0, an unknown command
or parse error prints `<error>: ...` and returns 2. Labels is nil
(English) or a map overriding `usage/help/error/unknown/options`.
`run_out` flattens `try_run` (stdout trimmed, exit 1 when the child
cannot run); `run_retry` calls `on_attempt(i, result)` after each
attempt (return true to stop) and returns the last exit code.

### `schema.n3` — schema as data, validation with repairs

| Function | Signature | Notes |
|---|---|---|
| `schema_validate` | `(map, map) -> map` | schema, data -> result below |
| `schema_to_json` | `(map, map) -> map` | validate, then `to_json` of cleaned value |
| `schema_from_json` | `(map, str) -> map` | `parse_json`, then validate |

A schema is a map field -> rule: a type name
(`"int"|"num"|"str"|"bool"|"list"|"map"|"any"`, required field) or
a rule map with any of `type` (default `"any"`), `required`
(default `true`; an absent optional field with no default is just
absent from the cleaned value), `default` (used when absent,
type-checked like a given value), `min`/`max` (inclusive numeric
bounds), `values` (list of allowed values, for enums). Unknown
fields in data are reported, not kept.

`schema_validate` returns `{ok, value, error, errors, repairs}`:
`value` is the cleaned map (valid fields + defaults; failed and
unknown fields absent); `error` is `nil` when ok, else
`"schema_invalid <field> <problem>"` naming the **first** failed
field, plus `" (+N more)"` when more failed; `errors` is
`["<field>:<problem>", ...]` for every failure; `repairs` is a list
of `{"field", "problem", "repair"}` maps in schema-field order
(unknown fields last), where `problem` is one of `missing`,
`type:<actual>`, `range`, `value`, `unknown`, `default` and
`repair` is an instruction naming the field and the fix, including
declared bounds/allowed values. Example: validating
`{"hp": 5000, "extra": 1}` against `name: "str"`,
`hp: {type: "int", min: 0, max: 999}` gives
`error = "schema_invalid name missing (+2 more)"`,
`errors = ["name:missing", "hp:range", "extra:unknown"]`.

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

### `sqlite.n3` — real SQLite pack (M14, both backends)

System libsqlite3 loaded at runtime; absent library =
`sqlite_unavailable`, `sqlite_available() -> bool` tells which.
`sqlite_open(str) -> map` (value int handle), `sqlite_exec(int, str,
list)`, `sqlite_query(int, str, list)` (rows as maps),
`sqlite_close(int)`, `sqlite_begin/commit/rollback(int)`,
`sqlite_version()`. Parameters always bound, and the parameter
count must match the placeholder count exactly in both exec and
query: a mismatch either way is `invalid_params`, never a silent
NULL bind. Exec with parameters runs one statement; exec without
parameters may run a whole script (DDL, BEGIN/COMMIT). Needs
`file_read` +
`file_write` when capabilities are declared. Mini-spec:
`docs/sqlite.md`. PE64 IR79 runs the same builtins since Fronte C
(freestanding pack blob loading only the System32
`winsqlite3.dll` by absolute path; absence = `sqlite_unavailable`),
verified under the Unicorn emulator — real Windows not yet
verified. `db.n3` stays the pure-NOD3 tabular engine.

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
also `file_write`. General only; real window at runtime (Win32/Cocoa/X11),
declared headless fallback. `graphics_event.n3` paces frames
through `event.n3` (also needs `network`). Mini-spec:
`docs/graphics.md`. Example: `examples/general/snake.n3`.

### `task.n3` — cooperative tasks (M14 Blocco B)

`run_tasks(list, map)`, `task_yield/sleep/wait/done`,
`channel_send/recv_now`, `task_cancel`, incremental
`task_new`/`task_run_slice`, and `run_watch(cycles, interval_ms,
fn(cycle) -> bool)`: realtime watcher loop (work task + heartbeat
ticking every `max(interval/2, 1)` ms, false stops early, result
value `{tick, cycles}`) without hand-written step functions. Step-function tasks, channels,
virtual-time timers, defined deadlock/cancellation/budgets; no
threads, no capability needed, both backends. Mini-spec:
`docs/task.md`.

### `task_debug.n3` — task step debugger (SUPERARE blocco 10)

`task_debug_new/step/run_until/trace/serialize/replay`: one
budget-1 slice per step, breakpoint on completion, deterministic
virtual-time trace, replay from fresh specs compared byte-wise.
Mini-spec: `docs/task.md`, `docs/tooling.md`.


### `thread.n3` — real threads, copy semantics (sistema)

`thread_spawn/join/join_wait/cancel/channel/send/recv/close`,
`thread_map(f,xs,workers)`: pthread/Win32 workers running NOD3 code
in parallel, values deep-copied in/out (no shared mutable heap),
capability `thread` explicit, agent refuses; both backends (PE64 thread blob, emulator-verified).
Mini-spec: `docs/thread.md`.

### `gfx3d.n3` — software 3D as data (sistema)

Vectors/matrices, perspective/look-at, meshes (cube/pyramid/sphere/
lathe/cone/tube/teapot), per-pixel z-buffer rasterizer emitting
span rect commands, flat shading, deterministic command hash.
Blocco A: homogeneous 6-plane clipping (near plane cuts, not
drops), textures (`g3_texture`, nearest/bilinear, repeat/clamp,
perspective-correct uv, `g3_cube_textured`); blocco B: whole-polygon cull area, forged-texture refusal at render, copied validated values.
Mini-spec: `docs/graphics.md`.

### `scene3d.n3` — scene as data over `gfx3d.n3`

`import "std/scene3d.n3";` adds `s3_*`: a scene is a plain map
(camera, ambient/directional/point lights, nodes with standard
materials — albedo/roughness/metallic/emissive, GGX per face —
background, fog, exposure), validated with repairs, rendered
merged into one z-buffer (per-pixel occlusion between nodes).
Compile-once path (`s3_compile`/`s3_render_compiled`/
`s3_compiled_set_transform`, General-only via the native
`__raster_shaded` CPU rasterizer, bit-identical hash) for
animation; classic `s3_render` stays pure and PE64-safe.
Demo: `examples/app/island.n3` (`examples/app/ISLAND.md`).
Mini-spec: `docs/scene3d.md`.

### `scene_backend.n3` + `asset3d.n3` — GPU selection, assets

`scene_backend_*` selects software vs OpenGL as pure data
(auto falls back to deterministic software unless the renderer
is hardware; llvmpipe is CPU and declared as such; probe:
`examples/general/gpu_probe.n3`). `a3_gltf_parse` reads the
glTF 2.x triangle/PBR-base-color subset and `a3_png_info` /
`a3_png_decode` a PNG subset, defined errors throughout.
Mini-spec: `docs/gpu3d.md`.

### `web.n3` — web backend (M14 Blocco B)

`web_app()`, `web_route`, `web_static`, `web_secret`,
`web_max_body`, `web_text/html/json/error/redirect`,
`web_template` (escaping), `web_escape_html`, `web_header`,
`web_bearer`, `web_serve` / `web_serve_tasks`. Routing, form/JSON
limits, signed session cookies, static files under capability
roots, cooperative multi-client server. Needs `network` +
`file_read` (the static handler is reachable from `web_serve`
even with no static routes); `file_write` only if a handler
writes. No TLS server.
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
dependency, both backends (PE64 via the Fronte C freestanding
pack blob, emulator-verified, real Windows unverified).
Mini-spec: `docs/ml.md`. Example:
`examples/general/ml_demo.n3`.

### `numeric.n3` — serious numeric package over `ml.n3`

`import "std/numeric.n3";` adds 102 `num_*` functions (result maps,
inputs never mutated): general broadcasting add/sub/mul/div/pow,
elementwise exp/log/erf/gamma/Bessel/softplus/gelu, slicing with
step, reshape/concat/tile/diag/eye/linspace/arange, axis reductions
sum/mean/var/std/median/quantile/argmin/argmax/cumsum, covariance/
correlation/histogram, and linear algebra solve/inv/det/LU/QR/
lstsq/Cholesky/symmetric eig/rank/norms. Fixed summation order,
defined errors, no inf/nan. Boxed-list operations suit small/medium
matrices; `num_matmul` is the fast dense path. Mini-spec:
`docs/numeric.md`. Agent example:
`examples/general/numeric_agent.n3`.

### `plan.n3` — fused elementwise plan-as-data + shared views

`import "std/plan.n3";` adds `plan_*`/`view_*`: a declarative
SSA plan (22 ops) validated with repairs, specialized by declared
shape/kernel, executed in one pass with zero intermediates,
describable and SHA-256 hashable; views share a flat base with
declared ownership rules. Mini-spec: `docs/plan.md`.

### `desktop.n3` — complex desktop interface as data over `ui.n3` (`dk_theme`/`dk_menubar`/`dk_toolbar`/`dk_tree`/`dk_table`/`dk_split`/`dk_dialog`/`dk_statusbar`/`dk_textarea`/`dk_groupbox`, `dk_render`, `dk_state_new`, `dk_event`, `dk_a11y_tree`/`dk_a11y_validate`, `dk_dpi_scale`; clipboard is app state, not the OS clipboard, no IME)

## Tests

- `examples/std_demo.n3` (repo root) exercises every function and prints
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
  `std_http`, `std_db`, `std_sqlite_pack` — all `identical` since
  Fronte C: PE64 runs real SQLite via `winsqlite3.dll`,
  emulator-verified). The network cases use the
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
