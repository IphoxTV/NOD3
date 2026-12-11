/* N3TIR60 — native PE64 General numeric builtin bridge.
 * No CRT/linker/runtime dependencies are introduced.
 * RAX carries a finite IEEE754 number, boxed as raw 64-bit double bits.
 * abs is a sign-bit clear, sqrt uses SSE2 sqrtsd, floor/ceil use x87
 * frndint with temporary CW rounding mode, restored before returning.
 * x87 is mandatory on x86-64, unlike SSE4.1 roundsd.
 * Inputs are popped from the native expression stack; exactly one
 * result is pushed. On invalid numbers, fail closed with exit code 2.
 */
#ifndef NOD3_IR60_NATIVE_MATH_H
#define NOD3_IR60_NATIVE_MATH_H
static void n60_emit_math(Compiler*c,int builtin){
 emit8(c,0x58); /* pop RAX: one numeric argument */
 n42_finite(c);
 if(builtin==N3B_ABS){
  emit8(c,0x49);emit8(c,0xBA);u64(c,UINT64_C(0x7fffffffffffffff));
  const unsigned char clear[]={0x4C,0x21,0xD0}; /* and rax,r10 */
  seq(c,clear,sizeof(clear));
 }else if(builtin==N3B_SQRT){
  const unsigned char load_cmp[]={
   0x66,0x48,0x0F,0x6E,0xC0, /* movq xmm0,rax */
   0x66,0x0F,0xEF,0xC9,      /* pxor xmm1,xmm1 */
   0x66,0x0F,0x2E,0xC1       /* ucomisd xmm0,xmm1 */
  };seq(c,load_cmp,sizeof(load_cmp));
  failure(c,0x82); /* JB: negative, but -0.0 compares equal */
  const unsigned char root[]={
   0xF2,0x0F,0x51,0xC0, /* sqrtsd xmm0,xmm0 */
   0x66,0x48,0x0F,0x7E,0xC0 /* movq rax,xmm0 */
  };seq(c,root,sizeof(root));
 }else if(builtin==N3B_FLOOR||builtin==N3B_CEIL){
  /* Preserve all 64 bits, including -0.0; x87 frndint honors current
   * precision without SSE4.1 dependency or int64 overflow for big doubles.
   * Locals: [rsp+0] number, [+8] original CW, [+10] modified CW.
   * Neither x87 nor the two stack words cross a GC safepoint.
   */
  const unsigned char prepare[]={
   0x48,0x83,0xEC,0x10,        /* sub rsp,16 */
   0x48,0x89,0x04,0x24,        /* mov [rsp],rax */
   0xD9,0x7C,0x24,0x08,        /* fnstcw word [rsp+8] */
   0x66,0x8B,0x44,0x24,0x08,   /* mov ax,[rsp+8] */
   0x66,0x25,0xFF,0xF3,        /* and ax,0xf3ff: clear RC */
   0x66,0x0D,0x00             /* or ax,0x0400/0x0800 */
  };seq(c,prepare,sizeof(prepare));
  emit8(c,builtin==N3B_FLOOR?0x04:0x08);
  const unsigned char rounded[]={
   0x66,0x89,0x44,0x24,0x0A, /* mov [rsp+10],ax */
   0xD9,0x6C,0x24,0x0A,      /* fldcw [rsp+10] */
   0xDD,0x04,0x24,           /* fld qword [rsp] */
   0xD9,0xFC,                /* frndint */
   0xDD,0x1C,0x24,           /* fstp qword [rsp] */
   0xD9,0x6C,0x24,0x08,      /* fldcw original [rsp+8] */
   0x48,0x8B,0x04,0x24,      /* mov rax,[rsp] */
   0x48,0x83,0xC4,0x10       /* add rsp,16 */
  };seq(c,rounded,sizeof(rounded));
 }else{
  bad(c,"unsupported native math builtin");
  return;
 }
 emit8(c,0x50); /* push IEEE754 result */
}
#endif
