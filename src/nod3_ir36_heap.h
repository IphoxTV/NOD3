/* GP36: process-lifetime immutable heap strings, direct PE64.
 * Every read/concat execution creates an independent byte-string allocation.
 * Layout [uint64 byte_length][byte payload], never overwritten on re-evaluation.
 * Windows HeapAlloc(HEAP_ZERO_MEMORY), bounded to 64 MiB allocated per process.
 * Fail closed on exhaustion; no heap release or GC within this milestone.
 * This module is opt-in; GP35 code generation remains byte-identical.
 */
#ifndef NOD3_IR36_HEAP_H
#define NOD3_IR36_HEAP_H
static void n36_allocate(Compiler*c){
 /* In: RAX requested allocation bytes (incl. 8-byte header).
  * Must be invoked within n35_io_frame_enter()'s aligned shadow frame;
  * [rsp+0x38] is reserved across both kernel32 calls. */
 const unsigned char save[]={0x48,0x89,0x44,0x24,0x38};
 seq(c,save,sizeof(save));
 {const unsigned char used[]={0x4C,0x8B,0x15};
  seq(c,used,sizeof(used));fix(c,F36_USED,0);}
 {const unsigned char add[]={0x49,0x01,0xC2};seq(c,add,sizeof(add));}
 {const unsigned char check[]={0x49,0x81,0xFA};seq(c,check,sizeof(check));}
 u32(c,N36_TOTAL_BUDGET);
 failure(c,0x87); /* JA total budget exhausted; no user data changed */
 n3ir34_call(c,F36_GETHEAP);
 {const unsigned char nonzero[]={0x48,0x85,0xC0};seq(c,nonzero,sizeof(nonzero));}
 failure(c,0x84);
 {const unsigned char args[]={0x48,0x89,0xC1,0xBA,0x08,0x00,0x00,0x00,
   0x4C,0x8B,0x44,0x24,0x38};
  seq(c,args,sizeof(args));} /* RCX=heap, EDX=HEAP_ZERO_MEMORY, R8=bytes */
 n3ir34_call(c,F36_ALLOC);
 {const unsigned char nonzero[]={0x48,0x85,0xC0};seq(c,nonzero,sizeof(nonzero));}
 failure(c,0x84);
 {const unsigned char used[]={0x4C,0x8B,0x15};
  seq(c,used,sizeof(used));fix(c,F36_USED,0);}
 {const unsigned char add[]={0x4C,0x03,0x54,0x24,0x38};
  seq(c,add,sizeof(add));}
 {const unsigned char saveused[]={0x4C,0x89,0x15};
  seq(c,saveused,sizeof(saveused));fix(c,F36_USED,0);}
}
static void n36_read_stdin(Compiler*c){
 emit8(c,0xB9);u32(c,0xFFFFFFF6u); /* stdin */
 n3ir34_call(c,F_STD);n35_handle_invalid(c);
 {const unsigned char h[]={0x48,0x89,0xC3};seq(c,h,sizeof(h));}
 emit8(c,0xB8);u32(c,N36_TEXT_CAPACITY+8u);
 n36_allocate(c);
 {const unsigned char p[]={0x49,0x89,0xC4};seq(c,p,sizeof(p));} /* R12=heap ptr */
 {const unsigned char args[]={0x48,0x89,0xD9,0x49,0x8D,0x54,0x24,0x08};
  seq(c,args,sizeof(args));}
 emit8(c,0x41);emit8(c,0xB8);u32(c,N36_TEXT_CAPACITY);
 n35_r9_ptr(c,F34_COUNT);n35_arg5_null(c);
 n3ir34_call(c,F34_READ);n35_test_ok(c);
 n3ir34_mov_eax_from_count(c);
 emit8(c,0x3D);u32(c,N36_TEXT_CAPACITY);
 failure(c,0x83); /* No silent truncation. */
 {const unsigned char store[]={0x49,0x89,0x04,0x24,0x4C,0x89,0xE0};
  seq(c,store,sizeof(store));}
}
static void n36_read_text(Compiler*c,int file){
 n3ir34_open(c,F35_FILE_BASE+file,0xC0000000u,4);
 {const unsigned char args[]={0x48,0x89,0xD9,0x31,0xD2};seq(c,args,sizeof(args));}
 n3ir34_call(c,F34_SIZE);
 emit8(c,0x3D);u32(c,N36_TEXT_CAPACITY);
 failure(c,0x83); /* oversized file */
 {const unsigned char store[]={0x89,0x05};seq(c,store,sizeof(store));}
 fix(c,F34_COUNT,0);
 {const unsigned char header[]={0x83,0xC0,0x08};seq(c,header,sizeof(header));}
 n36_allocate(c);
 {const unsigned char hold[]={0x49,0x89,0xC4};seq(c,hold,sizeof(hold));}
 n3ir34_mov_eax_from_count(c);
 {const unsigned char store[]={0x49,0x89,0x04,0x24};seq(c,store,sizeof(store));}
 {const unsigned char h[]={0x48,0x89,0xD9,0x49,0x8D,0x54,0x24,0x08,
  0x45,0x8B,0x04,0x24};seq(c,h,sizeof(h));}
 n35_r9_ptr(c,F34_COUNT);n35_arg5_null(c);
 n3ir34_call(c,F34_READ);n35_test_ok(c);
 n3ir34_close(c);
 n3ir34_mov_eax_from_count(c);
 {const unsigned char equal[]={0x41,0x3B,0x04,0x24};seq(c,equal,sizeof(equal));}
 failure(c,0x85); /* reject short read */
 {const unsigned char back[]={0x4C,0x89,0xE0};seq(c,back,sizeof(back));}
}
static void n36_concat(Compiler*c){
 /* right pointer in RAX, left pointer at virtual stack top. */
 {const unsigned char args[]={0x49,0x89,0xC4,0x5B};seq(c,args,sizeof(args));}
 {const unsigned char lengths[]={0x8B,0x03,0x41,0x03,0x04,0x24};
  seq(c,lengths,sizeof(lengths));}
 emit8(c,0x3D);u32(c,N36_TEXT_CAPACITY);
 failure(c,0x83); /* must fit in a single string */
 {const unsigned char stash[]={0x89,0x05};seq(c,stash,sizeof(stash));}
 fix(c,F34_COUNT,0);
 {const unsigned char header[]={0x83,0xC0,0x08};seq(c,header,sizeof(header));}
 n35_io_frame_enter(c);n36_allocate(c);
 {const unsigned char keep[]={0x49,0x89,0xC2};seq(c,keep,sizeof(keep));}
 n3ir34_mov_eax_from_count(c);
 {const unsigned char len[]={0x49,0x89,0x02};seq(c,len,sizeof(len));}
 emit8(c,0x56);emit8(c,0x57); /* preserve nonvolatile RSI/RDI */
 {const unsigned char left[]={0x48,0x8D,0x73,0x08,0x49,0x8D,0x7A,0x08,
  0x8B,0x0B,0xFC,0xF3,0xA4};seq(c,left,sizeof(left));}
 {const unsigned char right[]={0x49,0x8D,0x74,0x24,0x08,0x41,0x8B,0x0C,0x24,
  0xF3,0xA4};seq(c,right,sizeof(right));}
 emit8(c,0x5F);emit8(c,0x5E);
 n35_io_frame_leave(c);
 {const unsigned char result[]={0x4C,0x89,0xD0};seq(c,result,sizeof(result));}
}
static int n36_emit(Compiler*c,N3IR31Op op,int*top){
 switch(op.op){
 case I35_STDIN:
  if(*top)emit8(c,0x50);
  n35_io_frame_enter(c);n36_read_stdin(c);n35_io_frame_leave(c);
  *top=1;return 1;
 case I35_READ_TEXT:
  if(*top)emit8(c,0x50);
  n35_io_frame_enter(c);n36_read_text(c,op.arg);n35_io_frame_leave(c);
  *top=1;return 1;
 case I35_CONCAT:
  if(!*top){bad(c,"GP36 string concatenation missing operand");return 1;}
  n36_concat(c);return 1;
 default:return 0;
 }
}
#endif
