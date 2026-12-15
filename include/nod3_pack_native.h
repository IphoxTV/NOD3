/* M14 capability pack: declared native library loading (General C11 only).
 *
 * This header is included ONLY when the frontend sees a `native fn`
 * declaration or a pack builtin (try_https_request / try_sqlite_*): a
 * program that uses none of them compiles exactly the pre-M14 runtime,
 * links nothing extra, and pays nothing. See docs/native.md.
 *
 * Loading rule (the whole point): only libraries named in a checked
 * declaration are ever opened, by base name only ("m", "ssl",
 * "sqlite3"), never by path. The platform candidate file names are
 * derived here, in one place. There is no user-facing dlopen: NOD3
 * code cannot name a library at runtime, cannot pass a path, and
 * cannot resolve a symbol that was not declared with a typed
 * signature at compile time. A missing library/symbol is a defined
 * error (native_library_unavailable / native_symbol_unavailable for
 * FFI declarations; https_unavailable / sqlite_unavailable for the
 * packs), never a crash and never a silent fallback to other code.
 *
 * Portability: POSIX dlopen/dlsym (Linux, macOS), LoadLibraryExA/
 * GetProcAddress (Windows). WASI has no dynamic loading: every pack
 * reports its defined unavailable error there. On Windows the
 * search is restricted to System32 + the application directory
 * (blocco C hostile audit): the default LoadLibrary order also
 * searches the current directory and PATH, so a stray ssl.dll
 * in the cwd a program happens to run from would shadow the
 * declared library. A DLL bundled next to the executable (the
 * application directory) stays loadable; cwd/PATH never are.
 */
#ifndef NOD3_PACK_NATIVE_H
#define NOD3_PACK_NATIVE_H

#if defined(_WIN32)
/* windows.h is already included by the runtime header. */
#elif defined(__wasi__)
/* no dynamic loading in WASI preview 1 */
#else
#include <dlfcn.h>
#endif

#define N3G_NATIVE_MAX_LIBS 16
static struct { char name[64]; void* handle; int tried; }
    n3g_native_libs[N3G_NATIVE_MAX_LIBS];
static int n3g_native_nlibs = 0;

/* Open one candidate file name; NULL when absent. */
N3G_COLD void* n3g_native_open_candidate(const char* file){
#if defined(_WIN32)
#ifndef LOAD_LIBRARY_SEARCH_APPLICATION_DIR
#define LOAD_LIBRARY_SEARCH_APPLICATION_DIR 0x00000200
#endif
#ifndef LOAD_LIBRARY_SEARCH_SYSTEM32
#define LOAD_LIBRARY_SEARCH_SYSTEM32 0x00000800
#endif
    return (void*)LoadLibraryExA(
        file,NULL,LOAD_LIBRARY_SEARCH_SYSTEM32|
                  LOAD_LIBRARY_SEARCH_APPLICATION_DIR);
#elif defined(__wasi__)
    (void)file; return NULL;
#else
    return dlopen(file, RTLD_NOW | RTLD_LOCAL);
#endif
}

/* Resolve a declared base name ("m", "ssl", "sqlite3", "c", ...) to a
 * library handle, trying the platform spellings in a fixed order.
 * Returns NULL when no candidate exists on this machine. Handles are
 * cached for the process lifetime (never dlclosed: resolved function
 * pointers must stay valid). */
N3G_COLD void* n3g_native_open(const char* lib){
    for(int i=0;i<n3g_native_nlibs;++i)
        if(!strcmp(n3g_native_libs[i].name,lib))
            return n3g_native_libs[i].handle;
    void* handle=NULL;
    if(!strcmp(lib,"c")
#if defined(_WIN32)
       ||!strcmp(lib,"m")
#endif
       ){
        /* The C library itself: symbols already in the process.
         * On Windows libm is the same place: there is no m.dll,
         * the math functions live in the CRT (ucrtbase.dll, with
         * msvcrt.dll as the legacy fallback), exactly as
         * docs/native.md promises ("m" -> msvcrt candidates).
         * Trying m.dll/libm.dll here made every `from "m"`
         * declaration native_library_unavailable on Windows
         * (frame-descriptor gate, PC 2026-12-14: hypot). Symbol
         * lookup falls back across both CRT DLLs in
         * n3g_native_try_resolve, since a given math symbol may
         * be exported by only one of them. */
#if defined(_WIN32)
        handle=n3g_native_open_candidate("ucrtbase.dll");
        if(!handle)handle=n3g_native_open_candidate("msvcrt.dll");
#elif defined(__wasi__)
        handle=NULL;
#else
        /* RTLD_DEFAULT is NULL on glibc: use a sentinel so the
         * cache can tell "process symbols" from "not found". */
        handle=(void*)(intptr_t)-2;
#endif
    }else{
        char cand[384]; /* fits a System32 path on Windows */
#if defined(_WIN32)
        if(!strcmp(lib,"sqlite3")){
            /* CI #25: the parity program crashed 0xC0000005 with no
             * output on the Windows runner. The candidate search
             * tried sqlite3.dll / libsqlite3*.dll through the default
             * LoadLibrary search order (application dir, System32,
             * Windows dir, cwd, PATH) before winsqlite3.dll, so any
             * stray or incompatible sqlite3.dll on the runner PATH
             * was loaded and called through the pack ABI. SQLite is
             * a declared SYSTEM library: on Windows the only system
             * copy is winsqlite3.dll in System32 (undocumented by
             * Microsoft; declared divergence in docs/TARGETS.md). Load
             * exactly that file, by absolute system-directory path,
             * with the search restricted to System32: no cwd/PATH
             * candidate can shadow it, and absence is the defined
             * sqlite_unavailable, never a crash in foreign code. */
            char sysdir[MAX_PATH];
            UINT n=GetSystemDirectoryA(sysdir,sizeof(sysdir));
            if(n>0&&n<sizeof(sysdir)&&
               snprintf(cand,sizeof(cand),"%s\\winsqlite3.dll",sysdir)
                   <(int)sizeof(cand)){
#ifndef LOAD_LIBRARY_SEARCH_SYSTEM32
#define LOAD_LIBRARY_SEARCH_SYSTEM32 0x00000800
#endif
                handle=(void*)LoadLibraryExA(cand,NULL,
                                             LOAD_LIBRARY_SEARCH_SYSTEM32);
            }
        }else{
            const char* fmt[]={"%s.dll","lib%s.dll","lib%s-3-x64.dll",
                               "lib%s-3.dll",NULL};
            for(int i=0;fmt[i]&&!handle;++i){
                snprintf(cand,sizeof(cand),fmt[i],lib);
                handle=n3g_native_open_candidate(cand);
            }
        }
#elif defined(__APPLE__)
        /* Blocco A: a declared base name that is a system
           framework ("AppKit", "OpenGL", "AudioToolbox", ...)
           resolves to the framework binary, so typed native
           declarations can reach Cocoa/OpenGL/CoreAudio the
           same way they reach libasound on Linux. Tried first:
           no lib<Name>.dylib shadows a system framework. */
        snprintf(cand,sizeof(cand),
                 "/System/Library/Frameworks/%s.framework/%s",
                 lib,lib);
        handle=n3g_native_open_candidate(cand);
        const char* fmt[]={"lib%s.dylib","lib%s.3.dylib","lib%s.0.dylib",
                           "/usr/lib/lib%s.dylib",
                           "/opt/homebrew/lib/lib%s.dylib",
                           "/usr/local/lib/lib%s.dylib",NULL};
        for(int i=0;fmt[i]&&!handle;++i){
            snprintf(cand,sizeof(cand),fmt[i],lib);
            handle=n3g_native_open_candidate(cand);
        }
#elif defined(__wasi__)
        (void)cand; handle=NULL;
#else
        /* Leva5: versioned sonames before the unversioned .so.
         * The packs declare versioned system libraries
         * (libssl.so.3, libsqlite3.so.0, docs/native.md); trying
         * libssl.so first let a dev symlink or an LD_LIBRARY_PATH
         * copy shadow the declared system version. The unversioned
         * name is still tried last, so a library that only ships
         * libfoo.so keeps loading. Relative order of the versions
         * is unchanged. POSIX dlopen by base name searches the
         * loader path (DT_RPATH, LD_LIBRARY_PATH, cache, default
         * dirs), never the cwd unless the environment puts it
         * there; that environment influence is declared in
         * docs/native.md (Windows restricts to System32 + app dir). */
        const char* fmt[]={"lib%s.so.3","lib%s.so.0","lib%s.so.6",
                           "lib%s.so.1","lib%s.so.2","lib%s.so",NULL};
        for(int i=0;fmt[i]&&!handle;++i){
            snprintf(cand,sizeof(cand),fmt[i],lib);
            handle=n3g_native_open_candidate(cand);
        }
#endif
    }
    if(n3g_native_nlibs<N3G_NATIVE_MAX_LIBS){
        size_t n=strlen(lib);
        if(n>=sizeof(n3g_native_libs[0].name))
            n=sizeof(n3g_native_libs[0].name)-1;
        memcpy(n3g_native_libs[n3g_native_nlibs].name,lib,n);
        n3g_native_libs[n3g_native_nlibs].name[n]=0;
        n3g_native_libs[n3g_native_nlibs].handle=handle;
        n3g_native_libs[n3g_native_nlibs].tried=1;
        n3g_native_nlibs++;
    }
    return handle;
}

N3G_COLD void* n3g_native_sym(void* handle,const char* symbol){
    if(!handle)return NULL;
#if defined(_WIN32)
    return (void*)GetProcAddress((HMODULE)handle,symbol);
#elif defined(__wasi__)
    (void)symbol; return NULL;
#else
    if(handle==(void*)(intptr_t)-2)return dlsym(RTLD_DEFAULT,symbol);
    return dlsym(handle,symbol);
#endif
}

/* Non-fatal resolve for packs: NULL + *error set to a defined code. */
N3G_COLD void* n3g_native_try_resolve(const char* lib,const char* symbol,
                                      const char** error){
    void* handle=n3g_native_open(lib);
    if(!handle){*error="native_library_unavailable";return NULL;}
    void* fn=n3g_native_sym(handle,symbol);
#if defined(_WIN32)
    if(!fn&&(!strcmp(lib,"c")||!strcmp(lib,"m"))){
        /* CRT split: a libc/libm symbol may be exported by
         * ucrtbase.dll only or by msvcrt.dll only. The cached
         * handle is whichever opened first; try the other CRT
         * DLL before declaring the symbol unavailable. Both are
         * system CRTs loaded through the restricted search, so
         * this widens nothing user-controlled. */
        const char* crt[]={"ucrtbase.dll","msvcrt.dll",NULL};
        for(int i=0;crt[i]&&!fn;++i){
            void* other=n3g_native_open_candidate(crt[i]);
            if(other&&other!=handle)fn=n3g_native_sym(other,symbol);
        }
    }
#endif
    if(!fn){*error="native_symbol_unavailable";return NULL;}
    return fn;
}

/* Fatal resolve for typed `native fn` declarations: the signature
 * returns a plain value, so a missing library/symbol is a defined
 * runtime error (exit 2) naming both, like other programming errors. */
N3G_COLD void* n3g_native_resolve(const char* lib,const char* symbol){
    const char* error=NULL;
    void* fn=n3g_native_try_resolve(lib,symbol,&error);
    if(!fn){
        char buf[220];
        snprintf(buf,sizeof(buf),"%s: %.60s (%.80s)",
                 error?error:"native_unavailable",lib,symbol);
        n3g_error(buf);
    }
    return fn;
}


/* Blocco B: fault containment for UNVERIFIED declarations (no
 * header, unknown library/symbol: docs/native.md). The wrapper for
 * an unverified declaration arms this guard around the foreign call
 * and the return validation; a SIGSEGV/SIGBUS (POSIX) or access
 * violation (Windows VEH) inside that window becomes the defined
 * runtime error native_call_fault, exit 2, instead of a bare crash
 * with no NOD3-level diagnosis. Known libc/libm declarations skip
 * the guard (signature verified at compile time, zero overhead).
 * This is containment, not verification: a wrong signature that
 * writes through a bad pointer may already have corrupted memory
 * before faulting, and a wrong signature that does not fault
 * returns garbage exactly as in C. Faults outside the window keep
 * the default disposition (re-raised), so genuine runtime bugs
 * still crash visibly. NOD3_NATIVE_NO_GUARD=1 disables arming
 * (core dumps for debugging foreign code). Windows path is
 * compile-shaped only, not executed on real Windows yet. */
#if defined(__wasi__)
#define N3G_NATIVE_GUARD_ARM(name) ((void)0)
#define N3G_NATIVE_GUARD_DISARM() ((void)0)
#else
#include <setjmp.h>
#if defined(_WIN32)
#define N3G_NATIVE_TLS __declspec(thread)
#else
#define N3G_NATIVE_TLS _Thread_local
#endif
static N3G_NATIVE_TLS jmp_buf n3g_native_guard_buf;
static N3G_NATIVE_TLS volatile int n3g_native_guard_active=0;
static N3G_NATIVE_TLS const char* n3g_native_guard_name=NULL;
static int n3g_native_guard_installed=0;
static int n3g_native_guard_disabled=-1;
N3G_COLD_NORETURN void n3g_native_guard_fault(void){
    char buf[320];
    snprintf(buf,sizeof(buf),
             "native_call_fault: %.100s faulted inside the foreign "
             "call (unverified declared signature: check it against "
             "the library header with tools/nod3ffi.py --check, or "
             "audit with tools/nod3ffi.py --audit)",
             n3g_native_guard_name?n3g_native_guard_name:"?");
    n3g_native_guard_active=0;
    n3g_error(buf);
}
#if defined(_WIN32)
static LONG WINAPI n3g_native_guard_veh(EXCEPTION_POINTERS* ep){
    if(n3g_native_guard_active&&ep&&ep->ExceptionRecord&&
       ep->ExceptionRecord->ExceptionCode==
           EXCEPTION_ACCESS_VIOLATION){
        n3g_native_guard_active=0;
        longjmp(n3g_native_guard_buf,1);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
#else
static void n3g_native_guard_handler(int sig){
    if(n3g_native_guard_active){
        n3g_native_guard_active=0;
        siglongjmp(n3g_native_guard_buf,1);
    }
    signal(sig,SIG_DFL);
    raise(sig);
}
#endif
N3G_COLD void n3g_native_guard_install(void){
    if(n3g_native_guard_disabled<0){
        const char* e=getenv("NOD3_NATIVE_NO_GUARD");
        n3g_native_guard_disabled=(e&&e[0]&&strcmp(e,"0"))?1:0;
    }
    if(n3g_native_guard_disabled||n3g_native_guard_installed)return;
    n3g_native_guard_installed=1;
#if defined(_WIN32)
    AddVectoredExceptionHandler(1,n3g_native_guard_veh);
#else
    struct sigaction sa;
    memset(&sa,0,sizeof(sa));
    sa.sa_handler=n3g_native_guard_handler;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV,&sa,NULL);
    sigaction(SIGBUS,&sa,NULL);
#endif
}
/* Arm in the wrapper frame: sigsetjmp must live where the call
 * happens, so this is a macro, not a function. */
#if defined(_WIN32)
#define N3G_NATIVE_GUARD_ARM(name) do{ \
    n3g_native_guard_install(); \
    n3g_native_guard_name=(name); \
    if(!n3g_native_guard_disabled){ \
        if(setjmp(n3g_native_guard_buf))n3g_native_guard_fault(); \
        n3g_native_guard_active=1; \
    } \
}while(0)
#else
#define N3G_NATIVE_GUARD_ARM(name) do{ \
    n3g_native_guard_install(); \
    n3g_native_guard_name=(name); \
    if(!n3g_native_guard_disabled){ \
        if(sigsetjmp(n3g_native_guard_buf,1)) \
            n3g_native_guard_fault(); \
        n3g_native_guard_active=1; \
    } \
}while(0)
#endif
#define N3G_NATIVE_GUARD_DISARM() do{ \
    n3g_native_guard_active=0; \
}while(0)
#endif /* !wasi */

/* Leva5 boundary helpers for typed native declarations.
 *
 * n3g_native_str_return: validate and copy a returned C string with
 * a BOUNDED scan. The old wrapper ran strlen() first and checked
 * the length afterwards, so a non-terminated buffer was read until
 * its first NUL however far away (or a segfault at a page edge)
 * before the 1 MiB check could fire; it also copied twice
 * (n3g_copy then n3g_str). Here at most 1 MiB + 1 bytes are read,
 * and the copy is single. A bogus pointer still faults on the
 * first byte: that is the declared trusted-FFI boundary, narrowed
 * for known libc/libm symbols by the compile-time signature table
 * (src/nod3_capabilities.h), not eliminated for unknown symbols. */
N3G_COLD N3GValue n3g_native_str_return(const char* s,const char* name){
    if(!s){
        char buf[160];
        snprintf(buf,sizeof(buf),"native_null_return: %.100s",name);
        n3g_error(buf);
    }
    size_t n=0;
    while(n<=1048576u&&s[n])++n;
    if(n>1048576u)n3g_error("native str return too large");
    return n3g_str_wrap(n3g_copy_len_interned(s,n));
}
/* Known-signature adaptation: a declared int argument bound for a
 * C int / unsigned int parameter is range-checked instead of
 * silently truncated by the cast. */
N3G_COLD int n3g_native_i32(double v){
    if(!(v>=-2147483648.0&&v<=2147483647.0))
        n3g_error("native int argument out of range for C int parameter");
    return (int)v;
}
N3G_COLD unsigned int n3g_native_u32(double v){
    if(!(v>=0.0&&v<=4294967295.0))
        n3g_error("native int argument out of range for C unsigned int parameter");
    return (unsigned int)v;
}

/* FFI front (handle / bytes / out handle, docs/native.md).
 *
 * handle: an opaque C pointer carried as a NOD3 integer. 0 is NULL,
 * -1 is the common error sentinel (MAP_FAILED). A pointer whose
 * unsigned value fits the exactly-representable integer range
 * (<=2^53-1) is carried raw, so equality and h==0 keep their plain
 * meaning. A pointer outside that range -- the Windows x64 case
 * that forced this: kernel handles (HWND/HDC) are 32-bit values
 * sign-extended to 64 bits, so a handle with the top bit set is
 * 0xFFFFFFFFxxxxxxxx, neither a small positive integer nor a
 * negative one a double can spell exactly -- is registered here
 * and carried as a stable negative id (-2, -3, ...; same pointer,
 * same id, so equality still holds). Passing the id back decodes
 * to the exact pointer bits. Any other negative value (an id this
 * process never issued), a non-integer or >2^53-1 is a defined
 * error, never a cast. NOD3 code cannot dereference a handle; it
 * can only store it, compare it and pass it back. The pointer is
 * NOT generation-checked: native capability is already arbitrary
 * native code (trusted FFI), so a forged integer is the
 * declarer's own promise, exactly like a wrong declared signature
 * in an unknown library. What validation buys is catching type
 * confusion (str/list/float in a handle slot) before the call
 * instead of inside foreign code.
 *
 * bytes: a NOD3 list of integers 0..255 copied into a temporary C
 * buffer (const unsigned char*) for the duration of the call, then
 * freed. Input-only: writes by the callee are lost, so the frontend
 * rejects bytes for known output-buffer parameters (fread, memcpy
 * destination, ...). Length is NOT implicit: declare a separate int
 * parameter, as the C prototype does. Empty list yields a non-null
 * 1-byte buffer so a zero-length write is well-defined. Cap 16 MiB.
 *
 * out handle: the wrapper passes &local (void**) and returns the
 * stored pointer to NOD3 after the call (see the frontend emitter
 * for the result shape). The local starts NULL, so a callee that
 * fails without storing yields handle 0, never garbage. */
static void** n3g_native_handle_registry=NULL;
static size_t n3g_native_handle_count=0;
static size_t n3g_native_handle_cap=0;
N3G_COLD double n3g_native_handle_encode(void* p){
    uintptr_t u=(uintptr_t)p;
    if(u<=9007199254740991ULL)return (double)u;
    for(size_t i=0;i<n3g_native_handle_count;++i)
        if(n3g_native_handle_registry[i]==p)
            return -(double)(i+2);
    if(n3g_native_handle_count>=n3g_native_handle_cap){
        size_t cap=n3g_native_handle_cap?n3g_native_handle_cap*2:16;
        void** grown=(void**)realloc(n3g_native_handle_registry,
                                     cap*sizeof(void*));
        if(!grown)n3g_error("native handle registry: out of memory");
        n3g_native_handle_registry=grown;
        n3g_native_handle_cap=cap;
    }
    n3g_native_handle_registry[n3g_native_handle_count]=p;
    return -(double)(n3g_native_handle_count++ + 2);
}
N3G_COLD void* n3g_native_handle_arg(N3GValue v,const char* name){
    if(v.kind!=N3G_NUMBER||floor(v.as.number)!=v.as.number||
       v.as.number<-9007199254740991.0||
       v.as.number>9007199254740991.0){
        char buf[192];
        snprintf(buf,sizeof(buf),
                 "native handle argument invalid: %.100s "
                 "(expected integer pointer, 0=NULL)",name);
        n3g_error(buf);
    }
    if(v.as.number<=-2.0){
        size_t index=(size_t)(-(long long)v.as.number-2);
        if(index>=n3g_native_handle_count){
            char buf[192];
            snprintf(buf,sizeof(buf),
                     "native handle argument invalid: %.100s "
                     "(unknown handle id, 0=NULL)",name);
            n3g_error(buf);
        }
        return n3g_native_handle_registry[index];
    }
    return (void*)(intptr_t)(long long)v.as.number;
}
N3G_COLD N3GValue n3g_native_handle_return(void* p){
    return n3g_num(n3g_native_handle_encode(p));
}
#define N3G_NATIVE_BYTES_MAX (16u*1024u*1024u)
N3G_COLD unsigned char* n3g_native_bytes_arg(N3GValue v,
                                             const char* name){
    if(v.kind!=N3G_LIST){
        char buf[192];
        snprintf(buf,sizeof(buf),
                 "native bytes argument must be a list of bytes "
                 "0-255: %.100s",name);
        n3g_error(buf);
    }
    size_t n=v.as.list->len;
    if(n>N3G_NATIVE_BYTES_MAX)
        n3g_error("native bytes argument too large (max 16 MiB)");
    unsigned char* buf=(unsigned char*)malloc(n?n:1);
    if(!buf)n3g_error("native bytes argument: out of memory");
    for(size_t i=0;i<n;++i){
        N3GValue item=v.as.list->data[i];
        if(item.kind!=N3G_NUMBER||floor(item.as.number)!=item.as.number||
           item.as.number<0.0||item.as.number>255.0){
            free(buf);
            char msg[192];
            snprintf(msg,sizeof(msg),
                     "native bytes argument element %zu is not a "
                     "byte 0-255: %.80s",i,name);
            n3g_error(msg);
        }
        buf[i]=(unsigned char)item.as.number;
    }
    return buf;
}
N3G_COLD void n3g_native_bytes_free(unsigned char* buf){free(buf);}

#endif /* NOD3_PACK_NATIVE_H */
