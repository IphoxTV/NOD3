/* GP33 opt-in AMD64 virtual-stack-top cache in RAX.
 * No new parser or IR: consumes GP31/GP32 canonical N3TIR-body-v2.
 * Invariant: when *top_cached==1, RAX holds the virtual evaluation top;
 * the machine RSP contains only deeper virtual stack values.
 * Branch targets and function boundaries must have an empty evaluation stack.
 * Calls spill RAX before CALL because the callee may clobber it.
 */
#ifndef N3IR33_VREG_H
#define N3IR33_VREG_H
static int n3ir33_active=0;
typedef struct{int pushes_avoided,pops_avoided,binary_reg_ops,immediate_reg_ops,spills_at_calls,branch_fusions;}N3IR33Stats;
static N3IR33Stats n3ir33_stats;
static void n3ir33_binary(Compiler*c,int op){
 /* RAX = right operand, RCX = left operand popped from physical eval stack. */
 emit8(c,0x59); /* pop rcx */
 if(op==I31_ADD||op==I31_SUB||op==I31_MUL){
  if(op==I31_MUL){
   const unsigned char mul[]={0x48,0x0F,0xAF,0xC8};seq(c,mul,sizeof(mul));
  }else{
   const unsigned char arith[]={0x48,(unsigned char)(op==I31_ADD?0x01:0x29),0xC1};
   seq(c,arith,sizeof(arith));
  }
  failure(c,0x80);
  {const unsigned char move[]={0x48,0x89,0xC8};seq(c,move,sizeof(move));}
  bounds(c);
 }else if(op==I31_DIV||op==I31_MOD){
  {const unsigned char prep[]={0x49,0x89,0xC2,0x4D,0x85,0xD2};seq(c,prep,sizeof(prep));}
  failure(c,0x84);
  {const unsigned char divide[]={0x48,0x89,0xC8,0x48,0x99,0x49,0xF7,0xFA};
   seq(c,divide,sizeof(divide));}
  if(op==I31_DIV){
   const unsigned char check[]={0x48,0x85,0xD2};seq(c,check,sizeof(check));
   failure(c,0x85);
  }else{
   const unsigned char rem[]={0x48,0x89,0xD0};seq(c,rem,sizeof(rem));
  }
  bounds(c);
 }else{
  const unsigned char cmp[]={0x48,0x39,0xC1};seq(c,cmp,sizeof(cmp));
  const unsigned char set=op==I31_LT?0x9C:op==I31_LE?0x9E:
   op==I31_GT?0x9F:op==I31_GE?0x9D:
   op==I31_EQ?0x94:0x95;
  const unsigned char sequence[]={0x0F,set,0xC0,0x48,0x0F,0xB6,0xC0};
  seq(c,sequence,sizeof(sequence));
 }
 n3ir33_stats.pops_avoided++;
 n3ir33_stats.binary_reg_ops++;
}
static int n3ir33_data_op(Compiler*c,N3IR31Op op,int*cached){
 switch(op.op){
  case I31_CONST:
  case I31_LOCAL:
   if(*cached){emit8(c,0x50);n3ir33_stats.spills_at_calls+=0;}
   if(op.op==I31_CONST)movimm(c,op.value);
   else load(c,op.arg);
   *cached=1;n3ir33_stats.pushes_avoided++;break;
  case I31_SET:
   if(!*cached){bad(c,"GP33 store with empty virtual top");return 1;}
   store(c,op.arg);*cached=0;
   n3ir33_stats.pops_avoided++;break;
  case I31_SETCONST:movimm(c,op.value);store(c,op.arg);break;
  case I31_MOVLOCAL:load(c,(int)op.value);store(c,op.arg);break;
  case I31_IADD:case I31_ISUB:
   load(c,op.arg);
   if(op.value<=INT32_MAX)
    gp28_checked_addsub_imm(c,op.op==I31_ISUB,(uint32_t)op.value);
   else{
    emit8(c,0x49);emit8(c,0xBA);u64(c,(uint64_t)op.value);
    {const unsigned char a[]={0x4C,(unsigned char)(op.op==I31_IADD?0x01:0x29),0xD0};
     seq(c,a,sizeof(a));}
    failure(c,0x80);bounds(c);
   }
   store(c,op.arg);break;
  case I31_IMUL:
   load(c,op.arg);
   if(op.value<=INT32_MAX)gp28_checked_imul_imm(c,op.value);
   else{
    emit8(c,0x49);emit8(c,0xBA);u64(c,(uint64_t)op.value);
    {const unsigned char a[]={0x49,0x0F,0xAF,0xC2};seq(c,a,sizeof(a));}
    failure(c,0x80);bounds(c);
   }
   store(c,op.arg);break;
  case I31_IMOD:
   load(c,op.arg);
   {const unsigned char mov[]={0x48,0x89,0xC1};seq(c,mov,sizeof(mov));}
   mod_constant(c,(uint64_t)op.value);
   store(c,op.arg);break;
  case I31_NEG:
   if(!*cached){bad(c,"GP33 unary neg with empty top");return 1;}
   {const unsigned char neg[]={0x48,0xF7,0xD8};seq(c,neg,sizeof(neg));}
   failure(c,0x80);bounds(c);n3ir33_stats.immediate_reg_ops++;break;
  case I31_NOT:
   if(!*cached){bad(c,"GP33 unary not with empty top");return 1;}
   {const unsigned char neg[]={0x48,0x85,0xC0,0x0F,0x94,0xC0,
     0x48,0x0F,0xB6,0xC0};seq(c,neg,sizeof(neg));}
   n3ir33_stats.immediate_reg_ops++;break;
  case I31_MODC:
   if(!*cached){bad(c,"GP33 mod constant with empty top");return 1;}
   {const unsigned char mov[]={0x48,0x89,0xC1};seq(c,mov,sizeof(mov));}
   mod_constant(c,(uint64_t)op.value);
   n3ir33_stats.immediate_reg_ops++;break;
  case I31_ADDC:case I31_SUBC:
   if(!*cached){bad(c,"GP33 add/sub constant with empty top");return 1;}
   if(op.value<=INT32_MAX)
    gp28_checked_addsub_imm(c,op.op==I31_SUBC,(uint32_t)op.value);
   else{
    emit8(c,0x49);emit8(c,0xBA);u64(c,(uint64_t)op.value);
    {const unsigned char a[]={0x4C,(unsigned char)(op.op==I31_ADDC?0x01:0x29),0xD0};
     seq(c,a,sizeof(a));}
    failure(c,0x80);bounds(c);
   }
   n3ir33_stats.immediate_reg_ops++;break;
  case I31_MULC:
   if(!*cached){bad(c,"GP33 multiply constant with empty top");return 1;}
   if(op.value<=INT32_MAX)gp28_checked_imul_imm(c,op.value);
   else{
    emit8(c,0x49);emit8(c,0xBA);u64(c,(uint64_t)op.value);
    {const unsigned char a[]={0x49,0x0F,0xAF,0xC2};seq(c,a,sizeof(a));}
    failure(c,0x80);bounds(c);
   }
   n3ir33_stats.immediate_reg_ops++;break;
  case I31_CMPC:{
   if(!*cached){bad(c,"GP33 compare constant with empty top");return 1;}
   gp28_cmp_large_literal(c,op.value);
   const unsigned cond=op.arg==I31_LT?0x9C:op.arg==I31_LE?0x9E:
     op.arg==I31_GT?0x9F:op.arg==I31_GE?0x9D:
     op.arg==I31_EQ?0x94:0x95;
   gp28_cmp_result(c,cond);
   n3ir33_stats.immediate_reg_ops++;break;
  }
  case I31_ADD:case I31_SUB:case I31_MUL:case I31_DIV:case I31_MOD:
  case I31_LT:case I31_LE:case I31_GT:case I31_GE:case I31_EQ:case I31_NE:
   if(!*cached){bad(c,"GP33 binary operator with empty top");return 1;}
   n3ir33_binary(c,op.op);
   break;
  default:return 0;
 }
 return 1;
}
#endif
