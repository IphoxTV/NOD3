# NOD3 core — LLM spec (packs/full: LLM_SPEC.md)
Checked -> C11. `tools/nod3.py check p.n3` / `run p.n3 args...`.
Errors `file:line:col: msg`, some `repair:{...}`; exit2 runtime.
Top level: import/graph/type/fn/capabilities/intent/native fn, OR
script mode (wrapped main; not with fn main) or one `fn main()`
(fall-off=nil=exit0). No globals/classes/exceptions/async/generics/
vararg. `;`+braces; comments `#`/`//`.
```text
import idiom; // merges; `as Util` -> Util.fn(...)
type Player{name:str;hp:num;}
fn heal(p,n){p.hp+=n;return p.hp;}
let p=Player("Astra",90); print(heal(p,10));
```
Imports top-only, relative `.n3`, no `../`; `import "pkg:name";`.
Annotations optional(any,runtime-checked): OMIT except record
fields/int hot loops; never `let mid:int=(lo+hi)/2`(/ float;floor
first). Sugar(=core):
`if c {} else if c {} while c {}` (()opt.), `[1,2]` list,
`{"k":v}` map (str keys), `for x in xs{}` (list only; chars(s) for
bytes; continue advances), `for i,x in xs{}`, `for k,v in m{}`, `x+=e;`
`-= *= /= %=` also `r.f+=e;` `a[k]+=e;`, `a[i]=v;` `m[k]=v;`
(=set, evaluated once), f"a {e} b" (=concat str(e), {{ }} literal),
`let x=e?;`/`return e?;`/`e?;` result propagation (below).
Absent: do/switch/ternary/++/'str'/null. Trace `at fn()(file:line)` max12; near-miss map-key on known
map=compile error(probe has()). No sort builtin:import sort;
Types:any num int bool str list map nil fn+records;known mismatch
=compile error. num finite double;int whole |x|<=2^53-1. str bytes
(len O(1)/slice bytes,lower ASCII), `"` only, escapes \n\r\t\\\";
s[i] ERROR.Conditions bool only.list/map reference;map str keys
insertion-ordered hash-indexed, missing=nil; list 0-based OOB error.
Record nominal, ctor positional, r.f checked. `==` scalars value,
collections identity; `<` num|str. Lambda captures let by value,var/param by reference. let immutable
binding,var/params mutable;
shadow OK; builtin names shadowable by locals/params/for only (local-first; top fn/type reserved). Precedence or>and>== >cmp>+- >*/% >unary>postfix.
`+` num|str; `/` float /0 error; `%` int fmod sign. print space-sep
+NL, num %.15g, list "<list:n>".
Builtins(arity checked): print(...) str type assert list(...) map()
push get set len has keys range(a,b)=[a,b) split join lower contains
slice(s,from,end) sqrt abs floor ceil sin cos tan asin acos atan
atan2 sinh cosh tanh log log10 exp pow (domain=runtime error, never
inf/nan) args env file_exists read_text write_text append_text
read_stdin gc memory_used now_epoch monotonic sleep_ms getpid exit.
split keeps empties;join needs str elements(join_str converts);
paths relative cwd, read<=4MiB, NUL rejected.
Fallible=result map {"ok","value","error"}, no throw: try_read_text
try_write_text try_write_text_atomic try_parse_int try_list_dir
try_mkdir try_remove_dir/file try_rename try_stat try_set_env try_cwd
try_run try_claim_file_lock try_read_bytes try_write_bytes. `let x=e?;`
unwraps e["value"] or returns error map unaltered(fn returns
result/any;non-result=runtime error;? only whole-RHS statement).
Or unwrap r["value"]/r["ok"], ok_or, ok_then/err_prefix chain. Packs tcp/https/
sqlite/gfx/arr/native/graph: LLM_SPEC.md, same result shape.
Sandbox:after imports `capabilities file_read "data", file_write
"out", env, process, stdin, network;` undeclared reachable use=
compile error (dead imports exempt); none=legacy full
EXCEPT native/graphics; paths relative, no `..`, outside root=
capability_denied.Root "./data" anchors to source dir(compile
time),plain "data" cwd-relative;PE64 anchored=compile error.Agent:
`intent agent, ops N, time_ms N, memory_kb N, output_bytes N, seed N,
host "h";` + capabilities REQUIRED (default deny, budgets=hard exit 2).
Std `import x;`=std/x.n3(fallible=result map):
idiom: chars lines words ints_in parse_int_or parse_num_or char_at
 join_str last pop_list take drop index_of copy_list unique
 zip_lists enumerate_list pairs_sort_by_key sort_by(num-or-str key)
 max_by min_by extend_list find_by index_by cmp_num cmp_str
 sort_with map_of get_or inc_key add_key merge_maps count_by ok_or
 ok_map ok_then err_prefix first_err all_ok sorted_keys sum_field
 group_by count_where sort_desc_by diff_keys
 col sum_by group_sum group_count rows_to_maps schema_of
 schema_check report_kv report_rows report_table stats_line
 (signatures std/README.md); also brings text+list+sort
sort: sort_num/desc sort_str is_sorted_num/str; math: clamp sign
 pow_int gcd lcm; json: parse_json(native) to_json read_json_file write_json_atomic; csv: parse_csv to_csv;
 encoding: base64_encode/decode hex_encode/decode; hash: sha256 sha1
 fnv1a32 (native, result map); regex: regex_search/match/replace (value
 {start,end,text,groups}|nil); schema: schema_validate to/from_json;
 data: data_query data_col_*; kit: url_encode/decode hmac_sha256
 ini_parse template_render stats_summary queue_new/push/pop/len;
 text: trim upper starts/ends_with replace pad_left/right;
 +datetime/format/path/fs(fs_glob/fs_walk/fs_mkdir_p/fs_files/
 fs_snapshot)/cli(cli_parse/cli_help/cli_help_desc/cli_spec/cli_usage/
 cli_main/env_or/arg_at/run_out/run_retry/exit_code/claim_lock)/http/db/
 sqlite/https/event/graphics/ui/audio/task(+run_watch)/web/ml/exact/zone
 (LLM_SPEC.md).
Example:`import idiom;let c=count_by(words(lower("RED green red")));
print(c["red"]);`->`2`
Limits:recursion<=256,alloc<=64MiB,args<=24,functions<=1024
(PE64 tree-shaken).PE64 packs General-only.memory_used exact
bytes changed(str header/map index;<=1B interned).
