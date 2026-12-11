#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "nod3_ir63_decimal15_blob.h"
typedef uint64_t (*N63Format)(char*,uint64_t);
int main(void){
 void*memory=VirtualAlloc(NULL,sizeof(n63_decimal15_code),MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);
 if(!memory)return 3;
 memcpy(memory,n63_decimal15_code,sizeof(n63_decimal15_code));
 DWORD old=0;
 if(!VirtualProtect(memory,sizeof(n63_decimal15_code),PAGE_EXECUTE_READ,&old))return 4;
 if(!FlushInstructionCache(GetCurrentProcess(),memory,sizeof(n63_decimal15_code)))return 5;
 N63Format fmt=(N63Format)((unsigned char*)memory+n63_decimal15_offset);
 const uint64_t specials[]={
  0,0x8000000000000000ULL,0x3ff0000000000000ULL,
  0x3fb999999999999aULL,0x7fefffffffffffffULL,
  0x0010000000000000ULL,0x0000000000000001ULL,
  0x3f1a36e2eb1c432cULL,0x3f1a36e2eb1c432dULL,
  0x3fefffffffffffffULL,0xc2ffa0c131aad428ULL,
  0x72ffde133d63d7edULL,0x0184a7a0b57e1250ULL
 };
 const unsigned ncases=(unsigned)(sizeof(specials)/sizeof(specials[0]));
 uint64_t x=0x123456789abcdef0ULL;
 char want[128],got[128];
 int mismatch=0;unsigned total=0;
 for(unsigned k=0;k<100000u+ncases;k++){
  uint64_t bits;
  if(k<ncases)bits=specials[k];
  else{
   x=x*6364136223846793005ULL+1442695040888963407ULL;
   bits=x;
  }
  if((bits&0x7ff0000000000000ULL)==0x7ff0000000000000ULL)continue;
  double d;memcpy(&d,&bits,8);
  snprintf(want,sizeof(want),"%.15g",d);
  uint64_t length=fmt(got,bits);
  if(length!=strlen(got)||strcmp(want,got)){
   mismatch++;
   if(mismatch<8)printf("MISMATCH %016llx expected %s got %s\n",
     (unsigned long long)bits,want,got);
  }
  total++;
 }
 printf("PE64_BLOB_SAMPLES=%u MISMATCHES=%d CODE_BYTES=%zu ENTRY=%u\n",
  total,mismatch,sizeof(n63_decimal15_code),n63_decimal15_offset);
 VirtualFree(memory,0,MEM_RELEASE);
 return mismatch?2:0;
}
