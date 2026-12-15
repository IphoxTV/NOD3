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
 * Sigmoid/tanh/softmax are the second declared exception, to the
 * previous libm bits (not to determinism): they use the pack's own
 * exp(-z) polynomial (see n3g_arr_expm_impl) instead of libm
 * exp()/tanh(), within a measured bound of libm (bench/kernel:
 * expm <=2 ulp, sigmoid <=3 ulp, tanh <=5 ulp on dense grids),
 * computed
 * in the identical FMA operation order at every SIMD level and
 * thread count, so their bits are still thread/SIMD-invariant.
 * Elementwise add/sub/mul/scale/shift/add_row fuse the finite
 * (overflow) check into the producing loop; transpose stages
 * 32x32 tiles through a stack buffer. Neither changes any result
 * bit: the check is exact for finite inputs and a copy is a copy.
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
 * Workers come from a small persistent pool (Blocco C): spawned
 * lazily on the first parallel operation, then parked on a
 * condition variable between operations (no spin, no CPU while
 * idle, 256 KiB stacks). Spawn-per-operation measured 63-93 us
 * for 3 workers on the local EPYC -- comparable to a whole 1M
 * elementwise op -- against ~16-30 us to wake the pool, which is
 * what made parallel medians lose to serial under load. The pool
 * changes scheduling only, never arithmetic: identical blocks,
 * identical bits. Runs are serialized by a mutex (pack work
 * functions are leaves and never re-enter the executor), so
 * concurrent callers queue instead of racing the pool; a
 * pthread_atfork child handler resets the pool so a forked child
 * (process spawn) never waits on workers that do not exist there.
 * Workers touch only the pack buffers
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

#include <float.h> /* DBL_MAX: fused overflow check */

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
/* No FMA contraction in the non-FMA clones, ever: contraction
 * would make bits depend on the CPU. Clang enables FMA under
 * avx2/avx512f targets and contracts by default, so for Clang
 * the FP_CONTRACT pragma below (restored at the end of this
 * header) keeps mul and add separate. GCC must NOT spell this
 * "avx512f,no-fma" in the target string: when the translation
 * unit baseline already enables FMA (-march=x86-64-v3/native,
 * CI #62 Linux GCC), GCC then rejects the always_inline AVX-512
 * intrinsics inside the clone with "target specific option
 * mismatch". The optimize attribute disables contraction for
 * exactly these clones without narrowing their target. */
#if defined(__clang__)
#define N3G_ARR_TARGET_NOFMA(x) __attribute__((target(x)))
#pragma STDC FP_CONTRACT OFF
#else
#define N3G_ARR_TARGET_NOFMA(x) \
    __attribute__((target(x),optimize("fp-contract=off")))
#endif
#define N3G_ARR_TGT_AVX2 "avx2"
#define N3G_ARR_TGT_AVX512 "avx512f"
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
#define N3G_ARR_TARGET_NOFMA(x)
#else
#define N3G_ARR_INLINE static inline
#define N3G_ARR_TARGET(x)
#define N3G_ARR_TARGET_NOFMA(x)
#endif

typedef struct {
    int used; unsigned gen;
    int rows, cols;
    double* data; /* rows*cols, row-major, 64-byte aligned */
    void* base;   /* malloc base behind data (alignment offset) */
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
#if N3G_ARR_SIMD_CLONES
/* Hardware FMA present? Matmul clones/microkernel require it; the
 * scalar fma() fallback is bit-identical with or without it.
 * Guarded with matmul_mode below: both are referenced only from
 * SIMD-clone sections, so on arm64 (macOS) unguarded definitions
 * are -Werror unused-function failures (CI #62). */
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
#endif /* N3G_ARR_SIMD_CLONES */

/* ---- hot kernels: one impl, baseline + AVX2 + AVX-512F clones ----
 * The impl is always_inline into each clone wrapper, so the clone's
 * target attribute governs its code generation. No clone enables
 * FMA: every multiply and add rounds exactly as the baseline loop,
 * which is what makes SIMD level invisible in the output bits. */
#if N3G_ARR_SIMD_CLONES
#define N3G_ARR_WRAP(ret,name,decl,call) \
    static ret name##_base decl { return name##_impl call; } \
    N3G_ARR_TARGET_NOFMA(N3G_ARR_TGT_AVX2) static ret name##_avx2 decl \
        { return name##_impl call; } \
    N3G_ARR_TARGET_NOFMA(N3G_ARR_TGT_AVX512) static ret name##_avx512 decl \
        { return name##_impl call; } \
    static ret name decl { \
        int lvl=n3g_arr_simd_level(); \
        if(lvl>=2)return name##_avx512 call; \
        if(lvl==1)return name##_avx2 call; \
        return name##_base call; \
    }
#else
/* Off x86-64 there are no AVX clones to dispatch to: base only,
 * never an avx2/avx512f target attribute on arm64 (CI #62). */
#define N3G_ARR_WRAP(ret,name,decl,call) \
    static ret name##_base decl { return name##_impl call; } \
    static ret name decl { return name##_base call; }
#endif

/* Elementwise kernels with the finite check FUSED into the loop.
 * Inputs (and the scalar) are finite by the pack invariant, so
 * add/sub/mul/scale/shift can only go non-finite by overflowing
 * to +-inf -- never nan -- and |result| > DBL_MAX is an exact
 * overflow test. The previous design computed a 64K-element
 * block and then re-scanned it with a separate finite pass;
 * measured on the local EPYC (bench/kernel) that scan cost
 * ~0.9 ms of the 1.43 ms add_1m at 1 thread (a scalar bad-flag
 * dependency chain plus a second pass over the output), which
 * was the whole 2.5-3.4x gap vs C/numpy. Fusing the compare
 * into the producing loop (mask OR-accumulated, tested once at
 * the end) removes the pass and the chain; the arithmetic per
 * element is unchanged, so results are bit-identical to before.
 * Explicit intrinsics with 4-vector unroll: the compiler loop
 * at -O2 left ~15% on the table vs this form. Array buffers are
 * 64-byte aligned (n3g_arr_new), so the unaligned loads/stores
 * below are aligned in practice for whole-array ops; block
 * offsets are multiples of the block size. */
#define N3G_ARR_BAD512(r,bad) \
    bad|=_mm512_cmplt_pd_mask(_mm512_set1_pd(DBL_MAX), \
        _mm512_castsi512_pd(_mm512_and_si512( \
            _mm512_castpd_si512(r), \
            _mm512_set1_epi64(0x7fffffffffffffffLL))))
#define N3G_ARR_BAD256(r,bad) \
    bad|=_mm256_movemask_pd(_mm256_cmp_pd( \
        _mm256_set1_pd(DBL_MAX), \
        _mm256_and_pd(r,_mm256_castsi256_pd( \
            _mm256_set1_epi64x(0x7fffffffffffffffLL))), \
        _CMP_LT_OQ))
/* Binary elementwise (add/sub/mul), returns bad flag. */
#define N3G_ARR_BIN_BASE(name,expr) \
    static int name##_base(double* restrict o, \
        const double* restrict a,const double* restrict b, \
        size_t n){ \
        unsigned b0=0,b1=0,b2=0,b3=0; size_t i=0; \
        for(;i+4<=n;i+=4){ \
            double r0=expr(a[i],b[i]),r1=expr(a[i+1],b[i+1]); \
            double r2=expr(a[i+2],b[i+2]),r3=expr(a[i+3],b[i+3]); \
            o[i]=r0;o[i+1]=r1;o[i+2]=r2;o[i+3]=r3; \
            b0|=(unsigned)(fabs(r0)>DBL_MAX); \
            b1|=(unsigned)(fabs(r1)>DBL_MAX); \
            b2|=(unsigned)(fabs(r2)>DBL_MAX); \
            b3|=(unsigned)(fabs(r3)>DBL_MAX); \
        } \
        for(;i<n;++i){double r=expr(a[i],b[i]);o[i]=r; \
            b0|=(unsigned)(fabs(r)>DBL_MAX);} \
        return (int)(b0|b1|b2|b3); \
    }
#define N3G_ARR_EXPR_ADD(x,y) ((x)+(y))
#define N3G_ARR_EXPR_SUB(x,y) ((x)-(y))
#define N3G_ARR_EXPR_MUL(x,y) ((x)*(y))
#if N3G_ARR_SIMD_CLONES
#define N3G_ARR_BIN_SIMD(name,op512,op256) \
    N3G_ARR_TARGET_NOFMA(N3G_ARR_TGT_AVX512) \
    static int name##_avx512(double* restrict o, \
        const double* restrict a,const double* restrict b, \
        size_t n){ \
        unsigned bad=0; size_t i=0; \
        for(;i+32<=n;i+=32){ \
            __m512d r0=op512(_mm512_loadu_pd(a+i), \
                             _mm512_loadu_pd(b+i)); \
            __m512d r1=op512(_mm512_loadu_pd(a+i+8), \
                             _mm512_loadu_pd(b+i+8)); \
            __m512d r2=op512(_mm512_loadu_pd(a+i+16), \
                             _mm512_loadu_pd(b+i+16)); \
            __m512d r3=op512(_mm512_loadu_pd(a+i+24), \
                             _mm512_loadu_pd(b+i+24)); \
            _mm512_storeu_pd(o+i,r0);_mm512_storeu_pd(o+i+8,r1); \
            _mm512_storeu_pd(o+i+16,r2); \
            _mm512_storeu_pd(o+i+24,r3); \
            N3G_ARR_BAD512(r0,bad);N3G_ARR_BAD512(r1,bad); \
            N3G_ARR_BAD512(r2,bad);N3G_ARR_BAD512(r3,bad); \
        } \
        for(;i+8<=n;i+=8){ \
            __m512d r=op512(_mm512_loadu_pd(a+i), \
                            _mm512_loadu_pd(b+i)); \
            _mm512_storeu_pd(o+i,r);N3G_ARR_BAD512(r,bad); \
        } \
        for(;i<n;++i){double r=name##_tail(a[i],b[i]);o[i]=r; \
            bad|=(unsigned)(fabs(r)>DBL_MAX);} \
        return bad!=0; \
    } \
    N3G_ARR_TARGET_NOFMA(N3G_ARR_TGT_AVX2) \
    static int name##_avx2(double* restrict o, \
        const double* restrict a,const double* restrict b, \
        size_t n){ \
        int bad=0; size_t i=0; \
        for(;i+16<=n;i+=16){ \
            __m256d r0=op256(_mm256_loadu_pd(a+i), \
                             _mm256_loadu_pd(b+i)); \
            __m256d r1=op256(_mm256_loadu_pd(a+i+4), \
                             _mm256_loadu_pd(b+i+4)); \
            __m256d r2=op256(_mm256_loadu_pd(a+i+8), \
                             _mm256_loadu_pd(b+i+8)); \
            __m256d r3=op256(_mm256_loadu_pd(a+i+12), \
                             _mm256_loadu_pd(b+i+12)); \
            _mm256_storeu_pd(o+i,r0);_mm256_storeu_pd(o+i+4,r1); \
            _mm256_storeu_pd(o+i+8,r2); \
            _mm256_storeu_pd(o+i+12,r3); \
            N3G_ARR_BAD256(r0,bad);N3G_ARR_BAD256(r1,bad); \
            N3G_ARR_BAD256(r2,bad);N3G_ARR_BAD256(r3,bad); \
        } \
        for(;i+4<=n;i+=4){ \
            __m256d r=op256(_mm256_loadu_pd(a+i), \
                            _mm256_loadu_pd(b+i)); \
            _mm256_storeu_pd(o+i,r);N3G_ARR_BAD256(r,bad); \
        } \
        for(;i<n;++i){double r=name##_tail(a[i],b[i]);o[i]=r; \
            bad|=(int)(fabs(r)>DBL_MAX);} \
        return bad!=0; \
    } \
    static int name(double* restrict o, \
        const double* restrict a,const double* restrict b, \
        size_t n){ \
        int lvl=n3g_arr_simd_level(); \
        if(lvl>=2)return name##_avx512(o,a,b,n); \
        if(lvl==1)return name##_avx2(o,a,b,n); \
        return name##_base(o,a,b,n); \
    }
#else
#define N3G_ARR_BIN_SIMD(name,op512,op256) \
    static int name(double* restrict o, \
        const double* restrict a,const double* restrict b, \
        size_t n){ return name##_base(o,a,b,n); }
#endif
#define N3G_ARR_BIN(name,expr,op512,op256) \
    N3G_ARR_INLINE double name##_tail(double x,double y){ \
        return expr(x,y); } \
    N3G_ARR_BIN_BASE(name,expr) \
    N3G_ARR_BIN_SIMD(name,op512,op256)
N3G_ARR_BIN(n3g_arr_k_add,N3G_ARR_EXPR_ADD,
            _mm512_add_pd,_mm256_add_pd)
N3G_ARR_BIN(n3g_arr_k_sub,N3G_ARR_EXPR_SUB,
            _mm512_sub_pd,_mm256_sub_pd)
N3G_ARR_BIN(n3g_arr_k_mul,N3G_ARR_EXPR_MUL,
            _mm512_mul_pd,_mm256_mul_pd)
/* Scalar elementwise (scale/shift), same fused check. */
#define N3G_ARR_SCAL_BASE(name,expr) \
    static int name##_base(double* restrict o, \
        const double* restrict a,double s,size_t n){ \
        unsigned b0=0,b1=0,b2=0,b3=0; size_t i=0; \
        for(;i+4<=n;i+=4){ \
            double r0=expr(a[i],s),r1=expr(a[i+1],s); \
            double r2=expr(a[i+2],s),r3=expr(a[i+3],s); \
            o[i]=r0;o[i+1]=r1;o[i+2]=r2;o[i+3]=r3; \
            b0|=(unsigned)(fabs(r0)>DBL_MAX); \
            b1|=(unsigned)(fabs(r1)>DBL_MAX); \
            b2|=(unsigned)(fabs(r2)>DBL_MAX); \
            b3|=(unsigned)(fabs(r3)>DBL_MAX); \
        } \
        for(;i<n;++i){double r=expr(a[i],s);o[i]=r; \
            b0|=(unsigned)(fabs(r)>DBL_MAX);} \
        return (int)(b0|b1|b2|b3); \
    }
#if N3G_ARR_SIMD_CLONES
#define N3G_ARR_SCAL_SIMD(name,op512,op256) \
    N3G_ARR_TARGET_NOFMA(N3G_ARR_TGT_AVX512) \
    static int name##_avx512(double* restrict o, \
        const double* restrict a,double s,size_t n){ \
        __m512d sv=_mm512_set1_pd(s); unsigned bad=0; \
        size_t i=0; \
        for(;i+32<=n;i+=32){ \
            __m512d r0=op512(_mm512_loadu_pd(a+i),sv); \
            __m512d r1=op512(_mm512_loadu_pd(a+i+8),sv); \
            __m512d r2=op512(_mm512_loadu_pd(a+i+16),sv); \
            __m512d r3=op512(_mm512_loadu_pd(a+i+24),sv); \
            _mm512_storeu_pd(o+i,r0);_mm512_storeu_pd(o+i+8,r1); \
            _mm512_storeu_pd(o+i+16,r2); \
            _mm512_storeu_pd(o+i+24,r3); \
            N3G_ARR_BAD512(r0,bad);N3G_ARR_BAD512(r1,bad); \
            N3G_ARR_BAD512(r2,bad);N3G_ARR_BAD512(r3,bad); \
        } \
        for(;i+8<=n;i+=8){ \
            __m512d r=op512(_mm512_loadu_pd(a+i),sv); \
            _mm512_storeu_pd(o+i,r);N3G_ARR_BAD512(r,bad); \
        } \
        for(;i<n;++i){double r=name##_tail(a[i],s);o[i]=r; \
            bad|=(unsigned)(fabs(r)>DBL_MAX);} \
        return bad!=0; \
    } \
    N3G_ARR_TARGET_NOFMA(N3G_ARR_TGT_AVX2) \
    static int name##_avx2(double* restrict o, \
        const double* restrict a,double s,size_t n){ \
        __m256d sv=_mm256_set1_pd(s); int bad=0; size_t i=0; \
        for(;i+16<=n;i+=16){ \
            __m256d r0=op256(_mm256_loadu_pd(a+i),sv); \
            __m256d r1=op256(_mm256_loadu_pd(a+i+4),sv); \
            __m256d r2=op256(_mm256_loadu_pd(a+i+8),sv); \
            __m256d r3=op256(_mm256_loadu_pd(a+i+12),sv); \
            _mm256_storeu_pd(o+i,r0);_mm256_storeu_pd(o+i+4,r1); \
            _mm256_storeu_pd(o+i+8,r2); \
            _mm256_storeu_pd(o+i+12,r3); \
            N3G_ARR_BAD256(r0,bad);N3G_ARR_BAD256(r1,bad); \
            N3G_ARR_BAD256(r2,bad);N3G_ARR_BAD256(r3,bad); \
        } \
        for(;i+4<=n;i+=4){ \
            __m256d r=op256(_mm256_loadu_pd(a+i),sv); \
            _mm256_storeu_pd(o+i,r);N3G_ARR_BAD256(r,bad); \
        } \
        for(;i<n;++i){double r=name##_tail(a[i],s);o[i]=r; \
            bad|=(int)(fabs(r)>DBL_MAX);} \
        return bad!=0; \
    } \
    static int name(double* restrict o, \
        const double* restrict a,double s,size_t n){ \
        int lvl=n3g_arr_simd_level(); \
        if(lvl>=2)return name##_avx512(o,a,s,n); \
        if(lvl==1)return name##_avx2(o,a,s,n); \
        return name##_base(o,a,s,n); \
    }
#else
#define N3G_ARR_SCAL_SIMD(name,op512,op256) \
    static int name(double* restrict o, \
        const double* restrict a,double s,size_t n){ \
        return name##_base(o,a,s,n); }
#endif
#define N3G_ARR_SCAL(name,expr,op512,op256) \
    N3G_ARR_INLINE double name##_tail(double x,double s){ \
        return expr(x,s); } \
    N3G_ARR_SCAL_BASE(name,expr) \
    N3G_ARR_SCAL_SIMD(name,op512,op256)
N3G_ARR_SCAL(n3g_arr_k_scale,N3G_ARR_EXPR_MUL,
             _mm512_mul_pd,_mm256_mul_pd)
N3G_ARR_SCAL(n3g_arr_k_shift,N3G_ARR_EXPR_ADD,
             _mm512_add_pd,_mm256_add_pd)
/* Relu: bounded by the finite input, no check needed. */
N3G_ARR_INLINE void n3g_arr_k_relu_impl(double* restrict o,
    const double* restrict a,size_t n){
    for(size_t i=0;i<n;++i)o[i]=a[i]>0?a[i]:0;
}
N3G_ARR_WRAP(void,n3g_arr_k_relu,
    (double* restrict o,const double* restrict a,size_t n),(o,a,n))

/* ---- vector exp for sigmoid/tanh/softmax (declared) ----
 * Every exp in this pack has a non-positive argument, so the
 * kernel is expm(z) = exp(-z) for z >= 0 (z may be +inf from a
 * 2*|x| overflow in tanh or a softmax range overflow; result
 * 0). This REPLACES libm exp()/tanh(): bits differ from the
 * previous libm results, by a measured bound (bench/kernel:
 * expm within 2 ulp of libm exp over a dense 0..740 grid,
 * sigmoid within 3 ulp and tanh within 5 ulp of libm; tanh
 * uses an
 * accurate 1-e numerator near zero, see below). In exchange
 * the SAME polynomial, in the SAME operation order, runs at
 * every SIMD level and thread count -- scalar fma() (correctly
 * rounded), a scalar hardware-FMA clone, AVX2+FMA and
 * AVX-512F+FMA clones -- so sigmoid/tanh/softmax bits do not
 * depend on threads, scheduling or SIMD level, exactly like
 * matmul's declared fma() accumulation. Without hardware FMA
 * the scalar fma() path is correct but slow (libm call per
 * Horner step); that is the declared boundary, same as matmul.
 * NOD3_SIMD caps vector width only; the scalar-FMA clone still
 * runs when the CPU has FMA, because the polynomial form is
 * the semantics, not a tuning knob.
 * Method: k = round(z/ln2) (trunc(z*log2e+0.5), z >= 0),
 * r = z - k*ln2 in Cody-Waite form (ln2_hi has 21 low mantissa
 * bits zero, so k*ln2_hi is exact for k < 2048; ln2_lo is the
 * true remainder to double precision), |r| <= ln2/2.
 * exp(-r) = E(r^2) - r*O(r^2), Taylor even/odd split through
 * r^14/r^13 (first omitted term ~3e-19 relative), Horner in
 * FMA. Scaling by 2^-k is split in two exact power-of-two
 * multiplies so subnormal results down to exp(-745.13...) are
 * produced; z above 1075*ln2 rounds to 0, declared and exact
 * (true value below half the smallest subnormal).
 * d_out (tanh only) receives 1-exp(-z) computed without
 * cancellation: for k == 0 (z < ln2/2) it is r*O - (E-1) from
 * the polynomial pieces; for k >= 1, exp(-z) <= 0.71 and
 * 1-e loses nothing. Without this, tanh near 0 lost ~12
 * decimal digits to cancellation. */
#define N3G_ARR_LN2_HI 0.6931471803691238
#define N3G_ARR_LN2_LO 1.9082149292705877e-10
#define N3G_ARR_LOG2E 1.4426950408889634
#define N3G_ARR_EXPM_ZERO_Z 745.1332191019412 /* 1075*ln2 */
N3G_ARR_INLINE double n3g_arr_expm_impl(double z,double* d_out){
    if(z>N3G_ARR_EXPM_ZERO_Z){
        if(d_out)*d_out=1.0;
        return 0;
    }
    long long k=(long long)(z*N3G_ARR_LOG2E+0.5);
    double kf=(double)k;
    double r=fma(-kf,N3G_ARR_LN2_HI,z);
    r=fma(-kf,N3G_ARR_LN2_LO,r);
    double u=r*r;
    double e=1.1470745597729725e-11;        /* 1/14! */
    e=fma(e,u,2.08767569878681e-09);        /* 1/12! */
    e=fma(e,u,2.755731922398589e-07);       /* 1/10! */
    e=fma(e,u,2.48015873015873e-05);        /* 1/8! */
    e=fma(e,u,0.001388888888888889);        /* 1/6! */
    e=fma(e,u,0.041666666666666664);        /* 1/4! */
    e=fma(e,u,0.5);                         /* 1/2! */
    double e5=e;                            /* E = 1 + u*e5 */
    e=fma(e,u,1.0);
    double od=1.6059043836821613e-10;       /* 1/13! */
    od=fma(od,u,2.505210838544172e-08);     /* 1/11! */
    od=fma(od,u,2.7557319223985893e-06);    /* 1/9! */
    od=fma(od,u,0.0001984126984126984);     /* 1/7! */
    od=fma(od,u,0.008333333333333333);      /* 1/5! */
    od=fma(od,u,0.16666666666666666);       /* 1/3! */
    od=fma(od,u,1.0);
    double p=fma(-r,od,e);
    long long k1=(k+1)>>1,k2=k-k1;
#if defined(__GNUC__)
    uint64_t s1=(uint64_t)(1023-k1)<<52;
    uint64_t s2=(uint64_t)(1023-k2)<<52;
    double sc1,sc2;
    memcpy(&sc1,&s1,sizeof(sc1));
    memcpy(&sc2,&s2,sizeof(sc2));
#else
    double sc1=ldexp(1.0,(int)-k1),sc2=ldexp(1.0,(int)-k2);
#endif
    double res=(p*sc1)*sc2;
    if(d_out)
        *d_out=k==0?fma(r,od,-(u*e5)):1.0-res;
    return res;
}
static double n3g_arr_expm_base(double z){
    return n3g_arr_expm_impl(z,NULL);
}
#if N3G_ARR_SIMD_CLONES
N3G_ARR_TARGET("fma")
static double n3g_arr_expm_fma(double z){
    return n3g_arr_expm_impl(z,NULL);
}
#endif
/* Scalar expm for softmax rows: same bits as the vector clones. */
static double n3g_arr_expm(double z){
#if N3G_ARR_SIMD_CLONES
    if(n3g_arr_fma_ok())return n3g_arr_expm_fma(z);
#endif
    return n3g_arr_expm_base(z);
}
#if N3G_ARR_SIMD_CLONES
N3G_ARR_TARGET(N3G_ARR_TGT_AVX512_FMA) N3G_ARR_INLINE
__m512d n3g_arr_expm512(__m512d z,__m512d* d_out){
    __m512d zc=_mm512_min_pd(z,_mm512_set1_pd(746.0));
    __m256i k32=_mm512_cvttpd_epi32(_mm512_add_pd(
        _mm512_mul_pd(zc,_mm512_set1_pd(N3G_ARR_LOG2E)),
        _mm512_set1_pd(0.5)));
    __m512d kf=_mm512_cvtepi32_pd(k32);
    __m512d r=_mm512_fnmadd_pd(kf,
        _mm512_set1_pd(N3G_ARR_LN2_HI),zc);
    r=_mm512_fnmadd_pd(kf,_mm512_set1_pd(N3G_ARR_LN2_LO),r);
    __m512d u=_mm512_mul_pd(r,r);
    __m512d e=_mm512_set1_pd(1.1470745597729725e-11);
    e=_mm512_fmadd_pd(e,u,_mm512_set1_pd(2.08767569878681e-09));
    e=_mm512_fmadd_pd(e,u,_mm512_set1_pd(2.755731922398589e-07));
    e=_mm512_fmadd_pd(e,u,_mm512_set1_pd(2.48015873015873e-05));
    e=_mm512_fmadd_pd(e,u,_mm512_set1_pd(0.001388888888888889));
    e=_mm512_fmadd_pd(e,u,_mm512_set1_pd(0.041666666666666664));
    e=_mm512_fmadd_pd(e,u,_mm512_set1_pd(0.5));
    __m512d e5=e;
    e=_mm512_fmadd_pd(e,u,_mm512_set1_pd(1.0));
    __m512d od=_mm512_set1_pd(1.6059043836821613e-10);
    od=_mm512_fmadd_pd(od,u,_mm512_set1_pd(2.505210838544172e-08));
    od=_mm512_fmadd_pd(od,u,_mm512_set1_pd(2.7557319223985893e-06));
    od=_mm512_fmadd_pd(od,u,_mm512_set1_pd(0.0001984126984126984));
    od=_mm512_fmadd_pd(od,u,_mm512_set1_pd(0.008333333333333333));
    od=_mm512_fmadd_pd(od,u,_mm512_set1_pd(0.16666666666666666));
    od=_mm512_fmadd_pd(od,u,_mm512_set1_pd(1.0));
    __m512d p=_mm512_fnmadd_pd(r,od,e);
    __m256i k1=_mm256_srai_epi32(
        _mm256_add_epi32(k32,_mm256_set1_epi32(1)),1);
    __m256i k2=_mm256_sub_epi32(k32,k1);
    __m512i s1=_mm512_slli_epi64(_mm512_sub_epi64(
        _mm512_set1_epi64(1023),_mm512_cvtepi32_epi64(k1)),52);
    __m512i s2=_mm512_slli_epi64(_mm512_sub_epi64(
        _mm512_set1_epi64(1023),_mm512_cvtepi32_epi64(k2)),52);
    __m512d res=_mm512_mul_pd(
        _mm512_mul_pd(p,_mm512_castsi512_pd(s1)),
        _mm512_castsi512_pd(s2));
    __mmask8 big=_mm512_cmplt_pd_mask(
        _mm512_set1_pd(N3G_ARR_EXPM_ZERO_Z),z);
    res=_mm512_mask_blend_pd(big,res,_mm512_setzero_pd());
    if(d_out){
        __m512d d_small=_mm512_fmadd_pd(r,od,
            _mm512_sub_pd(_mm512_setzero_pd(),
                          _mm512_mul_pd(u,e5)));
        __mmask8 kzero=_mm512_cmpeq_epi64_mask(
            _mm512_cvtepi32_epi64(k32),_mm512_setzero_si512());
        *d_out=_mm512_mask_blend_pd(kzero,
            _mm512_sub_pd(_mm512_set1_pd(1.0),res),d_small);
    }
    return res;
}
N3G_ARR_TARGET(N3G_ARR_TGT_AVX2_FMA) N3G_ARR_INLINE
__m256d n3g_arr_expm256(__m256d z,__m256d* d_out){
    __m256d zc=_mm256_min_pd(z,_mm256_set1_pd(746.0));
    __m128i k32=_mm256_cvttpd_epi32(_mm256_add_pd(
        _mm256_mul_pd(zc,_mm256_set1_pd(N3G_ARR_LOG2E)),
        _mm256_set1_pd(0.5)));
    __m256d kf=_mm256_cvtepi32_pd(k32);
    __m256d r=_mm256_fnmadd_pd(kf,
        _mm256_set1_pd(N3G_ARR_LN2_HI),zc);
    r=_mm256_fnmadd_pd(kf,_mm256_set1_pd(N3G_ARR_LN2_LO),r);
    __m256d u=_mm256_mul_pd(r,r);
    __m256d e=_mm256_set1_pd(1.1470745597729725e-11);
    e=_mm256_fmadd_pd(e,u,_mm256_set1_pd(2.08767569878681e-09));
    e=_mm256_fmadd_pd(e,u,_mm256_set1_pd(2.755731922398589e-07));
    e=_mm256_fmadd_pd(e,u,_mm256_set1_pd(2.48015873015873e-05));
    e=_mm256_fmadd_pd(e,u,_mm256_set1_pd(0.001388888888888889));
    e=_mm256_fmadd_pd(e,u,_mm256_set1_pd(0.041666666666666664));
    e=_mm256_fmadd_pd(e,u,_mm256_set1_pd(0.5));
    __m256d e5=e;
    e=_mm256_fmadd_pd(e,u,_mm256_set1_pd(1.0));
    __m256d od=_mm256_set1_pd(1.6059043836821613e-10);
    od=_mm256_fmadd_pd(od,u,_mm256_set1_pd(2.505210838544172e-08));
    od=_mm256_fmadd_pd(od,u,_mm256_set1_pd(2.7557319223985893e-06));
    od=_mm256_fmadd_pd(od,u,_mm256_set1_pd(0.0001984126984126984));
    od=_mm256_fmadd_pd(od,u,_mm256_set1_pd(0.008333333333333333));
    od=_mm256_fmadd_pd(od,u,_mm256_set1_pd(0.16666666666666666));
    od=_mm256_fmadd_pd(od,u,_mm256_set1_pd(1.0));
    __m256d p=_mm256_fnmadd_pd(r,od,e);
    __m128i k1=_mm_srai_epi32(
        _mm_add_epi32(k32,_mm_set1_epi32(1)),1);
    __m128i k2=_mm_sub_epi32(k32,k1);
    __m256i s1=_mm256_slli_epi64(_mm256_sub_epi64(
        _mm256_set1_epi64x(1023),_mm256_cvtepi32_epi64(k1)),52);
    __m256i s2=_mm256_slli_epi64(_mm256_sub_epi64(
        _mm256_set1_epi64x(1023),_mm256_cvtepi32_epi64(k2)),52);
    __m256d res=_mm256_mul_pd(
        _mm256_mul_pd(p,_mm256_castsi256_pd(s1)),
        _mm256_castsi256_pd(s2));
    __m256d big=_mm256_cmp_pd(z,
        _mm256_set1_pd(N3G_ARR_EXPM_ZERO_Z),_CMP_GT_OQ);
    res=_mm256_blendv_pd(res,_mm256_setzero_pd(),big);
    if(d_out){
        __m256d d_small=_mm256_fmadd_pd(r,od,
            _mm256_sub_pd(_mm256_setzero_pd(),
                          _mm256_mul_pd(u,e5)));
        __m256d kzero=_mm256_castsi256_pd(
            _mm256_cvtepi32_epi64(
                _mm_cmpeq_epi32(k32,_mm_setzero_si128())));
        *d_out=_mm256_blendv_pd(
            _mm256_sub_pd(_mm256_set1_pd(1.0),res),d_small,kzero);
    }
    return res;
}
#endif /* N3G_ARR_SIMD_CLONES */
/* Sigmoid/tanh loops. One fused pass (numpy's 1/(1+exp(-a))
 * materializes temporaries per op; here exp, add and divide
 * happen in registers). Division is IEEE correctly rounded at
 * every level, so it cannot split the bits either. */
N3G_ARR_INLINE void n3g_arr_k_sigmoid_impl(double* restrict o,
    const double* restrict a,size_t n){
    for(size_t i=0;i<n;++i){
        double x=a[i];
        double e=n3g_arr_expm_impl(fabs(x),NULL);
        o[i]=(x>=0?1.0:e)/(1.0+e);
    }
}
N3G_ARR_INLINE void n3g_arr_k_tanh_impl(double* restrict o,
    const double* restrict a,size_t n){
    for(size_t i=0;i<n;++i){
        double x=a[i],d;
        double e=n3g_arr_expm_impl(2.0*fabs(x),&d);
        o[i]=copysign(d/(1.0+e),x);
    }
}
static void n3g_arr_k_sigmoid_base(double* restrict o,
    const double* restrict a,size_t n){
    n3g_arr_k_sigmoid_impl(o,a,n);
}
static void n3g_arr_k_tanh_base(double* restrict o,
    const double* restrict a,size_t n){
    n3g_arr_k_tanh_impl(o,a,n);
}
#if N3G_ARR_SIMD_CLONES
N3G_ARR_TARGET("fma")
static void n3g_arr_k_sigmoid_fma(double* restrict o,
    const double* restrict a,size_t n){
    n3g_arr_k_sigmoid_impl(o,a,n);
}
N3G_ARR_TARGET("fma")
static void n3g_arr_k_tanh_fma(double* restrict o,
    const double* restrict a,size_t n){
    n3g_arr_k_tanh_impl(o,a,n);
}
N3G_ARR_TARGET(N3G_ARR_TGT_AVX512_FMA)
static void n3g_arr_k_sigmoid_avx512(double* restrict o,
    const double* restrict a,size_t n){
    const __m512i absmask=
        _mm512_set1_epi64(0x7fffffffffffffffLL);
    __m512d one=_mm512_set1_pd(1.0),zero=_mm512_setzero_pd();
    size_t i=0;
    for(;i+16<=n;i+=16){
        __m512d x0=_mm512_loadu_pd(a+i);
        __m512d x1=_mm512_loadu_pd(a+i+8);
        __m512d e0=n3g_arr_expm512(_mm512_castsi512_pd(
            _mm512_and_si512(_mm512_castpd_si512(x0),absmask)),
            NULL);
        __m512d e1=n3g_arr_expm512(_mm512_castsi512_pd(
            _mm512_and_si512(_mm512_castpd_si512(x1),absmask)),
            NULL);
        __mmask8 pos0=_mm512_cmple_pd_mask(zero,x0);
        __mmask8 pos1=_mm512_cmple_pd_mask(zero,x1);
        _mm512_storeu_pd(o+i,_mm512_div_pd(
            _mm512_mask_blend_pd(pos0,e0,one),
            _mm512_add_pd(one,e0)));
        _mm512_storeu_pd(o+i+8,_mm512_div_pd(
            _mm512_mask_blend_pd(pos1,e1,one),
            _mm512_add_pd(one,e1)));
    }
    for(;i+8<=n;i+=8){
        __m512d x=_mm512_loadu_pd(a+i);
        __m512d e=n3g_arr_expm512(_mm512_castsi512_pd(
            _mm512_and_si512(_mm512_castpd_si512(x),absmask)),
            NULL);
        __mmask8 pos=_mm512_cmple_pd_mask(zero,x);
        _mm512_storeu_pd(o+i,_mm512_div_pd(
            _mm512_mask_blend_pd(pos,e,one),
            _mm512_add_pd(one,e)));
    }
    if(i<n)n3g_arr_k_sigmoid_impl(o+i,a+i,n-i);
}
N3G_ARR_TARGET(N3G_ARR_TGT_AVX2_FMA)
static void n3g_arr_k_sigmoid_avx2(double* restrict o,
    const double* restrict a,size_t n){
    __m256d absmask=_mm256_castsi256_pd(
        _mm256_set1_epi64x(0x7fffffffffffffffLL));
    __m256d one=_mm256_set1_pd(1.0),zero=_mm256_setzero_pd();
    size_t i=0;
    for(;i+8<=n;i+=8){
        __m256d x0=_mm256_loadu_pd(a+i);
        __m256d x1=_mm256_loadu_pd(a+i+4);
        __m256d e0=n3g_arr_expm256(
            _mm256_and_pd(x0,absmask),NULL);
        __m256d e1=n3g_arr_expm256(
            _mm256_and_pd(x1,absmask),NULL);
        __m256d pos0=_mm256_cmp_pd(x0,zero,_CMP_GE_OQ);
        __m256d pos1=_mm256_cmp_pd(x1,zero,_CMP_GE_OQ);
        _mm256_storeu_pd(o+i,_mm256_div_pd(
            _mm256_blendv_pd(e0,one,pos0),
            _mm256_add_pd(one,e0)));
        _mm256_storeu_pd(o+i+4,_mm256_div_pd(
            _mm256_blendv_pd(e1,one,pos1),
            _mm256_add_pd(one,e1)));
    }
    for(;i+4<=n;i+=4){
        __m256d x=_mm256_loadu_pd(a+i);
        __m256d e=n3g_arr_expm256(
            _mm256_and_pd(x,absmask),NULL);
        __m256d pos=_mm256_cmp_pd(x,zero,_CMP_GE_OQ);
        _mm256_storeu_pd(o+i,_mm256_div_pd(
            _mm256_blendv_pd(e,one,pos),
            _mm256_add_pd(one,e)));
    }
    if(i<n)n3g_arr_k_sigmoid_impl(o+i,a+i,n-i);
}
N3G_ARR_TARGET(N3G_ARR_TGT_AVX512_FMA)
static void n3g_arr_k_tanh_avx512(double* restrict o,
    const double* restrict a,size_t n){
    const __m512i absmask=
        _mm512_set1_epi64(0x7fffffffffffffffLL);
    const __m512i signmask=
        _mm512_set1_epi64((long long)0x8000000000000000ULL);
    __m512d one=_mm512_set1_pd(1.0),two=_mm512_set1_pd(2.0);
    size_t i=0;
    for(;i+16<=n;i+=16){
        __m512d x0=_mm512_loadu_pd(a+i);
        __m512d x1=_mm512_loadu_pd(a+i+8);
        __m512d d0,d1;
        __m512d e0=n3g_arr_expm512(_mm512_mul_pd(two,
            _mm512_castsi512_pd(_mm512_and_si512(
                _mm512_castpd_si512(x0),absmask))),&d0);
        __m512d e1=n3g_arr_expm512(_mm512_mul_pd(two,
            _mm512_castsi512_pd(_mm512_and_si512(
                _mm512_castpd_si512(x1),absmask))),&d1);
        __m512d t0=_mm512_div_pd(d0,_mm512_add_pd(one,e0));
        __m512d t1=_mm512_div_pd(d1,_mm512_add_pd(one,e1));
        _mm512_storeu_pd(o+i,_mm512_castsi512_pd(
            _mm512_xor_si512(_mm512_castpd_si512(t0),
                _mm512_and_si512(_mm512_castpd_si512(x0),
                                 signmask))));
        _mm512_storeu_pd(o+i+8,_mm512_castsi512_pd(
            _mm512_xor_si512(_mm512_castpd_si512(t1),
                _mm512_and_si512(_mm512_castpd_si512(x1),
                                 signmask))));
    }
    for(;i+8<=n;i+=8){
        __m512d x=_mm512_loadu_pd(a+i);
        __m512d d;
        __m512d e=n3g_arr_expm512(_mm512_mul_pd(two,
            _mm512_castsi512_pd(_mm512_and_si512(
                _mm512_castpd_si512(x),absmask))),&d);
        __m512d t=_mm512_div_pd(d,_mm512_add_pd(one,e));
        _mm512_storeu_pd(o+i,_mm512_castsi512_pd(
            _mm512_xor_si512(_mm512_castpd_si512(t),
                _mm512_and_si512(_mm512_castpd_si512(x),
                                 signmask))));
    }
    if(i<n)n3g_arr_k_tanh_impl(o+i,a+i,n-i);
}
N3G_ARR_TARGET(N3G_ARR_TGT_AVX2_FMA)
static void n3g_arr_k_tanh_avx2(double* restrict o,
    const double* restrict a,size_t n){
    __m256d absmask=_mm256_castsi256_pd(
        _mm256_set1_epi64x(0x7fffffffffffffffLL));
    __m256d signmask=_mm256_castsi256_pd(
        _mm256_set1_epi64x((long long)0x8000000000000000ULL));
    __m256d one=_mm256_set1_pd(1.0),two=_mm256_set1_pd(2.0);
    size_t i=0;
    for(;i+8<=n;i+=8){
        __m256d x0=_mm256_loadu_pd(a+i);
        __m256d x1=_mm256_loadu_pd(a+i+4);
        __m256d d0,d1;
        __m256d e0=n3g_arr_expm256(_mm256_mul_pd(two,
            _mm256_and_pd(x0,absmask)),&d0);
        __m256d e1=n3g_arr_expm256(_mm256_mul_pd(two,
            _mm256_and_pd(x1,absmask)),&d1);
        __m256d t0=_mm256_div_pd(d0,_mm256_add_pd(one,e0));
        __m256d t1=_mm256_div_pd(d1,_mm256_add_pd(one,e1));
        _mm256_storeu_pd(o+i,_mm256_xor_pd(t0,
            _mm256_and_pd(x0,signmask)));
        _mm256_storeu_pd(o+i+4,_mm256_xor_pd(t1,
            _mm256_and_pd(x1,signmask)));
    }
    for(;i+4<=n;i+=4){
        __m256d x=_mm256_loadu_pd(a+i);
        __m256d d;
        __m256d e=n3g_arr_expm256(_mm256_mul_pd(two,
            _mm256_and_pd(x,absmask)),&d);
        __m256d t=_mm256_div_pd(d,_mm256_add_pd(one,e));
        _mm256_storeu_pd(o+i,_mm256_xor_pd(t,
            _mm256_and_pd(x,signmask)));
    }
    if(i<n)n3g_arr_k_tanh_impl(o+i,a+i,n-i);
}
#endif /* N3G_ARR_SIMD_CLONES */
static void n3g_arr_k_sigmoid(double* restrict o,
    const double* restrict a,size_t n){
#if N3G_ARR_SIMD_CLONES
    if(n3g_arr_fma_ok()){
        int lvl=n3g_arr_simd_level();
        if(lvl>=2){n3g_arr_k_sigmoid_avx512(o,a,n);return;}
        if(lvl==1){n3g_arr_k_sigmoid_avx2(o,a,n);return;}
        n3g_arr_k_sigmoid_fma(o,a,n);return;
    }
#endif
    n3g_arr_k_sigmoid_base(o,a,n);
}
static void n3g_arr_k_tanh(double* restrict o,
    const double* restrict a,size_t n){
#if N3G_ARR_SIMD_CLONES
    if(n3g_arr_fma_ok()){
        int lvl=n3g_arr_simd_level();
        if(lvl>=2){n3g_arr_k_tanh_avx512(o,a,n);return;}
        if(lvl==1){n3g_arr_k_tanh_avx2(o,a,n);return;}
        n3g_arr_k_tanh_fma(o,a,n);return;
    }
#endif
    n3g_arr_k_tanh_base(o,a,n);
}

/* Finite scan over a fresh output slice (matmul tiles, rowsum,
 * groupby finish): exponent all-ones means inf/nan. The old
 * form OR-accumulated into one scalar flag -- a serial
 * dependency chain that cost ~0.76 ms per 1M elements alone;
 * this form compares in-register and ORs only the 8/4-bit
 * masks (measured ~0.20 ms per 1M, bench/kernel), and the
 * baseline keeps 4 independent accumulators. Exact either
 * way: compare against the exponent mask per element, never
 * OR the exponents together (that would false-positive when
 * different finite exponents OR up to all-ones). */
static int n3g_arr_k_finite_bad_base(const double* o,size_t n){
    unsigned b0=0,b1=0,b2=0,b3=0; size_t i=0;
#if defined(__GNUC__)
    const n3g_arr_u64_alias* u=(const n3g_arr_u64_alias*)o;
    for(;i+4<=n;i+=4){
        b0|=(unsigned)(((u[i]>>52)&0x7ffu)==0x7ffu);
        b1|=(unsigned)(((u[i+1]>>52)&0x7ffu)==0x7ffu);
        b2|=(unsigned)(((u[i+2]>>52)&0x7ffu)==0x7ffu);
        b3|=(unsigned)(((u[i+3]>>52)&0x7ffu)==0x7ffu);
    }
    for(;i<n;++i)b0|=(unsigned)(((u[i]>>52)&0x7ffu)==0x7ffu);
#else
    for(;i<n;++i)b0|=(unsigned)!isfinite(o[i]);
#endif
    return (int)(b0|b1|b2|b3);
}
#if N3G_ARR_SIMD_CLONES
N3G_ARR_TARGET_NOFMA(N3G_ARR_TGT_AVX512)
static int n3g_arr_k_finite_bad_avx512(const double* o,size_t n){
    const __m512i mask=_mm512_set1_epi64(0x7ff0000000000000LL);
    unsigned bad=0; size_t i=0;
    for(;i+32<=n;i+=32){
        bad|=_mm512_cmpeq_epi64_mask(_mm512_and_si512(
            _mm512_loadu_si512(o+i),mask),mask);
        bad|=_mm512_cmpeq_epi64_mask(_mm512_and_si512(
            _mm512_loadu_si512(o+i+8),mask),mask);
        bad|=_mm512_cmpeq_epi64_mask(_mm512_and_si512(
            _mm512_loadu_si512(o+i+16),mask),mask);
        bad|=_mm512_cmpeq_epi64_mask(_mm512_and_si512(
            _mm512_loadu_si512(o+i+24),mask),mask);
    }
    for(;i+8<=n;i+=8)
        bad|=_mm512_cmpeq_epi64_mask(_mm512_and_si512(
            _mm512_loadu_si512(o+i),mask),mask);
    if(i<n)bad|=(unsigned)n3g_arr_k_finite_bad_base(o+i,n-i);
    return bad!=0;
}
N3G_ARR_TARGET_NOFMA(N3G_ARR_TGT_AVX2)
static int n3g_arr_k_finite_bad_avx2(const double* o,size_t n){
    const __m256i mask=_mm256_set1_epi64x(0x7ff0000000000000LL);
    int bad=0; size_t i=0;
    for(;i+16<=n;i+=16){
        bad|=_mm256_movemask_pd(_mm256_castsi256_pd(
            _mm256_cmpeq_epi64(_mm256_and_si256(
                _mm256_loadu_si256((const __m256i*)(o+i)),
                mask),mask)));
        bad|=_mm256_movemask_pd(_mm256_castsi256_pd(
            _mm256_cmpeq_epi64(_mm256_and_si256(
                _mm256_loadu_si256((const __m256i*)(o+i+4)),
                mask),mask)));
        bad|=_mm256_movemask_pd(_mm256_castsi256_pd(
            _mm256_cmpeq_epi64(_mm256_and_si256(
                _mm256_loadu_si256((const __m256i*)(o+i+8)),
                mask),mask)));
        bad|=_mm256_movemask_pd(_mm256_castsi256_pd(
            _mm256_cmpeq_epi64(_mm256_and_si256(
                _mm256_loadu_si256((const __m256i*)(o+i+12)),
                mask),mask)));
    }
    for(;i+4<=n;i+=4)
        bad|=_mm256_movemask_pd(_mm256_castsi256_pd(
            _mm256_cmpeq_epi64(_mm256_and_si256(
                _mm256_loadu_si256((const __m256i*)(o+i)),
                mask),mask)));
    if(i<n)bad|=n3g_arr_k_finite_bad_base(o+i,n-i);
    return bad!=0;
}
#endif /* N3G_ARR_SIMD_CLONES */
static int n3g_arr_k_finite_bad(const double* o,size_t n){
#if N3G_ARR_SIMD_CLONES
    int lvl=n3g_arr_simd_level();
    if(lvl>=2)return n3g_arr_k_finite_bad_avx512(o,n);
    if(lvl==1)return n3g_arr_k_finite_bad_avx2(o,n);
#endif
    return n3g_arr_k_finite_bad_base(o,n);
}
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
/* Persistent worker pool (see header comment). The job lives in
 * static storage, not on the caller stack: a worker that wakes
 * late must never touch a dead frame. Participation is by slot
 * index (only the first `needed` workers take part in a run) and
 * every participant checks in exactly once per generation, so a
 * straggler cannot leak into the next run. */
static pthread_mutex_t n3g_arr_pool_mu=PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t n3g_arr_run_mu=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t n3g_arr_pool_work=PTHREAD_COND_INITIALIZER;
static pthread_cond_t n3g_arr_pool_done=PTHREAD_COND_INITIALIZER;
static N3GArrJob n3g_arr_pool_job;
static unsigned n3g_arr_pool_gen=0;
static int n3g_arr_pool_needed=0;
static int n3g_arr_pool_active=0;
static int n3g_arr_pool_workers=0;
static int n3g_arr_pool_atfork=0;
static void n3g_arr_drain(N3GArrJob* job){
    for(;;){
        size_t block=atomic_fetch_add_explicit(&job->next,1,
                                               memory_order_relaxed);
        if(block>=job->nblocks)break;
        job->work(job->ctx,block);
    }
}
static void* n3g_arr_pool_worker(void* arg){
    long idx=(long)(intptr_t)arg;
    unsigned seen=0;
    pthread_mutex_lock(&n3g_arr_pool_mu);
    for(;;){
        while(n3g_arr_pool_gen==seen)
            pthread_cond_wait(&n3g_arr_pool_work,&n3g_arr_pool_mu);
        seen=n3g_arr_pool_gen;
        if(idx>=n3g_arr_pool_needed)continue;
        pthread_mutex_unlock(&n3g_arr_pool_mu);
        n3g_arr_drain(&n3g_arr_pool_job);
        pthread_mutex_lock(&n3g_arr_pool_mu);
        if(--n3g_arr_pool_active==0)
            pthread_cond_signal(&n3g_arr_pool_done);
    }
    return NULL;
}
/* Forked child: the workers do not exist there. Reset every piece
 * of pool state (the mutexes may have been locked by a thread
 * that vanished) so the child lazily spawns a fresh pool. */
static void n3g_arr_pool_fork_child(void){
    pthread_mutex_init(&n3g_arr_pool_mu,NULL);
    pthread_mutex_init(&n3g_arr_run_mu,NULL);
    pthread_cond_init(&n3g_arr_pool_work,NULL);
    pthread_cond_init(&n3g_arr_pool_done,NULL);
    n3g_arr_pool_gen=0;
    n3g_arr_pool_needed=0;
    n3g_arr_pool_active=0;
    n3g_arr_pool_workers=0;
    n3g_arr_pool_atfork=0;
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
        size_t want=(size_t)(threads-1);
        if(want>nblocks-1)want=nblocks-1;
        /* Serialize runs: the pool holds one job at a time. Pack
         * work functions never re-enter here, so this cannot
         * deadlock; concurrent callers simply queue. */
        pthread_mutex_lock(&n3g_arr_run_mu);
        pthread_mutex_lock(&n3g_arr_pool_mu);
        if(!n3g_arr_pool_atfork){
            pthread_atfork(NULL,NULL,n3g_arr_pool_fork_child);
            n3g_arr_pool_atfork=1;
        }
        while((size_t)n3g_arr_pool_workers<want){
            pthread_t tid;
            pthread_attr_t attr;
            pthread_attr_init(&attr);
            pthread_attr_setstacksize(&attr,256u*1024u);
            int rc=pthread_create(&tid,&attr,n3g_arr_pool_worker,
                (void*)(intptr_t)n3g_arr_pool_workers);
            pthread_attr_destroy(&attr);
            if(rc!=0)break; /* fewer workers: slower, same result */
            pthread_detach(tid);
            ++n3g_arr_pool_workers;
        }
        if(want>(size_t)n3g_arr_pool_workers)
            want=(size_t)n3g_arr_pool_workers;
        n3g_arr_pool_job.work=work;
        n3g_arr_pool_job.ctx=ctx;
        n3g_arr_pool_job.nblocks=nblocks;
        atomic_init(&n3g_arr_pool_job.next,0);
        n3g_arr_pool_needed=(int)want;
        n3g_arr_pool_active=(int)want;
        ++n3g_arr_pool_gen;
        pthread_cond_broadcast(&n3g_arr_pool_work);
        pthread_mutex_unlock(&n3g_arr_pool_mu);
        n3g_arr_drain(&n3g_arr_pool_job);
        pthread_mutex_lock(&n3g_arr_pool_mu);
        while(n3g_arr_pool_active>0)
            pthread_cond_wait(&n3g_arr_pool_done,&n3g_arr_pool_mu);
        pthread_mutex_unlock(&n3g_arr_pool_mu);
        pthread_mutex_unlock(&n3g_arr_run_mu);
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
    int kvalid=c->k-k0; if(kvalid>c->kc)kvalid=c->kc;
    for(int t=0;t<c->mc/c->mr;++t){
        double* tile=dst+(size_t)t*c->kc*c->mr;
        int rvalid=c->m-(i0+t*c->mr);
        if(rvalid>c->mr)rvalid=c->mr;
        if(rvalid<0)rvalid=0;
        const double* rows[8];
        for(int r=0;r<c->mr;++r)
            rows[r]=r<rvalid?c->a+(size_t)(i0+t*c->mr+r)*c->k+k0:NULL;
        for(int kk=0;kk<kvalid;++kk){
            double* row=tile+(size_t)kk*c->mr;
            for(int r=0;r<c->mr;++r)row[r]=rows[r]?rows[r][kk]:0;
        }
        for(int kk=kvalid;kk<c->kc;++kk){
            double* row=tile+(size_t)kk*c->mr;
            for(int r=0;r<c->mr;++r)row[r]=0;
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
                if(valid<0)valid=0;
                memcpy(row,src,(size_t)valid*sizeof(double));
                for(int j=valid;j<c->nr;++j)row[j]=0;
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
/* One k panel of the microkernel (Blocco C): the compute block
 * loops panels outermost so the A panel (mc x kc) and B panel
 * (kc x nc) stay hot in L2 across the tile grid, instead of each
 * tile streaming every panel in turn. Accumulators reload from C
 * between panels (beta): the fma sequence per element is exactly
 * the same k-ascending chain, store/load is exact, so bits are
 * unchanged. The finite check is fused into the epilogue over the
 * accumulator registers (padded lanes accumulate fma(0,0,0)==0 and
 * can never flag; !( |acc| <= DBL_MAX ) also catches the nan an
 * inf + -inf chain produces), replacing the separate tile scan.
 * Returns the bad flag. */
N3G_ARR_TARGET(N3G_ARR_TGT_AVX512_FMA)
static int n3g_arr_mm_kernel512(const double* ap,const double* bp,
    int kc,double* o,int ldc,int mr_valid,int nr_valid,int beta){
    __m512d c00=_mm512_setzero_pd(),c01=_mm512_setzero_pd();
    __m512d c10=_mm512_setzero_pd(),c11=_mm512_setzero_pd();
    __m512d c20=_mm512_setzero_pd(),c21=_mm512_setzero_pd();
    __m512d c30=_mm512_setzero_pd(),c31=_mm512_setzero_pd();
    __m512d c40=_mm512_setzero_pd(),c41=_mm512_setzero_pd();
    __m512d c50=_mm512_setzero_pd(),c51=_mm512_setzero_pd();
    __m512d c60=_mm512_setzero_pd(),c61=_mm512_setzero_pd();
    __m512d c70=_mm512_setzero_pd(),c71=_mm512_setzero_pd();
    if(beta){
        __m512d* accp[8][2]={{&c00,&c01},{&c10,&c11},{&c20,&c21},
            {&c30,&c31},{&c40,&c41},{&c50,&c51},{&c60,&c61},
            {&c70,&c71}};
        for(int r=0;r<mr_valid;++r){
            const double* orow=o+(size_t)r*ldc;
            if(nr_valid>=16){
                *accp[r][0]=_mm512_loadu_pd(orow);
                *accp[r][1]=_mm512_loadu_pd(orow+8);
            }else if(nr_valid>8){
                *accp[r][0]=_mm512_loadu_pd(orow);
                *accp[r][1]=_mm512_maskz_loadu_pd(
                    (__mmask8)((1u<<(nr_valid-8))-1u),orow+8);
            }else{
                *accp[r][0]=_mm512_maskz_loadu_pd(
                    (__mmask8)((1u<<nr_valid)-1u),orow);
            }
        }
    }
    {
        const double* a=ap;
        const double* b=bp;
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
    unsigned bad=0;
    {
        __m512d all[16]={c00,c01,c10,c11,c20,c21,c30,c31,
                         c40,c41,c50,c51,c60,c61,c70,c71};
        for(int i=0;i<16;++i)
            bad|=_mm512_cmp_pd_mask(
                _mm512_castsi512_pd(_mm512_and_si512(
                    _mm512_castpd_si512(all[i]),
                    _mm512_set1_epi64(0x7fffffffffffffffLL))),
                _mm512_set1_pd(DBL_MAX),_CMP_NLE_UQ);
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
    return bad!=0;
}
/* AVX2 microkernel: MR=6 rows x NR=8 cols, 12 ymm accumulators,
 * named variables for the same reason as above. */
N3G_ARR_TARGET(N3G_ARR_TGT_AVX2_FMA)
static int n3g_arr_mm_kernel256(const double* ap,const double* bp,
    int kc,double* o,int ldc,int mr_valid,int nr_valid,int beta){
    __m256d c00=_mm256_setzero_pd(),c01=_mm256_setzero_pd();
    __m256d c10=_mm256_setzero_pd(),c11=_mm256_setzero_pd();
    __m256d c20=_mm256_setzero_pd(),c21=_mm256_setzero_pd();
    __m256d c30=_mm256_setzero_pd(),c31=_mm256_setzero_pd();
    __m256d c40=_mm256_setzero_pd(),c41=_mm256_setzero_pd();
    __m256d c50=_mm256_setzero_pd(),c51=_mm256_setzero_pd();
    if(beta){
        __m256d* accp[6][2]={{&c00,&c01},{&c10,&c11},{&c20,&c21},
            {&c30,&c31},{&c40,&c41},{&c50,&c51}};
        for(int r=0;r<mr_valid;++r){
            const double* orow=o+(size_t)r*ldc;
            if(nr_valid>=8){
                *accp[r][0]=_mm256_loadu_pd(orow);
                *accp[r][1]=_mm256_loadu_pd(orow+4);
            }else{
                double tmp[8]={0,0,0,0,0,0,0,0};
                for(int j=0;j<nr_valid;++j)tmp[j]=orow[j];
                *accp[r][0]=_mm256_loadu_pd(tmp);
                *accp[r][1]=_mm256_loadu_pd(tmp+4);
            }
        }
    }
    {
        const double* a=ap;
        const double* b=bp;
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
    int bad=0;
    {
        __m256d all[12]={c00,c01,c10,c11,c20,c21,
                         c30,c31,c40,c41,c50,c51};
        for(int i=0;i<12;++i)
            bad|=_mm256_movemask_pd(_mm256_cmp_pd(
                _mm256_and_pd(all[i],_mm256_castsi256_pd(
                    _mm256_set1_epi64x(0x7fffffffffffffffLL))),
                _mm256_set1_pd(DBL_MAX),_CMP_NLE_UQ));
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
    return bad!=0;
}
static void n3g_arr_mm_compute_block(void* arg,size_t block){
    N3GArrMmCtx* c=(N3GArrMmCtx*)arg;
    int ic=(int)(block/c->njc), jc=(int)(block%c->njc);
    int i0=ic*c->mc, j0=jc*c->nc;
    int i_valid=c->m-i0; if(i_valid>c->mc)i_valid=c->mc;
    int j_valid=c->n-j0; if(j_valid>c->nc)j_valid=c->nc;
    int lvl=n3g_arr_simd_level();
    int bad=0;
    /* Panels outermost (see kernel comment): A panel ic,pc and
     * B panel jc,pc are reused across the whole tile grid while
     * hot; C tiles reload between panels with identical bits. */
    for(int pc=0;pc<c->npc;++pc){
        for(int t=0;t<c->mc/c->mr;++t){
            int mr_valid=i_valid-t*c->mr;
            if(mr_valid<=0)break;
            if(mr_valid>c->mr)mr_valid=c->mr;
            const double* ap=c->pa+((size_t)ic*c->npc+pc)*c->mc*c->kc
                               +(size_t)t*c->kc*c->mr;
            for(int u=0;u<c->nc/c->nr;++u){
                int nr_valid=j_valid-u*c->nr;
                if(nr_valid<=0)break;
                if(nr_valid>c->nr)nr_valid=c->nr;
                const double* bp=c->pb+((size_t)jc*c->npc+pc)*c->kc*c->nc
                                   +(size_t)u*c->kc*c->nr;
                double* o=c->o+(size_t)(i0+t*c->mr)*c->n+j0+u*c->nr;
                if(lvl>=2)
                    bad|=n3g_arr_mm_kernel512(ap,bp,c->kc,o,c->n,
                        mr_valid,nr_valid,pc>0);
                else
                    bad|=n3g_arr_mm_kernel256(ap,bp,c->kc,o,c->n,
                        mr_valid,nr_valid,pc>0);
            }
        }
    }
    c->bad[block]=(unsigned char)bad;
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
    /* One allocation for both panels, 64-byte aligned (Blocco C):
     * two multi-MB mallocs per matmul meant two mmap/fault/free
     * cycles and only 16-byte alignment for the packed streams;
     * measured 512^3 1-thread min 8.0 -> 5.8 ms on the local
     * EPYC from this change alone (bench/kernel2). */
    char* scratch=(char*)malloc((a_elems+b_elems)*sizeof(double)+64);
    if(!scratch)return 0;
    c.pa=(double*)(((uintptr_t)scratch+63)&~(uintptr_t)63);
    c.pb=c.pa+a_elems;
    int parallel=mac>=N3G_ARR_PAR_MATMUL_FLOPS;
    n3g_arr_run(pack_blocks,parallel,n3g_arr_mm_pack_block,&c);
    size_t blocks=(size_t)c.nic*c.njc;
    n3g_arr_run(blocks,parallel,n3g_arr_mm_compute_block,&c);
    *bad=0;
    for(size_t i=0;i<blocks;++i)if(c.bad[i])*bad=1;
    free(scratch);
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
    /* 64-byte aligned so whole-array vector loads/stores never
     * split cache lines (measured: the AVX-512 elementwise
     * kernel is ~15% slower on 16-byte-aligned malloc buffers,
     * bench/kernel). Over-allocate by 64 bytes and align up
     * inside the malloc block, keeping the base for free():
     * aligned_alloc(64, 8 MiB) instead mmap'd fresh zero pages
     * on every operation in glibc (add_row went bimodal
     * 0.36/4.7 ms), while plain malloc reuses the heap arena
     * for the alternating fresh-output buffers. Portable to
     * MSVC too, no _aligned_malloc/free pairing to get wrong. */
    void* base=malloc(n*sizeof(double)+64u);
    if(!base){*error="out_of_memory";return 0;}
    double* data=(double*)(((uintptr_t)base+63u)&~(uintptr_t)63u);
    N3GArr* a=&n3g_arr_table[slot];
    a->used=1;a->rows=rows;a->cols=cols;a->data=data;a->base=base;
    n3g_arr_live_elems+=n;
    return (int)(a->gen*(unsigned)N3G_ARR_MAX+(unsigned)slot+1u);
}
static void n3g_arr_release(N3GArr* a){
    n3g_arr_live_elems-=(size_t)a->rows*(size_t)a->cols;
    free(a->base);a->data=NULL;a->base=NULL;a->used=0;a->gen++;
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
        ctx->bad[block]=(unsigned char)n3g_arr_k_add(
            ctx->o+lo,ctx->a+lo,ctx->b+lo,hi-lo);break;
    case N3G_ARR_JOB_SUB:
        ctx->bad[block]=(unsigned char)n3g_arr_k_sub(
            ctx->o+lo,ctx->a+lo,ctx->b+lo,hi-lo);break;
    case N3G_ARR_JOB_MUL:
        ctx->bad[block]=(unsigned char)n3g_arr_k_mul(
            ctx->o+lo,ctx->a+lo,ctx->b+lo,hi-lo);break;
    case N3G_ARR_JOB_SCALE:
        ctx->bad[block]=(unsigned char)n3g_arr_k_scale(
            ctx->o+lo,ctx->a+lo,ctx->scalar,hi-lo);break;
    case N3G_ARR_JOB_SHIFT:
        ctx->bad[block]=(unsigned char)n3g_arr_k_shift(
            ctx->o+lo,ctx->a+lo,ctx->scalar,hi-lo);break;
    case N3G_ARR_JOB_RELU:
        n3g_arr_k_relu(ctx->o+lo,ctx->a+lo,hi-lo);break;
    case N3G_ARR_JOB_SIGMOID:
        n3g_arr_k_sigmoid(ctx->o+lo,ctx->a+lo,hi-lo);break;
    case N3G_ARR_JOB_TANH:
        n3g_arr_k_tanh(ctx->o+lo,ctx->a+lo,hi-lo);break;
    case N3G_ARR_JOB_ADD_ROW:
        for(int r=r0;r<r1;++r)
            ctx->bad[block]|=(unsigned char)n3g_arr_k_add(
                ctx->o+(size_t)r*ctx->acols,
                ctx->a+(size_t)r*ctx->acols,ctx->b,
                (size_t)ctx->acols);
        break;
    case N3G_ARR_JOB_MATMUL:
        n3g_arr_k_matmul(ctx->o,ctx->ocols,ctx->a,ctx->acols,ctx->b,
                         r0,r1);
        break;
    case N3G_ARR_JOB_TRANSPOSE: {
        /* Staged 32x32 tiles: read each tile row contiguously
         * into a stack buffer (memcpy), then write each output
         * row contiguously from the buffer. The previous direct
         * tile wrote strided single doubles to DRAM/L3 and read
         * strided too -- 12.0 ms for 1024x1024 at 1 thread,
         * barely better than naive C; staging makes both sides
         * sequential and keeps the transpose itself in L1
         * (measured ~1 ms, bench/kernel). A copy is bit-exact
         * under any tiling, edges included (h/w clip the tile). */
        double buf[32*32];
        for(int r=r0;r<r1;r+=32){
            int h=r+32<r1?32:r1-r;
            for(int c=0;c<ctx->acols;c+=32){
                int w=c+32<ctx->acols?32:ctx->acols-c;
                for(int rr=0;rr<h;++rr)
                    memcpy(buf+rr*32,
                           ctx->a+(size_t)(r+rr)*ctx->acols+c,
                           (size_t)w*sizeof(double));
                for(int cc=0;cc<w;++cc){
                    double* orow=ctx->o+(size_t)(c+cc)*ctx->arows+r;
                    for(int rr=0;rr<h;++rr)orow[rr]=buf[rr*32+cc];
                }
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
                orow[c]=n3g_arr_expm(mx-row[c]);sum+=orow[c];}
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
    /* Zero-initialized: every used slot is overwritten by its block
     * before the fixed-order combine, so bits are unchanged; the
     * initializer makes that provable to -Wmaybe-uninitialized when
     * the executor is inlined (CI GCC). */
    double partials[N3G_ARR_MAX_ELEMS/N3G_ARR_REDUCE_BLOCK]={0};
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
    }else if(data_v.kind==N3G_STRING&&!strcmp(n3g_str_flat_c(data_v.as.str),"pattern")){
        mode=2;
    }else if(data_v.kind==N3G_STRING&&
             !strncmp(n3g_str_flat_c(data_v.as.str),"seq:",4)){
        const char* q=n3g_str_flat_c(data_v.as.str)+4; long long vals[3];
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
            const char* label=n3g_str_flat_c(data_v.as.list->data[i].as.str);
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
        double* partials=(double*)calloc(
            nblocks*(size_t)ocols,sizeof(double));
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
        /* add/sub/mul/scale/shift fuse the overflow check into
         * their kernel (bad[] per block); relu/sigmoid/tanh are
         * bounded. No second scan for any of these. */
        ctx.check_finite=0;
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
        /* add_row fuses its check like add; rowsum still scans
         * its (small) output slice. */
        ctx.check_finite=!strcmp(op,"rowsum");
        ctx.rows_per_block=n3g_arr_rows_per_block(a->rows,a->cols);
        size_t work=(size_t)orows*(size_t)ocols;
        parallel=work>=((!strcmp(op,"softmax_rows")||
                          !strcmp(op,"normalize_rows"))?
                         N3G_ARR_PAR_EXP_ELEMS:N3G_ARR_PAR_ELEMS);
        nblocks=n3g_arr_block_count((size_t)a->rows,
                                    (size_t)ctx.rows_per_block);
    }
    n3g_arr_run(nblocks,parallel,n3g_arr_block,&ctx);
    if(n3g_arr_any_bad(&ctx,nblocks)){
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
        double partials[2*(N3G_ARR_MAX_ELEMS/N3G_ARR_ELEM_BLOCK)]={0};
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
/* ==================================================================
 * PLAN SECTION (Blocco A, std/plan.n3): fused elementwise plan
 * execution on dense f64 buffers, in ONE pass.
 *
 * This is the ONLY plan code in this header and it lives entirely
 * in this marked tail section: no existing kernel, op, or function
 * above is modified. It adds NO public builtin. std/plan.n3 reaches
 * it through two INTERNAL op names of the existing try_arr_op
 * builtin, "plan1_ml" and "plan1_list"; the interposition macro at
 * the end of this section renames n3g_try_arr_op for the code that
 * follows this header (the runtime dispatch) so those two op names
 * land here and every other op forwards to the original function
 * unchanged, byte for byte. A backend without this section (the
 * PE64 pack blob, the array_unavailable stub, a thread worker
 * hitting the pack guard) answers invalid_handle / invalid_op /
 * array_unavailable / thread_unsafe_builtin, and std/plan.n3 then
 * runs its boxed executor: same semantics, boxed speed. That
 * fallback is also what keeps plan_run_list working inside thread
 * workers, where pack builtins are refused by design.
 *
 * Wire format (both ops): try_arr_op(op, inputs, program, nil)
 *   inputs   plan1_ml:   list of array handles, one per plan input
 *            plan1_list: list of flat lists, one per plan input
 *   program  flat list of nums:
 *            [rows, cols, n_in, n_ops, kind_0..kind_{n_in-1},
 *             per op: code, aslot, bslot, k, hi]
 *            kind: 0 full rows*cols, 1 one row of cols broadcast
 *            over rows, 2 one scalar. Slots index the register
 *            file [inputs..., op results...]; bslot -1 means the
 *            constant k is the second operand. Op codes are the
 *            std/plan.n3 catalog codes (1..7 binary, 10/11 scale/
 *            shift, 20..30 unary, 31 clamp with lo=k hi=hi,
 *            32 const k). The program is fully validated here
 *            before any element is touched, because any program
 *            can call try_arr_op with a forged list: bad shapes,
 *            codes, slots, or non-finite constants are the defined
 *            error invalid_argument, never a crash or an OOB read.
 *
 * Result: the usual {ok, value, error} map. On success value is
 * the new result handle (plan1_ml, caller closes it) or the new
 * flat list (plan1_list). Element errors are reported as ok=1
 * with value a detail map {plan_status:"error", error, op_index,
 * element_index, input_index, got_rows, got_cols} because the io
 * result shape drops value on ok=0 and std/plan.n3 needs the
 * indices to rebuild the identical named error + repairs the
 * boxed executor produces. Pack budget errors (too_many_arrays,
 * array_memory_budget, array_too_large, out_of_memory) stay plain
 * ok=0 io errors, exactly as ml_from would report them.
 *
 * Semantics are the boxed executor's: checked arithmetic, never
 * inf/nan, division_by_zero / domain_error / non_finite_result /
 * invalid_data, pow through the same pre-checks as _plan_pow_c,
 * exp underflow below -745.2 is exactly 0. Execution is op by op
 * over cache-sized blocks (see n3g_plan_block): each op computes
 * its whole block with a tight loop, and a scalar rescan with the
 * boxed pre-checks runs only when a result is non-finite or
 * exactly DBL_MAX, the only place plain IEEE arithmetic and the
 * pre-checks can disagree (an overflow rounding back to
 * DBL_MAX). So overflow/domain/div0 errors, including their
 * boundary cases, are the boxed ones. The one declared bit
 * difference from the boxed executor is tanh/sigmoid: they reuse
 * the pack kernels, so their bits are the ml_tanh/ml_sigmoid
 * bits (expm polynomial, within the pack's measured ulp bound of
 * libm, thread/SIMD-invariant by the pack contract) instead of
 * the boxed libm-exp formula -- the same two tanh variants
 * std/numeric.n3 (native delegate) and the boxed loop already
 * had. Every other op is bit-identical to the boxed executor on
 * the same platform/libm (IEEE-exact ops, scalar libm
 * exp/log/log10/pow/sqrt). Input elements must be finite nums:
 * dense pack buffers guarantee it by invariant, boxed list
 * elements are checked during conversion.
 *
 * Determinism: work is split into disjoint contiguous element
 * blocks through n3g_arr_run; every output element is computed
 * by the identical expression whatever the thread count,
 * scheduling, or SIMD level (pack kernels are bit-identical
 * across their clones, the manual loops are IEEE-exact ops the
 * compiler may vectorize without changing a lane's result, and
 * FP contraction is off under Clang via the header pragma).
 * Error reporting is the row-major first failure at any thread
 * count: each input/op records its first failing element in the
 * block and the reported error is the minimum (element, op)
 * over all of them and all blocks, which is exactly the boxed
 * precedence (an op error on element i beats invalid_data on
 * element i+1; invalid_data on element i beats its own ops; a
 * spurious failure on an element an earlier op already failed
 * loses the tie to that earlier op). No partial output is
 * returned (the fresh result buffer/list is released / dropped,
 * inputs are never mutated).
 * ================================================================== */
typedef struct {
    int code, aslot, bslot;
    double k, hi;
} N3GPlanOp;
typedef struct {
    size_t elem;
    int op;         /* -1 for invalid_data on an input */
    int input;      /* input index for invalid_data, else -1 */
    const char* error;
} N3GPlanErr;
typedef struct {
    const double* dense[16];
    const N3GValue* boxed[16];
    int kind[16];
    int n_in, n_ops, rows, cols;
    size_t elems, block_elems;
    N3GPlanOp ops[256];
    double* out_dense;      /* plan1_ml result buffer */
    N3GValue* out_boxed;    /* plan1_list result elements */
    N3GPlanErr errs[N3G_ARR_MAX_BLOCKS];
} N3GPlanCtx;

static int n3g_plan_prog_int(const N3GValue* p, size_t i,
                             int lo, int hi, int* out){
    if(p[i].kind!=N3G_NUMBER)return 0;
    double d=p[i].as.number;
    if(!isfinite(d)||floor(d)!=d||d<lo||d>hi)return 0;
    *out=(int)d;
    return 1;
}
static int n3g_plan_prog_num(const N3GValue* p, size_t i,
                             double* out){
    if(p[i].kind!=N3G_NUMBER||!isfinite(p[i].as.number))return 0;
    *out=p[i].as.number;
    return 1;
}
/* Decode + validate the flat program list into ctx (inputs and
 * output are filled by the caller). Returns 1 on success. */
static int n3g_plan_decode(N3GValue prog_v, N3GPlanCtx* ctx){
    if(prog_v.kind!=N3G_LIST)return 0;
    const N3GValue* p=prog_v.as.list->data;
    size_t len=prog_v.as.list->len;
    if(len<4)return 0;
    int rows, cols, n_in, n_ops;
    if(!n3g_plan_prog_int(p,0,1,N3G_ARR_MAX_DIM,&rows))return 0;
    if(!n3g_plan_prog_int(p,1,1,N3G_ARR_MAX_DIM,&cols))return 0;
    if(!n3g_plan_prog_int(p,2,0,16,&n_in))return 0;
    if(!n3g_plan_prog_int(p,3,1,256,&n_ops))return 0;
    if((size_t)rows*(size_t)cols>N3G_ARR_MAX_ELEMS)return 0;
    if(len!=4u+(size_t)n_in+5u*(size_t)n_ops)return 0;
    ctx->rows=rows; ctx->cols=cols;
    ctx->n_in=n_in; ctx->n_ops=n_ops;
    ctx->elems=(size_t)rows*(size_t)cols;
    for(int j=0;j<n_in;++j)
        if(!n3g_plan_prog_int(p,4u+(size_t)j,0,2,&ctx->kind[j]))
            return 0;
    for(int t=0;t<n_ops;++t){
        size_t at=4u+(size_t)n_in+5u*(size_t)t;
        N3GPlanOp* o=&ctx->ops[t];
        if(!n3g_plan_prog_int(p,at,1,32,&o->code))return 0;
        int code=o->code;
        if(!((code>=1&&code<=7)||code==10||code==11||
             (code>=20&&code<=32)))
            return 0;
        /* Operand slots may only name inputs or earlier ops. A
         * const op reads no operand; its aslot is still bounded
         * so the register file index is always in range. */
        int slot_hi=n_in+t; /* exclusive bound for real operands */
        if(!n3g_plan_prog_int(p,at+1,0,16+256,&o->aslot))return 0;
        if(code==32){
            if(o->aslot>slot_hi)return 0;
        }else if(o->aslot>=slot_hi)return 0;
        if(!n3g_plan_prog_int(p,at+2,-1,16+256,&o->bslot))return 0;
        if(o->bslot>=slot_hi)return 0;
        if(!n3g_plan_prog_num(p,at+3,&o->k))return 0;
        if(!n3g_plan_prog_num(p,at+4,&o->hi))return 0;
        if(code==31&&o->k>o->hi)return 0; /* clamp lo <= hi */
    }
    return 1;
}

/* pow with the boxed executor's pre-checks (_plan_pow_c). */
static double n3g_plan_pow(double x, double y, const char** err){
    if(x==0){
        if(y<0){*err="division_by_zero";return 0;}
        if(y==0)return 1;
        return 0;
    }
    if(x<0&&y!=floor(y)){*err="domain_error";return 0;}
    double lx=log(fabs(x));
    if(lx>0){
        if(y>709.782712893384/lx){*err="non_finite_result";return 0;}
        if(y<-745.2/lx)return 0;
    }
    if(lx<0){
        if(y<709.782712893384/lx){*err="non_finite_result";return 0;}
        if(y>-745.2/lx)return 0;
    }
    return pow(x,y);
}

/* Record a candidate first error for this block, keeping the
 * row-major minimum: smallest element, then smallest op index
 * (invalid_data carries op -1, so it beats an op error on the
 * same element, matching the boxed precedence). */
static void n3g_plan_record(N3GPlanCtx* ctx, size_t block,
                            size_t elem, int op, int input,
                            const char* error){
    N3GPlanErr* e=&ctx->errs[block];
    if(!e->error||elem<e->elem||
       (elem==e->elem&&op<e->op)){
        e->elem=elem; e->op=op; e->input=input; e->error=error;
    }
}

/* The boxed executor's per-element checked arithmetic for one
 * op, verbatim. Used by the scalar pow loop and by the error
 * rescan below; the hot path computes whole blocks op by op
 * and only rescans when a result is non-finite or exactly
 * DBL_MAX, which is the only place the boxed pre-checks and
 * plain IEEE arithmetic can disagree (an overflow that rounds
 * back to DBL_MAX instead of inf). */
static double n3g_plan_elem(const N3GPlanOp* o, double x,
                            double y, const char** err){
    const double maxf=DBL_MAX;
    double r=0;
    switch(o->code){
    case 1: case 11:
        if((x>0&&y>0&&x>maxf-y)||(x<0&&y<0&&x<(0-maxf)-y))
            *err="non_finite_result";
        else r=x+y;
        break;
    case 3: case 10:
        if(fabs(x)>1&&fabs(y)>maxf/fabs(x))
            *err="non_finite_result";
        else r=x*y;
        break;
    case 2:
        if((x>0&&y<0&&x>maxf+y)||(x<0&&y>0&&x<(0-maxf)+y))
            *err="non_finite_result";
        else r=x-y;
        break;
    case 31:
        r=x;
        if(r<y)r=y;
        if(r>o->hi)r=o->hi;
        break;
    case 25:
        if(x>20)r=1;
        else if(x<-20)r=-1;
        else{
            double e=exp(2*x);
            r=(e-1)/(e+1);
        }
        break;
    case 26:
        if(x>=0)r=1/(1+exp(0-x));
        else{
            double e=exp(x);
            r=e/(1+e);
        }
        break;
    case 20:
        if(fabs(x)>1&&fabs(x)>maxf/fabs(x))
            *err="non_finite_result";
        else r=x*x;
        break;
    case 30: r=x>0?x:0; break;
    case 27: r=fabs(x); break;
    case 28: r=0-x; break;
    case 6: r=x<y?x:y; break;
    case 7: r=x>y?x:y; break;
    case 4:
        if(y==0)*err="division_by_zero";
        else if(fabs(y)<1&&fabs(x)>maxf*fabs(y))
            *err="non_finite_result";
        else r=x/y;
        break;
    case 29:
        if(x==0)*err="division_by_zero";
        else if(fabs(x)<1/maxf)*err="non_finite_result";
        else r=1/x;
        break;
    case 21:
        if(x<0)*err="domain_error";
        else r=sqrt(x);
        break;
    case 22:
        if(x>709.782712893384)*err="non_finite_result";
        else if(x<-745.2)r=0;
        else r=exp(x);
        break;
    case 23:
        if(x<=0)*err="domain_error";
        else r=log(x);
        break;
    case 24:
        if(x<=0)*err="domain_error";
        else r=log10(x);
        break;
    case 5: r=n3g_plan_pow(x,y,err); break;
    case 32: r=y; break;
    default: *err="invalid_argument"; break;
    }
    if(!*err&&!isfinite(r))*err="non_finite_result";
    return r;
}

/* After an op computed a whole block, check whether any result
 * needs the exact scalar rescan (non-finite, or exactly
 * DBL_MAX where an overflow may have rounded back). Bounded
 * ops (tanh/sigmoid/relu/clamp/min/max/abs/neg/const) skip the
 * scan: given finite inputs they cannot fail, and given a
 * non-finite input from an earlier failing op their spurious
 * failure would lose the (element, op) minimum to that earlier
 * error anyway. The rescan records this op's first exact
 * failure, if any. Later ops still run on the block: a later
 * op can fail on a smaller element than an earlier op, and the
 * reported error is the minimum over all of them, which is
 * exactly the boxed executor's row-major first failure. */
static void n3g_plan_op_check(N3GPlanCtx* ctx, size_t block,
                              size_t lo, size_t m, int t,
                              const double* a_buf,
                              const double* b_buf,
                              const double* o_buf){
    const N3GPlanOp* o=&ctx->ops[t];
    switch(o->code){
    case 25: case 26: case 30: case 31: case 6: case 7:
    case 27: case 28: case 32:
        return;
    default:
        break;
    }
    int trigger=0;
    for(size_t i=0;i<m;++i){
        double r=o_buf[i];
        if(!isfinite(r)||fabs(r)==DBL_MAX){trigger=1;break;}
    }
    if(!trigger)return;
    for(size_t i=0;i<m;++i){
        const char* err=NULL;
        double y=b_buf?b_buf[i]:o->k;
        (void)n3g_plan_elem(o,a_buf[i],y,&err);
        if(err){
            n3g_plan_record(ctx,block,lo+i,t,-1,err);
            return;
        }
    }
}

/* One block, op by op over scratch buffers (one buffer per
 * register slot, sized to the block, freed on exit; concurrent
 * blocks are the worker threads, so live scratch is bounded by
 * threads x block, not by shape). This is what makes the pass
 * throughput-class: each op is a tight loop the compiler or
 * the pack's SIMD clones can vectorize (add/sub/mul/scale/
 * shift/relu/tanh/sigmoid reuse the pack kernels, so plan
 * tanh/sigmoid bits are the pack ml_tanh/ml_sigmoid bits),
 * while the element-major interpreter it replaces paid a
 * dispatch per op per element. The only intermediates are
 * these block scratch buffers in cache; no array, list, or
 * handle is created for any op. */
static void n3g_plan_block(void* arg, size_t block){
    N3GPlanCtx* ctx=(N3GPlanCtx*)arg;
    size_t lo=block*ctx->block_elems;
    size_t hi=lo+ctx->block_elems;
    if(hi>ctx->elems)hi=ctx->elems;
    size_t m=hi-lo;
    int n_slots=ctx->n_in+ctx->n_ops;
    double* scratch=(double*)malloc(
        (size_t)n_slots*m*sizeof(double));
    if(!scratch){
        n3g_plan_record(ctx,block,lo,-1,-1,"out_of_memory");
        return;
    }
    double* buf[16+256];
    for(int s=0;s<n_slots;++s)buf[s]=scratch+(size_t)s*m;
    size_t col0=ctx->cols>0?lo%(size_t)ctx->cols:0;
    /* Materialize inputs into their slot buffers. A full dense
     * input is read in place; row/scalar inputs are expanded
     * over the block; boxed inputs are converted with the
     * finite-num check, first invalid element per input
     * recorded (and zeroed so later ops stay defined). */
    for(int j=0;j<ctx->n_in;++j){
        if(ctx->boxed[j]){
            const N3GValue* src=ctx->boxed[j];
            size_t col=col0;
            int recorded=0;
            for(size_t i=0;i<m;++i){
                size_t pos=ctx->kind[j]==0?lo+i:
                           ctx->kind[j]==1?col:0;
                N3GValue v=src[pos];
                if(v.kind!=N3G_NUMBER||!isfinite(v.as.number)){
                    buf[j][i]=0;
                    if(!recorded){
                        recorded=1;
                        n3g_plan_record(ctx,block,lo+i,-1,j,
                                        "invalid_data");
                    }
                }else{
                    buf[j][i]=v.as.number;
                }
                if(++col==(size_t)ctx->cols)col=0;
            }
        }else if(ctx->kind[j]==0){
            buf[j]=(double*)(ctx->dense[j]+lo);
        }else if(ctx->kind[j]==1){
            size_t done=0, col=col0;
            while(done<m){
                size_t take=(size_t)ctx->cols-col;
                if(take>m-done)take=m-done;
                memcpy(buf[j]+done,ctx->dense[j]+col,
                       take*sizeof(double));
                done+=take;
                col=0;
            }
        }else{
            for(size_t i=0;i<m;++i)buf[j][i]=ctx->dense[j][0];
        }
    }
    for(int t=0;t<ctx->n_ops;++t){
        const N3GPlanOp* o=&ctx->ops[t];
        double* restrict out=buf[ctx->n_in+t];
        const double* restrict a=buf[o->aslot];
        const double* restrict b=
            o->bslot>=0?buf[o->bslot]:NULL;
        double k=o->k;
        switch(o->code){
        case 1:
            if(b)(void)n3g_arr_k_add(out,a,b,m);
            else (void)n3g_arr_k_shift(out,a,k,m);
            break;
        case 2:
            if(b)(void)n3g_arr_k_sub(out,a,b,m);
            else (void)n3g_arr_k_shift(out,a,0-k,m);
            break;
        case 3:
            if(b)(void)n3g_arr_k_mul(out,a,b,m);
            else (void)n3g_arr_k_scale(out,a,k,m);
            break;
        case 10: (void)n3g_arr_k_scale(out,a,k,m); break;
        case 11: (void)n3g_arr_k_shift(out,a,k,m); break;
        case 30: n3g_arr_k_relu(out,a,m); break;
        case 25: n3g_arr_k_tanh(out,a,m); break;
        case 26: n3g_arr_k_sigmoid(out,a,m); break;
        case 31:
            for(size_t i=0;i<m;++i){
                double x=a[i];
                out[i]=x<k?k:x>o->hi?o->hi:x;
            }
            break;
        case 6:
            if(b){for(size_t i=0;i<m;++i)
                out[i]=a[i]<b[i]?a[i]:b[i];}
            else{for(size_t i=0;i<m;++i)
                out[i]=a[i]<k?a[i]:k;}
            break;
        case 7:
            if(b){for(size_t i=0;i<m;++i)
                out[i]=a[i]>b[i]?a[i]:b[i];}
            else{for(size_t i=0;i<m;++i)
                out[i]=a[i]>k?a[i]:k;}
            break;
        case 20:
            for(size_t i=0;i<m;++i)out[i]=a[i]*a[i];
            break;
        case 27:
            for(size_t i=0;i<m;++i)out[i]=fabs(a[i]);
            break;
        case 28:
            for(size_t i=0;i<m;++i)out[i]=0-a[i];
            break;
        case 4:
            if(b){for(size_t i=0;i<m;++i)out[i]=a[i]/b[i];}
            else{for(size_t i=0;i<m;++i)out[i]=a[i]/k;}
            break;
        case 29:
            for(size_t i=0;i<m;++i)out[i]=1/a[i];
            break;
        case 21:
            for(size_t i=0;i<m;++i)out[i]=sqrt(a[i]);
            break;
        case 22:
            for(size_t i=0;i<m;++i)out[i]=exp(a[i]);
            break;
        case 23:
            for(size_t i=0;i<m;++i)out[i]=log(a[i]);
            break;
        case 24:
            for(size_t i=0;i<m;++i)out[i]=log10(a[i]);
            break;
        case 5: {
            /* pow stays scalar and exact, recording its first
             * failure directly; failed elements become 0 so
             * later ops stay defined. */
            int recorded=0;
            for(size_t i=0;i<m;++i){
                const char* err=NULL;
                double y=b?b[i]:k;
                double r=n3g_plan_elem(o,a[i],y,&err);
                if(err){
                    out[i]=0;
                    if(!recorded){
                        recorded=1;
                        n3g_plan_record(ctx,block,lo+i,t,-1,err);
                    }
                }else{
                    out[i]=r;
                }
            }
            break;
        }
        case 32:
            for(size_t i=0;i<m;++i)out[i]=k;
            break;
        default:
            for(size_t i=0;i<m;++i)out[i]=0;
            n3g_plan_record(ctx,block,lo,t,-1,
                            "invalid_argument");
            break;
        }
        if(o->code!=5)
            n3g_plan_op_check(ctx,block,lo,m,t,a,b,out);
    }
    const double* result=buf[n_slots-1];
    if(ctx->out_boxed){
        for(size_t i=0;i<m;++i){
            N3GValue v=n3g_nil();
            v.kind=N3G_NUMBER;
            v.as.number=result[i];
            ctx->out_boxed[lo+i]=v;
        }
    }else{
        memcpy(ctx->out_dense+lo,result,m*sizeof(double));
    }
    free(scratch);
}

/* Run all blocks; returns the first error (row-major minimum
 * element) or NULL on success. */
static const N3GPlanErr* n3g_plan_run(N3GPlanCtx* ctx){
    int n_slots=ctx->n_in+ctx->n_ops;
    size_t block_elems=8192;
    while(block_elems>512&&
          (size_t)n_slots*block_elems>32768)
        block_elems/=2;
    if(ctx->elems<block_elems)block_elems=ctx->elems;
    size_t nblocks=n3g_arr_block_count(ctx->elems,block_elems);
    if(nblocks>N3G_ARR_MAX_BLOCKS){
        block_elems=n3g_arr_block_count(ctx->elems,
                                        N3G_ARR_MAX_BLOCKS);
        nblocks=n3g_arr_block_count(ctx->elems,block_elems);
    }
    ctx->block_elems=block_elems;
    for(size_t i=0;i<nblocks;++i)ctx->errs[i].error=NULL;
    n3g_arr_run(nblocks,ctx->elems>=N3G_ARR_PAR_EXP_ELEMS,
                n3g_plan_block,ctx);
    const N3GPlanErr* first=NULL;
    for(size_t i=0;i<nblocks;++i){
        if(!ctx->errs[i].error)continue;
        if(!first||ctx->errs[i].elem<first->elem||
           (ctx->errs[i].elem==first->elem&&
            ctx->errs[i].op<first->op))
            first=&ctx->errs[i];
    }
    return first;
}

static N3GValue n3g_plan_error_detail(const char* error,
                                      int op_index, size_t elem,
                                      int input_index,
                                      int got_rows, int got_cols){
    N3GValue m=n3g_map_cap(8);
    n3g_set(m,n3g_str("plan_status"),n3g_str("error"));
    n3g_set(m,n3g_str("error"),n3g_str(error));
    n3g_set(m,n3g_str("op_index"),n3g_num((double)op_index));
    n3g_set(m,n3g_str("element_index"),n3g_num((double)elem));
    n3g_set(m,n3g_str("input_index"),n3g_num((double)input_index));
    n3g_set(m,n3g_str("got_rows"),n3g_num((double)got_rows));
    n3g_set(m,n3g_str("got_cols"),n3g_num((double)got_cols));
    return n3g_io_result(1,m,NULL);
}

/* The plan1_* entry point. inputs/program per the wire format
 * above; scalar is ignored (pass nil). */
static N3GValue n3g_plan_try_arr_op(const char* op, N3GValue a_v,
                                    N3GValue b_v,
                                    N3GValue scalar_v){
    int want_ml=!strcmp(op,"plan1_ml");
    int want_list=!strcmp(op,"plan1_list");
    if(!want_ml&&!want_list)
        return n3g_try_arr_op(op,a_v,b_v,scalar_v);
    (void)scalar_v;
    N3GPlanCtx ctx;
    /* Only the pointer/kind arrays need clearing (decode fills
     * the rest, n3g_plan_run clears the per-block errors it
     * uses); a full memset would zero ~32 KB of ops/errs arrays
     * on every call, small plans included. */
    memset(ctx.dense,0,sizeof(ctx.dense));
    memset(ctx.boxed,0,sizeof(ctx.boxed));
    memset(ctx.kind,0,sizeof(ctx.kind));
    ctx.out_dense=NULL;
    ctx.out_boxed=NULL;
    if(!n3g_plan_decode(b_v,&ctx))
        return n3g_io_result(0,n3g_nil(),"invalid_argument");
    if(a_v.kind!=N3G_LIST||
       a_v.as.list->len!=(size_t)ctx.n_in)
        return n3g_io_result(0,n3g_nil(),"invalid_argument");
    for(int j=0;j<ctx.n_in;++j){
        N3GValue in=a_v.as.list->data[j];
        int want_rows=ctx.rows, want_cols=ctx.cols;
        if(ctx.kind[j]==1)want_rows=1;
        if(ctx.kind[j]==2){want_rows=1;want_cols=1;}
        if(want_ml){
            N3GArr* arr=n3g_arr_slot(in);
            if(!arr)
                return n3g_plan_error_detail("invalid_handle",
                                             -1,0,j,0,0);
            if(arr->rows!=want_rows||arr->cols!=want_cols)
                return n3g_plan_error_detail(
                    "dimension_mismatch",-1,0,j,
                    arr->rows,arr->cols);
            ctx.dense[j]=arr->data;
        }else{
            size_t want=(size_t)want_rows*(size_t)want_cols;
            if(in.kind!=N3G_LIST||in.as.list->len!=want)
                return n3g_plan_error_detail(
                    "dimension_mismatch",-1,0,j,
                    in.kind==N3G_LIST?1:0,
                    in.kind==N3G_LIST?(int)in.as.list->len:0);
            ctx.boxed[j]=in.as.list->data;
        }
    }
    if(want_ml){
        const char* error=NULL;
        int handle=n3g_arr_new(ctx.rows,ctx.cols,&error);
        if(!handle)return n3g_io_result(0,n3g_nil(),error);
        N3GArr* out=n3g_arr_slot(n3g_num((double)handle));
        ctx.out_dense=out->data;
        const N3GPlanErr* err=n3g_plan_run(&ctx);
        if(err){
            N3GValue detail=n3g_plan_error_detail(
                err->error,err->op,err->elem,err->input,0,0);
            n3g_arr_release(out);
            return detail;
        }
        return n3g_arr_result_handle(handle);
    }
    /* plan1_list: the language list cap is 1,000,000 elements;
     * std/plan.n3 keeps larger outputs on the boxed executor so
     * its behavior there is unchanged. A forged direct call past
     * the cap is a defined error, not a truncated list. */
    if(ctx.elems>1000000u)
        return n3g_io_result(0,n3g_nil(),"invalid_argument");
    N3GValue out=n3g_list_cap(ctx.elems);
    out.as.list->len=ctx.elems;
    ctx.out_boxed=out.as.list->data;
    const N3GPlanErr* err=n3g_plan_run(&ctx);
    if(err)
        return n3g_plan_error_detail(err->error,err->op,
                                     err->elem,err->input,0,0);
    return n3g_io_result(1,out,NULL);
}
/* Interposition, the whole trick of this section: from here on,
 * the identifier n3g_try_arr_op (the runtime dispatch below this
 * header, and any later reference in the TU) resolves to the
 * plan-aware wrapper, which forwards every non-plan op to the
 * original function defined above. The wrapper's own body was
 * compiled before this macro existed, so its forwarding call
 * still names the original. Signature is identical, so no call
 * site changes and no public builtin is added. */
#define n3g_try_arr_op n3g_plan_try_arr_op
/* ================= END PLAN SECTION (Blocco A) ================= */
#if defined(__clang__)
#pragma STDC FP_CONTRACT ON
#endif
#endif
