# L1 agent/sandbox/native/graph (append after L0; full: LLM_SPEC.md)
Root after imports optional `capabilities file_read "data",file_write "out",env,process,stdin;`
Cats file_read/write env process stdin network native graphics.
Undeclared reachable=compile error(dead imports don't force;try_* abbreviated):read/list/stat/
cwd/exists=file_read write/mkdir/remove/rename/lock/try_write_bytes=file_write
env/try_set_env=env run/getpid=process read_stdin=stdin tcp/poll/https=network
native fn=native gfx=graphics(+file_write save) sqlite_open=both;
args/time/sleep/exit/arr none;`capabilities;`=none.
**None=legacy full EXCEPT native/graphics.**Roots<=8/cat relative
`[A-Za-z0-9_./-]` no trailing slash/dot parts("." OK);path relative no `..`
under root else try_*=capability_denied,exists=false,fatal=error.
`"./data"` anchors root source dir(compile time),`"data"` cwd;PE64 anchored=
compile error never cwd.Lexical;anchored+agent resolve symlinks(POSIX).
Native `native fn f(x:num)->num from "m" symbol "hypot";`typed base-name lib.
Agent `intent agent,time_ms N,ops N,memory_kb N,output_bytes N,seed N,host "h";`
+capabilities REQUIRED(default deny;native/graphics/process/rootless refused;
network needs host;path/host/symlink-escape enforced;budgets hard;seed=virtual clock).
Graph `graph "g.n3" as g; g(nums...)`->map+proofs_ok.
