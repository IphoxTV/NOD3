"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(ex,args,cwd,t=17000)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
function audit(file){
 const b=fs.readFileSync(file);
 assert.equal(b.subarray(0,2).toString("ascii"),"MZ","DOS magic");
 const pe=b.readUInt32LE(0x3c);
 assert.equal(b.subarray(pe,pe+4).toString("hex"),"50450000","PE signature");
 const coff=pe+4,nsec=b.readUInt16LE(coff+2),optional=coff+20,optsize=b.readUInt16LE(coff+16);
 assert.equal(b.readUInt16LE(coff),0x8664,"x64 machine");
 assert.equal(b.readUInt16LE(optional),0x20b,"PE32+");
 assert.ok(nsec>0&&nsec<=16);
 assert.ok(optional+optsize+nsec*40<=b.length);
 const entry=b.readUInt32LE(optional+16),imageBase=b.readBigUInt64LE(optional+24);
 const dllFlags=b.readUInt16LE(optional+70),filesize=b.length,sections=[];
 const ndirs=b.readUInt32LE(optional+108),directory=i=>({
  rva:b.readUInt32LE(optional+112+i*8),
  bytes:b.readUInt32LE(optional+112+i*8+4)
 });
 assert.ok(ndirs>=16);
 for(let i=0;i<nsec;i++){
  const a=optional+optsize+i*40;
  const name=b.subarray(a,a+8).toString("ascii").replace(/\0.*$/,"");
  const vsize=b.readUInt32LE(a+8),rva=b.readUInt32LE(a+12);
  const raw=b.readUInt32LE(a+16),offset=b.readUInt32LE(a+20);
  const flags=b.readUInt32LE(a+36);
  assert.ok(offset+raw<=filesize,name+" extends past end");
  sections.push({name,rva,virtual_size:vsize,raw_size:raw,flags,
    readable:!!(flags&0x40000000),writable:!!(flags&0x80000000),executable:!!(flags&0x20000000)});
 }
 const textSec=sections.find(s=>s.name===".text"),data=sections.find(s=>s.name===".data");
 assert.ok(textSec&&data);
 assert.ok(entry>=textSec.rva&&entry<textSec.rva+textSec.virtual_size,"entrypoint outside code");
 assert.ok(textSec.readable&&textSec.executable&&!textSec.writable,"code must be RX");
 assert.ok(data.readable&&data.writable&&!data.executable,"data must be RW and non-executable");
 const dirs={imports:directory(1),exceptions:directory(3),relocations:directory(5),
  load_config:directory(10),iat:directory(12)};
 const aslr=!!(dllFlags&0x40),dep=!!(dllFlags&0x100);
 return {bytes:b.length,sha256:sha(file),machine:"AMD64",image_base:"0x"+imageBase.toString(16),
  entry_rva:entry,coff_characteristics:b.readUInt16LE(coff+18),
  dll_characteristics:"0x"+dllFlags.toString(16),
  nx_compatible:dep,dynamic_base:aslr,high_entropy_va:!!(dllFlags&0x20),
  control_flow_guard_declared:!!(dllFlags&0x4000),
  relocation_directory_populated:dirs.relocations.rva!==0&&dirs.relocations.bytes!==0,
  exception_unwind_directory_populated:dirs.exceptions.rva!==0&&dirs.exceptions.bytes!==0,
  import_directory_populated:dirs.imports.rva!==0&&dirs.imports.bytes!==0,
  sections,directories:dirs};
}
test("R3.A PE64 image security audit: NX and W^X present; ASLR/unwind unimplemented, no false GO",()=>{
 const frozen={cc:sha(cc),gp:sha(gp),zip:sha(zip)},work=path.join(build,"macro_a_r3_pe_image_audit");
 fs.mkdirSync(work,{recursive:true});
 try{
  const all=[];
  for(const [name,source] of [
   ["general_core",path.join(root,"examples","general","evaluation_order.n3")],
   ["general_graph",path.join(root,"examples","general","graph_gc_bridge.n3")],
   ["native_io",path.join(root,"examples","general_ir","native_atomic_roundtrip.n3")]
  ]){
   const exe=path.join(work,name+".exe"),cwd=path.join(work,"run_"+name);
   const c=run(cc,["--ir43-native-tagged",source,exe],work);
   assert.equal(c.status,0,name+" compile "+c.stdout+"\n"+c.stderr);
   const facts=audit(exe);
   assert.equal(facts.nx_compatible,true,name+" DEP missing");
   assert.equal(facts.dynamic_base,false,name+" unexpectedly claims ASLR");
   assert.equal(facts.relocation_directory_populated,false,name+" unexpected base relocations");
   assert.equal(facts.exception_unwind_directory_populated,false,name+" unexpected unwind section");
   assert.equal(facts.control_flow_guard_declared,false,name+" CFG claim without loadconfig");
   fs.mkdirSync(cwd,{recursive:true});
   const r=run(exe,[],cwd,15000);
   assert.equal(r.status,0,name+" Windows loader/exec exit "+r.status+" "+r.stdout+"\n"+r.stderr);
   all.push({name,loaded_and_ran_exit_0:true,...facts});
  }
  assert.equal(sha(cc),frozen.cc);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"AUDIT_COMPLETE_NOT_HARDENED",schema:"NOD3-R3A-PE-security-baseline-v1",
   windows_loader_launches:3,nx_compatible:true,rwx_sections:0,
   aslr_qualified:false,relocations_present:false,unwind_present:false,
   strong_stack_exception_safety_qualified:false,
   release_decision:"NO_GO",compiler_sha256:frozen.cc,gp36_sha256:frozen.gp,
   gp36_zip_sha256:frozen.zip,images:all};
  fs.writeFileSync(path.join(build,"MACRO_A_R3_PE_IMAGE_SECURITY_BASELINE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[R3.A AUDIT] 3 Windows PE64 launch; NX + RX/RW separation PASS; NO ASLR / reloc / unwind. Release NO-GO.");
  for(const x of all)console.log(x.name+" "+x.bytes+" bytes image_base "+x.image_base+" NX="+x.nx_compatible+" ASLR="+x.dynamic_base+" reloc="+x.relocation_directory_populated+" unwind="+x.exception_unwind_directory_populated);
 }finally{fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:150});}
});