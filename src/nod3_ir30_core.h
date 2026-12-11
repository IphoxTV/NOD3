/* NOD3 GP30: one typed expression/basic-block IR feeding two emitters.
 * Opt-in strict subset: fn main()->int, int/bool locals, if/else, while,
 * expression operators, print(int), return int. General GP lexer/signatures
 * are reused; GP29 native PE image/writer helpers are reused directly.
 * NO source-code transpilation between IR and the PE backend.
 * Not SSA, not whole-General parity. */
#ifndef NOD3_GP30_BODY_IR_INCLUDED
#define NOD3_GP30_BODY_IR_INCLUDED
#include <stdint.h>
#include <inttypes.h>

#define N3IR30_MAX 4096
#define N3IR30_LABELS 512
#define N3IR30_STACK 128
enum {
 I30_LABEL=1,I30_CONST,I30_LOCAL,I30_SET,I30_NEG,I30_NOT,
 I30_ADD,I30_SUB,I30_MUL,I30_DIV,I30_MOD,
 I30_LT,I30_LE,I30_GT,I30_GE,I30_EQ,I30_NE,
 I30_JUMP,I30_JZERO,I30_PRINT,I30_RETURN,
 I30_MODC,I30_ADDC,I30_SUBC,I30_MULC,I30_CMPC
};
typedef struct {int op,type,arg,line;int64_t value;} N3IR30Op;
typedef struct {char name[64];int type,mutable;} N3IR30Var;
typedef struct {
 N3IR30Op ops[N3IR30_MAX];int count,labels,vars,returns,max_stack;
 N3IR30Var local[64];
 int types[N3IR30_STACK],depth;
} N3IR30;
typedef struct {GPParser *p;N3IR30 *ir;int nesting;} N3IR30Parser;
static int n3ir30_emit(N3IR30Parser*x,int op,int type,int arg,int64_t value){
 N3IR30*m=x->ir;
 if(m->count>=N3IR30_MAX)gp_fail(x->p,"GP30 IR instruction limit");
 const GPToken*t=&x->p->ts[x->p->pos];
 m->ops[m->count]=(N3IR30Op){op,type,arg,t->line,value};
 return m->count++;
}
static void n3ir30_push(N3IR30Parser*x,int type){
 N3IR30*m=x->ir;
 if(m->depth>=N3IR30_STACK)gp_fail(x->p,"GP30 expression stack exceeds bound");
 m->types[m->depth++]=type;
 if(m->depth>m->max_stack)m->max_stack=m->depth;
}
static int n3ir30_pop(N3IR30Parser*x){
 if(!x->ir->depth)gp_fail(x->p,"GP30 IR stack underflow");
 return x->ir->types[--x->ir->depth];
}
static int n3ir30_find(N3IR30Parser*x,const char*name){
 for(int i=0;i<x->ir->vars;i++)
  if(!strcmp(name,x->ir->local[i].name))return i;
 return -1;
}
static int n3ir30_label(N3IR30Parser*x){
 if(x->ir->labels>=N3IR30_LABELS)gp_fail(x->p,"GP30 block limit");
 return x->ir->labels++;
}
static void n3ir30_mark(N3IR30Parser*x,int label){
 if(x->ir->depth)gp_fail(x->p,"GP30 IR block boundary must have empty evaluation stack");
 n3ir30_emit(x,I30_LABEL,0,label,0);
}
static int n3ir30_type(GPParser*p){
 if(gp_take(p,"int"))return T_INT;
 if(gp_take(p,"bool"))return T_BOOL;
 gp_fail(p,"GP30 IR supports only explicit int/bool locals");return T_BAD;
}
static int n3ir30_prec(const char*name){
 if(!strcmp(name,"==")||!strcmp(name,"!="))return 1;
 if(!strcmp(name,"<")||!strcmp(name,"<=")||!strcmp(name,">")||!strcmp(name,">="))return 2;
 if(!strcmp(name,"+")||!strcmp(name,"-"))return 3;
 if(!strcmp(name,"*")||!strcmp(name,"/")||!strcmp(name,"%"))return 4;
 return 0;
}
static int n3ir30_expr(N3IR30Parser*x,int min_prec);
static int n3ir30_atom(N3IR30Parser*x){
 GPParser*p=x->p;
 if(gp_take(p,"(")){
  int type=n3ir30_expr(x,1);gp_expect(p,")");return type;
 }
 if(gp_take(p,"true")){n3ir30_emit(x,I30_CONST,T_BOOL,0,1);n3ir30_push(x,T_BOOL);return T_BOOL;}
 if(gp_take(p,"false")){n3ir30_emit(x,I30_CONST,T_BOOL,0,0);n3ir30_push(x,T_BOOL);return T_BOOL;}
 if(p->ts[p->pos].kind==GP_NUMBER){
  const char*literal=p->ts[p->pos].s;
  char*end=NULL;errno=0;int64_t n=_strtoi64(literal,&end,10);
  if(errno||!end||*end||n<0||n>N_SAFE)gp_fail(p,"GP30 integer literal must fit safe int range");
  n3ir30_emit(x,I30_CONST,T_INT,0,n);n3ir30_push(x,T_INT);p->pos++;return T_INT;
 }
 if(p->ts[p->pos].kind==GP_IDENT){
  const char*name=p->ts[p->pos].s;
  int v=n3ir30_find(x,name);
  if(v<0)gp_fail(p,"GP30 IR unknown variable or unsupported function call");
  p->pos++;
  n3ir30_emit(x,I30_LOCAL,x->ir->local[v].type,v,0);
  n3ir30_push(x,x->ir->local[v].type);
  return x->ir->local[v].type;
 }
 gp_fail(p,"GP30 IR expression expected");return T_BAD;
}
static int n3ir30_unary(N3IR30Parser*x){
 if(gp_take(x->p,"-")){
  int t=n3ir30_unary(x);
  if(t!=T_INT)gp_fail(x->p,"GP30 unary minus requires integer");
  if(n3ir30_pop(x)!=T_INT)gp_fail(x->p,"GP30 IR unary type mismatch");
  n3ir30_emit(x,I30_NEG,T_INT,0,0);n3ir30_push(x,T_INT);
  return T_INT;
 }
 if(gp_take(x->p,"!")){
  int t=n3ir30_unary(x);
  if(t!=T_BOOL)gp_fail(x->p,"GP30 logical not requires boolean");
  if(n3ir30_pop(x)!=T_BOOL)gp_fail(x->p,"GP30 IR unary type mismatch");
  n3ir30_emit(x,I30_NOT,T_BOOL,0,0);n3ir30_push(x,T_BOOL);
  return T_BOOL;
 }
 return n3ir30_atom(x);
}
static int n3ir30_expr(N3IR30Parser*x,int min_prec){
 int lhs=n3ir30_unary(x);
 for(;;){
  const char*symbol=x->p->ts[x->p->pos].s;
  int prec=n3ir30_prec(symbol);
  if(!prec||prec<min_prec)return lhs;
  int op=!strcmp(symbol,"+")?I30_ADD:!strcmp(symbol,"-")?I30_SUB:
   !strcmp(symbol,"*")?I30_MUL:!strcmp(symbol,"/")?I30_DIV:
   !strcmp(symbol,"%")?I30_MOD:!strcmp(symbol,"<")?I30_LT:
   !strcmp(symbol,"<=")?I30_LE:!strcmp(symbol,">")?I30_GT:
   !strcmp(symbol,">=")?I30_GE:!strcmp(symbol,"==")?I30_EQ:I30_NE;
  x->p->pos++;
  int rhs=n3ir30_expr(x,prec+1);
  int actual_rhs=n3ir30_pop(x),actual_lhs=n3ir30_pop(x);
  if(actual_lhs!=lhs||actual_rhs!=rhs)gp_fail(x->p,"GP30 type stack consistency failure");
  if(op==I30_EQ||op==I30_NE){
   if(lhs!=rhs)gp_fail(x->p,"GP30 equality operands must have same type");
  }else if(lhs!=T_INT||rhs!=T_INT)gp_fail(x->p,"GP30 arithmetic/ordering expects integers");
  lhs=(op>=I30_LT)?T_BOOL:T_INT;
  /* GP30 canonical constant lowering: remove the terminal immediate push
     and make the constant an operand on the shared typed IR instruction.
     Both C11 and PE backends consume these same specialized operations. */
  int specialized=0,comparison=0;
  int64_t immediate=0;
  if(x->ir->count>0){
   N3IR30Op*last=&x->ir->ops[x->ir->count-1];
   if(last->op==I30_CONST&&last->type==T_INT&&rhs==T_INT){
    immediate=last->value;
    if(op==I30_MOD&&immediate>0)specialized=I30_MODC;
    else if(op==I30_ADD)specialized=I30_ADDC;
    else if(op==I30_SUB)specialized=I30_SUBC;
    else if(op==I30_MUL)specialized=I30_MULC;
    else if(op>=I30_LT&&op<=I30_NE&&actual_lhs==T_INT){
     specialized=I30_CMPC;comparison=op;
    }
   }
  }
  if(specialized){
   x->ir->count--;
   n3ir30_emit(x,specialized,lhs,comparison,immediate);
  }else n3ir30_emit(x,op,lhs,0,0);
  n3ir30_push(x,lhs);
 }
}
static void n3ir30_statement(N3IR30Parser*x);
static void n3ir30_body(N3IR30Parser*x){
 if(++x->nesting>64)gp_fail(x->p,"GP30 nesting too deep");
 gp_expect(x->p,"{");
 while(!gp_is(x->p,"}")&&x->p->ts[x->p->pos].kind!=GP_END)
  n3ir30_statement(x);
 gp_expect(x->p,"}");
 x->nesting--;
}
static void n3ir30_statement(N3IR30Parser*x){
 GPParser*p=x->p;
 N3IR30*m=x->ir;
 if(gp_is(p,"var")||gp_is(p,"let")){
  int mutable=gp_take(p,"var");
  if(!mutable)gp_expect(p,"let");
  if(p->ts[p->pos].kind!=GP_IDENT)gp_fail(p,"GP30 variable name expected");
  char name[64];gp_copy_checked(p,name,sizeof(name),p->ts[p->pos++].s);
  if(m->vars>=64||n3ir30_find(x,name)>=0)gp_fail(p,"GP30 duplicate variable or limit");
  gp_expect(p,":");int type=n3ir30_type(p);gp_expect(p,"=");
  int value=n3ir30_expr(x,1);gp_expect(p,";");
  if(value!=type||n3ir30_pop(x)!=type)gp_fail(p,"GP30 variable initialization type mismatch");
  int idx=m->vars++;
  strcpy(m->local[idx].name,name);m->local[idx].type=type;m->local[idx].mutable=mutable;
  n3ir30_emit(x,I30_SET,0,idx,0);return;
 }
 if(gp_take(p,"while")){
  int start=n3ir30_label(x),end=n3ir30_label(x);
  n3ir30_mark(x,start);
  gp_expect(p,"(");int type=n3ir30_expr(x,1);gp_expect(p,")");
  if(type!=T_BOOL||n3ir30_pop(x)!=T_BOOL)gp_fail(p,"GP30 while expects bool condition");
  n3ir30_emit(x,I30_JZERO,0,end,0);
  n3ir30_body(x);
  if(m->depth)gp_fail(p,"GP30 while stack not empty");
  n3ir30_emit(x,I30_JUMP,0,start,0);
  n3ir30_mark(x,end);return;
 }
 if(gp_take(p,"if")){
  int alternative=n3ir30_label(x),end=n3ir30_label(x);
  gp_expect(p,"(");int t=n3ir30_expr(x,1);gp_expect(p,")");
  if(t!=T_BOOL||n3ir30_pop(x)!=T_BOOL)gp_fail(p,"GP30 if requires bool");
  n3ir30_emit(x,I30_JZERO,0,alternative,0);
  n3ir30_body(x);
  n3ir30_emit(x,I30_JUMP,0,end,0);
  n3ir30_mark(x,alternative);
  if(gp_take(p,"else"))n3ir30_body(x);
  n3ir30_mark(x,end);return;
 }
 if(gp_take(p,"print")){
  gp_expect(p,"(");int t=n3ir30_expr(x,1);gp_expect(p,")");gp_expect(p,";");
  if(t!=T_INT||n3ir30_pop(x)!=T_INT)gp_fail(p,"GP30 print expects int");
  n3ir30_emit(x,I30_PRINT,0,0,0);return;
 }
 if(gp_take(p,"return")){
  int t=n3ir30_expr(x,1);gp_expect(p,";");
  if(t!=T_INT||n3ir30_pop(x)!=T_INT)gp_fail(p,"GP30 main return requires int");
  n3ir30_emit(x,I30_RETURN,0,0,0);m->returns++;return;
 }
 if(p->ts[p->pos].kind==GP_IDENT){
  const char*name=p->ts[p->pos].s;int v=n3ir30_find(x,name);
  if(v<0)gp_fail(p,"GP30 unknown assignment target or unsupported function");
  if(!m->local[v].mutable)gp_fail(p,"GP30 cannot reassign let");
  p->pos++;gp_expect(p,"=");
  int t=n3ir30_expr(x,1);gp_expect(p,";");
  if(t!=m->local[v].type||n3ir30_pop(x)!=t)gp_fail(p,"GP30 assignment type mismatch");
  n3ir30_emit(x,I30_SET,0,v,0);return;
 }
 gp_fail(p,"GP30 unsupported statement in typed IR slice");
}
static int n3ir30_parse(GPParser*p,N3IR30*m){
 if(p->nf!=1||strcmp(p->funcs[0].name,"main")||
    p->funcs[0].nargs||strcmp(p->funcs[0].ret,"int"))
  gp_fail(p,"GP30 IR slice requires only fn main()->int");
 N3IR30Parser x={p,m,0};
 int start=n3ir30_label(&x);
 n3ir30_mark(&x,start);
 p->pos=p->funcs[0].body;
 n3ir30_body(&x);
 if(p->ts[p->pos].kind!=GP_END)gp_fail(p,"GP30 IR body trailing tokens");
 if(m->depth||!m->returns)gp_fail(p,"GP30 IR must contain return int and empty stack");
 return 1;
}
static const char*n3ir30_name(int op){
 static const char*names[]={"invalid","block","const","load","store","neg","not",
 "add","sub","mul","div","mod","lt","le","gt","ge","eq","ne","jump","jzero","print","return",
 "mod-imm","add-imm","sub-imm","mul-imm","cmp-imm"};
 return op>0&&op<=I30_CMPC?names[op]:"invalid";
}
static void n3ir30_json(const N3IR30*m,FILE*out){
 fprintf(out,"{\"schema\":\"N3TIR-body-v1\",\"scope\":\"main-int-bool-slice\","
 "\"basic_blocks\":%d,\"variables\":%d,\"instructions\":[",m->labels,m->vars);
 for(int i=0;i<m->count;i++){
  const N3IR30Op*o=&m->ops[i];
  if(i)fputc(',',out);
  fprintf(out,"{\"op\":\"%s\",\"type\":\"%s\",\"arg\":%d,\"imm\":%" PRId64 "}",
   n3ir30_name(o->op),o->type==T_BOOL?"bool":o->type==T_INT?"int":"none",
   o->arg,o->value);
 }
 fprintf(out,"]}\n");
}
#endif
