/* N3TIR64: WinAPI General file I/O for direct tagged PE64.
 * Exactly four builtin operations: read_text(path), write_text(path,text),
 * append_text(path,text), file_exists(path).
 *
 * Contract: byte-preserving, NUL-free strings; copies exactly len bytes
 * to an explicitly NUL-terminated Win64 stack buffer; max path <=259
 * bytes (CreateFileA, same ACP semantics as legacy C11 fopen on Windows).
 * read_text accepts <=4MiB (M13, General parity), rejects embedded NUL/errors.
 * write/append accept <=4MiB strings, return IEEE754 byte count.
 * file_exists returns false on any open failure.
 *
 * No additional import, CRT, data allocation, or external dependency.
 * Helpers use only existing GP34 KERNEL32 imports and tracked GP44 heap.
 * No GC runs within a builtin. Nonvolatile R12, RBX, RDI are saved by
 * the native tagged function prologue; R13 is explicitly saved for read.
 */
#ifndef NOD3_IR64_NATIVE_FILE_IO_H
#define NOD3_IR64_NATIVE_FILE_IO_H

/* IR79 hardening: CreateFileA accepts bytes in the process ANSI codepage,
 * not UTF-8. Until a full WinAPI-W conversion exists, never silently create
 * a different filename for non-ASCII UTF-8 paths. Legacy profiles unchanged.
 */
static int n64_unicode_path_mode(void){
 /* Fronte C: promoted into IR79; see n88_unicode_mode (gp29). */
 return n88_unicode_mode();
}
static int n64_strict_path_mode(void){
 return n3ir59_auto_gc_active&&n3ir76_combined_active&&
        !n64_unicode_path_mode();
}
static int n64_checked_path_mode(void){
 return n64_strict_path_mode()||n64_unicode_path_mode();
}
/* Bytes-read/written out-param for the file-I/O emitters in this
 * header and nod3_ir65/67/71/84 (this header is included first).
 * Non-thread programs keep the historical process-global F34_COUNT
 * scratch byte-for-byte. In thread programs that scratch is a race:
 * two workers (or main and a worker) in ReadFile/WriteFile at once
 * clobber each other's count and corrupt the length/truncation
 * check that follows. There the count lives at [rsp+0x30] in the
 * caller's own io frame, private to the thread's stack (same trick
 * as the concat length in n44_heap_concat): at every call site rsp
 * is the Win64 call frame, arg5 (NULL overlapped) sits at
 * [rsp+0x20], the callee shadow space is [rsp..rsp+0x1f], and any
 * path/temp/buffer area starts at [rsp+64] or beyond; the one
 * exception, read_stdin's overflow probe byte at [rsp+0x38], does
 * not collide with 0x30. CreateFile's stack args (disposition /
 * attributes / template at 0x20/0x28/0x30) are dead by the time the
 * count pointer is set. The count is read back immediately after
 * the call, before any other API call, at every site. */
static void n64_count_arg(Compiler*c){
 if(c->thread_enabled){
  const unsigned char lea[]={0x4C,0x8D,0x4C,0x24,0x30};
  seq(c,lea,sizeof(lea)); /* lea r9,[rsp+0x30] */
 }else n35_r9_ptr(c,F34_COUNT);
 n35_arg5_null(c);
}
static void n64_mov_eax_from_count(Compiler*c){
 if(c->thread_enabled){
  const unsigned char mov[]={0x8B,0x44,0x24,0x30};
  seq(c,mov,sizeof(mov)); /* mov eax,[rsp+0x30] */
 }else n3ir34_mov_eax_from_count(c);
}
/* R4.3 opt-in IR80. Input RAX=raw Text pointer. Preserve RAX, and
 * leave CF=0/ZF=0 iff strict Win32 MultiByteToWideChar reports
 * 1..259 valid UTF-16 code units. On return, JA means invalid.
 * No ambient ANSI codepage, no invalid UTF-8 replacement, no
 * allocation; fail before a filesystem API can mutate a path.
 */
static void n64_unicode_preflight(Compiler*c){
 const unsigned char save[]={0x50};seq(c,save,sizeof(save)); /* push rax */
 n35_io_frame_enter(c);
 const unsigned char args[]={
  0xB9,0xE9,0xFD,0x00,0x00, /* mov ecx,65001 CP_UTF8 */
  0xBA,0x08,0x00,0x00,0x00, /* mov edx,8 MB_ERR_INVALID_CHARS */
  0x4C,0x8D,0x40,0x08,     /* lea r8,[rax+8] */
  0x44,0x8B,0x08,          /* mov r9d,[rax] */
  0x48,0xC7,0x44,0x24,0x20,0,0,0,0, /* lpWideCharStr=NULL */
  0x48,0xC7,0x44,0x24,0x28,0,0,0,0  /* cchWideChar=0 */
 };seq(c,args,sizeof(args));
 n3ir34_call(c,F80_UTF8);
 const unsigned char saved[]={0x41,0x89,0xC2};seq(c,saved,sizeof(saved)); /* mov r10d,eax */
 n35_io_frame_leave(c);
 const unsigned char done[]={
  0x41,0x83,0xEA,0x01,      /* sub r10d,1; zero=>UINT_MAX */
  0x41,0x81,0xFA,0x02,0x01,0,0, /* cmp r10d,258 */
  0x58                       /* pop rax; flags unchanged */
 };seq(c,done,sizeof(done));
}
static void n64_validate_path(Compiler*c){
 /* Input RAX = RAW Text*. Output RAX unchanged.
  * Reject embedded NUL, empty strings and >259 bytes.
  * Never read the byte immediately after the payload: managed Text
  * has no allocation contract for that extra byte.
  */
 const unsigned char setup[]={
  0x48,0x8B,0x08,           /* mov rcx,[rax] length */
  0x48,0x85,0xC9           /* test rcx,rcx */
 };seq(c,setup,sizeof(setup));
 failure(c,0x84); /* empty path */
 const unsigned char limit[]={0x48,0x81,0xF9};
 seq(c,limit,sizeof(limit));u32(c,259);
 failure(c,0x87); /* JA >259 */
 const unsigned char bytes[]={0x48,0x8D,0x50,0x08}; /* lea rdx,[rax+8] */
 seq(c,bytes,sizeof(bytes));
 const size_t loop=c->n;
 const unsigned char scan[]={
  0x80,0x3A,0x00,         /* cmp byte [rdx],0 */
 };seq(c,scan,sizeof(scan));
 failure(c,0x84); /* embedded zero */
 if(n64_strict_path_mode()){
  /* cmp byte [rdx],0x80; JAE => non-ASCII UTF-8 cannot be
   * passed to ANSI CreateFileA without an unintended filename. */
  const unsigned char ascii[]={0x80,0x3A,0x80};
  seq(c,ascii,sizeof(ascii));failure(c,0x83);
 }
 const unsigned char step[]={
  0x48,0xFF,0xC2,         /* inc rdx */
  0x48,0xFF,0xC9          /* dec rcx */
 };seq(c,step,sizeof(step));
 size_t more=jcc(c,0x85);rel(c,more,loop);
 if(n64_unicode_path_mode()){
  n64_unicode_preflight(c);
  failure(c,0x87); /* JA: malformed UTF-8 or >259 UTF-16 units */
 }
 /* RAX remains the raw Text pointer; the caller must create a
  * NUL-terminated stack copy before calling CreateFileA.
  */
}
static void n64_path_copy_mode(Compiler*c,int wide){
 if(wide&&n64_unicode_path_mode()){
  /* IR80 WinAPI-W: shadow [rsp..+63], wchar_t[260] at +64.
   * Managed string is length-prefixed UTF-8, not implicitly NUL.
   * The independent preflight has already validated UTF-8 and length.
   */
  const unsigned char reserve[]={0x48,0x81,0xEC,0x60,0x02,0,0};
  seq(c,reserve,sizeof(reserve)); /* sub rsp,608, 16-byte aligned */
  const unsigned char args[]={
   0xB9,0xE9,0xFD,0,0,      /* mov ecx,65001 */
   0xBA,0x08,0,0,0,         /* mov edx,MB_ERR_INVALID_CHARS */
   0x4C,0x8D,0x40,0x08,    /* lea r8,[rax+8] */
   0x44,0x8B,0x08,         /* mov r9d,[rax] */
   0x4C,0x8D,0x54,0x24,0x40, /* lea r10,[rsp+64] */
   0x4C,0x89,0x54,0x24,0x20, /* mov [rsp+32],r10 */
   0xC7,0x44,0x24,0x28,0x04,0x01,0,0 /* cchWideChar=260 */
  };seq(c,args,sizeof(args));
  n3ir34_call(c,F80_UTF8);
  const unsigned char check[]={0x85,0xC0};seq(c,check,sizeof(check));
  failure(c,0x84); /* validated input must never fail during conversion */
  const unsigned char capacity[]={0x3D,0x03,0x01,0,0};seq(c,capacity,sizeof(capacity)); /* cmp eax,259 */
  failure(c,0x87);
  const unsigned char terminated[]={
   0x66,0xC7,0x44,0x44,0x40,0,0, /* mov word [rsp+rax*2+64],0 */
   0x48,0x8D,0x4C,0x24,0x40 /* lea rcx,[rsp+64] */
  };seq(c,terminated,sizeof(terminated));
  return;
 }
 /* Called AFTER n35_io_frame_enter() with RAX=raw Text.
  * Reserve 272 additional bytes (16-byte aligned).  The Win64 call
  * shadow space occupies [rsp..rsp+63], path buffer [rsp+64..323].
  * n35_io_frame_leave() restores RSP directly from RDI.
  * No byte outside the managed input is accessed.
  */
 const unsigned char reserve[]={0x48,0x81,0xEC,0x10,0x01,0x00,0x00};
 seq(c,reserve,sizeof(reserve));
 const unsigned char prep[]={
  0x48,0x8B,0x08,                /* mov rcx,[rax] length */
  0x48,0x8D,0x50,0x08,           /* lea rdx,[rax+8] source */
  0x4C,0x8D,0x44,0x24,0x40       /* lea r8,[rsp+64] destination */
 };seq(c,prep,sizeof(prep));
 const size_t copy=c->n;
 const unsigned char iter[]={
  0x44,0x8A,0x0A,                /* mov r9b,[rdx] */
  0x45,0x88,0x08,                /* mov [r8],r9b */
  0x48,0xFF,0xC2,                /* inc rdx */
  0x49,0xFF,0xC0,                /* inc r8 */
  0x48,0xFF,0xC9                 /* dec rcx */
 };seq(c,iter,sizeof(iter));
 size_t again=jcc(c,0x85);rel(c,again,copy);
 const unsigned char terminated[]={
  0x41,0xC6,0x00,0x00,          /* mov byte [r8],0 */
  0x48,0x8D,0x4C,0x24,0x40      /* lea rcx,[rsp+64] */
 };seq(c,terminated,sizeof(terminated));
}
static void n64_path_copy(Compiler*c){n64_path_copy_mode(c,1);}
/* ANSI copy for the env-name surface: GetEnvironmentVariableA must
 * never receive the UTF-16 buffer (it would see a 1-char name).
 * Fronte C audit find, previously latent in IR80. */
static void n64_path_copy_narrow(Compiler*c){n64_path_copy_mode(c,0);}
static void n64_open_path(Compiler*c,uint32_t access,uint32_t share,uint32_t disposition){
 /* RCX points to NUL-terminated path; must already be in aligned
  * n35_io_frame_enter() shadow frame.
  */
 emit8(c,0xBA);u32(c,access); /* mov edx,desired access */
 emit8(c,0x41);emit8(c,0xB8);u32(c,share); /* mov r8d,share mode */
 const unsigned char security[]={0x45,0x31,0xC9};seq(c,security,sizeof(security));
 const unsigned char disp[]={0x48,0xC7,0x44,0x24,0x20};
 seq(c,disp,sizeof(disp));u32(c,disposition);
 const unsigned char attrs[]={0x48,0xC7,0x44,0x24,0x28};
 seq(c,attrs,sizeof(attrs));u32(c,0x80);
 const unsigned char template_handle[]={0x48,0xC7,0x44,0x24,0x30};
 seq(c,template_handle,sizeof(template_handle));u32(c,0);
 n3ir34_call(c,n64_unicode_path_mode()?F88_CREATEW:F34_CREATE);
}
static void n64_check_open(Compiler*c){
 const unsigned char invalid[]={0x48,0x83,0xF8,0xFF};
 seq(c,invalid,sizeof(invalid));failure(c,0x84);
 const unsigned char save[]={0x48,0x89,0xC3}; /* mov rbx,rax handle */
 seq(c,save,sizeof(save));
}
static void n64_close(Compiler*c){
 const unsigned char handle[]={0x48,0x89,0xD9};seq(c,handle,sizeof(handle));
 n3ir34_call(c,F34_CLOSE);
 n35_test_ok(c);
}
static void n64_emit_write(Compiler*c,int append){
 /* Physical stack: [path(str),data(str)].
  * R12=RAW data, RBX=WinAPI handle after open.
  */
 emit8(c,0x58);n43_untag_string(c);
 const unsigned char payload[]={0x49,0x89,0xC4};seq(c,payload,sizeof(payload));
 emit8(c,0x58);n43_untag_string(c);n64_validate_path(c);
 n35_io_frame_enter(c);n64_path_copy(c);
 n64_open_path(c,append?4u:0x40000000u,1u,append?4u:2u);
 n64_check_open(c);
 const unsigned char args[]={
  0x48,0x89,0xD9,        /* mov rcx,rbx handle */
  0x49,0x8D,0x54,0x24,0x08, /* lea rdx,[r12+8] */
  0x45,0x8B,0x04,0x24    /* mov r8d,[r12] byte count */
 };seq(c,args,sizeof(args));
 n64_count_arg(c);
 n3ir34_call(c,F_WRITE);n35_test_ok(c);
 n64_mov_eax_from_count(c);
 const unsigned char verify[]={0x41,0x3B,0x04,0x24}; /* cmp eax,[r12] */
 seq(c,verify,sizeof(verify));failure(c,0x85);
 n64_close(c);
 n35_io_frame_leave(c);
 const unsigned char length[]={0x49,0x8B,0x04,0x24};seq(c,length,sizeof(length));
 const unsigned char to_num[]={
  0xF2,0x48,0x0F,0x2A,0xC0, /* cvtsi2sd xmm0,rax */
  0x66,0x48,0x0F,0x7E,0xC0, /* movq rax,xmm0 */
  0x50                     /* push boxed numeric result */
 };seq(c,to_num,sizeof(to_num));
}
static void n64_emit_read(Compiler*c){
 /* Physical stack: [path(str)]; R13 saved around operation.
  * File size is bounded to the native 4MiB text capacity (M13),
  * matching General C11's read_text() ceiling.
  */
 emit8(c,0x58);n43_untag_string(c);n64_validate_path(c);
 const unsigned char preserve[]={0x41,0x55};seq(c,preserve,sizeof(preserve)); /* push r13 */
 n35_io_frame_enter(c);n64_path_copy(c);
 n64_open_path(c,0x80000000u,3u,3u); /* GENERIC_READ, share RW, OPEN_EXISTING */
 n64_check_open(c);
 const unsigned char size_args[]={0x48,0x89,0xD9,0x31,0xD2};
 seq(c,size_args,sizeof(size_args)); /* rcx=handle; edx=NULL */
 n3ir34_call(c,F34_SIZE);
 const unsigned char max[]={0x3D};seq(c,max,sizeof(max));
 u32(c,N43_TEXT_CAPACITY);failure(c,0x87); /* JA: >4MiB, error sentinel too */
 const unsigned char saved_size[]={0x49,0x89,0xC5};seq(c,saved_size,sizeof(saved_size));
 n35_io_frame_leave(c);
 const unsigned char allocsize[]={
  0x4C,0x89,0xE8,       /* mov rax,r13 */
  0x48,0x83,0xC0,0x08 /* add rax,8 header */
 };seq(c,allocsize,sizeof(allocsize));
 n35_io_frame_enter(c);n44_allocate(c);n35_io_frame_leave(c);
 const unsigned char newtext[]={
  0x49,0x89,0xC4,       /* mov r12,rax */
  0x4D,0x89,0x2C,0x24   /* mov [r12],r13 */
 };seq(c,newtext,sizeof(newtext));
 n35_io_frame_enter(c);
 const unsigned char args[]={
  0x48,0x89,0xD9,       /* mov rcx,rbx handle */
  0x49,0x8D,0x54,0x24,0x08,/* lea rdx,[r12+8] */
  0x45,0x89,0xE8       /* mov r8d,r13d byte count */
 };seq(c,args,sizeof(args));
 n64_count_arg(c);
 n3ir34_call(c,F34_READ);n35_test_ok(c);
 n64_mov_eax_from_count(c);
 const unsigned char cmp[]={0x44,0x39,0xE8}; /* cmp eax,r13d */
 seq(c,cmp,sizeof(cmp));failure(c,0x85);
 n64_close(c);n35_io_frame_leave(c);
 /* Reject NUL within file bytes; allocated bytes after length are
  * zero-filled by managed allocator. This matches General C11.
  */
 const unsigned char scan_setup[]={
  0x4C,0x89,0xE9,       /* mov rcx,r13 (remaining count) */
  0x49,0x8D,0x54,0x24,0x08,/* lea rdx,[r12+8] */
  0x48,0x85,0xC9       /* test rcx,rcx */
 };seq(c,scan_setup,sizeof(scan_setup));
 size_t empty=jcc(c,0x84);
 const size_t loop=c->n;
 const unsigned char check[]={0x80,0x3A,0x00};seq(c,check,sizeof(check));
 failure(c,0x84);
 const unsigned char step[]={0x48,0xFF,0xC2,0x48,0xFF,0xC9};
 seq(c,step,sizeof(step));
 size_t again=jcc(c,0x85);rel(c,again,loop);
 rel(c,empty,c->n);
 const unsigned char result[]={0x4C,0x89,0xE0};seq(c,result,sizeof(result));
 n43_or_tag(c,N43_STR);
 emit8(c,0x41);emit8(c,0x5D); /* restore caller R13 */
 emit8(c,0x50);
}
static void n64_emit_exists(Compiler*c){
 emit8(c,0x58);                       /* pop path */
 {const unsigned char cmpnil[]={0x49,0xBA};seq(c,cmpnil,sizeof(cmpnil));}
 u64(c,N43_NIL);
 {const unsigned char cmp[]={0x4C,0x39,0xD0};seq(c,cmp,sizeof(cmp));}
 size_t denied=jcc(c,0x84);           /* capability-denied nil: false */
 n43_untag_string(c);
 /* fopen("") and paths beyond the narrow Win32 limit report false,
  * not a General runtime error. Other invalid encodings still fail.
  */
 const unsigned char len[]={0x48,0x8B,0x08,0x48,0x85,0xC9};
 seq(c,len,sizeof(len)); /* mov rcx,[rax]; test rcx,rcx */
 size_t invalid_empty=jcc(c,0x84);
 const unsigned char maximum[]={0x48,0x81,0xF9};
 seq(c,maximum,sizeof(maximum));u32(c,259);
 size_t invalid_long=jcc(c,0x87);
 /* ASCII-only fail-closed preview: file_exists(non-ASCII UTF-8)
  * returns false instead of opening a mojibake alias via CreateFileA.
  * Strict mode is IR79 only; no historical emitter byte change.
  */
 size_t invalid_nonascii=0;
 if(n64_strict_path_mode()){
  const unsigned char ptr[]={0x48,0x8D,0x50,0x08};
  seq(c,ptr,sizeof(ptr));
  const size_t ascii_loop=c->n;
  const unsigned char cmp[]={0x80,0x3A,0x80};
  seq(c,cmp,sizeof(cmp));
  invalid_nonascii=jcc(c,0x83);
  const unsigned char advance[]={0x48,0xFF,0xC2,0x48,0xFF,0xC9};
  seq(c,advance,sizeof(advance));
  size_t more=jcc(c,0x85);rel(c,more,ascii_loop);
 }
 size_t invalid_utf8=0;
 if(n64_unicode_path_mode()){
  n64_unicode_preflight(c);
  invalid_utf8=jcc(c,0x87);
 }
 n64_validate_path(c);
 n35_io_frame_enter(c);n64_path_copy(c);
 n64_open_path(c,0x80000000u,3u,3u);
 const unsigned char invalid[]={0x48,0x83,0xF8,0xFF};
 seq(c,invalid,sizeof(invalid));
 size_t absent=jcc(c,0x84);
 const unsigned char handle[]={0x48,0x89,0xC3};seq(c,handle,sizeof(handle));
 n64_close(c);
 n35_io_frame_leave(c);
 n43_push_u64(c,N43_BOOL+1);
 emit8(c,0xE9);size_t done=c->n;u32(c,0);
 rel(c,absent,c->n);
 n35_io_frame_leave(c);
 rel(c,denied,c->n);
 rel(c,invalid_empty,c->n);
 rel(c,invalid_long,c->n);
 if(n64_strict_path_mode())rel(c,invalid_nonascii,c->n);
 if(n64_unicode_path_mode())rel(c,invalid_utf8,c->n);
 n43_push_u64(c,N43_BOOL);
 rel(c,done,c->n);
}
#endif
