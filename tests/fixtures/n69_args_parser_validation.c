#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <string.h>
#include <windows.h>
typedef struct {
 const char *src;
 char *dst;
 unsigned cap;
 unsigned first;
 unsigned len;
 unsigned status;
} N69ArgState;
extern void n69_next_arg(N69ArgState*);
int main(int argc,char**argv){
 char buf[32768];
 N69ArgState s={GetCommandLineA(),buf,sizeof(buf),1,0,0};
 n69_next_arg(&s);
 if(s.status!=0){puts("failed argv0");return 3;}
 s.first=0;
 int seen=0;
 for(;;){
  n69_next_arg(&s);
  if(s.status==1)break;
  if(s.status!=0||seen>=argc-1){
   printf("bad status=%u seen=%d argc=%d\n",s.status,seen,argc);return 4;
  }
  if(strcmp(buf,argv[seen+1])){
   printf("mismatch arg=%d expected='%s' actual='%s'\n",seen,argv[seen+1],buf);
   return 5;
  }
  seen++;
 }
 if(seen!=argc-1){printf("count expected=%d actual=%d\n",argc-1,seen);return 6;}
 printf("ARGC_MATCH=%d\n",seen);
 return 0;
}
