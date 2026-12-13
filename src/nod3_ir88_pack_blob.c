/* Fronte C: freestanding PE64 pack blob (try_arr_* + try_sqlite_*).
 *
 * Reference source for the embedded machine-code blob in
 * nod3_ir88_pack_blob.h (regenerate with
 * tests/parity/gen_ir88_pack_blob.py; do not edit bytes by hand).
 * Same pattern as the decimal15/args blobs: the PRODUCED executable
 * has no C runtime and no new dependency; this code is compiled
 * once, position-independent, with no relocations, and emitted into
 * .text only when a program uses a pack builtin.
 *
 * Semantics are exactly include/nod3_pack_array.h and
 * include/nod3_pack_sqlite.h (the General implementations):
 * same validation order, same error strings, same caps, same
 * fixed-order reductions. Differences are only where the native
 * runtime already differs: managed allocation failure / list cap
 * fail closed (exit 2 via the emitter failure path) instead of
 * growing without bound, and exp/tanh use x87 (last-ulp class,
 * TARGETS divergence 8) instead of the platform libm.
 *
 * ABI: entry is Win64 ms_abi:
 *   u64 n88_entry(state, callbacks, op, a, b, c, d)
 * state is the zeroed 8192-byte .data block (F88_STATE); callbacks
 * is a stack struct filled by the emitter glue:
 *   [0] managed alloc(size)->payload ptr (n44_allocate wrapper;
 *       budget-checked, GC-linked, zeroed; never returns NULL)
 *   [1] GetProcessHeap [2] HeapAlloc [3] HeapFree
 *   [4] LoadLibraryExA [5] GetProcAddress [6] GetSystemDirectoryA
 * a..d are NaN-boxed tagged values. Return is a tagged result map
 * (or tagged bool for try_sqlite_available), or 0 for a wrong-type
 * string argument, which the glue turns into the same runtime
 * error exit 2 General raises via n3g_string.
 *
 * Tagged layout (nod3_ir43_tagged_core.h): finite f64 numbers;
 * bool 0x7ff9.., nil 0x7ffa.., str 0x7ffb|ptr, list 0x7ffc|ptr,
 * map 0x7ffd|ptr. String payload [len][bytes]. List segment
 * [used][tagged_next][128 cells][tail][total]. Map root segment
 * [used][tagged_next][32 triples key/value/next][tail][total]
 * [256 bucket heads]; DJB2 & 255, exact bytewise key equality.
 *
 * Unwind: the naked entry wrapper pushes RBX,RDI,RSI,R12-R15,RBP
 * and sets RBP=RSP, exactly the GC frame shape the emitter already
 * describes (N75_GC_FRAME); the whole blob range carries that one
 * record. The implementation is compiled -ffixed-rbp so RBP still
 * points at the wrapper frame from any depth inside the blob, and
 * the unwinder restores the saved nonvolatiles from there.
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
#define LO48     0x0000ffffffffffffull
#define LIST_FLAG 0x4000000000000000ull
#define MAP_FLAG  0x2000000000000000ull
#define LIST_SEG_BYTES (16 + 128*8 + 16)
#define MAP_SEG_BYTES  (16 + 32*24 + 16)
#define MAP_ROOT_BYTES (MAP_SEG_BYTES + 256*8)

typedef struct {
    void* (MS *alloc)(u64 size);
    void* (MS *get_heap)(void);
    void* (MS *heap_alloc)(void*, u32, u64);
    int   (MS *heap_free)(void*, u32, void*);
    void* (MS *load_lib)(const char*, void*, u32);
    void* (MS *get_proc)(void*, const char*);
    u32   (MS *get_sysdir)(char*, u32);
} Callbacks;

typedef struct { u64 used, gen; i64 rows, cols; double* data; } Arr;
typedef struct {
    void* db; u64 gen, used; void* cached_stmt; char* cached_sql;
} SqlConn;
typedef struct {
    Arr arr[64];              /* 2560 */
    u64 live_elems;
    i64 sqlite_loaded;        /* 0 untried, 1 ready, -1 unavailable */
    void* api[32];
    SqlConn conn[16];         /* 640 */
    char scratch[512];
    const Callbacks* cb;      /* per-call, set by pack_impl */
} State;
_Static_assert(sizeof(State) <= 8192, "pack state exceeds .data block");

/* No writable globals: the blob lives in RX .text. S is pinned
 * to r15 (wrapper loads it, -ffixed-r15 keeps it), CB hangs off
 * the state block. */
register State* S __asm__("r15");
#define CB (S->cb)

/* ---- tiny libc ---- */
INLINE u64 slen(const char* s){ u64 n=0; while(s[n]) n++; return n; }
INLINE int seq(const char* a, const char* b){
    u64 i=0; while(a[i] && a[i]==b[i]) i++; return a[i]==b[i];
}
INLINE int sstart(const char* a, const char* pre){
    u64 i=0; while(pre[i]){ if(a[i]!=pre[i]) return 0; i++; } return 1;
}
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
INLINE double dabs(double d){
    u64 u; __builtin_memcpy(&u,&d,8); u &= 0x7fffffffffffffffull;
    double r; __builtin_memcpy(&r,&u,8); return r;
}
INLINE int is_int_d(double d){
    if(!is_finite_d(d)) return 0;
    if(d > 9007199254740991.0 || d < -9007199254740991.0) return 1;
    return (double)(i64)d == d;
}
INLINE double dsqrt(double d){
    double r; __asm__("sqrtsd %1,%0" : "=x"(r) : "x"(d)); return r;
}
/* exp via x87 (same approach as the native math builtins). */
INLINE double dexp(double x){
    if(x > 709.782712893384) { u64 u=0x7ff0000000000000ull;
        double r; __builtin_memcpy(&r,&u,8); return r; }
    if(x < -745.1332191019411) return 0.0;
    double r;
    __asm__ volatile(
        "fldl2e\n\t"
        "fmulp %%st,%%st(1)\n\t"      /* y = x*log2(e) */
        "fld %%st(0)\n\t"
        "frndint\n\t"                  /* n = round(y) */
        "fsubr %%st,%%st(1)\n\t"       /* st1 = y-n, st0 = n */
        "fxch %%st(1)\n\t"             /* st0 = y-n, st1 = n */
        "f2xm1\n\t"
        "fld1\n\t"
        "faddp %%st,%%st(1)\n\t"       /* 2^(y-n) */
        "fscale\n\t"                   /* * 2^n */
        "fstp %%st(1)\n\t"
        : "=t"(r) : "0"(x));
    return r;
}
INLINE double dtanh(double x){
    if(x > 19.0) return 1.0;
    if(x < -19.0) return -1.0;
    double e = dexp(2.0*x);
    return (e-1.0)/(e+1.0);
}

/* ---- tagged helpers ---- */
INLINE u64 tag_of(u64 v){ return v >> 48; }
INLINE int is_num(u64 v){ return ((v>>52)&0x7ff)!=0x7ff; }
INLINE double as_num(u64 v){ double d; __builtin_memcpy(&d,&v,8); return d; }
INLINE u64 num_v(double d){ u64 u; __builtin_memcpy(&u,&d,8); return u; }
INLINE int is_str(u64 v){ return tag_of(v)==0x7ffb; }
INLINE int is_list(u64 v){ return tag_of(v)==0x7ffc; }
INLINE u64* raw_ptr(u64 v){ return (u64*)(v & LO48); }
INLINE u64 str_len(u64 v){ return raw_ptr(v)[0]; }
INLINE const char* str_bytes(u64 v){ return (const char*)(raw_ptr(v)+1); }

INLINE void* heap_alloc(u64 n, int zero){
    if(n==0) n=1;
    return CB->heap_alloc(CB->get_heap(), zero?8u:0u, n);
}
INLINE void heap_free(void* p){ if(p) CB->heap_free(CB->get_heap(),0,p); }

/* Managed string from bytes (not NUL-terminated input). */
static u64 make_str(const char* bytes, u64 n){
    u64* p = (u64*)CB->alloc(8+n);
    p[0]=n;
    mcopy(p+1, bytes, n);
    return TAG_STR | (u64)p;
}
static u64 make_cstr(const char* s){ return make_str(s, slen(s)); }

/* List: replicate n45 segment layout/push. Returns 0 past the
 * native 1,000,000 element cap (defined failure for the caller). */
static u64 list_new(void){
    u64* seg = (u64*)CB->alloc(LIST_SEG_BYTES);
    seg[-1] |= LIST_FLAG;
    seg[0]=0; seg[1]=0;
    seg[2+128]= (u64)seg;      /* tail cache */
    seg[2+128+1]=0;            /* total */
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
INLINE u64 list_len(u64 list){ return raw_ptr(list)[2+128+1]; }
/* Iterate cells in order; cb returns 0 to stop. */
typedef int (*CellFn)(void* ctx, u64 value, u64 index);
static void list_each(u64 list, CellFn fn, void* ctx){
    u64* seg = raw_ptr(list); u64 idx=0;
    while(seg){
        for(u64 i=0;i<seg[0];i++){
            if(!fn(ctx, seg[2+i], idx)) return;
            idx++;
        }
        seg = seg[1] ? raw_ptr(seg[1]) : 0;
    }
}
typedef struct { u64* seg; u64 i; } ListIter;
INLINE void list_iter_init(ListIter* it, u64 list){
    it->seg=raw_ptr(list); it->i=0;
}
INLINE int list_iter_next(ListIter* it, u64* out){
    while(it->seg && it->i>=it->seg[0]){
        it->seg = it->seg[1] ? raw_ptr(it->seg[1]) : 0; it->i=0;
    }
    if(!it->seg) return 0;
    *out=it->seg[2+it->i++]; return 1;
}
static u64 list_get(u64 list, u64 index){
    u64* seg = raw_ptr(list);
    while(seg){
        if(index < seg[0]) return seg[2+index];
        index -= seg[0];
        seg = seg[1] ? raw_ptr(seg[1]) : 0;
    }
    return TAG_NIL;
}

/* Map: replicate n51 hash-map layout/set. */
static u64 map_new(void){
    u64* seg = (u64*)CB->alloc(MAP_ROOT_BYTES);
    seg[-1] |= MAP_FLAG;
    seg[0]=0; seg[1]=0;
    seg[2+32*3] = (u64)seg;    /* tail */
    seg[2+32*3+1] = 0;         /* total */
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

/* ================= array pack ================= */
#define ARR_MAX 64
#define ARR_MAX_ELEMS 4194304ull
#define ARR_MAX_TOTAL 8388608ull
#define ARR_MAX_DIM 4194304
#define REDUCE_BLOCK 16384ull
#define ELEM_BLOCK 65536ull

static int arr_int(u64 v, i64 lo, i64 hi, i64* out){
    if(!is_num(v)) return 0;
    double d = as_num(v);
    if(!is_int_d(d) || d < (double)lo || d > (double)hi) return 0;
    *out = (i64)d; return 1;
}
static Arr* arr_slot(u64 v){
    i64 handle;
    if(!arr_int(v, 1, 100000000, &handle)) return 0;
    i64 slot = (handle-1) % ARR_MAX;
    u64 gen = (u64)((handle-1) / ARR_MAX);
    Arr* a = &S->arr[slot];
    if(!a->used || a->gen != gen) return 0;
    return a;
}
static i64 arr_new(i64 rows, i64 cols, const char** error){
    if(rows<1 || cols<1 || rows>ARR_MAX_DIM || cols>ARR_MAX_DIM){
        *error="invalid_shape"; return 0;
    }
    u64 n = (u64)rows * (u64)cols;
    if(n > ARR_MAX_ELEMS){ *error="array_too_large"; return 0; }
    if(S->live_elems + n > ARR_MAX_TOTAL){
        *error="array_memory_budget"; return 0;
    }
    i64 slot=-1;
    for(i64 i=0;i<ARR_MAX;i++) if(!S->arr[i].used){ slot=i; break; }
    if(slot<0){ *error="too_many_arrays"; return 0; }
    double* data = (double*)heap_alloc(n*8, 0);
    if(!data){ *error="out_of_memory"; return 0; }
    Arr* a=&S->arr[slot];
    a->used=1; a->rows=rows; a->cols=cols; a->data=data;
    S->live_elems += n;
    return (i64)(a->gen*ARR_MAX + (u64)slot + 1);
}
static void arr_release(Arr* a){
    S->live_elems -= (u64)a->rows * (u64)a->cols;
    heap_free(a->data); a->data=0; a->used=0; a->gen++;
}
static int finite_bad(const double* o, u64 n){
    for(u64 i=0;i<n;i++) if(!is_finite_d(o[i])) return 1;
    return 0;
}
static int arr_finish(Arr* a){
    if(finite_bad(a->data, (u64)a->rows*(u64)a->cols)){
        arr_release(a); return 0;
    }
    return 1;
}
/* Fixed-order reductions: 8 lanes, tail into lane 0, fixed tree;
 * REDUCE_BLOCK partials combined in block order (pack semantics). */
#define LANE_COMBINE return ((l0+l1)+(l2+l3))+((l4+l5)+(l6+l7))
static double k_sum(const double* a, u64 n){
    double l0=0,l1=0,l2=0,l3=0,l4=0,l5=0,l6=0,l7=0; u64 i=0;
    for(;i+8<=n;i+=8){ l0+=a[i];l1+=a[i+1];l2+=a[i+2];l3+=a[i+3];
                       l4+=a[i+4];l5+=a[i+5];l6+=a[i+6];l7+=a[i+7]; }
    for(;i<n;i++) l0+=a[i];
    LANE_COMBINE;
}
static double k_dot(const double* a, const double* b, u64 n){
    double l0=0,l1=0,l2=0,l3=0,l4=0,l5=0,l6=0,l7=0; u64 i=0;
    for(;i+8<=n;i+=8){ l0+=a[i]*b[i];l1+=a[i+1]*b[i+1];
        l2+=a[i+2]*b[i+2];l3+=a[i+3]*b[i+3];l4+=a[i+4]*b[i+4];
        l5+=a[i+5]*b[i+5];l6+=a[i+6]*b[i+6];l7+=a[i+7]*b[i+7]; }
    for(;i<n;i++) l0+=a[i]*b[i];
    LANE_COMBINE;
}
static double k_sumsq(const double* a, u64 n){
    double l0=0,l1=0,l2=0,l3=0,l4=0,l5=0,l6=0,l7=0; u64 i=0;
    for(;i+8<=n;i+=8){ l0+=a[i]*a[i];l1+=a[i+1]*a[i+1];
        l2+=a[i+2]*a[i+2];l3+=a[i+3]*a[i+3];l4+=a[i+4]*a[i+4];
        l5+=a[i+5]*a[i+5];l6+=a[i+6]*a[i+6];l7+=a[i+7]*a[i+7]; }
    for(;i<n;i++) l0+=a[i]*a[i];
    LANE_COMBINE;
}
static double k_var(const double* a, u64 n, double mean){
    double l0=0,l1=0,l2=0,l3=0,l4=0,l5=0,l6=0,l7=0; u64 i=0;
    for(;i+8<=n;i+=8){
        double d0=a[i]-mean,d1=a[i+1]-mean,d2=a[i+2]-mean,
               d3=a[i+3]-mean,d4=a[i+4]-mean,d5=a[i+5]-mean,
               d6=a[i+6]-mean,d7=a[i+7]-mean;
        l0+=d0*d0;l1+=d1*d1;l2+=d2*d2;l3+=d3*d3;
        l4+=d4*d4;l5+=d5*d5;l6+=d6*d6;l7+=d7*d7;
    }
    for(;i<n;i++){ double d=a[i]-mean; l0+=d*d; }
    LANE_COMBINE;
}
static double arr_reduce(const double* a, const double* b, u64 n,
                         int mode, double mean){
    double total=0;
    for(u64 lo=0; lo<n; lo+=REDUCE_BLOCK){
        u64 cnt = n-lo < REDUCE_BLOCK ? n-lo : REDUCE_BLOCK;
        double part;
        if(b) part = k_dot(a+lo, b+lo, cnt);
        else if(mode==2) part = k_sumsq(a+lo, cnt);
        else if(mode==3) part = k_var(a+lo, cnt, mean);
        else part = k_sum(a+lo, cnt);
        total += part;
    }
    return total;
}

struct CreateCtx { double* o; int bad; };
static int create_cell(void* ctx, u64 v, u64 idx){
    struct CreateCtx* c=(struct CreateCtx*)ctx;
    c->o[idx]=as_num(v); return 1;
}

static u64 try_arr_create(u64 rows_v, u64 cols_v, u64 data_v){
    i64 rows, cols;
    if(!arr_int(rows_v,1,ARR_MAX_DIM,&rows) ||
       !arr_int(cols_v,1,ARR_MAX_DIM,&cols))
        return err_result("invalid_shape");
    u64 n = (u64)rows * (u64)cols;
    int mode; double fill=0; i64 seq_mul=0, seq_add=0, seq_mod=0;
    if(is_list(data_v)){
        if(list_len(data_v) != n) return err_result("invalid_data");
        if(n>0 && is_str(list_get(data_v,0))){
            if(cols!=1) return err_result("invalid_data");
            ListIter it; list_iter_init(&it,data_v); u64 e;
            while(list_iter_next(&it,&e))
                if(!is_str(e)) return err_result("invalid_data");
            mode=4;
        }else{
            ListIter it; list_iter_init(&it,data_v); u64 e;
            while(list_iter_next(&it,&e))
                if(!is_num(e)) return err_result("invalid_data");
            mode=0;
        }
    }else if(is_num(data_v)){
        fill=as_num(data_v); mode=1;
    }else if(is_str(data_v)){
        const char* s=str_bytes(data_v); u64 sn=str_len(data_v);
        if(sn==7 && s[0]=='p'&&s[1]=='a'&&s[2]=='t'&&s[3]=='t'&&
           s[4]=='e'&&s[5]=='r'&&s[6]=='n'){
            mode=2;
        }else if(sn>=4 && s[0]=='s'&&s[1]=='e'&&s[2]=='q'&&s[3]==':'){
            u64 q=4; i64 vals[3];
            for(int k=0;k<3;k++){
                if(q>=sn || s[q]<'0' || s[q]>'9')
                    return err_result("invalid_data");
                i64 v=0;
                while(q<sn && s[q]>='0' && s[q]<='9'){
                    v=v*10+(s[q]-'0');
                    if(v>1000000000) return err_result("invalid_data");
                    q++;
                }
                vals[k]=v;
                if(k<2){
                    if(q>=sn || s[q]!=':')
                        return err_result("invalid_data");
                    q++;
                }
            }
            if(q!=sn || vals[2]<1) return err_result("invalid_data");
            seq_mul=vals[0]; seq_add=vals[1]; seq_mod=vals[2]; mode=3;
        }else return err_result("invalid_data");
    }else return err_result("invalid_data");
    const char* error=0;
    i64 handle = arr_new(rows, cols, &error);
    if(!handle) return err_result(error);
    Arr* a = arr_slot(num_v((double)handle));
    if(mode==4){ /* dictionary encoding, first-appearance */
        u64 cap=16; while(cap < n*2) cap*=2;
        u64* hkeys=(u64*)heap_alloc(cap*8,1);
        i64* hcodes=(i64*)heap_alloc(cap*8,0);
        if(!hkeys || !hcodes){
            heap_free(hkeys); heap_free(hcodes); arr_release(a);
            return err_result("out_of_memory");
        }
        u64 dict=list_new(); i64 next_code=0;
        ListIter dit; list_iter_init(&dit,data_v);
        for(u64 i=0;i<n;i++){
            u64 label=TAG_NIL; list_iter_next(&dit,&label);
            const char* lb=str_bytes(label); u64 ln=str_len(label);
            u64 h=1469598103934665603ull;
            for(u64 j=0;j<ln;j++){ h^=(unsigned char)lb[j];
                                   h*=1099511628211ull; }
            u64 at=h&(cap-1);
            while(hkeys[at]){
                u64 k=hkeys[at];
                if(str_len(k)==ln){
                    const char* kb=str_bytes(k); int same=1;
                    for(u64 j=0;j<ln;j++) if(kb[j]!=lb[j]){same=0;break;}
                    if(same) break;
                }
                at=(at+1)&(cap-1);
            }
            if(!hkeys[at]){
                hkeys[at]=label; hcodes[at]=next_code++;
                if(!list_push(dict,label)){
                    heap_free(hkeys); heap_free(hcodes);
                    arr_release(a);
                    return err_result("out_of_memory");
                }
            }
            a->data[i]=(double)hcodes[at];
        }
        heap_free(hkeys); heap_free(hcodes);
        u64 value=map_new();
        map_set(value, make_cstr("codes"), num_v((double)handle));
        map_set(value, make_cstr("dict"), dict);
        return ok_result(value);
    }
    if(mode==0){
        struct CreateCtx ctx; ctx.o=a->data; ctx.bad=0;
        list_each(data_v, create_cell, &ctx);
    }else if(mode==1){
        for(u64 i=0;i<n;i++) a->data[i]=fill;
    }else if(mode==2){
        double pat[97];
        for(int k=0;k<97;k++) pat[k]=(double)k/97.0;
        for(u64 i=0;i<n;i++) a->data[i]=pat[i%97];
    }else{
        for(u64 i=0;i<n;i++)
            a->data[i]=(double)(((i64)i*seq_mul+seq_add)%seq_mod);
    }
    return ok_result(num_v((double)handle));
}

static int op_is(const char* s, u64 sn, const char* name){
    u64 n=slen(name);
    if(sn!=n) return 0;
    for(u64 i=0;i<n;i++) if(s[i]!=name[i]) return 0;
    return 1;
}

static u64 try_arr_op(u64 op_v, u64 a_v, u64 b_v, u64 scalar_v){
    if(!is_str(op_v)) return 0; /* General: n3g_string runtime error */
    const char* op=str_bytes(op_v); u64 opn=str_len(op_v);
    Arr* a=arr_slot(a_v);
    if(!a) return err_result("invalid_handle");
    int binary = op_is(op,opn,"add")||op_is(op,opn,"sub")||
        op_is(op,opn,"mul")||op_is(op,opn,"matmul")||
        op_is(op,opn,"add_row")||op_is(op,opn,"dot")||
        op_is(op,opn,"hstack")||op_is(op,opn,"join_groupby")||
        op_is(op,opn,"groupby_agg")||op_is(op,opn,"join_lookup");
    int unary = op_is(op,opn,"transpose")||op_is(op,opn,"scale")||
        op_is(op,opn,"shift")||op_is(op,opn,"relu")||
        op_is(op,opn,"sigmoid")||op_is(op,opn,"tanh")||
        op_is(op,opn,"softmax_rows")||op_is(op,opn,"zscore")||
        op_is(op,opn,"normalize_rows")||op_is(op,opn,"colsum")||
        op_is(op,opn,"rowsum");
    if(!binary && !unary) return err_result("invalid_op");
    Arr* b=0;
    if(binary){
        b=arr_slot(b_v);
        if(!b) return err_result("invalid_handle");
    }
    double scalar=0;
    if(op_is(op,opn,"scale")||op_is(op,opn,"shift")||
       op_is(op,opn,"join_groupby")||op_is(op,opn,"groupby_agg")){
        if(!is_num(scalar_v)) return err_result("invalid_scalar");
        scalar=as_num(scalar_v);
    }
    i64 orows, ocols;
    if(op_is(op,opn,"dot")){
        u64 na=(u64)a->rows*(u64)a->cols, nb=(u64)b->rows*(u64)b->cols;
        int a_vec=a->rows==1||a->cols==1, b_vec=b->rows==1||b->cols==1;
        if(!a_vec||!b_vec||na!=nb)
            return err_result("dimension_mismatch");
        orows=1; ocols=1;
    }else if(op_is(op,opn,"matmul")){
        if(a->cols!=b->rows) return err_result("dimension_mismatch");
        orows=a->rows; ocols=b->cols;
    }else if(binary && !op_is(op,opn,"add_row") &&
             !op_is(op,opn,"hstack") && !op_is(op,opn,"join_groupby") &&
             !op_is(op,opn,"groupby_agg") && !op_is(op,opn,"join_lookup")){
        if(a->rows!=b->rows||a->cols!=b->cols)
            return err_result("dimension_mismatch");
        orows=a->rows; ocols=a->cols;
    }else if(op_is(op,opn,"add_row")){
        if(b->rows!=1||b->cols!=a->cols)
            return err_result("dimension_mismatch");
        orows=a->rows; ocols=a->cols;
    }else if(op_is(op,opn,"hstack")){
        if(a->rows!=b->rows) return err_result("dimension_mismatch");
        orows=a->rows; ocols=a->cols+b->cols;
    }else if(op_is(op,opn,"join_groupby")||op_is(op,opn,"groupby_agg")){
        if(a->cols!=2||b->cols!=1)
            return err_result("dimension_mismatch");
        orows=b->rows; ocols=op_is(op,opn,"groupby_agg")?6:3;
    }else if(op_is(op,opn,"join_lookup")){
        if(a->cols!=1||b->cols!=2)
            return err_result("dimension_mismatch");
        orows=a->rows; ocols=1;
    }else if(op_is(op,opn,"transpose")){ orows=a->cols; ocols=a->rows; }
    else if(op_is(op,opn,"colsum")){ orows=1; ocols=a->cols; }
    else if(op_is(op,opn,"rowsum")){ orows=a->rows; ocols=1; }
    else{ orows=a->rows; ocols=a->cols; }
    const char* error=0;
    i64 handle=arr_new(orows, ocols, &error);
    if(!handle) return err_result(error);
    Arr* o=arr_slot(num_v((double)handle));
    u64 n=(u64)a->rows*(u64)a->cols;
    double* od=o->data; const double* ad=a->data;
    const double* bd=b?b->data:0;

    if(op_is(op,opn,"join_groupby")){
        for(i64 g=0;g<orows;g++){
            od[g*3]=(double)g; od[g*3+1]=0; od[g*3+2]=0;
        }
        for(i64 r=0;r<a->rows;r++){
            double key=ad[r*2], value=ad[r*2+1];
            if(!is_int_d(key)||key<0||key>=(double)b->rows){
                arr_release(o); return err_result("invalid_data");
            }
            if(value>=scalar){
                u64 g=(u64)key;
                od[g*3+1]+=1.0; od[g*3+2]+=value*bd[g];
            }
        }
        if(!arr_finish(o)) return err_result("non_finite_result");
        return ok_result(num_v((double)handle));
    }
    if(op_is(op,opn,"groupby_agg")){
        for(i64 g=0;g<orows;g++){
            double* row=od+g*6;
            row[0]=(double)g;row[1]=0;row[2]=0;row[3]=0;row[4]=0;row[5]=0;
        }
        for(i64 r=0;r<a->rows;r++){
            double key=ad[r*2], value=ad[r*2+1];
            if(!is_int_d(key)||key<0||key>=(double)b->rows){
                arr_release(o); return err_result("invalid_data");
            }
            if(value>=scalar){
                u64 g=(u64)key; double joined=value*bd[g];
                double* row=od+g*6;
                if(row[1]==0||joined<row[4]) row[4]=joined;
                if(row[1]==0||joined>row[5]) row[5]=joined;
                row[1]+=1.0; row[2]+=joined;
            }
        }
        for(i64 g=0;g<orows;g++){
            double* row=od+g*6;
            row[3]=row[1]>0?row[2]/row[1]:0;
        }
        if(!arr_finish(o)) return err_result("non_finite_result");
        return ok_result(num_v((double)handle));
    }
    if(op_is(op,opn,"join_lookup")){
        u64 cap=16; while(cap < (u64)b->rows*2) cap*=2;
        double* hkeys=(double*)heap_alloc(cap*8,0);
        double* hvals=(double*)heap_alloc(cap*8,0);
        unsigned char* hused=(unsigned char*)heap_alloc(cap,1);
        if(!hkeys||!hvals||!hused){
            heap_free(hkeys);heap_free(hvals);heap_free(hused);
            arr_release(o); return err_result("out_of_memory");
        }
        int bad=0;
        for(i64 r=0;r<b->rows && !bad;r++){
            double key=bd[r*2];
            if(!is_int_d(key)||key>9007199254740991.0||
               key<-9007199254740991.0){ bad=1; break; }
            i64 ik=(i64)key;
            u64 h=(u64)((u64)ik*11400714819323198485ull)>>(64-24);
            h&=(cap-1);
            while(hused[h]){
                if(hkeys[h]==key){ bad=1; break; }
                h=(h+1)&(cap-1);
            }
            if(bad) break;
            hused[h]=1; hkeys[h]=key; hvals[h]=bd[r*2+1];
        }
        if(!bad){
            for(i64 r=0;r<a->rows;r++){
                double key=ad[r];
                if(!is_int_d(key)||key>9007199254740991.0||
                   key<-9007199254740991.0){ bad=1; break; }
                i64 ik=(i64)key;
                u64 h=(u64)((u64)ik*11400714819323198485ull)>>(64-24);
                h&=(cap-1);
                while(hused[h] && hkeys[h]!=key) h=(h+1)&(cap-1);
                if(!hused[h]){ bad=1; break; }
                od[r]=hvals[h];
            }
        }
        heap_free(hkeys);heap_free(hvals);heap_free(hused);
        if(bad){ arr_release(o); return err_result("invalid_data"); }
        return ok_result(num_v((double)handle));
    }
    if(op_is(op,opn,"dot")){
        od[0]=arr_reduce(ad,bd,n,1,0);
        if(!is_finite_d(od[0])){
            arr_release(o); return err_result("non_finite_result");
        }
        return ok_result(num_v((double)handle));
    }
    if(op_is(op,opn,"colsum")){
        i64 rpb=(i64)(REDUCE_BLOCK/(u64)a->cols);
        if(rpb<1) rpb=1;
        u64 nblocks=((u64)a->rows+(u64)rpb-1)/(u64)rpb;
        while(nblocks*(u64)ocols>1048576 && rpb<a->rows){
            rpb*=2;
            nblocks=((u64)a->rows+(u64)rpb-1)/(u64)rpb;
        }
        double* partials=(double*)heap_alloc(nblocks*(u64)ocols*8,0);
        if(!partials){ arr_release(o); return err_result("out_of_memory"); }
        for(u64 blk=0;blk<nblocks;blk++){
            double* part=partials+blk*(u64)ocols;
            for(i64 c=0;c<ocols;c++) part[c]=0;
            i64 r0=(i64)blk*rpb, r1=r0+rpb;
            if(r1>a->rows) r1=a->rows;
            for(i64 r=r0;r<r1;r++){
                const double* row=ad+(u64)r*(u64)a->cols;
                for(i64 c=0;c<ocols;c++) part[c]+=row[c];
            }
        }
        for(i64 c=0;c<ocols;c++) od[c]=0;
        for(u64 blk=0;blk<nblocks;blk++){
            const double* pd=partials+blk*(u64)ocols;
            for(i64 c=0;c<ocols;c++) od[c]+=pd[c];
        }
        heap_free(partials);
        if(finite_bad(od,(u64)ocols)){
            arr_release(o); return err_result("non_finite_result");
        }
        return ok_result(num_v((double)handle));
    }
    int check_finite=1;
    if(op_is(op,opn,"add")){
        for(u64 i=0;i<n;i++) od[i]=ad[i]+bd[i];
    }else if(op_is(op,opn,"sub")){
        for(u64 i=0;i<n;i++) od[i]=ad[i]-bd[i];
    }else if(op_is(op,opn,"mul")){
        for(u64 i=0;i<n;i++) od[i]=ad[i]*bd[i];
    }else if(op_is(op,opn,"scale")){
        for(u64 i=0;i<n;i++) od[i]=ad[i]*scalar;
    }else if(op_is(op,opn,"shift")){
        for(u64 i=0;i<n;i++) od[i]=ad[i]+scalar;
    }else if(op_is(op,opn,"relu")){
        check_finite=0;
        for(u64 i=0;i<n;i++) od[i]=ad[i]>0?ad[i]:0;
    }else if(op_is(op,opn,"sigmoid")){
        check_finite=0;
        for(u64 i=0;i<n;i++){
            double x=ad[i];
            od[i]=x>=0?1.0/(1.0+dexp(-x)):dexp(x)/(1.0+dexp(x));
        }
    }else if(op_is(op,opn,"tanh")){
        check_finite=0;
        for(u64 i=0;i<n;i++) od[i]=dtanh(ad[i]);
    }else if(op_is(op,opn,"matmul")){
        for(i64 i=0;i<orows;i++){
            double* orow=od+(u64)i*(u64)ocols;
            for(i64 j=0;j<ocols;j++) orow[j]=0;
            const double* arow=ad+(u64)i*(u64)a->cols;
            for(i64 k=0;k<a->cols;k++){
                double s=arow[k];
                const double* brow=bd+(u64)k*(u64)ocols;
                for(i64 j=0;j<ocols;j++) orow[j]+=s*brow[j];
            }
        }
    }else if(op_is(op,opn,"add_row")){
        for(i64 r=0;r<a->rows;r++)
            for(i64 c=0;c<a->cols;c++)
                od[(u64)r*(u64)a->cols+c]=ad[(u64)r*(u64)a->cols+c]+bd[c];
    }else if(op_is(op,opn,"transpose")){
        check_finite=0;
        for(i64 r=0;r<a->rows;r++)
            for(i64 c=0;c<a->cols;c++)
                od[(u64)c*(u64)a->rows+r]=ad[(u64)r*(u64)a->cols+c];
    }else if(op_is(op,opn,"hstack")){
        check_finite=0;
        for(i64 r=0;r<a->rows;r++){
            mcopy(od+(u64)r*(u64)ocols, ad+(u64)r*(u64)a->cols,
                  (u64)a->cols*8);
            mcopy(od+(u64)r*(u64)ocols+a->cols,
                  bd+(u64)r*(u64)b->cols, (u64)b->cols*8);
        }
    }else if(op_is(op,opn,"rowsum")){
        for(i64 r=0;r<a->rows;r++)
            od[r]=k_sum(ad+(u64)r*(u64)a->cols,(u64)a->cols);
    }else if(op_is(op,opn,"softmax_rows")){
        check_finite=0;
        for(i64 r=0;r<a->rows;r++){
            const double* row=ad+(u64)r*(u64)a->cols;
            double* orow=od+(u64)r*(u64)ocols;
            double mx=row[0];
            for(i64 c=1;c<a->cols;c++) if(row[c]>mx) mx=row[c];
            double sum=0;
            for(i64 c=0;c<a->cols;c++){ orow[c]=dexp(row[c]-mx); sum+=orow[c]; }
            for(i64 c=0;c<a->cols;c++) orow[c]/=sum;
        }
    }else if(op_is(op,opn,"normalize_rows")){
        check_finite=0;
        for(i64 r=0;r<a->rows;r++){
            const double* row=ad+(u64)r*(u64)a->cols;
            double* orow=od+(u64)r*(u64)ocols;
            double norm=0;
            for(i64 c=0;c<a->cols;c++) norm+=row[c]*row[c];
            norm=dsqrt(norm);
            for(i64 c=0;c<a->cols;c++)
                orow[c]=norm>0?row[c]/norm:0;
        }
    }else if(op_is(op,opn,"zscore")){
        check_finite=0;
        for(i64 c=0;c<a->cols;c++){
            double mean=0;
            for(i64 r=0;r<a->rows;r++) mean+=ad[(u64)r*(u64)a->cols+c];
            mean/=(double)a->rows;
            double var=0;
            for(i64 r=0;r<a->rows;r++){
                double d=ad[(u64)r*(u64)a->cols+c]-mean; var+=d*d;
            }
            double sd=dsqrt(var/(double)a->rows);
            for(i64 r=0;r<a->rows;r++)
                od[(u64)r*(u64)a->cols+c]=
                    sd>0?(ad[(u64)r*(u64)a->cols+c]-mean)/sd:0;
        }
    }
    if(check_finite && finite_bad(od,(u64)orows*(u64)ocols)){
        arr_release(o); return err_result("non_finite_result");
    }
    return ok_result(num_v((double)handle));
}

static u64 try_arr_stats(u64 op_v, u64 a_v){
    if(!is_str(op_v)) return 0;
    const char* op=str_bytes(op_v); u64 opn=str_len(op_v);
    Arr* a=arr_slot(a_v);
    if(!a) return err_result("invalid_handle");
    u64 n=(u64)a->rows*(u64)a->cols;
    double result;
    if(op_is(op,opn,"sum")||op_is(op,opn,"mean")||op_is(op,opn,"std")){
        double sum=arr_reduce(a->data,0,n,0,0);
        if(op_is(op,opn,"sum")) result=sum;
        else if(op_is(op,opn,"mean")) result=sum/(double)n;
        else{
            double mean=sum/(double)n;
            double var=arr_reduce(a->data,0,n,3,mean);
            result=dsqrt(var/(double)n);
        }
    }else if(op_is(op,opn,"min")||op_is(op,opn,"max")){
        int want_max=op_is(op,opn,"max");
        result=a->data[0];
        for(u64 i=1;i<n;i++){
            double v=a->data[i];
            if(want_max ? v>result : v<result) result=v;
        }
    }else if(op_is(op,opn,"norm")){
        result=dsqrt(arr_reduce(a->data,0,n,2,0));
    }else return err_result("invalid_op");
    if(!is_finite_d(result)) return err_result("non_finite_result");
    return ok_result(num_v(result));
}
static u64 try_arr_shape(u64 a_v){
    Arr* a=arr_slot(a_v);
    if(!a) return err_result("invalid_handle");
    u64 v=map_new();
    map_set(v, make_cstr("rows"), num_v((double)a->rows));
    map_set(v, make_cstr("cols"), num_v((double)a->cols));
    map_set(v, make_cstr("elems"),
            num_v((double)((u64)a->rows*(u64)a->cols)));
    return ok_result(v);
}
static u64 try_arr_get(u64 a_v){
    Arr* a=arr_slot(a_v);
    if(!a) return err_result("invalid_handle");
    u64 out=list_new();
    for(i64 r=0;r<a->rows;r++){
        u64 row=list_new();
        for(i64 c=0;c<a->cols;c++)
            if(!list_push(row,num_v(a->data[(u64)r*(u64)a->cols+c])))
                return err_result("out_of_memory");
        if(!list_push(out,row)) return err_result("out_of_memory");
    }
    return ok_result(out);
}
static u64 try_arr_close(u64 a_v){
    Arr* a=arr_slot(a_v);
    if(!a) return err_result("invalid_handle");
    arr_release(a);
    return ok_result(TAG_BOOL|1);
}

/* ================= sqlite pack ================= */
/* api[] indices, same order as the General symbol table. */
enum { API_LIBVERSION, API_OPEN_V2, API_CLOSE, API_PREPARE_V2,
       API_STEP, API_RESET, API_CLEAR_BINDINGS, API_FINALIZE,
       API_EXEC, API_FREE, API_ERRMSG, API_BUSY_TIMEOUT,
       API_SET_AUTHORIZER, API_CHANGES, API_LAST_ROWID,
       API_BIND_COUNT, API_BIND_NULL, API_BIND_INT64, API_BIND_DOUBLE,
       API_BIND_TEXT, API_BIND_BLOB, API_COLUMN_COUNT, API_COLUMN_NAME,
       API_COLUMN_TYPE, API_COLUMN_INT64, API_COLUMN_DOUBLE,
       API_COLUMN_TEXT, API_COLUMN_BLOB, API_COLUMN_BYTES, API_COUNT };
/* One NUL-separated blob, not a pointer array: the embedded code
 * must have zero relocations. */
static const char api_names[] =
    "sqlite3_libversion\0sqlite3_open_v2\0sqlite3_close\0"
    "sqlite3_prepare_v2\0sqlite3_step\0sqlite3_reset\0"
    "sqlite3_clear_bindings\0sqlite3_finalize\0sqlite3_exec\0"
    "sqlite3_free\0sqlite3_errmsg\0sqlite3_busy_timeout\0"
    "sqlite3_set_authorizer\0sqlite3_changes\0"
    "sqlite3_last_insert_rowid\0sqlite3_bind_parameter_count\0"
    "sqlite3_bind_null\0sqlite3_bind_int64\0sqlite3_bind_double\0"
    "sqlite3_bind_text\0sqlite3_bind_blob\0sqlite3_column_count\0"
    "sqlite3_column_name\0sqlite3_column_type\0sqlite3_column_int64\0"
    "sqlite3_column_double\0sqlite3_column_text\0sqlite3_column_blob\0"
    "sqlite3_column_bytes\0";
#define SQL_OK 0
#define SQL_ROW 100
#define SQL_DONE 101
typedef const char* (MS *FnLibversion)(void);
typedef int (MS *FnOpen)(const char*, void**, int, const char*);
typedef int (MS *FnClose)(void*);
typedef int (MS *FnPrepare)(void*, const char*, int, void**,
                            const char**);
typedef int (MS *FnStep)(void*);
typedef int (MS *FnExec)(void*, const char*, void*, void*, char**);
typedef void (MS *FnFree)(void*);
typedef const char* (MS *FnErrmsg)(void*);
typedef int (MS *FnBusy)(void*, int);
typedef int (MS *Authorizer)(void*, int, const char*, const char*,
                             const char*, const char*);
typedef int (MS *FnSetAuth)(void*, Authorizer, void*);
typedef int (MS *FnChanges)(void*);
typedef i64 (MS *FnRowid)(void*);
typedef int (MS *FnBindCount)(void*);
typedef int (MS *FnBindNull)(void*, int);
typedef int (MS *FnBindInt)(void*, int, i64);
typedef int (MS *FnBindDouble)(void*, int, double);
typedef int (MS *FnBindText)(void*, int, const char*, int, void*);
typedef int (MS *FnBindBlob)(void*, int, const void*, int, void*);
typedef int (MS *FnColCount)(void*);
typedef const char* (MS *FnColName)(void*, int);
typedef int (MS *FnColType)(void*, int);
typedef i64 (MS *FnColInt)(void*, int);
typedef double (MS *FnColDouble)(void*, int);
typedef const unsigned char* (MS *FnColText)(void*, int);
typedef const void* (MS *FnColBlob)(void*, int);
typedef int (MS *FnColBytes)(void*, int);
#define API(i, T) ((T)S->api[i])

static int MS sqlite_authorizer(void* unused, int action,
                                const char* arg1, const char* arg2,
                                const char* db_name,
                                const char* trigger){
    (void)unused;(void)db_name;(void)trigger;
    if(action==24 && arg1 && arg1[0]) return 1;  /* ATTACH/VACUUM INTO */
    if(action==25) return 1;                     /* DETACH */
    if(action==31 && arg2 && seq(arg2,"load_extension")) return 1;
    return 0;
}

static int sqlite_load(void){
    if(S->sqlite_loaded) return S->sqlite_loaded>0;
    S->sqlite_loaded=-1;
    /* Windows: only System32 winsqlite3.dll by absolute path,
     * search restricted to System32 (General CI #25 rule). */
    char* cand=S->scratch;
    u32 n=CB->get_sysdir(cand, 384);
    if(n==0 || n>=384) return 0;
    const char* suffix="\\winsqlite3.dll";
    u64 sl=slen(suffix);
    if(n+sl+1 > 512) return 0;
    mcopy(cand+n, suffix, sl+1);
    void* lib=CB->load_lib(cand, 0, 0x800 /* SEARCH_SYSTEM32 */);
    if(!lib) return 0;
    const char* name=api_names;
    for(int i=0;i<API_COUNT;i++, name+=slen(name)+1){
        void* fn=CB->get_proc(lib, name);
        if(!fn){
            for(int j=0;j<API_COUNT;j++) S->api[j]=0;
            return 0;
        }
        S->api[i]=fn;
    }
    const char* version=API(API_LIBVERSION,FnLibversion)();
    int dotted=0;
    if(version) for(u64 i=0;version[i];i++) if(version[i]=='.') dotted=1;
    if(!version || version[0]<'0' || version[0]>'9' || !dotted){
        for(int j=0;j<API_COUNT;j++) S->api[j]=0;
        return 0;
    }
    S->sqlite_loaded=1;
    return 1;
}

static u64 sqlite_error(void* db, const char* fallback){
    const char* message=(db && S->api[API_ERRMSG])
        ? API(API_ERRMSG,FnErrmsg)(db) : 0;
    if(message){
        /* contains "not authorized" / "authorization denied" */
        const char* pats="not authorized\0authorization denied\0";
        for(int p=0;p<2;p++, pats+=slen(pats)+1){
            u64 pn=slen(pats);
            for(u64 i=0;message[i];i++){
                u64 j=0;
                while(j<pn && message[i+j]==pats[j]) j++;
                if(j==pn) return err_result("sqlite_not_authorized");
            }
        }
    }
    if(!message || !message[0]) message=fallback;
    u64 n=slen(message);
    if(n>400) n=400;
    char buf[416];
    const char* pre="sqlite_error: ";
    u64 pn=slen(pre);
    mcopy(buf, pre, pn);
    mcopy(buf+pn, message, n);
    return result_map(0, TAG_NIL, make_str(buf, pn+n));
}

static i64 sqlite_slot(u64 v){
    if(!is_num(v)) return -1;
    double h=as_num(v);
    if(!is_int_d(h) || h<1 || h>1e15) return -1;
    i64 hi=(i64)h;
    i64 slot=(hi-1)%16;
    u64 gen=(u64)((hi-1)/16);
    if(!S->conn[slot].used || S->conn[slot].gen!=gen) return -1;
    return slot;
}

static void sqlite_cache_clear(i64 slot){
    if(S->conn[slot].cached_stmt && S->api[API_FINALIZE])
        API(API_FINALIZE,FnStep)(S->conn[slot].cached_stmt);
    S->conn[slot].cached_stmt=0;
    heap_free(S->conn[slot].cached_sql);
    S->conn[slot].cached_sql=0;
}

static u64 try_sqlite_open(u64 path_v){
    if(tag_of(path_v)==0x7ffa) return err_result("capability_denied");
    if(!is_str(path_v)) return 0;
    u64 pn=str_len(path_v);
    const char* pb=str_bytes(path_v);
    if(pn==0 || pn>1024 ||
       (pn>=5 && pb[0]=='f'&&pb[1]=='i'&&pb[2]=='l'&&pb[3]=='e'&&
        pb[4]==':'))
        return err_result("invalid_path");
    if(!sqlite_load()) return err_result("sqlite_unavailable");
    i64 slot=-1;
    for(i64 i=0;i<16;i++) if(!S->conn[i].used){ slot=i; break; }
    if(slot<0) return err_result("too_many_connections");
    char path[1025];
    mcopy(path, pb, pn); path[pn]=0;
    void* db=0;
    int rc=API(API_OPEN_V2,FnOpen)(path, &db, 0x2|0x4|0x10000, 0);
    if(rc!=SQL_OK || !db){
        u64 result=db ? sqlite_error(db,"open failed")
                      : err_result("sqlite_open_failed");
        if(db) API(API_CLOSE,FnClose)(db);
        return result;
    }
    if(API(API_SET_AUTHORIZER,FnSetAuth)(db, sqlite_authorizer, 0)
           != SQL_OK){
        API(API_CLOSE,FnClose)(db);
        return err_result("sqlite_unavailable");
    }
    API(API_BUSY_TIMEOUT,FnBusy)(db, 5000);
    S->conn[slot].db=db;
    S->conn[slot].used=1;
    double handle=(double)(S->conn[slot].gen*16 + (u64)slot + 1);
    return ok_result(num_v(handle));
}

static u64 try_sqlite_close(u64 handle_v){
    i64 slot=sqlite_slot(handle_v);
    if(slot<0) return err_result("invalid_handle");
    sqlite_cache_clear(slot);
    if(S->api[API_CLOSE]) API(API_CLOSE,FnClose)(S->conn[slot].db);
    S->conn[slot].db=0;
    S->conn[slot].used=0;
    S->conn[slot].gen++;
    return ok_result(TAG_NIL);
}

/* Validate + bind params; NULL ok, error code else. */
static const char* sqlite_bind(void* stmt, u64 params){
    if(!is_list(params)) return "invalid_params";
    u64 plen=list_len(params);
    if(plen>128) return "invalid_params";
    int expected=API(API_BIND_COUNT,FnBindCount)(stmt);
    if(expected!=(int)plen) return "invalid_params";
    void* transient=(void*)(i64)-1;
    ListIter pit; list_iter_init(&pit,params);
    for(u64 i=0;i<plen;i++){
        u64 v=TAG_NIL; list_iter_next(&pit,&v);
        int at=(int)i+1, rc;
        if(tag_of(v)==0x7ffa){
            rc=API(API_BIND_NULL,FnBindNull)(stmt,at);
        }else if(tag_of(v)==0x7ff9){
            rc=API(API_BIND_INT64,FnBindInt)(stmt,at,(v&1)?1:0);
        }else if(is_num(v)){
            double d=as_num(v);
            if(is_int_d(d) && dabs(d)<=9007199254740991.0)
                rc=API(API_BIND_INT64,FnBindInt)(stmt,at,(i64)d);
            else
                rc=API(API_BIND_DOUBLE,FnBindDouble)(stmt,at,d);
        }else if(is_str(v)){
            rc=API(API_BIND_TEXT,FnBindText)(
                stmt,at,str_bytes(v),(int)str_len(v),transient);
        }else if(is_list(v)){
            u64 n=list_len(v);
            if(n>262144) return "invalid_params";
            unsigned char* bytes=(unsigned char*)heap_alloc(n?n:1,0);
            if(!bytes) return "invalid_params";
            ListIter bit; list_iter_init(&bit,v);
            for(u64 j=0;j<n;j++){
                u64 b=TAG_NIL; list_iter_next(&bit,&b);
                if(!is_num(b) || !is_int_d(as_num(b)) ||
                   as_num(b)<0 || as_num(b)>255){
                    heap_free(bytes);
                    return "invalid_params";
                }
                bytes[j]=(unsigned char)as_num(b);
            }
            rc=API(API_BIND_BLOB,FnBindBlob)(
                stmt,at,bytes,(int)n,transient);
            heap_free(bytes);
        }else return "invalid_params";
        if(rc!=SQL_OK) return "sqlite_error";
    }
    return 0;
}

/* Prepare exactly one statement; sql is a tagged string.
 * On success returns 0 and sets *stmt_out (may be NULL);
 * on error returns the result map. */
static u64 sqlite_prepare(void* db, const char* sql, u64 sqln,
                          void** stmt_out){
    *stmt_out=0;
    if(sqln>65536) return err_result("invalid_sql");
    char* buf=(char*)heap_alloc(sqln+1,0);
    if(!buf) return err_result("sqlite_unavailable");
    mcopy(buf, sql, sqln); buf[sqln]=0;
    const char* tail=0;
    int rc=API(API_PREPARE_V2,FnPrepare)(db,buf,-1,stmt_out,&tail);
    if(rc!=SQL_OK){
        if(*stmt_out) API(API_FINALIZE,FnStep)(*stmt_out);
        *stmt_out=0;
        heap_free(buf);
        return sqlite_error(db,"prepare failed");
    }
    if(tail){
        while(*tail==' '||*tail=='\t'||*tail=='\n'||*tail=='\r'||
              *tail==';') tail++;
        if(*tail){
            if(*stmt_out) API(API_FINALIZE,FnStep)(*stmt_out);
            *stmt_out=0;
            heap_free(buf);
            return err_result("sqlite_multiple_statements");
        }
    }
    heap_free(buf);
    return 0;
}

static u64 try_sqlite_exec(u64 handle_v, u64 sql_v, u64 params){
    if(!is_str(sql_v)) return 0; /* n3g_string first, like General */
    i64 slot=sqlite_slot(handle_v);
    if(slot<0) return err_result("invalid_handle");
    if(!is_list(params)) return err_result("invalid_params");
    u64 sqln=str_len(sql_v);
    const char* sqlb=str_bytes(sql_v);
    if(sqln>65536) return err_result("invalid_sql");
    void* db=S->conn[slot].db;
    if(list_len(params)==0){
        sqlite_cache_clear(slot);
        char* buf=(char*)heap_alloc(sqln+1,0);
        if(!buf) return err_result("sqlite_unavailable");
        mcopy(buf, sqlb, sqln); buf[sqln]=0;
        const char* rest=buf;
        u64 failure=0;
        for(;;){
            while(*rest==' '||*rest=='\t'||*rest=='\n'||*rest=='\r'||
                  *rest==';') rest++;
            if(!*rest) break;
            void* stmt=0; const char* tail=0;
            int rc=API(API_PREPARE_V2,FnPrepare)(
                db,rest,-1,&stmt,&tail);
            if(rc!=SQL_OK){
                if(stmt) API(API_FINALIZE,FnStep)(stmt);
                failure=sqlite_error(db,"exec failed");
                break;
            }
            if(stmt){
                if(API(API_BIND_COUNT,FnBindCount)(stmt)!=0){
                    API(API_FINALIZE,FnStep)(stmt);
                    failure=err_result("invalid_params");
                    break;
                }
                do{ rc=API(API_STEP,FnStep)(stmt); }while(rc==SQL_ROW);
                API(API_FINALIZE,FnStep)(stmt);
                if(rc!=SQL_DONE){
                    failure=sqlite_error(db,"exec failed");
                    break;
                }
            }
            if(!tail || tail<=rest) break;
            rest=tail;
        }
        heap_free(buf);
        if(failure) return failure;
    }else{
        void* stmt=0;
        int cached=0;
        if(S->conn[slot].cached_stmt && S->conn[slot].cached_sql &&
           slen(S->conn[slot].cached_sql)==sqln){
            const char* cs=S->conn[slot].cached_sql; int same=1;
            for(u64 i=0;i<sqln;i++) if(cs[i]!=sqlb[i]){same=0;break;}
            cached=same;
        }
        if(cached){
            stmt=S->conn[slot].cached_stmt;
            API(API_RESET,FnStep)(stmt);
            API(API_CLEAR_BINDINGS,FnStep)(stmt);
        }else{
            sqlite_cache_clear(slot);
            u64 prepared=sqlite_prepare(db,sqlb,sqln,&stmt);
            if(prepared) return prepared;
            if(!stmt) return err_result("invalid_sql");
            S->conn[slot].cached_stmt=stmt;
            char* copy=(char*)heap_alloc(sqln+1,0);
            if(copy){ mcopy(copy,sqlb,sqln); copy[sqln]=0; }
            S->conn[slot].cached_sql=copy;
        }
        const char* bind_error=sqlite_bind(stmt,params);
        if(bind_error){
            API(API_RESET,FnStep)(stmt);
            if(seq(bind_error,"sqlite_error"))
                return sqlite_error(db,"bind failed");
            return err_result(bind_error);
        }
        int rc;
        do{ rc=API(API_STEP,FnStep)(stmt); }while(rc==SQL_ROW);
        API(API_RESET,FnStep)(stmt);
        if(rc!=SQL_DONE) return sqlite_error(db,"exec failed");
    }
    u64 value=map_new();
    map_set(value, make_cstr("changes"),
            num_v((double)API(API_CHANGES,FnChanges)(db)));
    map_set(value, make_cstr("last_insert_rowid"),
            num_v((double)API(API_LAST_ROWID,FnRowid)(db)));
    return ok_result(value);
}

static u64 try_sqlite_query(u64 handle_v, u64 sql_v, u64 params){
    if(!is_str(sql_v)) return 0;
    i64 slot=sqlite_slot(handle_v);
    if(slot<0) return err_result("invalid_handle");
    if(!is_list(params)) return err_result("invalid_params");
    void* db=S->conn[slot].db;
    void* stmt=0;
    u64 prepared=sqlite_prepare(db,str_bytes(sql_v),str_len(sql_v),
                                &stmt);
    if(prepared) return prepared;
    if(!stmt) return err_result("invalid_sql");
    const char* bind_error=sqlite_bind(stmt,params);
    if(bind_error){
        API(API_FINALIZE,FnStep)(stmt);
        if(seq(bind_error,"sqlite_error"))
            return sqlite_error(db,"bind failed");
        return err_result(bind_error);
    }
    int cols=API(API_COLUMN_COUNT,FnColCount)(stmt);
    if(cols>64){
        API(API_FINALIZE,FnStep)(stmt);
        return err_result("sqlite_too_many_columns");
    }
    u64 rows=list_new();
    const char* error=0;
    for(;;){
        int rc=API(API_STEP,FnStep)(stmt);
        if(rc==SQL_DONE) break;
        if(rc!=SQL_ROW){
            API(API_FINALIZE,FnStep)(stmt);
            return sqlite_error(db,"query failed");
        }
        if(list_len(rows)>=10000){ error="sqlite_too_many_rows"; break; }
        u64 row=map_new();
        for(int c=0;c<cols && !error;c++){
            const char* name=API(API_COLUMN_NAME,FnColName)(stmt,c);
            if(!name) name="?";
            u64 cell=TAG_NIL;
            switch(API(API_COLUMN_TYPE,FnColType)(stmt,c)){
            case 5: cell=TAG_NIL; break;
            case 1:
                cell=num_v((double)API(API_COLUMN_INT64,FnColInt)(stmt,c));
                break;
            case 2: {
                double d=API(API_COLUMN_DOUBLE,FnColDouble)(stmt,c);
                if(!is_finite_d(d)){ error="sqlite_nonfinite"; break; }
                cell=num_v(d); break;
            }
            case 3: {
                const unsigned char* text=
                    API(API_COLUMN_TEXT,FnColText)(stmt,c);
                int bytes=API(API_COLUMN_BYTES,FnColBytes)(stmt,c);
                if(bytes<0 || (bytes>0 && !text)){
                    error="sqlite_error"; break;
                }
                int has_nul=0;
                for(int j=0;j<bytes;j++) if(text[j]==0) has_nul=1;
                if(has_nul){ error="sqlite_binary_text"; break; }
                cell=make_str((const char*)text,(u64)bytes);
                break;
            }
            case 4: {
                const unsigned char* blob=
                    (const unsigned char*)API(API_COLUMN_BLOB,FnColBlob)(stmt,c);
                int bytes=API(API_COLUMN_BYTES,FnColBytes)(stmt,c);
                if(bytes<0 || bytes>262144){
                    error="sqlite_too_many_rows"; break;
                }
                cell=list_new();
                for(int j=0;j<bytes;j++)
                    if(!list_push(cell,num_v(blob?blob[j]:0))){
                        error="sqlite_too_many_rows"; break;
                    }
                break;
            }
            default: error="sqlite_error"; break;
            }
            if(!error) map_set(row, make_cstr(name), cell);
        }
        if(error) break;
        if(!list_push(rows,row)){ error="sqlite_too_many_rows"; break; }
    }
    API(API_FINALIZE,FnStep)(stmt);
    if(error) return err_result(error);
    return ok_result(rows);
}

/* ================= entry ================= */
enum { OP_SQLITE_AVAILABLE, OP_SQLITE_OPEN, OP_SQLITE_EXEC,
       OP_SQLITE_QUERY, OP_SQLITE_CLOSE, OP_ARR_CREATE, OP_ARR_OP,
       OP_ARR_STATS, OP_ARR_SHAPE, OP_ARR_GET, OP_ARR_CLOSE };

static __attribute__((used)) u64 pack_impl(State* state, const Callbacks* cb, i64 op,
                     u64 a, u64 b, u64 c, u64 d){
    (void)state; S->cb=cb;
    switch(op){
    case OP_SQLITE_AVAILABLE:
        return TAG_BOOL | (sqlite_load()?1u:0u);
    case OP_SQLITE_OPEN: return try_sqlite_open(a);
    case OP_SQLITE_EXEC: return try_sqlite_exec(a,b,c);
    case OP_SQLITE_QUERY: return try_sqlite_query(a,b,c);
    case OP_SQLITE_CLOSE: return try_sqlite_close(a);
    case OP_ARR_CREATE: return try_arr_create(a,b,c);
    case OP_ARR_OP: return try_arr_op(a,b,c,d);
    case OP_ARR_STATS: return try_arr_stats(a,b);
    case OP_ARR_SHAPE: return try_arr_shape(a);
    case OP_ARR_GET: return try_arr_get(a);
    case OP_ARR_CLOSE: return try_arr_close(a);
    default: return err_result("invalid_op");
    }
}

/* Naked Win64 wrapper: GC-frame shape (see header). Arguments are
 * already in rcx,rdx,r8,r9,[rsp+40],[rsp+48],[rsp+56] at entry
 * (return address at [rsp]); after 8 pushes + sub 40 they sit at
 * [rsp+40+104]... so reload the three stack args into the SysV
 * argument registers rdi,rsi,rdx,rcx,r8,r9,r10->stack for impl.
 * impl signature (SysV): (state, cb, op, a, b, c, d) =
 * rdi, rsi, rdx, rcx, r8, r9, [rsp]. */
__attribute__((naked, used, section(".text.n88_entry")))
u64 MS n88_entry(State*, const Callbacks*, i64, u64, u64, u64, u64){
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
        /* b,c,d at entry [rsp+40,48,56]; rbp = entry_rsp-64 */
        "mov 104(%%rbp),%%r10\n\t"  /* b */
        "mov 112(%%rbp),%%r11\n\t"  /* c */
        "mov 120(%%rbp),%%rax\n\t"  /* d */
        "mov %%rax,(%%rsp)\n\t"    /* SysV 7th arg */
        "mov %%rcx,%%r15\n\t"       /* S = state (fixed reg) */
        "mov %%rdx,%%rsi\n\t"       /* cb */
        "mov %%rcx,%%rdi\n\t"       /* state */
        "mov %%r8,%%rdx\n\t"        /* op */
        "mov %%r9,%%rcx\n\t"        /* a */
        "mov %%r10,%%r8\n\t"        /* b */
        "mov %%r11,%%r9\n\t"        /* c */
        "call pack_impl\n\t"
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
