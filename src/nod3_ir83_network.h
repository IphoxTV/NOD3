/* M10/M13 network builtins for direct PE64 IR79: TCP client and
 * server over Winsock (WS2_32.dll, second import descriptor, opt-in
 * only when a try_tcp_* builtin is used). Same contract as the
 * General runtime: result maps {"ok","value","error"}, opaque
 * integer handles from a 16-slot table in .data scratch
 * (slot+generation, use after close = "invalid_handle"), mandatory
 * timeouts, 32768-byte send/recv cap, identical host validation.
 * No TLS. IR80 rejects these builtins (declared limit, like the M9
 * system builtins).
 *
 * Scratch layout (F83_SCRATCH, 1024 bytes, zero-initialized):
 *   [0..511]   handle table: 16 entries x
 *              {socket u64, gen i64, used u64, kind u64}
 *              kind 0 = client, 1 = listener (M13); wrong-kind use
 *              is invalid_handle, exactly like a stale handle
 *   [512]      WSAStartup-done flag u64
 *   [520..927] WSADATA
 * Register contract follows nod3_ir82_system.h: RBX/R12 scratch,
 * R13 saved on the evaluation stack at entry and used as scratch,
 * RDI holds the evaluation-stack pointer while an io frame is active.
 * Argument slots stay on the evaluation stack (GC roots) and are
 * overwritten with extracted raw values as validation proceeds.
 */
#ifndef NOD3_IR83_NETWORK_H
#define NOD3_IR83_NETWORK_H

#define N83_MAX_CONN 16
#define N83_MAX_BYTES 32768

static void n83_scratch_lea(Compiler*c,int reg,uint32_t off){
 /* lea reg,[rip+scratch+off] via fixup on F83_SCRATCH */
 if(reg==0){N82_BYTES(c,0x48,0x8D,0x05);}       /* rax */
 else if(reg==1){N82_BYTES(c,0x48,0x8D,0x0D);}  /* rcx */
 else if(reg==2){N82_BYTES(c,0x48,0x8D,0x15);}  /* rdx */
 else{N82_BYTES(c,0x4C,0x8D,0x1D);}             /* r11 */
 fix(c,F83_SCRATCH,(int32_t)off);
}
/* RAX = &table[RBX] (32-byte entries); RDX = table base on entry.
 * Clobbers R10. */
static void n83_entry_rax_from_rbx(Compiler*c){
 N82_BYTES(c,0x49,0x89,0xDA,                /* mov r10,rbx */
             0x49,0xC1,0xE2,0x05,           /* shl r10,5 */
             0x4A,0x8D,0x04,0x12);          /* lea rax,[rdx+r10] */
}
/* RDX = &table[RCX]; RDX = table base on entry. Clobbers R10. */
static void n83_entry_rdx_from_rcx(Compiler*c){
 N82_BYTES(c,0x49,0x89,0xCA,                /* mov r10,rcx */
             0x49,0xC1,0xE2,0x05,           /* shl r10,5 */
             0x4A,0x8D,0x14,0x12);          /* lea rdx,[rdx+r10] */
}
/* WSAStartup once (frame active); failed site recorded for the
 * caller to map to network_failed. Clobbers RAX/RCX/RDX. */
static void n83_wsa_startup(Compiler*c,size_t*failed){
 n83_scratch_lea(c,0,512);
 N82_BYTES(c,0x48,0x83,0x38,0x00);          /* cmp qword[rax],0 */
 size_t started=jcc(c,0x85);
 emit8(c,0xB9);u32(c,0x0202);               /* ecx=MAKEWORD(2,2) */
 n83_scratch_lea(c,2,520);                  /* rdx=&WSADATA */
 n3ir34_call(c,F83_WSA_STARTUP);
 N82_BYTES(c,0x85,0xC0);
 *failed=jcc(c,0x85);
 n83_scratch_lea(c,0,512);
 N82_BYTES(c,0x48,0xC7,0x00,0x01,0,0,0);    /* mov qword[rax],1 */
 rel(c,started,c->n);
}
/* Error block, no io frame active. Stack: [args..., saved r13] with
 * saved on top. Restore r13, drop args, push error payload. */
static void n83_error_block(Compiler*c,const N3IR31Module*m,int nargs,
                            int err,size_t*sites,int nsites,
                            size_t*jumps,int*nj){
 for(int i=0;i<nsites;i++)rel(c,sites[i],c->n);
 N82_BYTES(c,0x41,0x5D);                    /* pop r13 */
 if(nargs){N82_BYTES(c,0x48,0x83,0xC4,(unsigned char)(nargs*8));}
 n82_error_nosave(c,m,err,jumps,nj);
}
/* Error block with an io frame active (rsp is frame-local). */
static void n83_frame_error_block(Compiler*c,const N3IR31Module*m,
                                  int nargs,int err,size_t*sites,
                                  int nsites,size_t*jumps,int*nj){
 for(int i=0;i<nsites;i++)rel(c,sites[i],c->n);
 n35_io_frame_leave(c);
 N82_BYTES(c,0x41,0x5D);                    /* pop r13 */
 if(nargs){N82_BYTES(c,0x48,0x83,0xC4,(unsigned char)(nargs*8));}
 n82_error_nosave(c,m,err,jumps,nj);
}
/* Success: payload in RAX, io frame active. Leave, restore, drop
 * args, push payload, jump to the shared finish. */
static void n83_frame_success(Compiler*c,int nargs,size_t*success){
 n35_io_frame_leave(c);
 N82_BYTES(c,0x41,0x5D);                    /* pop r13 */
 if(nargs){N82_BYTES(c,0x48,0x83,0xC4,(unsigned char)(nargs*8));}
 emit8(c,0x50);                             /* push payload */
 n82_jump(c,success);
}
/* Validate RAX as an integral number in [lo,hi]; result int64 in RAX.
 * Non-numbers (tag exponent 0x7ff), fractions, NaN/inf and range
 * violations jump to the recorded bad sites. Clobbers RCX/R10/XMM. */
static void n83_int_param(Compiler*c,int64_t lo,int64_t hi,
                          size_t*bad,int*nbad){
 N82_BYTES(c,0x48,0x89,0xC1,                /* mov rcx,rax */
             0x48,0xC1,0xE9,0x34,           /* shr rcx,52 */
             0x81,0xE1);u32(c,0x7ff);       /* and ecx,0x7ff */
 N82_BYTES(c,0x81,0xF9);u32(c,0x7ff);       /* cmp ecx,0x7ff */
 bad[(*nbad)++]=jcc(c,0x84);                /* je: tagged/non-finite */
 N82_BYTES(c,0x66,0x48,0x0F,0x6E,0xC0,      /* movq xmm0,rax */
             0xF2,0x48,0x0F,0x2C,0xC8,      /* cvttsd2si rcx,xmm0 */
             0xF2,0x48,0x0F,0x2A,0xC9,      /* cvtsi2sd xmm1,rcx */
             0x66,0x0F,0x2F,0xC1);         /* comisd xmm0,xmm1 */
 bad[(*nbad)++]=jcc(c,0x85);                /* jne: fractional */
 bad[(*nbad)++]=jcc(c,0x8A);                /* jp: NaN */
 if(lo>=-2147483648LL&&lo<=2147483647LL){
  N82_BYTES(c,0x48,0x81,0xF9);u32(c,(uint32_t)(int32_t)lo);
 }else{
  emit8(c,0x49);emit8(c,0xBA);u64(c,(uint64_t)lo);
  N82_BYTES(c,0x4C,0x39,0xD1);              /* cmp rcx,r10 */
 }
 bad[(*nbad)++]=jcc(c,0x8C);                /* jl */
 if(hi>=-2147483648LL&&hi<=2147483647LL){
  N82_BYTES(c,0x48,0x81,0xF9);u32(c,(uint32_t)(int32_t)hi);
 }else{
  emit8(c,0x49);emit8(c,0xBA);u64(c,(uint64_t)hi);
  N82_BYTES(c,0x4C,0x39,0xD1);
 }
 bad[(*nbad)++]=jcc(c,0x8F);                /* jg */
 N82_BYTES(c,0x48,0x89,0xC8);               /* mov rax,rcx */
}
/* Validate RAX raw string as a host, identical rule to General:
 * 1..253 bytes of [A-Za-z0-9._-], first/last alphanumeric, no "..".
 * RAX preserved. Clobbers RCX/RDX/R8/R9. */
static void n83_host_valid(Compiler*c,size_t*bad,int*nbad){
 N82_BYTES(c,0x48,0x8B,0x08);               /* rcx=length */
 N82_BYTES(c,0x48,0x85,0xC9);               /* test rcx,rcx */
 bad[(*nbad)++]=jcc(c,0x84);                /* empty */
 N82_BYTES(c,0x48,0x81,0xF9);u32(c,253);
 bad[(*nbad)++]=jcc(c,0x87);                /* ja: too long */
 /* first byte alphanumeric */
 N82_BYTES(c,0x44,0x8A,0x48,0x08);          /* mov r9b,[rax+8] */
 /* last byte alphanumeric: rdx=len-1 */
 N82_BYTES(c,0x48,0x89,0xCA,0x48,0xFF,0xCA, /* rdx=rcx-1 */
             0x44,0x8A,0x44,0x10,0x08);     /* mov r8b,[rax+rdx+8] */
 for(int which=0;which<2;which++){
  /* check r9b (which=0) then r8b (which=1) is [0-9A-Za-z] */
  const unsigned char cmp_r9[]={0x41,0x80,0xF9};
  const unsigned char cmp_r8[]={0x41,0x80,0xF8};
  const unsigned char*cmpb=which?cmp_r8:cmp_r9;
  size_t ok[3];int nok=0;
  seq(c,cmpb,3);emit8(c,'0');
  size_t below_digit=jcc(c,0x82);          /* jb */
  seq(c,cmpb,3);emit8(c,'9');
  ok[nok++]=jcc(c,0x86);                   /* jbe ok */
  rel(c,below_digit,c->n);
  seq(c,cmpb,3);emit8(c,'A');
  size_t below_upper=jcc(c,0x82);
  seq(c,cmpb,3);emit8(c,'Z');
  ok[nok++]=jcc(c,0x86);
  rel(c,below_upper,c->n);
  seq(c,cmpb,3);emit8(c,'a');
  bad[(*nbad)++]=jcc(c,0x82);              /* jb bad */
  seq(c,cmpb,3);emit8(c,'z');
  bad[(*nbad)++]=jcc(c,0x87);              /* ja bad */
  for(int i=0;i<nok;i++)rel(c,ok[i],c->n);
 }
 /* scan: rdx=index, r8b=previous byte (0 at start) */
 N82_BYTES(c,0x48,0x31,0xD2,                /* xor rdx,rdx */
             0x45,0x31,0xC0);               /* xor r8d,r8d */
 const size_t scan=c->n;
 N82_BYTES(c,0x48,0x39,0xCA);               /* cmp rdx,rcx */
 size_t done=jcc(c,0x83);                   /* jae done */
 N82_BYTES(c,0x44,0x8A,0x4C,0x10,0x08);     /* mov r9b,[rax+rdx+8] */
 /* ".." check */
 N82_BYTES(c,0x41,0x80,0xF9,0x2E);          /* cmp r9b,'.' */
 size_t not_dot=jcc(c,0x85);
 N82_BYTES(c,0x41,0x80,0xF8,0x2E);          /* cmp r8b,'.' */
 bad[(*nbad)++]=jcc(c,0x84);                /* je: ".." */
 rel(c,not_dot,c->n);
 /* charset: alnum or . - _ */
 size_t ok[6];int nok=0;
 N82_BYTES(c,0x41,0x80,0xF9,0x2E);ok[nok++]=jcc(c,0x84);
 N82_BYTES(c,0x41,0x80,0xF9,0x2D);ok[nok++]=jcc(c,0x84);
 N82_BYTES(c,0x41,0x80,0xF9,0x5F);ok[nok++]=jcc(c,0x84);
 N82_BYTES(c,0x41,0x80,0xF9,'0');
 size_t b1=jcc(c,0x82);
 N82_BYTES(c,0x41,0x80,0xF9,'9');ok[nok++]=jcc(c,0x86);
 rel(c,b1,c->n);
 N82_BYTES(c,0x41,0x80,0xF9,'A');
 size_t b2=jcc(c,0x82);
 N82_BYTES(c,0x41,0x80,0xF9,'Z');ok[nok++]=jcc(c,0x86);
 rel(c,b2,c->n);
 N82_BYTES(c,0x41,0x80,0xF9,'a');
 bad[(*nbad)++]=jcc(c,0x82);
 N82_BYTES(c,0x41,0x80,0xF9,'z');
 bad[(*nbad)++]=jcc(c,0x87);
 for(int i=0;i<nok;i++)rel(c,ok[i],c->n);
 N82_BYTES(c,0x45,0x88,0xC8,                /* mov r8b,r9b */
             0x48,0xFF,0xC2);               /* inc rdx */
 jmp(c,scan);
 rel(c,done,c->n);
}
/* Validate RAX as a handle of the given kind (-1 = any); on success
 * RBX=slot, RAX=socket. Clobbers RCX/RDX/R10. */
static void n83_handle_slot_kind(Compiler*c,int kind,size_t*bad,
                                 int*nbad){
 n83_int_param(c,1,9007199254740991LL,bad,nbad);
 N82_BYTES(c,0x48,0xFF,0xC8,                /* dec rax (h-1) */
             0x48,0x89,0xC1,                /* mov rcx,rax */
             0x48,0x83,0xE1,0x0F,           /* and rcx,15 slot */
             0x48,0xC1,0xE8,0x04);          /* shr rax,4 gen */
 n83_scratch_lea(c,2,0);                    /* rdx=table */
 n83_entry_rdx_from_rcx(c);                 /* rdx=entry */
 N82_BYTES(c,0x48,0x83,0x7A,0x10,0x00);     /* cmp qword[rdx+16],0 used */
 bad[(*nbad)++]=jcc(c,0x84);                /* je: free slot */
 N82_BYTES(c,0x48,0x39,0x42,0x08);          /* cmp [rdx+8],rax gen */
 bad[(*nbad)++]=jcc(c,0x85);                /* jne: stale */
 if(kind>=0){
  N82_BYTES(c,0x48,0x83,0x7A,0x18,(unsigned char)kind);
  bad[(*nbad)++]=jcc(c,0x85);               /* jne: wrong kind */
 }
 N82_BYTES(c,0x48,0x89,0xCB,                /* mov rbx,rcx slot */
             0x48,0x8B,0x02);               /* mov rax,[rdx] socket */
}
/* setsockopt timeouts: socket at [rsp+sock_slot], timeout ms (dword)
 * at [rsp+ms_slot]. Frame active. Result ignored like General's
 * best-effort failure mapping is NOT used: General returns
 * send/recv_failed when setsockopt fails; here failure is recorded
 * in the jump sites for the caller to map the same way. */
static void n83_set_timeouts(Compiler*c,uint32_t sock_slot,
                             uint32_t ms_slot,size_t*bad,int*nbad){
 for(int i=0;i<2;i++){
  n82_mov_rcx_rsp(c,sock_slot);
  emit8(c,0xBA);u32(c,0xFFFF);              /* edx=SOL_SOCKET */
  N82_BYTES(c,0x41,0xB8);u32(c,i?0x1006:0x1005); /* r8d=RCV/SNDTIMEO */
  n82_lea_r9_rsp(c,ms_slot);
  n82_mov_rsp_imm32(c,32,4);                /* optlen */
  n3ir34_call(c,F83_SETSOCKOPT);
  N82_BYTES(c,0x85,0xC0);                   /* test eax,eax */
  bad[(*nbad)++]=jcc(c,0x85);               /* jne failed */
 }
}
/* Map WSAGetLastError (frame active) to timeout/closed/other.
 * Emits the error blocks itself; fallthrough is impossible. */
static void n83_wsa_error_blocks(Compiler*c,const N3IR31Module*m,
                                 int nargs,int other_err,
                                 size_t*jumps,int*nj){
 n3ir34_call(c,F83_WSA_LAST_ERROR);
 emit8(c,0x3D);u32(c,10060);                /* WSAETIMEDOUT */
 size_t t1=jcc(c,0x84);
 emit8(c,0x3D);u32(c,10035);                /* WSAEWOULDBLOCK */
 size_t t2=jcc(c,0x84);
 emit8(c,0x3D);u32(c,10054);                /* WSAECONNRESET */
 size_t c1=jcc(c,0x84);
 emit8(c,0x3D);u32(c,10053);                /* WSAECONNABORTED */
 size_t c2=jcc(c,0x84);
 emit8(c,0x3D);u32(c,10057);                /* WSAENOTCONN */
 size_t c3=jcc(c,0x84);
 emit8(c,0x3D);u32(c,10058);                /* WSAESHUTDOWN */
 size_t c4=jcc(c,0x84);
 size_t other=0;n82_jump(c,&other);
 size_t tsites[2]={t1,t2};
 n83_frame_error_block(c,m,nargs,N65_TIMEOUT,tsites,2,jumps,nj);
 size_t csites[4]={c1,c2,c3,c4};
 n83_frame_error_block(c,m,nargs,N65_CLOSED,csites,4,jumps,nj);
 size_t osites[1]={other};
 n83_frame_error_block(c,m,nargs,other_err,osites,1,jumps,nj);
}

/* ---- try_tcp_connect(host, port, timeout_ms) ---- */
static void n83_emit_try_tcp_connect(Compiler*c,const N3IR31Module*m){
 size_t jumps[24];int nj=0;
 size_t bad_host[16];int nbad_host=0;
 size_t denied_host[4];int ndenied_host=0;
 size_t bad_port[8];int nbad_port=0;
 size_t bad_timeout[8];int nbad_timeout=0;
 /* stack [host,port,timeout], timeout on top; save r13 */
 N82_BYTES(c,0x41,0x55);                    /* push r13 */
 /* host: [rsp+24] validate + store raw back */
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x18);     /* mov rax,[rsp+24] */
 n43_untag_string(c);                       /* fatal if not str */
 n83_host_valid(c,bad_host,&nbad_host);
 n85_host_allowlist(c,denied_host,&ndenied_host);
 N82_BYTES(c,0x48,0x89,0x44,0x24,0x18);     /* [rsp+24]=raw host */
 /* port: [rsp+16] */
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x10);
 n83_int_param(c,1,65535,bad_port,&nbad_port);
 N82_BYTES(c,0x48,0x89,0x44,0x24,0x10);
 /* timeout: [rsp+8] */
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x08);
 n83_int_param(c,1,600000,bad_timeout,&nbad_timeout);
 N82_BYTES(c,0x48,0x89,0x44,0x24,0x08);
 /* find free slot -> RBX; none = too_many_connections */
 n83_scratch_lea(c,2,0);                    /* rdx=table */
 N82_BYTES(c,0x48,0x31,0xDB);               /* xor rbx,rbx */
 const size_t slot_scan=c->n;
 N82_BYTES(c,0x48,0x83,0xFB,0x10);          /* cmp rbx,16 */
 size_t no_slot=jcc(c,0x83);                /* jae */
 n83_entry_rax_from_rbx(c);
 N82_BYTES(c,0x48,0x83,0x78,0x10,0x00);     /* cmp qword[rax+16],0 */
 size_t slot_free=jcc(c,0x84);
 N82_BYTES(c,0x48,0xFF,0xC3);               /* inc rbx */
 jmp(c,slot_scan);
 rel(c,slot_free,c->n);
 size_t ok=0;n82_jump(c,&ok);
 n83_error_block(c,m,3,N65_INVALID_HOST,bad_host,nbad_host,jumps,&nj);
 if(ndenied_host)
  n83_error_block(c,m,3,N65_CAPABILITY_DENIED,denied_host,
                  ndenied_host,jumps,&nj);
 n83_error_block(c,m,3,N65_INVALID_PORT,bad_port,nbad_port,jumps,&nj);
 n83_error_block(c,m,3,N65_INVALID_TIMEOUT,bad_timeout,nbad_timeout,
                 jumps,&nj);
 {size_t s[1]={no_slot};
  n83_error_block(c,m,3,N65_TOO_MANY_CONNECTIONS,s,1,jumps,&nj);}
 rel(c,ok,c->n);
 /* frame: host buf64..319, service 320..327, hints 328..375,
  * result 376, ai 384, sock 392, timeout 400, freq 408,
  * deadline 416, now 424, saw_timeout 432, fd_set 448..967,
  * timeval 968, so_error 976, optlen 980, mode 984, service_ptr 992,
  * remain_ms 1000. Eval slots via rdi: [rdi]=saved,[rdi+8]=timeout,
  * [rdi+16]=port,[rdi+24]=raw host. */
 n35_io_frame_enter(c);n82_sub_rsp(c,1600); /* +except fd_set at 1024 */
 N82_BYTES(c,0x48,0x8B,0x47,0x18);          /* mov rax,[rdi+24] host */
 n82_copy_str_to_rsp(c,64);
 /* timeout slot */
 N82_BYTES(c,0x48,0x8B,0x47,0x08);
 n82_mov_rsp_rax(c,400);
 /* format port decimal into service buf (end at rsp+328) */
 N82_BYTES(c,0x48,0x8B,0x47,0x10);          /* rax=port */
 N82_BYTES(c,0x41,0xB9,0x0A,0,0,0);         /* mov r9d,10 (41 B9; 49 B9 would be movabs imm64) */
 n82_lea_r8_rsp(c,328);
 N82_BYTES(c,0x49,0xFF,0xC8,                /* dec r8 */
             0x41,0xC6,0x00,0x00);          /* mov byte[r8],0 */
 const size_t digit_loop=c->n;
 N82_BYTES(c,0x48,0x31,0xD2,                /* xor rdx,rdx */
             0x49,0xF7,0xF1,                /* div r9 */
             0x80,0xC2,0x30,                /* add dl,'0' */
             0x49,0xFF,0xC8,                /* dec r8 */
             0x41,0x88,0x10,                /* mov [r8],dl */
             0x48,0x85,0xC0);               /* test rax,rax */
 size_t digit_more=jcc(c,0x85);rel(c,digit_more,digit_loop);
 N82_BYTES(c,0x4C,0x89,0xC0);               /* rax=r8 service ptr */
 n82_mov_rsp_rax(c,992);
 size_t startup_failed=0;
 n83_wsa_startup(c,&startup_failed);
 /* hints: family AF_UNSPEC=0, socktype SOCK_STREAM=1, protocol 6 */
 n82_lea_rax_rsp(c,328);
 N82_BYTES(c,0x31,0xC9);                    /* xor ecx,ecx */
 const size_t zero_hints=c->n;
 N82_BYTES(c,0xC6,0x04,0x08,0x00,0x48,0xFF,0xC1,
             0x48,0x83,0xF9,0x30);
 size_t zero_more=jcc(c,0x82);rel(c,zero_more,zero_hints);
 n82_mov_rsp_imm32(c,328+8,1);              /* ai_socktype */
 n82_mov_rsp_imm32(c,328+12,6);             /* ai_protocol */
 /* getaddrinfo(host, service, hints, &result) */
 n82_mov_rax_rsp(c,992);
 N82_BYTES(c,0x48,0x89,0xC2);               /* rdx=service */
 n82_lea_r8_rsp(c,328);
 n82_lea_r9_rsp(c,376);
 n82_mov_rsp_imm32(c,376,0);
 n82_mov_rsp_imm32(c,380,0);
 n82_lea_rcx_rsp(c,64);                     /* rcx=host buf */
 n3ir34_call(c,F83_GETADDRINFO);
 N82_BYTES(c,0x85,0xC0);
 size_t dns_failed=jcc(c,0x85);
 n82_mov_rax_rsp(c,376);
 N82_BYTES(c,0x48,0x85,0xC0);
 size_t dns_null=jcc(c,0x84);
 n82_mov_rsp_rax(c,384);                    /* ai=result */
 n82_mov_rsp_imm32(c,432,0);                /* saw_timeout=0 */
 /* deadline = QPC + QPF/1000*timeout */
 n82_lea_rcx_rsp(c,408);
 n3ir34_call(c,F82_QPF);
 n82_mov_rax_rsp(c,408);
 N82_BYTES(c,0x48,0x85,0xC0);               /* freq==0: no div by zero */
 size_t qpf_failed=jcc(c,0x84);
 n82_lea_rcx_rsp(c,424);
 n3ir34_call(c,F82_QPC);
 n82_mov_rax_rsp(c,408);
 N82_BYTES(c,0x48,0x31,0xD2,0xB9);u32(c,1000);
 N82_BYTES(c,0x48,0xF7,0xF1);               /* div rcx: ticks per ms */
 n82_mov_rcx_rsp(c,400);
 N82_BYTES(c,0x48,0x0F,0xAF,0xC1);          /* imul rax,rcx */
 n82_mov_rcx_rsp(c,424);
 N82_BYTES(c,0x48,0x01,0xC8);               /* rax+=now */
 n82_mov_rsp_rax(c,416);                    /* deadline */
 const size_t ai_loop=c->n;
 /* remain check */
 n82_lea_rcx_rsp(c,424);
 n3ir34_call(c,F82_QPC);
 n82_mov_rax_rsp(c,416);
 n82_mov_rcx_rsp(c,424);
 N82_BYTES(c,0x48,0x29,0xC8);               /* rax=deadline-now */
 size_t expired=jcc(c,0x8E);                /* jle */
 /* remain_ms = ticks*1000/freq */
 N82_BYTES(c,0x48,0x69,0xC0);u32(c,1000);   /* imul rax,rax,1000 */
 N82_BYTES(c,0x48,0x31,0xD2);
 n82_mov_rcx_rsp(c,408);
 N82_BYTES(c,0x48,0xF7,0xF1);               /* div rcx */
 n82_mov_rsp_rax(c,1000);                   /* remain_ms */
 /* socket(ai_family, ai_socktype, ai_protocol) */
 n82_mov_rax_rsp(c,384);
 N82_BYTES(c,0x8B,0x48,0x04,                /* ecx=[rax+4] family */
             0x8B,0x50,0x08,                /* edx=[rax+8] socktype */
             0x44,0x8B,0x40,0x0C);          /* r8d=[rax+12] protocol */
 n3ir34_call(c,F83_SOCKET);
 N82_BYTES(c,0x48,0x83,0xF8,0xFF);          /* cmp rax,-1 */
 size_t socket_failed=jcc(c,0x84);
 N82_BYTES(c,0x49,0x89,0xC5);               /* r13=socket */
 n82_mov_rsp_rax(c,392);
 /* ioctlsocket(sock, FIONBIO, &mode=1) */
 n82_mov_rsp_imm32(c,984,1);
 n82_mov_rcx_rsp(c,392);
 emit8(c,0xBA);u32(c,0x8004667Eu);
 n82_lea_r8_rsp(c,984);
 n3ir34_call(c,F83_IOCTLSOCKET);
 N82_BYTES(c,0x85,0xC0);
 size_t ioctl_failed=jcc(c,0x85);
 /* connect(sock, ai_addr, ai_addrlen) */
 n82_mov_rcx_rsp(c,392);
 n82_mov_rax_rsp(c,384);
 N82_BYTES(c,0x48,0x8B,0x50,0x20,           /* rdx=[rax+32] addr */
             0x44,0x8B,0x40,0x10);          /* r8d=[rax+16] addrlen */
 n3ir34_call(c,F83_CONNECT);
 N82_BYTES(c,0x85,0xC0);
 size_t connected=jcc(c,0x84);
 n3ir34_call(c,F83_WSA_LAST_ERROR);
 emit8(c,0x3D);u32(c,10035);                /* WSAEWOULDBLOCK */
 size_t not_wouldblock=jcc(c,0x85);
 /* select(0,NULL,&writefds,&exceptfds,&timeval): a refused
  * nonblocking connect signals exceptfds on Windows, not writefds;
  * without it select waits the full timeout (CI #18). */
 n82_mov_rsp_imm32(c,448,1);                /* fd_count=1 */
 n82_mov_rax_rsp(c,392);
 n82_mov_rsp_rax(c,456);                    /* fd_array[0]=sock */
 n82_mov_rsp_imm32(c,1024,1);               /* except fd_count=1 */
 n82_mov_rax_rsp(c,392);
 n82_mov_rsp_rax(c,1032);                   /* except fd_array[0]=sock */
 n82_mov_rax_rsp(c,1000);                   /* remain_ms */
 N82_BYTES(c,0x48,0x31,0xD2,0xB9);u32(c,1000);
 N82_BYTES(c,0x48,0xF7,0xF1);               /* rax=sec, rdx=ms rem */
 n82_mov_rsp_rax(c,968);                    /* timeval sec (i32) */
 N82_BYTES(c,0x48,0x89,0xD0,                /* rax=rdx */
             0x48,0x69,0xC0);u32(c,1000);   /* imul rax,rax,1000 usec */
 n82_mov_rsp_rax(c,972);
 N82_BYTES(c,0x31,0xC9,0x31,0xD2);          /* ecx=0,edx=0 */
 n82_lea_r8_rsp(c,448);
 n82_lea_r9_rsp(c,1024);                    /* r9=&exceptfds */
 n82_lea_rcx_rsp(c,968);
 n82_mov_rsp_rcx(c,32);                     /* arg5=&timeval */
 N82_BYTES(c,0x31,0xC9,0x31,0xD2);
 n3ir34_call(c,F83_SELECT);
 N82_BYTES(c,0x85,0xC0);
 size_t select_timeout=jcc(c,0x84);
 size_t select_failed=jcc(c,0x88);          /* js */
 /* getsockopt(sock,SOL_SOCKET,SO_ERROR,&so_error,&optlen) */
 n82_mov_rsp_imm32(c,980,4);
 n82_mov_rcx_rsp(c,392);
 emit8(c,0xBA);u32(c,0xFFFF);
 N82_BYTES(c,0x41,0xB8);u32(c,0x1007);
 n82_lea_r9_rsp(c,976);
 n82_lea_rcx_rsp(c,980);
 n82_mov_rsp_rcx(c,32);
 n82_mov_rcx_rsp(c,392);
 n3ir34_call(c,F83_GETSOCKOPT);
 N82_BYTES(c,0x85,0xC0);
 size_t opt_failed=jcc(c,0x85);
 n82_mov_eax_rsp(c,976);
 N82_BYTES(c,0x85,0xC0);
 size_t opt_error=jcc(c,0x85);
 rel(c,connected,c->n);
 /* back to blocking */
 n82_mov_rsp_imm32(c,984,0);
 n82_mov_rcx_rsp(c,392);
 emit8(c,0xBA);u32(c,0x8004667Eu);
 n82_lea_r8_rsp(c,984);
 n3ir34_call(c,F83_IOCTLSOCKET);
 N82_BYTES(c,0x85,0xC0);
 size_t unblock_failed=jcc(c,0x85);
 /* freeaddrinfo(result); store table entry; payload handle */
 n82_mov_rcx_rsp(c,376);
 n3ir34_call(c,F83_FREEADDRINFO);
 n83_scratch_lea(c,2,0);
 n83_entry_rax_from_rbx(c);
 n82_mov_rcx_rsp(c,392);
 N82_BYTES(c,0x48,0x89,0x08,                /* [rax]=socket */
             0x48,0xC7,0x40,0x10,0x01,0,0,0,/* [rax+16]=used */
             0x48,0xC7,0x40,0x18,0,0,0,0,   /* [rax+24]=kind client */
             0x48,0x8B,0x48,0x08);          /* rcx=[rax+8] gen */
 N82_BYTES(c,0x48,0xC1,0xE1,0x04,           /* shl rcx,4 */
             0x48,0x01,0xD9,                /* rcx+=rbx slot */
             0x48,0xFF,0xC1,                /* inc rcx handle */
             0xF2,0x48,0x0F,0x2A,0xC1,      /* cvtsi2sd xmm0,rcx */
             0x66,0x48,0x0F,0x7E,0xC0);     /* movq rax,xmm0 */
 size_t success=0;
 n83_frame_success(c,3,&success);
 /* close current socket and advance to next addrinfo */
 rel(c,ioctl_failed,c->n);rel(c,not_wouldblock,c->n);
 rel(c,select_failed,c->n);rel(c,opt_failed,c->n);
 rel(c,opt_error,c->n);rel(c,unblock_failed,c->n);
 n82_mov_rcx_rsp(c,392);
 n3ir34_call(c,F83_CLOSESOCKET);
 size_t advance=0;n82_jump(c,&advance);
 rel(c,select_timeout,c->n);
 n82_mov_rsp_imm32(c,432,1);                /* saw_timeout=1 */
 n82_mov_rcx_rsp(c,392);
 n3ir34_call(c,F83_CLOSESOCKET);
 rel(c,advance,c->n);rel(c,socket_failed,c->n);
 n82_mov_rax_rsp(c,384);
 N82_BYTES(c,0x48,0x8B,0x40,0x28);          /* rax=[rax+40] next */
 n82_mov_rsp_rax(c,384);
 N82_BYTES(c,0x48,0x85,0xC0);
 size_t more_ai=jcc(c,0x85);rel(c,more_ai,ai_loop);
 /* exhausted: freeaddrinfo, timeout or connect_failed */
 n82_mov_rcx_rsp(c,376);
 n3ir34_call(c,F83_FREEADDRINFO);
 n82_mov_eax_rsp(c,432);
 N82_BYTES(c,0x85,0xC0);
 size_t was_timeout=jcc(c,0x85);
 size_t fail_connect=0;n82_jump(c,&fail_connect);
 rel(c,expired,c->n);
 n82_mov_rsp_imm32(c,432,1);
 n82_mov_rcx_rsp(c,376);
 n3ir34_call(c,F83_FREEADDRINFO);
 rel(c,was_timeout,c->n);
 size_t fail_timeout=0;n82_jump(c,&fail_timeout);
 rel(c,qpf_failed,c->n);
 n82_mov_rcx_rsp(c,376);
 n3ir34_call(c,F83_FREEADDRINFO);
 size_t qpf_jump=0;n82_jump(c,&qpf_jump);
 {size_t s[2]={startup_failed,qpf_jump};
  n83_frame_error_block(c,m,3,N65_NETWORK_FAILED,s,2,jumps,&nj);}
 {size_t s[2]={dns_failed,dns_null};
  n83_frame_error_block(c,m,3,N65_DNS_FAILED,s,2,jumps,&nj);}
 {size_t s[1]={fail_connect};
  n83_frame_error_block(c,m,3,N65_CONNECT_FAILED,s,1,jumps,&nj);}
 {size_t s[1]={fail_timeout};
  n83_frame_error_block(c,m,3,N65_TIMEOUT,s,1,jumps,&nj);}
 n82_finish(c,m,success,jumps,nj);
}

/* ---- try_tcp_send(handle, data, timeout_ms) ---- */
static void n83_emit_try_tcp_send(Compiler*c,const N3IR31Module*m){
 size_t jumps[24];int nj=0;
 size_t bad_handle[16];int nbad_handle=0;
 size_t bad_timeout[8];int nbad_timeout=0;
 size_t bad_size[4];int nbad_size=0;
 N82_BYTES(c,0x41,0x55);                    /* push r13 */
 /* handle [rsp+24] -> socket stored back, slot in RBX */
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x18);
 n83_handle_slot_kind(c,0,bad_handle,&nbad_handle);
 N82_BYTES(c,0x48,0x89,0x44,0x24,0x18);
 /* data [rsp+16]: untag (fatal if not str), length cap */
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x10);
 n43_untag_string(c);
 N82_BYTES(c,0x48,0x8B,0x08);               /* rcx=length */
 N82_BYTES(c,0x48,0x81,0xF9);u32(c,N83_MAX_BYTES);
 bad_size[nbad_size++]=jcc(c,0x87);         /* ja too_large */
 N82_BYTES(c,0x48,0x89,0x44,0x24,0x10);     /* [rsp+16]=raw data */
 /* timeout [rsp+8] */
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x08);
 n83_int_param(c,1,600000,bad_timeout,&nbad_timeout);
 N82_BYTES(c,0x48,0x89,0x44,0x24,0x08);
 size_t ok=0;n82_jump(c,&ok);
 n83_error_block(c,m,3,N65_INVALID_HANDLE,bad_handle,nbad_handle,
                 jumps,&nj);
 n83_error_block(c,m,3,N65_TOO_LARGE,bad_size,nbad_size,jumps,&nj);
 n83_error_block(c,m,3,N65_INVALID_TIMEOUT,bad_timeout,nbad_timeout,
                 jumps,&nj);
 rel(c,ok,c->n);
 /* frame slots: sock 64, data 72, len 80, sent 88, timeout dword 96.
  * Eval via rdi: [rdi]=saved,[rdi+8]=timeout,[rdi+16]=raw data,
  * [rdi+24]=socket. */
 n35_io_frame_enter(c);n82_sub_rsp(c,128);
 N82_BYTES(c,0x48,0x8B,0x47,0x18);n82_mov_rsp_rax(c,64);
 N82_BYTES(c,0x48,0x8B,0x47,0x10);n82_mov_rsp_rax(c,72);
 N82_BYTES(c,0x48,0x8B,0x08);               /* rcx=[rax] len */
 n82_mov_rsp_rcx(c,80);
 N82_BYTES(c,0x48,0x8B,0x47,0x08);n82_mov_rsp_rax(c,96);
 n82_mov_rsp_imm32(c,88,0);
 n82_mov_rsp_imm32(c,92,0);
 size_t bad_opt[4];int nbad_opt=0;
 n83_set_timeouts(c,64,96,bad_opt,&nbad_opt);
 const size_t send_loop=c->n;
 n82_mov_rax_rsp(c,88);                     /* sent */
 n82_mov_rcx_rsp(c,80);                     /* len */
 N82_BYTES(c,0x48,0x39,0xC8);               /* cmp rax,rcx */
 size_t all_sent=jcc(c,0x83);               /* jae */
 /* send(sock, data+8+sent, len-sent, 0) */
 n82_mov_rcx_rsp(c,64);
 n82_mov_rax_rsp(c,72);
 N82_BYTES(c,0x48,0x8D,0x50,0x08);          /* rdx=data+8 */
 n82_mov_rax_rsp(c,88);
 N82_BYTES(c,0x48,0x01,0xC2);               /* rdx+=sent */
 n82_mov_rax_rsp(c,80);
 n82_mov_rcx_rsp(c,88);
 N82_BYTES(c,0x48,0x29,0xC8,                /* rax=len-sent */
             0x49,0x89,0xC0,                /* r8=rax */
             0x45,0x31,0xC9);               /* r9d=0 flags */
 n82_mov_rcx_rsp(c,64);
 n3ir34_call(c,F83_SEND);
 N82_BYTES(c,0x85,0xC0);
 size_t send_error=jcc(c,0x88);             /* js */
 size_t send_zero=jcc(c,0x84);
 N82_BYTES(c,0x89,0xC1);                    /* ecx=eax */
 n82_mov_rax_rsp(c,88);
 N82_BYTES(c,0x48,0x01,0xC8);
 n82_mov_rsp_rax(c,88);
 jmp(c,send_loop);
 rel(c,all_sent,c->n);
 n82_mov_rax_rsp(c,88);
 N82_BYTES(c,0xF2,0x48,0x0F,0x2A,0xC0,      /* cvtsi2sd xmm0,rax */
             0x66,0x48,0x0F,0x7E,0xC0);
 size_t success=0;
 n83_frame_success(c,3,&success);
 {size_t s[1]={send_zero};
  n83_frame_error_block(c,m,3,N65_CLOSED,s,1,jumps,&nj);}
 n83_frame_error_block(c,m,3,N65_SEND_FAILED,bad_opt,nbad_opt,
                       jumps,&nj);
 rel(c,send_error,c->n);
 n83_wsa_error_blocks(c,m,3,N65_SEND_FAILED,jumps,&nj);
 n82_finish(c,m,success,jumps,nj);
}

/* ---- try_tcp_recv(handle, max_bytes, timeout_ms) ---- */
static void n83_emit_try_tcp_recv(Compiler*c,const N3IR31Module*m){
 size_t jumps[24];int nj=0;
 size_t bad_handle[16];int nbad_handle=0;
 size_t bad_size[8];int nbad_size=0;
 size_t bad_big[8];int nbad_big=0;
 size_t bad_timeout[8];int nbad_timeout=0;
 N82_BYTES(c,0x41,0x55);
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x18);     /* handle */
 n83_handle_slot_kind(c,0,bad_handle,&nbad_handle);
 N82_BYTES(c,0x48,0x89,0x44,0x24,0x18);     /* socket */
 /* max_bytes [rsp+16]: >32768 too_large, else 1..32768 invalid_size.
  * General checks too_large first for integral numbers. */
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x10);
 n83_int_param(c,1,9007199254740991LL,bad_size,&nbad_size);
 N82_BYTES(c,0x48,0x81,0xF8);u32(c,N83_MAX_BYTES);
 bad_big[nbad_big++]=jcc(c,0x87);           /* ja */
 N82_BYTES(c,0x48,0x89,0x44,0x24,0x10);
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x08);     /* timeout */
 n83_int_param(c,1,600000,bad_timeout,&nbad_timeout);
 N82_BYTES(c,0x48,0x89,0x44,0x24,0x08);
 size_t ok=0;n82_jump(c,&ok);
 n83_error_block(c,m,3,N65_INVALID_HANDLE,bad_handle,nbad_handle,
                 jumps,&nj);
 n83_error_block(c,m,3,N65_INVALID_SIZE,bad_size,nbad_size,jumps,&nj);
 n83_error_block(c,m,3,N65_TOO_LARGE,bad_big,nbad_big,jumps,&nj);
 n83_error_block(c,m,3,N65_INVALID_TIMEOUT,bad_timeout,nbad_timeout,
                 jumps,&nj);
 rel(c,ok,c->n);
 /* frame: slots 64 sock,72 max,80 timeout dword,88 got,
  * make-string slots 96/104/112, buffer 1024..33791. */
 n35_io_frame_enter(c);
 N82_BYTES(c,0x48,0x89,0xE0);               /* rax=rsp */
 const size_t probe=c->n;
 N82_BYTES(c,0x48,0x2D);u32(c,4096);
 N82_BYTES(c,0x80,0x08,0x00);
 N82_BYTES(c,0x48,0x8D,0x8C,0x24);u32(c,(uint32_t)-33792);
 N82_BYTES(c,0x48,0x39,0xC8);
 size_t probe_more=jcc(c,0x87);rel(c,probe_more,probe);
 n82_sub_rsp(c,33792);
 N82_BYTES(c,0x48,0x8B,0x47,0x18);n82_mov_rsp_rax(c,64);
 N82_BYTES(c,0x48,0x8B,0x47,0x10);n82_mov_rsp_rax(c,72);
 N82_BYTES(c,0x48,0x8B,0x47,0x08);n82_mov_rsp_rax(c,80);
 size_t bad_opt[4];int nbad_opt=0;
 n83_set_timeouts(c,64,80,bad_opt,&nbad_opt);
 /* recv(sock, buf, max, 0) */
 n82_mov_rcx_rsp(c,64);
 n82_lea_rdx_rsp(c,1024);
 n82_mov_rax_rsp(c,72);
 N82_BYTES(c,0x49,0x89,0xC0,                /* r8=max */
             0x45,0x31,0xC9);               /* r9d=0 */
 n82_mov_rcx_rsp(c,64);
 n3ir34_call(c,F83_RECV);
 N82_BYTES(c,0x85,0xC0);
 size_t recv_error=jcc(c,0x88);
 size_t recv_zero=jcc(c,0x84);
 N82_BYTES(c,0x89,0xC1);
 n82_mov_rsp_rcx(c,88);                     /* got */
 /* NUL scan */
 n82_lea_rax_rsp(c,1024);
 n82_mov_rcx_rsp(c,88);
 N82_BYTES(c,0x48,0x31,0xD2);
 const size_t nul_scan=c->n;
 N82_BYTES(c,0x48,0x39,0xCA);
 size_t nul_done=jcc(c,0x83);
 N82_BYTES(c,0x80,0x3C,0x10,0x00);
 size_t has_nul=jcc(c,0x84);
 N82_BYTES(c,0x48,0xFF,0xC2);
 jmp(c,nul_scan);
 rel(c,nul_done,c->n);
 n82_lea_rax_rsp(c,1024);
 n82_mov_rsp_rax(c,96);
 n82_mov_rax_rsp(c,88);
 n82_mov_rsp_rax(c,104);
 n82_make_string(c,96);                     /* rax=tagged string */
 size_t success=0;
 n83_frame_success(c,3,&success);
 {size_t s[1]={recv_zero};
  n83_frame_error_block(c,m,3,N65_CLOSED,s,1,jumps,&nj);}
 {size_t s[1]={has_nul};
  n83_frame_error_block(c,m,3,N65_BINARY_UNSUPPORTED2,s,1,jumps,&nj);}
 n83_frame_error_block(c,m,3,N65_RECV_FAILED,bad_opt,nbad_opt,
                       jumps,&nj);
 rel(c,recv_error,c->n);
 n83_wsa_error_blocks(c,m,3,N65_RECV_FAILED,jumps,&nj);
 n82_finish(c,m,success,jumps,nj);
}

/* ---- try_tcp_close(handle) ---- */
static void n83_emit_try_tcp_close(Compiler*c,const N3IR31Module*m){
 size_t jumps[16];int nj=0;
 size_t bad_handle[16];int nbad_handle=0;
 N82_BYTES(c,0x41,0x55);                    /* push r13 */
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x08);     /* handle [rsp+8] */
 n83_handle_slot_kind(c,-1,bad_handle,&nbad_handle);/* RBX=slot, RAX=socket */
 N82_BYTES(c,0x48,0x89,0x44,0x24,0x08);     /* store socket */
 size_t ok=0;n82_jump(c,&ok);
 n83_error_block(c,m,1,N65_INVALID_HANDLE,bad_handle,nbad_handle,
                 jumps,&nj);
 rel(c,ok,c->n);
 n35_io_frame_enter(c);
 N82_BYTES(c,0x48,0x8B,0x4F,0x08);          /* rcx=[rdi+8] socket */
 n3ir34_call(c,F83_CLOSESOCKET);
 /* mark free, generation++ */
 n83_scratch_lea(c,2,0);
 n83_entry_rax_from_rbx(c);
 N82_BYTES(c,0x48,0xC7,0x40,0x10,0,0,0,0,   /* used=0 */
             0x48,0xFF,0x40,0x08);          /* gen++ */
 n43_emit_u64(c,N43_NIL);
 size_t success=0;
 n83_frame_success(c,1,&success);
 n82_finish(c,m,success,jumps,nj);
}

/* Find a free handle slot into RBX (no frame active); records the
 * no-slot jump site. Clobbers RAX/RDX/R10. */
static void n83_find_free_slot(Compiler*c,size_t*no_slot){
 n83_scratch_lea(c,2,0);                    /* rdx=table */
 N82_BYTES(c,0x48,0x31,0xDB);               /* xor rbx,rbx */
 const size_t scan=c->n;
 N82_BYTES(c,0x48,0x83,0xFB,0x10);          /* cmp rbx,16 */
 *no_slot=jcc(c,0x83);                      /* jae: table full */
 n83_entry_rax_from_rbx(c);
 N82_BYTES(c,0x48,0x83,0x78,0x10,0x00);     /* cmp qword[rax+16],0 */
 size_t free_slot=jcc(c,0x84);
 N82_BYTES(c,0x48,0xFF,0xC3);               /* inc rbx */
 jmp(c,scan);
 rel(c,free_slot,c->n);
}

/* ---- try_tcp_listen(host, port) ---- M13 server.
 * Value is {"handle":int,"port":int}; port 0 = ephemeral. */
static void n83_emit_try_tcp_listen(Compiler*c,const N3IR31Module*m){
 size_t jumps[24];int nj=0;
 size_t bad_host[16];int nbad_host=0;
 size_t denied_host[4];int ndenied_host=0;
 size_t bad_port[8];int nbad_port=0;
 N82_BYTES(c,0x41,0x55);                    /* push r13 */
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x10);     /* host [rsp+16] */
 n43_untag_string(c);
 n83_host_valid(c,bad_host,&nbad_host);
 n85_host_allowlist(c,denied_host,&ndenied_host);
 N82_BYTES(c,0x48,0x89,0x44,0x24,0x10);
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x08);     /* port [rsp+8] */
 n83_int_param(c,0,65535,bad_port,&nbad_port);
 N82_BYTES(c,0x48,0x89,0x44,0x24,0x08);
 size_t no_slot=0;
 n83_find_free_slot(c,&no_slot);            /* RBX=slot */
 size_t ok=0;n82_jump(c,&ok);
 n83_error_block(c,m,2,N65_INVALID_HOST,bad_host,nbad_host,jumps,&nj);
 if(ndenied_host)
  n83_error_block(c,m,2,N65_CAPABILITY_DENIED,denied_host,
                  ndenied_host,jumps,&nj);
 n83_error_block(c,m,2,N65_INVALID_PORT,bad_port,nbad_port,jumps,&nj);
 {size_t s[1]={no_slot};
  n83_error_block(c,m,2,N65_TOO_MANY_CONNECTIONS,s,1,jumps,&nj);}
 rel(c,ok,c->n);
 /* frame: host 64..319, service 320..327, hints 328..375,
  * result 376, ai 384, sock 392, saw_in_use 400, saw_listen 408,
  * sockaddr 416..543, addrlen 544, bound_port 552, handle_val 560,
  * port_val 568. Eval via rdi: [rdi]=saved,[rdi+8]=port,
  * [rdi+16]=raw host. */
 n35_io_frame_enter(c);n82_sub_rsp(c,1024);
 N82_BYTES(c,0x48,0x8B,0x47,0x10);          /* raw host */
 n82_copy_str_to_rsp(c,64);
 n82_mov_rsp_imm32(c,400,0);n82_mov_rsp_imm32(c,404,0);
 n82_mov_rsp_imm32(c,408,0);n82_mov_rsp_imm32(c,412,0);
 /* format port decimal into service buf (end at rsp+328) */
 N82_BYTES(c,0x48,0x8B,0x47,0x08);          /* rax=port */
 N82_BYTES(c,0x41,0xB9,0x0A,0,0,0);         /* mov r9d,10 */
 n82_lea_r8_rsp(c,328);
 N82_BYTES(c,0x49,0xFF,0xC8,                /* dec r8 */
             0x41,0xC6,0x00,0x00);          /* mov byte[r8],0 */
 const size_t digit_loop=c->n;
 N82_BYTES(c,0x48,0x31,0xD2,                /* xor rdx,rdx */
             0x49,0xF7,0xF1,                /* div r9 */
             0x80,0xC2,0x30,                /* add dl,'0' */
             0x49,0xFF,0xC8,                /* dec r8 */
             0x41,0x88,0x10,                /* mov [r8],dl */
             0x48,0x85,0xC0);               /* test rax,rax */
 size_t digit_more=jcc(c,0x85);rel(c,digit_more,digit_loop);
 N82_BYTES(c,0x4C,0x89,0xC0);               /* rax=r8 service ptr */
 n82_mov_rsp_rax(c,576);
 size_t startup_failed=0;
 n83_wsa_startup(c,&startup_failed);
 /* hints: flags AI_PASSIVE=1, family AF_UNSPEC=0, socktype 1, proto 6 */
 n82_lea_rax_rsp(c,328);
 N82_BYTES(c,0x31,0xC9);                    /* xor ecx,ecx */
 const size_t zero_hints=c->n;
 N82_BYTES(c,0xC6,0x04,0x08,0x00,0x48,0xFF,0xC1,
             0x48,0x83,0xF9,0x30);
 size_t zero_more=jcc(c,0x82);rel(c,zero_more,zero_hints);
 n82_mov_rsp_imm32(c,328,1);                /* ai_flags=AI_PASSIVE */
 n82_mov_rsp_imm32(c,328+8,1);              /* ai_socktype */
 n82_mov_rsp_imm32(c,328+12,6);             /* ai_protocol */
 n82_mov_rax_rsp(c,576);
 N82_BYTES(c,0x48,0x89,0xC2);               /* rdx=service */
 n82_lea_r8_rsp(c,328);
 n82_lea_r9_rsp(c,376);
 n82_mov_rsp_imm32(c,376,0);
 n82_mov_rsp_imm32(c,380,0);
 n82_lea_rcx_rsp(c,64);
 n3ir34_call(c,F83_GETADDRINFO);
 N82_BYTES(c,0x85,0xC0);
 size_t dns_failed=jcc(c,0x85);
 n82_mov_rax_rsp(c,376);
 N82_BYTES(c,0x48,0x85,0xC0);
 size_t dns_null=jcc(c,0x84);
 n82_mov_rsp_rax(c,384);                    /* ai=result */
 const size_t ai_loop=c->n;
 n82_mov_rax_rsp(c,384);
 N82_BYTES(c,0x8B,0x48,0x04,                /* ecx=[rax+4] family */
             0x8B,0x50,0x08,                /* edx=[rax+8] socktype */
             0x44,0x8B,0x40,0x0C);          /* r8d=[rax+12] protocol */
 n3ir34_call(c,F83_SOCKET);
 N82_BYTES(c,0x48,0x83,0xF8,0xFF);          /* cmp rax,-1 */
 size_t socket_failed=jcc(c,0x84);
 n82_mov_rsp_rax(c,392);                    /* sock */
 /* bind(sock, ai_addr, ai_addrlen) */
 n82_mov_rcx_rsp(c,392);
 n82_mov_rax_rsp(c,384);
 N82_BYTES(c,0x48,0x8B,0x50,0x20,           /* rdx=[rax+32] addr */
             0x44,0x8B,0x40,0x10);          /* r8d=[rax+16] addrlen */
 n3ir34_call(c,F83_BIND);
 N82_BYTES(c,0x85,0xC0);
 size_t bound=jcc(c,0x84);
 n3ir34_call(c,F83_WSA_LAST_ERROR);
 emit8(c,0x3D);u32(c,10048);                /* WSAEADDRINUSE */
 size_t not_in_use=jcc(c,0x85);
 n82_mov_rsp_imm32(c,400,1);                /* saw_in_use=1 */
 rel(c,not_in_use,c->n);
 n82_mov_rcx_rsp(c,392);
 n3ir34_call(c,F83_CLOSESOCKET);
 size_t advance1=0;n82_jump(c,&advance1);
 rel(c,bound,c->n);
 /* listen(sock, 16) */
 n82_mov_rcx_rsp(c,392);
 emit8(c,0xBA);u32(c,16);                   /* edx=backlog */
 n3ir34_call(c,F83_LISTEN);
 N82_BYTES(c,0x85,0xC0);
 size_t listening=jcc(c,0x84);
 n82_mov_rsp_imm32(c,408,1);                /* saw_listen_failed=1 */
 n82_mov_rcx_rsp(c,392);
 n3ir34_call(c,F83_CLOSESOCKET);
 size_t advance2=0;n82_jump(c,&advance2);
 rel(c,advance1,c->n);rel(c,advance2,c->n);
 rel(c,socket_failed,c->n);
 n82_mov_rax_rsp(c,384);
 N82_BYTES(c,0x48,0x8B,0x40,0x28);          /* rax=[rax+40] next */
 n82_mov_rsp_rax(c,384);
 N82_BYTES(c,0x48,0x85,0xC0);
 size_t more_ai=jcc(c,0x85);rel(c,more_ai,ai_loop);
 /* exhausted: freeaddrinfo, then address_in_use / listen_failed /
  * bind_failed in that precedence (General parity) */
 n82_mov_rcx_rsp(c,376);
 n3ir34_call(c,F83_FREEADDRINFO);
 n82_mov_eax_rsp(c,400);
 N82_BYTES(c,0x85,0xC0);
 size_t was_in_use=jcc(c,0x85);
 n82_mov_eax_rsp(c,408);
 N82_BYTES(c,0x85,0xC0);
 size_t was_listen=jcc(c,0x85);
 size_t fail_bind=0;n82_jump(c,&fail_bind);
 rel(c,listening,c->n);
 /* getsockname(sock, sockaddr, &addrlen) for the bound port */
 n82_mov_rsp_imm32(c,544,128);
 n82_mov_rcx_rsp(c,392);
 n82_lea_rdx_rsp(c,416);
 n82_lea_r8_rsp(c,544);
 n3ir34_call(c,F83_GETSOCKNAME);
 N82_BYTES(c,0x85,0xC0);
 size_t gs_failed=jcc(c,0x85);
 /* port is the big-endian u16 at sockaddr+2 (v4 and v6 alike) */
 N82_BYTES(c,0x0F,0xB7,0x84,0x24);u32(c,418);/* movzx eax,word[rsp+418] */
 N82_BYTES(c,0x86,0xE0);                    /* xchg ah,al */
 n82_mov_rsp_rax(c,552);                    /* bound_port */
 n82_mov_rcx_rsp(c,376);
 n3ir34_call(c,F83_FREEADDRINFO);
 /* store table entry: kind=1 listener */
 n83_scratch_lea(c,2,0);
 n83_entry_rax_from_rbx(c);
 n82_mov_rcx_rsp(c,392);
 N82_BYTES(c,0x48,0x89,0x08,                /* [rax]=socket */
             0x48,0xC7,0x40,0x10,0x01,0,0,0,/* used=1 */
             0x48,0xC7,0x40,0x18,0x01,0,0,0,/* kind=1 listener */
             0x48,0x8B,0x48,0x08);          /* rcx=gen */
 N82_BYTES(c,0x48,0xC1,0xE1,0x04,           /* shl rcx,4 */
             0x48,0x01,0xD9,                /* rcx+=slot */
             0x48,0xFF,0xC1,                /* inc rcx handle */
             0xF2,0x48,0x0F,0x2A,0xC1,      /* cvtsi2sd xmm0,rcx */
             0x66,0x48,0x0F,0x7E,0xC0);     /* movq rax,xmm0 */
 n82_mov_rsp_rax(c,560);                    /* handle_val */
 n82_mov_rax_rsp(c,552);
 N82_BYTES(c,0xF2,0x48,0x0F,0x2A,0xC0,
             0x66,0x48,0x0F,0x7E,0xC0);
 n82_mov_rsp_rax(c,568);                    /* port_val */
 /* carry values out in RBX/R13, restore original R13 from stack */
 N82_BYTES(c,0x48,0x8B,0x9C,0x24);u32(c,560);/* mov rbx,[rsp+560] */
 N82_BYTES(c,0x4C,0x8B,0xAC,0x24);u32(c,568);/* mov r13,[rsp+568] */
 n35_io_frame_leave(c);
 /* stack [host,port,saved] */
 N82_BYTES(c,0x48,0x8B,0x04,0x24);          /* rax=saved r13 */
 emit8(c,0x53);                             /* push handle_val */
 N82_BYTES(c,0x41,0x55);                    /* push port_val */
 N82_BYTES(c,0x49,0x89,0xC5);               /* mov r13,rax (restore) */
 /* stack [host,port,saved,handle,port]; build {handle,port} map */
 n46_new_map(c);
 n65_push_literal(c,m,N65_HANDLE_KEY);
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x18);     /* rax=[rsp+24] handle */
 emit8(c,0x50);
 n46_map_set(c);
 n65_push_literal(c,m,N65_PORT_KEY);
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x10);     /* rax=[rsp+16] port */
 emit8(c,0x50);
 n46_map_set(c);
 emit8(c,0x58);                             /* pop map */
 N82_BYTES(c,0x48,0x83,0xC4,0x28);          /* drop 5 slots */
 emit8(c,0x50);                             /* push payload map */
 size_t success=0;n82_jump(c,&success);
 rel(c,gs_failed,c->n);
 n82_mov_rcx_rsp(c,392);
 n3ir34_call(c,F83_CLOSESOCKET);
 n82_mov_rcx_rsp(c,376);
 n3ir34_call(c,F83_FREEADDRINFO);
 size_t gs_jump=0;n82_jump(c,&gs_jump);
 {size_t s[2]={startup_failed,gs_jump};
  n83_frame_error_block(c,m,2,N65_NETWORK_FAILED,s,2,jumps,&nj);}
 {size_t s[2]={dns_failed,dns_null};
  n83_frame_error_block(c,m,2,N65_DNS_FAILED,s,2,jumps,&nj);}
 {size_t s[1]={was_in_use};
  n83_frame_error_block(c,m,2,N65_ADDRESS_IN_USE,s,1,jumps,&nj);}
 {size_t s[1]={was_listen};
  n83_frame_error_block(c,m,2,N65_LISTEN_FAILED,s,1,jumps,&nj);}
 {size_t s[1]={fail_bind};
  n83_frame_error_block(c,m,2,N65_BIND_FAILED,s,1,jumps,&nj);}
 n82_finish(c,m,success,jumps,nj);
}

/* ---- try_tcp_accept(handle, timeout_ms) ---- M13 server. */
static void n83_emit_try_tcp_accept(Compiler*c,const N3IR31Module*m){
 size_t jumps[24];int nj=0;
 size_t bad_handle[16];int nbad_handle=0;
 size_t bad_timeout[8];int nbad_timeout=0;
 N82_BYTES(c,0x41,0x55);                    /* push r13 */
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x10);     /* handle [rsp+16] */
 n83_handle_slot_kind(c,1,bad_handle,&nbad_handle);
 N82_BYTES(c,0x48,0x89,0x44,0x24,0x10);     /* listener socket */
 N82_BYTES(c,0x48,0x8B,0x44,0x24,0x08);     /* timeout [rsp+8] */
 n83_int_param(c,1,600000,bad_timeout,&nbad_timeout);
 N82_BYTES(c,0x48,0x89,0x44,0x24,0x08);
 size_t no_slot=0;
 n83_find_free_slot(c,&no_slot);            /* RBX=client slot */
 size_t ok=0;n82_jump(c,&ok);
 n83_error_block(c,m,2,N65_INVALID_HANDLE,bad_handle,nbad_handle,
                 jumps,&nj);
 n83_error_block(c,m,2,N65_INVALID_TIMEOUT,bad_timeout,nbad_timeout,
                 jumps,&nj);
 {size_t s[1]={no_slot};
  n83_error_block(c,m,2,N65_TOO_MANY_CONNECTIONS,s,1,jumps,&nj);}
 rel(c,ok,c->n);
 /* frame: sock 64, timeout 72, fd_set 128..647, timeval 656,
  * client 664. Eval via rdi: [rdi]=saved,[rdi+8]=timeout,
  * [rdi+16]=listener socket. */
 n35_io_frame_enter(c);n82_sub_rsp(c,1024);
 N82_BYTES(c,0x48,0x8B,0x47,0x10);n82_mov_rsp_rax(c,64);
 N82_BYTES(c,0x48,0x8B,0x47,0x08);n82_mov_rsp_rax(c,72);
 /* select(0,&readfds,NULL,NULL,&timeval) */
 n82_mov_rsp_imm32(c,128,1);                /* fd_count=1 */
 n82_mov_rax_rsp(c,64);
 n82_mov_rsp_rax(c,136);                    /* fd_array[0]=sock */
 n82_mov_rax_rsp(c,72);                     /* timeout ms */
 N82_BYTES(c,0x48,0x31,0xD2,0xB9);u32(c,1000);
 N82_BYTES(c,0x48,0xF7,0xF1);               /* rax=sec, rdx=ms rem */
 n82_mov_rsp_rax(c,656);                    /* timeval sec */
 N82_BYTES(c,0x48,0x89,0xD0,                /* rax=rdx */
             0x48,0x69,0xC0);u32(c,1000);   /* imul rax,rax,1000 usec */
 N82_BYTES(c,0x89,0x84,0x24);u32(c,660);    /* mov [rsp+660],eax */
 N82_BYTES(c,0x31,0xC9);                    /* ecx=0 */
 n82_lea_rdx_rsp(c,128);                    /* rdx=&readfds */
 N82_BYTES(c,0x45,0x31,0xC0,                /* xor r8d,r8d */
             0x45,0x31,0xC9);               /* xor r9d,r9d */
 n82_lea_rcx_rsp(c,656);
 n82_mov_rsp_rcx(c,32);                     /* arg5=&timeval */
 N82_BYTES(c,0x31,0xC9);                    /* ecx=0 */
 n3ir34_call(c,F83_SELECT);
 N82_BYTES(c,0x85,0xC0);
 size_t select_timeout=jcc(c,0x84);
 size_t select_failed=jcc(c,0x88);          /* js */
 /* accept(sock, NULL, NULL) */
 n82_mov_rcx_rsp(c,64);
 N82_BYTES(c,0x31,0xD2,                    /* edx=0 */
             0x45,0x31,0xC0);               /* r8d=0 */
 n3ir34_call(c,F83_ACCEPT);
 N82_BYTES(c,0x48,0x83,0xF8,0xFF);          /* cmp rax,-1 */
 size_t accept_bad=jcc(c,0x84);
 n82_mov_rsp_rax(c,664);                    /* client socket */
 n83_scratch_lea(c,2,0);
 n83_entry_rax_from_rbx(c);
 n82_mov_rcx_rsp(c,664);
 N82_BYTES(c,0x48,0x89,0x08,                /* [rax]=socket */
             0x48,0xC7,0x40,0x10,0x01,0,0,0,/* used=1 */
             0x48,0xC7,0x40,0x18,0,0,0,0,   /* kind=0 client */
             0x48,0x8B,0x48,0x08);          /* rcx=gen */
 N82_BYTES(c,0x48,0xC1,0xE1,0x04,
             0x48,0x01,0xD9,
             0x48,0xFF,0xC1,
             0xF2,0x48,0x0F,0x2A,0xC1,
             0x66,0x48,0x0F,0x7E,0xC0);
 size_t success=0;
 n83_frame_success(c,2,&success);
 rel(c,accept_bad,c->n);
 n3ir34_call(c,F83_WSA_LAST_ERROR);
 emit8(c,0x3D);u32(c,10035);                /* WSAEWOULDBLOCK */
 size_t would_block=jcc(c,0x84);
 size_t fail_accept=0;n82_jump(c,&fail_accept);
 {size_t s[2]={select_timeout,would_block};
  n83_frame_error_block(c,m,2,N65_TIMEOUT,s,2,jumps,&nj);}
 {size_t s[2]={select_failed,fail_accept};
  n83_frame_error_block(c,m,2,N65_ACCEPT_FAILED,s,2,jumps,&nj);}
 n82_finish(c,m,success,jumps,nj);
}
#endif
