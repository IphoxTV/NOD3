/* GP30 lowerers for the same validated N3IR30 operation stream.
 * Must be included after nod3c.c (General frontend/tokenizer) and
 * nod3_native_pe64_gp29.c (Win64 direct PE binary writer).
 */
#ifndef NOD3_GP30_EMITTER_INCLUDED
#define NOD3_GP30_EMITTER_INCLUDED
#include "nod3_ir30_core.h"
static int n3ir30_emit_c(const N3IR30*m,const char*destination){
 if(!m||!destination||strlen(destination)>3800)return 0;
 char temp[4096];
 if(snprintf(temp,sizeof(temp),"%s.n3tmp.%lu",destination,
        (unsigned long)GetCurrentProcessId())<0)return 0;
 FILE*f=fopen(temp,"wb");if(!f)return 0;
 fputs("/* N3TIR-body-v1: C11 from shared typed basic-block IR; checked integers. */\n"
  "#include <stdint.h>\n#include <stdio.h>\n"
  "#define SAFE 9007199254740991LL\n"
  "int main(void){\nint64_t s[128]={0},v[64]={0};int sp=0;\n"
  "(void)v;\ngoto B0;\n",f);
 for(int i=0;i<m->count;i++){
  const N3IR30Op*o=&m->ops[i];
  switch(o->op){
   case I30_LABEL:fprintf(f,"B%d:;\n",o->arg);break;
   case I30_CONST:fprintf(f,"s[sp++]=%" PRId64 "LL;\n",o->value);break;
   case I30_LOCAL:fprintf(f,"s[sp++]=v[%d];\n",o->arg);break;
   case I30_SET:fprintf(f,"v[%d]=s[--sp];\n",o->arg);break;
   case I30_NEG:
    fputs("s[sp-1]=-s[sp-1];\n",f);break;
   case I30_NOT:
    fputs("s[sp-1]=!s[sp-1];\n",f);break;
   case I30_MODC:
    fprintf(f,"s[sp-1]%%=%" PRId64 "LL;\n",o->value);break;
   case I30_ADDC:
    fprintf(f,"{int64_t a=s[sp-1];if(a>SAFE-%" PRId64 "LL)return 2;"
      "s[sp-1]=a+%" PRId64 "LL;}\n",o->value,o->value);break;
   case I30_SUBC:
    fprintf(f,"{int64_t a=s[sp-1];if(a< -SAFE+%" PRId64 "LL)return 2;"
      "s[sp-1]=a-%" PRId64 "LL;}\n",o->value,o->value);break;
   case I30_MULC:
    if(o->value==0)fputs("s[sp-1]=0;\n",f);
    else fprintf(f,"{int64_t a=s[sp-1],aa=a<0?-a:a;"
      "if(aa>SAFE/(%" PRId64 "LL))return 2;"
      "s[sp-1]=a*%" PRId64 "LL;}\n",o->value,o->value);
    break;
   case I30_CMPC:{
    const char*cmp=o->arg==I30_LT?"<":o->arg==I30_LE?"<=":
      o->arg==I30_GT?">":o->arg==I30_GE?">=":
      o->arg==I30_EQ?"==":"!=";
    fprintf(f,"s[sp-1]=(s[sp-1]%s%" PRId64 "LL);\n",cmp,o->value);
    break;
   }
   case I30_ADD:
    fputs("{int64_t b=s[--sp],a=s[--sp];"
      "if((b>0&&a>SAFE-b)||(b<0&&a< -SAFE-b))return 2;"
      "s[sp++]=a+b;}\n",f);break;
   case I30_SUB:
    fputs("{int64_t b=s[--sp],a=s[--sp];"
      "if((b<0&&a>SAFE+b)||(b>0&&a< -SAFE+b))return 2;"
      "s[sp++]=a-b;}\n",f);break;
   case I30_MUL:
    fputs("{int64_t b=s[--sp],a=s[--sp];"
      "int64_t aa=a<0?-a:a,bb=b<0?-b:b;"
      "if(bb!=0&&aa>SAFE/bb)return 2;"
      "s[sp++]=a*b;}\n",f);break;
   case I30_DIV:
    fputs("{int64_t b=s[--sp],a=s[--sp];"
      "if(b==0||a%b!=0)return 2;"
      "s[sp++]=a/b;}\n",f);break;
   case I30_MOD:
    fputs("{int64_t b=s[--sp],a=s[--sp];"
      "if(b==0)return 2;s[sp++]=a%b;}\n",f);break;
   case I30_LT:case I30_LE:case I30_GT:case I30_GE:case I30_EQ:case I30_NE:{
    const char*cmp=o->op==I30_LT?"<":o->op==I30_LE?"<=":
      o->op==I30_GT?">":o->op==I30_GE?">=":
      o->op==I30_EQ?"==":"!=";
    fprintf(f,"{int64_t b=s[--sp],a=s[--sp];s[sp++]=(a%s b);}\n",cmp);
    break;
   }
   case I30_JUMP:fprintf(f,"goto B%d;\n",o->arg);break;
   case I30_JZERO:fprintf(f,"if(s[--sp]==0)goto B%d;\n",o->arg);break;
   case I30_PRINT:fputs("if(printf(\"%lld\\n\",(long long)s[--sp])<0)return 2;\n",f);break;
   case I30_RETURN:fputs("return (int)s[--sp];\n",f);break;
   default:fclose(f);remove(temp);return 0;
  }
 }
 /* Avoid unreachable-code warnings when the final IR instruction is return. */
 if(m->count&&m->ops[m->count-1].op==I30_RETURN)fputs("}\n",f);
 else fputs("return 2;\n}\n",f);
 int ok=fflush(f)==0 && _commit(_fileno(f))==0;
 if(fclose(f)!=0)ok=0;
 if(!ok||!MoveFileExA(temp,destination,
    MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
  remove(temp);return 0;
 }
 return 1;
}
static void n3ir30_machine_bin(Compiler*c,int op){
 const unsigned char pop[]={0x58,0x59};seq(c,pop,sizeof(pop)); /* pop rax;pop rcx */
 if(op==I30_ADD||op==I30_SUB||op==I30_MUL){
  if(op==I30_MUL){const unsigned char ins[]={0x48,0x0F,0xAF,0xC8};seq(c,ins,sizeof(ins));}
  else{const unsigned char ins[]={0x48,(unsigned char)(op==I30_ADD?0x01:0x29),0xC1};
   seq(c,ins,sizeof(ins));}
  failure(c,0x80);
  {const unsigned char mv[]={0x48,0x89,0xC8};seq(c,mv,sizeof(mv));}
  bounds(c);
 }else if(op==I30_DIV||op==I30_MOD){
  {const unsigned char d[]={0x49,0x89,0xC2,0x4D,0x85,0xD2};seq(c,d,sizeof(d));}
  failure(c,0x84); /* zero divisor */
  {const unsigned char d[]={0x48,0x89,0xC8,0x48,0x99,0x49,0xF7,0xFA};seq(c,d,sizeof(d));}
  if(op==I30_DIV){
   const unsigned char check[]={0x48,0x85,0xD2};seq(c,check,sizeof(check));
   failure(c,0x85); /* remainder, not integral */
  }else{
   const unsigned char remainder[]={0x48,0x89,0xD0};seq(c,remainder,sizeof(remainder));
  }
  bounds(c);
 }else{
  const unsigned char cmp[]={0x48,0x39,0xC1};seq(c,cmp,sizeof(cmp));
  const unsigned char code=op==I30_LT?0x9C:op==I30_LE?0x9E:
   op==I30_GT?0x9F:op==I30_GE?0x9D:
   op==I30_EQ?0x94:0x95;
  const unsigned char set[]={0x0F,code,0xC0,0x48,0x0F,0xB6,0xC0};
  seq(c,set,sizeof(set));
 }
 emit8(c,0x50); /* push result */
}
static int n3ir30_emit_pe(const N3IR30*m,const char*destination){
 Compiler*c=(Compiler*)calloc(1,sizeof(*c));
 if(!c)return 0;
 c->line=1;c->src="";c->hot_a=-1;c->hot_b=-1;c->nvars=m->vars;c->in_main=1;
 c->entry=0;
 for(int j=0;j<m->vars;j++){
  c->vars[j].type=m->local[j].type;
  c->vars[j].mutable_=m->local[j].mutable;
  strcpy(c->vars[j].name,m->local[j].name);
 }
 /* main only: restore and align stack before Win64 calls, reserve 48-byte
    home area plus 64-bit local slots; operand evaluation uses push/pop. */
 {const unsigned char pro[]={
   0x53,0x57,0x41,0x54,0x55,0x48,0x89,0xE5,
   0x48,0x83,0xE4,0xF0,0x48,0x81,0xEC};
  seq(c,pro,sizeof(pro));
 }
 u32(c,align_to((uint32_t)(m->vars*8+48),16));
 emit8(c,0x49);emit8(c,0xBD);u64(c,(uint64_t)N_SAFE);
 emit8(c,0x49);emit8(c,0xBE);u64(c,(uint64_t)-N_SAFE);
 size_t positions[N3IR30_LABELS]={0};
 struct N3IR30Patch {size_t at;int label;} patches[N3IR30_MAX];
 int npatch=0;
 for(int i=0;i<m->count&&!c->err;i++){
  N3IR30Op op=m->ops[i];
  switch(op.op){
   case I30_LABEL:
    positions[op.arg]=c->n;break;
   case I30_CONST:movimm(c,op.value);emit8(c,0x50);break;
   case I30_LOCAL:load(c,op.arg);emit8(c,0x50);break;
   case I30_SET:emit8(c,0x58);store(c,op.arg);break;
   case I30_NEG:
    emit8(c,0x58);
    {const unsigned char neg[]={0x48,0xF7,0xD8};seq(c,neg,sizeof(neg));}
    failure(c,0x80);bounds(c);emit8(c,0x50);break;
   case I30_NOT:
    emit8(c,0x58);
    {const unsigned char neg[]={0x48,0x85,0xC0,0x0F,0x94,0xC0,
      0x48,0x0F,0xB6,0xC0};seq(c,neg,sizeof(neg));}
    emit8(c,0x50);break;
   case I30_MODC:
    emit8(c,0x59); /* pop rcx = dividend */
    mod_constant(c,(uint64_t)op.value);
    emit8(c,0x50);break;
   case I30_ADDC:case I30_SUBC:
    emit8(c,0x58); /* pop rax */
    if(op.value<=INT32_MAX)
     gp28_checked_addsub_imm(c,op.op==I30_SUBC,(uint32_t)op.value);
    else{
     emit8(c,0x49);emit8(c,0xBA);u64(c,(uint64_t)op.value);
     {const unsigned char a[]={0x4C,(unsigned char)(op.op==I30_ADDC?0x01:0x29),0xD0};
       seq(c,a,sizeof(a));}
     failure(c,0x80);bounds(c);
    }
    emit8(c,0x50);break;
   case I30_MULC:
    emit8(c,0x58);
    if(op.value<=INT32_MAX)gp28_checked_imul_imm(c,op.value);
    else{
     emit8(c,0x49);emit8(c,0xBA);u64(c,(uint64_t)op.value);
     {const unsigned char a[]={0x49,0x0F,0xAF,0xC2};seq(c,a,sizeof(a));}
     failure(c,0x80);bounds(c);
    }
    emit8(c,0x50);break;
   case I30_CMPC:{
    emit8(c,0x58);
    gp28_cmp_large_literal(c,op.value);
    const unsigned cond=op.arg==I30_LT?0x9C:op.arg==I30_LE?0x9E:
      op.arg==I30_GT?0x9F:op.arg==I30_GE?0x9D:
      op.arg==I30_EQ?0x94:0x95;
    gp28_cmp_result(c,cond);
    emit8(c,0x50);break;
   }
   case I30_ADD:case I30_SUB:case I30_MUL:case I30_DIV:case I30_MOD:
   case I30_LT:case I30_LE:case I30_GT:case I30_GE:case I30_EQ:case I30_NE:
    n3ir30_machine_bin(c,op.op);break;
   case I30_JUMP:case I30_JZERO:{
    if(op.op==I30_JZERO){
     emit8(c,0x58); /* pop bool */
     const unsigned char test[]={0x48,0x85,0xC0};seq(c,test,sizeof(test));
    }
    size_t at;
    if(op.op==I30_JUMP){emit8(c,0xE9);at=c->n;u32(c,0);}
    else at=jcc(c,0x84);
    patches[npatch].at=at;patches[npatch].label=op.arg;npatch++;
    break;
   }
   case I30_PRINT:emit8(c,0x58);print_int(c);break;
   case I30_RETURN:emit8(c,0x58);exit_process(c,0);break;
   default:bad(c,"unsupported GP30 machine operation");break;
  }
 }
 if(!c->err)exit_process(c,2); /* unreachable fallthrough must fail closed */
 const size_t fail_target=c->n;
 {const unsigned char reset[]={
  0x48,0x89,0xEC,0x48,0x83,0xE4,0xF0,0x48,0x83,0xEC,0x30};
  seq(c,reset,sizeof(reset));
 }
 exit_process(c,2);
 for(int i=0;i<npatch&&!c->err;i++)
  rel(c,patches[i].at,positions[patches[i].label]);
 for(int i=0;i<c->nfail&&!c->err;i++)
  rel(c,c->fail[i],fail_target);
 int ok=!c->err&&image_pe(c,destination);
 if(c->err)fprintf(stderr,"[GP30 PE emitter] %s\n",c->msg);
 free(c);
 return ok;
}
static int n3ir30_cli(int argc,char**argv){
 if(argc<3||argc>4)return 2;
 const char*mode=argv[1],*source=argv[2];
 const int dump=!strcmp(mode,"--ir-json");
 const int c11=!strcmp(mode,"--ir-c11");
 const int pe=!strcmp(mode,"--ir-native");
 if(!(dump||c11||pe)||(!dump&&argc!=4)||(dump&&argc!=3)){
  fprintf(stderr,"GP30 usage: --ir-json source.n3 | --ir-c11 source.n3 out.c | --ir-native source.n3 out.exe\n");
  return 2;
 }
 if(strlen(source)<4||_stricmp(source+strlen(source)-3,".n3"))return 2;
 if(!dump){
  const char*dest=argv[3];
  size_t n=strlen(dest);
  if(n<5||!strcmp(dest,source)||
    (c11&&_stricmp(dest+n-2,".c"))||
    (pe&&_stricmp(dest+n-4,".exe"))){
   fprintf(stderr,"[GP30] invalid target extension or source/target collision\n");
   return 2;
  }
 }
 GPParser*p=(GPParser*)calloc(1,sizeof(*p));
 N3IR30*m=(N3IR30*)calloc(1,sizeof(*m));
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
  if(p->size>=GP_MAXTOK)gp_fail(p,"GP30 source token budget exhausted");
  GPToken*eof=&p->ts[p->size++];eof->kind=GP_END;eof->line=1;
  eof->col=1;eof->file_id=0;eof->s=NULL;gp_token_set(p,eof,"<eof>");
  p->pos=0;gp_signatures(p);
  n3ir30_parse(p,m);
  int ok=dump?(n3ir30_json(m,stdout),1):
    c11?n3ir30_emit_c(m,argv[3]):n3ir30_emit_pe(m,argv[3]);
  result=ok?0:2;
 }
 if(result)fprintf(stderr,"[GP30 typed body IR] %s\n",p->error[0]?p->error:"emitter failed");
 for(int i=0;i<p->ntemps;i++)free(p->temps[i]);
 free(p->pending_allocation);
 gp_intern_free(p);
 free(p->temps);free(p->out.data);free(context.all);free(p);free(m);
 return (int)result;
}
#endif
