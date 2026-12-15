/* N3TIR47 opt-in tagged PE64. General typed IR emits direct x64:
 * scalars plus managed strings/lists/maps/nominal records.
 * Explicit conservative transitive GC follows all container contents.
 * This is not full General and is not a hardened PE release. */
#ifndef NOD3_IR43_TAGGED_EMIT_H
#define NOD3_IR43_TAGGED_EMIT_H
#include "nod3_ir44_gc.h"
#include "nod3_ir43_tagged_core.h"
#include "nod3_ir45_list.h"
#include "nod3_ir51_hash_map.h"
#include "nod3_ir52_map_enumeration.h"
#include "nod3_ir53_collection_print.h"
#include "nod3_ir54_native_range.h"
#include "nod3_ir47_record.h"
#include "nod3_ir57_gc_index.h"
#include "nod3_ir45_gc.h"
#include "nod3_ir59_auto_gc.h"
#include "nod3_ir59_safepoint_verify.h"
#include "nod3_ir60_native_math.h"
#include "nod3_ir61_native_strings.h"
#include "nod3_ir62_native_split_join.h"
#include "nod3_ir63_native_str.h"
#include "nod3_ir64_native_file_io.h"
#include "nod3_ir65_try_file_io.h"
#include "nod3_ir66_try_parse_int.h"
#include "nod3_ir67_native_stdin.h"
#include "nod3_ir68_native_env.h"
#include "nod3_ir69_native_args.h"
#include "nod3_ir70_native_lock.h"
#include "nod3_ir71_native_atomic.h"
#include "nod3_ir72_native_multi_print.h"
#include "nod3_ir73_native_graph.h"
#include "nod3_ir82_system.h"
#include "nod3_ir83_network.h"
#include "nod3_ir84_bytes.h"
#include "nod3_ir85_agent.h"
#include "nod3_ir86_native_json.h"
#include "nod3_ir87_native_hash.h"
#include "nod3_ir88_native_pack.h"
#include "nod3_ir89_native_json_write.h"
#include "nod3_ir90_native_thread.h"
#include "nod3_ir91_native_csv.h"

static int n43_supported_value_type(int t){
 return t==T_INT||t==T_BOOL||t==T_STR||t==N3T_NUM||
        t==N3T_NIL||t==N3T_ANY||t==N3T_LIST||t==N3T_MAP||t==N3T_FN||
        (t>=N3T_RECORD_BASE&&t<N3T_RECORD_BASE+GP_MAXTYPE);
}
static int n43_validate(const N3IR31Module*m,char*error,size_t capacity){
 if(m->graph_parser&&m->graph_parser->agent_declared&&
    !(n3ir59_auto_gc_active&&n3ir76_combined_active&&
      !n3ir80_unicode_active)){
  snprintf(error,capacity,
   "intent agent budgets/audit are enforced by PE64 IR79 only; "
   "this profile refused (no silent downgrade)");
  return 0;
 }
 if(n3ir80_unicode_active){
  /* Experimental IR80 still rejects the M9 ANSI system builtins
   * and the M10 network builtins (declared limit); IR79 (Fronte C)
   * combines WinAPI-W file paths with both, keeping the system
   * surface ASCII-validated. Capability root checks stay. */
  for(int fn=0;fn<m->count;fn++)
   for(int i=0;i<m->functions[fn].count;i++){
    const N3IR31Op o=m->functions[fn].ops[i];
    if(o.op==I38_BUILTIN&&((o.arg>=N3B_TRY_LIST_DIR&&
       o.arg<=N3B_TRY_TCP_CLOSE)||o.arg==N3B_TRY_TCP_LISTEN||
       o.arg==N3B_TRY_TCP_ACCEPT)){
     snprintf(error,capacity,
      "native IR80: system/network builtin %s unsupported (use IR79)",
      n3ir38_builtin_name(o.arg));return 0;
    }
   }
 }
 if(m->graph_count&&!n73_validate_graphs(m,error,capacity))
  return 0;
 /* Thread + sqlite/array packs coexist by main-thread
  * confinement, same as General: the pack blob state is only ever
  * touched from the main thread because every pack builtin is
  * guarded below (thread_unsafe_builtin inside a worker).
  * native/https/graphics are already refused by name on PE64. */
 if(m->text_files||m->record_count>GP_MAXTYPE||
    m->text_literals+N43_PRIVATE_LITERALS+2*m->record_count+
     n65_literal_budget(m)+
     (m->graph_count?n73_graph_node_slot(m,m->graph_count-1,
       m->graph_parser->graphs[m->graph_count-1].mod->node_count+1)-
       (m->text_literals+N43_PRIVATE_LITERALS+2*m->record_count+
        n65_literal_budget(m))+1:0)+
     n82_cap_roots(m,0)+n82_cap_roots(m,1)>
       /* M13: unwind profiles (IR79/IR80) get the full 2048-slot pool
        * regardless of feature tier; legacy tagged keeps its tiers. */
       (n3ir75_unwind_active?N35_TEXT_LITERALS:
        m->graph_count||n65_uses_b4(m)||n65_uses_m9_try(m)||
        n65_uses_network(m)||
        n82_cap_roots(m,0)||n82_cap_roots(m,1)?512:
        n65_uses_try(m)?48:32)||
    m->count<1||
    m->count>(n3ir75_unwind_active?N3IR31_MAX_FUNCTIONS:16)||
    m->main_index<0||
    /* maturita2 B: General main may return int/num/nil/any (the
     * frontend already restricts main to those); the exit-code
     * conversion in the return emitter mirrors General exactly:
     * nil -> 0, integer number 0..255 -> that code, else exit 2. */
    (m->return_types[m->main_index]!=T_INT&&
     m->return_types[m->main_index]!=N3T_NUM&&
     m->return_types[m->main_index]!=N3T_NIL&&
     m->return_types[m->main_index]!=N3T_ANY)){
  snprintf(error,capacity,
   n3ir75_unwind_active?
   "native-unwind: 1..1024 funcs, literal slots 2048; legacy GP35 fixed-file IR not supported":
   "native-tagged: 1..16 funcs, literal slots 32(default)/48(try)/512(atomic or lock or system or network); legacy GP35 fixed-file IR not supported");
  return 0;
 }
 for(int ri=0;ri<m->record_count;ri++){
  const GPType*def=&m->record_defs[ri];
  if(def->fields<1||def->fields>24){
   snprintf(error,capacity,"native record must have 1..24 fields");
   return 0;
  }
  for(int fi=0;fi<def->fields;fi++)
   if(!n43_supported_value_type(n47_rec_type(m,def->types[fi]))){
    snprintf(error,capacity,"unsupported native record field type");
    return 0;
   }
 }
 for(int fn=0;fn<m->count;fn++){
  const N3IR31*b=&m->functions[fn];
  if(m->argc[fn]>(n3ir75_unwind_active?GP_MAXARGS:4)||b->vars>64){
   snprintf(error,capacity,n3ir75_unwind_active?
    "native-unwind max 24 arguments, 64 locals":
    "native-tagged v1 max 4 arguments, 64 locals");
   return 0;
  }
  if(!n43_supported_value_type(m->return_types[fn])){
   snprintf(error,capacity,"native-tagged unsupported function result");
   return 0;
  }
  for(int j=0;j<b->vars;j++)
   if(!n43_supported_value_type(b->local[j].type)){
    snprintf(error,capacity,"native-tagged unsupported local type");return 0;
   }
  for(int j=0;j<m->argc[fn];j++)
   if(!n43_supported_value_type(m->arg_types[fn][j])){
    snprintf(error,capacity,"native-tagged unsupported parameter type");return 0;
   }
  for(int i=0;i<b->count;i++){
   const N3IR31Op o=b->ops[i];
   switch(o.op){
    case I31_LABEL:case I31_CONST:case I31_LOCAL:case I31_SET:
    case I31_SETCONST:case I31_MOVLOCAL:case I31_NEG:case I31_NOT:
    case I31_ADD:case I31_SUB:case I31_MUL:case I31_DIV:case I31_MOD:
    case I31_LT:case I31_LE:case I31_GT:case I31_GE:
    case I31_EQ:case I31_NE:case I31_CMPC:case I31_CALL:
    case I31_ADDC:case I31_SUBC:case I31_MULC:case I31_MODC:
    case I31_IADD:case I31_ISUB:case I31_IMUL:case I31_IMOD:
    case I31_JUMP:case I31_JZERO:case I31_PRINT:case I31_RETURN:
    case I35_LITERAL:case I35_PRINT_TEXT:case I35_CONCAT:
    case I35_EQ:case I35_NE:case I35_STRLEN:
    case I38_NUM_CONST:case I38_BOOL_CONST:case I38_NIL_CONST:
    case I38_BIN:case I38_UNARY:case I38_PRINT:case I38_DROP:
    case I38_INDEX:case I39_CLEAR:case I41_GRAPH:
    case I39_RECORD_NEW:case I39_RECORD_GET:case I39_RECORD_SET:
    case I85_TICK:break;
    case I38_BUILTIN:
     if(o.arg==N3B_RASTER_SHADED){
      snprintf(error,capacity,
       "internal primitive __raster_shaded is General-only "
       "(raster pack): not available on PE64 IR79");
      return 0;
     }
     if(o.arg==N3B_SORT_KEYED){
      snprintf(error,capacity,
       "internal primitive __sort_keyed is General-only "
       "(keyed sort): not available on PE64 IR79");
      return 0;
     }
     if(o.arg==N3B_STRLIST_OP){
      snprintf(error,capacity,
       "internal primitive __strlist_op is General-only "
       "(string/list ops): not available on PE64 IR79");
      return 0;
     }
     if(o.arg==N3B_TRY_POLL||o.arg==N3B_TRY_HTTPS_REQUEST||
        (o.arg>=N3B_TRY_GFX_OPEN&&o.arg<=N3B_TRY_GFX_CLIPBOARD)||
        o.arg==N3B_TRY_TCP_SEND_BYTES||
        o.arg==N3B_TRY_TCP_RECV_BYTES){
      snprintf(error,capacity,
       "builtin %s is a General-only capability pack: "
       "not available on PE64 IR79 (unsupported)",
       n3ir38_builtin_name(o.arg));
      return 0;
     }
     if(!((o.arg==N3B_PRINT&&o.value>=0&&o.value<=GP_MAXARGS)||
          (o.arg==N3B_TYPE&&o.value==1)||
          (o.arg==N3B_ASSERT&&(o.value==1||o.value==2))||
          (o.arg==N3B_LEN&&o.value==1)||
          (o.arg==N3B_GC&&o.value==0)||
          (o.arg==N3B_ARGS&&o.value==0)||
          (o.arg==N3B_READ_STDIN&&o.value==0)||
          (o.arg==N3B_ENV&&o.value==1)||
          (o.arg==N3B_MEMORY_USED&&o.value==0)||
          (o.arg==N3B_LIST&&o.value<=GP_MAXARGS)||
          (o.arg==N3B_MAP&&o.value==0)||
          (o.arg==N3B_KEYS&&o.value==1)||
          (o.arg==N3B_RANGE&&o.value==2)||
          (o.arg>=N3B_SQRT&&o.arg<=N3B_CEIL&&o.value==1)||
          (o.arg>=N3B_SIN&&o.arg<=N3B_EXP&&o.arg!=N3B_ATAN2&&o.value==1)||
          ((o.arg==N3B_ATAN2||o.arg==N3B_POW)&&o.value==2)||
          (o.arg==N3B_LOWER&&o.value==1)||
          (o.arg==N3B_CONTAINS&&o.value==2)||
          (o.arg==N3B_SLICE&&o.value==3)||
          (o.arg==N3B_STR&&o.value==1)||
          ((o.arg==N3B_READ_TEXT||o.arg==N3B_FILE_EXISTS||
             o.arg==N3B_TRY_READ_TEXT||o.arg==N3B_TRY_PARSE_INT||
             o.arg==N3B_JSON_PARSE||o.arg==N3B_JSON_WRITE||
             o.arg==N3B_UPPER)&&o.value==1)||
          ((o.arg==N3B_PARSE_INT_OR||o.arg==N3B_CSV_NEXT)&&o.value==2)||
          (o.arg==N3B_HASH&&o.value>=0&&o.value<=4)||
          ((o.arg==N3B_WRITE_TEXT||o.arg==N3B_APPEND_TEXT||
             o.arg==N3B_TRY_WRITE_TEXT||
             o.arg==N3B_TRY_CLAIM_FILE_LOCK||
             o.arg==N3B_TRY_WRITE_TEXT_ATOMIC)&&o.value==2)||
          ((o.arg==N3B_SPLIT||o.arg==N3B_JOIN)&&o.value==2)||
          ((o.arg==N3B_PUSH||o.arg==N3B_GET||o.arg==N3B_HAS)&&o.value==2)||
          (o.arg==N3B_SET&&o.value==3)||
          (o.arg==N3B_FN_NEW&&o.value==3)||
          (o.arg==N3B_FN_ID&&o.value==2)||
          (o.arg==N3B_FN_ENV&&o.value==1)||
          ((o.arg==N3B_TRY_LIST_DIR||o.arg==N3B_TRY_MKDIR||
            o.arg==N3B_TRY_REMOVE_DIR||o.arg==N3B_TRY_REMOVE_FILE||
            o.arg==N3B_TRY_STAT||o.arg==N3B_SLEEP_MS||
            o.arg==N3B_EXIT)&&o.value==1)||
          ((o.arg==N3B_TRY_RENAME||o.arg==N3B_TRY_SET_ENV||
            o.arg==N3B_TRY_RUN)&&o.value==2)||
          ((o.arg==N3B_TRY_CWD||o.arg==N3B_NOW_EPOCH||
            o.arg==N3B_MONOTONIC||o.arg==N3B_GETPID)&&o.value==0)||
          ((o.arg==N3B_TRY_TCP_CONNECT||o.arg==N3B_TRY_TCP_SEND||
            o.arg==N3B_TRY_TCP_RECV)&&o.value==3)||
          (o.arg==N3B_TRY_TCP_CLOSE&&o.value==1)||
          (o.arg==N3B_TRY_READ_BYTES&&o.value==1)||
          ((o.arg==N3B_TRY_WRITE_BYTES||o.arg==N3B_TRY_TCP_LISTEN||
            o.arg==N3B_TRY_TCP_ACCEPT)&&o.value==2)||
          (o.arg==N3B_CAP_CHECK&&(o.value==0||o.value==1))||
          (o.arg==N3B_TRY_SQLITE_AVAILABLE&&o.value==0)||
          ((o.arg==N3B_TRY_SQLITE_OPEN||o.arg==N3B_TRY_SQLITE_CLOSE||
            o.arg==N3B_TRY_ARR_SHAPE||o.arg==N3B_TRY_ARR_GET||
            o.arg==N3B_TRY_ARR_CLOSE)&&o.value==1)||
          (o.arg==N3B_TRY_ARR_STATS&&o.value==2)||
          ((o.arg==N3B_TRY_SQLITE_EXEC||o.arg==N3B_TRY_SQLITE_QUERY||
            o.arg==N3B_TRY_ARR_CREATE)&&o.value==3)||
          (o.arg==N3B_TRY_ARR_OP&&o.value==4)||
          ((o.arg==N3B_TRY_THREAD_SPAWN||o.arg==N3B_TRY_THREAD_JOIN||
            o.arg==N3B_TRY_THREAD_RECV)&&o.value==2)||
          ((o.arg==N3B_TRY_THREAD_CANCEL||o.arg==N3B_TRY_THREAD_CHANNEL||
            o.arg==N3B_TRY_THREAD_CLOSE)&&o.value==1)||
          (o.arg==N3B_TRY_THREAD_SEND&&o.value==3)||
          (o.arg==N3B_CHECK&&n43_supported_value_type((int)o.value)))){
      snprintf(error,capacity,
       "native-tagged v1 builtin %s/%lld unsupported",
       n3ir38_builtin_name(o.arg), (long long)o.value);return 0;
     }break;
    default:
     snprintf(error,capacity,"native-tagged v1 opcode %s unsupported",
       n3ir31_name(o.op));return 0;
   }
   if(o.op==I39_RECORD_NEW &&
      (o.arg<0||o.arg>=m->record_count||
       o.value!=m->record_defs[o.arg].fields)){
    snprintf(error,capacity,"invalid record constructor metadata");return 0;
   }
   if((o.op==I39_RECORD_GET||o.op==I39_RECORD_SET)&&
      (o.arg<0||o.arg>=m->field_name_count)){
    snprintf(error,capacity,"invalid record field metadata");return 0;
   }
   if(o.op==I38_BIN &&
     (o.arg<I31_ADD||o.arg>I31_NE)){
    snprintf(error,capacity,"native-tagged invalid binary operation");return 0;
   }
   if(o.op==I38_UNARY&&(o.arg!=1&&o.arg!=2)){
    snprintf(error,capacity,"native-tagged invalid unary operation");return 0;
   }
   if(o.op==I31_CALL&&(o.value<0||
       o.value>(n3ir75_unwind_active?GP_MAXARGS:4)||
       o.arg<0||o.arg>=m->count)){
    snprintf(error,capacity,"native-tagged invalid call ABI");return 0;
   }
  }
 }
 return 1;
}
static void n43_init_static_literals(Compiler*c,const N3IR31Module*m){
 static const char* const private_names[N43_PRIVATE_LITERALS]={
  "false","true","nil","num","bool","str","list","map","fn","<fn>"
 };
 c->text_enabled=1;c->state_io_enabled=1;
 c->text_literals=m->text_literals+N43_PRIVATE_LITERALS+
                  2*m->record_count;
 c->text_files=0;c->text_buffers=0;
 for(int i=0;i<m->text_literals;i++){
  c->text_literal[i].len=m->text_literal[i].len;
  memcpy(c->text_literal[i].bytes,m->text_literal[i].bytes,
         m->text_literal[i].len);
 }
 for(int i=0;i<N43_PRIVATE_LITERALS;i++){
  const int slot=n43_static_id(m,i);
  const char*name=private_names[i];
  const size_t count=strlen(name);
  c->text_literal[slot].len=(uint32_t)count;
  memcpy(c->text_literal[slot].bytes,name,count);
 }
 for(int ri=0;ri<m->record_count;ri++){
  const char*name=m->record_defs[ri].name;
  const size_t count=strlen(name);
  const int slot=n43_static_id(m,N43_PRIVATE_LITERALS+ri);
  c->text_literal[slot].len=(uint32_t)count;
  memcpy(c->text_literal[slot].bytes,name,count);
  const int display_slot=n43_static_id(m,N43_PRIVATE_LITERALS+
                                     m->record_count+ri);
  c->text_literal[display_slot].len=(uint32_t)(count+2);
  c->text_literal[display_slot].bytes[0]='<';
  memcpy(c->text_literal[display_slot].bytes+1,name,count);
  c->text_literal[display_slot].bytes[count+1]='>';
 }
 n65_register_literals(c,m);
 n73_register_literals(c,m);
 n82_register_literals(c,m);
 n82_enable_imports(c,m);
 if(n67_uses_stdin(m))c->file_try_enabled=1; /* GetLastError for pipe EOF */
 if(n68_uses_env(m)){
  c->file_try_enabled=1; /* missing vs empty environment variable */
  c->process_env_enabled=1;
 }
 if(n69_uses_args(m))c->process_args_enabled=1;
 if(n70_uses_lock(m)){
  c->native_lock_enabled=1;
  c->file_try_enabled=1;
 }
 if(n88_uses_pack(m))c->pack_enabled=1;
 if(n90_uses_thread(m))c->thread_enabled=1;
 if(n71_uses_atomic(m)){
  c->native_atomic_enabled=1;
  c->file_try_enabled=1;
 }
}
/* Convert print() with no arguments to a single newline via static
 * empty string. n35_print() always emits the terminal newline. */
static void n43_print_empty(Compiler*c){
 const unsigned char empty[]={
  0x48,0x8D,0x3D /* lea rdi,[rip+F_END] */
 };seq(c,empty,sizeof(empty));fix(c,F_END,0);
 const unsigned char nl[]={
  0x48,0xFF,0xCF,0xC6,0x07,0x0A /* write newline before F_END */
 };seq(c,nl,sizeof(nl));
 emit8(c,0xB9);u32(c,0xFFFFFFF5u);
 n35_io_frame_enter(c);
 call_import(c,F_STD);
 const unsigned char args[]={
  0x48,0x89,0xC1,
  0x48,0x8D,0x15 /* lea rdx,[rip+newline data] */
 };seq(c,args,sizeof(args));fix(c,F35_NEWLINE,0);
 const unsigned char rest[]={
  0x41,0xB8,0x01,0,0,0, /* mov r8d,1 */
  0x4C,0x8D,0x0D /* lea r9,[rip+F_COUNT] */
 };seq(c,rest,sizeof(rest));fix(c,F34_COUNT,0);
 n35_arg5_null(c);call_import(c,F_WRITE);
 n35_test_ok(c);n35_io_frame_leave(c);
}
static void n43_emit_call_with_patch(Compiler*c,size_t*at){
 emit8(c,0xE8);*at=c->n;u32(c,0);
}
static void n43_emit_builtin(Compiler*c,const N3IR31Module*m,N3IR31Op o,
 size_t*formatter_calls,int*formatter_count,
 size_t*args_calls,int*args_count,
 size_t*pack_calls,int*pack_count,
 size_t*alloc_calls,int*alloc_count,
 size_t*thread_calls,int*thread_count,
 size_t*dispatch_calls,int*dispatch_count,
 size_t*worker_calls,int*worker_count){
 switch(o.arg){
 case N3B_FN_NEW:{
  /* Stack: id, arity, env(list). Fn object = list segment layout
   * [used=3][next=nil][id,arity,env], header list+fn flags. */
  n48_alloc_list_segment(c);
  emit8(c,0x49);emit8(c,0xBA);u64(c,N43_FN_FLAG);
  {const unsigned char kind[]={0x4D,0x09,0x54,0x24,0xF8};
   seq(c,kind,sizeof(kind));} /* or [r12-8],r10 */
  {const unsigned char length[]={0x49,0xC7,0x04,0x24,3,0,0,0};
   seq(c,length,sizeof(length));} /* used=3 */
  {const unsigned char total[]={0x49,0xC7,0x84,0x24};
   seq(c,total,sizeof(total));u32(c,N48_LIST_TOTAL_OFFSET);u32(c,3);}
  emit8(c,0x49);emit8(c,0xBA);u64(c,N43_NIL);
  {const unsigned char next[]={0x4D,0x89,0x54,0x24,0x08};
   seq(c,next,sizeof(next));} /* next=nil */
  emit8(c,0x58); /* env */
  {const unsigned char cell[]={0x49,0x89,0x44,0x24,0x20};
   seq(c,cell,sizeof(cell));}
  emit8(c,0x58); /* arity */
  {const unsigned char cell[]={0x49,0x89,0x44,0x24,0x18};
   seq(c,cell,sizeof(cell));}
  emit8(c,0x58); /* id */
  {const unsigned char cell[]={0x49,0x89,0x44,0x24,0x10};
   seq(c,cell,sizeof(cell));}
  {const unsigned char result[]={0x4C,0x89,0xE0};
   seq(c,result,sizeof(result));}
  n43_or_tag(c,N43_FN);emit8(c,0x50);break;
 }
 case N3B_FN_ID:{
  /* Stack: f, argc(number). Returns id number; runtime error exit 2
   * on non-fn or arity mismatch, matching General messages/exit. */
  emit8(c,0x58); /* argc */
  {const unsigned char save[]={0x48,0x89,0xC3};seq(c,save,sizeof(save));}
  emit8(c,0x58); /* f */
  n43_checked_tag(c,0x7fff);
  emit8(c,0x49);emit8(c,0xBA);u64(c,N43_LO48);
  {const unsigned char mask[]={0x4C,0x21,0xD0};seq(c,mask,sizeof(mask));}
  {const unsigned char arity[]={0x48,0x8B,0x48,0x18,
                                0x48,0x39,0xD9}; /* mov rcx,[rax+24]; cmp rcx,rbx */
   seq(c,arity,sizeof(arity));}
  failure(c,0x85); /* jne: arity mismatch */
  {const unsigned char id[]={0x48,0x8B,0x40,0x10};seq(c,id,sizeof(id));}
  /* Negative id = top-level reference: decode -id-1 for dispatch. */
  {const unsigned char tst[]={0x48,0x85,0xC0};seq(c,tst,sizeof(tst));}
  {size_t nonneg=jcc(c,0x89);
   const unsigned char dec[]={0x66,0x48,0x0F,0x6E,0xC0, /* movq xmm0,rax */
    0xF2,0x48,0x0F,0x2C,0xC8, /* cvttsd2si rcx,xmm0 */
    0x48,0xF7,0xD9,           /* neg rcx */
    0x48,0xFF,0xC9,           /* dec rcx */
    0xF2,0x48,0x0F,0x2A,0xC1, /* cvtsi2sd xmm0,rcx */
    0x66,0x48,0x0F,0x7E,0xC0};/* movq rax,xmm0 */
   seq(c,dec,sizeof(dec));rel(c,nonneg,c->n);}
  emit8(c,0x50);break;
 }
 case N3B_FN_ENV:{
  emit8(c,0x58);
  n43_checked_tag(c,0x7fff);
  emit8(c,0x49);emit8(c,0xBA);u64(c,N43_LO48);
  {const unsigned char mask[]={0x4C,0x21,0xD0};seq(c,mask,sizeof(mask));}
  {const unsigned char env[]={0x48,0x8B,0x40,0x20};seq(c,env,sizeof(env));}
  emit8(c,0x50);break;
 }
 case N3B_CHECK:{
  emit8(c,0x58);
  n43_checked_value(c,(int)o.value);
  emit8(c,0x50);break;
 }
 case N3B_LIST:n45_new_list(c,(int)o.value);break;
 case N3B_MAP:n46_new_map(c);break;
 case N3B_PUSH:n45_list_push(c);break;
 case N3B_GET:n46_dispatch_get(c);break;
 case N3B_SET:n46_dispatch_set(c);break;
 case N3B_HAS:n46_map_has(c);break;
 case N3B_KEYS:n52_map_enumerate(c);break;
 case N3B_RANGE:n54_range(c);break;
 case N3B_SQRT:case N3B_ABS:case N3B_FLOOR:case N3B_CEIL:
 case N3B_SIN:case N3B_COS:case N3B_TAN:case N3B_ASIN:case N3B_ACOS:
 case N3B_ATAN:case N3B_ATAN2:case N3B_SINH:case N3B_COSH:
 case N3B_TANH:case N3B_LOG:case N3B_LOG10:case N3B_EXP:case N3B_POW:
  n60_emit_math(c,o.arg);break;
 case N3B_LOWER:n61_emit_lower(c);break;
 case N3B_CONTAINS:n61_emit_contains(c);break;
 case N3B_SLICE:n61_emit_slice(c);break;
 case N3B_SPLIT:n62_emit_split(c);break;
 case N3B_JOIN:n62_emit_join(c);break;
 case N3B_READ_TEXT:n64_emit_read(c);break;
 case N3B_WRITE_TEXT:n64_emit_write(c,0);break;
 case N3B_APPEND_TEXT:n64_emit_write(c,1);break;
 case N3B_FILE_EXISTS:n64_emit_exists(c);break;
 case N3B_TRY_READ_TEXT:n65_emit_try_read(c,m);break;
 case N3B_TRY_WRITE_TEXT:n65_emit_try_write(c,m);break;
 case N3B_TRY_PARSE_INT:n66_emit_try_parse_int(c,m);break;
 case N3B_JSON_PARSE:n86_emit_json_parse(c,m);break;
 case N3B_JSON_WRITE:{
  if(*formatter_count>=N43_PATCH_CAP){bad(c,"native formatter call capacity");break;}
  size_t at=0;n89_emit_json_write(c,m,&at);
  formatter_calls[(*formatter_count)++]=at;break;
 }
 case N3B_UPPER:n61_emit_upper(c);break;
 case N3B_PARSE_INT_OR:n66_emit_parse_int_or(c);break;
 case N3B_CSV_NEXT:n91_emit_csv_next(c,m);break;
 case N3B_HASH:n87_emit_hash(c,m,(int)o.value);break;
 case N3B_READ_STDIN:n67_emit_stdin(c);break;
 case N3B_ENV:n68_emit_env(c);break;
 case N3B_ARGS:n69_emit_args(c,args_calls,args_count);break;
 case N3B_TRY_CLAIM_FILE_LOCK:n70_emit_lock(c,m);break;
 case N3B_TRY_WRITE_TEXT_ATOMIC:n71_emit_atomic(c,m);break;
 case N3B_CAP_CHECK:n82_emit_cap_check(c,m,(int)o.value);break;
 case N3B_TRY_LIST_DIR:n82_emit_try_list_dir(c,m);break;
 case N3B_TRY_MKDIR:n82_emit_try_mkdir(c,m);break;
 case N3B_TRY_REMOVE_DIR:n82_emit_try_remove_dir(c,m);break;
 case N3B_TRY_REMOVE_FILE:n82_emit_try_remove_file(c,m);break;
 case N3B_TRY_RENAME:n82_emit_try_rename(c,m);break;
 case N3B_TRY_STAT:n82_emit_try_stat(c,m);break;
 case N3B_TRY_SET_ENV:n82_emit_try_set_env(c,m);break;
 case N3B_TRY_CWD:n82_emit_try_cwd(c,m);break;
 case N3B_NOW_EPOCH:n82_emit_now_epoch(c);break;
 case N3B_MONOTONIC:n82_emit_monotonic(c);break;
 case N3B_SLEEP_MS:n82_emit_sleep_ms(c);break;
 case N3B_GETPID:n82_emit_getpid(c);break;
 case N3B_TRY_RUN:n82_emit_try_run(c,m);break;
 case N3B_EXIT:n82_emit_exit(c);break;
 case N3B_TRY_TCP_CONNECT:n83_emit_try_tcp_connect(c,m);break;
 case N3B_TRY_TCP_SEND:n83_emit_try_tcp_send(c,m);break;
 case N3B_TRY_TCP_RECV:n83_emit_try_tcp_recv(c,m);break;
 case N3B_TRY_TCP_CLOSE:n83_emit_try_tcp_close(c,m);break;
 case N3B_TRY_READ_BYTES:n84_emit_try_read_bytes(c,m);break;
 case N3B_TRY_WRITE_BYTES:n84_emit_try_write_bytes(c,m);break;
 case N3B_TRY_TCP_LISTEN:n83_emit_try_tcp_listen(c,m);break;
 case N3B_TRY_TCP_ACCEPT:n83_emit_try_tcp_accept(c,m);break;
 case N3B_STR:{
  if(*formatter_count>=N43_PATCH_CAP){bad(c,"native formatter call capacity");break;}
  size_t at=0;n63_emit_str(c,m,&at);
  formatter_calls[(*formatter_count)++]=at;break;
 }
 case N3B_PRINT:
  if(o.value>=1){
   n85_charge_print_args(c,m,(int)o.value,formatter_calls,
                         formatter_count);
   /* Single-arg included: exact %.15g via the multi-arg path, which
    * drops the arguments and pushes nil. */
   n72_print_multi(c,m,(int)o.value,formatter_calls,formatter_count);
   break;
  }
  n85_charge_print_empty(c);
  n43_print_empty(c);
  n43_emit_u64(c,N43_NIL);emit8(c,0x50);break;
 case N3B_TYPE:
  emit8(c,0x58);n43_type_name(c,m);emit8(c,0x50);break;
 case N3B_ASSERT:
  if(o.value==2){n72_assert_with_message(c);break;}
  emit8(c,0x58);n43_checked_boolean(c);
  {const unsigned char yes[]={0xA8,0x01};seq(c,yes,sizeof(yes));}
  failure(c,0x84);
  n43_emit_u64(c,N43_NIL);emit8(c,0x50);break;
 case N3B_MEMORY_USED:{
  const unsigned char read[]={0x48,0x8B,0x05};
  seq(c,read,sizeof(read));fix(c,F36_USED,0);
  const unsigned char tofloat[]={
   0xF2,0x48,0x0F,0x2A,0xC0,
   0x66,0x48,0x0F,0x7E,0xC0
  };seq(c,tofloat,sizeof(tofloat));
  emit8(c,0x50);break;
 }
 case N3B_LEN:{
  emit8(c,0x58);
  n46_dispatch_len(c);
  emit8(c,0x50);break;
 }
 case N3B_TRY_SQLITE_AVAILABLE:case N3B_TRY_SQLITE_OPEN:
 case N3B_TRY_SQLITE_EXEC:case N3B_TRY_SQLITE_QUERY:
 case N3B_TRY_SQLITE_CLOSE:
 case N3B_TRY_ARR_CREATE:case N3B_TRY_ARR_OP:case N3B_TRY_ARR_STATS:
 case N3B_TRY_ARR_SHAPE:case N3B_TRY_ARR_GET:case N3B_TRY_ARR_CLOSE:
  n88_emit_pack(c,o.arg,(int)o.value,pack_calls,pack_count,
                alloc_calls,alloc_count);break;
 case N3B_TRY_THREAD_SPAWN:case N3B_TRY_THREAD_JOIN:
 case N3B_TRY_THREAD_CANCEL:case N3B_TRY_THREAD_CHANNEL:
 case N3B_TRY_THREAD_SEND:case N3B_TRY_THREAD_RECV:
 case N3B_TRY_THREAD_CLOSE:
  n90_emit_thread(c,n90_op_of(o.arg),(int)o.value,
                  thread_calls,thread_count,
                  dispatch_calls,dispatch_count,
                  worker_calls,worker_count,
                  alloc_calls,alloc_count);break;
 case N3B_RASTER_SHADED:
  bad(c,"internal primitive __raster_shaded is General-only "
        "(raster pack): not available on PE64 IR79");break;
 case N3B_SORT_KEYED:
  bad(c,"internal primitive __sort_keyed is General-only "
        "(keyed sort): not available on PE64 IR79");break;
 case N3B_STRLIST_OP:
  bad(c,"internal primitive __strlist_op is General-only "
        "(string/list ops): not available on PE64 IR79");break;
 case N3B_TRY_POLL:case N3B_TRY_HTTPS_REQUEST:
 case N3B_TRY_GFX_OPEN:
 case N3B_TRY_GFX_DRAW:case N3B_TRY_GFX_PRESENT:
 case N3B_TRY_GFX_SAVE:case N3B_TRY_GFX_CLOSE:
 case N3B_TRY_GFX_CLIPBOARD:
 case N3B_TRY_TCP_SEND_BYTES:case N3B_TRY_TCP_RECV_BYTES:
  bad(c,"builtin is a General-only capability pack (M14): not available on PE64 IR79");break;
 default:bad(c,"invalid tagged scalar builtin");break;
 }
}
/* M13: drop stack-passed call arguments. imm8 is signed, so counts
 * above 15 (120 bytes) need the imm32 encoding; 16..24 params would
 * otherwise encode a negative adjustment. */
static void n43_drop_stack_args(Compiler*c,int count){
 if(count<=0)return;
 if(count*8<=120){
  const unsigned char adjust[]={0x48,0x83,0xC4,(unsigned char)(count*8)};
  seq(c,adjust,sizeof(adjust));
 }else{
  const unsigned char adjust[]={0x48,0x81,0xC4}; /* add rsp,imm32 */
  seq(c,adjust,sizeof(adjust));u32(c,(uint32_t)(count*8));
 }
}
/* Blocco B thread guards around builtins (thread programs only).
 * The blob guard op returns nil to proceed or the
 * thread_unsafe_builtin result map; the error path drops the
 * builtin's stack arguments and keeps the map as the result,
 * mirroring General's defined-error returns. Returns the end patch
 * site to resolve after the builtin is emitted. */
typedef struct {
 size_t*thread_calls;int*nthread;
 size_t*dispatch_calls;int*ndispatch;
 size_t*worker_calls;int*nworker;
 size_t*alloc_calls;int*nalloc;
} N90Patches;
static void n90_call(Compiler*c,int op,int argc,N90Patches*p){
 n90_emit_thread(c,op,argc,p->thread_calls,p->nthread,
                 p->dispatch_calls,p->ndispatch,
                 p->worker_calls,p->nworker,
                 p->alloc_calls,p->nalloc);
}
static size_t n90_guard_begin(Compiler*c,int op,int argc,N90Patches*p){
 n90_call(c,op,0,p);                          /* result above args */
 emit8(c,0x58);                               /* pop rax */
 emit8(c,0x49);emit8(c,0xBA);u64(c,N43_NIL);  /* mov r10,NIL */
 const unsigned char cmp[]={0x4C,0x39,0xD0};
 seq(c,cmp,sizeof(cmp));
 size_t proceed=jcc(c,0x84);                  /* je proceed */
 n43_drop_stack_args(c,argc);
 emit8(c,0x50);                               /* push error map */
 emit8(c,0xE9);size_t end=c->n;u32(c,0);      /* jmp end */
 rel(c,proceed,c->n);
 return end;
}
static void n90_guard_worker_error(Compiler*c,N90Patches*p){
 /* exit()/read_stdin() in a worker: runtime error (captured as
  * worker_error by the failure target), like General. */
 n90_call(c,N90_OP_WORKER_BOOL,0,p);
 emit8(c,0x58);
 const unsigned char test[]={0xA8,0x01};
 seq(c,test,sizeof(test));
 failure(c,0x85);                             /* jne: in worker */
}
static void n90_lock_op(Compiler*c,int op,N90Patches*p){
 n90_call(c,op,0,p);
 emit8(c,0x58);                               /* drop nil */
}
/* Returning from main waits for spawned workers (General
 * semantics); exit code in EAX is preserved across the shutdown
 * call. exit() builtin stays immediate, workers included. */
static void n90_main_exit(Compiler*c,N90Patches*p){
 if(c->thread_enabled){
  emit8(c,0x50);                               /* push exit code */
  n90_call(c,N90_OP_SHUTDOWN,0,p);             /* nil above code */
  emit8(c,0x58);                               /* drop nil */
  emit8(c,0x58);                               /* pop exit code */
 }
 exit_process(c,0);
}
/* CI47: freestanding blobs carry .rodata.cst16 constants the blob
 * compiler assumed 16-byte aligned (thread blob init uses movdqa
 * on one). Emitting a blob at an unaligned code offset made that
 * constant unaligned in the PE: real Windows faulted 0xC0000005
 * on the first thread call, while the Unicorn emulator does not
 * enforce movdqa alignment and passed. Code RVA is 0x1000, so
 * aligning the code offset aligns the RVA. Align every blob. */
static void n43_align_blob16(Compiler*c){
 while(!c->err&&(c->n&15u))emit8(c,0x90); /* nop padding */
}
static int n43_emit_pe(const N3IR31Module*m,const char*destination){
 char error[220]={0};
 if(!n43_validate(m,error,sizeof(error))){
  fprintf(stderr,"[NOD3 native-tagged] %s\n",error);
  return 0;
 }
 if(n3ir75_unwind_active){
  /* Keep bounded function tracking, but no longer confuse a 512-byte
   * PE section with a semantic limit of 24 runtime-function entries.
   */
  if(m->count<1||m->count>N3IR31_MAX_FUNCTIONS||
     m->count+2*m->graph_count+
      ((m->graph_parser&&m->graph_parser->agent_declared)?4:0)>
      N75_MAX_FRAMES){
   fprintf(stderr,"[NOD3 IR78] too many native function/graph frames\n");
   return 0;
  }
  for(int fn=0;fn<m->count;fn++){
   /* maturita2 B: frames above 240 bytes (more than 24 locals,
    * e.g. gestionale esegui_autotest) use the split-allocation
    * prologue below; vars<=64 bounds the frame at 560 bytes. */
   if(align_to((uint32_t)(m->functions[fn].vars*8+48),16)>560u){
    fprintf(stderr,"[NOD3 IR75] function %d frame exceeds 560 bytes\n",fn);
    return 0;
   }
  }
 }
 int n59_verified=0,n59_joins=0;
 if(n3ir59_auto_gc_active&&
    !n59_verify_safepoints(m,error,sizeof(error),
     &n59_verified,&n59_joins)){
  fprintf(stderr,"[NOD3 auto-GC verifier] %s\n",error);
  return 0;
 }
 Compiler*c=(Compiler*)calloc(1,sizeof(*c));
 if(!c)return 0;
 c->line=1;c->src="";c->hot_a=-1;c->hot_b=-1;
 n85_setup(c,m);
 n43_init_static_literals(c,m);
 /* M13: patch tables and label positions on the heap. At 256
  * functions positions alone would be 1 MiB of compiler stack, and
  * the 4096-entry patch caps bound whole-program call/branch counts
  * well below the 1 MiB code buffer / 32768 relocation budget. */
 struct N43BranchPatch {size_t at;int fn,label;};
 struct N43CallPatch {size_t at;int target;};
 struct N43GraphPatch {size_t at;int graph,seeking,argc;};
 struct N43BranchPatch*patches=(struct N43BranchPatch*)
  calloc(N43_PATCH_CAP,sizeof(*patches));
 struct N43CallPatch*calls=(struct N43CallPatch*)
  calloc(N43_PATCH_CAP,sizeof(*calls));
 size_t*positions=(size_t*)calloc(
  (size_t)N3IR31_MAX_FUNCTIONS*N3IR31_LABELS,sizeof(size_t));
 size_t entries[N3IR31_MAX_FUNCTIONS]={0};
 size_t*gc_calls=(size_t*)calloc(N43_PATCH_CAP,sizeof(size_t));
 size_t*formatter_calls=(size_t*)calloc(N43_PATCH_CAP,sizeof(size_t));
 size_t*args_calls=(size_t*)calloc(N43_PATCH_CAP,sizeof(size_t));
 size_t*pack_calls=(size_t*)calloc(N43_PATCH_CAP,sizeof(size_t));
 size_t*alloc_calls=(size_t*)calloc(N43_PATCH_CAP,sizeof(size_t));
 size_t*thread_calls=(size_t*)calloc(N43_PATCH_CAP,sizeof(size_t));
 size_t*dispatch_calls=(size_t*)calloc(N43_PATCH_CAP,sizeof(size_t));
 size_t*worker_calls=(size_t*)calloc(N43_PATCH_CAP,sizeof(size_t));
 struct N43GraphPatch*graph_calls=(struct N43GraphPatch*)
  calloc(N43_PATCH_CAP,sizeof(*graph_calls));
 if(!patches||!calls||!positions||!gc_calls||!formatter_calls||
    !args_calls||!graph_calls||!pack_calls||!alloc_calls||
    !thread_calls||!dispatch_calls||!worker_calls){
  free(patches);free(calls);free(positions);free(gc_calls);
  free(formatter_calls);free(args_calls);free(graph_calls);
  free(pack_calls);free(alloc_calls);
  free(thread_calls);free(dispatch_calls);free(worker_calls);free(c);
  fprintf(stderr,"[NOD3 native-tagged] patch table allocation failed\n");
  return 0;
 }
 int nb=0,nc=0,ngc=0,nformatter=0,nargs=0,ngraph=0,n59_safepoints=0;
 int npack=0,nalloc=0;
 int nthread=0,ndispatch=0,nworker=0;
 N90Patches n90p={thread_calls,&nthread,dispatch_calls,&ndispatch,
                  worker_calls,&nworker,alloc_calls,&nalloc};
 for(int fn=0;fn<m->count&&!c->err;fn++){
  const N3IR31*b=&m->functions[fn];
  c->in_main=fn==m->main_index;
  if(c->in_main)c->entry=c->n;
  entries[fn]=c->n;
  c->nvars=b->vars;c->hot_a=-1;c->hot_b=-1;
  if(n3ir75_unwind_active){
   c->n75_count=m->count;
   /* Restricted canonical Win64 prologue:
    * push RBX,RDI,R12,RBP,R13; sub RSP, frame (16 aligned);
    * lea RBP,[RSP+frame]. RBP is a fixed unwind frame register.
    * Entry RSP is 8 mod16; five pushes align the caller stack.
    */
   const uint32_t frame=align_to((uint32_t)(b->vars*8+48),16);
   c->n75_begin[fn]=c->n;c->n75_frame[fn]=frame;
   const unsigned char pro[]={
    0x53,0x57,0x41,0x54,0x55,0x41,0x55,
    0x48,0x81,0xEC
   };
   const unsigned char fp[]={0x48,0x8D,0xAC,0x24};
   if(frame<=240u){
    seq(c,pro,sizeof(pro));u32(c,frame);
    seq(c,fp,sizeof(fp));u32(c,frame);
   }else{
    /* maturita2 B split allocation: UWOP_SET_FPREG encodes the
     * frame offset in a nibble (offset*16, max 240), so a single
     * alloc+lea cannot describe frames above 240 bytes. Allocate
     * 240, establish RBP at the frame top (lea rbp,[rsp+240]),
     * then allocate the rest below it. RBP, local/param offsets,
     * the GC stack-top bound and the epilogue are exactly as in
     * the small-frame shape; only the prologue bytes and the
     * UNWIND_INFO record (image_pe) grow. Unwind simulation:
     * RSP+=frame-240, SET_FPREG RSP=RBP-240 (same value),
     * RSP+=240, five pops: back at the return address. */
    seq(c,pro,sizeof(pro));u32(c,240u);
    seq(c,fp,sizeof(fp));u32(c,240u);
    const unsigned char rest[]={0x48,0x81,0xEC};
    seq(c,rest,sizeof(rest));u32(c,frame-240u);
   }
  }else{
   const unsigned char pro[]={
    0x53,0x57,0x41,0x54,0x55,0x48,0x89,0xE5,
    0x48,0x83,0xE4,0xF0,0x48,0x81,0xEC
   };seq(c,pro,sizeof(pro));
   u32(c,align_to((uint32_t)(b->vars*8+48),16));
  }
  if(n3ir59_auto_gc_active){
   /* All local root slots are initialized BEFORE any auto-GC label.
    * The typed frontend forbids reading locals before assignment. */
   for(int j=0;j<b->vars;j++){
    n43_emit_u64(c,N43_NIL);store(c,j);
   }
  }
  if(c->in_main)n44_store_main_stack_top(c);
  if(c->thread_enabled&&!c->in_main)n90_emit_cancel_check(c);
  n85_agent_function_entry(c,fn,c->in_main);
  for(int j=0;j<m->argc[fn];j++){
   const unsigned char param[]={0x48,0x8B,0x85};
   seq(c,param,sizeof(param));
   u32(c,(uint32_t)((n3ir75_unwind_active?48:40)+
      8*(m->argc[fn]-j-1)));
   n43_checked_value(c,m->arg_types[fn][j]);
   store(c,j);
  }
  for(int i=0;i<b->count&&!c->err;i++){
   const N3IR31Op o=b->ops[i];
   switch(o.op){
   case I31_LABEL:
    positions[(size_t)fn*N3IR31_LABELS+o.arg]=c->n;
    if(n3ir59_auto_gc_active){
     if(o.value==1){
      if(ngc>=N43_PATCH_CAP){bad(c,"auto-GC safepoint patch capacity exceeded");break;}
      /* Blocco B: collector paused while thread state is pending
       * (values live in the blob state, off the scanned stack);
       * cancellation is checked at the same marked labels. */
      size_t gc_skip=0;
      if(c->thread_enabled)gc_skip=n90_emit_gc_pause_check(c);
      size_t at=0;n59_emit_auto_gc_safepoint(c,&at);
      gc_calls[ngc++]=at;n59_safepoints++;
      if(c->thread_enabled){
       rel(c,gc_skip,c->n);
       n90_emit_cancel_check(c);
      }
     }else if(o.value!=0)bad(c,"uncertified IR safepoint marker");
    }break;
   case I31_CONST:
    if(o.type==T_BOOL)n43_emit_bconst(c,o.value!=0);
    else n43_emit_u64(c,n42_double_bits((double)o.value));
    emit8(c,0x50);break;
   case I38_BOOL_CONST:n43_emit_bconst(c,o.value!=0);
    emit8(c,0x50);break;
   case I38_NIL_CONST:n43_push_u64(c,N43_NIL);break;
   case I38_NUM_CONST:movimm(c,o.value);emit8(c,0x50);break;
   case I35_LITERAL:
    n43_string_literal_ptr(c,o.arg);emit8(c,0x50);break;
   case I31_LOCAL:load(c,o.arg);emit8(c,0x50);break;
   case I31_SET:
    emit8(c,0x58);n43_checked_value(c,b->local[o.arg].type);
    store(c,o.arg);break;
   case I31_SETCONST:
    if(b->local[o.arg].type==T_BOOL)n43_emit_bconst(c,o.value!=0);
    else n43_emit_u64(c,n42_double_bits((double)o.value));
    store(c,o.arg);break;
   case I31_MOVLOCAL:
    load(c,(int)o.value);n43_checked_value(c,b->local[o.arg].type);
    store(c,o.arg);break;
   case I31_NEG:case I38_UNARY:
    emit8(c,0x58);
    if(o.op==I31_NEG||o.arg==1){
     n42_finite(c);n42_negate(c);
    }else{
     n43_checked_boolean(c);
     const unsigned char flip[]={0x48,0x83,0xF0,0x01};
     seq(c,flip,sizeof(flip));
    }
    emit8(c,0x50);break;
   case I31_NOT:
    emit8(c,0x58);n43_checked_boolean(c);
    {const unsigned char flip[]={0x48,0x83,0xF0,0x01};
     seq(c,flip,sizeof(flip));}
    emit8(c,0x50);break;
   case I35_CONCAT:n43_str_concat(c);emit8(c,0x50);break;
   case I35_EQ:case I35_NE:
    n43_str_equal(c,o.op==I35_NE);emit8(c,0x50);break;
   case I35_STRLEN:
    emit8(c,0x58);n43_untag_string(c);
    {const unsigned char len[]={0x48,0x8B,0x00,
      0xF2,0x48,0x0F,0x2A,0xC0,0x66,0x48,0x0F,0x7E,0xC0};
     seq(c,len,sizeof(len));}emit8(c,0x50);break;
   case I31_EQ:case I31_NE:
    n43_equals(c,o.op==I31_NE);emit8(c,0x50);break;
   case I31_ADD:case I31_SUB:case I31_MUL:case I31_DIV:
   case I31_MOD:case I31_LT:case I31_LE:case I31_GT:case I31_GE:
   case I38_BIN:
    if(o.op==I38_BIN&&(o.arg==I31_EQ||o.arg==I31_NE)){
     n43_equals(c,o.arg==I31_NE);emit8(c,0x50);
    }else if(o.op==I38_BIN&&o.arg==I31_ADD){
     n43_dynamic_add(c);
    }else if(o.op==I38_BIN&&o.arg>=I31_LT&&o.arg<=I31_GE){
     n43_dynamic_order(c,o.arg);
    }else{
     n43_numeric_bin(c,o.op==I38_BIN?o.arg:o.op,1,0);
     emit8(c,0x50);
    }break;
   case I31_ADDC:case I31_SUBC:case I31_MULC:case I31_MODC:
   case I31_CMPC:
    emit8(c,0x58);
    n43_numeric_bin(c,o.op==I31_ADDC?I31_ADD:
      o.op==I31_SUBC?I31_SUB:o.op==I31_MULC?I31_MUL:
      o.op==I31_MODC?I31_MOD:o.arg,0,o.value);
    emit8(c,0x50);break;
   case I31_IADD:case I31_ISUB:case I31_IMUL:case I31_IMOD:
    load(c,o.arg);
    n43_numeric_bin(c,o.op==I31_IADD?I31_ADD:
      o.op==I31_ISUB?I31_SUB:o.op==I31_IMUL?I31_MUL:
      I31_MOD,0,o.value);
    n43_checked_value(c,b->local[o.arg].type);
    store(c,o.arg);break;
   case I31_CALL:{
    if(nc>=N43_PATCH_CAP){bad(c,"native-tagged call patch overflow");break;}
    size_t at=0;n43_emit_call_with_patch(c,&at);
    calls[nc].at=at;calls[nc].target=o.arg;nc++;
    n43_drop_stack_args(c,(int)o.value);
    emit8(c,0x50);break;
   }
   case I31_JUMP:case I31_JZERO:{
    if(nb>=N43_PATCH_CAP){bad(c,"native-tagged branch patch overflow");break;}
    if(o.op==I31_JZERO){
     emit8(c,0x58);n43_checked_boolean(c);
     const unsigned char test[]={0xA8,0x01};seq(c,test,sizeof(test));
    }
    size_t at=0;
    if(o.op==I31_JUMP){emit8(c,0xE9);at=c->n;u32(c,0);}
    else at=jcc(c,0x84);
    patches[nb].at=at;patches[nb].fn=fn;patches[nb].label=o.arg;nb++;
    break;
   }
   case I35_PRINT_TEXT:
    n85_charge_print_text(c);
    if(c->thread_enabled)n90_lock_op(c,N90_OP_PRINT_LOCK,&n90p);
    emit8(c,0x58);n43_print_string(c);
    if(c->thread_enabled)n90_lock_op(c,N90_OP_PRINT_UNLOCK,&n90p);
    break;
   case I85_TICK:
    /* Statement line for the agent trace (blocco C). */
    emit8(c,0xB9);u32(c,(uint32_t)o.line); /* mov ecx,line */
    n85_patch_call(c,N85_PATCH_CALL_TICK);break;
   case I31_PRINT:
   case I38_PRINT:
    /* Value on stack; exact-format path drops it and pushes nil,
     * which the statement form then discards. I31_PRINT is the
     * statically-int statement form, but int/int division yields a
     * non-integral num at runtime (print(1/3)), so it must not use
     * the legacy signed-integer printer that rejects fractions. */
    n85_charge_print_args(c,m,1,formatter_calls,&nformatter);
    if(c->thread_enabled)n90_lock_op(c,N90_OP_PRINT_LOCK,&n90p);
    n72_print_multi(c,m,1,formatter_calls,&nformatter);
    if(c->thread_enabled)n90_lock_op(c,N90_OP_PRINT_UNLOCK,&n90p);
    emit8(c,0x58);break;
   case I38_BUILTIN:
    if(o.arg==N3B_GC){
     if(ngc>=N43_PATCH_CAP){bad(c,"native GC call patch overflow");break;}
     if(c->thread_enabled){
      /* gc() is a defined no-op returning 0 while thread state
       * is pending, exactly like General's paused collector. */
      size_t gc_skip=n90_emit_gc_pause_check(c);
      size_t at=0;n43_emit_call_with_patch(c,&at);
      gc_calls[ngc++]=at;
      emit8(c,0xE9);size_t gc_done=c->n;u32(c,0);
      rel(c,gc_skip,c->n);
      n43_emit_u64(c,0);                       /* 0.0 */
      rel(c,gc_done,c->n);
      emit8(c,0x50);
     }else{
      size_t at=0;n43_emit_call_with_patch(c,&at);
      gc_calls[ngc++]=at;emit8(c,0x50);
     }
    }else{
     n85_agent_before_builtin(c,o);
     /* Blocco B thread guards, mirroring General: process-global
      * builtin tables are thread_unsafe_builtin inside a worker
      * (tcp family, file lock, sqlite/array packs -- main-thread
      * confinement), try_run/try_set_env also while any
      * worker is alive, exit/read_stdin are worker runtime errors,
      * print is whole-line atomic, try_list_dir's scratch buffer
      * is io-locked. assert shares the print lock: its failure
      * message writes to stderr through the same F34_COUNT
      * bytes-written scratch as print (nod3_ir72), so an unlocked
      * assert could clobber (or be clobbered by) a concurrent
      * print; file I/O no longer uses that scratch in thread
      * programs (n64_count_arg). A failing assert jumps to the
      * failure target holding the lock: in a worker the blob's
      * worker_cleanup releases print_held, in main the process
      * exits, so the lock is never leaked to a live thread. */
     size_t guard_end=0;
     int lock_op=-1;
     if(c->thread_enabled){
      if(o.arg==N3B_EXIT||o.arg==N3B_READ_STDIN||
         o.arg==N3B_TRY_SQLITE_AVAILABLE)
       /* sqlite_available returns bool, no result map to carry
        * thread_unsafe_builtin: worker runtime error, like
        * exit/read_stdin (generic worker_error message on PE64,
        * docs/TARGETS.md divergence 9). */
       n90_guard_worker_error(c,&n90p);
      else if((o.arg>=N3B_TRY_SQLITE_OPEN&&
               o.arg<=N3B_TRY_SQLITE_CLOSE)||
              (o.arg>=N3B_TRY_ARR_CREATE&&o.arg<=N3B_TRY_ARR_CLOSE))
       /* Pack confinement: main thread only, workers get the
        * defined thread_unsafe_builtin map (docs/thread.md). */
       guard_end=n90_guard_begin(c,N90_OP_GUARD_WORKER,
                                 (int)o.value,&n90p);
      else if(o.arg==N3B_TRY_TCP_CONNECT||o.arg==N3B_TRY_TCP_SEND||
              o.arg==N3B_TRY_TCP_RECV||o.arg==N3B_TRY_TCP_CLOSE||
              o.arg==N3B_TRY_TCP_LISTEN||o.arg==N3B_TRY_TCP_ACCEPT||
              o.arg==N3B_TRY_CLAIM_FILE_LOCK)
       guard_end=n90_guard_begin(c,N90_OP_GUARD_WORKER,
                                 (int)o.value,&n90p);
      else if(o.arg==N3B_TRY_RUN||o.arg==N3B_TRY_SET_ENV)
       guard_end=n90_guard_begin(c,N90_OP_GUARD_ACTIVE,
                                 (int)o.value,&n90p);
      else if(o.arg==N3B_PRINT||o.arg==N3B_ASSERT){
       n90_lock_op(c,N90_OP_PRINT_LOCK,&n90p);
       lock_op=N90_OP_PRINT_UNLOCK;
      }else if(o.arg==N3B_TRY_LIST_DIR){
       n90_lock_op(c,N90_OP_IO_LOCK,&n90p);
       lock_op=N90_OP_IO_UNLOCK;
      }
     }
     n43_emit_builtin(c,m,o,formatter_calls,&nformatter,
       args_calls,&nargs,pack_calls,&npack,alloc_calls,&nalloc,
       thread_calls,&nthread,dispatch_calls,&ndispatch,
       worker_calls,&nworker);
     if(lock_op>=0)n90_lock_op(c,lock_op,&n90p);
     if(guard_end)rel(c,guard_end,c->n);
     n85_agent_after_builtin(c,o);
    }
    break;
   case I38_INDEX:n46_dispatch_get(c);break;
   case I41_GRAPH:{
    if(ngraph>=N43_PATCH_CAP){bad(c,"native graph call capacity exceeded");break;}
    const int count=(int)(o.value&65535);
    size_t at=0;n43_emit_call_with_patch(c,&at);
    graph_calls[ngraph].at=at;
    graph_calls[ngraph].graph=o.arg;
    graph_calls[ngraph].seeking=(int)((o.value>>16)&1);
    graph_calls[ngraph].argc=count;ngraph++;
    n43_drop_stack_args(c,count);
    emit8(c,0x50); /* graph thunk returns map in RAX */
    break;
   }
   case I39_RECORD_NEW:
    n47_new_record(c,m,o.arg,(int)o.value);break;
   case I39_RECORD_GET:
    n47_record_get(c,m,o.arg);break;
   case I39_RECORD_SET:
    n47_record_set(c,m,o.arg);break;
   case I38_DROP:emit8(c,0x58);break;
   case I39_CLEAR:
    n43_emit_u64(c,N43_NIL);store(c,o.arg);break;
   case I31_RETURN:
    emit8(c,0x58);
    if(c->in_main){
     /* maturita2 B: main exit-code conversion, General-identical.
      * int/num: checked integer 0..255. nil: 0. any: nil -> 0,
      * integer number 0..255 -> code, anything else (bool/str/
      * list/map/record/fn tags are non-finite NaN patterns, so the
      * integer check rejects them) -> failure exit 2. */
     const int main_type=m->return_types[fn];
     if(main_type==N3T_NIL){
      n43_checked_value(c,N3T_NIL);
      const unsigned char zero[]={0x31,0xC0}; /* xor eax,eax */
      seq(c,zero,sizeof(zero));
      n90_main_exit(c,&n90p);
     }else if(main_type==N3T_ANY){
      emit8(c,0x49);emit8(c,0xBA);u64(c,N43_NIL); /* mov r10,NIL */
      const unsigned char cmp[]={0x4C,0x39,0xD0}; /* cmp rax,r10 */
      seq(c,cmp,sizeof(cmp));
      const size_t nil_zero=jcc(c,0x84); /* je */
      n42_to_signed_integer(c);
      const unsigned char limit[]={0x48,0x3D,0xFF,0,0,0};
      seq(c,limit,sizeof(limit));failure(c,0x87);
      n90_main_exit(c,&n90p);
      rel(c,nil_zero,c->n);
      const unsigned char zero[]={0x31,0xC0}; /* xor eax,eax */
      seq(c,zero,sizeof(zero));
      n90_main_exit(c,&n90p);
     }else{
      n43_checked_value(c,main_type);
      n42_to_signed_integer(c);
      const unsigned char limit[]={0x48,0x3D,0xFF,0,0,0};
      seq(c,limit,sizeof(limit));failure(c,0x87);
      n90_main_exit(c,&n90p);
     }
    }else{
     n43_checked_value(c,m->return_types[fn]);
     n85_agent_return(c);
     if(n3ir75_unwind_active){
      /* LEA RSP,[RBP] is a valid Win64 epilogue opener, MOV is not. */
      const unsigned char ep[]={
       0x48,0x8D,0x65,0x00,0x41,0x5D,0x5D,0x41,0x5C,0x5F,0x5B,0xC3
      };seq(c,ep,sizeof(ep));
     }else{
      const unsigned char ep[]={0x48,0x89,0xEC,0x5D,0x41,0x5C,
                                 0x5F,0x5B,0xC3};
      seq(c,ep,sizeof(ep));
     }
    }break;
   default:bad(c,"native-tagged opcode unavailable");break;
   }
  }
  if(!c->err){
   const unsigned char reset[]={
    0x48,0x89,0xEC,0x48,0x83,0xE4,0xF0,0x48,0x83,0xEC,0x30
   };seq(c,reset,sizeof(reset));exit_process(c,2);
  }
  if(n3ir75_unwind_active)c->n75_end[fn]=c->n;
 }
 for(int i=0;i<nb&&!c->err;i++)
  rel(c,patches[i].at,positions[(size_t)patches[i].fn*N3IR31_LABELS+patches[i].label]);
 for(int i=0;i<nc&&!c->err;i++)
  rel(c,calls[i].at,entries[calls[i].target]);
 /* One out-of-line graph thunk per imported module and per operation
  * (evaluate vs sampled seek). Many graph calls in a loop share code.
  * User-visible .exe generation remains direct PE64 with no C runtime.
  */
 for(int gi=0;gi<m->graph_count&&!c->err;gi++)
  for(int seeking=0;seeking<=1&&!c->err;seeking++){
   int used=0;
   for(int i=0;i<ngraph;i++)
    if(graph_calls[i].graph==gi&&graph_calls[i].seeking==seeking)used++;
   if(!used)continue;
   const size_t entry=c->n;
   int unwind_slot=-1;
   if(n3ir75_unwind_active){
    if(c->n75_count>=N75_MAX_FRAMES){bad(c,"IR78 graph frame tracking capacity exceeded");break;}
    unwind_slot=c->n75_count++;
    c->n75_begin[unwind_slot]=entry;
    c->n75_frame[unwind_slot]=N73_FRAME;
   }
   N3IR31Op graph_op={0};
   graph_op.op=I41_GRAPH;
   graph_op.arg=gi;
   graph_op.value=(int64_t)(m->graph_parser->graphs[gi].inputs|(seeking<<16));
   n73_emit_graph(c,m,graph_op);
   if(unwind_slot>=0)c->n75_end[unwind_slot]=c->n;
   for(int i=0;i<ngraph&&!c->err;i++)
    if(graph_calls[i].graph==gi&&graph_calls[i].seeking==seeking)
     rel(c,graph_calls[i].at,entry);
  }
 const size_t gc_entry=c->n;
 if(!c->err&&ngc){
  int unwind_slot=-1;
  if(n3ir75_unwind_active){
   if(c->n75_count>=N75_MAX_FRAMES)bad(c,"IR78 GC frame tracking capacity exceeded");
   else{
    unwind_slot=c->n75_count++;
    c->n75_begin[unwind_slot]=gc_entry;
    c->n75_frame[unwind_slot]=0xFFFFFFFFu; /* GC RBP frame */
   }
  }
  if(!c->err)n45_emit_gc_machine(c);
  if(unwind_slot>=0)c->n75_end[unwind_slot]=c->n;
 }
 for(int i=0;i<ngc&&!c->err;i++)rel(c,gc_calls[i],gc_entry);
 if(!c->err&&nformatter){
  n43_align_blob16(c);
  const size_t decimal_blob=c->n;
  if(n3ir75_unwind_active){
   /* IR77: reuse every MSVC COFF RUNTIME_FUNCTION + UNWIND_INFO
    * from the exact frozen decimal15 blob. Includes chained unwind
    * records; no fabricated one-size-fits-all frame is permitted.
    */
   if(c->n75_count+N77_PDATA_COUNT>N75_MAX_ENTRIES||
      sizeof(n63_decimal15_code)!=6754u||
      n63_decimal15_offset!=1824u){
    bad(c,"IR77 decimal helper metadata/capacity mismatch");
   }else{
    c->n77_formatter_begin=decimal_blob;
    c->n77_formatter_active=1;
   }
  }
  if(!c->err)seq(c,n63_decimal15_code,sizeof(n63_decimal15_code));
  for(int i=0;i<nformatter&&!c->err;i++)
   rel(c,formatter_calls[i],decimal_blob+n63_decimal15_offset);
 }
 if(!c->err&&nargs){
  n43_align_blob16(c);
  const size_t args_blob=c->n;
  if(n3ir75_unwind_active){
   /* The N69 MSVC freestanding parser is a single stack-neutral
    * function with two five-byte home-slot saves:
    * mov [rsp+8],rbx; mov [rsp+16],rdi. It restores both before
    * every RET. Describe those exact SAVE_NONVOL operations rather
    * than pretending the helper has the General function prologue.
    * No byte in the already-audited parser blob is modified.
    */
   const unsigned char pro[]={0x48,0x89,0x5C,0x24,0x08,
                              0x48,0x89,0x7C,0x24,0x10};
   if(c->n75_count>=N75_MAX_FRAMES||
      c->n75_count+(c->n77_formatter_active?N77_PDATA_COUNT:0u)>=N75_MAX_ENTRIES){
    bad(c,"IR78 unwind record tracking capacity exceeded: args() needs another");
   }else if(n69_args_parser_offset!=0u||
             sizeof(n69_args_parser_code)<11u||
             memcmp(n69_args_parser_code,pro,sizeof(pro))!=0){
    bad(c,"IR75 N69 args helper prologue is not qualified");
   }else{
    const int slot=c->n75_count++;
    c->n75_begin[slot]=args_blob;
    c->n75_frame[slot]=0u; /* N69 home-slot save unwind kind */
   }
  }
  if(!c->err)seq(c,n69_args_parser_code,sizeof(n69_args_parser_code));
  if(!c->err&&n3ir75_unwind_active)
   c->n75_end[c->n75_count-1]=c->n;
  for(int i=0;i<nargs&&!c->err;i++)
   rel(c,args_calls[i],args_blob+n69_args_parser_offset);
 }
 /* Fronte C pack blob + managed-alloc subroutine, once, only
  * when a sqlite/arr pack builtin is used. */
 if(!c->err&&npack){
  const size_t alloc_entry=c->n;
  int alloc_slot=-1,blob_slot=-1;
  if(n3ir75_unwind_active){
   if(c->n75_count+2>N75_MAX_FRAMES||
      c->n75_count+2+(c->n77_formatter_active?N77_PDATA_COUNT:0u)>
       N75_MAX_ENTRIES){
    bad(c,"IR78 unwind record tracking capacity exceeded: pack");
   }else{
    alloc_slot=c->n75_count++;
    c->n75_begin[alloc_slot]=alloc_entry;
    c->n75_frame[alloc_slot]=48u;
   }
  }
  if(!c->err)n88_emit_alloc_sub(c);
  if(alloc_slot>=0)c->n75_end[alloc_slot]=c->n;
  n43_align_blob16(c);
  const size_t blob_entry=c->n;
  if(!c->err&&n3ir75_unwind_active){
   blob_slot=c->n75_count++;
   c->n75_begin[blob_slot]=blob_entry;
   c->n75_frame[blob_slot]=N88_BLOB_FRAME;
  }
  if(!c->err)seq(c,n88_pack_code,sizeof(n88_pack_code));
  if(blob_slot>=0)c->n75_end[blob_slot]=c->n;
  for(int i=0;i<npack&&!c->err;i++)rel(c,pack_calls[i],blob_entry);
  for(int i=0;i<nalloc&&!c->err;i++)rel(c,alloc_calls[i],alloc_entry);
 }
 /* Blocco B thread blob + managed-alloc subroutine, once, only
  * when a thread builtin is used (pack/thread combination is
  * refused in validate, so the alloc subroutine is emitted once
  * by whichever blob is present). */
 if(!c->err&&nthread){
  int dispatch_index=-1;
  for(int i=0;i<m->count;i++)
   if(!strcmp(m->names[i],"__fn_dispatch1"))dispatch_index=i;
  if(dispatch_index<0)
   bad(c,"thread pack requires __fn_dispatch1 (closure desugar)");
  const size_t alloc_entry=c->n;
  int alloc_slot=-1,blob_slot=-1;
  if(n3ir75_unwind_active){
   if(c->n75_count+2>N75_MAX_FRAMES||
      c->n75_count+2+(c->n77_formatter_active?N77_PDATA_COUNT:0u)>
       N75_MAX_ENTRIES){
    bad(c,"IR78 unwind record tracking capacity exceeded: thread");
   }else{
    alloc_slot=c->n75_count++;
    c->n75_begin[alloc_slot]=alloc_entry;
    c->n75_frame[alloc_slot]=48u;
   }
  }
  if(!c->err)n88_emit_alloc_sub(c);
  if(alloc_slot>=0)c->n75_end[alloc_slot]=c->n;
  n43_align_blob16(c);
  const size_t blob_entry=c->n;
  if(!c->err&&n3ir75_unwind_active){
   blob_slot=c->n75_count++;
   c->n75_begin[blob_slot]=blob_entry;
   c->n75_frame[blob_slot]=N88_BLOB_FRAME;
  }
  if(!c->err)seq(c,n90_thread_code,sizeof(n90_thread_code));
  if(blob_slot>=0)c->n75_end[blob_slot]=c->n;
  for(int i=0;i<nthread&&!c->err;i++)rel(c,thread_calls[i],blob_entry);
  for(int i=0;i<nalloc&&!c->err;i++)rel(c,alloc_calls[i],alloc_entry);
  for(int i=0;i<ndispatch&&!c->err;i++)
   rel(c,dispatch_calls[i],entries[dispatch_index]);
  for(int i=0;i<nworker&&!c->err;i++)
   rel(c,worker_calls[i],blob_entry+n90_worker_offset);
 }
 /* IR77 carries the original formatter's complete COFF unwind
  * metadata, including chained records and leaf subroutines.
  */
 if(!c->err)n85_emit_thunks(c);
 const size_t fail_target=c->n;
 if(c->thread_enabled){
  /* Worker failure capture: inside a worker (TLS slot set) the
   * shared failure path lands in the blob worker wrapper instead
   * of ExitProcess, so join returns worker_error/cancelled. The
   * main thread keeps the exact exit-2 behaviour. */
  n35_io_frame_enter(c);
  const unsigned char load_tls[]={0x8B,0x0D};
  seq(c,load_tls,sizeof(load_tls));fix(c,F90_STATE,N90_OFF_TLS);
  const unsigned char test_ecx[]={0x85,0xC9};
  seq(c,test_ecx,sizeof(test_ecx));
  size_t no_tls=jcc(c,0x84);
  emit8(c,0xFF);emit8(c,0xC9);                 /* dec ecx */
  n3ir34_call(c,F90_TLS_GET);
  n35_io_frame_leave(c);
  const unsigned char test_rax[]={0x48,0x85,0xC0};
  seq(c,test_rax,sizeof(test_rax));
  size_t main_fail=jcc(c,0x84);
  const unsigned char set_failed[]={
   0x48,0xC7,0x40,N90_SLOT_FAILED,1,0,0,0
  };seq(c,set_failed,sizeof(set_failed));
  const unsigned char land[]={
   0x48,0x8B,0x60,N90_SLOT_JMP_RSP,   /* mov rsp,[rax+112] */
   0xFF,0x60,N90_SLOT_JMP_RIP         /* jmp [rax+120] */
  };seq(c,land,sizeof(land));
  rel(c,no_tls,c->n);
  n35_io_frame_leave(c);
  rel(c,main_fail,c->n);
 }
 const unsigned char reset[]={
  0x48,0x89,0xEC,0x48,0x83,0xE4,0xF0,0x48,0x83,0xEC,0x30
 };seq(c,reset,sizeof(reset));exit_process(c,2);
 for(int i=0;i<c->nfail&&!c->err;i++)rel(c,c->fail[i],fail_target);
 const int ok=!c->err&&image_pe(c,destination);
 if(ok&&n3ir59_auto_gc_active)
  fprintf(stderr,"[NOD3 auto-GC] parser-certified safepoints=%d; "
   "CFG-verified reachable=%d; unmarked joins=%d; "
   "initial threshold=%u; post-collection margin=%u; "
   "GC only at empty-stack IR labels\n",n59_safepoints,
   n59_verified,n59_joins,
   (unsigned)N59_AUTO_INITIAL,(unsigned)N59_AUTO_MARGIN);
 if(c->err)fprintf(stderr,"[NOD3 native-tagged] %s\n",c->msg);
 free(patches);free(calls);free(positions);free(gc_calls);
 free(formatter_calls);free(args_calls);free(graph_calls);
 free(pack_calls);free(alloc_calls);
 free(c);return ok;
}
#endif
