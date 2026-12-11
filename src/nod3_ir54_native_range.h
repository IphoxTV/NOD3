/* N3TIR54: native range(from,to) direct PE64.
 * General's range accepts integral inputs in [-10_000_000,+10_000_000],
 * nonnegative length <=100_000, exclusive end. Error exit2 otherwise.
 * The result is a managed growable list constructed with the already
 * validated list append and GC segmentation code, without any C runtime.
 * No automatic GC while the in-flight list is being populated.
 *
 * Input: [..., start_double, end_double] on machine evaluation stack.
 * Output: [..., tagged_list].
 * R13/R14 saved before use (Win64 callee-saved). The internal loop uses
 * numeric IEEE-754 representation for every generated element.
 */
#ifndef NOD3_IR54_NATIVE_RANGE_H
#define NOD3_IR54_NATIVE_RANGE_H
static void n54_range(Compiler*c){
 /* First validate and materialize both values as signed machine integers. */
 emit8(c,0x58); /* pop exclusive end */
 n42_to_signed_integer(c);
 const unsigned char hold_end[]={0x49,0x89,0xC3};seq(c,hold_end,sizeof(hold_end));
 emit8(c,0x58); /* pop start */
 n42_to_signed_integer(c);
 const unsigned char save[]={
  0x41,0x55, /* push incoming r13 */
  0x41,0x56, /* push incoming r14 */
  0x49,0x89,0xC5, /* mov r13,rax = start */
  0x4D,0x89,0xDE /* mov r14,r11 = end */
 };seq(c,save,sizeof(save));
 for(int i=0;i<2;i++){
  const unsigned char lo[]={
   0x49,0x81,(unsigned char)(i?0xFE:0xFD)
  };seq(c,lo,sizeof(lo));u32(c,(uint32_t)(int32_t)-10000000);
  failure(c,0x8C); /* jl */
  const unsigned char hi[]={
   0x49,0x81,(unsigned char)(i?0xFE:0xFD)
  };seq(c,hi,sizeof(hi));u32(c,10000000u);
  failure(c,0x8F); /* jg */
 }
 const unsigned char order[]={
  0x4D,0x39,0xF5, /* cmp r13,r14 (end must be >= start) */
 };seq(c,order,sizeof(order));
 failure(c,0x8F); /* jg: start>end */
 const unsigned char size[]={
  0x4C,0x89,0xF0, /* mov rax,r14 */
  0x4C,0x29,0xE8, /* sub rax,r13 */
  0x48,0x3D /* cmp rax,100000 */
 };seq(c,size,sizeof(size));u32(c,100000u);
 failure(c,0x87); /* ja too many */
 n45_new_list(c,0); /* pushes a managed, growable empty list */
 const size_t loop=c->n;
 const unsigned char check[]={0x4D,0x39,0xF5};seq(c,check,sizeof(check));
 size_t done=jcc(c,0x8D); /* jge end */
 const unsigned char box[]={
  0xF2,0x49,0x0F,0x2A,0xC5, /* cvtsi2sd xmm0,r13 */
  0x66,0x48,0x0F,0x7E,0xC0, /* movq rax,xmm0 */
  0x50 /* push boxed number */
 };seq(c,box,sizeof(box));
 n45_list_push(c);
 const unsigned char inc[]={0x49,0xFF,0xC5};seq(c,inc,sizeof(inc));
 jmp(c,loop);
 rel(c,done,c->n);
 const unsigned char finish[]={
  0x58, /* pop final boxed list into rax */
  0x41,0x5E, /* restore r14 */
  0x41,0x5D, /* restore r13 */
  0x50 /* push list result */
 };seq(c,finish,sizeof(finish));
}
#endif
