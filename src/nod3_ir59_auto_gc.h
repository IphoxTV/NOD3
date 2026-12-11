/* N3TIR59: opt-in conservative auto-GC at parser-certified empty-stack
 * labels. The original --ir43-native-tagged codegen remains unchanged.
 *
 * N3IR31_LABEL value=1 is produced ONLY by n3ir31_mark() after the
 * typed frontend verifies evaluation depth 0. Short-circuit joins
 * created by n3ir37_join() are intentionally unmarked and skipped.
 * At these labels every typed local has a stack slot, every live
 * caller operand is on the machine evaluation stack, and no allocation
 * or container mutation is in flight. This is NOT a proof that all
 * future frontend transformations preserve that invariant.
 *
 * Trigger initially at 1MiB, then use a 2MiB interval after each
 * collection, shortened to at most half the remaining budget near
 * 64MiB. No claim of collection inside an allocation or proof of
 * latency bounds at high live-heap occupancy.
 * Do not collect within HeapAlloc: a failing single giant expression
 * may still fail with exit code 2 until it reaches the next safepoint.
 */
#ifndef NOD3_IR59_AUTO_GC_H
#define NOD3_IR59_AUTO_GC_H
#define N59_AUTO_INITIAL (1024u*1024u)
#define N59_AUTO_MARGIN (2u*1024u*1024u)
static void n59_emit_auto_gc_safepoint(Compiler*c,size_t*at){
 /* RSP and all locals/evaluation values are stable at an IR label.
  * RAX,RCX,RDX,R8-R11 are dead; GC saves nonvolatile registers. */
 const unsigned char used[]={
  0x48,0x8B,0x05 /* mov rax,[rip+F36_USED] */
 };seq(c,used,sizeof(used));fix(c,F36_USED,0);
 const unsigned char compare[]={
  0x48,0x3B,0x05 /* cmp rax,[rip+F59_AUTO_THRESHOLD] */
 };seq(c,compare,sizeof(compare));fix(c,F59_AUTO_THRESHOLD,0);
 size_t below=jcc(c,0x82); /* jb below threshold: no GC */
 emit8(c,0xE8);*at=c->n;u32(c,0);
 /* double result unused; collector exits clean */
 /* Schedule next cycle by actual charged heap bytes after reclamation.
  * This prevents collecting at every loop label on unreclaimable heaps. */
 seq(c,used,sizeof(used));fix(c,F36_USED,0);
 /* Near the 64MiB budget, collect before the next allocation
  * could fail. Default spacing stays 2MiB in the common case.
  * The new margin is min(2MiB,ceil((budget-used)/2)).
  */
 const unsigned char total[]={0x48,0xC7,0xC1}; /* mov rcx,imm32 */
 seq(c,total,sizeof(total));u32(c,N36_TOTAL_BUDGET);
 const unsigned char half_free[]={
  0x48,0x29,0xC1, /* sub rcx,rax */
  0x48,0xFF,0xC1, /* inc rcx */
  0x48,0xD1,0xE9  /* shr rcx,1 */
 };seq(c,half_free,sizeof(half_free));
 const unsigned char cmp_margin[]={0x48,0x81,0xF9};
 seq(c,cmp_margin,sizeof(cmp_margin));u32(c,N59_AUTO_MARGIN);
 size_t use_half=jcc(c,0x86); /* jbe */
 const unsigned char margin[]={0x48,0xC7,0xC1}; /* mov rcx,margin */
 seq(c,margin,sizeof(margin));u32(c,N59_AUTO_MARGIN);
 rel(c,use_half,c->n);
 /* Avoid collecting forever at the same no-progress full-heap label:
  * at used==budget, arm threshold=budget+1 (allocation still fails).
  */
 const unsigned char nonzero[]={0x48,0x85,0xC9};seq(c,nonzero,sizeof(nonzero));
 size_t positive=jcc(c,0x85); /* jnz */
 const unsigned char one[]={0x48,0xFF,0xC1};seq(c,one,sizeof(one));
 rel(c,positive,c->n);
 const unsigned char add_margin[]={0x48,0x01,0xC8};
 seq(c,add_margin,sizeof(add_margin));
 const unsigned char save[]={0x48,0x89,0x05};seq(c,save,sizeof(save));
 fix(c,F59_AUTO_THRESHOLD,0);
 rel(c,below,c->n);
}
#endif
