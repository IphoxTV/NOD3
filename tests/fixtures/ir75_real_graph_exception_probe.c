#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winnt.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef PRUNTIME_FUNCTION (WINAPI *LookFn)(DWORD64,DWORD64*,PUNWIND_HISTORY_TABLE);
typedef PVOID (WINAPI *UnwindFn)(ULONG,DWORD64,DWORD64,PRUNTIME_FUNCTION,PCONTEXT,PVOID*,PDWORD64,PKNONVOLATILE_CONTEXT_POINTERS);
static LookFn lookup_fn=NULL;
static UnwindFn unwind_fn=NULL;
static unsigned char*trap_at=NULL;
static unsigned char saved_byte=0;
static volatile LONG called=0,passed=0;
static LONG CALLBACK handler_fn(PEXCEPTION_POINTERS ex){
 CONTEXT*ctx=ex->ContextRecord;
 if(ex->ExceptionRecord->ExceptionCode!=EXCEPTION_BREAKPOINT||
    !trap_at||((unsigned char*)(uintptr_t)ctx->Rip!=trap_at &&
      (unsigned char*)(uintptr_t)ctx->Rip!=trap_at+1))
   return EXCEPTION_CONTINUE_SEARCH;
 const CONTEXT old=*ctx;
 const uint64_t parent_rsp=old.R13+2304+32;
 const uint64_t ret=*(uint64_t*)(uintptr_t)parent_rsp;
 const uint64_t rb=*(uint64_t*)(uintptr_t)(parent_rsp-8);
 const uint64_t rd=*(uint64_t*)(uintptr_t)(parent_rsp-16);
 const uint64_t r12=*(uint64_t*)(uintptr_t)(parent_rsp-24);
 const uint64_t r13=*(uint64_t*)(uintptr_t)(parent_rsp-32);
 DWORD64 base=0;
 PRUNTIME_FUNCTION rf=lookup_fn((DWORD64)(uintptr_t)trap_at+1,&base,NULL);
 if(!rf)return EXCEPTION_CONTINUE_SEARCH;
 CONTEXT next=*ctx;next.Rip=(DWORD64)(uintptr_t)trap_at+1;
 void*exceptionHandler=NULL;DWORD64 establisher=0;
 unwind_fn(0,base,next.Rip,rf,&next,&exceptionHandler,&establisher,NULL);
 const int ok=next.Rip==ret && next.Rsp==parent_rsp+8 &&
  next.Rbx==rb && next.Rdi==rd && next.R12==r12 && next.R13==r13 &&
  next.Rbp==old.Rbp;
 DWORD protect=0,unused=0;
 if(!VirtualProtect(trap_at,1,PAGE_EXECUTE_READWRITE,&protect))
  return EXCEPTION_CONTINUE_SEARCH;
 *trap_at=saved_byte;
 FlushInstructionCache(GetCurrentProcess(),trap_at,1);
 VirtualProtect(trap_at,1,protect,&unused);
 InterlockedExchange(&passed,ok?1:-1);
 InterlockedExchange(&called,1);
 if(!ok)return EXCEPTION_CONTINUE_SEARCH;
 *ctx=next; /* resume at the real caller with reconstructed registers */
 return EXCEPTION_CONTINUE_EXECUTION;
}
static int fail(int code,const char*msg){fprintf(stderr,"graph unwind %d %s\n",code,msg);return code;}
int main(int argc,char**argv){
 if(argc!=2)return fail(2,"expected generated PE path");
 HMODULE mapped=LoadLibraryExA(argv[1],NULL,DONT_RESOLVE_DLL_REFERENCES);
 if(!mapped)return fail(3,"mapping failed");
 unsigned char*b=(unsigned char*)mapped;
 DWORD pe=*(DWORD*)(b+0x3c),opt=pe+24;
 DWORD pdata=*(DWORD*)(b+opt+112+3*8),bytes=*(DWORD*)(b+opt+116+3*8);
 if(!pdata||bytes<36||(bytes%12)!=0)return fail(4,"missing graph pdata");
 PRUNTIME_FUNCTION tab=(PRUNTIME_FUNCTION)(b+pdata);
 const int count=(int)(bytes/12);
 HMODULE ntdll=GetModuleHandleA("ntdll.dll");
 lookup_fn=(LookFn)GetProcAddress(ntdll,"RtlLookupFunctionEntry");
 unwind_fn=(UnwindFn)GetProcAddress(ntdll,"RtlVirtualUnwind");
 if(!lookup_fn||!unwind_fn)return fail(5,"unwind APIs missing");
 PVOID veh=AddVectoredExceptionHandler(1,handler_fn);
 if(!veh)return fail(6,"VEH registration failed");
 int tested=0;
 for(int i=0;i<count;i++){
  const unsigned char*ui=b+tab[i].UnwindData;
  if((ui[3]&15)!=13)continue;
  if(ui[1]!=16||ui[2]!=7)return fail(7,"graph metadata mismatch");
  unsigned char*entry=b+tab[i].BeginAddress;
  static const unsigned char expected[]={
   0x53,0x57,0x41,0x54,0x41,0x55,
   0x48,0x81,0xEC,0,0,0,0,
   0x49,0x89,0xE5
  };
  if(memcmp(entry,expected,9)!=0||
     memcmp(entry+13,expected+13,3)!=0)return fail(8,"graph prologue bytes unexpected");
  trap_at=entry+16;
  saved_byte=*trap_at;
  called=0;passed=0;
  DWORD protect=0,unused=0;
  if(!VirtualProtect(trap_at,1,PAGE_EXECUTE_READWRITE,&protect))
   return fail(9,"cannot instrument graph thunk");
  *trap_at=0xCC;
  FlushInstructionCache(GetCurrentProcess(),trap_at,1);
  VirtualProtect(trap_at,1,protect,&unused);
  void (*graph_entry)(void)=(void (*)(void))(void*)entry;
  graph_entry();
  if(called!=1||passed!=1)return fail(10,"real graph frame unwind failed");
  printf("graph-thunk=%d breakpoint=1 unwind=1 resumed-to-caller=1\n",tested);
  tested++;
 }
 RemoveVectoredExceptionHandler(veh);
 FreeLibrary(mapped);
 if(tested!=2)return fail(11,"expected evaluate and seek graph thunks");
 printf("graph-real-unwind PASS thunks=%d\n",tested);
 return 0;
}
