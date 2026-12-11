/* N3TIR63 — General str(value) for native tagged PE64.
 * Uses the exact rational 15-significant-digit formatter blob for all
 * finite binary64 and the existing managed heap for string results.
 * No C runtime or assembler is needed by the PRODUCED executable.
 * The frozen tagged PE path without str() retains byte-identical output.
 */
#ifndef NOD3_IR63_NATIVE_STR_H
#define NOD3_IR63_NATIVE_STR_H
#include "nod3_ir63_decimal15_blob.h"

static void n63_clone_text(Compiler*c){
 /* Input RAX = raw Text* with [u64 length][bytes].
  * Allocates a distinct owned managed copy, matching General str(str).
  */
 const unsigned char src[]={0x49,0x89,0xC4};seq(c,src,sizeof(src)); /* mov r12,rax */
 const unsigned char length[]={0x49,0x8B,0x04,0x24};seq(c,length,sizeof(length));
 const unsigned char bound[]={0x48,0x3D};seq(c,bound,sizeof(bound));
 u32(c,N36_TEXT_CAPACITY);failure(c,0x87);
 const unsigned char size[]={0x48,0x83,0xC0,0x08};seq(c,size,sizeof(size));
 n35_io_frame_enter(c);n44_allocate(c);n35_io_frame_leave(c);
 const unsigned char save[]={
  0x48,0x89,0xC3,           /* mov rbx,rax dst raw */
  0x49,0x8B,0x0C,0x24,      /* mov rcx,[r12] length */
  0x48,0x89,0x0B,           /* mov [rbx],rcx */
  0x56,0x57,                /* push rsi,rdi */
  0x49,0x8D,0x74,0x24,0x08, /* lea rsi,[r12+8] */
  0x48,0x8D,0x7B,0x08,      /* lea rdi,[rbx+8] */
  0xFC,0xF3,0xA4,           /* cld; rep movsb */
  0x5F,0x5E,                /* pop rdi,rsi */
  0x48,0x89,0xD8           /* mov rax,rbx */
 };seq(c,save,sizeof(save));
 n43_or_tag(c,N43_STR);emit8(c,0x50);
}
static void n63_literal_text(Compiler*c,const char*chars,int len){
 /* Local 8-byte padded literal: no extra static metadata slot. */
 if(len<1||len>8){bad(c,"invalid native str literal size");return;}
 uint64_t bits=0;
 for(int i=0;i<len;i++)bits|=(uint64_t)(unsigned char)chars[i]<<(8*i);
 movimm(c,16); /* header+8 payload, padded to eight bytes */
 n35_io_frame_enter(c);n44_allocate(c);n35_io_frame_leave(c);
 const unsigned char saved[]={0x48,0x89,0xC3};seq(c,saved,sizeof(saved)); /* rbx=raw */
 const unsigned char length[]={0x48,0xC7,0x03};seq(c,length,sizeof(length));
 u32(c,(uint32_t)len);
 movimm(c,(int64_t)bits);
 const unsigned char bytes[]={0x48,0x89,0x43,0x08,0x48,0x89,0xD8};
 seq(c,bytes,sizeof(bytes));
 n43_or_tag(c,N43_STR);emit8(c,0x50);
}
static void n63_record_display(Compiler*c,const N3IR31Module*m){
 /* RAX boxed record -> boxed static <Nominal> string; exact ID guard. */
 n47_raw_record(c);n47_record_id(c);
 size_t done[GP_MAXTYPE]={0};int count=0;
 for(int ri=0;ri<m->record_count;ri++){
  const unsigned char cmp[]={0x41,0x81,0xFA};
  seq(c,cmp,sizeof(cmp));u32(c,(uint32_t)(ri+1));
  size_t skip=jcc(c,0x85);
  const int index=n43_static_id(m,N43_PRIVATE_LITERALS+m->record_count+ri);
  n43_string_literal_ptr(c,index);
  emit8(c,0xE9);done[count++]=c->n;u32(c,0);
  rel(c,skip,c->n);
 }
 n47_fail_runtime(c);
 for(int i=0;i<count;i++)rel(c,done[i],c->n);
}
static size_t n63_tag_branch(Compiler*c,uint32_t tag){
 const unsigned char cmp[]={0x41,0x81,0xFA};
 seq(c,cmp,sizeof(cmp));u32(c,tag);
 return jcc(c,0x84);
}
static void n63_emit_str(Compiler*c,const N3IR31Module*m,size_t*formatter_call){
 /* Consume one stack operand, push one distinct managed string result. */
 emit8(c,0x58); /* RAX=tagged value */
 const unsigned char type[]={0x49,0x89,0xC2,0x49,0xC1,0xEA,0x30};
 seq(c,type,sizeof(type)); /* mov r10,rax; shr r10,48 */
 size_t isstr=n63_tag_branch(c,0x7ffb);
 size_t isbool=n63_tag_branch(c,0x7ff9);
 size_t isnil=n63_tag_branch(c,0x7ffa);
 size_t islist=n63_tag_branch(c,0x7ffc);
 size_t ismap=n63_tag_branch(c,0x7ffd);
 size_t isrecord=n63_tag_branch(c,0x7ffe);
 size_t isfn=n63_tag_branch(c,0x7fff);
 size_t done[8]={0};int count=0;
 /* Numeric path: raw finite double bits, not a tagged NaN payload. */
 n42_finite(c);
 emit8(c,0x50); /* preserve input across heap allocation */
 movimm(c,72); /* raw len header 8 + output capacity 64 */
 n35_io_frame_enter(c);n44_allocate(c);n35_io_frame_leave(c);
 const unsigned char dest[]={
  0x48,0x89,0xC3,    /* mov rbx,rax raw output */
  0x5A,              /* pop rdx = input raw double */
  0x48,0x8D,0x4B,0x08 /* lea rcx,[rbx+8] output */
 };seq(c,dest,sizeof(dest));
 n35_io_frame_enter(c);
 emit8(c,0xE8);*formatter_call=c->n;u32(c,0); /* exact fmt helper */
 n35_io_frame_leave(c);
 const unsigned char result[]={
  0x48,0x89,0x03,  /* mov [rbx],rax: byte length */
  0x48,0x89,0xD8  /* mov rax,rbx */
 };seq(c,result,sizeof(result));
 n43_or_tag(c,N43_STR);emit8(c,0x50);
 emit8(c,0xE9);done[count++]=c->n;u32(c,0);
 rel(c,isstr,c->n);
 n43_untag_string(c);n63_clone_text(c);
 emit8(c,0xE9);done[count++]=c->n;u32(c,0);
 rel(c,isbool,c->n);
 n43_checked_boolean(c);
 const unsigned char truth[]={0xA8,0x01};seq(c,truth,sizeof(truth));
 size_t isfalse=jcc(c,0x84);
 n43_string_literal_ptr(c,n43_static_id(m,N43_TTRUE));
 emit8(c,0xE9);size_t bool_join=c->n;u32(c,0);
 rel(c,isfalse,c->n);
 n43_string_literal_ptr(c,n43_static_id(m,N43_TFALSE));
 rel(c,bool_join,c->n);
 n43_untag_string(c);n63_clone_text(c);
 emit8(c,0xE9);done[count++]=c->n;u32(c,0);
 rel(c,isnil,c->n);
 n43_checked_value(c,N3T_NIL);
 n43_string_literal_ptr(c,n43_static_id(m,N43_TNIL));
 n43_untag_string(c);n63_clone_text(c);
 emit8(c,0xE9);done[count++]=c->n;u32(c,0);
 rel(c,islist,c->n);
 n63_literal_text(c,"<list>",6);
 emit8(c,0xE9);done[count++]=c->n;u32(c,0);
 rel(c,ismap,c->n);
 n63_literal_text(c,"<map>",5);
 emit8(c,0xE9);done[count++]=c->n;u32(c,0);
 rel(c,isrecord,c->n);
 n63_record_display(c,m);
 n43_untag_string(c);n63_clone_text(c);
 emit8(c,0xE9);done[count++]=c->n;u32(c,0);
 rel(c,isfn,c->n);
 n63_literal_text(c,"<fn>",4);
 for(int i=0;i<count;i++)rel(c,done[i],c->n);
}
#endif
