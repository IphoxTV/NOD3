# NOD3 General — LLM spec, full (paste LLM_SPEC_CORE.md for core tasks;
# this file adds packs/limits detail)
Statically-annotated, dynamically-checked language -> C11. Write only this subset.
Run: `python tools/nod3.py check prog.n3` (validate, ms, repair loop) / `run prog.n3 args...`
Errors `file:line:col: msg near 'tok'`, some with `repair:{...}` (tools/nod3_agent.py). Runtime exit 2 + stack.

## Shape
Top level: `import`, `graph`, `type`, `fn`, one optional `capabilities`, one optional
`intent`, `native fn` (root only), OR script-mode statements (root file only, wrapped
in a synthetic main; script vars are main locals, top fns do not capture them; not
together with `fn main`, no import side effects). Or exactly one `fn main()`
(0 params; fall-off=nil=exit 0; return int/num/nil/any 0..255).
No globals/classes/exceptions/async/generics/default/vararg params. Comments `#` or `//`. `;` and braces required.
Identifiers `[A-Za-z_][A-Za-z0-9_]*` <=63. Reserved: fn let var if else while return true false nil and or not
break continue for type capabilities native intent port prove seek clock in app void + builtin names.
```text
import "lib/util.n3";            // names merged
import "lib/util.n3" as Util;    // Util.fn(...), Util.Type(...)
type Player { name: str; hp: num; }
fn heal(p, n) { p.hp += n; return p.hp; }
let p = Player("Astra", 90); print(heal(p, 10));
```
Imports top-only: `import idiom;` = std/idiom.n3 (short always std), or relative
`.n3`, no `../`/absolute; nested/forward OK, deduped.
Packages: `import "pkg:name";`/`"pkg:name/mod.n3"` (offline, PACKAGES.md; hash-verified compile-time).
Graph: `graph "g.n3" as g;` `g(nums...)` -> map+`"proofs_ok"`, `g_seek(...)`+`"seek_found"`.

## Types
`any num int bool str list map nil fn` + record names. Annotations optional (default any):
OMIT except record fields, int hot loops (native+bound-checked), native fn; never
`let mid: int=(lo+hi)/2` (/ float, floor first). Known mismatch=compile error, rest runtime.
- num finite double; int whole num |x|<=2^53-1; `type(3)="num"`.
- str immutable bytes (UTF-8 passes; len/slice BYTES; lower ASCII-only). `"` only; escapes `\n\r\t\\\"`; no raw newline.
- bool only true/false; conditions must be bool (no truthiness).
- list heterogeneous, reference; map str keys, reference, insertion-ordered keys(); missing key -> nil.
- record nominal; ctor positional all fields in order; `r.f` read/write checked; `type(r)`=name.
- `==`: scalars value, list/map/record/fn identity, cross-kind unequal. `< <= > >=`: num-num or str-str (bytes).
- fn value: lambda `fn(x: int) -> int { return x + base; }` captures let by value, var/params by reference
  (shared cell; loop-body var = fresh cell/iteration); top-level name = fn value; wrong arity = runtime error.

## Statements/expressions
```text
let x = e;  var x: int = e;        // let immutable binding (contents mutable); params mutable
x = e;  x += e;                    // var/param only; -= *= /= %= too, also r.f+=e, a[k]+=e
if (b) {} else if (b) {} else {}   while (b) { break; continue; }
for x in xs { }                    // list only (chars(s) for bytes); continue advances
let a = [1, 2];  let m = {"k": 1}; // list/map literals; []/{} empty
return e;  return;                 // bare/fall-off = nil
{ ... }                            // block scope; shadow OK; same-block redeclare error
```
Sugar desugars to core tokens (shared General/PE64, ticks agent ops as desugared).
Absent: do/switch/ternary/++/--/index-assign a[i]=v
(set(a,i,v))/interpolation/'str'/null. No sort builtin: std/sort.n3.
Precedence low->high: or/||, and/&& (short-circuit, bool), ==/!=, comparisons, +-, */%, unary -/!/not,
postfix call/index/field. Left-to-right eval. `+` num+num|str+str. `/` float, /0 runtime error.
`%` int operands, fmod sign. List index 0-based, OOB runtime error; map index = get. Literals 3, 3.5, .5, 1e3;
non-finite results are errors.

## Builtins (complete; arity compile-checked)
```text
print(any...) str(any) type(any) assert(bool[,str]) // space-sep+NL, num %.15g, list "<list:n>"
list(any...) map() push(list,any)->list get(list|map,int|str) set(list|map,int|str,any)
len(str|list|map) has(map,str) keys(map) range(int,int) // [a,b) b>=a <=100000; type(len(x))="num"
split(str,str) join(list,str) lower(str) contains(str,str) slice(str,int,int)
  // split keeps empties (split("",",")=[""]); join needs str; slice bytes [from,end)
sqrt() abs() floor() ceil() sin() cos() tan() asin() acos() atan() sinh() cosh() tanh() log() log10() exp() (num)->num
atan2(num,num) pow(num,num) // domain=runtime error never inf/nan; atan2(0,0)=0 pow(0,0)=1
args()->list env(str)->str|nil file_exists(str) read_text(str) write_text(str,str) append_text(str,str)
read_stdin() gc() memory_used() // relative cwd; read<=4MiB NUL rejected, stdin 1MiB
```
Fallible: result map `{"ok":bool,"value":any,"error":str|nil}`; I/O failure no throw. Empty path = invalid_path.
```text
try_read_text(str) try_write_text(str,str) try_write_text_atomic(str,str) try_parse_int(str)
  // not_found|too_large|binary_unsupported|...; atomic temp+rename; parse strict, invalid_integer
try_claim_file_lock(str,int) // cooperative 1/process, wait 0..5000ms, lock_busy|...
try_list_dir(str) try_mkdir(str) try_remove_dir(str) try_remove_file(str) try_rename(str,str) try_stat(str)
  // names no ./.. <=10000; remove_dir empty only; rename never overwrites; stat {size,is_dir,mtime}
try_set_env(str,str) try_cwd()  // empty value deletes; invalid_env; cwd value str
try_run(list,int) // argv, timeout ms, no shell, stdout<=32KiB, value {exit,stdout}
now_epoch() monotonic() sleep_ms(int) getpid() exit(int)  // sleep 0..3600000; exit 0..255 never returns
try_tcp_connect(str,int,int) try_tcp_send(int,str,int) try_tcp_recv(int,int,int) try_tcp_close(int)
try_tcp_listen(str,int) try_tcp_accept(int,int) try_tcp_send_bytes(int,list,int) try_tcp_recv_bytes(int,int,int)
  // *_bytes list 0..255 NUL incl, General-only; host,port,timeout_ms; 64 slots,
  // forged/closed=invalid_handle; <=32768B; listen 0=ephemeral {handle,port}; no IPv6
try_read_bytes(str) try_write_bytes(str,list) // 0..255 NUL incl <=1e6; validates before opening
try_poll(list,int) try_https_request(str,str,int,str,str,int,str) // packs General-only;
  // https method,host,port,path,body,timeout,ca_file (""=system), verify always on
try_sqlite_available() try_sqlite_open(str) try_sqlite_exec(int,str,list) try_sqlite_query(int,str,list)
try_sqlite_close(int)  // pack docs/sqlite.md: system libsqlite3, params bound, sqlite_unavailable if absent
try_gfx_open(int,int,str,str) try_gfx_draw(int,list) try_gfx_present(int) try_gfx_save(int,str,str)
try_gfx_close(int)  // pack docs/graphics.md: w,h,title,headless|window|auto; draw batch validated whole
try_arr_create(int,int,any) try_arr_op(str,int,any,num) try_arr_stats(str,int) try_arr_shape(int)
try_arr_get(int) try_arr_close(int)  // pack docs/ml.md: dense f64 handles, no capability (pure compute)
```

## Capabilities (sandbox)
Optional, root file after imports: `capabilities file_read "data", file_write "out", env, process, stdin;`
Categories: file_read file_write env process stdin network native graphics. Undeclared use = compile error (incl imports): reads/list/stat/cwd/exists=file_read;
writes/mkdir/remove/rename/lock/write_bytes=file_write; env/set_env=env; run/getpid=process;
read_stdin=stdin; tcp_*/poll/https=network; native fn=native; gfx_*=graphics (gfx_save also file_write);
sqlite_open=file_read+file_write. args/time/sleep/exit/arr_* need none. `capabilities;` = none.
**No declaration = legacy full access EXCEPT native/graphics** (never covered by legacy).
file roots: <=8 each, relative, chars `[A-Za-z0-9_./-]`, no trailing slash/dot components (whole "." OK);
runtime path relative, no `..`, under root else try_* `capability_denied`, exists=false, fatal=error.
Lexical check (agent mode also resolves symlinks).
Native: `native fn f(x: num) -> num from "m" symbol "hypot";` types required, base-name lib only (docs/native.md).
Agent (unsupervised LLM programs, docs/agent.md): after imports `intent agent, time_ms N, ops N, memory_kb N,
output_bytes N, seed N, host "h";` + capabilities REQUIRED (default deny; native/graphics/process and
rootless file access refused; network needs host clause; literal+dynamic paths/hosts enforced, symlink
escape denied; budgets hard errors; seed=virtual clock; IR79 enforces too). Errors carry repair:{...}.

## Standard library (import x;; do not reinvent)
Resolves: importing file, $NOD3_HOME/std, exe-relative, cwd. Plain merges, `as Alias` qualifies.
Fallible return result map; lists unmutated except push/inc_key.
```text
idiom: chars lines words ints_in parse_int_or join_str last pop_list take drop
       index_of unique zip_lists enumerate_list sort_by map_of get_or inc_key
       count_by ok_or col sum_by group_sum group_count rows_to_maps schema_of
       schema_check report_kv report_rows report_table stats_line (+text/list)
sort: sort_num sort_num_desc sort_str is_sorted_num is_sorted_str (list)->list|bool; merge O(nlogn) stable
test: test_suite(str) test_assert(m,str,bool) test_assert_eq(m,str,any,any)
      test_assert_near(m,str,num,num,num) test_summary(m)->int test_exit(m) // exit 0 pass / 1 fail
text: trim starts_with ends_with replace repeat_str pad_left pad_right
list: sum_num average_num min_num max_num(nil empty) contains_value count_value reverse_list
      map_list(list,fn) filter_list(list,fn)
math: clamp sign pow_int gcd lcm
bytes: byte_value byte_char bytes_of string_of_bytes is_byte_list read_bytes_file write_bytes_file
       result_ok result_err type_code // 0nil 1num 2bool 3str 4list 5map 6fn 7record
json: parse_json(str) to_json(any) // strict, dup last-wins, \u+surrogates, depth>64 too_deep, invalid_json
csv: parse_csv(str) to_csv(list)   // RFC4180 subset, cells str, LF join no trailing LF, invalid_csv
datetime: is_leap_year days_in_month days_from_civil civil_from_days weekday_from_days(0Mon)
          epoch_to_civil civil_to_epoch format_iso parse_iso // UTC; invalid_date
regex: regex_search(pat,str) regex_match(pat,str) regex_replace(pat,str,str)
       // . [] [^] \d\D\w\W\s\S greedy *+?{n,m} | (...) (?:...) ^$; no lazy/backref/lookahead;
       // search value {start,end,text,groups}|nil; replace $1..$9 $$; budget -> regex_limit
encoding: base64_encode base64_decode hex_encode hex_decode -> result map // strict padded
hash: sha256 sha1 fnv1a32 (str)->result map // hex hex int[0,2^32); pure ~0.14s/KiB
format: format_num format_grouped pad_num format_percent parse_num // strict, invalid_number
path: path_join path_dirname path_basename path_ext path_stem glob_match // * ? [abc] [a-z] [!abc]
fs: fs_glob(dir,pat)  cli: cli_parse(argv,value_opts,flag_opts) cli_help(prog,value_opts,flag_opts)
    // --name v | --name=v | --flag | -- ends; unknown_option:--x etc
http: http_get(url,timeout) http_post(url,body,timeout) http_serve_once(listener,handler,timeout)
      // http only; redirects<=5 body<=262144; value {status,headers,body}
db: db_open db_create_table db_insert db_select db_update db_delete db_count db_tables
    db_save db_begin db_commit db_rollback // tabular, atomic, NOT SQLite; where_value bound data
sqlite: sqlite_available sqlite_open sqlite_exec sqlite_query sqlite_close // docs/sqlite.md
https: https_get https_post https_get_ca https_post_ca // verify on; downgrade refused; docs/https.md
event: event_loop(timers,watches,max_ms) // [{delay_ms,fn}] [{handle,fn}] -> {fired,ready,elapsed_ms}
graphics: gfx_open gfx_draw gfx_present gfx_close gfx_run // docs/graphics.md
ui: ui_node ui_color ui_label ui_layout_row ui_layout_col ui_layout_grid ui_render
    ui_render_focus ui_hit ui_input_new ui_input_event // UI-as-data+input, docs/graphics.md
audio: audio_tone audio_mix audio_wav audio_save_wav // own PCM16/WAV synth, docs/graphics.md
data: data_query data_col_seq data_col_frame data_col_join_groupby data_col_get
    data_col_close // declarative SQL spec + columnar groupby, docs/data.md
task: run_tasks task_yield task_sleep task_wait task_done channel_send // cooperative, docs/task.md
task_debug: task_debug_new task_debug_step task_debug_run_until task_debug_trace task_debug_replay // step trace
web: web_app web_route web_ws_route web_stream web_serve // keep-alive/chunked/WS, docs/web.md
idee: kit/schema/exact/ui/zone, docs/idee.md
ml: ml_from ml_matmul ml_add ml_sub ml_mul ml_dot ml_transpose ml_zscore ml_mean ml_std ml_get
    ml_linreg ml_kmeans ml_mlp_train ml_mlp_predict ml_close // dense f64, docs/ml.md
```

## Limits
Source <=8MiB/module, imports <=32MiB/256 modules/depth12, tokens <=262144, functions <=1024,
types <=256 fields<=24, params/args <=24, locals <=2048, nesting <=80, str literal <1024B,
recursion <=256, allocation <=64MiB, list/map <=1e6 entries, index <=1e7, generated C <=32MiB.
Native PE64 IR79: functions <=256, params <=24, locals <=64, literal slots <=2048 (<=1023B),
graph <=12, file read <=4MiB; packs (poll/https/sqlite/gfx/arr/native) General-only, native compile error.
WASI: tcp=network_unsupported, run=process_unsupported, lock=lock_unsupported, getpid=1.

## Example (verified)
```nod3
import idiom;
let counts = count_by(words(lower("RED green red blue red")));
print("red", counts["red"], "distinct", len(keys(counts)));
```
Output: `red 3 distinct 3`
