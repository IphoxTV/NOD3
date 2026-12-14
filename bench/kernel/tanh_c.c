/* bench/kernel/tanh_c.c - plain C tanh_1m contender: libm tanh()
 * scalar loop, fresh malloc per rep, same data/protocol as
 * tanh_bench.n3. This is also the pre-kernel NOD3 tanh kernel
 * (scalar libm tanh over the block) modulo handle overhead.
 * Built gcc -O2 -std=c11 generic, like bench/numerico c_bench. */
#define _POSIX_C_SOURCE 199309L
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
static double now_ms(void){
    struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t);
    return t.tv_sec*1e3+t.tv_nsec/1e6;
}
int main(int argc,char** argv){
    int reps=argc>1?atoi(argv[1]):1;
    int warmup=argc>2?atoi(argv[2]):0;
    size_t n=1000000;
    double* a=(double*)malloc(n*sizeof(double));
    for(size_t i=0;i<n;++i)a[i]=(double)(i%97)/97.0*4.0-2.0;
    double* times=(double*)malloc((size_t)reps*sizeof(double));
    double* out=NULL;
    for(int rep=0;rep<warmup+reps;++rep){
        double t0=now_ms();
        double* fresh=(double*)malloc(n*sizeof(double));
        for(size_t i=0;i<n;++i)fresh[i]=tanh(a[i]);
        double t1=now_ms();
        if(rep>=warmup)times[rep-warmup]=t1-t0;
        free(out); out=fresh;
    }
    double total=0;
    for(size_t i=0;i<n;++i)total+=out[i];
    printf("{\"task\":\"tanh_1m\",\"times_ms\":[");
    for(int i=0;i<reps;++i)printf("%s%.6f",i?",":"",times[i]);
    printf("],\"checksum\":[%.17g]}\n",total);
    free(out);free(a);free(times);
    return 0;
}
