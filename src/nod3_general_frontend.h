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
typedef struct { char s[1024]; int kind,line,col,file_id; } GPToken;
typedef struct {char name[64],ret[64],params[GP_MAXARGS][64],types[GP_MAXARGS][64];int nargs,body,local_slots,native_sig;int is_native_decl;char native_lib[64],native_symbol[64];} GPFunc;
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
       GP_CAP_NATIVE=64, GP_CAP_GRAPHICS=128 }; /* M14 native + Blocco B graphics */
/* M14 native declarations collected by the token pass in
 * nod3_capabilities.h (root file only, max 64). */
#define GP_MAXNATIVE 64
typedef struct {char name[64],ret[64],params[8][64],types[8][64];
                char lib[64],symbol[64];int nargs,line,file_id;} GPNativeDecl;
#define GP_CAP_MAXROOTS 8
typedef struct {GPToken* ts;int size,pos,tok_cap;GPFunc funcs[GP_MAXFUNC];int nf;GPGraph graphs[GP_MAXGRAPH];int ng;GPType types[GP_MAXTYPE];int nt;GPVar vars[GP_MAXVAR];int nv,depth,loops,serial,slot_used,loop_slot_floor[GP_MAXDEPTH],current_function,temp_count,current_file,files; unsigned char slot_native[GP_MAXVAR]; char filenames[GP_MAXMOD][GP_MAXPATH]; GPBuffer out; jmp_buf abort; char error[512];void** temps;int ntemps,maxtemps;char file_ns[GP_MAXMOD][64];GPImportAlias aliases[GP_MAXMOD*4];int alias_count;char import_stack[12][GP_MAXPATH];int import_stack_size;void* pending_allocation;
 int cap_declared,cap_mask,cap_rootless_mask;
 /* Agent intent (unsupervised LLM programs): budgets + host allowlist.
  * Defaults applied by the intent pass when `intent agent` is declared. */
 int agent_declared,agent_seed_set;
 long long agent_time_ms,agent_ops,agent_memory_kb,agent_output_bytes,agent_seed;
 char agent_hosts[8][128];int agent_nhosts;
 GPNativeDecl native_decls[GP_MAXNATIVE];int n_native_decls;
 char cap_roots[2][GP_CAP_MAXROOTS][256];int cap_nroots[2];
 /* SUPERARE blocco1 codegen state, reset per function. */
 int scalar_count,fn_uses_boxed,fn_max_temp,fn_max_scalar;
 int dt_count,bt_count,it_count,fn_max_dt,fn_max_bt,fn_max_it;
 char proven_list[GP_MAXDEPTH][64],proven_index[GP_MAXDEPTH][64];
 int n_proven;} GPParser;

static void gp_fail(GPParser* p,const char* detail) {
    int k=p->pos<p->size?p->pos:p->size-1;
    if(k<0 || !p->ts){snprintf(p->error,sizeof(p->error),"lexical error: %s",detail);longjmp(p->abort,1);}
    int id=p->ts[k].file_id;
    if(id<0||id>=p->files)id=p->current_file;
    snprintf(p->error,sizeof(p->error),"%.160s:%d:%d: %s near '%.*s'",
             id>=0&&id<p->files?p->filenames[id]:"<source>",
             p->ts[k].line,p->ts[k].col,detail,80,p->ts[k].s);
    longjmp(p->abort,1);
}
static void gp_copy_checked(GPParser* p,char* dest,size_t capacity,const char* source) {
    size_t size=strlen(source);
    if(size>=capacity)gp_fail(p,"identifier or path exceeds destination buffer");
    memcpy(dest,source,size+1);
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
    int cap=p->tok_cap?p->tok_cap*2:4096;
    GPToken* next=(GPToken*)gp_tracked_realloc(p,p->ts,(size_t)cap*sizeof(GPToken));
    if(!next)gp_fail(p,"out of memory growing token array");
    p->ts=next;p->tok_cap=cap;
}
static void gp_tokens(GPParser* p,const char* input) {
    const char* s=input;int line=1,col=1; p->tok_cap=4096;
    p->ts=(GPToken*)gp_track(p,calloc((size_t)p->tok_cap,sizeof(GPToken)));
    while(*s){
        if(*s=='\r'){s++;continue;}if(*s=='\n'){s++;line++;col=1;continue;}
        if(isspace((unsigned char)*s)){s++;col++;continue;}
        if(*s=='#'||(s[0]=='/'&&s[1]=='/')){while(*s&&*s!='\n'){s++;col++;}continue;}
        if(p->size>=GP_MAXTOK)gp_fail(p,"too many tokens");
        gp_token_reserve(p);
        p->pos=p->size; GPToken* t=&p->ts[p->size++];t->line=line;t->col=col;t->file_id=p->current_file;
        int n=0;const char* begin=s;
        if(gp_ident_start((unsigned char)*s)){
            t->kind=GP_IDENT;while(gp_ident_continue((unsigned char)*s)){if(n>=63)gp_fail(p,"identifier too long");t->s[n++]=*s++;}
        }else if(isdigit((unsigned char)*s)||(*s=='.'&&isdigit((unsigned char)s[1]))){
            char* end;double v=strtod(s,&end);if(end==s||!isfinite(v))gp_fail(p,"invalid number");
            n=(int)(end-s);if((size_t)n>=sizeof(t->s))gp_fail(p,"number too long");memcpy(t->s,s,(size_t)n);s=end;t->kind=GP_NUMBER;
        }else if(*s=='"'){
            t->kind=GP_STRING;t->s[n++]=*s++;
            while(*s&&*s!='"'){
                if(*s=='\n'||*s=='\r')gp_fail(p,"newline in string");
                if(*s=='\\') {if(s[1]!='n'&&s[1]!='r'&&s[1]!='t'&&s[1]!='\\'&&s[1]!='"')gp_fail(p,"unsupported string escape");
                    if((size_t)(n+2)>=sizeof(t->s))gp_fail(p,"string too long");
                t->s[n++]=*s++;t->s[n++]=*s++;continue;}
                if((size_t)(n+2)>=sizeof(t->s))gp_fail(p,"string too long");
                t->s[n++]=*s++;
            }
            if(*s!='"')gp_fail(p,"unterminated string");
            t->s[n++]=*s++;
        }else{
            t->kind=GP_PUNCT;const char* two[]={"==","!=","<=",">=","&&","||","->","+=","-=","*=","/=","%=",NULL};int found=0;
            for(int i=0;two[i];++i)if(s[0]==two[i][0]&&s[1]==two[i][1]){t->s[0]=*s++;t->s[1]=*s++;n=2;found=1;break;}
            if(!found){if(!strchr("+-*/%(){}[],:;=!<>.",*s))gp_fail(p,"unexpected character");t->s[n++]=*s++;}
        }
        t->s[n]='\0';col+=(int)(s-begin);
    }
    gp_token_reserve(p);
    GPToken* end=&p->ts[p->size++];end->kind=GP_END;end->line=line;end->col=col;end->file_id=p->current_file;gp_copy_checked(p,end->s,sizeof(end->s),"<eof>");
    p->pos=0;
}
static int gp_is(GPParser* p,const char* s){return strcmp(p->ts[p->pos].s,s)==0;}
static int gp_take(GPParser* p,const char* s){if(gp_is(p,s)){p->pos++;return 1;}return 0;}
static void gp_expect(GPParser* p,const char* s){if(!gp_take(p,s)){char msg[256];
    /* SUPERARE blocco2: machine-readable repairs for common LLM
     * errors, applied mechanically by tools/nod3_agent.py repair. */
    if(!strcmp(s,";"))snprintf(msg,sizeof(msg),
        "expected ';' repair:{\"action\":\"insert_before\",\"text\":\";\"}");
    else snprintf(msg,sizeof(msg),"expected '%s'",s);
    gp_fail(p,msg);}}
/* Shared by the frontend and the closure desugar pass, whichever
 * validates first: common LLM alias errors carry a mechanical
 * repair:{...} suffix for tools/nod3_agent.py repair. */
static void gp_fail_undefined_function(GPParser* p,const char* name){
    const char* alias=NULL;const char* imp=NULL;
    if(!strcmp(name,"sort")){alias="sort_num";imp="std/sort.n3";}
    else if(!strcmp(name,"append")||!strcmp(name,"push_back"))alias="push";
    else if(!strcmp(name,"length")||!strcmp(name,"size"))alias="len";
    else if(!strcmp(name,"println"))alias="print";
    if(alias){char msg[320];
        if(imp)snprintf(msg,sizeof(msg),
            "undefined function repair:{\"action\":\"replace_call\",\"find\":\"%s(\",\"text\":\"%s(\",\"import\":\"%s\"}",
            name,alias,imp);
        else snprintf(msg,sizeof(msg),
            "undefined function repair:{\"action\":\"replace_call\",\"find\":\"%s(\",\"text\":\"%s(\"}",
            name,alias);
        gp_fail(p,msg);
    }
    gp_fail(p,"undefined function");
}
static void gp_fail_unknown_variable(GPParser* p,const char* name){
    if(!strcmp(name,"null")||!strcmp(name,"None")||
       !strcmp(name,"undefined")){
        char msg[256];snprintf(msg,sizeof(msg),
            "unknown variable repair:{\"action\":\"replace_token\",\"find\":\"%s\",\"text\":\"nil\"}",name);
        gp_fail(p,msg);
    }
    if(!strcmp(name,"for"))
        gp_fail(p,"unknown variable repair:{\"action\":\"hint\",\"text\":\"for is a statement: for x in xs { ... }\"}");
    gp_fail(p,"unknown variable");
}

static int gp_reserved(const char* s) {
    const char* keys[]={"fn","let","var","if","else","while","return","true","false","nil","and","or","not","break","continue","for","type","port","prove","seek","clock","in","app","void","capabilities","native","intent",NULL};
    for(int i=0;keys[i];++i)if(!strcmp(s,keys[i]))return 1;
    return 0;
}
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
 "try_gfx_close",
 /* M14 Blocco C dense numeric arrays (6, General only). */
 "try_arr_create","try_arr_op","try_arr_stats","try_arr_shape",
 "try_arr_get","try_arr_close",
 /* SUPERARE blocco 5: binary TCP (WebSocket frames carry NUL/mask
  * bytes a str cannot). General-only, like the M14 packs. */
 "try_tcp_send_bytes","try_tcp_recv_bytes",NULL};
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
        {"try_gfx_close",1,1},
        {"try_arr_create",3,3},{"try_arr_op",4,4},
        {"try_arr_stats",2,2},{"try_arr_shape",1,1},
        {"try_arr_get",1,1},{"try_arr_close",1,1},
        {"try_tcp_send_bytes",3,3},{"try_tcp_recv_bytes",3,3}
    };
    for(size_t i=0;i<sizeof(rules)/sizeof(rules[0]);++i) {
        if(!strcmp(name,rules[i].name)) {
            if(argc<rules[i].min || argc>rules[i].max) {
                char error[180];
                snprintf(error,sizeof(error),"builtin arity: %.64s expects %d..%d argument(s), received %d",
                         name,rules[i].min,rules[i].max,argc);
                gp_fail(p,error);
            }
            return;
        }
    }
    gp_fail(p,"builtin has no signature");
}
static char* gp_name(GPParser* p,int declaration){
    GPToken* t=&p->ts[p->pos];if(t->kind!=GP_IDENT)gp_fail(p,"expected identifier");
    if(declaration&&(gp_reserved(t->s)||gp_builtin(t->s)))gp_fail(p,"reserved identifier");
    p->pos++;return t->s;
}
static GPType* gp_findtype(GPParser* p,const char* name){for(int i=0;i<p->nt;++i)if(!strcmp(name,p->types[i].name))return &p->types[i];return NULL;}
static void gp_type(GPParser* p,char type[64]) {
    const char* kinds[]={"any","num","int","bool","str","list","map","nil","fn",NULL};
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
            const char* primitives[]={"any","num","int","bool","str","list","map","nil","fn",NULL};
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
        char* name=gp_name(p,1);if(gp_findfunc(p,name)||gp_findgraph(p,name,NULL)||gp_findtype(p,name))gp_fail(p,"duplicate function, graph or record type");
        GPFunc* f=&p->funcs[p->nf++];memset(f,0,sizeof(*f));gp_copy_checked(p,f->name,sizeof(f->name),name);gp_copy_checked(p,f->ret,sizeof(f->ret),"any");gp_expect(p,"(");
        if(!gp_is(p,")"))do {if(f->nargs>=GP_MAXARGS)gp_fail(p,"too many parameters");
            char* par=gp_name(p,1);for(int i=0;i<f->nargs;++i)if(!strcmp(f->params[i],par))gp_fail(p,"duplicate parameter");
            gp_copy_checked(p,f->params[f->nargs],sizeof(f->params[0]),par);gp_copy_checked(p,f->types[f->nargs],sizeof(f->types[0]),"any");if(gp_take(p,":"))gp_type(p,f->types[f->nargs]);f->nargs++;
        }while(gp_take(p,","));
        gp_expect(p,")");if(gp_take(p,"->"))gp_type(p,f->ret);
        f->body=p->pos;gp_expect(p,"{");int level=1;
        while(level&&p->ts[p->pos].kind!=GP_END){if(gp_take(p,"{"))level++;else if(gp_take(p,"}"))level--;else p->pos++;}
        if(level)gp_fail(p,"unterminated function body");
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
        f->nargs=d->nargs;f->body=-1;f->local_slots=d->nargs;
        f->is_native_decl=1;
        gp_copy_checked(p,f->native_lib,sizeof(f->native_lib),d->lib);
        gp_copy_checked(p,f->native_symbol,sizeof(f->native_symbol),
                        d->symbol);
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
        for(int j=0;j<fn->nargs;++j)if(!gp_native_kind(fn->types[j]))fn->native_sig=0;}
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
               !strcmp(name,"try_arr_create")||!strcmp(name,"try_arr_op")||
               !strcmp(name,"try_arr_stats")||!strcmp(name,"try_arr_shape")||
               !strcmp(name,"try_arr_get")||
               !strcmp(name,"try_arr_close"))return "map";
            if(!strcmp(name,"try_sqlite_available"))return "bool";
            if(!strcmp(name,"print")||!strcmp(name,"assert")||
               !strcmp(name,"sleep_ms")||!strcmp(name,"exit"))return "nil";
            if(!strcmp(name,"__fn_new"))return "fn";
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
               !strcmp(t->s,"__cap_check")){
                const int want=!strcmp(t->s,"__fn_new")?3:
                    !strcmp(t->s,"__fn_env")?1:2;
                if(n!=want)gp_fail(p,"internal primitive arity");
                char* prefix=gp_fmt(p,"(");int slots[GP_MAXARGS];
                for(int i=0;i<n;++i){slots[i]=gp_slot(p);prefix=gp_fmt(p,"%sn3g_tmp[%d]=%s,",prefix,slots[i],gp_box(p,args[i]));}
                if(!strcmp(t->s,"__check")){
                    if(arg_end[1]!=arg_start[1]+1||
                       p->ts[arg_start[1]].kind!=GP_STRING)
                        gp_fail(p,"internal check expects type literal");
                    out=gp_ex(gp_fmt(p,"%sn3g_check_value(n3g_tmp[%d],%s))",
                        prefix,slots[0],p->ts[arg_start[1]].s),0,0);
                }else if(!strcmp(t->s,"__cap_check")){
                    if(arg_end[1]!=arg_start[1]+1||
                       p->ts[arg_start[1]].kind!=GP_NUMBER)
                        gp_fail(p,"internal cap check expects kind literal");
                    int kind=atoi(p->ts[arg_start[1]].s);
                    if(kind<0||kind>1)gp_fail(p,"internal cap check kind");
                    out=gp_ex(gp_fmt(p,"%sn3g_cap_check(n3g_tmp[%d],n3g_cap_roots_%d,%d))",
                        prefix,slots[0],kind,p->cap_nroots[kind]),0,0);
                }else{
                    const char* fn=!strcmp(t->s,"__fn_new")?"n3g_fn_new":
                        !strcmp(t->s,"__fn_id")?"n3g_fn_id":"n3g_fn_env";
                    char* code=gp_fmt(p,"%s%s(",prefix,fn);
                    for(int i=0;i<n;++i)code=gp_fmt(p,"%s%sn3g_tmp[%d]",code,i?",":"",slots[i]);
                    out=gp_ex(gp_fmt(p,"%s))",code),0,0);
                }
            }else if(gp_builtin(t->s)){
                gp_check_builtin_arity(p,t->s,n);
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
                }else if(!strcmp(t->s,"len")&&n==1){
                    out=gp_ex_i64(gp_fmt(p,"(N3GI64){n3g_len_i(%s),0,1}",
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
                        char* coll=gp_sequence_left(p,&prefix,
                            gp_ex(gp_box(p,args[0]),0,0),args[1]);
                        char* idx=args[1].code;
                        out=gp_ex(gp_fmt(p,"%s%s(%s,%s))",prefix,
                            args[1].kind==3?"n3g_list_get_i"
                                            :"n3g_list_get_d",
                            coll,idx),0,0);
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
                if(!f&&!graph&&!record)gp_fail_undefined_function(p,t->s);
                if(record && record->fields!=n)gp_fail(p,"wrong record constructor arity");
                if(graph && graph->inputs!=n)gp_fail(p,"wrong graph arity");
                if(f && f->nargs!=n)gp_fail(p,"wrong function arity");
                for(int i=0;i<n;++i){
                    if(record)gp_static_check(p,record->types[i],arg_start[i],arg_end[i]);
                    else if(graph)gp_static_check(p,"num",arg_start[i],arg_end[i]);
                    else if(f)gp_static_check(p,f->types[i],arg_start[i],arg_end[i]);
                }
                if(graph && seeking && !graph->mod->has_seek)gp_fail(p,"graph has no seek declaration");
                if(f&&f->native_sig){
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
                }
            }
        }else {GPVar* v=gp_findvar(p,t->s);if(!v)gp_fail_unknown_variable(p,t->s);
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
                char* coll=gp_sequence_left(p,&prefix,
                    gp_ex(gp_box(p,out),0,0),idx);
                char* at=idx.code;
                out=gp_ex(gp_fmt(p,"%s%s(%s,%s))",prefix,
                    idx.kind==3?"n3g_list_get_i":"n3g_list_get_d",
                    coll,at),0,0);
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
                if(!found)gp_fail(p,"unknown record field");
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
        char* s=p->ts[p->pos++].s;int right_begin=p->pos;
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
        int strings=!strcmp(left_type,"str")&&!strcmp(right_type,"str");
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
            char* prefix=gp_fmt(p,"(");
            char* a=gp_sequence_left(p,&prefix,gp_ex(gp_box(p,left),0,0),right);
            char* b=gp_box(p,right);
            if(strings&&!strcmp(s,"+")){
                left=gp_ex(gp_fmt(p,"%sn3g_str_concat(%s,%s))",
                    prefix,a,b),0,0);
            }else if(strings){
                left=gp_ex(gp_fmt(p,"%sn3g_str_cmp(%s,%s)%s0)",
                    prefix,a,b,s),2,0);
            }else{
                left=gp_ex(gp_fmt(p,"%sn3g_binary(\"%s\",%s,%s))",prefix,s,a,b),0,0);
            }
            continue;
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
             * int-demand context fuses to a checked int64 op. */
            int right_boxed=right.kind==0;
            const char* fn=!strcmp(s,"+")
                    ?(right_boxed?"n3g_iadd_boxed":"n3g_iadd_boxed_r"):
                !strcmp(s,"*")
                    ?(right_boxed?"n3g_imul_boxed":"n3g_imul_boxed_r"):
                right_boxed?"n3g_isub_boxed":"n3g_isub_boxed_r";
            left=gp_ex_i64(gp_fmt(p,"%s%s(%s,%s))",prefix,fn,a,b),0,-1);
            left.fused_op=s[0];
            left.fused_boxed=right_boxed?1:2;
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
 * the ops budget. Returns 1 when the idiom matched and was emitted. */
static int gp_try_count_loop(GPParser* p){
    if(p->agent_declared)return 0;
    int b=p->pos;
    if(b+20>p->size)return 0;
    GPToken* t=&p->ts[b];
    if(strcmp(t[0].s,"while")||strcmp(t[1].s,"(")||
       t[2].kind!=GP_IDENT||t[4].kind!=GP_IDENT||
       strcmp(t[5].s,")")||strcmp(t[6].s,"{")||
       t[7].kind!=GP_IDENT||strcmp(t[8].s,"=")||
       t[9].kind!=GP_IDENT||t[11].kind!=GP_IDENT||
       strcmp(t[12].s,";")||t[13].kind!=GP_IDENT||
       strcmp(t[14].s,"=")||t[15].kind!=GP_IDENT||
       strcmp(t[16].s,"+")||t[17].kind!=GP_NUMBER||
       strcmp(t[18].s,";")||strcmp(t[19].s,"}"))return 0;
    const char* iname;const char* nname;int lt;
    if(!strcmp(t[3].s,"<=")||!strcmp(t[3].s,"<")){
        iname=t[2].s;nname=t[4].s;lt=!strcmp(t[3].s,"<");
    }else if(!strcmp(t[3].s,">=")||!strcmp(t[3].s,">")){
        iname=t[4].s;nname=t[2].s;lt=!strcmp(t[3].s,">");
    }else return 0;
    const char* accname=t[7].s;
    int subtract;
    if(!strcmp(t[9].s,accname)&&!strcmp(t[11].s,iname)&&
       (!strcmp(t[10].s,"+")||!strcmp(t[10].s,"-")))
        subtract=!strcmp(t[10].s,"-");
    else if(!strcmp(t[9].s,iname)&&!strcmp(t[11].s,accname)&&
            !strcmp(t[10].s,"+"))
        subtract=0;
    else return 0;
    if(strcmp(t[13].s,iname)||strcmp(t[15].s,iname))return 0;
    if(!strcmp(accname,iname)||!strcmp(accname,nname)||
       !strcmp(iname,nname))return 0;
    double step_value=strtod(t[17].s,NULL);
    if(floor(step_value)!=step_value||step_value<1||
       step_value>9007199254740991.0)return 0;
    long long step=(long long)step_value;
    GPVar* acc=gp_findvar(p,accname);
    GPVar* iv=gp_findvar(p,iname);
    GPVar* nv=gp_findvar(p,nname);
    if(!acc||!iv||!nv)return 0;
    if(strcmp(acc->type,"int")||strcmp(iv->type,"int")||
       strcmp(nv->type,"int"))return 0;
    if(!acc->mutable||!iv->mutable)return 0;
    char acc_c[48],i_c[48],n_c[48];
    gp_copy_checked(p,acc_c,sizeof(acc_c),acc->cname);
    gp_copy_checked(p,i_c,sizeof(i_c),iv->cname);
    gp_copy_checked(p,n_c,sizeof(n_c),nv->cname);
    const char* cond=lt?"<":"<=";
    gp_emit(p,"if(n3g_count_loop_ok(%s,%s,%s,%lldLL,%d)){"
              "for(;%s%s%s;%s+=%lldLL)%s%s=%s;"
              "}else{while(%s%s%s){"
              "%s=n3g_i64_value(%s(n3g_i64_exact(%s),n3g_i64_exact(%s)));"
              "%s=n3g_i64_value(n3g_iadd(n3g_i64_exact(%s),"
              "n3g_i64_exact(%lldLL)));}}\n",
            acc_c,i_c,n_c,step,lt,
            i_c,cond,n_c,i_c,step,acc_c,subtract?"-":"+",i_c,
            i_c,cond,n_c,
            acc_c,subtract?"n3g_isub":"n3g_iadd",acc_c,i_c,
            i_c,i_c,step);
    p->pos=b+20;
    return 1;
}
static int gp_statement(GPParser* p,int level){
    gp_emit_source_line(p);
    gp_expr_start(p);
    if(level>GP_MAXDEPTH)gp_fail(p,"statement nesting limit");
    if(gp_is(p,"{")){gp_block(p,level+1);return 1;}
    if(gp_take(p,"let")||gp_take(p,"var")){
        int mutable=!strcmp(p->ts[p->pos-1].s,"var");char name[64];gp_copy_checked(p,name,sizeof(name),gp_name(p,1));
        char type[64]="any";if(gp_take(p,":"))gp_type(p,type);gp_expect(p,"=");
        int expr_begin=p->pos;GPExpr expr=gp_expr(p,1,0);int expr_end=p->pos;
        gp_static_check(p,type,expr_begin,expr_end);gp_expect(p,";");
        int native=gp_native_kind(type);int slot=p->slot_used++;
        if(slot<GP_MAXVAR)p->slot_native[slot]=(unsigned char)native;
        char cname[48];
        GPExpr typed=gp_typed_expr(p,type,expr,gp_known_type(p,expr_begin,expr_end));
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
        return native&&expr.kind!=0;
    }
    if(gp_take(p,"if")){
        gp_expect(p,"(");int cb=p->pos;GPExpr cond=gp_expr(p,1,0);
        gp_static_check(p,"bool",cb,p->pos);
        gp_expect(p,")");
        if(cond.kind==2)gp_emit(p,"if(%s)",gp_cond_code(p,cond.code));
        else gp_emit(p,"if(n3g_truth(%s))",gp_box(p,cond));
        gp_block(p,level+1);
        if(gp_take(p,"else")){gp_emit(p,"else ");if(gp_is(p,"if"))gp_statement(p,level+1);else gp_block(p,level+1);}
        return cond.kind==2;
    }
    if(gp_is(p,"while")&&gp_try_count_loop(p))return 1;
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
                   !strcmp(iv->type,"int")&&iv->nonneg&&body_end>body){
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
        gp_expect(p,"(");int cb=p->pos;GPExpr cond=gp_expr(p,1,0);
        gp_static_check(p,"bool",cb,p->pos);gp_expect(p,")");
        int tick=p->agent_declared||cond.kind!=2;
        if(cond.kind==2)
            gp_emit(p,tick?"while((n3g_stmt_tick(),%s))":"while(%s)",
                    gp_cond_code(p,cond.code));
        else
            gp_emit(p,"while((n3g_stmt_tick(),n3g_truth(%s)))",gp_box(p,cond));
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
        p->loops--;return cond.kind==2;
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
        if(p->funcs[p->current_function].native_sig){
            int rk=gp_native_kind(ret_type);
            gp_emit(p,"return %s(%s);\n",
                rk==3?"n3g_leave_i64":
                rk==1?"n3g_leave_double":"n3g_leave_bool",
                gp_storage_code(p,rk,typed));
        }else{
            gp_emit(p,"return n3g_return_fast(%s);\n",gp_box(p,typed));
        }
        return out.kind!=0;
    }
    if(gp_take(p,"break")||gp_take(p,"continue")){
        int is_continue=!strcmp(p->ts[p->pos-1].s,"continue");
        if(!p->loops)gp_fail(p,is_continue?"continue outside loop":"break outside loop");
        gp_expect(p,";");
        for(int i=p->loop_slot_floor[p->loops-1];i<p->slot_used;++i)if(!p->slot_native[i])gp_emit(p,"n3g_slots[%d]=n3g_nil();\n",i);
        gp_emit(p,is_continue?"continue;\n":"break;\n");return 1;
    }
    if(p->ts[p->pos].kind==GP_IDENT && !strcmp(p->ts[p->pos+1].s,".") &&
       p->ts[p->pos+2].kind==GP_IDENT && !strcmp(p->ts[p->pos+3].s,"=")){
        const char* name=p->ts[p->pos].s;const char* field=p->ts[p->pos+2].s;
        GPVar* var=gp_findvar(p,name);
        if(!var)gp_fail(p,"field assignment to unknown variable");
        GPType* record=gp_findtype(p,var->type);
        if(record){int found=0;for(int i=0;i<record->fields;++i)if(!strcmp(record->names[i],field))found=1;
            if(!found)gp_fail(p,"unknown record field");}
        char cname[48];gp_copy_checked(p,cname,sizeof(cname),var->cname);p->pos+=4;
        int rhs_begin=p->pos;GPExpr rhs=gp_expr(p,1,0);
        if(record){for(int i=0;i<record->fields;++i)
            if(!strcmp(record->names[i],field))gp_static_check(p,record->types[i],rhs_begin,p->pos);}
        gp_expect(p,";");
        gp_emit(p,"n3g_record_set(%s,\"%s\",%s);\n",cname,field,gp_box(p,rhs));return 0;
    }
    if(p->ts[p->pos].kind==GP_IDENT && !strcmp(p->ts[p->pos+1].s,"=")){
        char name[64];gp_copy_checked(p,name,sizeof(name),p->ts[p->pos].s);p->pos+=2;GPVar* v=gp_findvar(p,name);
        if(!v)gp_fail(p,"assignment to unknown variable");
        if(!v->mutable){char msg[256];snprintf(msg,sizeof(msg),
            "assignment to immutable let repair:{\"action\":\"make_mutable\",\"name\":\"%s\"}",name);
            gp_fail(p,msg);}
        char c[48],type[64];int native=v->native;
        gp_copy_checked(p,c,sizeof(c),v->cname);gp_copy_checked(p,type,sizeof(type),v->type);
        int rhs_begin=p->pos;GPExpr rhs=gp_expr(p,1,0);int rhs_end=p->pos;
        gp_static_check(p,type,rhs_begin,rhs_end);gp_expect(p,";");
        GPExpr typed=gp_typed_expr(p,type,rhs,gp_known_type(p,rhs_begin,rhs_end));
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
        return native&&rhs.kind!=0;
    }
    GPExpr expr=gp_expr(p,1,0);gp_expect(p,";");
    gp_emit(p,"(void)(%s);\n",expr.kind?expr.code:gp_box(p,expr));
    return expr.kind!=0;
}
static int gp_block(GPParser* p,int level){
    gp_expect(p,"{");gp_emit(p,"{\n");int save=p->nv,start_slot=p->slot_used;p->depth++;int last_terminal=0;
    while(!gp_is(p,"}")){
        if(p->ts[p->pos].kind==GP_END)gp_fail(p,"unterminated block");
        const int terminal=gp_is(p,"return")?2:((gp_is(p,"break")||gp_is(p,"continue"))?1:0);
        /* Buffer the statement so the boundary tick can be elided
         * for native statements outside agent mode. */
        GPBuffer saved=p->out;p->out.data=NULL;p->out.len=0;p->out.cap=0;
        int native_stmt=gp_statement(p,level+1);
        char* code=p->out.data;p->out=saved;
        if(p->agent_declared||!native_stmt)
            gp_emit(p,"n3g_stmt_tick();\n");
        if(code){gp_emit(p,"%s",code);free(code);}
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
    return "void"; /* nil */
}
/* M14: emit the checked FFI wrapper for one native declaration.
 * Arguments are type-checked at the boundary (compile time already
 * checked arity and known types); the symbol is resolved once, by
 * the declared library/symbol names only; returns are validated
 * (finite num, int within the safe range, non-null bounded str). */
static void gp_emit_native_wrapper(GPParser* p,int f){
    GPFunc* fn=&p->funcs[f];
    gp_emit(p,"static N3GValue n3g_fn_%s(",fn->name);
    if(!fn->nargs)gp_emit(p,"void");
    for(int j=0;j<fn->nargs;++j)
        gp_emit(p,"%sN3GValue n3g_p_%d_%d",j?",":"",f,j);
    gp_emit(p,"){\nn3g_enter_native(\"%s\");\n",fn->name);
    gp_emit(p,"typedef %s (*n3g_native_t)(",gp_native_ctype(fn->ret));
    if(!fn->nargs)gp_emit(p,"void");
    for(int j=0;j<fn->nargs;++j)
        gp_emit(p,"%s%s",j?",":"",gp_native_ctype(fn->types[j]));
    gp_emit(p,");\nstatic n3g_native_t n3g_native_fn=NULL;\n"
              "if(!n3g_native_fn){void* sym=n3g_native_resolve(\"%s\",\"%s\");"
              "memcpy(&n3g_native_fn,&sym,sizeof(sym));}\n",
            fn->native_lib,fn->native_symbol);
    if(strcmp(fn->ret,"nil"))
        gp_emit(p,"%s n3g_native_result=n3g_native_fn(",
                gp_native_ctype(fn->ret));
    else
        gp_emit(p,"n3g_native_fn(");
    for(int j=0;j<fn->nargs;++j){
        const char* type=fn->types[j];
        if(j)gp_emit(p,",");
        if(!strcmp(type,"num"))
            gp_emit(p,"n3g_check_value(n3g_p_%d_%d,\"num\").as.number",f,j);
        else if(!strcmp(type,"int"))
            gp_emit(p,"(long long)n3g_check_value(n3g_p_%d_%d,\"int\").as.number",f,j);
        else if(!strcmp(type,"bool"))
            gp_emit(p,"n3g_check_value(n3g_p_%d_%d,\"bool\").as.boolean",f,j);
        else
            gp_emit(p,"n3g_check_value(n3g_p_%d_%d,\"str\").as.str",f,j);
    }
    gp_emit(p,");\n");
    if(!strcmp(fn->ret,"num"))
        gp_emit(p,"return n3g_return(n3g_num(n3g_native_result),\"num\");\n}\n\n");
    else if(!strcmp(fn->ret,"int"))
        gp_emit(p,"if(n3g_native_result>9007199254740991LL||"
                  "n3g_native_result<-9007199254740991LL)"
                  "n3g_error(\"native int return out of range\");\n"
                  "return n3g_return(n3g_num((double)n3g_native_result),\"int\");\n}\n\n");
    else if(!strcmp(fn->ret,"bool"))
        gp_emit(p,"return n3g_return(n3g_bool(n3g_native_result),\"bool\");\n}\n\n");
    else if(!strcmp(fn->ret,"str"))
        gp_emit(p,"if(!n3g_native_result)"
                  "n3g_error(\"native_null_return: %s\");\n"
                  "if(strlen(n3g_native_result)>1048576)"
                  "n3g_error(\"native str return too large\");\n"
                  "return n3g_return(n3g_str(n3g_copy(n3g_native_result)),\"str\");\n}\n\n",
                fn->name);
    else
        gp_emit(p,"return n3g_return(n3g_nil(),\"nil\");\n}\n\n");
}
static void gp_generate(GPParser* p){
    /* M14 capability packs: define only the packs this program uses,
     * so unused packs cost nothing and link nothing. The link marker
     * tells tools/nod3.py to add -ldl on Linux (glibc < 2.34). */
    int pack_native=p->n_native_decls>0,pack_tls=0,pack_sqlite=0,pack_graphics=0,pack_array=0;
    for(int i=0;i<p->size;++i){
        if(p->ts[i].kind!=GP_IDENT)continue;
        if(!strcmp(p->ts[i].s,"try_https_request"))pack_tls=1;
        else if(!strncmp(p->ts[i].s,"try_sqlite_",11))pack_sqlite=1;
        else if(!strncmp(p->ts[i].s,"try_gfx_",8))pack_graphics=1;
        else if(!strncmp(p->ts[i].s,"try_arr_",8))pack_array=1;
    }
    gp_emit(p,"/* GENERATED BY NOD3 --general. C11 backend. */\n");
    if(pack_native||pack_tls||pack_sqlite||pack_graphics)
        gp_emit(p,"/* NOD3-LINK: dl */\n");
    if(pack_native)gp_emit(p,"#define NOD3_PACK_NATIVE 1\n");
    if(pack_tls)gp_emit(p,"#define NOD3_PACK_TLS 1\n");
    if(pack_sqlite)gp_emit(p,"#define NOD3_PACK_SQLITE 1\n");
    if(pack_graphics)gp_emit(p,"#define NOD3_PACK_GRAPHICS 1\n");
    if(pack_array)gp_emit(p,"#define NOD3_PACK_ARRAY 1\n");
    gp_emit(p,"#include \"nod3_general_runtime.h\"\n\n");
    /* M9 declared capability roots (lexical, relative). Always emitted
     * so __cap_check sites link even when a category has no roots. */
    for(int kind=0;kind<2;++kind){
        gp_emit(p,"const char* n3g_cap_roots_%d[]={",kind);
        for(int i=0;i<p->cap_nroots[kind];++i)
            gp_emit(p,"%s\"%s\"",i?",":"",p->cap_roots[kind][i]);
        gp_emit(p,"%s};\n",p->cap_nroots[kind]?"":"\"\"");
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
        if(fn->native_sig){
            gp_emit(p,"static inline %s n3g_nfn_%s(int n3g_depth",
                    gp_native_ctype_of(gp_native_kind(fn->ret)),fn->name);
            for(int j=0;j<fn->nargs;++j)
                gp_emit(p,",%s n3g_v_%d",gp_native_ctype_of(gp_native_kind(fn->types[j])),j);
            gp_emit(p,");\n");
        }
        gp_emit(p,"static N3GValue n3g_fn_%s(",fn->name);
        if(!fn->nargs)gp_emit(p,"void");
        for(int j=0;j<fn->nargs;++j)gp_emit(p,"%sN3GValue n3g_p_%d_%d",j?",":"",f,j);
        gp_emit(p,");\n");}
    gp_emit(p,"\n");
    for(int f=0;f<p->nf;++f){GPFunc* fn=&p->funcs[f];
        if(fn->is_native_decl){gp_emit_native_wrapper(p,f);continue;}
        p->current_function=f;p->pos=fn->body;p->nv=0;p->depth=0;p->loops=0;
        p->slot_used=0;memset(p->slot_native,0,sizeof(p->slot_native));
        p->scalar_count=0;p->temp_count=0;p->fn_uses_boxed=0;
        p->fn_max_temp=0;p->fn_max_scalar=0;p->n_proven=0;
        p->fn_max_dt=0;p->fn_max_bt=0;p->fn_max_it=0;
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
            if(fn->native_sig){
                snprintf(cname,sizeof(cname),"n3g_v_%d",slot);
                gp_addvar(p,fn->params[j],cname,fn->types[j],1,native);continue;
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
        int boxed_slots=0;
        for(int i=0;i<p->slot_used&&i<GP_MAXVAR;++i)
            if(!p->slot_native[i])boxed_slots=1;
        int native_only=!p->fn_uses_boxed&&!boxed_slots;
        if(fn->native_sig){
            gp_emit(p,"static inline %s n3g_nfn_%s(int n3g_depth",
                    gp_native_ctype_of(gp_native_kind(fn->ret)),fn->name);
            for(int j=0;j<fn->nargs;++j)
                gp_emit(p,",%s n3g_v_%d",gp_native_ctype_of(gp_native_kind(fn->types[j])),j);
            gp_emit(p,"){\n");
        }else{
            gp_emit(p,"static N3GValue n3g_fn_%s(",fn->name);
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
        if(fn->native_sig)
            gp_emit(p,"n3g_enter_depth(n3g_depth,\"%s\");",fn->name);
        else
            gp_emit(p,native_only?"n3g_enter_native(\"%s\");"
                                  :"n3g_enter(\"%s\");",fn->name);
        if(!native_only)
            gp_emit(p,"n3g_roots_register(%s,%d,%s,%d);",
                    boxed_slots?"n3g_slots":"NULL",
                    boxed_slots?fn->local_slots:0,
                    p->fn_uses_boxed?"n3g_tmp":"NULL",
                    p->fn_uses_boxed?p->fn_max_temp:0);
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
                gp_emit(p,"n3g_error(\"missing return in %s\");return %s;\n}\n",fn->name,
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
        else if(!already_returned)gp_emit(p,"return n3g_return(n3g_nil(),\"%s\");\n}\n\n",fn->ret);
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
    for(int f=0;f<p->nf;++f)gp_emit(p,"(void)n3g_fn_%s;\n",p->funcs[f].name);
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
static void gp_import_module(GPParser* p,GPModules* ctx,const char* path,int depth,const char* ns){
    if(depth>=12)gp_fail(p,"import depth exceeded");
    /* Preserve GP01's import-once semantics for legacy unqualified cycles.
       Only a new namespace identity participates in cycle detection. */
    for(int i=0;i<p->files;++i)
        if(!strcmp(p->filenames[i],path)&&!strcmp(p->file_ns[i],ns))return; /* once per namespace */
    for(int i=0;i<p->import_stack_size;++i)
        if(!strcmp(p->import_stack[i],path))gp_fail(p,"cyclic import");
    if(p->files>=GP_MAXMOD)gp_fail(p,"too many imported modules");
    int file_id=p->files++;
    if(strlen(path)>=GP_MAXPATH)gp_fail(p,"module path too long");
    if(p->import_stack_size>=12)gp_fail(p,"import depth exceeded");
    gp_copy_checked(p,p->import_stack[p->import_stack_size++],GP_MAXPATH,path);
    gp_copy_checked(p,p->filenames[file_id],sizeof(p->filenames[0]),path);
    gp_copy_checked(p,p->file_ns[file_id],sizeof(p->file_ns[0]),ns);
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
            if(home&&*home&&snprintf(candidate,sizeof(candidate),"%s/%s",home,stdpart+1)<(int)sizeof(candidate))
                f=fopen(candidate,"rb");
            char exedir[GP_MAXPATH];
            if(!f&&gp_exe_dir(exedir,sizeof(exedir))){
                static const char* const exe_ups[]={"","../","../../"};
                for(int u=0;!f&&u<3;++u)
                    if(snprintf(candidate,sizeof(candidate),"%s/%s%s",exedir,exe_ups[u],stdpart+1)<(int)sizeof(candidate))
                        f=fopen(candidate,"rb");
            }
            static const char* const ups[]={"","../","../../","../../../"};
            for(int u=0;!f&&u<4;++u)
                if(snprintf(candidate,sizeof(candidate),"%s%s",ups[u],stdpart+1)<(int)sizeof(candidate))
                    f=fopen(candidate,"rb");
        }
    }
    if(!f) {char msg[180];snprintf(msg,sizeof(msg),"cannot import source: %.140s",path);gp_fail(p,msg);}
    if(fseek(f,0,SEEK_END)!=0){fclose(f);gp_fail(p,"cannot seek module");}
    long length=ftell(f);if(length<0||length>GP_MAXSOURCE||ctx->total_bytes+(size_t)length>32u*1024u*1024u){fclose(f);gp_fail(p,"module size limit exceeded");}
    ctx->total_bytes+=(size_t)length;
    rewind(f);
    char* content=(char*)gp_track(p,malloc((size_t)length+1));
    size_t got=fread(content,1,(size_t)length,f);fclose(f);
    if(got!=(size_t)length||memchr(content,0,got)){gp_release(p,content);gp_fail(p,"invalid file bytes or embedded NUL");}
    content[got]=0;
    GPToken* saved=p->ts;int saved_count=p->size,saved_pos=p->pos,saved_file=p->current_file,saved_cap=p->tok_cap;
    p->ts=NULL;p->size=0;p->pos=0;p->tok_cap=0;p->current_file=file_id;
    gp_tokens(p,content);
    gp_release(p,content);
    GPToken* ts=p->ts;int size=p->size;
    /* Retain only occupied tokens before recursion into child modules. */
    GPToken* compact=(GPToken*)gp_tracked_realloc(p,ts,(size_t)size*sizeof(GPToken));if(compact)ts=compact;
    p->ts=saved;p->size=saved_count;p->pos=saved_pos;p->tok_cap=saved_cap;p->current_file=saved_file;
    int off=0;
    while(off<size-1 && !strcmp(ts[off].s,"import")){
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
            if(gp_reserved(ts[off+1].s))gp_fail(p,"invalid std import name");
            snprintf(rel,sizeof(rel),"std/%.63s.n3",ts[off+1].s);
        }else{
            const char* literal=ts[off+1].s;size_t n=strlen(literal);
            if(n<6 || n>=256 || literal[0]!='"' || literal[n-1]!='"')gp_fail(p,"invalid import file name");
            memcpy(rel,literal+1,n-2);rel[n-2]=0;
        }
        char full[GP_MAXPATH];
        if(!strncmp(rel,"pkg:",4)){
            /* M11 package import, resolved by gp_resolve_package. */
            int rc=gp_resolve_package(path,rel,full,sizeof(full));
            if(rc<=0){
                p->ts=ts;p->size=size;p->pos=off+1;
                char msg[200];
                snprintf(msg,sizeof(msg),rc==-2
                    ?"package hash mismatch: %.100s (installed tree "
                     "differs from manifest/lockfile; reinstall with "
                     "tools/nod3pkg.py, see PACKAGES.md)"
                    :rc<0
                    ?"unsafe package import: %.140s"
                    :"package not installed: %.140s (see PACKAGES.md)",rel);
                gp_fail(p,msg);
            }
        }else{
            if(rel[0]=='.' || strchr(rel,'\\') || strchr(rel,':') || rel[0]=='/' ||
               strstr(rel,"..") || strstr(rel,"//") || strcmp(rel+strlen(rel)-3,".n3"))gp_fail(p,"unsafe import path");
            for(const char* x=rel;*x;++x)if(!gp_ident_continue((unsigned char)*x)&&*x!='/'&&*x!='.'&&*x!='-')gp_fail(p,"invalid import path");
            const char* slash=strrchr(path,'/'),*back=strrchr(path,'\\');
            if(!slash || (back && back>slash))slash=back;
            size_t prefix=slash?(size_t)(slash-path)+1:0;
            if(prefix+strlen(rel)>=GP_MAXPATH)gp_fail(p,"import path too long");
            memcpy(full,path,prefix);gp_copy_checked(p,full+prefix,sizeof(full)-prefix,rel);
        }
        const char* child_ns=ns;char qualified_ns[64];
        if(named){
            const char* alias=ts[off+3].s;
            if(gp_reserved(alias)||gp_builtin(alias))gp_fail(p,"reserved import alias");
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
        int cap=ctx->cap?ctx->cap*2:4096;
        GPToken* next=(GPToken*)realloc(ctx->all,(size_t)cap*sizeof(GPToken));
        if(!next)gp_fail(p,"out of memory growing module tokens");
        ctx->all=next;ctx->cap=cap;}
    for(int i=off;i<size-1;++i)ctx->all[ctx->count++]=ts[i];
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
 * Sugar statements tick the agent ops budget as their desugaring. */
typedef struct { GPToken* ts; int n, cap; } GPSugarBuf;
typedef struct { GPParser* p; GPSugarBuf out, synth; int serial, map_serial; } GPSugar;
static void gp_sugar_push(GPSugar* g, GPToken tok){
    if(g->out.n>=GP_MAXTOK)gp_fail(g->p,"too many tokens after sugar desugaring");
    if(g->out.n>=g->out.cap){
        int cap=g->out.cap?g->out.cap*2:4096;
        GPToken* next=(GPToken*)gp_tracked_realloc(g->p,g->out.ts,
            (size_t)cap*sizeof(GPToken));
        if(!next)gp_fail(g->p,"out of memory in sugar desugaring");
        g->out.ts=next;g->out.cap=cap;
    }
    g->out.ts[g->out.n++]=tok;
}
static void gp_sugar_emit(GPSugar* g,const GPToken* tmpl,const char* s,int kind){
    GPToken tok=*tmpl;gp_copy_checked(g->p,tok.s,sizeof(tok.s),s);tok.kind=kind;
    gp_sugar_push(g,tok);
}
static void gp_sugar_synth_push(GPSugar* g, GPToken tok){
    if(g->synth.n>=g->synth.cap){
        int cap=g->synth.cap?g->synth.cap*2:1024;
        GPToken* next=(GPToken*)gp_tracked_realloc(g->p,g->synth.ts,
            (size_t)cap*sizeof(GPToken));
        if(!next)gp_fail(g->p,"out of memory in sugar desugaring");
        g->synth.ts=next;g->synth.cap=cap;
    }
    g->synth.ts[g->synth.n++]=tok;
}
static void gp_sugar_synth(GPSugar* g,const GPToken* tmpl,const char* s,int kind){
    GPToken tok=*tmpl;gp_copy_checked(g->p,tok.s,sizeof(tok.s),s);tok.kind=kind;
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
static void gp_sugar_range(GPSugar* g,int begin,int end,int depth){
    GPParser* p=g->p;
    if(depth>GP_MAXDEPTH){p->pos=begin<end?begin:0;
        gp_fail(p,"sugar nesting limit");}
    int i=begin;
    while(i<end){
        GPToken* t=&p->ts[i];
        /* for x in xs { body } */
        if(!strcmp(t->s,"for")&&gp_sugar_stmt_start(g)){
            if(i+3>=end||p->ts[i+1].kind!=GP_IDENT||
               gp_reserved(p->ts[i+1].s)||gp_builtin(p->ts[i+1].s)||
               strcmp(p->ts[i+2].s,"in")){
                p->pos=i;
                gp_fail(p,"expected 'for x in xs { ... }' repair:"
                    "{\"action\":\"hint\",\"text\":\"for x in xs { ... }\"}");
            }
            char varname[64];gp_copy_checked(p,varname,sizeof(varname),p->ts[i+1].s);
            int d=0,body=-1;
            for(int j=i+3;j<end;++j){
                const char* s=p->ts[j].s;
                if(!strcmp(s,"(")||!strcmp(s,"["))d++;
                else if(!strcmp(s,")")||!strcmp(s,"]")){if(!d)break;d--;}
                else if(!strcmp(s,"{")&&!d){body=j;break;}
                else if(!strcmp(s,";")&&!d)break;
            }
            if(body<0||body==i+3){p->pos=i;
                gp_fail(p,"for expects an iterable and a { } body");}
            int close=gp_sugar_match(g,body,end);
            if(close<0){p->pos=body;gp_fail(p,"unterminated for body");}
            char seq[64],idx[64];
            snprintf(seq,sizeof(seq),"__for%d_s",g->serial);
            snprintf(idx,sizeof(idx),"__for%d_i",g->serial);
            g->serial++;
            gp_sugar_emit(g,t,"{",GP_PUNCT);
            gp_sugar_emit(g,t,"let",GP_IDENT);
            gp_sugar_emit(g,t,seq,GP_IDENT);
            gp_sugar_emit(g,t,"=",GP_PUNCT);
            gp_sugar_emit(g,t,"(",GP_PUNCT);
            gp_sugar_range(g,i+3,body,depth+1);
            gp_sugar_emit(g,t,")",GP_PUNCT);
            gp_sugar_emit(g,t,";",GP_PUNCT);
            gp_sugar_emit(g,t,"var",GP_IDENT);
            gp_sugar_emit(g,t,idx,GP_IDENT);
            gp_sugar_emit(g,t,"=",GP_PUNCT);
            gp_sugar_emit(g,t,"-",GP_PUNCT);
            gp_sugar_emit(g,t,"1",GP_NUMBER);
            gp_sugar_emit(g,t,";",GP_PUNCT);
            gp_sugar_emit(g,t,"while",GP_IDENT);
            gp_sugar_emit(g,t,"(",GP_PUNCT);
            gp_sugar_emit(g,t,idx,GP_IDENT);
            gp_sugar_emit(g,t,"+",GP_PUNCT);
            gp_sugar_emit(g,t,"1",GP_NUMBER);
            gp_sugar_emit(g,t,"<",GP_PUNCT);
            gp_sugar_emit(g,t,"len",GP_IDENT);
            gp_sugar_emit(g,t,"(",GP_PUNCT);
            gp_sugar_emit(g,t,seq,GP_IDENT);
            gp_sugar_emit(g,t,")",GP_PUNCT);
            gp_sugar_emit(g,t,")",GP_PUNCT);
            gp_sugar_emit(g,t,"{",GP_PUNCT);
            gp_sugar_emit(g,t,idx,GP_IDENT);
            gp_sugar_emit(g,t,"=",GP_PUNCT);
            gp_sugar_emit(g,t,idx,GP_IDENT);
            gp_sugar_emit(g,t,"+",GP_PUNCT);
            gp_sugar_emit(g,t,"1",GP_NUMBER);
            gp_sugar_emit(g,t,";",GP_PUNCT);
            gp_sugar_emit(g,t,"var",GP_IDENT);
            gp_sugar_emit(g,t,varname,GP_IDENT);
            gp_sugar_emit(g,t,"=",GP_PUNCT);
            gp_sugar_emit(g,t,seq,GP_IDENT);
            gp_sugar_emit(g,t,"[",GP_PUNCT);
            gp_sugar_emit(g,t,idx,GP_IDENT);
            gp_sugar_emit(g,t,"]",GP_PUNCT);
            gp_sugar_emit(g,t,";",GP_PUNCT);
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
    GPToken* decls=(GPToken*)gp_temp(p,(size_t)(p->size+8)*sizeof(GPToken));
    GPToken* stmts=(GPToken*)gp_temp(p,(size_t)(p->size+8)*sizeof(GPToken));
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
                for(int j=i;j<end;++j)decls[nd++]=p->ts[j];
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
        stmts[ns++]=*t;
        if(!strcmp(t->s,"{")){depth++;boundary=0;}
        else if(!strcmp(t->s,"}")){depth--;boundary=depth==0;}
        else boundary=depth==0&&!strcmp(t->s,";");
        i++;
    }
    if(!ns)return;
    if(has_main){p->pos=first_stmt;
        gp_fail(p,"top-level statements with fn main repair:"
            "{\"action\":\"hint\",\"text\":\"drop the fn main wrapper or the statements\"}");}
    GPToken* out=(GPToken*)gp_temp(p,(size_t)(p->size+8)*sizeof(GPToken));
    int n=0;
    for(int i=0;i<nd;++i)out[n++]=decls[i];
    GPToken tmpl=stmts[0];
    const char* head[]={"fn","main","(",")","{",NULL};
    for(int i=0;head[i];++i){GPToken tok=tmpl;
        gp_copy_checked(p,tok.s,sizeof(tok.s),head[i]);
        tok.kind=i<2?GP_IDENT:GP_PUNCT;out[n++]=tok;}
    for(int i=0;i<ns;++i)out[n++]=stmts[i];
    {GPToken tok=tmpl;gp_copy_checked(p,tok.s,sizeof(tok.s),"}");
     tok.kind=GP_PUNCT;out[n++]=tok;}
    p->ts=out;p->size=n;
}
static void gp_desugar_sugar(GPParser* p){
    GPSugar g;g.p=p;g.out.ts=(GPToken*)gp_temp(p,4096*sizeof(GPToken));
    g.out.n=0;g.out.cap=4096;g.serial=0;g.map_serial=0;
    g.synth.ts=(GPToken*)gp_temp(p,1024*sizeof(GPToken));
    g.synth.n=0;g.synth.cap=1024;
    gp_sugar_script_wrap(p);
    gp_sugar_range(&g,0,p->size,0);
    for(int i=0;i<g.synth.n;++i)gp_sugar_push(&g,g.synth.ts[i]);
    p->ts=g.out.ts;p->size=g.out.n;
}
static void gp_desugar_closures(GPParser* p);
#include "nod3_capabilities.h"
static void gp_rewrite_namespaces(GPParser* p){
    gp_capabilities_process(p);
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
                gp_copy_checked(p,tok.s,sizeof(tok.s),full);
                i+=2;rewritten=1;break;
            }
        }
        if(!rewritten&&tok.kind==GP_IDENT && p->file_ns[file][0] &&
           !(i>0&&!strcmp(original[i-1].s,".")) &&
           !(i+1<p->size&&!strcmp(original[i+1].s,":"))){
            for(int j=0;j<nd;++j){
                GPNamespaceSymbol* item=&definitions[j];
                if(!strcmp(item->ns,p->file_ns[file])&&!strcmp(item->name,tok.s)){
                    gp_copy_checked(p,tok.s,sizeof(tok.s),item->mangled);
                    break;
                }
            }
        }
        p->ts[write++]=tok;
    }
    p->size=write;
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
        eof->line=1;eof->col=1;eof->file_id=0;gp_copy_checked(p,eof->s,sizeof(eof->s),"<eof>");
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
    free(p->temps);free(p->out.data);free(ctx.all);free(p);return result;
}

#endif
