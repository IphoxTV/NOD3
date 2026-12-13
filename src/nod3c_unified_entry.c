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
static int n3ir43_active=0;
static int n3ir59_auto_gc_active=0; /* opt-in native GC only, not GP36 */
static int n3ir74_aslr_active=0; /* opt-in relocatable PE64; frozen GP36 unaffected */
static int n3ir75_unwind_active=0; /* opt-in restricted unwind profile */
static int n3ir76_combined_active=0; /* opt-in ASLR + unwind together */
static int n3ir80_unicode_active=0; /* opt-in strict UTF-8 WinAPI-W file paths */
#define N3IR43_FEATURE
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
/* Macro A extended typed body lowering replaces GP31 only in this compiler.
 * GP36 entrypoint, parser and emitted PE remain untouched. */
#include "nod3_ir37_control_core.h"
#include "nod3_ir31_emit.h"
#include "nod3_ir37_general_emit.h"
#include "nod3_ir42_native_num.h"
#include "nod3_ir43_tagged_emit.h"
#include "nod3_ir36_c11_emit.h"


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
 /* All typed outputs now run one import/signature/body/optimization pipeline. */
 if(argc>=2&&(!strcmp(argv[1],"--ir36-native")||
               !strcmp(argv[1],"--ir36-c11")||
               !strcmp(argv[1],"--ir36-json")||
               !strcmp(argv[1],"--ir36-ir")||
               !strcmp(argv[1],"--general-ir")||
               !strcmp(argv[1],"--general-auto")||
               !strcmp(argv[1],"--ir42-native-num")||
               !strcmp(argv[1],"--ir43-native-tagged")||
               !strcmp(argv[1],"--ir74-native-aslr")||
               !strcmp(argv[1],"--ir75-native-unwind")||
               !strcmp(argv[1],"--ir76-native-aslr-unwind")||
               !strcmp(argv[1],"--ir79-native-auto-gc-aslr-unwind")||
               !strcmp(argv[1],"--ir80-native-unicode-files")||
               !strcmp(argv[1],"--ir59-native-auto-gc")))
  return n3ir37_unified_cli(argc,argv);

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
 if(argc==4&&!strcmp(argv[1],"--general-legacy"))
  return n3_general_compile(argv[2],argv[3]);
 if(argc>=2&&!strcmp(argv[1],"--native"))
  return n3gp29_cli(argc,argv);
 if(argc==2&&!strcmp(argv[1],"--version")){
  puts("NOD3 Macro A typed-control IR compiler (development, 1.0 HOLD)");
  return 0;
 }
 if(argc==2&&!strcmp(argv[1],"--help")){
  puts("NOD3 typed-control compiler | macro A development | 1.0 HOLD");
  puts("  nod3c_unified --ir36-native source.n3 program.exe   (GP36 direct Win64 PE)");
  puts("  nod3c_unified --ir42-native-num source.n3 program.exe (IEEE754 numeric direct PE64)");
  puts("  nod3c_unified --ir43-native-tagged source.n3 program.exe (tagged strings + explicit GC PE64)");
  puts("  nod3c_unified --ir74-native-aslr source.n3 program.exe (experimental relocatable PE64, no unwind)");
  puts("  nod3c_unified --ir75-native-unwind source.n3 program.exe (restricted Windows x64 unwind experiment)");
  puts("  nod3c_unified --ir76-native-aslr-unwind source.n3 program.exe (experimental combined ASLR + unwind PE64)");
  puts("  Experimental unwind: up to 1024 typed functions (maturita2 B, was 256 at M13); dynamically sized .pdata/.xdata metadata.");
  puts("  Historical --ir43-native-tagged stays at 16 functions; Win64 unwind is not a 1.0 release.");
  puts("  nod3c_unified --ir59-native-auto-gc source.n3 program.exe (experimental safe-label GC)");
  puts("  nod3c_unified --ir79-native-auto-gc-aslr-unwind source.n3 program.exe (experimental combined auto-GC + ASLR + unwind; opt-in)");
  puts("  nod3c_unified --ir80-native-unicode-files source.n3 program.exe (experimental strict UTF-8->UTF-16 WinAPI-W + auto-GC + ASLR + unwind)");
  puts("  nod3c_unified --ir36-c11 source.n3 program.c       (typed IR -> bounded C11)");
  puts("  nod3c_unified --general-ir source.n3 program.c     (typed IR -> tagged General C11)");
  puts("  nod3c_unified --general-auto source.n3 program.c   (prefer IR, explicit legacy fallback)");
  puts("  nod3c_unified --general-legacy source.n3 program.c (frozen General C11 oracle)");
  puts("  nod3c_unified --ir36-ir source.n3                  (N3TIR36/38/39/41 JSON export)");
  puts("  nod3c_unified --ir36-json source.n3                (legacy typed JSON)");
  puts("  nod3c_unified --general source.n3 program.c        (fuller General C11)");
  puts("  nod3c_unified --typed-ir source.n3                 (signature IR)");
  puts("  nod3c_unified --version");
  puts("Shared typed subset: int/bool/str, lexical scopes, loops, short-circuit.");
  puts("Extended --general-ir: num/nil/any/list/map/records/graphs, 72 General builtins.");
  puts("--general remains historical; --general-auto reports selected backend.");
  puts("Postfix on calls/constructors, else-if, multi-print, expression statements.");
  puts("Legacy PE64 and bounded C11 reject unsupported extended types");
  puts("  before any output is changed; native-tagged supports a bounded General profile.");
  puts("Legacy compatibility: --native, --ir31/32/33/34/35-* are still available.");
  puts("Historical direct PE64 bounds: 16 funcs, 4 params, 16 literals,");
  puts("32767 bytes/string, 64 MiB monotonic heap, 32KiB PE code buffer.");
  puts("General-IR bounds: 1024 functions, 24 params/function, 64 locals/function,");
  puts("2048 string literal slots (1023 bytes each), tracing GC, tagged N3GValue.");
  puts("Native: exact int division, process-lifetime heap. General-IR: IEEE754 /, traced GC.");
  puts("Numeric direct PE64: float arithmetic, bool branches, functions, checked ints.");
  puts("Native-num print(num) accepts exact <=6-decimal values within +/-1e9.");
  puts("Native-tagged: int/num/bool/nil/str/list/map/nominal-record/any.");
  puts("Native-tagged: constructors, field get/set, list/map operations and gc().");
  puts("GC explicitly scans roots and transitive list/map/record references.");
  puts("  Native GC scans objects once and may index 4096..262144 objects");
  puts("  using temporary exact-address lookup; fallback is linear.");
  puts("  Default tagged GC is explicit; no automatic collection in --ir43 mode.");
  puts("  Experimental --ir59 mode: typed/CFG-verified empty-stack labels only,");
  puts("  initial trigger 1MiB, then +2MiB or sooner near 64MiB budget.");
  puts("  Never runs GC during allocation; roots are not production-qualified.");
  puts("Native-tagged legacy limits: 16 funcs, 4 params, 32 default string/record labels;");
  puts("  Structured try_* uses 48 slots (12 private strings), or 64");
  puts("  slots (19 private strings) when atomic write/file locking is used.");
  puts("  IR79/IR80: 1024 funcs (maturita2 B), 24 params, 2048 literal slots, 12 graph modules.");
  puts("  PE64 tagged profiles tree-shake functions/literals unreachable from main");
  puts("  (NOD3_NO_TREE_SHAKE=1 disables, NOD3_TREE_SHAKE_REPORT=1 reports counts).");
  puts("  128 list items / 32 map pairs per segment, with checked growth.");
  puts("  List push/len and map len use stable-root caches.");
  puts("  Maps use a 256-bucket hash index with exact bytewise collision checks.");
  puts("  Native tagged: 50/50 General builtins nominally implemented.");
  puts("  This is not full General semantic parity or a 1.0 release.");
  puts("  Math: sqrt/abs/floor/ceil/sin/cos/tan/asin/acos/atan/atan2/sinh/cosh/tanh/log/log10/exp/pow;");
  puts("  strings: str/lower/contains/slice/split/join.");
  puts("  Native text ops max 4MiB (M13) except read_stdin, max 1MiB.");
  puts("  UTF-8 string operations count bytes, not codepoints.");
  puts("  str(value) formats finite numbers with C11 %.15g via embedded exact x64.");
  puts("  print(value) uses the same exact str formatting as multi-arg;");
  puts("  print(a,b,...) uses exact str formatting, list/map counts, one newline.");
  puts("  assert(bool,message) reports message to stderr on failure.");
  puts("  Native WinAPI file I/O: read_text, write_text, append_text, file_exists.");
  puts("  Native file read max 4MiB (M13); ANSI path <=259 bytes, copied NUL-safe.");
  puts("  Optional KERNEL32 imports track file-try, stdin, env, args, lock, atomic.");
  puts("  try_read_text/try_write_text return ok/value/error maps without exit.");
  puts("  try_parse_int accepts exact +/-2^53-1 ASCII decimal ints.");
  puts("  read_stdin streams to EOF (<=1MiB); args/env use Windows ANSI APIs.");
  puts("  write_text is non-atomic; try_write_text_atomic stages exclusive");
  puts("  same-dir temp, flushes and renames; old file preserved on handled");
  puts("  pre-rename failures, power-loss durability NOT guaranteed.");
  puts("  try_claim_file_lock holds one exclusive lock until process exit,");
  puts("  timeout integer 0..5000 ms, path ANSI max 259 bytes.");
  puts("  Atomic destination ANSI max 239 bytes (20-byte temp suffix).");
  puts("  R2.D: 10/10 original General apps compile and execute as PE64");
  puts("  with matching exit, stdout and file effects vs historic dual C11.");
  puts("  Native graph: up to 12 modules (M13), 16 nodes per module, 4 numeric");
  puts("  inputs/seek axes; +,-,*,/, safe /? and NaN fallback ?: supported.");
  puts("  Graph returns managed maps with node values, proofs_ok, seek_found.");
  puts("  Seek is 5x101 sampled coordinate search, NOT proven global optimum.");
  puts("  Graph uses shared machine-code thunks and up to 128KiB code capacity.");
  puts("  Unsupported graph sizes fail closed without replacing the output.");
  puts("  Full General I/O, unbounded graphs and semantic parity remain unavailable.");
  puts("No unlimited graph, full General I/O, default auto-GC or complete PE hardening.");
  puts("No full-General PE64 or production hardening; experimental only.");
  puts("No production PE hardening; GP36 is frozen as independent regression oracle.");
  return 0;
 }
 return n3gp29_legacy_main(argc,argv);
}
