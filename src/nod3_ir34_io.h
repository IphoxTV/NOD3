/* GP34 — direct Win64 binary int persistence intrinsics, opt-in.
 * Filename is compile-time literal, one safe basename per executable.
 * Format is exactly one signed little-endian int64, restricted to ±2^53-1.
 * On missing/empty file state_load returns zero. Partial/corrupt/invalid data
 * fails closed. state_save writes to basename.tmp, closes, then MoveFileExA
 * with replace-existing and write-through. Single-writer, no transaction
 * across read-modify-write and no power-loss durability guarantee.
 * Uses Windows KERNEL32 imports, no C compiler on target path.
 */
#ifndef N3IR34_NATIVE_IO_H
#define N3IR34_NATIVE_IO_H
/* n3ir34_active is defined by the GP34 compiler entrypoint. */
static void n3ir34_patch_address(Compiler*c,const unsigned char*prefix,size_t n,int type){
 seq(c,prefix,n);fix(c,type,0);
}
static void n3ir34_call(Compiler*c,int target){
 emit8(c,0xFF);emit8(c,0x15);fix(c,target,0);
}
static void n3ir34_lea_rcx(Compiler*c,int target){
 const unsigned char op[]={0x48,0x8D,0x0D};
 n3ir34_patch_address(c,op,sizeof(op),target);
}
static void n3ir34_lea_rdx(Compiler*c,int target){
 const unsigned char op[]={0x48,0x8D,0x15};
 n3ir34_patch_address(c,op,sizeof(op),target);
}
static void n3ir34_lea_r9(Compiler*c,int target){
 const unsigned char op[]={0x4C,0x8D,0x0D};
 n3ir34_patch_address(c,op,sizeof(op),target);
}
static void n3ir34_mov_value_from_rax(Compiler*c){
 const unsigned char op[]={0x48,0x89,0x05};
 n3ir34_patch_address(c,op,sizeof(op),F34_VALUE);
}
static void n3ir34_mov_rax_from_value(Compiler*c){
 const unsigned char op[]={0x48,0x8B,0x05};
 n3ir34_patch_address(c,op,sizeof(op),F34_VALUE);
}
static void n3ir34_mov_eax_from_count(Compiler*c){
 const unsigned char op[]={0x8B,0x05};
 n3ir34_patch_address(c,op,sizeof(op),F34_COUNT);
}
static void n3ir34_open(Compiler*c,int target,uint32_t access,uint32_t disposition){
 n3ir34_lea_rcx(c,target);
 emit8(c,0xBA);u32(c,access); /* edx=access mask */
 {const unsigned char zero[]={0x45,0x31,0xC0,0x45,0x31,0xC9};
  seq(c,zero,sizeof(zero));} /* r8d=0, r9d=0 */
 {const unsigned char arg[]={0x48,0xC7,0x44,0x24,0x20};
  seq(c,arg,sizeof(arg));u32(c,disposition);}
 {const unsigned char attrs[]={0x48,0xC7,0x44,0x24,0x28};
  seq(c,attrs,sizeof(attrs));u32(c,0x80);} /* normal */
 {const unsigned char nullarg[]={0x48,0xC7,0x44,0x24,0x30};
  seq(c,nullarg,sizeof(nullarg));u32(c,0);}
 n3ir34_call(c,F34_CREATE);
 {const unsigned char cmp[]={0x48,0x83,0xF8,0xFF};
  seq(c,cmp,sizeof(cmp));}
 failure(c,0x84); /* INVALID_HANDLE_VALUE */
 {const unsigned char mov[]={0x48,0x89,0xC3};seq(c,mov,sizeof(mov));} /* RBX=handle */
}
static void n3ir34_close(Compiler*c){
 {const unsigned char arg[]={0x48,0x89,0xD9};seq(c,arg,sizeof(arg));}
 n3ir34_call(c,F34_CLOSE);
 {const unsigned char tst[]={0x85,0xC0};seq(c,tst,sizeof(tst));}
 failure(c,0x84);
}
static void n3ir34_write_common(Compiler*c){
 /* WriteFile(RBX, &io_value, 8, &io_count, NULL) */
 {const unsigned char handle[]={0x48,0x89,0xD9};seq(c,handle,sizeof(handle));}
 n3ir34_lea_rdx(c,F34_VALUE);
 {const unsigned char count[]={0x41,0xB8,0x08,0x00,0x00,0x00};
  seq(c,count,sizeof(count));}
 n3ir34_lea_r9(c,F34_COUNT);
 {const unsigned char nil[]={0x48,0xC7,0x44,0x24,0x20,0,0,0,0};
  seq(c,nil,sizeof(nil));}
 n3ir34_call(c,F_WRITE);
 {const unsigned char valid[]={0x85,0xC0};seq(c,valid,sizeof(valid));}
 failure(c,0x84);
 n3ir34_mov_eax_from_count(c);
 {const unsigned char cmp[]={0x83,0xF8,0x08};seq(c,cmp,sizeof(cmp));}
 failure(c,0x85);
}
static void n3ir34_load(Compiler*c){
 /* OPEN_ALWAYS, exclusive read+write so first launch creates an empty file. */
 n3ir34_open(c,F34_PATH,0xC0000000u,4);
 /* Reject any existing file whose exact size is neither zero nor eight. */
 {const unsigned char args[]={0x48,0x89,0xD9,0x31,0xD2};seq(c,args,sizeof(args));}
 n3ir34_call(c,F34_SIZE);
 {const unsigned char eight[]={0x83,0xF8,0x08};seq(c,eight,sizeof(eight));}
 size_t correct_size=jcc(c,0x84);
 {const unsigned char test[]={0x85,0xC0};seq(c,test,sizeof(test));}
 failure(c,0x85);
 rel(c,correct_size,c->n);
 {const unsigned char handle[]={0x48,0x89,0xD9};seq(c,handle,sizeof(handle));}
 n3ir34_lea_rdx(c,F34_VALUE);
 {const unsigned char count[]={0x41,0xB8,0x08,0,0,0};seq(c,count,sizeof(count));}
 n3ir34_lea_r9(c,F34_COUNT);
 {const unsigned char nil[]={0x48,0xC7,0x44,0x24,0x20,0,0,0,0};
  seq(c,nil,sizeof(nil));}
 n3ir34_call(c,F34_READ);
 {const unsigned char valid[]={0x85,0xC0};seq(c,valid,sizeof(valid));}
 failure(c,0x84);
 n3ir34_close(c);
 /* 0 bytes => fresh file; 1..7 bytes => corruption; 8 => value */
 n3ir34_mov_eax_from_count(c);
 {const unsigned char test[]={0x85,0xC0};seq(c,test,sizeof(test));}
 size_t empty=jcc(c,0x84);
 {const unsigned char eight[]={0x83,0xF8,0x08};seq(c,eight,sizeof(eight));}
 failure(c,0x85);
 n3ir34_mov_rax_from_value(c);
 bounds(c);
 emit8(c,0xE9);size_t done=c->n;u32(c,0);
 rel(c,empty,c->n);
 {const unsigned char zero[]={0x31,0xC0};seq(c,zero,sizeof(zero));}
 rel(c,done,c->n);
}
static void n3ir34_save(Compiler*c){
 /* Caller left the integer in RAX; write 8-byte binary file atomically. */
 n3ir34_mov_value_from_rax(c);
 n3ir34_open(c,F34_TEMP,0x40000000u,2); /* CREATE_ALWAYS */
 n3ir34_write_common(c);
 n3ir34_close(c);
 n3ir34_lea_rcx(c,F34_TEMP);
 n3ir34_lea_rdx(c,F34_PATH);
 {const unsigned char flags[]={0x41,0xB8,0x09,0,0,0};seq(c,flags,sizeof(flags));}
 n3ir34_call(c,F34_MOVE);
 {const unsigned char valid[]={0x85,0xC0};seq(c,valid,sizeof(valid));}
 size_t ok=jcc(c,0x85);
 /* If rename fails, remove the owned .tmp file before failing closed. */
 n3ir34_lea_rcx(c,F34_TEMP);
 n3ir34_call(c,F34_DELETE);
 /* force a branch into the shared runtime error exit */
 emit8(c,0x31);emit8(c,0xC0);
 {const unsigned char test[]={0x85,0xC0};seq(c,test,sizeof(test));}
 failure(c,0x84);
 rel(c,ok,c->n);
}
#endif
