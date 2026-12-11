/* GP32: conservative IR liveness and local-register-like peephole lowering.
 * Reuses N3TIR-body-v2 and both existing backend implementations.
 * Preserve side effects and arithmetic failures: ONLY remove const/load
 * producers of dead stores. Do not erase operations that can trap or call.
 */
#ifndef N3IR32_OPTIMIZER_H
#define N3IR32_OPTIMIZER_H
#include <stdint.h>
typedef struct{
 int functions,initial_ops,final_ops,dead_stores,copy_fusions,constant_fusions,
     inplace_fusions,live_iterations,declared_labels;
} N3IR32Stats;
static N3IR32Stats n3ir32_stats;
static uint64_t n3ir32_use(const N3IR31Op*op){
 if(op->op==I31_LOCAL||op->op==I31_MOVLOCAL)
  return UINT64_C(1)<<(op->op==I31_LOCAL?op->arg:(int)op->value);
 if(op->op>=I31_IADD&&op->op<=I31_IMOD)
  return UINT64_C(1)<<op->arg;
 return 0;
}
static uint64_t n3ir32_def(const N3IR31Op*op){
 if(op->op==I31_SET||op->op==I31_SETCONST||op->op==I31_MOVLOCAL||
    (op->op>=I31_IADD&&op->op<=I31_IMOD))
  return UINT64_C(1)<<op->arg;
 return 0;
}
static int n3ir32_liveness(const N3IR31*body,uint64_t*after,int*iterations){
 uint64_t*in=(uint64_t*)calloc((size_t)body->count,sizeof(uint64_t));
 uint64_t*out=(uint64_t*)calloc((size_t)body->count,sizeof(uint64_t));
 if(!in||!out){free(in);free(out);return 0;}
 int labels[N3IR31_LABELS];
 for(int k=0;k<N3IR31_LABELS;k++)labels[k]=-1;
 for(int i=0;i<body->count;i++)
  if(body->ops[i].op==I31_LABEL)labels[body->ops[i].arg]=i;
 for(int pass=0;pass<body->count+2;pass++){
  int changed=0;
  for(int i=body->count-1;i>=0;i--){
   const N3IR31Op*op=&body->ops[i];
   uint64_t live=0;
   if(op->op!=I31_RETURN&&op->op!=I31_JUMP&&i+1<body->count)
    live|=in[i+1];
   if(op->op==I31_JUMP||op->op==I31_JZERO){
    int target=labels[op->arg];
    if(target>=0)live|=in[target];
   }
   const uint64_t next=n3ir32_use(op)|(live&~n3ir32_def(op));
   if(live!=out[i]||next!=in[i]){changed=1;out[i]=live;in[i]=next;}
  }
  *iterations=pass+1;
  if(!changed)break;
 }
 for(int i=0;i<body->count;i++)after[i]=out[i];
 free(in);free(out);
 return 1;
}
static int n3ir32_optimize(N3IR31Module*mod){
 memset(&n3ir32_stats,0,sizeof(n3ir32_stats));
 for(int fn=0;fn<mod->count;fn++){
  N3IR31*body=&mod->functions[fn];
  n3ir32_stats.functions++;
  n3ir32_stats.initial_ops+=body->count;
  n3ir32_stats.declared_labels+=body->labels;
  uint64_t*live=(uint64_t*)calloc((size_t)body->count,sizeof(uint64_t));
  N3IR31Op*newops=(N3IR31Op*)calloc((size_t)body->count,sizeof(N3IR31Op));
  if(!live||!newops){free(live);free(newops);return 0;}
  int passes=0;
  if(!n3ir32_liveness(body,live,&passes)){free(live);free(newops);return 0;}
  n3ir32_stats.live_iterations+=passes;
  int used=0;
  for(int i=0;i<body->count;){
   if(i+1<body->count&&body->ops[i+1].op==I31_SET&&
      (body->ops[i].op==I31_CONST||body->ops[i].op==I31_LOCAL)){
    const N3IR31Op before=body->ops[i],dest=body->ops[i+1];
    const uint64_t bit=UINT64_C(1)<<dest.arg;
    if(!(live[i+1]&bit)||
       (before.op==I31_LOCAL&&before.arg==dest.arg)){
     n3ir32_stats.dead_stores++;
     i+=2;continue;
    }
    N3IR31Op after=dest;
    if(before.op==I31_CONST){
     after.op=I31_SETCONST;after.value=before.value;
     n3ir32_stats.constant_fusions++;
    }else{
     after.op=I31_MOVLOCAL;after.value=before.arg;
     n3ir32_stats.copy_fusions++;
    }
    newops[used++]=after;i+=2;continue;
   }
   if(i+2<body->count&&body->ops[i].op==I31_LOCAL&&
      body->ops[i+2].op==I31_SET &&
      body->ops[i].arg==body->ops[i+2].arg){
    const int arithmetic=body->ops[i+1].op;
    int optimized=arithmetic==I31_ADDC?I31_IADD:
      arithmetic==I31_SUBC?I31_ISUB:
      arithmetic==I31_MULC?I31_IMUL:
      arithmetic==I31_MODC?I31_IMOD:0;
    if(optimized){
     N3IR31Op after=body->ops[i+2];
     after.op=optimized;after.value=body->ops[i+1].value;
     newops[used++]=after;
     n3ir32_stats.inplace_fusions++;
     i+=3;continue;
    }
   }
   newops[used++]=body->ops[i++];
  }
  memcpy(body->ops,newops,(size_t)used*sizeof(N3IR31Op));
  body->count=used;
  n3ir32_stats.final_ops+=used;
  free(live);free(newops);
 }
 return 1;
}
#endif
