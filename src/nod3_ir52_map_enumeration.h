/* N3TIR52: native General-compatible keys(map) for direct PE64.
 * Returns a GC-managed growable list of boxed string keys in insertion
 * order, not hash bucket order. Map segments store triples:
 * (key_tagged,value_tagged,collision_link_raw) per entry.
 * No new allocator: existing list append and managed GC track returned list.
 * Preserve caller R13/R14; no collection can occur during allocation.
 */
#ifndef NOD3_IR52_MAP_ENUMERATION_H
#define NOD3_IR52_MAP_ENUMERATION_H
static void n52_map_enumerate(Compiler*c){
 emit8(c,0x58); /* pop boxed map */
 n46_map_receiver(c); /* R12=raw map root, validated tag */
 const unsigned char setup[]={
  0x41,0x55, /* push r13 */
  0x41,0x56, /* push r14 */
  0x4D,0x89,0xE5, /* mov r13,r12: map segment cursor */
  0x4D,0x31,0xF6, /* xor r14,r14: entry index */
  0x41,0x54 /* push r12: original root */
 };seq(c,setup,sizeof(setup));
 n45_new_list(c,0); /* pushes a tagged list */
 const size_t entry=c->n;
 const unsigned char compare[]={0x4D,0x3B,0x75,0x00};
 seq(c,compare,sizeof(compare)); /* cmp r14,[r13] */
 size_t next_segment=jcc(c,0x83);
 const unsigned char key[]={
  0x4C,0x89,0xF0, /* mov rax,r14 */
  0x48,0x6B,0xC0,0x18, /* imul rax,rax,24 */
  0x49,0x8D,0x44,0x05,0x10, /* lea rax,[r13+rax+16] */
  0x48,0x8B,0x00, /* mov rax,[rax], boxed string key */
  0x50 /* push key above list */
 };seq(c,key,sizeof(key));
 n45_list_push(c); /* [...,list,key] -> [...,list] */
 const unsigned char inc[]={0x49,0xFF,0xC6};
 seq(c,inc,sizeof(inc)); /* ++r14 */
 jmp(c,entry);
 rel(c,next_segment,c->n);
 const unsigned char link[]={
  0x49,0x8B,0x45,0x08, /* mov rax,[r13+8] tagged next */
  0x48,0x85,0xC0 /* test rax,rax */
 };seq(c,link,sizeof(link));
 size_t done=jcc(c,0x84);
 n46_untag_map(c);
 const unsigned char follow[]={
  0x49,0x89,0xC5, /* mov r13,rax */
  0x4D,0x31,0xF6 /* xor r14,r14 */
 };seq(c,follow,sizeof(follow));
 jmp(c,entry);
 rel(c,done,c->n);
 const unsigned char finish[]={
  0x58, /* pop tagged list into rax */
  0x41,0x5C, /* pop root raw into r12 (discard) */
  0x41,0x5E, /* restore r14 */
  0x41,0x5D, /* restore r13 */
  0x50 /* push tagged result list */
 };seq(c,finish,sizeof(finish));
}
#endif
