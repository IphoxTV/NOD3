/* M14 Blocco C numeric pack: dense f64 arrays (General C11 only).
 * Included ONLY when the program uses a try_arr_* builtin (normally via
 * std/ml.n3); unused, it costs and links nothing. See docs/ml.md.
 *
 * Why a pack and not lists: a NOD3 list element is a boxed N3GValue
 * (16 bytes + GC bookkeeping) and every arithmetic step goes through
 * the dynamic dispatcher, so list-based matmul is Python-class slow.
 * Here the data is one contiguous double buffer owned by the pack,
 * operations are plain C loops over it, and only handles (ints) and
 * small result maps cross into the language. No dependency at all:
 * pure C11 + libm already linked by the runtime, no BLAS, no numpy,
 * nothing loaded at runtime, nothing vendored.
 *
 * Capability: none. This is pure computation on data the program
 * already holds; it opens nothing, reads nothing, talks to nobody,
 * so it needs no capability declaration (unlike native/graphics).
 * The resource bound is explicit instead: at most N3G_ARR_MAX live
 * handles, N3G_ARR_MAX_ELEMS elements per array and
 * N3G_ARR_MAX_TOTAL live elements across all arrays (64 MiB of f64,
 * the same order as the language heap budget). Exceeding any bound
 * is a defined error, never an abort.
 *
 * Semantics: arrays are immutable values. Every operation returns a
 * NEW handle and leaves its inputs untouched; the caller closes
 * handles it no longer needs (generation-tagged, so a stale or
 * forged handle is invalid_handle, never a use-after-free). All
 * inputs and results must be finite: a non-finite element or result
 * is non_finite_result / invalid_data, matching the language rule
 * that inf/nan never appear silently.
 *
 * Leva1 deterministic physical parallelism (docs/leve-parallel.md):
 * large operations run on several OS threads (Linux/pthread; other
 * platforms run the identical block decomposition sequentially) and
 * the hot loops have AVX2 / AVX-512F clones selected at runtime on
 * x86-64 GCC/Clang (no FMA in those clones: mul and add stay
 * separate, so a clone computes bit-identical results to the
 * baseline loop). Matmul is the one declared exception (Fronte F):
 * its accumulation is acc = fma(a[i][k], b[k][j], acc) with k
 * ascending -- one rounding per step instead of two -- on EVERY
 * path: the scalar fallback calls fma() (correctly rounded even
 * where libm implements it in software), the AVX2/AVX-512 clones
 * use hardware FMA (runtime-detected; AVX2 without FMA falls back
 * to the scalar loop), and the packed register-blocked
 * microkernel accumulates in the same k order. So matmul bits do
 * not depend on thread count, scheduling, SIMD level, blocking or
 * packing either; they differ from a naive mul-then-add loop only
 * in the last ulps (single vs double rounding, declared in
 * docs/ml.md with the measured tolerance).
 * Determinism contract: the output bits do NOT depend on the thread
 * count, on scheduling, or on the SIMD level.
 *   - Elementwise / row / matmul work is partitioned into
 *     disjoint output ranges; every output element is computed by
 *     exactly the same expression in exactly the same order as
 *     sequentially (matmul keeps k ascending per output element).
 *   - Reductions (dot, sum, mean, std, norm, rowsum, colsum) use a
 *     FIXED decomposition that is part of the semantics: blocks of
 *     N3G_ARR_REDUCE_BLOCK elements, 8 fixed lanes inside a block
 *     (element i of a block goes to lane i%8; a tail of <8 goes to
 *     lane 0 in order), lanes combined by a fixed tree, block
 *     partials combined in block order. Threads only decide WHO
 *     computes a block, never the arithmetic. This changes the last
 *     ulps versus a naive left-to-right sum for large inputs; it is
 *     the declared reduction order on every machine and thread
 *     count, including sequential fallback.
 *   - min/max are exact under any partitioning (inputs are finite).
 * Threads are spawned per operation and joined before it returns;
 * no thread outlives the call, workers touch only the pack buffers
 * and a stack context (no GC, no language values), and disjoint
 * partitions plus fixed-order combination mean no data race on the
 * data. Below the declared thresholds everything is sequential, so
 * small operations pay no spawn overhead. Tuning knobs (they cannot
 * change results, by the contract above): NOD3_THREADS=n caps the
 * worker count (default: CPU affinity count, at most 8),
 * NOD3_SIMD=off|avx2|avx512 caps the SIMD clone level, and
 * NOD3_MATMUL=simple|packed forces the matmul path (default:
 * packed when the shape amortizes packing, simple otherwise;
 * both paths are bit-identical, the knob exists for A/B evidence
 * and as an escape hatch).
 */
#ifndef NOD3_PACK_ARRAY_H
#define NOD3_PACK_ARRAY_H

#define N3G_ARR_MAX 64
#define N3G_ARR_MAX_ELEMS 4194304u   /* 4M f64 = 32 MiB per array */
#define N3G_ARR_MAX_TOTAL 8388608u   /* 8M f64 = 64 MiB live total */
#define N3G_ARR_MAX_DIM 4194304

/* Leva1 thresholds/blocking (declared in docs/leve-parallel.md).
 * REDUCE_BLOCK is semantic (see above); the rest only decide who
 * computes what and may be retuned without changing any result. */
#define N3G_ARR_REDUCE_BLOCK 16384u  /* elements per reduction block */
#define N3G_ARR_ELEM_BLOCK 65536u    /* elements per elementwise block */
#define N3G_ARR_PAR_ELEMS 65536u     /* parallel from this many elems */
#define N3G_ARR_PAR_EXP_ELEMS 16384u /* sigmoid/tanh/softmax: exp-bound */
#define N3G_ARR_PAR_REDUCE 131072u   /* parallel dot/sum/min/max from */
#define N3G_ARR_PAR_MATMUL_FLOPS 2000000LL
#define N3G_ARR_MAX_BLOCKS 1024u
#define N3G_ARR_MAX_THREADS_DEFAULT 8
#define N3G_ARR_MAX_THREADS_ENV 32

#if defined(__linux__) && !defined(__wasi__)
#define N3G_ARR_PARALLEL 1
#include <pthread.h>
#include <stdatomic.h>
#else
#define N3G_ARR_PARALLEL 0
#endif

#if defined(__x86_64__) && defined(__GNUC__)
#define N3G_ARR_SIMD_CLONES 1
#else
#define N3G_ARR_SIMD_CLONES 0
#endif
#if defined(__GNUC__)
#define N3G_ARR_INLINE static inline __attribute__((always_inline))
#define N3G_ARR_TARGET(x) __attribute__((target(x)))
/* No FMA in any clone, ever: contraction would make bits depend
 * on the CPU. GCC spells it no-fma in the target string; Clang
 * enables FMA under avx2/avx512f targets and contracts by default,
 * so for Clang the FP_CONTRACT pragma below (restored at the end
 * of this header) is what keeps mul and add separate. */
#if defined(__clang__)
#define N3G_ARR_TGT_AVX2 "avx2"
#define N3G_ARR_TGT_AVX512 "avx512f"
#pragma STDC FP_CONTRACT OFF
#else
#define N3G_ARR_TGT_AVX2 "avx2,no-fma"
#define N3G_ARR_TGT_AVX512 "avx512f,no-fma"
#endif
/* Matmul-only FMA targets (Fronte F, see header comment): the
 * accumulation is declared fma() semantics, so these clones may --
 * must -- contract; every other kernel keeps the no-fma targets. */
#define N3G_ARR_TGT_AVX2_FMA "avx2,fma"
#define N3G_ARR_TGT_AVX512_FMA "avx512f,fma"
#if N3G_ARR_SIMD_CLONES
#include <immintrin.h>
#endif
typedef uint64_t n3g_arr_u64_alias __attribute__((may_alias));
#elif defined(_MSC_VER)
#define N3G_ARR_INLINE static __forceinline
#define N3G_ARR_TARGET(x)
#else
#define N3G_ARR_INLINE static inline
#define N3G_ARR_TARGET(x)
#endif

typedef struct {
    int used; unsigned gen;
    int rows, cols;
    double* data; /* rows*cols, row-major */
} N3GArr;
static N3GArr n3g_arr_table[N3G_ARR_MAX];
static size_t n3g_arr_live_elems = 0;

/* Worker count, resolved once on the calling (language) thread
 * before any spawn, then read-only: workers never write the cache.
 * NOD3_THREADS wins when it parses to a positive integer; otherwise
 * the online CPU count, capped at N3G_ARR_MAX_THREADS_DEFAULT. */
static int n3g_arr_threads(void){
    static int cached=0;
    if(cached>0)return cached;
    int want=0;
    const char* env=getenv("NOD3_THREADS");
    if(env&&*env){
        char* end=NULL;
        long v=strtol(env,&end,10);
        if(end!=env&&v>0)
            want=v>N3G_ARR_MAX_THREADS_ENV?N3G_ARR_MAX_THREADS_ENV:(int)v;
    }
    if(want==0){
#if N3G_ARR_PARALLEL
        /* Online CPUs (affinity would need _GNU_SOURCE before the
         * runtime's own includes; the cap below plus NOD3_THREADS
         * cover pinning, and oversubscription cannot change results
         * by the determinism contract). */
        long n=sysconf(_SC_NPROCESSORS_ONLN);
        if(n>0)want=(int)n;
#endif
        if(want<1)want=1;
        if(want>N3G_ARR_MAX_THREADS_DEFAULT)
            want=N3G_ARR_MAX_THREADS_DEFAULT;
    }
    cached=want;
    return cached;
}
/* SIMD level: 0 baseline, 1 AVX2, 2 AVX-512F. Detected once, then
 * read-only (warmed by the executor before spawning). NOD3_SIMD can
 * only cap the detected level, never raise it past the CPU. */
static int n3g_arr_simd_level(void){
    static int cached=-1;
    if(cached>=0)return cached;
    int level=0;
#if N3G_ARR_SIMD_CLONES
    __builtin_cpu_init();
    if(__builtin_cpu_supports("avx512f"))level=2;
    else if(__builtin_cpu_supports("avx2"))level=1;
    const char* env=getenv("NOD3_SIMD");
    if(env&&*env){
        if(!strcmp(env,"off")||!strcmp(env,"base")||!strcmp(env,"0"))
            level=0;
        else if(!strcmp(env,"avx2")&&level>1)level=1;
    }
#endif
    cached=level;
    return cached;
}
/* Hardware FMA present? Matmul clones/microkernel require it; the
 * scalar fma() fallback is bit-identical with or without it. */
static int n3g_arr_fma_ok(void){
    static int cached=-1;
    if(cached>=0)return cached;
    int ok=0;
#if N3G_ARR_SIMD_CLONES
    __builtin_cpu_init();
    ok=__builtin_cpu_supports("fma")?1:0;
#endif
    cached=ok;
    return cached;
}
/* Matmul path knob: 0 auto, 1 simple, 2 packed (see header). */
static int n3g_arr_matmul_mode(void){
    static int cached=-1;
    if(cached>=0)return cached;
    int mode=0;
    const char* env=getenv("NOD3_MATMUL");
    if(env&&*env){
        if(!strcmp(env,"simple"))mode=1;
        else if(!strcmp(env,"packed"))mode=2;
    }
    cached=mode;
    return cached;
}

/* ---- hot kernels: one impl, baseline + AVX2 + AVX-512F clones ----
 * The impl is always_inline into each clone wrapper, so the clone's
 * target attribute governs its code generation. No clone enables
 * FMA: every multiply and add rounds exactly as the baseline loop,
 * which is what makes SIMD level invisible in the output bits. */
#define N3G_ARR_WRAP(ret,name,decl,call) \
    static ret name##_base decl { return name##_impl call; } \
    N3G_ARR_TARGET(N3G_ARR_TGT_AVX2) static ret name##_avx2 decl \
        { return name##_impl call; } \
    N3G_ARR_TARGET(N3G_ARR_TGT_AVX512) static ret name##_avx512 decl \
        { return name##_impl call; } \
    static ret name decl { \
        int lvl=n3g_arr_simd_level(); \
        if(lvl>=2)return name##_avx512 call; \
        if(lvl==1)return name##_avx2 call; \
        return name##_base call; \
    }

N3G_ARR_INLINE void n3g_arr_k_add_impl(double* restrict o,
    const double* restrict a,const double* restrict b,size_t n){
    for(size_t i=0;i<n;++i)o[i]=a[i]+b[i];
}
N3G_ARR_WRAP(void,n3g_arr_k_add,
    (double* restrict o,const double* restrict a,
     const double* restrict b,size_t n),(o,a,b,n))
N3G_ARR_INLINE void n3g_arr_k_sub_impl(double* restrict o,
    const double* restrict a,const double* restrict b,size_t n){
    for(size_t i=0;i<n;++i)o[i]=a[i]-b[i];
}
N3G_ARR_WRAP(void,n3g_arr_k_sub,
    (double* restrict o,const double* restrict a,
     const double* restrict b,size_t n),(o,a,b,n))
N3G_ARR_INLINE void n3g_arr_k_mul_impl(double* restrict o,
    const double* restrict a,const double* restrict b,size_t n){
    for(size_t i=0;i<n;++i)o[i]=a[i]*b[i];
}
N3G_ARR_WRAP(void,n3g_arr_k_mul,
    (double* restrict o,const double* restrict a,
     const double* restrict b,size_t n),(o,a,b,n))
N3G_ARR_INLINE void n3g_arr_k_scale_impl(double* restrict o,
    const double* restrict a,double s,size_t n){
    for(size_t i=0;i<n;++i)o[i]=a[i]*s;
}
N3G_ARR_WRAP(void,n3g_arr_k_scale,
    (double* restrict o,const double* restrict a,double s,size_t n),
    (o,a,s,n))
N3G_ARR_INLINE void n3g_arr_k_shift_impl(double* restrict o,
    const double* restrict a,double s,size_t n){
    for(size_t i=0;i<n;++i)o[i]=a[i]+s;
}
N3G_ARR_WRAP(void,n3g_arr_k_shift,
    (double* restrict o,const double* restrict a,double s,size_t n),
    (o,a,s,n))
N3G_ARR_INLINE void n3g_arr_k_relu_impl(double* restrict o,
    const double* restrict a,size_t n){
    for(size_t i=0;i<n;++i)o[i]=a[i]>0?a[i]:0;
}
N3G_ARR_WRAP(void,n3g_arr_k_relu,
    (double* restrict o,const double* restrict a,size_t n),(o,a,n))
/* Finite scan over a fresh output slice: exponent all-ones means
 * inf/nan. Integer OR-reduction vectorizes at every SIMD level and
 * is exact; this replaces the old scalar isfinite() pass. */
N3G_ARR_INLINE int n3g_arr_k_finite_bad_impl(const double* o,size_t n){
    unsigned bad=0;
#if defined(__GNUC__)
    const n3g_arr_u64_alias* u=(const n3g_arr_u64_alias*)o;
    for(size_t i=0;i<n;++i)
        bad|=(unsigned)(((u[i]>>52)&0x7ffu)==0x7ffu);
#else
    for(size_t i=0;i<n;++i)bad|=(unsigned)!isfinite(o[i]);
#endif
    return (int)bad;
}
N3G_ARR_WRAP(int,n3g_arr_k_finite_bad,(const double* o,size_t n),(o,n))
/* Fixed-order reductions: 8 lanes, tail (<8) into lane 0 in order,
 * fixed combine tree. The lanes are independent accumulators, so a
 * SIMD clone packs them into one register without reassociating a
 * single addition: bits are level-independent. */
#define N3G_ARR_LANE_COMBINE \
    return ((l0+l1)+(l2+l3))+((l4+l5)+(l6+l7))
N3G_ARR_INLINE double n3g_arr_k_sum_impl(const double* restrict a,
                                         size_t n){
    double l0=0,l1=0,l2=0,l3=0,l4=0,l5=0,l6=0,l7=0;
    size_t i=0;
    for(;i+8<=n;i+=8){
        l0+=a[i];l1+=a[i+1];l2+=a[i+2];l3+=a[i+3];
        l4+=a[i+4];l5+=a[i+5];l6+=a[i+6];l7+=a[i+7];
    }
    for(;i<n;++i)l0+=a[i];
    N3G_ARR_LANE_COMBINE;
}
N3G_ARR_WRAP(double,n3g_arr_k_sum,(const double* restrict a,size_t n),
    (a,n))
N3G_ARR_INLINE double n3g_arr_k_dot_impl(const double* restrict a,
    const double* restrict b,size_t n){
    double l0=0,l1=0,l2=0,l3=0,l4=0,l5=0,l6=0,l7=0;
    size_t i=0;
    for(;i+8<=n;i+=8){
        l0+=a[i]*b[i];l1+=a[i+1]*b[i+1];
        l2+=a[i+2]*b[i+2];l3+=a[i+3]*b[i+3];
        l4+=a[i+4]*b[i+4];l5+=a[i+5]*b[i+5];
        l6+=a[i+6]*b[i+6];l7+=a[i+7]*b[i+7];
    }
    for(;i<n;++i)l0+=a[i]*b[i];
    N3G_ARR_LANE_COMBINE;
}
N3G_ARR_WRAP(double,n3g_arr_k_dot,
    (const double* restrict a,const double* restrict b,size_t n),
    (a,b,n))
N3G_ARR_INLINE double n3g_arr_k_sumsq_impl(const double* restrict a,
                                           size_t n){
    double l0=0,l1=0,l2=0,l3=0,l4=0,l5=0,l6=0,l7=0;
    size_t i=0;
    for(;i+8<=n;i+=8){
        l0+=a[i]*a[i];l1+=a[i+1]*a[i+1];
        l2+=a[i+2]*a[i+2];l3+=a[i+3]*a[i+3];
        l4+=a[i+4]*a[i+4];l5+=a[i+5]*a[i+5];
        l6+=a[i+6]*a[i+6];l7+=a[i+7]*a[i+7];
    }
    for(;i<n;++i)l0+=a[i]*a[i];
    N3G_ARR_LANE_COMBINE;
}
N3G_ARR_WRAP(double,n3g_arr_k_sumsq,(const double* restrict a,size_t n),
    (a,n))
N3G_ARR_INLINE double n3g_arr_k_var_impl(const double* restrict a,
                                         size_t n,double mean){
    double l0=0,l1=0,l2=0,l3=0,l4=0,l5=0,l6=0,l7=0;
    size_t i=0;
    for(;i+8<=n;i+=8){
        double d0=a[i]-mean,d1=a[i+1]-mean,d2=a[i+2]-mean,
               d3=a[i+3]-mean,d4=a[i+4]-mean,d5=a[i+5]-mean,
               d6=a[i+6]-mean,d7=a[i+7]-mean;
        l0+=d0*d0;l1+=d1*d1;l2+=d2*d2;l3+=d3*d3;
        l4+=d4*d4;l5+=d5*d5;l6+=d6*d6;l7+=d7*d7;
    }
    for(;i<n;++i){double d=a[i]-mean;l0+=d*d;}
    N3G_ARR_LANE_COMBINE;
}
N3G_ARR_WRAP(double,n3g_arr_k_var,
    (const double* restrict a,size_t n,double mean),(a,n,mean))
/* Matmul rows [i0,i1), simple path: i,k,j order with a 4-row tile
 * sharing each b row. Declared accumulation (Fronte F): per output
 * element acc starts at +0 and steps acc=fma(a[i][k],b[k][j],acc)
 * for k ascending -- exactly what the packed microkernel and the
 * scalar fallback compute, so path/tiling/threads/SIMD cannot
 * change a single bit. The FMA clones vectorize fma() into
 * vfmadd; the baseline clone calls libm fma() (correctly rounded,
 * slower) and is used only without hardware FMA or with
 * NOD3_SIMD=off. */
N3G_ARR_INLINE void n3g_arr_k_matmul_impl(double* restrict o,int ocols,
    const double* restrict a,int acols,const double* restrict b,
    int i0,int i1){
    int i=i0;
    for(;i+4<=i1;i+=4){
        double* restrict o0=o+(size_t)i*ocols;
        double* restrict o1=o0+ocols;
        double* restrict o2=o1+ocols;
        double* restrict o3=o2+ocols;
        for(int j=0;j<ocols;++j)o0[j]=0;
        for(int j=0;j<ocols;++j)o1[j]=0;
        for(int j=0;j<ocols;++j)o2[j]=0;
        for(int j=0;j<ocols;++j)o3[j]=0;
        const double* restrict a0=a+(size_t)i*acols;
        const double* restrict a1=a0+acols;
        const double* restrict a2=a1+acols;
        const double* restrict a3=a2+acols;
        for(int k=0;k<acols;++k){
            double s0=a0[k],s1=a1[k],s2=a2[k],s3=a3[k];
            const double* restrict brow=b+(size_t)k*ocols;
            for(int j=0;j<ocols;++j){
                double bv=brow[j];
                o0[j]=fma(s0,bv,o0[j]);o1[j]=fma(s1,bv,o1[j]);
                o2[j]=fma(s2,bv,o2[j]);o3[j]=fma(s3,bv,o3[j]);
            }
        }
    }
    for(;i<i1;++i){
        double* restrict orow=o+(size_t)i*ocols;
        for(int j=0;j<ocols;++j)orow[j]=0;
        const double* restrict arow=a+(size_t)i*acols;
        for(int k=0;k<acols;++k){
            double s=arow[k];
            const double* restrict brow=b+(size_t)k*ocols;
            for(int j=0;j<ocols;++j)orow[j]=fma(s,brow[j],orow[j]);
        }
    }
}
#if N3G_ARR_SIMD_CLONES
static void n3g_arr_k_matmul_base(double* restrict o,int ocols,
    const double* restrict a,int acols,const double* restrict b,
    int i0,int i1){n3g_arr_k_matmul_impl(o,ocols,a,acols,b,i0,i1);}
N3G_ARR_TARGET(N3G_ARR_TGT_AVX2_FMA)
static void n3g_arr_k_matmul_avx2(double* restrict o,int ocols,
    const double* restrict a,int acols,const double* restrict b,
    int i0,int i1){n3g_arr_k_matmul_impl(o,ocols,a,acols,b,i0,i1);}
N3G_ARR_TARGET(N3G_ARR_TGT_AVX512_FMA)
static void n3g_arr_k_matmul_avx512(double* restrict o,int ocols,
    const double* restrict a,int acols,const double* restrict b,
    int i0,int i1){n3g_arr_k_matmul_impl(o,ocols,a,acols,b,i0,i1);}
static void n3g_arr_k_matmul(double* restrict o,int ocols,
    const double* restrict a,int acols,const double* restrict b,
    int i0,int i1){
    int lvl=n3g_arr_simd_level();
    if(lvl>=1&&n3g_arr_fma_ok()){
        if(lvl>=2)n3g_arr_k_matmul_avx512(o,ocols,a,acols,b,i0,i1);
        else n3g_arr_k_matmul_avx2(o,ocols,a,acols,b,i0,i1);
    }else n3g_arr_k_matmul_base(o,ocols,a,acols,b,i0,i1);
}
#else
static void n3g_arr_k_matmul(double* restrict o,int ocols,
    const double* restrict a,int acols,const double* restrict b,
    int i0,int i1){n3g_arr_k_matmul_impl(o,ocols,a,acols,b,i0,i1);}
#endif
/* One colsum block: partial[c] accumulates rows [r0,r1) in row
 * order; blocks are combined in fixed block order by the caller. */
N3G_ARR_INLINE void n3g_arr_k_colsum_impl(double* restrict partial,
    const double* restrict a,int cols,int r0,int r1){
    for(int c=0;c<cols;++c)partial[c]=0;
    for(int r=r0;r<r1;++r){
        const double* restrict row=a+(size_t)r*cols;
        for(int c=0;c<cols;++c)partial[c]+=row[c];
    }
}
N3G_ARR_WRAP(void,n3g_arr_k_colsum,
    (double* restrict partial,const double* restrict a,int cols,
     int r0,int r1),(partial,a,cols,r0,r1))

/* ---- block executor ----
 * A job is nblocks independent blocks; block b writes only its own
 * output range / partial slot / bad flag. Sequential and parallel
 * execution run the identical blocks; in parallel an atomic counter
 * hands blocks to whichever worker is free (scheduling decides who,
 * never what or in which arithmetic order). If a pthread_create
 * fails, the remaining workers plus the caller drain the queue:
 * degraded speed, identical result, never an error. */
typedef void (*N3GArrWork)(void* ctx,size_t block);
#if N3G_ARR_PARALLEL
typedef struct {
    N3GArrWork work; void* ctx; size_t nblocks;
    _Atomic size_t next;
} N3GArrJob;
static void* n3g_arr_worker(void* arg){
    N3GArrJob* job=(N3GArrJob*)arg;
    for(;;){
        size_t block=atomic_fetch_add_explicit(&job->next,1,
                                               memory_order_relaxed);
        if(block>=job->nblocks)break;
        job->work(job->ctx,block);
    }
    return NULL;
}
#endif
static void n3g_arr_run(size_t nblocks,int parallel,
                        N3GArrWork work,void* ctx){
    if(nblocks==0)return;
    /* Warm the read-only caches on this thread before any spawn. */
    int threads=n3g_arr_threads();
    (void)n3g_arr_simd_level();
#if N3G_ARR_PARALLEL
    if(parallel&&threads>1&&nblocks>1){
        N3GArrJob job;
        job.work=work;job.ctx=ctx;job.nblocks=nblocks;
        atomic_init(&job.next,0);
        size_t want=(size_t)(threads-1);
        if(want>nblocks-1)want=nblocks-1;
        pthread_t tids[N3G_ARR_MAX_THREADS_ENV];
        size_t spawned=0;
        for(size_t t=0;t<want;++t){
            if(pthread_create(&tids[spawned],NULL,n3g_arr_worker,
                              &job)!=0)
                break; /* caller + spawned workers drain the rest */
            ++spawned;
        }
        (void)n3g_arr_worker(&job);
        for(size_t t=0;t<spawned;++t)pthread_join(tids[t],NULL);
        return;
    }
#else
    (void)parallel;(void)threads;
#endif
    for(size_t block=0;block<nblocks;++block)work(ctx,block);
}
static size_t n3g_arr_block_count(size_t n,size_t block_elems){
    return (n+block_elems-1)/block_elems;
}
/* Rows per block targeting ~ELEM_BLOCK elements, at most
 * MAX_BLOCKS blocks; non-semantic (row ops are per-row exact). */
static int n3g_arr_rows_per_block(int rows,int cols){
    size_t per=(size_t)cols>0?N3G_ARR_ELEM_BLOCK/(size_t)cols:1;
    if(per<1)per=1;
    size_t min_per=((size_t)rows+N3G_ARR_MAX_BLOCKS-1)/
                   N3G_ARR_MAX_BLOCKS;
    if(per<min_per)per=min_per;
    if(per>(size_t)rows)per=(size_t)rows;
    return (int)per;
}


/* ---- packed matmul (Fronte F): register-blocked microkernel ----
 * The simple kernel above is load/store-bound: the C tile lives in
 * memory and every k step reloads/restores it, and B is re-streamed
 * from DRAM/L3 for every 4-row tile. This path is the classic
 * answer, written our way and bounded:
 *   - A and B are packed ONCE into panels (A: MC x KC blocks,
 *     B: KC x NC blocks), interleaved by microkernel tile
 *     (MR rows / NR cols) so the inner loop streams both operands
 *     sequentially and prefetcher-friendly; edge tiles and the
 *     last k panel are zero-padded (fma(0,0,acc)==acc exactly, so
 *     padding cannot change a bit, and stores are masked/clipped
 *     to the real shape).
 *   - The microkernel keeps an MR x NR accumulator tile in
 *     registers across the WHOLE k range (panels in sequence), so
 *     C is written once; per k step it does MR broadcasts + 2 B
 *     vector loads + MR*NR/veclen FMAs and nothing else.
 *   - MC x KC A panel targets L2, KC x NC B panel streams from
 *     L3; MC/NC shrink when needed so the tile grid feeds the
 *     workers (partitioning cannot change bits: disjoint output
 *     tiles, k ascending inside every element).
 *   - Scratch is transient malloc, capped at
 *     N3G_ARR_MM_SCRATCH_MAX_ELEMS; above the cap, on allocation
 *     failure, on shapes that do not amortize packing, or without
 *     hardware FMA, the caller falls back to the simple kernel --
 *     bit-identical, just slower. No error is ever introduced.
 * Phases (pack, then compute) are separate executor runs, i.e.
 * joined between phases: pack blocks write disjoint panels,
 * compute blocks read panels and write disjoint C tiles. */
#define N3G_ARR_MM_SCRATCH_MAX_ELEMS 8388608u /* 64 MiB transient */
#define N3G_ARR_MM_MIN_DIM 32
#define N3G_ARR_MM_MIN_MAC 4000000LL
/* Blocking defaults, measured on the local EPYC (bench/sistema_ml);
 * compile-time overridable for tuning on other machines. */
#ifndef N3G_ARR_MM_KC
#define N3G_ARR_MM_KC 128
#endif
#ifndef N3G_ARR_MM_TM
#define N3G_ARR_MM_TM 16   /* mc = mr*TM (~128 rows) */
#endif
#ifndef N3G_ARR_MM_TN512
#define N3G_ARR_MM_TN512 16 /* nc = 16*16 = 256 cols */
#endif
#ifndef N3G_ARR_MM_TN256
#define N3G_ARR_MM_TN256 32 /* nc = 8*32 = 256 cols */
#endif
#if N3G_ARR_SIMD_CLONES
typedef struct {
    const double* a; const double* b; double* o;
    double* pa; double* pb;      /* packed panels */
    int m,n,k;                   /* C is m x n, inner dim k */
    int mc,nc,kc;                /* blocking */
    int mr,nr;                   /* microkernel tile */
    int nic,njc,npc;             /* panel counts */
    unsigned char bad[N3G_ARR_MAX_BLOCKS];
} N3GArrMmCtx;

/* Pack one A panel (ic,pc): layout [row-tile][k][mr]. */
static void n3g_arr_mm_pack_a(N3GArrMmCtx* c,int ic,int pc){
    int i0=ic*c->mc, k0=pc*c->kc;
    double* dst=c->pa+((size_t)ic*c->npc+pc)*(size_t)c->mc*c->kc;
    for(int t=0;t<c->mc/c->mr;++t){
        double* tile=dst+(size_t)t*c->kc*c->mr;
        for(int kk=0;kk<c->kc;++kk){
            int k=k0+kk;
            double* row=tile+(size_t)kk*c->mr;
            for(int r=0;r<c->mr;++r){
                int i=i0+t*c->mr+r;
                row[r]=(i<c->m&&k<c->k)?c->a[(size_t)i*c->k+k]:0;
            }
        }
    }
}
/* Pack one B panel (jc,pc): layout [col-tile][k][nr]. */
static void n3g_arr_mm_pack_b(N3GArrMmCtx* c,int jc,int pc){
    int j0=jc*c->nc, k0=pc*c->kc;
    double* dst=c->pb+((size_t)jc*c->npc+pc)*(size_t)c->kc*c->nc;
    for(int t=0;t<c->nc/c->nr;++t){
        double* tile=dst+(size_t)t*c->kc*c->nr;
        for(int kk=0;kk<c->kc;++kk){
            int k=k0+kk;
            double* row=tile+(size_t)kk*c->nr;
            if(k<c->k){
                const double* src=c->b+(size_t)k*c->n+j0+t*c->nr;
                int valid=c->n-(j0+t*c->nr);
                if(valid>c->nr)valid=c->nr;
                int j=0;
                for(;j<valid;++j)row[j]=src[j];
                for(;j<c->nr;++j)row[j]=0;
            }else{
                for(int j=0;j<c->nr;++j)row[j]=0;
            }
        }
    }
}
static void n3g_arr_mm_pack_block(void* arg,size_t block){
    N3GArrMmCtx* c=(N3GArrMmCtx*)arg;
    size_t a_panels=(size_t)c->nic*c->npc;
    if(block<a_panels){
        n3g_arr_mm_pack_a(c,(int)(block/c->npc),(int)(block%c->npc));
    }else{
        size_t bb=block-a_panels;
        n3g_arr_mm_pack_b(c,(int)(bb/c->npc),(int)(bb%c->npc));
    }
}

/* AVX-512 microkernel: MR=8 rows x NR=16 cols, 16 zmm
 * accumulators held in named variables (an acc[8][2] array is
 * NOT promoted to registers by GCC -O2 here -- verified in asm:
 * it spilled the tile to the stack and reloaded it every k). */
N3G_ARR_TARGET(N3G_ARR_TGT_AVX512_FMA)
static void n3g_arr_mm_kernel512(const double* ap,const double* bp,
    int npc,int kc,size_t a_stride,size_t b_stride,
    double* o,int ldc,int mr_valid,int nr_valid){
    __m512d c00=_mm512_setzero_pd(),c01=_mm512_setzero_pd();
    __m512d c10=_mm512_setzero_pd(),c11=_mm512_setzero_pd();
    __m512d c20=_mm512_setzero_pd(),c21=_mm512_setzero_pd();
    __m512d c30=_mm512_setzero_pd(),c31=_mm512_setzero_pd();
    __m512d c40=_mm512_setzero_pd(),c41=_mm512_setzero_pd();
    __m512d c50=_mm512_setzero_pd(),c51=_mm512_setzero_pd();
    __m512d c60=_mm512_setzero_pd(),c61=_mm512_setzero_pd();
    __m512d c70=_mm512_setzero_pd(),c71=_mm512_setzero_pd();
    for(int p=0;p<npc;++p){
        const double* a=ap+(size_t)p*a_stride;
        const double* b=bp+(size_t)p*b_stride;
        for(int kk=0;kk<kc;++kk){
            __m512d b0=_mm512_loadu_pd(b);
            __m512d b1=_mm512_loadu_pd(b+8);
            __m512d av;
            b+=16;
            av=_mm512_set1_pd(a[0]);
            c00=_mm512_fmadd_pd(av,b0,c00);
            c01=_mm512_fmadd_pd(av,b1,c01);
            av=_mm512_set1_pd(a[1]);
            c10=_mm512_fmadd_pd(av,b0,c10);
            c11=_mm512_fmadd_pd(av,b1,c11);
            av=_mm512_set1_pd(a[2]);
            c20=_mm512_fmadd_pd(av,b0,c20);
            c21=_mm512_fmadd_pd(av,b1,c21);
            av=_mm512_set1_pd(a[3]);
            c30=_mm512_fmadd_pd(av,b0,c30);
            c31=_mm512_fmadd_pd(av,b1,c31);
            av=_mm512_set1_pd(a[4]);
            c40=_mm512_fmadd_pd(av,b0,c40);
            c41=_mm512_fmadd_pd(av,b1,c41);
            av=_mm512_set1_pd(a[5]);
            c50=_mm512_fmadd_pd(av,b0,c50);
            c51=_mm512_fmadd_pd(av,b1,c51);
            av=_mm512_set1_pd(a[6]);
            c60=_mm512_fmadd_pd(av,b0,c60);
            c61=_mm512_fmadd_pd(av,b1,c61);
            av=_mm512_set1_pd(a[7]);
            c70=_mm512_fmadd_pd(av,b0,c70);
            c71=_mm512_fmadd_pd(av,b1,c71);
            a+=8;
        }
    }
    __m512d acc[8][2]={{c00,c01},{c10,c11},{c20,c21},{c30,c31},
                       {c40,c41},{c50,c51},{c60,c61},{c70,c71}};
    for(int r=0;r<mr_valid;++r){
        double* orow=o+(size_t)r*ldc;
        if(nr_valid>=16){
            _mm512_storeu_pd(orow,acc[r][0]);
            _mm512_storeu_pd(orow+8,acc[r][1]);
        }else if(nr_valid>8){
            _mm512_storeu_pd(orow,acc[r][0]);
            _mm512_mask_storeu_pd(orow+8,
                (__mmask8)((1u<<(nr_valid-8))-1u),acc[r][1]);
        }else{
            _mm512_mask_storeu_pd(orow,
                (__mmask8)((1u<<nr_valid)-1u),acc[r][0]);
        }
    }
}
/* AVX2 microkernel: MR=6 rows x NR=8 cols, 12 ymm accumulators,
 * named variables for the same reason as above. */
N3G_ARR_TARGET(N3G_ARR_TGT_AVX2_FMA)
static void n3g_arr_mm_kernel256(const double* ap,const double* bp,
    int npc,int kc,size_t a_stride,size_t b_stride,
    double* o,int ldc,int mr_valid,int nr_valid){
    __m256d c00=_mm256_setzero_pd(),c01=_mm256_setzero_pd();
    __m256d c10=_mm256_setzero_pd(),c11=_mm256_setzero_pd();
    __m256d c20=_mm256_setzero_pd(),c21=_mm256_setzero_pd();
    __m256d c30=_mm256_setzero_pd(),c31=_mm256_setzero_pd();
    __m256d c40=_mm256_setzero_pd(),c41=_mm256_setzero_pd();
    __m256d c50=_mm256_setzero_pd(),c51=_mm256_setzero_pd();
    for(int p=0;p<npc;++p){
        const double* a=ap+(size_t)p*a_stride;
        const double* b=bp+(size_t)p*b_stride;
        for(int kk=0;kk<kc;++kk){
            __m256d b0=_mm256_loadu_pd(b);
            __m256d b1=_mm256_loadu_pd(b+4);
            __m256d av;
            b+=8;
            av=_mm256_set1_pd(a[0]);
            c00=_mm256_fmadd_pd(av,b0,c00);
            c01=_mm256_fmadd_pd(av,b1,c01);
            av=_mm256_set1_pd(a[1]);
            c10=_mm256_fmadd_pd(av,b0,c10);
            c11=_mm256_fmadd_pd(av,b1,c11);
            av=_mm256_set1_pd(a[2]);
            c20=_mm256_fmadd_pd(av,b0,c20);
            c21=_mm256_fmadd_pd(av,b1,c21);
            av=_mm256_set1_pd(a[3]);
            c30=_mm256_fmadd_pd(av,b0,c30);
            c31=_mm256_fmadd_pd(av,b1,c31);
            av=_mm256_set1_pd(a[4]);
            c40=_mm256_fmadd_pd(av,b0,c40);
            c41=_mm256_fmadd_pd(av,b1,c41);
            av=_mm256_set1_pd(a[5]);
            c50=_mm256_fmadd_pd(av,b0,c50);
            c51=_mm256_fmadd_pd(av,b1,c51);
            a+=6;
        }
    }
    __m256d acc[6][2]={{c00,c01},{c10,c11},{c20,c21},
                       {c30,c31},{c40,c41},{c50,c51}};
    for(int r=0;r<mr_valid;++r){
        double* orow=o+(size_t)r*ldc;
        if(nr_valid>=8){
            _mm256_storeu_pd(orow,acc[r][0]);
            _mm256_storeu_pd(orow+4,acc[r][1]);
        }else{
            double tmp[8];
            _mm256_storeu_pd(tmp,acc[r][0]);
            _mm256_storeu_pd(tmp+4,acc[r][1]);
            for(int j=0;j<nr_valid;++j)orow[j]=tmp[j];
        }
    }
}
static void n3g_arr_mm_compute_block(void* arg,size_t block){
    N3GArrMmCtx* c=(N3GArrMmCtx*)arg;
    int ic=(int)(block/c->njc), jc=(int)(block%c->njc);
    int i0=ic*c->mc, j0=jc*c->nc;
    int i_valid=c->m-i0; if(i_valid>c->mc)i_valid=c->mc;
    int j_valid=c->n-j0; if(j_valid>c->nc)j_valid=c->nc;
    int lvl=n3g_arr_simd_level();
    for(int t=0;t<c->mc/c->mr;++t){
        int mr_valid=i_valid-t*c->mr;
        if(mr_valid<=0)break;
        if(mr_valid>c->mr)mr_valid=c->mr;
        const double* ap=c->pa+(size_t)ic*c->npc*c->mc*c->kc
                           +(size_t)t*c->kc*c->mr;
        for(int u=0;u<c->nc/c->nr;++u){
            int nr_valid=j_valid-u*c->nr;
            if(nr_valid<=0)break;
            if(nr_valid>c->nr)nr_valid=c->nr;
            const double* bp=c->pb+(size_t)jc*c->npc*c->kc*c->nc
                               +(size_t)u*c->kc*c->nr;
            double* o=c->o+(size_t)(i0+t*c->mr)*c->n+j0+u*c->nr;
            if(lvl>=2)
                n3g_arr_mm_kernel512(ap,bp,c->npc,c->kc,
                    (size_t)c->mc*c->kc,(size_t)c->kc*c->nc,
                    o,c->n,mr_valid,nr_valid);
            else
                n3g_arr_mm_kernel256(ap,bp,c->npc,c->kc,
                    (size_t)c->mc*c->kc,(size_t)c->kc*c->nc,
                    o,c->n,mr_valid,nr_valid);
        }
    }
    /* Fused finite scan over exactly this tile. */
    for(int i=0;i<i_valid;++i)
        if(n3g_arr_k_finite_bad(c->o+(size_t)(i0+i)*c->n+j0,
                                (size_t)j_valid)){
            c->bad[block]=1;break;
        }
}
/* Try the packed path. Returns 1 if it ran (o filled, *bad set if
 * any non-finite result), 0 to fall back to the simple kernel. */
static int n3g_arr_matmul_packed(double* o,const double* a,
                                 const double* b,int m,int n,int k,
                                 int* bad){
    int mode=n3g_arr_matmul_mode();
    if(mode==1)return 0;
    int lvl=n3g_arr_simd_level();
    if(lvl<1||!n3g_arr_fma_ok())return 0;
    long long mac=(long long)m*n*k;
    if(mode==0){
        if(m<N3G_ARR_MM_MIN_DIM||n<N3G_ARR_MM_MIN_DIM||
           k<N3G_ARR_MM_MIN_DIM)return 0;
        if(mac<N3G_ARR_MM_MIN_MAC)return 0;
        /* Packing copies m*k + k*n elements; require enough reuse
         * that the copy is amortized (skinny shapes stay simple). */
        if(mac<12LL*((long long)m*k+(long long)k*n))return 0;
    }
    N3GArrMmCtx c;
    memset(&c,0,sizeof(c));
    c.a=a;c.b=b;c.o=o;c.m=m;c.n=n;c.k=k;
    c.mr=lvl>=2?8:6;
    c.nr=lvl>=2?16:8;
    c.kc=k<N3G_ARR_MM_KC?k:N3G_ARR_MM_KC;
    /* Blocking in whole microkernel tiles (mc=mr*tm, nc=nr*tn):
     * shrink so the tile grid feeds the workers, grow back if the
     * grid would exceed the block table. Results cannot depend on
     * any of this (disjoint tiles, k ascending per element). */
    int tm=N3G_ARR_MM_TM,tn=lvl>=2?N3G_ARR_MM_TN512:N3G_ARR_MM_TN256;
    int threads=n3g_arr_threads();
    for(;;){
        c.mc=c.mr*tm;c.nc=c.nr*tn;
        c.nic=(m+c.mc-1)/c.mc;
        c.njc=(n+c.nc-1)/c.nc;
        long long blocks=(long long)c.nic*c.njc;
        if(blocks<N3G_ARR_MAX_BLOCKS&&
           (blocks>=2LL*threads||(tm<=2&&tn<=2)))
            break;
        if(blocks>=(long long)N3G_ARR_MAX_BLOCKS){
            if(tm<=tn)tm*=2;else tn*=2;
        }else if(tm>2&&(tn<=2||tm>=tn)){
            tm/=2;if(tm<2)tm=2;
        }else{
            tn/=2;if(tn<2)tn=2;
        }
    }
    c.npc=(k+c.kc-1)/c.kc;
    size_t a_elems=(size_t)c.nic*c.npc*c.mc*c.kc;
    size_t b_elems=(size_t)c.njc*c.npc*c.kc*c.nc;
    size_t pack_blocks=(size_t)(c.nic+c.njc)*c.npc;
    if(a_elems+b_elems>N3G_ARR_MM_SCRATCH_MAX_ELEMS)return 0;
    if(pack_blocks>N3G_ARR_MAX_BLOCKS)return 0;
    c.pa=(double*)malloc(a_elems*sizeof(double));
    c.pb=(double*)malloc(b_elems*sizeof(double));
    if(!c.pa||!c.pb){free(c.pa);free(c.pb);return 0;}
    int parallel=mac>=N3G_ARR_PAR_MATMUL_FLOPS;
    n3g_arr_run(pack_blocks,parallel,n3g_arr_mm_pack_block,&c);
    size_t blocks=(size_t)c.nic*c.njc;
    n3g_arr_run(blocks,parallel,n3g_arr_mm_compute_block,&c);
    *bad=0;
    for(size_t i=0;i<blocks;++i)if(c.bad[i])*bad=1;
    free(c.pa);free(c.pb);
    return 1;
}
#else
static int n3g_arr_matmul_packed(double* o,const double* a,
                                 const double* b,int m,int n,int k,
                                 int* bad){
    (void)o;(void)a;(void)b;(void)m;(void)n;(void)k;(void)bad;
    return 0;
}
#endif

static int n3g_arr_int(N3GValue v,int lo,int hi,int* out){
    if(v.kind!=N3G_NUMBER)return 0;
    double d=v.as.number;
    if(floor(d)!=d||d<lo||d>hi)return 0;
    *out=(int)d;return 1;
}
static N3GArr* n3g_arr_slot(N3GValue v){
    int handle;
    if(!n3g_arr_int(v,1,100000000,&handle))return NULL;
    int slot=(handle-1)%N3G_ARR_MAX;
    unsigned gen=(unsigned)((handle-1)/N3G_ARR_MAX);
    N3GArr* a=&n3g_arr_table[slot];
    if(!a->used||a->gen!=gen)return NULL;
    return a;
}
/* Allocate a fresh array; returns handle (>0) or 0 with *error set. */
static int n3g_arr_new(int rows,int cols,const char** error){
    if(rows<1||cols<1||rows>N3G_ARR_MAX_DIM||cols>N3G_ARR_MAX_DIM){
        *error="invalid_shape";return 0;}
    size_t n=(size_t)rows*(size_t)cols;
    if(n>N3G_ARR_MAX_ELEMS){*error="array_too_large";return 0;}
    if(n3g_arr_live_elems+n>N3G_ARR_MAX_TOTAL){
        *error="array_memory_budget";return 0;}
    int slot=-1;
    for(int i=0;i<N3G_ARR_MAX;++i)
        if(!n3g_arr_table[i].used){slot=i;break;}
    if(slot<0){*error="too_many_arrays";return 0;}
    double* data=(double*)malloc(n*sizeof(double));
    if(!data){*error="out_of_memory";return 0;}
    N3GArr* a=&n3g_arr_table[slot];
    a->used=1;a->rows=rows;a->cols=cols;a->data=data;
    n3g_arr_live_elems+=n;
    return (int)(a->gen*(unsigned)N3G_ARR_MAX+(unsigned)slot+1u);
}
static void n3g_arr_release(N3GArr* a){
    n3g_arr_live_elems-=(size_t)a->rows*(size_t)a->cols;
    free(a->data);a->data=NULL;a->used=0;a->gen++;
}
/* Validate a freshly computed buffer: finite everywhere, else the
 * array is released and the caller reports non_finite_result. Used
 * by the sequential groupby path; block ops fuse the same check
 * into their blocks (n3g_arr_k_finite_bad per output slice). */
static int n3g_arr_finish(N3GArr* a){
    size_t n=(size_t)a->rows*(size_t)a->cols;
    if(n3g_arr_k_finite_bad(a->data,n)){n3g_arr_release(a);return 0;}
    return 1;
}
static N3GValue n3g_arr_result_handle(int handle){
    return n3g_io_result(1,n3g_num((double)handle),NULL);
}

/* Shared block-job context. One struct for every block op keeps the
 * executor trivial; each op fills the fields it needs. bad[] is
 * per-block (disjoint bytes, no false sharing concern at this
 * granularity) and partials[] per-block reduction slots. */
enum {
    N3G_ARR_JOB_ADD,N3G_ARR_JOB_SUB,N3G_ARR_JOB_MUL,
    N3G_ARR_JOB_SCALE,N3G_ARR_JOB_SHIFT,N3G_ARR_JOB_RELU,
    N3G_ARR_JOB_SIGMOID,N3G_ARR_JOB_TANH,
    N3G_ARR_JOB_ADD_ROW,N3G_ARR_JOB_MATMUL,N3G_ARR_JOB_TRANSPOSE,
    N3G_ARR_JOB_HSTACK,N3G_ARR_JOB_COLSUM,N3G_ARR_JOB_ROWSUM,
    N3G_ARR_JOB_SOFTMAX,N3G_ARR_JOB_ZSCORE,N3G_ARR_JOB_NORMALIZE,
    N3G_ARR_JOB_REDUCE,N3G_ARR_JOB_MINMAX,N3G_ARR_JOB_CREATE,
    N3G_ARR_JOB_JOIN_LOOKUP
};
typedef struct {
    int job;
    const double* a; const double* b; double* o;
    int arows,acols,bcols,orows,ocols;
    double scalar;      /* scale/shift value, var mean */
    size_t n;           /* element count for elem/reduce jobs */
    size_t block_elems; /* elem/reduce block size */
    int rows_per_block; /* row jobs (colsum: semantic, see caller) */
    int check_finite;   /* scan each output slice after computing */
    double* partials;   /* reduce: 1/block; minmax: 2/block;
                           colsum: ocols/block */
    unsigned char bad[N3G_ARR_MAX_BLOCKS];
    /* create */
    int create_mode; double fill;
    long long seq_mul,seq_add,seq_mod;
    const N3GValue* list_data;
    /* join_lookup (hash built sequentially, read-only in blocks) */
    const double* hkeys; const double* hvals;
    const unsigned char* hused; size_t hcap;
} N3GArrCtx;

static void n3g_arr_block(void* arg,size_t block){
    N3GArrCtx* ctx=(N3GArrCtx*)arg;
    size_t lo=block*ctx->block_elems;
    size_t hi=lo+ctx->block_elems;
    if(hi>ctx->n)hi=ctx->n;
    int r0=(int)(block*(size_t)ctx->rows_per_block);
    int r1=r0+ctx->rows_per_block;
    if(r1>ctx->arows)r1=ctx->arows;
    switch(ctx->job){
    case N3G_ARR_JOB_ADD:
        n3g_arr_k_add(ctx->o+lo,ctx->a+lo,ctx->b+lo,hi-lo);break;
    case N3G_ARR_JOB_SUB:
        n3g_arr_k_sub(ctx->o+lo,ctx->a+lo,ctx->b+lo,hi-lo);break;
    case N3G_ARR_JOB_MUL:
        n3g_arr_k_mul(ctx->o+lo,ctx->a+lo,ctx->b+lo,hi-lo);break;
    case N3G_ARR_JOB_SCALE:
        n3g_arr_k_scale(ctx->o+lo,ctx->a+lo,ctx->scalar,hi-lo);break;
    case N3G_ARR_JOB_SHIFT:
        n3g_arr_k_shift(ctx->o+lo,ctx->a+lo,ctx->scalar,hi-lo);break;
    case N3G_ARR_JOB_RELU:
        n3g_arr_k_relu(ctx->o+lo,ctx->a+lo,hi-lo);break;
    case N3G_ARR_JOB_SIGMOID:
        for(size_t i=lo;i<hi;++i){
            double x=ctx->a[i];
            ctx->o[i]=x>=0?1.0/(1.0+exp(-x)):exp(x)/(1.0+exp(x));
        }
        break;
    case N3G_ARR_JOB_TANH:
        for(size_t i=lo;i<hi;++i)ctx->o[i]=tanh(ctx->a[i]);
        break;
    case N3G_ARR_JOB_ADD_ROW:
        for(int r=r0;r<r1;++r)
            n3g_arr_k_add(ctx->o+(size_t)r*ctx->acols,
                          ctx->a+(size_t)r*ctx->acols,ctx->b,
                          (size_t)ctx->acols);
        break;
    case N3G_ARR_JOB_MATMUL:
        n3g_arr_k_matmul(ctx->o,ctx->ocols,ctx->a,ctx->acols,ctx->b,
                         r0,r1);
        break;
    case N3G_ARR_JOB_TRANSPOSE: {
        /* 32x32 tiles keep both the read row segment and the
         * strided write column segment cache-resident; a copy is
         * bit-exact under any tiling. */
        for(int r=r0;r<r1;r+=32){
            int rend=r+32<r1?r+32:r1;
            for(int c=0;c<ctx->acols;c+=32){
                int cend=c+32<ctx->acols?c+32:ctx->acols;
                for(int rr=r;rr<rend;++rr)
                    for(int cc=c;cc<cend;++cc)
                        ctx->o[(size_t)cc*ctx->arows+rr]=
                            ctx->a[(size_t)rr*ctx->acols+cc];
            }
        }
        break;
    }
    case N3G_ARR_JOB_HSTACK:
        for(int r=r0;r<r1;++r){
            memcpy(ctx->o+(size_t)r*ctx->ocols,
                   ctx->a+(size_t)r*ctx->acols,
                   (size_t)ctx->acols*sizeof(double));
            memcpy(ctx->o+(size_t)r*ctx->ocols+ctx->acols,
                   ctx->b+(size_t)r*ctx->bcols,
                   (size_t)ctx->bcols*sizeof(double));
        }
        break;
    case N3G_ARR_JOB_COLSUM:
        n3g_arr_k_colsum(ctx->partials+block*(size_t)ctx->ocols,
                         ctx->a,ctx->acols,r0,r1);
        break;
    case N3G_ARR_JOB_ROWSUM:
        for(int r=r0;r<r1;++r)
            ctx->o[r]=n3g_arr_k_sum(ctx->a+(size_t)r*ctx->acols,
                                    (size_t)ctx->acols);
        break;
    case N3G_ARR_JOB_SOFTMAX:
        for(int r=r0;r<r1;++r){
            const double* row=ctx->a+(size_t)r*ctx->acols;
            double* orow=ctx->o+(size_t)r*ctx->acols;
            double mx=row[0];
            for(int c=1;c<ctx->acols;++c)if(row[c]>mx)mx=row[c];
            double sum=0;
            for(int c=0;c<ctx->acols;++c){
                orow[c]=exp(row[c]-mx);sum+=orow[c];}
            for(int c=0;c<ctx->acols;++c)orow[c]/=sum;
        }
        break;
    case N3G_ARR_JOB_NORMALIZE:
        for(int r=r0;r<r1;++r){
            const double* row=ctx->a+(size_t)r*ctx->acols;
            double* orow=ctx->o+(size_t)r*ctx->acols;
            double norm=0;
            for(int c=0;c<ctx->acols;++c)norm+=row[c]*row[c];
            norm=sqrt(norm);
            for(int c=0;c<ctx->acols;++c)
                orow[c]=norm>0?row[c]/norm:0;
        }
        break;
    case N3G_ARR_JOB_ZSCORE: {
        /* Blocks are column ranges (rows_per_block counts columns
         * here); each column keeps its sequential mean/var order. */
        int c1=r0+ctx->rows_per_block;
        if(c1>ctx->acols)c1=ctx->acols;
        for(int c=r0;c<c1;++c){
            double mean=0;
            for(int r=0;r<ctx->arows;++r)
                mean+=ctx->a[(size_t)r*ctx->acols+c];
            mean/=ctx->arows;
            double var=0;
            for(int r=0;r<ctx->arows;++r){
                double d=ctx->a[(size_t)r*ctx->acols+c]-mean;
                var+=d*d;
            }
            double sd=sqrt(var/ctx->arows);
            for(int r=0;r<ctx->arows;++r)
                ctx->o[(size_t)r*ctx->acols+c]=
                    sd>0?(ctx->a[(size_t)r*ctx->acols+c]-mean)/sd:0;
        }
        break;
    }
    case N3G_ARR_JOB_REDUCE:
        /* scalar selects the reduction: 0 sum, 1 dot (b set),
         * 2 sumsq, 3 var around ctx->scalar is wrong channel, so
         * var passes its mean in ctx->fill. */
        if(ctx->b)
            ctx->partials[block]=
                n3g_arr_k_dot(ctx->a+lo,ctx->b+lo,hi-lo);
        else if(ctx->create_mode==2)
            ctx->partials[block]=n3g_arr_k_sumsq(ctx->a+lo,hi-lo);
        else if(ctx->create_mode==3)
            ctx->partials[block]=
                n3g_arr_k_var(ctx->a+lo,hi-lo,ctx->fill);
        else
            ctx->partials[block]=n3g_arr_k_sum(ctx->a+lo,hi-lo);
        break;
    case N3G_ARR_JOB_MINMAX: {
        double mn=ctx->a[lo],mx=ctx->a[lo];
        for(size_t i=lo+1;i<hi;++i){
            if(ctx->a[i]<mn)mn=ctx->a[i];
            if(ctx->a[i]>mx)mx=ctx->a[i];
        }
        ctx->partials[block*2]=mn;
        ctx->partials[block*2+1]=mx;
        break;
    }
    case N3G_ARR_JOB_CREATE:
        if(ctx->create_mode==0){
            for(size_t i=lo;i<hi;++i)
                ctx->o[i]=ctx->list_data[i].as.number;
        }else if(ctx->create_mode==1){
            for(size_t i=lo;i<hi;++i)ctx->o[i]=ctx->fill;
        }else if(ctx->create_mode==2){
            /* Same values as (i%97)/97.0, table computed once per
             * block from the identical division. */
            double pat[97];
            for(int k=0;k<97;++k)pat[k]=(double)k/97.0;
            for(size_t i=lo;i<hi;++i)ctx->o[i]=pat[i%97u];
        }else{
            for(size_t i=lo;i<hi;++i)
                ctx->o[i]=(double)(((long long)i*ctx->seq_mul+
                                     ctx->seq_add)%ctx->seq_mod);
        }
        break;
    case N3G_ARR_JOB_JOIN_LOOKUP:
        for(int r=r0;r<r1;++r){
            double key=ctx->a[r];
            if(floor(key)!=key||key>9007199254740991.0||
               key<-9007199254740991.0){
                ctx->bad[block]=1;return;
            }
            long long ik=(long long)key;
            size_t h=(size_t)((unsigned long long)ik*
                              11400714819323198485ull)>>(64-24);
            h&=(ctx->hcap-1);
            while(ctx->hused[h]&&ctx->hkeys[h]!=key)
                h=(h+1)&(ctx->hcap-1);
            if(!ctx->hused[h]){ctx->bad[block]=1;return;}
            ctx->o[r]=ctx->hvals[h];
        }
        break;
    default:
        break;
    }
    if(ctx->check_finite){
        /* Scan exactly the slice this block wrote. */
        const double* slice=NULL; size_t count=0;
        if(ctx->job==N3G_ARR_JOB_MATMUL||
           ctx->job==N3G_ARR_JOB_ADD_ROW||
           ctx->job==N3G_ARR_JOB_SOFTMAX||
           ctx->job==N3G_ARR_JOB_NORMALIZE){
            slice=ctx->o+(size_t)r0*ctx->ocols;
            count=(size_t)(r1-r0)*(size_t)ctx->ocols;
        }else if(ctx->job==N3G_ARR_JOB_ROWSUM){
            slice=ctx->o+r0;count=(size_t)(r1-r0);
        }else if(ctx->job==N3G_ARR_JOB_ZSCORE){
            slice=NULL; /* bounded op: caller never sets the flag */
        }else{
            slice=ctx->o+lo;count=hi-lo;
        }
        if(slice&&n3g_arr_k_finite_bad(slice,count))
            ctx->bad[block]=1;
    }
}
static int n3g_arr_any_bad(const N3GArrCtx* ctx,size_t nblocks){
    for(size_t i=0;i<nblocks;++i)if(ctx->bad[i])return 1;
    return 0;
}
/* Fixed-order reduction over the whole array: REDUCE_BLOCK blocks,
 * partials combined in block order. Identical bits for any thread
 * count and on the sequential fallback, by construction. mode:
 * 0 sum, 1 dot (b non-NULL), 2 sumsq, 3 var around mean. */
static double n3g_arr_reduce(const double* a,const double* b,size_t n,
                             int mode,double mean){
    size_t nblocks=n3g_arr_block_count(n,N3G_ARR_REDUCE_BLOCK);
    double partials[N3G_ARR_MAX_ELEMS/N3G_ARR_REDUCE_BLOCK];
    N3GArrCtx ctx;
    memset(&ctx,0,sizeof(ctx));
    ctx.job=N3G_ARR_JOB_REDUCE;ctx.a=a;ctx.b=b;ctx.n=n;
    ctx.block_elems=N3G_ARR_REDUCE_BLOCK;ctx.partials=partials;
    ctx.create_mode=mode;ctx.fill=mean;
    n3g_arr_run(nblocks,n>=N3G_ARR_PAR_REDUCE,n3g_arr_block,&ctx);
    double total=0;
    for(size_t i=0;i<nblocks;++i)total+=partials[i];
    return total;
}

/* try_arr_create(rows, cols, data)
 * data: flat list of rows*cols finite numbers (row-major), OR a
 * single finite number used as fill, OR the string "pattern"
 * (deterministic ((index % 97) / 97), for benchmarks/tests), OR
 * "seq:<mul>:<add>:<mod>" (SUPERARE blocco 6, columnar data):
 * element i = (i*mul+add) % mod in exact int64, mul/add/mod are
 * non-negative decimal ints, 1<=mod<=1e9, mul,add<=1e9; the same
 * formula in numpy/SQL reproduces the identical column, OR a list
 * of rows strings with cols=1 (SUPERARE2 blocco 6 dictionary
 * encoding): result value is {codes: Nx1 handle of dense codes
 * 0..G-1 in first-appearance order, dict: list code -> label},
 * one C hash pass; mixed/non-string elements are invalid_data.
 * Fill/pattern/seq/list-copy run as disjoint element blocks
 * (parallel above N3G_ARR_PAR_ELEMS, bit-identical either way);
 * dictionary encoding stays sequential: first-appearance order is
 * its semantics. */
N3G_COLD N3GValue n3g_try_arr_create(N3GValue rows_v,N3GValue cols_v,
                                      N3GValue data_v){
    int rows,cols;
    if(!n3g_arr_int(rows_v,1,N3G_ARR_MAX_DIM,&rows)||
       !n3g_arr_int(cols_v,1,N3G_ARR_MAX_DIM,&cols))
        return n3g_io_result(0,n3g_nil(),"invalid_shape");
    size_t n=(size_t)rows*(size_t)cols;
    int mode; /* 0 list, 1 fill, 2 pattern, 3 seq, 4 dict */
    double fill=0;
    long long seq_mul=0,seq_add=0,seq_mod=0;
    if(data_v.kind==N3G_LIST){
        if(data_v.as.list->len!=n)
            return n3g_io_result(0,n3g_nil(),"invalid_data");
        if(n>0&&data_v.as.list->data[0].kind==N3G_STRING){
            if(cols!=1)
                return n3g_io_result(0,n3g_nil(),"invalid_data");
            for(size_t i=0;i<n;++i)
                if(data_v.as.list->data[i].kind!=N3G_STRING)
                    return n3g_io_result(0,n3g_nil(),"invalid_data");
            mode=4;
        }else{
            for(size_t i=0;i<n;++i){
                N3GValue e=data_v.as.list->data[i];
                if(e.kind!=N3G_NUMBER||!isfinite(e.as.number))
                    return n3g_io_result(0,n3g_nil(),"invalid_data");
            }
            mode=0;
        }
    }else if(data_v.kind==N3G_NUMBER){
        if(!isfinite(data_v.as.number))
            return n3g_io_result(0,n3g_nil(),"invalid_data");
        fill=data_v.as.number;mode=1;
    }else if(data_v.kind==N3G_STRING&&!strcmp(data_v.as.str,"pattern")){
        mode=2;
    }else if(data_v.kind==N3G_STRING&&
             !strncmp(data_v.as.str,"seq:",4)){
        const char* q=data_v.as.str+4; long long vals[3];
        for(int k=0;k<3;++k){
            if(*q<'0'||*q>'9')
                return n3g_io_result(0,n3g_nil(),"invalid_data");
            long long v=0;
            while(*q>='0'&&*q<='9'){
                v=v*10+(*q-'0');
                if(v>1000000000LL)
                    return n3g_io_result(0,n3g_nil(),"invalid_data");
                ++q;
            }
            vals[k]=v;
            if(k<2){
                if(*q!=':')
                    return n3g_io_result(0,n3g_nil(),"invalid_data");
                ++q;
            }
        }
        if(*q||vals[2]<1)
            return n3g_io_result(0,n3g_nil(),"invalid_data");
        seq_mul=vals[0];seq_add=vals[1];seq_mod=vals[2];mode=3;
    }else return n3g_io_result(0,n3g_nil(),"invalid_data");
    const char* error=NULL;
    int handle=n3g_arr_new(rows,cols,&error);
    if(!handle)return n3g_io_result(0,n3g_nil(),error);
    N3GArr* a=n3g_arr_slot(n3g_num((double)handle));
    if(mode==4){ /* dictionary encoding, first-appearance */
        size_t cap=16;
        while(cap<n*2u)cap*=2u;
        const char** hkeys=(const char**)calloc(cap,sizeof(char*));
        int* hcodes=(int*)malloc(cap*sizeof(int));
        if(!hkeys||!hcodes){
            free(hkeys);free(hcodes);n3g_arr_release(a);
            return n3g_io_result(0,n3g_nil(),"out_of_memory");
        }
        N3GValue dict=n3g_list();
        int next_code=0;
        for(size_t i=0;i<n;++i){
            const char* label=data_v.as.list->data[i].as.str;
            unsigned long long h=1469598103934665603ull;
            for(const unsigned char* q=(const unsigned char*)label;
                *q;++q){h^=*q;h*=1099511628211ull;}
            size_t at=(size_t)(h&(cap-1));
            while(hkeys[at]&&strcmp(hkeys[at],label))
                at=(at+1)&(cap-1);
            if(!hkeys[at]){
                hkeys[at]=label;hcodes[at]=next_code++;
                n3g_push(dict,n3g_str(label));
            }
            a->data[i]=(double)hcodes[at];
        }
        free(hkeys);free(hcodes);
        N3GValue value=n3g_map();
        n3g_set(value,n3g_str("codes"),n3g_num((double)handle));
        n3g_set(value,n3g_str("dict"),dict);
        return n3g_io_result(1,value,NULL);
    }
    N3GArrCtx ctx;
    memset(&ctx,0,sizeof(ctx));
    ctx.job=N3G_ARR_JOB_CREATE;ctx.o=a->data;ctx.n=n;
    ctx.block_elems=N3G_ARR_ELEM_BLOCK;ctx.create_mode=mode;
    ctx.fill=fill;ctx.seq_mul=seq_mul;ctx.seq_add=seq_add;
    ctx.seq_mod=seq_mod;
    if(mode==0)ctx.list_data=data_v.as.list->data;
    n3g_arr_run(n3g_arr_block_count(n,N3G_ARR_ELEM_BLOCK),
                n>=N3G_ARR_PAR_ELEMS,n3g_arr_block,&ctx);
    return n3g_arr_result_handle(handle);
}

/* try_arr_op(op, a, b, scalar) -> result value = new handle.
 * Binary (b = handle): add sub mul (elementwise, same shape),
 *   dot (vectors, same length, result 1x1),
 *   matmul (a.cols == b.rows), add_row (b is 1 x a.cols, broadcast),
 *   hstack (same rows, columns concatenated),
 *   join_groupby (SUPERARE blocco 6 columnar query kernel):
 *     a = N x 2 [key, value], b = G x 1 dimension/rate table,
 *     scalar = filter threshold on value; one pass: rows with
 *     value >= scalar join b[key] and aggregate per key.
 *     Result G x 3 [key, count, sum(value * b[key])]. Keys must be
 *     integers in [0,G): invalid_data otherwise (checked whole
 *     before any output is produced is impossible in one pass, so
 *     on error the fresh output is released, inputs untouched).
 *   groupby_agg (SUPERARE2 blocco 6): same inputs/filter/join as
 *     join_groupby, result G x 6 [key, count, sum, avg, min, max]
 *     over the joined value value*b[key] in one pass. Empty group:
 *     count/sum/avg/min/max = 0 (declared; pandas gives NaN there).
 *   join_lookup (SUPERARE2 blocco 6): a = N x 1 sparse integer keys
 *     (any sign/magnitude <= 2^53), b = M x 2 [key, value] dimension
 *     in any order; builds an open-addressing hash index over b and
 *     returns N x 1 joined values in a's order. Duplicate dimension
 *     key or a key missing from b: invalid_data, output released,
 *     inputs untouched (inner join with total coverage, declared).
 * Unary (b ignored, pass nil): transpose, scale (scalar), shift
 *   (scalar), relu, sigmoid, tanh, softmax_rows, zscore (per column,
 *   population std, constant column -> 0), normalize_rows (L2,
 *   zero row stays zero), colsum (1 x cols), rowsum (rows x 1).
 * Leva1 execution: every op above except join_groupby/groupby_agg
 * (per-group accumulation order is their semantics; sequential,
 * declared) runs as disjoint blocks, parallel above the declared
 * thresholds, bit-identical at any thread count. Bounded-output
 * ops (relu/sigmoid/tanh/softmax/zscore/normalize_rows) and pure
 * copies of finite inputs (transpose/hstack/join_lookup) cannot
 * produce inf/nan, so no finite scan; the rest fuse the scan into
 * each block over exactly the slice it wrote. */
N3G_COLD N3GValue n3g_try_arr_op(const char* op,N3GValue a_v,
                                  N3GValue b_v,N3GValue scalar_v){
    N3GArr* a=n3g_arr_slot(a_v);
    if(!a)return n3g_io_result(0,n3g_nil(),"invalid_handle");
    int binary=!strcmp(op,"add")||!strcmp(op,"sub")||
               !strcmp(op,"mul")||!strcmp(op,"matmul")||
               !strcmp(op,"add_row")||!strcmp(op,"dot")||
               !strcmp(op,"hstack")||!strcmp(op,"join_groupby")||
               !strcmp(op,"groupby_agg")||!strcmp(op,"join_lookup");
    int unary=!strcmp(op,"transpose")||!strcmp(op,"scale")||
              !strcmp(op,"shift")||!strcmp(op,"relu")||
              !strcmp(op,"sigmoid")||!strcmp(op,"tanh")||
              !strcmp(op,"softmax_rows")||!strcmp(op,"zscore")||
              !strcmp(op,"normalize_rows")||!strcmp(op,"colsum")||
              !strcmp(op,"rowsum");
    if(!binary&&!unary)return n3g_io_result(0,n3g_nil(),"invalid_op");
    N3GArr* b=NULL;
    if(binary){
        b=n3g_arr_slot(b_v);
        if(!b)return n3g_io_result(0,n3g_nil(),"invalid_handle");
    }
    double scalar=0;
    if(!strcmp(op,"scale")||!strcmp(op,"shift")||
       !strcmp(op,"join_groupby")||!strcmp(op,"groupby_agg")){
        if(scalar_v.kind!=N3G_NUMBER||!isfinite(scalar_v.as.number))
            return n3g_io_result(0,n3g_nil(),"invalid_scalar");
        scalar=scalar_v.as.number;
    }
    int orows,ocols;
    if(!strcmp(op,"dot")){
        size_t na=(size_t)a->rows*(size_t)a->cols;
        size_t nb=(size_t)b->rows*(size_t)b->cols;
        int a_vec=a->rows==1||a->cols==1;
        int b_vec=b->rows==1||b->cols==1;
        if(!a_vec||!b_vec||na!=nb)
            return n3g_io_result(0,n3g_nil(),"dimension_mismatch");
        orows=1;ocols=1;
    }else if(!strcmp(op,"matmul")){
        if(a->cols!=b->rows)
            return n3g_io_result(0,n3g_nil(),"dimension_mismatch");
        orows=a->rows;ocols=b->cols;
    }else if(binary&&strcmp(op,"add_row")&&strcmp(op,"hstack")&&strcmp(op,"join_groupby")&&strcmp(op,"groupby_agg")&&strcmp(op,"join_lookup")){
        if(a->rows!=b->rows||a->cols!=b->cols)
            return n3g_io_result(0,n3g_nil(),"dimension_mismatch");
        orows=a->rows;ocols=a->cols;
    }else if(!strcmp(op,"add_row")){
        if(b->rows!=1||b->cols!=a->cols)
            return n3g_io_result(0,n3g_nil(),"dimension_mismatch");
        orows=a->rows;ocols=a->cols;
    }else if(!strcmp(op,"hstack")){
        if(a->rows!=b->rows)
            return n3g_io_result(0,n3g_nil(),"dimension_mismatch");
        orows=a->rows;ocols=a->cols+b->cols;
    }else if(!strcmp(op,"join_groupby")||!strcmp(op,"groupby_agg")){
        if(a->cols!=2||b->cols!=1)
            return n3g_io_result(0,n3g_nil(),"dimension_mismatch");
        orows=b->rows;ocols=!strcmp(op,"groupby_agg")?6:3;
    }else if(!strcmp(op,"join_lookup")){
        if(a->cols!=1||b->cols!=2)
            return n3g_io_result(0,n3g_nil(),"dimension_mismatch");
        orows=a->rows;ocols=1;
    }else if(!strcmp(op,"transpose")){orows=a->cols;ocols=a->rows;}
    else if(!strcmp(op,"colsum")){orows=1;ocols=a->cols;}
    else if(!strcmp(op,"rowsum")){orows=a->rows;ocols=1;}
    else{orows=a->rows;ocols=a->cols;}
    const char* error=NULL;
    int handle=n3g_arr_new(orows,ocols,&error);
    if(!handle)return n3g_io_result(0,n3g_nil(),error);
    N3GArr* o=n3g_arr_slot(n3g_num((double)handle));
    size_t n=(size_t)a->rows*(size_t)a->cols;

    if(!strcmp(op,"join_groupby")){
        for(int g=0;g<orows;++g){
            o->data[(size_t)g*3]=(double)g;
            o->data[(size_t)g*3+1]=0;
            o->data[(size_t)g*3+2]=0;
        }
        for(int r=0;r<a->rows;++r){
            double key=a->data[(size_t)r*2];
            double value=a->data[(size_t)r*2+1];
            if(floor(key)!=key||key<0||key>=(double)b->rows){
                n3g_arr_release(o);
                return n3g_io_result(0,n3g_nil(),"invalid_data");
            }
            if(value>=scalar){
                size_t g=(size_t)key;
                o->data[g*3+1]+=1.0;
                o->data[g*3+2]+=value*b->data[g];
            }
        }
        if(!n3g_arr_finish(o))
            return n3g_io_result(0,n3g_nil(),"non_finite_result");
        return n3g_arr_result_handle(handle);
    }
    if(!strcmp(op,"groupby_agg")){
        for(int g=0;g<orows;++g){
            double* row=o->data+(size_t)g*6;
            row[0]=(double)g;row[1]=0;row[2]=0;row[3]=0;row[4]=0;row[5]=0;
        }
        for(int r=0;r<a->rows;++r){
            double key=a->data[(size_t)r*2];
            double value=a->data[(size_t)r*2+1];
            if(floor(key)!=key||key<0||key>=(double)b->rows){
                n3g_arr_release(o);
                return n3g_io_result(0,n3g_nil(),"invalid_data");
            }
            if(value>=scalar){
                size_t g=(size_t)key;
                double joined=value*b->data[g];
                double* row=o->data+g*6;
                if(row[1]==0||joined<row[4])row[4]=joined;
                if(row[1]==0||joined>row[5])row[5]=joined;
                row[1]+=1.0;row[2]+=joined;
            }
        }
        for(int g=0;g<orows;++g){
            double* row=o->data+(size_t)g*6;
            row[3]=row[1]>0?row[2]/row[1]:0;
        }
        if(!n3g_arr_finish(o))
            return n3g_io_result(0,n3g_nil(),"non_finite_result");
        return n3g_arr_result_handle(handle);
    }
    if(!strcmp(op,"join_lookup")){
        size_t cap=16;
        while(cap<(size_t)b->rows*2u)cap*=2u;
        double* hkeys=(double*)malloc(cap*sizeof(double));
        double* hvals=(double*)malloc(cap*sizeof(double));
        unsigned char* hused=(unsigned char*)calloc(cap,1);
        if(!hkeys||!hvals||!hused){
            free(hkeys);free(hvals);free(hused);
            n3g_arr_release(o);
            return n3g_io_result(0,n3g_nil(),"out_of_memory");
        }
        int bad=0;
        for(int r=0;r<b->rows&&!bad;++r){
            double key=b->data[(size_t)r*2];
            if(floor(key)!=key||key>9007199254740991.0||
               key<-9007199254740991.0){bad=1;break;}
            long long ik=(long long)key;
            size_t h=(size_t)((unsigned long long)ik*11400714819323198485ull)
                     >> (64-24);
            h&=(cap-1);
            while(hused[h]){
                if(hkeys[h]==key){bad=1;break;}
                h=(h+1)&(cap-1);
            }
            if(bad)break;
            hused[h]=1;hkeys[h]=key;hvals[h]=b->data[(size_t)r*2+1];
        }
        if(!bad){
            /* Hash is read-only from here: lookup rows are disjoint
             * blocks, parallel above the element threshold. */
            N3GArrCtx ctx;
            memset(&ctx,0,sizeof(ctx));
            ctx.job=N3G_ARR_JOB_JOIN_LOOKUP;
            ctx.a=a->data;ctx.o=o->data;ctx.arows=a->rows;
            ctx.rows_per_block=
                n3g_arr_rows_per_block(a->rows,1);
            ctx.hkeys=hkeys;ctx.hvals=hvals;ctx.hused=hused;
            ctx.hcap=cap;
            size_t nblocks=n3g_arr_block_count(
                (size_t)a->rows,(size_t)ctx.rows_per_block);
            n3g_arr_run(nblocks,(size_t)a->rows>=N3G_ARR_PAR_ELEMS,
                        n3g_arr_block,&ctx);
            bad=n3g_arr_any_bad(&ctx,nblocks);
        }
        free(hkeys);free(hvals);free(hused);
        if(bad){
            n3g_arr_release(o);
            return n3g_io_result(0,n3g_nil(),"invalid_data");
        }
        return n3g_arr_result_handle(handle);
    }
    if(!strcmp(op,"dot")){
        o->data[0]=n3g_arr_reduce(a->data,b->data,n,1,0);
        if(!isfinite(o->data[0])){
            n3g_arr_release(o);
            return n3g_io_result(0,n3g_nil(),"non_finite_result");
        }
        return n3g_arr_result_handle(handle);
    }
    if(!strcmp(op,"colsum")){
        /* Semantic blocking: rows_per_block is a pure function of
         * the shape (REDUCE_BLOCK elements per block, doubled only
         * to cap partials at 1M doubles), partials combined in
         * block order. Same bits at any thread count. */
        int rpb=(int)(N3G_ARR_REDUCE_BLOCK/(size_t)a->cols);
        if(rpb<1)rpb=1;
        size_t nblocks=n3g_arr_block_count((size_t)a->rows,(size_t)rpb);
        while(nblocks*(size_t)ocols>1048576u&&rpb<a->rows){
            rpb*=2;
            nblocks=n3g_arr_block_count((size_t)a->rows,(size_t)rpb);
        }
        double* partials=(double*)malloc(
            nblocks*(size_t)ocols*sizeof(double));
        if(!partials){
            n3g_arr_release(o);
            return n3g_io_result(0,n3g_nil(),"out_of_memory");
        }
        N3GArrCtx ctx;
        memset(&ctx,0,sizeof(ctx));
        ctx.job=N3G_ARR_JOB_COLSUM;ctx.a=a->data;ctx.o=o->data;
        ctx.arows=a->rows;ctx.acols=a->cols;ctx.ocols=ocols;
        ctx.rows_per_block=rpb;ctx.partials=partials;
        n3g_arr_run(nblocks,n>=N3G_ARR_PAR_ELEMS,n3g_arr_block,&ctx);
        for(int c=0;c<ocols;++c)o->data[c]=0;
        for(size_t blk=0;blk<nblocks;++blk){
            double* restrict od=o->data;
            const double* restrict pd=partials+blk*(size_t)ocols;
            for(int c=0;c<ocols;++c)od[c]+=pd[c];
        }
        free(partials);
        if(n3g_arr_k_finite_bad(o->data,(size_t)ocols)){
            n3g_arr_release(o);
            return n3g_io_result(0,n3g_nil(),"non_finite_result");
        }
        return n3g_arr_result_handle(handle);
    }

    if(!strcmp(op,"matmul")){
        /* Packed register-blocked path when the shape amortizes
         * it; bit-identical to the simple block job below, which
         * remains the fallback (see n3g_arr_matmul_packed). */
        int bad=0;
        if(n3g_arr_matmul_packed(o->data,a->data,b->data,
                                 a->rows,b->cols,a->cols,&bad)){
            if(bad){
                n3g_arr_release(o);
                return n3g_io_result(0,n3g_nil(),
                                     "non_finite_result");
            }
            return n3g_arr_result_handle(handle);
        }
    }

    /* Remaining ops are one block job each. */
    N3GArrCtx ctx;
    memset(&ctx,0,sizeof(ctx));
    ctx.a=a->data;ctx.b=b?b->data:NULL;ctx.o=o->data;
    ctx.arows=a->rows;ctx.acols=a->cols;
    ctx.bcols=b?b->cols:0;ctx.orows=orows;ctx.ocols=ocols;
    ctx.scalar=scalar;ctx.n=n;ctx.block_elems=N3G_ARR_ELEM_BLOCK;
    int parallel=0;
    size_t nblocks;
    if(!strcmp(op,"add")||!strcmp(op,"sub")||!strcmp(op,"mul")||
       !strcmp(op,"scale")||!strcmp(op,"shift")||
       !strcmp(op,"relu")||!strcmp(op,"sigmoid")||
       !strcmp(op,"tanh")){
        ctx.job=!strcmp(op,"add")?N3G_ARR_JOB_ADD:
                !strcmp(op,"sub")?N3G_ARR_JOB_SUB:
                !strcmp(op,"mul")?N3G_ARR_JOB_MUL:
                !strcmp(op,"scale")?N3G_ARR_JOB_SCALE:
                !strcmp(op,"shift")?N3G_ARR_JOB_SHIFT:
                !strcmp(op,"relu")?N3G_ARR_JOB_RELU:
                !strcmp(op,"sigmoid")?N3G_ARR_JOB_SIGMOID:
                                       N3G_ARR_JOB_TANH;
        ctx.check_finite=strcmp(op,"relu")&&strcmp(op,"sigmoid")&&
                         strcmp(op,"tanh");
        parallel=n>=((!strcmp(op,"sigmoid")||!strcmp(op,"tanh"))?
                     N3G_ARR_PAR_EXP_ELEMS:N3G_ARR_PAR_ELEMS);
        nblocks=n3g_arr_block_count(n,N3G_ARR_ELEM_BLOCK);
    }else if(!strcmp(op,"matmul")){
        ctx.job=N3G_ARR_JOB_MATMUL;ctx.check_finite=1;
        long long flops=(long long)orows*(long long)ocols*
                        (long long)a->cols;
        /* ~256K flops per block, at most MAX_BLOCKS blocks, and
         * enough blocks to feed the workers; non-semantic. */
        long long per_row=(long long)ocols*(long long)a->cols;
        long long rpb=262144LL/(per_row>0?per_row:1);
        if(rpb<1)rpb=1;
        long long min_rpb=(orows+N3G_ARR_MAX_BLOCKS-1)/
                          N3G_ARR_MAX_BLOCKS;
        if(rpb<min_rpb)rpb=min_rpb;
        int threads=n3g_arr_threads();
        long long feed=(orows+threads*4-1)/(threads*4);
        if(feed>=1&&rpb>feed)rpb=feed;
        if(rpb>orows)rpb=orows;
        ctx.rows_per_block=(int)rpb;
        parallel=flops>=N3G_ARR_PAR_MATMUL_FLOPS;
        nblocks=n3g_arr_block_count((size_t)orows,(size_t)rpb);
    }else if(!strcmp(op,"zscore")){
        ctx.job=N3G_ARR_JOB_ZSCORE;
        size_t per=N3G_ARR_ELEM_BLOCK/(size_t)a->rows;
        if(per<1)per=1;
        size_t min_per=((size_t)a->cols+N3G_ARR_MAX_BLOCKS-1)/
                       N3G_ARR_MAX_BLOCKS;
        if(per<min_per)per=min_per;
        if(per>(size_t)a->cols)per=(size_t)a->cols;
        ctx.rows_per_block=(int)per; /* columns per block */
        parallel=n>=N3G_ARR_PAR_ELEMS&&a->cols>1;
        nblocks=n3g_arr_block_count((size_t)a->cols,per);
    }else{
        /* Row jobs: add_row, transpose, hstack, rowsum,
         * softmax_rows, normalize_rows. */
        ctx.job=!strcmp(op,"add_row")?N3G_ARR_JOB_ADD_ROW:
                !strcmp(op,"transpose")?N3G_ARR_JOB_TRANSPOSE:
                !strcmp(op,"hstack")?N3G_ARR_JOB_HSTACK:
                !strcmp(op,"rowsum")?N3G_ARR_JOB_ROWSUM:
                !strcmp(op,"softmax_rows")?N3G_ARR_JOB_SOFTMAX:
                                           N3G_ARR_JOB_NORMALIZE;
        ctx.check_finite=!strcmp(op,"add_row")||
                         !strcmp(op,"rowsum");
        ctx.rows_per_block=n3g_arr_rows_per_block(a->rows,a->cols);
        size_t work=(size_t)orows*(size_t)ocols;
        parallel=work>=((!strcmp(op,"softmax_rows")||
                          !strcmp(op,"normalize_rows"))?
                         N3G_ARR_PAR_EXP_ELEMS:N3G_ARR_PAR_ELEMS);
        nblocks=n3g_arr_block_count((size_t)a->rows,
                                    (size_t)ctx.rows_per_block);
    }
    n3g_arr_run(nblocks,parallel,n3g_arr_block,&ctx);
    if(ctx.check_finite&&n3g_arr_any_bad(&ctx,nblocks)){
        n3g_arr_release(o);
        return n3g_io_result(0,n3g_nil(),"non_finite_result");
    }
    return n3g_arr_result_handle(handle);
}

/* try_arr_stats(op, a) -> value num. op: sum mean std (population)
 * min max norm (Frobenius). sum/mean/std/norm use the fixed-order
 * reduction (n3g_arr_reduce); min/max are exact under blocking. */
N3G_COLD N3GValue n3g_try_arr_stats(const char* op,N3GValue a_v){
    N3GArr* a=n3g_arr_slot(a_v);
    if(!a)return n3g_io_result(0,n3g_nil(),"invalid_handle");
    size_t n=(size_t)a->rows*(size_t)a->cols;
    double result;
    if(!strcmp(op,"sum")||!strcmp(op,"mean")||!strcmp(op,"std")){
        double sum=n3g_arr_reduce(a->data,NULL,n,0,0);
        if(!strcmp(op,"sum"))result=sum;
        else if(!strcmp(op,"mean"))result=sum/(double)n;
        else{
            double mean=sum/(double)n;
            double var=n3g_arr_reduce(a->data,NULL,n,3,mean);
            result=sqrt(var/(double)n);
        }
    }else if(!strcmp(op,"min")||!strcmp(op,"max")){
        size_t nblocks=n3g_arr_block_count(n,N3G_ARR_ELEM_BLOCK);
        double partials[2*(N3G_ARR_MAX_ELEMS/N3G_ARR_ELEM_BLOCK)];
        N3GArrCtx ctx;
        memset(&ctx,0,sizeof(ctx));
        ctx.job=N3G_ARR_JOB_MINMAX;ctx.a=a->data;ctx.n=n;
        ctx.block_elems=N3G_ARR_ELEM_BLOCK;ctx.partials=partials;
        n3g_arr_run(nblocks,n>=N3G_ARR_PAR_REDUCE,n3g_arr_block,&ctx);
        result=partials[!strcmp(op,"max")?1:0];
        for(size_t i=1;i<nblocks;++i){
            double v=partials[i*2+(!strcmp(op,"max")?1:0)];
            if(!strcmp(op,"min")?v<result:v>result)result=v;
        }
    }else if(!strcmp(op,"norm")){
        result=sqrt(n3g_arr_reduce(a->data,NULL,n,2,0));
    }else return n3g_io_result(0,n3g_nil(),"invalid_op");
    if(!isfinite(result))
        return n3g_io_result(0,n3g_nil(),"non_finite_result");
    return n3g_io_result(1,n3g_num(result),NULL);
}

/* try_arr_shape(a) -> value {rows, cols, elems} */
N3G_COLD N3GValue n3g_try_arr_shape(N3GValue a_v){
    N3GArr* a=n3g_arr_slot(a_v);
    if(!a)return n3g_io_result(0,n3g_nil(),"invalid_handle");
    N3GValue v=n3g_map();
    n3g_set(v,n3g_str("rows"),n3g_num((double)a->rows));
    n3g_set(v,n3g_str("cols"),n3g_num((double)a->cols));
    n3g_set(v,n3g_str("elems"),
            n3g_num((double)((size_t)a->rows*(size_t)a->cols)));
    return n3g_io_result(1,v,NULL);
}

/* try_arr_get(a) -> value list of row lists (boxed copy; for small
 * results and inspection -- the whole point of the pack is NOT to
 * do this in a hot loop). */
N3G_COLD N3GValue n3g_try_arr_get(N3GValue a_v){
    N3GArr* a=n3g_arr_slot(a_v);
    if(!a)return n3g_io_result(0,n3g_nil(),"invalid_handle");
    N3GValue out=n3g_list();
    for(int r=0;r<a->rows;++r){
        N3GValue row=n3g_list();
        for(int c=0;c<a->cols;++c)
            n3g_push(row,n3g_num(a->data[(size_t)r*a->cols+c]));
        n3g_push(out,row);
    }
    return n3g_io_result(1,out,NULL);
}

N3G_COLD N3GValue n3g_try_arr_close(N3GValue a_v){
    N3GArr* a=n3g_arr_slot(a_v);
    if(!a)return n3g_io_result(0,n3g_nil(),"invalid_handle");
    n3g_arr_release(a);
    return n3g_io_result(1,n3g_bool(1),NULL);
}
#if defined(__clang__)
#pragma STDC FP_CONTRACT ON
#endif
#endif
