# L1 cli/fs/path/format/datetime (append after L0; full: LLM_SPEC.md)
cli: cli_parse cli_help cli_help_desc cli_spec(argv,spec) cli_usage(prog,spec)
 cli_main(argv,prog,cmds,labels) env_or(k,fb) arg_at(i,fb) run_out(cmd,t) run_retry(cmd,t,n,cb)
 exit_code(n) claim_lock(p,prefix)
 spec=[[name,"str|int|num|flag",default,desc(,min)]] parse+typed+defaults+help;
 nil default=required missing_option:--x bad/under-min invalid_value:--x malformed
 invalid_spec; value=flat opts+positional(reserved). cli_parse --n v|--n=v|--flag|--
 unknown_option:--x -h positional repeats last. cli_main cmds=[[name,spec|fn,fn(opts)->int]]
 no-args/help/-h usage+0 cmd -h usage+0 unknown/parse "<error>:.."+2 labels nil
 English|{usage,help,error,unknown,options}. run_out{ok,exit,out=trimmed,error}
 spawn-fail exit1; run_retry cb(i,r)->bool stop returns last exit; exit_code<0=1>255=255;
 env_or/arg_at fb unset/empty/missing; claim_lock prints "<prefix> <error>" false held;
 caps run=process env_or=env lock=file_write
fs: fs_glob fs_walk fs_mkdir_p fs_files(dir,pat,recursive,min_size) fs_snapshot
 walk/snapshot recursive rel; files[{name,size,mtime}] by name glob=basename dirs out
 stat-fail skipped; snapshot name->mtime; fs_mkdir_p idempotent
path: path_join path_dirname path_basename path_ext path_stem glob_match // * ? [abc][a-z][!abc]
format: format_num format_grouped format_grouped_dec(x,d,gsep,dsep) pad_num format_percent parse_num
datetime: is_leap_year days_in_month days_from_civil civil_from_days weekday_from_days(0Mon)
 epoch_to_civil civil_to_epoch format_iso parse_iso // UTC; format_iso/epoch_to_civil num(floor)
