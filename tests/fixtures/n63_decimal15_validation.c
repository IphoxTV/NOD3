#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
extern uint64_t n63_decimal15_exact(char* out, uint64_t bits);
int main(void){
  const uint64_t cases[]={
   0, 0x8000000000000000ULL, 0x3ff0000000000000ULL,
   0xbff0000000000000ULL,0x3fb999999999999aULL,
   0x3ff3c0ca428c59fbULL,0x7fefffffffffffffULL,
   0x0010000000000000ULL,0x0000000000000001ULL,
   0x3f1a36e2eb1c432dULL,0x3f1a36e2eb1c432cULL,
   0x4341c37937e08000ULL,0x430c6bf526340000ULL,
   0x42d6bcc41e900000ULL,0x405edd2f1a9fbe77ULL,
   0x3fefffffffffffffULL
  };
  char want[128],got[128];
  int mismatch=0;
  for(unsigned k=0;k<sizeof(cases)/sizeof(cases[0])+20000;k++){
   uint64_t bits;
   if(k<sizeof(cases)/sizeof(cases[0]))bits=cases[k];
   else {
    static uint64_t x=0x123456789abcdef0ULL;
    x=x*6364136223846793005ULL+1442695040888963407ULL;
    bits=x;
   }
   if((bits & 0x7ff0000000000000ULL)==0x7ff0000000000000ULL)continue;
   double d=0;memcpy(&d,&bits,8);
   snprintf(want,sizeof(want),"%.15g",d);
   uint64_t n=n63_decimal15_exact(got,bits);
   if(n!=strlen(got)||strcmp(want,got)){
    mismatch++;
    if(mismatch<=12)
     printf("MISMATCH bits=%016llx expected=%s got=%s len=%llu\n",
       (unsigned long long)bits,want,got,(unsigned long long)n);
   }
  }
  printf("CHECKED=20016 MISMATCHES=%d\n",mismatch);
  return mismatch?2:0;
}
