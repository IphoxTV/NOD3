/* bench/kernel/kernel_test.c - direct tests of the numeric pack
 * kernels in include/nod3_pack_array.h, with a minimal stub of
 * the runtime value layer (the pack only needs the handful of
 * constructors below). This exercises the internal kernels
 * (scalar / scalar-FMA / AVX2 / AVX-512 clones) bit-for-bit,
 * which the language surface cannot reach directly.
 *
 * Build+run:  gcc -O2 -std=c11 -Wall -Wextra -o /tmp/kernel_test \
 *               bench/kernel/kernel_test.c -lm && /tmp/kernel_test
 * ASan/UBSan: same with -O1 -g -fsanitize=address,undefined
 * Exit code 0 iff every check passes; metrics are printed. */
#define _POSIX_C_SOURCE 200809L
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { N3G_NIL, N3G_NUMBER, N3G_STRING, N3G_LIST, N3G_MAP,
       N3G_BOOL };
typedef struct N3GValue N3GValue;
struct N3GList { size_t len, cap; N3GValue* data; };
struct N3GValue {
    int kind;
    union { double number; const char* str;
            struct N3GList* list; int boolean; } as;
};
#define N3G_COLD
static const char* stub_error = NULL;
static int stub_ok = 1;
static N3GValue n3g_num(double d){
    N3GValue v; v.kind=N3G_NUMBER; v.as.number=d; return v; }
static N3GValue n3g_nil(void){
    N3GValue v; v.kind=N3G_NIL; v.as.number=0; return v; }
static N3GValue n3g_bool(int b){
    N3GValue v; v.kind=N3G_BOOL; v.as.boolean=b; return v; }
static N3GValue n3g_str(const char* s){
    N3GValue v; v.kind=N3G_STRING; v.as.str=s; return v; }
static N3GValue n3g_map(void){
    N3GValue v; v.kind=N3G_MAP; v.as.number=0; return v; }
static N3GValue n3g_map_cap(int n){ (void)n; return n3g_map(); }
static void n3g_set(N3GValue m,N3GValue k,N3GValue v){
    (void)m;(void)k;(void)v; }
static N3GValue n3g_list(void){
    N3GValue v; v.kind=N3G_LIST;
    v.as.list=(struct N3GList*)calloc(1,sizeof(struct N3GList));
    return v; }
static N3GValue n3g_list_cap(size_t n){
    (void)n; return n3g_list(); }
static void n3g_push(N3GValue l,N3GValue e){
    struct N3GList* x=l.as.list;
    if(x->len==x->cap){
        x->cap=x->cap?x->cap*2:16;
        x->data=(N3GValue*)realloc(x->data,
                                   x->cap*sizeof(N3GValue));
    }
    x->data[x->len++]=e;
}
static N3GValue n3g_io_result(int ok,N3GValue v,const char* err){
    stub_ok=ok; stub_error=err; return v;
}

#include "../../include/nod3_pack_array.h"

static int failures = 0;
#define CHECK(cond, ...) do { \
    if(!(cond)){ ++failures; \
        printf("FAIL %s:%d: ",__FILE__,__LINE__); \
        printf(__VA_ARGS__); printf("\n"); } \
} while(0)

static long long ulp_diff(double a,double b){
    int64_t x,y; memcpy(&x,&a,8); memcpy(&y,&b,8);
    if(x<0)x=INT64_MIN-x;
    if(y<0)y=INT64_MIN-y;
    long long d=(long long)(x-y);
    return d<0?-d:d;
}
static uint64_t rng_state = 0x9e3779b97f4a7c15ULL;
static double rnd(void){ /* [0,1) */
    rng_state^=rng_state<<13; rng_state^=rng_state>>7;
    rng_state^=rng_state<<17;
    return (double)(rng_state>>11)*(1.0/9007199254740992.0);
}

static void test_accuracy(void){
    double maxrel=0,maxz=0; long long maxulp=0; double maxulpz=0;
    for(int i=0;i<=2000000;++i){
        double z=i*0.00037; /* 0..740 */
        double e=n3g_arr_expm_impl(z,NULL),ref=exp(-z);
        if(ref>1e-300){
            double rel=fabs(e-ref)/ref;
            if(rel>maxrel){maxrel=rel;maxz=z;}
        }
        long long u=ulp_diff(e,ref);
        if(u>maxulp){maxulp=u;maxulpz=z;}
    }
    printf("expm vs libm exp: maxrel %.3e (z=%.3f, ref>1e-300) "
           "maxulp %lld (z=%.3f)\n",maxrel,maxz,maxulp,maxulpz);
    CHECK(maxulp<=4,"expm ulp bound");
    CHECK(maxrel<=1e-15,"expm rel bound");

    maxrel=0;maxulp=0;
    for(int i=-2000000;i<=2000000;++i){
        double x=i*0.00001; /* -20..20 */
        double e=n3g_arr_expm_impl(fabs(x),NULL);
        double s=(x>=0?1.0:e)/(1.0+e);
        double ref=x>=0?1.0/(1.0+exp(-x))
                       :exp(x)/(1.0+exp(x));
        double rel=fabs(s-ref)/ref;
        if(rel>maxrel){maxrel=rel;maxz=x;}
        long long u=ulp_diff(s,ref);
        if(u>maxulp){maxulp=u;maxulpz=x;}
    }
    printf("sigmoid vs libm formula: maxrel %.3e (x=%.3f) "
           "maxulp %lld (x=%.3f)\n",maxrel,maxz,maxulp,maxulpz);
    CHECK(maxulp<=4,"sigmoid ulp bound");

    maxrel=0;maxulp=0;
    for(int i=-2000000;i<=2000000;++i){
        double x=i*0.00001;
        double d; double e=n3g_arr_expm_impl(2.0*fabs(x),&d);
        double t=copysign(d/(1.0+e),x),ref=tanh(x);
        if(ref!=0){
            double rel=fabs(t-ref)/fabs(ref);
            if(rel>maxrel){maxrel=rel;maxz=x;}
        }
        long long u=ulp_diff(t,ref);
        if(u>maxulp){maxulp=u;maxulpz=x;}
    }
    printf("tanh vs libm: maxrel %.3e (x=%.5f) maxulp %lld "
           "(x=%.5f)\n",maxrel,maxz,maxulp,maxulpz);
    CHECK(maxulp<=6,"tanh ulp bound");
    CHECK(maxrel<=1e-15,"tanh rel bound (incl. near zero)");

    /* tanh at tiny magnitudes: relative error must stay ~ulp,
     * this is what the accurate 1-e numerator is for. */
    maxrel=0;
    for(int e=-300;e<0;++e){
        double x=ldexp(1.23456789,e);
        double d; double ex=n3g_arr_expm_impl(2.0*x,&d);
        double t=d/(1.0+ex),ref=tanh(x);
        double rel=fabs(t-ref)/ref;
        if(rel>maxrel)maxrel=rel;
    }
    printf("tanh tiny (2^-300..1): maxrel %.3e\n",maxrel);
    CHECK(maxrel<=1e-15,"tanh tiny rel bound");

    /* Edges. */
    CHECK(n3g_arr_expm_impl(0,NULL)==1.0,"expm(0)==1");
    CHECK(n3g_arr_expm_impl(746,NULL)==0,"expm(746)==0");
    CHECK(n3g_arr_expm_impl(1e308,NULL)==0,"expm(1e308)==0");
    CHECK(n3g_arr_expm_impl(INFINITY,NULL)==0,"expm(inf)==0");
    double d; double e=n3g_arr_expm_impl(INFINITY,&d);
    CHECK(e==0&&d==1.0,"expm(inf) d==1");
    CHECK(n3g_arr_expm_impl(745,NULL)>0,"expm(745) subnormal>0");
}

static void test_clone_bits(void){
    size_t n=100003; /* odd: exercises every tail */
    double* a=(double*)malloc(n*sizeof(double));
    double* o1=(double*)malloc(n*sizeof(double));
    double* o2=(double*)malloc(n*sizeof(double));
    double* o3=(double*)malloc(n*sizeof(double));
    double* o4=(double*)malloc(n*sizeof(double));
    for(size_t i=0;i<n;++i){
        double u=rnd();
        /* mix of scales incl. saturation and near-zero */
        a[i]=(u-0.5)*(i%7==0?2000.0:(i%5==0?0.001:40.0));
    }
    a[0]=0;a[1]=-0.0;a[2]=1000;a[3]=-1000;a[4]=1e308;a[5]=-1e308;
    a[6]=1e-300;a[7]=-1e-300;
    int lvl=n3g_arr_simd_level(),fma=n3g_arr_fma_ok();
    printf("simd_level=%d fma=%d\n",lvl,fma);
    n3g_arr_k_sigmoid_base(o1,a,n);
#if N3G_ARR_SIMD_CLONES
    if(fma){
        n3g_arr_k_sigmoid_fma(o2,a,n);
        CHECK(!memcmp(o1,o2,n*sizeof(double)),
              "sigmoid scalar==scalar-fma bits");
        if(lvl>=1){
            n3g_arr_k_sigmoid_avx2(o3,a,n);
            CHECK(!memcmp(o1,o3,n*sizeof(double)),
                  "sigmoid scalar==avx2 bits");
        }
        if(lvl>=2){
            n3g_arr_k_sigmoid_avx512(o4,a,n);
            CHECK(!memcmp(o1,o4,n*sizeof(double)),
                  "sigmoid scalar==avx512 bits");
        }
    }
#endif
    n3g_arr_k_tanh_base(o1,a,n);
#if N3G_ARR_SIMD_CLONES
    if(fma){
        n3g_arr_k_tanh_fma(o2,a,n);
        CHECK(!memcmp(o1,o2,n*sizeof(double)),
              "tanh scalar==scalar-fma bits");
        if(lvl>=1){
            n3g_arr_k_tanh_avx2(o3,a,n);
            CHECK(!memcmp(o1,o3,n*sizeof(double)),
                  "tanh scalar==avx2 bits");
        }
        if(lvl>=2){
            n3g_arr_k_tanh_avx512(o4,a,n);
            CHECK(!memcmp(o1,o4,n*sizeof(double)),
                  "tanh scalar==avx512 bits");
        }
    }
#endif
    CHECK(o1[0]==0&&signbit(o1[1]),"tanh(0)=0 tanh(-0)=-0");
    CHECK(o1[2]==1.0&&o1[3]==-1.0,"tanh saturation");
    free(a);free(o1);free(o2);free(o3);free(o4);
}

static void test_elementwise(void){
    size_t n=100003;
    double* a=(double*)malloc(n*sizeof(double));
    double* b=(double*)malloc(n*sizeof(double));
    double* o=(double*)malloc(n*sizeof(double));
    double* ref=(double*)malloc(n*sizeof(double));
    for(size_t i=0;i<n;++i){
        a[i]=(rnd()-0.5)*ldexp(1.0,(int)(i%61)-30);
        b[i]=(rnd()-0.5)*4.0;
    }
    int bad;
    bad=n3g_arr_k_add(o,a,b,n);
    for(size_t i=0;i<n;++i)ref[i]=a[i]+b[i];
    CHECK(!bad&&!memcmp(o,ref,n*sizeof(double)),"add bits");
    bad=n3g_arr_k_sub(o,a,b,n);
    for(size_t i=0;i<n;++i)ref[i]=a[i]-b[i];
    CHECK(!bad&&!memcmp(o,ref,n*sizeof(double)),"sub bits");
    bad=n3g_arr_k_mul(o,a,b,n);
    for(size_t i=0;i<n;++i)ref[i]=a[i]*b[i];
    CHECK(!bad&&!memcmp(o,ref,n*sizeof(double)),"mul bits");
    bad=n3g_arr_k_scale(o,a,-2.5,n);
    for(size_t i=0;i<n;++i)ref[i]=a[i]*-2.5;
    CHECK(!bad&&!memcmp(o,ref,n*sizeof(double)),"scale bits");
    bad=n3g_arr_k_shift(o,a,1.25,n);
    for(size_t i=0;i<n;++i)ref[i]=a[i]+1.25;
    CHECK(!bad&&!memcmp(o,ref,n*sizeof(double)),"shift bits");

    /* Overflow must be flagged, wherever it sits (head, middle
     * of a vector block, tail). */
    double big[64],one[64],out[64];
    for(int i=0;i<64;++i){big[i]=1.0;one[i]=1.0;}
    const int spots[]={0,7,8,31,32,63};
    for(size_t s=0;s<sizeof(spots)/sizeof(spots[0]);++s){
        big[spots[s]]=DBL_MAX;
        CHECK(n3g_arr_k_add(out,big,big,64)==1,
              "add overflow at %d",spots[s]);
        CHECK(n3g_arr_k_mul(out,big,big,64)==1,
              "mul overflow at %d",spots[s]);
        CHECK(n3g_arr_k_scale(out,big,2.0,64)==1,
              "scale overflow at %d",spots[s]);
        big[spots[s]]=-DBL_MAX;
        CHECK(n3g_arr_k_sub(out,big,one,64)==0,
              "sub -DBL_MAX-1 rounds finite at %d",spots[s]);
        CHECK(n3g_arr_k_shift(out,big,-DBL_MAX,64)==1,
              "shift overflow at %d",spots[s]);
        big[spots[s]]=1.0;
    }
    /* No false positive from exponent patterns whose OR would
     * be all-ones (the trap of an OR-of-exponents check). */
    double trap[4]={ldexp(1.0,769),ldexp(1.0,-768),
                    ldexp(1.0,500),ldexp(1.0,-500)};
    double zero[4]={0,0,0,0};
    CHECK(n3g_arr_k_add(out,trap,zero,4)==0,
          "exponent-OR trap not flagged");
    CHECK(n3g_arr_k_finite_bad(trap,4)==0,"finite scan trap");
    double withinf[4]={1,INFINITY,2,3};
    double withnan[4]={1,2,NAN,3};
    CHECK(n3g_arr_k_finite_bad(withinf,4)==1,"scan inf");
    CHECK(n3g_arr_k_finite_bad(withnan,4)==1,"scan nan");
    free(a);free(b);free(o);free(ref);
}

static int make_array(int rows,int cols,const double* vals){
    N3GValue list=n3g_list();
    for(int i=0;i<rows*cols;++i)n3g_push(list,n3g_num(vals[i]));
    N3GValue r=n3g_try_arr_create(n3g_num(rows),n3g_num(cols),
                                  list);
    CHECK(stub_ok,"create %dx%d (%s)",rows,cols,
          stub_error?stub_error:"?");
    return (int)r.as.number;
}
static const double* handle_data(int h){
    N3GArr* a=n3g_arr_slot(n3g_num(h));
    return a?a->data:NULL;
}

static void test_transpose_softmax_ops(void){
    const int shapes[][2]={{37,53},{53,37},{1,100},{100,1},
                           {33,31},{32,32},{64,64},{3,3}};
    for(size_t s=0;s<sizeof(shapes)/sizeof(shapes[0]);++s){
        int rows=shapes[s][0],cols=shapes[s][1];
        double* vals=(double*)malloc((size_t)rows*cols*8);
        for(int i=0;i<rows*cols;++i)vals[i]=rnd()*2-1;
        int h=make_array(rows,cols,vals);
        N3GValue r=n3g_try_arr_op("transpose",n3g_num(h),
                                  n3g_nil(),n3g_num(0));
        CHECK(stub_ok,"transpose %dx%d",rows,cols);
        const double* o=handle_data((int)r.as.number);
        int ok=1;
        for(int i=0;i<rows&&ok;++i)
            for(int j=0;j<cols;++j)
                if(o[(size_t)j*rows+i]!=vals[(size_t)i*cols+j])
                    ok=0;
        CHECK(ok,"transpose %dx%d values",rows,cols);
        n3g_try_arr_close(r);
        n3g_try_arr_close(n3g_num(h));
        free(vals);
    }
    /* Softmax: rows sum to 1, matches libm formula to ~ulp,
     * extreme range does not produce nan. */
    double vals[]={1,2,3, 1000,1001,999, -1e308,1e308,0};
    int h=make_array(3,3,vals);
    N3GValue r=n3g_try_arr_op("softmax_rows",n3g_num(h),
                              n3g_nil(),n3g_num(0));
    CHECK(stub_ok,"softmax ok");
    const double* o=handle_data((int)r.as.number);
    for(int row=0;row<3;++row){
        double sum=o[row*3]+o[row*3+1]+o[row*3+2];
        CHECK(fabs(sum-1.0)<=1e-15,"softmax row %d sum %.17g",
              row,sum);
        for(int c=0;c<3;++c)
            CHECK(isfinite(o[row*3+c]),"softmax finite");
    }
    double mx=3,den=exp(1-mx)+exp(2-mx)+exp(3-mx);
    CHECK(fabs(o[0]-exp(1-mx)/den)<=1e-16,"softmax vs libm");
    n3g_try_arr_close(r); n3g_try_arr_close(n3g_num(h));

    /* Overflow through the public op surface is the declared
     * error, inputs untouched. */
    double bigv[]={DBL_MAX,1};
    int hb=make_array(1,2,bigv);
    N3GValue rr=n3g_try_arr_op("add",n3g_num(hb),n3g_num(hb),
                               n3g_num(0));
    (void)rr;
    CHECK(!stub_ok&&stub_error&&
          !strcmp(stub_error,"non_finite_result"),
          "add overflow error (%s)",stub_error?stub_error:"ok");
    const double* in=handle_data(hb);
    CHECK(in&&in[0]==DBL_MAX,"input untouched after overflow");
    n3g_try_arr_close(n3g_num(hb));
}

int main(void){
    test_accuracy();
    test_clone_bits();
    test_elementwise();
    test_transpose_softmax_ops();
    printf(failures?"KERNEL TEST: %d FAILURES\n"
                   :"KERNEL TEST: ALL OK\n",failures);
    return failures?1:0;
}
