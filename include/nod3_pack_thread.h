/* NOD3 thread pack (docs/thread.md): real OS threads running NOD3
 * code in parallel, with a declared memory model instead of shared
 * mutable heap:
 *
 * - A worker runs a 1-argument fn value on a DEEP COPY of its
 *   captured environment and of the argument (nil/num/bool/str/list/
 *   map, nested; fn/record/cycles are defined errors). Mutations in
 *   the worker are never visible to the spawner, and vice versa.
 * - The result is deep-copied back the same way. A runtime error in
 *   the worker becomes the join result ("worker_error: ..."), it
 *   does not kill the process.
 * - Channels move deep copies between threads (bounded, timeouts,
 *   close drains). Join has a timeout; cancellation is cooperative
 *   (checked at statement boundaries and function entries).
 * - The collector is paused while any worker is alive: a worker may
 *   hold a value unrooted in a C local between operations, so
 *   freeing then could be a use-after-free. The 64 MiB allocation
 *   budget still bounds the total (defined error past it) and
 *   collection resumes after the last worker finishes. Per-thread
 *   execution state is TLS and the allocator registry is locked
 *   (see the thread-support block in nod3_general_runtime.h), so
 *   CPU-bound workers genuinely run in parallel on separate cores.
 * - Returning from main waits for spawned workers. exit() from the
 *   main thread terminates the process immediately, workers
 *   included; exit()/read_stdin in a worker are runtime errors.
 *   Builtins with process-global tables (tcp/poll, file lock) are
 *   defined errors in a worker; try_run/try_set_env are defined
 *   errors while any worker is alive (fork / env table). The
 *   https/sqlite/graphics/array packs coexist by main-thread
 *   confinement: every pack builtin is thread_unsafe_builtin in a
 *   worker, so their global state is only ever touched from main
 *   (which may call them while workers live). User `native fn`
 *   declarations stay refused with threads at compile time:
 *   foreign code can call anything.
 *
 * Included only when the frontend emitted NOD3_PACK_THREAD because
 * the program uses try_thread_* (capability `thread` required;
 * legacy full access does not cover it, agent mode refuses it).
 * POSIX needs -pthread at link (the generated C carries the
 * NOD3-LINK: pthread marker tools/nod3.py reads); Windows uses
 * CreateThread/SRWLOCK/condition variables, nothing extra to link.
 * WASI and the embedded-arena profile return thread_unavailable.
 */
#ifndef NOD3_PACK_THREAD_H
#define NOD3_PACK_THREAD_H

#define N3G_THREAD_MAX 64
#define N3G_CHANNEL_MAX 64
#define N3G_THREAD_COPY_DEPTH 64
#define N3G_THREAD_COPY_NODES 1000000LL
#define N3G_THREAD_STACK_BYTES (64u*1024u*1024u)

typedef N3GValue (*N3GThreadDispatch)(N3GValue,N3GValue);
static N3GThreadDispatch n3g_thread_dispatch=NULL;
N3G_COLD void n3g_thread_set_dispatch(N3GThreadDispatch dispatch){
    n3g_thread_dispatch=dispatch;
}

/* Deep copy across a thread boundary. Returns 1 and fills *out, or
 * 0 with a defined error name in err. Allocation failure is the
 * usual runtime error (captured in a worker, fatal in main). */
static int n3g_thread_copy_inner(N3GValue v,int depth,long long* nodes,
                                 N3GValue* out,char* err,size_t errcap){
    if(depth>N3G_THREAD_COPY_DEPTH){
        snprintf(err,errcap,"thread_value_too_deep");return 0;
    }
    if(++(*nodes)>N3G_THREAD_COPY_NODES){
        snprintf(err,errcap,"thread_value_too_large");return 0;
    }
    switch(v.kind){
    case N3G_NIL:*out=n3g_nil();return 1;
    case N3G_NUMBER:*out=n3g_num(v.as.number);return 1;
    case N3G_BOOLEAN:*out=n3g_bool(v.as.boolean);return 1;
    case N3G_STRING:
        *out=n3g_str_wrap(n3g_copy_len_interned(
            v.as.str,n3g_str_len_c(v.as.str)));
        return 1;
    case N3G_LIST:{
        N3GValue copy=n3g_list_cap(v.as.list->len?v.as.list->len:1);
        for(size_t i=0;i<v.as.list->len;++i){
            N3GValue item;
            if(!n3g_thread_copy_inner(v.as.list->data[i],depth+1,
                                      nodes,&item,err,errcap))
                return 0;
            n3g_push(copy,item);
        }
        *out=copy;return 1;
    }
    case N3G_MAP:{
        N3GValue copy=n3g_map_cap(v.as.map->len?v.as.map->len:1);
        for(uint32_t i=0;i<v.as.map->len;++i){
            N3GValue item;
            if(!n3g_thread_copy_inner(v.as.map->values[i],depth+1,
                                      nodes,&item,err,errcap))
                return 0;
            const char* key=v.as.map->keys[i];
            n3g_set(copy,
                    n3g_str_wrap(n3g_copy_len_interned(
                        key,n3g_str_len_c(key))),
                    item);
        }
        *out=copy;return 1;
    }
    default:
        snprintf(err,errcap,"thread_value_unsupported:%s",
                 v.kind==N3G_FUNCTION?"fn":"record");
        return 0;
    }
}
static int n3g_thread_copy(N3GValue v,N3GValue* out,
                           char* err,size_t errcap){
    long long nodes=0;
    return n3g_thread_copy_inner(v,0,&nodes,out,err,errcap);
}
N3G_COLD N3GValue n3g_thread_args_copy(N3GValue args){
    N3GValue copy;char err[96];
    if(!n3g_thread_copy(args,&copy,err,sizeof(err)))n3g_error(err);
    return copy;
}

#if defined(__wasi__)||defined(N3G_EMBEDDED_ARENA_BYTES)
/* Declared unavailable: no OS threads in WASI preview 1, and the
 * embedded arena profile has no thread stack/TLS contract. */
static int n3g_thread_gc_paused(void){return 0;}
#if defined(__wasi__)
static void n3g_thread_gc_roots(void* index,size_t mask,void* queue){
    (void)index;(void)mask;(void)queue;
}
#endif
static void n3g_thread_shutdown(void){}
#define N3G_THREAD_UNAVAILABLE1(name) \
    N3G_COLD N3GValue name(N3GValue a){(void)a; \
        return n3g_io_result(0,n3g_nil(),"thread_unavailable");}
#define N3G_THREAD_UNAVAILABLE2(name) \
    N3G_COLD N3GValue name(N3GValue a,N3GValue b){(void)a;(void)b; \
        return n3g_io_result(0,n3g_nil(),"thread_unavailable");}
#define N3G_THREAD_UNAVAILABLE3(name) \
    N3G_COLD N3GValue name(N3GValue a,N3GValue b,N3GValue c){ \
        (void)a;(void)b;(void)c; \
        return n3g_io_result(0,n3g_nil(),"thread_unavailable");}
N3G_THREAD_UNAVAILABLE2(n3g_try_thread_spawn)
N3G_THREAD_UNAVAILABLE2(n3g_try_thread_join)
N3G_THREAD_UNAVAILABLE1(n3g_try_thread_cancel)
N3G_THREAD_UNAVAILABLE1(n3g_try_thread_channel)
N3G_THREAD_UNAVAILABLE3(n3g_try_thread_send)
N3G_THREAD_UNAVAILABLE2(n3g_try_thread_recv)
N3G_THREAD_UNAVAILABLE1(n3g_try_thread_close)
#undef N3G_THREAD_UNAVAILABLE1
#undef N3G_THREAD_UNAVAILABLE2
#undef N3G_THREAD_UNAVAILABLE3
#else

typedef struct {
    int used,done;
    long long id;
    volatile int cancel;
    N3GValue fn,arg,result;
    char error[640];
#if defined(_WIN32)
    HANDLE thread;
    DWORD tid;
#else
    pthread_t thread;
#endif
} N3GThreadSlot;
typedef struct {
    int used,cap,head,count,closed;
    long long id;
    N3GValue* queue;
} N3GChannelSlot;
static N3GThreadSlot n3g_thread_slots[N3G_THREAD_MAX];
static N3GChannelSlot n3g_channel_slots[N3G_CHANNEL_MAX];
static N3GMutex n3g_thread_mutex=N3G_MUTEX_INIT;
#if defined(_WIN32)
static CONDITION_VARIABLE n3g_thread_cond=CONDITION_VARIABLE_INIT;
#else
static pthread_cond_t n3g_thread_cond=PTHREAD_COND_INITIALIZER;
#endif
static long long n3g_thread_next_id=1;
static long long n3g_channel_next_id=1;
static volatile int n3g_thread_active=0;

static int n3g_thread_gc_paused(void){
    return n3g_atomic_load(&n3g_thread_active)>0;
}
static void n3g_thread_broadcast(void){
#if defined(_WIN32)
    WakeAllConditionVariable(&n3g_thread_cond);
#else
    pthread_cond_broadcast(&n3g_thread_cond);
#endif
}
/* Wait on the registry condvar (mutex held). timeout_ms <0 waits
 * forever; otherwise waits at most until deadline (monotonic
 * seconds from n3g_agent_now). Returns 1 if time remains. */
static int n3g_thread_wait(double deadline,long long timeout_ms){
    if(timeout_ms<0){
#if defined(_WIN32)
        SleepConditionVariableSRW(&n3g_thread_cond,&n3g_thread_mutex,
                                  INFINITE,0);
#else
        pthread_cond_wait(&n3g_thread_cond,&n3g_thread_mutex);
#endif
        return 1;
    }
    double remaining=deadline-n3g_agent_now();
    if(remaining<=0)return 0;
#if defined(_WIN32)
    DWORD ms=(DWORD)(remaining*1000.0)+1;
    SleepConditionVariableSRW(&n3g_thread_cond,&n3g_thread_mutex,ms,0);
#else
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME,&ts);
    ts.tv_sec+=(time_t)remaining;
    ts.tv_nsec+=(long)((remaining-(double)(time_t)remaining)*1e9);
    if(ts.tv_nsec>=1000000000L){ts.tv_sec++;ts.tv_nsec-=1000000000L;}
    pthread_cond_timedwait(&n3g_thread_cond,&n3g_thread_mutex,&ts);
#endif
    return n3g_agent_now()<deadline;
}
static int n3g_thread_timeout_value(N3GValue v,long long* out){
    if(v.kind!=N3G_NUMBER)return 0;
    double d=v.as.number;
    if(floor(d)!=d||d<-1||d>86400000.0)return 0;
    *out=(long long)d;return 1;
}
static int n3g_thread_handle_value(N3GValue v,long long* out){
    if(v.kind!=N3G_NUMBER)return 0;
    double d=v.as.number;
    if(floor(d)!=d||d<1||d>9007199254740991.0)return 0;
    *out=(long long)d;return 1;
}
static N3GThreadSlot* n3g_thread_find(long long id){
    for(int i=0;i<N3G_THREAD_MAX;++i)
        if(n3g_thread_slots[i].used&&n3g_thread_slots[i].id==id)
            return &n3g_thread_slots[i];
    return NULL;
}
static N3GChannelSlot* n3g_channel_find(long long id){
    for(int i=0;i<N3G_CHANNEL_MAX;++i)
        if(n3g_channel_slots[i].used&&n3g_channel_slots[i].id==id)
            return &n3g_channel_slots[i];
    return NULL;
}

#if defined(_WIN32)
static DWORD WINAPI n3g_thread_worker(void* raw)
#else
static void* n3g_thread_worker(void* raw)
#endif
{
    N3GThreadSlot* slot=(N3GThreadSlot*)raw;
    n3g_in_worker=1;
    n3g_cancel_flag=&slot->cancel;
    jmp_buf jump;
    n3g_error_jump=&jump;
    N3GValue result=n3g_nil();
    char error[640];error[0]=0;
    if(setjmp(jump)==0){
        N3GValue raw_result=n3g_thread_dispatch(slot->fn,slot->arg);
        char err[96];
        if(!n3g_thread_copy(raw_result,&result,err,sizeof(err)))
            snprintf(error,sizeof(error),"%s",err);
    }else if(!strcmp(n3g_error_message,"cancelled")){
        snprintf(error,sizeof(error),"cancelled");
    }else{
        snprintf(error,sizeof(error),"worker_error: %.600s",
                 n3g_error_message);
    }
    n3g_error_jump=NULL;
    n3g_cancel_flag=NULL;
    n3g_mutex_lock(&n3g_thread_mutex);
    slot->result=result;
    snprintf(slot->error,sizeof(slot->error),"%s",error);
    slot->done=1;
    n3g_atomic_add(&n3g_thread_active,-1);
    n3g_thread_broadcast();
    n3g_mutex_unlock(&n3g_thread_mutex);
#if defined(_WIN32)
    return 0;
#else
    return NULL;
#endif
}

N3G_COLD N3GValue n3g_try_thread_spawn(N3GValue fn,N3GValue arg){
    if(fn.kind!=N3G_FUNCTION||fn.as.function->arity!=1)
        return n3g_io_result(0,n3g_nil(),"invalid_thread_fn");
    if(!n3g_thread_dispatch)
        return n3g_io_result(0,n3g_nil(),"thread_unavailable");
    /* Singletons are read-only shared state once initialized; do it
     * here, before any worker exists, so workers never race init. */
    (void)n3g_singleton(0);
    char err[96];
    N3GValue env_copy,arg_copy;
    if(!n3g_thread_copy(fn.as.function->env,&env_copy,err,sizeof(err)))
        return n3g_io_result(0,n3g_nil(),err);
    if(!n3g_thread_copy(arg,&arg_copy,err,sizeof(err)))
        return n3g_io_result(0,n3g_nil(),err);
    N3GValue fn_copy=n3g_nil();fn_copy.kind=N3G_FUNCTION;
    fn_copy.as.function=(N3GFunction*)n3g_malloc(sizeof(N3GFunction));
    fn_copy.as.function->id=fn.as.function->id;
    fn_copy.as.function->arity=1;
    fn_copy.as.function->env=env_copy;
    n3g_mutex_lock(&n3g_thread_mutex);
    N3GThreadSlot* slot=NULL;
    for(int i=0;i<N3G_THREAD_MAX;++i)
        if(!n3g_thread_slots[i].used){slot=&n3g_thread_slots[i];break;}
    if(!slot||n3g_atomic_load(&n3g_thread_active)>=N3G_THREAD_MAX){
        n3g_mutex_unlock(&n3g_thread_mutex);
        return n3g_io_result(0,n3g_nil(),"thread_limit");
    }
    memset(slot,0,sizeof(*slot));
    slot->used=1;
    slot->id=n3g_thread_next_id++;
    slot->fn=fn_copy;slot->arg=arg_copy;slot->result=n3g_nil();
    n3g_atomic_add(&n3g_thread_active,1);
    int created;
#if defined(_WIN32)
    slot->thread=CreateThread(NULL,N3G_THREAD_STACK_BYTES,
                              n3g_thread_worker,slot,
                              STACK_SIZE_PARAM_IS_A_RESERVATION,
                              &slot->tid);
    created=slot->thread!=NULL;
#else
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr,N3G_THREAD_STACK_BYTES);
    created=pthread_create(&slot->thread,&attr,
                           n3g_thread_worker,slot)==0;
    pthread_attr_destroy(&attr);
#endif
    long long id=slot->id;
    if(!created){
        slot->used=0;
        n3g_atomic_add(&n3g_thread_active,-1);
        n3g_mutex_unlock(&n3g_thread_mutex);
        return n3g_io_result(0,n3g_nil(),"thread_spawn_failed");
    }
    n3g_mutex_unlock(&n3g_thread_mutex);
    return n3g_io_result(1,n3g_num((double)id),NULL);
}

N3G_COLD N3GValue n3g_try_thread_join(N3GValue handle,N3GValue timeout){
    long long id,timeout_ms;
    if(!n3g_thread_handle_value(handle,&id))
        return n3g_io_result(0,n3g_nil(),"invalid_thread");
    if(!n3g_thread_timeout_value(timeout,&timeout_ms))
        return n3g_io_result(0,n3g_nil(),"invalid_timeout");
    double deadline=n3g_agent_now()+(double)timeout_ms/1000.0;
    n3g_mutex_lock(&n3g_thread_mutex);
    N3GThreadSlot* slot=n3g_thread_find(id);
    if(!slot){
        n3g_mutex_unlock(&n3g_thread_mutex);
        return n3g_io_result(0,n3g_nil(),"unknown_thread");
    }
#if defined(_WIN32)
    if(n3g_in_worker&&slot->tid==GetCurrentThreadId()){
#else
    if(n3g_in_worker&&pthread_equal(slot->thread,pthread_self())){
#endif
        n3g_mutex_unlock(&n3g_thread_mutex);
        return n3g_io_result(0,n3g_nil(),"thread_join_self");
    }
    while(!slot->done){
        if(!n3g_thread_wait(deadline,timeout_ms)){
            n3g_mutex_unlock(&n3g_thread_mutex);
            return n3g_io_result(0,n3g_nil(),"timeout");
        }
        slot=n3g_thread_find(id);
        if(!slot){ /* joined by another thread while we waited */
            n3g_mutex_unlock(&n3g_thread_mutex);
            return n3g_io_result(0,n3g_nil(),"unknown_thread");
        }
    }
    N3GValue result=slot->result;
    char error[640];
    snprintf(error,sizeof(error),"%s",slot->error);
#if defined(_WIN32)
    HANDLE thread=slot->thread;
#else
    pthread_t thread=slot->thread;
#endif
    slot->used=0;slot->done=0;
    slot->fn=n3g_nil();slot->arg=n3g_nil();slot->result=n3g_nil();
    n3g_thread_broadcast();
    n3g_mutex_unlock(&n3g_thread_mutex);
#if defined(_WIN32)
    WaitForSingleObject(thread,INFINITE);
    CloseHandle(thread);
#else
    pthread_join(thread,NULL);
#endif
    if(error[0])return n3g_io_result(0,n3g_nil(),error);
    return n3g_io_result(1,result,NULL);
}

N3G_COLD N3GValue n3g_try_thread_cancel(N3GValue handle){
    long long id;
    if(!n3g_thread_handle_value(handle,&id))
        return n3g_io_result(0,n3g_nil(),"invalid_thread");
    n3g_mutex_lock(&n3g_thread_mutex);
    N3GThreadSlot* slot=n3g_thread_find(id);
    if(!slot){
        n3g_mutex_unlock(&n3g_thread_mutex);
        return n3g_io_result(0,n3g_nil(),"unknown_thread");
    }
    n3g_atomic_store(&slot->cancel,1);
    n3g_mutex_unlock(&n3g_thread_mutex);
    return n3g_io_result(1,n3g_nil(),NULL);
}

N3G_COLD N3GValue n3g_try_thread_channel(N3GValue capacity){
    if(capacity.kind!=N3G_NUMBER||floor(capacity.as.number)!=
       capacity.as.number||capacity.as.number<1||
       capacity.as.number>1024)
        return n3g_io_result(0,n3g_nil(),"invalid_channel_capacity");
    int cap=(int)capacity.as.number;
    N3GValue* queue=(N3GValue*)malloc((size_t)cap*sizeof(N3GValue));
    if(!queue)return n3g_io_result(0,n3g_nil(),"channel_limit");
    n3g_mutex_lock(&n3g_thread_mutex);
    N3GChannelSlot* slot=NULL;
    for(int i=0;i<N3G_CHANNEL_MAX;++i)
        if(!n3g_channel_slots[i].used){slot=&n3g_channel_slots[i];break;}
    if(!slot){
        n3g_mutex_unlock(&n3g_thread_mutex);
        free(queue);
        return n3g_io_result(0,n3g_nil(),"channel_limit");
    }
    memset(slot,0,sizeof(*slot));
    slot->used=1;slot->cap=cap;slot->queue=queue;
    slot->id=n3g_channel_next_id++;
    long long id=slot->id;
    n3g_mutex_unlock(&n3g_thread_mutex);
    return n3g_io_result(1,n3g_num((double)id),NULL);
}

N3G_COLD N3GValue n3g_try_thread_send(N3GValue channel,N3GValue value,
                                      N3GValue timeout){
    long long id,timeout_ms;
    if(!n3g_thread_handle_value(channel,&id))
        return n3g_io_result(0,n3g_nil(),"invalid_channel");
    if(!n3g_thread_timeout_value(timeout,&timeout_ms))
        return n3g_io_result(0,n3g_nil(),"invalid_timeout");
    char err[96];N3GValue copy;
    if(!n3g_thread_copy(value,&copy,err,sizeof(err)))
        return n3g_io_result(0,n3g_nil(),err);
    double deadline=n3g_agent_now()+(double)timeout_ms/1000.0;
    n3g_mutex_lock(&n3g_thread_mutex);
    for(;;){
        N3GChannelSlot* slot=n3g_channel_find(id);
        if(!slot){
            n3g_mutex_unlock(&n3g_thread_mutex);
            return n3g_io_result(0,n3g_nil(),"unknown_channel");
        }
        if(slot->closed){
            n3g_mutex_unlock(&n3g_thread_mutex);
            return n3g_io_result(0,n3g_nil(),"channel_closed");
        }
        if(slot->count<slot->cap){
            slot->queue[(slot->head+slot->count)%slot->cap]=copy;
            slot->count++;
            n3g_thread_broadcast();
            n3g_mutex_unlock(&n3g_thread_mutex);
            return n3g_io_result(1,n3g_nil(),NULL);
        }
        if(!n3g_thread_wait(deadline,timeout_ms)){
            n3g_mutex_unlock(&n3g_thread_mutex);
            return n3g_io_result(0,n3g_nil(),"timeout");
        }
    }
}

N3G_COLD N3GValue n3g_try_thread_recv(N3GValue channel,N3GValue timeout){
    long long id,timeout_ms;
    if(!n3g_thread_handle_value(channel,&id))
        return n3g_io_result(0,n3g_nil(),"invalid_channel");
    if(!n3g_thread_timeout_value(timeout,&timeout_ms))
        return n3g_io_result(0,n3g_nil(),"invalid_timeout");
    double deadline=n3g_agent_now()+(double)timeout_ms/1000.0;
    n3g_mutex_lock(&n3g_thread_mutex);
    for(;;){
        N3GChannelSlot* slot=n3g_channel_find(id);
        if(!slot){
            n3g_mutex_unlock(&n3g_thread_mutex);
            return n3g_io_result(0,n3g_nil(),"unknown_channel");
        }
        if(slot->count>0){
            N3GValue value=slot->queue[slot->head];
            slot->head=(slot->head+1)%slot->cap;
            slot->count--;
            n3g_thread_broadcast();
            n3g_mutex_unlock(&n3g_thread_mutex);
            return n3g_io_result(1,value,NULL);
        }
        if(slot->closed){
            n3g_mutex_unlock(&n3g_thread_mutex);
            return n3g_io_result(0,n3g_nil(),"channel_closed");
        }
        if(!n3g_thread_wait(deadline,timeout_ms)){
            n3g_mutex_unlock(&n3g_thread_mutex);
            return n3g_io_result(0,n3g_nil(),"timeout");
        }
    }
}

N3G_COLD N3GValue n3g_try_thread_close(N3GValue channel){
    long long id;
    if(!n3g_thread_handle_value(channel,&id))
        return n3g_io_result(0,n3g_nil(),"invalid_channel");
    n3g_mutex_lock(&n3g_thread_mutex);
    N3GChannelSlot* slot=n3g_channel_find(id);
    if(!slot){
        n3g_mutex_unlock(&n3g_thread_mutex);
        return n3g_io_result(0,n3g_nil(),"unknown_channel");
    }
    slot->closed=1; /* idempotent; queued values still drain */
    n3g_thread_broadcast();
    n3g_mutex_unlock(&n3g_thread_mutex);
    return n3g_io_result(1,n3g_nil(),NULL);
}

/* GC roots: pending fn/arg/result copies and queued channel values
 * must survive a collection that runs after workers finish but
 * before join/recv. Called only with no worker alive. */
static void n3g_thread_gc_roots(void* index,size_t mask,void* queue){
    (void)index;(void)mask;
    N3GQueue* q=(N3GQueue*)queue;
    n3g_mutex_lock(&n3g_thread_mutex);
    for(int i=0;i<N3G_THREAD_MAX;++i){
        if(!n3g_thread_slots[i].used)continue;
        n3g_queue_push(q,n3g_thread_slots[i].fn);
        n3g_queue_push(q,n3g_thread_slots[i].arg);
        n3g_queue_push(q,n3g_thread_slots[i].result);
    }
    for(int i=0;i<N3G_CHANNEL_MAX;++i){
        N3GChannelSlot* slot=&n3g_channel_slots[i];
        if(!slot->used)continue;
        for(int j=0;j<slot->count;++j)
            n3g_queue_push(q,slot->queue[(slot->head+j)%slot->cap]);
    }
    n3g_mutex_unlock(&n3g_thread_mutex);
}

/* Main returning waits for workers, then reaps unjoined threads. */
static void n3g_thread_shutdown(void){
    n3g_mutex_lock(&n3g_thread_mutex);
    while(n3g_atomic_load(&n3g_thread_active)>0)
        n3g_thread_wait(0,-1);
#if defined(_WIN32)
    HANDLE threads[N3G_THREAD_MAX];int n=0;
#else
    pthread_t threads[N3G_THREAD_MAX];int n=0;
#endif
    for(int i=0;i<N3G_THREAD_MAX;++i){
        if(!n3g_thread_slots[i].used)continue;
        threads[n++]=n3g_thread_slots[i].thread;
        n3g_thread_slots[i].used=0;
    }
    for(int i=0;i<N3G_CHANNEL_MAX;++i){
        if(!n3g_channel_slots[i].used)continue;
        free(n3g_channel_slots[i].queue);
        n3g_channel_slots[i].queue=NULL;
        n3g_channel_slots[i].used=0;
    }
    n3g_mutex_unlock(&n3g_thread_mutex);
    for(int i=0;i<n;++i){
#if defined(_WIN32)
        WaitForSingleObject(threads[i],INFINITE);
        CloseHandle(threads[i]);
#else
        pthread_join(threads[i],NULL);
#endif
    }
}
#endif /* !wasi && !embedded */

#endif /* NOD3_PACK_THREAD_H */
