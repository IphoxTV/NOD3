/* NOD3 General v0.1: additive frontend to the existing numeric compiler.
   Typed annotations checked at runtime. Strict tokenization, scopes, functions,
   control flow, dynamic collections and basic file I/O. Emits portable C11. */
#ifndef NOD3_GENERAL_FRONTEND_H
#define NOD3_GENERAL_FRONTEND_H
#include <setjmp.h>
#include <stdarg.h>
#include <errno.h>
#include <stdint.h>
#if defined(_WIN32)
#include <io.h>
#include <fcntl.h>
#include <share.h>
#include <sys/stat.h>
#include <windows.h> /* GetModuleFileNameA: exe-relative std lookup */
#else
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h> /* _NSGetExecutablePath */
#endif
#endif

#define GP_MAXTOK 262144
#define GP_MAXFUNC 1024
#define GP_MAXARGS 24
#define GP_MAXVAR 2048
#define GP_MAXDEPTH 80
#define GP_MAXSOURCE (8*1024*1024)
#define GP_MAXTEMP 64
#define GP_MAXMOD 256
#define GP_MAXGRAPH 12
#define GP_MAXTYPE 256
#define GP_MAXFIELDS 24
#define GP_MAXPATH 512

enum { GP_END, GP_IDENT, GP_NUMBER, GP_STRING, GP_PUNCT };
/* synthetic: compiler-generated token (sugar/f-string), never user
 * source; a synthetic builtin call stays builtin even inside a scope
 * that shadows that builtin name with a local. local_call: call name
 * bound to a local/param at that point (marked before the capability
 * pass, which is otherwise name-based and fail-closed). */
/* Leva 4 (compiler peak memory): token text is interned in a
 * parser-owned arena and shared by every identical token, instead
 * of a 1024-byte inline buffer per token (~1048 B/token, copied by
 * every frontend pass). Token text is immutable: passes that used
 * to rewrite it in place now replace the pointer with the interned
 * new text. GP_TOKEN_TEXT_MAX preserves the old 1024-byte limit. */
#define GP_TOKEN_TEXT_MAX 1024
typedef struct { const char* s; int kind,line,col,file_id,synthetic,local_call; } GPToken;
typedef struct {char name[64],ret[64],params[GP_MAXARGS][64],types[GP_MAXARGS][64];int nargs,body,body_end,local_slots,native_sig,env_native,reachable;int is_native_decl;char native_lib[64],native_symbol[64],native_known[16];} GPFunc;
typedef struct {char name[64],cname[48],type[64];int depth,mutable,native,nonneg;} GPVar; /* native: 0 boxed slot, 1 double (num), 2 bool int, 3 int64 (int) */
typedef struct {char name[64];int fields;char names[GP_MAXFIELDS][64], types[GP_MAXFIELDS][64];} GPType;
typedef struct {char alias[64];char path[GP_MAXPATH];N3Module* mod;int inputs;} GPGraph;
typedef struct {char* data;size_t len,cap;} GPBuffer;
typedef struct {int owner_file;char alias[64],target_ns[64];} GPImportAlias;
/* M9 capability categories (bitmask). Declaration in the root file only:
 *   capabilities file_read "data", file_write "out", env, process;
 * No declaration = legacy full access. A declaration denies every
 * category it does not name, at compile time, on both backends. */
enum { GP_CAP_FILE_READ=1, GP_CAP_FILE_WRITE=2, GP_CAP_ENV=4,
       GP_CAP_PROCESS=8, GP_CAP_NETWORK=16, GP_CAP_STDIN=32,
       GP_CAP_NATIVE=64, GP_CAP_GRAPHICS=128,
       GP_CAP_THREAD=256 }; /* M14 native/graphics + thread pack */
/* M14 native declarations collected by the token pass in
 * nod3_capabilities.h (root file only, max 64). */
#define GP_MAXNATIVE 64
typedef struct {char name[64],ret[64],params[8][64],types[8][64];
                char lib[64],symbol[64];int nargs,line,file_id;
                /* Leva5: known libc/libm true signature, encoded
                 * ret ':' params ['.'] with classes d/f/i/u/l/p/v/e
                 * (double/float/int32/uint32/int64/pointer/void/
                 * long double); empty when the symbol is not in the
                 * known table (declared signature trusted as-is). */
                char known[16];
                /* FFI front: the declared signature as written
                 * (handle/bytes/out handle), filled by the
                 * pre/postprocess around the capability pass, which
                 * only knows num/int/bool/str/nil and therefore sees
                 * handle/out as int and bytes as str. After the
                 * postprocess, ret/params/types/nargs above are the
                 * CALLER-visible signature (out parameters removed,
                 * ret list/handle when outs are returned), while
                 * orig_* + out_mask are the C signature the wrapper
                 * emitter calls through. orig_types[j] is "handle"
                 * for an out parameter too; out_mask bit j says the
                 * C type is void** and the caller passes nothing. */
                char orig_ret[64],orig_types[8][64];
                int orig_nargs,out_mask;} GPNativeDecl;
/* Declared native signatures as written, recorded by the FFI
 * preprocess before the capability pass rewrites the tokens. */
typedef struct {char name[64],ret[64],types[8][64];
                int nargs,out_mask;} GPNativeOrig;
#define GP_CAP_MAXROOTS 8
typedef struct {GPToken* ts;int size,pos,tok_cap;GPFunc funcs[GP_MAXFUNC];int nf;GPGraph graphs[GP_MAXGRAPH];int ng;GPType types[GP_MAXTYPE];int nt;GPVar vars[GP_MAXVAR];int nv,depth,loops,serial,slot_used,loop_slot_floor[GP_MAXDEPTH],current_function,temp_count,current_file,files; unsigned char slot_native[GP_MAXVAR]; char filenames[GP_MAXMOD][GP_MAXPATH];char file_identity[GP_MAXMOD][1024]; GPBuffer out; jmp_buf abort; char error[512];void** temps;int ntemps,maxtemps;char file_ns[GP_MAXMOD][64];GPImportAlias aliases[GP_MAXMOD*4];int alias_count;char import_stack[12][1024];int import_stack_size;void* pending_allocation;
 int cap_declared,cap_mask,cap_rootless_mask;
 int inf_spent; /* blocco B inference prescan budget spent */
 /* Agent intent (unsupervised LLM programs): budgets + host allowlist.
  * Defaults applied by the intent pass when `intent agent` is declared. */
 int agent_declared,agent_seed_set;
 int has_dispatch1_pair; /* typed int->pair dispatch emitted */
 long long agent_time_ms,agent_ops,agent_memory_kb,agent_output_bytes,agent_seed;
 char agent_hosts[8][128];int agent_nhosts;
 GPNativeDecl native_decls[GP_MAXNATIVE];int n_native_decls;
 GPNativeOrig native_orig[GP_MAXNATIVE];int n_native_orig;
 char cap_roots[2][GP_CAP_MAXROOTS][256];int cap_nroots[2];
 /* MATURITA2 blocco D: anchored roots ("./data" in the declaration)
  * resolve against the main source directory, not the process cwd.
  * cap_anchor[kind][i] marks cap_roots[kind][i]; after the capability
  * pass an anchored root is stored as "@/data" so backends that do
  * not implement anchoring deny it (fail closed) instead of silently
  * reinterpreting it cwd-relative. cap_srcdir is the absolute main
  * source directory captured at compile time. */
 int cap_anchor[2][GP_CAP_MAXROOTS];char cap_srcdir[1024];
 /* SUPERARE blocco1 codegen state, reset per function. */
 int scalar_count,fn_uses_boxed,fn_max_temp,fn_max_scalar;
 int last_stmt_line; /* blocco A2: missing-return position */
 int fn_enter_line; /* perf: frame line enter already stored */
 int dt_count,bt_count,it_count,fn_max_dt,fn_max_bt,fn_max_it;
 char proven_list[GP_MAXDEPTH][64],proven_index[GP_MAXDEPTH][64];
 int n_proven;
 /* Interned token text (leva 4): open-addressing set + arena blocks,
  * owned by the parser, freed by gp_intern_free at entry cleanup.
  * Deliberately not in the temps registry: gp_temps_release_to()
  * frees per-statement temps and must never free live token text. */
 const char** intern_slots;int intern_cap,intern_count;
 void* intern_blocks;char* intern_next;size_t intern_left;} GPParser;
static int gp_d_any_anchor(GPParser* p,int kind); /* blocco D, below */

static void gp_fail(GPParser* p,const char* detail) {
    int k=p->pos<p->size?p->pos:p->size-1;
    /* Every diagnostic carries a machine-readable repair suffix:
     * sites with a mechanical fix or a specific hint embed
     * repair:{...} in detail; the rest get a generic hint here so
     * the repair loop (tools/nod3_agent.py) never faces a bare
     * error it cannot classify. Detail is truncated before the
     * suffix, never through it, so the JSON stays parseable. */
    const char* suffix=strstr(detail," repair:{")?""
        :" repair:{\"action\":\"hint\",\"text\":\"no mechanical "
          "repair: fix the error described\"}";
    if(k<0 || !p->ts){snprintf(p->error,sizeof(p->error),
        "lexical error: %.300s%s",detail,suffix);longjmp(p->abort,1);}
    int id=p->ts[k].file_id;
    if(id<0||id>=p->files)id=p->current_file;
    snprintf(p->error,sizeof(p->error),"%.80s:%d:%d: %.300s%s near '%.*s'",
             id>=0&&id<p->files?p->filenames[id]:"<source>",
             p->ts[k].line,p->ts[k].col,detail,suffix,16,
             p->ts[k].s?p->ts[k].s:"");
    longjmp(p->abort,1);
}
static void gp_copy_checked(GPParser* p,char* dest,size_t capacity,const char* source) {
    if(!source)source=""; /* zeroed token slot read as "" pre-interning */
    size_t size=strlen(source);
    if(size>=capacity)gp_fail(p,"identifier or path exceeds destination buffer");
    memcpy(dest,source,size+1);
}
/* Intern token text: identical strings share one arena copy for the
 * whole compilation (all modules and passes), so token arrays are
 * 32 B/token and repeated keywords/names cost no extra text. */
static unsigned gp_intern_hash(const char* s,size_t len){
    unsigned h=2166136261u;
    for(size_t i=0;i<len;++i){h^=(unsigned char)s[i];h*=16777619u;}
    return h;
}
static const char* gp_intern_n(GPParser* p,const char* s,size_t len){
    if(!p->intern_cap||(p->intern_count+1)*10>=p->intern_cap*7){
        int cap=p->intern_cap?p->intern_cap*2:1024;
        const char** slots=(const char**)calloc((size_t)cap,sizeof(char*));
        if(!slots)gp_fail(p,"out of memory interning token text");
        for(int i=0;i<p->intern_cap;++i){
            const char* old=p->intern_slots[i];
            if(!old)continue;
            unsigned at=gp_intern_hash(old,strlen(old))&(unsigned)(cap-1);
            while(slots[at])at=(at+1)&(unsigned)(cap-1);
            slots[at]=old;
        }
        free(p->intern_slots);p->intern_slots=slots;p->intern_cap=cap;
    }
    unsigned mask=(unsigned)(p->intern_cap-1);
    unsigned at=gp_intern_hash(s,len)&mask;
    while(p->intern_slots[at]){
        const char* old=p->intern_slots[at];
        if(strlen(old)==len&&!memcmp(old,s,len))return old;
        at=(at+1)&mask;
    }
    if(len+1>p->intern_left){
        size_t block=len+1+16>65536?len+1+16:65536;
        void* mem=malloc(block);
        if(!mem)gp_fail(p,"out of memory interning token text");
        *(void**)mem=p->intern_blocks;p->intern_blocks=mem;
        p->intern_next=(char*)mem+16;p->intern_left=block-16;
    }
    char* copy=p->intern_next;
    memcpy(copy,s,len);copy[len]=0;
    p->intern_next+=len+1;p->intern_left-=len+1;
    p->intern_slots[at]=copy;p->intern_count++;
    return copy;
}
static const char* gp_intern(GPParser* p,const char* s){
    return gp_intern_n(p,s,strlen(s));
}
/* Replace a token's text, keeping the old inline-buffer limit and
 * its error message. */
static void gp_token_set(GPParser* p,GPToken* tok,const char* s){
    if(strlen(s)>=GP_TOKEN_TEXT_MAX)
        gp_fail(p,"identifier or path exceeds destination buffer");
    tok->s=gp_intern(p,s);
}
static void gp_intern_free(GPParser* p){
    free(p->intern_slots);p->intern_slots=NULL;
    p->intern_cap=0;p->intern_count=0;
    void* block=p->intern_blocks;
    while(block){void* next=*(void**)block;free(block);block=next;}
    p->intern_blocks=NULL;p->intern_next=NULL;p->intern_left=0;
}
/* All importer allocations must be owned across gp_fail() longjmp paths.
 * The existing temporary registry also owns module text and token arrays. */
static void* gp_track(GPParser* p,void* v){
    if(!v)gp_fail(p,"out of memory");
    if(p->ntemps==p->maxtemps){int count=p->maxtemps?p->maxtemps*2:512;
        void** next=(void**)realloc(p->temps,(size_t)count*sizeof(void*));
        if(!next){
            /* Keep v alive until diagnostics finish: p->ts can refer to it. */
            p->pending_allocation=v;
            gp_fail(p,"out of memory tracking allocations");
        }
        p->temps=next;p->maxtemps=count;}
    p->temps[p->ntemps++]=v;return v;
}
static void gp_release(GPParser* p,void* v){
    if(!v)return;
    for(int i=p->ntemps-1;i>=0;--i)if(p->temps[i]==v){
        p->temps[i]=NULL;free(v);return;
    }
    gp_fail(p,"internal allocation tracking error");
}
/* AUDIT2-SEC: release only when the allocation is in the registry
 * (superseded token arrays may be caller-owned, e.g. ctx.all). */
static void gp_release_if_tracked(GPParser* p,void* v){
    if(!v)return;
    for(int i=p->ntemps-1;i>=0;--i)if(p->temps[i]==v){
        p->temps[i]=NULL;free(v);return;
    }
}
/* Free every temp allocated since mark. Codegen expression strings
 * are consumed (copied into the output buffer) within the statement
 * that allocated them; retaining them for the whole compilation made
 * peak memory quadratic in program size (8000 statements: ~350 MB). */
static void gp_temps_release_to(GPParser* p,int mark){
    if(mark<0)mark=0;
    for(int i=p->ntemps-1;i>=mark;--i){free(p->temps[i]);p->temps[i]=NULL;}
    if(p->ntemps>mark)p->ntemps=mark;
}
static void* gp_tracked_realloc(GPParser* p,void* v,size_t size){
    for(int i=p->ntemps-1;i>=0;--i)if(p->temps[i]==v){
        void* next=realloc(v,size);
        if(next)p->temps[i]=next;
        return next;
    }
    gp_fail(p,"internal realloc tracking error");return NULL;
}
static void* gp_temp(GPParser* p,size_t n){
    return gp_track(p,malloc(n?n:1));
}
static char* gp_fmt(GPParser* p,const char* fmt,...) {
    char probe[2];va_list ap;va_start(ap,fmt);int n=vsnprintf(probe,sizeof(probe),fmt,ap);va_end(ap);
    if(n<0||n>300000)gp_fail(p,"expression too long");
    char* out=(char*)gp_temp(p,(size_t)n+1);
    va_start(ap,fmt);vsnprintf(out,(size_t)n+1,fmt,ap);va_end(ap);return out;
}
static void gp_emit(GPParser* p,const char* fmt,...) {
    char probe[2];va_list ap;va_start(ap,fmt);int n=vsnprintf(probe,sizeof(probe),fmt,ap);va_end(ap);
    if(n<0||(size_t)n>33554432u-p->out.len)gp_fail(p,"generated file too large");
    size_t required=p->out.len+(size_t)n+1;
    if(required>p->out.cap) {size_t cap=p->out.cap?p->out.cap:4096;while(cap<required)cap*=2;
        char* next=(char*)realloc(p->out.data,cap);if(!next)gp_fail(p,"out of memory");p->out.data=next;p->out.cap=cap;}
    va_start(ap,fmt);vsnprintf(p->out.data+p->out.len,p->out.cap-p->out.len,fmt,ap);p->out.len+=(size_t)n;va_end(ap);
}
static int gp_ident_start(int c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';}
static int gp_ident_continue(int c){return gp_ident_start(c)||(c>='0'&&c<='9');}
static void gp_token_reserve(GPParser* p){
    if(p->size<p->tok_cap)return;
    int cap=p->tok_cap?(p->tok_cap<1024?p->tok_cap*2:p->tok_cap+p->tok_cap/2):256;
    GPToken* next=(GPToken*)gp_tracked_realloc(p,p->ts,(size_t)cap*sizeof(GPToken));
    if(!next)gp_fail(p,"out of memory growing token array");
    p->ts=next;p->tok_cap=cap;
}
/* Blocco A2: string interpolation f"...{expr}..." and the result
 * propagation operator '?' (desugared in the sugar pass below).
 * Interpolation is lexed straight into core tokens --
 *   f"totale {x} di {y}"  ->  ("totale " + str(x) + " di " + str(y))
 * -- so General C11 and PE64 IR79 consume identical tokens, no
 * new builtin and no runtime change. {{ and }} are literal
 * braces, \{ and \} too; a single } is an error. The expression
 * is any expression (nested strings, map literals and nested
 * f-strings included); there is no format spec: str() semantics
 * apply (num %.15g, bool true/false, nil, list/map as <list:n>).
 * Only an adjacent f" starts interpolation: a variable named f
 * followed by a string was already a parse error, so existing
 * programs are unaffected. */
static void gp_lex_emit(GPParser* p,int kind,const char* text,
                        int line,int col){
    if(p->size>=GP_MAXTOK)gp_fail(p,"too many tokens");
    gp_token_reserve(p);
    p->pos=p->size;
    GPToken* t=&p->ts[p->size++];
    t->kind=kind;t->line=line;t->col=col;t->file_id=p->current_file;
    t->synthetic=0;t->local_call=0;t->s=NULL;
    gp_token_set(p,t,text);
}
/* Length of the f-string starting at s (s[0]=='f', s[1]=='"'),
 * or -1 when unterminated/malformed. Used to skip nested
 * f-strings while matching an interpolation brace. */
static int gp_fstring_scan(const char* s,int depth){
    if(depth>8)return -1;
    int i=2;
    while(s[i]&&s[i]!='"'){
        if(s[i]=='\n'||s[i]=='\r')return -1;
        if(s[i]=='\\'){
            if(!strchr("nrt\\\"{}",s[i+1]))return -1;
            i+=2;continue;
        }
        if(s[i]=='{'){
            if(s[i+1]=='{'){i+=2;continue;}
            int d=1,j=i+1;
            while(s[j]&&d){
                if(s[j]=='\n'||s[j]=='\r')return -1;
                if(s[j]=='f'&&s[j+1]=='"'){
                    int used=gp_fstring_scan(s+j,depth+1);
                    if(used<0)return -1;
                    j+=used;continue;
                }
                if(s[j]=='"'){
                    j++;
                    while(s[j]&&s[j]!='"'){
                        if(s[j]=='\n')return -1;
                        if(s[j]=='\\')j++;
                        if(s[j])j++;
                    }
                    if(s[j]!='"')return -1;
                    j++;continue;
                }
                if(s[j]=='{')d++;
                else if(s[j]=='}'){d--;if(!d)break;}
                j++;
            }
            if(d)return -1;
            i=j+1;continue;
        }
        if(s[i]=='}'){
            if(s[i+1]=='}'){i+=2;continue;}
            return -1;
        }
        i++;
    }
    return s[i]=='"'?i+1:-1;
}
static void gp_lex(GPParser* p,const char* input,int line,int col,
                   int depth,int* end_line,int* end_col);
/* Lex one f-string at s, emitting core tokens; returns the
 * number of source characters consumed. */
static int gp_lex_fstring(GPParser* p,const char* s,int line,int col,
                          int depth){
    if(depth>8)gp_fail(p,"interpolation nesting limit");
    if(gp_fstring_scan(s,depth)<0)
        gp_fail(p,"malformed f-string repair:{\"action\":\"hint\","
            "\"text\":\"f\\\"...{expr}...\\\" with {{ and }} for "
            "literal braces\"}");
    gp_lex_emit(p,GP_PUNCT,"(",line,col);
    char part[1024];int pn=1;part[0]='"';
    int need_plus=0,emitted=0,i=2;
    while(s[i]!='"'){
        if(s[i]=='\\'){
            if(s[i+1]=='{'||s[i+1]=='}'){
                if(pn+2>=(int)sizeof(part))gp_fail(p,"string too long");
                part[pn++]=s[i+1];i+=2;continue;
            }
            if(pn+3>=(int)sizeof(part))gp_fail(p,"string too long");
            part[pn++]=s[i];part[pn++]=s[i+1];i+=2;continue;
        }
        if(s[i]=='{'&&s[i+1]=='{'){
            if(pn+2>=(int)sizeof(part))gp_fail(p,"string too long");
            part[pn++]='{';i+=2;continue;
        }
        if(s[i]=='}'){ /* scan proved it is }} */
            if(pn+2>=(int)sizeof(part))gp_fail(p,"string too long");
            part[pn++]='}';i+=2;continue;
        }
        if(s[i]=='{'){
            if(pn>1){
                part[pn++]='"';part[pn]=0;
                if(need_plus)gp_lex_emit(p,GP_PUNCT,"+",line,col+i);
                gp_lex_emit(p,GP_STRING,part,line,col+i);
                need_plus=1;emitted=1;pn=1;
            }
            int d=1,j=i+1;
            while(d){
                if(s[j]=='f'&&s[j+1]=='"'){
                    j+=gp_fstring_scan(s+j,depth+1);continue;
                }
                if(s[j]=='"'){
                    j++;
                    while(s[j]!='"'){if(s[j]=='\\')j++;j++;}
                    j++;continue;
                }
                if(s[j]=='{')d++;
                else if(s[j]=='}'){d--;if(!d)break;}
                j++;
            }
            int elen=j-(i+1);
            int blank=1;
            for(int k=0;k<elen;++k)
                if(!isspace((unsigned char)s[i+1+k]))blank=0;
            if(blank)gp_fail(p,"empty interpolation in f-string");
            if(elen>8192)gp_fail(p,"interpolation too long");
            char* expr=(char*)gp_temp(p,(size_t)elen+1);
            memcpy(expr,s+i+1,(size_t)elen);expr[elen]=0;
            if(need_plus)gp_lex_emit(p,GP_PUNCT,"+",line,col+i);
            gp_lex_emit(p,GP_IDENT,"str",line,col+i);
            p->ts[p->size-1].synthetic=1; /* generated str() call */
            gp_lex_emit(p,GP_PUNCT,"(",line,col+i);
            gp_lex(p,expr,line,col+i+1,depth+1,NULL,NULL);
            gp_lex_emit(p,GP_PUNCT,")",line,col+j);
            need_plus=1;emitted=1;i=j+1;continue;
        }
        if(pn+2>=(int)sizeof(part))gp_fail(p,"string too long");
        part[pn++]=s[i++];
    }
    if(pn>1){
        part[pn++]='"';part[pn]=0;
        if(need_plus)gp_lex_emit(p,GP_PUNCT,"+",line,col+i);
        gp_lex_emit(p,GP_STRING,part,line,col+i);
        emitted=1;
    }
    if(!emitted)gp_lex_emit(p,GP_STRING,"\"\"",line,col);
    gp_lex_emit(p,GP_PUNCT,")",line,col+i);
    return i+1;
}
static void gp_lex(GPParser* p,const char* input,int line,int col,
                   int depth,int* end_line,int* end_col) {
    const char* s=input;
    while(*s){
        if(*s=='\r'){s++;continue;}if(*s=='\n'){s++;line++;col=1;continue;}
        if(isspace((unsigned char)*s)){s++;col++;continue;}
        if(*s=='#'||(s[0]=='/'&&s[1]=='/')){while(*s&&*s!='\n'){s++;col++;}continue;}
        if(s[0]=='f'&&s[1]=='"'){
            int used=gp_lex_fstring(p,s,line,col,depth);
            s+=used;col+=used;continue;
        }
        if(p->size>=GP_MAXTOK)gp_fail(p,"too many tokens");
        gp_token_reserve(p);
        p->pos=p->size; GPToken* t=&p->ts[p->size++];t->line=line;t->col=col;t->file_id=p->current_file;t->synthetic=0;t->local_call=0;t->s=NULL;
        /* Build in a stack buffer, intern on success. On a lexical
         * error the partial text is interned first so gp_fail's
         * "near '...'" names exactly what the old inline buffer
         * held at that point. */
        char text[GP_TOKEN_TEXT_MAX];
        int n=0;const char* begin=s;
        if(gp_ident_start((unsigned char)*s)){
            t->kind=GP_IDENT;while(gp_ident_continue((unsigned char)*s)){if(n>=63){text[n]=0;t->s=gp_intern(p,text);gp_fail(p,"identifier too long");}text[n++]=*s++;}
        }else if(isdigit((unsigned char)*s)||(*s=='.'&&isdigit((unsigned char)s[1]))){
            char* end;double v=strtod(s,&end);
            if(end==s||!isfinite(v)){snprintf(text,sizeof(text),"%.80s",s);
                t->s=gp_intern(p,text);
                gp_fail(p,"invalid number (finite num only)");}
            n=(int)(end-s);if(n>=GP_TOKEN_TEXT_MAX)gp_fail(p,"number too long");memcpy(text,s,(size_t)n);s=end;t->kind=GP_NUMBER;
        }else if(*s=='"'){
            t->kind=GP_STRING;text[n++]=*s++;
            while(*s&&*s!='"'){
                if(*s=='\n'||*s=='\r'){text[n]=0;t->s=gp_intern(p,text);gp_fail(p,"newline in string");}
                if(*s=='\\') {if(s[1]!='n'&&s[1]!='r'&&s[1]!='t'&&s[1]!='\\'&&s[1]!='"'){text[n]=0;t->s=gp_intern(p,text);gp_fail(p,"unsupported string escape");}
                    if(n+2>=GP_TOKEN_TEXT_MAX){text[n]=0;t->s=gp_intern(p,text);gp_fail(p,"string too long");}
                text[n++]=*s++;text[n++]=*s++;continue;}
                if(n+2>=GP_TOKEN_TEXT_MAX){text[n]=0;t->s=gp_intern(p,text);gp_fail(p,"string too long");}
                text[n++]=*s++;
            }
            if(*s!='"'){text[n]=0;t->s=gp_intern(p,text);gp_fail(p,"unterminated string");}
            text[n++]=*s++;
        }else{
            t->kind=GP_PUNCT;const char* two[]={"==","!=","<=",">=","&&","||","->","+=","-=","*=","/=","%=",NULL};int found=0;
            for(int i=0;two[i];++i)if(s[0]==two[i][0]&&s[1]==two[i][1]){text[0]=*s++;text[1]=*s++;n=2;found=1;break;}
            if(!found){
                if(!strchr("+-*/%(){}[],:;=!<>.?",*s)){
                    /* AUDIT2-SEC ergonomics: name the usual culprits
                     * instead of a bare 'unexpected character'. */
                    if(*s=='\'')snprintf(text,sizeof(text),"'");
                    else if((unsigned char)*s>=128)
                        snprintf(text,sizeof(text),"<non-ascii>");
                    else snprintf(text,sizeof(text),"%c",*s);
                    t->s=gp_intern(p,text);
                    if(*s=='\'')gp_fail(p,"single-quoted strings do not "
                        "exist repair:{\"action\":\"hint\","
                        "\"text\":\"use double quotes: \\\"text\\\"\"}");
                    if((unsigned char)*s>=128)gp_fail(p,"non-ASCII "
                        "character outside a string (identifiers are "
                        "[A-Za-z_][A-Za-z0-9_]*)");
                    if(*s=='&'||*s=='|')gp_fail(p,"unexpected character "
                        "repair:{\"action\":\"hint\",\"text\":"
                        "\"logical operators are and/or (or &&/||)\"}");
                    gp_fail(p,"unexpected character");
                }
                text[n++]=*s++;}
        }
        text[n]='\0';t->s=gp_intern_n(p,text,(size_t)n);col+=(int)(s-begin);
    }
    if(end_line)*end_line=line;
    if(end_col)*end_col=col;
}
static void gp_tokens(GPParser* p,const char* input) {
    p->tok_cap=256;
    p->ts=(GPToken*)gp_track(p,calloc((size_t)p->tok_cap,sizeof(GPToken)));
    int line=1,col=1;
    gp_lex(p,input,1,1,0,&line,&col);
    gp_token_reserve(p);
    GPToken* end=&p->ts[p->size++];end->kind=GP_END;
    end->line=line;end->col=col;end->file_id=p->current_file;
    end->synthetic=0;end->local_call=0;end->s=NULL;
    gp_token_set(p,end,"<eof>");
    p->pos=0;
}
static int gp_is(GPParser* p,const char* s){return strcmp(p->ts[p->pos].s,s)==0;}
static int gp_take(GPParser* p,const char* s){if(gp_is(p,s)){p->pos++;return 1;}return 0;}
static void gp_expect(GPParser* p,const char* s){if(!gp_take(p,s)){char msg[256];
    /* SUPERARE blocco2: machine-readable repairs for common LLM
     * errors, applied mechanically by tools/nod3_agent.py repair. */
    if(!strcmp(s,";")&&!strcmp(p->ts[p->pos].s,"="))snprintf(msg,sizeof(msg),
        "expected ';' repair:{\"action\":\"hint\",\"text\":"
        "\"index assignment is a statement: a[i] = v; or m[k] = v;\"}");
    else if(!strcmp(s,";"))snprintf(msg,sizeof(msg),
        "expected ';' repair:{\"action\":\"insert_before\",\"text\":\";\"}");
    else snprintf(msg,sizeof(msg),"expected '%s'",s);
    gp_fail(p,msg);}}
static const char* gp_builtins[]={"print","str","type","list","map","push","get","set","len","has","assert","read_text","write_text","try_read_text","try_write_text","split","join","lower","contains","slice","keys","range","sqrt","abs","floor","ceil","args","file_exists","env","append_text","read_stdin","gc","memory_used","try_parse_int","try_write_text_atomic","try_claim_file_lock",
 /* M9 system (14): filesystem, environment, time, process. */
 "try_list_dir","try_mkdir","try_remove_dir","try_remove_file","try_rename","try_stat","try_set_env","try_cwd","now_epoch","monotonic","sleep_ms","getpid","try_run","exit",
 /* M10 network (4): TCP client, capability network. */
 "try_tcp_connect","try_tcp_send","try_tcp_recv","try_tcp_close",
 /* M13 binary file I/O (2) + TCP server (2). */
 "try_read_bytes","try_write_bytes","try_tcp_listen","try_tcp_accept",
 /* M13 numeric (14): trig/hyperbolic/log/exp/pow, both backends. */
 "sin","cos","tan","asin","acos","atan","atan2","sinh","cosh","tanh","log","log10","exp","pow",
 /* M14 capability packs + event readiness (7, General only). */
 "try_poll","try_https_request","try_sqlite_available",
 "try_sqlite_open","try_sqlite_exec","try_sqlite_query",
 "try_sqlite_close",
 /* M14 Blocco B graphics pack (5, General only). */
 "try_gfx_open","try_gfx_draw","try_gfx_present","try_gfx_save",
 "try_gfx_close","try_gfx_clipboard",
 /* M14 Blocco C dense numeric arrays (6, General only). */
 "try_arr_create","try_arr_op","try_arr_stats","try_arr_shape",
 "try_arr_get","try_arr_close",
 /* SUPERARE blocco 5: binary TCP (WebSocket frames carry NUL/mask
  * bytes a str cannot). General-only, like the M14 packs. */
 "try_tcp_send_bytes","try_tcp_recv_bytes",
 /* Thread pack (7, General only, capability thread): real OS
  * threads, values cross by deep copy (docs/thread.md). */
 "try_thread_spawn","try_thread_join","try_thread_cancel",
 "try_thread_channel","try_thread_send","try_thread_recv",
 "try_thread_close",NULL};
/* Shared by the frontend and the closure desugar pass, whichever
 * validates first: common LLM alias errors carry a mechanical
 * repair:{...} suffix for tools/nod3_agent.py repair. */
/* MATURITA blocco3: did-you-mean. Damerau-Levenshtein (transposition
 * counts 1: prnit->print) over in-scope names first (vars, functions,
 * builtins, record types, graphs), then a token scan of declarations
 * (the closure pass runs before signatures/vars exist, and a typo
 * inside a lambda may mean an outer local). Suggestion only: the
 * repair payload renames the one occurrence at the error position. */
static int gp_edit_distance(const char* a,const char* b){
    int la=(int)strlen(a),lb=(int)strlen(b);
    if(la>63||lb>63)return 99;
    int d[64][64];
    for(int i=0;i<=la;++i)d[i][0]=i;
    for(int j=0;j<=lb;++j)d[0][j]=j;
    for(int i=1;i<=la;++i)for(int j=1;j<=lb;++j){
        int cost=a[i-1]==b[j-1]?0:1;
        int best=d[i-1][j]+1;
        if(d[i][j-1]+1<best)best=d[i][j-1]+1;
        if(d[i-1][j-1]+cost<best)best=d[i-1][j-1]+cost;
        if(i>1&&j>1&&a[i-1]==b[j-2]&&a[i-2]==b[j-1]&&
           d[i-2][j-2]+1<best)best=d[i-2][j-2]+1;
        d[i][j]=best;
    }
    return d[la][lb];
}
typedef struct {char name[64];int dist,prefix;} GpSuggest;
static void gp_suggest_consider(GpSuggest* best,const char* name,
                                const char* cand){
    if(!cand||!cand[0]||!strcmp(name,cand))return;
    if(cand[0]=='_'&&cand[1]=='_')return; /* synthetic __for/__lambda */
    int dist=gp_edit_distance(name,cand);
    int limit=(int)strlen(name)>=9?3:(int)strlen(name)>=5?2:1;
    if(dist>limit)return;
    int prefix=0;
    while(name[prefix]&&name[prefix]==cand[prefix])prefix++;
    if(!best->name[0]||dist<best->dist||
       (dist==best->dist&&prefix>best->prefix)){
        snprintf(best->name,sizeof(best->name),"%s",cand);
        best->dist=dist;best->prefix=prefix;
    }
}
static void gp_suggest_scan(GPParser* p,const char* name,GpSuggest* best){
    if(!p->ts)return;
    for(int i=0;i+1<p->size;++i){
        const char* t=p->ts[i].s;
        if((!strcmp(t,"fn")||!strcmp(t,"type")||!strcmp(t,"let")||
            !strcmp(t,"var"))&&p->ts[i+1].kind==GP_IDENT)
            gp_suggest_consider(best,name,p->ts[i+1].s);
        if(!strcmp(t,"fn")){
            /* parameter names: first ident after '(' or ',' */
            int j=i+1;
            if(j<p->size&&p->ts[j].kind==GP_IDENT)j++;
            if(j<p->size&&!strcmp(p->ts[j].s,"(")){
                int depth=0;
                for(int k=j;k<p->size;++k){
                    if(!strcmp(p->ts[k].s,"("))depth++;
                    else if(!strcmp(p->ts[k].s,")")){depth--;if(!depth)break;}
                    else if(depth==1&&p->ts[k].kind==GP_IDENT&&
                            (!strcmp(p->ts[k-1].s,"(")||
                             !strcmp(p->ts[k-1].s,",")))
                        gp_suggest_consider(best,name,p->ts[k].s);
                }
            }
        }
    }
}
/* kind: 0 variable, 1 function. Returns 1 and fills out[64]. */
static int gp_suggest(GPParser* p,const char* name,int kind,char out[64]){
    GpSuggest best;best.name[0]=0;best.dist=99;best.prefix=-1;
    if(kind==0){
        for(int i=0;i<p->nv;++i)gp_suggest_consider(&best,name,p->vars[i].name);
        for(int i=0;i<p->nf;++i)gp_suggest_consider(&best,name,p->funcs[i].name);
        for(int i=0;gp_builtins[i];++i)gp_suggest_consider(&best,name,gp_builtins[i]);
        gp_suggest_consider(&best,name,"nil");
        gp_suggest_consider(&best,name,"true");
        gp_suggest_consider(&best,name,"false");
    }else{
        for(int i=0;i<p->nf;++i)gp_suggest_consider(&best,name,p->funcs[i].name);
        for(int i=0;gp_builtins[i];++i)gp_suggest_consider(&best,name,gp_builtins[i]);
        for(int i=0;i<p->nt;++i)gp_suggest_consider(&best,name,p->types[i].name);
        for(int i=0;i<p->ng;++i)gp_suggest_consider(&best,name,p->graphs[i].alias);
        for(int i=0;i<p->nv;++i)gp_suggest_consider(&best,name,p->vars[i].name);
    }
    if(!best.name[0])gp_suggest_scan(p,name,&best);
    if(!best.name[0])return 0;
    snprintf(out,64,"%s",best.name);return 1;
}
static void gp_fail_undefined_function(GPParser* p,const char* name){
    const char* alias=NULL;const char* imp=NULL;
    if(!strcmp(name,"sort")){alias="sort_num";imp="std/sort.n3";}
    else if(!strcmp(name,"append")||!strcmp(name,"push_back"))alias="push";
    else if(!strcmp(name,"length")||!strcmp(name,"size"))alias="len";
    else if(!strcmp(name,"println"))alias="print";
    else if(!strcmp(name,"elif")||!strcmp(name,"switch")||
            !strcmp(name,"int")||!strcmp(name,"float")||
            !strcmp(name,"dict")||!strcmp(name,"bool")){
        const char* hint=!strcmp(name,"elif")?"use else if":
            !strcmp(name,"switch")?"no switch: use if / else if / else":
            !strcmp(name,"int")?"parse with try_parse_int(s) (result) or parse_int_or(s, fallback) (import idiom); truncate with floor(x)":
            !strcmp(name,"float")?"parse with parse_num(s) (import format) or parse_num_or(s, fallback) (import idiom)":
            !strcmp(name,"dict")?"use a map literal {\"k\": v} or map()":
            "no bool(): compare explicitly, e.g. x != nil";
        char msg[512];snprintf(msg,sizeof(msg),
            "undefined function '%.63s' repair:{\"action\":\"hint\","
            "\"text\":\"%s\"}",name,hint);
        gp_fail(p,msg);
    }
    else {
        /* A real std function used without its import: name the
           module instead of suggesting a near-miss internal. */
        static const struct {const char* fn;const char* imp;} stdfns[]={
            {"parse_json","std/json.n3"},{"to_json","std/json.n3"},
            {"parse_csv","std/csv.n3"},{"to_csv","std/csv.n3"},
            {"sort_num","std/sort.n3"},{"sort_str","std/sort.n3"},
            {"sort_num_desc","std/sort.n3"},
            {"words","std/idiom.n3"},{"lines","std/idiom.n3"},
            {"group_by","std/idiom.n3"},{"count_by","std/idiom.n3"},
            {"sort_by","std/idiom.n3"},{"parse_int_or","std/idiom.n3"},
            {"result_ok","std/bytes.n3"},{"result_err","std/bytes.n3"},
            {"trim","std/text.n3"},{"upper","std/text.n3"},
            {"starts_with","std/text.n3"},{"ends_with","std/text.n3"},
            {"sha256","std/hash.n3"},{"sha1","std/hash.n3"},
            {"base64_encode","std/encoding.n3"},
            {"base64_decode","std/encoding.n3"},
            {"regex_search","std/regex.n3"},
            {"regex_match","std/regex.n3"},
            {"regex_replace","std/regex.n3"},
            {"format_num","std/format.n3"},{"parse_num","std/format.n3"},
            {"format_grouped_dec","std/format.n3"},
            {"path_join","std/path.n3"},{"glob_match","std/path.n3"},
            {"fs_glob","std/fs.n3"},{"fs_walk","std/fs.n3"},
            {"fs_mkdir_p","std/fs.n3"},
            {"cli_parse","std/cli.n3"},{"cli_help","std/cli.n3"},
            {"cli_help_desc","std/cli.n3"},
            {"web_app","std/web.n3"},{"web_route","std/web.n3"},
            {"web_serve","std/web.n3"},{"web_json","std/web.n3"},
            {"sqlite_open","std/sqlite.n3"},
            {"http_get","std/http.n3"},{"https_get","std/https.n3"},
            {"schema_validate","std/schema.n3"},
            {"run_tasks","std/task.n3"},{"data_query","std/data.n3"},
            {"thread_spawn","std/thread.n3"},
            {"thread_map","std/thread.n3"},
            {"clamp","std/math.n3"},{"sum_num","std/list.n3"},
            {"db_open","std/db.n3"},{"event_loop","std/event.n3"},
            {"format_iso","std/datetime.n3"},
            {"parse_iso","std/datetime.n3"},
            {"url_encode","std/kit.n3"},{"hmac_sha256","std/kit.n3"}};
        for(size_t i=0;i<sizeof(stdfns)/sizeof(stdfns[0]);++i)
            if(!strcmp(name,stdfns[i].fn)){
                alias=stdfns[i].fn;imp=stdfns[i].imp;break;}
    }
    if(!alias){
        /* typo of a known alias (lenght) still lands on the target */
        static const struct {const char* alias;const char* target;
                             const char* imp;} aliases[]={
            {"sort","sort_num","std/sort.n3"},{"append","push",NULL},
            {"push_back","push",NULL},{"length","len",NULL},
            {"size","len",NULL},{"println","print",NULL}};
        GpSuggest best;best.name[0]=0;best.dist=99;best.prefix=-1;
        for(size_t i=0;i<sizeof(aliases)/sizeof(aliases[0]);++i)
            gp_suggest_consider(&best,name,aliases[i].alias);
        if(best.name[0])for(size_t i=0;i<sizeof(aliases)/sizeof(aliases[0]);++i)
            if(!strcmp(best.name,aliases[i].alias)){
                alias=aliases[i].target;imp=aliases[i].imp;break;}
    }
    char sugg[64];
    if(!alias&&gp_suggest(p,name,1,sugg))alias=sugg;
    if(alias){char msg[384];
        if(imp)snprintf(msg,sizeof(msg),
            "undefined function '%.63s', did you mean '%.63s'? "
            "repair:{\"action\":\"replace_call\",\"find\":\"%.63s(\","
            "\"text\":\"%.63s(\",\"import\":\"%s\"}",
            name,alias,name,alias,imp);
        else snprintf(msg,sizeof(msg),
            "undefined function '%.63s', did you mean '%.63s'? "
            "repair:{\"action\":\"replace_call\",\"find\":\"%.63s(\","
            "\"text\":\"%.63s(\"}",name,alias,name,alias);
        gp_fail(p,msg);
    }
    {char msg[160];snprintf(msg,sizeof(msg),
        "undefined function '%.63s'",name);gp_fail(p,msg);}
}
static void gp_fail_unknown_variable_as(GPParser* p,const char* name,
                                        const char* prefix){
    /* DSL words that collide with common variable names (web app,
       server port, clock): say reserved, never suggest sin/part. */
    if(!strcmp(name,"app")||!strcmp(name,"port")||
       !strcmp(name,"clock")||!strcmp(name,"in")||
       !strcmp(name,"void")||!strcmp(name,"seek")||
       !strcmp(name,"prove")){
        char msg[256];snprintf(msg,sizeof(msg),
            "reserved name '%.63s': rename it (app/port/clock/in/void/"
            "seek/prove are reserved) repair:{\"action\":\"hint\","
            "\"text\":\"rename '%.63s'\"}",name,name);
        gp_fail(p,msg);
    }
    char sugg[64];const char* target=NULL;
    if(!strcmp(name,"null")||!strcmp(name,"None")||
       !strcmp(name,"undefined"))target="nil";
    else if(gp_suggest(p,name,0,sugg))target=sugg;
    if(target){char msg[384];snprintf(msg,sizeof(msg),
        "%s '%.63s', did you mean '%.63s'? "
        "repair:{\"action\":\"replace_token\",\"find\":\"%.63s\","
        "\"text\":\"%.63s\"}",prefix,name,target,name,target);
        gp_fail(p,msg);}
    if(!strcmp(name,"for"))
        gp_fail(p,"unknown variable 'for' repair:{\"action\":\"hint\","
            "\"text\":\"for is a statement: for x in xs { ... }\"}");
    {char msg[192];snprintf(msg,sizeof(msg),"%s '%.63s'",prefix,name);
     gp_fail(p,msg);}
}
static void gp_fail_unknown_variable(GPParser* p,const char* name){
    gp_fail_unknown_variable_as(p,name,"unknown variable");
}
/* Blocco D: unknown record field / dot-on-map with did-you-mean and
 * a mechanical repair, at the field token. */
static void gp_fail_record_field(GPParser* p,const char* type_name,
                                char fields[][64],int nfields,
                                const char* field){
    GpSuggest best;best.name[0]=0;best.dist=99;best.prefix=-1;
    for(int i=0;i<nfields;++i)
        gp_suggest_consider(&best,field,fields[i]);
    char msg[512];
    if(best.name[0])
        snprintf(msg,sizeof(msg),
            "unknown record field '%.63s' on %.63s, did you mean "
            "'%.63s'? repair:{\"action\":\"replace_token\","
            "\"find\":\"%.63s\",\"text\":\"%.63s\"}",
            field,type_name,best.name,field,best.name);
    else
        snprintf(msg,sizeof(msg),
            "unknown record field '%.63s' on %.63s "
            "repair:{\"action\":\"hint\",\"text\":\"check the field "
            "name against the type declaration\"}",
            field,type_name);
    gp_fail(p,msg);
}

static int gp_reserved(const char* s) {
    const char* keys[]={"fn","let","var","if","else","while","return","true","false","nil","and","or","not","break","continue","for","type","port","prove","seek","clock","in","app","void","capabilities","native","intent",NULL};
    for(int i=0;keys[i];++i)if(!strcmp(s,keys[i]))return 1;
    return 0;
}
static int gp_builtin(const char* s){for(int i=0;gp_builtins[i];++i)if(!strcmp(s,gp_builtins[i]))return 1;return 0;}
/* GP04: reject builtin argument-count errors before emitting any C.
 * Keep runtime checks as a separate defense for generated code. */
static void gp_check_builtin_arity(GPParser* p,const char* name,int argc) {
    static const struct {const char* name;int min,max;} rules[]={
        {"print",0,GP_MAXARGS},{"list",0,GP_MAXARGS},{"assert",1,2},
        {"str",1,1},{"type",1,1},{"map",0,0},{"push",2,2},
        {"get",2,2},{"set",3,3},{"len",1,1},{"has",2,2},
        {"read_text",1,1},{"write_text",2,2},{"try_read_text",1,1},{"try_write_text",2,2},{"split",2,2},
        {"join",2,2},{"lower",1,1},{"contains",2,2},
        {"slice",3,3},{"keys",1,1},{"range",2,2},
        {"sqrt",1,1},{"abs",1,1},{"floor",1,1},{"ceil",1,1},
        {"args",0,0},{"file_exists",1,1},{"env",1,1},
        {"append_text",2,2},{"read_stdin",0,0},
        {"gc",0,0},{"memory_used",0,0},
        {"try_parse_int",1,1},{"try_write_text_atomic",2,2},{"try_claim_file_lock",2,2},
        {"try_list_dir",1,1},{"try_mkdir",1,1},{"try_remove_dir",1,1},
        {"try_remove_file",1,1},{"try_rename",2,2},{"try_stat",1,1},
        {"try_set_env",2,2},{"try_cwd",0,0},{"now_epoch",0,0},
        {"monotonic",0,0},{"sleep_ms",1,1},{"getpid",0,0},
        {"try_run",2,2},{"exit",1,1},
        {"try_tcp_connect",3,3},{"try_tcp_send",3,3},
        {"try_tcp_recv",3,3},{"try_tcp_close",1,1},
        {"try_read_bytes",1,1},{"try_write_bytes",2,2},
        {"try_tcp_listen",2,2},{"try_tcp_accept",2,2},
        {"sin",1,1},{"cos",1,1},{"tan",1,1},{"asin",1,1},{"acos",1,1},
        {"atan",1,1},{"atan2",2,2},{"sinh",1,1},{"cosh",1,1},{"tanh",1,1},
        {"log",1,1},{"log10",1,1},{"exp",1,1},{"pow",2,2},
        {"try_poll",2,2},{"try_https_request",7,7},
        {"try_sqlite_available",0,0},{"try_sqlite_open",1,1},
        {"try_sqlite_exec",3,3},{"try_sqlite_query",3,3},
        {"try_sqlite_close",1,1},
        {"try_gfx_open",4,4},{"try_gfx_draw",2,2},
        {"try_gfx_present",1,1},{"try_gfx_save",3,3},
        {"try_gfx_close",1,1},{"try_gfx_clipboard",3,3},
        {"try_arr_create",3,3},{"try_arr_op",4,4},
        {"try_arr_stats",2,2},{"try_arr_shape",1,1},
        {"try_arr_get",1,1},{"try_arr_close",1,1},
        {"try_tcp_send_bytes",3,3},{"try_tcp_recv_bytes",3,3},
        {"try_thread_spawn",2,2},{"try_thread_join",2,2},
        {"try_thread_cancel",1,1},{"try_thread_channel",1,1},
        {"try_thread_send",3,3},{"try_thread_recv",2,2},
        {"try_thread_close",1,1}
    };
    for(size_t i=0;i<sizeof(rules)/sizeof(rules[0]);++i) {
        if(!strcmp(name,rules[i].name)) {
            if(argc<rules[i].min || argc>rules[i].max) {
                char error[320];
                if(!strcmp(name,"range")&&argc==1)
                    snprintf(error,sizeof(error),
                        "builtin arity: range expects 2 argument(s), "
                        "received 1 repair:{\"action\":\"hint\","
                        "\"text\":\"use range(0, n); there is no "
                        "step form\"}");
                else if(!strcmp(name,"range")&&argc==3)
                    snprintf(error,sizeof(error),
                        "builtin arity: range expects 2 argument(s), "
                        "received 3 repair:{\"action\":\"hint\","
                        "\"text\":\"no step form: iterate range(a, b) "
                        "and skip, or scale the index\"}");
                else
                snprintf(error,sizeof(error),"builtin arity: %.64s expects %d..%d argument(s), received %d",
                         name,rules[i].min,rules[i].max,argc);
                gp_fail(p,error);
            }
            return;
        }
    }
    gp_fail(p,"builtin has no signature");
}
/* declaration: 0 use, 1 top-level/record/import name (builtin names
 * stay reserved: a top-level fn/type/alias named like a builtin would
 * be ambiguous at every call site), 2 local variable/parameter (a
 * builtin name may be shadowed; resolution is local-first in the
 * closure desugar, which lowers a shadowed call to __fn_dispatch, so
 * backends only ever see builtin-name calls that ARE the builtin).
 * True keywords stay reserved in both modes; `type` is the one name
 * that is both keyword and builtin, and it follows the builtin rule
 * for locals (type(x) in its own initializer is still the builtin). */
static const char* gp_name(GPParser* p,int declaration){
    GPToken* t=&p->ts[p->pos];if(t->kind!=GP_IDENT)gp_fail(p,"expected identifier");
    if(declaration==1&&(gp_reserved(t->s)||gp_builtin(t->s)))
        gp_fail(p,"reserved identifier");
    if(declaration==2&&gp_reserved(t->s)&&!gp_builtin(t->s))
        gp_fail(p,"reserved identifier");
    p->pos++;return t->s;
}
static GPType* gp_findtype(GPParser* p,const char* name){for(int i=0;i<p->nt;++i)if(!strcmp(name,p->types[i].name))return &p->types[i];return NULL;}
static void gp_type(GPParser* p,char type[64]) {
    const char* kinds[]={"any","num","int","bool","str","list","map","nil","fn","handle","bytes","i32","f32",NULL};
    int ok=0;for(int i=0;kinds[i];++i)if(gp_is(p,kinds[i]))ok=1;
    if(!ok && p->ts[p->pos].kind==GP_IDENT && gp_findtype(p,p->ts[p->pos].s))ok=1;
    if(!ok)gp_fail(p,"unknown type");
    gp_copy_checked(p,type,64,p->ts[p->pos++].s);
}
static GPGraph* gp_findgraph(GPParser* p,const char* name,int* seeking) {
    for(int i=0;i<p->ng;++i){
        if(!strcmp(name,p->graphs[i].alias)){if(seeking)*seeking=0;return &p->graphs[i];}
        char seekname[80];snprintf(seekname,sizeof(seekname),"%s_seek",p->graphs[i].alias);
        if(!strcmp(name,seekname)){if(seeking)*seeking=1;return &p->graphs[i];}
    }
    return NULL;
}
static GPFunc* gp_findfunc(GPParser* p,const char* name){for(int i=0;i<p->nf;++i)if(!strcmp(name,p->funcs[i].name))return &p->funcs[i];return NULL;}
static GPVar* gp_findvar(GPParser* p,const char* name){for(int i=p->nv-1;i>=0;--i)if(!strcmp(name,p->vars[i].name))return &p->vars[i];return NULL;}
static void gp_addvar_nonneg(GPParser* p,const char* name,const char* cname,const char* type,int mutable,int native,int nonneg);
static int gp_native_kind(const char* type){
    if(!strcmp(type,"int"))return 3;
    if(!strcmp(type,"num"))return 1;
    if(!strcmp(type,"bool"))return 2;
    return 0;
}
static const char* gp_native_ctype_of(int native){
    return native==3?"long long":native==1?"double":"int";
}
static void gp_addvar(GPParser* p,const char* name,const char* cname,const char* type,int mutable,int native){
    gp_addvar_nonneg(p,name,cname,type,mutable,native,0);
}
static void gp_addvar_nonneg(GPParser* p,const char* name,const char* cname,const char* type,int mutable,int native,int nonneg){
    if(p->nv>=GP_MAXVAR)gp_fail(p,"too many variables");
    for(int i=p->nv-1;i>=0&&p->vars[i].depth==p->depth;--i)if(!strcmp(p->vars[i].name,name))gp_fail(p,"duplicate local variable repair:{\"action\":\"hint\",\"text\":\"rename it or shadow in a nested block\"}");
    GPVar* v=&p->vars[p->nv++];gp_copy_checked(p,v->name,sizeof(v->name),name);gp_copy_checked(p,v->cname,sizeof(v->cname),cname);gp_copy_checked(p,v->type,sizeof(v->type),type);v->mutable=mutable;v->depth=p->depth;v->native=native;v->nonneg=nonneg;
}
static void gp_collect_types(GPParser* p){
    p->pos=0;
    while(p->ts[p->pos].kind!=GP_END){
        if(gp_take(p,"type")){
            if(p->nt>=GP_MAXTYPE)gp_fail(p,"too many record types");
            const char* name=gp_name(p,1);
            if(gp_findtype(p,name))gp_fail(p,"duplicate record type");
            const char* primitives[]={"any","num","int","bool","str","list","map","nil","fn","handle","bytes","i32","f32",NULL};
            for(int i=0;primitives[i];++i)if(!strcmp(name,primitives[i]))gp_fail(p,"reserved type name");
            GPType* t=&p->types[p->nt++];gp_copy_checked(p,t->name,sizeof(t->name),name);gp_expect(p,"{");
            while(!gp_take(p,"}")){
                if(p->ts[p->pos].kind==GP_END)gp_fail(p,"unterminated record type");
                if(t->fields>=GP_MAXFIELDS)gp_fail(p,"too many record fields");
                const char* field=gp_name(p,1);
                for(int i=0;i<t->fields;++i)if(!strcmp(t->names[i],field))gp_fail(p,"duplicate record field");
                gp_copy_checked(p,t->names[t->fields],sizeof(t->names[0]),field);gp_expect(p,":");
                gp_type(p,t->types[t->fields]);gp_expect(p,";");t->fields++;
            }
            if(!t->fields)gp_fail(p,"record must have at least one field");
            continue;
        }
        /* Pass over signatures and bodies (including imports merged into tokens). */
        if(gp_take(p,"fn")){
            while(!gp_is(p,"{") && p->ts[p->pos].kind!=GP_END)p->pos++;
            gp_expect(p,"{");int depth=1;
            while(depth && p->ts[p->pos].kind!=GP_END){if(gp_take(p,"{"))depth++;else if(gp_take(p,"}"))depth--;else p->pos++;}
            if(depth)gp_fail(p,"unterminated function body");
            continue;
        }
        if(gp_take(p,"graph")){
            p->pos+=0;
            if(p->ts[p->pos].kind!=GP_STRING)gp_fail(p,"graph expects a string literal path");
            p->pos++;gp_expect(p,"as");gp_name(p,1);gp_expect(p,";");continue;
        }
        gp_fail(p,"expected top-level fn, type or graph");
    }
}
static void gp_signatures(GPParser* p){
    gp_collect_types(p);
    p->pos=0;
    while(p->ts[p->pos].kind!=GP_END){
        if(gp_take(p,"type")){
            gp_name(p,1);gp_expect(p,"{");
            while(!gp_take(p,"}")){if(p->ts[p->pos].kind==GP_END)gp_fail(p,"unterminated record type");
                gp_name(p,1);gp_expect(p,":");char dummy[64];gp_type(p,dummy);gp_expect(p,";");}
            continue;
        }
        if(gp_take(p,"graph")) {
            if(p->ng>=GP_MAXGRAPH)gp_fail(p,"too many graph imports");
            GPToken* origin=&p->ts[p->pos];
            if(origin->kind!=GP_STRING)gp_fail(p,"graph expects a string literal path");
            const char* lit=origin->s;size_t n=strlen(lit);
            if(n<6||n>=256||lit[0]!='"'||lit[n-1]!='"')gp_fail(p,"invalid graph path");
            char rel[256];memcpy(rel,lit+1,n-2);rel[n-2]=0;
            if(rel[0]=='.'||rel[0]=='/'||strchr(rel,'\\')||strchr(rel,':')||strstr(rel,"..")||
               strstr(rel,"//")||strlen(rel)<3||strcmp(rel+strlen(rel)-3,".n3"))gp_fail(p,"unsafe graph path");
            for(const char* it=rel;*it;++it)if(!gp_ident_continue((unsigned char)*it)&&*it!='/'&&*it!='.'&&*it!='-')gp_fail(p,"invalid graph path");
            const char* source=p->filenames[origin->file_id];
            const char* slash=strrchr(source,'/'),*back=strrchr(source,'\\');
            if(!slash||(back&&back>slash))slash=back;
            size_t prefix=slash?(size_t)(slash-source)+1:0;
            if(prefix+strlen(rel)>=GP_MAXPATH)gp_fail(p,"graph path too long");
            GPGraph* g=&p->graphs[p->ng];memcpy(g->path,source,prefix);gp_copy_checked(p,g->path+prefix,sizeof(g->path)-prefix,rel);
            p->pos++;gp_expect(p,"as");
            const char* alias=gp_name(p,1);
            if(strlen(alias)>55)gp_fail(p,"graph alias too long");
            if(gp_findgraph(p,alias,NULL)||gp_findfunc(p,alias)||gp_findtype(p,alias))gp_fail(p,"duplicate graph alias");
            char seekalias[80];snprintf(seekalias,sizeof(seekalias),"%s_seek",alias);
            if(gp_findfunc(p,seekalias)||gp_findtype(p,seekalias))gp_fail(p,"graph seek name collision");
            gp_copy_checked(p,g->alias,sizeof(g->alias),alias);gp_expect(p,";");
            g->mod=(N3Module*)gp_temp(p,sizeof(N3Module));
            if(!parse_n3_file(g->path,g->mod))gp_fail(p,"graph compiler rejected module");
            for(int i=0;i<g->mod->node_count;++i){
                if(!strcmp(g->mod->nodes[i].name,"proofs_ok")||!strcmp(g->mod->nodes[i].name,"seek_found"))gp_fail(p,"graph reserved output name collision");
                if(g->mod->nodes[i].kind==NODE_INPUT)g->inputs++;
            }
            p->ng++;continue;
        }
        gp_expect(p,"fn");if(p->nf>=GP_MAXFUNC)gp_fail(p,"too many functions");
        const char* name=gp_name(p,1);if(gp_findfunc(p,name)||gp_findgraph(p,name,NULL)||gp_findtype(p,name))gp_fail(p,"duplicate function, graph or record type");
        GPFunc* f=&p->funcs[p->nf++];memset(f,0,sizeof(*f));gp_copy_checked(p,f->name,sizeof(f->name),name);gp_copy_checked(p,f->ret,sizeof(f->ret),"any");gp_expect(p,"(");
        if(!gp_is(p,")"))do {if(f->nargs>=GP_MAXARGS)gp_fail(p,"too many parameters");
            const char* par=gp_name(p,2);for(int i=0;i<f->nargs;++i)if(!strcmp(f->params[i],par))gp_fail(p,"duplicate parameter");
            gp_copy_checked(p,f->params[f->nargs],sizeof(f->params[0]),par);gp_copy_checked(p,f->types[f->nargs],sizeof(f->types[0]),"any");if(gp_take(p,":"))gp_type(p,f->types[f->nargs]);f->nargs++;
        }while(gp_take(p,","));
        gp_expect(p,")");if(gp_take(p,"->"))gp_type(p,f->ret);
        f->body=p->pos;gp_expect(p,"{");int level=1;
        while(level&&p->ts[p->pos].kind!=GP_END){if(gp_take(p,"{"))level++;else if(gp_take(p,"}"))level--;else p->pos++;}
        if(level)gp_fail(p,"unterminated function body");
        f->body_end=p->pos;
        f->local_slots=f->nargs;
        for(int t=f->body;t<p->pos;++t)if(p->ts[t].kind==GP_IDENT &&
            (!strcmp(p->ts[t].s,"let") || !strcmp(p->ts[t].s,"var")))f->local_slots++;
        if(f->local_slots>GP_MAXVAR)gp_fail(p,"function local slot limit exceeded");
    }
    /* M14: native declarations become typed functions with no body;
     * the General emitter writes a checked FFI wrapper, PE64 lowering
     * rejects them by name. Duplicate names fail here like any fn. */
    for(int i=0;i<p->n_native_decls;++i){
        GPNativeDecl* d=&p->native_decls[i];
        p->pos=0;
        if(gp_findfunc(p,d->name)||gp_findgraph(p,d->name,NULL)||
           gp_findtype(p,d->name))
            gp_fail(p,"duplicate function, graph or record type");
        if(p->nf>=GP_MAXFUNC)gp_fail(p,"too many functions");
        GPFunc* f=&p->funcs[p->nf++];memset(f,0,sizeof(*f));
        gp_copy_checked(p,f->name,sizeof(f->name),d->name);
        gp_copy_checked(p,f->ret,sizeof(f->ret),d->ret);
        f->nargs=d->nargs;f->body=-1;f->body_end=-1;f->local_slots=d->nargs;
        f->is_native_decl=1;
        gp_copy_checked(p,f->native_lib,sizeof(f->native_lib),d->lib);
        gp_copy_checked(p,f->native_symbol,sizeof(f->native_symbol),
                        d->symbol);
        gp_copy_checked(p,f->native_known,sizeof(f->native_known),
                        d->known);
        for(int j=0;j<d->nargs;++j){
            gp_copy_checked(p,f->params[j],sizeof(f->params[0]),
                            d->params[j]);
            gp_copy_checked(p,f->types[j],sizeof(f->types[0]),
                            d->types[j]);
        }
    }
    for(int i=0;i<p->nf;++i){GPFunc* fn=&p->funcs[i];
        fn->native_sig=!fn->is_native_decl &&
            gp_native_kind(fn->ret)!=0 && strcmp(fn->name,"main")!=0;
        for(int j=0;j<fn->nargs;++j)if(!gp_native_kind(fn->types[j]))fn->native_sig=0;
        /* Typed closure entry: a synthetic lambda/ref of shape
         * (__env:list, x:int)->int gets an unboxed int entry point
         * (n3g_nfn_*) beside the boxed wrapper, so the typed
         * dispatch below can call it without boxing the argument
         * or the result. The body, frame, ticks and checks are
         * the boxed function's; only the parameter/result
         * representation changes. */
        fn->env_native=!fn->is_native_decl && fn->nargs==2 &&
            (!strncmp(fn->name,"__lambda_",9)||
             !strncmp(fn->name,"__ref_",6)) &&
            !strcmp(fn->types[0],"list") &&
            !strcmp(fn->types[1],"int") && !strcmp(fn->ret,"int");}
    p->has_dispatch1_pair=gp_findfunc(p,"__fn_dispatch1")!=NULL;
    if(p->has_dispatch1_pair){int any=0;
        for(int i=0;i<p->nf;++i)if(p->funcs[i].env_native)any=1;
        p->has_dispatch1_pair=any;}
    GPFunc* m=gp_findfunc(p,"main");if(!m||m->nargs!=0)gp_fail(p,"required: fn main() with zero parameters");
    if(strcmp(m->ret,"any") && strcmp(m->ret,"num") && strcmp(m->ret,"int") && strcmp(m->ret,"nil"))gp_fail(p,"main return type must be num/int/nil/any");
}
static int gp_prec(const char* s){
    if(!strcmp(s,"or")||!strcmp(s,"||"))return 1;
    if(!strcmp(s,"and")||!strcmp(s,"&&"))return 2;
    if(!strcmp(s,"==")||!strcmp(s,"!="))return 3;
    if(!strcmp(s,"<")||!strcmp(s,">")||!strcmp(s,"<=")||!strcmp(s,">="))return 4;
    if(!strcmp(s,"+")||!strcmp(s,"-"))return 5;
    if(!strcmp(s,"*")||!strcmp(s,"/")||!strcmp(s,"%"))return 6;
    return 0;
}
/* GP05: deliberately conservative static inference. Only reject when an
 * expression has a known type; dynamic 'any' values retain runtime checks. */
/* 2026-12-11: an expression built only from numeric literals, numeric
 * variables, numeric-returning calls and arithmetic operators is numeric.
 * This lets the emitter use unboxed arithmetic instead of n3g_binary. */
static int gp_all_numeric(GPParser* p,int begin,int end){
    int saw_value=0;
    for(int i=begin;i<end;++i){
        GPToken* t=&p->ts[i];
        if(t->kind==GP_NUMBER){saw_value=1;continue;}
        if(t->kind==GP_IDENT){
            if(i+1<end&&!strcmp(p->ts[i+1].s,"(")){
                GPFunc* f=gp_findfunc(p,t->s);
                if(f&&(!strcmp(f->ret,"int")||!strcmp(f->ret,"num"))){saw_value=1;continue;}
                const char* num[]={"len","gc","memory_used","sqrt","abs","floor","ceil","sin","cos","tan","asin","acos","atan","atan2","sinh","cosh","tanh","log","log10","exp","pow","write_text","append_text","now_epoch","monotonic","getpid",NULL};
                int ok=0;for(int j=0;num[j];++j)if(!strcmp(t->s,num[j]))ok=1;
                if(!ok)return 0;
                saw_value=1;continue;
            }
            GPVar* v=gp_findvar(p,t->s);
            if(!v||(strcmp(v->type,"int")&&strcmp(v->type,"num")))return 0;
            saw_value=1;continue;
        }
        if(!strcmp(t->s,"+")||!strcmp(t->s,"-")||!strcmp(t->s,"*")||
           !strcmp(t->s,"/")||!strcmp(t->s,"%")||!strcmp(t->s,"(")||
           !strcmp(t->s,")")||!strcmp(t->s,","))continue;
        return 0;
    }
    return saw_value;
}
static const char* gp_known_type(GPParser* p,int begin,int end){
    if(begin>=end)return "nil";
    if(end==begin+1){
        GPToken* t=&p->ts[begin];
        if(t->kind==GP_STRING)return "str";
        if(t->kind==GP_NUMBER){
            double value=strtod(t->s,NULL);
            return isfinite(value)&&floor(value)==value&&fabs(value)<=9007199254740991.0?"int":"num_nonint_literal";
        }
        if(!strcmp(t->s,"true")||!strcmp(t->s,"false"))return "bool";
        if(!strcmp(t->s,"nil"))return "nil";
        if(t->kind==GP_IDENT){
            GPVar* v=gp_findvar(p,t->s);
            return v?v->type:"any";
        }
        return "any";
    }
    if(!strcmp(p->ts[begin].s,"(")&&!strcmp(p->ts[end-1].s,")")){
        int depth=0,outer=1;
        for(int i=begin;i<end;++i){
            if(!strcmp(p->ts[i].s,"("))depth++;
            else if(!strcmp(p->ts[i].s,")")){depth--;if(depth==0 && i!=end-1)outer=0;}
        }
        if(outer && depth==0)return gp_known_type(p,begin+1,end-1);
    }
    if(end>begin+2 && p->ts[begin].kind==GP_IDENT &&
       !strcmp(p->ts[begin+1].s,"(")&&!strcmp(p->ts[end-1].s,")")){
        int depth=0,whole=1;
        for(int i=begin+1;i<end;++i){
            if(!strcmp(p->ts[i].s,"("))depth++;
            else if(!strcmp(p->ts[i].s,")")){depth--;if(depth==0 && i!=end-1)whole=0;}
        }
        if(whole && depth==0){
            const char* name=p->ts[begin].s;
            GPFunc* f=gp_findfunc(p,name);if(f)return f->ret;
            GPType* t=gp_findtype(p,name);if(t)return t->name;
            if(gp_findgraph(p,name,NULL))return "map";
            const char* str[]={"str","type","read_text","read_stdin","lower","join",NULL};
            const char* list[]={"list","split","keys","range","args",NULL};
            const char* num[]={"len","gc","memory_used","sqrt","abs","floor","ceil","sin","cos","tan","asin","acos","atan","atan2","sinh","cosh","tanh","log","log10","exp","pow","write_text","append_text","now_epoch","monotonic","getpid",NULL};
            const char* boolean[]={"has","contains","file_exists",NULL};
            for(int i=0;str[i];++i)if(!strcmp(name,str[i]))return "str";
            for(int i=0;list[i];++i)if(!strcmp(name,list[i]))return "list";
            for(int i=0;num[i];++i)if(!strcmp(name,num[i]))return "num";
            for(int i=0;boolean[i];++i)if(!strcmp(name,boolean[i]))return "bool";
            if(!strcmp(name,"map")||!strcmp(name,"try_read_text")||!strcmp(name,"try_write_text")||
               !strcmp(name,"try_parse_int")||!strcmp(name,"try_write_text_atomic")||!strcmp(name,"try_claim_file_lock")||
               !strcmp(name,"try_list_dir")||!strcmp(name,"try_mkdir")||!strcmp(name,"try_remove_dir")||
               !strcmp(name,"try_remove_file")||!strcmp(name,"try_rename")||!strcmp(name,"try_stat")||
               !strcmp(name,"try_set_env")||!strcmp(name,"try_cwd")||!strcmp(name,"try_run")||
               !strcmp(name,"try_tcp_connect")||!strcmp(name,"try_tcp_send")||
               !strcmp(name,"try_tcp_recv")||!strcmp(name,"try_tcp_close")||
               !strcmp(name,"try_read_bytes")||!strcmp(name,"try_write_bytes")||
               !strcmp(name,"try_tcp_listen")||!strcmp(name,"try_tcp_accept")||
               !strcmp(name,"try_poll")||!strcmp(name,"try_https_request")||
               !strcmp(name,"try_sqlite_open")||!strcmp(name,"try_sqlite_exec")||
               !strcmp(name,"try_sqlite_query")||!strcmp(name,"try_sqlite_close")||
               !strcmp(name,"try_gfx_open")||!strcmp(name,"try_gfx_draw")||
               !strcmp(name,"try_gfx_present")||!strcmp(name,"try_gfx_save")||
               !strcmp(name,"try_gfx_close")||
               !strcmp(name,"try_gfx_clipboard")||
               !strcmp(name,"try_arr_create")||!strcmp(name,"try_arr_op")||
               !strcmp(name,"try_arr_stats")||!strcmp(name,"try_arr_shape")||
               !strcmp(name,"try_arr_get")||
               !strcmp(name,"try_arr_close")||
               !strcmp(name,"try_thread_spawn")||
               !strcmp(name,"try_thread_join")||
               !strcmp(name,"try_thread_cancel")||
               !strcmp(name,"try_thread_channel")||
               !strcmp(name,"try_thread_send")||
               !strcmp(name,"try_thread_recv")||
               !strcmp(name,"try_thread_close"))return "map";
            if(!strcmp(name,"try_sqlite_available"))return "bool";
            if(!strcmp(name,"print")||!strcmp(name,"assert")||
               !strcmp(name,"sleep_ms")||!strcmp(name,"exit"))return "nil";
            if(!strcmp(name,"__fn_new"))return "fn";
            if(!strcmp(name,"__json_parse"))return "map";
            if(!strcmp(name,"__json_write"))return "map";
            if(!strcmp(name,"__upper"))return "str";
            if(!strcmp(name,"__parse_int_or"))return "int";
            if(!strcmp(name,"__hash"))return "map";
            if(!strcmp(name,"__csv_next"))return "list";
            if(!strcmp(name,"__raster_shaded"))return "list";
            if(!strcmp(name,"__sort_keyed"))return "list";
            if(!strcmp(name,"__strlist_op"))return "any";
            if(!strcmp(name,"__fn_env"))return "list";
            if(!strcmp(name,"__fn_id"))return "int";
        }
    }
    if(!strcmp(p->ts[begin].s,"not")||!strcmp(p->ts[begin].s,"!"))return "bool";
    /* Comparison/logical expressions evaluate to boolean on any valid inputs.
       The runtime still checks whether their operands are meaningful. */
    int depth=0;
    for(int i=begin;i<end;++i){
        const char* op=p->ts[i].s;
        if(!strcmp(op,"(")||!strcmp(op,"[")){depth++;continue;}
        if(!strcmp(op,")")||!strcmp(op,"]")){depth--;continue;}
        if(depth==0 &&
            (!strcmp(op,"==")||!strcmp(op,"!=")||!strcmp(op,"<")||
             !strcmp(op,">")||!strcmp(op,"<=")||!strcmp(op,">=")||
             !strcmp(op,"and")||!strcmp(op,"or")||!strcmp(op,"&&")||!strcmp(op,"||")))
            return "bool";
    }
    if(gp_all_numeric(p,begin,end))return "num";
    return "any";
}
static int gp_type_accepts(const char* expected,const char* actual){
    if(!strcmp(expected,"any")||!strcmp(actual,"any"))return 1;
    if(!strcmp(expected,"num")&&(!strcmp(actual,"int")||!strcmp(actual,"num_nonint_literal")))return 1;
    if(!strcmp(expected,"int")&&!strcmp(actual,"num"))return 1;
    /* FFI front: a handle is an integer pointer (0=NULL), bytes is
     * a byte list; both directions are statically compatible, the
     * boundary helpers validate values at runtime. */
    if(!strcmp(expected,"handle")&&!strcmp(actual,"int"))return 1;
    if(!strcmp(expected,"int")&&!strcmp(actual,"handle"))return 1;
    if(!strcmp(expected,"bytes")&&!strcmp(actual,"list"))return 1;
    if(!strcmp(expected,"list")&&!strcmp(actual,"bytes"))return 1;
    if(!strcmp(expected,"i32")&&!strcmp(actual,"int"))return 1;
    if(!strcmp(expected,"int")&&!strcmp(actual,"i32"))return 1;
    if(!strcmp(expected,"f32")&&(!strcmp(actual,"num")||!strcmp(actual,"int")))return 1;
    if(!strcmp(expected,"num")&&!strcmp(actual,"f32"))return 1;
    return !strcmp(expected,actual);
}
static void gp_static_check(GPParser* p,const char* expected,int begin,int end){
    const char* actual=gp_known_type(p,begin,end);
    if(!gp_type_accepts(expected,actual)){
        char message[190];
        snprintf(message,sizeof(message),"static type mismatch: expected %.64s, got %.64s",expected,actual);
        gp_fail(p,message);
    }
}
static int gp_known_numeric(const char* type){
    return !strcmp(type,"num")||!strcmp(type,"int")||!strcmp(type,"num_nonint_literal");
}
static void gp_check_unary_operand(GPParser* p,const char* op,const char* type){
    if(!strcmp(type,"any"))return;
    if((!strcmp(op,"not")||!strcmp(op,"!"))&&!strcmp(type,"bool"))return;
    if(!strcmp(op,"-")&&gp_known_numeric(type))return;
    gp_fail(p,"static type mismatch: invalid unary operator operand");
}
static void gp_check_binary_operands(GPParser* p,const char* op,
                                      const char* left,const char* right){
    if(!strcmp(op,"==")||!strcmp(op,"!="))return;
    int is_and=!strcmp(op,"and")||!strcmp(op,"or")||
               !strcmp(op,"&&")||!strcmp(op,"||");
    if(is_and){
        if((strcmp(left,"any")&&strcmp(left,"bool"))||
           (strcmp(right,"any")&&strcmp(right,"bool")))
            gp_fail(p,"static type mismatch: logical operator needs bool");
        return;
    }
    if(!strcmp(left,"any")||!strcmp(right,"any"))return;
    int numeric=gp_known_numeric(left)&&gp_known_numeric(right);
    int strings=!strcmp(left,"str")&&!strcmp(right,"str");
    if(!strcmp(op,"+")&&(numeric||strings))return;
    if((!strcmp(op,"<")||!strcmp(op,"<=")||!strcmp(op,">")||!strcmp(op,">="))&&
        (numeric||strings))return;
    if((!strcmp(op,"-")||!strcmp(op,"*")||!strcmp(op,"/")||!strcmp(op,"%"))&&numeric)return;
    gp_fail(p,"static type mismatch: incompatible binary operands");
}
static int gp_slot(GPParser* p){
    if(p->temp_count>=GP_MAXTEMP)gp_fail(p,"expression needs too many temporaries");
    p->fn_uses_boxed=1;
    int slot=p->temp_count++;
    if(slot+1>p->fn_max_temp)p->fn_max_temp=slot+1;
    return slot;
}
static int gp_dslot(GPParser* p,int kind){
    if(p->scalar_count>=GP_MAXTEMP)gp_fail(p,"expression needs too many temporaries");
    p->scalar_count++;
    int* count=kind==1?&p->dt_count:kind==2?&p->bt_count:&p->it_count;
    int* max=kind==1?&p->fn_max_dt:kind==2?&p->fn_max_bt:&p->fn_max_it;
    int slot=(*count)++;
    if(slot+1>*max)*max=slot+1;
    if(p->scalar_count>p->fn_max_scalar)p->fn_max_scalar=p->scalar_count;
    return slot;
}
static void gp_expr_start(GPParser* p){
    p->temp_count=0;p->scalar_count=0;
    p->dt_count=0;p->bt_count=0;p->it_count=0;
}
/* SUPERARE blocco1: typed expression emission. kind 0 = boxed N3GValue,
 * 1 = scalar double, 2 = scalar bool (C int). is_int (kind 1 only):
 * 1 = proved safe int (|x|<=2^53-1, integer-valued), 2 = proved
 * integer-valued but possibly past the safe bound, 0 = general num.
 * Scalar operands are sequenced into n3g_dt/n3g_bt slots (address never
 * taken, so the C compiler scalarizes them into registers) instead of
 * 16-byte N3GValue temporaries in a GC-rooted array. Evaluation order
 * stays strictly left-to-right through comma sequencing.
 * SUPERARE2 blocco1: kind 3 = N3GI64 integer expression. exact=1
 * proves the runtime exact flag (value in .i, |i|<=2^53-1: int
 * locals/params/returns, safe literals, len, checked conversions);
 * exact=0 means an intermediate may have crossed the bound and the
 * pair carries the old double value for exact fallback semantics.
 * bound>=0 is a proved |value|<=bound (range analysis lite: literals,
 * abs/neg, +,-,* and % of bounded operands); when an operation's
 * bound stays within 2^53-1 the check is elided entirely. is_int for
 * kind 3 mirrors exact (1) / integer-valued past bound (2). */
typedef struct {char* code;int kind;int is_int;int exact;long long bound;long long lo,hi;int simple;int fused_op;int fused_exact;int fused_boxed;char* fused_prefix;char* fused_a;char* fused_b;} GPExpr; /* simple: 1 const, 2 var read; fused_op: kind3 +,-,* with operand codes for int-demand fusion */
static GPExpr gp_ex(char* code,int kind,int is_int){
    GPExpr e;e.code=code;e.kind=kind;e.is_int=is_int;e.exact=0;e.bound=-1;
    e.lo=-4000000000000000000LL;e.hi=4000000000000000000LL;
    e.simple=0;e.fused_op=0;e.fused_exact=0;e.fused_boxed=0;e.fused_prefix=NULL;
    e.fused_a=NULL;e.fused_b=NULL;return e;
}
static GPExpr gp_ex_i64(char* code,int exact,long long bound){
    GPExpr e=gp_ex(code,3,exact?1:2);e.exact=exact;e.bound=bound;return e;
}
#define GP_SAFE_INT 9007199254740991LL
static long long gp_bound_add(long long a,long long b){
    if(a<0||b<0)return -1;
    if(a>4000000000000000000LL-b)return -1;
    return a+b;
}
static long long gp_bound_mul(long long a,long long b){
    if(a<0||b<0)return -1;
    if(a!=0&&b>4000000000000000000LL/a)return -1;
    return a*b;
}
/* Range analysis: proved lo<=value<=hi, saturated at +-4e18.
 * Drives check elision (range inside the safe bound) and one-sided
 * fused checks (only one side can leave it). */
#define GP_RANGE_CAP 4000000000000000000LL
static long long gp_sat_add(long long a,long long b){
    if(b>0&&a>GP_RANGE_CAP-b)return GP_RANGE_CAP;
    if(b<0&&a<-GP_RANGE_CAP-b)return -GP_RANGE_CAP;
    return a+b;
}
static long long gp_sat_mul(long long a,long long b){
    if(a==0||b==0)return 0;
    long long x=a<0?-a:a,y=b<0?-b:b;
    if(x>GP_RANGE_CAP/y)return (a<0)!=(b<0)?-GP_RANGE_CAP:GP_RANGE_CAP;
    return a*b;
}
static void gp_range_binary(GPExpr* out,const char* op,GPExpr a,GPExpr b){
    if(!strcmp(op,"+")){
        out->lo=gp_sat_add(a.lo,b.lo);out->hi=gp_sat_add(a.hi,b.hi);
    }else if(!strcmp(op,"-")){
        out->lo=gp_sat_add(a.lo,-b.hi);out->hi=gp_sat_add(a.hi,-b.lo);
    }else if(!strcmp(op,"*")){
        long long c1=gp_sat_mul(a.lo,b.lo),c2=gp_sat_mul(a.lo,b.hi);
        long long c3=gp_sat_mul(a.hi,b.lo),c4=gp_sat_mul(a.hi,b.hi);
        out->lo=c1;
        if(c2<out->lo)out->lo=c2;
        if(c3<out->lo)out->lo=c3;
        if(c4<out->lo)out->lo=c4;
        out->hi=c1;
        if(c2>out->hi)out->hi=c2;
        if(c3>out->hi)out->hi=c3;
        if(c4>out->hi)out->hi=c4;
    }
}
static GPExpr gp_expr(GPParser* p,int prec,int level);
static GPExpr gp_typed_expr(GPParser* p,const char* type,GPExpr expr,const char* known);
static char* gp_as_double(GPParser* p,GPExpr e){
    if(e.kind==3)return e.exact?gp_fmt(p,"((double)(%s).i)",e.code)
                                :gp_fmt(p,"n3g_i64_double(%s)",e.code);
    return e.code;
}
static char* gp_box(GPParser* p,GPExpr e){
    if(e.kind==1)return gp_fmt(p,"n3g_num(%s)",e.code);
    if(e.kind==3)return gp_fmt(p,"n3g_num(%s)",gp_as_double(p,e));
    if(e.kind==2)return gp_fmt(p,"n3g_bool(%s)",e.code);
    return e.code;
}
/* Condition context: if(...)/while(...) already delimit the whole
 * expression, so outer parentheses around it are redundant -- and
 * Clang -Wparentheses-equality (in -Wall, -Werror in CI) rejects
 * if((a==b)). Strip every fully-wrapping outer pair; the scan skips
 * string/char literals so parens inside them never count. */
static char* gp_cond_code(GPParser* p,const char* code){
    size_t len=strlen(code);
    while(len>=2&&code[0]=='('&&code[len-1]==')'){
        int depth=0,in_str=0,in_chr=0,esc=0,wraps=1;
        for(size_t i=0;i<len;++i){
            char c=code[i];
            if(esc){esc=0;continue;}
            if((in_str||in_chr)&&c=='\\'){esc=1;continue;}
            if(in_str){if(c=='"')in_str=0;continue;}
            if(in_chr){if(c=='\'')in_chr=0;continue;}
            if(c=='"')in_str=1;
            else if(c=='\'')in_chr=1;
            else if(c=='(')depth++;
            else if(c==')'){
                depth--;
                if(depth==0&&i+1<len){wraps=0;break;}
            }
        }
        if(!wraps||depth!=0)break;
        code++;len-=2;
    }
    return gp_fmt(p,"%.*s",(int)len,code);
}
/* Sequence one operand into a temp slot; returns a reference to the
 * sequenced value and appends "slot=code," to *prefix. */
static char* gp_sequence(GPParser* p,char** prefix,GPExpr e){
    if(e.kind==1){int a=gp_dslot(p,e.kind);
        *prefix=gp_fmt(p,"%sn3g_dt[%d]=%s,",*prefix,a,e.code);
        return gp_fmt(p,"n3g_dt[%d]",a);}
    if(e.kind==2){int a=gp_dslot(p,e.kind);
        *prefix=gp_fmt(p,"%sn3g_bt[%d]=%s,",*prefix,a,e.code);
        return gp_fmt(p,"n3g_bt[%d]",a);}
    if(e.kind==3){int a=gp_dslot(p,e.kind);
        *prefix=gp_fmt(p,"%sn3g_it[%d]=%s,",*prefix,a,e.code);
        return gp_fmt(p,"n3g_it[%d]",a);}
    int a=gp_slot(p);
    *prefix=gp_fmt(p,"%sn3g_tmp[%d]=%s,",*prefix,a,e.code);
    return gp_fmt(p,"n3g_tmp[%d]",a);
}
/* Sequence the left operand of a binary operation only when its
 * value must be captured before the right operand runs: complex
 * left operands always, variable reads when the right side is
 * complex (it may modify the variable), constants never. The right
 * operand is embedded directly: by then the left value is either a
 * slot copy, a constant, or a variable the right side cannot affect
 * (simple right side), and C argument order cannot hurt. */
static char* gp_sequence_left(GPParser* p,char** prefix,GPExpr left,
                              GPExpr right){
    if(left.simple==1)return left.code;
    if(left.simple==2&&right.simple!=0)return left.code;
    return gp_sequence(p,prefix,left);
}
static int gp_proven_bound(GPParser* p,const char* list,const char* index){
    for(int i=p->n_proven-1;i>=0;--i)
        if(!strcmp(p->proven_list[i],list)&&!strcmp(p->proven_index[i],index))
            return 1;
    return 0;
}
/* Known std/text wrapper inline (follow-up 10): a callee whose
 * signature and body are exactly one of
 *   fn trim(s: str) -> str { return __strlist_op(s, nil, nil, 7); }
 *   fn starts_with(s: str, p: str) -> bool
 *       { return __strlist_op(s, p, nil, 8); }
 *   fn ends_with(s: str, p: str) -> bool
 *       { return __strlist_op(s, p, nil, 9); }
 * (any name, so a qualified Text__trim import qualifies and a
 * user function with a different body never does; a local
 * shadowing the name was already lowered to __fn_dispatch by
 * the closure desugar and never reaches the call path below)
 * emits the direct runtime form n3g_trim_v / n3g_starts_with_b /
 * n3g_ends_with_b at the call site instead of the wrapper frame
 * plus the kind-multiplexed primitive dispatch -- that frame +
 * dispatch was the floor keeping trim/starts/ends at
 * 0.41-0.60x Python strip/startswith/endswith on short strings.
 * The helpers reproduce the wrapper's depth/cancel check,
 * parameter checks, agent ops tick and the primitive body, in
 * order; declared shifts are the error-trace wrapper frame and
 * its GC safepoint (see the runtime comment). Indirect calls
 * keep the generated wrapper function. Returns the __strlist_op
 * kind (7/8/9) or 0. */
static int gp_text_wrapper_kind(GPParser* p,GPFunc* f){
    if(!f||f->is_native_decl||f->body<0)return 0;
    int kind=0;
    if(f->nargs==1&&!strcmp(f->types[0],"str")&&
       !strcmp(f->ret,"str"))kind=7;
    else if(f->nargs==2&&!strcmp(f->types[0],"str")&&
            !strcmp(f->types[1],"str")&&
            !strcmp(f->ret,"bool"))kind=8;
    else return 0;
    /* { return __strlist_op ( p0 , p1|nil , nil , kind ) ; } */
    int want=14;
    if(f->body_end-f->body!=want)return 0;
    const char* fixed[15]={"{" ,"return","__strlist_op","(",
        NULL,",",NULL,",","nil",",",NULL,")",";","}",NULL};
    for(int i=0;i<want;++i){
        GPToken* t=&p->ts[f->body+i];
        const char* expect=fixed[i];
        if(i==4)expect=f->params[0];
        else if(i==6)expect=kind==7?"nil":f->params[1];
        else if(i==10){
            if(t->kind!=GP_NUMBER)return 0;
            int k=atoi(t->s);
            if(kind==7)return k==7?7:0;
            return (k==8||k==9)?k:0;
        }
        if(!expect||strcmp(t->s,expect))return 0;
    }
    return 0;
}
static GPExpr gp_primary(GPParser* p,int level);
static GPExpr gp_primary(GPParser* p,int level){
    if(level>GP_MAXDEPTH)gp_fail(p,"expression nesting limit");
    int primary_start=p->pos;
    GPToken* t=&p->ts[p->pos++];GPExpr out=gp_ex(NULL,0,0);
    char base_name[64]="";char base_type[64]="";
    if(t->kind==GP_NUMBER){
        double value=strtod(t->s,NULL);
        if(floor(value)==value&&fabs(value)<=9007199254740991.0){
            /* Safe integer literal: exact int64 with a proved bound.
             * value>=0 here (sign is a unary operator), and the
             * double is exact, so the long long spelling is exact
             * for plain, exponent and hex spellings alike. */
            long long iv=(long long)value;
            out=gp_ex_i64(gp_fmt(p,"(N3GI64){%lldLL,0,1}",iv),1,iv);
            out.simple=1;out.lo=iv;out.hi=iv;
        }else{
            int is_int=floor(value)==value?2:0;
            /* Emit as a C double literal: a bare integer literal
             * would overflow C int types for large values and trip
             * -Werror absolute-value in fabs(). */
            int plain_int=1;
            for(const char* q=t->s;*q;++q)if(*q<'0'||*q>'9')plain_int=0;
            out=gp_ex(gp_fmt(p,plain_int?"%s.0":"%s",t->s),1,is_int);
            out.simple=1;
        }
    }
    else if(t->kind==GP_STRING){p->fn_uses_boxed=1;out=gp_ex(gp_fmt(p,"n3g_str(%s)",t->s),0,0);}
    else if(!strcmp(t->s,"true")){out=gp_ex(gp_fmt(p,"1"),2,0);out.simple=1;out.lo=1;out.hi=1;}
    else if(!strcmp(t->s,"false")){out=gp_ex(gp_fmt(p,"0"),2,0);out.simple=1;out.lo=0;out.hi=0;}
    else if(!strcmp(t->s,"nil")){p->fn_uses_boxed=1;out=gp_ex(gp_fmt(p,"n3g_nil()"),0,0);}
    else if(!strcmp(t->s,"(")){out=gp_expr(p,1,level+1);gp_expect(p,")");}
    else if(!strcmp(t->s,"-")||!strcmp(t->s,"!")||!strcmp(t->s,"not")){
        int operand_begin=p->pos;GPExpr a=gp_expr(p,7,level+1);
        const char* operand_type=gp_known_type(p,operand_begin,p->pos);
        gp_check_unary_operand(p,t->s,operand_type);
        if(!strcmp(t->s,"-")){
            if(a.kind==3){out=a.exact
                ?gp_ex_i64(gp_fmt(p,"(N3GI64){-(%s).i,0,1}",a.code),1,a.bound)
                :gp_ex_i64(gp_fmt(p,"n3g_ineg(%s)",a.code),0,a.bound);
                out.lo=-a.hi;out.hi=-a.lo;}
            else if(a.kind==1){out=gp_ex(gp_fmt(p,"(-(%s))",a.code),1,a.is_int);
                out.bound=a.bound;out.lo=-a.hi;out.hi=-a.lo;}
            else out=gp_ex(gp_fmt(p,"(-n3g_number(%s))",gp_box(p,a)),1,0);
        }else{
            if(a.kind==2)out=gp_ex(gp_fmt(p,"(!(%s))",a.code),2,0);
            else out=gp_ex(gp_fmt(p,"(!n3g_truth(%s))",gp_box(p,a)),2,0);
        }
    } else if(t->kind==GP_IDENT) {
        if(gp_take(p,"(")){
            GPExpr args[GP_MAXARGS];int n=0;int arg_start[GP_MAXARGS],arg_end[GP_MAXARGS];
            if(!gp_is(p,")"))do{
                if(n>=GP_MAXARGS)gp_fail(p,"too many arguments");
                arg_start[n]=p->pos;args[n]=gp_expr(p,1,level+1);arg_end[n]=p->pos;n++;
            }while(gp_take(p,","));
            gp_expect(p,")");
            if(!strcmp(t->s,"__fn_new")||!strcmp(t->s,"__fn_id")||
               !strcmp(t->s,"__fn_env")||!strcmp(t->s,"__check")||
               !strcmp(t->s,"__cap_check")||
               !strcmp(t->s,"__json_parse")||
               !strcmp(t->s,"__json_write")||
               !strcmp(t->s,"__upper")||
               !strcmp(t->s,"__parse_int_or")||
               !strcmp(t->s,"__csv_next")||
               !strcmp(t->s,"__raster_shaded")||
               !strcmp(t->s,"__sort_keyed")||
               !strcmp(t->s,"__strlist_op")||
               !strcmp(t->s,"__hash")){
                const int want=!strcmp(t->s,"__strlist_op")?4:
                    !strcmp(t->s,"__raster_shaded")?10:
                    (!strcmp(t->s,"__fn_new")||
                     !strcmp(t->s,"__sort_keyed"))?3:
                    (!strcmp(t->s,"__fn_env")||
                     !strcmp(t->s,"__json_parse")||
                     !strcmp(t->s,"__json_write")||
                     !strcmp(t->s,"__upper"))?1:2;
                if(n!=want)gp_fail(p,"internal primitive arity");
                char* prefix=gp_fmt(p,"(");int slots[GP_MAXARGS];
                /* Blocco D: __check's type literal is compile-time
                   knowledge - do not materialize it into a tmp slot
                   on every captured-variable write. */
                const int nslots=!strcmp(t->s,"__check")?1:
                    !strcmp(t->s,"__strlist_op")?3:n;
                for(int i=0;i<nslots;++i){slots[i]=gp_slot(p);prefix=gp_fmt(p,"%sn3g_tmp[%d]=%s,",prefix,slots[i],gp_box(p,args[i]));}
                if(!strcmp(t->s,"__check")){
                    if(arg_end[1]!=arg_start[1]+1||
                       p->ts[arg_start[1]].kind!=GP_STRING)
                        gp_fail(p,"internal check expects type literal");
                    /* Direct typed check instead of the cold
                       n3g_check_value strcmp dispatch (identical
                       error messages); nominal/handle/i32/f32/bytes
                       keep the generic path, "any" is identity. */
                    const char* lit=p->ts[arg_start[1]].s;
                    const char* helper=
                        !strcmp(lit,"\"int\"")?"n3g_check_int":
                        !strcmp(lit,"\"num\"")?"n3g_check_num":
                        !strcmp(lit,"\"bool\"")?"n3g_check_bool":
                        !strcmp(lit,"\"str\"")?"n3g_check_str":
                        !strcmp(lit,"\"list\"")?"n3g_check_list":
                        !strcmp(lit,"\"map\"")?"n3g_check_map":
                        !strcmp(lit,"\"fn\"")?"n3g_check_fn":
                        !strcmp(lit,"\"nil\"")?"n3g_check_nil":NULL;
                    if(helper)
                        out=gp_ex(gp_fmt(p,"%s%s(n3g_tmp[%d]))",
                            prefix,helper,slots[0]),0,0);
                    else if(!strcmp(lit,"\"any\""))
                        out=gp_ex(gp_fmt(p,"%sn3g_tmp[%d])",
                            prefix,slots[0]),0,0);
                    else
                        out=gp_ex(gp_fmt(p,"%sn3g_check_value(n3g_tmp[%d],%s))",
                            prefix,slots[0],lit),0,0);
                }else if(!strcmp(t->s,"__cap_check")){
                    if(arg_end[1]!=arg_start[1]+1||
                       p->ts[arg_start[1]].kind!=GP_NUMBER)
                        gp_fail(p,"internal cap check expects kind literal");
                    int kind=atoi(p->ts[arg_start[1]].s);
                    if(kind<0||kind>2)gp_fail(p,"internal cap check kind");
                    /* Kind 2 (https ca_file): read roots, "" ok. */
                    const int root_kind=kind==2?0:kind;
                    if(gp_d_any_anchor(p,root_kind)){
                        /* Anchored root: resolve against the main
                         * source directory (blocco D helper emitted
                         * by gp_generate), never the process cwd. */
                        char esc[2200];size_t w=0;
                        for(size_t r=0;p->cap_srcdir[r]&&w+3<sizeof(esc);++r){
                            char ch=p->cap_srcdir[r];
                            if(ch=='\\'||ch=='"')esc[w++]='\\';
                            esc[w++]=ch;
                        }
                        esc[w]=0;
                        out=gp_ex(gp_fmt(p,"%s%s(n3g_tmp[%d],n3g_cap_roots_%d,%d,\"%s\"))",
                            prefix,kind==2?"n3g_cap_check_anchored_empty_ok"
                                          :"n3g_cap_check_anchored",
                            slots[0],root_kind,p->cap_nroots[root_kind],esc),0,0);
                    }else
                    out=gp_ex(gp_fmt(p,"%s%s(n3g_tmp[%d],n3g_cap_roots_%d,%d))",
                        prefix,kind==2?"n3g_cap_check_empty_ok"
                                      :"n3g_cap_check",
                        slots[0],root_kind,p->cap_nroots[root_kind]),0,0);
                }else if(!strcmp(t->s,"__strlist_op")){
                    if(arg_end[3]!=arg_start[3]+1||
                       p->ts[arg_start[3]].kind!=GP_NUMBER)
                        gp_fail(p,"internal strlist op expects kind literal");
                    int kind=atoi(p->ts[arg_start[3]].s);
                    if(kind<0||kind>13)
                        gp_fail(p,"internal strlist op kind");
                    out=gp_ex(gp_fmt(p,
                        "%sn3g_strlist_op(n3g_tmp[%d],n3g_tmp[%d],"
                        "n3g_tmp[%d],%d))",
                        prefix,slots[0],slots[1],slots[2],kind),0,0);
                }else if(!strcmp(t->s,"__hash")){
                    if(arg_end[1]!=arg_start[1]+1||
                       p->ts[arg_start[1]].kind!=GP_NUMBER)
                        gp_fail(p,"internal hash expects kind literal");
                    int kind=atoi(p->ts[arg_start[1]].s);
                    if(kind<0||kind>4)gp_fail(p,"internal hash kind");
                    out=gp_ex(gp_fmt(p,"%sn3g_hash(n3g_tmp[%d],%d))",
                        prefix,slots[0],kind),0,0);
                }else{
                    const char* fn=!strcmp(t->s,"__fn_new")?"n3g_fn_new":
                        !strcmp(t->s,"__fn_id")?"n3g_fn_id":
                        !strcmp(t->s,"__json_parse")?"n3g_json_parse":
                        !strcmp(t->s,"__json_write")?"n3g_json_write":
                        !strcmp(t->s,"__upper")?"n3g_upper":
                        !strcmp(t->s,"__parse_int_or")?"n3g_parse_int_or":
                        !strcmp(t->s,"__csv_next")?"n3g_csv_next":
                        !strcmp(t->s,"__raster_shaded")?
                            "n3g_raster_shaded":
                        !strcmp(t->s,"__sort_keyed")?
                            "n3g_sort_keyed":
                        "n3g_fn_env";
                    char* code=gp_fmt(p,"%s%s(",prefix,fn);
                    for(int i=0;i<n;++i)code=gp_fmt(p,"%s%sn3g_tmp[%d]",code,i?",":"",slots[i]);
                    out=gp_ex(gp_fmt(p,"%s))",code),0,0);
                }
            }else if(gp_builtin(t->s)){
                /* A call through a local shadowing this builtin was
                 * already lowered to __fn_dispatch by the closure
                 * desugar (local-first resolution lives there, once,
                 * for both backends); a builtin-name call reaching
                 * here is the builtin or a synthetic sugar call. */
                {int save_pos=p->pos;p->pos=primary_start;
                 gp_check_builtin_arity(p,t->s,n); /* error at name */
                 p->pos=save_pos;}
                /* SUPERARE blocco1: scalar builtin forms. Pure math,
                 * len, has, contains and list get with a proved-int
                 * index emit direct scalar runtime helpers with the
                 * same domain errors; no varargs dispatch, no boxing.
                 * Effect builtins keep the dispatch (audit wrapper). */
                const char* math1=
                    !strcmp(t->s,"sqrt")?"n3g_sqrt_d":
                    !strcmp(t->s,"abs")?"fabs":
                    !strcmp(t->s,"floor")?"floor":
                    !strcmp(t->s,"ceil")?"ceil":
                    !strcmp(t->s,"sin")?"n3g_sin_d":
                    !strcmp(t->s,"cos")?"n3g_cos_d":
                    !strcmp(t->s,"tan")?"n3g_tan_d":
                    !strcmp(t->s,"asin")?"n3g_asin_d":
                    !strcmp(t->s,"acos")?"n3g_acos_d":
                    !strcmp(t->s,"atan")?"atan":
                    !strcmp(t->s,"sinh")?"n3g_sinh_d":
                    !strcmp(t->s,"cosh")?"n3g_cosh_d":
                    !strcmp(t->s,"tanh")?"tanh":
                    !strcmp(t->s,"log")?"n3g_log_d":
                    !strcmp(t->s,"log10")?"n3g_log10_d":
                    !strcmp(t->s,"exp")?"n3g_exp_d":NULL;
                if(math1&&n==1&&args[0].kind==3&&
                   (!strcmp(t->s,"abs")||
                    (( !strcmp(t->s,"floor")||!strcmp(t->s,"ceil"))&&
                     args[0].exact))){
                    /* Integer-valued input: abs stays int64, floor and
                     * ceil are the identity ONLY when exact is proved
                     * (a kind-3 pair from a boxed operand may carry a
                     * fractional double: floor(any*1000000) must floor).
                     * abs is safe unproved: n3g_iabs handles both. */
                    out=!strcmp(t->s,"abs")
                        ?gp_ex_i64(gp_fmt(p,"n3g_iabs(%s)",args[0].code),
                                   args[0].exact,args[0].bound)
                        :args[0];
                    if(!strcmp(t->s,"abs")){
                        long long m=args[0].lo<0?-args[0].lo:args[0].lo;
                        if(args[0].hi>m)m=args[0].hi;
                        out.lo=0;out.hi=m;
                    }
                }else if(math1&&n==1){
                    char* operand=(args[0].kind==1||args[0].kind==3)
                        ?gp_as_double(p,args[0])
                        :gp_fmt(p,"n3g_number(%s)",gp_box(p,args[0]));
                    int is_int=0;
                    if(!strcmp(t->s,"abs"))is_int=args[0].is_int;
                    else if(!strcmp(t->s,"floor")||!strcmp(t->s,"ceil"))
                        is_int=args[0].is_int==1?1:2;
                    out=gp_ex(gp_fmt(p,"%s(%s)",math1,operand),1,is_int);
                    if(is_int)out.bound=args[0].bound;
                }else if((!strcmp(t->s,"pow")||!strcmp(t->s,"atan2"))&&n==2){
                    char* prefix=gp_fmt(p,"(");char* refs[2];
                    for(int i=0;i<2;++i){
                        GPExpr a=(args[i].kind==1||args[i].kind==3)
                            ?gp_ex(gp_as_double(p,args[i]),1,0)
                            :gp_ex(gp_fmt(p,"n3g_number(%s)",
                                gp_box(p,args[i])),1,0);
                        a.simple=args[i].simple;
                        refs[i]=i==0?gp_sequence_left(p,&prefix,a,args[1])
                                     :a.code;
                    }
                    out=gp_ex(gp_fmt(p,"%s%s(%s,%s))",prefix,
                        !strcmp(t->s,"pow")?"n3g_pow_d":"atan2",
                        refs[0],refs[1]),1,0);
                }else if(!strcmp(t->s,"type")&&n==1){
                    /* Mark for the type(x)=="str" fusion in gp_expr
                     * (fused_op 'Y'): the argument is sequenced once
                     * here, exactly as the generic direct form
                     * slotted it, so an equality against a kind-name
                     * literal can compare .kind instead of building
                     * the type string (literal-cache lookup) and
                     * string-comparing it per element -- the
                     * group_by/index_by inner loop shape. */
                    char* prefix=gp_fmt(p,"(");
                    char* ref=args[0].simple
                        ?gp_box(p,args[0])
                        :gp_sequence(p,&prefix,
                            gp_ex(gp_box(p,args[0]),0,0));
                    out=gp_ex(gp_fmt(p,"%sn3g_b_type(%s))",prefix,ref),0,0);
                    out.fused_op='Y';out.fused_prefix=prefix;
                    out.fused_a=ref;
                }else if(!strcmp(t->s,"len")&&n==1){
                    /* Known-kind len: the slot was checked at
                     * assignment/parameter entry, so the kind
                     * branches in n3g_len_i are unreachable; read
                     * the length field directly (the while
                     * i<len(xs) guard shape pays this per
                     * iteration). Unknown kind keeps n3g_len_i
                     * and its error. */
                    const char* lt=gp_known_type(p,arg_start[0],
                                                 arg_end[0]);
                    if(!strcmp(lt,"list")||!strcmp(lt,"map")||
                       !strcmp(lt,"str")){
                        char* prefix=gp_fmt(p,"(");
                        char* ref=args[0].simple
                            ?gp_box(p,args[0])
                            :gp_sequence(p,&prefix,
                                gp_ex(gp_box(p,args[0]),0,0));
                        const char* field=!strcmp(lt,"list")
                            ?"as.list->len":!strcmp(lt,"map")
                            ?"as.map->len":NULL;
                        out=gp_ex_i64(field
                            ?gp_fmt(p,"%s(N3GI64){(long long)(%s).%s,0,1})",
                                prefix,ref,field)
                            :gp_fmt(p,"%s(N3GI64){(long long)"
                                "n3g_str_len_c((%s).as.str),0,1})",
                                prefix,ref),1,-1);
                    }else
                        out=gp_ex_i64(gp_fmt(p,
                            "(N3GI64){n3g_len_i(%s),0,1}",
                            gp_box(p,args[0])),1,-1);
                    out.lo=0;out.hi=GP_SAFE_INT;
                }else if((!strcmp(t->s,"has")||!strcmp(t->s,"contains"))&&n==2){
                    char* prefix=gp_fmt(p,"(");char* refs[2];
                    refs[0]=gp_sequence_left(p,&prefix,
                        gp_ex(gp_box(p,args[0]),0,0),args[1]);
                    refs[1]=gp_box(p,args[1]);
                    out=gp_ex(gp_fmt(p,"%s%s(%s,%s))",prefix,
                        !strcmp(t->s,"has")?"n3g_has_b":"n3g_contains_b",
                        refs[0],refs[1]),2,0);
                }else if(!strcmp(t->s,"get")&&n==2&&args[1].kind==3&&
                         strcmp(gp_known_type(p,arg_start[0],arg_end[0]),"list")){
                    /* Blocco D: integer index, collection kind not
                       provable (closure cells): scalar index form,
                       generic fallback inside for maps/errors. */
                    char* prefix=gp_fmt(p,"(");
                    char* coll=gp_sequence_left(p,&prefix,
                        gp_ex(gp_box(p,args[0]),0,0),args[1]);
                    out=gp_ex(gp_fmt(p,"%sn3g_get_i(%s,%s))",
                        prefix,coll,args[1].code),0,0);
                    /* Mark for int-context fusion like the index
                     * form below (fused_op 'G'): an int demand
                     * re-emits the load as n3g_get_i_pair/_int
                     * instead of boxing the element. */
                    out.fused_op='G';out.fused_prefix=prefix;
                    out.fused_a=coll;out.fused_b=args[1].code;
                }else if(!strcmp(t->s,"get")&&n==2&&
                         (args[1].kind==3||
                          (args[1].kind==1&&args[1].is_int>=1))&&
                         !strcmp(gp_known_type(p,arg_start[0],arg_end[0]),"list")){
                    /* Proved-bounds form: get(a,i) under a proved
                     * while(i<len(a)) guard skips the bounds check. */
                    int proved=arg_end[0]==arg_start[0]+1&&
                        arg_end[1]==arg_start[1]+1&&
                        p->ts[arg_start[0]].kind==GP_IDENT&&
                        p->ts[arg_start[1]].kind==GP_IDENT&&
                        gp_proven_bound(p,p->ts[arg_start[0]].s,
                                        p->ts[arg_start[1]].s);
                    if(proved){
                        out=gp_ex(gp_fmt(p,"(%s).as.list->data[(size_t)(%s)]",
                            gp_box(p,args[0]),
                            args[1].kind==3
                                ?gp_fmt(p,"(%s).i",args[1].code)
                                :args[1].code),0,0);
                    }else{
                        char* prefix=gp_fmt(p,"(");
                        char* coll=args[0].simple==2?gp_box(p,args[0])
                            :gp_sequence_left(p,&prefix,
                                gp_ex(gp_box(p,args[0]),0,0),args[1]);
                        char* idx=args[1].code;
                        out=gp_ex(gp_fmt(p,"%s%s(%s,%s))",prefix,
                            args[1].kind==3?"n3g_list_get_i"
                                            :"n3g_list_get_d",
                            coll,idx),0,0);
                        if(args[1].kind==3){
                            out.fused_op='L';out.fused_prefix=prefix;
                            out.fused_a=coll;out.fused_b=idx;
                        }
                    }
                }else if(!strcmp(t->s,"set")&&n==3&&args[1].kind==3){
                    /* Perf residui follow-up: proved-integer index
                       for any index expression, not only a numeric
                       literal (the closure-cell shape). Container,
                       index and value are sequenced left-to-right
                       exactly as the generic boxed form evaluated
                       them; a simple index (constant / native var
                       read, which the value expression cannot
                       modify) is embedded without a slot copy. A
                       statically-known list emits n3g_list_set_i*,
                       an unknown kind keeps n3g_b_set_i (generic
                       fallback inside for maps/errors); a kind-3 /
                       kind-1 value stays unboxed. */
                    int known_list=!strcmp(
                        gp_known_type(p,arg_start[0],arg_end[0]),"list");
                    char* prefix=gp_fmt(p,"(");
                    char* coll=gp_sequence(p,&prefix,
                        gp_ex(gp_box(p,args[0]),0,0));
                    char* idx=args[1].simple?args[1].code
                        :gp_sequence(p,&prefix,args[1]);
                    if(args[2].kind==3||args[2].kind==1){
                        char* val=gp_sequence(p,&prefix,args[2]);
                        out=gp_ex(gp_fmt(p,"%s%s(%s,%s,%s))",prefix,
                            args[2].kind==3?"n3g_list_set_i_num"
                                            :"n3g_list_set_i_d",
                            coll,idx,val),0,0);
                    }else{
                        char* val=gp_sequence(p,&prefix,
                            gp_ex(gp_box(p,args[2]),0,0));
                        out=gp_ex(gp_fmt(p,"%s%s(%s,%s,%s))",prefix,
                            known_list?"n3g_list_set_i":"n3g_b_set_i",
                            coll,idx,val),0,0);
                    }
                }else if(!strcmp(t->s,"assert")&&n==1&&args[0].kind==2){
                    out=gp_ex(gp_fmt(p,"((%s)?n3g_nil():(n3g_error(\"assertion failed\"),n3g_nil()))",
                        args[0].code),0,0);
                    p->fn_uses_boxed=1;
                }else{
                    char* prefix=gp_fmt(p,"(");int slots[GP_MAXARGS];
                    for(int i=0;i<n;++i){slots[i]=gp_slot(p);prefix=gp_fmt(p,"%sn3g_tmp[%d]=%s,",prefix,slots[i],gp_box(p,args[i]));}
                    /* Direct-emit pure hot builtins (SUPERARE2
                       blocco 3 adds split/join/lower/slice/keys/
                       range/str/type/monotonic/now_epoch): no
                       varargs strcmp dispatch per call. Arity is
                       compile-checked above; none are agent
                       effects, so audit behaviour is unchanged. */
                    const char* direct=
                        !strcmp(t->s,"push")?"n3g_b_push":
                        !strcmp(t->s,"set")?"n3g_b_set":
                        !strcmp(t->s,"get")?"n3g_get":
                        !strcmp(t->s,"map")?"n3g_map":
                        !strcmp(t->s,"list")?"n3g_b_list":
                        !strcmp(t->s,"print")?"n3g_b_print":
                        !strcmp(t->s,"split")?"n3g_b_split":
                        !strcmp(t->s,"join")?"n3g_b_join":
                        !strcmp(t->s,"lower")?"n3g_b_lower":
                        !strcmp(t->s,"slice")?"n3g_b_slice":
                        !strcmp(t->s,"keys")?"n3g_b_keys":
                        !strcmp(t->s,"range")?"n3g_b_range":
                        !strcmp(t->s,"str")?"n3g_b_str":
                        !strcmp(t->s,"type")?"n3g_b_type":
                        !strcmp(t->s,"monotonic")?"n3g_b_monotonic":
                        !strcmp(t->s,"now_epoch")?"n3g_b_now_epoch":
                        NULL;
                    char* code;
                    if(direct){
                        int variadic=!strcmp(direct,"n3g_b_list")||
                            !strcmp(direct,"n3g_b_print");
                        code=variadic?gp_fmt(p,"%s%s(%d",prefix,direct,n)
                                      :gp_fmt(p,"%s%s(",prefix,direct);
                        for(int i=0;i<n;++i)code=gp_fmt(p,"%s%sn3g_tmp[%d]",code,
                            variadic||i?",":"",slots[i]);
                        code=gp_fmt(p,"%s))",code);
                    }else{
                        code=gp_fmt(p,"%sn3g_builtin(\"%s\",%d",prefix,t->s,n);
                        for(int i=0;i<n;++i)code=gp_fmt(p,"%s,n3g_tmp[%d]",code,slots[i]);
                        code=gp_fmt(p,"%s))",code);
                    }
                    out=gp_ex(code,0,0);
                }
            }else {
                int seeking=0;GPGraph* graph=gp_findgraph(p,t->s,&seeking);
                GPType* record=gp_findtype(p,t->s);
                GPFunc* f=gp_findfunc(p,t->s);
                if(!f&&!graph&&!record){p->pos=primary_start;
                    gp_fail_undefined_function(p,t->s);}
                if((record && record->fields!=n)||
                   (graph && graph->inputs!=n)||(f && f->nargs!=n)){
                    char msg[192];int want=record?record->fields:
                        graph?graph->inputs:f->nargs;
                    snprintf(msg,sizeof(msg),
                        "wrong %s arity: '%.63s' expects %d argument(s), "
                        "received %d",record?"record constructor":
                        graph?"graph":"function",t->s,want,n);
                    p->pos=primary_start;gp_fail(p,msg);}
                for(int i=0;i<n;++i){
                    if(record)gp_static_check(p,record->types[i],arg_start[i],arg_end[i]);
                    else if(graph)gp_static_check(p,"num",arg_start[i],arg_end[i]);
                    else if(f)gp_static_check(p,f->types[i],arg_start[i],arg_end[i]);
                }
                if(graph && seeking && !graph->mod->has_seek)gp_fail(p,"graph has no seek declaration");
                int text_kind=(!record&&!graph&&f)
                    ?gp_text_wrapper_kind(p,f):0;
                if(text_kind==7){
                    /* Known trim wrapper: direct form, argument
                     * embedded once (no GC runs inside the
                     * helper, so the in-flight value needs no
                     * root, as with len/contains). */
                    out=gp_ex(gp_fmt(p,"n3g_trim_v(%s)",
                        gp_box(p,args[0])),0,0);
                }else if(text_kind){
                    /* Known starts_with/ends_with wrapper:
                     * direct scalar-bool form; arguments keep
                     * left-to-right evaluation exactly as the
                     * boxed call sequenced them. */
                    char* prefix=gp_fmt(p,"(");char* refs[2];
                    refs[0]=gp_sequence_left(p,&prefix,
                        gp_ex(gp_box(p,args[0]),0,0),args[1]);
                    refs[1]=gp_box(p,args[1]);
                    out=gp_ex(gp_fmt(p,"%s%s(%s,%s))",prefix,
                        text_kind==8?"n3g_starts_with_b"
                                     :"n3g_ends_with_b",
                        refs[0],refs[1]),2,0);
                }else if(f&&f->native_sig){
                    /* Scalar call: arguments sequenced left-to-right
                     * into scalar slots, unboxed result. */
                    char* prefix=gp_fmt(p,"(");char* refs[GP_MAXARGS];
                    for(int i=0;i<n;++i){
                        GPExpr typed=gp_typed_expr(p,f->types[i],args[i],
                            gp_known_type(p,arg_start[i],arg_end[i]));
                        /* All but the last argument are sequenced
                         * into slots (C argument order is
                         * unspecified); the last is embedded, it
                         * runs after the comma prefix either way. */
                        refs[i]=i+1<n?gp_sequence(p,&prefix,typed)
                                      :typed.code;
                        if(!strcmp(f->types[i],"int"))
                            refs[i]=gp_fmt(p,"(%s).i",refs[i]);
                    }
                    char* code=gp_fmt(p,"%sn3g_nfn_%s(%s",prefix,t->s,
                        p->funcs[p->current_function].native_sig
                            ?"n3g_depth+1":"n3g_call_depth");
                    for(int i=0;i<n;++i)
                        code=gp_fmt(p,"%s,%s",code,refs[i]);
                    code=gp_fmt(p,"%s))",code);
                    if(!strcmp(f->ret,"int")){
                        out=gp_ex_i64(gp_fmt(p,"(N3GI64){%s,0,1}",code),
                                      1,GP_SAFE_INT);
                        out.lo=-GP_SAFE_INT;out.hi=GP_SAFE_INT;
                    }
                    else
                        out=gp_ex(code,gp_native_kind(f->ret),0);
                }else{
                    char* prefix=gp_fmt(p,"(");int slots[GP_MAXARGS];
                    for(int i=0;i<n;++i){slots[i]=gp_slot(p);prefix=gp_fmt(p,"%sn3g_tmp[%d]=%s,",prefix,slots[i],gp_box(p,args[i]));}
                    char* code;
                    if(record){
                        int ti=(int)(record-p->types);
                        for(int i=0;i<n;++i)prefix=gp_fmt(p,"%sn3g_tmp[%d]=n3g_tmp[%d],",prefix,GP_MAXTEMP+i,slots[i]);
                        p->fn_max_temp=GP_MAXTEMP+GP_MAXARGS;
                        code=gp_fmt(p,"%sn3g_record_create(\"%s\",%d,n3g_record_%d_names,n3g_record_%d_types,&n3g_tmp[%d])",
                                   prefix,record->name,n,ti,ti,GP_MAXTEMP);
                    }
                    else if(graph){int gi=(int)(graph-p->graphs);
                        for(int i=0;i<n;++i)prefix=gp_fmt(p,"%sn3g_tmp[%d]=n3g_tmp[%d],",prefix,GP_MAXTEMP+i,slots[i]);
                        p->fn_max_temp=GP_MAXTEMP+GP_MAXARGS;
                        char* input=n?gp_fmt(p,"&n3g_tmp[%d]",GP_MAXTEMP):"NULL";
                        code=gp_fmt(p,"%sn3g_graph_%d(%d,%d,%s)",prefix,gi,seeking,n,input);
                    }
                    else {code=gp_fmt(p,"%sn3g_fn_%s(",prefix,t->s);
                        for(int i=0;i<n;++i)code=gp_fmt(p,"%s%sn3g_tmp[%d]",code,i?",":"",slots[i]);
                        code=gp_fmt(p,"%s)",code);}
                    out=gp_ex(gp_fmt(p,"%s)",code),0,0);
                    /* Typed dispatch candidate (fused_op 'D', like
                     * the list-load 'L'): an indirect arity-1 call
                     * with a proved-exact int argument may run
                     * through n3g_dispatch1_pair when the result
                     * feeds int arithmetic -- the one context that
                     * extracts the boxed result with
                     * n3g_i64_from_number, whose errors and
                     * past-bound cancellation the pair form
                     * reproduces exactly. Every other context
                     * keeps the boxed code above. The callee is
                     * sequenced into its tmp slot first; the
                     * argument code embeds after it (its own tmp
                     * slots were allocated before this call's, so
                     * it cannot overwrite the callee slot). */
                    if(p->has_dispatch1_pair &&
                       !strcmp(t->s,"__fn_dispatch1") && n==2 &&
                       args[1].kind==3 && args[1].exact){
                        char* fp=gp_fmt(p,"(n3g_tmp[%d]=%s,",
                            slots[0],gp_box(p,args[0]));
                        out.fused_op='D';out.fused_prefix=fp;
                        out.fused_a=gp_fmt(p,"n3g_tmp[%d]",slots[0]);
                        out.fused_b=gp_fmt(p,"(%s).i",args[1].code);
                    }
                }
            }
        }else {GPVar* v=gp_findvar(p,t->s);if(!v){p->pos=primary_start;
            gp_fail_unknown_variable(p,t->s);}
            gp_copy_checked(p,base_name,sizeof(base_name),t->s);
            gp_copy_checked(p,base_type,sizeof(base_type),v->type);
            if(v->native==3){out=gp_ex_i64(
                gp_fmt(p,"(N3GI64){%s,0,1}",v->cname),1,GP_SAFE_INT);
                out.lo=-GP_SAFE_INT;out.hi=GP_SAFE_INT;}
            else if(v->native==1)out=gp_ex(gp_fmt(p,"%s",v->cname),1,0);
            else if(v->native==2)out=gp_ex(gp_fmt(p,"%s",v->cname),2,0);
            else out=gp_ex(gp_fmt(p,"%s",v->cname),0,0);
            out.simple=2;}
    }else if(!strcmp(t->s,"["))
        gp_fail(p,"expected expression repair:{\"action\":\"hint\",\"text\":\"no list literals: use list(...)\"}");
    else gp_fail(p,"expected expression");
    for(;;){
        if(gp_is(p,"[")){
            int idx_begin=p->pos+1;
            p->pos++;GPExpr idx=gp_expr(p,1,level+1);int idx_end=p->pos;
            gp_expect(p,"]");
            int proved=base_name[0]&&!strcmp(base_type,"list")&&
                idx_end==idx_begin+1&&p->ts[idx_begin].kind==GP_IDENT&&
                gp_proven_bound(p,base_name,p->ts[idx_begin].s);
            if(proved){
                out=gp_ex(gp_fmt(p,"(%s).as.list->data[(size_t)(%s)]",
                    gp_box(p,out),
                    idx.kind==3?gp_fmt(p,"(%s).i",idx.code):idx.code),0,0);
            }else if((idx.kind==3||
                      (idx.kind==1&&idx.is_int>=1))&&
                     !strcmp(base_type,"list")){
                char* prefix=gp_fmt(p,"(");
                /* A plain variable read (simple==2) needs no slot
                   copy before the index runs: a captured variable
                   reads through its cell (complex, sequenced as
                   before), and a plain slot cannot be modified by
                   the index expression. */
                char* coll=out.simple==2?gp_box(p,out)
                    :gp_sequence_left(p,&prefix,
                        gp_ex(gp_box(p,out),0,0),idx);
                char* at=idx.code;
                out=gp_ex(gp_fmt(p,"%s%s(%s,%s))",prefix,
                    idx.kind==3?"n3g_list_get_i":"n3g_list_get_d",
                    coll,at),0,0);
                if(idx.kind==3){
                    /* Mark for int-context fusion (typed int /
                       int arithmetic): fused_a/b are the sequenced
                       container ref and the index code. */
                    out.fused_op='L';out.fused_prefix=prefix;
                    out.fused_a=coll;out.fused_b=at;
                }
            }else if(idx.kind==3&&idx.exact){
                /* Perf4: proved-exact integer index on a collection
                   of unknown kind (the nested a[i][k] shape: after
                   the first index the element type is unknown, so
                   matmul's inner loads fell back to the generic
                   boxed n3g_get + n3g_index floor check per load).
                   n3g_get_i is the same helper the get() builtin
                   already emits for this shape: list fast path,
                   generic fallback for maps/other kinds, identical
                   errors ("invalid index" past 1e7/negative, bounds,
                   "expected a string" for a map, "indexing requires
                   list or map"). Exact only: a non-exact pair may
                   carry a fractional double, whose generic-path
                   error ("invalid index") list_get_d would not
                   reproduce. Container sequenced before the index,
                   as in the known-list branch above. */
                char* prefix=gp_fmt(p,"(");
                char* coll=out.simple==2?gp_box(p,out)
                    :gp_sequence_left(p,&prefix,
                        gp_ex(gp_box(p,out),0,0),idx);
                out=gp_ex(gp_fmt(p,"%sn3g_get_i(%s,%s))",
                    prefix,coll,idx.code),0,0);
                /* Fused 'G' (unknown-kind load, the nested
                 * a[i][k] shape): int arithmetic / an int slot
                 * re-emits this as n3g_get_i_pair/_int, whose
                 * list fast path extracts the exact int in
                 * place and whose fallback is exactly this
                 * load plus the boxed extraction. Without the
                 * mark, a[i][k]*b[k][j] stayed on the double
                 * path (n3g_number x2, finite check, then a
                 * trunc bound check per iteration). */
                out.fused_op='G';out.fused_prefix=prefix;
                out.fused_a=coll;out.fused_b=idx.code;
            }else{
                char* prefix=gp_fmt(p,"(");
                char* coll=gp_sequence(p,&prefix,gp_ex(gp_box(p,out),0,0));
                char* at=gp_sequence(p,&prefix,gp_ex(gp_box(p,idx),0,0));
                out=gp_ex(gp_fmt(p,"%sn3g_get(%s,%s))",prefix,coll,at),0,0);
            }
            base_name[0]=0;base_type[0]=0;continue;}
        if(gp_take(p,".")){const char* field=gp_name(p,0);
            const char* source_type=gp_known_type(p,primary_start,p->pos-2);
            GPType* record=gp_findtype(p,source_type);
            if(record){
                int found=0;
                for(int i=0;i<record->fields;++i)
                    if(!strcmp(record->names[i],field)){found=1;break;}
                if(!found){p->pos--;
                    gp_fail_record_field(p,record->name,record->names,
                                         record->fields,field);}
            }else if(!strcmp(source_type,"list")||
                     !strcmp(source_type,"str")||
                     !strcmp(source_type,"num")||
                     !strcmp(source_type,"int")||
                     !strcmp(source_type,"bool")){
                const char* hint=
                    !strcmp(field,"append")?"use push(xs, v)":
                    !strcmp(field,"upper")?"use upper(s) (import text)":
                    !strcmp(field,"lower")?"use lower(s)":
                    !strcmp(field,"strip")?"use trim(s) (import text)":
                    !strcmp(field,"split")?"use split(s, sep)":
                    !strcmp(field,"join")?"use join(xs, sep)":
                    !strcmp(field,"len")||!strcmp(field,"length")?
                        "use len(x)":
                    !strcmp(field,"sort")?
                        "use sort_num(xs)/sort_str(xs) (import sort)":
                    !strcmp(field,"reverse")?
                        "use reverse_list(xs) (import list)":
                    !strcmp(field,"index")?
                        "use index_of(xs, v) (import idiom)":
                    !strcmp(field,"replace")?
                        "use replace(s, from, to) (import text)":
                    !strcmp(field,"startswith")?
                        "use starts_with(s, p) (import text)":
                    !strcmp(field,"endswith")?
                        "use ends_with(s, p) (import text)":
                    "NOD3 has no methods: use a free function";
                char msg[448];p->pos--;
                snprintf(msg,sizeof(msg),
                    "field access '.%.63s' on %.63s value: %.200s "
                    "repair:{\"action\":\"hint\",\"text\":\"%.200s\"}",
                    field,source_type,hint,hint);
                gp_fail(p,msg);
            }else if(!strcmp(source_type,"map")){
                char msg[384];p->pos--;
                snprintf(msg,sizeof(msg),
                    "field access '.%.63s' on map value: use [\"%.63s\"] "
                    "repair:{\"action\":\"replace_token\","
                    "\"find\":\".%.63s\",\"text\":\"[\\\"%.63s\\\"]\"}",
                    field,field,field,field);
                gp_fail(p,msg);
            }
            out=gp_ex(gp_fmt(p,"n3g_record_get(%s,\"%s\")",gp_box(p,out),field),0,0);
            base_name[0]=0;base_type[0]=0;continue;}
        break;
    }
    return out;
}
static GPExpr gp_expr(GPParser* p,int minprec,int level){
    int left_begin=p->pos;
    GPExpr left=gp_primary(p,level+1);
    for(;;){int op=gp_prec(p->ts[p->pos].s);if(op<minprec||!op)break;
        int left_end=p->pos;
        const char* s=p->ts[p->pos++].s;int right_begin=p->pos;
        GPExpr right=gp_expr(p,op+1,level+1);
        const char* left_type=gp_known_type(p,left_begin,left_end);
        const char* right_type=gp_known_type(p,right_begin,p->pos);
        gp_check_binary_operands(p,s,left_type,right_type);
        if(!strcmp(s,"and")||!strcmp(s,"&&")){
            char* l=left.kind==2?left.code:gp_fmt(p,"n3g_truth(%s)",gp_box(p,left));
            char* r=right.kind==2?right.code:gp_fmt(p,"n3g_truth(%s)",gp_box(p,right));
            left=gp_ex(gp_fmt(p,"((%s)?(%s):0)",l,r),2,0);
            continue;
        }
        if(!strcmp(s,"or")||!strcmp(s,"||")){
            char* l=left.kind==2?left.code:gp_fmt(p,"n3g_truth(%s)",gp_box(p,left));
            char* r=right.kind==2?right.code:gp_fmt(p,"n3g_truth(%s)",gp_box(p,right));
            left=gp_ex(gp_fmt(p,"((%s)?1:(%s))",l,r),2,0);
            continue;
        }
        int equality=!strcmp(s,"==")||!strcmp(s,"!=");
        if(!equality&&(left.kind==2||right.kind==2)){
            char* prefix=gp_fmt(p,"(");
            char* a=gp_sequence_left(p,&prefix,gp_ex(gp_box(p,left),0,0),right);
            char* b=gp_box(p,right);
            left=gp_ex(gp_fmt(p,"%sn3g_binary(\"%s\",%s,%s))",prefix,s,a,b),0,0);
            continue;
        }
        /* A concat chain (fused_op 'C') is proved str even though
         * gp_known_type cannot see through a+b: without this the
         * chain flattening below never fires past two operands. */
        int strings=(!strcmp(left_type,"str")||left.fused_op=='C')&&
            (!strcmp(right_type,"str")||right.fused_op=='C');
        int str_mixed=(!strcmp(left_type,"str")||!strcmp(right_type,"str"))&&
            (!strcmp(left_type,"any")||!strcmp(right_type,"any"));
        if(equality&&left.kind!=0&&right.kind!=0&&left.kind!=right.kind&&
           !((left.kind==1||left.kind==3)&&(right.kind==1||right.kind==3))){
            /* Cross-kind equality is false, but both operands still
             * evaluate left-to-right for their side effects. */
            char* prefix=gp_fmt(p,"(");
            (void)gp_sequence(p,&prefix,left);
            (void)gp_sequence(p,&prefix,right);
            left=gp_ex(gp_fmt(p,"%s%d)",prefix,!strcmp(s,"!=")),2,0);
            continue;
        }
        /* any+any may be string concatenation and any<any may be a
         * string comparison: scalar path only when an operand is
         * proved numeric (then a string other side is the same
         * "expected a number" error the boxed operator raises). */
        int needs_boxed=!equality&&
            (!strcmp(s,"+")||!strcmp(s,"<")||!strcmp(s,"<=")||
             !strcmp(s,">")||!strcmp(s,">="))&&
            left.kind!=1&&left.kind!=3&&right.kind!=1&&right.kind!=3&&
            !gp_known_numeric(left_type)&&!gp_known_numeric(right_type);
        if(!equality&&(strings||str_mixed||needs_boxed)){
            if(strings&&!strcmp(s,"+")){
                /* Concat chain flattening: a+b+c+... (f-strings
                 * desugar to exactly this) used to copy the growing
                 * prefix at every +. Operand codes are kept in
                 * fused_a (newline-joined; count in fused_exact,
                 * per-operand flags in fused_b, sequencing prefix
                 * in fused_prefix) so a third operand can rebuild
                 * the expression as one n3g_str_concatN call.
                 * Complex operands sequence into GC-rooted slots
                 * in left-to-right order; var reads stay inline
                 * (slot copies ate the saving at small parts:
                 * chain8 60 -> 68 ms) and are captured into slots
                 * only when a later complex operand could modify
                 * them, preserving evaluation order and error
                 * precedence. Literals are pure. Two operands keep
                 * the inline n3g_str_concat. Chains cap at 8
                 * operands; past that the chain materialises and
                 * a fresh chain starts from it. */
                int right_pure=right.simple==2||
                    !strncmp(gp_box(p,right),"n3g_str(\"",9);
                if(left.fused_op=='C'&&left.fused_exact<8){
                    char* cprefix=gp_fmt(p,"%s",left.fused_prefix);
                    char* ops=left.fused_a;
                    char* flags=gp_fmt(p,"%s",left.fused_b);
                    if(!right_pure){
                        char* rebuilt=gp_fmt(p,"");
                        const char* cur=ops;
                        for(int i=0;i<left.fused_exact;++i){
                            const char* nl=strchr(cur,'\n');
                            size_t len=nl?(size_t)(nl-cur):strlen(cur);
                            char* piece=gp_fmt(p,"%.*s",(int)len,cur);
                            if(flags[i]=='v'){
                                piece=gp_sequence(p,&cprefix,
                                    gp_ex(piece,0,0));
                                flags[i]='s';
                            }
                            rebuilt=gp_fmt(p,"%s%s%s",rebuilt,
                                i?"\n":"",piece);
                            cur=nl?nl+1:cur+len;
                        }
                        ops=rebuilt;
                    }
                    char* rop;char rflag;
                    if(right_pure){
                        rop=gp_box(p,right);
                        rflag=right.simple==2?'v':'l';
                    }else{
                        rop=gp_sequence(p,&cprefix,
                            gp_ex(gp_box(p,right),0,0));
                        rflag='s';
                    }
                    ops=gp_fmt(p,"%s\n%s",ops,rop);
                    flags=gp_fmt(p,"%s%c",flags,rflag);
                    int count=left.fused_exact+1;
                    char* call_ops=gp_fmt(p,"");
                    const char* cur=ops;
                    for(int i=0;i<count;++i){
                        const char* nl=strchr(cur,'\n');
                        size_t len=nl?(size_t)(nl-cur):strlen(cur);
                        call_ops=gp_fmt(p,"%s%s%.*s",call_ops,
                            i?",":"",(int)len,cur);
                        cur=nl?nl+1:cur+len;
                    }
                    left=gp_ex(gp_fmt(p,"%sn3g_str_concat%d(%s))",
                        cprefix,count,call_ops),0,0);
                    left.fused_op='C';left.fused_exact=count;
                    left.fused_prefix=cprefix;left.fused_a=ops;
                    left.fused_b=flags;
                }else{
                    char* cprefix=gp_fmt(p,"(");
                    int left_pure=left.simple==2||
                        !strncmp(gp_box(p,left),"n3g_str(\"",9);
                    char* ca;char fa;
                    if(left_pure&&(right_pure||left.simple!=2)){
                        ca=gp_box(p,left);
                        fa=left.simple==2?'v':'l';
                    }else{
                        ca=gp_sequence(p,&cprefix,
                            gp_ex(gp_box(p,left),0,0));
                        fa='s';
                    }
                    char* cb;char fb;
                    if(right_pure){
                        cb=gp_box(p,right);
                        fb=right.simple==2?'v':'l';
                    }else{
                        cb=gp_sequence(p,&cprefix,
                            gp_ex(gp_box(p,right),0,0));
                        fb='s';
                    }
                    left=gp_ex(gp_fmt(p,"%sn3g_str_concat(%s,%s))",
                        cprefix,ca,cb),0,0);
                    left.fused_op='C';left.fused_exact=2;
                    left.fused_prefix=cprefix;
                    left.fused_a=gp_fmt(p,"%s\n%s",ca,cb);
                    left.fused_b=gp_fmt(p,"%c%c",fa,fb);
                }
            }else{
                char* prefix=gp_fmt(p,"(");
                char* a=gp_sequence_left(p,&prefix,
                    gp_ex(gp_box(p,left),0,0),right);
                char* b=gp_box(p,right);
                if(strings)
                    left=gp_ex(gp_fmt(p,"%sn3g_str_cmp(%s,%s)%s0)",
                        prefix,a,b,s),2,0);
                else
                    left=gp_ex(gp_fmt(p,"%sn3g_binary(\"%s\",%s,%s))",
                        prefix,s,a,b),0,0);
            }
            continue;
        }
        if(equality&&
           ((left.fused_op=='Y'&&right_begin+1==p->pos&&
             p->ts[right_begin].kind==GP_STRING)||
            (right.fused_op=='Y'&&left_begin+1==left_end&&
             p->ts[left_begin].kind==GP_STRING))){
            /* type(x)=="str" (either order) is a kind compare for
             * every name type() can return for a non-record value;
             * a record's type() is its nominal name, which is none
             * of these literals, and its kind differs from all of
             * them, so the compare is exact. Other literals
             * ("int", a nominal name, escapes) keep the string
             * form below. The literal side is pure, so evaluation
             * order is the type() argument alone. */
            const char* lit=left.fused_op=='Y'
                ?p->ts[right_begin].s:p->ts[left_begin].s;
            const char* kind=
                !strcmp(lit,"\"nil\"")?"N3G_NIL":
                !strcmp(lit,"\"num\"")?"N3G_NUMBER":
                !strcmp(lit,"\"bool\"")?"N3G_BOOLEAN":
                !strcmp(lit,"\"str\"")?"N3G_STRING":
                !strcmp(lit,"\"list\"")?"N3G_LIST":
                !strcmp(lit,"\"map\"")?"N3G_MAP":
                !strcmp(lit,"\"fn\"")?"N3G_FUNCTION":NULL;
            if(kind){
                GPExpr y=left.fused_op=='Y'?left:right;
                left=gp_ex(gp_fmt(p,"%s%s((%s).kind==%s))",
                    y.fused_prefix,!strcmp(s,"!=")?"!":"",
                    y.fused_a,kind),2,0);
                continue;
            }
        }
        if(equality&&strings){
            char* prefix=gp_fmt(p,"(");
            char* a=gp_sequence_left(p,&prefix,gp_ex(gp_box(p,left),0,0),right);
            char* b=gp_box(p,right);
            left=gp_ex(gp_fmt(p,"%s%sn3g_str_equal(%s,%s))",prefix,
                !strcmp(s,"!=")?"!":"",a,b),2,0);
            continue;
        }
        if(left.kind==0&&right.kind==0&&
           !gp_known_numeric(left_type)&&!gp_known_numeric(right_type)&&
           strcmp(left_type,"any")&&strcmp(right_type,"any")){
            /* Both statically non-numeric (records, lists, bools with
             * ==, nil...): boxed semantics decide. */
            char* prefix=gp_fmt(p,"(");
            char* a=gp_sequence_left(p,&prefix,left,right);
            char* b=right.code;
            left=gp_ex(gp_fmt(p,"%sn3g_binary(\"%s\",%s,%s))",prefix,s,a,b),0,0);
            continue;
        }
        if(equality&&left.kind==0&&right.kind==0&&
           !gp_known_numeric(left_type)&&!gp_known_numeric(right_type)){
            char* prefix=gp_fmt(p,"(");
            char* a=gp_sequence_left(p,&prefix,left,right);
            char* b=right.code;
            left=gp_ex(gp_fmt(p,"%sn3g_binary(\"%s\",%s,%s))",prefix,s,a,b),0,0);
            continue;
        }
        /* Unknown-kind load in int arithmetic (a[i][k]*b[k][j],
         * s + a[i][k], a[i][k] - x): extract pairs inside the
         * loads, exactly as the known-list 'L' fusion below does
         * for one boxed side -- extended to load*load, which the
         * old code left on the double path. Only +,-,* and only
         * when the other side is a pair (kind 3), another load,
         * or (for - and *, where the boxed path already demanded
         * numbers) any boxed value: a G+G or G+any '+' never
         * reaches here (needs_boxed above keeps string
         * concatenation), and the guard below keeps it that way.
         * Left pair is sequenced before the right side runs, so
         * evaluation order and error precedence match the boxed
         * form; each load is emitted once (the fused form
         * replaces, never duplicates, the boxed code). */
        if((!strcmp(s,"+")||!strcmp(s,"-")||!strcmp(s,"*"))&&
           ((left.kind==0&&(left.fused_op=='G'||left.fused_op=='L'))||
            (right.kind==0&&(right.fused_op=='G'||right.fused_op=='L')))&&
           (left.kind==0||left.kind==3)&&(right.kind==0||right.kind==3)&&
           !(!strcmp(s,"+")&&
             ((left.fused_op=='G'&&right.kind==0&&
               right.fused_op!='G'&&right.fused_op!='L')||
              (right.fused_op=='G'&&left.kind==0&&
               left.fused_op!='G'&&left.fused_op!='L')))){
            if(!strcmp(s,"*")&&left.kind==0&&
               right.kind==0&&right.fused_op=='G'){
                /* Load*load multiply (a[i][k]*b[k][j]): sequence
                 * the left load boxed, as the double path did,
                 * then one helper loads the right element and
                 * multiplies -- its small-exact-int fast path
                 * avoids two pair constructions and the pair
                 * multiply checks, which measured slower than
                 * the double path they replaced. Right coll
                 * sequencing runs after the left load, its
                 * index inside the helper call, so evaluation
                 * order is unchanged. No fused form: an int
                 * demand checks the resulting pair, and the
                 * common s+product shape fuses at the '+'. */
                char* prefix=gp_fmt(p,"(");
                char* lv=gp_sequence_left(p,&prefix,left,right);
                char* code=gp_fmt(p,"%s%sn3g_mul_boxed_get_i(%s,%s,%s))",
                    prefix,right.fused_prefix+1,lv,
                    right.fused_a,right.fused_b);
                left=gp_ex_i64(code,0,-1);
                continue;
            }
            char* lp=left.kind==3?left.code:
                left.fused_op=='G'
                    ?gp_fmt(p,"%sn3g_get_i_pair(%s,%s))",
                        left.fused_prefix,left.fused_a,left.fused_b):
                left.fused_op=='L'
                    ?gp_fmt(p,"%sn3g_list_get_i_pair(%s,%s))",
                        left.fused_prefix,left.fused_a,left.fused_b):
                    gp_fmt(p,"n3g_i64_from_number(%s)",left.code);
            char* rp=right.kind==3?right.code:
                right.fused_op=='G'
                    ?gp_fmt(p,"%sn3g_get_i_pair(%s,%s))",
                        right.fused_prefix,right.fused_a,right.fused_b):
                right.fused_op=='L'
                    ?gp_fmt(p,"%sn3g_list_get_i_pair(%s,%s))",
                        right.fused_prefix,right.fused_a,right.fused_b):
                    gp_fmt(p,"n3g_i64_from_number(%s)",right.code);
            char* prefix=gp_fmt(p,"(");
            GPExpr le=gp_ex_i64(lp,0,-1);le.simple=left.simple;
            char* a=gp_sequence_left(p,&prefix,le,right);
            left=gp_ex_i64(gp_fmt(p,"%s%s(%s,%s))",prefix,
                !strcmp(s,"+")?"n3g_iadd":
                !strcmp(s,"-")?"n3g_isub":"n3g_imul",a,rp),0,-1);
            left.fused_op=s[0];left.fused_exact=0;left.fused_boxed=0;
            left.fused_prefix=prefix;left.fused_a=a;left.fused_b=rp;
            continue;
        }
        /* Scalar numeric/bool path. Boxed operands are sequenced raw
         * first (evaluation order and side effects unchanged), then
         * extracted with the same runtime check the boxed binary
         * operator would have applied. */
        char* prefix=gp_fmt(p,"(");
        char* a=gp_sequence_left(p,&prefix,left,right);
        /* Right operand embedded directly, except a complex boxed
         * right side of an equality, whose code would be read twice
         * (kind check + value). */
        char* b=(equality&&right.kind==0&&right.simple==0&&
                 (left.kind==1||left.kind==3))
            ?gp_sequence(p,&prefix,right):right.code;
        /* Double view of a sequenced operand (refs are plain slots,
         * so reading .i/.exact here never re-evaluates anything). */
        char* ad=left.kind==1?a:left.kind==3
            ?(left.exact?gp_fmt(p,"((double)%s.i)",a)
                         :gp_fmt(p,"n3g_i64_double(%s)",a))
            :gp_fmt(p,"n3g_number(%s)",a);
        char* bd=right.kind==1?b:right.kind==3
            ?(right.exact?gp_fmt(p,"((double)%s.i)",b)
                          :gp_fmt(p,"n3g_i64_double(%s)",b))
            :gp_fmt(p,"n3g_number(%s)",b);
        if(equality){
            char* cmp;
            if(left.kind==3&&right.kind==3&&left.exact&&right.exact)
                cmp=gp_fmt(p,"%s.i%s%s.i",a,s,b);
            else if((left.kind==1||left.kind==3)&&
                    (right.kind==1||right.kind==3))
                cmp=gp_fmt(p,"%s%s%s",ad,s,bd);
            else if(left.kind==2&&right.kind==2)
                cmp=gp_fmt(p,"%s%s%s",a,s,b);
            else if(left.kind==1||left.kind==3)
                cmp=gp_fmt(p,"%s.kind==N3G_NUMBER&&%s.as.number%s%s",
                    b,b,s,ad);
            else if(right.kind==1||right.kind==3)
                cmp=gp_fmt(p,"%s.kind==N3G_NUMBER&&%s.as.number%s%s",
                    a,a,s,bd);
            else if(left.kind==2)
                cmp=gp_fmt(p,"%s.kind==N3G_BOOLEAN&&%s.as.boolean%s%s",
                    b,b,s,a);
            else if(right.kind==2)
                cmp=gp_fmt(p,"%s.kind==N3G_BOOLEAN&&%s.as.boolean%s%s",
                    a,a,s,b);
            else
                cmp=gp_fmt(p,"n3g_binary(\"%s\",%s,%s).as.boolean",s,a,b);
            left=gp_ex(gp_fmt(p,"%s%s)",prefix,cmp),2,0);
            continue;
        }
        if((!strcmp(s,"+")||!strcmp(s,"-")||!strcmp(s,"*"))&&
           left.kind==3&&right.kind==3){
            long long bound=!strcmp(s,"*")
                ?gp_bound_mul(left.bound,right.bound)
                :gp_bound_add(left.bound,right.bound);
            long long rlo,rhi;
            {GPExpr tmp=gp_ex(NULL,3,0);gp_range_binary(&tmp,s,left,right);
             rlo=tmp.lo;rhi=tmp.hi;}
            if(left.exact&&right.exact&&rlo>=-GP_SAFE_INT&&rhi<=GP_SAFE_INT){
                /* Range-proved: result inside the safe bound, plain
                 * int64 arithmetic, no check at all. */
                left=gp_ex_i64(gp_fmt(p,"%s(N3GI64){%s.i%s%s.i,0,1})",
                    prefix,a,s,b),1,bound);
                left.lo=rlo;left.hi=rhi;
            }else{
                int both_exact=left.exact&&right.exact;
                left=gp_ex_i64(gp_fmt(p,"%s%s(%s,%s))",prefix,
                    !strcmp(s,"+")?"n3g_iadd":
                    !strcmp(s,"-")?"n3g_isub":"n3g_imul",a,b),0,bound);
                /* Remember operands+prefix so an int-demand context
                 * can fuse op+bound-check into one branch. The
                 * prefix (left sequencing) must run first either
                 * way; fused_a/b are the sequenced refs. */
                left.fused_op=s[0];
                left.fused_exact=both_exact;
                left.fused_prefix=prefix;
                left.fused_a=a;
                left.fused_b=b;
                left.lo=rlo;left.hi=rhi;
            }
        }else if(!strcmp(s,"%")&&left.kind==3&&right.kind==3){
            long long bound=right.bound>0?right.bound-1:-1;
            long long dividend_lo=left.lo;
            left=gp_ex_i64(gp_fmt(p,"%sn3g_imod(%s,%s))",prefix,a,b),
                           left.exact&&right.exact,bound);
            if(bound>=0){left.lo=dividend_lo>=0?0:-bound;left.hi=bound;}
        }else if((!strcmp(s,"+")||!strcmp(s,"-")||!strcmp(s,"*"))&&
                 ((left.kind==3&&right.kind==0)||
                  (left.kind==0&&right.kind==3))){
            /* Int expression op boxed value (totale + a[i]): pair
             * extraction keeps old errors/semantics, and an
             * int-demand context fuses to a checked int64 op. A
             * list-element load (fused_op 'L') extracts the pair
             * inside the load instead: identical errors/order, no
             * boxed temporary round-trip. */
            int right_boxed=right.kind==0;
            int load_pair=(right_boxed&&(right.fused_op=='L'||
                                         right.fused_op=='D'))||
                          (!right_boxed&&(left.fused_op=='L'||
                                          left.fused_op=='D'));
            if(load_pair&&!right_boxed){
                /* Left load/dispatch: sequence the pair before the
                   right operand runs, as the boxed form was
                   sequenced. */
                char* pair=left.fused_op=='D'
                    ?gp_fmt(p,"%sn3g_dispatch1_pair(%s,%s))",
                        left.fused_prefix,left.fused_a,left.fused_b)
                    :gp_fmt(p,"%sn3g_list_get_i_pair(%s,%s))",
                        left.fused_prefix,left.fused_a,left.fused_b);
                prefix=gp_fmt(p,"(");
                a=gp_sequence(p,&prefix,gp_ex_i64(pair,0,-1));
            }else if(load_pair){
                b=right.fused_op=='D'
                    ?gp_fmt(p,"%sn3g_dispatch1_pair(%s,%s))",
                        right.fused_prefix,right.fused_a,right.fused_b)
                    :gp_fmt(p,"%sn3g_list_get_i_pair(%s,%s))",
                        right.fused_prefix,right.fused_a,right.fused_b);
            }
            const char* fn=load_pair
                    ?(!strcmp(s,"+")?"n3g_iadd":
                      !strcmp(s,"*")?"n3g_imul":"n3g_isub")
                :!strcmp(s,"+")
                    ?(right_boxed?"n3g_iadd_boxed":"n3g_iadd_boxed_r"):
                !strcmp(s,"*")
                    ?(right_boxed?"n3g_imul_boxed":"n3g_imul_boxed_r"):
                right_boxed?"n3g_isub_boxed":"n3g_isub_boxed_r";
            left=gp_ex_i64(gp_fmt(p,"%s%s(%s,%s))",prefix,fn,a,b),0,-1);
            left.fused_op=s[0];
            left.fused_boxed=load_pair?0:(right_boxed?1:2);
            left.fused_exact=0;
            left.fused_prefix=prefix;
            left.fused_a=a;
            left.fused_b=b;
        }else if(!strcmp(s,"+")||!strcmp(s,"-")||!strcmp(s,"*")){
            int is_int=(left.is_int>=1&&right.is_int>=1)?2:0;
            long long bound=!strcmp(s,"*")
                ?gp_bound_mul(left.bound,right.bound)
                :gp_bound_add(left.bound,right.bound);
            GPExpr range_tmp=gp_ex(NULL,1,0);
            gp_range_binary(&range_tmp,s,left,right);
            if(is_int==2&&range_tmp.lo>=-GP_SAFE_INT&&
               range_tmp.hi<=GP_SAFE_INT)is_int=1;
            /* Both operands bounded safe ints: +,-,* cannot overflow
             * to inf (max |result| ~8.1e31), finite check is dead. */
            if(left.is_int==1&&right.is_int==1)
                left=gp_ex(gp_fmt(p,"%s(%s%s%s))",prefix,ad,s,bd),1,is_int);
            else
                left=gp_ex(gp_fmt(p,"%sn3g_finite_d(%s%s%s))",prefix,ad,s,bd),1,is_int);
            left.bound=bound;
            left.lo=range_tmp.lo;left.hi=range_tmp.hi;
        }else if(!strcmp(s,"/")){
            if(left.is_int==1&&right.is_int==1)
                left=gp_ex(gp_fmt(p,"%sn3g_div_fast(%s,%s))",prefix,ad,bd),1,0);
            else
                left=gp_ex(gp_fmt(p,"%sn3g_finite_d(n3g_div_fast(%s,%s)))",
                    prefix,ad,bd),1,0);
        }else if(!strcmp(s,"%")){
            int is_int=(left.is_int==1||right.is_int==1)?1:
                (left.is_int>=1&&right.is_int>=1)?2:0;
            left=gp_ex(gp_fmt(p,"%sn3g_mod_fast(%s,%s))",prefix,ad,bd),1,is_int);
            if(right.bound>0)left.bound=right.bound-1;
        }else if(left.kind==3&&right.kind==3&&left.exact&&right.exact){
            left=gp_ex(gp_fmt(p,"%s%s.i%s%s.i)",prefix,a,s,b),2,0);
        }else{
            left=gp_ex(gp_fmt(p,"%s%s%s%s)",prefix,ad,s,bd),2,0);
        }
    }
    return left;
}
static void gp_emit_source_line(GPParser* p){
 if(p->pos<0||p->pos>=p->size)return;
 const GPToken* t=&p->ts[p->pos];
 int file=t->file_id;
 if(file<0||file>=p->files||t->line<1)return;
 const char* filename=p->filenames[file];
 char escaped[GP_MAXPATH*2+1];
 size_t n=0;
 for(size_t i=0;filename[i]&&i<GP_MAXPATH;++i){
  unsigned char c=(unsigned char)filename[i];
  if(c<32 || c>126)c='_';
  if(c=='\\' || c=='"')escaped[n++]='\\';
  escaped[n++]=(char)c;
 }
 escaped[n]=0;
 gp_emit(p,"\n#line %d \"%s\"\n",t->line,escaped);
}
/* Maturita2 A tick_at: escaped filename for enter_at emission. */
static void gp_escape_filename(GPParser* p,int file,char* escaped,
                               size_t cap){
 const char* filename=(file>=0&&file<p->files)?p->filenames[file]:"";
 size_t n=0;
 for(size_t i=0;filename[i]&&i<GP_MAXPATH&&n+2<cap;++i){
  unsigned char c=(unsigned char)filename[i];
  if(c<32||c>126)c='_';
  if(c=='\\'||c=='"')escaped[n++]='\\';
  escaped[n++]=(char)c;
 }
 escaped[n]=0;
}
/* Single-descriptor frame: one static const descriptor beside each
 * function carries name/file/enter-line/root-counts; the enter
 * stores only its pointer (see N3GFrameDesc in the runtime). */
static void gp_emit_frame_desc(GPParser* p,const char* fn_name,
                               const char* suffix,
                               const char* escaped_file,int line,
                               int nl,int nt){
 gp_emit(p,"static const N3GFrameDesc n3g_desc_%s%s="
           "{\"%s\",\"%s\",%d,%d,%d};\n",
         fn_name,suffix,fn_name,escaped_file,line,nl,nt);
}
static int gp_block(GPParser* p,int level);
/* Wrap expr with the cheapest correct type enforcement: nothing when the
 * static type already proves the annotation, a direct check when only the
 * numeric/bool shape needs validating, full n3g_typed otherwise. */
static GPExpr gp_typed_expr(GPParser* p,const char* type,GPExpr expr,const char* known){
    if(!strcmp(type,"any"))return gp_ex(gp_box(p,expr),0,0);
    if(!strcmp(type,"int")){
        /* Result is always a proved-exact kind 3: storage extraction
         * is then a plain .i read with no second check. */
        GPExpr out;
        if(expr.kind==3&&expr.exact){
            out=expr;
        }else if(expr.kind==3&&expr.fused_op&&expr.fused_boxed){
            const char* fn=expr.fused_op=='+'
                    ?(expr.fused_boxed==1?"n3g_iadd_checked_boxed"
                                          :"n3g_iadd_checked_boxed_r"):
                expr.fused_op=='*'
                    ?(expr.fused_boxed==1?"n3g_imul_checked_boxed"
                                          :"n3g_imul_checked_boxed_r"):
                expr.fused_boxed==1?"n3g_isub_checked_boxed"
                                    :"n3g_isub_checked_boxed_r";
            out=gp_ex_i64(gp_fmt(p,"(N3GI64){%s%s(%s,%s)),0,1}",
                expr.fused_prefix,fn,expr.fused_a,expr.fused_b),
                1,GP_SAFE_INT);
        }else if(expr.kind==3&&expr.fused_op&&expr.fused_exact){
            /* One-sided check when range analysis proves the other
             * side cannot leave the bound. */
            const char* fn=
                expr.fused_op=='+'
                    ?(expr.lo>=-GP_SAFE_INT?"n3g_iadd_checked_ll_hi":
                      expr.hi<=GP_SAFE_INT?"n3g_iadd_checked_ll_lo"
                                           :"n3g_iadd_checked_ll")
                :expr.fused_op=='-'
                    ?(expr.lo>=-GP_SAFE_INT?"n3g_isub_checked_ll_hi":
                      expr.hi<=GP_SAFE_INT?"n3g_isub_checked_ll_lo"
                                           :"n3g_isub_checked_ll")
                    :(expr.lo>=-GP_SAFE_INT?"n3g_imul_checked_ll_hi":
                      expr.hi<=GP_SAFE_INT?"n3g_imul_checked_ll_lo"
                                           :"n3g_imul_checked_ll");
            out=gp_ex_i64(gp_fmt(p,"(N3GI64){%s%s((%s).i,(%s).i)),0,1}",
                expr.fused_prefix,fn,expr.fused_a,expr.fused_b),
                1,GP_SAFE_INT);
        }else if(expr.kind==3&&expr.fused_op){
            out=gp_ex_i64(gp_fmt(p,"(N3GI64){%s%s(%s,%s)),0,1}",
                expr.fused_prefix,
                expr.fused_op=='+'?"n3g_iadd_checked":
                expr.fused_op=='-'?"n3g_isub_checked"
                                   :"n3g_imul_checked",
                expr.fused_a,expr.fused_b),1,GP_SAFE_INT);
        }else if(expr.kind==3){
            out=gp_ex_i64(gp_fmt(p,"n3g_i64_checked(%s)",expr.code),
                          1,GP_SAFE_INT);
        }else if(expr.kind==1&&expr.is_int==1){
            out=gp_ex_i64(gp_fmt(p,"(N3GI64){(long long)(%s),0,1}",
                expr.code),1,expr.bound);
        }else if(expr.kind==1&&expr.is_int==2){
            out=gp_ex_i64(gp_fmt(p,
                "(N3GI64){(long long)n3g_int_bound_d(%s),0,1}",
                expr.code),1,GP_SAFE_INT);
        }else if(expr.kind==1){
            out=gp_ex_i64(gp_fmt(p,
                "(N3GI64){(long long)n3g_check_int_d(%s),0,1}",
                expr.code),1,GP_SAFE_INT);
        }else if(expr.kind==0&&(expr.fused_op=='L'||
                                expr.fused_op=='G')){
            /* Element load into int (known list 'L', unknown
             * kind 'G'): bounds + element check fused, same
             * errors in the same order. */
            out=gp_ex_i64(gp_fmt(p,
                "(N3GI64){%s%s(%s,%s)),0,1}",
                expr.fused_prefix,
                expr.fused_op=='L'?"n3g_list_get_i_int"
                                  :"n3g_get_i_int",
                expr.fused_a,expr.fused_b),
                1,GP_SAFE_INT);
        }else{
            out=gp_ex_i64(gp_fmt(p,"(N3GI64){n3g_check_int_i64(%s),0,1}",
                gp_box(p,expr)),1,GP_SAFE_INT);
        }
        out.lo=expr.lo<-GP_SAFE_INT?-GP_SAFE_INT:expr.lo;
        out.hi=expr.hi>GP_SAFE_INT?GP_SAFE_INT:expr.hi;
        out.simple=expr.simple;
        return out;
    }
    if(!strcmp(type,"num")){
        if(expr.kind==1)return expr;
        if(expr.kind==3){
            GPExpr out=gp_ex(gp_as_double(p,expr),1,expr.exact?1:2);
            out.bound=expr.bound;out.simple=expr.simple;return out;
        }
        return gp_ex(gp_fmt(p,"(n3g_check_num(%s)).as.number",
            gp_box(p,expr)),1,0);
    }
    if(!strcmp(type,"bool")){
        if(expr.kind==2)return expr;
        return gp_ex(gp_fmt(p,"(n3g_check_bool(%s)).as.boolean",
            gp_box(p,expr)),2,0);
    }
    if(!strcmp(type,known))return gp_ex(gp_box(p,expr),0,0);
    /* Fast kind checks (same errors as n3g_typed): the closure
     * dispatch/env path checks fn/list on every indirect call and
     * paid the strcmp chain in n3g_typed there. */
    if(!strcmp(type,"str")||!strcmp(type,"list")||
       !strcmp(type,"map")||!strcmp(type,"fn")||
       !strcmp(type,"nil"))
        return gp_ex(gp_fmt(p,"n3g_check_%s(%s)",type,
                            gp_box(p,expr)),0,0);
    return gp_ex(gp_fmt(p,"n3g_typed(%s,\"%s\")",gp_box(p,expr),type),0,0);
}
/* Conservative non-negativity proof for the bounds-elision guard:
 * literal >= 0, len(...), abs(...), a nonneg variable, parentheses. */
static int gp_expr_nonneg(GPParser* p,int begin,int end){
    if(begin>=end)return 0;
    if(end==begin+1){
        if(p->ts[begin].kind==GP_NUMBER)
            return strtod(p->ts[begin].s,NULL)>=0;
        if(p->ts[begin].kind==GP_IDENT){
            GPVar* v=gp_findvar(p,p->ts[begin].s);
            return v&&v->nonneg;
        }
        return 0;
    }
    if(!strcmp(p->ts[begin].s,"(")&&!strcmp(p->ts[end-1].s,")"))
        return gp_expr_nonneg(p,begin+1,end-1);
    if(p->ts[begin].kind==GP_IDENT&&!strcmp(p->ts[begin+1].s,"(")&&
       (!strcmp(p->ts[begin].s,"len")||!strcmp(p->ts[begin].s,"abs")))
        return 1;
    return 0;
}
/* Returns 1 when the statement itself needs no statement-boundary
 * tick outside agent mode: it allocates nothing and any allocation
 * inside a called function ticks at that function's own boxed
 * statements. In agent mode the tick is always emitted, so the ops
 * budget counts exactly the same boundaries as before. */
/* C code for storing a typed expression into a native slot:
 * int slots are long long (typed int is proved-exact kind 3),
 * num slots double, bool slots int. */
static char* gp_storage_code(GPParser* p,int native,GPExpr typed){
    if(native==3)return gp_fmt(p,"(%s).i",typed.code);
    return typed.code;
}

/* Blocco B (typed-local inference): an unannotated let/var whose
 * initializer is already a scalar expression (GPExpr kind 1/2/3)
 * gets native storage of that kind, exactly as if the matching
 * annotation had been written, so pi_sum/fib speed needs no
 * annotations. The declared type stays "any": static acceptance
 * (gp_known_type, binary-operand and argument checks) is unchanged;
 * only storage, the assignment conversion, the count-loop idiom
 * and the bounds-elision proof use the effective type. Semantics:
 *  - let: storing the scalar is the identity (exact int64 pair,
 *    double, or bool), so nothing observable changes.
 *  - var: a token prescan of the enclosing block classifies every
 *    assignment to the name (shadowing respected). Assignments
 *    provably of the candidate class keep it; an int candidate
 *    widened by a num assignment becomes num (y=7; y=y/2 stays
 *    3.5); any other or unprovable assignment (x="s", x=any_expr,
 *    x.f=, x[i]=) demotes the variable to the old boxed slot, so
 *    dynamic-retyping programs keep working bit-for-bit.
 *  - The one defined divergence from boxed, shared with an
 *    explicit annotation: an inferred-int assignment that leaves
 *    +/-(2^53-1) raises the same "expected int" runtime error an
 *    annotated int raises, instead of rounding into a double.
 *    The initializer is only inferred int when proved exact, so
 *    the declaration itself never introduces that error.
 *  - Captured vars never reach here: the closure desugar already
 *    rewrote them as annotated list cells when the function
 *    contains a lambda. Captured lets snapshot the boxed read.
 *  - Not inferred (declared boundary): boxed initializers
 *    (kind 0: strings, lists, maps, records, fn, nil, indexing,
 *    field access, any-typed reads/calls), parameters, and any
 *    var with an unprovable assignment. A float-spelled literal
 *    anywhere in the initializer makes the candidate num, never
 *    int (var s=0.0 is num even though 0.0 is exact). */
enum { GP_INF_UNKNOWN=0, GP_INF_NUM=1, GP_INF_BOOL=2, GP_INF_INT=3,
       GP_INF_OTHER=4 };
static const char* gp_effective_type(GPVar* v){
    if(!strcmp(v->type,"any")&&v->native)
        return v->native==3?"int":v->native==1?"num":"bool";
    return v->type;
}
static int gp_inf_float_spelled(const char* s){
    if(s[0]=='0'&&(s[1]=='x'||s[1]=='X')){
        for(const char* q=s+2;*q;++q)
            if(*q=='.'||*q=='p'||*q=='P')return 1;
        return 0;
    }
    for(const char* q=s;*q;++q)
        if(*q=='.'||*q=='e'||*q=='E')return 1;
    return 0;
}
static int gp_inf_class_of_type(const char* type){
    if(!strcmp(type,"int"))return GP_INF_INT;
    if(!strcmp(type,"num"))return GP_INF_NUM;
    if(!strcmp(type,"bool"))return GP_INF_BOOL;
    if(!strcmp(type,"any"))return GP_INF_UNKNOWN;
    return GP_INF_OTHER;
}
/* Prescan environment: declarations encountered while scanning a
 * candidate var's scope, in token order, so an assignment RHS can
 * resolve variables declared after the candidate but before the
 * assignment (var acc=0; var i=1; acc=acc+i). Entries pop when
 * their block closes, which also implements shadowing: an
 * assignment belongs to the candidate only when the nearest entry
 * for its name is the candidate entry. A later var's entry class
 * is its own inferred kind, computed by recursing into the same
 * prescan; recursion depth and a global token budget bound the
 * work, and exhausting either demotes to boxed (never rejects). */
#define GP_INF_ENV_MAX 256
typedef struct {const char* name;int cls,depth,is_candidate;} GPInfEnv;
typedef struct {int budget,recursion;} GPInfCtx;
static int gp_inf_lookup(GPInfEnv* env,int nenv,const char* name){
    for(int i=nenv-1;i>=0;--i)
        if(!strcmp(env[i].name,name))return env[i].cls;
    return -1;
}
static int gp_inf_var_class(GPParser* p,const char* name,
                            GPInfEnv* env,int nenv){
    int c=gp_inf_lookup(env,nenv,name);
    if(c>=0)return c;
    GPVar* v=gp_findvar(p,name);
    if(!v)return GP_INF_UNKNOWN;
    return gp_inf_class_of_type(gp_effective_type(v));
}
/* Conservative syntactic class of an assignment RHS, from the
 * token range plus the prescan environment and the types visible
 * at the declaration. Anything not provably int/num/bool is
 * UNKNOWN/OTHER and demotes the candidate to boxed. */
static int gp_inf_expr_class(GPParser* p,int begin,int end,
                             GPInfEnv* env,int nenv,GPInfCtx* ctx,
                             int depth){
    if(depth>64||begin>=end||--ctx->budget<0)return GP_INF_UNKNOWN;
    while(end-begin>=2&&!strcmp(p->ts[begin].s,"(")&&
          !strcmp(p->ts[end-1].s,")")){
        int d=0,outer=1;
        for(int i=begin;i<end;++i){
            if(!strcmp(p->ts[i].s,"(")||!strcmp(p->ts[i].s,"["))d++;
            else if(!strcmp(p->ts[i].s,")")||!strcmp(p->ts[i].s,"]")){
                d--;if(d==0&&i!=end-1)outer=0;
            }
        }
        if(!outer||d!=0)break;
        begin++;end--;
    }
    if(begin>=end)return GP_INF_UNKNOWN;
    int best=-1,best_prec=99,d=0;
    for(int i=begin;i<end;++i){
        const char* s=p->ts[i].s;
        if(!strcmp(s,"(")||!strcmp(s,"[")){d++;continue;}
        if(!strcmp(s,")")||!strcmp(s,"]")){d--;continue;}
        if(d!=0)continue;
        int prec=gp_prec(s);
        if(!prec)continue;
        if((!strcmp(s,"-")||!strcmp(s,"+"))&&
           (i==begin||gp_prec(p->ts[i-1].s)||
            !strcmp(p->ts[i-1].s,"(")||!strcmp(p->ts[i-1].s,"[")||
            !strcmp(p->ts[i-1].s,",")||!strcmp(p->ts[i-1].s,"!")||
            !strcmp(p->ts[i-1].s,"not")))
            continue; /* unary sign, not a binary operator */
        if(prec<=best_prec){best_prec=prec;best=i;}
    }
    if(best>begin&&best+1<end){
        const char* op=p->ts[best].s;
        if(best_prec<=4)return GP_INF_BOOL; /* logic/comparison */
        int lc=gp_inf_expr_class(p,begin,best,env,nenv,ctx,depth+1);
        int rc=gp_inf_expr_class(p,best+1,end,env,nenv,ctx,depth+1);
        if((lc!=GP_INF_INT&&lc!=GP_INF_NUM)||
           (rc!=GP_INF_INT&&rc!=GP_INF_NUM))return GP_INF_UNKNOWN;
        if(!strcmp(op,"/"))return GP_INF_NUM;
        return lc==GP_INF_INT&&rc==GP_INF_INT?GP_INF_INT:GP_INF_NUM;
    }
    if(best>=0)return GP_INF_UNKNOWN;
    if(!strcmp(p->ts[begin].s,"-")){
        int c=gp_inf_expr_class(p,begin+1,end,env,nenv,ctx,depth+1);
        return c==GP_INF_INT||c==GP_INF_NUM?c:GP_INF_UNKNOWN;
    }
    if(!strcmp(p->ts[begin].s,"not")||!strcmp(p->ts[begin].s,"!"))
        return GP_INF_BOOL;
    if(end==begin+1){
        GPToken* t=&p->ts[begin];
        if(t->kind==GP_NUMBER){
            double v=strtod(t->s,NULL);
            if(gp_inf_float_spelled(t->s))return GP_INF_NUM;
            return isfinite(v)&&floor(v)==v&&
                   fabs(v)<=9007199254740991.0?GP_INF_INT:GP_INF_NUM;
        }
        if(t->kind==GP_STRING)return GP_INF_OTHER;
        if(!strcmp(t->s,"true")||!strcmp(t->s,"false"))
            return GP_INF_BOOL;
        if(!strcmp(t->s,"nil"))return GP_INF_OTHER;
        if(t->kind==GP_IDENT){
            int c=gp_inf_var_class(p,t->s,env,nenv);
            if(c!=GP_INF_UNKNOWN)return c;
            if(gp_findfunc(p,t->s)||gp_builtin(t->s))
                return GP_INF_OTHER;
            return GP_INF_UNKNOWN;
        }
        return GP_INF_UNKNOWN;
    }
    if(p->ts[begin].kind==GP_IDENT&&!strcmp(p->ts[begin+1].s,"(")&&
       !strcmp(p->ts[end-1].s,")")){
        int dd=0,whole=1;
        for(int i=begin+1;i<end;++i){
            if(!strcmp(p->ts[i].s,"(")||!strcmp(p->ts[i].s,"["))dd++;
            else if(!strcmp(p->ts[i].s,")")||!strcmp(p->ts[i].s,"]")){
                dd--;if(dd==0&&i!=end-1)whole=0;
            }
        }
        if(whole&&dd==0){
            const char* name=p->ts[begin].s;
            if(gp_inf_lookup(env,nenv,name)>=0||gp_findvar(p,name))
                return GP_INF_UNKNOWN; /* indirect call via local */
            GPFunc* f=gp_findfunc(p,name);
            if(f)return gp_inf_class_of_type(f->ret);
            if(gp_findtype(p,name)||gp_findgraph(p,name,NULL))
                return GP_INF_OTHER;
            if(!strcmp(name,"len")||!strcmp(name,"__fn_id")||
               !strcmp(name,"__parse_int_or"))return GP_INF_INT;
            if(!strcmp(name,"abs")){
                int c=gp_inf_expr_class(p,begin+2,end-1,env,nenv,
                                        ctx,depth+1);
                return c==GP_INF_INT||c==GP_INF_NUM?c
                                                    :GP_INF_UNKNOWN;
            }
            if(!strcmp(name,"__check")){
                if(end-begin>=4&&p->ts[end-2].kind==GP_STRING){
                    const char* lit=p->ts[end-2].s;
                    if(!strcmp(lit,"\"int\""))return GP_INF_INT;
                    if(!strcmp(lit,"\"num\""))return GP_INF_NUM;
                    if(!strcmp(lit,"\"bool\""))return GP_INF_BOOL;
                }
                return GP_INF_UNKNOWN;
            }
            const char* num[]={"sqrt","floor","ceil","sin","cos",
                "tan","asin","acos","atan","atan2","sinh","cosh",
                "tanh","log","log10","exp","pow","gc","memory_used",
                "now_epoch","monotonic","getpid",NULL};
            for(int i=0;num[i];++i)
                if(!strcmp(name,num[i]))return GP_INF_NUM;
            const char* boolean[]={"has","contains","file_exists",
                "try_sqlite_available",NULL};
            for(int i=0;boolean[i];++i)
                if(!strcmp(name,boolean[i]))return GP_INF_BOOL;
            return GP_INF_UNKNOWN;
        }
    }
    return GP_INF_UNKNOWN; /* index/field/other postfix */
}
/* Proved-exact int initializer, syntactically: safe literal, int
 * variable read, len/int-returning call, abs or % of exact ints.
 * a+b of int vars is not exact (may cross the bound), so such a
 * declaration's speculative class is num, matching the storage
 * the frontend will actually choose for it. */
static int gp_inf_exact_int(GPParser* p,int begin,int end,
                            GPInfEnv* env,int nenv,GPInfCtx* ctx,
                            int depth){
    if(depth>64||begin>=end||--ctx->budget<0)return 0;
    while(end-begin>=2&&!strcmp(p->ts[begin].s,"(")&&
          !strcmp(p->ts[end-1].s,")")){
        int d=0,outer=1;
        for(int i=begin;i<end;++i){
            if(!strcmp(p->ts[i].s,"(")||!strcmp(p->ts[i].s,"["))d++;
            else if(!strcmp(p->ts[i].s,")")||!strcmp(p->ts[i].s,"]")){
                d--;if(d==0&&i!=end-1)outer=0;
            }
        }
        if(!outer||d!=0)break;
        begin++;end--;
    }
    if(begin>=end)return 0;
    if(!strcmp(p->ts[begin].s,"-"))
        return gp_inf_exact_int(p,begin+1,end,env,nenv,ctx,depth+1);
    if(end==begin+1){
        GPToken* t=&p->ts[begin];
        if(t->kind==GP_NUMBER){
            double v=strtod(t->s,NULL);
            return !gp_inf_float_spelled(t->s)&&isfinite(v)&&
                   floor(v)==v&&fabs(v)<=9007199254740991.0;
        }
        if(t->kind==GP_IDENT)
            return gp_inf_var_class(p,t->s,env,nenv)==GP_INF_INT;
        return 0;
    }
    /* a % b with both exact stays exact */
    int d=0;
    for(int i=begin;i<end;++i){
        const char* s=p->ts[i].s;
        if(!strcmp(s,"(")||!strcmp(s,"["))d++;
        else if(!strcmp(s,")")||!strcmp(s,"]"))d--;
        else if(d==0&&!strcmp(s,"%")&&i>begin&&i+1<end)
            return gp_inf_exact_int(p,begin,i,env,nenv,ctx,depth+1)&&
                   gp_inf_exact_int(p,i+1,end,env,nenv,ctx,depth+1);
    }
    if(p->ts[begin].kind==GP_IDENT&&!strcmp(p->ts[begin+1].s,"(")&&
       !strcmp(p->ts[end-1].s,")")){
        const char* name=p->ts[begin].s;
        if(gp_inf_lookup(env,nenv,name)>=0||gp_findvar(p,name))
            return 0;
        GPFunc* f=gp_findfunc(p,name);
        if(f)return !strcmp(f->ret,"int");
        if(!strcmp(name,"len")||!strcmp(name,"__fn_id")||
           !strcmp(name,"__parse_int_or"))return 1;
        if(!strcmp(name,"abs"))
            return gp_inf_exact_int(p,begin+2,end-1,env,nenv,ctx,
                                    depth+1);
        if(!strcmp(name,"__check")&&end-begin>=4&&
           p->ts[end-2].kind==GP_STRING)
            return !strcmp(p->ts[end-2].s,"\"int\"");
    }
    return 0;
}
static int gp_inf_init_candidate(GPParser* p,int begin,int end,
                                 GPInfEnv* env,int nenv,GPInfCtx* ctx){
    int c=gp_inf_expr_class(p,begin,end,env,nenv,ctx,0);
    if(c==GP_INF_BOOL||c==GP_INF_NUM)return c;
    if(c!=GP_INF_INT)return 0;
    return gp_inf_exact_int(p,begin,end,env,nenv,ctx,0)
               ?GP_INF_INT:GP_INF_NUM;
}
static int gp_inf_candidate(GPParser* p,GPExpr expr,int begin,int end){
    if(expr.kind==2)return GP_INF_BOOL;
    if(expr.kind==1)return GP_INF_NUM;
    if(expr.kind!=3)return 0;
    for(int i=begin;i<end;++i)
        if(p->ts[i].kind==GP_NUMBER&&
           gp_inf_float_spelled(p->ts[i].s))
            return GP_INF_NUM;
    /* Non-exact int pair (a+b past the bound): num storage is the
     * identity on its double value; int storage would add a check
     * the boxed program does not have. */
    return expr.exact?GP_INF_INT:GP_INF_NUM;
}
/* Prescan the enclosing block for assignments to a var candidate.
 * Returns the final native kind (int possibly widened to num), or
 * 0 to demote to boxed. The scan stops at the enclosing block's
 * close, which is also the end of the variable's scope. */
static int gp_inf_var_kind(GPParser* p,const char* name,int candidate,
                           int scan_begin,GPInfCtx* ctx,
                           GPInfEnv* env_in,int nenv_in,
                           int base_depth){
    GPInfEnv env[GP_INF_ENV_MAX];
    int nenv=nenv_in;
    if(nenv>=GP_INF_ENV_MAX)return 0;
    if(nenv>0)memcpy(env,env_in,(size_t)nenv*sizeof(env[0]));
    env[nenv].name=name;env[nenv].cls=candidate;
    env[nenv].depth=base_depth;env[nenv].is_candidate=1;nenv++;
    int result=candidate;
    int depth=base_depth;
    for(int i=scan_begin;i<p->size;++i){
        if(--ctx->budget<0)return 0;
        GPToken* t=&p->ts[i];
        if(t->kind==GP_END)break;
        if(!strcmp(t->s,"{")){depth++;continue;}
        if(!strcmp(t->s,"}")){
            if(depth==base_depth)break;
            depth--;
            while(nenv>0&&env[nenv-1].depth>depth)nenv--;
            continue;
        }
        if((!strcmp(t->s,"let")||!strcmp(t->s,"var"))&&
           i+1<p->size&&p->ts[i+1].kind==GP_IDENT){
            int mutable=!strcmp(t->s,"var");
            const char* name2=p->ts[i+1].s;
            int j=i+2,cls=GP_INF_UNKNOWN,annotated=0;
            if(j+1<p->size&&!strcmp(p->ts[j].s,":")&&
               p->ts[j+1].kind==GP_IDENT){
                annotated=1;
                cls=gp_inf_class_of_type(p->ts[j+1].s);
                j+=2;
            }
            if(j>=p->size||strcmp(p->ts[j].s,"="))return 0;
            int init_begin=j+1,init_end=-1,d=0;
            for(int k=init_begin;k<p->size;++k){
                const char* s=p->ts[k].s;
                if(!strcmp(s,"(")||!strcmp(s,"[")||!strcmp(s,"{"))d++;
                else if(!strcmp(s,")")||!strcmp(s,"]")||
                        !strcmp(s,"}")){
                    if(d==0)break;
                    d--;
                }
                else if(!strcmp(s,";")&&d==0){init_end=k;break;}
            }
            if(init_end<0)return 0;
            if(!annotated){
                int cand=gp_inf_init_candidate(p,init_begin,init_end,
                                               env,nenv,ctx);
                if(!cand)cls=GP_INF_UNKNOWN;
                else if(!mutable)cls=cand;
                else if(ctx->recursion>=32)cls=GP_INF_UNKNOWN;
                else{
                    /* The later var's own inferred kind, under
                     * the environment visible at its declaration
                     * (candidate entry included for self reads). */
                    if(nenv>=GP_INF_ENV_MAX)return 0;
                    env[nenv].name=name2;env[nenv].cls=cand;
                    env[nenv].depth=depth;
                    env[nenv].is_candidate=0;nenv++;
                    ctx->recursion++;
                    int kind=gp_inf_var_kind(p,name2,cand,init_end+1,
                                             ctx,env,nenv,depth);
                    ctx->recursion--;
                    nenv--;
                    cls=kind?kind:GP_INF_UNKNOWN;
                }
            }
            if(nenv>=GP_INF_ENV_MAX)return 0;
            env[nenv].name=name2;env[nenv].cls=cls;
            env[nenv].depth=depth;env[nenv].is_candidate=0;nenv++;
            i=init_end;continue;
        }
        if(t->kind!=GP_IDENT||strcmp(t->s,name))continue;
        int nearest=-1;
        for(int k=nenv-1;k>=0;--k)
            if(!strcmp(env[k].name,name)){nearest=k;break;}
        if(nearest<0||!env[nearest].is_candidate)continue;
        if(i+1>=p->size)break;
        const char* next=p->ts[i+1].s;
        if(!strcmp(next,"=")){
            int rhs_begin=i+2,rhs_end=-1,d=0;
            for(int j=rhs_begin;j<p->size;++j){
                const char* s=p->ts[j].s;
                if(!strcmp(s,"(")||!strcmp(s,"[")||!strcmp(s,"{"))d++;
                else if(!strcmp(s,")")||!strcmp(s,"]")||
                        !strcmp(s,"}")){
                    if(d==0)break;
                    d--;
                }
                else if(!strcmp(s,";")&&d==0){rhs_end=j;break;}
            }
            if(rhs_end<0)return 0;
            int c=gp_inf_expr_class(p,rhs_begin,rhs_end,env,nenv,
                                    ctx,0);
            if(candidate==GP_INF_BOOL){
                if(c!=GP_INF_BOOL)return 0;
            }else if(c==GP_INF_NUM)result=GP_INF_NUM;
            else if(c!=GP_INF_INT)return 0;
            i=rhs_end;continue;
        }
        if(!strcmp(next,".")&&i+3<p->size&&
           p->ts[i+2].kind==GP_IDENT&&!strcmp(p->ts[i+3].s,"="))
            return 0; /* field assignment: demote */
        if(!strcmp(next,"[")){
            int d=0,j=i+1;
            for(;j<p->size;++j){
                if(!strcmp(p->ts[j].s,"["))d++;
                else if(!strcmp(p->ts[j].s,"]")){d--;if(d==0)break;}
            }
            if(j+1<p->size&&!strcmp(p->ts[j+1].s,"="))return 0;
            i=j;continue;
        }
    }
    return result;
}

/* Blocco A2: statement flags returned by gp_statement.
 * NATIVE: no GC/agent tick needed outside agent mode.
 * LINE: the statement can error or call, so its line must be
 *   stored in the frame before it runs (exact error position).
 * KEEP: after the statement, the frame line is whatever it was
 *   before it (simple statement, no inner stores), so a
 *   following statement on the same line needs no new store.
 * A native statement without LINE provably cannot error: its
 * expression is loads, literals, comparisons and bool ops
 * only (gp_expr_noerror), so eliding its line store cannot
 * misattribute an error -- the next LINE statement stores its
 * own line first. This plus same-line elision in gp_block is
 * the cure for the +37% native-loop tick cost of maturita2:
 * stores remain exactly where an error can occur. */
enum { GP_STMT_NATIVE=1, GP_STMT_LINE=2, GP_STMT_KEEP=4 };
static int gp_expr_noerror(GPParser* p,int begin,int end){
    if(begin>=end)return 0;
    /* Blocco B: operand classes matter. "not y" with y num and
     * "a < c" with a any both emit a kind-2 expression whose
     * runtime truthiness/number check can error; eliding the line
     * store then blames the previous statement. Inference widened
     * that exposure (a bool var assigned "not y" became a native
     * pure statement), so purity now requires every identifier to
     * be a native scalar of one class, bool operators only on
     * bools, ordering comparisons and unary minus only on
     * numerics. Anything else keeps its line store. */
    int all_numeric=1,all_bool=1,has_bool_op=0,has_order=0;
    int has_unary_minus=0;
    for(int i=begin;i<end;++i){
        GPToken* t=&p->ts[i];
        if(t->kind==GP_NUMBER){all_bool=0;continue;}
        if(t->kind==GP_IDENT){
            if(!strcmp(t->s,"and")||!strcmp(t->s,"or")||
               !strcmp(t->s,"not")){has_bool_op=1;continue;}
            if(!strcmp(t->s,"true")||!strcmp(t->s,"false")){
                all_numeric=0;continue;
            }
            if(gp_reserved(t->s)||gp_builtin(t->s))return 0;
            if(i+1<end&&!strcmp(p->ts[i+1].s,"("))return 0;
            GPVar* v=gp_findvar(p,t->s);
            if(!v)return 0;
            const char* et=gp_effective_type(v);
            if(!strcmp(et,"int")||!strcmp(et,"num"))all_bool=0;
            else if(!strcmp(et,"bool"))all_numeric=0;
            else return 0;
            continue;
        }
        if(t->kind!=GP_PUNCT)return 0;
        if(!strcmp(t->s,"(")){
            if(i>begin&&(p->ts[i-1].kind==GP_IDENT||
                         p->ts[i-1].kind==GP_NUMBER||
                         !strcmp(p->ts[i-1].s,")")||
                         !strcmp(p->ts[i-1].s,"]")))return 0;
            continue;
        }
        if(!strcmp(t->s,")")||!strcmp(t->s,"==")||
           !strcmp(t->s,"!="))continue;
        if(!strcmp(t->s,"<")||!strcmp(t->s,">")||
           !strcmp(t->s,"<=")||!strcmp(t->s,">=")){
            has_order=1;continue;
        }
        if(!strcmp(t->s,"!")){has_bool_op=1;continue;}
        if(!strcmp(t->s,"-")){
            /* unary minus only: exact on int, finite on num */
            if(i==begin){has_unary_minus=1;continue;}
            const char* prev=p->ts[i-1].s;
            if(!strcmp(prev,"(")||!strcmp(prev,"==")||
               !strcmp(prev,"!=")||!strcmp(prev,"<")||
               !strcmp(prev,">")||!strcmp(prev,"<=")||
               !strcmp(prev,">=")||!strcmp(prev,"and")||
               !strcmp(prev,"or")||!strcmp(prev,"not")||
               !strcmp(prev,"!")){has_unary_minus=1;continue;}
            return 0;
        }
        return 0;
    }
    if(has_bool_op&&!all_bool)return 0;
    if((has_order||has_unary_minus)&&!all_numeric)return 0;
    return all_numeric||all_bool;
}

/* SUPERARE2 idiom-loop: the counting accumulation loop
 *   while (i <= n) { acc = acc + i; i = i + step; }
 * (also i < n, n >= i, n > i, acc = i + acc, acc = acc - i, any
 * positive literal step; acc/i/n distinct int locals, acc and i
 * mutable). The runtime guard n3g_count_loop_ok proves once, before
 * the loop, that no intermediate acc value and no i increment can
 * leave +/-(2^53-1); then the body is a plain unchecked int64
 * for-loop the C compiler can unroll/vectorize like the equivalent
 * C loop. When the guard cannot prove it, the checked loop runs
 * instead and reproduces the exact bound error at the exact
 * assignment. Disabled in agent mode, where statement ticks count
 * the ops budget. Returns GP_STMT flags when matched and emitted,
 * 0 when the idiom does not match.
 * Blocco A2: the term may carry a small factor -- acc+i+i,
 * acc-i-i, acc+i*K, acc+K*i, acc-i*K (K literal 1..16), and the
 * compound-assignment desugarings acc=acc+(i), acc=acc+(i+i),
 * acc=acc-(i) -- proved by n3g_count_loop_ok_k. This is the
 * shape the maturita2 native-loop bench used (acc+i+i), which
 * previously paid two line stores per iteration (+37%). */
static int gp_try_count_loop(GPParser* p){
    if(p->agent_declared)return 0;
    int b=p->pos;
    if(b+20>p->size)return 0;
    GPToken* t=&p->ts[b];
    if(strcmp(t[0].s,"while")||strcmp(t[1].s,"(")||
       t[2].kind!=GP_IDENT||t[4].kind!=GP_IDENT||
       strcmp(t[5].s,")")||strcmp(t[6].s,"{")||
       t[7].kind!=GP_IDENT||strcmp(t[8].s,"="))return 0;
    const char* iname;const char* nname;int lt;
    if(!strcmp(t[3].s,"<=")||!strcmp(t[3].s,"<")){
        iname=t[2].s;nname=t[4].s;lt=!strcmp(t[3].s,"<");
    }else if(!strcmp(t[3].s,">=")||!strcmp(t[3].s,">")){
        iname=t[4].s;nname=t[2].s;lt=!strcmp(t[3].s,">");
    }else return 0;
    const char* accname=t[7].s;
    if(!strcmp(accname,iname)||!strcmp(accname,nname)||
       !strcmp(iname,nname))return 0;
    /* acc update RHS: t[9..semi1), then i=i+step; } */
    int semi1=-1;
    for(int j=9;j<24&&b+j<p->size;++j)
        if(!strcmp(t[j].s,";")){semi1=j;break;}
    if(semi1<12)return 0;
    int rhs=semi1-9; /* RHS token count */
    int subtract=0,shape=0;
    long long factor=1;
    /* shape: 1 acc+-i, 2 acc+-i+-i, 3 acc+-i*K / acc+-K*i */
    if(rhs==3&&t[9].kind==GP_IDENT&&t[11].kind==GP_IDENT&&
       (!strcmp(t[10].s,"+")||!strcmp(t[10].s,"-"))){
        if(!strcmp(t[9].s,accname)&&!strcmp(t[11].s,iname)){
            subtract=!strcmp(t[10].s,"-");shape=1;
        }else if(!strcmp(t[9].s,iname)&&!strcmp(t[11].s,accname)&&
                 !strcmp(t[10].s,"+"))shape=1;
    }else if(rhs==5&&!strcmp(t[9].s,accname)&&
             (!strcmp(t[10].s,"+")||!strcmp(t[10].s,"-"))&&
             !strcmp(t[11].s,iname)&&!strcmp(t[12].s,t[10].s)&&
             !strcmp(t[13].s,iname)){
        subtract=!strcmp(t[10].s,"-");factor=2;shape=2;
    }else if(rhs==5&&!strcmp(t[9].s,accname)&&
             (!strcmp(t[10].s,"+")||!strcmp(t[10].s,"-"))&&
             !strcmp(t[12].s,"*")&&
             ((!strcmp(t[11].s,iname)&&t[13].kind==GP_NUMBER)||
              (t[11].kind==GP_NUMBER&&!strcmp(t[13].s,iname)))){
        double kv=strtod(t[11].kind==GP_NUMBER?t[11].s:t[13].s,NULL);
        if(floor(kv)!=kv||kv<1||kv>16)return 0;
        subtract=!strcmp(t[10].s,"-");factor=(long long)kv;shape=3;
    }else if((rhs==5||rhs==7)&&!strcmp(t[9].s,accname)&&
             (!strcmp(t[10].s,"+")||!strcmp(t[10].s,"-"))&&
             !strcmp(t[11].s,"(")&&!strcmp(t[12].s,iname)&&
             !strcmp(t[semi1-1].s,")")&&
             (rhs==5||(!strcmp(t[13].s,"+")&&
                       !strcmp(t[14].s,iname)))){
        subtract=!strcmp(t[10].s,"-");
        factor=rhs==7?2:1;shape=rhs==7?2:1;
    }
    if(!shape)return 0;
    int inc=semi1+1;
    if(b+inc+7>p->size)return 0;
    if(strcmp(t[inc].s,iname)||strcmp(t[inc+1].s,"=")||
       strcmp(t[inc+2].s,iname)||strcmp(t[inc+3].s,"+")||
       t[inc+4].kind!=GP_NUMBER||strcmp(t[inc+5].s,";")||
       strcmp(t[inc+6].s,"}"))return 0;
    double step_value=strtod(t[inc+4].s,NULL);
    if(floor(step_value)!=step_value||step_value<1||
       step_value>9007199254740991.0)return 0;
    long long step=(long long)step_value;
    GPVar* acc=gp_findvar(p,accname);
    GPVar* iv=gp_findvar(p,iname);
    GPVar* nv=gp_findvar(p,nname);
    if(!acc||!iv||!nv)return 0;
    if(strcmp(gp_effective_type(acc),"int")||
       strcmp(gp_effective_type(iv),"int")||
       strcmp(gp_effective_type(nv),"int"))return 0;
    if(!acc->mutable||!iv->mutable)return 0;
    char acc_c[48],i_c[48],n_c[48];
    gp_copy_checked(p,acc_c,sizeof(acc_c),acc->cname);
    gp_copy_checked(p,i_c,sizeof(i_c),iv->cname);
    gp_copy_checked(p,n_c,sizeof(n_c),nv->cname);
    const char* cond=lt?"<":"<=";
    const char* op=subtract?"-":"+";
    const char* fn=subtract?"n3g_isub":"n3g_iadd";
    const char* fnc=subtract?"n3g_isub_checked":"n3g_iadd_checked";
    if(factor==1)
        gp_emit(p,"if(n3g_count_loop_ok(%s,%s,%s,%lldLL,%d)){",
                acc_c,i_c,n_c,step,lt);
    else
        gp_emit(p,"if(n3g_count_loop_ok_k(%s,%s,%s,%lldLL,%d,%lldLL)){",
                acc_c,i_c,n_c,step,lt,factor);
    if(factor==1)
        gp_emit(p,"for(;%s%s%s;%s+=%lldLL)%s%s=%s;",
                i_c,cond,n_c,i_c,step,acc_c,op,i_c);
    else
        gp_emit(p,"for(;%s%s%s;%s+=%lldLL)%s%s=%lldLL*%s;",
                i_c,cond,n_c,i_c,step,acc_c,op,factor,i_c);
    gp_emit(p,"}else{while(%s%s%s){",i_c,cond,n_c);
    if(shape==1)
        gp_emit(p,"%s=n3g_i64_value(%s(n3g_i64_exact(%s),"
                  "n3g_i64_exact(%s)));",
                acc_c,fn,acc_c,i_c);
    else if(shape==2)
        gp_emit(p,"%s=%s(%s(n3g_i64_exact(%s),n3g_i64_exact(%s)),"
                  "n3g_i64_exact(%s));",
                acc_c,fnc,fn,acc_c,i_c,i_c);
    else
        gp_emit(p,"%s=%s(n3g_i64_exact(%s),"
                  "n3g_imul(n3g_i64_exact(%lldLL),"
                  "n3g_i64_exact(%s)));",
                acc_c,fnc,acc_c,factor,i_c);
    gp_emit(p,"%s=n3g_i64_value(n3g_iadd(n3g_i64_exact(%s),"
              "n3g_i64_exact(%lldLL)));}}\n",
            i_c,i_c,step);
    p->pos=b+inc+7;
    return GP_STMT_NATIVE|GP_STMT_LINE;
}
static int gp_statement(GPParser* p,int level){
    gp_emit_source_line(p);
    gp_expr_start(p);
    if(level>GP_MAXDEPTH)gp_fail(p,"statement nesting limit");
    if(gp_is(p,"{")){gp_block(p,level+1);return GP_STMT_NATIVE;}
    if(gp_take(p,"let")||gp_take(p,"var")){
        int mutable=!strcmp(p->ts[p->pos-1].s,"var");char name[64];gp_copy_checked(p,name,sizeof(name),gp_name(p,2));
        char type[64]="any";int has_type=0;
        if(gp_take(p,":")){has_type=1;gp_type(p,type);}
        gp_expect(p,"=");
        int expr_begin=p->pos;GPExpr expr=gp_expr(p,1,0);int expr_end=p->pos;
        gp_static_check(p,type,expr_begin,expr_end);gp_expect(p,";");
        int native=gp_native_kind(type);
        char eff_type[64];gp_copy_checked(p,eff_type,sizeof(eff_type),type);
        if(!has_type){
            /* Blocco B: infer native storage from a scalar
             * initializer; the declared type stays "any" (see
             * gp_inf_candidate). An explicit ": any" opts out. */
            int cand=gp_inf_candidate(p,expr,expr_begin,expr_end);
            if(cand&&mutable){
                /* Global prescan budget: pathological programs
                 * demote to boxed instead of slowing compilation. */
                GPInfCtx ctx;ctx.recursion=0;
                ctx.budget=20000000-p->inf_spent;
                if(ctx.budget>2000000)ctx.budget=2000000;
                int before=ctx.budget;
                cand=ctx.budget>0
                    ?gp_inf_var_kind(p,name,cand,p->pos,&ctx,NULL,0,0)
                    :0;
                p->inf_spent+=before-ctx.budget;
            }
            if(cand){
                native=cand;
                gp_copy_checked(p,eff_type,sizeof(eff_type),
                    cand==GP_INF_INT?"int":
                    cand==GP_INF_NUM?"num":"bool");
            }
        }
        int slot=p->slot_used++;
        if(slot<GP_MAXVAR)p->slot_native[slot]=(unsigned char)native;
        char cname[48];
        GPExpr typed=gp_typed_expr(p,eff_type,expr,gp_known_type(p,expr_begin,expr_end));
        if(native){
            snprintf(cname,sizeof(cname),"n3g_v_%d",slot);
            gp_emit(p,"%s %s=%s;\n",gp_native_ctype_of(native),cname,
                    gp_storage_code(p,native,typed));
        }else{
            snprintf(cname,sizeof(cname),"n3g_slots[%d]",slot);
            gp_emit(p,"%s=%s;\n",cname,gp_box(p,typed));
        }
        gp_addvar_nonneg(p,name,cname,type,mutable,native,
            native!=0&&native!=2&&gp_expr_nonneg(p,expr_begin,expr_end));
        {int nat=native&&expr.kind!=0;
         int pure=nat&&gp_expr_noerror(p,expr_begin,expr_end);
         return (nat?GP_STMT_NATIVE:0)|(pure?0:GP_STMT_LINE)|
                GP_STMT_KEEP;}
    }
    if(gp_take(p,"if")){
        gp_expect(p,"(");int cb=p->pos;GPExpr cond=gp_expr(p,1,0);
        gp_static_check(p,"bool",cb,p->pos);
        int cond_pure=cond.kind==2&&gp_expr_noerror(p,cb,p->pos);
        gp_expect(p,")");
        if(cond.kind==2)gp_emit(p,"if(%s)",gp_cond_code(p,cond.code));
        else gp_emit(p,"if(n3g_truth(%s))",gp_box(p,cond));
        gp_block(p,level+1);
        if(gp_take(p,"else")){gp_emit(p,"else ");
            if(gp_is(p,"if")){
                int else_line=p->ts[p->pos].line;
                if(p->funcs[p->current_function].native_sig)
                    gp_emit(p,"{n3g_tick_at_depth(n3g_depth,%d);",
                            else_line);
                else
                    gp_emit(p,"{n3g_tick_at(%d);",else_line);
                gp_statement(p,level+1);gp_emit(p,"}");
            }else gp_block(p,level+1);}
        return (cond.kind==2?GP_STMT_NATIVE:0)|
               (cond_pure?0:GP_STMT_LINE);
    }
    if(gp_is(p,"while")){
        int cl_flags=gp_try_count_loop(p);
        if(cl_flags)return cl_flags;
    }
    if(gp_take(p,"while")){
        /* Bounds-elision proof scan (before parsing): cond is exactly
         * i < len(a) (or len(a) > i), i proved nonneg int, a list,
         * and the body cannot shrink a, alias it, capture i/a in a
         * closure, nest a loop, or read a[i] after incrementing i.
         * Then a[i]/get(a,i) in the body needs no bounds check:
         * the guard re-evaluates len(a) every iteration. */
        char proof_list[64]="",proof_index[64]="";
        {
            int cb=p->pos+1,depth=0,ce=cb;
            for(int i=cb;i<p->size;++i){
                if(!strcmp(p->ts[i].s,"("))depth++;
                else if(!strcmp(p->ts[i].s,")")){if(depth==0){ce=i;break;}depth--;}
            }
            const char* li=NULL;const char* ii=NULL;
            if(ce-cb==6&&p->ts[cb].kind==GP_IDENT&&
               !strcmp(p->ts[cb+1].s,"<")&&!strcmp(p->ts[cb+2].s,"len")&&
               !strcmp(p->ts[cb+3].s,"(")&&p->ts[cb+4].kind==GP_IDENT&&
               !strcmp(p->ts[cb+5].s,")")){ii=p->ts[cb].s;li=p->ts[cb+4].s;}
            else if(ce-cb==6&&!strcmp(p->ts[cb].s,"len")&&
               !strcmp(p->ts[cb+1].s,"(")&&p->ts[cb+2].kind==GP_IDENT&&
               !strcmp(p->ts[cb+3].s,")")&&!strcmp(p->ts[cb+4].s,">")&&
               p->ts[cb+5].kind==GP_IDENT){li=p->ts[cb+2].s;ii=p->ts[cb+5].s;}
            if(li&&ii&&strcmp(li,ii)){
                GPVar* lv=gp_findvar(p,li);GPVar* iv=gp_findvar(p,ii);
                int body=ce+1,body_end=body;
                if(body<p->size&&!strcmp(p->ts[body].s,"{")){
                    int d=0;
                    for(int i=body;i<p->size;++i){
                        if(!strcmp(p->ts[i].s,"{"))d++;
                        else if(!strcmp(p->ts[i].s,"}")){d--;if(d==0){body_end=i;break;}}
                    }
                }
                if(lv&&iv&&!strcmp(lv->type,"list")&&
                   !strcmp(gp_effective_type(iv),"int")&&
                   iv->nonneg&&body_end>body){
                    int ok=1,first_increment=-1;
                    for(int i=body;i<body_end&&ok;++i){
                        const char* tok=p->ts[i].s;
                        if(!strcmp(tok,"while")||!strcmp(tok,"fn")||
                           !strncmp(tok,"__fn_",5))ok=0;
                        else if(p->ts[i].kind==GP_IDENT&&!strcmp(tok,ii)&&
                                i+1<body_end&&!strcmp(p->ts[i+1].s,"=")){
                            if(i+4<body_end&&!strcmp(p->ts[i+2].s,ii)&&
                               !strcmp(p->ts[i+3].s,"+")&&
                               p->ts[i+4].kind==GP_NUMBER&&
                               strtod(p->ts[i+4].s,NULL)>0&&
                               (i+5>=body_end||!strcmp(p->ts[i+5].s,";"))){
                                if(first_increment<0)first_increment=i;
                                i+=4;
                            }else ok=0;
                        }
                        else if(p->ts[i].kind==GP_IDENT&&!strcmp(tok,li)){
                            int allowed=
                                (i+3<body_end&&!strcmp(p->ts[i+1].s,"[")&&
                                 !strcmp(p->ts[i+2].s,ii)&&
                                 !strcmp(p->ts[i+3].s,"]"))||
                                (i>=2&&!strcmp(p->ts[i-1].s,"(")&&
                                 (!strcmp(p->ts[i-2].s,"len")||
                                  !strcmp(p->ts[i-2].s,"get")||
                                  !strcmp(p->ts[i-2].s,"set")));
                            if(!allowed)ok=0;
                            else if(first_increment>=0&&
                                    i+1<body_end&&
                                    !strcmp(p->ts[i+1].s,"["))
                                ok=0; /* read after increment */
                            else if(first_increment>=0&&i>=2&&
                                    !strcmp(p->ts[i-2].s,"get"))
                                ok=0;
                        }
                    }
                    if(ok){
                        gp_copy_checked(p,proof_list,sizeof(proof_list),li);
                        gp_copy_checked(p,proof_index,sizeof(proof_index),ii);
                    }
                }
            }
        }
        int while_line=p->ts[p->pos-1].line;
        gp_expect(p,"(");int cb=p->pos;GPExpr cond=gp_expr(p,1,0);
        gp_static_check(p,"bool",cb,p->pos);
        /* Maturita2 A: a native condition that cannot error (plain
           comparison of locals/literals) needs no per-iteration line
           store: the while statement tick covers entry and body
           statements tick themselves. A condition that can error or
           call (call/index/field/div/mod) re-stores the while line
           every iteration, so its error is not blamed on the last
           body statement. Agent/boxed conditions keep the old tick
           (ops budget / GC safepoint), now with the line. */
        int cond_risky=!(cond.kind==2&&
                         gp_expr_noerror(p,cb,p->pos));
        gp_expect(p,")");
        int native_sig=p->funcs[p->current_function].native_sig;
        if(p->agent_declared||cond.kind!=2){
            if(native_sig)
                gp_emit(p,"while((n3g_stmt_tick_at_depth(n3g_depth,%d),%s))",
                        while_line,
                        cond.kind==2?gp_cond_code(p,cond.code)
                                     :gp_fmt(p,"n3g_truth(%s)",
                                             gp_box(p,cond)));
            else
                gp_emit(p,"while((n3g_stmt_tick_at(%d),%s))",while_line,
                        cond.kind==2?gp_cond_code(p,cond.code)
                                     :gp_fmt(p,"n3g_truth(%s)",
                                             gp_box(p,cond)));
        }else if(cond_risky){
            if(native_sig)
                gp_emit(p,"while((n3g_tick_at_depth(n3g_depth,%d),%s))",
                        while_line,gp_cond_code(p,cond.code));
            else
                gp_emit(p,"while((n3g_tick_at(%d),%s))",while_line,
                        gp_cond_code(p,cond.code));
        }else
            gp_emit(p,"while(%s)",gp_cond_code(p,cond.code));
        if(p->loops>=GP_MAXDEPTH)gp_fail(p,"loop nesting limit exceeded");
        p->loop_slot_floor[p->loops]=p->slot_used;p->loops++;
        int pushed=0;
        if(proof_list[0]&&p->n_proven<GP_MAXDEPTH){
            gp_copy_checked(p,p->proven_list[p->n_proven],64,proof_list);
            gp_copy_checked(p,p->proven_index[p->n_proven],64,proof_index);
            p->n_proven++;pushed=1;
        }
        gp_block(p,level+1);
        if(pushed)p->n_proven--;
        p->loops--;
        return (cond.kind==2?GP_STMT_NATIVE:0)|
               (cond_risky?GP_STMT_LINE:0);
    }
    if(gp_take(p,"return")){
        int expr_begin=p->pos;
        int bare_return=gp_is(p,";");
        GPExpr out=bare_return?gp_ex(gp_fmt(p,"n3g_nil()"),0,0):gp_expr(p,1,0);
        if(bare_return)p->fn_uses_boxed=1;
        gp_static_check(p,p->funcs[p->current_function].ret,expr_begin,p->pos);
        const char* ret_type=p->funcs[p->current_function].ret;
        const char* known=gp_known_type(p,expr_begin,p->pos);
        gp_expect(p,";");
        GPExpr typed=gp_typed_expr(p,ret_type,out,known);
        if(p->funcs[p->current_function].native_sig||
           p->funcs[p->current_function].env_native){
            int rk=gp_native_kind(ret_type);
            gp_emit(p,"return %s(%s);\n",
                rk==3?"n3g_leave_i64":
                rk==1?"n3g_leave_double":"n3g_leave_bool",
                gp_storage_code(p,rk,typed));
        }else{
            gp_emit(p,"return n3g_return_fast(%s);\n",gp_box(p,typed));
        }
        {int pure=!bare_return&&out.kind!=0&&
                  gp_native_kind(ret_type)==out.kind&&
                  gp_expr_noerror(p,expr_begin,p->pos-1);
         return (out.kind!=0?GP_STMT_NATIVE:0)|
                (pure?0:GP_STMT_LINE)|GP_STMT_KEEP;}
    }
    if(gp_take(p,"break")||gp_take(p,"continue")){
        int is_continue=!strcmp(p->ts[p->pos-1].s,"continue");
        if(!p->loops)gp_fail(p,is_continue?"continue outside loop":"break outside loop");
        gp_expect(p,";");
        for(int i=p->loop_slot_floor[p->loops-1];i<p->slot_used;++i)if(!p->slot_native[i])gp_emit(p,"n3g_slots[%d]=n3g_nil();\n",i);
        gp_emit(p,is_continue?"continue;\n":"break;\n");
        return GP_STMT_NATIVE|GP_STMT_KEEP;
    }
    if(p->ts[p->pos].kind==GP_IDENT && !strcmp(p->ts[p->pos+1].s,".") &&
       p->ts[p->pos+2].kind==GP_IDENT && !strcmp(p->ts[p->pos+3].s,"=")){
        const char* name=p->ts[p->pos].s;const char* field=p->ts[p->pos+2].s;
        GPVar* var=gp_findvar(p,name);
        if(!var)gp_fail_unknown_variable_as(p,name,
            "field assignment to unknown variable");
        GPType* record=gp_findtype(p,var->type);
        if(record){int found=0;for(int i=0;i<record->fields;++i)if(!strcmp(record->names[i],field))found=1;
            if(!found){p->pos+=2;
                gp_fail_record_field(p,record->name,record->names,
                                     record->fields,field);}}
        else if(!strcmp(var->type,"map")){
            char msg[384];p->pos+=2;
            snprintf(msg,sizeof(msg),
                "field assignment '.%.63s' on map '%.63s': use "
                "%.63s[\"%.63s\"] = ... repair:{\"action\":\"hint\","
                "\"text\":\"maps assign with m[\\\"key\\\"] = value\"}",
                field,name,name,field);
            gp_fail(p,msg);
        }
        char cname[48];gp_copy_checked(p,cname,sizeof(cname),var->cname);p->pos+=4;
        int rhs_begin=p->pos;GPExpr rhs=gp_expr(p,1,0);
        if(record){for(int i=0;i<record->fields;++i)
            if(!strcmp(record->names[i],field))gp_static_check(p,record->types[i],rhs_begin,p->pos);}
        gp_expect(p,";");
        gp_emit(p,"n3g_record_set(%s,\"%s\",%s);\n",cname,field,gp_box(p,rhs));
        return GP_STMT_LINE|GP_STMT_KEEP;
    }
    if(p->ts[p->pos].kind==GP_IDENT && !strcmp(p->ts[p->pos+1].s,"=")){
        char name[64];int name_pos=p->pos;
        gp_copy_checked(p,name,sizeof(name),p->ts[p->pos].s);p->pos+=2;GPVar* v=gp_findvar(p,name);
        if(!v){p->pos=name_pos;gp_fail_unknown_variable_as(p,name,
            "assignment to unknown variable");}
        if(!v->mutable){char msg[256];snprintf(msg,sizeof(msg),
            "assignment to immutable let '%.63s' repair:{\"action\":\"make_mutable\",\"name\":\"%s\"}",name,name);
            p->pos=name_pos;gp_fail(p,msg);}
        char c[48],type[64],eff_type[64];int native=v->native;
        gp_copy_checked(p,c,sizeof(c),v->cname);gp_copy_checked(p,type,sizeof(type),v->type);
        /* Blocco B: inferred locals keep declared type "any" for
         * the static check (acceptance unchanged) but convert the
         * RHS with the effective type for native storage. The
         * prescan already proved this RHS compatible. */
        gp_copy_checked(p,eff_type,sizeof(eff_type),gp_effective_type(v));
        int rhs_begin=p->pos;GPExpr rhs=gp_expr(p,1,0);int rhs_end=p->pos;
        gp_static_check(p,type,rhs_begin,rhs_end);gp_expect(p,";");
        GPExpr typed=gp_typed_expr(p,eff_type,rhs,gp_known_type(p,rhs_begin,rhs_end));
        if(native)gp_emit(p,"%s=%s;\n",c,gp_storage_code(p,native,typed));
        else gp_emit(p,"%s=%s;\n",c,gp_box(p,typed));
        /* nonneg maintenance: nonneg RHS sets it, i=i+positive keeps
         * it, anything else clears it (conservative, source order). */
        if(gp_expr_nonneg(p,rhs_begin,rhs_end))v->nonneg=1;
        else if(!(rhs_end-rhs_begin==3&&
                  !strcmp(p->ts[rhs_begin].s,name)&&
                  !strcmp(p->ts[rhs_begin+1].s,"+")&&
                  p->ts[rhs_begin+2].kind==GP_NUMBER&&
                  strtod(p->ts[rhs_begin+2].s,NULL)>0))
            v->nonneg=0;
        {int nat=native&&rhs.kind!=0;
         int pure=nat&&gp_expr_noerror(p,rhs_begin,rhs_end);
         return (nat?GP_STMT_NATIVE:0)|(pure?0:GP_STMT_LINE)|
                GP_STMT_KEEP;}
    }
    {int expr_begin=p->pos;
    GPExpr expr=gp_expr(p,1,0);int expr_end=p->pos;
    gp_expect(p,";");
    gp_emit(p,"(void)(%s);\n",expr.kind?expr.code:gp_box(p,expr));
    {int pure=expr.kind!=0&&gp_expr_noerror(p,expr_begin,expr_end);
     return (expr.kind!=0?GP_STMT_NATIVE:0)|
            (pure?0:GP_STMT_LINE)|GP_STMT_KEEP;}}
}
static int gp_block(GPParser* p,int level){
    gp_expect(p,"{");gp_emit(p,"{\n");int save=p->nv,start_slot=p->slot_used;p->depth++;int last_terminal=0;
    /* Enter already stored the body-brace line in the frame: a first
     * statement on that line needs no tick store (perf, same trace). */
    int known_line=level==0?p->fn_enter_line:-1;
    while(!gp_is(p,"}")){
        if(p->ts[p->pos].kind==GP_END)gp_fail(p,"unterminated block");
        const int terminal=gp_is(p,"return")?2:((gp_is(p,"break")||gp_is(p,"continue"))?1:0);
        /* Buffer the statement so the boundary tick can be chosen
         * after seeing its flags. Maturita2 A tick_at stored the
         * line at every statement; blocco A2 stores it only where
         * an error can occur: a native statement that provably
         * cannot error (no GP_STMT_LINE) emits nothing, and a
         * statement on the same line as the previous one reuses
         * the store already in the frame (GP_STMT_KEEP tracks
         * that the previous statement left the frame line
         * untouched; a callee writes only its own frame). The
         * GC/agent tick itself is emitted exactly where it was
         * before (agent mode, or non-native statements), so ops
         * counting and safepoints are unchanged. */
        int stmt_line=p->ts[p->pos].line;
        p->last_stmt_line=stmt_line;
        int temps_mark=p->ntemps; /* AUDIT2-SEC arena, level 0 only */
        GPBuffer saved=p->out;p->out.data=NULL;p->out.len=0;p->out.cap=0;
        int flags=gp_statement(p,level+1);
        char* code=p->out.data;p->out=saved;
        int native_stmt=flags&GP_STMT_NATIVE;
        int need_line=(flags&GP_STMT_LINE)&&stmt_line!=known_line;
        if(p->funcs[p->current_function].native_sig){
            if(p->agent_declared||!native_stmt)
                gp_emit(p,need_line?
                        "n3g_stmt_tick_at_depth(n3g_depth,%d);\n":
                        "n3g_stmt_tick_depth(n3g_depth);\n",
                        stmt_line);
            else if(need_line)
                gp_emit(p,"n3g_tick_at_depth(n3g_depth,%d);\n",
                        stmt_line);
        }else if(p->agent_declared||!native_stmt)
            gp_emit(p,need_line?"n3g_stmt_tick_at(%d);\n":
                                "n3g_stmt_tick();\n",stmt_line);
        else if(need_line)
            gp_emit(p,"n3g_tick_at(%d);\n",stmt_line);
        if(code){gp_emit(p,"%s",code);free(code);}
        if(level==0)gp_temps_release_to(p,temps_mark);
        if(flags&GP_STMT_KEEP){
            if(flags&GP_STMT_LINE)known_line=stmt_line;
        }else known_line=-1;
        last_terminal=terminal;
    }
    gp_expect(p,"}");
    if(!last_terminal)for(int i=start_slot;i<p->slot_used;++i)if(!p->slot_native[i])gp_emit(p,"n3g_slots[%d]=n3g_nil();\n",i);
    p->nv=save;p->depth--;gp_emit(p,"}\n");return last_terminal==2;
}
static const char* gp_native_ctype(const char* type){
    if(!strcmp(type,"num"))return "double";
    if(!strcmp(type,"int"))return "long long";
    if(!strcmp(type,"bool"))return "int";
    if(!strcmp(type,"str"))return "const char*";
    if(!strcmp(type,"handle"))return "void*";
    if(!strcmp(type,"bytes"))return "const unsigned char*";
    if(!strcmp(type,"i32"))return "int";
    if(!strcmp(type,"f32"))return "float";
    return "void"; /* nil */
}
/* M14: emit the checked FFI wrapper for one native declaration.
 * Arguments are type-checked at the boundary (compile time already
 * checked arity and known types); the symbol is resolved once, by
 * the declared library/symbol names only; returns are validated
 * (finite num, int within the safe range, non-null bounded str).
 *
 * Leva5: when the symbol is a known libc/libm function (capability
 * pass table), the call goes through the TRUE C signature, not the
 * declared NOD3 mapping, with explicit conversions at the boundary.
 * That fixes width mismatches the declared mapping cannot express:
 * strcmp returns C int, and reading it as long long gave 4294967295
 * for -1 (upper register bits are unspecified); sinf takes/returns
 * float, not double. Category mismatches (strlen -> str) and wrong
 * declared arity are compile errors in the capability pass, so they
 * never reach this emitter. Unknown symbols keep the declared
 * mapping exactly (trusted FFI, docs/native.md).
 *
 * FFI front: handle is void* carried as an integer (0=NULL),
 * bytes is a byte list copied to a temporary const unsigned char*
 * buffer, out handle is void** into a NULL-initialized local whose
 * stored pointer returns to NOD3 (lone out + nil return = the
 * handle itself; otherwise a list, declared return first). */
static const char* gp_native_known_ctype(char cls){
    switch(cls){
    case 'd':return "double";
    case 'f':return "float";
    case 'i':return "int";
    case 'u':return "unsigned int";
    case 'l':return "long long";
    case 'p':return "void*";
    default:return "void"; /* v */
    }
}
static void gp_emit_native_wrapper(GPParser* p,int f){
    GPFunc* fn=&p->funcs[f];
    /* Declared C signature (orig_*) vs caller-visible fn signature:
     * out handle parameters are not passed by the caller. */
    GPNativeDecl* decl=NULL;
    for(int i=0;i<p->n_native_decls;++i)
        if(!strcmp(p->native_decls[i].name,fn->name)){
            decl=&p->native_decls[i];break;}
    const char* orig_ret=decl?decl->orig_ret:fn->ret;
    int orig_nargs=decl?decl->orig_nargs:fn->nargs;
    int out_mask=decl?decl->out_mask:0;
    int outs=0;
    for(int j=0;j<orig_nargs;++j)if(out_mask&(1<<j))outs++;
    /* known encoding: ret ':' param-classes ['.' if variadic] */
    const char* known=fn->native_known[0]?fn->native_known:NULL;
    int variadic=known&&known[strlen(known)-1]=='.';
    {char escaped[GP_MAXPATH*2+1];
     gp_escape_filename(p,decl?decl->file_id:-1,escaped,sizeof(escaped));
     gp_emit_frame_desc(p,fn->name,"",escaped,decl?decl->line:0,0,0);}
    gp_emit(p,"static N3GValue n3g_fn_%s(",fn->name);
    if(!fn->nargs)gp_emit(p,"void");
    for(int j=0;j<fn->nargs;++j)
        gp_emit(p,"%sN3GValue n3g_p_%d_%d",j?",":"",f,j);
    gp_emit(p,"){\nn3g_enter_native_desc(&n3g_desc_%s);\n",fn->name);
    if(known){
        gp_emit(p,"typedef %s (*n3g_native_t)(",
                gp_native_known_ctype(known[0]));
        if(!orig_nargs&&!variadic)gp_emit(p,"void");
        for(int j=0;j<orig_nargs;++j)
            gp_emit(p,"%s%s",j?",":"",
                    gp_native_known_ctype(known[2+j]));
        if(variadic)gp_emit(p,"%s...",orig_nargs?",":"");
        gp_emit(p,");\n");
    }else{
        gp_emit(p,"typedef %s (*n3g_native_t)(",gp_native_ctype(orig_ret));
        if(!orig_nargs)gp_emit(p,"void");
        for(int j=0;j<orig_nargs;++j)
            gp_emit(p,"%s%s",j?",":"",
                    (out_mask&(1<<j))?"void**":
                    gp_native_ctype(decl?decl->orig_types[j]
                                         :fn->types[j]));
        gp_emit(p,");\n");
    }
    gp_emit(p,"static n3g_native_t n3g_native_fn=NULL;\n"
              "if(!n3g_native_fn){void* sym=n3g_native_resolve(\"%s\",\"%s\");"
              "memcpy(&n3g_native_fn,&sym,sizeof(sym));}\n",
            fn->native_lib,fn->native_symbol);
    /* Boundary materialization: bytes buffers (freed after the
     * return value is copied/validated) and out locals (NULL-init,
     * so a failing callee yields handle 0, never garbage). */
    {int caller=0;
     for(int j=0;j<orig_nargs;++j){
        const char* type=decl?decl->orig_types[j]:fn->types[j];
        if(out_mask&(1<<j)){
            gp_emit(p,"void* n3g_out_%d=NULL;\n",j);
            continue;
        }
        if(!strcmp(type,"bytes"))
            gp_emit(p,"unsigned char* n3g_bytes_%d="
                      "n3g_native_bytes_arg(n3g_p_%d_%d,\"%s\");\n",
                    j,f,caller,fn->name);
        caller++;
     }}
    int discard=!strcmp(orig_ret,"nil");
    /* Blocco B: unverified declarations (no known signature, no
     * header check possible at compile time) run inside the fault
     * guard; known libc/libm declarations skip it entirely. The
     * guard covers the call and the return validation below
     * (str bounded scan included), then disarms before bytes free. */
    if(!known)
        gp_emit(p,"N3G_NATIVE_GUARD_ARM(\"%s\");\n",fn->name);
    if(!discard)
        gp_emit(p,"%s n3g_native_result=n3g_native_fn(",
                known?gp_native_known_ctype(known[0])
                     :gp_native_ctype(orig_ret));
    else
        gp_emit(p,"n3g_native_fn(");
    {int caller=0;
     for(int j=0;j<orig_nargs;++j){
        const char* type=decl?decl->orig_types[j]:fn->types[j];
        char cls=known?known[2+j]:0;
        if(j)gp_emit(p,",");
        if(out_mask&(1<<j)){
            gp_emit(p,cls=='p'?"(void*)&n3g_out_%d":"&n3g_out_%d",j);
            continue;
        }
        int c=caller++;
        if(!strcmp(type,"num")){
            if(cls=='f')
                gp_emit(p,"(float)n3g_check_value(n3g_p_%d_%d,\"num\").as.number",f,c);
            else
                gp_emit(p,"n3g_check_value(n3g_p_%d_%d,\"num\").as.number",f,c);
        }else if(!strcmp(type,"int")){
            if(cls=='i')
                gp_emit(p,"n3g_native_i32(n3g_check_value(n3g_p_%d_%d,\"int\").as.number)",f,c);
            else if(cls=='u')
                gp_emit(p,"n3g_native_u32(n3g_check_value(n3g_p_%d_%d,\"int\").as.number)",f,c);
            else if(cls=='p')
                gp_emit(p,"(void*)(intptr_t)(long long)n3g_check_value(n3g_p_%d_%d,\"int\").as.number",f,c);
            else
                gp_emit(p,"(long long)n3g_check_value(n3g_p_%d_%d,\"int\").as.number",f,c);
        }else if(!strcmp(type,"bool")){
            if(cls=='l')
                gp_emit(p,"(long long)n3g_check_value(n3g_p_%d_%d,\"bool\").as.boolean",f,c);
            else if(cls=='u')
                gp_emit(p,"(unsigned int)n3g_check_value(n3g_p_%d_%d,\"bool\").as.boolean",f,c);
            else
                gp_emit(p,"n3g_check_value(n3g_p_%d_%d,\"bool\").as.boolean",f,c);
        }else if(!strcmp(type,"i32")){
            gp_emit(p,"n3g_native_i32(n3g_check_value(n3g_p_%d_%d,\"int\").as.number)",f,c);
        }else if(!strcmp(type,"f32")){
            gp_emit(p,"(float)n3g_check_value(n3g_p_%d_%d,\"num\").as.number",f,c);
        }else if(!strcmp(type,"handle")){
            gp_emit(p,"n3g_native_handle_arg(n3g_p_%d_%d,\"%s\")",
                    f,c,fn->name);
        }else if(!strcmp(type,"bytes")){
            gp_emit(p,cls=='p'?"(void*)n3g_bytes_%d":"n3g_bytes_%d",j);
        }else{ /* str */
            if(cls=='p')
                gp_emit(p,"(void*)n3g_string(n3g_check_value(n3g_p_%d_%d,\"str\"))",f,c);
            else
                gp_emit(p,"n3g_string(n3g_check_value(n3g_p_%d_%d,\"str\"))",f,c);
        }
     }}
    gp_emit(p,");\n");
    /* Validate/copy the declared return BEFORE freeing bytes
     * buffers: a str return may point into one of them. */
    if(discard){
        gp_emit(p,"N3GValue n3g_native_value=n3g_nil();"
                  "(void)n3g_native_value;\n");
    }else if(!strcmp(orig_ret,"num")||!strcmp(orig_ret,"f32")){
        gp_emit(p,"if(!isfinite((double)n3g_native_result))"
                  "n3g_error(\"native num return non-finite: %s\");\n"
                  "N3GValue n3g_native_value="
                  "n3g_num((double)n3g_native_result);\n",
                fn->name);
    }else if(!strcmp(orig_ret,"int")||!strcmp(orig_ret,"i32")){
        if(known&&known[0]=='p')
            gp_emit(p,"long long n3g_native_i64="
                      "(long long)(intptr_t)n3g_native_result;\n");
        else if(known&&(known[0]=='i'||known[0]=='u'))
            gp_emit(p,"long long n3g_native_i64="
                      "(long long)n3g_native_result;\n");
        else
            gp_emit(p,"long long n3g_native_i64=n3g_native_result;\n");
        gp_emit(p,"if(n3g_native_i64>9007199254740991LL||"
                  "n3g_native_i64<-9007199254740991LL)"
                  "n3g_error(\"native int return out of range\");\n"
                  "N3GValue n3g_native_value="
                  "n3g_num((double)n3g_native_i64);\n");
    }else if(!strcmp(orig_ret,"bool")){
        gp_emit(p,"N3GValue n3g_native_value=n3g_bool("
                  "n3g_native_result!=%s);\n",
                known&&known[0]=='p'?"NULL":"0");
    }else if(!strcmp(orig_ret,"handle")){
        gp_emit(p,"N3GValue n3g_native_value="
                  "n3g_native_handle_return("
                  "(void*)n3g_native_result);\n");
    }else{ /* str: bounded scan + single copy in the pack header */
        gp_emit(p,"N3GValue n3g_native_value=n3g_native_str_return("
                  "(const char*)n3g_native_result,\"%s\");\n",
                fn->name);
    }
    if(!known)
        gp_emit(p,"N3G_NATIVE_GUARD_DISARM();\n");
    for(int j=0;j<orig_nargs;++j){
        const char* type=decl?decl->orig_types[j]:fn->types[j];
        if(!(out_mask&(1<<j))&&!strcmp(type,"bytes"))
            gp_emit(p,"n3g_native_bytes_free(n3g_bytes_%d);\n",j);
    }
    if(!outs){
        gp_emit(p,"return n3g_return(n3g_native_value,\"%s\");\n}\n\n",
                orig_ret);
    }else if(outs==1&&discard){
        for(int j=0;j<orig_nargs;++j)
            if(out_mask&(1<<j))
                gp_emit(p,"return n3g_return("
                          "n3g_native_handle_return(n3g_out_%d),"
                          "\"handle\");\n}\n\n",j);
    }else{
        gp_emit(p,"{N3GValue n3g_native_list=n3g_list();\n");
        if(!discard)
            gp_emit(p,"n3g_push(n3g_native_list,n3g_native_value);\n");
        for(int j=0;j<orig_nargs;++j)
            if(out_mask&(1<<j))
                gp_emit(p,"n3g_push(n3g_native_list,"
                          "n3g_native_handle_return(n3g_out_%d));\n",j);
        gp_emit(p,"return n3g_return(n3g_native_list,\"list\");}\n}\n\n");
    }
}
static int gp_synthetic_fn(const char* name){
    return !strncmp(name,"__lambda_",9)||
           !strncmp(name,"__ref_",6)||
           !strncmp(name,"__fn_dispatch",13);
}
static void gp_mark_reachable(GPParser* p){
    /* Emit pruning: root is main (script top level is wrapped
     * into main before signatures). A name reference inside a
     * reachable body keeps the target: direct calls, function
     * values, thread workers and synthetic lambda/ref/dispatch
     * names all appear as identifier tokens after desugaring.
     * Over-approximation is deliberate (a shadowed local or a
     * same-named field may keep a function); under-approximation
     * would change semantics. Unreachable bodies are still
     * parsed and validated by gp_generate, only their C
     * definitions are discarded, so --check stays strict. */
    for(int i=0;i<p->nf;++i)
        if(!strcmp(p->funcs[i].name,"main"))
            p->funcs[i].reachable=1;
    int changed=1;
    while(changed){
        changed=0;
        for(int i=0;i<p->nf;++i){
            GPFunc* fn=&p->funcs[i];
            if(!fn->reachable||fn->body<0)continue;
            for(int at=fn->body;at<fn->body_end&&at<p->size;++at){
                GPToken* t=&p->ts[at];
                if(t->kind!=GP_IDENT)continue;
                if(at>0&&!strcmp(p->ts[at-1].s,"."))continue;
                if(at+1<p->size&&!strcmp(p->ts[at+1].s,":"))continue;
                GPFunc* target=gp_findfunc(p,t->s);
                if(target&&!target->reachable){
                    target->reachable=1;changed=1;
                }
            }
        }
    }
}

/* Typed arity-1 dispatch returning an int pair: the C twin of the
 * generated __fn_dispatch1, emitted only when some arity-1
 * callable is (int)->int. Frame, statement ticks, kind/arity/env
 * checks and branch structure mirror the desugared dispatch
 * statement for statement, so depth, error traces, agent ops
 * counting and GC safepoints are unchanged; int->int candidates
 * run through their unboxed entry, every other candidate through
 * its boxed entry with the result extracted by
 * n3g_i64_from_number after the dispatch frame pops -- exactly
 * where the boxed call site extracted it. Callable ids are the
 * numeric suffix of __lambda_N/__ref_N: the desugar registers
 * each callable with id == that suffix (one pass over the merged
 * token stream), and __fn_id decodes top-level refs to it. */
static int gp_callable_id(const char* name){
    const char* digits=NULL;
    if(!strncmp(name,"__lambda_",9))digits=name+9;
    else if(!strncmp(name,"__ref_",6))digits=name+6;
    else return -1;
    if(!*digits)return -1;
    long id=0;
    for(const char* c=digits;*c;++c){
        if(*c<'0'||*c>'9')return -1;
        id=id*10+(*c-'0');
        if(id>1000000)return -1;
    }
    return (int)id;
}
static void gp_emit_dispatch1_leaf(GPParser* p,GPFunc* fn,
                                   int env_slot,int line){
    gp_emit(p,"n3g_stmt_tick_at(%d);\n",line);
    /* No tmp copies of env/arg: both stay rooted in the dispatch
     * slots for the whole call (the boxed dispatch's tmp copies
     * were duplicate roots), and the boxed leaf re-boxes the
     * exact int argument here instead of at dispatch entry. */
    if(fn->env_native)
        gp_emit(p,"{long long n3g_r=n3g_nfn_%s(1,n3g_slots[%d],n3g_v_a);"
                  "n3g_return_fast(n3g_nil());"
                  "return (N3GI64){n3g_r,0,1};}\n",fn->name,env_slot);
    else
        gp_emit(p,"{N3GValue n3g_r=n3g_fn_%s(n3g_slots[%d],"
                  "n3g_num((double)n3g_v_a));"
                  "n3g_return_fast(n3g_nil());"
                  "return n3g_i64_from_number(n3g_r);}\n",
                fn->name,env_slot);
}
static void gp_emit_dispatch1_range(GPParser* p,int* cand,int* ids,
                                    int lo,int hi,int env_slot,
                                    int line){
    /* Agent mode ticks every statement, the branch ifs included;
     * outside agent mode they are native conditions with no tick,
     * exactly as in the desugared dispatch. */
    if(p->agent_declared)gp_emit(p,"n3g_stmt_tick();\n");
    if(hi-lo==1){
        gp_emit(p,"if(n3g_id==%d){\n",ids[lo]);
        gp_emit_dispatch1_leaf(p,&p->funcs[cand[lo]],env_slot,line);
        gp_emit(p,"}\n");
        return;
    }
    int mid=lo+(hi-lo)/2;
    gp_emit(p,"if(n3g_id<%d){\n",ids[mid]);
    gp_emit_dispatch1_range(p,cand,ids,lo,mid,env_slot,line);
    gp_emit(p,"}else{\n");
    gp_emit_dispatch1_range(p,cand,ids,mid,hi,env_slot,line);
    gp_emit(p,"}\n");
}
static void gp_emit_dispatch1_pair(GPParser* p){
    GPFunc* disp=gp_findfunc(p,"__fn_dispatch1");
    if(!disp||!disp->reachable||!p->has_dispatch1_pair)return;
    int cand[GP_MAXFUNC],ids[GP_MAXFUNC],ncand=0;
    for(int i=0;i<p->nf;++i){
        GPFunc* fn=&p->funcs[i];
        if(fn->nargs!=2||fn->is_native_decl)continue;
        int id=gp_callable_id(fn->name);
        if(id<0)continue;
        /* The boxed dispatch references every arity-1 callable,
         * so each candidate is reachable whenever it is; an
         * unreachable candidate would mean the id mapping above
         * is not the desugar's, and branching on it could call
         * the wrong body: fail closed to no typed dispatch is
         * impossible here (call sites already marked), so this
         * is a compiler invariant, not a user error. */
        if(!fn->reachable)
            gp_fail(p,"internal: unreachable dispatch candidate");
        int at=ncand++;
        while(at>0&&ids[at-1]>id){
            ids[at]=ids[at-1];cand[at]=cand[at-1];--at;}
        ids[at]=id;cand[at]=i;
    }
    if(!ncand)return;
    const GPToken* body_tok=&p->ts[disp->body];
    char escaped[GP_MAXPATH*2+1];
    gp_escape_filename(p,body_tok->file_id,escaped,sizeof(escaped));
    int env_slot=disp->local_slots-1;
    gp_emit_frame_desc(p,"__fn_dispatch1","_pair",escaped,body_tok->line,
                       disp->local_slots,2);
    /* The pair form is emitted whenever a typed candidate exists,
     * but a program whose indirect calls all stay in boxed
     * contexts (print(f(1))) never calls it: Clang -Werror then
     * rejects the generated C as an unused function (CI69 macOS
     * closure_let_param; GCC does not warn on static inline). */
    gp_emit(p,"#if defined(__GNUC__)||defined(__clang__)\n"
              "__attribute__((unused))\n#endif\n"
              "static inline N3GI64 n3g_dispatch1_pair"
              "(N3GValue n3g_p_f,long long n3g_v_a){\n");
    gp_emit(p,"N3GValue n3g_tmp[2]={0};\n");
    gp_emit(p,"N3GValue n3g_slots[%d]={0};\n",disp->local_slots);
    gp_emit(p,"n3g_enter_roots_desc(&n3g_desc___fn_dispatch1_pair,"
              "n3g_slots,n3g_tmp);\n");
    gp_emit(p,"n3g_slots[0]=n3g_check_fn(n3g_p_f);\n");
    /* slots[1] (the boxed argument) stays nil: the argument is an
     * exact int, re-boxed only on the boxed leaf; a number root
     * traces nothing either way. __fn_id/__fn_env are inlined:
     * check_fn above already raised the kind error, so their
     * kind checks are unreachable and only the arity check (same
     * message) and the id decode/env load remain. */
    gp_emit(p,"{\nn3g_stmt_tick();\n");
    gp_emit(p,"if(n3g_slots[0].as.function->arity!=1)"
              "n3g_fn_arity_error(n3g_slots[0],n3g_num(1.0));\n");
    if(ncand>1)
        gp_emit(p,"long long n3g_id=n3g_slots[0].as.function->id<0"
                  "?-n3g_slots[0].as.function->id-1"
                  ":n3g_slots[0].as.function->id;\n");
    gp_emit(p,"n3g_stmt_tick();\n");
    gp_emit(p,"n3g_slots[%d]=n3g_slots[0].as.function->env;\n",
            env_slot);
    if(ncand==1)
        gp_emit_dispatch1_leaf(p,&p->funcs[cand[0]],env_slot,
                               body_tok->line);
    else
        gp_emit_dispatch1_range(p,cand,ids,0,ncand,env_slot,
                                body_tok->line);
    gp_emit(p,"n3g_stmt_tick();\n");
    gp_emit(p,"return n3g_i64_from_number("
              "n3g_return_fast(n3g_nil()));\n}\n}\n\n");
}
static void gp_generate(GPParser* p){
    gp_mark_reachable(p);
    /* M14 capability packs: define only the packs this program uses,
     * so unused packs cost nothing and link nothing. The link marker
     * tells tools/nod3.py to add -ldl on Linux (glibc < 2.34). */
    int pack_native=p->n_native_decls>0,pack_tls=0,pack_sqlite=0,pack_graphics=0,pack_array=0,pack_thread=0;
    /* Thread first: generated main registers __fn_dispatch1,
     * whose body references every lambda/ref callable (the
     * creating code only emits __fn_new(id), never the name).
     * Root the dispatch and re-mark BEFORE the pack scan, or
     * a worker-only lambda using e.g. try_sqlite_* would be
     * emitted without its NOD3_PACK_* define. */
    for(int f=0;f<p->nf&&!pack_thread;++f){
        GPFunc* fn=&p->funcs[f];
        if(!fn->reachable||fn->body<0)continue;
        for(int i=fn->body;i<fn->body_end&&i<p->size;++i)
            if(p->ts[i].kind==GP_IDENT&&
               !strncmp(p->ts[i].s,"try_thread_",11)){
                pack_thread=1;break;}
    }
    if(pack_thread){
        GPFunc* d=gp_findfunc(p,"__fn_dispatch1");
        if(d&&!d->reachable){d->reachable=1;gp_mark_reachable(p);}
    }
    for(int f=0;f<p->nf;++f){
        GPFunc* fn=&p->funcs[f];
        if(!fn->reachable||fn->body<0)continue;
        for(int i=fn->body;i<fn->body_end&&i<p->size;++i){
            if(p->ts[i].kind!=GP_IDENT)continue;
            if(!strcmp(p->ts[i].s,"try_https_request"))pack_tls=1;
            else if(!strncmp(p->ts[i].s,"try_sqlite_",11))pack_sqlite=1;
            else if(!strncmp(p->ts[i].s,"try_gfx_",8))pack_graphics=1;
            else if(!strncmp(p->ts[i].s,"try_arr_",8))pack_array=1;
            else if(!strncmp(p->ts[i].s,"try_thread_",11))pack_thread=1;
        }
    }
    if(pack_thread&&pack_native){
        /* https/sqlite/graphics/array coexist with threads by
         * main-thread confinement: their process-global tables are
         * only ever touched from the main thread, because every
         * pack builtin is a defined thread_unsafe_builtin error
         * inside a worker (runtime dispatch guard, docs/thread.md).
         * User `native fn` declarations stay refused: foreign code
         * can call anything (fork, setenv, spawn threads, mutate
         * process state), so no confinement the runtime can enforce
         * makes it safe next to workers. The shared library loader
         * the packs use internally is not a native declaration and
         * stays main-only through the same guard. */
        for(int i=0;i<p->size;++i)
            if(p->ts[i].kind==GP_IDENT&&
               !strncmp(p->ts[i].s,"try_thread_",11)){p->pos=i;break;}
        gp_fail(p,"thread pack cannot be combined with native fn "
                  "declarations (foreign code can call anything; "
                  "https/sqlite/graphics/array packs are confined "
                  "to the main thread instead, docs/thread.md)");
    }
    gp_emit(p,"/* GENERATED BY NOD3 --general. C11 backend. */\n");
    if(pack_native||pack_tls||pack_sqlite||pack_graphics)
        gp_emit(p,"/* NOD3-LINK: dl */\n");
    if(pack_thread)
        gp_emit(p,"/* NOD3-LINK: pthread */\n");
    if(pack_native)gp_emit(p,"#define NOD3_PACK_NATIVE 1\n");
    if(pack_tls)gp_emit(p,"#define NOD3_PACK_TLS 1\n");
    if(pack_sqlite)gp_emit(p,"#define NOD3_PACK_SQLITE 1\n");
    if(pack_graphics)gp_emit(p,"#define NOD3_PACK_GRAPHICS 1\n");
    if(pack_array)gp_emit(p,"#define NOD3_PACK_ARRAY 1\n");
    if(pack_thread)gp_emit(p,"#define NOD3_PACK_THREAD 1\n");
    gp_emit(p,"#include \"nod3_general_runtime.h\"\n\n");
    /* M9 declared capability roots (lexical, relative). Always emitted
     * so __cap_check sites link even when a category has no roots. */
    for(int kind=0;kind<2;++kind){
        gp_emit(p,"const char* n3g_cap_roots_%d[]={",kind);
        for(int i=0;i<p->cap_nroots[kind];++i)
            gp_emit(p,"%s\"%s\"",i?",":"",p->cap_roots[kind][i]);
        gp_emit(p,"%s};\n",p->cap_nroots[kind]?"":"\"\"");
    }
    if(gp_d_any_anchor(p,0)||gp_d_any_anchor(p,1)){
        /* Blocco D anchored roots ("@/data"): the path argument is
         * still written root-relative, but it is resolved against
         * the main source directory captured at compile time, so
         * the program reads the same files from any cwd. Legacy
         * roots in the same declaration keep cwd semantics and are
         * tried after anchored ones. The symlink escape check
         * applies always (blocco C: anchored roots are the
         * confinement a program opts into by source location, so
         * a symlink inside one must not escape it in any mode;
         * plain cwd roots stay lexical outside agent mode). */
        gp_emit(p,"%s",
"static int n3g_cap_anchored_lexical(const char* rel,const char* root){\n"
" if(!rel[0]||rel[0]=='/'||rel[0]=='\\\\')return 0;\n"
" if(rel[1]==':'&&((rel[0]>='a'&&rel[0]<='z')||(rel[0]>='A'&&rel[0]<='Z')))return 0;\n"
" for(size_t i=0;rel[i];){size_t j=i;while(rel[j]&&rel[j]!='/'&&rel[j]!='\\\\')j++;\n"
"  if(j-i==2&&rel[i]=='.'&&rel[i+1]=='.')return 0;\n"
"  i=j+1;}\n"
" if(!strcmp(root,\".\"))return 1;\n"
" size_t rl=strlen(root);\n"
" return !strncmp(rel,root,rl)&&(rel[rl]==0||rel[rl]=='/'||rel[rl]=='\\\\');\n"
"}\n"
"static N3GValue n3g_cap_check_anchored(N3GValue path,const char*const* roots,int nroots,const char* srcdir){\n"
" if(path.kind!=N3G_STRING)return path;\n"
" const char* s=n3g_str_flat_c(path.as.str);const char* rel=s;\n"
" if(s[0]=='@')return n3g_nil();\n"
" if(rel[0]=='.'&&rel[1]=='/')rel+=2;\n"
" for(int r=0;r<nroots;++r){\n"
"  if(roots[r][0]!='@'||roots[r][1]!='/')continue;\n"
"  const char* root=roots[r]+2;\n"
"  if(!n3g_cap_anchored_lexical(rel,root))continue;\n"
"  char joined[8192];\n"
"  int n=snprintf(joined,sizeof(joined),\"%s/%s\",srcdir,rel);\n"
"  if(n<0||(size_t)n>=sizeof(joined))return n3g_nil();\n"
"#if !defined(_WIN32)&&!defined(__wasi__)\n"
"   char root_joined[8192],root_real[4096],path_real[4096];\n"
"   if(!strcmp(root,\".\"))snprintf(root_joined,sizeof(root_joined),\"%s\",srcdir);\n"
"   else snprintf(root_joined,sizeof(root_joined),\"%s/%s\",srcdir,root);\n"
"   if(!n3g_resolve_prefix(root_joined,root_real,sizeof(root_real)))return n3g_nil();\n"
"   if(!n3g_resolve_prefix(joined,path_real,sizeof(path_real)))return n3g_nil();\n"
"   size_t rrl=strlen(root_real);\n"
"   if(strcmp(path_real,root_real)&&strncmp(path_real,root_real,rrl))return n3g_nil();\n"
"   if(strcmp(path_real,root_real)&&rrl>1&&path_real[rrl]!='/')return n3g_nil();\n"
"#endif\n"
"  return n3g_str(n3g_copy(joined));\n"
" }\n"
" return n3g_cap_check(path,roots,nroots);\n"
"}\n"
"#if defined(__GNUC__)||defined(__clang__)\n"
"__attribute__((unused))\n"
"#endif\n"
"static N3GValue n3g_cap_check_anchored_empty_ok(N3GValue path,const char*const* roots,int nroots,const char* srcdir){\n"
" if(path.kind==N3G_STRING&&!n3g_str_len_c(path.as.str))return path;\n"
" return n3g_cap_check_anchored(path,roots,nroots,srcdir);\n"
"}\n");
    }
    /* GP02: same C emitter used by original graph compiler; no second parser/evaluator. */
    for(int gi=0;gi<p->ng;++gi){
        GPGraph* g=&p->graphs[gi];
        FILE* generated=tmpfile();if(!generated)gp_fail(p,"cannot create temporary graph code stream");
        char tag[32];snprintf(tag,sizeof(tag),"general_graph_%d",gi);
        if(!emit_c11_app_stream(g->mod,generated,tag,true)){fclose(generated);gp_fail(p,"graph code generation failed");}
        if(fseek(generated,0,SEEK_END)!=0){fclose(generated);gp_fail(p,"graph code stream error");}
        long n=ftell(generated);if(n<0||n>800000){fclose(generated);gp_fail(p,"graph code exceeds limit");}
        rewind(generated);char* fragment=(char*)gp_temp(p,(size_t)n+1);
        if(fread(fragment,1,(size_t)n,generated)!=(size_t)n){fclose(generated);gp_fail(p,"graph code read failed");}
        fragment[n]=0;fclose(generated);
        gp_emit(p,"\n#define N3AppState n3g_graph_%d_state\n#define nod3_eval_state n3g_graph_%d_eval\n#define nod3_seek_sampled n3g_graph_%d_seek\n",gi,gi,gi);
        gp_emit(p,"%s\n",fragment);
        gp_emit(p,"#undef N3AppState\n#undef nod3_eval_state\n#undef nod3_seek_sampled\n");
        gp_emit(p,"static N3GValue n3g_graph_%d(int do_seek,int argc,const N3GValue* args){\n",gi);
        gp_emit(p," (void)args; if(argc!=%d)n3g_error(\"graph arity mismatch\");\n",g->inputs);
        gp_emit(p," n3g_graph_%d_state state={0};\n",gi);
        int arg=0;
        for(int j=0;j<g->mod->node_count;++j){const N3AstNode* node=&g->mod->nodes[j];
            if(node->kind==NODE_INPUT){gp_emit(p," state.%s=n3g_number(args[%d]);\n",node->name,arg++);}
        }
        gp_emit(p," N3LiveStudioFrame frame; int found=1;\n");
        if(g->mod->has_seek)gp_emit(p," if(do_seek)found=n3g_graph_%d_seek(&state,&frame);else n3g_graph_%d_eval(&state,&frame);\n",gi,gi);
        else gp_emit(p," if(do_seek){n3g_error(\"graph has no seek\");}n3g_graph_%d_eval(&state,&frame);\n",gi);
        gp_emit(p," N3GValue result=n3g_map();\n");
        for(int j=0;j<g->mod->node_count;++j){const N3AstNode* node=&g->mod->nodes[j];
            gp_emit(p," n3g_set(result,n3g_str(\"%s\"),n3g_num(state.%s));\n",node->name,node->name);
        }
        gp_emit(p," n3g_set(result,n3g_str(\"proofs_ok\"),n3g_bool(frame.all_proofs_valid));\n");
        gp_emit(p," n3g_set(result,n3g_str(\"seek_found\"),n3g_bool(found));\n return result;\n}\n");
    }
    for(int ti=0;ti<p->nt;++ti){
        GPType* record=&p->types[ti];
        gp_emit(p,"static const char* n3g_record_%d_names[]={",ti);
        for(int i=0;i<record->fields;++i)gp_emit(p,"%s\"%s\"",i?",":"",record->names[i]);
        gp_emit(p,"};\nstatic const char* n3g_record_%d_types[]={",ti);
        for(int i=0;i<record->fields;++i)gp_emit(p,"%s\"%s\"",i?",":"",record->types[i]);
        gp_emit(p,"};\n");
    }
    for(int f=0;f<p->nf;++f){GPFunc* fn=&p->funcs[f];
        if(!fn->reachable)continue;
        if(fn->native_sig){
            gp_emit(p,"static inline %s n3g_nfn_%s(int n3g_depth",
                    gp_native_ctype_of(gp_native_kind(fn->ret)),fn->name);
            for(int j=0;j<fn->nargs;++j)
                gp_emit(p,",%s n3g_v_%d",gp_native_ctype_of(gp_native_kind(fn->types[j])),j);
            gp_emit(p,");\n");
        }
        if(fn->env_native)
            gp_emit(p,"static inline long long n3g_nfn_%s"
                      "(int n3g_enter,N3GValue n3g_p_%d_0,"
                      "long long n3g_v_1);\n",fn->name,f);
        /* Synthetic closure functions are small and called through
         * the dispatch on every indirect call: let the C compiler
         * inline them (perf; user functions keep external shape for
         * compile time, CI #21). */
        gp_emit(p,"%s N3GValue n3g_fn_%s(",
                gp_synthetic_fn(fn->name)?"static inline":"static",
                fn->name);
        if(!fn->nargs)gp_emit(p,"void");
        for(int j=0;j<fn->nargs;++j)gp_emit(p,"%sN3GValue n3g_p_%d_%d",j?",":"",f,j);
        gp_emit(p,");\n");}
    if(p->has_dispatch1_pair)
        gp_emit(p,"static inline N3GI64 n3g_dispatch1_pair"
                  "(N3GValue,long long);\n");
    gp_emit(p,"\n");
    gp_emit_dispatch1_pair(p);
    for(int f=0;f<p->nf;++f){GPFunc* fn=&p->funcs[f];
        if(fn->is_native_decl){
            if(fn->reachable)gp_emit_native_wrapper(p,f);
            continue;}
        p->current_function=f;p->pos=fn->body;p->nv=0;p->depth=0;p->loops=0;
        p->slot_used=0;memset(p->slot_native,0,sizeof(p->slot_native));
        p->scalar_count=0;p->temp_count=0;p->fn_uses_boxed=0;
        p->fn_max_temp=0;p->fn_max_scalar=0;p->n_proven=0;
        p->fn_max_dt=0;p->fn_max_bt=0;p->fn_max_it=0;
        p->last_stmt_line=p->ts[fn->body].line;
        p->fn_enter_line=p->ts[fn->body].line;
        /* Params+body go to a side buffer first: the frame header
         * then declares exactly the temporaries/slots used, zeroing
         * only boxed storage. Native-only functions register no GC
         * roots and return through the fast leave. */
        GPBuffer saved_out=p->out;p->out.data=NULL;p->out.len=0;p->out.cap=0;
        for(int j=0;j<fn->nargs;++j){
            int native=gp_native_kind(fn->types[j]);int slot=p->slot_used++;
            if(slot<GP_MAXVAR)p->slot_native[slot]=(unsigned char)native;
            char cname[48],param[48];
            snprintf(param,sizeof(param),"n3g_p_%d_%d",f,j);
            if(fn->native_sig||(fn->env_native&&j==1)){
                snprintf(cname,sizeof(cname),"n3g_v_%d",slot);
                gp_addvar(p,fn->params[j],cname,fn->types[j],1,native);continue;
            }
            if(fn->env_native&&j==0){
                /* Env is a list by construction on both typed
                 * entries: the boxed wrapper checked it in the
                 * original prologue order, the typed dispatch
                 * loaded it from a checked function value
                 * (__fn_new only builds list envs). */
                snprintf(cname,sizeof(cname),"n3g_slots[%d]",slot);
                gp_emit(p,"%s=%s;\n",cname,param);
                gp_addvar(p,fn->params[j],cname,fn->types[j],1,native);
                continue;
            }
            GPExpr typed=gp_typed_expr(p,fn->types[j],
                gp_ex(gp_fmt(p,"%s",param),0,0),"any");
            if(native){
                snprintf(cname,sizeof(cname),"n3g_v_%d",slot);
                gp_emit(p,"%s %s=%s;\n",gp_native_ctype_of(native),cname,
                        gp_storage_code(p,native,typed));
            }else{
                snprintf(cname,sizeof(cname),"n3g_slots[%d]",slot);
                gp_emit(p,"%s=%s;\n",cname,gp_box(p,typed));
            }
            gp_addvar(p,fn->params[j],cname,fn->types[j],1,native);}
        const int already_returned=gp_block(p,0);
        char* body_code=p->out.data;p->out=saved_out;
        if(!fn->reachable){
            /* Pruned: body was parsed/validated above exactly
             * as before, only the C definition is discarded.
             * No prototype either: a reachable body cannot
             * reference it (that reference would have marked
             * it), and discarded body text is never compiled. */
            free(body_code);continue;
        }
        int boxed_slots=0;
        for(int i=0;i<p->slot_used&&i<GP_MAXVAR;++i)
            if(!p->slot_native[i])boxed_slots=1;
        int native_only=!p->fn_uses_boxed&&!boxed_slots;
        {const GPToken* body_tok=&p->ts[fn->body];
         char escaped[GP_MAXPATH*2+1];
         gp_escape_filename(p,body_tok->file_id,escaped,sizeof(escaped));
         gp_emit_frame_desc(p,fn->name,"",escaped,body_tok->line,
             fn->env_native?fn->local_slots:
                 (boxed_slots?fn->local_slots:0),
             p->fn_uses_boxed?p->fn_max_temp:0);}
        if(fn->native_sig){
            gp_emit(p,"static inline %s n3g_nfn_%s(int n3g_depth",
                    gp_native_ctype_of(gp_native_kind(fn->ret)),fn->name);
            for(int j=0;j<fn->nargs;++j)
                gp_emit(p,",%s n3g_v_%d",gp_native_ctype_of(gp_native_kind(fn->types[j])),j);
            gp_emit(p,"){\n");
        }else if(fn->env_native){
            gp_emit(p,"static inline long long n3g_nfn_%s"
                      "(int n3g_enter,N3GValue n3g_p_%d_0,"
                      "long long n3g_v_1){\n",fn->name,f);
        }else{
            gp_emit(p,"%s N3GValue n3g_fn_%s(",
                    gp_synthetic_fn(fn->name)?"static inline":"static",
                    fn->name);
            if(!fn->nargs)gp_emit(p,"void");
            for(int j=0;j<fn->nargs;++j)gp_emit(p,"%sN3GValue n3g_p_%d_%d",j?",":"",f,j);
            gp_emit(p,"){\n");
        }
        if(p->fn_uses_boxed)
            gp_emit(p,"N3GValue n3g_tmp[%d]={0};\n",p->fn_max_temp?p->fn_max_temp:1);
        if(boxed_slots)
            gp_emit(p,"N3GValue n3g_slots[%d]={0};\n",fn->local_slots?fn->local_slots:1);
        if(p->fn_max_dt)
            gp_emit(p,"double n3g_dt[%d];(void)n3g_dt;\n",p->fn_max_dt);
        if(p->fn_max_bt)
            gp_emit(p,"int n3g_bt[%d];(void)n3g_bt;\n",p->fn_max_bt);
        if(p->fn_max_it)
            gp_emit(p,"N3GI64 n3g_it[%d];(void)n3g_it;\n",p->fn_max_it);
        {const GPToken* body_tok=&p->ts[fn->body];
         char escaped[GP_MAXPATH*2+1];
         gp_escape_filename(p,body_tok->file_id,escaped,sizeof(escaped));
         (void)escaped;(void)body_tok;
         if(fn->env_native)
             /* Boxed wrapper already pushed this frame (prologue
              * checks ran inside it, as in the boxed function);
              * the typed dispatch path pushes it here. Either
              * way the body's roots are registered before any
              * statement runs. */
             gp_emit(p,"if(n3g_enter)"
                       "n3g_enter_roots_desc(&n3g_desc_%s,"
                       "n3g_slots,%s);"
                       "else n3g_roots_register_desc(&n3g_desc_%s,"
                       "n3g_slots,%s);",
                     fn->name,
                     p->fn_uses_boxed?"n3g_tmp":"NULL",
                     fn->name,
                     p->fn_uses_boxed?"n3g_tmp":"NULL");
         else if(fn->native_sig)
             gp_emit(p,"n3g_enter_depth_desc(n3g_depth,&n3g_desc_%s);",
                     fn->name);
         else if(native_only)
             gp_emit(p,"n3g_enter_native_desc(&n3g_desc_%s);",
                     fn->name);
         else
             /* Fused enter+roots: locals/temps/descriptor/line. */
             gp_emit(p,"n3g_enter_roots_desc(&n3g_desc_%s,%s,%s);",
                     fn->name,
                     boxed_slots?"n3g_slots":"NULL",
                     p->fn_uses_boxed?"n3g_tmp":"NULL");}
        if(!native_only&&fn->native_sig)
            gp_emit(p,"n3g_roots_register_desc(&n3g_desc_%s,%s,%s);",
                    fn->name,
                    boxed_slots?"n3g_slots":"NULL",
                    p->fn_uses_boxed?"n3g_tmp":"NULL");
        gp_emit(p,"\n");
        if(body_code){
            if(native_only&&fn->native_sig){
                /* No string literals can occur in a native-only body
                 * (a string primary sets fn_uses_boxed), so this
                 * textual upgrade cannot touch user text. */
                int rk=gp_native_kind(fn->ret);
                const char* from=rk==3?"n3g_leave_i64(":
                    rk==1?"n3g_leave_double(":"n3g_leave_bool(";
                const char* to=rk==3?"n3g_leave_i64_depth(n3g_depth,":
                    rk==1?"n3g_leave_double_depth(n3g_depth,"
                          :"n3g_leave_bool_depth(n3g_depth,";
                char* hit;
                while((hit=strstr(body_code,from))!=NULL){
                    size_t fl=strlen(from),tl=strlen(to);
                    size_t rest=strlen(hit+fl);
                    char* next=(char*)malloc(strlen(body_code)+tl-fl+1);
                    if(!next)gp_fail(p,"out of memory");
                    memcpy(next,body_code,(size_t)(hit-body_code));
                    memcpy(next+(hit-body_code),to,tl);
                    memcpy(next+(hit-body_code)+tl,hit+fl,rest+1);
                    free(body_code);body_code=next;
                }
            }
            gp_emit(p,"%s",body_code);free(body_code);
        }
        if(fn->native_sig){
            if(!already_returned)
                gp_emit(p,"n3g_tick_at_depth(n3g_depth,%d);"
                          "n3g_error(\"missing return in %s\");"
                          "return %s;\n}\n",p->last_stmt_line,fn->name,
                    gp_native_kind(fn->ret)==1?"0.0":"0");
            else gp_emit(p,"}\n");
            gp_emit(p,"static N3GValue n3g_fn_%s(",fn->name);
            if(!fn->nargs)gp_emit(p,"void");
            for(int j=0;j<fn->nargs;++j)gp_emit(p,"%sN3GValue n3g_p_%d_%d",j?",":"",f,j);
            if(gp_native_kind(fn->ret)==3)
                gp_emit(p,"){return n3g_num((double)n3g_nfn_%s("
                          "n3g_call_depth",fn->name);
            else
                gp_emit(p,"){return %s(n3g_nfn_%s(n3g_call_depth",
                        gp_native_kind(fn->ret)==1?"n3g_num":"n3g_bool",
                        fn->name);
            for(int j=0;j<fn->nargs;++j){
                GPExpr typed=gp_typed_expr(p,fn->types[j],
                    gp_ex(gp_fmt(p,"n3g_p_%d_%d",f,j),0,0),"any");
                gp_emit(p,",%s",
                        gp_storage_code(p,gp_native_kind(fn->types[j]),
                                        typed));}
            gp_emit(p,"));}\n\n");
        }
        else if(fn->env_native){
            if(!already_returned)
                /* Falling off the end: the boxed function returned
                 * nil through the int check; same error, same
                 * frame in the trace. */
                gp_emit(p,"n3g_tick_at(%d);"
                          "return n3g_leave_i64("
                          "n3g_check_int_i64(n3g_nil()));\n}\n",
                        p->last_stmt_line);
            else gp_emit(p,"}\n");
            {const GPToken* body_tok=&p->ts[fn->body];
             char escaped[GP_MAXPATH*2+1];
             gp_escape_filename(p,body_tok->file_id,escaped,
                                sizeof(escaped));
             /* Boxed wrapper: the original prologue in the
              * original order (frame, env check, argument check),
              * then the typed body with the frame already pushed. */
             gp_emit_frame_desc(p,fn->name,"_wrap",escaped,
                                body_tok->line,2,0);
             gp_emit(p,"static inline N3GValue n3g_fn_%s"
                       "(N3GValue n3g_p_%d_0,N3GValue n3g_p_%d_1){\n"
                       "N3GValue n3g_slots[2]={n3g_p_%d_0,n3g_p_%d_1};\n"
                       "n3g_enter_roots_desc(&n3g_desc_%s_wrap,"
                       "n3g_slots,NULL);\n"
                       "(void)n3g_check_list(n3g_p_%d_0);\n"
                       "return n3g_num((double)n3g_nfn_%s(0,n3g_p_%d_0,"
                       "n3g_check_int_i64(n3g_p_%d_1)));\n}\n\n",
                     fn->name,f,f,f,f,fn->name,
                     f,fn->name,f,f);}
        }
        else if(!already_returned)
            gp_emit(p,"n3g_tick_at(%d);"
                      "return n3g_return(n3g_nil(),\"%s\");\n}\n\n",
                    p->last_stmt_line,fn->ret);
        else gp_emit(p,"}\n\n");
    }
    gp_emit(p,"int main(int argc,char**argv){\nn3g_set_program_args(argc,argv);\n");
    if(p->agent_declared){
        gp_emit(p,"static const char*const n3g_agent_host_list[]={");
        for(int hi=0;hi<p->agent_nhosts;++hi)
            gp_emit(p,"%s\"%s\"",hi?",":"",p->agent_hosts[hi]);
        gp_emit(p,"%s};\n",p->agent_nhosts?"":"\"\"");
        gp_emit(p,"n3g_agent_init(%lldLL,%lldLL,%lldLL,%lldLL,%lldLL,%d,"
                  "n3g_agent_host_list,%d);\n",
            p->agent_time_ms,p->agent_ops,p->agent_memory_kb,
            p->agent_output_bytes,p->agent_seed,p->agent_seed_set,
            p->agent_nhosts);
    }
    if(pack_thread)
        gp_emit(p,"n3g_thread_set_dispatch(n3g_fn___fn_dispatch1);\n");
    for(int f=0;f<p->nf;++f)if(p->funcs[f].reachable)
        gp_emit(p,"(void)n3g_fn_%s;\n",p->funcs[f].name);
    for(int ti=0;ti<p->nt;++ti)gp_emit(p,"(void)n3g_record_%d_names;(void)n3g_record_%d_types;\n",ti,ti);
    gp_emit(p,"N3GValue result=n3g_fn_main();int code=0;\n"
              "if(result.kind==N3G_NUMBER){double n=result.as.number;if(n<0||n>255||floor(n)!=n)n3g_error(\"main result must be 0..255 integer\");code=(int)n;}\n"
              "else if(result.kind!=N3G_NIL){n3g_error(\"main must return number or nil\");}\n"
              "n3g_cleanup();return code;}\n");
}
typedef struct {GPToken* all; int count,cap;size_t total_bytes;} GPModules;
/* M11 packages: import "pkg:name" (manifest entry) or
 * import "pkg:name/module.n3". Installed packages live in
 * <project>/.nod3/packages/<name>/ or <project>/vendor/<name>/
 * (tools/nod3pkg.py installs there, hash-verified, offline). Lookup
 * walks ancestors of the importing file, then the working directory,
 * then $NOD3_PACKAGES/<name>. Shared frontend: General and native
 * resolve identically. SUPERARE blocco 3: the compiler re-verifies
 * the imported module's SHA-256 at compile time against the packed
 * manifest, and against <project>/nod3.lock.json when the package
 * sits in a vendor/ or .nod3/packages/ tree (the lockfile is the
 * anchor outside the package: re-hashing a tampered manifest does
 * not help). A source vendor tree whose manifest lists files
 * without hashes and has no lockfile stays importable (legacy,
 * untrusted local code, like a plain path import). */
static int gp_pkg_name_valid(const char* name){
    size_t n=strlen(name);
    if(n<1||n>64)return 0;
    for(size_t i=0;i<n;++i){
        unsigned char c=(unsigned char)name[i];
        int ok=(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='_';
        if(!ok||(i==0&&(c=='-'||c=='_')))return 0;
    }
    return 1;
}
static int gp_pkg_module_valid(const char* rel){
    size_t n=strlen(rel);
    if(n<4||n>=200||rel[0]=='.'||rel[0]=='/'||strchr(rel,'\\')||
       strchr(rel,':')||strstr(rel,"..")||strstr(rel,"//")||
       strcmp(rel+n-3,".n3"))return 0;
    for(const char* x=rel;*x;++x)
        if(!gp_ident_continue((unsigned char)*x)&&*x!='/'&&*x!='.'&&*x!='-')
            return 0;
    return 1;
}
/* Lexical normalization: drop "." components, resolve "name/.."
 * pairs, convert '\\' to '/'. Leading "../" and a leading "/" are
 * preserved. Gives one identity string per package module so the
 * import-once dedupe works across spellings. */
static int gp_normalize_lexical(char* out,size_t cap,const char* in){
    char parts[64][128];int np=0,absolute=(in[0]=='/'||in[0]=='\\');
    const char* s=in;
    while(*s){
        while(*s=='/'||*s=='\\')++s;
        if(!*s)break;
        const char* start=s;
        while(*s&&*s!='/'&&*s!='\\')++s;
        size_t len=(size_t)(s-start);
        if(len>=128||np>=64)return 0;
        if(len==1&&start[0]=='.')continue;
        if(len==2&&start[0]=='.'&&start[1]=='.'&&np>0&&
           strcmp(parts[np-1],"..")){--np;continue;}
        memcpy(parts[np],start,len);parts[np][len]=0;++np;
    }
    size_t used=0;
    if(absolute){if(cap<2)return 0;out[used++]='/';}
    for(int i=0;i<np;++i){
        size_t len=strlen(parts[i]);
        if(used+len+2>cap)return 0;
        if(i||absolute){if(i)out[used++]='/';}
        memcpy(out+used,parts[i],len);used+=len;
    }
    if(!used){if(cap<2)return 0;out[used++]='.';}
    out[used]=0;
    return 1;
}
static int gp_path_is_file(const char* path){
    FILE* f=fopen(path,"rb");
    if(!f)return 0;
    fclose(f);return 1;
}

/* ---- Compile-time package integrity (SUPERARE blocco 3) ---- */
static const uint32_t gp_sha_k[64]={
 0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,
 0x923f82a4u,0xab1c5ed5u,0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,
 0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,0xe49b69c1u,0xefbe4786u,
 0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
 0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,
 0x06ca6351u,0x14292967u,0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,
 0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,0xa2bfe8a1u,0xa81a664bu,
 0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
 0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,
 0x5b9cca4fu,0x682e6ff3u,0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,
 0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u};
#define GP_ROTR(x,n) (((x)>>(n))|((x)<<(32-(n))))
static void gp_sha256_block(uint32_t h[8],const unsigned char* m){
    uint32_t w[64];
    for(int i=0;i<16;++i)
        w[i]=((uint32_t)m[i*4]<<24)|((uint32_t)m[i*4+1]<<16)|
             ((uint32_t)m[i*4+2]<<8)|(uint32_t)m[i*4+3];
    for(int i=16;i<64;++i){
        uint32_t s0=GP_ROTR(w[i-15],7)^GP_ROTR(w[i-15],18)^(w[i-15]>>3);
        uint32_t s1=GP_ROTR(w[i-2],17)^GP_ROTR(w[i-2],19)^(w[i-2]>>10);
        w[i]=w[i-16]+s0+w[i-7]+s1;
    }
    uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
    for(int i=0;i<64;++i){
        uint32_t s1=GP_ROTR(e,6)^GP_ROTR(e,11)^GP_ROTR(e,25);
        uint32_t ch=(e&f)^(~e&g);
        uint32_t t1=hh+s1+ch+gp_sha_k[i]+w[i];
        uint32_t s0=GP_ROTR(a,2)^GP_ROTR(a,13)^GP_ROTR(a,22);
        uint32_t mj=(a&b)^(a&c)^(b&c);
        uint32_t t2=s0+mj;
        hh=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;
    }
    h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=hh;
}
/* Canonical package-file hash (CI #25): SHA-256 over the file bytes
 * with CRLF and lone CR normalized to LF, streamed. Package files
 * are text modules; a Windows checkout (core.autocrlf) rewrites LF
 * to CRLF on disk, and hashing raw bytes made the same installed
 * tree verify on Linux/macOS and fail "package hash mismatch" on
 * Windows. Normalizing line endings makes the recorded hash a
 * property of the module text, identical on every platform, and
 * existing LF manifests/lockfiles keep verifying unchanged.
 * tools/nod3pkg.py file_digest() is the same definition; archive
 * (.nod3pkg zip) hashes stay raw-byte exact there. */
typedef struct {
    uint32_t h[8];
    unsigned char tail[64];
    size_t tail_len;
    uint64_t total;
} GPSha256;
static void gp_sha256_emit(GPSha256* st,unsigned char byte){
    st->tail[st->tail_len++]=byte;
    st->total++;
    if(st->tail_len==64){gp_sha256_block(st->h,st->tail);st->tail_len=0;}
}
/* SHA-256 hex of a file, streamed, line endings canonicalized to LF.
 * 1 ok, 0 unreadable/too large. */
static int gp_sha256_file(const char* path,char out[65]){
    FILE* f=fopen(path,"rb");
    if(!f)return 0;
    GPSha256 st={{0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
                   0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u},
                  {0},0,0};
    unsigned char buf[8192];
    size_t got;
    uint64_t raw_total=0;
    int pending_cr=0;
    while((got=fread(buf,1,sizeof(buf),f))>0){
        raw_total+=got;
        if(raw_total>64u*1024u*1024u){fclose(f);return 0;}
        for(size_t i=0;i<got;++i){
            unsigned char byte=buf[i];
            if(pending_cr){
                gp_sha256_emit(&st,'\n');
                pending_cr=0;
                if(byte=='\n')continue; /* CRLF: one LF emitted */
            }
            if(byte=='\r')pending_cr=1;
            else gp_sha256_emit(&st,byte);
        }
    }
    int bad=ferror(f)!=0;
    fclose(f);
    if(bad)return 0;
    if(pending_cr)gp_sha256_emit(&st,'\n');
    uint64_t bits=st.total*8u;
    st.tail[st.tail_len++]=0x80;
    if(st.tail_len>56){
        while(st.tail_len<64)st.tail[st.tail_len++]=0;
        gp_sha256_block(st.h,st.tail);st.tail_len=0;
    }
    while(st.tail_len<56)st.tail[st.tail_len++]=0;
    for(int i=7;i>=0;--i)st.tail[st.tail_len++]=(unsigned char)(bits>>(i*8));
    gp_sha256_block(st.h,st.tail);
    static const char hex[]="0123456789abcdef";
    for(int i=0;i<8;++i)
        for(int j=0;j<8;++j)
            out[i*8+j]=hex[(st.h[i]>>(28-4*j))&15u];
    out[64]=0;
    return 1;
}
static char* gp_read_small(const char* path,size_t cap){
    FILE* f=fopen(path,"rb");
    if(!f)return NULL;
    char* text=(char*)malloc(cap+1);
    if(!text){fclose(f);return NULL;}
    size_t got=fread(text,1,cap,f);
    int more=fgetc(f)!=EOF;
    fclose(f);
    if(more){free(text);return NULL;}
    text[got]=0;
    return text;
}
/* Find "key" : "value" at/after `from`; value copied when it fits.
 * Returns pointer past the value, or NULL. Minimal JSON scan for the
 * two files this compiler itself anchors on (manifest, lockfile);
 * the installer validates both fully. */
static const char* gp_json_string_after(const char* from,const char* key,
                                        char* out,size_t cap){
    char needle[256];
    if(snprintf(needle,sizeof(needle),"\"%s\"",key)>=(int)sizeof(needle))
        return NULL;
    /* Try every occurrence: "entry": "main.n3" must not shadow the
     * "main.n3": "<hash>" entry in the files map. */
    const char* search=from;
    for(;;){
        const char* at=strstr(search,needle);
        if(!at)return NULL;
        const char* p=at+strlen(needle);
        while(*p==' '||*p=='\t'||*p=='\n'||*p=='\r')++p;
        if(*p==':'){
            ++p;
            while(*p==' '||*p=='\t'||*p=='\n'||*p=='\r')++p;
            if(*p=='"'){
                ++p;
                const char* end=strchr(p,'"');
                if(!end||(size_t)(end-p)>=cap)return NULL;
                memcpy(out,p,(size_t)(end-p));out[end-p]=0;
                return end+1;
            }
        }
        search=at+1;
    }
}
static int gp_is_sha256_hex(const char* s){
    if(strlen(s)!=64)return 0;
    for(int i=0;i<64;++i){
        char c=s[i];
        if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')))return 0;
    }
    return 1;
}
/* Verify one resolved package module. 1 ok (or legacy unhashed with
 * no lockfile), -2 integrity failure. */
static int gp_pkg_verify(const char* pkgdir,const char* name,
                         const char* module,const char* full){
    char actual[65];
    int have_hash=0;
    char manifest_path[GP_MAXPATH];
    if(snprintf(manifest_path,sizeof(manifest_path),
                "%s/nod3-package.json",pkgdir)<(int)sizeof(manifest_path)){
        char* manifest=gp_read_small(manifest_path,65536);
        if(manifest){
            char recorded[80];
            /* Packed manifest: "files": {"main.n3": "<sha256>", ...}.
             * Only a 64-hex value counts as a recorded hash; a source
             * manifest lists bare names and records nothing. */
            const char* files_at=strstr(manifest,"\"files\"");
            if(files_at&&gp_json_string_after(files_at,module,
                                              recorded,sizeof(recorded))&&
               gp_is_sha256_hex(recorded)){
                if(!gp_sha256_file(full,actual))have_hash=0;
                else{
                    have_hash=1;
                    if(strcmp(actual,recorded)){free(manifest);return -2;}
                }
            }else if(files_at&&strchr(files_at,'{')&&
                     !strchr(files_at,'[')){
                /* Hashed manifest that does not list this module. */
                const char* brace=strchr(files_at,'{');
                const char* bracket=strchr(files_at,'[');
                if(brace&&(!bracket||brace<bracket)){
                    free(manifest);return -2;
                }
            }
            free(manifest);
        }
    }
    /* Lockfile anchor: only for the two install layouts, so an
     * unrelated lockfile higher up never governs this package. */
    char lock_path[GP_MAXPATH];
    const char* layout=NULL;
    size_t plen=strlen(pkgdir);
    static const char vendor_tail[]="/vendor/";
    static const char nod3_tail[]="/.nod3/packages/";
    /* pkgdir ends with /<name>; check the component before it. */
    char parent[GP_MAXPATH];
    if(plen>=sizeof(parent))return 1;
    memcpy(parent,pkgdir,plen+1);
    char* cut=strrchr(parent,'/');
    if(!cut)return 1;
    *cut=0; /* .../vendor or .../.nod3/packages */
    size_t parent_len=strlen(parent);
    if(parent_len>=7&&!strcmp(parent+parent_len-7,"/vendor")){
        parent[parent_len-7]=0;layout="vendor";
    }else if(parent_len>=15&&
             !strcmp(parent+parent_len-15,"/.nod3/packages")){
        parent[parent_len-15]=0;layout=".nod3/packages";
    }
    (void)vendor_tail;(void)nod3_tail;
    if(!layout)return 1;
    if(snprintf(lock_path,sizeof(lock_path),"%s/nod3.lock.json",
                parent[0]?parent:".")>=(int)sizeof(lock_path))return 1;
    char* lock=gp_read_small(lock_path,1024*1024);
    if(!lock)return 1; /* no lockfile: manifest hash (if any) governed */
    /* Package section: "name": { ... } in the lockfile. Search for
     * the key, then require a files map inside its section; bound
     * the scan at the next package-ish key is unnecessary because
     * module names end in .n3 and dependency names cannot. */
    char needle[80];
    /* Package keys sit at 4-space indent in the lockfile; a
     * dependency mention of the same name sits deeper and must not
     * be mistaken for the package section. */
    snprintf(needle,sizeof(needle),"\n    \"%s\":",name);
    const char* section=strstr(lock,needle);
    if(!section){free(lock);return -2;} /* installed tree, not in lock */
    char recorded[80];
    if(!gp_json_string_after(section,module,recorded,sizeof(recorded))||
       !gp_is_sha256_hex(recorded)){free(lock);return -2;}
    if(!have_hash&&!gp_sha256_file(full,actual)){free(lock);return -2;}
    int ok=!strcmp(actual,recorded);
    free(lock);
    return ok?1:-2;
}
/* Entry module from <pkgdir>/nod3-package.json: minimal scan for the
 * "entry" string (the installer validates the whole manifest).
 * Returns 1 with entry set, 0 when no manifest/entry (caller uses
 * main.n3), -1 when a manifest entry exists but is unsafe. */
static int gp_pkg_entry(const char* pkgdir,char* entry,size_t cap){
    char manifest[GP_MAXPATH];
    if(snprintf(manifest,sizeof(manifest),"%s/nod3-package.json",pkgdir)
       >=(int)sizeof(manifest))return -1;
    FILE* f=fopen(manifest,"rb");
    if(!f)return 0;
    char* text=(char*)malloc(65537);
    if(!text){fclose(f);return -1;}
    size_t got=fread(text,1,65536,f);
    int more=fgetc(f)!=EOF;
    fclose(f);text[got]=0;
    if(more){free(text);return -1;}
    const char* at=strstr(text,"\"entry\"");
    if(!at){free(text);return 0;}
    at+=7;
    while(*at==' '||*at=='\t'||*at=='\n'||*at=='\r')++at;
    if(*at!=':'){free(text);return -1;}
    ++at;
    while(*at==' '||*at=='\t'||*at=='\n'||*at=='\r')++at;
    if(*at!='"'){free(text);return -1;}
    ++at;
    const char* end=strchr(at,'"');
    if(!end||(size_t)(end-at)>=cap){free(text);return -1;}
    memcpy(entry,at,(size_t)(end-at));entry[end-at]=0;
    free(text);
    return gp_pkg_module_valid(entry)?1:-1;
}
static int gp_pkg_try_dir(const char* pkgdir,const char* name,
                          const char* module,char* full,size_t cap){
    char candidate[GP_MAXPATH],entry[200];
    const char* use=module;
    if(!use){
        int found=gp_pkg_entry(pkgdir,entry,sizeof(entry));
        if(found<0)return -1;
        use=found?entry:"main.n3";
    }
    if(snprintf(candidate,sizeof(candidate),"%s/%s",pkgdir,use)
       >=(int)sizeof(candidate))return 0;
    if(!gp_normalize_lexical(full,cap,candidate))return 0;
    if(!gp_path_is_file(full))return 0;
    return gp_pkg_verify(pkgdir,name,use,full);
}
/* Resolve "pkg:name[/module.n3]" against the importing file's
 * ancestors. Returns 1 on success; 0 not found; -1 unsafe;
 * -2 compile-time hash integrity failure. */
static int gp_resolve_package(const char* importing,const char* rel,
                              char* full,size_t cap){
    char name[65];const char* rest=rel+4; /* skip "pkg:" */
    const char* slash=strchr(rest,'/');
    size_t name_len=slash?(size_t)(slash-rest):strlen(rest);
    if(name_len>=sizeof(name))return -1;
    memcpy(name,rest,name_len);name[name_len]=0;
    if(!gp_pkg_name_valid(name))return -1;
    const char* module=slash?slash+1:NULL;
    if(module&&!gp_pkg_module_valid(module))return -1;
    char dir[GP_MAXPATH];
    const char* last_slash=strrchr(importing,'/');
    const char* last_back=strrchr(importing,'\\');
    if(!last_slash||(last_back&&last_back>last_slash))last_slash=last_back;
    if(last_slash&&(size_t)(last_slash-importing)<sizeof(dir)){
        size_t len=(size_t)(last_slash-importing);
        if(!len)len=1; /* importing file at filesystem root */
        memcpy(dir,importing,len);dir[len]=0;
    }else snprintf(dir,sizeof(dir),".");
    static const char* const roots[]={".nod3/packages","vendor"};
    for(int level=0;level<32;++level){
        for(int r=0;r<2;++r){
            char pkgdir[GP_MAXPATH];
            if(snprintf(pkgdir,sizeof(pkgdir),"%s/%s/%s",dir,roots[r],name)
               >=(int)sizeof(pkgdir))continue;
            int rc=gp_pkg_try_dir(pkgdir,name,module,full,cap);
            if(rc)return rc;
        }
        if(!strcmp(dir,".")||!strcmp(dir,"/"))break;
        char* cut=strrchr(dir,'/');
        char* back=strrchr(dir,'\\');
        if(!cut||(back&&back>cut))cut=back;
        if(!cut)snprintf(dir,sizeof(dir),".");
        else if(cut==dir)dir[1]=0;
        else *cut=0;
    }
    for(int r=0;r<2;++r){
        char pkgdir[GP_MAXPATH];
        if(snprintf(pkgdir,sizeof(pkgdir),"%s/%s",roots[r],name)
           >=(int)sizeof(pkgdir))continue;
        int rc=gp_pkg_try_dir(pkgdir,name,module,full,cap);
        if(rc)return rc;
    }
    const char* env=getenv("NOD3_PACKAGES");
    if(env&&*env){
        char pkgdir[GP_MAXPATH];
        if(snprintf(pkgdir,sizeof(pkgdir),"%s/%s",env,name)
           <(int)sizeof(pkgdir)){
            int rc=gp_pkg_try_dir(pkgdir,name,module,full,cap);
            if(rc)return rc;
        }
    }
    return 0;
}
/* Directory of the running compiler executable, or 0 when the platform
   cannot report it (WASI). Used only as a stdlib lookup root, so a
   failure here degrades to the $NOD3_HOME / cwd fallbacks, never to a
   wrong import: every candidate is still opened and parsed normally. */
static int gp_exe_dir(char* out,size_t cap){
#if defined(_WIN32)
    DWORD n=GetModuleFileNameA(NULL,out,(DWORD)cap);
    if(n==0||n>=(DWORD)cap)return 0;
#elif defined(__linux__)
    ssize_t n=readlink("/proc/self/exe",out,cap-1);
    if(n<=0||(size_t)n>=cap-1)return 0;
    out[n]=0;
#elif defined(__APPLE__)
    uint32_t size=(uint32_t)cap;
    if(_NSGetExecutablePath(out,&size)!=0)return 0;
#else
    (void)out;(void)cap;return 0;
#endif
    char* slash=strrchr(out,'/');
    char* back=strrchr(out,'\\');
    if(!slash||(back&&back>slash))slash=back;
    if(!slash)return 0;
    if(slash==out)slash[1]=0; else *slash=0;
    return 1;
}
/* MATURITA blocco3: import identity is the canonical path of the
 * file actually opened, not the spelling the importer built. The
 * same std module reached from different folder depths
 * (bench/maturita/std/csv.n3 vs bench/maturita/moduli/std/csv.n3,
 * both falling back to the real std/csv.n3) is one module: dedup,
 * cycle detection and diagnostics all use the resolved file. */
static int gp_canonical_path(const char* path,char* out,size_t cap){
#if defined(_WIN32)
    return _fullpath(out,path,cap)!=NULL;
#else
    char resolved[4096];
    if(!realpath(path,resolved))return 0;
    if(strlen(resolved)>=cap)return 0;
    memcpy(out,resolved,strlen(resolved)+1);return 1;
#endif
}
static void gp_import_module(GPParser* p,GPModules* ctx,const char* path,int depth,const char* ns){
    if(depth>=12)gp_fail(p,"import depth exceeded");
    if(strlen(path)>=GP_MAXPATH)gp_fail(p,"module path too long");
    char resolved[GP_MAXPATH];
    gp_copy_checked(p,resolved,sizeof(resolved),path);
    FILE* f=fopen(path,"rb");
    if(!f){
        /* Standard library lookup: import "std/x.n3" resolves, in order,
           relative to the importing file (the fopen above),
           $NOD3_HOME/std/x.n3, relative to the compiler executable
           (<exe>/std, <exe>/../std, <exe>/../../std: covers build/,
           build_general/ and build_general/unified/ layouts), then
           std/, ../std, ../../std, ../../../std relative to the working
           directory. CI #22: the cwd fallback alone failed on Windows
           (temp-dir source, first std import in the regression), so the
           deterministic roots come first and cwd is last. The std
           component is matched with either separator, because the
           importing path is built from the OS-native source path
           (backslashes on Windows) plus the literal "std/x.n3".
           Shared by General and native unified, preserving parity. */
        const char* stdpart=NULL;
        if(!strncmp(path,"std/",4)||!strncmp(path,"std\\",4))stdpart=path-1;
        else{
            const char* fwd=strstr(path,"/std/");
            const char* back=strstr(path,"\\std\\");
            const char* mixed=strstr(path,"\\std/");
            stdpart=fwd;
            if(back&&(!stdpart||back>stdpart))stdpart=back;
            if(mixed&&(!stdpart||mixed>stdpart))stdpart=mixed;
        }
        if(stdpart){
            char candidate[GP_MAXPATH];
            const char* home=getenv("NOD3_HOME");
            if(home&&*home&&snprintf(candidate,sizeof(candidate),"%s/%s",home,stdpart+1)<(int)sizeof(candidate)){
                f=fopen(candidate,"rb");
                if(f)gp_copy_checked(p,resolved,sizeof(resolved),candidate);
            }
            char exedir[GP_MAXPATH];
            if(!f&&gp_exe_dir(exedir,sizeof(exedir))){
                static const char* const exe_ups[]={"","../","../../"};
                for(int u=0;!f&&u<3;++u)
                    if(snprintf(candidate,sizeof(candidate),"%s/%s%s",exedir,exe_ups[u],stdpart+1)<(int)sizeof(candidate)){
                        f=fopen(candidate,"rb");
                        if(f)gp_copy_checked(p,resolved,sizeof(resolved),candidate);
                    }
            }
            static const char* const ups[]={"","../","../../","../../../"};
            for(int u=0;!f&&u<4;++u)
                if(snprintf(candidate,sizeof(candidate),"%s%s",ups[u],stdpart+1)<(int)sizeof(candidate)){
                    f=fopen(candidate,"rb");
                    if(f)gp_copy_checked(p,resolved,sizeof(resolved),candidate);
                }
        }
    }
    if(!f) {char msg[180];snprintf(msg,sizeof(msg),"cannot import source: %.140s",path);gp_fail(p,msg);}
    /* Dedup/cycle on the resolved file identity (see above).
       Preserve GP01's import-once semantics for legacy unqualified
       cycles: only a new namespace identity participates in cycle
       detection. Diagnostics name the file that exists. */
    char identity[1024];
    if(!gp_canonical_path(resolved,identity,sizeof(identity)))
        gp_copy_checked(p,identity,sizeof(identity),resolved);
    for(int i=0;i<p->files;++i)
        if(!strcmp(p->file_identity[i],identity)&&
           !strcmp(p->file_ns[i],ns)){fclose(f);return;}
    for(int i=0;i<p->import_stack_size;++i)
        if(!strcmp(p->import_stack[i],identity)){
            fclose(f);gp_fail(p,"cyclic import");}
    if(p->files>=GP_MAXMOD){fclose(f);
        gp_fail(p,"too many imported modules");}
    if(p->import_stack_size>=12){fclose(f);
        gp_fail(p,"import depth exceeded");}
    int file_id=p->files++;
    gp_copy_checked(p,p->import_stack[p->import_stack_size++],
                    sizeof(p->import_stack[0]),identity);
    gp_copy_checked(p,p->filenames[file_id],sizeof(p->filenames[0]),resolved);
    gp_copy_checked(p,p->file_identity[file_id],
                    sizeof(p->file_identity[0]),identity);
    gp_copy_checked(p,p->file_ns[file_id],sizeof(p->file_ns[0]),ns);
    if(fseek(f,0,SEEK_END)!=0){fclose(f);gp_fail(p,"cannot seek module");}
    long length=ftell(f);if(length<0||length>GP_MAXSOURCE||ctx->total_bytes+(size_t)length>32u*1024u*1024u){fclose(f);gp_fail(p,"module size limit exceeded");}
    ctx->total_bytes+=(size_t)length;
    rewind(f);
    char* content=(char*)gp_track(p,malloc((size_t)length+1));
    size_t got=fread(content,1,(size_t)length,f);fclose(f);
    if(got!=(size_t)length||memchr(content,0,got)){gp_release(p,content);gp_fail(p,"invalid file bytes or embedded NUL");}
    content[got]=0;
    /* AUDIT2-SEC ergonomics: accept a UTF-8 BOM (Windows editors)
     * instead of 'unexpected character' at 1:1. */
    char* text=content;
    if(got>=3&&(unsigned char)text[0]==0xEF&&
       (unsigned char)text[1]==0xBB&&(unsigned char)text[2]==0xBF)
        text+=3;
    GPToken* saved=p->ts;int saved_count=p->size,saved_pos=p->pos,saved_file=p->current_file,saved_cap=p->tok_cap;
    p->ts=NULL;p->size=0;p->pos=0;p->tok_cap=0;p->current_file=file_id;
    gp_tokens(p,text);
    gp_release(p,content);
    GPToken* ts=p->ts;int size=p->size;
    /* Retain only occupied tokens before recursion into child modules. */
    GPToken* compact=(GPToken*)gp_tracked_realloc(p,ts,(size_t)size*sizeof(GPToken));if(compact)ts=compact;
    p->ts=saved;p->size=saved_count;p->pos=saved_pos;p->tok_cap=saved_cap;p->current_file=saved_file;
    int off=0;
    while(off<size-1 && !strcmp(ts[off].s,"import")){
        /* AUDIT2-SEC ergonomics: diagnostics inside this loop (and
         * the recursive import) must point at the import statement
         * in this file, not at a dummy 1:1 token. */
        p->ts=ts;p->size=size;p->pos=off;
        int plain=(off+2<size && ts[off+1].kind==GP_STRING && !strcmp(ts[off+2].s,";"));
        int named=(off+4<size && ts[off+1].kind==GP_STRING && !strcmp(ts[off+2].s,"as") &&
                    ts[off+3].kind==GP_IDENT && !strcmp(ts[off+4].s,";"));
        /* SUPERARE2 sugar: import idiom; == import "std/idiom.n3";
         * (short form always resolves in std/, never a local file). */
        int short_plain=(off+2<size && ts[off+1].kind==GP_IDENT &&
                         !strcmp(ts[off+2].s,";"));
        int short_named=(off+4<size && ts[off+1].kind==GP_IDENT &&
                         !strcmp(ts[off+2].s,"as") &&
                         ts[off+3].kind==GP_IDENT && !strcmp(ts[off+4].s,";"));
        if(short_plain||short_named){plain=short_plain;named=short_named;}
        if(!plain&&!named){
            p->ts=ts;p->size=size;p->pos=off;
            gp_fail(p,"expected import \"file.n3\" [as Alias]; or import stdname;");
        }
        char rel[256];
        if(short_plain||short_named){
            if(gp_reserved(ts[off+1].s)){p->pos=off+1;
                gp_fail(p,"invalid std import name");}
            snprintf(rel,sizeof(rel),"std/%.63s.n3",ts[off+1].s);
        }else{
            const char* literal=ts[off+1].s;size_t n=strlen(literal);
            if(n<6 || n>=256 || literal[0]!='"' || literal[n-1]!='"'){
                p->pos=off+1;gp_fail(p,"invalid import file name");}
            memcpy(rel,literal+1,n-2);rel[n-2]=0;
        }
        char full[GP_MAXPATH];
        if(!strncmp(rel,"pkg:",4)){
            /* M11 package import, resolved by gp_resolve_package. */
            int rc=gp_resolve_package(resolved,rel,full,sizeof(full));
            if(rc<=0){
                p->ts=ts;p->size=size;p->pos=off+1;
                char msg[200];
                snprintf(msg,sizeof(msg),rc==-2
                    ?"package hash mismatch: %.100s (installed tree "
                     "differs from manifest/lockfile; reinstall with "
                     "tools/nod3pkg.py, see docs/PACKAGES.md)"
                    :rc<0
                    ?"unsafe package import: %.140s"
                    :"package not installed: %.140s (see docs/PACKAGES.md)",rel);
                gp_fail(p,msg);
            }
        }else{
            if(rel[0]=='.' || strchr(rel,'\\') || strchr(rel,':') || rel[0]=='/' ||
               strstr(rel,"..") || strstr(rel,"//") || strcmp(rel+strlen(rel)-3,".n3")){
                p->pos=off+1;gp_fail(p,"unsafe import path");}
            for(const char* x=rel;*x;++x)if(!gp_ident_continue((unsigned char)*x)&&*x!='/'&&*x!='.'&&*x!='-'){
                p->pos=off+1;gp_fail(p,"invalid import path");}
            const char* slash=strrchr(resolved,'/'),*back=strrchr(resolved,'\\');
            if(!slash || (back && back>slash))slash=back;
            size_t prefix=slash?(size_t)(slash-resolved)+1:0;
            if(prefix+strlen(rel)>=GP_MAXPATH)gp_fail(p,"import path too long");
            memcpy(full,resolved,prefix);gp_copy_checked(p,full+prefix,sizeof(full)-prefix,rel);
        }
        const char* child_ns=ns;char qualified_ns[64];
        if(named){
            const char* alias=ts[off+3].s;
            if(gp_reserved(alias)||gp_builtin(alias)){p->pos=off+3;
                gp_fail(p,"reserved import alias");}
            if(p->alias_count>=GP_MAXMOD*4)gp_fail(p,"too many module aliases");
            for(int a=0;a<p->alias_count;++a)if(p->aliases[a].owner_file==file_id &&
                !strcmp(p->aliases[a].alias,alias))gp_fail(p,"duplicate import alias");
            int written=snprintf(qualified_ns,sizeof(qualified_ns),"%s%s%s",
                ns,ns[0]?"__":"",alias);
            if(written<0 || (size_t)written>=sizeof(qualified_ns))
                gp_fail(p,"import namespace too long");
            GPImportAlias* target=&p->aliases[p->alias_count++];
            target->owner_file=file_id;
            gp_copy_checked(p,target->alias,sizeof(target->alias),alias);
            gp_copy_checked(p,target->target_ns,sizeof(target->target_ns),qualified_ns);
            child_ns=qualified_ns;
        }
        gp_import_module(p,ctx,full,depth+1,child_ns);
        off+=named?5:3;
    }
    if(ctx->count+(size-off-1)>=GP_MAXTOK)gp_fail(p,"too many tokens across imports");
    while(ctx->count+(size-off-1)+1>ctx->cap){
        int cap=ctx->cap?(ctx->cap<1024?ctx->cap*2:ctx->cap+ctx->cap/2):256;
        GPToken* next=(GPToken*)realloc(ctx->all,(size_t)cap*sizeof(GPToken));
        if(!next)gp_fail(p,"out of memory growing module tokens");
        ctx->all=next;ctx->cap=cap;}
    for(int i=off;i<size-1;++i)ctx->all[ctx->count++]=ts[i];
    /* Restore the caller's token context: the import loop pointed
     * p->ts at this module for diagnostics, and ts is freed next. */
    p->ts=saved;p->size=saved_count;p->pos=saved_pos;
    p->tok_cap=saved_cap;p->current_file=saved_file;
    gp_release(p,ts);
    p->import_stack_size--;
}
/* Namespaced imports are represented by compiler-local names rather than
 * a second runtime. The original unqualified-import behavior remains intact. */
typedef struct {char ns[64],name[64],mangled[64];} GPNamespaceSymbol;
/* SUPERARE2 blocco2 sugar: shared token desugaring, same point as
 * closures (gp_rewrite_namespaces), so General C11 and PE64 IR79
 * consume identical core tokens. No new builtin, no new runtime:
 *   [a, b]        -> list(a, b)          ([] -> list())
 *   for x in xs { body }
 *                 -> { let __forN_s=(xs); var __forN_i=-1;
 *                      while (__forN_i+1 < len(__forN_s)) {
 *                        __forN_i=__forN_i+1; var x=__forN_s[__forN_i];
 *                        body } }
 *                    (increment before body: continue advances,
 *                     break/return unchanged, len re-read each
 *                     iteration like the while idiom; xs must be a
 *                     list, use chars(s) for string bytes)
 *   {"k": v}      -> __maplit_N(v) + synthetic fn (string keys)
 *   x += e;       -> x = x + (e);   (also -= *= /= %=, r.f op= e,
 *                    a[i] op= e with i a single ident/number/string
 *                    token -> set(a,i,get(a,i) op (e)))
 *   a[i] = v;     -> set(a,(i),(v));  (also m[k]=v, a[i][j]=v ->
 *                    set(a[i],(j),(v)); statement only, container,
 *                    index and value each evaluated once, in order)
 *   for i, x in xs { body }   list: i=index, x=element (len re-read
 *   for k, v in m { body }    map: k=key, v=get(m,k), keys snapshot
 *                    at loop start, values read live; one form, the
 *                    runtime type of the iterable decides)
 *   let x = expr?; / return expr?; / x = expr?; / expr?;
 *                 -> result propagation (blocco A2, below)
 *   if cond { } / while cond { } / else if cond { }
 *                 -> if (cond) { } (parentheses optional; the
 *                    parenthesized form is the core, so both
 *                    spellings emit identical core tokens and the
 *                    count-loop/bounds proofs see the same shape)
 * Sugar statements tick the agent ops budget as their desugaring. */
typedef struct { GPToken* ts; int n, cap; } GPSugarBuf;
typedef struct { GPParser* p; GPSugarBuf out, synth; int serial, map_serial; } GPSugar;
static void gp_sugar_push(GPSugar* g, GPToken tok){
    if(g->out.n>=GP_MAXTOK)gp_fail(g->p,"too many tokens after sugar desugaring");
    if(g->out.n>=g->out.cap){
        int cap=g->out.cap?(g->out.cap<1024?g->out.cap*2:g->out.cap+g->out.cap/2):64;
        GPToken* next=(GPToken*)gp_tracked_realloc(g->p,g->out.ts,
            (size_t)cap*sizeof(GPToken));
        if(!next)gp_fail(g->p,"out of memory in sugar desugaring");
        g->out.ts=next;g->out.cap=cap;
    }
    g->out.ts[g->out.n++]=tok;
}
static void gp_sugar_emit(GPSugar* g,const GPToken* tmpl,const char* s,int kind){
    GPToken tok=*tmpl;gp_token_set(g->p,&tok,s);tok.kind=kind;
    tok.synthetic=1;tok.local_call=0;
    gp_sugar_push(g,tok);
}
static void gp_sugar_synth_push(GPSugar* g, GPToken tok){
    if(g->synth.n>=g->synth.cap){
        int cap=g->synth.cap?(g->synth.cap<1024?g->synth.cap*2:g->synth.cap+g->synth.cap/2):16;
        GPToken* next=(GPToken*)gp_tracked_realloc(g->p,g->synth.ts,
            (size_t)cap*sizeof(GPToken));
        if(!next)gp_fail(g->p,"out of memory in sugar desugaring");
        g->synth.ts=next;g->synth.cap=cap;
    }
    g->synth.ts[g->synth.n++]=tok;
}
static void gp_sugar_synth(GPSugar* g,const GPToken* tmpl,const char* s,int kind){
    GPToken tok=*tmpl;gp_token_set(g->p,&tok,s);tok.kind=kind;
    tok.synthetic=1;tok.local_call=0;
    gp_sugar_synth_push(g,tok);
}
static int gp_sugar_is(GPSugar* g,int pos,int end,const char* s){
    return pos<end&&!strcmp(g->p->ts[pos].s,s);
}
/* Index of the closer matching the opener at pos, or -1. */
static int gp_sugar_match(GPSugar* g,int pos,int end){
    const char* open=g->p->ts[pos].s;
    const char* close=!strcmp(open,"[")?"]":!strcmp(open,"{")?"}":")";
    int depth=0;
    for(int i=pos;i<end;++i){
        const char* s=g->p->ts[i].s;
        if(!strcmp(s,open))depth++;
        else if(!strcmp(s,close)){depth--;if(!depth)return i;}
    }
    return -1;
}
static void gp_sugar_range(GPSugar* g,int begin,int end,int depth);
static int gp_sugar_stmt_start(GPSugar* g){
    if(!g->out.n)return 1;
    const char* s=g->out.ts[g->out.n-1].s;
    return !strcmp(s,";")||!strcmp(s,"{")||!strcmp(s,"}");
}
static const char* gp_sugar_compound_op(const char* s){
    if(!strcmp(s,"+="))return "+";
    if(!strcmp(s,"-="))return "-";
    if(!strcmp(s,"*="))return "*";
    if(!strcmp(s,"/="))return "/";
    if(!strcmp(s,"%="))return "%";
    return NULL;
}
/* End (index of ';') of a compound-assign RHS starting at pos. */
static int gp_sugar_rhs_end(GPSugar* g,int pos,int end){
    int depth=0;
    for(int i=pos;i<end;++i){
        const char* s=g->p->ts[i].s;
        if(!strcmp(s,"(")||!strcmp(s,"[")||!strcmp(s,"{"))depth++;
        else if(!strcmp(s,")")||!strcmp(s,"]")||!strcmp(s,"}")){
            if(!depth)return -1;
            depth--;
        }
        else if(!strcmp(s,";")&&!depth)return i;
    }
    return -1;
}
/* Blocco A2: result propagation '?', statement forms only:
 *   let x [: t] = expr?;   var x = expr?;   x = expr?;
 *   return expr?;          expr?;
 * desugar to
 *   let __forN_q = (expr);
 *   if (type(__forN_q) != "map" or
 *       type(__forN_q["ok"]) != "bool") {
 *       assert(false, "? requires result map"); }
 *   if (not __forN_q["ok"]) { return __forN_q; }
 *   let x [: t] = __forN_q["value"];   (etc.)
 * The error map is returned unaltered (same map, like ok_then);
 * a non-result operand is a defined runtime error, never a
 * silent nil. '?' anywhere else (call argument, binary operand,
 * index/field/compound assignment target) is a compile error
 * with a hint: evaluation order there could not be preserved
 * by a token desugaring. The enclosing function must return a
 * result map (or any): returning the error map from an int
 * function is the usual return type mismatch. Inside a lambda,
 * '?' returns from the lambda. */
static void gp_sugar_emit_seq(GPSugar* g,const GPToken* tmpl,
                              const char* const* toks){
    for(int i=0;toks[i];++i){
        const char* s=toks[i];
        int kind=s[0]=='"'?GP_STRING:
            (gp_ident_start((unsigned char)s[0])?GP_IDENT:GP_PUNCT);
        gp_sugar_emit(g,tmpl,s,kind);
    }
}
static void gp_sugar_result_guard(GPSugar* g,const GPToken* tmpl,
                                  const char* q){
    const char* seq1[]={"if","(","type","(",NULL};
    const char* seq2[]={")","!=","\"map\"","or","type","(",NULL};
    const char* seq3[]={"[","\"ok\"","]",")","!=","\"bool\"",")","{",
        "assert","(","false",",","\"? requires result map\"",")",";",
        "}","if","(","not",NULL};
    const char* seq4[]={"[","\"ok\"","]",")","{","return",NULL};
    const char* seq5[]={";","}",NULL};
    gp_sugar_emit_seq(g,tmpl,seq1);
    gp_sugar_emit(g,tmpl,q,GP_IDENT);
    gp_sugar_emit_seq(g,tmpl,seq2);
    gp_sugar_emit(g,tmpl,q,GP_IDENT);
    gp_sugar_emit_seq(g,tmpl,seq3);
    gp_sugar_emit(g,tmpl,q,GP_IDENT);
    gp_sugar_emit_seq(g,tmpl,seq4);
    gp_sugar_emit(g,tmpl,q,GP_IDENT);
    gp_sugar_emit_seq(g,tmpl,seq5);
}

/* Bare if/while condition: find the body '{' of
 *   if cond { ... }   while cond { ... }   else if cond { ... }
 * starting at the keyword token kw, or return -1 for the core
 * parenthesized form if (cond) { ... } (left untouched). The
 * condition is everything up to the first '{' at bracket depth 0
 * that cannot start a map literal or a lambda body:
 *   - '{' after an operator (==, and, not, +, =, ...) or as the
 *     whole condition when map-shaped ({} or {"k": v}) is a map
 *     literal and is skipped whole; records have no literal form
 *     (ctor Player(...)), so {name: v} is a defined error, never
 *     a silent record;
 *   - fn(params) [-> type] { ... } in the condition is a lambda
 *     and is skipped whole (a lambda inside call parens is at
 *     depth > 0 anyway);
 *   - a leading '(' is the core form only when its match is
 *     followed by '{'; if (a) or (b) { } is a bare condition
 *     whose first operand is parenthesized.
 * Defined errors (never a guess): empty condition, ';'/'}'/'else'
 * or end of input before the body (no single-statement body),
 * assignment/compound-assignment in the condition, a statement
 * keyword inside the condition, unterminated map/lambda/'('. */
static int gp_sugar_cond_body(GPSugar* g,int kw,int end){
    GPParser* p=g->p;
    const char* word=p->ts[kw].s;
    char msg[320];
    if(kw+1<end&&!strcmp(p->ts[kw+1].s,"(")){
        int close=gp_sugar_match(g,kw+1,end);
        if(close<0){p->pos=kw+1;
            snprintf(msg,sizeof(msg),
                "unterminated '(' in '%.8s' condition",word);
            gp_fail(p,msg);}
        if(close+1<end&&!strcmp(p->ts[close+1].s,"{"))return -1;
    }
    int depth=0;
    for(int j=kw+1;j<end;++j){
        const char* s=p->ts[j].s;
        if(depth>0){
            if(!strcmp(s,"(")||!strcmp(s,"[")||!strcmp(s,"{"))depth++;
            else if(!strcmp(s,")")||!strcmp(s,"]")||!strcmp(s,"}"))depth--;
            continue;
        }
        if(!strcmp(s,"fn")&&j+1<end&&!strcmp(p->ts[j+1].s,"(")){
            int close=gp_sugar_match(g,j+1,end);
            if(close<0){p->pos=j;
                gp_fail(p,"unterminated lambda parameters in condition");}
            int k=close+1;
            if(k+1<end&&!strcmp(p->ts[k].s,"->"))k+=2;
            if(k>=end||strcmp(p->ts[k].s,"{")){p->pos=j;
                gp_fail(p,"lambda in condition expects a '{' body");}
            int bclose=gp_sugar_match(g,k,end);
            if(bclose<0){p->pos=k;
                gp_fail(p,"unterminated lambda body in condition");}
            j=bclose;continue;
        }
        if(!strcmp(s,"{")){
            const char* prev=j>kw+1?p->ts[j-1].s:word;
            int maplit=!strcmp(prev,"=")||!strcmp(prev,"==")||
                !strcmp(prev,"!=")||!strcmp(prev,"<")||!strcmp(prev,">")||
                !strcmp(prev,"<=")||!strcmp(prev,">=")||
                !strcmp(prev,"and")||!strcmp(prev,"or")||
                !strcmp(prev,"not")||!strcmp(prev,"!")||
                !strcmp(prev,"+")||!strcmp(prev,"-")||!strcmp(prev,"*")||
                !strcmp(prev,"/")||!strcmp(prev,"%")||
                !strcmp(prev,"&&")||!strcmp(prev,"||");
            if(j==kw+1){
                if(j+1<end&&!strcmp(p->ts[j+1].s,"}"))maplit=1;
                else if(j+2<end&&p->ts[j+1].kind==GP_STRING&&
                        !strcmp(p->ts[j+2].s,":"))maplit=1;
                else if(j+2<end&&p->ts[j+1].kind==GP_IDENT&&
                        !strcmp(p->ts[j+2].s,":")){
                    p->pos=j;
                    snprintf(msg,sizeof(msg),
                        "no record literal in '%.8s' condition: construct "
                        "records with Type(...) and maps with "
                        "{\"key\": value} repair:{\"action\":\"hint\","
                        "\"text\":\"if cond { ... }\"}",word);
                    gp_fail(p,msg);
                }else{p->pos=j;
                    snprintf(msg,sizeof(msg),
                        "'%.8s' expects a condition before '{' "
                        "repair:{\"action\":\"hint\",\"text\":"
                        "\"%.8s cond { ... } or %.8s (cond) { ... }\"}",
                        word,word,word);
                    gp_fail(p,msg);}
            }
            if(maplit){
                int close=gp_sugar_match(g,j,end);
                if(close<0){p->pos=j;
                    gp_fail(p,"unterminated map literal in condition");}
                j=close;continue;
            }
            return j;
        }
        if(!strcmp(s,"(")||!strcmp(s,"[")){depth++;continue;}
        if(!strcmp(s,")")||!strcmp(s,"]")||!strcmp(s,"}")||
           !strcmp(s,";")||!strcmp(s,"else")){
            p->pos=j;
            snprintf(msg,sizeof(msg),
                "'%.8s' expects a '{' body after its condition "
                "(no single-statement body) repair:{\"action\":"
                "\"hint\",\"text\":\"%.8s cond { ... }\"}",word,word);
            gp_fail(p,msg);
        }
        if(!strcmp(s,"=")||gp_sugar_compound_op(s)){
            p->pos=j;
            snprintf(msg,sizeof(msg),
                "assignment is not a '%.8s' condition repair:"
                "{\"action\":\"hint\",\"text\":\"use '==' to compare\"}",
                word);
            gp_fail(p,msg);
        }
        if(!strcmp(s,"if")||!strcmp(s,"while")||!strcmp(s,"for")||
           !strcmp(s,"let")||!strcmp(s,"var")||!strcmp(s,"return")||
           !strcmp(s,"break")||!strcmp(s,"continue")){
            /* 'type' is NOT here: type(x) is a builtin call and a
             * common condition (if type(v) == "map" { }). */
            p->pos=j;
            snprintf(msg,sizeof(msg),
                "expected a condition expression in '%.8s', not '%.8s'",
                word,s);
            gp_fail(p,msg);
        }
    }
    p->pos=kw;
    snprintf(msg,sizeof(msg),
        "'%.8s' expects a '{' body after its condition "
        "(no single-statement body) repair:{\"action\":\"hint\","
        "\"text\":\"%.8s cond { ... }\"}",word,word);
    gp_fail(p,msg);
    return -1;
}

static void gp_sugar_range(GPSugar* g,int begin,int end,int depth){
    GPParser* p=g->p;
    if(depth>GP_MAXDEPTH){p->pos=begin<end?begin:0;
        gp_fail(p,"sugar nesting limit");}
    int i=begin;
    while(i<end){
        GPToken* t=&p->ts[i];
        /* result propagation expr?; (blocco A2, see above) */
        if(!strcmp(t->s,"?")){
            p->pos=i;
            gp_fail(p,"'?' propagates a result only as a whole "
                "statement right-hand side repair:{\"action\":"
                "\"hint\",\"text\":\"let x = expr?; or return "
                "expr?;\"}");
        }
        if(gp_sugar_stmt_start(g)){
            int semi=-1,d=0;
            for(int j=i;j<end;++j){
                const char* s=p->ts[j].s;
                if(!strcmp(s,"(")||!strcmp(s,"["))d++;
                else if(!strcmp(s,")")||!strcmp(s,"]")){
                    if(!d)break;
                    d--;
                }else if(!strcmp(s,"{")){
                    if(!d){
                        const char* prev=j>i?p->ts[j-1].s:"";
                        int maplit=!strcmp(prev,"=")||
                            !strcmp(prev,"(")||!strcmp(prev,",")||
                            !strcmp(prev,"[")||!strcmp(prev,":")||
                            !strcmp(prev,"return")||!strcmp(prev,"+")||
                            !strcmp(prev,"-")||!strcmp(prev,"*")||
                            !strcmp(prev,"/")||!strcmp(prev,"%")||
                            !strcmp(prev,"==")||!strcmp(prev,"!=")||
                            !strcmp(prev,"<")||!strcmp(prev,">")||
                            !strcmp(prev,"<=")||!strcmp(prev,">=")||
                            !strcmp(prev,"and")||!strcmp(prev,"or")||
                            !strcmp(prev,"not")||!strcmp(prev,"!");
                        if(!maplit)break;
                    }
                    d++;
                }else if(!strcmp(s,"}")){
                    if(!d)break;
                    d--;
                }else if(!strcmp(s,";")&&!d){semi=j;break;}
            }
            if(semi>i+1&&!strcmp(p->ts[semi-1].s,"?")){
                int head_end=-1,rhs_begin=-1,form=0;
                /* form: 1 let/var, 2 return, 3 assign, 4 bare */
                if((!strcmp(t->s,"let")||!strcmp(t->s,"var"))&&
                   i+2<semi&&p->ts[i+1].kind==GP_IDENT){
                    int eq=i+2;
                    if(!strcmp(p->ts[eq].s,":")&&eq+2<semi&&
                       p->ts[eq+1].kind==GP_IDENT)eq+=2;
                    if(eq<semi-1&&!strcmp(p->ts[eq].s,"=")){
                        form=1;head_end=eq;rhs_begin=eq+1;
                    }
                }else if(!strcmp(t->s,"return")&&i+1<semi-1){
                    form=2;rhs_begin=i+1;
                }else if(t->kind==GP_IDENT&&!gp_reserved(t->s)&&
                         i+2<semi&&!strcmp(p->ts[i+1].s,"=")){
                    form=3;rhs_begin=i+2;
                }else if(strcmp(t->s,"if")&&strcmp(t->s,"while")&&
                         strcmp(t->s,"for")&&strcmp(t->s,"else")&&
                         strcmp(t->s,"fn")&&strcmp(t->s,"type")&&
                         strcmp(t->s,"break")&&
                         strcmp(t->s,"continue")){
                    int bad=0,dd=0;
                    for(int j=i;j<semi-1&&!bad;++j){
                        const char* s=p->ts[j].s;
                        if(!strcmp(s,"(")||!strcmp(s,"[")||
                           !strcmp(s,"{"))dd++;
                        else if(!strcmp(s,")")||!strcmp(s,"]")||
                                !strcmp(s,"}"))dd--;
                        else if(!dd&&(!strcmp(s,"=")||
                                 gp_sugar_compound_op(s)))bad=1;
                    }
                    if(!bad){form=4;rhs_begin=i;}
                }
                if(form&&rhs_begin<semi-1){
                    char q[64];
                    snprintf(q,sizeof(q),"__for%d_q",g->serial++);
                    gp_sugar_emit(g,t,"let",GP_IDENT);
                    gp_sugar_emit(g,t,q,GP_IDENT);
                    gp_sugar_emit(g,t,"=",GP_PUNCT);
                    gp_sugar_emit(g,t,"(",GP_PUNCT);
                    gp_sugar_range(g,rhs_begin,semi-1,depth+1);
                    gp_sugar_emit(g,t,")",GP_PUNCT);
                    gp_sugar_emit(g,t,";",GP_PUNCT);
                    gp_sugar_result_guard(g,t,q);
                    if(form==1){
                        for(int j=i;j<=head_end;++j)
                            gp_sugar_push(g,p->ts[j]);
                    }else if(form==2){
                        gp_sugar_emit(g,t,"return",GP_IDENT);
                    }else if(form==3){
                        gp_sugar_push(g,p->ts[i]);
                        gp_sugar_emit(g,t,"=",GP_PUNCT);
                    }
                    gp_sugar_emit(g,t,q,GP_IDENT);
                    gp_sugar_emit(g,t,"[",GP_PUNCT);
                    gp_sugar_emit(g,t,"\"value\"",GP_STRING);
                    gp_sugar_emit(g,t,"]",GP_PUNCT);
                    gp_sugar_emit(g,t,";",GP_PUNCT);
                    i=semi+1;continue;
                }
            }
        }
        /* bare if/while: if cond { } -> if (cond) { } (see
         * gp_sugar_cond_body). Statement position only, plus the
         * 'else if' chain; the body brace and its contents are
         * then processed by this same loop. */
        if((!strcmp(t->s,"if")||!strcmp(t->s,"while"))&&
           (gp_sugar_stmt_start(g)||
            (!strcmp(t->s,"if")&&g->out.n&&
             !strcmp(g->out.ts[g->out.n-1].s,"else")))){
            int body=gp_sugar_cond_body(g,i,end);
            if(body>0){
                gp_sugar_push(g,*t);
                gp_sugar_emit(g,&p->ts[i+1],"(",GP_PUNCT);
                gp_sugar_range(g,i+1,body,depth+1);
                gp_sugar_emit(g,&p->ts[body],")",GP_PUNCT);
                i=body;continue;
            }
        }
        /* for x in xs { body } / for a, b in xs { body } */
        if(!strcmp(t->s,"for")&&gp_sugar_stmt_start(g)){
            int pair=i+4<end&&!strcmp(p->ts[i+2].s,",");
            int in_at=pair?i+4:i+2;
            if(i+3>=end||p->ts[i+1].kind!=GP_IDENT||
               (gp_reserved(p->ts[i+1].s)&&!gp_builtin(p->ts[i+1].s))||
               (pair&&(p->ts[i+3].kind!=GP_IDENT||
                       (gp_reserved(p->ts[i+3].s)&&
                        !gp_builtin(p->ts[i+3].s))))||
               in_at>=end||strcmp(p->ts[in_at].s,"in")){
                p->pos=i;
                gp_fail(p,"expected 'for x in xs { ... }' repair:"
                    "{\"action\":\"hint\",\"text\":"
                    "\"for x in xs { ... } or for i, x in xs { ... }\"}");
            }
            if(pair&&!strcmp(p->ts[i+1].s,p->ts[i+3].s)){
                p->pos=i+3;
                gp_fail(p,"for pair variables must differ");
            }
            char varname[64];gp_copy_checked(p,varname,sizeof(varname),p->ts[i+1].s);
            char varname2[64]="";
            if(pair)gp_copy_checked(p,varname2,sizeof(varname2),p->ts[i+3].s);
            int iter_at=in_at+1;
            int d=0,body=-1;
            for(int j=iter_at;j<end;++j){
                const char* s=p->ts[j].s;
                if(!strcmp(s,"{")&&!d&&j==iter_at){
                    int mclose=gp_sugar_match(g,j,end);
                    if(mclose<0)break;
                    j=mclose;continue; /* map-literal iterable */
                }
                if(!strcmp(s,"(")||!strcmp(s,"["))d++;
                else if(!strcmp(s,")")||!strcmp(s,"]")){if(!d)break;d--;}
                else if(!strcmp(s,"{")&&!d){body=j;break;}
                else if(!strcmp(s,";")&&!d)break;
            }
            if(body<0||body==iter_at){p->pos=i;
                gp_fail(p,"for expects an iterable and a { } body");}
            int close=gp_sugar_match(g,body,end);
            if(close<0){p->pos=body;gp_fail(p,"unterminated for body");}
            /* AUDIT2-SEC ergonomics: a literal non-list iterable was a
             * cryptic runtime error ('expected a string' for a map).
             * The literal case is decidable here; variables keep the
             * runtime check (type unknown at this pass). */
            if(!pair&&iter_at<body){
                const char* it=p->ts[iter_at].s;
                if(!strcmp(it,"{")){p->pos=iter_at;
                    gp_fail(p,"for x in <map> does not iterate keys "
                        "repair:{\"action\":\"hint\",\"text\":"
                        "\"use for k, v in m { ... }\"}");}
                if(p->ts[iter_at].kind==GP_STRING){p->pos=iter_at;
                    gp_fail(p,"for x in <str> does not iterate "
                        "characters repair:{\"action\":\"hint\","
                        "\"text\":\"import idiom; for c in chars(s) "
                        "{ ... }\"}");}
                if(p->ts[iter_at].kind==GP_NUMBER){p->pos=iter_at;
                    gp_fail(p,"for x in <num> is not iterable "
                        "repair:{\"action\":\"hint\",\"text\":"
                        "\"use for i in range(0, n) { ... }\"}");}
            }
            char seq[64],idx[64],keysname[64],flagname[64];
            snprintf(seq,sizeof(seq),"__for%d_s",g->serial);
            snprintf(idx,sizeof(idx),"__for%d_i",g->serial);
            snprintf(keysname,sizeof(keysname),"__for%d_k",g->serial);
            snprintf(flagname,sizeof(flagname),"__for%d_m",g->serial);
            g->serial++;
            gp_sugar_emit(g,t,"{",GP_PUNCT);
            gp_sugar_emit(g,t,"let",GP_IDENT);
            gp_sugar_emit(g,t,seq,GP_IDENT);
            gp_sugar_emit(g,t,"=",GP_PUNCT);
            gp_sugar_emit(g,t,"(",GP_PUNCT);
            gp_sugar_range(g,iter_at,body,depth+1);
            gp_sugar_emit(g,t,")",GP_PUNCT);
            gp_sugar_emit(g,t,";",GP_PUNCT);
            gp_sugar_emit(g,t,"var",GP_IDENT);
            gp_sugar_emit(g,t,idx,GP_IDENT);
            gp_sugar_emit(g,t,"=",GP_PUNCT);
            gp_sugar_emit(g,t,"-",GP_PUNCT);
            gp_sugar_emit(g,t,"1",GP_NUMBER);
            gp_sugar_emit(g,t,";",GP_PUNCT);
            if(pair){
                /* var __k=nil; var __m=false;
                 * if(type(__s)=="map"){__m=true;__k=keys(__s);}
                 * else{__k=__s;}  (list: __k aliases __s, len is
                 * re-read; map: __k is the keys snapshot) */
                gp_sugar_emit(g,t,"var",GP_IDENT);
                gp_sugar_emit(g,t,keysname,GP_IDENT);
                gp_sugar_emit(g,t,"=",GP_PUNCT);
                gp_sugar_emit(g,t,"nil",GP_IDENT);
                gp_sugar_emit(g,t,";",GP_PUNCT);
                gp_sugar_emit(g,t,"var",GP_IDENT);
                gp_sugar_emit(g,t,flagname,GP_IDENT);
                gp_sugar_emit(g,t,"=",GP_PUNCT);
                gp_sugar_emit(g,t,"false",GP_IDENT);
                gp_sugar_emit(g,t,";",GP_PUNCT);
                gp_sugar_emit(g,t,"if",GP_IDENT);
                gp_sugar_emit(g,t,"(",GP_PUNCT);
                gp_sugar_emit(g,t,"type",GP_IDENT);
                gp_sugar_emit(g,t,"(",GP_PUNCT);
                gp_sugar_emit(g,t,seq,GP_IDENT);
                gp_sugar_emit(g,t,")",GP_PUNCT);
                gp_sugar_emit(g,t,"==",GP_PUNCT);
                gp_sugar_emit(g,t,"\"map\"",GP_STRING);
                gp_sugar_emit(g,t,")",GP_PUNCT);
                gp_sugar_emit(g,t,"{",GP_PUNCT);
                gp_sugar_emit(g,t,flagname,GP_IDENT);
                gp_sugar_emit(g,t,"=",GP_PUNCT);
                gp_sugar_emit(g,t,"true",GP_IDENT);
                gp_sugar_emit(g,t,";",GP_PUNCT);
                gp_sugar_emit(g,t,keysname,GP_IDENT);
                gp_sugar_emit(g,t,"=",GP_PUNCT);
                gp_sugar_emit(g,t,"keys",GP_IDENT);
                gp_sugar_emit(g,t,"(",GP_PUNCT);
                gp_sugar_emit(g,t,seq,GP_IDENT);
                gp_sugar_emit(g,t,")",GP_PUNCT);
                gp_sugar_emit(g,t,";",GP_PUNCT);
                gp_sugar_emit(g,t,"}",GP_PUNCT);
                gp_sugar_emit(g,t,"else",GP_IDENT);
                gp_sugar_emit(g,t,"{",GP_PUNCT);
                gp_sugar_emit(g,t,keysname,GP_IDENT);
                gp_sugar_emit(g,t,"=",GP_PUNCT);
                gp_sugar_emit(g,t,seq,GP_IDENT);
                gp_sugar_emit(g,t,";",GP_PUNCT);
                gp_sugar_emit(g,t,"}",GP_PUNCT);
            }
            gp_sugar_emit(g,t,"while",GP_IDENT);
            gp_sugar_emit(g,t,"(",GP_PUNCT);
            gp_sugar_emit(g,t,idx,GP_IDENT);
            gp_sugar_emit(g,t,"+",GP_PUNCT);
            gp_sugar_emit(g,t,"1",GP_NUMBER);
            gp_sugar_emit(g,t,"<",GP_PUNCT);
            gp_sugar_emit(g,t,"len",GP_IDENT);
            gp_sugar_emit(g,t,"(",GP_PUNCT);
            gp_sugar_emit(g,t,pair?keysname:seq,GP_IDENT);
            gp_sugar_emit(g,t,")",GP_PUNCT);
            gp_sugar_emit(g,t,")",GP_PUNCT);
            gp_sugar_emit(g,t,"{",GP_PUNCT);
            gp_sugar_emit(g,t,idx,GP_IDENT);
            gp_sugar_emit(g,t,"=",GP_PUNCT);
            gp_sugar_emit(g,t,idx,GP_IDENT);
            gp_sugar_emit(g,t,"+",GP_PUNCT);
            gp_sugar_emit(g,t,"1",GP_NUMBER);
            gp_sugar_emit(g,t,";",GP_PUNCT);
            if(pair){
                /* var a=nil; var b=nil;
                 * if(__m){a=__k[__i];b=get(__s,a);}
                 * else{a=__i;b=__s[__i];} */
                gp_sugar_emit(g,t,"var",GP_IDENT);
                gp_sugar_push(g,p->ts[i+1]);
                gp_sugar_emit(g,t,"=",GP_PUNCT);
                gp_sugar_emit(g,t,"nil",GP_IDENT);
                gp_sugar_emit(g,t,";",GP_PUNCT);
                gp_sugar_emit(g,t,"var",GP_IDENT);
                gp_sugar_push(g,p->ts[i+3]);
                gp_sugar_emit(g,t,"=",GP_PUNCT);
                gp_sugar_emit(g,t,"nil",GP_IDENT);
                gp_sugar_emit(g,t,";",GP_PUNCT);
                gp_sugar_emit(g,t,"if",GP_IDENT);
                gp_sugar_emit(g,t,"(",GP_PUNCT);
                gp_sugar_emit(g,t,flagname,GP_IDENT);
                gp_sugar_emit(g,t,")",GP_PUNCT);
                gp_sugar_emit(g,t,"{",GP_PUNCT);
                gp_sugar_push(g,p->ts[i+1]);
                gp_sugar_emit(g,t,"=",GP_PUNCT);
                gp_sugar_emit(g,t,keysname,GP_IDENT);
                gp_sugar_emit(g,t,"[",GP_PUNCT);
                gp_sugar_emit(g,t,idx,GP_IDENT);
                gp_sugar_emit(g,t,"]",GP_PUNCT);
                gp_sugar_emit(g,t,";",GP_PUNCT);
                gp_sugar_push(g,p->ts[i+3]);
                gp_sugar_emit(g,t,"=",GP_PUNCT);
                gp_sugar_emit(g,t,"get",GP_IDENT);
                gp_sugar_emit(g,t,"(",GP_PUNCT);
                gp_sugar_emit(g,t,seq,GP_IDENT);
                gp_sugar_emit(g,t,",",GP_PUNCT);
                gp_sugar_push(g,p->ts[i+1]);
                gp_sugar_emit(g,t,")",GP_PUNCT);
                gp_sugar_emit(g,t,";",GP_PUNCT);
                gp_sugar_emit(g,t,"}",GP_PUNCT);
                gp_sugar_emit(g,t,"else",GP_IDENT);
                gp_sugar_emit(g,t,"{",GP_PUNCT);
                gp_sugar_push(g,p->ts[i+1]);
                gp_sugar_emit(g,t,"=",GP_PUNCT);
                gp_sugar_emit(g,t,idx,GP_IDENT);
                gp_sugar_emit(g,t,";",GP_PUNCT);
                gp_sugar_push(g,p->ts[i+3]);
                gp_sugar_emit(g,t,"=",GP_PUNCT);
                gp_sugar_emit(g,t,seq,GP_IDENT);
                gp_sugar_emit(g,t,"[",GP_PUNCT);
                gp_sugar_emit(g,t,idx,GP_IDENT);
                gp_sugar_emit(g,t,"]",GP_PUNCT);
                gp_sugar_emit(g,t,";",GP_PUNCT);
                gp_sugar_emit(g,t,"}",GP_PUNCT);
                (void)varname;(void)varname2;
            }else{
            gp_sugar_emit(g,t,"var",GP_IDENT);
            gp_sugar_emit(g,t,varname,GP_IDENT);
            gp_sugar_emit(g,t,"=",GP_PUNCT);
            gp_sugar_emit(g,t,seq,GP_IDENT);
            gp_sugar_emit(g,t,"[",GP_PUNCT);
            gp_sugar_emit(g,t,idx,GP_IDENT);
            gp_sugar_emit(g,t,"]",GP_PUNCT);
            gp_sugar_emit(g,t,";",GP_PUNCT);
            }
            gp_sugar_range(g,body+1,close,depth+1);
            gp_sugar_emit(g,t,"}",GP_PUNCT);
            gp_sugar_emit(g,t,"}",GP_PUNCT);
            i=close+1;continue;
        }
        /* list literal [a, b] (prev token decides vs indexing) */
        if(!strcmp(t->s,"[")){
            int literal=1;
            if(g->out.n){
                GPToken* prev=&g->out.ts[g->out.n-1];
                if((prev->kind==GP_IDENT&&strcmp(prev->s,"return")&&
                    strcmp(prev->s,"and")&&strcmp(prev->s,"or")&&
                    strcmp(prev->s,"not"))||prev->kind==GP_NUMBER||
                   prev->kind==GP_STRING||!strcmp(prev->s,")")||
                   !strcmp(prev->s,"]"))literal=0;
            }
            if(literal){
                int close=gp_sugar_match(g,i,end);
                if(close<0){p->pos=i;gp_fail(p,"unterminated list literal");}
                int inner_end=close;
                if(inner_end>i+1&&!strcmp(p->ts[inner_end-1].s,","))
                    inner_end--; /* trailing comma */
                gp_sugar_emit(g,t,"list",GP_IDENT);
                gp_sugar_emit(g,t,"(",GP_PUNCT);
                gp_sugar_range(g,i+1,inner_end,depth+1);
                gp_sugar_emit(g,t,")",GP_PUNCT);
                i=close+1;continue;
            }
        }
        /* map literal {"k": v, ...} in expression position ->
         * __maplit_N(v, ...) plus a synthetic top-level fn appended
         * after the module (values evaluated at the call site, in
         * order; keys are string literals, duplicates last-wins). */
        if(!strcmp(t->s,"{")&&g->out.n){
            const char* prev=g->out.ts[g->out.n-1].s;
            int expr_pos=!strcmp(prev,"=")||!strcmp(prev,"(")||
                !strcmp(prev,",")||!strcmp(prev,"[")||!strcmp(prev,":")||
                !strcmp(prev,"return")||!strcmp(prev,"+")||!strcmp(prev,"-")||
                !strcmp(prev,"*")||!strcmp(prev,"/")||!strcmp(prev,"%")||
                !strcmp(prev,"==")||!strcmp(prev,"!=")||!strcmp(prev,"<")||
                !strcmp(prev,">")||!strcmp(prev,"<=")||!strcmp(prev,">=")||
                !strcmp(prev,"and")||!strcmp(prev,"or")||!strcmp(prev,"not")||
                !strcmp(prev,"!");
            if(expr_pos){
                int close=gp_sugar_match(g,i,end);
                if(close<0){p->pos=i;gp_fail(p,"unterminated map literal");}
                /* split entries at top-level commas */
                int starts[GP_MAXARGS],ends[GP_MAXARGS],nentries=0;
                if(close>i+1){
                    int d=0,start=i+1;
                    for(int j=i+1;j<=close;++j){
                        if(j==close||(!d&&!strcmp(p->ts[j].s,","))){
                            if(j>start){
                                if(nentries>=GP_MAXARGS){p->pos=i;
                                    gp_fail(p,"map literal over 24 entries: use map_of");}
                                starts[nentries]=start;ends[nentries]=j;nentries++;
                            }
                            start=j+1;
                        }else{
                            const char* tok=p->ts[j].s;
                            if(!strcmp(tok,"(")||!strcmp(tok,"[")||!strcmp(tok,"{"))d++;
                            else if(!strcmp(tok,")")||!strcmp(tok,"]")||!strcmp(tok,"}"))d--;
                        }
                    }
                }
                char fname[64];
                snprintf(fname,sizeof(fname),"__maplit_%d",g->map_serial++);
                gp_sugar_emit(g,t,fname,GP_IDENT);
                gp_sugar_emit(g,t,"(",GP_PUNCT);
                for(int e=0;e<nentries;++e){
                    if(ends[e]-starts[e]<3||p->ts[starts[e]].kind!=GP_STRING||
                       strcmp(p->ts[starts[e]+1].s,":")){
                        p->pos=starts[e];
                        gp_fail(p,"map literal entry expects \"key\": value");
                    }
                    if(e)gp_sugar_emit(g,t,",",GP_PUNCT);
                    gp_sugar_range(g,starts[e]+2,ends[e],depth+1);
                }
                gp_sugar_emit(g,t,")",GP_PUNCT);
                gp_sugar_synth(g,t,"fn",GP_IDENT);
                gp_sugar_synth(g,t,fname,GP_IDENT);
                gp_sugar_synth(g,t,"(",GP_PUNCT);
                for(int e=0;e<nentries;++e){
                    char arg[16];snprintf(arg,sizeof(arg),"a%d",e);
                    if(e)gp_sugar_synth(g,t,",",GP_PUNCT);
                    gp_sugar_synth(g,t,arg,GP_IDENT);
                }
                gp_sugar_synth(g,t,")",GP_PUNCT);
                gp_sugar_synth(g,t,"{",GP_PUNCT);
                gp_sugar_synth(g,t,"let",GP_IDENT);
                gp_sugar_synth(g,t,"m",GP_IDENT);
                gp_sugar_synth(g,t,"=",GP_PUNCT);
                gp_sugar_synth(g,t,"map",GP_IDENT);
                gp_sugar_synth(g,t,"(",GP_PUNCT);
                gp_sugar_synth(g,t,")",GP_PUNCT);
                gp_sugar_synth(g,t,";",GP_PUNCT);
                for(int e=0;e<nentries;++e){
                    char arg[16];snprintf(arg,sizeof(arg),"a%d",e);
                    gp_sugar_synth(g,t,"set",GP_IDENT);
                    gp_sugar_synth(g,t,"(",GP_PUNCT);
                    gp_sugar_synth(g,t,"m",GP_IDENT);
                    gp_sugar_synth(g,t,",",GP_PUNCT);
                    gp_sugar_synth_push(g,p->ts[starts[e]]);
                    gp_sugar_synth(g,t,",",GP_PUNCT);
                    gp_sugar_synth(g,t,arg,GP_IDENT);
                    gp_sugar_synth(g,t,")",GP_PUNCT);
                    gp_sugar_synth(g,t,";",GP_PUNCT);
                }
                gp_sugar_synth(g,t,"return",GP_IDENT);
                gp_sugar_synth(g,t,"m",GP_IDENT);
                gp_sugar_synth(g,t,";",GP_PUNCT);
                gp_sugar_synth(g,t,"}",GP_PUNCT);
                i=close+1;continue;
            }
        }
        /* index assignment a[i] = v; / m[k] = v; / a[i][j] = v;
         * (also f()[i]=v, r.f[i]=v, (a)[i]=v) statement only ->
         * set(container,(key),(value)); container, key and value
         * each evaluated once, in that order. Field assignment on a
         * chain a[i].f = v; -> { let __forN_t=(a[i]); __forN_t.f=(v); }
         * (plain r.f = v stays core, keeping its static checks). */
        if(gp_sugar_stmt_start(g)&&i+1<end&&
           ((t->kind==GP_IDENT&&!gp_reserved(t->s))||
            !strcmp(t->s,"("))){
            int pos=i,last_open=-1,last_close=-1,field_at=-1,ok=1;
            if(!strcmp(t->s,"(")){
                int close=gp_sugar_match(g,pos,end);
                if(close<0)ok=0;else pos=close+1;
            }else pos=i+1;
            while(ok&&pos<end){
                if(!strcmp(p->ts[pos].s,"[")){
                    int close=gp_sugar_match(g,pos,end);
                    if(close<0||close==pos+1){ok=0;break;}
                    last_open=pos;last_close=close;field_at=-1;
                    pos=close+1;
                }else if(!strcmp(p->ts[pos].s,".")&&pos+1<end&&
                         p->ts[pos+1].kind==GP_IDENT){
                    field_at=pos;last_open=-1;pos+=2;
                }else if(!strcmp(p->ts[pos].s,"(")){
                    int close=gp_sugar_match(g,pos,end);
                    if(close<0){ok=0;break;}
                    last_open=-1;field_at=-1;pos=close+1;
                }else break;
            }
            if(ok&&pos<end&&!strcmp(p->ts[pos].s,"=")&&
               (last_open>0||(field_at>i+1))){
                int semi=gp_sugar_rhs_end(g,pos+1,end);
                if(semi<0||semi==pos+1){p->pos=i;
                    gp_fail(p,"index assignment expects an expression "
                        "and ';'");}
                if(last_open>0){
                    gp_sugar_emit(g,t,"set",GP_IDENT);
                    gp_sugar_emit(g,t,"(",GP_PUNCT);
                    gp_sugar_range(g,i,last_open,depth+1);
                    gp_sugar_emit(g,t,",",GP_PUNCT);
                    gp_sugar_emit(g,t,"(",GP_PUNCT);
                    gp_sugar_range(g,last_open+1,last_close,depth+1);
                    gp_sugar_emit(g,t,")",GP_PUNCT);
                    gp_sugar_emit(g,t,",",GP_PUNCT);
                    gp_sugar_emit(g,t,"(",GP_PUNCT);
                    gp_sugar_range(g,pos+1,semi,depth+1);
                    gp_sugar_emit(g,t,")",GP_PUNCT);
                    gp_sugar_emit(g,t,")",GP_PUNCT);
                    gp_sugar_emit(g,t,";",GP_PUNCT);
                }else{
                    char tmp[64];
                    snprintf(tmp,sizeof(tmp),"__for%d_t",g->serial++);
                    gp_sugar_emit(g,t,"{",GP_PUNCT);
                    gp_sugar_emit(g,t,"let",GP_IDENT);
                    gp_sugar_emit(g,t,tmp,GP_IDENT);
                    gp_sugar_emit(g,t,"=",GP_PUNCT);
                    gp_sugar_emit(g,t,"(",GP_PUNCT);
                    gp_sugar_range(g,i,field_at,depth+1);
                    gp_sugar_emit(g,t,")",GP_PUNCT);
                    gp_sugar_emit(g,t,";",GP_PUNCT);
                    gp_sugar_emit(g,t,tmp,GP_IDENT);
                    gp_sugar_emit(g,t,".",GP_PUNCT);
                    gp_sugar_push(g,p->ts[field_at+1]);
                    gp_sugar_emit(g,t,"=",GP_PUNCT);
                    gp_sugar_emit(g,t,"(",GP_PUNCT);
                    gp_sugar_range(g,pos+1,semi,depth+1);
                    gp_sugar_emit(g,t,")",GP_PUNCT);
                    gp_sugar_emit(g,t,";",GP_PUNCT);
                    gp_sugar_emit(g,t,"}",GP_PUNCT);
                }
                i=semi+1;continue;
            }
        }
        /* compound assignment, statement position only */
        if(t->kind==GP_IDENT&&gp_sugar_stmt_start(g)){
            int op_at=-1;const char* op=NULL;
            if(i+1<end&&(op=gp_sugar_compound_op(p->ts[i+1].s)))op_at=i+1;
            else if(i+3<end&&gp_sugar_is(g,i+1,end,".")&&
                    p->ts[i+2].kind==GP_IDENT&&
                    (op=gp_sugar_compound_op(p->ts[i+3].s)))op_at=i+3;
            else if(i+4<end&&gp_sugar_is(g,i+1,end,"[")&&
                    (p->ts[i+2].kind==GP_IDENT||
                     p->ts[i+2].kind==GP_NUMBER||
                     p->ts[i+2].kind==GP_STRING)&&
                    gp_sugar_is(g,i+3,end,"]")&&
                    (op=gp_sugar_compound_op(p->ts[i+4].s)))op_at=i+4;
            if(op_at>0){
                int semi=gp_sugar_rhs_end(g,op_at+1,end);
                if(semi<0||semi==op_at+1){p->pos=i;
                    gp_fail(p,"compound assignment expects an expression "
                        "and ';'");}
                if(op_at==i+4){ /* a[k] op= e -> set(a,k,get(a,k) op (e)) */
                    gp_sugar_emit(g,t,"set",GP_IDENT);
                    gp_sugar_emit(g,t,"(",GP_PUNCT);
                    gp_sugar_push(g,p->ts[i]);
                    gp_sugar_emit(g,t,",",GP_PUNCT);
                    gp_sugar_push(g,p->ts[i+2]);
                    gp_sugar_emit(g,t,",",GP_PUNCT);
                    gp_sugar_emit(g,t,"get",GP_IDENT);
                    gp_sugar_emit(g,t,"(",GP_PUNCT);
                    gp_sugar_push(g,p->ts[i]);
                    gp_sugar_emit(g,t,",",GP_PUNCT);
                    gp_sugar_push(g,p->ts[i+2]);
                    gp_sugar_emit(g,t,")",GP_PUNCT);
                    gp_sugar_emit(g,t,op,GP_PUNCT);
                    gp_sugar_emit(g,t,"(",GP_PUNCT);
                    gp_sugar_range(g,op_at+1,semi,depth+1);
                    gp_sugar_emit(g,t,")",GP_PUNCT);
                    gp_sugar_emit(g,t,")",GP_PUNCT);
                    gp_sugar_emit(g,t,";",GP_PUNCT);
                }else{
                    for(int j=i;j<op_at;++j)gp_sugar_push(g,p->ts[j]);
                    gp_sugar_emit(g,t,"=",GP_PUNCT);
                    for(int j=i;j<op_at;++j)gp_sugar_push(g,p->ts[j]);
                    gp_sugar_emit(g,t,op,GP_PUNCT);
                    gp_sugar_emit(g,t,"(",GP_PUNCT);
                    gp_sugar_range(g,op_at+1,semi,depth+1);
                    gp_sugar_emit(g,t,")",GP_PUNCT);
                    gp_sugar_emit(g,t,";",GP_PUNCT);
                }
                i=semi+1;continue;
            }
        }
        gp_sugar_push(g,*t);
        i++;
    }
}
/* Script mode: top-level statements in the ROOT file wrap into a
 * synthetic fn main(){...} (decls stay top-level, in order). Script
 * variables are main locals: top-level fns do not capture them.
 * Statements plus an explicit fn main is an error, as are script
 * statements in imported modules (no import side effects). */
static void gp_sugar_script_wrap(GPParser* p){
    /* AUDIT2-SEC: two passes, one output allocation. The old form
     * held decls+stmts+out token arrays (~1 KB/token each) alive at
     * once; a plain fn-main program paid three full copies. Pass 0
     * only counts/classifies; pass 1 copies decls to out[0..nd)
     * and statements after the synthetic fn-main head. */
    GPToken* out=NULL;
    int nd_total=0,ns_total=0;
    for(int pass=0;pass<2;++pass){
    int nd=0,ns=0,depth=0,boundary=1,has_main=0,first_stmt=-1;
    for(int i=0;i<p->size;){
        GPToken* t=&p->ts[i];
        if(depth==0&&boundary&&t->kind==GP_IDENT&&
           (!strcmp(t->s,"fn")||!strcmp(t->s,"type")||!strcmp(t->s,"graph"))){
            int end=-1;
            if(!strcmp(t->s,"graph")){
                if(i+4<p->size&&p->ts[i+1].kind==GP_STRING&&
                   !strcmp(p->ts[i+2].s,"as")&&p->ts[i+3].kind==GP_IDENT&&
                   !strcmp(p->ts[i+4].s,";"))end=i+5;
            }else if(i+2<p->size&&p->ts[i+1].kind==GP_IDENT){
                /* has_main set below only for a well-formed decl */
                int j=i+2;
                if(!strcmp(t->s,"fn")){
                    if(j<p->size&&!strcmp(p->ts[j].s,"(")){
                        int d=0;
                        for(;j<p->size;++j){
                            if(!strcmp(p->ts[j].s,"("))d++;
                            else if(!strcmp(p->ts[j].s,")")){d--;if(!d){j++;break;}}
                        }
                        if(j+1<p->size&&!strcmp(p->ts[j].s,"->"))j+=2;
                    }
                }
                if(j<p->size&&!strcmp(p->ts[j].s,"{")){
                    int d=0;
                    for(;j<p->size;++j){
                        if(!strcmp(p->ts[j].s,"{"))d++;
                        else if(!strcmp(p->ts[j].s,"}")){d--;if(!d){j++;break;}}
                    }
                    if(!d)end=j;
                }
            }
            if(end>0){
                if(!strcmp(t->s,"fn")&&!strcmp(p->ts[i+1].s,"main"))has_main=1;
                if(pass)for(int j=i;j<end;++j)out[nd++]=p->ts[j];
                else nd+=end-i;
                i=end;boundary=1;continue;
            }
            /* Malformed decl (e.g. missing brace): leave the stream
             * untouched so the parser reports its own diagnostic. */
            if(!strcmp(t->s,"graph")||(i+1<p->size&&p->ts[i+1].kind==GP_IDENT))
                return;
        }
        if(first_stmt<0)first_stmt=i;
        if(t->file_id!=0){p->pos=i;
            gp_fail(p,"top-level statements only in the main file "
                "(script mode); imported modules declare fn/type/graph");}
        if(pass)out[nd_total+5+ns]=*t;
        ns++;
        if(!strcmp(t->s,"{")){depth++;boundary=0;}
        else if(!strcmp(t->s,"}")){depth--;boundary=depth==0;}
        else boundary=depth==0&&!strcmp(t->s,";");
        i++;
    }
    if(pass==0){
        if(!ns)return;
        if(has_main){p->pos=first_stmt;
            gp_fail(p,"top-level statements with fn main repair:"
                "{\"action\":\"hint\",\"text\":\"drop the fn main wrapper or the statements\"}");}
        nd_total=nd;ns_total=ns;
        out=(GPToken*)gp_temp(p,(size_t)(nd+ns+6)*sizeof(GPToken));
    }
    }
    GPToken tmpl=out[nd_total+5];
    const char* head[]={"fn","main","(",")","{",NULL};
    for(int i=0;head[i];++i){GPToken tok=tmpl;
        gp_token_set(p,&tok,head[i]);
        tok.kind=i<2?GP_IDENT:GP_PUNCT;tok.synthetic=1;tok.local_call=0;
        out[nd_total+i]=tok;}
    {GPToken tok=tmpl;gp_token_set(p,&tok,"}");
     tok.kind=GP_PUNCT;tok.synthetic=1;tok.local_call=0;
     out[nd_total+5+ns_total]=tok;}
    GPToken* superseded=p->ts;
    p->ts=out;p->size=nd_total+ns_total+6;
    gp_release_if_tracked(p,superseded);
}
static void gp_desugar_sugar(GPParser* p){
    /* AUDIT2-SEC ergonomics: Python/JS declaration keywords. The
     * pattern def|class|function NAME ( or { is never valid NOD3
     * (two identifiers in a row), while the bare words stay usable
     * as ordinary variable names. */
    for(int i=0;i+2<p->size;++i){
        if(p->ts[i].kind!=GP_IDENT||p->ts[i+1].kind!=GP_IDENT)continue;
        if(!(i==0||strcmp(p->ts[i-1].s,".")))continue;
        const char* kw=p->ts[i].s;
        int is_def=!strcmp(kw,"def")||!strcmp(kw,"function");
        int is_class=!strcmp(kw,"class");
        if(!is_def&&!is_class)continue;
        if(is_def&&strcmp(p->ts[i+2].s,"("))continue;
        if(is_class&&strcmp(p->ts[i+2].s,"{")&&
           strcmp(p->ts[i+2].s,"("))continue;
        p->pos=i;
        gp_fail(p,is_class
            ?"classes do not exist repair:{\"action\":\"hint\","
             "\"text\":\"use type Name { field: type; } plus fn\"}"
            :"expected 'fn' repair:{\"action\":\"hint\",\"text\":"
             "\"functions are fn name(args) { ... }\"}");
    }
    gp_sugar_script_wrap(p);
    /* Exact-ish preallocation: doubling a ~1 KB/token array peaks
     * at old+new copies on every growth. */
    GPSugar g;g.p=p;
    g.out.cap=p->size+64;
    g.out.ts=(GPToken*)gp_temp(p,(size_t)g.out.cap*sizeof(GPToken));
    g.out.n=0;g.serial=0;g.map_serial=0;
    g.synth.ts=(GPToken*)gp_temp(p,16*sizeof(GPToken));
    g.synth.n=0;g.synth.cap=16;
    gp_sugar_range(&g,0,p->size,0);
    for(int i=0;i<g.synth.n;++i)gp_sugar_push(&g,g.synth.ts[i]);
    GPToken* superseded=p->ts;
    GPToken* shrunk=(GPToken*)gp_tracked_realloc(p,g.out.ts,
        (size_t)(g.out.n+1)*sizeof(GPToken));
    if(shrunk)g.out.ts=shrunk;
    p->ts=g.out.ts;p->size=g.out.n;
    gp_release_if_tracked(p,superseded);
    gp_release_if_tracked(p,g.synth.ts);
}
static void gp_desugar_closures(GPParser* p);
#include "nod3_capabilities.h"
/* ---- MATURITA2 blocco D: capability reachability, anchored roots,
 * static map-key typo check ---------------------------------------
 * Capability enforcement (nod3_capabilities.h) scans every token of
 * every imported module, so importing json/csv for parsing alone
 * forced a file_write declaration for dead std code (bytes.n3
 * write_bytes_file): the declaration had to widen beyond what the
 * program can actually do. The cure is reachability, not trust:
 * effect builtins inside functions that cannot be reached from
 * main/script top level (call graph over name references, function
 * values included, qualified aliases resolved, same-name ambiguity
 * resolved conservatively) are renamed around the capability pass
 * and restored after it. A reachable imported effect is still a
 * compile error unless the main file declared it; an imported
 * module still cannot declare capabilities/intent/native itself.
 * With no main and no script statements every function counts as
 * reachable (a library checked standalone stays strict).
 *
 * Anchored roots: `capabilities file_read "./data";` anchors the
 * root to the main source directory captured at compile time;
 * plain "data" keeps the historical cwd-relative meaning. Paths
 * are still written root-relative ("data/x.txt", "./data/x.txt"
 * also accepted). After the capability pass an anchored root is
 * stored as "@/data": the General emitter interprets it, other
 * backends lexically never match it and deny (fail closed,
 * declared divergence) instead of silently using the cwd. */
static int gp_d_is(GPParser* p,int at,const char* s){
    return at>=0&&at<p->size&&!strcmp(p->ts[at].s,s);
}
static int gp_d_match(GPParser* p,int at){
    const char* open=p->ts[at].s;
    const char* close=!strcmp(open,"(")?")":
        !strcmp(open,"[")?"]":!strcmp(open,"{")?"}":NULL;
    if(!close)return -1;
    int depth=0;
    for(int i=at;i<p->size;++i){
        if(!strcmp(p->ts[i].s,open))depth++;
        else if(!strcmp(p->ts[i].s,close)){depth--;if(!depth)return i;}
    }
    return -1;
}
/* String literal content when it is a plain identifier-like key. */
static int gp_d_key(const GPToken* t,char* out,size_t cap){
    if(t->kind!=GP_STRING)return 0;
    size_t n=strlen(t->s);
    if(n<3||n-2>=cap)return 0;
    for(size_t i=1;i+1<n;++i){
        unsigned char ch=(unsigned char)t->s[i];
        if(!gp_ident_continue(ch))return 0;
        out[i-1]=(char)ch;
    }
    out[n-2]=0;return 1;
}
#define GP_D_MAXKEYS 24
typedef struct{char keys[GP_D_MAXKEYS][64];int n,known;} GpDKeys;
typedef struct{
    char name[64];int file,decl_begin,decl_end,body_begin,body_end;
    char params[GP_MAXARGS][64],ptypes[GP_MAXARGS][64];int nparams;
    char ret[64];int reachable;GpDKeys summary;
} GpDFn;
typedef struct{char name[64];char fields[GP_MAXFIELDS][64];int nfields;
    int decl_begin,decl_end;} GpDType;
static void gp_d_keys_add(GpDKeys* k,const char* key){
    for(int i=0;i<k->n;++i)if(!strcmp(k->keys[i],key))return;
    if(k->n>=GP_D_MAXKEYS){k->known=0;return;}
    snprintf(k->keys[k->n++],64,"%.63s",key);
}
static int gp_d_keys_has(const GpDKeys* k,const char* key){
    for(int i=0;i<k->n;++i)if(!strcmp(k->keys[i],key))return 1;
    return 0;
}
static void gp_d_keys_union(GpDKeys* dst,const GpDKeys* src){
    for(int i=0;i<src->n;++i)gp_d_keys_add(dst,src->keys[i]);
}
/* Did-you-mean over a closed key/field set. Returns 1 + suggestion
 * only for typo-shaped misses (edit distance, or prefix drift of
 * at most 2: "okay" -> "ok"); a distant absent key is a deliberate
 * nil probe and stays legal. */
static int gp_d_suggest(const char* key,char fields[][64],int n,
                        char out[64]){
    GpSuggest best;best.name[0]=0;best.dist=99;best.prefix=-1;
    for(int i=0;i<n;++i)gp_suggest_consider(&best,key,fields[i]);
    if(!best.name[0]){
        size_t lk=strlen(key);
        for(int i=0;i<n;++i){
            size_t lf=strlen(fields[i]);
            size_t diff=lk>lf?lk-lf:lf-lk;
            if(diff&&diff<=2&&
               !strncmp(key,fields[i],lk<lf?lk:lf)){
                snprintf(best.name,sizeof(best.name),"%s",fields[i]);
                break;
            }
        }
    }
    if(!best.name[0])return 0;
    snprintf(out,64,"%.63s",best.name);return 1;
}
/* Collect top-level fn/type declarations (boundary tracking like
 * the script wrap: a lambda after '=' is not a declaration). */
static int gp_d_collect(GPParser* p,GpDFn** fns_out,int* nf_out,
                        GpDType** types_out,int* nt_out){
    /* calloc, not malloc+memset: these max-size tables are ~5.4 MB
     * and memset touched every page even for a one-function program
     * (the ~13 MB RSS floor); calloc pages stay untouched until an
     * entry is actually collected. Zero semantics identical. */
    GpDFn* fns=(GpDFn*)gp_track(p,calloc((size_t)(GP_MAXFUNC+16),sizeof(GpDFn)));
    GpDType* types=(GpDType*)gp_track(p,calloc((size_t)(GP_MAXTYPE+16),sizeof(GpDType)));
    int nf=0,nt=0,depth=0,boundary=1;
    for(int i=0;i<p->size;){
        GPToken* t=&p->ts[i];
        if(depth==0&&boundary&&t->kind==GP_IDENT&&
           !strcmp(t->s,"fn")&&i+2<p->size&&
           p->ts[i+1].kind==GP_IDENT&&gp_d_is(p,i+2,"(")){
            int close=gp_d_match(p,i+2);
            if(close>0){
                int j=close+1;char ret[64];snprintf(ret,sizeof(ret),"any");
                if(gp_d_is(p,j,"->")&&j+1<p->size){
                    snprintf(ret,sizeof(ret),"%.63s",p->ts[j+1].s);j+=2;
                }
                if(gp_d_is(p,j,"{")){
                    int body_close=gp_d_match(p,j);
                    if(body_close>0&&nf<GP_MAXFUNC+16){
                        GpDFn* f=&fns[nf++];
                        snprintf(f->name,sizeof(f->name),"%.63s",p->ts[i+1].s);
                        f->file=t->file_id;f->decl_begin=i;
                        f->decl_end=body_close+1;f->body_begin=j+1;
                        f->body_end=body_close;
                        snprintf(f->ret,sizeof(f->ret),"%s",ret);
                        int expect_param=1;
                        for(int k=i+3;k<close;++k){
                            if(expect_param&&p->ts[k].kind==GP_IDENT&&
                               f->nparams<GP_MAXARGS){
                                snprintf(f->params[f->nparams],64,"%.63s",
                                         p->ts[k].s);
                                snprintf(f->ptypes[f->nparams],64,"any");
                                if(gp_d_is(p,k+1,":")&&k+2<close)
                                    snprintf(f->ptypes[f->nparams],64,"%.63s",p->ts[k+2].s);
                                f->nparams++;expect_param=0;
                            }else if(gp_d_is(p,k,","))expect_param=1;
                        }
                        i=body_close+1;boundary=1;continue;
                    }
                }
            }
        }
        if(depth==0&&boundary&&t->kind==GP_IDENT&&
           !strcmp(t->s,"type")&&i+2<p->size&&
           p->ts[i+1].kind==GP_IDENT&&gp_d_is(p,i+2,"{")){
            int close=gp_d_match(p,i+2);
            if(close>0&&nt<GP_MAXTYPE+16){
                GpDType* ty=&types[nt++];
                snprintf(ty->name,sizeof(ty->name),"%.63s",p->ts[i+1].s);
                ty->decl_begin=i;ty->decl_end=close+1;
                int expect_field=1;
                for(int k=i+3;k<close;++k){
                    if(expect_field&&p->ts[k].kind==GP_IDENT&&
                       ty->nfields<GP_MAXFIELDS){
                        snprintf(ty->fields[ty->nfields++],64,"%.63s",
                                 p->ts[k].s);
                        expect_field=0;
                    }else if(gp_d_is(p,k,";"))expect_field=1;
                }
                i=close+1;boundary=1;continue;
            }
        }
        if(!strcmp(t->s,"{")){depth++;boundary=0;}
        else if(!strcmp(t->s,"}")){depth--;if(depth<0)depth=0;
            boundary=depth==0;}
        else boundary=depth==0&&!strcmp(t->s,";");
        i++;
    }
    *fns_out=fns;*nf_out=nf;*types_out=types;*nt_out=nt;
    return nf;
}
static int gp_d_in_decl(GpDFn* fns,int nf,GpDType* types,int nt,int at){
    for(int i=0;i<nf;++i)
        if(at>=fns[i].decl_begin&&at<fns[i].decl_end)return 1;
    for(int i=0;i<nt;++i)
        if(at>=types[i].decl_begin&&at<types[i].decl_end)return 1;
    return 0;
}
static void gp_d_mark(GpDFn* f,int* changed){
    if(!f->reachable){f->reachable=1;*changed=1;}
}
/* One name reference: resolve qualified Alias.name through the
 * alias table, unqualified names to the same namespace first, then
 * plain (namespace "") imports, else every same-named function. */
static void gp_d_reference(GPParser* p,GpDFn* fns,int nf,int at,
                           int* changed){
    GPToken* t=&p->ts[at];
    if(t->kind!=GP_IDENT)return;
    if(at>0&&(!strcmp(p->ts[at-1].s,"let")||
              !strcmp(p->ts[at-1].s,"var")||
              !strcmp(p->ts[at-1].s,"fn")||
              !strcmp(p->ts[at-1].s,"type")))return;
    if(gp_d_is(p,at+1,":"))return;
    if(at>0&&gp_d_is(p,at-1,".")){
        if(at>=2&&p->ts[at-2].kind==GP_IDENT){
            for(int a=0;a<p->alias_count;++a){
                GPImportAlias* alias=&p->aliases[a];
                if(alias->owner_file!=t->file_id||
                   strcmp(alias->alias,p->ts[at-2].s))continue;
                for(int i=0;i<nf;++i)
                    if(!strcmp(fns[i].name,t->s)&&
                       fns[i].file>=0&&fns[i].file<p->files&&
                       !strcmp(p->file_ns[fns[i].file],alias->target_ns))
                        gp_d_mark(&fns[i],changed);
                return;
            }
        }
        return; /* record field */
    }
    const char* ns=(t->file_id>=0&&t->file_id<p->files)?
        p->file_ns[t->file_id]:"";
    int same=0,plain=0;
    for(int i=0;i<nf;++i){
        if(strcmp(fns[i].name,t->s))continue;
        const char* fns_ns=(fns[i].file>=0&&fns[i].file<p->files)?
            p->file_ns[fns[i].file]:"";
        if(!strcmp(fns_ns,ns))same=1;
        if(!fns_ns[0])plain=1;
    }
    for(int i=0;i<nf;++i){
        if(strcmp(fns[i].name,t->s))continue;
        const char* fns_ns=(fns[i].file>=0&&fns[i].file<p->files)?
            p->file_ns[fns[i].file]:"";
        if(same?!strcmp(fns_ns,ns):plain?!fns_ns[0]:1)
            gp_d_mark(&fns[i],changed);
    }
}
static void gp_d_cap_reachability(GPParser* p){
    GpDFn* fns;GpDType* types;int nf,nt;
    gp_d_collect(p,&fns,&nf,&types,&nt);
    int has_main=0,script=0;
    for(int i=0;i<nf;++i)if(!strcmp(fns[i].name,"main"))has_main=1;
    /* Script statements: root tokens outside fn/type declarations
     * and outside capabilities/intent/native/graph declarations. */
    for(int i=0;i<p->size&&!script;++i){
        if(gp_d_in_decl(fns,nf,types,nt,i))continue;
        GPToken* t=&p->ts[i];
        if(t->kind==GP_IDENT&&(!strcmp(t->s,"capabilities")||
           !strcmp(t->s,"intent")||!strcmp(t->s,"native")||
           !strcmp(t->s,"graph"))){
            while(i<p->size&&!gp_d_is(p,i,";"))i++;
            continue;
        }
        if(t->file_id==0)script=1;
    }
    if(!has_main&&!script){
        for(int i=0;i<nf;++i)fns[i].reachable=1;
    }else{
        int changed=1;
        for(int i=0;i<nf;++i)
            if(!strcmp(fns[i].name,"main"))fns[i].reachable=1;
        if(script)for(int i=0;i<p->size;++i){
            if(gp_d_in_decl(fns,nf,types,nt,i))continue;
            gp_d_reference(p,fns,nf,i,&changed);
        }
        while(changed){
            changed=0;
            for(int i=0;i<nf;++i)if(fns[i].reachable)
                for(int at=fns[i].body_begin;at<fns[i].body_end;++at)
                    gp_d_reference(p,fns,nf,at,&changed);
        }
    }
    for(int i=0;i<nf;++i)if(!fns[i].reachable){
        for(int at=fns[i].body_begin;at<fns[i].body_end;++at){
            GPToken* t=&p->ts[at];
            if(t->kind!=GP_IDENT||!gp_d_is(p,at+1,"("))continue;
            if(at>0&&gp_d_is(p,at-1,"."))continue;
            if(t->local_call)continue; /* shadowed: not the builtin */
            if(!gp_cap_required(t->s))continue;
            char renamed[1024];
            snprintf(renamed,sizeof(renamed),"__capdead_%.63s",t->s);
            gp_token_set(p,t,renamed);
        }
    }
    gp_release_if_tracked(p,fns);
    gp_release_if_tracked(p,types);
}
static int gp_d_root_under(const char* path,const char* root){
    if(!strcmp(root,"."))return path[0]!=0;
    size_t rl=strlen(root);
    return !strncmp(path,root,rl)&&(path[rl]=='/'||path[rl]==0);
}
static void gp_d_cap_srcdir(GPParser* p,int decl_at){
    const char* source=p->files>0?p->filenames[0]:"";
    char full[4096]; /* realpath needs a PATH_MAX buffer */
#if defined(_WIN32)
    DWORD n=GetFullPathNameA(source,sizeof(full),full,NULL);
    if(!n||n>=sizeof(full)){p->pos=decl_at;
        gp_fail(p,"anchored capability root (\"./...\") requires a "
            "resolvable main source path repair:{\"action\":\"hint\","
            "\"text\":\"use a plain cwd-relative root instead\"}");}
#else
    if(!realpath(source,full)){p->pos=decl_at;
        gp_fail(p,"anchored capability root (\"./...\") requires a "
            "resolvable main source path repair:{\"action\":\"hint\","
            "\"text\":\"use a plain cwd-relative root instead\"}");}
#endif
    char* slash=strrchr(full,'/');
    char* back=strrchr(full,'\\');
    if(!slash||(back&&back>slash))slash=back;
    if(slash){
        if(slash==full)slash[1]=0;else *slash=0;
    }else snprintf(full,sizeof(full),".");
    gp_copy_checked(p,p->cap_srcdir,sizeof(p->cap_srcdir),full);
}
static void gp_d_cap_preprocess(GPParser* p){
    /* Anchored roots in the main-file declaration: strip "./" so
     * the capability pass validates the plain root, remember which
     * roots were anchored. */
    int depth=0,decl_at=-1,counts[2]={0,0};
    char anchored_roots[2][GP_CAP_MAXROOTS][256];
    memset(anchored_roots,0,sizeof(anchored_roots));
    for(int i=0;i<p->size;++i){
        GPToken* t=&p->ts[i];
        if(!strcmp(t->s,"{"))depth++;
        else if(!strcmp(t->s,"}"))depth--;
        else if(depth==0&&t->kind==GP_IDENT&&
                !strcmp(t->s,"capabilities")&&t->file_id==0){
            decl_at=i;
            int j=i+1;
            while(j<p->size&&!gp_d_is(p,j,";")){
                if(p->ts[j].kind==GP_IDENT&&
                   (!strcmp(p->ts[j].s,"file_read")||
                    !strcmp(p->ts[j].s,"file_write"))&&
                   j+1<p->size&&p->ts[j+1].kind==GP_STRING){
                    int kind=!strcmp(p->ts[j].s,"file_write")?1:0;
                    const char* lit=p->ts[j+1].s;
                    size_t len=strlen(lit);
                    int anchored=len>=5&&lit[0]=='"'&&
                        lit[1]=='.'&&lit[2]=='/';
                    if(anchored){
                        /* "./data" -> "data"; "./." -> ".".
                         * Token text is interned/immutable: replace
                         * this token's pointer, never rewrite the
                         * shared string. */
                        char stripped[GP_TOKEN_TEXT_MAX];
                        stripped[0]='"';
                        memcpy(stripped+1,lit+3,len-3);
                        stripped[len-2]=0;
                        p->ts[j+1].s=gp_intern(p,stripped);
                        lit=p->ts[j+1].s;
                        if(counts[kind]<GP_CAP_MAXROOTS){
                            p->cap_anchor[kind][counts[kind]]=1;
                            snprintf(anchored_roots[kind][counts[kind]],
                                256,"%s",lit+1);
                            size_t rl=strlen(anchored_roots[kind][counts[kind]]);
                            if(rl&&anchored_roots[kind][counts[kind]][rl-1]=='"')
                                anchored_roots[kind][counts[kind]][rl-1]=0;
                        }
                    }
                    counts[kind]++;
                    j+=2;
                }else j++;
            }
            break;
        }
    }
    int any_anchor=0;
    for(int kind=0;kind<2;++kind)
        for(int i=0;i<GP_CAP_MAXROOTS;++i)
            if(p->cap_anchor[kind][i])any_anchor=1;
    if(any_anchor){
        gp_d_cap_srcdir(p,decl_at>=0?decl_at:0);
        /* Canonical path form has no "./": strip it from literal
         * path arguments under an anchored root so intent literal
         * validation and runtime agree. */
        for(int i=0;i+2<p->size;++i){
            GPToken* t=&p->ts[i];
            if(t->kind!=GP_IDENT||!gp_d_is(p,i+1,"("))continue;
            if(i>0&&gp_d_is(p,i-1,"."))continue;
            if(t->local_call)continue; /* shadowed: not the builtin */
            int kind=gp_cap_path_kind(t->s);
            if(kind<0)continue;
            int args_at[2]={i+2,-1};
            if(!strcmp(t->s,"try_rename")||!strcmp(t->s,"try_gfx_save")){
                int close=gp_d_match(p,i+1),d=0;
                for(int j=i+2;close>0&&j<close;++j){
                    if(gp_d_is(p,j,"(")||gp_d_is(p,j,"[")||
                       gp_d_is(p,j,"{"))d++;
                    else if(gp_d_is(p,j,")")||gp_d_is(p,j,"]")||
                            gp_d_is(p,j,"}"))d--;
                    else if(d==0&&gp_d_is(p,j,",")){args_at[1]=j+1;break;}
                }
                if(!strcmp(t->s,"try_gfx_save"))args_at[0]=-1;
            }
            for(int a=0;a<2;++a){
                int at=args_at[a];
                if(at<0||at>=p->size||p->ts[at].kind!=GP_STRING)continue;
                const char* lit=p->ts[at].s;size_t len=strlen(lit);
                if(len<5||lit[0]!='"'||lit[1]!='.'||lit[2]!='/')continue;
                char path[512];
                if(len-4>=sizeof(path))continue;
                memcpy(path,lit+3,len-4);path[len-4]=0;
                int under=0;
                for(int r=0;r<GP_CAP_MAXROOTS;++r)
                    if(p->cap_anchor[kind][r]&&
                       gp_d_root_under(path,anchored_roots[kind][r]))
                        under=1;
                if(!under)continue;
                char stripped[GP_TOKEN_TEXT_MAX];
                stripped[0]='"';
                memcpy(stripped+1,lit+3,len-3);
                stripped[len-2]=0;
                p->ts[at].s=gp_intern(p,stripped);
            }
        }
    }
    gp_d_cap_reachability(p);
}
static void gp_d_cap_postprocess(GPParser* p){
    for(int i=0;i<p->size;++i){
        const char* s=p->ts[i].s;
        if(!strncmp(s,"__capdead_",10))
            p->ts[i].s=gp_intern(p,s+10);
    }
    for(int kind=0;kind<2;++kind)
        for(int i=0;i<p->cap_nroots[kind]&&i<GP_CAP_MAXROOTS;++i)
            if(p->cap_anchor[kind][i]){
                char* root=p->cap_roots[kind][i];
                size_t len=strlen(root);
                if(len+3<256){
                    memmove(root+2,root,len+1);
                    root[0]='@';root[1]='/';
                }
            }
}
static int gp_d_any_anchor(GPParser* p,int kind){
    for(int i=0;i<GP_CAP_MAXROOTS;++i)
        if(p->cap_anchor[kind][i])return 1;
    return 0;
}

/* ---- static map-key typo check ----------------------------------
 * A map whose key set is statically closed (map literal, map() +
 * set() with literal keys, a result map from a try builtin or a function
 * whose returns all build the same key set, schema_validate
 * included) makes a near-miss read provably a typo: it always
 * yields nil. That read is a compile error with did-you-mean and
 * a rename repair. A distant absent key stays legal nil probing
 * (has() is the explicit form), dynamic/escaped maps are never
 * checked, and runtime semantics do not change: absent key = nil,
 * present-with-nil is distinguished by has(). Record values are
 * closed by type: unknown .field, or ["field"] indexing, is an
 * error with the field suggestion; .field on a known map is an
 * error pointing at ["field"]. */
typedef struct{
    GpDKeys keys;int closed,has_origin,escape_at,is_map;
    char record[64];int record_annotated,map_annotated;
} GpDGroup;
typedef struct{char name[64];int group;char annotation[64];} GpDVar;
typedef struct{
    GPParser* p;GpDFn* fns;int nf;GpDType* types;int nt;
    GpDVar* vars;int nv,maxv;GpDGroup* groups;int ng;
    int begin,end,pseudo;
} GpDScope;
static GpDType* gp_d_find_type(GpDScope* sc,const char* name){
    for(int i=0;i<sc->nt;++i)
        if(!strcmp(sc->types[i].name,name))return &sc->types[i];
    return NULL;
}
static GpDFn* gp_d_find_fn(GpDScope* sc,const char* name){
    for(int i=0;i<sc->nf;++i)
        if(!strcmp(sc->fns[i].name,name))return &sc->fns[i];
    return NULL;
}
static int gp_d_var(GpDScope* sc,const char* name,int create){
    for(int i=0;i<sc->nv;++i)
        if(!strcmp(sc->vars[i].name,name))return i;
    if(!create||sc->nv>=sc->maxv)return -1;
    int at=sc->nv++;
    memset(&sc->vars[at],0,sizeof(GpDVar));
    snprintf(sc->vars[at].name,64,"%.63s",name);
    sc->vars[at].group=sc->ng++;
    GpDGroup* g=&sc->groups[sc->vars[at].group];
    memset(g,0,sizeof(GpDGroup));
    g->escape_at=1<<30;
    return at;
}
static int gp_d_skip(GpDScope* sc,int at){
    return sc->pseudo&&gp_d_in_decl(sc->fns,sc->nf,sc->types,sc->nt,at);
}
typedef struct{
    GpDKeys keys;int closed,is_map,alias_var;
    char record[64];
} GpDOrigin;
static void gp_d_result_keys(GpDKeys* k){
    k->n=0;k->known=1;
    gp_d_keys_add(k,"ok");gp_d_keys_add(k,"value");
    gp_d_keys_add(k,"error");
}
static int gp_d_expr_end(GPParser* p,int begin,int limit){
    int depth=0;
    for(int i=begin;i<limit;++i){
        const char* s=p->ts[i].s;
        if(!strcmp(s,"(")||!strcmp(s,"[")||!strcmp(s,"{"))depth++;
        else if(!strcmp(s,")")||!strcmp(s,"]")||!strcmp(s,"}")){
            if(!depth)return i;
            depth--;
        }else if(!depth&&(!strcmp(s,";")||!strcmp(s,",")))return i;
    }
    return limit;
}
static GpDOrigin gp_d_classify(GpDScope* sc,int begin,int end){
    GPParser* p=sc->p;
    GpDOrigin o;memset(&o,0,sizeof(o));o.alias_var=-1;
    while(begin+1<end&&gp_d_is(p,begin,"(")&&
          gp_d_match(p,begin)==end-1){begin++;end--;}
    if(begin>=end)return o;
    if(end==begin+1&&p->ts[begin].kind==GP_IDENT){
        int v=gp_d_var(sc,p->ts[begin].s,0);
        if(v>=0){
            GpDGroup* g=&sc->groups[sc->vars[v].group];
            o.keys=g->keys;o.closed=g->closed;o.is_map=g->is_map;
            o.alias_var=v;
            snprintf(o.record,sizeof(o.record),"%s",g->record);
        }
        return o;
    }
    if(gp_d_is(p,begin,"{")&&gp_d_match(p,begin)==end-1){
        /* map literal: string keys at depth 1 followed by ':' */
        o.closed=1;o.is_map=1;o.keys.known=1;
        int depth=0;
        for(int i=begin;i<end;++i){
            const char* s=p->ts[i].s;
            if(!strcmp(s,"{")||!strcmp(s,"[")||!strcmp(s,"("))depth++;
            else if(!strcmp(s,"}")||!strcmp(s,"]")||!strcmp(s,")"))depth--;
            else if(depth==1&&gp_d_is(p,i,":")){
                char key[64];
                if(i-1<begin||!gp_d_key(&p->ts[i-1],key,sizeof(key))){
                    o.closed=0;o.keys.known=0;return o;
                }
                gp_d_keys_add(&o.keys,key);
            }
        }
        return o;
    }
    if(p->ts[begin].kind==GP_IDENT&&gp_d_is(p,begin+1,"(")&&
       gp_d_match(p,begin+1)==end-1){
        const char* name=p->ts[begin].s;
        if(gp_d_var(sc,name,0)>=0)return o; /* shadowed builtin: local */
        if(!strcmp(name,"map")&&end==begin+3){
            o.closed=1;o.is_map=1;o.keys.known=1;return o;
        }
        if(!strcmp(name,"set")&&begin+4<end&&
           p->ts[begin+2].kind==GP_IDENT&&gp_d_is(p,begin+3,",")){
            int v=gp_d_var(sc,p->ts[begin+2].s,0);
            int key_end=gp_d_expr_end(p,begin+4,end-1);
            char key[64];
            if(v>=0&&key_end==begin+5&&
               gp_d_key(&p->ts[begin+4],key,sizeof(key))){
                GpDGroup* g=&sc->groups[sc->vars[v].group];
                o.keys=g->keys;o.closed=g->closed;o.is_map=1;
                o.alias_var=v;
                gp_d_keys_add(&o.keys,key);
                return o;
            }
            return o;
        }
        if(!strncmp(name,"try_",4)&&
           strcmp(name,"try_sqlite_available")){
            o.closed=1;o.is_map=1;gp_d_result_keys(&o.keys);return o;
        }
        GpDType* ty=gp_d_find_type(sc,name);
        if(ty){snprintf(o.record,sizeof(o.record),"%s",ty->name);
            return o;}
        GpDFn* f=gp_d_find_fn(sc,name);
        if(f){
            if(f->summary.known){
                o.keys=f->summary;o.closed=1;o.is_map=1;
            }
            if(gp_d_find_type(sc,f->ret))
                snprintf(o.record,sizeof(o.record),"%s",f->ret);
            else if(!strcmp(f->ret,"map"))o.is_map=1;
            return o;
        }
    }
    return o;
}
static void gp_d_merge_origin(GpDScope* sc,int v,GpDOrigin* o,int at){
    GpDGroup* g=&sc->groups[sc->vars[v].group];
    if(o->alias_var>=0&&o->alias_var!=v&&
       sc->vars[o->alias_var].group!=sc->vars[v].group){
        /* alias: one object, one group */
        int from=sc->vars[o->alias_var].group;
        int to=sc->vars[v].group;
        GpDGroup* fg=&sc->groups[from];
        gp_d_keys_union(&g->keys,&fg->keys);
        g->closed=(g->closed||!g->has_origin)&&
                  (fg->closed||!fg->has_origin);
        g->has_origin=g->has_origin||fg->has_origin;
        if(fg->escape_at<g->escape_at)g->escape_at=fg->escape_at;
        g->is_map=g->is_map||fg->is_map;
        if(!g->record[0])memcpy(g->record,fg->record,sizeof(g->record));
        for(int i=0;i<sc->nv;++i)
            if(sc->vars[i].group==from)sc->vars[i].group=to;
        return;
    }
    if(!g->has_origin){
        g->keys=o->keys;g->closed=o->closed;g->has_origin=1;
        g->is_map=g->is_map||o->is_map;
        if(o->record[0]&&!g->record[0])
            snprintf(g->record,sizeof(g->record),"%s",o->record);
    }else if(o->closed){
        gp_d_keys_union(&g->keys,&o->keys);
        g->is_map=g->is_map||o->is_map;
        if(o->record[0]&&strcmp(g->record,o->record)&&
           !g->record_annotated)g->record[0]=0;
    }else if(at<g->escape_at)g->escape_at=at;
}
static void gp_d_annotate(GpDScope* sc,int v,const char* type){
    if(!type||!type[0])return;
    snprintf(sc->vars[v].annotation,64,"%.63s",type);
    GpDGroup* g=&sc->groups[sc->vars[v].group];
    if(!strcmp(type,"map")){g->is_map=1;g->map_annotated=1;}
    else if(gp_d_find_type(sc,type)){
        snprintf(g->record,sizeof(g->record),"%s",type);
        g->record_annotated=1;
    }
}
static void gp_d_collect_scope(GpDScope* sc,GpDFn* self){
    GPParser* p=sc->p;
    if(self)for(int i=0;i<self->nparams;++i){
        int v=gp_d_var(sc,self->params[i],1);
        if(v>=0){
            gp_d_annotate(sc,v,self->ptypes[i]);
            GpDGroup* g=&sc->groups[sc->vars[v].group];
            g->has_origin=1;g->closed=0;
            g->escape_at=sc->begin;
        }
    }
    for(int i=sc->begin;i<sc->end;++i){
        if(gp_d_skip(sc,i))continue;
        GPToken* t=&p->ts[i];
        if(t->kind==GP_IDENT&&(!strcmp(t->s,"let")||!strcmp(t->s,"var"))&&
           i+1<sc->end&&p->ts[i+1].kind==GP_IDENT){
            int v=gp_d_var(sc,p->ts[i+1].s,1);
            int j=i+2;char type[64];type[0]=0;
            if(gp_d_is(p,j,":")&&j+1<sc->end){
                snprintf(type,sizeof(type),"%.63s",p->ts[j+1].s);j+=2;
            }
            if(v>=0){
                gp_d_annotate(sc,v,type);
                if(gp_d_is(p,j,"=")){
                    int end=gp_d_expr_end(p,j+1,sc->end);
                    GpDOrigin o=gp_d_classify(sc,j+1,end);
                    gp_d_merge_origin(sc,v,&o,i);
                }
            }
            continue;
        }
        if(t->kind==GP_IDENT&&!strcmp(t->s,"for")&&i+1<sc->end&&
           p->ts[i+1].kind==GP_IDENT){
            int v=gp_d_var(sc,p->ts[i+1].s,1);
            if(v>=0){
                GpDGroup* g=&sc->groups[sc->vars[v].group];
                if(i<g->escape_at)g->escape_at=i;
            }
            if(gp_d_is(p,i+2,",")&&i+3<sc->end&&
               p->ts[i+3].kind==GP_IDENT){
                int v2=gp_d_var(sc,p->ts[i+3].s,1);
                if(v2>=0){
                    GpDGroup* g=&sc->groups[sc->vars[v2].group];
                    if(i<g->escape_at)g->escape_at=i;
                }
            }
            continue;
        }
        /* assignment name = expr; (statement position) */
        if(t->kind==GP_IDENT&&gp_d_is(p,i+1,"=")&&
           (i==sc->begin||gp_d_is(p,i-1,";")||gp_d_is(p,i-1,"{")||
            gp_d_is(p,i-1,"}")||gp_d_is(p,i-1,"else"))){
            int v=gp_d_var(sc,t->s,1);
            if(v>=0){
                int end=gp_d_expr_end(p,i+2,sc->end);
                GpDOrigin o=gp_d_classify(sc,i+2,end);
                gp_d_merge_origin(sc,v,&o,i);
            }
            continue;
        }
        /* set(m,"k",v) adds a key; set(m,dynamic,v) escapes */
        if(t->kind==GP_IDENT&&!strcmp(t->s,"set")&&
           gp_d_var(sc,"set",0)<0&&
           gp_d_is(p,i+1,"(")&&i+3<sc->end&&
           p->ts[i+2].kind==GP_IDENT&&gp_d_is(p,i+3,",")){
            int v=gp_d_var(sc,p->ts[i+2].s,0);
            if(v>=0){
                GpDGroup* g=&sc->groups[sc->vars[v].group];
                int key_end=gp_d_expr_end(p,i+4,sc->end);
                char key[64];
                if(key_end==i+5&&gp_d_key(&p->ts[i+4],key,sizeof(key)))
                    gp_d_keys_add(&g->keys,key);
                else if(i<g->escape_at)g->escape_at=i;
                g->is_map=1;
            }
            continue;
        }
        /* m["k"] = v / m["k"] += v adds; m[dynamic] = v escapes */
        if(t->kind==GP_IDENT&&gp_d_is(p,i+1,"[")&&i+3<sc->end&&
           gp_d_is(p,i+3,"]")&&
           (gp_d_is(p,i+4,"=")||gp_d_is(p,i+4,"+=")||
            gp_d_is(p,i+4,"-=")||gp_d_is(p,i+4,"*=")||
            gp_d_is(p,i+4,"/=")||gp_d_is(p,i+4,"%="))){
            int v=gp_d_var(sc,t->s,0);
            if(v>=0){
                GpDGroup* g=&sc->groups[sc->vars[v].group];
                char key[64];
                if(gp_d_key(&p->ts[i+2],key,sizeof(key)))
                    gp_d_keys_add(&g->keys,key);
                else if(i<g->escape_at)g->escape_at=i;
            }
            continue;
        }
    }
}
static int gp_d_pure_call(GpDScope* sc,const char* name,int arg){
    if(gp_d_var(sc,name,0)>=0)return 0; /* shadowed: not the builtin */
    if(!strcmp(name,"print")||!strcmp(name,"str")||
       !strcmp(name,"type")||!strcmp(name,"len")||
       !strcmp(name,"keys"))return 1;
    if((!strcmp(name,"get")||!strcmp(name,"has")||
        !strcmp(name,"set"))&&arg==0)return 1;
    return 0;
}
static void gp_d_escape_scan(GpDScope* sc){
    GPParser* p=sc->p;
    /* lambda parameters shadow outer names */
    for(int i=sc->begin;i<sc->end;++i){
        if(gp_d_skip(sc,i))continue;
        if(p->ts[i].kind==GP_IDENT&&!strcmp(p->ts[i].s,"fn")&&
           gp_d_is(p,i+1,"(")){
            int close=gp_d_match(p,i+1);
            if(close<0)continue;
            int expect_param=1;
            for(int k=i+2;k<close;++k){
                if(expect_param&&p->ts[k].kind==GP_IDENT){
                    int v=gp_d_var(sc,p->ts[k].s,0);
                    if(v>=0){
                        GpDGroup* g=&sc->groups[sc->vars[v].group];
                        if(i<g->escape_at)g->escape_at=i;
                    }
                    expect_param=0;
                }else if(gp_d_is(p,k,","))expect_param=1;
            }
        }
    }
    typedef struct{char call[64];int arg,kind;} GpDFrame;
    GpDFrame stack[128];int sp=0;
    for(int i=sc->begin;i<sc->end;++i){
        if(gp_d_skip(sc,i))continue;
        GPToken* t=&p->ts[i];
        if(gp_d_is(p,i,"(")||gp_d_is(p,i,"[")||gp_d_is(p,i,"{")){
            if(sp<128){
                stack[sp].call[0]=0;stack[sp].arg=0;
                stack[sp].kind=t->s[0];
                if(t->s[0]=='('&&i>sc->begin&&
                   p->ts[i-1].kind==GP_IDENT)
                    snprintf(stack[sp].call,64,"%.63s",p->ts[i-1].s);
                sp++;
            }
            continue;
        }
        if(gp_d_is(p,i,")")||gp_d_is(p,i,"]")||gp_d_is(p,i,"}")){
            if(sp>0)sp--;
            continue;
        }
        if(gp_d_is(p,i,",")&&sp>0&&stack[sp-1].kind=='('){
            stack[sp-1].arg++;continue;
        }
        if(t->kind!=GP_IDENT)continue;
        int v=gp_d_var(sc,t->s,0);
        if(v<0)continue;
        GpDGroup* g=&sc->groups[sc->vars[v].group];
        if(!g->closed&&!g->record[0]&&!g->is_map)continue;
        /* declaration / field / annotation / access / assignment */
        if(i>sc->begin&&(!strcmp(p->ts[i-1].s,"let")||
           !strcmp(p->ts[i-1].s,"var")||gp_d_is(p,i-1,".")||
           gp_d_is(p,i-1,":")))continue;
        if(gp_d_is(p,i+1,"[")||gp_d_is(p,i+1,"."))continue;
        if(gp_d_is(p,i+1,"=")||gp_d_is(p,i+1,"+=")||
           gp_d_is(p,i+1,"-=")||gp_d_is(p,i+1,"*=")||
           gp_d_is(p,i+1,"/=")||gp_d_is(p,i+1,"%="))continue;
        if(gp_d_is(p,i+1,"(")){ /* called as a value: escapes */
            if(i<g->escape_at)g->escape_at=i;
            continue;
        }
        /* bare occurrence: allowed only in pure/read positions */
        int allowed=0;
        if(sp>0&&stack[sp-1].kind=='('&&
           gp_d_pure_call(sc,stack[sp-1].call,stack[sp-1].arg))
            allowed=1;
        else if(sp>0&&stack[sp-1].kind=='[')allowed=0;
        else if(i>sc->begin&&!strcmp(p->ts[i-1].s,"return")&&
                gp_d_is(p,i+1,";"))allowed=1;
        else if(i>sc->begin&&gp_d_is(p,i-1,"=")&&
                (gp_d_is(p,i+1,";")||gp_d_is(p,i+1,",")))allowed=1;
        else if((i>sc->begin&&(gp_d_is(p,i-1,"==")||
                  gp_d_is(p,i-1,"!=")))||
                gp_d_is(p,i+1,"==")||gp_d_is(p,i+1,"!="))allowed=1;
        else if(i>sc->begin&&(!strcmp(p->ts[i-1].s,"not")||
                gp_d_is(p,i-1,"!")||!strcmp(p->ts[i-1].s,"in")))
            allowed=1;
        else if((i>sc->begin&&((gp_d_is(p,i-1,"(")&&i>=sc->begin+2&&
                  (!strcmp(p->ts[i-2].s,"if")||
                   !strcmp(p->ts[i-2].s,"while")))||
                  !strcmp(p->ts[i-1].s,"if")||
                  !strcmp(p->ts[i-1].s,"while")))&&
                (gp_d_is(p,i+1,")")||gp_d_is(p,i+1,"{")||
                 /* gp_d_is, not strcmp on ts[i+1].s: at EOF the
                  * sentinel token has s==NULL (fuzz case 924). */
                 gp_d_is(p,i+1,"and")||
                 gp_d_is(p,i+1,"or")))allowed=1;
        if(!allowed&&i<g->escape_at)g->escape_at=i;
    }
}
static GpDKeys gp_d_summary(GpDScope* sc){
    GPParser* p=sc->p;
    GpDKeys out;memset(&out,0,sizeof(out));
    int seen=0;
    for(int i=sc->begin;i<sc->end;++i){
        if(gp_d_skip(sc,i))continue;
        if(p->ts[i].kind==GP_IDENT&&!strcmp(p->ts[i].s,"fn")&&
           gp_d_is(p,i+1,"(")){
            /* lambda body: its returns are not this function's */
            int close=gp_d_match(p,i+1);
            if(close>0){
                int j=close+1;
                if(gp_d_is(p,j,"->"))j+=2;
                if(gp_d_is(p,j,"{")){
                    int body_close=gp_d_match(p,j);
                    if(body_close>0){i=body_close;continue;}
                }
            }
        }
        if(p->ts[i].kind!=GP_IDENT||strcmp(p->ts[i].s,"return"))
            continue;
        int end=gp_d_expr_end(p,i+1,sc->end);
        if(end==i+1){out.known=0;return out;}
        GpDOrigin o=gp_d_classify(sc,i+1,end);
        if(!o.closed){out.known=0;return out;}
        if(!seen){out=o.keys;out.known=1;seen=1;}
        else{
            GpDKeys inter;memset(&inter,0,sizeof(inter));
            inter.known=1;
            for(int k=0;k<out.n;++k)
                if(gp_d_keys_has(&o.keys,out.keys[k]))
                    gp_d_keys_add(&inter,out.keys[k]);
            out=inter;
        }
        i=end;
    }
    if(!seen)out.known=0;
    return out;
}
static void gp_d_fail_key(GPParser* p,const char* var,const char* key,
                          GpDKeys* keys,int at){
    char sugg[64];
    if(!gp_d_suggest(key,keys->keys,keys->n,sugg))return;
    char msg[1024];p->pos=at;
    snprintf(msg,sizeof(msg),
        "unknown map key '%.63s' on '%.63s', did you mean '%.63s'? "
        "(absent key reads as nil; use has(%.63s,\"%.63s\") to probe) "
        "repair:{\"action\":\"replace_token\",\"find\":\"\\\"%.63s\\\"\","
        "\"text\":\"\\\"%.63s\\\"\"}",
        key,var,sugg,var,key,key,sugg);
    gp_fail(p,msg);
}
static void gp_d_fail_dot_map(GPParser* p,const char* var,
                              const char* field,GpDKeys* keys,int at){
    char sugg[64];const char* use=field;
    if(keys&&!gp_d_keys_has(keys,field)&&
       gp_d_suggest(field,keys->keys,keys->n,sugg))use=sugg;
    char msg[1024];p->pos=at;
    if(use!=field)
        snprintf(msg,sizeof(msg),
            "field access '.%.63s' on map '%.63s', did you mean "
            "'%.63s'? use %.63s[\"%.63s\"] "
            "repair:{\"action\":\"replace_token\",\"find\":\".%.63s\","
            "\"text\":\"[\\\"%.63s\\\"]\"}",
            field,var,use,var,use,field,use);
    else
        snprintf(msg,sizeof(msg),
            "field access '.%.63s' on map '%.63s': use %.63s[\"%.63s\"] "
            "repair:{\"action\":\"replace_token\",\"find\":\".%.63s\","
            "\"text\":\"[\\\"%.63s\\\"]\"}",
            field,var,var,field,field,field);
    gp_fail(p,msg);
}
static void gp_d_fail_record_index(GPParser* p,const char* var,
                                   GpDType* ty,const char* key,int at){
    char sugg[64];const char* use=NULL;
    for(int i=0;i<ty->nfields;++i)
        if(!strcmp(ty->fields[i],key))use=key;
    if(!use&&gp_d_suggest(key,ty->fields,ty->nfields,sugg))use=sugg;
    char msg[1024];p->pos=at;
    if(use)
        snprintf(msg,sizeof(msg),
            "indexing record '%.63s' (%.63s) with [\"%.63s\"], "
            "did you mean %.63s.%.63s? "
            "repair:{\"action\":\"replace_token\","
            "\"find\":\"[\\\"%.63s\\\"]\",\"text\":\".%.63s\"}",
            var,ty->name,key,var,use,key,use);
    else
        snprintf(msg,sizeof(msg),
            "indexing record '%.63s' (%.63s) with [\"%.63s\"]: "
            "records use .field access "
            "repair:{\"action\":\"hint\",\"text\":\"use %.63s.<field>\"}",
            var,ty->name,key,var);
    gp_fail(p,msg);
}
static void gp_d_read_scan(GpDScope* sc){
    GPParser* p=sc->p;
    for(int i=sc->begin;i<sc->end;++i){
        if(gp_d_skip(sc,i))continue;
        GPToken* t=&p->ts[i];
        if(t->kind!=GP_IDENT)continue;
        /* get(m,"k") / has(m,"k") */
        if((!strcmp(t->s,"get")||!strcmp(t->s,"has"))&&
           gp_d_is(p,i+1,"(")&&i+5<sc->end&&
           p->ts[i+2].kind==GP_IDENT&&gp_d_is(p,i+3,",")&&
           gp_d_is(p,i+5,")")){
            char key[64];
            int v=gp_d_var(sc,p->ts[i+2].s,0);
            if(v>=0&&gp_d_key(&p->ts[i+4],key,sizeof(key))){
                GpDGroup* g=&sc->groups[sc->vars[v].group];
                GpDType* ty=g->record[0]?
                    gp_d_find_type(sc,g->record):NULL;
                if(ty&&(g->record_annotated||i<g->escape_at))
                    gp_d_fail_record_index(p,p->ts[i+2].s,ty,key,i+4);
                else if(g->closed&&i<g->escape_at&&
                        !gp_d_keys_has(&g->keys,key))
                    gp_d_fail_key(p,p->ts[i+2].s,key,&g->keys,i+4);
            }
            continue;
        }
        int v=gp_d_var(sc,t->s,0);
        if(v>=0&&!(i>sc->begin&&gp_d_is(p,i-1,"."))){
            GpDGroup* g=&sc->groups[sc->vars[v].group];
            /* m["k"] read (not creation m["k"] = v) */
            if(gp_d_is(p,i+1,"[")&&i+3<sc->end&&gp_d_is(p,i+3,"]")){
                char key[64];
                int write=gp_d_is(p,i+4,"=");
                if(!write&&gp_d_key(&p->ts[i+2],key,sizeof(key))){
                    GpDType* ty=g->record[0]?
                        gp_d_find_type(sc,g->record):NULL;
                    if(ty&&(g->record_annotated||i<g->escape_at))
                        gp_d_fail_record_index(p,t->s,ty,key,i+2);
                    else if(g->closed&&i<g->escape_at&&
                            !gp_d_keys_has(&g->keys,key))
                        gp_d_fail_key(p,t->s,key,&g->keys,i+2);
                }
                continue;
            }
            /* m.field */
            if(gp_d_is(p,i+1,".")&&i+2<sc->end&&
               p->ts[i+2].kind==GP_IDENT){
                const char* field=p->ts[i+2].s;
                GpDType* ty=g->record[0]?
                    gp_d_find_type(sc,g->record):NULL;
                if(ty&&(g->record_annotated||i<g->escape_at)){
                    int found=0;
                    for(int k=0;k<ty->nfields;++k)
                        if(!strcmp(ty->fields[k],field))found=1;
                    if(!found){
                        char sugg[64];char msg[1024];p->pos=i+2;
                        if(gp_d_suggest(field,ty->fields,
                                        ty->nfields,sugg))
                            snprintf(msg,sizeof(msg),
                                "unknown record field '%.63s' on %.63s, "
                                "did you mean '%.63s'? "
                                "repair:{\"action\":\"replace_token\","
                                "\"find\":\"%.63s\",\"text\":\"%.63s\"}",
                                field,ty->name,sugg,field,sugg);
                        else
                            snprintf(msg,sizeof(msg),
                                "unknown record field '%.63s' on %.63s "
                                "repair:{\"action\":\"hint\",\"text\":"
                                "\"check the field name against the "
                                "type declaration\"}",
                                field,ty->name);
                        gp_fail(p,msg);
                    }
                }else if((g->is_map||g->closed)&&
                         (g->map_annotated||i<g->escape_at)){
                    gp_d_fail_dot_map(p,t->s,field,
                        g->closed?&g->keys:NULL,i+2);
                }
                continue;
            }
        }
        /* direct call result: f(...)["k"] / f(...).field */
        if(gp_d_is(p,i+1,"(")&&
           !(i>sc->begin&&gp_d_is(p,i-1,"."))){
            int close=gp_d_match(p,i+1);
            if(close<0||close+1>=sc->end)continue;
            GpDOrigin o;
            if(gp_d_is(p,close+1,"[")&&close+3<sc->end&&
               gp_d_is(p,close+3,"]")){
                char key[64];
                if(!gp_d_key(&p->ts[close+2],key,sizeof(key)))
                    continue;
                o=gp_d_classify(sc,i,close+1);
                if(o.record[0]){
                    GpDType* ty=gp_d_find_type(sc,o.record);
                    if(ty)gp_d_fail_record_index(p,t->s,ty,key,close+2);
                }else if(o.closed&&!gp_d_keys_has(&o.keys,key)){
                    char label[80];
                    snprintf(label,sizeof(label),"%.63s()",t->s);
                    gp_d_fail_key(p,label,key,&o.keys,close+2);
                }
            }else if(gp_d_is(p,close+1,".")&&close+2<sc->end&&
                     p->ts[close+2].kind==GP_IDENT){
                const char* field=p->ts[close+2].s;
                o=gp_d_classify(sc,i,close+1);
                if(o.record[0]){
                    GpDType* ty=gp_d_find_type(sc,o.record);
                    if(ty){
                        int found=0;
                        for(int k=0;k<ty->nfields;++k)
                            if(!strcmp(ty->fields[k],field))found=1;
                        if(!found){
                            char sugg[64];char msg[1024];
                            p->pos=close+2;
                            if(gp_d_suggest(field,ty->fields,
                                            ty->nfields,sugg))
                                snprintf(msg,sizeof(msg),
                                    "unknown record field '%.63s' on "
                                    "%.63s, did you mean '%.63s'? "
                                    "repair:{\"action\":"
                                    "\"replace_token\",\"find\":"
                                    "\"%.63s\",\"text\":\"%.63s\"}",
                                    field,ty->name,sugg,field,sugg);
                            else
                                snprintf(msg,sizeof(msg),
                                    "unknown record field '%.63s' on "
                                    "%.63s",field,ty->name);
                            gp_fail(p,msg);
                        }
                    }
                }else if(o.is_map||o.closed){
                    gp_d_fail_dot_map(p,t->s,field,
                        o.closed?&o.keys:NULL,close+2);
                }
            }
        }
    }
}
static void gp_d_analyze(GPParser* p,GpDFn* fns,int nf,
                         GpDType* types,int nt,GpDFn* self,
                         int pseudo,int read_check,
                         GpDKeys* summary_out){
    GpDScope sc;memset(&sc,0,sizeof(sc));
    sc.p=p;sc.fns=fns;sc.nf=nf;sc.types=types;sc.nt=nt;
    sc.pseudo=pseudo;
    sc.begin=self?self->body_begin:0;
    sc.end=self?self->body_end:p->size;
    int decls=16;
    for(int i=sc.begin;i<sc.end;++i){
        if(gp_d_skip(&sc,i))continue;
        if(p->ts[i].kind==GP_IDENT&&
           (!strcmp(p->ts[i].s,"let")||!strcmp(p->ts[i].s,"var")||
            !strcmp(p->ts[i].s,"for")))decls++;
    }
    if(self)decls+=self->nparams;
    if(decls>512){ /* conservative: skip huge scopes */
        if(summary_out)memset(summary_out,0,sizeof(GpDKeys));
        return;
    }
    sc.maxv=decls+16;
    sc.vars=(GpDVar*)calloc((size_t)sc.maxv,sizeof(GpDVar));
    sc.groups=(GpDGroup*)calloc((size_t)sc.maxv,sizeof(GpDGroup));
    if(!sc.vars||!sc.groups)gp_fail(p,"out of memory in key check");
    gp_d_collect_scope(&sc,self);
    gp_d_escape_scan(&sc);
    if(summary_out)*summary_out=gp_d_summary(&sc);
    if(read_check)gp_d_read_scan(&sc);
    free(sc.vars);free(sc.groups);
}
static void gp_d_key_check(GPParser* p){
    GpDFn* fns;GpDType* types;int nf,nt;
    gp_d_collect(p,&fns,&nf,&types,&nt);
    /* Return-key summaries to a fixpoint (result_ok -> parse_json
     * -> schema_from_json chains), then one checked pass. */
    for(int iter=0;iter<12;++iter){
        int changed=0;
        for(int i=0;i<nf;++i){
            GpDKeys summary;
            gp_d_analyze(p,fns,nf,types,nt,&fns[i],0,0,&summary);
            if(summary.known!=fns[i].summary.known||
               summary.n!=fns[i].summary.n||
               memcmp(summary.keys,fns[i].summary.keys,
                      sizeof(summary.keys))){
                fns[i].summary=summary;changed=1;
            }
        }
        if(!changed)break;
    }
    int has_main=0;
    for(int i=0;i<nf;++i){
        if(!strcmp(fns[i].name,"main"))has_main=1;
        gp_d_analyze(p,fns,nf,types,nt,&fns[i],0,1,NULL);
    }
    if(!has_main) /* script top level */
        gp_d_analyze(p,fns,nf,types,nt,NULL,1,1,NULL);
    gp_release_if_tracked(p,fns);
    gp_release_if_tracked(p,types);
}

/* ---- FFI front: handle / bytes / out handle in native fn --------
 * The capability pass (nod3_capabilities.h) parses native
 * declarations and knows only num/int/bool/str/nil, including the
 * Leva5 known libc/libm signature table. Rather than fork that
 * parser, this pass runs BEFORE it: it records each declaration as
 * written in p->native_orig and rewrites the new type tokens to the
 * closest legacy type (handle/out handle -> int, bytes -> str), so
 * arity, base-name, capability, agent-refusal and known-signature
 * category checks all run unchanged (int and str are exactly the
 * two legacy spellings of a C pointer). The postprocess below then
 * restores the declared types, adds the pointer-category checks the
 * legacy spellings cannot express, and derives the caller-visible
 * signature. Malformed declarations are left untouched here so the
 * capability pass reports them with its own messages. */
static int gp_ffi_is(GPParser* p,int at,const char* s){
    return at>=0&&at<p->size&&p->ts[at].kind!=GP_STRING&&
           !strcmp(p->ts[at].s,s);
}
static void gp_native_ffi_preprocess(GPParser* p){
    unsigned char* deleted=(unsigned char*)gp_temp(p,(size_t)p->size+1);
    memset(deleted,0,(size_t)p->size+1);
    int any_deleted=0,depth=0;
    for(int i=0;i<p->size;++i){
        if(gp_ffi_is(p,i,"{")){depth++;continue;}
        if(gp_ffi_is(p,i,"}")){depth--;continue;}
        if(depth!=0||!gp_ffi_is(p,i,"native")||
           !gp_ffi_is(p,i+1,"fn")||i+3>=p->size||
           p->ts[i+2].kind!=GP_IDENT||!gp_ffi_is(p,i+3,"("))
            continue;
        /* Find the matching ')' and the '->' return type; bail out
         * (leave for the capability pass) on any other shape. */
        int close=-1,par=0;
        for(int j=i+3;j<p->size;++j){
            if(gp_ffi_is(p,j,"("))par++;
            else if(gp_ffi_is(p,j,")")){if(--par==0){close=j;break;}}
            else if(gp_ffi_is(p,j,";")||gp_ffi_is(p,j,"{"))break;
        }
        if(close<0||!gp_ffi_is(p,close+1,"->")||close+2>=p->size||
           p->ts[close+2].kind!=GP_IDENT)
            continue;
        if(p->n_native_orig>=GP_MAXNATIVE)continue;
        GPNativeOrig* rec=&p->native_orig[p->n_native_orig];
        memset(rec,0,sizeof(*rec));
        gp_copy_checked(p,rec->name,sizeof(rec->name),p->ts[i+2].s);
        /* Parameters: name ':' type, comma separated. */
        int ok=1,j=i+4;
        if(!gp_ffi_is(p,j,")")){
            for(;;){
                if(rec->nargs>=8||j>=close||
                   p->ts[j].kind!=GP_IDENT||!gp_ffi_is(p,j+1,":")||
                   j+2>=p->size||p->ts[j+2].kind!=GP_IDENT){ok=0;break;}
                int at=j+2;
                if(gp_ffi_is(p,at,"out")){
                    if(!gp_ffi_is(p,at+1,"handle")){
                        p->pos=at;
                        gp_fail(p,"native out parameter must be "
                            "'out handle' repair:{\"action\":\"hint\","
                            "\"text\":\"only an opaque handle can be "
                            "returned through an out parameter\"}");
                    }
                    gp_copy_checked(p,rec->types[rec->nargs],
                                    sizeof(rec->types[0]),"handle");
                    rec->out_mask|=1<<rec->nargs;
                    gp_token_set(p,&p->ts[at],"int");
                    deleted[at+1]=1;any_deleted=1;
                    j=at+2;
                }else{
                    gp_copy_checked(p,rec->types[rec->nargs],
                                    sizeof(rec->types[0]),p->ts[at].s);
                    if(gp_ffi_is(p,at,"handle")||
                       gp_ffi_is(p,at,"i32"))
                        gp_token_set(p,&p->ts[at],"int");
                    else if(gp_ffi_is(p,at,"bytes"))
                        gp_token_set(p,&p->ts[at],"str");
                    else if(gp_ffi_is(p,at,"f32"))
                        gp_token_set(p,&p->ts[at],"num");
                    j=at+1;
                }
                rec->nargs++;
                if(gp_ffi_is(p,j,",")){j++;continue;}
                if(j==close)break;
                ok=0;break;
            }
        }
        if(!ok)continue;
        int ret_at=close+2;
        if(gp_ffi_is(p,ret_at,"bytes")){
            p->pos=ret_at;
            gp_fail(p,"native bytes return is not supported (the "
                "length is unknown) repair:{\"action\":\"hint\","
                "\"text\":\"return handle and read through a "
                "declared length, or return str for C strings\"}");
        }
        if(gp_ffi_is(p,ret_at,"out")){
            p->pos=ret_at;
            gp_fail(p,"native return type cannot be 'out handle' "
                "repair:{\"action\":\"hint\",\"text\":\"declare "
                "the out parameter and a plain return type\"}");
        }
        gp_copy_checked(p,rec->ret,sizeof(rec->ret),p->ts[ret_at].s);
        if(gp_ffi_is(p,ret_at,"handle")||gp_ffi_is(p,ret_at,"i32"))
            gp_token_set(p,&p->ts[ret_at],"int");
        else if(gp_ffi_is(p,ret_at,"f32"))
            gp_token_set(p,&p->ts[ret_at],"num");
        p->n_native_orig++;
        i=close+2;
    }
    if(any_deleted){
        int write=0;
        for(int i=0;i<p->size;++i)
            if(!deleted[i])p->ts[write++]=p->ts[i];
        p->size=write;
    }
}
/* Known libc/libm parameters the callee WRITES through: bytes is an
 * input-only copy, so declaring it there would silently lose the
 * output. "symbol:index" into the known signature's parameters. */
static const char* gp_native_bytes_output_table[]={
    "fread:0","fgets:0","memcpy:0","memmove:0","memset:0",
    "strcpy:0","strncpy:0","strcat:0","strncat:0","strtok:0",
    "read:1","recv:1","getcwd:0","sprintf:0","snprintf:0",
    "realpath:1","readlink:1","pipe:0","wait:0","waitpid:1",
    "timespec_get:0","clock_gettime:1","frexp:1","modf:1",
    "remquo:2","strtol:1","strtoll:1","strtoul:1","strtoull:1",
    "strtod:1","strtof:1","strtold:1","getaddrinfo:3",
    "accept:1","accept:2","getsockopt:3","getsockopt:4",NULL};
static void gp_native_ffi_postprocess(GPParser* p){
    for(int i=0;i<p->n_native_decls;++i){
        GPNativeDecl* d=&p->native_decls[i];
        GPNativeOrig* rec=NULL;
        for(int k=0;k<p->n_native_orig;++k)
            if(!strcmp(p->native_orig[k].name,d->name)){rec=&p->native_orig[k];break;}
        if(!rec){
            /* No record (shape the preprocess left alone but the
             * capability pass accepted): declared == legacy. */
            gp_copy_checked(p,d->orig_ret,sizeof(d->orig_ret),d->ret);
            d->orig_nargs=d->nargs;d->out_mask=0;
            for(int j=0;j<d->nargs;++j)
                gp_copy_checked(p,d->orig_types[j],
                                sizeof(d->orig_types[0]),d->types[j]);
            continue;
        }
        gp_copy_checked(p,d->orig_ret,sizeof(d->orig_ret),rec->ret);
        d->orig_nargs=rec->nargs;d->out_mask=rec->out_mask;
        for(int j=0;j<rec->nargs;++j)
            gp_copy_checked(p,d->orig_types[j],
                            sizeof(d->orig_types[0]),rec->types[j]);
        /* Pointer-category checks the legacy spellings cannot say:
         * against a known signature, handle/bytes/out must land on
         * a true pointer parameter/return, and bytes must not be
         * an output buffer. */
        if(d->known[0]){
            int bad=0;
            if(!strcmp(d->orig_ret,"handle")&&d->known[0]!='p')bad=1;
            if(!strcmp(d->orig_ret,"i32")&&d->known[0]!='i')bad=1;
            if(!strcmp(d->orig_ret,"f32")&&d->known[0]!='f')bad=1;
            for(int j=0;j<d->orig_nargs&&!bad;++j){
                const char* t=d->orig_types[j];
                if((!strcmp(t,"handle")||!strcmp(t,"bytes"))&&
                   d->known[2+j]!='p')bad=1;
                if(!strcmp(t,"i32")&&d->known[2+j]!='i')bad=1;
                if(!strcmp(t,"f32")&&d->known[2+j]!='f')bad=1;
            }
            if(bad){
                char msg[384];
                snprintf(msg,sizeof(msg),
                    "native signature mismatch: \"%.63s\" from "
                    "\"%.63s\" has no pointer there; handle/bytes/"
                    "out handle/i32/f32 need the matching C type "
                    "(known libc/libm signature: fix the declaration)",
                    d->symbol,d->lib);
                snprintf(p->error,sizeof(p->error),"%.160s:%d:1: %.300s",
                         d->file_id>=0&&d->file_id<p->files?
                             p->filenames[d->file_id]:"<source>",
                         d->line,msg);
                longjmp(p->abort,1);
            }
            for(int k=0;gp_native_bytes_output_table[k];++k){
                const char* entry=gp_native_bytes_output_table[k];
                size_t n=strlen(d->symbol);
                if(strncmp(entry,d->symbol,n)||entry[n]!=':')continue;
                int at=entry[n+1]-'0';
                if(at<d->orig_nargs&&
                   !strcmp(d->orig_types[at],"bytes")){
                    char msg[448];
                    snprintf(msg,sizeof(msg),
                        "native bytes parameter %d of \"%.63s\" is an "
                        "output buffer in C; bytes is input-only and "
                        "the writes would be lost repair:{\"action\":"
                        "\"hint\",\"text\":\"declare handle (e.g. "
                        "from malloc) for output buffers\"}",
                        at+1,d->symbol);
                    snprintf(p->error,sizeof(p->error),
                             "%.160s:%d:1: %.300s",
                             d->file_id>=0&&d->file_id<p->files?
                                 p->filenames[d->file_id]:"<source>",
                             d->line,msg);
                    longjmp(p->abort,1);
                }
            }
        }
        /* Caller-visible signature: out parameters are not passed;
         * their handles come back in the result (a lone out with a
         * nil return IS the result, otherwise a list: declared
         * return first when non-nil, then each out handle). */
        int outs=0;
        for(int j=0;j<d->orig_nargs;++j)
            if(d->out_mask&(1<<j))outs++;
        int write=0;
        for(int j=0;j<d->orig_nargs;++j){
            if(d->out_mask&(1<<j))continue;
            if(write!=j){
                gp_copy_checked(p,d->params[write],
                                sizeof(d->params[0]),d->params[j]);
            }
            gp_copy_checked(p,d->types[write],sizeof(d->types[0]),
                            d->orig_types[j]);
            write++;
        }
        d->nargs=write;
        if(!outs)
            gp_copy_checked(p,d->ret,sizeof(d->ret),d->orig_ret);
        else if(outs==1&&!strcmp(d->orig_ret,"nil"))
            gp_copy_checked(p,d->ret,sizeof(d->ret),"handle");
        else
            gp_copy_checked(p,d->ret,sizeof(d->ret),"list");
    }
}
static void gp_rewrite_namespaces(GPParser* p){
    gp_mark_local_calls(p);
    gp_d_cap_preprocess(p);
    gp_native_ffi_preprocess(p);
    gp_capabilities_process(p);
    gp_native_ffi_postprocess(p);
    gp_d_cap_postprocess(p);
    GPNamespaceSymbol* definitions=(GPNamespaceSymbol*)gp_temp(p,
        (size_t)(GP_MAXFUNC+GP_MAXGRAPH+GP_MAXTYPE)*sizeof(GPNamespaceSymbol));
    int nd=0,brace=0;
    for(int i=0;i<p->size;++i){
        GPToken* t=&p->ts[i];
        if(t->file_id<0||t->file_id>=p->files)gp_fail(p,"invalid module source identity");
        const char* ns=p->file_ns[t->file_id];
        if(brace==0 && ns[0]){
            int symbol=-1;
            if((!strcmp(t->s,"fn")||!strcmp(t->s,"type"))&&i+1<p->size)
                symbol=i+1;
            else if(!strcmp(t->s,"graph")&&i+3<p->size &&
                    !strcmp(p->ts[i+2].s,"as"))
                symbol=i+3;
            if(symbol>=0 && p->ts[symbol].kind==GP_IDENT){
                if(nd>=GP_MAXFUNC+GP_MAXGRAPH+GP_MAXTYPE)gp_fail(p,"too many namespace symbols");
                GPNamespaceSymbol* item=&definitions[nd++];
                gp_copy_checked(p,item->ns,sizeof(item->ns),ns);
                gp_copy_checked(p,item->name,sizeof(item->name),p->ts[symbol].s);
                size_t namespace_len=strlen(item->ns), symbol_len=strlen(item->name);
                if(namespace_len+2u+symbol_len>=sizeof(item->mangled))
                    gp_fail(p,"qualified export name too long");
                memcpy(item->mangled,item->ns,namespace_len);
                item->mangled[namespace_len]='_';
                item->mangled[namespace_len+1]='_';
                memcpy(item->mangled+namespace_len+2,item->name,symbol_len+1);
            }
        }
        if(!strcmp(t->s,"{"))brace++;
        else if(!strcmp(t->s,"}"))brace--;
    }
    /* Read from a stable source snapshot: rewriting qualified references
       removes tokens, so in-place lookahead could otherwise read overwritten data. */
    GPToken* original=(GPToken*)gp_temp(p,(size_t)p->size*sizeof(GPToken));
    memcpy(original,p->ts,(size_t)p->size*sizeof(GPToken));
    int write=0;
    for(int i=0;i<p->size;++i){
        GPToken tok=original[i];int file=tok.file_id,rewritten=0;
        if(tok.kind==GP_IDENT&&i+2<p->size&&
           !strcmp(original[i+1].s,".")&&original[i+2].kind==GP_IDENT){
            for(int j=0;j<p->alias_count;++j){
                GPImportAlias* alias=&p->aliases[j];
                if(alias->owner_file!=file||strcmp(alias->alias,tok.s))continue;
                char full[64];
                int n=snprintf(full,sizeof(full),"%s__%s",
                               alias->target_ns,original[i+2].s);
                if(n<0||(size_t)n>=sizeof(full))gp_fail(p,"qualified reference too long");
                gp_token_set(p,&tok,full);
                i+=2;rewritten=1;break;
            }
        }
        if(!rewritten&&tok.kind==GP_IDENT && p->file_ns[file][0] &&
           !(i>0&&!strcmp(original[i-1].s,".")) &&
           !(i+1<p->size&&!strcmp(original[i+1].s,":"))){
            for(int j=0;j<nd;++j){
                GPNamespaceSymbol* item=&definitions[j];
                if(!strcmp(item->ns,p->file_ns[file])&&!strcmp(item->name,tok.s)){
                    gp_token_set(p,&tok,item->mangled);
                    break;
                }
            }
        }
        p->ts[write++]=tok;
    }
    p->size=write;
    gp_release_if_tracked(p,original);
    gp_release_if_tracked(p,definitions);
    gp_d_key_check(p);
    gp_desugar_sugar(p);
    gp_desugar_closures(p);
}
#include "nod3_closure_desugar.h"
/* GP09: input file identity and atomic generated C replacement.
 * A failed compilation or failed write must not destroy an existing source/output.
 * The temporary file lives in the output directory to keep replacement local. */
static int gp_same_existing_file(const char* source,const char* output) {
#if defined(_WIN32)
    HANDLE a=CreateFileA(source,FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    HANDLE b=CreateFileA(output,FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    int same=0;
    if(a!=INVALID_HANDLE_VALUE && b!=INVALID_HANDLE_VALUE){
        BY_HANDLE_FILE_INFORMATION x,y;
        if(GetFileInformationByHandle(a,&x) && GetFileInformationByHandle(b,&y))
            same=x.dwVolumeSerialNumber==y.dwVolumeSerialNumber &&
                x.nFileIndexHigh==y.nFileIndexHigh && x.nFileIndexLow==y.nFileIndexLow;
    }
    if(a!=INVALID_HANDLE_VALUE)CloseHandle(a);
    if(b!=INVALID_HANDLE_VALUE)CloseHandle(b);
    return same;
#else
    struct stat a,b;
    return stat(source,&a)==0 && stat(output,&b)==0 &&
        a.st_dev==b.st_dev && a.st_ino==b.st_ino;
#endif
}
static int gp_write_output_atomic(GPParser* p,const char* output) {
    const size_t output_len=strlen(output);
    if(output_len>SIZE_MAX-64u){
        snprintf(p->error,sizeof(p->error),"output path too long");return 0;
    }
    char* tmp=(char*)malloc(output_len+64u);
    if(!tmp){snprintf(p->error,sizeof(p->error),"out of memory naming temporary output");return 0;}
#if defined(_WIN32)
    const unsigned long pid=(unsigned long)GetCurrentProcessId();
#else
    const unsigned long pid=(unsigned long)getpid();
#endif
    for(unsigned attempt=0;attempt<64;++attempt){
        snprintf(tmp,output_len+64u,"%s.nod3tmp.%lu.%u",output,pid,attempt);
#if defined(_WIN32)
        int fd=-1;
        errno_t opened=_sopen_s(&fd,tmp,_O_WRONLY|_O_CREAT|_O_EXCL|_O_BINARY,
                                 _SH_DENYNO,_S_IREAD|_S_IWRITE);
        if(opened==EEXIST)continue;
        if(opened!=0){snprintf(p->error,sizeof(p->error),"cannot create temporary output");break;}
        FILE* file=_fdopen(fd,"wb");
        if(!file){_close(fd);remove(tmp);snprintf(p->error,sizeof(p->error),"cannot stream temporary output");break;}
#else
        int fd=open(tmp,O_WRONLY|O_CREAT|O_EXCL,0666);
        if(fd<0 && errno==EEXIST)continue;
        if(fd<0){snprintf(p->error,sizeof(p->error),"cannot create temporary output");break;}
        FILE* file=fdopen(fd,"wb");
        if(!file){close(fd);remove(tmp);snprintf(p->error,sizeof(p->error),"cannot stream temporary output");break;}
#endif
        int ok=fwrite(p->out.data,1,p->out.len,file)==p->out.len;
        if(fflush(file)!=0)ok=0;
#if defined(_WIN32)
        if(ok && _commit(fd)!=0)ok=0;
#else
        if(ok && fsync(fd)!=0)ok=0;
#endif
        if(fclose(file)!=0)ok=0;
        if(!ok){
            remove(tmp);
            snprintf(p->error,sizeof(p->error),"cannot write complete temporary output");
            break;
        }
#if defined(_WIN32)
        ok=MoveFileExA(tmp,output,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
#else
        ok=rename(tmp,output)==0;
#endif
        if(ok){free(tmp);return 1;}
        remove(tmp);
        snprintf(p->error,sizeof(p->error),"cannot replace output file");
        break;
    }
    if(!p->error[0])snprintf(p->error,sizeof(p->error),"cannot reserve unique temporary output");
    free(tmp);
    return 0;
}

static int n3_general_compile(const char* source,const char* output) {
    GPParser* p=(GPParser*)calloc(1,sizeof(GPParser));if(!p)return 1;
    GPModules ctx={0};ctx.cap=4096;ctx.all=(GPToken*)calloc((size_t)ctx.cap,sizeof(GPToken));
    if(!ctx.all){free(p);return 1;}
    volatile int result=1;
    if(!setjmp(p->abort)){
        p->size=1;p->ts=(GPToken*)gp_track(p,calloc(1,sizeof(GPToken)));
        p->ts[0].line=1;p->ts[0].col=1;
        gp_import_module(p,&ctx,source,0,"");
        gp_release(p,p->ts);p->ts=ctx.all;
        p->size=ctx.count;
        gp_rewrite_namespaces(p);
        GPToken* eof=&p->ts[p->size++];eof->kind=GP_END;
        eof->line=1;eof->col=1;eof->file_id=0;eof->s=NULL;gp_token_set(p,eof,"<eof>");
        p->pos=0;gp_signatures(p);gp_generate(p);
        if(!output){
            /* --check: full parse, static checks and code generation,
               but no file written and no C compiler invoked. This is the
               fast feedback loop for humans and LLM repair cycles. */
            result=0;
            printf("[NOD3 General] OK %s (%d functions, %d modules)\n",
                   source,p->nf,p->files);
        }
        else if(gp_same_existing_file(source,output))
            snprintf(p->error,sizeof(p->error),"source and output refer to the same file");
        else if(gp_write_output_atomic(p,output)){
            result=0;
            printf("[NOD3 General] %s -> %s (%d functions, %d modules, %zu bytes C11)\n",
                   source,output,p->nf,p->files,p->out.len);
        }
    }
    if(result)fprintf(stderr,"[NOD3 General] ERROR %s\n",p->error);
    for(int i=0;i<p->ntemps;++i)free(p->temps[i]);
    free(p->pending_allocation);
    gp_intern_free(p);
    free(p->temps);free(p->out.data);free(ctx.all);free(p);return result;
}

#endif
