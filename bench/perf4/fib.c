#include <stdio.h>
#include <stdlib.h>
static long long fib(long long n){ if(n<=1) return n; return fib(n-1)+fib(n-2); }
int main(int argc,char**argv){ long long n=atoll(argv[1]); printf("%lld\n",fib(n)); return 0; }
