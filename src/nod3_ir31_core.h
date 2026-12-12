/* NOD3 GP31: one typed expression/basic-block IR feeding two emitters.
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
 I35_PRINT_TEXT,I35_STRLEN,I35_CONCAT,I35_EQ,I35_NE
};
typedef struct {int op,type,arg,line;int64_t value;} N3IR31Op;
typedef struct {char name[64];int type,mutable;} N3IR31Var;
typedef struct {
 N3IR31Op ops[N3IR31_MAX];int count,labels,vars,returns,max_stack;
 N3IR31Var local[64];
 int nargs;char function_name[64];
 int types[N3IR31_STACK],depth;
} N3IR31;
#define N3IR31_MAX_FUNCTIONS 16
typedef struct{
 N3IR31 functions[N3IR31_MAX_FUNCTIONS];
 char names[N3IR31_MAX_FUNCTIONS][64];
 int argc[N3IR31_MAX_FUNCTIONS],arg_types[N3IR31_MAX_FUNCTIONS][4];
 int count,main_index;
#ifdef N3IR36_FEATURE
 int return_types[N3IR31_MAX_FUNCTIONS];
#endif
#ifdef N3IR34_FEATURE
 char state_path[64];
#endif
#ifdef N3IR35_FEATURE
 int text_files,text_literals,text_buffers;
 char text_file[N35_TEXT_FILES][64];
 struct {uint32_t len;unsigned char bytes[1024];} text_literal[N35_TEXT_LITERALS]; /* M13: must match Compiler literal slot layout */
#endif
} N3IR31Module;
typedef struct{
 GPParser*p;N3IR31*ir;N3IR31Module*mod;int function_index,nesting;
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
static int n3ir31_find(N3IR31Parser*x,const char*name){
 for(int i=0;i<x->ir->vars;i++)
  if(!strcmp(name,x->ir->local[i].name))return i;
 return -1;
}
static int n3ir31_label(N3IR31Parser*x){
 if(x->ir->labels>=N3IR31_LABELS)gp_fail(x->p,"GP31 block limit");
 return x->ir->labels++;
}
static void n3ir31_mark(N3IR31Parser*x,int label){
 if(x->ir->depth)gp_fail(x->p,"GP31 IR block boundary must have empty evaluation stack");
 n3ir31_emit(x,I31_LABEL,0,label,0);
}
static int n3ir31_type(GPParser*p){
 if(gp_take(p,"int"))return T_INT;
 if(gp_take(p,"bool"))return T_BOOL;
#ifdef N3IR35_FEATURE
 if(n3ir35_active&&gp_take(p,"str"))return T_STR;
#endif
 gp_fail(p,"GP31 IR supports only explicit int/bool locals");return T_BAD;
}
static int n3ir31_prec(const char*name){
 if(!strcmp(name,"==")||!strcmp(name,"!="))return 1;
 if(!strcmp(name,"<")||!strcmp(name,"<=")||!strcmp(name,">")||!strcmp(name,">="))return 2;
 if(!strcmp(name,"+")||!strcmp(name,"-"))return 3;
 if(!strcmp(name,"*")||!strcmp(name,"/")||!strcmp(name,"%"))return 4;
 return 0;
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
#include "nod3_ir35_text_frontend.h"
#endif
static int n3ir31_expr(N3IR31Parser*x,int min_prec);
static int n3ir31_atom(N3IR31Parser*x){
 GPParser*p=x->p;
#ifdef N3IR35_FEATURE
 if(n3ir35_active){
  if(gp_take(p,"read_stdin")){
   gp_expect(p,"(");gp_expect(p,")");
   int index=n3ir35_new_buffer(x);
   n3ir31_emit(x,I35_STDIN,T_STR,index,0);
   n3ir31_push(x,T_STR);return T_STR;
  }
  if(gp_take(p,"read_text")){
   gp_expect(p,"(");int file=n3ir35_file_literal(x);gp_expect(p,")");
   int buffer=n3ir35_new_buffer(x);
   n3ir31_emit(x,I35_READ_TEXT,T_STR,file,buffer);
   n3ir31_push(x,T_STR);return T_STR;
  }
  if(gp_take(p,"len")){
   gp_expect(p,"(");int t=n3ir31_expr(x,1);gp_expect(p,")");
   if(t!=T_STR||n3ir31_pop(x)!=T_STR)
    gp_fail(p,"GP35 len() requires str");
   n3ir31_emit(x,I35_STRLEN,T_INT,0,0);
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
 if(n3ir34_active&&gp_take(p,"state_load")){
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
 if(p->ts[p->pos].kind==GP_NUMBER){
  const char*literal=p->ts[p->pos].s;
  char*end=NULL;errno=0;int64_t n=_strtoi64(literal,&end,10);
  if(errno||!end||*end||n<0||n>N_SAFE)gp_fail(p,"GP31 integer literal must fit safe int range");
  n3ir31_emit(x,I31_CONST,T_INT,0,n);n3ir31_push(x,T_INT);p->pos++;return T_INT;
 }
 if(p->ts[p->pos].kind==GP_IDENT){
  char name[64];gp_copy_checked(p,name,sizeof(name),p->ts[p->pos].s);
  p->pos++;
  if(gp_take(p,"(")){
   int target=-1;
   for(int j=0;j<x->mod->count;j++)
    if(!strcmp(name,x->mod->names[j])){target=j;break;}
   if(target<0||target==x->mod->main_index)
    gp_fail(p,"GP31 unknown function or attempted main call");
   int argc=0;
   if(!gp_is(p,")"))do{
    if(argc>=4||argc>=x->mod->argc[target])
     gp_fail(p,"GP31 too many call arguments");
    int type=n3ir31_expr(x,1);
    if(type!=x->mod->arg_types[target][argc])
     gp_fail(p,"GP31 call argument type mismatch");
    argc++;
   }while(gp_take(p,","));
   gp_expect(p,")");
   if(argc!=x->mod->argc[target])
    gp_fail(p,"GP31 wrong number of call arguments");
   for(int j=0;j<argc;j++)
    if(n3ir31_pop(x)!=x->mod->arg_types[target][argc-j-1])
     gp_fail(p,"GP31 call stack type mismatch");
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
  if(v<0)gp_fail(p,"GP31 unknown local variable");
  n3ir31_emit(x,I31_LOCAL,x->ir->local[v].type,v,0);
  n3ir31_push(x,x->ir->local[v].type);
  return x->ir->local[v].type;
 }
 gp_fail(p,"GP31 IR expression expected");return T_BAD;
}
static int n3ir31_unary(N3IR31Parser*x){
 if(gp_take(x->p,"-")){
  int t=n3ir31_unary(x);
  if(t!=T_INT)gp_fail(x->p,"GP31 unary minus requires integer");
  if(n3ir31_pop(x)!=T_INT)gp_fail(x->p,"GP31 IR unary type mismatch");
  n3ir31_emit(x,I31_NEG,T_INT,0,0);n3ir31_push(x,T_INT);
  return T_INT;
 }
 if(gp_take(x->p,"!")){
  int t=n3ir31_unary(x);
  if(t!=T_BOOL)gp_fail(x->p,"GP31 logical not requires boolean");
  if(n3ir31_pop(x)!=T_BOOL)gp_fail(x->p,"GP31 IR unary type mismatch");
  n3ir31_emit(x,I31_NOT,T_BOOL,0,0);n3ir31_push(x,T_BOOL);
  return T_BOOL;
 }
 return n3ir31_atom(x);
}
static int n3ir31_expr(N3IR31Parser*x,int min_prec){
 int lhs=n3ir31_unary(x);
 for(;;){
  const char*symbol=x->p->ts[x->p->pos].s;
  int prec=n3ir31_prec(symbol);
  if(!prec||prec<min_prec)return lhs;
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
 if(++x->nesting>64)gp_fail(x->p,"GP31 nesting too deep");
 gp_expect(x->p,"{");
 while(!gp_is(x->p,"}")&&x->p->ts[x->p->pos].kind!=GP_END)
  n3ir31_statement(x);
 gp_expect(x->p,"}");
 x->nesting--;
}
static void n3ir31_statement(N3IR31Parser*x){
 GPParser*p=x->p;
 N3IR31*m=x->ir;
#ifdef N3IR35_FEATURE
 if(n3ir35_active&&(gp_is(p,"write_text")||gp_is(p,"append_text"))){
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
 if(n3ir34_active&&gp_take(p,"state_save")){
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
  if(m->vars>=64||n3ir31_find(x,name)>=0)gp_fail(p,"GP31 duplicate variable or limit");
  gp_expect(p,":");int type=n3ir31_type(p);gp_expect(p,"=");
  int value=n3ir31_expr(x,1);gp_expect(p,";");
  if(value!=type||n3ir31_pop(x)!=type)gp_fail(p,"GP31 variable initialization type mismatch");
  int idx=m->vars++;
  strcpy(m->local[idx].name,name);m->local[idx].type=type;m->local[idx].mutable=mutable;
  n3ir31_emit(x,I31_SET,0,idx,0);return;
 }
 if(gp_take(p,"while")){
  int start=n3ir31_label(x),end=n3ir31_label(x);
  n3ir31_mark(x,start);
  gp_expect(p,"(");int type=n3ir31_expr(x,1);gp_expect(p,")");
  if(type!=T_BOOL||n3ir31_pop(x)!=T_BOOL)gp_fail(p,"GP31 while expects bool condition");
  n3ir31_emit(x,I31_JZERO,0,end,0);
  n3ir31_body(x);
  if(m->depth)gp_fail(p,"GP31 while stack not empty");
  n3ir31_emit(x,I31_JUMP,0,start,0);
  n3ir31_mark(x,end);return;
 }
 if(gp_take(p,"if")){
  int alternative=n3ir31_label(x),end=n3ir31_label(x);
  gp_expect(p,"(");int t=n3ir31_expr(x,1);gp_expect(p,")");
  if(t!=T_BOOL||n3ir31_pop(x)!=T_BOOL)gp_fail(p,"GP31 if requires bool");
  n3ir31_emit(x,I31_JZERO,0,alternative,0);
  n3ir31_body(x);
  n3ir31_emit(x,I31_JUMP,0,end,0);
  n3ir31_mark(x,alternative);
  if(gp_take(p,"else"))n3ir31_body(x);
  n3ir31_mark(x,end);return;
 }
 if(gp_take(p,"print")){
  gp_expect(p,"(");int t=n3ir31_expr(x,1);gp_expect(p,")");gp_expect(p,";");
#ifdef N3IR35_FEATURE
  if(n3ir35_active&&t==T_STR){
   if(n3ir31_pop(x)!=T_STR)gp_fail(p,"GP35 print stack mismatch");
   n3ir31_emit(x,I35_PRINT_TEXT,0,0,0);return;
  }
#endif
  if(t!=T_INT||n3ir31_pop(x)!=T_INT)gp_fail(p,"GP31 print expects int");
  n3ir31_emit(x,I31_PRINT,0,0,0);return;
 }
 if(gp_take(p,"return")){
  int t=n3ir31_expr(x,1);gp_expect(p,";");
#ifdef N3IR36_FEATURE
  int expected=n3ir36_active?x->mod->return_types[x->function_index]:T_INT;
#else
  int expected=T_INT;
#endif
  if(t!=expected||n3ir31_pop(x)!=expected)
   gp_fail(p,"GP31 function return type mismatch");
  n3ir31_emit(x,I31_RETURN,0,0,0);m->returns++;return;
 }
 if(p->ts[p->pos].kind==GP_IDENT){
  const char*name=p->ts[p->pos].s;int v=n3ir31_find(x,name);
  if(v<0)gp_fail(p,"GP31 unknown assignment target or unsupported function");
  if(!m->local[v].mutable)gp_fail(p,"GP31 cannot reassign let");
  p->pos++;gp_expect(p,"=");
  int t=n3ir31_expr(x,1);gp_expect(p,";");
  if(t!=m->local[v].type||n3ir31_pop(x)!=t)gp_fail(p,"GP31 assignment type mismatch");
  n3ir31_emit(x,I31_SET,0,v,0);return;
 }
 gp_fail(p,"GP31 unsupported statement in typed IR slice");
}
static int n3ir31_parse(GPParser*p,N3IR31Module*m){
 if(p->nf<1||p->nf>N3IR31_MAX_FUNCTIONS)
  gp_fail(p,"GP31 requires 1..16 typed functions");
 m->count=p->nf;m->main_index=-1;
 for(int i=0;i<p->nf;i++){
  const GPFunc*def=&p->funcs[i];
  if(def->nargs>4)gp_fail(p,"GP31 max four parameters");
#ifdef N3IR36_FEATURE
  int ret=n3ir36_active?(!strcmp(def->ret,"int")?T_INT:
      !strcmp(def->ret,"str")?T_STR:T_BAD):T_INT;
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
   if(n3ir36_active&&m->return_types[i]!=T_INT)
    gp_fail(p,"GP36 main must return int");
#endif
   m->main_index=i;
  }
  strcpy(m->names[i],def->name);m->argc[i]=def->nargs;
  N3IR31*body=&m->functions[i];
  strcpy(body->function_name,def->name);body->nargs=def->nargs;
  for(int j=0;j<def->nargs;j++){
   int ty=!strcmp(def->types[j],"int")?T_INT:
      !strcmp(def->types[j],"bool")?T_BOOL:
#ifdef N3IR36_FEATURE
      (n3ir36_active&&!strcmp(def->types[j],"str"))?T_STR:
#endif
      T_BAD;
   if(ty==T_BAD)gp_fail(p,"GP31 IR accepts only supported typed arguments");
   body->local[j].type=ty;body->local[j].mutable=0;
   strcpy(body->local[j].name,def->params[j]);
   m->arg_types[i][j]=ty;
  }
  body->vars=def->nargs;
 }
 if(m->main_index!=m->count-1)
  gp_fail(p,"GP31 main must be last function");
 for(int i=0;i<m->count;i++){
  N3IR31*body=&m->functions[i];
  N3IR31Parser x={p,body,m,i,0};
  n3ir31_mark(&x,n3ir31_label(&x));
  p->pos=p->funcs[i].body;
  n3ir31_body(&x);
  if(body->depth||!body->returns)
   gp_fail(p,"GP31 every function needs int return and empty stack");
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
 "print-text","string-length","concat-text","string-equals","string-not-equals"};
 return op>0&&op<=I35_NE?names[op]:"invalid";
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
