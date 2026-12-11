/* N3TIR67: managed native read_stdin() with General 1MiB bound.
 * Reads actual STD_INPUT_HANDLE using KERNEL32 GetStdHandle + ReadFile.
 * Treats ERROR_BROKEN_PIPE=109 as EOF (anonymous pipe), normal zero read as
 * EOF (console/file), rejects byte NUL and input >1MiB without truncating.
 * No CRT dependency in the produced PE64. Allocates 1MiB+8 for the
 * returned GC-managed string on each call; this is an explicit tradeoff.
 */
#ifndef NOD3_IR67_NATIVE_STDIN_H
#define NOD3_IR67_NATIVE_STDIN_H
#define N67_STDIN_CAP (1024u*1024u)
static int n67_uses_stdin(const N3IR31Module*m){
 for(int f=0;f<m->count;f++)for(int i=0;i<m->functions[f].count;i++){
  const N3IR31Op op=m->functions[f].ops[i];
  if(op.op==I38_BUILTIN&&op.arg==N3B_READ_STDIN)return 1;
 }
 return 0;
}
static void n67_emit_stdin(Compiler*c){
 /* Preserve R13 across the entire builtin; Win64 external calls use
  * an isolated aligned frame; EBX holds inherited input handle.
  */
 emit8(c,0x41);emit8(c,0x55); /* push r13 */
 movimm(c,(int64_t)N67_STDIN_CAP+8);
 n35_io_frame_enter(c);n44_allocate(c);n35_io_frame_leave(c);
 const unsigned char keep[]={
  0x49,0x89,0xC4,      /* mov r12,rax = Text* */
  0x4D,0x31,0xED       /* xor r13,r13 accumulated bytes */
 };seq(c,keep,sizeof(keep));
 n35_io_frame_enter(c);
 emit8(c,0xB9);u32(c,0xFFFFFFF6u); /* GetStdHandle(-10) */
 n3ir34_call(c,F_STD);n35_handle_invalid(c);
 const unsigned char store[]={
  0x48,0x89,0xC3 /* mov rbx,rax */
 };seq(c,store,sizeof(store));
 n35_io_frame_leave(c);
 const size_t loop=c->n;
 const unsigned char limit[]={0x41,0x81,0xFD};
 seq(c,limit,sizeof(limit));u32(c,N67_STDIN_CAP);
 size_t at_limit=jcc(c,0x83); /* jae: probe one extra byte */
 const unsigned char remain[]={
  0x41,0xB8              /* mov r8d,cap */
 };seq(c,remain,sizeof(remain));u32(c,N67_STDIN_CAP);
 const unsigned char sub[]={0x45,0x29,0xE8}; /* sub r8d,r13d */
 seq(c,sub,sizeof(sub));
 const unsigned char chunk[]={0x41,0x81,0xF8};
 seq(c,chunk,sizeof(chunk));u32(c,4096);
 size_t small_jump=jcc(c,0x86); /* jbe */
 const unsigned char maxchunk[]={0x41,0xB8};
 seq(c,maxchunk,sizeof(maxchunk));u32(c,4096);
 rel(c,small_jump,c->n);
 n35_io_frame_enter(c);
 const unsigned char args[]={
  0x48,0x89,0xD9,          /* mov rcx,rbx */
  0x4B,0x8D,0x54,0x2C,0x08 /* lea rdx,[r12+r13+8] */
 };seq(c,args,sizeof(args));
 n35_r9_ptr(c,F34_COUNT);n35_arg5_null(c);
 n3ir34_call(c,F34_READ);
 const unsigned char tested[]={0x85,0xC0};
 seq(c,tested,sizeof(tested));
 size_t failed=jcc(c,0x84);
 n3ir34_mov_eax_from_count(c);
 seq(c,tested,sizeof(tested));
 size_t zero=jcc(c,0x84);
 const unsigned char count[]={0x49,0x01,0xC5}; /* add r13,rax */
 seq(c,count,sizeof(count));
 n35_io_frame_leave(c);jmp(c,loop);
 rel(c,failed,c->n); /* still within isolated API frame */
 n3ir34_call(c,F65_LASTERROR);
 const unsigned char broken[]={0x83,0xF8,0x6D}; /* ERROR_BROKEN_PIPE 109 */
 seq(c,broken,sizeof(broken));
 size_t broken_pipe=jcc(c,0x84);
 failure(c,0x85); /* unconditional error on non-broken pipe: cmp !=109 */
 rel(c,zero,c->n);rel(c,broken_pipe,c->n);
 n35_io_frame_leave(c);
 size_t eof_jump=0;n65_jump(c,&eof_jump);
 rel(c,at_limit,c->n);
 /* The buffer is exactly full. Probe 1 byte into shadow-frame scratch.
  * 0 bytes/ERROR_BROKEN_PIPE => EOF; 1 byte => reject overflow.
  */
 n35_io_frame_enter(c);
 const unsigned char probe[]={
  0x48,0x89,0xD9,          /* mov rcx,rbx */
  0x48,0x8D,0x54,0x24,0x38,/* lea rdx,[rsp+56] */
  0x41,0xB8,0x01,0,0,0   /* mov r8d,1 */
 };seq(c,probe,sizeof(probe));
 n35_r9_ptr(c,F34_COUNT);n35_arg5_null(c);
 n3ir34_call(c,F34_READ);
 seq(c,tested,sizeof(tested));
 size_t probe_err=jcc(c,0x84);
 n3ir34_mov_eax_from_count(c);
 seq(c,tested,sizeof(tested));
 failure(c,0x85); /* nonzero means input >1 MiB */
 size_t probe_done=0;n65_jump(c,&probe_done);
 rel(c,probe_err,c->n);
 n3ir34_call(c,F65_LASTERROR);
 seq(c,broken,sizeof(broken));
 failure(c,0x85); /* anything except broken pipe is error */
 rel(c,probe_done,c->n);
 n35_io_frame_leave(c);
 rel(c,eof_jump,c->n);
 const unsigned char savelen[]={0x4D,0x89,0x2C,0x24}; /* [r12]=r13 */
 seq(c,savelen,sizeof(savelen));
 const unsigned char check[]={
  0x4C,0x89,0xE9,         /* mov rcx,r13 */
  0x49,0x8D,0x54,0x24,0x08, /* lea rdx,[r12+8] */
  0x48,0x85,0xC9         /* test rcx,rcx */
 };seq(c,check,sizeof(check));
 size_t empty=jcc(c,0x84);
 const size_t scan=c->n;
 const unsigned char byte[]={0x80,0x3A,0};seq(c,byte,sizeof(byte));
 failure(c,0x84); /* embedded NUL */
 const unsigned char advance[]={
  0x48,0xFF,0xC2,0x48,0xFF,0xC9
 };seq(c,advance,sizeof(advance));
 size_t again=jcc(c,0x85);rel(c,again,scan);
 rel(c,empty,c->n);
 const unsigned char result[]={0x4C,0x89,0xE0};seq(c,result,sizeof(result));
 n43_or_tag(c,N43_STR);
 emit8(c,0x41);emit8(c,0x5D); /* pop r13 */
 emit8(c,0x50);
}
#endif
