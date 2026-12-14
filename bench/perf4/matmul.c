#include <stdio.h>
#include <stdlib.h>
int main(int argc,char**argv){ long long n=atoll(argv[1]);
 long long *a=malloc(sizeof(long long)*n*n), *b=malloc(sizeof(long long)*n*n);
 for(long long i=0;i<n;i++) for(long long j=0;j<n;j++){ a[i*n+j]=(i*3+j*5)%7; b[i*n+j]=(i*7+j*2)%5; }
 long long checksum=0;
 for(long long i=0;i<n;i++) for(long long j=0;j<n;j++){ long long s=0; for(long long k=0;k<n;k++) s=s+a[i*n+k]*b[k*n+j]; checksum=checksum+s; }
 printf("%lld\n",checksum); return 0; }
