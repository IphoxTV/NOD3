/* N3TIR53: Native print(list) / print(map) without a C runtime.
 * Emits General-compatible "<list:N>\n" and "<map:N>\n".
 * RAX is boxed collection. The decimal formatter constructs one temporary
 * length-prefixed Text object on the machine stack, then calls the existing
 * Win64 WriteFile-backed n35_print. No managed heap allocation or GC root
 * is created; the stable-root count is read in O(1). 96 stack bytes suffice
 * for "<list:1000000>" plus an 8-byte length header.
 */
#ifndef NOD3_IR53_COLLECTION_PRINT_H
#define NOD3_IR53_COLLECTION_PRINT_H
static void n53_print_collection_mode(Compiler*c,int is_map,int newline){
 if(is_map)n46_untag_map(c);
 else n45_untag_list(c);
 const unsigned char count[]={0x48,0x8B,0x80};
 seq(c,count,sizeof(count));
 u32(c,(uint32_t)(is_map?N51_MAP_TOTAL_OFFSET:N48_LIST_TOTAL_OFFSET));
 const unsigned char reserve[]={
  0x48,0x83,0xEC,0x60, /* sub rsp,96 */
  0x48,0x8D,0x7C,0x24,0x50, /* lea rdi,[rsp+80] */
  0xC6,0x07,0x3E, /* put '>' */
  0x48,0xFF,0xCF, /* dec rdi */
  0x41,0xBA,0x0A,0,0,0 /* mov r10d,10 */
 };seq(c,reserve,sizeof(reserve));
 const size_t digits=c->n;
 const unsigned char digit[]={
  0x31,0xD2, /* xor edx,edx */
  0x49,0xF7,0xF2, /* div r10 */
  0x80,0xC2,0x30, /* add dl,'0' */
  0x88,0x17, /* [rdi]=dl */
  0x48,0xFF,0xCF, /* dec rdi */
  0x48,0x85,0xC0 /* test rax,rax */
 };seq(c,digit,sizeof(digit));
 size_t more=jcc(c,0x85);rel(c,more,digits);
 const char*prefix=is_map?"<map:":"<list:";
 const size_t k=strlen(prefix);
 for(size_t i=k;i>0;i--){
  const unsigned char put[]={
   0xC6,0x07,(unsigned char)prefix[i-1],
   0x48,0xFF,0xCF
  };seq(c,put,sizeof(put));
 }
 const unsigned char header[]={
  0x48,0x8D,0x47,0x01, /* lea rax,[rdi+1]: first output byte */
  0x48,0x89,0xC1, /* mov rcx,rax */
  0x48,0x83,0xE9,0x08, /* sub rcx,8: text header address */
  0x48,0x8D,0x54,0x24,0x51, /* lea rdx,[rsp+81] */
  0x48,0x29,0xC2, /* sub rdx,rax = byte length */
  0x48,0x89,0x11, /* mov [rcx],rdx */
  0x48,0x89,0xC8 /* mov rax,rcx */
 };seq(c,header,sizeof(header));
 n35_io_frame_enter(c);
 if(newline)n35_print(c);
 else n35_print_without_newline(c);
 n35_io_frame_leave(c);
 const unsigned char done[]={0x48,0x83,0xC4,0x60};
 seq(c,done,sizeof(done));
}
static void n53_print_collection(Compiler*c,int is_map){
 n53_print_collection_mode(c,is_map,1);
}
#endif
