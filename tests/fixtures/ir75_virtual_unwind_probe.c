#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winnt.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef PRUNTIME_FUNCTION (WINAPI *LookFn)(DWORD64,DWORD64*,PUNWIND_HISTORY_TABLE);
typedef PVOID (WINAPI *UnwindFn)(ULONG,DWORD64,DWORD64,PRUNTIME_FUNCTION,PCONTEXT,PVOID*,PDWORD64,PKNONVOLATILE_CONTEXT_POINTERS);
static int fail(int code,const char*msg){fprintf(stderr,"unwind probe %d: %s\n",code,msg);return code;}
int main(int argc,char**argv){
 if(argc!=2)return fail(2,"expected EXE pathname");
 HMODULE mod=LoadLibraryExA(argv[1],NULL,DONT_RESOLVE_DLL_REFERENCES);
 if(!mod)return fail(3,"LoadLibraryEx could not map generated PE64");
 unsigned char*b=(unsigned char*)mod;
 DWORD peoff=*(DWORD*)(b+0x3c);unsigned char*op=b+peoff+24;
 const DWORD pdata=*(DWORD*)(op+112+3*8),pbytes=*(DWORD*)(op+116+3*8);
 if(!pdata||pbytes<12||(pbytes%12)!=0||pbytes>192){
  FreeLibrary(mod);return fail(4,"pdata directory invalid");}
 const unsigned count=pbytes/12u;
 PRUNTIME_FUNCTION rf=(PRUNTIME_FUNCTION)(b+pdata);
 HMODULE ntdll=GetModuleHandleA("ntdll.dll");if(!ntdll)return fail(5,"ntdll unavailable");
 LookFn lookup=(LookFn)GetProcAddress(ntdll,"RtlLookupFunctionEntry");
 UnwindFn unwind=(UnwindFn)GetProcAddress(ntdll,"RtlVirtualUnwind");
 if(!lookup||!unwind)return fail(6,"Windows unwind functions unavailable");
 unsigned char*buf=(unsigned char*)_aligned_malloc(8192,16);
 if(!buf)return fail(10,"stack test buffer allocation");
 for(unsigned f=0;f<count;f++){
  DWORD64 imageBase=0;
  const DWORD entry=rf[f].BeginAddress;
  if(entry+32>rf[f].EndAddress){_aligned_free(buf);return fail(9,"function too short");}
  PRUNTIME_FUNCTION found=lookup((DWORD64)b+entry+32,&imageBase,NULL);
  if(!found){_aligned_free(buf);return fail(7,"RtlLookupFunctionEntry did not find generated .pdata");}
  if(found->BeginAddress!=rf[f].BeginAddress||found->EndAddress!=rf[f].EndAddress){
   _aligned_free(buf);return fail(8,"function table inconsistent");}
  const unsigned char*ui=b+rf[f].UnwindData;
  const int graph=(ui[3]&15)==13;
  const DWORD frame=*(DWORD*)(b+entry+(graph?9:10));
  if(graph){
   if(frame!=2304||ui[1]!=16||ui[2]!=7){
    _aligned_free(buf);return fail(9,"graph prologue metadata unsupported");
   }
  }else if(frame<48||frame>240||(frame&15)){
   _aligned_free(buf);return fail(9,"General prologue frame unsupported");
  }
  memset(buf,0,8192);
  const uint64_t r0=(((uint64_t)(uintptr_t)buf+4096)&~UINT64_C(15))+8;
  const uint64_t ret=UINT64_C(0x00007ff712345678);
  const uint64_t rb=UINT64_C(0x1122334455667788),rd=UINT64_C(0x2233445566778899);
  const uint64_t r12=UINT64_C(0x33445566778899AA),rp=UINT64_C(0x445566778899AABB);
  const uint64_t r13=UINT64_C(0x5566778899AABBCC);
  *(uint64_t*)(uintptr_t)r0=ret;
  *(uint64_t*)(uintptr_t)(r0-8)=rb;
  *(uint64_t*)(uintptr_t)(r0-16)=rd;
  *(uint64_t*)(uintptr_t)(r0-24)=r12;
  *(uint64_t*)(uintptr_t)(r0-32)=graph?r13:rp;
  if(!graph)*(uint64_t*)(uintptr_t)(r0-40)=r13;
  CONTEXT c;memset(&c,0,sizeof(c));c.ContextFlags=CONTEXT_FULL;
  c.Rip=(DWORD64)b+entry+32;
  c.Rbp=graph?rp:r0-40;
  c.Rsp=graph?(r0-32-frame-24):(r0-40-frame-24);
  c.Rbx=UINT64_C(0xDEADBEEF);c.Rdi=UINT64_C(0xC0FEBABE);
  c.R12=UINT64_C(0xDEADBEEF);
  c.R13=graph?(r0-32-frame):UINT64_C(0xDEADBEEF);
  void*handler=NULL;DWORD64 establisher=0;
  unwind(0,(DWORD64)b,c.Rip,found,&c,&handler,&establisher,NULL);
  const int success=(c.Rip==ret&&c.Rsp==r0+8&&c.Rbx==rb&&c.Rdi==rd&&
    c.R12==r12&&c.Rbp==rp&&c.R13==r13);
  if(!success){
   printf("unwind FAIL function=%u frame=%u rip=%llx rsp=%llx expected_rsp=%llx\n",
    f,(unsigned)frame,(unsigned long long)c.Rip,
    (unsigned long long)c.Rsp,(unsigned long long)(r0+8));
   _aligned_free(buf);FreeLibrary(mod);return 11;
  }
  printf("function=%u type=%s unwind recovered RIP RSP RBX RDI R12 RBP R13, frame=%u\n",
   f,graph?"graph":"General",(unsigned)frame);
 }
 _aligned_free(buf);FreeLibrary(mod);
 printf("unwind PASS functions=%u\n",count);
 return 0;
}
