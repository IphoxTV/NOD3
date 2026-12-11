/* N3TIR47 — PE64 native nominal records.
 * Object: [next:8][size|record(kind bit60)|(type_id+1)<<32:8]
 *         [field_count:8][field_value0:8]...[field_valueN].
 * The field names, types and nominal identities come from N3TIR39 module
 * metadata, not a second parser. Records are non-moving GC-traced objects,
 * with stable identity, field type checks at constructor/set/call/return.
 * type(record) and print(record) use static nominal name labels.
 *
 * This code generates x86-64 machine bytes, without external linking.
 * N47_RECORD_FLAG bit60 is separate from N46_MAP_FLAG bit61 and
 * N45_LIST_FLAG bit62. Heap charged size stays in the low32 bits.
 */
#ifndef NOD3_IR47_RECORD_H
#define NOD3_IR47_RECORD_H
#define N47_NOMINAL_SHIFT 32

static int n47_rec_type(const N3IR31Module*m,const char*type){
 if(!strcmp(type,"int"))return T_INT;
 if(!strcmp(type,"bool"))return T_BOOL;
 if(!strcmp(type,"str"))return T_STR;
 if(!strcmp(type,"num"))return N3T_NUM;
 if(!strcmp(type,"nil"))return N3T_NIL;
 if(!strcmp(type,"list"))return N3T_LIST;
 if(!strcmp(type,"map"))return N3T_MAP;
 if(!strcmp(type,"any"))return N3T_ANY;
 for(int i=0;i<m->record_count;i++)
  if(!strcmp(type,m->record_defs[i].name))return N3T_RECORD_BASE+i;
 return T_BAD;
}
static int n47_record_field(const N3IR31Module*m,int ri,const char*name){
 const GPType*def=&m->record_defs[ri];
 for(int i=0;i<def->fields;i++)
  if(!strcmp(def->names[i],name))return i;
 return -1;
}
static void n47_fail_runtime(Compiler*c){
 const unsigned char trap[]={0x31,0xC0,0x85,0xC0};
 seq(c,trap,sizeof(trap));failure(c,0x84); /* always -> error exit 2 */
}
static void n47_raw_record(Compiler*c){
 /* Boxed value RAX -> validated raw record pointer in R12. */
 n43_checked_tag(c,0x7ffe);
 emit8(c,0x49);emit8(c,0xBA);u64(c,N43_LO48);
 const unsigned char mask[]={
  0x4C,0x21,0xD0, /* and rax,r10 */
  0x49,0x89,0xC4 /* mov r12,rax */
 };seq(c,mask,sizeof(mask));
}
static void n47_record_id(Compiler*c){
 /* Validated raw record pointer R12 -> R10D = (nominal index + 1) */
 const unsigned char read[]={
  0x4D,0x8B,0x54,0x24,0xF8, /* mov r10,[r12-8] */
  0x49,0xC1,0xEA,0x20, /* shr r10,32 */
  0x41,0x81,0xE2,0xFF,0,0,0 /* and r10d,255 */
 };seq(c,read,sizeof(read));
}
static void n47_checked_record(Compiler*c,int nominal_type){
 /* Must preserve RAX (the value), R12 (any enclosing record currently
  * being constructed), and R8 (a pending record field assignment). */
 n43_checked_tag(c,0x7ffe);
 emit8(c,0x49);emit8(c,0xBA);u64(c,N43_LO48);
 const unsigned char check[]={
  0x49,0x89,0xC3, /* mov r11,rax */
  0x4D,0x21,0xD3, /* and r11,r10 */
  0x4D,0x8B,0x53,0xF8, /* mov r10,[r11-8] */
  0x49,0xC1,0xEA,0x20, /* shr r10,32 */
  0x41,0x81,0xE2,0xFF,0,0,0 /* and r10d,255 */
 };seq(c,check,sizeof(check));
 const unsigned char cmp[]={0x41,0x81,0xFA};
 seq(c,cmp,sizeof(cmp));u32(c,(uint32_t)(nominal_type-N3T_RECORD_BASE+1));
 failure(c,0x85);
}
static void n47_new_record(Compiler*c,const N3IR31Module*m,int ri,int argc){
 if(ri<0||ri>=m->record_count||argc!=m->record_defs[ri].fields){
  bad(c,"record constructor signature mismatch");return;
 }
 movimm(c,(int64_t)(8+argc*8));
 n35_io_frame_enter(c);n44_allocate(c);
 const unsigned char saved[]={0x49,0x89,0xC4};seq(c,saved,sizeof(saved));
 n35_io_frame_leave(c);
 emit8(c,0x49);emit8(c,0xBA);
 u64(c,N47_RECORD_FLAG|((uint64_t)(ri+1)<<N47_NOMINAL_SHIFT));
 const unsigned char tag[]={0x4D,0x09,0x54,0x24,0xF8};
 seq(c,tag,sizeof(tag));
 const unsigned char count[]={0x49,0xC7,0x04,0x24};
 seq(c,count,sizeof(count));u32(c,(uint32_t)argc);
 for(int fi=argc-1;fi>=0;fi--){
  emit8(c,0x58); /* argument on registered evaluation stack */
  int type=n47_rec_type(m,m->record_defs[ri].types[fi]);
  if(type==T_BAD){bad(c,"unsupported record field type");return;}
  n43_checked_value(c,type);
  const unsigned char store[]={
   0x49,0x89,0x84,0x24 /* mov [r12+disp32],rax */
  };seq(c,store,sizeof(store));
  u32(c,(uint32_t)(8+fi*8));
 }
 const unsigned char result[]={0x4C,0x89,0xE0};
 seq(c,result,sizeof(result));n43_or_tag(c,N43_RECORD);
 emit8(c,0x50);
}
static void n47_record_get(Compiler*c,const N3IR31Module*m,int field_id){
 if(field_id<0||field_id>=m->field_name_count){
  bad(c,"invalid native record field ID");return;
 }
 emit8(c,0x58);
 n47_raw_record(c);n47_record_id(c);
 size_t done[GP_MAXTYPE]={0};int count=0;
 for(int ri=0;ri<m->record_count;ri++){
  const int fi=n47_record_field(m,ri,m->field_names[field_id]);
  const unsigned char cmp[]={0x41,0x81,0xFA};
  seq(c,cmp,sizeof(cmp));u32(c,(uint32_t)(ri+1));
  size_t skip=jcc(c,0x85);
  if(fi<0)n47_fail_runtime(c);
  else{
   const unsigned char load[]={0x49,0x8B,0x84,0x24};
   seq(c,load,sizeof(load));u32(c,(uint32_t)(8+fi*8));
   emit8(c,0xE9);done[count++]=c->n;u32(c,0);
  }
  rel(c,skip,c->n);
 }
 n47_fail_runtime(c);
 for(int i=0;i<count;i++)rel(c,done[i],c->n);
 emit8(c,0x50);
}
static void n47_record_set(Compiler*c,const N3IR31Module*m,int field_id){
 if(field_id<0||field_id>=m->field_name_count){
  bad(c,"invalid native record field ID");return;
 }
 emit8(c,0x41);emit8(c,0x58); /* pop r8 = boxed new value */
 emit8(c,0x58);n47_raw_record(c);n47_record_id(c);
 size_t done[GP_MAXTYPE]={0};int count=0;
 for(int ri=0;ri<m->record_count;ri++){
  const int fi=n47_record_field(m,ri,m->field_names[field_id]);
  const unsigned char cmp[]={0x41,0x81,0xFA};
  seq(c,cmp,sizeof(cmp));u32(c,(uint32_t)(ri+1));
  size_t skip=jcc(c,0x85);
  if(fi<0)n47_fail_runtime(c);
  else {
   const unsigned char load[]={0x4C,0x89,0xC0}; /* mov rax,r8 */
   seq(c,load,sizeof(load));
   const int type=n47_rec_type(m,m->record_defs[ri].types[fi]);
   if(type==T_BAD){bad(c,"unsupported record assignment type");return;}
   n43_checked_value(c,type);
   const unsigned char store[]={0x49,0x89,0x84,0x24};
   seq(c,store,sizeof(store));u32(c,(uint32_t)(8+fi*8));
   emit8(c,0xE9);done[count++]=c->n;u32(c,0);
  }
  rel(c,skip,c->n);
 }
 n47_fail_runtime(c);
 for(int i=0;i<count;i++)rel(c,done[i],c->n);
}
static void n47_record_name(Compiler*c,const N3IR31Module*m,int display){
 /* RAX boxed record -> RAX boxed nominal name if !display;
  * otherwise print '<Nominal>' from the extra static literal metadata.
  * Performs dynamic nominal dispatch based on type ID in heap header.
  */
 n47_raw_record(c);n47_record_id(c);
 size_t done[GP_MAXTYPE]={0};int count=0;
 for(int ri=0;ri<m->record_count;ri++){
  const unsigned char cmp[]={0x41,0x81,0xFA};
  seq(c,cmp,sizeof(cmp));u32(c,(uint32_t)(ri+1));
  size_t skip=jcc(c,0x85);
  const int index=n43_static_id(m,N43_PRIVATE_LITERALS+
                                (display?m->record_count+ri:ri));
  if(display)n43_print_literal(c,index);
  else n43_string_literal_ptr(c,index);
  emit8(c,0xE9);done[count++]=c->n;u32(c,0);
  rel(c,skip,c->n);
 }
 n47_fail_runtime(c);
 for(int i=0;i<count;i++)rel(c,done[i],c->n);
}
#endif
