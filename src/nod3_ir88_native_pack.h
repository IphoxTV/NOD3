/* Fronte C: native PE64 capability packs (try_sqlite_* / try_arr_*).
 *
 * The implementation is the freestanding blob in
 * nod3_ir88_pack_blob.c (audited reference C, embedded bytes in
 * nod3_ir88_pack_blob.h), emitted once per program that uses a
 * pack builtin, like the decimal15 formatter and args parser
 * blobs. Semantics/error strings/caps mirror the General packs
 * (include/nod3_pack_array.h, include/nod3_pack_sqlite.h);
 * winsqlite3.dll is loaded at runtime by absolute System32 path
 * with the search restricted to System32, exactly like General,
 * and absence is the defined sqlite_unavailable.
 *
 * Glue ABI (Win64): n88_entry(state, callbacks, op, a, b, c, d)
 * with NaN-boxed tagged arguments; callbacks are filled per call
 * from the IAT plus the managed-alloc subroutine below. A zero
 * return means a wrong-type string argument: the same runtime
 * error exit 2 General raises through n3g_string.
 */
#ifndef NOD3_IR88_NATIVE_PACK_H
#define NOD3_IR88_NATIVE_PACK_H
#include "nod3_ir88_pack_blob.h"

enum {N88_OP_SQLITE_AVAILABLE,N88_OP_SQLITE_OPEN,N88_OP_SQLITE_EXEC,
      N88_OP_SQLITE_QUERY,N88_OP_SQLITE_CLOSE,N88_OP_ARR_CREATE,
      N88_OP_ARR_OP,N88_OP_ARR_STATS,N88_OP_ARR_SHAPE,N88_OP_ARR_GET,
      N88_OP_ARR_CLOSE};

static int n88_uses_pack(const N3IR31Module*m){
 for(int f=0;f<m->count;f++)for(int i=0;i<m->functions[f].count;i++){
  const N3IR31Op op=m->functions[f].ops[i];
  if(op.op==I38_BUILTIN&&
     ((op.arg>=N3B_TRY_SQLITE_AVAILABLE&&
       op.arg<=N3B_TRY_SQLITE_CLOSE)||
      (op.arg>=N3B_TRY_ARR_CREATE&&op.arg<=N3B_TRY_ARR_CLOSE)))
   return 1;
 }
 return 0;
}
static int n88_op_of(int builtin){
 switch(builtin){
 case N3B_TRY_SQLITE_AVAILABLE:return N88_OP_SQLITE_AVAILABLE;
 case N3B_TRY_SQLITE_OPEN:return N88_OP_SQLITE_OPEN;
 case N3B_TRY_SQLITE_EXEC:return N88_OP_SQLITE_EXEC;
 case N3B_TRY_SQLITE_QUERY:return N88_OP_SQLITE_QUERY;
 case N3B_TRY_SQLITE_CLOSE:return N88_OP_SQLITE_CLOSE;
 case N3B_TRY_ARR_CREATE:return N88_OP_ARR_CREATE;
 case N3B_TRY_ARR_OP:return N88_OP_ARR_OP;
 case N3B_TRY_ARR_STATS:return N88_OP_ARR_STATS;
 case N3B_TRY_ARR_SHAPE:return N88_OP_ARR_SHAPE;
 case N3B_TRY_ARR_GET:return N88_OP_ARR_GET;
 case N3B_TRY_ARR_CLOSE:return N88_OP_ARR_CLOSE;
 default:return -1;
 }
}
/* mov rax,[rip+IAT]; mov [rsp+off],rax */
static void n88_callback_iat(Compiler*c,int symbol,int off){
 const unsigned char load[]={0x48,0x8B,0x05};
 seq(c,load,sizeof(load));fix(c,symbol,0);
 const unsigned char store[]={0x48,0x89,0x44,0x24};
 seq(c,store,sizeof(store));emit8(c,(unsigned)off);
}
/* Emit one pack builtin. Stack in: [a,b,c,d] (argc of them);
 * stack out: [result]. pack_calls/alloc_calls collect rel32 patch
 * sites for the blob entry and the managed-alloc subroutine. */
static void n88_emit_pack(Compiler*c,int builtin,int argc,
                          size_t*pack_calls,int*npack,
                          size_t*alloc_calls,int*nalloc){
 const int op=n88_op_of(builtin);
 if(op<0||argc<0||argc>4){bad(c,"invalid pack builtin");return;}
 if(*npack>=N43_PATCH_CAP||*nalloc>=N43_PATCH_CAP){
  bad(c,"native pack call capacity");return;
 }
 /* Pop into callee-saved regs: a=r13, b=r12, c=rbx, d=rax. */
 if(argc==4)emit8(c,0x58);                    /* pop rax = d */
 if(argc>=3)emit8(c,0x5B);                    /* pop rbx = c */
 if(argc>=2){const unsigned char p[]={0x41,0x5C};seq(c,p,2);} /* r12=b */
 if(argc>=1){const unsigned char p[]={0x41,0x5D};seq(c,p,2);} /* r13=a */
 if(argc==4)emit8(c,0x50);                    /* root: d */
 else if(argc>=1){const unsigned char p[]={0x41,0x55};seq(c,p,2);}
 else n43_push_u64(c,N43_NIL);
 n35_io_frame_enter(c);
 const unsigned char reserve[]={0x48,0x81,0xEC,0x80,0,0,0};
 seq(c,reserve,sizeof(reserve));              /* sub rsp,128 */
 /* callbacks at [rsp+64..119] */
 const unsigned char lea_alloc[]={0x48,0x8D,0x05};
 seq(c,lea_alloc,sizeof(lea_alloc));
 alloc_calls[(*nalloc)++]=c->n;u32(c,0);      /* lea rax,[rip+alloc] */
 const unsigned char store_alloc[]={0x48,0x89,0x44,0x24,64};
 seq(c,store_alloc,sizeof(store_alloc));
 n88_callback_iat(c,F36_GETHEAP,72);
 n88_callback_iat(c,F36_ALLOC,80);
 n88_callback_iat(c,F43_FREE,88);
 n88_callback_iat(c,F88_LOADLIB,96);
 n88_callback_iat(c,F88_GETPROC,104);
 n88_callback_iat(c,F88_GETSYSDIR,112);
 /* rcx=state, rdx=callbacks, r8d=op, r9=a, stack b/c/d */
 const unsigned char lea_state[]={0x48,0x8D,0x0D};
 seq(c,lea_state,sizeof(lea_state));fix(c,F88_STATE,0);
 const unsigned char args[]={
  0x48,0x8D,0x54,0x24,64,        /* lea rdx,[rsp+64] */
  0x41,0xB8                      /* mov r8d,op */
 };seq(c,args,sizeof(args));u32(c,(uint32_t)op);
 if(argc>=1){
  const unsigned char mov_a[]={0x4D,0x89,0xE9}; /* mov r9,r13 */
  seq(c,mov_a,sizeof(mov_a));
 }else{
  emit8(c,0x49);emit8(c,0xB9);u64(c,N43_NIL);   /* mov r9,NIL */
 }
 /* [rsp+32]=b, [rsp+40]=c, [rsp+48]=d */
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
 if(argc==4){
  /* d is the root at [rdi] (saved rsp before frame enter) */
  const unsigned char mov_d[]={
   0x48,0x8B,0x07,               /* mov rax,[rdi] */
   0x48,0x89,0x44,0x24,48        /* mov [rsp+48],rax */
  };seq(c,mov_d,sizeof(mov_d));
 }else{
  const unsigned char nil_d[]={0x48,0xC7,0x44,0x24,48,0,0,0,0};
  seq(c,nil_d,sizeof(nil_d));
 }
 emit8(c,0xE8);pack_calls[(*npack)++]=c->n;u32(c,0);
 n35_io_frame_leave(c);
 emit8(c,0x59);                               /* drop root */
 const unsigned char test[]={0x48,0x85,0xC0};
 seq(c,test,sizeof(test));
 failure(c,0x84); /* wrong-type string arg: runtime error, exit 2 */
 emit8(c,0x50);
}
/* Managed-alloc subroutine for the blob: ms_abi alloc(rcx=size)
 * -> rax payload, canonical 48-byte frame (unwind-described),
 * wrapping n44_allocate (budget + GC link + zeroed). */
static void n88_emit_alloc_sub(Compiler*c){
 const unsigned char pro[]={
  0x53,0x57,0x41,0x54,0x55,0x41,0x55,   /* push rbx,rdi,r12,rbp,r13 */
  0x48,0x81,0xEC,48,0,0,0,              /* sub rsp,48 */
  0x48,0x8D,0xAC,0x24,48,0,0,0,         /* lea rbp,[rsp+48] */
  0x48,0x89,0xC8                        /* mov rax,rcx */
 };seq(c,pro,sizeof(pro));
 n35_io_frame_enter(c);n44_allocate(c);n35_io_frame_leave(c);
 const unsigned char ep[]={
  0x48,0x8D,0x65,0x00,0x41,0x5D,0x5D,0x41,0x5C,0x5F,0x5B,0xC3
 };seq(c,ep,sizeof(ep));
}
#endif
