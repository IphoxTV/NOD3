/* N3TIR71 — same-directory exclusively created temporary file + atomic
 * rename for native PE64 try_write_text_atomic(path,text).
 *
 * No C runtime in generated PE: only existing KERNEL32 CreateFileA,
 * WriteFile, CloseHandle, MoveFileExA, DeleteFileA and optional
 * GetLastError, FlushFileBuffers and GetCurrentProcessId.
 *
 * Stage temporary as <dest>.nod3tmp.<pid:08x>.<attempt:02x>; CREATE_NEW,
 * 64 collision retries, separate temp per living process. Write the entire
 * payload, FlushFileBuffers, CloseHandle, then MoveFileExA(REPLACE_EXISTING|
 * WRITE_THROUGH). On handled pre-rename failures, attempt deletion of the
 * private temporary and return an error map. Never modify original target
 * before the rename; never report success without successful rename.
 *
 * Atomic namespace replacement is NOT a proof of power-loss durability,
 * sandbox containment, concurrent read-modify-write transaction, nor of
 * successful cleanup when DeleteFileA itself fails.
 *
 * Native destination uses ANSI CreateFileA and is limited to 239 bytes
 * (260-byte Win32 buffer minus 20-byte unique suffix and terminator).
 */
#ifndef NOD3_IR71_NATIVE_ATOMIC_H
#define NOD3_IR71_NATIVE_ATOMIC_H
static int n71_uses_atomic(const N3IR31Module*m){
 for(int f=0;f<m->count;f++)for(int i=0;i<m->functions[f].count;i++){
  N3IR31Op op=m->functions[f].ops[i];
  if(op.op==I38_BUILTIN&&op.arg==N3B_TRY_WRITE_TEXT_ATOMIC)return 1;
 }
 return 0;
}
static void n71_hex_digit(Compiler*c){
 /* EAX is 0..15, R8 points at output, RAX/R8 are scratch. */
 const unsigned char cmp[]={0x83,0xF8,0x09};
 seq(c,cmp,sizeof(cmp));
 size_t decimal=jcc(c,0x86); /* jbe */
 const unsigned char ascii_hex[]={0x83,0xC0,0x57}; /* add eax,87 */
 seq(c,ascii_hex,sizeof(ascii_hex));
 size_t store=0;n65_jump(c,&store);
 rel(c,decimal,c->n);
 const unsigned char ascii_dec[]={0x83,0xC0,0x30};
 seq(c,ascii_dec,sizeof(ascii_dec));
 rel(c,store,c->n);
 if(n64_unicode_path_mode()){
  const unsigned char wide[]={0x66,0x41,0x89,0x00,0x49,0x83,0xC0,0x02};
  seq(c,wide,sizeof(wide)); /* [r8]=ax; r8+=2 */
 }else{
  const unsigned char write[]={0x41,0x88,0x00,0x49,0xFF,0xC0};
  seq(c,write,sizeof(write)); /* [r8]=al; ++r8 */
 }
}
static void n71_temp_byte(Compiler*c,unsigned value){
 if(n64_unicode_path_mode()){
  const unsigned char wide[]={0x66,0x41,0xC7,0x00,(unsigned char)value,0,
                              0x49,0x83,0xC0,0x02};
  seq(c,wide,sizeof(wide)); /* wchar append */
 }else{
  const unsigned char op[]={0x41,0xC6,0x00,(unsigned char)value,0x49,0xFF,0xC0};
  seq(c,op,sizeof(op));
 }
}
static void n71_make_temp(Compiler*c){
 /* Enter with stack frame active and 512 bytes of added space:
  * [rsp+64..+323] temporary, [rsp+576..+835] destination copy.
  * R13=RAW destination Text, R14d=process ID, R15d=attempt 0..63.
  */
 if(n64_unicode_path_mode()){
  /* Destination is an already validated UTF-16 buffer at rsp+640.
   * Copy it as WCHAR into the 520-byte temp buffer at rsp+64.
   */
  const unsigned char setup[]={
   0x4C,0x8D,0x44,0x24,0x40,       /* lea r8,[rsp+64] */
   0x48,0x8D,0x94,0x24,0x80,0x02,0,0 /* lea rdx,[rsp+640] */
  };seq(c,setup,sizeof(setup));
  const size_t copy=c->n;
  const unsigned char read[]={
   0x66,0x8B,0x02,0x66,0x85,0xC0 /* mov ax,[rdx]; test ax,ax */
  };seq(c,read,sizeof(read));
  size_t finish=jcc(c,0x84);
  const unsigned char one[]={
   0x66,0x41,0x89,0x00, /* mov [r8],ax */
   0x48,0x83,0xC2,0x02, /* add rdx,2 */
   0x49,0x83,0xC0,0x02  /* add r8,2 */
  };seq(c,one,sizeof(one));
  jmp(c,copy);rel(c,finish,c->n);
 }else{
  const unsigned char setup[]={
   0x4C,0x8D,0x44,0x24,0x40, /* lea r8,[rsp+64] */
   0x49,0x8B,0x4D,0x00,      /* mov rcx,[r13] length */
   0x49,0x8D,0x55,0x08       /* lea rdx,[r13+8] */
  };seq(c,setup,sizeof(setup));
  const size_t copy=c->n;
  const unsigned char one[]={
   0x8A,0x02,                /* mov al,[rdx] */
   0x41,0x88,0x00,           /* mov [r8],al */
   0x48,0xFF,0xC2,           /* inc rdx */
   0x49,0xFF,0xC0,           /* inc r8 */
   0x48,0xFF,0xC9            /* dec rcx */
  };seq(c,one,sizeof(one));
  size_t repeat=jcc(c,0x85);rel(c,repeat,copy);
 }
 const char*s=".nod3tmp.";
 for(;*s;s++)n71_temp_byte(c,(unsigned char)*s);
 const unsigned char pid[]={
  0x44,0x89,0xF2,          /* mov edx,r14d */
  0xB9,0x08,0,0,0          /* mov ecx,8 */
 };seq(c,pid,sizeof(pid));
 const size_t hex_loop=c->n;
 const unsigned char nibble[]={
  0xC1,0xC2,0x04,          /* rol edx,4 */
  0x89,0xD0,               /* mov eax,edx */
  0x83,0xE0,0x0F          /* and eax,15 */
 };seq(c,nibble,sizeof(nibble));
 n71_hex_digit(c);
 const unsigned char dec[]={0xFF,0xC9}; /* dec ecx */
 seq(c,dec,sizeof(dec));
 size_t hex_again=jcc(c,0x85);rel(c,hex_again,hex_loop);
 n71_temp_byte(c,'.');
 const unsigned char high[]={
  0x44,0x89,0xF8, /* mov eax,r15d */
  0xC1,0xE8,0x04, /* shr eax,4 */
  0x83,0xE0,0x0F
 };seq(c,high,sizeof(high));n71_hex_digit(c);
 const unsigned char low[]={
  0x44,0x89,0xF8,0x83,0xE0,0x0F
 };seq(c,low,sizeof(low));n71_hex_digit(c);
 if(n64_unicode_path_mode()){
  const unsigned char zero[]={0x66,0x41,0xC7,0x00,0,0};
  seq(c,zero,sizeof(zero));
 }else{
  const unsigned char nul[]={0x41,0xC6,0x00,0x00};
  seq(c,nul,sizeof(nul));
 }
}
static void n71_delete_temp(Compiler*c){
 const unsigned char temp[]={0x48,0x8D,0x4C,0x24,0x40};
 seq(c,temp,sizeof(temp));
 n3ir34_call(c,n64_unicode_path_mode()?F88_DELETEW:F34_DELETE);
}
static void n71_restore_frame(Compiler*c){
 n35_io_frame_leave(c);
 const unsigned char restore[]={0x41,0x5F,0x41,0x5E,0x41,0x5D};
 seq(c,restore,sizeof(restore)); /* pop r15,r14,r13 */
}
static void n71_error_after_frame(Compiler*c,const N3IR31Module*m,
                                  int error,size_t*jump){
 n71_restore_frame(c);
 n65_error_payload(c,m,error);
 n65_jump(c,jump);
}
static void n71_emit_atomic(Compiler*c,const N3IR31Module*m){
 /* Operand stack [path tagged,str tagged]. */
 emit8(c,0x58);                       /* pop text tagged */
 const unsigned char data[]={0x49,0x89,0xC4};seq(c,data,sizeof(data)); /* R12 tagged */
 emit8(c,0x58);                       /* pop path */
 size_t denied=n65_nil_path_jump(c);
 n43_untag_string(c);
 const unsigned char rawpath[]={0x49,0x89,0xC5};seq(c,rawpath,sizeof(rawpath)); /* R13 raw path */
 const unsigned char data2[]={0x4C,0x89,0xE0};seq(c,data2,sizeof(data2));
 n43_untag_string(c);
 const unsigned char data3[]={0x49,0x89,0xC4,0x4C,0x89,0xE8};
 seq(c,data3,sizeof(data3));          /* R12 raw text, rax raw path */
 const unsigned char preserve[]={0x41,0x55,0x41,0x56,0x41,0x57};
 seq(c,preserve,sizeof(preserve)); /* save r13,r14,r15 */
 const unsigned char keep[]={0x49,0x89,0xC5};seq(c,keep,sizeof(keep)); /* r13=path */
 size_t bad[4];n65_try_path(c,bad);
 const unsigned char limit[]={0x48,0x81,0x38};
 seq(c,limit,sizeof(limit));u32(c,239); /* cmp qword [rax],239 */
 size_t long_path=jcc(c,0x87);
 n35_io_frame_enter(c);n64_path_copy(c);
 const unsigned char reserve[]={0x48,0x81,0xEC};
 seq(c,reserve,sizeof(reserve));u32(c,n64_unicode_path_mode()?576:512); /* separate wchar buffers, or historical narrow */
 n3ir34_call(c,F70_PID);
 const unsigned char pid[]={
  0x41,0x89,0xC6,   /* mov r14d,eax */
  0x45,0x31,0xFF    /* xor r15d,r15d */
 };seq(c,pid,sizeof(pid));
 const size_t attempt=c->n;
 n71_make_temp(c);
 const unsigned char name[]={0x48,0x8D,0x4C,0x24,0x40};
 seq(c,name,sizeof(name)); /* rcx=&private-temp */
 n64_open_path(c,0x40000000u,3u,1u); /* GENERIC_WRITE, shareRW, CREATE_NEW */
 const unsigned char invalid[]={0x48,0x83,0xF8,0xFF};
 seq(c,invalid,sizeof(invalid));
 size_t create_failed=jcc(c,0x84);
 const unsigned char set_handle[]={0x48,0x89,0xC3};seq(c,set_handle,sizeof(set_handle));
 const unsigned char write[]={
  0x48,0x89,0xD9,           /* rcx=handle */
  0x49,0x8D,0x54,0x24,0x08,/* rdx=&data[8] */
  0x45,0x8B,0x04,0x24     /* r8d=data len */
 };seq(c,write,sizeof(write));
 n35_r9_ptr(c,F34_COUNT);n35_arg5_null(c);
 n3ir34_call(c,F_WRITE);
 const unsigned char test[]={0x85,0xC0};seq(c,test,sizeof(test));
 size_t write_failed=jcc(c,0x84);
 n3ir34_mov_eax_from_count(c);
 const unsigned char count[]={0x41,0x3B,0x04,0x24};
 seq(c,count,sizeof(count));size_t short_write=jcc(c,0x85);
 const unsigned char handle[]={0x48,0x89,0xD9};
 seq(c,handle,sizeof(handle));
 n3ir34_call(c,F70_FLUSH);
 seq(c,test,sizeof(test));size_t flush_failed=jcc(c,0x84);
 seq(c,handle,sizeof(handle));
 n3ir34_call(c,F34_CLOSE);
 seq(c,test,sizeof(test));size_t close_failed=jcc(c,0x84);
 if(n64_unicode_path_mode()){
  const unsigned char rename_w[]={
   0x48,0x8D,0x4C,0x24,0x40,        /* rcx=&temporary WCHAR */
   0x48,0x8D,0x94,0x24,0x80,0x02,0,0, /* rdx=&original WCHAR (+640) */
   0x41,0xB8,0x09,0,0,0
  };seq(c,rename_w,sizeof(rename_w));
 }else{
  const unsigned char rename[]={
   0x48,0x8D,0x4C,0x24,0x40,
   0x48,0x8D,0x94,0x24,0x40,0x02,0,0,
   0x41,0xB8,0x09,0,0,0
  };seq(c,rename,sizeof(rename));
 }
 n3ir34_call(c,n64_unicode_path_mode()?F88_MOVEW:F34_MOVE);
 seq(c,test,sizeof(test));size_t replace_failed=jcc(c,0x84);
 const unsigned char value[]={
  0x49,0x8B,0x04,0x24, /* rax=[r12] byte count */
  0xF2,0x48,0x0F,0x2A,0xC0,
  0x66,0x48,0x0F,0x7E,0xC0
 };seq(c,value,sizeof(value));
 n71_restore_frame(c);
 emit8(c,0x50);
 size_t successful=0;n65_jump(c,&successful);

 /* Exclusive temporary collision. Only CREATE_NEW's file-exists errors
  * may retry, never touch a temp owned by a different writer.
  */
 rel(c,create_failed,c->n);
 n3ir34_call(c,F65_LASTERROR); /* before any further WinAPI */
 const unsigned char exists80[]={0x83,0xF8,0x50};
 seq(c,exists80,sizeof(exists80));size_t collision80=jcc(c,0x84);
 const unsigned char exists183[]={0x3D};seq(c,exists183,sizeof(exists183));u32(c,183);
 size_t collision183=jcc(c,0x84);
 size_t errors[6];int nerr=0;
 n71_error_after_frame(c,m,N65_TEMP_OPEN_FAILED,&errors[nerr++]);
 rel(c,collision80,c->n);rel(c,collision183,c->n);
 const unsigned char inc[]={0x41,0xFF,0xC7,0x41,0x83,0xFF,0x40};
 seq(c,inc,sizeof(inc)); /* inc r15d; cmp r15d,64 */
 size_t retry=jcc(c,0x82);rel(c,retry,attempt);
 n71_error_after_frame(c,m,N65_TEMP_OPEN_FAILED,&errors[nerr++]);

 /* Write or flush failure: close handle first, then delete our temp. */
 rel(c,write_failed,c->n);rel(c,short_write,c->n);rel(c,flush_failed,c->n);
 seq(c,handle,sizeof(handle));n3ir34_call(c,F34_CLOSE);
 n71_delete_temp(c);
 n71_error_after_frame(c,m,N65_WRITE_FAILED,&errors[nerr++]);
 /* Close failure: still attempt to remove private temp; no commit. */
 rel(c,close_failed,c->n);
 n71_delete_temp(c);
 n71_error_after_frame(c,m,N65_WRITE_FAILED,&errors[nerr++]);
 /* Rename failure: original destination must remain unchanged. */
 rel(c,replace_failed,c->n);
 n71_delete_temp(c);
 n71_error_after_frame(c,m,N65_REPLACE_FAILED,&errors[nerr++]);

 /* Path invalid: no filesystem call occurred; only save-register frame. */
 const size_t invalid_path=c->n;
 for(int i=0;i<(n64_checked_path_mode()?4:3);i++)rel(c,bad[i],invalid_path);
 rel(c,long_path,invalid_path);
 const unsigned char restore[]={0x41,0x5F,0x41,0x5E,0x41,0x5D};
 seq(c,restore,sizeof(restore));
 n65_error_payload(c,m,N65_INVALID_PATH);
 size_t invalid_jump=0;n65_jump(c,&invalid_jump);

 rel(c,denied,c->n);
 n65_error_payload(c,m,N65_CAPABILITY_DENIED);
 size_t denied_jump=0;n65_jump(c,&denied_jump);
 const size_t error_map=c->n;
 for(int i=0;i<nerr;i++)rel(c,errors[i],error_map);
 rel(c,invalid_jump,error_map);rel(c,denied_jump,error_map);
 n65_emit_map_result(c,m,0);
 size_t done=0;n65_jump(c,&done);
 rel(c,successful,c->n);
 n65_emit_map_result(c,m,1);
 rel(c,done,c->n);
}
#endif
