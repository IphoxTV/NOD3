/* N3TIR69: freestanding Windows MSVC-style command line argument parser.
 * Development reference for embedding a reloc-free PE64 code blob.
 * No malloc, IO, imports, floating point or C runtime dependencies.
 * ArgState offsets: src=0,dst=8,cap=16,first=20,len=24,status=28.
 * status 0=argument,1=end,2=output buffer overflow.
 */
typedef struct {
 const char *src;
 char *dst;
 unsigned cap;
 unsigned first;
 unsigned len;
 unsigned status;
} N69ArgState;
__declspec(noinline) void n69_next_arg(N69ArgState*s){
 const unsigned char*p=(const unsigned char*)s->src;
 unsigned count=0;
 int quoted=0;
 s->status=1;s->len=0;
 if(!p||!s->dst||s->cap==0){s->status=2;return;}
 while(*p==' '||*p=='\t')p++;
 if(!*p){s->src=(const char*)p;s->dst[0]=0;return;}
 s->status=0;
#define N69_PUT(ch) do {if(count+1u>=s->cap){s->status=2;return;}s->dst[count++]=(char)(ch);}while(0)
 if(s->first){
  /* MSVC argv[0] has a special quoted executable-path grammar. */
  if(*p=='"'){
   p++;
   while(*p&&*p!='"'){N69_PUT(*p);p++;}
   if(*p=='"')p++;
  }else{
   while(*p&&*p!=' '&&*p!='\t'){N69_PUT(*p);p++;}
  }
 }else{
  while(*p){
   unsigned backslashes=0;
   if(!quoted&&(*p==' '||*p=='\t'))break;
   while(*p=='\\'){backslashes++;p++;}
   if(*p=='"'){
    for(unsigned i=0;i<backslashes/2;i++)N69_PUT('\\');
    if(backslashes&1u){N69_PUT('"');p++;}
    else if(quoted&&p[1]=='"'){N69_PUT('"');p+=2;}
    else {quoted=!quoted;p++;}
   }else{
    for(unsigned i=0;i<backslashes;i++)N69_PUT('\\');
    if(!*p)break;
    if(!quoted&&(*p==' '||*p=='\t'))break;
    N69_PUT(*p);p++;
   }
  }
 }
 s->src=(const char*)p;
 s->len=count;
 s->dst[count]=0;
#undef N69_PUT
}
