#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winnt.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef PRUNTIME_FUNCTION (WINAPI* LookupFn)(DWORD64,DWORD64*,PUNWIND_HISTORY_TABLE);
typedef PVOID (WINAPI* UnwindFn)(ULONG,DWORD64,DWORD64,PRUNTIME_FUNCTION,PCONTEXT,PVOID*,PDWORD64,PKNONVOLATILE_CONTEXT_POINTERS);
typedef struct { const char*src; char*dst; unsigned cap,first,len,status; } ArgState;
static LookupFn lookup_fn=NULL;
static UnwindFn unwind_fn=NULL;
static unsigned char*trap=NULL,old_instruction=0;
static volatile LONG seen=0,valid=0;
static LONG CALLBACK trap_handler(PEXCEPTION_POINTERS ex){
 if(ex->ExceptionRecord->ExceptionCode!=EXCEPTION_BREAKPOINT||!trap)
  return EXCEPTION_CONTINUE_SEARCH;
 CONTEXT*actual=ex->ContextRecord;
 if((unsigned char*)(uintptr_t)actual->Rip!=trap&&
    (unsigned char*)(uintptr_t)actual->Rip!=trap+1)
  return EXCEPTION_CONTINUE_SEARCH;
 const DWORD64 sp=actual->Rsp,ret=*(DWORD64*)(uintptr_t)sp;
 const DWORD64 oldrbx=*(DWORD64*)(uintptr_t)(sp+8);
 const DWORD64 oldrdi=*(DWORD64*)(uintptr_t)(sp+16);
 const DWORD64 bp=actual->Rbp,r12=actual->R12,r13=actual->R13;
 DWORD64 imageBase=0;
 PRUNTIME_FUNCTION entry=lookup_fn((DWORD64)(uintptr_t)trap+1,&imageBase,NULL);
 if(!entry)return EXCEPTION_CONTINUE_SEARCH;
 CONTEXT unwound=*actual;
 unwound.Rip=(DWORD64)(uintptr_t)trap+1;
 void*handler=NULL;DWORD64 establisher=0;
 unwind_fn(0,imageBase,unwound.Rip,entry,&unwound,&handler,&establisher,NULL);
 const int ok=(unwound.Rip==ret&&unwound.Rsp==sp+8&&
   unwound.Rbx==oldrbx&&unwound.Rdi==oldrdi&&
   unwound.Rbp==bp&&unwound.R12==r12&&unwound.R13==r13);
 DWORD previous=0,unused=0;
 if(!VirtualProtect(trap,1,PAGE_EXECUTE_READWRITE,&previous))
  return EXCEPTION_CONTINUE_SEARCH;
 *trap=old_instruction;
 FlushInstructionCache(GetCurrentProcess(),trap,1);
 VirtualProtect(trap,1,previous,&unused);
 InterlockedExchange(&valid,ok?1:-1);
 InterlockedExchange(&seen,1);
 actual->Rip=(DWORD64)(uintptr_t)trap;
 return EXCEPTION_CONTINUE_EXECUTION;
}
static int fail(int n,const char*s){fprintf(stderr,"N69 unwind fail %d %s\n",n,s);return n;}
int main(int argc,char**argv){
 if(argc!=2)return fail(2,"need generated executable path");
 HMODULE mapped=LoadLibraryExA(argv[1],NULL,DONT_RESOLVE_DLL_REFERENCES);
 if(!mapped)return fail(3,"LoadLibraryEx failed");
 unsigned char*img=(unsigned char*)mapped;
 DWORD pe=*(DWORD*)(img+0x3c),op=pe+24;
 DWORD pdata=*(DWORD*)(img+op+112+3*8);
 DWORD bytes=*(DWORD*)(img+op+116+3*8);
 if(!pdata||bytes<24||bytes%12!=0||bytes>288)
  return fail(4,"invalid function table");
 PRUNTIME_FUNCTION table=(PRUNTIME_FUNCTION)(img+pdata);
 const unsigned char meta[]={1,10,4,0,10,0x74,2,0,5,0x34,1,0};
 const unsigned char saved[]={0x48,0x89,0x5C,0x24,0x08,
                              0x48,0x89,0x7C,0x24,0x10};
 PRUNTIME_FUNCTION helper=NULL;
 unsigned matches=0;
 for(unsigned i=0;i<bytes/12;i++){
  unsigned char*ui=img+table[i].UnwindData;
  if(!memcmp(ui,meta,sizeof(meta))){helper=&table[i];matches++;}
 }
 if(matches!=1||!helper)return fail(5,"N69 parser unwind record not unique");
 if(helper->BeginAddress>=helper->EndAddress)return fail(6,"empty helper record");
 unsigned char*code=img+helper->BeginAddress;
 if(memcmp(code,saved,sizeof(saved)))return fail(7,"helper prologue changed");
 HMODULE ntdll=GetModuleHandleA("ntdll.dll");
 lookup_fn=(LookupFn)GetProcAddress(ntdll,"RtlLookupFunctionEntry");
 unwind_fn=(UnwindFn)GetProcAddress(ntdll,"RtlVirtualUnwind");
 if(!lookup_fn||!unwind_fn)return fail(8,"missing Windows unwind APIs");
 PVOID veh=AddVectoredExceptionHandler(1,trap_handler);
 if(!veh)return fail(9,"AddVectoredExceptionHandler failed");
 void (*helper_fn)(ArgState*)=(void (*)(ArgState*)) (void*)code;
 const char*inputs[2]={"one two","\"a b\" tail"};
 const char*expected[2]={"one","a b"};
 for(int i=0;i<2;i++){
  char output[128]={0};
  ArgState state={inputs[i],output,sizeof(output),0,0,1};
  trap=code+10;old_instruction=*trap;
  seen=0;valid=0;
  DWORD old=0,unused=0;
  if(!VirtualProtect(trap,1,PAGE_EXECUTE_READWRITE,&old))return fail(10,"page RW");
  *trap=0xCC;FlushInstructionCache(GetCurrentProcess(),trap,1);
  VirtualProtect(trap,1,old,&unused);
  helper_fn(&state);
  if(seen!=1||valid!=1)return fail(11,"actual INT3 unwind did not restore RBX/RDI and caller");
  if(state.status!=0||state.len!=strlen(expected[i])||strcmp(output,expected[i]))
   return fail(12,"parser changed result after exception");
  printf("N69 real INT3=%d result='%s' restored RIP/RSP/RBX/RDI/RBP/R12/R13\n",i+1,output);
 }
 RemoveVectoredExceptionHandler(veh);
 FreeLibrary(mapped);
 printf("N69 args real unwind PASS 2/2\n");
 return 0;
}
