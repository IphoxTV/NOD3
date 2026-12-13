/* N3TIR68: env(name) for direct PE64 native tagged.
 * GetEnvironmentVariableA from KERNEL32, no CRT; returned str or nil.
 * Validated managed input is copied into explicit NUL-terminated stack
 * buffer, never reads beyond its allocation. Native name cap 259 bytes
 * is narrower than the General C11 getenv() contract.
 */
#ifndef NOD3_IR68_NATIVE_ENV_H
#define NOD3_IR68_NATIVE_ENV_H
static int n68_uses_env(const N3IR31Module*m){
 for(int f=0;f<m->count;f++)for(int i=0;i<m->functions[f].count;i++){
  const N3IR31Op op=m->functions[f].ops[i];
  if(op.op==I38_BUILTIN&&op.arg==N3B_ENV)return 1;
 }
 return 0;
}
static void n68_emit_env(Compiler*c){
 emit8(c,0x58);n43_untag_string(c);
 emit8(c,0x41);emit8(c,0x55); /* preserve nonvolatile r13 */
 size_t bad[4];n65_try_path_mode(c,bad,1); /* env name: ANSI API */ /* validates size and embedded NUL;
  * bad[3] is the checked-path arm (non-ASCII/invalid UTF-8), always written */
 n35_io_frame_enter(c);n64_path_copy_narrow(c);
 const unsigned char first[]={
  0x31,0xD2,        /* xor edx,edx lpBuffer=NULL */
  0x45,0x31,0xC0   /* xor r8d,r8d nSize=0 */
 };seq(c,first,sizeof(first));
 n3ir34_call(c,F68_ENVVAR);
 const unsigned char available[]={0x85,0xC0};seq(c,available,sizeof(available));
 size_t maybe_empty=jcc(c,0x84);
 const unsigned char length_cap[]={0x3D};
 seq(c,length_cap,sizeof(length_cap));u32(c,N43_TEXT_CAPACITY+1u);
 failure(c,0x87); /* value too large for native Text */
 const unsigned char hold[]={0x41,0x89,0xC5};seq(c,hold,sizeof(hold));
 const unsigned char allocsize[]={
  0x4C,0x89,0xE8,0x48,0x83,0xC0,0x08
 };seq(c,allocsize,sizeof(allocsize));
 /* Already in a Win64 shadow frame, including full stack path copy.
  * This allocation does not invalidate the name buffer.
  */
 n44_allocate(c);
 const unsigned char saved[]={
  0x49,0x89,0xC4,          /* mov r12,rax raw result */
  0x48,0x8D,0x4C,0x24,0x40, /* lea rcx,[rsp+64] original name */
  0x49,0x8D,0x54,0x24,0x08, /* lea rdx,[r12+8] destination */
  0x45,0x89,0xE8           /* mov r8d,r13d required size */
 };seq(c,saved,sizeof(saved));
 n3ir34_call(c,F68_ENVVAR);
 const unsigned char check[]={
  0x41,0xFF,0xCD, /* dec r13d: required chars including NUL => actual len */
  0x44,0x39,0xE8 /* cmp eax,r13d */
 };seq(c,check,sizeof(check));
 failure(c,0x85); /* race/update: do not acknowledge truncated value */
 const unsigned char store[]={
  0x49,0x89,0x04,0x24, /* mov [r12],rax */
  0x4C,0x89,0xE0      /* mov rax,r12 */
 };seq(c,store,sizeof(store));
 n35_io_frame_leave(c);
 n43_or_tag(c,N43_STR);
 emit8(c,0x41);emit8(c,0x5D);
 emit8(c,0x50);
 size_t done=0;n65_jump(c,&done);
 rel(c,maybe_empty,c->n);
 n3ir34_call(c,F65_LASTERROR);
 seq(c,available,sizeof(available));
 size_t nil=jcc(c,0x85); /* nonzero error => missing */
 n35_io_frame_leave(c);
 movimm(c,8);
 n35_io_frame_enter(c);n44_allocate(c);n35_io_frame_leave(c);
 const unsigned char zero[]={0x48,0xC7,0x00,0,0,0,0};
 seq(c,zero,sizeof(zero)); /* empty string */
 n43_or_tag(c,N43_STR);
 emit8(c,0x41);emit8(c,0x5D);emit8(c,0x50);
 size_t done_empty=0;n65_jump(c,&done_empty);
 rel(c,nil,c->n);
 n35_io_frame_leave(c);
 for(int k=0;k<(n64_checked_path_mode()?4:3);k++)rel(c,bad[k],c->n);
 emit8(c,0x41);emit8(c,0x5D);
 n43_push_u64(c,N43_NIL);
 rel(c,done,c->n);rel(c,done_empty,c->n);
}
#endif
