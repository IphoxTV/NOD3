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
typedef struct N3GFrame { N3GValue *locals, *temps; int nl, nt;
                          const char* name; } N3GFrame;
static N3GFrame n3g_frames[256];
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
static void n3g_error(const char* message) {
    n3f_puts(2, "[NOD3 runtime] ");
    n3f_puts(2, message);
    n3f_puts(2, "\n");
    for (int i = n3g_call_depth - 1; i >= 0 && i >= n3g_call_depth - 12;
         --i)
        if (i < 256 && n3g_frames[i].name) {
            n3f_puts(2, "  at ");
            n3f_puts(2, n3g_frames[i].name);
            n3f_puts(2, "()\n");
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
static inline double n3g_number(N3GValue a) {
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
static inline void n3g_enter(const char* name) {
    if (n3g_call_depth >= 256) n3g_error("recursion depth exceeded");
    n3g_frames[n3g_call_depth] = (N3GFrame){0, 0, 0, 0, name};
    n3g_call_depth++;
}
static inline void n3g_enter_native(const char* name) {
    if (n3g_call_depth >= 256) n3g_error("recursion depth exceeded");
    n3g_frames[n3g_call_depth].name = name;
    n3g_call_depth++;
}
static inline void n3g_roots_register(N3GValue* locals, size_t nl,
                                      N3GValue* temps, size_t nt) {
    if (n3g_call_depth <= 0) n3g_error("GC roots outside function");
    n3g_frames[n3g_call_depth - 1].locals = locals;
    n3g_frames[n3g_call_depth - 1].temps = temps;
    n3g_frames[n3g_call_depth - 1].nl = (int)nl;
    n3g_frames[n3g_call_depth - 1].nt = (int)nt;
}
static inline void n3g_stmt_tick(void) { }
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
    n3g_frames[--n3g_call_depth] = (N3GFrame){0};
    return result;
}
static inline N3GValue n3g_check_int(N3GValue v) {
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
static inline N3GValue n3g_check_value(N3GValue v, const char* type) {
    return n3g_typed(v, type);
}
static inline N3GValue n3g_return_fast(N3GValue v) {
    if (n3g_call_depth <= 0) n3g_error("return outside function");
    n3g_frames[--n3g_call_depth] = (N3GFrame){0};
    return v;
}
static inline N3GValue n3g_return_int(N3GValue v) {
    return n3g_return_fast(n3g_check_int(v));
}
static inline double n3g_leave_double(double v) {
    if (n3g_call_depth <= 0) n3g_error("return outside function");
    n3g_frames[--n3g_call_depth] = (N3GFrame){0};
    return v;
}
static inline int n3g_leave_bool(int v) {
    if (n3g_call_depth <= 0) n3g_error("return outside function");
    n3g_frames[--n3g_call_depth] = (N3GFrame){0};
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
static inline double n3g_finite_d(double x) {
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
static inline N3GI64 n3g_iadd(N3GI64 a, N3GI64 b) {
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
static inline N3GI64 n3g_imul(N3GI64 a, N3GI64 b) {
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
static inline long long n3g_iadd_checked_ll_hi(long long a,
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
static inline N3GI64 n3g_i64_from_number(N3GValue v) {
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
static inline void n3g_enter_depth(int depth, const char* name) {
    if (depth >= 256) n3g_error("recursion depth exceeded");
    n3g_frames[depth].name = name;
    n3g_call_depth = depth + 1;
}
static inline long long n3g_leave_i64_depth(int depth, long long v) {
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
    n3g_frames[--n3g_call_depth] = (N3GFrame){0};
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
static inline N3GValue n3g_get(N3GValue collection, N3GValue key) {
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
static inline N3GValue n3g_list_get_d(N3GValue collection,
                                      double index) {
    if (collection.kind != N3G_LIST)
        n3g_error("indexing requires list or map");
    if (index < 0 || index > 10000000) n3g_error("invalid index");
    if ((size_t)index >= collection.as.list->len)
        n3g_error("list index out of bounds");
    return collection.as.list->data[(size_t)index];
}
static inline N3GValue n3g_list_get_i(N3GValue collection,
                                      N3GI64 index) {
    if (!index.exact) return n3g_list_get_d(collection, index.d);
    if (collection.kind != N3G_LIST)
        n3g_error("indexing requires list or map");
    if (index.i < 0 || index.i > 10000000)
        n3g_error("invalid index");
    if ((size_t)index.i >= collection.as.list->len)
        n3g_error("list index out of bounds");
    return collection.as.list->data[(size_t)index.i];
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
static inline N3GValue n3g_fn_id(N3GValue f, N3GValue argc) {
    if (f.kind != N3G_FUNCTION)
        n3g_error("call requires a function value");
    if (argc.kind != N3G_NUMBER ||
        (int)argc.as.number != f.as.function->arity)
        n3g_error("function arity mismatch");
    return n3g_num(f.as.function->id < 0 ? -f.as.function->id - 1
                                         : f.as.function->id);
}
static inline N3GValue n3g_fn_env(N3GValue f) {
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
    for (size_t i = 0; i < v.as.record->len; ++i)
        if (!n3f_strcmp(v.as.record->fields[i], field)) return i;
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
    for (char* p = s; *p; ++p)
        if (*p >= 'A' && *p <= 'Z') *p = (char)(*p - 'A' + 'a');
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
static inline N3GValue n3g_b_str(N3GValue a) {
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
    char* p = (char*)n3g_malloc(x + y + 1);
    memcpy(p, a.as.str, x);
    memcpy(p + x, b.as.str, y + 1);
    return n3g_str(p);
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
