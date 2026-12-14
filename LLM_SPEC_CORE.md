# NOD3 L0 core (L1 docs/spec/; L2 LLM_SPEC.md)
Checked->C11;errors
`file:line:col:msg`,some `repair:{...}`;exit2 runtime.Near-miss map-key
known map=compile error(probe has()). Top:import/type/fn(+L1 decls) OR
script stmts(wrapped main,not with fn main) OR one `fn
main()`(fall-off=nil=exit0;return int/nil 0..255).No
globals/classes/exceptions/async/generics/default/vararg.`;`+braces
req.;comments `#`/`//`.Idents `[A-Za-z_][A-Za-z0-9_]*`<=63;reserved also
in/app/clock/port/prove/seek/void/capabilities/native/intent.
```text
import idiom; // merges; `as Util`->Util.fn(...)
type P{name:str;hp:num;} fn heal(p,n){p.hp+=n;return p.hp;}
let p=P("A",90);let f=fn(x){return x*2;};print(heal(p,10),f(3));
```
Imports top-only:std name/relative `.n3`(no `../`);plain merges transitive.Annotate OMIT except record fields/int hot loops; never `let
m:int=(a+b)/2`(/ float,floor first). Sugar:`if c {} else if c {} while c {}` (()opt.),`for x in xs{}` list only(chars(s)=bytes;continue
advances),`for i,x in xs{}`, `for k,v in m{}`(keys
snapshot),break/continue,`{"k":v}`, `x+=e;-=*=/%=` also
`r.f+=e;a[k]+=e;`,`let x=e?;return e?;e?;` (below),f"a {e} b"=str(e)({{}}
literal,no format).Absent do/switch/ternary/++/--/'str'/null/eprint.No sort
builtin:import sort; num=finite double,int=whole
|x|<=2^53-1,type(3)="num",cond bool only.str immutable bytes:len/slice
BYTES,lower ASCII,`"` only,escapes `\n\r\t\\\"`,no raw newline,s[i] ERR.list
heterog. ref,0-based,OOB err,missing map key=nil.map str-key ref,insertion
keys().Record nominal,ctor positional all fields,r.f
checked,type(r)=name.`==` scalar value,collections/fn identity;cmp
num|str(bytes).Lambda let=value,var/param=reference capture;fn name=fn
value;wrong arity=runtime err.let immutable binding(contents
mut.),var/params mutable,shadow OK;builtin names shadowable by locals/params/for only(local-first;top fn/type/import reserved).Prec or/||
and/&&(short-circuit) ==/!= cmp +- */% unary(-,not,!) postfix.`+`
num|str,`/` float /0 error,`%` int operands only.Lit 3 3.5 .5 1e3 0x10.print
space+NL,%.15g,list/map "<list:n>",print()=empty line. Builtins(arity
checked):print(...) str type assert(b[,msg]) list(...) map() push get set
len has(m,k) keys(m) range(a,b)=[a,b) split(s,sep) join(xs,sep) lower
contains slice sqrt abs floor ceil sin cos tan atan2 log log10 exp pow args
env(k)->str|nil file_exists {read,write,append}_text read_stdin
now_epoch sleep_ms exit. args()=str list,no prog name;read_stdin()=whole
stdin.split keeps empties,join str only,slice bytes[a,b),math domain
err,never inf/nan,paths cwd-relative,read<=4MiB,NUL rejected.
Fallible=result `{"ok","value","error"}`,no throw:try_{read_text,write_text,write_text_atomic,parse_int,list_dir,
mkdir,remove_dir,remove_file,rename,stat,set_env,run(argv,t_ms),
read_bytes,write_bytes}. `let x=e?;` unwraps or
returns error as-is(fn returns result/any;non-result=runtime error;?
whole-RHS only).Or r["ok"]/r["value"].Native:+handle/bytes/out
handle/i32/f32(docs/native.md;verify tools/nod3ffi.py).Agent/native/graph/packs:append L1,never guess. Std
`import x;`=std/x.n3,result-fallible,no mutation except
push/inc_key/add_key: idiom:chars lines words ints_in join_str parse_{int,num}_or char_at last
pop_list take drop index_of copy_list unique zip_lists enumerate_list
sort_{by,desc_by,with} cmp_{num,str} find_by index_by sorted_keys sum_field
max_by min_by map_of get_or inc_key add_key merge_maps count_by group_by
count_where ok_{or,map,then} err_prefix first_err all_ok col sum_by
rows_to_maps map_list/filter_list pairs_sort_by_key extend_list diff_keys
group_{sum,count} schema_{of,check} report_{kv,rows,table} stats_line
(fn:sort_by/desc/with,max/min/find/index/group_by,count_where,
map/filter_list,ok_map/then;stable,key once/elem.idx:col,sum_by,
group_sum/count;sum_field=key,count_by=values.+text/list/sort; chars=1B
strs,lines drop trailing empty,words=whitespace) sort:sort_{num,num_desc,str};text:trim starts_with ends_with replace upper;
list:{sum,average,min,max}_num reverse_list;math:clamp sign pow_int gcd lcm
json:parse_json to_json read_json_file write_json_atomic csv:parse_csv
csv_cursor csv_next csv_failed to_csv;hash:sha256 fnv1a32(result) L1:agent cli-fs data net-web db gfx ml
task thread(docs/thread.md).Limits:recursion<=256,alloc<=64MiB,params/args<=24,fns<=1024,
literal<1024B,list/map<=1e6.
