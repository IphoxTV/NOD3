#include <stdio.h>
#include <stdlib.h>
typedef struct { long long (*fn)(void*,long long); void* env; } Closure;
static long long adder(void* env,long long x){ return x + *(long long*)env; }
static long long apply(Closure f,long long n){ long long a=0; long long i=0; while(i<n){a=a+f.fn(f.env,i); i=i+1;} return a; }
int main(int argc,char**argv){ long long n=atoll(argv[1]); long long k=1; Closure f={adder,&k}; printf("%lld\n",apply(f,n)); return 0; }
