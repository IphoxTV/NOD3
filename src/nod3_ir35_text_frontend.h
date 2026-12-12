/* GP35 shared General-tokenizer text lowering for the existing typed IR.
 * Bounded UTF-8 byte strings: literal or per-callsite mutable buffer.
 * Each read expression receives its own data slot, so distinct call sites
 * do not alias. Re-entering the same read site refreshes that slot: for
 * persistent references and full General semantics a heap runtime is needed.
 */
#ifndef NOD3_IR35_TEXT_FRONTEND_H
#define NOD3_IR35_TEXT_FRONTEND_H
static int n3ir35_new_buffer(N3IR31Parser*x){
#ifdef N3IR36_FEATURE
 if(n3ir36_active)return 0; /* GP36 strings are allocated on each evaluation. */
#endif
 if(x->mod->text_buffers>=N35_TEXT_BUFFERS)
  gp_fail(x->p,"GP35 text allocation exceeds 8 static read slots");
 return x->mod->text_buffers++;
}
static int n3ir35_file_literal(N3IR31Parser*x){
 GPParser*p=x->p;
 GPToken*t=&p->ts[p->pos];
 if(t->kind!=GP_STRING)gp_fail(p,"GP35 file path must be a literal string");
 const size_t n=strlen(t->s);
 if(n<7||n>54||t->s[0]!='"'||t->s[n-1]!='"')
  gp_fail(p,"GP35 text filename must be a short .txt basename");
 char name[64];memcpy(name,t->s+1,n-2);name[n-2]=0;
 const size_t size=strlen(name);
 if(size<5||_stricmp(name+size-4,".txt"))
  gp_fail(p,"GP35 text file must end with .txt");
 if(name[0]=='.'||strstr(name,".."))
  gp_fail(p,"GP35 no leading dot or traversal");
 for(size_t i=0;i<size;i++)
  if(!((name[i]>='A'&&name[i]<='Z')||(name[i]>='a'&&name[i]<='z')||
    (name[i]>='0'&&name[i]<='9')||name[i]=='_'||name[i]=='-'||name[i]=='.'))
   gp_fail(p,"GP35 file name must be ASCII basename");
 char first[64];memcpy(first,name,size-4);first[size-4]=0;
 static const char* devices[]={"CON","PRN","AUX","NUL","CLOCK$","COM1","COM2","COM3",
    "COM4","COM5","COM6","COM7","COM8","COM9","LPT1","LPT2","LPT3","LPT4",
    "LPT5","LPT6","LPT7","LPT8","LPT9",NULL};
 for(int i=0;devices[i];i++)
  if(!_stricmp(first,devices[i]))gp_fail(p,"GP35 Windows device basename not permitted");
 for(int i=0;i<x->mod->text_files;i++)
  if(!_stricmp(name,x->mod->text_file[i])){p->pos++;return i;}
 if(x->mod->text_files>=N35_TEXT_FILES)
  gp_fail(p,"GP35 maximum 12 distinct files");
 int index=x->mod->text_files++;
 strcpy(x->mod->text_file[index],name);p->pos++;return index;
}
static int n3ir35_literal(N3IR31Parser*x){
 GPParser*p=x->p;
 GPToken*t=&p->ts[p->pos];
 if(t->kind!=GP_STRING)gp_fail(p,"GP35 expected text literal");
 size_t n=strlen(t->s);
 if(n<2||t->s[0]!='"'||t->s[n-1]!='"')
  gp_fail(p,"GP35 malformed text literal");
#ifdef N3IR40_FEATURE
 const int max_literals=n3ir40_general_extended?
   N3IR40_TEXT_LITERALS:
   n3ir45_tagged_frontend?N35_TEXT_LITERALS:16;
#else
 const int max_literals=N35_TEXT_LITERALS;
#endif
 if(x->mod->text_literals>=max_literals)
  gp_fail(p,"typed IR string literal table capacity exceeded");
 int index=x->mod->text_literals++;
 uint32_t count=0;
 for(size_t i=1;i<n-1;i++){
  unsigned char ch=(unsigned char)t->s[i];
  if(ch=='\\'){
   if(i+1>=n-1)gp_fail(p,"GP35 dangling text escape");
   char escaped=t->s[++i];
   ch=escaped=='n'?'\n':escaped=='r'?'\r':escaped=='t'?'\t':
     escaped=='\\'?'\\':escaped=='"'?'"':0;
   if(!ch)gp_fail(p,"GP35 invalid text escape");
  }
  if(count>=sizeof(x->mod->text_literal[index].bytes))
   gp_fail(p,"GP35 literal exceeds 1023 bytes");
  x->mod->text_literal[index].bytes[count++]=ch;
 }
 x->mod->text_literal[index].len=count;
 p->pos++;return index;
}
#endif
