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
typedef struct {char name[64],ret[64],params[GP_MAXARGS][64],types[GP_MAXARGS][64];int nargs,body,local_slots,native_sig;} GPFunc;
typedef struct {char name[64],cname[48],type[64];int depth,mutable,native;} GPVar; /* native: 0 boxed slot, 1 double, 2 bool int */
typedef struct {char name[64];int fields;char names[GP_MAXFIELDS][64], types[GP_MAXFIELDS][64];} GPType;
typedef struct {char alias[64];char path[GP_MAXPATH];N3Module* mod;int inputs;} GPGraph;
typedef struct {char* data;size_t len,cap;} GPBuffer;
typedef struct {int owner_file;char alias[64],target_ns[64];} GPImportAlias;
/* M9 capability categories (bitmask). Declaration in the root file only:
 *   capabilities file_read "data", file_write "out", env, process;
 * No declaration = legacy full access. A declaration denies every
 * category it does not name, at compile time, on both backends. */
enum { GP_CAP_FILE_READ=1, GP_CAP_FILE_WRITE=2, GP_CAP_ENV=4,
       GP_CAP_PROCESS=8, GP_CAP_NETWORK=16, GP_CAP_STDIN=32 };
#define GP_CAP_MAXROOTS 8
typedef struct {GPToken* ts;int size,pos,tok_cap;GPFunc funcs[GP_MAXFUNC];int nf;GPGraph graphs[GP_MAXGRAPH];int ng;GPType types[GP_MAXTYPE];int nt;GPVar vars[GP_MAXVAR];int nv,depth,loops,serial,slot_used,loop_slot_floor[GP_MAXDEPTH],current_function,temp_count,current_file,files; unsigned char slot_native[GP_MAXVAR]; char filenames[GP_MAXMOD][GP_MAXPATH]; GPBuffer out; jmp_buf abort; char error[512];void** temps;int ntemps,maxtemps;char file_ns[GP_MAXMOD][64];GPImportAlias aliases[GP_MAXMOD*4];int alias_count;char import_stack[12][GP_MAXPATH];int import_stack_size;void* pending_allocation;
 int cap_declared,cap_mask,cap_rootless_mask;
 char cap_roots[2][GP_CAP_MAXROOTS][256];int cap_nroots[2];} GPParser;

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
    va_list ap;va_start(ap,fmt);int n=vsnprintf(NULL,0,fmt,ap);va_end(ap);
    if(n<0||n>300000)gp_fail(p,"expression too long");
    char* out=(char*)gp_temp(p,(size_t)n+1);
    va_start(ap,fmt);vsnprintf(out,(size_t)n+1,fmt,ap);va_end(ap);return out;
}
static void gp_emit(GPParser* p,const char* fmt,...) {
    va_list ap;va_start(ap,fmt);int n=vsnprintf(NULL,0,fmt,ap);va_end(ap);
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
            t->kind=GP_PUNCT;const char* two[]={"==","!=","<=",">=","&&","||","->",NULL};int found=0;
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
static void gp_expect(GPParser* p,const char* s){if(!gp_take(p,s)){char msg[128];snprintf(msg,sizeof(msg),"expected '%s'",s);gp_fail(p,msg);}}
static int gp_reserved(const char* s) {
    const char* keys[]={"fn","let","var","if","else","while","return","true","false","nil","and","or","not","break","continue","for","type","port","prove","seek","clock","in","app","void","capabilities",NULL};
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
 "sin","cos","tan","asin","acos","atan","atan2","sinh","cosh","tanh","log","log10","exp","pow",NULL};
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
        {"log",1,1},{"log10",1,1},{"exp",1,1},{"pow",2,2}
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
static int gp_native_kind(const char* type){
    if(!strcmp(type,"int")||!strcmp(type,"num"))return 1;
    if(!strcmp(type,"bool"))return 2;
    return 0;
}
static void gp_addvar(GPParser* p,const char* name,const char* cname,const char* type,int mutable,int native){
    if(p->nv>=GP_MAXVAR)gp_fail(p,"too many variables");
    for(int i=p->nv-1;i>=0&&p->vars[i].depth==p->depth;--i)if(!strcmp(p->vars[i].name,name))gp_fail(p,"duplicate local variable");
    GPVar* v=&p->vars[p->nv++];gp_copy_checked(p,v->name,sizeof(v->name),name);gp_copy_checked(p,v->cname,sizeof(v->cname),cname);gp_copy_checked(p,v->type,sizeof(v->type),type);v->mutable=mutable;v->depth=p->depth;v->native=native;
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
    for(int i=0;i<p->nf;++i){GPFunc* fn=&p->funcs[i];
        fn->native_sig=gp_native_kind(fn->ret)!=0 && strcmp(fn->name,"main")!=0;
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
               !strcmp(name,"try_tcp_listen")||!strcmp(name,"try_tcp_accept"))return "map";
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
static int gp_slot(GPParser* p){if(p->temp_count>=GP_MAXTEMP)gp_fail(p,"expression needs too many temporaries");return p->temp_count++;}
static void gp_expr_start(GPParser* p){p->temp_count=0;}
static char* gp_expr(GPParser* p,int prec,int level);
static char* gp_typed_expr(GPParser* p,const char* type,char* expr,const char* known);
static char* gp_primary(GPParser* p,int level){
    if(level>GP_MAXDEPTH)gp_fail(p,"expression nesting limit");
    int primary_start=p->pos;
    GPToken* t=&p->ts[p->pos++];char* out=NULL;
    if(t->kind==GP_NUMBER)out=gp_fmt(p,"n3g_num(%s)",t->s);
    else if(t->kind==GP_STRING)out=gp_fmt(p,"n3g_str(%s)",t->s);
    else if(!strcmp(t->s,"true"))out=gp_fmt(p,"n3g_bool(1)");
    else if(!strcmp(t->s,"false"))out=gp_fmt(p,"n3g_bool(0)");
    else if(!strcmp(t->s,"nil"))out=gp_fmt(p,"n3g_nil()");
    else if(!strcmp(t->s,"(") ){out=gp_expr(p,1,level+1);gp_expect(p,")");}
    else if(!strcmp(t->s,"-")||!strcmp(t->s,"!")||!strcmp(t->s,"not")){
        int operand_begin=p->pos;char* a=gp_expr(p,7,level+1);
        const char* operand_type=gp_known_type(p,operand_begin,p->pos);
        gp_check_unary_operand(p,t->s,operand_type);
        if(!strcmp(t->s,"-")&&gp_known_numeric(operand_type))
            out=gp_fmt(p,"n3g_num(-(%s).as.number)",a);
        else if(strcmp(t->s,"-")&&!strcmp(operand_type,"bool"))
            out=gp_fmt(p,"n3g_bool(!(%s).as.boolean)",a);
        else
            out=gp_fmt(p,"n3g_unary(\"%s\",%s)",!strcmp(t->s,"not")?"!":t->s,a);
    } else if(t->kind==GP_IDENT) {
        if(gp_take(p,"(")){
            char* args[GP_MAXARGS];int n=0;int arg_start[GP_MAXARGS],arg_end[GP_MAXARGS];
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
                for(int i=0;i<n;++i){slots[i]=gp_slot(p);prefix=gp_fmt(p,"%sn3g_tmp[%d]=%s,",prefix,slots[i],args[i]);}
                if(!strcmp(t->s,"__check")){
                    /* second arg is a type-name string literal from desugar */
                    if(arg_end[1]!=arg_start[1]+1||
                       p->ts[arg_start[1]].kind!=GP_STRING)
                        gp_fail(p,"internal check expects type literal");
                    out=gp_fmt(p,"%sn3g_check_value(n3g_tmp[%d],%s))",
                        prefix,slots[0],p->ts[arg_start[1]].s);
                }else if(!strcmp(t->s,"__cap_check")){
                    /* second arg is 0 (file_read roots) or 1 (file_write
                     * roots) from the capability pass; returns the path
                     * or nil when outside every declared root. */
                    if(arg_end[1]!=arg_start[1]+1||
                       p->ts[arg_start[1]].kind!=GP_NUMBER)
                        gp_fail(p,"internal cap check expects kind literal");
                    int kind=atoi(p->ts[arg_start[1]].s);
                    if(kind<0||kind>1)gp_fail(p,"internal cap check kind");
                    out=gp_fmt(p,"%sn3g_cap_check(n3g_tmp[%d],n3g_cap_roots_%d,%d))",
                        prefix,slots[0],kind,p->cap_nroots[kind]);
                }else{
                    const char* fn=!strcmp(t->s,"__fn_new")?"n3g_fn_new":
                        !strcmp(t->s,"__fn_id")?"n3g_fn_id":"n3g_fn_env";
                    out=gp_fmt(p,"%s%s(",prefix,fn);
                    for(int i=0;i<n;++i)out=gp_fmt(p,"%s%sn3g_tmp[%d]",out,i?",":"",slots[i]);
                    out=gp_fmt(p,"%s))",out);
                }
            }else if(gp_builtin(t->s)){
                gp_check_builtin_arity(p,t->s,n);
                char* prefix=gp_fmt(p,"(");int slots[GP_MAXARGS];
                for(int i=0;i<n;++i){slots[i]=gp_slot(p);prefix=gp_fmt(p,"%sn3g_tmp[%d]=%s,",prefix,slots[i],args[i]);}
                /* CI #21: hot collection builtins emit direct runtime
                 * calls, not the varargs strcmp dispatch. Same arity
                 * (checked above), semantics and error messages; loops
                 * in std/sort.n3 no longer pay dispatch per element and
                 * MSVC /O2 no longer inlines the dispatch body at every
                 * call site when compiling the generated C. */
                const char* direct=
                    !strcmp(t->s,"push")?"n3g_b_push":
                    !strcmp(t->s,"set")?"n3g_b_set":
                    !strcmp(t->s,"get")?"n3g_get":
                    !strcmp(t->s,"len")?"n3g_b_len":
                    !strcmp(t->s,"map")?"n3g_map":
                    !strcmp(t->s,"list")?"n3g_b_list":
                    !strcmp(t->s,"print")?"n3g_b_print":NULL;
                if(direct){
                    int variadic=!strcmp(direct,"n3g_b_list")||
                        !strcmp(direct,"n3g_b_print");
                    out=variadic?gp_fmt(p,"%s%s(%d",prefix,direct,n)
                                :gp_fmt(p,"%s%s(",prefix,direct);
                    for(int i=0;i<n;++i)out=gp_fmt(p,"%s%sn3g_tmp[%d]",out,
                        variadic||i?",":"",slots[i]);
                    out=gp_fmt(p,"%s))",out);
                }else{
                    out=gp_fmt(p,"%sn3g_builtin(\"%s\",%d",prefix,t->s,n);
                    for(int i=0;i<n;++i)out=gp_fmt(p,"%s,n3g_tmp[%d]",out,slots[i]);
                    out=gp_fmt(p,"%s))",out);
                }
            }else {
                int seeking=0;GPGraph* graph=gp_findgraph(p,t->s,&seeking);
                GPType* record=gp_findtype(p,t->s);
                GPFunc* f=gp_findfunc(p,t->s);
                if(!f&&!graph&&!record)gp_fail(p,"undefined function");
                if(record && record->fields!=n)gp_fail(p,"wrong record constructor arity");
                if(graph && graph->inputs!=n)gp_fail(p,"wrong graph arity");
                if(f && f->nargs!=n)gp_fail(p,"wrong function arity");
                for(int i=0;i<n;++i){
                    if(record)gp_static_check(p,record->types[i],arg_start[i],arg_end[i]);
                    else if(graph)gp_static_check(p,"num",arg_start[i],arg_end[i]);
                    else if(f)gp_static_check(p,f->types[i],arg_start[i],arg_end[i]);
                }
                if(graph && seeking && !graph->mod->has_seek)gp_fail(p,"graph has no seek declaration");
                char* prefix=gp_fmt(p,"(");int slots[GP_MAXARGS];
                for(int i=0;i<n;++i){slots[i]=gp_slot(p);prefix=gp_fmt(p,"%sn3g_tmp[%d]=%s,",prefix,slots[i],args[i]);}
                if(record){
                    int ti=(int)(record-p->types);
                    for(int i=0;i<n;++i)prefix=gp_fmt(p,"%sn3g_tmp[%d]=n3g_tmp[%d],",prefix,GP_MAXTEMP+i,slots[i]);
                    out=gp_fmt(p,"%sn3g_record_create(\"%s\",%d,n3g_record_%d_names,n3g_record_%d_types,&n3g_tmp[%d])",
                               prefix,record->name,n,ti,ti,GP_MAXTEMP);
                }
                else if(graph){int gi=(int)(graph-p->graphs);
                    for(int i=0;i<n;++i)prefix=gp_fmt(p,"%sn3g_tmp[%d]=n3g_tmp[%d],",prefix,GP_MAXTEMP+i,slots[i]);
                    char* input=n?gp_fmt(p,"&n3g_tmp[%d]",GP_MAXTEMP):"NULL";
                    out=gp_fmt(p,"%sn3g_graph_%d(%d,%d,%s)",prefix,gi,seeking,n,input);
                }
                else if(f->native_sig){
                    out=gp_fmt(p,"%s%s(n3g_nfn_%s(",prefix,
                        gp_native_kind(f->ret)==1?"n3g_num":"n3g_bool",t->s);
                    for(int i=0;i<n;++i){
                        char* arg=gp_fmt(p,"n3g_tmp[%d]",slots[i]);
                        char* typed=gp_typed_expr(p,f->types[i],arg,
                            gp_known_type(p,arg_start[i],arg_end[i]));
                        out=gp_fmt(p,"%s%s(%s).as.%s",out,i?",":"",typed,
                            gp_native_kind(f->types[i])==1?"number":"boolean");}
                    out=gp_fmt(p,"%s))",out);}
                else {out=gp_fmt(p,"%sn3g_fn_%s(",prefix,t->s);
                    for(int i=0;i<n;++i)out=gp_fmt(p,"%s%sn3g_tmp[%d]",out,i?",":"",slots[i]);
                    out=gp_fmt(p,"%s)",out);}
                out=gp_fmt(p,"%s)",out);
            }
        }else {GPVar* v=gp_findvar(p,t->s);if(!v)gp_fail(p,"unknown variable");
            if(v->native==1)out=gp_fmt(p,"n3g_num(%s)",v->cname);
            else if(v->native==2)out=gp_fmt(p,"n3g_bool(%s)",v->cname);
            else out=gp_fmt(p,"%s",v->cname);}
    }else gp_fail(p,"expected expression");
    for(;;){
        if(gp_take(p,"[")){char* idx=gp_expr(p,1,level+1);gp_expect(p,"]");int a=gp_slot(p),b=gp_slot(p);
            out=gp_fmt(p,"(n3g_tmp[%d]=%s,n3g_tmp[%d]=%s,n3g_get(n3g_tmp[%d],n3g_tmp[%d]))",a,out,b,idx,a,b);continue;}
        if(gp_take(p,".")){const char* field=gp_name(p,0);
            const char* source_type=gp_known_type(p,primary_start,p->pos-2);
            GPType* record=gp_findtype(p,source_type);
            if(record){
                int found=0;
                for(int i=0;i<record->fields;++i)
                    if(!strcmp(record->names[i],field)){found=1;break;}
                if(!found)gp_fail(p,"unknown record field");
            }
            out=gp_fmt(p,"n3g_record_get(%s,\"%s\")",out,field);continue;}
        break;
    }
    return out;
}
static char* gp_expr(GPParser* p,int minprec,int level){
    int left_begin=p->pos;
    char* left=gp_primary(p,level+1);
    for(;;){int op=gp_prec(p->ts[p->pos].s);if(op<minprec||!op)break;
        int left_end=p->pos;
        char* s=p->ts[p->pos++].s;int right_begin=p->pos;
        char* right=gp_expr(p,op+1,level+1);
        const char* left_type=gp_known_type(p,left_begin,left_end);
        const char* right_type=gp_known_type(p,right_begin,p->pos);
        gp_check_binary_operands(p,s,left_type,right_type);
        if(!strcmp(s,"and")||!strcmp(s,"&&"))left=gp_fmt(p,"(n3g_truth(%s)?n3g_bool(n3g_truth(%s)):n3g_bool(0))",left,right);
        else if(!strcmp(s,"or")||!strcmp(s,"||"))left=gp_fmt(p,"(n3g_truth(%s)?n3g_bool(1):n3g_bool(n3g_truth(%s)))",left,right);
        else {int a=gp_slot(p),b=gp_slot(p);
            /* Fast path: both operands statically numeric -> unboxed C
               arithmetic, no strcmp dispatch, no kind checks. Operand
               evaluation order is preserved through the temp slots. */
            if(gp_known_numeric(left_type)&&gp_known_numeric(right_type)){
                if(!strcmp(s,"+")||!strcmp(s,"-")||!strcmp(s,"*"))
                    left=gp_fmt(p,"(n3g_tmp[%d]=%s,n3g_tmp[%d]=%s,n3g_num(n3g_tmp[%d].as.number%s n3g_tmp[%d].as.number))",a,left,b,right,a,s,b);
                else if(!strcmp(s,"/"))
                    left=gp_fmt(p,"(n3g_tmp[%d]=%s,n3g_tmp[%d]=%s,n3g_num(n3g_div_fast(n3g_tmp[%d].as.number,n3g_tmp[%d].as.number)))",a,left,b,right,a,b);
                else if(!strcmp(s,"%"))
                    left=gp_fmt(p,"(n3g_tmp[%d]=%s,n3g_tmp[%d]=%s,n3g_num(n3g_mod_fast(n3g_tmp[%d].as.number,n3g_tmp[%d].as.number)))",a,left,b,right,a,b);
                else
                    left=gp_fmt(p,"(n3g_tmp[%d]=%s,n3g_tmp[%d]=%s,n3g_bool(n3g_tmp[%d].as.number%s n3g_tmp[%d].as.number))",a,left,b,right,a,s,b);
            }else if(!strcmp(left_type,"bool")&&!strcmp(right_type,"bool")&&
                     (!strcmp(s,"==")||!strcmp(s,"!=")))
                left=gp_fmt(p,"(n3g_tmp[%d]=%s,n3g_tmp[%d]=%s,n3g_bool(n3g_tmp[%d].as.boolean%s n3g_tmp[%d].as.boolean))",a,left,b,right,a,s,b);
            else
                left=gp_fmt(p,"(n3g_tmp[%d]=%s,n3g_tmp[%d]=%s,n3g_binary(\"%s\",n3g_tmp[%d],n3g_tmp[%d]))",a,left,b,right,s,a,b);}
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
static char* gp_typed_expr(GPParser* p,const char* type,char* expr,const char* known){
    if(!strcmp(type,"any"))return expr;
    if(!strcmp(type,"int")){
        if(!strcmp(known,"int"))return expr;
        return gp_fmt(p,"n3g_check_int(%s)",expr);
    }
    if(!strcmp(type,"num")&&gp_known_numeric(known))return expr;
    if(!strcmp(type,"bool")){
        if(!strcmp(known,"bool"))return expr;
        return gp_fmt(p,"n3g_check_bool(%s)",expr);
    }
    if(!strcmp(type,known))return expr;
    if(!strcmp(type,"num"))return gp_fmt(p,"n3g_check_num(%s)",expr);
    return gp_fmt(p,"n3g_typed(%s,\"%s\")",expr,type);
}
static void gp_statement(GPParser* p,int level){
    gp_emit_source_line(p);
    gp_expr_start(p);
    if(level>GP_MAXDEPTH)gp_fail(p,"statement nesting limit");
    if(gp_is(p,"{")){gp_block(p,level+1);return;}
    if(gp_take(p,"let")||gp_take(p,"var")){
        int mutable=!strcmp(p->ts[p->pos-1].s,"var");char name[64];gp_copy_checked(p,name,sizeof(name),gp_name(p,1));
        char type[64]="any";if(gp_take(p,":"))gp_type(p,type);gp_expect(p,"=");
        int expr_begin=p->pos;char* expr=gp_expr(p,1,0);int expr_end=p->pos;
        gp_static_check(p,type,expr_begin,expr_end);gp_expect(p,";");
        int native=gp_native_kind(type);int slot=p->slot_used++;
        if(slot<GP_MAXVAR)p->slot_native[slot]=(unsigned char)native;
        char cname[48];
        char* typed=gp_typed_expr(p,type,expr,gp_known_type(p,expr_begin,expr_end));
        if(native){
            snprintf(cname,sizeof(cname),"n3g_v_%d",slot);
            gp_emit(p,"%s %s=(%s).as.%s;\n",native==1?"double":"int",cname,typed,
                    native==1?"number":"boolean");
        }else{
            snprintf(cname,sizeof(cname),"n3g_slots[%d]",slot);
            gp_emit(p,"%s=%s;\n",cname,typed);
        }
        gp_addvar(p,name,cname,type,mutable,native);return;
    }
    if(gp_take(p,"if")){
        gp_expect(p,"(");int cb=p->pos;char* cond=gp_expr(p,1,0);
        gp_static_check(p,"bool",cb,p->pos);
        gp_expect(p,")");
        if(!strcmp(gp_known_type(p,cb,p->pos-1),"bool"))gp_emit(p,"if((%s).as.boolean)",cond);
        else gp_emit(p,"if(n3g_truth(%s))",cond);
        gp_block(p,level+1);
        if(gp_take(p,"else")){gp_emit(p,"else ");if(gp_is(p,"if"))gp_statement(p,level+1);else gp_block(p,level+1);}return;
    }
    if(gp_take(p,"while")){
        gp_expect(p,"(");int cb=p->pos;char* cond=gp_expr(p,1,0);
        gp_static_check(p,"bool",cb,p->pos);gp_expect(p,")");
        if(!strcmp(gp_known_type(p,cb,p->pos-1),"bool"))
            gp_emit(p,"while((n3g_tmps_reset(n3g_tmp,%d),(%s).as.boolean))",GP_MAXTEMP+GP_MAXARGS,cond);
        else
            gp_emit(p,"while((n3g_tmps_reset(n3g_tmp,%d),n3g_truth(%s)))",GP_MAXTEMP+GP_MAXARGS,cond);
        if(p->loops>=GP_MAXDEPTH)gp_fail(p,"loop nesting limit exceeded");
        p->loop_slot_floor[p->loops]=p->slot_used;p->loops++;gp_block(p,level+1);p->loops--;return;
    }
    if(gp_take(p,"return")){
        int expr_begin=p->pos;
        char* out=gp_is(p,";")?gp_fmt(p,"n3g_nil()"):gp_expr(p,1,0);
        gp_static_check(p,p->funcs[p->current_function].ret,expr_begin,p->pos);
        const char* ret_type=p->funcs[p->current_function].ret;
        const char* known=gp_known_type(p,expr_begin,p->pos);
        gp_expect(p,";");
        if(p->funcs[p->current_function].native_sig){
            char* typed=gp_typed_expr(p,ret_type,out,known);
            gp_emit(p,"return %s((%s).as.%s);\n",
                gp_native_kind(ret_type)==1?"n3g_leave_double":"n3g_leave_bool",
                typed,gp_native_kind(ret_type)==1?"number":"boolean");
        }
        else if(!strcmp(ret_type,"any")||
           (!strcmp(ret_type,"int")&&!strcmp(known,"int"))||
           (!strcmp(ret_type,"num")&&gp_known_numeric(known))||
           (!strcmp(ret_type,known)))
            gp_emit(p,"return n3g_return_fast(%s);\n",out);
        else if(!strcmp(ret_type,"int"))
            gp_emit(p,"return n3g_return_int(%s);\n",out);
        else
            gp_emit(p,"return n3g_return(%s,\"%s\");\n",out,ret_type);
        return;
    }
    if(gp_take(p,"break")||gp_take(p,"continue")){
        int is_continue=!strcmp(p->ts[p->pos-1].s,"continue");
        if(!p->loops)gp_fail(p,is_continue?"continue outside loop":"break outside loop");
        gp_expect(p,";");
        for(int i=p->loop_slot_floor[p->loops-1];i<p->slot_used;++i)if(!p->slot_native[i])gp_emit(p,"n3g_slots[%d]=n3g_nil();\n",i);
        gp_emit(p,is_continue?"continue;\n":"break;\n");return;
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
        int rhs_begin=p->pos;char* rhs=gp_expr(p,1,0);
        if(record){for(int i=0;i<record->fields;++i)
            if(!strcmp(record->names[i],field))gp_static_check(p,record->types[i],rhs_begin,p->pos);}
        gp_expect(p,";");
        gp_emit(p,"n3g_record_set(%s,\"%s\",%s);\n",cname,field,rhs);return;
    }
    if(p->ts[p->pos].kind==GP_IDENT && !strcmp(p->ts[p->pos+1].s,"=")){
        char name[64];gp_copy_checked(p,name,sizeof(name),p->ts[p->pos].s);p->pos+=2;GPVar* v=gp_findvar(p,name);
        if(!v)gp_fail(p,"assignment to unknown variable");
        if(!v->mutable)gp_fail(p,"assignment to immutable let");
        char c[48],type[64];int native=v->native;
        gp_copy_checked(p,c,sizeof(c),v->cname);gp_copy_checked(p,type,sizeof(type),v->type);
        int rhs_begin=p->pos;char* rhs=gp_expr(p,1,0);
        gp_static_check(p,type,rhs_begin,p->pos);gp_expect(p,";");
        char* typed=gp_typed_expr(p,type,rhs,gp_known_type(p,rhs_begin,p->pos));
        if(native)gp_emit(p,"%s=(%s).as.%s;\n",c,typed,native==1?"number":"boolean");
        else gp_emit(p,"%s=%s;\n",c,typed);
        return;
    }
    char* expr=gp_expr(p,1,0);gp_expect(p,";");gp_emit(p,"(void)(%s);\n",expr);
}
static int gp_block(GPParser* p,int level){
    gp_expect(p,"{");gp_emit(p,"{\n");int save=p->nv,start_slot=p->slot_used;p->depth++;int last_terminal=0;
    while(!gp_is(p,"}")){
        if(p->ts[p->pos].kind==GP_END)gp_fail(p,"unterminated block");
        const int terminal=gp_is(p,"return")?2:((gp_is(p,"break")||gp_is(p,"continue"))?1:0);
        gp_emit(p,"n3g_tmps_reset(n3g_tmp,%d);\n",GP_MAXTEMP+GP_MAXARGS);
        gp_statement(p,level+1);last_terminal=terminal;
    }
    gp_expect(p,"}");
    /* Clear out-of-scope locals at normal lexical exit. Early loop exits clear
       their active slot range before break/continue; return releases the frame. */
    /* On a direct return, the runtime releases the frame itself.
       On break/continue, loop slots were cleared at the jump site. */
    if(!last_terminal)for(int i=start_slot;i<p->slot_used;++i)if(!p->slot_native[i])gp_emit(p,"n3g_slots[%d]=n3g_nil();\n",i);
    p->nv=save;p->depth--;gp_emit(p,"}\n");return last_terminal==2;
}
static void gp_generate(GPParser* p){
    gp_emit(p,"/* GENERATED BY NOD3 --general. C11 backend. */\n#include \"nod3_general_runtime.h\"\n\n");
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
            gp_emit(p,"static %s n3g_nfn_%s(",gp_native_kind(fn->ret)==1?"double":"int",fn->name);
            if(!fn->nargs)gp_emit(p,"void");
            for(int j=0;j<fn->nargs;++j)
                gp_emit(p,"%s%s n3g_v_%d",j?",":"",gp_native_kind(fn->types[j])==1?"double":"int",j);
            gp_emit(p,");\n");
        }
        gp_emit(p,"static N3GValue n3g_fn_%s(",fn->name);
        if(!fn->nargs)gp_emit(p,"void");
        for(int j=0;j<fn->nargs;++j)gp_emit(p,"%sN3GValue n3g_p_%d_%d",j?",":"",f,j);
        gp_emit(p,");\n");}
    gp_emit(p,"\n");
    for(int f=0;f<p->nf;++f){GPFunc* fn=&p->funcs[f];p->current_function=f;p->pos=fn->body;p->nv=0;p->depth=0;p->loops=0;
        p->slot_used=0;memset(p->slot_native,0,sizeof(p->slot_native));
        if(fn->native_sig){
            gp_emit(p,"static %s n3g_nfn_%s(",gp_native_kind(fn->ret)==1?"double":"int",fn->name);
            if(!fn->nargs)gp_emit(p,"void");
            for(int j=0;j<fn->nargs;++j)
                gp_emit(p,"%s%s n3g_v_%d",j?",":"",gp_native_kind(fn->types[j])==1?"double":"int",j);
            gp_emit(p,"){\n");
        }else{
            gp_emit(p,"static N3GValue n3g_fn_%s(",fn->name);
            if(!fn->nargs)gp_emit(p,"void");
            for(int j=0;j<fn->nargs;++j)gp_emit(p,"%sN3GValue n3g_p_%d_%d",j?",":"",f,j);
            gp_emit(p,"){\n");
        }
        gp_emit(p,"N3GValue n3g_tmp[%d]={0};\nN3GValue n3g_slots[%d]={0};\n"
                "n3g_enter(\"%s\");n3g_roots_register(n3g_slots,%d,n3g_tmp,%d);\n",
                GP_MAXTEMP+GP_MAXARGS,fn->local_slots?fn->local_slots:1,fn->name,fn->local_slots?fn->local_slots:1,GP_MAXTEMP+GP_MAXARGS);
        for(int j=0;j<fn->nargs;++j){
            int native=gp_native_kind(fn->types[j]);int slot=p->slot_used++;
            if(slot<GP_MAXVAR)p->slot_native[slot]=(unsigned char)native;
            char cname[48],param[48];
            snprintf(param,sizeof(param),"n3g_p_%d_%d",f,j);
            if(fn->native_sig){
                snprintf(cname,sizeof(cname),"n3g_v_%d",slot);
                gp_addvar(p,fn->params[j],cname,fn->types[j],1,native);continue;
            }
            char* typed=gp_typed_expr(p,fn->types[j],gp_fmt(p,"%s",param),"any");
            if(native){
                snprintf(cname,sizeof(cname),"n3g_v_%d",slot);
                gp_emit(p,"%s %s=(%s).as.%s;\n",native==1?"double":"int",cname,typed,
                        native==1?"number":"boolean");
            }else{
                snprintf(cname,sizeof(cname),"n3g_slots[%d]",slot);
                gp_emit(p,"%s=%s;\n",cname,typed);
            }
            gp_addvar(p,fn->params[j],cname,fn->types[j],1,native);}
        const int already_returned=gp_block(p,0);
        if(fn->native_sig){
            if(!already_returned)
                gp_emit(p,"n3g_error(\"missing return in %s\");return %s;\n}\n",fn->name,
                    gp_native_kind(fn->ret)==1?"0.0":"0");
            else gp_emit(p,"}\n");
            gp_emit(p,"static N3GValue n3g_fn_%s(",fn->name);
            if(!fn->nargs)gp_emit(p,"void");
            for(int j=0;j<fn->nargs;++j)gp_emit(p,"%sN3GValue n3g_p_%d_%d",j?",":"",f,j);
            gp_emit(p,"){return %s(n3g_nfn_%s(",gp_native_kind(fn->ret)==1?"n3g_num":"n3g_bool",fn->name);
            for(int j=0;j<fn->nargs;++j){
                char* typed=gp_typed_expr(p,fn->types[j],gp_fmt(p,"n3g_p_%d_%d",f,j),"any");
                gp_emit(p,"%s(%s).as.%s",j?",":"",typed,
                    gp_native_kind(fn->types[j])==1?"number":"boolean");}
            gp_emit(p,"));}\n\n");
        }
        else if(!already_returned)gp_emit(p,"return n3g_return(n3g_nil(),\"%s\");\n}\n\n",fn->ret);
        else gp_emit(p,"}\n\n");
    }
    gp_emit(p,"int main(int argc,char**argv){\nn3g_set_program_args(argc,argv);\n");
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
 * resolve identically. The compiler does not re-verify hashes; that
 * is the installer's job (declared in PACKAGES.md). */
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
static int gp_pkg_try_dir(const char* pkgdir,const char* module,
                          char* full,size_t cap){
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
    return gp_path_is_file(full)?1:0;
}
/* Resolve "pkg:name[/module.n3]" against the importing file's
 * ancestors. Returns 1 on success; 0 not found; -1 unsafe. */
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
            int rc=gp_pkg_try_dir(pkgdir,module,full,cap);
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
        int rc=gp_pkg_try_dir(pkgdir,module,full,cap);
        if(rc)return rc;
    }
    const char* env=getenv("NOD3_PACKAGES");
    if(env&&*env){
        char pkgdir[GP_MAXPATH];
        if(snprintf(pkgdir,sizeof(pkgdir),"%s/%s",env,name)
           <(int)sizeof(pkgdir)){
            int rc=gp_pkg_try_dir(pkgdir,module,full,cap);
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
        if(!plain&&!named){
            p->ts=ts;p->size=size;p->pos=off;
            gp_fail(p,"expected import \"file.n3\" [as Alias];");
        }
        const char* literal=ts[off+1].s;size_t n=strlen(literal);
        if(n<6 || n>=256 || literal[0]!='"' || literal[n-1]!='"')gp_fail(p,"invalid import file name");
        char rel[256];memcpy(rel,literal+1,n-2);rel[n-2]=0;
        char full[GP_MAXPATH];
        if(!strncmp(rel,"pkg:",4)){
            /* M11 package import, resolved by gp_resolve_package. */
            int rc=gp_resolve_package(path,rel,full,sizeof(full));
            if(rc<=0){
                p->ts=ts;p->size=size;p->pos=off+1;
                char msg[200];
                snprintf(msg,sizeof(msg),rc<0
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
