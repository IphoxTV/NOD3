/* N3TIR44: managed native strings and conservative stack-rooted mark/sweep
 * for direct PE64. Strings are non-nesting objects. The GC scans the active
 * Windows stack from its own saved-register frame to the main entry frame.
 * Exact tagged pointers are roots; stale stack words may keep garbage alive,
 * but do not cause reachable objects to be collected prematurely.
 *
 * Data: [F43_HEAD] allocated-object list; [F43_STACK_TOP] main RBP;
 * [F36_USED] live charged bytes. Each allocation:
 *   [next:8][charged_size:8][string_length:8][payload:...]
 * Returned string pointer points to length field at header+16, and is boxed
 * with the N43_STR tag by the caller.
 *
 * This is a conservative, explicit-safepoint collector. Collection occurs
 * ONLY at user gc() calls. No automatic GC, no lists/maps/records.
 */
#ifndef NOD3_IR44_GC_H
#define NOD3_IR44_GC_H
/* Thread programs only (c->thread_enabled): atomic variant of the
 * allocation sequence below. Workers (and main) allocate inline
 * concurrently, so the plain read-modify-write of [F36_USED] and
 * [F43_HEAD] lost charges and orphaned blocks from the GC list
 * (bench/thread-race/: model, measurements, design). Here the
 * charge is reserved with lock xadd before allocating and rolled
 * back on every failure path (budget, agent budget, GetProcessHeap,
 * HeapAlloc), and the block is published with a lock cmpxchg loop
 * on the head after its charged size is written. No ABA: blocks
 * are unlinked/freed only by the sweep, which runs only when no
 * worker is alive, so a head value cannot be recycled mid-loop.
 * In: [rsp+0x38] = charged size (overflow already rejected).
 * Out: RAX = payload pointer (header+16), as n44_allocate.
 * Non-thread programs never emit this: their bytes are unchanged. */
static void n44_allocate_thread(Compiler*c){
 size_t rollback_fail[3];int nrollback=0;
 size_t rollback_agent=0;
 /* Pre-check charged <= budget before reserving, so old+charged
  * cannot overflow: transient reservations are bounded by
  * (workers+main) x budget, far below 2^64. */
 const unsigned char load[]={0x4C,0x8B,0x54,0x24,0x38};
 seq(c,load,sizeof(load)); /* mov r10,[rsp+0x38] */
 const unsigned char cmp[]={0x49,0x81,0xFA};
 seq(c,cmp,sizeof(cmp));u32(c,N36_TOTAL_BUDGET);
 failure(c,0x87); /* ja: single charge over budget, nothing reserved */
 const unsigned char reserve[]={0xF0,0x4C,0x0F,0xC1,0x15};
 seq(c,reserve,sizeof(reserve));fix(c,F36_USED,0);
 /* lock xadd [F36_USED],r10: r10 = previous used, charge reserved */
 const unsigned char add[]={0x4C,0x03,0x54,0x24,0x38};
 seq(c,add,sizeof(add)); /* r10 = old + charged */
 if(c->agent_enabled){
  /* Unreachable today (frontend refuses intent agent + thread),
   * but keep the rollback correct if that ever changes. */
  const unsigned char acmp[]={0x49,0x81,0xFA};
  seq(c,acmp,sizeof(acmp));
  u32(c,(uint32_t)c->agent_memory_bytes);
  rollback_agent=jcc(c,0x87); /* ja -> rollback, then budget error */
 }
 seq(c,cmp,sizeof(cmp));u32(c,N36_TOTAL_BUDGET);
 rollback_fail[nrollback++]=jcc(c,0x87); /* ja -> rollback + fail */
 n3ir34_call(c,F36_GETHEAP);
 const unsigned char valid[]={0x48,0x85,0xC0};seq(c,valid,sizeof(valid));
 rollback_fail[nrollback++]=jcc(c,0x84); /* je -> rollback + fail */
 const unsigned char args[]={
  0x48,0x89,0xC1, /* mov rcx,rax = process heap */
  0xBA,0x08,0,0,0, /* mov edx,HEAP_ZERO_MEMORY */
  0x4C,0x8B,0x44,0x24,0x38 /* mov r8,[rsp+0x38] */
 };seq(c,args,sizeof(args));
 n3ir34_call(c,F36_ALLOC);
 seq(c,valid,sizeof(valid));
 rollback_fail[nrollback++]=jcc(c,0x84); /* je -> rollback + fail */
 const unsigned char save[]={0x49,0x89,0xC3}; /* mov r11,rax */
 seq(c,save,sizeof(save));
 seq(c,load,sizeof(load)); /* r10 = charged */
 const unsigned char setsize[]={0x4D,0x89,0x53,0x08};
 seq(c,setsize,sizeof(setsize)); /* [r11+8]=r10, before publishing */
 const unsigned char head[]={0x48,0x8B,0x05};
 seq(c,head,sizeof(head));fix(c,F43_HEAD,0); /* mov rax,[F43_HEAD] */
 const size_t publish=c->n;
 const unsigned char setnext[]={0x49,0x89,0x03};
 seq(c,setnext,sizeof(setnext)); /* [r11]=rax */
 const unsigned char cas[]={0xF0,0x4C,0x0F,0xB1,0x1D};
 seq(c,cas,sizeof(cas));fix(c,F43_HEAD,0);
 /* lock cmpxchg [F43_HEAD],r11: on failure rax = current head */
 rel(c,jcc(c,0x85),publish); /* jne publish */
 const unsigned char result[]={0x49,0x8D,0x43,0x10};
 seq(c,result,sizeof(result)); /* lea rax,[r11+16] */
 emit8(c,0xE9);size_t done=c->n;u32(c,0); /* jmp done */
 /* Rollback stubs: [rsp+0x38] still holds the charge (rsp is
  * unchanged across the API calls), so subtract it atomically
  * before taking the ordinary failure / agent-budget exit. */
 const unsigned char rollback[]={
  0x4C,0x8B,0x54,0x24,0x38, /* mov r10,[rsp+0x38] */
  0x49,0xF7,0xDA /* neg r10 */
 };
 for(int i=0;i<nrollback;i++)rel(c,rollback_fail[i],c->n);
 seq(c,rollback,sizeof(rollback));
 seq(c,reserve,sizeof(reserve));fix(c,F36_USED,0);
 const unsigned char force_fail[]={
  0x31,0xC0, /* xor eax,eax */
  0x85,0xC0 /* test eax,eax */
 };seq(c,force_fail,sizeof(force_fail));
 failure(c,0x84); /* je: always, into the shared failure target */
 if(c->agent_enabled){
  rel(c,rollback_agent,c->n);
  seq(c,rollback,sizeof(rollback));
  seq(c,reserve,sizeof(reserve));fix(c,F36_USED,0);
  const unsigned char force_above[]={
   0xB8,0x01,0,0,0, /* mov eax,1 */
   0x83,0xF8,0x00 /* cmp eax,0: CF=0,ZF=0 */
  };seq(c,force_above,sizeof(force_above));
  n85_patch_jump(c,N85_PATCH_BUDGET_MEMORY,0x87); /* ja: always */
 }
 rel(c,done,c->n);
}
static void n44_allocate(Compiler*c){
 /* In: RAX = string bytes + 8-byte len. Called inside n35_io_frame_enter.
  * [rsp+0x38] carries charged size across GetProcessHeap/HeapAlloc. */
 const unsigned char charge[]={
  0x48,0x83,0xC0,0x10, /* add rax,16: allocation metadata */
  0x48,0x89,0x44,0x24,0x38 /* mov [rsp+56],rax */
 };seq(c,charge,sizeof(charge));
 failure(c,0x80); /* reject overflow */
 if(c->thread_enabled){n44_allocate_thread(c);return;}
 const unsigned char used[]={0x4C,0x8B,0x15};
 seq(c,used,sizeof(used));fix(c,F36_USED,0);
 const unsigned char add[]={0x4C,0x03,0x54,0x24,0x38};
 seq(c,add,sizeof(add));
 if(c->agent_enabled){
  /* Agent memory budget: charged managed bytes, checked before
   * allocating, with the identical budget_exceeded:memory_kb
   * error. Charged sizes are this backend's allocation accounting
   * (declared divergence at the exact crossing point, like
   * memory_used()). */
  const unsigned char acmp[]={0x49,0x81,0xFA};
  seq(c,acmp,sizeof(acmp));
  u32(c,(uint32_t)c->agent_memory_bytes);
  n85_patch_jump(c,N85_PATCH_BUDGET_MEMORY,0x87); /* ja */
 }
 const unsigned char cmp[]={0x49,0x81,0xFA};
 seq(c,cmp,sizeof(cmp));u32(c,N36_TOTAL_BUDGET);
 failure(c,0x87);
 n3ir34_call(c,F36_GETHEAP);
 const unsigned char valid[]={0x48,0x85,0xC0};seq(c,valid,sizeof(valid));
 failure(c,0x84);
 const unsigned char args[]={
  0x48,0x89,0xC1, /* mov rcx,rax = process heap */
  0xBA,0x08,0,0,0, /* mov edx,HEAP_ZERO_MEMORY */
  0x4C,0x8B,0x44,0x24,0x38 /* mov r8,[rsp+0x38] */
 };seq(c,args,sizeof(args));
 n3ir34_call(c,F36_ALLOC);
 seq(c,valid,sizeof(valid));failure(c,0x84);
 /* R12 holds the RHS during concatenation; preserve it. New allocation
  * goes into volatile R11, with no further API calls before returning. */
 const unsigned char save[]={0x49,0x89,0xC3}; /* mov r11,rax */
 seq(c,save,sizeof(save));
 const unsigned char head[]={0x4C,0x8B,0x15};
 seq(c,head,sizeof(head));fix(c,F43_HEAD,0);
 const unsigned char setnext[]={
  0x4D,0x89,0x13, /* [r11]=r10 */
  0x4C,0x8B,0x54,0x24,0x38, /* r10=[rsp+0x38] */
  0x4D,0x89,0x53,0x08 /* [r11+8]=r10 */
 };seq(c,setnext,sizeof(setnext));
 const unsigned char newhead[]={0x4C,0x89,0x1D};
 seq(c,newhead,sizeof(newhead));fix(c,F43_HEAD,0);
 const unsigned char readused[]={0x4C,0x8B,0x15};
 seq(c,readused,sizeof(readused));fix(c,F36_USED,0);
 seq(c,add,sizeof(add)); /* r10 += allocation size */
 const unsigned char writeused[]={0x4C,0x89,0x15};
 seq(c,writeused,sizeof(writeused));fix(c,F36_USED,0);
 const unsigned char result[]={0x49,0x8D,0x43,0x10};
 seq(c,result,sizeof(result)); /* lea rax,[r11+16] */
}
static void n44_heap_concat(Compiler*c){
 /* N36 concat, but allocate traceable strings and keep a true live budget.
  * In RAX right Text*, on physical stack left Text*. */
 const unsigned char args[]={0x49,0x89,0xC4,0x5B};seq(c,args,sizeof(args));
 const unsigned char lens[]={0x8B,0x03,0x41,0x03,0x04,0x24};
 seq(c,lens,sizeof(lens));
 emit8(c,0x3D);u32(c,N43_TEXT_CAPACITY);
 failure(c,0x87); /* JA: exactly-capacity result is allowed (M13 audit) */
 const unsigned char header[]={0x83,0xC0,0x08}; /* add eax,8 */
 if(c->thread_enabled){
  /* The result length must survive the allocation call without
   * the process-global F34_COUNT scratch: concurrent workers
   * concatenating (or doing file I/O, which also uses F34_COUNT
   * as its bytes-written out-param) would store each other's
   * length. Keep it in this call's io frame at [rsp+0x30]:
   * n44_allocate_thread uses [rsp+0x38] for the charge and its
   * API calls take no stack arguments, so the slot is private
   * to this thread's stack. Non-thread bytes are unchanged. */
  n35_io_frame_enter(c);
  const unsigned char stash[]={0x89,0x44,0x24,0x30};
  seq(c,stash,sizeof(stash)); /* mov [rsp+0x30],eax */
  seq(c,header,sizeof(header));
  n44_allocate(c);
  const unsigned char keep[]={0x49,0x89,0xC2};seq(c,keep,sizeof(keep));
  const unsigned char unstash[]={0x8B,0x44,0x24,0x30};
  seq(c,unstash,sizeof(unstash)); /* mov eax,[rsp+0x30] */
 }else{
  const unsigned char stash[]={0x89,0x05};seq(c,stash,sizeof(stash));
  fix(c,F34_COUNT,0);
  seq(c,header,sizeof(header));
  n35_io_frame_enter(c);
  n44_allocate(c);
  const unsigned char keep[]={0x49,0x89,0xC2};seq(c,keep,sizeof(keep));
  n3ir34_mov_eax_from_count(c);
 }
 const unsigned char len[]={0x49,0x89,0x02};seq(c,len,sizeof(len));
 emit8(c,0x56);emit8(c,0x57);
 const unsigned char left[]={0x48,0x8D,0x73,0x08,0x49,0x8D,0x7A,0x08,
  0x8B,0x0B,0xFC,0xF3,0xA4};
 seq(c,left,sizeof(left));
 const unsigned char right[]={0x49,0x8D,0x74,0x24,0x08,0x41,0x8B,0x0C,0x24,
  0xF3,0xA4};
 seq(c,right,sizeof(right));
 emit8(c,0x5F);emit8(c,0x5E);
 n35_io_frame_leave(c);
 const unsigned char result[]={0x4C,0x89,0xD0};
 seq(c,result,sizeof(result));
}
static void n44_store_main_stack_top(Compiler*c){
 /* main prologue after setting RBP; all active locals, arguments, evaluation
  * stack and nested function frames remain at addresses below main RBP. */
 const unsigned char op[]={0x48,0x89,0x2D};
 seq(c,op,sizeof(op));fix(c,F43_STACK_TOP,0);
}
static void n44_emit_gc_machine(Compiler*c){
 /* Windows x64 nonvolatile registers retained, return RAX=double freed bytes.
  * Register usage: R12=current allocation, R13=freed total, R14=main RBP,
  * R15=lowest scan address, RBX=previous survivor, RDI=next allocation. */
 const unsigned char pro[]={
  0x53,0x57,0x56,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x55
 };seq(c,pro,sizeof(pro));
 const unsigned char low[]={0x49,0x89,0xE7};seq(c,low,sizeof(low)); /* r15=rsp */
 const unsigned char top[]={0x4C,0x8B,0x35};seq(c,top,sizeof(top));
 fix(c,F43_STACK_TOP,0);
 const unsigned char head[]={0x4C,0x8B,0x25};seq(c,head,sizeof(head));
 fix(c,F43_HEAD,0);
 const unsigned char init[]={0x4D,0x31,0xED,0x48,0x31,0xDB};
 seq(c,init,sizeof(init)); /* r13=0; rbx=0 */
 const size_t list=c->n;
 const unsigned char test[]={0x4D,0x85,0xE4};
 seq(c,test,sizeof(test));
 size_t done=jcc(c,0x84);
 const unsigned char target[]={
  0x4D,0x8D,0x54,0x24,0x10 /* lea r10,[r12+16] */
 };seq(c,target,sizeof(target));
 emit8(c,0x49);emit8(c,0xBB);u64(c,UINT64_C(0x7ffb000000000000));
 const unsigned char tagged[]={0x4D,0x09,0xDA};seq(c,tagged,sizeof(tagged));
 const unsigned char startscan[]={0x4C,0x89,0xFE};
 seq(c,startscan,sizeof(startscan)); /* mov rsi,r15 */
 const size_t scan=c->n;
 const unsigned char bound[]={0x4C,0x39,0xF6};
 seq(c,bound,sizeof(bound)); /* cmp rsi,r14 */
 size_t unreachable=jcc(c,0x83); /* jae */
 const unsigned char fetch[]={
  0x48,0x8B,0x06, /* mov rax,[rsi] */
  0x4C,0x39,0xD0 /* cmp rax,r10 */
 };seq(c,fetch,sizeof(fetch));
 size_t reachable=jcc(c,0x84);
 const unsigned char step[]={0x48,0x83,0xC6,0x08};
 seq(c,step,sizeof(step));
 jmp(c,scan);
 /* Not referenced anywhere on the active stack: unlink and HeapFree. */
 rel(c,unreachable,c->n);
 const unsigned char next[]={
  0x49,0x8B,0x3C,0x24, /* mov rdi,[r12] */
  0x49,0x8B,0x4C,0x24,0x08, /* mov rcx,[r12+8] */
  0x49,0x01,0xCD, /* add r13,rcx */
  0x48,0x85,0xDB /* test rbx,rbx */
 };seq(c,next,sizeof(next));
 size_t hasprev=jcc(c,0x85);
 const unsigned char newhead[]={0x48,0x89,0x3D};
 seq(c,newhead,sizeof(newhead));fix(c,F43_HEAD,0);
 emit8(c,0xE9);size_t linked=c->n;u32(c,0);
 rel(c,hasprev,c->n);
 const unsigned char prev[]={0x48,0x89,0x3B};
 seq(c,prev,sizeof(prev)); /* [rbx]=rdi */
 rel(c,linked,c->n);
 /* Scratch WinAPI frame: [rsp+0x38] stores previous unaligned RSP. */
 const unsigned char api_frame[]={
  0x49,0x89,0xE3, /* mov r11,rsp */
  0x48,0x83,0xE4,0xF0, /* and rsp,-16 */
  0x48,0x83,0xEC,0x40, /* sub rsp,64 */
  0x4C,0x89,0x5C,0x24,0x38 /* [rsp+0x38]=r11 */
 };seq(c,api_frame,sizeof(api_frame));
 n3ir34_call(c,F36_GETHEAP);
 const unsigned char free_args[]={
  0x48,0x89,0xC1, /* rcx=heap */
  0x31,0xD2, /* edx=0 */
  0x4D,0x89,0xE0 /* r8=r12 */
 };seq(c,free_args,sizeof(free_args));
 n3ir34_call(c,F43_FREE);
 const unsigned char good[]={0x85,0xC0};
 seq(c,good,sizeof(good));failure(c,0x84);
 const unsigned char restore[]={
  0x48,0x8B,0x64,0x24,0x38, /* rsp=[rsp+0x38] */
  0x49,0x89,0xFC /* r12=rdi */
 };seq(c,restore,sizeof(restore));
 jmp(c,list);
 /* Reachable allocation: advance without changing list structure. */
 rel(c,reachable,c->n);
 const unsigned char live[]={
  0x4C,0x89,0xE3, /* rbx=r12 */
  0x4D,0x8B,0x24,0x24 /* r12=[r12] */
 };seq(c,live,sizeof(live));
 jmp(c,list);
 rel(c,done,c->n);
 const unsigned char loadused[]={0x4C,0x8B,0x15};
 seq(c,loadused,sizeof(loadused));fix(c,F36_USED,0);
 const unsigned char sub[]={0x4D,0x29,0xEA};
 seq(c,sub,sizeof(sub)); /* r10-=r13 */
 const unsigned char putused[]={0x4C,0x89,0x15};
 seq(c,putused,sizeof(putused));fix(c,F36_USED,0);
 const unsigned char freed[]={
  0x4C,0x89,0xE8, /* rax=r13 */
  0xF2,0x48,0x0F,0x2A,0xC0, /* cvtsi2sd xmm0,rax */
  0x66,0x48,0x0F,0x7E,0xC0 /* movq rax,xmm0 */
 };seq(c,freed,sizeof(freed));
 const unsigned char ep[]={
  0x5D,0x41,0x5F,0x41,0x5E,0x41,0x5D,0x41,0x5C,
  0x5E,0x5F,0x5B,0xC3
 };seq(c,ep,sizeof(ep));
}
#endif
