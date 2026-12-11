/* N3TIR63 — exact rational binary64 -> C11 "%.15g" decimal formatting.
 * Development-only source. Compiled once to reloc-free PE64 machine code.
 * The NOD3-produced EXE embeds the verified bytes: no C runtime/linker.
 *
 * Non-moving 48*32-bit finite integer arithmetic, no allocation, no I/O,
 * no global state. Works for every finite IEEE754 binary64, including
 * signed zero, subnormals and exponent +/-308.
 */
typedef unsigned int n63_u32;
typedef unsigned long long n63_u64;
typedef long long n63_i64;
#define N63_LIMBS 48
#ifdef N63_EMBED
#pragma function(memset,memcpy)
/* Freestanding replacements for compiler-synthesized bulk operations.
 * Their definitions reside in the SAME .text section as the formatter.
 * The development generator resolves only local REL32 references; NO CRT
 * symbols are carried into the finished PE64.
 */
__declspec(noinline)
void *n63_local_memset(void*dst,int byte,n63_u64 n){
 volatile unsigned char*p=(volatile unsigned char*)dst;
 n63_u64 i;for(i=0;i<n;i++)p[i]=(unsigned char)byte;
 return dst;
}
__declspec(noinline)
void *n63_local_memcpy(void*dst,const void*src,n63_u64 n){
 volatile unsigned char*p=(volatile unsigned char*)dst;
 const volatile unsigned char*s=(const volatile unsigned char*)src;
 n63_u64 i;for(i=0;i<n;i++)p[i]=s[i];
 return dst;
}
#endif /* N63_EMBED */

typedef struct { n63_u32 w[N63_LIMBS]; unsigned n; } N63Big;

static __forceinline void n63_set(N63Big*b,n63_u64 v){
 unsigned i;for(i=0;i<N63_LIMBS;i++)b->w[i]=0;
 b->w[0]=(n63_u32)v;b->w[1]=(n63_u32)(v>>32);
 b->n=b->w[1]?2u:1u;
}
static __forceinline void n63_mul10(N63Big*b){
 n63_u64 carry=0;unsigned i;
 for(i=0;i<b->n;i++){
  n63_u64 x=(n63_u64)b->w[i]*10u+carry;
  b->w[i]=(n63_u32)x;carry=x>>32;
 }
 if(carry){b->w[b->n]=(n63_u32)carry;b->n++;}
}
static __forceinline void n63_shift(N63Big*b,unsigned shift){
 unsigned words=shift>>5,bits=shift&31,old=b->n;
 n63_u32 carry=bits?b->w[old-1]>>(32-bits):0;
 int i;
 for(i=(int)old-1;i>=0;i--){
  n63_u32 lo=b->w[i];
  n63_u32 rest=(bits&&i)?b->w[i-1]>>(32-bits):0;
  b->w[i+words]=(lo<<bits)|rest;
 }
 for(i=0;i<(int)words;i++)b->w[i]=0;
 b->n=old+words;
 if(carry){b->w[b->n]=carry;b->n++;}
}
static __forceinline int n63_cmp(const N63Big*a,const N63Big*b){
 unsigned n=a->n,m=b->n;
 while(n>1&&!a->w[n-1])n--;
 while(m>1&&!b->w[m-1])m--;
 if(n!=m)return n>m?1:-1;
 while(n){
  n--;
  if(a->w[n]!=b->w[n])return a->w[n]>b->w[n]?1:-1;
 }
 return 0;
}
static __forceinline void n63_mul64(const N63Big*a,n63_u64 factor,N63Big*dst){
 n63_u32 lo=(n63_u32)factor,hi=(n63_u32)(factor>>32);
 n63_u64 carry=0;
 unsigned i;
 for(i=0;i<N63_LIMBS;i++)dst->w[i]=0;
 for(i=0;i<a->n;i++){
  n63_u64 p=(n63_u64)a->w[i]*lo+carry;
  dst->w[i]=(n63_u32)p;carry=p>>32;
 }
 dst->w[a->n]=(n63_u32)carry;
 if(hi){
  carry=0;
  for(i=0;i<a->n;i++){
   n63_u64 p=(n63_u64)a->w[i]*hi+carry;
   n63_u64 sum=(n63_u64)dst->w[i+1]+(n63_u32)p;
   dst->w[i+1]=(n63_u32)sum;
   carry=(p>>32)+(sum>>32);
  }
  dst->w[a->n+1]=(n63_u32)carry;
 }
 dst->n=a->n+2;
 while(dst->n>1&&!dst->w[dst->n-1])dst->n--;
}
static __forceinline int n63_vs_pow10(n63_u64 m,int p,int E){
 N63Big a,b;int i;
 n63_set(&a,m);n63_set(&b,1);
 if(E>=0)for(i=0;i<E;i++)n63_mul10(&b);
 else for(i=0;i<-E;i++)n63_mul10(&a);
 if(p>=0)n63_shift(&a,(unsigned)p);
 else n63_shift(&b,(unsigned)-p);
 return n63_cmp(&a,&b);
}
static __forceinline void n63_append(char **output,char ch){
 *(*output)++=ch;
}
static __forceinline void n63_copy_digits(char**output,const char*digits,int start,int count){
 int i;
 for(i=0;i<count;i++)*(*output)++=digits[start+i];
}
__declspec(noinline)
n63_u64 n63_decimal15_exact(char*out,n63_u64 bits){
 n63_u64 m;
 int p,E,top,q,i,length,sign=(int)(bits>>63);
 n63_u64 fraction=bits&0x000fffffffffffffULL;
 unsigned exp=(unsigned)((bits>>52)&0x7ffu);
 char digits[15],*cursor=out;
 n63_u64 rounded;
 N63Big numerator,denominator,product;

 if(sign)n63_append(&cursor,'-');
 if(!exp && !fraction){
  n63_append(&cursor,'0');
  *cursor=0;return (n63_u64)(cursor-out);
 }
 if(exp){
  m=(1ULL<<52)|fraction;
  p=(int)exp-1023-52;
 }else{
  m=fraction;
  p=-1022-52;
 }
 top=0;
 {n63_u64 v=m;while(v>>1){v>>=1;top++;}}
 {
  int binary_log=p+top;
  int num=binary_log*30103;
  E=num/100000;
  if(num<0 && num%100000)E--;
 }
 while(n63_vs_pow10(m,p,E)<0)E--;
 while(n63_vs_pow10(m,p,E+1)>=0)E++;

 q=14-E;
 n63_set(&numerator,m);n63_set(&denominator,1);
 if(q>=0)for(i=0;i<q;i++)n63_mul10(&numerator);
 else for(i=0;i<-q;i++)n63_mul10(&denominator);
 if(p>=0)n63_shift(&numerator,(unsigned)p);
 else n63_shift(&denominator,(unsigned)-p);

 {n63_u64 low=100000000000000ULL,high=1000000000000000ULL;
  while(low<high){
   n63_u64 mid=low+(high-low+1)/2;
   n63_mul64(&denominator,mid,&product);
   if(n63_cmp(&product,&numerator)<=0)low=mid;
   else high=mid-1;
  }
  rounded=low;
 }
 n63_shift(&numerator,1);
 n63_mul64(&denominator,2*rounded+1,&product);
 {
  int cmp=n63_cmp(&numerator,&product);
  if(cmp>0 || (!cmp&&(rounded&1)))rounded++;
 }
 if(rounded==1000000000000000ULL){
  rounded=100000000000000ULL;
  E++;
 }
 for(i=14;i>=0;i--){
  digits[i]=(char)('0'+(rounded%10));
  rounded/=10;
 }
 length=15;
 while(length>1 && digits[length-1]=='0')length--;

 if(E< -4 || E>=15){
  int exponent;
  n63_append(&cursor,digits[0]);
  if(length>1){
   n63_append(&cursor,'.');
   n63_copy_digits(&cursor,digits,1,length-1);
  }
  n63_append(&cursor,'e');
  exponent=E;
  if(exponent<0){n63_append(&cursor,'-');exponent=-exponent;}
  else n63_append(&cursor,'+');
  if(exponent>=100)n63_append(&cursor,(char)('0'+exponent/100));
  n63_append(&cursor,(char)('0'+(exponent/10)%10));
  n63_append(&cursor,(char)('0'+exponent%10));
 }else if(E>=0){
  int whole=E+1;
  if(length>whole){
   n63_copy_digits(&cursor,digits,0,whole);
   n63_append(&cursor,'.');
   n63_copy_digits(&cursor,digits,whole,length-whole);
  }else{
   n63_copy_digits(&cursor,digits,0,length);
   while(whole>length){n63_append(&cursor,'0');whole--;}
  }
 }else{
  n63_append(&cursor,'0');
  n63_append(&cursor,'.');
  for(i=0;i< -E-1;i++)n63_append(&cursor,'0');
  n63_copy_digits(&cursor,digits,0,length);
 }
 *cursor=0;
 return (n63_u64)(cursor-out);
}
