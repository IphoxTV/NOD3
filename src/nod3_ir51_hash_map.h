/* N3TIR51: native indexed maps for direct Windows PE64.
 *
 * A map is a stable, non-moving GC-managed linked segment chain.
 * Each segment payload:
 *   [used_entries:8][tagged_next:8][32 triples: key_tagged,value_tagged,next_raw]
 *   [tail_raw:8][total_pairs:8]
 * The initial/root segment alone has 256 additional raw bucket pointers.
 * Bucket heads point to key cells in existing segments; collision chains
 * traverse raw next pointers at key_slot+16. All cells are stable for life
 * of the map. Exact key equality is length+byte comparison after hashing.
 *
 * Hash is a 32-bit DJB2 reduction of the raw UTF-8 bytes, masked to 256
 * buckets. This is a bounded, non-cryptographic index, not a full
 * dynamically rehashed table: worst-case lookup is still O(n). Typical
 * lookup avoids the historical full scan of all map entries. The index
 * is non-owning. The tagged_next chain alone owns/marks all segments.
 * GC must scan 3*used_entries tagged/raw cells, plus tagged_next; raw
 * collision pointers cannot produce tagged references and are ignored.
 * No external allocator/linker, and no new third-party dependencies.
 */
#ifndef NOD3_IR51_HASH_MAP_H
#define NOD3_IR51_HASH_MAP_H
#define N46_MAP_CAPACITY 32
#define N51_MAP_BUCKETS 256u
#define N51_MAP_ENTRY_STRIDE 24u
#define N51_MAP_TAIL_OFFSET (16+N46_MAP_CAPACITY*N51_MAP_ENTRY_STRIDE)
#define N51_MAP_TOTAL_OFFSET (N51_MAP_TAIL_OFFSET+8)
#define N51_MAP_BUCKET_OFFSET (N51_MAP_TOTAL_OFFSET+8)
#define N51_MAP_SEGMENT_BYTES N51_MAP_BUCKET_OFFSET
#define N51_MAP_ROOT_BYTES (N51_MAP_SEGMENT_BYTES+N51_MAP_BUCKETS*8u)
#define N51_MAP_MAX_ENTRIES 1000000u

static void n46_untag_map(Compiler*c){
 n43_checked_tag(c,0x7ffd);
 emit8(c,0x49);emit8(c,0xBA);u64(c,N43_LO48);
 const unsigned char mask[]={0x4C,0x21,0xD0};
 seq(c,mask,sizeof(mask));
}
static void n51_alloc_map_segment(Compiler*c,int is_root){
 movimm(c,(int64_t)(is_root?N51_MAP_ROOT_BYTES:N51_MAP_SEGMENT_BYTES));
 n35_io_frame_enter(c);n44_allocate(c);
 const unsigned char keep[]={0x49,0x89,0xC4};seq(c,keep,sizeof(keep));
 n35_io_frame_leave(c);
 emit8(c,0x49);emit8(c,0xBA);u64(c,N46_MAP_FLAG);
 const unsigned char kind[]={0x4D,0x09,0x54,0x24,0xF8};
 seq(c,kind,sizeof(kind));
 const unsigned char zero[]={0x49,0xC7,0x04,0x24,0,0,0,0};
 seq(c,zero,sizeof(zero));
 const unsigned char tail[]={0x4D,0x89,0xA4,0x24};
 seq(c,tail,sizeof(tail));u32(c,N51_MAP_TAIL_OFFSET);
 /* All entries, links, counters and root buckets are zeroed by HeapAlloc. */
}
static void n46_new_map(Compiler*c){
 n51_alloc_map_segment(c,1);
 const unsigned char result[]={0x4C,0x89,0xE0};
 seq(c,result,sizeof(result));n43_or_tag(c,N43_MAP);emit8(c,0x50);
}
static void n46_map_key(Compiler*c){
 n43_untag_string(c);
 const unsigned char remember[]={0x49,0x89,0xC1};
 seq(c,remember,sizeof(remember));
}
static void n46_map_receiver(Compiler*c){
 n46_untag_map(c);
 const unsigned char remember[]={0x49,0x89,0xC4};
 seq(c,remember,sizeof(remember));
}
static void n51_hash_key(Compiler*c){
 /* R9=raw length-prefixed key; RBX=hash bucket [0,255].
  * Clobbers RAX,RCX; R8 (new value),R9 (key),R12 (root) stay intact. */
 const unsigned char init[]={0xBB,0x05,0x15,0,0,0x48,0x31,0xC9};
 seq(c,init,sizeof(init)); /* mov ebx,5381; xor rcx,rcx */
 const size_t loop=c->n;
 const unsigned char bound[]={0x49,0x3B,0x09};seq(c,bound,sizeof(bound));
 size_t done=jcc(c,0x83); /* jae: read exactly length bytes */
 const unsigned char byte[]={
  0x41,0x0F,0xB6,0x44,0x09,0x08, /* movzx eax,[r9+rcx+8] */
  0x6B,0xDB,0x21, /* imul ebx,ebx,33 (32-bit wrapping) */
  0x01,0xC3, /* add ebx,eax */
  0x48,0xFF,0xC1 /* inc rcx */
 };seq(c,byte,sizeof(byte));
 jmp(c,loop);
 rel(c,done,c->n);
 const unsigned char bucket[]={0x81,0xE3};seq(c,bucket,sizeof(bucket));
 u32(c,N51_MAP_BUCKETS-1u);
}
static void n51_map_find(Compiler*c){
 /* R12=root, R9=raw key. Output R11=key-cell pointer or zero.
  * RBX is bucket index for a subsequent insertion. Every match compares
  * complete strings; hash collisions NEVER determine equality alone. */
 n51_hash_key(c);
 const unsigned char head[]={0x4D,0x8B,0x9C,0xDC};
 seq(c,head,sizeof(head));u32(c,N51_MAP_BUCKET_OFFSET);
 const size_t entry=c->n;
 const unsigned char test[]={0x4D,0x85,0xDB};seq(c,test,sizeof(test));
 size_t missing=jcc(c,0x84);
 const unsigned char load[]={
  0x49,0x8B,0x03, /* mov rax,[r11] = boxed key */
 };seq(c,load,sizeof(load));
 emit8(c,0x49);emit8(c,0xBA);u64(c,N43_LO48);
 const unsigned char untag[]={0x4C,0x21,0xD0};seq(c,untag,sizeof(untag));
 const unsigned char compare_len[]={
  0x48,0x8B,0x08, /* mov rcx,[rax] */
  0x49,0x3B,0x09 /* cmp rcx,[r9] */
 };seq(c,compare_len,sizeof(compare_len));
 size_t next=jcc(c,0x85);
 const unsigned char compare_bytes[]={
  0x56,0x57, /* preserve rsi/rdi (repe cmpsb) */
  0x48,0x8D,0x70,0x08, /* lea rsi,[rax+8] */
  0x49,0x8D,0x79,0x08, /* lea rdi,[r9+8] */
  0xFC,0xF3,0xA6, /* cld; repe cmpsb */
  0x5F,0x5E /* restore rdi,rsi; condition flags preserved */
 };seq(c,compare_bytes,sizeof(compare_bytes));
 size_t found=jcc(c,0x84);
 rel(c,next,c->n);
 const unsigned char link[]={0x4D,0x8B,0x5B,0x10};
 seq(c,link,sizeof(link)); /* r11=[keyslot+16] */
 jmp(c,entry);
 rel(c,found,c->n);
 rel(c,missing,c->n);
}
static void n46_map_get(Compiler*c){
 emit8(c,0x58);n46_map_key(c);
 emit8(c,0x58);n46_map_receiver(c);
 n51_map_find(c);
 const unsigned char check[]={0x4D,0x85,0xDB};seq(c,check,sizeof(check));
 size_t missing=jcc(c,0x84);
 const unsigned char value[]={0x49,0x8B,0x43,0x08};
 seq(c,value,sizeof(value)); /* mov rax,[keyslot+8] */
 emit8(c,0xE9);size_t done=c->n;u32(c,0);
 rel(c,missing,c->n);
 movimm(c,(int64_t)N43_NIL);
 rel(c,done,c->n);emit8(c,0x50);
}
static void n46_map_has(Compiler*c){
 emit8(c,0x58);n46_map_key(c);
 emit8(c,0x58);n46_map_receiver(c);
 n51_map_find(c);
 const unsigned char check[]={0x4D,0x85,0xDB};seq(c,check,sizeof(check));
 size_t absent=jcc(c,0x84);
 movimm(c,(int64_t)(N43_BOOL+1u));
 emit8(c,0xE9);size_t done=c->n;u32(c,0);
 rel(c,absent,c->n);movimm(c,(int64_t)N43_BOOL);
 rel(c,done,c->n);emit8(c,0x50);
}
static void n46_map_set(Compiler*c){
 /* Input stack [...,root,key,value], output [...,original boxed map].
  * Key is compared by content. Collision index never points to an
  * unowned allocation: the segmented GC-marked chain keeps it alive. */
 const unsigned char popval[]={0x41,0x58};
 seq(c,popval,sizeof(popval)); /* pop r8 = value */
 emit8(c,0x58);n46_map_key(c); /* pop key, R9=raw */
 emit8(c,0x58);n46_map_receiver(c); /* pop map, R12=root */
 emit8(c,0x41);emit8(c,0x54); /* save raw root for return */
 n51_map_find(c);
 const unsigned char exists[]={0x4D,0x85,0xDB};
 seq(c,exists,sizeof(exists));
 size_t overwrite=jcc(c,0x85);
 /* Absent key: cap total to General's 1,000,000 entries; fail closed. */
 const unsigned char limit[]={0x49,0x81,0xBC,0x24};
 seq(c,limit,sizeof(limit));u32(c,N51_MAP_TOTAL_OFFSET);
 u32(c,N51_MAP_MAX_ENTRIES);
 failure(c,0x83); /* jae */
 const unsigned char tail[]={0x4D,0x8B,0x9C,0x24};
 seq(c,tail,sizeof(tail));u32(c,N51_MAP_TAIL_OFFSET);
 const unsigned char used[]={
  0x49,0x83,0x3B,(unsigned char)N46_MAP_CAPACITY
 };seq(c,used,sizeof(used));
 size_t room=jcc(c,0x82);
 /* Preserve all pending input across the Windows HeapAlloc API call. */
 const unsigned char save[]={
  0x41,0x50, /* push r8 */
  0x41,0x51, /* push r9 */
  0x53, /* push rbx */
  0x41,0x53, /* push old tail r11 */
  0x41,0x54 /* push root r12 */
 };seq(c,save,sizeof(save));
 n51_alloc_map_segment(c,0); /* new raw segment R12 */
 const unsigned char tagged[]={0x4C,0x89,0xE0};
 seq(c,tagged,sizeof(tagged));n43_or_tag(c,N43_MAP);
 const unsigned char restore[]={
  0x41,0x5A, /* pop r10 = root */
  0x41,0x5B, /* pop r11 = old tail */
  0x49,0x89,0x43,0x08, /* old tail->next = tagged new segment */
  0x4D,0x89,0xA2 /* root->cached_tail = new raw segment */
 };seq(c,restore,sizeof(restore));u32(c,N51_MAP_TAIL_OFFSET);
 const unsigned char current[]={
  0x4D,0x89,0xE3, /* mov r11,r12 (new tail) */
  0x4D,0x89,0xD4, /* mov r12,r10 (restore root) */
  0x5B, /* pop rbx (bucket index) */
  0x41,0x59, /* pop r9 (raw key) */
  0x41,0x58 /* pop r8 (boxed value) */
 };seq(c,current,sizeof(current));
 rel(c,room,c->n);
 /* R11=tail, R12=root, R9=key, R8=value, RBX=bucket. */
 const unsigned char index[]={
  0x4D,0x8B,0x13, /* mov r10,[r11] entries occupied */
  0x4D,0x6B,0xD2,0x18, /* imul r10,r10,24 */
  0x4F,0x8D,0x5C,0x13,0x10 /* lea r11,[r11+r10+16] */
 };seq(c,index,sizeof(index));
 const unsigned char key[]={0x4C,0x89,0xC8};
 seq(c,key,sizeof(key));n43_or_tag(c,N43_STR);
 const unsigned char put[]={
  0x49,0x89,0x03, /* [keyslot]=tagged key */
  0x4D,0x89,0x43,0x08 /* [keyslot+8]=boxed value */
 };seq(c,put,sizeof(put));
 const unsigned char bucket_head[]={0x4D,0x8B,0x94,0xDC};
 seq(c,bucket_head,sizeof(bucket_head));u32(c,N51_MAP_BUCKET_OFFSET);
 const unsigned char chain[]={
  0x4D,0x89,0x53,0x10, /* [keyslot+16]=previous bucket head */
  0x4D,0x89,0x9C,0xDC /* [root+bucket*8+off]=keyslot */
 };seq(c,chain,sizeof(chain));u32(c,N51_MAP_BUCKET_OFFSET);
 const unsigned char inc[]={
  0x4D,0x8B,0x94,0x24 /* r10=root->cached_tail */
 };seq(c,inc,sizeof(inc));u32(c,N51_MAP_TAIL_OFFSET);
 const unsigned char counts[]={
  0x49,0xFF,0x02, /* ++tail->used_entries */
  0x49,0xFF,0x84,0x24 /* ++root->total_pairs */
 };seq(c,counts,sizeof(counts));u32(c,N51_MAP_TOTAL_OFFSET);
 emit8(c,0xE9);size_t finish=c->n;u32(c,0);
 rel(c,overwrite,c->n);
 const unsigned char update[]={0x4D,0x89,0x43,0x08};
 seq(c,update,sizeof(update));
 rel(c,finish,c->n);
 emit8(c,0x58); /* original raw root pointer */
 n43_or_tag(c,N43_MAP);emit8(c,0x50);
}
static void n46_map_len(Compiler*c){
 n46_untag_map(c);
 const unsigned char load[]={0x48,0x8B,0x80};
 seq(c,load,sizeof(load));u32(c,N51_MAP_TOTAL_OFFSET);
 const unsigned char convert[]={
  0xF2,0x48,0x0F,0x2A,0xC0,
  0x66,0x48,0x0F,0x7E,0xC0
 };seq(c,convert,sizeof(convert));
}
/* Common dynamic get/set/len dispatch preserved from N3TIR49. */
static void n46_dispatch_get(Compiler*c){
 const unsigned char peek[]={0x48,0x8B,0x44,0x24,0x08,
  0x48,0xC1,0xE8,0x30,0x3D,0xFD,0x7F,0,0};
 seq(c,peek,sizeof(peek));
 size_t map=jcc(c,0x84);
 n45_list_get(c);
 emit8(c,0xE9);size_t done=c->n;u32(c,0);
 rel(c,map,c->n);n46_map_get(c);rel(c,done,c->n);
}
static void n46_dispatch_set(Compiler*c){
 const unsigned char peek[]={0x48,0x8B,0x44,0x24,0x10,
  0x48,0xC1,0xE8,0x30,0x3D,0xFD,0x7F,0,0};
 seq(c,peek,sizeof(peek));
 size_t map=jcc(c,0x84);
 n45_list_set(c);
 emit8(c,0xE9);size_t done=c->n;u32(c,0);
 rel(c,map,c->n);n46_map_set(c);rel(c,done,c->n);
}
static void n46_dispatch_len(Compiler*c){
 const unsigned char type[]={
  0x49,0x89,0xC2,0x49,0xC1,0xEA,0x30,
  0x41,0x81,0xFA,0xFD,0x7F,0,0
 };seq(c,type,sizeof(type));
 size_t map=jcc(c,0x84);
 const unsigned char list[]={0x41,0x81,0xFA,0xFC,0x7F,0,0};
 seq(c,list,sizeof(list));
 size_t islist=jcc(c,0x84);
 n43_untag_string(c);
 const unsigned char text_len[]={
  0x48,0x8B,0x00,0xF2,0x48,0x0F,0x2A,0xC0,
  0x66,0x48,0x0F,0x7E,0xC0
 };seq(c,text_len,sizeof(text_len));
 emit8(c,0xE9);size_t done_str=c->n;u32(c,0);
 rel(c,islist,c->n);n45_list_len(c);
 emit8(c,0xE9);size_t done_list=c->n;u32(c,0);
 rel(c,map,c->n);n46_map_len(c);
 rel(c,done_str,c->n);rel(c,done_list,c->n);
}
#endif
