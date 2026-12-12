# NOD3 General — LLM spec (paste into context; English = fewer tokens)

NOD3 General is a small statically-annotated, dynamically-checked language compiled to C11.
Write only the subset below. Do not invent Python/JS/Rust features.

## Build/run
```sh
python tools/nod3.py check prog.n3        # validate only, ~ms, no C compiler (repair loop)
python tools/nod3.py run prog.n3 args...  # build + run, Linux/macOS/Windows
# manual equivalent:
gcc -O2 -std=c11 -Wall -Wextra -Werror -Iinclude src/nod3c.c -lm -o nod3c
./nod3c --check prog.n3
./nod3c --general prog.n3 prog.c
gcc -O2 -std=c11 -Wall -Wextra -Werror -Iinclude prog.c -lm -o prog && ./prog args...
```
Compile errors: `file:line:col: msg near 'tok'`, no C emitted. Runtime errors: exit 2,
`[NOD3 runtime] msg` + call stack. Fix code from these messages; do not guess APIs.

## Program shape
Top level only, in any order after imports: `import`, `graph`, `type`, `fn`,
and one optional `capabilities` declaration (root file only, see below).
Exactly one `fn main() -> int` (0 params; return `int`/`num`/`nil`/`any`, exit code 0..255
or `nil`=0). No global variables, classes, exceptions, async,
generics, default/vararg params. Networking is
TCP client and server (try_tcp_* below, std/http.n3); no TLS.
Comments: `#...` or `//...`. Semicolons required. Braces required for blocks.
Identifiers: `[A-Za-z_][A-Za-z0-9_]*`, max 63 chars. Reserved (never declare):
`fn let var if else while return true false nil and or not break continue for type capabilities
port prove seek clock in app void` + all builtin names.

```text
import "lib/util.n3";            // plain: names merged into this file
import "lib/util.n3" as Util;    // qualified: Util.fn(...), Util.Type(...)
type Player { name: str; hp: num; }        // nominal record, >=1 field
fn heal(p: Player, n: num) -> num { p.hp = p.hp + n; return p.hp; }
fn main() -> int { let p: Player = Player("Astra", 90); print(heal(p, 10)); return 0; }
```
Imports: only at file top; relative `.n3` path resolved from importing file; no `../`,
absolute paths, `\` or `:`; path chars `[A-Za-z0-9_./-]`. Nested imports and forward
references OK; plain imports deduplicated.
Packages (M11, offline, PACKAGES.md): `import "pkg:name";` (entry module) or
`import "pkg:name/module.n3";`, plain or `as Alias`, resolves an installed package
from `.nod3/packages/<name>/` or `vendor/<name>/` in an ancestor of the importing
file (then cwd, then `$NOD3_PACKAGES`). Install with
`python tools/nod3pkg.py install <pkg.nod3pkg> [--from DIR] [--vendor]`; a missing
package is a compile error naming it. Do not invent package names: only use ones
the user installed. WebAssembly: `python tools/nod3.py wasm prog.n3` (needs emcc
or clang+wasi sysroot); on WASI try_tcp_* = `network_unsupported`, try_run =
`process_unsupported`, file lock = `lock_unsupported`, getpid() = 1.
Graph bridge (advanced): `graph "graphs/g.n3" as g;` then `g(x, ...)` -> `map` of graph
outputs plus `"proofs_ok": bool`; `g_seek(x, ...)` -> same plus `"seek_found": bool`.
Graph inputs are `num`, count fixed by the graph file.

## Types and values
`any num int bool str list map nil fn` + declared record names. Annotations optional
(default `any`) on params, return, `let`/`var`, record fields. Known mismatches are
compile errors; the rest are checked at runtime on bind/assign/param/return/field-write.
Annotate everything: it catches errors earlier and documents intent.
Assigning an `any` value (e.g. `get(m,k)`, `r["value"]`) to a typed local is
allowed and checked at runtime; it is not a compile error.
- `num`: finite IEEE-754 double. `int`: whole `num`, |x| <= 2^53-1 (not bigint).
  `type(3)` is `"num"`; there is no distinct runtime int.
- `str`: immutable byte string (UTF-8 passes through; `len`/`slice` are BYTES,
  `lower` is ASCII-only). Double quotes only; escapes only `\n \r \t \\ \"`; no raw newline.
- `bool`: only `true`/`false`. Conditions must be `bool` (no truthiness).
- `list`: heterogeneous, reference semantics. `map`: string keys only, reference
  semantics, insertion-ordered `keys()`. Missing map key -> `nil`.
- Record: nominal; constructor positional, all fields, in declaration order;
  `r.field` read, `r.field = v` write (type-checked). `type(r)` = type name.
- Equality `==`/`!=`: scalars by value; list/map/record/fn by identity; different
  kinds are unequal. Ordering `< <= > >=`: two `num` or two `str` (byte order) only.
- `fn`: function value. Lambda `fn(x: int) -> int { return x + base; }` captures
  outer `let` by value and outer `var`/params by reference (shared cell: writes
  are visible both ways; a `var` declared in a loop body gets a fresh cell per
  iteration). Lambdas nest. A top-level function name without `()` is a `fn`
  value (two references to it are equal). Call any `fn` value like a function; wrong arity or calling a non-`fn`
  is a runtime error (exit 2). `type(f)` is `"fn"`; print/str give `<fn>`.
  A lambda can call itself through its own `let`/`var` binding name.

## Statements and expressions
```text
let x: int = expr;   // immutable binding (contents of list/map/record still mutable)
var x: int = expr;   // mutable; params are mutable locals too
x = expr;            // var/param only; NO a[i] = v (use set(a, i, v)); r.field = v OK
if (bool) { } else if (bool) { } else { }
while (bool) { break; continue; }
return expr;  return;   // bare return / falling off end = nil
expr;                   // call for effect, e.g. print(...); push(xs, 1);
{ ... }                 // block scope; inner shadowing OK, same-block redeclare = error
```
No `for`, `do`, `switch`, ternary `?:`, `+=`/`++`/`--`, list/map literals `[]`/`{}`,
index assignment, string interpolation, single-quoted strings, `null`/`None`.
Use `while` + counter, `list(...)`, `map()`, `set(...)`, `nil`, `+`/`str(...)`.
No `sort` builtin: import `std/sort.n3` (merge sort, O(n log n)) instead of
sorting manually with nested `while` + `get`/`set`.
Loop idiom: `var i: int = 0; while (i < len(xs)) { ...; i = i + 1; }`
Precedence (low->high, left-assoc): `or`/`||`, `and`/`&&` (both short-circuit, bool
only), `==` `!=`, `<` `>` `<=` `>=`, `+` `-`, `*` `/` `%`, unary `-` `!` `not`,
postfix call `f(...)`, index `a[i]`/`m["k"]`, field `r.f`. Operands/args evaluate
left-to-right. `+`: num+num or str+str only. `/`: float division, div-by-0 = runtime
error. `%`: integer operands only, `fmod` semantics (sign of dividend).
Indexing: list index 0-based int, out-of-bounds = runtime error; map index = `get`.
Numbers: decimal literals (`3`, `3.5`, `.5`, `1e3`); non-finite results are errors.

## Builtins (complete list; arity checked at compile time)
```text
print(any...) -> nil        // space-separated + newline; num %.15g (145 not 145.0); list "<list:n>",
                            // map "<map:n>", record "<Name>", fn "<fn>", nil "nil"
str(any) -> str             // like print, but list/map/record/fn -> "<list>"/"<map>"/"<Name>"/"<fn>"
type(any) -> str           // "nil"|"num"|"bool"|"str"|"list"|"map"|"fn"|RecordName
assert(bool [, str]) -> nil // failure = runtime error (msg if given)
list(any...) -> list        map() -> map
push(list, any) -> list     // appends, returns the list
get(list|map, int|str) -> any      set(list|map, int|str, any) -> collection
len(str|list|map) -> int    has(map, str) -> bool    keys(map) -> list of str
                            // (annotation int, but type(len(x)) is "num")
range(int, int) -> list     // [a,b), b>=a, b-a<=100000, bounds within +-10000000
split(str, str) -> list     // non-empty separator; empty fields kept, incl. trailing
                            // split("a,,c,",",") = ["a","","c",""]; split("",",") = [""]
join(list, str) -> str      // every element must already be str: join needs str(x) per item
lower(str) -> str           contains(str, str) -> bool
slice(str, int, int) -> str // bytes [from, end), 0<=from<=end<=len
sqrt(num) abs(num) floor(num) ceil(num) -> num   // sqrt(x<0) = runtime error
sin(num) cos(num) tan(num) -> num      // radians; |x|>1e7 = runtime error (declared bound)
asin(num) acos(num) atan(num) -> num   // asin/acos |x|>1 = runtime error
atan2(num, num) -> num                 // atan2(y, x); atan2(0, 0) = 0
sinh(num) cosh(num) tanh(num) -> num   // overflow = runtime error; tanh saturates to +-1
log(num) log10(num) -> num             // natural / base-10; x<=0 = runtime error
exp(num) -> num                        // overflow = runtime error; underflow = 0
pow(num, num) -> num                   // 0^0=1; 0^negative, negative^non-integer,
                                       // overflow = runtime error; underflow = 0
                                       // domain errors are never silent inf/nan (like
                                       // division by zero); last-ulp results may differ
                                       // between backends/libm: round before comparing
args() -> list of str       // CLI args, excluding program name
env(str) -> str|nil         file_exists(str) -> bool
read_text(str) -> str       // path relative to process cwd; fatal on error; max 4 MiB; NUL rejected
write_text(str, str) -> int // overwrite, returns bytes written; fatal on error
append_text(str, str) -> int
read_stdin() -> str         // max 1 MiB, NUL rejected
gc() -> num                 // bytes reclaimed by tracing GC (also auto-runs)
memory_used() -> num        // bytes charged against the 64 MiB budget
```
Fallible variants return a result map `{"ok": bool, "value": any, "error": str|nil}`
(access via `r["ok"]`, `r["value"]`, `r["error"]`); expected I/O failures do not throw,
but wrong argument types still are runtime errors:
```text
try_read_text(str) -> map            // errors: not_found|open_failed|too_large|
                                     // binary_unsupported|read_failed|seek_failed|memory_budget
try_write_text(str, str) -> map      // value = bytes; open_failed|write_failed
try_write_text_atomic(str, str) -> map // temp file + rename; invalid_path|temp_open_failed|
                                     // write_failed|replace_failed|directory_sync_failed
try_claim_file_lock(str, int) -> map // cooperative lock, one per process, held to exit;
                                     // wait ms 0..5000; lock_busy|lock_already_held|
                                     // invalid_path|invalid_timeout|lock_open_failed
try_parse_int(str) -> map            // strict [+-]digits, safe-int range; invalid_integer
try_list_dir(str) -> map             // value list of names (no . or ..), OS order, max 10000;
                                     // not_found|not_a_directory|open_failed|invalid_path|too_large
try_mkdir(str) -> map                // exists|not_found|mkdir_failed|invalid_path
try_remove_dir(str) -> map           // empty dirs only; not_found|not_a_directory|not_empty|remove_failed
try_remove_file(str) -> map          // not_found|is_directory|remove_failed|invalid_path
try_rename(str, str) -> map          // never overwrites; not_found|exists|rename_failed|invalid_path
try_stat(str) -> map                 // value {size, is_dir, mtime epoch seconds}; not_found|stat_failed
try_set_env(str, str) -> map         // empty value deletes; invalid_env|set_env_failed
try_cwd() -> map                     // value cwd str; cwd_failed
try_run(list, int) -> map            // argv list of str, timeout ms 1..600000, no shell, PATH lookup,
                                     // stdin null, stderr inherited, stdout captured max 32 KiB;
                                     // value {exit, stdout}; invalid_argv|invalid_timeout|spawn_failed|
                                     // timeout|output_too_large|binary_unsupported; argv max 64, no '"' in args
now_epoch() -> num                   // wall clock epoch seconds, fractional
monotonic() -> num                   // monotonic seconds, arbitrary origin
sleep_ms(int) -> nil                 // 0..3600000, else runtime error
getpid() -> int
exit(int) -> nil                     // 0..255, else runtime error; never returns
try_tcp_connect(str, int, int) -> map // host, port 1..65535, timeout_ms 1..600000;
                                     // value = opaque int handle (max 16 open);
                                     // invalid_host|invalid_port|invalid_timeout|
                                     // dns_failed|connect_failed|timeout|
                                     // too_many_connections|network_failed;
                                     // connect_failed = refused/failed before the
                                     // deadline, timeout = deadline expired first
                                     // (same on Windows/POSIX/native)
try_tcp_send(int, str, int) -> map   // handle, data (<=32768 bytes), timeout_ms;
                                     // value = bytes sent; invalid_handle|closed|
                                     // timeout|send_failed|too_large|invalid_timeout
try_tcp_recv(int, int, int) -> map   // handle, max_bytes 1..32768, timeout_ms; one recv;
                                     // value = str chunk; invalid_handle|closed|timeout|
                                     // recv_failed|invalid_size|too_large|
                                     // binary_unsupported (NUL byte)|invalid_timeout
try_tcp_close(int) -> map            // value nil; invalid_handle (incl. double close)
try_read_bytes(str) -> map           // value = list of num 0..255 (NUL included);
                                     // max 1000000 bytes (list entry cap);
                                     // not_found|open_failed|too_large|read_failed|
                                     // seek_failed|memory_budget|invalid_path|
                                     // capability_denied
try_write_bytes(str, list) -> map    // value = bytes written; every element must be
                                     // int 0..255, validated BEFORE opening the
                                     // file (invalid never truncates);
                                     // invalid_byte|too_large|open_failed|
                                     // write_failed|invalid_path|capability_denied
try_tcp_listen(str, int) -> map      // host, port 0..65535 (0 = ephemeral);
                                     // value = {handle: int, port: int} bound port;
                                     // backlog 16, no SO_REUSEADDR;
                                     // invalid_host|invalid_port|dns_failed|
                                     // bind_failed|address_in_use|listen_failed|
                                     // too_many_connections|network_failed
try_tcp_accept(int, int) -> map      // listener handle, timeout_ms 1..600000;
                                     // value = client handle for send/recv/close;
                                     // invalid_handle|invalid_timeout|timeout|
                                     // accept_failed|too_many_connections
```
TCP handles are generation-tagged and kind-tagged (client vs listener):
use after close, a forged handle, or the wrong kind (send/recv on a
listener, accept on a client) is `invalid_handle`, never a crash.
Client and listener handles share the 16-slot table; accept checks for a
free slot before waiting, so `too_many_connections` never blocks.
Binary files are lists of num 0..255 because `str` cannot hold NUL; the
1,000,000-byte cap is the list entry cap, identical on both backends
(text reads still allow 4 MiB). Hostnames are `[A-Za-z0-9._-]` (no IPv6 literals; names resolving to
IPv6 work). DNS resolution time is bounded by the OS resolver, not timeout_ms.
Sockets left open at exit are closed by the OS.
Empty path to a `try_*` filesystem builtin is `invalid_path` on both backends.

## Capabilities (sandbox declaration)
One optional top-level declaration in the root file, after imports:
```nod3
capabilities file_read "data", file_write "out", env, process, stdin;
```
Categories: `file_read`, `file_write`, `env`, `process`, `stdin`, and
`network` (the six `try_tcp_*` builtins). With a
declaration present, using a builtin whose category is not declared is a
compile-time error (`file:line:col`, both backends), including uses
inside imported modules: `read_text`/`try_read_text`/`try_read_bytes`/`file_exists`/
`try_list_dir`/`try_stat`/`try_cwd` need `file_read`; `write_text`/
`append_text`/`try_write_text`/`try_write_text_atomic`/`try_write_bytes`/
`try_claim_file_lock`/`try_mkdir`/`try_remove_dir`/`try_remove_file`/
`try_rename` need `file_write`; `env`/`try_set_env` need `env`;
`try_run`/`getpid` need `process`; `read_stdin` needs `stdin`;
`try_tcp_connect`/`try_tcp_send`/`try_tcp_recv`/`try_tcp_close`/
`try_tcp_listen`/`try_tcp_accept` need
`network` (so `std/http.n3` needs it too; `std/db.n3` needs `file_read`
for `db_open` and `file_write` for `db_save`/`db_commit`).
`args`, `now_epoch`, `monotonic`, `sleep_ms`, `exit` need none.
`capabilities;` declares none. **No declaration at all = legacy full
access** (declared in TARGETS.md; existing programs keep working).
`file_read`/`file_write` may carry up to 8 relative roots each
(`"data"`, `"data/sub"`, `"."`): at runtime a path must be relative,
contain no `..` component, and lie under a declared root, else
`try_*` returns error `capability_denied`, `file_exists` returns
false, and the fatal variants raise a runtime error. The check is
lexical: symlinks are not resolved. Roots must be relative, use `/`,
and contain only `[A-Za-z0-9_./-]` (max 200 bytes, no trailing slash,
no `.`/`..` components except the whole root `"."`).

## Standard library modules (import, do not reinvent)
Written in NOD3 itself, in `std/`. `import "std/sort.n3";` resolves
relative to the importing file, then `$NOD3_HOME/std/`, then relative
to the compiler executable (`<exe>/std/`, `<exe>/../std/`,
`<exe>/../../std/`), then `std/`, `../std/`, `../../std/`,
`../../../std/` from the working directory. Set `NOD3_HOME` to the
NOD3 root to compile std-importing programs from any directory. Plain import merges names;
qualified `import "std/sort.n3" as Sort;` also works. All functions typed,
lists are never mutated (sort/reverse return new lists).
```text
std/sort.n3  sort_num(list)->list  sort_num_desc(list)->list
             sort_str(list)->list  is_sorted_num(list)->bool
             is_sorted_str(list)->bool
             // bottom-up merge sort O(n log n), stable, input never mutated
std/test.n3  test_suite(str)->map  test_assert(map,str,bool)->bool
             test_assert_eq(map,str,any,any)->bool
             test_assert_near(map,str,num,num,num)->bool
             test_summary(map)->int  test_exit(map)->nil
             // prints ok/FAIL per assertion + summary; test_exit exits
             // 0 when all pass, 1 on any failure (never returns)
std/text.n3  trim(str)->str  starts_with(str,str)->bool  ends_with(str,str)->bool
             replace(str,str,str)->str  repeat_str(str,int)->str
             pad_left(str,int,str)->str  pad_right(str,int,str)->str
std/list.n3  sum_num(list)->num  average_num(list)->num  min_num(list)->any (nil if empty)
             max_num(list)->any (nil if empty)  contains_value(list,any)->bool
             count_value(list,any)->int  reverse_list(list)->list
             map_list(list,fn)->list  filter_list(list,fn)->list
std/math.n3  clamp(num,num,num)->num  sign(num)->int  pow_int(num,int)->num
             gcd(int,int)->int  lcm(int,int)->int
```
Data modules (M8): fallible ones return the try_* result map
`{"ok","value","error"}`; strings are bytes (UTF-8 processed as bytes).
Bytes 0..8,11,12,14..31,127,192,193,245..255 are unrepresentable and
give error `"unsupported_byte"` where they would have to be produced.
Each module fits IR79 alone with a small main; importing several at
once can exceed the IR79 32-function ceiling (General has no problem).
```text
std/bytes.n3    byte_value(str)->int (-1 unsupported)  byte_char(int)->str ("" unsupported)
                bytes_of(str)->list|nil  string_of_bytes(list)->str|nil
                is_byte_list(list)->bool
                read_bytes_file(str)->map  write_bytes_file(str,list)->map
                // arbitrary bytes incl. NUL via try_read/write_bytes
                result_ok(any)->map  result_err(str)->map
                type_code(any)->int  // 0 nil 1 num 2 bool 3 str 4 list 5 map 6 fn 7 record
std/json.n3     parse_json(str)->map   // strict; dup keys last wins; \uXXXX+surrogates;
                                       // depth>64 "too_deep"; bad input "invalid_json"
                to_json(any)->map      // compact, insertion order; fn/record "unsupported_value"
std/csv.n3      parse_csv(str)->map    // list of rows of str; RFC4180 subset; "invalid_csv"
                to_csv(list)->map      // cells must be str; LF-joined, no trailing LF
std/datetime.n3 is_leap_year(int)->bool  days_in_month(int,int)->int
                days_from_civil(int,int,int)->int  civil_from_days(int)->list
                weekday_from_days(int)->int  // 0 Mon..6 Sun
                epoch_to_civil(int)->list    // [y,mo,d,h,mi,s] UTC, pure (no clock yet)
                civil_to_epoch(list)->map    // validates; "invalid_date"
                format_iso(int)->str         // YYYY-MM-DDTHH:MM:SSZ
                parse_iso(str)->map          // date, optional THH:MM:SS, Z or +-HH:MM
std/regex.n3    regex_search(pat,str)->map  // pattern first (like Python re); value {start,end,text,groups} or nil
                regex_match(pat,str)->map   // value bool, search (anchor ^$ for full)
                regex_replace(pat,str,str)->map  // pattern, text, replacement; $1..$9, $$ = $
                // subset: . [] [^] \d\D\w\W\s\S, greedy * + ? {n,m}, |, (...), (?:...), ^ $
                // no lazy/backref/lookahead; byte semantics; step budget -> "regex_limit"
std/encoding.n3 base64_encode(str)->map  base64_decode(str)->map  // strict, padded
                hex_encode(str)->map  hex_decode(str)->map
std/hash.n3     sha256(str)->map       // 64 hex digits, pure NOD3, ~0.14s/KiB
                fnv1a32(str)->map      // int in [0,2^32)
std/format.n3   format_num(num,int)->str        // fixed point, decimals clamped 0..15
                format_grouped(num,int,str)->str  pad_num(int,int)->str
                format_percent(num,int)->str
                parse_num(str)->map    // strict decimal; "invalid_number"
```
System modules (M9):
```text
std/path.n3     path_join(str,str)->str  path_dirname(str)->str  path_basename(str)->str
                path_ext(str)->str       // ".gz" incl. dot, "" none; leading dot is not ext
                path_stem(str)->str      glob_match(str,str)->bool  // * ? [abc] [a-z] [!abc]
std/fs.n3       fs_glob(str,str)->map    // dir, pattern -> sorted matching names (result map);
                                         // needs file_read when capabilities are declared
std/cli.n3      cli_parse(list,list,list)->map  // argv, value_opts, flag_opts ->
                                         // value {options, flags, positional};
                                         // --name value | --name=value | --flag | -- ends options;
                                         // errors unknown_option:--x, missing_value:--x,
                                         // unexpected_value:--x
                cli_help(str,list,list)->str    // prog, value_opts, flag_opts
```
Network/database modules (M10):
```text
std/http.n3     http_get(str,int)->map   // url, timeout_ms; value {status, headers
                                         // (lowercase names), body}; any status is ok
                http_post(str,str,int)->map // url, body (<=~32KiB), timeout_ms
                                         // http:// only: https -> "https_unsupported"
                                         // (no home-grown TLS); redirects <=5;
                                         // body <=262144 else "response_too_large";
                                         // invalid_url|malformed_response|
                                         // too_many_redirects|request_too_large +
                                         // transport errors passed through
                http_serve_once(int,fn,int)->map // listener handle, handler, timeout_ms;
                                         // one request, handler({method,path,
                                         // headers,body}) -> str body (200) or
                                         // {status,body}; value {method,path,
                                         // status}; head <=32768, body <=262144,
                                         // no chunked requests; malformed_request|
                                         // request_too_large|invalid_response
std/db.n3       db_open(str)->map        // value db; missing file = empty db
                db_create_table(map,str,list)->map  // db, name, columns
                db_insert(map,str,list)->map        // value rowid
                db_select(map,str,map)->map  // value list of row maps (+_rowid);
                                         // query {where_col,where_op,where_value,
                                         // order_col,order_desc,limit,offset}
                db_update(map,str,map)->map  // query {set:{col:val}, where_*}; value count
                db_delete(map,str,map)->map  // value count
                db_count(map,str)->map  db_tables(map)->map  db_save(map)->map
                db_begin(map)->map  db_commit(map)->map  db_rollback(map)->map
                                         // embedded tabular engine, atomic save;
                                         // NOT SQLite / not SQLite-format compatible;
                                         // where_value is bound data (no SQL string,
                                         // injection impossible by construction)
std/sqlite.n3   sqlite_available()->bool // false: declared blocked interface;
                sqlite_open(str)->map    // every call -> error "sqlite_unavailable"
                sqlite_exec(map,str,list)->map  sqlite_query(map,str,list)->map
```

## Limits (hard; exceeding = compile or runtime error)
Source <=8 MiB/module, <=32 MiB total imported, <=256 modules, import depth <=12,
<=262144 tokens total, <=1024 functions, <=256 record types, <=24 fields/type,
<=24 params/args, <=2048 locals, nesting depth <=80, string literal <1024 bytes,
recursion depth <=256, managed allocation <=64 MiB, list/map <=1,000,000 entries,
index <=10,000,000. Generated C <=32 MiB.
Native PE64 IR79 ceilings (M13): <=256 functions, <=24 params, <=64 locals
(<=24 unwind frame vars), <=2048 literal slots of <=1023 bytes, <=12 graph
modules (<=16 nodes, <=4 inputs/seek axes), file read/text ops <=4 MiB,
code buffer 1 MiB. Legacy native profiles keep their smaller historical
ceilings; see `TARGETS.md`. Sandbox: only the declared
capabilities above; without a declaration the program runs with full
process permissions (legacy).

## Examples (verified)
```nod3
fn tally(input: str) -> map {
    let counts: map = map();
    let words: list = split(lower(input), " ");
    var i: int = 0;
    while (i < len(words)) {
        let w: str = words[i];
        if (has(counts, w)) { set(counts, w, get(counts, w) + 1); }
        else { set(counts, w, 1); }
        i = i + 1;
    }
    return counts;
}
fn main() -> int {
    let c: map = tally("RED green red blue red");
    print("red", get(c, "red"), "distinct", len(keys(c)));
    return 0;
}
```
Output: `red 3 distinct 3`
```nod3
type Player { name: str; hp: num; active: bool; }
fn main() -> int {
    let team: list = list(Player("Astra", 90, true), Player("Borin", 70, false));
    var total: num = 0;
    var i: int = 0;
    while (i < len(team)) {
        let p: Player = team[i];
        if (p.active) { total = total + p.hp; }
        i = i + 1;
    }
    print(type(team[0]), team[0].name, "active-hp", total);
    return 0;
}
```
Output: `Player Astra active-hp 90`
```nod3
fn main() -> int {
    let r: map = try_parse_int("42");
    if (not r["ok"]) { print("bad int:", r["error"]); return 1; }
    let parts: list = split("a,b,c", ",");
    print("value", r["value"] + 8, "joined", join(parts, "-"), "args", len(args()));
    return 0;
}
```
Output: `value 50 joined a-b-c args 0`
