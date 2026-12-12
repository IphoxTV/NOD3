/* N3TIR85 — SUPERARE2 blocco 4: agent runtime for PE64 IR79.
 *
 * `intent agent` programs enforce the same budgets/audit/seed on
 * native IR79 as on General: ops ticks at identical statement
 * boundaries (I85_TICK), time deadline from QueryPerformanceCounter,
 * memory budget charged in the allocator (nod3_ir44_gc.h), output
 * budget charged for the whole print before writing, audit JSON
 * lines for effect builtins appended to the supervisor-declared
 * NOD3_AUDIT_FILE (opened once at init; the program receives no
 * handle and cannot name or disable it), seed virtual clock, and
 * budget_exceeded errors byte-identical to General (message plus
 * call trace, exit 2).
 *
 * The thunks below are canonical Win64 frames (same prologue shape
 * as user functions) with unwind records; the budget-error entry is
 * noreturn like the existing generic failure target. State lives in
 * one .data block (layout in nod3_native_pe64_gp29.c). No heap
 * allocation happens inside the audit/budget paths, so no GC root
 * can be lost there; the audit target/result pointers are read
 * before any allocation could collect them (collection only runs
 * at safepoint labels and explicit gc(), never inside a builtin).
 */
#ifndef NOD3_IR85_AGENT_H
#define NOD3_IR85_AGENT_H

#define N85_BYTES(c,...) do{const unsigned char b[]={__VA_ARGS__};seq(c,b,sizeof(b));}while(0)

static void n85_setup(Compiler*c,const N3IR31Module*m){
 const GPParser*p=m->graph_parser;
 if(!p||!p->agent_declared)return;
 c->agent_enabled=1;
 c->agent_time_ms=p->agent_time_ms;
 c->agent_ops_limit=p->agent_ops;
 c->agent_memory_bytes=p->agent_memory_kb*1024;
 c->agent_output_limit=p->agent_output_bytes;
 c->agent_seed=p->agent_seed;
 c->agent_seed_set=p->agent_seed_set;
 c->agent_nhosts=p->agent_nhosts;
 for(int i=0;i<p->agent_nhosts;i++)
  memcpy(c->agent_hosts[i],p->agent_hosts[i],
         strlen(p->agent_hosts[i])+1);
 c->agent_fn_count=m->count;
 for(int i=0;i<m->count&&i<N85_FN_NAME_COUNT;i++){
  memcpy(c->agent_fn_names[i],m->names[i],strlen(m->names[i])+1);
  /* Blocco C trace parity: definition file/line per function,
   * same source General's n3g_enter_at records (body token).
   * File names deduplicated (32 slots); overflow or an overlong
   * name keeps fileidx -1 and that frame prints name-only,
   * exactly General's fallback when file/line are absent. */
  c->agent_fn_fileidx[i]=-1;c->agent_fn_defline[i]=0;
  if(i>=p->nf)continue;
  const GPToken*body=&p->ts[p->funcs[i].body];
  c->agent_fn_defline[i]=body->line;
  if(body->file_id<0||body->file_id>=p->files)continue;
  const char*raw=p->filenames[body->file_id];
  char clean[256];size_t n=strlen(raw);
  if(!n||n>=sizeof(clean))continue;
  for(size_t j=0;j<n;j++){
   unsigned char ch=(unsigned char)raw[j];
   clean[j]=(ch<32||ch>126)?'_':(char)ch;
  }
  clean[n]=0;
  int slot=-1;
  for(int j=0;j<c->agent_nfiles;j++)
   if(!strcmp(c->agent_files[j],clean)){slot=j;break;}
  if(slot<0&&c->agent_nfiles<N85_FILE_COUNT){
   slot=c->agent_nfiles++;
   memcpy(c->agent_files[slot],clean,n+1);
  }
  c->agent_fn_fileidx[i]=slot;
 }
}
static int n85_effect_index(int builtin_id){
 const char*name=n3ir38_builtin_name(builtin_id);
 if(!name)return -1;
 for(int i=0;n85_effect_names[i];i++)
  if(!strcmp(name,n85_effect_names[i]))return i;
 return -1;
}
/* Before an effect builtin: no effect starts after the deadline
 * (identical to General's audit wrapper), and the audit target /
 * op index are stashed in state. The target is argument 0 when it
 * is a string (a capability-denied nil path records ""), matching
 * General; the only list-target effect is try_run, which agent
 * mode refuses at compile time (process capability). */
static void n85_agent_before_builtin(Compiler*c,N3IR31Op o){
 if(!c->agent_enabled)return;
 const int index=n85_effect_index(o.arg);
 if(index<0)return;
 /* Keep rsp 16-aligned at the call: argc evaluation values are on
  * the stack, so pad when argc is odd. */
 if(o.value&1)emit8(c,0x50);
 n85_patch_call(c,N85_PATCH_CALL_DEADLINE);
 if(o.value&1)emit8(c,0x58);
 if(o.value>0){
  N85_BYTES(c,0x48,0x8B,0x84,0x24); /* mov rax,[rsp+disp] */
  u32(c,(uint32_t)(8*(o.value-1)));
 }else{
  N85_BYTES(c,0x31,0xC0); /* xor eax,eax */
 }
 n85_store_state(c,N85_OFF_TARGET,0);
 emit8(c,0xB8);u32(c,(uint32_t)index); /* mov eax,index */
 n85_store_state(c,N85_OFF_OP_INDEX,0);
}
static void n85_agent_after_builtin(Compiler*c,N3IR31Op o){
 if(!c->agent_enabled)return;
 if(o.arg==N3B_EXIT)return; /* exits inside, never audited */
 if(n85_effect_index(o.arg)<0)return;
 N85_BYTES(c,0x48,0x8B,0x04,0x24); /* mov rax,[rsp] result */
 emit8(c,0x50); /* alignment pad: one result value on stack */
 n85_patch_call(c,N85_PATCH_CALL_AUDIT);
 emit8(c,0x58);
}
/* Output budget: charge len(str(arg)) per argument plus spaces and
 * the newline, exactly General's n3g_text accounting, before any
 * byte of the print is written. */
static void n85_charge_print_args(Compiler*c,const N3IR31Module*m,
 int argc,size_t*formatter_calls,int*formatter_count){
 if(!c->agent_enabled)return;
 emit8(c,0xB8);u32(c,(uint32_t)argc); /* mov eax,argc */
 n85_store_state(c,N85_OFF_SCRATCH,0);
 for(int i=0;i<argc;i++){
  N85_BYTES(c,0x48,0x8B,0x84,0x24); /* mov rax,[rsp+disp] arg */
  u32(c,(uint32_t)(8*(argc-i-1)));
  emit8(c,0x50); /* push arg for str() */
  if(*formatter_count>=N43_PATCH_CAP){
   bad(c,"agent print formatter patch capacity");return;}
  size_t fmt=0;n63_emit_str(c,m,&fmt);
  formatter_calls[(*formatter_count)++]=fmt;
  emit8(c,0x58); /* pop str result */
  n43_untag_string(c);
  N85_BYTES(c,0x48,0x8B,0x00); /* mov rax,[rax] length */
  n85_state_op(c,0x01,0,N85_OFF_SCRATCH); /* add [scratch],rax */
 }
 n85_load_state(c,0,N85_OFF_SCRATCH);
 n85_charge_output_rax(c);
}
static void n85_charge_print_text(Compiler*c){
 if(!c->agent_enabled)return;
 N85_BYTES(c,0x48,0x8B,0x04,0x24); /* mov rax,[rsp] */
 n43_untag_string(c);
 N85_BYTES(c,0x48,0x8B,0x00,0x48,0xFF,0xC0); /* len+1 */
 n85_charge_output_rax(c);
}
static void n85_charge_print_empty(Compiler*c){
 if(!c->agent_enabled)return;
 emit8(c,0xB8);u32(c,1); /* mov eax,1 newline */
 n85_charge_output_rax(c);
}
static void n85_agent_function_entry(Compiler*c,int fn,int is_main){
 if(!c->agent_enabled)return;
 if(is_main)n85_patch_call(c,N85_PATCH_CALL_INIT);
 /* Frame stack for the identical error trace; depth cap matches
  * General's recursion limit (256) in agent mode. */
 n85_load_state(c,0,N85_OFF_DEPTH);
 N85_BYTES(c,0x48,0x3D);u32(c,256); /* cmp rax,256 */
 n85_patch_jump(c,N85_PATCH_RECURSION,0x83); /* jae */
 n85_lea_state(c,1,N85_OFF_FRAMES);
 N85_BYTES(c,0x48,0xC7,0x04,0xC1); /* mov qword [rcx+rax*8],fn */
 u32(c,(uint32_t)fn);
 /* Frame line starts at the definition line; ticks move it. */
 n85_lea_state(c,1,N85_OFF_FRAME_LINES);
 N85_BYTES(c,0x48,0xC7,0x04,0xC1); /* mov qword [rcx+rax*8],line */
 u32(c,(uint32_t)(fn>=0&&fn<1024?c->agent_fn_defline[fn]:0));
 n85_inc_state(c,N85_OFF_DEPTH);
}
static void n85_agent_return(Compiler*c){
 if(!c->agent_enabled)return;
 n85_dec_state(c,N85_OFF_DEPTH);
}

/* ---- thunk emit helpers ---- */
static void n85_prologue(Compiler*c,uint32_t frame){
 const unsigned char pro[]={0x53,0x57,0x41,0x54,0x55,0x41,0x55,
  0x48,0x81,0xEC};seq(c,pro,sizeof(pro));u32(c,frame);
 const unsigned char fp[]={0x48,0x8D,0xAC,0x24};
 seq(c,fp,sizeof(fp));u32(c,frame);
}
static void n85_epilogue(Compiler*c){
 const unsigned char ep[]={
  0x48,0x8D,0x65,0x00,0x41,0x5D,0x5D,0x41,0x5C,0x5F,0x5B,0xC3
 };seq(c,ep,sizeof(ep));
}
/* WriteFile(r12 handle, rsi ptr, rdx len); result ignored, exactly
 * like General's unchecked audit fprintf. Clobbers volatile regs;
 * rsi/rdi/rbx/r12-r15 survive by the Win64 ABI. Written-count slot
 * is [rsp+40] in every agent thunk frame. */
static void n85_write_mem(Compiler*c){
 N85_BYTES(c,0x4C,0x89,0xE1,       /* mov rcx,r12 */
             0x49,0x89,0xD0,       /* mov r8,rdx length */
             0x48,0x89,0xF2,       /* mov rdx,rsi buffer */
             0x4C,0x8D,0x4C,0x24,0x28, /* lea r9,[rsp+40] */
             0x48,0xC7,0x44,0x24,0x20,0,0,0,0); /* [rsp+32]=NULL */
 call_import(c,F_WRITE);
}
static void n85_write_cstr_rsi(Compiler*c){
 /* rsi = NUL-terminated bytes; scan length into rdx, then write. */
 N85_BYTES(c,0x48,0x31,0xD2); /* xor rdx,rdx */
 const size_t loop=c->n;
 N85_BYTES(c,0x80,0x3C,0x16,0x00); /* cmp byte [rsi+rdx],0 */
 size_t done=jcc(c,0x84);
 N85_BYTES(c,0x48,0xFF,0xC2); /* inc rdx */
 jmp(c,loop);
 rel(c,done,c->n);
 n85_write_mem(c);
}
static void n85_write_state_cstr(Compiler*c,int off){
 n85_lea_state(c,6,off); /* lea rsi,[state+off] */
 n85_write_cstr_rsi(c);
}
static void n85_write_frag(Compiler*c,int index){
 n85_write_state_cstr(c,N85_OFF_FRAG+index*N85_FRAG_SLOT);
}
/* Signed decimal in rax; buffer [rsp+104..136), sign flag [rsp+96].
 * Values here are budgets/seq/seed, far from INT64_MIN. */
static void n85_write_i64(Compiler*c){
 N85_BYTES(c,0x48,0x8D,0x5C,0x24,0x88, /* lea rbx,[rsp+136] */
             0x48,0xC7,0x44,0x24,0x60,0,0,0,0, /* sign=0 */
             0x48,0x85,0xC0); /* test rax,rax */
 size_t positive=jcc(c,0x89); /* jns */
 N85_BYTES(c,0x48,0xF7,0xD8, /* neg rax */
             0x48,0xC7,0x44,0x24,0x60,1,0,0,0); /* sign=1 */
 rel(c,positive,c->n);
 const size_t digits=c->n;
 N85_BYTES(c,0x48,0x31,0xD2,       /* xor rdx,rdx */
             0xB9,10,0,0,0,        /* mov ecx,10 */
             0x48,0xF7,0xF1,       /* div rcx */
             0x80,0xC2,0x30,       /* add dl,'0' */
             0x48,0xFF,0xCB,       /* dec rbx */
             0x88,0x13,            /* mov [rbx],dl */
             0x48,0x85,0xC0);      /* test rax,rax */
 size_t more=jcc(c,0x85);rel(c,more,digits);
 N85_BYTES(c,0x48,0x83,0x7C,0x24,0x60,0x00); /* cmp sign,0 */
 size_t write=jcc(c,0x84);
 N85_BYTES(c,0x48,0xFF,0xCB,0xC6,0x03,0x2D); /* '-' */
 rel(c,write,c->n);
 N85_BYTES(c,0x48,0x89,0xDE,       /* mov rsi,rbx */
             0x48,0x8D,0x54,0x24,0x88, /* lea rdx,[rsp+136] */
             0x48,0x29,0xDA);      /* sub rdx,rbx */
 n85_write_mem(c);
}
static void n85_write_byte_imm(Compiler*c,int ch){
 N85_BYTES(c,0xC6,0x44,0x24,0x58,(unsigned char)ch);
 N85_BYTES(c,0x48,0x8D,0x74,0x24,0x58); /* lea rsi,[rsp+88] */
 emit8(c,0xBA);u32(c,1); /* mov edx,1 */
 n85_write_mem(c);
}
/* JSON string escaping identical to General: quote, backslash and
 * control bytes as \u00xx (lowercase hex), everything else raw.
 * Input rsi=bytes, rdx=len. Locals: ptr[64], len[72], index[80],
 * escape buffer[88..94). Preserves r12-r15 and rdi. */
static void n85_write_json_string(Compiler*c){
 N85_BYTES(c,0x48,0x89,0x74,0x24,0x40, /* mov [rsp+64],rsi */
             0x48,0x89,0x54,0x24,0x48, /* mov [rsp+72],rdx */
             0x48,0xC7,0x44,0x24,0x50,0,0,0,0); /* index=0 */
 n85_write_byte_imm(c,'"');
 const size_t loop=c->n;
 N85_BYTES(c,0x48,0x8B,0x44,0x24,0x50, /* mov rax,[index] */
             0x48,0x3B,0x44,0x24,0x48); /* cmp rax,[len] */
 size_t done=jcc(c,0x83); /* jae */
 N85_BYTES(c,0x48,0x89,0xC1); /* mov rcx,rax run start */
 const size_t scan=c->n;
 N85_BYTES(c,0x48,0x3B,0x44,0x24,0x48); /* cmp rax,[len] */
 size_t flush_end=jcc(c,0x83);
 N85_BYTES(c,0x48,0x8B,0x74,0x24,0x40, /* mov rsi,[ptr] */
             0x0F,0xB6,0x14,0x06);     /* movzx edx,byte [rsi+rax] */
 N85_BYTES(c,0x80,0xFA,0x22); /* cmp dl,'"' */
 size_t special1=jcc(c,0x84);
 N85_BYTES(c,0x80,0xFA,0x5C); /* cmp dl,'\\' */
 size_t special2=jcc(c,0x84);
 N85_BYTES(c,0x80,0xFA,0x20); /* cmp dl,32 */
 size_t special3=jcc(c,0x82); /* jb */
 N85_BYTES(c,0x48,0xFF,0xC0); /* inc rax */
 jmp(c,scan);
 rel(c,flush_end,c->n);rel(c,special1,c->n);
 rel(c,special2,c->n);rel(c,special3,c->n);
 /* flush run [rcx,rax), save index first */
 N85_BYTES(c,0x48,0x89,0x44,0x24,0x50, /* mov [index],rax */
             0x48,0x39,0xC8);           /* cmp rax,rcx */
 size_t no_run=jcc(c,0x84);
 N85_BYTES(c,0x48,0x8B,0x74,0x24,0x40, /* mov rsi,[ptr] */
             0x48,0x01,0xCE,           /* add rsi,rcx */
             0x48,0x89,0xC2,           /* mov rdx,rax */
             0x48,0x29,0xCA);          /* sub rdx,rcx */
 n85_write_mem(c);
 rel(c,no_run,c->n);
 N85_BYTES(c,0x48,0x8B,0x44,0x24,0x50, /* mov rax,[index] */
             0x48,0x3B,0x44,0x24,0x48); /* cmp rax,[len] */
 size_t done2=jcc(c,0x83);
 N85_BYTES(c,0x48,0x8B,0x74,0x24,0x40,
             0x0F,0xB6,0x14,0x06); /* movzx edx,byte [rsi+rax] */
 N85_BYTES(c,0x80,0xFA,0x22);
 size_t esc_quote=jcc(c,0x84);
 N85_BYTES(c,0x80,0xFA,0x5C);
 size_t esc_backslash=jcc(c,0x84);
 /* \u00xx */
 N85_BYTES(c,0xC6,0x44,0x24,0x58,0x5C,
             0xC6,0x44,0x24,0x59,0x75,
             0xC6,0x44,0x24,0x5A,0x30,
             0xC6,0x44,0x24,0x5B,0x30);
 for(int half=0;half<2;half++){
  N85_BYTES(c,0x89,0xD0); /* mov eax,edx */
  if(half==0)N85_BYTES(c,0xC1,0xE8,0x04); /* shr eax,4 */
  else N85_BYTES(c,0x83,0xE0,0x0F);       /* and eax,15 */
  N85_BYTES(c,0x3C,0x0A); /* cmp al,10 */
  size_t digit=jcc(c,0x82);
  N85_BYTES(c,0x04,0x57); /* add al,'a'-10 */
  size_t store=0;{emit8(c,0xE9);store=c->n;u32(c,0);}
  rel(c,digit,c->n);
  N85_BYTES(c,0x04,0x30); /* add al,'0' */
  rel(c,store,c->n);
  N85_BYTES(c,0x88,0x44,0x24,(unsigned char)(0x5C+half));
 }
 N85_BYTES(c,0x48,0x8D,0x74,0x24,0x58);
 emit8(c,0xBA);u32(c,6);
 n85_write_mem(c);
 size_t advance=0;{emit8(c,0xE9);advance=c->n;u32(c,0);}
 rel(c,esc_quote,c->n);
 N85_BYTES(c,0xC6,0x44,0x24,0x58,0x5C,0xC6,0x44,0x24,0x59,0x22);
 N85_BYTES(c,0x48,0x8D,0x74,0x24,0x58);
 emit8(c,0xBA);u32(c,2);
 n85_write_mem(c);
 size_t advance2=0;{emit8(c,0xE9);advance2=c->n;u32(c,0);}
 rel(c,esc_backslash,c->n);
 N85_BYTES(c,0xC6,0x44,0x24,0x58,0x5C,0xC6,0x44,0x24,0x59,0x5C);
 N85_BYTES(c,0x48,0x8D,0x74,0x24,0x58);
 emit8(c,0xBA);u32(c,2);
 n85_write_mem(c);
 rel(c,advance,c->n);rel(c,advance2,c->n);
 N85_BYTES(c,0x48,0xFF,0x44,0x24,0x50); /* inc qword [index] */
 jmp(c,loop);
 rel(c,done,c->n);rel(c,done2,c->n);
 n85_write_byte_imm(c,'"');
}
static void n85_write_raw_text_json(Compiler*c){
 /* rsi = raw Text* [len][bytes] */
 N85_BYTES(c,0x48,0x8B,0x16,       /* mov rdx,[rsi] */
             0x48,0x8D,0x76,0x08);  /* lea rsi,[rsi+8] */
 n85_write_json_string(c);
}

/* ---- thunks ---- */
static size_t n85_emit_tick_thunk(Compiler*c){
 const size_t entry=c->n;
 n85_prologue(c,48);
 /* ecx = statement line (blocco C): record it on the top frame
  * before any call can clobber it, so a budget error traces
  * file:line like General instead of names only. */
 n85_load_state(c,0,N85_OFF_DEPTH);
 N85_BYTES(c,0x48,0x85,0xC0); /* test rax,rax */
 {size_t skip=jcc(c,0x84);
  N85_BYTES(c,0x48,0xFF,0xC8); /* dec rax */
  n85_lea_state(c,2,N85_OFF_FRAME_LINES);
  N85_BYTES(c,0x48,0x89,0x0C,0xC2); /* mov [rdx+rax*8],rcx */
  rel(c,skip,c->n);}
 n85_inc_state(c,N85_OFF_OPS);
 n85_load_state(c,0,N85_OFF_OPS);
 N85_BYTES(c,0x48,0x3D);u32(c,(uint32_t)c->agent_ops_limit);
 n85_patch_jump(c,N85_PATCH_BUDGET_OPS,0x87); /* ja */
 emit8(c,0xA9);u32(c,1023); /* test eax,1023 */
 size_t done=jcc(c,0x85); /* jnz: time/memory every 1024, as General */
 N85_BYTES(c,0x48,0xC7,0x44,0x24,0x28,0,0,0,0,
             0x48,0x8D,0x4C,0x24,0x28); /* lea rcx,[rsp+40] */
 call_import(c,F82_QPC);
 N85_BYTES(c,0x48,0x8B,0x44,0x24,0x28); /* mov rax,[rsp+40] now */
 n85_load_state(c,1,N85_OFF_DEADLINE);
 N85_BYTES(c,0x48,0x39,0xC8); /* cmp rax,rcx */
 n85_patch_jump(c,N85_PATCH_BUDGET_TIME,0x8F); /* jg */
 {const unsigned char used[]={0x48,0x8B,0x05};
  seq(c,used,sizeof(used));fix(c,F36_USED,0);}
 N85_BYTES(c,0x48,0x3D);u32(c,(uint32_t)c->agent_memory_bytes);
 n85_patch_jump(c,N85_PATCH_BUDGET_MEMORY,0x87); /* ja */
 rel(c,done,c->n);
 n85_epilogue(c);
 return entry;
}
static size_t n85_emit_deadline_thunk(Compiler*c){
 const size_t entry=c->n;
 n85_prologue(c,48);
 N85_BYTES(c,0x48,0xC7,0x44,0x24,0x28,0,0,0,0,
             0x48,0x8D,0x4C,0x24,0x28);
 call_import(c,F82_QPC);
 N85_BYTES(c,0x48,0x8B,0x44,0x24,0x28);
 n85_load_state(c,1,N85_OFF_DEADLINE);
 N85_BYTES(c,0x48,0x39,0xC8);
 n85_patch_jump(c,N85_PATCH_BUDGET_TIME,0x8F);
 n85_epilogue(c);
 return entry;
}
static size_t n85_emit_init_thunk(Compiler*c){
 const size_t entry=c->n;
 n85_prologue(c,128);
 /* deadline = QPC now + freq*time_ms/1000. QPC failure (not a real
  * Windows path) leaves deadline at INT64_MAX: no time budget,
  * declared in docs/agent.md. */
 N85_BYTES(c,0x48,0x8D,0x4C,0x24,0x30); /* lea rcx,[rsp+48] freq */
 call_import(c,F82_QPF);
 N85_BYTES(c,0x85,0xC0); /* test eax,eax */
 size_t no_clock1=jcc(c,0x84);
 N85_BYTES(c,0x48,0x8D,0x4C,0x24,0x38); /* lea rcx,[rsp+56] now */
 call_import(c,F82_QPC);
 N85_BYTES(c,0x85,0xC0);
 size_t no_clock2=jcc(c,0x84);
 N85_BYTES(c,0x48,0x8B,0x44,0x24,0x30); /* mov rax,[freq] */
 n85_store_state(c,N85_OFF_FREQ,0);
 N85_BYTES(c,0x48,0x31,0xD2,0x49,0xBA);u64(c,1000);
 N85_BYTES(c,0x49,0xF7,0xF2); /* div r10 */
 emit8(c,0x49);emit8(c,0xBA);u64(c,(uint64_t)c->agent_time_ms);
 N85_BYTES(c,0x49,0x0F,0xAF,0xC2, /* imul rax,r10 */
             0x49,0x89,0xC3,       /* mov r11,rax (r10=divisor) */
             0x48,0x89,0xD0,       /* mov rax,rdx */
             0x49,0xBA);u64(c,(uint64_t)c->agent_time_ms);
 N85_BYTES(c,0x49,0x0F,0xAF,0xC2,
             0x48,0x31,0xD2,0x49,0xBA);u64(c,1000);
 N85_BYTES(c,0x49,0xF7,0xF2,
             0x4C,0x01,0xD8,             /* add rax,r11 */
             0x48,0x03,0x44,0x24,0x38);  /* add rax,[now] */
 n85_store_state(c,N85_OFF_DEADLINE,0);
 size_t clock_done=0;{emit8(c,0xE9);clock_done=c->n;u32(c,0);}
 rel(c,no_clock1,c->n);rel(c,no_clock2,c->n);
 emit8(c,0x48);emit8(c,0xB8);u64(c,UINT64_C(0x7fffffffffffffff));
 n85_store_state(c,N85_OFF_DEADLINE,0);
 rel(c,clock_done,c->n);
 /* Supervisor audit path from the environment, opened once in
  * append mode. Unset/empty/unopenable/overlong (>4095 bytes,
  * declared) means no audit file, exactly like a failed fopen in
  * General. The program cannot reach this handle. */
 n85_lea_state(c,1,N85_OFF_FRAG+15*N85_FRAG_SLOT); /* rcx=name */
 n85_lea_state(c,2,N85_OFF_AUDIT_PATH);            /* rdx=buffer */
 emit8(c,0x41);emit8(c,0xB8);u32(c,N85_AUDIT_PATH_BYTES);
 call_import(c,F68_ENVVAR);
 N85_BYTES(c,0x85,0xC0);
 size_t done1=jcc(c,0x84); /* unset or empty */
 N85_BYTES(c,0x3D);u32(c,N85_AUDIT_PATH_BYTES);
 size_t done2=jcc(c,0x83); /* jae: too long */
 n85_lea_state(c,1,N85_OFF_AUDIT_PATH);
 emit8(c,0xBA);u32(c,0x0004); /* edx=FILE_APPEND_DATA */
 emit8(c,0x41);emit8(c,0xB8);u32(c,3); /* r8d=share read|write */
 N85_BYTES(c,0x4D,0x31,0xC9, /* xor r9,r9 security */
             0x48,0xC7,0x44,0x24,0x20,4,0,0,0, /* OPEN_ALWAYS */
             0x48,0xC7,0x44,0x24,0x28,0x80,0,0,0, /* NORMAL */
             0x48,0xC7,0x44,0x24,0x30,0,0,0,0); /* template NULL */
 call_import(c,F34_CREATE); /* CreateFileA */
 N85_BYTES(c,0x48,0x83,0xF8,0xFF); /* cmp rax,-1 */
 size_t done3=jcc(c,0x84);
 n85_store_state(c,N85_OFF_AUDIT_HANDLE,0);
 N85_BYTES(c,0x49,0x89,0xC4); /* mov r12,rax handle */
 /* {"seq":0,"op":"agent_init",...} identical to General */
 n85_write_frag(c,0);
 movimm(c,c->agent_time_ms);n85_write_i64(c);
 n85_write_frag(c,1);
 movimm(c,c->agent_ops_limit);n85_write_i64(c);
 n85_write_frag(c,2);
 movimm(c,c->agent_memory_bytes/1024);n85_write_i64(c);
 n85_write_frag(c,3);
 movimm(c,c->agent_output_limit);n85_write_i64(c);
 n85_write_frag(c,4);
 movimm(c,c->agent_seed_set?c->agent_seed:-1);n85_write_i64(c);
 n85_write_frag(c,5);
 rel(c,done1,c->n);rel(c,done2,c->n);rel(c,done3,c->n);
 n85_epilogue(c);
 return entry;
}
static size_t n85_emit_audit_thunk(Compiler*c){
 const size_t entry=c->n;
 n85_prologue(c,160);
 n85_load_state(c,12,N85_OFF_AUDIT_HANDLE); /* r12=handle */
 N85_BYTES(c,0x4D,0x85,0xE4); /* test r12,r12 */
 size_t done=jcc(c,0x84);
 /* Extract ok/error from the result map in rax. Map layout:
  * segment [used][tagged_next][32 triples key,value,next]. */
 N85_BYTES(c,0x48,0xC7,0x44,0x24,0x30,0xFF,0xFF,0xFF,0xFF,
             0x48,0xC7,0x44,0x24,0x38,0,0,0,0); /* ok=-1,error=0 */
 N85_BYTES(c,0x49,0x89,0xC2,0x49,0xC1,0xEA,0x30,
             0x41,0x81,0xFA);u32(c,0x7ffd);
 size_t no_map=jcc(c,0x85);
 N85_BYTES(c,0x48,0x89,0xC3); /* mov rbx,rax segment */
 emit8(c,0x49);emit8(c,0xBA);u64(c,N43_LO48);
 N85_BYTES(c,0x4C,0x21,0xD3); /* and rbx,r10 */
 const size_t seg_loop=c->n;
 N85_BYTES(c,0x48,0x85,0xDB); /* test rbx,rbx */
 size_t seg_done=jcc(c,0x84);
 N85_BYTES(c,0x48,0x8B,0x0B,       /* mov rcx,[rbx] used */
             0x48,0x31,0xD2);      /* xor rdx,rdx index */
 const size_t entry_loop=c->n;
 N85_BYTES(c,0x48,0x39,0xCA); /* cmp rdx,rcx */
 size_t next_seg=jcc(c,0x83); /* jae */
 N85_BYTES(c,0x48,0x8D,0x34,0x52, /* lea rsi,[rdx+rdx*2] */
             0x48,0xC1,0xE6,0x03, /* shl rsi,3 */
             0x48,0x8D,0x74,0x33,0x10); /* lea rsi,[rbx+rsi+16] */
 N85_BYTES(c,0x4C,0x8B,0x16,0x49,0xC1,0xEA,0x30,
             0x41,0x81,0xFA);u32(c,0x7ffb); /* key is str? */
 size_t next_entry1=jcc(c,0x85);
 N85_BYTES(c,0x4C,0x8B,0x16); /* mov r10,[rsi] key */
 emit8(c,0x49);emit8(c,0xBB);u64(c,N43_LO48);
 N85_BYTES(c,0x4D,0x21,0xDA); /* and r10,r11 raw key */
 N85_BYTES(c,0x49,0x83,0x3A,0x02); /* cmp qword [r10],2 */
 size_t check_error=jcc(c,0x85);
 N85_BYTES(c,0x41,0x81,0x7A,0x08);u32(c,0x6b6f); /* "ok" */
 size_t check_error2=jcc(c,0x85);
 N85_BYTES(c,0x4C,0x8B,0x56,0x08,0x49,0xC1,0xEA,0x30,
             0x41,0x81,0xFA);u32(c,0x7ff9); /* value is bool? */
 size_t next_entry2=jcc(c,0x85);
 N85_BYTES(c,0x48,0x8B,0x46,0x08, /* mov rax,[rsi+8] */
             0x83,0xE0,0x01,       /* and eax,1 */
             0x48,0x89,0x44,0x24,0x30); /* mov [ok],rax */
 size_t to_next=0;{emit8(c,0xE9);to_next=c->n;u32(c,0);}
 rel(c,check_error,c->n);rel(c,check_error2,c->n);
 N85_BYTES(c,0x49,0x83,0x3A,0x05); /* cmp qword [r10],5 */
 size_t next_entry3=jcc(c,0x85);
 N85_BYTES(c,0x41,0x81,0x7A,0x08);u32(c,0x6f727265); /* "erro" */
 size_t next_entry4=jcc(c,0x85);
 N85_BYTES(c,0x41,0x80,0x7A,0x0C,0x72); /* cmp byte [r10+12],'r' */
 size_t next_entry5=jcc(c,0x85);
 N85_BYTES(c,0x4C,0x8B,0x56,0x08,0x49,0xC1,0xEA,0x30,
             0x41,0x81,0xFA);u32(c,0x7ffb); /* value is str? */
 size_t next_entry6=jcc(c,0x85);
 N85_BYTES(c,0x48,0x8B,0x46,0x08); /* mov rax,[rsi+8] */
 emit8(c,0x49);emit8(c,0xBA);u64(c,N43_LO48);
 N85_BYTES(c,0x4C,0x21,0xD0, /* and rax,r10 */
             0x48,0x89,0x44,0x24,0x38); /* mov [error],rax */
 rel(c,to_next,c->n);rel(c,next_entry1,c->n);
 rel(c,next_entry2,c->n);rel(c,next_entry3,c->n);
 rel(c,next_entry4,c->n);rel(c,next_entry5,c->n);
 rel(c,next_entry6,c->n);
 N85_BYTES(c,0x48,0xFF,0xC2); /* inc rdx */
 jmp(c,entry_loop);
 rel(c,next_seg,c->n);
 N85_BYTES(c,0x48,0x8B,0x43,0x08); /* mov rax,[rbx+8] next */
 emit8(c,0x49);emit8(c,0xBA);u64(c,N43_NIL);
 N85_BYTES(c,0x4C,0x39,0xD0); /* cmp rax,r10 */
 size_t seg_done2=jcc(c,0x84);
 N85_BYTES(c,0x48,0x89,0xC3); /* mov rbx,rax */
 emit8(c,0x49);emit8(c,0xBA);u64(c,N43_LO48);
 N85_BYTES(c,0x4C,0x21,0xD3);
 jmp(c,seg_loop);
 rel(c,seg_done,c->n);rel(c,seg_done2,c->n);rel(c,no_map,c->n);
 n85_inc_state(c,N85_OFF_SEQ);
 n85_write_frag(c,6);
 n85_load_state(c,0,N85_OFF_SEQ);
 n85_write_i64(c);
 n85_write_frag(c,7);
 n85_load_state(c,0,N85_OFF_OP_INDEX);
 N85_BYTES(c,0x48,0xC1,0xE0,0x05); /* shl rax,5 */
 n85_lea_state(c,6,N85_OFF_OP_NAMES);
 N85_BYTES(c,0x48,0x01,0xC6); /* add rsi,rax */
 /* op name as JSON string: scan length, then escaped write */
 N85_BYTES(c,0x48,0x31,0xD2);
 const size_t op_scan=c->n;
 N85_BYTES(c,0x80,0x3C,0x16,0x00);
 size_t op_done=jcc(c,0x84);
 N85_BYTES(c,0x48,0xFF,0xC2);
 jmp(c,op_scan);
 rel(c,op_done,c->n);
 n85_write_json_string(c);
 n85_write_frag(c,8);
 n85_load_state(c,0,N85_OFF_TARGET);
 N85_BYTES(c,0x49,0x89,0xC2,0x49,0xC1,0xEA,0x30,
             0x41,0x81,0xFA);u32(c,0x7ffb);
 size_t empty_target=jcc(c,0x85);
 n85_load_state(c,6,N85_OFF_TARGET); /* rsi=tagged target */
 emit8(c,0x49);emit8(c,0xBA);u64(c,N43_LO48);
 N85_BYTES(c,0x4C,0x21,0xD6); /* and rsi,r10 raw */
 n85_write_raw_text_json(c);
 size_t target_done=0;{emit8(c,0xE9);target_done=c->n;u32(c,0);}
 rel(c,empty_target,c->n);
 N85_BYTES(c,0x48,0x8D,0x74,0x24,0x58, /* lea rsi,[rsp+88] */
             0x31,0xD2);               /* xor edx,edx */
 n85_write_json_string(c);
 rel(c,target_done,c->n);
 N85_BYTES(c,0x48,0x83,0x7C,0x24,0x30,0xFF); /* cmp [ok],-1 */
 size_t no_ok=jcc(c,0x84);
 N85_BYTES(c,0x48,0x83,0x7C,0x24,0x30,0x00);
 size_t ok_false=jcc(c,0x84);
 n85_write_frag(c,9);
 size_t ok_done=0;{emit8(c,0xE9);ok_done=c->n;u32(c,0);}
 rel(c,ok_false,c->n);
 n85_write_frag(c,10);
 rel(c,ok_done,c->n);rel(c,no_ok,c->n);
 N85_BYTES(c,0x48,0x83,0x7C,0x24,0x38,0x00); /* cmp [error],0 */
 size_t no_error=jcc(c,0x84);
 n85_write_frag(c,11);
 N85_BYTES(c,0x48,0x8B,0x74,0x24,0x38); /* mov rsi,[error] */
 n85_write_raw_text_json(c);
 rel(c,no_error,c->n);
 n85_write_frag(c,12);
 rel(c,done,c->n);
 n85_epilogue(c);
 return entry;
}
/* Budget/recursion error: message + trace identical to General,
 * then ExitProcess(2). Noreturn; stack is reset like the generic
 * failure target, so it can be jumped to from any context. */
static void n85_emit_budget_thunks(Compiler*c,size_t entries[5]){
 size_t jumps[5];
 for(int i=0;i<5;i++){
  entries[i]=c->n;
  emit8(c,0xB9);u32(c,(uint32_t)(i*N85_MSG_SLOT)); /* mov ecx,off */
  emit8(c,0xE9);jumps[i]=c->n;u32(c,0);
 }
 const size_t common=c->n;
 for(int i=0;i<5;i++)rel(c,jumps[i],common);
 N85_BYTES(c,0x48,0x83,0xE4,0xF0, /* and rsp,-16 */
             0x48,0x81,0xEC,0xC0,0,0,0, /* sub rsp,192 (i64 buf) */
             0x48,0x89,0x4C,0x24,0x30); /* mov [rsp+48],rcx */
 emit8(c,0xB9);u32(c,0xFFFFFFF4u); /* STD_ERROR_HANDLE */
 call_import(c,F_STD);
 N85_BYTES(c,0x49,0x89,0xC4); /* mov r12,rax */
 n85_lea_state(c,6,N85_OFF_MSG);
 N85_BYTES(c,0x48,0x03,0x74,0x24,0x30); /* add rsi,[rsp+48] */
 n85_write_cstr_rsi(c);
 n85_load_state(c,0,N85_OFF_DEPTH);
 N85_BYTES(c,0x48,0x89,0x44,0x24,0x38, /* mov [rsp+56],rax */
             0x4D,0x31,0xED);          /* xor r13,r13 i=0 (rbx is
                                        * write_i64's buffer) */
 const size_t loop=c->n;
 N85_BYTES(c,0x49,0x83,0xFD,0x0C); /* cmp r13,12 */
 size_t exit1=jcc(c,0x83);
 N85_BYTES(c,0x4C,0x3B,0x6C,0x24,0x38); /* cmp r13,[depth] */
 size_t exit2=jcc(c,0x83);
 N85_BYTES(c,0x48,0x8B,0x44,0x24,0x38, /* mov rax,[depth] */
             0x48,0xFF,0xC8,           /* dec rax */
             0x4C,0x29,0xE8,           /* sub rax,r13 */
             0x48,0x89,0x44,0x24,0x48); /* mov [rsp+72],rax frame */
 n85_lea_state(c,1,N85_OFF_FRAMES);
 N85_BYTES(c,0x48,0x8B,0x04,0xC1, /* mov rax,[rcx+rax*8] fn */
             0x48,0x89,0x44,0x24,0x40); /* mov [rsp+64],rax */
 n85_write_frag(c,13);
 n85_lea_state(c,6,N85_OFF_FN_NAMES);
 N85_BYTES(c,0x48,0x8B,0x44,0x24,0x40,
             0x48,0xC1,0xE0,0x06, /* shl rax,6 */
             0x48,0x01,0xC6);     /* add rsi,rax */
 n85_write_cstr_rsi(c);
 /* Blocco C: "  at name() (file:line)" like General when the
  * function has a recorded file and the frame a line; else the
  * name-only form. fn fileidx at [rsp+80], line reloaded. */
 n85_lea_state(c,1,N85_OFF_FN_FILEIDX);
 N85_BYTES(c,0x48,0x8B,0x44,0x24,0x40, /* mov rax,[fn] */
            0x48,0x8B,0x04,0xC1,       /* mov rax,[rcx+rax*8] */
            0x48,0x89,0x44,0x24,0x50,  /* mov [rsp+80],rax */
            0x48,0x85,0xC0);           /* test rax,rax */
 size_t name_only1=jcc(c,0x88);        /* js */
 n85_lea_state(c,1,N85_OFF_FRAME_LINES);
 N85_BYTES(c,0x48,0x8B,0x44,0x24,0x48, /* mov rax,[frame] */
            0x48,0x8B,0x04,0xC1,       /* mov rax,[rcx+rax*8] */
            0x48,0x85,0xC0);
 size_t name_only2=jcc(c,0x8E);        /* jle */
 n85_write_frag(c,14);                 /* "() (" */
 n85_lea_state(c,6,N85_OFF_FILES);
 N85_BYTES(c,0x48,0x8B,0x44,0x24,0x50, /* mov rax,[fileidx] */
            0x48,0xC1,0xE0,0x08,       /* shl rax,8 (256 slot) */
            0x48,0x01,0xC6);           /* add rsi,rax */
 n85_write_cstr_rsi(c);
 n85_write_byte_imm(c,':');
 n85_lea_state(c,1,N85_OFF_FRAME_LINES);
 N85_BYTES(c,0x48,0x8B,0x44,0x24,0x48,
            0x48,0x8B,0x04,0xC1);      /* rax=line */
 n85_write_i64(c);
 n85_write_byte_imm(c,')');
 n85_write_byte_imm(c,'\n');
 size_t frame_done=0;n82_jump(c,&frame_done);
 rel(c,name_only1,c->n);rel(c,name_only2,c->n);
 n85_write_byte_imm(c,'(');
 n85_write_byte_imm(c,')');
 n85_write_byte_imm(c,'\n');
 rel(c,frame_done,c->n);
 N85_BYTES(c,0x49,0xFF,0xC5); /* inc r13 */
 jmp(c,loop);
 rel(c,exit1,c->n);rel(c,exit2,c->n);
 /* General's frames-total line past 12 frames (blocco C). */
 n85_load_state(c,0,N85_OFF_DEPTH);
 N85_BYTES(c,0x48,0x83,0xF8,0x0C); /* cmp rax,12 */
 {size_t skip=jcc(c,0x86);         /* jbe */
  const char*pre="  ... (";
  for(int i=0;pre[i];i++)n85_write_byte_imm(c,pre[i]);
  n85_load_state(c,0,N85_OFF_DEPTH);
  n85_write_i64(c);
  const char*post=" frames total)\n";
  for(int i=0;post[i];i++)n85_write_byte_imm(c,post[i]);
  rel(c,skip,c->n);}
 emit8(c,0xB9);u32(c,2);
 call_import(c,F_EXIT);
 emit8(c,0xCC);
}
static void n85_emit_thunks(Compiler*c){
 if(!c->agent_enabled||c->err)return;
 struct {size_t entry;uint32_t frame;} thunks[4];
 thunks[0].entry=n85_emit_tick_thunk(c);thunks[0].frame=48;
 thunks[1].entry=n85_emit_deadline_thunk(c);thunks[1].frame=48;
 thunks[2].entry=n85_emit_init_thunk(c);thunks[2].frame=128;
 thunks[3].entry=n85_emit_audit_thunk(c);thunks[3].frame=160;
 size_t budget_entries[5];
 n85_emit_budget_thunks(c,budget_entries);
 if(n3ir75_unwind_active){
  for(int i=0;i<4;i++){
   if(c->n75_count>=N75_MAX_FRAMES){
    bad(c,"agent thunk unwind capacity exceeded");return;}
   const int slot=c->n75_count++;
   c->n75_begin[slot]=thunks[i].entry;
   c->n75_frame[slot]=thunks[i].frame;
   c->n75_end[slot]=i<3?thunks[i+1].entry:budget_entries[0];
  }
 }
 const size_t call_targets[4]={thunks[0].entry,thunks[2].entry,
  thunks[3].entry,thunks[1].entry};
 const int call_kinds[4]={N85_PATCH_CALL_TICK,N85_PATCH_CALL_INIT,
  N85_PATCH_CALL_AUDIT,N85_PATCH_CALL_DEADLINE};
 for(int i=0;i<4;i++)
  for(int j=0;j<c->n85_npatch[call_kinds[i]];j++)
   rel(c,c->n85_patches[call_kinds[i]][j],call_targets[i]);
 for(int i=0;i<5;i++)
  for(int j=0;j<c->n85_npatch[i];j++)
   rel(c,c->n85_patches[i][j],budget_entries[i]);
}
#endif
