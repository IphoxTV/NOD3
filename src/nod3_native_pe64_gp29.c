/* NOD3 GP28: experimental typed-function subset -> Windows AMD64 PE32+.
 * Compiles .n3 directly to machine code without external toolchain use.
 * Supports typed int/bool locals, up to four function arguments, recursion,
 * arithmetic with checked exact-safe integers, if/while, print and return.
 * GP28 specializes immediate arithmetic, comparisons, modulo powers of two,
 * and restores the ABI stack before all arithmetic error exits.
 * This is NOT a full NOD3 General compiler or a production PE toolchain. */
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <windows.h>
#include <io.h>
#include "nod3_typed_ir.h"
/* The opt-in tagged backend may embed a complete graph evaluator + sampled
 * search along with the managed runtime. Reserve up to 1MiB for the
 * compiler's temporary x64 code array, not a fixed 1MiB EXE section.
 * (Raised from 128KiB in M8: stdlib data modules plus the managed
 * runtime helpers exceed 128KiB of emitted code; the array is heap
 * allocated and every RVA is computed from the emitted byte count.)
 * Historical GP36 and other native modes retain their old 32KiB limit.
 * The actual PE code section remains trimmed to the emitted byte count.
 */
#ifdef N3IR43_FEATURE
#define N_CODE 4194304u /* maturita2 B: was 1MiB; a 371-function gestionale (std included, tree-shaken) exceeds 1MiB of emitted code. Heap buffer, PE .text trimmed to emitted bytes, rel32 range unaffected. */
#else
#define N_CODE 32768u
#endif
#define N_DATA 4096u
#ifdef N3IR35_FEATURE
#undef N_DATA
#ifdef N3IR43_FEATURE
#define N_DATA 1048576u /* M13: literal pool bound; buffer lives in heap Compiler, PE .data trimmed to used bytes */
#else
#define N_DATA 65536u
#endif
#define N35_TEXT_FILES 12
#ifdef N3IR43_FEATURE
#define N35_TEXT_LITERALS 2048 /* M13: total literal slots incl. private/record/try/graph/cap-root labels (M10: 512) */
#else
#define N35_TEXT_LITERALS 16 /* historical compiler bound */
#endif
#define N35_TEXT_BUFFERS 8
#define N35_TEXT_CAPACITY 2048u
/* Relocation symbol ranges must never overlap. M13: literal IDs moved
 * to 4096.. so 2048 slots cannot alias the F36/F43/F82/F83 import and
 * scratch IDs at 760..834 or the buffer/newline IDs at 900..920.
 * Symbol IDs are compiler-private; resolved PE bytes remain unchanged.
 */
enum {F35_FILE_BASE=200,F35_TEMP_BASE=220,F35_LITERAL_BASE=4096,
 F35_BUFFER_BASE=900,F35_NEWLINE=920};
#ifdef N3IR36_FEATURE
#define N36_TEXT_CAPACITY 32768u /* GP36/GP35 historical text bound */
#ifdef N3IR43_FEATURE
#define N43_TEXT_CAPACITY 4194304u /* M13: tagged file/text bound, General parity (was 32 KiB) */
#endif
#define N36_TOTAL_BUDGET (64u*1024u*1024u)
enum {F36_GETHEAP=760,F36_ALLOC=761,F36_USED=762};
#ifdef N3IR43_FEATURE
enum {F43_FREE=770,F43_HEAD=771,F43_STACK_TOP=772,
 F59_AUTO_THRESHOLD=773,F65_LASTERROR=774,F68_ENVVAR=775,F69_CMDLINE=776,
 F70_SLEEP=777,F70_FLUSH=778,F70_PID=779,F70_LOCKHANDLE=780,
 F80_UTF8=781,
 /* M9 system imports, opt-in per builtin actually used. */
 F82_MKDIR=790,F82_RMDIR,F82_FIND_FIRST,F82_FIND_NEXT,F82_FIND_CLOSE,
 F82_GET_ATTRS,F82_SET_ENV,F82_GET_CWD,F82_SYSTEM_TIME,F82_QPC,
 F82_QPF,F82_CREATE_PIPE,F82_SET_HANDLE_INFO,F82_CREATE_PROCESS,
 F82_WAIT,F82_EXIT_CODE,F82_TERMINATE,F82_PEEK_PIPE,F82_SCRATCH,F82_LAST,
 /* M10 Winsock imports (ws2_32.dll), opt-in when a try_tcp_* is used. */
 F83_WSA_STARTUP=820,F83_GETADDRINFO,F83_FREEADDRINFO,F83_SOCKET,
 F83_CONNECT,F83_SEND,F83_RECV,F83_CLOSESOCKET,F83_SETSOCKOPT,
 F83_GETSOCKOPT,F83_IOCTLSOCKET,F83_SELECT,F83_WSA_LAST_ERROR,
 /* M13 TCP server imports. */
 F83_BIND,F83_LISTEN,F83_ACCEPT,F83_GETSOCKNAME,
 F83_SCRATCH,F83_LAST,F85_STATE=850,
 /* Fronte C: WinAPI-W file paths in IR79 + pack state/imports. */
 F88_STATE=860,F88_CREATEW,F88_MOVEW,F88_DELETEW,
 F88_LOADLIB,F88_GETPROC,F88_GETSYSDIR,F88_LAST,
 /* Blocco B: thread pack state/imports (try_thread_* on IR79). */
 F90_STATE=870,F90_CREATE_THREAD,F90_WAIT,F90_GET_TID,
 F90_ACQUIRE_SRW,F90_RELEASE_SRW,F90_SLEEP_COND,F90_WAKE_ALL,
 F90_TICK64,F90_TLS_ALLOC,F90_TLS_GET,F90_TLS_SET,F90_LAST};
#define N88_STATE_BYTES 8192u
#define N90_STATE_BYTES 16384u
static int n88_unicode_mode(void);

enum {N82_IMPORT_MKDIR=1,N82_IMPORT_RMDIR=2,N82_IMPORT_FIND=4,
 N82_IMPORT_ATTRS=8,N82_IMPORT_SET_ENV=16,N82_IMPORT_CWD=32,
 N82_IMPORT_TIME=64,N82_IMPORT_QPC=128,N82_IMPORT_PROCESS=256};
enum {N83_IMPORT_NETWORK=1};
#endif
#ifdef N3IR43_FEATURE
/* SUPERARE2 blocco 4: agent runtime state block in .data (IR79 only,
 * allocated only for `intent agent` programs). The supervisor audit
 * path comes from the NOD3_AUDIT_FILE environment variable at init;
 * the program gets no handle, name or switch for the audit file.
 * Layout: counters, call-frame indices for the error trace, budget
 * messages, JSON fragments, function names, effect op names, the
 * declared host allowlist and the audit path buffer. */
/* maturita2 B: fn-name table holds all 1024 functions (was 256), so
 * the budget-error trace names functions past the old PE64 ceiling.
 * Agent programs only; offsets after FN_NAMES shift accordingly. */
/* Blocco C: trace file:line tables appended after the audit path:
 * per-frame current line (256), per-function file index and
 * definition line (1024 each), deduplicated file names (32). */
#define N85_STATE_BYTES 103488u
enum {N85_OFF_OPS=0,N85_OFF_OUTPUT=8,N85_OFF_SEQ=16,
 N85_OFF_AUDIT_HANDLE=24,N85_OFF_DEADLINE=32,N85_OFF_FREQ=40,
 N85_OFF_DEPTH=48,N85_OFF_TARGET=56,N85_OFF_OP_INDEX=64,
 N85_OFF_SCRATCH=72,N85_OFF_FRAMES=128,N85_OFF_MSG=2176,
 N85_MSG_SLOT=192,N85_OFF_FRAG=3136,N85_FRAG_SLOT=64,
 N85_OFF_FN_NAMES=4160,N85_FN_NAME_SLOT=64,N85_FN_NAME_COUNT=1024,
 N85_OFF_OP_NAMES=69696,N85_OP_NAME_SLOT=32,
 N85_OFF_HOSTS=71744,N85_HOST_SLOT=128,
 N85_OFF_AUDIT_PATH=72768,N85_AUDIT_PATH_BYTES=4096,
 N85_OFF_FRAME_LINES=76864,N85_OFF_FN_FILEIDX=78912,
 N85_OFF_FN_DEFLINE=87104,N85_OFF_FILES=95296,
 N85_FILE_SLOT=256,N85_FILE_COUNT=32};
enum {N85_PATCH_BUDGET_OPS=0,N85_PATCH_BUDGET_TIME,
 N85_PATCH_BUDGET_MEMORY,N85_PATCH_BUDGET_OUTPUT,
 N85_PATCH_RECURSION,N85_PATCH_CALL_TICK,N85_PATCH_CALL_INIT,
 N85_PATCH_CALL_AUDIT,N85_PATCH_CALL_DEADLINE,N85_PATCH_KINDS};
static const char*const n85_budget_names[4]={
 "ops","time_ms","memory_kb","output_bytes"};
static const char*const n85_fragments[16]={
 "{\"seq\":0,\"op\":\"agent_init\",\"time_ms\":",",\"ops\":",
 ",\"memory_kb\":",",\"output_bytes\":",",\"seed\":","}\n",
 "{\"seq\":",",\"op\":",",\"target\":",",\"ok\":true",",\"ok\":false",
 ",\"error\":","}\n","  at ","() (","NOD3_AUDIT_FILE"};
/* Same effect list as the General audit wrapper, same order. */
static const char*const n85_effect_names[]={
 "read_text","write_text","append_text","try_read_text",
 "try_write_text","try_write_text_atomic","try_read_bytes",
 "try_write_bytes","file_exists","try_list_dir","try_mkdir",
 "try_remove_dir","try_remove_file","try_rename","try_stat",
 "try_claim_file_lock","env","try_set_env","try_cwd","read_stdin",
 "try_run","getpid","try_tcp_connect","try_tcp_send",
 "try_tcp_recv","try_tcp_close","try_tcp_listen","try_tcp_accept",
 "try_tcp_send_bytes","try_tcp_recv_bytes","try_https_request",
 "try_poll","try_gfx_open","try_gfx_draw","try_gfx_present",
 "try_gfx_save","try_gfx_close","try_gfx_clipboard",
 "try_sqlite_open","try_sqlite_exec",
 "try_sqlite_query","try_sqlite_close","exit",NULL};
#endif /* N3IR43_FEATURE agent state */
/* Compile-time rejection of overlapping relocation symbol namespaces.
 * N3TIR71 found that extending literals beyond 50 IDs could alias the
 * historical F35_NEWLINE=290 pseudo-symbol. Keep these ranges disjoint.
 */
typedef char N35RelocRangesDoNotOverlap[
 (F35_FILE_BASE+N35_TEXT_FILES<F35_TEMP_BASE&&
  F35_TEMP_BASE+N35_TEXT_FILES<F35_BUFFER_BASE&&
  F35_BUFFER_BASE+N35_TEXT_BUFFERS<F35_NEWLINE&&
  F35_NEWLINE<F35_LITERAL_BASE
#ifdef N3IR43_FEATURE
  &&(int)F83_LAST<(int)F35_BUFFER_BASE
  &&(int)F36_GETHEAP<(int)F35_BUFFER_BASE
#endif
 )?1:-1];
#endif
#endif
#define N_VARS 64
#define N_FUNCS 32
#define N75_MAX_FRAMES 1088 /* maturita2 B: 1024 functions + 24 graph thunks + GC + args + 4 agent thunks = 1054 worst case; not a PE .pdata section-size cap (metadata stays under the 64 KiB budget: 20 B xdata + 12 B pdata per frame) */
#define N75_MAX_ENTRIES (N75_MAX_FRAMES + 19u) /* formatter COFF record budget */
#define N75_GC_FRAME 0xFFFFFFFFu /* IR75+ conservative collector unwind marker */
#define N88_BLOB_FRAME 0xFFFFFFFEu /* Fronte C pack blob: same 8-push
 * RBP frame shape as the GC, distinct marker so both can coexist */
#ifdef N3IR43_FEATURE
#include "nod3_ir77_decimal15_unwind.h" /* exact audited COFF unwind metadata */
#endif
#define N_ARGS 4
#ifdef N3IR43_FEATURE
#define N_FIX 65536 /* maturita2 B: was 32768 (M8); the tree-shaken gestionale alone emits more runtime-check fixups than that. Heap tables in Compiler. */
#define N43_PATCH_CAP 65536 /* maturita2 B: was 32768 (M13); call/branch/GC/formatter patch tables, aligned with N_FIX */
#else
#define N_FIX 4096
#endif
#define N_SAFE 9007199254740991LL
enum { K_END,K_ID,K_NUM,K_SYM };
enum { T_BAD,T_INT,T_BOOL,
#ifdef N3IR35_FEATURE
 T_STR
#endif
};
enum { F_VAR=1,F_STD,F_WRITE,F_EXIT,F_END,F_COUNT,
 F34_CREATE,F34_READ,F34_CLOSE,F34_MOVE,F34_DELETE,F34_SIZE,F34_PATH,F34_TEMP,F34_VALUE,F34_COUNT };
typedef struct {int kind,line;char word[128];} Token;
typedef struct {char name[64];int type,mutable_;size_t offset;} Var;
typedef struct {size_t at;int kind,index;} Fix;
typedef struct {
 char name[64];
 char args[N_ARGS][64];
 int types[N_ARGS],argc;
 size_t entry;
} NFunc;
typedef struct {
 const char *src;int line,err,returned,in_main,nfunc,argc;
 int hot_a,hot_b; /* GP27: per-function locals cached in R12 and R15 */
#ifdef N3IR34_FEATURE
 int state_io_enabled;char state_path[64];
#endif
#ifdef N3IR35_FEATURE
 int text_enabled,text_files,text_literals,text_buffers;
 char text_file[N35_TEXT_FILES][64];
 struct {uint32_t len;unsigned char bytes[1024];} text_literal[N35_TEXT_LITERALS]; /* M13: literal length matches General token bound */
#endif
#ifdef N3IR43_FEATURE
 int file_try_enabled; /* GetLastError for try-file/stdin/env */
 int process_env_enabled,process_args_enabled; /* optional KERNEL32 functions */
 int native_lock_enabled,native_atomic_enabled; /* extra WinAPI, opt-in */
 int m9_imports; /* N82_IMPORT_* bitmask, opt-in per system builtin */
 int pack_enabled; /* Fronte C: pack blob used */
 int thread_enabled; /* Blocco B: thread blob used */
 int m10_imports; /* N83_IMPORT_* bitmask, opt-in per network builtin */
 size_t n75_begin[N75_MAX_FRAMES],n75_end[N75_MAX_FRAMES];
 uint32_t n75_frame[N75_MAX_FRAMES];int n75_count; /* per-function x64 unwind */
 size_t n77_formatter_begin;
 int n77_formatter_active; /* COFF metadata, not synthetic frame info */
 /* SUPERARE2 blocco 4 agent runtime (IR79): config copied from the
  * shared frontend intent declaration; patch sites for the agent
  * thunks and budget-error entries emitted after the functions. */
 int agent_enabled,agent_seed_set,agent_nhosts,agent_fn_count;
 long long agent_time_ms,agent_ops_limit,agent_memory_bytes;
 long long agent_output_limit,agent_seed;
 char agent_hosts[8][128];
 char agent_fn_names[1024][64]; /* maturita2 B: was 256, matches N3IR31_MAX_FUNCTIONS */
 char agent_files[32][256];int agent_nfiles;
 int agent_fn_fileidx[1024],agent_fn_defline[1024];
 size_t n85_patches[N85_PATCH_KINDS][N43_PATCH_CAP];
 int n85_npatch[N85_PATCH_KINDS];
#endif
 N3TirModule typed_ir; /* GP29: shared signature IR, used for call checks */
 size_t entry;
 int stackdepth;
 NFunc funcs[N_FUNCS];
 char msg[200];Token tok;
 Var vars[N_VARS];int nvars;
 unsigned char code[N_CODE];size_t n;
 unsigned char data[N_DATA]; /* M13: image .data scratch, heap with Compiler (was stack array) */
 Fix fix[N_FIX];int nfix;
 size_t fail[N_FIX];int nfail;
} Compiler;
static void bad(Compiler *c,const char *reason){
 if(c->err)return;c->err=1;
 snprintf(c->msg,sizeof(c->msg),"line %d: %s near '%s'",c->tok.line,reason,c->tok.word);
}
static void next(Compiler *c){
 const char *p=c->src;
 for(;;){
  if(*p==' '||*p=='\t'||*p=='\r'){p++;continue;}
  if(*p=='\n'){p++;c->line++;continue;}
  if(p[0]=='/'&&p[1]=='/'){p+=2;while(*p&&*p!='\n')p++;continue;}
  break;
 }
 c->tok.kind=K_END;c->tok.word[0]=0;c->tok.line=c->line;
 if(!*p){c->src=p;return;}
 const char *start=p;
 if(isalpha((unsigned char)*p)||*p=='_'){
  p++;while(isalnum((unsigned char)*p)||*p=='_')p++;
  c->tok.kind=K_ID;
 }else if(isdigit((unsigned char)*p)){
  p++;while(isdigit((unsigned char)*p))p++;
  c->tok.kind=K_NUM;
 }else{
  c->tok.kind=K_SYM;p++;
  if((*start=='='||*start=='!'||*start=='<'||*start=='>')&&*p=='=')p++;
  else if(*start=='-'&&*p=='>')p++;
 }
 size_t len=(size_t)(p-start);
 if(len>=sizeof(c->tok.word)){bad(c,"token too long");return;}
 memcpy(c->tok.word,start,len);c->tok.word[len]=0;c->src=p;
}
static int is(Compiler *c,const char*s){return !strcmp(c->tok.word,s);}
static int take(Compiler *c,const char*s){if(is(c,s)){next(c);return 1;}return 0;}
static void need(Compiler *c,const char*s){if(!take(c,s))bad(c,"expected another token");}
static void emit8(Compiler*c,unsigned n){
 if(c->err)return;
 if(c->n>=N_CODE){bad(c,"code buffer full");return;}
 c->code[c->n++]=(unsigned char)n;
}
static void u32(Compiler*c,uint32_t n){for(int j=0;j<4;j++)emit8(c,n>>(8*j));}
static void u64(Compiler*c,uint64_t n){for(int j=0;j<8;j++)emit8(c,(unsigned)(n>>(8*j)));}
static void seq(Compiler*c,const unsigned char*b,size_t n){for(size_t j=0;j<n;j++)emit8(c,b[j]);}
static void put32(unsigned char*b,size_t at,uint32_t n){
 for(int j=0;j<4;j++)b[at+(size_t)j]=(unsigned char)(n>>(8*j));
}
static void put64(unsigned char*b,size_t at,uint64_t n){
 for(int j=0;j<8;j++)b[at+(size_t)j]=(unsigned char)(n>>(8*j));
}
static uint32_t align_to(uint32_t x,uint32_t n){return (x+n-1u)&~(n-1u);}
static void rel(Compiler*c,size_t pos,size_t dest){
 int64_t d=(int64_t)dest-(int64_t)pos-4;
 if(pos+4>c->n||d>INT32_MAX||d<INT32_MIN){bad(c,"invalid relative jump");return;}
 put32(c->code,pos,(uint32_t)(int32_t)d);
}
static size_t jcc(Compiler*c,unsigned opcode){
 emit8(c,0x0f);emit8(c,opcode);
 size_t at=c->n;u32(c,0);return at;
}
static void jmp(Compiler*c,size_t target){emit8(c,0xE9);size_t at=c->n;u32(c,0);rel(c,at,target);}
static void fix(Compiler*c,int kind,int index){
 if(c->nfix>=N_FIX){bad(c,"too many relocations");return;}
 c->fix[c->nfix++]=(Fix){c->n,kind,index};u32(c,0);
}
static void failure(Compiler*c,unsigned branch){
 if(c->nfail>=N_FIX){bad(c,"too many runtime checks");return;}
 c->fail[c->nfail++]=jcc(c,branch);
}
#ifdef N3IR43_FEATURE
static void call_import(Compiler*c,int symbol);
/* SUPERARE2 blocco 4 agent emit helpers. Register numbers are x86
 * encodings (rax0 rcx1 rdx2 rbx3 rsp4 rbp5 rsi6 rdi7 r8..r15).
 * State access is RIP-relative through the F85_STATE fixup, whose
 * index carries the state offset (same convention as F82_SCRATCH). */
static void n85_patch_record(Compiler*c,int kind,size_t at){
 if(c->n85_npatch[kind]>=N43_PATCH_CAP){
  bad(c,"agent thunk patch capacity exceeded");return;}
 c->n85_patches[kind][c->n85_npatch[kind]++]=at;
}
static void n85_patch_jump(Compiler*c,int kind,unsigned branch){
 n85_patch_record(c,kind,jcc(c,branch));
}
static void n85_patch_call(Compiler*c,int kind){
 emit8(c,0xE8);n85_patch_record(c,kind,c->n);u32(c,0);
}
static void n85_rex_reg(Compiler*c,int reg){
 emit8(c,reg>=8?0x4C:0x48);
}
static void n85_state_op(Compiler*c,unsigned opcode,int reg,int off){
 /* opcode reg,[rip+state+off] (0x8D lea, 0x8B mov load) or
  * opcode [rip+state+off],reg (0x89 mov store, 0x01 add). */
 n85_rex_reg(c,reg);emit8(c,opcode);
 emit8(c,0x05|((reg&7)<<3));fix(c,F85_STATE,off);
}
static void n85_lea_state(Compiler*c,int reg,int off){
 n85_state_op(c,0x8D,reg,off);
}
static void n85_load_state(Compiler*c,int reg,int off){
 n85_state_op(c,0x8B,reg,off);
}
static void n85_store_state(Compiler*c,int off,int reg){
 n85_state_op(c,0x89,reg,off);
}
static void n85_inc_state(Compiler*c,int off){
 const unsigned char op[]={0x48,0xFF,0x05};seq(c,op,sizeof(op));
 fix(c,F85_STATE,off);
}
static void n85_dec_state(Compiler*c,int off){
 const unsigned char op[]={0x48,0xFF,0x0D};seq(c,op,sizeof(op));
 fix(c,F85_STATE,off);
}
/* Charge RAX output bytes; exceeding the declared limit is the
 * identical budget_exceeded:output_bytes error, before any of the
 * print's bytes are written (the caller charges the whole print). */
static void n85_charge_output_rax(Compiler*c){
 n85_state_op(c,0x01,0,N85_OFF_OUTPUT); /* add [output],rax */
 n85_load_state(c,0,N85_OFF_OUTPUT);
 const unsigned char cmp[]={0x48,0x3D};seq(c,cmp,sizeof(cmp));
 u32(c,(uint32_t)c->agent_output_limit); /* cmp rax,limit */
 n85_patch_jump(c,N85_PATCH_BUDGET_OUTPUT,0x87); /* ja */
}
/* Dynamic host allowlist: RAX=raw host Text*, preserved. A host not
 * declared in the intent jumps to the caller's capability_denied
 * block (recorded in bad[]), exactly like General's runtime check
 * after host-syntax validation. Clobbers rcx,rdx,r8,r9,r10. */
static void n85_host_allowlist(Compiler*c,size_t*bad,int*nbad){
 if(!c->agent_enabled||!c->agent_nhosts)return;
 size_t pass[8];int npass=0;
 for(int i=0;i<c->agent_nhosts;i++){
  n85_lea_state(c,10,N85_OFF_HOSTS+i*N85_HOST_SLOT); /* r10=declared */
  const unsigned char zero[]={0x48,0x31,0xC9}; /* xor rcx,rcx */
  seq(c,zero,sizeof(zero));
  const size_t loop=c->n;
  const unsigned char bound[]={0x48,0x3B,0x08}; /* cmp rcx,[rax] */
  seq(c,bound,sizeof(bound));
  size_t host_end=jcc(c,0x83); /* jae */
  const unsigned char bytes[]={
   0x44,0x8A,0x44,0x08,0x08, /* mov r8b,[rax+rcx+8] */
   0x45,0x8A,0x0C,0x0A,      /* mov r9b,[r10+rcx] */
   0x45,0x38,0xC8            /* cmp r8b,r9b */
  };seq(c,bytes,sizeof(bytes));
  size_t mismatch=jcc(c,0x85); /* jne next declared host */
  const unsigned char inc[]={0x48,0xFF,0xC1}; /* inc rcx */
  seq(c,inc,sizeof(inc));jmp(c,loop);
  rel(c,host_end,c->n);
  const unsigned char term[]={0x41,0x80,0x3C,0x0A,0x00};
  seq(c,term,sizeof(term)); /* cmp byte [r10+rcx],0 */
  pass[npass++]=jcc(c,0x84); /* je: exact match */
  rel(c,mismatch,c->n);
 }
 emit8(c,0xE9);bad[(*nbad)++]=c->n;u32(c,0); /* denied */
 for(int i=0;i<npass;i++)rel(c,pass[i],c->n);
}
/* sleep_ms deadline pre-check: RAX=validated ms. General refuses
 * before sleeping when now+ms passes the deadline; same here with
 * QPC ticks. Clobbers volatile registers; rdi preserved. */
static void n85_sleep_deadline_check(Compiler*c){
 if(!c->agent_enabled)return;
 const unsigned char frame[]={
  0x57,                   /* push rdi */
  0x48,0x89,0xE7,         /* mov rdi,rsp */
  0x48,0x83,0xE4,0xF0,    /* and rsp,-16 */
  0x48,0x83,0xEC,0x40,    /* sub rsp,64 */
  0x48,0x89,0x44,0x24,0x30 /* mov [rsp+48],rax = ms */
 };seq(c,frame,sizeof(frame));
 const unsigned char lea[]={0x48,0x8D,0x4C,0x24,0x28};
 seq(c,lea,sizeof(lea)); /* lea rcx,[rsp+40] */
 call_import(c,F82_QPC);
 const unsigned char load[]={
  0x48,0x8B,0x44,0x24,0x28 /* mov rax,[rsp+40] = now */
 };seq(c,load,sizeof(load));
 n85_load_state(c,1,N85_OFF_DEADLINE); /* rcx=deadline */
 const unsigned char remain[]={0x48,0x29,0xC1}; /* sub rcx,rax */
 seq(c,remain,sizeof(remain)); /* rcx=remaining ticks (signed) */
 n85_load_state(c,0,N85_OFF_FREQ); /* rax=freq */
 const unsigned char div1[]={
  0x48,0x31,0xD2,         /* xor rdx,rdx */
  0x49,0xBA};seq(c,div1,sizeof(div1));u64(c,1000);
 const unsigned char div2[]={
  0x49,0xF7,0xF2,         /* div r10: rax=freq/1000, rdx=freq%1000 */
  0x48,0x0F,0xAF,0x44,0x24,0x30, /* imul rax,[rsp+48] */
  0x49,0x89,0xC3,         /* mov r11,rax (r10 is the divisor) */
  0x48,0x89,0xD0,         /* mov rax,rdx */
  0x48,0x0F,0xAF,0x44,0x24,0x30, /* imul rax,[rsp+48] */
  0x48,0x31,0xD2,         /* xor rdx,rdx */
  0x49,0xBA};seq(c,div2,sizeof(div2));u64(c,1000);
 const unsigned char div3[]={
  0x49,0xF7,0xF2,         /* div r10 */
  0x4C,0x01,0xD8,         /* add rax,r11 = sleep ticks */
  0x48,0x39,0xC8          /* cmp rax,rcx */
 };seq(c,div3,sizeof(div3));
 n85_patch_jump(c,N85_PATCH_BUDGET_TIME,0x8F); /* jg: past deadline */
 const unsigned char restore_ms[]={
  0x48,0x8B,0x44,0x24,0x30 /* mov rax,[rsp+48] = ms */
 };seq(c,restore_ms,sizeof(restore_ms));
 const unsigned char leave[]={
  0x48,0x89,0xFC,         /* mov rsp,rdi */
  0x5F                    /* pop rdi */
 };seq(c,leave,sizeof(leave));
}
#endif /* N3IR43_FEATURE agent helpers */
static void movimm(Compiler*c,int64_t n){
 /* GP26 compact exact integer materialization:
    xor eax,eax for 0, mov eax,imm32 for positive uint32,
    sign-extending mov rax,imm32 for negative int32, otherwise imm64. */
 if(n==0){emit8(c,0x31);emit8(c,0xC0);return;}
 if(n>0&&(uint64_t)n<=UINT32_MAX){emit8(c,0xB8);u32(c,(uint32_t)n);return;}
 if(n>=INT32_MIN&&n<0){emit8(c,0x48);emit8(c,0xC7);emit8(c,0xC0);u32(c,(uint32_t)(int32_t)n);return;}
 emit8(c,0x48);emit8(c,0xB8);u64(c,(uint64_t)n);
}
/* GP25: every call owns its own locals on the stack, including recursion.
   RBP points to the function's saved-frame location; locals use negative disp32. */
static int gp27_stack_slot(Compiler*c,int v){
 int slot=v;
 if(c->hot_a>=0&&c->hot_a<v)slot--;
 if(c->hot_b>=0&&c->hot_b<v)slot--;
 return slot;
}
static void load(Compiler*c,int v){
 if(v==c->hot_a){
  const unsigned char op[]={0x4C,0x89,0xE0};seq(c,op,sizeof(op)); /* mov rax,r12 */
  return;
 }
 if(v==c->hot_b){
  const unsigned char op[]={0x4C,0x89,0xF8};seq(c,op,sizeof(op)); /* mov rax,r15 */
  return;
 }
 int slot=gp27_stack_slot(c,v);
 emit8(c,0x48);emit8(c,0x8B);
 if(slot<16){emit8(c,0x45);emit8(c,(uint8_t)(-8*(slot+1)));}
 else{emit8(c,0x85);u32(c,(uint32_t)(int32_t)(-8*(slot+1)));}
}
static void store(Compiler*c,int v){
 if(v==c->hot_a){
  const unsigned char op[]={0x49,0x89,0xC4};seq(c,op,sizeof(op)); /* mov r12,rax */
  return;
 }
 if(v==c->hot_b){
  const unsigned char op[]={0x49,0x89,0xC7};seq(c,op,sizeof(op)); /* mov r15,rax */
  return;
 }
 int slot=gp27_stack_slot(c,v);
 emit8(c,0x48);emit8(c,0x89);
 if(slot<16){emit8(c,0x45);emit8(c,(uint8_t)(-8*(slot+1)));}
 else{emit8(c,0x85);u32(c,(uint32_t)(int32_t)(-8*(slot+1)));}
}
static int lookup(Compiler*c,const char*name){
 for(int i=0;i<c->nvars;i++)if(!strcmp(name,c->vars[i].name))return i;
 return -1;
}
static int find_function(Compiler*c,const char*name){
 for(int i=0;i<c->nfunc;i++)if(!strcmp(name,c->funcs[i].name))return i;
 return -1;
}
static void gp27_plan_hot(Compiler*c,const NFunc*def){
 /* A bounded lexical prepass selects at most two frequently referenced locals.
    The production parser still validates all declarations and types; this pass
    never changes program meaning, only chooses physical storage locations. */
 char names[N_VARS][64]={{0}};
 unsigned counts[N_VARS]={0};
 int known=def->argc;
 for(int i=0;i<known;i++)strcpy(names[i],def->args[i]);
 Compiler*scan=(Compiler*)calloc(1,sizeof(*scan));
 if(!scan){bad(c,"cannot allocate GP27 register planner");return;}
 scan->src=c->src;scan->line=c->line;
 int braces=1;
 while(braces>0&&!scan->err){
  next(scan);
  if(scan->tok.kind==K_END)break;
  if(is(scan,"{")){braces++;continue;}
  if(is(scan,"}")){braces--;continue;}
  if(is(scan,"var")||is(scan,"let")){
   next(scan);
   if(scan->tok.kind==K_ID&&known<N_VARS){
    int duplicate=0;
    for(int i=0;i<known;i++)if(!strcmp(names[i],scan->tok.word))duplicate=1;
    if(!duplicate&&strlen(scan->tok.word)<sizeof(names[0]))
     strcpy(names[known++],scan->tok.word);
   }
   continue;
  }
  if(scan->tok.kind==K_ID){
   for(int i=0;i<known;i++)
    if(!strcmp(names[i],scan->tok.word)){counts[i]++;break;}
  }
 }
 free(scan);
 c->hot_a=-1;c->hot_b=-1;
 for(int pass=0;pass<2;pass++){
  int candidate=-1;
  for(int i=0;i<known;i++){
   if(i==c->hot_a||counts[i]==0)continue;
   if(candidate<0||counts[i]>counts[candidate])candidate=i;
  }
  if(pass==0)c->hot_a=candidate;
  else c->hot_b=candidate;
 }
}
static void bounds(Compiler*c){
 /* GP26: R13=+N_SAFE, R14=-N_SAFE, initialized once by main.
    Both are nonvolatile under Win64 ABI and stay live across calls.
    No movabs of bounds is emitted at every arithmetic operation. */
 {const unsigned char high[]={0x4c,0x39,0xe8};seq(c,high,sizeof(high));} /* cmp rax,r13 */
 failure(c,0x8F); /* signed greater than safe max */
 {const unsigned char low[]={0x4c,0x39,0xf0};seq(c,low,sizeof(low));} /* cmp rax,r14 */
 failure(c,0x8C); /* signed less than safe min */
}
static int expr(Compiler*c);
static int primary(Compiler*c){
 if(c->err)return T_BAD;
 if(take(c,"(")){int t=expr(c);need(c,")");return t;}
 if(take(c,"true")){movimm(c,1);return T_BOOL;}
 if(take(c,"false")){movimm(c,0);return T_BOOL;}
 if(c->tok.kind==K_NUM){
  errno=0;char *end=NULL;int64_t n=_strtoi64(c->tok.word,&end,10);
  if(errno||!end||*end||n>N_SAFE){bad(c,"numeric literal exceeds safe integer");return T_BAD;}
  movimm(c,n);next(c);return T_INT;
 }
 if(c->tok.kind==K_ID){
  char name[128];strcpy(name,c->tok.word);next(c);
  if(take(c,"(")){
   int fn=find_function(c,name);
   if(fn<0||!strcmp(name,"main")){bad(c,"function must be declared before call and must not be main");return T_BAD;}
   const NFunc*def=&c->funcs[fn];
   const N3TirFunction *typed=n3tir_find(&c->typed_ir,name);
   if(!typed||!n3tir_native_eligible(typed)||typed->argc!=def->argc){
    bad(c,"typed IR function mismatch");return T_BAD;
   }
   int argc=0;
   if(!is(c,")")){
    for(;;){
     if(argc>=N_ARGS){bad(c,"too many function arguments");return T_BAD;}
     int t=expr(c);
     if(argc>=typed->argc||
        (t==T_INT?N3TIR_INT:t==T_BOOL?N3TIR_BOOL:N3TIR_ANY)!=typed->arg_kinds[argc]){
      bad(c,"typed IR argument count/type mismatch");return T_BAD;
     }
     emit8(c,0x50); /* push computed arg, preserved across nested calls */
     argc++;
     if(!take(c,","))break;
    }
   }
   need(c,")");
   if(argc!=def->argc){bad(c,"wrong number of function arguments");return T_BAD;}
   emit8(c,0xE8);size_t at=c->n;u32(c,0);
   rel(c,at,def->entry); /* rel32 call to already-defined function */
   if(argc){const unsigned char pop[]={0x48,0x83,0xC4,(unsigned char)(argc*8)};seq(c,pop,sizeof(pop));}
   return T_INT;
  }
  int v=lookup(c,name);
  if(v<0){bad(c,"unknown variable");return T_BAD;}
  load(c,v);return c->vars[v].type;
 }
 bad(c,"expected expression");return T_BAD;
}
static int unary(Compiler*c){
 if(take(c,"-")){
  int t=unary(c);if(t!=T_INT)bad(c,"unary minus requires integer");
  {const unsigned char op[]={0x48,0xF7,0xD8};seq(c,op,sizeof(op));} /* neg rax */
  failure(c,0x80);bounds(c);return T_INT;
 }
 if(take(c,"!")){
  int t=unary(c);if(t!=T_BOOL)bad(c,"not requires boolean");
  {const unsigned char op[]={0x48,0x83,0xF8,0x00,0x0F,0x94,0xC0,0x48,0x0F,0xB6,0xC0};seq(c,op,sizeof(op));}
  return T_BOOL;
 }
 return primary(c);
}
/* Exact signed modulo for a compile-time positive divisor:
   magic=floor(2^64/d), q=floor(abs(x)*magic/2^64).
   For abs(x)<=2^53-1, q is exact or one below; correct remainder once.
   No hardware idiv and no floating point approximation. */
static void mod_constant(Compiler*c,uint64_t d){
 if(d==1){movimm(c,0);return;}
 if((d&(d-1u))==0){
  /* Signed remainder by 2^k: abs(x)&(d-1), restore sign.
     Valid throughout NOD3 +/- (2^53-1), including negative inputs.
     No division instruction or costly magic-multiply sequence. */
  const unsigned char prepare[]={0x48,0x89,0xC8,0x49,0x89,0xC3,
    0x49,0xC1,0xFB,0x3F,0x4C,0x31,0xD8,0x4C,0x29,0xD8};
  seq(c,prepare,sizeof(prepare)); /* rax=x, r11=signmask, abs(x) */
  const uint64_t mask=d-1u;
  if(mask<=127){
   const unsigned char op[]={0x48,0x83,0xE0,(unsigned char)mask};
   seq(c,op,sizeof(op));
  }else if(mask<=INT32_MAX){
   emit8(c,0x48);emit8(c,0x25);u32(c,(uint32_t)mask);
  }else{
   emit8(c,0x49);emit8(c,0xBA);u64(c,mask);
   const unsigned char op[]={0x4C,0x21,0xD0};seq(c,op,sizeof(op));
  }
  const unsigned char restore[]={0x4C,0x31,0xD8,0x4C,0x29,0xD8};
  seq(c,restore,sizeof(restore)); /* xor rax,r11; sub rax,r11 */
  return;
 }
 uint64_t magic=UINT64_MAX/d;
 if(UINT64_MAX%d==d-1)magic++;
 {const unsigned char a[]={0x49,0x89,0xCB,0x48,0x89,0xC8,0x48,0x85,0xC0};
  seq(c,a,sizeof(a));} /* r11=x signed; rax=x; test rax */
 size_t nonnegative=jcc(c,0x89);
 {const unsigned char neg[]={0x48,0xF7,0xD8};seq(c,neg,sizeof(neg));}
 rel(c,nonnegative,c->n);
 {const unsigned char mv[]={0x49,0x89,0xC0};seq(c,mv,sizeof(mv));} /* r8=abs(x) */
 emit8(c,0x49);emit8(c,0xBA);u64(c,magic); /* r10=magic */
 {const unsigned char mulhi[]={0x49,0xF7,0xE2,0x48,0x89,0xD0};
  seq(c,mulhi,sizeof(mulhi));} /* rdx:rax=rax*r10; rax=rdx */
 emit8(c,0x49);emit8(c,0xBA);u64(c,d); /* r10=d */
 {const unsigned char muldiv[]={0x49,0x0F,0xAF,0xC2,0x49,0x29,0xC0,0x4D,0x39,0xD0};
  seq(c,muldiv,sizeof(muldiv));} /* rax=q*d; r8=abs(x)-q*d; cmp r8,d */
 size_t corrected=jcc(c,0x82); /* jb */
 {const unsigned char dec[]={0x4D,0x29,0xD0};seq(c,dec,sizeof(dec));} /* r8-=d */
 rel(c,corrected,c->n);
 {const unsigned char result[]={0x4C,0x89,0xC0,0x4D,0x85,0xDB};
  seq(c,result,sizeof(result));} /* rax=r8; test original r11 */
 size_t positive=jcc(c,0x89);
 {const unsigned char neg[]={0x48,0xF7,0xD8};seq(c,neg,sizeof(neg));}
 rel(c,positive,c->n);
}
/* GP28 typed expression lowering:
   Recognize an unsigned literal operand without changing semantic evaluation
   of a larger expression. The caller may request rejection of any trailing
   multiplicative operator (because + / comparisons bind more loosely).
   The value is within NOD3's exact signed integer domain. */
static int gp28_take_literal(Compiler*c,int64_t*value,int check_trailing){
 if(c->tok.kind!=K_NUM)return 0;
 errno=0;
 char*end=NULL;
 int64_t n=_strtoi64(c->tok.word,&end,10);
 if(errno||!end||*end||n<0||n>N_SAFE)return 0;
 const char*saved_src=c->src;
 const int saved_line=c->line;
 const Token saved_tok=c->tok;
 next(c);
 if(c->err)return 0;
 if(check_trailing&&((is(c,"*")||is(c,"/")||is(c,"%"))||
    (check_trailing>1&&(is(c,"+")||is(c,"-")||
      is(c,"<")||is(c,"<=")||is(c,">")||is(c,">="))))){
  c->src=saved_src;c->line=saved_line;c->tok=saved_tok;
  return 0;
 }
 *value=n;return 1;
}
static void gp28_checked_imul_imm(Compiler*c,int64_t x){
 if(x==0){movimm(c,0);return;}
 if(x==1)return;
 if(x<=127){
  const unsigned char op[]={0x48,0x6B,0xC0,(unsigned char)x};
  seq(c,op,sizeof(op));
 }else{
  const unsigned char op[]={0x48,0x69,0xC0};
  seq(c,op,sizeof(op));u32(c,(uint32_t)x);
 }
 failure(c,0x80); /* JO: signed 64-bit multiplication overflow */
 bounds(c); /* enforce NOD3 exact numeric integer domain */
}
static void gp28_checked_addsub_imm(Compiler*c,int sub,uint32_t n){
 if(n==0)return;
 if(n<=127){
  const unsigned char op[]={0x48,0x83,(unsigned char)(sub?0xE8:0xC0),(unsigned char)n};
  seq(c,op,sizeof(op));
 }else{
  emit8(c,0x48);emit8(c,sub?0x2D:0x05);u32(c,n);
 }
 failure(c,0x80); /* signed overflow */
 bounds(c);
}
static void gp28_cmp_imm(Compiler*c,uint32_t n){
 if(n<=127){
  const unsigned char op[]={0x48,0x83,0xF8,(unsigned char)n};
  seq(c,op,sizeof(op));
 }else{
  emit8(c,0x48);emit8(c,0x3D);u32(c,n);
 }
}
static void gp28_cmp_result(Compiler*c,unsigned condition){
 emit8(c,0x0F);emit8(c,condition);emit8(c,0xC0);
 {const unsigned char zx[]={0x48,0x0F,0xB6,0xC0};seq(c,zx,sizeof(zx));}
}
static int mul(Compiler*c){
 int t=unary(c);
 while(is(c,"*")||is(c,"/")||is(c,"%")){
  char op=c->tok.word[0];next(c);
  int64_t literal=0;
  if((op=='*'||op=='%')&&gp28_take_literal(c,&literal,0)){
   if(t!=T_INT){bad(c,"numeric operator requires integers");return T_BAD;}
   if(op=='*'){
    if(literal<=INT32_MAX)gp28_checked_imul_imm(c,literal);
    else{
     emit8(c,0x49);emit8(c,0xBA);u64(c,(uint64_t)literal);
     {const unsigned char imul[]={0x49,0x0F,0xAF,0xC2};seq(c,imul,sizeof(imul));}
     failure(c,0x80);bounds(c);
    }
   }else if(literal==0){
    /* Preserve runtime failure for division by zero, not compile-time rejection. */
    {const unsigned char z[]={0x31,0xC0,0x85,0xC0};seq(c,z,sizeof(z));}
    failure(c,0x84);
   }else{
    {const unsigned char mov[]={0x48,0x89,0xC1};seq(c,mov,sizeof(mov));} /* rcx=dividend */
    mod_constant(c,(uint64_t)literal);
   }
   t=T_INT;continue;
  }
  emit8(c,0x50); /* push LHS, preserve evaluation order */
  int rhs=unary(c);emit8(c,0x59); /* pop LHS into rcx */
  if(t!=T_INT||rhs!=T_INT)bad(c,"numeric operator requires integers");
  if(op=='*'){
   {const unsigned char m[]={0x48,0x0F,0xAF,0xC8};seq(c,m,sizeof(m));}
   failure(c,0x80);
   {const unsigned char m[]={0x48,0x89,0xC8};seq(c,m,sizeof(m));}
  }else{
   {const unsigned char setup[]={0x49,0x89,0xC2,0x4D,0x85,0xD2};seq(c,setup,sizeof(setup));}
   failure(c,0x84);
   {const unsigned char d[]={0x48,0x89,0xC8,0x48,0x99,0x49,0xF7,0xFA};seq(c,d,sizeof(d));}
   if(op=='%'){const unsigned char mv[]={0x48,0x89,0xD0};seq(c,mv,sizeof(mv));}
   else{const unsigned char rem[]={0x48,0x85,0xD2};seq(c,rem,sizeof(rem));failure(c,0x85);}
  }
  bounds(c);t=T_INT;
 }
 return t;
}
static int add(Compiler*c){
 int t=mul(c);
 while(is(c,"+")||is(c,"-")){
  char op=c->tok.word[0];next(c);
  int64_t literal=0;
  if(gp28_take_literal(c,&literal,1)){
   if(t!=T_INT){bad(c,"add/subtract requires integers");return T_BAD;}
   if(literal<=INT32_MAX)gp28_checked_addsub_imm(c,op=='-',(uint32_t)literal);
   else{
    emit8(c,0x49);emit8(c,0xBA);u64(c,(uint64_t)literal); /* r10=imm64 */
    {const unsigned char m[]={0x4C,(unsigned char)(op=='+'?0x01:0x29),0xD0};
     seq(c,m,sizeof(m));} /* add/sub rax,r10 */
    failure(c,0x80);bounds(c);
   }
   t=T_INT;continue;
  }
  emit8(c,0x50); /* push LHS before evaluating complex RHS */
  int rhs=mul(c);emit8(c,0x59);
  if(t!=T_INT||rhs!=T_INT)bad(c,"add/subtract requires integers");
  const unsigned char a[]={0x48,(unsigned char)(op=='+'?0x01:0x29),0xC1};
  seq(c,a,sizeof(a));
  failure(c,0x80);
  {const unsigned char mv[]={0x48,0x89,0xC8};seq(c,mv,sizeof(mv));}
  bounds(c);t=T_INT;
 }
 return t;
}
static void gp28_cmp_large_literal(Compiler*c,int64_t literal){
 if(literal<=INT32_MAX){gp28_cmp_imm(c,(uint32_t)literal);return;}
 emit8(c,0x49);emit8(c,0xBA);u64(c,(uint64_t)literal); /* mov r10,imm64 */
 {const unsigned char op[]={0x4C,0x39,0xD0};seq(c,op,sizeof(op));} /* cmp rax,r10 */
}
static int comparison(Compiler*c){
 int t=add(c);
 if(is(c,"<")||is(c,"<=")||is(c,">")||is(c,">=")){
  char op[4];strcpy(op,c->tok.word);next(c);
  const unsigned condition=!strcmp(op,"<")?0x9C:!strcmp(op,"<=")?0x9E:!strcmp(op,">")?0x9F:0x9D;
  int64_t literal=0;
  if(gp28_take_literal(c,&literal,2)){
   if(t!=T_INT){bad(c,"ordering requires integers");return T_BAD;}
   gp28_cmp_large_literal(c,literal);
   gp28_cmp_result(c,condition);
   return T_BOOL;
  }
  emit8(c,0x50);
  int rhs=add(c);emit8(c,0x59);
  if(t!=T_INT||rhs!=T_INT)bad(c,"ordering requires integers");
  {const unsigned char cmp[]={0x48,0x39,0xC1};seq(c,cmp,sizeof(cmp));}
  gp28_cmp_result(c,condition);
  return T_BOOL;
 }
 return t;
}
static int expr(Compiler*c){
 int t=comparison(c);
 if(is(c,"==")||is(c,"!=")){
  int notequal=is(c,"!=");next(c);
  int64_t literal=0;
  if(gp28_take_literal(c,&literal,2)){
   if(t!=T_INT){bad(c,"equality requires same types");return T_BAD;}
   gp28_cmp_large_literal(c,literal);
   gp28_cmp_result(c,notequal?0x95:0x94);
   return T_BOOL;
  }
  emit8(c,0x50);
  int rhs=comparison(c);emit8(c,0x59);
  if(t!=rhs)bad(c,"equality requires same types");
  {const unsigned char cmp[]={0x48,0x39,0xC1};seq(c,cmp,sizeof(cmp));}
  gp28_cmp_result(c,notequal?0x95:0x94);
  return T_BOOL;
 }
 return t;
}

static void call_import(Compiler*c,int symbol){
 emit8(c,0xFF);emit8(c,0x15);fix(c,symbol,0); /* call qword ptr [rip+IAT] */
}
static void exit_process(Compiler*c,int immediate){
 if(immediate){emit8(c,0xB9);u32(c,(uint32_t)immediate);}
 else{emit8(c,0x89);emit8(c,0xC1);} /* mov ecx,eax */
 call_import(c,F_EXIT);
 emit8(c,0xCC);
}
static void print_int(Compiler*c){
 /* Win64 ABI: entry prologue saves RBX,RDI,R12; stack has 48 bytes
    for aligned shadow space and the fifth WriteFile argument. */
 {const unsigned char b[]={0x48,0x8D,0x3D};seq(c,b,sizeof(b));}fix(c,F_END,0); /* lea rdi,outend */
 {const unsigned char b[]={
  0x48,0xFF,0xCF,0xC6,0x07,0x0A, /* newline */
  0x48,0x89,0xC3, /* mov rbx,rax */
  0x49,0x89,0xC3, /* mov r11,rax (sign); R12 reserved for GP27 hot local */
  0x48,0x85,0xDB,0x79,0x03,0x48,0xF7,0xDB, /* if signed negative, neg rbx */
  0x41,0xBA,0x0A,0x00,0x00,0x00 /* r10d=10 */
 };seq(c,b,sizeof(b));}
 size_t digit_loop=c->n;
 {const unsigned char b[]={
  0x48,0x89,0xD8, /* mov rax,rbx */
  0x31,0xD2, /* xor edx,edx */
  0x49,0xF7,0xF2, /* div r10 */
  0x80,0xC2,0x30, /* ASCII digit */
  0x48,0xFF,0xCF,0x88,0x17, /* dec rdi; mov [rdi],dl */
  0x48,0x89,0xC3,0x48,0x85,0xDB
 };seq(c,b,sizeof(b));}
 size_t repeat=jcc(c,0x85);rel(c,repeat,digit_loop);
 {const unsigned char tst[]={0x4D,0x85,0xDB};seq(c,tst,sizeof(tst));} /* test r11,r11 */
 size_t skip_minus=jcc(c,0x89);
 {const unsigned char minus[]={0x48,0xFF,0xCF,0xC6,0x07,0x2D};seq(c,minus,sizeof(minus));}
 rel(c,skip_minus,c->n);
 emit8(c,0xB9);u32(c,0xFFFFFFF5u); /* GetStdHandle(-11), stdout */
 call_import(c,F_STD);
 {const unsigned char args[]={0x48,0x89,0xC1,0x48,0x89,0xFA,0x4C,0x8D,0x05};seq(c,args,sizeof(args));}
 fix(c,F_END,0); /* r8=&end */
 {const unsigned char b[]={0x4C,0x2B,0xC7,0x4C,0x8D,0x0D};seq(c,b,sizeof(b));}
 fix(c,F_COUNT,0); /* r9=&written */
 {const unsigned char arg5[]={0x48,0xC7,0x44,0x24,0x20,0,0,0,0};seq(c,arg5,sizeof(arg5));}
 call_import(c,F_WRITE);
 {const unsigned char check[]={0x85,0xC0};seq(c,check,sizeof(check));}
 failure(c,0x84); /* WriteFile failed */
}

static void statement(Compiler*c);
static void body(Compiler*c){
 need(c,"{");
 while(!c->err&&!is(c,"}")&&c->tok.kind!=K_END)statement(c);
 need(c,"}");
}
static void statement(Compiler*c){
 if(c->err)return;
 if(is(c,"let")||is(c,"var")){
  int mutable_=is(c,"var");next(c);
  if(c->tok.kind!=K_ID){bad(c,"expected variable name");return;}
  char name[64];
  if(strlen(c->tok.word)>=sizeof(name)){bad(c,"variable name too long");return;}
  strcpy(name,c->tok.word);next(c);need(c,":");
  int type=T_BAD;
  if(take(c,"int"))type=T_INT;
  else if(take(c,"bool"))type=T_BOOL;
  else bad(c,"native subset supports int or bool");
  need(c,"=");
  if(lookup(c,name)>=0||c->nvars>=N_VARS){bad(c,"duplicate variable or too many variables");return;}
  int index=c->nvars;
  int got=expr(c);need(c,";");
  if(got!=type){bad(c,"variable initializer type mismatch");return;}
  c->vars[index].type=type;c->vars[index].mutable_=mutable_;
  strcpy(c->vars[index].name,name);c->nvars++;
  store(c,index);return;
 }
 if(take(c,"while")){
  need(c,"(");size_t head=c->n;
  int t=expr(c);need(c,")");
  if(t!=T_BOOL){bad(c,"while condition needs bool");return;}
  {const unsigned char tst[]={0x48,0x85,0xC0};seq(c,tst,sizeof(tst));}
  size_t end=jcc(c,0x84); /* jz end */
  body(c);jmp(c,head);rel(c,end,c->n);return;
 }
 if(take(c,"if")){
  need(c,"(");int t=expr(c);need(c,")");
  if(t!=T_BOOL){bad(c,"if condition needs bool");return;}
  {const unsigned char tst[]={0x48,0x85,0xC0};seq(c,tst,sizeof(tst));}
  size_t otherwise=jcc(c,0x84);
  body(c);
  if(take(c,"else")){
   emit8(c,0xE9);size_t end=c->n;u32(c,0);
   rel(c,otherwise,c->n);
   body(c);
   rel(c,end,c->n);
  }else rel(c,otherwise,c->n);
  return;
 }
 if(take(c,"print")){
  need(c,"(");int t=expr(c);need(c,")");need(c,";");
  if(t!=T_INT){bad(c,"native print accepts int only");return;}
  print_int(c);return;
 }
 if(take(c,"return")){
  int t=expr(c);need(c,";");
  if(t!=T_INT){bad(c,"functions return int in GP25 subset");return;}
  c->returned=1;
  if(c->in_main)exit_process(c,0);
  else{
   /* restore caller's stack and Windows nonvolatile registers; return RAX */
   const unsigned char first[]={0x48,0x89,0xEC,0x5D}; /* rsp=rbp; pop rbp */
   seq(c,first,sizeof(first));
   if(c->hot_b>=0){emit8(c,0x41);emit8(c,0x5F);} /* pop r15 */
   {const unsigned char rest[]={0x41,0x5C,0x5F,0x5B,0xC3};seq(c,rest,sizeof(rest));}
  }
  return;
 }
 if(c->tok.kind==K_ID){
  int v=lookup(c,c->tok.word);
  if(v<0){bad(c,"unknown assignment target");return;}
  if(!c->vars[v].mutable_){bad(c,"cannot reassign let");return;}
  next(c);need(c,"=");int t=expr(c);need(c,";");
  if(t!=c->vars[v].type){bad(c,"assignment type mismatch");return;}
  store(c,v);return;
 }
 bad(c,"native subset cannot compile statement");
}

static size_t data_name(unsigned char*data,size_t*used,const char*text,int hint){
 size_t at=*used;
 size_t count=strlen(text)+1u+(hint?2u:0u);
 if(*used+count+2>N_DATA)return N_DATA;
 if(hint){data[(*used)++]=0;data[(*used)++]=0;}
 memcpy(data+*used,text,strlen(text)+1u);*used+=strlen(text)+1u;
 if(*used&1u)data[(*used)++]=0;
 return at;
}
#ifdef N3IR43_FEATURE
/* Fronte C: IR79 (auto-GC + combined ASLR/unwind) now includes the
 * IR80 strict UTF-8 -> UTF-16 WinAPI-W file paths; IR80 remains the
 * experimental profile that still rejects system/network/agent. */
static int n88_unicode_mode(void){
 return n3ir80_unicode_active||
        (n3ir59_auto_gc_active&&n3ir76_combined_active);
}
#endif
static int image_pe(Compiler*c,const char*destination){
#ifdef N3IR43_FEATURE
 /* The expanded emitter capacity is exclusively for --ir43-native-tagged.
  * Preserve the historical GP36 numeric/text compiler's 32768-byte cap
  * in unified mode, and fail before opening any user destination. */
 if(!n3ir43_active && c->n>32768u){
  bad(c,"historical direct PE64 code exceeds 32KiB");
  return 0;
 }
#endif
 unsigned char*data=c->data; /* zeroed by Compiler calloc; image_pe runs once per compile */
 size_t used=0;
#ifdef N3IR43_FEATURE
 const int ws_imports=(n3ir43_active&&
   (c->m10_imports&N83_IMPORT_NETWORK))?17:0;
#else
 const int ws_imports=0;
#endif
 const size_t descriptor_bytes=ws_imports?60u:40u;
 size_t descriptor=used;used+=descriptor_bytes; /* descriptors + null */
 int imports=3;
#ifdef N3IR34_FEATURE
 if(c->state_io_enabled)imports=9;
#endif
#ifdef N3IR36_FEATURE
 if(n3ir36_active&&c->text_enabled)imports=11;
#endif
#ifdef N3IR43_FEATURE
 if(n3ir43_active&&c->text_enabled){
  imports=12+
   (c->file_try_enabled!=0)+(c->process_env_enabled!=0)+
   (c->process_args_enabled!=0)+(c->native_lock_enabled!=0)+
   2*(c->native_atomic_enabled!=0)+4*(n88_unicode_mode()!=0)+
   3*(c->pack_enabled!=0)+11*(c->thread_enabled!=0);
  /* M9: Find* is 3 functions, QPC 2, process spawn 6. */
  if(c->m9_imports&N82_IMPORT_MKDIR)imports++;
  if(c->m9_imports&N82_IMPORT_RMDIR)imports++;
  if(c->m9_imports&N82_IMPORT_FIND)imports+=3;
  if(c->m9_imports&N82_IMPORT_ATTRS)imports++;
  if(c->m9_imports&N82_IMPORT_SET_ENV)imports++;
  if(c->m9_imports&N82_IMPORT_CWD)imports++;
  if(c->m9_imports&N82_IMPORT_TIME)imports++;
  if(c->m9_imports&N82_IMPORT_QPC)imports+=2;
  if(c->m9_imports&N82_IMPORT_PROCESS)imports+=7;
 }
#endif
 size_t ilt=used;used+=(size_t)(imports+1)*8u;
 size_t ws_ilt=used;if(ws_imports)used+=(size_t)(ws_imports+1)*8u;
 size_t iat=used;used+=(size_t)(imports+1)*8u;
 size_t ws_iat=used;if(ws_imports)used+=(size_t)(ws_imports+1)*8u;
 size_t dll=data_name(data,&used,"KERNEL32.dll",0);
 size_t ws_dll=ws_imports?data_name(data,&used,"WS2_32.dll",0):0;
 static const char*const ws_names[17]={
  "WSAStartup","getaddrinfo","freeaddrinfo","socket","connect","send",
  "recv","closesocket","setsockopt","getsockopt","ioctlsocket",
  "select","WSAGetLastError","bind","listen","accept","getsockname"};
 const char*names[64]={"GetStdHandle","WriteFile","ExitProcess",
  "CreateFileA","ReadFile","CloseHandle","MoveFileExA","DeleteFileA",
  "GetFileSize","GetProcessHeap","HeapAlloc","HeapFree"};
 int last_error_index=-1,envvar_index=-1,cmdline_index=-1;
 int sleep_index=-1,flush_index=-1,pid_index=-1,utf8_index=-1;
 int createw_index=-1,movew_index=-1,deletew_index=-1;
 int loadlib_index=-1,getproc_index=-1,getsysdir_index=-1;
#ifdef N3IR43_FEATURE
 int thread_index[F90_LAST-F90_CREATE_THREAD];
 for(int i=0;i<F90_LAST-F90_CREATE_THREAD;i++)thread_index[i]=-1;
#endif
 int m9_index[F82_LAST-F82_MKDIR];
 for(int i=0;i<F82_LAST-F82_MKDIR;i++)m9_index[i]=-1;
#ifdef N3IR43_FEATURE
 if(n3ir43_active&&c->text_enabled){
  int idx=12;
  if(c->file_try_enabled){last_error_index=idx;names[idx++]="GetLastError";}
  if(c->process_env_enabled){envvar_index=idx;names[idx++]="GetEnvironmentVariableA";}
  if(c->process_args_enabled){cmdline_index=idx;names[idx++]="GetCommandLineA";}
  if(c->native_lock_enabled){sleep_index=idx;names[idx++]="Sleep";}
  if(c->native_atomic_enabled){
   flush_index=idx;names[idx++]="FlushFileBuffers";
   pid_index=idx;names[idx++]="GetCurrentProcessId";
  }
  if(n88_unicode_mode()){
   /* Fronte C: W variants are ADDITIONAL imports. The A imports
    * stay for the M9 system surface (declared ANSI divergence)
    * and the agent audit file; renaming them would feed ANSI
    * buffers to W APIs there. */
   createw_index=idx;names[idx++]="CreateFileW";
   movew_index=idx;names[idx++]="MoveFileExW";
   deletew_index=idx;names[idx++]="DeleteFileW";
   utf8_index=idx;names[idx++]="MultiByteToWideChar";
  }
  if(c->pack_enabled){
   loadlib_index=idx;names[idx++]="LoadLibraryExA";
   getproc_index=idx;names[idx++]="GetProcAddress";
   getsysdir_index=idx;names[idx++]="GetSystemDirectoryA";
  }
  if(c->thread_enabled){
   static const char*const thread_names[11]={
    "CreateThread","WaitForSingleObject","GetCurrentThreadId",
    "AcquireSRWLockExclusive","ReleaseSRWLockExclusive",
    "SleepConditionVariableSRW","WakeAllConditionVariable",
    "GetTickCount64","TlsAlloc","TlsGetValue","TlsSetValue"};
   for(int i=0;i<11;i++){
    thread_index[i]=idx;names[idx++]=thread_names[i];
   }
  }
  if(c->m9_imports&N82_IMPORT_MKDIR){
   m9_index[F82_MKDIR-F82_MKDIR]=idx;names[idx++]="CreateDirectoryA";}
  if(c->m9_imports&N82_IMPORT_RMDIR){
   m9_index[F82_RMDIR-F82_MKDIR]=idx;names[idx++]="RemoveDirectoryA";}
  if(c->m9_imports&N82_IMPORT_FIND){
   m9_index[F82_FIND_FIRST-F82_MKDIR]=idx;names[idx++]="FindFirstFileA";
   m9_index[F82_FIND_NEXT-F82_MKDIR]=idx;names[idx++]="FindNextFileA";
   m9_index[F82_FIND_CLOSE-F82_MKDIR]=idx;names[idx++]="FindClose";}
  if(c->m9_imports&N82_IMPORT_ATTRS){
   m9_index[F82_GET_ATTRS-F82_MKDIR]=idx;
   names[idx++]="GetFileAttributesExA";}
  if(c->m9_imports&N82_IMPORT_SET_ENV){
   m9_index[F82_SET_ENV-F82_MKDIR]=idx;
   names[idx++]="SetEnvironmentVariableA";}
  if(c->m9_imports&N82_IMPORT_CWD){
   m9_index[F82_GET_CWD-F82_MKDIR]=idx;
   names[idx++]="GetCurrentDirectoryA";}
  if(c->m9_imports&N82_IMPORT_TIME){
   m9_index[F82_SYSTEM_TIME-F82_MKDIR]=idx;
   names[idx++]="GetSystemTimeAsFileTime";}
  if(c->m9_imports&N82_IMPORT_QPC){
   m9_index[F82_QPC-F82_MKDIR]=idx;names[idx++]="QueryPerformanceCounter";
   m9_index[F82_QPF-F82_MKDIR]=idx;
   names[idx++]="QueryPerformanceFrequency";}
  if(c->m9_imports&N82_IMPORT_PROCESS){
   m9_index[F82_CREATE_PIPE-F82_MKDIR]=idx;names[idx++]="CreatePipe";
   m9_index[F82_SET_HANDLE_INFO-F82_MKDIR]=idx;
   names[idx++]="SetHandleInformation";
   m9_index[F82_CREATE_PROCESS-F82_MKDIR]=idx;names[idx++]="CreateProcessA";
   m9_index[F82_WAIT-F82_MKDIR]=idx;names[idx++]="WaitForSingleObject";
   m9_index[F82_EXIT_CODE-F82_MKDIR]=idx;
   names[idx++]="GetExitCodeProcess";
   m9_index[F82_TERMINATE-F82_MKDIR]=idx;names[idx++]="TerminateProcess";
   m9_index[F82_PEEK_PIPE-F82_MKDIR]=idx;names[idx++]="PeekNamedPipe";}
  if(idx!=imports){bad(c,"native optional IAT mismatch");return 0;}
 }
#endif
 size_t hints[64];
 for(int i=0;i<imports;i++)hints[i]=data_name(data,&used,names[i],1);
 size_t ws_hints[17];
 for(int i=0;i<ws_imports;i++)
  ws_hints[i]=data_name(data,&used,ws_names[i],1);
 used=align_to((uint32_t)used,8);
 size_t written=used;used+=8;
 size_t endbuf=used+48;used+=48;
#ifdef N3IR34_FEATURE
 size_t state_path=0,state_temp=0,state_value=0,state_count=0;
 if(c->state_io_enabled){
  used=align_to((uint32_t)used,8);
  state_path=used;
  const size_t n=strlen(c->state_path)+1;
  memcpy(data+used,c->state_path,n);used+=n;
  state_temp=used;
  memcpy(data+used,c->state_path,n-1);used+=n-1;
  memcpy(data+used,".tmp",5);used+=5;
  used=align_to((uint32_t)used,8);
  state_value=used;used+=8;
  state_count=used;used+=8;
 }
#endif
#ifdef N3IR35_FEATURE
 size_t text_file_at[N35_TEXT_FILES]={0},text_tmp_at[N35_TEXT_FILES]={0};
 size_t text_literal_at[N35_TEXT_LITERALS]={0};
 size_t text_buffer_at[N35_TEXT_BUFFERS]={0};
 size_t text_newline=0;
#ifdef N3IR36_FEATURE
 size_t heap_budget_at=0;
#endif
#ifdef N3IR43_FEATURE
 size_t n43_head_at=0,n43_stack_top_at=0,n59_auto_threshold_at=0;
 size_t n85_state_at=0,n88_state_at=0,n90_state_at=0;
 size_t n70_lock_handle_at=0,n82_scratch_at=0,n83_scratch_at=0;
#endif
 if(c->text_enabled){
  for(int j=0;j<c->text_files;j++){
   size_t len=strlen(c->text_file[j]);
   if(used+len+1+len+5>=N_DATA){bad(c,"GP35 paths exceed image data");return 0;}
   text_file_at[j]=used;
   memcpy(data+used,c->text_file[j],len+1);used+=len+1;
   text_tmp_at[j]=used;
   memcpy(data+used,c->text_file[j],len);used+=len;
   memcpy(data+used,".tmp",5);used+=5;
  }
  used=align_to((uint32_t)used,8);
  for(int j=0;j<c->text_literals;j++){
   const size_t len=c->text_literal[j].len;
   if(used+8+len+1>N_DATA){bad(c,"GP35 string literal exceeds data");return 0;}
   text_literal_at[j]=used;
   put64(data,used,(uint64_t)len);used+=8;
   memcpy(data+used,c->text_literal[j].bytes,len);used+=len;
   data[used++]=0;
   used=align_to((uint32_t)used,8);
  }
  for(int j=0;j<c->text_buffers;j++){
#ifdef N3IR36_FEATURE
   if(n3ir36_active)break; /* dynamic GP36 values do not reserve global slots */
#endif
   if(used+8+N35_TEXT_CAPACITY>N_DATA){bad(c,"GP35 text buffers exceed data");return 0;}
   text_buffer_at[j]=used;
   used+=8+N35_TEXT_CAPACITY;
   used=align_to((uint32_t)used,8);
  }
  if(used+1>N_DATA){bad(c,"GP35 newline exceeds data");return 0;}
  text_newline=used;data[used++]='\n';
#ifdef N3IR36_FEATURE
  if(n3ir36_active){used=align_to((uint32_t)used,8);heap_budget_at=used;used+=8;}
#endif
#ifdef N3IR43_FEATURE
  if(n3ir43_active){
   used=align_to((uint32_t)used,8);
   n43_head_at=used;used+=8;
   n43_stack_top_at=used;used+=8;
   if(c->native_lock_enabled){
    n70_lock_handle_at=used;used+=8; /* 0 means not yet acquired */
   }
   if(c->m9_imports&N82_IMPORT_FIND){
    /* list_dir pattern + WIN32_FIND_DATAA scratch (single-threaded,
     * builtin is not reentrant: no user code runs inside it). */
    used=align_to((uint32_t)used,8);
    n82_scratch_at=used;used+=1024;
   }
   if(c->m10_imports&N83_IMPORT_NETWORK){
    /* M10 handle table + WSAStartup flag + WSADATA scratch. */
    used=align_to((uint32_t)used,8);
    n83_scratch_at=used;used+=1024;
   }
   if(c->pack_enabled){
    used=align_to((uint32_t)used,8);
    if(used+N88_STATE_BYTES>N_DATA){
     bad(c,"pack state exceeds image data");return 0;}
    n88_state_at=used;used+=N88_STATE_BYTES;
   }
   if(c->thread_enabled){
    used=align_to((uint32_t)used,8);
    if(used+N90_STATE_BYTES>N_DATA){
     bad(c,"thread state exceeds image data");return 0;}
    n90_state_at=used;used+=N90_STATE_BYTES;
   }
   if(n3ir59_auto_gc_active){
    /* N3TIR59 opt-in only: next safe-label collection trigger. */
    n59_auto_threshold_at=used;
    put64(data,used,1024u*1024u);used+=8;
   }
   if(c->agent_enabled){
    /* SUPERARE2 blocco 4: agent state block, zeroed counters plus
     * the static tables the runtime thunks read. The audit handle
     * and deadline stay zero until the init thunk runs at main. */
    used=align_to((uint32_t)used,8);
    if(used+N85_STATE_BYTES>N_DATA){
     bad(c,"agent state exceeds image data");return 0;}
    n85_state_at=used;
    unsigned char*st=data+used;
    for(int i=0;i<4;i++){
     char*msg=(char*)st+N85_OFF_MSG+i*N85_MSG_SLOT;
     snprintf(msg,N85_MSG_SLOT,
      "[NOD3 runtime] budget_exceeded:%s repair:{\"action\":"
      "\"raise_budget\",\"budget\":\"%s\"}\n",
      n85_budget_names[i],n85_budget_names[i]);
    }
    snprintf((char*)st+N85_OFF_MSG+4*N85_MSG_SLOT,N85_MSG_SLOT,
     "[NOD3 runtime] recursion depth exceeded\n");
    for(int i=0;i<16;i++){
     const char*frag=n85_fragments[i];
     memcpy(st+N85_OFF_FRAG+i*N85_FRAG_SLOT,frag,strlen(frag)+1);
    }
    for(int i=0;i<c->agent_fn_count&&i<N85_FN_NAME_COUNT;i++)
     memcpy(st+N85_OFF_FN_NAMES+i*N85_FN_NAME_SLOT,
            c->agent_fn_names[i],strlen(c->agent_fn_names[i])+1);
    for(int i=0;n85_effect_names[i];i++)
     memcpy(st+N85_OFF_OP_NAMES+i*N85_OP_NAME_SLOT,
            n85_effect_names[i],strlen(n85_effect_names[i])+1);
    for(int i=0;i<c->agent_nhosts;i++)
     memcpy(st+N85_OFF_HOSTS+i*N85_HOST_SLOT,
            c->agent_hosts[i],strlen(c->agent_hosts[i])+1);
    for(int i=0;i<c->agent_fn_count&&i<N85_FN_NAME_COUNT;i++){
     put64(data,used+N85_OFF_FN_FILEIDX+(size_t)i*8,
           (uint64_t)(int64_t)c->agent_fn_fileidx[i]);
     put64(data,used+N85_OFF_FN_DEFLINE+(size_t)i*8,
           (uint64_t)(int64_t)c->agent_fn_defline[i]);
    }
    for(int i=0;i<c->agent_nfiles;i++)
     memcpy(st+N85_OFF_FILES+i*N85_FILE_SLOT,
            c->agent_files[i],strlen(c->agent_files[i])+1);
    used+=N85_STATE_BYTES;
   }
  }
#endif
 }
#endif
 /* GP25 never allocates user locals in image-global .data.
    Every function has its own stack frame, including main(). */
 if(used>N_DATA){bad(c,"import/data section too large");return 0;}
 const uint32_t code_rva=0x1000u;
 const uint32_t data_rva=align_to(code_rva+(uint32_t)c->n,0x1000u);
#ifdef N3IR43_FEATURE
 const int aslr=n3ir74_aslr_active&&n3ir43_active;
#else
 const int aslr=0;
#endif
 /* The current emitted PE64 addresses code/data only with RIP-relative
  * displacements. The experimental reloc table therefore contains just
  * IMAGE_REL_BASED_ABSOLUTE padding. It is not a blanket guarantee that
  * future code generators cannot introduce absolute VAs; rebase tests
  * are mandatory before enabling this mode by default.
  */
 const uint32_t reloc_rva=aslr?
   align_to(data_rva+(uint32_t)used,0x1000u):0u;
#ifdef N3IR43_FEATURE
 const int unwind=n3ir75_unwind_active&&n3ir43_active;
#else
 const int unwind=0;
#endif
 int n75_gc_slot=-1;
#ifdef N3IR43_FEATURE
 const uint32_t n77_count=(unwind&&c->n77_formatter_active)?N77_PDATA_COUNT:0u;
#else
 const uint32_t n77_count=0u;
#endif
 const uint32_t n75_total=(uint32_t)c->n75_count+n77_count;
 if(unwind){
  if(c->n75_count<1||c->n75_count>N75_MAX_FRAMES||
     n75_total>N75_MAX_ENTRIES){
   bad(c,"IR78 unwind exceeds bounded metadata record budget");
   return 0;
  }
  for(int f=0;f<c->n75_count;f++){
   const uint32_t frame=c->n75_frame[f];
   if(frame==N75_GC_FRAME){
    if(n75_gc_slot>=0){bad(c,"duplicate GC unwind frame");return 0;}
    n75_gc_slot=f;
   }else if(frame!=N88_BLOB_FRAME&&
            ((frame!=0u&&frame!=2304u&&
             /* maturita2 B: 560 = align(64 locals*8+48,16), the
              * split-allocation prologue ceiling. */
             (frame<48||frame>560))||
            (frame&15u)!=0u)){
    bad(c,"IR75 invalid canonical frame metadata");return 0;
   }
   if(c->n75_end[f]<=c->n75_begin[f]){
    bad(c,"IR75 invalid machine code interval");return 0;
   }
  }
 }
 /* maturita2 B: generic records are 20 bytes, except the GC
  * record and split-allocation large frames (frame>240, not the
  * 2304 graph thunk) which need 10 unwind slots = 24 bytes. */
 uint32_t n75_generic_xdata_size=0;
 for(int f=0;f<c->n75_count;f++){
  const uint32_t frame=c->n75_frame[f];
  n75_generic_xdata_size+=
   (frame==N75_GC_FRAME||(frame>240u&&frame!=2304u))?24u:20u;
 }
#ifdef N3IR43_FEATURE
 const uint32_t n77_xdata_size=n77_count?N77_XDATA_SIZE:0u;
#else
 const uint32_t n77_xdata_size=0u;
#endif
 const uint32_t n75_xdata_size=unwind?
    (n75_generic_xdata_size+n77_xdata_size):0u;
 if(unwind&&(n75_xdata_size>65536u||12u*n75_total>65536u)){
  bad(c,"IR78 unwind exceeds 64KiB metadata-section budget");return 0;
 }
 const uint32_t pdata_rva=unwind?
   align_to(aslr?reloc_rva+12u:data_rva+(uint32_t)used,0x1000u):0u;
 const uint32_t xdata_rva=unwind?
   align_to(pdata_rva+12u*n75_total,0x1000u):0u;
 put32(data,descriptor,data_rva+(uint32_t)ilt);
 put32(data,descriptor+12,data_rva+(uint32_t)dll);
 put32(data,descriptor+16,data_rva+(uint32_t)iat);
 for(int i=0;i<imports;i++){
  put64(data,ilt+(size_t)i*8u,data_rva+(uint32_t)hints[i]);
  put64(data,iat+(size_t)i*8u,data_rva+(uint32_t)hints[i]);
 }
 if(ws_imports){
  put32(data,descriptor+20,data_rva+(uint32_t)ws_ilt);
  put32(data,descriptor+20+12,data_rva+(uint32_t)ws_dll);
  put32(data,descriptor+20+16,data_rva+(uint32_t)ws_iat);
  for(int i=0;i<ws_imports;i++){
   put64(data,ws_ilt+(size_t)i*8u,data_rva+(uint32_t)ws_hints[i]);
   put64(data,ws_iat+(size_t)i*8u,data_rva+(uint32_t)ws_hints[i]);
  }
 }
 for(int i=0;i<c->nfix;i++){
  Fix f=c->fix[i];size_t off;
  if(f.kind==F_VAR){bad(c,"global variable relocation forbidden in GP25");return 0;}
  else if(f.kind==F_STD)off=iat;
  else if(f.kind==F_WRITE)off=iat+8;
  else if(f.kind==F_EXIT)off=iat+16;
#ifdef N3IR34_FEATURE
  else if(c->state_io_enabled&&f.kind==F34_CREATE)off=iat+24;
  else if(c->state_io_enabled&&f.kind==F34_READ)off=iat+32;
  else if(c->state_io_enabled&&f.kind==F34_CLOSE)off=iat+40;
  else if(c->state_io_enabled&&f.kind==F34_MOVE)off=iat+48;
  else if(c->state_io_enabled&&f.kind==F34_DELETE)off=iat+56;
  else if(c->state_io_enabled&&f.kind==F34_SIZE)off=iat+64;
  else if(c->state_io_enabled&&f.kind==F34_PATH)off=state_path;
  else if(c->state_io_enabled&&f.kind==F34_TEMP)off=state_temp;
  else if(c->state_io_enabled&&f.kind==F34_VALUE)off=state_value;
  else if(c->state_io_enabled&&f.kind==F34_COUNT)off=state_count;
#endif
#ifdef N3IR35_FEATURE
  else if(c->text_enabled&&f.kind>=F35_FILE_BASE&&f.kind<F35_FILE_BASE+c->text_files)
   off=text_file_at[f.kind-F35_FILE_BASE];
  else if(c->text_enabled&&f.kind>=F35_TEMP_BASE&&f.kind<F35_TEMP_BASE+c->text_files)
   off=text_tmp_at[f.kind-F35_TEMP_BASE];
  else if(c->text_enabled&&f.kind>=F35_LITERAL_BASE&&f.kind<F35_LITERAL_BASE+c->text_literals)
   off=text_literal_at[f.kind-F35_LITERAL_BASE];
  else if(c->text_enabled&&f.kind>=F35_BUFFER_BASE&&f.kind<F35_BUFFER_BASE+c->text_buffers)
   off=text_buffer_at[f.kind-F35_BUFFER_BASE];
  else if(c->text_enabled&&f.kind==F35_NEWLINE)off=text_newline;
#endif
#ifdef N3IR36_FEATURE
  else if(n3ir36_active&&c->text_enabled&&f.kind==F36_GETHEAP)off=iat+72;
  else if(n3ir36_active&&c->text_enabled&&f.kind==F36_ALLOC)off=iat+80;
  else if(n3ir36_active&&c->text_enabled&&f.kind==F36_USED)off=heap_budget_at;
#endif
#ifdef N3IR43_FEATURE
  else if(n3ir43_active&&c->text_enabled&&f.kind==F43_FREE)off=iat+88;
  else if(n3ir43_active&&c->file_try_enabled&&f.kind==F65_LASTERROR)
   off=iat+(size_t)last_error_index*8u;
  else if(n3ir43_active&&c->process_env_enabled&&f.kind==F68_ENVVAR)
   off=iat+(size_t)envvar_index*8u;
  else if(n3ir43_active&&c->process_args_enabled&&f.kind==F69_CMDLINE)
   off=iat+(size_t)cmdline_index*8u;
  else if(n3ir43_active&&c->native_lock_enabled&&f.kind==F70_SLEEP)
   off=iat+(size_t)sleep_index*8u;
  else if(n3ir43_active&&c->native_atomic_enabled&&f.kind==F70_FLUSH)
   off=iat+(size_t)flush_index*8u;
  else if(n3ir43_active&&c->native_atomic_enabled&&f.kind==F70_PID)
   off=iat+(size_t)pid_index*8u;
  else if(n3ir43_active&&c->native_lock_enabled&&f.kind==F70_LOCKHANDLE)
   off=n70_lock_handle_at;
  else if(n88_unicode_mode()&&f.kind==F80_UTF8)
   off=iat+(size_t)utf8_index*8u;
  else if(n88_unicode_mode()&&f.kind==F88_CREATEW)
   off=iat+(size_t)createw_index*8u;
  else if(n88_unicode_mode()&&f.kind==F88_MOVEW)
   off=iat+(size_t)movew_index*8u;
  else if(n88_unicode_mode()&&f.kind==F88_DELETEW)
   off=iat+(size_t)deletew_index*8u;
  else if(c->pack_enabled&&f.kind==F88_LOADLIB)
   off=iat+(size_t)loadlib_index*8u;
  else if(c->pack_enabled&&f.kind==F88_GETPROC)
   off=iat+(size_t)getproc_index*8u;
  else if(c->pack_enabled&&f.kind==F88_GETSYSDIR)
   off=iat+(size_t)getsysdir_index*8u;
  else if(c->pack_enabled&&f.kind==F88_STATE)
   off=n88_state_at;
  else if(c->thread_enabled&&f.kind==F90_STATE)
   off=n90_state_at;
  else if(c->thread_enabled&&f.kind>=F90_CREATE_THREAD&&
          f.kind<F90_LAST&&thread_index[f.kind-F90_CREATE_THREAD]>=0)
   off=iat+(size_t)thread_index[f.kind-F90_CREATE_THREAD]*8u;
  else if(n3ir43_active&&f.kind==F82_SCRATCH&&
          (c->m9_imports&N82_IMPORT_FIND))
   off=n82_scratch_at;
  else if(n3ir43_active&&f.kind>=F82_MKDIR&&f.kind<F82_LAST&&
          m9_index[f.kind-F82_MKDIR]>=0)
   off=iat+(size_t)m9_index[f.kind-F82_MKDIR]*8u;
  else if(n3ir43_active&&ws_imports&&f.kind==F83_SCRATCH)
   off=n83_scratch_at;
  else if(n3ir43_active&&ws_imports&&f.kind>=F83_WSA_STARTUP&&
          f.kind<F83_SCRATCH)
   off=ws_iat+(size_t)(f.kind-F83_WSA_STARTUP)*8u;
  else if(n3ir43_active&&c->text_enabled&&f.kind==F43_HEAD)off=n43_head_at;
  else if(n3ir43_active&&c->text_enabled&&f.kind==F43_STACK_TOP)off=n43_stack_top_at;
  else if(n3ir59_auto_gc_active&&c->text_enabled&&f.kind==F59_AUTO_THRESHOLD)
   off=n59_auto_threshold_at;
  else if(c->agent_enabled&&f.kind==F85_STATE)
   off=n85_state_at;
#endif
  else if(f.kind==F_END)off=endbuf;
  else if(f.kind==F_COUNT)off=written;
  else{bad(c,"unknown relocation kind");return 0;}
  /* f.index carries the scratch offset for F82/F83_SCRATCH fixups
   * (lea reg,[rip+scratch+off]); all other fixups use index 0. */
  int64_t d=(int64_t)data_rva+(int64_t)off+(int64_t)f.index-(int64_t)code_rva-(int64_t)f.at-4;
  if(d>INT32_MAX||d<INT32_MIN||f.at+4>c->n){bad(c,"invalid RIP-relative relocation");return 0;}
  put32(c->code,f.at,(uint32_t)(int32_t)d);
 }
 uint32_t rawcode=align_to((uint32_t)c->n,512);
 uint32_t rawdata=align_to((uint32_t)used,512);
 const uint32_t rawreloc=aslr?512u:0u;
 const uint32_t rawpdata=unwind?align_to(12u*n75_total,512u):0u;
 const uint32_t rawxdata=unwind?align_to(n75_xdata_size,512u):0u;
 /* Four IR75 or five IR76 section headers fit a 1024-byte PE header.
  * Historical two/three section IR43/IR74 still use 512 bytes. */
 const uint32_t hdr=unwind?1024u:512u;
 const uint32_t full=hdr+rawcode+rawdata+rawreloc+rawpdata+rawxdata;
 unsigned char*pe=(unsigned char*)calloc(full,1);
 if(!pe){bad(c,"cannot allocate PE image");return 0;}
 pe[0]='M';pe[1]='Z';put32(pe,0x3c,0x80);
 size_t coff=0x84;pe[0x80]='P';pe[0x81]='E';
 pe[coff]=0x64;pe[coff+1]=0x86; /* AMD64 */
 pe[coff+2]=(unsigned char)(unwind?(aslr?5:4):aslr?3:2); /* optional sections */
 pe[coff+16]=0xf0; /* PE32+ optional header length */
 pe[coff+18]=0x22; /* executable; large address aware */
 size_t o=coff+20;
 pe[o]=0x0b;pe[o+1]=0x02; /* PE32+ */
 pe[o+2]=14; /* linker major */
 put32(pe,o+4,rawcode);
 put32(pe,o+8,rawdata);
 put32(pe,o+16,code_rva+(uint32_t)c->entry); /* main() entry, possibly after helper functions */
 put32(pe,o+20,code_rva); /* code base */
 put64(pe,o+24,0x140000000ULL); /* preferred base; IR74 may load elsewhere */
 put32(pe,o+32,0x1000);put32(pe,o+36,512);
 pe[o+40]=6;pe[o+44]=1; /* OS 6.0, image 1.0 */
 pe[o+48]=6;pe[o+52]=1; /* subsystem 6.0, Win32 version 1 */
 put32(pe,o+56,unwind?align_to(xdata_rva+n75_xdata_size,0x1000u):
       aslr?align_to(reloc_rva+12u,0x1000u):
       align_to(data_rva+(uint32_t)used,0x1000u));
 put32(pe,o+60,hdr);
 pe[o+68]=3; /* console subsystem */
 pe[o+71]=1; /* NX compatible */
 if(aslr)pe[o+70]=0x60; /* HIGH_ENTROPY_VA | DYNAMIC_BASE, opt-in only */
 put64(pe,o+72,0x100000);put64(pe,o+80,0x1000); /* stack */
 put64(pe,o+88,0x100000);put64(pe,o+96,0x1000); /* heap */
 put32(pe,o+108,16); /* number of RVA directories */
 put32(pe,o+112+8,data_rva+(uint32_t)descriptor); /* imports */
 put32(pe,o+112+8+4,(uint32_t)descriptor_bytes);
 put32(pe,o+112+12*8,data_rva+(uint32_t)iat); /* IAT */
 put32(pe,o+112+12*8+4,(uint32_t)(imports+1+ws_imports+(ws_imports?1:0))*8u);
 if(aslr){
  put32(pe,o+112+5*8,reloc_rva); /* base relocation directory */
  put32(pe,o+112+5*8+4,12u);
 }
 if(unwind){
  put32(pe,o+112+3*8,pdata_rva); /* exception runtime function table */
  put32(pe,o+112+3*8+4,12u*n75_total);
 }
 size_t sec=o+240;
 memcpy(pe+sec,".text",5);
 put32(pe,sec+8,(uint32_t)c->n);
 put32(pe,sec+12,code_rva);
 put32(pe,sec+16,rawcode);
 put32(pe,sec+20,hdr);
 put32(pe,sec+36,0x60000020u); /* readable executable code */
 sec+=40;
 memcpy(pe+sec,".data",5);
 put32(pe,sec+8,(uint32_t)used);
 put32(pe,sec+12,data_rva);
 put32(pe,sec+16,rawdata);
 put32(pe,sec+20,hdr+rawcode);
 put32(pe,sec+36,0xC0000040u); /* readable writable initialized data */
 if(aslr){
  sec+=40;
  memcpy(pe+sec,".reloc",6);
  put32(pe,sec+8,12u);put32(pe,sec+12,reloc_rva);
  put32(pe,sec+16,rawreloc);put32(pe,sec+20,hdr+rawcode+rawdata);
  put32(pe,sec+36,0x42000040u); /* read-only discardable .reloc */
  const size_t at=hdr+rawcode+rawdata;
  put32(pe,at,code_rva);put32(pe,at+4,12u);
 }
 if(unwind){
  const size_t pdata_offset=hdr+rawcode+rawdata+rawreloc;
  const size_t xdata_offset=pdata_offset+rawpdata;
  sec+=40;
  memcpy(pe+sec,".pdata",6);
  put32(pe,sec+8,12u*n75_total);put32(pe,sec+12,pdata_rva);
  put32(pe,sec+16,rawpdata);put32(pe,sec+20,(uint32_t)pdata_offset);
  put32(pe,sec+36,0x40000040u); /* read-only initialized pdata */
  sec+=40;
  memcpy(pe+sec,".xdata",6);
  put32(pe,sec+8,n75_xdata_size);put32(pe,sec+12,xdata_rva);
  put32(pe,sec+16,rawxdata);put32(pe,sec+20,(uint32_t)xdata_offset);
  put32(pe,sec+36,0x40000040u);
  /* Each native function/helper has its own RUNTIME_FUNCTION and
   * UNWIND_INFO. PE section raw lengths grow with actual records;
   * up to 512 bytes still emits the exact historical IR75/IR76 layout.
   */
  size_t n75_xcursor=0;
  for(int f=0;f<c->n75_count;f++){
   const size_t pd=pdata_offset+(size_t)f*12u;
   const uint32_t frame=c->n75_frame[f];
   const size_t xoffset=n75_xcursor;
   n75_xcursor+=(frame==N75_GC_FRAME||
                  (frame>240u&&frame!=2304u))?24u:20u;
   const size_t u=xdata_offset+xoffset;
   put32(pe,pd,code_rva+(uint32_t)c->n75_begin[f]);
   put32(pe,pd+4,code_rva+(uint32_t)c->n75_end[f]);
   put32(pe,pd+8,xdata_rva+(uint32_t)xoffset);
   /* Windows x64 UNWIND_INFO v1, canonical 22-byte prologue:
    * 5 PUSH_NONVOL, ALLOC_LARGE, SET_FPREG RBP with frame/16.
    */
   if(frame==N75_GC_FRAME||frame==N88_BLOB_FRAME){
    /* GC: push RBX,RDI,RSI,R12,R13,R14,R15,RBP (12 bytes);
     * mov rbp,rsp (3 bytes); the existing 16-byte scratch allocation
     * and transient stack realignment occur after the prologue.
     * The fixed RBP frame pointer lets the Windows unwinder restore
     * the original call frame regardless of subsequent RSP changes.
     * 9 unwind codes (8 pushes + SET_FPREG), padded to 10 slots.
     */
    /* CI47 audit: blob entries start with endbr64 (4 bytes)
     * before the same 8 pushes + mov rbp,rsp, so their prologue
     * is 19 bytes and every code offset shifts by 4 vs the GC. */
    const unsigned char po=(frame==N88_BLOB_FRAME)?4u:0u;
    pe[u]=1;pe[u+1]=(unsigned char)(15+po);pe[u+2]=9;pe[u+3]=5;
    pe[u+4]=(unsigned char)(15+po);pe[u+5]=0x03; /* SET_FPREG RBP */
    pe[u+6]=(unsigned char)(12+po);pe[u+7]=0x50; /* PUSH RBP */
    pe[u+8]=(unsigned char)(11+po);pe[u+9]=0xF0; /* PUSH R15 */
    pe[u+10]=(unsigned char)(9+po);pe[u+11]=0xE0; /* PUSH R14 */
    pe[u+12]=(unsigned char)(7+po);pe[u+13]=0xD0; /* PUSH R13 */
    pe[u+14]=(unsigned char)(5+po);pe[u+15]=0xC0; /* PUSH R12 */
    pe[u+16]=(unsigned char)(3+po);pe[u+17]=0x60; /* PUSH RSI */
    pe[u+18]=(unsigned char)(2+po);pe[u+19]=0x70; /* PUSH RDI */
    pe[u+20]=(unsigned char)(1+po);pe[u+21]=0x30; /* PUSH RBX */
    pe[u+22]=0;pe[u+23]=0; /* even-slot padding */
   }else if(frame==0u){
    /* N69 args parser, Windows x64 no stack allocation:
     * prologue saves RBX at [RSP+8] (end offset 5), RDI at
     * [RSP+16] (end offset 10). UNWIND_INFO v1 has 4 slots:
     * UWOP_SAVE_NONVOL RDI/offset16, then RBX/offset8.
     * These must not be modeled as PUSH_NONVOL operations.
     */
    pe[u]=1;pe[u+1]=10;pe[u+2]=4;pe[u+3]=0;
    pe[u+4]=10;pe[u+5]=0x74; /* save RDI */
    pe[u+6]=2;pe[u+7]=0; /* 16/8 */
    pe[u+8]=5;pe[u+9]=0x34; /* save RBX */
    pe[u+10]=1;pe[u+11]=0; /* 8/8 */
   }else if(frame==2304u){
    /* Graph thunk: PUSH RBX,RDI,R12,R13 (6 bytes), ALLOC_LARGE
     * 2304 bytes (7 bytes), MOV R13,RSP (3 bytes). FrameReg=R13
     * with offset zero. The 7 unwind slots are padded to 8.
     */
    pe[u]=1;pe[u+1]=16;pe[u+2]=7;pe[u+3]=13;
    pe[u+4]=16;pe[u+5]=0x03; /* SET_FPREG R13 */
    pe[u+6]=13;pe[u+7]=0x01; /* ALLOC_LARGE */
    pe[u+8]=0x20;pe[u+9]=0x01; /* 2304/8 */
    pe[u+10]=6;pe[u+11]=0xD0; /* R13 */
    pe[u+12]=4;pe[u+13]=0xC0; /* R12 */
    pe[u+14]=2;pe[u+15]=0x70; /* RDI */
    pe[u+16]=1;pe[u+17]=0x30; /* RBX */
   }else if(frame>240u){
    /* maturita2 B split allocation, 29-byte prologue: 5 pushes,
     * ALLOC_LARGE 240, SET_FPREG RBP offset 15 (240/16),
     * ALLOC_LARGE frame-240. Codes in reverse execution order,
     * 10 slots: alloc-rest(2) setfp alloc-240(2) 5 pushes. */
    pe[u]=1;pe[u+1]=29;pe[u+2]=10;
    pe[u+3]=(unsigned char)((15u<<4)|5u);
    pe[u+4]=29;pe[u+5]=0x01; /* ALLOC_LARGE frame-240 */
    pe[u+6]=(unsigned char)(((frame-240u)/8u)&255u);
    pe[u+7]=(unsigned char)(((frame-240u)/8u)>>8);
    pe[u+8]=22;pe[u+9]=0x03; /* SET_FPREG RBP */
    pe[u+10]=14;pe[u+11]=0x01; /* ALLOC_LARGE 240 */
    pe[u+12]=30;pe[u+13]=0; /* 240/8 */
    pe[u+14]=7;pe[u+15]=0xD0; /* R13 */
    pe[u+16]=5;pe[u+17]=0x50; /* RBP */
    pe[u+18]=4;pe[u+19]=0xC0; /* R12 */
    pe[u+20]=2;pe[u+21]=0x70; /* RDI */
    pe[u+22]=1;pe[u+23]=0x30; /* RBX */
   }else{
    pe[u]=1;pe[u+1]=22;pe[u+2]=8;
    pe[u+3]=(unsigned char)(((frame/16u)<<4)|5u);
    pe[u+4]=22;pe[u+5]=0x03; /* SET_FPREG RBP */
    pe[u+6]=14;pe[u+7]=0x01; /* ALLOC_LARGE */
    pe[u+8]=(unsigned char)((frame/8u)&255u);
    pe[u+9]=(unsigned char)((frame/8u)>>8);
    pe[u+10]=7;pe[u+11]=0xD0; /* R13 */
    pe[u+12]=5;pe[u+13]=0x50; /* RBP */
    pe[u+14]=4;pe[u+15]=0xC0; /* R12 */
    pe[u+16]=2;pe[u+17]=0x70; /* RDI */
    pe[u+18]=1;pe[u+19]=0x30; /* RBX */
   }
  }
#ifdef N3IR43_FEATURE
  if(n77_count){
   /* Preserve the audited MSVC COFF formatter unwind data verbatim,
    * then apply only IMAGE_REL_AMD64_ADDR32NB symbol relocations.
    * The 19 source RUNTIME_FUNCTION entries include chained xdata,
    * so no synthetic unwind instruction may replace these records.
    */
   const size_t pd_base=pdata_offset+(size_t)c->n75_count*12u;
   const size_t xd_base=xdata_offset+n75_generic_xdata_size;
   memcpy(pe+pd_base,n77_pdata_raw,sizeof(n77_pdata_raw));
   memcpy(pe+xd_base,n77_xdata_raw,sizeof(n77_xdata_raw));
   for(size_t k=0;k<sizeof(n77_pdata_fix)/sizeof(n77_pdata_fix[0]);k++){
    const N77CoffReloc r=n77_pdata_fix[k];
    const size_t at=pd_base+r.site;
    const uint32_t addend=(uint32_t)pe[at]|((uint32_t)pe[at+1]<<8)|
     ((uint32_t)pe[at+2]<<16)|((uint32_t)pe[at+3]<<24);
    const uint32_t base=r.section?
      xdata_rva+n75_generic_xdata_size:
      code_rva+(uint32_t)c->n77_formatter_begin;
    put32(pe,at,base+r.value+addend);
   }
   for(size_t k=0;k<sizeof(n77_xdata_fix)/sizeof(n77_xdata_fix[0]);k++){
    const N77CoffReloc r=n77_xdata_fix[k];
    const size_t at=xd_base+r.site;
    const uint32_t addend=(uint32_t)pe[at]|((uint32_t)pe[at+1]<<8)|
     ((uint32_t)pe[at+2]<<16)|((uint32_t)pe[at+3]<<24);
    const uint32_t base=r.section?
      xdata_rva+n75_generic_xdata_size:
      code_rva+(uint32_t)c->n77_formatter_begin;
    put32(pe,at,base+r.value+addend);
   }
   /* Windows requires the PE exception directory sorted by
    * BeginAddress. N69 args() may follow the formatter code even
    * though its generic metadata was emitted before the COFF table.
    */
   for(uint32_t i=1;i<n75_total;i++){
    unsigned char item[12];
    const size_t item_pos=pdata_offset+(size_t)i*12u;
    memcpy(item,pe+item_pos,12);
    const uint32_t start=(uint32_t)item[0]|((uint32_t)item[1]<<8)|
       ((uint32_t)item[2]<<16)|((uint32_t)item[3]<<24);
    uint32_t j=i;
    while(j>0){
     const size_t prev=pdata_offset+(size_t)(j-1u)*12u;
     const uint32_t val=(uint32_t)pe[prev]|((uint32_t)pe[prev+1]<<8)|
       ((uint32_t)pe[prev+2]<<16)|((uint32_t)pe[prev+3]<<24);
     if(val<=start)break;
     memmove(pe+prev+12u,pe+prev,12u);
     j--;
    }
    memcpy(pe+pdata_offset+(size_t)j*12u,item,12);
   }
   /* Reject overlapping COFF RUNTIME_FUNCTION entries instead of
    * shipping ambiguous exception dispatch metadata.
    */
   uint32_t previous_end=0u;
   for(uint32_t i=0;i<n75_total;i++){
    const size_t pos=pdata_offset+(size_t)i*12u;
    const uint32_t begin=(uint32_t)pe[pos]|((uint32_t)pe[pos+1]<<8)|
       ((uint32_t)pe[pos+2]<<16)|((uint32_t)pe[pos+3]<<24);
    const uint32_t end=(uint32_t)pe[pos+4]|((uint32_t)pe[pos+5]<<8)|
       ((uint32_t)pe[pos+6]<<16)|((uint32_t)pe[pos+7]<<24);
    if(begin<previous_end||begin>=end||end>code_rva+(uint32_t)c->n){
     free(pe);bad(c,"IR77 formatter COFF pdata overlap/invalid interval");return 0;
    }
    previous_end=end;
   }
  }
#endif
  /* R3.F final PE exception-directory integrity gate, for all unwind
   * profiles (not only the COFF formatter case above). Fail before
   * replacing the target when intervals, order or xdata RVAs differ
   * from the emitted code and metadata sections.
   */
  {
   uint32_t previous_end=0u;
   for(uint32_t i=0;i<n75_total;i++){
    const size_t at=pdata_offset+(size_t)i*12u;
    const uint32_t begin=(uint32_t)pe[at]|
      ((uint32_t)pe[at+1]<<8)|((uint32_t)pe[at+2]<<16)|
      ((uint32_t)pe[at+3]<<24);
    const uint32_t end=(uint32_t)pe[at+4]|
      ((uint32_t)pe[at+5]<<8)|((uint32_t)pe[at+6]<<16)|
      ((uint32_t)pe[at+7]<<24);
    const uint32_t info=(uint32_t)pe[at+8]|
      ((uint32_t)pe[at+9]<<8)|((uint32_t)pe[at+10]<<16)|
      ((uint32_t)pe[at+11]<<24);
    if(begin<code_rva||begin<previous_end||begin>=end||
       end>code_rva+(uint32_t)c->n||
       info<xdata_rva||info>=xdata_rva+n75_xdata_size||
       (info&3u)!=0u){
     free(pe);bad(c,"R3F exception directory invalid/unsorted");return 0;
    }
    previous_end=end;
   }
  }
 }
 memcpy(pe+hdr,c->code,c->n);
 memcpy(pe+hdr+rawcode,data,used);
 char temporary[4096];
 int len=snprintf(temporary,sizeof(temporary),"%s.n3tmp.%lu",destination,(unsigned long)GetCurrentProcessId());
 if(len<0||(size_t)len>=sizeof(temporary)){free(pe);bad(c,"output path too long");return 0;}
 FILE*f=fopen(temporary,"wb");
 if(!f){free(pe);bad(c,"cannot open output");return 0;}
 int success=(fwrite(pe,1,full,f)==full && fflush(f)==0 && _commit(_fileno(f))==0);
 if(fclose(f)!=0)success=0;free(pe);
 if(!success){remove(temporary);bad(c,"cannot flush native executable");return 0;}
 if(!MoveFileExA(temporary,destination,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
  remove(temporary);bad(c,"cannot replace output executable");return 0;
 }
 printf("[NOD3 native] %s (%u bytes; direct x86-64 PE, no external compiler)\n",destination,full);
 return 1;
}

static int compile_source(const char*input,const char*output){
 FILE*f=fopen(input,"rb");
 if(!f){fprintf(stderr,"[NOD3 native] cannot read source\n");return 2;}
 if(fseek(f,0,SEEK_END)!=0){fclose(f);return 2;}
 long len=ftell(f);
 if(len<0||len>131072){fclose(f);fprintf(stderr,"[NOD3 native] source too large\n");return 2;}
 rewind(f);
 char*source=(char*)malloc((size_t)len+1);
 if(!source){fclose(f);return 2;}
 int ok=fread(source,1,(size_t)len,f)==(size_t)len;
 fclose(f);source[len]=0;
 if(!ok||strlen(source)!=(size_t)len){free(source);fprintf(stderr,"[NOD3 native] binary/truncated source\n");return 2;}
 Compiler*c=(Compiler*)calloc(1,sizeof(Compiler));
 if(!c){free(source);return 2;}
 c->src=source;c->line=1;next(c);
 int main_seen=0;
 while(!c->err&&c->tok.kind!=K_END){
  need(c,"fn");
  if(c->tok.kind!=K_ID){bad(c,"expected function name");break;}
  char name[64];
  if(strlen(c->tok.word)>=sizeof(name)){bad(c,"function name too long");break;}
  strcpy(name,c->tok.word);next(c);
  if(find_function(c,name)>=0||c->nfunc>=N_FUNCS||!strcmp(name,"print")){
   bad(c,"duplicate/reserved function name or too many functions");break;
  }
  if(main_seen){bad(c,"main must be the final function");break;}
  NFunc def={0};
  strcpy(def.name,name);
  need(c,"(");
  while(!c->err&&!is(c,")")){
   if(def.argc>=N_ARGS){bad(c,"maximum four function arguments");break;}
   if(c->tok.kind!=K_ID||strlen(c->tok.word)>=sizeof(def.args[0])){bad(c,"bad parameter name");break;}
   for(int j=0;j<def.argc;j++)if(!strcmp(c->tok.word,def.args[j]))bad(c,"duplicate parameter name");
   strcpy(def.args[def.argc],c->tok.word);
   next(c);need(c,":");
   if(take(c,"int"))def.types[def.argc]=T_INT;
   else if(take(c,"bool"))def.types[def.argc]=T_BOOL;
   else bad(c,"function parameter must be int or bool");
   def.argc++;
   if(!take(c,","))break;
  }
  need(c,")");need(c,"->");need(c,"int");
  if(!strcmp(name,"main")&&def.argc){bad(c,"main cannot have parameters");break;}
  c->entry=(size_t)(!strcmp(name,"main")?c->n:c->entry);
  if(!strcmp(name,"main"))main_seen=1;
  def.entry=c->n;
  /* Build exactly the same typed signature IR structure as General's
     --typed-ir export. Native execution is allowed only for int/bool
     typed functions, never for dynamic or record-typed signatures. */
  const char *arg_names[N_ARGS]={0}, *arg_types[N_ARGS]={0};
  for(int j=0;j<def.argc;j++){
   arg_names[j]=def.args[j];
   arg_types[j]=def.types[j]==T_INT?"int":def.types[j]==T_BOOL?"bool":"any";
  }
  char ir_error[160]={0};
  if(!n3tir_add(&c->typed_ir,def.name,"int",def.argc,arg_names,arg_types,
       ir_error,sizeof(ir_error))){
   bad(c,ir_error);break;
  }
  const N3TirFunction *ir_current=n3tir_find(&c->typed_ir,def.name);
  if(!n3tir_native_eligible(ir_current)){bad(c,"native unsupported signature");break;}
  c->funcs[c->nfunc++]=def; /* supports direct and self-recursive calls */
  c->in_main=main_seen; c->returned=0;c->nvars=def.argc;c->argc=def.argc;
  for(int j=0;j<def.argc;j++){
   c->vars[j].type=def.types[j];
   c->vars[j].mutable_=0;
   strcpy(c->vars[j].name,def.args[j]);
  }
  gp27_plan_hot(c,&def);
  if(c->err)break;
  /* GP27: save R12 (always) and R15 (only if two promoted locals).
     ABI-preserving frames guarantee independent values during recursion. */
  {const unsigned char before[]={0x53,0x57,0x41,0x54};seq(c,before,sizeof(before));}
  if(c->hot_b>=0){emit8(c,0x41);emit8(c,0x57);} /* push r15 */
  {const unsigned char after[]={
    0x55, /* push rbp */
    0x48,0x89,0xE5, /* mov rbp,rsp */
    0x48,0x83,0xE4,0xF0, /* and rsp,-16 */
    0x48,0x81,0xEC,0x00,0x00,0x00,0x00 /* sub rsp,frame_size: backpatched */
   };seq(c,after,sizeof(after));}
  size_t frame_patch=c->n-4;
  if(c->in_main){
   /* main is the PE entry: set nonvolatile range registers once.
      Internal helper functions preserve R13/R14 and inherit these values. */
   emit8(c,0x49);emit8(c,0xBD);u64(c,(uint64_t)N_SAFE);
   emit8(c,0x49);emit8(c,0xBE);u64(c,(uint64_t)-N_SAFE);
  }
  for(int j=0;j<def.argc;j++){
   /* caller pushes args left-to-right; last arg is nearest return address */
   int disp=40+(c->hot_b>=0?8:0)+8*(def.argc-j-1);
   const unsigned char mov[]={0x48,0x8B,0x85};seq(c,mov,sizeof(mov));
   u32(c,(uint32_t)disp);
   store(c,j);
  }
  body(c);
  /* GP26: reserve only the used local slots, Win64 32-byte shadow space,
     fifth argument and 16-byte alignment. GP25 reserved 576 bytes/call. */
  if(!c->err){
   int stack_locals=c->nvars-(c->hot_a>=0?1:0)-(c->hot_b>=0?1:0);
   if(stack_locals<0){bad(c,"invalid GP27 register allocation");}
   uint32_t bytes=align_to((uint32_t)(stack_locals*8+48),16);
   if(frame_patch+4>c->n){bad(c,"invalid stack frame patch");}
   else put32(c->code,frame_patch,bytes);
  }
  if(!c->returned)bad(c,"every function must contain return int");
  /* Fail closed on a path that falls through the end of a function. */
  if(!c->err)exit_process(c,2);
 }
 if(!main_seen)bad(c,"source must define fn main()->int as last function");
 if(!c->err){
  /* GP28: expressions can have multiple outstanding push-operand values
     when a runtime check fails. Restore a known Win64-aligned stack and
     reserve 48 bytes for WinAPI shadow + optional fifth argument BEFORE
     calling ExitProcess. The handler is shared by all functions and depths. */
  size_t fail_target=c->n;
  {const unsigned char reset_stack[]={
   0x48,0x89,0xEC,      /* mov rsp,rbp: discard expression temporaries */
   0x48,0x83,0xE4,0xF0, /* and rsp,-16 */
   0x48,0x83,0xEC,0x30  /* sub rsp,48: Win64 call home area */
  };seq(c,reset_stack,sizeof(reset_stack));}
  exit_process(c,2);
  for(int i=0;i<c->nfail;i++)rel(c,c->fail[i],fail_target);
 }
 if(!c->err)ok=image_pe(c,output);else ok=0;
 if(c->err)fprintf(stderr,"[NOD3 native] %s\n",c->msg);
 n3tir_free(&c->typed_ir);
 free(c);free(source);
 return ok?0:2;
}
int n3gp29_cli(int argc,char**argv){
 if(argc==2&&!strcmp(argv[1],"--version")){
  puts("NOD3 GP29 native PE64 with shared signature IR and GP28 codegen");return 0;
 }
 if(argc!=4||strcmp(argv[1],"--native")){
  fprintf(stderr,"Usage: nod3native --native source.n3 output.exe\n");return 2;
 }
 const char*input=argv[2],*output=argv[3];
 size_t ilen=strlen(input),olen=strlen(output);
 if(ilen<4||olen<5||!strcmp(input,output)||
    _stricmp(input+ilen-3,".n3")||_stricmp(output+olen-4,".exe")){
  fprintf(stderr,"[NOD3 native] expects distinct .n3 source and .exe output\n");return 2;
 }
 return compile_source(input,output);
}
#if !defined(N3GP24_LIBRARY) && !defined(N3GP25_LIBRARY) && !defined(N3GP26_LIBRARY) && !defined(N3GP27_LIBRARY) && !defined(N3GP28_LIBRARY) && !defined(N3GP29_LIBRARY)
int main(int argc,char**argv){return n3gp29_cli(argc,argv);}
#endif

