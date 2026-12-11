"use strict";
/* R3.B launch point: inspect emitted machine-frame signatures in real
 * PE64 code. This is a source-grounded inventory, not a replacement for
 * disassembly or .pdata/.xdata correctness proof. NO-GO unless/until an
 * unwind-aware Windows stack walk qualifies the metadata.
 */
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:10000,maxBuffer:500000});
const fnSig=Buffer.from([0x53,0x57,0x41,0x54,0x55,0x48,0x89,0xE5,0x48,0x83,0xE4,0xF0,0x48,0x81,0xEC]);
const graphSig=Buffer.from([0x53,0x57,0x41,0x54,0x41,0x55,0xE9]);
function findSig(buffer,needle){
 const arr=[];let p=0;for(;;){p=buffer.indexOf(needle,p);if(p<0)break;arr.push(p);p++;}
 return arr;
}
function image(pathname){
 const b=fs.readFileSync(pathname),pe=b.readUInt32LE(0x3c),coff=pe+4,op=coff+20,nsec=b.readUInt16LE(coff+2),sec=op+b.readUInt16LE(coff+16);
 const sections=[];
 for(let i=0;i<nsec;i++){
  const at=sec+i*40;
  sections.push({name:b.toString("ascii",at,at+8).replace(/\0.*$/,""),
   rva:b.readUInt32LE(at+12),size:b.readUInt32LE(at+8),raw:b.readUInt32LE(at+16),offset:b.readUInt32LE(at+20)});
 }
 const text=sections.find(s=>s.name===".text");
 assert.ok(text);const bytes=b.subarray(text.offset,text.offset+text.size);
 const entry=b.readUInt32LE(op+16),entryOffset=entry-text.rva;
 assert.ok(entryOffset>=0&&entryOffset+19<=bytes.length,"entry outside .text");
 assert.deepEqual(bytes.subarray(entryOffset,entryOffset+fnSig.length),fnSig,"entrypoint has unexpected prologue");
 const functions=findSig(bytes,fnSig).map(p=>({
  code_offset:p,code_rva:text.rva+p,
  stack_allocation:bytes.readUInt32LE(p+fnSig.length),
  saves:["RBX","RDI","R12","RBP"],rbp_frame:true,
  rsp_masked_to_16:true
 }));
 const graphs=findSig(bytes,graphSig).map(p=>({
  code_offset:p,code_rva:text.rva+p,
  saves:["RBX","RDI","R12","R13"],out_of_line_entry:true,
  target_uses_rsp_adjustment:true
 }));
 assert.ok(functions.length>=1,"no General function prologue detected");
 for(const f of functions)assert.ok(f.stack_allocation>=48&&f.stack_allocation<=1024,"unexpected frame allocation "+f.stack_allocation);
 const exception={rva:b.readUInt32LE(op+112+3*8),bytes:b.readUInt32LE(op+116+3*8)};
 assert.deepEqual(exception,{rva:0,bytes:0},"unexpected unwind metadata; audit requires update");
 return {name:path.basename(pathname),sha256:sha(pathname),entry_code_offset:entryOffset,
  functions,graph_thunk_signatures:graphs,exception_directory:exception,
  sections:sections.map(s=>s.name)};
}
test("R3B machine-frame audit: actual function and graph prologues need unwind, none claimed",()=>{
 const frozen={cc:sha(cc),gp:sha(gp),zip:sha(zip)};
 const dir=path.join(build,"macro_a_r3b_unwind_frame_audit");fs.mkdirSync(dir,{recursive:true});
 try{
  const inputs=[
   {name:"core",mode:"--ir43-native-tagged",source:path.join(root,"examples","general","evaluation_order.n3"),graphs:0},
   {name:"graph",mode:"--ir43-native-tagged",source:path.join(root,"examples","general","graph_bridge.n3"),graphs:2},
   {name:"graph_aslr",mode:"--ir74-native-aslr",source:path.join(root,"examples","general","graph_bridge.n3"),graphs:2}
  ];
  const examined=[];
  for(const i of inputs){
   const exe=path.join(dir,i.name+".exe");
   const r=run(cc,[i.mode,i.source,exe],dir);
   assert.equal(r.status,0,"compile "+i.name+" "+r.stdout+"\n"+r.stderr);
   const result=image(exe);
   if(i.graphs)assert.ok(result.graph_thunk_signatures.length>=i.graphs,i.name+" expected graph eval/seek thunks");
   else assert.equal(result.graph_thunk_signatures.length,0,"core unexpectedly uses graph thunk");
   examined.push(result);
  }
  assert.equal(sha(cc),frozen.cc);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"AUDIT_PASS_UNWIND_NO_GO",schema:"NOD3-R3B-machine-frame-inventory-v1",
   all_images_lack_pdata_xdata:true,not_production_unwind_safe:true,
   code_pattern_identification_not_disassembler_proof:true,requires_valid_RtlVirtualUnwind_test:true,
   compiler_sha256:frozen.cc,gp36_sha256:frozen.gp,gp36_zip_sha256:frozen.zip,
   images:examined};
  fs.writeFileSync(path.join(build,"MACRO_A_R3B_UNWIND_FRAME_AUDIT.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[R3B] native prologue inventory complete; all 3 PE images lack exception unwind metadata. NO-GO");
  for(const x of examined)console.log(x.name+" functions="+x.functions.length+" graph-thunk-signatures="+x.graph_thunk_signatures.length+" exception-directory="+x.exception_directory.rva+"/"+x.exception_directory.bytes);
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:150});}
});