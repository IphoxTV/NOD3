/* M13 binary file I/O for direct PE64 IR79/IR80:
 * try_read_bytes(path) -> result map, value = list of num 0..255;
 * try_write_bytes(path, list) -> result map, value = bytes written.
 * Same contract as the General runtime: arbitrary bytes including
 * NUL, cap 1,000,000 bytes (the list entry cap on both backends),
 * every element validated before the file is opened (an invalid
 * byte never truncates), wrong argument types are fatal runtime
 * errors, invalid elements are the defined error "invalid_byte".
 * Path handling reuses n65_try_path + n64_path_copy, so IR80 gets
 * Unicode paths exactly like try_read_text. No new imports.
 *
 * Register contract follows nod3_ir83_network.h: arguments stay on
 * the evaluation stack, R13 is saved on entry, RBX/R12/R13 are
 * scratch (callee-saved across WinAPI calls), RDI holds the
 * evaluation-stack pointer while an io frame is active. */
#ifndef NOD3_IR84_BYTES_H
#define NOD3_IR84_BYTES_H

#define N84_BYTES_MAX 1000000u

/* ---- try_write_bytes(path, bytes) ---- */
static void n84_emit_try_write_bytes(Compiler*c,const N3IR31Module*m){
 size_t jumps[24];int nj=0;
 size_t bad_byte[16];int nbad_byte=0;
 size_t bad_path[4];
 const int shift=n64_unicode_path_mode()?608:272;
 N82_BYTES(c,0x41,0x55);                    /* push r13 */
 /* path [rsp+16]: nil = capability denied, else raw string */
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x10);
 size_t denied=n65_nil_path_jump(c);
 n43_untag_string(c);                       /* fatal if not str */
 N82_BYTES(c,0x48,0x89,0x44,0x24,0x10);
 n65_try_path(c,bad_path);
 /* bytes [rsp+8]: raw list head, total cap, element validation */
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x08);
 n45_untag_list(c);                         /* fatal if not list */
 N82_BYTES(c,0x48,0x89,0x44,0x24,0x08);
 N82_BYTES(c,0x48,0x8B,0x80);u32(c,N48_LIST_TOTAL_OFFSET);
 N82_BYTES(c,0x48,0x3D);u32(c,N84_BYTES_MAX);
 size_t too_large=jcc(c,0x87);              /* ja */
 /* validate: R12=segment, RBX=used, R13=index */
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x08,      /* rax=head */
             0x49,0x89,0xC4);               /* mov r12,rax */
 const size_t vseg=c->n;
 N82_BYTES(c,0x49,0x8B,0x1C,0x24,          /* mov rbx,[r12] used */
             0x4D,0x31,0xED);               /* xor r13,r13 */
 const size_t vcell=c->n;
 N82_BYTES(c,0x49,0x39,0xDD);               /* cmp r13,rbx */
 size_t vseg_done=jcc(c,0x83);              /* jae */
 N82_BYTES(c,0x4B,0x8B,0x44,0xEC,0x10);     /* mov rax,[r12+r13*8+16] */
 n83_int_param(c,0,255,bad_byte,&nbad_byte);
 N82_BYTES(c,0x49,0xFF,0xC5);               /* inc r13 */
 jmp(c,vcell);
 rel(c,vseg_done,c->n);
 N82_BYTES(c,0x49,0x8B,0x44,0x24,0x08);     /* mov rax,[r12+8] next */
 N82_BYTES(c,0x48,0x85,0xC0);
 size_t validated=jcc(c,0x84);              /* je: end of chain */
 emit8(c,0x49);emit8(c,0xBA);u64(c,N43_LO48);
 N82_BYTES(c,0x4C,0x21,0xD0,                /* and rax,r10 */
             0x49,0x89,0xC4);               /* mov r12,rax */
 jmp(c,vseg);
 rel(c,validated,c->n);
 size_t ok=0;n82_jump(c,&ok);
 {size_t s[1]={denied};
  n83_error_block(c,m,2,N65_CAPABILITY_DENIED,s,1,jumps,&nj);}
 n83_error_block(c,m,2,
  n64_checked_path_mode()?N65_INVALID_PATH:N65_OPEN_FAILED,
  bad_path,n64_checked_path_mode()?4:3,jumps,&nj);
 {size_t s[1]={too_large};
  n83_error_block(c,m,2,N65_TOO_LARGE,s,1,jumps,&nj);}
 n83_error_block(c,m,2,N65_INVALID_BYTE,bad_byte,nbad_byte,jumps,&nj);
 rel(c,ok,c->n);
 /* frame: handle 64, total 72, buffer 1024..9215 (8192 bytes).
  * After n64_path_copy rsp drops by `shift`; slot/buffer
  * displacements below include it. Eval via rdi: [rdi]=saved,
  * [rdi+8]=raw list, [rdi+16]=raw path. */
 n35_io_frame_enter(c);
 N82_BYTES(c,0x48,0x89,0xE0);               /* rax=rsp */
 const size_t probe=c->n;
 N82_BYTES(c,0x48,0x2D);u32(c,4096);
 N82_BYTES(c,0x80,0x08,0x00);
 N82_BYTES(c,0x48,0x8D,0x8C,0x24);u32(c,(uint32_t)-9728);
 N82_BYTES(c,0x48,0x39,0xC8);
 size_t probe_more=jcc(c,0x87);rel(c,probe_more,probe);
 n82_sub_rsp(c,9728);
 N82_BYTES(c,0x48,0x8B,0x47,0x08);          /* rax=head */
 N82_BYTES(c,0x48,0x8B,0x80);u32(c,N48_LIST_TOTAL_OFFSET);
 n82_mov_rsp_rax(c,72);                     /* total */
 N82_BYTES(c,0x48,0x8B,0x47,0x10);          /* rax=raw path */
 n64_path_copy(c);                          /* rcx=path buffer */
 n64_open_path(c,0x40000000u,1u,2u);        /* write, CREATE_ALWAYS */
 N82_BYTES(c,0x48,0x83,0xF8,0xFF);
 size_t open_bad=jcc(c,0x84);
 n82_mov_rsp_rax(c,(uint32_t)(64+shift));    /* handle */
 /* convert+write loop: RBX=segment, R12=index, R13=buffer fill */
 N82_BYTES(c,0x48,0x8B,0x5F,0x08,           /* mov rbx,[rdi+8] head */
             0x4D,0x31,0xE4,                /* xor r12,r12 */
             0x4D,0x31,0xED);               /* xor r13,r13 */
 const size_t wseg=c->n;
 N82_BYTES(c,0x48,0x8B,0x03,                /* mov rax,[rbx] used */
             0x49,0x39,0xC4);               /* cmp r12,rax */
 size_t wseg_done=jcc(c,0x83);
 N82_BYTES(c,0x4A,0x8B,0x44,0xE3,0x10,      /* mov rax,[rbx+r12*8+16] */
             0x66,0x48,0x0F,0x6E,0xC0,      /* movq xmm0,rax */
             0xF2,0x48,0x0F,0x2C,0xC0);     /* cvttsd2si eax,xmm0 */
 n82_lea_rdx_rsp(c,(uint32_t)(1024+shift));
 N82_BYTES(c,0x42,0x88,0x04,0x2A,           /* mov [rdx+r13],al */
             0x49,0xFF,0xC4,                /* inc r12 */
             0x49,0xFF,0xC5,                /* inc r13 */
             0x49,0x81,0xFD);u32(c,8192);   /* cmp r13,8192 */
 size_t not_full=jcc(c,0x85);               /* jne */
 /* flush full buffer */
 n82_mov_rcx_rsp(c,(uint32_t)(64+shift));
 n82_lea_rdx_rsp(c,(uint32_t)(1024+shift));
 N82_BYTES(c,0x45,0x89,0xE8);               /* mov r8,r13 */
 n35_r9_ptr(c,F34_COUNT);n35_arg5_null(c);
 n3ir34_call(c,F_WRITE);
 N82_BYTES(c,0x85,0xC0);
 size_t flush_bad=jcc(c,0x84);
 n3ir34_mov_eax_from_count(c);
 N82_BYTES(c,0x4C,0x39,0xE8);               /* cmp rax,r13 */
 size_t flush_short=jcc(c,0x85);
 N82_BYTES(c,0x4D,0x31,0xED);               /* xor r13,r13 */
 rel(c,not_full,c->n);
 jmp(c,wseg);
 rel(c,wseg_done,c->n);
 N82_BYTES(c,0x48,0x8B,0x43,0x08,           /* mov rax,[rbx+8] next */
             0x48,0x85,0xC0);
 size_t wdone=jcc(c,0x84);
 emit8(c,0x49);emit8(c,0xBA);u64(c,N43_LO48);
 N82_BYTES(c,0x4C,0x21,0xD0,                /* and rax,r10 */
             0x48,0x89,0xC3,                /* mov rbx,rax */
             0x4D,0x31,0xE4);               /* xor r12,r12 */
 jmp(c,wseg);
 rel(c,wdone,c->n);
 /* flush partial buffer, if any */
 N82_BYTES(c,0x4D,0x85,0xED);               /* test r13,r13 */
 size_t no_partial=jcc(c,0x84);
 n82_mov_rcx_rsp(c,(uint32_t)(64+shift));
 n82_lea_rdx_rsp(c,(uint32_t)(1024+shift));
 N82_BYTES(c,0x45,0x89,0xE8);
 n35_r9_ptr(c,F34_COUNT);n35_arg5_null(c);
 n3ir34_call(c,F_WRITE);
 N82_BYTES(c,0x85,0xC0);
 size_t partial_bad=jcc(c,0x84);
 n3ir34_mov_eax_from_count(c);
 N82_BYTES(c,0x4C,0x39,0xE8);
 size_t partial_short=jcc(c,0x85);
 rel(c,no_partial,c->n);
 n82_mov_rcx_rsp(c,(uint32_t)(64+shift));
 n3ir34_call(c,F34_CLOSE);
 N82_BYTES(c,0x85,0xC0);
 size_t close_bad=jcc(c,0x84);
 n82_mov_rax_rsp(c,(uint32_t)(72+shift));    /* total */
 N82_BYTES(c,0xF2,0x48,0x0F,0x2A,0xC0,
             0x66,0x48,0x0F,0x7E,0xC0);
 size_t success=0;
 n83_frame_success(c,2,&success);
 {size_t s[1]={open_bad};
  n83_frame_error_block(c,m,2,N65_OPEN_FAILED,s,1,jumps,&nj);}
 rel(c,flush_bad,c->n);rel(c,flush_short,c->n);
 rel(c,partial_bad,c->n);rel(c,partial_short,c->n);
 n82_mov_rcx_rsp(c,(uint32_t)(64+shift));
 n3ir34_call(c,F34_CLOSE);
 size_t write_jump=0;n82_jump(c,&write_jump);
 {size_t s[2]={write_jump,close_bad};
  n83_frame_error_block(c,m,2,N65_WRITE_FAILED,s,2,jumps,&nj);}
 n82_finish(c,m,success,jumps,nj);
}

/* ---- try_read_bytes(path) ---- */
static void n84_emit_try_read_bytes(Compiler*c,const N3IR31Module*m){
 size_t jumps[24];int nj=0;
 size_t bad_path[4];
 N82_BYTES(c,0x41,0x55);                    /* push r13 */
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x08);     /* path [rsp+8] */
 size_t denied=n65_nil_path_jump(c);
 n43_untag_string(c);
 N82_BYTES(c,0x48,0x89,0x44,0x24,0x08);
 n65_try_path(c,bad_path);
 size_t ok=0;n82_jump(c,&ok);
 {size_t s[1]={denied};
  n83_error_block(c,m,1,N65_CAPABILITY_DENIED,s,1,jumps,&nj);}
 n83_error_block(c,m,1,
  n64_checked_path_mode()?N65_INVALID_PATH:N65_NOT_FOUND,
  bad_path,n64_checked_path_mode()?4:3,jumps,&nj);
 rel(c,ok,c->n);
 /* RBX=file handle, R13=file size, R12=byte buffer. */
 n35_io_frame_enter(c);
 N82_BYTES(c,0x48,0x8B,0x47,0x08);          /* rax=raw path */
 n64_path_copy(c);
 n64_open_path(c,0x80000000u,3u,3u);        /* read, OPEN_EXISTING */
 N82_BYTES(c,0x48,0x83,0xF8,0xFF);
 size_t open_bad=jcc(c,0x84);
 N82_BYTES(c,0x48,0x89,0xC3);               /* mov rbx,rax handle */
 N82_BYTES(c,0x48,0x89,0xD9,0x31,0xD2);     /* rcx=handle, edx=0 */
 n3ir34_call(c,F34_SIZE);
 emit8(c,0x3D);u32(c,N84_BYTES_MAX);        /* cmp eax,1000000 */
 size_t too_large=jcc(c,0x87);              /* ja */
 N82_BYTES(c,0x41,0x89,0xC5);               /* mov r13d,eax size */
 n35_io_frame_leave(c);
 /* budget: list storage ~16 bytes/element + result reserve */
 N82_BYTES(c,0x4C,0x8B,0x15);fix(c,F36_USED,0); /* mov r10,[used] */
 N82_BYTES(c,0x4C,0x89,0xE8,                /* mov rax,r13 */
             0x48,0xC1,0xE0,0x04,           /* shl rax,4 */
             0x49,0x01,0xC2,                /* add r10,rax */
             0x49,0x81,0xC2);u32(c,8192);   /* add r10,8192 */
 N82_BYTES(c,0x49,0x81,0xFA);u32(c,N36_TOTAL_BUDGET);
 size_t budget_bad=jcc(c,0x87);             /* ja */
 N82_BYTES(c,0x4C,0x89,0xE8,                /* mov rax,r13 */
             0x48,0x83,0xC0,0x08);          /* add rax,8 header */
 n35_io_frame_enter(c);n44_allocate(c);n35_io_frame_leave(c);
 N82_BYTES(c,0x49,0x89,0xC4,                /* mov r12,rax buffer */
             0x4D,0x89,0x2C,0x24);          /* mov [r12],r13 length */
 n35_io_frame_enter(c);
 N82_BYTES(c,0x48,0x89,0xD9,                /* rcx=handle */
             0x49,0x8D,0x54,0x24,0x08,      /* lea rdx,[r12+8] */
             0x45,0x89,0xE8);               /* mov r8,r13 */
 n35_r9_ptr(c,F34_COUNT);n35_arg5_null(c);
 n3ir34_call(c,F34_READ);
 N82_BYTES(c,0x85,0xC0);
 size_t read_bad=jcc(c,0x84);
 n3ir34_mov_eax_from_count(c);
 N82_BYTES(c,0x4C,0x39,0xE8);               /* cmp rax,r13 */
 size_t short_read=jcc(c,0x85);
 N82_BYTES(c,0x48,0x89,0xD9);
 n3ir34_call(c,F34_CLOSE);
 N82_BYTES(c,0x85,0xC0);
 size_t close_bad=jcc(c,0x84);
 n35_io_frame_leave(c);
 /* Build the byte list: stack [path,saved,buffer,size,index],
  * then the list on top. No GC safepoint runs inside a builtin,
  * so the raw buffer pointer on the stack is safe. */
 N82_BYTES(c,0x41,0x54,                     /* push r12 buffer */
             0x41,0x55,                     /* push r13 size */
             0x6A,0x00);                    /* push 0 index */
 n45_new_list(c,0);                         /* pushes empty list */
 const size_t build=c->n;
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x08,      /* rax=[rsp+8] index */
             0x48,0x3B,0x44,0x24,0x10);     /* cmp rax,[rsp+16] size */
 size_t built=jcc(c,0x83);                  /* jae */
 N82_BYTES(c,0x48,0x8B,0x4C,0x24,0x18,      /* rcx=[rsp+24] buffer */
             0x0F,0xB6,0x44,0x01,0x08,      /* movzx eax,byte[rcx+rax+8] */
             0xF2,0x48,0x0F,0x2A,0xC0,      /* cvtsi2sd xmm0,rax */
             0x66,0x48,0x0F,0x7E,0xC0);     /* movq rax,xmm0 */
 emit8(c,0x50);                             /* push byte value */
 n45_list_push(c);                          /* [..,list] again */
 N82_BYTES(c,0x48,0xFF,0x44,0x24,0x08);     /* inc qword[rsp+8] */
 jmp(c,build);
 rel(c,built,c->n);
 emit8(c,0x58);                             /* pop list */
 N82_BYTES(c,0x48,0x83,0xC4,0x18,           /* drop index/size/buffer */
             0x41,0x5D,                     /* pop r13 */
             0x48,0x83,0xC4,0x08);          /* drop path */
 emit8(c,0x50);                             /* push payload list */
 size_t success=0;n82_jump(c,&success);
 rel(c,open_bad,c->n);
 n3ir34_call(c,F65_LASTERROR);
 N82_BYTES(c,0x83,0xF8,0x02);               /* cmp eax,2 */
 size_t missing2=jcc(c,0x84);
 N82_BYTES(c,0x83,0xF8,0x03);               /* cmp eax,3 */
 size_t missing3=jcc(c,0x84);
 size_t open_jump=0;n82_jump(c,&open_jump);
 {size_t s[2]={missing2,missing3};
  n83_frame_error_block(c,m,1,N65_NOT_FOUND,s,2,jumps,&nj);}
 {size_t s[1]={open_jump};
  n83_frame_error_block(c,m,1,N65_OPEN_FAILED,s,1,jumps,&nj);}
 rel(c,too_large,c->n);
 N82_BYTES(c,0x48,0x89,0xD9);
 n3ir34_call(c,F34_CLOSE);
 size_t large_jump=0;n82_jump(c,&large_jump);
 {size_t s[1]={large_jump};
  n83_frame_error_block(c,m,1,N65_TOO_LARGE,s,1,jumps,&nj);}
 rel(c,budget_bad,c->n);                    /* no frame active */
 n35_io_frame_enter(c);
 N82_BYTES(c,0x48,0x89,0xD9);
 n3ir34_call(c,F34_CLOSE);
 size_t budget_jump=0;n82_jump(c,&budget_jump);
 {size_t s[1]={budget_jump};
  n83_frame_error_block(c,m,1,N65_MEMORY_BUDGET,s,1,jumps,&nj);}
 rel(c,read_bad,c->n);rel(c,short_read,c->n);
 N82_BYTES(c,0x48,0x89,0xD9);
 n3ir34_call(c,F34_CLOSE);
 size_t read_jump=0;n82_jump(c,&read_jump);
 {size_t s[2]={read_jump,close_bad};
  n83_frame_error_block(c,m,1,N65_READ_FAILED,s,2,jumps,&nj);}
 n82_finish(c,m,success,jumps,nj);
}
#endif
