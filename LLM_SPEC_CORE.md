# NOD3 core L0 (domain L1: docs/spec/; full L2: LLM_SPEC.md)
Checked->C11.`tools/nod3.py check p.n3`/`run p.n3 args...`
Errors `file:line:col:msg`,some `repair:{...}`;exit2 runtime.
Near-miss map-key known map=compile error(probe has()).
Top:import/graph/type/fn/capabilities/intent/native fn,OR script
statements(wrapped main,not with fn main),OR one `fn main()`
(fall-off=nil=exit0;return int/nil 0..255).No globals/classes/
exceptions/async/generics/default/vararg.`;`+braces required;
comments `#`/`//`.Idents `[A-Za-z_][A-Za-z0-9_]*`<=63.
```text
import idiom; // merges names; `as Util`->Util.fn(...)
type Player{name:str;hp:num;}
fn heal(p,n){p.hp+=n;return p.hp;}
let p=Player("Astra",90);print(heal(p,10));
```
Imports top-only:std name,relative `.n3`(no `../`),
`import "pkg:name";`;plain merges transitive names.Annotations
OMIT except record fields/int hot loops;never
`let mid:int=(lo+hi)/2`(/ float,floor first).
Sugar(=core):`if c {} else if c {} while c {}` (()opt.),
`for x in xs{}` list only(chars(s)=bytes;continue advances),
`for i,x in xs{}`,`for k,v in m{}`(keys snapshot),break/continue,
`[1,2]`,`{"k":v}`,`x+=e; -=*=/%=` also `r.f+=e;a[k]+=e;`,
`a[i]=v;m[k]=v;`,`let x=e?;return e?;e?;`(result,below),
f"a {e} b"=str(e)({{ }} literal,no format).Absent do/switch/
ternary/++/--/'str'/null/eprint.No sort builtin:import sort;
Types any num int bool str list map nil fn+records.num finite
double,int whole |x|<=2^53-1,type(3)="num",conditions bool only.
str immutable bytes:len/slice BYTES,lower ASCII,`"` only,escapes
`\n\r\t\\\"`,no raw newline,s[i] ERROR.list heterogeneous ref,
0-based,OOB error,missing map key=nil.map str-key ref,insertion
keys(),hash-indexed.Record nominal,ctor positional all fields,
r.f checked,type(r)=name.`==` scalar value,collections/fn
identity;cmp num|str(bytes).Lambda let=value,var/param=reference
capture;fn name=fn value;wrong arity=runtime error.let immutable
binding(contents mutable),var/params mutable,shadow OK;
builtin names shadowable by locals/params/for only(local-first;
top fn/type/import reserved).Prec or/|| and/&&(short-circuit)
==/!= cmp +- */% unary postfix.`+` num|str,`/` float /0 error,
`%` int fmod.Lit 3 3.5 .5 1e3 0x10.print space+NL,%.15g,
list/map "<list:n>".
Builtins(arity checked):print(...) str type assert(b[,msg])
list(...) map() push(xs,v) get(xs|m,k) set(xs|m,k,v) len has(m,k)
keys(m) range(a,b)=[a,b) split(s,sep) join(xs,sep) lower
contains slice(s,a,b) sqrt abs floor ceil sin cos tan asin acos
atan atan2(y,x) sinh cosh tanh log log10 exp pow(x,y) args
env(k)->str|nil file_exists read_text write_text append_text
read_stdin gc memory_used now_epoch monotonic sleep_ms(n)
getpid exit(n).split keeps empties,join str only,slice bytes[a,b),
math domain=runtime error never inf/nan,paths cwd-relative,
read<=4MiB,NUL rejected,stdin<=1MiB,sleep 0..3600000,exit 0..255.
Fallible=result `{"ok","value","error"}`,no throw:try_read_text
try_write_text try_write_text_atomic try_parse_int try_list_dir
try_mkdir try_remove_dir try_remove_file try_rename try_stat
try_set_env try_cwd try_run(argv,t_ms) try_claim_file_lock(p,wait)
try_read_bytes try_write_bytes.`let x=e?;` unwraps value or
returns error unaltered(fn returns result/any;non-result=runtime
error;? whole-RHS only).Or r["ok"]/r["value"],ok_or/ok_then.
Sandbox/agent/native/graph/packs:append L1(docs/spec/),never guess.
Std `import x;`=std/x.n3,fallible=result,unmutated except
push/inc_key/add_key:
idiom:chars lines words ints_in join_str parse_int_or
parse_num_or char_at last pop_list take drop index_of copy_list
unique zip_lists enumerate_list sort_by sort_desc_by sort_with
cmp_num cmp_str find_by index_by sorted_keys sum_field max_by
min_by map_of get_or inc_key add_key merge_maps count_by
group_by count_where ok_or ok_map ok_then err_prefix first_err
all_ok sum_by rows_to_maps map/filter_list pairs_sort_by_key
extend_list diff_keys group_sum group_count schema_of schema_check
report_kv report_rows report_table stats_line
(=(xs,fn);sort_* stable,key once/elem;also brings text+list+sort)
sort:sort_num sort_num_desc sort_str is_sorted_num is_sorted_str
text:trim starts_with ends_with replace upper
list:sum_num average_num min_num max_num reverse_list
math:clamp sign pow_int gcd lcm
json:parse_json to_json read_json_file write_json_atomic
csv:parse_csv to_csv;hash:sha256 sha1 fnv1a32(result)
Example:`import idiom;let c=count_by(words(lower("RED green red")));
print(c["red"]);`->`2`
L1:agent cli-fs data net-web db gfx ml task.
Limits:recursion<=256,alloc<=64MiB,params/args<=24,fns<=1024,
literal<1024B,list/map<=1e6.sqlite/arr both,L1.
