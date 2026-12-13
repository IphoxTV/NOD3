/* Debolezze leva 2: native JSON writer for PE64 IR79, behind std
 * to_json (internal primitive __json_write, no new public
 * builtin). Iterative two-pass traversal with an explicit
 * container stack in a reserved frame, so no new unwind frame is
 * needed: pass 0 validates and measures, pass 1 fills one exact
 * managed string. Semantics are exactly the former std/json.n3
 * interpreted writer (see the General runtime n3g_json_write for
 * the shared specification): compact JSON, insertion-order map
 * keys, numbers via the exact %.15g formatter blob, strings
 * escape quote/backslash/tab/LF/CR and pass supported bytes raw
 * (printable ASCII, 128..191, 194..244), other bytes are
 * "unsupported_byte", fn/record values are "unsupported_value",
 * value depth > 64 (root 0, cycles included) is "too_deep",
 * checked before the value kind and after the containing map key
 * was escaped, as the std recursion ordered it. The result
 * string is capped at the 4 MiB native text capacity, the same
 * bound the former parts-list join() enforced; a measuring pass
 * visiting more than 8,000,000 values (a shared-structure DAG
 * whose expansion cannot fit that capacity, since every value
 * emits at least one byte) fails closed with the runtime error
 * instead of traversing exponentially -- the former writer hit
 * its 1,000,000-entry parts-list cap in the same territory.
 * Only allocations are the result string and map, through the
 * tracked allocator, so the managed/agent budgets fail closed as
 * usual; no GC safepoint runs inside. R15=frame base survives
 * the formatter/allocator calls (nonvolatile, like R13/R14 in
 * the JSON parser); all traversal state lives in the frame. */
#ifndef NOD3_IR89_NATIVE_JSON_WRITE_H
#define NOD3_IR89_NATIVE_JSON_WRITE_H
#define N89_DEPTH 0x00
#define N89_ERROR 0x08
#define N89_PASS 0x10
#define N89_POS 0x18
#define N89_OUT 0x20
#define N89_CURRENT 0x28
#define N89_ROOT 0x30
#define N89_NODES 0x38
#define N89_FMTBUF 0x40 /* 64 bytes, formatter capacity */
#define N89_FMTLEN 0x80
#define N89_KEY 0x88
#define N89_STACK_BASE 0x90
#define N89_ENTRY 48
#define N89_FRAME 0xcc0 /* header + 65 container entries * 48 */
typedef struct { size_t at[64]; int n; } N89Patches;
static void n89_jmp(Compiler*c,N89Patches*p){
 emit8(c,0xE9);p->at[p->n++]=c->n;u32(c,0);
}
static void n89_jcc(Compiler*c,unsigned cc,N89Patches*p){
 p->at[p->n++]=jcc(c,cc);
}
static void n89_resolve(Compiler*c,N89Patches*p,size_t target){
 for(int i=0;i<p->n;i++)rel(c,p->at[i],target);
 p->n=0;
}
static void n89_mov_slot_imm(Compiler*c,uint32_t disp,uint32_t v){
 const unsigned char op[]={0x49,0xC7,0x87}; /* mov [r15+d],imm32 */
 seq(c,op,sizeof(op));u32(c,disp);u32(c,v);
}
static void n89_mov_rax_slot(Compiler*c,uint32_t disp){
 const unsigned char op[]={0x49,0x8B,0x87}; /* mov rax,[r15+d] */
 seq(c,op,sizeof(op));u32(c,disp);
}
static void n89_mov_slot_rax(Compiler*c,uint32_t disp){
 const unsigned char op[]={0x49,0x89,0x87}; /* mov [r15+d],rax */
 seq(c,op,sizeof(op));u32(c,disp);
}
static void n89_cmp_slot_imm8(Compiler*c,uint32_t disp,unsigned v){
 const unsigned char op[]={0x49,0x83,0xBF}; /* cmp qword [r15+d],v */
 seq(c,op,sizeof(op));u32(c,disp);emit8(c,v);
}
static void n89_inc_slot(Compiler*c,uint32_t disp){
 const unsigned char op[]={0x49,0xFF,0x87}; /* inc qword [r15+d] */
 seq(c,op,sizeof(op));u32(c,disp);
}
static void n89_dec_slot(Compiler*c,uint32_t disp){
 const unsigned char op[]={0x49,0xFF,0x8F}; /* dec qword [r15+d] */
 seq(c,op,sizeof(op));u32(c,disp);
}
static void n89_err(Compiler*c,int code,N89Patches*err){
 n89_mov_slot_imm(c,N89_ERROR,(uint32_t)code);
 n89_jmp(c,err);
}
/* Emit a short literal (1..5 bytes). Clobbers RAX,RCX only, so a
 * container entry pointer in R10 survives a comma/bracket emit. */
static void n89_emit_imm(Compiler*c,const char*s,int len){
 n89_cmp_slot_imm8(c,N89_PASS,0);
 size_t write=jcc(c,0x85); /* jne write pass */
 const unsigned char add[]={0x49,0x83,0x87}; /* add [r15+pos],len */
 seq(c,add,sizeof(add));u32(c,N89_POS);emit8(c,(unsigned)len);
 emit8(c,0xE9);size_t done=c->n;u32(c,0);
 rel(c,write,c->n);
 n89_mov_rax_slot(c,N89_OUT);
 const unsigned char pos[]={0x49,0x8B,0x8F}; /* mov rcx,[r15+pos] */
 seq(c,pos,sizeof(pos));u32(c,N89_POS);
 for(int i=0;i<len;i++){
  const unsigned char store[]={0xC6,0x44,0x08}; /* mov byte [rax+rcx+d],imm */
  seq(c,store,sizeof(store));emit8(c,(unsigned)(8+i));
  emit8(c,(unsigned char)s[i]);
 }
 seq(c,add,sizeof(add));u32(c,N89_POS);emit8(c,(unsigned)len);
 rel(c,done,c->n);
}
/* Emit the formatter buffer (length in N89_FMTLEN).
 * Clobbers RAX,RCX,RDX,R8,R9,R10. */
static void n89_emit_fmtbuf(Compiler*c){
 n89_cmp_slot_imm8(c,N89_PASS,0);
 size_t write=jcc(c,0x85);
 const unsigned char add[]={0x49,0x8B,0x87}; /* mov rax,[r15+fmtlen] */
 seq(c,add,sizeof(add));u32(c,N89_FMTLEN);
 const unsigned char addpos[]={0x49,0x01,0x87}; /* add [r15+pos],rax */
 seq(c,addpos,sizeof(addpos));u32(c,N89_POS);
 emit8(c,0xE9);size_t done=c->n;u32(c,0);
 rel(c,write,c->n);
 n89_mov_rax_slot(c,N89_OUT);
 const unsigned char pos[]={0x49,0x8B,0x8F};
 seq(c,pos,sizeof(pos));u32(c,N89_POS);
 const unsigned char lea_dest[]={0x48,0x8D,0x54,0x08,0x08};
 seq(c,lea_dest,sizeof(lea_dest)); /* lea rdx,[rax+rcx+8] */
 const unsigned char lea_src[]={0x4D,0x8D,0x87};
 seq(c,lea_src,sizeof(lea_src));u32(c,N89_FMTBUF); /* lea r8,[r15+buf] */
 const unsigned char load_len[]={0x4D,0x8B,0x8F};
 seq(c,load_len,sizeof(load_len));u32(c,N89_FMTLEN); /* mov r9,[r15+len] */
 const unsigned char test[]={0x4D,0x85,0xC9};
 seq(c,test,sizeof(test));
 size_t empty=jcc(c,0x84);
 const size_t loop=c->n;
 const unsigned char copy[]={
  0x45,0x8A,0x10, /* mov r10b,[r8] */
  0x44,0x88,0x12, /* mov [rdx],r10b */
  0x49,0xFF,0xC0, /* inc r8 */
  0x48,0xFF,0xC2, /* inc rdx */
  0x49,0xFF,0xC9  /* dec r9 */
 };
 seq(c,copy,sizeof(copy));
 size_t more=jcc(c,0x85);rel(c,more,loop);
 rel(c,empty,c->n);
 const unsigned char len2[]={0x49,0x8B,0x87};
 seq(c,len2,sizeof(len2));u32(c,N89_FMTLEN);
 const unsigned char addpos2[]={0x49,0x01,0x87};
 seq(c,addpos2,sizeof(addpos2));u32(c,N89_POS);
 rel(c,done,c->n);
}
/* Emit one quoted, escaped string; RAX=tagged string on entry.
 * Unsupported byte jumps to err with code 3 preset by caller
 * path here. Clobbers RBX,R12,R13,R14 and volatiles; traversal
 * state is in the frame. */
static void n89_emit_escaped(Compiler*c,N89Patches*err){
 n43_untag_string(c); /* raw string in RAX, tag checked */
 const unsigned char setup[]={
  0x48,0x8D,0x58,0x08, /* lea rbx,[rax+8] bytes */
  0x4C,0x8B,0x30,      /* mov r14,[rax] length */
  0x4D,0x31,0xED       /* xor r13,r13 index */
 };
 seq(c,setup,sizeof(setup));
 n89_emit_imm(c,"\"",1);
 const size_t loop=c->n;
 const unsigned char bound[]={0x4D,0x3B,0xEE}; /* cmp r13,r14 */
 seq(c,bound,sizeof(bound));
 size_t done=jcc(c,0x83); /* jae done */
 const unsigned char load[]={0x42,0x0F,0xB6,0x04,0x2B};
 seq(c,load,sizeof(load)); /* movzx eax,byte [rbx+r13] */
 /* Escape set first: quote, backslash, LF, CR, tab. EDX holds
  * the escape letter when one applies. */
 size_t esc_jump[5];
 const unsigned char esc_in[5]={'"','\\','\n','\r','\t'};
 const unsigned char esc_out[5]={'"','\\','n','r','t'};
 for(int i=0;i<5;i++){
  emit8(c,0x3C);emit8(c,esc_in[i]); /* cmp al,byte */
  esc_jump[i]=jcc(c,0x84); /* je escape i */
 }
 /* Plain byte: 32..126, 128..191, 194..244. */
 const unsigned char cmp32[]={0x3C,32};seq(c,cmp32,sizeof(cmp32));
 size_t below32=jcc(c,0x82); /* jb unsupported */
 const unsigned char cmp126[]={0x3C,126};seq(c,cmp126,sizeof(cmp126));
 size_t plain1=jcc(c,0x86); /* jbe plain */
 const unsigned char cmp128[]={0x3C,128};seq(c,cmp128,sizeof(cmp128));
 size_t below128=jcc(c,0x82); /* jb unsupported (127) */
 const unsigned char cmp191[]={0x3C,191};seq(c,cmp191,sizeof(cmp191));
 size_t plain2=jcc(c,0x86);
 const unsigned char cmp194[]={0x3C,194};seq(c,cmp194,sizeof(cmp194));
 size_t below194=jcc(c,0x82); /* jb unsupported (192,193) */
 const unsigned char cmp244[]={0x3C,244};seq(c,cmp244,sizeof(cmp244));
 size_t plain3=jcc(c,0x86);
 /* Unsupported byte. */
 rel(c,below32,c->n);rel(c,below128,c->n);rel(c,below194,c->n);
 n89_err(c,3,err);
 /* Plain byte emit: measure pos+=1, write store al. */
 rel(c,plain1,c->n);rel(c,plain2,c->n);rel(c,plain3,c->n);
 {
  const unsigned char save[]={0x89,0xC2}; /* mov edx,eax */
  seq(c,save,sizeof(save));
  n89_cmp_slot_imm8(c,N89_PASS,0);
  size_t write=jcc(c,0x85);
  const unsigned char add[]={0x49,0x83,0x87};
  seq(c,add,sizeof(add));u32(c,N89_POS);emit8(c,1);
  emit8(c,0xE9);size_t next=c->n;u32(c,0);
  rel(c,write,c->n);
  n89_mov_rax_slot(c,N89_OUT);
  const unsigned char pos[]={0x49,0x8B,0x8F};
  seq(c,pos,sizeof(pos));u32(c,N89_POS);
  const unsigned char store[]={0x88,0x54,0x08,0x08};
  seq(c,store,sizeof(store)); /* mov [rax+rcx+8],dl */
  seq(c,add,sizeof(add));u32(c,N89_POS);emit8(c,1);
  rel(c,next,c->n);
 }
 emit8(c,0xE9);size_t advance1=c->n;u32(c,0);
 /* Escape emit: backslash + letter in EDX. */
 for(int i=0;i<5;i++){
  rel(c,esc_jump[i],c->n);
  const unsigned char set[]={0xBA};seq(c,set,sizeof(set));
  u32(c,esc_out[i]); /* mov edx,letter */
  if(i<4){emit8(c,0xE9);}
  if(i<4)esc_jump[i]=c->n,u32(c,0);
 }
 for(int i=0;i<4;i++)rel(c,esc_jump[i],c->n);
 {
  n89_cmp_slot_imm8(c,N89_PASS,0);
  size_t write=jcc(c,0x85);
  const unsigned char add[]={0x49,0x83,0x87};
  seq(c,add,sizeof(add));u32(c,N89_POS);emit8(c,2);
  emit8(c,0xE9);size_t next=c->n;u32(c,0);
  rel(c,write,c->n);
  n89_mov_rax_slot(c,N89_OUT);
  const unsigned char pos[]={0x49,0x8B,0x8F};
  seq(c,pos,sizeof(pos));u32(c,N89_POS);
  const unsigned char store[]={
   0xC6,0x44,0x08,0x08,0x5C, /* mov byte [rax+rcx+8],'\\' */
   0x88,0x54,0x08,0x09       /* mov [rax+rcx+9],dl */
  };
  seq(c,store,sizeof(store));
  seq(c,add,sizeof(add));u32(c,N89_POS);emit8(c,2);
  rel(c,next,c->n);
 }
 rel(c,advance1,c->n);
 const unsigned char inc[]={0x49,0xFF,0xC5}; /* inc r13 */
 seq(c,inc,sizeof(inc));
 jmp(c,loop);
 rel(c,done,c->n);
 n89_emit_imm(c,"\"",1);
}
/* R10 = container entry at depth (minus_one: the open top). */
static void n89_entry_ptr(Compiler*c,int minus_one){
 n89_mov_rax_slot(c,N89_DEPTH);
 if(minus_one){
  const unsigned char dec[]={0x48,0xFF,0xC8}; /* dec rax */
  seq(c,dec,sizeof(dec));
 }
 const unsigned char imul[]={0x48,0x6B,0xC0,N89_ENTRY};
 seq(c,imul,sizeof(imul)); /* imul rax,rax,48 */
 const unsigned char lea[]={0x4D,0x8D,0x94,0x07};
 seq(c,lea,sizeof(lea));u32(c,N89_STACK_BASE);
 /* lea r10,[r15+rax+N89_STACK_BASE] */
}
static void n89_emit_json_write(Compiler*c,const N3IR31Module*m,
                                size_t*formatter_call){
 N89Patches to_dispatch={0},to_advance={0},err={0};
 emit8(c,0x58); /* input value in RAX */
 const unsigned char pro[]={
  0x41,0x55,0x41,0x56,0x41,0x57 /* push r13,r14,r15 */
 };
 seq(c,pro,sizeof(pro));
 const unsigned char sub[]={0x48,0x81,0xEC};
 seq(c,sub,sizeof(sub));u32(c,N89_FRAME);
 const unsigned char base[]={0x49,0x89,0xE7}; /* mov r15,rsp */
 seq(c,base,sizeof(base));
 n89_mov_slot_rax(c,N89_ROOT);
 n89_mov_slot_rax(c,N89_CURRENT);
 n89_mov_slot_imm(c,N89_DEPTH,0);
 n89_mov_slot_imm(c,N89_ERROR,0);
 n89_mov_slot_imm(c,N89_PASS,0);
 n89_mov_slot_imm(c,N89_POS,0);
 n89_mov_slot_imm(c,N89_OUT,0);
 n89_mov_slot_imm(c,N89_NODES,0);
 n89_jmp(c,&to_dispatch);

 /* ---- value dispatch: current at depth = open containers ---- */
 const size_t dispatch=c->n;
 n89_resolve(c,&to_dispatch,dispatch);
 n89_cmp_slot_imm8(c,N89_PASS,0);
 {
  size_t write_pass=jcc(c,0x85); /* node cap on measure only */
  n89_inc_slot(c,N89_NODES);
  const unsigned char cmp[]={0x49,0x81,0xBF}; /* cmp [r15+nodes],imm */
  seq(c,cmp,sizeof(cmp));u32(c,N89_NODES);u32(c,8000000u);
  failure(c,0x87); /* ja: expansion cannot fit the text cap */
  rel(c,write_pass,c->n);
 }
 n89_cmp_slot_imm8(c,N89_DEPTH,64);
 {
  size_t depth_ok=jcc(c,0x86); /* jbe within depth */
  n89_err(c,2,&err); /* too_deep */
  rel(c,depth_ok,c->n);
 }
 n89_mov_rax_slot(c,N89_CURRENT);
 {
  const unsigned char tag[]={0x49,0x89,0xC2,0x49,0xC1,0xEA,0x30};
  seq(c,tag,sizeof(tag)); /* mov r10,rax; shr r10,48 */
 }
 size_t is_nil,is_bool,is_str,is_list,is_map,is_unsup1,is_unsup2;
 {
  const unsigned char cmp[]={0x41,0x81,0xFA};
  seq(c,cmp,sizeof(cmp));u32(c,0x7ffa);is_nil=jcc(c,0x84);
  seq(c,cmp,sizeof(cmp));u32(c,0x7ff9);is_bool=jcc(c,0x84);
  seq(c,cmp,sizeof(cmp));u32(c,0x7ffb);is_str=jcc(c,0x84);
  seq(c,cmp,sizeof(cmp));u32(c,0x7ffc);is_list=jcc(c,0x84);
  seq(c,cmp,sizeof(cmp));u32(c,0x7ffd);is_map=jcc(c,0x84);
  seq(c,cmp,sizeof(cmp));u32(c,0x7ffe);is_unsup1=jcc(c,0x84);
  seq(c,cmp,sizeof(cmp));u32(c,0x7fff);is_unsup2=jcc(c,0x84);
 }
 /* Number: finite check, exact %.15g into the frame buffer. */
 n89_mov_rax_slot(c,N89_CURRENT);
 n42_finite(c);
 {
  const unsigned char lea_rcx[]={0x49,0x8D,0x8F};
  seq(c,lea_rcx,sizeof(lea_rcx));u32(c,N89_FMTBUF);
  /* lea rcx,[r15+N89_FMTBUF] */
  const unsigned char mov_rdx[]={0x49,0x8B,0x97};
  seq(c,mov_rdx,sizeof(mov_rdx));u32(c,N89_CURRENT);
  /* mov rdx,[r15+current] */
 }
 n35_io_frame_enter(c);
 emit8(c,0xE8);*formatter_call=c->n;u32(c,0); /* exact fmt helper */
 n35_io_frame_leave(c);
 n89_mov_slot_rax(c,N89_FMTLEN);
 n89_emit_fmtbuf(c);
 n89_jmp(c,&to_advance);
 rel(c,is_nil,c->n);
 n89_emit_imm(c,"null",4);
 n89_jmp(c,&to_advance);
 rel(c,is_bool,c->n);
 {
  const unsigned char test[]={0xA8,0x01}; /* test al,1 */
  seq(c,test,sizeof(test));
  size_t is_false=jcc(c,0x84);
  n89_emit_imm(c,"true",4);
  emit8(c,0xE9);size_t bool_done=c->n;u32(c,0);
  rel(c,is_false,c->n);
  n89_emit_imm(c,"false",5);
  rel(c,bool_done,c->n);
 }
 n89_jmp(c,&to_advance);
 rel(c,is_str,c->n);
 n89_mov_rax_slot(c,N89_CURRENT);
 n89_emit_escaped(c,&err);
 n89_jmp(c,&to_advance);
 rel(c,is_unsup1,c->n);rel(c,is_unsup2,c->n);
 n89_err(c,4,&err);
 /* Container open, list (kind 0) then map (kind 1). */
 rel(c,is_list,c->n);
 n89_emit_imm(c,"[",1);
 emit8(c,0xE9);size_t open_list=c->n;u32(c,0);
 rel(c,is_map,c->n);
 n89_emit_imm(c,"{",1);
 {
  /* kind in EDX: map=1 here, list=0 at open_list. */
  const unsigned char set[]={0xBA,1,0,0,0}; /* mov edx,1 */
  seq(c,set,sizeof(set));
  emit8(c,0xE9);size_t open_map=c->n;u32(c,0);
  rel(c,open_list,c->n);
  const unsigned char zero[]={0x31,0xD2}; /* xor edx,edx */
  seq(c,zero,sizeof(zero));
  rel(c,open_map,c->n);
 }
 n89_entry_ptr(c,0);
 {
  /* segment = current untagged; index/count zero; kind=edx;
   * container=current (stack rooting). */
  n89_mov_rax_slot(c,N89_CURRENT);
  const unsigned char store_cont[]={0x49,0x89,0x42,0x20};
  seq(c,store_cont,sizeof(store_cont)); /* mov [r10+32],rax */
  emit8(c,0x49);emit8(c,0xBB);u64(c,N43_LO48); /* mov r11,lo48 */
  const unsigned char mask[]={0x4C,0x21,0xD8}; /* and rax,r11 */
  seq(c,mask,sizeof(mask));
  const unsigned char store_seg[]={0x49,0x89,0x02};
  seq(c,store_seg,sizeof(store_seg)); /* mov [r10],rax */
  const unsigned char zero_idx[]={0x49,0xC7,0x42,0x08,0,0,0,0};
  seq(c,zero_idx,sizeof(zero_idx)); /* mov qword [r10+8],0 */
  const unsigned char store_kind[]={0x49,0x89,0x52,0x10};
  seq(c,store_kind,sizeof(store_kind)); /* mov [r10+16],rdx */
  const unsigned char zero_cnt[]={0x49,0xC7,0x42,0x18,0,0,0,0};
  seq(c,zero_cnt,sizeof(zero_cnt)); /* mov qword [r10+24],0 */
 }
 n89_inc_slot(c,N89_DEPTH);
 n89_jmp(c,&to_advance);

 /* ---- advance: next element of the open top, or close ---- */
 const size_t advance=c->n;
 n89_resolve(c,&to_advance,advance);
 n89_cmp_slot_imm8(c,N89_DEPTH,0);
 size_t pass_done=jcc(c,0x84); /* je done */
 n89_entry_ptr(c,1);
 {
  const unsigned char kind[]={0x49,0x83,0x7A,0x10,0x00};
  seq(c,kind,sizeof(kind)); /* cmp qword [r10+16],0 */
 }
 size_t map_advance=jcc(c,0x85); /* jne map */
 /* List element. */
 {
  const unsigned char seg[]={0x49,0x8B,0x02}; /* mov rax,[r10] */
  seq(c,seg,sizeof(seg));
  const unsigned char idx[]={0x49,0x8B,0x4A,0x08}; /* mov rcx,[r10+8] */
  seq(c,idx,sizeof(idx));
  const unsigned char bound[]={0x48,0x3B,0x08}; /* cmp rcx,[rax] */
  seq(c,bound,sizeof(bound));
 }
 size_t list_next=jcc(c,0x83); /* jae next segment / close */
 {
  const unsigned char count[]={0x49,0x83,0x7A,0x18,0x00};
  seq(c,count,sizeof(count)); /* cmp qword [r10+24],0 */
 }
 size_t list_first=jcc(c,0x84);
 n89_emit_imm(c,",",1); /* preserves R10 */
 rel(c,list_first,c->n);
 {
  const unsigned char inc_cnt[]={0x49,0xFF,0x42,0x18};
  seq(c,inc_cnt,sizeof(inc_cnt)); /* inc qword [r10+24] */
  const unsigned char seg[]={0x49,0x8B,0x02};
  seq(c,seg,sizeof(seg));
  const unsigned char idx[]={0x49,0x8B,0x4A,0x08};
  seq(c,idx,sizeof(idx));
  const unsigned char elem[]={0x48,0x8B,0x44,0xC8,0x10};
  seq(c,elem,sizeof(elem)); /* mov rax,[rax+rcx*8+16] */
  const unsigned char inc_idx[]={0x49,0xFF,0x42,0x08};
  seq(c,inc_idx,sizeof(inc_idx)); /* inc qword [r10+8] */
 }
 n89_mov_slot_rax(c,N89_CURRENT);
 n89_jmp(c,&to_dispatch);
 rel(c,list_next,c->n);
 {
  const unsigned char seg[]={0x49,0x8B,0x02};
  seq(c,seg,sizeof(seg));
  const unsigned char next[]={0x48,0x8B,0x40,0x08};
  seq(c,next,sizeof(next)); /* mov rax,[rax+8] tagged next */
  const unsigned char test[]={0x48,0x85,0xC0};
  seq(c,test,sizeof(test));
 }
 size_t list_close=jcc(c,0x84);
 {
  emit8(c,0x49);emit8(c,0xBB);u64(c,N43_LO48);
  const unsigned char mask[]={0x4C,0x21,0xD8};
  seq(c,mask,sizeof(mask)); /* and rax,r11 */
  const unsigned char store_seg[]={0x49,0x89,0x02};
  seq(c,store_seg,sizeof(store_seg));
  const unsigned char zero_idx[]={0x49,0xC7,0x42,0x08,0,0,0,0};
  seq(c,zero_idx,sizeof(zero_idx));
 }
 n89_jmp(c,&to_advance);
 rel(c,list_close,c->n);
 n89_emit_imm(c,"]",1);
 n89_dec_slot(c,N89_DEPTH);
 n89_jmp(c,&to_advance);
 /* Map entry: comma, escaped key, colon, then value dispatch
  * (key error precedes the value depth check, as std). */
 rel(c,map_advance,c->n);
 {
  const unsigned char seg[]={0x49,0x8B,0x02};
  seq(c,seg,sizeof(seg));
  const unsigned char idx[]={0x49,0x8B,0x4A,0x08};
  seq(c,idx,sizeof(idx));
  const unsigned char bound[]={0x48,0x3B,0x08};
  seq(c,bound,sizeof(bound));
 }
 size_t map_next=jcc(c,0x83);
 {
  const unsigned char count[]={0x49,0x83,0x7A,0x18,0x00};
  seq(c,count,sizeof(count));
 }
 size_t map_first=jcc(c,0x84);
 n89_emit_imm(c,",",1);
 rel(c,map_first,c->n);
 {
  const unsigned char inc_cnt[]={0x49,0xFF,0x42,0x18};
  seq(c,inc_cnt,sizeof(inc_cnt));
  const unsigned char seg[]={0x49,0x8B,0x02};
  seq(c,seg,sizeof(seg)); /* rax=segment */
  const unsigned char idx[]={0x49,0x8B,0x4A,0x08};
  seq(c,idx,sizeof(idx)); /* rcx=index */
  const unsigned char triple[]={
   0x48,0x6B,0xC9,0x18,       /* imul rcx,rcx,24 */
   0x48,0x8D,0x44,0x08,0x10   /* lea rax,[rax+rcx+16] */
  };
  seq(c,triple,sizeof(triple));
  const unsigned char key[]={0x48,0x8B,0x08}; /* mov rcx,[rax] */
  seq(c,key,sizeof(key));
  const unsigned char value[]={0x48,0x8B,0x50,0x08};
  seq(c,value,sizeof(value)); /* mov rdx,[rax+8] */
  const unsigned char inc_idx[]={0x49,0xFF,0x42,0x08};
  seq(c,inc_idx,sizeof(inc_idx));
  const unsigned char store_key[]={0x49,0x89,0x8F};
  seq(c,store_key,sizeof(store_key));u32(c,N89_KEY);
  /* mov [r15+key],rcx */
  const unsigned char store_val[]={0x49,0x89,0x97};
  seq(c,store_val,sizeof(store_val));u32(c,N89_CURRENT);
  /* mov [r15+current],rdx */
 }
 n89_mov_rax_slot(c,N89_KEY);
 n89_emit_escaped(c,&err);
 n89_emit_imm(c,":",1);
 n89_jmp(c,&to_dispatch);
 rel(c,map_next,c->n);
 {
  const unsigned char seg[]={0x49,0x8B,0x02};
  seq(c,seg,sizeof(seg));
  const unsigned char next[]={0x48,0x8B,0x40,0x08};
  seq(c,next,sizeof(next));
  const unsigned char test[]={0x48,0x85,0xC0};
  seq(c,test,sizeof(test));
 }
 size_t map_close=jcc(c,0x84);
 {
  emit8(c,0x49);emit8(c,0xBB);u64(c,N43_LO48);
  const unsigned char mask[]={0x4C,0x21,0xD8};
  seq(c,mask,sizeof(mask));
  const unsigned char store_seg[]={0x49,0x89,0x02};
  seq(c,store_seg,sizeof(store_seg));
  const unsigned char zero_idx[]={0x49,0xC7,0x42,0x08,0,0,0,0};
  seq(c,zero_idx,sizeof(zero_idx));
 }
 n89_jmp(c,&to_advance);
 rel(c,map_close,c->n);
 n89_emit_imm(c,"}",1);
 n89_dec_slot(c,N89_DEPTH);
 n89_jmp(c,&to_advance);

 /* ---- pass done ---- */
 rel(c,pass_done,c->n);
 n89_cmp_slot_imm8(c,N89_PASS,0);
 size_t write_done=jcc(c,0x85); /* jne write pass done */
 {
  const unsigned char cmp[]={0x49,0x81,0xBF}; /* cmp [r15+pos],cap */
  seq(c,cmp,sizeof(cmp));u32(c,N89_POS);u32(c,N43_TEXT_CAPACITY);
  failure(c,0x87); /* ja: former join() text capacity */
  n89_mov_rax_slot(c,N89_POS);
  const unsigned char add8[]={0x48,0x83,0xC0,0x08};
  seq(c,add8,sizeof(add8)); /* add rax,8 */
 }
 n35_io_frame_enter(c);n44_allocate(c);n35_io_frame_leave(c);
 n89_mov_slot_rax(c,N89_OUT);
 {
  const unsigned char pos[]={0x49,0x8B,0x8F};
  seq(c,pos,sizeof(pos));u32(c,N89_POS); /* mov rcx,[r15+pos] */
  const unsigned char store_len[]={0x48,0x89,0x08};
  seq(c,store_len,sizeof(store_len)); /* mov [rax],rcx */
 }
 n89_mov_slot_imm(c,N89_PASS,1);
 n89_mov_slot_imm(c,N89_POS,0);
 n89_mov_slot_imm(c,N89_DEPTH,0);
 n89_mov_rax_slot(c,N89_ROOT);
 n89_mov_slot_rax(c,N89_CURRENT);
 n89_jmp(c,&to_dispatch);
 rel(c,write_done,c->n);
 n89_mov_rax_slot(c,N89_OUT);
 n43_or_tag(c,N43_STR);
 {
  const unsigned char add[]={0x48,0x81,0xC4};
  seq(c,add,sizeof(add));u32(c,N89_FRAME);
  const unsigned char pop[]={0x41,0x5F,0x41,0x5E,0x41,0x5D};
  seq(c,pop,sizeof(pop)); /* pop r15,r14,r13 */
 }
 emit8(c,0x50); /* push payload */
 n65_emit_map_result(c,m,1);
 emit8(c,0xE9);size_t done=c->n;u32(c,0);

 /* ---- error result ---- */
 const size_t error_block=c->n;
 n89_resolve(c,&err,error_block);
 n89_mov_rax_slot(c,N89_ERROR);
 {
  const unsigned char add[]={0x48,0x81,0xC4};
  seq(c,add,sizeof(add));u32(c,N89_FRAME);
  const unsigned char pop[]={0x41,0x5F,0x41,0x5E,0x41,0x5D};
  seq(c,pop,sizeof(pop));
 }
 {
  const unsigned char cmp2[]={0x48,0x83,0xF8,0x02};
  seq(c,cmp2,sizeof(cmp2));
 }
 size_t is_deep=jcc(c,0x84);
 {
  const unsigned char cmp3[]={0x48,0x83,0xF8,0x03};
  seq(c,cmp3,sizeof(cmp3));
 }
 size_t is_unsup_byte=jcc(c,0x84);
 {
  const unsigned char cmp4[]={0x48,0x83,0xF8,0x04};
  seq(c,cmp4,sizeof(cmp4));
 }
 size_t is_unsup_value=jcc(c,0x84);
 rel(c,is_deep,c->n);
 n65_error_payload(c,m,N65_TOO_DEEP);
 emit8(c,0xE9);size_t err_result1=c->n;u32(c,0);
 rel(c,is_unsup_byte,c->n);
 n65_error_payload(c,m,N65_UNSUPPORTED_BYTE);
 emit8(c,0xE9);size_t err_result2=c->n;u32(c,0);
 rel(c,is_unsup_value,c->n);
 n65_error_payload(c,m,N65_UNSUPPORTED_VALUE);
 rel(c,err_result1,c->n);rel(c,err_result2,c->n);
 n65_emit_map_result(c,m,0);
 rel(c,done,c->n);
 n89_resolve(c,&to_dispatch,dispatch);
 n89_resolve(c,&to_advance,advance);
}
#endif
