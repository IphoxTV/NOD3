/* NOD3 General runtime v0.1 (C11). Dynamic values, scoped program lifetime.
   This is deliberately separate from the numerical graph runtime; both live
   in the same compiler distribution. No platform-specific dependencies. */
#ifndef NOD3_GENERAL_RUNTIME_H
#define NOD3_GENERAL_RUNTIME_H
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1 /* flock/LOCK_* (sys/file.h) and ESHUTDOWN are
                              BSD/Darwin extensions: _POSIX_C_SOURCE alone
                              hides them on macOS (CI #18) */
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1 /* ignored on Darwin; keeps strict-libc syntax
                             checks of the Apple branch complete */
#endif
#elif !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* clock_gettime, setenv, nanosleep, kill;
                                   wasi-libc also hides setenv/unsetenv
                                   without it (found M13 blocco 3 by
                                   actually running tests/wasm_parity.py
                                   with wasi-sdk: every case failed to
                                   build before this fix) */
#if (defined(__linux__) || defined(__wasi__)) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE 1
#endif
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdarg.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#if defined(_WIN32)
#include <winsock2.h> /* before windows.h: M10 TCP client */
#include <ws2tcpip.h>
#if defined(_MSC_VER)
#pragma comment(lib, "ws2_32.lib")
#endif
#include <io.h>
#include <fcntl.h>
#include <share.h>
#include <sys/stat.h>
#include <windows.h>
#include <process.h>
#elif defined(__wasi__)
/* M11 WebAssembly/WASI (wasi-libc): core language, data stdlib, file
 * I/O under preopened directories, env, clock and sleep work.
 * Process spawning, sockets and file locking do not exist in WASI
 * preview 1: try_run, the try_tcp builtins and the file lock return
 * defined errors process_unsupported/network_unsupported/
 * lock_unsupported (docs/TARGETS.md), never a hang or a trap. */
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <dirent.h>
#include <time.h>
#else
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <dirent.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h> /* M10 TCP client */
#include <sys/select.h>
#include <sys/time.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h> /* TCP_NODELAY (SUPERARE2 blocco 3) */
#include <time.h>
#endif


/* CI #21: the runtime is one header in every generated TU. Marking the
 * large cold functions noinline stops MSVC /O2 from inlining the whole
 * builtin dispatch (and every try/tcp body behind it) at each call
 * site, which made compiling a generated program with several builtin
 * calls in loops (std/sort.n3) exceed the CI timeout on Windows while
 * execution itself took milliseconds. Small hot helpers stay inline. */
#if defined(_MSC_VER)
#pragma warning(disable:4505) /* unreferenced static runtime helpers:
                                 the header ships the whole runtime in
                                 every TU; unused parts are expected */
#define N3G_COLD __declspec(noinline) static
#define N3G_COLD_NORETURN __declspec(noinline,noreturn) static
#elif defined(__GNUC__) || defined(__clang__)
#define N3G_COLD static __attribute__((noinline,unused))
#define N3G_COLD_NORETURN static __attribute__((noinline,unused,noreturn))
#else
#define N3G_COLD static
#define N3G_COLD_NORETURN _Noreturn static
#endif
/* Perf4: the small helpers on every call/index/statement path
 * (frame enter/leave, ticks, kind checks, list get, int pair ops)
 * must inline even where the C compiler's heuristics would keep a
 * call: measured on closure dispatch (10M indirect calls) the
 * out-of-line enter_roots/return_fast pair was ~40% of the runtime,
 * and matmul's inner loads paid the same for n3g_get_i. Semantics
 * are unchanged; only the inlining decision is forced. Cold/large
 * helpers keep N3G_COLD above so compile time stays bounded. */
#if defined(_MSC_VER)
#define N3G_HOT static __forceinline
#elif defined(__GNUC__) || defined(__clang__)
#define N3G_HOT static inline __attribute__((always_inline))
#else
#define N3G_HOT static inline
#endif
/* Branch hint for hot fast paths: without it GCC lays the
 * list_get_i fast return out as a cold split and the closure
 * env-capture load doubles (262 vs 124 ms CPU, 10M calls,
 * measured 2026-12-14); MSVC has no equivalent, plain test. */
#if defined(__GNUC__) || defined(__clang__)
#define N3G_LIKELY(x) __builtin_expect(!!(x),1)
#else
#define N3G_LIKELY(x) (x)
#endif
/* ---- Thread pack support (docs/thread.md) --------------------------
 * Defined only when the frontend saw try_thread_* and emitted
 * NOD3_PACK_THREAD: programs without threads compile the exact
 * pre-thread runtime (no TLS, no locks, no extra link). With the
 * pack, per-thread execution state (frames, call depth, statement
 * tick, literal cache) is TLS, the allocator registry and the
 * string-hash cache write are mutex-guarded, and the collector is
 * paused while any worker is alive (see nod3_pack_thread.h for the
 * declared semantics: values cross thread boundaries by deep copy,
 * nothing is freed while a worker can hold it unrooted). */
#if defined(NOD3_PACK_THREAD)
#include <setjmp.h>
#if defined(_WIN32)
#define N3G_TLS __declspec(thread)
#else
#define N3G_TLS _Thread_local
#endif
#if defined(_WIN32)
typedef SRWLOCK N3GMutex;
#define N3G_MUTEX_INIT SRWLOCK_INIT
static inline void n3g_mutex_lock(N3GMutex* m){AcquireSRWLockExclusive(m);}
static inline void n3g_mutex_unlock(N3GMutex* m){ReleaseSRWLockExclusive(m);}
static inline int n3g_atomic_load(const volatile int* p){
    return (int)InterlockedCompareExchange((volatile LONG*)p,0,0);}
static inline void n3g_atomic_store(volatile int* p,int v){
    InterlockedExchange((volatile LONG*)p,(LONG)v);}
static inline int n3g_atomic_add(volatile int* p,int v){
    return (int)InterlockedExchangeAdd((volatile LONG*)p,(LONG)v);}
#elif defined(__wasi__)
/* No OS threads in WASI preview 1: pack builtins return
 * thread_unavailable, locks are no-ops (single thread). */
typedef int N3GMutex;
#define N3G_MUTEX_INIT 0
static inline void n3g_mutex_lock(N3GMutex* m){(void)m;}
static inline void n3g_mutex_unlock(N3GMutex* m){(void)m;}
static inline int n3g_atomic_load(const volatile int* p){
    return __atomic_load_n(p,__ATOMIC_ACQUIRE);}
static inline void n3g_atomic_store(volatile int* p,int v){
    __atomic_store_n(p,v,__ATOMIC_RELEASE);}
static inline int n3g_atomic_add(volatile int* p,int v){
    return __atomic_fetch_add(p,v,__ATOMIC_ACQ_REL);}
#else
#include <pthread.h>
typedef pthread_mutex_t N3GMutex;
#define N3G_MUTEX_INIT PTHREAD_MUTEX_INITIALIZER
static inline void n3g_mutex_lock(N3GMutex* m){pthread_mutex_lock(m);}
static inline void n3g_mutex_unlock(N3GMutex* m){pthread_mutex_unlock(m);}
static inline int n3g_atomic_load(const volatile int* p){
    return __atomic_load_n(p,__ATOMIC_ACQUIRE);}
static inline void n3g_atomic_store(volatile int* p,int v){
    __atomic_store_n(p,v,__ATOMIC_RELEASE);}
static inline int n3g_atomic_add(volatile int* p,int v){
    return __atomic_fetch_add(p,v,__ATOMIC_ACQ_REL);}
#endif
static N3GMutex n3g_alloc_mutex=N3G_MUTEX_INIT;
static N3GMutex n3g_hash_mutex=N3G_MUTEX_INIT;
static N3GMutex n3g_print_mutex=N3G_MUTEX_INIT;
/* Lock depth per mutex, so n3g_error can release what this thread
 * holds before longjmp-ing to the worker trampoline. */
static N3G_TLS int n3g_alloc_lock_depth=0;
static N3G_TLS int n3g_hash_lock_depth=0;
static N3G_TLS int n3g_print_lock_depth=0;
static inline void n3g_alloc_lock(void){
    n3g_mutex_lock(&n3g_alloc_mutex);n3g_alloc_lock_depth++;}
static inline void n3g_alloc_unlock(void){
    n3g_alloc_lock_depth--;n3g_mutex_unlock(&n3g_alloc_mutex);}
/* Worker error capture + cooperative cancellation (pack sets these
 * in the worker thread; the main thread leaves them NULL/0). */
static N3G_TLS jmp_buf* n3g_error_jump=NULL;
static N3G_TLS char n3g_error_message[512];
static N3G_TLS volatile int* n3g_cancel_flag=NULL;
static N3G_TLS int n3g_in_worker=0;
/* Main-thread confinement for the capability packs (https/sqlite/
 * graphics/array, docs/thread.md): their process-global tables,
 * lazy library loads and caches are only ever touched from the
 * main thread, because every pack builtin returns the defined
 * thread_unsafe_builtin error inside a worker. Main may therefore
 * call a pack while workers are alive -- including the first,
 * lazy-initializing call -- since workers can never race that
 * state; the shared allocator is mutex-guarded and the collector
 * is paused while a worker lives. User `native fn` declarations
 * are the exception and stay refused with threads at compile
 * time: foreign code can call anything. */
#define N3G_PACK_WORKER_GUARD() do{ \
    if(n3g_in_worker) \
        return n3g_io_result(0,n3g_nil(),"thread_unsafe_builtin"); \
}while(0)
static void n3g_cancel_check(void); /* defined after n3g_error */
/* Implemented in nod3_pack_thread.h (included at the pack point). */
static int n3g_thread_gc_paused(void);
static void n3g_thread_gc_roots(void* queue);
static void n3g_thread_shutdown(void);
#define N3G_STATE_TLS N3G_TLS
#else
#define N3G_STATE_TLS
#define N3G_PACK_WORKER_GUARD() ((void)0)
#endif
/* File paths are UTF-8 byte strings on every platform. POSIX fopen takes
 * them as-is; Windows ANSI fopen would reinterpret them in the legacy
 * codepage, so convert to UTF-16 and use the wide CRT/WinAPI variants.
 * Invalid UTF-8 fails the open (errno=EINVAL) instead of mojibake. */
#if defined(_WIN32)
N3G_COLD wchar_t* n3g_utf8_to_wide(const char* text){
    int needed=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text,-1,NULL,0);
    if(needed<=0)return NULL;
    wchar_t* wide=(wchar_t*)malloc((size_t)needed*sizeof(wchar_t));
    if(!wide)return NULL;
    if(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text,-1,wide,needed)<=0){
        free(wide);return NULL;
    }
    return wide;
}
static inline FILE* n3g_fopen(const char* path,const char* mode){
    wchar_t* wpath=n3g_utf8_to_wide(path);
    wchar_t* wmode=n3g_utf8_to_wide(mode);
    if(!wpath||!wmode){free(wpath);free(wmode);errno=EINVAL;return NULL;}
    FILE* file=_wfopen(wpath,wmode);
    int saved=errno;free(wpath);free(wmode);errno=saved;
    return file;
}
static inline int n3g_remove(const char* path){
    wchar_t* wpath=n3g_utf8_to_wide(path);
    if(!wpath){errno=EINVAL;return -1;}
    int result=_wremove(wpath);
    int saved=errno;free(wpath);errno=saved;
    return result;
}
#else
static inline FILE* n3g_fopen(const char* path,const char* mode){
    return fopen(path,mode);
}
static inline int n3g_remove(const char* path){return remove(path);}
#endif

#ifndef N3G_MAX_ALLOC
#define N3G_MAX_ALLOC (64u * 1024u * 1024u)
#endif

typedef enum { N3G_NIL, N3G_NUMBER, N3G_BOOLEAN, N3G_STRING, N3G_LIST, N3G_MAP, N3G_RECORD, N3G_FUNCTION } N3GKind;
typedef struct N3GValue N3GValue;
typedef struct N3GList { size_t len, cap; N3GValue* data; } N3GList;
typedef struct N3GMap { uint32_t len, cap; const char** keys; N3GValue* values;
                        /* Maturita2 A: open-addressing index over the
                           insertion-ordered keys/values arrays, built
                           only past N3G_MAP_INDEX_MIN entries (small
                           maps stay linear + pointer-equal). Slots hold
                           entry index+1, 0 = empty; no deletion exists
                           in the language, so no tombstones. */
                        int32_t* index; uint32_t icap; uint32_t reserved; } N3GMap;
typedef struct N3GRecord { const char* nominal_type; size_t len; const char** fields; const char** types; N3GValue* values; } N3GRecord;
typedef struct N3GFunction N3GFunction;
struct N3GValue { N3GKind kind; union { double number; int boolean; const char* str; N3GList* list; N3GMap* map; N3GRecord* record; N3GFunction* function; } as; };
struct N3GFunction { int id; int arity; N3GValue env; };
/* Leva2 locality: 16-byte allocator header (was 32). The body
 * pointer is derivable (header+1, the block is one malloc), and
 * the charged size fits 32 bits under any sane budget (guarded in
 * n3g_malloc), so ptr/size_t were pure footprint: every small
 * object paid 16 extra bytes and sat 16 bytes farther from its
 * header in cache. Body keeps 16-byte alignment. */
typedef struct N3GAlloc { uint32_t bytes; uint32_t mark;
                          void* reserved; /* pad to 16, future use */
#if UINTPTR_MAX <= 0xffffffffu
                          uint32_t reserved32;
#endif
                        } N3GAlloc;
_Static_assert(sizeof(N3GAlloc)==16,"N3GAlloc header must stay 16 bytes");
static inline void* n3g_alloc_body(const N3GAlloc* h){
    return (void*)((const char*)h+sizeof(N3GAlloc));
}
/* Leva2 locality: allocation registry is a compact array, not a
 * linked list through the scattered headers. Building the GC
 * index and sweeping used to chase one cache miss per allocation
 * (phase timers on 60k live small objects: index+sweep dominated
 * the pause); both are now sequential scans over 8-byte entries,
 * and generation marks (mark == current GC generation) mean the
 * sweep never touches a survivor's header at all. The array is
 * collector scratch like the index: not charged to the managed
 * budget, capacity retained at the high-water mark. The embedded
 * arena profile never traces, so it never appends. */
/* Perf-runtime: every managed block carries this anchor in the
 * header's reserved field, so the collector can validate and mark
 * a body pointer directly (header = body-16) instead of building
 * a pointer->header hash index per collection. Static/singleton
 * storage never carries it. */
static const char n3g_alloc_magic = 0;
#ifndef N3G_EMBEDDED_ARENA_BYTES
static N3GAlloc** n3g_allocs = NULL;
static size_t n3g_allocs_len = 0, n3g_allocs_cap = 0;
#endif
static uint32_t n3g_gc_gen = 0;
/* Single-descriptor frame (2026-12-14): everything constant per
 * function -- name, file, enter line, GC root counts -- lives in
 * one static const descriptor the frontend emits beside the
 * function; an activation stores only the descriptor pointer
 * (plus its stack root arrays). Enter used to write name+file+
 * line (+nl+nt boxed) per call: fib paid 4 frame stores, boxed
 * calls 8; now 3 and 5. The frame is 32 bytes (was 40), a
 * power-of-two stride, so frames[depth] addressing is a shift.
 * Statement lines still live apart (n3g_frame_line, tick_at):
 * the tick store is one int at base+depth*4. Legacy enter_at
 * callers (pre-descriptor generated C) fill a per-depth legacy
 * descriptor slot instead; semantics identical. */
typedef struct N3GFrameDesc { const char* name; const char* file;
                              int line; int nl; int nt; } N3GFrameDesc;
typedef struct N3GFrame { N3GValue *locals,*temps;
                          const N3GFrameDesc* desc;
                          void* reserved; } N3GFrame;
_Static_assert(sizeof(N3GFrame)==32,"N3GFrame must stay 32 bytes");
static N3G_STATE_TLS N3GFrameDesc n3g_legacy_desc[256];
/* Statement lines live apart from the frames: the tick_at store is
   one int store at base+depth*4, no 48-byte stride multiply in hot
   native loops. */
static N3G_STATE_TLS int n3g_frame_line[256];
static N3G_STATE_TLS N3GFrame n3g_frames[256];
static size_t n3g_total_allocation = 0;
#ifdef N3G_EMBEDDED_ARENA_BYTES
/* SUPERARE blocco 8 embedded profile (docs/embedded.md): managed
 * memory is one static arena, bump-allocated, never freed and
 * never traced: no GC pauses by construction. The price is
 * declared: TOTAL allocation over the program lifetime must fit
 * the arena (exhaustion is the defined "memory budget exceeded"
 * error), so the profile fits numeric/control programs whose
 * allocation is bounded up front, not churn-heavy scripting.
 * Build: -DN3G_EMBEDDED_ARENA_BYTES=N -DN3G_MAX_ALLOC=N and check
 * the declared subset with tools/nod3_embedded.py. Default builds
 * are byte-identical: everything below is inside the ifdef. */
static unsigned char n3g_arena[N3G_EMBEDDED_ARENA_BYTES];
static size_t n3g_arena_used = 0;
#endif
static N3G_STATE_TLS int n3g_call_depth = 0;
static N3GValue n3g_program_args;


/* ---- Agent mode: unsupervised LLM-generated programs ----------------
 * Enabled only by an `intent agent` declaration (frontend emits the
 * n3g_agent_init call). Budgets are hard and defined: exceeding one
 * is a runtime error carrying a machine-readable repair, never a
 * hang or a silent truncation. Audit: when NOD3_AUDIT_FILE is set by
 * the supervising runner, every effect builtin appends one JSON line
 * (seq, op, target, ok, error) -- the program itself cannot name or
 * disable the audit file. With a declared seed the clock is virtual
 * (now_epoch fixed, monotonic derived from the ops counter) so a run
 * replays deterministically. Non-agent programs pay one branch in
 * n3g_tmps_reset and in n3g_malloc. */
N3G_COLD_NORETURN void n3g_error(const char* message);
#if defined(NOD3_PACK_THREAD)
static void n3g_cancel_check(void){
    if(n3g_cancel_flag&&n3g_atomic_load(n3g_cancel_flag))
        n3g_error("cancelled");
}
#endif
static int n3g_agent_on=0,n3g_agent_seed_set=0;
/* SUPERARE blocco1: one-load statement tick. Set when agent budgets
 * are on or allocation crossed the auto-GC threshold; cleared only
 * by the slow tick after collection recomputes the threshold. */
static N3G_STATE_TLS int n3g_tick_slow=0;
#ifndef N3G_AUTOGC_THRESHOLD
/* SUPERARE2 blocco 3: 512 KiB, was MAX/2 (32 MiB). A server
 * request allocates ~1-2 KiB of garbage; at 32 MiB the collector
 * ran every ~16k requests, scanned hundreds of thousands of
 * allocations in one pause (the HTTP p99 tail), and between
 * collections malloc kept extending the arena instead of reusing
 * hot freed blocks (parse+dispatch micro: ~107 us/op at 32 MiB,
 * ~25 at 4 MiB, ~14 at 512 KiB). The adaptive gap in
 * n3g_tmps_reset grows the trigger with live heap (live/2, at
 * least 512 KiB; was live/4 until the 2026-12-14 general perf
 * pass measured the rescan of a large live set dominating churn
 * shapes: group_by -21%, trim -13%, csv -7% median CPU for the
 * wider gap, json neutral), so a program with a large live set
 * is not rescanned constantly. The minimum is unchanged, so
 * small-live server shapes collect exactly as before. Declared
 * price: up to live/2 of dead blocks (was live/4) stay charged
 * between collections, so memory_used() drops later and peak
 * charged heap is ~1.5x live instead of ~1.25x; the 64 MiB cap,
 * its ceiling clamp on the trigger, and gc() semantics are
 * unchanged. */
#define N3G_AUTOGC_THRESHOLD (N3G_MAX_ALLOC / 128u)
#endif
#ifdef N3G_EMBEDDED_ARENA_BYTES
static size_t n3g_next_autogc = (size_t)-1; /* no collector, ever */
#else
static size_t n3g_next_autogc = N3G_AUTOGC_THRESHOLD;
#endif
static long long n3g_agent_ops_limit=0,n3g_agent_ops=0;
static long long n3g_agent_memory_bytes=0,n3g_agent_output_limit=0;
static long long n3g_agent_output=0,n3g_agent_seed=0,n3g_agent_seq=0;
static double n3g_agent_deadline=0;
static FILE* n3g_agent_audit=NULL;
static const char*const* n3g_agent_hosts=NULL;
static int n3g_agent_nhosts=0;
/* Dynamic host check: the compile-time pass sees literals only;
 * a host built at runtime must still be on the declared list. */
static int n3g_agent_host_ok(const char* host){
    if(!n3g_agent_on||!n3g_agent_nhosts)return 1;
    for(int i=0;i<n3g_agent_nhosts;++i)
        if(!strcmp(host,n3g_agent_hosts[i]))return 1;
    return 0;
}
static double n3g_agent_now(void){
#if defined(_WIN32)
    LARGE_INTEGER counter,frequency;
    if(!QueryPerformanceCounter(&counter)||
       !QueryPerformanceFrequency(&frequency)||!frequency.QuadPart)
        return 0;
    return (double)counter.QuadPart/(double)frequency.QuadPart;
#else
    struct timespec ts;
    if(clock_gettime(CLOCK_MONOTONIC,&ts)!=0)return 0;
    return (double)ts.tv_sec+(double)ts.tv_nsec/1000000000.0;
#endif
}
N3G_COLD_NORETURN void n3g_agent_budget_error(const char* budget){
    char buf[320];
    snprintf(buf,sizeof(buf),
        "budget_exceeded:%s repair:{\"action\":\"raise_budget\",\"budget\":\"%s\"}",
        budget,budget);
    n3g_error(buf);
}
N3G_COLD void n3g_agent_init(long long time_ms,long long ops,
        long long memory_kb,long long output_bytes,
        long long seed,int seed_set,
        const char*const* hosts,int nhosts){
    n3g_agent_on=1;n3g_tick_slow=1;
    n3g_agent_hosts=hosts;n3g_agent_nhosts=nhosts;
    n3g_agent_ops_limit=ops;n3g_agent_ops=0;
    n3g_agent_memory_bytes=memory_kb*1024;
    n3g_agent_output_limit=output_bytes;n3g_agent_output=0;
    n3g_agent_seed=seed;n3g_agent_seed_set=seed_set;
    n3g_agent_deadline=n3g_agent_now()+(double)time_ms/1000.0;
    const char* audit=getenv("NOD3_AUDIT_FILE");
    if(audit&&audit[0]){
        n3g_agent_audit=fopen(audit,"ab");
        if(n3g_agent_audit){
            fprintf(n3g_agent_audit,
              "{\"seq\":0,\"op\":\"agent_init\",\"time_ms\":%lld,\"ops\":%lld,"
              "\"memory_kb\":%lld,\"output_bytes\":%lld,\"seed\":%lld}\n",
              time_ms,ops,memory_kb,output_bytes,seed_set?seed:-1);
            fflush(n3g_agent_audit);
        }
    }
}
static inline void n3g_agent_tick(void){
    if(++n3g_agent_ops>n3g_agent_ops_limit)
        n3g_agent_budget_error("ops");
    if((n3g_agent_ops&1023LL)==0){
        if(n3g_agent_now()>n3g_agent_deadline)
            n3g_agent_budget_error("time_ms");
        if((long long)n3g_total_allocation>n3g_agent_memory_bytes)
            n3g_agent_budget_error("memory_kb");
    }
}
static void n3g_agent_charge_output(long long bytes){
    n3g_agent_output+=bytes;
    if(n3g_agent_output>n3g_agent_output_limit)
        n3g_agent_budget_error("output_bytes");
}
static void n3g_agent_audit_json_string(FILE* f,const char* s){
    fputc('"',f);
    for(const unsigned char* q=(const unsigned char*)s;*q;++q){
        if(*q=='"'||*q=='\\')fprintf(f,"\\%c",*q);
        else if(*q<32)fprintf(f,"\\u%04x",*q);
        else fputc(*q,f);
    }
    fputc('"',f);
}
N3G_COLD_NORETURN void n3g_error(const char* message) {
#if defined(NOD3_PACK_THREAD)
    if(n3g_error_jump){
        /* Worker thread: the error becomes the join result, it does
         * not kill the process. Release this thread's runtime locks
         * first (the allocator may be the one reporting). */
        snprintf(n3g_error_message,sizeof(n3g_error_message),
                 "%s",message);
        while(n3g_alloc_lock_depth>0)n3g_alloc_unlock();
        while(n3g_hash_lock_depth>0){
            n3g_hash_lock_depth--;n3g_mutex_unlock(&n3g_hash_mutex);}
        while(n3g_print_lock_depth>0){
            n3g_print_lock_depth--;n3g_mutex_unlock(&n3g_print_mutex);}
        longjmp(*n3g_error_jump,1);
    }
#endif
    fprintf(stderr, "[NOD3 runtime] %s\n", message);
    /* Depth 0 with a stale frame 0 is main() having just returned
       (the generated main-type check): its last statement line is
       still in the frame, returns clear only GC roots. */
    int top=n3g_call_depth;
    if(top==0&&n3g_frames[0].desc)top=1;
    for(int i=top-1;i>=0&&i>=top-12;--i){
        if(i>=256||!n3g_frames[i].desc||!n3g_frames[i].desc->name)continue;
        if(n3g_frames[i].desc->file&&n3g_frame_line[i]>0)
            fprintf(stderr,"  at %s() (%s:%d)\n",n3g_frames[i].desc->name,
                    n3g_frames[i].desc->file,n3g_frame_line[i]);
        else
            fprintf(stderr,"  at %s()\n",n3g_frames[i].desc->name);
    }
    if(top>12)fprintf(stderr,"  ... (%d frames total)\n",top);
    exit(2);
}
#ifndef N3G_EMBEDDED_ARENA_BYTES
/* Perf-runtime follow-up 11: small-block freelist. Churn shapes
 * (trim/split/csv/json: millions of same-size strings, rows and
 * step lists) paid a malloc/free pair per object even though the
 * collector had just freed a block of the same size; CPython's
 * allocator reuse is most of its remaining lead there. Dead
 * blocks of charged size <= 512 now go on a per-size-class
 * freelist in the sweep instead of free(), and n3g_malloc pops
 * one before calling malloc. The class is a pure function of
 * the charged size stored in the header, so no extra per-block
 * state exists; the physical block is the class size, the
 * charged bytes (memory_used, agent budget, gc() freed count,
 * the 64 MiB cap) are exactly as before. Declared price: up to
 * N3G_FREELIST_MAX_BYTES of dead blocks stay resident for reuse
 * (the same retention class as the libc arena, now bounded and
 * named) instead of returning to the OS at collection time;
 * n3g_cleanup frees them. A reused block is indistinguishable
 * from a malloc-reused one: the sweep only lists unreachable
 * blocks, and the header is rewritten on allocation. Thread
 * builds pop/push under the allocator lock (slow path) and the
 * sweep already runs only with no worker alive. The embedded
 * arena never frees, so it has no freelist. The state lives
 * here, after the hot frame/tick globals: declaring it beside
 * the registry shifted those globals and cost closure dispatch
 * +12% (measured, layout only -- the freelist is not on that
 * path), the same class as the follow-up 2 branch hint. */
#ifndef N3G_FREELIST_MAX_BYTES
#define N3G_FREELIST_MAX_BYTES (4u*1024u*1024u)
#endif
static const uint16_t n3g_alloc_class_sizes[16]={
    32,48,64,80,96,112,128,144,160,192,224,256,320,384,448,512};
static N3GAlloc* n3g_free_list[16];
static size_t n3g_free_retained=0;
/* Class index for a charged size, or -1 above the largest class. */
static inline int n3g_alloc_class(size_t charged){
    if(charged<=128u)return (int)((charged+15u)/16u)-2;
    if(charged<=160u)return charged<=144u?7:8;
    if(charged<=256u)return charged<=192u?9:(charged<=224u?10:11);
    if(charged<=512u)return charged<=320u?12:
        (charged<=384u?13:(charged<=448u?14:15));
    return -1;
}
/* One physical block for `charged` bytes: freelist pop when the
 * class has a dead block, else malloc of the class size (or the
 * exact charged size above the largest class). NULL on OOM. */
static inline N3GAlloc* n3g_block_alloc(size_t charged){
    int cls=n3g_alloc_class(charged);
    if(cls>=0){
        N3GAlloc* h=n3g_free_list[cls];
        if(h){
            n3g_free_list[cls]=*(N3GAlloc**)(void*)h;
            n3g_free_retained-=n3g_alloc_class_sizes[cls];
            return h;
        }
        return (N3GAlloc*)malloc(n3g_alloc_class_sizes[cls]);
    }
    return (N3GAlloc*)malloc(charged);
}
#endif
N3G_COLD void* n3g_malloc_slow(size_t count) {
#if defined(NOD3_PACK_THREAD)
    n3g_alloc_lock();
#endif
    /* Charge allocator bookkeeping to the same managed-memory budget.
     * This is still not a precise process-RSS limit (libc overhead/GC scratch
     * are external), but tiny allocations cannot bypass the configured cap. */
    if (!count || count > N3G_MAX_ALLOC ||
        sizeof(N3GAlloc) > N3G_MAX_ALLOC - count ||
        count > (size_t)UINT32_MAX - sizeof(N3GAlloc))
        n3g_error("memory budget exceeded");
    const size_t charged = count + sizeof(N3GAlloc);
    if(n3g_agent_on &&
       (long long)(n3g_total_allocation+charged)>n3g_agent_memory_bytes)
        n3g_agent_budget_error("memory_kb");
    if (n3g_total_allocation > N3G_MAX_ALLOC - charged)
        n3g_error("memory budget exceeded");
#ifdef N3G_EMBEDDED_ARENA_BYTES
    const size_t header = (sizeof(N3GAlloc) + 15u) & ~(size_t)15u;
    const size_t body = (count + 15u) & ~(size_t)15u;
    if (header + body > sizeof(n3g_arena) ||
        n3g_arena_used > sizeof(n3g_arena) - header - body)
        n3g_error("memory budget exceeded");
    N3GAlloc* h = (N3GAlloc*)(n3g_arena + n3g_arena_used);
    void* p = n3g_arena + n3g_arena_used + header;
    n3g_arena_used += header + body;
#else
    /* SUPERARE2 blocco 3: header and body in one malloc; Leva2
       shrank the header to 16 bytes, so the body keeps 16-byte
       alignment and sits in the same cache line as the header
       for small objects. The sweep frees the single block. */
    const size_t header = (sizeof(N3GAlloc) + 15u) & ~(size_t)15u;
    if(n3g_allocs_len>=n3g_allocs_cap){
        size_t cap=n3g_allocs_cap?n3g_allocs_cap*2:1024;
        N3GAlloc** grown=(N3GAlloc**)realloc(n3g_allocs,
                                             cap*sizeof(*grown));
        if(!grown)n3g_error("out of memory");
        n3g_allocs=grown;n3g_allocs_cap=cap;
    }
    (void)header;
    N3GAlloc* h = n3g_block_alloc(charged);
    if (!h) n3g_error("out of memory");
    void* p = (char*)h + header;
    n3g_allocs[n3g_allocs_len++]=h;
#endif
    h->bytes=(uint32_t)charged; h->mark=0;
    h->reserved=(void*)&n3g_alloc_magic;
    n3g_total_allocation += charged;
    if(n3g_total_allocation>=n3g_next_autogc)n3g_tick_slow=1;
#if defined(NOD3_PACK_THREAD)
    n3g_alloc_unlock();
#endif
    return p;
}
/* Perf-runtime: inline allocator fast path. The common case
 * (valid size, no agent budget, registry room, malloc succeeds)
 * avoids the out-of-line call at every string/list/map creation
 * (csv/json churn: millions of calls); every other case --
 * errors, agent budget, registry growth, thread lock, arena --
 * takes the exact slow path above, so charges, errors and
 * tick_slow transitions are identical. */
static inline void* n3g_malloc(size_t count){
#if defined(NOD3_PACK_THREAD)||defined(N3G_EMBEDDED_ARENA_BYTES)
    return n3g_malloc_slow(count);
#else
    if(count&&count<=N3G_MAX_ALLOC-sizeof(N3GAlloc)&&!n3g_agent_on){
        const size_t charged=count+sizeof(N3GAlloc);
        if(n3g_total_allocation+charged<=N3G_MAX_ALLOC&&
           n3g_allocs_len<n3g_allocs_cap){
            N3GAlloc* h=n3g_block_alloc(charged);
            if(h){
                h->bytes=(uint32_t)charged;h->mark=0;
                h->reserved=(void*)&n3g_alloc_magic;
                n3g_allocs[n3g_allocs_len++]=h;
                n3g_total_allocation+=charged;
                if(n3g_total_allocation>=n3g_next_autogc)
                    n3g_tick_slow=1;
                return (char*)h+sizeof(N3GAlloc);
            }
        }
    }
    return n3g_malloc_slow(count);
#endif
}
/* Locked snapshot of the charged total for budget pre-checks
 * outside the allocator (try_read_text / try_read_bytes reserve
 * space before allocating, memory_used reports it). Workers update
 * n3g_total_allocation under the allocator lock in n3g_malloc, so
 * an unlocked read here is a data race while any worker is alive
 * (TSan: read in the budget check vs write in n3g_malloc). The
 * snapshot is advisory -- the authoritative cap check stays inside
 * n3g_malloc under the same lock -- so a stale-by-one-allocation
 * value only changes which defined error a borderline read gets,
 * never the budget itself. Non-thread programs read it plainly,
 * exactly as before. */
static inline size_t n3g_total_allocation_snapshot(void){
#if defined(NOD3_PACK_THREAD)
    n3g_alloc_lock();
    size_t total=n3g_total_allocation;
    n3g_alloc_unlock();
    return total;
#else
    return n3g_total_allocation;
#endif
}
/* Maturita2 A: stored-length strings. Every N3G_STRING value points
   at bytes preceded by this 8-byte header in the same allocation:
   len is O(1), hash is computed lazily once and cached (map keys).
   Rope (2026-12-14): a concat whose total reaches
   N3G_ROPE_MIN_BYTES may instead be a weight-balanced rope node --
   the header len carries N3G_STR_ROPE and the body is an N3GRope
   (left/right/flat/depth), not bytes. len stays O(1) and concat
   stops copying the accumulated prefix (s=s+chunk was quadratic:
   100k x 16B took 45 s vs Python += 7 ms). Every consumer that
   needs bytes goes through n3g_str_flat_c()/n3g_string(), which
   materialises once and caches the flat string in the node; the
   GC marks children + cached flat. Values, equality, order, hash
   and errors are unchanged; observable differences are the same
   declared class as the singletons: memory_used()/agent budget
   charge rope nodes instead of prefix copies, and a flatten
   charges the flat copy when first needed. Below the threshold
   as.str stays a plain NUL-terminated char* exactly as before.
   n3g_str() is the only public constructor and
   copies foreign buffers (C literals, pack buffers) into headed
   storage; internal constructors wrap headed storage directly.
   Repeated literals hit a pointer cache whose entries are GC
   roots, so a literal in a loop allocates once, not per
   evaluation. */
#define N3G_STR_MAGIC 0x4e334753u /* "N3GS", top bit clear */
#define N3G_STR_ROPE 0x80000000u /* top bit of len: body is N3GRope */
#define N3G_ROPE_MIN_BYTES 8192u
typedef struct { uint32_t len; uint32_t hash; } N3GStrHead;
typedef struct { const char* left; const char* right;
                 const char* flat; uint32_t depth; uint32_t pad; }
    N3GRope;
static inline N3GStrHead* n3g_str_head(const char* s){
    return (N3GStrHead*)(void*)(s-sizeof(N3GStrHead));
}
static inline size_t n3g_str_len_c(const char* s){
    return (size_t)(n3g_str_head(s)->len&~N3G_STR_ROPE);
}
static inline int n3g_str_is_rope(const char* s){
    return (n3g_str_head(s)->len&N3G_STR_ROPE)!=0;
}
static const char* n3g_str_flat_c(const char* s);
static inline uint32_t n3g_str_hash_c(const char* s){
    N3GStrHead* h=n3g_str_head(s);
    if((h->len&N3G_STR_ROPE)&&h->hash==N3G_STR_MAGIC)
        (void)n3g_str_flat_c(s); /* bytes below read the flat cache */
    const char* bytes=(h->len&N3G_STR_ROPE)
        ? ((const N3GRope*)(const void*)s)->flat : s;
#if defined(NOD3_PACK_THREAD)
    /* The cached hash is a write into a possibly shared string
     * header (literal cache): serialize compute+store so two
     * workers hashing the same literal cannot race. Map-key path
     * only; thread programs pay one lock there. */
    n3g_mutex_lock(&n3g_hash_mutex);n3g_hash_lock_depth++;
    if(h->hash!=N3G_STR_MAGIC){
        uint32_t cached=h->hash&0x7fffffffu;
        n3g_hash_lock_depth--;n3g_mutex_unlock(&n3g_hash_mutex);
        return cached;
    }
#endif
    if(h->hash!=N3G_STR_MAGIC)return h->hash&0x7fffffffu;
    uint32_t n=h->len&~N3G_STR_ROPE;
    uint32_t x=2166136261u^n;
    const unsigned char* q=(const unsigned char*)bytes;
    for(uint32_t i=0;i<n;++i){x^=q[i];x*=16777619u;}
    x^=x>>16;x*=0x7feb352du;x^=x>>15;
    h->hash=(x&0x7fffffffu)|0x80000000u;
#if defined(NOD3_PACK_THREAD)
    n3g_hash_lock_depth--;n3g_mutex_unlock(&n3g_hash_mutex);
#endif
    return x&0x7fffffffu;
}
static inline char* n3g_str_alloc(size_t n){
    if(n>0xffffff00u)n3g_error("string too large");
    char* base=(char*)n3g_malloc(sizeof(N3GStrHead)+n+1);
    N3GStrHead* h=(N3GStrHead*)(void*)base;
    h->len=(uint32_t)n;h->hash=N3G_STR_MAGIC;
    base[sizeof(N3GStrHead)+n]=0;
    return base+sizeof(N3GStrHead);
}
static inline char* n3g_copy_len(const char* s,size_t n){
    char* p=n3g_str_alloc(n);memcpy(p,s,n);return p;
}
static inline char* n3g_copy(const char* s){
    return n3g_copy_len(s,strlen(s));
}
/* Blocco A2: interned empty / 1-byte strings. The std parsers
   (json/csv/regex/...) scan byte by byte with slice(s,i,i+1);
   each slice used to allocate a headed string and feed the GC,
   which was about half of parse_json's time (maturita2 residue:
   ~48x Python). There are only 257 such strings, so they live
   in static storage with the same headed layout and a
   precomputed hash: slice/literal/split/lower/concat results
   of length <=1 return the singleton, allocating nothing and
   charging nothing to memory_used()/the agent budget (declared
   in LLM_SPEC). Strings are immutable in NOD3 and no runtime
   path writes through a string value (lower() copies first),
   so sharing is unobservable except through memory accounting.
   The GC mark lookup simply misses static storage, so
   singletons are never freed; n3g_cleanup leaves them ready
   for reuse. Byte 0 is included: a 1-byte string holding NUL
   cannot be built from a literal, but slice() of a string
   that contains one (none can today) would still be exact. */
typedef struct { N3GStrHead head; char bytes[2]; } N3GSingleton;
static N3GSingleton n3g_singletons[256];
static N3GSingleton n3g_empty_singleton;
static int n3g_singletons_ready=0;
static inline uint32_t n3g_singleton_hash(unsigned byte,size_t len){
    uint32_t x=2166136261u^(uint32_t)len;
    if(len){x^=byte;x*=16777619u;}
    x^=x>>16;x*=0x7feb352du;x^=x>>15;
    return (x&0x7fffffffu)|0x80000000u;
}
static inline const char* n3g_singleton(unsigned byte){
    if(!n3g_singletons_ready){
        for(int i=0;i<256;++i){
            n3g_singletons[i].head.len=1;
            n3g_singletons[i].head.hash=
                n3g_singleton_hash((unsigned)i,1);
            n3g_singletons[i].bytes[0]=(char)i;
            n3g_singletons[i].bytes[1]=0;
        }
        n3g_empty_singleton.head.len=0;
        n3g_empty_singleton.head.hash=n3g_singleton_hash(0,0);
        n3g_empty_singleton.bytes[0]=0;
        n3g_empty_singleton.bytes[1]=0;
        n3g_singletons_ready=1;
    }
    return n3g_singletons[byte&255u].bytes;
}
static inline const char* n3g_empty_string(void){
    (void)n3g_singleton(0);
    return n3g_empty_singleton.bytes;
}
/* Interned copy for results the caller will not mutate: length
   <=1 returns a singleton, longer strings copy as before. */
static inline const char* n3g_copy_len_interned(const char* s,size_t n){
    if(n==0)return n3g_empty_string();
    if(n==1)return n3g_singleton((unsigned char)s[0]);
    return n3g_copy_len(s,n);
}

/* Rope nodes (see the stored-length comment above). Weight is the
 * byte length; join keeps the tree height-balanced (AVL-style)
 * so depth stays O(log leaves) even for the left-leaning
 * s=s+chunk accumulation, and each append allocates O(depth) small
 * nodes instead of copying the whole prefix. Old nodes on the
 * rotated path become garbage for the collector. Flattening walks
 * leaves left-to-right with an explicit stack and caches the flat
 * headed string in the node; the cache store is double-checked
 * under the hash mutex in thread builds (allocation + copy happen
 * outside the lock, a losing duplicate is simply unreferenced
 * garbage). No GC runs inside flatten, so the partially built
 * flat string in a C local needs no root. */
static inline const N3GRope* n3g_rope_of(const char* s){
    return (const N3GRope*)(const void*)s;
}
static inline uint32_t n3g_rope_depth(const char* s){
    return n3g_str_is_rope(s)?n3g_rope_of(s)->depth:0;
}
N3G_COLD const char* n3g_rope_node(const char* l,const char* r){
    size_t total=n3g_str_len_c(l)+n3g_str_len_c(r);
    char* base=(char*)n3g_malloc(sizeof(N3GStrHead)+sizeof(N3GRope));
    N3GStrHead* h=(N3GStrHead*)(void*)base;
    h->len=(uint32_t)total|N3G_STR_ROPE;h->hash=N3G_STR_MAGIC;
    N3GRope* node=(N3GRope*)(void*)(base+sizeof(N3GStrHead));
    uint32_t dl=n3g_rope_depth(l),dr=n3g_rope_depth(r);
    node->left=l;node->right=r;node->flat=NULL;
    node->depth=(dl>dr?dl:dr)+1;node->pad=0;
    return base+sizeof(N3GStrHead);
}
/* AVL-style join by height: weight-by-length balancing cannot
 * hold its invariant when one leaf is 8192 bytes and the next
 * is 16 (any tree over those leaves has a heavy side), and the
 * first implementation degenerated to depth ~n on the
 * accumulation loop (measured 199489 at 200k appends). Height
 * balancing bounds depth by O(log leaves) regardless of leaf
 * sizes; each append allocates O(depth) nodes on the spine. */
N3G_COLD const char* n3g_rope_join(const char* l,const char* r){
    uint32_t dl=n3g_rope_depth(l),dr=n3g_rope_depth(r);
    if(dl>dr+1){
        const N3GRope* ln=n3g_rope_of(l);
        const char* t=n3g_rope_join(ln->right,r);
        if(n3g_rope_depth(t)<=n3g_rope_depth(ln->left)+1)
            return n3g_rope_node(ln->left,t);
        const N3GRope* tn=n3g_rope_of(t);
        return n3g_rope_node(n3g_rope_node(ln->left,tn->left),
                             tn->right);
    }
    if(dr>dl+1){
        const N3GRope* rn=n3g_rope_of(r);
        const char* t=n3g_rope_join(l,rn->left);
        if(n3g_rope_depth(t)<=n3g_rope_depth(rn->right)+1)
            return n3g_rope_node(t,rn->right);
        const N3GRope* tn=n3g_rope_of(t);
        return n3g_rope_node(tn->left,
                             n3g_rope_node(tn->right,rn->right));
    }
    return n3g_rope_node(l,r);
}
N3G_COLD const char* n3g_str_flat_c(const char* s){
    if(!n3g_str_is_rope(s))return s;
    const N3GRope* node=n3g_rope_of(s);
    if(node->flat)return node->flat;
    size_t total=n3g_str_len_c(s);
    char* out=n3g_str_alloc(total);
    /* Explicit stack: depth is O(log total) by construction, but
       the walk must not trust that for stack safety. */
    const char* stack_fixed[128];
    const char** stack=stack_fixed;
    size_t cap=128,sp=0,pos=0;
    stack[sp++]=s;
    while(sp){
        const char* cur=stack[--sp];
        if(!n3g_str_is_rope(cur)){
            size_t n=n3g_str_len_c(cur);
            memcpy(out+pos,cur,n);pos+=n;continue;
        }
        const N3GRope* cn=n3g_rope_of(cur);
        if(cn->flat){
            size_t n=n3g_str_len_c(cur);
            memcpy(out+pos,cn->flat,n);pos+=n;continue;
        }
        if(sp+2>cap){
            size_t ncap=cap*2;
            const char** next=(const char**)malloc(
                ncap*sizeof(const char*));
            if(!next){
                if(stack!=stack_fixed)free(stack);
                n3g_error("out of memory flattening string");
            }
            memcpy(next,stack,sp*sizeof(const char*));
            if(stack!=stack_fixed)free(stack);
            stack=next;cap=ncap;
        }
        stack[sp++]=cn->right;
        stack[sp++]=cn->left;
    }
    if(stack!=stack_fixed)free(stack);
#if defined(NOD3_PACK_THREAD)
    n3g_mutex_lock(&n3g_hash_mutex);n3g_hash_lock_depth++;
    if(!node->flat)((N3GRope*)(void*)s)->flat=out;
    const char* flat=node->flat;
    n3g_hash_lock_depth--;n3g_mutex_unlock(&n3g_hash_mutex);
    return flat;
#else
    ((N3GRope*)(void*)s)->flat=out;
    return out;
#endif
}
/* One concat implementation for n3g_binary and n3g_str_concat:
 * empty operand is the identity (strings are immutable and
 * already shared by map keys / literal cache / singletons, so
 * aliasing is unobservable except memory accounting), small
 * totals copy flat, large totals join as a rope. */
N3G_COLD const char* n3g_concat2_c(const char* a,const char* b){
    size_t x=n3g_str_len_c(a),y=n3g_str_len_c(b);
    if(!x)return b;
    if(!y)return a;
    if(x+y<=1)return n3g_singleton((unsigned char)(x?a[0]:b[0]));
    if(x>SIZE_MAX-y-1||x+y>0xffffff00u)n3g_error("string too large");
    if(x+y>=N3G_ROPE_MIN_BYTES)return n3g_rope_join(a,b);
    const char* fa=n3g_str_flat_c(a),*fb=n3g_str_flat_c(b);
    char* p=n3g_str_alloc(x+y);
    memcpy(p,fa,x);memcpy(p+x,fb,y);
    return p;
}
#define N3G_STR_CACHE_SIZE 2048
#define N3G_STR_CACHE_WAYS 4
typedef struct { const char* src; const char* headed; } N3GStrCacheEntry;
static N3G_STATE_TLS N3GStrCacheEntry n3g_str_cache[N3G_STR_CACHE_SIZE];
static N3G_STATE_TLS uint16_t n3g_str_cache_used[N3G_STR_CACHE_SIZE];
static N3G_STATE_TLS size_t n3g_str_cache_nused=0;
N3G_COLD void n3g_cleanup(void) {
#if defined(NOD3_PACK_THREAD)
    /* Returning from main waits for spawned workers (declared);
     * freeing the heap under a live worker would be a use-after-free. */
    n3g_thread_shutdown();
#endif
    memset(n3g_str_cache,0,sizeof(n3g_str_cache));
    n3g_str_cache_nused=0;
#ifdef N3G_EMBEDDED_ARENA_BYTES
    n3g_arena_used=0; n3g_total_allocation=0;
#else
    for(size_t i=0;i<n3g_allocs_len;++i)free(n3g_allocs[i]);
    for(int c=0;c<16;++c){
        N3GAlloc* h=n3g_free_list[c];
        while(h){N3GAlloc* next=*(N3GAlloc**)(void*)h;free(h);h=next;}
        n3g_free_list[c]=NULL;
    }
    n3g_free_retained=0;
    free(n3g_allocs);n3g_allocs=NULL;
    n3g_allocs_len=0;n3g_allocs_cap=0;n3g_total_allocation=0;
#endif
}
static inline N3GValue n3g_nil(void) { N3GValue v = {0}; v.kind=N3G_NIL; return v; }
static inline N3GValue n3g_num(double d) { if(!isfinite(d)) n3g_error("non-finite numeric result"); N3GValue v=n3g_nil(); v.kind=N3G_NUMBER;v.as.number=d;return v; }
static inline N3GValue n3g_bool(int b) { N3GValue v=n3g_nil();v.kind=N3G_BOOLEAN;v.as.boolean=!!b;return v; }
static inline N3GValue n3g_str_wrap(const char* headed){
    N3GValue v=n3g_nil();v.kind=N3G_STRING;v.as.str=headed;return v;
}
static inline N3GValue n3g_str(const char* s){
    /* The only public string constructor. It never wraps a foreign
       buffer: literals and pack buffers are copied into headed
       storage, so every string value carries its length. Repeated
       evaluations of the same literal hit a 4-way pointer cache
       (content verified on hit, so a heap pointer reused after
       free never returns a stale string); only short strings are
       cached, so a large pack buffer is copied but not retained.
       Fibonacci hashing on the full pointer, high bits for the
       set: short literals pack into the same 16-byte rodata chunk,
       so low address bits would collide every hot literal into
       one slot (measured: 3.3M extra allocations in parse_json
       with a low-bit hash). Internal constructors that already
       hold headed storage use n3g_str_wrap directly. Empty and
       1-byte strings return the interned singleton instead
       (blocco A2), so a 1-char literal compares pointer-equal
       to a 1-char slice of the same byte. */
    if(!s[0])return n3g_str_wrap(n3g_empty_string());
    if(!s[1])return n3g_str_wrap(n3g_singleton((unsigned char)s[0]));
    uint64_t x=(uint64_t)(uintptr_t)s*0x9e3779b97f4a7c15ull;
    N3GStrCacheEntry* set=&n3g_str_cache[
        (size_t)(x>>(64-9))*N3G_STR_CACHE_WAYS];
    N3GStrCacheEntry* victim=&set[0];
    for(int w=0;w<N3G_STR_CACHE_WAYS;++w){
        const char* h=set[w].headed;
        if(set[w].src==s&&h&&h[0]==s[0]&&
           (!h[0]||(h[1]==s[1]&&
                    (!h[1]||(h[2]==s[2]&&(!h[2]||!strcmp(h,s)))))))
            return n3g_str_wrap(h);
        if(!set[w].src){victim=&set[w];break;}
    }
    size_t n=strlen(s);
    char* copy=n3g_copy_len(s,n);
    if(n<=1024){
        if(!victim->src&&n3g_str_cache_nused<N3G_STR_CACHE_SIZE)
            n3g_str_cache_used[n3g_str_cache_nused++]=
                (uint16_t)(victim-n3g_str_cache);
        victim->src=s;victim->headed=copy;
    }
    return n3g_str_wrap(copy);
}
/* Leva2 locality: fused small collections. Header and element
   storage are ONE block ([header|data] / [header|keys|values]):
   one allocation, one GC-index entry, one cache neighbourhood
   instead of two/three scattered blocks. A plain list()/map()
   starts with inline capacity 4 (the common result-map / small
   list shape: io_result is 3 entries), so the usual build-by-push
   path allocates once instead of header + cap-8 arrays; growth
   past the inline capacity allocates separate arrays exactly as
   before and the inline space is simply abandoned inside the
   block (freed with it). Interior data/keys/values pointers are
   not marked by the collector (callers skip fused interiors), so they are
   neither marked nor freed separately. Declared price: a list or
   map that stays empty charges its inline capacity (88/128 bytes
   instead of 24/32). cap is a hint; len starts at 0. */
static inline N3GValue n3g_list_cap(size_t cap) {
    if(cap>1000000u)cap=1000000u;
    N3GValue v=n3g_nil();v.kind=N3G_LIST;
    char* block=(char*)n3g_malloc(sizeof(N3GList)+
                                  cap*sizeof(N3GValue));
    v.as.list=(N3GList*)block;
    v.as.list->len=0;v.as.list->cap=cap;
    v.as.list->data=(N3GValue*)(block+sizeof(N3GList));
    return v;
}
static inline N3GValue n3g_map_cap(size_t cap) {
    if(cap>1000000u)cap=1000000u;
    N3GValue v=n3g_nil();v.kind=N3G_MAP;
    char* block=(char*)n3g_malloc(sizeof(N3GMap)+
                                  cap*sizeof(const char*)+
                                  cap*sizeof(N3GValue));
    v.as.map=(N3GMap*)block;
    v.as.map->len=0;v.as.map->cap=(uint32_t)cap;
    v.as.map->keys=(const char**)(block+sizeof(N3GMap));
    v.as.map->values=(N3GValue*)(block+sizeof(N3GMap)+
                                 cap*sizeof(const char*));
    v.as.map->index=NULL;v.as.map->icap=0;
    return v;
}
static inline N3GValue n3g_list(void) { return n3g_list_cap(4); }
static inline N3GValue n3g_map(void) { return n3g_map_cap(4); }
N3G_HOT double n3g_number(N3GValue a) { if(a.kind != N3G_NUMBER) n3g_error("expected a number");return a.as.number; }
static inline const char* n3g_string(N3GValue a) { if(a.kind != N3G_STRING) n3g_error("expected a string");return n3g_str_flat_c(a.as.str); }
static inline int n3g_truth(N3GValue a) { if(a.kind!=N3G_BOOLEAN)n3g_error("condition must be bool");
    return a.as.boolean; }
static inline size_t n3g_index(N3GValue a) {
    double n=n3g_number(a); if(n<0 || n>10000000 || floor(n)!=n) n3g_error("invalid index");return (size_t)n;
}
/* Inline audit (Ledger/ui, 2026-12-14): per-call/rare helpers
 * (enter_at, enter_native_at, check_int_d, iadd_checked_boxed)
 * are plain static inline, not always_inline: the C compiler
 * still inlines them into small callers, but no longer expands
 * them into every huge generated UI function. Per-statement,
 * per-index and closure-dispatch helpers keep N3G_HOT: demoting
 * all of them measured +52% on closure dispatch, and demoting
 * iadd +90% on the int loop. Semantics unchanged. */
static inline void n3g_enter_at(const char* name,const char* file,int line){
#if defined(NOD3_PACK_THREAD)
    n3g_cancel_check();
#endif
    if(n3g_call_depth>=256)n3g_error("recursion depth exceeded");
    n3g_legacy_desc[n3g_call_depth]=(N3GFrameDesc){name,file,line,0,0};
    n3g_frames[n3g_call_depth]=(N3GFrame){0,0,
        &n3g_legacy_desc[n3g_call_depth],0};
    n3g_frame_line[n3g_call_depth]=line;
    n3g_call_depth++;
}
static inline void n3g_enter(const char* name){n3g_enter_at(name,NULL,0);}
static inline void n3g_enter_desc(const N3GFrameDesc* desc){
#if defined(NOD3_PACK_THREAD)
    n3g_cancel_check();
#endif
    if(n3g_call_depth>=256)n3g_error("recursion depth exceeded");
    n3g_frames[n3g_call_depth]=(N3GFrame){0,0,desc,0};
    n3g_frame_line[n3g_call_depth]=desc->line;
    n3g_call_depth++;
}
/* Blocco D: fused enter+roots for boxed functions. The frontend
 * used to emit n3g_enter_at (whole-frame write incl. zeroed roots)
 * then n3g_roots_register (rewriting the same four fields): every
 * boxed call - closure dispatch and lambda alike - paid both.
 * Same frame state, each field written once. */
N3G_HOT void n3g_enter_roots_desc(const N3GFrameDesc* desc,
                                      N3GValue* locals,
                                      N3GValue* temps){
#if defined(NOD3_PACK_THREAD)
    n3g_cancel_check();
#endif
    if(n3g_call_depth>=256)n3g_error("recursion depth exceeded");
    N3GFrame* fr=&n3g_frames[n3g_call_depth];
    fr->locals=locals;fr->temps=temps;fr->desc=desc;
    n3g_frame_line[n3g_call_depth]=desc->line;
    n3g_call_depth++;
}
static inline void n3g_enter_roots_at(const char* name,
                                      const char* file,int line,
                                      N3GValue* locals,size_t nl,
                                      N3GValue* temps,size_t nt){
#if defined(NOD3_PACK_THREAD)
    n3g_cancel_check();
#endif
    if(n3g_call_depth>=256)n3g_error("recursion depth exceeded");
    n3g_legacy_desc[n3g_call_depth]=
        (N3GFrameDesc){name,file,line,(int)nl,(int)nt};
    N3GFrame* fr=&n3g_frames[n3g_call_depth];
    fr->locals=locals;fr->temps=temps;
    fr->desc=&n3g_legacy_desc[n3g_call_depth];
    n3g_frame_line[n3g_call_depth]=line;
    n3g_call_depth++;
}
/* GP04: automatic tracing is performed only at generated statement/loop
 * boundaries, after transient expression roots have been reset. Never trigger
 * collection inside n3g_malloc: an in-flight value might not be rooted yet. */
static size_t n3g_gc_collect(void);
static inline void n3g_tmps_reset(N3GValue* values,size_t n){
    if(n3g_agent_on)n3g_agent_tick();
#if defined(NOD3_PACK_THREAD)
    /* Collector paused while any worker is alive: a worker may hold
     * a value unrooted in a C local between operations, so freeing
     * anything then could be a use-after-free. The 64 MiB budget
     * still bounds total allocation (defined error past it);
     * collection resumes at the next safepoint after the last join.
     * Checked before reading the allocation counters, which workers
     * update under the allocator lock (no unlocked read races). */
    if(n3g_thread_gc_paused())return;
#endif
    /* Fast path (2026-12-11): below the auto-GC threshold nothing is freed,
       so stale temporaries are harmless extra roots; clearing 88 slots at
       every statement boundary dominated numeric loops. The full clear
       still happens immediately before any collection. */
    if(n3g_total_allocation<n3g_next_autogc)return;
    for(size_t i=0;i<n;++i)values[i]=n3g_nil();
    if(n3g_call_depth>0 && n3g_total_allocation>=n3g_next_autogc){
        (void)n3g_gc_collect();
        /* Grow the next trigger with reachable memory; avoid repeated scans
           at every instruction when a large live heap cannot be reclaimed. */
        size_t live=n3g_total_allocation;
        size_t gap=live/2u;
        size_t minimum=N3G_MAX_ALLOC/128u;
        if(minimum<4096u)minimum=4096u;
        if(gap<minimum)gap=minimum;
        size_t ceiling=N3G_MAX_ALLOC-(N3G_MAX_ALLOC/16u);
        size_t next=(live>=ceiling)?N3G_MAX_ALLOC:
            ((gap>=ceiling-live)?ceiling:live+gap);
        n3g_next_autogc=next<N3G_AUTOGC_THRESHOLD?N3G_AUTOGC_THRESHOLD:next;
    }
    if(!n3g_agent_on&&n3g_total_allocation<n3g_next_autogc)n3g_tick_slow=0;
}
/* Statement-boundary tick emitted by the General frontend. Fast
 * path is a single load+branch; slow path clears the current
 * frame's expression temporaries (roots) then collects, exactly
 * as n3g_tmps_reset did with the frame's own arrays. Agent mode
 * ticks the ops budget on every call, unchanged. */
/* Inline audit: the tick slow path (frame lookup + tmps_reset,
 * itself a large inline with the GC/agent machinery) used to be
 * always_inline-expanded at every statement boundary (983 sites
 * in Ledger, most inside huge ui functions), although it runs
 * only when n3g_tick_slow is set. Outline it once; the hot shell
 * keeps the exact fast path (single load+branch, plus the line
 * store in _at) and the slow path is byte-for-byte the old body.
 * Ledger: text -7%, C compile -9%, runtime neutral (closure/
 * matmul/map-get/fib within A/A noise). */
N3G_COLD void n3g_stmt_tick_slow(void){
    N3GFrame* fr=n3g_call_depth>0?&n3g_frames[n3g_call_depth-1]:NULL;
    n3g_tmps_reset(fr?fr->temps:NULL,fr&&fr->temps&&fr->desc?(size_t)fr->desc->nt:0);
}
N3G_COLD void n3g_stmt_tick_slow_depth(int depth){
    N3GFrame* fr=&n3g_frames[depth];
    n3g_tmps_reset(fr->temps,fr->temps&&fr->desc?(size_t)fr->desc->nt:0);
}
N3G_HOT void n3g_stmt_tick(void){
    if(!n3g_tick_slow)return;
    n3g_stmt_tick_slow();
}
/* Maturita2 A tick_at: the frontend emits the statement line at
   every statement boundary. Boxed/agent statements keep the exact
   old tick (GC safepoint / ops budget) plus one int store; native
   statements, which used to emit nothing, emit only the line store
   (position where an error can occur, no GC/agent work). Native-
   signature functions address their frame by the hidden depth. */
N3G_HOT void n3g_stmt_tick_at(int line){
    if(n3g_call_depth>0)n3g_frame_line[n3g_call_depth-1]=line;
    if(!n3g_tick_slow)return;
    n3g_stmt_tick_slow();
}
N3G_HOT void n3g_tick_at(int line){
#if defined(NOD3_PACK_THREAD)
    n3g_cancel_check();
#endif
    if(n3g_call_depth>0)n3g_frame_line[n3g_call_depth-1]=line;
}
N3G_HOT void n3g_tick_at_depth(int depth,int line){
#if defined(NOD3_PACK_THREAD)
    n3g_cancel_check();
#endif
    n3g_frame_line[depth]=line;
}
static inline void n3g_stmt_tick_at_depth(int depth,int line){
    n3g_frame_line[depth]=line;
    if(!n3g_tick_slow)return;
    n3g_stmt_tick_slow_depth(depth);
}
/* Blocco A2: GC/agent tick without the line store, for a
   statement whose line is already stored in the frame (same
   line as the previous statement) or which provably cannot
   error. Agent ops counting is identical: the tick still runs. */
static inline void n3g_stmt_tick_depth(int depth){
    if(!n3g_tick_slow)return;
    n3g_stmt_tick_slow_depth(depth);
}
/* Enter for native-only functions: no GC roots. Only the
 * descriptor is stored (error traces; its nl/nt are 0, so the
 * GC scan and statement tick touch no roots even if locals/temps
 * hold stale pointers from a previous boxed activation -- boxed
 * functions also clear them on every return path, descriptor and
 * line stay for the error trace). */
static inline void n3g_enter_native_desc(const N3GFrameDesc* desc){
#if defined(NOD3_PACK_THREAD)
    n3g_cancel_check();
#endif
    if(n3g_call_depth>=256)n3g_error("recursion depth exceeded");
    n3g_frames[n3g_call_depth].desc=desc;
    n3g_frame_line[n3g_call_depth]=desc->line;
    n3g_call_depth++;
}
static inline void n3g_enter_native_at(const char* name,
                                       const char* file,int line){
#if defined(NOD3_PACK_THREAD)
    n3g_cancel_check();
#endif
    if(n3g_call_depth>=256)n3g_error("recursion depth exceeded");
    n3g_legacy_desc[n3g_call_depth]=(N3GFrameDesc){name,file,line,0,0};
    n3g_frames[n3g_call_depth].desc=&n3g_legacy_desc[n3g_call_depth];
    n3g_frame_line[n3g_call_depth]=line;
    n3g_call_depth++;
}
static inline void n3g_enter_native(const char* name){
    n3g_enter_native_at(name,NULL,0);
}
static inline void n3g_roots_register_desc(const N3GFrameDesc* desc,
                                           N3GValue* locals,
                                           N3GValue* temps){
    if(n3g_call_depth<=0)n3g_error("GC roots outside function");
    N3GFrame* fr=&n3g_frames[n3g_call_depth-1];
    fr->locals=locals;fr->temps=temps;fr->desc=desc;
}
static inline void n3g_roots_register(N3GValue* locals,size_t nl,N3GValue* temps,size_t nt){
    if(n3g_call_depth<=0)n3g_error("GC roots outside function");
    N3GFrame* fr=&n3g_frames[n3g_call_depth-1];
    fr->locals=locals;fr->temps=temps;
    /* Root counts live in the descriptor now. A legacy frame's
     * descriptor is its per-depth mutable slot, so update it; a
     * const frontend descriptor must already carry these counts
     * (the frontend emits roots_register_desc there), anything
     * else is a defined mismatch, never a const write. */
    if(fr->desc>=&n3g_legacy_desc[0]&&fr->desc<&n3g_legacy_desc[256]){
        N3GFrameDesc* d=(N3GFrameDesc*)fr->desc;
        d->nl=(int)nl;d->nt=(int)nt;
    }else if(!fr->desc||fr->desc->nl!=(int)nl||fr->desc->nt!=(int)nt)
        n3g_error("GC roots descriptor mismatch");
}
N3G_COLD N3GValue n3g_return(N3GValue v,const char* type);
N3G_COLD N3GValue n3g_typed(N3GValue v, const char* type) {
    if(!strcmp(type,"any")) return v;
    int ok=(!strcmp(type,"num") && v.kind==N3G_NUMBER) || (!strcmp(type,"int") && v.kind==N3G_NUMBER && floor(v.as.number)==v.as.number && fabs(v.as.number)<=9007199254740991.0)
        || (!strcmp(type,"bool") && v.kind==N3G_BOOLEAN) || (!strcmp(type,"str") && v.kind==N3G_STRING)
        || (!strcmp(type,"list") && v.kind==N3G_LIST) || (!strcmp(type,"map") && v.kind==N3G_MAP)
        || (!strcmp(type,"handle") && v.kind==N3G_NUMBER && floor(v.as.number)==v.as.number && v.as.number>=-9007199254740991.0 && v.as.number<=9007199254740991.0)
        || (!strcmp(type,"bytes") && v.kind==N3G_LIST)
        || (!strcmp(type,"i32") && v.kind==N3G_NUMBER && floor(v.as.number)==v.as.number && v.as.number>=-2147483648.0 && v.as.number<=2147483647.0)
        || (!strcmp(type,"f32") && v.kind==N3G_NUMBER)
        || (!strcmp(type,"nil") && v.kind==N3G_NIL) || (!strcmp(type,"fn") && v.kind==N3G_FUNCTION)
        || (v.kind==N3G_RECORD && !strcmp(type,v.as.record->nominal_type));
    if(!ok) {char buf[160];snprintf(buf,sizeof(buf),"type mismatch: expected %s",type);n3g_error(buf);}
    return v;
}
N3G_COLD N3GValue n3g_return(N3GValue v,const char* type){
    N3GValue result=n3g_typed(v,type);
    if(n3g_call_depth<=0)n3g_error("return outside function");
    {N3GFrame* fr=&n3g_frames[--n3g_call_depth];
     fr->locals=NULL;fr->temps=NULL;}
    return result;
}
/* Fast typed checks: emitted when the frontend knows the expected type
 * statically, avoiding strcmp dispatch in n3g_typed on hot paths. */
N3G_HOT N3GValue n3g_check_int(N3GValue v){
    if(v.kind!=N3G_NUMBER||trunc(v.as.number)!=v.as.number||!(fabs(v.as.number)<=9007199254740991.0))
        n3g_error("type mismatch: expected int");
    return v;
}
static inline N3GValue n3g_check_num(N3GValue v){
    if(v.kind!=N3G_NUMBER)n3g_error("type mismatch: expected num");
    return v;
}
static inline N3GValue n3g_check_bool(N3GValue v){
    if(v.kind!=N3G_BOOLEAN)n3g_error("type mismatch: expected bool");
    return v;
}
static inline N3GValue n3g_check_str(N3GValue v){
    if(v.kind!=N3G_STRING)n3g_error("type mismatch: expected str");
    return v;
}
N3G_HOT N3GValue n3g_check_list(N3GValue v){
    if(v.kind!=N3G_LIST)n3g_error("type mismatch: expected list");
    return v;
}
static inline N3GValue n3g_check_map(N3GValue v){
    if(v.kind!=N3G_MAP)n3g_error("type mismatch: expected map");
    return v;
}
N3G_HOT N3GValue n3g_check_fn(N3GValue v){
    if(v.kind!=N3G_FUNCTION)n3g_error("type mismatch: expected fn");
    return v;
}
static inline N3GValue n3g_check_nil(N3GValue v){
    if(v.kind!=N3G_NIL)n3g_error("type mismatch: expected nil");
    return v;
}
N3G_HOT N3GValue n3g_return_fast(N3GValue v){
    if(n3g_call_depth<=0)n3g_error("return outside function");
    {N3GFrame* fr=&n3g_frames[--n3g_call_depth];
     fr->locals=NULL;fr->temps=NULL;}
    return v;
}
static inline N3GValue n3g_return_int(N3GValue v){
    return n3g_return_fast(n3g_check_int(v));
}
/* Native-signature functions (all params/return int/num/bool) return
 * unboxed; the frame pop is the same as n3g_return_fast. */
static inline double n3g_leave_double(double v){
    if(n3g_call_depth<=0)n3g_error("return outside function");
    {N3GFrame* fr=&n3g_frames[--n3g_call_depth];
     fr->locals=NULL;fr->temps=NULL;}
    return v;
}
static inline int n3g_leave_bool(int v){
    if(n3g_call_depth<=0)n3g_error("return outside function");
    {N3GFrame* fr=&n3g_frames[--n3g_call_depth];
     fr->locals=NULL;fr->temps=NULL;}
    return !!v;
}
static inline double n3g_div_fast(double x,double y){
    if(y==0)n3g_error("division by zero");
    return x/y;
}
static inline double n3g_mod_fast(double x,double y){
    if(y==0)n3g_error("modulo by zero");
    if(trunc(x)!=x||trunc(y)!=y)n3g_error("modulo needs integers");
    return fmod(x,y);
}
/* SUPERARE blocco1: scalar (unboxed) expression helpers. The frontend
 * emits these when it has proved operand kinds statically; error
 * messages and domain contracts are identical to the boxed paths. */
N3G_HOT double n3g_finite_d(double x){
    if(!isfinite(x))n3g_error("non-finite numeric result");
    return x;
}
/* Integer-valued x (proved by frontend) bound to the safe-int range:
 * one compare instead of floor+kind+bound. NaN cannot occur from
 * finite integer operands under +,-,*; inf is caught by the bound. */
static inline double n3g_int_bound_d(double x){
    /* |x|<=2^53-1 as one unsigned compare on the IEEE bits (monotonic
     * for non-negative doubles; inf/nan bits sort above the bound).
     * Measured ~1.6x faster than fabs+comisd in the 10M loop on
     * EPYC/GCC -O2: integer cmp beats the FP compare+branch pair. */
    unsigned long long bits;
    memcpy(&bits,&x,sizeof(bits));
    if((bits&0x7fffffffffffffffull)>0x433fffffffffffffull)
        n3g_error("type mismatch: expected int");
    return x;
}
static inline double n3g_check_int_d(double x){
    if(trunc(x)!=x||!(fabs(x)<=9007199254740991.0))
        n3g_error("type mismatch: expected int");
    return x;
}

/* SUPERARE2 blocco1: proved int64 locals. A NOD3 `int` value is an
 * exact integer in +/-(2^53-1) (the PE64 backend already stores it
 * in a machine int64 with the same bound). The General backend now
 * stores int locals/params/returns in long long too. An integer
 * expression carries N3GI64: exact=1 means i is the value and
 * |i|<=2^53-1; exact=0 means the exact integer result crossed the
 * safe bound in an intermediate step and d holds precisely the
 * IEEE-double value the previous double codegen would have
 * produced (so cancellation back into range, comparisons and
 * printing above the bound keep the old semantics bit for bit).
 * Crossing is never an error by itself and never UB: +,- of exact
 * operands fit int64 (<=2*(2^53-1)), * is range-checked before it
 * can overflow (widening where the C compiler offers it, a division
 * pre-check otherwise, e.g. MSVC). Only assignment/parameter/return
 * to an `int` slot bound-checks, with the same error as before.
 * A double result that lands back inside the bound is re-exactified:
 * inside +/-(2^53-1) the int64 and double values are identical. */
#define N3G_SAFE_INT 9007199254740991LL
typedef struct { long long i; double d; int exact; } N3GI64;
static inline N3GI64 n3g_i64_exact(long long i){
    N3GI64 v;v.i=i;v.d=0;v.exact=1;return v;
}
static inline N3GI64 n3g_i64_wrap(double d){
    /* Fast exact path: |d|<=2^53-1 by one unsigned compare on the
     * IEEE bits (as n3g_int_bound_d), then integer-valued iff the
     * int64 round-trip is the identity. Fractional in-bound,
     * past-bound, inf and NaN all fall through to the exact
     * previous semantics below. */
    unsigned long long bits;memcpy(&bits,&d,sizeof(bits));
    if((bits&0x7fffffffffffffffull)<=0x433fffffffffffffull){
        long long i=(long long)d;
        if((double)i==d)return n3g_i64_exact(i);
    }
    if(!isfinite(d))n3g_error("non-finite numeric result");
    N3GI64 v;v.i=0;v.d=d;v.exact=0;return v;
}
static inline double n3g_i64_double(N3GI64 v){
    return v.exact?(double)v.i:v.d;
}
/* Cold slow paths are out of line: the hot exact path stays a few
 * instructions, which also keeps native functions small enough for
 * the C compiler to partially inline recursive ones. */
N3G_COLD long long n3g_i64_value_slow(N3GI64 v){
    return (long long)n3g_check_int_d(v.d);
}
static inline long long n3g_i64_value(N3GI64 v){
    if(v.exact)return v.i;
    return n3g_i64_value_slow(v);
}
N3G_COLD N3GI64 n3g_i64_checked_slow(N3GI64 v){
    return n3g_i64_exact((long long)n3g_check_int_d(v.d));
}
static inline N3GI64 n3g_i64_checked(N3GI64 v){
    if(v.exact)return v;
    return n3g_i64_checked_slow(v);
}
static inline long long n3g_check_int_i64(N3GValue v){
    return (long long)n3g_check_int(v).as.number;
}
N3G_COLD N3GI64 n3g_iadd_slow(N3GI64 a,N3GI64 b){
    return n3g_i64_wrap(n3g_i64_double(a)+n3g_i64_double(b));
}
N3G_HOT N3GI64 n3g_iadd(N3GI64 a,N3GI64 b){
    if(a.exact&&b.exact){
        long long r=a.i+b.i; /* |r|<=2*(2^53-1): no overflow */
        if(r<=N3G_SAFE_INT&&r>=-N3G_SAFE_INT)return n3g_i64_exact(r);
    }
    return n3g_iadd_slow(a,b);
}
N3G_COLD N3GI64 n3g_isub_slow(N3GI64 a,N3GI64 b){
    return n3g_i64_wrap(n3g_i64_double(a)-n3g_i64_double(b));
}
static inline N3GI64 n3g_isub(N3GI64 a,N3GI64 b){
    if(a.exact&&b.exact){
        long long r=a.i-b.i; /* |r|<=2*(2^53-1): no overflow */
        if(r<=N3G_SAFE_INT&&r>=-N3G_SAFE_INT)return n3g_i64_exact(r);
    }
    return n3g_isub_slow(a,b);
}
N3G_COLD N3GI64 n3g_imul_slow(N3GI64 a,N3GI64 b){
    return n3g_i64_wrap(n3g_i64_double(a)*n3g_i64_double(b));
}
N3G_HOT N3GI64 n3g_imul(N3GI64 a,N3GI64 b){
    /* Small operands: product provably inside the safe bound,
     * plain int64 multiply instead of the __int128 widening
     * check (measured on matmul's pair path). Larger exact
     * operands take the exact previous path below. */
    if(a.exact&&b.exact&&
       (unsigned long long)(a.i+94906265LL)<=189812530ULL&&
       (unsigned long long)(b.i+94906265LL)<=189812530ULL)
        return n3g_i64_exact(a.i*b.i);
    if(a.exact&&b.exact){
#if defined(__SIZEOF_INT128__)
        __int128 r=(__int128)a.i*(__int128)b.i;
        if(r<=(__int128)N3G_SAFE_INT&&r>=-(__int128)N3G_SAFE_INT)
            return n3g_i64_exact((long long)r);
#else
        long long x=a.i<0?-a.i:a.i,y=b.i<0?-b.i:b.i;
        if(y==0||x<=N3G_SAFE_INT/y)return n3g_i64_exact(a.i*b.i);
#endif
    }
    return n3g_imul_slow(a,b);
}
static inline N3GI64 n3g_ineg(N3GI64 a){
    if(a.exact)return n3g_i64_exact(-a.i);
    return n3g_i64_wrap(-a.d);
}
static inline N3GI64 n3g_iabs(N3GI64 a){
    if(a.exact)return n3g_i64_exact(a.i<0?-a.i:a.i);
    return n3g_i64_wrap(fabs(a.d));
}
N3G_COLD N3GI64 n3g_imod_slow(N3GI64 a,N3GI64 b){
    return n3g_i64_wrap(n3g_mod_fast(n3g_i64_double(a),
                                     n3g_i64_double(b)));
}
static inline N3GI64 n3g_imod(N3GI64 a,N3GI64 b){
    if(a.exact&&b.exact){
        if(b.i==0)n3g_error("modulo by zero");
        /* C % truncates toward zero, exactly like fmod on integers;
         * |a.i|<=2^53-1 so a.i%-1 cannot overflow. */
        return n3g_i64_exact(a.i%b.i);
    }
    return n3g_imod_slow(a,b);
}
/* Fused op+bound-check for int-demand contexts (assignment, int
 * parameter, int return): one branch, no pair construction. The
 * slow path recomputes through the pair helpers, so crossing and
 * cancellation semantics are identical. */
N3G_COLD long long n3g_iadd_checked_slow(N3GI64 a,N3GI64 b){
    return n3g_i64_value(n3g_iadd_slow(a,b));
}
static inline long long n3g_iadd_checked(N3GI64 a,N3GI64 b){
    if(a.exact&&b.exact){
        long long r=a.i+b.i;
        /* One unsigned compare for the symmetric bound (r cannot
         * overflow int64: |a.i|,|b.i| <= 2^53-1). */
        if((unsigned long long)(r+N3G_SAFE_INT)<=
           2ULL*(unsigned long long)N3G_SAFE_INT)return r;
    }
    return n3g_iadd_checked_slow(a,b);
}
N3G_COLD long long n3g_isub_checked_slow(N3GI64 a,N3GI64 b){
    return n3g_i64_value(n3g_isub_slow(a,b));
}
static inline long long n3g_isub_checked(N3GI64 a,N3GI64 b){
    if(a.exact&&b.exact){
        long long r=a.i-b.i;
        if((unsigned long long)(r+N3G_SAFE_INT)<=
           2ULL*(unsigned long long)N3G_SAFE_INT)return r;
    }
    return n3g_isub_checked_slow(a,b);
}
N3G_COLD long long n3g_imul_checked_slow(N3GI64 a,N3GI64 b){
    return n3g_i64_value(n3g_imul_slow(a,b));
}
static inline long long n3g_imul_checked(N3GI64 a,N3GI64 b){
    if(a.exact&&b.exact){
#if defined(__SIZEOF_INT128__)
        __int128 r=(__int128)a.i*(__int128)b.i;
        if(r<=(__int128)N3G_SAFE_INT&&r>=-(__int128)N3G_SAFE_INT)
            return (long long)r;
#else
        long long x=a.i<0?-a.i:a.i,y=b.i<0?-b.i:b.i;
        if(y==0||x<=N3G_SAFE_INT/y)return a.i*b.i;
#endif
    }
    return n3g_imul_checked_slow(a,b);
}
/* Same, with both operands proved exact by the frontend: plain
 * long long in, plain long long out, no pair anywhere. */
static inline long long n3g_iadd_checked_ll(long long a,long long b){
    long long r=a+b;
    if((unsigned long long)(r+N3G_SAFE_INT)<=
       2ULL*(unsigned long long)N3G_SAFE_INT)return r;
    return n3g_iadd_checked_slow(n3g_i64_exact(a),n3g_i64_exact(b));
}
static inline long long n3g_isub_checked_ll(long long a,long long b){
    long long r=a-b;
    if((unsigned long long)(r+N3G_SAFE_INT)<=
       2ULL*(unsigned long long)N3G_SAFE_INT)return r;
    return n3g_isub_checked_slow(n3g_i64_exact(a),n3g_i64_exact(b));
}
static inline long long n3g_imul_checked_ll(long long a,long long b){
#if defined(__SIZEOF_INT128__)
    __int128 r=(__int128)a*(__int128)b;
    if(r<=(__int128)N3G_SAFE_INT&&r>=-(__int128)N3G_SAFE_INT)
        return (long long)r;
#else
    long long x=a<0?-a:a,y=b<0?-b:b;
    if(y==0||x<=N3G_SAFE_INT/y)return a*b;
#endif
    return n3g_imul_checked_slow(n3g_i64_exact(a),n3g_i64_exact(b));
}
/* One-sided variants: range analysis proved the other side cannot
 * leave the bound (e.g. n-1 for int n can only underflow). */
N3G_HOT long long n3g_iadd_checked_ll_hi(long long a,long long b){
    long long r=a+b;
    if(r<=N3G_SAFE_INT)return r;
    return n3g_iadd_checked_slow(n3g_i64_exact(a),n3g_i64_exact(b));
}
static inline long long n3g_iadd_checked_ll_lo(long long a,long long b){
    long long r=a+b;
    if(r>=-N3G_SAFE_INT)return r;
    return n3g_iadd_checked_slow(n3g_i64_exact(a),n3g_i64_exact(b));
}
static inline long long n3g_isub_checked_ll_hi(long long a,long long b){
    long long r=a-b;
    if(r<=N3G_SAFE_INT)return r;
    return n3g_isub_checked_slow(n3g_i64_exact(a),n3g_i64_exact(b));
}
static inline long long n3g_isub_checked_ll_lo(long long a,long long b){
    long long r=a-b;
    if(r>=-N3G_SAFE_INT)return r;
    return n3g_isub_checked_slow(n3g_i64_exact(a),n3g_i64_exact(b));
}
static inline long long n3g_imul_checked_ll_hi(long long a,long long b){
#if defined(__SIZEOF_INT128__)
    __int128 r=(__int128)a*(__int128)b;
    if(r<=(__int128)N3G_SAFE_INT)return (long long)r;
#else
    if(a==0||b==0)return 0;
    if((a>0)==(b>0)){
        long long x=a<0?-a:a,y=b<0?-b:b;
        if(x<=N3G_SAFE_INT/y)return a*b;
    }else return a*b; /* negative product, range-proved below */
#endif
    return n3g_imul_checked_slow(n3g_i64_exact(a),n3g_i64_exact(b));
}
static inline long long n3g_imul_checked_ll_lo(long long a,long long b){
#if defined(__SIZEOF_INT128__)
    __int128 r=(__int128)a*(__int128)b;
    if(r>=-(__int128)N3G_SAFE_INT)return (long long)r;
#else
    if(a==0||b==0)return 0;
    if((a>0)!=(b>0)){
        long long x=a<0?-a:a,y=b<0?-b:b;
        if(x<=N3G_SAFE_INT/y)return a*b;
    }else return a*b; /* positive product, range-proved above */
#endif
    return n3g_imul_checked_slow(n3g_i64_exact(a),n3g_i64_exact(b));
}
/* Boxed operand in int arithmetic (e.g. totale + a[i]): extract
 * with the same errors as the old double path ("expected a number"
 * for non-numbers; a non-integer or past-bound number flows through
 * the pair as a double and only fails an int-demand check). */
N3G_HOT N3GI64 n3g_i64_from_number(N3GValue v){
    if(v.kind!=N3G_NUMBER)n3g_error("expected a number");
    return n3g_i64_wrap(v.as.number);
}
static inline N3GI64 n3g_iadd_boxed(N3GI64 a,N3GValue b){
    return n3g_iadd(a,n3g_i64_from_number(b));
}
static inline N3GI64 n3g_isub_boxed(N3GI64 a,N3GValue b){
    return n3g_isub(a,n3g_i64_from_number(b));
}
static inline N3GI64 n3g_isub_boxed_r(N3GValue a,N3GI64 b){
    return n3g_isub(n3g_i64_from_number(a),b);
}
static inline N3GI64 n3g_imul_boxed(N3GI64 a,N3GValue b){
    return n3g_imul(a,n3g_i64_from_number(b));
}
static inline N3GI64 n3g_iadd_boxed_r(N3GValue a,N3GI64 b){
    return n3g_iadd(n3g_i64_from_number(a),b);
}
static inline N3GI64 n3g_imul_boxed_r(N3GValue a,N3GI64 b){
    return n3g_imul(n3g_i64_from_number(a),b);
}
static inline long long n3g_iadd_checked_boxed(N3GI64 a,N3GValue b){
    return n3g_iadd_checked(a,n3g_i64_from_number(b));
}
static inline long long n3g_isub_checked_boxed(N3GI64 a,N3GValue b){
    return n3g_isub_checked(a,n3g_i64_from_number(b));
}
static inline long long n3g_isub_checked_boxed_r(N3GValue a,N3GI64 b){
    return n3g_isub_checked(n3g_i64_from_number(a),b);
}
static inline long long n3g_imul_checked_boxed(N3GI64 a,N3GValue b){
    return n3g_imul_checked(a,n3g_i64_from_number(b));
}
static inline long long n3g_iadd_checked_boxed_r(N3GValue a,N3GI64 b){
    return n3g_iadd_checked(n3g_i64_from_number(a),b);
}
static inline long long n3g_imul_checked_boxed_r(N3GValue a,N3GI64 b){
    return n3g_imul_checked(n3g_i64_from_number(a),b);
}
/* Native-signature functions receive their frame depth as a hidden
 * first parameter (SUPERARE2): the recursion check and the leave
 * need no load of the global counter, breaking the store-to-load
 * chain through n3g_call_depth on recursive calls. The global is
 * still stored on enter/leave so boxed callees, GC frame scans and
 * error traces see exactly the same state as before. */
N3G_HOT void n3g_enter_depth_desc(int depth,
                                      const N3GFrameDesc* desc){
#if defined(NOD3_PACK_THREAD)
    n3g_cancel_check();
#endif
    if(depth>=256)n3g_error("recursion depth exceeded");
    n3g_frames[depth].desc=desc;
    n3g_frame_line[depth]=desc->line;
    n3g_call_depth=depth+1;
}
static inline void n3g_enter_depth_at(int depth,const char* name,
                                      const char* file,int line){
#if defined(NOD3_PACK_THREAD)
    n3g_cancel_check();
#endif
    if(depth>=256)n3g_error("recursion depth exceeded");
    n3g_legacy_desc[depth]=(N3GFrameDesc){name,file,line,0,0};
    n3g_frames[depth].desc=&n3g_legacy_desc[depth];
    n3g_frame_line[depth]=line;
    n3g_call_depth=depth+1;
}
static inline void n3g_enter_depth(int depth,const char* name){
    n3g_enter_depth_at(depth,name,NULL,0);
}
N3G_HOT long long n3g_leave_i64_depth(int depth,long long v){
    n3g_call_depth=depth;return v;
}
static inline double n3g_leave_double_depth(int depth,double v){
    n3g_call_depth=depth;return v;
}
static inline int n3g_leave_bool_depth(int depth,int v){
    n3g_call_depth=depth;return !!v;
}
static inline long long n3g_leave_i64(long long v){
    if(n3g_call_depth<=0)n3g_error("return outside function");
    {N3GFrame* fr=&n3g_frames[--n3g_call_depth];
     fr->locals=NULL;fr->temps=NULL;}
    return v;
}
static inline long long n3g_leave_i64_fast(long long v){
    if(n3g_call_depth<=0)n3g_error("return outside function");
    n3g_call_depth--;return v;
}
/* SUPERARE2 idiom-loop guard: while(i<=n){acc=acc+i;i=i+step;} (or
 * acc-i, or i<n). Returns 1 only when every intermediate acc value
 * and every i increment provably stays inside +/-(2^53-1), so the
 * unchecked int64 for-loop is value- and error-identical to the
 * checked loop: |partial sum| <= count*max|term|, terms lie between
 * i and n, final i = i+count*step must itself fit the bound (the
 * last increment is an int assignment in the source). Otherwise 0
 * and the caller runs the checked loop, which reproduces the exact
 * assignment error at the exact iteration. All arithmetic here is
 * overflow-free: acc/i/n are within +/-(2^53-1), step is a positive
 * literal within the bound, count*step <= (n-i)+step <= 3*(2^53-1). */
static inline int n3g_count_loop_ok(long long acc,long long i,
                                    long long n,long long step,int lt){
    if(lt?i>=n:i>n)return 1; /* zero iterations either way */
    long long count=lt?(n-1-i)/step+1:(n-i)/step+1;
    long long final_i=i+count*step;
    if(final_i>N3G_SAFE_INT)return 0;
    long long ai=i<0?-i:i,an=n<0?-n:n;
    long long maxterm=ai>an?ai:an;
    long long room=N3G_SAFE_INT-(acc<0?-acc:acc);
    if(maxterm>0&&count>room/maxterm)return 0;
    return 1;
}
/* Blocco A2: count loop with a per-iteration term factor*i
   (acc = acc + i + i, acc = acc + 3*i, ...; factor 1..16 from
   the frontend). Same proof with the room divided by factor
   first, so no product can overflow: count*factor*maxterm
   <= room, every partial sum stays within the bound, and
   factor*i itself fits int64 (|i| <= 2^53-1, factor <= 16). */
static inline int n3g_count_loop_ok_k(long long acc,long long i,
                                      long long n,long long step,
                                      int lt,long long factor){
    if(lt?i>=n:i>n)return 1;
    long long count=lt?(n-1-i)/step+1:(n-i)/step+1;
    long long final_i=i+count*step;
    if(final_i>N3G_SAFE_INT)return 0;
    long long ai=i<0?-i:i,an=n<0?-n:n;
    long long maxterm=ai>an?ai:an;
    long long room=(N3G_SAFE_INT-(acc<0?-acc:acc))/factor;
    if(maxterm>0&&count>room/maxterm)return 0;
    return 1;
}
static inline double n3g_sqrt_d(double x){
    if(x<0)n3g_error("sqrt negative");
    return sqrt(x);
}
static inline double n3g_sin_d(double x){
    if(fabs(x)>1e7)n3g_error("trig argument too large");
    return sin(x);
}
static inline double n3g_cos_d(double x){
    if(fabs(x)>1e7)n3g_error("trig argument too large");
    return cos(x);
}
static inline double n3g_tan_d(double x){
    if(fabs(x)>1e7)n3g_error("trig argument too large");
    return tan(x);
}
static inline double n3g_asin_d(double x){
    if(x<-1||x>1)n3g_error("asin/acos domain: |x|<=1");
    return asin(x);
}
static inline double n3g_acos_d(double x){
    if(x<-1||x>1)n3g_error("asin/acos domain: |x|<=1");
    return acos(x);
}
static inline double n3g_log_d(double x){
    if(x<=0)n3g_error("log of non-positive");
    return log(x);
}
static inline double n3g_log10_d(double x){
    if(x<=0)n3g_error("log of non-positive");
    return log10(x);
}
static inline double n3g_exp_d(double x){
    double r=exp(x);if(!isfinite(r))n3g_error("exp overflow");
    return r;
}
static inline double n3g_sinh_d(double x){
    double r=sinh(x);if(!isfinite(r))n3g_error("hyperbolic overflow");
    return r;
}
static inline double n3g_cosh_d(double x){
    double r=cosh(x);if(!isfinite(r))n3g_error("hyperbolic overflow");
    return r;
}
static inline double n3g_pow_d(double x,double y){
    if(y==0)return 1;
    if(x==0){if(y<0)n3g_error("pow: zero to negative power");
    return 0;}
    if(x<0&&trunc(y)!=y)n3g_error("pow: negative base, non-integer exponent");
    double r=pow(x,y);
    if(!isfinite(r))n3g_error("pow overflow");
    return r;
}
/* Leave for native-only functions: frame was zeroed by n3g_enter and
 * no roots were ever registered, so popping is just the depth. */
static inline double n3g_leave_double_fast(double v){
    if(n3g_call_depth<=0)n3g_error("return outside function");
    n3g_call_depth--;return v;
}
static inline int n3g_leave_bool_fast(int v){
    if(n3g_call_depth<=0)n3g_error("return outside function");
    n3g_call_depth--;return !!v;
}
/* Function values (closures): id indexes the generated dispatch,
 * env is the capture list (cells for var/param captures, values for
 * let captures). Created only by compiler-desugared code. */
N3G_COLD N3GValue n3g_fn_new(N3GValue id,N3GValue arity,N3GValue env){
    if(id.kind!=N3G_NUMBER||arity.kind!=N3G_NUMBER||env.kind!=N3G_LIST)
        n3g_error("invalid function value construction");
    N3GValue v=n3g_nil();v.kind=N3G_FUNCTION;
    v.as.function=(N3GFunction*)n3g_malloc(sizeof(N3GFunction));
    v.as.function->id=(int)id.as.number;
    v.as.function->arity=(int)arity.as.number;
    v.as.function->env=env;return v;
}
/* Inline audit: arity-error formatting outlined; the dispatch
 * fast path below is unchanged, the error text identical. */
N3G_COLD_NORETURN void n3g_fn_arity_error(N3GValue f,N3GValue argc){
    char buf[128];snprintf(buf,sizeof(buf),
        "function arity mismatch: expected %d argument(s), got %d",
        f.as.function->arity,argc.kind==N3G_NUMBER?(int)argc.as.number:-1);
    n3g_error(buf);
}
N3G_HOT N3GValue n3g_fn_id(N3GValue f,N3GValue argc){
    if(f.kind!=N3G_FUNCTION)n3g_error("call requires a function value");
    if(argc.kind!=N3G_NUMBER||(int)argc.as.number!=f.as.function->arity)
        n3g_fn_arity_error(f,argc);
    /* Negative id = top-level reference; decode for dispatch. */
    return n3g_num(f.as.function->id<0?-f.as.function->id-1
                                      :f.as.function->id);
}
N3G_HOT N3GValue n3g_fn_env(N3GValue f){
    if(f.kind!=N3G_FUNCTION)n3g_error("call requires a function value");
    return f.as.function->env;
}
N3G_COLD N3GValue n3g_check_value(N3GValue v,const char* type){
    return n3g_typed(v,type);
}
static inline const char* n3g_type(N3GValue v) { const char* names[]={"nil","num","bool","str","list","map","record","fn"};
    return v.kind==N3G_RECORD?v.as.record->nominal_type:names[v.kind]; }
N3G_COLD void n3g_printvalue(N3GValue v) {
    switch(v.kind) {case N3G_NIL: fputs("nil",stdout);break;case N3G_NUMBER:printf("%.15g",v.as.number);break;
    case N3G_BOOLEAN:fputs(v.as.boolean?"true":"false",stdout);break;case N3G_STRING:fwrite(n3g_str_flat_c(v.as.str),1,n3g_str_len_c(v.as.str),stdout);break;
    case N3G_LIST:printf("<list:%zu>",v.as.list->len);break;case N3G_MAP:printf("<map:%u>",v.as.map->len);break;
    case N3G_RECORD:printf("<%s>",v.as.record->nominal_type);break;case N3G_FUNCTION:fputs("<fn>",stdout);break;}
}
N3G_COLD char* n3g_text(N3GValue v) {
    if(v.kind==N3G_STRING) return (char*)n3g_copy_len_interned(n3g_str_flat_c(v.as.str),n3g_str_len_c(v.as.str));
    char buf[96];
    if(v.kind==N3G_NUMBER) snprintf(buf,sizeof(buf),"%.15g",v.as.number);
    else if(v.kind==N3G_BOOLEAN) snprintf(buf,sizeof(buf),"%s",v.as.boolean?"true":"false");
    else if(v.kind==N3G_NIL) snprintf(buf,sizeof(buf),"nil");
    else snprintf(buf,sizeof(buf),"<%s>",n3g_type(v));
    return n3g_copy(buf);
}
N3G_COLD int n3g_equal(N3GValue a,N3GValue b) {
    if(a.kind!=b.kind)return 0;
    switch(a.kind) {case N3G_NIL:return 1;case N3G_NUMBER:return a.as.number==b.as.number;case N3G_BOOLEAN:return a.as.boolean==b.as.boolean;
    case N3G_STRING:return a.as.str==b.as.str||(n3g_str_len_c(a.as.str)==n3g_str_len_c(b.as.str)&&!memcmp(n3g_str_flat_c(a.as.str),n3g_str_flat_c(b.as.str),n3g_str_len_c(a.as.str)));case N3G_LIST:return a.as.list==b.as.list;case N3G_MAP:return a.as.map==b.as.map;
    case N3G_RECORD:return a.as.record==b.as.record;
    case N3G_FUNCTION:return a.as.function==b.as.function||
        (a.as.function->id<0&&a.as.function->id==b.as.function->id);}
    return 0;
}
N3G_COLD N3GValue n3g_unary(const char* op,N3GValue a) {
    if(!strcmp(op,"!"))return n3g_bool(!n3g_truth(a));
    if(!strcmp(op,"-"))return n3g_num(-n3g_number(a));
    n3g_error("unknown unary operator");
}
N3G_COLD N3GValue n3g_binary(const char* op,N3GValue a,N3GValue b) {
    if(!strcmp(op,"=="))return n3g_bool(n3g_equal(a,b));
    if(!strcmp(op,"!="))return n3g_bool(!n3g_equal(a,b));
    if(!strcmp(op,"+") && a.kind==N3G_STRING && b.kind==N3G_STRING)
        return n3g_str_wrap(n3g_concat2_c(a.as.str,b.as.str));
    if((!strcmp(op,"<")||!strcmp(op,"<=")||!strcmp(op,">")||!strcmp(op,">="))&&a.kind==N3G_STRING&&b.kind==N3G_STRING) {
        size_t la=n3g_str_len_c(a.as.str),lb=n3g_str_len_c(b.as.str);
        int c=memcmp(n3g_str_flat_c(a.as.str),n3g_str_flat_c(b.as.str),la<lb?la:lb);
        if(!c)c=la<lb?-1:la>lb?1:0;
        return n3g_bool(!strcmp(op,"<")?c<0:!strcmp(op,"<=")?c<=0:!strcmp(op,">")?c>0:c>=0);
    }
    double x=n3g_number(a),y=n3g_number(b);
    if(!strcmp(op,"+"))return n3g_num(x+y);
    if(!strcmp(op,"-"))return n3g_num(x-y);
    if(!strcmp(op,"*"))return n3g_num(x*y);
    if(!strcmp(op,"/")) { if(y==0)n3g_error("division by zero");
    return n3g_num(x/y); }
    if(!strcmp(op,"%")) {if(y==0)n3g_error("modulo by zero");if(floor(x)!=x||floor(y)!=y)n3g_error("modulo needs integers");
    return n3g_num(fmod(x,y));}
    if(!strcmp(op,"<"))return n3g_bool(x<y);
    if(!strcmp(op,"<="))return n3g_bool(x<=y);
    if(!strcmp(op,">"))return n3g_bool(x>y);
    if(!strcmp(op,">="))return n3g_bool(x>=y);
    n3g_error("unknown binary operator");
}
static inline void n3g_push(N3GValue list,N3GValue item) {
    if(list.kind!=N3G_LIST)n3g_error("push requires list");
    N3GList* l=list.as.list;
    if(l->len>=1000000u)n3g_error("list too large");
    if(l->len==l->cap) {size_t cap=l->cap?l->cap*2:8;if(cap>1000000u)cap=1000000u;N3GValue* p=(N3GValue*)n3g_malloc(cap*sizeof(N3GValue));if(l->len)memcpy(p,l->data,l->len*sizeof(N3GValue));l->data=p;l->cap=cap;}
    l->data[l->len++]=item;
}
/* Maturita2 A: hash index over insertion-ordered entries. Order,
   overwrite-in-place and missing-key=nil semantics are unchanged;
   only the search changes. Below the threshold the linear scan
   (pointer equality first: cached literal keys) beats hashing. */
#define N3G_MAP_INDEX_MIN 16
static inline int n3g_key_equal(const char* a,const char* b){
    if(a==b)return 1;
    size_t n=n3g_str_len_c(a);
    if(n!=n3g_str_len_c(b))return 0;
    if(n<=8){
        for(size_t i=0;i<n;++i)if(a[i]!=b[i])return 0;
        return 1;
    }
    return n3g_str_hash_c(a)==n3g_str_hash_c(b)&&
        !memcmp(n3g_str_flat_c(a),n3g_str_flat_c(b),n);
}
/* Returns entry index or -1. */
static inline long n3g_map_find(N3GMap* m,const char* k){
    if(m->index){
        size_t mask=m->icap-1;
        size_t i=(size_t)n3g_str_hash_c(k)&mask;
        for(;;){
            int32_t slot=m->index[i];
            if(!slot)return -1;
            if(n3g_key_equal(m->keys[slot-1],k))return (long)(slot-1);
            i=(i+1)&mask;
        }
    }
    for(size_t i=0;i<m->len;++i)
        if(m->keys[i]==k||n3g_key_equal(m->keys[i],k))return (long)i;
    return -1;
}
N3G_COLD void n3g_map_reindex(N3GMap* m,size_t icap){
    int32_t* index=(int32_t*)n3g_malloc(icap*sizeof(int32_t));
    memset(index,0,icap*sizeof(int32_t));
    size_t mask=icap-1;
    for(size_t e=0;e<m->len;++e){
        size_t i=(size_t)n3g_str_hash_c(m->keys[e])&mask;
        while(index[i])i=(i+1)&mask;
        index[i]=(int32_t)(e+1);
    }
    m->index=index;m->icap=(uint32_t)icap;
}
/* Map with the hash index pre-sized for cap entries: the
 * __strlist_op accumulators know an upper bound on distinct keys
 * up front, and growing the index 32->64->...->1024 through
 * repeated reindex (alloc + memset + rehash of every key so far)
 * was pure churn on the way to a size the caller already knew.
 * Declared accounting shift: the index block is charged at
 * creation, sized for cap rather than for the final key count
 * (at most one doubling larger than the growth path's). */
static inline N3GValue n3g_map_cap_indexed(size_t cap){
    N3GValue out=n3g_map_cap(cap);
    if(cap>=N3G_MAP_INDEX_MIN){
        /* icap = cap rounded up to a power of two, not cap/0.7:
         * the growth path's final index for the common key count
         * below cap is that size, and a larger, sparser index
         * measured slower on group_by (probes spread over twice
         * the cache footprint). Past 0.7 load the append path
         * reindexes exactly as before. */
        size_t icap=32;
        while(icap<cap)icap*=2;
        n3g_map_reindex(out.as.map,icap);
    }
    return out;
}
N3G_HOT N3GValue n3g_get(N3GValue collection,N3GValue key) {
    if(collection.kind==N3G_LIST) {size_t i=n3g_index(key);if(i>=collection.as.list->len)n3g_error("list index out of bounds");
    return collection.as.list->data[i];}
    if(collection.kind==N3G_MAP) {const char* k=n3g_string(key);
        long at=n3g_map_find(collection.as.map,k);
        return at<0?n3g_nil():collection.as.map->values[at];}
    n3g_error("indexing requires list or map");
}
/* Append a key known absent (n3g_set's insert half, shared with
 * the __strlist_op map accumulators so insertion order, growth,
 * index maintenance and the map cap are one implementation). */
static inline void n3g_map_append(N3GMap* m,const char* k,
                                  N3GValue value){
        if(m->len>=1000000u)n3g_error("map too large");
        if(m->len==m->cap) {size_t cap=m->cap?m->cap*2:8;if(cap>1000000u)cap=1000000u;
            /* Perf-runtime follow-up 11: growth storage is one fused
               block [keys|values] like the initial map_cap block,
               not two allocations: a 6-key JSON object (cap 4 -> 8)
               paid 3 allocations and 2 allocator headers per map.
               The collector marks m->keys (the block head); its
               m->values probe reads an interior word, never the
               magic anchor, and is ignored exactly as a fused
               interior pointer always was. Charged bytes drop by
               one 16-byte header per growth (declared accounting
               class); order/cap/values unchanged. */
            char* block=(char*)n3g_malloc(cap*sizeof(const char*)+
                                          cap*sizeof(N3GValue));
            const char** ks=(const char**)block;
            N3GValue* vs=(N3GValue*)(block+cap*sizeof(const char*));
            if(m->len){memcpy(ks,m->keys,m->len*sizeof(char*));memcpy(vs,m->values,m->len*sizeof(N3GValue));}m->keys=ks;m->values=vs;m->cap=(uint32_t)cap;}
        /* No key copy: strings are immutable and the GC marks
           map keys, so the shared pointer stays alive exactly as
           long as the map does (keys() already shared it). This
           removes one allocation per map insertion; literal keys
           also hit the pointer-equality fast path above. */
        m->keys[m->len]=k;m->values[m->len]=value;m->len++;
        if(m->index){
            if(m->len*10>m->icap*7){
                n3g_map_reindex(m,m->icap*2);
            }else{
                size_t mask=m->icap-1;
                size_t i=(size_t)n3g_str_hash_c(k)&mask;
                while(m->index[i])i=(i+1)&mask;
                m->index[i]=(int32_t)m->len; /* entry len-1, +1 */
            }
        }else if(m->len>=N3G_MAP_INDEX_MIN){
            size_t icap=32;
            while(m->len*10>icap*7)icap*=2;
            n3g_map_reindex(m,icap);
        }
}
static inline void n3g_set(N3GValue collection,N3GValue key,N3GValue value) {
    if(collection.kind==N3G_LIST) {size_t i=n3g_index(key);if(i>=collection.as.list->len)n3g_error("list index out of bounds");collection.as.list->data[i]=value;return;}
    if(collection.kind==N3G_MAP) {
        const char* k=n3g_string(key);N3GMap* m=collection.as.map;
        long at=n3g_map_find(m,k);
        if(at>=0){m->values[at]=value;return;}
        n3g_map_append(m,k,value);
        return;
    }
    n3g_error("set requires list or map");
}
/* Direct-emit hot builtins (CI #21): the frontend emits these instead of
 * the varargs strcmp dispatch for push/set/get/len/map/list(), so loops
 * over collections neither pay dispatch per element nor force the
 * optimizer to inline the dispatch body at every call site. Semantics
 * and error messages are identical to the n3g_builtin branches. */
static inline N3GValue n3g_b_push(N3GValue list,N3GValue item){
    n3g_push(list,item);return list;
}
static inline N3GValue n3g_b_set(N3GValue c,N3GValue k,N3GValue v){
    n3g_set(c,k,v);return c;
}
static inline N3GValue n3g_b_len(N3GValue a){
    if(a.kind==N3G_LIST)return n3g_num((double)a.as.list->len);
    if(a.kind==N3G_MAP)return n3g_num((double)a.as.map->len);
    if(a.kind==N3G_STRING)return n3g_num((double)n3g_str_len_c(a.as.str));
    n3g_error("len requires str/list/map");
}
static inline double n3g_len_d(N3GValue a){
    if(a.kind==N3G_LIST)return (double)a.as.list->len;
    if(a.kind==N3G_MAP)return (double)a.as.map->len;
    if(a.kind==N3G_STRING)return (double)n3g_str_len_c(a.as.str);
    n3g_error("len requires str/list/map");
}
static inline long long n3g_len_i(N3GValue a){
    if(a.kind==N3G_LIST)return (long long)a.as.list->len;
    if(a.kind==N3G_MAP)return (long long)a.as.map->len;
    if(a.kind==N3G_STRING)return (long long)n3g_str_len_c(a.as.str);
    n3g_error("len requires str/list/map");
}
/* Index with a proved-integer scalar index: same errors as n3g_get
 * (invalid index past 1e7, out of bounds past the end), one unsigned
 * compare for the bounds check itself. */
N3G_HOT N3GValue n3g_list_get_d(N3GValue collection,double index){
    if(collection.kind!=N3G_LIST)n3g_error("indexing requires list or map");
    if(index<0||index>10000000)n3g_error("invalid index");
    if((size_t)index>=collection.as.list->len)
        n3g_error("list index out of bounds");
    return collection.as.list->data[(size_t)index];
}
N3G_HOT N3GValue n3g_list_get_i(N3GValue collection,N3GI64 index){
    /* Fast path: exact index, list, in bounds -- the unsigned
     * compare folds the negative check into the bounds check
     * (a negative i is a huge size_t), and i<len with the
     * 1e6 list-length cap keeps i inside the 1e7 valid domain
     * (a separate i<=1e7 conjunct measured +29% on matmul:
     * it defeats the compiler's hoisting of the row load).
     * Every miss replays the original checks in the original
     * order, so each error message and its precedence (kind,
     * then invalid index, then bounds) are unchanged. */
    if(N3G_LIKELY(index.exact&&collection.kind==N3G_LIST&&
       (size_t)index.i<collection.as.list->len))
        return collection.as.list->data[(size_t)index.i];
    if(!index.exact)return n3g_list_get_d(collection,index.d);
    if(collection.kind!=N3G_LIST)n3g_error("indexing requires list or map");
    if(index.i<0||index.i>10000000)n3g_error("invalid index");
    n3g_error("list index out of bounds");
}
/* Exact-int element extraction without the pair wrap: the bits
 * compare is n3g_int_bound_d's (one unsigned compare proves
 * |d|<=2^53-1 and finite, so the int64 conversion cannot be UB),
 * and the round-trip compare proves integrality -- together
 * exactly the values n3g_i64_wrap/n3g_check_int accept as exact.
 * Returns 0 for anything else; callers then replay the original
 * boxed extraction, which raises the original error or flows
 * the fractional/past-bound value through as a double. */
N3G_HOT int n3g_value_exact_i64(N3GValue v,long long* out){
    if(v.kind!=N3G_NUMBER)return 0;
    double d=v.as.number;
    unsigned long long bits;
    memcpy(&bits,&d,sizeof(bits));
    /* |d|<=2^51 (bits of 2^51): inside this bound adding
     * 1.5*2^52 rounds to the nearest integer (IEEE round-to-
     * nearest, the same assumption n3g_int_bound_d's bits
     * compare already makes), so the round trip is an exact
     * integrality test and the conversion cannot be UB.
     * Above it the magic round trip has false positives
     * (negative fractional doubles past 2^51), so larger
     * exact ints simply miss here and the caller replays
     * the original extraction. Measured on matmul: this
     * add/sub/compare beats cvtt+cvtsi+compare per element. */
    if((bits&0x7fffffffffffffffull)>0x4320000000000000ull)return 0;
    if((d+6755399441055744.0)-6755399441055744.0!=d)return 0;
    *out=(long long)d;return 1;
}
/* Small exact int whose square stays inside the safe bound
 * (94906265^2<=2^53-1<94906266^2): a product of two of these
 * is exact in int64 with no overflow check at all. Same
 * magic integrality test, far inside its safe bound. */
N3G_HOT int n3g_value_small_i64(N3GValue v,long long* out){
    if(v.kind!=N3G_NUMBER)return 0;
    double d=v.as.number;
    unsigned long long bits;
    memcpy(&bits,&d,sizeof(bits));
    if((bits&0x7fffffffffffffffull)>0x4196a09e64000000ull)return 0;
    if((d+6755399441055744.0)-6755399441055744.0!=d)return 0;
    *out=(long long)d;return 1;
}
/* Perf residui follow-up: element load straight into an int context
 * (var aik: int = A[i]) or into int arithmetic (C[i] + aik*B[j]).
 * Exactly list_get_i followed by the same extraction the boxed path
 * applied (check_int: "type mismatch: expected int"; from_number:
 * "expected a number", fractional/past-bound values flow through
 * the pair as a double), in the same order: index/bounds errors
 * first, element-type errors second. */
static inline long long n3g_list_get_i_int(N3GValue collection,
                                           N3GI64 index){
    long long i;
    if(index.exact&&collection.kind==N3G_LIST&&
       (size_t)index.i<collection.as.list->len&&
       n3g_value_exact_i64(collection.as.list->data[(size_t)index.i],&i))
        return i;
    return n3g_check_int_i64(n3g_list_get_i(collection,index));
}
N3G_HOT N3GI64 n3g_list_get_i_pair(N3GValue collection,
                                         N3GI64 index){
    long long i;
    if(index.exact&&collection.kind==N3G_LIST&&
       (size_t)index.i<collection.as.list->len&&
       n3g_value_exact_i64(collection.as.list->data[(size_t)index.i],&i))
        return n3g_i64_exact(i);
    return n3g_i64_from_number(n3g_list_get_i(collection,index));
}
/* Blocco D: get/set with a proved-integer index on a collection of
 * unknown kind (the closure-cell shape get(cell,0)/set(cell,0,v),
 * where cell is itself get(__env,k) so the frontend cannot prove
 * "list"). List fast path is the same bounds logic as n3g_get /
 * n3g_set; any other kind falls back to the generic helpers, so
 * map keys and every error message are unchanged. */
N3G_HOT N3GValue n3g_get_i(N3GValue collection,N3GI64 index){
    /* Nested list-of-lists shape (a[i][k]): after the first index
     * the element kind is unknown, so this is the inner load.
     * Same single unsigned bounds compare as n3g_list_get_i;
     * any miss (map, non-exact, invalid, out of bounds) takes
     * the exact previous path. */
    if(index.exact&&collection.kind==N3G_LIST&&
       (size_t)index.i<collection.as.list->len)
        return collection.as.list->data[(size_t)index.i];
    if(collection.kind==N3G_LIST)
        return n3g_list_get_i(collection,index);
    return n3g_get(collection,
                   n3g_num(index.exact?(double)index.i:index.d));
}
/* Unknown-kind load straight into int arithmetic / an int slot
 * (the a[i][k]*b[k][j] inner loop, var x: int = a[i][k]): the
 * list-of-exact-ints case extracts in place; every other shape
 * replays n3g_get_i plus the original extraction, so map keys,
 * fractional/past-bound flow-through and all error messages
 * and precedence are identical to the boxed path. */
N3G_HOT N3GI64 n3g_get_i_pair(N3GValue collection,N3GI64 index){
    long long i;
    if(index.exact&&collection.kind==N3G_LIST&&
       (size_t)index.i<collection.as.list->len&&
       n3g_value_exact_i64(collection.as.list->data[(size_t)index.i],&i))
        return n3g_i64_exact(i);
    return n3g_i64_from_number(n3g_get_i(collection,index));
}
static inline long long n3g_get_i_int(N3GValue collection,
                                      N3GI64 index){
    long long i;
    if(index.exact&&collection.kind==N3G_LIST&&
       (size_t)index.i<collection.as.list->len&&
       n3g_value_exact_i64(collection.as.list->data[(size_t)index.i],&i))
        return i;
    return n3g_check_int_i64(n3g_get_i(collection,index));
}
/* Boxed left operand times an unknown-kind load (the
 * a[i][k]*b[k][j] inner loop: the frontend sequences the left
 * load boxed first, exactly as the double path did, then this
 * helper loads the right element). Fast path: right is a list,
 * index in bounds, both elements small exact ints -- plain
 * int64 product, no pair construction, no __int128 check.
 * Every miss loads the right element and only then extracts
 * both sides through n3g_i64_from_number + n3g_imul, so
 * error messages and their precedence match the boxed
 * double path this replaces (left load and its type check,
 * then the right load, then the right element type). */
N3G_HOT N3GI64 n3g_mul_boxed_get_i(N3GValue left,
                                   N3GValue collection,
                                   N3GI64 index){
    long long x,y;
    /* Left element type first, as the boxed path's
     * n3g_number(left) preceded the right load: a non-number
     * left element errors before a right bounds/kind error. */
    if(left.kind!=N3G_NUMBER)n3g_error("expected a number");
    if(index.exact&&collection.kind==N3G_LIST&&
       (size_t)index.i<collection.as.list->len&&
       n3g_value_small_i64(left,&x)&&
       n3g_value_small_i64(collection.as.list->data[(size_t)index.i],&y))
        return n3g_i64_exact(x*y);
    N3GValue right=n3g_get_i(collection,index);
    return n3g_imul(n3g_i64_from_number(left),
                    n3g_i64_from_number(right));
}
static inline N3GValue n3g_b_set_i(N3GValue collection,N3GI64 index,
                                   N3GValue value){
    if(collection.kind==N3G_LIST){
        if(!index.exact)
            return n3g_b_set(collection,n3g_num(index.d),value);
        if(index.i<0||index.i>10000000)
            n3g_error("invalid index");
        if((size_t)index.i>=collection.as.list->len)
            n3g_error("list index out of bounds");
        collection.as.list->data[(size_t)index.i]=value;
        return collection;
    }
    return n3g_b_set(collection,
                     n3g_num(index.exact?(double)index.i:index.d),
                     value);
}
/* Perf residui follow-up: set with a proved-integer index on a
 * statically-known list (the matmul C[i*n+j]=... shape, which used
 * to box the index and go through generic n3g_b_set). Same body as
 * n3g_b_set_i, including the generic fallback for a non-list or a
 * non-exact index, so every error message and its precedence are
 * unchanged; the _num/_d forms additionally take the value unboxed
 * (kind-3 pair / scalar double) instead of a boxed n3g_num(...)
 * temporary. The finite check runs first, exactly where boxing the
 * value argument used to raise "non-finite numeric result" (before
 * any index/bounds error); a kind-3 pair is finite by construction,
 * so that branch is only a precedence guard. */
static inline N3GValue n3g_list_set_i(N3GValue collection,N3GI64 index,
                                      N3GValue value){
    return n3g_b_set_i(collection,index,value);
}
static inline N3GValue n3g_list_set_i_num(N3GValue collection,
                                          N3GI64 index,N3GI64 value){
    double d=n3g_i64_double(value);
    if(!isfinite(d))n3g_error("non-finite numeric result");
    if(collection.kind==N3G_LIST&&index.exact){
        if(index.i<0||index.i>10000000)
            n3g_error("invalid index");
        if((size_t)index.i>=collection.as.list->len)
            n3g_error("list index out of bounds");
        collection.as.list->data[(size_t)index.i]=n3g_num(d);
        return collection;
    }
    return n3g_b_set(collection,
                     n3g_num(index.exact?(double)index.i:index.d),
                     n3g_num(d));
}
static inline N3GValue n3g_list_set_i_d(N3GValue collection,
                                        N3GI64 index,double value){
    if(!isfinite(value))n3g_error("non-finite numeric result");
    if(collection.kind==N3G_LIST&&index.exact){
        if(index.i<0||index.i>10000000)
            n3g_error("invalid index");
        if((size_t)index.i>=collection.as.list->len)
            n3g_error("list index out of bounds");
        collection.as.list->data[(size_t)index.i]=n3g_num(value);
        return collection;
    }
    return n3g_b_set(collection,
                     n3g_num(index.exact?(double)index.i:index.d),
                     n3g_num(value));
}
static inline int n3g_has_b(N3GValue map,N3GValue key){
    if(map.kind!=N3G_MAP)n3g_error("has requires map and key");
    return n3g_map_find(map.as.map,n3g_string(key))>=0;
}
static inline int n3g_contains_b(N3GValue a,N3GValue b){
    const char* hay=n3g_string(a);const char* needle=n3g_string(b);
    /* 1-byte needle: memchr inside the same C-string horizon
       strstr searched (before the first NUL byte), vectorised
       where strstr's generic path is not. Every other needle
       keeps strstr, embedded-NUL truncation included. */
    if(n3g_str_len_c(needle)==1&&needle[0]){
        size_t n=n3g_str_len_c(hay);
        const char* nul=(const char*)memchr(hay,0,n);
        size_t horizon=nul?(size_t)(nul-hay):n;
        return memchr(hay,needle[0],horizon)!=NULL;
    }
    return strstr(hay,needle)!=NULL;
}
N3G_COLD N3GValue n3g_record_create(const char* nominal,int count,const char*const* names,const char*const* types,const N3GValue* values){
    if(count<1||count>24)n3g_error("invalid record constructor size");
    /* Leva2 locality: one fused block [header|fields|types|values]
       instead of four allocations. Field access chases one cache
       line neighbourhood, the GC index holds one entry per record
       instead of four, and three allocator headers disappear.
       fields/types/values point inside the block: the collector's
       exact-pointer lookup simply does not find interior pointers,
       so they are neither marked nor freed separately -- the block
       lives and dies with the record header, exactly as before. */
    N3GValue v=n3g_nil();v.kind=N3G_RECORD;
    const size_t names_bytes=(size_t)count*sizeof(const char*);
    char* block=(char*)n3g_malloc(sizeof(N3GRecord)+2*names_bytes+
                                  (size_t)count*sizeof(N3GValue));
    N3GRecord* r=(N3GRecord*)block;v.as.record=r;
    r->nominal_type=nominal;r->len=(size_t)count;
    r->fields=(const char**)(block+sizeof(N3GRecord));
    r->types=(const char**)(block+sizeof(N3GRecord)+names_bytes);
    r->values=(N3GValue*)(block+sizeof(N3GRecord)+2*names_bytes);
    for(int i=0;i<count;++i){r->fields[i]=names[i];r->types[i]=types[i];r->values[i]=n3g_typed(values[i],types[i]);}
    return v;
}
N3G_COLD size_t n3g_record_index(N3GValue v,const char* field){
    if(v.kind!=N3G_RECORD)n3g_error("field access requires record");
    /* Pointer equality first: field names and access sites are
       string literals in the same generated TU, so the compiler's
       literal pooling makes the common hit a pointer compare
       instead of a strcmp per preceding field (audit2 runtime:
       record field loop min -8%). A pointer miss falls back to
       the exact strcmp scan, so unpooled literals and every
       error are unchanged. */
    for(size_t i=0;i<v.as.record->len;++i)
        if(v.as.record->fields[i]==field||
           !strcmp(v.as.record->fields[i],field))return i;
    n3g_error("unknown record field");
}
N3G_COLD N3GValue n3g_record_get(N3GValue v,const char* field){
    size_t i=n3g_record_index(v,field); /* validate BEFORE dereferencing record */
    return v.as.record->values[i];
}
N3G_COLD void n3g_record_set(N3GValue v,const char* field,N3GValue value){
    size_t i=n3g_record_index(v,field);
    v.as.record->values[i]=n3g_typed(value,v.as.record->types[i]);
}
/* Explicit root-aware mark/sweep collector. Runs only at user safepoints via gc().
 * Not invoked from n3g_malloc because new values could still be unrooted while
 * a constructor is in progress. Roots are GP locals and expression temporaries.
 */
/* Perf-runtime: direct header mark. Every managed body pointer
 * is header+16 (one malloc, body 16-aligned) and the header
 * carries n3g_alloc_magic in reserved, so marking is O(1) with
 * no per-collection hash index to build (calloc + n inserts)
 * and no probe per live pointer: on csv/json churn the index
 * build plus probes were most of the collector pause. The
 * magic+alignment check keeps the old exact-lookup contract:
 * static singleton strings and fused interior pointers (already
 * skipped by the caller) are never marked or freed; anything
 * not carrying the magic is ignored exactly as an index miss
 * was. A stale pointer to a reused address marks the new block,
 * same as the index lookup did. */
typedef struct N3GQueue {N3GValue* items;size_t size,cap;} N3GQueue;
static void n3g_queue_push(N3GQueue* q,N3GValue v){
    /* Scalar values contain no managed pointers. Skip them rather than
     * allocating a worklist entry for every numeric element in large lists. */
    if(v.kind==N3G_NIL || v.kind==N3G_NUMBER || v.kind==N3G_BOOLEAN)return;
    if(q->size>=q->cap){
        const size_t maximum=N3G_MAX_ALLOC/sizeof(N3GValue);
        size_t cap=q->cap?q->cap*2:256;
        if(cap>maximum)cap=maximum;
        if(q->size>=cap || cap>SIZE_MAX/sizeof(N3GValue))n3g_error("GC traversal budget exceeded");
        void* next=realloc(q->items,cap*sizeof(N3GValue));if(!next)n3g_error("GC traversal out of memory");
        q->items=(N3GValue*)next;q->cap=cap;
    }
    q->items[q->size++]=v;
}
static int n3g_mark_ptr(const void* ptr){
    if(!ptr||((uintptr_t)ptr&15u))return 0;
    N3GAlloc* h=(N3GAlloc*)((const char*)ptr-sizeof(N3GAlloc));
    if(h->reserved!=(const void*)&n3g_alloc_magic)return 0;
    if(h->mark==n3g_gc_gen)return 0;
    h->mark=n3g_gc_gen;return 1;
}
/* Strings: body is str-sizeof(N3GStrHead); interned singleton
 * strings live in static storage and must not be dereferenced
 * as managed headers. */
static int n3g_mark_str(const char* s){
    uintptr_t x=(uintptr_t)s;
    if(x-(uintptr_t)n3g_singletons<sizeof(n3g_singletons)||
       x-(uintptr_t)&n3g_empty_singleton<sizeof(n3g_empty_singleton))
        return 0;
    if(!n3g_mark_ptr(s-sizeof(N3GStrHead)))return 0;
    if(n3g_str_is_rope(s)){
        /* Rope: children and the cached flat string are reachable
           only through this node. Depth is O(log total) by the
           height-balanced join, so recursion is bounded; shared
           subtrees mark once via the generation check above. */
        const N3GRope* node=n3g_rope_of(s);
        n3g_mark_str(node->left);
        n3g_mark_str(node->right);
        if(node->flat)n3g_mark_str(node->flat);
    }
    return 1;
}
/* Perf-runtime: strings are leaves -- mark them at visit time
 * instead of a queue push/pop round-trip per element (csv rows
 * are 6 strings + 1 list; the queue traffic was a visible slice
 * of the pause). Only containers enter the worklist. Marking
 * order is unobservable: same live set, same sweep. */
static inline void n3g_gc_visit(N3GQueue* q,N3GValue v){
    /* Perf-runtime follow-up 11: scalars are the common element of
     * numeric lists/maps; testing the kind inline here (and in the
     * container loops below, via this inlined visit) avoids one
     * out-of-line queue_push call per scalar element -- copy_list
     * of a 100k numeric list paid 200k such calls per collection
     * (marking both the source and the copy), 60M over the bench.
     * Same live set: scalars contain no managed pointers. */
    if(v.kind<=N3G_BOOLEAN)return;
    if(v.kind==N3G_STRING){n3g_mark_str(v.as.str);return;}
    n3g_queue_push(q,v);
}
static size_t n3g_gc_collect(void){
#ifdef N3G_EMBEDDED_ARENA_BYTES
    return 0; /* arena profile: gc() is a defined no-op */
#else
#if defined(NOD3_PACK_THREAD)
    /* Paused while any worker is alive (docs/thread.md): the sweep
     * rewrites the registry and the charged total without the
     * allocator lock, which is sound only because no worker can be
     * allocating then -- a new worker needs a live thread to spawn
     * it, and with none alive the caller is the only NOD3 thread.
     * Existing callers (gc(), the statement tick) already check;
     * keeping the guard here too makes the invariant local to the
     * collector instead of a caller convention. */
    if(n3g_thread_gc_paused())return 0;
#endif
    if(n3g_gc_gen==UINT32_MAX){
        /* Generation wrap (4 billion collections): reset marks
           once so mark==0 new objects cannot alias the gen. */
        for(size_t i=0;i<n3g_allocs_len;++i)n3g_allocs[i]->mark=0;
        n3g_gc_gen=0;
    }
    n3g_gc_gen++;
    size_t n=n3g_allocs_len;
    N3GQueue q={0};
    n3g_queue_push(&q,n3g_program_args);
#if defined(NOD3_PACK_THREAD)
    n3g_thread_gc_roots(&q);
#endif
    for(size_t ci=0;ci<n3g_str_cache_nused;++ci){
        const char* headed=n3g_str_cache[n3g_str_cache_used[ci]].headed;
        if(headed)
            n3g_mark_str(headed);
    }
    for(int frame=0;frame<n3g_call_depth;++frame){
        const N3GFrame* f=&n3g_frames[frame];
        if(!f->desc)continue;
        if(f->locals)
            for(int i=0;i<f->desc->nl;++i)n3g_gc_visit(&q,f->locals[i]);
        if(f->temps)
            for(int i=0;i<f->desc->nt;++i)n3g_gc_visit(&q,f->temps[i]);
    }
    while(q.size){
        N3GValue v=q.items[--q.size];
        switch(v.kind){
        case N3G_STRING:n3g_mark_str(v.as.str);break;
        case N3G_LIST:
            if(n3g_mark_ptr(v.as.list)){
                N3GList* l=v.as.list;
                /* Leva2: fused inline storage needs no mark (it
                   dies with the header); probing the index for an
                   interior pointer is a guaranteed miss and, over
                   tens of thousands of live small collections,
                   dominated the pause (empty_live bench). Only
                   growth-allocated arrays are separate blocks. */
                if((const char*)l->data!=(const char*)l+sizeof(N3GList))
                    n3g_mark_ptr(l->data);
                for(size_t i=0;i<l->len;++i)n3g_gc_visit(&q,l->data[i]);
            }break;
        case N3G_MAP:
            if(n3g_mark_ptr(v.as.map)){
                N3GMap* m=v.as.map;
                if((const char*)m->keys!=(const char*)m+sizeof(N3GMap))
                    n3g_mark_ptr(m->keys);
                if((const char*)m->values!=(const char*)m+sizeof(N3GMap)+
                        m->cap*sizeof(const char*))
                    n3g_mark_ptr(m->values);
                if(m->index)n3g_mark_ptr(m->index);
                for(size_t i=0;i<m->len;++i){n3g_mark_str(m->keys[i]);n3g_gc_visit(&q,m->values[i]);}
            }break;
        case N3G_RECORD:
            if(n3g_mark_ptr(v.as.record)){
                N3GRecord* r=v.as.record;
                /* fields/types/values are always fused (Leva2):
                   no separate blocks to mark. */
                for(size_t i=0;i<r->len;++i)n3g_gc_visit(&q,r->values[i]);
            }break;
        case N3G_FUNCTION:
            if(n3g_mark_ptr(v.as.function))
                n3g_gc_visit(&q,v.as.function->env);
            break;
        default:break;
        }
    }
    free(q.items);
    /* Sequential compaction: survivors keep their relative order
       and their headers are not touched (generation marks). */
    size_t freed=0,write=0;
    for(size_t a=0;a<n;++a){
        N3GAlloc* h=n3g_allocs[a];
        if(h->mark!=n3g_gc_gen){
            freed+=h->bytes;n3g_total_allocation-=h->bytes;
            /* Small dead blocks go to the freelist for reuse
               (bounded retention, see n3g_free_list); the link
               overwrites the dead header's first word. */
            int cls=n3g_alloc_class(h->bytes);
            if(cls>=0&&n3g_free_retained+
                       n3g_alloc_class_sizes[cls]<=
                       N3G_FREELIST_MAX_BYTES){
                *(N3GAlloc**)(void*)h=n3g_free_list[cls];
                n3g_free_list[cls]=h;
                n3g_free_retained+=n3g_alloc_class_sizes[cls];
            }else free(h); /* header+body are one block */
        }else n3g_allocs[write++]=h;
    }
    n3g_allocs_len=write;
    return freed;
#endif
}
N3G_COLD void n3g_set_program_args(int argc,char** argv){
    N3GValue result=n3g_list();
    for(int i=1;i<argc;++i)n3g_push(result,n3g_str(n3g_copy(argv[i])));
    n3g_program_args=result;
}
/* Structured, non-throwing results for expected I/O failures.
 * Shape: {"ok": bool, "value": any, "error": str|nil}. */
N3G_COLD N3GValue n3g_io_result(int ok,N3GValue value,const char* error){
    N3GValue result=n3g_map_cap(4);
    n3g_set(result,n3g_str("ok"),n3g_bool(ok));
    n3g_set(result,n3g_str("value"),ok?value:n3g_nil());
    n3g_set(result,n3g_str("error"),ok?n3g_nil():n3g_str(error));
    return result;
}
/* GP13: strict locale-independent integer parsing. Shape follows the I/O
 * result map; all values remain exact in NOD3's IEEE-754 number representation. */
N3G_COLD N3GValue n3g_try_parse_int(const char* value){
    const unsigned char* s=(const unsigned char*)value;
    int negative=0;
    if(*s=='-' || *s=='+'){negative=(*s=='-');++s;}
    if(!*s)return n3g_io_result(0,n3g_nil(),"invalid_integer");
    const uint64_t limit=9007199254740991ULL;
    uint64_t number=0;
    while(*s){
        if(*s<'0'||*s>'9')return n3g_io_result(0,n3g_nil(),"invalid_integer");
        unsigned digit=(unsigned)(*s-'0');
        if(number>(limit-digit)/10u)return n3g_io_result(0,n3g_nil(),"out_of_range");
        number=number*10u+digit;
        ++s;
    }
    double n=(double)number;
    return n3g_io_result(1,n3g_num(negative?-n:n),NULL);
}
/* Cinque-b: native JSON parser behind std parse_json (internal
 * primitive __json_parse, no new public builtin: the 92-name
 * surface is unchanged). Semantics are exactly the former
 * std/json.n3 interpreted parser, which remains the specification:
 * strict grammar (no trailing commas/comments, no leading zeros
 * or plus sign, raw control bytes in strings invalid), duplicate
 * object keys keep the last value at the first insertion position,
 * \uXXXX with surrogate pairs decoded to UTF-8, raw string bytes
 * accepted iff printable ASCII or a supported UTF-8 byte
 * (128..191, 194..244; no UTF-8 sequence validation, as before),
 * nesting value depth > 64 is "too_deep", a \u escape for an
 * unrepresentable control (NUL and controls except tab/LF/CR, and
 * DEL) or \b/\f is "unsupported_byte", everything else malformed
 * is "invalid_json". Numbers keep at most 19 significant digits
 * and scale by repeated multiply/divide by 10 exactly as the std
 * parser did, so results are bit-identical to it (overflow is
 * "invalid_json", underflow gives 0, -0 gives +0). Resource
 * limits are the existing defined ones: list/map entry cap
 * 1,000,000 and the managed-memory/agent budgets charge every
 * allocation (n3g_malloc), so hostile input ends in the same
 * defined runtime/budget error as building the value by hand,
 * never a crash or hang: work is linear in the input length and
 * recursion depth is capped at 65 by the depth check. No GC runs
 * inside the parse (collection stays at statement boundaries),
 * so the partially built tree in C locals needs no roots. */
typedef struct {
    const unsigned char* s;
    size_t n, pos;
    int err; /* 1 invalid_json, 2 too_deep, 3 unsupported_byte */
    int escaped; /* last string scan saw a backslash escape */
    const char** key_cache; /* interned object keys, 1024 slots */
} N3GJson;
static void n3g_json_ws(N3GJson* p){
    while(p->pos<p->n){
        unsigned char c=p->s[p->pos];
        if(c!=' '&&c!='\t'&&c!='\n'&&c!='\r')break;
        p->pos++;
    }
}
static int n3g_json_hex4(N3GJson* p){
    int v=0;
    for(int i=0;i<4;i++){
        if(p->pos>=p->n)return -1;
        unsigned char c=p->s[p->pos];
        int d;
        if(c>='0'&&c<='9')d=c-'0';
        else if(c>='a'&&c<='f')d=c-'a'+10;
        else if(c>='A'&&c<='F')d=c-'A'+10;
        else return -1;
        v=v*16+d;
        p->pos++;
    }
    return v;
}
/* Scan one string literal (cursor on the opening quote). With
 * out==NULL only validate and count decoded bytes; with out set,
 * also write them (the caller allocated exactly the counted
 * length, so no scratch buffer is charged to the budget).
 * Returns decoded length, or (size_t)-1 with p->err set. On
 * success the cursor is past the closing quote. */
static size_t n3g_json_string_scan(N3GJson* p,char* out){
    size_t i=p->pos+1,outlen=0;
    p->escaped=0;
    for(;;){
        if(i>=p->n){p->err=1;return (size_t)-1;}
        unsigned char c=p->s[i];
        if(c=='"'){p->pos=i+1;return outlen;}
        if(c!='\\'){
            int ok=(c>=32&&c<=126)||
                   (c>=128&&c<=191)||(c>=194&&c<=244);
            if(!ok){p->err=1;return (size_t)-1;}
            if(out)out[outlen]=(char)c;
            outlen++;i++;
            continue;
        }
        p->escaped=1;
        i++;
        if(i>=p->n){p->err=1;return (size_t)-1;}
        unsigned char e=p->s[i++];
        unsigned char simple=0;
        if(e=='"'||e=='\\'||e=='/')simple=e;
        else if(e=='n')simple='\n';
        else if(e=='r')simple='\r';
        else if(e=='t')simple='\t';
        else if(e=='b'||e=='f'){p->err=3;return (size_t)-1;}
        else if(e!='u'){p->err=1;return (size_t)-1;}
        if(simple){
            if(out)out[outlen]=(char)simple;
            outlen++;
            continue;
        }
        p->pos=i;
        int cp=n3g_json_hex4(p);
        if(cp<0){p->err=1;return (size_t)-1;}
        i=p->pos;
        if(cp>=55296&&cp<=56319){
            if(i+1>=p->n||p->s[i]!='\\'||p->s[i+1]!='u'){
                p->err=1;return (size_t)-1;
            }
            p->pos=i+2;
            int lo=n3g_json_hex4(p);
            if(lo<56320||lo>57343){p->err=1;return (size_t)-1;}
            i=p->pos;
            cp=65536+(cp-55296)*1024+(lo-56320);
        }else if(cp>=56320&&cp<=57343){
            p->err=1;return (size_t)-1;
        }
        if(cp<128){
            if(!((cp>=32&&cp<=126)||cp==9||cp==10||cp==13)){
                p->err=3;return (size_t)-1;
            }
            if(out)out[outlen]=(char)cp;
            outlen++;
        }else if(cp<2048){
            if(out){
                out[outlen]=(char)(192+(cp>>6));
                out[outlen+1]=(char)(128+(cp&63));
            }
            outlen+=2;
        }else if(cp<65536){
            if(out){
                out[outlen]=(char)(224+(cp>>12));
                out[outlen+1]=(char)(128+((cp>>6)&63));
                out[outlen+2]=(char)(128+(cp&63));
            }
            outlen+=3;
        }else{
            if(out){
                out[outlen]=(char)(240+(cp>>18));
                out[outlen+1]=(char)(128+((cp>>12)&63));
                out[outlen+2]=(char)(128+((cp>>6)&63));
                out[outlen+3]=(char)(128+(cp&63));
            }
            outlen+=4;
        }
    }
}
static const char* n3g_json_string(N3GJson* p){
    size_t start=p->pos;
    size_t len=n3g_json_string_scan(p,NULL);
    if(p->err)return NULL;
    size_t end=p->pos;
    if(!p->escaped)
        return n3g_copy_len_interned((const char*)p->s+start+1,len);
    if(len<=1){
        char tmp[2]={0,0};
        p->pos=start;
        (void)n3g_json_string_scan(p,tmp);
        p->pos=end;
        return len?n3g_singleton((unsigned char)tmp[0])
                  :n3g_empty_string();
    }
    char* buf=n3g_str_alloc(len);
    p->pos=start;
    (void)n3g_json_string_scan(p,buf);
    p->pos=end;
    return buf;
}
/* Object keys repeat across rows in real documents: intern
 * escape-free keys in a parser-local table so each distinct key
 * is allocated (and hashed) once per parse and shared by every
 * map, instead of once per object. The table is collector
 * scratch (plain malloc, freed when the parse ends, not charged
 * like collector scratch); interned keys stay alive through the maps
 * that reference them, and no GC runs during the parse. This
 * lowers live memory versus the former std parser, which kept a
 * copy per object (declared in bench/cinque_b/REPORT.md). */
#define N3G_JSON_KEY_SLOTS 1024
static const char* n3g_json_key(N3GJson* p){
    size_t start=p->pos;
    size_t len=n3g_json_string_scan(p,NULL);
    if(p->err)return NULL;
    if(p->escaped||len<=1){
        p->pos=start;
        return n3g_json_string(p);
    }
    const unsigned char* raw=p->s+start+1;
    if(!p->key_cache){
        p->key_cache=(const char**)calloc(N3G_JSON_KEY_SLOTS,
                                          sizeof(const char*));
        if(!p->key_cache)
            return n3g_copy_len((const char*)raw,len);
    }
    uint32_t h=2166136261u^(uint32_t)len;
    for(size_t i=0;i<len;i++){h^=raw[i];h*=16777619u;}
    size_t mask=N3G_JSON_KEY_SLOTS-1;
    size_t at=(size_t)h&mask;
    for(size_t probe=0;probe<N3G_JSON_KEY_SLOTS;probe++){
        const char* slot=p->key_cache[at];
        if(!slot){
            const char* key=n3g_copy_len((const char*)raw,len);
            /* Precompute the cached hash: map index builds and
             * key compares then never rescan the bytes. */
            (void)n3g_str_hash_c(key);
            p->key_cache[at]=key;
            return key;
        }
        if(n3g_str_len_c(slot)==len&&!memcmp(slot,raw,len))
            return slot;
        at=(at+1)&mask;
    }
    return n3g_copy_len((const char*)raw,len); /* table full */
}
static N3GValue n3g_json_number(N3GJson* p){
    int neg=0;
    if(p->s[p->pos]=='-'){neg=1;p->pos++;}
    double value=0;
    int kept=0;
    long exp10=0;
    long int_digits=0;
    unsigned char first=0;
    while(p->pos<p->n&&p->s[p->pos]>='0'&&p->s[p->pos]<='9'){
        unsigned char c=p->s[p->pos++];
        int d=c-'0';
        if(int_digits==0)first=c;
        int_digits++;
        if(value!=0){
            if(kept<19){value=value*10+d;kept++;}
            else exp10++;
        }else if(d!=0){value=d;kept=1;}
    }
    if(int_digits==0||(int_digits>1&&first=='0')){
        p->err=1;return n3g_nil();
    }
    if(p->pos<p->n&&p->s[p->pos]=='.'){
        p->pos++;
        long frac_digits=0;
        while(p->pos<p->n&&p->s[p->pos]>='0'&&p->s[p->pos]<='9'){
            int d=p->s[p->pos++]-'0';
            frac_digits++;
            if(value!=0){
                if(kept<19){value=value*10+d;kept++;exp10--;}
            }else if(d!=0){value=d;kept=1;exp10--;}
            else exp10--;
        }
        if(frac_digits==0){p->err=1;return n3g_nil();}
    }
    if(p->pos<p->n&&(p->s[p->pos]=='e'||p->s[p->pos]=='E')){
        p->pos++;
        int eneg=0;
        if(p->pos<p->n&&(p->s[p->pos]=='-'||p->s[p->pos]=='+')){
            eneg=p->s[p->pos]=='-';
            p->pos++;
        }
        long e=0,edigits=0;
        while(p->pos<p->n&&p->s[p->pos]>='0'&&p->s[p->pos]<='9'){
            if(e<10000)e=e*10+(p->s[p->pos]-'0');
            edigits++;
            p->pos++;
        }
        if(edigits==0){p->err=1;return n3g_nil();}
        exp10+=eneg?-e:e;
    }
    if(value==0)return n3g_num(0);
    if(exp10>308){p->err=1;return n3g_nil();}
    double result=value;
    long step=exp10;
    while(step>0){
        if(result>1.7976931348623157e307){
            p->err=1;return n3g_nil();
        }
        result*=10;
        step--;
    }
    while(step<0){
        result/=10;
        step++;
        if(result==0)step=0;
    }
    return n3g_num(neg?-result:result);
}
static N3GValue n3g_json_value(N3GJson* p,int depth);
static N3GValue n3g_json_object(N3GJson* p,int depth){
    p->pos++; /* consume { */
    N3GValue obj=n3g_map_cap(4);
    n3g_json_ws(p);
    if(p->pos<p->n&&p->s[p->pos]=='}'){p->pos++;return obj;}
    for(;;){
        n3g_json_ws(p);
        if(p->pos>=p->n||p->s[p->pos]!='"'){
            p->err=1;return n3g_nil();
        }
        const char* key=n3g_json_key(p);
        if(p->err)return n3g_nil();
        n3g_json_ws(p);
        if(p->pos>=p->n||p->s[p->pos]!=':'){
            p->err=1;return n3g_nil();
        }
        p->pos++;
        N3GValue val=n3g_json_value(p,depth+1);
        if(p->err)return n3g_nil();
        n3g_set(obj,n3g_str_wrap(key),val);
        n3g_json_ws(p);
        if(p->pos<p->n&&p->s[p->pos]==','){p->pos++;continue;}
        if(p->pos<p->n&&p->s[p->pos]=='}'){p->pos++;return obj;}
        p->err=1;return n3g_nil();
    }
}
static N3GValue n3g_json_array(N3GJson* p,int depth){
    p->pos++; /* consume [ */
    N3GValue arr=n3g_list_cap(4);
    n3g_json_ws(p);
    if(p->pos<p->n&&p->s[p->pos]==']'){p->pos++;return arr;}
    for(;;){
        N3GValue val=n3g_json_value(p,depth+1);
        if(p->err)return n3g_nil();
        n3g_push(arr,val);
        n3g_json_ws(p);
        if(p->pos<p->n&&p->s[p->pos]==','){p->pos++;continue;}
        if(p->pos<p->n&&p->s[p->pos]==']'){p->pos++;return arr;}
        p->err=1;return n3g_nil();
    }
}
static N3GValue n3g_json_value(N3GJson* p,int depth){
    if(depth>64){p->err=2;return n3g_nil();}
    n3g_json_ws(p);
    if(p->pos>=p->n){p->err=1;return n3g_nil();}
    unsigned char c=p->s[p->pos];
    if(c=='"'){
        const char* str=n3g_json_string(p);
        if(p->err)return n3g_nil();
        return n3g_str_wrap(str);
    }
    if(c=='{')return n3g_json_object(p,depth);
    if(c=='[')return n3g_json_array(p,depth);
    if(c=='-'||(c>='0'&&c<='9'))return n3g_json_number(p);
    const char* word=NULL;
    size_t wlen=0;
    if(c=='t'){word="true";wlen=4;}
    else if(c=='f'){word="false";wlen=5;}
    else if(c=='n'){word="null";wlen=4;}
    if(!word||p->pos+wlen>p->n||
       memcmp(p->s+p->pos,word,wlen)!=0){
        p->err=1;return n3g_nil();
    }
    p->pos+=wlen;
    if(c=='t')return n3g_bool(1);
    if(c=='f')return n3g_bool(0);
    return n3g_nil();
}
N3G_COLD N3GValue n3g_json_parse(N3GValue input){
    const char* s=n3g_string(input);
    N3GJson p;
    p.s=(const unsigned char*)s;
    p.n=n3g_str_len_c(s);
    p.pos=0;p.err=0;p.escaped=0;p.key_cache=NULL;
    N3GValue value=n3g_json_value(&p,0);
    free(p.key_cache);
    if(!p.err){
        n3g_json_ws(&p);
        if(p.pos!=p.n)p.err=1;
    }
    if(p.err){
        const char* name=p.err==2?"too_deep":
                         p.err==3?"unsupported_byte":"invalid_json";
        return n3g_io_result(0,n3g_nil(),name);
    }
    return n3g_io_result(1,value,NULL);
}
/* Debolezze leva 2: native JSON writer behind std to_json
 * (internal primitive __json_write, no new public builtin: the
 * 92-name surface is unchanged). Semantics are exactly the former
 * std/json.n3 interpreted writer, which remains the specification:
 * compact JSON, map keys in insertion order, numbers via str()
 * (%.15g, so -0 writes "-0" and 1e+20 stays valid JSON), strings
 * escape quote/backslash/tab/LF/CR and pass every supported byte
 * raw (printable ASCII, 128..191, 194..244; no UTF-8 sequence
 * validation, as before), any other byte is "unsupported_byte",
 * fn/record values are "unsupported_value", and a value nested
 * deeper than 64 (root is depth 0, cycles included, which
 * therefore terminate) is "too_deep" -- checked before the value
 * kind, after the containing map key has been escaped, exactly as
 * the std recursion ordered it. Two passes over the value: the
 * first validates and measures, the second fills one exact
 * managed string, so the only allocations are the result string
 * and map, charged to the managed/agent budgets like any other
 * (the former parts list charged far more; memory_used() and the
 * agent ops count therefore drop, the same declared shift as
 * __json_parse). Shared substructures are written out per
 * occurrence as before; a DAG whose expansion would exceed the
 * whole managed budget ends in the defined "memory budget
 * exceeded" error during measurement instead of allocating the
 * former parts list first. No GC runs inside (collection stays at
 * statement boundaries), so the input in C locals needs no roots
 * and cannot mutate between the passes. */
typedef struct {
    char* out; /* NULL on the measuring pass */
    size_t pos;
    int err; /* 2 too_deep, 3 unsupported_byte, 4 unsupported_value */
} N3GJsonWrite;
static void n3g_jsonw_bytes(N3GJsonWrite* w,const char* s,size_t n){
    if(w->err)return;
    if(n>(size_t)N3G_MAX_ALLOC-w->pos)
        n3g_error("memory budget exceeded");
    if(w->out)memcpy(w->out+w->pos,s,n);
    w->pos+=n;
}
static void n3g_jsonw_string(N3GJsonWrite* w,const char* s,size_t n){
    /* Quoted, escaped form of one string or map key. Plain runs
     * copy in bulk; only quote/backslash/tab/LF/CR escape. */
    if(w->err)return;
    n3g_jsonw_bytes(w,"\"",1);
    size_t run=0;
    for(size_t i=0;i<n;++i){
        unsigned char c=(unsigned char)s[i];
        char esc=0;
        if(c=='"'||c=='\\')esc=(char)c;
        else if(c=='\n')esc='n';
        else if(c=='\r')esc='r';
        else if(c=='\t')esc='t';
        else if((c>=32&&c<=126)||(c>=128&&c<=191)||
                (c>=194&&c<=244))continue;
        else{w->err=3;return;}
        if(i>run)n3g_jsonw_bytes(w,s+run,i-run);
        char pair[2]={'\\',esc};
        n3g_jsonw_bytes(w,pair,2);
        run=i+1;
    }
    if(n>run)n3g_jsonw_bytes(w,s+run,n-run);
    n3g_jsonw_bytes(w,"\"",1);
}
/* %.15g of an integral |v| < 1e15 is exactly its decimal digits
 * (exponent form starts at 1e15), so the common id/count case
 * skips the general formatter. Returns 0 when not applicable;
 * -0 is excluded (1/v sign) and keeps the "-0" formatter output. */
static size_t n3g_jsonw_int(char* buf,double v){
    if(v<=-1e15||v>=1e15)return 0;
    long long n=(long long)v;
    if((double)n!=v||(n==0&&1.0/v<0))return 0;
    char rev[24];size_t r=0,len=0;
    unsigned long long u=n<0?(unsigned long long)(-n)
                            :(unsigned long long)n;
    do{rev[r++]=(char)('0'+(u%10u));u/=10u;}while(u);
    if(n<0)buf[len++]='-';
    while(r)buf[len++]=rev[--r];
    return len;
}
static void n3g_jsonw_value(N3GJsonWrite* w,N3GValue v,int depth){
    if(w->err)return;
    if(depth>64){w->err=2;return;}
    switch(v.kind){
    case N3G_NIL:n3g_jsonw_bytes(w,"null",4);return;
    case N3G_BOOLEAN:
        if(v.as.boolean)n3g_jsonw_bytes(w,"true",4);
        else n3g_jsonw_bytes(w,"false",5);
        return;
    case N3G_NUMBER:{
        char buf[96];
        size_t n=n3g_jsonw_int(buf,v.as.number);
        if(!n){int m=snprintf(buf,sizeof(buf),"%.15g",v.as.number);
               n=m>0?(size_t)m:0;}
        if(n)n3g_jsonw_bytes(w,buf,n);
        return;
    }
    case N3G_STRING:
        n3g_jsonw_string(w,n3g_str_flat_c(v.as.str),n3g_str_len_c(v.as.str));
        return;
    case N3G_LIST:{
        n3g_jsonw_bytes(w,"[",1);
        N3GList* l=v.as.list;
        for(size_t i=0;i<l->len;++i){
            if(i)n3g_jsonw_bytes(w,",",1);
            n3g_jsonw_value(w,l->data[i],depth+1);
            if(w->err)return;
        }
        n3g_jsonw_bytes(w,"]",1);
        return;
    }
    case N3G_MAP:{
        n3g_jsonw_bytes(w,"{",1);
        N3GMap* m=v.as.map;
        for(size_t i=0;i<m->len;++i){
            if(i)n3g_jsonw_bytes(w,",",1);
            n3g_jsonw_string(w,n3g_str_flat_c(m->keys[i]),n3g_str_len_c(m->keys[i]));
            if(w->err)return;
            n3g_jsonw_bytes(w,":",1);
            n3g_jsonw_value(w,m->values[i],depth+1);
            if(w->err)return;
        }
        n3g_jsonw_bytes(w,"}",1);
        return;
    }
    default:w->err=4;return; /* record, fn */
    }
}
N3G_COLD N3GValue n3g_json_write(N3GValue input){
    N3GJsonWrite w={NULL,0,0};
    n3g_jsonw_value(&w,input,0);
    if(w.err){
        const char* name=w.err==2?"too_deep":
                         w.err==3?"unsupported_byte":
                                   "unsupported_value";
        return n3g_io_result(0,n3g_nil(),name);
    }
    char* out=n3g_str_alloc(w.pos);
    N3GJsonWrite fill={out,0,0};
    n3g_jsonw_value(&fill,input,0);
    return n3g_io_result(1,n3g_str_wrap(out),NULL);
}
/* Debolezze leva 2: native ASCII upper behind std/text upper()
 * (internal primitive __upper, no new public builtin; mirror of
 * the public lower()). a-z become A-Z, every other byte passes
 * through, length preserved. The former std form was 26
 * replace() passes in 32 KiB chunks; replace/contains/split scan
 * with strstr, so within each 32 KiB chunk only the prefix before
 * the first NUL byte was transformed and the rest copied raw --
 * replicated exactly here so a NUL-bearing string (reachable via
 * binary TCP receive) behaves identically. One exact copy is the
 * only allocation (the former split pieces charged far more). */

/* Perf-runtime follow-up 11: SWAR case transform over one span.
 * The counted byte loop did not vectorise at plain -O2 (no
 * -march): 577k upper transform-only measured 62 ms/200 reps
 * against 22 ms for this 8-byte form (2.9x), verified byte-for-
 * byte over all 256 byte values in every lane position. The
 * range test masks the high bit before adding, so no carry can
 * cross a lane, and ~x excludes bytes >= 128 whose low 7 bits
 * would alias a-z/A-Z. Transformed bytes are exactly the byte
 * loop's; spans are the callers' existing NUL horizons. */
static inline void n3g_case_span(char* s,size_t base,size_t span,
                                 int to_upper){
    const uint64_t add_lo=to_upper?0x1f1f1f1f1f1f1f1full
                                  :0x3f3f3f3f3f3f3f3full;
    const uint64_t add_hi=to_upper?0x0505050505050505ull
                                  :0x2525252525252525ull;
    size_t i=base;
    for(;i+8<=span;i+=8){
        uint64_t w;memcpy(&w,s+i,8);
        uint64_t y=w&0x7f7f7f7f7f7f7f7full;
        uint64_t m=(y+add_lo)&~(y+add_hi)&~w&
                   0x8080808080808080ull;
        w=to_upper?w-(m>>2):w+(m>>2);
        memcpy(s+i,&w,8);
    }
    for(;i<span;++i){
        unsigned char c=(unsigned char)s[i];
        if(to_upper){if(c>='a'&&c<='z')s[i]=(char)(c-'a'+'A');}
        else if(c>='A'&&c<='Z')s[i]=(char)(c-'A'+'a');
    }
}
N3G_COLD N3GValue n3g_upper(N3GValue a){
    const char* src=n3g_string(a);
    size_t n=n3g_str_len_c(src);
    if(n<=1){
        unsigned char c=(unsigned char)src[0];
        if(!c)return n3g_str_wrap(n3g_empty_string());
        if(c>='a'&&c<='z')c=(unsigned char)(c-'a'+'A');
        return n3g_str_wrap(n3g_singleton(c));
    }
    char* s=n3g_copy_len(src,n);
    for(size_t base=0;base<n;base+=32768){
        size_t end=base+32768;
        if(end>n)end=n;
        /* The chunk's strstr horizon (first NUL) via memchr, then
           a counted loop over the span: the byte-at-a-time break
           check kept the compiler from vectorising the transform
           (audit2 runtime: 577k upper min -31%). Transforming
           while copying instead of memcpy-then-transform was
           measured slower (strlist profile: the in-place loop
           vectorises, the copy loop does not), so the copy stays.
           The transformed bytes are exactly the old form's. */
        const char* nul=(const char*)memchr(s+base,0,end-base);
        size_t span=nul?(size_t)(nul-s):end;
        n3g_case_span(s,base,span,1);
    }
    return n3g_str_wrap(s);
}
/* Debolezze leva 2: native parse-with-fallback behind
 * std/idiom parse_int_or(s, fallback) (internal primitive
 * __parse_int_or, no new public builtin). Exactly the former std
 * composition try_parse_int(s), else try_parse_int(trim(s)), else
 * fallback: optional +/-, one or more ASCII digits, magnitude at
 * most 9007199254740991, -0 preserved, surrounding space/tab/
 * LF/CR trimmed on the second attempt only. try_parse_int reads
 * a C string, so a NUL byte ends the first attempt's input and
 * the trimmed attempt's input at the same place the std form
 * stopped; trim itself scanned the full byte length. No result
 * map is allocated (the former form allocated one or two per
 * call, the measured csv-loop cost). The fallback value is
 * returned unchanged; the std wrapper's int parameter check is
 * what types it. */
static int n3g_parse_int_span(const unsigned char* s,size_t n,
                              double* out){
    size_t i=0;
    int negative=0;
    if(i<n&&(s[i]=='-'||s[i]=='+')){negative=(s[i]=='-');++i;}
    if(i>=n)return 0;
    const uint64_t limit=9007199254740991ULL;
    uint64_t number=0;
    for(;i<n;++i){
        if(s[i]<'0'||s[i]>'9')return 0;
        unsigned digit=(unsigned)(s[i]-'0');
        if(number>(limit-digit)/10u)return 0;
        number=number*10u+digit;
    }
    double v=(double)number;
    *out=negative?-v:v;
    return 1;
}
N3G_COLD N3GValue n3g_parse_int_or(N3GValue input,N3GValue fallback){
    const char* s=n3g_string(input);
    size_t n=n3g_str_len_c(s);
    double v=0;
    /* First attempt: try_parse_int(s) over the C-string prefix. */
    size_t clen=0;
    while(clen<n&&s[clen])++clen;
    if(n3g_parse_int_span((const unsigned char*)s,clen,&v))
        return n3g_num(v);
    /* Second attempt: try_parse_int(trim(s)); trim bounds scan
     * the full byte length, the parse stops at the first NUL
     * inside the trimmed span, as the C-string read did. */
    size_t a=0,b=n;
    while(a<b&&(s[a]==' '||s[a]=='\t'||s[a]=='\n'||s[a]=='\r'))++a;
    while(b>a&&(s[b-1]==' '||s[b-1]=='\t'||s[b-1]=='\n'||
                s[b-1]=='\r'))--b;
    size_t tlen=0;
    while(a+tlen<b&&s[a+tlen])++tlen;
    if(n3g_parse_int_span((const unsigned char*)s+a,tlen,&v))
        return n3g_num(v);
    return fallback;
}
/* Keyed sort: native decorate-sort-undecorate behind std/idiom
 * sort_by/sort_desc_by (internal primitive __sort_keyed, no new
 * public builtin). The pure-NOD3 form decorated every element as
 * a [key, payload] pair list, then copied that list twice for the
 * merge: at 1M elements the pair lists alone blew the 64 MiB
 * managed budget ("memory budget exceeded", PC 2026-12-14;
 * 50k closure-sort 0.90x and 200k 0.58x vs Python sorted(key=)).
 * Here the decoration is one flat scratch array (key + original
 * index, plain malloc like collector scratch: not charged to the
 * managed budget, freed before return, OOM is the defined memory
 * error) and the only managed allocation is the output list.
 * Keys are computed by the caller exactly once per element and
 * must be homogeneous num or str (mixed/other is a defined
 * error); n<2 returns a copy of xs without validating the key,
 * matching sort_num's singleton behaviour. Stable both ways:
 * equal keys keep input order ascending and descending.
 * Numeric keys: LSD radix sort over the order-preserving bit
 * transform of the double, so NaN sorts after +inf ascending
 * (before -inf descending) and -0/+0 are adjacent equals in
 * input order. Wide passes (4x16-bit, count[65536]) only from
 * n>=16384: their fixed memset+prefix scan cost ~243us per call
 * regardless of n (measured 2026-12-14: 20k repeated n=2 sorts
 * took 4.87s vs 0.009s for string keys). Below that, 8-bit
 * passes use a stack count[256]; at n<=2048 even that fixed
 * count[256] memset+prefix scan dominates (~1.8us of a 2.1us
 * n=2 sort on the VM, vs 0.32us for string keys), so small
 * numeric sorts use the same stable bottom-up merge as string
 * keys, over the transformed key (descending already inverted,
 * -0/+0 already collapsed: stability is identical). At n<=128
 * the entry and order scratch is stack too (no malloc per
 * small sort). Crossovers measured 2026-12-14 on the VM:
 * merge beats radix-8 through n=2048, radix-8 wins at 4096.
 * Passes above the highest byte where any two transformed keys
 * differ are skipped (diff = OR of key^first_key): a pass over a
 * byte that is identical in every key is the identity under a
 * stable counting sort, so skipping it changes nothing -- equal
 * keys, -0/+0 included, still keep input order both ways.
 * String keys: bottom-up merge
 * sort, byte order (full-length memcmp), as sort_str. No GC runs inside
 * (collection stays at statement boundaries) and nothing here
 * calls back into NOD3, so keys/xs in C locals need no roots;
 * the output list is allocated after the sort and filled with
 * no intervening allocation. Agent ops: one native call for the
 * sort (the key closure calls still tick per element), same
 * declared shift as __json_parse/__csv_next. */
typedef struct { uint64_t key; uint32_t idx; uint32_t pad; }
    N3GSortNumEntry;
typedef struct { const char* key; uint32_t idx; uint32_t pad; }
    N3GSortStrEntry;
N3G_COLD N3GValue n3g_sort_keyed(N3GValue keys,N3GValue xs,
                                 N3GValue desc_value){
    if(keys.kind!=N3G_LIST||xs.kind!=N3G_LIST)
        n3g_error("sort_by keys must be all num or all str");
    double desc_raw=n3g_number(desc_value);
    if(desc_raw!=0&&desc_raw!=1)
        n3g_error("sort_by keys must be all num or all str");
    const int desc=desc_raw==1;
    const size_t n=xs.as.list->len;
    if(keys.as.list->len!=n)
        n3g_error("sort_by key count mismatch");
    if(n<2){
        N3GValue out=n3g_list_cap(n);
        out.as.list->len=n;
        if(n)out.as.list->data[0]=xs.as.list->data[0];
        return out;
    }
    const int kind=keys.as.list->data[0].kind;
    if(kind!=N3G_NUMBER&&kind!=N3G_STRING)
        n3g_error("sort_by keys must be all num or all str");
    uint32_t order_stack[128];
    uint32_t* order=n<=128?order_stack
        :(uint32_t*)malloc(n*sizeof(uint32_t));
    if(!order)n3g_error("memory budget exceeded");
    if(kind==N3G_NUMBER){
        N3GSortNumEntry a_stack[128],b_stack[128];
        const int wide=n>=16384;
        N3GSortNumEntry* a=n<=128?a_stack:(N3GSortNumEntry*)malloc(
            n*sizeof(N3GSortNumEntry));
        N3GSortNumEntry* b=n<=128?b_stack:(N3GSortNumEntry*)malloc(
            n*sizeof(N3GSortNumEntry));
        size_t* count=wide
            ?(size_t*)malloc(65536*sizeof(size_t)):NULL;
        if(!a||!b||(wide&&!count)){
            if(n>128){free(a);free(b);}
            free(count);
            if(order!=order_stack)free(order);
            n3g_error("memory budget exceeded");
        }
        uint64_t diff=0;
        for(size_t i=0;i<n;++i){
            N3GValue k=keys.as.list->data[i];
            if(k.kind!=N3G_NUMBER){
                if(n>128){free(a);free(b);}
                free(count);
                if(order!=order_stack)free(order);
                n3g_error("sort_by keys must be all num or all str");
            }
            uint64_t bits;memcpy(&bits,&k.as.number,sizeof(bits));
            /* Order-preserving transform; -0/+0 collapse to one
             * key so they stay in input order (stable passes). */
            uint64_t t=(bits&0x8000000000000000ull)
                ?~bits:(bits|0x8000000000000000ull);
            if(k.as.number==0)t=0x8000000000000000ull;
            a[i].key=desc?~t:t;
            a[i].idx=(uint32_t)i;a[i].pad=0;
            diff|=a[i].key^a[0].key;
        }
        if(wide){
            int passes=0;
            while(diff){++passes;diff>>=16;}
            for(int pass=0;pass<passes;++pass){
                memset(count,0,65536*sizeof(size_t));
                const int shift=pass*16;
                for(size_t i=0;i<n;++i)
                    count[(a[i].key>>shift)&0xffffu]++;
                size_t sum=0;
                for(int i=0;i<65536;++i){
                    size_t c=count[i];count[i]=sum;sum+=c;
                }
                for(size_t i=0;i<n;++i)
                    b[count[(a[i].key>>shift)&0xffffu]++]=a[i];
                N3GSortNumEntry* tmp=a;a=b;b=tmp;
            }
        }else if(n<=2048){
            /* Stable merge; take the left run on equal keys.
             * The transformed key already encodes direction and
             * the -0/+0 collapse, so this is the same order the
             * radix passes produce. */
            for(size_t width=1;width<n;width*=2){
                for(size_t lo=0;lo<n;lo+=2*width){
                    size_t mid=lo+width;if(mid>n)mid=n;
                    size_t hi=lo+2*width;if(hi>n)hi=n;
                    size_t x=lo,y=mid,k=lo;
                    while(k<hi){
                        int take_left;
                        if(x>=mid)take_left=0;
                        else if(y>=hi)take_left=1;
                        else take_left=a[x].key<=a[y].key;
                        b[k++]=take_left?a[x++]:a[y++];
                    }
                }
                N3GSortNumEntry* tmp=a;a=b;b=tmp;
            }
        }else{
            int passes=0;
            while(diff){++passes;diff>>=8;}
            size_t count8[256];
            for(int pass=0;pass<passes;++pass){
                memset(count8,0,sizeof(count8));
                const int shift=pass*8;
                for(size_t i=0;i<n;++i)
                    count8[(a[i].key>>shift)&0xffu]++;
                size_t sum=0;
                for(int i=0;i<256;++i){
                    size_t c=count8[i];count8[i]=sum;sum+=c;
                }
                for(size_t i=0;i<n;++i)
                    b[count8[(a[i].key>>shift)&0xffu]++]=a[i];
                N3GSortNumEntry* tmp=a;a=b;b=tmp;
            }
        }
        for(size_t i=0;i<n;++i)order[i]=a[i].idx;
        if(n>128){free(a);free(b);}
        free(count);
    }else{
        N3GSortStrEntry a_stack[128],b_stack[128];
        N3GSortStrEntry* a=n<=128?a_stack:(N3GSortStrEntry*)malloc(
            n*sizeof(N3GSortStrEntry));
        N3GSortStrEntry* b=n<=128?b_stack:(N3GSortStrEntry*)malloc(
            n*sizeof(N3GSortStrEntry));
        if(!a||!b){
            if(n>128){free(a);free(b);}
            if(order!=order_stack)free(order);
            n3g_error("memory budget exceeded");
        }
        for(size_t i=0;i<n;++i){
            N3GValue k=keys.as.list->data[i];
            if(k.kind!=N3G_STRING){
                if(n>128){free(a);free(b);}
                if(order!=order_stack)free(order);
                n3g_error("sort_by keys must be all num or all str");
            }
            a[i].key=n3g_str_flat_c(k.as.str);a[i].idx=(uint32_t)i;a[i].pad=0;
        }
        for(size_t width=1;width<n;width*=2){
            for(size_t lo=0;lo<n;lo+=2*width){
                size_t mid=lo+width;if(mid>n)mid=n;
                size_t hi=lo+2*width;if(hi>n)hi=n;
                size_t x=lo,y=mid,k=lo;
                while(k<hi){
                    int take_left;
                    if(x>=mid)take_left=0;
                    else if(y>=hi)take_left=1;
                    else{
                        /* Byte order over the full headed length,
                           as sort_str and str < : strcmp stopped
                           at an embedded NUL (reachable via binary
                           TCP receive), ordering NUL-bearing keys
                           by their prefix only. Identical for
                           NUL-free keys. */
                        size_t la=n3g_str_len_c(a[x].key);
                        size_t lb=n3g_str_len_c(a[y].key);
                        int cmp=memcmp(a[x].key,a[y].key,
                                       la<lb?la:lb);
                        if(!cmp)cmp=la<lb?-1:la>lb?1:0;
                        take_left=desc?cmp>=0:cmp<=0;
                    }
                    b[k++]=take_left?a[x++]:a[y++];
                }
            }
            N3GSortStrEntry* tmp=a;a=b;b=tmp;
        }
        for(size_t i=0;i<n;++i)order[i]=a[i].idx;
        if(n>128){free(a);free(b);}
    }
    N3GValue out=n3g_list_cap(n);
    out.as.list->len=n;
    for(size_t i=0;i<n;++i)
        out.as.list->data[i]=xs.as.list->data[order[i]];
    if(order!=order_stack)free(order);
    return out;
}
/* Direct forms of the std/text trim/starts_with/ends_with
 * wrappers (follow-up 10): the frontend inlines a call whose
 * callee body is exactly the known wrapper
 * (return __strlist_op(s, nil, nil, 7) and friends) to one of
 * these, so a short-string call pays neither the wrapper frame
 * (enter/tick/return, tmp/slot zeroing) nor the kind-multiplexed
 * n3g_strlist_op dispatch. Values, error messages and their
 * precedence are the wrapper's, in its order: cancel/depth
 * (the frame enter), the str parameter checks, the agent ops
 * tick (the wrapper's statement tick), then the primitive body
 * (flatten, byte scan, interned copy; nothing to trim returns
 * the argument itself). Declared shifts, the same class the
 * native primitive already declared: the wrapper frame is gone
 * from error traces, and its GC safepoint with it (collection
 * happens at the next statement boundary; no GC runs inside
 * these helpers, so in-flight caller temporaries stay rooted
 * exactly as they were). The wrapper function itself is still
 * generated and reachable for indirect calls (fn values,
 * dispatch), which keep the frame. N3G_HOT: plain static inline
 * left n3g_trim_v outlined at -O2; the affix compare is a byte
 * loop up to 16 bytes (the memcmp PLT call dominated short
 * affixes) and memcmp past that. */
static inline void n3g_text_wrapper_enter(void){
#if defined(NOD3_PACK_THREAD)
    n3g_cancel_check();
#endif
    if(n3g_call_depth>=256)n3g_error("recursion depth exceeded");
}
N3G_HOT N3GValue n3g_trim_v(N3GValue a){
    n3g_text_wrapper_enter();
    if(a.kind!=N3G_STRING)
        n3g_error("type mismatch: expected str");
    if(n3g_agent_on)n3g_agent_tick();
    const char* s=a.as.str;
    size_t n=n3g_str_len_c(s),lo=0,hi=n;
    if(n3g_str_is_rope(s))s=n3g_str_flat_c(s);
    while(lo<hi&&(s[lo]==' '||s[lo]=='\t'||s[lo]=='\n'||
                  s[lo]=='\r'))lo++;
    while(hi>lo&&(s[hi-1]==' '||s[hi-1]=='\t'||
                  s[hi-1]=='\n'||s[hi-1]=='\r'))hi--;
    if(lo==0&&hi==n)return a;
    return n3g_str_wrap(n3g_copy_len_interned(s+lo,hi-lo));
}
N3G_HOT int n3g_starts_with_b(N3GValue a,N3GValue b){
    n3g_text_wrapper_enter();
    if(a.kind!=N3G_STRING||b.kind!=N3G_STRING)
        n3g_error("type mismatch: expected str");
    if(n3g_agent_on)n3g_agent_tick();
    const char* s=a.as.str;
    const char* affix=b.as.str;
    size_t n=n3g_str_len_c(s),m=n3g_str_len_c(affix);
    if(n3g_str_is_rope(s))s=n3g_str_flat_c(s);
    if(n3g_str_is_rope(affix))affix=n3g_str_flat_c(affix);
    if(m>n)return 0;
    if(m<=16){for(size_t i=0;i<m;++i)if(s[i]!=affix[i])return 0;
        return 1;}
    return !memcmp(s,affix,m);
}
N3G_HOT int n3g_ends_with_b(N3GValue a,N3GValue b){
    n3g_text_wrapper_enter();
    if(a.kind!=N3G_STRING||b.kind!=N3G_STRING)
        n3g_error("type mismatch: expected str");
    if(n3g_agent_on)n3g_agent_tick();
    const char* s=a.as.str;
    const char* affix=b.as.str;
    size_t n=n3g_str_len_c(s),m=n3g_str_len_c(affix);
    if(n3g_str_is_rope(s))s=n3g_str_flat_c(s);
    if(n3g_str_is_rope(affix))affix=n3g_str_flat_c(affix);
    if(m>n)return 0;
    s+=n-m;
    if(m<=16){for(size_t i=0;i<m;++i)if(s[i]!=affix[i])return 0;
        return 1;}
    return !memcmp(s,affix,m);
}
/* String/list ops: native forms behind std/idiom + std/text +
 * std/list (internal primitive __strlist_op(a, b, c, kind), kind a
 * compile-time literal like __hash; no new public builtin, the
 * 100-name surface is unchanged). The pure-NOD3 forms were
 * interpreted push/get/set loops: copy/take/drop/reverse ran
 * 0.26-0.65x Python slices, trim/starts_with/ends_with 0.21-0.48x
 * (a slice allocation + equality scan per call), count_by/
 * group_by 0.55-0.64x Counter/defaultdict (get+set double hash
 * lookup per element), replace three C scans plus a piece list
 * per call. One kind-multiplexed primitive keeps the frontend
 * registration to one name (the __hash precedent); the std
 * wrappers keep the public names, signatures and semantics:
 *   0 part(xs, lo, hi)  new list: lo<=hi xs[lo..hi), lo>hi the
 *     reversed xs[hi..lo); both bounds clamp to [0, len] first
 *     (copy/take/drop/pop_list/reverse_list; input untouched)
 *   1 index_of(xs, value)  first == index or -1
 *   2 count_by(xs)  map str(x) -> count, first-key order
 *   3 group_by(keys, vals)  map key -> [vals...], first-key order
 *   4 index_by(keys, vals)  map key -> val, last wins, first
 *     position kept (set semantics)
 *   5 merge_maps(a, b)  new map, base order then override-only
 *     keys, neither input mutated, values shared shallowly
 *   6 group_sum(keys, vals)  map key -> vals folded with the
 *     binary + operator (string values concatenate, exactly as
 *     the interpreted form's out[k] + row[val] did)
 *   7 trim(s)  space/tab/LF/CR ends dropped; nothing to trim
 *     returns s itself, as the std fast path did
 *   8 starts_with(s, prefix) / 9 ends_with(s, suffix)  byte-exact
 *     (the slice+compare form compared full headed lengths, NUL
 *     bytes included; so does the memcmp here)
 *  10 replace(s, from, to)  non-overlapping left-to-right; empty
 *     from returns s; matches are searched in the C-string
 *     horizon of s (before its first NUL) for the C-string prefix
 *     of from and advance by len(from) -- exactly the contains/
 *     split/join composition for every input where that form
 *     terminated; a from starting with NUL hung that form
 *     (strstr empty-needle loop) and returns s here (declared)
 *  11 extend(a, b)  new list a then b, inputs untouched
 *  12 chars(s)  1-byte strings of s (interned singletons)
 *  13 count_value(xs, value)  how many elements == value
 * Keys for 3/4/6 arrive already str()-converted by the wrapper
 * (the closure/row extraction stays interpreted, called once per
 * element in order, values snapshotted into a flat list so a
 * key closure mutating xs cannot change grouped values; the
 * sort_by decoration precedent). One hash lookup per element
 * (find, then append/increment in place) instead of get+set.
 * No GC runs inside (collection stays at statement boundaries),
 * so the map/list under construction in C locals needs no roots;
 * allocations charge the managed budget as the interpreted form's
 * did, minus its intermediate piece/key lists. Under intent
 * agent this is one native call for the ops budget (the former
 * code charged per interpreted statement; same declared shift as
 * __sort_keyed/__csv_next). General/freestanding only: PE64 IR79
 * refuses it by name (no native blob yet, the __sort_keyed class),
 * so a PE64 program reaching these std wrappers is a compile-time
 * refusal, declared, not a silent divergence. */
static inline size_t n3g_part_bound(double v,size_t len){
    if(!(v>0))return 0;
    if(v>=(double)len)return len;
    return (size_t)v;
}
N3G_COLD N3GValue n3g_strlist_op(N3GValue a,N3GValue b,N3GValue c,
                                 int kind){
    switch(kind){
    case 0:{ /* part */
        if(a.kind!=N3G_LIST)n3g_error("type mismatch: expected list");
        size_t len=a.as.list->len;
        size_t lo=n3g_part_bound(n3g_number(b),len);
        size_t hi=n3g_part_bound(n3g_number(c),len);
        size_t n=lo<=hi?hi-lo:lo-hi;
        N3GValue out=n3g_list_cap(n);
        out.as.list->len=n;
        if(lo<=hi){
            if(n)memcpy(out.as.list->data,a.as.list->data+lo,
                        n*sizeof(N3GValue));
        }else{
            for(size_t i=0;i<n;++i)
                out.as.list->data[i]=a.as.list->data[lo-1-i];
        }
        return out;
    }
    case 11:{ /* extend */
        if(a.kind!=N3G_LIST||b.kind!=N3G_LIST)
            n3g_error("type mismatch: expected list");
        size_t x=a.as.list->len,y=b.as.list->len;
        if(x+y>1000000u)n3g_error("list too large");
        N3GValue out=n3g_list_cap(x+y);
        out.as.list->len=x+y;
        if(x)memcpy(out.as.list->data,a.as.list->data,
                    x*sizeof(N3GValue));
        if(y)memcpy(out.as.list->data+x,b.as.list->data,
                    y*sizeof(N3GValue));
        return out;
    }
    case 1: case 13:{ /* index_of / count_value */
        if(a.kind!=N3G_LIST)n3g_error("type mismatch: expected list");
        size_t n=a.as.list->len;
        if(kind==1){
            for(size_t i=0;i<n;++i)
                if(n3g_equal(a.as.list->data[i],b))
                    return n3g_num((double)i);
            return n3g_num(-1);
        }
        size_t hits=0;
        for(size_t i=0;i<n;++i)
            if(n3g_equal(a.as.list->data[i],b))hits++;
        return n3g_num((double)hits);
    }
    case 2:{ /* count_by */
        if(a.kind!=N3G_LIST)n3g_error("type mismatch: expected list");
        size_t n=a.as.list->len;
        size_t cap=n<4?4:n>1024?1024:n;
        N3GValue out=n3g_map_cap_indexed(cap);
        N3GMap* m=out.as.map;
        for(size_t i=0;i<n;++i){
            N3GValue x=a.as.list->data[i];
            const char* k=x.kind==N3G_STRING
                ?n3g_str_flat_c(x.as.str):n3g_text(x);
            long at=n3g_map_find(m,k);
            /* Count is a number by construction and <= n, so the
             * finite check in n3g_num is unreachable here. */
            if(at>=0)m->values[at].as.number+=1;
            else n3g_map_append(m,k,n3g_num(1));
        }
        return out;
    }
    case 3: case 4: case 6:{ /* group_by / index_by / group_sum */
        if(a.kind!=N3G_LIST||b.kind!=N3G_LIST)
            n3g_error("type mismatch: expected list");
        size_t n=a.as.list->len;
        if(b.as.list->len!=n)
            n3g_error("group_by key count mismatch");
        size_t cap=n<4?4:n>1024?1024:n;
        N3GValue out=n3g_map_cap_indexed(cap);
        N3GMap* m=out.as.map;
        for(size_t i=0;i<n;++i){
            const char* k=n3g_string(a.as.list->data[i]);
            N3GValue v=b.as.list->data[i];
            long at=n3g_map_find(m,k);
            if(kind==3){
                if(at>=0){
                    /* Group list by construction; its length is
                     * bounded by n (<= the 1M list cap), so the
                     * kind and too-large checks in n3g_push are
                     * unreachable. Growth is push's, verbatim. */
                    N3GList* g=m->values[at].as.list;
                    if(g->len==g->cap){
                        size_t gcap=g->cap?g->cap*2:8;
                        if(gcap>1000000u)gcap=1000000u;
                        N3GValue* gp=(N3GValue*)n3g_malloc(
                            gcap*sizeof(N3GValue));
                        if(g->len)memcpy(gp,g->data,
                            g->len*sizeof(N3GValue));
                        g->data=gp;g->cap=gcap;
                    }
                    g->data[g->len++]=v;
                }else{
                    N3GValue group=n3g_list_cap(4);
                    group.as.list->data[0]=v;
                    group.as.list->len=1;
                    n3g_map_append(m,k,group);
                }
            }else if(kind==4){
                if(at>=0)m->values[at]=v;
                else n3g_map_append(m,k,v);
            }else{
                if(at>=0)
                    m->values[at]=n3g_binary("+",m->values[at],v);
                else n3g_map_append(m,k,v);
            }
        }
        return out;
    }
    case 5:{ /* merge_maps */
        if(a.kind!=N3G_MAP||b.kind!=N3G_MAP)
            n3g_error("type mismatch: expected map");
        N3GMap* base=a.as.map;N3GMap* over=b.as.map;
        N3GValue out=n3g_map_cap(base->len+over->len);
        N3GMap* m=out.as.map;
        if(base->len){
            memcpy(m->keys,base->keys,base->len*sizeof(char*));
            memcpy(m->values,base->values,
                   base->len*sizeof(N3GValue));
            m->len=base->len;
            if(m->len>=N3G_MAP_INDEX_MIN){
                size_t icap=32;
                while(m->len*10>icap*7)icap*=2;
                n3g_map_reindex(m,icap);
            }
        }
        for(size_t i=0;i<over->len;++i){
            long at=n3g_map_find(m,over->keys[i]);
            if(at>=0)m->values[at]=over->values[i];
            else n3g_map_append(m,over->keys[i],over->values[i]);
        }
        return out;
    }
    case 7:{ /* trim */
        const char* s=n3g_string(a);
        size_t n=n3g_str_len_c(s),lo=0,hi=n;
        while(lo<hi&&(s[lo]==' '||s[lo]=='\t'||s[lo]=='\n'||
                      s[lo]=='\r'))lo++;
        while(hi>lo&&(s[hi-1]==' '||s[hi-1]=='\t'||
                      s[hi-1]=='\n'||s[hi-1]=='\r'))hi--;
        if(lo==0&&hi==n)return a;
        return n3g_str_wrap(n3g_copy_len_interned(s+lo,hi-lo));
    }
    case 8: case 9:{ /* starts_with / ends_with */
        const char* s=n3g_string(a);
        const char* affix=n3g_string(b);
        size_t n=n3g_str_len_c(s),m=n3g_str_len_c(affix);
        if(m>n)return n3g_bool(0);
        return n3g_bool(!memcmp(s+(kind==8?0:n-m),affix,m));
    }
    case 10:{ /* replace */
        const char* s=n3g_string(a);
        const char* from=n3g_string(b);
        const char* to=n3g_string(c);
        size_t flen=n3g_str_len_c(from);
        if(!flen)return a;
        size_t needle=0;
        while(needle<flen&&from[needle])needle++;
        if(!needle)return a; /* declared: old form hung here */
        size_t n=n3g_str_len_c(s),tolen=n3g_str_len_c(to);
        const char* nul=(const char*)memchr(s,0,n);
        size_t horizon=nul?(size_t)(nul-s):n;
        /* Count pass: total result length, same walk as fill. */
        size_t total=0,pos=0,count=0;
        while(pos<horizon){
            const char* q=strstr(s+pos,from);
            if(!q)break;
            size_t at=(size_t)(q-s);
            total+=(at-pos)+tolen;
            count++;
            pos=at+flen;
            if(pos>n)pos=n;
        }
        if(!count)return a;
        total+=n-pos;
        if(total<=1){
            /* Interned like the join() this replaces. */
            char one=0;size_t w=0;pos=0;
            while(pos<horizon&&w<total){
                const char* q=strstr(s+pos,from);
                if(!q)break;
                size_t at=(size_t)(q-s);
                for(size_t i=pos;i<at&&w<total;++i)one=s[i],w++;
                for(size_t i=0;i<tolen&&w<total;++i)one=to[i],w++;
                pos=at+flen;
                if(pos>n)pos=n;
            }
            for(size_t i=pos;i<n&&w<total;++i)one=s[i],w++;
            return n3g_str_wrap(total?n3g_singleton(
                (unsigned char)one):n3g_empty_string());
        }
        char* out=n3g_str_alloc(total);
        size_t w=0;pos=0;
        while(pos<horizon){
            const char* q=strstr(s+pos,from);
            if(!q)break;
            size_t at=(size_t)(q-s);
            memcpy(out+w,s+pos,at-pos);w+=at-pos;
            memcpy(out+w,to,tolen);w+=tolen;
            pos=at+flen;
            if(pos>n)pos=n;
        }
        memcpy(out+w,s+pos,n-pos);
        return n3g_str_wrap(out);
    }
    case 12:{ /* chars */
        const char* s=n3g_string(a);
        size_t n=n3g_str_len_c(s);
        if(n>1000000u)n3g_error("list too large");
        N3GValue out=n3g_list_cap(n);
        out.as.list->len=n;
        for(size_t i=0;i<n;++i)
            out.as.list->data[i]=n3g_str_wrap(
                n3g_singleton((unsigned char)s[i]));
        return out;
    }
    default:
        n3g_error("internal primitive kind");
    }
}
/* CSV streaming: native one-row parser behind std/csv csv_cursor/
 * csv_next and parse_csv (internal primitive __csv_next, no new
 * public builtin: the 92-name surface is unchanged). Semantics are
 * exactly the former std/csv.n3 interpreted parser, which remains
 * the specification: fields separated by ",", rows by LF, CRLF or
 * CR; a field starting with '"' is quoted ("" is one quote, commas
 * and newlines are data) and after the closing quote only ",",
 * a row terminator or end of input may follow; a '"' inside an
 * unquoted field is an error; spaces are data; empty fields are
 * kept; a trailing row terminator adds no row; a blank line is a
 * row with one empty field; rows may have different lengths.
 * __csv_next(s, pos) parses ONE row starting at byte pos and
 * returns [row, next_pos, 0], [nil, pos, 1] at end of input
 * (pos == len, which also covers empty input and the position
 * after a trailing terminator), or [nil, error_pos, 2] on
 * invalid_csv. Only the current row is materialized, so a caller
 * aggregating row by row holds O(row) parsed data instead of the
 * whole table (the confronto bench: 80k rows retained ~66 MiB of
 * row/field objects; streaming retains one row). parse_csv is the
 * same cursor collected into a list, so both share one grammar.
 * Limits are the existing defined ones: the row list entry cap
 * 1,000,000 and the managed-memory/agent budgets charge every
 * allocation (n3g_malloc), so hostile input ends in the same
 * defined runtime/budget error as building the row by hand; work
 * is linear in the row length and no recursion is used. The old
 * slice() index cap (10,000,000) no longer bounds the input or a
 * field position: a quoted field past it parses instead of
 * trapping "invalid index" (declared widening; the quote-free
 * split fast path already had no such cap). No GC runs inside
 * (collection stays at statement boundaries), so the row under
 * construction in C locals needs no roots. Under intent agent
 * this is one native call per row for the ops budget (the former
 * code charged per interpreted statement; same declared shift as
 * __json_parse), while allocations charge the memory budget. */
static N3GValue n3g_csv_step(N3GValue row,size_t pos,int status){
    N3GValue step=n3g_list_cap(3);
    n3g_push(step,row);
    n3g_push(step,n3g_num((double)pos));
    n3g_push(step,n3g_num((double)status));
    return step;
}
N3G_COLD N3GValue n3g_csv_next(N3GValue input,N3GValue pos_value){
    const char* s=n3g_string(input);
    size_t n=n3g_str_len_c(s);
    double raw=n3g_number(pos_value);
    if(raw<0||raw>(double)n||floor(raw)!=raw)
        n3g_error("invalid index");
    size_t i=(size_t)raw;
    if(i>=n)return n3g_csv_step(n3g_nil(),i,1);
    N3GValue row=n3g_list_cap(8);
    for(;;){
        N3GValue field;
        if(s[i]=='"'){
            /* Quoted field: validate and count decoded bytes
             * first, then allocate the exact string once. */
            size_t j=i+1,outlen=0;
            int escaped=0;
            for(;;){
                if(j>=n)return n3g_csv_step(n3g_nil(),j,2);
                if(s[j]=='"'){
                    if(j+1<n&&s[j+1]=='"'){
                        escaped=1;outlen++;j+=2;continue;
                    }
                    break; /* closing quote at j */
                }
                outlen++;j++;
            }
            if(!escaped){
                field=n3g_str_wrap(
                    n3g_copy_len_interned(s+i+1,outlen));
            }else if(outlen<=1){
                field=n3g_str_wrap(outlen?n3g_singleton('"')
                                         :n3g_empty_string());
            }else{
                char* buf=n3g_str_alloc(outlen);
                size_t r=i+1,w=0;
                while(r<j){
                    if(s[r]=='"'){buf[w++]='"';r+=2;}
                    else buf[w++]=s[r++];
                }
                field=n3g_str_wrap(buf);
            }
            i=j+1;
        }else{
            size_t j=i;
            while(j<n&&s[j]!=','&&s[j]!='\n'&&s[j]!='\r'){
                if(s[j]=='"')return n3g_csv_step(n3g_nil(),j,2);
                j++;
            }
            field=n3g_str_wrap(n3g_copy_len_interned(s+i,j-i));
            i=j;
        }
        n3g_push(row,field);
        if(i>=n)return n3g_csv_step(row,i,0);
        if(s[i]==','){
            i++;
            if(i>=n){
                n3g_push(row,n3g_str_wrap(n3g_empty_string()));
                return n3g_csv_step(row,i,0);
            }
            continue;
        }
        if(s[i]=='\n')return n3g_csv_step(row,i+1,0);
        if(s[i]=='\r'){
            i++;
            if(i<n&&s[i]=='\n')i++;
            return n3g_csv_step(row,i,0);
        }
        return n3g_csv_step(n3g_nil(),i,2); /* junk after quote */
    }
}
#define N3G_HASH_STRLEN(s) n3g_str_len_c(s)
#define N3G_HASH_HEX_STR(s) n3g_str(s)
/* Hash-native: native FNV-1a/SHA-1/SHA-256 behind std/hash and
 * std/kit sha256_bytes (internal primitive __hash(value, kind),
 * no new public builtin: the 92-name surface is unchanged).
 * kind: 0 fnv1a32(str)->num, 1 sha256(str)->hex, 2 sha1(str)->
 * byte list, 3 sha1(str)->hex, 4 sha256(byte list)->byte list.
 * Semantics are exactly the former interpreted std/hash.n3:
 * string kinds hash the string bytes and a byte outside the
 * supported set (tab/LF/CR, printable ASCII, 128..191, 194..244;
 * see std/bytes.n3) is the defined error "unsupported_byte";
 * the list kind accepts every byte 0..255 and anything else is
 * "invalid_byte". Pure computation: no capability, no I/O.
 * Input is already in memory (string/list caps apply upstream);
 * blocks are compressed streaming over it with O(1) extra state
 * (one 64-byte block), no copy and no padding allocation, so
 * hostile size ends in the existing upstream caps/budgets, never
 * a crash or hang: work is linear in the input length. No GC
 * runs inside, so C locals need no roots. Under intent agent
 * this is one native call for the ops budget (the former code
 * charged per interpreted statement; same declared shift as
 * __json_parse), while the result allocation is charged to the
 * memory budget like any other. */
static int n3g_hash_byte_ok(unsigned char c){
    return c==9||c==10||c==13||(c>=32&&c<=126)||
           (c>=128&&c<=191)||(c>=194&&c<=244);
}
static uint32_t n3g_hash_rotr(uint32_t x,int n){
    return (x>>n)|(x<<(32-n));
}
static void n3g_sha256_block(uint32_t h[8],const unsigned char* p){
    static const uint32_t k[64]={
     0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,
     0x59f111f1u,0x923f82a4u,0xab1c5ed5u,0xd807aa98u,0x12835b01u,
     0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,
     0xc19bf174u,0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,
     0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,0x983e5152u,
     0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,
     0x06ca6351u,0x14292967u,0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,
     0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
     0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,
     0xd6990624u,0xf40e3585u,0x106aa070u,0x19a4c116u,0x1e376c08u,
     0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,
     0x682e6ff3u,0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,
     0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u};
    uint32_t w[64];
    for(int t=0;t<16;t++)
        w[t]=((uint32_t)p[t*4]<<24)|((uint32_t)p[t*4+1]<<16)|
             ((uint32_t)p[t*4+2]<<8)|(uint32_t)p[t*4+3];
    for(int t=16;t<64;t++){
        uint32_t x=w[t-15],y=w[t-2];
        uint32_t s0=n3g_hash_rotr(x,7)^n3g_hash_rotr(x,18)^(x>>3);
        uint32_t s1=n3g_hash_rotr(y,17)^n3g_hash_rotr(y,19)^(y>>10);
        w[t]=w[t-16]+s0+w[t-7]+s1;
    }
    uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
    for(int t=0;t<64;t++){
        uint32_t s1=n3g_hash_rotr(e,6)^n3g_hash_rotr(e,11)^
                    n3g_hash_rotr(e,25);
        uint32_t ch=g^(e&(f^g));
        uint32_t temp1=hh+s1+ch+k[t]+w[t];
        uint32_t s0=n3g_hash_rotr(a,2)^n3g_hash_rotr(a,13)^
                    n3g_hash_rotr(a,22);
        uint32_t maj=(a&b)^(c&(a^b));
        uint32_t temp2=s0+maj;
        hh=g;g=f;f=e;e=d+temp1;d=c;c=b;b=a;a=temp1+temp2;
    }
    h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=hh;
}
static void n3g_sha1_block(uint32_t h[5],const unsigned char* p){
    uint32_t w[80];
    for(int t=0;t<16;t++)
        w[t]=((uint32_t)p[t*4]<<24)|((uint32_t)p[t*4+1]<<16)|
             ((uint32_t)p[t*4+2]<<8)|(uint32_t)p[t*4+3];
    for(int t=16;t<80;t++){
        uint32_t x=w[t-3]^w[t-8]^w[t-14]^w[t-16];
        w[t]=(x<<1)|(x>>31);
    }
    uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4];
    for(int t=0;t<80;t++){
        uint32_t f,k;
        if(t<20){f=d^(b&(c^d));k=0x5a827999u;}
        else if(t<40){f=b^c^d;k=0x6ed9eba1u;}
        else if(t<60){f=(b&c)^(d&(b^c));k=0x8f1bbcdcu;}
        else{f=b^c^d;k=0xca62c1d6u;}
        uint32_t temp=((a<<5)|(a>>27))+f+e+k+w[t];
        e=d;d=c;c=(b<<30)|(b>>2);b=a;a=temp;
    }
    h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;h[4]+=e;
}
/* Feed the tail (tail_len < 64 bytes in buf) plus SHA padding for
 * a message of total_len bytes, compressing one or two blocks. */
static void n3g_hash_pad(int sha256,uint32_t* h,unsigned char* buf,
                         size_t tail_len,uint64_t total_len){
    buf[tail_len]=0x80;
    if(tail_len>=56){
        for(size_t i=tail_len+1;i<64;i++)buf[i]=0;
        if(sha256)n3g_sha256_block(h,buf);
        else n3g_sha1_block(h,buf);
        tail_len=0;
        buf[0]=0;
    }
    for(size_t i=tail_len+1;i<56;i++)buf[i]=0;
    uint64_t bits=total_len*8u;
    for(int i=0;i<8;i++)buf[56+i]=(unsigned char)(bits>>(56-8*i));
    if(sha256)n3g_sha256_block(h,buf);
    else n3g_sha1_block(h,buf);
}
static N3GValue n3g_hash_result(int kind,const uint32_t* h,int words){
    if(kind==0)return n3g_io_result(1,n3g_num((double)h[0]),NULL);
    if(kind==2||kind==4){
        N3GValue out=n3g_list_cap((size_t)words*4u);
        for(int i=0;i<words;i++)
            for(int j=0;j<4;j++)
                n3g_push(out,n3g_num((double)((h[i]>>(24-8*j))&255u)));
        return n3g_io_result(1,out,NULL);
    }
    char hex[65];
    static const char digits[]="0123456789abcdef";
    for(int i=0;i<words;i++)
        for(int j=0;j<8;j++)
            hex[i*8+j]=digits[(h[i]>>(28-4*j))&15u];
    hex[words*8]=0;
    return n3g_io_result(1,N3G_HASH_HEX_STR(hex),NULL);
}
N3G_COLD N3GValue n3g_hash(N3GValue input,int kind){
    uint32_t h[8]={0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
                   0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u};
    if(kind==2||kind==3){
        h[0]=0x67452301u;h[1]=0xefcdab89u;h[2]=0x98badcfeu;
        h[3]=0x10325476u;h[4]=0xc3d2e1f0u;
    }
    const int sha256=(kind==1||kind==4);
    const int words=kind==0?1:(kind==2||kind==3)?5:8;
    unsigned char buf[64];
    if(kind==4){
        if(input.kind!=N3G_LIST)n3g_error("expected a list");
        N3GList* list=input.as.list;
        size_t fill=0;
        for(size_t i=0;i<list->len;i++){
            N3GValue v=list->data[i];
            if(v.kind!=N3G_NUMBER||floor(v.as.number)!=v.as.number||
               v.as.number<0||v.as.number>255)
                return n3g_io_result(0,n3g_nil(),"invalid_byte");
            buf[fill++]=(unsigned char)v.as.number;
            if(fill==64){n3g_sha256_block(h,buf);fill=0;}
        }
        n3g_hash_pad(1,h,buf,fill,(uint64_t)list->len);
        return n3g_hash_result(kind,h,words);
    }
    const unsigned char* s=(const unsigned char*)n3g_string(input);
    size_t n=N3G_HASH_STRLEN((const char*)s);
    if(kind==0){
        uint32_t hash=2166136261u;
        for(size_t i=0;i<n;i++){
            if(!n3g_hash_byte_ok(s[i]))
                return n3g_io_result(0,n3g_nil(),"unsupported_byte");
            hash=(hash^s[i])*16777619u;
        }
        h[0]=hash;
        return n3g_hash_result(kind,h,words);
    }
    size_t pos=0;
    while(pos+64<=n){
        for(int i=0;i<64;i++)
            if(!n3g_hash_byte_ok(s[pos+(size_t)i]))
                return n3g_io_result(0,n3g_nil(),"unsupported_byte");
        if(sha256)n3g_sha256_block(h,s+pos);
        else n3g_sha1_block(h,s+pos);
        pos+=64;
    }
    size_t tail=n-pos;
    for(size_t i=0;i<tail;i++){
        if(!n3g_hash_byte_ok(s[pos+i]))
            return n3g_io_result(0,n3g_nil(),"unsupported_byte");
        buf[i]=s[pos+i];
    }
    n3g_hash_pad(sha256,h,buf,tail,(uint64_t)n);
    return n3g_hash_result(kind,h,words);
}
/* Raster pack: native shaded rasterizer (internal primitive
 * __raster_shaded, no new public builtin: the 100-name surface
 * is unchanged), the compiled path behind std/scene3d's
 * world-space face colors. It is an exact C replica of the
 * shaded branch of std/gfx3d.n3 g3_render_core +
 * g3_raster_tri, which remains the specification:
 *   __raster_shaded(verts_flat, faces_flat, colors_flat, mvp16,
 *                   ox, oy, w, h, bg_packed, cull_int)
 * verts_flat is xyz per world vertex, faces_flat three vertex
 * indices per face, colors_flat the final r,g,b (0..255) per
 * face, mvp16 the row-major model-view-projection matrix
 * applied as in g3_transform (clip = mvp * (x,y,z,1); the
 * caller composes model into it, scene3d passes view_proj over
 * world vertices exactly as g3_render_shaded with an identity
 * model did), bg_packed = r*65536+g*256+b, cull_int 0/1.
 * Success: [commands, drawn, spans, pixels, clipped] where
 * commands is byte-identical in structure and order to
 * g3_render_core's (background "rect" first, then one rect per
 * horizontal run of equal color, rows top to bottom) and the
 * counters keep their semantics (drawn = faces passing clip/
 * degenerate/cull, pixels = z-test winners including later
 * overwrites, clipped = faces the clipper touched). Failure:
 * [nil, error_name, 0, 0, 0] with error_name one of
 * invalid_vertices, invalid_faces, invalid_colors,
 * invalid_mvp, invalid_viewport, invalid_background,
 * invalid_cull, invalid_geometry (finite inputs whose clip
 * coordinates overflow the declared 1e150 magnitude bound or
 * whose projection is non-finite: the pure-NOD3 path raises a
 * non-finite runtime error there) or too_many_spans (spans
 * would exceed 9998, as in g3_render_core). Validation runs
 * in argument order and is total: types, lengths, index and
 * color ranges, repeated face indices, finite vertex/matrix
 * values, at most 12000 vertices / 4000 faces, viewport
 * 16..640 x 16..480 with |ox|,|oy| <= 100000 (the scene3d
 * origin bound), so hostile input ends in a defined error,
 * never a crash. The arithmetic transliterates the NOD3
 * expressions in the same grouping and order (homogeneous
 * Sutherland-Hodgman clip, axis 0..2, positive side then
 * negative; whole-polygon signed-area cull, abs(area2) >
 * 0.001 and area2 < 0 when culling; any cw <= 0 degenerate;
 * fan triangulation; scanline pixel-center coverage; z-buffer
 * initialised to 2, z accepted in [-1,1] with strict z < zbuf;
 * per-row ranges and run-length encoding), so the same scene
 * hashes identically through either path. Pure computation:
 * no capability, no I/O. One scratch block (clip positions,
 * z/color buffers, row ranges) plus the result lists are
 * charged to the managed-memory budget like any allocation;
 * no GC runs inside, so C locals need no roots. Under intent
 * agent this is one native call for the ops budget (the
 * pure-NOD3 path charged per statement; same declared shift
 * as __json_parse/__hash). PE64 IR79 has no native blob for
 * this primitive and refuses it at compile time by name
 * (docs/TARGETS.md); the classic pure-NOD3 s3_render path is
 * unaffected and remains PE64. In the freestanding runtime
 * the scratch and result charge the static arena (never
 * freed), so a large viewport can end in the defined
 * "memory budget exceeded" error there. */
static int n3g_raster_finite(double v){
    return v==v&&v<=1.7976931348623157e308&&
           v>=-1.7976931348623157e308;
}
static int n3g_raster_int(N3GValue v,double lo,double hi,
                          int* out){
    if(v.kind!=N3G_NUMBER||floor(v.as.number)!=v.as.number||
       v.as.number<lo||v.as.number>hi)return 0;
    *out=(int)v.as.number;
    return 1;
}
static N3GValue n3g_raster_error(const char* name){
    N3GValue out=n3g_list_cap(5);
    n3g_push(out,n3g_nil());
    n3g_push(out,n3g_str(name));
    n3g_push(out,n3g_num(0));
    n3g_push(out,n3g_num(0));
    n3g_push(out,n3g_num(0));
    return out;
}
static double n3g_raster_clip_distance(const double* v,
                                       int axis,int sign){
    if(sign>0)return v[3]-v[axis];
    return v[3]+v[axis];
}
static int n3g_raster_clip_inside(const double* v){
    for(int axis=0;axis<3;axis++){
        if(n3g_raster_clip_distance(v,axis,1)<0||
           n3g_raster_clip_distance(v,axis,-1)<0)return 0;
    }
    return 1;
}
/* Clip one triangle (xyz w per vertex) against the six
 * frustum planes; returns the polygon vertex count (0..9,
 * same winding) written to poly (room for 12), or -1 if the
 * defensive capacity bound is hit. */
static int n3g_raster_clip_triangle(const double* a,
                                    const double* b,
                                    const double* c,
                                    double* poly){
    double cur[12*4],next[12*4];
    memcpy(cur,a,4*sizeof(double));
    memcpy(cur+4,b,4*sizeof(double));
    memcpy(cur+8,c,4*sizeof(double));
    int count=3;
    for(int axis=0;axis<3&&count>0;axis++){
        for(int side=0;side<2&&count>0;side++){
            const int sign=side==0?1:-1;
            int ncount=0;
            for(int i=0;i<count;i++){
                const double* cur_v=cur+i*4;
                const double* prev=
                    cur+(i>0?i-1:count-1)*4;
                const double d_cur=
                    n3g_raster_clip_distance(cur_v,axis,sign);
                const double d_prev=
                    n3g_raster_clip_distance(prev,axis,sign);
                if(d_cur>=0){
                    if(d_prev<0){
                        if(ncount>=12)return -1;
                        const double t=
                            d_prev/(d_prev-d_cur);
                        double* out=next+ncount*4;
                        for(int k=0;k<4;k++)
                            out[k]=prev[k]+
                                (cur_v[k]-prev[k])*t;
                        ncount++;
                    }
                    if(ncount>=12)return -1;
                    memcpy(next+ncount*4,cur_v,
                           4*sizeof(double));
                    ncount++;
                }else if(d_prev>=0){
                    if(ncount>=12)return -1;
                    const double t=d_prev/(d_prev-d_cur);
                    double* out=next+ncount*4;
                    for(int k=0;k<4;k++)
                        out[k]=prev[k]+(cur_v[k]-prev[k])*t;
                    ncount++;
                }
            }
            memcpy(cur,next,(size_t)ncount*4*sizeof(double));
            count=ncount;
        }
    }
    memcpy(poly,cur,(size_t)count*4*sizeof(double));
    return count;
}
/* Scanline fill with per-pixel z test, transliterating
 * g3_raster_tri: a/b/c are screen (x, y, z). Returns pixels
 * written (z-test winners); *overflow is set when the z
 * slope/intercept overflows (non-finite in the NOD3 path). */
static long long n3g_raster_tri(double* zbuf,int32_t* cbuf,
                                int* ranges,int w,int h,
                                const double* a,
                                const double* b,
                                const double* c,
                                int32_t packed,
                                int* overflow){
    const double area2=(b[0]-a[0])*(c[1]-a[1])-
                       (b[1]-a[1])*(c[0]-a[0]);
    if(fabs(area2)<0.001)return 0;
    double min_y=a[1];
    if(b[1]<min_y)min_y=b[1];
    if(c[1]<min_y)min_y=c[1];
    double max_y=a[1];
    if(b[1]>max_y)max_y=b[1];
    if(c[1]>max_y)max_y=c[1];
    int y0=(int)ceil(min_y-0.5);
    int y1=(int)floor(max_y-0.5);
    if(y0<0)y0=0;
    if(y1>=h)y1=h-1;
    long long written=0;
    for(int y=y0;y<=y1;y++){
        const double py=y+0.5;
        double hit_x0=0,hit_z0=0,hit_x1=0,hit_z1=0;
        int hits=0;
        for(int e=0;e<3;e++){
            const double* p=a;
            const double* q=b;
            if(e==1){p=b;q=c;}
            if(e==2){p=c;q=a;}
            if((p[1]<=py&&q[1]>py)||(q[1]<=py&&p[1]>py)){
                const double t=(py-p[1])/(q[1]-p[1]);
                if(hits==0){
                    hit_x0=p[0]+t*(q[0]-p[0]);
                    hit_z0=p[2]+t*(q[2]-p[2]);
                }else{
                    hit_x1=p[0]+t*(q[0]-p[0]);
                    hit_z1=p[2]+t*(q[2]-p[2]);
                }
                hits++;
            }
        }
        if(hits==2){
            double x_left=hit_x0,z_left=hit_z0;
            double x_right=hit_x1,z_right=hit_z1;
            if(x_left>x_right){
                x_left=hit_x1;z_left=hit_z1;
                x_right=hit_x0;z_right=hit_z0;
            }
            int x0=(int)ceil(x_left-0.5);
            int x1=(int)floor(x_right-0.5);
            if(x0<0)x0=0;
            if(x1>=w)x1=w-1;
            if(x1>=x0){
                if(x0<ranges[y*2])ranges[y*2]=x0;
                if(x1>ranges[y*2+1])ranges[y*2+1]=x1;
                double dz=0;
                if(x_right>x_left)
                    dz=(z_right-z_left)/(x_right-x_left);
                double z=z_left+dz*(x0+0.5-x_left);
                if(!n3g_raster_finite(dz)||
                   !n3g_raster_finite(z)){
                    *overflow=1;
                    return written;
                }
                size_t index=(size_t)y*(size_t)w+(size_t)x0;
                for(int x=x0;x<=x1;x++){
                    if(z<zbuf[index]&&z>=-1&&z<=1){
                        zbuf[index]=z;
                        cbuf[index]=packed;
                        written++;
                    }
                    z=z+dz;
                    index++;
                }
            }
        }
    }
    return written;
}
static N3GValue n3g_raster_rect(int x,int y,int w,int h,
                                int32_t packed){
    N3GValue cmd=n3g_list_cap(8);
    n3g_push(cmd,n3g_str("rect"));
    n3g_push(cmd,n3g_num((double)x));
    n3g_push(cmd,n3g_num((double)y));
    n3g_push(cmd,n3g_num((double)w));
    n3g_push(cmd,n3g_num((double)h));
    n3g_push(cmd,n3g_num((double)(packed/65536)));
    n3g_push(cmd,n3g_num((double)((packed/256)%256)));
    n3g_push(cmd,n3g_num((double)(packed%256)));
    return cmd;
}
N3G_COLD N3GValue n3g_raster_shaded(
        N3GValue verts,N3GValue faces,N3GValue colors,
        N3GValue mvp_value,N3GValue ox_value,
        N3GValue oy_value,N3GValue w_value,N3GValue h_value,
        N3GValue bg_value,N3GValue cull_value){
    if(verts.kind!=N3G_LIST||verts.as.list->len%3!=0||
       verts.as.list->len>36000)
        return n3g_raster_error("invalid_vertices");
    const size_t nverts=verts.as.list->len/3;
    for(size_t i=0;i<verts.as.list->len;i++){
        const N3GValue v=verts.as.list->data[i];
        if(v.kind!=N3G_NUMBER||!n3g_raster_finite(v.as.number))
            return n3g_raster_error("invalid_vertices");
    }
    if(faces.kind!=N3G_LIST||faces.as.list->len%3!=0||
       faces.as.list->len>12000)
        return n3g_raster_error("invalid_faces");
    const size_t nfaces=faces.as.list->len/3;
    for(size_t f=0;f<nfaces;f++){
        int idx[3];
        for(int k=0;k<3;k++){
            if(!n3g_raster_int(
                    faces.as.list->data[f*3+(size_t)k],
                    0,(double)nverts-1,&idx[k]))
                return n3g_raster_error("invalid_faces");
        }
        if(idx[0]==idx[1]||idx[1]==idx[2]||idx[0]==idx[2])
            return n3g_raster_error("invalid_faces");
    }
    if(colors.kind!=N3G_LIST||
       colors.as.list->len!=nfaces*3)
        return n3g_raster_error("invalid_colors");
    for(size_t i=0;i<colors.as.list->len;i++){
        int channel;
        if(!n3g_raster_int(colors.as.list->data[i],0,255,
                           &channel))
            return n3g_raster_error("invalid_colors");
    }
    if(mvp_value.kind!=N3G_LIST||
       mvp_value.as.list->len!=16)
        return n3g_raster_error("invalid_mvp");
    double m[16];
    for(int i=0;i<16;i++){
        const N3GValue v=mvp_value.as.list->data[i];
        if(v.kind!=N3G_NUMBER||!n3g_raster_finite(v.as.number))
            return n3g_raster_error("invalid_mvp");
        m[i]=v.as.number;
    }
    int ox,oy,w,h,bg,cull;
    if(!n3g_raster_int(ox_value,-100000,100000,&ox)||
       !n3g_raster_int(oy_value,-100000,100000,&oy)||
       !n3g_raster_int(w_value,16,640,&w)||
       !n3g_raster_int(h_value,16,480,&h))
        return n3g_raster_error("invalid_viewport");
    if(!n3g_raster_int(bg_value,0,16777215,&bg))
        return n3g_raster_error("invalid_background");
    if(!n3g_raster_int(cull_value,0,1,&cull))
        return n3g_raster_error("invalid_cull");
    const size_t npix=(size_t)w*(size_t)h;
    double* clipv=(double*)n3g_malloc(
        (nverts*4+npix)*sizeof(double)+
        (npix+(size_t)h*2)*sizeof(int32_t));
    double* zbuf=clipv+nverts*4;
    int32_t* cbuf=(int32_t*)(zbuf+npix);
    int* ranges=(int*)(cbuf+npix);
    for(size_t i=0;i<nverts;i++){
        const double x=verts.as.list->data[i*3].as.number;
        const double y=verts.as.list->data[i*3+1].as.number;
        const double z=verts.as.list->data[i*3+2].as.number;
        double* clip=clipv+i*4;
        clip[0]=m[0]*x+m[1]*y+m[2]*z+m[3];
        clip[1]=m[4]*x+m[5]*y+m[6]*z+m[7];
        clip[2]=m[8]*x+m[9]*y+m[10]*z+m[11];
        clip[3]=m[12]*x+m[13]*y+m[14]*z+m[15];
        for(int k=0;k<4;k++){
            if(!n3g_raster_finite(clip[k])||
               fabs(clip[k])>1e150)
                return n3g_raster_error("invalid_geometry");
        }
    }
    for(size_t i=0;i<npix;i++){zbuf[i]=2;cbuf[i]=-1;}
    for(int y=0;y<h;y++){ranges[y*2]=w;ranges[y*2+1]=-1;}
    long long drawn=0,clipped_faces=0,pixels=0;
    for(size_t fi=0;fi<nfaces;fi++){
        int idx[3];
        for(int k=0;k<3;k++)
            idx[k]=(int)faces.as.list->data[fi*3+(size_t)k]
                       .as.number;
        const double* ca=clipv+(size_t)idx[0]*4;
        const double* cb=clipv+(size_t)idx[1]*4;
        const double* cc=clipv+(size_t)idx[2]*4;
        double poly[12*4];
        int npoly;
        if(!n3g_raster_clip_inside(ca)||
           !n3g_raster_clip_inside(cb)||
           !n3g_raster_clip_inside(cc)){
            clipped_faces++;
            npoly=n3g_raster_clip_triangle(ca,cb,cc,poly);
            if(npoly<0)
                return n3g_raster_error("invalid_geometry");
        }else{
            memcpy(poly,ca,4*sizeof(double));
            memcpy(poly+4,cb,4*sizeof(double));
            memcpy(poly+8,cc,4*sizeof(double));
            npoly=3;
        }
        if(npoly>=3){
            double screen[12*3];
            int degenerate=0;
            for(int pi=0;pi<npoly;pi++){
                const double* v=poly+pi*4;
                if(v[3]<=0){
                    degenerate=1;
                    screen[pi*3]=0;
                    screen[pi*3+1]=0;
                    screen[pi*3+2]=0;
                }else{
                    const double inv_w=1/v[3];
                    const double sx=(v[0]*inv_w+1)*w/2;
                    const double sy=(1-v[1]*inv_w)*h/2;
                    const double sz=v[2]*inv_w;
                    if(!n3g_raster_finite(inv_w)||
                       !n3g_raster_finite(sx)||
                       !n3g_raster_finite(sy)||
                       !n3g_raster_finite(sz))
                        return n3g_raster_error(
                            "invalid_geometry");
                    screen[pi*3]=sx;
                    screen[pi*3+1]=sy;
                    screen[pi*3+2]=sz;
                }
            }
            if(!degenerate){
                double area2=0;
                for(int si=0;si<npoly;si++){
                    const double* p0=screen+si*3;
                    const double* p1=screen+
                        (si+1<npoly?si+1:0)*3;
                    area2=area2+p0[0]*p1[1]-p1[0]*p0[1];
                }
                if(fabs(area2)>0.001&&(!cull||area2<0)){
                    const int32_t packed=(int32_t)(
                        (int)colors.as.list->data[fi*3]
                            .as.number*65536+
                        (int)colors.as.list->data[fi*3+1]
                            .as.number*256+
                        (int)colors.as.list->data[fi*3+2]
                            .as.number);
                    drawn++;
                    for(int fan=1;fan+1<npoly;fan++){
                        int overflow=0;
                        pixels+=n3g_raster_tri(
                            zbuf,cbuf,ranges,w,h,screen,
                            screen+fan*3,screen+(fan+1)*3,
                            packed,&overflow);
                        if(overflow)
                            return n3g_raster_error(
                                "invalid_geometry");
                    }
                }
            }
        }
    }
    N3GValue commands=n3g_list_cap(64);
    n3g_push(commands,n3g_raster_rect(ox,oy,w,h,bg));
    long long spans=0;
    for(int y=0;y<h;y++){
        int x=ranges[y*2];
        const int x_end=ranges[y*2+1];
        while(x<=x_end){
            const int32_t packed=cbuf[(size_t)y*(size_t)w+
                                      (size_t)x];
            if(packed<0){
                x++;
            }else{
                int run=1;
                while(x+run<w&&
                      cbuf[(size_t)y*(size_t)w+
                           (size_t)(x+run)]==packed)
                    run++;
                n3g_push(commands,n3g_raster_rect(
                    ox+x,oy+y,run,1,packed));
                spans++;
                if(spans>9998)
                    return n3g_raster_error(
                        "too_many_spans");
                x=x+run;
            }
        }
    }
    N3GValue out=n3g_list_cap(5);
    n3g_push(out,commands);
    n3g_push(out,n3g_num((double)drawn));
    n3g_push(out,n3g_num((double)spans));
    n3g_push(out,n3g_num((double)pixels));
    n3g_push(out,n3g_num((double)clipped_faces));
    return out;
}
/* GP22: synchronize the containing directory after POSIX rename.
 * A rename is not considered durably acknowledged until directory fsync succeeds.
 * If directory fsync fails, the replacement MAY already have happened. The
 * caller must retry only using the SAME persistent operation ID. */
#if !defined(_WIN32)
N3G_COLD int n3g_sync_parent_directory(const char* destination) {
    char parent[4096];
    const char* slash=strrchr(destination,'/');
    if(!slash) {
        parent[0]='.'; parent[1]='\0';
    } else if(slash==destination) {
        parent[0]='/'; parent[1]='\0';
    } else {
        size_t n=(size_t)(slash-destination);
        if(n>=sizeof(parent))return 0;
        memcpy(parent,destination,n); parent[n]='\0';
    }
    int flags=O_RDONLY;
#ifdef O_DIRECTORY
    flags|=O_DIRECTORY;
#endif
#ifdef O_CLOEXEC
    flags|=O_CLOEXEC;
#endif
    int fd=open(parent,flags);
    if(fd<0)return 0;
    int sync_ok=fsync(fd)==0;
    int close_ok=close(fd)==0;
    return sync_ok && close_ok;
}
#endif
/* GP13/GP22: same-directory, exclusively created temporary file followed by
 * replacement. A handled pre-rename failure preserves the old destination.
 * Post-rename directory-sync failure is an ambiguous commit: fail closed.
 * This is not a multi-process transaction, sandbox or physical power-loss proof. */
N3G_COLD N3GValue n3g_try_write_text_atomic(const char* destination,const char* data){
    size_t path_len=strlen(destination),data_len=strlen(data);
    if(path_len==0||path_len>4000u)
        return n3g_io_result(0,n3g_nil(),"invalid_path");
    char temporary[4096];
#if defined(_WIN32)
    unsigned long pid=(unsigned long)_getpid();
#elif defined(__wasi__)
    unsigned long pid=1; /* no pid in WASI; attempt counter disambiguates */
#else
    unsigned long pid=(unsigned long)getpid();
#endif
    int fd=-1;
    for(unsigned attempt=0;attempt<64u;++attempt){
        int n=snprintf(temporary,sizeof(temporary),"%s.nod3tmp.%lu.%u",
                       destination,pid,attempt);
        if(n<0||(size_t)n>=sizeof(temporary))
            return n3g_io_result(0,n3g_nil(),"invalid_path");
#if defined(_WIN32)
        wchar_t* wtemporary=n3g_utf8_to_wide(temporary);
        if(!wtemporary)return n3g_io_result(0,n3g_nil(),"invalid_path");
        errno_t opened=_wsopen_s(&fd,wtemporary,
            _O_WRONLY|_O_CREAT|_O_EXCL|_O_BINARY|_O_NOINHERIT,
            _SH_DENYNO,_S_IREAD|_S_IWRITE);
        free(wtemporary);
        if(opened==EEXIST)continue;
        if(opened!=0)return n3g_io_result(0,n3g_nil(),"temp_open_failed");
#else
        fd=open(temporary,O_WRONLY|O_CREAT|O_EXCL,0666);
        if(fd<0 && errno==EEXIST)continue;
        if(fd<0)return n3g_io_result(0,n3g_nil(),"temp_open_failed");
#endif
        break;
    }
    if(fd<0)return n3g_io_result(0,n3g_nil(),"temp_open_failed");
    size_t written=0;int good=1;
    while(written<data_len){
        size_t remaining=data_len-written;
        unsigned chunk=(unsigned)(remaining>1048576u?1048576u:remaining);
#if defined(_WIN32)
        int result=_write(fd,data+written,chunk);
#else
        ssize_t result=write(fd,data+written,chunk);
#endif
        if(result<=0){good=0;break;}
        written+=(size_t)result;
    }
#if defined(_WIN32)
    if(good && _commit(fd)!=0)good=0;
    if(_close(fd)!=0)good=0;
#else
    if(good && fsync(fd)!=0)good=0;
    if(close(fd)!=0)good=0;
#endif
    if(!good){n3g_remove(temporary);return n3g_io_result(0,n3g_nil(),"write_failed");}
#if defined(_WIN32)
    wchar_t* wtemporary=n3g_utf8_to_wide(temporary);
    wchar_t* wdestination=n3g_utf8_to_wide(destination);
    int replaced=wtemporary&&wdestination&&
        MoveFileExW(wtemporary,wdestination,
            MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
    free(wtemporary);free(wdestination);
#else
    int replaced=rename(temporary,destination)==0;
#endif
    if(!replaced){n3g_remove(temporary);return n3g_io_result(0,n3g_nil(),"replace_failed");}
#if !defined(_WIN32)
    /* The rename may be committed when fsync(directory) fails: no ACK. */
    if(!n3g_sync_parent_directory(destination))
        return n3g_io_result(0,n3g_nil(),"directory_sync_failed");
#endif
    return n3g_io_result(1,n3g_num((double)data_len),NULL);
}
/* GP18: Cooperative database lock held until process exit. A writer must
 * acquire the SAME stable lock-file pathname BEFORE reading shared state.
 * File replacement alone does not serialize read-modify-write transactions.
 * This is one lock per process, for local trusted directories only. */
#if defined(_WIN32)
static HANDLE n3g_db_lock_handle=INVALID_HANDLE_VALUE;
#else
static int n3g_db_lock_fd=-1;
#endif
N3G_COLD N3GValue n3g_try_claim_file_lock(const char* path,int wait_ms){
    if(!path || !*path || strlen(path)>4000u)
        return n3g_io_result(0,n3g_nil(),"invalid_path");
    if(wait_ms<0 || wait_ms>5000)
        return n3g_io_result(0,n3g_nil(),"invalid_timeout");
#if defined(_WIN32)
    if(n3g_db_lock_handle!=INVALID_HANDLE_VALUE)
        return n3g_io_result(0,n3g_nil(),"lock_already_held");
#else
    if(n3g_db_lock_fd>=0)
        return n3g_io_result(0,n3g_nil(),"lock_already_held");
#endif
#if defined(__wasi__)
    (void)path;(void)wait_ms;
    return n3g_io_result(0,n3g_nil(),"lock_unsupported");
#else
    const unsigned attempts=(unsigned)((wait_ms+9)/10)+1u;
    for(unsigned i=0;i<attempts;++i){
#if defined(_WIN32)
        wchar_t* wpath=n3g_utf8_to_wide(path);
        if(!wpath)return n3g_io_result(0,n3g_nil(),"invalid_path");
        HANDLE fd=CreateFileW(wpath,GENERIC_READ|GENERIC_WRITE,0,NULL,OPEN_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL,NULL);
        free(wpath);
        if(fd!=INVALID_HANDLE_VALUE){n3g_db_lock_handle=fd;
            return n3g_io_result(1,n3g_nil(),NULL);}
        DWORD code=GetLastError();
        if(code!=ERROR_SHARING_VIOLATION && code!=ERROR_LOCK_VIOLATION)
            return n3g_io_result(0,n3g_nil(),"lock_open_failed");
#else
        int fd=open(path,O_RDWR|O_CREAT,0666);
        if(fd<0)return n3g_io_result(0,n3g_nil(),"lock_open_failed");
        (void)fcntl(fd,F_SETFD,FD_CLOEXEC);
        if(flock(fd,LOCK_EX|LOCK_NB)==0){n3g_db_lock_fd=fd;
            return n3g_io_result(1,n3g_nil(),NULL);}
        int code=errno;
        close(fd);
        if(code!=EWOULDBLOCK && code!=EAGAIN)
            return n3g_io_result(0,n3g_nil(),"lock_open_failed");
#endif
        if(i+1u<attempts){
#if defined(_WIN32)
            Sleep(10);
#else
            (void)poll(NULL,0,10);
#endif
        }
    }
    return n3g_io_result(0,n3g_nil(),"lock_busy");
#endif
}
/* ---- M9 system builtins -------------------------------------------------
 * Capability roots: __cap_check returns the path unchanged, or nil when
 * the path is absolute, contains a ".." component, or lies outside every
 * declared root. Lexical only (symlinks not resolved), identical rule on
 * the native backend. Non-string values pass through so the builtin
 * itself reports the type error. */

#if !defined(_WIN32) && !defined(__wasi__)
/* realpath() of the longest existing prefix + the unresolved tail
 * appended lexically (no ".." reaches here: cap_check rejects it).
 * Returns 0 when nothing resolves or the result does not fit. */
static int n3g_resolve_prefix(const char* path,char* out,size_t cap){
    char work[4096];
    size_t len=strlen(path);
    if(len>=sizeof(work))return 0;
    memcpy(work,path,len+1);
    char tail[4096];tail[0]=0;
    for(;;){
        char resolved[4096];
        if(realpath(work,resolved)){
            size_t rlen=strlen(resolved),tlen=strlen(tail);
            if(rlen+tlen+1>cap)return 0;
            memcpy(out,resolved,rlen);
            memcpy(out+rlen,tail,tlen+1);
            return 1;
        }
        char* slash=strrchr(work,'/');
        if(!slash){
            if(!realpath(".",resolved))return 0;
            size_t rlen=strlen(resolved),wlen=strlen(work),
                   tlen=strlen(tail);
            if(rlen+1+wlen+tlen+1>cap)return 0;
            memcpy(out,resolved,rlen);
            out[rlen]='/';
            memcpy(out+rlen+1,work,wlen);
            memcpy(out+rlen+1+wlen,tail,tlen+1);
            return 1;
        }
        char joined[4096];
        if(snprintf(joined,sizeof(joined),"/%s%s",slash+1,tail)
               >=(int)sizeof(joined))return 0;
        memcpy(tail,joined,strlen(joined)+1);
        if(slash==work)work[1]=0;
        else *slash=0;
    }
}
#endif
N3G_COLD N3GValue n3g_cap_check(N3GValue path,const char*const* roots,int nroots){
    if(path.kind!=N3G_STRING)return path;
    const char* s=n3g_str_flat_c(path.as.str);
    size_t len=n3g_str_len_c(path.as.str);
    if(!len)return n3g_nil();
    if(s[0]=='/'||s[0]=='\\')return n3g_nil();
    if(len>=2&&s[1]==':'&&((s[0]>='a'&&s[0]<='z')||(s[0]>='A'&&s[0]<='Z')))
        return n3g_nil();
    for(size_t i=0;i<len;){
        size_t j=i;
        while(j<len&&s[j]!='/'&&s[j]!='\\')j++;
        if(j-i==2&&s[i]=='.'&&s[i+1]=='.')return n3g_nil();
        i=j+1;
    }
    for(int r=0;r<nroots;++r){
        const char* root=roots[r];
        size_t rl=strlen(root);
        int lexical=(rl==1&&root[0]=='.')||
            (len==rl&&!memcmp(s,root,rl))||
            (len>rl&&!memcmp(s,root,rl)&&(s[rl]=='/'||s[rl]=='\\'));
        if(!lexical)continue;
        if(!n3g_agent_on)return path;
#if defined(_WIN32) || defined(__wasi__)
        return path; /* lexical only here; declared in docs/agent.md */
#else
        /* Agent mode: a symlink inside the root must not lead out
         * of it. Resolve the longest existing prefix of both the
         * root and the path (the tail may not exist yet, e.g. a
         * file about to be written) and compare real locations. */
        {
            char root_real[4096],path_real[4096];
            if(!n3g_resolve_prefix(root,root_real,sizeof(root_real)))
                continue;
            if(!n3g_resolve_prefix(s,path_real,sizeof(path_real)))
                continue;
            size_t rrl=strlen(root_real);
            if(!strcmp(path_real,root_real))return path;
            if(!strncmp(path_real,root_real,rrl)&&
               path_real[rrl]=='/')return path;
            if(rrl==1&&root_real[0]=='/')return path;
        }
#endif
    }
    return n3g_nil();
}
/* Kind-2 cap check (https ca_file): "" means the system trust
 * store and is always allowed; a non-empty path must lie under
 * the file_read roots (zero roots = always denied). */
N3G_COLD N3GValue n3g_cap_check_empty_ok(N3GValue path,
                                         const char*const* roots,
                                         int nroots){
    if(path.kind==N3G_STRING&&!n3g_str_len_c(path.as.str))return path;
    return n3g_cap_check(path,roots,nroots);
}
#if defined(_WIN32)
N3G_COLD char* n3g_wide_to_utf8(const wchar_t* wide){
    int needed=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,wide,-1,
                                   NULL,0,NULL,NULL);
    if(needed<=0)return NULL;
    char* out=(char*)malloc((size_t)needed);
    if(!out)return NULL;
    if(WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,wide,-1,out,needed,
                           NULL,NULL)<=0){free(out);return NULL;}
    return out;
}
#endif
/* Shared stat: returns 0 ok, 1 not_found, 2 other failure. */
N3G_COLD int n3g_stat_path(const char* path,double* size,int* is_dir,
                                double* mtime){
#if defined(_WIN32)
    wchar_t* wpath=n3g_utf8_to_wide(path);
    if(!wpath)return 2;
    WIN32_FILE_ATTRIBUTE_DATA data;
    BOOL ok=GetFileAttributesExW(wpath,GetFileExInfoStandard,&data);
    DWORD err=ok?0:GetLastError();
    free(wpath);
    if(!ok)return (err==ERROR_FILE_NOT_FOUND||err==ERROR_PATH_NOT_FOUND)?1:2;
    *is_dir=(data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)!=0;
    uint64_t bytes=((uint64_t)data.nFileSizeHigh<<32)|data.nFileSizeLow;
    *size=(double)bytes;
    uint64_t ft=((uint64_t)data.ftLastWriteTime.dwHighDateTime<<32)|
                data.ftLastWriteTime.dwLowDateTime;
    *mtime=(double)((int64_t)(ft/10000000ULL)-11644473600LL);
    return 0;
#else
    struct stat st;
    if(stat(path,&st)!=0)return errno==ENOENT||errno==ENOTDIR?1:2;
    *is_dir=S_ISDIR(st.st_mode)?1:0;
    *size=(double)st.st_size;
    *mtime=(double)st.st_mtime;
    return 0;
#endif
}
N3G_COLD N3GValue n3g_try_stat(const char* path){
    if(!*path)return n3g_io_result(0,n3g_nil(),"invalid_path");
    double size=0,mtime=0;int is_dir=0;
    int rc=n3g_stat_path(path,&size,&is_dir,&mtime);
    if(rc==1)return n3g_io_result(0,n3g_nil(),"not_found");
    if(rc!=0)return n3g_io_result(0,n3g_nil(),"stat_failed");
    N3GValue info=n3g_map();
    n3g_set(info,n3g_str("size"),n3g_num(size));
    n3g_set(info,n3g_str("is_dir"),n3g_bool(is_dir));
    n3g_set(info,n3g_str("mtime"),n3g_num(mtime));
    return n3g_io_result(1,info,NULL);
}
#define N3G_LIST_DIR_MAX 10000
N3G_COLD N3GValue n3g_try_list_dir(const char* path){
    if(!*path)return n3g_io_result(0,n3g_nil(),"invalid_path");
    double size=0,mtime=0;int is_dir=0;
    int rc=n3g_stat_path(path,&size,&is_dir,&mtime);
    if(rc==1)return n3g_io_result(0,n3g_nil(),"not_found");
    if(rc!=0)return n3g_io_result(0,n3g_nil(),"open_failed");
    if(!is_dir)return n3g_io_result(0,n3g_nil(),"not_a_directory");
    N3GValue names=n3g_list();
#if defined(_WIN32)
    size_t plen=strlen(path);
    int slash=plen&&path[plen-1]!='/'&&path[plen-1]!='\\';
    char* pattern=(char*)malloc(plen+3);
    if(!pattern)n3g_error("out of memory");
    memcpy(pattern,path,plen);
    if(slash)pattern[plen++]='/';
    pattern[plen++]='*';pattern[plen]=0;
    wchar_t* wpattern=n3g_utf8_to_wide(pattern);
    free(pattern);
    if(!wpattern)return n3g_io_result(0,n3g_nil(),"open_failed");
    WIN32_FIND_DATAW found;
    HANDLE handle=FindFirstFileW(wpattern,&found);
    free(wpattern);
    if(handle==INVALID_HANDLE_VALUE){
        DWORD err=GetLastError();
        if(err==ERROR_FILE_NOT_FOUND)return n3g_io_result(1,names,NULL);
        return n3g_io_result(0,n3g_nil(),"open_failed");
    }
    for(;;){
        if(wcscmp(found.cFileName,L".")&&wcscmp(found.cFileName,L"..")){
            if(names.as.list->len>=N3G_LIST_DIR_MAX){
                FindClose(handle);
                return n3g_io_result(0,n3g_nil(),"too_large");
            }
            char* utf8=n3g_wide_to_utf8(found.cFileName);
            if(!utf8){FindClose(handle);
                return n3g_io_result(0,n3g_nil(),"open_failed");}
            n3g_push(names,n3g_str(n3g_copy(utf8)));
            free(utf8);
        }
        if(!FindNextFileW(handle,&found)){
            DWORD err=GetLastError();
            FindClose(handle);
            if(err!=ERROR_NO_MORE_FILES)
                return n3g_io_result(0,n3g_nil(),"open_failed");
            break;
        }
    }
    return n3g_io_result(1,names,NULL);
#else
    DIR* dir=opendir(path);
    if(!dir)return n3g_io_result(0,n3g_nil(),
        errno==ENOENT?"not_found":errno==ENOTDIR?"not_a_directory":"open_failed");
    struct dirent* entry;
    while((entry=readdir(dir))!=NULL){
        if(!strcmp(entry->d_name,".")||!strcmp(entry->d_name,".."))continue;
        if(names.as.list->len>=N3G_LIST_DIR_MAX){
            closedir(dir);
            return n3g_io_result(0,n3g_nil(),"too_large");
        }
        n3g_push(names,n3g_str(n3g_copy(entry->d_name)));
    }
    closedir(dir);
    return n3g_io_result(1,names,NULL);
#endif
}
N3G_COLD N3GValue n3g_try_mkdir(const char* path){
    if(!*path)return n3g_io_result(0,n3g_nil(),"invalid_path");
#if defined(_WIN32)
    wchar_t* wpath=n3g_utf8_to_wide(path);
    if(!wpath)return n3g_io_result(0,n3g_nil(),"invalid_path");
    BOOL ok=CreateDirectoryW(wpath,NULL);
    DWORD err=ok?0:GetLastError();
    free(wpath);
    if(ok)return n3g_io_result(1,n3g_nil(),NULL);
    if(err==ERROR_ALREADY_EXISTS)return n3g_io_result(0,n3g_nil(),"exists");
    if(err==ERROR_PATH_NOT_FOUND)return n3g_io_result(0,n3g_nil(),"not_found");
    return n3g_io_result(0,n3g_nil(),"mkdir_failed");
#else
    if(mkdir(path,0777)==0)return n3g_io_result(1,n3g_nil(),NULL);
    if(errno==EEXIST)return n3g_io_result(0,n3g_nil(),"exists");
    if(errno==ENOENT)return n3g_io_result(0,n3g_nil(),"not_found");
    return n3g_io_result(0,n3g_nil(),"mkdir_failed");
#endif
}
N3G_COLD N3GValue n3g_try_remove_dir(const char* path){
    if(!*path)return n3g_io_result(0,n3g_nil(),"invalid_path");
    double size=0,mtime=0;int is_dir=0;
    int rc=n3g_stat_path(path,&size,&is_dir,&mtime);
    if(rc==1)return n3g_io_result(0,n3g_nil(),"not_found");
    if(rc!=0)return n3g_io_result(0,n3g_nil(),"remove_failed");
    if(!is_dir)return n3g_io_result(0,n3g_nil(),"not_a_directory");
#if defined(_WIN32)
    wchar_t* wpath=n3g_utf8_to_wide(path);
    if(!wpath)return n3g_io_result(0,n3g_nil(),"invalid_path");
    BOOL ok=RemoveDirectoryW(wpath);
    DWORD err=ok?0:GetLastError();
    free(wpath);
    if(ok)return n3g_io_result(1,n3g_nil(),NULL);
    if(err==ERROR_DIR_NOT_EMPTY)return n3g_io_result(0,n3g_nil(),"not_empty");
    return n3g_io_result(0,n3g_nil(),"remove_failed");
#else
    if(rmdir(path)==0)return n3g_io_result(1,n3g_nil(),NULL);
    if(errno==ENOTEMPTY||errno==EEXIST)
        return n3g_io_result(0,n3g_nil(),"not_empty");
    return n3g_io_result(0,n3g_nil(),"remove_failed");
#endif
}
N3G_COLD N3GValue n3g_try_remove_file(const char* path){
    if(!*path)return n3g_io_result(0,n3g_nil(),"invalid_path");
    double size=0,mtime=0;int is_dir=0;
    int rc=n3g_stat_path(path,&size,&is_dir,&mtime);
    if(rc==1)return n3g_io_result(0,n3g_nil(),"not_found");
    if(rc!=0)return n3g_io_result(0,n3g_nil(),"remove_failed");
    if(is_dir)return n3g_io_result(0,n3g_nil(),"is_directory");
    if(n3g_remove(path)==0)return n3g_io_result(1,n3g_nil(),NULL);
    return n3g_io_result(0,n3g_nil(),"remove_failed");
}
N3G_COLD N3GValue n3g_try_rename(const char* from,const char* to){
    if(!*from||!*to)return n3g_io_result(0,n3g_nil(),"invalid_path");
    double size=0,mtime=0;int is_dir=0;
    if(n3g_stat_path(from,&size,&is_dir,&mtime)!=0)
        return n3g_io_result(0,n3g_nil(),"not_found");
    if(n3g_stat_path(to,&size,&is_dir,&mtime)==0)
        return n3g_io_result(0,n3g_nil(),"exists");
#if defined(_WIN32)
    wchar_t* wfrom=n3g_utf8_to_wide(from);
    wchar_t* wto=n3g_utf8_to_wide(to);
    int ok=wfrom&&wto&&MoveFileExW(wfrom,wto,MOVEFILE_WRITE_THROUGH)!=0;
    free(wfrom);free(wto);
    if(!ok)return n3g_io_result(0,n3g_nil(),"rename_failed");
#else
    if(rename(from,to)!=0)return n3g_io_result(0,n3g_nil(),"rename_failed");
#endif
    return n3g_io_result(1,n3g_nil(),NULL);
}
N3G_COLD N3GValue n3g_try_set_env(const char* name,const char* value){
    /* Portable env name: [A-Za-z_][A-Za-z0-9_]*. Anything else
       ("1BAD-NAME", "A B", "A=B") is invalid_env on every platform,
       not a silent setenv success the child cannot reference. */
    int name_ok=*name&&((*name>='A'&&*name<='Z')||
                        (*name>='a'&&*name<='z')||*name=='_');
    for(const char* q=name+1;name_ok&&*q;++q)
        if(!((*q>='A'&&*q<='Z')||(*q>='a'&&*q<='z')||
             (*q>='0'&&*q<='9')||*q=='_'))name_ok=0;
    if(!name_ok)
        return n3g_io_result(0,n3g_nil(),"invalid_env");
#if defined(_WIN32)
    wchar_t* wname=n3g_utf8_to_wide(name);
    wchar_t* wvalue=*value?n3g_utf8_to_wide(value):NULL;
    int ok=wname&&(!*value||wvalue)&&
           _wputenv_s(wname,*value?wvalue:L"")==0;
    free(wname);free(wvalue);
    if(!ok)return n3g_io_result(0,n3g_nil(),"set_env_failed");
#else
    int ok=*value?setenv(name,value,1)==0:unsetenv(name)==0;
    if(!ok)return n3g_io_result(0,n3g_nil(),"set_env_failed");
#endif
    return n3g_io_result(1,n3g_nil(),NULL);
}
N3G_COLD N3GValue n3g_try_cwd(void){
#if defined(_WIN32)
    wchar_t buffer[4096];
    DWORD n=GetCurrentDirectoryW(4096,buffer);
    if(!n||n>=4096)return n3g_io_result(0,n3g_nil(),"cwd_failed");
    char* utf8=n3g_wide_to_utf8(buffer);
    if(!utf8)return n3g_io_result(0,n3g_nil(),"cwd_failed");
    N3GValue result=n3g_io_result(1,n3g_str(n3g_copy(utf8)),NULL);
    free(utf8);
    return result;
#else
    char buffer[4096];
    if(!getcwd(buffer,sizeof(buffer)))
        return n3g_io_result(0,n3g_nil(),"cwd_failed");
    return n3g_io_result(1,n3g_str(n3g_copy(buffer)),NULL);
#endif
}
N3G_COLD double n3g_now_epoch(void){
    if(n3g_agent_on&&n3g_agent_seed_set)
        return 1700000000.0+(double)(n3g_agent_seed%1000000);
#if defined(_WIN32)
    FILETIME ft;GetSystemTimeAsFileTime(&ft);
    uint64_t ticks=((uint64_t)ft.dwHighDateTime<<32)|ft.dwLowDateTime;
    return (double)ticks/10000000.0-11644473600.0;
#else
    struct timespec ts;
    if(clock_gettime(CLOCK_REALTIME,&ts)!=0)n3g_error("clock failed");
    return (double)ts.tv_sec+(double)ts.tv_nsec/1000000000.0;
#endif
}
N3G_COLD double n3g_monotonic(void){
    if(n3g_agent_on&&n3g_agent_seed_set)
        return (double)n3g_agent_ops/1000000.0;
#if defined(_WIN32)
    LARGE_INTEGER counter,frequency;
    if(!QueryPerformanceCounter(&counter)||
       !QueryPerformanceFrequency(&frequency)||!frequency.QuadPart)
        n3g_error("clock failed");
    return (double)counter.QuadPart/(double)frequency.QuadPart;
#else
    struct timespec ts;
    if(clock_gettime(CLOCK_MONOTONIC,&ts)!=0)n3g_error("clock failed");
    return (double)ts.tv_sec+(double)ts.tv_nsec/1000000000.0;
#endif
}
N3G_COLD void n3g_sleep_ms(double ms){
    if(floor(ms)!=ms||ms<0||ms>3600000)
        n3g_error("sleep_ms expects an integer in 0..3600000");
    if(n3g_agent_on&&n3g_agent_now()+ms/1000.0>n3g_agent_deadline)
        n3g_agent_budget_error("time_ms");
#if defined(_WIN32)
    Sleep((DWORD)ms);
#else
    struct timespec req;
    req.tv_sec=(time_t)(ms/1000);
    req.tv_nsec=(long)((int64_t)ms%1000)*1000000L;
    while(nanosleep(&req,&req)!=0){
        if(errno!=EINTR)n3g_error("sleep failed");
    }
#endif
}
/* try_run(argv, timeout_ms): no shell, argv array, stdout captured
 * (max 32 KiB, same cap both backends), stdin from the null device,
 * stderr inherited, environment inherited, PATH lookup for argv[0].
 * Result value: {"exit": int, "stdout": str}. A process killed by a
 * signal reports 128+signal (POSIX). Timeout and output overflow kill
 * the child and return an error result, never a hang. Arguments must
 * not contain '"' (uniform rule; Windows command-line quoting would
 * otherwise diverge from POSIX argv). */
#define N3G_RUN_MAX_ARGS 64
#define N3G_RUN_MAX_TOTAL 8192
#define N3G_RUN_MAX_OUTPUT 32768
N3G_COLD N3GValue n3g_run_result(double code,const char* output,size_t len){
    if(memchr(output,0,len))
        return n3g_io_result(0,n3g_nil(),"binary_unsupported");
    char* text=n3g_copy_len(output,len);
    N3GValue info=n3g_map();
    n3g_set(info,n3g_str("exit"),n3g_num(code));
    n3g_set(info,n3g_str("stdout"),n3g_str_wrap(text));
    return n3g_io_result(1,info,NULL);
}
N3G_COLD int n3g_run_validate(N3GValue argv,double timeout_ms){
    if(floor(timeout_ms)!=timeout_ms||timeout_ms<1||timeout_ms>600000)
        return 2; /* invalid_timeout */
    if(argv.kind!=N3G_LIST||!argv.as.list->len||
       argv.as.list->len>N3G_RUN_MAX_ARGS)return 1;
    size_t total=0;
    for(size_t i=0;i<argv.as.list->len;++i){
        N3GValue item=argv.as.list->data[i];
        if(item.kind!=N3G_STRING)return 1;
        const char* s=n3g_str_flat_c(item.as.str);
        if(!i&&!*s)return 1;
        size_t len=strlen(s);
#if defined(_WIN32)
        /* The Windows command line is one quoted string: a raw
           quote or a trailing backslash before the closing quote
           cannot be represented safely, so it is invalid_argv.
           POSIX execvp passes argv exactly, quotes included
           (python3 -c 'print("x")' must work there). */
        if(strchr(s,'"'))return 1;
        int needs_quote=!len;
        for(size_t j=0;j<len;++j)
            if(s[j]==' '||s[j]=='\t')needs_quote=1;
        if(needs_quote&&len&&s[len-1]=='\\')return 1;
#endif
        total+=len+3;
        if(total>N3G_RUN_MAX_TOTAL)return 1;
    }
    return 0;
}
#if defined(__wasi__)
N3G_COLD N3GValue n3g_try_run(N3GValue argv,double timeout_ms){
    int valid=n3g_run_validate(argv,timeout_ms);
    if(valid==2)return n3g_io_result(0,n3g_nil(),"invalid_timeout");
    if(valid)return n3g_io_result(0,n3g_nil(),"invalid_argv");
    return n3g_io_result(0,n3g_nil(),"process_unsupported");
}
#elif !defined(_WIN32)
N3G_COLD N3GValue n3g_try_run(N3GValue argv,double timeout_ms){
    int valid=n3g_run_validate(argv,timeout_ms);
    if(valid==2)return n3g_io_result(0,n3g_nil(),"invalid_timeout");
    if(valid)return n3g_io_result(0,n3g_nil(),"invalid_argv");
    size_t argc=argv.as.list->len;
    char** args=(char**)malloc((argc+1)*sizeof(char*));
    if(!args)n3g_error("out of memory");
    for(size_t i=0;i<argc;++i)args[i]=(char*)n3g_str_flat_c(argv.as.list->data[i].as.str);
    args[argc]=NULL;
    int outpipe[2],errpipe[2];
    if(pipe(outpipe)!=0||pipe(errpipe)!=0){
        free(args);
        return n3g_io_result(0,n3g_nil(),"spawn_failed");
    }
    (void)fcntl(errpipe[1],F_SETFD,FD_CLOEXEC);
    pid_t pid=fork();
    if(pid<0){
        close(outpipe[0]);close(outpipe[1]);
        close(errpipe[0]);close(errpipe[1]);free(args);
        return n3g_io_result(0,n3g_nil(),"spawn_failed");
    }
    if(pid==0){
        int devnull=open("/dev/null",O_RDONLY);
        if(devnull>=0){dup2(devnull,0);if(devnull>2)close(devnull);}
        dup2(outpipe[1],1);
        close(outpipe[0]);close(outpipe[1]);close(errpipe[0]);
        execvp(args[0],args);
        int saved=errno;
        (void)!write(errpipe[1],&saved,sizeof(saved));
        _exit(127);
    }
    free(args);
    close(outpipe[1]);close(errpipe[1]);
    int spawn_errno=0;
    ssize_t got_err=read(errpipe[0],&spawn_errno,sizeof(spawn_errno));
    close(errpipe[0]);
    if(got_err==(ssize_t)sizeof(spawn_errno)){
        close(outpipe[0]);
        int status;while(waitpid(pid,&status,0)<0&&errno==EINTR){}
        return n3g_io_result(0,n3g_nil(),"spawn_failed");
    }
    char* output=(char*)malloc(N3G_RUN_MAX_OUTPUT+1);
    if(!output)n3g_error("out of memory");
    size_t used=0;
    double deadline=n3g_monotonic()+timeout_ms/1000.0;
    const char* failure=NULL;
    for(;;){
        double remain=deadline-n3g_monotonic();
        if(remain<=0){failure="timeout";break;}
        struct pollfd pfd;
        pfd.fd=outpipe[0];pfd.events=POLLIN;pfd.revents=0;
        int ready=poll(&pfd,1,(int)(remain*1000.0)+1);
        if(ready<0){
            if(errno==EINTR)continue;
            failure="spawn_failed";break;
        }
        if(ready==0){failure="timeout";break;}
        if(pfd.revents&(POLLIN|POLLHUP)){
            if(used>N3G_RUN_MAX_OUTPUT){failure="output_too_large";break;}
            ssize_t n=read(outpipe[0],output+used,
                           N3G_RUN_MAX_OUTPUT+1-used);
            if(n<0){if(errno==EINTR)continue;failure="spawn_failed";break;}
            if(n==0)break; /* EOF: child closed stdout */
            used+=(size_t)n;
            if(used>N3G_RUN_MAX_OUTPUT){failure="output_too_large";break;}
        }else if(pfd.revents&(POLLERR|POLLNVAL)){
            failure="spawn_failed";break;
        }
    }
    close(outpipe[0]);
    if(failure){
        kill(pid,SIGKILL);
        int status;while(waitpid(pid,&status,0)<0&&errno==EINTR){}
        free(output);
        return n3g_io_result(0,n3g_nil(),failure);
    }
    int status=0;
    /* stdout EOF can precede exit; enforce the same deadline. */
    for(;;){
        pid_t done=waitpid(pid,&status,WNOHANG);
        if(done==pid)break;
        if(done<0&&errno!=EINTR){free(output);
            return n3g_io_result(0,n3g_nil(),"spawn_failed");}
        if(n3g_monotonic()>=deadline){
            kill(pid,SIGKILL);
            while(waitpid(pid,&status,0)<0&&errno==EINTR){}
            free(output);
            return n3g_io_result(0,n3g_nil(),"timeout");
        }
        struct timespec pause_ts={0,1000000L};
        nanosleep(&pause_ts,NULL);
    }
    double code;
    if(WIFEXITED(status))code=(double)WEXITSTATUS(status);
    else if(WIFSIGNALED(status))code=128.0+(double)WTERMSIG(status);
    else code=1;
    N3GValue result=n3g_run_result(code,output,used);
    free(output);
    return result;
}
#else
N3G_COLD N3GValue n3g_try_run(N3GValue argv,double timeout_ms){
    int valid=n3g_run_validate(argv,timeout_ms);
    if(valid==2)return n3g_io_result(0,n3g_nil(),"invalid_timeout");
    if(valid)return n3g_io_result(0,n3g_nil(),"invalid_argv");
    /* Build the command line with the uniform quoting rule. */
    char command[N3G_RUN_MAX_TOTAL+64];
    size_t used=0;
    for(size_t i=0;i<argv.as.list->len;++i){
        const char* s=n3g_str_flat_c(argv.as.list->data[i].as.str);
        size_t len=strlen(s);
        int quote=!len||strchr(s,' ')||strchr(s,'\t');
        if(i)command[used++]=' ';
        if(quote)command[used++]='"';
        memcpy(command+used,s,len);used+=len;
        if(quote)command[used++]='"';
    }
    command[used]=0;
    wchar_t* wcommand=n3g_utf8_to_wide(command);
    if(!wcommand)return n3g_io_result(0,n3g_nil(),"invalid_argv");
    SECURITY_ATTRIBUTES security;
    security.nLength=sizeof(security);
    security.lpSecurityDescriptor=NULL;
    security.bInheritHandle=TRUE;
    HANDLE read_end=NULL,write_end=NULL;
    if(!CreatePipe(&read_end,&write_end,&security,0)){
        free(wcommand);
        return n3g_io_result(0,n3g_nil(),"spawn_failed");
    }
    SetHandleInformation(read_end,HANDLE_FLAG_INHERIT,0);
    HANDLE devnull=CreateFileW(L"NUL",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,
                               &security,OPEN_EXISTING,0,NULL);
    STARTUPINFOW startup;
    memset(&startup,0,sizeof(startup));
    startup.cb=sizeof(startup);
    startup.dwFlags=STARTF_USESTDHANDLES;
    startup.hStdInput=devnull;
    startup.hStdOutput=write_end;
    startup.hStdError=GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION process;
    memset(&process,0,sizeof(process));
    BOOL spawned=CreateProcessW(NULL,wcommand,NULL,NULL,TRUE,
                                CREATE_NO_WINDOW,NULL,NULL,&startup,&process);
    free(wcommand);
    CloseHandle(write_end);
    if(devnull&&devnull!=INVALID_HANDLE_VALUE)CloseHandle(devnull);
    if(!spawned){
        CloseHandle(read_end);
        return n3g_io_result(0,n3g_nil(),"spawn_failed");
    }
    CloseHandle(process.hThread);
    char* output=(char*)malloc(N3G_RUN_MAX_OUTPUT+1);
    if(!output)n3g_error("out of memory");
    size_t captured=0;
    const char* failure=NULL;
    double deadline=n3g_monotonic()+timeout_ms/1000.0;
    for(;;){
        DWORD available=0;
        if(PeekNamedPipe(read_end,NULL,0,NULL,&available,NULL)&&available){
            DWORD want=(DWORD)(N3G_RUN_MAX_OUTPUT+1-captured);
            if(want>available)want=available;
            DWORD got=0;
            if(!ReadFile(read_end,output+captured,want,&got,NULL)||!got){
                failure="spawn_failed";break;
            }
            captured+=got;
            if(captured>N3G_RUN_MAX_OUTPUT){failure="output_too_large";break;}
            continue;
        }
        DWORD wait=WaitForSingleObject(process.hProcess,5);
        if(wait==WAIT_OBJECT_0){
            /* Drain whatever the child wrote before exiting. */
            for(;;){
                DWORD avail=0;
                if(!PeekNamedPipe(read_end,NULL,0,NULL,&avail,NULL)||!avail)
                    break;
                DWORD want=(DWORD)(N3G_RUN_MAX_OUTPUT+1-captured);
                if(want>avail)want=avail;
                DWORD got=0;
                if(!ReadFile(read_end,output+captured,want,&got,NULL)||!got)
                    break;
                captured+=got;
                if(captured>N3G_RUN_MAX_OUTPUT){
                    failure="output_too_large";break;
                }
            }
            break;
        }
        if(n3g_monotonic()>=deadline){failure="timeout";break;}
    }
    CloseHandle(read_end);
    if(failure){
        TerminateProcess(process.hProcess,1);
        WaitForSingleObject(process.hProcess,5000);
        CloseHandle(process.hProcess);
        free(output);
        return n3g_io_result(0,n3g_nil(),failure);
    }
    DWORD code=1;
    GetExitCodeProcess(process.hProcess,&code);
    CloseHandle(process.hProcess);
    N3GValue result=n3g_run_result((double)code,output,captured);
    free(output);
    return result;
}
#endif

/* ---- M13 binary file I/O ------------------------------------------------
 * try_read_bytes / try_write_bytes move arbitrary bytes (including NUL)
 * as a list of num in 0..255: the only byte-exact representation the
 * language has (str cannot hold NUL). The size cap is therefore the
 * list entry cap, 1,000,000 bytes, identical on both backends; a
 * larger file is "too_large" even though try_read_text allows 4 MiB.
 * try_write_bytes validates every element before opening the file, so
 * an invalid byte never truncates an existing file. Wrong argument
 * types (non-str path, non-list bytes) are runtime errors, like the
 * other try_* builtins; invalid elements are the defined error
 * "invalid_byte". Empty path is "invalid_path". Capabilities:
 * file_read / file_write, with root checks via the nil-path protocol. */
#define N3G_BYTES_MAX 1000000u
N3G_COLD N3GValue n3g_try_read_bytes(const char* path){
    if(!*path)return n3g_io_result(0,n3g_nil(),"invalid_path");
    FILE* f=n3g_fopen(path,"rb");
    if(!f)return n3g_io_result(0,n3g_nil(),
                               errno==ENOENT?"not_found":"open_failed");
    if(fseek(f,0,SEEK_END)!=0){fclose(f);
        return n3g_io_result(0,n3g_nil(),"seek_failed");}
    long len=ftell(f);
    if(len<0){fclose(f);return n3g_io_result(0,n3g_nil(),"seek_failed");}
    if((unsigned long)len>N3G_BYTES_MAX){fclose(f);
        return n3g_io_result(0,n3g_nil(),"too_large");}
    /* List storage is 16 bytes per element; reserve result-map space.
     * Locked snapshot: workers charge the total under the allocator
     * lock, an unlocked read races them (see the snapshot helper). */
    const size_t total=n3g_total_allocation_snapshot();
    const size_t available=total<=N3G_MAX_ALLOC?
        N3G_MAX_ALLOC-total:0u;
    const size_t need=(size_t)len*sizeof(N3GValue)+2048u;
    if(need>available){fclose(f);
        return n3g_io_result(0,n3g_nil(),"memory_budget");}
    if(fseek(f,0,SEEK_SET)!=0){fclose(f);
        return n3g_io_result(0,n3g_nil(),"seek_failed");}
    unsigned char* buffer=(unsigned char*)malloc(len?(size_t)len:1u);
    if(!buffer){fclose(f);n3g_error("out of memory");}
    size_t got=fread(buffer,1,(size_t)len,f);
    int read_error=ferror(f);
    int closed=fclose(f);
    if(got!=(size_t)len||read_error||closed){free(buffer);
        return n3g_io_result(0,n3g_nil(),"read_failed");}
    N3GValue result=n3g_list_cap(len>0?(size_t)len:0);
    if(len){
        for(long i=0;i<len;++i)
            result.as.list->data[i]=n3g_num((double)buffer[i]);
        result.as.list->len=(size_t)len;
    }
    free(buffer);
    return n3g_io_result(1,result,NULL);
}
N3G_COLD N3GValue n3g_try_write_bytes(const char* path,
                                           N3GValue bytes){
    if(bytes.kind!=N3G_LIST)n3g_error("try_write_bytes requires list");
    if(!*path)return n3g_io_result(0,n3g_nil(),"invalid_path");
    N3GList* list=bytes.as.list;
    if(list->len>N3G_BYTES_MAX)
        return n3g_io_result(0,n3g_nil(),"too_large");
    for(size_t i=0;i<list->len;++i){
        N3GValue v=list->data[i];
        if(v.kind!=N3G_NUMBER||floor(v.as.number)!=v.as.number||
           v.as.number<0||v.as.number>255)
            return n3g_io_result(0,n3g_nil(),"invalid_byte");
    }
    FILE* f=n3g_fopen(path,"wb");
    if(!f)return n3g_io_result(0,n3g_nil(),"open_failed");
    unsigned char chunk[8192];
    size_t done=0;
    int failed=0;
    while(done<list->len&&!failed){
        size_t n=list->len-done;
        if(n>sizeof(chunk))n=sizeof(chunk);
        for(size_t i=0;i<n;++i)
            chunk[i]=(unsigned char)list->data[done+i].as.number;
        if(fwrite(chunk,1,n,f)!=n)failed=1;
        done+=n;
    }
    if(fclose(f)!=0)failed=1;
    if(failed)return n3g_io_result(0,n3g_nil(),"write_failed");
    return n3g_io_result(1,n3g_num((double)list->len),NULL);
}
/* ---- M10 network builtins ----------------------------------------------
 * TCP client only (no listen/accept, no TLS: std/http.n3 declares
 * https unsupported). Handles are opaque integers from a fixed table
 * of 64 slots; the handle encodes slot + generation, so use after
 * close (or a forged/stale handle) is the defined error
 * "invalid_handle", never a dangling socket. Sockets left open at
 * exit are closed by the OS (declared leak). Every operation takes a
 * mandatory timeout_ms in 1..600000; DNS resolution itself is bounded
 * by the OS resolver, not by timeout_ms (declared, both backends).
 * Send/recv payloads are byte strings capped at 32768 bytes per call
 * (the native text cap); a NUL byte received is "binary_unsupported".
 * Host validation is identical on both backends: 1..253 bytes of
 * [A-Za-z0-9._-], first/last byte alphanumeric, no "..". IPv6 literals
 * are therefore "invalid_host" (declared); names resolving to IPv6
 * work through getaddrinfo. Requires the network capability when the
 * program declares capabilities. */
#define N3G_TCP_MAX_CONN 64
#define N3G_TCP_MAX_BYTES 32768
#if defined(_WIN32)
typedef SOCKET n3g_socket_t;
#define N3G_INVALID_SOCKET INVALID_SOCKET
#else
typedef int n3g_socket_t;
#define N3G_INVALID_SOCKET (-1)
#endif
static struct { n3g_socket_t sock; double gen; int used; int kind;
                double timeout_ms; }
    n3g_tcp_table[N3G_TCP_MAX_CONN];
static int n3g_tcp_started = 0;
N3G_COLD int n3g_tcp_ensure_started(void){
    if(n3g_tcp_started)return 1;
#if defined(_WIN32)
    WSADATA data;
    if(WSAStartup(MAKEWORD(2,2),&data)!=0)return 0;
#endif
    n3g_tcp_started=1;
    return 1;
}
N3G_COLD void n3g_tcp_close_raw(n3g_socket_t sock){
#if defined(_WIN32)
    closesocket(sock);
#elif defined(__wasi__)
    (void)sock; /* no sockets in WASI preview 1 */
#else
    close(sock);
#endif
}
N3G_COLD int n3g_tcp_last_error(void){
#if defined(_WIN32)
    return WSAGetLastError();
#else
    return errno;
#endif
}
N3G_COLD int n3g_tcp_is_timeout_err(int err){
#if defined(__wasi__)
    (void)err;return 0;
#elif defined(_WIN32)
    return err==WSAETIMEDOUT||err==WSAEWOULDBLOCK;
#else
    return err==EAGAIN||err==EWOULDBLOCK||err==ETIMEDOUT;
#endif
}
N3G_COLD int n3g_tcp_is_closed_err(int err){
#if defined(__wasi__)
    (void)err;return 0;
#elif defined(_WIN32)
    return err==WSAECONNRESET||err==WSAECONNABORTED||err==WSAENOTCONN||
           err==WSAESHUTDOWN;
#else
    return err==EPIPE||err==ECONNRESET||err==ECONNABORTED||
           err==ENOTCONN
#ifdef ESHUTDOWN
           ||err==ESHUTDOWN
#endif
           ;
#endif
}
N3G_COLD int n3g_tcp_int_param(N3GValue v,double lo,double hi,
                                    double* out){
    if(v.kind!=N3G_NUMBER)return 0;
    double x=v.as.number;
    if(floor(x)!=x||x<lo||x>hi)return 0;
    *out=x;
    return 1;
}
N3G_COLD int n3g_tcp_host_valid(const char* host){
    size_t len=strlen(host);
    if(len<1||len>253)return 0;
    for(size_t i=0;i<len;++i){
        unsigned char ch=(unsigned char)host[i];
        int alnum=(ch>='a'&&ch<='z')||(ch>='A'&&ch<='Z')||
                  (ch>='0'&&ch<='9');
        if(!alnum&&ch!='.'&&ch!='-'&&ch!='_')return 0;
        if((i==0||i==len-1)&&!alnum)return 0;
        if(ch=='.'&&i+1<len&&host[i+1]=='.')return 0;
    }
    return 1;
}
/* kind: 0 = connected client, 1 = listening server socket. Using a
 * handle with the wrong kind is invalid_handle, like a stale one. */
N3G_COLD int n3g_tcp_handle_slot(N3GValue v){
    double h;
    if(!n3g_tcp_int_param(v,1,9007199254740991.0,&h))return -1;
    double slot_d=fmod(h-1,N3G_TCP_MAX_CONN);
    double gen=(h-1-slot_d)/N3G_TCP_MAX_CONN;
    int slot=(int)slot_d;
    if(!n3g_tcp_table[slot].used||n3g_tcp_table[slot].gen!=gen)
        return -1;
    return slot;
}
N3G_COLD int n3g_tcp_handle_slot_kind(N3GValue v,int kind){
    int slot=n3g_tcp_handle_slot(v);
    if(slot<0||n3g_tcp_table[slot].kind!=kind)return -1;
    return slot;
}
N3G_COLD int n3g_tcp_set_timeouts(n3g_socket_t sock,double ms){
#if defined(__wasi__)
    (void)sock;(void)ms;return 0;
#elif defined(_WIN32)
    DWORD value=(DWORD)ms;
    return setsockopt(sock,SOL_SOCKET,SO_RCVTIMEO,
                      (const char*)&value,sizeof(value))==0&&
           setsockopt(sock,SOL_SOCKET,SO_SNDTIMEO,
                      (const char*)&value,sizeof(value))==0;
#else
    struct timeval value;
    value.tv_sec=(time_t)(ms/1000);
    value.tv_usec=(suseconds_t)((int64_t)ms%1000)*1000;
    return setsockopt(sock,SOL_SOCKET,SO_RCVTIMEO,
                      &value,sizeof(value))==0&&
           setsockopt(sock,SOL_SOCKET,SO_SNDTIMEO,
                      &value,sizeof(value))==0;
#endif
}
/* SUPERARE2 blocco 3: TCP_NODELAY on connected sockets (accept and
   connect), the Node default. Without it, a burst of small replies
   (WebSocket batch, pipelined HTTP) stalls on Nagle + delayed ACK
   for ~40 ms per flight on loopback. Best-effort: failure to set
   it changes latency, never correctness, so it is not an error. */
N3G_COLD void n3g_tcp_set_nodelay(n3g_socket_t sock){
#if defined(__wasi__)
    (void)sock;
#elif defined(_WIN32)
    BOOL on=TRUE;
    setsockopt(sock,IPPROTO_TCP,TCP_NODELAY,(const char*)&on,sizeof(on));
#else
    int on=1;
    setsockopt(sock,IPPROTO_TCP,TCP_NODELAY,&on,sizeof(on));
#endif
}
/* Socket timeouts are cached per slot: send/recv used to pay two
   setsockopt syscalls per call even when the timeout never changed
   (the web loop passes one timeout for the whole server). Only
   this runtime sets SO_RCVTIMEO/SO_SNDTIMEO, so the cache cannot
   go stale; slot allocation resets it to -1 (unset). */
N3G_COLD int n3g_tcp_set_timeouts_cached(int slot,double ms){
    if(n3g_tcp_table[slot].timeout_ms==ms)return 1;
    if(!n3g_tcp_set_timeouts(n3g_tcp_table[slot].sock,ms))return 0;
    n3g_tcp_table[slot].timeout_ms=ms;
    return 1;
}
N3G_COLD int n3g_tcp_set_blocking(n3g_socket_t sock,int blocking){
#if defined(__wasi__)
    (void)sock;(void)blocking;return 0;
#elif defined(_WIN32)
    u_long mode=blocking?0:1;
    return ioctlsocket(sock,FIONBIO,&mode)==0;
#else
    int flags=fcntl(sock,F_GETFL,0);
    if(flags<0)return 0;
    flags=blocking?(flags&~O_NONBLOCK):(flags|O_NONBLOCK);
    return fcntl(sock,F_SETFL,flags)==0;
#endif
}
N3G_COLD N3GValue n3g_try_tcp_connect(const char* host,
                                            N3GValue port_v,
                                            N3GValue timeout_v){
    if(!n3g_tcp_host_valid(host))
        return n3g_io_result(0,n3g_nil(),"invalid_host");
    if(!n3g_agent_host_ok(host))
        return n3g_io_result(0,n3g_nil(),"capability_denied");
    double port,timeout_ms;
    if(!n3g_tcp_int_param(port_v,1,65535,&port))
        return n3g_io_result(0,n3g_nil(),"invalid_port");
    if(!n3g_tcp_int_param(timeout_v,1,600000,&timeout_ms))
        return n3g_io_result(0,n3g_nil(),"invalid_timeout");
#if defined(__wasi__)
    (void)port;
    return n3g_io_result(0,n3g_nil(),"network_unsupported");
#else
    int slot=-1;
    for(int i=0;i<N3G_TCP_MAX_CONN;++i)
        if(!n3g_tcp_table[i].used){slot=i;break;}
    if(slot<0)return n3g_io_result(0,n3g_nil(),"too_many_connections");
    if(!n3g_tcp_ensure_started())
        return n3g_io_result(0,n3g_nil(),"network_failed");
    char service[8];
    snprintf(service,sizeof(service),"%d",(int)port);
    struct addrinfo hints;
    memset(&hints,0,sizeof(hints));
    hints.ai_family=AF_UNSPEC;
    hints.ai_socktype=SOCK_STREAM;
    hints.ai_protocol=IPPROTO_TCP;
    struct addrinfo* addresses=NULL;
    if(getaddrinfo(host,service,&hints,&addresses)!=0||!addresses)
        return n3g_io_result(0,n3g_nil(),"dns_failed");
    double deadline=n3g_monotonic()+timeout_ms/1000.0;
    int saw_timeout=0;
    n3g_socket_t connected=N3G_INVALID_SOCKET;
    for(struct addrinfo* ai=addresses;ai;ai=ai->ai_next){
        double remain=deadline-n3g_monotonic();
        if(remain<=0){saw_timeout=1;break;}
        n3g_socket_t sock=socket(ai->ai_family,ai->ai_socktype,
                                 ai->ai_protocol);
        if(sock==N3G_INVALID_SOCKET)continue;
        if(!n3g_tcp_set_blocking(sock,0)){
            n3g_tcp_close_raw(sock);continue;
        }
        int rc=connect(sock,ai->ai_addr,(int)ai->ai_addrlen);
        if(rc!=0){
            int err=n3g_tcp_last_error();
#if defined(_WIN32)
            int in_progress=(err==WSAEWOULDBLOCK);
#else
            int in_progress=(err==EINPROGRESS);
#endif
            if(!in_progress){n3g_tcp_close_raw(sock);continue;}
            fd_set writable,exceptfds;
            FD_ZERO(&writable);
            FD_SET(sock,&writable);
            FD_ZERO(&exceptfds);
            FD_SET(sock,&exceptfds);
            /* Windows signals a refused nonblocking connect in the
             * exception set, not writable: without exceptfds select
             * waits the whole timeout and reports "timeout" instead
             * of "connect_failed" (CI #18). POSIX signals both. */
            struct timeval wait;
            wait.tv_sec=(long)remain;
            wait.tv_usec=(long)((remain-(double)wait.tv_sec)*1000000.0);
#if defined(_WIN32)
            int ready=select(0,NULL,&writable,&exceptfds,&wait);
#else
            int ready=select((int)sock+1,NULL,&writable,&exceptfds,&wait);
#endif
            if(ready==0){saw_timeout=1;n3g_tcp_close_raw(sock);continue;}
            if(ready<0){n3g_tcp_close_raw(sock);continue;}
            int so_error=0;
#if defined(_WIN32)
            int opt_len=(int)sizeof(so_error);
            if(getsockopt(sock,SOL_SOCKET,SO_ERROR,(char*)&so_error,
                          &opt_len)!=0||so_error!=0){
                n3g_tcp_close_raw(sock);continue;
            }
#else
            socklen_t opt_len=sizeof(so_error);
            if(getsockopt(sock,SOL_SOCKET,SO_ERROR,&so_error,
                          &opt_len)!=0||so_error!=0){
                n3g_tcp_close_raw(sock);continue;
            }
#endif
        }
        if(!n3g_tcp_set_blocking(sock,1)){
            n3g_tcp_close_raw(sock);continue;
        }
        connected=sock;
        break;
    }
    freeaddrinfo(addresses);
    if(connected==N3G_INVALID_SOCKET)
        return n3g_io_result(0,n3g_nil(),
                             saw_timeout?"timeout":"connect_failed");
    n3g_tcp_set_nodelay(connected);
    n3g_tcp_table[slot].sock=connected;
    n3g_tcp_table[slot].used=1;
    n3g_tcp_table[slot].kind=0;
    n3g_tcp_table[slot].timeout_ms=-1;
    double handle=n3g_tcp_table[slot].gen*N3G_TCP_MAX_CONN+slot+1;
    return n3g_io_result(1,n3g_num(handle),NULL);
#endif
}
N3G_COLD N3GValue n3g_try_tcp_send(N3GValue handle_v,
                                         const char* data,
                                         N3GValue timeout_v){
    int slot=n3g_tcp_handle_slot_kind(handle_v,0);
    if(slot<0)return n3g_io_result(0,n3g_nil(),"invalid_handle");
    double timeout_ms;
    if(!n3g_tcp_int_param(timeout_v,1,600000,&timeout_ms))
        return n3g_io_result(0,n3g_nil(),"invalid_timeout");
    size_t len=strlen(data);
    if(len>N3G_TCP_MAX_BYTES)
        return n3g_io_result(0,n3g_nil(),"too_large");
#if defined(__wasi__)
    (void)data;(void)timeout_ms;
    return n3g_io_result(0,n3g_nil(),"network_unsupported");
#else
    n3g_socket_t sock=n3g_tcp_table[slot].sock;
    if(!n3g_tcp_set_timeouts_cached(slot,timeout_ms))
        return n3g_io_result(0,n3g_nil(),"send_failed");
    size_t sent=0;
    while(sent<len){
#if defined(_WIN32)
        int n=send(sock,data+sent,(int)(len-sent),0);
#else
        ssize_t n=send(sock,data+sent,len-sent,MSG_NOSIGNAL);
#endif
        if(n<0){
            int err=n3g_tcp_last_error();
            if(n3g_tcp_is_timeout_err(err))
                return n3g_io_result(0,n3g_nil(),"timeout");
            if(n3g_tcp_is_closed_err(err))
                return n3g_io_result(0,n3g_nil(),"closed");
            return n3g_io_result(0,n3g_nil(),"send_failed");
        }
        if(n==0)return n3g_io_result(0,n3g_nil(),"closed");
        sent+=(size_t)n;
    }
    return n3g_io_result(1,n3g_num((double)sent),NULL);
#endif
}
N3G_COLD N3GValue n3g_try_tcp_recv(N3GValue handle_v,
                                         N3GValue max_v,
                                         N3GValue timeout_v){
    int slot=n3g_tcp_handle_slot_kind(handle_v,0);
    if(slot<0)return n3g_io_result(0,n3g_nil(),"invalid_handle");
    double max_bytes,timeout_ms;
    if(max_v.kind==N3G_NUMBER&&floor(max_v.as.number)==max_v.as.number&&
       max_v.as.number>N3G_TCP_MAX_BYTES)
        return n3g_io_result(0,n3g_nil(),"too_large");
    if(!n3g_tcp_int_param(max_v,1,N3G_TCP_MAX_BYTES,&max_bytes))
        return n3g_io_result(0,n3g_nil(),"invalid_size");
    if(!n3g_tcp_int_param(timeout_v,1,600000,&timeout_ms))
        return n3g_io_result(0,n3g_nil(),"invalid_timeout");
#if defined(__wasi__)
    (void)max_bytes;(void)timeout_ms;
    return n3g_io_result(0,n3g_nil(),"network_unsupported");
#else
    n3g_socket_t sock=n3g_tcp_table[slot].sock;
    if(!n3g_tcp_set_timeouts_cached(slot,timeout_ms))
        return n3g_io_result(0,n3g_nil(),"recv_failed");
    /* Static scratch (the runtime is single-threaded and no user
       code runs between recv and the copy): no malloc/free pair
       per recv, and the managed allocation charged is still the
       received length, so agent memory accounting is unchanged. */
    static char buffer[N3G_TCP_MAX_BYTES];
#if defined(_WIN32)
    int n=recv(sock,buffer,(int)max_bytes,0);
#else
    ssize_t n=recv(sock,buffer,(size_t)max_bytes,0);
#endif
    if(n<0){
        int err=n3g_tcp_last_error();
        if(n3g_tcp_is_timeout_err(err))
            return n3g_io_result(0,n3g_nil(),"timeout");
        if(n3g_tcp_is_closed_err(err))
            return n3g_io_result(0,n3g_nil(),"closed");
        return n3g_io_result(0,n3g_nil(),"recv_failed");
    }
    if(n==0)return n3g_io_result(0,n3g_nil(),"closed");
    if(memchr(buffer,0,(size_t)n))
        return n3g_io_result(0,n3g_nil(),"binary_unsupported");
    char* text=n3g_copy_len(buffer,(size_t)n);
    return n3g_io_result(1,n3g_str_wrap(text),NULL);
#endif
}

/* SUPERARE blocco 5: binary TCP. try_tcp_send_bytes(handle, list,
 * timeout) validates every byte (0..255) before sending anything;
 * try_tcp_recv_bytes(handle, max, timeout) returns a list of byte
 * values, NUL included. Same handle/timeout/error contract as the
 * str forms; WebSocket frames are the motivating case. */
N3G_COLD N3GValue n3g_try_tcp_send_bytes(N3GValue handle_v,
                                         N3GValue data_v,
                                         N3GValue timeout_v){
    int slot=n3g_tcp_handle_slot_kind(handle_v,0);
    if(slot<0)return n3g_io_result(0,n3g_nil(),"invalid_handle");
    double timeout_ms;
    if(!n3g_tcp_int_param(timeout_v,1,600000,&timeout_ms))
        return n3g_io_result(0,n3g_nil(),"invalid_timeout");
    if(data_v.kind!=N3G_LIST)
        return n3g_io_result(0,n3g_nil(),"invalid_byte");
    if(data_v.as.list->len>N3G_TCP_MAX_BYTES)
        return n3g_io_result(0,n3g_nil(),"too_large");
    static unsigned char bytes[N3G_TCP_MAX_BYTES]; /* scratch, see recv */
    for(size_t i=0;i<data_v.as.list->len;++i){
        N3GValue b=data_v.as.list->data[i];
        if(b.kind!=N3G_NUMBER||floor(b.as.number)!=b.as.number||
           b.as.number<0||b.as.number>255)
            return n3g_io_result(0,n3g_nil(),"invalid_byte");
        bytes[i]=(unsigned char)b.as.number;
    }
#if defined(__wasi__)
    (void)timeout_ms;
    return n3g_io_result(0,n3g_nil(),"network_unsupported");
#else
    n3g_socket_t sock=n3g_tcp_table[slot].sock;
    if(!n3g_tcp_set_timeouts_cached(slot,timeout_ms))
        return n3g_io_result(0,n3g_nil(),"send_failed");
    size_t sent=0,len=data_v.as.list->len;
    while(sent<len){
#if defined(_WIN32)
        int n=send(sock,(const char*)bytes+sent,(int)(len-sent),0);
#else
        ssize_t n=send(sock,bytes+sent,len-sent,MSG_NOSIGNAL);
#endif
        if(n<0){
            int err=n3g_tcp_last_error();
            if(n3g_tcp_is_timeout_err(err))
                return n3g_io_result(0,n3g_nil(),"timeout");
            if(n3g_tcp_is_closed_err(err))
                return n3g_io_result(0,n3g_nil(),"closed");
            return n3g_io_result(0,n3g_nil(),"send_failed");
        }
        if(n==0)return n3g_io_result(0,n3g_nil(),"closed");
        sent+=(size_t)n;
    }
    return n3g_io_result(1,n3g_num((double)sent),NULL);
#endif
}
N3G_COLD N3GValue n3g_try_tcp_recv_bytes(N3GValue handle_v,
                                         N3GValue max_v,
                                         N3GValue timeout_v){
    int slot=n3g_tcp_handle_slot_kind(handle_v,0);
    if(slot<0)return n3g_io_result(0,n3g_nil(),"invalid_handle");
    double max_bytes,timeout_ms;
    if(max_v.kind==N3G_NUMBER&&floor(max_v.as.number)==max_v.as.number&&
       max_v.as.number>N3G_TCP_MAX_BYTES)
        return n3g_io_result(0,n3g_nil(),"too_large");
    if(!n3g_tcp_int_param(max_v,1,N3G_TCP_MAX_BYTES,&max_bytes))
        return n3g_io_result(0,n3g_nil(),"invalid_size");
    if(!n3g_tcp_int_param(timeout_v,1,600000,&timeout_ms))
        return n3g_io_result(0,n3g_nil(),"invalid_timeout");
#if defined(__wasi__)
    (void)max_bytes;(void)timeout_ms;
    return n3g_io_result(0,n3g_nil(),"network_unsupported");
#else
    n3g_socket_t sock=n3g_tcp_table[slot].sock;
    if(!n3g_tcp_set_timeouts_cached(slot,timeout_ms))
        return n3g_io_result(0,n3g_nil(),"recv_failed");
    static unsigned char buffer[N3G_TCP_MAX_BYTES]; /* scratch, see recv */
#if defined(_WIN32)
    int n=recv(sock,(char*)buffer,(int)max_bytes,0);
#else
    ssize_t n=recv(sock,buffer,(size_t)max_bytes,0);
#endif
    if(n<0){
        int err=n3g_tcp_last_error();
        if(n3g_tcp_is_timeout_err(err))
            return n3g_io_result(0,n3g_nil(),"timeout");
        if(n3g_tcp_is_closed_err(err))
            return n3g_io_result(0,n3g_nil(),"closed");
        return n3g_io_result(0,n3g_nil(),"recv_failed");
    }
    if(n==0)return n3g_io_result(0,n3g_nil(),"closed");
    N3GValue out=n3g_list_cap((size_t)n);
    for(size_t i=0;i<(size_t)n;++i)out.as.list->data[i]=n3g_num(buffer[i]);
    out.as.list->len=(size_t)n;
    return n3g_io_result(1,out,NULL);
#endif
}
N3G_COLD N3GValue n3g_try_tcp_close(N3GValue handle_v){
    int slot=n3g_tcp_handle_slot(handle_v);
    if(slot<0)return n3g_io_result(0,n3g_nil(),"invalid_handle");
    n3g_tcp_close_raw(n3g_tcp_table[slot].sock);
    n3g_tcp_table[slot].used=0;
    n3g_tcp_table[slot].gen+=1;
    return n3g_io_result(1,n3g_nil(),NULL);
}

/* ---- M13 TCP server ------------------------------------------------------
 * try_tcp_listen(host, port) binds and listens (backlog 16); port 0
 * asks the OS for an ephemeral port. Success value is a map
 * {"handle": int, "port": int} so the bound port is always known.
 * try_tcp_accept(handle, timeout_ms) waits at most timeout_ms for one
 * connection and returns its client handle (usable with
 * try_tcp_send/recv/close). Listener and client handles share the
 * 64-slot generation-tagged table; wrong-kind use is invalid_handle.
 * SO_REUSEADDR on POSIX (restart over TIME_WAIT works; a live
 * listener still gives the defined "address_in_use" — that is
 * SO_REUSEPORT's job, opt-in below). Windows keeps it off: there
 * SO_REUSEADDR would allow binding over a live listener. Accept
 * checks for a free slot
 * before waiting, so "too_many_connections" never blocks. */
N3G_COLD N3GValue n3g_try_tcp_listen(const char* host,
                                          N3GValue port_v){
    if(!n3g_tcp_host_valid(host))
        return n3g_io_result(0,n3g_nil(),"invalid_host");
    if(!n3g_agent_host_ok(host))
        return n3g_io_result(0,n3g_nil(),"capability_denied");
    double port;
    if(!n3g_tcp_int_param(port_v,0,65535,&port))
        return n3g_io_result(0,n3g_nil(),"invalid_port");
#if defined(__wasi__)
    (void)port;
    return n3g_io_result(0,n3g_nil(),"network_unsupported");
#else
    int slot=-1;
    for(int i=0;i<N3G_TCP_MAX_CONN;++i)
        if(!n3g_tcp_table[i].used){slot=i;break;}
    if(slot<0)return n3g_io_result(0,n3g_nil(),"too_many_connections");
    if(!n3g_tcp_ensure_started())
        return n3g_io_result(0,n3g_nil(),"network_failed");
    char service[8];
    snprintf(service,sizeof(service),"%d",(int)port);
    struct addrinfo hints;
    memset(&hints,0,sizeof(hints));
    hints.ai_family=AF_UNSPEC;
    hints.ai_socktype=SOCK_STREAM;
    hints.ai_protocol=IPPROTO_TCP;
    hints.ai_flags=AI_PASSIVE;
    struct addrinfo* addresses=NULL;
    if(getaddrinfo(host,service,&hints,&addresses)!=0||!addresses)
        return n3g_io_result(0,n3g_nil(),"dns_failed");
    n3g_socket_t listener=N3G_INVALID_SOCKET;
    int saw_in_use=0,saw_listen_failed=0;
    for(struct addrinfo* ai=addresses;ai;ai=ai->ai_next){
        n3g_socket_t sock=socket(ai->ai_family,ai->ai_socktype,
                                 ai->ai_protocol);
        if(sock==N3G_INVALID_SOCKET)continue;
#if !defined(_WIN32) && !defined(__wasi__)
        {int on=1;setsockopt(sock,SOL_SOCKET,SO_REUSEADDR,&on,sizeof(on));}
#endif
#if !defined(_WIN32) && !defined(__wasi__) && defined(SO_REUSEPORT)
        /* SUPERARE blocco 5: multi-process workers on one port.
         * Opt-in via the supervisor's environment only; default
         * bind semantics (address_in_use) are unchanged. */
        {
            const char* reuse=getenv("NOD3_TCP_REUSEPORT");
            if(reuse&&!strcmp(reuse,"1")){
                int on=1;
                setsockopt(sock,SOL_SOCKET,SO_REUSEPORT,&on,sizeof(on));
                setsockopt(sock,SOL_SOCKET,SO_REUSEADDR,&on,sizeof(on));
            }
        }
#endif
        if(bind(sock,ai->ai_addr,(int)ai->ai_addrlen)!=0){
            int err=n3g_tcp_last_error();
#if defined(_WIN32)
            if(err==WSAEADDRINUSE)saw_in_use=1;
#else
            if(err==EADDRINUSE)saw_in_use=1;
#endif
            n3g_tcp_close_raw(sock);
            continue;
        }
        if(listen(sock,16)!=0){
            saw_listen_failed=1;
            n3g_tcp_close_raw(sock);
            continue;
        }
        listener=sock;
        break;
    }
    freeaddrinfo(addresses);
    if(listener==N3G_INVALID_SOCKET)
        return n3g_io_result(0,n3g_nil(),
            saw_in_use?"address_in_use":
            saw_listen_failed?"listen_failed":"bind_failed");
    struct sockaddr_storage bound;
#if defined(_WIN32)
    int bound_len=(int)sizeof(bound);
#else
    socklen_t bound_len=sizeof(bound);
#endif
    if(getsockname(listener,(struct sockaddr*)&bound,&bound_len)!=0){
        n3g_tcp_close_raw(listener);
        return n3g_io_result(0,n3g_nil(),"network_failed");
    }
    unsigned bound_port=0;
    if(bound.ss_family==AF_INET)
        bound_port=ntohs(((struct sockaddr_in*)&bound)->sin_port);
    else if(bound.ss_family==AF_INET6)
        bound_port=ntohs(((struct sockaddr_in6*)&bound)->sin6_port);
    n3g_tcp_table[slot].sock=listener;
    n3g_tcp_table[slot].used=1;
    n3g_tcp_table[slot].kind=1;
    n3g_tcp_table[slot].timeout_ms=-1;
    double handle=n3g_tcp_table[slot].gen*N3G_TCP_MAX_CONN+slot+1;
    N3GValue value=n3g_map();
    n3g_set(value,n3g_str("handle"),n3g_num(handle));
    n3g_set(value,n3g_str("port"),n3g_num((double)bound_port));
    return n3g_io_result(1,value,NULL);
#endif
}
N3G_COLD N3GValue n3g_try_tcp_accept(N3GValue handle_v,
                                          N3GValue timeout_v){
    int slot=n3g_tcp_handle_slot_kind(handle_v,1);
    if(slot<0)return n3g_io_result(0,n3g_nil(),"invalid_handle");
    double timeout_ms;
    if(!n3g_tcp_int_param(timeout_v,1,600000,&timeout_ms))
        return n3g_io_result(0,n3g_nil(),"invalid_timeout");
#if defined(__wasi__)
    (void)timeout_ms;
    return n3g_io_result(0,n3g_nil(),"network_unsupported");
#else
    int free_slot=-1;
    for(int i=0;i<N3G_TCP_MAX_CONN;++i)
        if(!n3g_tcp_table[i].used){free_slot=i;break;}
    if(free_slot<0)
        return n3g_io_result(0,n3g_nil(),"too_many_connections");
    n3g_socket_t listener=n3g_tcp_table[slot].sock;
#if defined(_WIN32)
    fd_set readable;
    FD_ZERO(&readable);
    FD_SET(listener,&readable);
    struct timeval wait;
    wait.tv_sec=(long)(timeout_ms/1000);
    wait.tv_usec=(long)((int64_t)timeout_ms%1000)*1000;
    int ready=select(0,&readable,NULL,NULL,&wait);
#else
    /* poll(), not select(): no FD_SETSIZE ceiling on the fd. */
    struct pollfd pfd;
    pfd.fd=listener;pfd.events=POLLIN;pfd.revents=0;
    int ready=poll(&pfd,1,(int)timeout_ms);
    if(ready>0&&!(pfd.revents&(POLLIN|POLLERR|POLLHUP)))ready=0;
#endif
    if(ready==0)return n3g_io_result(0,n3g_nil(),"timeout");
    if(ready<0)return n3g_io_result(0,n3g_nil(),"accept_failed");
    n3g_socket_t client=accept(listener,NULL,NULL);
    if(client==N3G_INVALID_SOCKET){
        int err=n3g_tcp_last_error();
        if(n3g_tcp_is_timeout_err(err))
            return n3g_io_result(0,n3g_nil(),"timeout");
        return n3g_io_result(0,n3g_nil(),"accept_failed");
    }
    n3g_tcp_set_nodelay(client);
    n3g_tcp_table[free_slot].sock=client;
    n3g_tcp_table[free_slot].used=1;
    n3g_tcp_table[free_slot].kind=0;
    n3g_tcp_table[free_slot].timeout_ms=-1;
    double handle=n3g_tcp_table[free_slot].gen*N3G_TCP_MAX_CONN+
                  free_slot+1;
    return n3g_io_result(1,n3g_num(handle),NULL);
#endif
}
/* ---- M14 event readiness + capability packs ---------------------------
 * try_poll(handles, timeout_ms): I/O readiness for the single event
 * loop in std/event.n3. Handles are try_tcp_* handles (client or
 * listener); the result value is the list of handles readable now
 * (possibly empty on timeout). timeout_ms 0..600000 (0 = immediate
 * check). Errors: invalid_handle, invalid_timeout,
 * network_unsupported (WASI), poll_failed. Requires network when
 * capabilities are declared. Timers and callbacks live in
 * std/event.n3 (monotonic + fn values); this is the only new kernel
 * surface the loop needs, and it is one poll() over <=64 sockets. */
N3G_COLD N3GValue n3g_try_poll(N3GValue handles_v,N3GValue timeout_v){
    double timeout_ms;
    if(!n3g_tcp_int_param(timeout_v,0,600000,&timeout_ms))
        return n3g_io_result(0,n3g_nil(),"invalid_timeout");
    if(handles_v.kind!=N3G_LIST||
       handles_v.as.list->len>N3G_TCP_MAX_CONN)
        return n3g_io_result(0,n3g_nil(),"invalid_handle");
#if defined(__wasi__)
    (void)timeout_ms;
    return n3g_io_result(0,n3g_nil(),"network_unsupported");
#else
    int slots[N3G_TCP_MAX_CONN];
    for(size_t i=0;i<handles_v.as.list->len;++i){
        int slot=n3g_tcp_handle_slot(handles_v.as.list->data[i]);
        if(slot<0)return n3g_io_result(0,n3g_nil(),"invalid_handle");
        slots[i]=slot;
    }
    N3GValue out=n3g_list_cap(handles_v.as.list->len);
#if defined(_WIN32)
    fd_set readable;
    FD_ZERO(&readable);
    for(size_t i=0;i<handles_v.as.list->len;++i)
        FD_SET(n3g_tcp_table[slots[i]].sock,&readable);
    struct timeval wait;
    wait.tv_sec=(long)(timeout_ms/1000);
    wait.tv_usec=(long)((int64_t)timeout_ms%1000)*1000;
    int ready=select(0,&readable,NULL,NULL,&wait);
    if(ready<0)return n3g_io_result(0,n3g_nil(),"poll_failed");
    if(ready>0){
        for(size_t i=0;i<handles_v.as.list->len;++i){
            if(FD_ISSET(n3g_tcp_table[slots[i]].sock,&readable))
                n3g_push(out,handles_v.as.list->data[i]);
        }
    }
#else
    /* SUPERARE2 blocco 3: poll() instead of select() - no
       FD_SETSIZE ceiling (a long-running server can hold fds
       >= 1024, where FD_SET is undefined behaviour) and no
       fd_set zeroing/scan. POLLERR/POLLHUP count as readable so
       the following recv reports the defined closed error. */
    struct pollfd pfds[N3G_TCP_MAX_CONN];
    for(size_t i=0;i<handles_v.as.list->len;++i){
        pfds[i].fd=n3g_tcp_table[slots[i]].sock;
        pfds[i].events=POLLIN;
        pfds[i].revents=0;
    }
    int ready=poll(pfds,(nfds_t)handles_v.as.list->len,
                   (int)timeout_ms);
    if(ready<0){
        if(errno==EINTR)return n3g_io_result(1,out,NULL);
        return n3g_io_result(0,n3g_nil(),"poll_failed");
    }
    if(ready>0){
        for(size_t i=0;i<handles_v.as.list->len;++i){
            if(pfds[i].revents&(POLLIN|POLLERR|POLLHUP))
                n3g_push(out,handles_v.as.list->data[i]);
        }
    }
#endif
    return n3g_io_result(1,out,NULL);
#endif
}
/* Capability packs (M14): included only when the frontend emitted the
 * matching NOD3_PACK_* define because the program uses the pack. A
 * program using none of them gets the pre-M14 runtime byte-for-byte
 * in behaviour and links nothing extra. When a pack builtin is
 * somehow called without its pack (hand-written generated C), the
 * stub returns the same defined unavailable error as a missing
 * system library. */
#if defined(NOD3_PACK_NATIVE)||defined(NOD3_PACK_TLS)||defined(NOD3_PACK_SQLITE)||defined(NOD3_PACK_GRAPHICS)
#include "nod3_pack_native.h"
#endif
#if defined(NOD3_PACK_ARRAY)
#include "nod3_pack_array.h"
#else
N3G_COLD N3GValue n3g_try_arr_create(N3GValue a,N3GValue b,N3GValue c){(void)a;(void)b;(void)c;return n3g_io_result(0,n3g_nil(),"array_unavailable");}
N3G_COLD N3GValue n3g_try_arr_op(const char* a,N3GValue b,N3GValue c,N3GValue d){(void)a;(void)b;(void)c;(void)d;return n3g_io_result(0,n3g_nil(),"array_unavailable");}
N3G_COLD N3GValue n3g_try_arr_stats(const char* a,N3GValue b){(void)a;(void)b;return n3g_io_result(0,n3g_nil(),"array_unavailable");}
N3G_COLD N3GValue n3g_try_arr_shape(N3GValue a){(void)a;return n3g_io_result(0,n3g_nil(),"array_unavailable");}
N3G_COLD N3GValue n3g_try_arr_get(N3GValue a){(void)a;return n3g_io_result(0,n3g_nil(),"array_unavailable");}
N3G_COLD N3GValue n3g_try_arr_close(N3GValue a){(void)a;return n3g_io_result(0,n3g_nil(),"array_unavailable");}
#endif
#if defined(NOD3_PACK_GRAPHICS)
#include "nod3_pack_graphics.h"
#else
N3G_COLD N3GValue n3g_try_gfx_open(N3GValue a,N3GValue b,const char* c,const char* d){(void)a;(void)b;(void)c;(void)d;return n3g_io_result(0,n3g_nil(),"graphics_unavailable");}
N3G_COLD N3GValue n3g_try_gfx_draw(N3GValue a,N3GValue b){(void)a;(void)b;return n3g_io_result(0,n3g_nil(),"graphics_unavailable");}
N3G_COLD N3GValue n3g_try_gfx_present(N3GValue a){(void)a;return n3g_io_result(0,n3g_nil(),"graphics_unavailable");}
N3G_COLD N3GValue n3g_try_gfx_save(N3GValue a,const char* b,const char* c){(void)a;(void)b;(void)c;return n3g_io_result(0,n3g_nil(),"graphics_unavailable");}
N3G_COLD N3GValue n3g_try_gfx_close(N3GValue a){(void)a;return n3g_io_result(0,n3g_nil(),"graphics_unavailable");}
N3G_COLD N3GValue n3g_try_gfx_clipboard(N3GValue a,const char* b,const char* c){(void)a;(void)b;(void)c;return n3g_io_result(0,n3g_nil(),"graphics_unavailable");}
#endif
#if defined(NOD3_PACK_THREAD)
#include "nod3_pack_thread.h"
#else
N3G_COLD N3GValue n3g_try_thread_spawn(N3GValue a,N3GValue b){(void)a;(void)b;return n3g_io_result(0,n3g_nil(),"thread_unavailable");}
N3G_COLD N3GValue n3g_try_thread_join(N3GValue a,N3GValue b){(void)a;(void)b;return n3g_io_result(0,n3g_nil(),"thread_unavailable");}
N3G_COLD N3GValue n3g_try_thread_cancel(N3GValue a){(void)a;return n3g_io_result(0,n3g_nil(),"thread_unavailable");}
N3G_COLD N3GValue n3g_try_thread_channel(N3GValue a){(void)a;return n3g_io_result(0,n3g_nil(),"thread_unavailable");}
N3G_COLD N3GValue n3g_try_thread_send(N3GValue a,N3GValue b,N3GValue c){(void)a;(void)b;(void)c;return n3g_io_result(0,n3g_nil(),"thread_unavailable");}
N3G_COLD N3GValue n3g_try_thread_recv(N3GValue a,N3GValue b){(void)a;(void)b;return n3g_io_result(0,n3g_nil(),"thread_unavailable");}
N3G_COLD N3GValue n3g_try_thread_close(N3GValue a){(void)a;return n3g_io_result(0,n3g_nil(),"thread_unavailable");}
#endif
#if defined(NOD3_PACK_TLS)
#include "nod3_pack_tls.h"
#else
N3G_COLD N3GValue n3g_try_https_request(const char* method,
                                        const char* host,
                                        N3GValue port_v,const char* path,
                                        const char* body,
                                        N3GValue timeout_v,
                                        const char* ca_file){
    (void)method;(void)host;(void)port_v;(void)path;(void)body;
    (void)timeout_v;(void)ca_file;
    return n3g_io_result(0,n3g_nil(),"https_unavailable");
}
#endif
#if defined(NOD3_PACK_SQLITE)
#include "nod3_pack_sqlite.h"
#else
N3G_COLD int n3g_sqlite_available(void){return 0;}
N3G_COLD N3GValue n3g_try_sqlite_open(const char* path){
    (void)path;return n3g_io_result(0,n3g_nil(),"sqlite_unavailable");
}
N3G_COLD N3GValue n3g_try_sqlite_exec(N3GValue h,const char* sql,
                                      N3GValue params){
    (void)h;(void)sql;(void)params;
    return n3g_io_result(0,n3g_nil(),"sqlite_unavailable");
}
N3G_COLD N3GValue n3g_try_sqlite_query(N3GValue h,const char* sql,
                                       N3GValue params){
    (void)h;(void)sql;(void)params;
    return n3g_io_result(0,n3g_nil(),"sqlite_unavailable");
}
N3G_COLD N3GValue n3g_try_sqlite_close(N3GValue h){
    (void)h;return n3g_io_result(0,n3g_nil(),"sqlite_unavailable");
}
#endif
/* Direct-emit print/list (CI #21, same rationale as n3g_b_push above):
 * variadic helpers with dispatch-identical semantics, so a program
 * using only hot builtins never references n3g_builtin and the whole
 * try/tcp/system body behind the dispatch is dead in its TU. */
/* SUPERARE2 blocco 3: direct-emit helpers for the pure hot
 * builtins and proved-string operators. The frontend emits these
 * instead of the varargs strcmp dispatch (n3g_builtin) / operator
 * dispatch (n3g_binary); semantics and error messages are
 * identical, and the dispatch branches below call the same
 * helpers so there is one implementation. None of these are
 * agent effects, so bypassing the audit wrapper changes nothing
 * observable there. */
static inline N3GValue n3g_b_split(N3GValue a,N3GValue b){
    const char* src=n3g_string(a);const char* sep=n3g_string(b);
    size_t n=n3g_str_len_c(sep);
    if(!n)n3g_error("empty split delimiter");
    /* Exact capacity up front (count pass), then direct fill: no
     * push growth copies on many-field splits. The count pass is a
     * second strstr scan; it is cheaper than realloc+memcpy of the
     * growing result list and the per-push capacity checks. */
    if(n==1&&sep[0]){
        /* Single-byte separator (CSV/log lines): memchr count +
           fill inside the same C-string horizon strstr searched;
           the final piece still runs to the full headed length,
           NUL tail included, exactly as below. */
        size_t total=n3g_str_len_c(src);
        const char* nul=(const char*)memchr(src,0,total);
        size_t horizon=nul?(size_t)(nul-src):total;
        size_t count=1;
        for(size_t i=0;i<horizon;){
            const char* q=(const char*)memchr(src+i,sep[0],
                                              horizon-i);
            if(!q)break;
            count++;i=(size_t)(q-src)+1;
        }
        if(count>1000000u)n3g_error("list too large");
        N3GValue l=n3g_list_cap(count);
        size_t at=0,start=0;
        for(size_t i=0;i<horizon;){
            const char* q=(const char*)memchr(src+i,sep[0],
                                              horizon-i);
            if(!q)break;
            size_t k=(size_t)(q-src);
            l.as.list->data[at++]=n3g_str_wrap(
                n3g_copy_len_interned(src+start,k-start));
            start=k+1;i=k+1;
        }
        l.as.list->data[at++]=n3g_str_wrap(
            n3g_copy_len_interned(src+start,total-start));
        l.as.list->len=at;return l;
    }
    size_t count=1;const char* p=src;const char* q;
    while((q=strstr(p,sep))!=NULL){count++;p=q+n;}
    /* list_cap clamps at the 1M entry cap; without this guard a
       >1M-piece split wrote past the clamped allocation. The
       push-built form died as "list too large"; so does this. */
    if(count>1000000u)n3g_error("list too large");
    N3GValue l=n3g_list_cap(count);p=src;size_t at=0;
    while((q=strstr(p,sep))!=NULL){size_t k=(size_t)(q-p);
        l.as.list->data[at++]=n3g_str_wrap(n3g_copy_len_interned(p,k));
        p=q+n;}
    l.as.list->data[at++]=n3g_str_wrap(n3g_copy_len_interned(p,
        n3g_str_len_c(src)-(size_t)(p-src)));
    l.as.list->len=at;return l;
}
static inline N3GValue n3g_b_join(N3GValue a,N3GValue b){
    if(a.kind!=N3G_LIST)n3g_error("join requires list,separator");
    const char* sep=n3g_string(b);size_t total=1,dl=n3g_str_len_c(sep);
    N3GList* l=a.as.list;
    for(size_t i=0;i<l->len;++i){
        if(l->data[i].kind!=N3G_STRING)
            n3g_error("join requires a list of strings");
        size_t n=n3g_str_len_c(l->data[i].as.str);
        if(n>SIZE_MAX-total||(i&&dl>SIZE_MAX-(total+n)))
            n3g_error("join size overflow");
        total+=n+(i?dl:0);}
    if(total<=2){
        /* Result is empty or one byte: intern it. The byte is
           the separator's or the single element's first byte. */
        if(total==1)return n3g_str_wrap(n3g_empty_string());
        for(size_t i=0;i<l->len;++i){
            if(i&&dl)return n3g_str_wrap(n3g_singleton((unsigned char)sep[0]));
            if(n3g_str_len_c(l->data[i].as.str))
                return n3g_str_wrap(n3g_singleton((unsigned char)n3g_str_flat_c(l->data[i].as.str)[0]));
        }
        return n3g_str_wrap(n3g_singleton((unsigned char)sep[0]));
    }
    char* out=n3g_str_alloc(total-1);size_t pos=0;
    for(size_t i=0;i<l->len;++i){
        if(i){memcpy(out+pos,sep,dl);pos+=dl;}
        size_t n=n3g_str_len_c(l->data[i].as.str);
        memcpy(out+pos,n3g_str_flat_c(l->data[i].as.str),n);pos+=n;}
    return n3g_str_wrap(out);
}
static inline N3GValue n3g_b_lower(N3GValue a){
    const char* src=n3g_string(a);
    if(n3g_str_len_c(src)<=1){
        unsigned char c=(unsigned char)src[0];
        if(!c)return n3g_str_wrap(n3g_empty_string());
        if(c>='A'&&c<='Z')c=(unsigned char)(c-'A'+'a');
        return n3g_str_wrap(n3g_singleton(c));
    }
    char* s=n3g_copy_len(src,n3g_str_len_c(src));
    /* Same horizon as the old *p loop: the first NUL ends the
       transform, the rest is copied raw (upper() instead resumes
       at the next 32 KiB chunk -- both preserved exactly). */
    const char* nul=(const char*)memchr(s,0,n3g_str_len_c(src));
    n3g_case_span(s,0,nul?(size_t)(nul-s):n3g_str_len_c(src),0);
    return n3g_str_wrap(s);
}
static inline N3GValue n3g_b_slice(N3GValue a,N3GValue b,N3GValue c){
    const char* s=n3g_string(a);
    size_t from=n3g_index(b),end=n3g_index(c),len=n3g_str_len_c(s);
    if(from>end||end>len)n3g_error("slice bounds error");
    return n3g_str_wrap(n3g_copy_len_interned(s+from,end-from));
}
static inline N3GValue n3g_b_keys(N3GValue a){
    if(a.kind!=N3G_MAP)n3g_error("keys requires map");
    N3GMap* m=a.as.map;N3GValue l=n3g_list_cap(m->len);
    for(size_t i=0;i<m->len;++i)
        l.as.list->data[i]=n3g_str_wrap(m->keys[i]);
    l.as.list->len=m->len;return l;
}
static inline N3GValue n3g_b_range(N3GValue a,N3GValue b){
    double raw_from=n3g_number(a),raw_to=n3g_number(b);
    if(floor(raw_from)!=raw_from||floor(raw_to)!=raw_to||
       raw_from<-10000000.0||raw_from>10000000.0||
       raw_to<-10000000.0||raw_to>10000000.0)
        n3g_error("range bounds error");
    int64_t from=(int64_t)raw_from,to=(int64_t)raw_to;
    if(to<from||to-from>100000)n3g_error("range bounds error");
    N3GValue l=n3g_list_cap((size_t)(to-from));
    for(int64_t i=from;i<to;++i)
        l.as.list->data[i-from]=n3g_num((double)i);
    l.as.list->len=(size_t)(to-from);return l;
}
static inline N3GValue n3g_b_str(N3GValue a){
    if(a.kind==N3G_STRING)return a; /* immutable: no copy needed */
    return n3g_str_wrap(n3g_text(a));
}
static inline N3GValue n3g_b_type(N3GValue a){
    return n3g_str(n3g_type(a)); /* type names are literals */
}
static inline N3GValue n3g_b_monotonic(void){
    return n3g_num(n3g_monotonic());
}
static inline N3GValue n3g_b_now_epoch(void){
    return n3g_num(n3g_now_epoch());
}
/* Proved-string operators; the fallback keeps the boxed error
 * messages if a value somehow is not a string at runtime. */
static inline N3GValue n3g_str_concat(N3GValue a,N3GValue b){
    if(a.kind!=N3G_STRING||b.kind!=N3G_STRING)
        return n3g_binary("+",a,b);
    return n3g_str_wrap(n3g_concat2_c(a.as.str,b.as.str));
}
/* Flattened concat chain (frontend emits these for a+b+c+...
 * with every operand proved str and already sequenced
 * left-to-right into GC-rooted slots): one allocation, one
 * memcpy per part, instead of k-1 prefix copies. Fixed-arity
 * inline helpers (not varargs): at 16-byte parts the varargs
 * call + slot copies ate the copy saving (chain8 60 -> 67 ms
 * measured); inlined, the part array scalarises. A large total
 * still copies flat once -- the chain result is typically
 * consumed immediately, unlike the accumulation loop the rope
 * serves. Chains past 8 operands nest two helpers. */
static inline N3GValue n3g_concat_parts(int argc,
                                        const N3GValue* parts){
    size_t total=0;
    for(int i=0;i<argc;++i){
        size_t n=n3g_str_len_c(parts[i].as.str);
        if(n>0xffffff00u-total)n3g_error("string too large");
        total+=n;
    }
    if(total<=1){
        for(int i=0;i<argc;++i)
            if(n3g_str_len_c(parts[i].as.str))
                return n3g_str_wrap(n3g_singleton((unsigned char)
                    n3g_str_flat_c(parts[i].as.str)[0]));
        return n3g_str_wrap(n3g_empty_string());
    }
    char* out=n3g_str_alloc(total);size_t pos=0;
    for(int i=0;i<argc;++i){
        size_t n=n3g_str_len_c(parts[i].as.str);
        if(n)memcpy(out+pos,n3g_str_flat_c(parts[i].as.str),n);
        pos+=n;
    }
    return n3g_str_wrap(out);
}
static inline N3GValue n3g_str_concat3(N3GValue a,N3GValue b,N3GValue c){
    const N3GValue parts[3]={a,b,c};
    return n3g_concat_parts(3,parts);
}
static inline N3GValue n3g_str_concat4(N3GValue a,N3GValue b,N3GValue c,N3GValue d){
    const N3GValue parts[4]={a,b,c,d};
    return n3g_concat_parts(4,parts);
}
static inline N3GValue n3g_str_concat5(N3GValue a,N3GValue b,N3GValue c,N3GValue d,N3GValue e){
    const N3GValue parts[5]={a,b,c,d,e};
    return n3g_concat_parts(5,parts);
}
static inline N3GValue n3g_str_concat6(N3GValue a,N3GValue b,N3GValue c,N3GValue d,N3GValue e,N3GValue f){
    const N3GValue parts[6]={a,b,c,d,e,f};
    return n3g_concat_parts(6,parts);
}
static inline N3GValue n3g_str_concat7(N3GValue a,N3GValue b,N3GValue c,N3GValue d,N3GValue e,N3GValue f,N3GValue g){
    const N3GValue parts[7]={a,b,c,d,e,f,g};
    return n3g_concat_parts(7,parts);
}
static inline N3GValue n3g_str_concat8(N3GValue a,N3GValue b,N3GValue c,N3GValue d,N3GValue e,N3GValue f,N3GValue g,N3GValue h){
    const N3GValue parts[8]={a,b,c,d,e,f,g,h};
    return n3g_concat_parts(8,parts);
}
static inline int n3g_str_cmp(N3GValue a,N3GValue b){
    if(a.kind!=N3G_STRING||b.kind!=N3G_STRING){
        /* Same error the boxed comparison raises. */
        (void)n3g_number(a);(void)n3g_number(b);
        n3g_error("expected a number");
    }
    if(a.as.str==b.as.str)return 0;
    {size_t la=n3g_str_len_c(a.as.str),lb=n3g_str_len_c(b.as.str);
     int c=memcmp(n3g_str_flat_c(a.as.str),n3g_str_flat_c(b.as.str),la<lb?la:lb);
     return c?c:(la<lb?-1:la>lb?1:0);}
}
static inline int n3g_str_equal(N3GValue a,N3GValue b){
    if(a.kind!=N3G_STRING||b.kind!=N3G_STRING)
        return n3g_equal(a,b);
    if(a.as.str==b.as.str)return 1;
    size_t n=n3g_str_len_c(a.as.str);
    if(n!=n3g_str_len_c(b.as.str))return 0;
    /* Hash pre-check only when both hashes are already cached
       (map keys): computing them here scanned both strings in
       full before memcmp scanned them again, and memcmp alone
       early-exits on the first differing byte. */
    uint32_t ha=n3g_str_head(a.as.str)->hash;
    uint32_t hb=n3g_str_head(b.as.str)->hash;
    if(ha!=N3G_STR_MAGIC&&hb!=N3G_STR_MAGIC&&ha!=hb)return 0;
    return !memcmp(n3g_str_flat_c(a.as.str),
                   n3g_str_flat_c(b.as.str),n);
}
N3G_COLD N3GValue n3g_b_print(int argc,...){
    va_list va;
#if defined(NOD3_PACK_THREAD)
    n3g_mutex_lock(&n3g_print_mutex);n3g_print_lock_depth++;
#endif
    if(n3g_agent_on){
        va_start(va,argc);long long bytes=1;
        for(int i=0;i<argc;++i){char* t=n3g_text(va_arg(va,N3GValue));
            bytes+=(long long)strlen(t)+(i?1:0);}
        va_end(va);n3g_agent_charge_output(bytes);
    }
    va_start(va,argc);
    for(int i=0;i<argc;++i){if(i)putchar(' ');n3g_printvalue(va_arg(va,N3GValue));}
    va_end(va);putchar('\n');
#if defined(NOD3_PACK_THREAD)
    fflush(stdout);
    n3g_print_lock_depth--;n3g_mutex_unlock(&n3g_print_mutex);
#endif
    return n3g_nil();
}
N3G_COLD N3GValue n3g_b_list(int argc,...){
    N3GValue l=n3g_list_cap(argc>0?(size_t)argc:0);va_list va;
    va_start(va,argc);
    for(int i=0;i<argc;++i)l.as.list->data[i]=va_arg(va,N3GValue);
    va_end(va);l.as.list->len=argc>0?(size_t)argc:0;return l;
}
N3G_COLD N3GValue n3g_builtin_inner(const char* name,int argc,...) {
    if(argc<0||argc>128)n3g_error("invalid builtin arity");
    N3GValue args[128];va_list va;va_start(va,argc);for(int i=0;i<argc;++i)args[i]=va_arg(va,N3GValue);va_end(va);
    if(!strcmp(name,"gc")) {if(argc!=0)n3g_error("gc arity");
#if defined(NOD3_PACK_THREAD)
    /* Paused while a worker is alive (docs/thread.md): defined no-op. */
    if(n3g_thread_gc_paused())return n3g_num(0);
#endif
    return n3g_num((double)n3g_gc_collect());}
    if(!strcmp(name,"memory_used")){if(argc!=0)n3g_error("memory_used arity");
    return n3g_num((double)n3g_total_allocation_snapshot());
    }
    if(!strcmp(name,"args")) {if(argc!=0)n3g_error("args arity");
#if defined(NOD3_PACK_THREAD)
    /* Copy per call in thread programs: the shared list would be
     * mutable shared heap across threads (declared in docs/thread.md). */
    return n3g_thread_args_copy(n3g_program_args);
#else
    return n3g_program_args;
#endif
    }
    /* M9 system builtins. A nil path here means __cap_check denied it
     * (outside declared capability roots). */
    if(!strcmp(name,"try_list_dir")) {if(argc!=1)n3g_error("try_list_dir arity");if(args[0].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");return n3g_try_list_dir(n3g_string(args[0]));}
    if(!strcmp(name,"try_mkdir")) {if(argc!=1)n3g_error("try_mkdir arity");if(args[0].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");return n3g_try_mkdir(n3g_string(args[0]));}
    if(!strcmp(name,"try_remove_dir")) {if(argc!=1)n3g_error("try_remove_dir arity");if(args[0].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");return n3g_try_remove_dir(n3g_string(args[0]));}
    if(!strcmp(name,"try_remove_file")) {if(argc!=1)n3g_error("try_remove_file arity");if(args[0].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");return n3g_try_remove_file(n3g_string(args[0]));}
    if(!strcmp(name,"try_rename")) {if(argc!=2)n3g_error("try_rename arity");if(args[0].kind==N3G_NIL||args[1].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");return n3g_try_rename(n3g_string(args[0]),n3g_string(args[1]));}
    if(!strcmp(name,"try_stat")) {if(argc!=1)n3g_error("try_stat arity");if(args[0].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");return n3g_try_stat(n3g_string(args[0]));}
    if(!strcmp(name,"try_set_env")) {if(argc!=2)n3g_error("try_set_env arity");
    #if defined(NOD3_PACK_THREAD)
    if(n3g_in_worker||n3g_thread_gc_paused())return n3g_io_result(0,n3g_nil(),"thread_unsafe_builtin");
#endif
    return n3g_try_set_env(n3g_string(args[0]),n3g_string(args[1]));}
    if(!strcmp(name,"try_cwd")) {if(argc!=0)n3g_error("try_cwd arity");
    return n3g_try_cwd();}
    if(!strcmp(name,"now_epoch")) {if(argc!=0)n3g_error("now_epoch arity");
    return n3g_b_now_epoch();}
    if(!strcmp(name,"monotonic")) {if(argc!=0)n3g_error("monotonic arity");
    return n3g_b_monotonic();}
    if(!strcmp(name,"sleep_ms")) {if(argc!=1)n3g_error("sleep_ms arity");n3g_sleep_ms(n3g_number(args[0]));return n3g_nil();}
    if(!strcmp(name,"getpid")) {if(argc!=0)n3g_error("getpid arity");
#if defined(_WIN32)
        return n3g_num((double)_getpid());
#elif defined(__wasi__)
        return n3g_num(1); /* WASI has no pid; declared in docs/TARGETS.md */
#else
        return n3g_num((double)getpid());
#endif
    }
    if(!strcmp(name,"try_run")) {if(argc!=2)n3g_error("try_run arity");
    #if defined(NOD3_PACK_THREAD)
    if(n3g_in_worker||n3g_thread_gc_paused())return n3g_io_result(0,n3g_nil(),"thread_unsafe_builtin");
#endif
    return n3g_try_run(args[0],n3g_number(args[1]));}
    if(!strcmp(name,"try_tcp_connect")) {if(argc!=3)n3g_error("try_tcp_connect arity");
    #if defined(NOD3_PACK_THREAD)
    if(n3g_in_worker)return n3g_io_result(0,n3g_nil(),"thread_unsafe_builtin");
#endif
    return n3g_try_tcp_connect(n3g_string(args[0]),args[1],args[2]);}
    if(!strcmp(name,"try_tcp_send")) {if(argc!=3)n3g_error("try_tcp_send arity");
    #if defined(NOD3_PACK_THREAD)
    if(n3g_in_worker)return n3g_io_result(0,n3g_nil(),"thread_unsafe_builtin");
#endif
    return n3g_try_tcp_send(args[0],n3g_string(args[1]),args[2]);}
    if(!strcmp(name,"try_tcp_recv")) {if(argc!=3)n3g_error("try_tcp_recv arity");
    #if defined(NOD3_PACK_THREAD)
    if(n3g_in_worker)return n3g_io_result(0,n3g_nil(),"thread_unsafe_builtin");
#endif
    return n3g_try_tcp_recv(args[0],args[1],args[2]);}
    if(!strcmp(name,"try_tcp_send_bytes")) {if(argc!=3)n3g_error("try_tcp_send_bytes arity");
    #if defined(NOD3_PACK_THREAD)
    if(n3g_in_worker)return n3g_io_result(0,n3g_nil(),"thread_unsafe_builtin");
#endif
    return n3g_try_tcp_send_bytes(args[0],args[1],args[2]);}
    if(!strcmp(name,"try_tcp_recv_bytes")) {if(argc!=3)n3g_error("try_tcp_recv_bytes arity");
    #if defined(NOD3_PACK_THREAD)
    if(n3g_in_worker)return n3g_io_result(0,n3g_nil(),"thread_unsafe_builtin");
#endif
    return n3g_try_tcp_recv_bytes(args[0],args[1],args[2]);}
    if(!strcmp(name,"try_tcp_close")) {if(argc!=1)n3g_error("try_tcp_close arity");
    #if defined(NOD3_PACK_THREAD)
    if(n3g_in_worker)return n3g_io_result(0,n3g_nil(),"thread_unsafe_builtin");
#endif
    return n3g_try_tcp_close(args[0]);}
    if(!strcmp(name,"try_read_bytes")) {if(argc!=1)n3g_error("try_read_bytes arity");if(args[0].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");return n3g_try_read_bytes(n3g_string(args[0]));}
    if(!strcmp(name,"try_write_bytes")) {if(argc!=2)n3g_error("try_write_bytes arity");if(args[0].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");return n3g_try_write_bytes(n3g_string(args[0]),args[1]);}
    if(!strcmp(name,"try_tcp_listen")) {if(argc!=2)n3g_error("try_tcp_listen arity");
    #if defined(NOD3_PACK_THREAD)
    if(n3g_in_worker)return n3g_io_result(0,n3g_nil(),"thread_unsafe_builtin");
#endif
    return n3g_try_tcp_listen(n3g_string(args[0]),args[1]);}
    if(!strcmp(name,"try_tcp_accept")) {if(argc!=2)n3g_error("try_tcp_accept arity");
    #if defined(NOD3_PACK_THREAD)
    if(n3g_in_worker)return n3g_io_result(0,n3g_nil(),"thread_unsafe_builtin");
#endif
    return n3g_try_tcp_accept(args[0],args[1]);}
    /* M14 capability packs + event readiness (General only; PE64
       rejects these names at compile time, declared divergence). */
    if(!strcmp(name,"try_poll")) {if(argc!=2)n3g_error("try_poll arity");
    #if defined(NOD3_PACK_THREAD)
    if(n3g_in_worker)return n3g_io_result(0,n3g_nil(),"thread_unsafe_builtin");
#endif
    return n3g_try_poll(args[0],args[1]);}
    if(!strcmp(name,"try_https_request")) {if(argc!=7)n3g_error("try_https_request arity");
    N3G_PACK_WORKER_GUARD();
    if(!n3g_agent_host_ok(n3g_string(args[1])))
        return n3g_io_result(0,n3g_nil(),"capability_denied");
    /* ca_file cap check (kind 2) denies by nil, like path args. */
    if(args[6].kind==N3G_NIL)
        return n3g_io_result(0,n3g_nil(),"capability_denied");
    return n3g_try_https_request(n3g_string(args[0]),n3g_string(args[1]),args[2],n3g_string(args[3]),n3g_string(args[4]),args[5],n3g_string(args[6]));}
    if(!strcmp(name,"try_sqlite_available")) {if(argc!=0)n3g_error("try_sqlite_available arity");
    /* Bool return, no result map to carry the error: a worker gets
     * the runtime error instead (join: worker_error:
     * thread_unsafe_builtin), like exit/read_stdin in a worker. */
#if defined(NOD3_PACK_THREAD)
    if(n3g_in_worker)n3g_error("thread_unsafe_builtin");
#endif
    return n3g_bool(n3g_sqlite_available());}
    if(!strcmp(name,"try_sqlite_open")) {if(argc!=1)n3g_error("try_sqlite_open arity");N3G_PACK_WORKER_GUARD();if(args[0].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");return n3g_try_sqlite_open(n3g_string(args[0]));}
    if(!strcmp(name,"try_sqlite_exec")) {if(argc!=3)n3g_error("try_sqlite_exec arity");N3G_PACK_WORKER_GUARD();
    return n3g_try_sqlite_exec(args[0],n3g_string(args[1]),args[2]);}
    if(!strcmp(name,"try_sqlite_query")) {if(argc!=3)n3g_error("try_sqlite_query arity");N3G_PACK_WORKER_GUARD();
    return n3g_try_sqlite_query(args[0],n3g_string(args[1]),args[2]);}
    if(!strcmp(name,"try_sqlite_close")) {if(argc!=1)n3g_error("try_sqlite_close arity");N3G_PACK_WORKER_GUARD();
    return n3g_try_sqlite_close(args[0]);}
    if(!strcmp(name,"try_gfx_open")) {if(argc!=4)n3g_error("try_gfx_open arity");N3G_PACK_WORKER_GUARD();
    return n3g_try_gfx_open(args[0],args[1],n3g_string(args[2]),n3g_string(args[3]));}
    if(!strcmp(name,"try_gfx_draw")) {if(argc!=2)n3g_error("try_gfx_draw arity");N3G_PACK_WORKER_GUARD();
    return n3g_try_gfx_draw(args[0],args[1]);}
    if(!strcmp(name,"try_gfx_present")) {if(argc!=1)n3g_error("try_gfx_present arity");N3G_PACK_WORKER_GUARD();
    return n3g_try_gfx_present(args[0]);}
    if(!strcmp(name,"try_gfx_save")) {if(argc!=3)n3g_error("try_gfx_save arity");N3G_PACK_WORKER_GUARD();if(args[1].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");return n3g_try_gfx_save(args[0],n3g_string(args[1]),n3g_string(args[2]));}
    if(!strcmp(name,"try_gfx_close")) {if(argc!=1)n3g_error("try_gfx_close arity");N3G_PACK_WORKER_GUARD();
    return n3g_try_gfx_close(args[0]);}
    if(!strcmp(name,"try_gfx_clipboard")) {if(argc!=3)n3g_error("try_gfx_clipboard arity");N3G_PACK_WORKER_GUARD();
    return n3g_try_gfx_clipboard(args[0],n3g_string(args[1]),n3g_string(args[2]));}
    if(!strcmp(name,"try_arr_create")) {if(argc!=3)n3g_error("try_arr_create arity");N3G_PACK_WORKER_GUARD();
    return n3g_try_arr_create(args[0],args[1],args[2]);}
    if(!strcmp(name,"try_arr_op")) {if(argc!=4)n3g_error("try_arr_op arity");N3G_PACK_WORKER_GUARD();
    return n3g_try_arr_op(n3g_string(args[0]),args[1],args[2],args[3]);}
    if(!strcmp(name,"try_arr_stats")) {if(argc!=2)n3g_error("try_arr_stats arity");N3G_PACK_WORKER_GUARD();
    return n3g_try_arr_stats(n3g_string(args[0]),args[1]);}
    if(!strcmp(name,"try_arr_shape")) {if(argc!=1)n3g_error("try_arr_shape arity");N3G_PACK_WORKER_GUARD();
    return n3g_try_arr_shape(args[0]);}
    if(!strcmp(name,"try_arr_get")) {if(argc!=1)n3g_error("try_arr_get arity");N3G_PACK_WORKER_GUARD();
    return n3g_try_arr_get(args[0]);}
    if(!strcmp(name,"try_arr_close")) {if(argc!=1)n3g_error("try_arr_close arity");N3G_PACK_WORKER_GUARD();
    return n3g_try_arr_close(args[0]);}
    if(!strcmp(name,"try_thread_spawn")){if(argc!=2)n3g_error("try_thread_spawn arity");
    return n3g_try_thread_spawn(args[0],args[1]);}
    if(!strcmp(name,"try_thread_join")){if(argc!=2)n3g_error("try_thread_join arity");
    return n3g_try_thread_join(args[0],args[1]);}
    if(!strcmp(name,"try_thread_cancel")){if(argc!=1)n3g_error("try_thread_cancel arity");
    return n3g_try_thread_cancel(args[0]);}
    if(!strcmp(name,"try_thread_channel")){if(argc!=1)n3g_error("try_thread_channel arity");
    return n3g_try_thread_channel(args[0]);}
    if(!strcmp(name,"try_thread_send")){if(argc!=3)n3g_error("try_thread_send arity");
    return n3g_try_thread_send(args[0],args[1],args[2]);}
    if(!strcmp(name,"try_thread_recv")){if(argc!=2)n3g_error("try_thread_recv arity");
    return n3g_try_thread_recv(args[0],args[1]);}
    if(!strcmp(name,"try_thread_close")){if(argc!=1)n3g_error("try_thread_close arity");
    return n3g_try_thread_close(args[0]);}
    if(!strcmp(name,"exit")) {if(argc!=1)n3g_error("exit arity");
#if defined(NOD3_PACK_THREAD)
    if(n3g_in_worker)n3g_error("exit is not available in a worker thread");
#endif
double code=n3g_number(args[0]);if(floor(code)!=code||code<0||code>255)n3g_error("exit expects an integer in 0..255");fflush(stdout);exit((int)code);}
    if(!strcmp(name,"try_claim_file_lock")) {if(argc!=2)n3g_error("try_claim_file_lock arity");
#if defined(NOD3_PACK_THREAD)
    if(n3g_in_worker)return n3g_io_result(0,n3g_nil(),"thread_unsafe_builtin");
#endif
    if(args[0].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");
    double ms=n3g_number(args[1]);if(floor(ms)!=ms||ms<0||ms>5000)return n3g_io_result(0,n3g_nil(),"invalid_timeout");return n3g_try_claim_file_lock(n3g_string(args[0]),(int)ms);}
    if(!strcmp(name,"try_parse_int")) {if(argc!=1)n3g_error("try_parse_int arity");
    return n3g_try_parse_int(n3g_string(args[0]));}
    if(!strcmp(name,"try_write_text_atomic")) {if(argc!=2)n3g_error("try_write_text_atomic arity");if(args[0].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");return n3g_try_write_text_atomic(n3g_string(args[0]),n3g_string(args[1]));}
    if(!strcmp(name,"file_exists")) {if(argc!=1)n3g_error("file_exists arity");if(args[0].kind==N3G_NIL)return n3g_bool(0);FILE* f=n3g_fopen(n3g_string(args[0]),"rb");if(!f)return n3g_bool(0);fclose(f);return n3g_bool(1);}
    if(!strcmp(name,"env")) {if(argc!=1)n3g_error("env arity");const char* v=getenv(n3g_string(args[0]));return v?n3g_str(n3g_copy(v)):n3g_nil();}
    if(!strcmp(name,"append_text")) {if(argc!=2)n3g_error("append_text arity");if(args[0].kind==N3G_NIL)n3g_error("capability denied: path outside declared roots");FILE* f=n3g_fopen(n3g_string(args[0]),"ab");if(!f)n3g_error("append open failed");const char* s=n3g_string(args[1]);size_t n=strlen(s),done=fwrite(s,1,n,f);int closed=fclose(f);if(done!=n||closed)n3g_error("append write failed");
    return n3g_num((double)n);}
    if(!strcmp(name,"read_stdin")) {if(argc!=0)n3g_error("read_stdin arity");
#if defined(NOD3_PACK_THREAD)
    if(n3g_in_worker)n3g_error("read_stdin is not available in a worker thread");
#endif
size_t cap=1024*1024;char* s=n3g_str_alloc(cap);size_t i=0;int c;
        while((c=fgetc(stdin))!=EOF){if(i==cap)n3g_error("stdin exceeds 1 MiB");if(c==0)n3g_error("binary stdin not supported");s[i++]=(char)c;}s[i]=0;n3g_str_head(s)->len=(uint32_t)i;return n3g_str_wrap(s);}
    if(!strcmp(name,"print")) {
#if defined(NOD3_PACK_THREAD)
    n3g_mutex_lock(&n3g_print_mutex);n3g_print_lock_depth++;
#endif
    if(n3g_agent_on){long long bytes=1;
        for(int i=0;i<argc;++i){char* t=n3g_text(args[i]);
            bytes+=(long long)strlen(t)+(i?1:0);}
        n3g_agent_charge_output(bytes);}
        for(int i=0;i<argc;++i){if(i)putchar(' ');n3g_printvalue(args[i]);}putchar('\n');
#if defined(NOD3_PACK_THREAD)
        fflush(stdout);
        n3g_print_lock_depth--;n3g_mutex_unlock(&n3g_print_mutex);
#endif
        return n3g_nil();}
    if(!strcmp(name,"str")) {if(argc!=1)n3g_error("str arity");
    return n3g_b_str(args[0]);}
    if(!strcmp(name,"type")) {if(argc!=1)n3g_error("type arity");
    return n3g_b_type(args[0]);}
    if(!strcmp(name,"list")) {N3GValue l=n3g_list_cap((size_t)argc);for(int i=0;i<argc;++i)n3g_push(l,args[i]);return l;}
    if(!strcmp(name,"map")) {if(argc!=0)n3g_error("map arity");
    return n3g_map();}
    if(!strcmp(name,"push")) {if(argc!=2)n3g_error("push arity");n3g_push(args[0],args[1]);return args[0];}
    if(!strcmp(name,"get")) {if(argc!=2)n3g_error("get arity");
    return n3g_get(args[0],args[1]);}
    if(!strcmp(name,"set")) {if(argc!=3)n3g_error("set arity");n3g_set(args[0],args[1],args[2]);return args[0];}
    if(!strcmp(name,"len")) {if(argc!=1)n3g_error("len arity");
        if(args[0].kind==N3G_LIST)return n3g_num((double)args[0].as.list->len);
        if(args[0].kind==N3G_MAP)return n3g_num((double)args[0].as.map->len);
        if(args[0].kind==N3G_STRING)return n3g_num((double)n3g_str_len_c(args[0].as.str));
        n3g_error("len requires str/list/map");}
    if(!strcmp(name,"has")) {if(argc!=2 || args[0].kind!=N3G_MAP)n3g_error("has requires map and key");return n3g_bool(n3g_map_find(args[0].as.map,n3g_string(args[1]))>=0);}
    if(!strcmp(name,"assert")) {if(argc!=1 && argc!=2)n3g_error("assert arity");if(!n3g_truth(args[0]))n3g_error(argc==2?n3g_string(args[1]):"assertion failed");return n3g_nil();}
    if(!strcmp(name,"try_read_text")){
        if(argc!=1)n3g_error("try_read_text arity");
        if(args[0].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");
        const char* file=n3g_string(args[0]);
        FILE* f=n3g_fopen(file,"rb");
        if(!f)return n3g_io_result(0,n3g_nil(),errno==ENOENT?"not_found":"open_failed");
        if(fseek(f,0,SEEK_END)!=0){fclose(f);return n3g_io_result(0,n3g_nil(),"seek_failed");}
        long len=ftell(f);
        if(len<0){fclose(f);return n3g_io_result(0,n3g_nil(),"seek_failed");}
        if(len>4*1024*1024){fclose(f);return n3g_io_result(0,n3g_nil(),"too_large");}
        /* Preserve the fallible-I/O contract when the data cannot fit in
         * the managed heap. Reserve space for the structured error map.
         * Locked snapshot: workers charge the total under the
         * allocator lock, an unlocked read races them. */
        const size_t total=n3g_total_allocation_snapshot();
        const size_t available=total<=N3G_MAX_ALLOC?
            N3G_MAX_ALLOC-total:0u;
        const size_t reserve=2048u;
        if((size_t)len+1u>available || available<reserve ||
           (size_t)len+1u>available-reserve){
            fclose(f);return n3g_io_result(0,n3g_nil(),"memory_budget");
        }
        if(fseek(f,0,SEEK_SET)!=0){fclose(f);return n3g_io_result(0,n3g_nil(),"seek_failed");}
        char* text=n3g_str_alloc((size_t)len);
        size_t got=fread(text,1,(size_t)len,f);int read_error=ferror(f);
        int closed=fclose(f);
        if(got!=(size_t)len||read_error||closed)return n3g_io_result(0,n3g_nil(),"read_failed");
        if(memchr(text,'\0',got))return n3g_io_result(0,n3g_nil(),"binary_unsupported");
        return n3g_io_result(1,n3g_str_wrap(text),NULL);
    }
    if(!strcmp(name,"try_write_text")){
        if(argc!=2)n3g_error("try_write_text arity");
        if(args[0].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");
        const char* file=n3g_string(args[0]),*text=n3g_string(args[1]);
        FILE* f=n3g_fopen(file,"wb");
        if(!f)return n3g_io_result(0,n3g_nil(),"open_failed");
        size_t len=strlen(text),written=fwrite(text,1,len,f);
        int closed=fclose(f);
        if(written!=len||closed)return n3g_io_result(0,n3g_nil(),"write_failed");
        return n3g_io_result(1,n3g_num((double)len),NULL);
    }
    if(!strcmp(name,"read_text")) {if(argc!=1)n3g_error("read_text arity");if(args[0].kind==N3G_NIL)n3g_error("capability denied: path outside declared roots");const char* f=n3g_string(args[0]);FILE* p=n3g_fopen(f,"rb");if(!p)n3g_error("cannot open file for reading");
        if(fseek(p,0,SEEK_END)!=0){fclose(p);n3g_error("file seek failed");}long len=ftell(p);if(len<0 || len>4*1024*1024){fclose(p);n3g_error("read_text max 4MB");}rewind(p);char* s=n3g_str_alloc((size_t)len);size_t got=fread(s,1,(size_t)len,p);fclose(p);if(got!=(size_t)len)n3g_error("file read failed");if(memchr(s,'\0',got))n3g_error("binary file: zero byte");return n3g_str_wrap(s);}
    if(!strcmp(name,"write_text")) {if(argc!=2)n3g_error("write_text arity");if(args[0].kind==N3G_NIL)n3g_error("capability denied: path outside declared roots");const char* file=n3g_string(args[0]),*s=n3g_string(args[1]);FILE* p=n3g_fopen(file,"wb");if(!p)n3g_error("cannot open file for writing");size_t n=strlen(s),written=fwrite(s,1,n,p);int e=fclose(p);if(written!=n||e)n3g_error("file write failed");
    return n3g_num((double)n);}
    if(!strcmp(name,"split")) {if(argc!=2)n3g_error("split arity");
    return n3g_b_split(args[0],args[1]);}
    if(!strcmp(name,"join")) {if(argc!=2)n3g_error("join requires list,separator");
    return n3g_b_join(args[0],args[1]);}
    if(!strcmp(name,"lower")) {if(argc!=1)n3g_error("lower arity");
    return n3g_b_lower(args[0]);}
    if(!strcmp(name,"contains")) {if(argc!=2)n3g_error("contains arity");
    return n3g_bool(strstr(n3g_string(args[0]),n3g_string(args[1]))!=NULL);}
    if(!strcmp(name,"slice")) {if(argc!=3)n3g_error("slice arity");
    return n3g_b_slice(args[0],args[1],args[2]);}
    if(!strcmp(name,"keys")) {if(argc!=1)n3g_error("keys requires map");
    return n3g_b_keys(args[0]);}
    if(!strcmp(name,"range")) {if(argc!=2)n3g_error("range arity");
    return n3g_b_range(args[0],args[1]);}
    if(!strcmp(name,"sqrt")) {if(argc!=1)n3g_error("sqrt arity");double x=n3g_number(args[0]);if(x<0)n3g_error("sqrt negative");
    return n3g_num(sqrt(x));}
    if(!strcmp(name,"abs")) {if(argc!=1)n3g_error("abs arity");
    return n3g_num(fabs(n3g_number(args[0])));}
    if(!strcmp(name,"floor")) {if(argc!=1)n3g_error("floor arity");
    return n3g_num(floor(n3g_number(args[0])));}
    if(!strcmp(name,"ceil")) {if(argc!=1)n3g_error("ceil arity");
    return n3g_num(ceil(n3g_number(args[0])));}
    /* M13 numeric builtins. Domain contract, identical on IR79 (x87
       emit in nod3_ir60_native_math.h): out-of-domain is a runtime
       error (exit 2), never a silent inf/nan -- same rule as
       division by zero and n3g_num's non-finite rejection.
       sin/cos/tan |x|<=1e7 (native x87 argument reduction accuracy
       bound, declared); asin/acos |x|<=1; log/log10 x>0; exp/sinh/
       cosh overflow is an error, underflow is 0; tanh saturates to
       +-1; pow: 0^0=1, 0^negative and negative^non-integer are
       errors, overflow is an error, underflow is 0. Last-ulp
       results may differ from the native x87 path (declared
       divergence in docs/TARGETS.md); round before comparing. */
    if(!strcmp(name,"sin")||!strcmp(name,"cos")||!strcmp(name,"tan")) {
        if(argc!=1)n3g_error("trig arity");
        double x=n3g_number(args[0]);
        if(fabs(x)>1e7)n3g_error("trig argument too large");
        return n3g_num(!strcmp(name,"sin")?sin(x):!strcmp(name,"cos")?cos(x):tan(x));
    }
    if(!strcmp(name,"asin")||!strcmp(name,"acos")) {
        if(argc!=1)n3g_error("inverse trig arity");
        double x=n3g_number(args[0]);
        if(x<-1||x>1)n3g_error("asin/acos domain: |x|<=1");
        return n3g_num(!strcmp(name,"asin")?asin(x):acos(x));
    }
    if(!strcmp(name,"atan")) {if(argc!=1)n3g_error("atan arity");
    return n3g_num(atan(n3g_number(args[0])));}
    if(!strcmp(name,"atan2")) {if(argc!=2)n3g_error("atan2 arity");
    return n3g_num(atan2(n3g_number(args[0]),n3g_number(args[1])));}
    if(!strcmp(name,"sinh")||!strcmp(name,"cosh")||!strcmp(name,"tanh")) {
        if(argc!=1)n3g_error("hyperbolic arity");
        double x=n3g_number(args[0]);
        double r=!strcmp(name,"sinh")?sinh(x):!strcmp(name,"cosh")?cosh(x):tanh(x);
        if(!isfinite(r))n3g_error("hyperbolic overflow");
        return n3g_num(r);
    }
    if(!strcmp(name,"log")||!strcmp(name,"log10")) {
        if(argc!=1)n3g_error("log arity");
        double x=n3g_number(args[0]);
        if(x<=0)n3g_error("log of non-positive");
        return n3g_num(!strcmp(name,"log")?log(x):log10(x));
    }
    if(!strcmp(name,"exp")) {
        if(argc!=1)n3g_error("exp arity");
        double r=exp(n3g_number(args[0]));
        if(!isfinite(r))n3g_error("exp overflow");
        return n3g_num(r);
    }
    if(!strcmp(name,"pow")) {
        if(argc!=2)n3g_error("pow arity");
        double x=n3g_number(args[0]),y=n3g_number(args[1]);
        if(y==0)return n3g_num(1);
        if(x==0){if(y<0)n3g_error("pow: zero to negative power");
    return n3g_num(0);}
        if(x<0&&floor(y)!=y)n3g_error("pow: negative base, non-integer exponent");
        double r=pow(x,y);
        if(!isfinite(r))n3g_error("pow overflow");
        return n3g_num(r);
    }
    n3g_error("unknown builtin");
}

/* Audit wrapper: effect builtins are recorded with their outcome.
 * Pure computation is not an effect and is not recorded. */
static int n3g_agent_is_effect(const char* name){
    static const char* effects[]={
      "read_text","write_text","append_text","try_read_text",
      "try_write_text","try_write_text_atomic","try_read_bytes",
      "try_write_bytes","file_exists","try_list_dir","try_mkdir",
      "try_remove_dir","try_remove_file","try_rename","try_stat",
      "try_claim_file_lock","env","try_set_env","try_cwd","read_stdin",
      "try_run","getpid","try_tcp_connect","try_tcp_send",
      "try_tcp_recv","try_tcp_close","try_tcp_listen","try_tcp_accept",
      "try_tcp_send_bytes","try_tcp_recv_bytes",
      "try_https_request","try_poll","try_gfx_open","try_gfx_draw","try_gfx_present","try_gfx_save","try_gfx_close","try_gfx_clipboard","try_sqlite_open","try_sqlite_exec",
      "try_sqlite_query","try_sqlite_close","exit",NULL};
    for(int i=0;effects[i];++i)if(!strcmp(name,effects[i]))return 1;
    return 0;
}
N3G_COLD N3GValue n3g_builtin(const char* name,int argc,...){
    N3GValue args[128];
    va_list va;va_start(va,argc);
    for(int i=0;i<argc&&i<128;++i)args[i]=va_arg(va,N3GValue);
    va_end(va);
    /* No effect starts after the deadline, even inside one huge
     * builtin sequence between statement ticks. */
    if(n3g_agent_on&&n3g_agent_is_effect(name)&&
       n3g_agent_now()>n3g_agent_deadline)
        n3g_agent_budget_error("time_ms");
    int audit=n3g_agent_on&&n3g_agent_audit&&n3g_agent_is_effect(name);
    N3GValue result;
    switch(argc){
    case 0:result=n3g_builtin_inner(name,0);break;
    case 1:result=n3g_builtin_inner(name,1,args[0]);break;
    case 2:result=n3g_builtin_inner(name,2,args[0],args[1]);break;
    case 3:result=n3g_builtin_inner(name,3,args[0],args[1],args[2]);break;
    case 4:result=n3g_builtin_inner(name,4,args[0],args[1],args[2],args[3]);break;
    case 5:result=n3g_builtin_inner(name,5,args[0],args[1],args[2],args[3],args[4]);break;
    case 6:result=n3g_builtin_inner(name,6,args[0],args[1],args[2],args[3],args[4],args[5]);break;
    case 7:result=n3g_builtin_inner(name,7,args[0],args[1],args[2],args[3],args[4],args[5],args[6]);break;
    default:{
        /* print/list with many args: replay through a bounded path */
        if(!strcmp(name,"print")){
            if(n3g_agent_on){long long bytes=1;
                for(int i=0;i<argc;++i){char* t=n3g_text(args[i]);
                    bytes+=(long long)strlen(t)+(i?1:0);}
                n3g_agent_charge_output(bytes);}
            for(int i=0;i<argc;++i){if(i)putchar(' ');n3g_printvalue(args[i]);}
            putchar('\n');return n3g_nil();
        }
        if(!strcmp(name,"list")){
            N3GValue l=n3g_list();
            for(int i=0;i<argc;++i)n3g_push(l,args[i]);
            return l;
        }
        n3g_error("invalid builtin arity");
    }
    }
    if(audit){
        const char* target="";
        if(argc>0&&args[0].kind==N3G_STRING)target=n3g_str_flat_c(args[0].as.str);
        else if(argc>0&&args[0].kind==N3G_LIST&&args[0].as.list->len>0&&
                args[0].as.list->data[0].kind==N3G_STRING)
            target=n3g_str_flat_c(args[0].as.list->data[0].as.str);
        int ok=-1;const char* error=NULL;
        if(result.kind==N3G_MAP){
            for(size_t i=0;i<result.as.map->len;++i){
                if(!strcmp(n3g_str_flat_c(result.as.map->keys[i]),"ok")&&
                   result.as.map->values[i].kind==N3G_BOOLEAN)
                    ok=result.as.map->values[i].as.boolean;
                if(!strcmp(n3g_str_flat_c(result.as.map->keys[i]),"error")&&
                   result.as.map->values[i].kind==N3G_STRING)
                    error=n3g_str_flat_c(result.as.map->values[i].as.str);
            }
        }
        fprintf(n3g_agent_audit,"{\"seq\":%lld,\"op\":",++n3g_agent_seq);
        n3g_agent_audit_json_string(n3g_agent_audit,name);
        fprintf(n3g_agent_audit,",\"target\":");
        n3g_agent_audit_json_string(n3g_agent_audit,target);
        if(ok>=0)fprintf(n3g_agent_audit,",\"ok\":%s",ok?"true":"false");
        if(error){fprintf(n3g_agent_audit,",\"error\":");
            n3g_agent_audit_json_string(n3g_agent_audit,error);}
        fprintf(n3g_agent_audit,"}\n");
        fflush(n3g_agent_audit);
    }
    return result;
}
#endif
