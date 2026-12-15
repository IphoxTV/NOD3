/* NOD3 Macro A: scoped General-compatible typed lowering into original N3IR31.
 * Isolated from the frozen GP36 source. Common machine and C11 emitters
 * consume exactly the same typed CFG/operations. This is not full General.
 *
 * Based on the original GP31 typed core, extended with lexical shadowing,
 * nested blocks, break/continue and genuine short-circuit boolean control.
 *
 * NOD3 GP31: one typed expression/basic-block IR feeding two emitters.
 * Opt-in strict subset: fn main()->int, int/bool locals, if/else, while,
 * expression operators, print(int), return int. General GP lexer/signatures
 * are reused; GP29 native PE image/writer helpers are reused directly.
 * NO source-code transpilation between IR and the PE backend.
 * Not SSA, not whole-General parity. */
#ifndef NOD3_GP31_BODY_IR_INCLUDED
#define NOD3_GP31_BODY_IR_INCLUDED
#include <stdint.h>
#include <inttypes.h>

#define N3IR31_MAX 4096
#define N3IR40_TEXT_LITERALS 2048 /* M13: matches N35_TEXT_LITERALS */
static int n3ir40_general_extended=0;
static int n3ir45_tagged_frontend=0; /* keep historical PE64 literal cap */
static int n3ir59_auto_gc_frontend=0; /* opt-in, certified empty-stack labels only */
#define N3IR31_LABELS 512
#define N3IR31_STACK 128
enum {
 I31_LABEL=1,I31_CONST,I31_LOCAL,I31_SET,I31_NEG,I31_NOT,
 I31_ADD,I31_SUB,I31_MUL,I31_DIV,I31_MOD,
 I31_LT,I31_LE,I31_GT,I31_GE,I31_EQ,I31_NE,
 I31_JUMP,I31_JZERO,I31_PRINT,I31_RETURN,
 I31_MODC,I31_ADDC,I31_SUBC,I31_MULC,I31_CMPC,I31_CALL,
 I31_SETCONST,I31_MOVLOCAL,I31_IADD,I31_ISUB,I31_IMUL,I31_IMOD,
 I31_STATE_LOAD,I31_STATE_SAVE,
 I35_LITERAL,I35_STDIN,I35_READ_TEXT,I35_WRITE_TEXT,I35_APPEND_TEXT,
 I35_PRINT_TEXT,I35_STRLEN,I35_CONCAT,I35_EQ,I35_NE,
 I38_NUM_CONST,I38_NIL_CONST,I38_BUILTIN,I38_DROP,I38_PRINT,
 I38_INDEX,I38_BIN,I38_UNARY,I38_BOOL_CONST,
 I39_RECORD_NEW,I39_RECORD_GET,I39_RECORD_SET,I39_CLEAR,
 I41_GRAPH,
 /* SUPERARE2 blocco 4: agent statement tick. Emitted only for
  * `intent agent` programs, at exactly the boundaries the General
  * frontend ticks (before every block statement and on every while
  * condition evaluation), so the ops budget and the seed virtual
  * clock count identically on General and PE64 IR79. */
 I85_TICK
};
/* Additional semantic kinds are carried only by the unified typed frontend.
 * The frozen GP36 ABI remains restricted to int/bool/str slots. */
enum {N3T_NUM=101,N3T_NIL,N3T_ANY,N3T_LIST,N3T_MAP,N3T_FN};
#define N3T_RECORD_BASE 200
#define N3IR39_MAX_ACCESS_FIELDS 128
static int n3ir38_type(const char*name);
static int n3ir39_type(GPParser*p,const char*name){
 int primitive=n3ir38_type(name);
 if(primitive!=T_BAD)return primitive;
 const GPType*record=gp_findtype(p,name);
 return record?N3T_RECORD_BASE+(int)(record-p->types):T_BAD;
}

enum {N3B_LIST=1,N3B_MAP,N3B_PUSH,N3B_GET,N3B_SET,
 N3B_HAS,N3B_STR,N3B_TYPE,N3B_ASSERT,N3B_GC,N3B_MEMORY_USED,N3B_LEN,
 N3B_PRINT,N3B_READ_TEXT,N3B_WRITE_TEXT,N3B_TRY_READ_TEXT,
 N3B_TRY_WRITE_TEXT,N3B_SPLIT,N3B_JOIN,N3B_LOWER,N3B_CONTAINS,
 N3B_SLICE,N3B_KEYS,N3B_RANGE,N3B_SQRT,N3B_ABS,N3B_FLOOR,N3B_CEIL,
 N3B_ARGS,N3B_FILE_EXISTS,N3B_ENV,N3B_APPEND_TEXT,N3B_READ_STDIN,
 N3B_TRY_PARSE_INT,N3B_TRY_WRITE_TEXT_ATOMIC,N3B_TRY_CLAIM_FILE_LOCK,
 N3B_TRY_LIST_DIR,N3B_TRY_MKDIR,N3B_TRY_REMOVE_DIR,N3B_TRY_REMOVE_FILE,
 N3B_TRY_RENAME,N3B_TRY_STAT,N3B_TRY_SET_ENV,N3B_TRY_CWD,N3B_NOW_EPOCH,
 N3B_MONOTONIC,N3B_SLEEP_MS,N3B_GETPID,N3B_TRY_RUN,N3B_EXIT,
 N3B_TRY_TCP_CONNECT,N3B_TRY_TCP_SEND,N3B_TRY_TCP_RECV,N3B_TRY_TCP_CLOSE,
 N3B_TRY_READ_BYTES,N3B_TRY_WRITE_BYTES,N3B_TRY_TCP_LISTEN,N3B_TRY_TCP_ACCEPT,
 N3B_SIN,N3B_COS,N3B_TAN,N3B_ASIN,N3B_ACOS,N3B_ATAN,N3B_ATAN2,
 N3B_SINH,N3B_COSH,N3B_TANH,N3B_LOG,N3B_LOG10,N3B_EXP,N3B_POW,
 N3B_FN_NEW,N3B_FN_ID,N3B_FN_ENV,N3B_CHECK,N3B_CAP_CHECK,
 /* M14 capability packs + event readiness: names known to the IR so
  * arity/type checks agree with General; PE64 emit rejects them by
  * name (General-only, declared divergence). Appended after the
  * internal primitives so no existing id moves. */
 N3B_TRY_POLL,N3B_TRY_HTTPS_REQUEST,N3B_TRY_SQLITE_AVAILABLE,
 N3B_TRY_SQLITE_OPEN,N3B_TRY_SQLITE_EXEC,N3B_TRY_SQLITE_QUERY,
 N3B_TRY_SQLITE_CLOSE,
 N3B_TRY_GFX_OPEN,N3B_TRY_GFX_DRAW,N3B_TRY_GFX_PRESENT,
 N3B_TRY_GFX_SAVE,N3B_TRY_GFX_CLOSE,N3B_TRY_GFX_CLIPBOARD,
 N3B_TRY_ARR_CREATE,N3B_TRY_ARR_OP,N3B_TRY_ARR_STATS,
 N3B_TRY_ARR_SHAPE,N3B_TRY_ARR_GET,N3B_TRY_ARR_CLOSE,
 /* SUPERARE blocco 5: binary TCP, General-only (PE64 rejects). */
 N3B_TRY_TCP_SEND_BYTES,N3B_TRY_TCP_RECV_BYTES,
 /* Cinque-b: internal native JSON parser behind std parse_json.
  * Appended after every public id so no existing id moves; not
  * a public builtin (the 92-name surface is unchanged). */
 N3B_JSON_PARSE,
 /* Hash-native: internal native hash behind std/hash + std/kit
  * sha256_bytes. Same append-only rule; value = kind literal
  * 0..4 (see n3g_hash), not an argument count. */
 N3B_HASH,
 /* Debolezze leva 2: internal native primitives behind std
  * to_json / text upper / idiom parse_int_or. Same append-only
  * rule; value = argument count (1, 1, 2). */
 N3B_JSON_WRITE,N3B_UPPER,N3B_PARSE_INT_OR,
 /* Thread pack: names known to the IR so arity/type checks agree
  * with General; PE64 refuses them by name in validate below
  * (General-only, declared divergence in docs/TARGETS.md). */
 N3B_TRY_THREAD_SPAWN,N3B_TRY_THREAD_JOIN,N3B_TRY_THREAD_CANCEL,
 N3B_TRY_THREAD_CHANNEL,N3B_TRY_THREAD_SEND,N3B_TRY_THREAD_RECV,
 N3B_TRY_THREAD_CLOSE,
 /* CSV streaming: internal native one-row parser behind std/csv
  * csv_cursor/csv_next/parse_csv. Same append-only rule; value =
  * argument count (2). PE64 emits it natively (ir91). */
 N3B_CSV_NEXT,
 /* Raster pack: internal native shaded rasterizer behind
  * std/scene3d's compiled path. Same append-only rule; value =
  * argument count (10). General/freestanding only: PE64 IR79
  * has no native blob and refuses it by name in the tagged
  * validator (declared divergence, docs/TARGETS.md); the classic
  * pure-NOD3 s3_render/g3_render_shaded path stays PE64. */
 N3B_RASTER_SHADED,
 /* Keyed sort: internal native stable sort behind std sort_by/
  * sort_desc (keys,xs,desc). Same append-only rule; value =
  * argument count (3). General-only: PE64 IR79 has no native
  * blob and refuses it by name in the tagged validator
  * (declared divergence, docs/TARGETS.md). */
 N3B_SORT_KEYED,
 /* String/list ops: internal native forms behind std/idiom +
  * std/text + std/list (a,b,c,kind literal; value = kind).
  * Same append-only rule. General/freestanding only: PE64 IR79
  * refuses it by name in the tagged validator (declared
  * divergence, docs/TARGETS.md), the __sort_keyed class. */
 N3B_STRLIST_OP};
static const char*n3ir38_builtin_name(int id){
 /* Internal closure primitives: not public builtins, not in the
  * 36-name catalogue below. */
 if(id==N3B_FN_NEW)return "__fn_new";
 if(id==N3B_FN_ID)return "__fn_id";
 if(id==N3B_FN_ENV)return "__fn_env";
 if(id==N3B_CHECK)return "__check";
 if(id==N3B_CAP_CHECK)return "__cap_check";
 if(id==N3B_JSON_PARSE)return "__json_parse";
 if(id==N3B_JSON_WRITE)return "__json_write";
 if(id==N3B_UPPER)return "__upper";
 if(id==N3B_PARSE_INT_OR)return "__parse_int_or";
 if(id==N3B_HASH)return "__hash";
 if(id==N3B_CSV_NEXT)return "__csv_next";
 if(id==N3B_RASTER_SHADED)return "__raster_shaded";
 if(id==N3B_SORT_KEYED)return "__sort_keyed";
 if(id==N3B_STRLIST_OP)return "__strlist_op";
 static const char*names[]={"","list","map","push","get","set",
  "has","str","type","assert","gc","memory_used","len",
  "print","read_text","write_text","try_read_text","try_write_text",
  "split","join","lower","contains","slice","keys","range",
  "sqrt","abs","floor","ceil","args","file_exists","env",
  "append_text","read_stdin","try_parse_int","try_write_text_atomic",
  "try_claim_file_lock","try_list_dir","try_mkdir","try_remove_dir",
  "try_remove_file","try_rename","try_stat","try_set_env","try_cwd",
  "now_epoch","monotonic","sleep_ms","getpid","try_run","exit",
  "try_tcp_connect","try_tcp_send","try_tcp_recv","try_tcp_close",
  "try_read_bytes","try_write_bytes","try_tcp_listen","try_tcp_accept",
  "sin","cos","tan","asin","acos","atan","atan2",
  "sinh","cosh","tanh","log","log10","exp","pow",
  "","","","","", /* internal primitives above, not public names */
  "try_poll","try_https_request","try_sqlite_available",
  "try_sqlite_open","try_sqlite_exec","try_sqlite_query",
  "try_sqlite_close","try_gfx_open","try_gfx_draw",
  "try_gfx_present","try_gfx_save","try_gfx_close",
  "try_gfx_clipboard",
  "try_arr_create","try_arr_op","try_arr_stats","try_arr_shape",
  "try_arr_get","try_arr_close",
  "try_tcp_send_bytes","try_tcp_recv_bytes",
  "","","","","", /* internal primitives above, not public names */
  "try_thread_spawn","try_thread_join","try_thread_cancel",
  "try_thread_channel","try_thread_send","try_thread_recv",
  "try_thread_close"};
 return (id>=N3B_LIST&&id<=N3B_POW)||
        (id>=N3B_TRY_POLL&&id<=N3B_TRY_TCP_RECV_BYTES)||
        (id>=N3B_TRY_THREAD_SPAWN&&id<=N3B_TRY_THREAD_CLOSE)
        ?names[id]:NULL;
}
static int n3ir38_builtin_id(const char*name){
 for(int i=N3B_LIST;i<=N3B_STRLIST_OP;i++){
  const char* candidate=n3ir38_builtin_name(i);
  if(candidate&&!strcmp(name,candidate))return i;
 }
 return 0;
}
static int n3ir38_type(const char*name){
 if(!strcmp(name,"int"))return T_INT;
 if(!strcmp(name,"bool"))return T_BOOL;
 if(!strcmp(name,"str"))return T_STR;
 if(!strcmp(name,"num"))return N3T_NUM;
 if(!strcmp(name,"nil"))return N3T_NIL;
 if(!strcmp(name,"any"))return N3T_ANY;
 if(!strcmp(name,"list"))return N3T_LIST;
 if(!strcmp(name,"map"))return N3T_MAP;
 if(!strcmp(name,"fn"))return N3T_FN;
 return T_BAD;
}
static int n3ir38_accepts(int expected,int actual){
 if(expected==N3T_ANY||actual==N3T_ANY)return 1;
 if(expected==N3T_NUM&&(actual==T_INT||actual==N3T_NUM))return 1;
 if(expected==T_INT&&actual==N3T_NUM)return 1; /* runtime checks integrality */
 return expected==actual;
}
static int n3ir38_numeric(int type){
 return type==T_INT||type==N3T_NUM;
}
typedef struct {int op,type,arg,line;int64_t value;} N3IR31Op;
typedef struct {char name[64];int type,mutable;} N3IR31Var;
typedef struct {
 N3IR31Op ops[N3IR31_MAX];int count,labels,vars,returns,max_stack;
 N3IR31Var local[64];
 int nargs;char function_name[64];
 int types[N3IR31_STACK],depth;
} N3IR31;
#define N3IR31_MAX_FUNCTIONS 1024 /* maturita2 B: was 256 (M13); matches General GP_MAXFUNC so std imports fit, legacy tagged/num keep 16 in their validators. Module is heap-calloc'd; per-function IR is ~100 KiB of address space, touched only for parsed functions. */
typedef struct{
 N3IR31 functions[N3IR31_MAX_FUNCTIONS];
 char names[N3IR31_MAX_FUNCTIONS][64];
 int argc[N3IR31_MAX_FUNCTIONS],arg_types[N3IR31_MAX_FUNCTIONS][GP_MAXARGS];
 int count,main_index;
 int record_count,field_name_count,graph_count;
 const GPParser* graph_parser; /* Borrowed; valid during CLI output only. */
 GPType record_defs[GP_MAXTYPE];
 char field_names[N3IR39_MAX_ACCESS_FIELDS][64];
#ifdef N3IR36_FEATURE
 int return_types[N3IR31_MAX_FUNCTIONS];
#endif
#ifdef N3IR34_FEATURE
 char state_path[64];
#endif
#ifdef N3IR35_FEATURE
 int text_files,text_literals,text_buffers;
 char text_file[N35_TEXT_FILES][64];
 struct {uint32_t len;unsigned char bytes[1024];} text_literal[N3IR40_TEXT_LITERALS]; /* M13: literal length matches General token bound */
#endif
} N3IR31Module;
typedef struct{
 GPParser*p;N3IR31*ir;N3IR31Module*mod;int function_index,nesting;
 int hidden_cache[128]; /* M10: one reusable hidden slot per type */
 unsigned char active[64];unsigned char owner_depth[64];
 int loop_depth,loop_break[64],loop_continue[64],loop_scope_floor[64];
} N3IR31Parser;
static int n3ir31_emit(N3IR31Parser*x,int op,int type,int arg,int64_t value){
 N3IR31*m=x->ir;
 if(m->count>=N3IR31_MAX)gp_fail(x->p,"GP31 IR instruction limit");
 const GPToken*t=&x->p->ts[x->p->pos];
 m->ops[m->count]=(N3IR31Op){op,type,arg,t->line,value};
 return m->count++;
}
static void n3ir31_push(N3IR31Parser*x,int type){
 N3IR31*m=x->ir;
 if(m->depth>=N3IR31_STACK)gp_fail(x->p,"GP31 expression stack exceeds bound");
 m->types[m->depth++]=type;
 if(m->depth>m->max_stack)m->max_stack=m->depth;
}
static int n3ir31_pop(N3IR31Parser*x){
 if(!x->ir->depth)gp_fail(x->p,"GP31 IR stack underflow");
 return x->ir->types[--x->ir->depth];
}
/* Match General's early rejection of non-integer numeric *literals* assigned
 * to int. For computed num results, General allows the runtime to validate. */
static int n3ir38_accepts_expr(N3IR31Parser*x,int expected,int actual){
 if(!n3ir38_accepts(expected,actual))return 0;
 if(expected==T_INT&&actual==N3T_NUM&&x->ir->count){
  const N3IR31Op*last=&x->ir->ops[x->ir->count-1];
  if(last->op==I38_NUM_CONST){
   double value=0;memcpy(&value,&last->value,sizeof(value));
   return isfinite(value)&&floor(value)==value&&fabs(value)<=(double)N_SAFE;
  }
 }
 return 1;
}
static int n3ir31_find(N3IR31Parser*x,const char*name){
 for(int i=x->ir->vars-1;i>=0;i--)
  if(x->active[i]&&!strcmp(name,x->ir->local[i].name))return i;
 return -1;
}
/* CI32: builtin names are shadowable by locals/params/for (local-first,
 * as General). The special-case branches below (len, print, the
 * read/write/state family) must not claim a user token naming an active
 * local: `var len=0; len+=v;` desugars to len=len+(v) and the RHS
 * reference is the local, not the builtin. Synthetic sugar tokens
 * (for-loop len/keys/get, list/map literals) keep the builtin meaning
 * inside a shadowing scope, so they are exempt. Shadowed calls never
 * reach here: closure desugar lowers them to __fn_dispatch. */
static int n3ir37_shadowed(N3IR31Parser*x,const char*name){
 GPParser*p=x->p;
 return gp_is(p,name)&&!p->ts[p->pos].synthetic&&
  n3ir31_find(x,name)>=0;
}
/* CFG merges must have the same virtual stack depth on every edge.
 * Nested expressions may retain deeper physical stack operands; only
 * the short-circuit's own bool slot is ever consumed at these joins.
 * The RAX top cache is drained by the store / JZERO preceding each edge.
 */
static void n3ir37_join(N3IR31Parser*x,int label,int depth){
 if(x->ir->depth!=depth)gp_fail(x->p,"typed boolean CFG stack-depth mismatch");
 n3ir31_emit(x,I31_LABEL,0,label,0);
}
static int n3ir37_hidden_slot(N3IR31Parser*x,int type){
 /* M10: reuse one hidden slot per type per function. Effect-call
  * results are never read back, and a short-circuit bool slot is
  * always written then consumed before any nested use can observe
  * it, so sharing is safe and keeps frames within the IR75 bound
  * for std modules with many push/set statements. */
 if(type>=0&&type<128&&x->hidden_cache[type]>=0)
  return x->hidden_cache[type];
 N3IR31*m=x->ir;
 if(m->vars>=64)gp_fail(x->p,"typed IR hidden temporary limit");
 int id=m->vars++;
 if(type>=0&&type<128)x->hidden_cache[type]=id;
 if(snprintf(m->local[id].name,sizeof(m->local[id].name),"__n3_tmp_%d",id)<0)
  gp_fail(x->p,"hidden temporary name error");
 m->local[id].type=type;m->local[id].mutable=0;
 x->active[id]=0; /* Internal slot cannot be named by user code. */
 return id;
}
static int n3ir37_bool_slot(N3IR31Parser*x){
 return n3ir37_hidden_slot(x,T_BOOL);
}
static int n3ir37_bool_literal(N3IR31Parser*x,int truth){
 N3IR31Module*m=x->mod;
 const char*value=truth?"true":"false";
 const uint32_t length=truth?4u:5u;
 for(int i=0;i<m->text_literals;i++){
  if(m->text_literal[i].len==length&&
     !memcmp(m->text_literal[i].bytes,value,length))return i;
 }
 if(m->text_literals>=
    (n3ir40_general_extended?N3IR40_TEXT_LITERALS:
     n3ir45_tagged_frontend?N35_TEXT_LITERALS:16))
  gp_fail(x->p,"too many string literals for bool print");
 int id=m->text_literals++;
 m->text_literal[id].len=length;
 memcpy(m->text_literal[id].bytes,value,length);
 return id;
}
static int n3ir31_label(N3IR31Parser*x){
 if(x->ir->labels>=N3IR31_LABELS)gp_fail(x->p,"GP31 block limit");
 return x->ir->labels++;
}
static void n3ir31_mark(N3IR31Parser*x,int label){
 if(x->ir->depth)gp_fail(x->p,"GP31 IR block boundary must have empty evaluation stack");
 /* N3TIR59: marker only here, after the parser's empty-stack proof.
  * n3ir37_join emits unmarked labels for short-circuit expressions
  * which may still have live operands beneath the boolean value. */
 int at=n3ir31_emit(x,I31_LABEL,0,label,0);
 if(n3ir59_auto_gc_frontend)x->ir->ops[at].value=1;
}
static int n3ir31_type(GPParser*p){
 int value=n3ir39_type(p,p->ts[p->pos].s);
 if(value==T_BAD)gp_fail(p,"unsupported typed IR type name");
 p->pos++;return value;
}
/* Intern record-field names once and keep them in the module, not in the
 * transient parser. The emitter does not depend on parser lifetime. */
static int n3ir39_field_id(N3IR31Parser*x,const char*field){
 for(int i=0;i<x->mod->field_name_count;i++)
  if(!strcmp(x->mod->field_names[i],field))return i;
 if(x->mod->field_name_count>=N3IR39_MAX_ACCESS_FIELDS)
  gp_fail(x->p,"record field reference limit");
 int id=x->mod->field_name_count++;
 gp_copy_checked(x->p,x->mod->field_names[id],64,field);
 return id;
}
static int n3ir39_field_type(N3IR31Parser*x,int owner,const char*field){
 if(owner==N3T_ANY)return N3T_ANY;
 if(owner<N3T_RECORD_BASE||owner>=N3T_RECORD_BASE+x->mod->record_count)
  gp_fail(x->p,"field access requires a record");
 const GPType*record=&x->mod->record_defs[owner-N3T_RECORD_BASE];
 for(int i=0;i<record->fields;i++)
  if(!strcmp(record->names[i],field))
   return n3ir39_type(x->p,record->types[i]);
 gp_fail(x->p,"unknown nominal record field");
 return T_BAD;
}
/* The parser uses the public General builtin arity catalogue. Dynamic
 * values marked 'any' defer checks to the existing C11 General runtime. */
static void n3ir40_builtin_validate(GPParser*p,int id,int argc,const int*types){
 if(id>=N3B_FN_NEW&&id<=N3B_CAP_CHECK){
  const int want=id==N3B_FN_NEW?3:id==N3B_FN_ENV?1:2;
  if(argc!=want)gp_fail(p,"internal primitive arity");
  return;
 }
 /* Blocco B: try_thread_* runs on PE64 IR79 too (thread blob,
  * src/nod3_ir90_thread_blob.c); arity/type checks are shared. */
 gp_check_builtin_arity(p,n3ir38_builtin_name(id),argc);
 #define N3B_STRLIKE(t) ((t)==T_STR||(t)==N3T_ANY)
 #define N3B_NUMBERLIKE(t) (n3ir38_numeric(t)||(t)==N3T_ANY)
 #define N3B_LISTLIKE(t) ((t)==N3T_LIST||(t)==N3T_ANY)
 #define N3B_MAPLIKE(t) ((t)==N3T_MAP||(t)==N3T_ANY)
 if(id==N3B_PUSH||id==N3B_JOIN)
  {if(!N3B_LISTLIKE(types[0]))gp_fail(p,"builtin requires list");}
 if(id==N3B_HAS||id==N3B_KEYS)
  {if(!N3B_MAPLIKE(types[0]))gp_fail(p,"builtin requires map");}
 if(id==N3B_GET||id==N3B_SET)
  {if(!N3B_LISTLIKE(types[0])&&!N3B_MAPLIKE(types[0]))
    gp_fail(p,"builtin requires list or map");}
 if(id==N3B_LEN && types[0]!=T_STR && !N3B_LISTLIKE(types[0]) &&
    !N3B_MAPLIKE(types[0]))gp_fail(p,"len requires str/list/map");
 if(id==N3B_ASSERT){
  if(types[0]!=T_BOOL&&types[0]!=N3T_ANY)
   gp_fail(p,"assert requires bool");
  if(argc==2&&!N3B_STRLIKE(types[1]))
   gp_fail(p,"assert message requires str");
 }
 if(id==N3B_SPLIT||id==N3B_CONTAINS||id==N3B_TRY_WRITE_TEXT ||
    id==N3B_WRITE_TEXT||id==N3B_APPEND_TEXT||
    id==N3B_TRY_WRITE_TEXT_ATOMIC||id==N3B_TRY_RENAME||
    id==N3B_TRY_SET_ENV){
  if(!N3B_STRLIKE(types[0])||!N3B_STRLIKE(types[1]))
   gp_fail(p,"builtin requires string arguments");
 }
 if(id==N3B_JOIN && !N3B_STRLIKE(types[1]))
  gp_fail(p,"join separator requires str");
 if(id==N3B_SLICE){
  if(!N3B_STRLIKE(types[0])||!N3B_NUMBERLIKE(types[1])||
     !N3B_NUMBERLIKE(types[2]))gp_fail(p,"slice requires str,num,num");
 }
 if(id==N3B_RANGE||id==N3B_TRY_CLAIM_FILE_LOCK){
  if(!N3B_NUMBERLIKE(types[id==N3B_RANGE?0:1]))
   gp_fail(p,"builtin expects number");
  if(id==N3B_RANGE&&!N3B_NUMBERLIKE(types[1]))
   gp_fail(p,"range expects two numbers");
  if(id==N3B_TRY_CLAIM_FILE_LOCK&&!N3B_STRLIKE(types[0]))
   gp_fail(p,"file lock path must be str");
 }
 if(id==N3B_SQRT||id==N3B_ABS||id==N3B_FLOOR||id==N3B_CEIL||
    (id>=N3B_SIN&&id<=N3B_EXP&&id!=N3B_ATAN2))
  if(!N3B_NUMBERLIKE(types[0]))gp_fail(p,"math builtin requires number");
 if(id==N3B_ATAN2||id==N3B_POW)
  if(!N3B_NUMBERLIKE(types[0])||!N3B_NUMBERLIKE(types[1]))
   gp_fail(p,"math builtin requires two numbers");
 if(id==N3B_LOWER||id==N3B_READ_TEXT||id==N3B_TRY_READ_TEXT||
    id==N3B_TRY_PARSE_INT||id==N3B_FILE_EXISTS||id==N3B_ENV||
    id==N3B_TRY_LIST_DIR||id==N3B_TRY_MKDIR||id==N3B_TRY_REMOVE_DIR||
    id==N3B_TRY_REMOVE_FILE||id==N3B_TRY_STAT)
  if(!N3B_STRLIKE(types[0]))gp_fail(p,"builtin requires string");
 if(id==N3B_SLEEP_MS||id==N3B_EXIT)
  if(!N3B_NUMBERLIKE(types[0]))gp_fail(p,"builtin expects number");
 if(id==N3B_TRY_RUN){
  if(!N3B_LISTLIKE(types[0]))gp_fail(p,"try_run requires list");
  if(!N3B_NUMBERLIKE(types[1]))gp_fail(p,"try_run expects timeout number");
 }
 if(id==N3B_TRY_TCP_CONNECT){
  if(!N3B_STRLIKE(types[0]))gp_fail(p,"try_tcp_connect requires host str");
  if(!N3B_NUMBERLIKE(types[1])||!N3B_NUMBERLIKE(types[2]))
   gp_fail(p,"try_tcp_connect expects port/timeout numbers");
 }
 if(id==N3B_TRY_TCP_SEND){
  if(!N3B_NUMBERLIKE(types[0]))gp_fail(p,"try_tcp_send expects handle number");
  if(!N3B_STRLIKE(types[1]))gp_fail(p,"try_tcp_send requires data str");
  if(!N3B_NUMBERLIKE(types[2]))gp_fail(p,"try_tcp_send expects timeout number");
 }
 if(id==N3B_TRY_TCP_RECV){
  if(!N3B_NUMBERLIKE(types[0])||!N3B_NUMBERLIKE(types[1])||
     !N3B_NUMBERLIKE(types[2]))
   gp_fail(p,"try_tcp_recv expects handle/max_bytes/timeout numbers");
 }
 if(id==N3B_TRY_TCP_CLOSE){
  if(!N3B_NUMBERLIKE(types[0]))gp_fail(p,"try_tcp_close expects handle number");
 }
 if(id==N3B_TRY_GFX_CLIPBOARD){
  if(!N3B_NUMBERLIKE(types[0]))
   gp_fail(p,"try_gfx_clipboard expects handle number");
  if(!N3B_STRLIKE(types[1])||!N3B_STRLIKE(types[2]))
   gp_fail(p,"try_gfx_clipboard requires op/text str");
 }
 if(id==N3B_TRY_READ_BYTES){
  if(!N3B_STRLIKE(types[0]))gp_fail(p,"try_read_bytes requires path str");
 }
 if(id==N3B_TRY_WRITE_BYTES){
  if(!N3B_STRLIKE(types[0]))gp_fail(p,"try_write_bytes requires path str");
  if(!N3B_LISTLIKE(types[1]))gp_fail(p,"try_write_bytes requires byte list");
 }
 if(id==N3B_TRY_TCP_LISTEN){
  if(!N3B_STRLIKE(types[0]))gp_fail(p,"try_tcp_listen requires host str");
  if(!N3B_NUMBERLIKE(types[1]))gp_fail(p,"try_tcp_listen expects port number");
 }
 if(id==N3B_TRY_TCP_ACCEPT){
  if(!N3B_NUMBERLIKE(types[0])||!N3B_NUMBERLIKE(types[1]))
   gp_fail(p,"try_tcp_accept expects handle/timeout numbers");
 }
 #undef N3B_STRLIKE
 #undef N3B_NUMBERLIKE
 #undef N3B_LISTLIKE
 #undef N3B_MAPLIKE
}
static int n3ir40_builtin_result(int id,int argc,const int*types){
 (void)argc;
 switch(id){
 case N3B_LIST:case N3B_SPLIT:case N3B_KEYS:case N3B_RANGE:
 case N3B_ARGS:return N3T_LIST;
 case N3B_PUSH:return types[0];
 case N3B_MAP:case N3B_TRY_READ_TEXT:case N3B_TRY_WRITE_TEXT:
 case N3B_TRY_PARSE_INT:case N3B_TRY_WRITE_TEXT_ATOMIC:
 case N3B_TRY_CLAIM_FILE_LOCK:case N3B_TRY_LIST_DIR:case N3B_TRY_MKDIR:
 case N3B_TRY_REMOVE_DIR:case N3B_TRY_REMOVE_FILE:case N3B_TRY_RENAME:
 case N3B_TRY_STAT:case N3B_TRY_SET_ENV:case N3B_TRY_CWD:
 case N3B_TRY_RUN:case N3B_TRY_TCP_CONNECT:case N3B_TRY_TCP_SEND:
 case N3B_TRY_TCP_RECV:case N3B_TRY_TCP_CLOSE:
 case N3B_TRY_READ_BYTES:case N3B_TRY_WRITE_BYTES:
 case N3B_TRY_TCP_LISTEN:case N3B_TRY_TCP_ACCEPT:
 case N3B_TRY_POLL:case N3B_TRY_HTTPS_REQUEST:
 case N3B_TRY_SQLITE_OPEN:case N3B_TRY_SQLITE_EXEC:
 case N3B_TRY_SQLITE_QUERY:case N3B_TRY_SQLITE_CLOSE:
 case N3B_TRY_GFX_OPEN:case N3B_TRY_GFX_DRAW:
 case N3B_TRY_GFX_PRESENT:case N3B_TRY_GFX_SAVE:
 case N3B_TRY_GFX_CLOSE:case N3B_TRY_GFX_CLIPBOARD:
 case N3B_TRY_ARR_CREATE:case N3B_TRY_ARR_OP:case N3B_TRY_ARR_STATS:
 case N3B_TRY_ARR_SHAPE:case N3B_TRY_ARR_GET:
 case N3B_TRY_ARR_CLOSE:case N3B_TRY_TCP_SEND_BYTES:
 case N3B_TRY_TCP_RECV_BYTES:
 case N3B_TRY_THREAD_SPAWN:case N3B_TRY_THREAD_JOIN:
 case N3B_TRY_THREAD_CANCEL:case N3B_TRY_THREAD_CHANNEL:
 case N3B_TRY_THREAD_SEND:case N3B_TRY_THREAD_RECV:
 case N3B_TRY_THREAD_CLOSE:return N3T_MAP;
 case N3B_SET:return types[0];
 case N3B_HAS:case N3B_CONTAINS:case N3B_FILE_EXISTS:
 case N3B_TRY_SQLITE_AVAILABLE:return T_BOOL;
 case N3B_STR:case N3B_TYPE:case N3B_LOWER:case N3B_JOIN:
 case N3B_READ_TEXT:case N3B_READ_STDIN:case N3B_SLICE:return T_STR;
 case N3B_PRINT:case N3B_ASSERT:case N3B_SLEEP_MS:
 case N3B_EXIT:return N3T_NIL;
 case N3B_GC:case N3B_MEMORY_USED:case N3B_SQRT:case N3B_ABS:
 case N3B_FLOOR:case N3B_CEIL:case N3B_SIN:case N3B_COS:case N3B_TAN:
 case N3B_ASIN:case N3B_ACOS:case N3B_ATAN:case N3B_ATAN2:
 case N3B_SINH:case N3B_COSH:case N3B_TANH:case N3B_LOG:
 case N3B_LOG10:case N3B_EXP:case N3B_POW:case N3B_WRITE_TEXT:
 case N3B_APPEND_TEXT:case N3B_NOW_EPOCH:case N3B_MONOTONIC:return N3T_NUM;
 case N3B_LEN:case N3B_GETPID:return T_INT;
 case N3B_ENV:case N3B_GET:return N3T_ANY;
 case N3B_FN_NEW:return N3T_FN;
 case N3B_FN_ID:return T_INT;
 case N3B_FN_ENV:return N3T_LIST;
 case N3B_CHECK:case N3B_CAP_CHECK:return N3T_ANY;
 default:return N3T_ANY;
 }
}
static int n3ir31_prec(const char*name){
 /* One precedence table: directly reuses the public General parser. */
 return gp_prec(name);
}
#ifdef N3IR34_FEATURE
/* Single safe local filename per NOD3 compilation unit, no directory traversal. */
static void n3ir34_file(N3IR31Parser*x){
 GPParser*p=x->p;gp_expect(p,"(");
 GPToken*t=&p->ts[p->pos];
 if(t->kind!=GP_STRING)gp_fail(p,"state filename must be a string literal");
 const size_t len=strlen(t->s);
 if(len<3||len>49||t->s[0]!='"'||t->s[len-1]!='"')
  gp_fail(p,"state filename length/quotes invalid");
 char file[64];memcpy(file,t->s+1,len-2);file[len-2]=0;
 if(file[0]=='.'||strstr(file,".."))gp_fail(p,"state filename traversal forbidden");
 for(size_t j=0;file[j];j++)
  if(!((file[j]>='a'&&file[j]<='z')||(file[j]>='A'&&file[j]<='Z')||
       (file[j]>='0'&&file[j]<='9')||file[j]=='_'||file[j]=='-'||file[j]=='.'))
   gp_fail(p,"state filename must contain only ASCII letters digits _ - .");
 if(x->mod->state_path[0]&&strcmp(x->mod->state_path,file))
  gp_fail(p,"GP34 uses a single explicit state file per module");
 strcpy(x->mod->state_path,file);
 p->pos++;
}
#endif
#ifdef N3IR35_FEATURE
/* Extended string table is exclusive to the new General-IR/JSON path.
 * All original PE64 and old-GP35 CLI entrypoints retain their old bound. */
#define N3IR40_FEATURE
#include "nod3_ir35_text_frontend.h"
#endif
static int n3ir31_expr(N3IR31Parser*x,int min_prec);
static int n3ir40_atom_base(N3IR31Parser*x){
 GPParser*p=x->p;
#ifdef N3IR35_FEATURE
 if(n3ir35_active){
  if(!n3ir45_tagged_frontend&&!n3ir37_shadowed(x,"read_stdin")&&gp_take(p,"read_stdin")){
   gp_expect(p,"(");gp_expect(p,")");
   int index=n3ir35_new_buffer(x);
   n3ir31_emit(x,I35_STDIN,T_STR,index,0);
   n3ir31_push(x,T_STR);return T_STR;
  }
  /* Native tagged General I/O takes runtime path expressions.
   * Do not divert a literal read_text into the GP35 fixed-file opcode.
   * Preserve that legacy optimization for historical GP35/General-C11.
   */
  if(!n3ir45_tagged_frontend&&!n3ir37_shadowed(x,"read_text")&&gp_is(p,"read_text")&&
     !strcmp(p->ts[p->pos+1].s,"(")&&
     p->ts[p->pos+2].kind==GP_STRING){
   gp_expect(p,"read_text");
   gp_expect(p,"(");int file=n3ir35_file_literal(x);gp_expect(p,")");
   int buffer=n3ir35_new_buffer(x);
   n3ir31_emit(x,I35_READ_TEXT,T_STR,file,buffer);
   n3ir31_push(x,T_STR);return T_STR;
  }
  if(!n3ir37_shadowed(x,"len")&&gp_take(p,"len")){
   gp_expect(p,"(");int t=n3ir31_expr(x,1);gp_expect(p,")");
   if(n3ir31_pop(x)!=t)gp_fail(p,"len stack mismatch");
   if(t==T_STR)n3ir31_emit(x,I35_STRLEN,T_INT,0,0);
   else if(t==N3T_LIST||t==N3T_MAP||t==N3T_ANY)
    n3ir31_emit(x,I38_BUILTIN,T_INT,N3B_LEN,1);
   else gp_fail(p,"len() requires str/list/map");
   n3ir31_push(x,T_INT);return T_INT;
  }
  if(p->ts[p->pos].kind==GP_STRING){
   int index=n3ir35_literal(x);
   n3ir31_emit(x,I35_LITERAL,T_STR,index,0);
   n3ir31_push(x,T_STR);return T_STR;
  }
 }
#endif
#ifdef N3IR34_FEATURE
 if(n3ir34_active&&!n3ir37_shadowed(x,"state_load")&&gp_take(p,"state_load")){
  n3ir34_file(x);gp_expect(p,")");
  n3ir31_emit(x,I31_STATE_LOAD,T_INT,0,0);
  n3ir31_push(x,T_INT);return T_INT;
 }
#endif
 if(gp_take(p,"(")){
  int type=n3ir31_expr(x,1);gp_expect(p,")");return type;
 }
 if(gp_take(p,"true")){n3ir31_emit(x,I31_CONST,T_BOOL,0,1);n3ir31_push(x,T_BOOL);return T_BOOL;}
 if(gp_take(p,"false")){n3ir31_emit(x,I31_CONST,T_BOOL,0,0);n3ir31_push(x,T_BOOL);return T_BOOL;}
 if(gp_take(p,"nil")){
  n3ir31_emit(x,I38_NIL_CONST,N3T_NIL,0,0);
  n3ir31_push(x,N3T_NIL);return N3T_NIL;
 }
 if(p->ts[p->pos].kind==GP_NUMBER){
  const char*literal=p->ts[p->pos].s;
  char*end=NULL;errno=0;
  int64_t n=_strtoi64(literal,&end,10);
  if(errno==0&&end&&!*end&&n>=0&&n<=N_SAFE){
   n3ir31_emit(x,I31_CONST,T_INT,0,n);
   n3ir31_push(x,T_INT);p->pos++;return T_INT;
  }
  errno=0;end=NULL;
  double number=strtod(literal,&end);
  if(!end||*end||errno==ERANGE||!isfinite(number))
   gp_fail(p,"numeric literal is not a finite double");
  int64_t bits=0;
  memcpy(&bits,&number,sizeof(bits));
  n3ir31_emit(x,I38_NUM_CONST,N3T_NUM,0,bits);
  n3ir31_push(x,N3T_NUM);p->pos++;return N3T_NUM;
 }
 if(p->ts[p->pos].kind==GP_IDENT){
  char name[64];gp_copy_checked(p,name,sizeof(name),p->ts[p->pos].s);
  p->pos++;
  if(gp_take(p,"(")){
   const int record_type=n3ir39_type(p,name);
   if(record_type>=N3T_RECORD_BASE){
    const int rec=record_type-N3T_RECORD_BASE;
    const GPType*def=&x->mod->record_defs[rec];
    int count=0;
    if(!gp_is(p,")"))do{
     if(count>=def->fields)gp_fail(p,"too many record constructor fields");
     int got=n3ir31_expr(x,1);
     int expected=n3ir39_type(p,def->types[count]);
     if(!n3ir38_accepts_expr(x,expected,got))
      gp_fail(p,"record constructor field type mismatch");
     count++;
    }while(gp_take(p,","));
    gp_expect(p,")");
    if(count!=def->fields)gp_fail(p,"record constructor arity mismatch");
    for(int i=0;i<count;i++)(void)n3ir31_pop(x);
    n3ir31_emit(x,I39_RECORD_NEW,record_type,rec,count);
    n3ir31_push(x,record_type);return record_type;
   }
   int seeking=0;
   GPGraph*graph=gp_findgraph(p,name,&seeking);
   if(graph){
    if(seeking&&!graph->mod->has_seek)
     gp_fail(p,"graph has no seek declaration");
    int argc=0;
    if(!gp_is(p,")"))do{
     if(argc>=GP_MAXARGS||argc>=graph->inputs)
      gp_fail(p,"graph call exceeds declared inputs");
     int type=n3ir31_expr(x,1);
     if(!n3ir38_numeric(type)&&type!=N3T_ANY)
      gp_fail(p,"graph input must be numeric");
     argc++;
    }while(gp_take(p,","));
    gp_expect(p,")");
    if(argc!=graph->inputs)gp_fail(p,"graph arity mismatch");
    for(int i=0;i<argc;i++)(void)n3ir31_pop(x);
    n3ir31_emit(x,I41_GRAPH,N3T_MAP,(int)(graph-p->graphs),
                (int64_t)(argc|(seeking<<16)));
    n3ir31_push(x,N3T_MAP);return N3T_MAP;
   }
   if(!strcmp(name,"__check")){
    int value_type=n3ir31_expr(x,1);
    (void)value_type;
    gp_expect(p,",");
    if(p->ts[p->pos].kind!=GP_STRING)
     gp_fail(p,"internal check expects type literal");
    char type_name[64];
    const char*lit=p->ts[p->pos].s;
    size_t ln=strlen(lit);
    if(ln<2||ln-2>=sizeof(type_name))gp_fail(p,"internal check type name");
    memcpy(type_name,lit+1,ln-2);type_name[ln-2]=0;
    p->pos++;
    gp_expect(p,")");
    int code=n3ir39_type(p,type_name);
    if(code==T_BAD)gp_fail(p,"internal check unknown type");
    (void)n3ir31_pop(x);
    n3ir31_emit(x,I38_BUILTIN,N3T_ANY,N3B_CHECK,code);
    n3ir31_push(x,N3T_ANY);return N3T_ANY;
   }
   if(!strcmp(name,"__cap_check")){
    int value_type=n3ir31_expr(x,1);
    (void)value_type;
    gp_expect(p,",");
    if(p->ts[p->pos].kind!=GP_NUMBER)
     gp_fail(p,"internal cap check expects kind literal");
    int kind=atoi(p->ts[p->pos].s);
    if(kind<0||kind>2)gp_fail(p,"internal cap check kind");
    p->pos++;
    gp_expect(p,")");
    (void)n3ir31_pop(x);
    n3ir31_emit(x,I38_BUILTIN,N3T_ANY,N3B_CAP_CHECK,kind);
    n3ir31_push(x,N3T_ANY);return N3T_ANY;
   }
   if(!strcmp(name,"__json_parse")){
    int arg_type=n3ir31_expr(x,1);
    (void)arg_type;
    gp_expect(p,")");
    (void)n3ir31_pop(x);
    n3ir31_emit(x,I38_BUILTIN,N3T_MAP,N3B_JSON_PARSE,1);
    n3ir31_push(x,N3T_MAP);return N3T_MAP;
   }
   if(!strcmp(name,"__json_write")||!strcmp(name,"__upper")){
    int arg_type=n3ir31_expr(x,1);
    (void)arg_type;
    gp_expect(p,")");
    (void)n3ir31_pop(x);
    const int is_write=!strcmp(name,"__json_write");
    n3ir31_emit(x,I38_BUILTIN,is_write?N3T_MAP:T_STR,
                is_write?N3B_JSON_WRITE:N3B_UPPER,1);
    n3ir31_push(x,is_write?N3T_MAP:T_STR);
    return is_write?N3T_MAP:T_STR;
   }
   if(!strcmp(name,"__parse_int_or")){
    int arg_type=n3ir31_expr(x,1);
    (void)arg_type;
    gp_expect(p,",");
    arg_type=n3ir31_expr(x,1);
    (void)arg_type;
    gp_expect(p,")");
    (void)n3ir31_pop(x);(void)n3ir31_pop(x);
    n3ir31_emit(x,I38_BUILTIN,T_INT,N3B_PARSE_INT_OR,2);
    n3ir31_push(x,T_INT);return T_INT;
   }
   if(!strcmp(name,"__csv_next")){
    int arg_type=n3ir31_expr(x,1);
    (void)arg_type;
    gp_expect(p,",");
    arg_type=n3ir31_expr(x,1);
    (void)arg_type;
    gp_expect(p,")");
    (void)n3ir31_pop(x);(void)n3ir31_pop(x);
    n3ir31_emit(x,I38_BUILTIN,N3T_LIST,N3B_CSV_NEXT,2);
    n3ir31_push(x,N3T_LIST);return N3T_LIST;
   }
   if(!strcmp(name,"__raster_shaded")){
    int argc=0;
    if(!gp_is(p,")"))do{
     if(argc>=GP_MAXARGS)gp_fail(p,"too many arguments");
     int arg_type=n3ir31_expr(x,1);
     (void)arg_type;
     argc++;
    }while(gp_take(p,","));
    gp_expect(p,")");
    if(argc!=10)gp_fail(p,"internal primitive arity");
    for(int i=0;i<argc;i++)(void)n3ir31_pop(x);
    n3ir31_emit(x,I38_BUILTIN,N3T_LIST,N3B_RASTER_SHADED,10);
    n3ir31_push(x,N3T_LIST);return N3T_LIST;
   }
   if(!strcmp(name,"__sort_keyed")){
    int argc=0;
    if(!gp_is(p,")"))do{
     if(argc>=GP_MAXARGS)gp_fail(p,"too many arguments");
     int arg_type=n3ir31_expr(x,1);
     (void)arg_type;
     argc++;
    }while(gp_take(p,","));
    gp_expect(p,")");
    if(argc!=3)gp_fail(p,"internal primitive arity");
    for(int i=0;i<argc;i++)(void)n3ir31_pop(x);
    n3ir31_emit(x,I38_BUILTIN,N3T_LIST,N3B_SORT_KEYED,3);
    n3ir31_push(x,N3T_LIST);return N3T_LIST;
   }
   if(!strcmp(name,"__strlist_op")){
    for(int i=0;i<3;i++){
     int arg_type=n3ir31_expr(x,1);
     (void)arg_type;
     gp_expect(p,",");
    }
    if(p->ts[p->pos].kind!=GP_NUMBER)
     gp_fail(p,"internal strlist op expects kind literal");
    int kind=atoi(p->ts[p->pos].s);
    if(kind<0||kind>13)gp_fail(p,"internal strlist op kind");
    p->pos++;
    gp_expect(p,")");
    (void)n3ir31_pop(x);(void)n3ir31_pop(x);(void)n3ir31_pop(x);
    n3ir31_emit(x,I38_BUILTIN,N3T_ANY,N3B_STRLIST_OP,kind);
    n3ir31_push(x,N3T_ANY);return N3T_ANY;
   }
   if(!strcmp(name,"__hash")){
    int arg_type=n3ir31_expr(x,1);
    (void)arg_type;
    gp_expect(p,",");
    if(p->ts[p->pos].kind!=GP_NUMBER)
     gp_fail(p,"internal hash expects kind literal");
    int kind=atoi(p->ts[p->pos].s);
    if(kind<0||kind>4)gp_fail(p,"internal hash kind");
    p->pos++;
    gp_expect(p,")");
    (void)n3ir31_pop(x);
    n3ir31_emit(x,I38_BUILTIN,N3T_MAP,N3B_HASH,kind);
    n3ir31_push(x,N3T_MAP);return N3T_MAP;
   }
   const int builtin=n3ir38_builtin_id(name);
   if(builtin){
    int argc=0,types[GP_MAXARGS]={0};
    if(!gp_is(p,")"))do{
     if(argc>=GP_MAXARGS)gp_fail(p,"General builtin argument limit");
     types[argc++]=n3ir31_expr(x,1);
    }while(gp_take(p,","));
    gp_expect(p,")");
    n3ir40_builtin_validate(p,builtin,argc,types);
    for(int j=argc-1;j>=0;j--)
     if(n3ir31_pop(x)!=types[j])gp_fail(p,"builtin expression stack mismatch");
    const int type=n3ir40_builtin_result(builtin,argc,types);
    n3ir31_emit(x,I38_BUILTIN,type,builtin,argc);
    n3ir31_push(x,type);return type;
   }
   int target=-1;
   for(int j=0;j<x->mod->count;j++)
    if(!strcmp(name,x->mod->names[j])){target=j;break;}
   if(target<0||target==x->mod->main_index)
    gp_fail(p,"GP31 unknown function or attempted main call");
   int argc=0;
   if(!gp_is(p,")"))do{
    if(argc>=GP_MAXARGS||argc>=x->mod->argc[target])
     gp_fail(p,"GP31 too many call arguments");
    int type=n3ir31_expr(x,1);
    if(!n3ir38_accepts_expr(x,x->mod->arg_types[target][argc],type))
     gp_fail(p,"typed call argument type mismatch");
    argc++;
   }while(gp_take(p,","));
   gp_expect(p,")");
   if(argc!=x->mod->argc[target])
    gp_fail(p,"GP31 wrong number of call arguments");
   for(int j=0;j<argc;j++)
    (void)n3ir31_pop(x); /* Argument types were checked during parsing. */
#ifdef N3IR36_FEATURE
   int result_type=n3ir36_active?x->mod->return_types[target]:T_INT;
#else
   int result_type=T_INT;
#endif
   n3ir31_emit(x,I31_CALL,result_type,target,argc);
   n3ir31_push(x,result_type);
   return result_type;
  }
  int v=n3ir31_find(x,name);
  if(v<0)gp_fail(p,"unknown or out-of-scope local variable");
  int type=x->ir->local[v].type;
  n3ir31_emit(x,I31_LOCAL,type,v,0);
  n3ir31_push(x,type);
  return type;
 }
 gp_fail(p,"GP31 IR expression expected");return T_BAD;
}
/* General postfixes apply to every primary: local, constructor, function,
 * builtin, parenthesized expression, including arbitrary chained lookups. */
static int n3ir31_atom(N3IR31Parser*x){
 GPParser*p=x->p;
 int type=n3ir40_atom_base(x);
 for(;;){
  if(gp_take(p,".")){
   if(p->ts[p->pos].kind!=GP_IDENT)
    gp_fail(p,"record field name expected");
   char field[64];
   gp_copy_checked(p,field,sizeof(field),p->ts[p->pos++].s);
   int result=n3ir39_field_type(x,type,field);
   if(n3ir31_pop(x)!=type)gp_fail(p,"postfix field stack mismatch");
   n3ir31_emit(x,I39_RECORD_GET,result,n3ir39_field_id(x,field),0);
   n3ir31_push(x,result);type=result;continue;
  }
  if(!gp_take(p,"["))break;
  if(type!=N3T_LIST&&type!=N3T_MAP&&type!=N3T_ANY)
   gp_fail(p,"index access requires list/map/any");
  int key=n3ir31_expr(x,1);gp_expect(p,"]");
  if(type==N3T_LIST&&key!=T_INT&&key!=N3T_NUM&&key!=N3T_ANY)
   gp_fail(p,"list index must be numeric");
  if(type==N3T_MAP&&key!=T_STR&&key!=N3T_ANY)
   gp_fail(p,"map key must be string");
  if(n3ir31_pop(x)!=key||n3ir31_pop(x)!=type)
   gp_fail(p,"postfix index stack mismatch");
  n3ir31_emit(x,I38_INDEX,N3T_ANY,0,0);
  n3ir31_push(x,N3T_ANY);type=N3T_ANY;
 }
 return type;
}
static int n3ir31_unary(N3IR31Parser*x){
 if(gp_take(x->p,"-")){
  int t=n3ir31_unary(x);
  if(!n3ir38_numeric(t)&&t!=N3T_ANY)
   gp_fail(x->p,"unary minus requires numeric operand");
  if(n3ir31_pop(x)!=t)gp_fail(x->p,"unary minus stack mismatch");
  n3ir31_emit(x,t==T_INT?I31_NEG:I38_UNARY,t,1,0);
  n3ir31_push(x,t);return t;
 }
 if(gp_take(x->p,"!")||gp_take(x->p,"not")){
  int t=n3ir31_unary(x);
  if(t!=T_BOOL&&t!=N3T_ANY)
   gp_fail(x->p,"logical not requires boolean");
  if(n3ir31_pop(x)!=t)gp_fail(x->p,"logical not stack mismatch");
  n3ir31_emit(x,t==T_BOOL?I31_NOT:I38_UNARY,T_BOOL,2,0);
  n3ir31_push(x,T_BOOL);return T_BOOL;
 }
 return n3ir31_atom(x);
}
static int n3ir31_expr(N3IR31Parser*x,int min_prec){
 int lhs=n3ir31_unary(x);
 for(;;){
  const char*symbol=x->p->ts[x->p->pos].s;
  int prec=n3ir31_prec(symbol);
  if(!prec||prec<min_prec)return lhs;
  if(!strcmp(symbol,"and")||!strcmp(symbol,"&&")||
     !strcmp(symbol,"or")||!strcmp(symbol,"||")){
   int is_and=!strcmp(symbol,"and")||!strcmp(symbol,"&&");
   if((lhs!=T_BOOL&&lhs!=N3T_ANY)||n3ir31_pop(x)!=lhs)
    gp_fail(x->p,"logical operator requires bool left operand");
   int base=x->ir->depth;
   int slot=n3ir37_bool_slot(x);
   int branch=n3ir31_label(x),end=n3ir31_label(x);
   x->p->pos++;
   n3ir31_emit(x,I31_JZERO,0,branch,0); /* consume lhs */
   if(is_and){
    int rhs=n3ir31_expr(x,prec+1);
    if((rhs!=T_BOOL&&rhs!=N3T_ANY)||n3ir31_pop(x)!=rhs)
     gp_fail(x->p,"typed and requires bool right operand");
    n3ir31_emit(x,I31_JZERO,0,branch,0);
    n3ir31_emit(x,I31_CONST,T_BOOL,0,1);n3ir31_push(x,T_BOOL);
    (void)n3ir31_pop(x);n3ir31_emit(x,I31_SET,0,slot,0);
    n3ir31_emit(x,I31_JUMP,0,end,0);
    n3ir37_join(x,branch,base);
    n3ir31_emit(x,I31_CONST,T_BOOL,0,0);n3ir31_push(x,T_BOOL);
    (void)n3ir31_pop(x);n3ir31_emit(x,I31_SET,0,slot,0);
   }else{
    n3ir31_emit(x,I31_CONST,T_BOOL,0,1);n3ir31_push(x,T_BOOL);
    (void)n3ir31_pop(x);n3ir31_emit(x,I31_SET,0,slot,0);
    n3ir31_emit(x,I31_JUMP,0,end,0);
    n3ir37_join(x,branch,base);
    int rhs=n3ir31_expr(x,prec+1);
    if((rhs!=T_BOOL&&rhs!=N3T_ANY)||n3ir31_pop(x)!=rhs)
     gp_fail(x->p,"typed or requires bool right operand");
    n3ir31_emit(x,I31_SET,0,slot,0);
   }
   n3ir37_join(x,end,base);
   n3ir31_emit(x,I31_LOCAL,T_BOOL,slot,0);
   n3ir31_push(x,T_BOOL);lhs=T_BOOL;
   continue;
  }
  int op=!strcmp(symbol,"+")?I31_ADD:!strcmp(symbol,"-")?I31_SUB:
   !strcmp(symbol,"*")?I31_MUL:!strcmp(symbol,"/")?I31_DIV:
   !strcmp(symbol,"%")?I31_MOD:!strcmp(symbol,"<")?I31_LT:
   !strcmp(symbol,"<=")?I31_LE:!strcmp(symbol,">")?I31_GT:
   !strcmp(symbol,">=")?I31_GE:!strcmp(symbol,"==")?I31_EQ:I31_NE;
  x->p->pos++;
  int rhs=n3ir31_expr(x,prec+1);
  int actual_rhs=n3ir31_pop(x),actual_lhs=n3ir31_pop(x);
  if(actual_lhs!=lhs||actual_rhs!=rhs)gp_fail(x->p,"GP31 type stack consistency failure");
#ifdef N3IR35_FEATURE
  if(n3ir35_active&&lhs==T_STR&&rhs==T_STR&&
    (op==I31_ADD||op==I31_EQ||op==I31_NE)){
   if(op==I31_ADD){
    int slot=n3ir35_new_buffer(x);
    n3ir31_emit(x,I35_CONCAT,T_STR,slot,0);
    lhs=T_STR;
   }else{
    n3ir31_emit(x,op==I31_EQ?I35_EQ:I35_NE,T_BOOL,0,0);
    lhs=T_BOOL;
   }
   n3ir31_push(x,lhs);
   continue;
  }
#endif
  const int anytype=lhs==N3T_ANY||rhs==N3T_ANY;
  const int extended=anytype||lhs==N3T_NUM||rhs==N3T_NUM||
   lhs==N3T_NIL||rhs==N3T_NIL||
   lhs==N3T_LIST||rhs==N3T_LIST||
   lhs==N3T_MAP||rhs==N3T_MAP||
   (lhs==T_STR&&rhs==T_STR&&op>=I31_LT&&op<=I31_GE);
  if(extended){
   const int comparison=op>=I31_LT&&op<=I31_NE;
   int valid=op==I31_EQ||op==I31_NE;
   if(!valid && anytype)valid=1; /* General checks dynamic operands. */
   if(!valid&&lhs==T_STR&&rhs==T_STR)
    valid=op==I31_ADD||(op>=I31_LT&&op<=I31_GE);
   if(!valid&&n3ir38_numeric(lhs)&&n3ir38_numeric(rhs))valid=1;
   if(!valid)gp_fail(x->p,"incompatible operands for dynamic operation");
   const int output=comparison?T_BOOL:
    anytype?N3T_ANY:
    lhs==T_STR&&rhs==T_STR?T_STR:N3T_NUM;
   n3ir31_emit(x,I38_BIN,output,op,0);
   n3ir31_push(x,output);lhs=output;continue;
  }
  if(op==I31_EQ||op==I31_NE){
   if(lhs!=rhs)gp_fail(x->p,"GP31 equality operands must have same type");
#ifdef N3IR35_FEATURE
   if(n3ir35_active&&lhs==T_STR)
    gp_fail(x->p,"GP35 string equality requires a future content-aware operation");
#endif
  }else if(lhs!=T_INT||rhs!=T_INT)gp_fail(x->p,"GP31 arithmetic/ordering expects integers");
  lhs=(op>=I31_LT)?T_BOOL:T_INT;
  /* GP31 canonical constant lowering: remove the terminal immediate push
     and make the constant an operand on the shared typed IR instruction.
     Both C11 and PE backends consume these same specialized operations. */
  int specialized=0,comparison=0;
  int64_t immediate=0;
  if(x->ir->count>0){
   N3IR31Op*last=&x->ir->ops[x->ir->count-1];
   if(last->op==I31_CONST&&last->type==T_INT&&rhs==T_INT){
    immediate=last->value;
    if(op==I31_MOD&&immediate>0)specialized=I31_MODC;
    else if(op==I31_ADD)specialized=I31_ADDC;
    else if(op==I31_SUB)specialized=I31_SUBC;
    else if(op==I31_MUL)specialized=I31_MULC;
    else if(op>=I31_LT&&op<=I31_NE&&actual_lhs==T_INT){
     specialized=I31_CMPC;comparison=op;
    }
   }
  }
  if(specialized){
   x->ir->count--;
   n3ir31_emit(x,specialized,lhs,comparison,immediate);
  }else n3ir31_emit(x,op,lhs,0,0);
  n3ir31_push(x,lhs);
 }
}
static void n3ir31_statement(N3IR31Parser*x);
static void n3ir31_body(N3IR31Parser*x){
 if(++x->nesting>64)gp_fail(x->p,"typed IR nesting too deep");
 int scope_first=x->ir->vars;
 gp_expect(x->p,"{");
 while(!gp_is(x->p,"}")&&x->p->ts[x->p->pos].kind!=GP_END){
  if(x->p->agent_declared)n3ir31_emit(x,I85_TICK,0,0,0);
  n3ir31_statement(x);
 }
 gp_expect(x->p,"}");
 for(int i=scope_first;i<x->ir->vars;i++){
  x->active[i]=0;
  n3ir31_emit(x,I39_CLEAR,0,i,0);
 }
 x->nesting--;
}
static void n3ir31_statement(N3IR31Parser*x){
 GPParser*p=x->p;
 N3IR31*m=x->ir;
 if(gp_is(p,"{")){n3ir31_body(x);return;}
 if(gp_take(p,"break")){
  if(!x->loop_depth)gp_fail(p,"break outside loop");
  gp_expect(p,";");
  if(m->depth)gp_fail(p,"break with nonempty expression stack");
  for(int i=x->loop_scope_floor[x->loop_depth-1];i<m->vars;i++)
   n3ir31_emit(x,I39_CLEAR,0,i,0);
  n3ir31_emit(x,I31_JUMP,0,x->loop_break[x->loop_depth-1],0);return;
 }
 if(gp_take(p,"continue")){
  if(!x->loop_depth)gp_fail(p,"continue outside loop");
  gp_expect(p,";");
  if(m->depth)gp_fail(p,"continue with nonempty expression stack");
  for(int i=x->loop_scope_floor[x->loop_depth-1];i<m->vars;i++)
   n3ir31_emit(x,I39_CLEAR,0,i,0);
  n3ir31_emit(x,I31_JUMP,0,x->loop_continue[x->loop_depth-1],0);return;
 }
#ifdef N3IR35_FEATURE
 /* Native tagged General file calls use dynamic WinAPI builtins even
  * for literal filenames. The GP35 fixed-file statement shortcut stays
  * available only in non-tagged legacy pipelines.
  */
 if(n3ir35_active&&!n3ir45_tagged_frontend&&
    ((gp_is(p,"write_text")&&!n3ir37_shadowed(x,"write_text"))||
     (gp_is(p,"append_text")&&!n3ir37_shadowed(x,"append_text")))&&
    !strcmp(p->ts[p->pos+1].s,"(")&&
    p->ts[p->pos+2].kind==GP_STRING){
  int append=gp_take(p,"append_text");
  if(!append)gp_expect(p,"write_text");
  gp_expect(p,"(");int file=n3ir35_file_literal(x);gp_expect(p,",");
  int t=n3ir31_expr(x,1);gp_expect(p,")");gp_expect(p,";");
  if(t!=T_STR||n3ir31_pop(x)!=T_STR)
   gp_fail(p,"GP35 write_text/append_text requires str");
  n3ir31_emit(x,append?I35_APPEND_TEXT:I35_WRITE_TEXT,0,file,0);
  return;
 }
#endif
#ifdef N3IR34_FEATURE
 if(n3ir34_active&&!n3ir37_shadowed(x,"state_save")&&gp_take(p,"state_save")){
  n3ir34_file(x);gp_expect(p,",");
  int t=n3ir31_expr(x,1);gp_expect(p,")");gp_expect(p,";");
  if(t!=T_INT||n3ir31_pop(x)!=T_INT)
   gp_fail(p,"GP34 state_save requires an integer expression");
  n3ir31_emit(x,I31_STATE_SAVE,0,0,0);return;
 }
#endif
 if(gp_is(p,"var")||gp_is(p,"let")){
  int mutable=gp_take(p,"var");
  if(!mutable)gp_expect(p,"let");
  if(p->ts[p->pos].kind!=GP_IDENT)gp_fail(p,"GP31 variable name expected");
  char name[64];gp_copy_checked(p,name,sizeof(name),p->ts[p->pos++].s);
  if(m->vars>=64)gp_fail(p,"typed local slot limit");
  for(int k=0;k<m->vars;k++)if(x->active[k]&&
     x->owner_depth[k]==x->nesting&&!strcmp(m->local[k].name,name))
    gp_fail(p,"duplicate variable in lexical scope");
  int type=T_BAD;
  if(gp_take(p,":"))type=n3ir31_type(p);
  gp_expect(p,"=");
  int value=n3ir31_expr(x,1);gp_expect(p,";");
  /* maturita2 B: an unannotated mutable nil initializer is the
   * dynamic placeholder pattern (General reassigns it freely; the
   * for-pair sugar desugars to var __k=nil then __k=keys(s)/s and
   * var a=nil then a=index/key). Inferring nil made every such
   * assignment a typed mismatch on PE64 while General ran it.
   * An explicit :nil annotation keeps the nil type. */
  if(type==T_BAD)type=(mutable&&value==N3T_NIL)?N3T_ANY:value;
  if(!n3ir38_accepts_expr(x,type,value)||n3ir31_pop(x)!=value)
   gp_fail(p,"typed variable initialization type mismatch");
  int idx=m->vars++;
  strcpy(m->local[idx].name,name);m->local[idx].type=type;m->local[idx].mutable=mutable;
  /* Preserve booleans assigned to any; GP32 SETCONST otherwise drops the
   * source type and a tagged backend would silently turn true into 1. */
  if(type==N3T_ANY&&m->count>0){
   N3IR31Op*last=&m->ops[m->count-1];
   if(last->op==I31_CONST&&last->type==T_BOOL)last->op=I38_BOOL_CONST;
  }
  x->active[idx]=1;x->owner_depth[idx]=(unsigned char)x->nesting;
  n3ir31_emit(x,I31_SET,0,idx,0);return;
 }
 if(gp_take(p,"while")){
  int start=n3ir31_label(x),end=n3ir31_label(x);
  n3ir31_mark(x,start);
  if(p->agent_declared)n3ir31_emit(x,I85_TICK,0,0,0);
  gp_expect(p,"(");int type=n3ir31_expr(x,1);gp_expect(p,")");
  if((type!=T_BOOL&&type!=N3T_ANY)||n3ir31_pop(x)!=type)
   gp_fail(p,"while expects boolean condition");
  n3ir31_emit(x,I31_JZERO,0,end,0);
  if(x->loop_depth>=64)gp_fail(p,"loop nesting limit");
  int d=x->loop_depth++;
  x->loop_break[d]=end;x->loop_continue[d]=start;
  x->loop_scope_floor[d]=m->vars;
  n3ir31_body(x);
  x->loop_depth--;
  if(m->depth)gp_fail(p,"typed while stack not empty");
  n3ir31_emit(x,I31_JUMP,0,start,0);
  n3ir31_mark(x,end);return;
 }
 if(gp_take(p,"if")){
  int alternative=n3ir31_label(x),end=n3ir31_label(x);
  gp_expect(p,"(");int t=n3ir31_expr(x,1);gp_expect(p,")");
  if((t!=T_BOOL&&t!=N3T_ANY)||n3ir31_pop(x)!=t)
   gp_fail(p,"if requires boolean condition");
  n3ir31_emit(x,I31_JZERO,0,alternative,0);
  n3ir31_body(x);
  n3ir31_emit(x,I31_JUMP,0,end,0);
  n3ir31_mark(x,alternative);
  if(gp_take(p,"else")){
   if(gp_is(p,"if"))n3ir31_statement(x);
   else n3ir31_body(x);
  }
  n3ir31_mark(x,end);return;
 }
 if(!n3ir37_shadowed(x,"print")&&gp_take(p,"print")){
  gp_expect(p,"(");
  if(gp_take(p,")")){
   gp_expect(p,";");
   n3ir31_emit(x,I38_BUILTIN,N3T_NIL,N3B_PRINT,0);
   n3ir31_push(x,N3T_NIL);
   (void)n3ir31_pop(x);n3ir31_emit(x,I38_DROP,0,0,0);
   return;
  }
  int t=n3ir31_expr(x,1);
  if(gp_take(p,",")){
   int types[GP_MAXARGS]={0},argc=1;types[0]=t;
   do{
    if(argc>=GP_MAXARGS)gp_fail(p,"too many print arguments");
    types[argc++]=n3ir31_expr(x,1);
   }while(gp_take(p,","));
   gp_expect(p,")");gp_expect(p,";");
   n3ir40_builtin_validate(p,N3B_PRINT,argc,types);
   for(int j=argc-1;j>=0;j--)
    if(n3ir31_pop(x)!=types[j])gp_fail(p,"print stack mismatch");
   n3ir31_emit(x,I38_BUILTIN,N3T_NIL,N3B_PRINT,argc);
   n3ir31_push(x,N3T_NIL);
   (void)n3ir31_pop(x);n3ir31_emit(x,I38_DROP,0,0,0);
   return;
  }
  gp_expect(p,")");gp_expect(p,";");
#ifdef N3IR35_FEATURE
  if(n3ir35_active&&t==T_STR){
   if(n3ir31_pop(x)!=T_STR)gp_fail(p,"GP35 print stack mismatch");
   n3ir31_emit(x,I35_PRINT_TEXT,0,0,0);return;
  }
#endif
  if(t==T_BOOL){
   if(n3ir31_pop(x)!=T_BOOL)gp_fail(p,"bool print stack mismatch");
   int fallback=n3ir31_label(x),done=n3ir31_label(x);
   n3ir31_emit(x,I31_JZERO,0,fallback,0);
   n3ir31_emit(x,I35_LITERAL,T_STR,n3ir37_bool_literal(x,1),0);
   n3ir31_push(x,T_STR);(void)n3ir31_pop(x);
   n3ir31_emit(x,I35_PRINT_TEXT,0,0,0);
   n3ir31_emit(x,I31_JUMP,0,done,0);
   n3ir31_mark(x,fallback);
   n3ir31_emit(x,I35_LITERAL,T_STR,n3ir37_bool_literal(x,0),0);
   n3ir31_push(x,T_STR);(void)n3ir31_pop(x);
   n3ir31_emit(x,I35_PRINT_TEXT,0,0,0);
   n3ir31_mark(x,done);return;
  }
  if(n3ir31_pop(x)!=t)gp_fail(p,"print stack mismatch");
  if(t==T_INT)n3ir31_emit(x,I31_PRINT,0,0,0);
  else n3ir31_emit(x,I38_PRINT,0,0,0);
  return;
 }
 if(gp_take(p,"return")){
#ifdef N3IR36_FEATURE
  int expected=n3ir36_active?x->mod->return_types[x->function_index]:T_INT;
#else
  int expected=T_INT;
#endif
  if(gp_take(p,";")){
   if(expected!=N3T_ANY&&expected!=N3T_NIL)
    gp_fail(p,"empty return requires any or nil result");
   n3ir31_emit(x,I38_NIL_CONST,N3T_NIL,0,0);
   n3ir31_emit(x,I31_RETURN,0,0,0);m->returns++;return;
  }
  int t=n3ir31_expr(x,1);gp_expect(p,";");
  if(!n3ir38_accepts_expr(x,expected,t)||n3ir31_pop(x)!=t)
   gp_fail(p,"typed function return type mismatch");
  n3ir31_emit(x,I31_RETURN,0,0,0);m->returns++;return;
 }
 /* General accepts effectful function-call expressions as statements.
  * Keep the call and consume its result in an internal local slot.
  * This avoids introducing a new PE opcode or incorrectly dropping effects.
  */
 if(p->ts[p->pos].kind==GP_IDENT &&
    !strcmp(p->ts[p->pos+1].s,"(")){
  int type=n3ir31_expr(x,1);gp_expect(p,";");
  if(n3ir31_pop(x)!=type)gp_fail(p,"effect expression stack mismatch");
  int slot=n3ir37_hidden_slot(x,type);
  n3ir31_emit(x,I31_SET,0,slot,0);return;
 }
 if(p->ts[p->pos].kind==GP_IDENT&&
    !strcmp(p->ts[p->pos+1].s,".")&&
    p->ts[p->pos+2].kind==GP_IDENT&&
    !strcmp(p->ts[p->pos+3].s,"=")){
  char name[64],field[64];
  gp_copy_checked(p,name,sizeof(name),p->ts[p->pos].s);
  gp_copy_checked(p,field,sizeof(field),p->ts[p->pos+2].s);
  int v=n3ir31_find(x,name);
  if(v<0)gp_fail(p,"field assignment to unknown variable");
  int owner=m->local[v].type;
  int expected=n3ir39_field_type(x,owner,field);
  p->pos+=4;
  n3ir31_emit(x,I31_LOCAL,owner,v,0);
  n3ir31_push(x,owner);
  int got=n3ir31_expr(x,1);gp_expect(p,";");
  if(!n3ir38_accepts_expr(x,expected,got))
   gp_fail(p,"record field assignment type mismatch");
  (void)n3ir31_pop(x);(void)n3ir31_pop(x);
  n3ir31_emit(x,I39_RECORD_SET,0,n3ir39_field_id(x,field),0);
  return;
 }
 if(p->ts[p->pos].kind==GP_IDENT&&
    !strcmp(p->ts[p->pos+1].s,"=")){
  const char*name=p->ts[p->pos].s;int v=n3ir31_find(x,name);
  if(v<0)gp_fail(p,"unknown or out-of-scope assignment target");
  if(!m->local[v].mutable)gp_fail(p,"GP31 cannot reassign let");
  p->pos++;gp_expect(p,"=");
  int t=n3ir31_expr(x,1);gp_expect(p,";");
  if(!n3ir38_accepts_expr(x,m->local[v].type,t)||n3ir31_pop(x)!=t)
   gp_fail(p,"typed assignment type mismatch");
  if(m->local[v].type==N3T_ANY&&m->count>0){
   N3IR31Op*last=&m->ops[m->count-1];
   if(last->op==I31_CONST&&last->type==T_BOOL)last->op=I38_BOOL_CONST;
  }
  n3ir31_emit(x,I31_SET,0,v,0);return;
 }
 /* General allows any expression as a statement, not only calls. Evaluate
  * its effects and discard the result without retaining a temporary root. */
 int value=n3ir31_expr(x,1);
 gp_expect(p,";");
 if(n3ir31_pop(x)!=value)gp_fail(p,"expression statement stack mismatch");
 n3ir31_emit(x,I38_DROP,0,0,0);
}
static int n3ir31_parse(GPParser*p,N3IR31Module*m){
 if(p->nt>GP_MAXTYPE)gp_fail(p,"record type limit");
 m->record_count=p->nt;
 if(p->nt)memcpy(m->record_defs,p->types,(size_t)p->nt*sizeof(GPType));
 m->graph_count=p->ng;m->graph_parser=p;
 if(p->nf<1||p->nf>N3IR31_MAX_FUNCTIONS)
  gp_fail(p,"unified typed IR requires 1..1024 functions");
 m->count=p->nf;m->main_index=-1;
 for(int i=0;i<p->nf;i++){
  const GPFunc*def=&p->funcs[i];
  if(def->nargs>GP_MAXARGS)gp_fail(p,"unified tagged IR exceeds 24 parameters");
#ifdef N3IR36_FEATURE
  int ret=n3ir36_active?n3ir39_type(p,def->ret):T_INT;
  if((n3ir36_active&&ret==T_BAD)||(!n3ir36_active&&strcmp(def->ret,"int")))
   gp_fail(p,"unsupported function result type");
  m->return_types[i]=ret;
#else
  if(strcmp(def->ret,"int"))gp_fail(p,"GP31 accepts int returns only");
#endif
  if(!strcmp(def->name,"main")){
   if(m->main_index>=0||def->nargs)
    gp_fail(p,"GP31 main must be unique with zero parameters");
#ifdef N3IR36_FEATURE
   if(n3ir36_active&&m->return_types[i]!=T_INT&&
      m->return_types[i]!=N3T_NUM&&m->return_types[i]!=N3T_NIL&&
      m->return_types[i]!=N3T_ANY)
    gp_fail(p,"main must return int/num/nil/any");
#endif
   m->main_index=i;
  }
  strcpy(m->names[i],def->name);m->argc[i]=def->nargs;
  N3IR31*body=&m->functions[i];
  strcpy(body->function_name,def->name);body->nargs=def->nargs;
  for(int j=0;j<def->nargs;j++){
   int ty=n3ir39_type(p,def->types[j]);
   if(ty==T_BAD)gp_fail(p,"GP31 IR accepts only supported typed arguments");
   body->local[j].type=ty;body->local[j].mutable=0;
   strcpy(body->local[j].name,def->params[j]);
   m->arg_types[i][j]=ty;
  }
  body->vars=def->nargs;
 }
 if(m->main_index<0)gp_fail(p,"missing main function");
 for(int i=0;i<m->count;i++){
  N3IR31*body=&m->functions[i];
  N3IR31Parser x={0};
  x.p=p;x.ir=body;x.mod=m;x.function_index=i;
  for(int h=0;h<128;h++)x.hidden_cache[h]=-1;
  for(int a=0;a<body->nargs;a++){
   x.active[a]=1;x.owner_depth[a]=0;
  }
  n3ir31_mark(&x,n3ir31_label(&x));
  if(p->funcs[i].is_native_decl)
   gp_fail(p,"native fn declarations are General-only (M14 capability pack): not available on PE64 IR79");
  p->pos=p->funcs[i].body;
  n3ir31_body(&x);
  if(body->depth)gp_fail(p,"function exits with nonempty evaluation stack");
  if(!body->returns){
   int ret=m->return_types[i];
   if(ret!=N3T_NIL&&ret!=N3T_ANY)
    gp_fail(p,"non-nil function requires explicit return");
   n3ir31_emit(&x,I38_NIL_CONST,N3T_NIL,0,0);
   n3ir31_emit(&x,I31_RETURN,0,0,0);body->returns++;
  }
 }
 return 1;
}
static const char*n3ir31_name(int op){
 static const char*names[]={"invalid","block","const","load","store","neg","not",
 "add","sub","mul","div","mod","lt","le","gt","ge","eq","ne","jump","jzero","print","return",
 "mod-imm","add-imm","sub-imm","mul-imm","cmp-imm","call",
 "set-constant","copy-local","add-local-imm","sub-local-imm","mul-local-imm","mod-local-imm",
 "state-load","state-save",
 "string-literal","read-stdin","read-text","write-text","append-text",
 "print-text","string-length","concat-text","string-equals","string-not-equals",
 "num-constant","nil-constant","builtin","drop","print-dynamic",
 "index-dynamic","binary-dynamic","unary-dynamic","bool-constant",
 "record-new","record-get","record-set","root-clear","graph-call",
 "agent-tick"};
 return op>0&&op<=I85_TICK?names[op]:"invalid";
}
static void n3ir31_json(const N3IR31Module*m,FILE*out){
 fprintf(out,"{\"schema\":\"N3TIR-body-v2\",\"scope\":\"int-bool-multifunction\","
  "\"functions\":[");
 for(int j=0;j<m->count;j++){
  const N3IR31*body=&m->functions[j];
  if(j)fputc(',',out);
  fprintf(out,"{\"name\":\"%s\",\"argc\":%d,\"basic_blocks\":%d,"
   "\"variables\":%d,\"instructions\":[",m->names[j],m->argc[j],
   body->labels,body->vars);
  for(int i=0;i<body->count;i++){
   const N3IR31Op*op=&body->ops[i];
   if(i)fputc(',',out);
   fprintf(out,"{\"op\":\"%s\",\"type\":\"%s\",\"arg\":%d,\"imm\":%" PRId64 "}",
    n3ir31_name(op->op),op->type==T_BOOL?"bool":op->type==T_INT?"int":
#ifdef N3IR35_FEATURE
    op->type==T_STR?"str":
#endif
    "none",
    op->arg,op->value);
  }
  fputs("]}",out);
 }
 fputs("]}\n",out);
}
#endif
