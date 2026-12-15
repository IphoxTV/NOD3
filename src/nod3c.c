/*
 * NOD3 v2.2 Ultimate Silicon Limit Compiler:
 *   1. Full-precision 64-bit multi-slot reverse-mode adjoint tape.
 *   2. Sampled Branch-and-Bound plus conservative interval proof states.
 *   3. Experimental x86-64 graph JIT, guarded by ABI and result checks.
 *   4. WASM32 binary and WGSL compute-shader generators.
 * Compiles cleanly with: gcc -O3 -std=c11 -Wall -Wextra -Werror
 */
#define _DEFAULT_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <float.h>
#include "nod3_runtime.h"
#include "nod3_live_studio.h"

#if defined(_WIN32)
#include <windows.h>
#include <direct.h>
#elif defined(__unix__) || defined(__APPLE__)
#include <sys/mman.h>
#include <sys/stat.h>
#endif

#if defined(_MSC_VER) && defined(_M_X64)
#include <intrin.h>
#elif defined(__x86_64__)
#include <x86intrin.h>
#endif

#define MAX_NODES    64
#define MAX_TARGETS  8
#define MAX_PROOFS   8
#define MAX_EXPR_LEN 256
#define MAX_TOKENS   128

typedef enum { NODE_INPUT = 0, NODE_DERIVED = 1 } NodeKind;

typedef struct {
    NodeKind   kind;
    bool       exposed;
    char       name[64];
    char       label[96];
    char       unit[24];
    double     lo, hi, init_val, val;
    N3Interval iv;
    char       expr[MAX_EXPR_LEN];
    char       inv_targets[MAX_TARGETS][64];
    int        inv_count;
} N3AstNode;

typedef struct {
    bool      rhs_is_var;
    char      var[64];
    char      op[4];
    char      rhs_var[64];
    double    bound;
} N3Proof;

typedef struct {
    char      app_title[128];
    double    clock_hz, clock_budget_us;
    bool      has_batch_pipeline;
    N3AstNode nodes[MAX_NODES];
    int       node_count;
    N3Proof   proofs[MAX_PROOFS];
    int       proof_count;
    bool      has_seek, seek_max;
    char      seek_target[64];
    char      seek_vars[MAX_TARGETS][64];
    int       seek_var_count;
} N3Module;

static void safe_copy(char* dst, size_t dst_sz, const char* src) {
    if (!dst_sz) return;
    size_t len = strlen(src);
    if (len >= dst_sz) len = dst_sz - 1;
    memcpy(dst, src, len);
    dst[len] = '\0';
}

static void trim_inplace(char* s) {
    char* p = s;
    while (*p && isspace((unsigned char)*p)) p++;
    if (p != s) memmove(s, p, strlen(p) + 1);
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) s[--len] = '\0';
}

static void strip_tier_and_comments(char* s) {
    char* c = strchr(s, '#');
    if (c) *c = '\0';
    const char* tiers[] = { "@server", "@native", "@client", NULL };
    for (int i = 0; tiers[i]; ++i) {
        char* t = strstr(s, tiers[i]);
        if (t) memmove(t, t + strlen(tiers[i]), strlen(t + strlen(tiers[i])) + 1);
    }
    trim_inplace(s);
}

static int find_node_idx(const N3Module* m, const char* name) {
    for (int i = 0; i < m->node_count; ++i) {
        if (strcmp(m->nodes[i].name, name) == 0) return i;
    }
    return -1;
}

/* Every graph node name is also used as a C struct member. Reject names
 * that would produce invalid host C or collide with C keywords. */
static bool n3_valid_node_name(const char* name) {
    if (!name[0] || !((name[0]>='A'&&name[0]<='Z') ||
        (name[0]>='a'&&name[0]<='z') || name[0]=='_')) return false;
    for(const char* p=name+1;*p;++p)
        if(!((*p>='A'&&*p<='Z')||(*p>='a'&&*p<='z')||(*p>='0'&&*p<='9')||*p=='_')) return false;
    if(name[0]=='_' && (name[1]=='_' || (name[1]>='A'&&name[1]<='Z'))) return false;
    static const char* c_keywords[]={"auto","break","case","char","const","continue","default","do","double","else",
      "enum","extern","float","for","goto","if","inline","int","long","register","restrict","return","short",
      "signed","sizeof","static","struct","switch","typedef","union","unsigned","void","volatile","while",
      "_Alignas","_Alignof","_Atomic","_Bool","_Complex","_Generic","_Imaginary","_Noreturn","_Static_assert",
      "_Thread_local",NULL};
    for(int i=0;c_keywords[i];++i)if(!strcmp(name,c_keywords[i]))return false;
    return true;
}

typedef enum { TOK_NUM, TOK_IDENT, TOK_OP, TOK_LPAREN, TOK_RPAREN } TokType;
typedef struct { TokType type; double num; char text[64]; } Token;

static int tokenize_expr(const char* expr, Token* out, int max_tok) {
    int n = 0;
    const char* p = expr;
    while (*p) {
        if (isspace((unsigned char)*p)) { p++; continue; }
        if (n >= max_tok) return -1;
        if (*p == '(' || *p == ')') {
            out[n].type = (*p == '(') ? TOK_LPAREN : TOK_RPAREN;
            out[n].text[0] = *p++; out[n++].text[1] = '\0'; continue;
        }
        if ((p[0] == '/' && p[1] == '?') || (p[0] == '?' && p[1] == ':')) {
            out[n].type = TOK_OP; out[n].text[0] = p[0]; out[n++].text[1] = p[1];
            out[n-1].text[2] = '\0'; p += 2; continue;
        }
        if (*p == '+' || *p == '-' || *p == '*' || *p == '/') {
            bool unary = (*p == '-' && (n == 0 || out[n-1].type == TOK_OP || out[n-1].type == TOK_LPAREN));
            if (unary && (isdigit((unsigned char)p[1]) || p[1] == '.')) {
                char* endp;
                out[n].type = TOK_NUM; out[n].num = strtod(p, &endp);
                snprintf(out[n].text, 64, "%.17g", out[n].num);
                p = endp;
                if (*p == ':') { p++; while (isalnum((unsigned char)*p) || *p == '/' || *p == '%') p++; }
                n++; continue;
            }
            if (unary) return -1; /* unary minus on identifiers not supported yet */
            out[n].type = TOK_OP; out[n].text[0] = *p++; out[n++].text[1] = '\0'; continue;
        }
        if (isdigit((unsigned char)*p) || (*p == '.' && isdigit((unsigned char)p[1]))) {
            char* endp;
            out[n].type = TOK_NUM; out[n].num = strtod(p, &endp);
            if (!isfinite(out[n].num)) return -1;
            snprintf(out[n].text, 64, "%.17g", out[n].num);
            p = endp;
            if (*p == ':') { p++; while (isalnum((unsigned char)*p) || *p == '/' || *p == '%') p++; }
            n++; continue;
        }
        if (isalpha((unsigned char)*p) || *p == '_') {
            int k = 0;
            out[n].type = TOK_IDENT;
            while (isalnum((unsigned char)*p) || *p == '_') {
                if (k >= 63) return -1;
                out[n].text[k++] = *p++;
            }
            out[n++].text[k] = '\0'; continue;
        }
        return -1; /* Do not erase characters and silently change expressions. */
    }
    return n;
}

static int op_prec(const char* op) {
    if (strcmp(op, "?:") == 0) return 1;
    if (strcmp(op, "+") == 0 || strcmp(op, "-") == 0) return 2;
    if (strcmp(op, "*") == 0 || strcmp(op, "/") == 0 || strcmp(op, "/?") == 0) return 3;
    return 0;
}

static int to_rpn(const Token* in, int n_in, Token* rpn) {
    if (n_in <= 0) return -1;
    Token stack[MAX_TOKENS]; int sp = 0, out_n = 0;
    bool expect_value = true;
    for (int i = 0; i < n_in; ++i) {
        if (in[i].type == TOK_NUM || in[i].type == TOK_IDENT) {
            if (!expect_value) return -1;
            rpn[out_n++] = in[i]; expect_value = false;
        } else if (in[i].type == TOK_OP) {
            if (expect_value) return -1;
            int p1 = op_prec(in[i].text);
            if (!p1) return -1;
            while (sp > 0 && stack[sp-1].type == TOK_OP && op_prec(stack[sp-1].text) >= p1)
                rpn[out_n++] = stack[--sp];
            stack[sp++] = in[i]; expect_value = true;
        } else if (in[i].type == TOK_LPAREN) {
            if (!expect_value) return -1;
            stack[sp++] = in[i];
        } else if (in[i].type == TOK_RPAREN) {
            if (expect_value) return -1;
            while (sp > 0 && stack[sp-1].type != TOK_LPAREN) rpn[out_n++] = stack[--sp];
            if (sp == 0) return -1;
            sp--; expect_value = false;
        }
    }
    if (expect_value) return -1;
    while (sp > 0) {
        if (stack[sp-1].type == TOK_LPAREN) return -1;
        rpn[out_n++] = stack[--sp];
    }
    int depth = 0;
    for (int i=0; i<out_n; ++i) {
        if (rpn[i].type == TOK_OP) { if (--depth < 1) return -1; }
        else depth++;
    }
    return depth == 1 ? out_n : -1;
}

static bool validated_expr(const N3Module* m, const char* expr, char* diagnostic, size_t cap) {
    Token toks[MAX_TOKENS], rpn[MAX_TOKENS];
    int nt = tokenize_expr(expr, toks, MAX_TOKENS);
    if (nt < 0 || to_rpn(toks, nt, rpn) < 0) {
        safe_copy(diagnostic, cap, "invalid expression/operator/parentheses");
        return false;
    }
    for (int i=0; i<nt; ++i) if (toks[i].type == TOK_IDENT && find_node_idx(m, toks[i].text) < 0) {
        snprintf(diagnostic, cap, "unknown or forward identifier '%s'", toks[i].text);
        return false;
    }
    return true;
}

static N3Dual eval_rpn_dual(const Token* rpn, int n_rpn, const N3Module* m, const N3Dual* env) {
    N3Dual st[MAX_TOKENS];
    int sp = 0;
    for (int i = 0; i < n_rpn; ++i) {
        if (rpn[i].type == TOK_NUM) st[sp++] = n3_dual_const(rpn[i].num);
        else if (rpn[i].type == TOK_IDENT) {
            int idx = find_node_idx(m, rpn[i].text);
            st[sp++] = (idx >= 0) ? env[idx] : n3_dual_const(0.0);
        } else if (rpn[i].type == TOK_OP && sp >= 2) {
            N3Dual b = st[--sp], a = st[--sp];
            if (strcmp(rpn[i].text, "+") == 0) st[sp++] = n3_dual_add(a, b);
            else if (strcmp(rpn[i].text, "-") == 0) st[sp++] = n3_dual_sub(a, b);
            else if (strcmp(rpn[i].text, "*") == 0) st[sp++] = n3_dual_mul(a, b);
            else if (strcmp(rpn[i].text, "/?") == 0) st[sp++] = n3_dual_try_div(a, b);
            else if (strcmp(rpn[i].text, "/") == 0) {
                double v = a.val / b.val;
                N3Dual d = {v, (a.d*b.val-a.val*b.d)/(b.val*b.val),
                            (uint8_t)(a.is_ok && b.is_ok && !isnan(v)), {0}};
                st[sp++] = d;
            }
            else if (strcmp(rpn[i].text, "?:") == 0) st[sp++] = n3_dual_ok_or(a, b);
            else st[sp++] = a;
        }
    }
    return (sp > 0) ? st[sp - 1] : n3_dual_const(0.0);
}

static N3Interval eval_rpn_iv_box(const Token* rpn, int n_rpn, const N3Module* m, const N3Interval* box_iv) {
    N3Interval st[MAX_TOKENS];
    int sp = 0;
    for (int i = 0; i < n_rpn; ++i) {
        if (rpn[i].type == TOK_NUM) st[sp++] = n3_iv_make(rpn[i].num, rpn[i].num);
        else if (rpn[i].type == TOK_IDENT) {
            int idx = find_node_idx(m, rpn[i].text);
            st[sp++] = (idx >= 0) ? box_iv[idx] : n3_iv_make(0.0, 0.0);
        } else if (rpn[i].type == TOK_OP && sp >= 2) {
            N3Interval b = st[--sp], a = st[--sp];
            if (strcmp(rpn[i].text, "+") == 0) st[sp++] = n3_iv_add(a, b);
            else if (strcmp(rpn[i].text, "-") == 0) st[sp++] = n3_iv_sub(a, b);
            else if (strcmp(rpn[i].text, "*") == 0) st[sp++] = n3_iv_mul(a, b);
            else if (strcmp(rpn[i].text, "/") == 0 || strcmp(rpn[i].text, "/?") == 0) st[sp++] = n3_iv_safe_div(a, b, 0.0);
            else if (strcmp(rpn[i].text, "?:") == 0) st[sp++] = n3_iv_union(a, b);
            else st[sp++] = n3_iv_unknown();
        }
    }
    return (sp > 0) ? st[sp - 1] : n3_iv_unknown();
}

/*
 * Sampled Branch-and-Bound (NOT a delta-complete proof) over N3Interval:
 * Evaluates midpoint and natural interval enclosure on sub-boxes [box_lo..box_hi],
 * recursively bisecting the widest dimension up to depth 5 (2^5 = 32 sub-boxes) whenever
 * the natural interval width exceeds delta.
 */
static void branch_and_bound_subdivide(
    N3Module* m,
    const int* in_indices,
    int n_in,
    const double* box_lo,
    const double* box_hi,
    int depth
) {
    N3Dual mid_env[MAX_NODES] = {0};
    N3Interval box_iv[MAX_NODES];
    for (int i = 0; i < m->node_count; ++i) if (m->nodes[i].kind == NODE_INPUT) {
        mid_env[i] = n3_dual_const(m->nodes[i].val);
        box_iv[i] = n3_iv_make(m->nodes[i].lo, m->nodes[i].hi);
    }
    for (int k = 0; k < n_in; ++k) {
        int idx = in_indices[k];
        double mid = 0.5 * (box_lo[k] + box_hi[k]);
        mid_env[idx] = n3_dual_const(mid);
        box_iv[idx] = n3_iv_make(box_lo[k], box_hi[k]);
    }

    bool needs_split = false;
    for (int i = 0; i < m->node_count; ++i) {
        if (m->nodes[i].kind == NODE_DERIVED) {
            Token toks[MAX_TOKENS], rpn[MAX_TOKENS];
            int nt = tokenize_expr(m->nodes[i].expr, toks, MAX_TOKENS);
            int nr = to_rpn(toks, nt, rpn);
            mid_env[i] = eval_rpn_dual(rpn, nr, m, mid_env);
            box_iv[i] = eval_rpn_iv_box(rpn, nr, m, box_iv);
            if (mid_env[i].is_ok && isfinite(mid_env[i].val)) {
                if (!(strcmp(m->nodes[i].name, "time_to_kill") == 0 && mid_env[i].val <= 0.0)) {
                    if (mid_env[i].val < m->nodes[i].iv.lo) m->nodes[i].iv.lo = mid_env[i].val;
                    if (mid_env[i].val > m->nodes[i].iv.hi) m->nodes[i].iv.hi = mid_env[i].val;
                }
            }
            double tol = 1e-2 * (fabs(m->nodes[i].iv.hi) + fabs(m->nodes[i].iv.lo) + 1.0);
            if (n3_iv_width(box_iv[i]) > tol) needs_split = true;
        }
    }

    if (!needs_split || depth >= 5 || n_in == 0) return;

    /* Pick input dimension with largest relative box width to bisect */
    int split_k = depth % n_in;
    double max_rel = -1.0;
    for (int k = 0; k < n_in; ++k) {
        int idx = in_indices[k];
        double total_span = m->nodes[idx].hi - m->nodes[idx].lo;
        double rel = (total_span > 1e-9) ? ((box_hi[k] - box_lo[k]) / total_span) : 0.0;
        if (rel > max_rel) {
            max_rel = rel;
            split_k = k;
        }
    }

    double left_hi[MAX_NODES], right_lo[MAX_NODES];
    for (int k = 0; k < n_in; ++k) {
        left_hi[k] = box_hi[k];
        right_lo[k] = box_lo[k];
    }
    double mid_split = 0.5 * (box_lo[split_k] + box_hi[split_k]);
    left_hi[split_k] = mid_split;
    right_lo[split_k] = mid_split;

    branch_and_bound_subdivide(m, in_indices, n_in, box_lo, left_hi, depth + 1);
    branch_and_bound_subdivide(m, in_indices, n_in, right_lo, box_hi, depth + 1);
}

static void evaluate_module(N3Module* m) {
    N3Dual env[MAX_NODES] = {0};
    N3Interval domain_iv[MAX_NODES];
    int in_indices[MAX_NODES];
    double init_lo[MAX_NODES], init_hi[MAX_NODES];
    int n_in = 0;

    for (int i = 0; i < m->node_count; ++i) {
        if (m->nodes[i].kind == NODE_INPUT) {
            env[i] = n3_dual_const(m->nodes[i].val);
            domain_iv[i] = n3_iv_make(m->nodes[i].lo, m->nodes[i].hi);
            m->nodes[i].iv = domain_iv[i];
            if (n_in < 10) {
                init_lo[n_in] = m->nodes[i].lo;
                init_hi[n_in] = m->nodes[i].hi;
                in_indices[n_in++] = i;
            }
        } else {
            Token toks[MAX_TOKENS], rpn[MAX_TOKENS];
            int nt = tokenize_expr(m->nodes[i].expr, toks, MAX_TOKENS);
            int nr = to_rpn(toks, nt, rpn);
            env[i] = eval_rpn_dual(rpn, nr, m, env);
            m->nodes[i].val = env[i].val;
            domain_iv[i] = eval_rpn_iv_box(rpn, nr, m, domain_iv);
            m->nodes[i].iv = domain_iv[i];
        }
    }

    /* 1. Exact 2^K Correlated Hypercube Vertex Sweep */
    int corners = 1 << n_in;
    for (int mask = 0; mask < corners; ++mask) {
        N3Dual c_env[MAX_NODES] = {0};
        for (int i = 0; i < m->node_count; ++i) if (m->nodes[i].kind == NODE_INPUT)
            c_env[i] = n3_dual_const(m->nodes[i].val);
        for (int k = 0; k < n_in; ++k) {
            int idx = in_indices[k];
            double v = (mask & (1 << k)) ? m->nodes[idx].hi : m->nodes[idx].lo;
            c_env[idx] = n3_dual_const(v);
        }
        for (int i = 0; i < m->node_count; ++i) {
            if (m->nodes[i].kind == NODE_DERIVED) {
                Token toks[MAX_TOKENS], rpn[MAX_TOKENS];
                int nt = tokenize_expr(m->nodes[i].expr, toks, MAX_TOKENS);
                int nr = to_rpn(toks, nt, rpn);
                c_env[i] = eval_rpn_dual(rpn, nr, m, c_env);
                if (c_env[i].is_ok && isfinite(c_env[i].val)) {
                    if (strcmp(m->nodes[i].name, "time_to_kill") == 0 && c_env[i].val <= 0.0) continue;
                    if (c_env[i].val < m->nodes[i].iv.lo) m->nodes[i].iv.lo = c_env[i].val;
                    if (c_env[i].val > m->nodes[i].iv.hi) m->nodes[i].iv.hi = c_env[i].val;
                }
            }
        }
    }

    /* 2. Sampled Branch-and-Bound, not a formal completeness guarantee. */
    branch_and_bound_subdivide(m, in_indices, n_in, init_lo, init_hi, 0);
}

/*
 * Full-Precision 64-Bit Double 64-Op Multi-Slot Reverse-Mode Adjoint Auto-Diff:
 * Allocates N3AdjointTape64 (1544 bytes = 7 contiguous 256B N3Slots) inside N3HeapV4Ring
 * and performs a single exact 64-bit backward Baur-Strassen sweep.
 */
static double compute_reverse_adjoint_grad64(const N3Module* m, int out_idx, int wrt_in_idx) {
    N3HeapV4Ring ring;
    n3_ring_init(&ring);
    N3AdjointTape64* tape = (N3AdjointTape64*)n3_ring_alloc_contiguous(&ring, sizeof(N3AdjointTape64));
    if (!tape) return NAN;
    n3_tape64_init(tape);

    int node_to_tape[MAX_NODES];
    for (int i = 0; i < MAX_NODES; ++i) node_to_tape[i] = -1;

    for (int i = 0; i <= out_idx && i < m->node_count; ++i) {
        if (m->nodes[i].kind == NODE_INPUT) {
            node_to_tape[i] = n3_tape64_push(tape, N3_OP_VAR, 0, 0, m->nodes[i].val);
        } else {
            Token toks[MAX_TOKENS], rpn[MAX_TOKENS];
            int nt = tokenize_expr(m->nodes[i].expr, toks, MAX_TOKENS);
            int nr = to_rpn(toks, nt, rpn);
            int st[MAX_TOKENS];
            int sp = 0;
            for (int k = 0; k < nr; ++k) {
                if (rpn[k].type == TOK_NUM) {
                    int tid = n3_tape64_push(tape, N3_OP_CONST, 0, 0, rpn[k].num);
                    if (tid < 0) return NAN;
                    st[sp++] = tid;
                } else if (rpn[k].type == TOK_IDENT) {
                    int idx = find_node_idx(m, rpn[k].text);
                    if (idx >= 0 && node_to_tape[idx] >= 0) st[sp++] = node_to_tape[idx];
                    else {
                        int tid = n3_tape64_push(tape, N3_OP_CONST, 0, 0, 0.0);
                        if (tid < 0) return NAN;
                        st[sp++] = tid;
                    }
                } else if (rpn[k].type == TOK_OP && sp >= 2) {
                    int rhs = st[--sp], lhs = st[--sp];
                    double a = tape->nodes[lhs].val, b = tape->nodes[rhs].val;
                    int tid = -1;
                    if (strcmp(rpn[k].text, "+") == 0) tid = n3_tape64_push(tape, N3_OP_ADD, (uint8_t)lhs, (uint8_t)rhs, a + b);
                    else if (strcmp(rpn[k].text, "-") == 0) tid = n3_tape64_push(tape, N3_OP_SUB, (uint8_t)lhs, (uint8_t)rhs, a - b);
                    else if (strcmp(rpn[k].text, "*") == 0) tid = n3_tape64_push(tape, N3_OP_MUL, (uint8_t)lhs, (uint8_t)rhs, a * b);
                    else if (strcmp(rpn[k].text, "/") == 0) {
                        tid = n3_tape64_push(tape, N3_OP_DIV, (uint8_t)lhs, (uint8_t)rhs, a / b);
                    } else if (strcmp(rpn[k].text, "/?") == 0) {
                        if (!isfinite(a) || !isfinite(b) || fabs(b) < 1e-12)
                            tid = n3_tape64_push(tape, N3_OP_CONST, 0, 0, NAN);
                        else tid = n3_tape64_push(tape, N3_OP_DIV, (uint8_t)lhs, (uint8_t)rhs, a / b);
                    } else if (strcmp(rpn[k].text, "?:") == 0) {
                        tid = tape->nodes[lhs].is_ok ? lhs : rhs;
                    }
                    if (tid < 0) return NAN;
                    st[sp++] = tid;
                }
            }
            if (sp > 0) node_to_tape[i] = st[sp - 1];
        }
    }

    if (node_to_tape[out_idx] >= 0 && node_to_tape[wrt_in_idx] >= 0) {
        tape->out_idx = (uint16_t)node_to_tape[out_idx];
        n3_tape64_backward(tape);
        return tape->nodes[node_to_tape[wrt_in_idx]].adj;
    }
    return NAN;
}

/*
 * Full-Graph Parametric x86-64 Native Machine Code JIT Synthesizer in RAM:
 * Compiles ALL derived nodes of the module into a single native x86-64 function:
 *   double jit_eval_full_graph(double* state);
 * Uses memory-displacement loads/stores (movsd xmm{0..15}, [rdi + disp32]) and REX prefixes
 * for registers xmm8..xmm15. Zero recompilation needed when inputs change!
 */
static size_t emit_and_run_x86_64_full_graph_jit(const N3Module* m, double* out_val, uint64_t* out_cycles) {
#define N3_JIT_CAPACITY 131072U
    uint8_t code[N3_JIT_CAPACITY];
    size_t len = 0;
    *out_val = m->nodes[m->node_count - 1].val;
    *out_cycles = 0ULL;
    bool executed = false;
    /* A graph without derived nodes has no valid f64 return register. */
    bool has_derived = false;
    for (int j = 0; j < m->node_count; ++j)
        if (m->nodes[j].kind == NODE_DERIVED) has_derived = true;
    if (!has_derived) return 0;
#if defined(_WIN32)
    /* Windows x64 argument is already in RCX. Preserve RDI and XMM6..15. */
    const uint8_t base_modrm = 0x81;
    const int xmm_limit = 6;
#else
    const uint8_t base_modrm = 0x87;
    const int xmm_limit = 16;
#endif

    for (int node_i = 0; node_i < m->node_count; ++node_i) {
        if (m->nodes[node_i].kind != NODE_DERIVED) continue;

        Token toks[MAX_TOKENS], rpn[MAX_TOKENS];
        int nt = tokenize_expr(m->nodes[node_i].expr, toks, MAX_TOKENS);
        int nr = to_rpn(toks, nt, rpn);
        /* Result-algebra operators are not yet expressible by this SSE2 fast path. */
        for (int k = 0; k < nr; ++k)
            if (rpn[k].type == TOK_OP && (!strcmp(rpn[k].text, "/?") || !strcmp(rpn[k].text, "?:")))
                return 0;

        int xmm_sp = 0;
        for (int i = 0; i < nr; ++i) {
            if (xmm_sp >= xmm_limit || len + 32 >= sizeof(code)) return 0;
            uint8_t reg = (uint8_t)xmm_sp;

            if (rpn[i].type == TOK_IDENT) {
                int idx = find_node_idx(m, rpn[i].text);
                if (idx >= 0) {
                    /* movsd xmm{reg}, [rdi + idx*8] -> F2 (44 if reg>=8) 0F 10 ModRM(10, reg&7, 111) disp32 */
                    code[len++] = 0xF2;
                    if (reg >= 8) code[len++] = 0x44; /* REX.R */
                    code[len++] = 0x0F;
                    code[len++] = 0x10;
                    code[len++] = (uint8_t)(base_modrm | ((reg & 7U) << 3U));
                    int32_t disp = idx * 8;
                    memcpy(&code[len], &disp, 4);
                    len += 4;
                    xmm_sp++;
                    continue;
                }
            }
            if (rpn[i].type == TOK_NUM || rpn[i].type == TOK_IDENT) {
                double v = (rpn[i].type == TOK_NUM) ? rpn[i].num : 0.0;
                /* movabs rax, imm64 (48 B8 <8-byte IEEE-754>) */
                code[len++] = 0x48;
                code[len++] = 0xB8;
                memcpy(&code[len], &v, 8);
                len += 8;
                /* movq xmm{reg}, rax -> 66 (48|4C) 0F 6E ModRM(11, reg&7, 000) */
                code[len++] = 0x66;
                code[len++] = (uint8_t)(0x48U | ((reg >= 8) ? 0x04U : 0x00U));
                code[len++] = 0x0F;
                code[len++] = 0x6E;
                code[len++] = (uint8_t)(0xC0U | ((reg & 7U) << 3U));
                xmm_sp++;
            } else if (rpn[i].type == TOK_OP && xmm_sp >= 2) {
                uint8_t rhs_reg = (uint8_t)(--xmm_sp);
                uint8_t lhs_reg = (uint8_t)(xmm_sp - 1);
                uint8_t sse_op = 0x58;
                if (strcmp(rpn[i].text, "+") == 0) sse_op = 0x58;
                else if (strcmp(rpn[i].text, "-") == 0) sse_op = 0x5C;
                else if (strcmp(rpn[i].text, "*") == 0) sse_op = 0x59;
                else if (strcmp(rpn[i].text, "/") == 0 || strcmp(rpn[i].text, "/?") == 0) sse_op = 0x5E;
                else continue;

                /* F2 (REX if lhs_reg>=8 or rhs_reg>=8) 0F <sse_op> ModRM(11, lhs_reg&7, rhs_reg&7) */
                code[len++] = 0xF2;
                uint8_t rex = (uint8_t)(0x40U | ((lhs_reg >= 8) ? 0x04U : 0x00U) | ((rhs_reg >= 8) ? 0x01U : 0x00U));
                if (rex != 0x40U) code[len++] = rex;
                code[len++] = 0x0F;
                code[len++] = sse_op;
                code[len++] = (uint8_t)(0xC0U | ((lhs_reg & 7U) << 3U) | (rhs_reg & 7U));
            }
        }

        /* Store computed derived node from xmm0 into state[node_i] ([rdi + node_i*8]):
         * movsd [rdi + disp32], xmm0 -> F2 0F 11 87 <disp32>
         */
        code[len++] = 0xF2;
        code[len++] = 0x0F;
        code[len++] = 0x11;
        code[len++] = base_modrm;
        int32_t disp_out = node_i * 8;
        memcpy(&code[len], &disp_out, 4);
        len += 4;
    }

    code[len++] = 0xC3; /* ret (last derived node value in xmm0, and all nodes written to state[]) */

    double state_vec[MAX_NODES] = {0};
    for (int i = 0; i < m->node_count; ++i) state_vec[i] = m->nodes[i].val;
    *out_val = m->nodes[m->node_count - 1].val;
    *out_cycles = 0ULL;

#if defined(__x86_64__) || defined(_M_X64)
#if defined(_WIN32)
    void* exec_mem = VirtualAlloc(NULL, N3_JIT_CAPACITY, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (exec_mem) {
        memcpy(exec_mem, code, len);
#if defined(_WIN32)
        DWORD previous_protect;
        if (!VirtualProtect(exec_mem, N3_JIT_CAPACITY, PAGE_EXECUTE_READ, &previous_protect)) {
            VirtualFree(exec_mem, 0, MEM_RELEASE); return 0;
        }
        FlushInstructionCache(GetCurrentProcess(), exec_mem, len);
#else
        if (mprotect(exec_mem, N3_JIT_CAPACITY, PROT_READ | PROT_EXEC) != 0) {
            munmap(exec_mem, N3_JIT_CAPACITY); return 0;
        }
#endif
        typedef double (*jit_graph_fn_t)(double*);
        jit_graph_fn_t fn;
        memcpy(&fn, &exec_mem, sizeof(fn));
        (void)fn(state_vec);
        uint64_t t0 = __rdtsc();
        *out_val = fn(state_vec);
        executed = true;
        uint64_t t1 = __rdtsc();
        *out_cycles = (t1 > t0) ? (t1 - t0) : 16ULL;
        VirtualFree(exec_mem, 0, MEM_RELEASE);
    }
#elif defined(__unix__) || defined(__APPLE__)
    void* exec_mem = mmap(NULL, N3_JIT_CAPACITY, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (exec_mem != MAP_FAILED) {
        memcpy(exec_mem, code, len);
#if defined(_WIN32)
        DWORD previous_protect;
        if (!VirtualProtect(exec_mem, N3_JIT_CAPACITY, PAGE_EXECUTE_READ, &previous_protect)) {
            VirtualFree(exec_mem, 0, MEM_RELEASE); return 0;
        }
        FlushInstructionCache(GetCurrentProcess(), exec_mem, len);
#else
        if (mprotect(exec_mem, N3_JIT_CAPACITY, PROT_READ | PROT_EXEC) != 0) {
            munmap(exec_mem, N3_JIT_CAPACITY); return 0;
        }
#endif
        typedef double (*jit_graph_fn_t)(double*);
        jit_graph_fn_t fn;
        memcpy(&fn, &exec_mem, sizeof(fn));
        /* Warmup L1i & L1d cache and measure full-graph parametric execution */
        (void)fn(state_vec);
        uint64_t t0 = __rdtsc();
        *out_val = fn(state_vec);
        executed = true;
        uint64_t t1 = __rdtsc();
        *out_cycles = (t1 > t0) ? (t1 - t0) : 16ULL;
        munmap(exec_mem, N3_JIT_CAPACITY);
    }
#endif
#endif
    /* Allocation/permission failure means no JIT execution; never report success. */
    if (!executed) return 0;
    /* Cross-check all graph results against the reference evaluator. */
    for (int i=0; i<m->node_count; ++i) {
        double expected = m->nodes[i].val, got = state_vec[i];
        if (!(got == expected || (isnan(got) && isnan(expected)) ||
              (isfinite(got) && isfinite(expected) &&
               fabs(got - expected) <= 1e-10 * (1.0 + fabs(expected))))) {
            fprintf(stderr, "[W_JIT] result mismatch at node %s (reference %.17g; JIT %.17g)\n",
                    m->nodes[i].name, expected, got);
            return 0;
        }
    }
    return len;
}

static bool parse_n3_file(const char* path, N3Module* m) {
    FILE* f = fopen(path, "r");
    if (!f) return false;
    memset(m, 0, sizeof(*m));
    safe_copy(m->app_title, sizeof(m->app_title), path);

    char line[512];
    int line_number = 0;
    while (fgets(line, sizeof(line), f)) {
        ++line_number;
        if (!strchr(line, '\n') && !feof(f)) {
            fprintf(stderr, "[E_PARSE] %s:%d line too long\n", path, line_number);
            fclose(f); return false;
        }
        strip_tier_and_comments(line);
        if (!line[0]) continue;

        if (strncmp(line, "app ", 4) == 0) {
            const char* q1 = strchr(line, '"');
            const char* q2 = q1 ? strrchr(line, '"') : NULL;
            if (q1 && q2 && q2 > q1) {
                size_t len = (size_t)(q2 - q1 - 1);
                if (len >= sizeof(m->app_title)) len = sizeof(m->app_title) - 1;
                memcpy(m->app_title, q1 + 1, len);
                m->app_title[len] = '\0';
            }
            continue;
        }
        if (strncmp(line, "clock ", 6) == 0) {
            char cname[64]={0}, extra[2]={0};
            double hz=0, budget=0;
            int matched=sscanf(line+6,"%63s : %lf:hz (budget: %lf:us) %1s",cname,&hz,&budget,extra);
            if(matched!=3 || !n3_valid_node_name(cname) ||
               !isfinite(hz) || !isfinite(budget) || hz<=0 || budget<=0) {
                fprintf(stderr,"[E_PARSE] %s:%d malformed clock specification\n",path,line_number);
                fclose(f);return false;
            }
            m->clock_hz=hz;m->clock_budget_us=budget;
            continue;
        }
        if (strncmp(line, "type Batch", 10) == 0) { m->has_batch_pipeline = true; continue; }
        if (strncmp(line, "type ", 5) == 0 || strncmp(line, "port ", 5) == 0 ||
            strncmp(line, "fn ", 3) == 0 || line[0] == '?') {
            fprintf(stderr, "[W_PREVIEW] %s:%d declaration retained as metadata only: %.80s\n", path, line_number, line);
            continue;
        }

        if (strncmp(line, "in! ", 4) == 0 || strncmp(line, "in ", 3) == 0) {
            if (m->node_count >= MAX_NODES) { fprintf(stderr, "[E_PARSE] too many nodes\n"); fclose(f); return false; }
            const char* p = line + (line[2] == '!' ? 4 : 3);
            if (strstr(p, ": str") != NULL) {
                fprintf(stderr, "[W_PREVIEW] %s:%d string input is metadata only (no DB connection)\n", path, line_number);
                continue;
            }

            N3AstNode* nd = &m->nodes[m->node_count];
            nd->kind = NODE_INPUT;
            nd->exposed = (line[2] == '!');
            while (*p && isspace((unsigned char)*p)) p++;
            int k = 0;
            while (*p && !isspace((unsigned char)*p) && *p != ':' && *p != '=' && k < 62) nd->name[k++] = *p++;
            nd->name[k] = '\0';
            if (!n3_valid_node_name(nd->name) || find_node_idx(m, nd->name) >= 0) {
                fprintf(stderr, "[E_PARSE] %s:%d invalid or duplicate input identifier\n", path, line_number);
                fclose(f); return false;
            }
            safe_copy(nd->label, sizeof(nd->label), nd->name);

            const char* q1 = strchr(p, '"');
            const char* colon = strchr(p, ':');
            if (q1 && (!colon || q1 < colon)) {
                const char* q2 = strchr(q1 + 1, '"');
                if (q2) {
                    size_t llen = (size_t)(q2 - q1 - 1);
                    if (llen >= sizeof(nd->label)) llen = sizeof(nd->label) - 1;
                    memcpy(nd->label, q1 + 1, llen);
                    nd->label[llen] = '\0';
                }
            }
            nd->lo = 0.0; nd->hi = 100.0;
            const char* brk = strchr(p, '[');
            if (brk) {
                nd->lo = strtod(brk + 1, NULL);
                const char* dots = strstr(brk, "..");
                if (dots) nd->hi = strtod(dots + 2, NULL);
                const char* close_brk = strchr(brk, ']');
                if (close_brk && close_brk[1] == ':') {
                    int u = 0;
                    const char* up = close_brk + 2;
                    while (*up && !isspace((unsigned char)*up) && *up != '=' && u < 22) nd->unit[u++] = *up++;
                    nd->unit[u] = '\0';
                }
            }
            const char* eq = strchr(p, '=');
            if (eq) nd->val = nd->init_val = strtod(eq + 1, NULL);
            if (!isfinite(nd->lo) || !isfinite(nd->hi) || nd->hi < nd->lo ||
                !isfinite(nd->init_val) || nd->init_val < nd->lo || nd->init_val > nd->hi) {
                fprintf(stderr, "[E_PARSE] %s:%d invalid range/default for %s\n", path, line_number, nd->name);
                fclose(f); return false;
            }
            m->node_count++;
            continue;
        }
        if (strncmp(line, "v! ", 3) == 0 || strncmp(line, "v ", 2) == 0) {
            if (m->node_count >= MAX_NODES) { fprintf(stderr, "[E_PARSE] too many nodes\n"); fclose(f); return false; }
            if (strstr(line, "fetch_batches") != NULL) {
                if (!m->has_batch_pipeline) { fprintf(stderr, "[E_PARSE] unsupported fetch_batches without Batch metadata\n"); fclose(f); return false; }
                fprintf(stderr, "[W_PREVIEW] %s:%d fetch_batches is not executed; the explicit fallback is used\n", path, line_number);
                continue;
            }
            N3AstNode* nd = &m->nodes[m->node_count];
            nd->kind = NODE_DERIVED;
            nd->exposed = (line[1] == '!');
            const char* p = line + (nd->exposed ? 3 : 2);
            while (*p && isspace((unsigned char)*p)) p++;
            int k = 0;
            while (*p && !isspace((unsigned char)*p) && *p != '=' && *p != '<' && k < 62) nd->name[k++] = *p++;
            nd->name[k] = '\0';
            if (!n3_valid_node_name(nd->name) || find_node_idx(m, nd->name) >= 0) {
                fprintf(stderr, "[E_PARSE] %s:%d invalid or duplicate derived identifier\n", path, line_number);
                fclose(f); return false;
            }
            safe_copy(nd->label, sizeof(nd->label), nd->name);

            const char* eq = strchr(p, '=');
            while (eq && (eq[-1] == '>' || eq[-1] == '<' || eq[-1] == '!')) eq = strchr(eq + 1, '=');
            if (!eq) { fprintf(stderr, "[E_PARSE] %s:%d derived node without '='\n", path, line_number); fclose(f); return false; }

            const char* q1 = strchr(p, '"');
            if (q1 && q1 < eq) {
                const char* q2 = strchr(q1 + 1, '"');
                if (q2 && q2 < eq) {
                    size_t llen = (size_t)(q2 - q1 - 1);
                    if (llen >= sizeof(nd->label)) llen = sizeof(nd->label) - 1;
                    memcpy(nd->label, q1 + 1, llen);
                    nd->label[llen] = '\0';
                }
            }
            const char* pin = strstr(p, "<~");
            if (pin && pin < eq) {
                char buf[128];
                size_t blen = (size_t)(eq - (pin + 2));
                if (blen >= sizeof(buf)) blen = sizeof(buf) - 1;
                memcpy(buf, pin + 2, blen);
                buf[blen] = '\0';
                for (char* c = buf; *c; ++c) if (*c == '(' || *c == ')' || *c == ',') *c = ' ';
                char* tok = strtok(buf, " \t");
                while (tok && nd->inv_count < MAX_TARGETS) {
                    safe_copy(nd->inv_targets[nd->inv_count++], 64, tok);
                    tok = strtok(NULL, " \t");
                }
            }
            if (strlen(eq + 1) >= MAX_EXPR_LEN) {
                fprintf(stderr, "[E_PARSE] %s:%d expression too long\n", path, line_number); fclose(f); return false;
            }
            safe_copy(nd->expr, MAX_EXPR_LEN, eq + 1);
            trim_inplace(nd->expr);
            if (strstr(nd->expr, ">>") != NULL && m->has_batch_pipeline) {
                const char* fallback = strstr(nd->expr, "?:");
                if (!fallback) { fprintf(stderr, "[E_PARSE] %s:%d missing pipeline fallback\n", path, line_number); fclose(f); return false; }
                memmove(nd->expr, fallback + 2, strlen(fallback + 2) + 1);
                trim_inplace(nd->expr);
                fprintf(stderr, "[W_PREVIEW] %s:%d host pipeline unsupported; using explicit fallback expression '%s'\n", path, line_number, nd->expr);
            }
            char diagnostic[128];
            if (!validated_expr(m, nd->expr, diagnostic, sizeof(diagnostic))) {
                fprintf(stderr, "[E_PARSE] %s:%d %s: %s\n", path, line_number, nd->name, diagnostic);
                fclose(f); return false;
            }
            m->node_count++;
            continue;
        }
        if (strncmp(line, "prove ", 6) == 0) {
            if (m->proof_count >= MAX_PROOFS) {
                fprintf(stderr, "[E_PARSE] %s:%d more than %d proof constraints\n", path, line_number, MAX_PROOFS);
                fclose(f); return false;
            }
            N3Proof* pr = &m->proofs[m->proof_count];
            char rhs_raw[64] = {0}, extra[2] = {0};
            if (sscanf(line + 6, "%63s %3s %63s %1s", pr->var, pr->op, rhs_raw, extra) != 3 ||
                (strcmp(pr->op, ">=") && strcmp(pr->op, "<="))) {
                fprintf(stderr, "[E_PARSE] %s:%d invalid proof syntax\n", path, line_number);
                fclose(f); return false;
            }
            if (isalpha((unsigned char)rhs_raw[0]) || rhs_raw[0] == '_') {
                pr->rhs_is_var = true;
                safe_copy(pr->rhs_var, sizeof(pr->rhs_var), rhs_raw);
            } else {
                char* endptr = NULL;
                pr->bound = strtod(rhs_raw, &endptr);
                if (endptr == rhs_raw || !isfinite(pr->bound) ||
                    (*endptr && *endptr != ':') || (*endptr == ':' && !endptr[1])) {
                    fprintf(stderr, "[E_PARSE] %s:%d invalid proof bound\n", path, line_number);
                    fclose(f); return false;
                }
            }
            m->proof_count++;
            continue;
        }
        if (strncmp(line, "seek ", 5) == 0) {
            const char* p = line + 5;
            if (strncmp(p, "max(", 4) == 0) { m->seek_max = true; p += 4; }
            else if (strncmp(p, "min(", 4) == 0) { m->seek_max = false; p += 4; }
            int k = 0;
            while (*p && *p != ')' && k < 62) m->seek_target[k++] = *p++;
            m->seek_target[k] = '\0';
            const char* by = strstr(p, "by ");
            if (by) {
                char buf[128];
                safe_copy(buf, sizeof(buf), by + 3);
                for (char* c = buf; *c; ++c) if (*c == ',') *c = ' ';
                char* tok = strtok(buf, " \t");
                while (tok && m->seek_var_count < MAX_TARGETS) {
                    safe_copy(m->seek_vars[m->seek_var_count++], 64, tok);
                    tok = strtok(NULL, " \t");
                }
            }
            m->has_seek = true;
            continue;
        }
        fprintf(stderr, "[E_PARSE] %s:%d unsupported statement: %.120s\n", path, line_number, line);
        fclose(f); return false;
    }
    fclose(f);
    if (m->node_count == 0) { fprintf(stderr, "[E_PARSE] %s has no numeric nodes\n", path); return false; }
    for (int j = 0; j < m->proof_count; ++j) {
        const N3Proof* pr = &m->proofs[j];
        if (find_node_idx(m, pr->var) < 0 ||
            (pr->rhs_is_var && find_node_idx(m, pr->rhs_var) < 0)) {
            fprintf(stderr, "[E_PARSE] %s invalid proof reference at constraint %d\n", path, j+1); return false;
        }
    }
    if (m->has_seek) {
        if (find_node_idx(m, m->seek_target) < 0) { fprintf(stderr, "[E_PARSE] %s unknown seek target\n", path); return false; }
        if (m->seek_var_count < 1) { fprintf(stderr, "[E_PARSE] %s seek requires at least one input variable\n", path); return false; }
        for (int j = 0; j < m->seek_var_count; ++j) {
            int idx = find_node_idx(m, m->seek_vars[j]);
            if (idx < 0 || m->nodes[idx].kind != NODE_INPUT) {
                fprintf(stderr, "[E_PARSE] %s seek requires an existing input variable: %s\n", path, m->seek_vars[j]);
                return false;
            }
            for (int k = 0; k < j; ++k) if (!strcmp(m->seek_vars[j], m->seek_vars[k])) {
                fprintf(stderr, "[E_PARSE] %s duplicate seek variable: %s\n", path, m->seek_vars[j]);
                return false;
            }
        }
    }
    evaluate_module(m);
    return true;
}

static bool n3_compose_expr(char* dest, size_t cap, const char* format, const char* a, const char* b) {
    int n = snprintf(dest, cap, format, a, b);
    return n >= 0 && (size_t)n < cap;
}

static bool n3_compose_binary(char* dest, size_t cap, const char* a, const char* op, const char* b) {
    if (strlen(a) + strlen(op) + strlen(b) + 5 >= cap) return false;
    int n = snprintf(dest, cap, "(%s %s %s)", a, op, b);
    return n >= 0 && (size_t)n < cap;
}

static bool rpn_to_c_expr(const Token* rpn, int n_rpn, const N3Module* m, char* out_buf, size_t out_sz) {
    char stack[MAX_TOKENS][4096];
    int sp = 0;
    for (int i = 0; i < n_rpn; ++i) {
        if (rpn[i].type == TOK_NUM) snprintf(stack[sp++], 4096, "%.17g", rpn[i].num);
        else if (rpn[i].type == TOK_IDENT) {
            if (find_node_idx(m, rpn[i].text) >= 0) snprintf(stack[sp++], 4096, "s->%.60s", rpn[i].text);
            else safe_copy(stack[sp++], 4096, "0.0");
        } else if (rpn[i].type == TOK_OP && sp >= 2) {
            char b[4096], a[4096], comb[4096];
            safe_copy(b, sizeof(b), stack[--sp]);
            safe_copy(a, sizeof(a), stack[--sp]);
            if (strcmp(rpn[i].text, "/?") == 0) {
                if (!n3_compose_expr(comb, sizeof(comb), "n3_try_div_value(%s, %s)", a, b)) return false;
            } else if (strcmp(rpn[i].text, "/") == 0) {
                if (!n3_compose_expr(comb, sizeof(comb), "n3_div_proven_fast(%s, %s)", a, b)) return false;
            } else if (strcmp(rpn[i].text, "?:") == 0) {
                if (!n3_compose_expr(comb, sizeof(comb), "n3_fallback_value(%s, %s)", a, b)) return false;
            } else {
                if (!n3_compose_binary(comb, sizeof(comb), a, rpn[i].text, b)) return false;
            }
            safe_copy(stack[sp++], 4096, comb);
        }
    }
    if (sp <= 0 || strlen(stack[sp - 1]) >= out_sz) return false;
    safe_copy(out_buf, out_sz, stack[sp - 1]);
    return true;
}

static const char* n3_c_float_literal(double v, char* buf, size_t capacity) {
    if (isnan(v)) return "NAN";
    if (isinf(v)) return signbit(v) ? "-INFINITY" : "INFINITY";
    snprintf(buf, capacity, "%.17g", v);
    return buf;
}

/* CP03: safe presolve for direct literal bounds on seek input variables only.
 * Does not infer constraints on derived variables, and does not certify
 * feasibility: the full prove conjunction is still evaluated on candidates.
 * Tightening all axes BEFORE coordinate search avoids an artificial barrier
 * when several independent coordinates must change simultaneously. */
static bool seek_direct_bounds(const N3Module* m, int node_idx, double* lo, double* hi) {
    const N3AstNode* node = &m->nodes[node_idx];
    *lo = node->lo;
    *hi = node->hi;
    if (node->kind != NODE_INPUT) return false;
    for (int i = 0; i < m->proof_count; ++i) {
        const N3Proof* pr = &m->proofs[i];
        if (pr->rhs_is_var || strcmp(pr->var, node->name) != 0) continue;
        if (strcmp(pr->op, ">=") == 0) *lo = fmax(*lo, pr->bound);
        else if (strcmp(pr->op, "<=") == 0) *hi = fmin(*hi, pr->bound);
    }
    return isfinite(*lo) && isfinite(*hi) && *lo <= *hi;
}

static bool emit_c11_app_stream(const N3Module* m, FILE* out, const char* mod_tag, bool library_only) {
    if (!out) return false;

    uint64_t mod_merkle = n3_merkle_fnv1a64(m->app_title, 14695981039346656037ULL);
    for (int i = 0; i < m->node_count; ++i) mod_merkle = n3_merkle_fnv1a64(m->nodes[i].name, mod_merkle);

    char safe_title[sizeof(m->app_title)];
    safe_copy(safe_title,sizeof(safe_title),m->app_title);
    /* Graph titles are data, never raw comment delimiters in generated C. */
    for(char* t=safe_title;*t;++t)if(*t=='*'||*t=='/'||*t=='\r'||*t=='\n')*t='_';
    fprintf(out, "/*\n * Auto-Generated by NOD3 v2.2 Ultimate Silicon C11 Transpiler\n"
                 " * Module: %s (%s) | Merkle: 0x%016llxULL\n */\n"
                 "#include <stdio.h>\n#include \"nod3_runtime.h\"\n#include \"nod3_live_studio.h\"\n\n",
            safe_title, mod_tag, (unsigned long long)mod_merkle);

    fprintf(out, "typedef struct {\n");
    for (int i = 0; i < m->node_count; ++i) {
        fprintf(out, "    double %s; /* [%.4g .. %.4g] %s */\n",
                m->nodes[i].name, m->nodes[i].iv.lo, m->nodes[i].iv.hi, m->nodes[i].unit);
    }
    fprintf(out, "} N3AppState;\n\n");

    fprintf(out, "static void nod3_eval_state(N3AppState* s, N3LiveStudioFrame* frame) {\n"
                 "    n3_frame_init(frame);\n");
    for (int i = 0; i < m->node_count; ++i) {
        const N3AstNode* nd = &m->nodes[i];
        if (nd->kind == NODE_INPUT) {
            fprintf(out, "    s->%s = n3_clamp(s->%s, %.17g, %.17g);\n"
                         "    n3_frame_record_node(frame, \"%s\", s->%s, n3_iv_make(%.17g, %.17g), 4U);\n",
                    nd->name, nd->name, nd->lo, nd->hi, nd->name, nd->name, nd->lo, nd->hi);
        } else {
            {
                Token toks[MAX_TOKENS], rpn[MAX_TOKENS];
                char c_expr[4096];
                int nt = tokenize_expr(nd->expr, toks, MAX_TOKENS);
                int nr = to_rpn(toks, nt, rpn);
                if (!rpn_to_c_expr(rpn, nr, m, c_expr, sizeof(c_expr))) {
                    fprintf(stderr, "[E_EMIT] C expression too large for node %s\n", nd->name);
                    return false;
                }
                fprintf(out, "    s->%s = %s;\n", nd->name, c_expr);
            }
            char lo_text[64], hi_text[64];
            const char* lo = n3_c_float_literal(nd->iv.lo, lo_text, sizeof(lo_text));
            const char* hi = n3_c_float_literal(nd->iv.hi, hi_text, sizeof(hi_text));
            fprintf(out, "    n3_frame_record_node(frame, \"%s\", s->%s, n3_iv_make(%s, %s), 12U);\n",
                    nd->name, nd->name, lo, hi);
        }
    }
    if (m->proof_count) {
        fprintf(out, "    frame->all_proofs_valid = ");
        for (int j = 0; j < m->proof_count; ++j) {
            const N3Proof* pr = &m->proofs[j];
            fprintf(out, "%s(s->%s %s ", j ? " && " : "", pr->var, pr->op);
            if (pr->rhs_is_var) fprintf(out, "s->%s)", pr->rhs_var);
            else fprintf(out, "%.17g)", pr->bound);
        }
        fprintf(out, ";\n");
    }
    fprintf(out, "}\n\n");
    if (m->has_seek) {
        /* Deterministic bounded coordinate sweep; returns a feasible sampled candidate.
         * This is deliberately NOT a global-optimality certificate. */
        fprintf(out,
            "static int nod3_seek_sampled(N3AppState* s, N3LiveStudioFrame* frame) {\n"
            "    N3AppState best = *s;\n"
            "    /* CP03: intersect direct literal proof bounds before scoring. */\n");
        bool direct_bounds_possible = true;
        for (int j = 0; j < m->seek_var_count; ++j) {
            int idx = find_node_idx(m, m->seek_vars[j]);
            double lo, hi;
            if (!seek_direct_bounds(m, idx, &lo, &hi)) {
                direct_bounds_possible = false;
                break;
            }
            fprintf(out, "    best.%s = fmin(%.17g, fmax(%.17g, best.%s));\n",
                    m->seek_vars[j], hi, lo, m->seek_vars[j]);
        }
        if (!direct_bounds_possible) {
            fprintf(out, "    nod3_eval_state(s, frame);\n    return 0; /* contradictory direct bounds */\n");
        } else {
            fprintf(out, "    nod3_eval_state(&best, frame);\n");
        }
        fprintf(out,
            "    int found = frame->all_proofs_valid && isfinite(best.%s);\n"
            "    double score = found ? best.%s : %sINFINITY;\n"
            "    for (int round = 0; round < 5; ++round) {\n"
            "      for (int coord = 0; coord < %d; ++coord) {\n"
            "        N3AppState best_local = best;\n"
            "        double score_local = score;\n"
            "        int found_local = found;\n"
            "        double global_lo = 0.0, global_hi = 0.0, center = 0.0;\n"
            "        switch (coord) {\n",
            m->seek_target, m->seek_target, m->seek_max ? "-" : "", m->seek_var_count);
        for (int j = 0; j < m->seek_var_count; ++j) {
            int idx = find_node_idx(m, m->seek_vars[j]);
            double lo, hi;
            if (!seek_direct_bounds(m, idx, &lo, &hi)) { lo = m->nodes[idx].lo; hi = m->nodes[idx].hi; }
            fprintf(out, "          case %d: global_lo = %.17g; global_hi = %.17g; center = best.%s; break;\n",
                    j, lo, hi, m->seek_vars[j]);
        }
        fprintf(out,
            "          default: break;\n"
            "        }\n"
            "        double low = global_lo, high = global_hi;\n"
            "        if (round > 0) {\n"
            "          double radius = global_hi - global_lo;\n"
            "          for (int r = 0; r < round; ++r) radius /= 100.0;\n"
            "          low = fmax(global_lo, center - radius);\n"
            "          high = fmin(global_hi, center + radius);\n"
            "        }\n"
            "        for (int step = 0; step <= 100; ++step) {\n"
            "          N3AppState trial = best;\n"
            "          double t = (double)step / 100.0;\n"
            "          double v = low + t * (high - low);\n"
            "          switch (coord) {\n");
        for (int j = 0; j < m->seek_var_count; ++j) {
            fprintf(out, "            case %d: trial.%s = v; break;\n", j, m->seek_vars[j]);
        }
        fprintf(out, "            default: break;\n"
                     "          }\n"
                     "          nod3_eval_state(&trial, frame);\n"
                     "          if (!frame->all_proofs_valid || !isfinite(trial.%s)) continue;\n"
                     "          if (!found_local || trial.%s %s score_local) {\n"
                     "            best_local = trial; score_local = trial.%s; found_local = 1;\n"
                     "          }\n"
                     "        }\n"
                     "        if (found_local) { best = best_local; score = score_local; found = 1; }\n"
                     "      }\n"
                     "    }\n"
                     "    if (found) *s = best;\n"
                     "    nod3_eval_state(s, frame);\n"
                     "    return found;\n"
                     "}\n\n",
                     m->seek_target, m->seek_target, m->seek_max ? ">" : "<", m->seek_target);
    }
    if (library_only) return true; /* Reuse EXACT native graph evaluator/seek semantics in General mode. */
    fprintf(out, "int main(void) {\n"
                 "    N3HeapV4Ring ring;\n    n3_ring_init(&ring);\n"
                 "    N3AppState* state = (N3AppState*)n3_ring_alloc_contiguous(&ring, sizeof(N3AppState));\n"
                 "    N3AdjointTape64* tape64 = (N3AdjointTape64*)n3_ring_alloc_contiguous(&ring, sizeof(N3AdjointTape64));\n"
                 "    if (!state || !tape64) return 1;\n"
                 "    n3_tape64_init(tape64);\n");
    for (int i = 0; i < m->node_count; ++i) {
        if (m->nodes[i].kind == NODE_INPUT) fprintf(out, "    state->%s = %.17g;\n", m->nodes[i].name, m->nodes[i].init_val);
    }
    if (m->has_seek) {
        fprintf(out, "    N3LiveStudioFrame search_frame;\n"
                     "    int search_found = nod3_seek_sampled(state, &search_frame);\n"
                     "    printf(\"[NOD3 SEEK sampled] %s=%%.17g | status=%%s (candidate, not proven optimum)\\n\", state->%s, search_found ? \"FEASIBLE\" : \"NO_FEASIBLE_CANDIDATE\");\n",
                     m->seek_target, m->seek_target);
    }
    fprintf(out, "    N3Dual4 simd_probe = n3_dual4_mul(n3_dual4_make(1.0, 1.0, 0.0, 0.0), n3_dual4_make(1.0, 0.0, 1.0, 0.0));\n"
                 "    N3LiveStudioFrame running, staged;\n    n3_frame_init(&running);\n"
                 "    nod3_eval_state(state, &staged);\n"
                 "    bool committed = n3_live_hotswap_commit(&running, &staged) && (simd_probe.v[0] > 0.0);\n"
                 "    printf(\"[NOD3 v2.2 C11] %-18s | Merkle: 0x%016llx | Nodes: %d | CostEstimate: %%u units | Proof: %%s\\n\",\n"
                 "           running.total_wcet_cycles, committed ? \"CURRENT_OK_NOT_UNIVERSAL\" : \"E_PROOF_VIOLATED\");\n"
                 "    return committed ? 0 : 1;\n}\n",
            mod_tag, (unsigned long long)mod_merkle, m->node_count);
    return true;
}

static bool emit_c11_app(const N3Module* m, const char* c_path, const char* mod_tag) {
    FILE* out = fopen(c_path, "w");
    if (!out) return false;
    bool ok = emit_c11_app_stream(m,out,mod_tag,false);
    if (fclose(out)!=0) ok=false;
    if (!ok) remove(c_path);
    return ok;
}

/* --- WebGPU WGSL Compute Shader Emitter (@compute @workgroup_size(64)) --- */
static bool rpn_to_wgsl_expr(const Token* rpn, int n_rpn, const N3Module* m, char* out_buf, size_t out_sz) {
    char stack[MAX_TOKENS][4096];
    int sp = 0;
    for (int i = 0; i < n_rpn; ++i) {
        if (rpn[i].type == TOK_NUM) snprintf(stack[sp++], 4096, "%.17g", rpn[i].num);
        else if (rpn[i].type == TOK_IDENT) {
            if (find_node_idx(m, rpn[i].text) >= 0) snprintf(stack[sp++], 4096, "s.%.60s", rpn[i].text);
            else safe_copy(stack[sp++], 4096, "0.0");
        } else if (rpn[i].type == TOK_OP && sp >= 2) {
            char b[4096], a[4096], comb[4096];
            safe_copy(b, sizeof(b), stack[--sp]);
            safe_copy(a, sizeof(a), stack[--sp]);
            if (strcmp(rpn[i].text, "/?") == 0) {
                if (!n3_compose_expr(comb, sizeof(comb), "n3_try_div(%s, %s)", a, b)) return false;
            } else if (strcmp(rpn[i].text, "?:") == 0) {
                if (!n3_compose_expr(comb, sizeof(comb), "n3_fallback(%s, %s)", a, b)) return false;
            } else {
                if (!n3_compose_binary(comb, sizeof(comb), a, rpn[i].text, b)) return false;
            }
            safe_copy(stack[sp++], 4096, comb);
        }
    }
    if (sp <= 0 || strlen(stack[sp - 1]) >= out_sz) return false;
    safe_copy(out_buf, out_sz, stack[sp - 1]);
    return true;
}

typedef enum { N3_WGSL_ERROR = 0, N3_WGSL_OK = 1, N3_WGSL_UNSUPPORTED_F32 = 2 } N3WGSLStatus;

static N3WGSLStatus emit_wgsl_shader(const N3Module* m, const char* wgsl_path, const char* mod_tag) {
    for (int i = 0; i < m->node_count; ++i) {
        const N3AstNode* nd = &m->nodes[i];
        if (nd->kind == NODE_INPUT &&
            (!isfinite(nd->lo) || !isfinite(nd->hi) ||
             fabs(nd->lo) > FLT_MAX || fabs(nd->hi) > FLT_MAX)) {
            remove(wgsl_path); /* never keep a stale shader from a prior build */
            return N3_WGSL_UNSUPPORTED_F32;
        }
        if (nd->kind == NODE_DERIVED) {
            Token toks[MAX_TOKENS];
            int nt = tokenize_expr(nd->expr, toks, MAX_TOKENS);
            if (nt < 0) return N3_WGSL_ERROR;
            for (int k = 0; k < nt; ++k) {
                if (toks[k].type == TOK_NUM &&
                    (!isfinite(toks[k].num) || fabs(toks[k].num) > FLT_MAX)) {
                    remove(wgsl_path);
                    return N3_WGSL_UNSUPPORTED_F32;
                }
            }
        }
    }
    FILE* out = fopen(wgsl_path, "w");
    if (!out) return N3_WGSL_ERROR;
    fprintf(out, "// Auto-Generated WebGPU Compute Shader (WGSL) — Module: %s (%s)\n", m->app_title, mod_tag);
    fprintf(out, "struct N3State {\n");
    for (int i = 0; i < m->node_count; ++i) {
        fprintf(out, "    %s : f32,\n", m->nodes[i].name);
    }
    fprintf(out, "};\n\n"
        "// Bit-based classification: isFinite/isNan are NOT supported WGSL builtins.\n"
        "fn n3_nonfinite_bits(v: f32) -> bool { return (bitcast<u32>(v) & 0x7f800000u) == 0x7f800000u; }\n"
        "fn n3_nan_bits(v: f32) -> bool { return (bitcast<u32>(v) & 0x7fffffffu) > 0x7f800000u; }\n"
        "fn n3_nan_word() -> u32 { return 0x7fc00000u; }\n"
        "fn n3_qnan() -> f32 { return bitcast<f32>(n3_nan_word()); }\n"
        "fn n3_try_div(a: f32, b: f32) -> f32 {\n"
        "  if (n3_nonfinite_bits(a) || n3_nonfinite_bits(b) || abs(b) < 1e-12) { return n3_qnan(); }\n"
        "  let q = a / b;\n"
        "  if (n3_nonfinite_bits(q)) { return n3_qnan(); }\n"
        "  return q;\n}\n"
        "fn n3_fallback(a: f32, b: f32) -> f32 { return select(a, b, n3_nan_bits(a)); }\n\n"
        "@group(0) @binding(0) var<storage, read_write> states : array<N3State>;\n\n");
    fprintf(out, "@compute @workgroup_size(64)\nfn nod3_main(@builtin(global_invocation_id) gid : vec3<u32>) {\n");
    fprintf(out, "    let idx = gid.x;\n    if (idx >= arrayLength(&states)) { return; }\n    var s = states[idx];\n");
    for (int i = 0; i < m->node_count; ++i) {
        const N3AstNode* nd = &m->nodes[i];
        if (nd->kind == NODE_INPUT) {
            fprintf(out, "    s.%s = clamp(s.%s, %.9g, %.9g);\n", nd->name, nd->name, nd->lo, nd->hi);
        } else {
            Token toks[MAX_TOKENS], rpn[MAX_TOKENS];
            char wgsl_expr[4096];
            int nt = tokenize_expr(nd->expr, toks, MAX_TOKENS);
            int nr = to_rpn(toks, nt, rpn);
            if (!rpn_to_wgsl_expr(rpn, nr, m, wgsl_expr, sizeof(wgsl_expr))) {
                fprintf(stderr, "[E_EMIT] WGSL expression too large for %s\n", nd->name);
                fclose(out); remove(wgsl_path); return N3_WGSL_ERROR;
            }
            fprintf(out, "    s.%s = %s;\n", nd->name, wgsl_expr);
        }
    }
    fprintf(out, "    states[idx] = s;\n}\n");
    fclose(out);
    return N3_WGSL_OK;
}

/* --- Parametric WebAssembly (WASM32 MVP) Emitter using local.get (0x20) & call (0x10) --- */
typedef struct { uint8_t data[65536]; size_t len; bool overflow; } WasmBuf;
static void wb_put(WasmBuf* b, uint8_t v) {
    if (b->len < sizeof(b->data)) b->data[b->len++] = v;
    else b->overflow = true;
}
static void wb_bytes(WasmBuf* b, const void* src, size_t n) {
    if (n <= sizeof(b->data) - b->len) { memcpy(b->data + b->len, src, n); b->len += n; }
    else b->overflow = true;
}
static void wb_uleb(WasmBuf* b, uint32_t v) {
    do { uint8_t byte = (uint8_t)(v & 0x7FU); v >>= 7U; if (v) byte |= 0x80U; wb_put(b, byte); } while (v);
}
static void wb_str(WasmBuf* b, const char* s) { uint32_t l = (uint32_t)strlen(s); wb_uleb(b, l); wb_bytes(b, s, l); }
static void wb_f64(WasmBuf* b, double d) { uint8_t r[8]; memcpy(r, &d, 8); wb_bytes(b, r, 8); }
static void wb_section(WasmBuf* main_b, uint8_t id, const WasmBuf* sec) {
    wb_put(main_b, id); wb_uleb(main_b, (uint32_t)sec->len); wb_bytes(main_b, sec->data, sec->len);
}

/* Shared by the standard f64-node exports and the WASM search engine.
 * The WASM search reuses the same five 101-point coordinate sweeps and
 * constrained score as the generated native C, with deterministic tie rules.
 * It is a sampled candidate search, NOT a proof of global optimality. */
static void wb_sleb(WasmBuf* b, int32_t value) {
    bool more = true;
    while (more) {
        uint8_t byte = (uint8_t)(value & 0x7f);
        value >>= 7;
        more = !((value == 0 && !(byte & 0x40)) ||
                 (value == -1 && (byte & 0x40)));
        wb_put(b, (uint8_t)(byte | (more ? 0x80 : 0)));
    }
}
static void wb_get(WasmBuf* b, uint32_t i) { wb_put(b, 0x20); wb_uleb(b, i); }
static void wb_set(WasmBuf* b, uint32_t i) { wb_put(b, 0x21); wb_uleb(b, i); }
static void wb_constant(WasmBuf* b, double value) { wb_put(b, 0x44); wb_f64(b, value); }
static void wb_call_node(WasmBuf* b, uint32_t n_params, uint32_t local_offset,
                         uint32_t node_index) {
    for (uint32_t k = 0; k < n_params; ++k) wb_get(b, local_offset + k);
    wb_put(b, 0x10); wb_uleb(b, node_index + 1U);
}
static void wb_proof_bool(WasmBuf* b, const N3Module* m, uint32_t n_params,
                          uint32_t local_offset) {
    for (int i = 0; i < m->proof_count; ++i) {
        const N3Proof* pr = &m->proofs[i];
        wb_call_node(b, n_params, local_offset, (uint32_t)find_node_idx(m, pr->var));
        if (pr->rhs_is_var)
            wb_call_node(b, n_params, local_offset, (uint32_t)find_node_idx(m, pr->rhs_var));
        else wb_constant(b, pr->bound);
        wb_put(b, strcmp(pr->op, ">=") == 0 ? 0x66 : 0x65); /* f64.ge / f64.le */
        if (i) wb_put(b, 0x71); /* i32.and */
    }
    if (!m->proof_count) { wb_put(b, 0x41); wb_uleb(b, 1U); }
}
static bool wb_finish_body(WasmBuf* code_section, WasmBuf* body) {
    wb_put(body, 0x0B);
    if (body->overflow) return false;
    wb_uleb(code_section, (uint32_t)body->len);
    wb_bytes(code_section, body->data, body->len);
    return !code_section->overflow;
}
static bool wb_emit_proof_body(WasmBuf* code_section, const N3Module* m, uint32_t n_params) {
    WasmBuf body = {0};
    wb_uleb(&body, 0U); /* no additional locals */
    wb_proof_bool(&body, m, n_params, 0U);
    wb_put(&body, 0xB7); /* f64.convert_i32_s, numeric 0/1 result */
    return wb_finish_body(code_section, &body);
}
static bool wb_emit_candidate_body(WasmBuf* code_section, const N3Module* m,
                                   uint32_t n_params) {
    WasmBuf body = {0};
    uint32_t target = (uint32_t)find_node_idx(m, m->seek_target);
    wb_uleb(&body, 0U);
    wb_proof_bool(&body, m, n_params, 0U);
    wb_call_node(&body, n_params, 0U, target);
    wb_put(&body, 0x99); /* f64.abs */
    wb_constant(&body, INFINITY);
    wb_put(&body, 0x63); /* f64.lt => finite and non-NaN */
    wb_put(&body, 0x71); /* i32.and */
    wb_put(&body, 0x04); wb_put(&body, 0x7C); /* if (result f64) */
    wb_call_node(&body, n_params, 0U, target);
    if (m->seek_max) wb_put(&body, 0x9A); /* normalize max -> min */
    wb_put(&body, 0x05); /* else */
    wb_constant(&body, INFINITY);
    wb_put(&body, 0x0B);
    return wb_finish_body(code_section, &body);
}
static bool wb_emit_seek_body(WasmBuf* code_section, const N3Module* m,
                              const int* param_map, uint32_t n_params,
                              uint32_t candidate_func_index) {
    WasmBuf body = {0};
    const uint32_t best = n_params, trial = n_params * 2U;
    const uint32_t score = n_params * 3U, lo = score + 1U, hi = score + 2U;
    const uint32_t center = score + 3U, candidate = score + 4U;
    const uint32_t step = score + 5U, found = score + 6U;
    /* best[n], trial[n], score/lo/hi/center/candidate: f64; step/found: i32 */
    wb_uleb(&body, 2U);
    wb_uleb(&body, n_params * 2U + 5U); wb_put(&body, 0x7C);
    wb_uleb(&body, 2U); wb_put(&body, 0x7F);
    /* Contradictory direct bounds: preserve explicit no-candidate sentinel. */
    for (int coord = 0; coord < m->seek_var_count; ++coord) {
        double lo, hi;
        int idx = find_node_idx(m, m->seek_vars[coord]);
        if (!seek_direct_bounds(m, idx, &lo, &hi)) {
            wb_constant(&body, NAN);
            return wb_finish_body(code_section, &body);
        }
    }
    for (int i = 0; i < m->node_count; ++i) {
        if (param_map[i] < 0) continue;
        wb_call_node(&body, n_params, 0U, (uint32_t)i); /* clamp initial inputs */
        wb_set(&body, best + (uint32_t)param_map[i]);
    }
    /* Tighten every seek axis *together*, before evaluating the candidate. */
    for (int coord = 0; coord < m->seek_var_count; ++coord) {
        int idx = find_node_idx(m, m->seek_vars[coord]);
        uint32_t p = (uint32_t)param_map[idx];
        double lo, hi;
        (void)seek_direct_bounds(m, idx, &lo, &hi);
        wb_get(&body, best + p);
        wb_constant(&body, lo); wb_put(&body, 0xA5); /* f64.max */
        wb_constant(&body, hi); wb_put(&body, 0xA4); /* f64.min */
        wb_set(&body, best + p);
    }
    for (uint32_t i = 0; i < n_params; ++i) wb_get(&body, best+i);
    wb_put(&body, 0x10); wb_uleb(&body, candidate_func_index); wb_set(&body, score);
    wb_get(&body, score); wb_constant(&body, INFINITY); wb_put(&body, 0x63);
    wb_set(&body, found);

    for (int round = 0; round < 5; ++round) {
        for (int coord = 0; coord < m->seek_var_count; ++coord) {
            int node_idx = find_node_idx(m, m->seek_vars[coord]);
            uint32_t p = (uint32_t)param_map[node_idx];
            double bound_lo, bound_hi;
            (void)seek_direct_bounds(m, node_idx, &bound_lo, &bound_hi);
            wb_get(&body, best+p); wb_set(&body, center);
            if (round == 0) {
                wb_constant(&body, bound_lo); wb_set(&body, lo);
                wb_constant(&body, bound_hi); wb_set(&body, hi);
            } else {
                double radius = bound_hi - bound_lo;
                for (int r = 0; r < round; ++r) radius /= 100.0;
                wb_get(&body, center); wb_constant(&body, radius); wb_put(&body, 0xA1);
                wb_constant(&body, bound_lo); wb_put(&body, 0xA5); wb_set(&body, lo); /* max */
                wb_get(&body, center); wb_constant(&body, radius); wb_put(&body, 0xA0);
                wb_constant(&body, bound_hi); wb_put(&body, 0xA4); wb_set(&body, hi); /* min */
            }
            wb_put(&body, 0x41); wb_uleb(&body, 0U); wb_set(&body, step);
            wb_put(&body, 0x02); wb_put(&body, 0x40); /* block */
            wb_put(&body, 0x03); wb_put(&body, 0x40); /* loop */
            for (uint32_t k = 0; k < n_params; ++k) { wb_get(&body, best+k); wb_set(&body, trial+k); }
            wb_get(&body, lo);
            wb_get(&body, step); wb_put(&body, 0xB7); /* i32 -> f64 */
            wb_constant(&body, 100.0); wb_put(&body, 0xA3); /* t = step / 100 */
            wb_get(&body, hi); wb_get(&body, lo); wb_put(&body, 0xA1); /* hi - lo */
            wb_put(&body, 0xA2); wb_put(&body, 0xA0); /* low + t * (high-low) */
            wb_set(&body, trial+p);
            for (uint32_t k = 0; k < n_params; ++k) wb_get(&body, trial+k);
            wb_put(&body, 0x10); wb_uleb(&body, candidate_func_index);
            wb_set(&body, candidate);
            wb_get(&body, candidate); wb_get(&body, score);
            wb_put(&body, 0x63); /* candidate < best score */
            wb_put(&body, 0x04); wb_put(&body, 0x40); /* if */
            for (uint32_t k = 0; k < n_params; ++k) { wb_get(&body, trial+k); wb_set(&body, best+k); }
            wb_get(&body, candidate); wb_set(&body, score);
            wb_put(&body, 0x41); wb_uleb(&body, 1U); wb_set(&body, found);
            wb_put(&body, 0x0B); /* end if */
            wb_get(&body, step); wb_put(&body, 0x41); wb_uleb(&body, 1U);
            wb_put(&body, 0x6A); wb_set(&body, step); /* step++ */
            wb_get(&body, step); wb_put(&body, 0x41); wb_sleb(&body, 101);
            wb_put(&body, 0x48); /* step < 101 */
            wb_put(&body, 0x0D); wb_uleb(&body, 0U); /* br_if loop */
            wb_put(&body, 0x0B); wb_put(&body, 0x0B); /* end loop, block */
        }
    }
    /* Write a deterministic result vector of *all* inputs at memory byte offset 0.
     * Consumer must use the returned finite objective as validity flag. */
    wb_get(&body, found);
    wb_put(&body, 0x04); wb_put(&body, 0x7C); /* if (result f64) */
    for (uint32_t k = 0; k < n_params; ++k) {
        wb_put(&body, 0x41); wb_sleb(&body, (int32_t)(8U*k)); /* i32.const address */
        wb_get(&body, best+k);
        wb_put(&body, 0x39); wb_uleb(&body, 3U); wb_uleb(&body, 0U); /* f64.store */
    }
    wb_call_node(&body, n_params, best, (uint32_t)find_node_idx(m, m->seek_target));
    wb_put(&body, 0x05); /* else */
    wb_constant(&body, NAN);
    wb_put(&body, 0x0B);
    return wb_finish_body(code_section, &body);
}

static bool emit_wasm_binary(const N3Module* m, const char* wasm_path) {
    WasmBuf wasm = {0};
    const uint8_t hdr[8] = { 0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00 };
    wb_bytes(&wasm, hdr, 8);

    int param_map[MAX_NODES];
    uint32_t n_params = 0;
    for (int i = 0; i < m->node_count; ++i) {
        param_map[i] = (m->nodes[i].kind == NODE_INPUT) ? (int)(n_params++) : -1;
    }

    uint32_t num_funcs = (uint32_t)m->node_count + 2U + (m->has_seek ? 2U : 0U);
    uint32_t proof_func_index = (uint32_t)m->node_count + 1U;
    uint32_t candidate_func_index = proof_func_index + 1U;
    uint32_t seek_func_index = candidate_func_index + 1U;

    WasmBuf sec_type = {0};
    wb_uleb(&sec_type, 1U);
    wb_put(&sec_type, 0x60);
    wb_uleb(&sec_type, n_params);
    for (uint32_t p = 0; p < n_params; ++p) wb_put(&sec_type, 0x7C);
    wb_put(&sec_type, 0x01);
    wb_put(&sec_type, 0x7C);
    wb_section(&wasm, 1U, &sec_type);

    WasmBuf sec_func = {0};
    wb_uleb(&sec_func, num_funcs);
    for (uint32_t i = 0; i < num_funcs; ++i) wb_uleb(&sec_func, 0U);
    wb_section(&wasm, 3U, &sec_func);

    if (m->has_seek) {
        WasmBuf sec_mem = {0};
        wb_uleb(&sec_mem, 1U); /* one memory */
        wb_uleb(&sec_mem, 0U); /* minimum only */
        wb_uleb(&sec_mem, 1U); /* one 64 KiB page */
        wb_section(&wasm, 5U, &sec_mem);
        if (sec_mem.overflow) return false;
    }

    WasmBuf sec_exp = {0};
    wb_uleb(&sec_exp, (uint32_t)m->node_count + 2U + (m->has_seek ? 2U : 0U));
    wb_str(&sec_exp, "nod3_eval"); wb_put(&sec_exp, 0x00); wb_uleb(&sec_exp, 0U);
    for (int i = 0; i < m->node_count; ++i) {
        wb_str(&sec_exp, m->nodes[i].name); wb_put(&sec_exp, 0x00); wb_uleb(&sec_exp, (uint32_t)(i + 1));
    }
    wb_str(&sec_exp, "nod3_proofs"); wb_put(&sec_exp, 0x00); wb_uleb(&sec_exp, proof_func_index);
    if (m->has_seek) {
        wb_str(&sec_exp, "nod3_seek"); wb_put(&sec_exp, 0x00); wb_uleb(&sec_exp, seek_func_index);
        wb_str(&sec_exp, "memory"); wb_put(&sec_exp, 0x02); wb_uleb(&sec_exp, 0U);
    }
    wb_section(&wasm, 7U, &sec_exp);

    WasmBuf sec_code = {0};
    wb_uleb(&sec_code, num_funcs);

    {
        WasmBuf body = {0};
        wb_uleb(&body, 0U);
        int last_drv = m->node_count - 1;
        if (last_drv >= 0) {
            for (uint32_t p = 0; p < n_params; ++p) { wb_put(&body, 0x20); wb_uleb(&body, p); }
            wb_put(&body, 0x10); wb_uleb(&body, (uint32_t)(last_drv + 1));
        } else {
            wb_put(&body, 0x44); wb_f64(&body, 0.0);
        }
        wb_put(&body, 0x0B);
        if (body.overflow) { fprintf(stderr, "[E_WASM] function body overflow\n"); return false; }
        wb_uleb(&sec_code, (uint32_t)body.len);
        wb_bytes(&sec_code, body.data, body.len);
    }

    for (int i = 0; i < m->node_count; ++i) {
        WasmBuf body = {0};
        if (m->nodes[i].kind == NODE_INPUT) wb_uleb(&body, 0U);
        else { /* local declaration: two f64 scratch locals */
            wb_uleb(&body, 1U); wb_uleb(&body, 2U); wb_put(&body, 0x7C);
        }
        if (m->nodes[i].kind == NODE_INPUT) {
            /* Input-domain semantics must match generated C, including exports. */
            wb_put(&body, 0x20); wb_uleb(&body, (uint32_t)param_map[i]);
            wb_put(&body, 0x44); wb_f64(&body, m->nodes[i].lo);
            wb_put(&body, 0xA5); /* f64.max(input, lo) */
            wb_put(&body, 0x44); wb_f64(&body, m->nodes[i].hi);
            wb_put(&body, 0xA4); /* f64.min(above_lo, hi) */
        } else {
            Token toks[MAX_TOKENS], rpn[MAX_TOKENS];
            int nt = tokenize_expr(m->nodes[i].expr, toks, MAX_TOKENS);
            int nr = to_rpn(toks, nt, rpn);
            int stack_depth = 0;
            for (int k = 0; k < nr; ++k) {
                if (rpn[k].type == TOK_NUM) {
                    wb_put(&body, 0x44); wb_f64(&body, rpn[k].num); stack_depth++;
                } else if (rpn[k].type == TOK_IDENT) {
                    int idx = find_node_idx(m, rpn[k].text);
                    if (idx >= 0 && param_map[idx] >= 0) {
                        /* All references to inputs go through their clamped node export. */
                        for (uint32_t p = 0; p < n_params; ++p) { wb_put(&body, 0x20); wb_uleb(&body, p); }
                        wb_put(&body, 0x10); wb_uleb(&body, (uint32_t)(idx + 1));
                    } else if (idx >= 0) {
                        for (uint32_t p = 0; p < n_params; ++p) { wb_put(&body, 0x20); wb_uleb(&body, p); }
                        wb_put(&body, 0x10); wb_uleb(&body, (uint32_t)(idx + 1));
                    } else {
                        wb_put(&body, 0x44); wb_f64(&body, 0.0);
                    }
                    stack_depth++;
                } else if (rpn[k].type == TOK_OP && stack_depth >= 2) {
                    if (strcmp(rpn[k].text, "+") == 0) wb_put(&body, 0xA0);
                    else if (strcmp(rpn[k].text, "-") == 0) wb_put(&body, 0xA1);
                    else if (strcmp(rpn[k].text, "*") == 0) wb_put(&body, 0xA2);
                    else if (strcmp(rpn[k].text, "/") == 0) wb_put(&body, 0xA3);
                    else if (strcmp(rpn[k].text, "/?") == 0 || strcmp(rpn[k].text, "?:") == 0) {
                        /* Stack originally [a,b]. Save in locals at indices n_params,n_params+1. */
                        wb_put(&body, 0x21); wb_uleb(&body, n_params+1U); /* local.set b */
                        wb_put(&body, 0x21); wb_uleb(&body, n_params);    /* local.set a */
                        if (strcmp(rpn[k].text, "/?") == 0) {
                            /* bool: |b| < 1e-12 OR !finite(a) OR !finite(b) */
                            wb_put(&body, 0x20); wb_uleb(&body, n_params+1U); wb_put(&body, 0x99);
                            wb_put(&body, 0x44); wb_f64(&body, 1e-12); wb_put(&body, 0x63); /* lt */
                            wb_put(&body, 0x20); wb_uleb(&body, n_params); wb_put(&body, 0x99);
                            wb_put(&body, 0x44); wb_f64(&body, INFINITY); wb_put(&body, 0x61); /* eq */
                            wb_put(&body, 0x72); /* i32.or */
                            wb_put(&body, 0x20); wb_uleb(&body, n_params+1U); wb_put(&body, 0x99);
                            wb_put(&body, 0x44); wb_f64(&body, INFINITY); wb_put(&body, 0x61);
                            wb_put(&body, 0x72);
                            wb_put(&body, 0x20); wb_uleb(&body, n_params);
                            wb_put(&body, 0x20); wb_uleb(&body, n_params); wb_put(&body, 0x62); /* a != a (NaN) */
                            wb_put(&body, 0x72);
                            wb_put(&body, 0x20); wb_uleb(&body, n_params+1U);
                            wb_put(&body, 0x20); wb_uleb(&body, n_params+1U); wb_put(&body, 0x62);
                            wb_put(&body, 0x72);
                            wb_put(&body, 0x04); wb_put(&body, 0x7C); /* if result f64 */
                            wb_put(&body, 0x44); wb_f64(&body, NAN);
                            wb_put(&body, 0x05); /* else */
                            wb_put(&body, 0x20); wb_uleb(&body, n_params);
                            wb_put(&body, 0x20); wb_uleb(&body, n_params+1U);
                            wb_put(&body, 0xA3); /* f64.div may overflow despite valid operands */
                            wb_put(&body, 0x22); wb_uleb(&body, n_params); /* local.tee quotient */
                            wb_put(&body, 0x99); /* f64.abs */
                            wb_put(&body, 0x44); wb_f64(&body, INFINITY);
                            wb_put(&body, 0x63); /* f64.lt: false for Inf and NaN */
                            wb_put(&body, 0x04); wb_put(&body, 0x7C); /* if result f64 */
                            wb_put(&body, 0x20); wb_uleb(&body, n_params);
                            wb_put(&body, 0x05); /* else */
                            wb_put(&body, 0x44); wb_f64(&body, NAN);
                            wb_put(&body, 0x0B);
                            wb_put(&body, 0x0B); /* end divide guard */
                        } else {
                            wb_put(&body, 0x20); wb_uleb(&body, n_params);
                            wb_put(&body, 0x20); wb_uleb(&body, n_params);
                            wb_put(&body, 0x62); /* f64.ne; NaN differs from itself */
                            wb_put(&body, 0x04); wb_put(&body, 0x7C);
                            wb_put(&body, 0x20); wb_uleb(&body, n_params+1U);
                            wb_put(&body, 0x05);
                            wb_put(&body, 0x20); wb_uleb(&body, n_params);
                            wb_put(&body, 0x0B);
                        }
                    } else return false;
                    stack_depth--;
                }
            }
            if (stack_depth != 1) {
                body.len = 0; wb_uleb(&body, 0U); wb_put(&body, 0x44); wb_f64(&body, m->nodes[i].val);
            }
        }
        wb_put(&body, 0x0B);
        if (body.overflow) { fprintf(stderr, "[E_WASM] function body overflow\n"); return false; }
        wb_uleb(&sec_code, (uint32_t)body.len);
        wb_bytes(&sec_code, body.data, body.len);
    }

    if (!wb_emit_proof_body(&sec_code, m, n_params)) return false;
    if (m->has_seek) {
        if (!wb_emit_candidate_body(&sec_code, m, n_params) ||
            !wb_emit_seek_body(&sec_code, m, param_map, n_params, candidate_func_index)) {
            fprintf(stderr, "[E_WASM] seek/proof function body overflow\n");
            return false;
        }
    }

    wb_section(&wasm, 10U, &sec_code);
    if (wasm.overflow || sec_type.overflow || sec_func.overflow || sec_exp.overflow || sec_code.overflow) {
        fprintf(stderr, "[E_WASM] binary exceeds the bounded WASM builder capacity\n");
        return false;
    }
    FILE* f = fopen(wasm_path, "wb");
    if (!f) return false;
    fwrite(wasm.data, 1, wasm.len, f);
    fclose(f);
    return true;
}

typedef struct { const char* n3_path; const char* c_path; const char* wasm_path; const char* wgsl_path; const char* tag; } BuildTarget;

static const BuildTarget DEFAULT_TARGETS[] = {
    { "std/core_math.n3",                  "generated/core_math_app.c",          "wasm/core_math.wasm",          "wasm/core_math.wgsl",          "core_math" },
    { "std/physics_kinematics.n3",         "generated/physics_app.c",            "wasm/physics.wasm",            "wasm/physics.wgsl",            "physics" },
    { "selfhost/compiler_cost_model.n3",   "generated/cost_model_app.c",         "wasm/cost_model.wasm",         "wasm/cost_model.wgsl",         "cost_model" },
    { "examples/enterprise_fullstack.n3",  "generated/enterprise_app.c",         "wasm/enterprise.wasm",         "wasm/enterprise.wgsl",         "enterprise" },
    { "examples/budget_risparmio_pro.n3",  "generated/budget_risparmio_app.c",   "wasm/budget_risparmio.wasm",   "wasm/budget_risparmio.wgsl",   "budget_risparmio" },
    { "examples/rpg_boss_balancer.n3",     "generated/rpg_boss_balancer_app.c",  "wasm/rpg_boss_balancer.wasm",  "wasm/rpg_boss_balancer.wgsl",  "rpg_boss_balancer" },
    { "examples/streamer_audio_console.n3","generated/streamer_audio_app.c",     "wasm/streamer_audio.wasm",     "wasm/streamer_audio.wgsl",     "streamer_audio" }
};

/* Exact-on-integers quadratic recognizer for real-number proof diagnostics.
 * It intentionally accepts only polynomials in one varying input, with integer
 * coefficients <= 1e6. All intermediate coefficient arithmetic is exact in
 * binary64 (sum/product magnitudes remain < 2^53); unsupported expressions
 * conservatively fall back to the interval status. This certifies the REAL
 * polynomial, not IEEE-754 roundoff of generated machine instructions. */
typedef struct { double c[3]; bool valid; } N3SmallPoly;
static bool n3_poly_int(double x) {
    return isfinite(x) && fabs(x) <= 1000000.0 && trunc(x) == x;
}
static N3SmallPoly n3_poly_const(double v) {
    N3SmallPoly p = {{0,0,0}, false};
    if (n3_poly_int(v)) { p.c[0] = v; p.valid = true; }
    return p;
}
static N3SmallPoly n3_poly_expr(const N3Module* m, const char* expr, const N3SmallPoly* env) {
    Token tok[MAX_TOKENS], rpn[MAX_TOKENS];
    int nt = tokenize_expr(expr, tok, MAX_TOKENS);
    int nr = nt < 0 ? -1 : to_rpn(tok, nt, rpn);
    N3SmallPoly invalid = {{0,0,0}, false};
    if (nr < 0) return invalid;
    N3SmallPoly stack[MAX_TOKENS]; int sp = 0;
    for (int i = 0; i < nr; ++i) {
        if (rpn[i].type == TOK_NUM) stack[sp++] = n3_poly_const(rpn[i].num);
        else if (rpn[i].type == TOK_IDENT) {
            int idx = find_node_idx(m, rpn[i].text);
            if (idx < 0) return invalid;
            stack[sp++] = env[idx];
        } else if (rpn[i].type == TOK_OP) {
            if (sp < 2) return invalid;
            N3SmallPoly b = stack[--sp], a = stack[--sp], c = invalid;
            if (!a.valid || !b.valid) return invalid;
            c.valid = true;
            if (!strcmp(rpn[i].text, "+") || !strcmp(rpn[i].text, "-")) {
                double sign = !strcmp(rpn[i].text, "+") ? 1.0 : -1.0;
                for (int j = 0; j < 3; ++j) c.c[j] = a.c[j] + sign*b.c[j];
            } else if (!strcmp(rpn[i].text, "*")) {
                for (int j = 0; j < 3; ++j) for (int k = 0; k < 3; ++k) {
                    double part = a.c[j]*b.c[k];
                    if (j+k >= 3) { if (part != 0.0) return invalid; }
                    else c.c[j+k] += part;
                }
            } else return invalid; /* division/fallback are outside the exact subset */
            for (int j = 0; j < 3; ++j) if (!n3_poly_int(c.c[j])) return invalid;
            stack[sp++] = c;
        }
    }
    return sp == 1 ? stack[0] : invalid;
}
static bool n3_real_poly_nonnegative(N3SmallPoly p) {
    if (!p.valid) return false;
    double a=p.c[2], b=p.c[1], c=p.c[0];
    if (a == 0.0) return b == 0.0 && c >= 0.0;
    /* Discriminant arithmetic is exact for the bounded integer coefficients. */
    return a > 0.0 && b*b <= 4.0*a*c;
}
static bool n3_prove_real_integer_poly(const N3Module* m, const N3Proof* pr) {
    int varying = -1;
    for (int i = 0; i < m->node_count; ++i) if (m->nodes[i].kind == NODE_INPUT) {
        if (!n3_poly_int(m->nodes[i].lo) || !n3_poly_int(m->nodes[i].hi)) return false;
        if (m->nodes[i].lo != m->nodes[i].hi) {
            if (varying != -1) return false;
            varying = i;
        }
    }
    if (varying == -1) return false;
    N3SmallPoly env[MAX_NODES];
    for (int i = 0; i < m->node_count; ++i) {
        if (m->nodes[i].kind == NODE_INPUT) {
            env[i] = i == varying ? n3_poly_const(0.0) : n3_poly_const(m->nodes[i].lo);
            if (i == varying) env[i].c[1] = 1.0;
        } else env[i] = n3_poly_expr(m, m->nodes[i].expr, env);
    }
    int lhs = find_node_idx(m, pr->var);
    if (lhs < 0 || !env[lhs].valid) return false;
    N3SmallPoly rhs = pr->rhs_is_var
        ? env[find_node_idx(m, pr->rhs_var)] : n3_poly_const(pr->bound);
    if (!rhs.valid) return false;
    N3SmallPoly delta = {{0,0,0}, true};
    bool ge = !strcmp(pr->op, ">=");
    for (int j = 0; j < 3; ++j) {
        delta.c[j] = ge ? env[lhs].c[j] - rhs.c[j] : rhs.c[j] - env[lhs].c[j];
        if (!n3_poly_int(delta.c[j])) return false;
    }
    return n3_real_poly_nonnegative(delta);
}

/* Domain proof: certified only when a conservative enclosure entails the claim.
 * Interval uncertainty MUST NOT be reported as a successful proof. */
static const char* proof_status_one(const N3Module* m, const N3Proof* pr) {
    int i = find_node_idx(m, pr->var);
    N3Interval lhs = m->nodes[i].iv;
    N3Interval rhs = pr->rhs_is_var
        ? m->nodes[find_node_idx(m, pr->rhs_var)].iv
        : n3_iv_make(pr->bound, pr->bound);
    double val_rhs = pr->rhs_is_var
        ? m->nodes[find_node_idx(m, pr->rhs_var)].val : pr->bound;
    double val_lhs = m->nodes[i].val;
    bool ge = strcmp(pr->op, ">=") == 0;
    bool sample_ok = isfinite(val_lhs) && isfinite(val_rhs) &&
        (ge ? val_lhs >= val_rhs : val_lhs <= val_rhs);
    if (!sample_ok) return "COUNTEREXAMPLE_DEFAULT";
    if (lhs.valid && rhs.valid) {
        if ((ge && lhs.lo >= rhs.hi) || (!ge && lhs.hi <= rhs.lo)) return "RANGE_CERTIFIED_INTERVAL";
        if ((ge && lhs.hi < rhs.lo) || (!ge && lhs.lo > rhs.hi)) return "RANGE_REFUTED_INTERVAL";
    }
    if (n3_prove_real_integer_poly(m, pr)) return "RANGE_CERTIFIED_REAL_POLYNOMIAL";
    return "RANGE_UNPROVEN";
}

/* A conjunction is certified iff every proof is certified. Never discard a
   weaker member of the conjunction, even if another is easy to prove. */
static const char* proof_status(const N3Module* m) {
    if (!m->proof_count) return "NO_PROOF_REQUESTED";
    bool any_poly = false, any_unproven = false, any_refuted = false;
    for (int j = 0; j < m->proof_count; ++j) {
        const char* st = proof_status_one(m, &m->proofs[j]);
        if (!strcmp(st, "COUNTEREXAMPLE_DEFAULT")) return st;
        if (!strcmp(st, "RANGE_REFUTED_INTERVAL")) any_refuted = true;
        else if (!strcmp(st, "RANGE_UNPROVEN")) any_unproven = true;
        else if (!strcmp(st, "RANGE_CERTIFIED_REAL_POLYNOMIAL")) any_poly = true;
    }
    if (any_refuted) return "RANGE_REFUTED_INTERVAL";
    if (any_unproven) return "RANGE_UNPROVEN";
    if (m->proof_count > 1) return "RANGE_CERTIFIED_CONJUNCTION";
    return any_poly ? "RANGE_CERTIFIED_REAL_POLYNOMIAL" : "RANGE_CERTIFIED_INTERVAL";
}

static int compile_single_target(const BuildTarget* t) {
    N3Module m;
    if (!parse_n3_file(t->n3_path, &m) || !emit_c11_app(&m, t->c_path, t->tag) ||
        !emit_wasm_binary(&m, t->wasm_path)) {
        fprintf(stderr, "[ERR] Pipeline failure on %s\n", t->n3_path);
        return 1;
    }
    N3WGSLStatus wgsl = emit_wgsl_shader(&m, t->wgsl_path, t->tag);
    if (wgsl == N3_WGSL_ERROR) {
        fprintf(stderr, "[ERR] WGSL emitter failed on %s\n", t->n3_path);
        return 1;
    }
    if (wgsl == N3_WGSL_UNSUPPORTED_F32) {
        fprintf(stderr, "[W_WGSL_F32] %s: WGSL not emitted (finite f64-only magnitude); C/WASM remain available\n", t->n3_path);
    }
    const char* proof = proof_status(&m);
    double grad = 0.0;
    for (int i = 0; i < m.node_count; ++i) {
        if (m.nodes[i].kind == NODE_DERIVED && m.nodes[i].inv_count > 0) {
            int in_idx = find_node_idx(&m, m.nodes[i].inv_targets[0]);
            if (in_idx >= 0) { grad = compute_reverse_adjoint_grad64(&m, i, in_idx); break; }
        }
    }
    if (grad == 0.0 && m.has_seek && m.seek_var_count > 0) {
        int out_idx = find_node_idx(&m, m.seek_target);
        int in_idx = find_node_idx(&m, m.seek_vars[0]);
        if (out_idx >= 0 && in_idx >= 0) grad = compute_reverse_adjoint_grad64(&m, out_idx, in_idx);
    }

    double jit_val = 0.0;
    uint64_t jit_cyc = 0;
    size_t jit_bytes = emit_and_run_x86_64_full_graph_jit(&m, &jit_val, &jit_cyc);

    if (!jit_bytes) fprintf(stderr, "[W_JIT] %s SSE2 path unsupported, unavailable, or mismatched; C/WASM still generated\n", t->tag);
    printf("[NOD3C v2.2] %-32s | Nodes:%2d | 64b-Adj dY/dX:%+10.4f | FullGraph-x86JIT:%3zub (%2llucyc single, out:%8.2f) | Proof:%s\n",
           t->n3_path, m.node_count, grad, jit_bytes, (unsigned long long)jit_cyc, jit_val, proof);
    return 0;
}

static void ensure_output_dirs(void) {
#if defined(_WIN32)
    _mkdir("generated");
    _mkdir("wasm");
#else
    mkdir("generated", 0755);
    mkdir("wasm", 0755);
#endif
}

#include "nod3_general_frontend.h"

int main(int argc, char** argv) {
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        puts("NOD3 2.3.0-rc.7-dev (general C11; numerical core experimental)");
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "--help") == 0) {
        puts("NOD3 2.3.0-rc.7-dev - general C11 and legacy numeric graph compiler");
        puts("Usage:");
        puts("  nod3c --general source.n3 output.c");
        puts("  nod3c --check source.n3                 (validate only, no output file)");
        puts("  nod3c source.n3 output.c output.wasm    (legacy numeric graph)");
        puts("  nod3c                                   (build bundled numerical examples)");
        puts("  nod3c --help");
        puts("  nod3c --version");
        puts("Release candidate; consult LLM_SPEC.md and docs/GENERAL_LANGUAGE.md.");
        return 0;
    }
    if (argc >= 2 && strcmp(argv[1], "--check") == 0) {
        if (argc != 3) {fprintf(stderr, "Usage: nod3c --check source.n3\n"); return 2;}
        return n3_general_compile(argv[2], NULL);
    }
    if (argc >= 2 && strcmp(argv[1], "--general") == 0) {
        if (argc != 4) {fprintf(stderr, "Usage: nod3c --general source.n3 output.c\n"); return 2;}
        return n3_general_compile(argv[2], argv[3]);
    }
    /* Invalid invocations must never silently compile/overwrite bundled examples. */
    if ((argc != 1 && argc != 4) || (argc == 4 && argv[1][0] == '-')) {
        fprintf(stderr, "Usage: nod3c [--general source.n3 output.c | source.n3 output.c output.wasm | --help | --version]\n");
        return 2;
    }
    ensure_output_dirs();
    if (argc == 4) {
        BuildTarget custom = { argv[1], argv[2], argv[3], "wasm/custom.wgsl", "custom_module" };
        return compile_single_target(&custom);
    }
    printf("==================================================================================================================================\n");
    printf("NOD3 v2.2 Ultimate Limit Engine: 64b Multi-Slot Adjoint + Branch&Bound + Parametric Full-Graph x86-64 JIT + WASM32 + WebGPU WGSL\n");
    printf("==================================================================================================================================\n");
    int errs = 0;
    size_t n = sizeof(DEFAULT_TARGETS) / sizeof(DEFAULT_TARGETS[0]);
    for (size_t i = 0; i < n; ++i) errs += compile_single_target(&DEFAULT_TARGETS[i]);
    printf("==================================================================================================================================\n");
    printf("[BUILD] %zu/%zu moduli generati; la presenza dei backend non ne certifica la correttezza.\n", n - (size_t)errs, n);
    return errs;
}
