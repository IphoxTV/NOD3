/* N3TIR66: exact strict General try_parse_int(s) native PE64.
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
#endif
