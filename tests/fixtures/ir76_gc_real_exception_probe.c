#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winnt.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef PRUNTIME_FUNCTION (WINAPI* LookupFn)(DWORD64,DWORD64*,PUNWIND_HISTORY_TABLE);
typedef PVOID (WINAPI* UnwindFn)(ULONG,DWORD64,DWORD64,PRUNTIME_FUNCTION,PCONTEXT,PVOID*,PDWORD64,PKNONVOLATILE_CONTEXT_POINTERS);
static LookupFn lookup_fn=NULL;
static UnwindFn unwind_fn=NULL;
static unsigned char*trap=NULL,saved_byte=0;
static volatile LONG seen=0,valid=0,expected_delta=0;
static LONG CALLBACK gc_exception(PEXCEPTION_POINTERS ex){
 if(ex->ExceptionRecord->ExceptionCode!=EXCEPTION_BREAKPOINT||!trap)
  return EXCEPTION_CONTINUE_SEARCH;
 CONTEXT*actual=ex->ContextRecord;
 if((unsigned char*)(uintptr_t)actual->Rip!=trap&&
    (unsigned char*)(uintptr_t)actual->Rip!=trap+1)
  return EXCEPTION_CONTINUE_SEARCH;
 const CONTEXT initial=*actual;
 const DWORD64 bp=initial.Rbp;
 if(bp<0x10000||initial.Rsp+((DWORD64)expected_delta)!=bp)
  return EXCEPTION_CONTINUE_SEARCH;
 const DWORD64 ret=*(DWORD64*)(uintptr_t)(bp+64);
 const DWORD64 rbx=*(DWORD64*)(uintptr_t)(bp+56);
 const DWORD64 rdi=*(DWORD64*)(uintptr_t)(bp+48);
 const DWORD64 rsi=*(DWORD64*)(uintptr_t)(bp+40);
 const DWORD64 r12=*(DWORD64*)(uintptr_t)(bp+32);
 const DWORD64 r13=*(DWORD64*)(uintptr_t)(bp+24);
 const DWORD64 r14=*(DWORD64*)(uintptr_t)(bp+16);
 const DWORD64 r15=*(DWORD64*)(uintptr_t)(bp+8);
 const DWORD64 callerbp=*(DWORD64*)(uintptr_t)bp;
 CONTEXT out=*actual;out.Rip=(DWORD64)(uintptr_t)trap+1;
 DWORD64 moduleBase=0;
 PRUNTIME_FUNCTION rf=lookup_fn(out.Rip,&moduleBase,NULL);
 if(!rf)return EXCEPTION_CONTINUE_SEARCH;
 void*unusedHandler=NULL;DWORD64 establisher=0;
 unwind_fn(0,moduleBase,out.Rip,rf,&out,&unusedHandler,&establisher,NULL);
 const int good=out.Rip==ret&&out.Rsp==bp+72&&
  out.Rbx==rbx&&out.Rdi==rdi&&out.Rsi==rsi&&
  out.R12==r12&&out.R13==r13&&out.R14==r14&&out.R15==r15&&
  out.Rbp==callerbp;
 InterlockedExchange(&valid,good?1:-1);
 InterlockedExchange(&seen,1);
 if(!good)return EXCEPTION_CONTINUE_SEARCH;
 DWORD previous=0,unused=0;
 if(!VirtualProtect(trap,1,PAGE_EXECUTE_READWRITE,&previous))
  return EXCEPTION_CONTINUE_SEARCH;
 *trap=saved_byte;
 FlushInstructionCache(GetCurrentProcess(),trap,1);
 VirtualProtect(trap,1,previous,&unused);
 *actual=out; /* Resume at caller, skip actual GC body on this probe. */
 return EXCEPTION_CONTINUE_EXECUTION;
}
static int fail(int n,const char*s){fprintf(stderr,"GC unwind error %d %s\n",n,s);return n;}
int main(int argc,char**argv){
 if(argc!=2)return fail(2,"expected IR76 gc executable");
 HMODULE mod=LoadLibraryExA(argv[1],NULL,DONT_RESOLVE_DLL_REFERENCES);
 if(!mod)return fail(3,"load failed");
 unsigned char*b=(unsigned char*)mod;
 const DWORD pe=*(DWORD*)(b+0x3c),op=pe+24;
 const DWORD pdata=*(DWORD*)(b+op+112+3*8),bytes=*(DWORD*)(b+op+116+3*8);
 if(bytes<24||bytes%12||!pdata)return fail(4,"invalid function table");
 PRUNTIME_FUNCTION tab=(PRUNTIME_FUNCTION)(b+pdata),fn=NULL;
 unsigned matches=0;
 for(unsigned i=0;i<bytes/12;i++){
  unsigned char*ui=b+tab[i].UnwindData;
  if(ui[0]==1&&ui[1]==15&&ui[2]==9&&ui[3]==5){
   fn=&tab[i];matches++;
  }
 }
 if(matches!=1||!fn)return fail(5,"GC function unwind entry not unique");
 unsigned char*entry=b+fn->BeginAddress;
 const unsigned char pro[]={0x53,0x57,0x56,0x41,0x54,0x41,0x55,
   0x41,0x56,0x41,0x57,0x55,0x48,0x89,0xE5,0x48,0x83,0xEC,0x10};
 if(memcmp(entry,pro,sizeof(pro)))return fail(6,"GC prologue does not match metadata");
 HMODULE ntdll=GetModuleHandleA("ntdll.dll");
 lookup_fn=(LookupFn)GetProcAddress(ntdll,"RtlLookupFunctionEntry");
 unwind_fn=(UnwindFn)GetProcAddress(ntdll,"RtlVirtualUnwind");
 if(!lookup_fn||!unwind_fn)return fail(7,"missing unwind API");
 PVOID handler=AddVectoredExceptionHandler(1,gc_exception);
 if(!handler)return fail(8,"VEH registration failed");
 for(int mode=0;mode<2;mode++){
  expected_delta=mode?16:0;
  trap=entry+(mode?19:15);
  saved_byte=*trap;seen=0;valid=0;
  DWORD protect=0,unused=0;
  if(!VirtualProtect(trap,1,PAGE_EXECUTE_READWRITE,&protect))return fail(9,"trap page RW failed");
  *trap=0xCC;FlushInstructionCache(GetCurrentProcess(),trap,1);
  VirtualProtect(trap,1,protect,&unused);
  void (*invoke)(void)=(void (*)(void))(void*)entry;
  invoke();
  if(seen!=1||valid!=1)return fail(10,"GC frame could not unwind");
  printf("GC real INT3=%d gc_scratch=%ld caller/RIP/RSP + 8 nonvolatile registers restored\n",
    mode+1,expected_delta);
 }
 RemoveVectoredExceptionHandler(handler);
 FreeLibrary(mod);
 printf("GC real Win64 unwind PASS 2/2\n");
 return 0;
}
