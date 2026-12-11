#include "nod3_typed_ir.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
static int n3tir_copy(char dest[64],const char *src){
 if(!src)return 0;
 const size_t n=strlen(src);
 if(!n||n>=64)return 0;
 memcpy(dest,src,n+1);return 1;
}
N3TirKind n3tir_kind(const char *name){
 if(!name)return N3TIR_RECORD;
 static const char *names[]={"any","int","bool","num","str","nil","list","map","void"};
 for(int i=0;i<9;++i)if(!strcmp(name,names[i]))return (N3TirKind)i;
 return N3TIR_RECORD;
}
static const char* n3tir_kind_string(N3TirKind kind){
 static const char *names[]={"any","int","bool","num","str","nil","list","map","void","record"};
 if((unsigned)kind>=(sizeof(names)/sizeof(names[0])))return "unknown";
 return names[kind];
}
const N3TirFunction *n3tir_find(const N3TirModule *m,const char *name){
 if(!m||!name)return NULL;
 for(int i=0;i<m->count;++i)if(!strcmp(m->data[i].name,name))return &m->data[i];
 return NULL;
}
int n3tir_add(N3TirModule *m,const char *name,const char *ret,
 int argc,const char *const *arg_names,const char *const *arg_types,
 char *error,size_t error_size){
 const char *problem=NULL;
 if(!m||!name||!ret||argc<0||argc>N3TIR_MAX_ARGS||m->count>=N3TIR_MAX_FUNCTIONS)
  problem="invalid signature or IR capacity";
 else if(n3tir_find(m,name))problem="duplicate typed function";
 if(!problem){
  N3TirFunction f={0};
  if(!n3tir_copy(f.name,name)||!n3tir_copy(f.ret_name,ret))problem="invalid signature name/type";
  else{
   f.ret_kind=n3tir_kind(ret);f.argc=argc;
   for(int i=0;i<argc&&!problem;++i){
    if(!arg_names||!arg_types||!n3tir_copy(f.arg_names[i],arg_names[i])||
       !n3tir_copy(f.args[i],arg_types[i]))problem="invalid parameter name/type";
    else{
     for(int j=0;j<i;++j)if(!strcmp(f.arg_names[j],f.arg_names[i]))problem="duplicate parameter";
     f.arg_kinds[i]=n3tir_kind(f.args[i]);
    }
   }
   if(!problem){
    if(m->count==m->capacity){
     int cap=m->capacity?m->capacity*2:8;
     if(cap>N3TIR_MAX_FUNCTIONS)cap=N3TIR_MAX_FUNCTIONS;
     N3TirFunction*more=(N3TirFunction*)realloc(m->data,(size_t)cap*sizeof(*more));
     if(!more)problem="out of memory creating typed IR";
     else{m->data=more;m->capacity=cap;}
    }
    if(!problem){m->data[m->count++]=f;return 1;}
   }
  }
 }
 if(error&&error_size)snprintf(error,error_size,"%s",problem?problem:"unknown IR failure");
 return 0;
}
int n3tir_native_eligible(const N3TirFunction *f){
 if(!f||f->ret_kind!=N3TIR_INT||f->argc>4)return 0;
 for(int i=0;i<f->argc;i++)
  if(f->arg_kinds[i]!=N3TIR_INT&&f->arg_kinds[i]!=N3TIR_BOOL)return 0;
 return 1;
}
static void json_text(FILE *out,const char *s){
 fputc('"',out);
 for(const unsigned char*p=(const unsigned char*)s;*p;++p){
  if(*p=='"'||*p=='\\'){fputc('\\',out);fputc((int)*p,out);}
  else if(*p<32)fprintf(out,"\\u%04x",(unsigned)*p);
  else fputc((int)*p,out);
 }
 fputc('"',out);
}
int n3tir_json(FILE *out,const N3TirModule *m){
 if(!out||!m)return 0;
 fputs("{\"schema\":\"N3TIR-signatures-v1\",\"scope\":\"declarations-only\",\"functions\":[",out);
 for(int i=0;i<m->count;++i){
  const N3TirFunction*f=&m->data[i];
  if(i)fputc(',',out);
  fputs("{\"name\":",out);json_text(out,f->name);
  fputs(",\"return\":",out);json_text(out,f->ret_name);
  fputs(",\"return_kind\":",out);json_text(out,n3tir_kind_string(f->ret_kind));
  fprintf(out,",\"native_eligible\":%s,\"parameters\":[",n3tir_native_eligible(f)?"true":"false");
  for(int j=0;j<f->argc;++j){
   if(j)fputc(',',out);
   fputs("{\"name\":",out);json_text(out,f->arg_names[j]);
   fputs(",\"type\":",out);json_text(out,f->args[j]);
   fputs(",\"kind\":",out);json_text(out,n3tir_kind_string(f->arg_kinds[j]));
   fputc('}',out);
  }
  fputs("]}",out);
 }
 fputs("]}\n",out);
 return !ferror(out);
}
void n3tir_free(N3TirModule *m){
 if(!m)return;free(m->data);m->data=NULL;m->count=0;m->capacity=0;
}
