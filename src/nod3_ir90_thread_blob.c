/* Blocco B: freestanding PE64 thread-pack blob (try_thread_*).
 *
 * Reference source for the embedded machine-code blob in
 * nod3_ir90_thread_blob.h (regenerate with
 * tests/parity/gen_ir90_thread_blob.py; do not edit bytes by hand).
 * Same pattern as the Fronte C pack blob: the produced executable
 * has no C runtime and no new dependency; this code is compiled
 * once, position-independent, with no relocations, and emitted into
 * .text only when a program uses a thread builtin.
 *
 * Semantics mirror include/nod3_pack_thread.h (General): real OS
 * threads (CreateThread) running a 1-argument fn value on a deep
 * copy of its captured environment and argument, result deep-copied
 * back on join, bounded channels with timeouts and close-drain,
 * cooperative cancellation, worker runtime errors as join results.
 * Declared PE64 differences (docs/TARGETS.md): the worker error message
 * is the generic "worker_error: runtime error" (the native failure
 * path carries no message text), and cancellation is checked at
 * function entries and IR labels instead of every statement.
 *
 * ABI: entry is Win64 ms_abi:
 *   u64 n90_entry(state, callbacks, op, a, b, c, d)
 * state is the zeroed 16384-byte .data block (F90_STATE); callbacks
 * is a stack struct filled by the emitter glue (18 pointers, see
 * Callbacks below), copied into the state on first use -- the first
 * call always happens before any worker exists (spawn/guard/print
 * lock from the main thread), so the copy is race-free and later
 * calls never rewrite it. a..d are NaN-boxed tagged values.
 *
 * The worker entry (n90_worker, offset exported by the generator)
 * is the CreateThread start routine. It records a failure landing
 * pad in its slot (jmp_rsp/jmp_rip) and its slot pointer in TLS;
 * the emitter's shared failure target checks TLS and, inside a
 * worker, lands here instead of ExitProcess, so a worker runtime
 * error becomes the join result exactly like General. Cancellation
 * checks emitted at function entries/labels set fail_kind=2 in the
 * slot and take the same failure path.
 *
 * GC: the collector is paused while any slot/channel is pending
 * (emitter checks the header counters), because pending fn/arg/
 * result/channel values live in this state block, not on the main
 * stack the collector scans. Known defect: the managed allocator
 * (n44_allocate, emitted inline at every allocation site, blob
 * callback included) updates the allocation-list head and the
 * charged total with plain read-modify-write sequences, so workers
 * allocating concurrently can orphan blocks from the list and
 * overshoot the allocation budget. The fix is atomic reserve +
 * CAS push in the allocator emitter (evidence and exact sequence:
 * bench/thread-race/); it cannot be applied from this blob, whose
 * callback is only one allocation site among many.
 */
typedef unsigned long long u64;
typedef long long i64;
typedef unsigned int u32;
#define MS __attribute__((ms_abi))
#define INLINE static __attribute__((always_inline)) inline

#define TAG_BOOL 0x7ff9000000000000ull
#define TAG_NIL  0x7ffa000000000000ull
#define TAG_STR  0x7ffb000000000000ull
#define TAG_LIST 0x7ffc000000000000ull
#define TAG_MAP  0x7ffd000000000000ull
#define TAG_RECORD 0x7ffe000000000000ull
#define TAG_FN   0x7fff000000000000ull
#define LO48     0x0000ffffffffffffull
#define LIST_FLAG 0x4000000000000000ull
#define MAP_FLAG  0x2000000000000000ull
#define FN_FLAG   0x0400000000000000ull
#define LIST_SEG_BYTES (16 + 128*8 + 16)
#define MAP_SEG_BYTES  (16 + 32*24 + 16)
#define MAP_ROOT_BYTES (MAP_SEG_BYTES + 256*8)

#define THREAD_MAX 64
#define CHANNEL_MAX 64
#define COPY_DEPTH 64
#define COPY_NODES 1000000ll
#define THREAD_STACK_BYTES (64ull*1024*1024)

typedef struct {
    void* (MS *alloc)(u64 size);                    /* 0 managed */
    void* (MS *get_heap)(void);                     /* 1 */
    void* (MS *heap_alloc)(void*, u32, u64);        /* 2 */
    int   (MS *heap_free)(void*, u32, void*);       /* 3 */
    void* (MS *create_thread)(void*, u64, void*, void*, u32,
                              u32*);                /* 4 */
    u32   (MS *wait_single)(void*, u32);            /* 5 */
    int   (MS *close_handle)(void*);                /* 6 */
    u32   (MS *get_tid)(void);                      /* 7 */
    void  (MS *acquire_srw)(void*);                 /* 8 */
    void  (MS *release_srw)(void*);                 /* 9 */
    int   (MS *sleep_cond)(void*, void*, u32, u32); /* 10 */
    void  (MS *wake_all)(void*);                    /* 11 */
    u64   (MS *tick64)(void);                       /* 12 */
    u32   (MS *tls_alloc)(void);                    /* 13 */
    void* (MS *tls_get)(u32);                       /* 14 */
    int   (MS *tls_set)(u32, void*);                /* 15 */
    void* dispatch;                                 /* 16 __fn_dispatch1 */
    void* worker_entry;                             /* 17 n90_worker */
} Callbacks;

typedef struct Slot {
    u64 used, done, cancel, failed, fail_kind;      /* 0..39 */
    u64 print_held, io_held, id, tid, handle;       /* 40..79 */
    u64 fn, arg, result, error;                     /* 80..111 */
    u64 jmp_rsp, jmp_rip, state, pad;               /* 112..143 */
} Slot;
_Static_assert(sizeof(Slot) == 144, "slot layout");
typedef struct {
    u64 used, closed, cap, head, count, id;
    u64* queue;
    u64 pad;
} Channel;
_Static_assert(sizeof(Channel) == 64, "channel layout");

/* Header offsets 0/8/16/24 are read directly by emitted code
 * (GC pause, cancellation fast path, TLS index): keep them. */
typedef struct {
    i64 active;            /* 0 */
    i64 cancel_pending;    /* 8 */
    i64 pending;           /* 16 used slots + channels */
    u64 tls_index_plus1;   /* 24 */
    u64 print_lock;        /* 32 SRWLOCK, zero-init */
    u64 io_lock;           /* 40 */
    u64 lock;              /* 48 registry SRWLOCK */
    u64 cond;              /* 56 CONDITION_VARIABLE, zero-init */
    i64 next_thread_id;    /* 64 */
    i64 next_channel_id;   /* 72 */
    u64 cb_ready;          /* 80 */
    Callbacks cb;          /* 88..231 */
    Slot slots[THREAD_MAX];
    Channel channels[CHANNEL_MAX];
} State;
_Static_assert(sizeof(State) <= 16384, "thread state exceeds .data");
_Static_assert(__builtin_offsetof(State, slots) == 232, "slots offset");

register State* S __asm__("r15");
#define CB (&S->cb)

/* ---- tiny libc ---- */
INLINE u64 slen(const char* s){ u64 n=0; while(s[n]) n++; return n; }
INLINE void mcopy(void* d, const void* s, u64 n){
    unsigned char* dd=(unsigned char*)d;
    const unsigned char* ss=(const unsigned char*)s;
    for(u64 i=0;i<n;i++) dd[i]=ss[i];
}
INLINE void mzero(void* d, u64 n){
    unsigned char* dd=(unsigned char*)d;
    for(u64 i=0;i<n;i++) dd[i]=0;
}
INLINE int is_finite_d(double d){
    u64 u; __builtin_memcpy(&u,&d,8);
    return ((u>>52)&0x7ff) != 0x7ff;
}
INLINE int is_int_d(double d){
    if(!is_finite_d(d)) return 0;
    if(d > 9007199254740991.0 || d < -9007199254740991.0) return 1;
    return (double)(i64)d == d;
}

/* ---- tagged helpers (layout: nod3_ir43_tagged_core.h) ---- */
INLINE u64 tag_of(u64 v){ return v >> 48; }
INLINE int is_num(u64 v){ return ((v>>52)&0x7ff)!=0x7ff; }
INLINE double as_num(u64 v){ double d; __builtin_memcpy(&d,&v,8); return d; }
INLINE u64 num_v(double d){ u64 u; __builtin_memcpy(&u,&d,8); return u; }
INLINE int is_str(u64 v){ return tag_of(v)==0x7ffb; }
INLINE int is_list(u64 v){ return tag_of(v)==0x7ffc; }
INLINE int is_map(u64 v){ return tag_of(v)==0x7ffd; }
INLINE u64* raw_ptr(u64 v){ return (u64*)(v & LO48); }
INLINE u64 str_len(u64 v){ return raw_ptr(v)[0]; }
INLINE const char* str_bytes(u64 v){ return (const char*)(raw_ptr(v)+1); }

INLINE void* heap_alloc(u64 n, int zero){
    if(n==0) n=1;
    return CB->heap_alloc(CB->get_heap(), zero?8u:0u, n);
}
INLINE void heap_free(void* p){ if(p) CB->heap_free(CB->get_heap(),0,p); }

static u64 make_str(const char* bytes, u64 n){
    u64* p = (u64*)CB->alloc(8+n);
    p[0]=n;
    mcopy(p+1, bytes, n);
    return TAG_STR | (u64)p;
}
static u64 make_cstr(const char* s){ return make_str(s, slen(s)); }

static u64 list_new(void){
    u64* seg = (u64*)CB->alloc(LIST_SEG_BYTES);
    seg[-1] |= LIST_FLAG;
    seg[0]=0; seg[1]=0;
    seg[2+128] = (u64)seg;
    seg[2+128+1]=0;
    return TAG_LIST | (u64)seg;
}
static int list_push(u64 list, u64 value){
    u64* head = raw_ptr(list);
    if(head[2+128+1] >= 1000000) return 0;
    u64* tail = (u64*)head[2+128];
    if(tail[0] >= 128){
        u64* seg = (u64*)CB->alloc(LIST_SEG_BYTES);
        seg[-1] |= LIST_FLAG;
        seg[0]=0; seg[1]=0;
        seg[2+128]=(u64)seg; seg[2+128+1]=0;
        tail[1] = TAG_LIST | (u64)seg;
        tail = seg;
        head[2+128] = (u64)seg;
    }
    tail[2+tail[0]] = value;
    tail[0]++;
    head[2+128+1]++;
    return 1;
}

static u64 map_new(void){
    u64* seg = (u64*)CB->alloc(MAP_ROOT_BYTES);
    seg[-1] |= MAP_FLAG;
    seg[0]=0; seg[1]=0;
    seg[2+32*3] = (u64)seg;
    seg[2+32*3+1] = 0;
    return TAG_MAP | (u64)seg;
}
static u32 key_bucket(const char* bytes, u64 n){
    u32 h=5381;
    for(u64 i=0;i<n;i++) h = h*33 + (unsigned char)bytes[i];
    return h & 255;
}
static void map_set(u64 map, u64 key, u64 value){
    u64* root = raw_ptr(map);
    const char* kb = str_bytes(key); u64 kn = str_len(key);
    u32 bucket = key_bucket(kb, kn);
    u64* buckets = root + 2 + 32*3 + 2;
    u64* cell = (u64*)buckets[bucket];
    while(cell){
        u64 k = cell[0];
        if(is_str(k) && str_len(k)==kn){
            const char* b2 = str_bytes(k); int same=1;
            for(u64 i=0;i<kn;i++) if(b2[i]!=kb[i]){ same=0; break; }
            if(same){ cell[1]=value; return; }
        }
        cell = (u64*)cell[2];
    }
    u64* tail = (u64*)root[2+32*3];
    if(tail[0] >= 32){
        u64* seg = (u64*)CB->alloc(MAP_SEG_BYTES);
        seg[-1] |= MAP_FLAG;
        seg[0]=0; seg[1]=0;
        seg[2+32*3]=(u64)seg; seg[2+32*3+1]=0;
        tail[1] = TAG_MAP | (u64)seg;
        tail = seg;
        root[2+32*3] = (u64)seg;
    }
    u64* slot = tail + 2 + tail[0]*3;
    slot[0]=key; slot[1]=value; slot[2]=buckets[bucket];
    buckets[bucket]=(u64)slot;
    tail[0]++;
    root[2+32*3+1]++;
}
static u64 result_map(int ok, u64 value, u64 error_str){
    u64 m = map_new();
    map_set(m, make_cstr("ok"), TAG_BOOL | (ok?1u:0u));
    map_set(m, make_cstr("value"), ok ? value : TAG_NIL);
    map_set(m, make_cstr("error"), ok ? TAG_NIL : error_str);
    return m;
}
static u64 err_result(const char* code){
    return result_map(0, TAG_NIL, make_cstr(code));
}
static u64 ok_result(u64 value){ return result_map(1, value, TAG_NIL); }

/* ---- deep copy across the thread boundary (General semantics) ---- */
static int copy_inner(u64 v, int depth, i64* nodes, u64* out,
                      const char** err){
    if(depth > COPY_DEPTH){ *err="thread_value_too_deep"; return 0; }
    if(++(*nodes) > COPY_NODES){ *err="thread_value_too_large"; return 0; }
    if(is_num(v) || tag_of(v)==0x7ff9 || v==TAG_NIL){ *out=v; return 1; }
    if(is_str(v)){
        *out = make_str(str_bytes(v), str_len(v));
        return 1;
    }
    if(is_list(v)){
        u64 copy = list_new();
        u64* seg = raw_ptr(v);
        while(seg){
            for(u64 i=0;i<seg[0];i++){
                u64 item;
                if(!copy_inner(seg[2+i], depth+1, nodes, &item, err))
                    return 0;
                if(!list_push(copy, item)){
                    *err="thread_value_too_large"; return 0;
                }
            }
            seg = seg[1] ? raw_ptr(seg[1]) : 0;
        }
        *out = copy;
        return 1;
    }
    if(is_map(v)){
        u64 copy = map_new();
        u64* seg = raw_ptr(v);
        while(seg){
            for(u64 i=0;i<seg[0];i++){
                u64 key = seg[2+i*3], item;
                if(!copy_inner(seg[2+i*3+1], depth+1, nodes, &item, err))
                    return 0;
                map_set(copy, make_str(str_bytes(key), str_len(key)),
                        item);
            }
            seg = seg[1] ? raw_ptr(seg[1]) : 0;
        }
        *out = copy;
        return 1;
    }
    *err = tag_of(v)==0x7fff ? "thread_value_unsupported:fn"
                             : "thread_value_unsupported:record";
    return 0;
}
static int thread_copy(u64 v, u64* out, const char** err){
    i64 nodes = 0;
    return copy_inner(v, 0, &nodes, out, err);
}

/* ---- registry ---- */
INLINE void lock(void){ CB->acquire_srw(&S->lock); }
INLINE void unlock(void){ CB->release_srw(&S->lock); }
INLINE void broadcast(void){ CB->wake_all(&S->cond); }
/* Wait on the registry condvar (lock held). deadline is a tick64
 * millisecond instant, or 0 to wait forever. Returns 1 if time
 * remains (or forever), 0 on timeout. */
static int wait_until(u64 deadline){
    if(!deadline){
        CB->sleep_cond(&S->cond, &S->lock, 0xFFFFFFFFu, 0);
        return 1;
    }
    u64 now = CB->tick64();
    if(now >= deadline) return 0;
    u64 ms = deadline - now;
    CB->sleep_cond(&S->cond, &S->lock,
                   ms > 0xFFFFFFFEull ? 0xFFFFFFFEu : (u32)ms, 0);
    return CB->tick64() < deadline;
}
static int timeout_value(u64 v, i64* out){
    if(!is_num(v)) return 0;
    double d = as_num(v);
    if(!is_int_d(d) || d < -1 || d > 86400000.0) return 0;
    *out = (i64)d; return 1;
}
static int handle_value(u64 v, i64* out){
    if(!is_num(v)) return 0;
    double d = as_num(v);
    if(!is_int_d(d) || d < 1 || d > 9007199254740991.0) return 0;
    *out = (i64)d; return 1;
}
static Slot* find_thread(i64 id){
    for(int i=0;i<THREAD_MAX;i++)
        if(S->slots[i].used && S->slots[i].id == (u64)id)
            return &S->slots[i];
    return 0;
}
static Channel* find_channel(i64 id){
    for(int i=0;i<CHANNEL_MAX;i++)
        if(S->channels[i].used && S->channels[i].id == (u64)id)
            return &S->channels[i];
    return 0;
}
static Slot* current_slot(void){
    if(!S->tls_index_plus1) return 0;
    return (Slot*)CB->tls_get((u32)(S->tls_index_plus1 - 1));
}

/* Worker cleanup (SysV, called from the naked worker wrapper with
 * r15=S and the result/failure already recorded in the slot). */
static __attribute__((used)) void worker_cleanup(Slot* slot){
    if(slot->print_held){
        slot->print_held = 0;
        CB->release_srw(&S->print_lock);
    }
    if(slot->io_held){
        slot->io_held = 0;
        CB->release_srw(&S->io_lock);
    }
    u64 result = TAG_NIL, error = 0;
    if(slot->failed){
        error = make_cstr(slot->fail_kind == 2
            ? "cancelled" : "worker_error: runtime error");
    }else{
        const char* err = 0;
        if(!thread_copy(slot->result, &result, &err))
            error = make_cstr(err);
    }
    if(S->tls_index_plus1)
        CB->tls_set((u32)(S->tls_index_plus1 - 1), 0);
    lock();
    slot->result = result;
    slot->error = error;
    slot->done = 1;
    S->active--;
    if(slot->cancel && S->cancel_pending > 0) S->cancel_pending--;
    broadcast();
    unlock();
}

/* ---- builtins ---- */
static u64 try_spawn(u64 fn, u64 arg){
    if(tag_of(fn) != 0x7fff) return err_result("invalid_thread_fn");
    u64* seg = raw_ptr(fn);
    if(!is_num(seg[3]) || as_num(seg[3]) != 1.0)
        return err_result("invalid_thread_fn");
    const char* err = 0;
    u64 env_copy, arg_copy;
    if(!thread_copy(seg[4], &env_copy, &err)) return err_result(err);
    if(!thread_copy(arg, &arg_copy, &err)) return err_result(err);
    /* Fn object copy: list segment [used=3][next][id,arity,env]. */
    u64* fseg = (u64*)CB->alloc(LIST_SEG_BYTES);
    fseg[-1] |= LIST_FLAG | FN_FLAG;
    fseg[0]=3; fseg[1]=TAG_NIL;
    fseg[2]=seg[2]; fseg[3]=seg[3]; fseg[4]=env_copy;
    fseg[2+128]=(u64)fseg; fseg[2+128+1]=3;
    u64 fn_copy = TAG_FN | (u64)fseg;
    lock();
    Slot* slot = 0;
    for(int i=0;i<THREAD_MAX;i++)
        if(!S->slots[i].used){ slot = &S->slots[i]; break; }
    if(!slot || S->active >= THREAD_MAX){
        unlock();
        return err_result("thread_limit");
    }
    mzero(slot, sizeof(*slot));
    slot->used = 1;
    slot->id = (u64)S->next_thread_id++;
    slot->fn = fn_copy;
    slot->arg = arg_copy;
    slot->result = TAG_NIL;
    slot->state = (u64)S;
    S->active++;
    S->pending++;
    u32 tid = 0;
    void* handle = CB->create_thread(0, THREAD_STACK_BYTES,
                                     CB->worker_entry, slot,
                                     0x00010000u, &tid);
    i64 id = (i64)slot->id;
    if(!handle){
        slot->used = 0;
        S->active--;
        S->pending--;
        unlock();
        return err_result("thread_spawn_failed");
    }
    slot->handle = (u64)handle;
    slot->tid = tid;
    unlock();
    return ok_result(num_v((double)id));
}

static u64 try_join(u64 handle_v, u64 timeout_v){
    i64 id, timeout_ms;
    if(!handle_value(handle_v, &id)) return err_result("invalid_thread");
    if(!timeout_value(timeout_v, &timeout_ms))
        return err_result("invalid_timeout");
    u64 deadline = timeout_ms < 0 ? 0
        : CB->tick64() + (u64)timeout_ms;
    Slot* self = current_slot();
    lock();
    Slot* slot = find_thread(id);
    if(!slot){ unlock(); return err_result("unknown_thread"); }
    if(self && self == slot){
        unlock();
        return err_result("thread_join_self");
    }
    while(!slot->done){
        if(!wait_until(deadline)){
            unlock();
            return err_result("timeout");
        }
        slot = find_thread(id);
        if(!slot){ /* joined by another thread while we waited */
            unlock();
            return err_result("unknown_thread");
        }
    }
    u64 result = slot->result, error = slot->error;
    void* handle = (void*)slot->handle;
    slot->used = 0; slot->done = 0;
    slot->fn = TAG_NIL; slot->arg = TAG_NIL; slot->result = TAG_NIL;
    S->pending--;
    broadcast();
    unlock();
    if(handle){
        CB->wait_single(handle, 0xFFFFFFFFu);
        CB->close_handle(handle);
    }
    if(error) return result_map(0, TAG_NIL, error);
    return ok_result(result);
}

static u64 try_cancel(u64 handle_v){
    i64 id;
    if(!handle_value(handle_v, &id)) return err_result("invalid_thread");
    lock();
    Slot* slot = find_thread(id);
    if(!slot){ unlock(); return err_result("unknown_thread"); }
    if(!slot->cancel){
        slot->cancel = 1;
        if(!slot->done) S->cancel_pending++;
    }
    unlock();
    return ok_result(TAG_NIL);
}

static u64 try_channel(u64 capacity_v){
    if(!is_num(capacity_v) || !is_int_d(as_num(capacity_v)) ||
       as_num(capacity_v) < 1 || as_num(capacity_v) > 1024)
        return err_result("invalid_channel_capacity");
    u64 cap = (u64)as_num(capacity_v);
    u64* queue = (u64*)heap_alloc(cap * 8, 1);
    if(!queue) return err_result("channel_limit");
    lock();
    Channel* slot = 0;
    for(int i=0;i<CHANNEL_MAX;i++)
        if(!S->channels[i].used){ slot = &S->channels[i]; break; }
    if(!slot){
        unlock();
        heap_free(queue);
        return err_result("channel_limit");
    }
    mzero(slot, sizeof(*slot));
    slot->used = 1; slot->cap = cap; slot->queue = queue;
    slot->id = (u64)S->next_channel_id++;
    S->pending++;
    i64 id = (i64)slot->id;
    unlock();
    return ok_result(num_v((double)id));
}

static u64 try_send(u64 channel_v, u64 value, u64 timeout_v){
    i64 id, timeout_ms;
    if(!handle_value(channel_v, &id))
        return err_result("invalid_channel");
    if(!timeout_value(timeout_v, &timeout_ms))
        return err_result("invalid_timeout");
    const char* err = 0;
    u64 copy;
    if(!thread_copy(value, &copy, &err)) return err_result(err);
    u64 deadline = timeout_ms < 0 ? 0
        : CB->tick64() + (u64)timeout_ms;
    lock();
    for(;;){
        Channel* slot = find_channel(id);
        if(!slot){ unlock(); return err_result("unknown_channel"); }
        if(slot->closed){ unlock(); return err_result("channel_closed"); }
        if(slot->count < slot->cap){
            slot->queue[(slot->head + slot->count) % slot->cap] = copy;
            slot->count++;
            broadcast();
            unlock();
            return ok_result(TAG_NIL);
        }
        if(!wait_until(deadline)){
            unlock();
            return err_result("timeout");
        }
    }
}

static u64 try_recv(u64 channel_v, u64 timeout_v){
    i64 id, timeout_ms;
    if(!handle_value(channel_v, &id))
        return err_result("invalid_channel");
    if(!timeout_value(timeout_v, &timeout_ms))
        return err_result("invalid_timeout");
    u64 deadline = timeout_ms < 0 ? 0
        : CB->tick64() + (u64)timeout_ms;
    lock();
    for(;;){
        Channel* slot = find_channel(id);
        if(!slot){ unlock(); return err_result("unknown_channel"); }
        if(slot->count > 0){
            u64 value = slot->queue[slot->head];
            slot->head = (slot->head + 1) % slot->cap;
            slot->count--;
            broadcast();
            unlock();
            return ok_result(value);
        }
        if(slot->closed){ unlock(); return err_result("channel_closed"); }
        if(!wait_until(deadline)){
            unlock();
            return err_result("timeout");
        }
    }
}

static u64 try_close(u64 channel_v){
    i64 id;
    if(!handle_value(channel_v, &id))
        return err_result("invalid_channel");
    lock();
    Channel* slot = find_channel(id);
    if(!slot){ unlock(); return err_result("unknown_channel"); }
    slot->closed = 1; /* idempotent; queued values still drain */
    broadcast();
    unlock();
    return ok_result(TAG_NIL);
}

/* Main returning waits for workers, then reaps unjoined threads
 * and channel queues (General n3g_thread_shutdown). */
static u64 shutdown(void){
    lock();
    while(S->active > 0) wait_until(0);
    void* handles[THREAD_MAX];
    int n = 0;
    for(int i=0;i<THREAD_MAX;i++){
        if(!S->slots[i].used) continue;
        handles[n++] = (void*)S->slots[i].handle;
        S->slots[i].used = 0;
        S->pending--;
    }
    for(int i=0;i<CHANNEL_MAX;i++){
        if(!S->channels[i].used) continue;
        heap_free(S->channels[i].queue);
        S->channels[i].queue = 0;
        S->channels[i].used = 0;
        S->pending--;
    }
    unlock();
    for(int i=0;i<n;i++)
        if(handles[i]){
            CB->wait_single(handles[i], 0xFFFFFFFFu);
            CB->close_handle(handles[i]);
        }
    return TAG_NIL;
}

enum { OP_SPAWN, OP_JOIN, OP_CANCEL, OP_CHANNEL, OP_SEND, OP_RECV,
       OP_CLOSE, OP_SHUTDOWN, OP_GUARD_WORKER, OP_GUARD_ACTIVE,
       OP_WORKER_BOOL, OP_PRINT_LOCK, OP_PRINT_UNLOCK, OP_IO_LOCK,
       OP_IO_UNLOCK };

static __attribute__((used)) u64 thread_impl(State* state,
        const Callbacks* cb, i64 op, u64 a, u64 b, u64 c, u64 d){
    (void)state; (void)d;
    if(!S->cb_ready){
        mcopy(&S->cb, cb, sizeof(Callbacks));
        S->next_thread_id = 1;
        S->next_channel_id = 1;
        u32 tls = CB->tls_alloc();
        if(tls != 0xFFFFFFFFu) S->tls_index_plus1 = (u64)tls + 1;
        S->cb_ready = 1;
    }
    switch(op){
    case OP_SPAWN: return try_spawn(a, b);
    case OP_JOIN: return try_join(a, b);
    case OP_CANCEL: return try_cancel(a);
    case OP_CHANNEL: return try_channel(a);
    case OP_SEND: return try_send(a, b, c);
    case OP_RECV: return try_recv(a, b);
    case OP_CLOSE: return try_close(a);
    case OP_SHUTDOWN: return shutdown();
    case OP_GUARD_WORKER:
        return current_slot() ? err_result("thread_unsafe_builtin")
                              : TAG_NIL;
    case OP_GUARD_ACTIVE:
        return (current_slot() || S->active > 0)
            ? err_result("thread_unsafe_builtin") : TAG_NIL;
    case OP_WORKER_BOOL:
        return TAG_BOOL | (current_slot() ? 1u : 0u);
    case OP_PRINT_LOCK: {
        CB->acquire_srw(&S->print_lock);
        Slot* self = current_slot();
        if(self) self->print_held = 1;
        return TAG_NIL;
    }
    case OP_PRINT_UNLOCK: {
        Slot* self = current_slot();
        if(self) self->print_held = 0;
        CB->release_srw(&S->print_lock);
        return TAG_NIL;
    }
    case OP_IO_LOCK: {
        CB->acquire_srw(&S->io_lock);
        Slot* self = current_slot();
        if(self) self->io_held = 1;
        return TAG_NIL;
    }
    case OP_IO_UNLOCK: {
        Slot* self = current_slot();
        if(self) self->io_held = 0;
        CB->release_srw(&S->io_lock);
        return TAG_NIL;
    }
    default: return err_result("invalid_op");
    }
}

/* Naked Win64 entry wrapper: GC-frame shape, like the pack blob. */
__attribute__((naked, used, section(".text.n90_entry")))
u64 MS n90_entry(State*, const Callbacks*, i64, u64, u64, u64, u64){
    __asm__ volatile(
        "push %%rbx\n\t"
        "push %%rdi\n\t"
        "push %%rsi\n\t"
        "push %%r12\n\t"
        "push %%r13\n\t"
        "push %%r14\n\t"
        "push %%r15\n\t"
        "push %%rbp\n\t"
        "mov %%rsp,%%rbp\n\t"
        "sub $40,%%rsp\n\t"
        "mov 104(%%rbp),%%r10\n\t"  /* b */
        "mov 112(%%rbp),%%r11\n\t"  /* c */
        "mov 120(%%rbp),%%rax\n\t"  /* d */
        "mov %%rax,(%%rsp)\n\t"     /* SysV 7th arg */
        "mov %%rcx,%%r15\n\t"       /* S = state */
        "mov %%rdx,%%rsi\n\t"       /* cb */
        "mov %%rcx,%%rdi\n\t"       /* state */
        "mov %%r8,%%rdx\n\t"        /* op */
        "mov %%r9,%%rcx\n\t"        /* a */
        "mov %%r10,%%r8\n\t"        /* b */
        "mov %%r11,%%r9\n\t"        /* c */
        "call thread_impl\n\t"
        "lea (%%rbp),%%rsp\n\t"
        "pop %%rbp\n\t"
        "pop %%r15\n\t"
        "pop %%r14\n\t"
        "pop %%r13\n\t"
        "pop %%r12\n\t"
        "pop %%rsi\n\t"
        "pop %%rdi\n\t"
        "pop %%rbx\n\t"
        "ret\n\t"
        ::: "memory");
}

/* Naked CreateThread start routine: rcx = slot. Records the
 * failure landing pad + TLS slot, calls __fn_dispatch1(fn, arg)
 * with the NOD3 stack-argument convention (arguments pushed
 * left to right, so arg is topmost and fn sits above it, exactly
 * like an IR call to __fn_dispatch1), then cleanup.
 * Slot offsets: cancel 16, fail_kind 32, fn 80, arg 88,
 * result 96, jmp_rsp 112, jmp_rip 120, state 128.
 * State offsets: tls_index_plus1 24, cb 88, tls_set cb+120,
 * dispatch cb+128. */
__attribute__((naked, used, section(".text.n90_worker")))
u32 MS n90_worker(Slot*){
    __asm__ volatile(
        "push %%rbx\n\t"
        "push %%rdi\n\t"
        "push %%rsi\n\t"
        "push %%r12\n\t"
        "push %%r13\n\t"
        "push %%r14\n\t"
        "push %%r15\n\t"
        "push %%rbp\n\t"
        "mov %%rsp,%%rbp\n\t"
        "sub $40,%%rsp\n\t"
        "mov %%rcx,%%rbx\n\t"            /* rbx = slot */
        "mov 128(%%rbx),%%r15\n\t"       /* S = slot->state */
        "mov %%rsp,112(%%rbx)\n\t"       /* jmp_rsp */
        "lea 1f(%%rip),%%rax\n\t"
        "mov %%rax,120(%%rbx)\n\t"       /* jmp_rip = fail landing */
        /* TlsSetValue(tls_index, slot) */
        "mov 24(%%r15),%%rcx\n\t"
        "test %%rcx,%%rcx\n\t"
        "jz 2f\n\t"
        "dec %%rcx\n\t"
        "mov %%rbx,%%rdx\n\t"
        "sub $32,%%rsp\n\t"
        "call *208(%%r15)\n\t"           /* cb.tls_set at 88+120 */
        "add $32,%%rsp\n\t"
        "2:\n\t"
        /* dispatch(fn, arg): push fn, then arg */
        "push 80(%%rbx)\n\t"
        "push 88(%%rbx)\n\t"
        "call *216(%%r15)\n\t"           /* cb.dispatch at 88+128 */
        "add $16,%%rsp\n\t"
        "mov %%rax,96(%%rbx)\n\t"        /* slot->result */
        "jmp 3f\n\t"
        "1:\n\t"                          /* failure landing: rax=slot,
                                            rsp=jmp_rsp (fail target) */
        "mov %%rax,%%rbx\n\t"
        "mov 128(%%rbx),%%r15\n\t"
        "3:\n\t"
        "mov %%rbx,%%rdi\n\t"            /* SysV arg: slot */
        "call worker_cleanup\n\t"
        "lea 40(%%rsp),%%rsp\n\t"
        "pop %%rbp\n\t"
        "pop %%r15\n\t"
        "pop %%r14\n\t"
        "pop %%r13\n\t"
        "pop %%r12\n\t"
        "pop %%rsi\n\t"
        "pop %%rdi\n\t"
        "pop %%rbx\n\t"
        "xor %%eax,%%eax\n\t"
        "ret\n\t"
        ::: "memory");
}
