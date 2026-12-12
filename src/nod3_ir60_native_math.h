/* N3TIR60 — native PE64 General numeric builtin bridge.
 * No CRT/linker/runtime dependencies are introduced.
 * RAX carries a finite IEEE754 number, boxed as raw 64-bit double bits.
 * abs is a sign-bit clear, sqrt uses SSE2 sqrtsd, floor/ceil use x87
 * frndint with temporary CW rounding mode, restored before returning.
 * x87 is mandatory on x86-64, unlike SSE4.1 roundsd.
 * Inputs are popped from the native expression stack; exactly one
 * result is pushed. On invalid numbers, fail closed with exit code 2.
 *
 * M13: sin/cos/tan/asin/acos/atan/atan2/sinh/cosh/tanh/log/log10/
 * exp/pow follow the same pattern (x87 transcendentals, no msvcrt/
 * ucrt import surface added). Domain contract is identical to the
 * General runtime (include/nod3_general_runtime.h): out-of-domain
 * and overflow are runtime errors (exit 2), never silent inf/nan;
 * underflow is 0. Scratch frame is 64 bytes below rsp, every slot
 * written before it is read (dirty-stack rule, CI18/CI19); no calls
 * and no GC safepoint inside, x87 stack balanced on every path.
 * The x87 control word is set explicitly for the whole operation
 * (PC=64-bit, RC=nearest, exceptions masked) and restored after:
 * the process default differs by host (Windows 0x027F PC=53-bit,
 * some emulators 0x0000 PC=24-bit, which visibly degrades exp/
 * asin/sinh to ~1e-8), so relying on it would make results
 * host-dependent. floor/ceil above only adjust RC and restore.
 * Slots: [rsp+0]=x (or atan2 y), [+8]=second arg, [+16]=result,
 * [+24..+56]=scratch. Encoding audit: every byte sequence below is
 * commented with its instruction; disp8 offsets are 0..56.
 */
#ifndef NOD3_IR60_NATIVE_MATH_H
#define NOD3_IR60_NATIVE_MATH_H

/* ---- M13 x87 helpers (scratch frame slots are disp8 offsets) ---- */
static void n60_fld(Compiler*c,int off){ /* fld qword [rsp+off] */
 if(off){const unsigned char b[]={0xDD,0x44,0x24,(unsigned char)off};seq(c,b,4);}
 else{const unsigned char b[]={0xDD,0x04,0x24};seq(c,b,3);}
}
static void n60_fstp(Compiler*c,int off){ /* fstp qword [rsp+off] */
 if(off){const unsigned char b[]={0xDD,0x5C,0x24,(unsigned char)off};seq(c,b,4);}
 else{const unsigned char b[]={0xDD,0x1C,0x24};seq(c,b,3);}
}
static void n60_fst(Compiler*c,int off){ /* fst qword [rsp+off] */
 if(off){const unsigned char b[]={0xDD,0x54,0x24,(unsigned char)off};seq(c,b,4);}
 else{const unsigned char b[]={0xDD,0x14,0x24};seq(c,b,3);}
}
static void n60_const(Compiler*c,int off,double v){
 /* mov rax,imm64(bits); mov [rsp+off],rax */
 movimm(c,(int64_t)n42_double_bits(v));
 if(off){const unsigned char b[]={0x48,0x89,0x44,0x24,(unsigned char)off};seq(c,b,5);}
 else{const unsigned char b[]={0x48,0x89,0x04,0x24};seq(c,b,4);}
}
static void n60_cmp_const(Compiler*c,int off,double v){
 /* movsd xmm0,[rsp+off]; mov rax,imm64; movq xmm1,rax; ucomisd xmm0,xmm1 */
 if(off){const unsigned char b[]={0xF2,0x0F,0x10,0x44,0x24,(unsigned char)off};seq(c,b,6);}
 else{const unsigned char b[]={0xF2,0x0F,0x10,0x04,0x24};seq(c,b,5);}
 movimm(c,(int64_t)n42_double_bits(v));
 const unsigned char b[]={0x66,0x48,0x0F,0x6E,0xC8, /* movq xmm1,rax */
                          0x66,0x0F,0x2E,0xC1};      /* ucomisd xmm0,xmm1 */
 seq(c,b,sizeof(b));
}
static void n60_cmp_abs_const(Compiler*c,int off,double v){
 /* |slot| vs const: movsd xmm0,[rsp+off]; andpd with abs mask; ucomisd */
 if(off){const unsigned char b[]={0xF2,0x0F,0x10,0x44,0x24,(unsigned char)off};seq(c,b,6);}
 else{const unsigned char b[]={0xF2,0x0F,0x10,0x04,0x24};seq(c,b,5);}
 movimm(c,(int64_t)UINT64_C(0x7fffffffffffffff));
 const unsigned char mask[]={0x66,0x48,0x0F,0x6E,0xC8, /* movq xmm1,rax */
                             0x66,0x0F,0x54,0xC1};      /* andpd xmm0,xmm1 */
 seq(c,mask,sizeof(mask));
 movimm(c,(int64_t)n42_double_bits(v));
 const unsigned char cmp[]={0x66,0x48,0x0F,0x6E,0xC8,
                            0x66,0x0F,0x2E,0xC1};
 seq(c,cmp,sizeof(cmp));
}
static void n60_cmp_slots(Compiler*c,int a,int b){
 /* movsd xmm0,[rsp+a]; movsd xmm1,[rsp+b]; ucomisd xmm0,xmm1 */
 if(a){const unsigned char x[]={0xF2,0x0F,0x10,0x44,0x24,(unsigned char)a};seq(c,x,6);}
 else{const unsigned char x[]={0xF2,0x0F,0x10,0x04,0x24};seq(c,x,5);}
 if(b){const unsigned char x[]={0xF2,0x0F,0x10,0x4C,0x24,(unsigned char)b};seq(c,x,6);}
 else{const unsigned char x[]={0xF2,0x0F,0x10,0x0C,0x24};seq(c,x,5);}
 const unsigned char cmp[]={0x66,0x0F,0x2E,0xC1};seq(c,cmp,sizeof(cmp));
}
static size_t n60_jmp_fwd(Compiler*c){ /* jmp rel32 (patch later) */
 emit8(c,0xE9);size_t at=c->n;u32(c,0);return at;
}
/* ST=t -> ST=2^t. Split t=n+f, n=round(t) (CW nearest), |f|<=0.5. */
static void n60_exp2_core(Compiler*c){
 const unsigned char b[]={
  0xD9,0xC0, /* fld st(0)        ; ST=t, ST1=t */
  0xD9,0xFC, /* frndint          ; ST=n, ST1=t */
  0xD9,0xC9, /* fxch             ; ST=t, ST1=n */
  0xD8,0xE1, /* fsub st,st(1)    ; ST=f=t-n, ST1=n */
  0xD9,0xF0, /* f2xm1            ; ST=2^f-1, ST1=n */
  0xD9,0xE8, /* fld1             ; ST=1, ST1=2^f-1, ST2=n */
  0xDE,0xC1, /* faddp            ; ST=2^f, ST1=n */
  0xD9,0xFD, /* fscale           ; ST=2^f*2^n, ST1=n */
  0xDD,0xD9  /* fstp st(1)       ; ST=result */
 };seq(c,b,sizeof(b));
}
/* ST=x -> ST=e^x = 2^(x*log2(e)). Overflow -> inf (checked by caller
 * after fstp to double), underflow -> 0, matching General. */
static void n60_exp_core(Compiler*c){
 const unsigned char b[]={
  0xD9,0xEA, /* fldl2e           ; ST=log2(e), ST1=x */
  0xDE,0xC9  /* fmulp            ; ST=x*log2(e) */
 };seq(c,b,sizeof(b));
 n60_exp2_core(c);
}
/* sinh(x) -> slot out. Series for |x|<=0.5 (exp difference would
 * cancel), (e^x-e^-x)/2 otherwise. Scratch: +40, +48. */
static void n60_sinh_to(Compiler*c,int out){
 n60_cmp_abs_const(c,0,0.5);
 size_t exp_path=jcc(c,0x87); /* ja: |x|>0.5 */
 /* u=x^2 -> +40; Horner in u with exact rational coefficients. */
 n60_fld(c,0);n60_fld(c,0);
 {const unsigned char b[]={0xDE,0xC9};seq(c,b,2);} /* fmulp */
 n60_fstp(c,40);
 n60_const(c,48,1.0/6227020800.0);n60_fld(c,48); /* acc=1/13! */
 {static const double coeff[]={1.0/39916800.0,1.0/362880.0,1.0/5040.0,
                               1.0/120.0,1.0/6.0,1.0};
  for(int i=0;i<6;i++){
   n60_fld(c,40);
   const unsigned char mul[]={0xDE,0xC9};seq(c,mul,2); /* fmulp: u*acc */
   n60_const(c,48,coeff[i]);n60_fld(c,48);
   const unsigned char add[]={0xDE,0xC1};seq(c,add,2); /* faddp */
  }}
 n60_fld(c,0);
 {const unsigned char b[]={0xDE,0xC9};seq(c,b,2);} /* fmulp: x*acc */
 n60_fstp(c,out);
 size_t done=n60_jmp_fwd(c);
 rel(c,exp_path,c->n);
 n60_fld(c,0);n60_exp_core(c);n60_fstp(c,40);      /* e^x */
 n60_fld(c,0);
 {const unsigned char b[]={0xD9,0xE0};seq(c,b,2);} /* fchs */
 n60_exp_core(c);                                  /* ST=e^-x */
 n60_fld(c,40);                                    /* ST=e^x, ST1=e^-x */
 {const unsigned char b[]={0xDE,0xE1};seq(c,b,2);} /* fsubrp: e^x-e^-x */
 n60_const(c,48,0.5);n60_fld(c,48);
 {const unsigned char b[]={0xDE,0xC9};seq(c,b,2);} /* fmulp: /2 */
 n60_fstp(c,out);
 rel(c,done,c->n);
}
/* cosh(x) -> slot out: (e^x+e^-x)/2, no cancellation. Scratch +40,+48. */
static void n60_cosh_to(Compiler*c,int out){
 n60_fld(c,0);n60_exp_core(c);n60_fstp(c,40);
 n60_fld(c,0);
 {const unsigned char b[]={0xD9,0xE0};seq(c,b,2);} /* fchs */
 n60_exp_core(c);
 n60_fld(c,40);
 {const unsigned char b[]={0xDE,0xC1};seq(c,b,2);} /* faddp */
 n60_const(c,48,0.5);n60_fld(c,48);
 {const unsigned char b[]={0xDE,0xC9};seq(c,b,2);} /* fmulp */
 n60_fstp(c,out);
}
/* pow magnitude |x|^y -> result slot +16 via 2^(y*log2|x|). */
static void n60_pow_magnitude(Compiler*c){
 n60_fld(c,8);            /* ST=y */
 n60_fld(c,0);            /* ST=x, ST1=y */
 {const unsigned char b[]={0xD9,0xE1};seq(c,b,2);} /* fabs */
 {const unsigned char b[]={0xD9,0xF1};seq(c,b,2);} /* fyl2x: y*log2|x| */
 n60_exp2_core(c);
 n60_fstp(c,16);
}
static void n60_emit_math2(Compiler*c,int builtin){
 int binary=(builtin==N3B_ATAN2||builtin==N3B_POW);
 if(binary){
  emit8(c,0x58);n42_finite(c);          /* pop second arg */
  {const unsigned char b[]={0x48,0x89,0xC1};seq(c,b,3);} /* mov rcx,rax */
  emit8(c,0x58);n42_finite(c);          /* pop first arg */
 }else{
  emit8(c,0x58);n42_finite(c);
 }
 {const unsigned char b[]={0x48,0x83,0xEC,0x40};seq(c,b,4);} /* sub rsp,64 */
 {const unsigned char b[]={0x48,0x89,0x04,0x24};seq(c,b,4);} /* mov [rsp],rax */
 if(binary){const unsigned char b[]={0x48,0x89,0x4C,0x24,0x08};seq(c,b,5);} /* mov [rsp+8],rcx */
 /* Zero every scratch slot before any read (dirty-stack rule). */
 for(int off=binary?16:8;off<64;off+=8){
  const unsigned char b[]={0x48,0xC7,0x44,0x24,(unsigned char)off,0,0,0,0};
  seq(c,b,9); /* mov qword [rsp+off],0 */
 }
 /* Save CW at [rsp+56], install PC=64/RC=nearest/masked at [rsp+58]. */
 {const unsigned char b[]={
   0xD9,0x7C,0x24,0x38, /* fnstcw word [rsp+56] */
   0x66,0x8B,0x44,0x24,0x38, /* mov ax,[rsp+56] */
   0x66,0x25,0xFF,0xF0, /* and ax,0xf0ff: clear PC+RC */
   0x66,0x0D,0x3F,0x03, /* or ax,0x033f: PC=64, RC=nearest, mask all */
   0x66,0x89,0x44,0x24,0x3A, /* mov [rsp+58],ax */
   0xD9,0x6C,0x24,0x3A  /* fldcw word [rsp+58] */
  };seq(c,b,sizeof(b));}
 if(builtin==N3B_SIN||builtin==N3B_COS||builtin==N3B_TAN){
  n60_cmp_abs_const(c,0,1e7);
  failure(c,0x87); /* ja: |x|>1e7, declared trig bound */
  n60_fld(c,0);
  if(builtin==N3B_SIN){const unsigned char b[]={0xD9,0xFE};seq(c,b,2);} /* fsin */
  else if(builtin==N3B_COS){const unsigned char b[]={0xD9,0xFF};seq(c,b,2);} /* fcos */
  else{const unsigned char b[]={0xD9,0xF2, /* fptan: ST=1, ST1=tan */
                                0xDD,0xD8};seq(c,b,4);} /* fstp st(0) */
  n60_fstp(c,16);
 }else if(builtin==N3B_ASIN||builtin==N3B_ACOS){
  n60_cmp_abs_const(c,0,1.0);
  failure(c,0x87); /* ja: |x|>1 */
  /* d=sqrt((1-x)(1+x)) -> +24 (factored: accurate near |x|=1) */
  {const unsigned char b[]={0xD9,0xE8};seq(c,b,2);} /* fld1 */
  n60_fld(c,0);
  {const unsigned char b[]={0xDE,0xE9};seq(c,b,2);} /* fsubp: 1-x */
  n60_fstp(c,24);
  {const unsigned char b[]={0xD9,0xE8};seq(c,b,2);} /* fld1 */
  n60_fld(c,0);
  {const unsigned char b[]={0xDE,0xC1};seq(c,b,2);} /* faddp: 1+x */
  n60_fld(c,24);
  {const unsigned char b[]={0xDE,0xC9};seq(c,b,2);} /* fmulp */
  {const unsigned char b[]={0xD9,0xFA};seq(c,b,2);} /* fsqrt */
  n60_fstp(c,24);
  if(builtin==N3B_ASIN){n60_fld(c,0);n60_fld(c,24);} /* atan2(x,d) */
  else{n60_fld(c,24);n60_fld(c,0);}                  /* atan2(d,x) */
  {const unsigned char b[]={0xD9,0xF3};seq(c,b,2);} /* fpatan */
  n60_fstp(c,16);
 }else if(builtin==N3B_ATAN){
  n60_fld(c,0);
  {const unsigned char b[]={0xD9,0xE8,0xD9,0xF3};seq(c,b,4);} /* fld1; fpatan */
  n60_fstp(c,16);
 }else if(builtin==N3B_ATAN2){
  n60_fld(c,0);n60_fld(c,8); /* ST=x, ST1=y */
  {const unsigned char b[]={0xD9,0xF3};seq(c,b,2);} /* fpatan: atan2(y,x) */
  n60_fstp(c,16);
 }else if(builtin==N3B_SINH){
  n60_sinh_to(c,16);
 }else if(builtin==N3B_COSH){
  n60_cosh_to(c,16);
 }else if(builtin==N3B_TANH){
  n60_cmp_abs_const(c,0,20.0);
  size_t saturate=jcc(c,0x83); /* jae: |x|>=20, tanh rounds to +-1 */
  n60_sinh_to(c,24);
  n60_cosh_to(c,32);
  n60_fld(c,24);n60_fld(c,32); /* ST=cosh, ST1=sinh */
  {const unsigned char b[]={0xDE,0xF9};seq(c,b,2);} /* fdivp: sinh/cosh */
  n60_fstp(c,16);
  size_t done=n60_jmp_fwd(c);
  rel(c,saturate,c->n);
  movimm(c,(int64_t)n42_double_bits(1.0));
  {const unsigned char b[]={0x48,0x8B,0x0C,0x24, /* mov rcx,[rsp] */
                            0x48,0x85,0xC9};     /* test rcx,rcx */
   seq(c,b,sizeof(b));}
  size_t positive=jcc(c,0x89); /* jns */
  emit8(c,0x49);emit8(c,0xBA);u64(c,UINT64_C(0x8000000000000000));
  {const unsigned char b[]={0x4C,0x31,0xD0};seq(c,b,3);} /* xor rax,r10 */
  rel(c,positive,c->n);
  {const unsigned char b[]={0x48,0x89,0x44,0x24,0x10};seq(c,b,5);} /* mov [rsp+16],rax */
  rel(c,done,c->n);
 }else if(builtin==N3B_LOG||builtin==N3B_LOG10){
  n60_cmp_const(c,0,0.0);
  failure(c,0x86); /* jbe: x<=0 */
  {const unsigned char b[]={(unsigned char)0xD9,
    (unsigned char)(builtin==N3B_LOG?0xED:0xEC)};seq(c,b,2);} /* fldln2/fldlg2 */
  n60_fld(c,0);
  {const unsigned char b[]={0xD9,0xF1};seq(c,b,2);} /* fyl2x */
  n60_fstp(c,16);
 }else if(builtin==N3B_EXP){
  n60_fld(c,0);n60_exp_core(c);n60_fstp(c,16);
 }else if(builtin==N3B_POW){
  size_t ends[6];int nends=0;
  n60_cmp_const(c,8,0.0);
  size_t y_zero=jcc(c,0x84); /* je: y==0 -> 1 (incl. 0^0) */
  n60_cmp_const(c,0,0.0);
  size_t x_zero=jcc(c,0x84); /* je: x==0 */
  /* Integer exponent? frndint(y) vs y. */
  n60_fld(c,8);
  {const unsigned char b[]={0xD9,0xFC};seq(c,b,2);} /* frndint */
  n60_fstp(c,24);
  n60_cmp_slots(c,24,8);
  size_t nonint=jcc(c,0x85); /* jne */
  n60_cmp_abs_const(c,8,4096.0);
  size_t bigint=jcc(c,0x87); /* ja: |y|>4096, exp magnitude + sign */
  /* Exact squaring loop: base +24, acc +32, |y| as i64 at +40,
   * counter in rcx (x87 memory ops do not clobber it). */
  {const unsigned char b[]={0x48,0x8B,0x04,0x24,       /* mov rax,[rsp] */
                            0x48,0x89,0x44,0x24,0x18}; /* mov [rsp+24],rax */
   seq(c,b,sizeof(b));}
  n60_const(c,32,1.0);
  n60_fld(c,8);
  {const unsigned char b[]={0xD9,0xE1,             /* fabs */
                            0xDF,0x7C,0x24,0x28};  /* fistp qword [rsp+40] */
   seq(c,b,sizeof(b));}
  {const unsigned char b[]={0x48,0x8B,0x4C,0x24,0x28};seq(c,b,5);} /* mov rcx,[rsp+40] */
  size_t loop=c->n;
  {const unsigned char b[]={0x48,0x85,0xC9};seq(c,b,3);} /* test rcx,rcx */
  size_t loop_done=jcc(c,0x84); /* je */
  {const unsigned char b[]={0x48,0xF7,0xC1,1,0,0,0};seq(c,b,7);} /* test rcx,1 */
  size_t skip_mul=jcc(c,0x84); /* je */
  n60_fld(c,32);n60_fld(c,24);
  {const unsigned char b[]={0xDE,0xC9};seq(c,b,2);} /* fmulp */
  n60_fstp(c,32);
  rel(c,skip_mul,c->n);
  n60_fld(c,24);n60_fld(c,24);
  {const unsigned char b[]={0xDE,0xC9};seq(c,b,2);} /* fmulp: base^2 */
  n60_fstp(c,24);
  {const unsigned char b[]={0x48,0xD1,0xE9};seq(c,b,3);} /* shr rcx,1 */
  jmp(c,loop);
  rel(c,loop_done,c->n);
  n60_cmp_const(c,8,0.0);
  size_t y_positive=jcc(c,0x83); /* jae: y>0 here (y!=0) */
  {const unsigned char b[]={0xD9,0xE8};seq(c,b,2);} /* fld1 */
  n60_fld(c,32);
  {const unsigned char b[]={0xDE,0xF9};seq(c,b,2);} /* fdivp: 1/acc */
  n60_fstp(c,16);
  ends[nends++]=n60_jmp_fwd(c);
  rel(c,y_positive,c->n);
  n60_fld(c,32);n60_fstp(c,16);
  ends[nends++]=n60_jmp_fwd(c);
  rel(c,nonint,c->n);
  n60_cmp_const(c,0,0.0);
  failure(c,0x82); /* jb: negative base, non-integer exponent */
  n60_pow_magnitude(c);
  ends[nends++]=n60_jmp_fwd(c);
  rel(c,bigint,c->n);
  n60_pow_magnitude(c);
  /* Sign: negative base with odd integer exponent. Odd iff y/2 is
   * not integer-valued (exact for every finite double). */
  n60_cmp_const(c,0,0.0);
  size_t base_positive=jcc(c,0x83); /* jae */
  n60_fld(c,8);
  n60_const(c,48,0.5);n60_fld(c,48);
  {const unsigned char b[]={0xDE,0xC9};seq(c,b,2);} /* fmulp: y/2 */
  n60_fst(c,24);
  {const unsigned char b[]={0xD9,0xFC};seq(c,b,2);} /* frndint */
  n60_fstp(c,32);
  n60_cmp_slots(c,24,32);
  size_t even=jcc(c,0x84); /* je: y even, keep sign */
  {const unsigned char b[]={0x48,0x8B,0x44,0x24,0x10};seq(c,b,5);} /* mov rax,[rsp+16] */
  emit8(c,0x49);emit8(c,0xBA);u64(c,UINT64_C(0x8000000000000000));
  {const unsigned char b[]={0x4C,0x31,0xD0,             /* xor rax,r10 */
                            0x48,0x89,0x44,0x24,0x10};   /* mov [rsp+16],rax */
   seq(c,b,sizeof(b));}
  rel(c,even,c->n);
  rel(c,base_positive,c->n);
  ends[nends++]=n60_jmp_fwd(c);
  rel(c,y_zero,c->n);
  n60_const(c,16,1.0);
  ends[nends++]=n60_jmp_fwd(c);
  rel(c,x_zero,c->n);
  n60_cmp_const(c,8,0.0);
  failure(c,0x82); /* jb: 0 to a negative power */
  n60_const(c,16,0.0);
  for(int i=0;i<nends;i++)rel(c,ends[i],c->n);
 }else{
  bad(c,"unsupported native math builtin");
 }
 {const unsigned char b[]={0xD9,0x6C,0x24,0x38,       /* fldcw word [rsp+56]: restore CW */
                          0x48,0x8B,0x44,0x24,0x10, /* mov rax,[rsp+16] */
                          0x48,0x83,0xC4,0x40};     /* add rsp,64 */
  seq(c,b,sizeof(b));}
 n42_finite(c); /* overflow inf / nan -> runtime error, like General */
 emit8(c,0x50); /* push IEEE754 result */
}
static void n60_emit_math(Compiler*c,int builtin){
 if(builtin>=N3B_SIN){n60_emit_math2(c,builtin);return;}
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
