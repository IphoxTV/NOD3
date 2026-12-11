#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winnt.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef PRUNTIME_FUNCTION (WINAPI* LookupFn)(DWORD64,DWORD64*,PUNWIND_HISTORY_TABLE);
static int fail(int n,const char*msg){fprintf(stderr,"IR78 loader %d %s\n",n,msg);return n;}
int main(int argc,char**argv){
 if(argc!=3)return fail(2,"expected generated PE path and count");
 const unsigned expected=(unsigned)strtoul(argv[2],NULL,10);
 if(expected<25||expected>115)return fail(3,"invalid expected function count");
 unsigned char disk[512]={0};
 FILE*f=fopen(argv[1],"rb");
 if(!f)return fail(4,"cannot open input PE");
 size_t got=fread(disk,1,sizeof(disk),f);fclose(f);
 if(got<256||memcmp(disk,"MZ",2))return fail(5,"invalid disk header");
 DWORD peoff=0;memcpy(&peoff,disk+0x3c,4);
 if(peoff+24+32>got)return fail(6,"invalid disk optional header");
 uint64_t preferred=0;memcpy(&preferred,disk+peoff+24+24,8);
 void*reserved=VirtualAlloc((void*)(uintptr_t)preferred,65536,MEM_RESERVE,PAGE_NOACCESS);
 if(!reserved){
  MEMORY_BASIC_INFORMATION info={0};
  if(!VirtualQuery((void*)(uintptr_t)preferred,&info,sizeof(info))||info.State==MEM_FREE)
   return fail(7,"cannot block preferred ImageBase");
 }
 HMODULE module=LoadLibraryExA(argv[1],NULL,DONT_RESOLVE_DLL_REFERENCES);
 if(!module)return fail(8,"mapped PE load failed");
 unsigned char*b=(unsigned char*)module;
 if((uint64_t)(uintptr_t)module==preferred)return fail(9,"loader did not rebase");
 const DWORD pe=*(DWORD*)(b+0x3c),opt=pe+24;
 const DWORD pdata=*(DWORD*)(b+opt+112+3*8),bytes=*(DWORD*)(b+opt+116+3*8);
 if(!pdata||bytes!=expected*12)return fail(10,"wrong exception directory size");
 PRUNTIME_FUNCTION tables=(PRUNTIME_FUNCTION)(b+pdata);
 HMODULE ntdll=GetModuleHandleA("ntdll.dll");
 LookupFn lookup=(LookupFn)GetProcAddress(ntdll,"RtlLookupFunctionEntry");
 if(!lookup)return fail(11,"RtlLookupFunctionEntry unavailable");
 unsigned chains=0;
 for(unsigned i=0;i<expected;i++){
  if(tables[i].BeginAddress>=tables[i].EndAddress||!tables[i].UnwindData)
   return fail(12,"empty unwind interval");
  if(i&&tables[i].BeginAddress<tables[i-1].EndAddress)
   return fail(13,"function table overlaps");
  DWORD64 base=0;
  PRUNTIME_FUNCTION found=lookup((DWORD64)(uintptr_t)b+tables[i].BeginAddress+1,&base,NULL);
  if(!found)return fail(14,"Windows did not find RUNTIME_FUNCTION");
  if(found->BeginAddress!=tables[i].BeginAddress||
     found->EndAddress!=tables[i].EndAddress||
     found->UnwindData!=tables[i].UnwindData||
     base!=(DWORD64)(uintptr_t)b)
   return fail(15,"Windows lookup not same function");
  chains+=(((b[tables[i].UnwindData]>>3)&4)!=0);
 }
 if(!chains)return fail(16,"MSVC chained unwind records missing");
 printf("IR78 dynamic Windows lookup PASS count=%u chained=%u rebased=1\n",expected,chains);
 FreeLibrary(module);
 if(reserved)VirtualFree(reserved,0,MEM_RELEASE);
 return 0;
}
