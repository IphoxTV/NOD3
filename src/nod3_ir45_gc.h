/* N3TIR56: conservative transitive mark/sweep for strings, growable
 * list/map segment chains, and nominal records. Heap header:
 * [next][charged_low32|nominal_id<<32|fn58|scanned59|record60|map61|list62|mark63].
 * Fn objects (closures) carry list62+fn58 and the list segment layout
 * [used=3][tagged_next][id,arity,env]: scanned like lists, but stack
 * roots match the 7fff fn tag, not the list tag.
 * scanned59 is an internal per-cycle state, not a new heap object kind.
 * It is set once per reachable allocation and cleared for all survivors
 * during sweep; the nominal type occupies only bits 32..39.
 * LIST/MAP segment payload [used_cells][tagged_next][boxed cells].
 * RECORD payload [field_count][boxed fields]. A linked segment is itself
 * a traceable managed object. The GC traverses the next slot as a root
 * and every occupied element; record fields are traversed unchanged.
 * Three phases ensure container-only roots never dangle:
 * 1) mark allocations directly referenced by stack word scan
 * 2) fixpoint propagation, scanning each reachable container at most
 *    once while tracing all nested tagged pointers
 * 3) unlink+HeapFree only objects unmarked after closure
 *
 * A non-moving conservative collector may retain dead objects when stale
 * stack values mimic live roots. Capacity and runtime are bounded. No
 * automatic collections and no claims of concurrent or generational GC.
 */
#ifndef NOD3_IR45_GC_H
#define NOD3_IR45_GC_H
static void n45_bt_mem(Compiler*c,int base,int bit,int operation){
 /* BT /4, BTS /5, BTR /6 on [r12+8] or [rdi+8]. */
 if(base==12){
  const unsigned char prefix[]={0x49,0x0F,0xBA};
  seq(c,prefix,sizeof(prefix));
  emit8(c,(unsigned char)(0x64+8*(operation-4)));
  emit8(c,0x24);emit8(c,0x08);
 }else{
  const unsigned char prefix[]={0x48,0x0F,0xBA};
  seq(c,prefix,sizeof(prefix));
  emit8(c,(unsigned char)(0x67+8*(operation-4)));
  emit8(c,0x08);
 }
 emit8(c,(unsigned char)bit);
}
static void n45_emit_gc_machine(Compiler*c){
 /* Nonvolatiles save/restore; R14 is upper stack bound (main RBP).
  * N3TIR57 additionally holds a 16-byte GC-local scratch frame. */
 const unsigned char pro[]={
  0x53,0x57,0x56,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x55
 };seq(c,pro,sizeof(pro));
 if(n3ir75_unwind_active){
  /* IR75/IR76 only: RBP becomes a stable frame pointer immediately
   * after all eight PUSH_NONVOL instructions. The existing GC scratch
   * sub rsp,16 and transient aligned WinAPI frames remain unchanged.
   * An exception during those dynamic stack adjustments can unwind
   * from RBP instead of relying on the current volatile RSP.
   * IR43 GC code bytes are unaffected.
   */
  const unsigned char fp[]={0x48,0x89,0xE5}; /* mov rbp,rsp */
  seq(c,fp,sizeof(fp));
 }
 n57_gc_index_prepare(c);
 const unsigned char low[]={0x49,0x89,0xE7};seq(c,low,sizeof(low)); /* r15=rsp */
 const unsigned char top[]={0x4C,0x8B,0x35};seq(c,top,sizeof(top));
 fix(c,F43_STACK_TOP,0);
 /* PHASE 1: mark direct stack roots per managed object. */
 const unsigned char head[]={0x4C,0x8B,0x25};seq(c,head,sizeof(head));
 fix(c,F43_HEAD,0);
 const size_t eachroot=c->n;
 const unsigned char tnode[]={0x4D,0x85,0xE4};seq(c,tnode,sizeof(tnode));
 size_t endroots=jcc(c,0x84);
 n45_bt_mem(c,12,58,4);
 size_t notfn=jcc(c,0x83); /* JNC -> not a fn object */
 emit8(c,0x49);emit8(c,0xBB);u64(c,N43_FN);
 emit8(c,0xE9);size_t fntypefinish=c->n;u32(c,0);
 rel(c,notfn,c->n);
 n45_bt_mem(c,12,60,4);
 size_t notrecord=jcc(c,0x83); /* JNC -> not a record */
 emit8(c,0x49);emit8(c,0xBB);u64(c,N43_RECORD);
 emit8(c,0xE9);size_t recordtypefinish=c->n;u32(c,0);
 rel(c,notrecord,c->n);
 n45_bt_mem(c,12,61,4);
 size_t notmap=jcc(c,0x83); /* JNC -> not a map */
 emit8(c,0x49);emit8(c,0xBB);u64(c,N43_MAP);
 emit8(c,0xE9);size_t maptypefinish=c->n;u32(c,0);
 rel(c,notmap,c->n);
 n45_bt_mem(c,12,62,4);
 size_t stringkind=jcc(c,0x83); /* JNC -> string */
 emit8(c,0x49);emit8(c,0xBB);u64(c,N43_LIST);
 emit8(c,0xE9);size_t typefinish=c->n;u32(c,0);
 rel(c,stringkind,c->n);
 emit8(c,0x49);emit8(c,0xBB);u64(c,N43_STR);
 rel(c,typefinish,c->n);
 rel(c,maptypefinish,c->n);
 rel(c,recordtypefinish,c->n);
 rel(c,fntypefinish,c->n);
 const unsigned char target[]={
  0x4D,0x8D,0x54,0x24,0x10, /* lea r10,[r12+16] */
  0x4D,0x09,0xDA /* or r10,r11 */
 };seq(c,target,sizeof(target));
 const unsigned char startscan[]={0x4C,0x89,0xFE};seq(c,startscan,sizeof(startscan));
 const size_t scan=c->n;
 const unsigned char cmp_end[]={0x4C,0x39,0xF6};seq(c,cmp_end,sizeof(cmp_end));
 size_t nextroot=jcc(c,0x83); /* jae */
 const unsigned char get[]={
  0x48,0x8B,0x06, /* mov rax,[rsi] */
  0x4C,0x39,0xD0 /* cmp rax,r10 */
 };seq(c,get,sizeof(get));
 size_t found=jcc(c,0x84);
 const unsigned char step[]={0x48,0x83,0xC6,0x08};seq(c,step,sizeof(step));
 jmp(c,scan);
 rel(c,found,c->n);
 n45_bt_mem(c,12,63,5); /* bts mark */
 rel(c,nextroot,c->n);
 const unsigned char nextnode[]={0x4D,0x8B,0x24,0x24};
 seq(c,nextnode,sizeof(nextnode));jmp(c,eachroot);
 rel(c,endroots,c->n);

 /* PHASE 2: closure along container cells, repeat while fresh marks
  * appear. Bit 59 marks objects already scanned within this collection:
  * each live container's cells are visited only once, irrespective of
  * graph depth or cycles. R13=changed, R12=node, RBX=index,
  * R10=boxed cell, RDI=candidate. All pointers must match an exact
  * managed allocation; no caller code or allocation in this phase. */
 const size_t repeat=c->n;
 const unsigned char init[]={
  0x4D,0x31,0xED, /* xor r13,r13 */
  0x4C,0x8B,0x25 /* mov r12,[rip+head] */
 };seq(c,init,sizeof(init));fix(c,F43_HEAD,0);
 const size_t current=c->n;
 seq(c,tnode,sizeof(tnode));
 size_t afterpass=jcc(c,0x84);
 n45_bt_mem(c,12,63,4);
 size_t next_container=jcc(c,0x83); /* jnc unmarked */
 n45_bt_mem(c,12,59,4);
 size_t already_scanned=jcc(c,0x82); /* jc: do not visit twice */
 n45_bt_mem(c,12,59,5); /* mark as scanned for this GC cycle */
 n45_bt_mem(c,12,62,4);
 size_t containerlist=jcc(c,0x82); /* jc -> list */
 n45_bt_mem(c,12,61,4);
 size_t containermap=jcc(c,0x82); /* jc -> map */
 n45_bt_mem(c,12,60,4);
 size_t skipstring=jcc(c,0x83); /* jnc -> string */
 rel(c,containerlist,c->n);
 rel(c,containermap,c->n);
 /* R9 = number of tagged cells scanned. Lists/maps also have a
  * tagged next-segment link at payload +8, and values after that.
  * Record values remain directly after the 8-byte count. */
 const unsigned char scanlen[]={0x4D,0x8B,0x4C,0x24,0x10};
 seq(c,scanlen,sizeof(scanlen)); /* mov r9,[r12+16] */
 /* N3TIR51 map entries store three 64-bit cells: tagged key,
  * tagged value, raw hash collision link. The raw link is ignored by
  * the tag filter; the tagged segment chain remains the GC owner. */
 n45_bt_mem(c,12,61,4); /* CF=1 on maps only */
 size_t notmap_cells=jcc(c,0x83);
 const unsigned char triple[]={0x4D,0x6B,0xC9,0x03};
 seq(c,triple,sizeof(triple)); /* imul r9,r9,3 */
 rel(c,notmap_cells,c->n);
 n45_bt_mem(c,12,60,4); /* CF=1 only for nominal records */
 size_t record=jcc(c,0x82);
 const unsigned char extra[]={0x49,0xFF,0xC1};seq(c,extra,sizeof(extra));
 rel(c,record,c->n);
 const unsigned char initidx[]={0x48,0x31,0xDB};seq(c,initidx,sizeof(initidx));
 const size_t item=c->n;
 const unsigned char bounds[]={0x4C,0x39,0xCB};
 seq(c,bounds,sizeof(bounds)); /* cmp rbx,r9 (scan cells) */
 size_t enditems=jcc(c,0x83);
 const unsigned char element[]={0x4D,0x8B,0x94,0xDC,0x18,0,0,0};
 seq(c,element,sizeof(element)); /* mov r10,[r12+rbx*8+24] */
 const unsigned char type[]={
  0x4C,0x89,0xD0, /* mov rax,r10 */
  0x48,0xC1,0xE8,0x30, /* shr rax,48 */
  0x3D,0xFB,0x7F,0,0 /* cmp eax,7ffb */
 };seq(c,type,sizeof(type));
 size_t element_candidate=jcc(c,0x84);
 const unsigned char cmp_list[]={0x3D,0xFC,0x7F,0,0};
 seq(c,cmp_list,sizeof(cmp_list));
 size_t element_list=jcc(c,0x84);
 const unsigned char cmp_map[]={0x3D,0xFD,0x7F,0,0};
 seq(c,cmp_map,sizeof(cmp_map));
 size_t element_map=jcc(c,0x84);
 const unsigned char cmp_rec[]={0x3D,0xFE,0x7F,0,0};
 seq(c,cmp_rec,sizeof(cmp_rec));
 size_t element_record=jcc(c,0x84);
 const unsigned char cmp_fn[]={0x3D,0xFF,0x7F,0,0};
 seq(c,cmp_fn,sizeof(cmp_fn));
 size_t nextitem_type=jcc(c,0x85);
 rel(c,element_candidate,c->n);
 rel(c,element_list,c->n);
 rel(c,element_map,c->n);
 rel(c,element_record,c->n);
 emit8(c,0x49);emit8(c,0xBB);u64(c,N43_LO48);
 const unsigned char untag[]={0x4D,0x21,0xDA};seq(c,untag,sizeof(untag));
 n57_gc_find_managed(c); /* RDI = exact target or zero */
 const unsigned char testchild[]={0x48,0x85,0xFF};
 seq(c,testchild,sizeof(testchild));
 size_t child_missing=jcc(c,0x84);
 n45_bt_mem(c,7,63,4);
 size_t already_marked=jcc(c,0x82); /* jc */
 n45_bt_mem(c,7,63,5);
 const unsigned char changed[]={0x41,0xBD,0x01,0,0,0};
 seq(c,changed,sizeof(changed));
 rel(c,already_marked,c->n);
 rel(c,child_missing,c->n);
 rel(c,nextitem_type,c->n);
 const unsigned char incidx[]={0x48,0xFF,0xC3};
 seq(c,incidx,sizeof(incidx));jmp(c,item);
 rel(c,enditems,c->n);
 rel(c,next_container,c->n);
 rel(c,already_scanned,c->n);
 rel(c,skipstring,c->n);
 seq(c,nextnode,sizeof(nextnode));jmp(c,current);
 rel(c,afterpass,c->n);
 const unsigned char again[]={0x4D,0x85,0xED};
 seq(c,again,sizeof(again));
 size_t stable=jcc(c,0x84);
 jmp(c,repeat);
 rel(c,stable,c->n);

 /* PHASE 3: unlink/free unmarked nodes. Size metadata carries flags in the
  * flags/nominal ID in upper32; only low32 counts as allocated bytes. */
 const unsigned char sweep_init[]={
  0x4C,0x8B,0x25 /* mov r12,[rip+head] */
 };seq(c,sweep_init,sizeof(sweep_init));fix(c,F43_HEAD,0);
 const unsigned char zero[]={
  0x48,0x31,0xDB, /* xor rbx,rbx: last survivor */
  0x4D,0x31,0xED /* xor r13,r13: freed charged bytes */
 };seq(c,zero,sizeof(zero));
 const size_t sweep=c->n;
 seq(c,tnode,sizeof(tnode));
 size_t done=jcc(c,0x84);
 n45_bt_mem(c,12,63,4);
 size_t survivor=jcc(c,0x82); /* jc */
 const unsigned char unlink[]={
  0x49,0x8B,0x3C,0x24, /* rdi=[r12] */
  0x49,0x8B,0x4C,0x24,0x08, /* rcx=[r12+8] */
  0x89,0xC9, /* mov ecx,ecx -> zero-extend low32 charged byte count */
  0x49,0x01,0xCD, /* add r13,rcx */
  0x48,0x85,0xDB /* test rbx,rbx */
 };seq(c,unlink,sizeof(unlink));
 size_t hasprev=jcc(c,0x85);
 const unsigned char newhead[]={0x48,0x89,0x3D};
 seq(c,newhead,sizeof(newhead));fix(c,F43_HEAD,0);
 emit8(c,0xE9);size_t joined=c->n;u32(c,0);
 rel(c,hasprev,c->n);
 const unsigned char prev[]={0x48,0x89,0x3B};seq(c,prev,sizeof(prev));
 rel(c,joined,c->n);
 const unsigned char callframe[]={
  0x49,0x89,0xE3, /* r11=rsp */
  0x48,0x83,0xE4,0xF0,
  0x48,0x83,0xEC,0x40,
  0x4C,0x89,0x5C,0x24,0x38
 };seq(c,callframe,sizeof(callframe));
 n3ir34_call(c,F36_GETHEAP);
 const unsigned char freeargs[]={
  0x48,0x89,0xC1,0x31,0xD2,0x4D,0x89,0xE0
 };seq(c,freeargs,sizeof(freeargs));
 n3ir34_call(c,F43_FREE);
 const unsigned char ok[]={0x85,0xC0};seq(c,ok,sizeof(ok));
 failure(c,0x84);
 const unsigned char restore[]={
  0x48,0x8B,0x64,0x24,0x38,
  0x49,0x89,0xFC
 };seq(c,restore,sizeof(restore));jmp(c,sweep);
 rel(c,survivor,c->n);
 n45_bt_mem(c,12,63,6); /* clear mark for next collection */
 n45_bt_mem(c,12,59,6); /* clear scanned so next GC can revisit */
 const unsigned char live[]={
  0x4C,0x89,0xE3, /* rbx=r12 */
  0x4D,0x8B,0x24,0x24 /* r12=[r12] */
 };seq(c,live,sizeof(live));jmp(c,sweep);
 rel(c,done,c->n);
 n57_gc_index_release(c);
 const unsigned char loadused[]={0x4C,0x8B,0x15};
 seq(c,loadused,sizeof(loadused));fix(c,F36_USED,0);
 const unsigned char sub[]={0x4D,0x29,0xEA};seq(c,sub,sizeof(sub));
 const unsigned char putused[]={0x4C,0x89,0x15};
 seq(c,putused,sizeof(putused));fix(c,F36_USED,0);
 const unsigned char output[]={
  0x4C,0x89,0xE8, /* rax=r13 */
  0xF2,0x48,0x0F,0x2A,0xC0, /* convert to double */
  0x66,0x48,0x0F,0x7E,0xC0
 };seq(c,output,sizeof(output));
 const unsigned char restore_gc_frame[]={
  0x48,0x83,0xC4,0x10 /* add rsp,16 */
 };seq(c,restore_gc_frame,sizeof(restore_gc_frame));
 const unsigned char ep[]={
  0x5D,0x41,0x5F,0x41,0x5E,0x41,0x5D,0x41,0x5C,
  0x5E,0x5F,0x5B,0xC3
 };seq(c,ep,sizeof(ep));
}
#endif
