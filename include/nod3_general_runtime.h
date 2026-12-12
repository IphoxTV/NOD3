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
 * lock_unsupported (TARGETS.md), never a hang or a trap. */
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
typedef struct N3GMap { size_t len, cap; char** keys; N3GValue* values; } N3GMap;
typedef struct N3GRecord { const char* nominal_type; size_t len; const char** fields; const char** types; N3GValue* values; } N3GRecord;
typedef struct N3GFunction N3GFunction;
struct N3GValue { N3GKind kind; union { double number; int boolean; const char* str; N3GList* list; N3GMap* map; N3GRecord* record; N3GFunction* function; } as; };
struct N3GFunction { int id; int arity; N3GValue env; };
typedef struct N3GAlloc { void* ptr; size_t bytes; int mark; struct N3GAlloc* next; } N3GAlloc;
typedef struct N3GFrame { N3GValue *locals,*temps; size_t nl,nt; } N3GFrame;
static N3GFrame n3g_frames[256];
static N3GAlloc* n3g_allocations = NULL;
static size_t n3g_total_allocation = 0;
static int n3g_call_depth = 0;
static const char* n3g_callstack[256];
static N3GValue n3g_program_args;

N3G_COLD_NORETURN void n3g_error(const char* message) {
    fprintf(stderr, "[NOD3 runtime] %s\n", message);
    for(int i=n3g_call_depth-1;i>=0&&i>=n3g_call_depth-12;--i)
        if(i<256&&n3g_callstack[i])fprintf(stderr,"  at %s()\n",n3g_callstack[i]);
    exit(2);
}
N3G_COLD void* n3g_malloc(size_t count) {
    /* Charge allocator bookkeeping to the same managed-memory budget.
     * This is still not a precise process-RSS limit (libc overhead/GC scratch
     * are external), but tiny allocations cannot bypass the configured cap. */
    if (!count || count > N3G_MAX_ALLOC ||
        sizeof(N3GAlloc) > N3G_MAX_ALLOC - count)
        n3g_error("memory budget exceeded");
    const size_t charged = count + sizeof(N3GAlloc);
    if (n3g_total_allocation > N3G_MAX_ALLOC - charged)
        n3g_error("memory budget exceeded");
    void* p = malloc(count);
    N3GAlloc* h = (N3GAlloc*)malloc(sizeof(*h));
    if (!p || !h) { free(p); free(h); n3g_error("out of memory"); }
    h->ptr = p; h->bytes=charged; h->mark=0; h->next = n3g_allocations; n3g_allocations = h;
    n3g_total_allocation += charged; return p;
}
static inline char* n3g_copy(const char* s) { size_t n = strlen(s); char* p=(char*)n3g_malloc(n+1); memcpy(p,s,n+1); return p; }
N3G_COLD void n3g_cleanup(void) { while(n3g_allocations) { N3GAlloc* h = n3g_allocations; n3g_allocations=h->next; free(h->ptr); free(h); } n3g_total_allocation=0; }
static inline N3GValue n3g_nil(void) { N3GValue v = {0}; v.kind=N3G_NIL; return v; }
static inline N3GValue n3g_num(double d) { if(!isfinite(d)) n3g_error("non-finite numeric result"); N3GValue v=n3g_nil(); v.kind=N3G_NUMBER;v.as.number=d;return v; }
static inline N3GValue n3g_bool(int b) { N3GValue v=n3g_nil();v.kind=N3G_BOOLEAN;v.as.boolean=!!b;return v; }
static inline N3GValue n3g_str(const char* s) { N3GValue v=n3g_nil();v.kind=N3G_STRING;v.as.str=s;return v; }
static inline N3GValue n3g_list(void) { N3GValue v=n3g_nil();v.kind=N3G_LIST;v.as.list=(N3GList*)n3g_malloc(sizeof(N3GList));memset(v.as.list,0,sizeof(N3GList));return v; }
static inline N3GValue n3g_map(void) { N3GValue v=n3g_nil();v.kind=N3G_MAP;v.as.map=(N3GMap*)n3g_malloc(sizeof(N3GMap));memset(v.as.map,0,sizeof(N3GMap));return v; }
static inline double n3g_number(N3GValue a) { if(a.kind != N3G_NUMBER) n3g_error("expected a number");return a.as.number; }
static inline const char* n3g_string(N3GValue a) { if(a.kind != N3G_STRING) n3g_error("expected a string");return a.as.str; }
static inline int n3g_truth(N3GValue a) { if(a.kind!=N3G_BOOLEAN)n3g_error("condition must be bool");return a.as.boolean; }
static inline size_t n3g_index(N3GValue a) {
    double n=n3g_number(a); if(n<0 || n>10000000 || floor(n)!=n) n3g_error("invalid index");return (size_t)n;
}
static inline void n3g_enter(const char* name){
    if(n3g_call_depth>=256)n3g_error("recursion depth exceeded");
    n3g_frames[n3g_call_depth]=(N3GFrame){0};
    n3g_callstack[n3g_call_depth++]=name;
}
/* GP04: automatic tracing is performed only at generated statement/loop
 * boundaries, after transient expression roots have been reset. Never trigger
 * collection inside n3g_malloc: an in-flight value might not be rooted yet. */
static size_t n3g_gc_collect(void);
#ifndef N3G_AUTOGC_THRESHOLD
#define N3G_AUTOGC_THRESHOLD (N3G_MAX_ALLOC / 2u)
#endif
static size_t n3g_next_autogc = N3G_AUTOGC_THRESHOLD;
static inline void n3g_tmps_reset(N3GValue* values,size_t n){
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
        size_t gap=live/4u;
        size_t minimum=N3G_MAX_ALLOC/128u;
        if(minimum<4096u)minimum=4096u;
        if(gap<minimum)gap=minimum;
        size_t ceiling=N3G_MAX_ALLOC-(N3G_MAX_ALLOC/16u);
        size_t next=(live>=ceiling)?N3G_MAX_ALLOC:
            ((gap>=ceiling-live)?ceiling:live+gap);
        n3g_next_autogc=next<N3G_AUTOGC_THRESHOLD?N3G_AUTOGC_THRESHOLD:next;
    }
}
static inline void n3g_roots_register(N3GValue* locals,size_t nl,N3GValue* temps,size_t nt){
    if(n3g_call_depth<=0)n3g_error("GC roots outside function");
    n3g_frames[n3g_call_depth-1]=(N3GFrame){locals,temps,nl,nt};
}
N3G_COLD N3GValue n3g_return(N3GValue v,const char* type);
N3G_COLD N3GValue n3g_typed(N3GValue v, const char* type) {
    if(!strcmp(type,"any")) return v;
    int ok=(!strcmp(type,"num") && v.kind==N3G_NUMBER) || (!strcmp(type,"int") && v.kind==N3G_NUMBER && floor(v.as.number)==v.as.number && fabs(v.as.number)<=9007199254740991.0)
        || (!strcmp(type,"bool") && v.kind==N3G_BOOLEAN) || (!strcmp(type,"str") && v.kind==N3G_STRING)
        || (!strcmp(type,"list") && v.kind==N3G_LIST) || (!strcmp(type,"map") && v.kind==N3G_MAP)
        || (!strcmp(type,"nil") && v.kind==N3G_NIL) || (!strcmp(type,"fn") && v.kind==N3G_FUNCTION)
        || (v.kind==N3G_RECORD && !strcmp(type,v.as.record->nominal_type));
    if(!ok) {char buf[160];snprintf(buf,sizeof(buf),"type mismatch: expected %s",type);n3g_error(buf);}
    return v;
}
N3G_COLD N3GValue n3g_return(N3GValue v,const char* type){
    N3GValue result=n3g_typed(v,type);
    if(n3g_call_depth<=0)n3g_error("return outside function");
    n3g_frames[--n3g_call_depth]=(N3GFrame){0};return result;
}
/* Fast typed checks: emitted when the frontend knows the expected type
 * statically, avoiding strcmp dispatch in n3g_typed on hot paths. */
static inline N3GValue n3g_check_int(N3GValue v){
    if(v.kind!=N3G_NUMBER||floor(v.as.number)!=v.as.number||fabs(v.as.number)>9007199254740991.0)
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
static inline N3GValue n3g_return_fast(N3GValue v){
    if(n3g_call_depth<=0)n3g_error("return outside function");
    n3g_frames[--n3g_call_depth]=(N3GFrame){0};return v;
}
static inline N3GValue n3g_return_int(N3GValue v){
    return n3g_return_fast(n3g_check_int(v));
}
/* Native-signature functions (all params/return int/num/bool) return
 * unboxed; the frame pop is the same as n3g_return_fast. */
static inline double n3g_leave_double(double v){
    if(n3g_call_depth<=0)n3g_error("return outside function");
    n3g_frames[--n3g_call_depth]=(N3GFrame){0};return v;
}
static inline int n3g_leave_bool(int v){
    if(n3g_call_depth<=0)n3g_error("return outside function");
    n3g_frames[--n3g_call_depth]=(N3GFrame){0};return !!v;
}
static inline double n3g_div_fast(double x,double y){
    if(y==0)n3g_error("division by zero");
    return x/y;
}
static inline double n3g_mod_fast(double x,double y){
    if(y==0)n3g_error("modulo by zero");
    if(floor(x)!=x||floor(y)!=y)n3g_error("modulo needs integers");
    return fmod(x,y);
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
static inline N3GValue n3g_fn_id(N3GValue f,N3GValue argc){
    if(f.kind!=N3G_FUNCTION)n3g_error("call requires a function value");
    if(argc.kind!=N3G_NUMBER||(int)argc.as.number!=f.as.function->arity){
        char buf[128];snprintf(buf,sizeof(buf),
            "function arity mismatch: expected %d argument(s), got %d",
            f.as.function->arity,argc.kind==N3G_NUMBER?(int)argc.as.number:-1);
        n3g_error(buf);
    }
    /* Negative id = top-level reference; decode for dispatch. */
    return n3g_num(f.as.function->id<0?-f.as.function->id-1
                                      :f.as.function->id);
}
static inline N3GValue n3g_fn_env(N3GValue f){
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
    case N3G_BOOLEAN:fputs(v.as.boolean?"true":"false",stdout);break;case N3G_STRING:fputs(v.as.str,stdout);break;
    case N3G_LIST:printf("<list:%zu>",v.as.list->len);break;case N3G_MAP:printf("<map:%zu>",v.as.map->len);break;
    case N3G_RECORD:printf("<%s>",v.as.record->nominal_type);break;case N3G_FUNCTION:fputs("<fn>",stdout);break;}
}
N3G_COLD char* n3g_text(N3GValue v) {
    if(v.kind==N3G_STRING) return n3g_copy(v.as.str);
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
    case N3G_STRING:return strcmp(a.as.str,b.as.str)==0;case N3G_LIST:return a.as.list==b.as.list;case N3G_MAP:return a.as.map==b.as.map;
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
    if(!strcmp(op,"+") && a.kind==N3G_STRING && b.kind==N3G_STRING) {
        size_t x=strlen(a.as.str),y=strlen(b.as.str);
        if(x>SIZE_MAX-y-1)n3g_error("string size overflow");
        char* p=(char*)n3g_malloc(x+y+1);memcpy(p,a.as.str,x);memcpy(p+x,b.as.str,y+1);return n3g_str(p);
    }
    if((!strcmp(op,"<")||!strcmp(op,"<=")||!strcmp(op,">")||!strcmp(op,">="))&&a.kind==N3G_STRING&&b.kind==N3G_STRING) {
        int c=strcmp(a.as.str,b.as.str);
        return n3g_bool(!strcmp(op,"<")?c<0:!strcmp(op,"<=")?c<=0:!strcmp(op,">")?c>0:c>=0);
    }
    double x=n3g_number(a),y=n3g_number(b);
    if(!strcmp(op,"+"))return n3g_num(x+y);
    if(!strcmp(op,"-"))return n3g_num(x-y);
    if(!strcmp(op,"*"))return n3g_num(x*y);
    if(!strcmp(op,"/")) { if(y==0)n3g_error("division by zero");return n3g_num(x/y); }
    if(!strcmp(op,"%")) {if(y==0)n3g_error("modulo by zero");if(floor(x)!=x||floor(y)!=y)n3g_error("modulo needs integers");return n3g_num(fmod(x,y));}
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
static inline N3GValue n3g_get(N3GValue collection,N3GValue key) {
    if(collection.kind==N3G_LIST) {size_t i=n3g_index(key);if(i>=collection.as.list->len)n3g_error("list index out of bounds");return collection.as.list->data[i];}
    if(collection.kind==N3G_MAP) {const char* k=n3g_string(key);for(size_t i=0;i<collection.as.map->len;++i)if(!strcmp(collection.as.map->keys[i],k))return collection.as.map->values[i];return n3g_nil();}
    n3g_error("indexing requires list or map");
}
static inline void n3g_set(N3GValue collection,N3GValue key,N3GValue value) {
    if(collection.kind==N3G_LIST) {size_t i=n3g_index(key);if(i>=collection.as.list->len)n3g_error("list index out of bounds");collection.as.list->data[i]=value;return;}
    if(collection.kind==N3G_MAP) {
        const char* k=n3g_string(key);N3GMap* m=collection.as.map;
        for(size_t i=0;i<m->len;++i)if(!strcmp(m->keys[i],k)){m->values[i]=value;return;}
        if(m->len>=1000000u)n3g_error("map too large");
        if(m->len==m->cap) {size_t cap=m->cap?m->cap*2:8;if(cap>1000000u)cap=1000000u;char** ks=(char**)n3g_malloc(cap*sizeof(char*));N3GValue* vs=(N3GValue*)n3g_malloc(cap*sizeof(N3GValue));if(m->len){memcpy(ks,m->keys,m->len*sizeof(char*));memcpy(vs,m->values,m->len*sizeof(N3GValue));}m->keys=ks;m->values=vs;m->cap=cap;}
        m->keys[m->len]=n3g_copy(k);m->values[m->len]=value;m->len++;return;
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
    if(a.kind==N3G_STRING)return n3g_num((double)strlen(a.as.str));
    n3g_error("len requires str/list/map");
}
N3G_COLD N3GValue n3g_record_create(const char* nominal,int count,const char*const* names,const char*const* types,const N3GValue* values){
    if(count<1||count>24)n3g_error("invalid record constructor size");
    N3GValue v=n3g_nil();v.kind=N3G_RECORD;
    v.as.record=(N3GRecord*)n3g_malloc(sizeof(N3GRecord));
    N3GRecord* r=v.as.record;r->nominal_type=nominal;r->len=(size_t)count;
    r->fields=(const char**)n3g_malloc((size_t)count*sizeof(const char*));
    r->types=(const char**)n3g_malloc((size_t)count*sizeof(const char*));
    r->values=(N3GValue*)n3g_malloc((size_t)count*sizeof(N3GValue));
    for(int i=0;i<count;++i){r->fields[i]=names[i];r->types[i]=types[i];r->values[i]=n3g_typed(values[i],types[i]);}
    return v;
}
N3G_COLD size_t n3g_record_index(N3GValue v,const char* field){
    if(v.kind!=N3G_RECORD)n3g_error("field access requires record");
    for(size_t i=0;i<v.as.record->len;++i)if(!strcmp(v.as.record->fields[i],field))return i;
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
static int n3g_alloc_compare(const void* a,const void* b){
    uintptr_t x=(uintptr_t)(*(N3GAlloc*const*)a)->ptr;
    uintptr_t y=(uintptr_t)(*(N3GAlloc*const*)b)->ptr;
    return x<y?-1:x>y?1:0;
}
static N3GAlloc* n3g_alloc_find(N3GAlloc*const* index,size_t n,const void* ptr){
    uintptr_t target=(uintptr_t)ptr;size_t lo=0,hi=n;
    while(lo<hi){size_t mid=lo+(hi-lo)/2;uintptr_t value=(uintptr_t)index[mid]->ptr;
        if(value<target)lo=mid+1;else hi=mid;}
    return lo<n && index[lo]->ptr==ptr?index[lo]:NULL;
}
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
static int n3g_mark_ptr(N3GAlloc*const* index,size_t n,const void* ptr){
    if(!ptr)return 0;
    N3GAlloc* h=n3g_alloc_find(index,n,ptr);
    if(!h || h->mark)return 0;
    h->mark=1;return 1;
}
static size_t n3g_gc_collect(void){
    size_t n=0;for(N3GAlloc* h=n3g_allocations;h;h=h->next)n++;
    if(n>SIZE_MAX/sizeof(N3GAlloc*))n3g_error("GC allocation index too large");
    N3GAlloc** index=n?(N3GAlloc**)malloc(n*sizeof(*index)):NULL;
    if(n&&!index)n3g_error("GC index out of memory");
    size_t k=0;for(N3GAlloc* h=n3g_allocations;h;h=h->next){h->mark=0;index[k++]=h;}
    if(n)qsort(index,n,sizeof(*index),n3g_alloc_compare);
    N3GQueue q={0};
    n3g_queue_push(&q,n3g_program_args);
    for(int frame=0;frame<n3g_call_depth;++frame){
        const N3GFrame* f=&n3g_frames[frame];
        for(size_t i=0;i<f->nl;++i)n3g_queue_push(&q,f->locals[i]);
        for(size_t i=0;i<f->nt;++i)n3g_queue_push(&q,f->temps[i]);
    }
    while(q.size){
        N3GValue v=q.items[--q.size];
        switch(v.kind){
        case N3G_STRING:n3g_mark_ptr(index,n,v.as.str);break;
        case N3G_LIST:
            if(n3g_mark_ptr(index,n,v.as.list)){
                N3GList* l=v.as.list;
                n3g_mark_ptr(index,n,l->data);
                for(size_t i=0;i<l->len;++i)n3g_queue_push(&q,l->data[i]);
            }break;
        case N3G_MAP:
            if(n3g_mark_ptr(index,n,v.as.map)){
                N3GMap* m=v.as.map;
                n3g_mark_ptr(index,n,m->keys);n3g_mark_ptr(index,n,m->values);
                for(size_t i=0;i<m->len;++i){n3g_mark_ptr(index,n,m->keys[i]);n3g_queue_push(&q,m->values[i]);}
            }break;
        case N3G_RECORD:
            if(n3g_mark_ptr(index,n,v.as.record)){
                N3GRecord* r=v.as.record;
                n3g_mark_ptr(index,n,r->fields);n3g_mark_ptr(index,n,r->types);
                n3g_mark_ptr(index,n,r->values);
                for(size_t i=0;i<r->len;++i)n3g_queue_push(&q,r->values[i]);
            }break;
        case N3G_FUNCTION:
            if(n3g_mark_ptr(index,n,v.as.function))
                n3g_queue_push(&q,v.as.function->env);
            break;
        default:break;
        }
    }
    free(q.items);free(index);
    size_t freed=0;
    N3GAlloc** cursor=&n3g_allocations;
    while(*cursor){
        N3GAlloc* h=*cursor;
        if(!h->mark){*cursor=h->next;freed+=h->bytes; n3g_total_allocation-=h->bytes;
            free(h->ptr);free(h);
        }else {h->mark=0;cursor=&h->next;}
    }
    return freed;
}
N3G_COLD void n3g_set_program_args(int argc,char** argv){
    N3GValue result=n3g_list();
    for(int i=1;i<argc;++i)n3g_push(result,n3g_str(n3g_copy(argv[i])));
    n3g_program_args=result;
}
/* Structured, non-throwing results for expected I/O failures.
 * Shape: {"ok": bool, "value": any, "error": str|nil}. */
N3G_COLD N3GValue n3g_io_result(int ok,N3GValue value,const char* error){
    N3GValue result=n3g_map();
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
N3G_COLD N3GValue n3g_cap_check(N3GValue path,const char*const* roots,int nroots){
    if(path.kind!=N3G_STRING)return path;
    const char* s=path.as.str;
    size_t len=strlen(s);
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
        if(rl==1&&root[0]=='.')return path;
        if(len==rl&&!memcmp(s,root,rl))return path;
        if(len>rl&&!memcmp(s,root,rl)&&(s[rl]=='/'||s[rl]=='\\'))
            return path;
    }
    return n3g_nil();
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
    if(!*name||strchr(name,'=')||strchr(name,'/')||strchr(name,'\\'))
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
    char* text=(char*)n3g_malloc(len+1);
    memcpy(text,output,len);text[len]=0;
    N3GValue info=n3g_map();
    n3g_set(info,n3g_str("exit"),n3g_num(code));
    n3g_set(info,n3g_str("stdout"),n3g_str(text));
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
        const char* s=item.as.str;
        if(!i&&!*s)return 1;
        if(strchr(s,'"'))return 1;
        size_t len=strlen(s);
        int needs_quote=!len;
        for(size_t j=0;j<len;++j)
            if(s[j]==' '||s[j]=='\t')needs_quote=1;
        if(needs_quote&&len&&s[len-1]=='\\')return 1;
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
    for(size_t i=0;i<argc;++i)args[i]=(char*)argv.as.list->data[i].as.str;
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
        const char* s=argv.as.list->data[i].as.str;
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
    /* List storage is 16 bytes per element; reserve result-map space. */
    const size_t available=n3g_total_allocation<=N3G_MAX_ALLOC?
        N3G_MAX_ALLOC-n3g_total_allocation:0u;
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
    N3GValue result=n3g_list();
    if(len){
        result.as.list->data=(N3GValue*)n3g_malloc(
            (size_t)len*sizeof(N3GValue));
        result.as.list->cap=(size_t)len;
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
 * of 16 slots; the handle encodes slot + generation, so use after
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
#define N3G_TCP_MAX_CONN 16
#define N3G_TCP_MAX_BYTES 32768
#if defined(_WIN32)
typedef SOCKET n3g_socket_t;
#define N3G_INVALID_SOCKET INVALID_SOCKET
#else
typedef int n3g_socket_t;
#define N3G_INVALID_SOCKET (-1)
#endif
static struct { n3g_socket_t sock; double gen; int used; int kind; }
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
    n3g_tcp_table[slot].sock=connected;
    n3g_tcp_table[slot].used=1;
    n3g_tcp_table[slot].kind=0;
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
    if(!n3g_tcp_set_timeouts(sock,timeout_ms))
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
    if(!n3g_tcp_set_timeouts(sock,timeout_ms))
        return n3g_io_result(0,n3g_nil(),"recv_failed");
    char* buffer=(char*)malloc((size_t)max_bytes+1);
    if(!buffer)n3g_error("out of memory");
#if defined(_WIN32)
    int n=recv(sock,buffer,(int)max_bytes,0);
#else
    ssize_t n=recv(sock,buffer,(size_t)max_bytes,0);
#endif
    if(n<0){
        int err=n3g_tcp_last_error();
        free(buffer);
        if(n3g_tcp_is_timeout_err(err))
            return n3g_io_result(0,n3g_nil(),"timeout");
        if(n3g_tcp_is_closed_err(err))
            return n3g_io_result(0,n3g_nil(),"closed");
        return n3g_io_result(0,n3g_nil(),"recv_failed");
    }
    if(n==0){
        free(buffer);
        return n3g_io_result(0,n3g_nil(),"closed");
    }
    if(memchr(buffer,0,(size_t)n)){
        free(buffer);
        return n3g_io_result(0,n3g_nil(),"binary_unsupported");
    }
    char* text=(char*)n3g_malloc((size_t)n+1);
    memcpy(text,buffer,(size_t)n);
    text[n]=0;
    free(buffer);
    return n3g_io_result(1,n3g_str(text),NULL);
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
 * 16-slot generation-tagged table; wrong-kind use is invalid_handle.
 * No SO_REUSEADDR: a second bind of a live port is the defined error
 * "address_in_use" on every platform. Accept checks for a free slot
 * before waiting, so "too_many_connections" never blocks. */
N3G_COLD N3GValue n3g_try_tcp_listen(const char* host,
                                          N3GValue port_v){
    if(!n3g_tcp_host_valid(host))
        return n3g_io_result(0,n3g_nil(),"invalid_host");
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
    fd_set readable;
    FD_ZERO(&readable);
    FD_SET(listener,&readable);
    struct timeval wait;
    wait.tv_sec=(long)(timeout_ms/1000);
    wait.tv_usec=(long)((int64_t)timeout_ms%1000)*1000;
#if defined(_WIN32)
    int ready=select(0,&readable,NULL,NULL,&wait);
#else
    int ready=select((int)listener+1,&readable,NULL,NULL,&wait);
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
    n3g_tcp_table[free_slot].sock=client;
    n3g_tcp_table[free_slot].used=1;
    n3g_tcp_table[free_slot].kind=0;
    double handle=n3g_tcp_table[free_slot].gen*N3G_TCP_MAX_CONN+
                  free_slot+1;
    return n3g_io_result(1,n3g_num(handle),NULL);
#endif
}
/* Direct-emit print/list (CI #21, same rationale as n3g_b_push above):
 * variadic helpers with dispatch-identical semantics, so a program
 * using only hot builtins never references n3g_builtin and the whole
 * try/tcp/system body behind the dispatch is dead in its TU. */
N3G_COLD N3GValue n3g_b_print(int argc,...){
    va_list va;va_start(va,argc);
    for(int i=0;i<argc;++i){if(i)putchar(' ');n3g_printvalue(va_arg(va,N3GValue));}
    va_end(va);putchar('\n');return n3g_nil();
}
N3G_COLD N3GValue n3g_b_list(int argc,...){
    N3GValue l=n3g_list();va_list va;va_start(va,argc);
    for(int i=0;i<argc;++i)n3g_push(l,va_arg(va,N3GValue));
    va_end(va);return l;
}
N3G_COLD N3GValue n3g_builtin(const char* name,int argc,...) {
    if(argc<0||argc>128)n3g_error("invalid builtin arity");
    N3GValue args[128];va_list va;va_start(va,argc);for(int i=0;i<argc;++i)args[i]=va_arg(va,N3GValue);va_end(va);
    if(!strcmp(name,"gc")) {if(argc!=0)n3g_error("gc arity");return n3g_num((double)n3g_gc_collect());}
    if(!strcmp(name,"memory_used")){if(argc!=0)n3g_error("memory_used arity");return n3g_num((double)n3g_total_allocation);}
    if(!strcmp(name,"args")) {if(argc!=0)n3g_error("args arity");return n3g_program_args;}
    /* M9 system builtins. A nil path here means __cap_check denied it
     * (outside declared capability roots). */
    if(!strcmp(name,"try_list_dir")) {if(argc!=1)n3g_error("try_list_dir arity");if(args[0].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");return n3g_try_list_dir(n3g_string(args[0]));}
    if(!strcmp(name,"try_mkdir")) {if(argc!=1)n3g_error("try_mkdir arity");if(args[0].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");return n3g_try_mkdir(n3g_string(args[0]));}
    if(!strcmp(name,"try_remove_dir")) {if(argc!=1)n3g_error("try_remove_dir arity");if(args[0].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");return n3g_try_remove_dir(n3g_string(args[0]));}
    if(!strcmp(name,"try_remove_file")) {if(argc!=1)n3g_error("try_remove_file arity");if(args[0].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");return n3g_try_remove_file(n3g_string(args[0]));}
    if(!strcmp(name,"try_rename")) {if(argc!=2)n3g_error("try_rename arity");if(args[0].kind==N3G_NIL||args[1].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");return n3g_try_rename(n3g_string(args[0]),n3g_string(args[1]));}
    if(!strcmp(name,"try_stat")) {if(argc!=1)n3g_error("try_stat arity");if(args[0].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");return n3g_try_stat(n3g_string(args[0]));}
    if(!strcmp(name,"try_set_env")) {if(argc!=2)n3g_error("try_set_env arity");return n3g_try_set_env(n3g_string(args[0]),n3g_string(args[1]));}
    if(!strcmp(name,"try_cwd")) {if(argc!=0)n3g_error("try_cwd arity");return n3g_try_cwd();}
    if(!strcmp(name,"now_epoch")) {if(argc!=0)n3g_error("now_epoch arity");return n3g_num(n3g_now_epoch());}
    if(!strcmp(name,"monotonic")) {if(argc!=0)n3g_error("monotonic arity");return n3g_num(n3g_monotonic());}
    if(!strcmp(name,"sleep_ms")) {if(argc!=1)n3g_error("sleep_ms arity");n3g_sleep_ms(n3g_number(args[0]));return n3g_nil();}
    if(!strcmp(name,"getpid")) {if(argc!=0)n3g_error("getpid arity");
#if defined(_WIN32)
        return n3g_num((double)_getpid());
#elif defined(__wasi__)
        return n3g_num(1); /* WASI has no pid; declared in TARGETS.md */
#else
        return n3g_num((double)getpid());
#endif
    }
    if(!strcmp(name,"try_run")) {if(argc!=2)n3g_error("try_run arity");return n3g_try_run(args[0],n3g_number(args[1]));}
    if(!strcmp(name,"try_tcp_connect")) {if(argc!=3)n3g_error("try_tcp_connect arity");return n3g_try_tcp_connect(n3g_string(args[0]),args[1],args[2]);}
    if(!strcmp(name,"try_tcp_send")) {if(argc!=3)n3g_error("try_tcp_send arity");return n3g_try_tcp_send(args[0],n3g_string(args[1]),args[2]);}
    if(!strcmp(name,"try_tcp_recv")) {if(argc!=3)n3g_error("try_tcp_recv arity");return n3g_try_tcp_recv(args[0],args[1],args[2]);}
    if(!strcmp(name,"try_tcp_close")) {if(argc!=1)n3g_error("try_tcp_close arity");return n3g_try_tcp_close(args[0]);}
    if(!strcmp(name,"try_read_bytes")) {if(argc!=1)n3g_error("try_read_bytes arity");if(args[0].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");return n3g_try_read_bytes(n3g_string(args[0]));}
    if(!strcmp(name,"try_write_bytes")) {if(argc!=2)n3g_error("try_write_bytes arity");if(args[0].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");return n3g_try_write_bytes(n3g_string(args[0]),args[1]);}
    if(!strcmp(name,"try_tcp_listen")) {if(argc!=2)n3g_error("try_tcp_listen arity");return n3g_try_tcp_listen(n3g_string(args[0]),args[1]);}
    if(!strcmp(name,"try_tcp_accept")) {if(argc!=2)n3g_error("try_tcp_accept arity");return n3g_try_tcp_accept(args[0],args[1]);}
    if(!strcmp(name,"exit")) {if(argc!=1)n3g_error("exit arity");double code=n3g_number(args[0]);if(floor(code)!=code||code<0||code>255)n3g_error("exit expects an integer in 0..255");fflush(stdout);exit((int)code);}
    if(!strcmp(name,"try_claim_file_lock")) {if(argc!=2)n3g_error("try_claim_file_lock arity");if(args[0].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");double ms=n3g_number(args[1]);if(floor(ms)!=ms||ms<0||ms>5000)return n3g_io_result(0,n3g_nil(),"invalid_timeout");return n3g_try_claim_file_lock(n3g_string(args[0]),(int)ms);}
    if(!strcmp(name,"try_parse_int")) {if(argc!=1)n3g_error("try_parse_int arity");return n3g_try_parse_int(n3g_string(args[0]));}
    if(!strcmp(name,"try_write_text_atomic")) {if(argc!=2)n3g_error("try_write_text_atomic arity");if(args[0].kind==N3G_NIL)return n3g_io_result(0,n3g_nil(),"capability_denied");return n3g_try_write_text_atomic(n3g_string(args[0]),n3g_string(args[1]));}
    if(!strcmp(name,"file_exists")) {if(argc!=1)n3g_error("file_exists arity");if(args[0].kind==N3G_NIL)return n3g_bool(0);FILE* f=n3g_fopen(n3g_string(args[0]),"rb");if(!f)return n3g_bool(0);fclose(f);return n3g_bool(1);}
    if(!strcmp(name,"env")) {if(argc!=1)n3g_error("env arity");const char* v=getenv(n3g_string(args[0]));return v?n3g_str(n3g_copy(v)):n3g_nil();}
    if(!strcmp(name,"append_text")) {if(argc!=2)n3g_error("append_text arity");if(args[0].kind==N3G_NIL)n3g_error("capability denied: path outside declared roots");FILE* f=n3g_fopen(n3g_string(args[0]),"ab");if(!f)n3g_error("append open failed");const char* s=n3g_string(args[1]);size_t n=strlen(s),done=fwrite(s,1,n,f);int closed=fclose(f);if(done!=n||closed)n3g_error("append write failed");return n3g_num((double)n);}
    if(!strcmp(name,"read_stdin")) {if(argc!=0)n3g_error("read_stdin arity");size_t cap=1024*1024;char* s=(char*)n3g_malloc(cap+1);size_t i=0;int c;
        while((c=fgetc(stdin))!=EOF){if(i==cap)n3g_error("stdin exceeds 1 MiB");if(c==0)n3g_error("binary stdin not supported");s[i++]=(char)c;}s[i]=0;return n3g_str(s);}
    if(!strcmp(name,"print")) {for(int i=0;i<argc;++i){if(i)putchar(' ');n3g_printvalue(args[i]);}putchar('\n');return n3g_nil();}
    if(!strcmp(name,"str")) {if(argc!=1)n3g_error("str arity");return n3g_str(n3g_text(args[0]));}
    if(!strcmp(name,"type")) {if(argc!=1)n3g_error("type arity");return n3g_str(n3g_type(args[0]));}
    if(!strcmp(name,"list")) {N3GValue l=n3g_list();for(int i=0;i<argc;++i)n3g_push(l,args[i]);return l;}
    if(!strcmp(name,"map")) {if(argc!=0)n3g_error("map arity");return n3g_map();}
    if(!strcmp(name,"push")) {if(argc!=2)n3g_error("push arity");n3g_push(args[0],args[1]);return args[0];}
    if(!strcmp(name,"get")) {if(argc!=2)n3g_error("get arity");return n3g_get(args[0],args[1]);}
    if(!strcmp(name,"set")) {if(argc!=3)n3g_error("set arity");n3g_set(args[0],args[1],args[2]);return args[0];}
    if(!strcmp(name,"len")) {if(argc!=1)n3g_error("len arity");
        if(args[0].kind==N3G_LIST)return n3g_num((double)args[0].as.list->len);
        if(args[0].kind==N3G_MAP)return n3g_num((double)args[0].as.map->len);
        if(args[0].kind==N3G_STRING)return n3g_num((double)strlen(args[0].as.str));
        n3g_error("len requires str/list/map");}
    if(!strcmp(name,"has")) {if(argc!=2 || args[0].kind!=N3G_MAP)n3g_error("has requires map and key");const char* key=n3g_string(args[1]);for(size_t i=0;i<args[0].as.map->len;++i)if(!strcmp(args[0].as.map->keys[i],key))return n3g_bool(1);return n3g_bool(0);}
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
         * the managed heap. Reserve space for the structured error map. */
        const size_t available=n3g_total_allocation<=N3G_MAX_ALLOC?
            N3G_MAX_ALLOC-n3g_total_allocation:0u;
        const size_t reserve=2048u;
        if((size_t)len+1u>available || available<reserve ||
           (size_t)len+1u>available-reserve){
            fclose(f);return n3g_io_result(0,n3g_nil(),"memory_budget");
        }
        if(fseek(f,0,SEEK_SET)!=0){fclose(f);return n3g_io_result(0,n3g_nil(),"seek_failed");}
        char* text=(char*)n3g_malloc((size_t)len+1);
        size_t got=fread(text,1,(size_t)len,f);int read_error=ferror(f);
        int closed=fclose(f);
        if(got!=(size_t)len||read_error||closed)return n3g_io_result(0,n3g_nil(),"read_failed");
        if(memchr(text,'\0',got))return n3g_io_result(0,n3g_nil(),"binary_unsupported");
        text[got]=0;
        return n3g_io_result(1,n3g_str(text),NULL);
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
        if(fseek(p,0,SEEK_END)!=0){fclose(p);n3g_error("file seek failed");}long len=ftell(p);if(len<0 || len>4*1024*1024){fclose(p);n3g_error("read_text max 4MB");}rewind(p);char* s=(char*)n3g_malloc((size_t)len+1);size_t got=fread(s,1,(size_t)len,p);fclose(p);if(got!=(size_t)len)n3g_error("file read failed");if(memchr(s,'\0',got))n3g_error("binary file: zero byte");s[got]='\0';return n3g_str(s);}
    if(!strcmp(name,"write_text")) {if(argc!=2)n3g_error("write_text arity");if(args[0].kind==N3G_NIL)n3g_error("capability denied: path outside declared roots");const char* file=n3g_string(args[0]),*s=n3g_string(args[1]);FILE* p=n3g_fopen(file,"wb");if(!p)n3g_error("cannot open file for writing");size_t n=strlen(s),written=fwrite(s,1,n,p);int e=fclose(p);if(written!=n||e)n3g_error("file write failed");return n3g_num((double)n);}
    if(!strcmp(name,"split")) {if(argc!=2)n3g_error("split arity");const char* src=n3g_string(args[0]),*sep=n3g_string(args[1]);size_t n=strlen(sep);
        if(!n)n3g_error("empty split delimiter");
        N3GValue l=n3g_list();const char* p=src;const char* q;
        while((q=strstr(p,sep))!=NULL){size_t k=(size_t)(q-p);char* v=(char*)n3g_malloc(k+1);memcpy(v,p,k);v[k]=0;n3g_push(l,n3g_str(v));p=q+n;}
        n3g_push(l,n3g_str(n3g_copy(p)));return l;}
    if(!strcmp(name,"join")) {if(argc!=2||args[0].kind!=N3G_LIST)n3g_error("join requires list,separator");const char* sep=n3g_string(args[1]);size_t total=1,dl=strlen(sep);
        N3GList* l=args[0].as.list;for(size_t i=0;i<l->len;++i){if(l->data[i].kind!=N3G_STRING)n3g_error("join requires a list of strings");size_t n=strlen(l->data[i].as.str);
            if(n>SIZE_MAX-total || (i && dl>SIZE_MAX-(total+n)))n3g_error("join size overflow");
            total+=n+(i?dl:0);}
        char* out=(char*)n3g_malloc(total);size_t pos=0;
        for(size_t i=0;i<l->len;++i){if(i){memcpy(out+pos,sep,dl);pos+=dl;}size_t n=strlen(l->data[i].as.str);memcpy(out+pos,l->data[i].as.str,n);pos+=n;}
        out[pos]=0;return n3g_str(out);}
    if(!strcmp(name,"lower")) {if(argc!=1)n3g_error("lower arity");char* s=n3g_copy(n3g_string(args[0]));for(char* p=s;*p;++p)if(*p>='A'&&*p<='Z')*p=(char)(*p-'A'+'a');return n3g_str(s);}
    if(!strcmp(name,"contains")) {if(argc!=2)n3g_error("contains arity");return n3g_bool(strstr(n3g_string(args[0]),n3g_string(args[1]))!=NULL);}
    if(!strcmp(name,"slice")) {if(argc!=3)n3g_error("slice arity");const char* s=n3g_string(args[0]);size_t from=n3g_index(args[1]),end=n3g_index(args[2]),len=strlen(s);
        if(from>end||end>len)n3g_error("slice bounds error");
        size_t n=end-from;char* p=(char*)n3g_malloc(n+1);memcpy(p,s+from,n);p[n]=0;return n3g_str(p);}
    if(!strcmp(name,"keys")) {if(argc!=1||args[0].kind!=N3G_MAP)n3g_error("keys requires map");N3GValue l=n3g_list();N3GMap* m=args[0].as.map;
        for(size_t i=0;i<m->len;++i)n3g_push(l,n3g_str(m->keys[i]));
        return l;}
    if(!strcmp(name,"range")) {
        if(argc!=2)n3g_error("range arity");
        double raw_from=n3g_number(args[0]),raw_to=n3g_number(args[1]);
        if(floor(raw_from)!=raw_from || floor(raw_to)!=raw_to ||
           raw_from < -10000000.0 || raw_from > 10000000.0 ||
           raw_to < -10000000.0 || raw_to > 10000000.0)
            n3g_error("range bounds error");
        int64_t from=(int64_t)raw_from,to=(int64_t)raw_to;
        if(to<from || to-from>100000)n3g_error("range bounds error");
        N3GValue l=n3g_list();
        for(int64_t i=from;i<to;++i)n3g_push(l,n3g_num((double)i));
        return l;
    }
    if(!strcmp(name,"sqrt")) {if(argc!=1)n3g_error("sqrt arity");double x=n3g_number(args[0]);if(x<0)n3g_error("sqrt negative");return n3g_num(sqrt(x));}
    if(!strcmp(name,"abs")) {if(argc!=1)n3g_error("abs arity");return n3g_num(fabs(n3g_number(args[0])));}
    if(!strcmp(name,"floor")) {if(argc!=1)n3g_error("floor arity");return n3g_num(floor(n3g_number(args[0])));}
    if(!strcmp(name,"ceil")) {if(argc!=1)n3g_error("ceil arity");return n3g_num(ceil(n3g_number(args[0])));}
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
       divergence in TARGETS.md); round before comparing. */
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
    if(!strcmp(name,"atan")) {if(argc!=1)n3g_error("atan arity");return n3g_num(atan(n3g_number(args[0])));}
    if(!strcmp(name,"atan2")) {if(argc!=2)n3g_error("atan2 arity");return n3g_num(atan2(n3g_number(args[0]),n3g_number(args[1])));}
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
        if(x==0){if(y<0)n3g_error("pow: zero to negative power");return n3g_num(0);}
        if(x<0&&floor(y)!=y)n3g_error("pow: negative base, non-integer exponent");
        double r=pow(x,y);
        if(!isfinite(r))n3g_error("pow overflow");
        return n3g_num(r);
    }
    n3g_error("unknown builtin");
}
#endif
