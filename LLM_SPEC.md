# NOD3 full L2(core L0:LLM_SPEC_CORE.md;domain L1:docs/spec/)
Checked->C11 subset.`tools/nod3.py check p.n3`/`run p.n3 args...`
Errors `file:line:col:msg near 'tok'`,`did you mean`,some `repair:{...}`;
near-miss map-key known map=compile error(probe has()).Exit2 runtime,trace
`at fn()(file:line)` max12+total(PE64 names only).
## Shape/types/statements
Top import/graph/type/fn,optional capabilities/intent,`native fn`(root),OR
script statements(root,synthetic main,not with `fn main`),OR one
`fn main()`(0 params,fall-off=nil=exit0,return int/num/nil/any 0..255).
No globals/classes/exceptions/async/generics/default/vararg.
`#`/`//` comments,`;`+braces required.Idents `[A-Za-z_][A-Za-z0-9_]*`<=63;
reserved fn let var if else while return true false nil and or not break
continue for type capabilities native intent port prove seek clock in app
void;builtins shadowable by locals/params/for only(local-first;
top fn/type/graph/import/native reserved).`import idiom;`=std/idiom.n3 or relative `.n3`(no `../`/absolute) top-only,
nested/forward OK deduped;plain merges transitive names(helpers pollute),
`as Util`->Util.fn,plain+alias duplicates fns(import once).`import "pkg:name";` offline hash-verified.
`graph "g.n3" as g; g(nums...)`->map+proofs_ok.`type Player{name:str;hp:num;}`
ctor positional all fields,`r.f` checked,nominal,type(r)=name.
Types any num int bool str list map nil fn+records;annotate OMIT except
record fields/int hot loops(native+bound-checked)/native fn; never
`let mid:int=(lo+hi)/2`(/ float floor first); known mismatch=compile error
rest runtime.num finite double int whole |x|<=2^53-1 type(3)="num"
non-finite=error conditions bool only.str immutable bytes(UTF-8 passes
len/slice BYTES O(1) lower ASCII) `"` only escapes `\n\r\t\\\"` no raw newline
literal<1024B; f"a {e} b"=str(e)({{ }} literal no format, `"${x}"` literal).
list heterogeneous ref;map str-key ref insertion keys() hash-indexed
missing=nil.`==` scalar value,collections/fn identity,cross-kind unequal;
cmp num|str(bytes).Lambda let=value var/param=reference capture;fn name=
fn value; wrong arity=runtime error.
```text
let x=e;var x:int=e;// let immutable binding(contents mutable),params mutable
x=e; x+=e; a[i]=v; m[k]=v; // var/param; -=*=/%= r.f+=e a[k]+=e a[i][j]=v a[i].f=v
if b{}else if(b){}else{} while b{break;continue;} // () optional; for x in xs{} list only, chars(s)=bytes
for i,x in xs{} for k,v in m{} // index+elem/key+value(keys snapshot), continue advances
let a=[1,2];let m={"k":1};return e;return;// []/{} empty,bare=nil,{} scope shadow OK
```
Sugar=core(General/PE64;agent tick=desugared).Absent do/switch/
ternary/++/--/'str'/null/sort builtin(std/sort)/eprint(print=stdout).Prec
or/|| and/&&(short-circuit)==/!= cmp +- */% unary postfix L-to-R.`+` num|str
`/` float /0 error `%` int fmod.Index 0-based no negative OOB error map=get.
Lit 3 3.5 .5 1e3 0x10.
## Builtins(complete;arity compile-checked)
```text
print(...) str() type() assert(b[,msg]) // space+NL %.15g list/map "<list:n>" not fn values
list(...) map() push() get() set() // push(xs,v) get/set(xs|m,k[,v])
len() has(m,k) keys(m) range(a,b) // [a,b) b>=a<=100000 type(len)="num"
split(s,sep) join(xs,sep) lower() contains() slice(s,a,b) // split keeps empties, join str only, slice bytes[a,b)
sqrt() abs() floor() ceil() sin() cos() tan() asin() acos() atan() sinh() cosh() tanh() log() log10() exp() // (num)->num
atan2(y,x) pow(x,y) // domain error never inf/nan atan2(0,0)=0 pow(0,0)=1
args() env(k)->str|nil file_exists() read_text() write_text() append_text()
read_stdin() gc() memory_used() // cwd-rel read<=4MiB NUL rejected stdin 1MiB
```
Fallible=result `{"ok","value","error"}`,no throw,empty path=invalid_path.
`let x=e?;x=e?;return e?;e?;` unwrap or return error unaltered(fn returns
result/any;non-result=runtime error;? elsewhere=compile error);or ok_then etc.
```text
try_read_text(p) try_write_text(p,s) try_write_text_atomic(p,s) try_parse_int(s) // not_found|too_large|binary_unsupported; atomic; strict invalid_integer
try_claim_file_lock(p,wait) // 1/process 0..5000 lock_busy|lock_already_held no release
try_list_dir(p) try_mkdir(p) try_remove_dir(p) try_remove_file(p) try_rename(a,b) try_stat(p)
 // names no ./..<=10000; remove_dir empty only; rename no overwrite; stat{size,is_dir,mtime=epoch s}
try_set_env(k,v) try_cwd() // empty v deletes invalid_env
try_run(argv,t_ms) // no shell stdout<=32KiB{exit,stdout} stderr inherited; '"' ok POSIX invalid_argv Win/PE64
now_epoch() monotonic() sleep_ms(n) getpid() exit(n) // float sec sleep 0..3600000 exit 0..255
try_tcp_connect(host,port,t) try_tcp_send(h,s,t) try_tcp_recv(h,n,t) try_tcp_close(h)
try_tcp_listen(host,port) try_tcp_accept(h,t) try_tcp_send_bytes(h,list,t) try_tcp_recv_bytes(h,n,t)
 // t=timeout_ms; *_bytes 0..255 NUL General-only; 64 slots forged/closed=invalid_handle <=32768B; listen0=ephemeral{handle,port}; no IPv6
try_read_bytes(p) try_write_bytes(p,list) // 0..255 NUL <=1e6 validates first
try_poll(list,t) try_https_request(method,host,port,path,body,t,ca) // General-only; ca""=system else file_read root; verify always
try_sqlite_available() try_sqlite_open(p) try_sqlite_exec(h,sql,params) try_sqlite_query(h,sql,params)
try_sqlite_close(h) // bound params; ATTACH/VACUUM INTO/load_extension=sqlite_not_authorized
try_gfx_open(w,h,title,mode) try_gfx_draw(h,list) try_gfx_present(h) try_gfx_save(h,p,fmt)
try_gfx_close(h) try_gfx_clipboard(h,op,text) // mode headless|window|auto batch validated whole; clipboard get|set OS, headless=clipboard_unavailable
try_arr_create(r,c,fill) try_arr_op(op,h,arg,num) try_arr_stats(op,h) try_arr_shape(h)
try_arr_get(h) try_arr_close(h) // dense f64 no capability
try_thread_spawn(f,arg) try_thread_join(id,t) try_thread_cancel(id) // real OS threads,cap thread,both backends
try_thread_channel(cap) try_thread_send(ch,v,t) try_thread_recv(ch,t) try_thread_close(ch)
 // t=-1 wait forever;env/arg/result/channel values deep-copied(no shared heap,fn/record/cycle=error)
 // worker error=join worker_error:..;cancel cooperative;GC paused while workers alive;docs/thread.md
```
## Capabilities(sandbox)
Root after imports optional `capabilities file_read "data",file_write "out",env,process,stdin;`
Cats file_read/write env process stdin network native graphics thread.
Undeclared reachable=compile error(dead imports don't force):read/list/stat/
cwd/exists=file_read write/mkdir/remove/rename/lock/write_bytes=file_write
env/set_env=env run/getpid=process read_stdin=stdin tcp/poll/https=network
native fn=native gfx=graphics(+file_write save) sqlite_open=both
thread_*=thread;args/time/sleep/exit/arr none;`capabilities;`=none.
**None=legacy full EXCEPT native/graphics/thread.**Roots<=8/cat relative
`[A-Za-z0-9_./-]` no trailing slash/dot parts("." OK);path relative no `..`
under root else try_*=capability_denied,exists=false,fatal=error.
`"./data"` anchors root source dir(compile time),`"data"` cwd;PE64 anchored=
compile error never cwd.Lexical;anchored+agent resolve symlinks(POSIX).
Native `native fn f(x:num)->num from "m" symbol "hypot";`typed base-name lib.
Types num/int/bool/str/nil-ret + handle(void*,0=NULL)/bytes(list->const uchar*,
input-only,len separate)/out handle(void**,not passed,returns in result)/i32/f32;
bytes-ret=compile error;known libc/libm sig checked;verify custom:tools/nod3ffi.py.
Agent `intent agent,time_ms N,ops N,
memory_kb N,output_bytes N,seed N,host "h";`+capabilities REQUIRED(default
deny;native/graphics/process/thread/rootless refused;network needs host;path/
host/symlink-escape enforced;budgets hard;seed=virtual clock).
## Standard library(import x;;do not reinvent)
Resolve file>$NOD3_HOME/std>exe>cwd.Fallible=result;unmutated except push/inc/add_key.
```text
idiom: chars lines words ints_in join_str parse_int_or parse_num_or char_at last pop_list
 take/drop index_of copy_list unique pairs_sort_by_key zip_lists enumerate_list sort_by
 sort_desc_by sort_with cmp_num cmp_str extend_list find_by/index_by // sort_*/find/index/group/count_where/max/min_by,map/filter_list=(xs,fn)
 sorted_keys sum_field max_by/min_by map_of get_or inc_key add_key
 merge_maps count_by group_by count_where diff_keys ok_or ok_map ok_then
 err_prefix first_err all_ok col sum_by group_sum group_count rows_to_maps schema_of
 schema_check report_kv report_rows report_table stats_line (+text/list no cap;
 sort_by/desc stable key once/elem flat decoration (num radix/str merge) pre-sort asc=desc tie; unique O(nlogn);
 diff_keys=sorted differing/missing)
sort: sort_num sort_num_desc sort_str is_sorted_num is_sorted_str // merge stable O(nlogn)
test: test_suite test_assert test_assert_eq test_assert_near test_summary test_exit // 0/1
text: trim starts_with ends_with replace repeat_str pad_left pad_right upper // ASCII
list: sum_num average_num min_num max_num(nil empty) contains_value count_value reverse_list map_list filter_list
math: clamp sign pow_int gcd lcm
bytes: byte_value byte_char bytes_of string_of_bytes is_byte_list read_bytes_file write_bytes_file
 result_ok result_err type_code // 0nil1num2bool3str4list5map6fn7record
json: parse_json to_json read_json_file(p) write_json_atomic(p,v) // strict dup last-wins \u+surrogates
 depth>64 too_deep invalid_json/unsupported_byte; native parse both backends; file caps, atomic+NL
csv: parse_csv csv_cursor csv_next csv_failed to_csv // RFC4180 subset str cells, LF join no trailing LF, invalid_csv; native row parser both backends, cursor streams one row at a time (prefer for large input), parse_csv collects the whole table
datetime: is_leap_year days_in_month days_from_civil civil_from_days weekday_from_days(0Mon)
 epoch_to_civil civil_to_epoch format_iso parse_iso // UTC; format_iso/epoch_to_civil num(floor)
regex: regex_search regex_match regex_replace // .[][^]\d\D\w\W\s\S greedy *+?{n,m}|()(?:)^$ no lazy/backref/lookahead; search{start,end,text,groups}|nil $1..$9 $$ regex_limit
encoding: base64_encode base64_decode hex_encode hex_decode // result strict padded
hash: sha256 sha1 fnv1a32 // str->result hex/int[0,2^32) native both backends, unsupported_byte
format: format_num format_grouped format_grouped_dec(x,d,gsep,dsep) pad_num format_percent parse_num
path: path_join path_dirname path_basename path_ext path_stem glob_match // * ? [abc][a-z][!abc]
fs: fs_glob fs_walk fs_mkdir_p fs_files(dir,pat,recursive,min_size) fs_snapshot
 // walk/snapshot recursive rel; files[{name,size,mtime}] by name glob=basename dirs out
 // stat-fail skipped; snapshot name->mtime; mkdir_p idempotent
cli: cli_parse cli_help cli_help_desc cli_spec(argv,spec) cli_usage(prog,spec)
 cli_main(argv,prog,cmds,labels) env_or(k,fb) arg_at(i,fb) run_out(cmd,t) run_retry(cmd,t,n,cb)
 exit_code(n) claim_lock(p,prefix)
 // spec=[[name,"str|int|num|flag",default,desc(,min)]] parse+typed+defaults+help;
 // nil default=required missing_option:--x bad/under-min invalid_value:--x malformed
 // invalid_spec; value=flat opts+positional(reserved). cli_parse --n v|--n=v|--flag|--
 // unknown_option:--x -h positional repeats last. cli_main cmds=[[name,spec|fn,fn(opts)->int]]
 // no-args/help/-h usage+0 cmd -h usage+0 unknown/parse "<error>:.."+2 labels nil
 // English|{usage,help,error,unknown,options}. run_out{ok,exit,out=trimmed,error}
 // spawn-fail exit1; run_retry cb(i,r)->bool stop returns last exit; exit_code<0=1>255=255;
 // env_or/arg_at fb unset/empty/missing; claim_lock prints "<prefix> <error>" false held;
 // caps run=process env_or=env lock=file_write
http: http_get http_post http_serve_once // http redirects<=5 body<=262144 {status,headers,body}
db: db_open db_create_table db_insert db_select db_update db_delete db_count db_tables db_save
 db_begin db_commit db_rollback // tabular atomic NOT SQLite, where_value bound
sqlite: sqlite_available sqlite_open sqlite_exec sqlite_query sqlite_close sqlite_begin/commit/rollback sqlite_version
https: https_get https_post https_get_ca https_post_ca https_request // verify on downgrade refused 
event: event_loop(timers,watches,max_ms) // [{delay_ms,fn}][{handle,fn}]->{fired,ready,elapsed_ms}
graphics: gfx_open gfx_draw gfx_present gfx_close gfx_run
ui: ui_node ui_color ui_label ui_layout_row ui_layout_col ui_layout_grid ui_render ui_render_focus
 ui_hit ui_input_new ui_input_event // UI-as-data+input
audio: audio_tone audio_mix audio_wav audio_save_wav // PCM16/WAV synth
data: data_query(db,spec) data_col_ok data_col_seq data_col_frame data_col_join_groupby data_col_get data_col_close data_col_from_list data_dict_encode/decode data_groupby_agg data_agg_rows
 data_join_lookup // order_by/group_by LISTS order_desc bool unknown/wrong=invalid_spec 
thread: thread_spawn thread_join thread_join_wait thread_cancel thread_channel thread_send
 thread_recv thread_close thread_map(f,xs,workers) // real threads,cap thread,docs/thread.md
task: run_tasks task_new task_run_slice task_yield task_sleep task_wait task_done task_cancel
 channel_send channel_recv_now run_watch(cycles,interval_ms,fn(cycle)->bool) // realtime
 // work+heartbeat false stops value{tick,cycles}
task_debug: task_debug_new task_debug_step task_debug_run_until task_debug_trace task_debug_replay
web: web_app web_route web_static web_secret web_max_body web_text/html/json/error web_redirect
 web_template web_escape_html web_header(req,name) web_bearer web_ws_route web_stream
 web_serve web_serve_tasks // bool false=invalid/duplicate check it; headers lowercased;
 // serve=network+file_read value{served,errors=#status>=400,port} handler crash kills 
idee: kit/exact/ui/zone
schema: schema_validate schema_to_json schema_from_json // rule type|{type,required,default,min,max,values}
 // ->{ok,value,error,errors:["f:problem"],repairs:[{field,problem,repair}]}
ml: ml_from ml_zeros ml_ones ml_rand ml_softmax_rows ml_normalize_rows ml_matmul ml_add ml_sub ml_mul ml_dot ml_transpose ml_zscore ml_mean ml_std ml_get
 ml_linreg ml_kmeans ml_mlp_train ml_mlp_predict ml_close // dense f64
numeric: num_* 102 fn broadcasting/slicing/reductions/linalg/stats/special,docs/numeric.md
plan: plan_* fused elementwise plan-as-data+views,docs/plan.md
```
Pack docs:docs/{web,data,task,thread,sqlite,https,graphics,ml,numeric,plan,idee,native,agent}.md
## Limits
Source<=8MiB/mod imports<=32MiB/256mod/depth12 tokens<=262144 fns<=1024
types<=256 fields<=24 params/args<=24 locals<=2048 nesting<=80 literal<1024B
recursion<=256 alloc<=64MiB list/map<=1e6 index<=1e7 genC<=32MiB.PE64 IR79
fns<=1024 tree-shaken params<=24 locals<=64 literal slots<=2048(<=1023B)
graph<=12 read<=4MiB;poll/https/gfx/native General-only;sqlite/arr/thread both!
(native compile error).WASI tcp=network_unsupported run=process_unsupported
lock=lock_unsupported getpid=1.
