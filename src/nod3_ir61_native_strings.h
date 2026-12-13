/* N3TIR61 — native General string builtin bridge, byte semantics.
 * Length-prefixed strings [u64 len][bytes], 4MiB per native result (M13).
 * lower: ASCII A-Z only, preserves other UTF-8 bytes.
 * upper (debolezze leva 2, internal __upper): ASCII a-z only,
 * same shape; length-prefixed, so every byte is transformed,
 * exactly as the former std replace() composition did here.
 * contains: exact byte substring, including empty needle.
 * slice: strict 0<=from<=end<=byte_length, indices <=10,000,000.
 * All allocation occurs with the preexisting N3TIR44 tracked allocator.
 * NO automatic GC is run inside a constructor/substring operation.
 */
#ifndef NOD3_IR61_NATIVE_STRINGS_H
#define NOD3_IR61_NATIVE_STRINGS_H
static void n61_index(Compiler*c){
 n42_to_signed_integer(c);
 const unsigned char sign[]={0x48,0x85,0xC0};seq(c,sign,sizeof(sign));
 failure(c,0x88); /* JS: negative index */
 const unsigned char bound[]={0x48,0x3D};seq(c,bound,sizeof(bound));
 u32(c,10000000u);failure(c,0x87); /* JA: General index limit */
}
static void n61_emit_case(Compiler*c,int upper){
 emit8(c,0x58); /* input string */
 n43_untag_string(c);
 const unsigned char source[]={0x49,0x89,0xC4};seq(c,source,sizeof(source)); /* R12 */
 const unsigned char len[]={0x49,0x8B,0x04,0x24};seq(c,len,sizeof(len));
 const unsigned char bound[]={0x48,0x3D};seq(c,bound,sizeof(bound));
 u32(c,N43_TEXT_CAPACITY);failure(c,0x87);
 const unsigned char header[]={0x48,0x83,0xC0,0x08};seq(c,header,sizeof(header));
 n35_io_frame_enter(c);n44_allocate(c);n35_io_frame_leave(c);
 const unsigned char prepare[]={
  0x49,0x89,0xC1,         /* mov r9,rax = allocated raw string */
  0x49,0x8B,0x0C,0x24,    /* mov rcx,[r12] length */
  0x49,0x89,0x09,         /* mov [r9],rcx */
  0x49,0x8D,0x54,0x24,0x08, /* lea rdx,[r12+8] */
  0x4D,0x8D,0x41,0x08,    /* lea r8,[r9+8] */
  0x48,0x85,0xC9         /* test rcx,rcx */
 };seq(c,prepare,sizeof(prepare));
 size_t empty=jcc(c,0x84);
 const size_t loop=c->n;
 const unsigned char read[]={0x8A,0x02,0x3C,
  (unsigned char)(upper?'a':'A')}; /* mov al,[rdx]; cmp al,lo */
 seq(c,read,sizeof(read));size_t low=jcc(c,0x82);
 const unsigned char max[]={0x3C,(unsigned char)(upper?'z':'Z')};
 seq(c,max,sizeof(max));
 size_t high=jcc(c,0x87);
 const unsigned char change[]={(unsigned char)(upper?0x2C:0x04),0x20};
 seq(c,change,sizeof(change)); /* sub/add al,0x20 */
 rel(c,low,c->n);rel(c,high,c->n);
 const unsigned char step[]={
  0x41,0x88,0x00,    /* mov [r8],al */
  0x48,0xFF,0xC2,    /* inc rdx */
  0x49,0xFF,0xC0,    /* inc r8 */
  0x48,0xFF,0xC9     /* dec rcx */
 };seq(c,step,sizeof(step));
 size_t more=jcc(c,0x85);rel(c,more,loop);
 rel(c,empty,c->n);
 const unsigned char result[]={0x4C,0x89,0xC8};seq(c,result,sizeof(result));
 n43_or_tag(c,N43_STR);emit8(c,0x50);
}
static void n61_emit_lower(Compiler*c){n61_emit_case(c,0);}
static void n61_emit_upper(Compiler*c){n61_emit_case(c,1);}
static void n61_emit_contains(Compiler*c){
 emit8(c,0x58);n43_untag_string(c); /* needle */
 const unsigned char needle[]={0x49,0x89,0xC0};seq(c,needle,sizeof(needle)); /* R8 */
 emit8(c,0x58);n43_untag_string(c); /* haystack */
 const unsigned char hay[]={0x49,0x89,0xC1};seq(c,hay,sizeof(hay)); /* R9 */
 const unsigned char sizes[]={
  0x49,0x8B,0x08, /* mov rcx,[r8] needle length */
  0x49,0x8B,0x11, /* mov rdx,[r9] hay length */
  0x48,0x39,0xD1 /* cmp rcx,rdx */
 };seq(c,sizes,sizeof(sizes));
 size_t nofit=jcc(c,0x87);
 const unsigned char setup[]={
  0x48,0x29,0xCA, /* sub rdx,rcx = last start */
  0x31,0xC0      /* xor eax,eax = candidate index */
 };seq(c,setup,sizeof(setup));
 const size_t outer=c->n;
 const unsigned char positions[]={
  0x4D,0x8D,0x54,0x01,0x08, /* lea r10,[r9+rax+8] */
  0x4D,0x8D,0x58,0x08, /* lea r11,[r8+8] */
  0x49,0x8B,0x08,      /* mov rcx,[r8] */
  0x48,0x85,0xC9       /* test rcx,rcx */
 };seq(c,positions,sizeof(positions));
 size_t zero=jcc(c,0x84);
 const size_t inner=c->n;
 const unsigned char compare[]={0x41,0x8A,0x1A,0x41,0x3A,0x1B};
 seq(c,compare,sizeof(compare)); /* mov bl,[r10]; cmp bl,[r11] */
 size_t mismatch=jcc(c,0x85);
 const unsigned char nextbyte[]={
  0x49,0xFF,0xC2, /* inc r10 */
  0x49,0xFF,0xC3, /* inc r11 */
  0x48,0xFF,0xC9  /* dec rcx */
 };seq(c,nextbyte,sizeof(nextbyte));
 size_t again=jcc(c,0x85);rel(c,again,inner);
 rel(c,zero,c->n); /* matched or empty needle */
 movimm(c,(int64_t)(N43_BOOL+1));emit8(c,0xE9);
 size_t done_true=c->n;u32(c,0);
 rel(c,mismatch,c->n);
 const unsigned char finish[]={0x48,0x39,0xD0};seq(c,finish,sizeof(finish)); /* cmp rax,rdx */
 size_t last=jcc(c,0x83); /* jae => no more candidate */
 const unsigned char advance[]={0x48,0xFF,0xC0};seq(c,advance,sizeof(advance));
 jmp(c,outer);
 rel(c,last,c->n);rel(c,nofit,c->n);
 movimm(c,(int64_t)N43_BOOL);
 rel(c,done_true,c->n);
 emit8(c,0x50); /* boxed bool */
}
static void n61_emit_slice(Compiler*c){
 emit8(c,0x58);n61_index(c); /* end */
 const unsigned char end[]={0x49,0x89,0xC1};seq(c,end,sizeof(end)); /* R9 */
 emit8(c,0x58);n61_index(c); /* from */
 const unsigned char from[]={0x48,0x89,0xC3};seq(c,from,sizeof(from)); /* RBX */
 emit8(c,0x58);n43_untag_string(c); /* input text */
 const unsigned char source[]={0x49,0x89,0xC4};seq(c,source,sizeof(source)); /* R12 */
 const unsigned char chk[]={
  0x4C,0x39,0xCB,       /* cmp rbx,r9 */
 };seq(c,chk,sizeof(chk));failure(c,0x87); /* from > end */
 const unsigned char bound[]={
  0x4D,0x3B,0x0C,0x24 /* cmp r9,[r12] length */
 };seq(c,bound,sizeof(bound));failure(c,0x87);
 const unsigned char diff[]={0x49,0x29,0xD9};seq(c,diff,sizeof(diff)); /* sub r9,rbx */
 const unsigned char cap[]={0x49,0x81,0xF9};seq(c,cap,sizeof(cap));
 u32(c,N43_TEXT_CAPACITY);failure(c,0x87);
 const unsigned char preserve[]={
  0x53,          /* push from (rbx) */
  0x41,0x51,     /* push byte count (r9) */
  0x4C,0x89,0xC8, /* mov rax,r9 */
  0x48,0x83,0xC0,0x08 /* add rax,8 */
 };seq(c,preserve,sizeof(preserve));
 n35_io_frame_enter(c);n44_allocate(c);n35_io_frame_leave(c);
 const unsigned char restore[]={
  0x41,0x59, /* pop r9 = length */
  0x5B,      /* pop rbx = from */
  0x49,0x89,0xC2, /* mov r10,rax = destination */
  0x4D,0x89,0x0A, /* mov [r10],r9 = length */
  0x49,0x8D,0x54,0x1C,0x08, /* lea rdx,[r12+rbx+8] */
  0x4D,0x8D,0x42,0x08, /* lea r8,[r10+8] */
  0x4C,0x89,0xC9, /* mov rcx,r9 */
  0x48,0x85,0xC9 /* test rcx,rcx */
 };seq(c,restore,sizeof(restore));
 size_t empty=jcc(c,0x84);
 const size_t loop=c->n;
 const unsigned char copy[]={
  0x8A,0x02,      /* mov al,[rdx] */
  0x41,0x88,0x00, /* mov [r8],al */
  0x48,0xFF,0xC2, /* inc rdx */
  0x49,0xFF,0xC0, /* inc r8 */
  0x48,0xFF,0xC9  /* dec rcx */
 };seq(c,copy,sizeof(copy));
 size_t more=jcc(c,0x85);rel(c,more,loop);
 rel(c,empty,c->n);
 const unsigned char result[]={0x4C,0x89,0xD0};seq(c,result,sizeof(result));
 n43_or_tag(c,N43_STR);emit8(c,0x50);
}
#endif
