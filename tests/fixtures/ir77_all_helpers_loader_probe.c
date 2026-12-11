#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winnt.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef PRUNTIME_FUNCTION (WINAPI *LookupFn)(DWORD64,DWORD64*,PUNWIND_HISTORY_TABLE);
static int fail(int code,const char*msg){fprintf(stderr,"IR77 all helpers loader %d %s\n",code,msg);return code;}
int main(int argc,char**argv){
 if(argc!=2)return fail(2,"expected generated PE path");
 unsigned char header[512]={0};
 FILE*f=fopen(argv[1],"rb");
 if(!f)return fail(3,"cannot open PE file");
 const size_t got=fread(header,1,sizeof(header),f);fclose(f);
 if(got<256||memcmp(header,"MZ",2))return fail(4,"bad DOS header");
 uint32_t peoff=0;memcpy(&peoff,header+0x3c,4);
 if(peoff>got-56||memcmp(header+peoff,"PE\0\0",4))return fail(5,"bad PE header");
 const unsigned char*op=header+peoff+24;
 uint64_t preferred=0;memcpy(&preferred,op+24,8);
 void*preferred_reserved=VirtualAlloc((void*)(uintptr_t)preferred,65536,MEM_RESERVE,PAGE_NOACCESS);
 if(!preferred_reserved){
  MEMORY_BASIC_INFORMATION mbi={0};
  if(!VirtualQuery((void*)(uintptr_t)preferred,&mbi,sizeof(mbi))||mbi.State==MEM_FREE)
   return fail(6,"unable to block preferred ImageBase");
 }
 HMODULE module=LoadLibraryExA(argv[1],NULL,DONT_RESOLVE_DLL_REFERENCES);
 if(!module)return fail(7,"Windows could not map executable at alternative base");
 unsigned char*b=(unsigned char*)module;
 const uint64_t actual=(uint64_t)(uintptr_t)module;
 if(actual==preferred)return fail(8,"no relocation observed");
 const uint32_t p=*(uint32_t*)(b+0x3c);
 const unsigned char*opt=b+p+24;
 const uint32_t pdata=*(uint32_t*)(opt+112+3*8);
 const uint32_t pdataSize=*(uint32_t*)(opt+116+3*8);
 const uint32_t relocSize=*(uint32_t*)(opt+116+5*8);
 if(pdataSize!=24*12||!pdata||relocSize!=12)return fail(9,"metadata directory changed");
 PRUNTIME_FUNCTION functions=(PRUNTIME_FUNCTION)(b+pdata);
 HMODULE ntdll=GetModuleHandleA("ntdll.dll");
 LookupFn lookup=(LookupFn)GetProcAddress(ntdll,"RtlLookupFunctionEntry");
 if(!lookup)return fail(10,"Windows RtlLookupFunctionEntry missing");
 unsigned hits=0,chains=0;
 for(unsigned i=0;i<24;i++){
  const DWORD begin=functions[i].BeginAddress,end=functions[i].EndAddress,ui=functions[i].UnwindData;
  if(begin>=end||!ui)return fail(11,"empty/invalid RUNTIME_FUNCTION");
  if(i&&begin<functions[i-1].EndAddress)return fail(12,"unsorted RUNTIME_FUNCTION ranges");
  DWORD64 base=0;
  PRUNTIME_FUNCTION actual_fn=lookup((DWORD64)(uintptr_t)b+begin+1,&base,NULL);
  if(!actual_fn)return fail(13,"Windows did not resolve an unwind entry");
  if(actual_fn->BeginAddress!=begin||actual_fn->EndAddress!=end||
     actual_fn->UnwindData!=ui||(DWORD64)(uintptr_t)b!=base)
   return fail(14,"Windows unwind function lookup did not match PE table");
  const unsigned flags=b[ui]>>3;
  if(flags&4)chains++;
  hits++;
 }
 if(chains<1)return fail(15,"no formatter CHAININFO entry found");
 printf("IR77 real Windows loader PASS imagebase=0x%llx preferred=0x%llx lookups=%u chains=%u\n",
  (unsigned long long)actual,(unsigned long long)preferred,hits,chains);
 FreeLibrary(module);
 if(preferred_reserved)VirtualFree(preferred_reserved,0,MEM_RELEASE);
 return 0;
}
