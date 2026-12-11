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
static int require_live_operand=0;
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
 const int ok=(!require_live_operand||old.Rsp<old.R13) &&
  next.Rip==ret && next.Rsp==parent_rsp+8 &&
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
 const int deep=(argc>=3&&!strcmp(argv[2],"--deep"));
 const int require_rebased=(argc==4&&deep&&!strcmp(argv[3],"--require-rebased"));
 if(argc!=2&&!(argc==3&&deep)&&!require_rebased)
  return fail(2,"expected generated PE path [--deep [--require-rebased]]");
 /* Read the original PE ImageBase FROM DISK. The Windows loader may
  * rewrite OptionalHeader.ImageBase in the mapped memory image, so
  * comparing the mapped header to HMODULE is not a relocation test.
  * Occupying the on-disk preferred base forces a real rebase here.
  */
 void*reserved_base=NULL;
 uint64_t preferred_disk=0;
 if(require_rebased){
  unsigned char header[512]={0};
  FILE*file=fopen(argv[1],"rb");
  if(!file)return fail(17,"cannot open disk PE headers");
  const size_t got=fread(header,1,sizeof(header),file);
  fclose(file);
  if(got<256||memcmp(header,"MZ",2))return fail(18,"invalid disk DOS header");
  uint32_t peoff=0;memcpy(&peoff,header+0x3c,sizeof(peoff));
  if(peoff>got-56)return fail(19,"invalid disk PE optional header");
  memcpy(&preferred_disk,header+peoff+48,sizeof(preferred_disk));
  void*prefer=(void*)(uintptr_t)preferred_disk;
  reserved_base=VirtualAlloc(prefer,65536,MEM_RESERVE,PAGE_NOACCESS);
  if(!reserved_base){
   MEMORY_BASIC_INFORMATION info={0};
   if(!VirtualQuery(prefer,&info,sizeof(info))||info.State==MEM_FREE)
    return fail(16,"could not occupy preferred ImageBase for rebase test");
  }
 }
 HMODULE mapped=LoadLibraryExA(argv[1],NULL,DONT_RESOLVE_DLL_REFERENCES);
 if(!mapped)return fail(3,"mapping failed");
 unsigned char*b=(unsigned char*)mapped;
 DWORD pe=*(DWORD*)(b+0x3c),opt=pe+24;
 const uint64_t mapped_header_imagebase=*(uint64_t*)(b+opt+24);
 const uint64_t actual=(uint64_t)(uintptr_t)mapped;
 if(require_rebased){
  if(actual==preferred_disk)return fail(15,"ASLR image mapped at DISK preferred base");
  printf("same-process-real-rebase PASS base=0x%llx preferred-disk=0x%llx mapped-header=0x%llx\n",
   (unsigned long long)actual,(unsigned long long)preferred_disk,
   (unsigned long long)mapped_header_imagebase);
 }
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
  require_live_operand=deep;
  if(deep){
   unsigned char*end=b+tab[i].EndAddress;
   for(unsigned char*q=entry+16;q+8<end;q++){
    /* mov rax,[r13+disp32] ; push rax: next byte is an
     * instruction boundary while the RPN operand is live on RSP.
     */
    if(q[0]==0x49&&q[1]==0x8B&&q[2]==0x85&&q[7]==0x50){
     DWORD disp=*(DWORD*)(q+3);
     if(disp<2304u){trap_at=q+8;break;}
    }
   }
   if(trap_at==entry+16)return fail(12,"no RPN operand push found");
  }
  saved_byte=*trap_at;
  called=0;passed=0;
  DWORD protect=0,unused=0;
  if(!VirtualProtect(trap_at,1,PAGE_EXECUTE_READWRITE,&protect))
   return fail(9,"cannot instrument graph thunk");
  *trap_at=0xCC;
  FlushInstructionCache(GetCurrentProcess(),trap_at,1);
  VirtualProtect(trap_at,1,protect,&unused);
  if(deep){
   /* Native General calls push their boxed args. A tiny isolated
    * executable stub establishes valid shadow space and pushes a
    * double(2.0) so the graph can reach a real RPN expression.
    * The VEH unwinds directly to the stub after CALL (no imports).
    */
   unsigned char stub[48];size_t n=0;
   const unsigned char start[]={0x48,0x83,0xEC,0x20,0x48,0xB8};
   memcpy(stub+n,start,sizeof(start));n+=sizeof(start);
   const uint64_t two=UINT64_C(0x4000000000000000);
   memcpy(stub+n,&two,sizeof(two));n+=sizeof(two);
   stub[n++]=0x50;stub[n++]=0x48;stub[n++]=0xB8;
   const uint64_t fn=(uint64_t)(uintptr_t)entry;
   memcpy(stub+n,&fn,sizeof(fn));n+=sizeof(fn);
   const unsigned char end[]={0xFF,0xD0,0x48,0x83,0xC4,0x28,0xC3};
   memcpy(stub+n,end,sizeof(end));n+=sizeof(end);
   void*mem=VirtualAlloc(NULL,4096,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);
   if(!mem)return fail(13,"stub allocation");
   memcpy(mem,stub,n);
   DWORD oldprot=0;
   if(!VirtualProtect(mem,4096,PAGE_EXECUTE_READ,&oldprot))
    return fail(14,"stub protection");
   FlushInstructionCache(GetCurrentProcess(),mem,n);
   void (*invoke)(void)=(void (*)(void))mem;
   invoke();
   VirtualFree(mem,0,MEM_RELEASE);
  }else{
   void (*graph_entry)(void)=(void (*)(void))(void*)entry;
   graph_entry();
  }
  if(called!=1||passed!=1)return fail(10,"real graph frame unwind failed");
  printf("graph-thunk=%d breakpoint=1 unwind=1 resumed-to-caller=1\n",tested);
  tested++;
 }
 RemoveVectoredExceptionHandler(veh);
 FreeLibrary(mapped);
 if(reserved_base)VirtualFree(reserved_base,0,MEM_RELEASE);
 if(tested!=2)return fail(11,"expected evaluate and seek graph thunks");
 printf("graph-real-unwind PASS thunks=%d mode=%s\n",tested,deep?"live-RPN-operand":"thunk-entry");
 return 0;
}
