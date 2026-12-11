/* GP35 — bounded byte-string runtime for direct PE64 emission.
 * String value: pointer to [uint64 length][bytes], no implicit NUL.
 * Literal values and each runtime read site have separate data slots.
 * No heap, and no arbitrary pointer escape to external APIs.
 * Native calls are standard Win64 KERNEL32 imports already used by GP34.
 */
#ifndef NOD3_IR35_NATIVE_TEXT_H
#define NOD3_IR35_NATIVE_TEXT_H
/* Win64 external calls require 16-byte RSP alignment and their own shadow
 * space. Expression evaluation may have pushed earlier operands onto RSP.
 * RDI is saved by every GP31 function prologue, so it can temporarily hold
 * the unmodified expression stack pointer while we create an isolated,
 * aligned 64-byte call frame for KERNEL32 I/O.
 */
static void n35_io_frame_enter(Compiler*c){
 const unsigned char op[]={
  0x48,0x89,0xE7, /* mov rdi,rsp */
  0x48,0x83,0xE4,0xF0, /* and rsp,-16 */
  0x48,0x83,0xEC,0x40 /* sub rsp,64 incl shadow/7th argument */
 };
 seq(c,op,sizeof(op));
}
static void n35_io_frame_leave(Compiler*c){
 const unsigned char op[]={0x48,0x89,0xFC};seq(c,op,sizeof(op)); /* mov rsp,rdi */
}
static void n35_rax_ptr(Compiler*c,int kind){
 const unsigned char op[]={0x48,0x8D,0x05};
 seq(c,op,sizeof(op));fix(c,kind,0);
}
static void n35_rdx_ptr(Compiler*c,int kind){
 const unsigned char op[]={0x48,0x8D,0x15};
 seq(c,op,sizeof(op));fix(c,kind,0);
}
static void n35_r9_ptr(Compiler*c,int kind){
 const unsigned char op[]={0x4C,0x8D,0x0D};
 seq(c,op,sizeof(op));fix(c,kind,0);
}
static void n35_arg5_null(Compiler*c){
 const unsigned char op[]={0x48,0xC7,0x44,0x24,0x20,0,0,0,0};
 seq(c,op,sizeof(op));
}
static void n35_test_ok(Compiler*c){
 const unsigned char cmp[]={0x85,0xC0};seq(c,cmp,sizeof(cmp));
 failure(c,0x84);/* jz */
}
static void n35_handle_invalid(Compiler*c){
 const unsigned char invalid[]={0x48,0x83,0xF8,0xFF};seq(c,invalid,sizeof(invalid));
 failure(c,0x84);/* -1 */
 {const unsigned char nonzero[]={0x48,0x85,0xC0};seq(c,nonzero,sizeof(nonzero));}
 failure(c,0x84);
}
static void n35_save_r12(Compiler*c){
 const unsigned char op[]={0x49,0x89,0xC4};seq(c,op,sizeof(op));
}
static void n35_set_count_from_eax(Compiler*c,int buffer_kind){
 /* EAX is bounded and zero extends RAX; write len as uint64. */
 {const unsigned char op[]={0x48,0x89,0xC1};seq(c,op,sizeof(op));}
 n35_rax_ptr(c,buffer_kind);
 {const unsigned char store[]={0x48,0x89,0x08};seq(c,store,sizeof(store));}
}
static void n35_read_stdin(Compiler*c,int buffer){
 emit8(c,0xB9);u32(c,0xFFFFFFF6u); /* STD_INPUT_HANDLE=-10 */
 n3ir34_call(c,F_STD);
 n35_handle_invalid(c);
 {const unsigned char hand[]={0x48,0x89,0xC3};seq(c,hand,sizeof(hand));}
 {const unsigned char rcx[]={0x48,0x89,0xD9};seq(c,rcx,sizeof(rcx));}
 n35_rdx_ptr(c,F35_BUFFER_BASE+buffer);
 {const unsigned char skip[]={0x48,0x83,0xC2,0x08};seq(c,skip,sizeof(skip));}
 emit8(c,0x41);emit8(c,0xB8);u32(c,N35_TEXT_CAPACITY);
 n35_r9_ptr(c,F34_COUNT);
 n35_arg5_null(c);
 n3ir34_call(c,F34_READ);
 n35_test_ok(c);
 n3ir34_mov_eax_from_count(c);
 /* A full buffer could indicate unseen additional data: fail, no truncation. */
 {const unsigned char limit[]={0x3D};seq(c,limit,sizeof(limit));}
 u32(c,N35_TEXT_CAPACITY);
 failure(c,0x83); /* JAE */
 n35_set_count_from_eax(c,F35_BUFFER_BASE+buffer);
}
static void n35_read_file(Compiler*c,int file,int buffer){
 /* Empty/missing file produces empty value; other I/O errors fail closed. */
 n3ir34_open(c,F35_FILE_BASE+file,0xC0000000u,4); /* OPEN_ALWAYS */
 {const unsigned char arg[]={0x48,0x89,0xD9,0x31,0xD2};seq(c,arg,sizeof(arg));}
 n3ir34_call(c,F34_SIZE);
 {const unsigned char max[]={0x3D};seq(c,max,sizeof(max));}
 u32(c,N35_TEXT_CAPACITY);
 failure(c,0x83);/* JAE even if GetFileSize returned INVALID_FILE_SIZE */
 {const unsigned char remember[]={0x41,0x89,0xC4};seq(c,remember,sizeof(remember));}
 {const unsigned char handle[]={0x48,0x89,0xD9};seq(c,handle,sizeof(handle));}
 n35_rdx_ptr(c,F35_BUFFER_BASE+buffer);
 {const unsigned char skip[]={0x48,0x83,0xC2,0x08};seq(c,skip,sizeof(skip));}
 {const unsigned char len[]={0x45,0x89,0xE0};seq(c,len,sizeof(len));}/* mov r8d,r12d */
 n35_r9_ptr(c,F34_COUNT);n35_arg5_null(c);
 n3ir34_call(c,F34_READ);
 n35_test_ok(c);
 n3ir34_close(c);
 n3ir34_mov_eax_from_count(c);
 {const unsigned char equality[]={0x44,0x39,0xE0};seq(c,equality,sizeof(equality));}
 failure(c,0x85);/* jne if actual differs from expected size */
 n35_set_count_from_eax(c,F35_BUFFER_BASE+buffer);
}
static void n35_write_bytes(Compiler*c){
 /* RBX contains handle; R12 contains valid Text pointer. */
 {const unsigned char h[]={0x48,0x89,0xD9};seq(c,h,sizeof(h));}
 {const unsigned char ptr[]={0x49,0x8D,0x54,0x24,0x08};seq(c,ptr,sizeof(ptr));}
 {const unsigned char size[]={0x45,0x8B,0x04,0x24};seq(c,size,sizeof(size));}
 n35_r9_ptr(c,F34_COUNT);n35_arg5_null(c);
 n3ir34_call(c,F_WRITE);n35_test_ok(c);
 n3ir34_mov_eax_from_count(c);
 {const unsigned char cmp[]={0x41,0x3B,0x04,0x24};seq(c,cmp,sizeof(cmp));}
 failure(c,0x85);
}
static void n35_write_file(Compiler*c,int file,int append){
 /* The string pointer is in RAX. R12 (nonvolatile) holds it across imports. */
 n35_save_r12(c);
 if(append){
  n3ir34_open(c,F35_FILE_BASE+file,4u,4); /* FILE_APPEND_DATA, OPEN_ALWAYS */
 }else n3ir34_open(c,F35_TEMP_BASE+file,0x40000000u,2); /* CREATE_ALWAYS */
 n35_write_bytes(c);
 n3ir34_close(c);
 if(!append){
  n3ir34_lea_rcx(c,F35_TEMP_BASE+file);
  n3ir34_lea_rdx(c,F35_FILE_BASE+file);
  {const unsigned char flags[]={0x41,0xB8,0x09,0,0,0};seq(c,flags,sizeof(flags));}
  n3ir34_call(c,F34_MOVE);
  {const unsigned char valid[]={0x85,0xC0};seq(c,valid,sizeof(valid));}
  size_t ok=jcc(c,0x85);
  n3ir34_lea_rcx(c,F35_TEMP_BASE+file);
  n3ir34_call(c,F34_DELETE);
  {const unsigned char zero[]={0x31,0xC0,0x85,0xC0};seq(c,zero,sizeof(zero));}
  failure(c,0x84);
  rel(c,ok,c->n);
 }
}
static void n35_print_without_newline(Compiler*c){
 /* N3TIR72: only used by multi-argument print. Unlike n35_print, writes
  * exactly the Text payload, permitting spaces between arguments and
  * exactly one final newline. Existing 0/1 argument print is untouched.
  */
 n35_save_r12(c);
 emit8(c,0xB9);u32(c,0xFFFFFFF5u); /* STD_OUTPUT_HANDLE */
 n3ir34_call(c,F_STD);
 n35_handle_invalid(c);
 {const unsigned char h[]={0x48,0x89,0xC3};seq(c,h,sizeof(h));}
 n35_write_bytes(c);
}
static void n35_print(Compiler*c){
 n35_save_r12(c);
 emit8(c,0xB9);u32(c,0xFFFFFFF5u); /* STD_OUTPUT_HANDLE */
 n3ir34_call(c,F_STD);
 n35_handle_invalid(c);
 {const unsigned char h[]={0x48,0x89,0xC3};seq(c,h,sizeof(h));}
 n35_write_bytes(c);
 /* General print ends with a newline, unlike write_text. */
 {const unsigned char h[]={0x48,0x89,0xD9};seq(c,h,sizeof(h));}
 n35_rdx_ptr(c,F35_NEWLINE);
 {const unsigned char one[]={0x41,0xB8,0x01,0,0,0};seq(c,one,sizeof(one));}
 n35_r9_ptr(c,F34_COUNT);n35_arg5_null(c);
 n3ir34_call(c,F_WRITE);n35_test_ok(c);
 n3ir34_mov_eax_from_count(c);
 {const unsigned char check[]={0x83,0xF8,0x01};seq(c,check,sizeof(check));}
 failure(c,0x85);
}
static void n35_concat(Compiler*c,int buffer){
 /* RAX=rhs Text*, physical stack top=lhs Text*. The new string has
    independent static storage belonging to this IR callsite. */
 {const unsigned char a[]={0x49,0x89,0xC2,0x59,0x49,0x89,0xCB};
  seq(c,a,sizeof(a));} /* r10=right, pop rcx, r11=left */
 {const unsigned char lens[]={0x45,0x8B,0x03,0x45,0x8B,0x0A,0x45,0x01,0xC8};
  seq(c,lens,sizeof(lens));} /* r8d=left.len+right.len */
 {const unsigned char max[]={0x41,0x81,0xF8};seq(c,max,sizeof(max));}
 u32(c,N35_TEXT_CAPACITY);
 failure(c,0x83); /* JAE: fail before writing, never truncate */
 n35_rax_ptr(c,F35_BUFFER_BASE+buffer);
 n35_save_r12(c);
 {const unsigned char len[]={0x4D,0x89,0x04,0x24};
  seq(c,len,sizeof(len));} /* [r12]=r8 */
 emit8(c,0x56);emit8(c,0x57);/* preserve nonvolatile RSI/RDI */
 {const unsigned char src[]={0x49,0x8D,0x73,0x08};
  seq(c,src,sizeof(src));} /* rsi=left.bytes */
 {const unsigned char dst[]={0x49,0x8D,0x7C,0x24,0x08};
  seq(c,dst,sizeof(dst));} /* rdi=dest.bytes */
 {const unsigned char count[]={0x41,0x8B,0x0B,0xFC,0xF3,0xA4};
  seq(c,count,sizeof(count));} /* copy left bytes */
 {const unsigned char src2[]={0x49,0x8D,0x72,0x08,0x41,0x8B,0x0A,0xF3,0xA4};
  seq(c,src2,sizeof(src2));} /* append right bytes */
 emit8(c,0x5F);emit8(c,0x5E);/* restore RDI/RSI */
 {const unsigned char restore[]={0x4C,0x89,0xE0};
  seq(c,restore,sizeof(restore));}/* rax=dest pointer */
}
static void n35_string_eq(Compiler*c,int inverted){
 /* Compare lengths first, then byte-for-byte (not pointer identity). */
 {const unsigned char a[]={0x49,0x89,0xC2,0x59,0x49,0x89,0xCB,
  0x45,0x8B,0x03,0x45,0x8B,0x0A,0x45,0x39,0xC8};
  seq(c,a,sizeof(a));} /* cmp r8d,r9d */
 size_t different=jcc(c,0x85);
 emit8(c,0x56);emit8(c,0x57);
 {const unsigned char src[]={0x49,0x8D,0x73,0x08};
  seq(c,src,sizeof(src));}
 {const unsigned char dst[]={0x49,0x8D,0x7A,0x08};
  seq(c,dst,sizeof(dst));}
 {const unsigned char compare[]={0x44,0x89,0xC1,0xFC,0xF3,0xA6};
  seq(c,compare,sizeof(compare));}/* ecx=r8d; cld; repe cmpsb */
 emit8(c,0x5F);emit8(c,0x5E);
 {const unsigned char normalized[]={0x0F,0x94,0xC0,0x48,0x0F,0xB6,0xC0};
  seq(c,normalized,sizeof(normalized));} /* rax=(ZF?1:0) */
 emit8(c,0xE9);size_t done=c->n;u32(c,0);
 rel(c,different,c->n);
 {const unsigned char zero[]={0x31,0xC0};seq(c,zero,sizeof(zero));}
 rel(c,done,c->n);
 if(inverted){const unsigned char flip[]={0x83,0xF0,0x01};seq(c,flip,sizeof(flip));}
}
static void n35_string_order(Compiler*c,int op){
 /* Lexicographic byte order. Same entry as n35_string_eq: RAX=rhs Text*,
    physical stack top=lhs Text*. Result RAX=0/1 (untagged).
    op is I31_LT/I31_LE/I31_GT/I31_GE; unsigned setcc works for both the
    first-differing-byte flags (repe cmpsb) and the length tiebreak. */
 {const unsigned char a[]={0x49,0x89,0xC2,0x59,0x49,0x89,0xCB,
  0x45,0x8B,0x03,0x45,0x8B,0x0A};
  seq(c,a,sizeof(a));} /* r10=rhs, r11=lhs, r8d=lhs.len, r9d=rhs.len */
 {const unsigned char min[]={0x44,0x89,0xC1,0x41,0x39,0xC9,0x44,0x0F,0x42,0xC9};
  seq(c,min,sizeof(min));} /* ecx=min(lhs.len,rhs.len) */
 {const unsigned char test[]={0x85,0xC9};seq(c,test,sizeof(test));}
 size_t empty=jcc(c,0x84); /* min len 0: length decides */
 emit8(c,0x56);emit8(c,0x57);
 {const unsigned char src[]={0x49,0x8D,0x73,0x08};
  seq(c,src,sizeof(src));}
 {const unsigned char dst[]={0x49,0x8D,0x7A,0x08};
  seq(c,dst,sizeof(dst));}
 {const unsigned char compare[]={0xFC,0xF3,0xA6};
  seq(c,compare,sizeof(compare));}/* cld; repe cmpsb */
 emit8(c,0x5F);emit8(c,0x5E); /* pops preserve flags */
 size_t differ=jcc(c,0x85);
 rel(c,empty,c->n);
 {const unsigned char lens[]={0x45,0x39,0xC8};seq(c,lens,sizeof(lens));}
 rel(c,differ,c->n);
 const unsigned char setcc[]={0x0F,0x92,0xC0,0x48,0x0F,0xB6,0xC0};
 unsigned char code[sizeof(setcc)];memcpy(code,setcc,sizeof(code));
 code[1]=(unsigned char)(op==I31_LT?0x92:op==I31_LE?0x96:
                         op==I31_GT?0x97:0x93); /* setb/setbe/seta/setae */
 seq(c,code,sizeof(code)); /* rax=(condition?1:0) */
}
static int n35_emit_machine(Compiler*c,N3IR31Op op,int*top){
 const int produces=op.op==I35_LITERAL||op.op==I35_STDIN||op.op==I35_READ_TEXT;
 if(produces&&*top)emit8(c,0x50); /* preserve previous value */
 switch(op.op){
 case I35_LITERAL:
  n35_rax_ptr(c,F35_LITERAL_BASE+op.arg);*top=1;return 1;
 case I35_STDIN:
  n35_io_frame_enter(c);n35_read_stdin(c,op.arg);n35_io_frame_leave(c);
  *top=1;return 1;
 case I35_READ_TEXT:
  n35_io_frame_enter(c);n35_read_file(c,op.arg,(int)op.value);
  n35_io_frame_leave(c);*top=1;return 1;
 case I35_CONCAT:
  if(!*top){bad(c,"GP35 concat missing string rhs");return 1;}
  n35_concat(c,op.arg);return 1;
 case I35_EQ:case I35_NE:
  if(!*top){bad(c,"GP35 comparison missing string rhs");return 1;}
  n35_string_eq(c,op.op==I35_NE);return 1;
 case I35_STRLEN:
  if(!*top){bad(c,"GP35 str len requires value");return 1;}
  {const unsigned char size[]={0x48,0x8B,0x00};seq(c,size,sizeof(size));}
  return 1;
 case I35_PRINT_TEXT:
  if(!*top){bad(c,"GP35 print requires string");return 1;}
  n35_io_frame_enter(c);n35_print(c);n35_io_frame_leave(c);
  *top=0;return 1;
 case I35_WRITE_TEXT:case I35_APPEND_TEXT:
  if(!*top){bad(c,"GP35 write requires string");return 1;}
  n35_io_frame_enter(c);
  n35_write_file(c,op.arg,op.op==I35_APPEND_TEXT);
  n35_io_frame_leave(c);*top=0;return 1;
 default:return 0;
 }
}
#endif
