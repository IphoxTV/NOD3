# NOD3 core — LLM spec (paste this; packs/full: LLM_SPEC.md)
Checked language -> C11. `python tools/nod3.py check p.n3` (ms, repair
loop) / `run p.n3 args...`. Errors `file:line:col: msg near 'tok'`,
some `repair:{...}`; runtime exit 2.
Top level: import/graph/type/fn/capabilities/intent/native fn, OR
script mode: statements at top level (wrapped in main; script vars
are main locals, fns do not capture them; not with fn main, not in
imports). Or one `fn main(){...}` (fall-off=nil=exit 0). No globals/
classes/exceptions/async/generics/vararg. `;`+braces required,
comments `#`/`//`; keywords+builtin names reserved.
```text
import idiom;        // merges; `as Util` -> Util.fn(...)
type Player { name: str; hp: num; }
fn heal(p, n) { p.hp += n; return p.hp; }
let p=Player("Astra",90); print(heal(p,10));
```
Imports top-only, relative `.n3` no `../`; `import "pkg:name";` offline.
Write short: annotations optional (default any,
runtime-checked) — OMIT except record fields, int for hot loops, and
never `let mid: int=(lo+hi)/2` (/ is float; floor() first). Sugar
(desugars to core): `[1,2]` list, `{"k":v}` map (str keys), `for x in xs { }` (list only;
chars(s) for bytes; continue advances), `x+=e;` `-= *= /= %=` also
`r.f+=e;` `a[k]+=e;`. Absent: do/switch/ternary/++/`a[i]=v`
(set(a,i,v))/interpolation/'str'/null.
No sort builtin: import sort;
Types: any num int bool str list map nil fn + records; known mismatch
=compile error. num finite double; int whole |x|<=2^53-1, type(3)=
"num". str immutable BYTES (len/slice bytes, lower ASCII), `"` only,
escapes \n\r\t\\\"; s[i] ERROR (slice/chars). Conditions must be bool
(no truthiness). list/map reference; map str keys, insertion-ordered,
missing=nil, m[k]=get; list 0-based, OOB error. Record nominal, ctor
positional all fields, r.f checked. `==` scalars value, collections
identity, cross-kind unequal; `<` num-num|str-str. Lambda
`fn(x){return x+base;}` captures let by value, var/param by reference
(loop var fresh/iteration). let immutable binding (contents mutable),
var/params mutable; shadow OK, same-block redeclare error. Precedence
or>and>== >comparisons>+- >*/% >unary>postfix; and/or short-circuit.
`+` num|str only; `/` float /0 error; `%` int, fmod sign; non-finite
=error. print space-sep+NL, num %.15g (145 not 145.0), list
"<list:n>", bool true/false.
Builtins (arity checked): print(...) str type assert list(...) map()
push get set len has keys range(a,b)=[a,b) split join lower contains
slice(s,from,end) sqrt abs floor ceil sin cos tan asin acos atan
atan2 sinh cosh tanh log log10 exp pow (domain=runtime error, never
inf/nan) args env file_exists read_text write_text append_text
read_stdin gc memory_used now_epoch monotonic sleep_ms getpid exit.
split keeps empties (split("",",")=[""]); join needs str elements
(join_str converts); paths relative cwd, read<=4MiB, NUL rejected.
Fallible=result map {"ok","value","error"}, no throw: try_read_text
try_write_text try_write_text_atomic try_parse_int try_list_dir
try_mkdir try_remove_dir/file try_rename try_stat try_set_env try_cwd
try_run try_claim_file_lock try_read_bytes try_write_bytes. Unwrap
r["value"]/r["ok"]/r["error"] or ok_or(r,fallback). Packs tcp/https/
sqlite/gfx/arr/native/graph: LLM_SPEC.md, same result shape.
Sandbox: after imports `capabilities file_read "data", file_write
"out", env, process, stdin, network;` undeclared use=compile error
(incl imports); none declared=legacy full EXCEPT native/graphics;
paths relative, no `..`, outside root=capability_denied. Agent:
`intent agent, ops N, time_ms N, memory_kb N, output_bytes N, seed N,
host "h";` + capabilities REQUIRED (default deny, budgets=hard exit 2).
Std `import x;` = std/x.n3 (fallible=result map):
idiom: chars lines words ints_in parse_int_or join_str last pop_list
 take drop index_of unique zip_lists enumerate_list sort_by map_of
 get_or inc_key count_by ok_or col sum_by group_sum group_count
 rows_to_maps schema_of schema_check report_kv report_rows
 report_table stats_line; also brings text (trim starts_with
 ends_with replace repeat_str pad_left/right) + list (sum_num
 average_num min_num max_num contains_value count_value reverse_list
 map_list filter_list)
sort: sort_num/desc sort_str is_sorted_num/str; math: clamp sign
 pow_int gcd lcm; json: parse_json to_json; csv: parse_csv to_csv;
 encoding: base64_encode/decode hex_encode/decode; hash: sha256 sha1
 fnv1a32 (result map); regex: regex_search/match/replace (value
 {start,end,text,groups}|nil); schema: schema_validate to/from_json;
 data: data_query data_col_*; kit: url_encode/decode hmac_sha256
 ini_parse template_render stats_summary queue_new/push/pop/len;
 +datetime/format/path/fs/cli/http/db/sqlite/https/event/graphics/ui/
 audio/task/web/ml/exact/zone (LLM_SPEC.md).
Example: `import idiom; let c=count_by(words(lower("RED green red")));
print(c["red"], len(keys(c)));` -> `2 2`
Limits: recursion<=256, alloc<=64MiB, args<=24. PE64 packs General-only.
