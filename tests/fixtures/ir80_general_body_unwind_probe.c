/* R3.F2: independent Windows x64 unwind metadata/body-frame verifier.
 * Uses synthetic machine frames, does not execute all functions or prove
 * exception handling in prologues, epilogues or every helper instruction. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winnt.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
typedef PRUNTIME_FUNCTION (WINAPI* LookupFn)(DWORD64,DWORD64*,PUNWIND_HISTORY_TABLE);
typedef PVOID (WINAPI* UnwindFn)(ULONG,DWORD64,DWORD64,PRUNTIME_FUNCTION,PCONTEXT,PVOID*,PDWORD64,PKNONVOLATILE_CONTEXT_POINTERS);
static int failure(int n,const char*why){fprintf(stderr,"R3F2 unwind error %d: %s\n",n,why);return n;}
int main(int argc,char**argv){
 if(argc!=3)return failure(2,"generated PE and expected function count required");
 const unsigned expected=(unsigned)strtoul(argv[2],NULL,10);
 if(expected<2||expected>32)return failure(3,"bad requested function count");
 HMODULE mod=LoadLibraryExA(argv[1],NULL,DONT_RESOLVE_DLL_REFERENCES);
 if(!mod)return failure(4,"cannot load NOD3 PE");
 unsigned char*base=(unsigned char*)mod;
 DWORD pe=*(DWORD*)(base+0x3c);
 DWORD op=pe+24,pdata=*(DWORD*)(base+op+112+3*8),bytes=*(DWORD*)(base+op+116+3*8);
 if(!pdata||bytes%12||bytes<expected*12){FreeLibrary(mod);return failure(5,"exception metadata");}
 PRUNTIME_FUNCTION tab=(PRUNTIME_FUNCTION)(base+pdata);
 unsigned total=bytes/12,seen=0,covered=0,frameMask=0;
 HMODULE ntdll=GetModuleHandleA("ntdll.dll");
 LookupFn lookup=(LookupFn)GetProcAddress(ntdll,"RtlLookupFunctionEntry");
 UnwindFn unwind=(UnwindFn)GetProcAddress(ntdll,"RtlVirtualUnwind");
 if(!lookup||!unwind){FreeLibrary(mod);return failure(6,"ntdll API missing");}
 unsigned char*buffer=(unsigned char*)_aligned_malloc(16384,16);
 if(!buffer){FreeLibrary(mod);return failure(7,"frame memory");}
 const unsigned offsets[]={0,64,192};
 const unsigned char pro[]={0x53,0x57,0x41,0x54,0x55,0x41,0x55,0x48,0x81,0xEC};
 for(unsigned i=0;i<total;i++){
  const unsigned char*ui=base+tab[i].UnwindData;
  if(ui[0]!=1||ui[1]!=22||ui[2]!=8||(ui[3]&15)!=5)continue;
  const DWORD entry=tab[i].BeginAddress,end=tab[i].EndAddress;
  if(end<=entry+22){_aligned_free(buffer);FreeLibrary(mod);return failure(8,"short general code");}
  unsigned char*function=base+entry;
  if(memcmp(function,pro,sizeof(pro))!=0){_aligned_free(buffer);FreeLibrary(mod);return failure(9,"prologue mismatch");}
  DWORD frame=*(DWORD*)(function+10),second=*(DWORD*)(function+18);
  if(frame<48||frame>240||frame%16||second!=frame||
    memcmp(function+14,"\x48\x8d\xac\x24",4)!=0||
    (unsigned)(ui[3]>>4)!=(unsigned)(frame/16u)){_aligned_free(buffer);FreeLibrary(mod);return failure(10,"frame layout not described by UNWIND_INFO");}
  if(frame==64u)frameMask|=1u;
  if(frame==96u)frameMask|=2u;
  if(frame==144u)frameMask|=4u;
  if(frame==240u)frameMask|=8u;
  DWORD64 imageBase=0;
  PRUNTIME_FUNCTION lookupResult=lookup((DWORD64)(uintptr_t)base+entry+22,&imageBase,NULL);
  if(!lookupResult||lookupResult->BeginAddress!=entry||imageBase!=(DWORD64)(uintptr_t)base){
   _aligned_free(buffer);FreeLibrary(mod);return failure(11,"lookup failed at first body instruction");
  }
  for(unsigned j=0;j<sizeof(offsets)/sizeof(offsets[0]);j++){
   memset(buffer,0,16384);
   const uint64_t rsp0=(((uint64_t)(uintptr_t)(buffer+8192))&~UINT64_C(15))+8;
   const uint64_t ret=UINT64_C(0x00007ff712345678)+i,rbx=UINT64_C(0x1122334455667788)+i;
   const uint64_t rdi=UINT64_C(0x2233445566778899)+i,r12=UINT64_C(0x33445566778899AA)+i;
   const uint64_t rbp=UINT64_C(0x445566778899AABB)+i,r13=UINT64_C(0x5566778899AABBCC)+i;
   *(uint64_t*)(uintptr_t)rsp0=ret;
   *(uint64_t*)(uintptr_t)(rsp0-8)=rbx;
   *(uint64_t*)(uintptr_t)(rsp0-16)=rdi;
   *(uint64_t*)(uintptr_t)(rsp0-24)=r12;
   *(uint64_t*)(uintptr_t)(rsp0-32)=rbp;
   *(uint64_t*)(uintptr_t)(rsp0-40)=r13;
   CONTEXT context;memset(&context,0,sizeof(context));
   context.ContextFlags=CONTEXT_FULL;
   context.Rip=(DWORD64)(uintptr_t)base+entry+22;
   context.Rbp=rsp0-40;
   context.Rsp=rsp0-40-frame-offsets[j];
   context.Rbx=UINT64_C(0xDEADDEAD);
   context.Rdi=UINT64_C(0xBEEFBEEF);
   context.R12=UINT64_C(0xAAAA1111);
   context.R13=UINT64_C(0xEEEE2222);
   PVOID handler=NULL;DWORD64 establisher=0;
   unwind(0,imageBase,context.Rip,lookupResult,&context,&handler,&establisher,NULL);
   if(context.Rip!=ret||context.Rsp!=rsp0+8||
    context.Rbx!=rbx||context.Rdi!=rdi||context.R12!=r12||
    context.Rbp!=rbp||context.R13!=r13){
    fprintf(stderr,"frame %u offset %u unwind mismatch\n",i,offsets[j]);
    _aligned_free(buffer);FreeLibrary(mod);return 12;
   }
   covered++;
  }
  seen++;
 }
 _aligned_free(buffer);FreeLibrary(mod);
 if(seen!=expected)return failure(13,"General function count mismatch");
 if(frameMask!=15u)return failure(14,"expected four frame size classes 64/96/144/240 absent");
 printf("R3F2 General Win64 body unwind PASS functions=%u variants=%u classes=64,96,144,240\n",seen,covered);
 return 0;
}
