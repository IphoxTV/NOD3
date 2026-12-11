#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winnt.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef PRUNTIME_FUNCTION (WINAPI* LookupFn)(DWORD64,DWORD64*,PUNWIND_HISTORY_TABLE);
typedef PVOID (WINAPI* UnwindFn)(ULONG,DWORD64,DWORD64,PRUNTIME_FUNCTION,PCONTEXT,PVOID*,PDWORD64,PKNONVOLATILE_CONTEXT_POINTERS);
typedef struct {uint32_t w[48];uint32_t n;} Big;
static LookupFn lookup_fn=NULL;static UnwindFn unwind_fn=NULL;
static unsigned char*trapped=NULL,*blob=NULL,old_byte=0;
static unsigned blob_size=0;
static volatile LONG observed=0,passed=0;
static LONG CALLBACK on_break(PEXCEPTION_POINTERS ex){
 if(ex->ExceptionRecord->ExceptionCode!=EXCEPTION_BREAKPOINT||!trapped)return EXCEPTION_CONTINUE_SEARCH;
 CONTEXT*ctx=ex->ContextRecord;
 const unsigned char*pc=(const unsigned char*)(uintptr_t)ctx->Rip;
 if(pc!=trapped&&pc!=trapped+1)return EXCEPTION_CONTINUE_SEARCH;
 CONTEXT copy=*ctx;copy.Rip=(DWORD64)(uintptr_t)trapped+1;
 DWORD64 base=0;
 PRUNTIME_FUNCTION entry=lookup_fn(copy.Rip,&base,NULL);
 if(!entry)return EXCEPTION_CONTINUE_SEARCH;
 void*handler=NULL;DWORD64 establisher=0;
 unwind_fn(0,base,copy.Rip,entry,&copy,&handler,&establisher,NULL);
 const uint64_t caller=copy.Rip;
 const int caller_in_blob=caller>=(DWORD64)(uintptr_t)blob&&
     caller<(DWORD64)(uintptr_t)(blob+blob_size);
 const int good=copy.Rsp>ctx->Rsp&&copy.Rsp<ctx->Rsp+10000&&
   !caller_in_blob&&caller!=0;
 DWORD prior=0,unused=0;
 if(!VirtualProtect(trapped,1,PAGE_EXECUTE_READWRITE,&prior))return EXCEPTION_CONTINUE_SEARCH;
 *trapped=old_byte;FlushInstructionCache(GetCurrentProcess(),trapped,1);
 VirtualProtect(trapped,1,prior,&unused);
 InterlockedExchange(&passed,good?1:-1);
 InterlockedExchange(&observed,1);
 ctx->Rip=(DWORD64)(uintptr_t)trapped;
 return EXCEPTION_CONTINUE_EXECUTION;
}
static int fail(int n,const char*msg){fprintf(stderr,"formatter real unwind %d: %s\n",n,msg);return n;}
static int run_formatter(unsigned char*base){
 char output[128]={0};
 double v=0.1+0.2;uint64_t bits=0;memcpy(&bits,&v,8);
 uint64_t (*fn)(char*,uint64_t)=(uint64_t (*)(char*,uint64_t))(void*)(base+1824);
 const uint64_t count=fn(output,bits);
 return count==3&&!strcmp(output,"0.3");
}
static int run_mul64(unsigned char*base){
 Big input={0},out={0};input.w[0]=7;input.n=1;
 void (*fn)(const Big*,uint64_t,Big*)=(void (*)(const Big*,uint64_t,Big*))(void*)(base+592);
 fn(&input,13,&out);
 return out.w[0]==91&&out.n>=1;
}
static int run_vs(unsigned char*base){
 int (*fn)(uint64_t,int,int)=(int (*)(uint64_t,int,int))(void*)(base+912);
 return fn(1,0,0)==0;
}
static int call_kind(int kind,unsigned char*base){
 return kind==0?run_formatter(base):kind==1?run_vs(base):run_mul64(base);
}
static int probe(unsigned char*site,int kind,unsigned char*base){
 trapped=site;old_byte=*trapped;observed=0;passed=0;
 if(old_byte==0xcc)return -1;
 DWORD old=0,unused=0;
 if(!VirtualProtect(trapped,1,PAGE_EXECUTE_READWRITE,&old))return -1;
 *trapped=0xCC;FlushInstructionCache(GetCurrentProcess(),trapped,1);
 VirtualProtect(trapped,1,old,&unused);
 const int valid_output=call_kind(kind,base);
 if(!observed){
  VirtualProtect(trapped,1,PAGE_EXECUTE_READWRITE,&old);
  *trapped=old_byte;FlushInstructionCache(GetCurrentProcess(),trapped,1);
  VirtualProtect(trapped,1,old,&unused);
  trapped=NULL;
  return 0; /* this instruction was not reached */
 }
 trapped=NULL;
 return (passed==1&&valid_output)?1:-1;
}
int main(int argc,char**argv){
 if(argc!=2)return fail(2,"expected IR77 PE64 exe");
 HMODULE mod=LoadLibraryExA(argv[1],NULL,DONT_RESOLVE_DLL_REFERENCES);
 if(!mod)return fail(3,"PE load failed");
 unsigned char*b=(unsigned char*)mod;
 const DWORD pe=*(DWORD*)(b+0x3c),opt=pe+24;
 const DWORD pdata=*(DWORD*)(b+opt+112+3*8),length=*(DWORD*)(b+opt+116+3*8);
 if(length<20*12||length%12||!pdata)return fail(4,"missing formatter unwind records");
 PRUNTIME_FUNCTION rf=(PRUNTIME_FUNCTION)(b+pdata);
 const unsigned nEntries=length/12;
 /* Do not assume one General function before the formatter:
  * IR79 may contain many functions, graph thunks, GC and args.
  * Locate the 6754-byte formatter by the audited triplet of COFF
  * public entry RVAs relative to its exact code blob start.
  */
 DWORD formatterRva=0;
 for(unsigned i=0;i<nEntries;i++){
  if(rf[i].BeginAddress<272u)continue;
  const DWORD candidate=rf[i].BeginAddress-272u;
  const DWORD functions[]={592u,912u,1824u};
  unsigned found=0;
  for(unsigned k=0;k<3;k++){
   for(unsigned j=0;j<nEntries;j++)if(rf[j].BeginAddress==candidate+functions[k]){
    found++;break;
   }
  }
  if(found==3){formatterRva=candidate;break;}
 }
 if(!formatterRva)return fail(4,"could not locate formatter COFF record group");
 blob=b+formatterRva;blob_size=6754;
 HMODULE ntdll=GetModuleHandleA("ntdll.dll");
 lookup_fn=(LookupFn)GetProcAddress(ntdll,"RtlLookupFunctionEntry");
 unwind_fn=(UnwindFn)GetProcAddress(ntdll,"RtlVirtualUnwind");
 if(!lookup_fn||!unwind_fn)return fail(5,"native unwind functions unavailable");
 PVOID veh=AddVectoredExceptionHandler(1,on_break);
 if(!veh)return fail(6,"VEH could not register");
 const uint32_t starts[]={1824u,912u,592u};
 for(int t=0;t<3;t++){
  const uint32_t target=formatterRva+starts[t];
  PRUNTIME_FUNCTION selected=NULL;
  for(unsigned i=0;i<nEntries;i++)if(rf[i].BeginAddress==target){
   selected=&rf[i];break;
  }
  if(!selected)return fail(7,"formatter function primary pdata entry missing");
  const unsigned char*info=b+selected->UnwindData;
  const unsigned prolog=info[1];
  if((info[0]&7)!=1||prolog>=selected->EndAddress-selected->BeginAddress)
   return fail(8,"unexpected COFF UNWIND_INFO prologue");
  const int result=probe(b+target+prolog,t,blob);
  if(result!=1)return fail(9,"helper INT3 was not reached or unwind failed");
  printf("actual Windows INT3=%d formatter-offset=%u, caller recovered, result verified\n",t+1,starts[t]);
 }
 /* Choose an instruction boundary at the start of a known REL32 CALL
  * into the frozen standalone memset/memcpy leaf helpers. These sites
  * occur INSIDE the complex primary formatter / chained ranges.
  */
 const uint32_t candidate[]={2660,2824,3492,3670,4416,4600,6247,6288,6322,6352,6397,6424,6476};
 int reached_chain=0;
 for(unsigned i=0;i<sizeof(candidate)/sizeof(candidate[0]);i++){
  const uint32_t at=formatterRva+candidate[i];
  PRUNTIME_FUNCTION f=NULL;
  for(unsigned j=0;j<nEntries;j++)if(rf[j].BeginAddress<=at&&at<rf[j].EndAddress){f=&rf[j];break;}
  if(!f)continue;
  const unsigned char*ui=b+f->UnwindData;
  const unsigned flags=ui[0]>>3;
  if(!(flags&4))continue; /* demand chained unwind record */
  if(b[at]!=0xE8)continue;
  const int result=probe(b+at,0,blob);
  if(result<0)return fail(10,"chained formatter unwind failed");
  if(result==1){
   printf("chained formatter RtlVirtualUnwind PASS callsite=%u\n",candidate[i]);
   reached_chain=1;break;
  }
 }
 if(!reached_chain)return fail(11,"no chained formatter callsite was exercised");
 RemoveVectoredExceptionHandler(veh);
 FreeLibrary(mod);
 puts("IR77 formatter real Windows unwind PASS 4/4 incl chained record");
 return 0;
}
