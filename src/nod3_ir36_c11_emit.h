/* Macro A: C11 backend consuming the exact typed N3IR31/GP36 body.
 * Int/bool/str values are 64-bit slots; string slots hold a pointer to
 * [u64 length][raw bytes]. This is NOT the full General dynamic ABI.
 * The generated C program uses the GP36-compatible limited runtime.
 */
#ifndef NOD3_IR36_C11_EMIT_H
#define NOD3_IR36_C11_EMIT_H
static int n3ir36_emit_c11(const N3IR31Module* m,const char* destination){
 if(!m||!destination||strlen(destination)>3800)return 0;
 char temp[4096];
 int n=snprintf(temp,sizeof(temp),"%s.n3tmp.%lu",destination,
   (unsigned long)GetCurrentProcessId());
 if(n<0||(size_t)n>=sizeof(temp))return 0;
 FILE*f=fopen(temp,"wb");if(!f)return 0;
 fputs("/* Generated from GP36 shared typed IR; C11/PE64 parity oracle. */\n"
       "#include \"nod3_ir36_c11_runtime.h\"\n",f);
 fprintf(f,"static const N3CTextLiteral n3_literals[%d]={\n",
         m->text_literals?m->text_literals:1);
 for(int i=0;i<m->text_literals;i++){
    fprintf(f,"{%u,{",m->text_literal[i].len);
    for(uint32_t j=0;j<m->text_literal[i].len;j++)
        fprintf(f,"%s%u",j?",":"",(unsigned)m->text_literal[i].bytes[j]);
    fprintf(f,"}}%s\n",i+1<m->text_literals?",":"");
 }
 if(m->text_literals==0)fputs("{0,{0}}\n",f);
 fputs("};\n",f);
 fprintf(f,"static const char* n3_files[%d]={",
         m->text_files?m->text_files:1);
 for(int i=0;i<m->text_files;i++)
    fprintf(f,"%s\"%s\"",i?",":"",m->text_file[i]);
 if(m->text_files==0)fputs("\"\"",f);
 fputs("};\n",f);
 for(int i=0;i<m->count;i++){
    fprintf(f,"static int64_t n3fn%d(",i);
    for(int j=0;j<m->argc[i];j++)
        fprintf(f,"%sint64_t a%d",j?",":"",j);
    if(!m->argc[i])fputs("void",f);
    fputs(");\n",f);
 }
 for(int fn=0;fn<m->count;fn++){
    const N3IR31* b=&m->functions[fn];
    fprintf(f,"static int64_t n3fn%d(",fn);
    for(int j=0;j<m->argc[fn];j++)
        fprintf(f,"%sint64_t a%d",j?",":"",j);
    if(!m->argc[fn])fputs("void",f);
    fputs("){\nint64_t s[128]={0},v[64]={0};int sp=0;(void)v;\n",f);
    for(int a=0;a<m->argc[fn];a++)fprintf(f,"v[%d]=a%d;\n",a,a);
    fputs("goto B0;\n",f);
    for(int i=0;i<b->count;i++){
        N3IR31Op o=b->ops[i];
        switch(o.op){
        case I31_LABEL:fprintf(f,"B%d:;\n",o.arg);break;
        case I31_CONST:fprintf(f,"s[sp++]=%" PRId64 "LL;\n",o.value);break;
        case I31_LOCAL:fprintf(f,"s[sp++]=v[%d];\n",o.arg);break;
        case I31_SET:fprintf(f,"v[%d]=s[--sp];\n",o.arg);break;
        case I31_SETCONST:fprintf(f,"v[%d]=%" PRId64 "LL;\n",o.arg,o.value);break;
        case I31_MOVLOCAL:fprintf(f,"v[%d]=v[%" PRId64 "];\n",o.arg,o.value);break;
        case I31_IADD:case I31_ISUB:case I31_IMUL:case I31_IMOD:{
            const char*call=o.op==I31_IADD?"n3c_add":
                o.op==I31_ISUB?"n3c_sub":o.op==I31_IMUL?"n3c_mul":"n3c_mod";
            fprintf(f,"v[%d]=%s(v[%d],%" PRId64 "LL);\n",
                    o.arg,call,o.arg,o.value);break;
        }
        case I31_NEG:fputs("s[sp-1]=n3c_neg(s[sp-1]);\n",f);break;
        case I31_NOT:fputs("s[sp-1]=!s[sp-1];\n",f);break;
        case I31_MODC:case I31_ADDC:case I31_SUBC:case I31_MULC:{
            const char*call=o.op==I31_MODC?"n3c_mod":
               o.op==I31_ADDC?"n3c_add":o.op==I31_SUBC?"n3c_sub":"n3c_mul";
            fprintf(f,"s[sp-1]=%s(s[sp-1],%" PRId64 "LL);\n",
                    call,o.value);break;
        }
        case I31_CMPC:{
            const char* cmp=o.arg==I31_LT?"<":o.arg==I31_LE?"<=":
               o.arg==I31_GT?">":o.arg==I31_GE?">=":
               o.arg==I31_EQ?"==":"!=";
            fprintf(f,"s[sp-1]=(s[sp-1]%s%" PRId64 "LL);\n",cmp,o.value);
            break;
        }
        case I31_ADD:case I31_SUB:case I31_MUL:case I31_DIV:case I31_MOD:{
            const char*call=o.op==I31_ADD?"n3c_add":
              o.op==I31_SUB?"n3c_sub":o.op==I31_MUL?"n3c_mul":
              o.op==I31_DIV?"n3c_div":"n3c_mod";
            fprintf(f,"{int64_t b=s[--sp],a=s[--sp];s[sp++]=%s(a,b);}\n",call);
            break;
        }
        case I31_LT:case I31_LE:case I31_GT:case I31_GE:case I31_EQ:case I31_NE:{
            const char*cmp=o.op==I31_LT?"<":o.op==I31_LE?"<=":
              o.op==I31_GT?">":o.op==I31_GE?">=":
              o.op==I31_EQ?"==":"!=";
            fprintf(f,"{int64_t b=s[--sp],a=s[--sp];s[sp++]=(a%s b);}\n",cmp);
            break;
        }
        case I31_CALL:{
            int argc=(int)o.value;
            fputs("{\n",f);
            for(int j=argc-1;j>=0;j--)
                fprintf(f,"int64_t arg_%d_%d=s[--sp];\n",i,j);
            fprintf(f,"int64_t result_%d=n3fn%d(",i,o.arg);
            for(int j=0;j<argc;j++)
                fprintf(f,"%sarg_%d_%d",j?",":"",i,j);
            fprintf(f,");s[sp++]=result_%d;}\n",i);
            break;
        }
        case I31_JUMP:fprintf(f,"goto B%d;\n",o.arg);break;
        case I31_JZERO:fprintf(f,"if(!s[--sp])goto B%d;\n",o.arg);break;
        case I31_PRINT:fputs("n3c_print_int(s[--sp]);\n",f);break;
        case I31_RETURN:fputs("return s[--sp];\n",f);break;
        case I31_STATE_LOAD:
            fprintf(f,"s[sp++]=n3c_state_load(\"%s\");\n",m->state_path);
            break;
        case I31_STATE_SAVE:
            fprintf(f,"n3c_state_save(\"%s\",s[--sp]);\n",m->state_path);
            break;
        case I35_LITERAL:
            fprintf(f,"s[sp++]=(int64_t)(intptr_t)&n3_literals[%d];\n",o.arg);
            break;
        case I35_STDIN:fputs("s[sp++]=n3c_read_stdin();\n",f);break;
        case I35_READ_TEXT:
            fprintf(f,"s[sp++]=n3c_read_text(n3_files[%d]);\n",o.arg);
            break;
        case I35_WRITE_TEXT:case I35_APPEND_TEXT:
            fprintf(f,"n3c_write_text(n3_files[%d],s[--sp],%d);\n",
                 o.arg,o.op==I35_APPEND_TEXT);break;
        case I35_PRINT_TEXT:fputs("n3c_print_text(s[--sp]);\n",f);break;
        case I35_STRLEN:
            fputs("s[sp-1]=(int64_t)n3c_len(n3c_string(s[sp-1]));\n",f);break;
        case I35_CONCAT:
            fputs("{int64_t rhs=s[--sp],lhs=s[--sp];s[sp++]=n3c_concat(lhs,rhs);}\n",f);
            break;
        case I35_EQ:case I35_NE:
            fprintf(f,"{int64_t rhs=s[--sp],lhs=s[--sp];s[sp++]=%sn3c_text_eq(lhs,rhs);}\n",
                    o.op==I35_NE?"!":"");
            break;
        default:
            fclose(f);remove(temp);
            fprintf(stderr,"[NOD3 unified C11] unsupported IR op %d in function %s\n",
                    o.op,m->names[fn]);
            return 0;
        }
    }
    fputs("n3c_fail();return 2;\n}\n",f);
 }
 fprintf(f,"int main(void){return (int)n3fn%d();}\n",m->main_index);
 int ok=fflush(f)==0&&_commit(_fileno(f))==0;
 if(fclose(f)!=0)ok=0;
 if(!ok||!MoveFileExA(temp,destination,
       MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
     remove(temp);return 0;
 }
 return 1;
}
/* Stable machine-readable GP36 typed IR: no precision loss for int64,
 * no implicit string escaping, all signature types and binary literals.
 * This is an export contract, not executable input for the compiler.
 */
static const char* n3ir36_type_name(int type){
 return type==T_INT?"int":type==T_BOOL?"bool":type==T_STR?"str":
  type==N3T_NUM?"num":type==N3T_NIL?"nil":
  type==N3T_ANY?"any":type==N3T_LIST?"list":
  type==N3T_MAP?"map":"none";
}
/* Guard the legacy 64-bit scalar ABI. This runs BEFORE touching the target
 * filename, so a dynamic program cannot silently emit an invalid PE or C. */
static int n3ir38_has_dynamic(const N3IR31Module*m){
 if(m->record_count||m->graph_count||m->count>16||m->main_index!=m->count-1||
    m->text_literals>16)return 1;
 for(int f=0;f<m->count;f++){
  const N3IR31*b=&m->functions[f];
  if(m->argc[f]>4)return 1;
  if(m->return_types[f]>=N3T_NUM)return 1;
  for(int i=0;i<b->vars;i++)if(b->local[i].type>=N3T_NUM)return 1;
  for(int i=0;i<b->count;i++)
   if(b->ops[i].op>=I38_NUM_CONST&&b->ops[i].op!=I39_CLEAR)
    return 1;
 }
 return 0;
}
/* Root-release operations are required only by extended tagged programs.
 * Strip them before optimisation for the scalar IR: native GP36 bytes and
 * the N3TIR36 operation stream stay unchanged. */
static void n3ir39_strip_scalar_root_clears(N3IR31Module*m){
 if(n3ir38_has_dynamic(m))return;
 for(int fn=0;fn<m->count;fn++){
  N3IR31*b=&m->functions[fn];
  int write=0;
  for(int i=0;i<b->count;i++)
   if(b->ops[i].op!=I39_CLEAR)b->ops[write++]=b->ops[i];
  b->count=write;
 }
}
/* maturita2 B: tree-shaking for the PE64 tagged profiles.
 * Importing a std module used to spend the whole native function
 * budget on functions the program never calls (gestionale audit:
 * ~216 of 353 functions came from std). Reachability is exact at
 * this IR level: the only entry point is main, the only direct
 * function reference is I31_CALL (arg = function index), closures
 * go through the generated __fn_dispatch which calls every
 * lambda/wrapper directly, and graphs/records are not functions.
 * A lambda created inside a dead function therefore stays alive
 * while any indirect call keeps __fn_dispatch reachable: sound,
 * just conservative. Kept functions keep their original order;
 * call targets, main_index and the string-literal pool are
 * remapped/compacted. Literal references are exactly I35_LITERAL
 * args; private/record/graph/cap-root slots are appended after the
 * pool by the emitter and are unaffected. Record types are kept
 * whole (bounded by GP_MAXTYPE). NOD3_NO_TREE_SHAKE=1 disables it
 * for A/B measurement and diagnosis; NOD3_TREE_SHAKE_REPORT=1
 * prints before/after counts to stderr. */
static void n3ir37_tree_shake(N3IR31Module*m){
 const char*off=getenv("NOD3_NO_TREE_SHAKE");
 if(off&&off[0]&&strcmp(off,"0"))return;
 if(m->count<1||m->main_index<0||m->main_index>=m->count)return;
 const int before_fn=m->count,before_lit=m->text_literals;
 int*remap=(int*)malloc((size_t)m->count*sizeof(int));
 unsigned char*reach=(unsigned char*)calloc((size_t)m->count,1);
 int*stack=(int*)malloc((size_t)m->count*sizeof(int));
 if(!remap||!reach||!stack){free(remap);free(reach);free(stack);return;}
 int sp=0;
 /* Blocco C: the PE64 thread blob calls __fn_dispatch1 through a
  * registered pointer, with no I31_CALL in the IR; a reachable
  * try_thread_* builtin therefore keeps dispatch1 (and through
  * it every 1-arg lambda) alive. */
 int dispatch1=-1;
 for(int i=0;i<m->count;i++)
  if(!strcmp(m->names[i],"__fn_dispatch1"))dispatch1=i;
 reach[m->main_index]=1;stack[sp++]=m->main_index;
 while(sp>0){
  const N3IR31*b=&m->functions[stack[--sp]];
  for(int i=0;i<b->count;i++){
   int target=-1;
   if(b->ops[i].op==I31_CALL)target=b->ops[i].arg;
   else if(b->ops[i].op==I38_BUILTIN&&
           b->ops[i].arg>=N3B_TRY_THREAD_SPAWN&&
           b->ops[i].arg<=N3B_TRY_THREAD_CLOSE)target=dispatch1;
   if(target>=0&&target<m->count&&!reach[target]){
    reach[target]=1;stack[sp++]=target;
   }
  }
 }
 int kept=0;
 for(int i=0;i<m->count;i++)remap[i]=reach[i]?kept++:-1;
 if(kept<m->count){
  for(int i=0;i<m->count;i++){
   const int w=remap[i];
   if(w<0)continue;
   if(w!=i){
    /* Copy only the used ops plus the scalar tail: the fixed
     * 4096-op array would make shaking a 371-function program
     * memcpy ~37 MiB of mostly-empty IR. */
    const size_t tail=offsetof(N3IR31,count);
    memcpy(m->functions[w].ops,m->functions[i].ops,
           (size_t)m->functions[i].count*sizeof(N3IR31Op));
    memcpy((char*)&m->functions[w]+tail,
           (char*)&m->functions[i]+tail,sizeof(N3IR31)-tail);
    memcpy(m->names[w],m->names[i],sizeof(m->names[w]));
    m->argc[w]=m->argc[i];
    memcpy(m->arg_types[w],m->arg_types[i],sizeof(m->arg_types[w]));
    m->return_types[w]=m->return_types[i];
   }
   N3IR31*b=&m->functions[w];
   for(int j=0;j<b->count;j++)
    if(b->ops[j].op==I31_CALL&&b->ops[j].arg>=0&&
       b->ops[j].arg<before_fn&&remap[b->ops[j].arg]>=0)
     b->ops[j].arg=remap[b->ops[j].arg];
  }
  m->main_index=remap[m->main_index];
  m->count=kept;
 }
 /* Compact the literal pool to literals referenced by kept code. */
 if(m->text_literals>0){
  int*lit_remap=(int*)malloc((size_t)m->text_literals*sizeof(int));
  unsigned char*used=(unsigned char*)calloc((size_t)m->text_literals,1);
  if(lit_remap&&used){
   for(int i=0;i<m->count;i++){
    const N3IR31*b=&m->functions[i];
    for(int j=0;j<b->count;j++)
     if(b->ops[j].op==I35_LITERAL&&b->ops[j].arg>=0&&
        b->ops[j].arg<before_lit)
      used[b->ops[j].arg]=1;
   }
   int kept_lit=0;
   for(int i=0;i<before_lit;i++)lit_remap[i]=used[i]?kept_lit++:-1;
   if(kept_lit<before_lit){
    for(int i=0;i<before_lit;i++)
     if(lit_remap[i]>=0&&lit_remap[i]!=i)
      m->text_literal[lit_remap[i]]=m->text_literal[i];
    for(int i=0;i<m->count;i++){
     N3IR31*b=&m->functions[i];
     for(int j=0;j<b->count;j++)
      if(b->ops[j].op==I35_LITERAL&&b->ops[j].arg>=0&&
         b->ops[j].arg<before_lit&&lit_remap[b->ops[j].arg]>=0)
       b->ops[j].arg=lit_remap[b->ops[j].arg];
    }
    m->text_literals=kept_lit;
   }
  }
  free(lit_remap);free(used);
 }
 const char*report=getenv("NOD3_TREE_SHAKE_REPORT");
 if(report&&report[0]&&strcmp(report,"0"))
  fprintf(stderr,"[NOD3 tree-shake] functions %d->%d literals %d->%d\n",
          before_fn,m->count,before_lit,m->text_literals);
 free(remap);free(reach);free(stack);
}
static const char*n3ir39_export_type(const N3IR31Module*m,int ty){
 if(ty>=N3T_RECORD_BASE&&ty<N3T_RECORD_BASE+m->record_count)
  return m->record_defs[ty-N3T_RECORD_BASE].name;
 return n3ir36_type_name(ty);
}
static void n3ir36_json_string(FILE*f,const char*s){
 fputc('"',f);
 for(const unsigned char*p=(const unsigned char*)s;*p;p++){
  unsigned char ch=*p;
  if(ch=='"'||ch=='\\'){fputc('\\',f);fputc(ch,f);}
  else if(ch=='\n')fputs("\\n",f);
  else if(ch=='\r')fputs("\\r",f);
  else if(ch=='\t')fputs("\\t",f);
  else if(ch<32)fprintf(f,"\\u%04x",ch);
  else fputc(ch,f);
 }
 fputc('"',f);
}
static void n3ir36_export_ir(const N3IR31Module*m,FILE*f){
 const int dynamic=n3ir38_has_dynamic(m);
 char native_reason[200]={0};
 const int numeric_native=n42_validate(m,native_reason,sizeof(native_reason));
 char tagged_reason[200]={0};
 const int tagged_native=n43_validate(m,tagged_reason,sizeof(tagged_reason));
 fputs(m->graph_count?
       "{\"schema\":\"N3TIR41-v1\",\"semantics\":\"typed-general-graph-v1\",":
       m->record_count?
       "{\"schema\":\"N3TIR39-v1\",\"semantics\":\"typed-nominal-record-v1\",":
       dynamic?
       "{\"schema\":\"N3TIR38-v1\",\"semantics\":\"typed-dynamic-v1\",":
       "{\"schema\":\"N3TIR36-v1\",\"semantics\":\"typed-control-v1\",",f);
 fputs(dynamic?
       (numeric_native?
        "\"supported_targets\":[\"general-ir\",\"pe64-numeric\"],":
        "\"supported_targets\":[\"general-ir\"],"):
       "\"supported_targets\":[\"pe64-direct\",\"bounded-c11\",\"general-ir\"],",f);
 if(tagged_native||(numeric_native&&!dynamic)){
  fputs("\"opt_in_targets\":[",f);
  if(numeric_native&&!dynamic)fputs("\"pe64-numeric\"",f);
  if(tagged_native){
   if(numeric_native&&!dynamic)fputc(',',f);
   fputs("\"pe64-tagged\"",f);
  }
  fputs("],",f);
 }
 fputs(dynamic?
       "\"numeric\":{\"kind\":\"IEEE754-double\",\"integer_safe_range\":\"+/-9007199254740991\"},"
       "\"memory\":{\"kind\":\"tracing-GC\",\"budget_bytes\":67108864},":
       "\"numeric\":{\"kind\":\"exact-integer-division\",\"safe_range\":\"+/-9007199254740991\"},"
       "\"memory\":{\"kind\":\"process-lifetime\",\"budget_bytes\":67108864,\"max_text_bytes\":32767},",f);
 fputs(
       "\"runtime_profiles\":{"
       "\"pe64_direct\":{\"division\":\"exact-integer-or-exit2\",\"memory\":\"process-lifetime\",\"strings\":\"length-prefixed\"},"
       "\"bounded_c11\":{\"division\":\"exact-integer-or-exit2\",\"memory\":\"process-lifetime\",\"strings\":\"length-prefixed\"},"
       "\"general_ir\":{\"division\":\"IEEE754-fractional\",\"memory\":\"tracing-GC\",\"strings\":\"NUL-terminated\",\"I_O\":\"General-builtins\"}",f);
 if(numeric_native)
  fputs(",\"pe64_numeric\":{\"division\":\"IEEE754-fractional\","
        "\"memory\":\"stack-only\",\"numeric_bits\":64,"
        "\"print_num\":\"exact-decimal-at-most-6-fractional-digits-within-1e9\","
        "\"modulo\":\"integral-operands-only\",\"native_codegen\":true}",f);
 if(tagged_native)
  fputs(",\"pe64_tagged\":{\"numeric\":\"IEEE754-finite\","
        "\"abi\":\"nan-boxed-64-v1\",\"memory\":\"explicit-conservative-mark-sweep\","
        "\"max_heap_bytes\":67108864,\"objects\":[\"strings\",\"lists\",\"maps\",\"records\"],"
        "\"list_segment_capacity\":128,\"list_growth\":true,"
        "\"map_segment_capacity\":32,\"map_growth\":true,"
        "\"list_append\":\"cached-tail-constant-segment-traversal\","
        "\"list_len\":\"cached-total-constant-segment-traversal\","
        "\"map_len\":\"cached-total-constant-segment-traversal\","
        "\"map_index\":\"djb2-32-bucket256-linked-collisions\","
        "\"map_insert_search\":\"indexed-exact-string-equality\","
        "\"map_lookup_worst_case\":\"linear-collisions\","
        "\"map_enumeration\":\"insertion-order-managed-list\","
        "\"segment_address_stability\":true,"
        "\"record_nominality\":\"header-id-and-runtime-field-type-checks\","
        "\"record_direct_print\":true,"
        "\"map_key_equality\":\"bytes\","
        "\"gc_reachability\":\"transitive-list-map-record-segments\","
        "\"gc_scan_once_per_cycle\":true,"
        "\"gc_lookup\":\"adaptive-exact-address-temporary-hash-index\","
        "\"gc_index_min_objects\":4096,\"gc_index_max_objects\":262144,"
        "\"gc_index_scratch_max_bytes\":4194304,"
        "\"gc_lookup_fallback\":\"linear-outside-bounds-or-heapalloc-failure\","
        "\"gc_safepoints\":\"explicit\",\"automatic_gc\":false,"
        "\"collection_direct_print\":true,\"range_max_elements\":100000,"
        "\"native_codegen\":true}",f);
 fputs("},\"files\":[",f);
 for(int i=0;i<m->text_files;i++){
  if(i)fputc(',',f);
  n3ir36_json_string(f,m->text_file[i]);
 }
 fputs("],\"state_path\":",f);
 if(m->state_path[0])n3ir36_json_string(f,m->state_path);
 else fputs("null",f);
 fputs(",\"string_literals\":[",f);
 for(int i=0;i<m->text_literals;i++){
  if(i)fputc(',',f);
  fprintf(f,"{\"length\":%u,\"bytes_hex\":\"",m->text_literal[i].len);
  for(uint32_t j=0;j<m->text_literal[i].len;j++)
   fprintf(f,"%02x",(unsigned)m->text_literal[i].bytes[j]);
  fputs("\"}",f);
 }
 fputs("],\"record_types\":[",f);
 for(int ri=0;ri<m->record_count;ri++){
  const GPType*def=&m->record_defs[ri];
  if(ri)fputc(',',f);
  fputs("{\"name\":",f);n3ir36_json_string(f,def->name);
  fputs(",\"fields\":[",f);
  for(int fi=0;fi<def->fields;fi++){
   if(fi)fputc(',',f);
   fputs("{\"name\":",f);n3ir36_json_string(f,def->names[fi]);
   fputs(",\"type\":",f);n3ir36_json_string(f,def->types[fi]);
   fputc('}',f);
  }
  fputs("]}",f);
 }
 fputs("],\"graphs\":[",f);
 for(int gi=0;gi<m->graph_count;gi++){
  const GPGraph*g=&m->graph_parser->graphs[gi];
  if(gi)fputc(',',f);
  fputs("{\"alias\":",f);n3ir36_json_string(f,g->alias);
  fprintf(f,",\"inputs\":%d,\"seek\":%s}",
          g->inputs,g->mod->has_seek?"true":"false");
 }
 fprintf(f,"],\"main_index\":%d,\"functions\":[",m->main_index);
 for(int fn=0;fn<m->count;fn++){
  const N3IR31*b=&m->functions[fn];
  if(fn)fputc(',',f);
  fputs("{\"name\":",f);n3ir36_json_string(f,m->names[fn]);
  fputs(",\"returns\":",f);n3ir36_json_string(f,n3ir39_export_type(m,m->return_types[fn]));
  fputs(",\"arguments\":[",f);
  for(int j=0;j<m->argc[fn];j++){
   if(j)fputc(',',f);
   fputs("{\"name\":",f);n3ir36_json_string(f,b->local[j].name);
   fputs(",\"type\":",f);n3ir36_json_string(f,n3ir39_export_type(m,m->arg_types[fn][j]));
   fputc('}',f);
  }
  fputs("],\"locals\":[",f);
  for(int j=0;j<b->vars;j++){
   if(j)fputc(',',f);
   fputs("{\"name\":",f);n3ir36_json_string(f,b->local[j].name);
   fputs(",\"type\":",f);n3ir36_json_string(f,n3ir39_export_type(m,b->local[j].type));
   fprintf(f,",\"mutable\":%s}",b->local[j].mutable?"true":"false");
  }
  fprintf(f,"],\"blocks\":%d,\"max_stack\":%d,\"ops\":[",b->labels,b->max_stack);
  for(int i=0;i<b->count;i++){
   const N3IR31Op*o=&b->ops[i];
   if(i)fputc(',',f);
   fputs("{\"op\":",f);n3ir36_json_string(f,n3ir31_name(o->op));
   fputs(",\"type\":",f);n3ir36_json_string(f,n3ir39_export_type(m,o->type));
   fprintf(f,",\"arg\":%d,\"immediate\":\"%" PRId64 "\",\"line\":%d",
           o->arg,o->value,o->line);
   if(o->op==I38_NUM_CONST){
    double number=0;memcpy(&number,&o->value,sizeof(number));
    fprintf(f,",\"number\":%.17g",number);
   }
   if(o->op==I38_BUILTIN){
    fputs(",\"builtin\":",f);
    n3ir36_json_string(f,n3ir38_builtin_name(o->arg));
   }
   if(o->op==I39_RECORD_NEW){
    fputs(",\"record_type\":",f);
    n3ir36_json_string(f,m->record_defs[o->arg].name);
   }
   if(o->op==I39_RECORD_GET||o->op==I39_RECORD_SET){
    fputs(",\"field\":",f);
    n3ir36_json_string(f,m->field_names[o->arg]);
   }
   if(o->op==I41_GRAPH){
    fputs(",\"graph_alias\":",f);
    n3ir36_json_string(f,m->graph_parser->graphs[o->arg].alias);
    fprintf(f,",\"graph_seek\":%s,\"graph_args\":%d",
            ((o->value>>16)&1)?"true":"false",(int)(o->value&65535));
   }
   fputc('}',f);
  }
  fputs("]}",f);
 }
 fputs("]}\n",f);
}
/* Single typed frontend/optimizer for all target emitters. */
static int n3ir37_unified_cli(int argc,char**argv){
 if(argc<3)return 2;
 const int json=!strcmp(argv[1],"--ir36-ir");
 const int oldjson=!strcmp(argv[1],"--ir36-json");
 const int auto_general=!strcmp(argv[1],"--general-auto");
 const int general=auto_general||!strcmp(argv[1],"--general-ir");
 const int native=!strcmp(argv[1],"--ir36-native");
 const int native_num=!strcmp(argv[1],"--ir42-native-num");
 const int native_auto_gc=!strcmp(argv[1],"--ir59-native-auto-gc")||
  !strcmp(argv[1],"--ir79-native-auto-gc-aslr-unwind")||
  !strcmp(argv[1],"--ir80-native-unicode-files");
 const int native_aslr=!strcmp(argv[1],"--ir74-native-aslr");
 const int native_unwind=!strcmp(argv[1],"--ir75-native-unwind");
 const int native_combined=!strcmp(argv[1],"--ir76-native-aslr-unwind")||
  !strcmp(argv[1],"--ir79-native-auto-gc-aslr-unwind")||
  !strcmp(argv[1],"--ir80-native-unicode-files");
 const int native_tagged=native_auto_gc||native_aslr||native_unwind||
  native_combined||!strcmp(argv[1],"--ir43-native-tagged");
 const int c11=!strcmp(argv[1],"--ir36-c11");
 const int dump=json||oldjson;
 if(!(dump||general||native||native_num||native_tagged||c11)||
    (dump&&argc!=3)||(!dump&&argc!=4))
  return 2;
 const char*source=argv[2],*destination=dump?NULL:argv[3];
 size_t slen=strlen(source),dlen=dump?0:strlen(destination);
 if(slen<3||_stricmp(source+slen-3,".n3")||
    (!dump&&(dlen<((native||native_num||native_tagged)?5u:3u)||
                  _stricmp(destination+dlen-((native||native_num||native_tagged)?4:2),
                  (native||native_num||native_tagged)?".exe":".c")||
                  !strcmp(source,destination)||
                  gp_same_existing_file(source,destination))))
  return 2;
 GPParser*p=(GPParser*)calloc(1,sizeof(*p));
 N3IR31Module*m=(N3IR31Module*)calloc(1,sizeof(*m));
 if(!p||!m){free(p);free(m);return 2;}
 GPModules context={0};
 context.cap=4096;context.all=(GPToken*)calloc((size_t)context.cap,sizeof(GPToken));
 if(!context.all){free(p);free(m);return 2;}
 volatile int result=2,emitter_attempted=0;
 n3ir36_active=1;n3ir35_active=1;n3ir34_active=1;
 n3ir40_general_extended=general||json;
 n3ir45_tagged_frontend=native_tagged;
 n3ir59_auto_gc_frontend=native_auto_gc;
 n3ir32_active=1;n3ir33_active=native?1:0;
 if(!setjmp(p->abort)){
    p->size=1;p->ts=(GPToken*)gp_track(p,calloc(1,sizeof(GPToken)));
    p->ts[0].line=1;p->ts[0].col=1;
    gp_import_module(p,&context,source,0,"");
    gp_release(p,p->ts);p->ts=context.all;p->size=context.count;
    gp_rewrite_namespaces(p);
    /* SUPERARE2 blocco 4: the IR79 native runtime enforces the
     * agent budgets/audit/seed (src/nod3_ir85_agent.h). Every other
     * unified profile still refuses agent programs instead of
     * silently dropping enforcement; --general-auto then falls back
     * to the legacy General backend, which enforces them too. */
    if(p->agent_declared&&!dump&&
       strcmp(argv[1],"--ir79-native-auto-gc-aslr-unwind"))
     gp_fail(p,"intent agent budgets/audit are enforced by the "
               "General backend and PE64 IR79 only; this profile "
               "refused (no silent downgrade)");
    if(p->size>=GP_MAXTOK)gp_fail(p,"NOD3 unified typed IR token limit");
    GPToken*eof=&p->ts[p->size++];
    eof->kind=GP_END;eof->line=1;eof->col=1;eof->file_id=0;
    eof->s=NULL;gp_token_set(p,eof,"<eof>");
    p->pos=0;gp_signatures(p);
    n3ir31_parse(p,m);
    /* maturita2 B: PE64 tagged profiles emit only code reachable
     * from main (see n3ir37_tree_shake). General/C11/JSON exports
     * keep the whole module, byte-identical to before. */
    if(native_tagged)n3ir37_tree_shake(m);
    n3ir39_strip_scalar_root_clears(m);
    if(!n3ir32_optimize(m))gp_fail(p,"NOD3 unified liveness failed");
    if((native||c11||oldjson)&&n3ir38_has_dynamic(m))
     gp_fail(p,"dynamic types/ops require --general-ir (native ABI unsupported)");
    if(json){n3ir36_export_ir(m,stdout);result=0;}
    else if(oldjson){n3ir31_json(m,stdout);result=0;}
    else if(native)result=n3ir31_emit_pe(m,destination)?0:2;
    else if(native_num)result=n42_emit_pe(m,destination)?0:2;
    else if(native_tagged){
     n3ir43_active=1;n3ir59_auto_gc_active=native_auto_gc;
     n3ir74_aslr_active=native_aslr||native_combined;
     n3ir75_unwind_active=native_unwind||native_combined;
     n3ir76_combined_active=native_combined;
     n3ir80_unicode_active=!strcmp(argv[1],"--ir80-native-unicode-files");
     result=n43_emit_pe(m,destination)?0:2;
     n3ir80_unicode_active=0;n3ir76_combined_active=0;n3ir75_unwind_active=0;
     n3ir74_aslr_active=0;n3ir59_auto_gc_active=0;n3ir43_active=0;
    }
    else if(general){
     emitter_attempted=1;
     result=n3ir37_emit_general(m,destination)?0:2;
    }
    else result=n3ir36_emit_c11(m,destination)?0:2;
 }
 char ir_error[512]={0};
 if(result)snprintf(ir_error,sizeof(ir_error),"%s",
                    p->error[0]?p->error:"emitter failed");
 if(result&&!auto_general)
  fprintf(stderr,"[NOD3 unified typed frontend] %s\n",ir_error);
 n3ir36_active=0;n3ir35_active=0;n3ir34_active=0;
 n3ir40_general_extended=0;n3ir45_tagged_frontend=0;
 n3ir59_auto_gc_frontend=0;n3ir59_auto_gc_active=0;
 n3ir74_aslr_active=0;n3ir75_unwind_active=0;n3ir76_combined_active=0;n3ir80_unicode_active=0;
 n3ir32_active=0;n3ir33_active=0;
 for(int i=0;i<p->ntemps;i++)free(p->temps[i]);
 free(p->pending_allocation);
 gp_intern_free(p);
 free(p->temps);free(p->out.data);free(context.all);free(p);free(m);
 if(auto_general){
  if(result&&!emitter_attempted){
   /* Unsupported syntax or IR resource limits are retried through the
    * original full General parser. This is explicit, never silent. */
   fprintf(stderr,"[NOD3 General-auto] IR rejected: %.360s\n"
                  "[NOD3 General-auto] backend=legacy-general (fallback)\n",
                  ir_error);
   return n3_general_compile(source,destination);
  }
  if(result){
   fprintf(stderr,"[NOD3 General-auto] IR emitter failed, no fallback: %s\n",
                   ir_error);
   return (int)result;
  }
  fprintf(stderr,"[NOD3 General-auto] backend=shared-ir\n");
 }
 return (int)result;
}
#endif
