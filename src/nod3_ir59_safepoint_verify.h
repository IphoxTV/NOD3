/* N3TIR59 — independent post-optimizer CFG stack-depth validation.
 *
 * The parser marks only labels at which its virtual evaluation stack
 * was empty; this validator independently recomputes every REACHABLE
 * instruction's operand depth AFTER GP32 peephole optimization and
 * rejects any disagreement across control-flow joins. Both regular
 * and short-circuit labels are visited; only marked empty labels
 * become automatic GC safepoints.
 *
 * This verifier proves the IR operand-stack invariant, not global
 * completeness of conservative stack roots for arbitrary native code.
 */
#ifndef NOD3_IR59_SAFEPOINT_VERIFY_H
#define NOD3_IR59_SAFEPOINT_VERIFY_H
static int n59_stack_delta(const N3IR31Op*o){
 switch(o->op){
 case I31_LABEL:case I31_JUMP:case I31_SETCONST:case I31_MOVLOCAL:
 case I31_NEG:case I31_NOT:case I31_MODC:case I31_ADDC:
 case I31_SUBC:case I31_MULC:case I31_CMPC:
 case I31_IADD:case I31_ISUB:case I31_IMUL:case I31_IMOD:
 case I35_STRLEN:case I38_UNARY:case I39_RECORD_GET:
 case I39_CLEAR:case I85_TICK:return 0;
 case I31_CONST:case I31_LOCAL:case I35_LITERAL:
 case I38_NUM_CONST:case I38_NIL_CONST:
 case I38_BOOL_CONST:return 1;
 case I31_SET:case I31_JZERO:case I31_PRINT:case I31_RETURN:
 case I35_PRINT_TEXT:case I38_PRINT:case I38_DROP:return -1;
 case I31_ADD:case I31_SUB:case I31_MUL:case I31_DIV:
 case I31_MOD:case I31_LT:case I31_LE:case I31_GT:
 case I31_GE:case I31_EQ:case I31_NE:case I35_CONCAT:
 case I35_EQ:case I35_NE:case I38_INDEX:
 case I38_BIN:return -1;
 case I31_CALL:case I38_BUILTIN:case I39_RECORD_NEW:
  if(o->op==I38_BUILTIN&&(o->arg==N3B_CHECK||o->arg==N3B_CAP_CHECK||
     o->arg==N3B_HASH))return 0; /* hash value=kind, one operand */
  if(o->value<0||o->value>GP_MAXARGS)return 999;
  return 1-(int)o->value;
 case I41_GRAPH:
  return (o->value>=0&&(o->value&65535)<=GP_MAXARGS)?
    1-(int)(o->value&65535):999;
 case I39_RECORD_SET:return -2;
 default:return 999;
 }
}
/* Check the minimum input arity, not only the net stack delta.
 * A binary operation at depth one would otherwise pass delta=-1
 * although the emitter must pop two operands.
 */
static int n59_stack_required(const N3IR31Op*o){
 switch(o->op){
 case I31_NEG:case I31_NOT:case I31_MODC:case I31_ADDC:
 case I31_SUBC:case I31_MULC:case I31_CMPC:
 case I35_STRLEN:case I38_UNARY:case I39_RECORD_GET:
 case I31_SET:case I31_JZERO:case I31_PRINT:case I31_RETURN:
 case I35_PRINT_TEXT:case I38_PRINT:case I38_DROP:return 1;
 case I31_ADD:case I31_SUB:case I31_MUL:case I31_DIV:
 case I31_MOD:case I31_LT:case I31_LE:case I31_GT:
 case I31_GE:case I31_EQ:case I31_NE:case I35_CONCAT:
 case I35_EQ:case I35_NE:case I38_INDEX:case I38_BIN:
 case I39_RECORD_SET:return 2;
 case I31_CALL:case I38_BUILTIN:case I39_RECORD_NEW:
  if(o->op==I38_BUILTIN&&(o->arg==N3B_CHECK||o->arg==N3B_CAP_CHECK||
     o->arg==N3B_HASH))return 1;
  return o->value>=0&&o->value<=GP_MAXARGS?(int)o->value:999;
 case I41_GRAPH:
  return o->value>=0&&(o->value&65535)<=GP_MAXARGS?
   (int)(o->value&65535):999;
 default:return 0;
 }
}
static int n59_verify_safepoints(const N3IR31Module*m,
 char*error,size_t capacity,int*certified,int*unmarked){
 if(certified)*certified=0;
 if(unmarked)*unmarked=0;
 if(!m)return 0;
 for(int fn=0;fn<m->count;fn++){
  const N3IR31*b=&m->functions[fn];
  int labels[N3IR31_LABELS];
  int depth[N3IR31_MAX],queue[N3IR31_MAX];
  for(int i=0;i<N3IR31_LABELS;i++)labels[i]=-1;
  for(int i=0;i<N3IR31_MAX;i++)depth[i]=-1;
  for(int i=0;i<b->count;i++){
   const N3IR31Op*o=&b->ops[i];
   if(o->op==I31_LABEL){
    if(o->arg<0||o->arg>=N3IR31_LABELS||
       labels[o->arg]>=0||(o->value!=0&&o->value!=1)){
     snprintf(error,capacity,"N3TIR59 malformed/duplicate safe label in %s",
      m->names[fn]);return 0;
    }
    labels[o->arg]=i;
   }
  }
  if(b->count<1||b->ops[0].op!=I31_LABEL||
     b->ops[0].value!=1){
   snprintf(error,capacity,"N3TIR59 function %s missing certified entry label",
    m->names[fn]);return 0;
  }
  int head=0,tail=0;depth[0]=0;queue[tail++]=0;
  while(head<tail){
   const int ip=queue[head++],before=depth[ip];
   const N3IR31Op*o=&b->ops[ip];
   const int delta=n59_stack_delta(o);
   const int required=n59_stack_required(o);
   if(delta==999||required==999){
    snprintf(error,capacity,"N3TIR59 unsupported IR effect %s at %s:%d",
     n3ir31_name(o->op),m->names[fn],o->line);return 0;
   }
   if(before<required){
    snprintf(error,capacity,
     "N3TIR59 IR operand underflow in %s:%d: %s requires %d, has %d",
     m->names[fn],o->line,n3ir31_name(o->op),required,before);
    return 0;
   }
   /* maturita2 B: reachable fallthrough is not a stack-safety
    * violation. std json/csv/regex end functions with
    * while(true){...return...} whose loop-exit label is the last
    * op; the depth at that label is verified like any other, and
    * the emitter's per-function fallthrough trap (reset RSP from
    * RBP, ExitProcess 2) is exactly General's runtime
    * "missing return" exit 2 if control ever reaches it. The
    * non-auto-GC tagged profiles already accepted this shape. */
   int after=before+delta;
   if(after<0||after>N3IR31_STACK){
    snprintf(error,capacity,"N3TIR59 operand depth out of bounds in %s:%d",
     m->names[fn],o->line);return 0;
   }
   if(o->op==I31_LABEL){
    if(o->value==1){
     if(before!=0){
      snprintf(error,capacity,
       "N3TIR59 unsafe safepoint in %s label %d: %d live stack operands",
       m->names[fn],o->arg,before);return 0;
     }
     if(certified)(*certified)++;
    }else if(unmarked)(*unmarked)++;
   }
   int next[2],count=0;
   if(o->op==I31_JUMP||o->op==I31_JZERO){
    if(o->arg<0||o->arg>=N3IR31_LABELS||labels[o->arg]<0){
     snprintf(error,capacity,"N3TIR59 dangling branch in %s",m->names[fn]);
     return 0;
    }
    next[count++]=labels[o->arg];
   }
   if(o->op!=I31_RETURN&&o->op!=I31_JUMP&&ip+1<b->count)
    next[count++]=ip+1;
   for(int k=0;k<count;k++){
    const int at=next[k];
    if(depth[at]==-1){
     depth[at]=after;
     if(tail>=N3IR31_MAX){
      snprintf(error,capacity,"N3TIR59 verifier queue exhausted");
      return 0;
     }
     queue[tail++]=at;
    }else if(depth[at]!=after){
     snprintf(error,capacity,
      "N3TIR59 CFG stack join mismatch in %s at IR %d: %d != %d",
      m->names[fn],at,depth[at],after);return 0;
    }
   }
  }
 }
 return 1;
}
#endif
