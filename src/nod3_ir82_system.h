/* M9 system builtins for direct PE64 IR79: filesystem, environment,
 * time, process, capability root checks. Hand-emitted x64 following the
 * n64/n65/n68 patterns: Win64 shadow frame via n35_io_frame_enter,
 * path validation via n65_try_path (ANSI, <=259 bytes, non-ASCII
 * rejected in strict IR79 mode = declared divergence class 1),
 * result maps via n65_emit_map_result. Imports are opt-in per builtin
 * (N82_IMPORT_* bitmask in image_pe). IR80 does not include these
 * ANSI system operations yet (declared in docs/TARGETS.md).
 *
 * Register contract inside these emitters: RBX/R12/R13 are scratch
 * (RBX/R12 saved by the function prologue, R13 explicitly saved when
 * used as scratch). RDI holds the evaluation-stack pointer while an
 * io frame is active. No GC runs inside a builtin; values that must
 * survive allocation stay on the evaluation stack.
 */
#ifndef NOD3_IR82_SYSTEM_H
#define NOD3_IR82_SYSTEM_H

static int n82_uses(const N3IR31Module*m,int arg){
 for(int f=0;f<m->count;f++)for(int i=0;i<m->functions[f].count;i++){
  const N3IR31Op op=m->functions[f].ops[i];
  if(op.op==I38_BUILTIN&&op.arg==arg)return 1;
 }
 return 0;
}
static int n82_cap_roots(const N3IR31Module*m,int kind){
 return m->graph_parser?m->graph_parser->cap_nroots[kind]:0;
}
static int n82_graph_slots(const N3IR31Module*m){
 int slots=0;
 for(int gi=0;gi<m->graph_count;gi++)
  slots+=m->graph_parser->graphs[gi].mod->node_count+2;
 return slots;
}
static int n82_cap_root_slot(const N3IR31Module*m,int kind,int index){
 int at=m->text_literals+N43_PRIVATE_LITERALS+2*m->record_count+
        n65_literal_budget(m)+n82_graph_slots(m);
 if(kind)at+=n82_cap_roots(m,0);
 return at+index;
}
static void n82_register_literals(Compiler*c,const N3IR31Module*m){
 for(int kind=0;kind<2;kind++)
  for(int i=0;i<n82_cap_roots(m,kind);i++){
   const char*root=m->graph_parser->cap_roots[kind][i];
   const size_t n=strlen(root);
   const int slot=n82_cap_root_slot(m,kind,i);
   if(slot>=N35_TEXT_LITERALS){bad(c,"capability root literal overflow");return;}
   c->text_literal[slot].len=(uint32_t)n;
   memcpy(c->text_literal[slot].bytes,root,n);
   if(c->text_literals<=slot)c->text_literals=slot+1;
  }
}
static void n82_enable_imports(Compiler*c,const N3IR31Module*m){
 if(n82_uses(m,N3B_TRY_MKDIR))c->m9_imports|=N82_IMPORT_MKDIR;
 if(n82_uses(m,N3B_TRY_REMOVE_DIR))c->m9_imports|=N82_IMPORT_RMDIR;
 if(n82_uses(m,N3B_TRY_LIST_DIR))c->m9_imports|=N82_IMPORT_FIND|N82_IMPORT_ATTRS;
 if(n82_uses(m,N3B_TRY_STAT)||n82_uses(m,N3B_TRY_REMOVE_FILE)||
    n82_uses(m,N3B_TRY_RENAME))c->m9_imports|=N82_IMPORT_ATTRS;
 if(n82_uses(m,N3B_TRY_SET_ENV))c->m9_imports|=N82_IMPORT_SET_ENV;
 if(n82_uses(m,N3B_TRY_CWD))c->m9_imports|=N82_IMPORT_CWD;
 if(n82_uses(m,N3B_NOW_EPOCH))c->m9_imports|=N82_IMPORT_TIME;
 if(n82_uses(m,N3B_MONOTONIC)||n82_uses(m,N3B_TRY_RUN))
  c->m9_imports|=N82_IMPORT_QPC;
 if(n82_uses(m,N3B_TRY_RUN))c->m9_imports|=N82_IMPORT_PROCESS;
 if(n82_uses(m,N3B_SLEEP_MS))c->native_lock_enabled=1; /* Sleep import */
 if(n82_uses(m,N3B_GETPID))c->native_atomic_enabled=1; /* PID import */
 if(n65_uses_file_try(m))c->file_try_enabled=1; /* GetLastError */
 if(n82_uses(m,N3B_TRY_TCP_CONNECT)||n82_uses(m,N3B_TRY_TCP_SEND)||
    n82_uses(m,N3B_TRY_TCP_RECV)||n82_uses(m,N3B_TRY_TCP_CLOSE)||
    n82_uses(m,N3B_TRY_TCP_LISTEN)||n82_uses(m,N3B_TRY_TCP_ACCEPT))
  c->m10_imports|=N83_IMPORT_NETWORK;
 if(n82_uses(m,N3B_TRY_TCP_CONNECT))
  c->m9_imports|=N82_IMPORT_QPC; /* connect deadline */
 if(c->agent_enabled){
  /* Agent init reads the supervisor audit path from the
   * environment and the budget deadline from QPC. */
  c->process_env_enabled=1;
  c->file_try_enabled=1;
  c->m9_imports|=N82_IMPORT_QPC;
 }
}

/* ---- small emit helpers ---- */
static void n82_seq(Compiler*c,const unsigned char*b,size_t n){seq(c,b,n);}
#define N82_BYTES(c,...) do{const unsigned char b[]={__VA_ARGS__};seq(c,b,sizeof(b));}while(0)
static void n82_jump(Compiler*c,size_t*at){emit8(c,0xE9);*at=c->n;u32(c,0);}
static void n82_sub_rsp(Compiler*c,uint32_t n){
 N82_BYTES(c,0x48,0x81,0xEC);u32(c,n);
}
static void n82_lea_rax_rsp(Compiler*c,uint32_t disp){
 N82_BYTES(c,0x48,0x8D,0x84,0x24);u32(c,disp);
}
static void n82_lea_rcx_rsp(Compiler*c,uint32_t disp){
 if(disp<128){N82_BYTES(c,0x48,0x8D,0x4C,0x24,(unsigned char)disp);}
 else{N82_BYTES(c,0x48,0x8D,0x8C,0x24);u32(c,disp);}
}
static void n82_lea_rdx_rsp(Compiler*c,uint32_t disp){
 if(disp<128){N82_BYTES(c,0x48,0x8D,0x54,0x24,(unsigned char)disp);}
 else{N82_BYTES(c,0x48,0x8D,0x94,0x24);u32(c,disp);}
}
static void n82_lea_r8_rsp(Compiler*c,uint32_t disp){
 if(disp<128){N82_BYTES(c,0x4C,0x8D,0x44,0x24,(unsigned char)disp);}
 else{N82_BYTES(c,0x4C,0x8D,0x84,0x24);u32(c,disp);}
}
static void n82_lea_r9_rsp(Compiler*c,uint32_t disp){
 if(disp<128){N82_BYTES(c,0x4C,0x8D,0x4C,0x24,(unsigned char)disp);}
 else{N82_BYTES(c,0x4C,0x8D,0x8C,0x24);u32(c,disp);}
}
static void n82_mov_rsp_rax(Compiler*c,uint32_t disp){
 if(disp<128){N82_BYTES(c,0x48,0x89,0x44,0x24,(unsigned char)disp);}
 else{N82_BYTES(c,0x48,0x89,0x84,0x24);u32(c,disp);}
}
static void n82_mov_rax_rsp(Compiler*c,uint32_t disp){
 if(disp<128){N82_BYTES(c,0x48,0x8B,0x44,0x24,(unsigned char)disp);}
 else{N82_BYTES(c,0x48,0x8B,0x84,0x24);u32(c,disp);}
}
static void n82_mov_rsp_rcx(Compiler*c,uint32_t disp){
 if(disp<128){N82_BYTES(c,0x48,0x89,0x4C,0x24,(unsigned char)disp);}
 else{N82_BYTES(c,0x48,0x89,0x8C,0x24);u32(c,disp);}
}
static void n82_mov_rcx_rsp(Compiler*c,uint32_t disp){
 if(disp<128){N82_BYTES(c,0x48,0x8B,0x4C,0x24,(unsigned char)disp);}
 else{N82_BYTES(c,0x48,0x8B,0x8C,0x24);u32(c,disp);}
}
/* Copy a raw managed string (RAX) to [rsp+disp] NUL-terminated.
 * Clobbers RCX/RDX/R8/R9. Caller validated length <=259 (or the
 * destination is sized for it). */
static void n82_copy_str_to_rsp(Compiler*c,uint32_t disp){
 N82_BYTES(c,0x48,0x8B,0x08,             /* mov rcx,[rax] length */
             0x48,0x8D,0x50,0x08);          /* lea rdx,[rax+8] src */
 n82_lea_r8_rsp(c,disp);                    /* r8=dest */
 const size_t loop=c->n;
 N82_BYTES(c,0x48,0x85,0xC9);               /* test rcx,rcx */
 size_t done=jcc(c,0x84);
 N82_BYTES(c,0x44,0x8A,0x0A,                /* mov r9b,[rdx] */
             0x45,0x88,0x08,                /* mov [r8],r9b */
             0x48,0xFF,0xC2,                /* inc rdx */
             0x49,0xFF,0xC0,                /* inc r8 */
             0x48,0xFF,0xC9);               /* dec rcx */
 jmp(c,loop);
 rel(c,done,c->n);
 N82_BYTES(c,0x41,0xC6,0x00,0x00);          /* mov byte [r8],0 */
}
/* Make a managed string from [rsp+slot]=src ptr, [rsp+slot+8]=length.
 * Frame must be active; slot>=64 so allocate scratch [rsp+56] is clear.
 * Returns tagged string in RAX, clobbers R12/RCX/RDX/R8/R9/R10/R11. */
static void n82_make_string(Compiler*c,uint32_t slot){
 n82_mov_rax_rsp(c,slot+8);                 /* length */
 N82_BYTES(c,0x48,0x83,0xC0,0x08);          /* +8 header */
 n44_allocate(c);
 N82_BYTES(c,0x49,0x89,0xC4);               /* r12=dest raw */
 n82_mov_rcx_rsp(c,slot+8);
 N82_BYTES(c,0x49,0x89,0x0C,0x24);          /* [r12]=length */
 n82_mov_rsp_rcx(c,slot+16);                /* remaining counter */
 n82_mov_rcx_rsp(c,slot);                   /* src -> rcx via rdx below */
 N82_BYTES(c,0x48,0x89,0xCA,                /* mov rdx,rcx src */
             0x4D,0x8D,0x44,0x24,0x08);     /* lea r8,[r12+8] (REX.WRB: reg r8, base r12) dest */
 const size_t loop=c->n;
 n82_mov_rcx_rsp(c,slot+16);
 N82_BYTES(c,0x48,0x85,0xC9);
 size_t done=jcc(c,0x84);
 N82_BYTES(c,0x44,0x8A,0x0A,0x45,0x88,0x08,
             0x48,0xFF,0xC2,0x49,0xFF,0xC0);
 n82_mov_rcx_rsp(c,slot+16);
 N82_BYTES(c,0x48,0xFF,0xC9);               /* dec rcx */
 n82_mov_rsp_rcx(c,slot+16);
 jmp(c,loop);
 rel(c,done,c->n);
 N82_BYTES(c,0x4C,0x89,0xE0);               /* rax=r12 */
 n43_or_tag(c,N43_STR);
}
/* Error result: R13 was saved on the stack, no io frame active. */
static void n82_error(Compiler*c,const N3IR31Module*m,int err,
                      size_t*jumps,int*nj){
 N82_BYTES(c,0x41,0x5D);                    /* pop r13 */
 n65_error_payload(c,m,err);
 n82_jump(c,&jumps[(*nj)++]);
}
static void n82_error_nosave(Compiler*c,const N3IR31Module*m,int err,
                             size_t*jumps,int*nj){
 n65_error_payload(c,m,err);
 n82_jump(c,&jumps[(*nj)++]);
}
static size_t n82_finish(Compiler*c,const N3IR31Module*m,size_t success,
                       size_t*jumps,int nj){
 for(int i=0;i<nj;i++)rel(c,jumps[i],c->n);
 n65_emit_map_result(c,m,0);
 size_t done=0;n82_jump(c,&done);
 const size_t target=c->n;
 rel(c,success,target);
 n65_emit_map_result(c,m,1);
 rel(c,done,c->n);
 return target;
}
/* Success with payload in RAX: restore R13, push payload. */
static void n82_success_rax(Compiler*c,size_t*success){
 N82_BYTES(c,0x41,0x5D,0x50);               /* pop r13; push rax */
 n82_jump(c,success);
}
/* Pop one path argument, reject nil (capability denied) and invalid
 * paths, save R13. On return RAX=raw string, R13 saved on stack.
 * Error sites are recorded in jumps (capability/invalid). */
static void n82_path_arg(Compiler*c,const N3IR31Module*m,
                         size_t*jumps,int*nj){
 emit8(c,0x58);                             /* pop path */
 emit8(c,0x49);emit8(c,0xBA);u64(c,N43_NIL);
 N82_BYTES(c,0x4C,0x39,0xD0);               /* cmp rax,r10 */
 size_t denied=jcc(c,0x84);
 n43_untag_string(c);
 N82_BYTES(c,0x41,0x55);                    /* push r13 */
 size_t bad[4];n65_try_path_mode(c,bad,1); /* system: ANSI API */
 size_t ok=0;n82_jump(c,&ok);
 rel(c,denied,c->n);
 n82_error_nosave(c,m,N65_CAPABILITY_DENIED,jumps,nj);
 for(int k=0;k<(n64_checked_path_mode()?4:3);k++)rel(c,bad[k],c->n);
 n82_error(c,m,N65_INVALID_PATH,jumps,nj);
 rel(c,ok,c->n);
}
/* GetLastError into EAX (frame active), compare with imm32.
 * Returns jump-if-equal site. */
static size_t n82_last_error_is(Compiler*c,uint32_t code){
 n3ir34_call(c,F65_LASTERROR);
 emit8(c,0x3D);u32(c,code);                 /* cmp eax,code */
 return jcc(c,0x84);
}

/* __cap_check(path, kind): lexical root enforcement, same rule as
 * General n3g_cap_check. Returns path or nil. Non-strings pass
 * through so the builtin reports the type error. */
static void n82_emit_cap_check(Compiler*c,const N3IR31Module*m,int kind){
 /* Kind 2 (https ca_file, blocco C): file_read roots, "" allowed.
  * PE64 has no https pack, but a hand-written __cap_check(x,2)
  * must still emit defined code, never index cap_nroots[2]. */
 const int root_kind=kind==2?0:kind;
 /* Anchored roots ("./data" -> "@/data") resolve against the
  * source directory on General; PE64 has no such anchor and
  * used to deny every path silently at runtime. Defined
  * compile-time rejection instead (blocco C). */
 for(int i=0;i<n82_cap_roots(m,root_kind);i++){
  const char*root=m->graph_parser->cap_roots[root_kind][i];
  if(root[0]=='@'&&root[1]=='/'){
   bad(c,"anchored capability roots (\"./data\") are not "
         "supported on the PE64 backend: use a plain root "
         "(\"data\") or the General backend");
   return;
  }
 }
 emit8(c,0x58);                             /* pop path */
 /* tag check: top16 == 0x7ffb ? */
 N82_BYTES(c,0x49,0x89,0xC2,0x49,0xC1,0xEA,0x30,
             0x41,0x81,0xFA);u32(c,0x7ffb);
 size_t not_str=jcc(c,0x85);
 emit8(c,0x50);                             /* keep tagged root */
 N82_BYTES(c,0x41,0x55);                    /* push r13 */
 n43_untag_string(c);
 N82_BYTES(c,0x49,0x89,0xC4,                /* r12=raw path */
             0x4D,0x8B,0x2C,0x24);          /* r13=[r12] length */
 size_t denied[24];int nd=0;
 size_t early_pass[1];int nep=0;
 N82_BYTES(c,0x4D,0x85,0xED);               /* test r13,r13 */
 if(kind==2)early_pass[nep++]=jcc(c,0x84);  /* "" = system store */
 else denied[nd++]=jcc(c,0x84);             /* empty */
 /* first byte '/' or '\\' */
 N82_BYTES(c,0x41,0x80,0x7C,0x24,0x08,0x2F);     /* cmp byte [r12+8],'/' */
 denied[nd++]=jcc(c,0x84);
 N82_BYTES(c,0x41,0x80,0x7C,0x24,0x08,0x5C);     /* cmp byte [r12+8],'\\' */
 denied[nd++]=jcc(c,0x84);
 /* drive prefix X: */
 N82_BYTES(c,0x49,0x83,0xFD,0x02);          /* cmp r13,2 */
 size_t no_drive=jcc(c,0x82);               /* jb */
 N82_BYTES(c,0x41,0x80,0x7C,0x24,0x09,0x3A);     /* cmp byte [r12+9],':' */
 size_t no_colon=jcc(c,0x85);
 N82_BYTES(c,0x45,0x8A,0x4C,0x24,0x08,      /* mov r9b,[r12+8] */
             0x41,0x80,0xF9,0x41);          /* cmp r9b,'A' */
 size_t below_a=jcc(c,0x82);
 N82_BYTES(c,0x41,0x80,0xF9,0x5A);          /* cmp r9b,'Z' */
 denied[nd++]=jcc(c,0x86);                  /* jbe denied */
 N82_BYTES(c,0x41,0x80,0xF9,0x61);          /* cmp r9b,'a' */
 size_t below_lower=jcc(c,0x82);
 N82_BYTES(c,0x41,0x80,0xF9,0x7A);          /* cmp r9b,'z' */
 denied[nd++]=jcc(c,0x86);
 rel(c,no_drive,c->n);rel(c,no_colon,c->n);
 rel(c,below_a,c->n);rel(c,below_lower,c->n);
 /* ".." component scan: rcx=index, rdx=component start */
 N82_BYTES(c,0x48,0x31,0xC9,0x48,0x31,0xD2);
 const size_t scan=c->n;
 N82_BYTES(c,0x4C,0x39,0xE9);               /* cmp rcx,r13 */
 size_t scan_done=jcc(c,0x83);              /* jae */
 N82_BYTES(c,0x45,0x8A,0x4C,0x0C,0x08);     /* mov r9b,[r12+rcx+8] */
 N82_BYTES(c,0x41,0x80,0xF9,0x2F);
 size_t sep=jcc(c,0x84);
 N82_BYTES(c,0x41,0x80,0xF9,0x5C);
 size_t sep2=jcc(c,0x84);
 N82_BYTES(c,0x48,0xFF,0xC1);               /* inc rcx */
 jmp(c,scan);
 rel(c,sep,c->n);rel(c,sep2,c->n);
 /* component [rdx,rcx): length 2 and ".." ? */
 N82_BYTES(c,0x48,0x89,0xC8,0x48,0x29,0xD0, /* rax=rcx-rdx */
             0x48,0x83,0xF8,0x02);
 size_t not_dd=jcc(c,0x85);
 N82_BYTES(c,0x41,0x80,0x7C,0x14,0x08,0x2E, /* cmp byte [r12+rdx+8],'.' */
             );
 size_t not_dd2=jcc(c,0x85);
 N82_BYTES(c,0x41,0x80,0x7C,0x14,0x09,0x2E);
 denied[nd++]=jcc(c,0x84);
 rel(c,not_dd,c->n);rel(c,not_dd2,c->n);
 N82_BYTES(c,0x48,0xFF,0xC1,                /* inc rcx past separator */
             0x48,0x89,0xCA);               /* rdx=rcx */
 jmp(c,scan);
 rel(c,scan_done,c->n);
 /* final component [rdx,r13) */
 N82_BYTES(c,0x4C,0x89,0xE8,0x48,0x29,0xD0,
             0x48,0x83,0xF8,0x02);
 size_t final_ok=jcc(c,0x85);
 N82_BYTES(c,0x41,0x80,0x7C,0x14,0x08,0x2E);
 size_t final_ok2=jcc(c,0x85);
 N82_BYTES(c,0x41,0x80,0x7C,0x14,0x09,0x2E);
 denied[nd++]=jcc(c,0x84);
 rel(c,final_ok,c->n);rel(c,final_ok2,c->n);
 /* roots: pass if any root matches */
 size_t pass[3*GP_CAP_MAXROOTS];int np=0;
 for(int i=0;i<n82_cap_roots(m,root_kind);i++){
  const char*root=m->graph_parser->cap_roots[root_kind][i];
  if(!strcmp(root,".")){
   size_t at=0;n82_jump(c,&at);pass[np++]=at;
   continue;
  }
  /* rax = root literal raw (length-prefixed) */
  N82_BYTES(c,0x48,0x8D,0x05);
  fix(c,F35_LITERAL_BASE+n82_cap_root_slot(m,root_kind,i),0);
  N82_BYTES(c,0x48,0x8B,0x08,               /* rcx=root length */
             0x4C,0x39,0xE9);               /* cmp rcx,r13 */
  size_t too_long=jcc(c,0x87);              /* ja: root longer than path */
  /* memcmp path[0..rcx) with root bytes: rdx=index */
  N82_BYTES(c,0x48,0x31,0xD2);
  const size_t cmp_loop=c->n;
  N82_BYTES(c,0x48,0x39,0xCA);              /* cmp rdx,rcx */
  size_t cmp_done=jcc(c,0x83);
  N82_BYTES(c,0x45,0x8A,0x4C,0x14,0x08,     /* mov r9b,[r12+rdx+8] */
             0x44,0x3A,0x4C,0x10,0x08);     /* cmp r9b,[rax+rdx+8] */
  size_t mismatch=jcc(c,0x85);
  N82_BYTES(c,0x48,0xFF,0xC2);
  jmp(c,cmp_loop);
  rel(c,cmp_done,c->n);
  /* prefix equal: exact length or separator next */
  N82_BYTES(c,0x4C,0x39,0xE9);              /* cmp rcx,r13 */
  pass[np++]=jcc(c,0x84);                   /* je pass */
  N82_BYTES(c,0x45,0x8A,0x4C,0x0C,0x08);    /* mov r9b,[r12+rcx+8] */
  N82_BYTES(c,0x41,0x80,0xF9,0x2F);
  pass[np++]=jcc(c,0x84);
  N82_BYTES(c,0x41,0x80,0xF9,0x5C);
  pass[np++]=jcc(c,0x84);
  rel(c,too_long,c->n);rel(c,mismatch,c->n);
 }
 /* denied: drop tagged path, restore r13, push nil */
 for(int i=0;i<nd;i++)rel(c,denied[i],c->n);
 N82_BYTES(c,0x41,0x5D,                     /* pop r13 */
             0x48,0x83,0xC4,0x08);          /* drop tagged path */
 n43_push_u64(c,N43_NIL);
 size_t done=0;n82_jump(c,&done);
 for(int i=0;i<np;i++)rel(c,pass[i],c->n);
 for(int i=0;i<nep;i++)rel(c,early_pass[i],c->n);
 N82_BYTES(c,0x41,0x5D);                    /* pop r13; path stays */
 size_t pass_done=0;n82_jump(c,&pass_done);
 rel(c,not_str,c->n);
 emit8(c,0x50);                             /* push original value */
 rel(c,done,c->n);rel(c,pass_done,c->n);
}

/* ---- time / pid / sleep / exit ---- */
static void n82_double_const_xmm1(Compiler*c,double value){
 movimm(c,(int64_t)n42_double_bits(value));
 N82_BYTES(c,0x66,0x48,0x0F,0x6E,0xC8);      /* movq xmm1,rax */
}
static void n82_emit_now_epoch(Compiler*c){
 if(c->agent_enabled&&c->agent_seed_set){
  /* Seed virtual clock, identical to General:
   * 1700000000 + seed mod 1e6, no wall clock read. */
  double fixed=1700000000.0+(double)(c->agent_seed%1000000);
  uint64_t bits=0;memcpy(&bits,&fixed,sizeof(bits));
  n43_emit_u64(c,bits);emit8(c,0x50);return;
 }
 n35_io_frame_enter(c);n82_sub_rsp(c,128);
 n82_lea_rcx_rsp(c,64);
 n3ir34_call(c,F82_SYSTEM_TIME);
 n82_mov_rax_rsp(c,64);                     /* FILETIME ticks */
 N82_BYTES(c,0xF2,0x48,0x0F,0x2A,0xC0);     /* cvtsi2sd xmm0,rax */
 n82_double_const_xmm1(c,10000000.0);
 N82_BYTES(c,0xF2,0x0F,0x5E,0xC1);          /* divsd xmm0,xmm1 */
 n82_double_const_xmm1(c,11644473600.0);
 N82_BYTES(c,0xF2,0x0F,0x5C,0xC1,           /* subsd xmm0,xmm1 */
             0x66,0x48,0x0F,0x7E,0xC0);     /* movq rax,xmm0 */
 n35_io_frame_leave(c);
 emit8(c,0x50);
}
static void n82_emit_monotonic(Compiler*c){
 if(c->agent_enabled&&c->agent_seed_set){
  /* Seed virtual clock: ops counter / 1e6, identical to General
   * because statement ticks count the same boundaries. */
  n85_load_state(c,0,N85_OFF_OPS);
  const unsigned char conv[]={
   0xF2,0x48,0x0F,0x2A,0xC0, /* cvtsi2sd xmm0,rax */
   0x48,0xB8};seq(c,conv,sizeof(conv));
  {double million=1000000.0;uint64_t bits=0;
   memcpy(&bits,&million,sizeof(bits));u64(c,bits);}
  const unsigned char div[]={
   0x66,0x48,0x0F,0x6E,0xC8, /* movq xmm1,rax */
   0xF2,0x0F,0x5E,0xC1,      /* divsd xmm0,xmm1 */
   0x66,0x48,0x0F,0x7E,0xC0  /* movq rax,xmm0 */
  };seq(c,div,sizeof(div));
  emit8(c,0x50);return;
 }
 n35_io_frame_enter(c);n82_sub_rsp(c,128);
 n82_lea_rcx_rsp(c,72);
 n3ir34_call(c,F82_QPF);
 N82_BYTES(c,0x85,0xC0);failure(c,0x84);
 n82_lea_rcx_rsp(c,64);
 n3ir34_call(c,F82_QPC);
 N82_BYTES(c,0x85,0xC0);failure(c,0x84);
 n82_mov_rax_rsp(c,64);
 N82_BYTES(c,0xF2,0x48,0x0F,0x2A,0xC0);     /* xmm0=counter */
 n82_mov_rax_rsp(c,72);
 N82_BYTES(c,0xF2,0x48,0x0F,0x2A,0xC8,      /* cvtsi2sd xmm1,rax */
             0xF2,0x0F,0x5E,0xC1,
             0x66,0x48,0x0F,0x7E,0xC0);
 n35_io_frame_leave(c);
 emit8(c,0x50);
}
static void n82_emit_sleep_ms(Compiler*c){
 emit8(c,0x58);
 n42_to_signed_integer(c);                  /* rax=ms */
 N82_BYTES(c,0x48,0x3D);u32(c,3600000);     /* cmp rax,3600000 */
 failure(c,0x87);                           /* ja: out of range */
 n85_sleep_deadline_check(c);               /* agent: refuse past deadline */
 N82_BYTES(c,0x89,0xC1);                    /* mov ecx,eax */
 n35_io_frame_enter(c);
 n3ir34_call(c,F70_SLEEP);
 n35_io_frame_leave(c);
 n43_push_u64(c,N43_NIL);
}
static void n82_emit_getpid(Compiler*c){
 n35_io_frame_enter(c);
 n3ir34_call(c,F70_PID);
 n35_io_frame_leave(c);
 N82_BYTES(c,0xF2,0x48,0x0F,0x2A,0xC0,
             0x66,0x48,0x0F,0x7E,0xC0);
 emit8(c,0x50);
}
static void n82_emit_exit(Compiler*c){
 emit8(c,0x58);
 n42_to_signed_integer(c);
 N82_BYTES(c,0x48,0x3D);u32(c,255);
 failure(c,0x87);
 N82_BYTES(c,0x89,0xC1);
 n35_io_frame_enter(c);
 call_import(c,F_EXIT);
 emit8(c,0xCC);
 n35_io_frame_leave(c);
 n43_push_u64(c,N43_NIL);
}

/* ---- filesystem ---- */
/* Frame layout A (sub 448): path [64..323], attrs [336..371].
 * RAX=raw path on entry, R13 saved. Copies path, enters frame. */
static void n82_frame_path(Compiler*c){
 n35_io_frame_enter(c);n82_sub_rsp(c,448);
 n82_copy_str_to_rsp(c,64);
}
static void n82_attrs_call(Compiler*c){
 n82_lea_rcx_rsp(c,64);
 N82_BYTES(c,0x31,0xD2);                    /* edx=0 GetFileExInfoStandard */
 n82_lea_r8_rsp(c,336);
 n3ir34_call(c,F82_GET_ATTRS);
 N82_BYTES(c,0x85,0xC0);                    /* test eax,eax */
}
static void n82_emit_try_mkdir(Compiler*c,const N3IR31Module*m){
 size_t jumps[16];int nj=0;
 n82_path_arg(c,m,jumps,&nj);
 n82_frame_path(c);
 n82_lea_rcx_rsp(c,64);
 N82_BYTES(c,0x31,0xD2);                    /* lpSecurityAttributes=NULL */
 n3ir34_call(c,F82_MKDIR);
 N82_BYTES(c,0x85,0xC0);
 size_t failed=jcc(c,0x84);
 n35_io_frame_leave(c);
 n43_emit_u64(c,N43_NIL);
 size_t success=0;n82_success_rax(c,&success);
 rel(c,failed,c->n);
 size_t exists=n82_last_error_is(c,183);    /* ERROR_ALREADY_EXISTS */
 size_t notfound=n82_last_error_is(c,3);    /* ERROR_PATH_NOT_FOUND */
 n35_io_frame_leave(c);
 n82_error(c,m,N65_MKDIR_FAILED,jumps,&nj);
 rel(c,exists,c->n);n35_io_frame_leave(c);
 n82_error(c,m,N65_EXISTS,jumps,&nj);
 rel(c,notfound,c->n);n35_io_frame_leave(c);
 n82_error(c,m,N65_NOT_FOUND,jumps,&nj);
 n82_finish(c,m,success,jumps,nj);
}
/* eax = attrs dword; ZF set when not a directory. Frame layout A. */
static void n82_attrs_is_dir(Compiler*c){
 N82_BYTES(c,0x8B,0x84,0x24);u32(c,336);    /* mov eax,[rsp+336] */
 N82_BYTES(c,0x83,0xE0,0x10);               /* and eax,FILE_ATTRIBUTE_DIRECTORY */
}
static void n82_emit_try_remove_dir(Compiler*c,const N3IR31Module*m){
 size_t jumps[16];int nj=0;
 n82_path_arg(c,m,jumps,&nj);
 n82_frame_path(c);
 n82_attrs_call(c);
 size_t missing=jcc(c,0x84);
 n82_attrs_is_dir(c);
 size_t notdir=jcc(c,0x84);
 n82_lea_rcx_rsp(c,64);
 n3ir34_call(c,F82_RMDIR);
 N82_BYTES(c,0x85,0xC0);
 size_t failed=jcc(c,0x84);
 n35_io_frame_leave(c);
 n43_emit_u64(c,N43_NIL);
 size_t success=0;n82_success_rax(c,&success);
 rel(c,missing,c->n);
 size_t nf2=n82_last_error_is(c,2);
 size_t nf3=n82_last_error_is(c,3);
 n35_io_frame_leave(c);
 n82_error(c,m,N65_REMOVE_FAILED,jumps,&nj);
 rel(c,nf2,c->n);rel(c,nf3,c->n);n35_io_frame_leave(c);
 n82_error(c,m,N65_NOT_FOUND,jumps,&nj);
 rel(c,notdir,c->n);n35_io_frame_leave(c);
 n82_error(c,m,N65_NOT_A_DIRECTORY,jumps,&nj);
 rel(c,failed,c->n);
 size_t notempty=n82_last_error_is(c,145);  /* ERROR_DIR_NOT_EMPTY */
 n35_io_frame_leave(c);
 n82_error(c,m,N65_REMOVE_FAILED,jumps,&nj);
 rel(c,notempty,c->n);n35_io_frame_leave(c);
 n82_error(c,m,N65_NOT_EMPTY,jumps,&nj);
 n82_finish(c,m,success,jumps,nj);
}
static void n82_emit_try_remove_file(Compiler*c,const N3IR31Module*m){
 size_t jumps[16];int nj=0;
 n82_path_arg(c,m,jumps,&nj);
 n82_frame_path(c);
 n82_attrs_call(c);
 size_t missing=jcc(c,0x84);
 n82_attrs_is_dir(c);
 size_t isdir=jcc(c,0x85);
 n82_lea_rcx_rsp(c,64);
 n3ir34_call(c,F34_DELETE);                 /* DeleteFileA */
 N82_BYTES(c,0x85,0xC0);
 size_t failed=jcc(c,0x84);
 n35_io_frame_leave(c);
 n43_emit_u64(c,N43_NIL);
 size_t success=0;n82_success_rax(c,&success);
 rel(c,missing,c->n);
 size_t nf2=n82_last_error_is(c,2);
 size_t nf3=n82_last_error_is(c,3);
 n35_io_frame_leave(c);
 n82_error(c,m,N65_REMOVE_FAILED,jumps,&nj);
 rel(c,nf2,c->n);rel(c,nf3,c->n);n35_io_frame_leave(c);
 n82_error(c,m,N65_NOT_FOUND,jumps,&nj);
 rel(c,isdir,c->n);n35_io_frame_leave(c);
 n82_error(c,m,N65_IS_DIRECTORY,jumps,&nj);
 rel(c,failed,c->n);n35_io_frame_leave(c);
 n82_error(c,m,N65_REMOVE_FAILED,jumps,&nj);
 n82_finish(c,m,success,jumps,nj);
}
static void n82_emit_try_stat(Compiler*c,const N3IR31Module*m){
 size_t jumps[16];int nj=0;
 n82_path_arg(c,m,jumps,&nj);
 n82_frame_path(c);
 n82_attrs_call(c);
 size_t missing=jcc(c,0x84);
 /* size = high<<32|low -> rbx double bits; is_dir -> r13d;
  * mtime = ft/10^7 - 11644473600 -> r12 double bits */
 N82_BYTES(c,0x8B,0x84,0x24);u32(c,336+28); /* mov eax,sizeHigh */
 N82_BYTES(c,0x48,0xC1,0xE0,0x20);          /* shl rax,32 */
 N82_BYTES(c,0x8B,0x8C,0x24);u32(c,336+32); /* mov ecx,sizeLow */
 N82_BYTES(c,0x48,0x09,0xC8,                /* or rax,rcx */
             0xF2,0x48,0x0F,0x2A,0xC0,      /* cvtsi2sd xmm0,rax */
             0x66,0x48,0x0F,0x7E,0xC3);     /* movq rbx,xmm0 */
 n82_attrs_is_dir(c);
 N82_BYTES(c,0x0F,0x95,0xC0,                /* setne al */
             0x0F,0xB6,0xC0,                /* movzx eax,al */
             0x49,0x89,0xC5);               /* mov r13,rax */
 N82_BYTES(c,0x48,0x8B,0x84,0x24);u32(c,336+20); /* mov rax,ftLastWrite */
 N82_BYTES(c,0x48,0x31,0xD2,                /* xor rdx,rdx */
             0x49,0xBA);u64(c,10000000ULL); /* mov r10,10^7 */
 N82_BYTES(c,0x49,0xF7,0xF2);               /* div r10 -> rax=seconds */
 emit8(c,0x49);emit8(c,0xBA);u64(c,11644473600ULL);
 N82_BYTES(c,0x4C,0x29,0xD0,                /* sub rax,r10 */
             0xF2,0x48,0x0F,0x2A,0xC0,
             0x66,0x49,0x0F,0x7E,0xC4);     /* movq r12,xmm0 */
 n35_io_frame_leave(c);
 /* stack: [saved r13, size, is_dir, mtime] then build inner map */
 emit8(c,0x53);                             /* push rbx size */
 N82_BYTES(c,0x4C,0x89,0xE8);               /* rax=r13 */
 n43_or_tag(c,N43_BOOL);emit8(c,0x50);      /* push is_dir */
 emit8(c,0x41);emit8(c,0x54);               /* push r12 mtime */
 n46_new_map(c);                            /* [..,size,isdir,mtime,map] */
 n65_push_literal(c,m,N65_SIZE);
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x20);     /* mov rax,[rsp+32] size */
 emit8(c,0x50);n46_map_set(c);
 n65_push_literal(c,m,N65_IS_DIR);
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x18);     /* is_dir */
 emit8(c,0x50);n46_map_set(c);
 n65_push_literal(c,m,N65_MTIME);
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x10);     /* mtime */
 emit8(c,0x50);n46_map_set(c);
 /* compact: pop map, drop mtime/isdir/size, pop saved r13, push map */
 N82_BYTES(c,0x58,0x48,0x83,0xC4,0x18,0x41,0x5D,0x50);
 size_t success=0;n82_jump(c,&success);
 rel(c,missing,c->n);
 size_t nf2=n82_last_error_is(c,2);
 size_t nf3=n82_last_error_is(c,3);
 n35_io_frame_leave(c);
 n82_error(c,m,N65_STAT_FAILED,jumps,&nj);
 rel(c,nf2,c->n);rel(c,nf3,c->n);n35_io_frame_leave(c);
 n82_error(c,m,N65_NOT_FOUND,jumps,&nj);
 n82_finish(c,m,success,jumps,nj);
}
/* Stack [saved,to,from] (saved on top): drop to/from, keep saved. */
static void n82_drop2_keep_saved(Compiler*c){
 N82_BYTES(c,0x59,                          /* pop rcx = saved r13 */
             0x48,0x83,0xC4,0x10,           /* drop to/from */
             0x51);                         /* push rcx */
}
static void n82_emit_try_rename(Compiler*c,const N3IR31Module*m){
 size_t jumps[16];int nj=0;
 /* stack [from,to]: nil-check both, keep both as roots */
 emit8(c,0x58);                             /* pop to */
 emit8(c,0x49);emit8(c,0xBA);u64(c,N43_NIL);
 N82_BYTES(c,0x4C,0x39,0xD0);
 size_t denied=jcc(c,0x84);
 N82_BYTES(c,0x49,0x89,0xC4);               /* r12=to tagged */
 emit8(c,0x58);                             /* pop from */
 emit8(c,0x49);emit8(c,0xBA);u64(c,N43_NIL);
 N82_BYTES(c,0x4C,0x39,0xD0);
 size_t denied2=jcc(c,0x84);
 emit8(c,0x50);                             /* push from */
 emit8(c,0x41);emit8(c,0x54);               /* push r12 to */
 N82_BYTES(c,0x41,0x55);                    /* push r13 */
 /* validate from then to (raw pointers from stack slots) */
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x10);     /* mov rax,[rsp+16] from */
 n43_untag_string(c);
 size_t bad[4];n65_try_path_mode(c,bad,1); /* system: ANSI API */
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x08);     /* mov rax,[rsp+8] to */
 n43_untag_string(c);
 size_t bad2[4];n65_try_path_mode(c,bad2,1);
 size_t ok=0;n82_jump(c,&ok);
 rel(c,denied,c->n);
 /* to was nil: from still on stack, drop it */
 N82_BYTES(c,0x48,0x83,0xC4,0x08);
 n82_error_nosave(c,m,N65_CAPABILITY_DENIED,jumps,&nj);
 rel(c,denied2,c->n);
 n82_error_nosave(c,m,N65_CAPABILITY_DENIED,jumps,&nj);
 for(int k=0;k<(n64_checked_path_mode()?4:3);k++){
  rel(c,bad[k],c->n);rel(c,bad2[k],c->n);
 }
 n82_drop2_keep_saved(c);
 n82_error(c,m,N65_INVALID_PATH,jumps,&nj);
 rel(c,ok,c->n);
 /* frame: from buf64, to buf336, attrs 608; sub 768 */
 n35_io_frame_enter(c);n82_sub_rsp(c,768);
 N82_BYTES(c,0x48,0x8B,0x47,0x10);          /* mov rax,[rdi+16] from */
 n43_untag_string(c);
 n82_copy_str_to_rsp(c,64);
 N82_BYTES(c,0x48,0x8B,0x47,0x08);          /* mov rax,[rdi+8] to */
 n43_untag_string(c);
 n82_copy_str_to_rsp(c,336);
 /* source must exist */
 n82_lea_rcx_rsp(c,64);
 N82_BYTES(c,0x31,0xD2);
 n82_lea_r8_rsp(c,608);
 n3ir34_call(c,F82_GET_ATTRS);
 N82_BYTES(c,0x85,0xC0);
 size_t missing=jcc(c,0x84);
 /* destination must not exist */
 n82_lea_rcx_rsp(c,336);
 N82_BYTES(c,0x31,0xD2);
 n82_lea_r8_rsp(c,608);
 n3ir34_call(c,F82_GET_ATTRS);
 N82_BYTES(c,0x85,0xC0);
 size_t exists=jcc(c,0x85);
 n82_lea_rcx_rsp(c,64);
 n82_lea_rdx_rsp(c,336);
 N82_BYTES(c,0x41,0xB8,0x08,0x00,0x00,0x00); /* r8d=MOVEFILE_WRITE_THROUGH */
 n3ir34_call(c,F34_MOVE);                   /* MoveFileExA, no replace */
 N82_BYTES(c,0x85,0xC0);
 size_t failed=jcc(c,0x84);
 n35_io_frame_leave(c);
 n82_drop2_keep_saved(c);
 n43_emit_u64(c,N43_NIL);
 size_t success=0;n82_success_rax(c,&success);
 /* error sites: stack [from,to,saved r13] after leave */
 rel(c,missing,c->n);n35_io_frame_leave(c);
 n82_drop2_keep_saved(c);
 n82_error(c,m,N65_NOT_FOUND,jumps,&nj);
 rel(c,exists,c->n);n35_io_frame_leave(c);
 n82_drop2_keep_saved(c);
 n82_error(c,m,N65_EXISTS,jumps,&nj);
 rel(c,failed,c->n);n35_io_frame_leave(c);
 n82_drop2_keep_saved(c);
 n82_error(c,m,N65_RENAME_FAILED,jumps,&nj);
 n82_finish(c,m,success,jumps,nj);
}
static void n82_emit_try_set_env(Compiler*c,const N3IR31Module*m){
 size_t jumps[16];int nj=0;
 emit8(c,0x58);                             /* pop value */
 N82_BYTES(c,0x49,0x89,0xC4);               /* r12=value tagged */
 emit8(c,0x58);                             /* pop name */
 emit8(c,0x50);                             /* push name root */
 emit8(c,0x41);emit8(c,0x54);               /* push value root */
 N82_BYTES(c,0x41,0x55);                    /* push r13 */
 n43_untag_string(c);                       /* rax=name raw */
 /* name: 1..259 bytes, no '=', ASCII in strict mode (try_path) */
 size_t bad[4];n65_try_path_mode(c,bad,1); /* system: ANSI API */
 N82_BYTES(c,0x48,0x8B,0x08,                /* rcx=name length */
             0x48,0x8D,0x50,0x08);          /* rdx=name bytes */
 const size_t scan=c->n;
 N82_BYTES(c,0x80,0x3A,0x3D);               /* cmp byte [rdx],'=' */
 size_t has_eq=jcc(c,0x84);
 N82_BYTES(c,0x80,0x3A,0x2F);               /* '/' */
 size_t has_slash=jcc(c,0x84);
 N82_BYTES(c,0x80,0x3A,0x5C);               /* '\\' */
 size_t has_bslash=jcc(c,0x84);
 N82_BYTES(c,0x48,0xFF,0xC2,0x48,0xFF,0xC9);
 size_t more=jcc(c,0x85);rel(c,more,scan);
 /* value: length <=259, ASCII strict (empty allowed = delete) */
 N82_BYTES(c,0x4C,0x89,0xE0);               /* rax=r12 value */
 n43_untag_string(c);
 N82_BYTES(c,0x48,0x8B,0x08,                /* rcx=value length */
             0x48,0x81,0xF9);u32(c,259);
 size_t too_long=jcc(c,0x87);
 if(n64_checked_path_mode()){ /* value goes to SetEnvironmentVariableA */
  N82_BYTES(c,0x48,0x8D,0x50,0x08,0x48,0x85,0xC9);
  size_t empty=jcc(c,0x84);
  const size_t vscan=c->n;
  N82_BYTES(c,0x80,0x3A,0x80);              /* cmp byte [rdx],0x80 */
  size_t nonascii=jcc(c,0x83);
  N82_BYTES(c,0x48,0xFF,0xC2,0x48,0xFF,0xC9);
  size_t vmore=jcc(c,0x85);rel(c,vmore,vscan);
  rel(c,empty,c->n);
  /* record nonascii into bad2 handling below via jump list */
  /* (handled by falling into ok with a recorded site) */
  size_t ok2=0;n82_jump(c,&ok2);
  rel(c,nonascii,c->n);
  n82_drop2_keep_saved(c);
  n82_error(c,m,N65_SET_ENV_FAILED,jumps,&nj);
  rel(c,ok2,c->n);
 }
 size_t ok=0;n82_jump(c,&ok);
 for(int k=0;k<(n64_checked_path_mode()?4:3);k++)rel(c,bad[k],c->n);
 rel(c,has_eq,c->n);rel(c,has_slash,c->n);rel(c,has_bslash,c->n);
 n82_drop2_keep_saved(c);
 n82_error(c,m,N65_INVALID_ENV,jumps,&nj);
 rel(c,too_long,c->n);
 n82_drop2_keep_saved(c);
 n82_error(c,m,N65_SET_ENV_FAILED,jumps,&nj);
 rel(c,ok,c->n);
 /* frame: name buf64, value buf336; sub 640.
  * Stack [name,value,saved] top saved; rdi frame base. */
 n35_io_frame_enter(c);n82_sub_rsp(c,640);
 N82_BYTES(c,0x48,0x8B,0x47,0x10);          /* name tagged */
 n43_untag_string(c);
 n82_copy_str_to_rsp(c,64);
 N82_BYTES(c,0x48,0x8B,0x47,0x08);          /* value tagged */
 n43_untag_string(c);
 N82_BYTES(c,0x48,0x8B,0x08);               /* rcx=value length */
 n82_mov_rsp_rcx(c,608);                    /* remember empty? */
 n82_copy_str_to_rsp(c,336);
 n82_lea_rcx_rsp(c,64);
 n82_mov_rcx_rsp(c,608);
 N82_BYTES(c,0x48,0x85,0xC9);               /* test rcx,rcx */
 size_t deleting=jcc(c,0x84);
 n82_lea_rdx_rsp(c,336);
 size_t call_it=0;n82_jump(c,&call_it);
 rel(c,deleting,c->n);
 N82_BYTES(c,0x31,0xD2);                    /* rdx=NULL deletes */
 rel(c,call_it,c->n);
 n82_lea_rcx_rsp(c,64);
 n3ir34_call(c,F82_SET_ENV);
 N82_BYTES(c,0x85,0xC0);
 size_t failed=jcc(c,0x84);
 n35_io_frame_leave(c);
 n82_drop2_keep_saved(c);
 n43_emit_u64(c,N43_NIL);
 size_t success=0;n82_success_rax(c,&success);
 rel(c,failed,c->n);n35_io_frame_leave(c);
 n82_drop2_keep_saved(c);
 n82_error(c,m,N65_SET_ENV_FAILED,jumps,&nj);
 n82_finish(c,m,success,jumps,nj);
}
static void n82_emit_try_cwd(Compiler*c,const N3IR31Module*m){
 size_t jumps[16];int nj=0;
 N82_BYTES(c,0x41,0x55);                    /* push r13 */
 n35_io_frame_enter(c);n82_sub_rsp(c,1152);
 /* buf64..1087 (1024), make-string slots 1088/1096/1104 */
 emit8(c,0xB9);u32(c,1024);                 /* ecx=buffer length */
 n82_lea_rdx_rsp(c,64);
 n3ir34_call(c,F82_GET_CWD);
 N82_BYTES(c,0x85,0xC0);
 size_t failed=jcc(c,0x84);
 emit8(c,0x3D);u32(c,1024);                 /* cmp eax,1024 */
 size_t too_long=jcc(c,0x83);               /* jae: truncated */
 n82_lea_rcx_rsp(c,64);
 n82_mov_rsp_rcx(c,1088);                   /* src */
 N82_BYTES(c,0x89,0xC1);                    /* mov ecx,eax length */
 n82_mov_rsp_rcx(c,1096);
 n82_make_string(c,1088);                   /* rax=tagged cwd */
 n35_io_frame_leave(c);
 size_t success=0;n82_success_rax(c,&success);
 rel(c,failed,c->n);rel(c,too_long,c->n);
 n35_io_frame_leave(c);
 n82_error(c,m,N65_CWD_FAILED,jumps,&nj);
 n82_finish(c,m,success,jumps,nj);
}
/* try_list_dir: pattern+WIN32_FIND_DATAA live in .data scratch
 * (F82_SCRATCH): pattern [0..319], find data [320..579],
 * cFileName at [364]. The result list is the only GC root and stays
 * on the evaluation stack across allocations. */
static void n82_scratch_lea(Compiler*c,int reg,uint32_t off){
 /* lea reg,[rip+scratch+off] via fixup on F82_SCRATCH */
 if(reg==0){N82_BYTES(c,0x48,0x8D,0x05);}       /* rax */
 else if(reg==1){N82_BYTES(c,0x48,0x8D,0x0D);}  /* rcx */
 else if(reg==2){N82_BYTES(c,0x48,0x8D,0x15);}  /* rdx */
 else{N82_BYTES(c,0x4C,0x8D,0x1D);}             /* r11 */
 fix(c,F82_SCRATCH,(int32_t)off);
}
static void n82_emit_try_list_dir(Compiler*c,const N3IR31Module*m){
 size_t jumps[16];int nj=0;
 n82_path_arg(c,m,jumps,&nj);               /* rax=raw path, r13 saved */
 /* build pattern in scratch: path + (\ if needed) + * + NUL */
 N82_BYTES(c,0x48,0x8B,0x08);               /* rcx=length */
 n82_scratch_lea(c,2,0);                    /* rdx=pattern dest */
 N82_BYTES(c,0x49,0x89,0xD3,                /* r11=rdx (keep base) */
             0x48,0x8D,0x50,0x08);          /* rdx=src bytes... wait */
 /* redo cleanly: r8=src, rdx=dest */
 N82_BYTES(c,0x4C,0x8D,0x40,0x08);          /* lea r8,[rax+8] */
 N82_BYTES(c,0x4C,0x89,0xDA);               /* mov rdx,r11 dest */
 const size_t copy=c->n;
 N82_BYTES(c,0x48,0x85,0xC9);
 size_t copied=jcc(c,0x84);
 N82_BYTES(c,0x45,0x8A,0x08,                /* mov r9b,[r8] */
             0x44,0x88,0x0A,                /* mov [rdx],r9b */
             0x49,0xFF,0xC0,0x48,0xFF,0xC2,0x48,0xFF,0xC9);
 jmp(c,copy);
 rel(c,copied,c->n);
 /* rdx=end; if last byte not / or \\ append \\ ; append * NUL.
  * Path is non-empty (try_path). */
 N82_BYTES(c,0x80,0x7A,0xFF,0x2F);          /* cmp byte [rdx-1],'/' */
 size_t has_sep=jcc(c,0x84);
 N82_BYTES(c,0x80,0x7A,0xFF,0x5C);
 size_t has_sep2=jcc(c,0x84);
 N82_BYTES(c,0xC6,0x02,0x5C,0x48,0xFF,0xC2);
 rel(c,has_sep,c->n);rel(c,has_sep2,c->n);
 N82_BYTES(c,0xC6,0x02,0x2A,0xC6,0x42,0x01,0x00);
 /* precheck directory-ness with attrs on the plain path:
  * copy path again to frame buf64 (pattern has suffix now). */
 n35_io_frame_enter(c);n82_sub_rsp(c,512);
 /* rax still raw path? copy loop clobbered rcx/rdx/r8/r9 only */
 n82_copy_str_to_rsp(c,64);
 n82_attrs_call(c);
 size_t missing=jcc(c,0x84);
 n82_attrs_is_dir(c);
 size_t notdir=jcc(c,0x84);
 /* FindFirstFileA(pattern, scratch+320) */
 n82_scratch_lea(c,1,0);
 n82_scratch_lea(c,2,320);
 n3ir34_call(c,F82_FIND_FIRST);
 N82_BYTES(c,0x48,0x83,0xF8,0xFF);          /* cmp rax,-1 */
 size_t find_failed=jcc(c,0x84);
 N82_BYTES(c,0x48,0x89,0xC3);               /* rbx=handle */
 n35_io_frame_leave(c);
 n45_new_list(c,0);                           /* push list */
 N82_BYTES(c,0x41,0xB9,0x00,0x00,0x00,0x00); /* r9d=count=0 */
 const size_t loop=c->n;
 /* name at scratch+364: length scan, skip "." and ".." */
 n82_scratch_lea(c,2,364);                  /* rdx=name */
 N82_BYTES(c,0x48,0x31,0xC9);               /* rcx=0 */
 const size_t scan=c->n;
 N82_BYTES(c,0x80,0x3C,0x0A,0x00);          /* cmp byte [rdx+rcx],0 */
 size_t scanned=jcc(c,0x84);
 N82_BYTES(c,0x48,0xFF,0xC1);
 jmp(c,scan);
 rel(c,scanned,c->n);
 /* skip "." (len1) and ".." (len2) */
 N82_BYTES(c,0x48,0x83,0xF9,0x01);
 size_t len1=jcc(c,0x85);
 N82_BYTES(c,0x80,0x3A,0x2E);
 size_t skip=jcc(c,0x84);
 rel(c,len1,c->n);
 N82_BYTES(c,0x48,0x83,0xF9,0x02);
 size_t len2=jcc(c,0x85);
 N82_BYTES(c,0x80,0x3A,0x2E);
 size_t not_dd=jcc(c,0x85);
 N82_BYTES(c,0x80,0x7A,0x01,0x2E);
 size_t skip2=jcc(c,0x84);
 rel(c,len2,c->n);rel(c,not_dd,c->n);
 /* count cap */
 emit8(c,0x41);emit8(c,0x81);emit8(c,0xF9);u32(c,10000);
 size_t too_many=jcc(c,0x83);               /* jae count>=10000 */
 N82_BYTES(c,0x41,0xFF,0xC1);               /* inc r9d */
 /* make string from name: frame with slots 64/72/80 */
 n35_io_frame_enter(c);n82_sub_rsp(c,128);
 n82_scratch_lea(c,0,364);
 n82_mov_rsp_rax(c,64);
 n82_mov_rsp_rcx(c,72);
 /* preserve count across allocation: store at [rsp+88] */
 N82_BYTES(c,0x4C,0x89,0x4C,0x24,0x58);
 n82_make_string(c,64);                     /* rax=tagged name */
 N82_BYTES(c,0x4C,0x8B,0x4C,0x24,0x58);     /* restore count r9 */
 n35_io_frame_leave(c);
 emit8(c,0x50);                             /* push name */
 n45_list_push(c);                          /* [list] */
 rel(c,skip,c->n);rel(c,skip2,c->n);
 /* FindNextFileA(handle, scratch+320) */
 n35_io_frame_enter(c);
 N82_BYTES(c,0x48,0x89,0xD9);               /* rcx=rbx handle */
 n82_scratch_lea(c,2,320);
 /* r9 count must survive the call: save in frame shadow+40 */
 N82_BYTES(c,0x4C,0x89,0x4C,0x24,0x28);
 n3ir34_call(c,F82_FIND_NEXT);
 N82_BYTES(c,0x4C,0x8B,0x4C,0x24,0x28);
 n35_io_frame_leave(c);
 N82_BYTES(c,0x85,0xC0);
 size_t more=jcc(c,0x85);rel(c,more,loop);
 /* close handle, success with list on stack */
 n35_io_frame_enter(c);
 N82_BYTES(c,0x48,0x89,0xD9);
 n3ir34_call(c,F82_FIND_CLOSE);
 n35_io_frame_leave(c);
 emit8(c,0x58);                             /* pop list */
 size_t success=0;n82_success_rax(c,&success);
 /* too many: close, drop list, error */
 rel(c,too_many,c->n);
 n35_io_frame_enter(c);
 N82_BYTES(c,0x48,0x89,0xD9);
 n3ir34_call(c,F82_FIND_CLOSE);
 n35_io_frame_leave(c);
 N82_BYTES(c,0x48,0x83,0xC4,0x08);          /* drop list */
 n82_error(c,m,N65_TOO_LARGE,jumps,&nj);
 /* precheck errors: frame active, no list yet */
 rel(c,missing,c->n);
 size_t nf2=n82_last_error_is(c,2);
 size_t nf3=n82_last_error_is(c,3);
 n35_io_frame_leave(c);
 n82_error(c,m,N65_OPEN_FAILED,jumps,&nj);
 rel(c,nf2,c->n);rel(c,nf3,c->n);n35_io_frame_leave(c);
 n82_error(c,m,N65_NOT_FOUND,jumps,&nj);
 rel(c,notdir,c->n);n35_io_frame_leave(c);
 n82_error(c,m,N65_NOT_A_DIRECTORY,jumps,&nj);
 rel(c,find_failed,c->n);
 size_t ff2=n82_last_error_is(c,2);
 size_t ff3=n82_last_error_is(c,3);
 size_t ff18=n82_last_error_is(c,18);       /* ERROR_NO_MORE_FILES: empty */
 n35_io_frame_leave(c);
 n82_error(c,m,N65_OPEN_FAILED,jumps,&nj);
 rel(c,ff2,c->n);rel(c,ff3,c->n);n35_io_frame_leave(c);
 n82_error(c,m,N65_NOT_FOUND,jumps,&nj);
 rel(c,ff18,c->n);n35_io_frame_leave(c);
 n45_new_list(c,0);                           /* empty directory */
 emit8(c,0x58);
 size_t success2=0;n82_success_rax(c,&success2);
 const size_t target=n82_finish(c,m,success,jumps,nj);
 rel(c,success2,target);
}

/* ---- try_run ----
 * Frame (sub 42240, probed): slots from 128 (shadow+args below),
 * cmdline [1024..9215], capture [9216..41984].
 * Eval stack while active: [argv, saved r13], rdi = saved slot. */
#define N82_RUN_FRAME 42240
static void n82_mov_rsp_imm32(Compiler*c,uint32_t disp,uint32_t imm){
 N82_BYTES(c,0xC7,0x84,0x24);u32(c,disp);u32(c,imm);
}
/* Qword variant: a dword store leaves the high bytes as stack garbage.
 * Slots later loaded as qwords (idx/captured) and WinAPI stack
 * arguments read as pointers (CreateProcess env/cwd, ReadFile
 * overlapped, PeekNamedPipe bytes-left) must use this form; a
 * zero-initialised emulator stack masked the bug, real Windows
 * crashed with 0xC0000005 (CI #19 system_run). */
static void n82_mov_rsp_imm64(Compiler*c,uint32_t disp,uint32_t imm){
 N82_BYTES(c,0x48,0xC7,0x84,0x24);u32(c,disp);u32(c,imm);
}
static void n82_mov_eax_rsp(Compiler*c,uint32_t disp){
 N82_BYTES(c,0x8B,0x84,0x24);u32(c,disp);
}
static void n82_run_error(Compiler*c,const N3IR31Module*m,int err,
                          size_t*jumps,int*nj){
 /* stack [argv, saved r13] */
 N82_BYTES(c,0x41,0x5D,0x48,0x83,0xC4,0x08);
 n82_error_nosave(c,m,err,jumps,nj);
}
static void n82_close_slot(Compiler*c,uint32_t disp){
 n82_mov_rcx_rsp(c,disp);
 n3ir34_call(c,F34_CLOSE);
}
static void n82_emit_try_run(Compiler*c,const N3IR31Module*m){
 size_t jumps[24];int nj=0;
 emit8(c,0x58);                             /* pop timeout */
 N82_BYTES(c,0x41,0x55);                    /* push r13 */
 /* timeout must be an integer number 1..600000 */
 N82_BYTES(c,0x48,0x89,0xC1,0x48,0xC1,0xE9,0x34,
             0x81,0xE1);u32(c,0x7ff);
 N82_BYTES(c,0x81,0xF9);u32(c,0x7ff);
 size_t bad_timeout=jcc(c,0x84);
 N82_BYTES(c,0x66,0x48,0x0F,0x6E,0xC0,      /* movq xmm0,rax */
             0xF2,0x48,0x0F,0x2C,0xC8,      /* cvttsd2si rcx,xmm0 */
             0xF2,0x48,0x0F,0x2A,0xC9,      /* cvtsi2sd xmm1,rcx */
             0x66,0x0F,0x2F,0xC1);         /* comisd xmm0,xmm1 */
 size_t frac_timeout=jcc(c,0x85);
 size_t nan_timeout=jcc(c,0x8A);            /* jp */
 N82_BYTES(c,0x48,0x83,0xF9,0x01);          /* cmp rcx,1 */
 size_t low_timeout=jcc(c,0x8C);
 N82_BYTES(c,0x48,0x81,0xF9);u32(c,600000);
 size_t high_timeout=jcc(c,0x8F);
 N82_BYTES(c,0x49,0x89,0xCD);               /* r13=timeout ms */
 /* argv must be a list of 1..64 strings */
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x08);     /* mov rax,[rsp+8] argv */
 N82_BYTES(c,0x48,0x89,0xC1,0x48,0xC1,0xE9,0x30,
             0x81,0xF9);u32(c,0x7ffc);
 size_t bad_argv=jcc(c,0x85);
 n45_untag_list(c);                         /* rax=raw head */
 N82_BYTES(c,0x48,0x89,0xC3);               /* rbx=head */
 N82_BYTES(c,0x48,0x8B,0x83);u32(c,N48_LIST_TOTAL_OFFSET);
 N82_BYTES(c,0x48,0x85,0xC0);
 size_t empty_argv=jcc(c,0x84);
 N82_BYTES(c,0x48,0x83,0xF8,0x40);          /* cmp rax,64 */
 size_t many_argv=jcc(c,0x87);
 size_t ok=0;n82_jump(c,&ok);
 rel(c,bad_timeout,c->n);rel(c,frac_timeout,c->n);
 rel(c,nan_timeout,c->n);rel(c,low_timeout,c->n);
 rel(c,high_timeout,c->n);
 n82_run_error(c,m,N65_INVALID_TIMEOUT,jumps,&nj);
 rel(c,bad_argv,c->n);rel(c,empty_argv,c->n);rel(c,many_argv,c->n);
 n82_run_error(c,m,N65_INVALID_ARGV,jumps,&nj);
 rel(c,ok,c->n);
 /* enter frame with stack probing (frame > 4 KiB) */
 n35_io_frame_enter(c);
 N82_BYTES(c,0x48,0x89,0xE0);               /* rax=rsp */
 const size_t probe=c->n;
 N82_BYTES(c,0x48,0x2D);u32(c,4096);        /* sub rax,4096 */
 N82_BYTES(c,0x80,0x08,0x00);               /* or byte [rax],0 */
 N82_BYTES(c,0x48,0x8D,0x8C,0x24);u32(c,(uint32_t)-N82_RUN_FRAME);
 N82_BYTES(c,0x48,0x39,0xC8);               /* cmp rax,rcx */
 size_t probe_more=jcc(c,0x87);rel(c,probe_more,probe);
 n82_sub_rsp(c,N82_RUN_FRAME);
 /* state slots */
 N82_BYTES(c,0x4C,0x89,0xAC,0x24);u32(c,128); /* timeout slot */
 N82_BYTES(c,0x48,0x89,0x9C,0x24);u32(c,216); /* seg=head rbx */
 N82_BYTES(c,0x48,0x8B,0x83);u32(c,N48_LIST_TOTAL_OFFSET);
 n82_mov_rsp_rax(c,232);                    /* remaining */
 n82_mov_rsp_imm64(c,224,0);                /* idx=0 */
 n82_mov_rsp_imm64(c,208,1);                /* first=1 */
 n82_lea_rcx_rsp(c,1024);
 n82_mov_rsp_rcx(c,240);                    /* write ptr */
 n82_mov_rsp_imm64(c,200,0);                /* captured=0 */
 const size_t elem_loop=c->n;
 /* if idx >= seg used: advance segment */
 n82_mov_rax_rsp(c,216);
 N82_BYTES(c,0x48,0x8B,0x08);               /* rcx=[seg] used */
 n82_mov_rax_rsp(c,224);
 N82_BYTES(c,0x48,0x39,0xC8);               /* cmp rax,rcx */
 size_t have_cell=jcc(c,0x82);              /* jb */
 n82_mov_rax_rsp(c,216);
 N82_BYTES(c,0x48,0x8B,0x40,0x08);          /* rax=tagged next */
 n45_untag_list(c);
 n82_mov_rsp_rax(c,216);
 n82_mov_rsp_imm64(c,224,0);
 rel(c,have_cell,c->n);
 /* cell = [seg+16+idx*8] */
 n82_mov_rax_rsp(c,216);
 n82_mov_rcx_rsp(c,224);
 N82_BYTES(c,0x48,0x8B,0x44,0xC8,0x10);     /* mov rax,[rax+rcx*8+16] */
 /* string tag? */
 N82_BYTES(c,0x48,0x89,0xC1,0x48,0xC1,0xE9,0x30,
             0x81,0xF9);u32(c,0x7ffb);
 size_t not_string=jcc(c,0x85);
 n43_untag_string(c);                       /* rax=raw string */
 N82_BYTES(c,0x49,0x89,0xC4);               /* r12=raw */
 /* length into rcx, first-element empty check */
 N82_BYTES(c,0x49,0x8B,0x0C,0x24);          /* mov rcx,[r12] length */
 n82_mov_eax_rsp(c,208);
 N82_BYTES(c,0x85,0xC0);
 size_t not_first=jcc(c,0x84);
 N82_BYTES(c,0x48,0x85,0xC9);
 size_t empty_prog=jcc(c,0x84);
 rel(c,not_first,c->n);
 /* scan bytes: quote reject, space/tab need quote (r8d flag) */
 N82_BYTES(c,0x45,0x31,0xC0,                /* xor r8d,r8d */
             0x48,0x31,0xD2);               /* rdx=index */
 const size_t scan=c->n;
 N82_BYTES(c,0x48,0x39,0xCA);               /* cmp rdx,rcx */
 size_t scanned=jcc(c,0x83);
 N82_BYTES(c,0x45,0x8A,0x4C,0x14,0x08);     /* mov r9b,[r12+rdx+8] */
 N82_BYTES(c,0x41,0x80,0xF9,0x22);          /* '"' */
 size_t has_quote=jcc(c,0x84);
 N82_BYTES(c,0x41,0x80,0xF9,0x20);
 size_t need_q1=jcc(c,0x84);
 N82_BYTES(c,0x41,0x80,0xF9,0x09);
 size_t need_q2=jcc(c,0x85);
 rel(c,need_q1,c->n);
 N82_BYTES(c,0x41,0xB8,0x01,0x00,0x00,0x00);
 rel(c,need_q2,c->n);
 N82_BYTES(c,0x48,0xFF,0xC2);
 jmp(c,scan);
 rel(c,scanned,c->n);
 /* empty argument needs quotes */
 N82_BYTES(c,0x48,0x85,0xC9);
 size_t nonempty=jcc(c,0x85);
 N82_BYTES(c,0x41,0xB8,0x01,0x00,0x00,0x00);
 rel(c,nonempty,c->n);
 /* quoted arg ending in backslash is rejected (uniform rule) */
 N82_BYTES(c,0x45,0x85,0xC0);
 size_t no_quote=jcc(c,0x84);
 N82_BYTES(c,0x48,0x85,0xC9);
 size_t empty_ok=jcc(c,0x84);
 N82_BYTES(c,0x45,0x8A,0x4C,0x0C,0x07);     /* mov r9b,[r12+rcx+7] */
 N82_BYTES(c,0x41,0x80,0xF9,0x5C);
 size_t trailing_bs=jcc(c,0x84);
 rel(c,no_quote,c->n);rel(c,empty_ok,c->n);
 /* append separator unless first */
 n82_mov_eax_rsp(c,208);
 N82_BYTES(c,0x85,0xC0);
 size_t first_elem=jcc(c,0x85);
 n82_mov_rax_rsp(c,240);
 N82_BYTES(c,0xC6,0x00,0x20,0x48,0xFF,0xC0);
 n82_mov_rsp_rax(c,240);
 rel(c,first_elem,c->n);
 n82_mov_rsp_imm64(c,208,0);
 /* capacity: write + len + 2 < cmdline+8192 */
 n82_mov_rax_rsp(c,240);
 n82_lea_rcx_rsp(c,1024+8192);
 N82_BYTES(c,0x48,0x29,0xC1);               /* rcx=used */
 N82_BYTES(c,0x49,0x8B,0x04,0x24);          /* mov rax,[r12] len */
 N82_BYTES(c,0x48,0x83,0xC0,0x02,           /* len+quotes */
             0x48,0x39,0xC8);               /* cmp rax,rcx remaining */
 size_t cmd_too_long=jcc(c,0x87);
 /* append quote?, bytes, quote? ; r12=raw, write ptr in rax->rdx */
 n82_mov_rax_rsp(c,240);
 N82_BYTES(c,0x48,0x89,0xC2);               /* rdx=write */
 N82_BYTES(c,0x45,0x85,0xC0);
 size_t open_noq=jcc(c,0x84);
 N82_BYTES(c,0xC6,0x02,0x22,0x48,0xFF,0xC2);
 rel(c,open_noq,c->n);
 N82_BYTES(c,0x4C,0x89,0xC0);               /* rax=need-quote flag (r8 becomes copy source) */
 n82_mov_rsp_rax(c,248);
 N82_BYTES(c,0x49,0x8B,0x0C,0x24,           /* rcx=len */
             0x4D,0x8D,0x44,0x24,0x08);     /* lea r8,[r12+8] (REX.WRB: reg r8, base r12) */
 const size_t copy=c->n;
 N82_BYTES(c,0x48,0x85,0xC9);
 size_t copied=jcc(c,0x84);
 N82_BYTES(c,0x45,0x8A,0x08,0x44,0x88,0x0A,
             0x49,0xFF,0xC0,0x48,0xFF,0xC2,0x48,0xFF,0xC9);
 jmp(c,copy);
 rel(c,copied,c->n);
 n82_mov_rax_rsp(c,248);
 N82_BYTES(c,0x49,0x89,0xC0,                /* r8=need-quote flag restored */
             0x45,0x85,0xC0);
 size_t close_noq=jcc(c,0x84);
 N82_BYTES(c,0xC6,0x02,0x22,0x48,0xFF,0xC2);
 rel(c,close_noq,c->n);
 N82_BYTES(c,0x48,0x89,0xD0);               /* rax=write */
 n82_mov_rsp_rax(c,240);
 /* advance idx/remaining */
 n82_mov_rax_rsp(c,224);N82_BYTES(c,0x48,0xFF,0xC0);
 n82_mov_rsp_rax(c,224);
 n82_mov_rax_rsp(c,232);N82_BYTES(c,0x48,0xFF,0xC8);
 n82_mov_rsp_rax(c,232);
 N82_BYTES(c,0x48,0x85,0xC0);
 size_t more_elems=jcc(c,0x85);rel(c,more_elems,elem_loop);
 n82_mov_rax_rsp(c,240);
 N82_BYTES(c,0xC6,0x00,0x00);               /* NUL terminate cmdline */
 size_t built=0;n82_jump(c,&built);
 rel(c,not_string,c->n);rel(c,empty_prog,c->n);
 rel(c,has_quote,c->n);rel(c,trailing_bs,c->n);
 rel(c,cmd_too_long,c->n);
 n35_io_frame_leave(c);
 n82_run_error(c,m,N65_INVALID_ARGV,jumps,&nj);
 rel(c,built,c->n);
 /* security attributes at 248: nLength=24, descriptor=NULL, inherit=1 */
 n82_mov_rsp_imm64(c,248,24);
 n82_mov_rsp_imm64(c,252,0);
 n82_mov_rsp_imm64(c,256,0);
 n82_mov_rsp_imm64(c,260,0);
 n82_mov_rsp_imm64(c,264,1);
 n82_lea_rcx_rsp(c,152);                    /* &read */
 n82_lea_rdx_rsp(c,160);                    /* &write */
 n82_lea_r8_rsp(c,248);
 N82_BYTES(c,0x45,0x31,0xC9);               /* r9d=0 pipe size */
 n3ir34_call(c,F82_CREATE_PIPE);
 N82_BYTES(c,0x85,0xC0);
 size_t pipe_failed=jcc(c,0x84);
 n82_mov_rcx_rsp(c,152);
 emit8(c,0xBA);u32(c,1);                    /* HANDLE_FLAG_INHERIT */
 N82_BYTES(c,0x45,0x31,0xC0);               /* r8d=0 clear */
 n3ir34_call(c,F82_SET_HANDLE_INFO);
 /* devnull stdin: CreateFileA("NUL",GENERIC_READ,3,&sec,3,0,NULL) */
 n82_mov_rsp_imm64(c,448,0x004C554E);       /* "NUL\0" */
 n82_lea_rcx_rsp(c,448);
 emit8(c,0xBA);u32(c,0x80000000u);
 N82_BYTES(c,0x41,0xB8,0x03,0x00,0x00,0x00);
 n82_lea_r9_rsp(c,248);
 n82_mov_rsp_imm64(c,32,3);                 /* OPEN_EXISTING */
 n82_mov_rsp_imm64(c,40,0);
 n82_mov_rsp_imm64(c,48,0);
 n3ir34_call(c,F34_CREATE);
 n82_mov_rsp_rax(c,168);
 N82_BYTES(c,0x48,0x83,0xF8,0xFF);
 size_t nul_failed=jcc(c,0x84);
 /* stderr handle */
 emit8(c,0xB9);u32(c,(uint32_t)-12);
 n3ir34_call(c,F_STD);
 n82_mov_rsp_rax(c,456);
 /* zero STARTUPINFOA at 272 (104 bytes) */
 n82_lea_rax_rsp(c,272);
 N82_BYTES(c,0x31,0xC9);
 const size_t zero_si=c->n;
 N82_BYTES(c,0xC6,0x04,0x08,0x00,0x48,0xFF,0xC1,
             0x48,0x83,0xF9,0x68);
 size_t zero_more=jcc(c,0x82);rel(c,zero_more,zero_si);
 n82_mov_rsp_imm64(c,272,104);              /* cb */
 n82_mov_rsp_imm64(c,272+60,0x100);         /* dwFlags=USESTDHANDLES */
 n82_mov_rax_rsp(c,168);n82_mov_rsp_rax(c,272+80);
 n82_mov_rax_rsp(c,160);n82_mov_rsp_rax(c,272+88);
 n82_mov_rax_rsp(c,456);n82_mov_rsp_rax(c,272+96);
 /* deadline = QPC + QPF/1000*timeout */
 n82_lea_rcx_rsp(c,136);
 n3ir34_call(c,F82_QPF);
 n82_lea_rcx_rsp(c,432);
 n3ir34_call(c,F82_QPC);
 n82_mov_rax_rsp(c,136);
 N82_BYTES(c,0x48,0x31,0xD2,0xB9);u32(c,1000);
 N82_BYTES(c,0x48,0xF7,0xF1);               /* div rcx */
 n82_mov_rcx_rsp(c,128);
 N82_BYTES(c,0x48,0x0F,0xAF,0xC1);          /* imul rax,rcx */
 n82_mov_rcx_rsp(c,432);
 N82_BYTES(c,0x48,0x01,0xC8);               /* rax+=now */
 n82_mov_rsp_rax(c,144);                    /* deadline */
 /* CreateProcessA(NULL,cmdline,NULL,NULL,TRUE,NO_WINDOW,NULL,NULL,
  * &startup,&procinfo) */
 N82_BYTES(c,0x31,0xC9);
 n82_lea_rdx_rsp(c,1024);
 N82_BYTES(c,0x45,0x31,0xC0,0x45,0x31,0xC9);
 n82_mov_rsp_imm64(c,32,1);
 n82_mov_rsp_imm64(c,40,0x08000000u);
 n82_mov_rsp_imm64(c,48,0);
 n82_mov_rsp_imm64(c,56,0);
 n82_lea_rcx_rsp(c,272);
 n82_mov_rsp_rcx(c,64);
 n82_lea_rcx_rsp(c,384);
 n82_mov_rsp_rcx(c,72);
 N82_BYTES(c,0x31,0xC9);
 n82_lea_rdx_rsp(c,1024);
 n3ir34_call(c,F82_CREATE_PROCESS);
 N82_BYTES(c,0x85,0xC0);
 size_t spawn_failed=jcc(c,0x84);
 n82_mov_rax_rsp(c,384);n82_mov_rsp_rax(c,176);   /* hProcess */
 n82_mov_rax_rsp(c,392);n82_mov_rsp_rax(c,184);   /* hThread */
 n82_close_slot(c,160);                     /* write end */
 n82_close_slot(c,168);                     /* devnull */
 n82_close_slot(c,184);                     /* thread */
 const size_t capture_loop=c->n;
 /* PeekNamedPipe(read,NULL,0,NULL,&avail,NULL) */
 n82_mov_rcx_rsp(c,152);
 N82_BYTES(c,0x31,0xD2,0x45,0x31,0xC0,0x45,0x31,0xC9);
 n82_lea_rcx_rsp(c,416);
 n82_mov_rsp_rcx(c,32);
 n82_mov_rsp_imm64(c,40,0);
 n82_mov_rcx_rsp(c,152);
 n3ir34_call(c,F82_PEEK_PIPE);
 N82_BYTES(c,0x85,0xC0);
 size_t peek_failed=jcc(c,0x84);
 n82_mov_eax_rsp(c,416);                    /* avail */
 N82_BYTES(c,0x85,0xC0);
 size_t no_data=jcc(c,0x84);
 /* want = min(avail, 32769-captured) in r8d */
 N82_BYTES(c,0x89,0xC1);                    /* ecx=avail */
 n82_mov_rax_rsp(c,200);
 emit8(c,0x49);emit8(c,0xBA);u64(c,32769);
 N82_BYTES(c,0x4C,0x89,0xD2,0x48,0x29,0xC2); /* rdx=r10-captured=32769-captured */
 N82_BYTES(c,0x48,0x39,0xD1);               /* cmp rcx,rdx */
 size_t want_avail=jcc(c,0x86);             /* jbe */
 N82_BYTES(c,0x48,0x89,0xD1);               /* rcx=rdx */
 rel(c,want_avail,c->n);
 N82_BYTES(c,0x49,0x89,0xC8);               /* r8=rcx want */
 n82_lea_rdx_rsp(c,9216);
 n82_mov_rax_rsp(c,200);
 N82_BYTES(c,0x48,0x01,0xC2);               /* rdx+=captured */
 n82_lea_r9_rsp(c,424);
 n82_mov_rsp_imm64(c,32,0);
 n82_mov_rcx_rsp(c,152);
 n3ir34_call(c,F34_READ);
 N82_BYTES(c,0x85,0xC0);
 size_t read_failed=jcc(c,0x84);
 n82_mov_eax_rsp(c,424);
 N82_BYTES(c,0x85,0xC0);
 size_t read_zero=jcc(c,0x84);
 N82_BYTES(c,0x89,0xC1);
 n82_mov_rax_rsp(c,200);
 N82_BYTES(c,0x48,0x01,0xC8);
 n82_mov_rsp_rax(c,200);
 emit8(c,0x48);emit8(c,0x3D);u32(c,32768);
 size_t output_big=jcc(c,0x87);             /* ja */
 jmp(c,capture_loop);
 rel(c,no_data,c->n);
 /* wait a slice, then deadline check */
 n82_mov_rcx_rsp(c,176);
 emit8(c,0xBA);u32(c,10);
 n3ir34_call(c,F82_WAIT);
 N82_BYTES(c,0x85,0xC0);
 size_t proc_done=jcc(c,0x84);              /* WAIT_OBJECT_0 */
 n82_lea_rcx_rsp(c,432);
 n3ir34_call(c,F82_QPC);
 n82_mov_rax_rsp(c,432);
 n82_mov_rcx_rsp(c,144);
 N82_BYTES(c,0x48,0x39,0xC8);               /* cmp rax,deadline */
 size_t timed_out=jcc(c,0x83);              /* jae */
 jmp(c,capture_loop);
 rel(c,peek_failed,c->n);rel(c,read_failed,c->n);
 rel(c,read_zero,c->n);
 /* pipe closed: wait for process exit (bounded by deadline loop) */
 const size_t wait_loop=c->n;
 n82_mov_rcx_rsp(c,176);
 emit8(c,0xBA);u32(c,10);
 n3ir34_call(c,F82_WAIT);
 N82_BYTES(c,0x85,0xC0);
 size_t wait_done=jcc(c,0x84);
 n82_lea_rcx_rsp(c,432);
 n3ir34_call(c,F82_QPC);
 n82_mov_rax_rsp(c,432);
 n82_mov_rcx_rsp(c,144);
 N82_BYTES(c,0x48,0x39,0xC8);
 size_t wait_timeout=jcc(c,0x83);
 jmp(c,wait_loop);
 rel(c,proc_done,c->n);
 /* process exited: final drain of remaining pipe bytes */
 const size_t drain_loop=c->n;
 n82_mov_rcx_rsp(c,152);
 N82_BYTES(c,0x31,0xD2,0x45,0x31,0xC0,0x45,0x31,0xC9);
 n82_lea_rcx_rsp(c,416);
 n82_mov_rsp_rcx(c,32);
 n82_mov_rsp_imm64(c,40,0);
 n82_mov_rcx_rsp(c,152);
 n3ir34_call(c,F82_PEEK_PIPE);
 N82_BYTES(c,0x85,0xC0);
 size_t drain_done=jcc(c,0x84);
 n82_mov_eax_rsp(c,416);
 N82_BYTES(c,0x85,0xC0);
 size_t drain_empty=jcc(c,0x84);
 N82_BYTES(c,0x89,0xC1);
 n82_mov_rax_rsp(c,200);
 emit8(c,0x49);emit8(c,0xBA);u64(c,32769);
 N82_BYTES(c,0x4C,0x89,0xD2,0x48,0x29,0xC2,0x48,0x39,0xD1);
 size_t drain_want=jcc(c,0x86);
 N82_BYTES(c,0x48,0x89,0xD1);
 rel(c,drain_want,c->n);
 N82_BYTES(c,0x49,0x89,0xC8);
 n82_lea_rdx_rsp(c,9216);
 n82_mov_rax_rsp(c,200);
 N82_BYTES(c,0x48,0x01,0xC2);
 n82_lea_r9_rsp(c,424);
 n82_mov_rsp_imm64(c,32,0);
 n82_mov_rcx_rsp(c,152);
 n3ir34_call(c,F34_READ);
 N82_BYTES(c,0x85,0xC0);
 size_t drain_read_failed=jcc(c,0x84);
 n82_mov_eax_rsp(c,424);
 N82_BYTES(c,0x85,0xC0);
 size_t drain_read_zero=jcc(c,0x84);
 N82_BYTES(c,0x89,0xC1);
 n82_mov_rax_rsp(c,200);
 N82_BYTES(c,0x48,0x01,0xC8);
 n82_mov_rsp_rax(c,200);
 emit8(c,0x48);emit8(c,0x3D);u32(c,32768);
 size_t drain_big=jcc(c,0x87);
 jmp(c,drain_loop);
 rel(c,wait_done,c->n);rel(c,drain_done,c->n);
 rel(c,drain_empty,c->n);rel(c,drain_read_failed,c->n);
 rel(c,drain_read_zero,c->n);
 /* exit code, close handles */
 n82_mov_rcx_rsp(c,176);
 n82_lea_rdx_rsp(c,192);
 n3ir34_call(c,F82_EXIT_CODE);
 n82_close_slot(c,176);
 n82_close_slot(c,152);
 /* NUL scan of capture */
 n82_lea_rax_rsp(c,9216);
 n82_mov_rcx_rsp(c,200);
 N82_BYTES(c,0x48,0x31,0xD2);
 const size_t nul_scan=c->n;
 N82_BYTES(c,0x48,0x39,0xCA);
 size_t nul_done=jcc(c,0x83);
 N82_BYTES(c,0x80,0x3C,0x10,0x00);          /* cmp byte [rax+rdx],0 */
 size_t has_nul=jcc(c,0x84);
 N82_BYTES(c,0x48,0xFF,0xC2);
 jmp(c,nul_scan);
 rel(c,nul_done,c->n);
 /* stdout string + exit number, then leave frame */
 n82_lea_rax_rsp(c,9216);
 n82_mov_rsp_rax(c,464);
 n82_mov_rax_rsp(c,200);
 n82_mov_rsp_rax(c,472);
 n82_make_string(c,464);                    /* rax=stdout tagged */
 N82_BYTES(c,0x49,0x89,0xC4);               /* r12=stdout */
 n82_mov_eax_rsp(c,192);                    /* exit code */
 N82_BYTES(c,0xF2,0x48,0x0F,0x2A,0xC0,
             0x66,0x48,0x0F,0x7E,0xC3);     /* rbx=exit double bits */
 n35_io_frame_leave(c);
 emit8(c,0x41);emit8(c,0x54);               /* push stdout */
 emit8(c,0x53);                             /* push exit */
 n46_new_map(c);
 n65_push_literal(c,m,N65_EXIT_KEY);
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x10);     /* exit value */
 emit8(c,0x50);n46_map_set(c);
 n65_push_literal(c,m,N65_STDOUT_KEY);
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x18);     /* stdout value */
 emit8(c,0x50);n46_map_set(c);
 N82_BYTES(c,0x58,                          /* pop map */
             0x48,0x83,0xC4,0x10,           /* drop exit/stdout */
             0x41,0x5D,                     /* pop r13 */
             0x48,0x83,0xC4,0x08,           /* drop argv */
             0x50);                         /* push map */
 size_t success=0;n82_jump(c,&success);
 /* ---- error exits (frame active unless noted) ---- */
 rel(c,pipe_failed,c->n);
 n35_io_frame_leave(c);
 n82_run_error(c,m,N65_SPAWN_FAILED,jumps,&nj);
 rel(c,nul_failed,c->n);
 n82_close_slot(c,152);n82_close_slot(c,160);
 n35_io_frame_leave(c);
 n82_run_error(c,m,N65_SPAWN_FAILED,jumps,&nj);
 rel(c,spawn_failed,c->n);
 n82_close_slot(c,152);n82_close_slot(c,160);n82_close_slot(c,168);
 n35_io_frame_leave(c);
 n82_run_error(c,m,N65_SPAWN_FAILED,jumps,&nj);
 rel(c,timed_out,c->n);rel(c,wait_timeout,c->n);
 n82_mov_rcx_rsp(c,176);
 emit8(c,0xBA);u32(c,1);
 n3ir34_call(c,F82_TERMINATE);
 n82_mov_rcx_rsp(c,176);
 emit8(c,0xBA);u32(c,0xFFFFFFFFu);
 n3ir34_call(c,F82_WAIT);
 n82_close_slot(c,176);n82_close_slot(c,152);
 n35_io_frame_leave(c);
 n82_run_error(c,m,N65_TIMEOUT,jumps,&nj);
 rel(c,output_big,c->n);rel(c,drain_big,c->n);
 n82_mov_rcx_rsp(c,176);
 emit8(c,0xBA);u32(c,1);
 n3ir34_call(c,F82_TERMINATE);
 n82_mov_rcx_rsp(c,176);
 emit8(c,0xBA);u32(c,0xFFFFFFFFu);
 n3ir34_call(c,F82_WAIT);
 n82_close_slot(c,176);n82_close_slot(c,152);
 n35_io_frame_leave(c);
 n82_run_error(c,m,N65_OUTPUT_TOO_LARGE,jumps,&nj);
 rel(c,has_nul,c->n);
 n35_io_frame_leave(c);
 n82_run_error(c,m,N65_BINARY_UNSUPPORTED2,jumps,&nj);
 n82_finish(c,m,success,jumps,nj);
}
#endif
