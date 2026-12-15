/* NOD3 Macro A: General-runtime backend for the *same* typed body IR.
 * Emits tagged N3GValue objects with registered GC roots. The canonical
 * source parser is nod3_ir37_control_core.h; no new source grammar exists.
 * This is an opt-in bridge, not the complete --general compiler.
 */
#ifndef NOD3_IR37_GENERAL_EMIT_H
#define NOD3_IR37_GENERAL_EMIT_H
#include "nod3_ir41_graph_emit.h"
static const char* n3ir37_gentype(const N3IR31Module*m,int type){
 if(type>=N3T_RECORD_BASE&&type<N3T_RECORD_BASE+m->record_count)
  return m->record_defs[type-N3T_RECORD_BASE].name;
 return type==T_INT?"int":type==T_BOOL?"bool":type==T_STR?"str":
  type==N3T_NUM?"num":type==N3T_NIL?"nil":
  type==N3T_LIST?"list":type==N3T_MAP?"map":
  type==N3T_FN?"fn":"any";
}
static const char* n3ir37_genoperator(int op){
 switch(op){
 case I31_ADD:case I31_ADDC:case I31_IADD:return "+";
 case I31_SUB:case I31_SUBC:case I31_ISUB:return "-";
 case I31_MUL:case I31_MULC:case I31_IMUL:return "*";
 case I31_DIV:return "/";
 case I31_MOD:case I31_MODC:case I31_IMOD:return "%";
 case I31_LT:return "<";
 case I31_LE:return "<=";
 case I31_GT:return ">";
 case I31_GE:return ">=";
 case I31_EQ:return "==";
 case I31_NE:return "!=";
 default:return NULL;
 }
}
static int n3ir37_emit_general(const N3IR31Module*m,const char*destination){
 if(!m||!destination||strlen(destination)>3800)return 0;
 /* The legacy General language does not define GP34 binary-state builtin.
  * Reject it; do not invent General semantics for state_load/save. */
 for(int fn=0;fn<m->count;fn++)
  for(int j=0;j<m->functions[fn].count;j++){
   int op=m->functions[fn].ops[j].op;
   if(op==I31_STATE_LOAD||op==I31_STATE_SAVE){
    fprintf(stderr,"[NOD3 General-IR] state_load/save not in public General runtime\n");
    return 0;
   }
 }
 char temp[4096];
 int n=snprintf(temp,sizeof(temp),"%s.n3tmp.%lu",destination,
          (unsigned long)GetCurrentProcessId());
 if(n<0||(size_t)n>=sizeof(temp))return 0;
 FILE*f=fopen(temp,"wb");if(!f)return 0;
 fputs("/* Generated from N3TIR36/38/39 into the General tagged runtime.\n"
       " * This is a typed subset, not all NOD3 General. */\n"
       "#include \"nod3_general_runtime.h\"\n"
       "static N3GValue n3t_pop(N3GValue*s,int*sp){\n"
       " if(*sp<1)n3g_error(\"typed IR stack underflow\");\n"
       " N3GValue v=s[--*sp];s[*sp]=n3g_nil();return v;\n"
       "}\n",f);
 for(int i=0;i<m->text_literals;i++){
   const uint32_t len=m->text_literal[i].len;
   int bad=0;
   for(uint32_t j=0;j<len;j++)
    if(m->text_literal[i].bytes[j]==0)bad=1;
   if(bad){
    fprintf(stderr,"[NOD3 General-IR] embedded NUL unsupported in General strings\n");
    fclose(f);remove(temp);return 0;
   }
   fprintf(f,"static const unsigned char n3lit_%d[]={",i);
   for(uint32_t j=0;j<len;j++)
    fprintf(f,"%u,",(unsigned)m->text_literal[i].bytes[j]);
   fputs("0};\n",f);
 }
 if(!n3ir41_emit_graphs(f,m)){
  fprintf(stderr,"[NOD3 General-IR] graph C11 emission failed\n");
  fclose(f);remove(temp);return 0;
 }
 for(int kind=0;kind<2;kind++){
  fprintf(f,"const char* n3g_cap_roots_%d[]={",kind);
  int roots=m->graph_parser?m->graph_parser->cap_nroots[kind]:0;
  for(int i=0;i<roots;i++)
   fprintf(f,"%s\"%s\"",i?",":"",m->graph_parser->cap_roots[kind][i]);
  fprintf(f,"%s};\n",roots?"":"\"\"");
 }
 fprintf(f,"static const char* n3files[%d]={",m->text_files?m->text_files:1);
 for(int i=0;i<m->text_files;i++)
   fprintf(f,"%s\"%s\"",i?",":"",m->text_file[i]);
 if(m->text_files==0)fputs("\"\"",f);
 fputs("};\n",f);
 /* Reuse nominal record metadata collected by the General signature pass. */
 for(int ri=0;ri<m->record_count;ri++){
  const GPType*def=&m->record_defs[ri];
  fprintf(f,"static const char* n3r_fields_%d[]={",ri);
  for(int fi=0;fi<def->fields;fi++)
   fprintf(f,"%s\"%s\"",fi?",":"",def->names[fi]);
  fputs("};\n",f);
  fprintf(f,"static const char* n3r_types_%d[]={",ri);
  for(int fi=0;fi<def->fields;fi++)
   fprintf(f,"%s\"%s\"",fi?",":"",def->types[fi]);
  fputs("};\n",f);
 }
 for(int fn=0;fn<m->count;fn++){
  fprintf(f,"static N3GValue n3gen_%d(",fn);
  for(int a=0;a<m->argc[fn];a++)
   fprintf(f,"%sN3GValue arg%d",a?",":"",a);
  if(!m->argc[fn])fputs("void",f);
  fputs(");\n",f);
 }
 for(int fn=0;fn<m->count;fn++){
  const N3IR31*b=&m->functions[fn];
  fprintf(f,"static N3GValue n3gen_%d(",fn);
  for(int a=0;a<m->argc[fn];a++)
   fprintf(f,"%sN3GValue arg%d",a?",":"",a);
  if(!m->argc[fn])fputs("void",f);
  fputs("){\n",f);
  fprintf(f,
    "N3GValue s[128]={0},v[64]={0};int sp=0;\n"
    "n3g_enter(\"%s\");n3g_roots_register(v,64,s,128);\n",
    m->names[fn]);
  for(int a=0;a<m->argc[fn];a++)
   fprintf(f,"v[%d]=n3g_typed(arg%d,\"%s\");\n",a,a,
       n3ir37_gentype(m,m->arg_types[fn][a]));
  fputs("goto B0;\n",f);
  for(int i=0;i<b->count;i++){
   const N3IR31Op o=b->ops[i];
   switch(o.op){
    case I31_LABEL:
      fprintf(f,"B%d:;if(sp==0)n3g_tmps_reset(NULL,0);\n",o.arg);break;
    case I31_CONST:
      if(o.type==T_BOOL)
       fprintf(f,"s[sp++]=n3g_bool(%d);\n",o.value!=0);
      else
       fprintf(f,"s[sp++]=n3g_num((double)(%" PRId64 "LL));\n",o.value);
      break;
    case I38_NUM_CONST:{
      double number=0;memcpy(&number,&o.value,sizeof(number));
      if(!isfinite(number)){fclose(f);remove(temp);return 0;}
      fprintf(f,"s[sp++]=n3g_num(%.17g);\n",number);break;
    }
    case I38_NIL_CONST:fputs("s[sp++]=n3g_nil();\n",f);break;
    case I38_BOOL_CONST:fprintf(f,"s[sp++]=n3g_bool(%d);\n",o.value!=0);break;
    case I31_LOCAL:fprintf(f,"s[sp++]=v[%d];\n",o.arg);break;
    case I31_SET:
      fprintf(f,"v[%d]=n3g_typed(n3t_pop(s,&sp),\"%s\");\n",
              o.arg,n3ir37_gentype(m,b->local[o.arg].type));break;
    case I31_SETCONST:
      if(b->local[o.arg].type==T_BOOL)
       fprintf(f,"v[%d]=n3g_bool(%d);\n",o.arg,o.value!=0);
      else
       fprintf(f,"v[%d]=n3g_typed(n3g_num((double)(%" PRId64 "LL)),\"%s\");\n",
            o.arg,o.value,n3ir37_gentype(m,b->local[o.arg].type));
      break;
    case I31_MOVLOCAL:
      fprintf(f,"v[%d]=n3g_typed(v[%" PRId64 "],\"%s\");\n",
         o.arg,o.value,n3ir37_gentype(m,b->local[o.arg].type));break;
    case I31_NEG:fputs("s[sp-1]=n3g_unary(\"-\",s[sp-1]);\n",f);break;
    case I31_NOT:fputs("s[sp-1]=n3g_unary(\"!\",s[sp-1]);\n",f);break;
    case I31_ADDC:case I31_SUBC:case I31_MULC:case I31_MODC:{
      const char* name=n3ir37_genoperator(o.op);
      fprintf(f,"s[sp-1]=n3g_binary(\"%s\",s[sp-1],n3g_num((double)(%" PRId64 "LL)));\n",
        name,o.value);break;
    }
    case I31_IADD:case I31_ISUB:case I31_IMUL:case I31_IMOD:{
      const char*name=n3ir37_genoperator(o.op);
      fprintf(f,"v[%d]=n3g_typed(n3g_binary(\"%s\",v[%d],n3g_num((double)(%" PRId64 "LL))),\"%s\");\n",
        o.arg,name,o.arg,o.value,n3ir37_gentype(m,b->local[o.arg].type));break;
    }
    case I31_CMPC:{
      const char*cmp=n3ir37_genoperator(o.arg);
      if(!cmp){fclose(f);remove(temp);return 0;}
      fprintf(f,"s[sp-1]=n3g_binary(\"%s\",s[sp-1],n3g_num((double)(%" PRId64 "LL)));\n",
       cmp,o.value);break;
    }
    case I31_ADD:case I31_SUB:case I31_MUL:case I31_DIV:case I31_MOD:
    case I31_LT:case I31_LE:case I31_GT:case I31_GE:case I31_EQ:case I31_NE:
    case I38_BIN:{
      const char*name=n3ir37_genoperator(o.op==I38_BIN?o.arg:o.op);
      if(!name){fclose(f);remove(temp);return 0;}
      fprintf(f,"{N3GValue b=n3t_pop(s,&sp),a=n3t_pop(s,&sp);"
        "s[sp++]=n3g_binary(\"%s\",a,b);}\n",name);break;
    }
    case I31_CALL:{
      const int nargs=(int)o.value;
      /* Keep all arguments in the caller's registered evaluation stack
       * while the callee executes: the callee may explicitly call gc().
       * Popping before the call makes heap arguments invisible to GC. */
      fprintf(f,"{int n3base=sp-%d;N3GValue out=n3gen_%d(",nargs,o.arg);
      for(int a=0;a<nargs;a++)
       fprintf(f,"%ss[n3base+%d]",a?",":"",a);
      fputs(");while(sp>n3base)(void)n3t_pop(s,&sp);s[sp++]=out;}\n",f);
      break;
    }
    case I41_GRAPH:{
      const int argc=(int)(o.value&65535);
      const int seeking=(int)((o.value>>16)&1);
      if(o.arg<0||o.arg>=m->graph_count||argc<0||argc>GP_MAXARGS){
       fclose(f);remove(temp);return 0;
      }
      fprintf(f,"{int n3base=sp-%d;N3GValue out=n3g_graph_%d(%d,%d,&s[n3base]);"
                "while(sp>n3base)(void)n3t_pop(s,&sp);s[sp++]=out;}\n",
              argc,o.arg,seeking,argc);
      break;
    }
    case I39_RECORD_NEW:{
      const int rec=o.arg,argc=(int)o.value;
      if(rec<0||rec>=m->record_count||argc!=m->record_defs[rec].fields){
       fclose(f);remove(temp);return 0;
      }
      fprintf(f,"{int n3base=sp-%d;N3GValue out=n3g_record_create(\"%s\",%d,n3r_fields_%d,n3r_types_%d,&s[n3base]);",
              argc,m->record_defs[rec].name,argc,rec,rec);
      fputs("while(sp>n3base)(void)n3t_pop(s,&sp);s[sp++]=out;}\n",f);
      break;
    }
    case I39_RECORD_GET:case I39_RECORD_SET:{
      if(o.arg<0||o.arg>=m->field_name_count){
       fclose(f);remove(temp);return 0;
      }
      const char*field=m->field_names[o.arg];
      if(o.op==I39_RECORD_GET)
       fprintf(f,"s[sp-1]=n3g_record_get(s[sp-1],\"%s\");\n",field);
      else
       fprintf(f,"{N3GValue value=n3t_pop(s,&sp),object=n3t_pop(s,&sp);"
                 "n3g_record_set(object,\"%s\",value);}\n",field);
      break;
    }
    case I39_CLEAR:
      fprintf(f,"v[%d]=n3g_nil();\n",o.arg);break;
    case I38_UNARY:
      fprintf(f,"s[sp-1]=n3g_unary(\"%s\",s[sp-1]);\n",
              o.arg==1?"-":"!");break;
    case I38_INDEX:
      fputs("{N3GValue key=n3t_pop(s,&sp),obj=n3t_pop(s,&sp);"
            "s[sp++]=n3g_get(obj,key);}\n",f);break;
    case I38_DROP:fputs("(void)n3t_pop(s,&sp);\n",f);break;
    case I38_BUILTIN:{
      if(o.arg==N3B_CHECK){
       fprintf(f,"s[sp-1]=n3g_check_value(s[sp-1],\"%s\");\n",
               n3ir37_gentype(m,(int)o.value));
       break;
      }
      if(o.arg==N3B_CAP_CHECK){
       fprintf(f,"s[sp-1]=n3g_cap_check(s[sp-1],n3g_cap_roots_%d,%d);\n",
               (int)o.value,
               m->graph_parser?m->graph_parser->cap_nroots[(int)o.value]:0);
       break;
      }
      if(o.arg==N3B_JSON_PARSE){
       fputs("s[sp-1]=n3g_json_parse(s[sp-1]);\n",f);
       break;
      }
      if(o.arg==N3B_JSON_WRITE){
       fputs("s[sp-1]=n3g_json_write(s[sp-1]);\n",f);
       break;
      }
      if(o.arg==N3B_UPPER){
       fputs("s[sp-1]=n3g_upper(s[sp-1]);\n",f);
       break;
      }
      if(o.arg==N3B_PARSE_INT_OR){
       fputs("{int n3base=sp-2;N3GValue out=n3g_parse_int_or("
             "s[n3base],s[n3base+1]);"
             "while(sp>n3base)(void)n3t_pop(s,&sp);s[sp++]=out;}\n",f);
       break;
      }
      if(o.arg==N3B_CSV_NEXT){
       fputs("{int n3base=sp-2;N3GValue out=n3g_csv_next("
             "s[n3base],s[n3base+1]);"
             "while(sp>n3base)(void)n3t_pop(s,&sp);s[sp++]=out;}\n",f);
       break;
      }
      if(o.arg==N3B_RASTER_SHADED){
       if(o.value!=10){fclose(f);remove(temp);return 0;}
       fputs("{int n3base=sp-10;N3GValue out=n3g_raster_shaded("
             "s[n3base],s[n3base+1],s[n3base+2],s[n3base+3],"
             "s[n3base+4],s[n3base+5],s[n3base+6],s[n3base+7],"
             "s[n3base+8],s[n3base+9]);"
             "while(sp>n3base)(void)n3t_pop(s,&sp);s[sp++]=out;}\n",f);
       break;
      }
      if(o.arg==N3B_SORT_KEYED){
       if(o.value!=3){fclose(f);remove(temp);return 0;}
       fputs("{int n3base=sp-3;N3GValue out=n3g_sort_keyed("
             "s[n3base],s[n3base+1],s[n3base+2]);"
             "while(sp>n3base)(void)n3t_pop(s,&sp);s[sp++]=out;}\n",f);
       break;
      }
      if(o.arg==N3B_STRLIST_OP){
       if(o.value<0||o.value>13){fclose(f);remove(temp);return 0;}
       fprintf(f,"{int n3base=sp-3;N3GValue out=n3g_strlist_op("
             "s[n3base],s[n3base+1],s[n3base+2],%d);"
             "while(sp>n3base)(void)n3t_pop(s,&sp);s[sp++]=out;}\n",
             (int)o.value);
       break;
      }
      if(o.arg==N3B_HASH){
       if(o.value<0||o.value>4){fclose(f);remove(temp);return 0;}
       fprintf(f,"s[sp-1]=n3g_hash(s[sp-1],%d);\n",(int)o.value);
       break;
      }
      if(o.arg>=N3B_FN_NEW&&o.arg<=N3B_FN_ENV){
       const int argc=(int)o.value;
       const char*fn=o.arg==N3B_FN_NEW?"n3g_fn_new":
         o.arg==N3B_FN_ID?"n3g_fn_id":"n3g_fn_env";
       fprintf(f,"{int n3base=sp-%d;N3GValue out=%s(",argc,fn);
       for(int a=0;a<argc;a++)fprintf(f,"%ss[n3base+%d]",a?",":"",a);
       fputs(");while(sp>n3base)(void)n3t_pop(s,&sp);s[sp++]=out;}\n",f);
       break;
      }
      const int argc=(int)o.value;
      const char*name=n3ir38_builtin_name(o.arg);
      if(!name||argc<0||argc>GP_MAXARGS){fclose(f);remove(temp);return 0;}
      fprintf(f,"{int n3base=sp-%d;N3GValue out=n3g_builtin(\"%s\",%d",
              argc,name,argc);
      for(int a=0;a<argc;a++)fprintf(f,",s[n3base+%d]",a);
      fputs(");while(sp>n3base)(void)n3t_pop(s,&sp);s[sp++]=out;}\n",f);
      break;
    }
    case I31_JUMP:fprintf(f,"goto B%d;\n",o.arg);break;
    case I31_JZERO:fprintf(f,"if(!n3g_truth(n3t_pop(s,&sp)))goto B%d;\n",o.arg);break;
    case I31_PRINT:case I35_PRINT_TEXT:case I38_PRINT:
      fputs("(void)n3g_builtin(\"print\",1,n3t_pop(s,&sp));\n",f);break;
    case I31_RETURN:
      fprintf(f,"return n3g_return(n3t_pop(s,&sp),\"%s\");\n",
              n3ir37_gentype(m,m->return_types[fn]));break;
    case I35_LITERAL:
      fprintf(f,"s[sp++]=n3g_str((const char*)n3lit_%d);\n",o.arg);break;
    case I35_STDIN:
      fputs("s[sp++]=n3g_builtin(\"read_stdin\",0);\n",f);break;
    case I35_READ_TEXT:
      fprintf(f,"s[sp++]=n3g_builtin(\"read_text\",1,n3g_str(n3files[%d]));\n",o.arg);break;
    case I35_WRITE_TEXT:case I35_APPEND_TEXT:
      fprintf(f,"(void)n3g_builtin(\"%s\",2,n3g_str(n3files[%d]),n3t_pop(s,&sp));\n",
          o.op==I35_WRITE_TEXT?"write_text":"append_text",o.arg);break;
    case I35_STRLEN:
      fputs("s[sp-1]=n3g_builtin(\"len\",1,s[sp-1]);\n",f);break;
    case I35_CONCAT:
      fputs("{N3GValue b=n3t_pop(s,&sp),a=n3t_pop(s,&sp);"
            "s[sp++]=n3g_binary(\"+\",a,b);}\n",f);break;
    case I35_EQ:case I35_NE:
      fprintf(f,"{N3GValue b=n3t_pop(s,&sp),a=n3t_pop(s,&sp);"
        "s[sp++]=n3g_binary(\"%s\",a,b);}\n",
        o.op==I35_EQ?"==":"!=");break;
    default:
      fprintf(stderr,"[NOD3 General-IR] unsupported opcode %d\n",o.op);
      fclose(f);remove(temp);return 0;
   }
  }
  fputs("n3g_error(\"typed IR function fell through\");return n3g_nil();\n}\n",f);
 }
 fprintf(f,"int main(int argc,char**argv){\n"
  "n3g_set_program_args(argc,argv);\n"
  "N3GValue result=n3gen_%d();int code=0;\n"
  "if(result.kind==N3G_NUMBER){double n=result.as.number;\n"
  "if(n<0||n>255||floor(n)!=n)n3g_error(\"main result must be 0..255 integer\");\n"
  "code=(int)n;}else if(result.kind!=N3G_NIL)n3g_error(\"main must return number or nil\");\n"
  "n3g_cleanup();return code;}\n",m->main_index);
 int ok=fflush(f)==0&&_commit(_fileno(f))==0;
 if(fclose(f)!=0)ok=0;
 if(!ok||!MoveFileExA(temp,destination,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
  remove(temp);return 0;
 }
 return 1;
}
#endif
