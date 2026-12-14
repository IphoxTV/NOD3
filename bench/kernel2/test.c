/* bench/kernel2/test.c - Blocco C correctness: packed matmul
 * (panel-outer + epilogue finite check) bit-identical to the
 * simple kernel across shapes/threads/SIMD, overflow to inf and
 * inf+-inf=nan flagged, pool executor under concurrent callers
 * and after fork. Build like harness.c with -DHDRFILE; also run
 * under ASan/UBSan and TSan (see REPORT.md). */
#define _POSIX_C_SOURCE 200809L
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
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

static int failures=0;
#define CHECK(cond,...) do{ if(!(cond)){ ++failures; \
  printf("FAIL %s:%d: ",__FILE__,__LINE__); printf(__VA_ARGS__); \
  printf("\n"); } }while(0)
static uint64_t rng=0x123456789abcdefULL;
static double rnd(void){ rng^=rng<<13;rng^=rng>>7;rng^=rng<<17;
  return (double)(rng>>11)/(double)(1ULL<<53)*2.0-1.0; }

static void check_shape(int m,int n,int k){
  double* a=(double*)malloc((size_t)m*k*8);
  double* b=(double*)malloc((size_t)k*n*8);
  double* o1=(double*)malloc((size_t)m*n*8);
  double* o2=(double*)malloc((size_t)m*n*8);
  for(int i=0;i<m*k;++i)a[i]=rnd();
  for(int i=0;i<k*n;++i)b[i]=rnd();
  int bad=-1;
  int ran=n3g_arr_matmul_packed(o1,a,b,m,n,k,&bad);
  /* simple kernel reference (same fma chain) */
  n3g_arr_k_matmul(o2,n,a,k,b,0,m);
  if(ran){
    CHECK(bad==0,"shape %dx%dx%d bad=%d",m,n,k,bad);
    CHECK(memcmp(o1,o2,(size_t)m*n*8)==0,
          "shape %dx%dx%d packed != simple bits",m,n,k);
  }
  free(a);free(b);free(o1);free(o2);
}
static void check_overflow(double av,double bv,int expect_bad,
                           const char* what){
  int m=64,n=64,k=64;
  double* a=(double*)calloc((size_t)m*k,8);
  double* b=(double*)calloc((size_t)k*n,8);
  double* o=(double*)malloc((size_t)m*n*8);
  /* A row0: av at k=0, -av at k=1 (for nan case); B col0: bv,bv */
  a[0]=av; a[1]=-av; b[0]=bv; b[n]=bv;
  int bad=-1;
  int ran=n3g_arr_matmul_packed(o,a,b,m,n,k,&bad);
  if(!ran){free(a);free(b);free(o);return;} /* no SIMD/FMA: simple
    path owns the flag, covered by kernel_test */
  CHECK(bad==expect_bad,"%s: bad=%d expect %d (o00=%g)",
        what,bad,expect_bad,o[0]);
  free(a);free(b);free(o);
}
#if N3G_ARR_PARALLEL
static double conc_a[100000],conc_b[100000];
static void* conc_caller(void* arg){
  double* o=(double*)malloc(sizeof(conc_a));
  for(int rep=0;rep<20;++rep){
    N3GArrCtx ctx; memset(&ctx,0,sizeof(ctx));
    ctx.job=N3G_ARR_JOB_ADD;ctx.a=conc_a;ctx.b=conc_b;ctx.o=o;
    ctx.n=100000;ctx.block_elems=N3G_ARR_ELEM_BLOCK;
    size_t nb=n3g_arr_block_count(100000,N3G_ARR_ELEM_BLOCK);
    n3g_arr_run(nb,1,n3g_arr_block,&ctx);
    for(int i=0;i<100000;i+=9999)
      if(o[i]!=conc_a[i]+conc_b[i]){*(int*)arg=1;break;}
  }
  free(o);return NULL;
}
#endif
int main(void){
  /* shapes: edges around mr/nr/kc/mc/nc, skinny, prime-ish */
  int shapes[][3]={{64,64,64},{37,53,41},{128,256,128},{129,257,129},
    {100,100,100},{256,256,256},{33,1000,33},{1000,33,100},
    {512,512,512},{200,300,150},{64,64,1000},{1000,64,64}};
  for(size_t i=0;i<sizeof(shapes)/sizeof(shapes[0]);++i)
    check_shape(shapes[i][0],shapes[i][1],shapes[i][2]);
  /* overflow: av*bv - av*bv with av=bv=1e200 -> inf-inf = nan */
  check_overflow(1e200,1e200,1,"inf-inf nan");
  /* single huge product -> inf (a[1]=-av but b row1 col0=bv gives
   * -inf too; use av=1e200,bv=1e200 covered; finite case:) */
  check_overflow(1e150,1e150,0,"finite 1e300-1e300=0");
  check_overflow(3.0,7.0,0,"small");
#if N3G_ARR_PARALLEL
  /* concurrent executor callers queue on the pool mutex */
  for(int i=0;i<100000;++i){conc_a[i]=i%97;conc_b[i]=1;}
  int err[4]={0,0,0,0}; pthread_t th[4];
  for(int i=0;i<4;++i)pthread_create(&th[i],NULL,conc_caller,&err[i]);
  for(int i=0;i<4;++i)pthread_join(th[i],NULL);
  CHECK(err[0]+err[1]+err[2]+err[3]==0,"concurrent pool callers");
#ifndef __SANITIZE_THREAD__ /* TSan: no threads after mt fork */
  /* fork after pool exists: child must not hang, pool resets */
  pid_t pid=fork();
  if(pid==0){
    double o[100000];
    N3GArrCtx ctx; memset(&ctx,0,sizeof(ctx));
    ctx.job=N3G_ARR_JOB_ADD;ctx.a=conc_a;ctx.b=conc_b;ctx.o=o;
    ctx.n=100000;ctx.block_elems=N3G_ARR_ELEM_BLOCK;
    size_t nb=n3g_arr_block_count(100000,N3G_ARR_ELEM_BLOCK);
    n3g_arr_run(nb,1,n3g_arr_block,&ctx);
    _exit(o[99999]==conc_a[99999]+conc_b[99999]?0:5);
  }
  int st=0; waitpid(pid,&st,0);
  CHECK(WIFEXITED(st)&&WEXITSTATUS(st)==0,
        "fork child pool run status=%d",st);
#endif
#endif
  printf(failures?"KERNEL2 TEST: %d FAILURES\n":"KERNEL2 TEST: ALL OK\n",
         failures);
  return failures!=0;
}
