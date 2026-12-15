/* NOD3 freestanding runtime (SUPERARE2 blocco 5, docs/embedded.md).
 *
 * Drop-in replacement for nod3_general_runtime.h for the DECLARED
 * freestanding subset: core language (int/num/bool/str/list/map,
 * functions, recursion <=256) + print/str/type/assert, list/map/string
 * pure builtins, sqrt/abs/floor/ceil, pow with integer exponent,
 * args/try_parse_int, monotonic/now_epoch/sleep_ms via board hooks,
 * gc() defined no-op returning 0, memory_used() = arena bytes used.
 * Everything else (file/env/process/network/native/graphics/sqlite/
 * https/poll/array pack, transcendental math) is rejected before the
 * build by tools/nod3_embedded.py --freestanding, by name, in the
 * program and every transitive import; an unknown generated symbol is
 * also a defined build error there, never a silent stub.
 *
 * No hosted headers: only the C11 freestanding headers <stddef.h>,
 * <stdint.h>, <stdarg.h>. No malloc, no tracing collector: managed
 * memory is one static arena (N3F_ARENA_BYTES, default 64 KiB),
 * bump-allocated, never freed, so GC pauses are zero by construction
 * and total lifetime allocation must fit the arena (exhaustion is the
 * defined "memory budget exceeded" error, exit 2, same message as the
 * hosted arena profile). memory_used() accounting differs from the
 * hosted runtime (arena bytes, no per-allocation header charge):
 * declared in docs/embedded.md.
 *
 * Board contract: the board provides three hooks
 *   long n3f_write(int fd, const char* buf, size_t len);
 *   void n3f_exit(int code);            (never returns)
 *   long long n3f_now_ns(int realtime); (monotonic / wall clock)
 *   void n3f_sleep_ms(long long ms);
 * Default hooks use raw Linux syscalls on x86_64/aarch64 (write,
 * exit_group, clock_gettime, nanosleep) plus a _start that reads
 * argc/argv from the initial stack: that is the declared test board,
 * not a claim about any MCU. A real board defines N3F_CUSTOM_BOARD
 * and supplies the hooks and its own entry that calls main(argc,argv)
 * (the generated main), or N3F_NO_START to keep the syscall hooks
 * without _start. No ISR/MMIO/FPU-less profile: numbers are f64,
 * exactly as in the hosted runtime, and int semantics (exact
 * +/-(2^53-1), crossing intermediates as IEEE double) are identical.
 *
 * Number printing is %.15g, byte-identical to the hosted runtime:
 * the exact binary value is expanded with a small bignum and rounded
 * half-even at 15 significant digits, then %g layout rules apply.
 */
#ifndef NOD3_FREESTANDING_RUNTIME_H
#define NOD3_FREESTANDING_RUNTIME_H
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#if defined(__GNUC__) || defined(__clang__)
/* The header ships the whole subset runtime in every TU; unused
 * parts are expected and dead-stripped (same contract as hosted). */
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"
#endif

#ifndef N3F_ARENA_BYTES
#define N3F_ARENA_BYTES 65536u
#endif

/* Perf4: mirror of nod3_general_runtime.h N3G_HOT (forced inline
 * for the small call/index/statement helpers; semantics unchanged). */
#if defined(_MSC_VER)
#define N3G_HOT static __forceinline
#elif defined(__GNUC__) || defined(__clang__)
#define N3G_HOT static inline __attribute__((always_inline))
#else
#define N3G_HOT static inline
#endif

/* ---- own string/memory helpers (compiler may also emit calls) ---- */
void* memcpy(void* dst, const void* src, size_t n) {
    unsigned char* d = (unsigned char*)dst;
    const unsigned char* s = (const unsigned char*)src;
    for (size_t i = 0; i < n; ++i) d[i] = s[i];
    return dst;
}
void* memmove(void* dst, const void* src, size_t n) {
    unsigned char* d = (unsigned char*)dst;
    const unsigned char* s = (const unsigned char*)src;
    if (d < s) { for (size_t i = 0; i < n; ++i) d[i] = s[i]; }
    else { for (size_t i = n; i-- > 0;) d[i] = s[i]; }
    return dst;
}
void* memset(void* dst, int c, size_t n) {
    unsigned char* d = (unsigned char*)dst;
    for (size_t i = 0; i < n; ++i) d[i] = (unsigned char)c;
    return dst;
}
int memcmp(const void* a, const void* b, size_t n) {
    const unsigned char* x = (const unsigned char*)a;
    const unsigned char* y = (const unsigned char*)b;
    for (size_t i = 0; i < n; ++i)
        if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
    return 0;
}
static size_t n3f_strlen(const char* s) {
    size_t n = 0; while (s[n]) ++n; return n;
}
static int n3f_strcmp(const char* a, const char* b) {
    size_t i = 0;
    while (a[i] && a[i] == b[i]) ++i;
    unsigned char x = (unsigned char)a[i], y = (unsigned char)b[i];
    return x < y ? -1 : x > y ? 1 : 0;
}
static const char* n3f_strstr(const char* hay, const char* needle) {
    size_t hn = n3f_strlen(hay), nn = n3f_strlen(needle);
    if (!nn) return hay;
    if (nn > hn) return NULL;
    for (size_t i = 0; i + nn <= hn; ++i)
        if (!memcmp(hay + i, needle, nn)) return hay + i;
    return NULL;
}

/* ---- board hooks ---- */
#if defined(N3F_CUSTOM_BOARD)
long n3f_write(int fd, const char* buf, size_t len);
void n3f_exit(int code);
long long n3f_now_ns(int realtime);
void n3f_sleep_ms(long long ms);
#elif defined(__x86_64__) || defined(__aarch64__)
static long n3f_syscall3(long nr, long a, long b, long c) {
#if defined(__x86_64__)
    long r;
    __asm__ volatile("syscall" : "=a"(r) : "a"(nr), "D"(a), "S"(b),
                     "d"(c) : "rcx", "r11", "memory");
    return r;
#else
    register long x8 __asm__("x8") = nr;
    register long x0 __asm__("x0") = a;
    register long x1 __asm__("x1") = b;
    register long x2 __asm__("x2") = c;
    __asm__ volatile("svc 0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2)
                     : "memory");
    return x0;
#endif
}
#if defined(__x86_64__)
#define N3F_SYS_WRITE 1
#define N3F_SYS_EXIT_GROUP 231
#define N3F_SYS_CLOCK_GETTIME 228
#define N3F_SYS_NANOSLEEP 35
#else
#define N3F_SYS_WRITE 64
#define N3F_SYS_EXIT_GROUP 94
#define N3F_SYS_CLOCK_GETTIME 113
#define N3F_SYS_NANOSLEEP 101
#endif
long n3f_write(int fd, const char* buf, size_t len) {
    return n3f_syscall3(N3F_SYS_WRITE, fd, (long)buf, (long)len);
}
void n3f_exit(int code) {
    n3f_syscall3(N3F_SYS_EXIT_GROUP, code, 0, 0);
    for (;;) { }
}
long long n3f_now_ns(int realtime) {
    struct { long sec; long nsec; } ts;
    if (n3f_syscall3(N3F_SYS_CLOCK_GETTIME, realtime ? 0 : 1,
                     (long)&ts, 0) != 0)
        return 0;
    return (long long)ts.sec * 1000000000LL + ts.nsec;
}
void n3f_sleep_ms(long long ms) {
    struct { long sec; long nsec; } ts;
    ts.sec = (long)(ms / 1000);
    ts.nsec = (long)(ms % 1000) * 1000000L;
    n3f_syscall3(N3F_SYS_NANOSLEEP, (long)&ts, 0, 0);
}
#else
#error "nod3 freestanding: define N3F_CUSTOM_BOARD with board hooks"
#endif

/* ---- values (same layout/semantics as the hosted runtime) ---- */
typedef enum { N3G_NIL, N3G_NUMBER, N3G_BOOLEAN, N3G_STRING, N3G_LIST,
               N3G_MAP, N3G_RECORD, N3G_FUNCTION } N3GKind;
typedef struct N3GValue N3GValue;
typedef struct N3GList { size_t len, cap; N3GValue* data; } N3GList;
typedef struct N3GMap { size_t len, cap; const char** keys;
                        N3GValue* values; } N3GMap;
typedef struct N3GRecord { const char* nominal_type; size_t len;
    const char** fields; const char** types;
    N3GValue* values; } N3GRecord;
typedef struct N3GFunction N3GFunction;
struct N3GValue { N3GKind kind; union { double number; int boolean;
    const char* str; N3GList* list; N3GMap* map; N3GRecord* record;
    N3GFunction* function; } as; };
struct N3GFunction { int id; int arity; N3GValue env; };
/* Descriptor frame (mirror of nod3_general_runtime.h): immutable
 * per-function descriptor (name/file/line + GC root counts) shared
 * by every activation; the frame itself is 32 bytes on LP64
 * (locals, temps, desc, reserved). Legacy enter_* entry points
 * keep their signatures and fill n3g_legacy_desc[depth] instead
 * (static here: this profile is single-threaded, no TLS). */
typedef struct N3GFrameDesc { const char* name; const char* file;
                              int line; int nl; int nt; } N3GFrameDesc;
typedef struct N3GFrame { N3GValue *locals, *temps;
                          const N3GFrameDesc* desc;
                          void* reserved; } N3GFrame;
static N3GFrame n3g_frames[256];
static N3GFrameDesc n3g_legacy_desc[256];
/* Maturita2 A tick_at, freestanding side: statement line per frame,
   same layout/semantics as the hosted runtime (separate array so
   the hot store is base+depth*4). No collector and no agent here,
   so the tick variants are pure line stores. */
static int n3g_frame_line[256];
static int n3g_call_depth = 0;
static N3GValue n3g_program_args;
static int n3g_tick_slow = 0; /* no collector, no agent: never slow */

/* ---- arena: bump only, no GC, zero pauses by construction ---- */
static unsigned char n3f_arena[N3F_ARENA_BYTES]
    __attribute__((aligned(16)));
static size_t n3f_arena_used = 0;

static void n3f_write_all(int fd, const char* buf, size_t len) {
    while (len) {
        long w = n3f_write(fd, buf, len);
        if (w <= 0) return;
        buf += w; len -= (size_t)w;
    }
}
static void n3f_puts(int fd, const char* s) {
    n3f_write_all(fd, s, n3f_strlen(s));
}
static void n3f_put_int(int fd, int v) {
    char rev[16]; int rn = 0;
    if (v < 0) { n3f_puts(fd, "-"); v = -v; }
    if (!v) rev[rn++] = '0';
    while (v) { rev[rn++] = (char)('0' + v % 10); v /= 10; }
    while (rn) { char c = rev[--rn]; n3f_write_all(fd, &c, 1); }
}
static void n3g_error(const char* message) {
    n3f_puts(2, "[NOD3 runtime] ");
    n3f_puts(2, message);
    n3f_puts(2, "\n");
    /* Same trace as hosted: depth 0 with a stale frame 0 is main()
       having just returned (generated main-type check). */
    int top = n3g_call_depth;
    if (top == 0 && n3g_frames[0].desc &&
        n3g_frames[0].desc->name) top = 1;
    for (int i = top - 1; i >= 0 && i >= top - 12; --i) {
        if (i >= 256 || !n3g_frames[i].desc ||
            !n3g_frames[i].desc->name) continue;
        n3f_puts(2, "  at ");
        n3f_puts(2, n3g_frames[i].desc->name);
        if (n3g_frames[i].desc->file && n3g_frame_line[i] > 0) {
            n3f_puts(2, "() (");
            n3f_puts(2, n3g_frames[i].desc->file);
            n3f_puts(2, ":");
            n3f_put_int(2, n3g_frame_line[i]);
            n3f_puts(2, ")\n");
        } else {
            n3f_puts(2, "()\n");
        }
    }
    if (top > 12) {
        n3f_puts(2, "  ... (");
        n3f_put_int(2, top);
        n3f_puts(2, " frames total)\n");
    }
    n3f_exit(2);
    for (;;) { }
}
static void* n3g_malloc(size_t count) {
    size_t aligned = (count + 15u) & ~(size_t)15u;
    if (!count || aligned < count ||
        aligned > sizeof(n3f_arena) ||
        n3f_arena_used > sizeof(n3f_arena) - aligned)
        n3g_error("memory budget exceeded");
    void* p = n3f_arena + n3f_arena_used;
    n3f_arena_used += aligned;
    return p;
}
static char* n3g_copy(const char* s) {
    size_t n = n3f_strlen(s);
    char* p = (char*)n3g_malloc(n + 1);
    memcpy(p, s, n + 1);
    return p;
}
static void n3g_cleanup(void) { n3f_arena_used = 0; }

/* ---- f64 helpers without libm ---- */
static uint64_t n3f_bits(double x) {
    uint64_t u; memcpy(&u, &x, 8); return u;
}
static int n3f_isfinite(double x) {
    return (n3f_bits(x) & 0x7ff0000000000000ULL) !=
           0x7ff0000000000000ULL;
}
static double fabs(double x) {
    uint64_t u = n3f_bits(x) & 0x7fffffffffffffffULL;
    double r; memcpy(&r, &u, 8); return r;
}
static double trunc(double x) {
    if (!n3f_isfinite(x) || fabs(x) >= 4503599627370496.0) return x;
    long long i = (long long)x;
    double r = (double)i;
    if (r == 0 && x < 0) return -0.0;
    return r;
}
static double floor(double x) {
    double t = trunc(x);
    if (t > x) t -= 1.0;
    return t;
}
static double ceil(double x) {
    double t = trunc(x);
    if (t < x) t += 1.0;
    return t;
}
static double n3f_fmod(double x, double y) {
    /* exact for the integer operands the language allows here */
    double q = trunc(x / y);
    double r = x - q * y;
    if (r != 0 && ((r < 0) != (x < 0))) r += (x < 0 ? -y : y);
    return r;
}

/* ---- %.15g, exact ---- */
/* Bignum base 1e9, little-endian. Worst case: subnormal expansion
 * needs ~1100 decimal digits; 160 limbs = 1440 digits. */
#define N3F_BIG_LIMBS 160
static void n3f_big_mul_small(uint32_t* a, int* n, uint32_t m) {
    uint64_t carry = 0;
    for (int i = 0; i < *n; ++i) {
        uint64_t v = (uint64_t)a[i] * m + carry;
        a[i] = (uint32_t)(v % 1000000000u);
        carry = v / 1000000000u;
    }
    while (carry && *n < N3F_BIG_LIMBS) {
        a[(*n)++] = (uint32_t)(carry % 1000000000u);
        carry /= 1000000000u;
    }
}
/* Writes %.15g of finite x into buf (>= 40 bytes), returns length. */
static size_t n3f_format_g15(char* buf, double x) {
    size_t pos = 0;
    uint64_t u = n3f_bits(x);
    if (u >> 63) buf[pos++] = '-';
    x = fabs(x);
    if (x == 0) { buf[pos++] = '0'; buf[pos] = 0; return pos; }
    int exp2 = (int)((u >> 52) & 0x7ff);
    uint64_t mant = u & 0xfffffffffffffULL;
    int e;
    if (exp2 == 0) { e = -1074; }
    else { mant |= 0x10000000000000ULL; e = exp2 - 1075; }
    /* value = mant * 2^e. e>=0: integer mant<<e.
     * e<0: mant * 5^(-e) * 10^e. */
    uint32_t big[N3F_BIG_LIMBS];
    int n = 0;
    uint64_t m = mant;
    while (m) { big[n++] = (uint32_t)(m % 1000000000u); m /= 1000000000u; }
    long dec_exp = 0; /* value = big * 10^dec_exp */
    if (e >= 0) {
        for (int i = 0; i < e; ++i) n3f_big_mul_small(big, &n, 2);
    } else {
        for (int i = 0; i < -e; ++i) n3f_big_mul_small(big, &n, 5);
        dec_exp = e;
    }
    /* decimal digits, most significant first */
    char digits[1500];
    int nd = 0;
    uint32_t top = big[n - 1];
    char rev[12]; int rn = 0;
    while (top) { rev[rn++] = (char)('0' + top % 10); top /= 10; }
    while (rn) digits[nd++] = rev[--rn];
    for (int i = n - 2; i >= 0; --i) {
        uint32_t limb = big[i];
        for (int k = 8; k >= 0; --k) {
            digits[nd + k] = (char)('0' + limb % 10);
            limb /= 10;
        }
        nd += 9;
    }
    /* strip trailing zeros (exact value; rounding below re-checks) */
    while (nd > 1 && digits[nd - 1] == '0') { --nd; ++dec_exp; }
    long point_exp = dec_exp + nd - 1; /* value = d.ddd * 10^point_exp */
    /* round to 15 significant digits, half-even on the exact tail */
    if (nd > 15) {
        int round_up = 0;
        if (digits[15] > '5') round_up = 1;
        else if (digits[15] == '5') {
            int tail = 0;
            for (int i = 16; i < nd; ++i)
                if (digits[i] != '0') { tail = 1; break; }
            round_up = tail || ((digits[14] - '0') & 1);
        }
        nd = 15;
        if (round_up) {
            int i = 14;
            while (i >= 0 && digits[i] == '9') digits[i--] = '0';
            if (i < 0) { digits[0] = '1'; ++point_exp; }
            else digits[i]++;
        }
        while (nd > 1 && digits[nd - 1] == '0') --nd;
    }
    if (point_exp < -4 || point_exp >= 15) {
        buf[pos++] = digits[0];
        if (nd > 1) {
            buf[pos++] = '.';
            for (int i = 1; i < nd; ++i) buf[pos++] = digits[i];
        }
        buf[pos++] = 'e';
        buf[pos++] = point_exp < 0 ? '-' : '+';
        long ae = point_exp < 0 ? -point_exp : point_exp;
        if (ae < 10) buf[pos++] = '0';
        char er[8]; int en = 0;
        while (ae) { er[en++] = (char)('0' + ae % 10); ae /= 10; }
        while (en) buf[pos++] = er[--en];
    } else if (point_exp >= 0) {
        long int_digits = point_exp + 1;
        for (long i = 0; i < int_digits; ++i)
            buf[pos++] = i < nd ? digits[i] : '0';
        if (nd > int_digits) {
            buf[pos++] = '.';
            for (long i = int_digits; i < nd; ++i) buf[pos++] = digits[i];
        }
    } else {
        buf[pos++] = '0';
        buf[pos++] = '.';
        for (long i = 0; i < -point_exp - 1; ++i) buf[pos++] = '0';
        for (int i = 0; i < nd; ++i) buf[pos++] = digits[i];
    }
    buf[pos] = 0;
    return pos;
}

/* ---- constructors / checks ---- */
static inline N3GValue n3g_nil(void) {
    N3GValue v = {0}; v.kind = N3G_NIL; return v;
}
static inline N3GValue n3g_num(double d) {
    if (!n3f_isfinite(d)) n3g_error("non-finite numeric result");
    N3GValue v = n3g_nil(); v.kind = N3G_NUMBER; v.as.number = d;
    return v;
}
static inline N3GValue n3g_bool(int b) {
    N3GValue v = n3g_nil(); v.kind = N3G_BOOLEAN;
    v.as.boolean = !!b; return v;
}
static inline N3GValue n3g_str(const char* s) {
    N3GValue v = n3g_nil(); v.kind = N3G_STRING; v.as.str = s;
    return v;
}
static inline N3GValue n3g_list(void) {
    N3GValue v = n3g_nil(); v.kind = N3G_LIST;
    v.as.list = (N3GList*)n3g_malloc(sizeof(N3GList));
    memset(v.as.list, 0, sizeof(N3GList)); return v;
}
static inline N3GValue n3g_map(void) {
    N3GValue v = n3g_nil(); v.kind = N3G_MAP;
    v.as.map = (N3GMap*)n3g_malloc(sizeof(N3GMap));
    memset(v.as.map, 0, sizeof(N3GMap)); return v;
}
static inline N3GValue n3g_list_cap(size_t cap) {
    N3GValue v = n3g_list();
    if (cap) {
        if (cap > 1000000u) cap = 1000000u;
        v.as.list->data =
            (N3GValue*)n3g_malloc(cap * sizeof(N3GValue));
        v.as.list->cap = cap;
    }
    return v;
}
static inline N3GValue n3g_map_cap(size_t cap) {
    N3GValue v = n3g_map();
    if (cap) {
        if (cap > 1000000u) cap = 1000000u;
        v.as.map->keys = (const char**)n3g_malloc(cap * sizeof(char*));
        v.as.map->values =
            (N3GValue*)n3g_malloc(cap * sizeof(N3GValue));
        v.as.map->cap = cap;
    }
    return v;
}
N3G_HOT double n3g_number(N3GValue a) {
    if (a.kind != N3G_NUMBER) n3g_error("expected a number");
    return a.as.number;
}
static inline const char* n3g_string(N3GValue a) {
    if (a.kind != N3G_STRING) n3g_error("expected a string");
    return a.as.str;
}
static inline int n3g_truth(N3GValue a) {
    if (a.kind != N3G_BOOLEAN) n3g_error("condition must be bool");
    return a.as.boolean;
}
static inline size_t n3g_index(N3GValue a) {
    double n = n3g_number(a);
    if (n < 0 || n > 10000000 || floor(n) != n)
        n3g_error("invalid index");
    return (size_t)n;
}
/* Inline audit mirror: per-call/rare helpers plain inline (see
 * nod3_general_runtime.h); tick/fn_id here are already trivial. */
static inline void n3g_enter_at(const char* name, const char* file,
                                int line) {
    if (n3g_call_depth >= 256) n3g_error("recursion depth exceeded");
    n3g_legacy_desc[n3g_call_depth] =
        (N3GFrameDesc){name, file, line, 0, 0};
    n3g_frames[n3g_call_depth] =
        (N3GFrame){0, 0, &n3g_legacy_desc[n3g_call_depth], 0};
    n3g_frame_line[n3g_call_depth] = line;
    n3g_call_depth++;
}
static inline void n3g_enter(const char* name) {
    n3g_enter_at(name, 0, 0);
}
/* Blocco D fused enter+roots, freestanding counterpart: the
 * frontend emits this for every boxed function, so the profile
 * must implement it (same frame state as enter_at+roots_register,
 * each field written once; no thread pack in this profile). */
N3G_HOT void n3g_enter_roots_desc(const N3GFrameDesc* desc,
                                  N3GValue* locals,
                                  N3GValue* temps) {
    if (n3g_call_depth >= 256) n3g_error("recursion depth exceeded");
    N3GFrame* fr = &n3g_frames[n3g_call_depth];
    fr->locals = locals; fr->temps = temps;
    fr->desc = desc; fr->reserved = 0;
    n3g_frame_line[n3g_call_depth] = desc->line;
    n3g_call_depth++;
}
N3G_HOT void n3g_enter_roots_at(const char* name,
                                      const char* file, int line,
                                      N3GValue* locals, size_t nl,
                                      N3GValue* temps, size_t nt) {
    if (n3g_call_depth >= 256) n3g_error("recursion depth exceeded");
    n3g_legacy_desc[n3g_call_depth] =
        (N3GFrameDesc){name, file, line, (int)nl, (int)nt};
    n3g_enter_roots_desc(&n3g_legacy_desc[n3g_call_depth],
                         locals, temps);
}
static inline void n3g_enter_native_at(const char* name,
                                       const char* file, int line) {
    if (n3g_call_depth >= 256) n3g_error("recursion depth exceeded");
    n3g_legacy_desc[n3g_call_depth] =
        (N3GFrameDesc){name, file, line, 0, 0};
    n3g_frames[n3g_call_depth].desc =
        &n3g_legacy_desc[n3g_call_depth];
    n3g_frame_line[n3g_call_depth] = line;
    n3g_call_depth++;
}
static inline void n3g_enter_native_desc(const N3GFrameDesc* desc) {
    if (n3g_call_depth >= 256) n3g_error("recursion depth exceeded");
    n3g_frames[n3g_call_depth].desc = desc;
    n3g_frame_line[n3g_call_depth] = desc->line;
    n3g_call_depth++;
}
static inline void n3g_enter_native(const char* name) {
    n3g_enter_native_at(name, 0, 0);
}
static inline void n3g_roots_register(N3GValue* locals, size_t nl,
                                      N3GValue* temps, size_t nt) {
    if (n3g_call_depth <= 0) n3g_error("GC roots outside function");
    N3GFrame* fr = &n3g_frames[n3g_call_depth - 1];
    const N3GFrameDesc* desc = fr->desc;
    if (desc && (uintptr_t)desc >= (uintptr_t)n3g_legacy_desc &&
        (uintptr_t)desc <
            (uintptr_t)n3g_legacy_desc + sizeof(n3g_legacy_desc)) {
        /* Legacy frame: root counts live in the writable slot. */
        fr->locals = locals; fr->temps = temps;
        ((N3GFrameDesc*)desc)->nl = (int)nl;
        ((N3GFrameDesc*)desc)->nt = (int)nt;
    } else if (desc && (int)nl == desc->nl && (int)nt == desc->nt) {
        fr->locals = locals; fr->temps = temps;
    } else {
        n3g_error("GC roots descriptor mismatch");
    }
}
static inline void n3g_roots_register_desc(const N3GFrameDesc* desc,
                                           N3GValue* locals,
                                           N3GValue* temps) {
    if (n3g_call_depth <= 0) n3g_error("GC roots outside function");
    N3GFrame* fr = &n3g_frames[n3g_call_depth - 1];
    fr->locals = locals; fr->temps = temps; fr->desc = desc;
}
N3G_HOT void n3g_stmt_tick(void) { }
N3G_HOT void n3g_stmt_tick_at(int line) {
    if (n3g_call_depth > 0) n3g_frame_line[n3g_call_depth - 1] = line;
}
N3G_HOT void n3g_tick_at(int line) {
    if (n3g_call_depth > 0) n3g_frame_line[n3g_call_depth - 1] = line;
}
N3G_HOT void n3g_tick_at_depth(int depth, int line) {
    n3g_frame_line[depth] = line;
}
static inline void n3g_stmt_tick_at_depth(int depth, int line) {
    n3g_frame_line[depth] = line;
}
static inline void n3g_stmt_tick_depth(int depth) { (void)depth; }
static void n3g_tmps_reset(N3GValue* values, size_t n) {
    (void)values; (void)n;
}
static N3GValue n3g_typed(N3GValue v, const char* type) {
    if (!n3f_strcmp(type, "any")) return v;
    int ok = (!n3f_strcmp(type, "num") && v.kind == N3G_NUMBER) ||
        (!n3f_strcmp(type, "int") && v.kind == N3G_NUMBER &&
         floor(v.as.number) == v.as.number &&
         fabs(v.as.number) <= 9007199254740991.0) ||
        (!n3f_strcmp(type, "bool") && v.kind == N3G_BOOLEAN) ||
        (!n3f_strcmp(type, "str") && v.kind == N3G_STRING) ||
        (!n3f_strcmp(type, "list") && v.kind == N3G_LIST) ||
        (!n3f_strcmp(type, "map") && v.kind == N3G_MAP) ||
        (!n3f_strcmp(type, "handle") && v.kind == N3G_NUMBER &&
         floor(v.as.number) == v.as.number &&
         v.as.number >= -9007199254740991.0 &&
         v.as.number <= 9007199254740991.0) ||
        (!n3f_strcmp(type, "bytes") && v.kind == N3G_LIST) ||
        (!n3f_strcmp(type, "i32") && v.kind == N3G_NUMBER &&
         floor(v.as.number) == v.as.number &&
         v.as.number >= -2147483648.0 &&
         v.as.number <= 2147483647.0) ||
        (!n3f_strcmp(type, "f32") && v.kind == N3G_NUMBER) ||
        (!n3f_strcmp(type, "nil") && v.kind == N3G_NIL) ||
        (!n3f_strcmp(type, "fn") && v.kind == N3G_FUNCTION) ||
        (v.kind == N3G_RECORD &&
         !n3f_strcmp(type, v.as.record->nominal_type));
    if (!ok) {
        char buf[160];
        const char* pre = "type mismatch: expected ";
        size_t p = 0;
        while (pre[p] && p < 120) { buf[p] = pre[p]; ++p; }
        size_t q = 0;
        while (type[q] && p < sizeof(buf) - 1) buf[p++] = type[q++];
        buf[p] = 0;
        n3g_error(buf);
    }
    return v;
}
static N3GValue n3g_return(N3GValue v, const char* type) {
    N3GValue result = n3g_typed(v, type);
    if (n3g_call_depth <= 0) n3g_error("return outside function");
    { N3GFrame* fr = &n3g_frames[--n3g_call_depth];
      fr->locals = 0; fr->temps = 0; }
    return result;
}
N3G_HOT N3GValue n3g_check_int(N3GValue v) {
    if (v.kind != N3G_NUMBER || trunc(v.as.number) != v.as.number ||
        !(fabs(v.as.number) <= 9007199254740991.0))
        n3g_error("type mismatch: expected int");
    return v;
}
static inline N3GValue n3g_check_num(N3GValue v) {
    if (v.kind != N3G_NUMBER) n3g_error("type mismatch: expected num");
    return v;
}
static inline N3GValue n3g_check_bool(N3GValue v) {
    if (v.kind != N3G_BOOLEAN)
        n3g_error("type mismatch: expected bool");
    return v;
}
/* Blocco D: the frontend now emits the specialised check_*
 * helpers for every literal type, not only int/num/bool; the
 * freestanding profile implements the full set with the same
 * error messages as the hosted runtime. */
static inline N3GValue n3g_check_str(N3GValue v) {
    if (v.kind != N3G_STRING)
        n3g_error("type mismatch: expected str");
    return v;
}
N3G_HOT N3GValue n3g_check_list(N3GValue v) {
    if (v.kind != N3G_LIST)
        n3g_error("type mismatch: expected list");
    return v;
}
static inline N3GValue n3g_check_map(N3GValue v) {
    if (v.kind != N3G_MAP)
        n3g_error("type mismatch: expected map");
    return v;
}
N3G_HOT N3GValue n3g_check_fn(N3GValue v) {
    if (v.kind != N3G_FUNCTION)
        n3g_error("type mismatch: expected fn");
    return v;
}
static inline N3GValue n3g_check_nil(N3GValue v) {
    if (v.kind != N3G_NIL)
        n3g_error("type mismatch: expected nil");
    return v;
}
static inline N3GValue n3g_check_value(N3GValue v, const char* type) {
    return n3g_typed(v, type);
}
N3G_HOT N3GValue n3g_return_fast(N3GValue v) {
    if (n3g_call_depth <= 0) n3g_error("return outside function");
    { N3GFrame* fr = &n3g_frames[--n3g_call_depth];
      fr->locals = 0; fr->temps = 0; }
    return v;
}
static inline N3GValue n3g_return_int(N3GValue v) {
    return n3g_return_fast(n3g_check_int(v));
}
static inline double n3g_leave_double(double v) {
    if (n3g_call_depth <= 0) n3g_error("return outside function");
    { N3GFrame* fr = &n3g_frames[--n3g_call_depth];
      fr->locals = 0; fr->temps = 0; }
    return v;
}
static inline int n3g_leave_bool(int v) {
    if (n3g_call_depth <= 0) n3g_error("return outside function");
    { N3GFrame* fr = &n3g_frames[--n3g_call_depth];
      fr->locals = 0; fr->temps = 0; }
    return !!v;
}
static inline double n3g_div_fast(double x, double y) {
    if (y == 0) n3g_error("division by zero");
    return x / y;
}
static inline double n3g_mod_fast(double x, double y) {
    if (y == 0) n3g_error("modulo by zero");
    if (trunc(x) != x || trunc(y) != y)
        n3g_error("modulo needs integers");
    return n3f_fmod(x, y);
}
N3G_HOT double n3g_finite_d(double x) {
    if (!n3f_isfinite(x)) n3g_error("non-finite numeric result");
    return x;
}
static inline double n3g_int_bound_d(double x) {
    uint64_t bits = n3f_bits(x);
    if ((bits & 0x7fffffffffffffffULL) > 0x433fffffffffffffULL)
        n3g_error("type mismatch: expected int");
    return x;
}
static inline double n3g_check_int_d(double x) {
    if (trunc(x) != x || !(fabs(x) <= 9007199254740991.0))
        n3g_error("type mismatch: expected int");
    return x;
}

/* ---- int64 exact arithmetic (identical to hosted, blocco 1) ---- */
#define N3G_SAFE_INT 9007199254740991LL
typedef struct { long long i; double d; int exact; } N3GI64;
static inline N3GI64 n3g_i64_exact(long long i) {
    N3GI64 v; v.i = i; v.d = 0; v.exact = 1; return v;
}
static inline N3GI64 n3g_i64_wrap(double d) {
    if (!n3f_isfinite(d)) n3g_error("non-finite numeric result");
    if (d <= (double)N3G_SAFE_INT && d >= -(double)N3G_SAFE_INT &&
        trunc(d) == d)
        return n3g_i64_exact((long long)d);
    N3GI64 v; v.i = 0; v.d = d; v.exact = 0; return v;
}
static inline double n3g_i64_double(N3GI64 v) {
    return v.exact ? (double)v.i : v.d;
}
static long long n3g_i64_value_slow(N3GI64 v) {
    return (long long)n3g_check_int_d(v.d);
}
static inline long long n3g_i64_value(N3GI64 v) {
    if (v.exact) return v.i;
    return n3g_i64_value_slow(v);
}
static N3GI64 n3g_i64_checked_slow(N3GI64 v) {
    return n3g_i64_exact((long long)n3g_check_int_d(v.d));
}
static inline N3GI64 n3g_i64_checked(N3GI64 v) {
    if (v.exact) return v;
    return n3g_i64_checked_slow(v);
}
static inline long long n3g_check_int_i64(N3GValue v) {
    return (long long)n3g_check_int(v).as.number;
}
static N3GI64 n3g_iadd_slow(N3GI64 a, N3GI64 b) {
    return n3g_i64_wrap(n3g_i64_double(a) + n3g_i64_double(b));
}
N3G_HOT N3GI64 n3g_iadd(N3GI64 a, N3GI64 b) {
    if (a.exact && b.exact) {
        long long r = a.i + b.i;
        if (r <= N3G_SAFE_INT && r >= -N3G_SAFE_INT)
            return n3g_i64_exact(r);
    }
    return n3g_iadd_slow(a, b);
}
static N3GI64 n3g_isub_slow(N3GI64 a, N3GI64 b) {
    return n3g_i64_wrap(n3g_i64_double(a) - n3g_i64_double(b));
}
static inline N3GI64 n3g_isub(N3GI64 a, N3GI64 b) {
    if (a.exact && b.exact) {
        long long r = a.i - b.i;
        if (r <= N3G_SAFE_INT && r >= -N3G_SAFE_INT)
            return n3g_i64_exact(r);
    }
    return n3g_isub_slow(a, b);
}
static N3GI64 n3g_imul_slow(N3GI64 a, N3GI64 b) {
    return n3g_i64_wrap(n3g_i64_double(a) * n3g_i64_double(b));
}
N3G_HOT N3GI64 n3g_imul(N3GI64 a, N3GI64 b) {
    /* Small operands: product provably inside the safe bound
     * (hosted counterpart, matmul pair path). */
    if (a.exact && b.exact &&
        (unsigned long long)(a.i + 94906265LL) <= 189812530ULL &&
        (unsigned long long)(b.i + 94906265LL) <= 189812530ULL)
        return n3g_i64_exact(a.i * b.i);
    if (a.exact && b.exact) {
#if defined(__SIZEOF_INT128__)
        __int128 r = (__int128)a.i * (__int128)b.i;
        if (r <= (__int128)N3G_SAFE_INT && r >= -(__int128)N3G_SAFE_INT)
            return n3g_i64_exact((long long)r);
#else
        long long x = a.i < 0 ? -a.i : a.i, y = b.i < 0 ? -b.i : b.i;
        if (y == 0 || x <= N3G_SAFE_INT / y)
            return n3g_i64_exact(a.i * b.i);
#endif
    }
    return n3g_imul_slow(a, b);
}
static inline N3GI64 n3g_ineg(N3GI64 a) {
    if (a.exact) return n3g_i64_exact(-a.i);
    return n3g_i64_wrap(-a.d);
}
static inline N3GI64 n3g_iabs(N3GI64 a) {
    if (a.exact) return n3g_i64_exact(a.i < 0 ? -a.i : a.i);
    return n3g_i64_wrap(fabs(a.d));
}
static N3GI64 n3g_imod_slow(N3GI64 a, N3GI64 b) {
    return n3g_i64_wrap(n3g_mod_fast(n3g_i64_double(a),
                                     n3g_i64_double(b)));
}
static inline N3GI64 n3g_imod(N3GI64 a, N3GI64 b) {
    if (a.exact && b.exact) {
        if (b.i == 0) n3g_error("modulo by zero");
        return n3g_i64_exact(a.i % b.i);
    }
    return n3g_imod_slow(a, b);
}
static long long n3g_iadd_checked_slow(N3GI64 a, N3GI64 b) {
    return n3g_i64_value(n3g_iadd_slow(a, b));
}
static inline long long n3g_iadd_checked(N3GI64 a, N3GI64 b) {
    if (a.exact && b.exact) {
        long long r = a.i + b.i;
        if (r <= N3G_SAFE_INT && r >= -N3G_SAFE_INT) return r;
    }
    return n3g_iadd_checked_slow(a, b);
}
static long long n3g_isub_checked_slow(N3GI64 a, N3GI64 b) {
    return n3g_i64_value(n3g_isub_slow(a, b));
}
static inline long long n3g_isub_checked(N3GI64 a, N3GI64 b) {
    if (a.exact && b.exact) {
        long long r = a.i - b.i;
        if (r <= N3G_SAFE_INT && r >= -N3G_SAFE_INT) return r;
    }
    return n3g_isub_checked_slow(a, b);
}
static long long n3g_imul_checked_slow(N3GI64 a, N3GI64 b) {
    return n3g_i64_value(n3g_imul_slow(a, b));
}
static inline long long n3g_imul_checked(N3GI64 a, N3GI64 b) {
    if (a.exact && b.exact) {
#if defined(__SIZEOF_INT128__)
        __int128 r = (__int128)a.i * (__int128)b.i;
        if (r <= (__int128)N3G_SAFE_INT && r >= -(__int128)N3G_SAFE_INT)
            return (long long)r;
#else
        long long x = a.i < 0 ? -a.i : a.i, y = b.i < 0 ? -b.i : b.i;
        if (y == 0 || x <= N3G_SAFE_INT / y) return a.i * b.i;
#endif
    }
    return n3g_imul_checked_slow(a, b);
}
static inline long long n3g_iadd_checked_ll(long long a, long long b) {
    long long r = a + b;
    if (r <= N3G_SAFE_INT && r >= -N3G_SAFE_INT) return r;
    return n3g_iadd_checked_slow(n3g_i64_exact(a), n3g_i64_exact(b));
}
static inline long long n3g_isub_checked_ll(long long a, long long b) {
    long long r = a - b;
    if (r <= N3G_SAFE_INT && r >= -N3G_SAFE_INT) return r;
    return n3g_isub_checked_slow(n3g_i64_exact(a), n3g_i64_exact(b));
}
static inline long long n3g_imul_checked_ll(long long a, long long b) {
#if defined(__SIZEOF_INT128__)
    __int128 r = (__int128)a * (__int128)b;
    if (r <= (__int128)N3G_SAFE_INT && r >= -(__int128)N3G_SAFE_INT)
        return (long long)r;
#else
    long long x = a < 0 ? -a : a, y = b < 0 ? -b : b;
    if (y == 0 || x <= N3G_SAFE_INT / y) return a * b;
#endif
    return n3g_imul_checked_slow(n3g_i64_exact(a), n3g_i64_exact(b));
}
N3G_HOT long long n3g_iadd_checked_ll_hi(long long a,
                                               long long b) {
    long long r = a + b;
    if (r <= N3G_SAFE_INT) return r;
    return n3g_iadd_checked_slow(n3g_i64_exact(a), n3g_i64_exact(b));
}
static inline long long n3g_iadd_checked_ll_lo(long long a,
                                               long long b) {
    long long r = a + b;
    if (r >= -N3G_SAFE_INT) return r;
    return n3g_iadd_checked_slow(n3g_i64_exact(a), n3g_i64_exact(b));
}
static inline long long n3g_isub_checked_ll_hi(long long a,
                                               long long b) {
    long long r = a - b;
    if (r <= N3G_SAFE_INT) return r;
    return n3g_isub_checked_slow(n3g_i64_exact(a), n3g_i64_exact(b));
}
static inline long long n3g_isub_checked_ll_lo(long long a,
                                               long long b) {
    long long r = a - b;
    if (r >= -N3G_SAFE_INT) return r;
    return n3g_isub_checked_slow(n3g_i64_exact(a), n3g_i64_exact(b));
}
static inline long long n3g_imul_checked_ll_hi(long long a,
                                               long long b) {
#if defined(__SIZEOF_INT128__)
    __int128 r = (__int128)a * (__int128)b;
    if (r <= (__int128)N3G_SAFE_INT) return (long long)r;
#else
    if (a == 0 || b == 0) return 0;
    if ((a > 0) == (b > 0)) {
        long long x = a < 0 ? -a : a, y = b < 0 ? -b : b;
        if (x <= N3G_SAFE_INT / y) return a * b;
    } else return a * b;
#endif
    return n3g_imul_checked_slow(n3g_i64_exact(a), n3g_i64_exact(b));
}
static inline long long n3g_imul_checked_ll_lo(long long a,
                                               long long b) {
#if defined(__SIZEOF_INT128__)
    __int128 r = (__int128)a * (__int128)b;
    if (r >= -(__int128)N3G_SAFE_INT) return (long long)r;
#else
    if (a == 0 || b == 0) return 0;
    if ((a > 0) != (b > 0)) {
        long long x = a < 0 ? -a : a, y = b < 0 ? -b : b;
        if (x <= N3G_SAFE_INT / y) return a * b;
    } else return a * b;
#endif
    return n3g_imul_checked_slow(n3g_i64_exact(a), n3g_i64_exact(b));
}
N3G_HOT N3GI64 n3g_i64_from_number(N3GValue v) {
    if (v.kind != N3G_NUMBER) n3g_error("expected a number");
    return n3g_i64_wrap(v.as.number);
}
static inline N3GI64 n3g_iadd_boxed(N3GI64 a, N3GValue b) {
    return n3g_iadd(a, n3g_i64_from_number(b));
}
static inline N3GI64 n3g_isub_boxed(N3GI64 a, N3GValue b) {
    return n3g_isub(a, n3g_i64_from_number(b));
}
static inline N3GI64 n3g_isub_boxed_r(N3GValue a, N3GI64 b) {
    return n3g_isub(n3g_i64_from_number(a), b);
}
static inline N3GI64 n3g_imul_boxed(N3GI64 a, N3GValue b) {
    return n3g_imul(a, n3g_i64_from_number(b));
}
static inline N3GI64 n3g_iadd_boxed_r(N3GValue a, N3GI64 b) {
    return n3g_iadd(n3g_i64_from_number(a), b);
}
static inline N3GI64 n3g_imul_boxed_r(N3GValue a, N3GI64 b) {
    return n3g_imul(n3g_i64_from_number(a), b);
}
static inline long long n3g_iadd_checked_boxed(N3GI64 a, N3GValue b) {
    return n3g_iadd_checked(a, n3g_i64_from_number(b));
}
static inline long long n3g_isub_checked_boxed(N3GI64 a, N3GValue b) {
    return n3g_isub_checked(a, n3g_i64_from_number(b));
}
static inline long long n3g_isub_checked_boxed_r(N3GValue a,
                                                 N3GI64 b) {
    return n3g_isub_checked(n3g_i64_from_number(a), b);
}
static inline long long n3g_imul_checked_boxed(N3GI64 a, N3GValue b) {
    return n3g_imul_checked(a, n3g_i64_from_number(b));
}
static inline long long n3g_iadd_checked_boxed_r(N3GValue a,
                                                 N3GI64 b) {
    return n3g_iadd_checked(n3g_i64_from_number(a), b);
}
static inline long long n3g_imul_checked_boxed_r(N3GValue a,
                                                 N3GI64 b) {
    return n3g_imul_checked(n3g_i64_from_number(a), b);
}
N3G_HOT void n3g_enter_depth_at(int depth, const char* name,
                                      const char* file, int line) {
    if (depth >= 256) n3g_error("recursion depth exceeded");
    n3g_legacy_desc[depth] = (N3GFrameDesc){name, file, line, 0, 0};
    n3g_frames[depth].desc = &n3g_legacy_desc[depth];
    n3g_frame_line[depth] = line;
    n3g_call_depth = depth + 1;
}
N3G_HOT void n3g_enter_depth_desc(int depth,
                                  const N3GFrameDesc* desc) {
    if (depth >= 256) n3g_error("recursion depth exceeded");
    n3g_frames[depth].desc = desc;
    n3g_frame_line[depth] = desc->line;
    n3g_call_depth = depth + 1;
}
static inline void n3g_enter_depth(int depth, const char* name) {
    n3g_enter_depth_at(depth, name, 0, 0);
}
N3G_HOT long long n3g_leave_i64_depth(int depth, long long v) {
    n3g_call_depth = depth; return v;
}
static inline double n3g_leave_double_depth(int depth, double v) {
    n3g_call_depth = depth; return v;
}
static inline int n3g_leave_bool_depth(int depth, int v) {
    n3g_call_depth = depth; return !!v;
}
static inline long long n3g_leave_i64(long long v) {
    if (n3g_call_depth <= 0) n3g_error("return outside function");
    { N3GFrame* fr = &n3g_frames[--n3g_call_depth];
      fr->locals = 0; fr->temps = 0; }
    return v;
}
static inline long long n3g_leave_i64_fast(long long v) {
    if (n3g_call_depth <= 0) n3g_error("return outside function");
    n3g_call_depth--; return v;
}
static inline double n3g_leave_double_fast(double v) {
    if (n3g_call_depth <= 0) n3g_error("return outside function");
    n3g_call_depth--; return v;
}
static inline int n3g_leave_bool_fast(int v) {
    if (n3g_call_depth <= 0) n3g_error("return outside function");
    n3g_call_depth--; return !!v;
}
static inline int n3g_count_loop_ok(long long acc, long long i,
                                    long long n, long long step,
                                    int lt) {
    if (lt ? i >= n : i > n) return 1;
    long long count = lt ? (n - 1 - i) / step + 1 : (n - i) / step + 1;
    long long final_i = i + count * step;
    if (final_i > N3G_SAFE_INT) return 0;
    long long ai = i < 0 ? -i : i, an = n < 0 ? -n : n;
    long long maxterm = ai > an ? ai : an;
    long long room = N3G_SAFE_INT - (acc < 0 ? -acc : acc);
    if (maxterm > 0 && count > room / maxterm) return 0;
    return 1;
}
static inline int n3g_count_loop_ok_k(long long acc, long long i,
                                      long long n, long long step,
                                      int lt, long long factor) {
    if (lt ? i >= n : i > n) return 1;
    long long count = lt ? (n - 1 - i) / step + 1 : (n - i) / step + 1;
    long long final_i = i + count * step;
    if (final_i > N3G_SAFE_INT) return 0;
    long long ai = i < 0 ? -i : i, an = n < 0 ? -n : n;
    long long maxterm = ai > an ? ai : an;
    long long room = (N3G_SAFE_INT - (acc < 0 ? -acc : acc)) / factor;
    if (maxterm > 0 && count > room / maxterm) return 0;
    return 1;
}
static inline double n3g_sqrt_d(double x) {
    if (x < 0) n3g_error("sqrt negative");
    return __builtin_sqrt(x);
}
static inline double n3g_pow_d(double x, double y) {
    /* Declared subset limit: integer exponent only (no libm). */
    if (y == 0) return 1;
    if (x == 0) {
        if (y < 0) n3g_error("pow: zero to negative power");
        return 0;
    }
    if (x < 0 && trunc(y) != y)
        n3g_error("pow: negative base, non-integer exponent");
    if (trunc(y) != y || y > 1000000 || y < -1000000)
        n3g_error("pow: freestanding profile needs integer exponent");
    long long e = (long long)y;
    double r = 1, base = x;
    long long k = e < 0 ? -e : e;
    while (k) {
        if (k & 1) r *= base;
        base *= base;
        k >>= 1;
        if (!n3f_isfinite(r) || !n3f_isfinite(base))
            n3g_error("pow overflow");
    }
    if (e < 0) r = 1.0 / r;
    if (!n3f_isfinite(r)) n3g_error("pow overflow");
    return r;
}

/* ---- collections / operators / print ---- */
static inline const char* n3g_type(N3GValue v) {
    const char* names[] = {"nil", "num", "bool", "str",
                           "list", "map", "record", "fn"};
    return v.kind == N3G_RECORD ? v.as.record->nominal_type
                                : names[v.kind];
}
static void n3g_printvalue(N3GValue v) {
    char buf[48];
    switch (v.kind) {
    case N3G_NIL: n3f_puts(1, "nil"); break;
    case N3G_NUMBER:
        n3f_write_all(1, buf, n3f_format_g15(buf, v.as.number));
        break;
    case N3G_BOOLEAN: n3f_puts(1, v.as.boolean ? "true" : "false");
        break;
    case N3G_STRING: n3f_puts(1, v.as.str); break;
    case N3G_LIST: {
        n3f_puts(1, "<list:");
        size_t len = v.as.list->len; char rev[24]; int rn = 0;
        if (!len) rev[rn++] = '0';
        while (len) { rev[rn++] = (char)('0' + len % 10); len /= 10; }
        while (rn) { char c = rev[--rn]; n3f_write_all(1, &c, 1); }
        n3f_puts(1, ">");
        break;
    }
    case N3G_MAP: {
        n3f_puts(1, "<map:");
        size_t len = v.as.map->len; char rev[24]; int rn = 0;
        if (!len) rev[rn++] = '0';
        while (len) { rev[rn++] = (char)('0' + len % 10); len /= 10; }
        while (rn) { char c = rev[--rn]; n3f_write_all(1, &c, 1); }
        n3f_puts(1, ">");
        break;
    }
    case N3G_RECORD:
        n3f_puts(1, "<"); n3f_puts(1, v.as.record->nominal_type);
        n3f_puts(1, ">");
        break;
    case N3G_FUNCTION: n3f_puts(1, "<fn>"); break;
    }
}
static char* n3g_text(N3GValue v) {
    if (v.kind == N3G_STRING) return n3g_copy(v.as.str);
    char buf[96];
    if (v.kind == N3G_NUMBER) n3f_format_g15(buf, v.as.number);
    else if (v.kind == N3G_BOOLEAN) {
        const char* s = v.as.boolean ? "true" : "false";
        size_t i = 0; while (s[i]) { buf[i] = s[i]; ++i; } buf[i] = 0;
    } else if (v.kind == N3G_NIL) {
        buf[0] = 'n'; buf[1] = 'i'; buf[2] = 'l'; buf[3] = 0;
    } else {
        size_t p = 0; buf[p++] = '<';
        const char* t = n3g_type(v);
        while (*t) buf[p++] = *t++;
        buf[p++] = '>'; buf[p] = 0;
    }
    return n3g_copy(buf);
}
static int n3g_equal(N3GValue a, N3GValue b) {
    if (a.kind != b.kind) return 0;
    switch (a.kind) {
    case N3G_NIL: return 1;
    case N3G_NUMBER: return a.as.number == b.as.number;
    case N3G_BOOLEAN: return a.as.boolean == b.as.boolean;
    case N3G_STRING: return n3f_strcmp(a.as.str, b.as.str) == 0;
    case N3G_LIST: return a.as.list == b.as.list;
    case N3G_MAP: return a.as.map == b.as.map;
    case N3G_RECORD: return a.as.record == b.as.record;
    case N3G_FUNCTION:
        return a.as.function == b.as.function ||
            (a.as.function->id < 0 &&
             a.as.function->id == b.as.function->id);
    }
    return 0;
}
static N3GValue n3g_unary(const char* op, N3GValue a) {
    if (!n3f_strcmp(op, "!")) return n3g_bool(!n3g_truth(a));
    if (!n3f_strcmp(op, "-")) return n3g_num(-n3g_number(a));
    n3g_error("unknown unary operator");
    return n3g_nil();
}
static N3GValue n3g_binary(const char* op, N3GValue a, N3GValue b) {
    if (!n3f_strcmp(op, "==")) return n3g_bool(n3g_equal(a, b));
    if (!n3f_strcmp(op, "!=")) return n3g_bool(!n3g_equal(a, b));
    if (!n3f_strcmp(op, "+") && a.kind == N3G_STRING &&
        b.kind == N3G_STRING) {
        size_t x = n3f_strlen(a.as.str), y = n3f_strlen(b.as.str);
        if (!x) return b;
        if (!y) return a;
        char* p = (char*)n3g_malloc(x + y + 1);
        memcpy(p, a.as.str, x);
        memcpy(p + x, b.as.str, y + 1);
        return n3g_str(p);
    }
    if ((!n3f_strcmp(op, "<") || !n3f_strcmp(op, "<=") ||
         !n3f_strcmp(op, ">") || !n3f_strcmp(op, ">=")) &&
        a.kind == N3G_STRING && b.kind == N3G_STRING) {
        int c = n3f_strcmp(a.as.str, b.as.str);
        return n3g_bool(!n3f_strcmp(op, "<") ? c < 0 :
                        !n3f_strcmp(op, "<=") ? c <= 0 :
                        !n3f_strcmp(op, ">") ? c > 0 : c >= 0);
    }
    double x = n3g_number(a), y = n3g_number(b);
    if (!n3f_strcmp(op, "+")) return n3g_num(x + y);
    if (!n3f_strcmp(op, "-")) return n3g_num(x - y);
    if (!n3f_strcmp(op, "*")) return n3g_num(x * y);
    if (!n3f_strcmp(op, "/")) {
        if (y == 0) n3g_error("division by zero");
        return n3g_num(x / y);
    }
    if (!n3f_strcmp(op, "%")) {
        if (y == 0) n3g_error("modulo by zero");
        if (floor(x) != x || floor(y) != y)
            n3g_error("modulo needs integers");
        return n3g_num(n3f_fmod(x, y));
    }
    if (!n3f_strcmp(op, "<")) return n3g_bool(x < y);
    if (!n3f_strcmp(op, "<=")) return n3g_bool(x <= y);
    if (!n3f_strcmp(op, ">")) return n3g_bool(x > y);
    if (!n3f_strcmp(op, ">=")) return n3g_bool(x >= y);
    n3g_error("unknown binary operator");
    return n3g_nil();
}
static inline void n3g_push(N3GValue list, N3GValue item) {
    if (list.kind != N3G_LIST) n3g_error("push requires list");
    N3GList* l = list.as.list;
    if (l->len >= 1000000u) n3g_error("list too large");
    if (l->len == l->cap) {
        size_t cap = l->cap ? l->cap * 2 : 8;
        if (cap > 1000000u) cap = 1000000u;
        N3GValue* p =
            (N3GValue*)n3g_malloc(cap * sizeof(N3GValue));
        if (l->len) memcpy(p, l->data, l->len * sizeof(N3GValue));
        l->data = p; l->cap = cap;
    }
    l->data[l->len++] = item;
}
N3G_HOT N3GValue n3g_get(N3GValue collection, N3GValue key) {
    if (collection.kind == N3G_LIST) {
        size_t i = n3g_index(key);
        if (i >= collection.as.list->len)
            n3g_error("list index out of bounds");
        return collection.as.list->data[i];
    }
    if (collection.kind == N3G_MAP) {
        const char* k = n3g_string(key);
        for (size_t i = 0; i < collection.as.map->len; ++i)
            if (collection.as.map->keys[i] == k ||
                !n3f_strcmp(collection.as.map->keys[i], k))
                return collection.as.map->values[i];
        return n3g_nil();
    }
    n3g_error("indexing requires list or map");
    return n3g_nil();
}
static inline void n3g_set(N3GValue collection, N3GValue key,
                           N3GValue value) {
    if (collection.kind == N3G_LIST) {
        size_t i = n3g_index(key);
        if (i >= collection.as.list->len)
            n3g_error("list index out of bounds");
        collection.as.list->data[i] = value;
        return;
    }
    if (collection.kind == N3G_MAP) {
        const char* k = n3g_string(key);
        N3GMap* m = collection.as.map;
        for (size_t i = 0; i < m->len; ++i)
            if (m->keys[i] == k || !n3f_strcmp(m->keys[i], k)) {
                m->values[i] = value; return;
            }
        if (m->len >= 1000000u) n3g_error("map too large");
        if (m->len == m->cap) {
            size_t cap = m->cap ? m->cap * 2 : 8;
            if (cap > 1000000u) cap = 1000000u;
            const char** ks =
                (const char**)n3g_malloc(cap * sizeof(char*));
            N3GValue* vs =
                (N3GValue*)n3g_malloc(cap * sizeof(N3GValue));
            if (m->len) {
                memcpy(ks, m->keys, m->len * sizeof(char*));
                memcpy(vs, m->values, m->len * sizeof(N3GValue));
            }
            m->keys = ks; m->values = vs; m->cap = cap;
        }
        m->keys[m->len] = k; m->values[m->len] = value; m->len++;
        return;
    }
    n3g_error("set requires list or map");
}
static inline N3GValue n3g_b_push(N3GValue list, N3GValue item) {
    n3g_push(list, item); return list;
}
static inline N3GValue n3g_b_set(N3GValue c, N3GValue k,
                                 N3GValue v) {
    n3g_set(c, k, v); return c;
}
static inline N3GValue n3g_b_len(N3GValue a) {
    if (a.kind == N3G_LIST) return n3g_num((double)a.as.list->len);
    if (a.kind == N3G_MAP) return n3g_num((double)a.as.map->len);
    if (a.kind == N3G_STRING)
        return n3g_num((double)n3f_strlen(a.as.str));
    n3g_error("len requires str/list/map");
    return n3g_nil();
}
static inline double n3g_len_d(N3GValue a) {
    if (a.kind == N3G_LIST) return (double)a.as.list->len;
    if (a.kind == N3G_MAP) return (double)a.as.map->len;
    if (a.kind == N3G_STRING) return (double)n3f_strlen(a.as.str);
    n3g_error("len requires str/list/map");
    return 0;
}
static inline long long n3g_len_i(N3GValue a) {
    if (a.kind == N3G_LIST) return (long long)a.as.list->len;
    if (a.kind == N3G_MAP) return (long long)a.as.map->len;
    if (a.kind == N3G_STRING) return (long long)n3f_strlen(a.as.str);
    n3g_error("len requires str/list/map");
    return 0;
}
N3G_HOT N3GValue n3g_list_get_d(N3GValue collection,
                                      double index) {
    if (collection.kind != N3G_LIST)
        n3g_error("indexing requires list or map");
    if (index < 0 || index > 10000000) n3g_error("invalid index");
    if ((size_t)index >= collection.as.list->len)
        n3g_error("list index out of bounds");
    return collection.as.list->data[(size_t)index];
}
N3G_HOT N3GValue n3g_list_get_i(N3GValue collection,
                                      N3GI64 index) {
    /* Fast path + original-check replay, hosted counterpart:
     * unsigned bounds compare folds the negative check, the
     * 1e6 list-length cap keeps i in the 1e7 valid domain. */
    if (index.exact && collection.kind == N3G_LIST &&
        (size_t)index.i < collection.as.list->len)
        return collection.as.list->data[(size_t)index.i];
    if (!index.exact) return n3g_list_get_d(collection, index.d);
    if (collection.kind != N3G_LIST)
        n3g_error("indexing requires list or map");
    if (index.i < 0 || index.i > 10000000)
        n3g_error("invalid index");
    n3g_error("list index out of bounds");
    return n3g_nil(); /* unreachable: n3g_error does not return */
}
/* Exact/small int element extraction, hosted counterparts
 * (magic integrality test inside its |d|<=2^51 safe bound;
 * anything else misses and the caller replays the original
 * boxed extraction). */
N3G_HOT int n3g_value_exact_i64(N3GValue v, long long* out) {
    if (v.kind != N3G_NUMBER) return 0;
    double d = v.as.number;
    unsigned long long bits;
    memcpy(&bits, &d, sizeof(bits));
    if ((bits & 0x7fffffffffffffffull) > 0x4320000000000000ull)
        return 0;
    if ((d + 6755399441055744.0) - 6755399441055744.0 != d)
        return 0;
    *out = (long long)d;
    return 1;
}
N3G_HOT int n3g_value_small_i64(N3GValue v, long long* out) {
    if (v.kind != N3G_NUMBER) return 0;
    double d = v.as.number;
    unsigned long long bits;
    memcpy(&bits, &d, sizeof(bits));
    if ((bits & 0x7fffffffffffffffull) > 0x4196a09e64000000ull)
        return 0;
    if ((d + 6755399441055744.0) - 6755399441055744.0 != d)
        return 0;
    *out = (long long)d;
    return 1;
}
static inline long long n3g_list_get_i_int(N3GValue collection,
                                           N3GI64 index) {
    long long i;
    if (index.exact && collection.kind == N3G_LIST &&
        (size_t)index.i < collection.as.list->len &&
        n3g_value_exact_i64(
            collection.as.list->data[(size_t)index.i], &i))
        return i;
    return n3g_check_int_i64(n3g_list_get_i(collection, index));
}
N3G_HOT N3GI64 n3g_list_get_i_pair(N3GValue collection,
                                         N3GI64 index) {
    long long i;
    if (index.exact && collection.kind == N3G_LIST &&
        (size_t)index.i < collection.as.list->len &&
        n3g_value_exact_i64(
            collection.as.list->data[(size_t)index.i], &i))
        return n3g_i64_exact(i);
    return n3g_i64_from_number(n3g_list_get_i(collection, index));
}
/* Blocco D proved-integer get/set on a collection of unknown
 * kind, freestanding counterparts: list fast path identical to
 * the hosted runtime, other kinds fall back to n3g_get/n3g_b_set
 * so map keys and error messages are unchanged. */
N3G_HOT N3GValue n3g_get_i(N3GValue collection,
                                 N3GI64 index) {
    if (index.exact && collection.kind == N3G_LIST &&
        (size_t)index.i < collection.as.list->len)
        return collection.as.list->data[(size_t)index.i];
    if (collection.kind == N3G_LIST)
        return n3g_list_get_i(collection, index);
    return n3g_get(collection,
                   n3g_num(index.exact ? (double)index.i
                                       : index.d));
}
N3G_HOT N3GI64 n3g_get_i_pair(N3GValue collection,
                                    N3GI64 index) {
    long long i;
    if (index.exact && collection.kind == N3G_LIST &&
        (size_t)index.i < collection.as.list->len &&
        n3g_value_exact_i64(
            collection.as.list->data[(size_t)index.i], &i))
        return n3g_i64_exact(i);
    return n3g_i64_from_number(n3g_get_i(collection, index));
}
static inline long long n3g_get_i_int(N3GValue collection,
                                      N3GI64 index) {
    long long i;
    if (index.exact && collection.kind == N3G_LIST &&
        (size_t)index.i < collection.as.list->len &&
        n3g_value_exact_i64(
            collection.as.list->data[(size_t)index.i], &i))
        return i;
    return n3g_check_int_i64(n3g_get_i(collection, index));
}
/* Boxed left times unknown-kind load, hosted counterpart:
 * small-exact fast path, fallback loads right first and only
 * then extracts both sides (error precedence unchanged). */
N3G_HOT N3GI64 n3g_mul_boxed_get_i(N3GValue left,
                                   N3GValue collection,
                                   N3GI64 index) {
    long long x, y;
    if (left.kind != N3G_NUMBER)
        n3g_error("expected a number");
    if (index.exact && collection.kind == N3G_LIST &&
        (size_t)index.i < collection.as.list->len &&
        n3g_value_small_i64(left, &x) &&
        n3g_value_small_i64(
            collection.as.list->data[(size_t)index.i], &y))
        return n3g_i64_exact(x * y);
    N3GValue right = n3g_get_i(collection, index);
    return n3g_imul(n3g_i64_from_number(left),
                    n3g_i64_from_number(right));
}
static inline N3GValue n3g_b_set_i(N3GValue collection,
                                   N3GI64 index, N3GValue value) {
    if (collection.kind == N3G_LIST) {
        if (!index.exact)
            return n3g_b_set(collection, n3g_num(index.d), value);
        if (index.i < 0 || index.i > 10000000)
            n3g_error("invalid index");
        if ((size_t)index.i >= collection.as.list->len)
            n3g_error("list index out of bounds");
        collection.as.list->data[(size_t)index.i] = value;
        return collection;
    }
    return n3g_b_set(collection,
                     n3g_num(index.exact ? (double)index.i
                                         : index.d),
                     value);
}
static inline int n3g_has_b(N3GValue map, N3GValue key) {
    if (map.kind != N3G_MAP) n3g_error("has requires map and key");
    const char* k = n3g_string(key);
    for (size_t i = 0; i < map.as.map->len; ++i)
        if (map.as.map->keys[i] == k ||
            !n3f_strcmp(map.as.map->keys[i], k))
            return 1;
    return 0;
}
static inline int n3g_contains_b(N3GValue a, N3GValue b) {
    return n3f_strstr(n3g_string(a), n3g_string(b)) != NULL;
}
static N3GValue n3g_fn_new(N3GValue id, N3GValue arity, N3GValue env) {
    if (id.kind != N3G_NUMBER || arity.kind != N3G_NUMBER ||
        env.kind != N3G_LIST)
        n3g_error("invalid function value construction");
    N3GValue v = n3g_nil(); v.kind = N3G_FUNCTION;
    v.as.function = (N3GFunction*)n3g_malloc(sizeof(N3GFunction));
    v.as.function->id = (int)id.as.number;
    v.as.function->arity = (int)arity.as.number;
    v.as.function->env = env;
    return v;
}
N3G_HOT N3GValue n3g_fn_id(N3GValue f, N3GValue argc) {
    if (f.kind != N3G_FUNCTION)
        n3g_error("call requires a function value");
    if (argc.kind != N3G_NUMBER ||
        (int)argc.as.number != f.as.function->arity)
        n3g_error("function arity mismatch");
    return n3g_num(f.as.function->id < 0 ? -f.as.function->id - 1
                                         : f.as.function->id);
}
N3G_HOT N3GValue n3g_fn_env(N3GValue f) {
    if (f.kind != N3G_FUNCTION)
        n3g_error("call requires a function value");
    return f.as.function->env;
}
static N3GValue n3g_record_create(const char* nominal, int count,
        const char* const* names, const char* const* types,
        const N3GValue* values) {
    if (count < 1 || count > 24)
        n3g_error("invalid record constructor size");
    N3GValue v = n3g_nil(); v.kind = N3G_RECORD;
    v.as.record = (N3GRecord*)n3g_malloc(sizeof(N3GRecord));
    N3GRecord* r = v.as.record;
    r->nominal_type = nominal; r->len = (size_t)count;
    r->fields = (const char**)n3g_malloc((size_t)count * sizeof(char*));
    r->types = (const char**)n3g_malloc((size_t)count * sizeof(char*));
    r->values =
        (N3GValue*)n3g_malloc((size_t)count * sizeof(N3GValue));
    for (int i = 0; i < count; ++i) {
        r->fields[i] = names[i]; r->types[i] = types[i];
        r->values[i] = n3g_typed(values[i], types[i]);
    }
    return v;
}
static size_t n3g_record_index(N3GValue v, const char* field) {
    if (v.kind != N3G_RECORD) n3g_error("field access requires record");
    /* Pointer equality first (pooled literals in the generated
       TU), exact strcmp scan on a miss: see the general runtime. */
    for (size_t i = 0; i < v.as.record->len; ++i)
        if (v.as.record->fields[i] == field ||
            !n3f_strcmp(v.as.record->fields[i], field)) return i;
    n3g_error("unknown record field");
    return 0;
}
static N3GValue n3g_record_get(N3GValue v, const char* field) {
    return v.as.record->values[n3g_record_index(v, field)];
}
static void n3g_record_set(N3GValue v, const char* field,
                           N3GValue value) {
    size_t i = n3g_record_index(v, field);
    v.as.record->values[i] = n3g_typed(value, v.as.record->types[i]);
}

/* ---- program args / result maps / parse ---- */
static void n3g_set_program_args(int argc, char** argv) {
    N3GValue result = n3g_list();
    for (int i = 1; i < argc; ++i)
        n3g_push(result, n3g_str(n3g_copy(argv[i])));
    n3g_program_args = result;
}
static N3GValue n3g_io_result(int ok, N3GValue value,
                              const char* error) {
    N3GValue result = n3g_map_cap(4);
    n3g_set(result, n3g_str("ok"), n3g_bool(ok));
    n3g_set(result, n3g_str("value"), ok ? value : n3g_nil());
    n3g_set(result, n3g_str("error"),
            ok ? n3g_nil() : n3g_str(error));
    return result;
}
static N3GValue n3g_try_parse_int(const char* value) {
    const unsigned char* s = (const unsigned char*)value;
    int negative = 0;
    if (*s == '-' || *s == '+') { negative = (*s == '-'); ++s; }
    if (!*s) return n3g_io_result(0, n3g_nil(), "invalid_integer");
    const uint64_t limit = 9007199254740991ULL;
    uint64_t number = 0;
    while (*s) {
        if (*s < '0' || *s > '9')
            return n3g_io_result(0, n3g_nil(), "invalid_integer");
        unsigned digit = (unsigned)(*s - '0');
        if (number > (limit - digit) / 10u)
            return n3g_io_result(0, n3g_nil(), "out_of_range");
        number = number * 10u + digit;
        ++s;
    }
    double n = (double)number;
    return n3g_io_result(1, n3g_num(negative ? -n : n), NULL);
}

/* Cinque-b: native JSON parser behind std parse_json, freestanding
 * variant (internal
 * primitive __json_parse, no new public builtin: the 92-name
 * surface is unchanged). Semantics are exactly the former
 * std/json.n3 interpreted parser, which remains the specification:
 * strict grammar (no trailing commas/comments, no leading zeros
 * or plus sign, raw control bytes in strings invalid), duplicate
 * object keys keep the last value at the first insertion position,
 * \uXXXX with surrogate pairs decoded to UTF-8, raw string bytes
 * accepted iff printable ASCII or a supported UTF-8 byte
 * (128..191, 194..244; no UTF-8 sequence validation, as before),
 * nesting value depth > 64 is "too_deep", a \u escape for an
 * unrepresentable control (NUL and controls except tab/LF/CR, and
 * DEL) or \b/\f is "unsupported_byte", everything else malformed
 * is "invalid_json". Numbers keep at most 19 significant digits
 * and scale by repeated multiply/divide by 10 exactly as the std
 * parser did, so results are bit-identical to it (overflow is
 * "invalid_json", underflow gives 0, -0 gives +0). Resource
 * limits are the existing defined ones: list/map entry cap
 * 1,000,000 and the arena budget charges every allocation
 * (n3g_malloc), so hostile input ends in the defined
 * memory-budget error, never a crash or hang: work is linear in
 * the input length and recursion depth is capped at 65. */
typedef struct {
    const unsigned char* s;
    size_t n, pos;
    int err; /* 1 invalid_json, 2 too_deep, 3 unsupported_byte */
    int escaped; /* last string scan saw a backslash escape */
} N3GJson;
static void n3g_json_ws(N3GJson* p){
    while(p->pos<p->n){
        unsigned char c=p->s[p->pos];
        if(c!=' '&&c!='\t'&&c!='\n'&&c!='\r')break;
        p->pos++;
    }
}
static int n3g_json_hex4(N3GJson* p){
    int v=0;
    for(int i=0;i<4;i++){
        if(p->pos>=p->n)return -1;
        unsigned char c=p->s[p->pos];
        int d;
        if(c>='0'&&c<='9')d=c-'0';
        else if(c>='a'&&c<='f')d=c-'a'+10;
        else if(c>='A'&&c<='F')d=c-'A'+10;
        else return -1;
        v=v*16+d;
        p->pos++;
    }
    return v;
}
/* Scan one string literal (cursor on the opening quote). With
 * out==NULL only validate and count decoded bytes; with out set,
 * also write them (the caller allocated exactly the counted
 * length, so no scratch buffer is charged to the budget).
 * Returns decoded length, or (size_t)-1 with p->err set. On
 * success the cursor is past the closing quote. */
static size_t n3g_json_string_scan(N3GJson* p,char* out){
    size_t i=p->pos+1,outlen=0;
    p->escaped=0;
    for(;;){
        if(i>=p->n){p->err=1;return (size_t)-1;}
        unsigned char c=p->s[i];
        if(c=='"'){p->pos=i+1;return outlen;}
        if(c!='\\'){
            int ok=(c>=32&&c<=126)||
                   (c>=128&&c<=191)||(c>=194&&c<=244);
            if(!ok){p->err=1;return (size_t)-1;}
            if(out)out[outlen]=(char)c;
            outlen++;i++;
            continue;
        }
        p->escaped=1;
        i++;
        if(i>=p->n){p->err=1;return (size_t)-1;}
        unsigned char e=p->s[i++];
        unsigned char simple=0;
        if(e=='"'||e=='\\'||e=='/')simple=e;
        else if(e=='n')simple='\n';
        else if(e=='r')simple='\r';
        else if(e=='t')simple='\t';
        else if(e=='b'||e=='f'){p->err=3;return (size_t)-1;}
        else if(e!='u'){p->err=1;return (size_t)-1;}
        if(simple){
            if(out)out[outlen]=(char)simple;
            outlen++;
            continue;
        }
        p->pos=i;
        int cp=n3g_json_hex4(p);
        if(cp<0){p->err=1;return (size_t)-1;}
        i=p->pos;
        if(cp>=55296&&cp<=56319){
            if(i+1>=p->n||p->s[i]!='\\'||p->s[i+1]!='u'){
                p->err=1;return (size_t)-1;
            }
            p->pos=i+2;
            int lo=n3g_json_hex4(p);
            if(lo<56320||lo>57343){p->err=1;return (size_t)-1;}
            i=p->pos;
            cp=65536+(cp-55296)*1024+(lo-56320);
        }else if(cp>=56320&&cp<=57343){
            p->err=1;return (size_t)-1;
        }
        if(cp<128){
            if(!((cp>=32&&cp<=126)||cp==9||cp==10||cp==13)){
                p->err=3;return (size_t)-1;
            }
            if(out)out[outlen]=(char)cp;
            outlen++;
        }else if(cp<2048){
            if(out){
                out[outlen]=(char)(192+(cp>>6));
                out[outlen+1]=(char)(128+(cp&63));
            }
            outlen+=2;
        }else if(cp<65536){
            if(out){
                out[outlen]=(char)(224+(cp>>12));
                out[outlen+1]=(char)(128+((cp>>6)&63));
                out[outlen+2]=(char)(128+(cp&63));
            }
            outlen+=3;
        }else{
            if(out){
                out[outlen]=(char)(240+(cp>>18));
                out[outlen+1]=(char)(128+((cp>>12)&63));
                out[outlen+2]=(char)(128+((cp>>6)&63));
                out[outlen+3]=(char)(128+(cp&63));
            }
            outlen+=4;
        }
    }
}
static const char* n3g_json_string(N3GJson* p){
    size_t start=p->pos;
    size_t len=n3g_json_string_scan(p,NULL);
    if(p->err)return NULL;
    size_t end=p->pos;
    char* buf=(char*)n3g_malloc(len+1);
    if(!p->escaped){
        memcpy(buf,p->s+start+1,len);
    }else{
        p->pos=start;
        (void)n3g_json_string_scan(p,buf);
        p->pos=end;
    }
    buf[len]=0;
    return buf;
}
static N3GValue n3g_json_number(N3GJson* p){
    int neg=0;
    if(p->s[p->pos]=='-'){neg=1;p->pos++;}
    double value=0;
    int kept=0;
    long exp10=0;
    long int_digits=0;
    unsigned char first=0;
    while(p->pos<p->n&&p->s[p->pos]>='0'&&p->s[p->pos]<='9'){
        unsigned char c=p->s[p->pos++];
        int d=c-'0';
        if(int_digits==0)first=c;
        int_digits++;
        if(value!=0){
            if(kept<19){value=value*10+d;kept++;}
            else exp10++;
        }else if(d!=0){value=d;kept=1;}
    }
    if(int_digits==0||(int_digits>1&&first=='0')){
        p->err=1;return n3g_nil();
    }
    if(p->pos<p->n&&p->s[p->pos]=='.'){
        p->pos++;
        long frac_digits=0;
        while(p->pos<p->n&&p->s[p->pos]>='0'&&p->s[p->pos]<='9'){
            int d=p->s[p->pos++]-'0';
            frac_digits++;
            if(value!=0){
                if(kept<19){value=value*10+d;kept++;exp10--;}
            }else if(d!=0){value=d;kept=1;exp10--;}
            else exp10--;
        }
        if(frac_digits==0){p->err=1;return n3g_nil();}
    }
    if(p->pos<p->n&&(p->s[p->pos]=='e'||p->s[p->pos]=='E')){
        p->pos++;
        int eneg=0;
        if(p->pos<p->n&&(p->s[p->pos]=='-'||p->s[p->pos]=='+')){
            eneg=p->s[p->pos]=='-';
            p->pos++;
        }
        long e=0,edigits=0;
        while(p->pos<p->n&&p->s[p->pos]>='0'&&p->s[p->pos]<='9'){
            if(e<10000)e=e*10+(p->s[p->pos]-'0');
            edigits++;
            p->pos++;
        }
        if(edigits==0){p->err=1;return n3g_nil();}
        exp10+=eneg?-e:e;
    }
    if(value==0)return n3g_num(0);
    if(exp10>308){p->err=1;return n3g_nil();}
    double result=value;
    long step=exp10;
    while(step>0){
        if(result>1.7976931348623157e307){
            p->err=1;return n3g_nil();
        }
        result*=10;
        step--;
    }
    while(step<0){
        result/=10;
        step++;
        if(result==0)step=0;
    }
    return n3g_num(neg?-result:result);
}
static N3GValue n3g_json_value(N3GJson* p,int depth);
static N3GValue n3g_json_object(N3GJson* p,int depth){
    p->pos++; /* consume { */
    N3GValue obj=n3g_map_cap(4);
    n3g_json_ws(p);
    if(p->pos<p->n&&p->s[p->pos]=='}'){p->pos++;return obj;}
    for(;;){
        n3g_json_ws(p);
        if(p->pos>=p->n||p->s[p->pos]!='"'){
            p->err=1;return n3g_nil();
        }
        const char* key=n3g_json_string(p);
        if(p->err)return n3g_nil();
        n3g_json_ws(p);
        if(p->pos>=p->n||p->s[p->pos]!=':'){
            p->err=1;return n3g_nil();
        }
        p->pos++;
        N3GValue val=n3g_json_value(p,depth+1);
        if(p->err)return n3g_nil();
        n3g_set(obj,n3g_str(key),val);
        n3g_json_ws(p);
        if(p->pos<p->n&&p->s[p->pos]==','){p->pos++;continue;}
        if(p->pos<p->n&&p->s[p->pos]=='}'){p->pos++;return obj;}
        p->err=1;return n3g_nil();
    }
}
static N3GValue n3g_json_array(N3GJson* p,int depth){
    p->pos++; /* consume [ */
    N3GValue arr=n3g_list_cap(4);
    n3g_json_ws(p);
    if(p->pos<p->n&&p->s[p->pos]==']'){p->pos++;return arr;}
    for(;;){
        N3GValue val=n3g_json_value(p,depth+1);
        if(p->err)return n3g_nil();
        n3g_push(arr,val);
        n3g_json_ws(p);
        if(p->pos<p->n&&p->s[p->pos]==','){p->pos++;continue;}
        if(p->pos<p->n&&p->s[p->pos]==']'){p->pos++;return arr;}
        p->err=1;return n3g_nil();
    }
}
static N3GValue n3g_json_value(N3GJson* p,int depth){
    if(depth>64){p->err=2;return n3g_nil();}
    n3g_json_ws(p);
    if(p->pos>=p->n){p->err=1;return n3g_nil();}
    unsigned char c=p->s[p->pos];
    if(c=='"'){
        const char* str=n3g_json_string(p);
        if(p->err)return n3g_nil();
        return n3g_str(str);
    }
    if(c=='{')return n3g_json_object(p,depth);
    if(c=='[')return n3g_json_array(p,depth);
    if(c=='-'||(c>='0'&&c<='9'))return n3g_json_number(p);
    const char* word=NULL;
    size_t wlen=0;
    if(c=='t'){word="true";wlen=4;}
    else if(c=='f'){word="false";wlen=5;}
    else if(c=='n'){word="null";wlen=4;}
    if(!word||p->pos+wlen>p->n||
       memcmp(p->s+p->pos,word,wlen)!=0){
        p->err=1;return n3g_nil();
    }
    p->pos+=wlen;
    if(c=='t')return n3g_bool(1);
    if(c=='f')return n3g_bool(0);
    return n3g_nil();
}
static N3GValue n3g_json_parse(N3GValue input){
    const char* s=n3g_string(input);
    N3GJson p;
    p.s=(const unsigned char*)s;
    p.n=n3f_strlen(s);
    p.pos=0;p.err=0;p.escaped=0;
    N3GValue value=n3g_json_value(&p,0);
    if(!p.err){
        n3g_json_ws(&p);
        if(p.pos!=p.n)p.err=1;
    }
    if(p.err){
        const char* name=p.err==2?"too_deep":
                         p.err==3?"unsupported_byte":"invalid_json";
        return n3g_io_result(0,n3g_nil(),name);
    }
    return n3g_io_result(1,value,NULL);
}

/* Debolezze leva 2: native JSON writer behind std to_json,
 * freestanding variant (internal primitive __json_write, no new
 * public builtin: the 92-name surface is unchanged). Semantics are exactly the former
 * std/json.n3 interpreted writer, which remains the specification:
 * compact JSON, map keys in insertion order, numbers via str()
 * (%.15g, so -0 writes "-0" and 1e+20 stays valid JSON), strings
 * escape quote/backslash/tab/LF/CR and pass every supported byte
 * raw (printable ASCII, 128..191, 194..244; no UTF-8 sequence
 * validation, as before), any other byte is "unsupported_byte",
 * fn/record values are "unsupported_value", and a value nested
 * deeper than 64 (root is depth 0, cycles included, which
 * therefore terminate) is "too_deep" -- checked before the value
 * kind, after the containing map key has been escaped, exactly as
 * the std recursion ordered it. Two passes over the value: the
 * first validates and measures, the second fills one exact
 * managed string, so the only allocations are the result string
 * and map, charged to the managed/agent budgets like any other
 * (the former parts list charged far more; memory_used() and the
 * agent ops count therefore drop, the same declared shift as
 * __json_parse). Shared substructures are written out per
 * occurrence as before; a DAG whose expansion would exceed the
 * whole managed budget ends in the defined "memory budget
 * exceeded" error during measurement instead of allocating the
 * former parts list first. No GC runs inside (collection stays at
 * statement boundaries), so the input in C locals needs no roots
 * and cannot mutate between the passes. */
typedef struct {
    char* out; /* NULL on the measuring pass */
    size_t pos;
    int err; /* 2 too_deep, 3 unsupported_byte, 4 unsupported_value */
} N3GJsonWrite;
static void n3g_jsonw_bytes(N3GJsonWrite* w,const char* s,size_t n){
    if(w->err)return;
    if(n>(size_t)N3F_ARENA_BYTES-w->pos)
        n3g_error("memory budget exceeded");
    if(w->out)memcpy(w->out+w->pos,s,n);
    w->pos+=n;
}
static void n3g_jsonw_string(N3GJsonWrite* w,const char* s,size_t n){
    /* Quoted, escaped form of one string or map key. Plain runs
     * copy in bulk; only quote/backslash/tab/LF/CR escape. */
    if(w->err)return;
    n3g_jsonw_bytes(w,"\"",1);
    size_t run=0;
    for(size_t i=0;i<n;++i){
        unsigned char c=(unsigned char)s[i];
        char esc=0;
        if(c=='"'||c=='\\')esc=(char)c;
        else if(c=='\n')esc='n';
        else if(c=='\r')esc='r';
        else if(c=='\t')esc='t';
        else if((c>=32&&c<=126)||(c>=128&&c<=191)||
                (c>=194&&c<=244))continue;
        else{w->err=3;return;}
        if(i>run)n3g_jsonw_bytes(w,s+run,i-run);
        char pair[2]={'\\',esc};
        n3g_jsonw_bytes(w,pair,2);
        run=i+1;
    }
    if(n>run)n3g_jsonw_bytes(w,s+run,n-run);
    n3g_jsonw_bytes(w,"\"",1);
}
/* %.15g of an integral |v| < 1e15 is exactly its decimal digits
 * (exponent form starts at 1e15), so the common id/count case
 * skips the general formatter. Returns 0 when not applicable;
 * -0 is excluded (1/v sign) and keeps the "-0" formatter output. */
static size_t n3g_jsonw_int(char* buf,double v){
    if(v<=-1e15||v>=1e15)return 0;
    long long n=(long long)v;
    if((double)n!=v||(n==0&&1.0/v<0))return 0;
    char rev[24];size_t r=0,len=0;
    unsigned long long u=n<0?(unsigned long long)(-n)
                            :(unsigned long long)n;
    do{rev[r++]=(char)('0'+(u%10u));u/=10u;}while(u);
    if(n<0)buf[len++]='-';
    while(r)buf[len++]=rev[--r];
    return len;
}
static void n3g_jsonw_value(N3GJsonWrite* w,N3GValue v,int depth){
    if(w->err)return;
    if(depth>64){w->err=2;return;}
    switch(v.kind){
    case N3G_NIL:n3g_jsonw_bytes(w,"null",4);return;
    case N3G_BOOLEAN:
        if(v.as.boolean)n3g_jsonw_bytes(w,"true",4);
        else n3g_jsonw_bytes(w,"false",5);
        return;
    case N3G_NUMBER:{
        char buf[96];
        size_t n=n3g_jsonw_int(buf,v.as.number);
        if(!n)n=n3f_format_g15(buf,v.as.number);
        n3g_jsonw_bytes(w,buf,n);
        return;
    }
    case N3G_STRING:
        n3g_jsonw_string(w,v.as.str,n3f_strlen(v.as.str));
        return;
    case N3G_LIST:{
        n3g_jsonw_bytes(w,"[",1);
        N3GList* l=v.as.list;
        for(size_t i=0;i<l->len;++i){
            if(i)n3g_jsonw_bytes(w,",",1);
            n3g_jsonw_value(w,l->data[i],depth+1);
            if(w->err)return;
        }
        n3g_jsonw_bytes(w,"]",1);
        return;
    }
    case N3G_MAP:{
        n3g_jsonw_bytes(w,"{",1);
        N3GMap* m=v.as.map;
        for(size_t i=0;i<m->len;++i){
            if(i)n3g_jsonw_bytes(w,",",1);
            n3g_jsonw_string(w,m->keys[i],n3f_strlen(m->keys[i]));
            if(w->err)return;
            n3g_jsonw_bytes(w,":",1);
            n3g_jsonw_value(w,m->values[i],depth+1);
            if(w->err)return;
        }
        n3g_jsonw_bytes(w,"}",1);
        return;
    }
    default:w->err=4;return; /* record, fn */
    }
}
static N3GValue n3g_json_write(N3GValue input){
    N3GJsonWrite w={NULL,0,0};
    n3g_jsonw_value(&w,input,0);
    if(w.err){
        const char* name=w.err==2?"too_deep":
                         w.err==3?"unsupported_byte":
                                   "unsupported_value";
        return n3g_io_result(0,n3g_nil(),name);
    }
    char* out=(char*)n3g_malloc(w.pos+1);
    N3GJsonWrite fill={out,0,0};
    n3g_jsonw_value(&fill,input,0);
    out[w.pos]=0;
    return n3g_io_result(1,n3g_str(out),NULL);
}
/* Debolezze leva 2: native ASCII upper behind std/text upper()
 * (internal primitive __upper, no new public builtin; mirror of
 * the public lower()). a-z become A-Z, every other byte passes
 * through, length preserved. The former std form was 26
 * replace() passes in 32 KiB chunks. Freestanding strings are
 * C strings, so the hosted chunk/NUL horizon cannot occur here;
 * one exact copy is the
 * only allocation (the former split pieces charged far more). */

/* Perf-runtime follow-up 11: SWAR case transform (mirror of the
 * general runtime helper; verified over all 256 byte values in
 * every lane). Transformed bytes are exactly the byte loop's. */
static inline void n3g_case_span(char* s,size_t base,size_t span,
                                 int to_upper){
    const uint64_t add_lo=to_upper?0x1f1f1f1f1f1f1f1full
                                  :0x3f3f3f3f3f3f3f3full;
    const uint64_t add_hi=to_upper?0x0505050505050505ull
                                  :0x2525252525252525ull;
    size_t i=base;
    for(;i+8<=span;i+=8){
        uint64_t w;memcpy(&w,s+i,8);
        uint64_t y=w&0x7f7f7f7f7f7f7f7full;
        uint64_t m=(y+add_lo)&~(y+add_hi)&~w&
                   0x8080808080808080ull;
        w=to_upper?w-(m>>2):w+(m>>2);
        memcpy(s+i,&w,8);
    }
    for(;i<span;++i){
        unsigned char c=(unsigned char)s[i];
        if(to_upper){if(c>='a'&&c<='z')s[i]=(char)(c-'a'+'A');}
        else if(c>='A'&&c<='Z')s[i]=(char)(c-'A'+'a');
    }
}
static N3GValue n3g_upper(N3GValue a){
    const char* src=n3g_string(a);
    size_t n=n3f_strlen(src);
    char* s=(char*)n3g_malloc(n+1);
    memcpy(s,src,n+1);
    n3g_case_span(s,0,n,1);
    return n3g_str(s);
}
/* Debolezze leva 2: native parse-with-fallback behind
 * std/idiom parse_int_or(s, fallback) (internal primitive
 * __parse_int_or, no new public builtin). Exactly the former std
 * composition try_parse_int(s), else try_parse_int(trim(s)), else
 * fallback: optional +/-, one or more ASCII digits, magnitude at
 * most 9007199254740991, -0 preserved, surrounding space/tab/
 * LF/CR trimmed on the second attempt only. try_parse_int reads
 * a C string, so a NUL byte ends the first attempt's input and
 * the trimmed attempt's input at the same place the std form
 * stopped; trim itself scanned the full byte length. No result
 * map is allocated (the former form allocated one or two per
 * call, the measured csv-loop cost). The fallback value is
 * returned unchanged; the std wrapper's int parameter check is
 * what types it. */
static int n3g_parse_int_span(const unsigned char* s,size_t n,
                              double* out){
    size_t i=0;
    int negative=0;
    if(i<n&&(s[i]=='-'||s[i]=='+')){negative=(s[i]=='-');++i;}
    if(i>=n)return 0;
    const uint64_t limit=9007199254740991ULL;
    uint64_t number=0;
    for(;i<n;++i){
        if(s[i]<'0'||s[i]>'9')return 0;
        unsigned digit=(unsigned)(s[i]-'0');
        if(number>(limit-digit)/10u)return 0;
        number=number*10u+digit;
    }
    double v=(double)number;
    *out=negative?-v:v;
    return 1;
}
static N3GValue n3g_parse_int_or(N3GValue input,N3GValue fallback){
    const char* s=n3g_string(input);
    size_t n=n3f_strlen(s);
    double v=0;
    /* First attempt: try_parse_int(s) over the C-string prefix. */
    size_t clen=0;
    while(clen<n&&s[clen])++clen;
    if(n3g_parse_int_span((const unsigned char*)s,clen,&v))
        return n3g_num(v);
    /* Second attempt: try_parse_int(trim(s)); trim bounds scan
     * the full byte length, the parse stops at the first NUL
     * inside the trimmed span, as the C-string read did. */
    size_t a=0,b=n;
    while(a<b&&(s[a]==' '||s[a]=='\t'||s[a]=='\n'||s[a]=='\r'))++a;
    while(b>a&&(s[b-1]==' '||s[b-1]=='\t'||s[b-1]=='\n'||
                s[b-1]=='\r'))--b;
    size_t tlen=0;
    while(a+tlen<b&&s[a+tlen])++tlen;
    if(n3g_parse_int_span((const unsigned char*)s+a,tlen,&v))
        return n3g_num(v);
    return fallback;
}
/* CSV streaming: native one-row parser behind std/csv csv_cursor/
 * csv_next and parse_csv, freestanding variant (internal primitive
 * __csv_next, no new public builtin: the 92-name surface is
 * unchanged). Semantics are exactly the former std/csv.n3
 * interpreted parser (see the General runtime n3g_csv_next for the
 * shared specification): __csv_next(s, pos) returns
 * [row, next_pos, 0], [nil, pos, 1] at end of input, or
 * [nil, error_pos, 2] on invalid_csv, materializing one row at a
 * time. Freestanding strings are C strings, so the input length is
 * the strlen horizon exactly as the former slice()-based parser
 * saw it. Limits are the existing defined ones: the row list
 * entry cap 1,000,000 and the arena budget charges every
 * allocation (n3g_malloc) -- note the arena never frees, so a
 * streaming caller still spends arena on every row it touches;
 * the win here is the bounded live row, not arena reuse. Work is
 * linear in the row length, no recursion. */
static N3GValue n3g_csv_step(N3GValue row,size_t pos,int status){
    N3GValue step=n3g_list_cap(3);
    n3g_push(step,row);
    n3g_push(step,n3g_num((double)pos));
    n3g_push(step,n3g_num((double)status));
    return step;
}
static N3GValue n3g_csv_next(N3GValue input,N3GValue pos_value){
    const char* s=n3g_string(input);
    size_t n=n3f_strlen(s);
    double raw=n3g_number(pos_value);
    if(raw<0||raw>(double)n||floor(raw)!=raw)
        n3g_error("invalid index");
    size_t i=(size_t)raw;
    if(i>=n)return n3g_csv_step(n3g_nil(),i,1);
    N3GValue row=n3g_list_cap(8);
    for(;;){
        char* buf;
        if(s[i]=='"'){
            size_t j=i+1,outlen=0;
            int escaped=0;
            for(;;){
                if(j>=n)return n3g_csv_step(n3g_nil(),j,2);
                if(s[j]=='"'){
                    if(j+1<n&&s[j+1]=='"'){
                        escaped=1;outlen++;j+=2;continue;
                    }
                    break;
                }
                outlen++;j++;
            }
            buf=(char*)n3g_malloc(outlen+1);
            if(!escaped){
                memcpy(buf,s+i+1,outlen);
            }else{
                size_t r=i+1,w=0;
                while(r<j){
                    if(s[r]=='"'){buf[w++]='"';r+=2;}
                    else buf[w++]=s[r++];
                }
            }
            buf[outlen]=0;
            i=j+1;
        }else{
            size_t j=i;
            while(j<n&&s[j]!=','&&s[j]!='\n'&&s[j]!='\r'){
                if(s[j]=='"')return n3g_csv_step(n3g_nil(),j,2);
                j++;
            }
            buf=(char*)n3g_malloc(j-i+1);
            memcpy(buf,s+i,j-i);
            buf[j-i]=0;
            i=j;
        }
        n3g_push(row,n3g_str(buf));
        if(i>=n)return n3g_csv_step(row,i,0);
        if(s[i]==','){
            i++;
            if(i>=n){
                char* empty=(char*)n3g_malloc(1);
                empty[0]=0;
                n3g_push(row,n3g_str(empty));
                return n3g_csv_step(row,i,0);
            }
            continue;
        }
        if(s[i]=='\n')return n3g_csv_step(row,i+1,0);
        if(s[i]=='\r'){
            i++;
            if(i<n&&s[i]=='\n')i++;
            return n3g_csv_step(row,i,0);
        }
        return n3g_csv_step(n3g_nil(),i,2); /* junk after quote */
    }
}
#define N3G_HASH_STRLEN(s) n3f_strlen(s)
#define N3G_HASH_HEX_STR(s) n3g_str(n3g_copy(s))
/* Hash-native: native FNV-1a/SHA-1/SHA-256 behind std/hash and
 * std/kit sha256_bytes (internal primitive __hash(value, kind),
 * no new public builtin: the 92-name surface is unchanged).
 * kind: 0 fnv1a32(str)->num, 1 sha256(str)->hex, 2 sha1(str)->
 * byte list, 3 sha1(str)->hex, 4 sha256(byte list)->byte list.
 * Semantics are exactly the former interpreted std/hash.n3:
 * string kinds hash the string bytes and a byte outside the
 * supported set (tab/LF/CR, printable ASCII, 128..191, 194..244;
 * see std/bytes.n3) is the defined error "unsupported_byte";
 * the list kind accepts every byte 0..255 and anything else is
 * "invalid_byte". Pure computation: no capability, no I/O.
 * Input is already in memory (string/list caps apply upstream);
 * blocks are compressed streaming over it with O(1) extra state
 * (one 64-byte block), no copy and no padding allocation, so
 * hostile size ends in the existing upstream caps/budgets, never
 * a crash or hang: work is linear in the input length. No GC
 * runs inside, so C locals need no roots. Under intent agent
 * this is one native call for the ops budget (the former code
 * charged per interpreted statement; same declared shift as
 * __json_parse), while the result allocation is charged to the
 * memory budget like any other. */
static int n3g_hash_byte_ok(unsigned char c){
    return c==9||c==10||c==13||(c>=32&&c<=126)||
           (c>=128&&c<=191)||(c>=194&&c<=244);
}
static uint32_t n3g_hash_rotr(uint32_t x,int n){
    return (x>>n)|(x<<(32-n));
}
static void n3g_sha256_block(uint32_t h[8],const unsigned char* p){
    static const uint32_t k[64]={
     0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,
     0x59f111f1u,0x923f82a4u,0xab1c5ed5u,0xd807aa98u,0x12835b01u,
     0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,
     0xc19bf174u,0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,
     0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,0x983e5152u,
     0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,
     0x06ca6351u,0x14292967u,0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,
     0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
     0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,
     0xd6990624u,0xf40e3585u,0x106aa070u,0x19a4c116u,0x1e376c08u,
     0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,
     0x682e6ff3u,0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,
     0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u};
    uint32_t w[64];
    for(int t=0;t<16;t++)
        w[t]=((uint32_t)p[t*4]<<24)|((uint32_t)p[t*4+1]<<16)|
             ((uint32_t)p[t*4+2]<<8)|(uint32_t)p[t*4+3];
    for(int t=16;t<64;t++){
        uint32_t x=w[t-15],y=w[t-2];
        uint32_t s0=n3g_hash_rotr(x,7)^n3g_hash_rotr(x,18)^(x>>3);
        uint32_t s1=n3g_hash_rotr(y,17)^n3g_hash_rotr(y,19)^(y>>10);
        w[t]=w[t-16]+s0+w[t-7]+s1;
    }
    uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
    for(int t=0;t<64;t++){
        uint32_t s1=n3g_hash_rotr(e,6)^n3g_hash_rotr(e,11)^
                    n3g_hash_rotr(e,25);
        uint32_t ch=g^(e&(f^g));
        uint32_t temp1=hh+s1+ch+k[t]+w[t];
        uint32_t s0=n3g_hash_rotr(a,2)^n3g_hash_rotr(a,13)^
                    n3g_hash_rotr(a,22);
        uint32_t maj=(a&b)^(c&(a^b));
        uint32_t temp2=s0+maj;
        hh=g;g=f;f=e;e=d+temp1;d=c;c=b;b=a;a=temp1+temp2;
    }
    h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=hh;
}
static void n3g_sha1_block(uint32_t h[5],const unsigned char* p){
    uint32_t w[80];
    for(int t=0;t<16;t++)
        w[t]=((uint32_t)p[t*4]<<24)|((uint32_t)p[t*4+1]<<16)|
             ((uint32_t)p[t*4+2]<<8)|(uint32_t)p[t*4+3];
    for(int t=16;t<80;t++){
        uint32_t x=w[t-3]^w[t-8]^w[t-14]^w[t-16];
        w[t]=(x<<1)|(x>>31);
    }
    uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4];
    for(int t=0;t<80;t++){
        uint32_t f,k;
        if(t<20){f=d^(b&(c^d));k=0x5a827999u;}
        else if(t<40){f=b^c^d;k=0x6ed9eba1u;}
        else if(t<60){f=(b&c)^(d&(b^c));k=0x8f1bbcdcu;}
        else{f=b^c^d;k=0xca62c1d6u;}
        uint32_t temp=((a<<5)|(a>>27))+f+e+k+w[t];
        e=d;d=c;c=(b<<30)|(b>>2);b=a;a=temp;
    }
    h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;h[4]+=e;
}
/* Feed the tail (tail_len < 64 bytes in buf) plus SHA padding for
 * a message of total_len bytes, compressing one or two blocks. */
static void n3g_hash_pad(int sha256,uint32_t* h,unsigned char* buf,
                         size_t tail_len,uint64_t total_len){
    buf[tail_len]=0x80;
    if(tail_len>=56){
        for(size_t i=tail_len+1;i<64;i++)buf[i]=0;
        if(sha256)n3g_sha256_block(h,buf);
        else n3g_sha1_block(h,buf);
        tail_len=0;
        buf[0]=0;
    }
    for(size_t i=tail_len+1;i<56;i++)buf[i]=0;
    uint64_t bits=total_len*8u;
    for(int i=0;i<8;i++)buf[56+i]=(unsigned char)(bits>>(56-8*i));
    if(sha256)n3g_sha256_block(h,buf);
    else n3g_sha1_block(h,buf);
}
static N3GValue n3g_hash_result(int kind,const uint32_t* h,int words){
    if(kind==0)return n3g_io_result(1,n3g_num((double)h[0]),NULL);
    if(kind==2||kind==4){
        N3GValue out=n3g_list_cap((size_t)words*4u);
        for(int i=0;i<words;i++)
            for(int j=0;j<4;j++)
                n3g_push(out,n3g_num((double)((h[i]>>(24-8*j))&255u)));
        return n3g_io_result(1,out,NULL);
    }
    char hex[65];
    static const char digits[]="0123456789abcdef";
    for(int i=0;i<words;i++)
        for(int j=0;j<8;j++)
            hex[i*8+j]=digits[(h[i]>>(28-4*j))&15u];
    hex[words*8]=0;
    return n3g_io_result(1,N3G_HASH_HEX_STR(hex),NULL);
}
static N3GValue n3g_hash(N3GValue input,int kind){
    uint32_t h[8]={0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
                   0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u};
    if(kind==2||kind==3){
        h[0]=0x67452301u;h[1]=0xefcdab89u;h[2]=0x98badcfeu;
        h[3]=0x10325476u;h[4]=0xc3d2e1f0u;
    }
    const int sha256=(kind==1||kind==4);
    const int words=kind==0?1:(kind==2||kind==3)?5:8;
    unsigned char buf[64];
    if(kind==4){
        if(input.kind!=N3G_LIST)n3g_error("expected a list");
        N3GList* list=input.as.list;
        size_t fill=0;
        for(size_t i=0;i<list->len;i++){
            N3GValue v=list->data[i];
            if(v.kind!=N3G_NUMBER||floor(v.as.number)!=v.as.number||
               v.as.number<0||v.as.number>255)
                return n3g_io_result(0,n3g_nil(),"invalid_byte");
            buf[fill++]=(unsigned char)v.as.number;
            if(fill==64){n3g_sha256_block(h,buf);fill=0;}
        }
        n3g_hash_pad(1,h,buf,fill,(uint64_t)list->len);
        return n3g_hash_result(kind,h,words);
    }
    const unsigned char* s=(const unsigned char*)n3g_string(input);
    size_t n=N3G_HASH_STRLEN((const char*)s);
    if(kind==0){
        uint32_t hash=2166136261u;
        for(size_t i=0;i<n;i++){
            if(!n3g_hash_byte_ok(s[i]))
                return n3g_io_result(0,n3g_nil(),"unsupported_byte");
            hash=(hash^s[i])*16777619u;
        }
        h[0]=hash;
        return n3g_hash_result(kind,h,words);
    }
    size_t pos=0;
    while(pos+64<=n){
        for(int i=0;i<64;i++)
            if(!n3g_hash_byte_ok(s[pos+(size_t)i]))
                return n3g_io_result(0,n3g_nil(),"unsupported_byte");
        if(sha256)n3g_sha256_block(h,s+pos);
        else n3g_sha1_block(h,s+pos);
        pos+=64;
    }
    size_t tail=n-pos;
    for(size_t i=0;i<tail;i++){
        if(!n3g_hash_byte_ok(s[pos+i]))
            return n3g_io_result(0,n3g_nil(),"unsupported_byte");
        buf[i]=s[pos+i];
    }
    n3g_hash_pad(sha256,h,buf,tail,(uint64_t)n);
    return n3g_hash_result(kind,h,words);
}

/* Raster pack: native shaded rasterizer (internal primitive
 * __raster_shaded, no new public builtin: the 100-name surface
 * is unchanged), the compiled path behind std/scene3d's
 * world-space face colors. It is an exact C replica of the
 * shaded branch of std/gfx3d.n3 g3_render_core +
 * g3_raster_tri, which remains the specification:
 *   __raster_shaded(verts_flat, faces_flat, colors_flat, mvp16,
 *                   ox, oy, w, h, bg_packed, cull_int)
 * verts_flat is xyz per world vertex, faces_flat three vertex
 * indices per face, colors_flat the final r,g,b (0..255) per
 * face, mvp16 the row-major model-view-projection matrix
 * applied as in g3_transform (clip = mvp * (x,y,z,1); the
 * caller composes model into it, scene3d passes view_proj over
 * world vertices exactly as g3_render_shaded with an identity
 * model did), bg_packed = r*65536+g*256+b, cull_int 0/1.
 * Success: [commands, drawn, spans, pixels, clipped] where
 * commands is byte-identical in structure and order to
 * g3_render_core's (background "rect" first, then one rect per
 * horizontal run of equal color, rows top to bottom) and the
 * counters keep their semantics (drawn = faces passing clip/
 * degenerate/cull, pixels = z-test winners including later
 * overwrites, clipped = faces the clipper touched). Failure:
 * [nil, error_name, 0, 0, 0] with error_name one of
 * invalid_vertices, invalid_faces, invalid_colors,
 * invalid_mvp, invalid_viewport, invalid_background,
 * invalid_cull, invalid_geometry (finite inputs whose clip
 * coordinates overflow the declared 1e150 magnitude bound or
 * whose projection is non-finite: the pure-NOD3 path raises a
 * non-finite runtime error there) or too_many_spans (spans
 * would exceed 9998, as in g3_render_core). Validation runs
 * in argument order and is total: types, lengths, index and
 * color ranges, repeated face indices, finite vertex/matrix
 * values, at most 12000 vertices / 4000 faces, viewport
 * 16..640 x 16..480 with |ox|,|oy| <= 100000 (the scene3d
 * origin bound), so hostile input ends in a defined error,
 * never a crash. The arithmetic transliterates the NOD3
 * expressions in the same grouping and order (homogeneous
 * Sutherland-Hodgman clip, axis 0..2, positive side then
 * negative; whole-polygon signed-area cull, abs(area2) >
 * 0.001 and area2 < 0 when culling; any cw <= 0 degenerate;
 * fan triangulation; scanline pixel-center coverage; z-buffer
 * initialised to 2, z accepted in [-1,1] with strict z < zbuf;
 * per-row ranges and run-length encoding), so the same scene
 * hashes identically through either path. Pure computation:
 * no capability, no I/O. One scratch block (clip positions,
 * z/color buffers, row ranges) plus the result lists are
 * charged to the managed-memory budget like any allocation;
 * no GC runs inside, so C locals need no roots. Under intent
 * agent this is one native call for the ops budget (the
 * pure-NOD3 path charged per statement; same declared shift
 * as __json_parse/__hash). PE64 IR79 has no native blob for
 * this primitive and refuses it at compile time by name
 * (docs/TARGETS.md); the classic pure-NOD3 s3_render path is
 * unaffected and remains PE64. In the freestanding runtime
 * the scratch and result charge the static arena (never
 * freed), so a large viewport can end in the defined
 * "memory budget exceeded" error there. */
static int n3g_raster_finite(double v){
    return v==v&&v<=1.7976931348623157e308&&
           v>=-1.7976931348623157e308;
}
static int n3g_raster_int(N3GValue v,double lo,double hi,
                          int* out){
    if(v.kind!=N3G_NUMBER||floor(v.as.number)!=v.as.number||
       v.as.number<lo||v.as.number>hi)return 0;
    *out=(int)v.as.number;
    return 1;
}
static N3GValue n3g_raster_error(const char* name){
    N3GValue out=n3g_list_cap(5);
    n3g_push(out,n3g_nil());
    n3g_push(out,n3g_str(name));
    n3g_push(out,n3g_num(0));
    n3g_push(out,n3g_num(0));
    n3g_push(out,n3g_num(0));
    return out;
}
static double n3g_raster_clip_distance(const double* v,
                                       int axis,int sign){
    if(sign>0)return v[3]-v[axis];
    return v[3]+v[axis];
}
static int n3g_raster_clip_inside(const double* v){
    for(int axis=0;axis<3;axis++){
        if(n3g_raster_clip_distance(v,axis,1)<0||
           n3g_raster_clip_distance(v,axis,-1)<0)return 0;
    }
    return 1;
}
/* Clip one triangle (xyz w per vertex) against the six
 * frustum planes; returns the polygon vertex count (0..9,
 * same winding) written to poly (room for 12), or -1 if the
 * defensive capacity bound is hit. */
static int n3g_raster_clip_triangle(const double* a,
                                    const double* b,
                                    const double* c,
                                    double* poly){
    double cur[12*4],next[12*4];
    memcpy(cur,a,4*sizeof(double));
    memcpy(cur+4,b,4*sizeof(double));
    memcpy(cur+8,c,4*sizeof(double));
    int count=3;
    for(int axis=0;axis<3&&count>0;axis++){
        for(int side=0;side<2&&count>0;side++){
            const int sign=side==0?1:-1;
            int ncount=0;
            for(int i=0;i<count;i++){
                const double* cur_v=cur+i*4;
                const double* prev=
                    cur+(i>0?i-1:count-1)*4;
                const double d_cur=
                    n3g_raster_clip_distance(cur_v,axis,sign);
                const double d_prev=
                    n3g_raster_clip_distance(prev,axis,sign);
                if(d_cur>=0){
                    if(d_prev<0){
                        if(ncount>=12)return -1;
                        const double t=
                            d_prev/(d_prev-d_cur);
                        double* out=next+ncount*4;
                        for(int k=0;k<4;k++)
                            out[k]=prev[k]+
                                (cur_v[k]-prev[k])*t;
                        ncount++;
                    }
                    if(ncount>=12)return -1;
                    memcpy(next+ncount*4,cur_v,
                           4*sizeof(double));
                    ncount++;
                }else if(d_prev>=0){
                    if(ncount>=12)return -1;
                    const double t=d_prev/(d_prev-d_cur);
                    double* out=next+ncount*4;
                    for(int k=0;k<4;k++)
                        out[k]=prev[k]+(cur_v[k]-prev[k])*t;
                    ncount++;
                }
            }
            memcpy(cur,next,(size_t)ncount*4*sizeof(double));
            count=ncount;
        }
    }
    memcpy(poly,cur,(size_t)count*4*sizeof(double));
    return count;
}
/* Scanline fill with per-pixel z test, transliterating
 * g3_raster_tri: a/b/c are screen (x, y, z). Returns pixels
 * written (z-test winners); *overflow is set when the z
 * slope/intercept overflows (non-finite in the NOD3 path). */
static long long n3g_raster_tri(double* zbuf,int32_t* cbuf,
                                int* ranges,int w,int h,
                                const double* a,
                                const double* b,
                                const double* c,
                                int32_t packed,
                                int* overflow){
    const double area2=(b[0]-a[0])*(c[1]-a[1])-
                       (b[1]-a[1])*(c[0]-a[0]);
    if(fabs(area2)<0.001)return 0;
    double min_y=a[1];
    if(b[1]<min_y)min_y=b[1];
    if(c[1]<min_y)min_y=c[1];
    double max_y=a[1];
    if(b[1]>max_y)max_y=b[1];
    if(c[1]>max_y)max_y=c[1];
    int y0=(int)ceil(min_y-0.5);
    int y1=(int)floor(max_y-0.5);
    if(y0<0)y0=0;
    if(y1>=h)y1=h-1;
    long long written=0;
    for(int y=y0;y<=y1;y++){
        const double py=y+0.5;
        double hit_x0=0,hit_z0=0,hit_x1=0,hit_z1=0;
        int hits=0;
        for(int e=0;e<3;e++){
            const double* p=a;
            const double* q=b;
            if(e==1){p=b;q=c;}
            if(e==2){p=c;q=a;}
            if((p[1]<=py&&q[1]>py)||(q[1]<=py&&p[1]>py)){
                const double t=(py-p[1])/(q[1]-p[1]);
                if(hits==0){
                    hit_x0=p[0]+t*(q[0]-p[0]);
                    hit_z0=p[2]+t*(q[2]-p[2]);
                }else{
                    hit_x1=p[0]+t*(q[0]-p[0]);
                    hit_z1=p[2]+t*(q[2]-p[2]);
                }
                hits++;
            }
        }
        if(hits==2){
            double x_left=hit_x0,z_left=hit_z0;
            double x_right=hit_x1,z_right=hit_z1;
            if(x_left>x_right){
                x_left=hit_x1;z_left=hit_z1;
                x_right=hit_x0;z_right=hit_z0;
            }
            int x0=(int)ceil(x_left-0.5);
            int x1=(int)floor(x_right-0.5);
            if(x0<0)x0=0;
            if(x1>=w)x1=w-1;
            if(x1>=x0){
                if(x0<ranges[y*2])ranges[y*2]=x0;
                if(x1>ranges[y*2+1])ranges[y*2+1]=x1;
                double dz=0;
                if(x_right>x_left)
                    dz=(z_right-z_left)/(x_right-x_left);
                double z=z_left+dz*(x0+0.5-x_left);
                if(!n3g_raster_finite(dz)||
                   !n3g_raster_finite(z)){
                    *overflow=1;
                    return written;
                }
                size_t index=(size_t)y*(size_t)w+(size_t)x0;
                for(int x=x0;x<=x1;x++){
                    if(z<zbuf[index]&&z>=-1&&z<=1){
                        zbuf[index]=z;
                        cbuf[index]=packed;
                        written++;
                    }
                    z=z+dz;
                    index++;
                }
            }
        }
    }
    return written;
}
static N3GValue n3g_raster_rect(int x,int y,int w,int h,
                                int32_t packed){
    N3GValue cmd=n3g_list_cap(8);
    n3g_push(cmd,n3g_str("rect"));
    n3g_push(cmd,n3g_num((double)x));
    n3g_push(cmd,n3g_num((double)y));
    n3g_push(cmd,n3g_num((double)w));
    n3g_push(cmd,n3g_num((double)h));
    n3g_push(cmd,n3g_num((double)(packed/65536)));
    n3g_push(cmd,n3g_num((double)((packed/256)%256)));
    n3g_push(cmd,n3g_num((double)(packed%256)));
    return cmd;
}
static N3GValue n3g_raster_shaded(
        N3GValue verts,N3GValue faces,N3GValue colors,
        N3GValue mvp_value,N3GValue ox_value,
        N3GValue oy_value,N3GValue w_value,N3GValue h_value,
        N3GValue bg_value,N3GValue cull_value){
    if(verts.kind!=N3G_LIST||verts.as.list->len%3!=0||
       verts.as.list->len>36000)
        return n3g_raster_error("invalid_vertices");
    const size_t nverts=verts.as.list->len/3;
    for(size_t i=0;i<verts.as.list->len;i++){
        const N3GValue v=verts.as.list->data[i];
        if(v.kind!=N3G_NUMBER||!n3g_raster_finite(v.as.number))
            return n3g_raster_error("invalid_vertices");
    }
    if(faces.kind!=N3G_LIST||faces.as.list->len%3!=0||
       faces.as.list->len>12000)
        return n3g_raster_error("invalid_faces");
    const size_t nfaces=faces.as.list->len/3;
    for(size_t f=0;f<nfaces;f++){
        int idx[3];
        for(int k=0;k<3;k++){
            if(!n3g_raster_int(
                    faces.as.list->data[f*3+(size_t)k],
                    0,(double)nverts-1,&idx[k]))
                return n3g_raster_error("invalid_faces");
        }
        if(idx[0]==idx[1]||idx[1]==idx[2]||idx[0]==idx[2])
            return n3g_raster_error("invalid_faces");
    }
    if(colors.kind!=N3G_LIST||
       colors.as.list->len!=nfaces*3)
        return n3g_raster_error("invalid_colors");
    for(size_t i=0;i<colors.as.list->len;i++){
        int channel;
        if(!n3g_raster_int(colors.as.list->data[i],0,255,
                           &channel))
            return n3g_raster_error("invalid_colors");
    }
    if(mvp_value.kind!=N3G_LIST||
       mvp_value.as.list->len!=16)
        return n3g_raster_error("invalid_mvp");
    double m[16];
    for(int i=0;i<16;i++){
        const N3GValue v=mvp_value.as.list->data[i];
        if(v.kind!=N3G_NUMBER||!n3g_raster_finite(v.as.number))
            return n3g_raster_error("invalid_mvp");
        m[i]=v.as.number;
    }
    int ox,oy,w,h,bg,cull;
    if(!n3g_raster_int(ox_value,-100000,100000,&ox)||
       !n3g_raster_int(oy_value,-100000,100000,&oy)||
       !n3g_raster_int(w_value,16,640,&w)||
       !n3g_raster_int(h_value,16,480,&h))
        return n3g_raster_error("invalid_viewport");
    if(!n3g_raster_int(bg_value,0,16777215,&bg))
        return n3g_raster_error("invalid_background");
    if(!n3g_raster_int(cull_value,0,1,&cull))
        return n3g_raster_error("invalid_cull");
    const size_t npix=(size_t)w*(size_t)h;
    double* clipv=(double*)n3g_malloc(
        (nverts*4+npix)*sizeof(double)+
        (npix+(size_t)h*2)*sizeof(int32_t));
    double* zbuf=clipv+nverts*4;
    int32_t* cbuf=(int32_t*)(zbuf+npix);
    int* ranges=(int*)(cbuf+npix);
    for(size_t i=0;i<nverts;i++){
        const double x=verts.as.list->data[i*3].as.number;
        const double y=verts.as.list->data[i*3+1].as.number;
        const double z=verts.as.list->data[i*3+2].as.number;
        double* clip=clipv+i*4;
        clip[0]=m[0]*x+m[1]*y+m[2]*z+m[3];
        clip[1]=m[4]*x+m[5]*y+m[6]*z+m[7];
        clip[2]=m[8]*x+m[9]*y+m[10]*z+m[11];
        clip[3]=m[12]*x+m[13]*y+m[14]*z+m[15];
        for(int k=0;k<4;k++){
            if(!n3g_raster_finite(clip[k])||
               fabs(clip[k])>1e150)
                return n3g_raster_error("invalid_geometry");
        }
    }
    for(size_t i=0;i<npix;i++){zbuf[i]=2;cbuf[i]=-1;}
    for(int y=0;y<h;y++){ranges[y*2]=w;ranges[y*2+1]=-1;}
    long long drawn=0,clipped_faces=0,pixels=0;
    for(size_t fi=0;fi<nfaces;fi++){
        int idx[3];
        for(int k=0;k<3;k++)
            idx[k]=(int)faces.as.list->data[fi*3+(size_t)k]
                       .as.number;
        const double* ca=clipv+(size_t)idx[0]*4;
        const double* cb=clipv+(size_t)idx[1]*4;
        const double* cc=clipv+(size_t)idx[2]*4;
        double poly[12*4];
        int npoly;
        if(!n3g_raster_clip_inside(ca)||
           !n3g_raster_clip_inside(cb)||
           !n3g_raster_clip_inside(cc)){
            clipped_faces++;
            npoly=n3g_raster_clip_triangle(ca,cb,cc,poly);
            if(npoly<0)
                return n3g_raster_error("invalid_geometry");
        }else{
            memcpy(poly,ca,4*sizeof(double));
            memcpy(poly+4,cb,4*sizeof(double));
            memcpy(poly+8,cc,4*sizeof(double));
            npoly=3;
        }
        if(npoly>=3){
            double screen[12*3];
            int degenerate=0;
            for(int pi=0;pi<npoly;pi++){
                const double* v=poly+pi*4;
                if(v[3]<=0){
                    degenerate=1;
                    screen[pi*3]=0;
                    screen[pi*3+1]=0;
                    screen[pi*3+2]=0;
                }else{
                    const double inv_w=1/v[3];
                    const double sx=(v[0]*inv_w+1)*w/2;
                    const double sy=(1-v[1]*inv_w)*h/2;
                    const double sz=v[2]*inv_w;
                    if(!n3g_raster_finite(inv_w)||
                       !n3g_raster_finite(sx)||
                       !n3g_raster_finite(sy)||
                       !n3g_raster_finite(sz))
                        return n3g_raster_error(
                            "invalid_geometry");
                    screen[pi*3]=sx;
                    screen[pi*3+1]=sy;
                    screen[pi*3+2]=sz;
                }
            }
            if(!degenerate){
                double area2=0;
                for(int si=0;si<npoly;si++){
                    const double* p0=screen+si*3;
                    const double* p1=screen+
                        (si+1<npoly?si+1:0)*3;
                    area2=area2+p0[0]*p1[1]-p1[0]*p0[1];
                }
                if(fabs(area2)>0.001&&(!cull||area2<0)){
                    const int32_t packed=(int32_t)(
                        (int)colors.as.list->data[fi*3]
                            .as.number*65536+
                        (int)colors.as.list->data[fi*3+1]
                            .as.number*256+
                        (int)colors.as.list->data[fi*3+2]
                            .as.number);
                    drawn++;
                    for(int fan=1;fan+1<npoly;fan++){
                        int overflow=0;
                        pixels+=n3g_raster_tri(
                            zbuf,cbuf,ranges,w,h,screen,
                            screen+fan*3,screen+(fan+1)*3,
                            packed,&overflow);
                        if(overflow)
                            return n3g_raster_error(
                                "invalid_geometry");
                    }
                }
            }
        }
    }
    N3GValue commands=n3g_list_cap(64);
    n3g_push(commands,n3g_raster_rect(ox,oy,w,h,bg));
    long long spans=0;
    for(int y=0;y<h;y++){
        int x=ranges[y*2];
        const int x_end=ranges[y*2+1];
        while(x<=x_end){
            const int32_t packed=cbuf[(size_t)y*(size_t)w+
                                      (size_t)x];
            if(packed<0){
                x++;
            }else{
                int run=1;
                while(x+run<w&&
                      cbuf[(size_t)y*(size_t)w+
                           (size_t)(x+run)]==packed)
                    run++;
                n3g_push(commands,n3g_raster_rect(
                    ox+x,oy+y,run,1,packed));
                spans++;
                if(spans>9998)
                    return n3g_raster_error(
                        "too_many_spans");
                x=x+run;
            }
        }
    }
    N3GValue out=n3g_list_cap(5);
    n3g_push(out,commands);
    n3g_push(out,n3g_num((double)drawn));
    n3g_push(out,n3g_num((double)spans));
    n3g_push(out,n3g_num((double)pixels));
    n3g_push(out,n3g_num((double)clipped_faces));
    return out;
}

/* ---- direct-emit pure builtins ---- */
static inline N3GValue n3g_b_split(N3GValue a, N3GValue b) {
    const char* src = n3g_string(a);
    const char* sep = n3g_string(b);
    size_t n = n3f_strlen(sep);
    if (!n) n3g_error("empty split delimiter");
    N3GValue l = n3g_list_cap(8);
    const char* p = src; const char* q;
    while ((q = n3f_strstr(p, sep)) != NULL) {
        size_t k = (size_t)(q - p);
        char* v = (char*)n3g_malloc(k + 1);
        memcpy(v, p, k); v[k] = 0;
        n3g_push(l, n3g_str(v)); p = q + n;
    }
    n3g_push(l, n3g_str(n3g_copy(p)));
    return l;
}
static inline N3GValue n3g_b_join(N3GValue a, N3GValue b) {
    if (a.kind != N3G_LIST) n3g_error("join requires list,separator");
    const char* sep = n3g_string(b);
    size_t total = 1, dl = n3f_strlen(sep);
    N3GList* l = a.as.list;
    for (size_t i = 0; i < l->len; ++i) {
        if (l->data[i].kind != N3G_STRING)
            n3g_error("join requires a list of strings");
        total += n3f_strlen(l->data[i].as.str) + (i ? dl : 0);
    }
    char* out = (char*)n3g_malloc(total);
    size_t pos = 0;
    for (size_t i = 0; i < l->len; ++i) {
        if (i) { memcpy(out + pos, sep, dl); pos += dl; }
        size_t n = n3f_strlen(l->data[i].as.str);
        memcpy(out + pos, l->data[i].as.str, n); pos += n;
    }
    out[pos] = 0;
    return n3g_str(out);
}
static inline N3GValue n3g_b_lower(N3GValue a) {
    char* s = n3g_copy(n3g_string(a));
    n3g_case_span(s,0,n3f_strlen(s),0);
    return n3g_str(s);
}
static inline N3GValue n3g_b_slice(N3GValue a, N3GValue b,
                                   N3GValue c) {
    const char* s = n3g_string(a);
    size_t from = n3g_index(b), end = n3g_index(c);
    size_t len = n3f_strlen(s);
    if (from > end || end > len) n3g_error("slice bounds error");
    size_t n = end - from;
    char* p = (char*)n3g_malloc(n + 1);
    memcpy(p, s + from, n); p[n] = 0;
    return n3g_str(p);
}
static inline N3GValue n3g_b_keys(N3GValue a) {
    if (a.kind != N3G_MAP) n3g_error("keys requires map");
    N3GValue l = n3g_list_cap(a.as.map->len);
    N3GMap* m = a.as.map;
    for (size_t i = 0; i < m->len; ++i)
        n3g_push(l, n3g_str(m->keys[i]));
    return l;
}
static inline N3GValue n3g_b_range(N3GValue a, N3GValue b) {
    double raw_from = n3g_number(a), raw_to = n3g_number(b);
    if (floor(raw_from) != raw_from || floor(raw_to) != raw_to ||
        raw_from < -10000000.0 || raw_from > 10000000.0 ||
        raw_to < -10000000.0 || raw_to > 10000000.0)
        n3g_error("range bounds error");
    int64_t from = (int64_t)raw_from, to = (int64_t)raw_to;
    if (to < from || to - from > 100000)
        n3g_error("range bounds error");
    N3GValue l = n3g_list_cap((size_t)(to - from));
    for (int64_t i = from; i < to; ++i)
        n3g_push(l, n3g_num((double)i));
    return l;
}
/* sort_by primitive: stable sort of xs by parallel keys.
 * Keys must be homogeneous num or str (n<2 returns a copy of xs
 * without validating the key, like sort_num on a singleton).
 * Numeric order is total: NaN is greater than every number
 * (including +inf) and equal to NaN, so NaNs land last
 * ascending, first descending, keeping original order among
 * themselves. Descending is a stable descending merge (equal
 * keys keep original order), not a reversal. Inputs untouched.
 * Scratch index arrays: this profile has no malloc/free, so
 * they come from the bump arena AFTER the output list is
 * allocated and are released by rewinding the arena mark once
 * the output is filled (nothing allocates or calls back during
 * the merge, and errors exit the process, so the LIFO rewind
 * cannot strand a live object). Exhaustion is the defined
 * "memory budget exceeded" error from n3g_malloc. */
static int n3g_sort_key_cmp(N3GValue a, N3GValue b) {
    if (a.kind == N3G_STRING) return n3f_strcmp(a.as.str, b.as.str);
    double x = a.as.number, y = b.as.number;
    if (x < y) return -1;
    if (x > y) return 1;
    if (x == y) return 0;
    /* NaN involved (bit test: no fast-math assumption). */
    int x_nan = (n3f_bits(x) & 0x7fffffffffffffffULL) >
                0x7ff0000000000000ULL;
    int y_nan = (n3f_bits(y) & 0x7fffffffffffffffULL) >
                0x7ff0000000000000ULL;
    if (x_nan && y_nan) return 0;
    return x_nan ? 1 : -1;
}
static N3GValue n3g_sort_keyed(N3GValue keys, N3GValue xs,
                               N3GValue desc) {
    if (keys.kind != N3G_LIST || xs.kind != N3G_LIST)
        n3g_error("sort_by requires lists");
    size_t n = xs.as.list->len;
    if (keys.as.list->len != n)
        n3g_error("sort_by key count mismatch");
    if (desc.kind != N3G_NUMBER ||
        (desc.as.number != 0 && desc.as.number != 1))
        n3g_error("sort_by desc must be 0 or 1");
    int descending = desc.as.number == 1;
    if (n > 1000000u) n3g_error("list too large");
    N3GValue out = n3g_list_cap(n);
    out.as.list->len = n;
    if (n < 2) {
        if (n) out.as.list->data[0] = xs.as.list->data[0];
        return out;
    }
    N3GKind kind = keys.as.list->data[0].kind;
    if (kind != N3G_NUMBER && kind != N3G_STRING)
        n3g_error("sort_by keys must be all num or all str");
    for (size_t i = 1; i < n; ++i)
        if (keys.as.list->data[i].kind != kind)
            n3g_error("sort_by keys must be all num or all str");
    size_t arena_mark = n3f_arena_used;
    uint32_t* src = (uint32_t*)n3g_malloc(n * sizeof(uint32_t));
    uint32_t* dst = (uint32_t*)n3g_malloc(n * sizeof(uint32_t));
    for (size_t i = 0; i < n; ++i) src[i] = (uint32_t)i;
    /* Bottom-up merge sort, ping-pong src/dst per pass.
     * Take the left run on equal keys in both directions:
     * asc cmp<=0, desc cmp>=0; that is what makes the
     * descending order stable instead of reversed. */
    for (size_t width = 1; width < n; width *= 2) {
        for (size_t lo = 0; lo < n; lo += 2 * width) {
            size_t mid = lo + width < n ? lo + width : n;
            size_t hi = lo + 2 * width < n ? lo + 2 * width : n;
            size_t i = lo, j = mid, k = lo;
            while (i < mid && j < hi) {
                int c = n3g_sort_key_cmp(
                    keys.as.list->data[src[i]],
                    keys.as.list->data[src[j]]);
                if (descending ? c >= 0 : c <= 0) dst[k++] = src[i++];
                else dst[k++] = src[j++];
            }
            while (i < mid) dst[k++] = src[i++];
            while (j < hi) dst[k++] = src[j++];
        }
        uint32_t* swap = src; src = dst; dst = swap;
    }
    for (size_t i = 0; i < n; ++i)
        out.as.list->data[i] = xs.as.list->data[src[i]];
    n3f_arena_used = arena_mark; /* release scratch (see above) */
    return out;
}
/* Direct forms of the std/text trim/starts_with/ends_with
 * wrappers: freestanding mirror of the General helpers the
 * frontend inlines known-wrapper calls to (no agent or rope in
 * this profile; depth check, parameter checks, byte scan and
 * the trim allocation are the wrapper + kind 7/8/9 forms). */
static inline void n3g_text_wrapper_enter(void) {
    if (n3g_call_depth >= 256)
        n3g_error("recursion depth exceeded");
}
N3G_HOT N3GValue n3g_trim_v(N3GValue a) {
    n3g_text_wrapper_enter();
    if (a.kind != N3G_STRING)
        n3g_error("type mismatch: expected str");
    const char* s = a.as.str;
    size_t n = n3f_strlen(s), lo = 0, hi = n;
    while (lo < hi && (s[lo] == ' ' || s[lo] == '\t' ||
                       s[lo] == '\n' || s[lo] == '\r')) lo++;
    while (hi > lo && (s[hi - 1] == ' ' || s[hi - 1] == '\t' ||
                       s[hi - 1] == '\n' || s[hi - 1] == '\r'))
        hi--;
    if (lo == 0 && hi == n) return a;
    char* out = (char*)n3g_malloc(hi - lo + 1);
    memcpy(out, s + lo, hi - lo);
    out[hi - lo] = 0;
    return n3g_str(out);
}
N3G_HOT int n3g_starts_with_b(N3GValue a, N3GValue b) {
    n3g_text_wrapper_enter();
    if (a.kind != N3G_STRING || b.kind != N3G_STRING)
        n3g_error("type mismatch: expected str");
    size_t n = n3f_strlen(a.as.str), m = n3f_strlen(b.as.str);
    if (m > n) return 0;
    if (m <= 16) {
        for (size_t i = 0; i < m; ++i)
            if (a.as.str[i] != b.as.str[i]) return 0;
        return 1;
    }
    return !memcmp(a.as.str, b.as.str, m);
}
N3G_HOT int n3g_ends_with_b(N3GValue a, N3GValue b) {
    n3g_text_wrapper_enter();
    if (a.kind != N3G_STRING || b.kind != N3G_STRING)
        n3g_error("type mismatch: expected str");
    size_t n = n3f_strlen(a.as.str), m = n3f_strlen(b.as.str);
    if (m > n) return 0;
    const char* s = a.as.str + (n - m);
    if (m <= 16) {
        for (size_t i = 0; i < m; ++i)
            if (s[i] != b.as.str[i]) return 0;
        return 1;
    }
    return !memcmp(s, b.as.str, m);
}
/* String/list ops (__strlist_op): freestanding mirror of the
 * General runtime primitive behind std/idiom + std/text +
 * std/list. Same kinds and semantics; strings are C strings in
 * this profile (no headed length, no rope, no singletons), maps
 * are linear, so the accumulators go through n3g_get/n3g_set --
 * still one native pass instead of the interpreted loops, and
 * the arena never frees intermediates either way. */
static size_t n3g_part_bound(double v, size_t len) {
    if (!(v > 0)) return 0;
    if (v >= (double)len) return len;
    return (size_t)v;
}
static N3GValue n3g_strlist_op(N3GValue a, N3GValue b, N3GValue c,
                               int kind) {
    switch (kind) {
    case 0: { /* part */
        if (a.kind != N3G_LIST)
            n3g_error("type mismatch: expected list");
        size_t len = a.as.list->len;
        size_t lo = n3g_part_bound(n3g_number(b), len);
        size_t hi = n3g_part_bound(n3g_number(c), len);
        size_t n = lo <= hi ? hi - lo : lo - hi;
        N3GValue out = n3g_list_cap(n);
        out.as.list->len = n;
        if (lo <= hi) {
            if (n) memcpy(out.as.list->data, a.as.list->data + lo,
                          n * sizeof(N3GValue));
        } else {
            for (size_t i = 0; i < n; ++i)
                out.as.list->data[i] = a.as.list->data[lo - 1 - i];
        }
        return out;
    }
    case 11: { /* extend */
        if (a.kind != N3G_LIST || b.kind != N3G_LIST)
            n3g_error("type mismatch: expected list");
        size_t x = a.as.list->len, y = b.as.list->len;
        if (x + y > 1000000u) n3g_error("list too large");
        N3GValue out = n3g_list_cap(x + y);
        out.as.list->len = x + y;
        if (x) memcpy(out.as.list->data, a.as.list->data,
                      x * sizeof(N3GValue));
        if (y) memcpy(out.as.list->data + x, b.as.list->data,
                      y * sizeof(N3GValue));
        return out;
    }
    case 1: case 13: { /* index_of / count_value */
        if (a.kind != N3G_LIST)
            n3g_error("type mismatch: expected list");
        size_t n = a.as.list->len, hits = 0;
        for (size_t i = 0; i < n; ++i)
            if (n3g_equal(a.as.list->data[i], b)) {
                if (kind == 1) return n3g_num((double)i);
                hits++;
            }
        return n3g_num(kind == 1 ? -1 : (double)hits);
    }
    case 2: { /* count_by */
        if (a.kind != N3G_LIST)
            n3g_error("type mismatch: expected list");
        N3GValue out = n3g_map_cap(4);
        for (size_t i = 0; i < a.as.list->len; ++i) {
            N3GValue x = a.as.list->data[i];
            N3GValue k = x.kind == N3G_STRING
                ? x : n3g_str(n3g_text(x));
            N3GValue v = n3g_get(out, k);
            n3g_set(out, k,
                    n3g_num(v.kind == N3G_NIL ? 1
                                              : v.as.number + 1));
        }
        return out;
    }
    case 3: case 4: case 6: { /* group_by / index_by / group_sum */
        if (a.kind != N3G_LIST || b.kind != N3G_LIST)
            n3g_error("type mismatch: expected list");
        size_t n = a.as.list->len;
        if (b.as.list->len != n)
            n3g_error("group_by key count mismatch");
        N3GValue out = n3g_map_cap(4);
        for (size_t i = 0; i < n; ++i) {
            N3GValue k = a.as.list->data[i];
            (void)n3g_string(k);
            N3GValue v = b.as.list->data[i];
            N3GValue cur = n3g_get(out, k);
            if (kind == 3) {
                if (cur.kind == N3G_NIL) {
                    cur = n3g_list_cap(4);
                    n3g_set(out, k, cur);
                }
                n3g_push(cur, v);
            } else if (kind == 4) {
                n3g_set(out, k, v);
            } else {
                /* Presence, not cur != nil: a stored nil first
                   value must still fold (nil + v errors), as
                   the General find-based form does. */
                int present = 0;
                for (size_t j = 0; j < out.as.map->len; ++j)
                    if (!n3f_strcmp(out.as.map->keys[j], k.as.str))
                        present = 1;
                n3g_set(out, k, present ? n3g_binary("+", cur, v)
                                        : v);
            }
        }
        return out;
    }
    case 5: { /* merge_maps */
        if (a.kind != N3G_MAP || b.kind != N3G_MAP)
            n3g_error("type mismatch: expected map");
        N3GValue out = n3g_map_cap(4);
        for (size_t i = 0; i < a.as.map->len; ++i)
            n3g_set(out, n3g_str(a.as.map->keys[i]),
                    a.as.map->values[i]);
        for (size_t i = 0; i < b.as.map->len; ++i)
            n3g_set(out, n3g_str(b.as.map->keys[i]),
                    b.as.map->values[i]);
        return out;
    }
    case 7: { /* trim */
        const char* s = n3g_string(a);
        size_t n = n3f_strlen(s), lo = 0, hi = n;
        while (lo < hi && (s[lo] == ' ' || s[lo] == '\t' ||
                           s[lo] == '\n' || s[lo] == '\r')) lo++;
        while (hi > lo && (s[hi - 1] == ' ' || s[hi - 1] == '\t' ||
                           s[hi - 1] == '\n' || s[hi - 1] == '\r'))
            hi--;
        if (lo == 0 && hi == n) return a;
        char* out = (char*)n3g_malloc(hi - lo + 1);
        memcpy(out, s + lo, hi - lo);
        out[hi - lo] = 0;
        return n3g_str(out);
    }
    case 8: case 9: { /* starts_with / ends_with */
        const char* s = n3g_string(a);
        const char* affix = n3g_string(b);
        size_t n = n3f_strlen(s), m = n3f_strlen(affix);
        if (m > n) return n3g_bool(0);
        return n3g_bool(!memcmp(s + (kind == 8 ? 0 : n - m),
                                affix, m));
    }
    case 10: { /* replace */
        const char* s = n3g_string(a);
        const char* from = n3g_string(b);
        const char* to = n3g_string(c);
        size_t flen = n3f_strlen(from);
        if (!flen) return a;
        size_t tolen = n3f_strlen(to), total = 0, count = 0;
        const char* p = s;
        const char* q;
        while ((q = n3f_strstr(p, from)) != NULL) {
            total += (size_t)(q - p) + tolen;
            count++;
            p = q + flen;
        }
        if (!count) return a;
        total += n3f_strlen(p);
        char* out = (char*)n3g_malloc(total + 1);
        size_t w = 0;
        p = s;
        while ((q = n3f_strstr(p, from)) != NULL) {
            memcpy(out + w, p, (size_t)(q - p));
            w += (size_t)(q - p);
            memcpy(out + w, to, tolen);
            w += tolen;
            p = q + flen;
        }
        memcpy(out + w, p, n3f_strlen(p) + 1);
        return n3g_str(out);
    }
    case 12: { /* chars */
        const char* s = n3g_string(a);
        size_t n = n3f_strlen(s);
        if (n > 1000000u) n3g_error("list too large");
        N3GValue out = n3g_list_cap(n);
        out.as.list->len = n;
        for (size_t i = 0; i < n; ++i) {
            char* one = (char*)n3g_malloc(2);
            one[0] = s[i]; one[1] = 0;
            out.as.list->data[i] = n3g_str(one);
        }
        return out;
    }
    default:
        n3g_error("internal primitive kind");
        return n3g_nil();
    }
}
static inline N3GValue n3g_b_str(N3GValue a) {
    if (a.kind == N3G_STRING) return a;
    return n3g_str(n3g_text(a));
}
static inline N3GValue n3g_b_type(N3GValue a) {
    return n3g_str(n3g_type(a));
}
static inline double n3g_monotonic(void) {
    return (double)n3f_now_ns(0) / 1000000000.0;
}
static inline double n3g_now_epoch(void) {
    return (double)n3f_now_ns(1) / 1000000000.0;
}
static inline N3GValue n3g_b_monotonic(void) {
    return n3g_num(n3g_monotonic());
}
static inline N3GValue n3g_b_now_epoch(void) {
    return n3g_num(n3g_now_epoch());
}
static inline N3GValue n3g_str_concat(N3GValue a, N3GValue b) {
    if (a.kind != N3G_STRING || b.kind != N3G_STRING)
        return n3g_binary("+", a, b);
    size_t x = n3f_strlen(a.as.str), y = n3f_strlen(b.as.str);
    if (!x) return b;
    if (!y) return a;
    char* p = (char*)n3g_malloc(x + y + 1);
    memcpy(p, a.as.str, x);
    memcpy(p + x, b.as.str, y + 1);
    return n3g_str(p);
}
/* Flattened concat chain, mirror of the General runtime
 * helpers. No rope here: the arena never frees, so a rope
 * would retain every intermediate node for the program
 * lifetime; one flat allocation per chain is the right
 * embedded shape. */
static inline N3GValue n3g_concat_parts(int argc,
                                        const N3GValue* parts) {
    size_t total = 0;
    for (int i = 0; i < argc; ++i)
        total += n3f_strlen(parts[i].as.str);
    char* out = (char*)n3g_malloc(total + 1);
    size_t pos = 0;
    for (int i = 0; i < argc; ++i) {
        size_t n = n3f_strlen(parts[i].as.str);
        memcpy(out + pos, parts[i].as.str, n);
        pos += n;
    }
    out[pos] = 0;
    return n3g_str(out);
}
static inline N3GValue n3g_str_concat3(N3GValue a, N3GValue b, N3GValue c) {
    const N3GValue parts[3] = {a, b, c};
    return n3g_concat_parts(3, parts);
}
static inline N3GValue n3g_str_concat4(N3GValue a, N3GValue b, N3GValue c, N3GValue d) {
    const N3GValue parts[4] = {a, b, c, d};
    return n3g_concat_parts(4, parts);
}
static inline N3GValue n3g_str_concat5(N3GValue a, N3GValue b, N3GValue c, N3GValue d, N3GValue e) {
    const N3GValue parts[5] = {a, b, c, d, e};
    return n3g_concat_parts(5, parts);
}
static inline N3GValue n3g_str_concat6(N3GValue a, N3GValue b, N3GValue c, N3GValue d, N3GValue e, N3GValue f) {
    const N3GValue parts[6] = {a, b, c, d, e, f};
    return n3g_concat_parts(6, parts);
}
static inline N3GValue n3g_str_concat7(N3GValue a, N3GValue b, N3GValue c, N3GValue d, N3GValue e, N3GValue f, N3GValue g) {
    const N3GValue parts[7] = {a, b, c, d, e, f, g};
    return n3g_concat_parts(7, parts);
}
static inline N3GValue n3g_str_concat8(N3GValue a, N3GValue b, N3GValue c, N3GValue d, N3GValue e, N3GValue f, N3GValue g, N3GValue h) {
    const N3GValue parts[8] = {a, b, c, d, e, f, g, h};
    return n3g_concat_parts(8, parts);
}
static inline int n3g_str_cmp(N3GValue a, N3GValue b) {
    if (a.kind != N3G_STRING || b.kind != N3G_STRING) {
        (void)n3g_number(a); (void)n3g_number(b);
        n3g_error("expected a number");
    }
    if (a.as.str == b.as.str) return 0;
    return n3f_strcmp(a.as.str, b.as.str);
}
static inline int n3g_str_equal(N3GValue a, N3GValue b) {
    if (a.kind != N3G_STRING || b.kind != N3G_STRING)
        return n3g_equal(a, b);
    return a.as.str == b.as.str || !n3f_strcmp(a.as.str, b.as.str);
}
static N3GValue n3g_b_print(int argc, ...) {
    va_list va;
    va_start(va, argc);
    for (int i = 0; i < argc; ++i) {
        if (i) n3f_write_all(1, " ", 1);
        n3g_printvalue(va_arg(va, N3GValue));
    }
    va_end(va);
    n3f_write_all(1, "\n", 1);
    return n3g_nil();
}
static N3GValue n3g_b_list(int argc, ...) {
    N3GValue l = n3g_list();
    va_list va; va_start(va, argc);
    for (int i = 0; i < argc; ++i)
        n3g_push(l, va_arg(va, N3GValue));
    va_end(va);
    return l;
}

/* ---- builtin dispatch: declared subset only ---- */
static N3GValue n3g_builtin(const char* name, int argc, ...) {
    if (argc < 0 || argc > 128) n3g_error("invalid builtin arity");
    N3GValue args[128];
    va_list va; va_start(va, argc);
    for (int i = 0; i < argc; ++i) args[i] = va_arg(va, N3GValue);
    va_end(va);
    if (!n3f_strcmp(name, "gc")) {
        if (argc != 0) n3g_error("gc arity");
        return n3g_num(0); /* no collector: defined no-op */
    }
    if (!n3f_strcmp(name, "memory_used")) {
        if (argc != 0) n3g_error("memory_used arity");
        return n3g_num((double)n3f_arena_used);
    }
    if (!n3f_strcmp(name, "args")) {
        if (argc != 0) n3g_error("args arity");
        return n3g_program_args;
    }
    if (!n3f_strcmp(name, "now_epoch")) {
        if (argc != 0) n3g_error("now_epoch arity");
        return n3g_b_now_epoch();
    }
    if (!n3f_strcmp(name, "monotonic")) {
        if (argc != 0) n3g_error("monotonic arity");
        return n3g_b_monotonic();
    }
    if (!n3f_strcmp(name, "sleep_ms")) {
        if (argc != 1) n3g_error("sleep_ms arity");
        double ms = n3g_number(args[0]);
        if (floor(ms) != ms || ms < 0 || ms > 3600000)
            n3g_error("sleep_ms expects an integer in 0..3600000");
        n3f_sleep_ms((long long)ms);
        return n3g_nil();
    }
    if (!n3f_strcmp(name, "exit")) {
        if (argc != 1) n3g_error("exit arity");
        double code = n3g_number(args[0]);
        if (floor(code) != code || code < 0 || code > 255)
            n3g_error("exit expects an integer in 0..255");
        n3f_exit((int)code);
        return n3g_nil();
    }
    if (!n3f_strcmp(name, "try_parse_int")) {
        if (argc != 1) n3g_error("try_parse_int arity");
        return n3g_try_parse_int(n3g_string(args[0]));
    }
    if (!n3f_strcmp(name, "print")) {
        for (int i = 0; i < argc; ++i) {
            if (i) n3f_write_all(1, " ", 1);
            n3g_printvalue(args[i]);
        }
        n3f_write_all(1, "\n", 1);
        return n3g_nil();
    }
    if (!n3f_strcmp(name, "str")) {
        if (argc != 1) n3g_error("str arity");
        return n3g_b_str(args[0]);
    }
    if (!n3f_strcmp(name, "type")) {
        if (argc != 1) n3g_error("type arity");
        return n3g_b_type(args[0]);
    }
    if (!n3f_strcmp(name, "list")) {
        N3GValue l = n3g_list_cap((size_t)argc);
        for (int i = 0; i < argc; ++i) n3g_push(l, args[i]);
        return l;
    }
    if (!n3f_strcmp(name, "map")) {
        if (argc != 0) n3g_error("map arity");
        return n3g_map();
    }
    if (!n3f_strcmp(name, "push")) {
        if (argc != 2) n3g_error("push arity");
        n3g_push(args[0], args[1]);
        return args[0];
    }
    if (!n3f_strcmp(name, "get")) {
        if (argc != 2) n3g_error("get arity");
        return n3g_get(args[0], args[1]);
    }
    if (!n3f_strcmp(name, "set")) {
        if (argc != 3) n3g_error("set arity");
        n3g_set(args[0], args[1], args[2]);
        return args[0];
    }
    if (!n3f_strcmp(name, "len")) {
        if (argc != 1) n3g_error("len arity");
        return n3g_b_len(args[0]);
    }
    if (!n3f_strcmp(name, "has")) {
        if (argc != 2 || args[0].kind != N3G_MAP)
            n3g_error("has requires map and key");
        return n3g_bool(n3g_has_b(args[0], args[1]));
    }
    if (!n3f_strcmp(name, "assert")) {
        if (argc != 1 && argc != 2) n3g_error("assert arity");
        if (!n3g_truth(args[0]))
            n3g_error(argc == 2 ? n3g_string(args[1])
                                : "assertion failed");
        return n3g_nil();
    }
    /* Defined refusal, never a stub: the build checker rejects these
     * by name before compiling; this is the second line of defence. */
    {
        char buf[160];
        const char* pre = "builtin outside freestanding profile: ";
        size_t p = 0;
        while (pre[p]) { buf[p] = pre[p]; ++p; }
        size_t q = 0;
        while (name[q] && p < sizeof(buf) - 1) buf[p++] = name[q++];
        buf[p] = 0;
        n3g_error(buf);
    }
    return n3g_nil();
}

/* ---- entry (declared Linux-syscall test board) ---- */
#if !defined(N3F_CUSTOM_BOARD) && !defined(N3F_NO_START) && \
    (defined(__x86_64__) || defined(__aarch64__))
int main(int argc, char** argv);
#if defined(__x86_64__)
__asm__(".globl _start\n"
        "_start:\n"
        "xor %rbp, %rbp\n"
        "mov (%rsp), %rdi\n"
        "lea 8(%rsp), %rsi\n"
        "and $-16, %rsp\n"
        "call n3f_start_main\n"
        "mov %eax, %edi\n"
        "mov $231, %eax\n"
        "syscall\n");
#else
__asm__(".globl _start\n"
        "_start:\n"
        "ldr x0, [sp]\n"
        "add x1, sp, #8\n"
        "bl n3f_start_main\n"
        "mov x8, #94\n"
        "svc 0\n");
#endif
int n3f_start_main(int argc, char** argv) {
    return main(argc, argv);
}
#endif
#endif /* NOD3_FREESTANDING_RUNTIME_H */
