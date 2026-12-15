/* Blocco B: native PE64 thread pack (try_thread_* on IR79).
 *
 * Implementation is the freestanding blob in
 * nod3_ir90_thread_blob.c (audited reference C, embedded bytes in
 * nod3_ir90_thread_blob.h), emitted once per program that uses a
 * thread builtin, like the Fronte C pack blob. Semantics mirror
 * include/nod3_pack_thread.h; declared differences are in
 * docs/TARGETS.md (generic worker_error message, cancellation at
 * function entries and marked IR labels).
 *
 * Glue ABI (Win64): n90_entry(state, callbacks, op, a, b, c, d)
 * with NaN-boxed tagged arguments; callbacks are filled per call
 * from the IAT plus lea patches for the managed-alloc subroutine,
 * __fn_dispatch1 and the blob worker entry. The blob copies the
 * callback table into its state on first use.
 */
#ifndef NOD3_IR90_NATIVE_THREAD_H
#define NOD3_IR90_NATIVE_THREAD_H
#include "nod3_ir90_thread_blob.h"

enum {N90_OP_SPAWN,N90_OP_JOIN,N90_OP_CANCEL,N90_OP_CHANNEL,
      N90_OP_SEND,N90_OP_RECV,N90_OP_CLOSE,N90_OP_SHUTDOWN,
      N90_OP_GUARD_WORKER,N90_OP_GUARD_ACTIVE,N90_OP_WORKER_BOOL,
      N90_OP_PRINT_LOCK,N90_OP_PRINT_UNLOCK,N90_OP_IO_LOCK,
      N90_OP_IO_UNLOCK};
/* State header offsets read by emitted code (blob State layout). */
enum {N90_OFF_ACTIVE=0,N90_OFF_CANCEL_PENDING=8,N90_OFF_PENDING=16,
      N90_OFF_TLS=24};
/* Slot offsets used by the cancellation check / failure target. */
enum {N90_SLOT_CANCEL=16,N90_SLOT_FAILED=24,N90_SLOT_FAIL_KIND=32,
      N90_SLOT_JMP_RSP=112,N90_SLOT_JMP_RIP=120};

static int n90_uses_thread(const N3IR31Module*m){
 for(int f=0;f<m->count;f++)for(int i=0;i<m->functions[f].count;i++){
  const N3IR31Op op=m->functions[f].ops[i];
  if(op.op==I38_BUILTIN&&op.arg>=N3B_TRY_THREAD_SPAWN&&
     op.arg<=N3B_TRY_THREAD_CLOSE)
   return 1;
 }
 return 0;
}
static int n90_op_of(int builtin){
 switch(builtin){
 case N3B_TRY_THREAD_SPAWN:return N90_OP_SPAWN;
 case N3B_TRY_THREAD_JOIN:return N90_OP_JOIN;
 case N3B_TRY_THREAD_CANCEL:return N90_OP_CANCEL;
 case N3B_TRY_THREAD_CHANNEL:return N90_OP_CHANNEL;
 case N3B_TRY_THREAD_SEND:return N90_OP_SEND;
 case N3B_TRY_THREAD_RECV:return N90_OP_RECV;
 case N3B_TRY_THREAD_CLOSE:return N90_OP_CLOSE;
 default:return -1;
 }
}
/* mov rax,[rip+IAT]; mov [rsp+off],rax. Disp32 store: callback
 * offsets run to 200, past the signed disp8 range -- a disp8
 * store wrote callbacks 8..17 below rsp and the blob called
 * through dirty-stack bytes (found by the emulator). */
static void n90_callback_iat(Compiler*c,int symbol,int off){
 const unsigned char load[]={0x48,0x8B,0x05};
 seq(c,load,sizeof(load));fix(c,symbol,0);
 const unsigned char store[]={0x48,0x89,0x84,0x24};
 seq(c,store,sizeof(store));u32(c,(uint32_t)off);
}
/* lea rax,[rip+patch]; mov [rsp+off],rax -- patch resolved by the
 * caller against the alloc subroutine / dispatch / worker entry. */
static void n90_callback_lea(Compiler*c,int off,size_t*calls,int*n){
 const unsigned char lea[]={0x48,0x8D,0x05};
 seq(c,lea,sizeof(lea));
 calls[(*n)++]=c->n;u32(c,0);
 const unsigned char store[]={0x48,0x89,0x84,0x24};
 seq(c,store,sizeof(store));u32(c,(uint32_t)off);
}
/* Emit one thread-blob call. Stack in: [a,b,c] (argc of them);
 * stack out: [result]. thread_calls/dispatch_calls/worker_calls/
 * alloc_calls collect rel32 patch sites. */
static void n90_emit_thread(Compiler*c,int op,int argc,
                            size_t*thread_calls,int*nthread,
                            size_t*dispatch_calls,int*ndispatch,
                            size_t*worker_calls,int*nworker,
                            size_t*alloc_calls,int*nalloc){
 if(op<0||argc<0||argc>3){bad(c,"invalid thread builtin");return;}
 if(*nthread>=N43_PATCH_CAP||*nalloc>=N43_PATCH_CAP||
    *ndispatch>=N43_PATCH_CAP||*nworker>=N43_PATCH_CAP){
  bad(c,"native thread call capacity");return;
 }
 /* Pop into callee-saved regs: a=r13, b=r12, c=rbx. */
 if(argc>=3)emit8(c,0x5B);                    /* pop rbx = c */
 if(argc>=2){const unsigned char p[]={0x41,0x5C};seq(c,p,2);}
 if(argc>=1){const unsigned char p[]={0x41,0x5D};seq(c,p,2);}
 if(argc>=1){const unsigned char p[]={0x41,0x55};seq(c,p,2);}
 else n43_push_u64(c,N43_NIL);                /* root */
 n35_io_frame_enter(c);
 const unsigned char reserve[]={0x48,0x81,0xEC,0x00,0x01,0,0};
 seq(c,reserve,sizeof(reserve));              /* sub rsp,256 */
 /* callbacks at [rsp+64..207], 18 pointers in blob order */
 n90_callback_lea(c,64,alloc_calls,nalloc);
 n90_callback_iat(c,F36_GETHEAP,72);
 n90_callback_iat(c,F36_ALLOC,80);
 n90_callback_iat(c,F43_FREE,88);
 n90_callback_iat(c,F90_CREATE_THREAD,96);
 n90_callback_iat(c,F90_WAIT,104);
 n90_callback_iat(c,F34_CLOSE,112);
 n90_callback_iat(c,F90_GET_TID,120);
 n90_callback_iat(c,F90_ACQUIRE_SRW,128);
 n90_callback_iat(c,F90_RELEASE_SRW,136);
 n90_callback_iat(c,F90_SLEEP_COND,144);
 n90_callback_iat(c,F90_WAKE_ALL,152);
 n90_callback_iat(c,F90_TICK64,160);
 n90_callback_iat(c,F90_TLS_ALLOC,168);
 n90_callback_iat(c,F90_TLS_GET,176);
 n90_callback_iat(c,F90_TLS_SET,184);
 n90_callback_lea(c,192,dispatch_calls,ndispatch);
 n90_callback_lea(c,200,worker_calls,nworker);
 /* rcx=state, rdx=callbacks, r8d=op, r9=a, stack b/c/d=nil */
 const unsigned char lea_state[]={0x48,0x8D,0x0D};
 seq(c,lea_state,sizeof(lea_state));fix(c,F90_STATE,0);
 const unsigned char args[]={
  0x48,0x8D,0x54,0x24,64,        /* lea rdx,[rsp+64] */
  0x41,0xB8                      /* mov r8d,op */
 };seq(c,args,sizeof(args));u32(c,(uint32_t)op);
 if(argc>=1){
  const unsigned char mov_a[]={0x4D,0x89,0xE9};
  seq(c,mov_a,sizeof(mov_a));
 }else{
  emit8(c,0x49);emit8(c,0xB9);u64(c,N43_NIL);
 }
 if(argc>=2){
  const unsigned char mov_b[]={0x4C,0x89,0x64,0x24,32};
  seq(c,mov_b,sizeof(mov_b));
 }else{
  const unsigned char nil_b[]={0x48,0xC7,0x44,0x24,32,0,0,0,0};
  seq(c,nil_b,sizeof(nil_b));
 }
 if(argc>=3){
  const unsigned char mov_c[]={0x48,0x89,0x5C,0x24,40};
  seq(c,mov_c,sizeof(mov_c));
 }else{
  const unsigned char nil_c[]={0x48,0xC7,0x44,0x24,40,0,0,0,0};
  seq(c,nil_c,sizeof(nil_c));
 }
 const unsigned char nil_d[]={0x48,0xC7,0x44,0x24,48,0,0,0,0};
 seq(c,nil_d,sizeof(nil_d));
 emit8(c,0xE8);thread_calls[(*nthread)++]=c->n;u32(c,0);
 n35_io_frame_leave(c);
 emit8(c,0x59);                               /* drop root */
 emit8(c,0x50);                               /* push result */
}
/* Cancellation check at a function entry or marked (empty-stack)
 * IR label, thread programs only. Fast path is one compare against
 * the state cancel_pending counter; only when a cancellation is
 * outstanding does it pay a TlsGetValue call to find its own slot.
 * Volatile registers and flags are dead at both sites; hot locals
 * (r12/r13) are Win64-nonvolatile and preserved by the call. */
static void n90_emit_cancel_check(Compiler*c){
 const unsigned char cmp[]={0x48,0x83,0x3D}; /* cmp qword [rip+..],0 */
 /* fix() assumes disp32 ends the instruction; the trailing imm8
  * shifts RIP by one, hence offset-1 (emulator-found). */
 seq(c,cmp,sizeof(cmp));fix(c,F90_STATE,N90_OFF_CANCEL_PENDING-1);
 emit8(c,0);
 size_t done1=jcc(c,0x84);                    /* je done */
 n35_io_frame_enter(c);
 const unsigned char load_tls[]={0x8B,0x0D};  /* mov ecx,[state+tls] */
 seq(c,load_tls,sizeof(load_tls));fix(c,F90_STATE,N90_OFF_TLS);
 const unsigned char test_ecx[]={0x85,0xC9};
 seq(c,test_ecx,sizeof(test_ecx));
 size_t no_tls=jcc(c,0x84);
 emit8(c,0xFF);emit8(c,0xC9);                 /* dec ecx */
 n3ir34_call(c,F90_TLS_GET);
 n35_io_frame_leave(c);
 const unsigned char test_rax[]={0x48,0x85,0xC0};
 seq(c,test_rax,sizeof(test_rax));
 size_t done2=jcc(c,0x84);                    /* main thread */
 const unsigned char cmp_cancel[]={0x48,0x83,0x78,N90_SLOT_CANCEL,0};
 seq(c,cmp_cancel,sizeof(cmp_cancel));
 size_t done3=jcc(c,0x84);
 const unsigned char set_kind[]={
  0x48,0xC7,0x40,N90_SLOT_FAIL_KIND,2,0,0,0  /* mov [rax+32],2 */
 };seq(c,set_kind,sizeof(set_kind));
 const unsigned char zero[]={0x31,0xC0,0x85,0xC0};
 seq(c,zero,sizeof(zero));
 failure(c,0x84);                             /* -> failure target */
 rel(c,no_tls,c->n);
 n35_io_frame_leave(c);
 rel(c,done1,c->n);rel(c,done2,c->n);rel(c,done3,c->n);
}
/* GC pause check: jump to `skip` when any thread slot/channel is
 * pending (their values live in the blob state, off the scanned
 * main stack). Returns the patch site. */
static size_t n90_emit_gc_pause_check(Compiler*c){
 const unsigned char cmp[]={0x48,0x83,0x3D};
 seq(c,cmp,sizeof(cmp));fix(c,F90_STATE,N90_OFF_PENDING-1);
 emit8(c,0);
 return jcc(c,0x85);                          /* jne skip */
}
#endif
