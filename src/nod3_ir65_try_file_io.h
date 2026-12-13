/* N3TIR65 — fallible WinAPI file operations for native tagged PE64.
 * General contract: {"ok":bool,"value":any,"error":str|nil}.
 * try_read_text(path), try_write_text(path,data) never terminate the process
 * for expected open/read/write/close, path, length or binary-file failures.
 *
 * Limits: native read <=4MiB (M13), ANSI CreateFileA filenames <=259 bytes.
 * Other NOD3 resource exhaustion (including failure to allocate the result
 * map) and invalid dynamic argument types still fail closed with exit 2.
 *
 * Existing KERNEL32 imports reused, plus GetLastError only for executables
 * actually invoking a fallible file builtin. Old tagged binaries remain
 * byte-identical. No C runtime imported into generated EXE.
 */
#ifndef NOD3_IR65_TRY_FILE_IO_H
#define NOD3_IR65_TRY_FILE_IO_H
enum {N65_OK=0,N65_VALUE,N65_ERROR,N65_NOT_FOUND,N65_OPEN_FAILED,
 N65_TOO_LARGE,N65_MEMORY_BUDGET,N65_READ_FAILED,N65_BINARY_UNSUPPORTED,
 N65_WRITE_FAILED,N65_INVALID_INTEGER,N65_OUT_OF_RANGE,
 N65_INVALID_PATH,N65_INVALID_TIMEOUT,N65_LOCK_ALREADY_HELD,N65_LOCK_BUSY,
 N65_LOCK_OPEN_FAILED,N65_TEMP_OPEN_FAILED,N65_REPLACE_FAILED,
 /* M9 system errors and result keys. */
 N65_CAPABILITY_DENIED,N65_NOT_A_DIRECTORY,N65_MKDIR_FAILED,N65_EXISTS,
 N65_NOT_EMPTY,N65_REMOVE_FAILED,N65_IS_DIRECTORY,N65_RENAME_FAILED,
 N65_STAT_FAILED,N65_SIZE,N65_IS_DIR,N65_MTIME,N65_INVALID_ENV,
 N65_SET_ENV_FAILED,N65_CWD_FAILED,N65_INVALID_ARGV,N65_SPAWN_FAILED,
 N65_TIMEOUT,N65_OUTPUT_TOO_LARGE,N65_EXIT_KEY,N65_STDOUT_KEY,
 N65_BINARY_UNSUPPORTED2,
 /* M10 network errors (indices 41..51). */
 N65_INVALID_HOST,N65_INVALID_PORT,N65_DNS_FAILED,N65_CONNECT_FAILED,
 N65_INVALID_HANDLE,N65_CLOSED,N65_SEND_FAILED,N65_RECV_FAILED,
 N65_TOO_MANY_CONNECTIONS,N65_NETWORK_FAILED,N65_INVALID_SIZE,
 /* M13 binary I/O + TCP server errors and listen value keys (52..58). */
 N65_INVALID_BYTE,N65_BIND_FAILED,N65_ADDRESS_IN_USE,N65_LISTEN_FAILED,
 N65_ACCEPT_FAILED,N65_HANDLE_KEY,N65_PORT_KEY,
 /* Every try tier emits capability_denied (index 19) for a nil
  * capability-checked path, so all budgets cover it (CI #18 fix). */
 N65_BASE_LITERAL_COUNT=20,N65_STRICT_LITERAL_COUNT=20,
 N65_B4_LITERAL_COUNT=20,N65_LITERAL_COUNT=41,
 N65_BYTES_LITERAL_COUNT=53, /* through invalid_byte */
 N65_NET_LITERAL_COUNT=59,
 /* Cinque-b native JSON parse errors (indices 59..61). */
 N65_INVALID_JSON=59,N65_TOO_DEEP,N65_UNSUPPORTED_BYTE,
 /* Debolezze leva 2 native JSON write error (index 62). */
 N65_UNSUPPORTED_VALUE,
 N65_JSON_LITERAL_COUNT=63};
static const char*const n65_text[N65_JSON_LITERAL_COUNT]={
 "ok","value","error","not_found","open_failed","too_large",
 "memory_budget","read_failed","binary_unsupported","write_failed",
 "invalid_integer","out_of_range","invalid_path","invalid_timeout",
 "lock_already_held","lock_busy","lock_open_failed","temp_open_failed",
 "replace_failed",
 "capability_denied","not_a_directory","mkdir_failed","exists",
 "not_empty","remove_failed","is_directory","rename_failed",
 "stat_failed","size","is_dir","mtime","invalid_env","set_env_failed",
 "cwd_failed","invalid_argv","spawn_failed","timeout",
 "output_too_large","exit","stdout","binary_unsupported",
 "invalid_host","invalid_port","dns_failed","connect_failed",
 "invalid_handle","closed","send_failed","recv_failed",
 "too_many_connections","network_failed","invalid_size",
 "invalid_byte","bind_failed","address_in_use","listen_failed",
 "accept_failed","handle","port",
 "invalid_json","too_deep","unsupported_byte","unsupported_value"
};
static int n65_uses_file_try(const N3IR31Module*m){
 for(int f=0;f<m->count;f++)
  for(int i=0;i<m->functions[f].count;i++){
   const N3IR31Op op=m->functions[f].ops[i];
   if(op.op==I38_BUILTIN&&
      (op.arg==N3B_TRY_READ_TEXT||op.arg==N3B_TRY_WRITE_TEXT||
       op.arg==N3B_TRY_READ_BYTES||op.arg==N3B_TRY_WRITE_BYTES))return 1;
   if(op.op==I38_BUILTIN&&op.arg>=N3B_TRY_LIST_DIR&&
      op.arg<=N3B_TRY_CWD)return 1;
   if(op.op==I38_BUILTIN&&op.arg==N3B_TRY_RUN)return 1;
  }
 return 0;
}
static int n65_uses_m9_try(const N3IR31Module*m){
 for(int f=0;f<m->count;f++)for(int i=0;i<m->functions[f].count;i++){
  const N3IR31Op op=m->functions[f].ops[i];
  if(op.op==I38_BUILTIN&&op.arg>=N3B_TRY_LIST_DIR&&op.arg<=N3B_TRY_RUN&&
     op.arg!=N3B_NOW_EPOCH&&op.arg!=N3B_MONOTONIC&&
     op.arg!=N3B_SLEEP_MS&&op.arg!=N3B_GETPID)return 1;
  /* capability-denied results also need the M9 literal table */
  if(op.op==I38_BUILTIN&&op.arg==N3B_CAP_CHECK)return 1;
 }
 return 0;
}
static int n65_uses_network(const N3IR31Module*m){
 for(int f=0;f<m->count;f++)for(int i=0;i<m->functions[f].count;i++){
  const N3IR31Op op=m->functions[f].ops[i];
  if(op.op==I38_BUILTIN&&((op.arg>=N3B_TRY_TCP_CONNECT&&
     op.arg<=N3B_TRY_TCP_CLOSE)||op.arg==N3B_TRY_TCP_LISTEN||
     op.arg==N3B_TRY_TCP_ACCEPT))return 1;
 }
 return 0;
}
static int n65_uses_bytes(const N3IR31Module*m){
 for(int f=0;f<m->count;f++)for(int i=0;i<m->functions[f].count;i++){
  const N3IR31Op op=m->functions[f].ops[i];
  if(op.op==I38_BUILTIN&&(op.arg==N3B_TRY_READ_BYTES||
     op.arg==N3B_TRY_WRITE_BYTES))return 1;
 }
 return 0;
}
static int n65_uses_b4(const N3IR31Module*m){
 for(int f=0;f<m->count;f++)for(int i=0;i<m->functions[f].count;i++){
  const N3IR31Op op=m->functions[f].ops[i];
  if(op.op==I38_BUILTIN&&(op.arg==N3B_TRY_WRITE_TEXT_ATOMIC||
                          op.arg==N3B_TRY_CLAIM_FILE_LOCK))return 1;
 }
 return 0;
}
static int n65_uses_json(const N3IR31Module*m){
 for(int f=0;f<m->count;f++)for(int i=0;i<m->functions[f].count;i++){
  const N3IR31Op op=m->functions[f].ops[i];
  if(op.op==I38_BUILTIN&&(op.arg==N3B_JSON_PARSE||
     op.arg==N3B_JSON_WRITE))return 1;
 }
 return 0;
}
static int n65_uses_hash(const N3IR31Module*m){
 for(int f=0;f<m->count;f++)for(int i=0;i<m->functions[f].count;i++){
  const N3IR31Op op=m->functions[f].ops[i];
  if(op.op==I38_BUILTIN&&op.arg==N3B_HASH)return 1;
 }
 return 0;
}
static int n65_uses_try(const N3IR31Module*m){
 if(n65_uses_network(m))return 1;
 if(n65_uses_m9_try(m))return 1;
 if(n65_uses_b4(m))return 1;
 if(n65_uses_file_try(m))return 1;
 for(int f=0;f<m->count;f++)for(int i=0;i<m->functions[f].count;i++){
  const N3IR31Op op=m->functions[f].ops[i];
  if(op.op==I38_BUILTIN&&(op.arg==N3B_TRY_PARSE_INT||
     op.arg==N3B_JSON_PARSE||op.arg==N3B_JSON_WRITE||
     op.arg==N3B_HASH))return 1;
 }
 return 0;
}
static int n65_literal_budget(const N3IR31Module*m){
 if(!n65_uses_try(m))return 0;
 int budget=n64_checked_path_mode()?N65_STRICT_LITERAL_COUNT:
            N65_BASE_LITERAL_COUNT;
 if(n65_uses_b4(m)&&budget<N65_B4_LITERAL_COUNT)
  budget=N65_B4_LITERAL_COUNT;
 if(n65_uses_m9_try(m)&&budget<N65_LITERAL_COUNT)
  budget=N65_LITERAL_COUNT;
 if(n65_uses_bytes(m)&&budget<N65_BYTES_LITERAL_COUNT)
  budget=N65_BYTES_LITERAL_COUNT;
 if(n65_uses_network(m)&&budget<N65_NET_LITERAL_COUNT)
  budget=N65_NET_LITERAL_COUNT;
 /* Hash errors are unsupported_byte (61) / invalid_byte (52):
  * the JSON literal table covers both. */
 if(n65_uses_json(m)||n65_uses_hash(m))budget=N65_JSON_LITERAL_COUNT;
 return budget;
}
static int n65_static_id(const N3IR31Module*m,int which){
 return n43_static_id(m,N43_PRIVATE_LITERALS+2*m->record_count+which);
}
static void n65_register_literals(Compiler*c,const N3IR31Module*m){
 if(!n65_uses_try(m))return;
 const int count=n65_literal_budget(m);
 c->text_literals+=count;
 for(int k=0;k<count;k++){
  const char*name=n65_text[k];
  const size_t n=strlen(name);
  const int slot=n65_static_id(m,k);
  c->text_literal[slot].len=(uint32_t)n;
  memcpy(c->text_literal[slot].bytes,name,n);
 }
 c->file_try_enabled=n65_uses_file_try(m);
}
static void n65_push_literal(Compiler*c,const N3IR31Module*m,int which){
 n43_string_literal_ptr(c,n65_static_id(m,which));
 emit8(c,0x50);
}
static void n65_jump(Compiler*c,size_t*at){
 emit8(c,0xE9);*at=c->n;u32(c,0);
}
static void n65_error_payload(Compiler*c,const N3IR31Module*m,int kind){
 n65_push_literal(c,m,kind);
}
static void n65_emit_map_result(Compiler*c,const N3IR31Module*m,int ok){
 /* Stack on entry: [payload] (a boxed value or error string).
  * n46_map_set consumes [map,key,value] and pushes boxed map.
  * Retain payload beneath the result as a GC root throughout allocations.
  */
 n46_new_map(c);                     /* [payload,map] */
 n65_push_literal(c,m,N65_OK);       /* [payload,map,key] */
 n43_push_u64(c,N43_BOOL+(ok?1u:0u));
 n46_map_set(c);                     /* [payload,map] */
 n65_push_literal(c,m,N65_VALUE);
 if(ok){
  const unsigned char get[]={0x48,0x8B,0x44,0x24,0x10}; /* mov rax,[rsp+16] */
  seq(c,get,sizeof(get));emit8(c,0x50);
 }else n43_push_u64(c,N43_NIL);
 n46_map_set(c);
 n65_push_literal(c,m,N65_ERROR);
 if(!ok){
  const unsigned char get[]={0x48,0x8B,0x44,0x24,0x10};
  seq(c,get,sizeof(get));emit8(c,0x50);
 }else n43_push_u64(c,N43_NIL);
 n46_map_set(c);
 const unsigned char compact[]={0x58,0x48,0x83,0xC4,0x08,0x50};
 seq(c,compact,sizeof(compact));    /* drop payload, retain map */
}
static void n65_try_path_mode(Compiler*c,size_t bad[4],int ascii_only){
 /* ascii_only: M9 system/env surface stays WinAPI-A even though
  * file paths are WinAPI-W in IR79 (Fronte C audit): a non-ASCII
  * system path/env name is the defined invalid_path/invalid_env,
  * never a mojibake alias created through an A API. */
 /* RAX is raw length-prefixed path, not necessarily NUL-terminated.
  * Explicitly check only valid [0..len) input bytes, keeping RAX
  * intact for n64_path_copy after entering the isolated Win64 frame.
  */
 const unsigned char len[]={0x48,0x8B,0x08,0x48,0x85,0xC9};
 seq(c,len,sizeof(len));
 bad[0]=jcc(c,0x84); /* empty */
 const unsigned char max[]={0x48,0x81,0xF9};
 seq(c,max,sizeof(max));u32(c,259);
 bad[1]=jcc(c,0x87);
 const unsigned char src[]={0x48,0x8D,0x50,0x08};
 seq(c,src,sizeof(src));
 const size_t scan=c->n;
 const unsigned char check[]={0x80,0x3A,0x00};
 seq(c,check,sizeof(check));
 bad[2]=jcc(c,0x84);
 if(n64_strict_path_mode()||(ascii_only&&n64_unicode_path_mode())){
  /* JAE (unsigned): reject bytes >=0x80 before an ANSI API.
   * The fourth failure arm resolves to the fallible invalid_path map.
   */
  const unsigned char ascii[]={0x80,0x3A,0x80};
  seq(c,ascii,sizeof(ascii));
  bad[3]=jcc(c,0x83);
 }else bad[3]=0;
 const unsigned char advance[]={
  0x48,0xFF,0xC2,0x48,0xFF,0xC9
 };seq(c,advance,sizeof(advance));
 const size_t again=jcc(c,0x85);rel(c,again,scan);
 if(n64_unicode_path_mode()&&!ascii_only){
  n64_unicode_preflight(c);
  bad[3]=jcc(c,0x87);
 }
}
static void n65_try_path(Compiler*c,size_t bad[4]){
 n65_try_path_mode(c,bad,0);
}
static void n65_emit_close_unchecked(Compiler*c){
 const unsigned char h[]={0x48,0x89,0xD9};
 seq(c,h,sizeof(h));n3ir34_call(c,F34_CLOSE);
}
static void n65_emit_end_fail(Compiler*c,const N3IR31Module*m,int err,size_t*jump){
 /* Called with original R13 saved on machine stack, no Win64 frame. */
 emit8(c,0x41);emit8(c,0x5D);
 n65_error_payload(c,m,err);
 n65_jump(c,jump);
}
/* Capability-denied nil path (M9 __cap_check): cmp rax,NIL, je site.
 * try_* builtins turn it into capability_denied, matching General. */
static size_t n65_nil_path_jump(Compiler*c){
 emit8(c,0x49);emit8(c,0xBA);u64(c,N43_NIL); /* mov r10,NIL */
 const unsigned char cmp[]={0x4C,0x39,0xD0};seq(c,cmp,sizeof(cmp));
 return jcc(c,0x84);
}
static void n65_emit_try_write(Compiler*c,const N3IR31Module*m){
 emit8(c,0x58);                       /* pop data (tagged for now) */
 const unsigned char data[]={0x49,0x89,0xC4};
 seq(c,data,sizeof(data));            /* R12=tagged data */
 emit8(c,0x58);                       /* pop path */
 size_t denied=n65_nil_path_jump(c);
 n43_untag_string(c);
 const unsigned char rawpath[]={0x49,0x89,0xC5};
 seq(c,rawpath,sizeof(rawpath));      /* R13=raw path (saved below) */
 const unsigned char data2[]={0x4C,0x89,0xE0};
 seq(c,data2,sizeof(data2));          /* rax=tagged data */
 n43_untag_string(c);
 const unsigned char data3[]={0x49,0x89,0xC4,0x4C,0x89,0xE8};
 seq(c,data3,sizeof(data3));          /* R12=raw data, rax=raw path */
 emit8(c,0x41);emit8(c,0x55);         /* push r13 */
 size_t path_bad[4],open_bad=0,io_bad=0,short_write=0,close_bad=0;
 n65_try_path(c,path_bad);
 n35_io_frame_enter(c);n64_path_copy(c);
 n64_open_path(c,0x40000000u,1u,2u);
 const unsigned char invalid[]={0x48,0x83,0xF8,0xFF};
 seq(c,invalid,sizeof(invalid));
 open_bad=jcc(c,0x84);
 const unsigned char store[]={0x48,0x89,0xC3};
 seq(c,store,sizeof(store));          /* RBX=handle */
 const unsigned char args[]={
  0x48,0x89,0xD9,0x49,0x8D,0x54,0x24,0x08,
  0x45,0x8B,0x04,0x24
 };seq(c,args,sizeof(args));
 n35_r9_ptr(c,F34_COUNT);n35_arg5_null(c);
 n3ir34_call(c,F_WRITE);
 const unsigned char test[]={0x85,0xC0};
 seq(c,test,sizeof(test));io_bad=jcc(c,0x84);
 n3ir34_mov_eax_from_count(c);
 const unsigned char cmp[]={0x41,0x3B,0x04,0x24};
 seq(c,cmp,sizeof(cmp));short_write=jcc(c,0x85);
 n65_emit_close_unchecked(c);
 seq(c,test,sizeof(test));close_bad=jcc(c,0x84);
 n35_io_frame_leave(c);
 const unsigned char len[]={
  0x49,0x8B,0x04,0x24,
  0xF2,0x48,0x0F,0x2A,0xC0,
  0x66,0x48,0x0F,0x7E,0xC0
 };seq(c,len,sizeof(len));
 emit8(c,0x41);emit8(c,0x5D);        /* restore R13 */
 emit8(c,0x50);                      /* success numeric payload */
 size_t success_jump=0;n65_jump(c,&success_jump);

 rel(c,open_bad,c->n);
 n35_io_frame_leave(c);
 size_t error_jumps[3];int nerr=0;
 n65_emit_end_fail(c,m,N65_OPEN_FAILED,&error_jumps[nerr++]);
 rel(c,io_bad,c->n);rel(c,short_write,c->n);
 n65_emit_close_unchecked(c);
 n35_io_frame_leave(c);
 n65_emit_end_fail(c,m,N65_WRITE_FAILED,&error_jumps[nerr++]);
 rel(c,close_bad,c->n);
 n35_io_frame_leave(c);
 n65_emit_end_fail(c,m,N65_WRITE_FAILED,&error_jumps[nerr++]);

 const size_t path_error=c->n;
 for(int i=0;i<(n64_checked_path_mode()?4:3);i++)rel(c,path_bad[i],path_error);
 size_t path_error_jump=0;
 n65_emit_end_fail(c,m,n64_checked_path_mode()?N65_INVALID_PATH:N65_OPEN_FAILED,&path_error_jump);

 rel(c,denied,c->n);
 n65_error_payload(c,m,N65_CAPABILITY_DENIED);
 size_t denied_jump=0;n65_jump(c,&denied_jump);
 const size_t error_map=c->n;
 for(int i=0;i<nerr;i++)rel(c,error_jumps[i],error_map);
 rel(c,path_error_jump,error_map);rel(c,denied_jump,error_map);
 n65_emit_map_result(c,m,0);
 size_t done=0;n65_jump(c,&done);
 rel(c,success_jump,c->n);
 n65_emit_map_result(c,m,1);
 rel(c,done,c->n);
}
static void n65_emit_try_read(Compiler*c,const N3IR31Module*m){
 emit8(c,0x58);                       /* pop path */
 size_t denied=n65_nil_path_jump(c);
 n43_untag_string(c);
 emit8(c,0x41);emit8(c,0x55);          /* push r13 */
 size_t path_bad[4];n65_try_path(c,path_bad);
 n35_io_frame_enter(c);n64_path_copy(c);
 n64_open_path(c,0x80000000u,3u,3u);
 const unsigned char invalid[]={0x48,0x83,0xF8,0xFF};
 seq(c,invalid,sizeof(invalid));
 size_t open_bad=jcc(c,0x84);
 const unsigned char store[]={0x48,0x89,0xC3};
 seq(c,store,sizeof(store));           /* RBX=handle */
 const unsigned char size_args[]={0x48,0x89,0xD9,0x31,0xD2};
 seq(c,size_args,sizeof(size_args));
 n3ir34_call(c,F34_SIZE);
 const unsigned char max[]={0x3D};seq(c,max,sizeof(max));
 u32(c,N43_TEXT_CAPACITY);
 size_t too_large=jcc(c,0x87);
 const unsigned char setsize[]={0x49,0x89,0xC5};
 seq(c,setsize,sizeof(setsize));       /* R13=file size */
 n35_io_frame_leave(c);

 /* Reserve ~8 KiB for error/result maps. If near the 64 MiB budget,
  * return memory_budget instead of trying to allocate a read buffer.
  */
 const unsigned char used[]={0x4C,0x8B,0x15};
 seq(c,used,sizeof(used));fix(c,F36_USED,0);
 const unsigned char charge[]={
  0x4D,0x01,0xEA,             /* add r10,r13 */
  0x49,0x81,0xC2,0x00,0x20,0x00,0x00, /* add r10,8192 */
  0x49,0x81,0xFA
 };seq(c,charge,sizeof(charge));u32(c,N36_TOTAL_BUDGET);
 size_t budget_bad=jcc(c,0x87);
 const unsigned char allocsize[]={
  0x4C,0x89,0xE8,0x48,0x83,0xC0,0x08
 };seq(c,allocsize,sizeof(allocsize));
 n35_io_frame_enter(c);n44_allocate(c);n35_io_frame_leave(c);
 const unsigned char result[]={
  0x49,0x89,0xC4,             /* mov r12,rax */
  0x4D,0x89,0x2C,0x24         /* mov [r12],r13 length */
 };seq(c,result,sizeof(result));
 n35_io_frame_enter(c);
 const unsigned char read_args[]={
  0x48,0x89,0xD9,
  0x49,0x8D,0x54,0x24,0x08,
  0x45,0x89,0xE8
 };seq(c,read_args,sizeof(read_args));
 n35_r9_ptr(c,F34_COUNT);n35_arg5_null(c);
 n3ir34_call(c,F34_READ);
 const unsigned char test[]={0x85,0xC0};seq(c,test,sizeof(test));
 size_t read_bad=jcc(c,0x84);
 n3ir34_mov_eax_from_count(c);
 const unsigned char cmp[]={0x44,0x39,0xE8};seq(c,cmp,sizeof(cmp));
 size_t short_read=jcc(c,0x85);
 n65_emit_close_unchecked(c);seq(c,test,sizeof(test));
 size_t close_bad=jcc(c,0x84);
 n35_io_frame_leave(c);
 const unsigned char scan_setup[]={
  0x4C,0x89,0xE9,
  0x49,0x8D,0x54,0x24,0x08,
  0x48,0x85,0xC9
 };seq(c,scan_setup,sizeof(scan_setup));
 size_t empty=jcc(c,0x84);
 const size_t scan=c->n;
 const unsigned char check[]={0x80,0x3A,0x00};
 seq(c,check,sizeof(check));
 size_t binary=jcc(c,0x84);
 const unsigned char step[]={
  0x48,0xFF,0xC2,0x48,0xFF,0xC9
 };seq(c,step,sizeof(step));
 size_t again=jcc(c,0x85);rel(c,again,scan);
 rel(c,empty,c->n);
 const unsigned char text[]={0x4C,0x89,0xE0};seq(c,text,sizeof(text));
 n43_or_tag(c,N43_STR);
 emit8(c,0x41);emit8(c,0x5D);       /* restore R13 */
 emit8(c,0x50);                     /* success str payload */
 size_t success_jump=0;n65_jump(c,&success_jump);

 /* Open failed with active Win64 shadow frame: GetLastError before
  * any other API invocation and distinguish missing from generic error.
  */
 rel(c,open_bad,c->n);
 n3ir34_call(c,F65_LASTERROR);
 n35_io_frame_leave(c);
 const unsigned char err2[]={0x83,0xF8,0x02};seq(c,err2,sizeof(err2));
 size_t missing2=jcc(c,0x84);
 const unsigned char err3[]={0x83,0xF8,0x03};seq(c,err3,sizeof(err3));
 size_t missing3=jcc(c,0x84);
 size_t err_jumps[8];int nerr=0;
 n65_emit_end_fail(c,m,N65_OPEN_FAILED,&err_jumps[nerr++]);
 rel(c,missing2,c->n);rel(c,missing3,c->n);
 n65_emit_end_fail(c,m,N65_NOT_FOUND,&err_jumps[nerr++]);

 rel(c,too_large,c->n);  /* still in first Win64 shadow frame */
 n65_emit_close_unchecked(c);
 n35_io_frame_leave(c);
 n65_emit_end_fail(c,m,N65_TOO_LARGE,&err_jumps[nerr++]);

 rel(c,budget_bad,c->n); /* no active frame */
 n35_io_frame_enter(c);
 n65_emit_close_unchecked(c);
 n35_io_frame_leave(c);
 n65_emit_end_fail(c,m,N65_MEMORY_BUDGET,&err_jumps[nerr++]);

 rel(c,read_bad,c->n);rel(c,short_read,c->n);
 n65_emit_close_unchecked(c);
 n35_io_frame_leave(c);
 n65_emit_end_fail(c,m,N65_READ_FAILED,&err_jumps[nerr++]);

 rel(c,close_bad,c->n);
 n35_io_frame_leave(c);
 n65_emit_end_fail(c,m,N65_READ_FAILED,&err_jumps[nerr++]);

 rel(c,binary,c->n); /* no active frame */
 n65_emit_end_fail(c,m,N65_BINARY_UNSUPPORTED,&err_jumps[nerr++]);

 const size_t path_error=c->n;
 for(int i=0;i<(n64_checked_path_mode()?4:3);i++)rel(c,path_bad[i],path_error);
 size_t path_j=0;
 n65_emit_end_fail(c,m,n64_checked_path_mode()?N65_INVALID_PATH:N65_NOT_FOUND,&path_j);

 rel(c,denied,c->n);
 n65_error_payload(c,m,N65_CAPABILITY_DENIED);
 size_t denied_jump=0;n65_jump(c,&denied_jump);
 const size_t errors=c->n;
 for(int i=0;i<nerr;i++)rel(c,err_jumps[i],errors);
 rel(c,path_j,errors);rel(c,denied_jump,errors);
 n65_emit_map_result(c,m,0);
 size_t done=0;n65_jump(c,&done);
 rel(c,success_jump,c->n);
 n65_emit_map_result(c,m,1);
 rel(c,done,c->n);
}
#endif
