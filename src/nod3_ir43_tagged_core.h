/* N3TIR46: NaN-boxed 64-bit ABI for Windows direct PE64.
 * Numbers are finite IEEE754. Tags bool=7ff9, nil=7ffa, string=7ffb,
 * list=7ffc, map=7ffd, record=7ffe and fn=7fff (verified free: no
 * other tag check, finite check or GC path used 7fff). Heap objects
 * use pointer48 + tagged type. Fn objects reuse the list segment
 * layout [used=3][next][id,arity,env] with header bit58 set, so the
 * GC scans their cells like a list while roots match the 7fff tag.
 * Managed strings/lists/maps share the explicit conservative collector
 * and a 64 MiB accounting budget; no automatic GC or hardened PE.
 * Must be included after nod3_ir42_native_num.h.
 */
#ifndef NOD3_IR43_TAGGED_CORE_H
#define NOD3_IR43_TAGGED_CORE_H
#define N43_BOOL UINT64_C(0x7ff9000000000000)
#define N43_NIL UINT64_C(0x7ffa000000000000)
#define N43_STR UINT64_C(0x7ffb000000000000)
#define N43_LIST UINT64_C(0x7ffc000000000000)
#define N43_MAP UINT64_C(0x7ffd000000000000)
#define N43_RECORD UINT64_C(0x7ffe000000000000)
#define N43_FN UINT64_C(0x7fff000000000000)
#define N43_FN_FLAG UINT64_C(0x0400000000000000) /* heap header bit 58 */
#define N47_RECORD_FLAG UINT64_C(0x1000000000000000)
#define N45_LIST_FLAG UINT64_C(0x4000000000000000)
#define N46_MAP_FLAG UINT64_C(0x2000000000000000)
#define N45_MARK_FLAG UINT64_C(0x8000000000000000)
#define N45_LIST_CAPACITY 128
#define N43_LO48 UINT64_C(0x0000ffffffffffff)
enum {N43_TFALSE=0,N43_TTRUE,N43_TNIL,N43_TNUM,N43_TBOOL,N43_TSTR,
      N43_TLIST,N43_TMAP,N43_TFN,N43_TFN_DISPLAY,N43_PRIVATE_LITERALS};
static int n43_static_id(const N3IR31Module*m,int index){
 return m->text_literals+index;
}
static void n43_emit_u64(Compiler*c,uint64_t v){movimm(c,(int64_t)v);}
static void n43_push_u64(Compiler*c,uint64_t v){
 n43_emit_u64(c,v);emit8(c,0x50);
}
static void n43_emit_bconst(Compiler*c,int value){
 n43_emit_u64(c,N43_BOOL+(value?1u:0u));
}
static void n43_or_tag(Compiler*c,uint64_t tag){
 emit8(c,0x49);emit8(c,0xBA);u64(c,tag); /* mov r10,tag */
 const unsigned char op[]={0x4C,0x09,0xD0};seq(c,op,sizeof(op)); /* or rax,r10 */
}
static void n43_checked_tag(Compiler*c,unsigned hi){
 /* Input RAX, require top16 == hi. R10 scratch, RAX unchanged. */
 const unsigned char op[]={0x49,0x89,0xC2,0x49,0xC1,0xEA,0x30,
                          0x41,0x81,0xFA};
 seq(c,op,sizeof(op));u32(c,hi);failure(c,0x85);
}
static void n43_untag_string(Compiler*c){
 n43_checked_tag(c,0x7ffb);
 emit8(c,0x49);emit8(c,0xBA);u64(c,N43_LO48);
 const unsigned char op[]={0x4C,0x21,0xD0};seq(c,op,sizeof(op)); /* and rax,r10 */
}
static void n43_checked_boolean(Compiler*c){
 n43_checked_tag(c,0x7ff9);
 /* payload must be 0 or 1 */
 const unsigned char op[]={0x48,0x89,0xC1,0x48,0x83,0xE1,0xFE};
 seq(c,op,sizeof(op));
 emit8(c,0x49);emit8(c,0xBA);u64(c,N43_BOOL);
 const unsigned char cmp[]={0x4C,0x39,0xD1};seq(c,cmp,sizeof(cmp));
 failure(c,0x85);
}
static void n47_checked_record(Compiler*c,int type);
static void n47_record_name(Compiler*c,const N3IR31Module*m,int display);
static void n43_checked_value(Compiler*c,int type){
 switch(type){
 case T_INT:n42_check_integer(c);break;
 case N3T_NUM:n42_finite(c);break;
 case T_BOOL:n43_checked_boolean(c);break;
 case N3T_NIL:
  emit8(c,0x49);emit8(c,0xBA);u64(c,N43_NIL);
  {const unsigned char cmp[]={0x4C,0x39,0xD0};seq(c,cmp,sizeof(cmp));}
  failure(c,0x85);break;
 case T_STR:n43_checked_tag(c,0x7ffb);break;
 case N3T_LIST:n43_checked_tag(c,0x7ffc);break;
 case N3T_MAP:n43_checked_tag(c,0x7ffd);break;
 case N3T_FN:n43_checked_tag(c,0x7fff);break;
 case N3T_ANY:break;
 default:
  if(type>=N3T_RECORD_BASE&&type<N3T_RECORD_BASE+GP_MAXTYPE)
   n47_checked_record(c,type);
  else bad(c,"tagged ABI rejects unsupported value type");
  break;
 }
}
static void n43_box_rax_bool(Compiler*c){
 /* Convert normalized number in RAX (IEEE double 0/1) to tagged bool. */
 const unsigned char op[]={
  0x66,0x48,0x0F,0x6E,0xC0, /* movq xmm0,rax */
  0xF2,0x48,0x0F,0x2C,0xC0  /* cvttsd2si rax,xmm0 */
 };seq(c,op,sizeof(op));
 n43_or_tag(c,N43_BOOL);
}
static void n43_string_literal_ptr(Compiler*c,int slot){
 n35_rax_ptr(c,F35_LITERAL_BASE+slot);
 n43_or_tag(c,N43_STR);
}
static void n43_print_string(Compiler*c){
 n43_untag_string(c);
 n35_io_frame_enter(c);n35_print(c);n35_io_frame_leave(c);
}
static void n43_print_literal(Compiler*c,int slot){
 n35_rax_ptr(c,F35_LITERAL_BASE+slot);
 n35_io_frame_enter(c);n35_print(c);n35_io_frame_leave(c);
}
static void n53_print_collection(Compiler*c,int is_map);
static void n43_print_value(Compiler*c,const N3IR31Module*m){
 /* RAX tagged value; no hidden stack roots needed for print. */
 const unsigned char type[]={
  0x49,0x89,0xC2, /* mov r10,rax */
  0x49,0xC1,0xEA,0x30 /* shr r10,48 */
 };seq(c,type,sizeof(type));
 const unsigned char fn_check[]={0x41,0x81,0xFA,0xFF,0x7F,0,0};
 seq(c,fn_check,sizeof(fn_check));
 size_t isfn=jcc(c,0x84);
 const unsigned char record_check[]={0x41,0x81,0xFA,0xFE,0x7F,0,0};
 seq(c,record_check,sizeof(record_check));
 size_t isrecord=jcc(c,0x84);
 const unsigned char map_check[]={0x41,0x81,0xFA,0xFD,0x7F,0,0};
 seq(c,map_check,sizeof(map_check));size_t ismap=jcc(c,0x84);
 const unsigned char list_check[]={0x41,0x81,0xFA,0xFC,0x7F,0,0};
 seq(c,list_check,sizeof(list_check));size_t islist=jcc(c,0x84);
 const unsigned char str[]={0x41,0x81,0xFA,0xFB,0x7F,0,0};
 seq(c,str,sizeof(str));
 size_t isstr=jcc(c,0x84);
 const unsigned char nil[]={0x41,0x81,0xFA,0xFA,0x7F,0,0};
 seq(c,nil,sizeof(nil));
 size_t isnil=jcc(c,0x84);
 const unsigned char bool_check[]={0x41,0x81,0xFA,0xF9,0x7F,0,0};
 seq(c,bool_check,sizeof(bool_check));
 size_t isbool=jcc(c,0x84);
 /* Non-scalar unsupported tags fail n42_finite, plain finite numbers print. */
 n42_print_num(c);
 emit8(c,0xE9);size_t done_num=c->n;u32(c,0);
 rel(c,isstr,c->n);
 n43_print_string(c);
 emit8(c,0xE9);size_t done_str=c->n;u32(c,0);
 rel(c,isnil,c->n);
 n43_print_literal(c,n43_static_id(m,N43_TNIL));
 emit8(c,0xE9);size_t done_nil=c->n;u32(c,0);
 rel(c,isbool,c->n);
 n43_checked_boolean(c);
 const unsigned char test[]={0xA8,0x01};seq(c,test,sizeof(test));
 size_t falsebranch=jcc(c,0x84);
 n43_print_literal(c,n43_static_id(m,N43_TTRUE));
 emit8(c,0xE9);size_t done_true=c->n;u32(c,0);
 rel(c,falsebranch,c->n);
 n43_print_literal(c,n43_static_id(m,N43_TFALSE));
 emit8(c,0xE9);size_t done_false=c->n;u32(c,0);
 rel(c,isrecord,c->n);
 n47_record_name(c,m,1);
 emit8(c,0xE9);size_t done_record=c->n;u32(c,0);
 rel(c,islist,c->n);
 n53_print_collection(c,0);
 emit8(c,0xE9);size_t done_list=c->n;u32(c,0);
 rel(c,ismap,c->n);
 n53_print_collection(c,1);
 emit8(c,0xE9);size_t done_map=c->n;u32(c,0);
 rel(c,isfn,c->n);
 n43_print_literal(c,n43_static_id(m,N43_TFN_DISPLAY));
 rel(c,done_map,c->n);
 rel(c,done_num,c->n);rel(c,done_str,c->n);
 rel(c,done_nil,c->n);rel(c,done_true,c->n);
 rel(c,done_false,c->n);rel(c,done_record,c->n);rel(c,done_list,c->n);
}
static void n43_type_name(Compiler*c,const N3IR31Module*m){
 /* RAX -> boxed string literal of finite number, bool, nil, str, list. */
 const unsigned char op[]={0x49,0x89,0xC2,0x49,0xC1,0xEA,0x30};
 seq(c,op,sizeof(op));
 const unsigned char fn_check[]={0x41,0x81,0xFA,0xFF,0x7F,0,0};
 seq(c,fn_check,sizeof(fn_check));size_t isfn=jcc(c,0x84);
 const unsigned char record_check[]={0x41,0x81,0xFA,0xFE,0x7F,0,0};
 seq(c,record_check,sizeof(record_check));size_t isrecord=jcc(c,0x84);
 const unsigned char map_check[]={0x41,0x81,0xFA,0xFD,0x7F,0,0};
 seq(c,map_check,sizeof(map_check));size_t ismap=jcc(c,0x84);
 const unsigned char list_check[]={0x41,0x81,0xFA,0xFC,0x7F,0,0};
 seq(c,list_check,sizeof(list_check));size_t islist=jcc(c,0x84);
 const unsigned char str[]={0x41,0x81,0xFA,0xFB,0x7F,0,0};
 seq(c,str,sizeof(str));size_t isstr=jcc(c,0x84);
 const unsigned char nil[]={0x41,0x81,0xFA,0xFA,0x7F,0,0};
 seq(c,nil,sizeof(nil));size_t isnil=jcc(c,0x84);
 const unsigned char bool_check[]={0x41,0x81,0xFA,0xF9,0x7F,0,0};
 seq(c,bool_check,sizeof(bool_check));size_t isbool=jcc(c,0x84);
 n42_finite(c); /* type of finite number = num */
 n43_string_literal_ptr(c,n43_static_id(m,N43_TNUM));
 emit8(c,0xE9);size_t j_num=c->n;u32(c,0);
 rel(c,isstr,c->n);
 n43_string_literal_ptr(c,n43_static_id(m,N43_TSTR));
 emit8(c,0xE9);size_t j_str=c->n;u32(c,0);
 rel(c,isnil,c->n);
 n43_string_literal_ptr(c,n43_static_id(m,N43_TNIL));
 emit8(c,0xE9);size_t j_nil=c->n;u32(c,0);
 rel(c,isbool,c->n);
 n43_string_literal_ptr(c,n43_static_id(m,N43_TBOOL));
 emit8(c,0xE9);size_t j_bool=c->n;u32(c,0);
 rel(c,islist,c->n);
 n43_string_literal_ptr(c,n43_static_id(m,N43_TLIST));
 emit8(c,0xE9);size_t j_list=c->n;u32(c,0);
 rel(c,ismap,c->n);
 n43_string_literal_ptr(c,n43_static_id(m,N43_TMAP));
 emit8(c,0xE9);size_t j_map=c->n;u32(c,0);
 rel(c,isrecord,c->n);
 n47_record_name(c,m,0);
 emit8(c,0xE9);size_t j_record=c->n;u32(c,0);
 rel(c,isfn,c->n);
 n43_string_literal_ptr(c,n43_static_id(m,N43_TFN));
 rel(c,j_record,c->n);
 rel(c,j_num,c->n);rel(c,j_str,c->n);rel(c,j_nil,c->n);
 rel(c,j_bool,c->n);rel(c,j_list,c->n);rel(c,j_map,c->n);
}
static void n43_str_concat(Compiler*c){
 /* Physical stack: [..., tagged-left, tagged-right]. */
 emit8(c,0x59); /* pop RCX = tagged RHS */
 emit8(c,0x58); /* pop RAX = tagged LHS */
 n43_untag_string(c);
 emit8(c,0x50); /* push raw left */
 const unsigned char mv[]={0x48,0x89,0xC8};seq(c,mv,sizeof(mv)); /* RHS */
 n43_untag_string(c);
 n44_heap_concat(c); /* managed HeapAlloc; returns raw Text* */
 n43_or_tag(c,N43_STR);
}
static void n43_str_equal(Compiler*c,int inverted){
 emit8(c,0x59); /* RCX = tagged RHS */
 emit8(c,0x58); /* RAX = tagged LHS */
 n43_untag_string(c);
 emit8(c,0x50); /* raw LHS */
 const unsigned char mv[]={0x48,0x89,0xC8};seq(c,mv,sizeof(mv));
 n43_untag_string(c);
 n35_string_eq(c,inverted);
 n43_or_tag(c,N43_BOOL);
}
/* Equality for two arbitrary scalar tagged values.
 * Number -0.0 equals +0.0, unlike byte equality; strings compare bytes.
 * Unmatched kinds compare false, never decode an untrusted pointer.
 */
static void n43_equals(Compiler*c,int inverted){
 emit8(c,0x58);emit8(c,0x59); /* rhs RAX, lhs RCX */
 const unsigned char same[]={0x48,0x39,0xC1};seq(c,same,sizeof(same));
 size_t unequal=jcc(c,0x85);
 movimm(c,(int64_t)(N43_BOOL+(inverted?0:1)));
 emit8(c,0xE9);size_t eqdone=c->n;u32(c,0);
 rel(c,unequal,c->n);
 /* Top-level function references carry a negative id: two references
  * to the same function are equal even as distinct allocations. */
 {const unsigned char lhsfn[]={0x49,0x89,0xCA,0x49,0xC1,0xEA,0x30,
                          0x41,0x81,0xFA,0xFF,0x7F,0,0};
  seq(c,lhsfn,sizeof(lhsfn));}
 size_t notlhsfn=jcc(c,0x85);
 {const unsigned char rhsfn[]={0x49,0x89,0xC2,0x49,0xC1,0xEA,0x30,
                          0x41,0x81,0xFA,0xFF,0x7F,0,0};
  seq(c,rhsfn,sizeof(rhsfn));}
 size_t notrhsfn=jcc(c,0x85);
 {const unsigned char lhsid[]={0x49,0x89,0xCA};seq(c,lhsid,sizeof(lhsid));}
 emit8(c,0x49);emit8(c,0xBB);u64(c,N43_LO48);
 {const unsigned char m1[]={0x4D,0x21,0xDA,0x4D,0x8B,0x52,0x10};
  seq(c,m1,sizeof(m1));} /* r10 = lhs id cell */
 {const unsigned char rhsid[]={0x48,0x89,0xC2,0x4C,0x21,0xDA,
                               0x48,0x8B,0x52,0x10};
  seq(c,rhsid,sizeof(rhsid));} /* rdx = rhs id cell */
 {const unsigned char cmpid[]={0x49,0x39,0xD2};seq(c,cmpid,sizeof(cmpid));}
 size_t idsdiffer=jcc(c,0x85);
 {const unsigned char neg[]={0x4D,0x85,0xD2};seq(c,neg,sizeof(neg));}
 size_t idnonneg=jcc(c,0x89);
 movimm(c,(int64_t)(N43_BOOL+(inverted?0:1)));
 emit8(c,0xE9);size_t fndone=c->n;u32(c,0);
 rel(c,notlhsfn,c->n);rel(c,notrhsfn,c->n);
 rel(c,idsdiffer,c->n);rel(c,idnonneg,c->n);
 /* if both tagged strings, compare content; else if both finite numbers,
  * do IEEE equality; otherwise immediately return false. */
 const unsigned char lhsstr[]={0x49,0x89,0xCA,0x49,0xC1,0xEA,0x30,
                          0x41,0x81,0xFA,0xFB,0x7F,0,0};
 seq(c,lhsstr,sizeof(lhsstr));
 size_t notlhsstr=jcc(c,0x85);
 const unsigned char rhsstr[]={0x49,0x89,0xC2,0x49,0xC1,0xEA,0x30,
                          0x41,0x81,0xFA,0xFB,0x7F,0,0};
 seq(c,rhsstr,sizeof(rhsstr));
 size_t notrhsstr=jcc(c,0x85);
 /* Compare strings by contents while preserving both tagged values. */
 emit8(c,0x51);emit8(c,0x50); /* push lhs, rhs */
 n43_str_equal(c,inverted);
 emit8(c,0xE9);size_t strdone=c->n;u32(c,0);
 rel(c,notlhsstr,c->n);rel(c,notrhsstr,c->n);
 /* Is each operand a finite double? */
 emit8(c,0x49);emit8(c,0xBA);u64(c,UINT64_C(0x7ff0000000000000));
 const unsigned char numtest[]={
  0x49,0x89,0xCB, /* mov r11,rcx */
  0x4D,0x21,0xD3, /* and r11,r10 */
  0x4D,0x39,0xD3  /* cmp r11,r10 */
 };seq(c,numtest,sizeof(numtest));
 size_t lhsnotnum=jcc(c,0x84);
 const unsigned char rnum[]={
  0x49,0x89,0xC3,0x4D,0x21,0xD3,0x4D,0x39,0xD3
 };seq(c,rnum,sizeof(rnum));
 size_t rhsnotnum=jcc(c,0x84);
 const unsigned char cmp[]={
  0x66,0x48,0x0F,0x6E,0xC1, /* movq xmm0,rcx */
  0x66,0x48,0x0F,0x6E,0xC8, /* movq xmm1,rax */
  0x66,0x0F,0x2E,0xC1, /* ucomisd xmm0,xmm1 */
  0x0F,0x94,0xC0, /* sete al */
  0x0F,0x9B,0xC2, /* setnp dl */
  0x20,0xD0, /* and al,dl */
  0x0F,0xB6,0xC0 /* movzx eax,al */
 };seq(c,cmp,sizeof(cmp));
 if(inverted){const unsigned char flip[]={0x83,0xF0,0x01};seq(c,flip,sizeof(flip));}
 n43_or_tag(c,N43_BOOL);
 emit8(c,0xE9);size_t numdone=c->n;u32(c,0);
 rel(c,lhsnotnum,c->n);rel(c,rhsnotnum,c->n);
 movimm(c,(int64_t)(N43_BOOL+(inverted?1:0)));
 rel(c,eqdone,c->n);rel(c,fndone,c->n);
 rel(c,strdone,c->n);rel(c,numdone,c->n);
}
static void n43_numeric_bin(Compiler*c,int op,int pop_pair,int64_t immediate){
 if(pop_pair){
  const unsigned char rhs[]={0x48,0x8B,0x04,0x24};seq(c,rhs,sizeof(rhs));
  n42_finite(c);
  const unsigned char lhs[]={0x48,0x8B,0x44,0x24,0x08};
  seq(c,lhs,sizeof(lhs));n42_finite(c);
 }else n42_finite(c); /* RAX=lhs */
 n42_bin(c,op,pop_pair,immediate);
 if(op>=I31_LT&&op<=I31_NE)n43_box_rax_bool(c);
}
static void n43_dynamic_add(Compiler*c){
 /* Detect strings by checking the LHS tag; both must match type. */
 const unsigned char lhs[]={0x48,0x8B,0x44,0x24,0x08,
      0x49,0x89,0xC2,0x49,0xC1,0xEA,0x30,
      0x41,0x81,0xFA,0xFB,0x7F,0,0};
 seq(c,lhs,sizeof(lhs));
 size_t lhsnum=jcc(c,0x85);
 n43_str_concat(c);emit8(c,0x50);
 emit8(c,0xE9);size_t done=c->n;u32(c,0);
 rel(c,lhsnum,c->n);
 n43_numeric_bin(c,I31_ADD,1,0);emit8(c,0x50);
 rel(c,done,c->n);
}
static void n43_dynamic_order(Compiler*c,int op){
 /* Ordering for I38_BIN LT/LE/GT/GE: two strings compare lexicographically
    (byte order, as General); anything else goes through the numeric path,
    whose finite checks reject mixed/str operands at runtime. Pushes the
    tagged bool result, like n43_dynamic_add. */
 {const unsigned char lhs[]={0x48,0x8B,0x44,0x24,0x08,
      0x49,0x89,0xC2,0x49,0xC1,0xEA,0x30,
      0x41,0x81,0xFA,0xFB,0x7F,0,0};
  seq(c,lhs,sizeof(lhs));}
 size_t lhsnotstr=jcc(c,0x85);
 {const unsigned char rhs[]={0x48,0x8B,0x04,0x24,
      0x49,0x89,0xC2,0x49,0xC1,0xEA,0x30,
      0x41,0x81,0xFA,0xFB,0x7F,0,0};
  seq(c,rhs,sizeof(rhs));}
 size_t rhsnotstr=jcc(c,0x85);
 emit8(c,0x59); /* RCX = tagged RHS */
 emit8(c,0x58); /* RAX = tagged LHS */
 n43_untag_string(c);
 emit8(c,0x50); /* raw LHS */
 {const unsigned char mv[]={0x48,0x89,0xC8};seq(c,mv,sizeof(mv));}
 n43_untag_string(c);
 n35_string_order(c,op);
 n43_or_tag(c,N43_BOOL);
 emit8(c,0x50);
 emit8(c,0xE9);size_t done=c->n;u32(c,0);
 rel(c,lhsnotstr,c->n);rel(c,rhsnotstr,c->n);
 n43_numeric_bin(c,op,1,0);emit8(c,0x50);
 rel(c,done,c->n);
}
#endif
