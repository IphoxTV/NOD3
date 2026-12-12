/* N3TIR69: args() native PE64, using a verified freestanding MSVC
 * command-line parser and KERNEL32 GetCommandLineA. Argument strings are
 * separate GC-managed Text objects inside the existing segmented list.
 * The parsing buffer is bounded by 32KiB (Windows command line limit).
 * No runtime C linker/CRT or third party DLLs in emitted PE64.
 */
#ifndef NOD3_IR69_NATIVE_ARGS_H
#define NOD3_IR69_NATIVE_ARGS_H
#include "nod3_ir69_args_parser_blob.h"
#define N69_FRAME_SIZE 32864u /* 64 shadow + 32 state + 32768 scratch */
static int n69_uses_args(const N3IR31Module*m){
 for(int f=0;f<m->count;f++)for(int i=0;i<m->functions[f].count;i++){
  N3IR31Op op=m->functions[f].ops[i];
  if(op.op==I38_BUILTIN&&op.arg==N3B_ARGS)return 1;
 }
 return 0;
}
static void n69_emit_args(Compiler*c,size_t*call_sites,int*call_count){
 if(*call_count+2>N43_PATCH_CAP){
  bad(c,"args native parser call patch capacity");return;
 }
 const unsigned char save[]={
  0x41,0x55, /* push r13 */
  0x41,0x56, /* push r14 */
  0x41,0x57, /* push r15 */
  0x49,0x89,0xE6,          /* mov r14,rsp -- restore point */
  0x48,0x83,0xE4,0xF0     /* and rsp,-16 */
 };seq(c,save,sizeof(save));
 /* Windows guard pages must be committed in sequence: touching only the
  * bottom of a 32KiB subtraction can skip the guard page and AV. Probe
  * each 4096-byte page before reserving the final 96-byte frame tail.
  */
 for(unsigned page=0;page<8;page++){
  const unsigned char sub_page[]={0x48,0x81,0xEC};
  seq(c,sub_page,sizeof(sub_page));u32(c,4096);
  const unsigned char touch[]={0xC6,0x04,0x24,0x00};
  seq(c,touch,sizeof(touch)); /* mov byte [rsp],0 */
 }
 const unsigned char sub_tail[]={0x48,0x83,0xEC,0x60};
 seq(c,sub_tail,sizeof(sub_tail));
 const unsigned char state[]={
  0x4C,0x8D,0x6C,0x24,0x40 /* lea r13,[rsp+64] */
 };seq(c,state,sizeof(state));
 n3ir34_call(c,F69_CMDLINE);
 const unsigned char check[]={
  0x48,0x85,0xC0
 };seq(c,check,sizeof(check));failure(c,0x84);
 const unsigned char init[]={
  0x49,0x89,0x45,0x00,      /* [r13+0]=cmdline */
  0x49,0x8D,0x45,0x20,      /* lea rax,[r13+32] scratch buffer */
  0x49,0x89,0x45,0x08,      /* [r13+8]=scratch */
  0x41,0xC7,0x45,0x10      /* [r13+16]=32768 */
 };seq(c,init,sizeof(init));u32(c,32768);
 const unsigned char first[]={
  0x41,0xC7,0x45,0x14,0x01,0,0,0,  /* first=1 for argv0 */
  0x4C,0x89,0xE9                 /* mov rcx,r13 */
 };seq(c,first,sizeof(first));
 emit8(c,0xE8);call_sites[(*call_count)++]=c->n;u32(c,0);
 const unsigned char valid[]={
  0x41,0x83,0x7D,0x1C,0x00       /* cmp dword [r13+28],0 */
 };seq(c,valid,sizeof(valid));failure(c,0x85);
 const unsigned char skipfirst[]={
  0x41,0xC7,0x45,0x14,0,0,0,0  /* first=0 */
 };seq(c,skipfirst,sizeof(skipfirst));
 n45_new_list(c,0);               /* [list] at physical stack below scratch */
 const size_t loop=c->n;
 n35_io_frame_enter(c);          /* align Win64 call with list on stack */
 const unsigned char arg[]={
  0x4C,0x89,0xE9 /* mov rcx,r13 */
 };seq(c,arg,sizeof(arg));
 emit8(c,0xE8);call_sites[(*call_count)++]=c->n;u32(c,0);
 n35_io_frame_leave(c);
 const unsigned char status[]={
  0x41,0x8B,0x45,0x1C, /* mov eax,[r13+28] */
  0x83,0xF8,0x01      /* cmp eax,1 end */
 };seq(c,status,sizeof(status));
 size_t done=jcc(c,0x84);
 const unsigned char good[]={0x85,0xC0};seq(c,good,sizeof(good));
 failure(c,0x85);
 const unsigned char alloc[]={
  0x41,0x8B,0x45,0x18,  /* mov eax,[r13+24] length */
  0x48,0x83,0xC0,0x08  /* add rax,8 */
 };seq(c,alloc,sizeof(alloc));
 n35_io_frame_enter(c);n44_allocate(c);n35_io_frame_leave(c);
 const unsigned char keep[]={
  0x49,0x89,0xC7,        /* mov r15,rax (raw new Text) */
  0x41,0x8B,0x45,0x18,   /* mov eax,[r13+24] */
  0x49,0x89,0x07,        /* mov [r15],rax length */
  0x56,0x57,            /* save RSI/RDI */
  0x49,0x8D,0x75,0x20,   /* lea rsi,[r13+32] */
  0x49,0x8D,0x7F,0x08,   /* lea rdi,[r15+8] */
  0x41,0x8B,0x4D,0x18,   /* mov ecx,[r13+24] */
  0xFC,0xF3,0xA4,       /* cld; rep movsb */
  0x5F,0x5E,            /* restore RDI/RSI */
  0x4C,0x89,0xF8        /* mov rax,r15 */
 };seq(c,keep,sizeof(keep));
 n43_or_tag(c,N43_STR);emit8(c,0x50); /* [list,str] */
 n45_list_push(c);                     /* [list] */
 jmp(c,loop);
 rel(c,done,c->n);
 const unsigned char end[]={
  0x58,                  /* pop rax=boxed list */
  0x4C,0x89,0xF4,       /* mov rsp,r14; discard probed scratch frame */
  0x41,0x5F,            /* restore original r15 */
  0x41,0x5E,            /* restore original r14 */
  0x41,0x5D             /* restore original r13 */
 };seq(c,end,sizeof(end));
 /* RAX still holds the boxed result across stack restoration. */
 emit8(c,0x50);
}
#endif
