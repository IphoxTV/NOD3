/* N3TIR42: opt-in direct PE64 numeric backend, IEEE-754 subset.
 * Standalone machine-code emitter: no C compilation or external linker is
 * required for .exe output. Int/bool/num occupy eight-byte double slots.
 * Supports checked int conversion and exact-up-to-6-decimal output.
 * Deliberately DOES NOT provide the General tagged heap/GC ABI.
 */
#ifndef NOD3_IR42_NATIVE_NUM_H
#define NOD3_IR42_NATIVE_NUM_H
static uint64_t n42_double_bits(double d){
 uint64_t result;memcpy(&result,&d,sizeof(result));return result;
}
static void n42_pushbits(Compiler*c,uint64_t bits){
 movimm(c,(int64_t)bits);emit8(c,0x50);
}
static void n42_finite(Compiler*c){
 /* RAX=raw double. Reject NaN/infinity like n3g_num(). */
 const unsigned char save[]={0x48,0x89,0xC2};seq(c,save,sizeof(save));
 emit8(c,0x49);emit8(c,0xBA);u64(c,UINT64_C(0x7ff0000000000000));
 const unsigned char mask[]={0x4C,0x21,0xD2,0x4C,0x39,0xD2};
 seq(c,mask,sizeof(mask));
 failure(c,0x84); /* JE: exponent all ones */
}
static void n42_check_integer(Compiler*c){
 /* General 'int': IEEE number with exact integral value in +/-2^53-1. */
 n42_finite(c);
 const unsigned char copy[]={0x48,0x89,0xC2};seq(c,copy,sizeof(copy));
 emit8(c,0x49);emit8(c,0xBA);u64(c,UINT64_C(0x7fffffffffffffff));
 const unsigned char mask[]={0x4C,0x21,0xD2};seq(c,mask,sizeof(mask));
 emit8(c,0x49);emit8(c,0xBA);u64(c,UINT64_C(0x433fffffffffffff));
 const unsigned char check[]={0x4C,0x39,0xD2};seq(c,check,sizeof(check));
 failure(c,0x87); /* JA: beyond safe integer range */
 const unsigned char conv[]={
  0x66,0x48,0x0F,0x6E,0xC0, /* movq xmm0,rax */
  0xF2,0x48,0x0F,0x2C,0xC8, /* cvttsd2si rcx,xmm0 */
  0xF2,0x48,0x0F,0x2A,0xC9, /* cvtsi2sd xmm1,rcx */
  0x66,0x0F,0x2E,0xC1       /* ucomisd xmm0,xmm1 */
 };seq(c,conv,sizeof(conv));
 failure(c,0x85); /* JNE nonintegral */
}
static void n42_to_signed_integer(Compiler*c){
 n42_check_integer(c);
 const unsigned char op[]={0xF2,0x48,0x0F,0x2C,0xC0};
 seq(c,op,sizeof(op));
}
static void n42_not(Compiler*c){
 /* Both Boolean values are normalized double 0.0/1.0 on this target. */
 const unsigned char code[]={
  0x48,0x85,0xC0,0x0F,0x94,0xC0,0x0F,0xB6,0xC0,
  0xF2,0x48,0x0F,0x2A,0xC0,0x66,0x48,0x0F,0x7E,0xC0
 };
 seq(c,code,sizeof(code));
}
static void n42_negate(Compiler*c){
 emit8(c,0x49);emit8(c,0xBA);u64(c,UINT64_C(0x8000000000000000));
 const unsigned char flip[]={0x4C,0x31,0xD0};seq(c,flip,sizeof(flip));
}
/* Signed integer remainder matches General fmod semantics on exact
 * in-range integers. Both operands must be numbers with integral value;
 * division by zero and nonintegral operands exit with code 2. */
static void n42_mod(Compiler*c,int pop_pair,int64_t immediate){
 if(pop_pair)emit8(c,0x58); /* pop RHS into RAX; LHS stays on stack */
 else{
  emit8(c,0x50); /* preserve already-evaluated LHS */
  movimm(c,(int64_t)n42_double_bits((double)immediate));
 }
 n42_to_signed_integer(c);
 const unsigned char rhs[]={
  0x49,0x89,0xC0, /* mov r8,rax */
  0x4D,0x85,0xC0  /* test r8,r8 */
 };seq(c,rhs,sizeof(rhs));
 failure(c,0x84);
 emit8(c,0x58); /* pop LHS */
 n42_to_signed_integer(c);
 const unsigned char div[]={
  0x48,0x99,             /* cqo */
  0x49,0xF7,0xF8,        /* idiv r8 */
  0xF2,0x48,0x0F,0x2A,0xC2, /* cvtsi2sd xmm0,rdx */
  0x66,0x48,0x0F,0x7E,0xC0  /* movq rax,xmm0 */
 };
 seq(c,div,sizeof(div));
}
static void n42_bin(Compiler*c,int op,int pop_pair,int64_t immediate){
 if(op==I31_MOD){
  n42_mod(c,pop_pair,immediate);
  return;
 }

 /* If pop_pair: stack has [left,right]. Else RAX=left, immediate=right.
  * Both operands are IEEE-754 bits; XMM0 receives left and XMM1 right. */
 if(pop_pair){
  const unsigned char pop[]={0x58,0x59};seq(c,pop,sizeof(pop));
 }else{
  const unsigned char lhs[]={0x48,0x89,0xC1};seq(c,lhs,sizeof(lhs));
  movimm(c,(int64_t)n42_double_bits((double)immediate));
 }
 const unsigned char xmm[]={
  0x66,0x48,0x0F,0x6E,0xC1, /* movq xmm0,rcx */
  0x66,0x48,0x0F,0x6E,0xC8  /* movq xmm1,rax */
 };seq(c,xmm,sizeof(xmm));
 if(op==I31_DIV){
  const unsigned char zero[]={
   0x66,0x0F,0xEF,0xD2, /* pxor xmm2,xmm2 */
   0x66,0x0F,0x2E,0xCA  /* ucomisd xmm1,xmm2 */
  };seq(c,zero,sizeof(zero));
  failure(c,0x84); /* divide by 0.0 */
 }
 if(op>=I31_LT&&op<=I31_NE){
  const unsigned char cmp[]={0x66,0x0F,0x2E,0xC1};
  seq(c,cmp,sizeof(cmp));
  const unsigned condition=op==I31_LT?0x92:op==I31_LE?0x96:
     op==I31_GT?0x97:op==I31_GE?0x93:op==I31_EQ?0x94:0x95;
  emit8(c,0x0F);emit8(c,condition);emit8(c,0xC0); /* setcc al */
  const unsigned char normalize[]={
   0x0F,0xB6,0xC0, /* movzx eax,al */
   0xF2,0x48,0x0F,0x2A,0xC0, /* cvtsi2sd xmm0,rax */
   0x66,0x48,0x0F,0x7E,0xC0 /* movq rax,xmm0 */
  };seq(c,normalize,sizeof(normalize));
 }else{
  const unsigned instruction=op==I31_ADD?0x58:
   op==I31_SUB?0x5C:op==I31_MUL?0x59:0x5E;
  const unsigned char instruction_bytes[]={
   0xF2,0x0F,(unsigned char)instruction,0xC1,
   0x66,0x48,0x0F,0x7E,0xC0
  };seq(c,instruction_bytes,sizeof(instruction_bytes));
  n42_finite(c);
 }
}
/* Six-digit, EXACT decimal formatter (not a silently rounded six-place
 * formatter): reject numbers which cannot round-trip through this decimal
 * domain, preserving the General runtime's precision contract. At least
 * integral outputs and fractions such as 3.5, 2.25, 0.125 are supported.
 * Input RAX double bits. Writes a full line through KERNEL32 WriteFile. */
static void n42_print_num(Compiler*c){
 n42_finite(c);
 /* Save the sign in R9 and obtain absolute double bits. */
 const unsigned char sign[]={0x49,0x89,0xC1,0x49,0xC1,0xE9,0x3F};
 seq(c,sign,sizeof(sign));
 emit8(c,0x49);emit8(c,0xBA);u64(c,UINT64_C(0x7fffffffffffffff));
 const unsigned char ab[]={0x4C,0x21,0xD0};seq(c,ab,sizeof(ab));
 /* Abs(value) <= 1,000,000,000 to bound 1e6 scaling and output size. */
 emit8(c,0x49);emit8(c,0xBA);u64(c,n42_double_bits(1000000000.0));
 const unsigned char cmp[]={0x4C,0x39,0xD0};seq(c,cmp,sizeof(cmp));
 failure(c,0x87); /* JA */
 const unsigned char hold[]={
  0x66,0x48,0x0F,0x6E,0xD8, /* movq xmm3,rax */
  0x66,0x48,0x0F,0x6E,0xC0  /* movq xmm0,rax */
 };seq(c,hold,sizeof(hold));
 movimm(c,(int64_t)n42_double_bits(1000000.0));
 const unsigned char conversion[]={
  0x66,0x48,0x0F,0x6E,0xC8, /* movq xmm1,rax */
  0xF2,0x0F,0x59,0xC1, /* mulsd xmm0,xmm1 */
  0xF2,0x48,0x0F,0x2D,0xD8, /* cvtsd2si rbx,xmm0 */
  0xF2,0x48,0x0F,0x2A,0xC3, /* cvtsi2sd xmm0,rbx */
  0xF2,0x0F,0x5E,0xC1, /* divsd xmm0,xmm1 */
  0x66,0x0F,0x2E,0xC3 /* ucomisd xmm0,xmm3 */
 };seq(c,conversion,sizeof(conversion));
 failure(c,0x85); /* Inexact decimal representation -> no rounding silently */
 const unsigned char divide[]={
  0x48,0x89,0xD8, /* mov rax,rbx */
  0x31,0xD2, /* xor edx,edx */
  0xB9,0x40,0x42,0x0F,0x00, /* mov ecx,1000000 */
  0x48,0xF7,0xF1, /* div rcx */
  0x49,0x89,0xC3, /* mov r11,rax */
  0x48,0x89,0xD3, /* mov rbx,rdx */
  0x49,0x89,0xDC, /* mov r12,rbx: preserve fractional millionths */
  0x48,0x8D,0x3D /* lea rdi,[rip+F_END] */
 };seq(c,divide,sizeof(divide));fix(c,F_END,0);
 const unsigned char newline[]={0x48,0xFF,0xCF,0xC6,0x07,0x0A};
 seq(c,newline,sizeof(newline));
 const unsigned char testfrac[]={0x48,0x85,0xDB};
 seq(c,testfrac,sizeof(testfrac));
 size_t integer_branch=jcc(c,0x84);
 emit8(c,0x41);emit8(c,0xB8);u32(c,6); /* mov r8d,6 */
 emit8(c,0x41);emit8(c,0xBA);u32(c,10); /* mov r10d,10 */
 const size_t trim=c->n;
 const unsigned char rem[]={
  0x48,0x89,0xD8,0x31,0xD2,0x49,0xF7,0xF2,0x48,0x85,0xD2
 };seq(c,rem,sizeof(rem)); /* (rax,rdx)=rbx/10 ; test rem */
 const size_t begin_digits=jcc(c,0x85);
 const unsigned char trim_one[]={0x48,0x89,0xC3,0x49,0xFF,0xC8};
 seq(c,trim_one,sizeof(trim_one));
 jmp(c,trim);
 rel(c,begin_digits,c->n);
 const size_t digitloop=c->n;
 const unsigned char digit[]={
  0x48,0x89,0xD8,0x31,0xD2,0x49,0xF7,0xF2,
  0x80,0xC2,0x30,0x48,0xFF,0xCF,0x88,0x17,
  0x48,0x89,0xC3,0x49,0xFF,0xC8
 };seq(c,digit,sizeof(digit));
 const size_t again=jcc(c,0x85);
 rel(c,again,digitloop);
 const unsigned char dot[]={0x48,0xFF,0xCF,0xC6,0x07,0x2E};
 seq(c,dot,sizeof(dot));
 rel(c,integer_branch,c->n);
 const unsigned char whole[]={
  0x4C,0x89,0xDB, /* mov rbx,r11 */
  0x41,0xBA,0x0A,0x00,0x00,0x00 /* mov r10d,10 */
 };seq(c,whole,sizeof(whole));
 const size_t whole_loop=c->n;
 const unsigned char wd[]={
  0x48,0x89,0xD8,0x31,0xD2,0x49,0xF7,0xF2,
  0x80,0xC2,0x30,0x48,0xFF,0xCF,0x88,0x17,
  0x48,0x89,0xC3,0x48,0x85,0xDB
 };seq(c,wd,sizeof(wd));
 const size_t more=jcc(c,0x85);rel(c,more,whole_loop);
 const unsigned char checkneg[]={0x4D,0x85,0xC9};
 seq(c,checkneg,sizeof(checkneg));
 const size_t nonnegative=jcc(c,0x84);
 const unsigned char minus[]={0x48,0xFF,0xCF,0xC6,0x07,0x2D};
 seq(c,minus,sizeof(minus));
 rel(c,nonnegative,c->n);
 /* General formats values smaller than 1e-4 using %g's scientific
  * notation. For the exact six-decimal domain this is exponent -05
  * or -06. Rebuild the same output buffer without a CRT dependency. */
 const unsigned char testsmall[]={0x4D,0x85,0xE4}; /* test r12,r12 */
 seq(c,testsmall,sizeof(testsmall));
 const size_t zero_fraction=jcc(c,0x84);
 const unsigned char cmp100[]={0x49,0x83,0xFC,0x64};
 seq(c,cmp100,sizeof(cmp100)); /* cmp r12,100 */
 const size_t not_small=jcc(c,0x83); /* jae */
 const unsigned char sciencehead[]={0x48,0x8D,0x3D};
 seq(c,sciencehead,sizeof(sciencehead));fix(c,F_END,0);
 const unsigned char scnewline[]={0x48,0xFF,0xCF,0xC6,0x07,0x0A};
 seq(c,scnewline,sizeof(scnewline));
 const unsigned char cmp10[]={0x49,0x83,0xFC,0x0A};
 seq(c,cmp10,sizeof(cmp10));
 const size_t one_digit=jcc(c,0x82); /* jb -> exponent -06 */
 const unsigned char exp5[]={
  0x48,0xFF,0xCF,0xC6,0x07,0x35, /* '5' */
  0x48,0xFF,0xCF,0xC6,0x07,0x30, /* '0' */
  0x48,0xFF,0xCF,0xC6,0x07,0x2D, /* '-' */
  0x48,0xFF,0xCF,0xC6,0x07,0x65  /* 'e' */
 };seq(c,exp5,sizeof(exp5));
 const unsigned char split[]={
  0x4C,0x89,0xE0, /* mov rax,r12 */
  0x31,0xD2, /* xor edx,edx */
  0xB9,0x0A,0x00,0x00,0x00, /* mov ecx,10 */
  0x48,0xF7,0xF1, /* div rcx */
  0x48,0x85,0xD2 /* test rdx,rdx */
 };seq(c,split,sizeof(split));
 const size_t clean_mantissa=jcc(c,0x84);
 const unsigned char mantissa_frac[]={
  0x80,0xC2,0x30, /* add dl,'0' */
  0x48,0xFF,0xCF,0x88,0x17, /* emit fractional char */
  0x48,0xFF,0xCF,0xC6,0x07,0x2E /* emit '.' */
 };seq(c,mantissa_frac,sizeof(mantissa_frac));
 rel(c,clean_mantissa,c->n);
 const unsigned char mantissa_integer[]={
  0x04,0x30, /* add al,'0' */
  0x48,0xFF,0xCF,0x88,0x07 /* emit mantissa first digit */
 };seq(c,mantissa_integer,sizeof(mantissa_integer));
 emit8(c,0xE9);const size_t sign_join=c->n;u32(c,0);
 rel(c,one_digit,c->n);
 const unsigned char exp6[]={
  0x48,0xFF,0xCF,0xC6,0x07,0x36, /* '6' */
  0x48,0xFF,0xCF,0xC6,0x07,0x30, /* '0' */
  0x48,0xFF,0xCF,0xC6,0x07,0x2D, /* '-' */
  0x48,0xFF,0xCF,0xC6,0x07,0x65, /* 'e' */
  0x4C,0x89,0xE0,0x04,0x30, /* mov rax,r12; add al,'0' */
  0x48,0xFF,0xCF,0x88,0x07
 };seq(c,exp6,sizeof(exp6));
 rel(c,sign_join,c->n);
 const unsigned char sci_sign[]={0x4D,0x85,0xC9};seq(c,sci_sign,sizeof(sci_sign));
 const size_t sci_nosign=jcc(c,0x84);
 const unsigned char sci_minus[]={0x48,0xFF,0xCF,0xC6,0x07,0x2D};
 seq(c,sci_minus,sizeof(sci_minus));
 rel(c,sci_nosign,c->n);
 rel(c,zero_fraction,c->n);
 rel(c,not_small,c->n);
 emit8(c,0xB9);u32(c,0xFFFFFFF5u); /* stdout */
 call_import(c,F_STD);
 const unsigned char api[]={
  0x48,0x89,0xC1, /* mov rcx,rax */
  0x48,0x89,0xFA, /* mov rdx,rdi */
  0x4C,0x8D,0x05 /* lea r8,[rip+F_END] */
 };seq(c,api,sizeof(api));fix(c,F_END,0);
 const unsigned char length[]={0x49,0x29,0xF8,0x4C,0x8D,0x0D};
 seq(c,length,sizeof(length));fix(c,F_COUNT,0);
 const unsigned char fifth[]={0x48,0xC7,0x44,0x24,0x20,0x00,0x00,0x00,0x00};
 seq(c,fifth,sizeof(fifth));
 call_import(c,F_WRITE);
 const unsigned char success[]={0x85,0xC0};seq(c,success,sizeof(success));
 failure(c,0x84); /* WriteFile failure */
}
static int n42_validate(const N3IR31Module*m,char*error,size_t capacity){
 if(m->graph_count||m->record_count||m->text_literals||m->text_files||
    m->count<1||m->count>16||m->main_index<0||
    m->return_types[m->main_index]!=T_INT){
  snprintf(error,capacity,"native-num supports 1..16 functions, no heap/graphs/strings, main -> int");
  return 0;
 }
 for(int i=0;i<m->count;i++){
  const N3IR31*b=&m->functions[i];
  if(m->argc[i]>4){snprintf(error,capacity,"native-num max four args");return 0;}
  int types_ok=m->return_types[i]==T_INT||m->return_types[i]==T_BOOL||
               m->return_types[i]==N3T_NUM;
  for(int j=0;j<b->vars;j++)
   if(b->local[j].type!=T_INT&&b->local[j].type!=T_BOOL&&
      b->local[j].type!=N3T_NUM)types_ok=0;
  if(!types_ok){snprintf(error,capacity,"native-num type outside int/bool/num");return 0;}
  for(int k=0;k<b->count;k++){
   int op=b->ops[k].op;
   switch(op){
   case I31_LABEL:case I31_CONST:case I31_LOCAL:case I31_SET:
   case I31_SETCONST:case I31_MOVLOCAL:case I31_NEG:case I31_NOT:
   case I31_ADD:case I31_SUB:case I31_MUL:case I31_DIV:case I31_MOD:
   case I31_LT:case I31_LE:case I31_GT:case I31_GE:
   case I31_EQ:case I31_NE:case I31_CMPC:case I31_CALL:
   case I31_ADDC:case I31_SUBC:case I31_MULC:case I31_MODC:
   case I31_IADD:case I31_ISUB:case I31_IMUL:case I31_IMOD:
   case I31_JUMP:case I31_JZERO:case I31_PRINT:case I31_RETURN:
   case I38_NUM_CONST:case I38_BOOL_CONST:case I38_BIN:
   case I38_UNARY:case I38_PRINT:case I38_DROP:case I39_CLEAR:break;
   default:
    snprintf(error,capacity,"native-num opcode %s unsupported",n3ir31_name(op));
    return 0;
   }
   if(op==I38_BIN &&
      (b->ops[k].arg<I31_ADD||b->ops[k].arg>I31_NE)){
    snprintf(error,capacity,"native-num binary operation unsupported");return 0;
   }
   if(op==I38_UNARY&&b->ops[k].arg!=1&&b->ops[k].arg!=2){
    snprintf(error,capacity,"native-num invalid unary");return 0;
   }
   if(op==I31_CALL&&(b->ops[k].value<0||b->ops[k].value>4)){
    snprintf(error,capacity,"native-num call ABI exceeds four args");return 0;
   }
  }
 }
 return 1;
}
static int n42_emit_pe(const N3IR31Module*m,const char*dest){
 char error[200]={0};
 if(!n42_validate(m,error,sizeof(error))){
  fprintf(stderr,"[NOD3 native-num] %s\n",error);
  return 0;
 }
 Compiler*c=(Compiler*)calloc(1,sizeof(*c));
 if(!c)return 0;
 c->line=1;c->src="";c->hot_a=-1;c->hot_b=-1;
 struct {size_t at;int fn,label;} patches[N3IR31_MAX];
 struct {size_t at;int target;} calls[N3IR31_MAX];
 size_t labels[16][N3IR31_LABELS]={{0}}; /* n42_validate caps count at 16; M13 MAX_FUNCTIONS=256 would be 1 MiB stack */
 size_t entries[N3IR31_MAX_FUNCTIONS]={0};
 int nbranches=0,ncalls=0;
 for(int fn=0;fn<m->count&&!c->err;fn++){
  const N3IR31*b=&m->functions[fn];
  entries[fn]=c->n;
  c->in_main=fn==m->main_index;
  if(c->in_main)c->entry=c->n;
  c->nvars=b->vars;
  c->hot_a=-1;c->hot_b=-1;
  /* GP36-compatible Win64 frame and four saved nonvolatile registers. */
  const unsigned char pro[]={
   0x53,0x57,0x41,0x54,0x55,0x48,0x89,0xE5,
   0x48,0x83,0xE4,0xF0,0x48,0x81,0xEC
  };
  seq(c,pro,sizeof(pro));
  u32(c,align_to((uint32_t)(b->vars*8+48),16));
  for(int a=0;a<m->argc[fn];a++){
   const unsigned char from_arg[]={0x48,0x8B,0x85};
   seq(c,from_arg,sizeof(from_arg));
   u32(c,(uint32_t)(40+8*(m->argc[fn]-a-1)));
   store(c,a);
  }
  for(int k=0;k<b->count&&!c->err;k++){
   const N3IR31Op op=b->ops[k];
   switch(op.op){
   case I31_LABEL:
    labels[fn][op.arg]=c->n;break;
   case I31_CONST:case I38_BOOL_CONST:
    n42_pushbits(c,n42_double_bits((double)op.value));break;
   case I38_NUM_CONST:
    movimm(c,op.value);emit8(c,0x50);break;
   case I31_LOCAL:load(c,op.arg);emit8(c,0x50);break;
   case I31_SET:emit8(c,0x58);
    if(b->local[op.arg].type==T_INT)n42_check_integer(c);
    store(c,op.arg);break;
   case I31_SETCONST:
    movimm(c,(int64_t)n42_double_bits((double)op.value));store(c,op.arg);break;
   case I31_MOVLOCAL:
    load(c,(int)op.value);
    if(b->local[op.arg].type==T_INT)n42_check_integer(c);
    store(c,op.arg);break;
   case I31_NEG:case I38_UNARY:
    emit8(c,0x58);
    if(op.op==I31_NEG||op.arg==1)n42_negate(c);else n42_not(c);
    emit8(c,0x50);break;
   case I31_NOT:
    emit8(c,0x58);n42_not(c);emit8(c,0x50);break;
   case I31_ADD:case I31_SUB:case I31_MUL:case I31_DIV:case I31_MOD:
   case I31_LT:case I31_LE:case I31_GT:case I31_GE:
   case I31_EQ:case I31_NE:case I38_BIN:
    n42_bin(c,op.op==I38_BIN?op.arg:op.op,1,0);
    emit8(c,0x50);break;
   case I31_ADDC:case I31_SUBC:case I31_MULC:case I31_MODC:
   case I31_CMPC:
    emit8(c,0x58);
    n42_bin(c,op.op==I31_ADDC?I31_ADD:
      op.op==I31_SUBC?I31_SUB:op.op==I31_MULC?I31_MUL:
      op.op==I31_MODC?I31_MOD:op.arg,0,op.value);
    emit8(c,0x50);break;
   case I31_IADD:case I31_ISUB:case I31_IMUL:case I31_IMOD:
    load(c,op.arg);
    n42_bin(c,op.op==I31_IADD?I31_ADD:
      op.op==I31_ISUB?I31_SUB:op.op==I31_IMUL?I31_MUL:
      I31_MOD,0,op.value);
    if(b->local[op.arg].type==T_INT)n42_check_integer(c);
    store(c,op.arg);break;
   case I31_CALL:{
    if(ncalls>=N3IR31_MAX){bad(c,"native-num call patch overflow");break;}
    emit8(c,0xE8);size_t at=c->n;u32(c,0);
    calls[ncalls].at=at;calls[ncalls].target=op.arg;ncalls++;
    const int argc=(int)op.value;
    if(argc){
     const unsigned char adjust[]={0x48,0x83,0xC4,(unsigned char)(argc*8)};
     seq(c,adjust,sizeof(adjust));
    }
    emit8(c,0x50);break;
   }
   case I31_JUMP:case I31_JZERO:{
    if(nbranches>=N3IR31_MAX){bad(c,"native-num branch patch overflow");break;}
    if(op.op==I31_JZERO){
     const unsigned char test[]={0x58,0x48,0x85,0xC0};
     seq(c,test,sizeof(test));
    }
    size_t at;
    if(op.op==I31_JUMP){emit8(c,0xE9);at=c->n;u32(c,0);}
    else at=jcc(c,0x84);
    patches[nbranches].at=at;
    patches[nbranches].fn=fn;
    patches[nbranches].label=op.arg;
    nbranches++;break;
   }
   case I31_PRINT:
    emit8(c,0x58);n42_to_signed_integer(c);print_int(c);break;
   case I38_PRINT:
    emit8(c,0x58);n42_print_num(c);break;
   case I31_RETURN:
    emit8(c,0x58);
    if(m->return_types[fn]==T_INT)n42_check_integer(c);
    if(c->in_main){
     n42_to_signed_integer(c);
     const unsigned char check[]={0x48,0x3D,0xFF,0x00,0x00,0x00};
     seq(c,check,sizeof(check));failure(c,0x87);
     exit_process(c,0);
    }else{
     const unsigned char ep[]={0x48,0x89,0xEC,0x5D,0x41,0x5C,
                               0x5F,0x5B,0xC3};
     seq(c,ep,sizeof(ep));
    }
    break;
   case I38_DROP:emit8(c,0x58);break;
   case I39_CLEAR:break; /* no managed pointers in this native numeric ABI */
   default:bad(c,"native-num unsupported IR opcode");break;
   }
  }
  /* Fail on accidental fallthrough before the next function. */
  if(!c->err){
   const unsigned char reset[]={
    0x48,0x89,0xEC,0x48,0x83,0xE4,0xF0,0x48,0x83,0xEC,0x30
   };seq(c,reset,sizeof(reset));exit_process(c,2);
  }
 }
 for(int i=0;i<nbranches&&!c->err;i++)
  rel(c,patches[i].at,labels[patches[i].fn][patches[i].label]);
 for(int i=0;i<ncalls&&!c->err;i++)
  rel(c,calls[i].at,entries[calls[i].target]);
 const size_t fail_target=c->n;
 const unsigned char reset[]={
  0x48,0x89,0xEC,0x48,0x83,0xE4,0xF0,0x48,0x83,0xEC,0x30
 };
 seq(c,reset,sizeof(reset));exit_process(c,2);
 for(int i=0;i<c->nfail&&!c->err;i++)rel(c,c->fail[i],fail_target);
 /* image_pe uses only KERNEL32 imports here; no CRT/GC dependency. */
 const int ok=!c->err&&image_pe(c,dest);
 if(c->err)fprintf(stderr,"[NOD3 native-num] %s\n",c->msg);
 free(c);return ok;
}
#endif
