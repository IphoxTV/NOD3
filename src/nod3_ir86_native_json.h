/* Cinque-b: native JSON parser for PE64 IR79, behind std
 * parse_json (internal primitive __json_parse, no new public
 * builtin). Iterative state machine with an explicit container
 * stack in a reserved stack frame, so no new unwind frame is
 * needed and nesting is capped by the same value-depth > 64
 * "too_deep" rule as General. Semantics are exactly the former
 * std/json.n3 interpreted parser (see the General runtime
 * n3g_json_parse for the shared specification): strict grammar,
 * duplicate keys last-wins at first insertion position, \uXXXX
 * with surrogate pairs, raw string bytes printable ASCII or
 * supported UTF-8 bytes (128..191, 194..244), \b/\f and
 * unrepresentable \u controls are "unsupported_byte", numbers
 * keep 19 significant digits and scale by repeated SSE
 * multiply/divide by 10, bit-identical to General.
 * Containers and strings reuse the existing segmented
 * list/map constructors, list push, hash-map set and tracked
 * allocator, so entry caps (1,000,000), the 64 MiB managed
 * budget and the agent memory budget fail closed exactly as
 * building the value by hand; a decoded string over the 4 MiB
 * native text capacity fails like slice(). No GC safepoint
 * runs inside the parse. R13=input raw string, R14=pos,
 * R15=frame base; all three survive the reused emitters
 * (verified against their register use) and R13/R14/R15 are
 * saved/restored around the builtin like split/join. */
#ifndef NOD3_IR86_NATIVE_JSON_H
#define NOD3_IR86_NATIVE_JSON_H
#define N86_DEPTH 0x00
#define N86_COMPLETED 0x08
#define N86_ERROR 0x10
#define N86_STR_RETURN 0x18
#define N86_STR_START 0x20
#define N86_STR_LEN 0x28
#define N86_STR_ESCAPED 0x30
#define N86_STR_DEST 0x38
#define N86_STACK_BASE 0x100
#define N86_FRAME 0x960 /* 65 container entries * 32 + header */
typedef struct { size_t at[96]; int n; } N86Patches;
static void n86_jmp(Compiler*c,N86Patches*p){
 emit8(c,0xE9);p->at[p->n++]=c->n;u32(c,0);
}
static void n86_jcc(Compiler*c,unsigned cc,N86Patches*p){
 p->at[p->n++]=jcc(c,cc);
}
static void n86_resolve(Compiler*c,N86Patches*p,size_t target){
 for(int i=0;i<p->n;i++)rel(c,p->at[i],target);
 p->n=0;
}
static void n86_err(Compiler*c,int code,N86Patches*err){
 const unsigned char set[]={0x49,0xC7,0x87}; /* mov [r15+d],imm32 */
 seq(c,set,sizeof(set));u32(c,N86_ERROR);u32(c,(uint32_t)code);
 n86_jmp(c,err);
}
static void n86_mov_slot_imm(Compiler*c,uint32_t disp,uint32_t v){
 const unsigned char set[]={0x49,0xC7,0x87};
 seq(c,set,sizeof(set));u32(c,disp);u32(c,v);
}
static void n86_mov_rax_slot(Compiler*c,uint32_t disp){
 const unsigned char op[]={0x49,0x8B,0x87}; /* mov rax,[r15+d] */
 seq(c,op,sizeof(op));u32(c,disp);
}
static void n86_mov_slot_rax(Compiler*c,uint32_t disp){
 const unsigned char op[]={0x49,0x89,0x87}; /* mov [r15+d],rax */
 seq(c,op,sizeof(op));u32(c,disp);
}
static void n86_cmp_slot_imm8(Compiler*c,uint32_t disp,unsigned v){
 const unsigned char op[]={0x49,0x83,0xBF}; /* cmp qword [r15+d],v */
 seq(c,op,sizeof(op));u32(c,disp);emit8(c,v);
}
static void n86_inc_slot(Compiler*c,uint32_t disp){
 const unsigned char op[]={0x49,0xFF,0x87};
 seq(c,op,sizeof(op));u32(c,disp);
}
static void n86_dec_slot(Compiler*c,uint32_t disp){
 const unsigned char op[]={0x49,0xFF,0x8F};
 seq(c,op,sizeof(op));u32(c,disp);
}
static void n86_push_slot(Compiler*c,uint32_t disp){
 const unsigned char op[]={0x41,0xFF,0xB7}; /* push qword [r15+d] */
 seq(c,op,sizeof(op));u32(c,disp);
}
/* R10 = container entry at depth (minus_one: the open top). */
static void n86_entry_ptr(Compiler*c,int minus_one){
 n86_mov_rax_slot(c,N86_DEPTH);
 if(minus_one){const unsigned char dec[]={0x48,0xFF,0xC8};
  seq(c,dec,sizeof(dec));} /* dec rax */
 const unsigned char shl[]={0x48,0xC1,0xE0,0x05};
 seq(c,shl,sizeof(shl)); /* shl rax,5 */
 const unsigned char lea[]={0x4D,0x8D,0x94,0x07};
 seq(c,lea,sizeof(lea));u32(c,N86_STACK_BASE);
 /* lea r10,[r15+rax+0x100] */
}
static void n86_skip_ws(Compiler*c){
 const size_t loop=c->n;
 const unsigned char bound[]={0x4D,0x3B,0x75,0x00};
 seq(c,bound,sizeof(bound)); /* cmp r14,[r13] */
 size_t done=jcc(c,0x83); /* jae */
 const unsigned char load[]={0x43,0x0F,0xB6,0x44,0x35,0x08};
 seq(c,load,sizeof(load)); /* movzx eax,byte [r13+r14+8] */
 size_t adv[4];
 const unsigned char ws[]={' ',9,10,13};
 for(int i=0;i<4;i++){
  emit8(c,0x3C);emit8(c,ws[i]); /* cmp al,ws */
  adv[i]=jcc(c,0x84); /* je advance */
 }
 emit8(c,0xE9);size_t out=c->n;u32(c,0);
 for(int i=0;i<4;i++)rel(c,adv[i],c->n);
 const unsigned char inc[]={0x49,0xFF,0xC6};
 seq(c,inc,sizeof(inc)); /* inc r14 */
 jmp(c,loop);
 rel(c,done,c->n);rel(c,out,c->n);
}
static void n86_load_byte(Compiler*c){
 const unsigned char load[]={0x43,0x0F,0xB6,0x44,0x35,0x08};
 seq(c,load,sizeof(load)); /* movzx eax,byte [r13+r14+8] */
}
static void n86_cmp_al(Compiler*c,unsigned v){
 emit8(c,0x3C);emit8(c,v);
}
/* Hex4 at RBX (string scan cursor): EDX=value, RBX advanced.
 * Clobbers RAX,R9,R10. Malformed jumps to the error patches. */
static void n86_hex4(Compiler*c,N86Patches*err){
 const unsigned char init[]={
  0x31,0xD2,             /* xor edx,edx */
  0x41,0xB9,4,0,0,0     /* mov r9d,4 */
 };seq(c,init,sizeof(init));
 const size_t loop=c->n;
 const unsigned char bound[]={0x49,0x3B,0x5D,0x00};
 seq(c,bound,sizeof(bound)); /* cmp rbx,[r13] */
 n86_jcc(c,0x83,err); /* jae invalid (code preset by caller) */
 const unsigned char load[]={0x41,0x0F,0xB6,0x44,0x1D,0x08};
 seq(c,load,sizeof(load)); /* movzx eax,byte [r13+rbx+8] */
 const unsigned char digit[]={
  0x41,0x89,0xC2,        /* mov r10d,eax */
  0x41,0x83,0xEA,0x30,   /* sub r10d,'0' */
  0x41,0x83,0xFA,0x09    /* cmp r10d,9 */
 };seq(c,digit,sizeof(digit));
 size_t ok1=jcc(c,0x86); /* jbe digit ready */
 const unsigned char lower[]={
  0x41,0x89,0xC2,0x41,0x83,0xEA,0x61,0x41,0x83,0xFA,0x05
 };seq(c,lower,sizeof(lower)); /* r10d = c-'a', cmp 5 */
 size_t ok2=jcc(c,0x86);
 const unsigned char upper[]={
  0x41,0x89,0xC2,0x41,0x83,0xEA,0x41,0x41,0x83,0xFA,0x05
 };seq(c,upper,sizeof(upper)); /* r10d = c-'A', cmp 5 */
 n86_jcc(c,0x87,err); /* ja invalid */
 rel(c,ok2,c->n);
 const unsigned char plus10[]={0x41,0x83,0xC2,0x0A};
 seq(c,plus10,sizeof(plus10)); /* add r10d,10 */
 rel(c,ok1,c->n);
 const unsigned char acc[]={
  0xC1,0xE2,0x04,        /* shl edx,4 */
  0x44,0x01,0xD2,        /* add edx,r10d */
  0x48,0xFF,0xC3,        /* inc rbx */
  0x49,0xFF,0xC9         /* dec r9 */
 };seq(c,acc,sizeof(acc));
 size_t again=jcc(c,0x85);rel(c,again,loop); /* jne */
}
/* Surrogate combine after a high surrogate in EDX, RBX past its
 * hex digits: consume \uXXXX low surrogate, EDX=codepoint.
 * Clobbers RAX,R9,R10,R11. */
static void n86_surrogate(Compiler*c,N86Patches*err){
 const unsigned char save[]={0x41,0x89,0xD3};
 seq(c,save,sizeof(save)); /* mov r11d,edx */
 const unsigned char bound[]={
  0x48,0x8D,0x43,0x01,   /* lea rax,[rbx+1] */
  0x49,0x3B,0x45,0x00    /* cmp rax,[r13] */
 };seq(c,bound,sizeof(bound));
 n86_jcc(c,0x83,err); /* jae invalid */
 const unsigned char bs[]={0x41,0x80,0x7C,0x1D,0x08,0x5C};
 seq(c,bs,sizeof(bs)); /* cmp byte [r13+rbx+8],'\\' */
 n86_jcc(c,0x85,err);
 const unsigned char uu[]={0x41,0x80,0x7C,0x1D,0x09,0x75};
 seq(c,uu,sizeof(uu)); /* cmp byte [r13+rbx+9],'u' */
 n86_jcc(c,0x85,err);
 const unsigned char adv[]={0x48,0x83,0xC3,0x02};
 seq(c,adv,sizeof(adv)); /* add rbx,2 */
 n86_hex4(c,err);
 const unsigned char lo[]={0x81,0xFA,0x00,0xDC,0x00,0x00};
 seq(c,lo,sizeof(lo)); /* cmp edx,56320 */
 n86_jcc(c,0x82,err); /* jb invalid */
 const unsigned char hi[]={0x81,0xFA,0xFF,0xDF,0x00,0x00};
 seq(c,hi,sizeof(hi)); /* cmp edx,57343 */
 n86_jcc(c,0x87,err); /* ja invalid */
 const unsigned char combine[]={
  0x81,0xEA,0x00,0xDC,0x00,0x00, /* sub edx,56320 */
  0x44,0x89,0xD8,                /* mov eax,r11d */
  0x2D,0x00,0xD8,0x00,0x00,      /* sub eax,55296 */
  0xC1,0xE0,0x0A,                /* shl eax,10 */
  0x01,0xC2,                     /* add edx,eax */
  0x81,0xC2,0x00,0x00,0x01,0x00  /* add edx,65536 */
 };seq(c,combine,sizeof(combine));
}
static void n86_emit_json_parse(Compiler*c,const N3IR31Module*m){
 N86Patches to_value={0},to_key={0},to_after={0},to_string={0},
            to_key_return={0},err={0};
 emit8(c,0x58);n43_untag_string(c); /* raw input in RAX */
 const unsigned char pro[]={
  0x41,0x55,0x41,0x56,0x41,0x57, /* push r13,r14,r15 */
  0x49,0x89,0xC5                 /* mov r13,rax */
 };seq(c,pro,sizeof(pro));
 const unsigned char sub[]={0x48,0x81,0xEC};
 seq(c,sub,sizeof(sub));u32(c,N86_FRAME);
 const unsigned char base[]={
  0x49,0x89,0xE7,       /* mov r15,rsp */
  0x4D,0x31,0xF6        /* xor r14,r14 (pos=0) */
 };seq(c,base,sizeof(base));
 n86_mov_slot_imm(c,N86_DEPTH,0);
 n86_mov_slot_imm(c,N86_ERROR,1); /* default error: invalid_json */
 n86_jmp(c,&to_value);

 /* ---- string literal: R14 at opening quote, N86_STR_START
  * set, N86_STR_RETURN 0=value / 1=object key. Pass 1 validates
  * and counts decoded bytes (RBX=cursor, RCX=outlen, R8=escaped
  * flag); then one exact allocation and a fill pass. ---- */
 const size_t string_block=c->n;
 n86_resolve(c,&to_string,string_block);
 {
  const unsigned char init[]={
   0x4C,0x89,0xF3,      /* mov rbx,r14 */
   0x48,0xFF,0xC3,      /* inc rbx */
   0x31,0xC9,           /* xor ecx,ecx */
   0x45,0x31,0xC0       /* xor r8d,r8d */
  };seq(c,init,sizeof(init));
  const size_t scan=c->n;
  const unsigned char bound[]={0x49,0x3B,0x5D,0x00};
  seq(c,bound,sizeof(bound)); /* cmp rbx,[r13] */
  n86_jcc(c,0x83,&err); /* jae: unterminated */
  const unsigned char load[]={0x41,0x0F,0xB6,0x44,0x1D,0x08};
  seq(c,load,sizeof(load)); /* movzx eax,byte [r13+rbx+8] */
  n86_cmp_al(c,'"');size_t scan_done=jcc(c,0x84);
  n86_cmp_al(c,'\\');size_t escape=jcc(c,0x84);
  /* Raw byte: 32..126 ok; 127 invalid; 128..191 ok;
   * 192,193 invalid; 194..244 ok; 245..255 invalid. */
  n86_cmp_al(c,32);n86_jcc(c,0x82,&err); /* jb control */
  n86_cmp_al(c,126);size_t raw_ok1=jcc(c,0x86);
  n86_cmp_al(c,127);n86_jcc(c,0x84,&err);
  n86_cmp_al(c,191);size_t raw_ok2=jcc(c,0x86);
  n86_cmp_al(c,193);n86_jcc(c,0x86,&err);
  n86_cmp_al(c,244);n86_jcc(c,0x87,&err);
  rel(c,raw_ok1,c->n);rel(c,raw_ok2,c->n);
  const unsigned char raw_step[]={0x48,0xFF,0xC1,0x48,0xFF,0xC3};
  seq(c,raw_step,sizeof(raw_step)); /* inc rcx; inc rbx */
  jmp(c,scan);
  rel(c,escape,c->n);
  const unsigned char esc_init[]={
   0x41,0xB8,1,0,0,0,   /* mov r8d,1 */
   0x48,0xFF,0xC3       /* inc rbx */
  };seq(c,esc_init,sizeof(esc_init));
  seq(c,bound,sizeof(bound)); /* cmp rbx,[r13] */
  n86_jcc(c,0x83,&err);
  seq(c,load,sizeof(load));
  const unsigned char simple[]={'"','\\','/','n','r','t'};
  size_t simple_at[6];
  for(int i=0;i<6;i++){n86_cmp_al(c,simple[i]);
   simple_at[i]=jcc(c,0x84);}
  n86_cmp_al(c,'b');size_t unsup1=jcc(c,0x84);
  n86_cmp_al(c,'f');size_t unsup2=jcc(c,0x84);
  n86_cmp_al(c,'u');n86_jcc(c,0x85,&err); /* jne invalid */
  const unsigned char past_u[]={0x48,0xFF,0xC3};
  seq(c,past_u,sizeof(past_u)); /* inc rbx */
  n86_hex4(c,&err); /* EDX=codepoint */
  const unsigned char cp_hi[]={0x81,0xFA,0x00,0xD8,0x00,0x00};
  seq(c,cp_hi,sizeof(cp_hi)); /* cmp edx,55296 */
  size_t not_high=jcc(c,0x82); /* jb */
  const unsigned char cp_hi2[]={0x81,0xFA,0xFF,0xDB,0x00,0x00};
  seq(c,cp_hi2,sizeof(cp_hi2)); /* cmp edx,56319 */
  size_t not_high2=jcc(c,0x87); /* ja */
  n86_surrogate(c,&err);
  emit8(c,0xE9);size_t cp_len=c->n;u32(c,0);
  rel(c,not_high,c->n);rel(c,not_high2,c->n);
  const unsigned char cp_lo[]={0x81,0xFA,0x00,0xDC,0x00,0x00};
  seq(c,cp_lo,sizeof(cp_lo)); /* cmp edx,56320 */
  size_t cp_ok1=jcc(c,0x82); /* jb: not a lone low surrogate */
  const unsigned char cp_lo2[]={0x81,0xFA,0xFF,0xDF,0x00,0x00};
  seq(c,cp_lo2,sizeof(cp_lo2)); /* cmp edx,57343 */
  n86_jcc(c,0x86,&err); /* jbe: lone low surrogate */
  rel(c,cp_ok1,c->n);rel(c,cp_len,c->n);
  const unsigned char cp128[]={0x81,0xFA,0x80,0x00,0x00,0x00};
  seq(c,cp128,sizeof(cp128)); /* cmp edx,128 */
  size_t cp_ascii=jcc(c,0x82);
  const unsigned char cp2048[]={0x81,0xFA,0x00,0x08,0x00,0x00};
  seq(c,cp2048,sizeof(cp2048));
  size_t len2=jcc(c,0x82);
  const unsigned char cp65536[]={0x81,0xFA,0x00,0x00,0x01,0x00};
  seq(c,cp65536,sizeof(cp65536));
  size_t len3=jcc(c,0x82);
  const unsigned char add4[]={0x48,0x83,0xC1,0x04};
  seq(c,add4,sizeof(add4));jmp(c,scan);
  rel(c,len3,c->n);
  const unsigned char add3[]={0x48,0x83,0xC1,0x03};
  seq(c,add3,sizeof(add3));jmp(c,scan);
  rel(c,len2,c->n);
  const unsigned char add2[]={0x48,0x83,0xC1,0x02};
  seq(c,add2,sizeof(add2));jmp(c,scan);
  rel(c,cp_ascii,c->n);
  const unsigned char cp32[]={0x83,0xFA,0x20};
  seq(c,cp32,sizeof(cp32)); /* cmp edx,32 */
  size_t cp_ctrl=jcc(c,0x82);
  const unsigned char cp126[]={0x83,0xFA,0x7E};
  seq(c,cp126,sizeof(cp126));
  size_t cp_len1=jcc(c,0x86); /* jbe: printable */
  rel(c,unsup1,c->n);rel(c,unsup2,c->n);
  n86_err(c,3,&err); /* unsupported_byte */
  rel(c,cp_ctrl,c->n);
  const unsigned char ctrl[]={9,10,13};
  size_t ctrl_at[3];
  for(int i=0;i<3;i++){
   emit8(c,0x83);emit8(c,0xFA);emit8(c,ctrl[i]);
   ctrl_at[i]=jcc(c,0x84);
  }
  n86_err(c,3,&err);
  for(int i=0;i<6;i++)rel(c,simple_at[i],c->n);
  seq(c,raw_step,sizeof(raw_step)); /* inc rcx; inc rbx */
  jmp(c,scan);
  /* \uXXXX for a 1-byte codepoint: RBX is already past the hex
   * digits, so only the decoded length advances. */
  rel(c,cp_len1,c->n);
  for(int i=0;i<3;i++)rel(c,ctrl_at[i],c->n);
  {const unsigned char inc_len[]={0x48,0xFF,0xC1};
   seq(c,inc_len,sizeof(inc_len));} /* inc rcx */
  jmp(c,scan);
  rel(c,scan_done,c->n);
  const unsigned char finish[]={
   0x48,0xFF,0xC3,      /* inc rbx (past closing quote) */
   0x49,0x89,0xDE       /* mov r14,rbx */
  };seq(c,finish,sizeof(finish));
  const unsigned char store_len[]={0x49,0x89,0x8F};
  seq(c,store_len,sizeof(store_len));u32(c,N86_STR_LEN);
  const unsigned char store_esc[]={0x4D,0x89,0x87};
  seq(c,store_esc,sizeof(store_esc));u32(c,N86_STR_ESCAPED);
  const unsigned char cap[]={0x48,0x81,0xF9};
  seq(c,cap,sizeof(cap));u32(c,N43_TEXT_CAPACITY);
  failure(c,0x87); /* ja: over native text capacity, like slice */
  const unsigned char alloc_size[]={
   0x48,0x89,0xC8,      /* mov rax,rcx */
   0x48,0x83,0xC0,0x08  /* add rax,8 */
  };seq(c,alloc_size,sizeof(alloc_size));
  n35_io_frame_enter(c);n44_allocate(c);n35_io_frame_leave(c);
  n86_mov_slot_rax(c,N86_STR_DEST);
  const unsigned char set_len[]={
   0x49,0x8B,0x8F       /* mov rcx,[r15+len] */
  };seq(c,set_len,sizeof(set_len));u32(c,N86_STR_LEN);
  const unsigned char write_len[]={0x48,0x89,0x08};
  seq(c,write_len,sizeof(write_len)); /* mov [rax],rcx */
  n86_cmp_slot_imm8(c,N86_STR_ESCAPED,0);
  size_t decode=jcc(c,0x85); /* jne: escaped fill */
  /* Escape-free: copy the raw span once. */
  const unsigned char copy[]={
   0x56,0x57,           /* push rsi,rdi */
   0x4C,0x89,0xEE,      /* mov rsi,r13 */
   0x48,0x83,0xC6,0x09, /* add rsi,9 (len field + quote) */
   0x49,0x03,0xB7       /* add rsi,[r15+start] */
  };seq(c,copy,sizeof(copy));u32(c,N86_STR_START);
  const unsigned char copy2[]={0x49,0x8B,0xBF};
  seq(c,copy2,sizeof(copy2));u32(c,N86_STR_DEST);
  /* mov rdi,[r15+dest] */
  const unsigned char copy3[]={
   0x48,0x83,0xC7,0x08, /* add rdi,8 */
   0x49,0x8B,0x8F       /* mov rcx,[r15+len] */
  };seq(c,copy3,sizeof(copy3));u32(c,N86_STR_LEN);
  const unsigned char movsb[]={0xFC,0xF3,0xA4,0x5F,0x5E};
  seq(c,movsb,sizeof(movsb)); /* cld; rep movsb; pop rdi,rsi */
  emit8(c,0xE9);size_t filled=c->n;u32(c,0);
  /* Escaped fill: decode again, writing bytes (pass 1 already
   * validated, so error jumps here are unreachable guards). */
  rel(c,decode,c->n);
  const unsigned char dec_init[]={0x49,0x8B,0x9F};
  seq(c,dec_init,sizeof(dec_init));u32(c,N86_STR_START);
  /* mov rbx,[r15+start] */
  const unsigned char dec_init2[]={
   0x48,0xFF,0xC3,      /* inc rbx */
   0x4D,0x8B,0xA7       /* mov r12,[r15+dest] */
  };seq(c,dec_init2,sizeof(dec_init2));u32(c,N86_STR_DEST);
  const unsigned char dec_init3[]={0x49,0x83,0xC4,0x08};
  seq(c,dec_init3,sizeof(dec_init3)); /* add r12,8 */
  const size_t dec_loop=c->n;
  const unsigned char dec_load[]={0x41,0x0F,0xB6,0x44,0x1D,0x08};
  seq(c,dec_load,sizeof(dec_load));
  n86_cmp_al(c,'"');size_t dec_done=jcc(c,0x84);
  n86_cmp_al(c,'\\');size_t dec_escape=jcc(c,0x84);
  const unsigned char dec_store[]={
   0x41,0x88,0x04,0x24, /* mov [r12],al */
   0x49,0xFF,0xC4,      /* inc r12 */
   0x48,0xFF,0xC3       /* inc rbx */
  };seq(c,dec_store,sizeof(dec_store));
  jmp(c,dec_loop);
  rel(c,dec_escape,c->n);
  const unsigned char dec_esc[]={0x48,0xFF,0xC3};
  seq(c,dec_esc,sizeof(dec_esc)); /* inc rbx */
  seq(c,dec_load,sizeof(dec_load));
  seq(c,dec_esc,sizeof(dec_esc)); /* inc rbx past escape char */
  size_t store_al[3];
  const unsigned char self[]={'"','\\','/'};
  for(int i=0;i<3;i++){n86_cmp_al(c,self[i]);
   store_al[i]=jcc(c,0x84);}
  n86_cmp_al(c,'n');size_t esc_n=jcc(c,0x84);
  n86_cmp_al(c,'r');size_t esc_r=jcc(c,0x84);
  n86_cmp_al(c,'t');size_t esc_t=jcc(c,0x84);
  /* 'u' is the only remaining validated escape. */
  n86_hex4(c,&err);
  const unsigned char d_hi[]={0x81,0xFA,0x00,0xD8,0x00,0x00};
  seq(c,d_hi,sizeof(d_hi));
  size_t d_not_high=jcc(c,0x82);
  const unsigned char d_hi2[]={0x81,0xFA,0xFF,0xDB,0x00,0x00};
  seq(c,d_hi2,sizeof(d_hi2));
  size_t d_not_high2=jcc(c,0x87);
  n86_surrogate(c,&err);
  rel(c,d_not_high,c->n);rel(c,d_not_high2,c->n);
  const unsigned char d128[]={0x81,0xFA,0x80,0x00,0x00,0x00};
  seq(c,d128,sizeof(d128));
  size_t enc1=jcc(c,0x82);
  const unsigned char d2048[]={0x81,0xFA,0x00,0x08,0x00,0x00};
  seq(c,d2048,sizeof(d2048));
  size_t enc2=jcc(c,0x82);
  const unsigned char d65536[]={0x81,0xFA,0x00,0x00,0x01,0x00};
  seq(c,d65536,sizeof(d65536));
  size_t enc3=jcc(c,0x82);
  /* 4-byte UTF-8 */
  const struct {int shift;int add;} enc4[]={{18,240},{12,128},
                                            {6,128},{0,128}};
  for(int i=0;i<4;i++){
   const unsigned char mv[]={0x89,0xD0}; /* mov eax,edx */
   seq(c,mv,sizeof(mv));
   if(enc4[i].shift){
    const unsigned char sh[]={0xC1,0xE8,(unsigned char)enc4[i].shift};
    seq(c,sh,sizeof(sh));
   }
   if(i>0){const unsigned char and63[]={0x83,0xE0,0x3F};
    seq(c,and63,sizeof(and63));}
   emit8(c,0x05);u32(c,(uint32_t)enc4[i].add); /* add eax,add */
   const unsigned char st[]={0x41,0x88,0x04,0x24,0x49,0xFF,0xC4};
   seq(c,st,sizeof(st)); /* mov [r9],al; inc r9 */
  }
  jmp(c,dec_loop);
  rel(c,enc3,c->n);
  const struct {int shift;int add;} enc3b[]={{12,224},{6,128},
                                             {0,128}};
  for(int i=0;i<3;i++){
   const unsigned char mv[]={0x89,0xD0};
   seq(c,mv,sizeof(mv));
   if(enc3b[i].shift){
    const unsigned char sh[]={0xC1,0xE8,(unsigned char)enc3b[i].shift};
    seq(c,sh,sizeof(sh));
   }
   if(i>0){const unsigned char and63[]={0x83,0xE0,0x3F};
    seq(c,and63,sizeof(and63));}
   emit8(c,0x05);u32(c,(uint32_t)enc3b[i].add);
   const unsigned char st[]={0x41,0x88,0x04,0x24,0x49,0xFF,0xC4};
   seq(c,st,sizeof(st));
  }
  jmp(c,dec_loop);
  rel(c,enc2,c->n);
  const struct {int shift;int add;} enc2b[]={{6,192},{0,128}};
  for(int i=0;i<2;i++){
   const unsigned char mv[]={0x89,0xD0};
   seq(c,mv,sizeof(mv));
   if(enc2b[i].shift){
    const unsigned char sh[]={0xC1,0xE8,(unsigned char)enc2b[i].shift};
    seq(c,sh,sizeof(sh));
   }
   if(i>0){const unsigned char and63[]={0x83,0xE0,0x3F};
    seq(c,and63,sizeof(and63));}
   emit8(c,0x05);u32(c,(uint32_t)enc2b[i].add);
   const unsigned char st[]={0x41,0x88,0x04,0x24,0x49,0xFF,0xC4};
   seq(c,st,sizeof(st));
  }
  jmp(c,dec_loop);
  rel(c,enc1,c->n);
  const unsigned char store_dl[]={
   0x41,0x88,0x14,0x24, /* mov [r12],dl */
   0x49,0xFF,0xC4       /* inc r12 */
  };seq(c,store_dl,sizeof(store_dl));
  jmp(c,dec_loop);
  rel(c,esc_n,c->n);
  {const unsigned char mv[]={0xB0,10};seq(c,mv,sizeof(mv));}
  emit8(c,0xE9);size_t esc_store=c->n;u32(c,0);
  rel(c,esc_r,c->n);
  {const unsigned char mv[]={0xB0,13};seq(c,mv,sizeof(mv));}
  emit8(c,0xE9);size_t esc_store2=c->n;u32(c,0);
  rel(c,esc_t,c->n);
  {const unsigned char mv[]={0xB0,9};seq(c,mv,sizeof(mv));}
  for(int i=0;i<3;i++)rel(c,store_al[i],c->n);
  rel(c,esc_store,c->n);rel(c,esc_store2,c->n);
  const unsigned char esc_put[]={
   0x41,0x88,0x04,0x24,0x49,0xFF,0xC4
  };seq(c,esc_put,sizeof(esc_put));
  jmp(c,dec_loop);
  rel(c,dec_done,c->n);rel(c,filled,c->n);
  n86_mov_rax_slot(c,N86_STR_DEST);
  n43_or_tag(c,N43_STR);
  n86_mov_slot_rax(c,N86_COMPLETED);
  n86_cmp_slot_imm8(c,N86_STR_RETURN,1);
  n86_jcc(c,0x84,&to_key_return);
  n86_jmp(c,&to_after);
 }

 /* ---- value state ---- */
 const size_t value_state=c->n;
 n86_resolve(c,&to_value,value_state);
 n86_cmp_slot_imm8(c,N86_DEPTH,64);
 {size_t deep=jcc(c,0x86); /* jbe: depth ok */
  n86_err(c,2,&err); /* too_deep */
  rel(c,deep,c->n);}
 n86_skip_ws(c);
 const unsigned char vbound[]={0x4D,0x3B,0x75,0x00};
 seq(c,vbound,sizeof(vbound)); /* cmp r14,[r13] */
 n86_jcc(c,0x83,&err); /* jae invalid */
 n86_load_byte(c);
 n86_cmp_al(c,'{');size_t is_obj=jcc(c,0x84);
 n86_cmp_al(c,'[');size_t is_arr=jcc(c,0x84);
 n86_cmp_al(c,'"');size_t is_str=jcc(c,0x84);
 n86_cmp_al(c,'-');size_t is_num=jcc(c,0x84);
 n86_cmp_al(c,'0');size_t not_digit=jcc(c,0x82);
 n86_cmp_al(c,'9');size_t is_digit=jcc(c,0x86);
 rel(c,not_digit,c->n);
 n86_cmp_al(c,'t');size_t is_true=jcc(c,0x84);
 n86_cmp_al(c,'f');size_t is_false=jcc(c,0x84);
 n86_cmp_al(c,'n');size_t is_null=jcc(c,0x84);
 n86_err(c,1,&err);

 /* literals true/false/null */
 {
  const struct {size_t at;const char* word;uint64_t value;} lits[]={
   {is_true,"true",N43_BOOL+1},{is_false,"false",N43_BOOL},
   {is_null,"null",N43_NIL}};
  for(int i=0;i<3;i++){
   rel(c,lits[i].at,c->n);
   size_t wlen=strlen(lits[i].word);
   const unsigned char lea[]={0x49,0x8D,0x46};
   seq(c,lea,sizeof(lea));emit8(c,(unsigned)wlen);
   /* lea rax,[r14+wlen] */
   const unsigned char cmpn[]={0x49,0x3B,0x45,0x00};
   seq(c,cmpn,sizeof(cmpn)); /* cmp rax,[r13] */
   n86_jcc(c,0x87,&err); /* ja invalid */
   for(size_t k=0;k<wlen;k++){
    const unsigned char cmpb[]={0x43,0x80,0x7C,0x35};
    seq(c,cmpb,sizeof(cmpb));
    emit8(c,(unsigned)(8+k));
    emit8(c,(unsigned char)lits[i].word[k]);
    n86_jcc(c,0x85,&err); /* jne invalid */
   }
   const unsigned char adv[]={0x49,0x83,0xC6};
   seq(c,adv,sizeof(adv));emit8(c,(unsigned)wlen);
   /* add r14,wlen */
   movimm(c,(int64_t)lits[i].value);
   n86_mov_slot_rax(c,N86_COMPLETED);
   n86_jmp(c,&to_after);
  }
 }

 /* string value */
 rel(c,is_str,c->n);
 n86_mov_slot_imm(c,N86_STR_RETURN,0);
 {const unsigned char set_start[]={0x4D,0x89,0xB7};
  seq(c,set_start,sizeof(set_start));u32(c,N86_STR_START);}
 /* mov [r15+start],r14 */
 n86_jmp(c,&to_string);

 /* object create */
 rel(c,is_obj,c->n);
 {const unsigned char inc[]={0x49,0xFF,0xC6};
  seq(c,inc,sizeof(inc));}
 n46_new_map(c); /* pushes tagged map */
 n86_entry_ptr(c,0);
 emit8(c,0x58); /* pop map */
 {const unsigned char store[]={0x49,0x89,0x02};
  seq(c,store,sizeof(store));} /* mov [r10],rax */
 {const unsigned char kind[]={0x49,0xC7,0x42,0x10};
  seq(c,kind,sizeof(kind));u32(c,1);} /* kind=map */
 n86_inc_slot(c,N86_DEPTH);
 n86_skip_ws(c);
 seq(c,vbound,sizeof(vbound));
 size_t obj_key=jcc(c,0x83); /* jae: key state reports invalid */
 {const unsigned char cmpb[]={0x43,0x80,0x7C,0x35,0x08,'}'};
  seq(c,cmpb,sizeof(cmpb));}
 size_t obj_not_empty=jcc(c,0x85);
 {const unsigned char inc[]={0x49,0xFF,0xC6};
  seq(c,inc,sizeof(inc));}
 n86_entry_ptr(c,1);
 {const unsigned char load[]={0x49,0x8B,0x02};
  seq(c,load,sizeof(load));}
 n86_mov_slot_rax(c,N86_COMPLETED);
 n86_dec_slot(c,N86_DEPTH);
 n86_jmp(c,&to_after);
 rel(c,obj_key,c->n);rel(c,obj_not_empty,c->n);
 n86_jmp(c,&to_key);

 /* array create */
 rel(c,is_arr,c->n);
 {const unsigned char inc[]={0x49,0xFF,0xC6};
  seq(c,inc,sizeof(inc));}
 n45_new_list(c,0);
 n86_entry_ptr(c,0);
 emit8(c,0x58);
 {const unsigned char store[]={0x49,0x89,0x02};
  seq(c,store,sizeof(store));}
 {const unsigned char kind[]={0x49,0xC7,0x42,0x10};
  seq(c,kind,sizeof(kind));u32(c,0);} /* kind=list */
 n86_inc_slot(c,N86_DEPTH);
 n86_skip_ws(c);
 seq(c,vbound,sizeof(vbound));
 size_t arr_value=jcc(c,0x83);
 {const unsigned char cmpb[]={0x43,0x80,0x7C,0x35,0x08,']'};
  seq(c,cmpb,sizeof(cmpb));}
 size_t arr_not_empty=jcc(c,0x85);
 {const unsigned char inc[]={0x49,0xFF,0xC6};
  seq(c,inc,sizeof(inc));}
 n86_entry_ptr(c,1);
 {const unsigned char load[]={0x49,0x8B,0x02};
  seq(c,load,sizeof(load));}
 n86_mov_slot_rax(c,N86_COMPLETED);
 n86_dec_slot(c,N86_DEPTH);
 n86_jmp(c,&to_after);
 rel(c,arr_value,c->n);rel(c,arr_not_empty,c->n);
 n86_jmp(c,&to_value);

 /* ---- number: XMM0=value, RBX=kept, RCX=exp10, RDX=digits,
  * R8=neg, R9=first digit / exponent sign, R10=digit/exponent.
  * Same accumulation and scaling order as General. ---- */
 rel(c,is_num,c->n);rel(c,is_digit,c->n);
 {
  const unsigned char init[]={
   0x0F,0x57,0xC0,      /* xorps xmm0,xmm0 */
   0x31,0xDB,           /* xor ebx,ebx */
   0x48,0x31,0xC9,      /* xor rcx,rcx */
   0x31,0xD2,           /* xor edx,edx */
   0x45,0x31,0xC0,      /* xor r8d,r8d */
   0x45,0x31,0xC9       /* xor r9d,r9d */
  };seq(c,init,sizeof(init));
  {const unsigned char cmpb[]={0x43,0x80,0x7C,0x35,0x08,'-'};
   seq(c,cmpb,sizeof(cmpb));}
  size_t int_loop_pre=jcc(c,0x85);
  const unsigned char neg[]={
   0x41,0xB8,1,0,0,0,   /* mov r8d,1 */
   0x49,0xFF,0xC6       /* inc r14 */
  };seq(c,neg,sizeof(neg));
  rel(c,int_loop_pre,c->n);
  const size_t int_loop=c->n;
  seq(c,vbound,sizeof(vbound));
  size_t int_done1=jcc(c,0x83);
  n86_load_byte(c);
  const unsigned char digit[]={
   0x83,0xE8,0x30,      /* sub eax,'0' */
   0x83,0xF8,0x09       /* cmp eax,9 */
  };seq(c,digit,sizeof(digit));
  size_t int_done2=jcc(c,0x87);
  const unsigned char save_digit[]={0x41,0x89,0xC2};
  seq(c,save_digit,sizeof(save_digit)); /* mov r10d,eax */
  const unsigned char first[]={
   0x48,0x85,0xD2       /* test rdx,rdx */
  };seq(c,first,sizeof(first));
  size_t not_first=jcc(c,0x85);
  const unsigned char set_first[]={0x45,0x89,0xD1};
  seq(c,set_first,sizeof(set_first)); /* mov r9d,r10d */
  rel(c,not_first,c->n);
  const unsigned char inc_digits[]={0x48,0xFF,0xC2};
  seq(c,inc_digits,sizeof(inc_digits)); /* inc rdx */
  const unsigned char value_bits[]={
   0x66,0x48,0x0F,0x7E,0xC0, /* movq rax,xmm0 */
   0x48,0x85,0xC0            /* test rax,rax */
  };seq(c,value_bits,sizeof(value_bits));
  size_t value_nonzero=jcc(c,0x85);
  const unsigned char digit_zero[]={0x45,0x85,0xD2};
  seq(c,digit_zero,sizeof(digit_zero)); /* test r10d,r10d */
  size_t next_digit=jcc(c,0x84);
  const unsigned char set_value[]={
   0xF2,0x49,0x0F,0x2A,0xC2, /* cvtsi2sd xmm0,r10 */
   0xBB,1,0,0,0              /* mov ebx,1 */
  };seq(c,set_value,sizeof(set_value));
  emit8(c,0xE9);size_t next_digit2=c->n;u32(c,0);
  rel(c,value_nonzero,c->n);
  const unsigned char kept[]={0x83,0xFB,0x13};
  seq(c,kept,sizeof(kept)); /* cmp ebx,19 */
  size_t exp_inc=jcc(c,0x83); /* jae */
  movimm(c,(int64_t)UINT64_C(0x4024000000000000)); /* 10.0 */
  const unsigned char mul_add[]={
   0x66,0x48,0x0F,0x6E,0xC8, /* movq xmm1,rax */
   0xF2,0x0F,0x59,0xC1,      /* mulsd xmm0,xmm1 */
   0xF2,0x49,0x0F,0x2A,0xD2, /* cvtsi2sd xmm2,r10 */
   0xF2,0x0F,0x58,0xC2,      /* addsd xmm0,xmm2 */
   0xFF,0xC3                 /* inc ebx */
  };seq(c,mul_add,sizeof(mul_add));
  emit8(c,0xE9);size_t next_digit3=c->n;u32(c,0);
  rel(c,exp_inc,c->n);
  const unsigned char inc_exp[]={0x48,0xFF,0xC1};
  seq(c,inc_exp,sizeof(inc_exp)); /* inc rcx */
  rel(c,next_digit,c->n);rel(c,next_digit2,c->n);
  rel(c,next_digit3,c->n);
  {const unsigned char inc[]={0x49,0xFF,0xC6};
   seq(c,inc,sizeof(inc));}
  jmp(c,int_loop);
  rel(c,int_done1,c->n);rel(c,int_done2,c->n);
  const unsigned char digits_check[]={0x48,0x85,0xD2};
  seq(c,digits_check,sizeof(digits_check));
  n86_jcc(c,0x84,&err); /* no integer digits */
  const unsigned char leading[]={0x48,0x83,0xFA,0x01};
  seq(c,leading,sizeof(leading)); /* cmp rdx,1 */
  size_t frac_check=jcc(c,0x86); /* jbe */
  const unsigned char first_zero[]={0x45,0x85,0xC9};
  seq(c,first_zero,sizeof(first_zero)); /* test r9d,r9d */
  n86_jcc(c,0x84,&err); /* leading zero */
  rel(c,frac_check,c->n);
  seq(c,vbound,sizeof(vbound));
  size_t exp_check1=jcc(c,0x83);
  {const unsigned char cmpb[]={0x43,0x80,0x7C,0x35,0x08,'.'};
   seq(c,cmpb,sizeof(cmpb));}
  size_t exp_check2=jcc(c,0x85);
  {const unsigned char inc[]={0x49,0xFF,0xC6};
   seq(c,inc,sizeof(inc));}
  {const unsigned char zero[]={0x31,0xD2};
   seq(c,zero,sizeof(zero));} /* xor edx,edx */
  const size_t frac_loop=c->n;
  seq(c,vbound,sizeof(vbound));
  size_t frac_done1=jcc(c,0x83);
  n86_load_byte(c);
  seq(c,digit,sizeof(digit));
  size_t frac_done2=jcc(c,0x87);
  seq(c,save_digit,sizeof(save_digit));
  seq(c,inc_digits,sizeof(inc_digits));
  seq(c,value_bits,sizeof(value_bits));
  size_t f_value_nonzero=jcc(c,0x85);
  seq(c,digit_zero,sizeof(digit_zero));
  size_t f_zero_digit=jcc(c,0x84);
  seq(c,set_value,sizeof(set_value));
  const unsigned char dec_exp[]={0x48,0xFF,0xC9};
  seq(c,dec_exp,sizeof(dec_exp)); /* dec rcx */
  emit8(c,0xE9);size_t f_next=c->n;u32(c,0);
  rel(c,f_zero_digit,c->n);
  seq(c,dec_exp,sizeof(dec_exp));
  emit8(c,0xE9);size_t f_next2=c->n;u32(c,0);
  rel(c,f_value_nonzero,c->n);
  seq(c,kept,sizeof(kept)); /* cmp ebx,19 */
  size_t f_next3=jcc(c,0x83); /* jae: drop digit, exp unchanged */
  movimm(c,(int64_t)UINT64_C(0x4024000000000000));
  seq(c,mul_add,sizeof(mul_add));
  seq(c,dec_exp,sizeof(dec_exp));
  rel(c,f_next,c->n);rel(c,f_next2,c->n);rel(c,f_next3,c->n);
  {const unsigned char inc[]={0x49,0xFF,0xC6};
   seq(c,inc,sizeof(inc));}
  jmp(c,frac_loop);
  rel(c,frac_done1,c->n);rel(c,frac_done2,c->n);
  seq(c,digits_check,sizeof(digits_check));
  n86_jcc(c,0x84,&err); /* no fraction digits */
  rel(c,exp_check1,c->n);rel(c,exp_check2,c->n);
  seq(c,vbound,sizeof(vbound));
  size_t finish1=jcc(c,0x83);
  n86_load_byte(c);
  n86_cmp_al(c,'e');size_t is_exp=jcc(c,0x84);
  n86_cmp_al(c,'E');size_t finish2=jcc(c,0x85);
  rel(c,is_exp,c->n);
  {const unsigned char inc[]={0x49,0xFF,0xC6};
   seq(c,inc,sizeof(inc));}
  {const unsigned char zero[]={0x45,0x31,0xC9};
   seq(c,zero,sizeof(zero));} /* xor r9d,r9d (exp sign) */
  seq(c,vbound,sizeof(vbound));
  size_t exp_digits_pre=jcc(c,0x83);
  {const unsigned char cmpb[]={0x43,0x80,0x7C,0x35,0x08,'-'};
   seq(c,cmpb,sizeof(cmpb));}
  size_t exp_eneg=jcc(c,0x84);
  {const unsigned char cmpb[]={0x43,0x80,0x7C,0x35,0x08,'+'};
   seq(c,cmpb,sizeof(cmpb));}
  size_t exp_digits_pre2=jcc(c,0x85);
  {const unsigned char inc[]={0x49,0xFF,0xC6};
   seq(c,inc,sizeof(inc));}
  emit8(c,0xE9);size_t exp_digits_pre3=c->n;u32(c,0);
  rel(c,exp_eneg,c->n);
  const unsigned char set_eneg[]={
   0x41,0xB9,1,0,0,0,0x49,0xFF,0xC6
  };seq(c,set_eneg,sizeof(set_eneg));
  rel(c,exp_digits_pre,c->n);rel(c,exp_digits_pre2,c->n);
  rel(c,exp_digits_pre3,c->n);
  const unsigned char exp_init[]={
   0x45,0x31,0xD2,      /* xor r10d,r10d */
   0x31,0xD2            /* xor edx,edx */
  };seq(c,exp_init,sizeof(exp_init));
  const size_t exp_loop=c->n;
  seq(c,vbound,sizeof(vbound));
  size_t exp_done1=jcc(c,0x83);
  n86_load_byte(c);
  seq(c,digit,sizeof(digit));
  size_t exp_done2=jcc(c,0x87);
  const unsigned char e_cap[]={0x49,0x81,0xFA};
  seq(c,e_cap,sizeof(e_cap));u32(c,10000); /* cmp r10,10000 */
  size_t e_skip=jcc(c,0x83); /* jae: capped accumulation */
  const unsigned char e_acc[]={
   0x4D,0x6B,0xD2,0x0A, /* imul r10,r10,10 */
   0x49,0x01,0xC2       /* add r10,rax */
  };seq(c,e_acc,sizeof(e_acc));
  rel(c,e_skip,c->n);
  seq(c,inc_digits,sizeof(inc_digits));
  {const unsigned char inc[]={0x49,0xFF,0xC6};
   seq(c,inc,sizeof(inc));}
  jmp(c,exp_loop);
  rel(c,exp_done1,c->n);rel(c,exp_done2,c->n);
  seq(c,digits_check,sizeof(digits_check));
  n86_jcc(c,0x84,&err); /* no exponent digits */
  const unsigned char eneg_test[]={0x45,0x85,0xC9};
  seq(c,eneg_test,sizeof(eneg_test));
  size_t exp_sub=jcc(c,0x85);
  const unsigned char exp_add[]={0x4C,0x01,0xD1};
  seq(c,exp_add,sizeof(exp_add)); /* add rcx,r10 */
  emit8(c,0xE9);size_t finish3=c->n;u32(c,0);
  rel(c,exp_sub,c->n);
  const unsigned char exp_sub_op[]={0x4C,0x29,0xD1};
  seq(c,exp_sub_op,sizeof(exp_sub_op)); /* sub rcx,r10 */
  rel(c,finish1,c->n);rel(c,finish2,c->n);rel(c,finish3,c->n);
  seq(c,value_bits,sizeof(value_bits));
  size_t nonzero=jcc(c,0x85);
  {const unsigned char zero[]={0x31,0xC0};
   seq(c,zero,sizeof(zero));} /* +0, even for -0 */
  n86_mov_slot_rax(c,N86_COMPLETED);
  n86_jmp(c,&to_after);
  rel(c,nonzero,c->n);
  const unsigned char exp308[]={0x48,0x81,0xF9};
  seq(c,exp308,sizeof(exp308));u32(c,308); /* cmp rcx,308 */
  n86_jcc(c,0x8F,&err); /* jg overflow */
  const size_t scale_up=c->n;
  const unsigned char step_test[]={0x48,0x85,0xC9};
  seq(c,step_test,sizeof(step_test)); /* test rcx,rcx */
  size_t scale_down_pre=jcc(c,0x8E); /* jle */
  movimm(c,(int64_t)UINT64_C(0x7FB9999999999999));
  /* 1.7976931348623157e307, the std parser overflow guard */
  const unsigned char guard[]={
   0x66,0x48,0x0F,0x6E,0xC8, /* movq xmm1,rax */
   0x66,0x0F,0x2F,0xC1      /* comisd xmm0,xmm1 */
  };seq(c,guard,sizeof(guard));
  n86_jcc(c,0x87,&err); /* ja: would overflow */
  movimm(c,(int64_t)UINT64_C(0x4024000000000000));
  const unsigned char mul10[]={
   0x66,0x48,0x0F,0x6E,0xC8,
   0xF2,0x0F,0x59,0xC1,      /* mulsd xmm0,xmm1 */
   0x48,0xFF,0xC9            /* dec rcx */
  };seq(c,mul10,sizeof(mul10));
  jmp(c,scale_up);
  rel(c,scale_down_pre,c->n);
  const size_t scale_down=c->n;
  seq(c,step_test,sizeof(step_test));
  size_t sign_pre=jcc(c,0x8D); /* jge */
  movimm(c,(int64_t)UINT64_C(0x4024000000000000));
  const unsigned char div10[]={
   0x66,0x48,0x0F,0x6E,0xC8,
   0xF2,0x0F,0x5E,0xC1,      /* divsd xmm0,xmm1 */
   0x48,0xFF,0xC1,           /* inc rcx */
   0x66,0x48,0x0F,0x7E,0xC0, /* movq rax,xmm0 */
   0x48,0x85,0xC0            /* test rax,rax */
  };seq(c,div10,sizeof(div10));
  size_t sign_pre2=jcc(c,0x84); /* underflowed to 0 */
  jmp(c,scale_down);
  rel(c,sign_pre,c->n);rel(c,sign_pre2,c->n);
  const unsigned char bits[]={0x66,0x48,0x0F,0x7E,0xC0};
  seq(c,bits,sizeof(bits)); /* movq rax,xmm0 */
  const unsigned char neg_test[]={0x45,0x85,0xC0};
  seq(c,neg_test,sizeof(neg_test)); /* test r8d,r8d */
  size_t store_num=jcc(c,0x84);
  {const unsigned char sign_imm[]={0x48,0xB9};
   seq(c,sign_imm,sizeof(sign_imm));u64(c,UINT64_C(0x8000000000000000));}
  /* mov rcx,sign bit (movimm would clobber the value in rax) */
  const unsigned char or_sign[]={0x48,0x09,0xC8};
  seq(c,or_sign,sizeof(or_sign)); /* or rax,rcx */
  rel(c,store_num,c->n);
  n86_mov_slot_rax(c,N86_COMPLETED);
  n86_jmp(c,&to_after);
 }

 /* ---- key state ---- */
 const size_t key_state=c->n;
 n86_resolve(c,&to_key,key_state);
 n86_skip_ws(c);
 seq(c,vbound,sizeof(vbound));
 n86_jcc(c,0x83,&err);
 {const unsigned char cmpb[]={0x43,0x80,0x7C,0x35,0x08,'"'};
  seq(c,cmpb,sizeof(cmpb));}
 n86_jcc(c,0x85,&err);
 n86_mov_slot_imm(c,N86_STR_RETURN,1);
 {const unsigned char set_start[]={0x4D,0x89,0xB7};
  seq(c,set_start,sizeof(set_start));u32(c,N86_STR_START);}
 n86_jmp(c,&to_string);
 const size_t key_return=c->n;
 n86_resolve(c,&to_key_return,key_return);
 n86_entry_ptr(c,1);
 n86_mov_rax_slot(c,N86_COMPLETED);
 {const unsigned char store_key[]={0x49,0x89,0x42,0x08};
  seq(c,store_key,sizeof(store_key));} /* mov [r10+8],rax */
 n86_skip_ws(c);
 seq(c,vbound,sizeof(vbound));
 n86_jcc(c,0x83,&err);
 {const unsigned char cmpb[]={0x43,0x80,0x7C,0x35,0x08,':'};
  seq(c,cmpb,sizeof(cmpb));}
 n86_jcc(c,0x85,&err);
 {const unsigned char inc[]={0x49,0xFF,0xC6};
  seq(c,inc,sizeof(inc));}
 n86_jmp(c,&to_value);

 /* ---- after value: attach to parent, separator, close ---- */
 const size_t after_state=c->n;
 n86_resolve(c,&to_after,after_state);
 n86_cmp_slot_imm8(c,N86_DEPTH,0);
 size_t root=jcc(c,0x84);
 n86_entry_ptr(c,1);
 {const unsigned char kind[]={0x49,0x83,0x7A,0x10,0x00};
  seq(c,kind,sizeof(kind));} /* cmp qword [r10+16],0 */
 size_t map_attach=jcc(c,0x85);
 {const unsigned char push_cont[]={0x41,0xFF,0x32};
  seq(c,push_cont,sizeof(push_cont));} /* push qword [r10] */
 n86_push_slot(c,N86_COMPLETED);
 n45_list_push(c);
 emit8(c,0x58); /* discard returned list */
 emit8(c,0xE9);size_t sep1=c->n;u32(c,0);
 rel(c,map_attach,c->n);
 {const unsigned char push_cont[]={0x41,0xFF,0x32};
  seq(c,push_cont,sizeof(push_cont));}
 {const unsigned char push_key[]={0x41,0xFF,0x72,0x08};
  seq(c,push_key,sizeof(push_key));} /* push qword [r10+8] */
 n86_push_slot(c,N86_COMPLETED);
 n46_map_set(c);
 emit8(c,0x58);
 rel(c,sep1,c->n);
 n86_skip_ws(c);
 seq(c,vbound,sizeof(vbound));
 n86_jcc(c,0x83,&err);
 n86_load_byte(c);
 n86_cmp_al(c,',');size_t comma=jcc(c,0x84);
 n86_cmp_al(c,']');size_t close_list=jcc(c,0x84);
 n86_cmp_al(c,'}');size_t close_map=jcc(c,0x84);
 n86_err(c,1,&err);
 rel(c,comma,c->n);
 {const unsigned char inc[]={0x49,0xFF,0xC6};
  seq(c,inc,sizeof(inc));}
 n86_entry_ptr(c,1);
 {const unsigned char kind[]={0x49,0x83,0x7A,0x10,0x00};
  seq(c,kind,sizeof(kind));}
 size_t comma_map=jcc(c,0x85);
 n86_jmp(c,&to_value);
 rel(c,comma_map,c->n);
 n86_jmp(c,&to_key);
 rel(c,close_list,c->n);
 n86_entry_ptr(c,1);
 {const unsigned char kind[]={0x49,0x83,0x7A,0x10,0x00};
  seq(c,kind,sizeof(kind));}
 n86_jcc(c,0x85,&err); /* ']' closing a map */
 emit8(c,0xE9);size_t close_common=c->n;u32(c,0);
 rel(c,close_map,c->n);
 n86_entry_ptr(c,1);
 {const unsigned char kind[]={0x49,0x83,0x7A,0x10,0x00};
  seq(c,kind,sizeof(kind));}
 n86_jcc(c,0x84,&err); /* '}' closing a list */
 rel(c,close_common,c->n);
 {const unsigned char inc[]={0x49,0xFF,0xC6};
  seq(c,inc,sizeof(inc));}
 n86_entry_ptr(c,1);
 {const unsigned char load[]={0x49,0x8B,0x02};
  seq(c,load,sizeof(load));}
 n86_mov_slot_rax(c,N86_COMPLETED);
 n86_dec_slot(c,N86_DEPTH);
 n86_jmp(c,&to_after);

 /* ---- root done / success ---- */
 rel(c,root,c->n);
 n86_skip_ws(c);
 seq(c,vbound,sizeof(vbound)); /* cmp r14,[r13] */
 n86_jcc(c,0x85,&err); /* trailing garbage */
 n86_mov_rax_slot(c,N86_COMPLETED);
 {const unsigned char add[]={0x48,0x81,0xC4};
  seq(c,add,sizeof(add));u32(c,N86_FRAME);}
 {const unsigned char pop[]={0x41,0x5F,0x41,0x5E,0x41,0x5D};
  seq(c,pop,sizeof(pop));}
 emit8(c,0x50); /* push payload */
 n65_emit_map_result(c,m,1);
 emit8(c,0xE9);size_t done=c->n;u32(c,0);

 /* ---- error result ---- */
 const size_t error_block=c->n;
 n86_resolve(c,&err,error_block);
 n86_mov_rax_slot(c,N86_ERROR);
 {const unsigned char add[]={0x48,0x81,0xC4};
  seq(c,add,sizeof(add));u32(c,N86_FRAME);}
 {const unsigned char pop[]={0x41,0x5F,0x41,0x5E,0x41,0x5D};
  seq(c,pop,sizeof(pop));}
 {const unsigned char cmp2[]={0x48,0x83,0xF8,0x02};
  seq(c,cmp2,sizeof(cmp2));}
 size_t is_deep=jcc(c,0x84);
 {const unsigned char cmp3[]={0x48,0x83,0xF8,0x03};
  seq(c,cmp3,sizeof(cmp3));}
 size_t is_unsup=jcc(c,0x84);
 n65_error_payload(c,m,N65_INVALID_JSON);
 emit8(c,0xE9);size_t err_result1=c->n;u32(c,0);
 rel(c,is_deep,c->n);
 n65_error_payload(c,m,N65_TOO_DEEP);
 emit8(c,0xE9);size_t err_result2=c->n;u32(c,0);
 rel(c,is_unsup,c->n);
 n65_error_payload(c,m,N65_UNSUPPORTED_BYTE);
 rel(c,err_result1,c->n);rel(c,err_result2,c->n);
 n65_emit_map_result(c,m,0);
 rel(c,done,c->n);
 /* Backward jumps added after their label was first resolved
  * (array/key/comma/close paths) are patched here. */
 n86_resolve(c,&to_value,value_state);
 n86_resolve(c,&to_key,key_state);
 n86_resolve(c,&to_after,after_state);
 n86_resolve(c,&to_string,string_block);
 n86_resolve(c,&to_key_return,key_return);
}
#endif
