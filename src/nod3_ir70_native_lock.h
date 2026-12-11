/* N3TIR70 — cooperative one-lock-per-process Windows PE64 primitive.
 * try_claim_file_lock(path,wait_ms) matches General: exclusive CreateFileA
 * handle held until the EXE exits; no release API, no implicit transaction.
 * Timed contention retries every 10ms, never deletes/truncates lock file.
 * Errors return {ok,value,error}, where successful value is nil.
 * Non-integral, negative, >5000ms timeout returns invalid_timeout.
 * Names: nonempty ANSI, no embedded NUL, at most 259 bytes.
 */
#ifndef NOD3_IR70_NATIVE_LOCK_H
#define NOD3_IR70_NATIVE_LOCK_H
static int n70_uses_lock(const N3IR31Module*m){
 for(int f=0;f<m->count;f++)for(int i=0;i<m->functions[f].count;i++){
  const N3IR31Op op=m->functions[f].ops[i];
  if(op.op==I38_BUILTIN&&op.arg==N3B_TRY_CLAIM_FILE_LOCK)return 1;
 }
 return 0;
}
static void n70_lock_error(Compiler*c,const N3IR31Module*m,int what,size_t*jump){
 emit8(c,0x41);emit8(c,0x5D); /* restore R13, no Win64 frame active */
 n65_error_payload(c,m,what);
 n65_jump(c,jump);
}
static void n70_emit_lock(Compiler*c,const N3IR31Module*m){
 /* Stack before: [tagged path, numeric timeout]. Capability-denied
  * nil path wins over timeout validation, matching General. */
 {const unsigned char peek[]={0x48,0x8B,0x44,0x24,0x08};seq(c,peek,sizeof(peek));}
 size_t denied=n65_nil_path_jump(c);
 emit8(c,0x58); /* pop timeout bits RAX */
 const unsigned char convert[]={
  0x66,0x48,0x0F,0x6E,0xC0,  /* movq xmm0,rax */
  0xF2,0x48,0x0F,0x2C,0xC0,/* cvttsd2si rax,xmm0 */
  0x48,0x85,0xC0             /* test rax,rax */
 };seq(c,convert,sizeof(convert));
 size_t negative=jcc(c,0x88); /* js */
 const unsigned char upper[]={
  0x48,0x3D,0x88,0x13,0x00,0x00 /* cmp rax,5000 */
 };seq(c,upper,sizeof(upper));
 size_t too_long=jcc(c,0x8F); /* jg */
 const unsigned char exact[]={
  0xF2,0x48,0x0F,0x2A,0xC8,/* cvtsi2sd xmm1,rax */
  0x66,0x0F,0x2E,0xC1       /* ucomisd xmm0,xmm1 */
 };seq(c,exact,sizeof(exact));
 size_t fractional=jcc(c,0x85),nan=jcc(c,0x8A); /* jne/jp */
 const unsigned char attempts[]={
  0x48,0x83,0xC0,0x09,  /* add rax,9 */
  0x31,0xD2,            /* xor edx,edx */
  0xB9,0x0A,0,0,0,     /* mov ecx,10 */
  0x48,0xF7,0xF1,      /* div rcx (RAX <=5009) */
  0x49,0x89,0xC3       /* mov r11,rax = remaining wait slots */
 };seq(c,attempts,sizeof(attempts));
 emit8(c,0x58);n43_untag_string(c); /* raw path */
 const unsigned char path_save[]={0x49,0x89,0xC4}; /* mov r12,rax */
 seq(c,path_save,sizeof(path_save));
 emit8(c,0x41);emit8(c,0x55); /* push saved r13 */
 const unsigned char keep[]={0x4D,0x89,0xDD}; /* mov r13,r11 */
 seq(c,keep,sizeof(keep));
 /* Reject second claim even for a different path: General is one lock. */
 const unsigned char held[]={0x48,0x8B,0x05};
 seq(c,held,sizeof(held));fix(c,F70_LOCKHANDLE,0);
 const unsigned char check[]={0x48,0x85,0xC0};seq(c,check,sizeof(check));
 size_t already=jcc(c,0x85);
 /* Validate string without looking past managed bytes. */
 /* Restore original raw path from R12 after inspecting lock state. */
 const unsigned char recover[]={0x4C,0x89,0xE0};seq(c,recover,sizeof(recover));
 size_t bad[4];n65_try_path(c,bad);
 n35_io_frame_enter(c);n64_path_copy(c);
 const size_t open=c->n;
 const unsigned char from_stack[]={0x48,0x8D,0x4C,0x24,0x40};
 seq(c,from_stack,sizeof(from_stack)); /* rcx temp path */
 n64_open_path(c,0xC0000000u,0u,4u); /* GEN READ|WRITE, exclusive, OPEN_ALWAYS */
 const unsigned char invalid[]={0x48,0x83,0xF8,0xFF};
 seq(c,invalid,sizeof(invalid));
 size_t failed=jcc(c,0x84);
 const unsigned char save_handle[]={0x48,0x89,0x05}; /* mov [rip+lock],rax */
 seq(c,save_handle,sizeof(save_handle));fix(c,F70_LOCKHANDLE,0);
 n35_io_frame_leave(c);
 emit8(c,0x41);emit8(c,0x5D); /* pop saved r13 */
 n43_push_u64(c,N43_NIL); /* successful value=nil */
 size_t yes=0;n65_jump(c,&yes);

 rel(c,failed,c->n);
 n3ir34_call(c,F65_LASTERROR);
 const unsigned char sharing[]={0x83,0xF8,0x20}; /* 32 */
 seq(c,sharing,sizeof(sharing));
 size_t retry1=jcc(c,0x84);
 const unsigned char locking[]={0x83,0xF8,0x21}; /* 33 */
 seq(c,locking,sizeof(locking));
 size_t retry2=jcc(c,0x84);
 n35_io_frame_leave(c);
 size_t err_jumps[5];int nerr=0;
 n70_lock_error(c,m,N65_LOCK_OPEN_FAILED,&err_jumps[nerr++]);
 rel(c,retry1,c->n);rel(c,retry2,c->n);
 const unsigned char canwait[]={0x4D,0x85,0xED}; /* test r13,r13 */
 seq(c,canwait,sizeof(canwait));
 size_t busy=jcc(c,0x84);
 const unsigned char decr[]={0x49,0xFF,0xCD}; /* dec r13 */
 seq(c,decr,sizeof(decr));
 emit8(c,0xB9);u32(c,10);
 n3ir34_call(c,F70_SLEEP);
 jmp(c,open);
 rel(c,busy,c->n);
 n35_io_frame_leave(c);
 n70_lock_error(c,m,N65_LOCK_BUSY,&err_jumps[nerr++]);
 rel(c,already,c->n); /* no frame active */
 n70_lock_error(c,m,N65_LOCK_ALREADY_HELD,&err_jumps[nerr++]);
 const size_t path_bad=c->n;
 for(int i=0;i<(n64_checked_path_mode()?4:3);i++)rel(c,bad[i],path_bad);
 n70_lock_error(c,m,N65_INVALID_PATH,&err_jumps[nerr++]);
 const size_t invalid_timeout=c->n;
 rel(c,negative,invalid_timeout);rel(c,too_long,invalid_timeout);
 rel(c,fractional,invalid_timeout);rel(c,nan,invalid_timeout);
 emit8(c,0x58); /* drop path on invalid numeric timeout */
 n65_error_payload(c,m,N65_INVALID_TIMEOUT);
 size_t timeout_error=0;n65_jump(c,&timeout_error);

 rel(c,denied,c->n);
 {const unsigned char drop[]={0x48,0x83,0xC4,0x10};seq(c,drop,sizeof(drop));}
 n65_error_payload(c,m,N65_CAPABILITY_DENIED);
 size_t denied_jump=0;n65_jump(c,&denied_jump);
 const size_t errors=c->n;
 for(int i=0;i<nerr;i++)rel(c,err_jumps[i],errors);
 rel(c,timeout_error,errors);rel(c,denied_jump,errors);
 n65_emit_map_result(c,m,0);
 size_t done=0;n65_jump(c,&done);
 rel(c,yes,c->n);
 n65_emit_map_result(c,m,1);
 rel(c,done,c->n);
}
#endif
