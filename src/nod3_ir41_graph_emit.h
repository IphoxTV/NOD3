/* NOD3 Macro A N3TIR41: graph bridge for the shared General-IR emitter.
 * The graph parser, optimizer and C11 kernel emitter are exactly the same
 * as the historical General path. Only the surrounding typed body uses IR.
 * GPParser is borrowed only during a synchronous compile invocation.
 */
#ifndef NOD3_IR41_GRAPH_EMIT_H
#define NOD3_IR41_GRAPH_EMIT_H
static int n3ir41_emit_graphs(FILE*f,const N3IR31Module*m){
 if(!m->graph_count)return 1;
 const GPParser*p=m->graph_parser;
 if(!p||m->graph_count!=p->ng)return 0;
 for(int gi=0;gi<m->graph_count;gi++){
  const GPGraph*g=&p->graphs[gi];
  FILE*temp=tmpfile();
  if(!temp)return 0;
  char tag[32];
  snprintf(tag,sizeof(tag),"general_graph_%d",gi);
  if(!emit_c11_app_stream(g->mod,temp,tag,true)){
   fclose(temp);return 0;
  }
  if(fseek(temp,0,SEEK_END)!=0){fclose(temp);return 0;}
  long n=ftell(temp);
  if(n<0||n>800000||fseek(temp,0,SEEK_SET)!=0){
   fclose(temp);return 0;
  }
  char*fragment=(char*)malloc((size_t)n+1);
  if(!fragment){fclose(temp);return 0;}
  int ok=fread(fragment,1,(size_t)n,temp)==(size_t)n;
  fragment[n]=0;
  if(fclose(temp)!=0)ok=0;
  if(!ok){free(fragment);return 0;}
  fprintf(f,"\n#define N3AppState n3g_graph_%d_state\n"
            "#define nod3_eval_state n3g_graph_%d_eval\n"
            "#define nod3_seek_sampled n3g_graph_%d_seek\n",gi,gi,gi);
  if(fwrite(fragment,1,(size_t)n,f)!=(size_t)n){free(fragment);return 0;}
  free(fragment);
  fputs("\n#undef N3AppState\n#undef nod3_eval_state\n"
        "#undef nod3_seek_sampled\n",f);
  fprintf(f,"static N3GValue n3g_graph_%d(int do_seek,int argc,"
            "const N3GValue* args){\n"
            " (void)args;if(argc!=%d)"
            "n3g_error(\"graph arity mismatch\");\n"
            " n3g_graph_%d_state state={0};\n",gi,g->inputs,gi);
  int arg=0;
  for(int j=0;j<g->mod->node_count;j++){
   const N3AstNode*node=&g->mod->nodes[j];
   if(node->kind==NODE_INPUT)
    fprintf(f," state.%s=n3g_number(args[%d]);\n",node->name,arg++);
  }
  fputs(" N3LiveStudioFrame frame;int found=1;\n",f);
  if(g->mod->has_seek)
   fprintf(f," if(do_seek)found=n3g_graph_%d_seek(&state,&frame);"
             "else n3g_graph_%d_eval(&state,&frame);\n",gi,gi);
  else
   fprintf(f," if(do_seek)n3g_error(\"graph has no seek\");"
             "n3g_graph_%d_eval(&state,&frame);\n",gi);
  fputs(" N3GValue result=n3g_map();\n",f);
  for(int j=0;j<g->mod->node_count;j++){
   const N3AstNode*node=&g->mod->nodes[j];
   fprintf(f," n3g_set(result,n3g_str(\"%s\"),n3g_num(state.%s));\n",
           node->name,node->name);
  }
  fputs(" n3g_set(result,n3g_str(\"proofs_ok\"),"
        "n3g_bool(frame.all_proofs_valid));\n"
        " n3g_set(result,n3g_str(\"seek_found\"),n3g_bool(found));\n"
        " return result;\n}\n",f);
 }
 return !ferror(f);
}
#endif
