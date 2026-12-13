/* GP31 lowerers for the same validated N3IR31 operation stream.
 * Must be included after nod3c.c (General frontend/tokenizer) and
 * nod3_native_pe64_gp29.c (Win64 direct PE binary writer).
 */
#ifndef NOD3_GP31_EMITTER_INCLUDED
#define NOD3_GP31_EMITTER_INCLUDED
#include "nod3_ir31_core.h"
#ifdef N3IR32_FEATURE
#include "nod3_ir32_opt.h"
static int n3ir32_active=0;
#endif
static int n3ir31_emit_c(const N3IR31Module*module,const char*destination){
 if(!module||!destination||strlen(destination)>3800)return 0;
 char temp[4096];
 if(snprintf(temp,sizeof(temp),"%s.n3tmp.%lu",destination,
        (unsigned long)GetCurrentProcessId())<0)return 0;
 FILE*f=fopen(temp,"wb");if(!f)return 0;
 fputs("/* N3TIR-body-v2: multifun C11 from shared typed basic-block IR. */\n"
  "#include <stdint.h>\n#include <stdio.h>\n"
  "#define SAFE 9007199254740991LL\n"
  "static int n3err=0;\n",f);
 for(int i=0;i<module->count;i++){
  fprintf(f,"static int64_t n3fn%d(",i);
  for(int a=0;a<module->argc[i];a++)fprintf(f,"%sint64_t a%d",a?",":"",a);
  if(!module->argc[i])fputs("void",f);
  fputs(");\n",f);
 }
 for(int fn=0;fn<module->count;fn++){
  const N3IR31*m=&module->functions[fn];
  fprintf(f,"static int64_t n3fn%d(",fn);
  for(int a=0;a<module->argc[fn];a++)fprintf(f,"%sint64_t a%d",a?",":"",a);
  if(!module->argc[fn])fputs("void",f);
  fputs("){\nint64_t s[128]={0},v[64]={0};int sp=0;\n(void)v;\n",f);
  for(int a=0;a<module->argc[fn];a++)fprintf(f,"v[%d]=a%d;\n",a,a);
  fputs("goto B0;\n",f);
 for(int i=0;i<m->count;i++){
  const N3IR31Op*o=&m->ops[i];
  switch(o->op){
   case I31_LABEL:fprintf(f,"B%d:;\n",o->arg);break;
   case I31_CONST:fprintf(f,"s[sp++]=%" PRId64 "LL;\n",o->value);break;
   case I31_LOCAL:fprintf(f,"s[sp++]=v[%d];\n",o->arg);break;
   case I31_SET:fprintf(f,"v[%d]=s[--sp];\n",o->arg);break;
   case I31_SETCONST:
    fprintf(f,"v[%d]=%" PRId64 "LL;\n",o->arg,o->value);break;
   case I31_MOVLOCAL:
    fprintf(f,"v[%d]=v[%" PRId64 "];\n",o->arg,o->value);break;
   case I31_IADD:
    fprintf(f,"{int64_t a=v[%d];if(a>SAFE-%" PRId64 "LL){n3err=2;return 0;}"
      "v[%d]=a+%" PRId64 "LL;}\n",o->arg,o->value,o->arg,o->value);break;
   case I31_ISUB:
    fprintf(f,"{int64_t a=v[%d];if(a< -SAFE+%" PRId64 "LL){n3err=2;return 0;}"
      "v[%d]=a-%" PRId64 "LL;}\n",o->arg,o->value,o->arg,o->value);break;
   case I31_IMUL:
    if(o->value==0)fprintf(f,"v[%d]=0;\n",o->arg);
    else fprintf(f,"{int64_t a=v[%d],aa=a<0?-a:a;"
      "if(aa>SAFE/(%" PRId64 "LL)){n3err=2;return 0;}"
      "v[%d]=a*%" PRId64 "LL;}\n",o->arg,o->value,o->arg,o->value);
    break;
   case I31_IMOD:
    fprintf(f,"v[%d]%%=%" PRId64 "LL;\n",o->arg,o->value);break;
   case I31_NEG:
    fputs("s[sp-1]=-s[sp-1];\n",f);break;
   case I31_NOT:
    fputs("s[sp-1]=!s[sp-1];\n",f);break;
   case I31_MODC:
    fprintf(f,"s[sp-1]%%=%" PRId64 "LL;\n",o->value);break;
   case I31_ADDC:
    fprintf(f,"{int64_t a=s[sp-1];if(a>SAFE-%" PRId64 "LL){n3err=2;return 0;}"
      "s[sp-1]=a+%" PRId64 "LL;}\n",o->value,o->value);break;
   case I31_SUBC:
    fprintf(f,"{int64_t a=s[sp-1];if(a< -SAFE+%" PRId64 "LL){n3err=2;return 0;}"
      "s[sp-1]=a-%" PRId64 "LL;}\n",o->value,o->value);break;
   case I31_MULC:
    if(o->value==0)fputs("s[sp-1]=0;\n",f);
    else fprintf(f,"{int64_t a=s[sp-1],aa=a<0?-a:a;"
      "if(aa>SAFE/(%" PRId64 "LL)){n3err=2;return 0;}"
      "s[sp-1]=a*%" PRId64 "LL;}\n",o->value,o->value);
    break;
   case I31_CMPC:{
    const char*cmp=o->arg==I31_LT?"<":o->arg==I31_LE?"<=":
      o->arg==I31_GT?">":o->arg==I31_GE?">=":
      o->arg==I31_EQ?"==":"!=";
    fprintf(f,"s[sp-1]=(s[sp-1]%s%" PRId64 "LL);\n",cmp,o->value);
    break;
   }
   case I31_ADD:
    fputs("{int64_t b=s[--sp],a=s[--sp];"
      "if((b>0&&a>SAFE-b)||(b<0&&a< -SAFE-b)){n3err=2;return 0;}"
      "s[sp++]=a+b;}\n",f);break;
   case I31_SUB:
    fputs("{int64_t b=s[--sp],a=s[--sp];"
      "if((b<0&&a>SAFE+b)||(b>0&&a< -SAFE+b)){n3err=2;return 0;}"
      "s[sp++]=a-b;}\n",f);break;
   case I31_MUL:
    fputs("{int64_t b=s[--sp],a=s[--sp];"
      "int64_t aa=a<0?-a:a,bb=b<0?-b:b;"
      "if(bb!=0&&aa>SAFE/bb){n3err=2;return 0;}"
      "s[sp++]=a*b;}\n",f);break;
   case I31_DIV:
    fputs("{int64_t b=s[--sp],a=s[--sp];"
      "if(b==0||a%b!=0){n3err=2;return 0;}"
      "s[sp++]=a/b;}\n",f);break;
   case I31_MOD:
    fputs("{int64_t b=s[--sp],a=s[--sp];"
      "if(b==0){n3err=2;return 0;}s[sp++]=a%b;}\n",f);break;
   case I31_LT:case I31_LE:case I31_GT:case I31_GE:case I31_EQ:case I31_NE:{
    const char*cmp=o->op==I31_LT?"<":o->op==I31_LE?"<=":
      o->op==I31_GT?">":o->op==I31_GE?">=":
      o->op==I31_EQ?"==":"!=";
    fprintf(f,"{int64_t b=s[--sp],a=s[--sp];s[sp++]=(a%s b);}\n",cmp);
    break;
   }
   case I31_CALL:{
    const int argc=(int)o->value;
    fprintf(f,"{\n");
    for(int a=argc-1;a>=0;a--)
     fprintf(f,"int64_t arg%d_%d=s[--sp];\n",i,a);
    fprintf(f,"int64_t result_%d=n3fn%d(",i,o->arg);
    for(int a=0;a<argc;a++)
     fprintf(f,"%sarg%d_%d",a?",":"",i,a);
    fprintf(f,");\nif(n3err)return 0;\ns[sp++]=result_%d;\n}\n",i);
    break;
   }
   case I31_JUMP:fprintf(f,"goto B%d;\n",o->arg);break;
   case I31_JZERO:fprintf(f,"if(s[--sp]==0)goto B%d;\n",o->arg);break;
   case I31_PRINT:fputs("if(printf(\"%lld\\n\",(long long)s[--sp])<0){n3err=2;return 0;}\n",f);break;
   case I31_RETURN:fputs("return s[--sp];\n",f);break;
   default:fclose(f);remove(temp);return 0;
  }
 }
  /* Each function body has its own locals/evaluation stack. */
 if(m->count&&m->ops[m->count-1].op==I31_RETURN)fputs("}\n",f);
 else fputs("{n3err=2;return 0;}\n}\n",f);
 }
 fprintf(f,"int main(void){int64_t result=n3fn%d();return n3err?2:(int)result;}\n",module->main_index);
 int ok=fflush(f)==0 && _commit(_fileno(f))==0;
 if(fclose(f)!=0)ok=0;
 if(!ok||!MoveFileExA(temp,destination,
    MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
  remove(temp);return 0;
 }
 return 1;
}
static void n3ir31_machine_bin(Compiler*c,int op){
 const unsigned char pop[]={0x58,0x59};seq(c,pop,sizeof(pop)); /* pop rax;pop rcx */
 if(op==I31_ADD||op==I31_SUB||op==I31_MUL){
  if(op==I31_MUL){const unsigned char ins[]={0x48,0x0F,0xAF,0xC8};seq(c,ins,sizeof(ins));}
  else{const unsigned char ins[]={0x48,(unsigned char)(op==I31_ADD?0x01:0x29),0xC1};
   seq(c,ins,sizeof(ins));}
  failure(c,0x80);
  {const unsigned char mv[]={0x48,0x89,0xC8};seq(c,mv,sizeof(mv));}
  bounds(c);
 }else if(op==I31_DIV||op==I31_MOD){
  {const unsigned char d[]={0x49,0x89,0xC2,0x4D,0x85,0xD2};seq(c,d,sizeof(d));}
  failure(c,0x84); /* zero divisor */
  {const unsigned char d[]={0x48,0x89,0xC8,0x48,0x99,0x49,0xF7,0xFA};seq(c,d,sizeof(d));}
  if(op==I31_DIV){
   const unsigned char check[]={0x48,0x85,0xD2};seq(c,check,sizeof(check));
   failure(c,0x85); /* remainder, not integral */
  }else{
   const unsigned char remainder[]={0x48,0x89,0xD0};seq(c,remainder,sizeof(remainder));
  }
  bounds(c);
 }else{
  const unsigned char cmp[]={0x48,0x39,0xC1};seq(c,cmp,sizeof(cmp));
  const unsigned char code=op==I31_LT?0x9C:op==I31_LE?0x9E:
   op==I31_GT?0x9F:op==I31_GE?0x9D:
   op==I31_EQ?0x94:0x95;
  const unsigned char set[]={0x0F,code,0xC0,0x48,0x0F,0xB6,0xC0};
  seq(c,set,sizeof(set));
 }
 emit8(c,0x50); /* push result */
}
/* GP31 direct PE64: the same IR instructions/CFG used by GP31 C11. */
#define N3IR31_PATCH_CAP 4096
#ifdef N3IR33_FEATURE
#include "nod3_ir33_vreg.h"
#endif
#ifdef N3IR34_FEATURE
#include "nod3_ir34_io.h"
#endif
#ifdef N3IR35_FEATURE
#include "nod3_ir35_native_text.h"
#endif
#ifdef N3IR36_FEATURE
#include "nod3_ir36_heap.h"
#endif
static int n3ir31_emit_pe(const N3IR31Module*module,const char*destination){
#ifdef N3IR33_FEATURE
 if(n3ir33_active)memset(&n3ir33_stats,0,sizeof(n3ir33_stats));
#endif
 Compiler*c=(Compiler*)calloc(1,sizeof(*c));
 if(!c)return 0;
 c->line=1;c->src="";c->hot_a=-1;c->hot_b=-1;
 struct BranchPatch {size_t at;int fn,label;} patches[N3IR31_PATCH_CAP];
 struct CallPatch {size_t at;int target;} calls[N3IR31_PATCH_CAP];
 /* M13: heap positions; 1024 functions x 512 labels would be 4 MiB
  * of compiler stack in the unified TU. */
 size_t*positions=(size_t*)calloc(
  (size_t)N3IR31_MAX_FUNCTIONS*N3IR31_LABELS,sizeof(size_t));
 if(!positions){free(c);return 0;}
 size_t entries[N3IR31_MAX_FUNCTIONS]={0};
 int npatch=0,ncall=0;
 for(int fn=0;fn<module->count&&!c->err;fn++){
  const N3IR31*m=&module->functions[fn];
  entries[fn]=c->n;
  c->in_main=fn==module->main_index;
  if(c->in_main)c->entry=c->n;
  c->nvars=m->vars;c->hot_a=-1;c->hot_b=-1;
#ifdef N3IR34_FEATURE
  c->state_io_enabled=n3ir34_active&&module->state_path[0]!=0;
  if(c->state_io_enabled)strcpy(c->state_path,module->state_path);
#endif
#ifdef N3IR35_FEATURE
  if(n3ir35_active){
   c->text_enabled=1;
   c->state_io_enabled=1; /* extends existing 9 KERNEL32 imports */
   c->text_files=module->text_files;
   c->text_literals=module->text_literals;
   c->text_buffers=module->text_buffers;
   memcpy(c->text_file,module->text_file,sizeof(c->text_file));
   memcpy(c->text_literal,module->text_literal,sizeof(c->text_literal));
  }
#endif
#ifdef N3IR33_FEATURE
  int gp33_top=0;
#endif
  memset(c->vars,0,sizeof(c->vars));
  for(int j=0;j<m->vars;j++){
   c->vars[j].type=m->local[j].type;
   c->vars[j].mutable_=m->local[j].mutable;
   strcpy(c->vars[j].name,m->local[j].name);
  }
  /* Win64: save RBX,RDI,R12,RBP then set aligned stack and shadow space. */
  {const unsigned char pro[]={
   0x53,0x57,0x41,0x54,0x55,0x48,0x89,0xE5,
   0x48,0x83,0xE4,0xF0,0x48,0x81,0xEC};
   seq(c,pro,sizeof(pro));}
  int frame_extra=48;
#ifdef N3IR34_FEATURE
  if(c->state_io_enabled)frame_extra=64; /* 7th Win64 argument at [rsp+48] */
#endif
  u32(c,align_to((uint32_t)(m->vars*8+frame_extra),16));
  if(c->in_main){
   emit8(c,0x49);emit8(c,0xBD);u64(c,(uint64_t)N_SAFE);
   emit8(c,0x49);emit8(c,0xBE);u64(c,(uint64_t)-N_SAFE);
  }
  /* Arguments were pushed left-to-right by the caller. */
  for(int a=0;a<m->nargs;a++){
   const unsigned char get[]={0x48,0x8B,0x85};seq(c,get,sizeof(get));
   u32(c,(uint32_t)(40+8*(m->nargs-a-1)));
   store(c,a);
  }
 for(int i=0;i<m->count&&!c->err;i++){
  N3IR31Op op=m->ops[i];
#ifdef N3IR33_FEATURE
  /* Compare-to-branch fusion: the boolean is immediately consumed.
     Preserve exact comparison flags and jump directly on false. */
  if(n3ir33_active&&i+1<m->count&&m->ops[i+1].op==I31_JZERO&&
     (op.op==I31_CMPC||(op.op>=I31_LT&&op.op<=I31_NE))){
   if(!gp33_top){bad(c,"GP33 fused comparison without virtual top");break;}
   if(npatch>=N3IR31_PATCH_CAP){bad(c,"GP33 comparison branch table full");break;}
   int predicate=op.op==I31_CMPC?op.arg:op.op;
   if(op.op==I31_CMPC)gp28_cmp_large_literal(c,op.value);
   else{
    emit8(c,0x59); /* pop left into RCX, right stays in RAX */
    {const unsigned char cmp[]={0x48,0x39,0xC1};seq(c,cmp,sizeof(cmp));}
   }
   const unsigned false_opcode=predicate==I31_LT?0x8D:
    predicate==I31_LE?0x8F:predicate==I31_GT?0x8E:
    predicate==I31_GE?0x8C:predicate==I31_EQ?0x85:0x84;
   const size_t at=jcc(c,false_opcode);
   patches[npatch].at=at;patches[npatch].fn=fn;
   patches[npatch].label=m->ops[i+1].arg;npatch++;
   gp33_top=0;i++;
   n3ir33_stats.branch_fusions++;
   n3ir33_stats.pushes_avoided++;
   n3ir33_stats.pops_avoided+=2;
   continue;
  }
  if(n3ir33_active&&n3ir33_data_op(c,op,&gp33_top))continue;
#endif
#ifdef N3IR36_FEATURE
  if(n3ir36_active&&n36_emit(c,op,&gp33_top))continue;
#endif
#ifdef N3IR35_FEATURE
  if(n3ir35_active&&n35_emit_machine(c,op,&gp33_top))continue;
#endif
  switch(op.op){
   case I31_LABEL:
#ifdef N3IR33_FEATURE
    if(n3ir33_active&&gp33_top){bad(c,"GP33 cached value across CFG label");break;}
#endif
    positions[(size_t)fn*N3IR31_LABELS+op.arg]=c->n;break;
   case I31_CONST:movimm(c,op.value);emit8(c,0x50);break;
   case I31_LOCAL:load(c,op.arg);emit8(c,0x50);break;
   case I31_SET:emit8(c,0x58);store(c,op.arg);break;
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
    {const unsigned char mv[]={0x48,0x89,0xC1};seq(c,mv,sizeof(mv));}
    mod_constant(c,(uint64_t)op.value);
    store(c,op.arg);break;
   case I31_NEG:
    emit8(c,0x58);
    {const unsigned char neg[]={0x48,0xF7,0xD8};seq(c,neg,sizeof(neg));}
    failure(c,0x80);bounds(c);emit8(c,0x50);break;
   case I31_NOT:
    emit8(c,0x58);
    {const unsigned char neg[]={0x48,0x85,0xC0,0x0F,0x94,0xC0,
      0x48,0x0F,0xB6,0xC0};seq(c,neg,sizeof(neg));}
    emit8(c,0x50);break;
   case I31_MODC:
    emit8(c,0x59); /* pop rcx = dividend */
    mod_constant(c,(uint64_t)op.value);
    emit8(c,0x50);break;
   case I31_ADDC:case I31_SUBC:
    emit8(c,0x58); /* pop rax */
    if(op.value<=INT32_MAX)
     gp28_checked_addsub_imm(c,op.op==I31_SUBC,(uint32_t)op.value);
    else{
     emit8(c,0x49);emit8(c,0xBA);u64(c,(uint64_t)op.value);
     {const unsigned char a[]={0x4C,(unsigned char)(op.op==I31_ADDC?0x01:0x29),0xD0};
       seq(c,a,sizeof(a));}
     failure(c,0x80);bounds(c);
    }
    emit8(c,0x50);break;
   case I31_MULC:
    emit8(c,0x58);
    if(op.value<=INT32_MAX)gp28_checked_imul_imm(c,op.value);
    else{
     emit8(c,0x49);emit8(c,0xBA);u64(c,(uint64_t)op.value);
     {const unsigned char a[]={0x49,0x0F,0xAF,0xC2};seq(c,a,sizeof(a));}
     failure(c,0x80);bounds(c);
    }
    emit8(c,0x50);break;
   case I31_CMPC:{
    emit8(c,0x58);
    gp28_cmp_large_literal(c,op.value);
    const unsigned cond=op.arg==I31_LT?0x9C:op.arg==I31_LE?0x9E:
      op.arg==I31_GT?0x9F:op.arg==I31_GE?0x9D:
      op.arg==I31_EQ?0x94:0x95;
    gp28_cmp_result(c,cond);
    emit8(c,0x50);break;
   }
   case I31_ADD:case I31_SUB:case I31_MUL:case I31_DIV:case I31_MOD:
   case I31_LT:case I31_LE:case I31_GT:case I31_GE:case I31_EQ:case I31_NE:
    n3ir31_machine_bin(c,op.op);break;
   case I31_CALL:{
    if(ncall>=N3IR31_PATCH_CAP){bad(c,"too many function calls");break;}
#ifdef N3IR33_FEATURE
    if(n3ir33_active&&gp33_top){
     emit8(c,0x50);gp33_top=0;n3ir33_stats.spills_at_calls++;
    }
#endif
    emit8(c,0xE8);size_t at=c->n;u32(c,0);
    calls[ncall].at=at;calls[ncall].target=op.arg;ncall++;
    const int argc=(int)op.value;
    if(argc){const unsigned char pop[]={0x48,0x83,0xC4,(unsigned char)(argc*8)};
     seq(c,pop,sizeof(pop));}
#ifdef N3IR33_FEATURE
    if(n3ir33_active){gp33_top=1;n3ir33_stats.pushes_avoided++;}
    else emit8(c,0x50);
#else
    emit8(c,0x50);
#endif
    break;
   }
   case I31_JUMP:case I31_JZERO:{
#ifdef N3IR33_FEATURE
    if(n3ir33_active){
     if(op.op==I31_JUMP&&gp33_top){bad(c,"GP33 nonempty stack on unconditional branch");break;}
     if(op.op==I31_JZERO){
      if(!gp33_top){bad(c,"GP33 condition without virtual top");break;}
      gp33_top=0;n3ir33_stats.pops_avoided++;
     }
    }
#endif
    if(op.op==I31_JZERO){
#ifdef N3IR33_FEATURE
     if(!n3ir33_active)emit8(c,0x58);
#else
     emit8(c,0x58);
#endif
     /* condition is now in RAX */
     const unsigned char test[]={0x48,0x85,0xC0};seq(c,test,sizeof(test));
    }
    size_t at;
    if(op.op==I31_JUMP){emit8(c,0xE9);at=c->n;u32(c,0);}
    else at=jcc(c,0x84);
    if(npatch>=N3IR31_PATCH_CAP){bad(c,"too many CFG branches");break;}
    patches[npatch].at=at;patches[npatch].fn=fn;patches[npatch].label=op.arg;npatch++;
    break;
   }
   case I31_PRINT:
#ifdef N3IR33_FEATURE
    if(n3ir33_active){
     if(!gp33_top){bad(c,"GP33 print without value");break;}
     gp33_top=0;n3ir33_stats.pops_avoided++;
    }else emit8(c,0x58);
#else
    emit8(c,0x58);
#endif
    print_int(c);break;
#ifdef N3IR34_FEATURE
   case I31_STATE_LOAD:
    if(!n3ir34_active){bad(c,"GP34 state load in inactive mode");break;}
    if(gp33_top){emit8(c,0x50);gp33_top=0;}
    n3ir34_load(c);gp33_top=1;break;
   case I31_STATE_SAVE:
    if(!n3ir34_active||!gp33_top){bad(c,"GP34 state save needs cached int");break;}
    n3ir34_save(c);gp33_top=0;break;
#endif
   case I31_RETURN:
#ifdef N3IR33_FEATURE
    if(n3ir33_active){
     if(!gp33_top){bad(c,"GP33 return without value");break;}
     gp33_top=0;n3ir33_stats.pops_avoided++;
    }else emit8(c,0x58);
#else
    emit8(c,0x58);
#endif
    if(c->in_main)exit_process(c,0);
    else{
     const unsigned char ep[]={0x48,0x89,0xEC,0x5D,0x41,0x5C,0x5F,0x5B,0xC3};
     seq(c,ep,sizeof(ep));
    }
    break;
   default:bad(c,"unsupported GP31 machine operation");break;
  }
 }
  /* Unreachable function fallthrough: fail closed if control gets here. */
  if(!c->err){
   const unsigned char reset[]={0x48,0x89,0xEC,0x48,0x83,0xE4,0xF0,0x48,0x83,0xEC,0x30};
   seq(c,reset,sizeof(reset));exit_process(c,2);
  }
 }
 /* Resolve CFG edges and calls including forward and self-recursive edges. */
 for(int i=0;i<npatch&&!c->err;i++)
  rel(c,patches[i].at,positions[(size_t)patches[i].fn*N3IR31_LABELS+patches[i].label]);
 for(int i=0;i<ncall&&!c->err;i++)
  rel(c,calls[i].at,entries[calls[i].target]);
 const size_t fail_target=c->n;
 {const unsigned char reset[]={0x48,0x89,0xEC,0x48,0x83,0xE4,0xF0,0x48,0x83,0xEC,0x30};
  seq(c,reset,sizeof(reset));}
 exit_process(c,2);
 for(int i=0;i<c->nfail&&!c->err;i++)rel(c,c->fail[i],fail_target);
 int ok=!c->err&&image_pe(c,destination);
#ifdef N3IR33_FEATURE
 if(ok&&n3ir33_active)
  fprintf(stderr,"[GP33 vreg] pushes_avoided=%d pops_avoided=%d binary_reg=%d immediate_reg=%d call_spills=%d branch_fusions=%d\n",
   n3ir33_stats.pushes_avoided,n3ir33_stats.pops_avoided,
   n3ir33_stats.binary_reg_ops,n3ir33_stats.immediate_reg_ops,
   n3ir33_stats.spills_at_calls,n3ir33_stats.branch_fusions);
#endif
 if(c->err)fprintf(stderr,"[GP31 PE emitter] %s\n",c->msg);
 free(positions);free(c);return ok;
}
static int n3ir31_cli(int argc,char**argv){
 if(argc<3||argc>4)return 2;
 const char*mode=argv[1],*source=argv[2];
 const int dump=!strcmp(mode,"--ir-json");
 const int c11=!strcmp(mode,"--ir-c11");
 const int pe=!strcmp(mode,"--ir-native");
 if(!(dump||c11||pe)||(!dump&&argc!=4)||(dump&&argc!=3)){
  fprintf(stderr,"GP31 usage: --ir-json source.n3 | --ir-c11 source.n3 out.c | --ir-native source.n3 out.exe\n");
  return 2;
 }
 if(strlen(source)<4||_stricmp(source+strlen(source)-3,".n3"))return 2;
 if(!dump){
  const char*dest=argv[3];
  size_t n=strlen(dest);
  if(n<5||!strcmp(dest,source)||
    (c11&&_stricmp(dest+n-2,".c"))||
    (pe&&_stricmp(dest+n-4,".exe"))){
   fprintf(stderr,"[GP31] invalid target extension or source/target collision\n");
   return 2;
  }
 }
 GPParser*p=(GPParser*)calloc(1,sizeof(*p));
 N3IR31Module*m=(N3IR31Module*)calloc(1,sizeof(*m));
 if(!p||!m){free(p);free(m);return 2;}
 GPModules context={0};
 context.cap=4096;context.all=(GPToken*)calloc((size_t)context.cap,sizeof(GPToken));
 if(!context.all){free(p);free(m);return 2;}
 volatile int result=2;
 if(!setjmp(p->abort)){
  p->size=1;p->ts=(GPToken*)gp_track(p,calloc(1,sizeof(GPToken)));
  p->ts[0].line=1;p->ts[0].col=1;
  gp_import_module(p,&context,source,0,"");
  gp_release(p,p->ts);p->ts=context.all;p->size=context.count;
  gp_rewrite_namespaces(p);
  if(p->size>=GP_MAXTOK)gp_fail(p,"GP31 source token budget exhausted");
  GPToken*eof=&p->ts[p->size++];eof->kind=GP_END;eof->line=1;
  eof->col=1;eof->file_id=0;eof->s=NULL;gp_token_set(p,eof,"<eof>");
  p->pos=0;gp_signatures(p);
  n3ir31_parse(p,m);
#ifdef N3IR32_FEATURE
  if(n3ir32_active){
   if(!n3ir32_optimize(m))gp_fail(p,"GP32 liveness optimizer allocation error");
   fprintf(stderr,"[GP32 optimizer] ops %d -> %d, dead=%d const=%d copy=%d inplace=%d\n",
    n3ir32_stats.initial_ops,n3ir32_stats.final_ops,
    n3ir32_stats.dead_stores,n3ir32_stats.constant_fusions,
    n3ir32_stats.copy_fusions,n3ir32_stats.inplace_fusions);
  }
#endif
  int ok=dump?(n3ir31_json(m,stdout),1):
    c11?n3ir31_emit_c(m,argv[3]):n3ir31_emit_pe(m,argv[3]);
  result=ok?0:2;
 }
 if(result)fprintf(stderr,"[GP31 typed body IR] %s\n",p->error[0]?p->error:"emitter failed");
 for(int i=0;i<p->ntemps;i++)free(p->temps[i]);
 free(p->pending_allocation);
 gp_intern_free(p);
 free(p->temps);free(p->out.data);free(context.all);free(p);free(m);
 return (int)result;
}
#endif
