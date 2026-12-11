#ifndef NOD3_RUNTIME_H
#define NOD3_RUNTIME_H

/*
 * NOD3 Native v2.2 — Pure C11 Runtime Header (Ultimate Silicon Limit Edition)
 * Subsystems:
 *   1. N3Result:         16-byte Closed Result Algebra (/? , ?: , !: , ?)
 *   2. N3Dual & N3Dual4: Scalar & 256-bit 4-Lane SIMD/AVX2 Forward Dual Numbers
 *   3. N3AdjointTape64:  Full 64-bit Double Reverse-Mode Baur-Strassen Tape (64 Ops in L1d Ring)
 *   4. N3AdjointTape256: Single-Slot 256B Micro-Tape (20 Ops)
 *   5. N3Interval:       Conservative interval enclosures for proof-state diagnostics
 *   6. N3HeapV4Ring:     16KB L1d-Resident Circular Slot Ring (Single & Contiguous Multi-Slot)
 *   7. KKT-Constrained Levenberg-Marquardt Moore-Penrose Solver (<~)
 */

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <math.h>

#if defined(__AVX2__)
#include <immintrin.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define N3_ERR_NONE          0.0
#define N3_ERR_DIV_ZERO      1.0
#define N3_ERR_OVERFLOW      2.0
#define N3_ERR_HOST_PORT     3.0
#define N3_ERR_DOMAIN_BOUND  4.0

typedef struct {
    double  payload;
    uint8_t is_ok;
    uint8_t err_code;
    uint8_t _pad[6];
} N3Result;

typedef struct {
    double  val;
    double  d;
    uint8_t is_ok;
    uint8_t _pad[7];
} N3Dual;

/* 32-Byte 4-Lane Vectorized Dual Number: lane 0 = val, lanes 1..3 = d/dx_0, d/dx_1, d/dx_2 */
typedef struct {
    _Alignas(32) double v[4];
} N3Dual4;

typedef struct {
    double lo;
    double hi;
    bool   valid;
} N3Interval;

#define N3_SLOT_MAX_BYTES 256
#define N3_RING_CAPACITY  64

typedef union {
    uint64_t align_word;
    double   align_f64;
    uint8_t  bytes[N3_SLOT_MAX_BYTES];
} N3Slot;

typedef struct {
    N3Slot   slots[N3_RING_CAPACITY];
    uint32_t cursor;
    uint32_t peak_used;
    uint64_t total_alloc_bypasses;
} N3HeapV4Ring;

typedef enum {
    N3_OP_CONST = 0,
    N3_OP_VAR   = 1,
    N3_OP_ADD   = 2,
    N3_OP_SUB   = 3,
    N3_OP_MUL   = 4,
    N3_OP_DIV   = 5
} N3TapeOpCode;

/* 1. Single-Slot 256B Micro-Tape (20 ops, float32) */
typedef struct {
    uint8_t op;
    uint8_t lhs;
    uint8_t rhs;
    uint8_t is_ok;
    float   val;
    float   adj;
} N3TapeNode;

#define N3_TAPE_MAX_OPS 20

typedef struct {
    uint16_t   count;
    uint16_t   out_idx;
    uint32_t   _reserved;
    N3TapeNode nodes[N3_TAPE_MAX_OPS];
} N3AdjointTape256;

_Static_assert(sizeof(N3AdjointTape256) <= N3_SLOT_MAX_BYTES, "N3AdjointTape256 must fit in 256B N3Slot");

/* 2. Multi-Slot Full-Precision 64-Bit Double Adjoint Tape (64 ops, 7 contiguous N3Slots = 1544B) */
typedef struct {
    uint8_t  op;
    uint8_t  lhs;
    uint8_t  rhs;
    uint8_t  is_ok;
    uint32_t _pad;
    double   val;
    double   adj;
} N3TapeNode64; /* 24 bytes */

#define N3_TAPE64_MAX_OPS 64

typedef struct {
    uint16_t     count;
    uint16_t     out_idx;
    uint32_t     _reserved;
    N3TapeNode64 nodes[N3_TAPE64_MAX_OPS]; /* 64 * 24 + 8 = 1544 bytes (7 contiguous 256B slots) */
} N3AdjointTape64;

_Static_assert(sizeof(N3AdjointTape64) <= 7 * N3_SLOT_MAX_BYTES, "N3AdjointTape64 must fit in 7 contiguous N3Slots");

static inline void n3_ring_init(N3HeapV4Ring* ring) {
    ring->cursor = 0;
    ring->peak_used = 0;
    ring->total_alloc_bypasses = 0;
}

static inline void* n3_ring_alloc_slot(N3HeapV4Ring* ring, size_t size) {
    if (size > N3_SLOT_MAX_BYTES) return NULL;
    uint32_t idx = ring->cursor;
    ring->cursor = (ring->cursor + 1U) & (N3_RING_CAPACITY - 1U);
    if (ring->peak_used < N3_RING_CAPACITY) ring->peak_used++;
    ring->total_alloc_bypasses++;
    return (void*)ring->slots[idx].bytes;
}

/* Allocates N contiguous 256B slots in the 16KB L1d ring buffer without heap allocation */
static inline void* n3_ring_alloc_contiguous(N3HeapV4Ring* ring, size_t total_bytes) {
    uint32_t needed = (uint32_t)((total_bytes + N3_SLOT_MAX_BYTES - 1U) / N3_SLOT_MAX_BYTES);
    if (needed == 0 || needed > N3_RING_CAPACITY) return NULL;
    if (ring->cursor + needed > N3_RING_CAPACITY) {
        ring->cursor = 0;
    }
    uint32_t start = ring->cursor;
    ring->cursor = (ring->cursor + needed) & (N3_RING_CAPACITY - 1U);
    if (ring->peak_used + needed <= N3_RING_CAPACITY) ring->peak_used += needed;
    else ring->peak_used = N3_RING_CAPACITY;
    ring->total_alloc_bypasses += needed;
    return (void*)ring->slots[start].bytes;
}

static inline N3Result n3_ok(double v) {
    N3Result r = { v, 1, 0, {0,0,0,0,0,0} };
    return r;
}

static inline N3Result n3_err(uint8_t code) {
    N3Result r = { (double)code, 0, code, {0,0,0,0,0,0} };
    return r;
}

static inline N3Result n3_try_div(double a, double b) {
    if (fabs(b) < 1e-12) return n3_err(1);
    double q = a / b;
    if (!isfinite(q)) return n3_err(2);
    return n3_ok(q);
}

static inline double n3_ok_or(N3Result r, double fallback) {
    return r.is_ok ? r.payload : fallback;
}

static inline double n3_err_or(N3Result r, double fallback_code) {
    return r.is_ok ? fallback_code : r.payload;
}

static inline double n3_div_proven_fast(double a, double b) {
    /* The ordinary / operator follows IEEE-754; never silently replace a denominator. */
    return a / b;
}

static inline double n3_try_div_value(double a, double b) {
    if (!isfinite(a) || !isfinite(b) || fabs(b) < 1e-12) return NAN;
    double q = a / b;
    return isfinite(q) ? q : NAN;
}

static inline double n3_fallback_value(double candidate, double fallback) {
    return isnan(candidate) ? fallback : candidate;
}

static inline double n3_clamp(double v, double lo, double hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

/* --- Scalar Forward Dual Numbers --- */
static inline N3Dual n3_dual_const(double v) {
    N3Dual r = { v, 0.0, 1, {0} };
    return r;
}

static inline N3Dual n3_dual_var(double v, double seed_d) {
    N3Dual r = { v, seed_d, 1, {0} };
    return r;
}

static inline N3Dual n3_dual_add(N3Dual a, N3Dual b) {
    N3Dual r = { a.val + b.val, a.d + b.d, (uint8_t)(a.is_ok && b.is_ok && !isnan(a.val + b.val)), {0} };
    return r;
}

static inline N3Dual n3_dual_sub(N3Dual a, N3Dual b) {
    N3Dual r = { a.val - b.val, a.d - b.d, (uint8_t)(a.is_ok && b.is_ok && !isnan(a.val - b.val)), {0} };
    return r;
}

static inline N3Dual n3_dual_mul(N3Dual a, N3Dual b) {
    N3Dual r = { a.val * b.val, a.d * b.val + a.val * b.d, (uint8_t)(a.is_ok && b.is_ok && !isnan(a.val * b.val)), {0} };
    return r;
}

static inline N3Dual n3_dual_try_div(N3Dual a, N3Dual b) {
    if (!a.is_ok || !b.is_ok || fabs(b.val) < 1e-12) {
        N3Dual err = { 0.0, 0.0, 0, {0} };
        return err;
    }
    double q = a.val / b.val;
    if (!isfinite(q)) {
        N3Dual err = { 0.0, 0.0, 0, {0} };
        return err;
    }
    double dq = (a.d * b.val - a.val * b.d) / (b.val * b.val);
    N3Dual r = { q, dq, 1, {0} };
    return r;
}

static inline N3Dual n3_dual_ok_or(N3Dual a, N3Dual fb) {
    return a.is_ok ? a : fb;
}

/* --- 4-Lane SIMD/AVX2 Dual Numbers (val + 3 simultaneous derivatives) --- */
static inline N3Dual4 n3_dual4_make(double val, double d0, double d1, double d2) {
    N3Dual4 r = { { val, d0, d1, d2 } };
    return r;
}

static inline N3Dual4 n3_dual4_add(N3Dual4 a, N3Dual4 b) {
    N3Dual4 r;
#if defined(__AVX2__)
    __m256d va = _mm256_load_pd(a.v);
    __m256d vb = _mm256_load_pd(b.v);
    _mm256_store_pd(r.v, _mm256_add_pd(va, vb));
#else
    for (int i = 0; i < 4; ++i) r.v[i] = a.v[i] + b.v[i];
#endif
    return r;
}

static inline N3Dual4 n3_dual4_sub(N3Dual4 a, N3Dual4 b) {
    N3Dual4 r;
#if defined(__AVX2__)
    __m256d va = _mm256_load_pd(a.v);
    __m256d vb = _mm256_load_pd(b.v);
    _mm256_store_pd(r.v, _mm256_sub_pd(va, vb));
#else
    for (int i = 0; i < 4; ++i) r.v[i] = a.v[i] - b.v[i];
#endif
    return r;
}

static inline N3Dual4 n3_dual4_mul(N3Dual4 a, N3Dual4 b) {
    N3Dual4 r;
    r.v[0] = a.v[0] * b.v[0];
    r.v[1] = a.v[1] * b.v[0] + a.v[0] * b.v[1];
    r.v[2] = a.v[2] * b.v[0] + a.v[0] * b.v[2];
    r.v[3] = a.v[3] * b.v[0] + a.v[0] * b.v[3];
    return r;
}

static inline N3Dual4 n3_dual4_div(N3Dual4 a, N3Dual4 b) {
    N3Dual4 r = { { 0.0, 0.0, 0.0, 0.0 } };
    if (fabs(b.v[0]) < 1e-12) return r;
    double inv_b = 1.0 / b.v[0];
    double inv_b2 = inv_b * inv_b;
    r.v[0] = a.v[0] * inv_b;
    r.v[1] = (a.v[1] * b.v[0] - a.v[0] * b.v[1]) * inv_b2;
    r.v[2] = (a.v[2] * b.v[0] - a.v[0] * b.v[2]) * inv_b2;
    r.v[3] = (a.v[3] * b.v[0] - a.v[0] * b.v[3]) * inv_b2;
    return r;
}

/* --- Single-Slot 256B Micro-Tape Operations --- */
static inline void n3_tape_init(N3AdjointTape256* t) {
    t->count = 0;
    t->out_idx = 0;
    t->_reserved = 0;
}

static inline int n3_tape_push(N3AdjointTape256* t, N3TapeOpCode op, uint8_t lhs, uint8_t rhs, float val) {
    if (t->count >= N3_TAPE_MAX_OPS) return -1;
    uint16_t idx = t->count++;
    t->nodes[idx].op = (uint8_t)op;
    t->nodes[idx].lhs = lhs;
    t->nodes[idx].rhs = rhs;
    t->nodes[idx].is_ok = !isnan(val) ? 1U : 0U;
    t->nodes[idx].val = val;
    t->nodes[idx].adj = 0.0f;
    t->out_idx = idx;
    return (int)idx;
}

static inline void n3_tape_backward(N3AdjointTape256* t) {
    if (t->count == 0 || t->out_idx >= t->count) return;
    for (uint16_t i = 0; i < t->count; ++i) t->nodes[i].adj = 0.0f;
    t->nodes[t->out_idx].adj = 1.0f;
    for (int i = (int)t->out_idx; i >= 0; --i) {
        N3TapeNode* nd = &t->nodes[i];
        float bar = nd->adj;
        if (bar == 0.0f) continue;
        switch (nd->op) {
            case N3_OP_ADD: t->nodes[nd->lhs].adj += bar; t->nodes[nd->rhs].adj += bar; break;
            case N3_OP_SUB: t->nodes[nd->lhs].adj += bar; t->nodes[nd->rhs].adj -= bar; break;
            case N3_OP_MUL:
                t->nodes[nd->lhs].adj += bar * t->nodes[nd->rhs].val;
                t->nodes[nd->rhs].adj += bar * t->nodes[nd->lhs].val;
                break;
            case N3_OP_DIV: {
                float b_val = t->nodes[nd->rhs].val;
                if (fabsf(b_val) > 1e-12f) {
                    float inv_b = 1.0f / b_val;
                    t->nodes[nd->lhs].adj += bar * inv_b;
                    t->nodes[nd->rhs].adj -= bar * (t->nodes[nd->lhs].val * inv_b * inv_b);
                }
                break;
            }
            default: break;
        }
    }
}

/* --- Full-Precision 64-Bit Double 64-Op Adjoint Tape (Multi-Slot L1d) --- */
static inline void n3_tape64_init(N3AdjointTape64* t) {
    t->count = 0;
    t->out_idx = 0;
    t->_reserved = 0;
}

static inline int n3_tape64_push(N3AdjointTape64* t, N3TapeOpCode op, uint8_t lhs, uint8_t rhs, double val) {
    if (t->count >= N3_TAPE64_MAX_OPS) return -1;
    uint16_t idx = t->count++;
    t->nodes[idx].op = (uint8_t)op;
    t->nodes[idx].lhs = lhs;
    t->nodes[idx].rhs = rhs;
    t->nodes[idx].is_ok = !isnan(val) ? 1U : 0U;
    t->nodes[idx]._pad = 0U;
    t->nodes[idx].val = val;
    t->nodes[idx].adj = 0.0;
    t->out_idx = idx;
    return (int)idx;
}

static inline void n3_tape64_backward(N3AdjointTape64* t) {
    if (t->count == 0 || t->out_idx >= t->count) return;
    for (uint16_t i = 0; i < t->count; ++i) t->nodes[i].adj = 0.0;
    t->nodes[t->out_idx].adj = 1.0;
    for (int i = (int)t->out_idx; i >= 0; --i) {
        N3TapeNode64* nd = &t->nodes[i];
        double bar = nd->adj;
        if (bar == 0.0) continue;
        switch (nd->op) {
            case N3_OP_ADD: t->nodes[nd->lhs].adj += bar; t->nodes[nd->rhs].adj += bar; break;
            case N3_OP_SUB: t->nodes[nd->lhs].adj += bar; t->nodes[nd->rhs].adj -= bar; break;
            case N3_OP_MUL:
                t->nodes[nd->lhs].adj += bar * t->nodes[nd->rhs].val;
                t->nodes[nd->rhs].adj += bar * t->nodes[nd->lhs].val;
                break;
            case N3_OP_DIV: {
                double b_val = t->nodes[nd->rhs].val;
                if (fabs(b_val) > 1e-12) {
                    double inv_b = 1.0 / b_val;
                    t->nodes[nd->lhs].adj += bar * inv_b;
                    t->nodes[nd->rhs].adj -= bar * (t->nodes[nd->lhs].val * inv_b * inv_b);
                }
                break;
            }
            default: break;
        }
    }
}

/* --- Conservative interval enclosures; not a delta-completeness claim. --- */
static inline N3Interval n3_iv_unknown(void) {
    N3Interval iv = { -INFINITY, INFINITY, false };
    return iv;
}
static inline N3Interval n3_iv_make(double lo, double hi) {
    if (isnan(lo) || isnan(hi)) return n3_iv_unknown();
    N3Interval iv = { lo <= hi ? lo : hi, lo <= hi ? hi : lo, true };
    return iv;
}
static inline double n3_iv_width(N3Interval iv) { return iv.hi - iv.lo; }
static inline double n3_iv_down(double x) { return isfinite(x) ? nextafter(x, -INFINITY) : x; }
static inline double n3_iv_up(double x) { return isfinite(x) ? nextafter(x, INFINITY) : x; }
static inline N3Interval n3_iv_add(N3Interval a, N3Interval b) {
    if (!a.valid || !b.valid) return n3_iv_unknown();
    return n3_iv_make(n3_iv_down(a.lo + b.lo), n3_iv_up(a.hi + b.hi));
}
static inline N3Interval n3_iv_sub(N3Interval a, N3Interval b) {
    if (!a.valid || !b.valid) return n3_iv_unknown();
    return n3_iv_make(n3_iv_down(a.lo - b.hi), n3_iv_up(a.hi - b.lo));
}
static inline N3Interval n3_iv_mul(N3Interval a, N3Interval b) {
    if (!a.valid || !b.valid) return n3_iv_unknown();
    double p1 = a.lo*b.lo, p2 = a.lo*b.hi, p3 = a.hi*b.lo, p4 = a.hi*b.hi;
    if (isnan(p1) || isnan(p2) || isnan(p3) || isnan(p4)) return n3_iv_unknown();
    return n3_iv_make(n3_iv_down(fmin(fmin(p1,p2),fmin(p3,p4))),
                      n3_iv_up(fmax(fmax(p1,p2),fmax(p3,p4))));
}
static inline N3Interval n3_iv_safe_div(N3Interval a, N3Interval b, double fallback) {
    (void)fallback;
    if (!a.valid || !b.valid || (b.lo < 1e-12 && b.hi > -1e-12)) return n3_iv_unknown();
    double q1 = a.lo/b.lo, q2 = a.lo/b.hi, q3 = a.hi/b.lo, q4 = a.hi/b.hi;
    if (isnan(q1) || isnan(q2) || isnan(q3) || isnan(q4)) return n3_iv_unknown();
    return n3_iv_make(n3_iv_down(fmin(fmin(q1,q2),fmin(q3,q4))),
                      n3_iv_up(fmax(fmax(q1,q2),fmax(q3,q4))));
}
static inline N3Interval n3_iv_union(N3Interval a, N3Interval b) {
    if (!a.valid || !b.valid) return n3_iv_unknown();
    return n3_iv_make(fmin(a.lo,b.lo), fmax(a.hi,b.hi));
}

static inline uint64_t n3_merkle_fnv1a64(const char* str, uint64_t seed) {
    uint64_t h = seed ? seed : 14695981039346656037ULL;
    if (!str) return h;
    while (*str) {
        h ^= (uint64_t)(uint8_t)(*str++);
        h *= 1099511628211ULL;
    }
    return h;
}

/* KKT-Aware Levenberg-Marquardt Damped Moore-Penrose Step */
static inline void n3_moore_penrose_step(
    size_t n_vars,
    double* restrict vals,
    const double* restrict lo,
    const double* restrict hi,
    const double* restrict grads,
    double current_y,
    double desired_y
) {
    double err = current_y - desired_y;
    if (fabs(err) < 1e-7) return;
    double norm_sq = 1e-6;
    for (size_t i = 0; i < n_vars; ++i) {
        double span = hi[i] - lo[i];
        double ws = grads[i] * span;
        norm_sq += ws * ws;
    }
    for (size_t i = 0; i < n_vars; ++i) {
        double span = hi[i] - lo[i];
        double step = -err * (grads[i] * span * span) / norm_sq;
        vals[i] = n3_clamp(vals[i] + step, lo[i], hi[i]);
    }
}

#ifdef __cplusplus
}
#endif

#endif /* NOD3_RUNTIME_H */
