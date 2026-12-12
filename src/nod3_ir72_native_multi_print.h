/* N3TIR72 — multi-argument General print for native PE64.
 * Formatting follows General:
 * - left-to-right display order of already evaluated arguments
 * - a single ASCII space between values
 * - exactly one final newline
 * - lists/maps display <list:N>/<map:N>; other values use the exact
 *   15-significant-digit native str() formatter (no CRT).
 *
 * print(value) uses this same path (argc=1): exact %.15g numbers,
 * matching General and multi-arg print. print() stays a bare newline.
 * Original arguments remain on the machine evaluation stack as GC roots
 * while temporary strings are allocated; only the final call drops them.
 */
#ifndef NOD3_IR72_NATIVE_MULTI_PRINT_H
#define NOD3_IR72_NATIVE_MULTI_PRINT_H
static void n72_print_raw_text(Compiler*c){
 /* Input RAX = raw Text* with [u64 length][bytes], no implicit NUL. */
 n35_io_frame_enter(c);
 n35_print_without_newline(c);
 n35_io_frame_leave(c);
}
static void n72_write_byte(Compiler*c,int ch){
 /* Isolated one-byte stack buffer; WinAPI never reads uninitialized bytes.
  * RDI holds the original physical stack pointer through Win64 calls.
  */
 emit8(c,0x6A);emit8(c,(unsigned char)ch); /* push sign-extended imm8 */
 n35_io_frame_enter(c);
 emit8(c,0xB9);u32(c,0xFFFFFFF5u); /* STD_OUTPUT_HANDLE */
 n3ir34_call(c,F_STD);n35_handle_invalid(c);
 const unsigned char keep[]={0x48,0x89,0xC3};seq(c,keep,sizeof(keep));
 const unsigned char args[]={
  0x48,0x89,0xD9,             /* rcx=handle */
  0x48,0x89,0xFA,             /* rdx=rdi, pointer to pushed byte */
  0x41,0xB8,0x01,0,0,0       /* r8d=1 byte */
 };seq(c,args,sizeof(args));
 n35_r9_ptr(c,F34_COUNT);n35_arg5_null(c);
 n3ir34_call(c,F_WRITE);n35_test_ok(c);
 n3ir34_mov_eax_from_count(c);
 const unsigned char exact[]={0x83,0xF8,0x01};seq(c,exact,sizeof(exact));
 failure(c,0x85);
 n35_io_frame_leave(c);
 emit8(c,0x58); /* pop transient 8-byte buffer */
}
static void n72_print_multi(Compiler*c,const N3IR31Module*m,int argc,
                            size_t*formatter_calls,int*formatter_count){
 if(argc<1||argc>GP_MAXARGS){bad(c,"invalid native print argument count");return;}
 for(int i=0;i<argc&&!c->err;i++){
  /* RSP holds the original arguments, with the last argument on top.
   * Load the next oldest; the physical stack is restored every iteration.
   */
  const unsigned char load[]={0x48,0x8B,0x84,0x24};
  seq(c,load,sizeof(load));u32(c,(uint32_t)(8*(argc-i-1)));
  const unsigned char type[]={
   0x49,0x89,0xC2,       /* mov r10,rax */
   0x49,0xC1,0xEA,0x30, /* shr r10,48 */
   0x41,0x81,0xFA,0xFC,0x7F,0,0
  };seq(c,type,sizeof(type));
  size_t is_list=jcc(c,0x84);
  const unsigned char check_map[]={0x41,0x81,0xFA,0xFD,0x7F,0,0};
  seq(c,check_map,sizeof(check_map));
  size_t is_map=jcc(c,0x84);
  /* Convert scalar/text/record to owned string, then emit raw bytes.
   * Exact numeric formatter patches are tracked by the parent emitter.
   */
  emit8(c,0x50); /* preserve as str() operand */
  if(*formatter_count>=N43_PATCH_CAP){
   bad(c,"native print formatter patch capacity");return;
  }
  size_t fmt=0;n63_emit_str(c,m,&fmt);
  formatter_calls[(*formatter_count)++]=fmt;
  emit8(c,0x58);n43_untag_string(c);
  n72_print_raw_text(c);
  size_t done1=0;n65_jump(c,&done1);
  rel(c,is_list,c->n);
  n53_print_collection_mode(c,0,0); /* no extra newline */
  size_t done2=0;n65_jump(c,&done2);
  rel(c,is_map,c->n);
  n53_print_collection_mode(c,1,0);
  rel(c,done1,c->n);rel(c,done2,c->n);
  n72_write_byte(c,i+1<argc?' ':'\n');
 }
 if(c->err)return;
 if(argc*8<=127){
  const unsigned char drop[]={0x48,0x83,0xC4,(unsigned char)(argc*8)};
  seq(c,drop,sizeof(drop));
 }else{
  const unsigned char drop[]={0x48,0x81,0xC4};
  seq(c,drop,sizeof(drop));u32(c,(uint32_t)(argc*8));
 }
 n43_push_u64(c,N43_NIL);
}
/* Assert message failure path: native PE prints the supplied diagnostic
 * to STDERR before exiting 2. General C11 additionally emits a dynamic
 * call-stack trace, which remains a documented parity difference.
 */
static void n72_stderr_text(Compiler*c){
 /* RAX=raw Text* */
 n35_io_frame_enter(c);
 n35_save_r12(c);
 emit8(c,0xB9);u32(c,0xFFFFFFF4u); /* STD_ERROR_HANDLE=-12 */
 n3ir34_call(c,F_STD);n35_handle_invalid(c);
 const unsigned char handle[]={0x48,0x89,0xC3};seq(c,handle,sizeof(handle));
 n35_write_bytes(c);
 n35_io_frame_leave(c);
}
static void n72_stderr_byte(Compiler*c,int ch){
 emit8(c,0x6A);emit8(c,(unsigned char)ch);
 n35_io_frame_enter(c);
 emit8(c,0xB9);u32(c,0xFFFFFFF4u);
 n3ir34_call(c,F_STD);n35_handle_invalid(c);
 const unsigned char args[]={
  0x48,0x89,0xC3,     /* mov rbx,rax */
  0x48,0x89,0xD9,     /* mov rcx,rbx handle */
  0x48,0x89,0xFA,     /* mov rdx,rdi pushed char address */
  0x41,0xB8,0x01,0,0,0 /* mov r8d,1 */
 };seq(c,args,sizeof(args));
 n35_r9_ptr(c,F34_COUNT);n35_arg5_null(c);
 n3ir34_call(c,F_WRITE);n35_test_ok(c);
 n3ir34_mov_eax_from_count(c);
 const unsigned char exact[]={0x83,0xF8,0x01};seq(c,exact,sizeof(exact));
 failure(c,0x85);
 n35_io_frame_leave(c);
 emit8(c,0x58);
}
static void n72_assert_with_message(Compiler*c){
 /* Stack [boolean, message]. The General C11 runtime does not read the
  * message when the condition is true: a dynamic any may be non-string
  * without error on the successful path. Preserve this lazy check.
  */
 emit8(c,0x58); /* message boxed */
 const unsigned char save[]={0x49,0x89,0xC5}; /* mov r13,rax */
 seq(c,save,sizeof(save));
 emit8(c,0x58); /* condition boxed */
 n43_checked_boolean(c);
 const unsigned char test[]={0xA8,0x01};seq(c,test,sizeof(test));
 size_t ok=jcc(c,0x85); /* jnz */
 const unsigned char msg[]={0x4C,0x89,0xE8}; /* mov rax,r13 */
 seq(c,msg,sizeof(msg));n43_untag_string(c);
 const char*prefix="[NOD3 runtime] ";
 for(const char*s=prefix;*s;s++)n72_stderr_byte(c,(unsigned char)*s);
 const unsigned char restore[]={0x4C,0x89,0xE8};seq(c,restore,sizeof(restore));
 n43_untag_string(c);
 n72_stderr_text(c);
 n72_stderr_byte(c,'\n');
 const unsigned char fail[]={0x31,0xC0,0x85,0xC0};seq(c,fail,sizeof(fail));
 failure(c,0x84); /* guaranteed branch to exit 2 */
 rel(c,ok,c->n);
 n43_push_u64(c,N43_NIL);
}
#endif
