/* R3.F2: true INT3 Win64 prologue/epilogue boundary probe (NOD3 IR79).
 * Tests one General leaf with canonical unwind. Does NOT certify all code
 * paths, all functions, or full SEH semantics. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winnt.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef PRUNTIME_FUNCTION (WINAPI* LookupFn)(DWORD64,DWORD64*,PUNWIND_HISTORY_TABLE);
typedef PVOID (WINAPI* UnwindFn)(ULONG,DWORD64,DWORD64,PRUNTIME_FUNCTION,PCONTEXT,PVOID*,PDWORD64,PKNONVOLATILE_CONTEXT_POINTERS);
static LookupFn lookup_fn=NULL;
static UnwindFn unwind_fn=NULL;
static unsigned char*site=NULL,*entry=NULL,*epilogue=NULL;
static unsigned char old_byte=0;
static DWORD frame=0,offset=0,phase=0;
static volatile LONG seen=0,passed=0;
static int fail(int n,const char*msg){fprintf(stderr,"R3F2 real INT3 %d %s\n",n,msg);return n;}
static int restore_site(void){
 DWORD old=0,unused=0;
 if(!VirtualProtect(site,1,PAGE_EXECUTE_READWRITE,&old))return 0;
 *site=old_byte;
 FlushInstructionCache(GetCurrentProcess(),site,1);
 if(!VirtualProtect(site,1,old,&unused))return 0;
 return 1;
}
static LONG CALLBACK handle_breakpoint(PEXCEPTION_POINTERS p){
 if(!site||p->ExceptionRecord->ExceptionCode!=EXCEPTION_BREAKPOINT)return EXCEPTION_CONTINUE_SEARCH;
 CONTEXT*ctx=p->ContextRecord;
 const unsigned char*where=(unsigned char*)(uintptr_t)ctx->Rip;
 if(where!=site&&where!=site+1)return EXCEPTION_CONTINUE_SEARCH;
 const CONTEXT current=*ctx;
 if(!restore_site())return EXCEPTION_CONTINUE_SEARCH;
 uint64_t entryRsp=0;
 if(!phase){
  const uint32_t saved=(offset==0)?0:
    (offset==1)?8:(offset==2)?16:(offset==4)?24:(offset==5)?32:40;
  const uint32_t allocated=(offset>=14)?frame:0u;
  entryRsp=current.Rsp+(uint64_t)saved+allocated;
 }else{
  const uint32_t afterLea=(offset==0)?0u:
    (offset==4)?40u:(offset==6)?32u:(offset==7)?24u:
    (offset==9)?16u:(offset==10)?8u:0u;
  entryRsp=offset==0?current.Rbp+40u:current.Rsp+afterLea;
 }
 const uint64_t ret=*(uint64_t*)(uintptr_t)entryRsp;
 uint64_t bx=*(uint64_t*)(uintptr_t)(entryRsp-8);
 uint64_t di=*(uint64_t*)(uintptr_t)(entryRsp-16);
 uint64_t r12=*(uint64_t*)(uintptr_t)(entryRsp-24);
 uint64_t bp=*(uint64_t*)(uintptr_t)(entryRsp-32);
 uint64_t r13=*(uint64_t*)(uintptr_t)(entryRsp-40);
 if(!phase){
  if(offset<1)bx=current.Rbx;
  if(offset<2)di=current.Rdi;
  if(offset<4)r12=current.R12;
  if(offset<5)bp=current.Rbp;
  if(offset<7)r13=current.R13;
 }
 DWORD64 imageBase=0;
 PRUNTIME_FUNCTION found=lookup_fn((DWORD64)(uintptr_t)site,&imageBase,NULL);
 if(!found)return EXCEPTION_CONTINUE_SEARCH;
 CONTEXT out=current;out.Rip=(DWORD64)(uintptr_t)site;
 PVOID handler=NULL;DWORD64 establisher=0;
 unwind_fn(0,imageBase,out.Rip,found,&out,&handler,&establisher,NULL);
 const int ok=out.Rip==ret&&out.Rsp==entryRsp+8u&&
  out.Rbx==bx&&out.Rdi==di&&out.R12==r12&&out.Rbp==bp&&out.R13==r13;
 InterlockedExchange(&seen,1);
 InterlockedExchange(&passed,ok?1:-1);
 if(!ok){
  fprintf(stderr,"R3F2 site phase=%lu offset=%lu got RIP=%llx expected=%llx RSP=%llx expected=%llx\n",
   (unsigned long)phase,(unsigned long)offset,(unsigned long long)out.Rip,
   (unsigned long long)ret,(unsigned long long)out.Rsp,(unsigned long long)(entryRsp+8u));
 }
 ctx->Rip=(DWORD64)(uintptr_t)site; /* resume original instruction */
 return EXCEPTION_CONTINUE_EXECUTION;
}
static int run_site(unsigned char*target,unsigned off,unsigned kind){
 site=target;phase=kind;offset=off;seen=0;passed=0;
 old_byte=*site;
 if(old_byte==0xCC)return 0;
 DWORD old=0,unused=0;
 if(!VirtualProtect(site,1,PAGE_EXECUTE_READWRITE,&old))return 0;
 *site=0xCC;FlushInstructionCache(GetCurrentProcess(),site,1);
 if(!VirtualProtect(site,1,old,&unused))return 0;
 uint64_t (*leaf)(void)=(uint64_t (*)(void))(void*)entry;
 const uint64_t raw=leaf();
 if(!seen)restore_site();
 double result=0.0;memcpy(&result,&raw,8);
 const int ok=(seen==1&&passed==1&&result==7.0);
 site=NULL;
 return ok;
}
int main(int argc,char**argv){
 if(argc!=3)return fail(2,"generated PE and expected frame required");
 HMODULE mod=LoadLibraryExA(argv[1],NULL,DONT_RESOLVE_DLL_REFERENCES);
 if(!mod)return fail(3,"PE load failed");
 unsigned char*b=(unsigned char*)mod;
 DWORD pe=*(DWORD*)(b+0x3c),op=pe+24;
 DWORD pdata=*(DWORD*)(b+op+112+3*8),size=*(DWORD*)(b+op+116+3*8);
 if(!pdata||size<24||size%12)return fail(4,"missing exception metadata");
 PRUNTIME_FUNCTION rf=(PRUNTIME_FUNCTION)(b+pdata);
 if((rf[0].EndAddress-rf[0].BeginAddress)<70)return fail(5,"leaf too short");
 const unsigned char header[]={0x53,0x57,0x41,0x54,0x55,0x41,0x55,0x48,0x81,0xEC};
 entry=b+rf[0].BeginAddress;
 if(memcmp(entry,header,sizeof(header))!=0)return fail(6,"unexpected leaf prologue");
 frame=*(DWORD*)(entry+10);
 if(frame!=(DWORD)strtoul(argv[2],NULL,10))return fail(6,"frame mismatch");
 const unsigned char epi[]={0x48,0x8D,0x65,0x00,0x41,0x5D,0x5D,0x41,0x5C,0x5F,0x5B,0xC3};
 for(unsigned char*q=entry+22;q+sizeof(epi)<b+rf[0].EndAddress;q++){
  if(memcmp(q,epi,sizeof(epi))==0){epilogue=q;break;}
 }
 if(!epilogue)return fail(7,"canonical leaf epilogue not found");
 HMODULE ntdll=GetModuleHandleA("ntdll.dll");
 lookup_fn=(LookupFn)GetProcAddress(ntdll,"RtlLookupFunctionEntry");
 unwind_fn=(UnwindFn)GetProcAddress(ntdll,"RtlVirtualUnwind");
 if(!lookup_fn||!unwind_fn)return fail(8,"ntdll unwind unavailable");
 PVOID installed=AddVectoredExceptionHandler(1,handle_breakpoint);
 if(!installed)return fail(9,"VEH registration failed");
 const unsigned psites[]={0,1,2,4,5,7,14,22};
 const unsigned esites[]={0,4,6,7,9,10,11};
 unsigned pcount=0,ecount=0;
 for(unsigned i=0;i<sizeof(psites)/sizeof(psites[0]);i++){
  if(!run_site(entry+psites[i],psites[i],0))return fail(10,"prologue breakpoint or stack recovery failed");
  pcount++;
 }
 for(unsigned i=0;i<sizeof(esites)/sizeof(esites[0]);i++){
  if(!run_site(epilogue+esites[i],esites[i],1))return fail(11,"epilogue breakpoint or stack recovery failed");
  ecount++;
 }
 RemoveVectoredExceptionHandler(installed);
 FreeLibrary(mod);
 printf("R3F2 real Win64 INT3 PASS prologue=%u epilogue=%u frame=%u\n",pcount,ecount,(unsigned)frame);
 return 0;
}
