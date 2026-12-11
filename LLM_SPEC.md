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
Top level only, in any order after imports: `import`, `graph`, `type`, `fn`.
Exactly one `fn main() -> int` (0 params; return `int`/`num`/`nil`/`any`, exit code 0..255
or `nil`=0). No global variables, classes, exceptions, async,
generics, default/vararg params, package manager, networking.
Comments: `#...` or `//...`. Semicolons required. Braces required for blocks.
Identifiers: `[A-Za-z_][A-Za-z0-9_]*`, max 63 chars. Reserved (never declare):
`fn let var if else while return true false nil and or not break continue for type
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
No `sort` builtin: sort manually with nested `while` + `get`/`set`.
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
```

## Standard library modules (import, do not reinvent)
Written in NOD3 itself, in `std/`. `import "std/sort.n3";` resolves
relative to the importing file, then `$NOD3_HOME/std/`, then `std/`,
`../std/`, `../../std/`, `../../../std/` from the working directory, so
programs in subdirectories can use it. Plain import merges names;
qualified `import "std/sort.n3" as Sort;` also works. All functions typed,
lists are never mutated (sort/reverse return new lists).
```text
std/sort.n3  sort_num(list)->list  sort_num_desc(list)->list
             sort_str(list)->list  is_sorted_num(list)->bool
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

## Limits (hard; exceeding = compile or runtime error)
Source <=8 MiB/module, <=32 MiB total imported, <=256 modules, import depth <=12,
<=262144 tokens total, <=1024 functions, <=256 record types, <=24 fields/type,
<=24 params/args, <=2048 locals, nesting depth <=80, string literal <1024 bytes,
recursion depth <=256, managed allocation <=64 MiB, list/map <=1,000,000 entries,
index <=10,000,000. Generated C <=32 MiB. No sandbox: file/env access runs with the
process permissions.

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
