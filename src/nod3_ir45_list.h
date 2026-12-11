/* N3TIR49: O(1) list append and length with stable-identity head.
 * Each GC-managed segment: [used:8][tagged_next:8][128 tagged cells]
 * [tail_raw:8][total_length:8]. Only the head's metadata is consulted.
 * Tail is a non-owning raw cache: the tagged_next chain owns every segment
 * and is the sole GC tracing path. No moving pointers or external memory.
 */
#ifndef NOD3_IR45_LIST_H
#define NOD3_IR45_LIST_H
#define N48_LIST_TAIL_OFFSET (16+N45_LIST_CAPACITY*8)
#define N48_LIST_TOTAL_OFFSET (N48_LIST_TAIL_OFFSET+8)
#define N48_LIST_SEGMENT_BYTES (N48_LIST_TOTAL_OFFSET+8)
#define N49_LIST_MAX_ELEMENTS 1000000u
static void n45_untag_list(Compiler*c){
 n43_checked_tag(c,0x7ffc);
 emit8(c,0x49);emit8(c,0xBA);u64(c,N43_LO48);
 const unsigned char mask[]={0x4C,0x21,0xD0};seq(c,mask,sizeof(mask));
}
static void n48_alloc_list_segment(Compiler*c){
 movimm(c,(int64_t)N48_LIST_SEGMENT_BYTES);
 n35_io_frame_enter(c);n44_allocate(c);
 const unsigned char keep[]={0x49,0x89,0xC4};seq(c,keep,sizeof(keep));
 n35_io_frame_leave(c);
 emit8(c,0x49);emit8(c,0xBA);u64(c,N45_LIST_FLAG);
 const unsigned char kind[]={0x4D,0x09,0x54,0x24,0xF8};
 seq(c,kind,sizeof(kind));
 const unsigned char zero[]={0x49,0xC7,0x04,0x24,0,0,0,0};
 seq(c,zero,sizeof(zero));
 /* Every newly allocated segment initializes its tail cache to self.
  * Only the head segment will have its tail cache updated as it grows. */
 const unsigned char tail[]={0x4D,0x89,0xA4,0x24};
 seq(c,tail,sizeof(tail));u32(c,N48_LIST_TAIL_OFFSET);
}
static void n45_new_list(Compiler*c,int argc){
 if(argc<0||argc>GP_MAXARGS||argc>N45_LIST_CAPACITY){
  bad(c,"list constructor arguments exceed segment capacity");return;
 }
 n48_alloc_list_segment(c);
 const unsigned char length[]={0x49,0xC7,0x04,0x24};
 seq(c,length,sizeof(length));u32(c,(uint32_t)argc);
 const unsigned char total[]={0x49,0xC7,0x84,0x24};
 seq(c,total,sizeof(total));u32(c,N48_LIST_TOTAL_OFFSET);
 u32(c,(uint32_t)argc);
 for(int i=argc-1;i>=0;i--){
  emit8(c,0x58);
  const unsigned char element[]={0x49,0x89,0x84,0x24};
  seq(c,element,sizeof(element));u32(c,(uint32_t)(16+i*8));
 }
 const unsigned char result[]={0x4C,0x89,0xE0};
 seq(c,result,sizeof(result));n43_or_tag(c,N43_LIST);emit8(c,0x50);
}
static void n45_checked_index(Compiler*c){
 n42_to_signed_integer(c);
 const unsigned char save[]={0x48,0x89,0xC3};seq(c,save,sizeof(save));
}
static void n48_list_find_index(Compiler*c){
 const size_t loop=c->n;
 const unsigned char cmp[]={0x49,0x3B,0x1B};seq(c,cmp,sizeof(cmp));
 size_t found=jcc(c,0x82);
 const unsigned char sub[]={0x49,0x2B,0x1B};seq(c,sub,sizeof(sub));
 const unsigned char link[]={0x49,0x8B,0x43,0x08};seq(c,link,sizeof(link));
 const unsigned char test[]={0x48,0x85,0xC0};seq(c,test,sizeof(test));
 failure(c,0x84);
 n45_untag_list(c);
 const unsigned char next[]={0x49,0x89,0xC3};seq(c,next,sizeof(next));
 jmp(c,loop);
 rel(c,found,c->n);
}
static void n45_list_get(Compiler*c){
 emit8(c,0x58);n45_checked_index(c);
 emit8(c,0x58);n45_untag_list(c);
 const unsigned char raw[]={0x49,0x89,0xC3};seq(c,raw,sizeof(raw));
 n48_list_find_index(c);
 const unsigned char load[]={0x49,0x8B,0x84,0xDB,0x10,0,0,0};
 seq(c,load,sizeof(load));emit8(c,0x50);
}
static void n45_list_push(Compiler*c){
 /* Inflight value R8 remains on CPU register and, on allocation,
  * is also saved on the machine stack. The stable root is saved on stack.
  * Look up the cached tail in O(1), not via the tagged segment chain. */
 const unsigned char popval[]={0x41,0x58};seq(c,popval,sizeof(popval));
 emit8(c,0x58);n45_untag_list(c);
 const unsigned char capcheck[]={0x48,0x81,0xB8};
 seq(c,capcheck,sizeof(capcheck));u32(c,N48_LIST_TOTAL_OFFSET);
 u32(c,N49_LIST_MAX_ELEMENTS);
 failure(c,0x83); /* jae: historical General list length cap */
 emit8(c,0x50); /* stack holds stable raw root pointer */
 const unsigned char tail[]={0x4C,0x8B,0x98};
 seq(c,tail,sizeof(tail));u32(c,N48_LIST_TAIL_OFFSET);
 const unsigned char len[]={0x4D,0x8B,0x13};seq(c,len,sizeof(len));
 const unsigned char cmp[]={0x49,0x81,0xFA};seq(c,cmp,sizeof(cmp));
 u32(c,N45_LIST_CAPACITY);
 size_t room=jcc(c,0x82);
 /* Head and value survive the WinAPI call. Saved R11 is the old tail. */
 const unsigned char save[]={0x41,0x50,0x41,0x53};
 seq(c,save,sizeof(save));
 n48_alloc_list_segment(c);
 const unsigned char newtag[]={0x4C,0x89,0xE0};
 seq(c,newtag,sizeof(newtag));n43_or_tag(c,N43_LIST);
 const unsigned char restore[]={
  0x41,0x5B, /* pop old tail into R11 */
  0x49,0x89,0x43,0x08, /* old tail tagged_next=new tagged segment */
  0x41,0x58, /* pop original value */
  0x4D,0x89,0xE3 /* current tail=R12 new segment */
 };seq(c,restore,sizeof(restore));
 rel(c,room,c->n);
 const unsigned char getlen[]={0x4D,0x8B,0x13};seq(c,getlen,sizeof(getlen));
 const unsigned char put[]={0x4F,0x89,0x84,0xD3,0x10,0,0,0};
 seq(c,put,sizeof(put));
 const unsigned char inc[]={0x49,0xFF,0x03};seq(c,inc,sizeof(inc));
 /* Update the root's two cache slots after the value is stored.
  * [rsp] is root raw ptr; R11 is current (possibly new) segment. */
 const unsigned char root[]={
  0x48,0x8B,0x04,0x24, /* mov rax,[rsp] */
  0x4C,0x89,0x98 /* mov [rax+disp32],r11 */
 };seq(c,root,sizeof(root));u32(c,N48_LIST_TAIL_OFFSET);
 const unsigned char total[]={0x48,0xFF,0x80};
 seq(c,total,sizeof(total));u32(c,N48_LIST_TOTAL_OFFSET);
 emit8(c,0x58); /* return original head, still stable */
 n43_or_tag(c,N43_LIST);emit8(c,0x50);
}
static void n45_list_set(Compiler*c){
 const unsigned char value[]={0x41,0x58};seq(c,value,sizeof(value));
 emit8(c,0x58);n45_checked_index(c);
 emit8(c,0x58);n45_untag_list(c);
 const unsigned char ptr[]={0x49,0x89,0xC3};seq(c,ptr,sizeof(ptr));
 const unsigned char saved[]={0x41,0x53};seq(c,saved,sizeof(saved));
 n48_list_find_index(c);
 const unsigned char store[]={0x4D,0x89,0x84,0xDB,0x10,0,0,0};
 seq(c,store,sizeof(store));
 emit8(c,0x58);
 n43_or_tag(c,N43_LIST);emit8(c,0x50);
}
static void n45_list_len(Compiler*c){
 /* Direct head cached total; no segment traversal. */
 n45_untag_list(c);
 const unsigned char load[]={0x48,0x8B,0x80};
 seq(c,load,sizeof(load));u32(c,N48_LIST_TOTAL_OFFSET);
 const unsigned char convert[]={
  0xF2,0x48,0x0F,0x2A,0xC0,
  0x66,0x48,0x0F,0x7E,0xC0
 };seq(c,convert,sizeof(convert));
}
#endif
