
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
static long fib(long n){return n<2?n:fib(n-1)+fib(n-2);}
int main(int argc,char**argv){
 if(!strcmp(argv[1],"fib")){long s=0;for(int i=0;i<200;i++)s+=fib(20);printf("%ld\n",s);return 0;}
 if(!strcmp(argv[1],"pisum")){double s=0;for(int j=0;j<500;j++)for(int i=1;i<=10000;i++)s+=1.0/((double)i*i);printf("%.15g\n",s);return 0;}
 if(!strcmp(argv[1],"loop")){long acc=0;for(long i=0;i<20000000;i++)acc=(acc+i)%1000000007;printf("%ld\n",acc);return 0;}
 if(!strcmp(argv[1],"matmul")){int n=1000;double*a=malloc(8*n*n),*b=malloc(8*n*n),*c=calloc(n*n,8);
  for(int i=0;i<n;i++)for(int j=0;j<n;j++){a[i*n+j]=((i*31+j*17)%97)/97.0-0.5;b[i*n+j]=((i*13+j*29)%89)/89.0-0.5;}
  for(int i=0;i<n;i++)for(int k=0;k<n;k++){double aik=a[i*n+k];for(int j=0;j<n;j++)c[i*n+j]+=aik*b[k*n+j];}
  double s=0;for(int i=0;i<n*n;i++)s+=c[i];printf("%.15g\n",s);return 0;}
 return 2;}
