/* M9 capability declarations: shared compile-time enforcement for the
 * General C11 and PE64 IR79 backends (both consume this token stream).
 *
 *   capabilities file_read "data", file_write "out", env, process;
 *
 * Rules:
 * - Only in the root source file, at top level, at most once.
 *   `capabilities;` declares no capabilities at all.
 * - No declaration = legacy full access (existing programs unchanged).
 * - With a declaration, a builtin whose category is not declared is a
 *   compile-time error (file:line:col) on both backends, including
 *   builtins reached through imported std modules.
 * - file_read/file_write may carry relative directory roots (max 8
 *   each). Every path argument is then wrapped in __cap_check(path,kind)
 *   which returns the path, or nil when it is absolute, contains a ".."
 *   component, or is outside every declared root (lexical check only:
 *   symlinks are not resolved, on either backend). try_* builtins turn
 *   nil into {"ok":false,"error":"capability_denied"}; file_exists
 *   returns false; fatal read/write builtins exit 2.
 * - Categories: file_read, file_write, env, process, network
 *   (M10: the try_tcp_* builtins), stdin.
 *   args(), now_epoch(), monotonic(), sleep_ms(), exit() need none.
 */
#ifndef NOD3_CAPABILITIES_H
#define NOD3_CAPABILITIES_H

static int gp_cap_bit(const char* name){
    if(!strcmp(name,"file_read"))return GP_CAP_FILE_READ;
    if(!strcmp(name,"file_write"))return GP_CAP_FILE_WRITE;
    if(!strcmp(name,"env"))return GP_CAP_ENV;
    if(!strcmp(name,"process"))return GP_CAP_PROCESS;
    if(!strcmp(name,"network"))return GP_CAP_NETWORK;
    if(!strcmp(name,"stdin"))return GP_CAP_STDIN;
    if(!strcmp(name,"native"))return GP_CAP_NATIVE;
    if(!strcmp(name,"graphics"))return GP_CAP_GRAPHICS;
    if(!strcmp(name,"thread"))return GP_CAP_THREAD;
    return 0;
}
static const char* gp_cap_name(int bit){
    switch(bit){
    case GP_CAP_FILE_READ:return "file_read";
    case GP_CAP_FILE_WRITE:return "file_write";
    case GP_CAP_ENV:return "env";
    case GP_CAP_PROCESS:return "process";
    case GP_CAP_NETWORK:return "network";
    case GP_CAP_STDIN:return "stdin";
    case GP_CAP_NATIVE:return "native";
    case GP_CAP_GRAPHICS:return "graphics";
    case GP_CAP_THREAD:return "thread";
    default:return "?";
    }
}
/* Category a builtin needs, or 0. try_cwd is file_read (it reveals the
 * working directory); getpid/try_run are process. */
static int gp_cap_required(const char* name){
    static const char* read_names[]={"read_text","try_read_text",
        "try_read_bytes","file_exists","try_list_dir","try_stat","try_cwd",NULL};
    static const char* write_names[]={"write_text","append_text",
        "try_write_text","try_write_text_atomic","try_claim_file_lock",
        "try_write_bytes","try_mkdir","try_remove_dir","try_remove_file","try_rename",NULL};
    for(int i=0;read_names[i];++i)if(!strcmp(name,read_names[i]))
        return GP_CAP_FILE_READ;
    for(int i=0;write_names[i];++i)if(!strcmp(name,write_names[i]))
        return GP_CAP_FILE_WRITE;
    if(!strcmp(name,"env")||!strcmp(name,"try_set_env"))return GP_CAP_ENV;
    if(!strcmp(name,"try_run")||!strcmp(name,"getpid"))return GP_CAP_PROCESS;
    if(!strcmp(name,"read_stdin"))return GP_CAP_STDIN;
    if(!strcmp(name,"try_tcp_connect")||!strcmp(name,"try_tcp_send")||
       !strcmp(name,"try_tcp_recv")||!strcmp(name,"try_tcp_close")||
       !strcmp(name,"try_tcp_listen")||!strcmp(name,"try_tcp_accept")||
       !strcmp(name,"try_tcp_send_bytes")||
       !strcmp(name,"try_tcp_recv_bytes")||
       !strcmp(name,"try_poll")||!strcmp(name,"try_https_request"))
        return GP_CAP_NETWORK;
    /* M14 SQLite: a database file is read and written, so opening one
     * needs both categories (mask, not a single bit). The other
     * try_sqlite_* builtins act on an already-open handle. */
    if(!strcmp(name,"try_sqlite_open"))
        return GP_CAP_FILE_READ|GP_CAP_FILE_WRITE;
    /* M14 Blocco B graphics: window/framebuffer needs `graphics`;
     * saving a frame is also a file write (roots apply). */
    if(!strncmp(name,"try_gfx_",8)){
        if(!strcmp(name,"try_gfx_save"))
            return GP_CAP_GRAPHICS|GP_CAP_FILE_WRITE;
        return GP_CAP_GRAPHICS;
    }
    /* Thread pack: spawning OS threads needs `thread`. */
    if(!strncmp(name,"try_thread_",11))return GP_CAP_THREAD;
    return 0;
}
/* Root kind for path-argument wrapping: 0 read, 1 write, -1 none.
 * try_cwd has no path argument and is never wrapped. */
static int gp_cap_path_kind(const char* name){
    if(!strcmp(name,"try_cwd"))return -1;
    if(!strcmp(name,"try_sqlite_open"))return 1; /* write roots */
    if(!strcmp(name,"try_gfx_save"))return 1; /* write roots, 2nd arg */
    int req=gp_cap_required(name);
    if(req==GP_CAP_FILE_READ)return 0;
    if(req==GP_CAP_FILE_WRITE)return 1;
    return -1;
}
static void gp_cap_validate_root(GPParser* p,const char* lit,char* out){
    size_t n=strlen(lit);
    if(n<3||n>202||lit[0]!='"'||lit[n-1]!='"')
        gp_fail(p,"capability root must be a string literal of 1..200 bytes");
    memcpy(out,lit+1,n-2);out[n-2]=0;
    size_t len=strlen(out);
    if(!len||out[0]=='/'||out[0]=='\\'||strchr(out,':')||
       strchr(out,'\\')||strstr(out,"//")||
       (len>1&&out[len-1]=='/'))
        gp_fail(p,"capability root must be a relative directory without trailing slash");
    for(size_t i=0;i<len;++i){
        unsigned char ch=(unsigned char)out[i];
        if(!gp_ident_continue(ch)&&ch!='/'&&ch!='.'&&ch!='-')
            gp_fail(p,"capability root has an unsupported character");
    }
    /* no "." or ".." components except the whole root "." */
    if(strcmp(out,".")){
        const char* s=out;
        for(;;){
            const char* slash=strchr(s,'/');
            size_t clen=slash?(size_t)(slash-s):strlen(s);
            if((clen==1&&s[0]=='.')||
               (clen==2&&s[0]=='.'&&s[1]=='.'))
                gp_fail(p,"capability root must not contain . or .. components");
            if(!slash)break;
            s=slash+1;
        }
    }
}


/* ---- local-call marking (builtin shadowing) -------------------------
 * Capability/agent enforcement below is name-based. A local variable
 * or parameter may shadow a builtin name; a call through that binding
 * is not the builtin and must not be denied, root-wrapped or
 * host/path-checked as if it were. One scope-aware token pass marks
 * such call-name tokens (local_call) before enforcement; every scan
 * skips marked tokens. The pass is deliberately conservative
 * (fail-closed: an unmarked shadowed call is still checked by name,
 * never the reverse):
 * - bindings: fn/lambda parameters and let/var declarations. A
 *   declaration binds after its initializer (`var read_text =
 *   read_text("x");` calls the builtin on the right), except inside
 *   a lambda in the initializer, which captures the declaration
 *   itself (self-recursion).
 * - for-loop variables are NOT marked: distinguishing the body brace
 *   from a map-literal iterable brace here could mark a builtin call
 *   in the iterable, so a shadowed effect builtin used as a for
 *   variable stays capability-checked by name.
 * - a top-level fn body does not inherit script-mode top-level
 *   bindings (they are main locals); a lambda inherits enclosing
 *   function/script bindings.
 * - on any capacity overflow marking simply stops (over-deny). */
typedef struct { char name[64]; int frame; } GPCapBind;
typedef struct { int kind; int bind_base; } GPCapFrame; /* 0 block 1 top fn 2 lambda */
typedef struct { char names[GP_MAXARGS][64]; int n, kind; } GPCapPending;
typedef struct { char name[64]; int depth; } GPCapDecl;
static void gp_mark_local_calls(GPParser* p){
    enum { MAXBIND=8192, MAXFRAME=512, MAXPEND=64, MAXDECL=512 };
    GPCapBind* binds=(GPCapBind*)gp_temp(p,(size_t)MAXBIND*sizeof(GPCapBind));
    GPCapFrame* frames=(GPCapFrame*)gp_temp(p,(size_t)MAXFRAME*sizeof(GPCapFrame));
    GPCapPending* pend=(GPCapPending*)gp_temp(p,(size_t)MAXPEND*sizeof(GPCapPending));
    GPCapDecl* decls=(GPCapDecl*)gp_temp(p,(size_t)MAXDECL*sizeof(GPCapDecl));
    int nb=0,nf=1,np=0,nd=0,depth=0,overflow=0;
    frames[0].kind=0;frames[0].bind_base=0;
    for(int i=0;i<p->size&&!overflow;++i){
        GPToken* t=&p->ts[i];
        const char* s=t->s;
        if(t->kind==GP_IDENT&&depth==0&&
           (!strcmp(s,"native")||!strcmp(s,"capabilities")||
            !strcmp(s,"intent"))){
            /* declarations, not code: no bindings, no calls; native
             * parameters in particular must not leak as bindings */
            while(i<p->size&&strcmp(p->ts[i].s,";"))i++;
            continue;
        }
        if(!strcmp(s,"{")){
            if(nf>=MAXFRAME){overflow=1;break;}
            frames[nf].kind=0;frames[nf].bind_base=nb;
            if(np>0){
                GPCapPending* q=&pend[--np];
                frames[nf].kind=q->kind;
                for(int k=0;k<q->n;++k){
                    if(nb>=MAXBIND){overflow=1;break;}
                    gp_copy_checked(p,binds[nb].name,64,q->names[k]);
                    binds[nb++].frame=nf;
                }
                if(frames[nf].kind==2)
                    for(int k=0;k<nd;++k){ /* self-capture */
                        if(nb>=MAXBIND){overflow=1;break;}
                        gp_copy_checked(p,binds[nb].name,64,decls[k].name);
                        binds[nb++].frame=nf;
                    }
            }
            nf++;depth++;continue;
        }
        if(!strcmp(s,"}")){
            if(nf>1){nf--;nb=frames[nf].bind_base;}
            if(depth>0)depth--;
            continue;
        }
        if(!strcmp(s,"(")||!strcmp(s,"[")){depth++;continue;}
        if(!strcmp(s,")")||!strcmp(s,"]")){if(depth>0)depth--;continue;}
        if(!strcmp(s,";")){
            for(int k=nd-1;k>=0;--k)if(decls[k].depth==depth){
                if(nb>=MAXBIND){overflow=1;break;}
                gp_copy_checked(p,binds[nb].name,64,decls[k].name);
                binds[nb++].frame=nf-1;
                decls[k]=decls[--nd];
            }
            continue;
        }
        if(t->kind!=GP_IDENT)continue;
        if(!strcmp(s,"fn")&&i+1<p->size){
            int lambda=!strcmp(p->ts[i+1].s,"(");
            int topfn=!lambda&&p->ts[i+1].kind==GP_IDENT&&
                      i+2<p->size&&!strcmp(p->ts[i+2].s,"(");
            if(lambda||topfn){
                if(np>=MAXPEND){overflow=1;break;}
                GPCapPending* q=&pend[np++];
                q->n=0;q->kind=lambda?2:1;
                int open=lambda?i+1:i+2,d=0,expect=1;
                for(int k=open;k<p->size;++k){
                    const char* u=p->ts[k].s;
                    if(!strcmp(u,"("))d++;
                    else if(!strcmp(u,")")){d--;if(!d)break;}
                    else if(d==1&&!strcmp(u,","))expect=1;
                    else if(d==1&&expect&&p->ts[k].kind==GP_IDENT){
                        if(q->n<GP_MAXARGS)
                            gp_copy_checked(p,q->names[q->n++],64,u);
                        expect=0;
                    }
                }
                continue;
            }
        }
        if((!strcmp(s,"let")||!strcmp(s,"var"))&&i+1<p->size&&
           p->ts[i+1].kind==GP_IDENT){
            if(nd>=MAXDECL){overflow=1;break;}
            gp_copy_checked(p,decls[nd].name,64,p->ts[i+1].s);
            decls[nd++].depth=depth;
            continue;
        }
        if(i+1<p->size&&!strcmp(p->ts[i+1].s,"(")&&
           !(i>0&&!strcmp(p->ts[i-1].s,"."))){
            for(int k=nb-1;k>=0;--k){
                if(strcmp(binds[k].name,s))continue;
                /* visible unless a top-fn frame sits between the
                 * binding frame and here (script locals are not
                 * captured by top-level functions) */
                int visible=1;
                for(int f=binds[k].frame+1;f<nf;++f)
                    if(frames[f].kind==1)visible=0;
                if(visible)t->local_call=1;
                break;
            }
        }
    }
    gp_release_if_tracked(p,binds);
    gp_release_if_tracked(p,frames);
    gp_release_if_tracked(p,pend);
    gp_release_if_tracked(p,decls);
}

/* ---- Agent intent: unsupervised LLM-generated programs --------------
 *   intent agent, time_ms 5000, ops 5000000, memory_kb 16384,
 *          output_bytes 65536, seed 42, host "127.0.0.1";
 * Declaring intent switches the program to default-deny: a
 * capabilities declaration is required (legacy full access does not
 * apply), native/graphics are refused, literal file paths and hosts
 * are checked against the declaration at compile time, and budgets
 * are enforced at runtime (General backend; PE64 divergence is
 * declared in docs/TARGETS.md). Every refusal carries a machine-readable
 * repair:{...} suffix an LLM can apply mechanically. */
static long long gp_intent_number(GPParser* p,int at,long long lo,long long hi,const char* what){
    p->pos=at;
    if(at>=p->size||p->ts[at].kind!=GP_NUMBER)gp_fail(p,what);
    char* end=NULL;double v=strtod(p->ts[at].s,&end);
    if(!end||*end||v!=(double)(long long)v||v<(double)lo||v>(double)hi)gp_fail(p,what);
    return (long long)v;
}
static void gp_intent_process(GPParser* p){
    int depth=0,begin=-1,end=-1;
    for(int i=0;i<p->size;++i){
        GPToken* t=&p->ts[i];
        if(!strcmp(t->s,"{"))depth++;
        else if(!strcmp(t->s,"}"))depth--;
        else if(t->kind==GP_IDENT&&!strcmp(t->s,"intent")){
            p->pos=i;
            if(depth!=0)gp_fail(p,"intent declaration must be top-level");
            if(t->file_id!=0)gp_fail(p,"intent may only be declared in the main source file");
            if(begin>=0)gp_fail(p,"duplicate intent declaration");
            begin=i;
            p->agent_declared=1;
            p->agent_time_ms=10000;p->agent_ops=10000000;
            p->agent_memory_kb=32768;p->agent_output_bytes=262144;
            p->agent_seed=0;p->agent_seed_set=0;p->agent_nhosts=0;
            int j=i+1;
            if(j>=p->size||strcmp(p->ts[j].s,"agent")){
                p->pos=j<p->size?j:i;
                gp_fail(p,"expected 'agent' after intent repair:{\"action\":\"write\",\"text\":\"intent agent;\"}");
            }
            j++;
            int seen_time=0,seen_ops=0,seen_mem=0,seen_out=0,seen_seed=0;
            while(j<p->size&&!strcmp(p->ts[j].s,",")){
                j++;
                if(j>=p->size||p->ts[j].kind!=GP_IDENT){
                    p->pos=j<p->size?j:i;gp_fail(p,"expected intent clause name");
                }
                const char* clause=p->ts[j].s;p->pos=j;j++;
                if(!strcmp(clause,"time_ms")&&!seen_time){seen_time=1;p->agent_time_ms=gp_intent_number(p,j,1,3600000,"intent time_ms must be an integer in 1..3600000");j++;}
                else if(!strcmp(clause,"ops")&&!seen_ops){seen_ops=1;p->agent_ops=gp_intent_number(p,j,1,2000000000LL,"intent ops must be an integer in 1..2000000000");j++;}
                else if(!strcmp(clause,"memory_kb")&&!seen_mem){seen_mem=1;p->agent_memory_kb=gp_intent_number(p,j,256,65536,"intent memory_kb must be an integer in 256..65536");j++;}
                else if(!strcmp(clause,"output_bytes")&&!seen_out){seen_out=1;p->agent_output_bytes=gp_intent_number(p,j,0,16777216,"intent output_bytes must be an integer in 0..16777216");j++;}
                else if(!strcmp(clause,"seed")&&!seen_seed){seen_seed=1;p->agent_seed_set=1;p->agent_seed=gp_intent_number(p,j,0,9007199254740991LL,"intent seed must be a non-negative integer");j++;}
                else if(!strcmp(clause,"host")){
                    if(p->agent_nhosts>=8)gp_fail(p,"too many intent hosts (max 8)");
                    p->pos=j;
                    if(j>=p->size||p->ts[j].kind!=GP_STRING)
                        gp_fail(p,"intent host must be a string literal");
                    size_t n=strlen(p->ts[j].s);
                    if(n<3||n>127)gp_fail(p,"intent host must be 1..125 bytes");
                    memcpy(p->agent_hosts[p->agent_nhosts],p->ts[j].s+1,n-2);
                    p->agent_hosts[p->agent_nhosts][n-2]=0;
                    for(int k=0;k<p->agent_nhosts;++k)
                        if(!strcmp(p->agent_hosts[k],p->agent_hosts[p->agent_nhosts]))
                            gp_fail(p,"duplicate intent host");
                    p->agent_nhosts++;j++;
                }
                else gp_fail(p,"unknown or duplicate intent clause (time_ms, ops, memory_kb, output_bytes, seed, host)");
            }
            if(j>=p->size||strcmp(p->ts[j].s,";")){
                p->pos=j<p->size?j:i;gp_fail(p,"expected ';' after intent declaration");
            }
            end=j+1;i=end-1;
        }
    }
    if(begin>=0){
        int write=begin;
        for(int i=end;i<p->size;++i)p->ts[write++]=p->ts[i];
        p->size=write;
    }
}
static int gp_agent_path_ok(GPParser* p,int kind,const char* path){
    if(!p->cap_nroots[kind])return 1; /* rootless category: runtime lexical check only */
    if(!path[0]||path[0]=='/'||path[0]=='\\'||strchr(path,':')||strchr(path,'\\'))return 0;
    const char* s=path;
    for(;;){
        const char* slash=strchr(s,'/');
        size_t clen=slash?(size_t)(slash-s):strlen(s);
        if(clen==2&&s[0]=='.'&&s[1]=='.')return 0;
        if(!slash)break;
        s=slash+1;
    }
    for(int k=0;k<p->cap_nroots[kind];++k){
        const char* root=p->cap_roots[kind][k];
        if(!strcmp(root,"."))return 1;
        size_t rl=strlen(root);
        if(!strncmp(path,root,rl)&&(path[rl]=='/'||path[rl]==0))return 1;
    }
    return 0;
}
/* Static intent/code coherence, run after capability enforcement. */
static void gp_agent_validate(GPParser* p){
    if(!p->agent_declared)return;
    if(!p->cap_declared){
        p->pos=0;
        gp_fail(p,"intent agent requires a capabilities declaration (default deny) "
                  "repair:{\"action\":\"add_declaration\",\"text\":\"capabilities;\"}");
    }
    if(p->cap_mask&(GP_CAP_NATIVE|GP_CAP_GRAPHICS|GP_CAP_PROCESS|
                    GP_CAP_THREAD)){
        /* process (try_run) would escape every root, budget and the
         * audit surface through a child process: refused like native.
         * thread would escape the ops/time budgets the same way (a
         * worker does not tick the agent counters). */
        p->pos=0;
        gp_fail(p,"intent agent refuses native/graphics/process/thread capabilities "
                  "repair:{\"action\":\"remove_capability\",\"capability\":\"native|graphics|process|thread\"}");
    }
    if(p->cap_rootless_mask&(GP_CAP_FILE_READ|GP_CAP_FILE_WRITE)){
        /* Rootless file access in agent mode meant any path on the
         * machine. Agent file access must name its roots. */
        p->pos=0;
        gp_fail(p,"intent agent requires rooted file_read/file_write "
                  "(rootless file access is refused) "
                  "repair:{\"action\":\"add_capability_root\"}");
    }
    if((p->cap_mask&GP_CAP_NETWORK)&&!p->agent_nhosts){
        p->pos=0;
        gp_fail(p,"intent agent with network capability requires at "
                  "least one host clause (host allowlist) "
                  "repair:{\"action\":\"add_intent_host\"}");
    }
    for(int i=0;i+2<p->size;++i){
        GPToken* t=&p->ts[i];
        if(t->kind!=GP_IDENT||t->local_call||
           strcmp(p->ts[i+1].s,"("))continue;
        if(i>0&&!strcmp(p->ts[i-1].s,"."))continue;
        int kind=gp_cap_path_kind(t->s);
        int path_arg=!strcmp(t->s,"try_gfx_save")?1:0;
        /* path arg may already be wrapped: __cap_check("path",kind) */
        int path_at=i+2;
        if(path_at+2<p->size&&!strcmp(p->ts[path_at].s,"__cap_check")&&
           !strcmp(p->ts[path_at+1].s,"("))path_at+=2;
        if(kind>=0&&path_arg==0&&path_at<p->size&&p->ts[path_at].kind==GP_STRING){
            char path[512];size_t n=strlen(p->ts[path_at].s);
            if(n>=2&&n-2<sizeof(path)){
                memcpy(path,p->ts[path_at].s+1,n-2);path[n-2]=0;
                if(!gp_agent_path_ok(p,kind,path)){
                    char msg[640];p->pos=path_at;
                    snprintf(msg,sizeof(msg),
                        "intent violation: literal path %.120s is outside declared %s roots "
                        "repair:{\"action\":\"move_path_under_root\",\"kind\":\"%s\"}",
                        path,kind?"file_write":"file_read",kind?"file_write":"file_read");
                    gp_fail(p,msg);
                }
            }
        }
        if((!strcmp(t->s,"try_tcp_connect")||!strcmp(t->s,"try_tcp_listen"))&&
           p->agent_nhosts&&p->ts[i+2].kind==GP_STRING){
            char host[160];size_t n=strlen(p->ts[i+2].s);int ok=0;
            if(n>=2&&n-2<sizeof(host)){
                memcpy(host,p->ts[i+2].s+1,n-2);host[n-2]=0;
                for(int k=0;k<p->agent_nhosts;++k)
                    if(!strcmp(host,p->agent_hosts[k]))ok=1;
                if(!ok){
                    char msg[420];p->pos=i+2;
                    snprintf(msg,sizeof(msg),
                        "intent violation: literal host %.100s is not declared "
                        "repair:{\"action\":\"add_intent_host\",\"host\":\"%.100s\"}",host,host);
                    gp_fail(p,msg);
                }
            }
        }
        if(!strcmp(t->s,"try_https_request")&&p->agent_nhosts){
            /* host is the 2nd argument; find first top-level comma */
            int d=0;
            for(int j=i+1;j<p->size;++j){
                if(!strcmp(p->ts[j].s,"("))d++;
                else if(!strcmp(p->ts[j].s,")")){d--;if(!d)break;}
                else if(d==1&&!strcmp(p->ts[j].s,",")){
                    if(j+1<p->size&&p->ts[j+1].kind==GP_STRING){
                        char host[160];size_t n=strlen(p->ts[j+1].s);int ok=0;
                        if(n>=2&&n-2<sizeof(host)){
                            memcpy(host,p->ts[j+1].s+1,n-2);host[n-2]=0;
                            for(int k=0;k<p->agent_nhosts;++k)
                                if(!strcmp(host,p->agent_hosts[k]))ok=1;
                            if(!ok){char msg[420];p->pos=j+1;
                                snprintf(msg,sizeof(msg),
                                  "intent violation: literal host %.100s is not declared "
                                  "repair:{\"action\":\"add_intent_host\",\"host\":\"%.100s\"}",host,host);
                                gp_fail(p,msg);}
                        }
                    }
                    break;
                }
            }
        }
    }
}

typedef struct {int at;int kind;int open;GPToken tmpl;} GPCapInsert;
static void gp_capabilities_process_inner(GPParser* p){
    /* ---- find and parse the declaration, remove its tokens ---- */
    int depth=0,decl_begin=-1,decl_end=-1;
    for(int i=0;i<p->size;++i){
        GPToken* t=&p->ts[i];
        if(!strcmp(t->s,"{"))depth++;
        else if(!strcmp(t->s,"}"))depth--;
        else if(t->kind==GP_IDENT&&!strcmp(t->s,"capabilities")){
            p->pos=i;
            if(depth!=0)gp_fail(p,"capabilities declaration must be top-level");
            if(t->file_id!=0)
                gp_fail(p,"capabilities may only be declared in the main source file");
            if(decl_begin>=0)gp_fail(p,"duplicate capabilities declaration");
            decl_begin=i;
            int j=i+1;
            if(j<p->size&&!strcmp(p->ts[j].s,";")){decl_end=j+1;}
            else{
                for(;;){
                    if(j>=p->size||p->ts[j].kind!=GP_IDENT){
                        p->pos=j<p->size?j:i;
                        gp_fail(p,"expected capability name");
                    }
                    p->pos=j;
                    int bit=gp_cap_bit(p->ts[j].s);
                    if(!bit)gp_fail(p,"unknown capability (file_read, file_write, env, process, network, stdin, native, graphics, thread)");
                    j++;
                    if(j<p->size&&p->ts[j].kind==GP_STRING){
                        if(bit!=GP_CAP_FILE_READ&&bit!=GP_CAP_FILE_WRITE){
                            p->pos=j;
                            gp_fail(p,"only file_read/file_write take a root directory");
                        }
                        int kind=bit==GP_CAP_FILE_READ?0:1;
                        if(p->cap_rootless_mask&bit){
                            p->pos=j;
                            gp_fail(p,"capability declared both with and without roots");
                        }
                        if(p->cap_nroots[kind]>=GP_CAP_MAXROOTS){
                            p->pos=j;
                            gp_fail(p,"too many capability roots (max 8 per category)");
                        }
                        p->pos=j;
                        gp_cap_validate_root(p,p->ts[j].s,
                            p->cap_roots[kind][p->cap_nroots[kind]]);
                        for(int k=0;k<p->cap_nroots[kind];++k)
                            if(!strcmp(p->cap_roots[kind][k],
                                       p->cap_roots[kind][p->cap_nroots[kind]]))
                                gp_fail(p,"duplicate capability root");
                        p->cap_nroots[kind]++;
                        p->cap_mask|=bit;
                        j++;
                    }else{
                        int kind=bit==GP_CAP_FILE_READ?0:
                                 bit==GP_CAP_FILE_WRITE?1:-1;
                        if(kind>=0&&p->cap_nroots[kind]){
                            p->pos=j-1;
                            gp_fail(p,"capability declared both with and without roots");
                        }
                        if(p->cap_rootless_mask&bit){
                            p->pos=j-1;
                            gp_fail(p,"duplicate capability");
                        }
                        p->cap_rootless_mask|=bit;
                        p->cap_mask|=bit;
                    }
                    if(j<p->size&&!strcmp(p->ts[j].s,",")){j++;continue;}
                    if(j<p->size&&!strcmp(p->ts[j].s,";")){decl_end=j+1;break;}
                    p->pos=j<p->size?j:i;
                    gp_fail(p,"expected ',' or ';' in capabilities declaration");
                }
            }
            p->cap_declared=1;
            i=decl_end-1;
        }
    }
    if(decl_begin>=0){
        int write=decl_begin;
        for(int i=decl_end;i<p->size;++i)p->ts[write++]=p->ts[i];
        p->size=write;
    }
    /* Graphics is like native: legacy full access does NOT cover it.
     * Opening a window is an outward act and must be declared. */
    if(!p->cap_declared&&!(p->cap_mask&GP_CAP_GRAPHICS)){
        for(int i=0;i+1<p->size;++i){
            GPToken* t=&p->ts[i];
            if(t->kind==GP_IDENT&&!t->local_call&&
               !strncmp(t->s,"try_gfx_",8)&&
               !strcmp(p->ts[i+1].s,"(")&&
               !(i>0&&!strcmp(p->ts[i-1].s,"."))){
                p->pos=i;
                gp_fail(p,"capability not declared: graphics required by try_gfx_* (legacy full access does not cover graphics) repair:{\"action\":\"add_capability\",\"capability\":\"graphics\"}");
            }
        }
    }
    /* Thread is like graphics/native: legacy full access does NOT
     * cover spawning OS threads; it must be declared. */
    if(!p->cap_declared&&!(p->cap_mask&GP_CAP_THREAD)){
        for(int i=0;i+1<p->size;++i){
            GPToken* t=&p->ts[i];
            if(t->kind==GP_IDENT&&!t->local_call&&
               !strncmp(t->s,"try_thread_",11)&&
               !strcmp(p->ts[i+1].s,"(")&&
               !(i>0&&!strcmp(p->ts[i-1].s,"."))){
                p->pos=i;
                gp_fail(p,"capability not declared: thread required by try_thread_* (legacy full access does not cover thread) repair:{\"action\":\"add_capability\",\"capability\":\"thread\"}");
            }
        }
    }
    if(!p->cap_declared)return; /* legacy full access */
    /* ---- compile-time category enforcement over the whole program ---- */
    for(int i=0;i+1<p->size;++i){
        GPToken* t=&p->ts[i];
        if(t->kind!=GP_IDENT||t->local_call||
           strcmp(p->ts[i+1].s,"("))continue;
        if(i>0&&!strcmp(p->ts[i-1].s,"."))continue; /* field/qualified */
        int req=gp_cap_required(t->s);
        if(req&&(p->cap_mask&req)!=req){
            char msg[220];
            int missing=req&~p->cap_mask;
            int first=missing&-missing;
            snprintf(msg,sizeof(msg),
                "capability not declared: %.40s required by %.60s "
                "repair:{\"action\":\"add_capability\",\"capability\":\"%.40s\"}",
                gp_cap_name(first),t->s,gp_cap_name(first));
            p->pos=i;
            gp_fail(p,msg);
        }
    }
    /* ---- root wrapping of path arguments ---- */
    /* No early return when there are no roots: try_https_request's
     * ca_file argument (kind 2, below) must still be wrapped so a
     * network-only declaration cannot read an arbitrary CA file. */
    GPCapInsert* ins=NULL;int nins=0,capins=0;
    for(int i=0;i+1<p->size;++i){
        GPToken* t=&p->ts[i];
        if(t->kind!=GP_IDENT||t->local_call||
           strcmp(p->ts[i+1].s,"("))continue;
        if(i>0&&!strcmp(p->ts[i-1].s,"."))continue;
        int kind=gp_cap_path_kind(t->s);
        int path_first=!strcmp(t->s,"try_gfx_save")?1:0;
        int want_args=!strcmp(t->s,"try_rename")?2:1;
        if(!strcmp(t->s,"try_https_request")&&
           !(p->cap_rootless_mask&GP_CAP_FILE_READ)){
            /* Blocco C hostile audit: ca_file (arg 6) is a file
             * read the network category alone used to grant:
             * capabilities network; could load any PEM on disk
             * (error oracle included). Kind 2 = file_read roots,
             * empty string allowed ("" = system trust store).
             * Rootless file_read keeps its any-path meaning and
             * legacy (no declaration) never reaches this pass. */
            kind=2;path_first=6;want_args=1;
        }else if(kind<0||!p->cap_nroots[kind])continue;
        /* locate argument ranges of this call */
        int arg_begin[2]={-1,-1},arg_end[2]={-1,-1};
        int d=0,arg=0,start=i+2;
        for(int j=i+1;j<p->size;++j){
            const char* s=p->ts[j].s;
            /* Braces count too: a map literal / lambda body in an
             * earlier argument contains commas that are not
             * argument separators (path_first>0 builtins). */
            if(!strcmp(s,"(")||!strcmp(s,"[")||!strcmp(s,"{")){d++;continue;}
            if(!strcmp(s,")")||!strcmp(s,"]")||!strcmp(s,"}")){
                d--;
                if(d==0){
                    if(arg>=path_first&&arg<path_first+want_args&&start<j){
                        arg_begin[arg-path_first]=start;
                        arg_end[arg-path_first]=j;
                    }
                    break;
                }
                continue;
            }
            if(d==1&&!strcmp(s,",")){
                if(arg>=path_first&&arg<path_first+want_args){
                    arg_begin[arg-path_first]=start;
                    arg_end[arg-path_first]=j;
                }
                arg++;start=j+1;
            }
        }
        for(int a=0;a<want_args;++a){
            if(arg_begin[a]<0)continue; /* arity error reported later */
            if(nins+2>capins){
                int next=capins?capins*2:64;
                GPCapInsert* grown=(GPCapInsert*)(ins?
                    gp_tracked_realloc(p,ins,(size_t)next*sizeof(GPCapInsert)):
                    gp_temp(p,(size_t)next*sizeof(GPCapInsert)));
                if(!grown)gp_fail(p,"out of memory in capability pass");
                ins=grown;capins=next;
            }
            ins[nins++]=(GPCapInsert){arg_begin[a],kind,1,*t};
            ins[nins++]=(GPCapInsert){arg_end[a],kind,0,*t};
        }
    }
    if(!nins){gp_release_if_tracked(p,ins);return;}
    /* insertions are generated in scan order; nested calls can produce
     * an inner insertion after an outer one with a larger position, so
     * sort by position (close before open at the same position cannot
     * happen: a close sits at a ',' or ')' token, an open at an
     * argument's first token). Simple insertion sort: counts are small. */
    for(int i=1;i<nins;++i){
        GPCapInsert v=ins[i];int j=i-1;
        while(j>=0&&ins[j].at>v.at){ins[j+1]=ins[j];j--;}
        ins[j+1]=v;
    }
    int extra=0;
    for(int i=0;i<nins;++i)extra+=ins[i].open?2:3;
    if(p->size+extra>GP_MAXTOK)gp_fail(p,"too many tokens after capability pass");
    GPToken* out=(GPToken*)gp_temp(p,(size_t)(p->size+extra+1)*sizeof(GPToken));
    int w=0,k=0;
    for(int i=0;i<=p->size;++i){
        while(k<nins&&ins[k].at==i){
            GPToken tok=ins[k].tmpl;tok.synthetic=1;tok.local_call=0;
            if(ins[k].open){
                tok.kind=GP_IDENT;
                gp_token_set(p,&tok,"__cap_check");
                out[w++]=tok;
                tok.kind=GP_PUNCT;
                gp_token_set(p,&tok,"(");
                out[w++]=tok;
            }else{
                tok.kind=GP_PUNCT;
                gp_token_set(p,&tok,",");
                out[w++]=tok;
                tok.kind=GP_NUMBER;
                gp_token_set(p,&tok,
                                ins[k].kind==2?"2":
                                ins[k].kind?"1":"0");
                out[w++]=tok;
                tok.kind=GP_PUNCT;
                gp_token_set(p,&tok,")");
                out[w++]=tok;
            }
            k++;
        }
        if(i<p->size)out[w++]=p->ts[i];
    }
    GPToken* superseded=p->ts;
    p->ts=out;p->size=w;p->tok_cap=w+1;
    gp_release_if_tracked(p,superseded);
    gp_release_if_tracked(p,ins);
}

/* ---- M14 typed native declarations ----------------------------------
 *   capabilities native;
 *   native fn c_hypot(x: num, y: num) -> num from "m" symbol "hypot";
 *
 * Rules (docs/native.md): root file only, top level, at most 64.
 * The `native` capability must be declared explicitly -- legacy
 * full access does NOT cover native declarations, so no program can
 * load a library it did not declare in two places. Library is a base
 * name only ([A-Za-z0-9_.-], no path, no slash): the runtime derives
 * the platform file name. Symbol is a C identifier. Parameter types
 * are required and limited to num/int/bool/str; return adds nil
 * (C void). At most 8 parameters. The declaration becomes a normal
 * typed NOD3 function: arity and known argument types are checked
 * at compile time like any fn, values are checked again at the
 * boundary, and a missing library/symbol is the defined runtime
 * error native_library_unavailable / native_symbol_unavailable.
 * General C11 only: PE64 IR79 rejects native declarations at
 * compile time (declared divergence, docs/TARGETS.md). */
static void gp_native_string(GPParser* p,int at,char* out,const char* what){
    GPToken* t=&p->ts[at];
    p->pos=at;
    if(t->kind!=GP_STRING)gp_fail(p,what);
    size_t n=strlen(t->s);
    if(n<3||n>65||t->s[0]!='"'||t->s[n-1]!='"')gp_fail(p,what);
    memcpy(out,t->s+1,n-2);out[n-2]=0;
}
static int gp_native_type_ok(const char* type,int allow_nil){
    return !strcmp(type,"num")||!strcmp(type,"int")||
           !strcmp(type,"bool")||!strcmp(type,"str")||
           (allow_nil&&!strcmp(type,"nil"));
}

/* ---- Leva5: known libc/libm signatures --------------------------------
 * A declared signature is a promise the compiler cannot verify
 * against an arbitrary library (docs/native.md, trusted FFI). For
 * the C library and libm it can: the signatures below are the ISO C
 * / POSIX prototypes, encoded ret ':' params ['.' = variadic] with
 * classes d=double f=float i=int32 u=uint32 l=int64 (long long,
 * size_t, long, time_t) p=pointer v=void e=long double (not
 * declarable). Applied only when the declared library is "c", "m",
 * "msvcrt" or "ucrtbase": the same symbol name in another library
 * may be a different function and stays trusted as declared.
 *
 * Category mismatches are compile errors (strlen -> str used to
 * segfault dereferencing the returned integer; hypot with one
 * declared parameter read a garbage second argument). Width
 * differences inside a category are adapted by the wrapper, which
 * calls through the true signature: int32 returns sign-extend
 * (strcmp -1, not 4294967295), float converts to/from num, pointer
 * returns may be declared int (opaque handle) or bool (non-null),
 * int parameters may pass a handle where a pointer is expected.
 * Variadic functions may declare only their fixed parameters:
 * NOD3 has no variadic declaration, and a non-variadic call
 * prototype would not set up the variadic ABI (printf %f).
 * Dangerous-but-correct declarations (system) stay allowed: this
 * table checks signature truth, it is not a permission list, and a
 * denylist would be bypassable through any other library anyway. */
static const char* gp_native_known_table[]={
    /* libm: double */
    "sin d:d","cos d:d","tan d:d","asin d:d","acos d:d","atan d:d",
    "sinh d:d","cosh d:d","tanh d:d","asinh d:d","acosh d:d","atanh d:d",
    "exp d:d","exp2 d:d","expm1 d:d","log d:d","log2 d:d","log10 d:d",
    "log1p d:d","sqrt d:d","cbrt d:d","fabs d:d","floor d:d","ceil d:d",
    "round d:d","trunc d:d","rint d:d","nearbyint d:d","erf d:d",
    "erfc d:d","tgamma d:d","lgamma d:d","j0 d:d","j1 d:d","y0 d:d",
    "y1 d:d","atan2 d:dd","hypot d:dd","pow d:dd","fmod d:dd",
    "remainder d:dd","fmin d:dd","fmax d:dd","fdim d:dd",
    "nextafter d:dd","copysign d:dd","fma d:ddd","scalbn d:di",
    "ldexp d:di","frexp d:dp","modf d:dp","remquo d:ddp","nan d:p",
    "lrint l:d","llrint l:d","lround l:d","llround l:d",
    /* libm: float (adapted to/from num) */
    "sinf f:f","cosf f:f","tanf f:f","asinf f:f","acosf f:f",
    "atanf f:f","sinhf f:f","coshf f:f","tanhf f:f","asinhf f:f",
    "acoshf f:f","atanhf f:f","expf f:f","exp2f f:f","expm1f f:f",
    "logf f:f","log2f f:f","log10f f:f","log1pf f:f","sqrtf f:f",
    "cbrtf f:f","fabsf f:f","floorf f:f","ceilf f:f","roundf f:f",
    "truncf f:f","rintf f:f","nearbyintf f:f","erff f:f","erfcf f:f",
    "tgammaf f:f","lgammaf f:f","atan2f f:ff","hypotf f:ff",
    "powf f:ff","fmodf f:ff","remainderf f:ff","fminf f:ff",
    "fmaxf f:ff","fdimf f:ff","nextafterf f:ff","copysignf f:ff",
    "fmaf f:fff","scalbnf f:fi","ldexpf f:fi",
    /* libm: long double is not declarable in NOD3 types */
    "sinl e:e","cosl e:e","tanl e:e","expl e:e","logl e:e",
    "sqrtl e:e","fabsl e:e","floorl e:e","ceill e:e","powl e:ee",
    "hypotl e:ee","strtold e:pp",
    /* integer math / conversion */
    "abs i:i","labs l:l","llabs l:l","imaxabs l:l",
    "atoi i:p","atol l:p","atoll l:p","atof d:p",
    "strtol l:ppi","strtoll l:ppi","strtoul l:ppi","strtoull l:ppi",
    "strtod d:pp","strtof f:pp",
    /* strings / memory */
    "strlen l:p","strcmp i:pp","strncmp i:ppl","strcpy p:pp",
    "strncpy p:ppl","strcat p:pp","strncat p:ppl","strchr p:pi",
    "strrchr p:pi","strstr p:pp","strdup p:p","strndup p:pl",
    "strtok p:pp","strerror p:i","strspn l:pp","strcspn l:pp",
    "strpbrk p:pp","strcoll i:pp","strxfrm l:ppl",
    "memcpy p:ppl","memmove p:ppl","memset p:pil","memcmp i:ppl",
    "memchr p:pil","memmem p:plpl",
    /* character classes */
    "isalpha i:i","isdigit i:i","isalnum i:i","isspace i:i",
    "isupper i:i","islower i:i","ispunct i:i","iscntrl i:i",
    "isprint i:i","isgraph i:i","isxdigit i:i","isblank i:i",
    "toupper i:i","tolower i:i",
    /* stdio */
    "puts i:p","putchar i:i","getchar i:","fputs i:pp","fputc i:ip",
    "fgetc i:p","ungetc i:ip","fopen p:pp","freopen p:ppp",
    "fclose i:p","fflush i:p","fread l:pllp","fwrite l:pllp",
    "fgets p:pip","fseek i:pli","ftell l:p","rewind v:p","feof i:p",
    "ferror i:p","clearerr v:p","remove i:p","rename i:pp",
    "tmpfile p:","perror v:p","printf i:p.","fprintf i:pp.",
    "sprintf i:pp.","snprintf i:plp.","scanf i:p.","fscanf i:pp.",
    "sscanf i:pp.","setvbuf i:ppil","setbuf v:pp","fileno i:p",
    "fdopen p:ip","popen p:pp","pclose i:p",
    /* process / environment / memory / misc ISO C */
    "system i:p","getenv p:p","setenv i:ppi","unsetenv i:p",
    "putenv i:p","exit v:i","_exit v:i","abort v:","atexit i:p",
    "malloc p:l","calloc p:ll","realloc p:pl","free v:p",
    "rand i:","srand v:u","random l:","srandom v:u",
    "qsort v:pllp","bsearch p:ppllp","raise i:i","signal p:ip",
    "setjmp i:p","longjmp v:pi","setlocale p:ip","localeconv p:",
    /* time */
    "time l:p","clock l:","difftime d:ll","mktime l:p",
    "localtime p:p","gmtime p:p","ctime p:p","asctime p:p",
    "strftime l:plpp","clock_gettime i:ip","timespec_get i:pi",
    /* POSIX basics */
    "getpid i:","getppid i:","sleep u:u","usleep i:u",
    "access i:pi","unlink i:p","rmdir i:p","chmod i:pu","chdir i:p",
    "getcwd p:pl","isatty i:i","close i:i","read l:ipl","write l:ipl",
    "open i:pi.","creat i:pu","lseek l:ili","dup i:i","dup2 i:ii",
    "pipe i:p","fork i:","execve i:ppp","execl i:pp.","execv i:pp",
    "wait i:p","waitpid i:ipi","kill i:ii","alarm u:u","pause i:",
    "dlopen p:pi","dlsym p:pp","dlclose i:p","dlerror p:",
    "realpath p:pp","basename p:p","dirname p:p","mkstemp i:p",
    "getuid u:","geteuid u:","getgid u:","setuid i:u","umask u:u",
    "symlink i:pp","link i:pp","readlink l:ppl","truncate i:pl",
    "fsync i:i","ftruncate i:il","socket i:iii","bind i:ipu",
    "listen i:ii","accept i:ipp","connect i:ipu","send l:ipli",
    "recv l:ipli","setsockopt i:iiipu","getsockopt i:iiipp",
    "shutdown i:ii","getaddrinfo i:pppp","freeaddrinfo v:p",
    "gai_strerror p:i","inet_addr u:p",
    NULL};
/* Data objects / macros: declaring one as a function calls through
 * the address of a variable (stdin segfaulted). Reject by name. */
static const char* gp_native_data_table[]={
    "stdin","stdout","stderr","environ","optarg","optind","opterr",
    "optopt","tzname","daylight","timezone","errno",NULL};
static const char* gp_native_class_name(char cls){
    switch(cls){
    case 'd':case 'f':return "num";
    case 'i':case 'u':case 'l':return "int";
    case 'p':return "str";
    case 'e':return "long double (not declarable)";
    default:return "nil";
    }
}
static int gp_native_param_ok(const char* declared,char cls){
    if(!strcmp(declared,"num"))return cls=='d'||cls=='f';
    if(!strcmp(declared,"int"))
        return cls=='i'||cls=='u'||cls=='l'||cls=='p';
    if(!strcmp(declared,"bool"))
        return cls=='i'||cls=='u'||cls=='l';
    /* str */ return cls=='p';
}
static int gp_native_return_ok(const char* declared,char cls){
    if(!strcmp(declared,"nil"))return 1; /* discard any result */
    if(cls=='v'||cls=='e')return 0;
    if(!strcmp(declared,"num"))return cls=='d'||cls=='f';
    if(!strcmp(declared,"int")||!strcmp(declared,"bool"))
        return cls=='i'||cls=='u'||cls=='l'||cls=='p';
    /* str: the runtime dereferences the result, so it must really
     * be a pointer (strlen -> str is the segfault this rejects). */
    return cls=='p';
}
static void gp_native_validate_known(GPParser* p,GPNativeDecl* d,
                                     int decl_pos){
    if(strcmp(d->lib,"c")&&strcmp(d->lib,"m")&&
       strcmp(d->lib,"msvcrt")&&strcmp(d->lib,"ucrtbase"))return;
    for(int i=0;gp_native_data_table[i];++i)
        if(!strcmp(d->symbol,gp_native_data_table[i])){
            char msg[320];p->pos=decl_pos;
            snprintf(msg,sizeof(msg),
                "native symbol \"%.63s\" from \"%.63s\" is a data object, "
                "not a function",d->symbol,d->lib);
            gp_fail(p,msg);
        }
    const char* sig=NULL;
    for(int i=0;gp_native_known_table[i];++i){
        const char* entry=gp_native_known_table[i];
        size_t n=strlen(d->symbol);
        if(!strncmp(entry,d->symbol,n)&&entry[n]==' '){
            sig=entry+n+1;break;
        }
    }
    if(!sig)return;
    int variadic=sig[strlen(sig)-1]=='.';
    int want=(int)strlen(sig)-2-(variadic?1:0);
    int ok=d->nargs==want&&gp_native_return_ok(d->ret,sig[0]);
    for(int j=0;ok&&j<want;++j)
        ok=gp_native_param_ok(d->types[j],sig[2+j]);
    if(!ok){
        char want_sig[160],got_sig[160];int w=0,g=0;
        w+=snprintf(want_sig+w,sizeof(want_sig)-(size_t)w,"(");
        for(int j=0;j<want;++j)
            w+=snprintf(want_sig+w,sizeof(want_sig)-(size_t)w,"%s%s",
                        j?", ":"",gp_native_class_name(sig[2+j]));
        w+=snprintf(want_sig+w,sizeof(want_sig)-(size_t)w,
                    ") -> %s",gp_native_class_name(sig[0]));
        g+=snprintf(got_sig+g,sizeof(got_sig)-(size_t)g,"(");
        for(int j=0;j<d->nargs;++j)
            g+=snprintf(got_sig+g,sizeof(got_sig)-(size_t)g,"%s%s",
                        j?", ":"",d->types[j]);
        g+=snprintf(got_sig+g,sizeof(got_sig)-(size_t)g,
                    ") -> %s",d->ret);
        char msg[640];p->pos=decl_pos;
        snprintf(msg,sizeof(msg),
            "native signature mismatch: \"%.63s\" from \"%.63s\" is "
            "%s%s; declared %s (known libc/libm signature: fix the "
            "declaration)",d->symbol,d->lib,want_sig,
            variadic?" (variadic: declare only the fixed parameters)":"",
            got_sig);
        gp_fail(p,msg);
    }
    gp_copy_checked(p,d->known,sizeof(d->known),sig);
}
static void gp_native_process(GPParser* p){
    int depth=0;
    /* Collect declaration ranges first; compact afterwards so token
     * indices stay valid while parsing. */
    int ranges[GP_MAXNATIVE][2];int nranges=0;
    for(int i=0;i<p->size;++i){
        GPToken* t=&p->ts[i];
        if(!strcmp(t->s,"{")){depth++;continue;}
        if(!strcmp(t->s,"}")){depth--;continue;}
        if(t->kind!=GP_IDENT||strcmp(t->s,"native"))continue;
        p->pos=i;
        if(depth!=0)gp_fail(p,"native declaration must be top-level");
        if(t->file_id!=0)
            gp_fail(p,"native declarations may only appear in the main source file");
        if(!p->cap_declared||!(p->cap_mask&GP_CAP_NATIVE))
            gp_fail(p,"native declaration requires capabilities native repair:{\"action\":\"add_capability\",\"capability\":\"native\"}");
        if(p->n_native_decls>=GP_MAXNATIVE)
            gp_fail(p,"too many native declarations (max 64)");
        GPNativeDecl* d=&p->native_decls[p->n_native_decls];
        memset(d,0,sizeof(*d));
        d->line=t->line;d->file_id=t->file_id;
        int j=i+1;
        if(j>=p->size||strcmp(p->ts[j].s,"fn")){
            p->pos=j<p->size?j:i;
            gp_fail(p,"expected 'fn' after 'native'");
        }
        j++;
        if(j>=p->size||p->ts[j].kind!=GP_IDENT){
            p->pos=j<p->size?j:i;
            gp_fail(p,"expected native function name");
        }
        p->pos=j;
        if(gp_reserved(p->ts[j].s)||gp_builtin(p->ts[j].s))
            gp_fail(p,"reserved identifier");
        gp_copy_checked(p,d->name,sizeof(d->name),p->ts[j].s);
        for(int k=0;k<p->n_native_decls;++k)
            if(!strcmp(p->native_decls[k].name,d->name))
                gp_fail(p,"duplicate native declaration");
        j++;
        if(j>=p->size||strcmp(p->ts[j].s,"(")){
            p->pos=j<p->size?j:i;gp_fail(p,"expected '(' in native declaration");
        }
        j++;
        if(j<p->size&&!strcmp(p->ts[j].s,")")){j++;}
        else{
            for(;;){
                if(d->nargs>=8){p->pos=j;gp_fail(p,"native declaration: at most 8 parameters");}
                if(j>=p->size||p->ts[j].kind!=GP_IDENT){
                    p->pos=j<p->size?j:i;gp_fail(p,"expected native parameter name");
                }
                p->pos=j;
                if(gp_reserved(p->ts[j].s)||gp_builtin(p->ts[j].s))
                    gp_fail(p,"reserved identifier");
                gp_copy_checked(p,d->params[d->nargs],
                                sizeof(d->params[0]),p->ts[j].s);
                for(int k=0;k<d->nargs;++k)
                    if(!strcmp(d->params[k],d->params[d->nargs]))
                        gp_fail(p,"duplicate native parameter");
                j++;
                if(j>=p->size||strcmp(p->ts[j].s,":")){
                    p->pos=j<p->size?j:i;
                    gp_fail(p,"native parameters require a declared type");
                }
                j++;
                if(j>=p->size||p->ts[j].kind!=GP_IDENT||
                   !gp_native_type_ok(p->ts[j].s,0)){
                    p->pos=j<p->size?j:i;
                    gp_fail(p,"native parameter type must be num, int, bool or str");
                }
                gp_copy_checked(p,d->types[d->nargs],
                                sizeof(d->types[0]),p->ts[j].s);
                d->nargs++;j++;
                if(j<p->size&&!strcmp(p->ts[j].s,",")){j++;continue;}
                if(j<p->size&&!strcmp(p->ts[j].s,")")){j++;break;}
                p->pos=j<p->size?j:i;
                gp_fail(p,"expected ',' or ')' in native declaration");
            }
        }
        if(j>=p->size||strcmp(p->ts[j].s,"->")){
            p->pos=j<p->size?j:i;
            gp_fail(p,"native declaration requires a declared return type");
        }
        j++;
        if(j>=p->size||p->ts[j].kind!=GP_IDENT||
           !gp_native_type_ok(p->ts[j].s,1)){
            p->pos=j<p->size?j:i;
            gp_fail(p,"native return type must be num, int, bool, str or nil");
        }
        gp_copy_checked(p,d->ret,sizeof(d->ret),p->ts[j].s);j++;
        if(j>=p->size||strcmp(p->ts[j].s,"from")){
            p->pos=j<p->size?j:i;
            gp_fail(p,"expected 'from' in native declaration");
        }
        j++;
        if(j>=p->size){p->pos=i;gp_fail(p,"expected native library name");}
        gp_native_string(p,j,d->lib,
            "native library must be a string literal base name");
        {
            size_t n=strlen(d->lib);
            int ok=n>=1&&n<=63&&d->lib[0]!='.'&&d->lib[0]!='-';
            for(size_t k=0;k<n&&ok;++k){
                unsigned char ch=(unsigned char)d->lib[k];
                if(!gp_ident_continue(ch)&&ch!='.'&&ch!='-')ok=0;
            }
            if(!ok||strstr(d->lib,"..")){
                p->pos=j;
                gp_fail(p,"native library must be a base name ([A-Za-z0-9_.-], no path)");
            }
        }
        j++;
        if(j>=p->size||strcmp(p->ts[j].s,"symbol")){
            p->pos=j<p->size?j:i;
            gp_fail(p,"expected 'symbol' in native declaration");
        }
        j++;
        if(j>=p->size){p->pos=i;gp_fail(p,"expected native symbol name");}
        gp_native_string(p,j,d->symbol,
            "native symbol must be a string literal");
        {
            size_t n=strlen(d->symbol);
            int ok=n>=1&&n<=63&&gp_ident_start((unsigned char)d->symbol[0]);
            for(size_t k=0;k<n&&ok;++k)
                if(!gp_ident_continue((unsigned char)d->symbol[k]))ok=0;
            if(!ok){p->pos=j;gp_fail(p,"native symbol must be a C identifier");}
        }
        j++;
        gp_native_validate_known(p,d,i);
        if(j>=p->size||strcmp(p->ts[j].s,";")){
            p->pos=j<p->size?j:i;
            gp_fail(p,"expected ';' after native declaration");
        }
        j++;
        ranges[nranges][0]=i;ranges[nranges][1]=j;nranges++;
        p->n_native_decls++;
        i=j-1;
    }
    if(!nranges)return;
    int write=0,range=0;
    for(int i=0;i<p->size;++i){
        if(range<nranges&&i==ranges[range][0]){i=ranges[range][1]-1;range++;continue;}
        p->ts[write++]=p->ts[i];
    }
    p->size=write;
}
static void gp_capabilities_process(GPParser* p){
    gp_intent_process(p);
    gp_capabilities_process_inner(p);
    gp_agent_validate(p);
    gp_native_process(p);
}
#endif /* NOD3_CAPABILITIES_H */
