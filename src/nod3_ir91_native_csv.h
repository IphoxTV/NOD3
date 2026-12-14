/* CSV streaming: native one-row parser for PE64 IR79, behind
 * std/csv csv_cursor/csv_next/parse_csv (internal primitive
 * __csv_next, no new public builtin). Semantics are exactly the
 * former std/csv.n3 interpreted parser (see the General runtime
 * n3g_csv_next for the shared specification):
 * __csv_next(s, pos) -> [row, next_pos, 0] | [nil, pos, 1] at
 * end of input | [nil, error_pos, 2] on invalid_csv, parsing one
 * row per call so only that row is materialized. Field strings
 * reuse the slice emitter (same 4 MiB native text capacity and
 * 10,000,000 index bound as the former slice()-based parser;
 * PE64 input text is itself capped at 4 MiB, so the bounds are
 * unreachable past the input) and the segmented list
 * constructor/push (same 1,000,000 entry cap); a quoted field
 * with escaped quotes gets one exact tracked allocation filled
 * by collapsing "" pairs. No GC safepoint runs inside the parse.
 * R13=input raw string, R14=pos, R15=frame base; all three
 * survive the reused emitters (verified against their register
 * use) and are saved/restored around the builtin like split. */
#ifndef NOD3_IR91_NATIVE_CSV_H
#define NOD3_IR91_NATIVE_CSV_H
#define N91_ROW 0x00
#define N91_NEXT 0x08
#define N91_STATUS 0x10
#define N91_J 0x18
#define N91_OUTLEN 0x20
#define N91_DEST 0x28
#define N91_FRAME 0x40
static void n91_mov_slot_rax(Compiler*c,uint32_t disp){
 const unsigned char op[]={0x49,0x89,0x87}; /* mov [r15+d],rax */
 seq(c,op,sizeof(op));u32(c,disp);
}
static void n91_mov_rax_slot(Compiler*c,uint32_t disp){
 const unsigned char op[]={0x49,0x8B,0x87}; /* mov rax,[r15+d] */
 seq(c,op,sizeof(op));u32(c,disp);
}
static void n91_mov_slot_imm(Compiler*c,uint32_t disp,uint32_t v){
 const unsigned char op[]={0x49,0xC7,0x87}; /* mov [r15+d],imm32 */
 seq(c,op,sizeof(op));u32(c,disp);u32(c,v);
}
/* Push the row under construction, then the tagged input string:
 * the [row, source, ...] prefix the slice field paths need. */
static void n91_push_row_source(Compiler*c){
 n91_mov_rax_slot(c,N91_ROW);emit8(c,0x50);
 const unsigned char src[]={0x4C,0x89,0xE8}; /* mov rax,r13 */
 seq(c,src,sizeof(src));
 n43_or_tag(c,N43_STR);emit8(c,0x50);
}
/* [row, field] -> row slot, via the segmented list push. */
static void n91_push_field_done(Compiler*c){
 n45_list_push(c);
 emit8(c,0x58); /* pop tagged row */
 n91_mov_slot_rax(c,N91_ROW);
}
static void n91_emit_csv_next(Compiler*c,const N3IR31Module*m){
 (void)m;
 size_t err_at[8];int nerr=0;
 size_t build_at[8];int nbuild=0;
 emit8(c,0x58); /* pos */
 n42_to_signed_integer(c); /* traps non-number / non-integer */
 const unsigned char keep_pos[]={0x48,0x89,0xC3}; /* mov rbx,rax */
 seq(c,keep_pos,sizeof(keep_pos));
 emit8(c,0x58);n43_untag_string(c); /* raw input in RAX */
 const unsigned char pro[]={
  0x41,0x55,0x41,0x56,0x41,0x57, /* push r13,r14,r15 */
  0x49,0x89,0xC5,                /* mov r13,rax */
  0x49,0x89,0xDE                 /* mov r14,rbx (pos) */
 };seq(c,pro,sizeof(pro));
 const unsigned char sub[]={0x48,0x81,0xEC};
 seq(c,sub,sizeof(sub));u32(c,N91_FRAME);
 const unsigned char base[]={0x49,0x89,0xE7}; /* mov r15,rsp */
 seq(c,base,sizeof(base));
 const unsigned char sign[]={0x4D,0x85,0xF6}; /* test r14,r14 */
 seq(c,sign,sizeof(sign));failure(c,0x88); /* negative pos */
 const unsigned char bound[]={0x4D,0x3B,0x75,0x00};
 seq(c,bound,sizeof(bound)); /* cmp r14,[r13] */
 failure(c,0x87); /* pos past end */
 size_t done_at=jcc(c,0x84); /* pos == len: end of input */
 n45_new_list(c,0); /* pushes tagged empty row list */
 emit8(c,0x58);n91_mov_slot_rax(c,N91_ROW);
 const size_t field_loop=c->n;
 const unsigned char load_i[]={0x43,0x0F,0xB6,0x44,0x35,0x08};
 seq(c,load_i,sizeof(load_i)); /* movzx eax,byte [r13+r14+8] */
 const unsigned char cmp_quote[]={0x3C,'"'};
 seq(c,cmp_quote,sizeof(cmp_quote));
 size_t quoted_at=jcc(c,0x84);
 /* Unquoted field: RBX scans to ",", CR, LF or end; a quote
  * anywhere inside is invalid_csv at that byte. */
 const unsigned char scan_init[]={0x4C,0x89,0xF3}; /* mov rbx,r14 */
 seq(c,scan_init,sizeof(scan_init));
 const size_t uscan=c->n;
 const unsigned char ubound[]={0x49,0x3B,0x5D,0x00};
 seq(c,ubound,sizeof(ubound)); /* cmp rbx,[r13] */
 size_t udone_at=jcc(c,0x83); /* jae */
 const unsigned char uload[]={0x41,0x0F,0xB6,0x44,0x1D,0x08};
 seq(c,uload,sizeof(uload)); /* movzx eax,byte [r13+rbx+8] */
 const unsigned char cmp_comma[]={0x3C,','};
 seq(c,cmp_comma,sizeof(cmp_comma));
 size_t udone2_at=jcc(c,0x84);
 const unsigned char cmp_lf[]={0x3C,10};
 seq(c,cmp_lf,sizeof(cmp_lf));
 size_t udone3_at=jcc(c,0x84);
 const unsigned char cmp_cr[]={0x3C,13};
 seq(c,cmp_cr,sizeof(cmp_cr));
 size_t udone4_at=jcc(c,0x84);
 seq(c,cmp_quote,sizeof(cmp_quote));
 size_t uerr_at=jcc(c,0x84); /* stray quote */
 const unsigned char uinc[]={0x48,0xFF,0xC3}; /* inc rbx */
 seq(c,uinc,sizeof(uinc));
 jmp(c,uscan);
 rel(c,uerr_at,c->n);
 const unsigned char err_rbx[]={0x48,0x89,0xD8}; /* mov rax,rbx */
 seq(c,err_rbx,sizeof(err_rbx));n91_mov_slot_rax(c,N91_NEXT);
 emit8(c,0xE9);err_at[nerr++]=c->n;u32(c,0);
 rel(c,udone_at,c->n);rel(c,udone2_at,c->n);
 rel(c,udone3_at,c->n);rel(c,udone4_at,c->n);
 /* field = slice(s, r14, rbx); rbx survives in the J slot. */
 seq(c,err_rbx,sizeof(err_rbx));n91_mov_slot_rax(c,N91_J);
 n91_push_row_source(c);
 const unsigned char start_i[]={0x4C,0x89,0xF0}; /* mov rax,r14 */
 seq(c,start_i,sizeof(start_i));n62_push_index_as_num(c);
 n91_mov_rax_slot(c,N91_J);n62_push_index_as_num(c);
 n61_emit_slice(c);
 n91_push_field_done(c);
 n91_mov_rax_slot(c,N91_J);
 const unsigned char set_i[]={0x49,0x89,0xC6}; /* mov r14,rax */
 seq(c,set_i,sizeof(set_i));
 emit8(c,0xE9);size_t after_at=c->n;u32(c,0);
 /* Quoted field: RBX scans the content, RCX counts decoded
  * bytes, R8D flags an escaped "" pair. */
 rel(c,quoted_at,c->n);
 const unsigned char qinit[]={
  0x49,0x8D,0x5E,0x01, /* lea rbx,[r14+1] */
  0x31,0xC9,           /* xor ecx,ecx */
  0x45,0x31,0xC0       /* xor r8d,r8d */
 };seq(c,qinit,sizeof(qinit));
 const size_t qscan=c->n;
 seq(c,ubound,sizeof(ubound)); /* cmp rbx,[r13] */
 size_t qerr_at=jcc(c,0x83); /* unterminated quote */
 seq(c,uload,sizeof(uload));
 seq(c,cmp_quote,sizeof(cmp_quote));
 size_t qquote_at=jcc(c,0x84);
 const unsigned char qraw[]={0x48,0xFF,0xC1,0x48,0xFF,0xC3};
 seq(c,qraw,sizeof(qraw)); /* inc rcx; inc rbx */
 jmp(c,qscan);
 rel(c,qquote_at,c->n);
 const unsigned char qnext[]={
  0x48,0x8D,0x43,0x01, /* lea rax,[rbx+1] */
  0x49,0x3B,0x45,0x00  /* cmp rax,[r13] */
 };seq(c,qnext,sizeof(qnext));
 size_t qclose_at=jcc(c,0x83); /* no byte after: closing quote */
 const unsigned char qload2[]={0x41,0x0F,0xB6,0x44,0x1D,0x09};
 seq(c,qload2,sizeof(qload2)); /* movzx eax,byte [r13+rbx+9] */
 seq(c,cmp_quote,sizeof(cmp_quote));
 size_t qclose2_at=jcc(c,0x85); /* not a pair: closing quote */
 const unsigned char qesc[]={
  0x41,0xB8,0x01,0,0,0, /* mov r8d,1 */
  0x48,0xFF,0xC1,       /* inc rcx */
  0x48,0x83,0xC3,0x02   /* add rbx,2 */
 };seq(c,qesc,sizeof(qesc));
 jmp(c,qscan);
 rel(c,qerr_at,c->n);
 seq(c,err_rbx,sizeof(err_rbx));n91_mov_slot_rax(c,N91_NEXT);
 emit8(c,0xE9);err_at[nerr++]=c->n;u32(c,0);
 rel(c,qclose_at,c->n);rel(c,qclose2_at,c->n);
 /* Closing quote at RBX; decoded length RCX, escaped R8D. */
 seq(c,err_rbx,sizeof(err_rbx));n91_mov_slot_rax(c,N91_J);
 const unsigned char keep_len[]={0x48,0x89,0xC8}; /* mov rax,rcx */
 seq(c,keep_len,sizeof(keep_len));n91_mov_slot_rax(c,N91_OUTLEN);
 const unsigned char test_esc[]={0x45,0x85,0xC0}; /* test r8d,r8d */
 seq(c,test_esc,sizeof(test_esc));
 size_t escaped_at=jcc(c,0x85);
 /* Escape-free: field = slice(s, r14+1, j). */
 n91_push_row_source(c);
 const unsigned char start_q[]={0x49,0x8D,0x46,0x01};
 seq(c,start_q,sizeof(start_q)); /* lea rax,[r14+1] */
 n62_push_index_as_num(c);
 n91_mov_rax_slot(c,N91_J);n62_push_index_as_num(c);
 n61_emit_slice(c);
 n91_push_field_done(c);
 emit8(c,0xE9);size_t qdone_at=c->n;u32(c,0);
 /* Escaped: one exact allocation, "" pairs collapse on copy. */
 rel(c,escaped_at,c->n);
 n91_mov_rax_slot(c,N91_OUTLEN);
 const unsigned char cap[]={0x48,0x3D};seq(c,cap,sizeof(cap));
 u32(c,N43_TEXT_CAPACITY);failure(c,0x87); /* field too large */
 n91_mov_rax_slot(c,N91_ROW);emit8(c,0x50); /* [row] */
 n91_mov_rax_slot(c,N91_OUTLEN);
 const unsigned char alloc_size[]={0x48,0x83,0xC0,0x08};
 seq(c,alloc_size,sizeof(alloc_size)); /* add rax,8 */
 n35_io_frame_enter(c);n44_allocate(c);n35_io_frame_leave(c);
 n91_mov_slot_rax(c,N91_DEST);
 const unsigned char set_len[]={
  0x49,0x8B,0x8F};seq(c,set_len,sizeof(set_len));u32(c,N91_OUTLEN);
 /* mov rcx,[r15+OUTLEN] */
 const unsigned char store_len[]={0x48,0x89,0x08}; /* mov [rax],rcx */
 seq(c,store_len,sizeof(store_len));
 const unsigned char copy_init[]={
  0x4B,0x8D,0x54,0x35,0x09, /* lea rdx,[r13+r14+9] src */
  0x4C,0x8D,0x40,0x08       /* lea r8,[rax+8] dest */
 };seq(c,copy_init,sizeof(copy_init));
 const unsigned char end_ptr[]={0x4D,0x8B,0x8F};
 seq(c,end_ptr,sizeof(end_ptr));u32(c,N91_J); /* mov r9,[r15+J] */
 const unsigned char end_add[]={
  0x4D,0x01,0xE9,       /* add r9,r13 */
  0x49,0x83,0xC1,0x08   /* add r9,8 */
 };seq(c,end_add,sizeof(end_add));
 const size_t copy_loop=c->n;
 const unsigned char copy_cmp[]={0x4C,0x39,0xCA}; /* cmp rdx,r9 */
 seq(c,copy_cmp,sizeof(copy_cmp));
 size_t copy_done_at=jcc(c,0x83); /* jae */
 const unsigned char copy_load[]={0x0F,0xB6,0x02};
 seq(c,copy_load,sizeof(copy_load)); /* movzx eax,byte [rdx] */
 seq(c,cmp_quote,sizeof(cmp_quote));
 size_t copy_quote_at=jcc(c,0x84);
 const unsigned char copy_store[]={
  0x41,0x88,0x00, /* mov [r8],al */
  0x49,0xFF,0xC0, /* inc r8 */
  0x48,0xFF,0xC2  /* inc rdx */
 };seq(c,copy_store,sizeof(copy_store));
 jmp(c,copy_loop);
 rel(c,copy_quote_at,c->n);
 const unsigned char copy_pair[]={
  0x41,0xC6,0x00,'"',   /* mov byte [r8],'"' */
  0x49,0xFF,0xC0,       /* inc r8 */
  0x48,0x83,0xC2,0x02   /* add rdx,2 */
 };seq(c,copy_pair,sizeof(copy_pair));
 jmp(c,copy_loop);
 rel(c,copy_done_at,c->n);
 n91_mov_rax_slot(c,N91_DEST);
 n43_or_tag(c,N43_STR);emit8(c,0x50); /* [row, field] */
 n91_push_field_done(c);
 rel(c,qdone_at,c->n);
 n91_mov_rax_slot(c,N91_J);
 const unsigned char inc_i[]={0x48,0xFF,0xC0,0x49,0x89,0xC6};
 seq(c,inc_i,sizeof(inc_i)); /* inc rax; mov r14,rax (past quote) */
 /* After a field: end, ",", terminator, or junk after quote. */
 rel(c,after_at,c->n);
 seq(c,bound,sizeof(bound)); /* cmp r14,[r13] */
 size_t eof_at=jcc(c,0x83); /* jae: row ends at end of input */
 seq(c,load_i,sizeof(load_i));
 seq(c,cmp_comma,sizeof(cmp_comma));
 size_t comma_at=jcc(c,0x84);
 seq(c,cmp_lf,sizeof(cmp_lf));
 size_t lf_at=jcc(c,0x84);
 seq(c,cmp_cr,sizeof(cmp_cr));
 size_t cr_at=jcc(c,0x84);
 /* Junk after a closing quote. */
 seq(c,start_i,sizeof(start_i));n91_mov_slot_rax(c,N91_NEXT);
 emit8(c,0xE9);err_at[nerr++]=c->n;u32(c,0);
 rel(c,eof_at,c->n);
 seq(c,start_i,sizeof(start_i));n91_mov_slot_rax(c,N91_NEXT);
 n91_mov_slot_imm(c,N91_STATUS,0);
 emit8(c,0xE9);build_at[nbuild++]=c->n;u32(c,0);
 rel(c,lf_at,c->n);
 const unsigned char lf_next[]={0x49,0x8D,0x46,0x01};
 seq(c,lf_next,sizeof(lf_next)); /* lea rax,[r14+1] */
 n91_mov_slot_rax(c,N91_NEXT);
 n91_mov_slot_imm(c,N91_STATUS,0);
 emit8(c,0xE9);build_at[nbuild++]=c->n;u32(c,0);
 rel(c,cr_at,c->n);
 const unsigned char cr_inc[]={0x49,0xFF,0xC6}; /* inc r14 */
 seq(c,cr_inc,sizeof(cr_inc));
 seq(c,bound,sizeof(bound));
 size_t cr_done_at=jcc(c,0x83);
 seq(c,load_i,sizeof(load_i));
 seq(c,cmp_lf,sizeof(cmp_lf));
 size_t cr_done2_at=jcc(c,0x85);
 seq(c,cr_inc,sizeof(cr_inc)); /* consume CRLF's LF */
 rel(c,cr_done_at,c->n);rel(c,cr_done2_at,c->n);
 seq(c,start_i,sizeof(start_i));n91_mov_slot_rax(c,N91_NEXT);
 n91_mov_slot_imm(c,N91_STATUS,0);
 emit8(c,0xE9);build_at[nbuild++]=c->n;u32(c,0);
 rel(c,comma_at,c->n);
 seq(c,cr_inc,sizeof(cr_inc)); /* inc r14 past "," */
 seq(c,bound,sizeof(bound));
 size_t comma_eof_at=jcc(c,0x82); /* jb: another field follows */
 /* Trailing comma at end: one last empty field. */
 n91_push_row_source(c);
 movimm(c,0);n62_push_index_as_num(c);
 movimm(c,0);n62_push_index_as_num(c);
 n61_emit_slice(c); /* "" */
 n91_push_field_done(c);
 seq(c,start_i,sizeof(start_i));n91_mov_slot_rax(c,N91_NEXT);
 n91_mov_slot_imm(c,N91_STATUS,0);
 emit8(c,0xE9);build_at[nbuild++]=c->n;u32(c,0);
 rel(c,comma_eof_at,c->n);
 jmp(c,field_loop);
 /* End of input before any field. */
 rel(c,done_at,c->n);
 seq(c,start_i,sizeof(start_i));n91_mov_slot_rax(c,N91_NEXT);
 n91_mov_slot_imm(c,N91_STATUS,1);
 movimm(c,(int64_t)N43_NIL);n91_mov_slot_rax(c,N91_ROW);
 emit8(c,0xE9);build_at[nbuild++]=c->n;u32(c,0);
 /* invalid_csv: NEXT already holds the error position. */
 for(int i=0;i<nerr;i++)rel(c,err_at[i],c->n);
 n91_mov_slot_imm(c,N91_STATUS,2);
 movimm(c,(int64_t)N43_NIL);n91_mov_slot_rax(c,N91_ROW);
 /* Build [row|nil, next_pos, status]. */
 for(int i=0;i<nbuild;i++)rel(c,build_at[i],c->n);
 n45_new_list(c,0); /* [step] */
 n91_mov_rax_slot(c,N91_ROW);emit8(c,0x50);
 n45_list_push(c);
 n91_mov_rax_slot(c,N91_NEXT);n62_push_index_as_num(c);
 n45_list_push(c);
 n91_mov_rax_slot(c,N91_STATUS);n62_push_index_as_num(c);
 n45_list_push(c);
 emit8(c,0x58); /* pop tagged step list */
 const unsigned char epilogue[]={
  0x48,0x81,0xC4};seq(c,epilogue,sizeof(epilogue));u32(c,N91_FRAME);
 const unsigned char restore[]={0x41,0x5F,0x41,0x5E,0x41,0x5D};
 seq(c,restore,sizeof(restore)); /* pop r15,r14,r13 */
 emit8(c,0x50); /* return boxed step */
}
#endif
