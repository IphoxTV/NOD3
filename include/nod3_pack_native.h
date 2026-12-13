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
    if(!strcmp(lib,"c")){
        /* The C library itself: symbols already in the process. */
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
             * Microsoft; declared divergence in TARGETS.md). Load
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

#endif /* NOD3_PACK_NATIVE_H */
