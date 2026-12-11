/* N3TIR57: temporary exact-address hash index for native PE64 GC.
 *
 * The allocation list is still the sole owner of heap objects.
 * At an explicit gc() safepoint we optionally build a dynamically
 * sized power-of-two open-addressed table (2x the allocation count,
 * eight bytes per entry) of raw allocation header pointers.
 * This table is allocated via GetProcessHeap/HeapAlloc, not charged to
 * memory_used(); it is freed at the end of gc(), before returning.
 *
 * Entries are never treated as tagged roots and are NEVER used after
 * the sweep. Lookup compares candidate+16 with a raw tagged payload
 * address, so false hash matches cannot retain or free the wrong object.
 * If allocation fails or heap has <4096 or >262144 objects, fall back to
 * the previous correct linear search. No new runtime dependencies.
 *
 * The GC owns 16 bytes on its own machine stack during the cycle:
 * [rsp+0] temporary table pointer or 0; [rsp+8] slot mask.
 * The GC's conservative root scan starts at the adjusted RSP.
 */
#ifndef NOD3_IR57_GC_INDEX_H
#define NOD3_IR57_GC_INDEX_H
#define N57_GC_INDEX_MIN_OBJECTS 4096u
#define N57_GC_INDEX_MAX_OBJECTS 262144u
static void n57_gc_index_prepare(Compiler*c){
 const unsigned char locals[]={
  0x48,0x83,0xEC,0x10, /* sub rsp,16 */
  0x48,0xC7,0x04,0x24,0,0,0,0, /* mov qword [rsp],0 */
  0x48,0xC7,0x44,0x24,0x08,0,0,0,0 /* mov qword [rsp+8],0 */
 };seq(c,locals,sizeof(locals));
 const unsigned char head[]={0x4C,0x8B,0x25};seq(c,head,sizeof(head));
 fix(c,F43_HEAD,0);
 const unsigned char zero[]={0x31,0xC0};seq(c,zero,sizeof(zero));
 const size_t counting=c->n;
 const unsigned char exists[]={0x4D,0x85,0xE4};seq(c,exists,sizeof(exists));
 size_t counted=jcc(c,0x84);
 const unsigned char step[]={
  0xFF,0xC0, /* inc eax */
  0x4D,0x8B,0x24,0x24 /* mov r12,[r12] */
 };seq(c,step,sizeof(step));
 jmp(c,counting);
 rel(c,counted,c->n);
 const unsigned char check_min[]={0x3D};seq(c,check_min,sizeof(check_min));
 u32(c,N57_GC_INDEX_MIN_OBJECTS);
 size_t too_few=jcc(c,0x82); /* jb */
 const unsigned char check_max[]={0x3D};seq(c,check_max,sizeof(check_max));
 u32(c,N57_GC_INDEX_MAX_OBJECTS);
 size_t too_many=jcc(c,0x87); /* ja */
 /* Compute smallest power-of-two slot count >=2*N and remember mask.
  * N<=262144 implies max table 524288*8=4 MiB, with load <= 0.5. */
 const unsigned char sizing[]={
  0x89,0xC1, /* mov ecx,eax */
  0x01,0xC9, /* add ecx,ecx */
  0xBA,0x01,0,0,0 /* mov edx,1 */
 };seq(c,sizing,sizeof(sizing));
 const size_t size_loop=c->n;
 const unsigned char cmp_slots[]={0x39,0xCA};seq(c,cmp_slots,sizeof(cmp_slots));
 size_t size_ready=jcc(c,0x83); /* jae */
 const unsigned char grow_slots[]={0xD1,0xE2};seq(c,grow_slots,sizeof(grow_slots));
 jmp(c,size_loop);
 rel(c,size_ready,c->n);
 const unsigned char mask_store[]={
  0x89,0x54,0x24,0x08, /* mov [rsp+8],edx */
  0xFF,0x4C,0x24,0x08 /* dec dword [rsp+8] */
 };seq(c,mask_store,sizeof(mask_store));
 /* HeapAlloc temporary scratch table, HEAP_ZERO_MEMORY.
  * Native WinAPI calls never expose this allocation to the GC list.
  * Failure is soft: the existing linear lookup remains available. */
 n35_io_frame_enter(c);
 n3ir34_call(c,F36_GETHEAP);
 const unsigned char args[]={
  0x48,0x89,0xC1, /* mov rcx,rax */
  0xBA,0x08,0,0,0, /* mov edx,8 (HEAP_ZERO_MEMORY) */
  0x44,0x8B,0x47,0x08, /* mov r8d,[rdi+8] slot mask */
  0x41,0xFF,0xC0, /* inc r8d -> slot count */
  0x49,0xC1,0xE0,0x03 /* shl r8,3 -> bytes */
 };seq(c,args,sizeof(args));
 n3ir34_call(c,F36_ALLOC);
 n35_io_frame_leave(c);
 const unsigned char saved[]={
  0x48,0x89,0x04,0x24, /* mov [rsp],rax */
  0x48,0x85,0xC0 /* test rax,rax */
 };seq(c,saved,sizeof(saved));
 size_t allocation_failed=jcc(c,0x84);
 const unsigned char table[]={0x48,0x89,0xC7};seq(c,table,sizeof(table));
 seq(c,head,sizeof(head));fix(c,F43_HEAD,0);
 const size_t outer=c->n;
 seq(c,exists,sizeof(exists));
 size_t built=jcc(c,0x84);
 const unsigned char hash[]={
  0x49,0x8D,0x44,0x24,0x10, /* lea rax,[r12+16]: payload key */
  0x48,0xC1,0xE8,0x04, /* shr rax,4 */
  0x4D,0x8D,0x54,0x24,0x10, /* lea r10,[r12+16] */
  0x49,0xC1,0xEA,0x14, /* shr r10,20 */
  0x4C,0x31,0xD0, /* xor rax,r10 */
  0x23,0x44,0x24,0x08 /* and eax,[rsp+8] slot mask */
 };seq(c,hash,sizeof(hash));
 const size_t probe=c->n;
 const unsigned char read[]={
  0x4C,0x8B,0x1C,0xC7, /* mov r11,[rdi+rax*8] */
  0x4D,0x85,0xDB /* test r11,r11 */
 };seq(c,read,sizeof(read));
 size_t found_empty=jcc(c,0x84);
 const unsigned char advance[]={
  0xFF,0xC0, /* inc eax */
  0x23,0x44,0x24,0x08 /* and eax,[rsp+8] */
 };seq(c,advance,sizeof(advance));
 jmp(c,probe);
 rel(c,found_empty,c->n);
 const unsigned char insert[]={
  0x4C,0x89,0x24,0xC7, /* mov [rdi+rax*8],r12 */
  0x4D,0x8B,0x24,0x24 /* mov r12,[r12] */
 };seq(c,insert,sizeof(insert));
 jmp(c,outer);
 rel(c,built,c->n);
 rel(c,allocation_failed,c->n);
 rel(c,too_few,c->n);
 rel(c,too_many,c->n);
}
static void n57_gc_find_managed(Compiler*c){
 /* Input R10=raw payload pointer, output RDI=matching allocation node,
  * or zero. R9,R10,R12,R13,RBX preserved. */
 const unsigned char index[]={
  0x48,0x8B,0x3C,0x24, /* mov rdi,[rsp] */
  0x48,0x85,0xFF /* test rdi,rdi */
 };seq(c,index,sizeof(index));
 size_t fallback=jcc(c,0x84);
 const unsigned char hash[]={
  0x4C,0x89,0xD0, /* mov rax,r10 */
  0x48,0xC1,0xE8,0x04, /* shr rax,4 */
  0x4C,0x89,0xD1, /* mov rcx,r10 */
  0x48,0xC1,0xE9,0x14, /* shr rcx,20 */
  0x48,0x31,0xC8, /* xor rax,rcx */
  0x23,0x44,0x24,0x08 /* and eax,[rsp+8] */
 };seq(c,hash,sizeof(hash));
 const size_t probing=c->n;
 const unsigned char slot[]={
  0x4C,0x8B,0x1C,0x24, /* mov r11,[rsp] */
  0x49,0x8B,0x3C,0xC3, /* mov rdi,[r11+rax*8] */
  0x48,0x85,0xFF /* test rdi,rdi */
 };seq(c,slot,sizeof(slot));
 size_t empty=jcc(c,0x84);
 const unsigned char equality[]={
  0x48,0x8D,0x4F,0x10, /* lea rcx,[rdi+16] */
  0x4C,0x39,0xD1 /* cmp rcx,r10 */
 };seq(c,equality,sizeof(equality));
 size_t match=jcc(c,0x84);
 const unsigned char next[]={
  0xFF,0xC0, /* inc eax */
  0x23,0x44,0x24,0x08 /* and eax,[rsp+8] */
 };seq(c,next,sizeof(next));
 jmp(c,probing);
 rel(c,match,c->n);
 emit8(c,0xE9);const size_t index_done=c->n;u32(c,0);
 rel(c,empty,c->n);
 const unsigned char absent[]={0x31,0xFF};seq(c,absent,sizeof(absent));
 emit8(c,0xE9);const size_t empty_done=c->n;u32(c,0);
 rel(c,fallback,c->n);
 const unsigned char head[]={0x48,0x8B,0x3D};seq(c,head,sizeof(head));
 fix(c,F43_HEAD,0);
 const size_t linear=c->n;
 const unsigned char test[]={0x48,0x85,0xFF};seq(c,test,sizeof(test));
 size_t not_found=jcc(c,0x84);
 const unsigned char cmp[]={
  0x48,0x8D,0x47,0x10, /* lea rax,[rdi+16] */
  0x4C,0x39,0xD0 /* cmp rax,r10 */
 };seq(c,cmp,sizeof(cmp));
 size_t equal=jcc(c,0x84);
 const unsigned char follow[]={0x48,0x8B,0x3F};
 seq(c,follow,sizeof(follow));
 jmp(c,linear);
 rel(c,not_found,c->n);
 /* RDI is already zero when an allocation was not found. */
 rel(c,equal,c->n);
 rel(c,index_done,c->n);
 rel(c,empty_done,c->n);
}
static void n57_gc_index_release(Compiler*c){
 const unsigned char load[]={
  0x48,0x8B,0x04,0x24, /* mov rax,[rsp] */
  0x48,0x85,0xC0 /* test rax,rax */
 };seq(c,load,sizeof(load));
 size_t no_table=jcc(c,0x84);
 n35_io_frame_enter(c);
 n3ir34_call(c,F36_GETHEAP);
 const unsigned char args[]={
  0x48,0x89,0xC1, /* mov rcx,rax */
  0x31,0xD2, /* xor edx,edx */
  0x4C,0x8B,0x07 /* mov r8,[rdi] original RSP table ptr */
 };seq(c,args,sizeof(args));
 n3ir34_call(c,F43_FREE);
 const unsigned char ok[]={0x85,0xC0};seq(c,ok,sizeof(ok));
 failure(c,0x84);
 n35_io_frame_leave(c);
 rel(c,no_table,c->n);
}
#endif
