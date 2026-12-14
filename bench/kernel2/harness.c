/* bench/kernel2/harness.c - Blocco C: matmul vs tuned BLAS +
 * elementwise executor (pool vs spawn). Direct internal kernels
 * with a minimal runtime stub, like bench/kernel/kernel_test.c.
 * The header under test is selected with -DHDRFILE='"path"'; the
 * "before" binary is built from the pre-Blocco-C header copy.
 *
 * Modes: mm <n> <reps>     packed matmul n^3 (scratch alloc inside)
 *        blas <n> <reps>   OpenBLAS dgemm, output buffer reused
 *                          (declared asymmetry: BLAS allocates
 *                          nothing; nod3 scratch alloc is timed)
 *        cmm <n> <reps>    plain C ikj, generic -O2 build
 *        addop <n> <reps>  add of n elems through the block
 *                          executor, fresh 64B-aligned output
 *                          allocated+freed inside the timed region
 *                          (numpy semantics)
 * Data: A[i]=(i%97)/97, B=A*0.5+0.25 (same as bench/numerico).
 * Prints min/median ms and a full sequential checksum. */
#define _POSIX_C_SOURCE 200809L
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
enum { N3G_NIL, N3G_NUMBER, N3G_STRING, N3G_LIST, N3G_MAP, N3G_BOOL };
typedef struct N3GValue N3GValue;
struct N3GList { size_t len, cap; N3GValue* data; };
struct N3GValue { int kind; union { double number; const char* str;
    struct N3GList* list; int boolean; } as; };
#define N3G_COLD
static N3GValue n3g_num(double d){N3GValue v;v.kind=N3G_NUMBER;v.as.number=d;return v;}
static N3GValue n3g_nil(void){N3GValue v;v.kind=N3G_NIL;v.as.number=0;return v;}
static N3GValue n3g_bool(int b){N3GValue v;v.kind=N3G_BOOL;v.as.boolean=b;return v;}
static N3GValue n3g_str(const char* s){N3GValue v;v.kind=N3G_STRING;v.as.str=s;return v;}
static N3GValue n3g_map(void){N3GValue v;v.kind=N3G_MAP;v.as.number=0;return v;}
static N3GValue n3g_map_cap(int n){(void)n;return n3g_map();}
static void n3g_set(N3GValue m,N3GValue k,N3GValue v){(void)m;(void)k;(void)v;}
static N3GValue n3g_list(void){N3GValue v;v.kind=N3G_LIST;
  v.as.list=(struct N3GList*)calloc(1,sizeof(struct N3GList));return v;}
static N3GValue n3g_list_cap(size_t n){(void)n;return n3g_list();}
static void n3g_push(N3GValue l,N3GValue e){struct N3GList* x=l.as.list;
  if(x->len==x->cap){x->cap=x->cap?x->cap*2:16;
    x->data=(N3GValue*)realloc(x->data,x->cap*sizeof(N3GValue));}
  x->data[x->len++]=e;}
static N3GValue n3g_io_result(int ok,N3GValue v,const char* err){
  (void)ok;(void)err;return v;}
#include HDRFILE
extern void dgemm_(const char*,const char*,const int*,const int*,
  const int*,const double*,const double*,const int*,const double*,
  const int*,const double*,double*,const int*);
static double now_ms(void){struct timespec t;
  clock_gettime(CLOCK_MONOTONIC,&t);
  return t.tv_sec*1e3+t.tv_nsec/1e6;}
static double* alloc64(size_t n){void* p=NULL;
  if(posix_memalign(&p,64,n*sizeof(double)))return NULL;return p;}
static int cmpd(const void* x,const void* y){
  double a=*(const double*)x,b=*(const double*)y;
  return a<b?-1:a>b;}
int main(int argc,char** argv){
  (void)argc;
  const char* mode=argv[1];
  int n=atoi(argv[2]); int reps=atoi(argv[3]);
  size_t N=strcmp(mode,"addop")?(size_t)n*n:(size_t)n;
  double *a=alloc64(N),*b=alloc64(N),*o=alloc64(N);
  if(!a||!b||!o)return 2;
  for(size_t i=0;i<N;++i){a[i]=(double)(i%97)/97.0;b[i]=a[i]*0.5+0.25;}
  double* times=(double*)malloc((size_t)reps*sizeof(double));
  int bad=0;
  for(int r=-1;r<reps;++r){
    double t0=now_ms();
    if(!strcmp(mode,"mm")){
      if(!n3g_arr_matmul_packed(o,a,b,n,n,n,&bad)){
        printf("fallback\n");return 3;}
    }else if(!strcmp(mode,"blas")){
      double one=1,zero=0;
      /* row-major C=A*B via col-major C^T=B^T*A^T */
      dgemm_("N","N",&n,&n,&n,&one,b,&n,a,&n,&zero,o,&n);
    }else if(!strcmp(mode,"cmm")){
      for(int i=0;i<n;++i){
        double* orow=o+(size_t)i*n;
        for(int j=0;j<n;++j)orow[j]=0;
        for(int k=0;k<n;++k){
          double s=a[(size_t)i*n+k];
          const double* brow=b+(size_t)k*n;
          for(int j=0;j<n;++j)orow[j]+=s*brow[j];
        }
      }
    }else if(!strcmp(mode,"addop")){
      double* f=alloc64((size_t)n);
      N3GArrCtx ctx; memset(&ctx,0,sizeof(ctx));
      ctx.job=N3G_ARR_JOB_ADD;ctx.a=a;ctx.b=b;ctx.o=f;
      ctx.n=(size_t)n;ctx.block_elems=N3G_ARR_ELEM_BLOCK;
      size_t nblocks=n3g_arr_block_count((size_t)n,N3G_ARR_ELEM_BLOCK);
      n3g_arr_run(nblocks,(size_t)n>=N3G_ARR_PAR_ELEMS,
                  n3g_arr_block,&ctx);
      bad=0;
      for(size_t i=0;i<nblocks;++i)bad|=ctx.bad[i];
      o[0]=f[0];o[1]=f[n-1];
      if(r==reps-1)memcpy(o,f,(size_t)n*sizeof(double));
      free(f);
    }else return 2;
    double t1=now_ms();
    if(r>=0)times[r]=t1-t0;
  }
  qsort(times,(size_t)reps,sizeof(double),cmpd);
  double cs=0; for(size_t i=0;i<N;++i)cs+=o[i];
  printf("{\"mode\":\"%s\",\"n\":%d,\"min\":%.4f,\"med\":%.4f,"
         "\"bad\":%d,\"cs\":%.17g}\n",
         mode,n,times[0],times[reps/2],bad,cs);
  return 0;
}
