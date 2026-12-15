/* M7 closures: shared token desugaring for General C11 and PE64 IR79.
 *
 * Both backends consume the same token stream after gp_rewrite_namespaces,
 * so closures are lowered here, once, into constructs both already
 * implement identically:
 *   lambda            -> synthetic top-level fn __lambda_N(__env, params)
 *                        plus __fn_new(id, arity, list(captures...))
 *   top-level fn ref  -> wrapper __ref_N(__env, params) + __fn_new
 *   indirect call     -> __fn_dispatchN(callee, args...) for N<=8
 *                        (arity known at the call site: no argument
 *                        list is allocated per call), or the legacy
 *                        __fn_dispatch(callee, list(args...)) for
 *                        N>8; generated dispatch fns, one per arity
 *                        actually called, each branching only over
 *                        callables of that arity (arity/kind checked
 *                        by the __fn_id primitive, runtime error
 *                        exit 2). Evaluation order is unchanged:
 *                        callee, then arguments left to right, then
 *                        the kind/arity check inside the dispatch.
 *   captured var/param-> shared cell: a 1-element list. Declaration
 *                        becomes var x:list=list(__check(init,"type")),
 *                        reads get(x,0), writes set(x,0,__check(v,"type")).
 *                        A var declared in a loop body gets a fresh cell
 *                        per iteration because the declaration re-executes.
 *   captured let      -> value snapshot in the env list (list/map/record
 *                        contents stay shared, as with plain let).
 * Internal primitives __fn_new/__fn_id/__fn_env/__check are implemented
 * by both backends; user code cannot declare __-prefixed names.
 */
#ifndef NOD3_CLOSURE_DESUGAR_H
#define NOD3_CLOSURE_DESUGAR_H

typedef struct { GPToken* ts; int n, cap; } GTokBuf;
typedef struct {
    char name[64]; char ret[64];
    int nargs; char params[GP_MAXARGS][64]; char types[GP_MAXARGS][64];
    int param_pos[GP_MAXARGS]; /* name token index per param */
    int body_begin, body_end; /* token range inside { } */
    int sig_begin;
} GTopFunc;
typedef struct { int id, arity; char name[64]; char target[64]; } GCallable;

#define G_BIND_LET 0
#define G_BIND_CELL 1      /* local var/param stored in a cell list */
#define G_BIND_PLAIN 2     /* local var/param, not celled */
#define G_BIND_CAP_LET 3   /* captured let: env slot holds the value */
#define G_BIND_CAP_VAR 4   /* captured var/param: env slot holds the cell */
#define G_BIND_LET_CELL 5  /* local let stored in a cell (self-recursive) */
#define G_BIND_SELF 6      /* declaration being initialized (lambda only) */
#define G_BIND_CAP_LET_CELL 7 /* captured let-cell: env slot holds cell */
typedef struct { char name[64]; char type[64]; int kind; int cap_index; } GBinding;

typedef struct {
    GPParser* p;
    GPToken* in; int size;
    GTokBuf out, synth;
    GTopFunc* funcs; int nfuncs, capfuncs;
    char (*records)[64]; int nrecords, caprecords;
    char (*graphs)[80]; int ngraphs, capgraphs;
    GCallable* callables; int ncallables, capcallables;
    /* bit N (0..8): __fn_dispatchN used; bit 9: legacy list
     * dispatch used (indirect call with more than 8 arguments).
     * Only used dispatches are generated. */
    int dispatch_mask;
    int temp_serial;
    /* transformer scope */
    GBinding binds[4096]; int nb;
    int frames[256]; int nframes;
    /* Precise cells (perf): celled_decl[i] is set by the free-variable
     * analysis when the var/param declared at token i is captured by
     * some lambda. Only those declarations become cells; every other
     * var/param stays plain (native int storage, no cell allocation,
     * no get/set per access) even in a function that contains a
     * lambda somewhere. The old rule celled every var/param of such
     * a function, which also destroyed the for-loop lowering (index
     * and element cells, one list allocation per iteration) whenever
     * an unrelated lambda existed in the same function. Captured-let
     * snapshots and self-recursive cells are unchanged. Observable
     * shift, same class as a lambda-free function: no cell charge in
     * memory_used()/agent budget for uncaptured vars, and their
     * type checks take the plain frontend path. */
    unsigned char* celled_decl;
    int lambda_depth;
    /* AUDIT2-SEC: recursion guards. This pass runs before the
     * frontend expression/statement limits, and each level copies
     * token buffers (~1 KB/token): 800 nested parens took ~5 s and
     * ~775 MB before the frontend rejected them, and ~120 nested
     * lambdas segfaulted on a 68 KB stack frame (caps array). */
    int expr_depth, stmt_depth;
    int self_captured;
} GDesugar;

static void* g_grow(GDesugar* d, void* ptr, size_t size) {
    void* next = ptr ? gp_tracked_realloc(d->p, ptr, size)
                     : gp_temp(d->p, size);
    if (!next) gp_fail(d->p, "out of memory in closure desugaring");
    return next;
}
static void g_buf_push(GDesugar* d, GTokBuf* b, GPToken tok) {
    if (b->n >= b->cap) {
        int cap = b->cap ? (b->cap < 1024 ? b->cap * 2 : b->cap + b->cap / 2) : 16; /* was 1024 tokens (~1 MB) per temp buffer */
        GPToken* next = (GPToken*)g_grow(d, b->ts, (size_t)cap * sizeof(GPToken));
        b->ts = next; b->cap = cap;
    }
    b->ts[b->n++] = tok;
}
static void g_emit(GDesugar* d, GTokBuf* b, const GPToken* tmpl,
                   const char* s, int kind) {
    GPToken tok = *tmpl;
    gp_token_set(d->p, &tok, s);
    tok.kind = kind;
    g_buf_push(d, b, tok);
}
static void g_emit_punct(GDesugar* d, GTokBuf* b, const GPToken* t,
                         const char* s) { g_emit(d, b, t, s, GP_PUNCT); }
static void g_emit_ident(GDesugar* d, GTokBuf* b, const GPToken* t,
                         const char* s) { g_emit(d, b, t, s, GP_IDENT); }
static void g_emit_number(GDesugar* d, GTokBuf* b, const GPToken* t, int v) {
    char buf[32]; snprintf(buf, sizeof(buf), "%d", v);
    g_emit(d, b, t, buf, GP_NUMBER);
}
static void g_emit_buf(GDesugar* d, GTokBuf* b, const GTokBuf* src) {
    for (int i = 0; i < src->n; ++i) g_buf_push(d, b, src->ts[i]);
}
static int g_is(GDesugar* d, int pos, const char* s) {
    return pos < d->size && !strcmp(d->in[pos].s, s);
}
static void g_expect(GDesugar* d, int* pos, const char* s) {
    if (!g_is(d, *pos, s)) {
        d->p->pos = *pos < d->size ? *pos : d->size - 1;
        char msg[256];
        if (!strcmp(s, ";")) snprintf(msg, sizeof(msg),
            "expected ';' repair:{\"action\":\"insert_before\",\"text\":\";\"}");
        else snprintf(msg, sizeof(msg), "expected '%s'", s);
        gp_fail(d->p, msg);
    }
    (*pos)++;
}
static int g_match_brace(GDesugar* d, int open) {
    int depth = 0;
    for (int i = open; i < d->size; ++i) {
        if (!strcmp(d->in[i].s, "{")) depth++;
        else if (!strcmp(d->in[i].s, "}")) { depth--; if (!depth) return i; }
    }
    d->p->pos = open; gp_fail(d->p, "unterminated function body");
    return -1;
}
static GTopFunc* g_find_top(GDesugar* d, const char* name) {
    for (int i = 0; i < d->nfuncs; ++i)
        if (!strcmp(d->funcs[i].name, name)) return &d->funcs[i];
    return NULL;
}
static int g_is_record(GDesugar* d, const char* name) {
    for (int i = 0; i < d->nrecords; ++i)
        if (!strcmp(d->records[i], name)) return 1;
    return 0;
}
static int g_is_graph(GDesugar* d, const char* name) {
    for (int i = 0; i < d->ngraphs; ++i)
        if (!strcmp(d->graphs[i], name)) return 1;
    return 0;
}
static int g_is_callable_name(GDesugar* d, const char* name) {
    return gp_builtin(name) || g_find_top(d, name) ||
           g_is_record(d, name) || g_is_graph(d, name) ||
           !strcmp(name, "__cap_check") || /* M9 capability root check */
           !strcmp(name, "__json_parse") || /* cinque-b native JSON */
           !strcmp(name, "__json_write") || /* leva2 native JSON write */
           !strcmp(name, "__upper") || /* leva2 native upper */
           !strcmp(name, "__parse_int_or") || /* leva2 native parse */
           !strcmp(name, "__csv_next") || /* csv streaming */
           !strcmp(name, "__raster_shaded") || /* raster pack */
           !strcmp(name, "__sort_keyed") || /* keyed sort */
           !strcmp(name, "__strlist_op") || /* string/list ops */
           !strcmp(name, "__hash"); /* hash-native */
}

/* ---------- free-variable analysis (scope aware) ---------- */
typedef struct { char name[64]; int decl_pos; int mutable;
                 int lambda_depth; } GABinding;
typedef struct {
    GDesugar* d;
    GABinding* binds; int n, cap;       /* bound declarations stack */
    int frames[256]; int nframes;
    char (*free_names)[64]; int nfree, capfree;
    int lambda_depth; /* lambdas enclosing the walk point */
    int mark_mode;    /* whole-body pass: shadow self-declarations */
} GAnalyze;
static void ga_bind(GAnalyze* a, const char* name, int decl_pos,
                    int mutable) {
    if (a->n >= a->cap) {
        int cap = a->cap ? a->cap * 2 : 256;
        GABinding* next = (GABinding*)g_grow(a->d,
            a->binds, (size_t)cap * sizeof(*next));
        a->binds = next; a->cap = cap;
    }
    GABinding* b = &a->binds[a->n++];
    gp_copy_checked(a->d->p, b->name, 64, name);
    b->decl_pos = decl_pos; b->mutable = mutable;
    b->lambda_depth = a->lambda_depth;
}
static int ga_bound(GAnalyze* a, const char* name) {
    for (int i = a->n - 1; i >= 0; --i)
        if (!strcmp(a->binds[i].name, name)) return 1;
    return 0;
}
static void ga_use(GAnalyze* a, const char* name) {
    for (int i = a->n - 1; i >= 0; --i) {
        if (strcmp(a->binds[i].name, name)) continue;
        /* A use inside a lambda of a mutable declaration made
         * outside that lambda is a capture: that declaration, and
         * only that one, needs a shared cell. */
        if (a->binds[i].mutable && a->binds[i].decl_pos >= 0 &&
            a->lambda_depth > a->binds[i].lambda_depth &&
            a->d->celled_decl)
            a->d->celled_decl[a->binds[i].decl_pos] = 1;
        return;
    }
    for (int i = 0; i < a->nfree; ++i)
        if (!strcmp(a->free_names[i], name)) return;
    if (a->nfree >= a->capfree) {
        int cap = a->capfree ? a->capfree * 2 : 64;
        char (*next)[64] = (char (*)[64])g_grow(a->d,
            a->free_names, (size_t)cap * sizeof(*next));
        a->free_names = next; a->capfree = cap;
    }
    gp_copy_checked(a->d->p, a->free_names[a->nfree++], 64, name);
}
static void ga_expr(GAnalyze* a, int* pos, int minprec);
static void ga_block(GAnalyze* a, int* pos);
static void ga_primary(GAnalyze* a, int* pos);
static void ga_statement(GAnalyze* a, int* pos);
static void ga_lambda(GAnalyze* a, int* pos) {
    GDesugar* d = a->d;
    int save_expr = d->expr_depth, save_stmt = d->stmt_depth;
    d->expr_depth = 0; d->stmt_depth = 0;
    (*pos)++; /* fn */
    g_expect(d, pos, "(");
    int save = a->n;
    a->lambda_depth++;
    if (!g_is(d, *pos, ")")) do {
        ga_bind(a, d->in[*pos].s, *pos, 1); (*pos)++;
        if (g_is(d, *pos, ":")) { (*pos)++; (*pos)++; } /* : type */
    } while (g_is(d, *pos, ",") && ((*pos)++, 1));
    g_expect(d, pos, ")");
    if (g_is(d, *pos, "->")) { (*pos)++; (*pos)++; }
    ga_block(a, pos);
    a->lambda_depth--;
    a->n = save;
    d->expr_depth = save_expr; d->stmt_depth = save_stmt;
}
static void ga_primary_inner(GAnalyze* a, int* pos) {
    GDesugar* d = a->d;
    GPToken* t = &d->in[*pos];
    if (t->kind == GP_NUMBER || t->kind == GP_STRING ||
        !strcmp(t->s, "true") || !strcmp(t->s, "false") ||
        !strcmp(t->s, "nil")) { (*pos)++; }
    else if (!strcmp(t->s, "(")) { (*pos)++; ga_expr(a, pos, 1); g_expect(d, pos, ")"); }
    else if (!strcmp(t->s, "-") || !strcmp(t->s, "!") || !strcmp(t->s, "not")) {
        (*pos)++; ga_expr(a, pos, 7);
    } else if (!strcmp(t->s, "fn")) { ga_lambda(a, pos); }
    else if (t->kind == GP_IDENT) {
        char name[64]; gp_copy_checked(d->p, name, sizeof(name), t->s);
        (*pos)++;
        if (g_is(d, *pos, "(")) {
            if (!(t->synthetic && gp_builtin(name)) &&
                (ga_bound(a, name) || !g_is_callable_name(d, name)))
                ga_use(a, name);
            (*pos)++;
            if (!g_is(d, *pos, ")")) do { ga_expr(a, pos, 1); }
                while (g_is(d, *pos, ",") && ((*pos)++, 1));
            g_expect(d, pos, ")");
        } else if (!g_find_top(d, name) || ga_bound(a, name)) {
            ga_use(a, name);
        }
    } else if (!strcmp(t->s, "[")) {
        d->p->pos = *pos;
        gp_fail(d->p, "expected expression repair:{\"action\":\"hint\",\"text\":\"no list literals: use list(...)\"}");
    } else {
        d->p->pos = *pos; gp_fail(d->p, "expected expression");
    }
    for (;;) {
        if (g_is(d, *pos, "[")) { (*pos)++; ga_expr(a, pos, 1); g_expect(d, pos, "]"); }
        else if (g_is(d, *pos, ".")) { (*pos)++; (*pos)++; } /* . field */
        else if (g_is(d, *pos, "(")) {
            (*pos)++;
            if (!g_is(d, *pos, ")")) do { ga_expr(a, pos, 1); }
                while (g_is(d, *pos, ",") && ((*pos)++, 1));
            g_expect(d, pos, ")");
        } else break;
    }
}
static void ga_primary(GAnalyze* a, int* pos) {
    GDesugar* d = a->d;
    if (++d->expr_depth > GP_MAXDEPTH) {
        d->p->pos = *pos < d->size ? *pos : d->size - 1;
        gp_fail(d->p, "expression nesting limit");
    }
    ga_primary_inner(a, pos);
    d->expr_depth--;
}
static void ga_expr(GAnalyze* a, int* pos, int minprec) {
    ga_primary(a, pos);
    for (;;) {
        int prec = gp_prec(a->d->in[*pos].s);
        if (!prec || prec < minprec) break;
        (*pos)++;
        ga_expr(a, pos, prec + 1);
    }
}
static void ga_statement_inner(GAnalyze* a, int* pos) {
    GDesugar* d = a->d;
    if (g_is(d, *pos, "{")) { ga_block(a, pos); return; }
    if (g_is(d, *pos, "let") || g_is(d, *pos, "var")) {
        int mutable = g_is(d, *pos, "var");
        (*pos)++;
        char name[64]; gp_copy_checked(d->p, name, sizeof(name), d->in[*pos].s);
        int decl_pos = *pos;
        (*pos)++;
        if (g_is(d, *pos, ":")) { (*pos)++; (*pos)++; }
        g_expect(d, pos, "=");
        /* Mark mode: a lambda in the initializer capturing the
         * declared name captures the declaration itself (self-
         * recursion, celled by the transformer), never an outer
         * same-named var, so shadow it while walking the init.
         * Capture mode keeps the name free for the transformer. */
        if (a->mark_mode) ga_bind(a, name, -1, 0);
        ga_expr(a, pos, 1);
        g_expect(d, pos, ";");
        if (a->mark_mode) a->n--;
        ga_bind(a, name, decl_pos, mutable);
        return;
    }
    if (g_is(d, *pos, "if")) {
        (*pos)++; g_expect(d, pos, "("); ga_expr(a, pos, 1); g_expect(d, pos, ")");
        ga_block(a, pos);
        if (g_is(d, *pos, "else")) {
            (*pos)++;
            if (g_is(d, *pos, "if")) ga_statement(a, pos); else ga_block(a, pos);
        }
        return;
    }
    if (g_is(d, *pos, "while")) {
        (*pos)++; g_expect(d, pos, "("); ga_expr(a, pos, 1); g_expect(d, pos, ")");
        ga_block(a, pos);
        return;
    }
    if (g_is(d, *pos, "return")) {
        (*pos)++;
        if (!g_is(d, *pos, ";")) ga_expr(a, pos, 1);
        g_expect(d, pos, ";");
        return;
    }
    if (g_is(d, *pos, "break") || g_is(d, *pos, "continue")) {
        (*pos)++; g_expect(d, pos, ";"); return;
    }
    if (d->in[*pos].kind == GP_IDENT && g_is(d, *pos + 1, "=")) {
        ga_use(a, d->in[*pos].s);
        (*pos) += 2; ga_expr(a, pos, 1); g_expect(d, pos, ";");
        return;
    }
    if (d->in[*pos].kind == GP_IDENT && g_is(d, *pos + 1, ".") &&
        d->in[*pos + 2].kind == GP_IDENT && g_is(d, *pos + 3, "=")) {
        ga_use(a, d->in[*pos].s);
        (*pos) += 4; ga_expr(a, pos, 1); g_expect(d, pos, ";");
        return;
    }
    ga_expr(a, pos, 1);
    g_expect(d, pos, ";");
}
static void ga_statement(GAnalyze* a, int* pos) {
    GDesugar* d = a->d;
    if (++d->stmt_depth > GP_MAXDEPTH + 48) {
        d->p->pos = *pos < d->size ? *pos : d->size - 1;
        gp_fail(d->p, "statement nesting limit");
    }
    ga_statement_inner(a, pos);
    d->stmt_depth--;
}
static void ga_block(GAnalyze* a, int* pos) {
    GDesugar* d = a->d;
    g_expect(d, pos, "{");
    int save = a->n;
    while (!g_is(d, *pos, "}")) {
        if (*pos >= d->size) { d->p->pos = *pos - 1; gp_fail(d->p, "unterminated function body"); }
        ga_statement(a, pos);
    }
    (*pos)++;
    a->n = save;
}

/* ---------- transformer ---------- */
static GBinding* g_lookup(GDesugar* d, const char* name) {
    for (int i = d->nb - 1; i >= 0; --i) {
        if (strcmp(d->binds[i].name, name)) continue;
        /* A declaration is visible inside lambdas in its initializer
         * (self-recursion), not in the initializer itself. */
        if (d->binds[i].kind == G_BIND_SELF && !d->lambda_depth) continue;
        return &d->binds[i];
    }
    return NULL;
}
static void g_bind(GDesugar* d, const char* name, const char* type,
                   int kind, int cap_index) {
    if (d->nb >= 4096) gp_fail(d->p, "too many locals in closure desugaring");
    GBinding* b = &d->binds[d->nb++];
    gp_copy_checked(d->p, b->name, sizeof(b->name), name);
    gp_copy_checked(d->p, b->type, sizeof(b->type), type);
    b->kind = kind; b->cap_index = cap_index;
}
static void g_push_frame(GDesugar* d) {
    if (d->nframes >= 256) gp_fail(d->p, "block nesting limit");
    d->frames[d->nframes++] = d->nb;
}
static void g_pop_frame(GDesugar* d) { d->nb = d->frames[--d->nframes]; }

static void g_expr(GDesugar* d, GTokBuf* out, int* pos, int minprec);
static void g_block(GDesugar* d, GTokBuf* out, int* pos);
static void g_primary(GDesugar* d, GTokBuf* out, int* pos);
static void g_statement(GDesugar* d, GTokBuf* out, int* pos);

/* Emit the value expression for a binding read. */
static void g_emit_read(GDesugar* d, GTokBuf* out, const GPToken* t,
                        const GBinding* b) {
    char idx[32];
    switch (b->kind) {
    case G_BIND_CELL:
    case G_BIND_LET_CELL:
        g_emit_ident(d, out, t, "get"); g_emit_punct(d, out, t, "(");
        g_emit_ident(d, out, t, b->name); g_emit_punct(d, out, t, ",");
        g_emit_number(d, out, t, 0); g_emit_punct(d, out, t, ")");
        break;
    case G_BIND_CAP_LET:
        snprintf(idx, sizeof(idx), "%d", b->cap_index);
        g_emit_ident(d, out, t, "get"); g_emit_punct(d, out, t, "(");
        g_emit_ident(d, out, t, "__env"); g_emit_punct(d, out, t, ",");
        g_emit(d, out, t, idx, GP_NUMBER); g_emit_punct(d, out, t, ")");
        break;
    case G_BIND_CAP_VAR:
    case G_BIND_CAP_LET_CELL:
        snprintf(idx, sizeof(idx), "%d", b->cap_index);
        g_emit_ident(d, out, t, "get"); g_emit_punct(d, out, t, "(");
        g_emit_ident(d, out, t, "get"); g_emit_punct(d, out, t, "(");
        g_emit_ident(d, out, t, "__env"); g_emit_punct(d, out, t, ",");
        g_emit(d, out, t, idx, GP_NUMBER); g_emit_punct(d, out, t, ")");
        g_emit_punct(d, out, t, ",");
        g_emit_number(d, out, t, 0); g_emit_punct(d, out, t, ")");
        break;
    default:
        g_emit_ident(d, out, t, b->name);
        break;
    }
}
/* Emit the cell expression for a celled/captured-var binding. */
static void g_emit_cell(GDesugar* d, GTokBuf* out, const GPToken* t,
                        const GBinding* b) {
    char idx[32];
    if (b->kind == G_BIND_CAP_VAR || b->kind == G_BIND_CAP_LET_CELL) {
        snprintf(idx, sizeof(idx), "%d", b->cap_index);
        g_emit_ident(d, out, t, "get"); g_emit_punct(d, out, t, "(");
        g_emit_ident(d, out, t, "__env"); g_emit_punct(d, out, t, ",");
        g_emit(d, out, t, idx, GP_NUMBER); g_emit_punct(d, out, t, ")");
    } else {
        g_emit_ident(d, out, t, b->name);
    }
}
static int g_register_callable(GDesugar* d, const char* name, int arity) {
    if (d->ncallables >= d->capcallables) {
        int cap = d->capcallables ? d->capcallables * 2 : 64;
        GCallable* next = (GCallable*)g_grow(d,
            d->callables, (size_t)cap * sizeof(GCallable));
        d->callables = next; d->capcallables = cap;
    }
    int id = d->ncallables++;
    d->callables[id].id = id;
    d->callables[id].arity = arity;
    gp_copy_checked(d->p, d->callables[id].name, 64, name);
    return id;
}
static void g_emit_fn_new(GDesugar* d, GTokBuf* out, const GPToken* t,
                          int id, int arity) {
    g_emit_ident(d, out, t, "__fn_new"); g_emit_punct(d, out, t, "(");
    g_emit_number(d, out, t, id); g_emit_punct(d, out, t, ",");
    g_emit_number(d, out, t, arity); g_emit_punct(d, out, t, ",");
    g_emit_ident(d, out, t, "list"); g_emit_punct(d, out, t, "(");
}
static void g_emit_fn_new_close(GDesugar* d, GTokBuf* out, const GPToken* t) {
    g_emit_punct(d, out, t, ")"); g_emit_punct(d, out, t, ")");
}

typedef struct { char name[64]; char type[64]; int pos; } GParam;
static int g_parse_params(GDesugar* d, int* pos, GParam* params) {
    g_expect(d, pos, "(");
    int n = 0;
    if (!g_is(d, *pos, ")")) do {
        if (n >= GP_MAXARGS) { d->p->pos = *pos; gp_fail(d->p, "too many parameters"); }
        gp_copy_checked(d->p, params[n].name, 64, d->in[*pos].s);
        if (!strncmp(params[n].name, "__", 2)) {
            d->p->pos = *pos; gp_fail(d->p, "reserved identifier");
        }
        gp_copy_checked(d->p, params[n].type, 64, "any");
        params[n].pos = *pos;
        (*pos)++;
        if (g_is(d, *pos, ":")) {
            (*pos)++;
            gp_copy_checked(d->p, params[n].type, 64, d->in[*pos].s);
            (*pos)++;
        }
        n++;
    } while (g_is(d, *pos, ",") && ((*pos)++, 1));
    g_expect(d, pos, ")");
    return n;
}
static int g_body_has_lambda(GDesugar* d, int begin, int end) {
    for (int i = begin; i + 1 < end; ++i)
        if (d->in[i].kind == GP_IDENT && !strcmp(d->in[i].s, "fn") &&
            !strcmp(d->in[i + 1].s, "(")) return 1;
    return 0;
}
/* Transform a lambda body into a synthetic top-level function appended
 * to d->synth; emit the __fn_new creation expression into out. */
static void g_lambda(GDesugar* d, GTokBuf* out, int* pos) {
    if (++d->lambda_depth > 64) {
        d->p->pos = *pos < d->size ? *pos : d->size - 1;
        gp_fail(d->p, "lambda nesting limit");
    }
    GPToken fn_tok = d->in[*pos];
    (*pos)++; /* fn */
    GParam params[GP_MAXARGS];
    int nparams = g_parse_params(d, pos, params);
    if (nparams >= GP_MAXARGS) {
        d->p->pos = *pos; gp_fail(d->p, "lambda parameter limit");
    }
    char ret[64]; gp_copy_checked(d->p, ret, sizeof(ret), "any");
    if (g_is(d, *pos, "->")) {
        (*pos)++;
        gp_copy_checked(d->p, ret, sizeof(ret), d->in[*pos].s);
        (*pos)++;
    }
    if (!g_is(d, *pos, "{")) {
        d->p->pos = *pos; gp_fail(d->p, "lambda expects a body block");
    }
    int body_open = *pos;
    int body_close = g_match_brace(d, body_open);
    /* free variables of the body given lambda params */
    GAnalyze a; memset(&a, 0, sizeof(a)); a.d = d;
    for (int i = 0; i < nparams; ++i)
        ga_bind(&a, params[i].name, params[i].pos, 1);
    int apos = body_open;
    ga_block(&a, &apos);
    /* captures: free names resolving to current bindings */
    typedef struct { char name[64]; char type[64]; int kind; GBinding src; } GCap;
    /* Heap, not stack: 256 caps were a ~68 KB frame, the direct
     * cause of the nested-lambda segfault. */
    GCap* caps = (GCap*)gp_temp(d->p, 256 * sizeof(GCap));
    int ncaps = 0;
    for (int i = 0; i < a.nfree; ++i) {
        GBinding* b = g_lookup(d, a.free_names[i]);
        if (!b) continue; /* top-level/unknown: backend reports it */
        if (ncaps >= 256) gp_fail(d->p, "too many closure captures");
        GCap* c = &caps[ncaps++];
        gp_copy_checked(d->p, c->name, 64, b->name);
        gp_copy_checked(d->p, c->type, 64, b->type);
        if (b->kind == G_BIND_SELF) d->self_captured = 1;
        /* Precise cells invariant: a captured mutable binding is
         * always a cell (the analysis that found this capture is
         * the one that marks declarations). Fail closed rather
         * than emit a value where the lambda expects a cell. */
        if (b->kind == G_BIND_PLAIN)
            gp_fail(d->p, "internal: captured plain variable");
        c->kind = (b->kind == G_BIND_LET || b->kind == G_BIND_CAP_LET)
                      ? G_BIND_CAP_LET
                  : (b->kind == G_BIND_LET_CELL ||
                     b->kind == G_BIND_CAP_LET_CELL ||
                     (b->kind == G_BIND_SELF && !b->cap_index))
                      ? G_BIND_CAP_LET_CELL : G_BIND_CAP_VAR;
        c->src = *b;
    }
    char synth_name[64];
    snprintf(synth_name, sizeof(synth_name), "__lambda_%d", d->ncallables);
    int id = g_register_callable(d, synth_name, nparams);
    /* transform body with captures+params bound; a param is a
     * cell only when a nested lambda captures it (marked by the
     * analysis above / the whole-body pass) */
    int save_nb = d->nb;
    GTokBuf body = {0};
    body.cap = body_close - body_open + 64;
    body.ts = (GPToken*)gp_temp(d->p, (size_t)body.cap * sizeof(GPToken));
    for (int i = 0; i < ncaps; ++i)
        g_bind(d, caps[i].name, caps[i].type, caps[i].kind, i);
    for (int i = 0; i < nparams; ++i)
        g_bind(d, params[i].name, params[i].type,
               d->celled_decl[params[i].pos] ? G_BIND_CELL
                                             : G_BIND_PLAIN, -1);
    int bpos = body_open;
    int save_expr = d->expr_depth, save_stmt = d->stmt_depth;
    d->expr_depth = 0; d->stmt_depth = 0;
    g_block(d, &body, &bpos);
    d->expr_depth = save_expr; d->stmt_depth = save_stmt;
    d->nb = save_nb;
    *pos = body_close + 1;
    /* synthetic function */
    GTokBuf* s = &d->synth;
    g_emit_ident(d, s, &fn_tok, "fn");
    g_emit_ident(d, s, &fn_tok, synth_name);
    g_emit_punct(d, s, &fn_tok, "(");
    g_emit_ident(d, s, &fn_tok, "__env");
    g_emit_punct(d, s, &fn_tok, ":");
    g_emit_ident(d, s, &fn_tok, "list");
    for (int i = 0; i < nparams; ++i) {
        g_emit_punct(d, s, &fn_tok, ",");
        if (d->celled_decl[params[i].pos]) {
            char renamed[80];
            snprintf(renamed, sizeof(renamed), "__p_%.60s", params[i].name);
            g_emit_ident(d, s, &fn_tok, renamed);
        } else g_emit_ident(d, s, &fn_tok, params[i].name);
        g_emit_punct(d, s, &fn_tok, ":");
        g_emit_ident(d, s, &fn_tok, params[i].type);
    }
    g_emit_punct(d, s, &fn_tok, ")");
    g_emit_punct(d, s, &fn_tok, "->");
    g_emit_ident(d, s, &fn_tok, ret);
    g_emit_punct(d, s, &fn_tok, "{");
    for (int i = 0; i < nparams; ++i) if (d->celled_decl[params[i].pos]) {
        char renamed[80];
        snprintf(renamed, sizeof(renamed), "__p_%.60s", params[i].name);
        g_emit_ident(d, s, &fn_tok, "var");
        g_emit_ident(d, s, &fn_tok, params[i].name);
        g_emit_punct(d, s, &fn_tok, ":");
        g_emit_ident(d, s, &fn_tok, "list");
        g_emit_punct(d, s, &fn_tok, "=");
        g_emit_ident(d, s, &fn_tok, "list");
        g_emit_punct(d, s, &fn_tok, "(");
        g_emit_ident(d, s, &fn_tok, renamed);
        g_emit_punct(d, s, &fn_tok, ")");
        g_emit_punct(d, s, &fn_tok, ";");
    }
    /* body buffer includes its own braces: splice contents */
    for (int i = 1; i + 1 < body.n; ++i) g_buf_push(d, s, body.ts[i]);
    gp_release_if_tracked(d->p, body.ts);
    g_emit_punct(d, s, &fn_tok, "}");
    /* creation expression with capture sources */
    g_emit_fn_new(d, out, &fn_tok, id, nparams);
    for (int i = 0; i < ncaps; ++i) {
        if (i) g_emit_punct(d, out, &fn_tok, ",");
        if (caps[i].kind == G_BIND_CAP_VAR ||
            caps[i].kind == G_BIND_CAP_LET_CELL)
            g_emit_cell(d, out, &fn_tok, &caps[i].src);
        else
            g_emit_read(d, out, &fn_tok, &caps[i].src);
    }
    g_emit_fn_new_close(d, out, &fn_tok);
    d->lambda_depth--;
}
/* Top-level function reference as a value. */
static void g_fn_ref(GDesugar* d, GTokBuf* out, const GPToken* t,
                     GTopFunc* f) {
    /* Same top-level function referenced twice is the same value:
     * reuse the wrapper and encode the id negative so equality can
     * recognize reference identity (lambdas stay distinct). */
    for (int i = 0; i < d->ncallables; ++i)
        if (!strcmp(d->callables[i].target, f->name)) {
            g_emit_fn_new(d, out, t, -d->callables[i].id - 1, f->nargs);
            g_emit_fn_new_close(d, out, t);
            return;
        }
    char synth_name[64];
    snprintf(synth_name, sizeof(synth_name), "__ref_%d", d->ncallables);
    int id = g_register_callable(d, synth_name, f->nargs);
    gp_copy_checked(d->p, d->callables[id].target, 64, f->name);
    GTokBuf* s = &d->synth;
    g_emit_ident(d, s, t, "fn");
    g_emit_ident(d, s, t, synth_name);
    g_emit_punct(d, s, t, "(");
    g_emit_ident(d, s, t, "__env");
    g_emit_punct(d, s, t, ":");
    g_emit_ident(d, s, t, "list");
    for (int i = 0; i < f->nargs; ++i) {
        g_emit_punct(d, s, t, ",");
        g_emit_ident(d, s, t, f->params[i]);
        g_emit_punct(d, s, t, ":");
        g_emit_ident(d, s, t, f->types[i]);
    }
    g_emit_punct(d, s, t, ")");
    g_emit_punct(d, s, t, "->");
    g_emit_ident(d, s, t, f->ret);
    g_emit_punct(d, s, t, "{");
    g_emit_ident(d, s, t, "return");
    g_emit_ident(d, s, t, f->name);
    g_emit_punct(d, s, t, "(");
    for (int i = 0; i < f->nargs; ++i) {
        if (i) g_emit_punct(d, s, t, ",");
        g_emit_ident(d, s, t, f->params[i]);
    }
    g_emit_punct(d, s, t, ")");
    g_emit_punct(d, s, t, ";");
    g_emit_punct(d, s, t, "}");
    g_emit_fn_new(d, out, t, -id - 1, f->nargs);
    g_emit_fn_new_close(d, out, t);
}
static void g_args(GDesugar* d, GTokBuf* out, int* pos) {
    /* pos at '('; emit transformed args without parens */
    (*pos)++;
    int first = 1;
    if (!g_is(d, *pos, ")")) do {
        if (!first) g_emit_punct(d, out, &d->in[*pos], ",");
        first = 0;
        g_expr(d, out, pos, 1);
    } while (g_is(d, *pos, ",") && ((*pos)++, 1));
    g_expect(d, pos, ")");
}
/* Indirect-call arguments are collected per argument so the call
 * site arity selects the dispatch shape before anything is emitted.
 * Transformation order (hence callable id assignment) is the same
 * left-to-right order the streaming form used. */
#define G_DISPATCH_MAX_ARITY 8
#define G_DISPATCH_LEGACY (1 << 9)
static int g_collect_args(GDesugar* d, int* pos, GTokBuf** out_args) {
    (*pos)++; /* '(' */
    GTokBuf* args = NULL;
    int n = 0, cap = 0;
    if (!g_is(d, *pos, ")")) do {
        /* Same limit/message the frontend applied to the old
         * list(args...) form; also bounds the per-argument buffers
         * this pass allocates before the frontend runs. */
        if (n >= GP_MAXARGS) {
            d->p->pos = *pos;
            gp_fail(d->p, "too many arguments");
        }
        if (n >= cap) {
            cap = cap ? cap * 2 : 4;
            args = (GTokBuf*)g_grow(d, args, (size_t)cap * sizeof(GTokBuf));
        }
        args[n].ts = NULL; args[n].n = 0; args[n].cap = 0;
        g_expr(d, &args[n], pos, 1);
        n++;
    } while (g_is(d, *pos, ",") && ((*pos)++, 1));
    g_expect(d, pos, ")");
    *out_args = args;
    return n;
}
static void g_free_args(GDesugar* d, GTokBuf* args, int nargs) {
    for (int i = 0; i < nargs; ++i) gp_release_if_tracked(d->p, args[i].ts);
    gp_release_if_tracked(d->p, args);
}
/* Emit an indirect call: arity-specialised dispatch with the
 * arguments passed directly (no per-call argument list) up to
 * G_DISPATCH_MAX_ARITY, legacy list dispatch above it. The cap
 * keeps the generated dispatch at most 9 parameters, the same
 * maximum a synthetic lambda of that arity already has
 * (__env + params), so no backend parameter budget grows. */
static void g_emit_indirect(GDesugar* d, GTokBuf* out, const GPToken* t,
                            const GTokBuf* callee, GTokBuf* args,
                            int nargs) {
    if (nargs <= G_DISPATCH_MAX_ARITY) {
        char name[32];
        snprintf(name, sizeof(name), "__fn_dispatch%d", nargs);
        d->dispatch_mask |= 1 << nargs;
        g_emit_ident(d, out, t, name);
        g_emit_punct(d, out, t, "(");
        g_emit_buf(d, out, callee);
        for (int i = 0; i < nargs; ++i) {
            g_emit_punct(d, out, t, ",");
            g_emit_buf(d, out, &args[i]);
        }
        g_emit_punct(d, out, t, ")");
    } else {
        d->dispatch_mask |= G_DISPATCH_LEGACY;
        g_emit_ident(d, out, t, "__fn_dispatch");
        g_emit_punct(d, out, t, "(");
        g_emit_buf(d, out, callee);
        g_emit_punct(d, out, t, ",");
        g_emit_ident(d, out, t, "list");
        g_emit_punct(d, out, t, "(");
        for (int i = 0; i < nargs; ++i) {
            if (i) g_emit_punct(d, out, t, ",");
            g_emit_buf(d, out, &args[i]);
        }
        g_emit_punct(d, out, t, ")");
        g_emit_punct(d, out, t, ")");
    }
}
static void g_primary_inner(GDesugar* d, GTokBuf* out, int* pos) {
    GPToken t = d->in[*pos];
    GTokBuf cur = {0};
    if (t.kind == GP_NUMBER || t.kind == GP_STRING ||
        !strcmp(t.s, "true") || !strcmp(t.s, "false") ||
        !strcmp(t.s, "nil")) {
        g_buf_push(d, &cur, t); (*pos)++;
    } else if (!strcmp(t.s, "(")) {
        g_emit_punct(d, &cur, &t, "("); (*pos)++;
        g_expr(d, &cur, pos, 1);
        g_expect(d, pos, ")");
        g_emit_punct(d, &cur, &t, ")");
    } else if (!strcmp(t.s, "-") || !strcmp(t.s, "!") || !strcmp(t.s, "not")) {
        g_buf_push(d, &cur, t); (*pos)++;
        g_expr(d, &cur, pos, 7);
    } else if (!strcmp(t.s, "fn")) {
        g_lambda(d, &cur, pos);
    } else if (t.kind == GP_IDENT) {
        char name[64]; gp_copy_checked(d->p, name, sizeof(name), t.s);
        GBinding* b = g_lookup(d, name);
        /* `type` is keyword+builtin: a local named type reads/calls
         * as an ordinary local; unbound, only type(x) is legal. */
        if (gp_reserved(t.s) && !b &&
            !(gp_builtin(t.s) && g_is(d, *pos + 1, "("))) {
            d->p->pos = *pos; gp_fail_unknown_variable(d->p, t.s);
        }
        /* Local-first resolution: a call through a binding (even one
         * shadowing a builtin) is an indirect fn-value call below;
         * only an unbound callable name, or a synthetic sugar call
         * (for/list/index/f-string desugaring, which must keep the
         * builtin meaning inside a shadowing scope), stays direct. */
        if (g_is(d, *pos + 1, "(") &&
            ((t.synthetic && gp_builtin(name)) ||
             (!b && g_is_callable_name(d, name)))) {
            (*pos)++;
            g_emit_ident(d, &cur, &t, name);
            g_emit_punct(d, &cur, &t, "(");
            g_args(d, &cur, pos);
            g_emit_punct(d, &cur, &t, ")");
        } else if (g_is(d, *pos + 1, "(")) {
            if (!b) { d->p->pos = *pos; gp_fail_undefined_function(d->p, name); }
            /* indirect call through a value */
            (*pos)++;
            GTokBuf callee = {0};
            if (b) g_emit_read(d, &callee, &t, b);
            else g_emit_ident(d, &callee, &t, name);
            GTokBuf* args = NULL;
            int nargs = g_collect_args(d, pos, &args);
            g_emit_indirect(d, &cur, &t, &callee, args, nargs);
            gp_release_if_tracked(d->p, callee.ts);
            g_free_args(d, args, nargs);
        } else if (b) {
            (*pos)++;
            g_emit_read(d, &cur, &t, b);
        } else if (g_find_top(d, name)) {
            (*pos)++;
            g_fn_ref(d, &cur, &t, g_find_top(d, name));
        } else {
            (*pos)++;
            g_emit_ident(d, &cur, &t, name);
        }
    } else if (!strcmp(t.s, "[")) {
        d->p->pos = *pos;
        gp_fail(d->p, "expected expression repair:{\"action\":\"hint\",\"text\":\"no list literals: use list(...)\"}");
    } else {
        d->p->pos = *pos; gp_fail(d->p, "expected expression");
    }
    int call_wraps = 0;
    for (;;) {
        if (g_is(d, *pos, "[")) {
            g_emit_punct(d, &cur, &t, "["); (*pos)++;
            g_expr(d, &cur, pos, 1);
            g_expect(d, pos, "]");
            g_emit_punct(d, &cur, &t, "]");
        } else if (g_is(d, *pos, ".")) {
            (*pos)++;
            g_emit_punct(d, &cur, &t, ".");
            g_buf_push(d, &cur, d->in[*pos]); (*pos)++;
        } else if (g_is(d, *pos, "(")) {
            /* Each wrap copies the whole callee buffer: a chain of
             * f()()()... is quadratic in tokens copied. */
            if (++call_wraps > 128) {
                d->p->pos = *pos;
                gp_fail(d->p, "call chain nesting limit");
            }
            GTokBuf wrapped = {0};
            GTokBuf* args = NULL;
            int nargs = g_collect_args(d, pos, &args);
            g_emit_indirect(d, &wrapped, &t, &cur, args, nargs);
            g_free_args(d, args, nargs);
            gp_release_if_tracked(d->p, cur.ts);
            cur = wrapped;
        } else break;
    }
    g_emit_buf(d, out, &cur);
    gp_release_if_tracked(d->p, cur.ts);
}
static void g_primary(GDesugar* d, GTokBuf* out, int* pos) {
    if (++d->expr_depth > GP_MAXDEPTH) {
        d->p->pos = *pos < d->size ? *pos : d->size - 1;
        gp_fail(d->p, "expression nesting limit");
    }
    g_primary_inner(d, out, pos);
    d->expr_depth--;
}
static void g_expr(GDesugar* d, GTokBuf* out, int* pos, int minprec) {
    g_primary(d, out, pos);
    for (;;) {
        if (*pos >= d->size) break;
        int prec = gp_prec(d->in[*pos].s);
        if (!prec || prec < minprec) break;
        GPToken op = d->in[*pos]; (*pos)++;
        g_buf_push(d, out, op);
        g_expr(d, out, pos, prec + 1);
    }
}
static void g_statement_inner(GDesugar* d, GTokBuf* out, int* pos) {
    GPToken t = d->in[*pos];
    if (g_is(d, *pos, "{")) { g_block(d, out, pos); return; }
    if (g_is(d, *pos, "let") || g_is(d, *pos, "var")) {
        int mutable = g_is(d, *pos, "var");
        (*pos)++;
        char name[64]; gp_copy_checked(d->p, name, sizeof(name), d->in[*pos].s);
        int decl_pos = *pos;
        /* __forN_s/__forN_i are sugar-desugar synthetics (frontend). */
        if (!strncmp(name, "__", 2) && strncmp(name, "__for", 5)) {
            d->p->pos = *pos; gp_fail(d->p, "reserved identifier");
        }
        (*pos)++;
        char type[64]; gp_copy_checked(d->p, type, sizeof(type), "any");
        int has_type = 0;
        if (g_is(d, *pos, ":")) {
            has_type = 1; (*pos)++;
            gp_copy_checked(d->p, type, sizeof(type), d->in[*pos].s);
            (*pos)++;
        }
        g_expect(d, pos, "=");
        int save_self = d->self_captured;
        d->self_captured = 0;
        int nb_before = d->nb;
        g_bind(d, name, type, G_BIND_SELF, mutable);
        GTokBuf init = {0};
        g_expr(d, &init, pos, 1);
        g_expect(d, pos, ";");
        int self_captured = d->self_captured;
        d->self_captured = save_self;
        d->nb = nb_before;
        if (self_captured) {
            /* Self-recursive closure: cell first, then fill it. */
            char quoted[80];
            snprintf(quoted, sizeof(quoted), "\"%.60s\"", type);
            g_emit_ident(d, out, &t, "var");
            g_emit_ident(d, out, &t, name);
            g_emit_punct(d, out, &t, ":");
            g_emit_ident(d, out, &t, "list");
            g_emit_punct(d, out, &t, "=");
            g_emit_ident(d, out, &t, "list");
            g_emit_punct(d, out, &t, "(");
            g_emit_ident(d, out, &t, "nil");
            g_emit_punct(d, out, &t, ")");
            g_emit_punct(d, out, &t, ";");
            g_emit_ident(d, out, &t, "set");
            g_emit_punct(d, out, &t, "(");
            g_emit_ident(d, out, &t, name);
            g_emit_punct(d, out, &t, ",");
            g_emit_number(d, out, &t, 0);
            g_emit_punct(d, out, &t, ",");
            g_emit_ident(d, out, &t, "__check");
            g_emit_punct(d, out, &t, "(");
            g_emit_buf(d, out, &init);
            g_emit_punct(d, out, &t, ",");
            g_emit(d, out, &t, quoted, GP_STRING);
            g_emit_punct(d, out, &t, ")");
            g_emit_punct(d, out, &t, ")");
            g_emit_punct(d, out, &t, ";");
            g_bind(d, name, type,
                   mutable ? G_BIND_CELL : G_BIND_LET_CELL, -1);
        } else if (mutable && d->celled_decl[decl_pos]) {
            char quoted[80];
            snprintf(quoted, sizeof(quoted), "\"%.60s\"", type);
            g_emit_ident(d, out, &t, "var");
            g_emit_ident(d, out, &t, name);
            g_emit_punct(d, out, &t, ":");
            g_emit_ident(d, out, &t, "list");
            g_emit_punct(d, out, &t, "=");
            g_emit_ident(d, out, &t, "list");
            g_emit_punct(d, out, &t, "(");
            g_emit_ident(d, out, &t, "__check");
            g_emit_punct(d, out, &t, "(");
            g_emit_buf(d, out, &init);
            g_emit_punct(d, out, &t, ",");
            g_emit(d, out, &t, quoted, GP_STRING);
            g_emit_punct(d, out, &t, ")");
            g_emit_punct(d, out, &t, ")");
            g_emit_punct(d, out, &t, ";");
            g_bind(d, name, type, G_BIND_CELL, -1);
        } else {
            g_emit_ident(d, out, &t, mutable ? "var" : "let");
            g_emit_ident(d, out, &t, name);
            if (has_type) {
                g_emit_punct(d, out, &t, ":");
                g_emit_ident(d, out, &t, type);
            }
            g_emit_punct(d, out, &t, "=");
            g_emit_buf(d, out, &init);
            g_emit_punct(d, out, &t, ";");
            g_bind(d, name, type, mutable ? G_BIND_PLAIN : G_BIND_LET, -1);
        }
        gp_release_if_tracked(d->p, init.ts);
        return;
    }
    if (g_is(d, *pos, "if")) {
        g_emit_ident(d, out, &t, "if"); (*pos)++;
        g_expect(d, pos, "(");
        g_emit_punct(d, out, &t, "(");
        g_expr(d, out, pos, 1);
        g_expect(d, pos, ")");
        g_emit_punct(d, out, &t, ")");
        g_block(d, out, pos);
        if (g_is(d, *pos, "else")) {
            g_emit_ident(d, out, &t, "else"); (*pos)++;
            if (g_is(d, *pos, "if")) g_statement(d, out, pos);
            else g_block(d, out, pos);
        }
        return;
    }
    if (g_is(d, *pos, "while")) {
        g_emit_ident(d, out, &t, "while"); (*pos)++;
        g_expect(d, pos, "(");
        g_emit_punct(d, out, &t, "(");
        g_expr(d, out, pos, 1);
        g_expect(d, pos, ")");
        g_emit_punct(d, out, &t, ")");
        g_block(d, out, pos);
        return;
    }
    if (g_is(d, *pos, "return")) {
        g_emit_ident(d, out, &t, "return"); (*pos)++;
        if (!g_is(d, *pos, ";")) g_expr(d, out, pos, 1);
        g_expect(d, pos, ";");
        g_emit_punct(d, out, &t, ";");
        return;
    }
    if (g_is(d, *pos, "break") || g_is(d, *pos, "continue")) {
        g_buf_push(d, out, t); (*pos)++;
        g_expect(d, pos, ";");
        g_emit_punct(d, out, &t, ";");
        return;
    }
    if (t.kind == GP_IDENT && g_is(d, *pos + 1, "=")) {
        char name[64]; gp_copy_checked(d->p, name, sizeof(name), t.s);
        GBinding* b = g_lookup(d, name);
        (*pos) += 2;
        GTokBuf rhs = {0};
        g_expr(d, &rhs, pos, 1);
        g_expect(d, pos, ";");
        if (b && (b->kind == G_BIND_CELL || b->kind == G_BIND_CAP_VAR)) {
            char quoted[80];
            snprintf(quoted, sizeof(quoted), "\"%.60s\"", b->type);
            g_emit_ident(d, out, &t, "set");
            g_emit_punct(d, out, &t, "(");
            g_emit_cell(d, out, &t, b);
            g_emit_punct(d, out, &t, ",");
            g_emit_number(d, out, &t, 0);
            g_emit_punct(d, out, &t, ",");
            g_emit_ident(d, out, &t, "__check");
            g_emit_punct(d, out, &t, "(");
            g_emit_buf(d, out, &rhs);
            g_emit_punct(d, out, &t, ",");
            g_emit(d, out, &t, quoted, GP_STRING);
            g_emit_punct(d, out, &t, ")");
            g_emit_punct(d, out, &t, ")");
            g_emit_punct(d, out, &t, ";");
        } else if (b && (b->kind == G_BIND_CAP_LET ||
                         b->kind == G_BIND_LET_CELL ||
                         b->kind == G_BIND_CAP_LET_CELL)) {
            d->p->pos = *pos;
            gp_fail(d->p, "assignment to immutable captured let");
        } else {
            g_emit_ident(d, out, &t, name);
            g_emit_punct(d, out, &t, "=");
            g_emit_buf(d, out, &rhs);
            g_emit_punct(d, out, &t, ";");
        }
        gp_release_if_tracked(d->p, rhs.ts);
        return;
    }
    if (t.kind == GP_IDENT && g_is(d, *pos + 1, ".") &&
        d->in[*pos + 2].kind == GP_IDENT && g_is(d, *pos + 3, "=")) {
        char name[64]; gp_copy_checked(d->p, name, sizeof(name), t.s);
        char field[64];
        gp_copy_checked(d->p, field, sizeof(field), d->in[*pos + 2].s);
        GBinding* b = g_lookup(d, name);
        (*pos) += 4;
        GTokBuf rhs = {0};
        g_expr(d, &rhs, pos, 1);
        g_expect(d, pos, ";");
        if (b && b->kind != G_BIND_PLAIN) {
            char tmp[64];
            snprintf(tmp, sizeof(tmp), "__tmp_%d", d->temp_serial++);
            g_emit_punct(d, out, &t, "{");
            g_emit_ident(d, out, &t, "let");
            g_emit_ident(d, out, &t, tmp);
            g_emit_punct(d, out, &t, ":");
            g_emit_ident(d, out, &t, "any");
            g_emit_punct(d, out, &t, "=");
            g_emit_read(d, out, &t, b);
            g_emit_punct(d, out, &t, ";");
            g_emit_ident(d, out, &t, tmp);
            g_emit_punct(d, out, &t, ".");
            g_emit_ident(d, out, &t, field);
            g_emit_punct(d, out, &t, "=");
            g_emit_buf(d, out, &rhs);
            g_emit_punct(d, out, &t, ";");
            g_emit_punct(d, out, &t, "}");
        } else {
            g_emit_ident(d, out, &t, name);
            g_emit_punct(d, out, &t, ".");
            g_emit_ident(d, out, &t, field);
            g_emit_punct(d, out, &t, "=");
            g_emit_buf(d, out, &rhs);
            g_emit_punct(d, out, &t, ";");
        }
        gp_release_if_tracked(d->p, rhs.ts);
        return;
    }
    g_expr(d, out, pos, 1);
    g_expect(d, pos, ";");
    g_emit_punct(d, out, &t, ";");
}
static void g_statement(GDesugar* d, GTokBuf* out, int* pos) {
    if (++d->stmt_depth > GP_MAXDEPTH + 48) {
        d->p->pos = *pos < d->size ? *pos : d->size - 1;
        gp_fail(d->p, "statement nesting limit");
    }
    g_statement_inner(d, out, pos);
    d->stmt_depth--;
}
static void g_block(GDesugar* d, GTokBuf* out, int* pos) {
    GPToken t = d->in[*pos];
    g_expect(d, pos, "{");
    g_emit_punct(d, out, &t, "{");
    g_push_frame(d);
    while (!g_is(d, *pos, "}")) {
        if (*pos >= d->size) {
            d->p->pos = *pos - 1; gp_fail(d->p, "unterminated function body");
        }
        g_statement(d, out, pos);
    }
    (*pos)++;
    g_pop_frame(d);
    g_emit_punct(d, out, &t, "}");
}
/* arity >= 0: __fn_dispatch<arity>(__f, __a0..__aN-1), branching
 * only over callables of that arity (a callable of any other arity
 * fails the __fn_id check before the branch chain, with the same
 * message as the legacy form). arity < 0: legacy
 * __fn_dispatch(__f, __args list) over every callable. */
/* Emit `return target(__env, args...);` for one callable. */
static void g_dispatch_call(GDesugar* d, const GPToken* t, int arity,
                            const GCallable* c) {
    GTokBuf* s = &d->synth;
    g_emit_ident(d, s, t, "return");
    g_emit_ident(d, s, t, c->name);
    g_emit_punct(d, s, t, "(");
    g_emit_ident(d, s, t, "__env");
    for (int j = 0; j < c->arity; ++j) {
        g_emit_punct(d, s, t, ",");
        if (arity < 0) {
            g_emit_ident(d, s, t, "get");
            g_emit_punct(d, s, t, "(");
            g_emit_ident(d, s, t, "__args");
            g_emit_punct(d, s, t, ",");
            g_emit_number(d, s, t, j);
            g_emit_punct(d, s, t, ")");
        } else {
            char aname[32];
            snprintf(aname, sizeof(aname), "__a%d", j);
            g_emit_ident(d, s, t, aname);
        }
    }
    g_emit_punct(d, s, t, ")");
    g_emit_punct(d, s, t, ";");
}
/* Binary search over candidate callables (ids ascend in candidate
 * order): dispatch was a linear if-chain, so a program with many
 * same-arity lambdas paid O(n) compares per indirect call. The
 * __fn_id check above already proved kind and arity; with a single
 * candidate the id compare is redundant (any fn value of that arity
 * in this program is that callable) and is skipped entirely. */
static void g_dispatch_range(GDesugar* d, const GPToken* t, int arity,
                             const GCallable** cand, int lo, int hi) {
    GTokBuf* s = &d->synth;
    if (hi - lo == 1) {
        g_emit_ident(d, s, t, "if");
        g_emit_punct(d, s, t, "(");
        g_emit_ident(d, s, t, "__id");
        g_emit_punct(d, s, t, "==");
        g_emit_number(d, s, t, cand[lo]->id);
        g_emit_punct(d, s, t, ")");
        g_emit_punct(d, s, t, "{");
        g_dispatch_call(d, t, arity, cand[lo]);
        g_emit_punct(d, s, t, "}");
        return;
    }
    int mid = lo + (hi - lo) / 2;
    g_emit_ident(d, s, t, "if");
    g_emit_punct(d, s, t, "(");
    g_emit_ident(d, s, t, "__id");
    g_emit_punct(d, s, t, "<");
    g_emit_number(d, s, t, cand[mid]->id);
    g_emit_punct(d, s, t, ")");
    g_emit_punct(d, s, t, "{");
    g_dispatch_range(d, t, arity, cand, lo, mid);
    g_emit_punct(d, s, t, "}");
    g_emit_ident(d, s, t, "else");
    g_emit_punct(d, s, t, "{");
    g_dispatch_range(d, t, arity, cand, mid, hi);
    g_emit_punct(d, s, t, "}");
}
static void g_dispatch(GDesugar* d, const GPToken* t, int arity) {
    GTokBuf* s = &d->synth;
    /* Candidates in id order (callables are appended in id order;
     * filtering by arity preserves it). */
    const GCallable** cand = (const GCallable**)gp_temp(
        d->p, sizeof(*cand) * (size_t)(d->ncallables > 0
                                       ? d->ncallables : 1));
    int ncand = 0;
    for (int i = 0; i < d->ncallables; ++i)
        if (arity < 0 || d->callables[i].arity == arity)
            cand[ncand++] = &d->callables[i];
    char disp_name[32];
    if (arity >= 0) snprintf(disp_name, sizeof(disp_name),
                             "__fn_dispatch%d", arity);
    else gp_copy_checked(d->p, disp_name, sizeof(disp_name),
                         "__fn_dispatch");
    g_emit_ident(d, s, t, "fn");
    g_emit_ident(d, s, t, disp_name);
    g_emit_punct(d, s, t, "(");
    g_emit_ident(d, s, t, "__f");
    g_emit_punct(d, s, t, ":");
    g_emit_ident(d, s, t, "fn");
    if (arity < 0) {
        g_emit_punct(d, s, t, ",");
        g_emit_ident(d, s, t, "__args");
        g_emit_punct(d, s, t, ":");
        g_emit_ident(d, s, t, "list");
    } else for (int j = 0; j < arity; ++j) {
        char aname[32];
        snprintf(aname, sizeof(aname), "__a%d", j);
        g_emit_punct(d, s, t, ",");
        g_emit_ident(d, s, t, aname);
        g_emit_punct(d, s, t, ":");
        g_emit_ident(d, s, t, "any");
    }
    g_emit_punct(d, s, t, ")");
    g_emit_punct(d, s, t, "->");
    g_emit_ident(d, s, t, "any");
    g_emit_punct(d, s, t, "{");
    if (ncand > 1) {
        g_emit_ident(d, s, t, "let");
        g_emit_ident(d, s, t, "__id");
        g_emit_punct(d, s, t, ":");
        g_emit_ident(d, s, t, "int");
        g_emit_punct(d, s, t, "=");
    }
    g_emit_ident(d, s, t, "__fn_id");
    g_emit_punct(d, s, t, "(");
    g_emit_ident(d, s, t, "__f");
    g_emit_punct(d, s, t, ",");
    if (arity < 0) {
        g_emit_ident(d, s, t, "len");
        g_emit_punct(d, s, t, "(");
        g_emit_ident(d, s, t, "__args");
        g_emit_punct(d, s, t, ")");
    } else {
        g_emit_number(d, s, t, arity);
    }
    g_emit_punct(d, s, t, ")");
    g_emit_punct(d, s, t, ";");
    g_emit_ident(d, s, t, "let");
    g_emit_ident(d, s, t, "__env");
    g_emit_punct(d, s, t, ":");
    g_emit_ident(d, s, t, "list");
    g_emit_punct(d, s, t, "=");
    g_emit_ident(d, s, t, "__fn_env");
    g_emit_punct(d, s, t, "(");
    g_emit_ident(d, s, t, "__f");
    g_emit_punct(d, s, t, ")");
    g_emit_punct(d, s, t, ";");
    if (ncand == 1) g_dispatch_call(d, t, arity, cand[0]);
    else if (ncand > 1) g_dispatch_range(d, t, arity, cand, 0, ncand);
    g_emit_ident(d, s, t, "return");
    g_emit_ident(d, s, t, "nil");
    g_emit_punct(d, s, t, ";");
    g_emit_punct(d, s, t, "}");
}

static void gp_desugar_closures(GPParser* p) {
    /* calloc: binds[4096] makes this ~0.6 MB; memset touched it all
     * even when no lambda exists. Zero semantics identical. */
    GDesugar* d = (GDesugar*)gp_track(p, calloc(1, sizeof(GDesugar)));
    d->p = p; d->in = p->ts; d->size = p->size;
    /* EOF sentinel in the spare slot (sugar shrinks to n+1): passes
     * below read one token past a truncated declaration (fn f( ,
     * fn f() ->) and must see "<eof>", not the zeroed slot whose
     * s=NULL after interning (pre-interning it read as ""). The
     * defined error then comes from the same expect/body check as
     * before, with the same message. */
    {
        GPToken* eof = &d->in[d->size];
        eof->kind = GP_END; eof->line = d->size ? d->in[d->size-1].line : 1;
        eof->col = d->size ? d->in[d->size-1].col : 1;
        eof->file_id = d->size ? d->in[d->size-1].file_id : 0;
        eof->synthetic = 0; eof->local_call = 0; eof->s = NULL;
        gp_token_set(p, eof, "<eof>");
    }
    d->celled_decl = (unsigned char*)gp_temp(p,
        (size_t)(d->size > 0 ? d->size : 1));
    memset(d->celled_decl, 0, (size_t)(d->size > 0 ? d->size : 1));
    d->out.cap = d->size + 64;
    d->out.ts = (GPToken*)gp_temp(p, (size_t)d->out.cap * sizeof(GPToken));
    d->out.n = 0;
    /* first pass: top-level symbols and function ranges */
    int pos = 0;
    while (pos < d->size) {
        if (g_is(d, pos, "type")) {
            if (d->nrecords >= d->caprecords) {
                int cap = d->caprecords ? d->caprecords * 2 : 64;
                char (*next)[64] = (char (*)[64])g_grow(d,
                    d->records, (size_t)cap * sizeof(*next));
                d->records = next; d->caprecords = cap;
            }
            gp_copy_checked(p, d->records[d->nrecords++], 64, d->in[pos + 1].s);
            int open = pos + 2;
            while (open < d->size && !g_is(d, open, "{")) open++;
            pos = g_match_brace(d, open) + 1;
        } else if (g_is(d, pos, "graph")) {
            if (d->ngraphs + 2 > d->capgraphs) {
                int cap = d->capgraphs ? d->capgraphs * 2 : 32;
                char (*next)[80] = (char (*)[80])g_grow(d,
                    d->graphs, (size_t)cap * sizeof(*next));
                d->graphs = next; d->capgraphs = cap;
            }
            /* graph "path" as alias; */
            const char* alias = pos + 3 < d->size ? d->in[pos + 3].s : "<eof>";
            gp_copy_checked(p, d->graphs[d->ngraphs++], 80, alias);
            snprintf(d->graphs[d->ngraphs++], 80, "%.70s_seek", alias);
            while (pos < d->size && !g_is(d, pos, ";")) pos++;
            pos++;
        } else if (g_is(d, pos, "fn")) {
            if (d->nfuncs >= d->capfuncs) {
                int cap = d->capfuncs ? d->capfuncs * 2 : 64;
                GTopFunc* next = (GTopFunc*)g_grow(d,
                    d->funcs, (size_t)cap * sizeof(GTopFunc));
                d->funcs = next; d->capfuncs = cap;
            }
            GTopFunc* f = &d->funcs[d->nfuncs++];
            memset(f, 0, sizeof(*f));
            f->sig_begin = pos;
            gp_copy_checked(p, f->name, 64, d->in[pos + 1].s);
            /* __maplit_N: sugar-desugar synthetic (frontend). */
            if (!strncmp(f->name, "__", 2) && strncmp(f->name, "__maplit_", 9)) {
                p->pos = pos + 1; gp_fail(p, "reserved identifier");
            }
            gp_copy_checked(p, f->ret, 64, "any");
            int q = pos + 2;
            GParam params[GP_MAXARGS];
            f->nargs = g_parse_params(d, &q, params);
            for (int i = 0; i < f->nargs; ++i) {
                gp_copy_checked(p, f->params[i], 64, params[i].name);
                gp_copy_checked(p, f->types[i], 64, params[i].type);
                f->param_pos[i] = params[i].pos;
            }
            if (g_is(d, q, "->")) {
                q++;
                gp_copy_checked(p, f->ret, 64, d->in[q].s);
                q++;
            }
            if (!g_is(d, q, "{")) { p->pos = q; gp_fail(p, "expected function body"); }
            f->body_begin = q;
            f->body_end = g_match_brace(d, q);
            pos = f->body_end + 1;
        } else {
            p->pos = pos;
            gp_fail(p, "expected top-level fn, type or graph");
        }
    }
    /* M14: native declarations are top-level callables too (direct
     * calls and fn-value references). They have no token body; they
     * are appended after every token fn so the second pass fn_index
     * still matches token order. */
    for (int i = 0; i < p->n_native_decls; ++i) {
        if (d->nfuncs >= d->capfuncs) {
            int cap = d->capfuncs ? d->capfuncs * 2 : 64;
            GTopFunc* next = (GTopFunc*)g_grow(d,
                d->funcs, (size_t)cap * sizeof(GTopFunc));
            d->funcs = next; d->capfuncs = cap;
        }
        GTopFunc* f = &d->funcs[d->nfuncs++];
        memset(f, 0, sizeof(*f));
        GPNativeDecl* decl = &p->native_decls[i];
        gp_copy_checked(p, f->name, 64, decl->name);
        gp_copy_checked(p, f->ret, 64, decl->ret);
        f->nargs = decl->nargs;
        for (int j = 0; j < decl->nargs; ++j) {
            gp_copy_checked(p, f->params[j], 64, decl->params[j]);
            gp_copy_checked(p, f->types[j], 64, decl->types[j]);
        }
        f->body_begin = f->body_end = -1;
        f->sig_begin = -1;
    }
    /* second pass: transform */
    pos = 0;
    int fn_index = 0;
    while (pos < d->size) {
        if (g_is(d, pos, "type")) {
            int open = pos + 2;
            while (open < d->size && !g_is(d, open, "{")) open++;
            int close = g_match_brace(d, open);
            for (int i = pos; i <= close; ++i) g_buf_push(d, &d->out, d->in[i]);
            pos = close + 1;
        } else if (g_is(d, pos, "graph")) {
            while (pos < d->size && !g_is(d, pos, ";"))
                g_buf_push(d, &d->out, d->in[pos++]);
            if (pos < d->size) g_buf_push(d, &d->out, d->in[pos++]);
        } else if (g_is(d, pos, "fn")) {
            GTopFunc* f = &d->funcs[fn_index++];
            GPToken t = d->in[pos];
            /* Precise cells: one whole-body analysis marks exactly
             * the var/param declarations some lambda captures.
             * Skipped when the body has no lambda (nothing to mark,
             * and the analysis would only re-walk the tokens). */
            if (g_body_has_lambda(d, f->body_begin + 1, f->body_end)) {
                GAnalyze a; memset(&a, 0, sizeof(a)); a.d = d;
                a.mark_mode = 1;
                for (int i = 0; i < f->nargs; ++i)
                    ga_bind(&a, f->params[i], f->param_pos[i], 1);
                int apos = f->body_begin;
                ga_block(&a, &apos);
                gp_release_if_tracked(p, a.binds);
                gp_release_if_tracked(p, a.free_names);
            }
            g_emit_ident(d, &d->out, &t, "fn");
            g_emit_ident(d, &d->out, &t, f->name);
            g_emit_punct(d, &d->out, &t, "(");
            for (int i = 0; i < f->nargs; ++i) {
                if (i) g_emit_punct(d, &d->out, &t, ",");
                if (d->celled_decl[f->param_pos[i]]) {
                    char renamed[80];
                    snprintf(renamed, sizeof(renamed), "__p_%.60s", f->params[i]);
                    g_emit_ident(d, &d->out, &t, renamed);
                } else g_emit_ident(d, &d->out, &t, f->params[i]);
                g_emit_punct(d, &d->out, &t, ":");
                g_emit_ident(d, &d->out, &t, f->types[i]);
            }
            g_emit_punct(d, &d->out, &t, ")");
            g_emit_punct(d, &d->out, &t, "->");
            g_emit_ident(d, &d->out, &t, f->ret);
            d->nb = 0; d->nframes = 0;
            for (int i = 0; i < f->nargs; ++i)
                g_bind(d, f->params[i], f->types[i],
                       d->celled_decl[f->param_pos[i]] ? G_BIND_CELL
                                                       : G_BIND_PLAIN,
                       -1);
            int bpos = f->body_begin;
            GTokBuf body = {0};
            body.cap = f->body_end - f->body_begin + 64;
            body.ts = (GPToken*)gp_temp(p, (size_t)body.cap * sizeof(GPToken));
            g_block(d, &body, &bpos);
            g_emit_punct(d, &d->out, &t, "{");
            for (int i = 0; i < f->nargs; ++i)
                if (d->celled_decl[f->param_pos[i]]) {
                char renamed[80];
                snprintf(renamed, sizeof(renamed), "__p_%.60s", f->params[i]);
                g_emit_ident(d, &d->out, &t, "var");
                g_emit_ident(d, &d->out, &t, f->params[i]);
                g_emit_punct(d, &d->out, &t, ":");
                g_emit_ident(d, &d->out, &t, "list");
                g_emit_punct(d, &d->out, &t, "=");
                g_emit_ident(d, &d->out, &t, "list");
                g_emit_punct(d, &d->out, &t, "(");
                g_emit_ident(d, &d->out, &t, renamed);
                g_emit_punct(d, &d->out, &t, ")");
                g_emit_punct(d, &d->out, &t, ";");
            }
            for (int i = 1; i + 1 < body.n; ++i)
                g_buf_push(d, &d->out, body.ts[i]);
            gp_release_if_tracked(p, body.ts);
            g_emit_punct(d, &d->out, &t, "}");
            pos = f->body_end + 1;
        } else {
            p->pos = pos;
            gp_fail(p, "expected top-level fn, type or graph");
        }
    }
    /* Thread pack: the worker entry calls __fn_dispatch1 through a
     * registered pointer, even if no indirect 1-arg call exists in
     * the source. Token scan is conservative like pack detection. */
    for (int i = 0; i < d->size; ++i)
        if (d->in[i].kind == GP_IDENT &&
            !strncmp(d->in[i].s, "try_thread_", 11)) {
            d->dispatch_mask |= (1 << 1);
            break;
        }
    if (d->dispatch_mask && d->size > 0) {
        for (int arity = 0; arity <= G_DISPATCH_MAX_ARITY; ++arity)
            if (d->dispatch_mask & (1 << arity))
                g_dispatch(d, &d->in[0], arity);
        if (d->dispatch_mask & G_DISPATCH_LEGACY)
            g_dispatch(d, &d->in[0], -1);
    }
    g_emit_buf(d, &d->out, &d->synth);
    if (d->out.n + 1 > GP_MAXTOK) gp_fail(p, "too many tokens after closure desugaring");
    /* Shrink to occupied+1 (room for the EOF token callers append):
     * the preallocated capacity is ~1 KB/token of dead memory. */
    {
        GPToken* shrunk = (GPToken*)gp_tracked_realloc(p, d->out.ts,
            (size_t)(d->out.n + 1) * sizeof(GPToken));
        if (shrunk) { d->out.ts = shrunk; d->out.cap = d->out.n + 1; }
    }
    p->ts = d->out.ts;
    p->size = d->out.n;
    p->tok_cap = d->out.cap;
    /* Superseded input stream and pass tables are dead here;
     * retaining every pass's token array multiplied peak memory. */
    gp_release_if_tracked(p, d->in);
    gp_release_if_tracked(p, d->synth.ts);
    gp_release_if_tracked(p, d->funcs);
    gp_release_if_tracked(p, d->records);
    gp_release_if_tracked(p, d->graphs);
    gp_release_if_tracked(p, d->callables);
    gp_release_if_tracked(p, d);
}
#endif
