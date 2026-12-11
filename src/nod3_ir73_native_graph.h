/* N3TIR73 — general numeric graph lowering into direct PE64.
 *
 * Every graph source is parsed/validated by the original NOD3 numeric
 * compiler. This emitter consumes its graph AST and RPN, not source name
 * patterns or a hard-coded parabola kernel.
 *
 * Supported native graph profile (initial): <=4 graph imports, <=16 nodes,
 * <=4 numeric inputs, <=4 seek axes, add/subtract/multiply/divide, literal or
 * variable >=/<= proofs, deterministic 5x101 coordinate seek.
 * Arithmetic includes safe divide /? and NaN-fallback ?:, following the
 * original C11 graph runtime contract without introducing a CRT.
 *
 * Result is an ordinary GC-managed map with all node keys, proofs_ok and
 * seek_found, directly interoperable with existing General map operations.
 *
 * Scratch registers: R13 points to 2304-byte graph temporary frame;
 * cur, best, original each reserve 64 doubles at offsets 0,512,1024.
 * R13 is a saved nonvolatile register in the containing N3IR43 function.
 * No helper calls the CRT or changes the historical ungraphed PE path.
 */
#ifndef NOD3_IR73_NATIVE_GRAPH_H
#define NOD3_IR73_NATIVE_GRAPH_H
#define N73_FRAME 2304
#define N73_CUR 0
#define N73_BEST 512
#define N73_ORIG 1024
#define N73_SCORE 1536
#define N73_FOUND 1544
#define N73_PROOF 1552
#define N73_LOW 1560
#define N73_HIGH 1568
#define N73_STEP 1576
#define N73_CENTER 1584

static int n73_graph_node_slot(const N3IR31Module*m,int gi,int ni){
 int at=m->text_literals+N43_PRIVATE_LITERALS+2*m->record_count+
  (n65_uses_try(m)?(n65_uses_b4(m)?N65_LITERAL_COUNT:N65_BASE_LITERAL_COUNT):0);
 for(int j=0;j<gi;j++)at+=m->graph_parser->graphs[j].mod->node_count+2;
 return at+ni;
}
static int n73_validate_graphs(const N3IR31Module*m,char*error,size_t capacity){
 if(!m->graph_count)return 1;
 if(!m->graph_parser||m->graph_count>4){
  snprintf(error,capacity,"native graph metadata missing or >4 graph modules");return 0;
 }
 /* Graphs are opt-in and may need many node-key literals. The image
  * writer already reserves 64 literal slots; using them does not alter
  * the historical nongraph PE layout or static literal count. */
 const int cap=N35_TEXT_LITERALS;
 for(int gi=0;gi<m->graph_count;gi++){
  const GPGraph*g=&m->graph_parser->graphs[gi];
  const N3Module*graph=g->mod;
  if(!graph||graph->node_count<1||graph->node_count>16||
     g->inputs<1||g->inputs>4||graph->seek_var_count>4){
   snprintf(error,capacity,"native graph %d exceeds 16 nodes / 4 input or seek axes",gi);
   return 0;
  }
  if(n73_graph_node_slot(m,gi,graph->node_count+1)>=cap){
   snprintf(error,capacity,"native graph literal table needs %d slots (capacity %d)",
    n73_graph_node_slot(m,gi,graph->node_count+1)+1,cap);return 0;
  }
  for(int ni=0;ni<graph->node_count;ni++){
   const N3AstNode*nd=&graph->nodes[ni];
   if(nd->kind==NODE_DERIVED){
    Token tokens[MAX_TOKENS],rpn[MAX_TOKENS];
    int nt=tokenize_expr(nd->expr,tokens,MAX_TOKENS);
    int nr=nt>0?to_rpn(tokens,nt,rpn):-1;
    if(nr<1){snprintf(error,capacity,"invalid RPN graph expression in %s",nd->name);return 0;}
    for(int k=0;k<nr;k++){
     const Token*t=&rpn[k];
     if(t->type==TOK_OP&&strcmp(t->text,"+")&&strcmp(t->text,"-")&&
        strcmp(t->text,"*")&&strcmp(t->text,"/")&&
        strcmp(t->text,"/?")&&strcmp(t->text,"?:")){
      snprintf(error,capacity,"native graph operator '%s' not yet supported (node %s)",
       t->text,nd->name);return 0;
     }
     if(t->type==TOK_IDENT&&find_node_idx(graph,t->text)<0){
      snprintf(error,capacity,"native graph unresolved operand '%s'",t->text);return 0;
     }
    }
   }
  }
 }
 return 1;
}
static void n73_register_literals(Compiler*c,const N3IR31Module*m){
 for(int gi=0;gi<m->graph_count;gi++){
  const N3Module*g=m->graph_parser->graphs[gi].mod;
  for(int j=0;j<g->node_count+2;j++){
   const int slot=n73_graph_node_slot(m,gi,j);
   const char*name=j<g->node_count?g->nodes[j].name:
     j==g->node_count?"proofs_ok":"seek_found";
   const size_t n=strlen(name);
   if(slot>=N35_TEXT_LITERALS||n>=sizeof(c->text_literal[slot].bytes)){
    bad(c,"native graph literal storage exceeded");return;
   }
   c->text_literal[slot].len=(uint32_t)n;
   memcpy(c->text_literal[slot].bytes,name,n);
   if(c->text_literals<=slot)c->text_literals=slot+1;
  }
 }
}
static void n73_load(Compiler*c,int offset){
 const unsigned char op[]={0x49,0x8B,0x85};
 seq(c,op,sizeof(op));u32(c,(uint32_t)offset);
}
static void n73_store(Compiler*c,int offset){
 const unsigned char op[]={0x49,0x89,0x85};
 seq(c,op,sizeof(op));u32(c,(uint32_t)offset);
}
static void n73_sd_load(Compiler*c,int xmm,int offset){
 const unsigned char a[]={0xF2,0x41,0x0F,0x10,(unsigned char)(0x85|(xmm<<3))};
 seq(c,a,sizeof(a));u32(c,(uint32_t)offset);
}
static void n73_sd_store(Compiler*c,int xmm,int offset){
 const unsigned char a[]={0xF2,0x41,0x0F,0x11,(unsigned char)(0x85|(xmm<<3))};
 seq(c,a,sizeof(a));u32(c,(uint32_t)offset);
}
static void n73_sd_const(Compiler*c,int xmm,double value){
 movimm(c,(int64_t)n42_double_bits(value));
 const unsigned char op[]={0x66,0x48,0x0F,0x6E,(unsigned char)(0xC0|(xmm<<3))};
 seq(c,op,sizeof(op));
}
static void n73_sd_binary(Compiler*c,int op){
 const unsigned char a[]={0xF2,0x0F,(unsigned char)op,0xC1};
 seq(c,a,sizeof(a)); /* xmm0 op= xmm1 */
}
static void n73_copy(Compiler*c,int dst,int src,int n){
 for(int i=0;i<n;i++){n73_load(c,src+i*8);n73_store(c,dst+i*8);}
}
static void n73_call_eval(Compiler*c,size_t entry){
 emit8(c,0xE8);size_t patch=c->n;u32(c,0);rel(c,patch,entry);
}
static void n73_to_rax_from_xmm(Compiler*c,int xmm){
 const unsigned char op[]={0x66,0x48,0x0F,0x7E,
   (unsigned char)(0xC0|(xmm<<3))};seq(c,op,sizeof(op));
}
static void n73_emit_try_div(Compiler*c){
 /* /? maps bad operands, |denom| < 1e-12, or non-finite quotient
  * to a canonical quiet NaN, exactly as n3_try_div_value(). */
 const unsigned char mask[]={0x49,0xBA};seq(c,mask,sizeof(mask));
 u64(c,UINT64_C(0x7fffffffffffffff));
 size_t invalid[4];int nbad=0;
 n73_to_rax_from_xmm(c,1);
 const unsigned char andmask[]={0x4C,0x21,0xD0};seq(c,andmask,sizeof(andmask));
 const unsigned char threshold[]={0x49,0xBA};seq(c,threshold,sizeof(threshold));
 u64(c,n42_double_bits(1e-12));
 const unsigned char cmp[]={0x4C,0x39,0xD0};seq(c,cmp,sizeof(cmp));
 invalid[nbad++]=jcc(c,0x82); /* abs(rhs)<1e-12 */
 const unsigned char infinity[]={0x49,0xBA};seq(c,infinity,sizeof(infinity));
 u64(c,UINT64_C(0x7ff0000000000000));
 for(int operand=0;operand<2;operand++){
  n73_to_rax_from_xmm(c,operand);
  const unsigned char abs_mask[]={0x49,0xBB};seq(c,abs_mask,sizeof(abs_mask));
  u64(c,UINT64_C(0x7fffffffffffffff));
  const unsigned char apply[]={0x4C,0x21,0xD8};seq(c,apply,sizeof(apply));/* and rax,r11 */
  seq(c,cmp,sizeof(cmp));
  invalid[nbad++]=jcc(c,0x83); /* >=Inf bits (incl NaN) */
 }
 n73_sd_binary(c,0x5E);
 n73_to_rax_from_xmm(c,0);
 const unsigned char apply[]={0x4C,0x21,0xD8};seq(c,apply,sizeof(apply));
 seq(c,cmp,sizeof(cmp));
 invalid[nbad++]=jcc(c,0x83);
 n73_to_rax_from_xmm(c,0);
 size_t done=0;n65_jump(c,&done);
 const size_t invalid_branch=c->n;
 for(int i=0;i<nbad;i++)rel(c,invalid[i],invalid_branch);
 movimm(c,(int64_t)UINT64_C(0x7ff8000000000000));
 rel(c,done,c->n);emit8(c,0x50);
}
static void n73_emit_nan_fallback(Compiler*c){
 /* n3_fallback_value(a,b) selects b only if a is NaN. Inf does
  * not activate fallback, matching General's original helper. */
 const unsigned char cmp[]={0x66,0x0F,0x2E,0xC0};seq(c,cmp,sizeof(cmp));
 size_t fallback=jcc(c,0x8A);/* jp: unordered/NaN */
 n73_to_rax_from_xmm(c,0);
 size_t done=0;n65_jump(c,&done);
 rel(c,fallback,c->n);
 n73_to_rax_from_xmm(c,1);
 rel(c,done,c->n);
 emit8(c,0x50);
}
static void n73_eval_body(Compiler*c,const N3Module*g,int inline_mode){
 /* Input clamp semantics: n3_clamp(x,lo,hi). Inputs must be finite. */
 for(int j=0;j<g->node_count;j++){
  const N3AstNode*nd=&g->nodes[j];
  if(nd->kind!=NODE_INPUT)continue;
  n73_sd_load(c,0,N73_CUR+8*j);
  n73_sd_const(c,1,nd->lo);n73_sd_binary(c,0x5F);/* maxsd */
  n73_sd_const(c,1,nd->hi);n73_sd_binary(c,0x5D);/* minsd */
  n73_sd_store(c,0,N73_CUR+8*j);
 }
 for(int j=0;j<g->node_count&&!c->err;j++){
  const N3AstNode*nd=&g->nodes[j];
  if(nd->kind!=NODE_DERIVED)continue;
  Token tokens[MAX_TOKENS],rpn[MAX_TOKENS];
  int nt=tokenize_expr(nd->expr,tokens,MAX_TOKENS);
  int nr=nt>0?to_rpn(tokens,nt,rpn):-1;
  if(nr<1){bad(c,"native graph invalid derived expression");return;}
  for(int k=0;k<nr;k++){
   const Token*t=&rpn[k];
   if(t->type==TOK_NUM){
    movimm(c,(int64_t)n42_double_bits(t->num));emit8(c,0x50);
   }else if(t->type==TOK_IDENT){
    int idx=find_node_idx(g,t->text);
    if(idx<0){bad(c,"native graph invalid identifier");return;}
    n73_load(c,N73_CUR+8*idx);emit8(c,0x50);
   }else if(t->type==TOK_OP){
    emit8(c,0x58); /* right double bits */
    const unsigned char b[]={0x66,0x48,0x0F,0x6E,0xC8};seq(c,b,sizeof(b));
    emit8(c,0x58); /* left double bits */
    const unsigned char a[]={0x66,0x48,0x0F,0x6E,0xC0};seq(c,a,sizeof(a));
    if(!strcmp(t->text,"/?")){n73_emit_try_div(c);continue;}
    if(!strcmp(t->text,"?:")){n73_emit_nan_fallback(c);continue;}
    int op=0;
    if(!strcmp(t->text,"+"))op=0x58;
    else if(!strcmp(t->text,"-"))op=0x5C;
    else if(!strcmp(t->text,"*"))op=0x59;
    else if(!strcmp(t->text,"/"))op=0x5E;
    else {bad(c,"native graph operator unavailable");return;}
    n73_sd_binary(c,op);
    n73_to_rax_from_xmm(c,0);emit8(c,0x50);
   }
  }
  emit8(c,0x58);
  n42_finite(c);
  n73_store(c,N73_CUR+8*j);
 }
 size_t rejects[MAX_PROOFS*2]={0};int count=0;
 for(int j=0;j<g->proof_count;j++){
  const N3Proof*pr=&g->proofs[j];
  int lhs=find_node_idx(g,pr->var);
  n73_sd_load(c,0,N73_CUR+8*lhs);
  if(pr->rhs_is_var){
   int rhs=find_node_idx(g,pr->rhs_var);
   n73_sd_load(c,1,N73_CUR+8*rhs);
  }else n73_sd_const(c,1,pr->bound);
  const unsigned char compare[]={0x66,0x0F,0x2E,0xC1};
  seq(c,compare,sizeof(compare));
  if(count+2>(int)(sizeof(rejects)/sizeof(rejects[0]))){bad(c,"too many native graph proof branches");return;}
  rejects[count++]=jcc(c,!strcmp(pr->op,">=")?0x82:0x87);/* jb for >=, ja for <= */
  rejects[count++]=jcc(c,0x8A);/* jp NaN/unordered */
 }
 emit8(c,0xB8);u32(c,1); /* return boolean 1 */
 size_t joined=0;
 if(inline_mode)n65_jump(c,&joined);
 else emit8(c,0xC3);
 const size_t bad_proof=c->n;
 for(int j=0;j<count;j++)rel(c,rejects[j],bad_proof);
 if(inline_mode){
  const unsigned char fail[]={0x31,0xC0};seq(c,fail,sizeof(fail));
  rel(c,joined,c->n);
 }else{
  const unsigned char fail[]={0x31,0xC0,0xC3};seq(c,fail,sizeof(fail));
 }
}
static void n73_graph_map_put(Compiler*c,int slot,int value_off,int isbool){
 const unsigned char dup[]={0x48,0x8B,0x04,0x24,0x50}; /* push copy of map */
 seq(c,dup,sizeof(dup));
 n43_string_literal_ptr(c,slot);emit8(c,0x50);
 n73_load(c,value_off);
 if(isbool)n43_or_tag(c,N43_BOOL);
 emit8(c,0x50);
 n46_map_set(c);
 emit8(c,0x58); /* discard returned map, retain original tagged root */
}
static void n73_evaluate_here(Compiler*c,const N3Module*g,size_t eval_entry){
 /* IR75 must not nest an unannotated 'call/ret' inside a graph thunk:
  * the Windows unwinder would otherwise incorrectly jump over the
  * nested evaluation frame during an exception. Inlining the RPN
  * evaluator into each call site makes the graph thunk's single frame
  * descriptor truthful throughout the entire code range.
  * IR43/IR74 retain the historical code and byte-identical layout.
  */
 if(n3ir75_unwind_active)n73_eval_body(c,g,1);
 else n73_call_eval(c,eval_entry);
}
static void n73_emit_graph(Compiler*c,const N3IR31Module*m,N3IR31Op o){
 const int gi=o.arg,argc=(int)(o.value&65535),seeking=(int)((o.value>>16)&1);
 if(gi<0||gi>=m->graph_count){bad(c,"invalid native graph index");return;}
 const GPGraph*gref=&m->graph_parser->graphs[gi];
 const N3Module*g=gref->mod;
 if(argc!=gref->inputs||argc>4){bad(c,"invalid native graph call arity");return;}
 if(seeking&&!g->has_seek){bad(c,"graph has no seek");return;}
 /* One out-of-line callable graph thunk per graph/mode, deduplicated by
  * the containing PE emitter. Preserve Win64 nonvolatile registers.
  * Stack at entry: [return address][boxed last arg]...[boxed first arg].
  */
 const unsigned char saved[]={0x53,0x57,0x41,0x54,0x41,0x55};
 seq(c,saved,sizeof(saved)); /* push rbx,rdi,r12,r13 */
 if(n3ir75_unwind_active){
  /* IR75 only: canonical contiguous 16-byte Win64 prologue.
   * R13=RSP after 2304-byte allocation, a fixed unwind FP with
   * FrameOffset=0; the internal eval subroutine follows after prolog.
   * Original IR43/IR74 bytes are unchanged.
   */
  const unsigned char reserve[]={0x48,0x81,0xEC};
  seq(c,reserve,sizeof(reserve));u32(c,N73_FRAME);
  const unsigned char base[]={0x49,0x89,0xE5};
  seq(c,base,sizeof(base)); /* mov r13,rsp */
 }
 size_t eval_entry=0;
 if(!n3ir75_unwind_active){
  /* Historical IR43/IR74 out-of-line evaluator, unchanged. */
  emit8(c,0xE9);size_t skip=c->n;u32(c,0);
  eval_entry=c->n;
  n73_eval_body(c,g,0);
  rel(c,skip,c->n);
  if(c->err)return;
 }
 if(!n3ir75_unwind_active){
  const unsigned char reserve[]={0x48,0x81,0xEC};
  seq(c,reserve,sizeof(reserve));u32(c,N73_FRAME);
  const unsigned char base[]={0x49,0x89,0xE5};
  seq(c,base,sizeof(base)); /* mov r13,rsp */
 }
 int input_indices[4],inputs=0;
 for(int j=0;j<g->node_count;j++)
  if(g->nodes[j].kind==NODE_INPUT&&inputs<4)input_indices[inputs++]=j;
 if(inputs!=argc){bad(c,"graph input metadata conflict");return;}
 for(int i=argc-1;i>=0;i--){
  n73_load(c,N73_FRAME+40+8*(argc-i-1));
  n42_finite(c);
  n73_store(c,N73_CUR+input_indices[i]*8);
 }
 n73_copy(c,N73_ORIG,N73_CUR,g->node_count);
 if(seeking){
  n73_copy(c,N73_BEST,N73_CUR,g->node_count);
  /* Tighten all input constraints simultaneously, like the C11 presolve. */
  int contradictory=0;
  for(int a=0;a<g->seek_var_count;a++){
   int idx=find_node_idx(g,g->seek_vars[a]);double lo,hi;
   if(!seek_direct_bounds(g,idx,&lo,&hi)){contradictory=1;break;}
   n73_sd_load(c,0,N73_BEST+8*idx);
   n73_sd_const(c,1,lo);n73_sd_binary(c,0x5F);
   n73_sd_const(c,1,hi);n73_sd_binary(c,0x5D);
   n73_sd_store(c,0,N73_BEST+8*idx);
  }
  if(!contradictory){
   n73_copy(c,N73_CUR,N73_BEST,g->node_count);
   n73_evaluate_here(c,g,eval_entry);
   n73_store(c,N73_FOUND);
   n73_copy(c,N73_BEST,N73_CUR,g->node_count);
   int target=find_node_idx(g,g->seek_target);
   n73_load(c,N73_BEST+8*target);n73_store(c,N73_SCORE);
   for(int round=0;round<5;round++){
    for(int coord=0;coord<g->seek_var_count;coord++){
     int idx=find_node_idx(g,g->seek_vars[coord]);
     double global_lo,global_hi;
     (void)seek_direct_bounds(g,idx,&global_lo,&global_hi);
     if(round==0){
      movimm(c,(int64_t)n42_double_bits(global_lo));n73_store(c,N73_LOW);
      movimm(c,(int64_t)n42_double_bits(global_hi));n73_store(c,N73_HIGH);
     }else{
      double radius=global_hi-global_lo;
      for(int r=0;r<round;r++)radius/=100.0;
      n73_sd_load(c,0,N73_BEST+8*idx);
      n73_sd_const(c,1,radius);n73_sd_binary(c,0x5C); /* center-radius */
      n73_sd_const(c,1,global_lo);n73_sd_binary(c,0x5F);
      n73_sd_store(c,0,N73_LOW);
      n73_sd_load(c,0,N73_BEST+8*idx);
      n73_sd_const(c,1,radius);n73_sd_binary(c,0x58); /* center+radius */
      n73_sd_const(c,1,global_hi);n73_sd_binary(c,0x5D);
      n73_sd_store(c,0,N73_HIGH);
     }
     movimm(c,0);n73_store(c,N73_STEP);
     const size_t loop=c->n;
     n73_copy(c,N73_CUR,N73_BEST,g->node_count);
     n73_load(c,N73_STEP);
     const unsigned char cvt[]={0xF2,0x48,0x0F,0x2A,0xC0};seq(c,cvt,sizeof(cvt)); /* xmm0=(double)step */
     n73_sd_const(c,1,100.0);n73_sd_binary(c,0x5E);
     n73_sd_load(c,1,N73_HIGH);
     const unsigned char sublow[]={0xF2,0x41,0x0F,0x5C,0x8D};seq(c,sublow,sizeof(sublow));u32(c,N73_LOW); /* xmm1-=low */
     n73_sd_binary(c,0x59);
     const unsigned char addlow[]={0xF2,0x41,0x0F,0x58,0x85};seq(c,addlow,sizeof(addlow));u32(c,N73_LOW);
     n73_sd_store(c,0,N73_CUR+8*idx);
     n73_evaluate_here(c,g,eval_entry);
     const unsigned char yes[]={0x85,0xC0};seq(c,yes,sizeof(yes));
     size_t no_candidate=jcc(c,0x84);
     n73_load(c,N73_FOUND);
     const unsigned char found[]={0x85,0xC0};seq(c,found,sizeof(found));
     size_t first=jcc(c,0x84);
     n73_sd_load(c,0,N73_CUR+8*target);
     n73_sd_load(c,1,N73_SCORE);
     const unsigned char cmp[]={0x66,0x0F,0x2E,0xC1};seq(c,cmp,sizeof(cmp));
     size_t not_better=jcc(c,g->seek_max?0x86:0x83);/* jbe for max / jae for min */
     rel(c,first,c->n);
     n73_copy(c,N73_BEST,N73_CUR,g->node_count);
     n73_load(c,N73_BEST+8*target);n73_store(c,N73_SCORE);
     movimm(c,1);n73_store(c,N73_FOUND);
     rel(c,not_better,c->n);
     rel(c,no_candidate,c->n);
     n73_load(c,N73_STEP);
     const unsigned char inc[]={0x48,0xFF,0xC0};seq(c,inc,sizeof(inc));
     n73_store(c,N73_STEP);
     const unsigned char check[]={0x48,0x83,0xF8,0x65};seq(c,check,sizeof(check));/* 101 */
     size_t again=jcc(c,0x82);rel(c,again,loop); /* jb */
    }
   }
  }else{movimm(c,0);n73_store(c,N73_FOUND);}
  n73_load(c,N73_FOUND);
  const unsigned char found[]={0x48,0x85,0xC0};seq(c,found,sizeof(found));
  size_t missing=jcc(c,0x84);
  n73_copy(c,N73_CUR,N73_BEST,g->node_count);
  size_t join=0;n65_jump(c,&join);
  rel(c,missing,c->n);
  n73_copy(c,N73_CUR,N73_ORIG,g->node_count);
  rel(c,join,c->n);
  n73_evaluate_here(c,g,eval_entry);
  n73_store(c,N73_PROOF);
 }else{
  n73_evaluate_here(c,g,eval_entry);
  n73_store(c,N73_PROOF);
  movimm(c,1);n73_store(c,N73_FOUND);
 }
 n46_new_map(c); /* map root permanently stays on physical stack */
 for(int ni=0;ni<g->node_count;ni++)
  n73_graph_map_put(c,n73_graph_node_slot(m,gi,ni),N73_CUR+8*ni,0);
 n73_graph_map_put(c,n73_graph_node_slot(m,gi,g->node_count),N73_PROOF,1);
 n73_graph_map_put(c,n73_graph_node_slot(m,gi,g->node_count+1),N73_FOUND,1);
 emit8(c,0x58); /* RAX=boxed result map */
 const unsigned char restore[]={0x49,0x8D,0xA5};
 seq(c,restore,sizeof(restore));u32(c,N73_FRAME);
 const unsigned char pops[]={0x41,0x5D,0x41,0x5C,0x5F,0x5B,0xC3};
 seq(c,pops,sizeof(pops)); /* restore r13,r12,rdi,rbx; ret RAX */
}
#endif
