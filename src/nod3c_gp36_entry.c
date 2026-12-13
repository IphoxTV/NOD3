/* NOD3 GP30: shared typed signature and body IR bridge, without modifying GP22
 * General parser or GP28 native backend. General remains dynamically typed
 * at runtime. --typed-ir exports canonical declaration IR from the *actual*
 * General tokenizer, import resolver, and signature parser. Native GP29
 * builds/consumes the same N3TirModule for function call type checks. */
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#define main n3gp29_legacy_main
#include "nod3c.c"
#undef main
#include "nod3_typed_ir.h"

/* Reuse the mature GP29 PE emitter as machine-code/PE writer inside the
 * new GP30 IR backend; keep legacy --native behavior byte-identical. */
static int n3ir36_active=0;
#define N3IR36_FEATURE
#define N3IR35_FEATURE
#define N3IR34_FEATURE
#define N3GP29_LIBRARY
#define Token N3NativeToken30 /* legacy numeric compiler has another Token typedef */
#include "nod3_native_pe64_gp29.c"
#undef Token
#include "nod3_ir30_emit.h"
static int n3ir34_active=0;
static int n3ir35_active=0;
#define N3IR32_FEATURE
#define N3IR33_FEATURE
#include "nod3_ir31_emit.h"


static int n3gp29_general_signatures(const char*source){
 GPParser*p=(GPParser*)calloc(1,sizeof(GPParser));
 if(!p)return 2;
 GPModules ctx={0};
 ctx.cap=4096;ctx.all=(GPToken*)calloc((size_t)ctx.cap,sizeof(GPToken));
 if(!ctx.all){free(p);return 2;}
 N3TirModule ir={0};
 volatile int result=2;
 if(!setjmp(p->abort)){
  p->size=1;
  p->ts=(GPToken*)gp_track(p,calloc(1,sizeof(GPToken)));
  p->ts[0].line=1;p->ts[0].col=1;
  gp_import_module(p,&ctx,source,0,"");
  gp_release(p,p->ts);p->ts=ctx.all;
  p->size=ctx.count;
  gp_rewrite_namespaces(p);
  if(p->size>=GP_MAXTOK)gp_fail(p,"too many typed IR tokens");
  GPToken*eof=&p->ts[p->size++];
  eof->kind=GP_END;eof->line=1;eof->col=1;eof->file_id=0;
  eof->s=NULL;gp_token_set(p,eof,"<eof>");
  p->pos=0;gp_signatures(p);
  for(int i=0;i<p->nf;i++){
   const GPFunc*fn=&p->funcs[i];
   const char*arg_names[GP_MAXARGS]={0};
   const char*arg_types[GP_MAXARGS]={0};
   for(int j=0;j<fn->nargs;j++){
    arg_names[j]=fn->params[j];arg_types[j]=fn->types[j];
   }
   char error[192]={0};
   if(!n3tir_add(&ir,fn->name,fn->ret,fn->nargs,arg_names,arg_types,error,sizeof(error)))
    gp_fail(p,error);
  }
  if(n3tir_json(stdout,&ir))result=0;
 }
 if(result)fprintf(stderr,"[NOD3 typed IR] ERROR %s\n",p->error);
 n3tir_free(&ir);
 for(int i=0;i<p->ntemps;i++)free(p->temps[i]);
 free(p->pending_allocation);
 gp_intern_free(p);
 free(p->temps);free(p->out.data);free(ctx.all);free(p);
 return (int)result;
}

int main(int argc,char**argv){
 if(argc>=2&&(!strcmp(argv[1],"--ir36-native")||
               !strcmp(argv[1],"--ir36-json"))){
  char*redirect[4]={(char*)argv[0],
   !strcmp(argv[1],"--ir36-native")?"--ir-native":"--ir-json",
   argc>2?argv[2]:NULL,argc>3?argv[3]:NULL};
  n3ir36_active=1;n3ir35_active=1;n3ir34_active=1;
  n3ir32_active=1;n3ir33_active=1;
  int result=n3ir31_cli(argc,redirect);
  n3ir36_active=0;n3ir35_active=0;n3ir34_active=0;
  n3ir32_active=0;n3ir33_active=0;
  return result;
 }

 if(argc>=2&&(!strcmp(argv[1],"--ir35-native")||
               !strcmp(argv[1],"--ir35-json"))){
  char*redirect[4]={(char*)argv[0],
   !strcmp(argv[1],"--ir35-native")?"--ir-native":"--ir-json",
   argc>2?argv[2]:NULL,argc>3?argv[3]:NULL};
  n3ir35_active=1;n3ir34_active=1;n3ir32_active=1;n3ir33_active=1;
  int status=n3ir31_cli(argc,redirect);
  n3ir35_active=0;n3ir34_active=0;n3ir32_active=0;n3ir33_active=0;
  return status;
 }

 if(argc>=2&&(!strcmp(argv[1],"--ir34-native")||
              !strcmp(argv[1],"--ir34-json"))){
  char*redirect[4]={(char*)argv[0],
   !strcmp(argv[1],"--ir34-native")?"--ir-native":"--ir-json",
   argc>2?argv[2]:NULL,argc>3?argv[3]:NULL};
  n3ir34_active=1;n3ir32_active=1;n3ir33_active=1;
  int status=n3ir31_cli(argc,redirect);
  n3ir34_active=0;n3ir32_active=0;n3ir33_active=0;
  return status;
 }

 if(argc>=2&&(!strcmp(argv[1],"--ir33-json")||
              !strcmp(argv[1],"--ir33-c11")||
              !strcmp(argv[1],"--ir33-native"))){
  char*redirect[4]={(char*)argv[0],
   !strcmp(argv[1],"--ir33-json")?"--ir-json":
   !strcmp(argv[1],"--ir33-c11")?"--ir-c11":"--ir-native",
   argc>2?argv[2]:NULL,argc>3?argv[3]:NULL};
  n3ir32_active=1;
  n3ir33_active=!strcmp(argv[1],"--ir33-native");
  int status=n3ir31_cli(argc,redirect);
  n3ir33_active=0;n3ir32_active=0;
  return status;
 }

 if(argc>=2&&(!strcmp(argv[1],"--ir32-json")||
              !strcmp(argv[1],"--ir32-c11")||
              !strcmp(argv[1],"--ir32-native"))){
  char*redirect[4]={(char*)argv[0],
   !strcmp(argv[1],"--ir32-json")?"--ir-json":
   !strcmp(argv[1],"--ir32-c11")?"--ir-c11":"--ir-native",
   argc>2?argv[2]:NULL,argc>3?argv[3]:NULL};
  n3ir32_active=1;
  int outcome=n3ir31_cli(argc,redirect);
  n3ir32_active=0;
  return outcome;
 }
 if(argc>=2&&(!strcmp(argv[1],"--ir31-json")||
              !strcmp(argv[1],"--ir31-c11")||
              !strcmp(argv[1],"--ir31-native"))){
  char*redirect[4]={(char*)argv[0],
   !strcmp(argv[1],"--ir31-json")?"--ir-json":
   !strcmp(argv[1],"--ir31-c11")?"--ir-c11":"--ir-native",
   argc>2?argv[2]:NULL,argc>3?argv[3]:NULL};
  return n3ir31_cli(argc,redirect);
 }

 if(argc>=2&&(!strcmp(argv[1],"--ir-json")||
              !strcmp(argv[1],"--ir-c11")||
              !strcmp(argv[1],"--ir-native")))
  return n3ir30_cli(argc,argv);
 if(argc==3&&!strcmp(argv[1],"--typed-ir"))
  return n3gp29_general_signatures(argv[2]);
 if(argc>=2&&!strcmp(argv[1],"--native"))
  return n3gp29_cli(argc,argv);
 if(argc==2&&!strcmp(argv[1],"--version")){
  puts("NOD3 GP36-dev (bounded native text and files plus GP34/GP33 PE64)");
  return 0;
 }
 if(argc==2&&!strcmp(argv[1],"--help")){
  puts("NOD3 GP34 native compiler:");
  puts("  nod3c_gp34 --native source.n3 program.exe");
  puts("  nod3c_gp34 --general source.n3 program.c");
  puts("  nod3c_gp34 --typed-ir source.n3");
  puts("  nod3c_gp34 --ir-json source.n3");
  puts("  nod3c_gp34 --ir-c11 source.n3 output.c");
  puts("  nod3c_gp34 --ir-native source.n3 output.exe");
  puts("  nod3c_gp34 --ir31-json source.n3");
  puts("  nod3c_gp34 --ir31-c11 source.n3 output.c");
  puts("  nod3c_gp34 --ir31-native source.n3 output.exe");
  puts("  nod3c_gp34 --ir32-json source.n3");
  puts("  nod3c_gp34 --ir32-c11 source.n3 output.c");
  puts("  nod3c_gp34 --ir32-native source.n3 output.exe");
  puts("  nod3c_gp34 --ir33-json source.n3");
  puts("  nod3c_gp34 --ir33-c11 source.n3 output.c");
  puts("  nod3c_gp34 --ir33-native source.n3 output.exe");
  puts("  nod3c_gp34 --ir34-json source.n3");
  puts("  nod3c_gp34 --ir34-native source.n3 output.exe");
  puts("  GP34 adds state_load(\"filename.bin\") and state_save(\"filename.bin\",int);");
  puts("  nod3c_gp35 --ir35-native source.n3 output.exe");
  puts("  nod3c_gp35 --ir35-json source.n3");
  puts("  GP35 adds str locals, read_stdin, read_text, write_text, append_text, len, print.");
  puts("  nod3c_gp36 --ir36-native source.n3 output.exe");
  puts("  nod3c_gp36 --ir36-json source.n3");
  puts("  GP36 adds stable process-lifetime heap strings and str function args/return.");
  puts("  State file is a single safe local basename; native binary int64 format.");
  puts("  GP33 PE virtual register top cache; prior modes retained.");
  return 0;
 }
 return n3gp29_legacy_main(argc,argv);
}
