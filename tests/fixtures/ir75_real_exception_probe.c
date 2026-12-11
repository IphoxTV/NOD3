#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winnt.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef PRUNTIME_FUNCTION (WINAPI *LookFn)(DWORD64,DWORD64*,PUNWIND_HISTORY_TABLE);
typedef PVOID (WINAPI *UnwindFn)(ULONG,DWORD64,DWORD64,PRUNTIME_FUNCTION,PCONTEXT,PVOID*,PDWORD64,PKNONVOLATILE_CONTEXT_POINTERS);
static unsigned char*trap_addr=NULL;
static unsigned char original_byte=0;
static LookFn lookup_fn=NULL;
static UnwindFn unwind_fn=NULL;
static volatile LONG seen=0,verified=0;
static LONG CALLBACK on_breakpoint(PEXCEPTION_POINTERS ex){
 CONTEXT*ctx=ex->ContextRecord;
 if(ex->ExceptionRecord->ExceptionCode!=EXCEPTION_BREAKPOINT||
    !trap_addr||((unsigned char*)(uintptr_t)ctx->Rip!=trap_addr &&
     (unsigned char*)(uintptr_t)ctx->Rip!=trap_addr+1))return EXCEPTION_CONTINUE_SEARCH;
 DWORD64 imageBase=0;
 PRUNTIME_FUNCTION fn=lookup_fn((DWORD64)(uintptr_t)trap_addr+1,&imageBase,NULL);
 if(!fn)return EXCEPTION_CONTINUE_SEARCH;
 const uint64_t bp=ctx->Rbp;
 if(bp<0x10000)return EXCEPTION_CONTINUE_SEARCH;
 const uint64_t ret=*(uint64_t*)(uintptr_t)(bp+40);
 const uint64_t rb=*(uint64_t*)(uintptr_t)(bp+32);
 const uint64_t rd=*(uint64_t*)(uintptr_t)(bp+24);
 const uint64_t r12=*(uint64_t*)(uintptr_t)(bp+16);
 const uint64_t oldbp=*(uint64_t*)(uintptr_t)(bp+8);
 const uint64_t r13=*(uint64_t*)(uintptr_t)bp;
 CONTEXT unwound=*ctx;unwound.Rip=(DWORD64)(uintptr_t)trap_addr+1;
 void*handler=NULL;DWORD64 establisher=0;
 unwind_fn(0,imageBase,unwound.Rip,fn,&unwound,&handler,&establisher,NULL);
 const int ok=unwound.Rip==ret && unwound.Rsp==bp+48 &&
   unwound.Rbx==rb && unwound.Rdi==rd && unwound.R12==r12 &&
   unwound.Rbp==oldbp && unwound.R13==r13;
 DWORD old=0,unused=0;
 if(!VirtualProtect(trap_addr,1,PAGE_EXECUTE_READWRITE,&old))return EXCEPTION_CONTINUE_SEARCH;
 *trap_addr=original_byte;
 FlushInstructionCache(GetCurrentProcess(),trap_addr,1);
 VirtualProtect(trap_addr,1,old,&unused);
 InterlockedExchange(&verified,ok?1:-1);
 InterlockedExchange(&seen,1);
 ctx->Rip=(DWORD64)(uintptr_t)trap_addr;
 return EXCEPTION_CONTINUE_EXECUTION;
}
static int fail(int code,const char*s){fprintf(stderr,"IR75 real exception test %d %s\n",code,s);return code;}
int main(int argc,char**argv){
 if(argc!=2)return fail(2,"expected generated exe");
 HMODULE mod=LoadLibraryExA(argv[1],NULL,DONT_RESOLVE_DLL_REFERENCES);
 if(!mod)return fail(3,"map executable");
 unsigned char*b=(unsigned char*)mod;
 const DWORD pe=*(DWORD*)(b+0x3c);const unsigned char*opt=b+pe+24;
 const DWORD pdata=*(DWORD*)(opt+112+3*8),pbytes=*(DWORD*)(opt+116+3*8);
 if(!pdata||pbytes<24)return fail(4,"missing function unwind metadata");
 PRUNTIME_FUNCTION functions=(PRUNTIME_FUNCTION)(b+pdata);
 if(functions[0].EndAddress-functions[0].BeginAddress<32)return fail(5,"leaf too small");
 HMODULE ntdll=GetModuleHandleA("ntdll.dll");
 lookup_fn=(LookFn)GetProcAddress(ntdll,"RtlLookupFunctionEntry");
 unwind_fn=(UnwindFn)GetProcAddress(ntdll,"RtlVirtualUnwind");
 if(!lookup_fn||!unwind_fn)return fail(6,"Windows unwind API missing");
 trap_addr=b+functions[0].BeginAddress+22;
 original_byte=*trap_addr;
 PVOID handler=AddVectoredExceptionHandler(1,on_breakpoint);
 if(!handler)return fail(7,"failed to install VEH");
 DWORD old=0,unused=0;
 if(!VirtualProtect(trap_addr,1,PAGE_EXECUTE_READWRITE,&old))
  return fail(8,"cannot patch generated leaf code");
 *trap_addr=0xCC;
 FlushInstructionCache(GetCurrentProcess(),trap_addr,1);
 VirtualProtect(trap_addr,1,old,&unused);
 uint64_t (*leaf)(void)=(uint64_t (*)(void))(void*)(b+functions[0].BeginAddress);
 uint64_t result=leaf();
 if(!seen){
  VirtualProtect(trap_addr,1,PAGE_EXECUTE_READWRITE,&old);
  *trap_addr=original_byte;
  VirtualProtect(trap_addr,1,old,&unused);
 }
 RemoveVectoredExceptionHandler(handler);
 double value=0.0;memcpy(&value,&result,sizeof(value));
 const int ok=seen==1 && verified==1 && value==7.0;
 printf("real-breakpoint=%ld unwind-valid=%ld leaf-value=%.1f\n",seen,verified,value);
 FreeLibrary(mod);
 return ok?0:9;
}
