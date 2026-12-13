/* Hash-native: native FNV-1a/SHA-1/SHA-256 for PE64 IR79,
 * behind std/hash and std/kit sha256_bytes (internal primitive
 * __hash(value, kind), no new public builtin). Kind is a
 * compile-time literal, so each call site emits only its own
 * algorithm: 0 fnv1a32(str)->num, 1 sha256(str)->hex,
 * 2 sha1(str)->byte list, 3 sha1(str)->hex, 4 sha256(byte
 * list)->byte list. Semantics are exactly the former
 * interpreted std/hash.n3 (see the General runtime n3g_hash
 * for the shared specification): string kinds reject a byte
 * outside tab/LF/CR, printable ASCII, 128..191, 194..244 with
 * "unsupported_byte"; the list kind accepts 0..255 and rejects
 * anything else with "invalid_byte". Pure computation: no
 * capability, no I/O, no imports. Input is already in memory;
 * blocks are compressed streaming over it from a 64-byte frame
 * buffer with O(1) extra state, no copy of the input and no
 * padding allocation. The only allocations are the result
 * payload/map, through the existing tracked allocator, so the
 * managed/agent memory budgets fail closed as usual; no GC
 * safepoint runs inside. R13=input raw ptr, R14=length,
 * R15=frame base; RBX/R12-R15 saved/restored around the
 * builtin. Compression is inlined (no subroutine, no new
 * unwind frame) at the block-loop and padding sites. */
#ifndef NOD3_IR87_NATIVE_HASH_H
#define NOD3_IR87_NATIVE_HASH_H
#define N87_H 0x000
#define N87_W 0x040
#define N87_K 0x2c0
#define N87_BUF 0x4c0
#define N87_POS 0x500
#define N87_FILL 0x508
#define N87_SEG 0x510
#define N87_IDX 0x518
#define N87_USED 0x520
#define N87_TAIL 0x528
#define N87_TMP 0x530
#define N87_DEST 0x538
#define N87_FRAME 0x540
typedef struct { size_t at[32]; int n; } N87Patches;
static void n87_jmp(Compiler*c,N87Patches*p){
 emit8(c,0xE9);p->at[p->n++]=c->n;u32(c,0);
}
static void n87_jcc(Compiler*c,unsigned cc,N87Patches*p){
 p->at[p->n++]=jcc(c,cc);
}
static void n87_resolve(Compiler*c,N87Patches*p,size_t target){
 for(int i=0;i<p->n;i++)rel(c,p->at[i],target);
 p->n=0;
}
/* Register codes: rax0 rcx1 rdx2 rbx3 rsi6 rdi7 r8..r12 8..12. */
static void n87_rex(Compiler*c,int w,int r,int x,int b){
 unsigned rex=0x40|(w?8u:0)|(r?4u:0)|(x?2u:0)|(b?1u:0);
 if(rex!=0x40)emit8(c,rex);
}
static void n87_op_rr(Compiler*c,unsigned op,int dst,int src){
 /* op dst,src (32-bit): add01 sub29 xor31 and21 or09 cmp39 */
 n87_rex(c,0,src>=8,0,dst>=8);emit8(c,op);
 emit8(c,0xc0|((unsigned)(src&7)<<3)|(unsigned)(dst&7));
}
static void n87_mov_rr(Compiler*c,int dst,int src){
 n87_op_rr(c,0x89,dst,src);
}
static void n87_imm(Compiler*c,int ext,int dst,int32_t imm,int wide){
 /* add0 or1 and4 sub5 xor6 cmp7 with imm8/imm32 */
 n87_rex(c,wide,0,0,dst>=8);
 if(imm>=-128&&imm<=127){
  emit8(c,0x83);emit8(c,0xc0|((unsigned)ext<<3)|(unsigned)(dst&7));
  emit8(c,(unsigned)imm);
 }else{
  emit8(c,0x81);emit8(c,0xc0|((unsigned)ext<<3)|(unsigned)(dst&7));
  u32(c,(uint32_t)imm);
 }
}
static void n87_shift(Compiler*c,int ext,int dst,unsigned n){
 /* rol0 ror1 shl4 shr5, imm8 */
 n87_rex(c,0,0,0,dst>=8);emit8(c,0xc1);
 emit8(c,0xc0|((unsigned)ext<<3)|(unsigned)(dst&7));emit8(c,n);
}
static void n87_mov_imm32(Compiler*c,int dst,uint32_t imm){
 n87_rex(c,0,0,0,dst>=8);emit8(c,0xb8|(unsigned)(dst&7));u32(c,imm);
}
static void n87_inc(Compiler*c,int dst){
 n87_rex(c,1,0,0,dst>=8);emit8(c,0xff);
 emit8(c,0xc0|(unsigned)(dst&7));
}
/* dword load/store [r15+disp] */
static void n87_load_frame(Compiler*c,int dst,uint32_t disp){
 n87_rex(c,0,dst>=8,0,1);emit8(c,0x8b);
 emit8(c,0x87|((unsigned)(dst&7)<<3));u32(c,disp);
}
static void n87_store_frame(Compiler*c,uint32_t disp,int src){
 n87_rex(c,0,src>=8,0,1);emit8(c,0x89);
 emit8(c,0x87|((unsigned)(src&7)<<3));u32(c,disp);
}
static void n87_op_frame(Compiler*c,unsigned op,int dst,uint32_t disp){
 /* op dst,[r15+disp] dword: add03 xor33 */
 n87_rex(c,0,dst>=8,0,1);emit8(c,op);
 emit8(c,0x87|((unsigned)(dst&7)<<3));u32(c,disp);
}
/* dword load/store/op [r15+r12*8+disp] (W/K indexed by t=r12) */
static void n87_load_indexed(Compiler*c,int dst,uint32_t disp){
 n87_rex(c,0,dst>=8,1,1);emit8(c,0x8b);
 emit8(c,0x84|((unsigned)(dst&7)<<3));emit8(c,0xe7);u32(c,disp);
}
static void n87_store_indexed(Compiler*c,uint32_t disp,int src){
 n87_rex(c,0,src>=8,1,1);emit8(c,0x89);
 emit8(c,0x84|((unsigned)(src&7)<<3));emit8(c,0xe7);u32(c,disp);
}
static void n87_op_indexed(Compiler*c,unsigned op,int dst,uint32_t disp){
 n87_rex(c,0,dst>=8,1,1);emit8(c,op);
 emit8(c,0x84|((unsigned)(dst&7)<<3));emit8(c,0xe7);u32(c,disp);
}
/* qword frame slot helpers */
static void n87_mov_slot_imm(Compiler*c,uint32_t disp,uint32_t v){
 const unsigned char op[]={0x49,0xc7,0x87};
 seq(c,op,sizeof(op));u32(c,disp);u32(c,v);
}
static void n87_mov_slot_rax(Compiler*c,uint32_t disp){
 const unsigned char op[]={0x49,0x89,0x87};
 seq(c,op,sizeof(op));u32(c,disp);
}
static void n87_mov_rax_slot(Compiler*c,uint32_t disp){
 const unsigned char op[]={0x49,0x8b,0x87};
 seq(c,op,sizeof(op));u32(c,disp);
}
static void n87_cmp_slot_imm(Compiler*c,uint32_t disp,unsigned v){
 const unsigned char op[]={0x49,0x83,0xbf};
 seq(c,op,sizeof(op));u32(c,disp);emit8(c,v);
}
static void n87_inc_slot(Compiler*c,uint32_t disp){
 const unsigned char op[]={0x49,0xff,0x87};
 seq(c,op,sizeof(op));u32(c,disp);
}
/* Validate byte in r10b (str kinds); bad jumps collect in err. */
static void n87_validate_r10b(Compiler*c,N87Patches*err){
 size_t ok[6];int nok=0;
 const unsigned char ws[]={9,10,13};
 for(int i=0;i<3;i++){
  N82_BYTES(c,0x41,0x80,0xfa,ws[i]); /* cmp r10b,ws */
  ok[nok++]=jcc(c,0x84);
 }
 N82_BYTES(c,0x41,0x80,0xfa,32);n87_jcc(c,0x82,err);
 N82_BYTES(c,0x41,0x80,0xfa,126);ok[nok++]=jcc(c,0x86);
 N82_BYTES(c,0x41,0x80,0xfa,128);n87_jcc(c,0x82,err);
 N82_BYTES(c,0x41,0x80,0xfa,191);ok[nok++]=jcc(c,0x86);
 N82_BYTES(c,0x41,0x80,0xfa,194);n87_jcc(c,0x82,err);
 N82_BYTES(c,0x41,0x80,0xfa,244);n87_jcc(c,0x87,err);
 for(int i=0;i<nok;i++)rel(c,ok[i],c->n);
}
/* Schedule first 16 words from BUF (t=r12). */
static void n87_schedule16(Compiler*c){
 n87_op_rr(c,0x31,12,12); /* xor r12d,r12d */
 const size_t loop=c->n;
 for(int j=0;j<4;j++){
  /* movzx dst,byte [r15+r12*4+BUF+j] */
  int dst=j?10:0;
  n87_rex(c,0,dst>=8,1,1);emit8(c,0x0f);emit8(c,0xb6);
  emit8(c,0x84|((unsigned)(dst&7)<<3));emit8(c,0xa7);
  u32(c,N87_BUF+(uint32_t)j);
  if(j<3){
   if(j)n87_op_rr(c,0x09,0,10); /* or eax,r10d */
   n87_shift(c,4,0,8); /* shl eax,8 */
  }else n87_op_rr(c,0x09,0,10);
 }
 n87_store_indexed(c,N87_W,0);
 n87_inc(c,12);n87_imm(c,7,12,16,1);
 size_t again=jcc(c,0x85);rel(c,again,loop);
}
static void n87_compress256(Compiler*c){
 n87_schedule16(c);
 /* t=16..63 */
 n87_mov_imm32(c,12,16);
 const size_t sched=c->n;
 n87_load_indexed(c,0,(uint32_t)(N87_W-120)); /* x=w[t-15] */
 n87_mov_rr(c,10,0);n87_shift(c,1,10,7);
 n87_mov_rr(c,11,0);n87_shift(c,1,11,18);
 n87_op_rr(c,0x31,10,11);n87_shift(c,5,0,3);
 n87_op_rr(c,0x31,10,0);n87_mov_rr(c,6,10); /* s0 in esi */
 n87_load_indexed(c,0,(uint32_t)(N87_W-16)); /* y=w[t-2] */
 n87_mov_rr(c,10,0);n87_shift(c,1,10,17);
 n87_mov_rr(c,11,0);n87_shift(c,1,11,19);
 n87_op_rr(c,0x31,10,11);n87_shift(c,5,0,10);
 n87_op_rr(c,0x31,10,0); /* s1 in r10d */
 n87_load_indexed(c,0,(uint32_t)(N87_W-128));
 n87_op_rr(c,0x01,0,6);
 n87_op_indexed(c,0x03,0,(uint32_t)(N87_W-56));
 n87_op_rr(c,0x01,0,10);
 n87_store_indexed(c,N87_W,0);
 n87_inc(c,12);n87_imm(c,7,12,64,1);
 size_t again=jcc(c,0x85);rel(c,again,sched);
 /* a0 b3 c1 d2 e6 f7 g8 h9 */
 static const int regs[8]={0,3,1,2,6,7,8,9};
 for(int i=0;i<8;i++)n87_load_frame(c,regs[i],N87_H+(uint32_t)(8*i));
 n87_op_rr(c,0x31,12,12);
 const size_t round=c->n;
 /* S1 -> r10d */
 n87_mov_rr(c,10,6);n87_shift(c,1,10,6);
 n87_mov_rr(c,11,6);n87_shift(c,1,11,11);
 n87_op_rr(c,0x31,10,11);
 n87_mov_rr(c,11,6);n87_shift(c,1,11,25);
 n87_op_rr(c,0x31,10,11);
 /* ch -> r11d */
 n87_mov_rr(c,11,7);n87_op_rr(c,0x31,11,8);
 n87_op_rr(c,0x21,11,6);n87_op_rr(c,0x31,11,8);
 /* temp1 -> r10d */
 n87_op_rr(c,0x01,10,9);n87_op_rr(c,0x01,10,11);
 n87_op_indexed(c,0x03,10,N87_K);
 n87_op_indexed(c,0x03,10,N87_W);
 /* S0 -> r11d (via TMP for 2nd/3rd rotations) */
 n87_mov_rr(c,11,0);n87_shift(c,1,11,2);
 n87_store_frame(c,N87_TMP,0);
 {const unsigned char ror[]={0x41,0xc1,0x8f};
  seq(c,ror,sizeof(ror));u32(c,N87_TMP);emit8(c,13);}
 n87_op_frame(c,0x33,11,N87_TMP);
 n87_store_frame(c,N87_TMP,0);
 {const unsigned char ror[]={0x41,0xc1,0x8f};
  seq(c,ror,sizeof(ror));u32(c,N87_TMP);emit8(c,22);}
 n87_op_frame(c,0x33,11,N87_TMP);
 /* rotate: h=g g=f f=e e=d+temp1 d=c c=b b=a */
 n87_mov_rr(c,9,8);n87_mov_rr(c,8,7);n87_mov_rr(c,7,6);
 n87_mov_rr(c,6,2);n87_op_rr(c,0x01,6,10);
 n87_mov_rr(c,2,1);n87_mov_rr(c,1,3);n87_mov_rr(c,3,0);
 /* maj (a=ebx b=ecx c=edx) -> eax; a=temp1+S0+maj */
 n87_mov_rr(c,0,3);n87_op_rr(c,0x21,0,1);
 n87_store_frame(c,N87_TMP,0);
 n87_mov_rr(c,0,3);n87_op_rr(c,0x31,0,1);
 n87_op_rr(c,0x21,0,2);
 n87_op_frame(c,0x33,0,N87_TMP);
 n87_op_rr(c,0x01,0,11);n87_op_rr(c,0x01,0,10);
 n87_inc(c,12);n87_imm(c,7,12,64,1);
 size_t again2=jcc(c,0x85);rel(c,again2,round);
 for(int i=0;i<8;i++){
  /* add [r15+H+8i],reg */
  n87_rex(c,0,regs[i]>=8,0,1);emit8(c,0x01);
  emit8(c,0x87|((unsigned)(regs[i]&7)<<3));
  u32(c,N87_H+(uint32_t)(8*i));
 }
}
static void n87_compress1(Compiler*c){
 n87_schedule16(c);
 n87_mov_imm32(c,12,16);
 const size_t sched=c->n;
 n87_load_indexed(c,0,(uint32_t)(N87_W-24));
 n87_op_indexed(c,0x33,0,(uint32_t)(N87_W-64));
 n87_op_indexed(c,0x33,0,(uint32_t)(N87_W-112));
 n87_op_indexed(c,0x33,0,(uint32_t)(N87_W-128));
 n87_shift(c,0,0,1); /* rol eax,1 */
 n87_store_indexed(c,N87_W,0);
 n87_inc(c,12);n87_imm(c,7,12,80,1);
 size_t again=jcc(c,0x85);rel(c,again,sched);
 /* a0 b3 c1 d2 e6, f7, k8 */
 static const int regs[5]={0,3,1,2,6};
 for(int i=0;i<5;i++)n87_load_frame(c,regs[i],N87_H+(uint32_t)(8*i));
 n87_op_rr(c,0x31,12,12);
 const size_t round=c->n;
 n87_imm(c,7,12,20,1);size_t to_ch=jcc(c,0x82);
 n87_imm(c,7,12,40,1);size_t to_par=jcc(c,0x82);
 n87_imm(c,7,12,60,1);size_t to_maj=jcc(c,0x82);
 /* 60..79 parity */
 n87_mov_rr(c,7,3);n87_op_rr(c,0x31,7,1);n87_op_rr(c,0x31,7,2);
 n87_mov_imm32(c,8,0xca62c1d6u);
 size_t done1=0;n82_jump(c,&done1);
 rel(c,to_ch,c->n);
 n87_mov_rr(c,7,1);n87_op_rr(c,0x31,7,2);
 n87_op_rr(c,0x21,7,3);n87_op_rr(c,0x31,7,2);
 n87_mov_imm32(c,8,0x5a827999u);
 size_t done2=0;n82_jump(c,&done2);
 rel(c,to_par,c->n);
 n87_mov_rr(c,7,3);n87_op_rr(c,0x31,7,1);n87_op_rr(c,0x31,7,2);
 n87_mov_imm32(c,8,0x6ed9eba1u);
 size_t done3=0;n82_jump(c,&done3);
 rel(c,to_maj,c->n);
 n87_mov_rr(c,7,3);n87_op_rr(c,0x21,7,1);
 n87_mov_rr(c,10,3);n87_op_rr(c,0x31,10,1);
 n87_op_rr(c,0x21,10,2);n87_op_rr(c,0x31,7,10);
 n87_mov_imm32(c,8,0x8f1bbcdcu);
 rel(c,done1,c->n);rel(c,done2,c->n);rel(c,done3,c->n);
 /* temp -> r10d */
 n87_mov_rr(c,10,0);n87_shift(c,0,10,5);
 n87_op_rr(c,0x01,10,7);n87_op_rr(c,0x01,10,6);
 n87_op_rr(c,0x01,10,8);
 n87_op_indexed(c,0x03,10,N87_W);
 n87_mov_rr(c,6,2);n87_mov_rr(c,2,1);
 n87_mov_rr(c,1,3);n87_shift(c,0,1,30);
 n87_mov_rr(c,3,0);n87_mov_rr(c,0,10);
 n87_inc(c,12);n87_imm(c,7,12,80,1);
 size_t again2=jcc(c,0x85);rel(c,again2,round);
 for(int i=0;i<5;i++){
  n87_rex(c,0,regs[i]>=8,0,1);emit8(c,0x01);
  emit8(c,0x87|((unsigned)(regs[i]&7)<<3));
  u32(c,N87_H+(uint32_t)(8*i));
 }
}
static void n87_compress(Compiler*c,int sha256){
 if(sha256)n87_compress256(c);else n87_compress1(c);
}
static void n87_init_state(Compiler*c,int kind){
 static const uint32_t h256[8]={0x6a09e667u,0xbb67ae85u,0x3c6ef372u,
  0xa54ff53au,0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u};
 static const uint32_t h1[5]={0x67452301u,0xefcdab89u,0x98badcfeu,
  0x10325476u,0xc3d2e1f0u};
 static const uint32_t k256[64]={
  0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,
  0x59f111f1u,0x923f82a4u,0xab1c5ed5u,0xd807aa98u,0x12835b01u,
  0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,
  0xc19bf174u,0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,
  0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,0x983e5152u,
  0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,
  0x06ca6351u,0x14292967u,0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,
  0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
  0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,
  0xd6990624u,0xf40e3585u,0x106aa070u,0x19a4c116u,0x1e376c08u,
  0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,
  0x682e6ff3u,0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,
  0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u};
 const int sha1=(kind==2||kind==3);
 const uint32_t* h=sha1?h1:h256;
 const int words=sha1?5:8;
 for(int i=0;i<words;i++){
  n87_mov_imm32(c,0,h[i]);
  n87_store_frame(c,N87_H+(uint32_t)(8*i),0);
 }
 if(!sha1)for(int i=0;i<64;i++){
  n87_mov_imm32(c,0,k256[i]);
  n87_store_frame(c,N87_K+(uint32_t)(8*i),0);
 }
}
/* Padding from BUF[0..TAIL) + total length r14; then success. */
static void n87_pad(Compiler*c,int sha256,N87Patches*to_success){
 n87_mov_rax_slot(c,N87_TAIL);
 /* mov byte [r15+rax+BUF],0x80 */
 N82_BYTES(c,0x41,0xc6,0x84,0x07);u32(c,N87_BUF);emit8(c,0x80);
 N82_BYTES(c,0x48,0x83,0xf8,56); /* cmp rax,56 */
 size_t small_tail=jcc(c,0x82);
 /* zero BUF[tail+1..64), compress, TAIL=0 */
 N82_BYTES(c,0x49,0x89,0xc4,0x49,0xff,0xc4); /* r12=rax+1 */
 const size_t zero1=c->n;
 n87_imm(c,7,12,64,1);size_t zero1_done=jcc(c,0x83);
 N82_BYTES(c,0x43,0xc6,0x84,0x27);u32(c,N87_BUF);emit8(c,0);
 n87_inc(c,12);jmp(c,zero1);
 rel(c,zero1_done,c->n);
 n87_compress(c,sha256);
 n87_mov_slot_imm(c,N87_TAIL,0);
 N82_BYTES(c,0x41,0xc6,0x87);u32(c,N87_BUF);emit8(c,0);
 rel(c,small_tail,c->n);
 /* zero BUF[tail+1..56) */
 n87_mov_rax_slot(c,N87_TAIL);
 N82_BYTES(c,0x49,0x89,0xc4,0x49,0xff,0xc4);
 const size_t zero2=c->n;
 n87_imm(c,7,12,56,1);size_t zero2_done=jcc(c,0x83);
 N82_BYTES(c,0x43,0xc6,0x84,0x27);u32(c,N87_BUF);emit8(c,0);
 n87_inc(c,12);jmp(c,zero2);
 rel(c,zero2_done,c->n);
 /* bit length big-endian at BUF+56 */
 N82_BYTES(c,0x4c,0x89,0xf0,0x48,0xc1,0xe0,0x03); /* rax=r14*8 */
 for(int i=0;i<8;i++){
  N82_BYTES(c,0x41,0x88,0x87);u32(c,N87_BUF+63-(uint32_t)i);
  if(i<7)N82_BYTES(c,0x48,0xc1,0xe8,0x08); /* shr rax,8 */
 }
 n87_compress(c,sha256);
 n87_jmp(c,to_success);
}
static void n87_teardown(Compiler*c){
 const unsigned char add[]={0x48,0x81,0xc4};
 seq(c,add,sizeof(add));u32(c,N87_FRAME);
 const unsigned char pop[]={0x41,0x5f,0x41,0x5e,0x41,0x5d,
                            0x41,0x5c,0x5b};
 seq(c,pop,sizeof(pop));
}
static void n87_emit_hash(Compiler*c,const N3IR31Module*m,int kind){
 N87Patches err={0},to_success={0};
 const int sha256=(kind==1||kind==4);
 const int words=kind==0?1:(kind==2||kind==3)?5:8;
 emit8(c,0x58);
 if(kind==4)n45_untag_list(c);else n43_untag_string(c);
 const unsigned char pro[]={
  0x53,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57, /* push rbx,r12-r15 */
  0x49,0x89,0xc5}; /* mov r13,rax */
 seq(c,pro,sizeof(pro));
 const unsigned char sub[]={0x48,0x81,0xec};
 seq(c,sub,sizeof(sub));u32(c,N87_FRAME);
 const unsigned char base[]={0x49,0x89,0xe7}; /* mov r15,rsp */
 seq(c,base,sizeof(base));
 if(kind==4){
  const unsigned char len[]={0x4d,0x8b,0xb5};
  seq(c,len,sizeof(len));u32(c,N48_LIST_TOTAL_OFFSET);
 }else{
  const unsigned char len[]={0x4d,0x8b,0x75,0x00};
  seq(c,len,sizeof(len)); /* mov r14,[r13] */
 }
 if(kind==0){
  n87_mov_imm32(c,0,2166136261u);
  n87_op_rr(c,0x31,12,12);
  const size_t loop=c->n;
  N82_BYTES(c,0x4d,0x39,0xf4); /* cmp r12,r14 */
  size_t done=jcc(c,0x83);
  /* movzx r10d,byte [r13+r12+8] */
  N82_BYTES(c,0x47,0x0f,0xb6,0x54,0x25,0x08);
  n87_validate_r10b(c,&err);
  n87_op_rr(c,0x31,0,10);
  N82_BYTES(c,0x69,0xc0);u32(c,16777619u); /* imul eax,eax,prime */
  n87_inc(c,12);jmp(c,loop);
  rel(c,done,c->n);
  n87_store_frame(c,N87_H,0);
  n87_jmp(c,&to_success);
 }else if(kind==4){
  n87_init_state(c,kind);
  n87_mov_slot_imm(c,N87_FILL,0);
  n87_mov_slot_imm(c,N87_IDX,0);
  {const unsigned char seg[]={0x4d,0x89,0xaf};
   seq(c,seg,sizeof(seg));u32(c,N87_SEG);} /* mov [SEG],r13 */
  {const unsigned char used[]={0x49,0x8b,0x45,0x00,
                               0x49,0x89,0x87};
   seq(c,used,sizeof(used));u32(c,N87_USED);} /* USED=[r13] */
  const size_t cell=c->n;
  {const unsigned char seg[]={0x49,0x8b,0x9f};
   seq(c,seg,sizeof(seg));u32(c,N87_SEG);} /* mov rbx,[SEG] */
  n87_mov_rax_slot(c,N87_IDX);
  {const unsigned char cmp[]={0x49,0x3b,0x87};
   seq(c,cmp,sizeof(cmp));u32(c,N87_USED);} /* cmp rax,[USED] */
  size_t seg_done=jcc(c,0x83);
  /* mov rax,[rbx+rax*8+16] */
  N82_BYTES(c,0x48,0x8b,0x44,0xc3,0x10);
  {size_t bad[8];int nbad=0;
   n83_int_param(c,0,255,bad,&nbad);
   for(int i=0;i<nbad;i++)err.at[err.n++]=bad[i];}
  {const unsigned char fill[]={0x49,0x8b,0x8f};
   seq(c,fill,sizeof(fill));u32(c,N87_FILL);} /* mov rcx,[FILL] */
  N82_BYTES(c,0x41,0x88,0x84,0x0f);u32(c,N87_BUF);
  n87_inc_slot(c,N87_FILL);
  n87_cmp_slot_imm(c,N87_FILL,64);
  size_t not_full=jcc(c,0x85);
  n87_compress(c,1);
  n87_mov_slot_imm(c,N87_FILL,0);
  rel(c,not_full,c->n);
  n87_inc_slot(c,N87_IDX);
  jmp(c,cell);
  rel(c,seg_done,c->n);
  {const unsigned char seg[]={0x49,0x8b,0x9f};
   seq(c,seg,sizeof(seg));u32(c,N87_SEG);}
  N82_BYTES(c,0x48,0x8b,0x43,0x08,0x48,0x85,0xc0);
  size_t list_done=jcc(c,0x84);
  emit8(c,0x49);emit8(c,0xba);u64(c,N43_LO48);
  N82_BYTES(c,0x4c,0x21,0xd0); /* and rax,r10 */
  n87_mov_slot_rax(c,N87_SEG);
  N82_BYTES(c,0x48,0x8b,0x08,0x49,0x89,0x8f);u32(c,N87_USED);
  n87_mov_slot_imm(c,N87_IDX,0);
  jmp(c,cell);
  rel(c,list_done,c->n);
  {const unsigned char tail[]={0x49,0x8b,0x87};
   seq(c,tail,sizeof(tail));u32(c,N87_FILL);
   n87_mov_slot_rax(c,N87_TAIL);}
  n87_pad(c,1,&to_success);
 }else{
  /* validate all bytes first */
  n87_op_rr(c,0x31,12,12);
  const size_t scan=c->n;
  N82_BYTES(c,0x4d,0x39,0xf4);
  size_t scanned=jcc(c,0x83);
  N82_BYTES(c,0x47,0x0f,0xb6,0x54,0x25,0x08);
  n87_validate_r10b(c,&err);
  n87_inc(c,12);jmp(c,scan);
  rel(c,scanned,c->n);
  n87_init_state(c,kind);
  n87_mov_slot_imm(c,N87_POS,0);
  const size_t block=c->n;
  n87_mov_rax_slot(c,N87_POS);
  N82_BYTES(c,0x48,0x8d,0x48,0x40); /* lea rcx,[rax+64] */
  N82_BYTES(c,0x4c,0x39,0xf1); /* cmp rcx,r14 */
  size_t tail=jcc(c,0x87);
  /* copy 64 bytes input[pos..] -> BUF */
  N82_BYTES(c,0x56,0x57); /* push rsi,rdi */
  N82_BYTES(c,0x49,0x8d,0x74,0x05,0x08); /* lea rsi,[rax+r13+8] */
  N82_BYTES(c,0x49,0x8d,0xbf);u32(c,N87_BUF); /* lea rdi,[r15+BUF] */
  N82_BYTES(c,0xb9,64,0,0,0,0xfc,0xf3,0xa4,0x5f,0x5e);
  n87_compress(c,sha256);
  {const unsigned char add[]={0x49,0x83,0x87};
   seq(c,add,sizeof(add));u32(c,N87_POS);emit8(c,64);}
  jmp(c,block);
  rel(c,tail,c->n);
  /* TAIL = len-pos; copy tail bytes to BUF */
  N82_BYTES(c,0x4c,0x89,0xf0); /* mov rax,r14 */
  {const unsigned char sub2[]={0x49,0x2b,0x87};
   seq(c,sub2,sizeof(sub2));u32(c,N87_POS);}
  n87_mov_slot_rax(c,N87_TAIL);
  n87_op_rr(c,0x31,12,12);
  const size_t copy=c->n;
  {const unsigned char cmp[]={0x4d,0x3b,0xa7};
   seq(c,cmp,sizeof(cmp));u32(c,N87_TAIL);} /* cmp r12,[TAIL] */
  size_t copied=jcc(c,0x83);
  {const unsigned char pos[]={0x49,0x8b,0x8f};
   seq(c,pos,sizeof(pos));u32(c,N87_POS);} /* mov rcx,[POS] */
  N82_BYTES(c,0x4c,0x01,0xe1); /* add rcx,r12 */
  N82_BYTES(c,0x41,0x0f,0xb6,0x44,0x0d,0x08);
  N82_BYTES(c,0x43,0x88,0x84,0x27);u32(c,N87_BUF);
  n87_inc(c,12);jmp(c,copy);
  rel(c,copied,c->n);
  n87_pad(c,sha256,&to_success);
 }
 /* ---- success: payload in rax, then teardown ---- */
 n87_resolve(c,&to_success,c->n);
 if(kind==0){
  n87_load_frame(c,0,N87_H);
  N82_BYTES(c,0xf2,0x48,0x0f,0x2a,0xc0, /* cvtsi2sd xmm0,rax */
             0x66,0x48,0x0f,0x7e,0xc0); /* movq rax,xmm0 */
 }else if(kind==2||kind==4){
  n45_new_list(c,0);
  for(int i=0;i<words*4;i++){
   n87_load_frame(c,0,N87_H+(uint32_t)(8*(i/4)));
   int shift=24-8*(i%4);
   if(shift)n87_shift(c,5,0,(unsigned)shift);
   n87_imm(c,4,0,255,0);
   N82_BYTES(c,0xf2,0x0f,0x2a,0xc0, /* cvtsi2sd xmm0,eax */
              0x66,0x48,0x0f,0x7e,0xc0);
   emit8(c,0x50);
   n45_list_push(c);
  }
  emit8(c,0x58); /* pop list payload */
 }else{
  N82_BYTES(c,0xb8);u32(c,(uint32_t)(words*8+8));
  n35_io_frame_enter(c);n44_allocate(c);n35_io_frame_leave(c);
  n87_mov_slot_rax(c,N87_DEST);
  N82_BYTES(c,0x48,0xc7,0x00);u32(c,(uint32_t)(words*8));
  for(int i=0;i<words;i++)for(int j=0;j<8;j++){
   n87_load_frame(c,0,N87_H+(uint32_t)(8*i));
   int shift=28-4*j;
   if(shift)n87_shift(c,5,0,(unsigned)shift);
   n87_imm(c,4,0,15,0);
   n87_imm(c,7,0,10,0);
   size_t digit=jcc(c,0x82);
   n87_imm(c,0,0,87,0); /* 'a'-10 */
   size_t store=0;n82_jump(c,&store);
   rel(c,digit,c->n);
   n87_imm(c,0,0,48,0); /* '0' */
   rel(c,store,c->n);
   {const unsigned char dest[]={0x49,0x8b,0x8f};
    seq(c,dest,sizeof(dest));u32(c,N87_DEST);}
   N82_BYTES(c,0x88,0x81);u32(c,(uint32_t)(8+i*8+j));
  }
  n87_mov_rax_slot(c,N87_DEST);
  n43_or_tag(c,N43_STR);
 }
 n87_teardown(c);
 emit8(c,0x50); /* push payload */
 n65_emit_map_result(c,m,1);
 size_t done=0;n82_jump(c,&done);
 /* ---- error result ---- */
 n87_resolve(c,&err,c->n);
 n87_teardown(c);
 n65_error_payload(c,m,kind==4?N65_INVALID_BYTE:N65_UNSUPPORTED_BYTE);
 n65_emit_map_result(c,m,0);
 rel(c,done,c->n);
}
#endif
