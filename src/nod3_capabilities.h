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
       !strcmp(name,"try_tcp_listen")||!strcmp(name,"try_tcp_accept"))
        return GP_CAP_NETWORK;
    return 0;
}
/* Root kind for path-argument wrapping: 0 read, 1 write, -1 none.
 * try_cwd has no path argument and is never wrapped. */
static int gp_cap_path_kind(const char* name){
    if(!strcmp(name,"try_cwd"))return -1;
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
typedef struct {int at;int kind;int open;GPToken tmpl;} GPCapInsert;
static void gp_capabilities_process(GPParser* p){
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
                    if(!bit)gp_fail(p,"unknown capability (file_read, file_write, env, process, network, stdin)");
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
    if(!p->cap_declared)return; /* legacy full access */
    /* ---- compile-time category enforcement over the whole program ---- */
    for(int i=0;i+1<p->size;++i){
        GPToken* t=&p->ts[i];
        if(t->kind!=GP_IDENT||strcmp(p->ts[i+1].s,"("))continue;
        if(i>0&&!strcmp(p->ts[i-1].s,"."))continue; /* field/qualified */
        int req=gp_cap_required(t->s);
        if(req&&!(p->cap_mask&req)){
            char msg[220];
            snprintf(msg,sizeof(msg),
                "capability not declared: %.40s required by %.60s",
                gp_cap_name(req),t->s);
            p->pos=i;
            gp_fail(p,msg);
        }
    }
    /* ---- root wrapping of path arguments ---- */
    if(!p->cap_nroots[0]&&!p->cap_nroots[1])return;
    GPCapInsert* ins=NULL;int nins=0,capins=0;
    for(int i=0;i+1<p->size;++i){
        GPToken* t=&p->ts[i];
        if(t->kind!=GP_IDENT||strcmp(p->ts[i+1].s,"("))continue;
        if(i>0&&!strcmp(p->ts[i-1].s,"."))continue;
        int kind=gp_cap_path_kind(t->s);
        if(kind<0||!p->cap_nroots[kind])continue;
        int want_args=!strcmp(t->s,"try_rename")?2:1;
        /* locate argument ranges of this call */
        int arg_begin[2]={-1,-1},arg_end[2]={-1,-1};
        int d=0,arg=0,start=i+2;
        for(int j=i+1;j<p->size;++j){
            const char* s=p->ts[j].s;
            if(!strcmp(s,"(")||!strcmp(s,"[")){d++;continue;}
            if(!strcmp(s,")")||!strcmp(s,"]")){
                d--;
                if(d==0){
                    if(arg<want_args&&start<j){
                        arg_begin[arg]=start;arg_end[arg]=j;
                    }
                    break;
                }
                continue;
            }
            if(d==1&&!strcmp(s,",")){
                if(arg<want_args){
                    arg_begin[arg]=start;arg_end[arg]=j;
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
    if(!nins)return;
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
            GPToken tok=ins[k].tmpl;
            if(ins[k].open){
                tok.kind=GP_IDENT;
                gp_copy_checked(p,tok.s,sizeof(tok.s),"__cap_check");
                out[w++]=tok;
                tok.kind=GP_PUNCT;
                gp_copy_checked(p,tok.s,sizeof(tok.s),"(");
                out[w++]=tok;
            }else{
                tok.kind=GP_PUNCT;
                gp_copy_checked(p,tok.s,sizeof(tok.s),",");
                out[w++]=tok;
                tok.kind=GP_NUMBER;
                gp_copy_checked(p,tok.s,sizeof(tok.s),
                                ins[k].kind?"1":"0");
                out[w++]=tok;
                tok.kind=GP_PUNCT;
                gp_copy_checked(p,tok.s,sizeof(tok.s),")");
                out[w++]=tok;
            }
            k++;
        }
        if(i<p->size)out[w++]=p->ts[i];
    }
    p->ts=out;p->size=w;p->tok_cap=w+1;
}
#endif
