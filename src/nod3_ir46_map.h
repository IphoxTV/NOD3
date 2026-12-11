/* N3TIR49: head-cached map total and tail. Each managed segment is
 * [used_cells:8][tagged_next:8][32 key/value pairs]
 * [tail_raw:8][total_pairs:8]. Only head cache fields are authoritative.
 * The tagged_next chain owns every segment and is traversed by GC;
 * tail_raw is a non-owning O(1) append hint. Lookup remains linear.
 */
#ifndef NOD3_IR46_MAP_H
#define NOD3_IR46_MAP_H
#define N46_MAP_CAPACITY 32
#define N49_MAP_TAIL_OFFSET (16+2*N46_MAP_CAPACITY*8)
#define N49_MAP_TOTAL_OFFSET (N49_MAP_TAIL_OFFSET+8)
#define N48_MAP_SEGMENT_BYTES (N49_MAP_TOTAL_OFFSET+8)
static void n46_untag_map(Compiler*c){
 n43_checked_tag(c,0x7ffd);
 emit8(c,0x49);emit8(c,0xBA);u64(c,N43_LO48);
 const unsigned char mask[]={0x4C,0x21,0xD0};
 seq(c,mask,sizeof(mask));
}
static void n48_alloc_map_segment(Compiler*c){
 movimm(c,(int64_t)N48_MAP_SEGMENT_BYTES);
 n35_io_frame_enter(c);n44_allocate(c);
 const unsigned char keep[]={0x49,0x89,0xC4};seq(c,keep,sizeof(keep));
 n35_io_frame_leave(c);
 emit8(c,0x49);emit8(c,0xBA);u64(c,N46_MAP_FLAG);
 const unsigned char kind[]={0x4D,0x09,0x54,0x24,0xF8};
 seq(c,kind,sizeof(kind));
 const unsigned char zero[]={0x49,0xC7,0x04,0x24,0,0,0,0};
 seq(c,zero,sizeof(zero));
 /* Set tail cache of every new segment to itself. Only the root cache
  * is updated after each insertion. */
 const unsigned char tail[]={0x4D,0x89,0xA4,0x24};
 seq(c,tail,sizeof(tail));u32(c,N49_MAP_TAIL_OFFSET);
}
static void n46_new_map(Compiler*c){
 n48_alloc_map_segment(c);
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
static void n48_map_search_local(Compiler*c){
 /* R12 = current segment, R9 = raw key.
  * Return RBX = found even cell index, or used_cells if missing. */
 const unsigned char init[]={0x48,0x31,0xDB};seq(c,init,sizeof(init));
 const size_t loop=c->n;
 const unsigned char bound[]={0x49,0x3B,0x1C,0x24};
 seq(c,bound,sizeof(bound));
 size_t done=jcc(c,0x83);
 const unsigned char load[]={0x4D,0x8B,0x5C,0xDC,0x10};
 seq(c,load,sizeof(load));
 emit8(c,0x49);emit8(c,0xBA);u64(c,N43_LO48);
 const unsigned char untag[]={0x4D,0x21,0xD3};
 seq(c,untag,sizeof(untag));
 const unsigned char lens[]={0x49,0x8B,0x0B,0x49,0x3B,0x09};
 seq(c,lens,sizeof(lens));
 size_t next=jcc(c,0x85);
 const unsigned char cmp[]={
  0x56,0x57,0x49,0x8D,0x73,0x08,0x49,0x8D,0x79,0x08,
  0xFC,0xF3,0xA6,0x5F,0x5E
 };seq(c,cmp,sizeof(cmp));
 size_t found=jcc(c,0x84);
 rel(c,next,c->n);
 const unsigned char inc[]={0x48,0x83,0xC3,0x02};
 seq(c,inc,sizeof(inc));jmp(c,loop);
 rel(c,found,c->n);
 rel(c,done,c->n);
}
static void n48_map_search(Compiler*c){
 /* Continue to the next segment until key is found or tail is reached. */
 const size_t segment=c->n;
 n48_map_search_local(c);
 const unsigned char match[]={0x49,0x3B,0x1C,0x24};
 seq(c,match,sizeof(match));
 size_t found=jcc(c,0x82);
 const unsigned char link[]={0x49,0x8B,0x44,0x24,0x08};
 seq(c,link,sizeof(link));
 const unsigned char test[]={0x48,0x85,0xC0};
 seq(c,test,sizeof(test));
 size_t tail=jcc(c,0x84);
 n46_untag_map(c);
 const unsigned char follow[]={0x49,0x89,0xC4};
 seq(c,follow,sizeof(follow));
 jmp(c,segment);
 rel(c,found,c->n);rel(c,tail,c->n);
}
static void n46_map_get(Compiler*c){
 emit8(c,0x58);n46_map_key(c);
 emit8(c,0x58);n46_map_receiver(c);
 n48_map_search(c);
 const unsigned char compare[]={0x49,0x3B,0x1C,0x24};
 seq(c,compare,sizeof(compare));
 size_t missing=jcc(c,0x83);
 const unsigned char load[]={0x49,0x8B,0x44,0xDC,0x18};
 seq(c,load,sizeof(load));
 emit8(c,0xE9);size_t done=c->n;u32(c,0);
 rel(c,missing,c->n);
 movimm(c,(int64_t)N43_NIL);
 rel(c,done,c->n);
 emit8(c,0x50);
}
static void n46_map_has(Compiler*c){
 emit8(c,0x58);n46_map_key(c);
 emit8(c,0x58);n46_map_receiver(c);
 n48_map_search(c);
 const unsigned char cmp[]={0x49,0x3B,0x1C,0x24};
 seq(c,cmp,sizeof(cmp));
 size_t absent=jcc(c,0x83);
 movimm(c,(int64_t)(N43_BOOL+1));
 emit8(c,0xE9);size_t done=c->n;u32(c,0);
 rel(c,absent,c->n);
 movimm(c,(int64_t)N43_BOOL);
 rel(c,done,c->n);
 emit8(c,0x50);
}
static void n46_map_set(Compiler*c){
 const unsigned char value[]={0x41,0x58};seq(c,value,sizeof(value));
 emit8(c,0x58);n46_map_key(c);
 emit8(c,0x58);n46_map_receiver(c);
 const unsigned char saved[]={0x41,0x54};seq(c,saved,sizeof(saved));
 /* Search all segments for an existing string key; do not make a second
  * entry for the same key even when it resides in an earlier segment. */
 n48_map_search(c);
 const unsigned char cmp[]={0x49,0x3B,0x1C,0x24};
 seq(c,cmp,sizeof(cmp));
 size_t existing=jcc(c,0x82);
 const unsigned char limit[]={0x48,0x81,0xFB};
 seq(c,limit,sizeof(limit));u32(c,2*N46_MAP_CAPACITY);
 size_t room=jcc(c,0x82);
 /* Save in-flight value, key and previous tail across HeapAlloc. */
 const unsigned char save[]={0x41,0x50,0x41,0x51,0x41,0x54};
 seq(c,save,sizeof(save));
 n48_alloc_map_segment(c);
 const unsigned char newtag[]={0x4C,0x89,0xE0};
 seq(c,newtag,sizeof(newtag));n43_or_tag(c,N43_MAP);
 const unsigned char restore[]={
  0x41,0x5B, /* pop previous tail segment into r11 */
  0x49,0x89,0x43,0x08, /* previous->next = new tagged segment */
  0x41,0x59, /* pop raw string key */
  0x41,0x58, /* pop tagged new value */
  0x48,0x31,0xDB /* index zero in newly allocated segment */
 };seq(c,restore,sizeof(restore));
 rel(c,room,c->n);
 const unsigned char key[]={0x4C,0x89,0xC8};
 seq(c,key,sizeof(key));n43_or_tag(c,N43_STR);
 const unsigned char write_key[]={0x49,0x89,0x44,0xDC,0x10};
 seq(c,write_key,sizeof(write_key));
 const unsigned char inc[]={0x49,0x83,0x04,0x24,0x02};
 seq(c,inc,sizeof(inc)); /* segment occupied cells += 2 */
 /* A new distinct key increments the head's total pair count.
  * It also refreshes the O(1) tail cache with the current segment.
  * The tagged_next chain remains authoritative for GC reachability. */
 const unsigned char root[]={
  0x48,0x8B,0x04,0x24, /* mov rax,[rsp]: raw root */
  0x4C,0x89,0xA0 /* mov [rax+disp32],r12 */
 };seq(c,root,sizeof(root));u32(c,N49_MAP_TAIL_OFFSET);
 const unsigned char total[]={0x48,0xFF,0x80};
 seq(c,total,sizeof(total));u32(c,N49_MAP_TOTAL_OFFSET);
 rel(c,existing,c->n);
 const unsigned char write_value[]={0x4D,0x89,0x44,0xDC,0x18};
 seq(c,write_value,sizeof(write_value));
 emit8(c,0x58); /* original root, saved as raw pointer */
 n43_or_tag(c,N43_MAP);emit8(c,0x50);
}
static void n46_map_len(Compiler*c){
 /* O(1) total pair count in the stable root, not a segment scan. */
 n46_untag_map(c);
 const unsigned char count[]={0x48,0x8B,0x80};
 seq(c,count,sizeof(count));u32(c,N49_MAP_TOTAL_OFFSET);
 const unsigned char convert[]={
  0xF2,0x48,0x0F,0x2A,0xC0,
  0x66,0x48,0x0F,0x7E,0xC0
 };seq(c,convert,sizeof(convert));
}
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
