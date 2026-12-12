/* N3TIR62: native General split/join on the tagged PE64 heap.
 * split: byte-exact nonempty delimiter, preserves empty fields.
 * join: all elements must be strings; total result <=4MiB (M13).
 * Existing segmented lists and n44 tracked strings are reused.
 * No GC or native external calls occur at intermediate allocation.
 * R13/R14/R15 are preserved explicitly around the builtins.
 */
#ifndef NOD3_IR62_NATIVE_SPLIT_JOIN_H
#define NOD3_IR62_NATIVE_SPLIT_JOIN_H
static void n62_push_index_as_num(Compiler*c){
 /* RAX nonnegative integer (join length) -> IEEE754 double bits on stack. */
 const unsigned char code[]={
  0xF2,0x48,0x0F,0x2A,0xC0,  /* cvtsi2sd xmm0,rax */
  0x66,0x48,0x0F,0x7E,0xC0,  /* movq rax,xmm0 */
  0x50
 };
 seq(c,code,sizeof(code));
}
static void n62_copy_raw_string(Compiler*c){
 /* In: RAX = raw length-prefixed string, R14 = destination byte cursor.
  * Clobber: RCX/RDX/R10. No allocation. */
 const unsigned char pre[]={
  0x48,0x8B,0x08,           /* mov rcx,[rax] */
  0x48,0x85,0xC9           /* test rcx,rcx */
 };seq(c,pre,sizeof(pre));
 size_t empty=jcc(c,0x84);
 const unsigned char src[]={0x48,0x8D,0x50,0x08}; /* lea rdx,[rax+8] */
 seq(c,src,sizeof(src));
 const size_t loop=c->n;
 const unsigned char copy[]={
  0x44,0x8A,0x12,          /* mov r10b,[rdx] */
  0x45,0x88,0x16,          /* mov [r14],r10b */
  0x48,0xFF,0xC2,          /* inc rdx */
  0x49,0xFF,0xC6,          /* inc r14 */
  0x48,0xFF,0xC9           /* dec rcx */
 };seq(c,copy,sizeof(copy));
 size_t again=jcc(c,0x85);rel(c,again,loop);
 rel(c,empty,c->n);
}
static void n62_emit_join(Compiler*c){
 /* Input physical stack: [.., tagged-list, tagged-separator]. */
 emit8(c,0x58);n43_untag_string(c);
 const unsigned char keepsep[]={0x48,0x89,0xC3};seq(c,keepsep,sizeof(keepsep)); /* rbx */
 emit8(c,0x58);n45_untag_list(c);
 const unsigned char keephead[]={0x49,0x89,0xC4};seq(c,keephead,sizeof(keephead)); /* r12 */
 const unsigned char save[]={0x41,0x55,0x41,0x56}; /* push r13,r14 */
 seq(c,save,sizeof(save));
 const unsigned char init[]={
  0x4D,0x31,0xED, /* xor r13,r13 : elements seen */
  0x4D,0x89,0xE3, /* mov r11,r12 : segment */
  0x4D,0x31,0xC9, /* xor r9,r9 : index in segment */
  0x48,0x31,0xC9  /* xor rcx,rcx : total result bytes */
 };seq(c,init,sizeof(init));
 const size_t count_seg=c->n;
 const unsigned char count_check[]={
  0x49,0x8B,0x13, /* mov rdx,[r11] */
  0x49,0x39,0xD1  /* cmp r9,rdx */
 };seq(c,count_check,sizeof(count_check));
 size_t count_next=jcc(c,0x83);
 const unsigned char cell[]={0x4B,0x8B,0x44,0xCB,0x10}; /* mov rax,[r11+r9*8+16] */
 seq(c,cell,sizeof(cell));n43_untag_string(c);
 const unsigned char count_seen[]={0x4D,0x85,0xED};seq(c,count_seen,sizeof(count_seen));
 size_t first=jcc(c,0x84);
 const unsigned char plus_sep[]={0x48,0x03,0x0B};seq(c,plus_sep,sizeof(plus_sep));
 rel(c,first,c->n);
 const unsigned char plus_elem[]={0x48,0x03,0x08};seq(c,plus_elem,sizeof(plus_elem));
 const unsigned char cap[]={0x48,0x81,0xF9};seq(c,cap,sizeof(cap));
 u32(c,N43_TEXT_CAPACITY);failure(c,0x87);
 const unsigned char inc[]={0x49,0xFF,0xC1,0x49,0xFF,0xC5};seq(c,inc,sizeof(inc));
 jmp(c,count_seg);
 rel(c,count_next,c->n);
 const unsigned char next[]={0x49,0x8B,0x43,0x08,0x48,0x85,0xC0};
 seq(c,next,sizeof(next));
 size_t counted=jcc(c,0x84);
 n45_untag_list(c);
 const unsigned char swapseg[]={0x49,0x89,0xC3,0x4D,0x31,0xC9};
 seq(c,swapseg,sizeof(swapseg));
 jmp(c,count_seg);
 rel(c,counted,c->n);
 /* Exactly one managed output allocation; source list is never mutated. */
 emit8(c,0x51); /* push byte count across WinAPI */
 const unsigned char allocsize[]={0x48,0x89,0xC8,0x48,0x83,0xC0,0x08};
 seq(c,allocsize,sizeof(allocsize)); /* mov rax,rcx; add rax,8 */
 n35_io_frame_enter(c);n44_allocate(c);n35_io_frame_leave(c);
 emit8(c,0x59); /* pop saved byte count */
 const unsigned char dest[]={
  0x48,0x89,0x08,      /* mov [rax],rcx */
  0x50,                /* push raw result pointer */
  0x4C,0x8D,0x70,0x08, /* lea r14,[rax+8] */
  0x4D,0x89,0xE3,      /* mov r11,r12 */
  0x4D,0x31,0xC9,      /* xor r9,r9 */
  0x4D,0x31,0xED       /* xor r13,r13 */
 };seq(c,dest,sizeof(dest));
 const size_t write_seg=c->n;
 seq(c,count_check,sizeof(count_check));
 size_t write_next=jcc(c,0x83);
 seq(c,cell,sizeof(cell));n43_untag_string(c);
 emit8(c,0x50); /* preserve element pointer for separator copy */
 seq(c,count_seen,sizeof(count_seen));
 size_t no_sep=jcc(c,0x84);
 const unsigned char sep_to_rax[]={0x48,0x89,0xD8};
 seq(c,sep_to_rax,sizeof(sep_to_rax));
 n62_copy_raw_string(c);
 rel(c,no_sep,c->n);
 emit8(c,0x58); /* restore raw element */
 n62_copy_raw_string(c);
 seq(c,inc,sizeof(inc));
 jmp(c,write_seg);
 rel(c,write_next,c->n);
 seq(c,next,sizeof(next));
 size_t finished=jcc(c,0x84);
 n45_untag_list(c);seq(c,swapseg,sizeof(swapseg));
 jmp(c,write_seg);
 rel(c,finished,c->n);
 emit8(c,0x58); /* raw result pointer */
 n43_or_tag(c,N43_STR);
 const unsigned char restore[]={0x41,0x5E,0x41,0x5D}; /* pop r14,r13 */
 seq(c,restore,sizeof(restore));
 emit8(c,0x50);
}
static void n62_emit_split_piece(Compiler*c,int last){
 /* Physical stack contains tagged result list at the top.
  * R13 raw original source; R15 current field start; RBX candidate end.
  * On match, R15 becomes next field start before allocation.
  */
 const unsigned char src[]={0x4C,0x89,0xE8};seq(c,src,sizeof(src));
 n43_or_tag(c,N43_STR);emit8(c,0x50);
 const unsigned char start[]={0x4C,0x89,0xF8};seq(c,start,sizeof(start));
 n62_push_index_as_num(c);
 if(last){
  const unsigned char end[]={0x49,0x8B,0x45,0x00}; /* mov rax,[r13] */
  seq(c,end,sizeof(end));
  n62_push_index_as_num(c);
 }else{
  const unsigned char end[]={0x48,0x89,0xD8}; /* mov rax,rbx */
  seq(c,end,sizeof(end));
  n62_push_index_as_num(c);
  const unsigned char advance[]={
   0x49,0x89,0xDF, /* mov r15,rbx */
   0x4D,0x03,0x3E /* add r15,[r14] */
  };seq(c,advance,sizeof(advance));
 }
 n61_emit_slice(c); /* [list,source,start,end] -> [list,string] */
 n45_list_push(c); /* [list,string] -> [list], allowing segment growth */
}
static void n62_emit_split(Compiler*c){
 /* Input physical stack: [.., tagged-source, tagged-separator]. */
 emit8(c,0x58);n43_untag_string(c);
 const unsigned char sep[]={0x48,0x89,0xC2};seq(c,sep,sizeof(sep)); /* rdx */
 emit8(c,0x58);n43_untag_string(c);
 const unsigned char keep[]={0x48,0x89,0xC1};seq(c,keep,sizeof(keep)); /* rcx */
 const unsigned char save[]={0x41,0x55,0x41,0x56,0x41,0x57}; /* r13 r14 r15 */
 seq(c,save,sizeof(save));
 const unsigned char init[]={
  0x49,0x89,0xCD, /* mov r13,rcx source */
  0x49,0x89,0xD6, /* mov r14,rdx delimiter */
  0x49,0x83,0x3E,0x00 /* cmp qword [r14],0 */
 };seq(c,init,sizeof(init));
 failure(c,0x84); /* empty delimiter prohibited by General */
 n45_new_list(c,0); /* pushes tagged empty result list */
 const unsigned char initial[]={
  0x4D,0x31,0xFF, /* xor r15,r15 field start */
  0x48,0x31,0xDB  /* xor rbx,rbx candidate */
 };seq(c,initial,sizeof(initial));
 const size_t scan=c->n;
 const unsigned char bounds[]={
  0x49,0x8B,0x4D,0x00, /* mov rcx,[r13] */
  0x49,0x8B,0x16,      /* mov rdx,[r14] */
  0x48,0x39,0xD1       /* cmp rcx,rdx */
 };seq(c,bounds,sizeof(bounds));
 size_t last1=jcc(c,0x82); /* source shorter than delimiter */
 const unsigned char last_check[]={
  0x48,0x29,0xD1, /* sub rcx,rdx */
  0x48,0x39,0xCB  /* cmp rbx,rcx */
 };seq(c,last_check,sizeof(last_check));
 size_t last2=jcc(c,0x87); /* candidate past last possible position */
 const unsigned char needle[]={
  0x4D,0x8D,0x44,0x1D,0x08, /* lea r8,[r13+rbx+8] */
  0x4D,0x8D,0x4E,0x08,      /* lea r9,[r14+8] */
  0x49,0x8B,0x0E           /* mov rcx,[r14] */
 };seq(c,needle,sizeof(needle));
 const size_t compare=c->n;
 const unsigned char bytes[]={
  0x45,0x8A,0x10, /* mov r10b,[r8] */
  0x45,0x3A,0x11  /* cmp r10b,[r9] */
 };seq(c,bytes,sizeof(bytes));
 size_t mismatch=jcc(c,0x85);
 const unsigned char advance[]={
  0x49,0xFF,0xC0, /* inc r8 */
  0x49,0xFF,0xC1, /* inc r9 */
  0x48,0xFF,0xC9  /* dec rcx */
 };seq(c,advance,sizeof(advance));
 size_t more=jcc(c,0x85);rel(c,more,compare);
 n62_emit_split_piece(c,0);
 const unsigned char restart[]={0x4C,0x89,0xFB}; /* mov rbx,r15 */
 seq(c,restart,sizeof(restart));
 jmp(c,scan);
 rel(c,mismatch,c->n);
 const unsigned char next[]={0x48,0xFF,0xC3};seq(c,next,sizeof(next));
 jmp(c,scan);
 rel(c,last1,c->n);rel(c,last2,c->n);
 n62_emit_split_piece(c,1); /* trailing empty part must be retained */
 emit8(c,0x58); /* pop boxed output list */
 const unsigned char restore[]={0x41,0x5F,0x41,0x5E,0x41,0x5D};
 seq(c,restore,sizeof(restore)); /* restore r15 r14 r13 */
 emit8(c,0x50); /* return boxed result */
}
#endif
