/* N3TIR66: exact strict General try_parse_int(s) native PE64,
 * plus debolezze leva 2 __parse_int_or(s, fallback) behind
 * std/idiom parse_int_or (internal primitive, no new public
 * builtin): exactly try_parse_int(s), else
 * try_parse_int(trim(s)), else the fallback value unchanged --
 * trimming first is equivalent here because whitespace is only
 * ever stripped at the ends. No result map is allocated.
 * Works on length-prefixed managed string bytes, NOT NUL-terminated C text.
 * Accepts optional leading '+'/'-', then 1+ ASCII digits, no whitespace.
 * Bounds ±9007199254740991 (IEEE754 exact safe integer); emits -0
 * for negative zero. Expected errors return the N3TIR65 map shape.
 */
#ifndef NOD3_IR66_TRY_PARSE_INT_H
#define NOD3_IR66_TRY_PARSE_INT_H
static void n66_emit_try_parse_int(Compiler*c,const N3IR31Module*m){
 emit8(c,0x58);n43_untag_string(c); /* raw Text* */
 const unsigned char setup[]={
  0x48,0x8B,0x08,            /* mov rcx,[rax] remaining length */
  0x48,0x8D,0x50,0x08,       /* lea rdx,[rax+8] bytes */
  0x45,0x31,0xC0,            /* xor r8d,r8d sign */
  0x4D,0x31,0xDB,            /* xor r11,r11 accumulation */
  0x48,0x85,0xC9             /* test rcx,rcx */
 };seq(c,setup,sizeof(setup));
 size_t empty=jcc(c,0x84);
 const unsigned char sign[]={
  0x44,0x0F,0xB6,0x12,       /* movzx r10d,byte [rdx] */
  0x41,0x80,0xFA,0x2D      /* cmp r10b,'-' */
 };seq(c,sign,sizeof(sign));
 size_t negative=jcc(c,0x84);
 const unsigned char plus[]={0x41,0x80,0xFA,0x2B};
 seq(c,plus,sizeof(plus));
 size_t positive=jcc(c,0x84);
 size_t no_sign=0;n65_jump(c,&no_sign);
 rel(c,negative,c->n);
 const unsigned char setneg[]={0x41,0xB8,0x01,0,0,0};
 seq(c,setneg,sizeof(setneg));
 rel(c,positive,c->n);
 const unsigned char consume[]={
  0x48,0xFF,0xC2,          /* inc rdx */
  0x48,0xFF,0xC9,          /* dec rcx */
  0x48,0x85,0xC9          /* test rcx,rcx */
 };seq(c,consume,sizeof(consume));
 size_t just_sign=jcc(c,0x84);
 rel(c,no_sign,c->n);
 const size_t loop=c->n;
 const unsigned char digit[]={
  0x44,0x0F,0xB6,0x12, /* movzx r10d,byte [rdx] */
  0x41,0x83,0xEA,0x30, /* sub r10d,'0' */
  0x41,0x83,0xFA,0x09 /* cmp r10d,9 */
 };seq(c,digit,sizeof(digit));
 size_t bad_digit=jcc(c,0x87);
 movimm(c,INT64_C(900719925474099));
 const unsigned char capacity[]={
  0x49,0x39,0xC3      /* cmp r11,rax */
 };seq(c,capacity,sizeof(capacity));
 size_t over=jcc(c,0x87);
 size_t below=jcc(c,0x82);
 const unsigned char last[]={0x41,0x83,0xFA,0x01}; /* cmp r10d,1 */
 seq(c,last,sizeof(last));
 size_t over_last=jcc(c,0x87);
 rel(c,below,c->n);
 const unsigned char step[]={
  0x4D,0x6B,0xDB,0x0A, /* imul r11,r11,10 */
  0x4D,0x01,0xD3,      /* add r11,r10 */
  0x48,0xFF,0xC2,      /* inc rdx */
  0x48,0xFF,0xC9       /* dec rcx */
 };seq(c,step,sizeof(step));
 size_t more=jcc(c,0x85);rel(c,more,loop);
 const unsigned char output[]={
  0x4C,0x89,0xD8,              /* mov rax,r11 */
  0xF2,0x48,0x0F,0x2A,0xC0,  /* cvtsi2sd xmm0,rax */
  0x66,0x48,0x0F,0x7E,0xC0,  /* movq rax,xmm0 */
  0x45,0x85,0xC0             /* test r8d,r8d */
 };seq(c,output,sizeof(output));
 size_t sign_done=jcc(c,0x84);
 n43_or_tag(c,UINT64_C(0x8000000000000000));
 rel(c,sign_done,c->n);
 emit8(c,0x50);
 size_t success=0;n65_jump(c,&success);
 const size_t invalid=c->n;
 rel(c,empty,invalid);rel(c,just_sign,invalid);rel(c,bad_digit,invalid);
 n65_error_payload(c,m,N65_INVALID_INTEGER);
 size_t invalid_jump=0;n65_jump(c,&invalid_jump);
 const size_t overflow=c->n;
 rel(c,over,overflow);rel(c,over_last,overflow);
 n65_error_payload(c,m,N65_OUT_OF_RANGE);
 size_t over_jump=0;n65_jump(c,&over_jump);
 rel(c,invalid_jump,c->n);rel(c,over_jump,c->n);
 n65_emit_map_result(c,m,0);
 size_t done=0;n65_jump(c,&done);
 rel(c,success,c->n);
 n65_emit_map_result(c,m,1);
 rel(c,done,c->n);
}

static void n66_emit_parse_int_or(Compiler*c){
 /* Stack: [s, fallback]. R8=fallback (returned unchanged on any
  * malformed/overflow input), R9=raw string, R10=pos, R11=end,
  * RCX=accumulation, EDX=sign (RSI/RDI are
  * preserved registers in this ABI, so they stay untouched). No calls, no allocation. */
 const unsigned char pop_fb[]={0x41,0x58}; /* pop r8 */
 seq(c,pop_fb,sizeof(pop_fb));
 emit8(c,0x58);n43_untag_string(c); /* raw Text* in RAX */
 const unsigned char setup[]={
  0x49,0x89,0xC1,       /* mov r9,rax */
  0x4D,0x31,0xD2,       /* xor r10,r10 pos=0 */
  0x4D,0x8B,0x19        /* mov r11,[r9] end=len */
 };
 seq(c,setup,sizeof(setup));
 /* Trim leading space/tab/LF/CR. */
 const size_t trim_lo=c->n;
 const unsigned char lo_bound[]={0x4D,0x3B,0xD3}; /* cmp r10,r11 */
 seq(c,lo_bound,sizeof(lo_bound));
 size_t lo_done=jcc(c,0x83); /* jae */
 const unsigned char lo_byte[]={0x43,0x0F,0xB6,0x44,0x11,0x08};
 seq(c,lo_byte,sizeof(lo_byte));
 /* movzx eax,byte [r9+r10+8]; REX X+B, reg field eax, so the
  * R8 fallback is preserved. */
 size_t lo_ws[4];
 const unsigned char ws[4]={' ',9,10,13};
 for(int i=0;i<4;i++){
  emit8(c,0x3C);emit8(c,ws[i]); /* cmp al,ws */
  lo_ws[i]=jcc(c,0x84);
 }
 emit8(c,0xE9);size_t lo_out=c->n;u32(c,0);
 for(int i=0;i<4;i++)rel(c,lo_ws[i],c->n);
 const unsigned char inc_pos[]={0x49,0xFF,0xC2}; /* inc r10 */
 seq(c,inc_pos,sizeof(inc_pos));
 jmp(c,trim_lo);
 rel(c,lo_done,c->n);rel(c,lo_out,c->n);
 /* Trim trailing space/tab/LF/CR. */
 const size_t trim_hi=c->n;
 seq(c,lo_bound,sizeof(lo_bound)); /* cmp r10,r11 */
 size_t hi_done=jcc(c,0x83);
 const unsigned char hi_byte[]={
  0x43,0x0F,0xB6,0x44,0x19,0x07 /* movzx eax,byte [r9+r11+7] */
 };
 seq(c,hi_byte,sizeof(hi_byte));
 size_t hi_ws[4];
 for(int i=0;i<4;i++){
  emit8(c,0x3C);emit8(c,ws[i]);
  hi_ws[i]=jcc(c,0x84);
 }
 emit8(c,0xE9);size_t hi_out=c->n;u32(c,0);
 for(int i=0;i<4;i++)rel(c,hi_ws[i],c->n);
 const unsigned char dec_end[]={0x49,0xFF,0xCB}; /* dec r11 */
 seq(c,dec_end,sizeof(dec_end));
 jmp(c,trim_hi);
 rel(c,hi_done,c->n);rel(c,hi_out,c->n);
 /* Sign. */
 const unsigned char init[]={
  0x48,0x31,0xC9,       /* xor rcx,rcx accumulation */
  0x31,0xD2             /* xor edx,edx sign */
 };
 seq(c,init,sizeof(init));
 seq(c,lo_bound,sizeof(lo_bound)); /* cmp r10,r11 */
 size_t empty=jcc(c,0x83); /* jae fallback */
 seq(c,lo_byte,sizeof(lo_byte)); /* movzx eax,byte [r9+r10+8] */
 const unsigned char cmp_minus[]={0x3C,0x2D}; /* cmp al,'-' */
 seq(c,cmp_minus,sizeof(cmp_minus));
 size_t negative=jcc(c,0x84);
 const unsigned char cmp_plus[]={0x3C,0x2B}; /* cmp al,'+' */
 seq(c,cmp_plus,sizeof(cmp_plus));
 size_t positive=jcc(c,0x84);
 emit8(c,0xE9);size_t no_sign=c->n;u32(c,0);
 rel(c,negative,c->n);
 const unsigned char set_sign[]={0xBA,1,0,0,0};
 seq(c,set_sign,sizeof(set_sign)); /* mov edx,1 */
 rel(c,positive,c->n);
 seq(c,inc_pos,sizeof(inc_pos)); /* inc r10 */
 seq(c,lo_bound,sizeof(lo_bound));
 size_t just_sign=jcc(c,0x83); /* jae fallback */
 rel(c,no_sign,c->n);
 /* Digits with the try_parse_int magnitude bound. */
 const size_t loop=c->n;
 seq(c,lo_byte,sizeof(lo_byte));
 const unsigned char digit[]={
  0x83,0xE8,0x30,       /* sub eax,'0' */
  0x83,0xF8,0x09        /* cmp eax,9 */
 };
 seq(c,digit,sizeof(digit));
 size_t bad_digit=jcc(c,0x87); /* ja fallback */
 movimm(c,INT64_C(900719925474099));
 const unsigned char capacity[]={0x48,0x39,0xC1}; /* cmp rcx,rax */
 seq(c,capacity,sizeof(capacity));
 size_t over=jcc(c,0x87); /* ja fallback */
 size_t below=jcc(c,0x82); /* jb accumulate */
 /* At the bound prefix: the digit (still in the byte at pos,
  * reloaded because RAX held the bound) must be <= 1. */
 seq(c,lo_byte,sizeof(lo_byte));
 seq(c,digit,sizeof(digit));
 const unsigned char last[]={0x83,0xF8,0x01}; /* cmp eax,1 */
 seq(c,last,sizeof(last));
 size_t over_last=jcc(c,0x87);
 rel(c,below,c->n);
 seq(c,lo_byte,sizeof(lo_byte));
 seq(c,digit,sizeof(digit));
 const unsigned char step[]={
  0x48,0x6B,0xC9,0x0A,  /* imul rcx,rcx,10 */
  0x48,0x01,0xC1,       /* add rcx,rax */
  0x49,0xFF,0xC2        /* inc r10 */
 };
 seq(c,step,sizeof(step));
 seq(c,lo_bound,sizeof(lo_bound)); /* cmp r10,r11 */
 size_t more=jcc(c,0x82);rel(c,more,loop); /* jb loop */
 const unsigned char output[]={
  0x48,0x89,0xC8,              /* mov rax,rcx */
  0xF2,0x48,0x0F,0x2A,0xC0,  /* cvtsi2sd xmm0,rax */
  0x66,0x48,0x0F,0x7E,0xC0,  /* movq rax,xmm0 */
  0x85,0xD2                   /* test edx,edx */
 };
 seq(c,output,sizeof(output));
 size_t sign_done=jcc(c,0x84);
 n43_or_tag(c,UINT64_C(0x8000000000000000)); /* -0 preserved */
 rel(c,sign_done,c->n);
 emit8(c,0x50);
 emit8(c,0xE9);size_t done=c->n;u32(c,0);
 const size_t fallback=c->n;
 rel(c,empty,fallback);rel(c,just_sign,fallback);
 rel(c,bad_digit,fallback);rel(c,over,fallback);
 rel(c,over_last,fallback);
 const unsigned char fb[]={0x4C,0x89,0xC0}; /* mov rax,r8 */
 seq(c,fb,sizeof(fb));
 emit8(c,0x50);
 rel(c,done,c->n);
}
#endif
