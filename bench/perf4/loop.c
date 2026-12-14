#include <stdio.h>
#include <stdlib.h>
int main(int argc,char**argv){ long long n=atoll(argv[1]); long long t=0; long long i=1; while(i<=n){t=t+i;i=i+1;} printf("%lld\n",t); return 0; }
