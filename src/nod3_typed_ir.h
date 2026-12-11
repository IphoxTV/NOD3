/* NOD3 GP29: shared, backend-independent typed signature IR.
 * Phase A covers function declarations and parameter/return types only.
 * It intentionally DOES NOT claim SSA, expression lowering, or whole-language
 * equivalence between General dynamic semantics and native int/bool subset. */
#ifndef NOD3_TYPED_IR_H
#define NOD3_TYPED_IR_H
#include <stddef.h>
#include <stdio.h>
#define N3TIR_MAX_FUNCTIONS 128
#define N3TIR_MAX_ARGS 24
typedef enum {
 N3TIR_ANY=0, N3TIR_INT, N3TIR_BOOL, N3TIR_NUM,
 N3TIR_STR, N3TIR_NIL, N3TIR_LIST, N3TIR_MAP,
 N3TIR_VOID, N3TIR_RECORD
} N3TirKind;
typedef struct {
 char name[64];
 char ret_name[64];
 N3TirKind ret_kind;
 int argc;
 char args[N3TIR_MAX_ARGS][64];
 char arg_names[N3TIR_MAX_ARGS][64];
 N3TirKind arg_kinds[N3TIR_MAX_ARGS];
} N3TirFunction;
typedef struct {
 N3TirFunction *data;
 int count,capacity;
} N3TirModule;
/* All IR storage belongs to caller and is released with n3tir_free().
   Returns 1 on success, 0 with bounded error text on any invalid signature. */
N3TirKind n3tir_kind(const char *name);
int n3tir_add(N3TirModule *m,const char *name,const char *ret,
 int argc,const char *const *arg_names,const char *const *arg_types,
 char *error,size_t error_size);
const N3TirFunction *n3tir_find(const N3TirModule *m,const char *name);
int n3tir_native_eligible(const N3TirFunction *f);
int n3tir_json(FILE *out,const N3TirModule *m);
void n3tir_free(N3TirModule *m);
#endif
